#pragma once
#include "gaia/config/config.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>

#include "gaia/core/span.h"
#include "gaia/ecs/command_buffer_fwd.h"
#include "gaia/ecs/id_fwd.h"
#include "gaia/ecs/query_fwd.h"

namespace gaia {
	namespace ecs {
		class World;
		class ComponentCache;
		class Archetype;
		struct ComponentCacheItem;
		struct EntityContainer;
		struct Entity;

		//! Outcome of preparing a query job or QueryWork snapshot.
		//! Empty matches are not a preparation failure.
		enum class QueryJobStatus : uint8_t {
			//! Matching rows were prepared and are ready to execute.
			Ready,
			//! No rows matched the query; no work needs to be scheduled.
			Empty,
			//! The requested QueryExecType is not valid for this path.
			InvalidMode,
			//! The installed ecs::Sched lacks required deferred callbacks.
			UnsupportedScheduler,
			//! A writable typed inherited component lacked a preexisting local override.
			MissingOverride
		};

		// Component API

		const ComponentCache& comp_cache(const World& world);
		ComponentCache& comp_cache_mut(World& world);
		//! Registers or retrieves metadata for a typed component.
		//! \tparam T Component type to register.
		//! \param world World whose component cache owns the registration.
		//! \return Metadata for the registered component.
		template <typename T>
		const ComponentCacheItem& comp_cache_add(World& world);

		// Entity API

		const EntityContainer& fetch(const World& world, Entity entity);
		EntityContainer& fetch_mut(World& world, Entity entity);
		//! Returns the record of \p entity while its id and generation still own the slot.
		//! Unlike valid(), this ignores chunk placement and deletion requests, so it also finds the
		//! record while \p entity is being deleted. Returns nullptr once the slot is gone or reused.
		//! \param world World that owns the entity records.
		//! \param entity Entity or exact pair record.
		//! \return Record pointer, or nullptr.
		EntityContainer* try_fetch_mut(World& world, Entity entity);

		void del(World& world, Entity entity);

#if GAIA_USE_SAFE_ENTITY
		//! Adds a SafeEntity reference to \p entity, and for a pair also to its relation and target.
		//! \param world World that owns the entity records.
		//! \param entity Entity or exact pair.
		void safe_entity_acquire(World& world, Entity entity);
		//! Drops a SafeEntity reference added by safe_entity_acquire. Each entity whose last reference goes is
		//! deleted. Does nothing once world cleanup or destruction cleared the records.
		//! \param world World that owns the entity records.
		//! \param entity Entity or exact pair.
		void safe_entity_release(World& world, Entity entity);
#endif

		Entity entity_from_id(const World& world, EntityId id);
		Entity id_entity(const World& world, Entity id);
		Entity pair_rel(const World& world, Entity pair);
		Entity pair_tgt(const World& world, Entity pair);

		//! Returns whether \p entity currently exists and its generation matches the world's record.
		//! \param world World that owns the entity records.
		//! \param entity Entity to validate.
		//! \return True when the entity is alive in the world.
		bool valid(const World& world, Entity entity);

		bool is(const World& world, Entity entity, Entity baseEntity);
		bool is_base(const World& world, Entity entity);

		Archetype* archetype_from_entity(const World& world, Entity entity);

		util::str_view entity_name(const World& world, Entity entity);
		util::str_view entity_name(const World& world, EntityId entityId);
		Entity target(const World& world, Entity entity, Entity relation);
		//! Invokes \a func for each live target of \a entity through \a relation.
		//! This is a small C-style adapter used by header-only query/observer internals.
		void world_each_target(const World& world, Entity entity, Entity relation, void* ctx, void (*func)(void*, Entity));
		Entity world_pair_target_if_alive(const World& world, Entity pair);
		bool world_entity_enabled(const World& world, Entity entity);
		bool world_entity_enabled_hierarchy(const World& world, Entity entity, Entity relation);
		uint32_t world_enabled_hierarchy_version(const World& world);
		//! Returns the version that changes when an archetype enters or leaves the deletion-request set.
		//! \param world World whose archetype deletion state is inspected.
		//! \return Current archetype deletion-set version.
		uint32_t world_archetype_delete_version(const World& world);
		//! Returns the current world structural version.
		//! \param world World whose version is inspected.
		//! \return Current structural version.
		uint32_t world_version(const World& world);
		//! Returns the current version of \p relation-specific traversal metadata.
		//! \param world World that owns the traversal metadata.
		//! \param relation Relation whose metadata version is inspected.
		//! \return Current relation traversal version.
		uint32_t world_rel_version(const World& world, Entity relation);
		//! Returns whether \a relation is non-fragmenting.
		bool world_relation_is_non_fragmenting(const World& world, Entity relation);
		//! Returns whether \a relation is treated as a hierarchy relation by traversal helpers.
		bool world_relation_is_hierarchy(const World& world, Entity relation);
		//! Returns whether \a relation fragments archetypes.
		bool world_relation_is_fragmenting(const World& world, Entity relation);
		//! Returns whether \a relation is both hierarchy-like and fragmenting.
		bool world_relation_is_fragmenting_hierarchy(const World& world, Entity relation);
		//! Returns whether \a relation supports cached depth-order traversal.
		bool world_relation_supports_depth_order(const World& world, Entity relation);
		//! Returns whether depth-order traversal for \a relation skips disabled subtrees.
		bool world_relation_depth_order_prunes_disabled_subtrees(const World& world, Entity relation);
		template <typename T>
		decltype(auto) world_query_entity_arg_by_id(World& world, Entity entity, Entity id);

		// Traversal API

		namespace detail {
			//! Returns a borrowed reference to World's transitive `Is` descendant cache for internal VM matching.
			//! \warning Invalidated by subsequent cache population, `Is` mutations, or repeated frozen-world calls.
			GAIA_NODISCARD const cnt::darray<Entity>& as_relations_trav_cache(const World& world, Entity target);
		} // namespace detail
		template <typename Func>
		void as_relations_trav(const World& world, Entity target, Func func);
		template <typename Func>
		bool as_relations_trav_if(const World& world, Entity target, Func func);
		template <typename Func>
		void as_targets_trav(const World& world, Entity relation, Func func);
		template <typename Func>
		bool as_targets_trav_if(const World& world, Entity relation, Func func);
		template <typename Func>
		void targets_trav(const World& world, Entity relation, Entity source, Func func);
		template <typename Func>
		bool targets_trav_if(const World& world, Entity relation, Entity source, Func func);
		const cnt::darray<Entity>& targets_trav_cache(const World& world, Entity relation, Entity source);
		template <typename Func>
		void sources(const World& world, Entity relation, Entity target, Func func);
		template <typename Func>
		void sources_if(const World& world, Entity relation, Entity target, Func func);
		const cnt::darray<Entity>& sources_bfs_trav_cache(const World& world, Entity relation, Entity rootTarget);
		template <typename Func>
		void sources_bfs(const World& world, Entity relation, Entity rootTarget, Func func);
		template <typename Func>
		bool sources_bfs_if(const World& world, Entity relation, Entity rootTarget, Func func);
		// Query API

		QuerySerBuffer& query_buffer(World& world, QueryId& serId);
		void query_buffer_reset(World& world, QueryId& serId);

		namespace detail {
			//! Clones the temporary serialization buffer identified by \a srcSerId into a fresh slot on \a world.
			//! \param world World owning the query serialization buffers.
			//! \param srcSerId Source serialization id.
			//! \return Fresh serialization id owning a copy of the buffer, or QueryIdBad if absent.
			GAIA_NODISCARD QueryId query_buffer_clone(World& world, QueryId srcSerId);

			//! Releases \a serId if it belongs to the thread-local frozen query buffer store and clears \a serId.
			//! \param serId Query serialization id to clear.
			void query_buffer_reset_frozen(QueryId& serId);
		} // namespace detail

		Entity expr_to_entity(const World& world, va_list& args, std::span<const char> exprRaw);

		GroupId group_by_func_default(const World& world, const Archetype& archetype, Entity groupBy);

		// Locking API

		//! Locks \a world against structural changes.
		//! Nested locks from the same thread are allowed.
		//! \param world World to lock.
		//! \warning Not thread-safe. Two threads must not lock the same World at once.
		//!          That includes two threads calling Query::each() even on disjoint queries.
		void lock(World& world);

		//! Unlocks \a world for structural changes.
		//! \param world World to unlock.
		void unlock(World& world);

		//! Checks if \a world is locked against structural changes.
		//!
		//! A locked world forbids structural mutations (such as entity creation, deletion, or component
		//! add/remove), while still permitting single-threaded internal bookkeeping updates (version bumps,
		//! lazy relation caches, and query cache updates).
		//! \param world World to inspect.
		//! \return True while at least one structural-change lock is held. False otherwise.
		//! \see frozen(const World&)
		bool locked(const World& world);

		//! Checks if an ExecScope currently holds a multi-threaded read-only freeze on \a world.
		//!
		//! Unlike locked(), which is a single-threaded structural guard, frozen() additionally freezes
		//! shared internal World and QueryInfo caches/counters so multiple worker threads can safely
		//! read and iterate the same World concurrently without data races. Frozen always implies locked.
		//! \param world World to inspect.
		//! \return True while an ExecScope freeze is active on \a world. False otherwise.
		//! \see locked(const World&)
		//! \see ExecScope
		bool frozen(const World& world);

		//! Half-open batch or row index range [idxStart, idxEnd).
		struct ExecRange {
			//! Inclusive start index.
			uint32_t idxStart = 0;
			//! Exclusive end index.
			uint32_t idxEnd = 0;
		};

		class WorkerExecCtx;
		class ExecPool;
		class WorkerBind;
		class ExecScope;
		class QueryWork;
		class ExecGraph;
		struct ObserverRuntimeData;
		struct QueryPrepareDesc;

		//! Options for opening an ExecScope on a World.
		struct ExecScopeDesc {
			//! Optional caller-owned ExecPool. When null, World's reusable default ExecPool is used.
			ExecPool* pPool = nullptr;
			//! When true, refreshes all dirty cached queries on the coordinator before freezing the World.
			bool syncQueries = false;
		};

		//! \cond INTERNAL
		namespace detail {
#if GAIA_ASSERT_ENABLED
			//! Returns true in debug builds when \a world is frozen and the caller is a non-coordinator thread.
			//! \param world World to inspect.
			//! \return True when called from a worker thread while \a world is frozen.
			bool frozen_on_worker(const World& world);
#endif

			//! Returns the current worker's private command buffer, or null outside deferred execution.
			//! \param world World owning the requested commands.
			//! \return Lazily allocated, reusable worker command buffer, or null when unbound.
			CommandBufferST* defer_query_cmd_buffer(World& world);

			//! Records a worker's chunk-version write for coordinator commit.
			//! \param world World owning the pinned chunk.
			//! \param pVersions Chunk version array, with the entity version at index zero.
			//! \param component Component index within the chunk.
			//! \param version Version to publish on commit.
			//! \return False outside deferred execution for this World.
			bool defer_chunk_version(World& world, uint32_t* pVersions, uint32_t component, uint32_t version);

			//! Returns World's reusable default ExecPool, lazily allocating or growing it as needed.
			//! \param world Owning world.
			//! \return Reference to the world's default ExecPool.
			ExecPool& world_default_exec_pool(World& world);

			//! Returns the inherited owner of \a id for \a entity, respecting component inheritance and OnInstantiate::Inherit.
			//! \param world Owning world.
			//! \param entity Entity whose inherited owner is resolved.
			//! \param id Component or pair id to resolve.
			//! \return Inherited owner entity, or EntityBad when none provides \a id.
			Entity world_inherited_id_owner(const World& world, Entity entity, Entity id);

			struct ComponentIdPair;

			//! Returns whether \a world currently has any component-inheritance base mappings.
			//! \param world World to inspect.
			//! \return True when at least one derived-to-base mapping is registered.
			GAIA_NODISCARD bool world_has_component_bases(const World& world);

			//! Returns the monotonic version of component-inheritance base mappings in \a world.
			//! Bumps only when component-inheritance relationships change, not on ordinary prefab `Is` edges.
			//! \param world World to inspect.
			//! \return Component-inheritance base version.
			GAIA_NODISCARD uint32_t world_component_base_version(const World& world);

			//! Returns whether two non-pair component ids alias through component inheritance in \a world.
			//! \param world World owning the inheritance hierarchy.
			//! \param ids Pair of component ids to test.
			//! \return True when both ids are equal or one inherits from the other.
			GAIA_NODISCARD bool world_component_ids_alias(const World& world, ComponentIdPair ids);

			//! Records a deferred OnSet notification if the calling thread has a WorkerExecCtx bound for \a world.
			//! \param world World owning the entity.
			//! \param term Component or pair id that was written.
			//! \param entity Entity whose component was written.
			//! \return True when deferred; false when the caller should dispatch immediately.
			bool worker_exec_try_record_on_set(World& world, Entity term, Entity entity);

			//! Records a deferred OnSet notification for a chunk row range if bound for \a world.
			//! \param world World owning the entities.
			//! \param term Component or pair id that was written.
			//! \param entities Span of entities whose component was written.
			//! \return True when deferred; false when the caller should dispatch immediately.
			bool worker_exec_try_record_on_set_range(World& world, Entity term, std::span<const Entity> entities);

			//! Records a deferred sorted-query invalidation if the calling thread has a WorkerExecCtx bound for \a world.
			//! \param world World owning the sorted queries.
			//! \param entity Component entity whose values changed.
			//! \return True when deferred; false when the caller should invalidate immediately.
			bool worker_exec_try_record_sort_inv(World& world, Entity entity);

			//! Destroys a World-owned default ExecPool during teardown.
			//! \param pPool Pool pointer to destroy and reset to null.
			void exec_pool_destroy(ExecPool*& pPool);

			class QueryImpl;

			//! Prepares \a work from \a query for a callback of type \a Func (defined in exec.h).
			//! \tparam Func Query callback type (Iter& or typed component signature).
			//! \param work Target reusable QueryWork snapshot.
			//! \param query Source query to prepare.
			//! \param desc Preparation constraints and optional work order.
			//! \return Preparation outcome.
			template <typename Func>
			QueryJobStatus prepare_query_work(QueryWork& work, QueryImpl& query, QueryPrepareDesc desc);

			//! Executes range \a range of \a work for a type-erased callback of type \a Func (defined in exec.h).
			//! \tparam Func Query callback type (Iter& or typed component signature).
			//! \param pCtx Pointer to the retained \a Func instance.
			//! \param work Prepared QueryWork snapshot.
			//! \param range Half-open batch range [from, to).
			//! \param workerCtx Private worker context bound to the calling thread.
			template <typename Func>
			void run_query_work_range_erased(
					void* pCtx, const QueryWork& work, ExecRange range, WorkerExecCtx& workerCtx);

			//! Opaque ticket returned when registering a Query::job() or Query::each(..., Parallel) run.
			struct ExecJobTicket {
				ExecPool* pPool = nullptr;
				ExecScope* pScope = nullptr;
				uint32_t workOrder = 0;
				bool enrolledInScope = false;
			};

			//! Registers a parallel/prepared execution with either the active ExecScope or World's default ExecPool.
			//! \param world World owning the execution.
			//! \return Ticket passed to exec_job_end() upon completion or cancellation.
			ExecJobTicket exec_job_begin(World& world);

			//! Completes a registered execution and drains World's default ExecPool when no locks remain.
			//! \param world World owning the execution.
			//! \param ticket Ticket previously returned by exec_job_begin().
			void exec_job_end(World& world, const ExecJobTicket& ticket);

			//! Drains any pending deferred effects on World's default ExecPool when unlocked.
			//! \param world World to drain.
			void exec_drain_world_pending(World& world);

			//! Worker-side lease binding one WorkerExecCtx from an ExecPool for a batch range.
			struct ExecWorkerLease {
				ExecPool* pPool = nullptr;
				WorkerExecCtx* pCtx = nullptr;
				WorkerExecCtx* pPrevCtx = nullptr;
				uint64_t prevSortKey = 0;
				bool claimed = false;
			};

			//! Acquires a WorkerExecCtx from \a pool (dense index fast path or atomic slot-claim fallback)
			//! and binds it to the calling thread.
			//! \param world World owning the pool.
			//! \param pool Pool supplying worker arenas.
			//! \param hintWorkerIdx Dense worker index hint, or mt::BadWorkerIdx for slot-claim fallback.
			//! \return Active worker lease to be released via exec_worker_release().
			ExecWorkerLease exec_worker_acquire(World& world, ExecPool& pool, uint32_t hintWorkerIdx);

			//! Updates the active deterministic (workOrder, batchIdx) sort key on a bound WorkerExecCtx.
			//! \param ctx Worker context to update.
			//! \param sortKey New deterministic sort key.
			void exec_worker_set_batch(WorkerExecCtx& ctx, uint64_t sortKey);

			//! Ends any open command slice, restores prior thread-local binding, and releases claimed slot.
			//! \param lease Lease previously returned by exec_worker_acquire().
			void exec_worker_release(ExecWorkerLease& lease);

			//! Thread-local deferral binding for worker threads inside ExecScope / prepared jobs.
			struct DeferContext {
				WorkerExecCtx* pWorkerCtx = nullptr;
			};

			//! Returns the calling thread's deferral binding.
			//! \return Mutable reference to the calling thread's DeferContext.
			inline DeferContext& defer_context_ref() {
				static thread_local DeferContext ctx;
				return ctx;
			}
		} // namespace detail
		//! \endcond

		//! Coordinator-owned multi-threaded execution freeze and deterministic commit boundary.
		//!
		//! While an ExecScope is active on a World:
		//! - Structural mutations are forbidden (`World::locked()` and `World::frozen()` are both true).
		//! - Shared internal World/QueryInfo caches are frozen read-only so worker threads can safely
		//!   execute disjoint retained queries, `uquery()`, and relation lookups concurrently.
		//! - Deferred chunk versions, sorted-query invalidations, `OnSet` observers, and per-worker
		//!   command slices are recorded lock-free in O(workers) memory inside pool().
		//! - On commit(), all effects are applied deterministically on the coordinator in
		//!   `(workOrder, batchIdx)` order.
		//! \see ExecPool
		//! \see WorkerExecCtx
		//! \see QueryWork
		class ExecScope final {
			friend class World;
			friend detail::ExecJobTicket detail::exec_job_begin(World&);
			friend void detail::exec_job_end(World&, const detail::ExecJobTicket&);

			World* m_pWorld = nullptr;
			ExecPool* m_pPool = nullptr;
			std::atomic_uint32_t m_nextWorkOrder{0};
			uint32_t m_pendingJobs = 0;
			bool m_seededFromUnscoped = false;

		public:
			//! Opens a multi-threaded freeze and commit boundary on \a world.
			//! \param world World to freeze until commit().
			//! \param desc Optional pool override and query pre-sync configuration.
			//! \warning Must be constructed and committed on the coordinator thread. Nested ExecScopes on
			//!          one World are not supported.
			explicit ExecScope(World& world, ExecScopeDesc desc = {});

			//! Commits any remaining effects if commit() was not already called.
			//! \warning All worker tasks referencing this scope must have joined before destruction.
			~ExecScope();

			ExecScope(const ExecScope&) = delete;
			ExecScope(ExecScope&&) = delete;
			ExecScope& operator=(const ExecScope&) = delete;
			ExecScope& operator=(ExecScope&&) = delete;

			//! Allocates the next deterministic work-order key within this scope (thread-safe).
			//! \return Monotonically increasing non-zero work order (1-based for standalone scopes).
			GAIA_NODISCARD uint32_t next_work_order() {
				return m_nextWorkOrder.fetch_add(1, std::memory_order_relaxed) + 1U;
			}

			//! Returns the World bound to this scope, or null after commit().
			//! \return Bound world pointer, or nullptr once committed.
			GAIA_NODISCARD World* world() const {
				return m_pWorld;
			}

			//! Returns the ExecPool bound to this scope for worker dispatch.
			//! \return Reference to the ExecPool used by this scope.
			GAIA_NODISCARD ExecPool& pool() {
				GAIA_ASSERT(m_pPool != nullptr);
				return *m_pPool;
			}

			//! Releases the freeze and deterministically commits all recorded effects from pool().
			//!
			//! Must be called on the coordinator only after all worker tasks using this scope have joined.
			//! If an enclosing structural lock is still held, effects remain queued until that lock drops.
			//! \return False while enrolled SchedJob instances have not yet finished or been deleted;
			//!         true once the scope has been finalized.
			bool commit();
		};

		//! Backwards-compatible alias wrapper around ExecScope for prepared Query::job() batches.
		//! Prefer ExecScope directly for new code.
		//! \see ExecScope
		class QueryJobScope final {
			ExecScope m_scope;

		public:
			//! Opens a structural-change boundary and enrolls subsequently prepared jobs.
			//! \param world World used by every job in this scope.
			explicit QueryJobScope(World& world): m_scope(world) {}

			//! Finalizes the underlying ExecScope on destruction.
			~QueryJobScope() = default;

			QueryJobScope(const QueryJobScope&) = delete;
			QueryJobScope(QueryJobScope&&) = delete;
			QueryJobScope& operator=(const QueryJobScope&) = delete;
			QueryJobScope& operator=(QueryJobScope&&) = delete;

			//! Releases this scope's structural protection after all enrolled jobs have completed.
			//! \return False while enrolled jobs still need waiting or deletion. True when finalized.
			//! \see ExecScope::commit()
			bool finish() {
				return m_scope.commit();
			}
		};

		// CommandBuffer API

		CommandBufferST& cmd_buffer_st_get(World& world);
		CommandBufferMT& cmd_buffer_mt_get(World& world);
		void commit_cmd_buffer_st(World& world);
		void commit_cmd_buffer_mt(World& world);
	} // namespace ecs
} // namespace gaia
