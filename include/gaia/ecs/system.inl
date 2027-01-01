#include "gaia/config/config.h"

#include <cinttypes>

#include "gaia/ecs/chunk_iterator.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/query.h"
#include "gaia/mt/jobhandle.h"

#if GAIA_SYSTEMS_ENABLED
namespace gaia {
	namespace ecs {

	#if GAIA_PROFILER_CPU
		inline constexpr const char* sc_system_query_func_str = "System_exec";
		util::str_view entity_name(const World& world, Entity entity);
	#endif

		namespace detail {
			//! Shared cold-path handler for DeferredJob and PrepareWork modes in SystemBuilder::on_each.
			template <typename Func>
			GAIA_NOINLINE SchedJob system_run_deferred(Func& func, const SystemRuntimeData::RunArgs& args) {
				auto& query = *args.pQuery;
				if (args.mode == SystemRuntimeData::RunMode::DeferredJob)
					return query.job(func, args.execType, args.pStatus);

				auto& binding = *args.pWorkBinding;
				const auto status = prepare_query_work<Func>(*binding.pWork, query, binding.prepareDesc);
				if (args.pStatus != nullptr)
					*args.pStatus = status;
				binding.pInvokeCtx = static_cast<void*>(&func);
				binding.runRange = &run_query_work_range_erased<Func>;
				return SchedJob{};
			}
		} // namespace detail

		//! Compact ECS-stored system header.
		//!
		//! Runtime state (Query, execution mode, job handle, and callback) lives in stable SystemRegistry slots so
		//! relocating or deleting a system entity during execution never invalidates active queries or deadlocks on
		//! jobHandle destruction.
		//! \see SystemBuilder
		//! \see SystemRegistry
		struct System_ {
			//! Entity identifying the system
			Entity entity = EntityBad;
			//! Generational slot handle identifying this system in SystemRegistry
			Entity runtimeHandle = EntityBad;

			System_() = default;

			//! Copying a system produces an unbound header because runtime callbacks are move-only and
			//! belong to the originating entity's SystemRegistry slot.
			System_(const System_&) noexcept: entity(EntityBad), runtimeHandle(EntityBad) {}

			//! Copy-assigning a system produces an unbound header rather than aliasing the source slot.
			System_& operator=(const System_& other) noexcept {
				if (this == &other)
					return *this;
				entity = EntityBad;
				runtimeHandle = EntityBad;
				return *this;
			}

			//! Moving a system preserves its SystemRegistry binding across chunk or row relocations.
			System_(System_&& other) noexcept: entity(other.entity), runtimeHandle(other.runtimeHandle) {
				other.entity = EntityBad;
				other.runtimeHandle = EntityBad;
			}

			//! Move-assigning a system transfers its SystemRegistry binding across chunk or row relocations.
			System_& operator=(System_&& other) noexcept {
				if (this != &other) {
					entity = other.entity;
					runtimeHandle = other.runtimeHandle;
					other.entity = EntityBad;
					other.runtimeHandle = EntityBad;
				}
				return *this;
			}

			//! Returns this system's underlying mutable Query from SystemRegistry.
			//! \param world World that owns the system runtime data.
			//! \return Mutable query owned by this system's runtime slot.
			//! \warning Requires a bound system entity. Calling on an unbound copy asserts.
			GAIA_NODISCARD Query& query(World& world) {
				auto& runtime = world.systems().data_by_handle(runtimeHandle);
				GAIA_ASSERT(runtime.entity == entity);
				return runtime.query;
			}

			//! Returns this system's underlying immutable Query from SystemRegistry.
			//! \param world World that owns the system runtime data.
			//! \return Immutable query owned by this system's runtime slot.
			//! \warning Requires a bound system entity. Calling on an unbound copy asserts.
			GAIA_NODISCARD const Query& query(const World& world) const {
				const auto& runtime = world.systems().data_by_handle(runtimeHandle);
				GAIA_ASSERT(runtime.entity == entity);
				return runtime.query;
			}

			//! Returns this system's configured execution mode from SystemRegistry.
			//! \param world World that owns the system runtime data.
			//! \return Query execution mode configured on this system.
			//! \warning Requires a bound system entity. Calling on an unbound copy asserts.
			GAIA_NODISCARD QueryExecType exec_type(const World& world) const {
				const auto& runtime = world.systems().data_by_handle(runtimeHandle);
				GAIA_ASSERT(runtime.entity == entity);
				return runtime.execType;
			}

			//! Runs a resolved system runtime slot while the caller already holds a SystemRegistry::ExecScope.
			//! \param runtime Resolved live runtime slot.
			static void exec_runtime_in_scope(SystemRuntimeData& runtime) {
				if (!runtime.on_each_func)
					return;

				[[maybe_unused]] auto& queryInfo = runtime.query.fetch();

	#if GAIA_PROFILER_CPU
				const auto name = entity_name(*queryInfo.world(), runtime.entity);
				[[maybe_unused]] const char* pScopeName = !name.empty() ? name.data() : sc_system_query_func_str;
				GAIA_PROF_SCOPE2(pScopeName);
	#endif

				SystemRuntimeData::RunArgs args{};
				args.pQuery = &runtime.query;
				args.execType = runtime.execType;
				args.mode = SystemRuntimeData::RunMode::Immediate;
				static_cast<void>(runtime.on_each_func(args));
			}

			//! Prepares scheduler-agnostic deferred work directly from a resolved system runtime slot.
			//! \param runtime Resolved live runtime slot.
			//! \param pStatus Optional output receiving the underlying query-job preparation status.
			//! \return Deferred scheduler job for this system execution, or an empty job when no callback is registered.
			GAIA_NODISCARD static SchedJob job_runtime(SystemRuntimeData& runtime, QueryJobStatus* pStatus = nullptr) {
				if (!runtime.on_each_func) {
					if (pStatus != nullptr)
						*pStatus = QueryJobStatus::Empty;
					return {};
				}

				SystemRuntimeData::RunArgs args{};
				args.pQuery = &runtime.query;
				args.execType = runtime.execType;
				args.mode = SystemRuntimeData::RunMode::DeferredJob;
				args.pStatus = pStatus;
				return runtime.on_each_func(args);
			}

			//! Runs the system runtime callback against the stored query.
			//!
			//! The callback, query, and execution mode live in a stable SystemRegistry slot so self-deletion or chunk
			//! relocation during execution cannot invalidate the active query or callback.
			//! \param world World that owns the system runtime data.
			//! \see SystemBuilder::on_each(Func)
			//! \see QueryImpl::each_runtime_erased(QueryExecType, void*, detail::TQueryInvokeFunc, Constraints)
			void exec(World& world) {
				if GAIA_UNLIKELY (world.tearing_down() || world.loading())
					return;
				auto* pRuntime = world.systems().data_try_by_handle(runtimeHandle);
				if (pRuntime == nullptr || pRuntime->entity != entity || !pRuntime->on_each_func)
					return;

				SystemRegistry::ExecScope execScope(world.systems());
				exec_runtime_in_scope(*pRuntime);
			}

			//! Returns the job handle associated with the system.
			//!
			//! The handle is created lazily on the stable SystemRegistry slot and wraps exec(World&). Gaia-ECS stores the
			//! job as ManualDelete and releases it when the retired slot is reclaimed in frame_cleanup() or teardown().
			//! \param world World that owns the system runtime data.
			//! \return Job handle for the system execution job.
			//! \see exec(World&)
			GAIA_NODISCARD mt::JobHandle job_handle(World& world) {
				if GAIA_UNLIKELY (world.tearing_down() || world.loading())
					return mt::JobNull;
				auto* pRuntime = world.systems().data_try_by_handle(runtimeHandle);
				if (pRuntime == nullptr || pRuntime->entity != entity)
					return mt::JobNull;

				if (pRuntime->jobHandle == (mt::JobHandle)mt::JobNull_t{}) {
					GAIA_ASSERT(pRuntime->entity != EntityBad);
					auto& tp = mt::ThreadPool::get();
					// Resolve the current System_ location by entity id so chunk or row relocations keep execution safe.
					auto func = [systemEntity = pRuntime->entity, &world]() {
						if (!world.valid(systemEntity) || !world.has_direct(systemEntity, System))
							return;
						world.acc_mut(systemEntity).smut<System_>().exec(world);
					};
					static_assert(mt::JobFunc::stores_inline<decltype(func)>(), "System jobs must not allocate");

					mt::Job syncJob;
					syncJob.func = GAIA_MOV(func);
					syncJob.flags = mt::JobCreationFlags::ManualDelete;
					pRuntime->jobHandle = tp.add(GAIA_MOV(syncJob));
				}
				return pRuntime->jobHandle;
			}

			//! Prepares this system as scheduler-agnostic deferred work.
			//!
			//! The returned wrapper is backed by the system's underlying query and the world's scheduler descriptor. Unlike
			//! job_handle(World&), this path can expose the query's own parallel-for child work to external schedulers.
			//! \param world World that owns the system runtime data.
			//! \param pStatus Optional output receiving the underlying query-job preparation status.
			//! \return Deferred scheduler job for this system execution, or an empty job when no callback is registered.
			//! \warning The world, system, query cache, and callback payload must outlive the returned job.
			//! \see QueryImpl::job(Func, QueryExecType, QueryJobStatus*)
			//! \see SchedJob
			GAIA_NODISCARD SchedJob job(World& world, QueryJobStatus* pStatus = nullptr) {
				if GAIA_UNLIKELY (world.tearing_down() || world.loading()) {
					if (pStatus != nullptr)
						*pStatus = QueryJobStatus::Empty;
					return {};
				}
				auto* pRuntime = world.systems().data_try_by_handle(runtimeHandle);
				if (pRuntime == nullptr || pRuntime->entity != entity) {
					if (pStatus != nullptr)
						*pStatus = QueryJobStatus::Empty;
					return {};
				}

				return job_runtime(*pRuntime, pStatus);
			}

			//! Prepares this system's underlying query into a reusable QueryWork snapshot for external pull schedulers.
			//! \param world World that owns the system runtime data.
			//! \param binding Output work binding containing the target QueryWork and preparation constraints.
			//! \return Preparation status (Ready, Empty, or error status).
			GAIA_NODISCARD QueryJobStatus prepare_work(World& world, SystemWorkBinding& binding) {
				GAIA_ASSERT(binding.pWork != nullptr);
				binding.pInvokeCtx = nullptr;
				binding.runRange = nullptr;

				if GAIA_UNLIKELY (world.tearing_down() || world.loading())
					return QueryJobStatus::Empty;
				auto* pRuntime = world.systems().data_try_by_handle(runtimeHandle);
				if (pRuntime == nullptr || pRuntime->entity != entity || !pRuntime->on_each_func)
					return QueryJobStatus::Empty;

				QueryJobStatus status = QueryJobStatus::Empty;
				SystemRuntimeData::RunArgs args{};
				args.pQuery = &pRuntime->query;
				args.execType = pRuntime->execType;
				args.mode = SystemRuntimeData::RunMode::PrepareWork;
				args.pStatus = &status;
				args.pWorkBinding = &binding;
				static_cast<void>(pRuntime->on_each_func(args));
				return status;
			}

			//! Disables automatic System_ serialization.
			//! \tparam Serializer Serializer adapter type selected by the caller.
			//! \param s Serializer instance. Unused because runtime systems are rebuilt by code.
			template <typename Serializer>
			void save(Serializer& s) const {
				(void)s;
			}
			//! Disables automatic System_ deserialization.
			//! \tparam Serializer Serializer adapter type selected by the caller.
			//! \param s Serializer instance. Unused because runtime systems are rebuilt by code.
			template <typename Serializer>
			void load(Serializer& s) {
				(void)s;
			}
		};

		//! Fluent builder used to configure a system entity and its underlying query.
		//!
		//! Most query-shaping calls forward directly to the Query held in SystemRegistry for this system. The
		//! system-specific part of the builder is registration of the runtime callback in SystemRegistry and the execution
		//! mode used when the system is run.
		//! \see World::system()
		//! \see Query
		class SystemBuilder {
			World& m_world;
			Entity m_entity;

			//! Verifies that the builder still points at a valid system entity.
			//!
			//! \warning Asserts when the entity has been deleted or otherwise invalidated.
			void validate() const {
				GAIA_ASSERT(m_world.valid(m_entity));
			}

			//! Returns the mutable System_ component configured by this builder.
			//! \return Mutable system component payload.
			System_& data() {
				auto ss = m_world.acc_mut(m_entity);
				auto& sys = ss.smut<System_>();
				return sys;
			}

			//! Returns the immutable System_ component configured by this builder.
			//! \return Immutable system component payload.
			const System_& data() const {
				auto ss = m_world.acc(m_entity);
				const auto& sys = ss.get<System_>();
				return sys;
			}

			//! Returns the mutable runtime callback payload configured by this builder.
			//! \return Mutable system runtime data.
			SystemRuntimeData& runtime_data() {
				return m_world.systems().data(m_entity);
			}

			//! Returns the immutable runtime callback payload configured by this builder.
			//! \return Immutable system runtime data.
			const SystemRuntimeData& runtime_data() const {
				return m_world.systems().data(m_entity);
			}

		public:
			//! Constructs a builder for an existing system entity.
			//! \param world World that owns the system entity and runtime data.
			//! \param entity Entity carrying the System_ component configured by this builder.
			SystemBuilder(World& world, Entity entity): m_world(world), m_entity(entity) {}

			//------------------------------------------------

			//! \name Query cache configuration
			//! \{

			//! Sets the hard cache-kind requirement for the system query.
			//! \param kind Requested cache-kind restriction.
			//! \return Self reference.
			//! \see QueryImpl::kind(QueryCacheKind)
			SystemBuilder& kind(QueryCacheKind kind) {
				validate();
				runtime_data().query.kind(kind);
				return *this;
			}

			//! Sets the cache scope used by the system query.
			//! \param scope Requested scope.
			//! \return Self reference.
			//! \see QueryImpl::scope(QueryCacheScope)
			SystemBuilder& scope(QueryCacheScope scope) {
				validate();
				runtime_data().query.scope(scope);
				return *this;
			}
			//! \}

			//------------------------------------------------

			//! \name Query term construction
			//! \{

			//! Adds a raw query term to the system query.
			//! \param item Term descriptor to append.
			//! \return Self reference.
			//! \see QueryImpl::add(QueryInput)
			SystemBuilder& add(QueryInput item) {
				validate();
				runtime_data().query.add(item);
				return *this;
			}

			//------------------------------------------------

			//! Adds an Is relationship term that matches entities derived from \a entity.
			//! \param entity Target entity used with the built-in Is relation.
			//! \param options Query-term options applied to the generated pair term.
			//! \return Self reference.
			SystemBuilder& is(Entity entity, const QueryTermOptions& options = {}) {
				return all(Pair(Is, entity), options);
			}

			//------------------------------------------------

			//! Adds an input-only Is relationship term for \a entity.
			//! \param entity Target entity used with the built-in Is relation.
			//! \param options Query-term options applied before the input flag is forced.
			//! \return Self reference.
			SystemBuilder& in(Entity entity, QueryTermOptions options = {}) {
				options.in();
				return all(Pair(Is, entity), options);
			}

			//------------------------------------------------

			//! Adds a required term to the system query.
			//! \param entity Entity or pair id that must be present.
			//! \param options Query-term options such as source, access mode, or traversal.
			//! \return Self reference.
			SystemBuilder& all(Entity entity, const QueryTermOptions& options = {}) {
				validate();
				runtime_data().query.all(entity, options);
				return *this;
			}

			//! Adds an optional term to the system query.
			//! \param entity Optional entity or pair id.
			//! \param options Query-term options such as source, access mode, or traversal.
			//! \return Self reference.
			SystemBuilder& any(Entity entity, const QueryTermOptions& options = {}) {
				validate();
				runtime_data().query.any(entity, options);
				return *this;
			}

			//! Adds an or term to the system query.
			//! \param entity Entity or pair id participating in the current OR chain.
			//! \param options Query-term options such as source, access mode, or traversal.
			//! \return Self reference.
			SystemBuilder& or_(Entity entity, const QueryTermOptions& options = {}) {
				validate();
				runtime_data().query.or_(entity, options);
				return *this;
			}

			//! Adds a negated term to the system query.
			//! \param entity Entity or pair id that must not be present.
			//! \param options Query-term options such as source or traversal.
			//! \return Self reference.
			SystemBuilder& no(Entity entity, const QueryTermOptions& options = {}) {
				validate();
				runtime_data().query.no(entity, options);
				return *this;
			}

			//! Allows the system query to match prefab entities.
			//! \return Self reference.
			SystemBuilder& match_prefab() {
				validate();
				runtime_data().query.match_prefab();
				return *this;
			}

			//! Adds a changed-filter term to the system query.
			//! \param entity Entity or pair id whose changed state is tested.
			//! \return Self reference.
			SystemBuilder& changed(Entity entity) {
				validate();
				runtime_data().query.changed(entity);
				return *this;
			}

			//! Adds a required component or pair term to the system query.
			//! \tparam T Component, entity type, or pair type to require.
			//! \param options Query-term options such as source, access mode, or traversal.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& all(const QueryTermOptions& options);

			//! Adds an optional component or pair term to the system query.
			//! \tparam T Optional component, entity type, or pair type.
			//! \param options Query-term options such as source, access mode, or traversal.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& any(const QueryTermOptions& options);

			//! Adds an or component or pair term to the system query.
			//! \tparam T Component, entity type, or pair type participating in the OR chain.
			//! \param options Query-term options such as source, access mode, or traversal.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& or_(const QueryTermOptions& options);

			//! Adds a negated component or pair term to the system query.
			//! \tparam T Component, entity type, or pair type that must not be present.
			//! \param options Query-term options such as source or traversal.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& no(const QueryTermOptions& options);

			//------------------------------------------------

			//! Adds a required component or pair term to the system query.
			//! \tparam T Component, entity type, or pair type to require.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& all();

			//! Adds an optional component or pair term to the system query.
			//! \tparam T Optional component, entity type, or pair type.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& any();

			//! Adds an or component or pair term to the system query.
			//! \tparam T Component, entity type, or pair type participating in the OR chain.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& or_();

			//! Adds a negated component or pair term to the system query.
			//! \tparam T Component, entity type, or pair type that must not be present.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& no();

			//! Adds a changed-filter term for a component or pair.
			//! \tparam T Component, entity type, or pair type whose changed state is tested.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& changed();
			//! \}

			//------------------------------------------------

			//! \name Query ordering and grouping
			//! \{

			//! Orders cached query entries by fragmenting relation depth so iteration runs breadth-first top-down.
			//! \param relation Fragmenting hierarchy relation
			//! \return Self reference.
			//! \see QueryImpl::depth_order(Entity)
			SystemBuilder& depth_order(Entity relation = ChildOf) {
				runtime_data().query.depth_order(relation);
				return *this;
			}

			//! Orders cached query entries by fragmenting relation depth so iteration runs breadth-first top-down.
			//! \tparam Rel Fragmenting hierarchy relation, typically ChildOf.
			//! \return Self reference.
			template <typename Rel>
			SystemBuilder& depth_order();

			//------------------------------------------------

			//! Organizes matching archetypes into groups according to the grouping function and entity.
			//! \param entity The entity to group by.
			//! \param func The function to use for grouping. Returns a GroupId to group the entities by.
			//! \return Self reference.
			//! \see QueryImpl::group_by(Entity, TGroupByFunc)
			SystemBuilder& group_by(Entity entity, TGroupByFunc func = group_by_func_default) {
				runtime_data().query.group_by(entity, func);
				return *this;
			}

			//! Organizes matching archetypes into groups according to the grouping function.
			//! \tparam T Component to group by. It is registered if it hasn't been registered yet.
			//! \param func The function to use for grouping. Returns a GroupId to group the entities by.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& group_by(TGroupByFunc func = group_by_func_default);

			//! Organizes matching archetypes into groups according to the grouping function.
			//! \tparam Rel The relation to group by. It is registered if it hasn't been registered yet.
			//! \tparam Tgt The target to group by. It is registered if it hasn't been registered yet.
			//! \param func The function to use for grouping. Returns a GroupId to group the entities by.
			//! \return Self reference.
			template <typename Rel, typename Tgt>
			SystemBuilder& group_by(TGroupByFunc func = group_by_func_default);

			//------------------------------------------------

			//! Declares an explicit relation dependency for grouped cache invalidation.
			//! Useful for custom group_by callbacks that depend on hierarchy or relation topology.
			//! \param relation Relation the group depends on.
			//! \return Self reference.
			SystemBuilder& group_dep(Entity relation) {
				runtime_data().query.group_dep(relation);
				return *this;
			}

			//! Declares an explicit relation dependency for grouped cache invalidation.
			//! Useful for custom group_by callbacks that depend on hierarchy or relation topology.
			//! \tparam Rel Relation the group depends on.
			//! \return Self reference.
			template <typename Rel>
			SystemBuilder& group_dep();

			//------------------------------------------------

			//! Selects the group to iterate over.
			//! \param groupId The group to iterate over.
			//! \return Self reference.
			SystemBuilder& group_id(GroupId groupId) {
				runtime_data().query.group_id(groupId);
				return *this;
			}

			//! Selects the group to iterate over.
			//! \param entity The entity to treat as a group to iterate over.
			//! \return Self reference.
			SystemBuilder& group_id(Entity entity) {
				GAIA_ASSERT(!entity.pair());
				runtime_data().query.group_id(entity.id());
				return *this;
			}

			//! Selects the group to iterate over.
			//! \tparam T Component to treat as a group to iterate over. It is registered if it hasn't been registered yet.
			//! \return Self reference.
			template <typename T>
			SystemBuilder& group_id();
			//! \}

			//------------------------------------------------

			//! \name System metadata
			//! \{

			//! Assigns a human-readable name to the system entity.
			//! \param name UTF-8 name. Gaia-ECS copies or interns the string through World::name().
			//! \param len Optional byte length. 0 lets Gaia-ECS measure the null-terminated string.
			//! \return Self reference.
			//! \warning The name must be shorter than ComponentCacheItem::MaxNameLength characters. Debug builds assert
			//!          on a longer one whether \a len is passed or measured. Release builds keep the first
			//!          ComponentCacheItem::MaxNameLength characters of a longer measured name.
			//! \warning The name can't contain the character '.', which lookups use to step down the hierarchy
			//!          ("parent.child.subchild"). Debug builds assert on a '.' whether \a len is passed or
			//!          measured. Release builds ignore the request.
			SystemBuilder& name(const char* name, uint32_t len = 0) {
				m_world.name(m_entity, name, len);
				return *this;
			}

			//! Assigns a raw name to the system entity without additional name normalization.
			//! \param name UTF-8 name. Gaia-ECS copies or interns the string through World::name_raw().
			//! \param len Optional byte length. 0 lets Gaia-ECS measure the null-terminated string.
			//! \return Self reference.
			//! \warning The name must be shorter than ComponentCacheItem::MaxNameLength characters. Debug builds assert
			//!          on a longer one whether \a len is passed or measured. Release builds keep the first
			//!          ComponentCacheItem::MaxNameLength characters of a longer measured name.
			//! \warning The name can't contain the character '.', which lookups use to step down the hierarchy
			//!          ("parent.child.subchild"). Debug builds assert on a '.' whether \a len is passed or
			//!          measured. Release builds ignore the request.
			SystemBuilder& name_raw(const char* name, uint32_t len = 0) {
				m_world.name_raw(m_entity, name, len);
				return *this;
			}

			//! Adds the system to a phase entity used by World::systems_run() ordering.
			//!
			//! The phase is represented with existing Gaia relationships: `(ChildOf, phase)` for grouping and enabled-state
			//! inheritance, plus `(DependsOn, phase)` so the system joins the phase's depth-first postorder path. During
			//! World::systems_run(), phased systems are batched by phase and phase subtrees run before their DependsOn
			//! target phase. World::systems_run(phase) runs only systems assigned to that phase. Explicit DependsOn
			//! edges between systems use the same child-before-target postorder inside the same phase.
			//!
			//! \param phaseEntity Entity representing the phase this system belongs to.
			//! \return Self reference.
			//! \warning This appends relationships and does not remove an earlier phase assignment.
			//! \see World::systems_run()
			//! \see World::systems_run(Entity)
			//! \see DependsOn
			//! \see ChildOf
			SystemBuilder& phase(Entity phaseEntity) {
				validate();
				GAIA_ASSERT(m_world.valid(phaseEntity));
				GAIA_ASSERT(!phaseEntity.pair());
				m_world.add(m_entity, {ChildOf, phaseEntity});
				m_world.add(m_entity, {DependsOn, phaseEntity});
				return *this;
			}
			//! \}

			//------------------------------------------------

			//! \name System execution
			//! \{

			//! Sets the execution mode used when the system runs.
			//! \param type Query execution mode, for example sequential or parallel execution.
			//! \return Self reference.
			SystemBuilder& mode(QueryExecType type) {
				validate();
				runtime_data().execType = type;
				return *this;
			}

			//! \name System context
			//! \{
			//! Stores a raw, user-owned pointer on the underlying query and exposes it through Iter::ctx().
			//! \see QueryImpl::ctx(void*)
			//! \see Iter::ctx() const

			//! Sets user-owned data passed to system iterator callbacks.
			//! The system stores this pointer on its underlying query, exactly like QueryImpl::ctx(void*). It does not own,
			//! allocate, copy, or destroy the pointed-to data.
			//! \note If the system runs through parallel query execution, every worker observes the same pointer. The caller
			//! owns synchronization for mutable data referenced by the context. To make shared context access visible to
			//! scheduling, use the same Gaia entity as a resource key in reads(Entity) or writes(Entity) on every system that
			//! accesses the context.
			//! \param pCtx Context pointer. May be null.
			//! \return Self reference.
			//! \see reads(Entity)
			//! \see writes(Entity)
			SystemBuilder& ctx(void* pCtx) {
				validate();
				runtime_data().query.ctx(pCtx);
				return *this;
			}

			//! Returns the user-owned context pointer attached to the system.
			//! \return Context pointer stored on the underlying query, or null when none was attached.
			GAIA_NODISCARD void* ctx() const {
				validate();
				return runtime_data().query.ctx();
			}
			//! \}

			//! \name System scheduling declarations
			//! \{
			//! Marks whether this system must run on the main thread/serial path.
			//! \param required True when the system requires the main thread/serial path.
			//! \return Self reference.
			//! \see QueryImpl::main_thread(bool)
			SystemBuilder& main_thread(bool required = true) {
				validate();
				runtime_data().query.main_thread(required);
				return *this;
			}

			//! Marks whether this system emits structural commands that must commit before conflicting successors prepare.
			//! \param required True when conflicting successors require a visibility boundary after this system.
			//! \return Self reference.
			//! \see QueryImpl::structural(bool)
			SystemBuilder& structural(bool required = true) {
				validate();
				runtime_data().query.structural(required);
				return *this;
			}
			//! \}

			//! \name System access declarations
			//! \{
			//! Makes the preceding all(), or_(), or any() term presence-only.
			//! Call before the system query is first executed or fetched. Later terms keep their own access.
			//! \return Self reference.
			SystemBuilder& no_access() {
				validate();
				runtime_data().query.no_access();
				return *this;
			}

			//! Declares an additional id read by this system callback.
			//! A plain Gaia entity may be used as a resource key for shared context or other application-owned state.
			//! \param entity Component/entity id read by user code.
			//! \return Self reference.
			//! \see QueryImpl::reads(Entity)
			SystemBuilder& reads(Entity entity) {
				validate();
				runtime_data().query.reads(entity);
				return *this;
			}

			//! Declares an additional component or pair type read by this system callback.
			//! \tparam T Component, entity type, or pair type to mark as read.
			//! \return Self reference.
			//! \see QueryImpl::reads()
			template <typename T>
			SystemBuilder& reads() {
				validate();
				runtime_data().query.template reads<T>();
				return *this;
			}

			//! Declares an additional id written by this system callback.
			//! A plain Gaia entity may be used as a resource key for shared context or other application-owned state.
			//! \param entity Component/entity id written by user code.
			//! \return Self reference.
			//! \see QueryImpl::writes(Entity)
			SystemBuilder& writes(Entity entity) {
				validate();
				runtime_data().query.writes(entity);
				return *this;
			}

			//! Declares an additional component or pair type written by this system callback.
			//! \tparam T Component, entity type, or pair type to mark as written.
			//! \return Self reference.
			//! \see QueryImpl::writes()
			template <typename T>
			SystemBuilder& writes() {
				validate();
				runtime_data().query.template writes<T>();
				return *this;
			}
			//! \}

			//! Registers an iterator-style callback executed when the system runs.
			//! \tparam Func Callable type invocable with Iter&.
			//! \param func Callback copied into the system runtime payload.
			//! \return Self reference.
			//! \see Iter::ctx() const
			template <typename Func, std::enable_if_t<detail::is_query_iter_callback_v<Func>, int> = 0>
			SystemBuilder& on_each(Func func) {
				validate();

				auto& runtime = runtime_data();
				SystemRegistry::ExecScope execScope(m_world.systems());
				runtime.on_each_func = [func](const SystemRuntimeData::RunArgs& args) mutable {
					if GAIA_UNLIKELY (args.mode != SystemRuntimeData::RunMode::Immediate)
						return detail::system_run_deferred(func, args);

					args.pQuery->each_runtime_erased(
							args.execType, static_cast<void*>(&func), &detail::QueryImpl::template invoke_runtime_iter<Func, Iter>,
							Constraints::EnabledOnly);
					return SchedJob{};
				};

				return (SystemBuilder&)*this;
			}

			//! Registers a typed component callback executed when the system runs.
			//! \tparam Func Callable type accepted by the typed query callback adapter.
			//! \param func Callback copied into the system runtime payload.
			//! \return Self reference.
			//! \note Typed component callbacks use Gaia-ECS typed query dispatch and do not receive Iter directly. Use an
			//! iterator-style callback when the system needs access to Iter::ctx().
			template <typename Func, std::enable_if_t<!detail::is_query_iter_callback_v<Func>, int> = 0>
			SystemBuilder& on_each(Func func);

			//! Returns the entity configured by this builder.
			//! \return System entity.
			GAIA_NODISCARD Entity entity() const {
				return m_entity;
			}

			//! Runs the system immediately using its configured query and execution mode.
			//! \see mode(QueryExecType)
			//! \see job_handle()
			void exec() {
				auto& ctx = data();
				ctx.exec(m_world);
			}

			//! Prepares the system as scheduler-agnostic deferred work.
			//!
			//! The returned wrapper uses the system's underlying query. Parallel systems therefore add query child work
			//! directly instead of wrapping a blocking exec() call.
			//! \param pStatus Optional output receiving the underlying query-job preparation status.
			//! \return Deferred scheduler job for this system execution.
			//! \warning The world, system, and callback payload must outlive the returned job.
			//! \see QueryImpl::job(Func, QueryExecType, QueryJobStatus*)
			//! \see SchedJob
			GAIA_NODISCARD SchedJob job(QueryJobStatus* pStatus = nullptr) {
				auto& ctx = data();
				return ctx.job(m_world, pStatus);
			}

			//! Returns the active job handle for systems scheduled through Gaia-ECS jobs.
			//! \return Job handle associated with this system runtime data.
			GAIA_NODISCARD mt::JobHandle job_handle() {
				auto& ctx = data();
				return ctx.job_handle(m_world);
			}
			//! \}
		};

	} // namespace ecs
} // namespace gaia

	#include "gaia/ecs/system_typed.inl"
#else
namespace gaia {
	namespace ecs {
		struct System_ {};
	} // namespace ecs
} // namespace gaia
#endif
