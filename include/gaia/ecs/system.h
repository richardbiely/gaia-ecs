#pragma once
#include "gaia/config/config.h"

#include <atomic>

#include "gaia/cnt/darray.h"
#include "gaia/cnt/ilist.h"
#include "gaia/cnt/map.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/query.h"
#include "gaia/mt/jobhandle.h"
#include "gaia/mt/threadpool.h"
#include "gaia/util/move_func.h"

#if GAIA_SYSTEMS_ENABLED
namespace gaia {
	namespace ecs {
		//! Type-erased pull-mode work binding populated by System_::prepare_work().
		struct SystemWorkBinding {
			//! Reusable QueryWork snapshot filled during preparation.
			QueryWork* pWork = nullptr;
			//! Non-owning pointer to the system's stored callback object.
			void* pInvokeCtx = nullptr;
			//! Worker-safe range invocation callback.
			void (*runRange)(void* pInvokeCtx, const QueryWork& work, ExecRange range, WorkerExecCtx& workerCtx) = nullptr;
			//! Query preparation constraints.
			QueryPrepareDesc prepareDesc{};
		};

		//! Runtime payload for systems kept in stable SystemRegistry slots outside ECS component storage.
		//!
		//! Keeping Query, execution mode, job handle, and callback in paged slots ensures system execution,
		//! query version stamping, and deferred job handles remain valid even when a system deletes or relocates
		//! itself or sibling systems during execution.
		//! \see SystemRegistry
		struct SystemRuntimeData {
			//! Execution path requested from a system runtime callback.
			enum class RunMode {
				//! Run the system immediately and return an empty scheduler job.
				Immediate,
				//! Prepare scheduler work and return it without submitting it.
				DeferredJob,
				//! Prepare a reusable QueryWork snapshot and worker-safe range invoker for pull execution.
				PrepareWork
			};

			//! Arguments passed to a system's erased runtime callback.
			struct RunArgs {
				//! System's underlying Query instance.
				Query* pQuery = nullptr;
				//! Execution mode configured on the system.
				QueryExecType execType = QueryExecType::Default;
				//! Requested dispatch path (immediate, deferred job, or pull work).
				RunMode mode = RunMode::Immediate;
				//! Optional output receiving preparation status for DeferredJob or PrepareWork.
				QueryJobStatus* pStatus = nullptr;
				//! Pull-mode output binding used when mode is RunMode::PrepareWork.
				SystemWorkBinding* pWorkBinding = nullptr;
			};

			//! Type-erased callback used for immediate, deferred, and pull-work system execution.
			//! \see QueryImpl::ctx(void*)
			//! \see QueryImpl::job(Func, QueryExecType, QueryJobStatus*)
			//! \see Iter::ctx() const
			using TSystemRunFunc = util::MoveFunc<SchedJob(const RunArgs&)>;

			//! Entity identifying the system. Cleared to EntityBad when the slot is retired.
			Entity entity = EntityBad;
			//! Query associated with the system.
			Query query;
			//! Execution type configured on the system.
			QueryExecType execType = QueryExecType::Default;
			//! Query job dependency handle owned by this runtime slot.
			mt::JobHandle jobHandle = mt::JobNull;
			//! Called when the system runs immediately, is added as deferred scheduler work, or prepares pull work.
			TSystemRunFunc on_each_func;
		};

		//! Runtime storage for system state kept in stable paged slots outside ECS component storage.
		//!
		//! The registry maps system entities to stable runtime slots. Deleted slots are retired and released
		//! during World::frame_cleanup() or teardown so active executions, deferred commits, and running job_handle()
		//! jobs never observe use-after-free or deadlock waiting on their own job handle.
		//! \see SystemRuntimeData
		class SystemRegistry {
			//! Stable paged slot containing one system runtime record.
			struct SystemRuntimeSlot {
				uint32_t idx = 0;
				uint32_t gen = 0;
				SystemRuntimeData runtime;

				//! Constructs a slot with the index and generation assigned by the paged list.
				//! \param index Slot index.
				//! \param generation Slot generation.
				SystemRuntimeSlot(uint32_t index, uint32_t generation): idx(index), gen(generation) {}

				//! Creates a slot for paged-list allocation.
				//! \param index Slot index.
				//! \param generation Slot generation.
				//! \param pContext Unused allocation context.
				//! \return Newly initialized runtime slot.
				GAIA_NODISCARD static SystemRuntimeSlot
				create(uint32_t index, uint32_t generation, [[maybe_unused]] void* pContext) {
					return SystemRuntimeSlot(index, generation);
				}

				//! Returns the internal handle identifying a runtime slot.
				//! \param slot Runtime slot whose handle is requested.
				//! \return Internal generational slot handle.
				GAIA_NODISCARD static Entity handle(const SystemRuntimeSlot& slot) {
					return Entity(slot.idx, slot.gen, false, false);
				}
			};

			using SystemRuntimeSlots = cnt::paged_ilist<SystemRuntimeSlot, Entity>;

			//! Stable runtime system slots addressed by internal generational handles.
			SystemRuntimeSlots m_system_runtime_slots;
			//! System entity to stable runtime-slot handle mapping.
			cnt::map<EntityLookupKey, Entity> m_system_data;
			//! Runtime slots removed via del() and released during frame_cleanup() or teardown().
			cnt::darray<Entity> m_retired_system_data;
			//! Number of active, possibly nested or concurrent system executions.
			std::atomic<uint32_t> m_exec_depth{0};
			//! True while teardown() is actively draining this registry.
			bool m_teardown_in_progress = false;

		public:
			//! Tracks an active system execution so retired slots are not freed mid-execution.
			class ExecScope final {
				SystemRegistry& m_registry;

			public:
				//! Enters a system execution scope.
				//! \param registry Registry owning the executing system slot.
				explicit ExecScope(SystemRegistry& registry) noexcept: m_registry(registry) {
					m_registry.m_exec_depth.fetch_add(1U, std::memory_order_acq_rel);
				}

				//! Leaves a system execution scope.
				~ExecScope() {
					const auto prev = m_registry.m_exec_depth.fetch_sub(1U, std::memory_order_acq_rel);
					GAIA_ASSERT(prev > 0U);
					(void)prev;
				}

				ExecScope(ExecScope&&) = delete;
				ExecScope(const ExecScope&) = delete;
				ExecScope& operator=(ExecScope&&) = delete;
				ExecScope& operator=(const ExecScope&) = delete;
			};

			//! Returns true while any system execution scope is active.
			//! \return True when at least one system is currently executing.
			GAIA_NODISCARD bool is_executing() const noexcept {
				return m_exec_depth.load(std::memory_order_acquire) != 0U;
			}

			//! Returns true when live or retired system runtime entries currently exist.
			//! \return True when any system runtime entry is present.
			GAIA_NODISCARD bool has_runtime_entries() const noexcept {
				return !m_system_data.empty() || !m_retired_system_data.empty() || m_system_runtime_slots.item_count() != 0;
			}

			//! Returns true when any live or retired system owns a currently submitted or running job handle.
			//! \return True when at least one owned system job is still active.
			GAIA_NODISCARD bool has_submitted_jobs() const {
				const auto& tp = mt::ThreadPool::get();
				for (const auto& slot: m_system_runtime_slots) {
					if (slot.runtime.jobHandle != (mt::JobHandle)mt::JobNull_t{} && tp.is_submitted(slot.runtime.jobHandle))
						return true;
				}
				return false;
			}

			//! Waits for every submitted system job without mutating runtime state.
			void wait_jobs() {
				auto& tp = mt::ThreadPool::get();
				for (auto& slot: m_system_runtime_slots) {
					if (slot.runtime.jobHandle != (mt::JobHandle)mt::JobNull_t{})
						tp.wait_if_submitted(slot.runtime.jobHandle);
				}
			}

			//! Releases retired system slots when no system is actively executing.
			void release_retired() {
				if (m_retired_system_data.empty() || is_executing())
					return;

				ExecScope execScope(*this);
				auto& tp = mt::ThreadPool::get();
				// Drain into a local copy in a loop so reentrant system deletions triggered by
				// destroying a callback cannot invalidate iteration or leave handles behind.
				while (!m_retired_system_data.empty()) {
					auto retired = GAIA_MOV(m_retired_system_data);
					m_retired_system_data.clear();

					// Wait for every outstanding retired job handle first so dependency chains stay intact.
					for (const auto handle: retired) {
						if (!m_system_runtime_slots.has(handle))
							continue;
						auto& runtime = m_system_runtime_slots[handle.id()].runtime;
						if (runtime.jobHandle != (mt::JobHandle)mt::JobNull_t{})
							tp.wait_if_submitted(runtime.jobHandle);
					}

					for (const auto handle: retired) {
						if (!m_system_runtime_slots.has(handle))
							continue;
						auto& runtime = m_system_runtime_slots[handle.id()].runtime;
						if (runtime.jobHandle != (mt::JobHandle)mt::JobNull_t{}) {
							tp.del(runtime.jobHandle);
							runtime.jobHandle = mt::JobNull;
						}
						runtime.entity = EntityBad;
						runtime.query = {};
						runtime.on_each_func = {};
						m_system_runtime_slots.free(handle);
					}
				}
			}

			//! Waits for all live and retired system jobs and releases every runtime slot.
			//!
			//! Existing system entities/components are not removed from the world by this call. Only the runtime
			//! payload outside ECS component storage is released.
			void teardown() {
				if (m_teardown_in_progress)
					return;

				// Join submitted jobs before asserting idle state or detaching runtime slots.
				wait_jobs();
				GAIA_ASSERT(!is_executing());

				struct TeardownGuard {
					bool& flag;
					explicit TeardownGuard(bool& f) noexcept: flag(f) {
						flag = true;
					}
					~TeardownGuard() {
						flag = false;
					}
				} teardownGuard(m_teardown_in_progress);
				ExecScope execScope(*this);

				auto& tp = mt::ThreadPool::get();
				for (;;) {
					auto systemData = GAIA_MOV(m_system_data);
					m_system_data = {};
					auto retiredData = GAIA_MOV(m_retired_system_data);
					m_retired_system_data = {};
					auto runtimeSlots = GAIA_MOV(m_system_runtime_slots);
					m_system_runtime_slots = {};

					if (runtimeSlots.item_count() == 0 && systemData.empty() && retiredData.empty())
						break;

					// Wait for and delete every job handle before destroying any user callback capture.
					for (auto& slot: runtimeSlots) {
						if (slot.runtime.jobHandle != (mt::JobHandle)mt::JobNull_t{})
							tp.wait_if_submitted(slot.runtime.jobHandle);
					}
					for (auto& slot: runtimeSlots) {
						if (slot.runtime.jobHandle != (mt::JobHandle)mt::JobNull_t{}) {
							tp.del(slot.runtime.jobHandle);
							slot.runtime.jobHandle = mt::JobNull;
						}
						slot.runtime.entity = EntityBad;
					}
					for (auto& slot: runtimeSlots) {
						slot.runtime.query = {};
						slot.runtime.on_each_func = {};
					}
				}
			}

			//! Creates or returns runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//! \param pOutHandle Optional output receiving the generational slot handle for O(1) lookup.
			//! \return Mutable runtime payload associated with \a system.
			SystemRuntimeData& data_add(Entity system, Entity* pOutHandle = nullptr) {
				const auto key = EntityLookupKey(system);
				const auto it = m_system_data.find(key);
				if (it != m_system_data.end()) {
					if (pOutHandle != nullptr)
						*pOutHandle = it->second;
					return m_system_runtime_slots[it->second.id()].runtime;
				}

				const auto handle = m_system_runtime_slots.alloc(nullptr);
				m_system_data.emplace(key, handle);
				if (pOutHandle != nullptr)
					*pOutHandle = handle;
				auto& runtime = m_system_runtime_slots[handle.id()].runtime;
				runtime.entity = system;
				return runtime;
			}

			//! Tries to find live runtime data directly by generational slot handle without hashing.
			//! \param handle Generational handle returned by data_add().
			//! \return Mutable runtime payload, or null when \a handle is unbound, retired, or stale.
			GAIA_NODISCARD GAIA_FORCEINLINE SystemRuntimeData* data_try_by_handle(Entity handle) {
				if (handle == EntityBad || !m_system_runtime_slots.has(handle))
					return nullptr;
				auto& runtime = m_system_runtime_slots[handle.id()].runtime;
				return runtime.entity != EntityBad ? &runtime : nullptr;
			}

			//! Tries to find live runtime data directly by generational slot handle without hashing.
			//! \param handle Generational handle returned by data_add().
			//! \return Immutable runtime payload, or null when \a handle is unbound, retired, or stale.
			GAIA_NODISCARD GAIA_FORCEINLINE const SystemRuntimeData* data_try_by_handle(Entity handle) const {
				if (handle == EntityBad || !m_system_runtime_slots.has(handle))
					return nullptr;
				const auto& runtime = m_system_runtime_slots[handle.id()].runtime;
				return runtime.entity != EntityBad ? &runtime : nullptr;
			}

			//! Returns live runtime data directly by generational slot handle without hashing.
			//! \param handle Generational handle returned by data_add().
			//! \return Mutable runtime payload associated with \a handle.
			//! \warning Asserts if \a handle is unbound, retired, or stale.
			GAIA_NODISCARD GAIA_FORCEINLINE SystemRuntimeData& data_by_handle(Entity handle) {
				auto* pData = data_try_by_handle(handle);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Returns live runtime data directly by generational slot handle without hashing.
			//! \param handle Generational handle returned by data_add().
			//! \return Immutable runtime payload associated with \a handle.
			//! \warning Asserts if \a handle is unbound, retired, or stale.
			GAIA_NODISCARD GAIA_FORCEINLINE const SystemRuntimeData& data_by_handle(Entity handle) const {
				const auto* pData = data_try_by_handle(handle);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Tries to find runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Mutable runtime payload, or null when \a system has no registry entry.
			GAIA_NODISCARD SystemRuntimeData* data_try(Entity system) {
				const auto it = m_system_data.find(EntityLookupKey(system));
				if (it == m_system_data.end() || !m_system_runtime_slots.has(it->second))
					return nullptr;
				return &m_system_runtime_slots[it->second.id()].runtime;
			}

			//! Tries to find runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Immutable runtime payload, or null when \a system has no registry entry.
			GAIA_NODISCARD const SystemRuntimeData* data_try(Entity system) const {
				const auto it = m_system_data.find(EntityLookupKey(system));
				if (it == m_system_data.end() || !m_system_runtime_slots.has(it->second))
					return nullptr;
				return &m_system_runtime_slots[it->second.id()].runtime;
			}

			//! Returns runtime data for a registered system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Mutable runtime payload associated with \a system.
			//! \warning Asserts if \a system has no registry entry.
			GAIA_NODISCARD SystemRuntimeData& data(Entity system) {
				auto* pData = data_try(system);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Returns runtime data for a registered system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Immutable runtime payload associated with \a system.
			//! \warning Asserts if \a system has no registry entry.
			GAIA_NODISCARD const SystemRuntimeData& data(Entity system) const {
				const auto* pData = data_try(system);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Unregisters runtime data for a system entity and defers slot release until frame_cleanup() or teardown().
			//! \param system Entity carrying the System_ component.
			//!
			//! Missing entries are ignored. Retiring instead of destroying immediately keeps active executions,
			//! deferred commits, and running job_handle() workers valid without deadlocking on jobHandle.
			void del(Entity system) {
				if (m_system_data.empty())
					return;

				const auto it = m_system_data.find(EntityLookupKey(system));
				if (it == m_system_data.end())
					return;

				const auto handle = it->second;
				m_system_data.erase(it);
				if (!m_system_runtime_slots.has(handle))
					return;

				m_system_runtime_slots[handle.id()].runtime.entity = EntityBad;
				m_retired_system_data.push_back(handle);
			}
		};
	} // namespace ecs
} // namespace gaia
#endif
