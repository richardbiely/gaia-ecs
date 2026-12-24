#pragma once
#include "gaia/config/config.h"
#include "gaia/config/profiler.h"

#include <atomic>
#include <cstdint>
#include <type_traits>

#include "gaia/core/algorithm.h"
#include "gaia/core/utility.h"

#include "gaia/cnt/darray.h"
#include "gaia/cnt/darray_ext.h"
#include "gaia/mem/mem_alloc.h"
#include "gaia/mt/spinlock.h"
#include "gaia/mt/threadpool.h"

#include "gaia/ecs/api.h"
#include "gaia/ecs/chunk.h"
#include "gaia/ecs/chunk_iterator.h"
#include "gaia/ecs/command_buffer_fwd.h"
#include "gaia/ecs/common.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/query.h"
#include "gaia/ecs/sched.h"

namespace gaia {
	namespace ecs {
		GAIA_MSVC_WARNING_PUSH()
		GAIA_MSVC_WARNING_DISABLE(4324)

		//! Per-worker lock-free deferral and command recording arena.
		//!
		//! Owned by an ExecPool (at most one per worker thread, not per chunk). Steady-state
		//! execution performs zero heap allocations while preserving deterministic commit order
		//! keyed by (workOrder, batchIdx, seq).
		class alignas(GAIA_CACHELINE_SIZE) WorkerExecCtx final {
			friend class ExecPool;
			friend class WorkerBind;
			friend detail::ExecWorkerLease detail::exec_worker_acquire(World&, ExecPool&, uint32_t);
			friend void detail::exec_worker_set_batch(WorkerExecCtx&, uint64_t);
			friend void detail::exec_worker_release(detail::ExecWorkerLease&);

		public:
			//! Coalesced component-version write for one pinned chunk.
			struct VersionWrite {
				//! Pointer to the pinned chunk's version array (entity version at index 0, components at index + 1).
				uint32_t* pVersions;
				//! Bitmask of component column indices modified within the chunk.
				uint32_t mask;
				//! World version value to publish into each modified column slot.
				uint32_t version;
			};

#if GAIA_OBSERVERS_ENABLED
			//! Deferred OnSet observer notification tagged with deterministic batch order.
			struct OnSetRecord {
				//! Per-commit sequence number ordering deferred commits across scopes and pools (0 = unstamped).
				uint64_t commitSeq;
				//! Deterministic batch sort key `(uint64_t(workOrder) << 32) | batchIdx`.
				uint64_t sortKey;
				//! Per-worker monotonic sequence number preserving insertion order within a batch.
				uint32_t seq;
				//! Component or pair id that was written.
				Entity term;
				//! Entity whose component value changed.
				Entity entity;
			};
#endif

			//! Deterministic command-buffer slice recorded during one batch.
			struct CmdSliceRecord {
				//! Per-commit sequence number ordering deferred commits across scopes and pools (0 = unstamped).
				uint64_t commitSeq;
				//! Deterministic batch sort key `(uint64_t(workOrder) << 32) | batchIdx`.
				uint64_t sortKey;
				//! Per-worker monotonic sequence number preserving insertion order within a batch.
				uint32_t seq;
				//! Operation and temporary-entity slice inside this worker's private CommandBufferST.
				CommandBufferSlice slice;
			};

		private:
			World* m_pWorld = nullptr;
			uint32_t m_workerIdx = 0;
			uint64_t m_activeSortKey = 0;
			uint32_t m_seqCounter = 0;

			cnt::darray<VersionWrite> m_versions;
			cnt::darray<Entity> m_sortInv;
#if GAIA_OBSERVERS_ENABLED
			cnt::darray<OnSetRecord> m_onSet;
#endif
			CommandBufferST* m_pCmdBuf = nullptr;
			cnt::darray<CmdSliceRecord> m_cmdSlices;
			uint32_t m_sliceOpIdxStart = 0;
			uint32_t m_sliceTempIdxStart = 0;
			bool m_sliceOpen = false;
			bool m_hasEffects = false;

			//! Slot claim flag used by ExecPool::acquire_worker() so dense-indexed and
			//! ad-hoc external threads can safely share one ExecPool.
			std::atomic_uint8_t m_claimed{0};

			void init(World& world, uint32_t workerIdx) {
				m_pWorld = &world;
				m_workerIdx = workerIdx;
			}

			void close_cmd_slice() {
				if (!m_sliceOpen)
					return;
				m_sliceOpen = false;
				GAIA_ASSERT(m_pCmdBuf != nullptr);
				const uint32_t opIdxEnd = cmd_buffer_op_cnt(*m_pCmdBuf);
				const uint32_t tempIdxEnd = cmd_buffer_temp_cnt(*m_pCmdBuf);
				if (opIdxEnd > m_sliceOpIdxStart) {
					m_cmdSlices.push_back(
							{0U, m_activeSortKey, m_seqCounter++,
							 CommandBufferSlice{m_sliceOpIdxStart, opIdxEnd, m_sliceTempIdxStart, tempIdxEnd}});
				}
			}

		public:
			//! Constructs an unbound worker execution context.
			WorkerExecCtx() = default;

			//! Destroys this context and releases its lazily allocated private CommandBufferST, if any.
			~WorkerExecCtx() {
				if (m_pCmdBuf != nullptr) {
					cmd_buffer_destroy(*m_pCmdBuf);
					m_pCmdBuf = nullptr;
				}
			}

			WorkerExecCtx(const WorkerExecCtx&) = delete;
			WorkerExecCtx& operator=(const WorkerExecCtx&) = delete;
			WorkerExecCtx(WorkerExecCtx&&) = delete;
			WorkerExecCtx& operator=(WorkerExecCtx&&) = delete;

			//! Returns the dense worker index assigned to this context.
			//! \return Dense worker index in `[0, ExecPool::worker_cnt())`, or overflow slot index.
			GAIA_NODISCARD uint32_t worker_idx() const {
				return m_workerIdx;
			}

			//! Returns the World this context is bound to.
			//! \return Owning World pointer, or nullptr before initialization.
			GAIA_NODISCARD World* world() const {
				return m_pWorld;
			}

			//! Returns the active deterministic `(workOrder << 32) | batchIdx` sort key.
			//! \return Active 64-bit deterministic batch sort key.
			GAIA_NODISCARD uint64_t active_sort_key() const {
				return m_activeSortKey;
			}

#if GAIA_ECS_TEST_HOOKS
			//! Returns whether this worker context currently owns a command buffer.
			//! \return True when this context has an attached CommandBufferST.
			GAIA_NODISCARD bool test_has_cmd_buffer() const {
				return m_pCmdBuf != nullptr;
			}
#endif

			//! Switches this worker context to a new deterministic batch key, closing any open command slice.
			//! \param sortKey Deterministic sort key, typically (uint64_t(workOrder) << 32) | batchIdx.
			void begin_batch(uint64_t sortKey) {
				if GAIA_UNLIKELY (m_sliceOpen)
					close_cmd_slice();
				m_activeSortKey = sortKey;
			}

			//! Closes any open command slice recorded for the active batch.
			void end_batch() {
				if GAIA_UNLIKELY (m_sliceOpen)
					close_cmd_slice();
			}

			//! Returns this worker's private command buffer, lazily allocating at most one per worker
			//! and opening a deterministic slice for the active batch.
			//! \return Single-threaded command buffer private to this worker context.
			CommandBufferST& cmd_buffer();

			//! Records a deferred component-version write for coordinator publication.
			//! \param pVersions Pointer to the chunk's version array.
			//! \param compIdx Component column index within the chunk.
			//! \param version Version value to publish into pVersions[compIdx + 1].
			void record_version(uint32_t* pVersions, uint32_t compIdx, uint32_t version) {
				GAIA_ASSERT(compIdx < ChunkHeader::MAX_COMPONENTS);
				m_hasEffects = true;
				if (!m_versions.empty() && m_versions.back().pVersions == pVersions &&
						m_versions.back().version == version)
					m_versions.back().mask |= uint32_t(1) << compIdx;
				else
					m_versions.push_back({pVersions, uint32_t(1) << compIdx, version});
			}

			//! Records a deferred sorted-query invalidation for coordinator application.
			//! \param entity Component entity whose version was modified.
			void record_sort_inv(Entity entity) {
				m_hasEffects = true;
				m_sortInv.push_back(entity);
			}

#if GAIA_OBSERVERS_ENABLED
			//! Records a deferred OnSet notification tagged with the active deterministic batch key.
			//! \param term Component or pair id that was written.
			//! \param entity Entity whose payload changed.
			void record_on_set(Entity term, Entity entity) {
				m_hasEffects = true;
				m_onSet.push_back({0U, m_activeSortKey, m_seqCounter++, term, entity});
			}
#endif
		};

		GAIA_MSVC_WARNING_POP()

		//! Reusable pool of cache-line-aligned WorkerExecCtx slots sized to worker count (not chunk count).
		//!
		//! May be owned by World (default) or retained externally by a custom engine / threading system.
		//! External schedulers with dense worker indices pass worker(workerIdx) directly; schedulers
		//! without dense indices automatically fall back to lock-free slot claiming with overflow support.
		class ExecPool final {
			friend class ExecScope;
			friend detail::ExecWorkerLease detail::exec_worker_acquire(World&, ExecPool&, uint32_t);
			friend void detail::exec_worker_release(detail::ExecWorkerLease&);
			friend void detail::exec_job_end(World&, const detail::ExecJobTicket&);
			friend void detail::exec_drain_world_pending(World&);

			World* m_pWorld = nullptr;
			WorkerExecCtx* m_pWorkers = nullptr;
			uint32_t m_workerCnt = 0;

			mt::SpinLock m_overflowLock;
			cnt::darray<WorkerExecCtx*> m_overflowWorkers;
			cnt::darray<World::PendingCmdSlice> m_drainCmdSlices;
			cnt::darray<CommandBufferST*> m_drainCmdBufs;
#if GAIA_OBSERVERS_ENABLED
			cnt::darray<WorkerExecCtx::OnSetRecord> m_drainOnSet;
#endif

			void free_workers() {
				if (m_pWorkers != nullptr) {
					GAIA_FOR(m_workerCnt) m_pWorkers[i].~WorkerExecCtx();
					mem::AllocHelper::free_alig(m_pWorkers);
					m_pWorkers = nullptr;
					m_workerCnt = 0;
				}
				for (auto* pOverflow: m_overflowWorkers) {
					if (pOverflow != nullptr) {
						pOverflow->~WorkerExecCtx();
						mem::AllocHelper::free_alig(pOverflow);
					}
				}
				m_overflowWorkers.clear();
			}

			void alloc_workers(uint32_t count) {
				GAIA_ASSERT(m_pWorld != nullptr);
				const uint32_t target = core::get_max(1U, count);
				m_pWorkers = mem::AllocHelper::alloc_alig<WorkerExecCtx>(alignof(WorkerExecCtx), target);
				GAIA_FOR(target) {
					new (&m_pWorkers[i]) WorkerExecCtx();
					m_pWorkers[i].init(*m_pWorld, i);
				}
				m_workerCnt = target;
			}

			GAIA_NODISCARD bool has_effects() const {
				GAIA_FOR(m_workerCnt) {
					if (m_pWorkers[i].m_hasEffects)
						return true;
				}
				for (auto* pOverflow: m_overflowWorkers) {
					if (pOverflow != nullptr && pOverflow->m_hasEffects)
						return true;
				}
				return false;
			}

			void stamp_uncommitted(uint64_t commitSeq) {
				auto stampWorker = [commitSeq](WorkerExecCtx& w) {
					if (!w.m_hasEffects)
						return;
					w.close_cmd_slice();
					for (uint32_t i = (uint32_t)w.m_cmdSlices.size(); i > 0U && w.m_cmdSlices[i - 1U].commitSeq == 0U; --i)
						w.m_cmdSlices[i - 1U].commitSeq = commitSeq;
#if GAIA_OBSERVERS_ENABLED
					for (uint32_t i = (uint32_t)w.m_onSet.size(); i > 0U && w.m_onSet[i - 1U].commitSeq == 0U; --i)
						w.m_onSet[i - 1U].commitSeq = commitSeq;
#endif
				};
				GAIA_FOR(m_workerCnt) stampWorker(m_pWorkers[i]);
				for (auto* pOverflow: m_overflowWorkers) {
					if (pOverflow != nullptr)
						stampWorker(*pOverflow);
				}
			}

			static void drain_pools_to_world(World& world, std::span<ExecPool* const> pools);

		public:
			//! Creates an ExecPool bound to \a world.
			//! \param world Owning world.
			//! \param workerCnt Number of worker slots. When 0, resolved from world's scheduler / ThreadPool.
			explicit ExecPool(World& world, uint32_t workerCnt = 0);

			//! Destroys the pool and all allocated worker arenas (including overflow slots).
			~ExecPool();

			ExecPool(const ExecPool&) = delete;
			ExecPool& operator=(const ExecPool&) = delete;
			ExecPool(ExecPool&&) = delete;
			ExecPool& operator=(ExecPool&&) = delete;

			//! Resizes the worker slot table.
			//! \param workerCnt New worker slot count (clamped to >= 1).
			//! \warning Coordinator-only. Must not be called while an ExecScope is active on world().
			void resize(uint32_t workerCnt);

			//! Ensures at least \a minWorkerCnt fixed slots exist without shrinking existing arenas.
			//! \param minWorkerCnt Minimum required dense worker slot count.
			//! \warning Coordinator-only. Must not be called while an ExecScope is active on world().
			void ensure_workers(uint32_t minWorkerCnt) {
				if (minWorkerCnt > m_workerCnt)
					resize(minWorkerCnt);
			}

			//! Returns the number of fixed dense worker slots.
			//! \return Fixed worker slot count.
			GAIA_NODISCARD uint32_t worker_cnt() const {
				return m_workerCnt;
			}

			//! Returns the WorkerExecCtx for dense index \a workerIdx.
			//! \param workerIdx Dense worker index in `[0, worker_cnt())`.
			//! \return Reference to the cache-line-aligned WorkerExecCtx for \a workerIdx.
			GAIA_NODISCARD WorkerExecCtx& worker(uint32_t workerIdx) {
				GAIA_ASSERT(workerIdx < m_workerCnt);
				return m_pWorkers[workerIdx];
			}

			//! Returns the World this pool is bound to.
			//! \return Reference to the owning World.
			GAIA_NODISCARD World& world() const {
				return *m_pWorld;
			}

			//! Deterministically drains all recorded deferred effects from all worker slots into \a world.
			//!
			//! Applies deferred chunk component versions, sorted-query invalidations, `OnSet` observers,
			//! and `CommandBufferST` slices in `(workOrder, batchIdx, seq)` order.
			//! \param world World receiving the committed effects (must match world()).
			//! \warning Coordinator-only. Call only after all worker threads using this pool have joined
			//!          and \a world is unlocked.
			void drain_to_world(World& world);

			//! Replays and recycles deferred command slices stored on \a world without requiring a pool.
			//! \param world World receiving the committed command slices.
			//! \param pRecyclePool Optional pool belonging to \a world whose empty worker slots may reuse detached command buffers.
			static void drain_pending_cmd_slices(World& world, ExecPool* pRecyclePool);
		};

		//! RAII binding of a WorkerExecCtx to the calling thread.
		//!
		//! External schedulers can bind their worker's WorkerExecCtx once around custom ECS work
		//! (including direct QueryWork::run_range() or retained Query::each() calls on a frozen World)
		//! so deferred chunk versions, sorted invalidations, OnSet observers, and it.cmd_buffer_st()
		//! route into that worker's lock-free arena. Re-entrant and nesting-safe.
		class WorkerBind final {
			WorkerExecCtx* m_pCtx = nullptr;
			WorkerExecCtx* m_pPrevCtx = nullptr;
			uint64_t m_prevSortKey = 0;

		public:
			//! Binds \a ctx to the calling thread and selects \a sortKey as the active batch key.
			//! \param ctx Worker context owned exclusively by this thread during the scope.
			//! \param sortKey Deterministic order key for commands/observers recorded in this scope.
			explicit WorkerBind(WorkerExecCtx& ctx, uint64_t sortKey = 0):
					m_pCtx(&ctx), m_pPrevCtx(detail::defer_context_ref().pWorkerCtx), m_prevSortKey(ctx.active_sort_key()) {
				detail::defer_context_ref().pWorkerCtx = &ctx;
				ctx.begin_batch(sortKey);
			}

			//! Restores the previous thread-local binding and closes any open command slice.
			~WorkerBind() {
				m_pCtx->end_batch();
				m_pCtx->m_activeSortKey = m_prevSortKey;
				detail::defer_context_ref().pWorkerCtx = m_pPrevCtx;
			}

			WorkerBind(const WorkerBind&) = delete;
			WorkerBind& operator=(const WorkerBind&) = delete;
			WorkerBind(WorkerBind&&) = delete;
			WorkerBind& operator=(WorkerBind&&) = delete;
		};

		//----------------------------------------------------------------------
		// ExecPool / WorkerExecCtx / ExecScope inline definitions
		//----------------------------------------------------------------------

		inline CommandBufferST& WorkerExecCtx::cmd_buffer() {
			if GAIA_UNLIKELY (m_pCmdBuf == nullptr) {
				GAIA_ASSERT(m_pWorld != nullptr);
				m_pCmdBuf = cmd_buffer_st_create(*m_pWorld);
			}
			if (!m_sliceOpen) {
				m_sliceOpIdxStart = cmd_buffer_op_cnt(*m_pCmdBuf);
				m_sliceTempIdxStart = cmd_buffer_temp_cnt(*m_pCmdBuf);
				m_sliceOpen = true;
				m_hasEffects = true;
			}
			return *m_pCmdBuf;
		}

		inline ExecPool::ExecPool(World& world, uint32_t workerCnt): m_pWorld(&world) {
			if (workerCnt == 0) {
				const uint32_t schedWorkers = sched_worker_cnt(world.sched());
				workerCnt = schedWorkers != 0 ? schedWorkers : mt::ThreadPool::get().total_workers();
			}
			alloc_workers(workerCnt);
		}

		inline ExecPool::~ExecPool() {
			if (m_pWorld != nullptr) {
				const auto idx = core::get_index(m_pWorld->m_pendingExecPools, this);
				if (idx != BadIndex)
					m_pWorld->m_pendingExecPools.erase(m_pWorld->m_pendingExecPools.begin() + idx);
			}
			free_workers();
		}

		inline void ExecPool::resize(uint32_t workerCnt) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(!m_pWorld->frozen());
			GAIA_ASSERT(m_pWorld->m_deferredExecCount == 0);
			const uint32_t target = core::get_max(1U, workerCnt);
			if (target == m_workerCnt)
				return;
			free_workers();
			alloc_workers(target);
		}

		inline void ExecPool::drain_to_world(World& world) {
			GAIA_ASSERT(m_pWorld == &world);
			GAIA_ASSERT(!world.locked());

			// Quick scan: check whether any worker recorded any deferred effect.
			if (!has_effects() && world.m_pendingCmdSlices.empty())
				return;

			auto forEachWorker = [&](auto&& fn) {
				GAIA_FOR(m_workerCnt) {
					if (m_pWorkers[i].m_hasEffects)
						fn(m_pWorkers[i]);
				}
				for (auto* pOverflow: m_overflowWorkers) {
					if (pOverflow != nullptr && pOverflow->m_hasEffects)
						fn(*pOverflow);
				}
			};

			// 1. Close open command slices and publish component versions (never touching versions[0]).
			forEachWorker([](WorkerExecCtx& w) {
				w.close_cmd_slice();
				for (const auto& item: w.m_versions) {
					for (auto mask = item.mask; mask != 0; mask &= mask - 1) {
						auto& slot = item.pVersions[GAIA_CTZ(mask) + 1];
						if (version_changed(item.version, slot))
							slot = item.version;
					}
				}
				w.m_versions.clear();
			});

			// 2. Invalidate sorted queries before any observer can run a sorted query.
			forEachWorker([&](WorkerExecCtx& w) {
				for (auto entity: w.m_sortInv)
					world_invalidate_sorted_queries_for_entity(world, entity);
				w.m_sortInv.clear();
			});

			// 3. Detach pending command slices/buffers BEFORE invoking OnSet observers so observers
			//    that re-enter ExecScope or Query::each(..., Parallel) see completely clean worker arenas.
			auto localCmdSlices = GAIA_MOV(m_drainCmdSlices);
			auto localCmdBufs = GAIA_MOV(m_drainCmdBufs);
			const bool hadParkedSlices = !world.m_pendingCmdSlices.empty();
			if (hadParkedSlices) {
				for (const auto& s: world.m_pendingCmdSlices)
					localCmdSlices.push_back(s);
				for (auto* pBuf: world.m_pendingCmdBufs)
					localCmdBufs.push_back(pBuf);
				world.m_pendingCmdSlices.clear();
				world.m_pendingCmdBufs.clear();
			}
			uint64_t drainCommitSeq = 0U;
			bool hasUnstampedSlices = false;
			forEachWorker([&](WorkerExecCtx& w) {
				if (w.m_cmdSlices.empty())
					return;
				GAIA_ASSERT(w.m_pCmdBuf != nullptr);
				auto* pBuf = w.m_pCmdBuf;
				w.m_pCmdBuf = nullptr;
				localCmdBufs.push_back(pBuf);
				for (const auto& rec: w.m_cmdSlices) {
					uint64_t commitSeq = rec.commitSeq;
					if (commitSeq == 0U) {
						if (hadParkedSlices) {
							if (drainCommitSeq == 0U)
								drainCommitSeq = ++world.m_execCommitSeq;
							commitSeq = drainCommitSeq;
						} else {
							hasUnstampedSlices = true;
						}
					}
					localCmdSlices.push_back({commitSeq, rec.sortKey, rec.seq, pBuf, rec.slice});
				}
				w.m_cmdSlices.clear();
			});

			// 4. Collect and sort OnSet notifications, clearing worker queues before callbacks run.
#if GAIA_OBSERVERS_ENABLED
			auto localOnSet = GAIA_MOV(m_drainOnSet);
			forEachWorker([&](WorkerExecCtx& w) {
				if (!w.m_onSet.empty()) {
					const auto oldSize = localOnSet.size();
					localOnSet.resize(oldSize + w.m_onSet.size(), cnt::ResizePolicy::Scale);
					GAIA_EACH(w.m_onSet) localOnSet[oldSize + i] = w.m_onSet[i];
					w.m_onSet.clear();
				}
				w.m_seqCounter = 0;
				w.m_hasEffects = false;
			});

			if (!localOnSet.empty()) {
				// Reserve this drain's commit sequence before observers can lock the world and commit newer scopes.
				if (hasUnstampedSlices && drainCommitSeq == 0U)
					drainCommitSeq = ++world.m_execCommitSeq;
				if (localOnSet.size() > 1) {
					core::sort(
							localOnSet.begin(), localOnSet.end(),
							[](const WorkerExecCtx::OnSetRecord& a, const WorkerExecCtx::OnSetRecord& b) {
								if (a.commitSeq != b.commitSeq)
									return a.commitSeq < b.commitSeq;
								if (a.sortKey != b.sortKey)
									return a.sortKey < b.sortKey;
								return a.seq < b.seq;
							});
				}
				for (const auto& rec: localOnSet)
					world_notify_on_set_entity(world, rec.term, rec.entity);
			}
			localOnSet.clear();
			if (m_drainOnSet.capacity() < localOnSet.capacity())
				m_drainOnSet = GAIA_MOV(localOnSet);
#else
			forEachWorker([](WorkerExecCtx& w) {
				w.m_seqCounter = 0;
				w.m_hasEffects = false;
			});
#endif

			auto returnScratch = [&]() {
				localCmdSlices.clear();
				localCmdBufs.clear();
				if (m_drainCmdSlices.capacity() < localCmdSlices.capacity())
					m_drainCmdSlices = GAIA_MOV(localCmdSlices);
				if (m_drainCmdBufs.capacity() < localCmdBufs.capacity())
					m_drainCmdBufs = GAIA_MOV(localCmdBufs);
			};

			if (localCmdSlices.empty()) {
				returnScratch();
				return;
			}

			// Observer callbacks may have locked the world or prepared new work; defer command replay until unlocked.
			if (world.locked()) {
				for (auto& s: localCmdSlices) {
					if (s.commitSeq == 0U) {
						if (drainCommitSeq == 0U)
							drainCommitSeq = ++world.m_execCommitSeq;
						s.commitSeq = drainCommitSeq;
					}
					world.m_pendingCmdSlices.push_back(s);
				}
				for (auto* pBuf: localCmdBufs)
					world.m_pendingCmdBufs.push_back(pBuf);
				world.m_pendingExecDrain = true;
				returnScratch();
				return;
			}

			// 5. Deterministically replay command slices in exact (commitSeq, workOrder, batchIdx, seq) order.
			if (localCmdSlices.size() > 1) {
				core::sort(
						localCmdSlices.begin(), localCmdSlices.end(),
						[](const World::PendingCmdSlice& a, const World::PendingCmdSlice& b) {
							if (a.commitSeq != b.commitSeq)
								return a.commitSeq < b.commitSeq;
							if (a.sortKey != b.sortKey)
								return a.sortKey < b.sortKey;
							return a.seq < b.seq;
						});
			}
			for (const auto& item: localCmdSlices)
				cmd_buffer_commit_slice(*item.pCmdBuf, item.slice);

			// Clear and recycle detached command buffers back into empty worker slots, destroying surplus buffers.
			uint32_t workerSlot = 0;
			uint32_t overflowSlot = 0;
			for (auto* pBuf: localCmdBufs) {
				cmd_buffer_clear(*pBuf);
				while (workerSlot < m_workerCnt && m_pWorkers[workerSlot].m_pCmdBuf != nullptr)
					++workerSlot;
				if (workerSlot < m_workerCnt) {
					m_pWorkers[workerSlot].m_pCmdBuf = pBuf;
					++workerSlot;
					continue;
				}
				while (overflowSlot < m_overflowWorkers.size() &&
							 (m_overflowWorkers[overflowSlot] == nullptr || m_overflowWorkers[overflowSlot]->m_pCmdBuf != nullptr))
					++overflowSlot;
				if (overflowSlot < m_overflowWorkers.size()) {
					m_overflowWorkers[overflowSlot]->m_pCmdBuf = pBuf;
					++overflowSlot;
					continue;
				}
				cmd_buffer_destroy(*pBuf);
			}
			returnScratch();
		}

		inline void ExecPool::drain_pools_to_world(World& world, std::span<ExecPool* const> pools) {
			GAIA_ASSERT(!world.locked());

			cnt::darray_ext<ExecPool*, 8> activePools;
			for (auto* pPool: pools) {
				if (pPool != nullptr && !core::has(activePools, pPool) && pPool->has_effects())
					activePools.push_back(pPool);
			}

			if (activePools.empty()) {
				if (!world.m_pendingCmdSlices.empty())
					drain_pending_cmd_slices(world, world.m_pDefaultExecPool);
				return;
			}

			if (activePools.size() == 1U) {
				activePools[0]->drain_to_world(world);
				return;
			}

			auto forEachPoolWorker = [&](auto&& fn) {
				GAIA_EACH(activePools) {
					auto& pool = *activePools[i];
					const uint32_t poolOrder = (uint32_t)i + 1U;
					GAIA_FOR_(pool.m_workerCnt, wIdx) {
						if (pool.m_pWorkers[wIdx].m_hasEffects)
							fn(poolOrder, pool.m_pWorkers[wIdx]);
					}
					for (auto* pOverflow: pool.m_overflowWorkers) {
						if (pOverflow != nullptr && pOverflow->m_hasEffects)
							fn(poolOrder, *pOverflow);
					}
				}
			};

			// 1. Close open command slices and publish component versions across all active pools.
			forEachPoolWorker([](uint32_t, WorkerExecCtx& w) {
				w.close_cmd_slice();
				for (const auto& item: w.m_versions) {
					for (auto mask = item.mask; mask != 0; mask &= mask - 1) {
						auto& slot = item.pVersions[GAIA_CTZ(mask) + 1];
						if (version_changed(item.version, slot))
							slot = item.version;
					}
				}
				w.m_versions.clear();
			});

			// 2. Invalidate sorted queries before any observer runs.
			forEachPoolWorker([&](uint32_t, WorkerExecCtx& w) {
				for (auto entity: w.m_sortInv)
					world_invalidate_sorted_queries_for_entity(world, entity);
				w.m_sortInv.clear();
			});

			// 3. Detach pending command slices and buffers from all active pools before observers run.
			struct MergedCmdSlice {
				World::PendingCmdSlice item;
				uint32_t poolOrder;
			};
			cnt::darray<MergedCmdSlice> localCmdSlices;
			cnt::darray<CommandBufferST*> localCmdBufs;
			const bool hadParkedSlices = !world.m_pendingCmdSlices.empty();
			if (hadParkedSlices) {
				for (const auto& s: world.m_pendingCmdSlices)
					localCmdSlices.push_back({s, 0U});
				for (auto* pBuf: world.m_pendingCmdBufs)
					localCmdBufs.push_back(pBuf);
				world.m_pendingCmdSlices.clear();
				world.m_pendingCmdBufs.clear();
			}
			uint64_t drainCommitSeq = 0U;
			bool hasUnstampedSlices = false;
			forEachPoolWorker([&](uint32_t poolOrder, WorkerExecCtx& w) {
				if (w.m_cmdSlices.empty())
					return;
				GAIA_ASSERT(w.m_pCmdBuf != nullptr);
				auto* pBuf = w.m_pCmdBuf;
				w.m_pCmdBuf = nullptr;
				localCmdBufs.push_back(pBuf);
				for (const auto& rec: w.m_cmdSlices) {
					uint64_t commitSeq = rec.commitSeq;
					if (commitSeq == 0U) {
						if (hadParkedSlices) {
							if (drainCommitSeq == 0U)
								drainCommitSeq = ++world.m_execCommitSeq;
							commitSeq = drainCommitSeq;
						} else {
							hasUnstampedSlices = true;
						}
					}
					localCmdSlices.push_back({{commitSeq, rec.sortKey, rec.seq, pBuf, rec.slice}, poolOrder});
				}
				w.m_cmdSlices.clear();
			});

			// 4. Collect, globally sort, and dispatch OnSet notifications after clearing worker queues.
#if GAIA_OBSERVERS_ENABLED
			struct MergedOnSet {
				WorkerExecCtx::OnSetRecord rec;
				uint32_t poolOrder;
			};
			cnt::darray<MergedOnSet> localOnSet;
			forEachPoolWorker([&](uint32_t poolOrder, WorkerExecCtx& w) {
				for (const auto& rec: w.m_onSet)
					localOnSet.push_back({rec, poolOrder});
				w.m_onSet.clear();
				w.m_seqCounter = 0;
				w.m_hasEffects = false;
			});

			if (!localOnSet.empty()) {
				// Reserve this drain's commit sequence before observers can lock the world and commit newer scopes.
				if (hasUnstampedSlices && drainCommitSeq == 0U)
					drainCommitSeq = ++world.m_execCommitSeq;
				if (localOnSet.size() > 1) {
					core::sort(localOnSet.begin(), localOnSet.end(), [](const MergedOnSet& a, const MergedOnSet& b) {
						if (a.rec.commitSeq != b.rec.commitSeq)
							return a.rec.commitSeq < b.rec.commitSeq;
						if (a.rec.sortKey != b.rec.sortKey)
							return a.rec.sortKey < b.rec.sortKey;
						if (a.poolOrder != b.poolOrder)
							return a.poolOrder < b.poolOrder;
						return a.rec.seq < b.rec.seq;
					});
				}
				for (const auto& entry: localOnSet)
					world_notify_on_set_entity(world, entry.rec.term, entry.rec.entity);
			}
#else
			forEachPoolWorker([](uint32_t, WorkerExecCtx& w) {
				w.m_seqCounter = 0;
				w.m_hasEffects = false;
			});
#endif

			if (localCmdSlices.empty())
				return;

			// Observer callbacks may have locked the world; park detached slices until unlocked.
			if (world.locked()) {
				for (auto& entry: localCmdSlices) {
					if (entry.item.commitSeq == 0U) {
						if (drainCommitSeq == 0U)
							drainCommitSeq = ++world.m_execCommitSeq;
						entry.item.commitSeq = drainCommitSeq;
					}
					world.m_pendingCmdSlices.push_back(entry.item);
				}
				for (auto* pBuf: localCmdBufs)
					world.m_pendingCmdBufs.push_back(pBuf);
				world.m_pendingExecDrain = true;
				return;
			}

			// 5. Replay command slices in global (commitSeq, sortKey, poolOrder, seq) order.
			if (localCmdSlices.size() > 1) {
				core::sort(localCmdSlices.begin(), localCmdSlices.end(), [](const MergedCmdSlice& a, const MergedCmdSlice& b) {
					if (a.item.commitSeq != b.item.commitSeq)
						return a.item.commitSeq < b.item.commitSeq;
					if (a.item.sortKey != b.item.sortKey)
						return a.item.sortKey < b.item.sortKey;
					if (a.poolOrder != b.poolOrder)
						return a.poolOrder < b.poolOrder;
					return a.item.seq < b.item.seq;
				});
			}
			for (const auto& entry: localCmdSlices)
				cmd_buffer_commit_slice(*entry.item.pCmdBuf, entry.item.slice);

			// Recycle buffers into the world's default pool (if present) and destroy surplus buffers so
			// custom pools destroyed during observer callbacks cannot dangle.
			auto* pRecyclePool = world.m_pDefaultExecPool;
			uint32_t workerSlot = 0;
			uint32_t overflowSlot = 0;
			for (auto* pBuf: localCmdBufs) {
				cmd_buffer_clear(*pBuf);
				if (pRecyclePool != nullptr) {
					while (workerSlot < pRecyclePool->m_workerCnt && pRecyclePool->m_pWorkers[workerSlot].m_pCmdBuf != nullptr)
						++workerSlot;
					if (workerSlot < pRecyclePool->m_workerCnt) {
						pRecyclePool->m_pWorkers[workerSlot].m_pCmdBuf = pBuf;
						++workerSlot;
						continue;
					}
					while (overflowSlot < pRecyclePool->m_overflowWorkers.size() &&
								 (pRecyclePool->m_overflowWorkers[overflowSlot] == nullptr ||
									pRecyclePool->m_overflowWorkers[overflowSlot]->m_pCmdBuf != nullptr))
						++overflowSlot;
					if (overflowSlot < pRecyclePool->m_overflowWorkers.size()) {
						pRecyclePool->m_overflowWorkers[overflowSlot]->m_pCmdBuf = pBuf;
						++overflowSlot;
						continue;
					}
				}
				cmd_buffer_destroy(*pBuf);
			}
		}

		inline void ExecPool::drain_pending_cmd_slices(World& world, ExecPool* pRecyclePool) {
			GAIA_ASSERT(pRecyclePool == nullptr || pRecyclePool->m_pWorld == &world);
			if (world.locked() || world.m_pendingCmdSlices.empty())
				return;

			auto localCmdSlices = GAIA_MOV(world.m_pendingCmdSlices);
			auto localCmdBufs = GAIA_MOV(world.m_pendingCmdBufs);

			if (localCmdSlices.size() > 1) {
				core::sort(
						localCmdSlices.begin(), localCmdSlices.end(),
						[](const World::PendingCmdSlice& a, const World::PendingCmdSlice& b) {
							if (a.commitSeq != b.commitSeq)
								return a.commitSeq < b.commitSeq;
							if (a.sortKey != b.sortKey)
								return a.sortKey < b.sortKey;
							return a.seq < b.seq;
						});
			}
			for (const auto& item: localCmdSlices)
				cmd_buffer_commit_slice(*item.pCmdBuf, item.slice);

			uint32_t workerSlot = 0;
			uint32_t overflowSlot = 0;
			for (auto* pBuf: localCmdBufs) {
				cmd_buffer_clear(*pBuf);
				if (pRecyclePool != nullptr) {
					while (workerSlot < pRecyclePool->m_workerCnt && pRecyclePool->m_pWorkers[workerSlot].m_pCmdBuf != nullptr)
						++workerSlot;
					if (workerSlot < pRecyclePool->m_workerCnt) {
						pRecyclePool->m_pWorkers[workerSlot].m_pCmdBuf = pBuf;
						++workerSlot;
						continue;
					}
					while (overflowSlot < pRecyclePool->m_overflowWorkers.size() &&
								 (pRecyclePool->m_overflowWorkers[overflowSlot] == nullptr ||
									pRecyclePool->m_overflowWorkers[overflowSlot]->m_pCmdBuf != nullptr))
						++overflowSlot;
					if (overflowSlot < pRecyclePool->m_overflowWorkers.size()) {
						pRecyclePool->m_overflowWorkers[overflowSlot]->m_pCmdBuf = pBuf;
						++overflowSlot;
						continue;
					}
				}
				cmd_buffer_destroy(*pBuf);
			}
		}

		//! \cond INTERNAL
		namespace detail {
			inline void exec_pool_destroy(ExecPool*& pPool) {
				delete pPool;
				pPool = nullptr;
			}

			inline ExecPool& world_default_exec_pool(World& world) {
				const uint32_t schedWorkers = sched_worker_cnt(world.sched());
				const uint32_t desired = core::get_max(1U, schedWorkers != 0 ? schedWorkers : mt::ThreadPool::get().total_workers());
				if (world.m_pDefaultExecPool == nullptr) {
					world.m_pDefaultExecPool = new ExecPool(world, desired);
				} else if (
						!world.frozen() && world.m_deferredExecCount == 0 && !world.m_pendingExecDrain &&
						world.m_pDefaultExecPool->worker_cnt() < desired) {
					world.m_pDefaultExecPool->resize(desired);
				}
				return *world.m_pDefaultExecPool;
			}

			inline CommandBufferST* defer_query_cmd_buffer(World& world) {
				if (!world.m_deferredExecActive)
					return nullptr;
				auto* pCtx = defer_context_ref().pWorkerCtx;
				if (pCtx == nullptr || pCtx->world() != &world)
					return nullptr;
				return &pCtx->cmd_buffer();
			}

			inline bool defer_chunk_version(World& world, uint32_t* pVersions, uint32_t component, uint32_t version) {
				// Ordinary serial writes pay one predictable bool branch and zero TLS access.
				if (!world.m_deferredExecActive)
					return false;
				auto* pCtx = defer_context_ref().pWorkerCtx;
				if (pCtx == nullptr || pCtx->world() != &world)
					return false;
				pCtx->record_version(pVersions, component, version);
				return true;
			}

			inline bool worker_exec_try_record_on_set(World& world, Entity term, Entity entity) {
#if GAIA_OBSERVERS_ENABLED
				auto* pCtx = defer_context_ref().pWorkerCtx;
				if (pCtx != nullptr && pCtx->world() == &world) {
					pCtx->record_on_set(term, entity);
					return true;
				}
				return false;
#else
				(void)world;
				(void)term;
				(void)entity;
				return false;
#endif
			}

			inline bool worker_exec_try_record_on_set_range(World& world, Entity term, std::span<const Entity> entities) {
#if GAIA_OBSERVERS_ENABLED
				auto* pCtx = defer_context_ref().pWorkerCtx;
				if (pCtx != nullptr && pCtx->world() == &world) {
					for (auto entity: entities)
						pCtx->record_on_set(term, entity);
					return true;
				}
				return false;
#else
				(void)world;
				(void)term;
				(void)entities;
				return false;
#endif
			}

			inline bool worker_exec_try_record_sort_inv(World& world, Entity entity) {
				auto* pCtx = defer_context_ref().pWorkerCtx;
				if (pCtx != nullptr && pCtx->world() == &world) {
					pCtx->record_sort_inv(entity);
					return true;
				}
				return false;
			}

			inline ExecJobTicket exec_job_begin(World& world) {
				ExecJobTicket ticket{};
				if (auto* pScope = world.m_execScope) {
					ticket.pPool = pScope->m_pPool;
					ticket.pScope = pScope;
					ticket.workOrder = pScope->next_work_order();
					ticket.enrolledInScope = true;
					++pScope->m_pendingJobs;
				} else {
					ticket.pPool = &world_default_exec_pool(world);
					ticket.workOrder = ++world.m_unscopedWorkOrder;
					ticket.enrolledInScope = false;
				}
				if (world.m_deferredExecCount++ == 0)
					world.m_deferredExecActive = true;
				return ticket;
			}

			inline void exec_drain_world_pending(World& world) {
				while (!world.locked() &&
							 (world.m_pendingExecDrain || !world.m_pendingCmdSlices.empty() || !world.m_pendingExecPools.empty())) {
					world.m_pendingExecDrain = false;
					cnt::darray_ext<ExecPool*, 8> pools;
					for (auto* pPool: world.m_pendingExecPools) {
						if (pPool != nullptr && !core::has(pools, pPool))
							pools.push_back(pPool);
					}
					if (world.m_pDefaultExecPool != nullptr && !core::has(pools, world.m_pDefaultExecPool))
						pools.push_back(world.m_pDefaultExecPool);
					world.m_pendingExecPools.clear();
					ExecPool::drain_pools_to_world(world, std::span<ExecPool* const>(pools.data(), pools.size()));
					if (!world.locked() && !world.m_pendingCmdSlices.empty())
						ExecPool::drain_pending_cmd_slices(world, world.m_pDefaultExecPool);
				}
			}

			inline void exec_job_end(World& world, const ExecJobTicket& ticket) {
				GAIA_ASSERT(world.m_deferredExecCount != 0);
				if (--world.m_deferredExecCount == 0)
					world.m_deferredExecActive = false;

				if (ticket.enrolledInScope) {
					GAIA_ASSERT(ticket.pScope != nullptr);
					GAIA_ASSERT(ticket.pScope->m_pendingJobs != 0);
					--ticket.pScope->m_pendingJobs;
					return;
				}

				if (world.m_frozen) {
					// This unscoped job locked the World before ExecScope froze it, so its unlock()
					// returned early under m_frozen. Apply the owed unlock when ExecScope unfreezes.
					++world.m_frozenDeferredUnlocks;
				}

				if (world.locked()) {
					if (ticket.pPool != nullptr) {
						// Never touch worker arenas while sibling deferred jobs may still be recording into the pool.
						if (world.m_deferredExecCount == 0)
							ticket.pPool->stamp_uncommitted(++world.m_execCommitSeq);
						if (!core::has(world.m_pendingExecPools, ticket.pPool))
							world.m_pendingExecPools.push_back(ticket.pPool);
					}
					world.m_pendingExecDrain = true;
					return;
				}

				if (!world.m_pendingExecPools.empty() || world.m_pendingExecDrain || !world.m_pendingCmdSlices.empty()) {
					if (ticket.pPool != nullptr) {
						ticket.pPool->stamp_uncommitted(++world.m_execCommitSeq);
						if (!core::has(world.m_pendingExecPools, ticket.pPool))
							world.m_pendingExecPools.push_back(ticket.pPool);
					}
					exec_drain_world_pending(world);
				} else if (ticket.pPool != nullptr) {
					ticket.pPool->drain_to_world(world);
					if (!world.locked() &&
							(!world.m_pendingExecPools.empty() || world.m_pendingExecDrain || !world.m_pendingCmdSlices.empty()))
						exec_drain_world_pending(world);
				}
			}

			inline ExecWorkerLease exec_worker_acquire(World& world, ExecPool& pool, uint32_t hintWorkerIdx) {
				ExecWorkerLease lease{};
				lease.pPool = &pool;
				lease.pPrevCtx = defer_context_ref().pWorkerCtx;

				// Re-entrant nested execution on the same thread reuses its already-bound WorkerExecCtx.
				if (lease.pPrevCtx != nullptr && lease.pPrevCtx->world() == &world) {
					lease.pCtx = lease.pPrevCtx;
					lease.prevSortKey = lease.pCtx->active_sort_key();
					lease.claimed = false;
					return lease;
				}

				WorkerExecCtx* pSelected = nullptr;
				const uint32_t count = pool.m_workerCnt;

				// Fast path: dense worker index supplied by the scheduler.
				if (hintWorkerIdx < count) {
					auto& candidate = pool.m_pWorkers[hintWorkerIdx];
					uint8_t expected = 0;
					if GAIA_LIKELY (candidate.m_claimed.compare_exchange_strong(
															expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
						pSelected = &candidate;
					}
				}

				// Fallback: lock-free probe across pool slots for external schedulers without worker_idx().
				if (pSelected == nullptr && count != 0) {
					static std::atomic_uint32_t s_probeSeed{0};
					static thread_local uint32_t tl_probeStart = s_probeSeed.fetch_add(1, std::memory_order_relaxed);
					const uint32_t start = tl_probeStart % count;
					for (uint32_t i = 0; i < count; ++i) {
						auto& candidate = pool.m_pWorkers[(start + i) % count];
						uint8_t expected = 0;
						if (candidate.m_claimed.compare_exchange_strong(
										expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
							pSelected = &candidate;
							break;
						}
					}
				}

				// Overflow fallback when more external threads enter concurrently than pool.worker_cnt().
				if (pSelected == nullptr) {
					core::lock_scope lock(pool.m_overflowLock);
					for (auto* pOverflow: pool.m_overflowWorkers) {
						uint8_t expected = 0;
						if (pOverflow->m_claimed.compare_exchange_strong(
										expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
							pSelected = pOverflow;
							break;
						}
					}
					if (pSelected == nullptr) {
						auto* pFresh = mem::AllocHelper::alloc_alig<WorkerExecCtx>(alignof(WorkerExecCtx), 1);
						new (pFresh) WorkerExecCtx();
						pFresh->init(world, count + (uint32_t)pool.m_overflowWorkers.size());
						pFresh->m_claimed.store(1, std::memory_order_relaxed);
						pool.m_overflowWorkers.push_back(pFresh);
						pSelected = pFresh;
					}
				}

				lease.pCtx = pSelected;
				lease.prevSortKey = pSelected->active_sort_key();
				lease.claimed = true;
				defer_context_ref().pWorkerCtx = pSelected;
				return lease;
			}

			inline void exec_worker_set_batch(WorkerExecCtx& ctx, uint64_t sortKey) {
				ctx.begin_batch(sortKey);
			}

			inline void exec_worker_release(ExecWorkerLease& lease) {
				if (lease.pCtx == nullptr)
					return;
				lease.pCtx->end_batch();
				lease.pCtx->m_activeSortKey = lease.prevSortKey;
				defer_context_ref().pWorkerCtx = lease.pPrevCtx;
				if (lease.claimed)
					lease.pCtx->m_claimed.store(0, std::memory_order_release);
				lease.pCtx = nullptr;
				lease.claimed = false;
			}
		} // namespace detail
		//! \endcond

		inline ExecScope::ExecScope(World& world, ExecScopeDesc desc): m_pWorld(&world) {
			GAIA_ASSERT(world.m_execScope == nullptr && "Nested ExecScope on one World is not supported");
			m_pPool = desc.pPool != nullptr ? desc.pPool : &detail::world_default_exec_pool(world);
			GAIA_ASSERT(&m_pPool->world() == &world && "ExecPool must belong to the same World as ExecScope");
			if (desc.syncQueries)
				world.sync_queries();
			update_version(world.m_worldVersion);
			world.lock();
			world.m_execScope = this;
			world.m_frozen = true;
			if (m_pPool == world.m_pDefaultExecPool && world.m_deferredExecCount != 0) {
				m_nextWorkOrder.store(world.m_unscopedWorkOrder, std::memory_order_relaxed);
				m_seededFromUnscoped = true;
			}
			if (world.m_deferredExecCount++ == 0)
				world.m_deferredExecActive = true;
		}

		inline ExecScope::~ExecScope() {
			const bool completed = commit();
			GAIA_ASSERT(completed);
			(void)completed;
		}

		inline bool ExecScope::commit() {
			if (m_pWorld == nullptr)
				return true;
			if (m_pendingJobs != 0)
				return false;

			auto& world = *m_pWorld;
			GAIA_ASSERT(world.m_execScope == this);
			if (m_seededFromUnscoped) {
				world.m_unscopedWorkOrder = m_nextWorkOrder.load(std::memory_order_relaxed);
				m_seededFromUnscoped = false;
			}
			world.m_execScope = nullptr;
			world.m_frozen = false;
			m_pWorld = nullptr;

			GAIA_ASSERT(world.m_deferredExecCount != 0);
			if (--world.m_deferredExecCount == 0)
				world.m_deferredExecActive = false;

			world.unlock();
			// Unscoped jobs finalized during this scope precede its commit, so stamp their effects first.
			if (world.m_frozenDeferredUnlocks != 0 && world.m_deferredExecCount == 0 &&
					m_pPool != world.m_pDefaultExecPool && world.m_pDefaultExecPool != nullptr)
				world.m_pDefaultExecPool->stamp_uncommitted(++world.m_execCommitSeq);
			while (world.m_frozenDeferredUnlocks != 0) {
				--world.m_frozenDeferredUnlocks;
				world.unlock();
			}

			if (world.locked()) {
				// An outer structural lock or unscoped job is still active; defer drain until unlocked.
				if (m_pPool != nullptr) {
					if (world.m_deferredExecCount == 0 || m_pPool != world.m_pDefaultExecPool)
						m_pPool->stamp_uncommitted(++world.m_execCommitSeq);
					if (!core::has(world.m_pendingExecPools, m_pPool))
						world.m_pendingExecPools.push_back(m_pPool);
					world.m_pendingExecDrain = true;
				}
				return true;
			}

			if (!world.m_pendingExecPools.empty() || world.m_pendingExecDrain || !world.m_pendingCmdSlices.empty()) {
				if (m_pPool != nullptr) {
					m_pPool->stamp_uncommitted(++world.m_execCommitSeq);
					if (!core::has(world.m_pendingExecPools, m_pPool))
						world.m_pendingExecPools.push_back(m_pPool);
				}
				detail::exec_drain_world_pending(world);
			} else {
				world.m_pendingExecDrain = false;
				if (m_pPool != nullptr)
					m_pPool->drain_to_world(world);
				if (!world.locked() &&
						(!world.m_pendingExecPools.empty() || world.m_pendingExecDrain || !world.m_pendingCmdSlices.empty()))
					detail::exec_drain_world_pending(world);
			}
			if (!world.locked()) {
				commit_cmd_buffer_st(world);
				commit_cmd_buffer_mt(world);
			}
			return true;
		}

		//----------------------------------------------------------------------
		// QueryWork — reusable, scheduler-agnostic prepared query snapshot
		//----------------------------------------------------------------------

		//! Reusable, scheduler-agnostic snapshot of matched chunk/row ranges and pre-bound
		//! inherited/sparse metadata for one Query.
		//!
		//! Capacity is retained across frames (reset() clears references without freeing buffers),
		//! allowing external threading systems (Taskflow, EnkiTS, TBB, OpenMP, custom fiber pools)
		//! to partition batches by row count and invoke run_range() on any thread inside an ExecScope.
		class QueryWork final {
			using QueryImpl = detail::QueryImpl;

			QueryImpl* m_pQuery = nullptr;
			World* m_pWorld = nullptr;
			const QueryCtx::Data* m_pQueryData = nullptr;
			void* m_pUserCtx = nullptr;
			Constraints m_constraints = Constraints::EnabledOnly;
			uint32_t m_workOrder = 0;
			uint32_t m_entityCnt = 0;
#if GAIA_ASSERT_ENABLED
			uint64_t m_structuralEpoch = 0;
#endif
			cnt::darray<QueryImpl::QueryJobBatchData> m_batches;
			cnt::darray<QueryImpl::QueryJobFieldMapping> m_fieldMappings;
			cnt::darray<QueryImpl::QueryJobArgData> m_argData;
			TypedQueryExecState m_typedState{};
			bool m_hasTypedState = false;
			bool m_hasInheritedBindings = false;

			QueryJobStatus prepare_inter(
					Query& query, QueryPrepareDesc desc, const TypedQueryExecState* typedState, uint32_t typedArgCount,
					void (*prepareArgs)(
							World&, const QueryImpl::ChunkBatch&, const TypedQueryExecState&,
							cnt::darray<QueryImpl::QueryJobArgData>&)) {
				reset();

				m_pQuery = &query;
				m_pWorld = query.m_storage.world();
				m_pUserCtx = query.m_ctx;
				m_constraints = desc.constraints;

				auto& queryInfo = query.fetch();
				m_pQueryData = &queryInfo.ctx().data;
				query.match_all(queryInfo);
				query.sync_uncached_caches(queryInfo);
				const auto plan = query.prepare_query_plan(queryInfo, desc.constraints);
				if (plan.mode == QueryImpl::QueryPlanMode::Empty) {
					query.m_changedWorldVersion = *query.m_worldVersion;
					return QueryJobStatus::Empty;
				}

				if (!m_pWorld->frozen())
					::gaia::ecs::update_version(*query.m_worldVersion);

				query.m_batches.clear();
				if (plan.mode == QueryImpl::QueryPlanMode::EntitySeed) {
					QueryImpl::DirectQueryScratchScope scratchScope;
					const auto seedInfo = query.build_direct_entity_seed(*m_pWorld, queryInfo, scratchScope.scratch);
					for (auto entity: scratchScope.scratch.entities) {
						if (!query.match_direct_entity_constraints(*m_pWorld, queryInfo, entity, desc.constraints))
							continue;
						if (!query.match_direct_entity_terms(*m_pWorld, entity, queryInfo, seedInfo))
							continue;

						const auto& ec = ::gaia::ecs::fetch(*m_pWorld, entity);
						if (typedState != nullptr && !query.m_batches.empty()) {
							auto& previous = query.m_batches.back();
							if (previous.pChunk == ec.pChunk && previous.to == ec.row) {
								previous.to = (uint16_t)(ec.row + 1);
								continue;
							}
						}
						query.m_batches.push_back(
								{ec.pArchetype, ec.pChunk, nullptr, queryInfo.inherited_data_view(ec.pArchetype), 0, ec.row,
								 (uint16_t)(ec.row + 1)});
					}
				} else if ((plan.flags & QueryImpl::QueryPlanFlag_Filtered) != 0)
					query.template collect_runtime_parallel_batches<true>(queryInfo, plan, desc.constraints);
				else
					query.template collect_runtime_parallel_batches<false>(queryInfo, plan, desc.constraints);

				// Fast path: when every typed argument lives directly as a dense chunk column on every matched archetype,
				// skip the O(entities) override scan and per-batch inherited arg bindings completely.
				const bool allTypedDirect =
						typedState != nullptr && !query.m_batches.empty() &&
						detail::batches_have_all_typed_args_direct(
								*m_pWorld, *typedState,
								std::span<const QueryImpl::ChunkBatch>{query.m_batches.data(), query.m_batches.size()});
				auto* effectivePrepareArgs = allTypedDirect ? nullptr : prepareArgs;

				// Missing writable inherited overrides are rejected before workers start.
				if (!allTypedDirect && typedState != nullptr && typedState->hasInheritedTerms && typedState->hasWriteArgs) {
					for (const auto& batch: query.m_batches) {
						const auto entities = batch.pChunk->entity_view();
						for (uint32_t row = batch.from; row < batch.to; ++row) {
							const auto entity = entities[row];
							for (uint32_t i = 0; i < typedState->argCount; ++i) {
								if (typedState->writeFlags[i]) {
									const Entity ownerCheck =
											typedState->srcEntities[i] != EntityBad ? typedState->srcEntities[i] : entity;
									if (!world_has_entity_term_direct(*m_pWorld, ownerCheck, typedState->argIds[i])) {
										query.m_batches.clear();
										return QueryJobStatus::MissingOverride;
									}
								}
							}
						}
					}
				}

				if (query.m_batches.empty()) {
					query.m_changedWorldVersion = *query.m_worldVersion;
					return QueryJobStatus::Empty;
				}

				const auto batchCount = (uint32_t)query.m_batches.size();
				m_batches.resize(batchCount, cnt::ResizePolicy::Scale);

				uint32_t mappingCount = 0;
				uint32_t totalEntities = 0;
				for (const auto& b: query.m_batches) {
					mappingCount += (b.pCompIndices == nullptr) ? 1U : 0U;
					totalEntities += (uint32_t)(b.to - b.from);
				}
				m_entityCnt = totalEntities;
				m_fieldMappings.resize(mappingCount, cnt::ResizePolicy::Scale);
				if (effectivePrepareArgs != nullptr)
					m_argData.reserve(batchCount * typedArgCount);

				uint32_t mappingIdx = 0;
				GAIA_FOR(batchCount) {
					auto& dst = m_batches[i];
					dst.batch = query.m_batches[i];
					dst.termIds = nullptr;
					dst.argOffset = (uint32_t)m_argData.size();
					if (effectivePrepareArgs != nullptr)
						effectivePrepareArgs(*m_pWorld, dst.batch, *typedState, m_argData);

					if (dst.batch.pCompIndices == nullptr) {
						auto& mapping = m_fieldMappings[mappingIdx++];
						Iter it;
						query.init_direct_entity_iter(
								queryInfo, *m_pWorld, dst.batch.pChunk->entity_view()[dst.batch.from], it, mapping.indices,
								mapping.termIds);
						dst.batch.pCompIndices = mapping.indices;
						dst.termIds = mapping.termIds;
					}
				}
				query.m_batches.clear();

				if (desc.workOrder != 0)
					m_workOrder = desc.workOrder;
				else if (m_pWorld->m_execScope != nullptr)
					m_workOrder = m_pWorld->m_execScope->next_work_order();
				else
					m_workOrder = ++m_pWorld->m_unscopedWorkOrder;

				if (typedState != nullptr) {
					m_typedState = *typedState;
					m_hasTypedState = true;
					m_hasInheritedBindings = effectivePrepareArgs != nullptr;
				}

				query.m_changedWorldVersion = *query.m_worldVersion;

#if GAIA_ASSERT_ENABLED
				m_structuralEpoch = m_pWorld->structural_epoch();
#endif
				return QueryJobStatus::Ready;
			}

		public:
			//! Constructs an empty reusable QueryWork snapshot.
			QueryWork() = default;
			//! Move-constructs a QueryWork snapshot, transferring its prepared buffers.
			QueryWork(QueryWork&&) noexcept = default;
			//! Move-assigns a QueryWork snapshot, transferring its prepared buffers.
			//! \return Reference to this QueryWork.
			QueryWork& operator=(QueryWork&&) noexcept = default;
			QueryWork(const QueryWork&) = delete;
			QueryWork& operator=(const QueryWork&) = delete;

			//! Prepares matching chunk/row batches for `Iter&` execution or chunk inspection.
			//! \param query Query to snapshot.
			//! \param desc Optional row-enablement constraints and explicit work order.
			//! \return QueryJobStatus::Ready when batches matched, or QueryJobStatus::Empty when none matched.
			//! \warning Coordinator-only. Keep \a query and its World structurally unchanged until workers finish.
			QueryJobStatus prepare(Query& query, QueryPrepareDesc desc = {}) {
				return prepare_inter(query, desc, nullptr, 0, nullptr);
			}

			//! Prepares matching chunk/row batches and pre-binds typed sparse/inherited payloads.
			//! Rejects missing writable inherited overrides with QueryJobStatus::MissingOverride.
			//! \tparam Func Typed callback type (e.g. `void(Position&, const Velocity&)`).
			//! \param query Query to snapshot.
			//! \param desc Optional row-enablement constraints and explicit work order.
			//! \return QueryJobStatus::Ready, QueryJobStatus::Empty, or QueryJobStatus::MissingOverride.
			//! \warning Coordinator-only. Keep \a query and its World structurally unchanged until workers finish.
			template <typename Func>
			QueryJobStatus prepare_typed(Query& query, QueryPrepareDesc desc = {}) {
				using Fn = std::decay_t<Func>;
				if constexpr (detail::is_query_iter_callback_v<Fn>) {
					return prepare(query, desc);
				} else {
					using InputArgs = decltype(core::func_args(&Fn::operator()));
					auto& queryInfo = query.fetch();
#if GAIA_ASSERT_ENABLED
					GAIA_ASSERT(typed_query_args_match_query(queryInfo, InputArgs{}));
#endif
					TypedQueryArgMeta metas[MAX_ITEMS_IN_QUERY]{};
					const auto argCount = init_typed_query_arg_metas(metas, *query.m_storage.world(), InputArgs{});
					auto state = detail::build_typed_query_exec_state(*query.m_storage.world(), queryInfo, metas, argCount);
					if (state.hasSparseArgs)
						bind_typed_sparse_stores(state, *query.m_storage.world(), InputArgs{});

					const bool needsPreparedArgs = state.hasInheritedTerms || state.hasFixedSrcTerms || state.hasSparseArgs;
					auto prepareArgsFn =
							needsPreparedArgs
									? +[](World& world, const QueryImpl::ChunkBatch& batch, const TypedQueryExecState& bound,
												cnt::darray<QueryImpl::QueryJobArgData>& out) {
											detail::prepare_job_typed_args(world, batch, bound, out, InputArgs{});
										}
									: nullptr;
					return prepare_inter(query, desc, &state, state.argCount, prepareArgsFn);
				}
			}

			//! Returns whether no batches are currently prepared.
			//! \return True when batch_cnt() is zero; false otherwise.
			GAIA_NODISCARD bool empty() const {
				return m_batches.empty();
			}

			//! Returns the number of prepared chunk/row batches.
			//! \return Total prepared batch count.
			GAIA_NODISCARD uint32_t batch_cnt() const {
				return (uint32_t)m_batches.size();
			}

			//! Returns the total number of matched entities across all prepared batches.
			//! \return Total matched entity count.
			GAIA_NODISCARD uint32_t entity_cnt() const {
				return m_entityCnt;
			}

			//! Returns the number of entity rows in batch \a batchIdx.
			//! \param batchIdx Batch index in `[0, batch_cnt())`.
			//! \return Row count in that batch.
			GAIA_NODISCARD uint32_t batch_rows(uint32_t batchIdx) const {
				GAIA_ASSERT(batchIdx < m_batches.size());
				const auto& b = m_batches[batchIdx].batch;
				return (uint32_t)(b.to - b.from);
			}

			//! Returns the deterministic work order key assigned during prepare().
			//! \return Monotonic 1-based work order key, or 0 when empty.
			GAIA_NODISCARD uint32_t work_order() const {
				return m_workOrder;
			}

			//! Returns the pinned Chunk pointer for batch \a batchIdx.
			//! \param batchIdx Batch index in `[0, batch_cnt())`.
			//! \return Pointer to the pinned chunk backing that batch.
			GAIA_NODISCARD Chunk* batch_chunk(uint32_t batchIdx) const {
				GAIA_ASSERT(batchIdx < m_batches.size());
				return m_batches[batchIdx].batch.pChunk;
			}

			//! Returns the half-open row range `[idxStart, idxEnd)` within `batch_chunk(batchIdx)`.
			//! \param batchIdx Batch index in `[0, batch_cnt())`.
			//! \return Half-open row index range within the batch's chunk.
			GAIA_NODISCARD ExecRange batch_row_range(uint32_t batchIdx) const {
				GAIA_ASSERT(batchIdx < m_batches.size());
				const auto& b = m_batches[batchIdx].batch;
				return ExecRange{b.from, b.to};
			}

			//! Returns the World this work snapshot was prepared against.
			//! \return Pointer to the owning World, or nullptr when reset/unprepared.
			GAIA_NODISCARD World* world() const {
				return m_pWorld;
			}

			//! Worker-safe execution of batch range [range.idxStart, range.idxEnd) on any thread/scheduler.
			//! Hoists Iter initialization, archetype/index caching, and next-chunk prefetching outside the loop.
			//! \tparam Func Iter& callback or typed component callback matching prepare_typed<Func>().
			//! \param range Half-open batch index range [idxStart, idxEnd).
			//! \param workerCtx Private WorkerExecCtx owned by the calling worker thread.
			//! \param func Callback invoked for each batch / entity.
			template <typename Func>
			void run_range(ExecRange range, WorkerExecCtx& workerCtx, Func&& func) const {
				if (range.idxStart >= range.idxEnd || m_batches.empty())
					return;

				const uint32_t idxEnd = core::get_min(range.idxEnd, (uint32_t)m_batches.size());
				if (range.idxStart >= idxEnd)
					return;

				GAIA_ASSERT(m_pWorld != nullptr);
				GAIA_ASSERT(m_pWorld->m_deferredExecActive && "QueryWork::run_range must be called inside an active ExecScope");
				GAIA_ASSERT(workerCtx.world() == m_pWorld);
				GAIA_ASSERT(m_structuralEpoch == m_pWorld->structural_epoch() &&
										"QueryWork snapshot is stale after structural world mutation or cleanup");

				using Fn = std::decay_t<Func>;
				WorkerBind bind(workerCtx, (uint64_t(m_workOrder) << 32) | uint64_t(range.idxStart));

				Iter it;
				it.init_query_state(m_pWorld, m_constraints, false);
				it.ctx(m_pUserCtx);
				it.set_query_access(m_pQueryData);
				const Archetype* pLastArchetype = nullptr;
				const uint8_t* pLastIndices = nullptr;
				const Entity* pLastTermIds = nullptr;
				InheritedTermDataView lastInheritedData{};
				GroupId lastGroupId = GroupIdMax;

				const uint64_t orderHi = uint64_t(m_workOrder) << 32;
				for (uint32_t i = range.idxStart; i < idxEnd; ++i) {
					if (i + 1 < idxEnd)
						gaia::prefetch(m_batches[i + 1].batch.pChunk, PrefetchHint::PREFETCH_HINT_T2);

					workerCtx.begin_batch(orderHi | uint64_t(i));

					const auto& prepared = m_batches[i];
					const auto& batch = prepared.batch;

					if (batch.pArchetype != pLastArchetype) {
						it.set_archetype(batch.pArchetype);
						pLastArchetype = batch.pArchetype;
					}
					it.set_chunk(batch.pChunk, batch.from, batch.to);
					if (batch.pCompIndices != pLastIndices) {
						it.set_comp_indices(batch.pCompIndices);
						pLastIndices = batch.pCompIndices;
					}
					if (prepared.termIds != pLastTermIds) {
						it.set_term_ids(prepared.termIds);
						pLastTermIds = prepared.termIds;
					}
					if (batch.inheritedData.data() != lastInheritedData.data()) {
						it.set_inherited_data(batch.inheritedData);
						lastInheritedData = batch.inheritedData;
					}
					if (batch.groupId != lastGroupId) {
						it.set_group_id(batch.groupId);
						lastGroupId = batch.groupId;
					}

					if constexpr (detail::is_query_iter_callback_v<Fn>) {
						func(it);
						QueryImpl::finish_iter_writes(it);
						it.clear_touched_writes();
					} else {
						using InputArgs = decltype(core::func_args(&Fn::operator()));
						GAIA_ASSERT(m_hasTypedState && "Call prepare_typed<Func>() before run_range() with typed callbacks");
						if (m_hasInheritedBindings) {
							detail::run_job_typed_args(it, func, m_argData.data() + prepared.argOffset, InputArgs{});
							detail::finish_typed_chunk_state(
									*m_pWorld, const_cast<Chunk*>(it.chunk()), it.row_begin(), it.row_end(), m_typedState);
						} else {
							detail::run_prepared_typed_chunk(it, func, m_typedState, InputArgs{});
						}
					}
				}
			}

			//! Executes a single prepared batch on any worker thread.
			//! \tparam Func `Iter&` callback or typed component callback matching prepare_typed<Func>().
			//! \param batchIdx Batch index in `[0, batch_cnt())`.
			//! \param workerCtx Private WorkerExecCtx owned by the calling worker thread.
			//! \param func Callback invoked for that batch.
			//! \see run_range()
			template <typename Func>
			void run_batch(uint32_t batchIdx, WorkerExecCtx& workerCtx, Func&& func) const {
				run_range(ExecRange{batchIdx, batchIdx + 1U}, workerCtx, GAIA_FWD(func));
			}

			//! Releases snapshot references while retaining allocated buffer capacity for reuse.
			void reset() {
				m_pQuery = nullptr;
				m_pWorld = nullptr;
				m_pQueryData = nullptr;
				m_pUserCtx = nullptr;
				m_workOrder = 0;
				m_entityCnt = 0;
				m_batches.clear();
				m_fieldMappings.clear();
				m_argData.clear();
				m_hasTypedState = false;
				m_hasInheritedBindings = false;
#if GAIA_ASSERT_ENABLED
				m_structuralEpoch = 0;
#endif
			}
		};

		//! \cond INTERNAL
		namespace detail {
			template <typename Func>
			inline QueryJobStatus system_prepare_query_work(QueryWork& work, QueryImpl& query, QueryPrepareDesc desc) {
				if constexpr (is_query_iter_callback_v<Func>)
					return work.prepare(query, desc);
				else
					return work.template prepare_typed<Func>(query, desc);
			}

			template <typename Func>
			inline void system_run_query_work_range(
					const QueryWork& work, ExecRange range, WorkerExecCtx& workerCtx, Func& func) {
				work.run_range(range, workerCtx, func);
			}
		} // namespace detail
		//! \endcond
	} // namespace ecs
} // namespace gaia
