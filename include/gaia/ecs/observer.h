#pragma once

#include "gaia/config/config.h"

#include <cinttypes>

#include "gaia/ecs/id.h"
#include "gaia/ecs/observer_event.h"
#include "gaia/ecs/query.h"
#include "gaia/util/move_func.h"

#if GAIA_OBSERVERS_ENABLED
namespace gaia {
	namespace ecs {
		class World;
		class Archetype;

	#if GAIA_PROFILER_CPU
		inline constexpr const char* sc_observer_query_func_str = "Observer_exec";
		util::str_view entity_name(const World& world, Entity entity);
	#endif

		//! Observer context passed to callbacks.
		//! TODO: `old_ptr` is reserved for `OnSet` previous-value access but is not populated yet.
		struct ObserverContext {
			World* world;
			Entity entity;
			ObserverEvent event;
			Archetype* archetype; // Current archetype
			Archetype* archetype_prev; // Previous archetype (for OnAdd/OnDel)
			uint32_t index_in_chunk;
			Chunk* chunk;
			const void* old_ptr; // Previous component value (OnSet only)
		};

		//! Runtime payload for observers kept outside ECS component storage.
		struct ObserverPlan {
			enum class ExecKind : uint8_t { DirectQuery, DirectFast, DiffLocal, DiffPropagated, DiffFallback };
			enum class FastPath : uint8_t { None, SinglePositiveTerm, SingleNegativeTerm, Disabled };
			using TObserverIterFunc = util::MoveFunc<void(Iter&)>;

			struct DiffPlan {
				enum class DispatchKind : uint8_t { LocalTargets, PropagatedTraversal, GlobalFallback };

				//! Bound variable used by the supported traversal/source diff narrowing shape.
				Entity bindingVar = EntityBad;
				//! Fixed pair relation that binds the traversal source variable.
				Entity bindingRelation = EntityBad;
				//! Traversal relation used by the source term.
				Entity traversalRelation = EntityBad;

				//! Chosen diff-dispatch strategy for dynamic observers.
				DispatchKind dispatchKind = DispatchKind::LocalTargets;
				//! Traversal direction mask used by the source term.
				QueryTravKind travKind = QueryTravKind::None;
				//! Dynamic terms require full query diffing across structural changes.
				bool enabled = false;
				//! Traversal depth cap used by the source term.
				uint8_t travDepth = QueryTermOptions::TravDepthUnlimited;
				//! Traversed term ids that can trigger the bound-up-traversal narrowing path.
				QueryEntityArray traversalTriggerTerms{};
				//! Number of populated traversal trigger terms.
				uint8_t traversalTriggerTermCount = 0;
				//! Traversal relations referenced by dynamic diff terms.
				QueryEntityArray traversalRelations{};
				//! Number of populated traversal relations.
				uint8_t traversalRelationCount = 0;
			};

			//! Fast-path classification for trivial single-term observers.
			FastPath fastPath = FastPath::None;
			//! Number of terms added to the observer query.
			uint8_t termCount = 0;
			//! True when at least one query term excludes matches.
			bool hasNegativeTerm = false;
			//! True when both exact whole-query membership transitions are observed.
			bool monitorsQuery = false;
			//! Chosen observer execution class.
			ExecKind execKind = ExecKind::DirectQuery;
			//! Dynamic/propagated execution metadata.
			DiffPlan diff;

			void refresh_exec_kind() {
				if (monitorsQuery || diff.enabled) {
					switch (diff.dispatchKind) {
						case DiffPlan::DispatchKind::LocalTargets:
							execKind = ExecKind::DiffLocal;
							break;
						case DiffPlan::DispatchKind::PropagatedTraversal:
							execKind = ExecKind::DiffPropagated;
							break;
						case DiffPlan::DispatchKind::GlobalFallback:
							execKind = ExecKind::DiffFallback;
							break;
					}
				} else if (fastPath == FastPath::SinglePositiveTerm || fastPath == FastPath::SingleNegativeTerm)
					execKind = ExecKind::DirectFast;
				else
					execKind = ExecKind::DirectQuery;
			}

			GAIA_NODISCARD ExecKind exec_kind() const {
				return execKind;
			}

			GAIA_NODISCARD bool uses_diff_dispatch() const {
				switch (exec_kind()) {
					case ExecKind::DiffLocal:
					case ExecKind::DiffPropagated:
					case ExecKind::DiffFallback:
						return true;
					case ExecKind::DirectQuery:
					case ExecKind::DirectFast:
						return false;
				}

				return false;
			}

			GAIA_NODISCARD bool uses_direct_dispatch() const {
				return !uses_diff_dispatch();
			}

			GAIA_NODISCARD bool uses_local_diff_targets() const {
				return exec_kind() == ExecKind::DiffLocal;
			}

			GAIA_NODISCARD bool uses_propagated_diff_targets() const {
				return exec_kind() == ExecKind::DiffPropagated;
			}

			GAIA_NODISCARD bool uses_fallback_diff_dispatch() const {
				return exec_kind() == ExecKind::DiffFallback;
			}

			GAIA_NODISCARD bool is_fast_positive() const {
				return fastPath == FastPath::SinglePositiveTerm;
			}

			GAIA_NODISCARD bool is_fast_negative() const {
				return fastPath == FastPath::SingleNegativeTerm;
			}

			//! Records one query term in the observer execution plan.
			//! \param op Query operation applied to the term.
			//! \param allowFastPath True when the term supports direct fast dispatch.
			void add_term_desc(QueryOpKind op, bool allowFastPath) {
				++termCount;
				hasNegativeTerm |= op == QueryOpKind::Not;

				if (!allowFastPath || fastPath == FastPath::Disabled || termCount != 1) {
					fastPath = FastPath::Disabled;
				} else {
					switch (op) {
						case QueryOpKind::All:
						case QueryOpKind::Any:
						case QueryOpKind::Or:
							fastPath = FastPath::SinglePositiveTerm;
							break;
						case QueryOpKind::Not:
							fastPath = FastPath::SingleNegativeTerm;
							break;
						default:
							fastPath = FastPath::Disabled;
							break;
					}
				}

				refresh_exec_kind();
			}
		};

		//! Identifies a dispatch index map bucket storing an observer registration.
		enum class ObserverIndexKind : uint8_t {
			Add,
			Del,
			Set,
			AddIs,
			DelIs,
			DiffAddDirect,
			DiffAddSourceTerm,
			DiffAddTraversalRelation,
			DiffAddPairRelation,
			DiffAddPairTarget,
			DiffDelDirect,
			DiffDelSourceTerm,
			DiffDelTraversalRelation,
			DiffDelPairRelation,
			DiffDelPairTarget
		};

		//! Tracks one dispatch map bucket containing an observer so unregistration runs in O(K).
		struct ObserverIndexEntry {
			//! Map lookup key under which the observer was registered.
			Entity key = EntityBad;
			//! Target index map kind.
			ObserverIndexKind kind = ObserverIndexKind::Add;
		};

		//! Controls target match validation and snapshotting inside ObserverRuntimeData::exec_with_mode.
		enum class ObserverExecMode : uint8_t {
			//! Targets are already verified against the observer query.
			PreMatched,
			//! Validate each target against the observer query and snapshot multi-target spans.
			ValidateTargets,
			//! Validate each target against the observer query after the caller snapshots multi-target spans.
			ValidateSnapshottedTargets
		};

		//! Runtime payload for observers kept outside ECS component storage.
		struct ObserverRuntimeData {
			using TObserverIterFunc = util::MoveFunc<void(Iter&)>;

			//! Bitmask flag indicating presence in m_diff_index_add.all.
			static constexpr uint8_t DiffListAddAll = 1U << 0;
			//! Bitmask flag indicating presence in m_diff_index_add.global.
			static constexpr uint8_t DiffListAddGlobal = 1U << 1;
			//! Bitmask flag indicating presence in m_diff_index_del.all.
			static constexpr uint8_t DiffListDelAll = 1U << 2;
			//! Bitmask flag indicating presence in m_diff_index_del.global.
			static constexpr uint8_t DiffListDelGlobal = 1U << 3;

			ObserverRuntimeData() {
				GAIA_FOR(MAX_ITEMS_IN_QUERY) {
					queryTermIds[i] = EntityBad;
				}
			}

			//! Entity identifying the observer
			Entity entity = EntityBad;
			//! Called every time the observer ticked
			TObserverIterFunc on_each_func;
			//! Query associated with the observer
			Query query;
			//! Precomputed observer execution plan.
			ObserverPlan plan;
			//! Query term ids cached in field order for observer iteration setup.
			QueryEntityArray queryTermIds{};
			//! Query operations cached for observer index registration.
			QueryOpKind queryTermOps[MAX_ITEMS_IN_QUERY]{};
			//! Query match policies cached for observer index registration.
			QueryMatchKind queryTermMatchKinds[MAX_ITEMS_IN_QUERY]{};
			//! Hot-path stamp used for O(1) deduplication during observer candidate collection.
			uint64_t lastMatchStamp = 0;
			//! Index map entries currently referencing this observer.
			cnt::darray_ext<ObserverIndexEntry, 8> indexEntries;
			//! Bitmask of global diff observer lists currently referencing this observer.
			uint8_t diffListMask = 0;

			//! Records a map bucket entry if not already tracked for this observer.
			//! \param key Lookup key stored in the index map.
			//! \param kind Index map identifier.
			void record_index_entry(Entity key, ObserverIndexKind kind) {
				for (const auto& entry: indexEntries) {
					if (entry.kind == kind && entry.key == key)
						return;
				}
				indexEntries.push_back({key, kind});
			}

			//! Executes the observer callback for targets with the reported logical event.
			//! \param iter Iterator reused for each target entity.
			//! \param targets Entities passed to the callback.
			//! \param reportedEvent Event visible through Iter::event().
			void exec(Iter& iter, EntitySpan targets, ObserverEvent reportedEvent);

			//! Executes the observer callback for targets with explicit match-validation and snapshot behavior.
			//! \param iter Iterator reused for each target entity.
			//! \param targets Entities passed to the callback.
			//! \param reportedEvent Event visible through Iter::event().
			//! \param mode Target validation and snapshotting mode.
			void exec_with_mode(Iter& iter, EntitySpan targets, ObserverEvent reportedEvent, ObserverExecMode mode);
		};

		//! Compact ECS-stored observer header.
		struct Observer_ {
			//! Entity identifying the observer
			Entity entity = EntityBad;
			//! Event type
			ObserverEvent event = ObserverEvent::OnAdd;
			//! True when the observer tracks exact whole-query membership transitions.
			bool monitorsQuery = false;

			//! Disable automatic Observer_ serialization
			template <typename Serializer>
			void save(Serializer& s) const {
				(void)s;
			}
			//! Disable automatic Observer_ serialization
			template <typename Serializer>
			void load(Serializer& s) {
				(void)s;
			}
		};

	} // namespace ecs
} // namespace gaia
#else
namespace gaia {
	namespace ecs {
		struct Observer_ {};
	} // namespace ecs
} // namespace gaia
#endif
