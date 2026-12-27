#pragma once
#include "gaia/config/config.h"

#include "gaia/core/algorithm.h"

#include "gaia/cnt/darray.h"
#include "gaia/cnt/darray_ext.h"
#include "gaia/cnt/ilist.h"
#include "gaia/cnt/map.h"
#include "gaia/cnt/sarray.h"
#include "gaia/cnt/set.h"

#include "gaia/ecs/observer.h"

#if GAIA_OBSERVERS_ENABLED
namespace gaia {
	namespace ecs {
		class World;
		class Archetype;
		class ObserverBuilder;

		//! Runtime storage for observer callbacks and dispatch indexes kept outside ECS component storage.
		class ObserverRegistry {
			friend class ObserverBuilder;
			friend struct ObserverRuntimeData;

			using ObserverEntityMap = cnt::map<EntityLookupKey, cnt::darray<Entity>>;

			enum class DiffMapSlot : uint8_t {
				Direct = 0,
				SourceTerm = 1,
				TraversalRelation = 2,
				PairRelation = 3,
				PairTarget = 4
			};

			static_assert((uint8_t)ObserverIndexKind::DiffAddSourceTerm == (uint8_t)ObserverIndexKind::DiffAddDirect + 1U);
			static_assert(
					(uint8_t)ObserverIndexKind::DiffAddTraversalRelation == (uint8_t)ObserverIndexKind::DiffAddDirect + 2U);
			static_assert((uint8_t)ObserverIndexKind::DiffAddPairRelation == (uint8_t)ObserverIndexKind::DiffAddDirect + 3U);
			static_assert((uint8_t)ObserverIndexKind::DiffAddPairTarget == (uint8_t)ObserverIndexKind::DiffAddDirect + 4U);
			static_assert((uint8_t)ObserverIndexKind::DiffDelSourceTerm == (uint8_t)ObserverIndexKind::DiffDelDirect + 1U);
			static_assert(
					(uint8_t)ObserverIndexKind::DiffDelTraversalRelation == (uint8_t)ObserverIndexKind::DiffDelDirect + 2U);
			static_assert((uint8_t)ObserverIndexKind::DiffDelPairRelation == (uint8_t)ObserverIndexKind::DiffDelDirect + 3U);
			static_assert((uint8_t)ObserverIndexKind::DiffDelPairTarget == (uint8_t)ObserverIndexKind::DiffDelDirect + 4U);

			struct DiffObserverLists {
				//! Full diff observer set for call sites without precise changed-term spans.
				cnt::darray<Entity> all;
				//! Broad fallback list for diff observers that cannot be narrowed by changed terms.
				cnt::darray<Entity> global;

				//! Returns true when no diff observer is registered for this event.
				//! Every diff observer is registered in \a all, so emptiness matches all.empty().
				//! \return True when no observer can be matched for this event.
				GAIA_NODISCARD bool empty() const {
					return all.empty();
				}
			};

			struct PropagatedTargetCacheShape {
				Entity bindingRelation = EntityBad;
				Entity traversalRelation = EntityBad;
				QueryTravKind travKind = QueryTravKind::None;
				uint8_t travDepth = QueryTermOptions::TravDepthUnlimited;

				//! Compares two propagated target cache shapes.
				//! \param other Shape to compare with this shape.
				//! \return True when both shapes describe the same propagation plan.
				GAIA_NODISCARD bool operator==(const PropagatedTargetCacheShape& other) const {
					return bindingRelation == other.bindingRelation && traversalRelation == other.traversalRelation &&
								 travKind == other.travKind && travDepth == other.travDepth;
				}
			};

			struct PropagatedTargetCacheEntry {
				uint32_t bindingRelationVersion = 0;
				uint32_t traversalRelationVersion = 0;
				bool initialized = false;
				cnt::darray<Entity> targets;
			};

			struct PropagatedTargetCacheRecord {
				PropagatedTargetCacheShape shape;
				PropagatedTargetCacheEntry entry;
			};

		public:
			struct DiffDispatcher {
				struct Snapshot {
					//! Observer whose query membership was captured.
					Entity observer = EntityBad;
					//! Logical membership event requested by the observer.
					ObserverEvent event = ObserverEvent::OnAdd;
					//! True when both exact membership transition directions are reported.
					bool monitorsQuery = false;
					//! Index of the shared before-mutation match list.
					uint32_t matchesBeforeIdx = UINT32_MAX;
				};

				struct MatchCacheEntry {
					ObserverRuntimeData* pObsRepresentative = nullptr;
					QueryInfo* pQueryInfoRepresentative = nullptr;
					uint64_t queryHash = 0;
					cnt::darray<Entity> matches;
				};

				struct TargetNarrowCacheEntry {
					ObserverPlan::DiffPlan::DispatchKind kind = ObserverPlan::DiffPlan::DispatchKind::LocalTargets;
					Entity bindingRelation = EntityBad;
					Entity traversalRelation = EntityBad;
					QueryTravKind travKind = QueryTravKind::None;
					uint8_t travDepth = QueryTermOptions::TravDepthUnlimited;
					QueryEntityArray triggerTerms{};
					uint8_t triggerTermCount = 0;
					cnt::darray<Entity> targets;
				};

				struct Context {
					ObserverEvent event = ObserverEvent::OnAdd;
					cnt::darray<Snapshot> observers;
					cnt::darray<MatchCacheEntry> matchesBeforeCache;
					cnt::darray<Entity> targets;
					bool active = false;
					bool targeted = false;
					bool targetsAddedAfterPrepare = false;
					bool resetTraversalCaches = false;
				};

				//! Collects every enabled entity that currently matches an observer query.
				//! The result is sorted so it can be compared with a later query result.
				//! \param world World that owns the observer and matching entities.
				//! \param obs Observer whose query is evaluated.
				//! \param out Receives the sorted matching entities.
				static void collect_query_matches(World& world, ObserverRuntimeData& obs, cnt::darray<Entity>& out);

				//! Collects matching entities from a known set of possible targets.
				//! \param world World that owns the observer and target entities.
				//! \param obs Observer whose query is evaluated.
				//! \param targets Entities that may have changed their query result.
				//! \param out Receives the matching target entities.
				static void collect_query_target_matches(
						World& world, ObserverRuntimeData& obs, EntitySpan targets, cnt::darray<Entity>& out);

				//! Appends targets that still refer to valid entities in the world.
				//! \param world World used to validate the entities.
				//! \param out Destination list. Existing entries are preserved.
				//! \param targets Candidate entities to append.
				static void add_valid_targets(World& world, cnt::darray<Entity>& out, EntitySpan targets);

				//! Stores the part of an observer plan that determines target propagation.
				//! \param obs Observer that supplies the plan.
				//! \param entry Cache entry that receives the plan description.
				static void copy_target_narrow_plan(const ObserverRuntimeData& obs, TargetNarrowCacheEntry& entry);

				//! Checks whether an observer can reuse a cached target propagation result.
				//! \param obs Observer being considered.
				//! \param entry Previously evaluated propagation plan.
				//! \return True when both plans produce the same possible targets.
				GAIA_NODISCARD static bool
				same_target_narrow_plan(const ObserverRuntimeData& obs, const TargetNarrowCacheEntry& entry);

				//! Sorts targets by entity value and removes duplicate entries.
				//! \param targets Target list to normalize in place.
				static void normalize_targets(cnt::darray<Entity>& targets);

				//! Returns the lookup hash of an observer query.
				//! \param obs Observer whose query supplies the hash.
				//! \return Hash used to find queries that may share a match result.
				GAIA_NODISCARD static uint64_t query_hash(ObserverRuntimeData& obs);

				//! Compares the query state that can affect observer matching.
				//! \param left First query state.
				//! \param right Second query state.
				//! \return True when both queries have the same matching behavior.
				GAIA_NODISCARD static bool same_query_ctx(const QueryCtx& left, const QueryCtx& right);

				//! Finds a cached match result that is safe for an observer to reuse.
				//! \param cache Match results already collected during this dispatch.
				//! \param obs Observer looking for an equivalent query result.
				//! \return Cache index, or minus one when no equivalent query was found.
				template <typename TMatchCache>
				GAIA_NODISCARD static int32_t find_match_cache_entry(TMatchCache& cache, ObserverRuntimeData& obs);

				//! Captures observer query matches before a world mutation.
				//! \param registry Registry that owns the observer indexes.
				//! \param world World about to be changed.
				//! \param event Event produced by the mutation.
				//! \param terms Terms changed by the mutation.
				//! \param targetEntities Entities directly changed by the mutation, when known.
				//! \return Context containing the relevant observers and their matches before the mutation.
				GAIA_NODISCARD static Context prepare(
						ObserverRegistry& registry, World& world, ObserverEvent event, EntitySpan terms,
						EntitySpan targetEntities = {});

				//! Prepares an add event for entities that do not exist yet.
				//! \param registry Registry that owns the observer indexes.
				//! \param world World in which the entities will be created.
				//! \param terms Terms the new entities will receive.
				//! \return Context ready to receive the created entities after the mutation.
				GAIA_NODISCARD static Context prepare_add_new(ObserverRegistry& registry, World& world, EntitySpan terms);

				//! Adds entities created after prepare_add_new completed.
				//! \param world World used to reject entities that are no longer valid.
				//! \param ctx Dispatch context receiving the entities.
				//! \param targets Newly created entities.
				static void add_targets(World& world, Context& ctx, EntitySpan targets);

				//! Compares query matches after a mutation and runs callbacks for changed matches.
				//! \param world World after the mutation has completed.
				//! \param ctx Context captured before the mutation.
				static void finish(World& world, Context&& ctx);
			};

			struct DirectDispatcher {
				//! Inputs for unified direct structural observer dispatch.
				struct StructuralDispatchDesc {
					//! Registry that owns the direct observer indexes.
					ObserverRegistry& registry;
					//! World containing the changed entities.
					World& world;
					//! Archetype after add or before delete.
					const Archetype& archetype;
					//! Terms added or removed by the mutation.
					EntitySpan terms{};
					//! Entities affected by the mutation.
					EntitySpan targets{};
					//! True when a caller callback may have mutated targets before OnAdd ran.
					bool targetsPreMutated = false;
					//! True when terms, extraCreationTerms, archetype ids, and bases cover the full creation set.
					bool termsAreCompleteCreationSet = false;
					//! Additional non-table ids already present at creation time that are not listed in terms.
					EntitySpan extraCreationTerms{};
				};

				//! Checks whether an observer query matched the creation state prior to callback mutations.
				//! \param desc Structural dispatch inputs describing the creation state.
				//! \param obs Candidate direct-query observer.
				//! \param dispatchTargets Live target entities being evaluated.
				//! \param pQueryInfo Optional cached QueryInfo pointer, populated if null.
				//! \return True when \a obs already matched the creation state.
				GAIA_NODISCARD GAIA_NOINLINE static inline bool matches_creation_state(
						const StructuralDispatchDesc& desc, ObserverRuntimeData& obs, EntitySpan dispatchTargets,
						QueryInfo*& pQueryInfo);

				//! Dispatches OnAdd observers that can be checked against the changed archetype.
				//! \param registry Registry that owns the direct observer indexes.
				//! \param world World containing the changed entities.
				//! \param archetype Archetype after the terms were added.
				//! \param entsAdded Terms added by the mutation.
				//! \param targets Entities that received the terms.
				static void on_add(
						ObserverRegistry& registry, World& world, const Archetype& archetype, EntitySpan entsAdded,
						EntitySpan targets);

				//! Dispatches OnAdd observers with caller-provided dispatch options.
				//! \param desc Dispatch descriptor. When targetsPreMutated is true, targets must be a caller-owned snapshot.
				static void on_add(const StructuralDispatchDesc& desc);

				//! Dispatches OnDel observers that can be checked against the previous archetype.
				//! \param registry Registry that owns the direct observer indexes.
				//! \param world World containing the changed entities.
				//! \param archetype Archetype before the terms were removed.
				//! \param entsRemoved Terms removed by the mutation.
				//! \param targets Entities that lost the terms.
				static void on_del(
						ObserverRegistry& registry, World& world, const Archetype& archetype, EntitySpan entsRemoved,
						EntitySpan targets);

				//! Dispatches OnSet observers for entities whose component value was written.
				//! \param registry Registry that owns the OnSet observer index.
				//! \param world World containing the written component.
				//! \param term Exact component or pair that was written.
				//! \param targets Entities whose value was written.
				static void on_set(ObserverRegistry& registry, World& world, Entity term, EntitySpan targets);

			private:
				template <ObserverEvent Event>
				GAIA_FORCEINLINE static void dispatch_structural(const StructuralDispatchDesc& desc);
			};

			struct SharedDispatch {
				//! Appends enabled observers registered under one lookup term.
				//! \tparam DiffOnly When true, observers using direct dispatch are ignored.
				//! \tparam TObserverMap Observer map type used by the selected index.
				//! \tparam TObserverList Candidate observer list type.
				//! \param registry Registry receiving the matching runtime records.
				//! \param world World used to check whether observer entities are enabled.
				//! \param map Index to search.
				//! \param term Lookup term.
				//! \param matchStamp Stamp used to avoid appending an observer more than once.
				//! \param out Receives runtime records that pass the index and enabled-state checks.
				template <bool DiffOnly, typename TObserverMap, typename TObserverList>
				static void collect_from_map(
						ObserverRegistry& registry, World& world, const TObserverMap& map, Entity term, uint64_t matchStamp,
						TObserverList& out);

				//! Appends enabled diff observers from a broad fallback list.
				//! \tparam TObserverList Candidate observer list type.
				//! \param registry Registry receiving the matching runtime records.
				//! \param world World used to check whether observer entities are enabled.
				//! \param observers Observer entities to inspect.
				//! \param matchStamp Stamp used to avoid appending an observer more than once.
				//! \param out Receives enabled diff observer runtime records.
				template <typename TObserverList>
				static void collect_diff_from_list(
						ObserverRegistry& registry, World& world, const cnt::darray<Entity>& observers, uint64_t matchStamp,
						TObserverList& out);

				//! Checks whether any changed term is present in an observer index.
				//! \tparam TObserverMap Observer map type used by the selected index.
				//! \param map Term index to search.
				//! \param terms Changed terms.
				//! \return True when at least one changed term has registered observers.
				template <typename TObserverMap>
				GAIA_NODISCARD static bool has_terms(const TObserverMap& map, EntitySpan terms) {
					for (auto term: terms) {
						const auto it = map.find(EntityLookupKey(term));
						if (it != map.end() && !it->second.empty())
							return true;
					}

					return false;
				}

				//! Checks whether any changed pair uses a relation present in an observer index.
				//! \tparam TObserverMap Observer map type used by the selected index.
				//! \param world World used to resolve pair relations.
				//! \param map Relation index to search.
				//! \param terms Changed terms.
				//! \return True when at least one changed relation has registered observers.
				template <typename TObserverMap>
				GAIA_NODISCARD static bool has_pair_relations(World& world, const TObserverMap& map, EntitySpan terms);

				//! Collects observers for an exact changed term that is known to be observed.
				//! \tparam TObserverMap Observer map type used by the selected event.
				//! \tparam TObserverList Candidate observer list type.
				//! \param registry Registry receiving the matching runtime records.
				//! \param world World that owns the term.
				//! \param map Event index to search.
				//! \param term Changed term.
				//! \param matchStamp Stamp used to avoid duplicate candidates.
				//! \param out Receives matching observer runtime records.
				template <typename TObserverMap, typename TObserverList>
				static void collect_for_event_term(
						ObserverRegistry& registry, World& world, const TObserverMap& map, Entity term, uint64_t matchStamp,
						TObserverList& out);

				//! Collects observers registered for a semantic Is target.
				//! \tparam TObserverMap Observer map type used by the selected event.
				//! \tparam TObserverList Candidate observer list type.
				//! \param registry Registry receiving the matching runtime records.
				//! \param world World that owns the observer entities.
				//! \param map Semantic Is target index to search.
				//! \param target Is target used as the lookup key.
				//! \param matchStamp Stamp used to avoid duplicate candidates.
				//! \param out Receives matching observer runtime records.
				template <typename TObserverMap, typename TObserverList>
				static void collect_for_is_target(
						ObserverRegistry& registry, World& world, const TObserverMap& map, Entity target, uint64_t matchStamp,
						TObserverList& out);

				//! Visits inheritable component terms from a base entity and all of its bases.
				//! \tparam Func Callable invoked for every inheritable component term found.
				//! \param world World containing the inheritance graph.
				//! \param baseEntity First base entity to inspect.
				//! \param func Callable that receives each inheritable component term.
				template <typename Func>
				static void each_inherited_term(World& world, Entity baseEntity, Func&& func);

				//! Checks whether changed semantic Is pairs can reach an indexed base target.
				//! \tparam TObserverMap Observer map type used by the selected event.
				//! \param world World containing the inheritance graph.
				//! \param map Semantic Is target index to search.
				//! \param terms Changed terms.
				//! \return True when an exact or inherited base target is indexed.
				template <typename TObserverMap>
				GAIA_NODISCARD static bool has_semantic_is_terms(World& world, const TObserverMap& map, EntitySpan terms);

				//! Checks whether changed semantic Is pairs expose an indexed inherited component.
				//! \tparam TObserverMap Observer map type used by the selected event.
				//! \param world World containing the inheritance graph.
				//! \param map Component term index to search.
				//! \param terms Changed terms.
				//! \return True when a reachable base provides an observed inheritable component.
				template <typename TObserverMap>
				GAIA_NODISCARD static bool has_inherited_terms(World& world, const TObserverMap& map, EntitySpan terms);

				//! Collects observers for inheritable component terms supplied by a base entity.
				//! \tparam TObserverMap Observer map type used by the selected event.
				//! \tparam TObserverList Candidate observer list type.
				//! \param registry Registry receiving the matching runtime records.
				//! \param world World containing the inheritance graph.
				//! \param map Component term index to search.
				//! \param baseEntity First base entity to inspect.
				//! \param matchStamp Stamp used to avoid duplicate candidates.
				//! \param out Receives matching observer runtime records.
				template <typename TObserverMap, typename TObserverList>
				static void collect_for_inherited_terms(
						ObserverRegistry& registry, World& world, const TObserverMap& map, Entity baseEntity, uint64_t matchStamp,
						TObserverList& out);

				//! Parameters describing a batched observer target dispatch.
				struct ObserverDispatchDesc {
					//! Entities supplied to the callback.
					EntitySpan targets;
					//! Logical event reported by the callback iterator.
					ObserverEvent event = ObserverEvent::None;
					//! Target validation and snapshotting mode.
					ObserverExecMode mode = ObserverExecMode::PreMatched;
				};

				//! Runs one observer callback for a span of matching entities.
				//! \param world World supplied to the observer iterator.
				//! \param obs Observer callback and runtime state.
				//! \param targets Entities supplied to the callback.
				//! \param event Logical event reported by the callback iterator.
				static void execute_targets(World& world, ObserverRuntimeData& obs, EntitySpan targets, ObserverEvent event);

				//! Runs one observer callback for a span of entities using explicit validation and snapshot settings.
				//! \param world World supplied to the observer iterator.
				//! \param obs Observer callback and runtime state.
				//! \param desc Target span, logical event, and validation mode.
				static void execute_targets_with_mode(World& world, ObserverRuntimeData& obs, ObserverDispatchDesc desc);

				//! Term identity and match semantics used when evaluating direct `Is` transitions.
				struct TermMatchDesc {
					//! Queried component, entity, or pair id.
					Entity term = EntityBad;
					//! Match semantics configured for the term.
					QueryMatchKind matchKind = QueryMatchKind::Semantic;
				};

				//! Parameters used to filter targets on direct observers during semantic `Is` mutations.
				struct DirectIsFilterInput {
					//! World owning entities and inheritance state.
					const World& world;
					//! Candidate observer runtime data.
					const ObserverRuntimeData& obs;
					//! Added or removed ids that triggered this mutation event.
					EntitySpan excludedIds;
				};

				//! Returns whether an observer references any semantic `Is` or inheritable term.
				//! \param world World owning inheritance metadata.
				//! \param obs Observer runtime data to inspect.
				//! \return True when semantic `Is` membership checks are needed for \a obs.
				GAIA_NODISCARD static bool
				obs_uses_semantic_is_or_inherit(const World& world, const ObserverRuntimeData& obs);

				//! Returns whether \a entity satisfies \a desc using only direct ids and `Is` edges absent from \a excludedIds.
				//! \param world World owning entity and inheritance state.
				//! \param entity Entity being evaluated.
				//! \param desc Term and match semantics to check.
				//! \param excludedIds Ids being added or removed by the current mutation.
				//! \return True when \a entity already/still satisfies \a desc independently of \a excludedIds.
				GAIA_NODISCARD static bool entity_has_term_without_ids(
						const World& world, Entity entity, const TermMatchDesc& desc, EntitySpan excludedIds);

				//! Filters \a targets to entities whose membership in \a input.obs actually transitioned across \a input.excludedIds.
				//! \param input World, observer, and mutated id context.
				//! \param targets Candidate targets supplied to direct dispatch.
				//! \param outTargets Receives targets that actually transitioned.
				static void filter_direct_is_targets(
						const DirectIsFilterInput& input, EntitySpan targets, cnt::darray_ext<Entity, 32>& outTargets);

				//! Checks whether a direct observer plan accepts the changed entities.
				//! \param obs Observer whose execution plan is evaluated.
				//! \param archetype Archetype used for the query match.
				//! \param targets Changed entities within the archetype.
				//! \param pQueryInfo Optional query state already fetched by the caller.
				//! \return True when the observer should run for the targets.
				GAIA_NODISCARD static bool matches_direct_targets(
						ObserverRuntimeData& obs, const Archetype& archetype, EntitySpan targets, QueryInfo* pQueryInfo = nullptr);
			};

			using DiffDispatchCtx = DiffDispatcher::Context;

		private:
			//! Stable paged slot containing one observer runtime record.
			struct ObserverRuntimeSlot {
				uint32_t idx = 0;
				uint32_t gen = 0;
				ObserverRuntimeData runtime;

				//! Constructs a slot with the index and generation assigned by the paged list.
				//! \param index Slot index.
				//! \param generation Slot generation.
				ObserverRuntimeSlot(uint32_t index, uint32_t generation): idx(index), gen(generation) {}

				//! Creates a slot for paged-list allocation.
				//! \param index Slot index.
				//! \param generation Slot generation.
				//! \param pContext Unused allocation context.
				//! \return Newly initialized runtime slot.
				GAIA_NODISCARD static ObserverRuntimeSlot
				create(uint32_t index, uint32_t generation, [[maybe_unused]] void* pContext) {
					return ObserverRuntimeSlot(index, generation);
				}

				//! Returns the internal handle identifying a runtime slot.
				//! \param slot Runtime slot whose handle is requested.
				//! \return Internal generational slot handle.
				GAIA_NODISCARD static Entity handle(const ObserverRuntimeSlot& slot) {
					return Entity(slot.idx, slot.gen, false, false);
				}
			};

			using ObserverRuntimeSlots = cnt::paged_ilist<ObserverRuntimeSlot, Entity>;

			//! Reusable candidate storage for the outermost observer dispatch.
			cnt::darray<ObserverRuntimeData*> m_candidate_observers;
			//! Reusable candidate storage allocated only for nested observer dispatch levels.
			cnt::darray<cnt::darray<ObserverRuntimeData*>*> m_nested_candidate_observers;
			//! Number of candidate buffers currently borrowed by nested dispatches.
			uint32_t m_candidate_depth = 0;
			//! Stable runtime observer slots addressed by internal generational handles.
			ObserverRuntimeSlots m_observer_runtime_slots;
			//! Observer entity to stable runtime-slot handle mapping.
			cnt::map<EntityLookupKey, Entity> m_observer_data;
			//! Runtime slots removed by a callback and released after the outermost dispatch returns.
			cnt::darray<Entity> m_retired_observer_data;
			//! Owning world used to clear IsObserved flags and archetype observed-term counters on teardown.
			World* m_pWorld = nullptr;
			//! Number of active, possibly nested observer dispatches.
			uint32_t m_dispatch_depth = 0;
			//! True while teardown() is actively draining this registry.
			bool m_teardown_in_progress = false;
			//! Enum-indexed dispatch maps covering direct, semantic-Is, and diff observer buckets.
			cnt::sarray<ObserverEntityMap, ObserverIndexKindCount> m_index_maps;
			//! True when any OnSet observer is registered. Avoids a map probe on the common no-observer write path.
			bool m_hasOnSetObservers = false;
			//! OnAdd diff observer global and full fallback lists.
			DiffObserverLists m_diff_lists_add;
			//! OnDel diff observer global and full fallback lists.
			DiffObserverLists m_diff_lists_del;
			//! Cached propagated observer targets keyed by changed source root entity for O(1) eviction.
			cnt::map<EntityLookupKey, cnt::darray_ext<PropagatedTargetCacheRecord, 2>> m_propagated_target_cache;
			//! Monotonically increasing stamp used for O(1) deduplication.
			uint64_t m_current_match_stamp = 0;

			//! Borrows reusable candidate storage for one possibly nested dispatch pass.
			class CandidateScope final {
				ObserverRegistry& m_registry;
				cnt::darray<ObserverRuntimeData*>* m_pCandidates = nullptr;

			public:
				//! Borrows and clears the candidate list for the next dispatch depth.
				//! \param registry Registry that owns the reusable candidate storage.
				explicit CandidateScope(ObserverRegistry& registry): m_registry(registry) {
					const auto depth = m_registry.m_candidate_depth++;
					if (depth == 0) {
						m_pCandidates = &m_registry.m_candidate_observers;
					} else {
						const auto nestedIdx = depth - 1;
						if (nestedIdx == m_registry.m_nested_candidate_observers.size())
							m_registry.m_nested_candidate_observers.push_back(new cnt::darray<ObserverRuntimeData*>());
						m_pCandidates = m_registry.m_nested_candidate_observers[nestedIdx];
					}
					m_pCandidates->clear();
				}

				//! Returns the candidate list reserved for this dispatch depth.
				//! \return Writable reusable candidate list.
				GAIA_NODISCARD cnt::darray<ObserverRuntimeData*>& candidates() {
					return *m_pCandidates;
				}

				//! Releases the borrowed candidate list.
				~CandidateScope() {
					GAIA_ASSERT(m_registry.m_candidate_depth > 0);
					--m_registry.m_candidate_depth;
				}

				CandidateScope(CandidateScope&&) = delete;
				CandidateScope(const CandidateScope&) = delete;
				CandidateScope& operator=(CandidateScope&&) = delete;
				CandidateScope& operator=(const CandidateScope&) = delete;
			};

			//! Keeps removed runtime records alive while user callbacks can still be executing them.
			class DispatchScope final {
				ObserverRegistry& m_registry;

			public:
				//! Starts a nested observer dispatch.
				//! \param registry Registry whose runtime records must remain stable.
				explicit DispatchScope(ObserverRegistry& registry): m_registry(registry) {
					++m_registry.m_dispatch_depth;
				}

				//! Finishes a nested observer dispatch and releases deferred runtime records when possible.
				~DispatchScope() {
					GAIA_ASSERT(m_registry.m_dispatch_depth > 0);
					if (m_registry.m_dispatch_depth == 1 && !m_registry.m_teardown_in_progress)
						m_registry.release_retired_observer_data();
					--m_registry.m_dispatch_depth;
				}

				DispatchScope(DispatchScope&&) = delete;
				DispatchScope(const DispatchScope&) = delete;
				DispatchScope& operator=(DispatchScope&&) = delete;
				DispatchScope& operator=(const DispatchScope&) = delete;
			};

			//! Clears IsObserved flags and archetype observed-term counters on the owning World.
			inline void clear_world_observed_flags();

			//! Releases runtime records removed during observer dispatch.
			void release_retired_observer_data() {
				// Drain through a local batch in a loop so a capture destructor retiring another
				// observer cannot invalidate iteration or leave handles behind.
				while (!m_retired_observer_data.empty()) {
					auto retired = GAIA_MOV(m_retired_observer_data);
					m_retired_observer_data.clear();
					for (auto handle: retired) {
						if (!m_observer_runtime_slots.has(handle))
							continue;
						auto& obs = m_observer_runtime_slots[handle.id()].runtime;
						obs.entity = EntityBad;
						obs.plan = {};
						obs.lastMatchStamp = 0;
						obs.query = {};
						obs.on_each_func = {};
						m_observer_runtime_slots.free(handle);
					}
				}
			}

			//! Deletes a runtime record immediately or defers it while a callback may still use it.
			//! \param handle Runtime slot removed from the live lookup map.
			void retire_observer_data(Entity handle) {
				GAIA_ASSERT(m_observer_runtime_slots.has(handle));
				auto& obs = m_observer_runtime_slots[handle.id()].runtime;
				obs.entity = EntityBad;
				if (m_dispatch_depth == 0) {
					// Hold DispatchScope around capture destruction so is_dispatching() stays true and any
					// nested observer deletion defers cleanly without allocating on ordinary single deletes.
					DispatchScope dispatchScope(*this);
					obs.plan = {};
					obs.lastMatchStamp = 0;
					obs.query = {};
					obs.on_each_func = {};
					m_observer_runtime_slots.free(handle);
				} else {
					m_retired_observer_data.push_back(handle);
				}
			}

			//! Returns the mutable dispatch index map for \a kind.
			GAIA_NODISCARD ObserverEntityMap& index_map(ObserverIndexKind kind) {
				return m_index_maps[(uint8_t)kind];
			}

			//! Returns the read-only dispatch index map for \a kind.
			GAIA_NODISCARD const ObserverEntityMap& index_map(ObserverIndexKind kind) const {
				return m_index_maps[(uint8_t)kind];
			}

			//! Resolves the diff index map kind for an event and slot.
			GAIA_NODISCARD static constexpr ObserverIndexKind diff_map_kind(ObserverEvent event, DiffMapSlot slot) {
				const uint8_t base = (uint8_t)(event == ObserverEvent::OnAdd ? ObserverIndexKind::DiffAddDirect
																																		 : ObserverIndexKind::DiffDelDirect);
				return (ObserverIndexKind)(base + (uint8_t)slot);
			}

			//! Returns the mutable diff map for \a event and \a slot.
			GAIA_NODISCARD ObserverEntityMap& diff_map(ObserverEvent event, DiffMapSlot slot) {
				GAIA_ASSERT(event == ObserverEvent::OnAdd || event == ObserverEvent::OnDel);
				return index_map(diff_map_kind(event, slot));
			}

			//! Returns the read-only diff map for \a event and \a slot.
			GAIA_NODISCARD const ObserverEntityMap& diff_map(ObserverEvent event, DiffMapSlot slot) const {
				GAIA_ASSERT(event == ObserverEvent::OnAdd || event == ObserverEvent::OnDel);
				return index_map(diff_map_kind(event, slot));
			}

			//! Returns the mutable diff fallback lists for an add or delete event.
			//! \param event Observer event whose lists are requested.
			//! \return Mutable diff lists.
			GAIA_NODISCARD DiffObserverLists& diff_lists(ObserverEvent event) {
				GAIA_ASSERT(event == ObserverEvent::OnAdd || event == ObserverEvent::OnDel);
				return event == ObserverEvent::OnAdd ? m_diff_lists_add : m_diff_lists_del;
			}

			//! Returns the read-only diff fallback lists for an add or delete event.
			//! \param event Observer event whose lists are requested.
			//! \return Read-only diff lists.
			GAIA_NODISCARD const DiffObserverLists& diff_lists(ObserverEvent event) const {
				GAIA_ASSERT(event == ObserverEvent::OnAdd || event == ObserverEvent::OnDel);
				return event == ObserverEvent::OnAdd ? m_diff_lists_add : m_diff_lists_del;
			}

			//! Maps a logical observer event and query operation to the structural mutation that can trigger it.
			//! \param event Logical event requested by the observer.
			//! \param op Query operation applied to the indexed term.
			//! \return Structural add or delete event used for index lookup.
			GAIA_NODISCARD static ObserverEvent structural_event(ObserverEvent event, QueryOpKind op) {
				if (op != QueryOpKind::Not || event == ObserverEvent::OnSet || event == ObserverEvent::None)
					return event;
				return event == ObserverEvent::OnAdd ? ObserverEvent::OnDel : ObserverEvent::OnAdd;
			}

			//! Checks whether a term has storage that can carry the observed flag.
			//! \param world World that owns the term records.
			//! \param term Component or pair term to inspect.
			//! \return True when the term can be marked as observed.
			GAIA_NODISCARD static bool can_mark_term_observed(World& world, Entity term);

			//! Checks whether a term uses semantic Is matching rather than exact pair matching.
			//! \param term Query term to inspect.
			//! \param matchKind Matching policy selected for the query term.
			//! \return True when changes to the target's inheritance chain can satisfy the term.
			GAIA_NODISCARD static bool is_semantic_is_term(Entity term, QueryMatchKind matchKind = QueryMatchKind::Semantic);

			//! Updates the observed flag and matching archetype counters for a concrete term.
			//! \param world World that owns the term and archetypes.
			//! \param term Concrete component or pair term.
			//! \param observed New observed state.
			void mark_term_observed(World& world, Entity term, bool observed);

			//! Removes an observer from every dispatch index without deleting its runtime data.
			//! \param world World that owns the observer and observed-term flags.
			//! \param observer Observer entity to remove from the indexes.
			//! \param obsData Runtime data carrying the tracked index entries for \a observer.
			void remove_observer_indices(World& world, Entity observer, ObserverRuntimeData& obsData);

			//! Adds an observer to the list stored under a term.
			//! Duplicate entries are allowed by this helper.
			//! \tparam TObserverMap Observer map type.
			//! \param map Observer map to update.
			//! \param term Lookup term.
			//! \param observer Observer entity to append.
			template <typename TObserverMap>
			static void add_observer_to_map(TObserverMap& map, Entity term, Entity observer) {
				const auto entityKey = EntityLookupKey(term);
				const auto it = map.find(entityKey);
				if (it == map.end())
					map.emplace(entityKey, cnt::darray<Entity>{observer});
				else
					it->second.push_back(observer);
			}

			//! Adds an observer to the list stored under a term unless it is already present.
			//! \tparam TObserverMap Observer map type.
			//! \param map Observer map to update.
			//! \param term Lookup term.
			//! \param observer Observer entity to add.
			template <typename TObserverMap>
			static void add_observer_to_map_unique(TObserverMap& map, Entity term, Entity observer) {
				const auto entityKey = EntityLookupKey(term);
				const auto it = map.find(entityKey);
				if (it == map.end())
					map.emplace(entityKey, cnt::darray<Entity>{observer});
				else
					add_observer_to_list(it->second, observer);
			}

			//! Appends an observer entity when the list does not already contain it.
			//! \param list Observer list to update.
			//! \param observer Observer entity to add.
			static void add_observer_to_list(cnt::darray<Entity>& list, Entity observer) {
				if (core::has(list, observer))
					return;
				list.push_back(observer);
			}

			//! Removes every occurrence of an observer entity from a list.
			//! \param list Observer list to update.
			//! \param observer Observer entity to remove.
			static void remove_observer_from_list(cnt::darray<Entity>& list, Entity observer) {
				for (uint32_t i = 0; i < list.size();) {
					if (list[i] == observer)
						core::swap_erase_unsafe(list, i);
					else
						++i;
				}
			}
			//! Checks whether a map entry refers to at least one live observer.
			//! \tparam TObserverMap Observer map type.
			//! \param map Observer map to inspect.
			//! \param termKey Lookup key within the map.
			//! \return True when the entry contains a live observer runtime record.
			template <typename TObserverMap>
			GAIA_NODISCARD bool observer_map_has_observers(const TObserverMap& map, const EntityLookupKey& termKey) const {
				const auto it = map.find(termKey);
				if (it == map.end())
					return false;

				for (const auto observer: it->second) {
					if (m_observer_data.find(EntityLookupKey(observer)) != m_observer_data.end())
						return true;
				}
				return false;
			}

			//! Collects entities reachable from a changed source under an observer traversal plan.
			//! \param world World containing the relation graph.
			//! \param relation Relation followed from the root.
			//! \param root Entity where traversal starts.
			//! \param travKind Directions and self matching allowed by the query term.
			//! \param travDepth Maximum number of relation steps.
			//! \param visitStamp World visit stamp used to reject duplicate entities.
			//! \param outTargets Receives each reachable entity once.
			static void collect_traversal_descendants(
					World& world, Entity relation, Entity root, QueryTravKind travKind, uint8_t travDepth, uint64_t visitStamp,
					cnt::darray<Entity>& outTargets);

			//! Returns propagated observer targets, rebuilding the cache when either relation changed.
			//! \param registry Registry that owns the propagation cache.
			//! \param world World containing the relation graph.
			//! \param obs Observer that supplies the binding and traversal plan.
			//! \param changedSource Source entity whose change may affect bound entities.
			//! \return Cache entry containing the normalized affected entities.
			static PropagatedTargetCacheEntry& ensure_propagated_targets_cached(
					ObserverRegistry& registry, World& world, const ObserverRuntimeData& obs, Entity changedSource);

			//! Appends cached propagated targets without duplicates across changed sources.
			//! \param registry Registry that owns the propagation cache.
			//! \param world World used for entity visit stamps.
			//! \param obs Observer that supplies the propagation plan.
			//! \param changedSource Source entity being expanded.
			//! \param visitStamp Visit stamp shared by the complete expansion.
			//! \param visitedPairs Pair targets already appended during this expansion.
			//! \param outTargets Receives targets not seen for an earlier source.
			static void collect_propagated_targets_cached(
					ObserverRegistry& registry, World& world, const ObserverRuntimeData& obs, Entity changedSource,
					uint64_t visitStamp, cnt::set<EntityLookupKey>& visitedPairs, cnt::darray<Entity>& outTargets);

			//! Appends cached propagated targets for one changed source.
			//! \param registry Registry that owns the propagation cache.
			//! \param world World containing the relation graph.
			//! \param obs Observer that supplies the propagation plan.
			//! \param changedSource Source entity being expanded.
			//! \param outTargets Receives the cached targets.
			static void add_propagated_targets_cached(
					ObserverRegistry& registry, World& world, const ObserverRuntimeData& obs, Entity changedSource,
					cnt::darray<Entity>& outTargets);

			//! Narrows a propagated diff observer to entities affected through source traversal.
			//! \param registry Registry that owns the propagation cache.
			//! \param world World containing the relation graph.
			//! \param obs Observer whose diff plan is evaluated.
			//! \param changedTerms Terms changed by the mutation.
			//! \param changedSources Source entities changed by the mutation.
			//! \param outTargets Receives entities whose query result may have changed.
			//! \return True when the plan could produce a complete target set.
			GAIA_NODISCARD static bool collect_source_traversal_diff_targets(
					ObserverRegistry& registry, World& world, ObserverRuntimeData& obs, EntitySpan changedTerms,
					EntitySpan changedSources, cnt::darray<Entity>& outTargets);

			//! Chooses the target narrowing method required by an observer diff plan.
			//! \param registry Registry that owns propagated target caches.
			//! \param world World containing the changed entities.
			//! \param obs Observer whose plan is evaluated.
			//! \param changedTerms Terms changed by the mutation.
			//! \param changedTargets Entities directly changed by the mutation.
			//! \param outTargets Receives the complete possible target set when narrowing succeeds.
			//! \return True when the caller can safely avoid a full query scan.
			GAIA_NODISCARD static bool collect_diff_targets_for_observer(
					ObserverRegistry& registry, World& world, ObserverRuntimeData& obs, EntitySpan changedTerms,
					EntitySpan changedTargets, cnt::darray<Entity>& outTargets);

			//! Checks whether changed terms invalidate traversal data used by an observer query.
			//! \param world World used to resolve pair relations.
			//! \param obs Observer whose traversal relations are inspected.
			//! \param changedTerms Terms changed by the mutation.
			//! \return True when a changed pair uses one of the observer's traversal relations.
			GAIA_NODISCARD static bool
			observer_uses_changed_traversal_relation(World& world, const ObserverRuntimeData& obs, EntitySpan changedTerms);

			//! Checks whether a pair endpoint can match more than one entity.
			//! \param endpoint Pair relation or target identifier.
			//! \return True for wildcard and variable endpoints.
			GAIA_NODISCARD static bool is_dynamic_pair_endpoint(EntityId endpoint) {
				return is_wildcard(endpoint) || is_variable(endpoint);
			}

			//! Splits a concrete pair term into normalized relation and target endpoints.
			//! \param term Pair term to split.
			//! \param rel Destination relation entity.
			//! \param tgt Destination target entity.
			static void pair_endpoint_entities(Entity term, Entity& rel, Entity& tgt) {
				GAIA_ASSERT(term.pair());
				rel = Entity((EntityId)term.id(), 0, false, false);
				tgt = Entity((EntityId)term.gen(), 0, false, false);
			}

			//! Checks whether a changed concrete term cannot identify all observers for a query term.
			//! \param term Observer query term.
			//! \return True when the term requires the global diff observer list.
			GAIA_NODISCARD static bool is_observer_term_globally_dynamic(Entity term) {
				if (term == EntityBad || term == All)
					return true;

				if (!term.pair())
					return is_variable((EntityId)term.id());

				const bool relDynamic = is_dynamic_pair_endpoint(term.id());
				const bool tgtDynamic = is_dynamic_pair_endpoint(term.gen());
				return relDynamic && tgtDynamic;
			}

		public:
			//! Checks whether a term has at least one live direct observer.
			//! \param term Exact component or pair term.
			//! \return True when a live direct observer is registered for the term.
			GAIA_NODISCARD bool has_direct_observers(Entity term) const {
				const auto termKey = EntityLookupKey(term);
				return observer_map_has_observers(index_map(ObserverIndexKind::Add), termKey) ||
							 observer_map_has_observers(index_map(ObserverIndexKind::Del), termKey) ||
							 observer_map_has_observers(index_map(ObserverIndexKind::Set), termKey);
			}

			//! Checks whether a term has at least one live direct or diff observer.
			//! \param term Exact component or pair term.
			//! \return True when a live observer is registered for the term.
			GAIA_NODISCARD bool has_observers(Entity term) const {
				if (has_direct_observers(term))
					return true;
				const auto termKey = EntityLookupKey(term);
				return observer_map_has_observers(index_map(ObserverIndexKind::DiffAddDirect), termKey) ||
							 observer_map_has_observers(index_map(ObserverIndexKind::DiffDelDirect), termKey);
			}

			//! Returns whether any direct OnAdd observer can be dispatched.
			//! \return True if at least one direct OnAdd observer is registered.
			GAIA_NODISCARD bool has_direct_on_add_observers() const {
				return !index_map(ObserverIndexKind::Add).empty() || !index_map(ObserverIndexKind::AddIs).empty();
			}

			//! Returns whether any direct OnDel observer can be dispatched.
			//! \return True if at least one direct OnDel observer is registered.
			GAIA_NODISCARD bool has_direct_on_del_observers() const {
				return !index_map(ObserverIndexKind::Del).empty() || !index_map(ObserverIndexKind::DelIs).empty();
			}

			//! Returns whether any diff-dispatched OnAdd observer is registered.
			//! \return True if at least one diff OnAdd observer is registered.
			GAIA_NODISCARD bool has_diff_on_add_observers() const {
				return !m_diff_lists_add.all.empty();
			}

			//! Returns whether any diff-dispatched observer reacts to structural removals.
			//! Includes monitor OnDel observers as well as OnAdd observers whose negated terms can become satisfied on removal.
			//! \return True if at least one diff observer is indexed for structural removals.
			GAIA_NODISCARD bool has_diff_on_del_observers() const {
				return !m_diff_lists_del.all.empty();
			}

			//! Returns whether any OnAdd observer can be dispatched.
			//! \return True if at least one OnAdd observer is registered.
			GAIA_NODISCARD bool has_on_add_observers() const {
				return !index_map(ObserverIndexKind::Add).empty() || !index_map(ObserverIndexKind::AddIs).empty() ||
							 !m_diff_lists_add.empty();
			}

			//! Returns whether any OnDel observer can be dispatched.
			//! \return True if at least one OnDel observer is registered.
			GAIA_NODISCARD bool has_on_del_observers() const {
				return !index_map(ObserverIndexKind::Del).empty() || !index_map(ObserverIndexKind::DelIs).empty() ||
							 !m_diff_lists_del.empty();
			}

			//! Returns whether any OnSet observer is registered.
			//! \return True if at least one OnSet observer is registered.
			GAIA_NODISCARD bool has_on_set_observers() const {
				return m_hasOnSetObservers;
			}

			//! Returns whether an OnSet observer may observe writes for the given changed term.
			//! \param term Exact changed term.
			//! \return True if an exact or wildcard-pair OnSet observer is registered.
			GAIA_NODISCARD bool has_on_set_observers(Entity term) const {
				if (!m_hasOnSetObservers)
					return false;

				const auto& setMap = index_map(ObserverIndexKind::Set);
				if (observer_map_has_observers(setMap, EntityLookupKey(term)))
					return true;
				if (!term.pair())
					return false;

				Entity rel, tgt;
				pair_endpoint_entities(term, rel, tgt);
				return observer_map_has_observers(setMap, EntityLookupKey(Pair(rel, All))) ||
							 observer_map_has_observers(setMap, EntityLookupKey(Pair(All, tgt))) ||
							 observer_map_has_observers(setMap, EntityLookupKey(Pair(All, All)));
			}

			//! Adds one observer query term to the indexes used by before-and-after dispatch.
			//! \param world World containing the observer entity and pair records.
			//! \param observer Observer entity being indexed.
			//! \param op Query operation applied to the term.
			//! \param term Query term that may be affected by a mutation.
			//! \param options Source and traversal settings for the query term.
			void add_diff_observer_term(
					World& world, Entity observer, QueryOpKind op, Entity term, const QueryTermOptions& options);

			//! Starts before-and-after dispatch around a world mutation.
			//! \param world World about to be changed.
			//! \param event Add or delete event produced by the mutation.
			//! \param terms Terms changed by the mutation.
			//! \param targetEntities Entities directly changed by the mutation, when known.
			//! \return Context to pass to finish_diff after the mutation.
			GAIA_NODISCARD DiffDispatchCtx
			prepare_diff(World& world, ObserverEvent event, EntitySpan terms, EntitySpan targetEntities = {});

			//! Starts add dispatch for entities that will be created by the mutation.
			//! \param world World in which the entities will be created.
			//! \param terms Terms assigned to the new entities.
			//! \return Context that accepts the created entities through add_diff_targets.
			GAIA_NODISCARD DiffDispatchCtx prepare_diff_add_new(World& world, EntitySpan terms);

			//! Adds newly created entities to an active diff dispatch context.
			//! \param world World containing the new entities.
			//! \param ctx Context returned by prepare_diff_add_new.
			//! \param targets Newly created entities.
			void add_diff_targets(World& world, DiffDispatchCtx& ctx, EntitySpan targets);

			//! Completes before-and-after dispatch and runs matching observer callbacks.
			//! \param world World after the mutation.
			//! \param ctx Context returned by a prepare_diff function.
			void finish_diff(World& world, DiffDispatchCtx&& ctx);

			//! Binds the owning World so direct teardown() clears World observed-term flags.
			//! \param world Owning World instance.
			void bind_world(World& world) noexcept {
				m_pWorld = &world;
			}

			//! Returns true while any observer dispatch, capture destruction, or teardown scope is active.
			//! \return True when m_dispatch_depth is nonzero.
			GAIA_NODISCARD bool is_dispatching() const noexcept {
				return m_dispatch_depth != 0;
			}

			//! Returns true when live or retired observer runtime entries currently exist.
			//! \return True when any observer runtime entry is present.
			GAIA_NODISCARD bool has_runtime_entries() const noexcept {
				return !m_observer_data.empty() || !m_retired_observer_data.empty() || m_observer_runtime_slots.item_count() != 0;
			}

			//! Releases observer callbacks, queries, indexes, and cached dispatch data.
			void teardown() {
				if (m_teardown_in_progress)
					return;

				GAIA_ASSERT(m_dispatch_depth == 0 && m_candidate_depth == 0);
				struct TeardownGuard {
					bool& flag;
					explicit TeardownGuard(bool& f) noexcept: flag(f) {
						flag = true;
					}
					~TeardownGuard() {
						flag = false;
					}
				} teardownGuard(m_teardown_in_progress);
				DispatchScope dispatchScope(*this);

				for (;;) {
					for (auto& map: m_index_maps)
						map = {};
					m_hasOnSetObservers = false;
					m_diff_lists_add = {};
					m_diff_lists_del = {};
					m_propagated_target_cache = {};
					m_candidate_observers = {};
					for (auto* pCandidates: m_nested_candidate_observers)
						delete pCandidates;
					m_nested_candidate_observers = {};
					m_candidate_depth = 0;

					auto observerData = GAIA_MOV(m_observer_data);
					m_observer_data = {};
					auto retiredData = GAIA_MOV(m_retired_observer_data);
					m_retired_observer_data = {};
					auto runtimeSlots = GAIA_MOV(m_observer_runtime_slots);
					m_observer_runtime_slots = {};

					if (runtimeSlots.item_count() == 0 && observerData.empty() && retiredData.empty())
						break;

					for (auto& slot: runtimeSlots) {
						auto& obs = slot.runtime;
						obs.entity = EntityBad;
						obs.plan = {};
						obs.lastMatchStamp = 0;
						obs.query = {};
						obs.on_each_func = {};
					}
				}

				clear_world_observed_flags();
			}

			//! Returns writable runtime storage for an observer, creating it when needed.
			//! \param observer Observer entity used as the storage key.
			//! \return Writable observer runtime record.
			ObserverRuntimeData& data_add(Entity observer) {
				const auto key = EntityLookupKey(observer);
				const auto it = m_observer_data.find(key);
				if (it != m_observer_data.end())
					return m_observer_runtime_slots[it->second.id()].runtime;

				const auto handle = m_observer_runtime_slots.alloc(nullptr);
				m_observer_data.emplace(key, handle);
				return m_observer_runtime_slots[handle.id()].runtime;
			}

			//! Finds writable runtime storage for an observer.
			//! \param observer Observer entity used as the storage key.
			//! \return Runtime record, or null when the observer is not registered.
			GAIA_NODISCARD ObserverRuntimeData* data_try(Entity observer) {
				const auto it = m_observer_data.find(EntityLookupKey(observer));
				if (it == m_observer_data.end() || !m_observer_runtime_slots.has(it->second))
					return nullptr;
				return &m_observer_runtime_slots[it->second.id()].runtime;
			}

			//! Finds read-only runtime storage for an observer.
			//! \param observer Observer entity used as the storage key.
			//! \return Runtime record, or null when the observer is not registered.
			GAIA_NODISCARD const ObserverRuntimeData* data_try(Entity observer) const {
				const auto it = m_observer_data.find(EntityLookupKey(observer));
				if (it == m_observer_data.end() || !m_observer_runtime_slots.has(it->second))
					return nullptr;
				return &m_observer_runtime_slots[it->second.id()].runtime;
			}

			//! Returns writable runtime storage for a registered observer.
			//! \param observer Registered observer entity.
			//! \return Writable observer runtime record.
			GAIA_NODISCARD ObserverRuntimeData& data(Entity observer) {
				auto* pData = data_try(observer);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Returns read-only runtime storage for a registered observer.
			//! \param observer Registered observer entity.
			//! \return Read-only observer runtime record.
			GAIA_NODISCARD const ObserverRuntimeData& data(Entity observer) const {
				const auto* pData = data_try(observer);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Returns whether \a term may be satisfied via semantic `Is` inheritance.
			//! \param world World owning the term and inheritance metadata.
			//! \param term Query term to inspect.
			//! \param matchKind Match semantics configured for the term.
			//! \return True when \a term can match entities through semantic `Is` inheritance.
			GAIA_NODISCARD static bool
			term_may_inherit(const World& world, Entity term, QueryMatchKind matchKind = QueryMatchKind::Semantic);

			//! Marks a concrete term when observers were registered before the term existed.
			//! \param world World that owns the new term.
			//! \param term Newly available component or concrete pair term.
			void try_mark_term_observed(World& world, Entity term);

			//! Registers an observer under one of its query terms.
			//! \param world World containing the observer entity.
			//! \param term Query term used to find the observer during mutations.
			//! \param observer Observer entity being registered.
			//! \param op Query operation applied to the term.
			//! \param matchKind Observer match policy used for the registered term.
			void
			add(World& world, Entity term, Entity observer, QueryOpKind op,
					QueryMatchKind matchKind = QueryMatchKind::Semantic);

			//! Removes an observer entity or all observer registrations for a term.
			//! \param world World that owns the observer indexes.
			//! \param term Observer entity or observed term being removed.
			void del(World& world, Entity term);

			//! Descriptor for direct OnAdd dispatch with optional pre-mutation revalidation.
			struct DirectOnAddDesc {
				//! World containing the changed entities.
				World& world;
				//! Archetype after the terms were added.
				const Archetype& archetype;
				//! Terms added by the mutation.
				EntitySpan entsAdded{};
				//! Entities that received the terms.
				EntitySpan targets{};
				//! True when a caller callback may have mutated targets before OnAdd ran.
				bool targetsPreMutated = false;
				//! True when entsAdded, extraCreationTerms, archetype ids, and bases cover the full creation set.
				bool termsAreCompleteCreationSet = false;
				//! Additional non-table ids already present at creation time that are not listed in entsAdded.
				EntitySpan extraCreationTerms{};
			};

			//! Dispatches a direct add event.
			//! \param world World containing the changed entities.
			//! \param archetype Archetype after the terms were added.
			//! \param entsAdded Terms added by the mutation.
			//! \param targets Entities that received the terms.
			void on_add(World& world, const Archetype& archetype, EntitySpan entsAdded, EntitySpan targets);

			//! Dispatches a direct add event with caller-provided revalidation options.
			//! \param desc Dispatch descriptor. When targetsPreMutated is true, targets must be a caller-owned snapshot.
			void on_add(const DirectOnAddDesc& desc);

			//! Dispatches a direct delete event.
			//! \param world World containing the changed entities.
			//! \param archetype Archetype before the terms were removed.
			//! \param entsRemoved Terms removed by the mutation.
			//! \param targets Entities that lost the terms.
			void on_del(World& world, const Archetype& archetype, EntitySpan entsRemoved, EntitySpan targets);

			//! Cold-path helper evicting cached propagated observer targets keyed by \a entity.
			//! \param entity Entity being finalized and removed from the world.
			GAIA_NOINLINE void evict_propagated_target_cache_slow(Entity entity) {
				m_propagated_target_cache.erase(EntityLookupKey(entity));
			}

			//! Evicts cached propagated observer targets keyed by \a entity.
			//! \param entity Entity being finalized and removed from the world.
			GAIA_FORCEINLINE void evict_propagated_target_cache(Entity entity) {
				if GAIA_UNLIKELY (!m_propagated_target_cache.empty())
					evict_propagated_target_cache_slow(entity);
			}

			//! Dispatches a component write event.
			//! \param world World containing the written component.
			//! \param term Exact component or pair that was written.
			//! \param targets Entities whose value was written.
			void on_set(World& world, Entity term, EntitySpan targets);

#if GAIA_ECS_TEST_HOOKS
			//! Test hook exposing DiffDispatcher::same_query_ctx for regression tests.
			GAIA_NODISCARD static bool test_same_query_ctx(const QueryCtx& left, const QueryCtx& right) {
				return DiffDispatcher::same_query_ctx(left, right);
			}

			//! Test hook returning the number of root keys currently retained in the propagated target cache.
			GAIA_NODISCARD uint32_t test_propagated_target_cache_size() const {
				return (uint32_t)m_propagated_target_cache.size();
			}
#endif
		};
	} // namespace ecs
} // namespace gaia
#endif
