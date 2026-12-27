#pragma once
#include "gaia/config/config.h"

namespace gaia {
	namespace ecs {
		//! Returns the world's current structural version.
		inline uint32_t world_version(const World& world) {
			return world.m_worldVersion;
		}

		//! Returns the world's structural chunk/row version.
		//! Increments whenever entities change chunks/rows or chunks are deleted.
		inline uint32_t world_structural_version(const World& world) {
			return world.m_structuralVersion;
		}

		//! Returns the version of the world's pending archetype-deletion set.
		inline uint32_t world_archetype_delete_version(const World& world) {
			return world.m_archetypeDeleteVersion;
		}

		//! Returns the resolved scheduler bound to \a world.
		//! \param world World instance.
		//! \return Bound scheduler or the default scheduler when none was installed.
		inline const Sched& world_sched(const World& world) {
			return world.sched();
		}

		//! Iterates direct targets of \a entity for the given relation.
		//! \param world World to query.
		//! \param entity Source entity.
		//! \param relation Relation to traverse.
		//! \param ctx Opaque callback context.
		//! \param func Callback invoked for each target.
		inline void
		world_each_target(const World& world, Entity entity, Entity relation, void* ctx, void (*func)(void*, Entity)) {
			world.targets(entity, relation, [ctx, func](Entity target) {
				func(ctx, target);
			});
		}

		namespace detail {
			//! Thread-local reentrant stack of QueryMatchScratch frames.
			struct ThreadQueryMatchScratch {
				cnt::darray<QueryMatchScratch*> stack;
				uint32_t depth = 0;

				~ThreadQueryMatchScratch() {
					for (auto* pScratch: stack) {
						if (pScratch != nullptr) {
							pScratch->~QueryMatchScratch();
							mem::AllocHelper::free(pScratch);
						}
					}
				}
			};

			using QueryMatchScratchTls = ThreadLocalScratch<ThreadQueryMatchScratch>;

			//! Tracks whether the calling thread's ThreadQueryMatchScratch has already been destroyed during teardown.
			//! Static World instances destroyed during exit() run after main-thread thread_local destructors, so
			//! query_match_scratch_acquire/release fall back to World-owned storage once this flag is set.
			inline bool& thread_query_match_scratch_destroyed() {
				return QueryMatchScratchTls::destroyed();
			}

			//! Returns the calling thread's query-match scratch stack (valid while !thread_query_match_scratch_destroyed()).
			//! \return Thread-local scratch stack reference.
			inline ThreadQueryMatchScratch& thread_query_match_scratch() {
				return QueryMatchScratchTls::get();
			}
		} // namespace detail

		//! Acquires temporary scratch storage used during query matching.
		//! Stored thread-locally so concurrent uquery() and disjoint query matching never race on World.
		//! Allocates via AllocHelper rather than SmallBlockAllocator so thread-local scratch neither holds
		//! SmallBlockAllocator pages across World lifetimes nor depends on SmallBlockAllocator at thread exit.
		//! Falls back to World-owned scratch if invoked during process teardown after TLS destruction.
		//! \param world Owning world (used for post-TLS teardown fallback).
		//! \return Scratch storage reference.
		inline QueryMatchScratch& query_match_scratch_acquire(World& world) {
			if GAIA_UNLIKELY (detail::thread_query_match_scratch_destroyed()) {
				if (world.m_queryMatchScratchDepth == world.m_queryMatchScratchStack.size()) {
					auto* pScratch = mem::AllocHelper::alloc<QueryMatchScratch>(1);
					::new (pScratch) QueryMatchScratch();
					world.m_queryMatchScratchStack.push_back(pScratch);
				}

				auto& scratch = *world.m_queryMatchScratchStack[world.m_queryMatchScratchDepth++];
				scratch.clear_temporary_matches_keep_stamps();
				return scratch;
			}

			auto& tls = detail::thread_query_match_scratch();
			if (tls.depth == tls.stack.size()) {
				auto* pScratch = mem::AllocHelper::alloc<QueryMatchScratch>(1);
				::new (pScratch) QueryMatchScratch();
				tls.stack.push_back(pScratch);
			}

			auto& scratch = *tls.stack[tls.depth++];
			scratch.clear_temporary_matches_keep_stamps();
			return scratch;
		}

		//! Releases previously acquired query-match scratch storage.
		//! \param world Owning world (used for post-TLS teardown fallback).
		//! \param keepStamps Whether stamp buffers should be preserved.
		inline void query_match_scratch_release(World& world, bool keepStamps) {
			if GAIA_UNLIKELY (detail::thread_query_match_scratch_destroyed()) {
				GAIA_ASSERT(world.m_queryMatchScratchDepth > 0);
				auto& scratch = *world.m_queryMatchScratchStack[--world.m_queryMatchScratchDepth];
				if (keepStamps)
					scratch.clear_temporary_matches_keep_stamps();
				else
					scratch.clear_temporary_matches();
				return;
			}

			auto& tls = detail::thread_query_match_scratch();
			GAIA_ASSERT(tls.depth > 0);
			auto& scratch = *tls.stack[--tls.depth];
			if (keepStamps)
				scratch.clear_temporary_matches_keep_stamps();
			else
				scratch.clear_temporary_matches();
		}

		//! Invalidates sorted queries affected by \a entity.
		//! \param world World owning the queries.
		//! \param entity Changed entity.
		GAIA_FORCEINLINE void world_invalidate_sorted_queries_for_entity(World& world, Entity entity) {
			// Sorting is rarely used, so one predictable branch keeps the hot write path free of the
			// invalidation machinery for both serial and parallel writes.
			if GAIA_LIKELY (!world.has_sorted_queries())
				return;

			if (world.deferred_exec_active()) {
				// Only record entities a sorted query actually depends on, so the defer queue stays
				// empty for the common case where no component carried a sorted query.
				if (!world.has_sorted_queries_for_entity(entity))
					return;
				if (detail::worker_exec_try_record_sort_inv(world, entity))
					return;
			}
			world.invalidate_sorted_queries_for_entity(entity);
		}

		//! Invalidates all sorted queries in \a world.
		//! \param world World owning the queries.
		inline void world_invalidate_sorted_queries(World& world) {
			world.invalidate_sorted_queries();
		}

		//! Invalidates cached sorted queries other than \a skipHandle whose matched archetypes intersect \a archetypes.
		//! \param world World owning the query cache.
		//! \param skipHandle Handle of the sorted query that updated chunk row order, or invalid for uncached callers.
		//! \param archetypes Sorted archetypes whose chunk row order changed.
		inline void world_invalidate_conflicting_sorted_queries(
				World& world, QueryHandle skipHandle, std::span<const Archetype* const> archetypes) {
			world.invalidate_conflicting_sorted_queries(skipHandle, archetypes);
		}

		//! Checks whether \a entity satisfies \a term using normal semantic matching.
		//! \param world World to query.
		//! \param entity Entity to test.
		//! \param term Term to match.
		//! \return True if \a entity satisfies \a term.
		inline bool world_has_entity_term(const World& world, Entity entity, Entity term) {
			if (term.pair() && term.id() == Is.id() && !is_wildcard(term.gen())) {
				const auto target = world.get(term.gen());
				return world.valid(target) && world.is(entity, target);
			}

			return world.has(entity, term);
		}

		//! Checks whether \a entity satisfies an inherited `in(...)` semantic term.
		//! \param world World to query.
		//! \param entity Entity to test.
		//! \param term Term to match.
		//! \return True if \a entity matches \a term through inherited Is traversal.
		inline bool world_has_entity_term_in(const World& world, Entity entity, Entity term) {
			if (term.pair() && term.id() == Is.id() && !is_wildcard(term.gen())) {
				const auto target = world.get(term.gen());
				return world.valid(target) && world.in(entity, target);
			}

			return false;
		}

		//! Returns whether \a term can be inherited through Is sources by the OnInstantiate(Inherit) policy.
		//! An inheritable base also qualifies when a derived component supplying it uses the policy.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \return True if \a term may be inherited.
		inline bool world_term_uses_inherit_policy(const World& world, Entity term) {
			if (is_wildcard(term))
				return world.term_wildcard_may_inherit(term);
			return world.id_may_inherit(term);
		}

		inline bool query_term_uses_inherited_id_matching(const World& world, const QueryTerm& term) {
			const auto id = term.id;
			return term.matchKind == QueryMatchKind::Semantic && term.src == EntityBad && term.entTrav == EntityBad &&
						 !term_has_variables(term) && !is_variable((EntityId)id.id()) &&
						 (!id.pair() || !is_variable((EntityId)id.gen())) && world_term_uses_inherit_policy(world, id);
		}

		inline bool query_term_uses_entity_filter(const World& world, const QueryTerm& term) {
			if (term.src != EntityBad || term.entTrav != EntityBad || term_has_variables(term))
				return false;

			const auto id = term.id;
			const bool isDirectIsTerm = term.matchKind != QueryMatchKind::Direct && id.pair() && id.id() == Is.id() &&
																	!is_wildcard(id.gen()) && !is_variable((EntityId)id.gen());
			const bool isInheritedTerm = query_term_uses_inherited_id_matching(world, term);
			const bool isNonFragmentingTerm =
					(id.pair() &&
					 (world_relation_uses_non_fragmenting_storage(world, pair_rel(world, id)) ||
						(id.id() == All.id() &&
						 (is_wildcard(id.gen()) ? world.has_any_nonfragmenting_relation()
																		: world.has_nonfragmenting_relation_target(world.try_get(id.gen())))))) ||
					(!id.pair() && world_component_is_non_fragmenting(world, id));
			return isNonFragmentingTerm || isDirectIsTerm || isInheritedTerm;
		}

		//! Checks whether \a entity directly owns \a term without inheritance.
		//! \param world World to query.
		//! \param entity Entity to test.
		//! \param term Term to match.
		//! \return True if \a entity directly owns \a term.
		inline bool world_has_entity_term_direct(const World& world, Entity entity, Entity term) {
			return world.has_direct(entity, term);
		}

		//! Returns whether \a relation uses the dedicated non-fragmenting relation store.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if \a relation is exclusive, non-fragmenting, and uses relation storage.
		inline bool world_relation_uses_non_fragmenting_storage(const World& world, Entity relation) {
			return world.relation_uses_non_fragmenting_storage(relation);
		}

		//! Returns whether \a relation is non-fragmenting.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if \a relation is non-fragmenting.
		inline bool world_relation_is_non_fragmenting(const World& world, Entity relation) {
			return world.relation_is_non_fragmenting(relation);
		}

		//! Returns whether \a component uses sparse instance storage.
		//! \param world World to query.
		//! \param component Component entity to inspect.
		//! \return True if \a component stores payload in sparse storage.
		inline bool world_component_uses_sparse_storage(const World& world, Entity component) {
			return world.component_uses_sparse_storage(component);
		}

		//! Returns whether \a component is non-fragmenting.
		//! \param world World to query.
		//! \param component Component entity to inspect.
		//! \return True if \a component is non-fragmenting.
		inline bool world_component_is_non_fragmenting(const World& world, Entity component) {
			return world.component_is_non_fragmenting(component);
		}

		//! Counts direct entities addressable by \a term.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \return Number of direct entities.
		inline uint32_t world_count_direct_term_entities(const World& world, Entity term) {
			return world.count_direct_term_entities(term);
		}

		//! Counts direct relations reachable by an inherited `in(...)` term.
		//! \param world World to query.
		//! \param term Inherited semantic term.
		//! \return Number of matching direct relations.
		inline uint32_t world_count_in_term_entities(const World& world, Entity term) {
			if (!term.pair() || term.id() != Is.id() || is_wildcard(term.gen()))
				return 0;

			const auto target = world.get(term.gen());
			return world.valid(target) ? (uint32_t)world.as_relations_trav_cache(target).size() : 0U;
		}

		//! Counts direct entities addressable by \a term without semantic expansion.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \return Number of direct entities.
		inline uint32_t world_count_direct_term_entities_direct(const World& world, Entity term) {
			return world.count_direct_term_entities_direct(term);
		}

		//! Collects direct entities addressable by \a term.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \param out Output array.
		inline void world_collect_direct_term_entities(const World& world, Entity term, cnt::darray<Entity>& out) {
			world.collect_direct_term_entities(term, out);
		}

		//! Collects relations reachable by an inherited `in(...)` term.
		//! \param world World to query.
		//! \param term Inherited semantic term.
		//! \param out Output array.
		inline void world_collect_in_term_entities(const World& world, Entity term, cnt::darray<Entity>& out) {
			if (!term.pair() || term.id() != Is.id() || is_wildcard(term.gen()))
				return;

			const auto target = world.get(term.gen());
			if (!world.valid(target))
				return;

			const auto& relations = world.as_relations_trav_cache(target);
			out.reserve(out.size() + (uint32_t)relations.size());
			for (auto relation: relations)
				out.push_back(relation);
		}

		//! Collects direct entities addressable by \a term without semantic expansion.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \param out Output array.
		inline void world_collect_direct_term_entities_direct(const World& world, Entity term, cnt::darray<Entity>& out) {
			world.collect_direct_term_entities_direct(term, out);
		}

		//! Iterates direct entities addressable by \a term.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \param ctx Opaque callback context.
		//! \param func Callback invoked for each entity.
		//! \return False if iteration was stopped by \a func.
		inline bool world_each_direct_term_entity(const World& world, Entity term, void* ctx, bool (*func)(void*, Entity)) {
			return world.each_direct_term_entity(term, ctx, func);
		}

		//! Iterates relations reachable by an inherited `in(...)` term.
		//! \param world World to query.
		//! \param term Inherited semantic term.
		//! \param ctx Opaque callback context.
		//! \param func Callback invoked for each entity.
		//! \return False if iteration was stopped by \a func.
		inline bool world_each_in_term_entity(const World& world, Entity term, void* ctx, bool (*func)(void*, Entity)) {
			if (!term.pair() || term.id() != Is.id() || is_wildcard(term.gen()))
				return true;

			const auto target = world.get(term.gen());
			if (!world.valid(target))
				return true;

			const auto& cachedRelations = world.as_relations_trav_cache(target);
			if (cachedRelations.empty())
				return true;
			cnt::darray_ext<Entity, 16> relations(cachedRelations.begin(), cachedRelations.end());
			for (auto relation: relations) {
				if (!func(ctx, relation))
					return false;
			}

			return true;
		}

		//! Iterates direct entities addressable by \a term without semantic expansion.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \param ctx Opaque callback context.
		//! \param func Callback invoked for each entity.
		//! \return False if iteration was stopped by \a func.
		inline bool
		world_each_direct_term_entity_direct(const World& world, Entity term, void* ctx, bool (*func)(void*, Entity)) {
			return world.each_direct_term_entity_direct(term, ctx, func);
		}

		//! Returns whether \a entity is enabled.
		//! \param world World to query.
		//! \param entity Entity to inspect.
		//! \return True if \a entity is enabled.
		inline bool world_entity_enabled(const World& world, Entity entity) {
			return world.enabled(entity);
		}

		//! Returns the live target of \a pair, or EntityBad if unavailable.
		//! \param world World to query.
		//! \param pair Pair entity.
		//! \return Live pair target or EntityBad.
		inline Entity world_pair_target_if_alive(const World& world, Entity pair) {
			return world.pair_target_if_alive(pair);
		}

		//! Returns whether \a entity is enabled through the given hierarchy relation.
		//! \param world World to query.
		//! \param entity Entity to inspect.
		//! \param relation Hierarchy relation.
		//! \return True if \a entity is enabled in the hierarchy.
		inline bool world_entity_enabled_hierarchy(const World& world, Entity entity, Entity relation) {
			return world.enabled_hierarchy(entity, relation);
		}

		//! Returns the version counter for hierarchy-enabled state.
		//! \param world World to query.
		//! \return Hierarchy-enabled version.
		inline uint32_t world_enabled_hierarchy_version(const World& world) {
			return world.enabled_hierarchy_version();
		}

		//! Returns whether \a relation is treated as a hierarchy relation.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if \a relation is a hierarchy relation.
		inline bool world_relation_is_hierarchy(const World& world, Entity relation) {
			return world.relation_is_hierarchy(relation);
		}

		//! Returns whether \a relation fragments archetypes.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if \a relation is fragmenting.
		inline bool world_relation_is_fragmenting(const World& world, Entity relation) {
			return world.relation_is_fragmenting(relation);
		}

		//! Returns whether \a relation is both hierarchy-forming and fragmenting.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if \a relation is a fragmenting hierarchy relation.
		inline bool world_relation_is_fragmenting_hierarchy(const World& world, Entity relation) {
			return world.relation_is_fragmenting_hierarchy(relation);
		}

		//! Returns whether \a relation supports cached depth-ordered iteration.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if \a relation supports depth ordering.
		inline bool world_relation_supports_depth_order(const World& world, Entity relation) {
			return world.relation_supports_depth_order(relation);
		}

		//! Returns whether disabled subtrees may be pruned for depth-ordered iteration.
		//! \param world World to query.
		//! \param relation Relation to inspect.
		//! \return True if disabled subtree pruning is valid.
		inline bool world_relation_depth_order_prunes_disabled_subtrees(const World& world, Entity relation) {
			return world.relation_depth_order_prunes_disabled_subtrees(relation);
		}

		//! Returns whether \a entity currently belongs to a prefab archetype.
		//! \param world World to query.
		//! \param entity Entity to inspect.
		//! \return True if \a entity is stored in a prefab archetype.
		inline bool world_entity_prefab(const World& world, Entity entity) {
			const auto& ec = world.fetch(entity);
			return ec.pArchetype != nullptr && ec.pArchetype->has(Prefab);
		}

		//! Finds the first inherited owner providing \a term for \a archetype.
		//! \param world World to query.
		//! \param archetype Archetype to inspect.
		//! \param term Term to resolve.
		//! \return First inherited owner providing \a term, or EntityBad.
		namespace detail {
			//! Returns the inherited owner of \a id for \a entity using World's full inheritance rules.
			inline Entity world_inherited_id_owner(const World& world, Entity entity, Entity id) {
				return world.inherited_id_owner(entity, id);
			}

			//! Returns whether \a world has any component-inheritance base mappings.
			inline bool world_has_component_bases(const World& world) {
				return !world.m_componentBases.empty();
			}

			//! Returns the monotonic version of component-inheritance base mappings in \a world.
			inline uint32_t world_component_base_version(const World& world) {
				return world.m_componentBaseVersion;
			}

			//! Returns whether two non-pair component ids alias through component inheritance in \a world.
			inline bool world_component_ids_alias(const World& world, ComponentIdPair ids) {
				const auto left = ids.first;
				const auto right = ids.second;
				if (left == right)
					return true;
				if (left == EntityBad || right == EntityBad || left.pair() || right.pair())
					return false;
				if (world.m_componentBases.empty())
					return false;

				const auto itL = world.m_componentBases.find(EntityLookupKey(left));
				if (itL != world.m_componentBases.end() && core::has(itL->second, right))
					return true;
				const auto itR = world.m_componentBases.find(EntityLookupKey(right));
				if (itR != world.m_componentBases.end() && core::has(itR->second, left))
					return true;
				return false;
			}
		} // namespace detail

		//! Returns whether an inherited component \a term changed on the ancestor supplying it to \a chunk.
		//! \param world World owning the chunk and ancestor entities.
		//! \param chunk Chunk whose entities inherit \a term.
		//! \param term Component or pair id tracked by a changed filter.
		//! \param queryVersion World version captured by the previous query pass.
		//! \return True when the inherited owner's stored version is newer than \a queryVersion.
		inline bool
		world_chunk_inherited_term_changed(const World& world, const Chunk& chunk, Entity term, uint32_t queryVersion) {
			if (chunk.empty() || world.m_entityToAsTargets.empty())
				return false;

			const auto firstEntity = chunk.entity_view()[0];
			if (world.m_entityToAsTargets.find(EntityLookupKey(firstEntity)) == world.m_entityToAsTargets.end())
				return false;

			const auto owner = world.inherited_id_owner(firstEntity, term);
			if (owner == EntityBad)
				return false;

			const auto& ownerEc = world.fetch(owner);
			if (ownerEc.pChunk == nullptr)
				return false;

			const auto ownerCompIdx = ownerEc.pChunk->find_comp_idx(term);
			if (ownerCompIdx != BadIndex)
				return ownerEc.pChunk->changed(queryVersion, ownerCompIdx);

			return ownerEc.pChunk->entity_order_changed(queryVersion);
		}

		//! Resolves the concrete owning entity for a traversed or variable source query term.
		//! \param world World owning entities and relation edges.
		//! \param data Compiled query metadata describing terms and source bindings.
		//! \param key Matched self entity and queried term id.
		//! \return Resolved source entity owning \a key.termId, or EntityBad when absent.
		inline Entity world_resolve_dynamic_term_src(
				const World& world, const QueryCtx::Data& data, const DynamicSrcResolveKey& key) {
			const QueryTerm* pSrcTerm = nullptr;
			for (const auto& term: data.terms_view()) {
				if (term.op == QueryOpKind::Not || term.id != key.termId)
					continue;
				if (term.src == EntityBad)
					return key.entity;
				if (pSrcTerm == nullptr)
					pSrcTerm = &term;
			}
			if (pSrcTerm == nullptr)
				return EntityBad;

			const auto resolve_from_root = [&](Entity root) -> Entity {
				if (root == EntityBad || !world.valid(root))
					return EntityBad;
				if (pSrcTerm->entTrav == EntityBad)
					return world.has_inter(root, key.termId, true) ? root : EntityBad;

				if (query_trav_has(pSrcTerm->travKind, QueryTravKind::Self) && world.has_inter(root, key.termId, true))
					return root;

				const uint8_t maxDepth = pSrcTerm->travDepth == QueryInput::TravDepthUnlimited ? MAX_TRAV_DEPTH : pSrcTerm->travDepth;
				const auto walk_dir = [&](bool walkUp) -> Entity {
					cnt::darray_ext<Entity, 16> frontier;
					cnt::darray_ext<Entity, 16> nextFrontier;
					cnt::darray_ext<Entity, 32> visited;
					frontier.push_back(root);
					visited.push_back(root);

					for (uint8_t depth = 0; depth < maxDepth && !frontier.empty(); ++depth) {
						nextFrontier.clear();
						for (const auto curr: frontier) {
							auto visit_neighbor = [&](Entity neighbor) {
								if (neighbor == EntityBad || !world.valid(neighbor) || core::has(visited, neighbor))
									return;
								visited.push_back(neighbor);
								nextFrontier.push_back(neighbor);
							};
							if (walkUp)
								world.targets(curr, pSrcTerm->entTrav, visit_neighbor);
							else
								world.sources(pSrcTerm->entTrav, curr, visit_neighbor);
						}

						for (const auto cand: nextFrontier) {
							if (world.has_inter(cand, key.termId, true))
								return cand;
						}

						frontier.clear();
						for (const auto cand: nextFrontier)
							frontier.push_back(cand);
					}
					return EntityBad;
				};

				if (query_trav_has(pSrcTerm->travKind, QueryTravKind::Up)) {
					if (const auto found = walk_dir(true); found != EntityBad)
						return found;
				}
				if (query_trav_has(pSrcTerm->travKind, QueryTravKind::Down)) {
					if (const auto found = walk_dir(false); found != EntityBad)
						return found;
				}
				return EntityBad;
			};

			if (!is_variable(pSrcTerm->src))
				return resolve_from_root(pSrcTerm->src);

			Entity resolved = EntityBad;
			for (const auto& bindTerm: data.terms_view()) {
				if (bindTerm.op == QueryOpKind::Not || bindTerm.src != EntityBad || !bindTerm.id.pair())
					continue;
				if (is_wildcard(bindTerm.id.id()) || is_variable((EntityId)bindTerm.id.id()))
					continue;
				if (bindTerm.id.gen() != pSrcTerm->src.id())
					continue;

				const auto bindRel = world.try_get(bindTerm.id.id());
				if (bindRel == EntityBad)
					continue;

				world.targets(key.entity, bindRel, [&](Entity boundTarget) {
					if (resolved != EntityBad)
						return;
					resolved = resolve_from_root(boundTarget);
				});
				if (resolved != EntityBad)
					return resolved;
			}

			return EntityBad;
		}

		inline Entity world_query_first_inherited_owner(const World& world, const Archetype& archetype, Entity term) {
			const auto& chunks = archetype.chunks();
			const Chunk* pFirstChunk = nullptr;
			for (const auto* pChunk: chunks) {
				if (pChunk == nullptr || pChunk->size() == 0)
					continue;
				pFirstChunk = pChunk;
				break;
			}

			if (pFirstChunk == nullptr)
				return EntityBad;

			const auto firstEntity = pFirstChunk->entity_view()[0];
			return world.inherited_id_owner(firstEntity, term);
		}

		//! Returns the current archetype of \a entity.
		//! \param world World to query.
		//! \param entity Entity to inspect.
		//! \return Archetype pointer, or nullptr when absent.
		inline const Archetype* world_entity_archetype(const World& world, Entity entity) {
			return world.fetch(entity).pArchetype;
		}

		//! Returns the size of the component-to-archetype bucket for \a term.
		//! \param world World to query.
		//! \param term Term to inspect.
		//! \return Number of indexed archetype entries.
		inline uint32_t world_component_index_bucket_size(const World& world, Entity term) {
			const auto it = world.m_entityToArchetypeMap.find(EntityLookupKey(term));
			if (it == world.m_entityToArchetypeMap.end())
				return 0;

			return (uint32_t)it->second.size();
		}

		//! Returns the cached component index of \a term inside \a archetype.
		//! \param world World to query.
		//! \param archetype Archetype to inspect.
		//! \param term Term to inspect.
		//! \return Component index, or BadIndex if unavailable.
		inline uint32_t world_component_index_comp_idx([[maybe_unused]] const World& world, const Archetype& archetype, Entity term) {
			if (is_wildcard(term))
				return BadIndex;

			const auto ids = archetype.ids_view();
			const auto idx = core::get_index(ids, term);
			if (idx != BadIndex)
				return idx;

			if (const auto* pBases = archetype.base_index(); pBases != nullptr) {
				const auto baseIdx = pBases->find(term);
				if (baseIdx != BadIndex)
					return baseIdx;
			}

			return BadIndex;
		}

		//! Returns the cached match count of \a term inside \a archetype.
		//! \param world World to query.
		//! \param archetype Archetype to inspect.
		//! \param term Term to inspect.
		//! \return Match count, or 0 if unavailable.
		inline uint32_t world_component_index_match_count(
				[[maybe_unused]] const World& world, const Archetype& archetype, Entity term) {
			if (term.pair())
				return archetype.pair_matches(term);
			if (term == All)
				return 0;

			if (core::has(archetype.ids_view(), term))
				return 1;

			if (const auto* pBases = archetype.base_index(); pBases != nullptr && pBases->find(term) != BadIndex)
				return 1;

			return 0;
		}

		//! Reconstructs the typed pair wrapper for an exact pair entity.
		//! \param world World containing the pair endpoints.
		//! \param entity Exact pair entity.
		//! \return Pair wrapper containing the current endpoint handles.
		inline Pair world_pair_record(const World& world, Entity entity) {
			GAIA_ASSERT(entity.pair());
			return Pair(world.get(entity.id()), world.get(entity.gen()));
		}

		//! Returns a typed query argument from the cold exact-pair record path.
		//! \tparam T Component type represented by \a term.
		//! \param world World containing the pair record.
		//! \param entity Exact pair entity.
		//! \param term Component or relationship id selecting the payload.
		//! \return Read-only component value or proxy.
		template <typename T>
		GAIA_NOINLINE decltype(auto) world_query_pair_record_arg_by_id_const(World& world, Entity entity, Entity term) {
			return world.template get<T>(world_pair_record(world, entity), term);
		}

		//! Returns typed inherited component data for a resolved owner entity.
		//! \tparam T Component type.
		//! \param world World to query.
		//! \param owner Entity providing the inherited value.
		//! \param id Component or pair id to fetch.
		//! \return Pointer to inherited component data.
		template <typename T>
		inline const core::rem_cvref_t<T>*
		world_query_inherited_arg_data_const(World& world, Entity owner, Entity id) {
			using Arg = core::rem_cvref_t<T>;
			return &world.template get<Arg>(owner, id);
		}

		//! Returns raw inherited component data for a resolved owner entity.
		//! \param world World to query.
		//! \param owner Entity providing the inherited value.
		//! \param id Component or pair id to fetch.
		//! \return Pointer to inherited component data.
		inline const void* world_query_inherited_arg_data_const_ptr(const World& world, Entity owner, Entity id) {
			if (owner == EntityBad || !world.valid(owner))
				return nullptr;

			const auto& ec = world.fetch(owner);
			if (ec.pChunk == nullptr)
				return nullptr;

			const auto compIdx = ec.pChunk->find_comp_idx(id);
			if (compIdx == BadIndex)
				return nullptr;

			if (ec.pChunk->comp_ptr(compIdx) == nullptr)
				return nullptr;

			return ec.pChunk->comp_ptr(compIdx, ec.row);
		}

		//! Returns a direct query argument for \a entity using immediate-write access for mutable references.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param entity Entity or exact pair record to read or mutate.
		//! \return Query argument bound to \a entity.
		template <typename T>
		inline decltype(auto) world_direct_entity_arg(World& world, Entity entity) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>)
				return entity;
			else if constexpr (std::is_lvalue_reference_v<T> && !std::is_const_v<std::remove_reference_t<T>>) {
				if GAIA_UNLIKELY (entity.pair())
					return world.template mut<Arg>(world_pair_record(world, entity));
				return world.template mut_im<Arg>(entity);
			} else {
				if GAIA_UNLIKELY (entity.pair())
					return world.template get<Arg>(world_pair_record(world, entity));
				return world.template get<Arg>(entity);
			}
		}

		//! Returns a direct query argument for \a entity using raw mutable access.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param entity Entity or exact pair record to read or mutate.
		//! \return Query argument bound to \a entity.
		template <typename T>
		inline decltype(auto) world_direct_entity_arg_raw(World& world, Entity entity) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>)
				return entity;
			else if constexpr (std::is_lvalue_reference_v<T> && !std::is_const_v<std::remove_reference_t<T>>) {
				if GAIA_UNLIKELY (entity.pair())
					return world.template mut<Arg>(world_pair_record(world, entity));
				return world.template mut<Arg>(entity);
			} else {
				if GAIA_UNLIKELY (entity.pair())
					return world.template get<Arg>(world_pair_record(world, entity));
				return world.template get<Arg>(entity);
			}
		}

		//! Returns a prebound typed sparse store for prepared query execution.
		//! \tparam T Sparse component type.
		//! \param world World owning the sparse store.
		//! \param component Sparse component entity.
		//! \return Mutable type-erased sparse-store pointer.
		template <typename T>
		inline void* world_typed_sparse_store_ptr(World& world, Entity component) {
			return &world.template sparse_component_store_mut<T>(component);
		}

		//! Reads a typed sparse value from a prebound store.
		//! \tparam T Sparse component type.
		//! \param pStore Prebound sparse store.
		//! \param entity Entity whose value is read.
		//! \return Immutable sparse component value.
		template <typename T>
		inline const T& world_typed_sparse_store_get(const void* pStore, Entity entity) {
			return static_cast<const detail::SparseComponentStore<T>*>(pStore)->get(entity);
		}

		//! Mutates a typed sparse value in a prebound store.
		//! \tparam T Sparse component type.
		//! \param pStore Prebound sparse store.
		//! \param entity Entity whose value is mutated.
		//! \return Mutable sparse component value.
		template <typename T>
		inline T& world_typed_sparse_store_mut(void* pStore, Entity entity) {
			return static_cast<detail::SparseComponentStore<T>*>(pStore)->mut(entity);
		}

		//! Returns whether a prebound typed sparse store contains an entity.
		//! \tparam T Sparse component type.
		//! \param pStore Prebound sparse store.
		//! \param entity Entity to find.
		//! \return True when the store contains \a entity.
		template <typename T>
		inline bool world_typed_sparse_store_has(const void* pStore, Entity entity) {
			return static_cast<const detail::SparseComponentStore<T>*>(pStore)->has(entity);
		}

		//! Finds a mutable typed sparse value with a single identity dispatch and lookup.
		//! \tparam T Sparse component type.
		//! \param pStore Prebound sparse store.
		//! \param entity Entity whose value is requested.
		//! \return Payload pointer, or nullptr when absent.
		template <typename T>
		inline T* world_typed_sparse_store_try_mut(void* pStore, Entity entity) {
			return static_cast<detail::SparseComponentStore<T>*>(pStore)->try_mut(entity);
		}

		//! Finds a read-only typed sparse value with a single identity dispatch and lookup.
		//! \tparam T Sparse component type.
		//! \param pStore Prebound sparse store.
		//! \param entity Entity whose value is requested.
		//! \return Payload pointer, or nullptr when absent.
		template <typename T>
		inline const T* world_typed_sparse_store_try_get(const void* pStore, Entity entity) {
			return static_cast<const detail::SparseComponentStore<T>*>(pStore)->try_get(entity);
		}

		//! Returns the component or pair id represented by query argument type \a T.
		//! \tparam T Query argument type.
		//! \param world World providing component metadata.
		//! \return Component or pair entity id.
		template <typename T>
		inline Entity world_query_arg_id(World& world) {
			using Arg = core::rem_cvref_t<T>;
			using FT = typename component_type_t<Arg>::TypeFull;
			if constexpr (is_pair<FT>::value) {
				const auto rel = comp_cache(world).template get<typename FT::rel>().entity;
				const auto tgt = comp_cache(world).template get<typename FT::tgt>().entity;
				return (Entity)Pair(rel, tgt);
			} else
				return comp_cache(world).template get<FT>().entity;
		}

		//! Returns the query argument for \a entity using the id implied by \a T.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param entity Entity to read or mutate.
		//! \return Query argument bound to \a entity.
		template <typename T>
		inline decltype(auto) world_query_entity_arg(World& world, Entity entity) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>)
				return entity;
			else {
				const auto id = world_query_arg_id<Arg>(world);
				return world_query_entity_arg_by_id<T>(world, entity, id);
			}
		}

		//! Returns the query argument for \a entity using explicit term id \a id.
		//! Mutable references materialize an override when inherited data must become direct.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param entity Entity to read or mutate.
		//! \param id Explicit component or pair id, or EntityBad to derive it from \a T.
		//! \return Query argument bound to \a entity.
		template <typename T>
		inline decltype(auto) world_query_entity_arg_by_id(World& world, Entity entity, Entity id) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>)
				return entity;
			else {
				const auto termId = id != EntityBad ? id : world_query_arg_id<Arg>(world);
				if constexpr (std::is_lvalue_reference_v<T> && !std::is_const_v<std::remove_reference_t<T>>) {
					if (!world.has_direct(entity, termId)) {
						if constexpr (is_pair<Arg>::value)
							(void)world.override(entity, termId);
						else
							(void)world.template override<Arg>(entity, termId);
					}

					return world.template mut_im<Arg>(entity, termId);
				} else {
					if GAIA_UNLIKELY (entity.pair())
						return world_query_pair_record_arg_by_id_const<Arg>(world, entity, termId);
					return world.template get<Arg>(entity, termId);
				}
			}
		}

		//! Returns the query argument for \a entity using explicit term id \a id and raw mutable access.
		//! Mutable references materialize an override when inherited data must become direct.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param entity Entity to read or mutate.
		//! \param id Explicit component or pair id, or EntityBad to derive it from \a T.
		//! \return Query argument bound to \a entity.
		template <typename T>
		inline decltype(auto) world_query_entity_arg_by_id_raw(World& world, Entity entity, Entity id) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>)
				return entity;
			else {
				const auto termId = id != EntityBad ? id : world_query_arg_id<Arg>(world);
				if constexpr (std::is_lvalue_reference_v<T> && !std::is_const_v<std::remove_reference_t<T>>) {
					if (!world.has_direct(entity, termId)) {
						if constexpr (is_pair<Arg>::value)
							(void)world.override(entity, termId);
						else
							(void)world.template override<Arg>(entity, termId);
					}

					return world.template mut<Arg>(entity, termId);
				} else {
					return world.template get<Arg>(entity, termId);
				}
			}
		}

		//! Initializes chunk-stable cached lookup state for inherited const query arguments.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param chunk Chunk currently being iterated.
		//! \param pEntities Entities belonging to \a chunk.
		//! \param id Explicit component or pair id, or EntityBad to derive it from \a T.
		//! \param[out] direct True when the argument is stored directly on the chunk archetype.
		//! \param[out] compIdx Component index inside \a chunk when \a direct is true.
		//! \param[out] pDataInherited Pointer to inherited data when \a direct is false.
		template <typename T>
		inline void world_init_query_entity_arg_by_id_chunk_stable_const(
				World& world, const Chunk& chunk, const Entity* pEntities, Entity id, bool& direct, uint32_t& compIdx,
				const core::rem_cvref_t<T>*& pDataInherited) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>) {
				direct = false;
				compIdx = BadIndex;
				pDataInherited = nullptr;
				return;
			}

			const auto termId = id != EntityBad ? id : world_query_arg_id<Arg>(world);
			compIdx = BadIndex;
			pDataInherited = nullptr;
			if (world_component_uses_sparse_storage(world, termId) || world_component_is_non_fragmenting(world, termId)) {
				direct = false;
				return;
			}

			compIdx = chunk.find_comp_idx(termId);
			direct = compIdx != BadIndex;
			if (direct)
				return;

			const auto owner = world.inherited_id_owner(pEntities[0], termId);
			GAIA_ASSERT(owner != EntityBad);
			if (owner != EntityBad)
				pDataInherited = &world.template get<Arg>(owner, termId);
		}

		//! Returns a cached const query argument while reusing per-archetype direct/inherited state.
		//! \tparam T Query argument type.
		//! \param world World to query.
		//! \param entity Entity to read.
		//! \param id Explicit component or pair id, or EntityBad to derive it from \a T.
		//! \param[in,out] pLastArchetype Last archetype used by the caller cache.
		//! \param[in,out] cachedOwner Cached inherited owner entity.
		//! \param[in,out] cachedDirect Cached flag telling whether the value is direct.
		//! \return Query argument bound to \a entity.
		template <typename T>
		inline decltype(auto) world_query_entity_arg_by_id_cached_const(
				World& world, Entity entity, Entity id, const Archetype*& pLastArchetype, Entity& cachedOwner,
				bool& cachedDirect) {
			using Arg = core::rem_cvref_t<T>;
			if constexpr (std::is_same_v<Arg, Entity>)
				return entity;

			const auto termId = id != EntityBad ? id : world_query_arg_id<Arg>(world);
			const auto& ec = world.fetch(entity);
			if (ec.pArchetype != pLastArchetype) {
				if (world_component_uses_sparse_storage(world, termId) || world_component_is_non_fragmenting(world, termId))
					return world.template get<Arg>(entity, termId);

				pLastArchetype = ec.pArchetype;
				cachedDirect = ec.pArchetype->has(termId);
				cachedOwner = EntityBad;

				if (!cachedDirect) {
					cachedOwner = world.inherited_id_owner(entity, termId);
					GAIA_ASSERT(cachedOwner != EntityBad);
				}
			}

			if (cachedDirect)
				return ComponentGetter{world, ec.pChunk, entity, ec.row}.template get<Arg>(termId);

			return world.template get<Arg>(cachedOwner, termId);
		}

		//! Dispatches OnSet observers for a contiguous row range in \a chunk.
		//! \param world World owning the chunk.
		//! \param term Component or pair id that was written.
		//! \param chunk Chunk containing the written rows.
		//! \param from First row index, inclusive.
		//! \param to Last row index, exclusive.
		inline void world_notify_on_set(World& world, Entity term, Chunk& chunk, uint16_t from, uint16_t to) {
#if GAIA_OBSERVERS_ENABLED
			if (world.tearing_down())
				return;
			// has_on_set_observers(term) implies has_on_set_observers(), so worlds without OnSet observers pay one check
			const auto& observers = world.observers();
			if (!observers.has_on_set_observers())
				return;
			if (!observers.has_on_set_observers(term) && !world.on_set_reaches_related(term))
				return;

			auto entities = chunk.entity_view();
			if (from >= entities.size())
				return;
			if (to > entities.size())
				to = (uint16_t)entities.size();
			if (from >= to)
				return;

			// Observer dispatch mutates world-owned state and runs user code. Neither is safe from a
			// worker thread, so inside a deferring region the notification is only recorded here and
			// the coordinator dispatches it after the region joins.
			if (world.deferred_exec_active() &&
					detail::worker_exec_try_record_on_set_range(world, term, EntitySpan{entities.data() + from, uint32_t(to - from)}))
				return;

			world.observers().on_set(world, term, EntitySpan{entities.data() + from, uint32_t(to - from)});
#else
			(void)world;
			(void)term;
			(void)chunk;
			(void)from;
			(void)to;
#endif
		}

		//----------------------------------------------------------------------

		inline ComponentRawView ComponentGetter::get_raw(Entity component) const {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			return m_pWorld->get_raw(m_entity, component);
		}

		inline ComponentRawView ComponentGetter::get_raw_field(Entity component, uint32_t fieldIdx) const {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			return m_pWorld->get_raw_field(m_entity, component, fieldIdx);
		}

		inline ComponentRawMutView ComponentSetter::mut_raw(Entity component) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			return const_cast<World*>(m_pWorld)->mut_raw(m_entity, component);
		}

		inline ComponentRawMutView ComponentSetter::mut_raw_field(Entity component, uint32_t fieldIdx) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			return const_cast<World*>(m_pWorld)->mut_raw_field(m_entity, component, fieldIdx);
		}

		inline ComponentSetter& ComponentSetter::set_raw(Entity component, const void* data, uint32_t size) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			const auto ok = const_cast<World*>(m_pWorld)->set_raw(m_entity, component, data, size);
			GAIA_ASSERT(ok);
			(void)ok;
			return *this;
		}

		inline ComponentSetter& ComponentSetter::modify_raw(Entity component) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			const_cast<World*>(m_pWorld)->modify_raw(m_entity, component);
			return *this;
		}

		template <typename T>
		decltype(auto) ComponentSetter::mut(Entity type) {
			return smut<T>(type);
		}

		template <typename T>
		decltype(auto) ComponentSetter::smut(Entity type) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);

			using FT = typename component_type_t<T>::TypeFull;
			if constexpr (World::template supports_sparse_component_storage<FT>()) {
				auto& world = *const_cast<World*>(m_pWorld);
				if (world.template can_use_sparse_component_storage<FT>(type))
					return world.template sparse_component_mut_value<FT>(type, m_entity);
			}

			const auto row = m_row;
			return const_cast<Chunk*>(m_pChunk)->template sset<T>(row, type);
		}

		template <typename T>
		ComponentSetter& ComponentSetter::sset(Entity type, T&& value) {
			smut<core::raw_t<T>>(type) = GAIA_FWD(value);
			return *this;
		}

		template <typename T, typename U>
		ComponentSetter& ComponentSetter::set(U&& value) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);
			GAIA_ASSERT(m_pChunk != nullptr);
			smut<T>() = GAIA_FWD(value);
			if constexpr (uses_ct_sparse_storage_v<T>) {
				auto& world = *const_cast<World*>(m_pWorld);
				world.finish_write(m_entity, m_pChunk->template comp_entity<T>());
			} else {
				auto& chunk = *const_cast<Chunk*>(m_pChunk);
				::gaia::ecs::update_version(chunk.world().world_version());
				chunk.template modify<T, true>();
				world_notify_on_set(chunk.world(), chunk.template comp_entity<T>(), chunk, m_row, (uint16_t)(m_row + 1));
			}
			return *this;
		}

		template <typename T>
		ComponentSetter& ComponentSetter::set(Entity type, T&& value) {
			GAIA_ASSERT(m_pWorld != nullptr);
			GAIA_ASSERT(m_entity != EntityBad);

			smut<core::raw_t<T>>(type) = GAIA_FWD(value);
			auto& world = *const_cast<World*>(m_pWorld);

			world.finish_write(m_entity, type);
			return *this;
		}

		//----------------------------------------------------------------------

		//! Dispatches OnSet observers for a single entity write.
		//! \param world World owning the entity.
		//! \param term Component or pair id that was written.
		//! \param entity Entity that was written.
		inline void world_notify_on_set_entity(World& world, Entity term, Entity entity) {
#if GAIA_OBSERVERS_ENABLED
			if (world.tearing_down())
				return;
			if (world.try_live_record(entity) == nullptr)
				return;
			// has_on_set_observers(term) implies has_on_set_observers(), so worlds without OnSet observers pay one check
			const auto& observers = world.observers();
			if (!observers.has_on_set_observers())
				return;
			if (!observers.has_on_set_observers(term) && !world.on_set_reaches_related(term))
				return;

			// See world_notify_on_set(): inside a deferring region the notification is recorded and
			// dispatched by the coordinator once the region joins.
			if (world.deferred_exec_active() && detail::worker_exec_try_record_on_set(world, term, entity))
				return;

			world.observers().on_set(world, term, EntitySpan{&entity, 1});
#else
			(void)world;
			(void)term;
			(void)entity;
#endif
		}

		//! Finalizes one cursor-backed component write.
		inline void world_finish_write(World& world, Entity term, Entity entity) {
			world.finish_write(entity, term);
		}

		//! Finalizes a single-entity write to a bound sparse component store.
		//! \param world World owning the entity.
		//! \param term Sparse component entity that was written.
		//! \param entity Entity whose sparse payload was written.
		inline void world_finish_sparse_write(World& world, Entity term, Entity entity) {
			if (world.tearing_down() || !world.valid(entity))
				return;

			if (!world.frozen())
				::gaia::ecs::update_version(world.m_worldVersion);
			world.mark_sparse_component_write(entity, term);
			world_notify_on_set_entity(world, term, entity);
		}

		//! Finalizes a chunk-range write to a bound sparse component store.
		//! Updates chunk change-filter state once per chunk and dispatches OnSet observers.
		//! \param world World owning the chunk.
		//! \param chunk Chunk containing the written entities.
		//! \param term Sparse component entity that was written.
		//! \param range Half-open row range `[from, to)` written in \a chunk.
		inline void world_finish_sparse_chunk_write(
				World& world, Chunk& chunk, Entity term, SparseChunkWriteRange range) {
			if (world.tearing_down() || range.from >= range.to)
				return;

			if (!world.frozen())
				::gaia::ecs::update_version(world.m_worldVersion);

			const auto compIdx = chunk.find_comp_idx(term);
			if (compIdx != BadIndex)
				chunk.update_world_version(compIdx);
			else
				chunk.update_entity_order_version();

			if GAIA_UNLIKELY (!world.m_srcEntityVersions.empty() && !world.frozen()) {
				const auto entities = chunk.entity_view();
				const auto endRow = core::get_min(range.to, (uint16_t)entities.size());
				const uint32_t rowCnt = endRow > range.from ? (uint32_t)(endRow - range.from) : 0U;
				if (world.m_srcEntityVersions.size() < rowCnt) {
					const auto in_written_range = [&](Entity candidate) {
						const auto* pEc = world.try_live_record(candidate);
						return pEc != nullptr && pEc->pChunk == &chunk && pEc->row >= range.from && pEc->row < endRow;
					};
					bool anyBumped = false;
					for (auto& [srcKey, version]: world.m_srcEntityVersions) {
						const auto srcEntity = srcKey.entity();
						bool hit = in_written_range(srcEntity);
						if (!hit && !world.m_entityToAsRelations.empty()) {
							for (const auto base: world.as_targets_trav_cache(srcEntity)) {
								if (in_written_range(base)) {
									hit = true;
									break;
								}
							}
						}
						if (hit) {
							::gaia::ecs::update_version(version);
							anyBumped = true;
						}
					}
					if (anyBumped)
						world.m_queryCache.mark_sync_dirty();
				} else {
					for (uint16_t row = range.from; row < endRow; ++row)
						world.bump_src_entity_versions_for_mutation(entities[row]);
				}
			}

			world_notify_on_set(world, term, chunk, range.from, range.to);
		}

	} // namespace ecs
} // namespace gaia

namespace gaia {
	namespace ecs {
		//! Returns the current traversal-metadata version for a relation.
		inline uint32_t world_rel_version(const World& world, Entity relation) {
			return world.rel_version(relation);
		}

		//! Returns the sparse archetype-membership version tracked for a source entity.
		//! Invalid source entities report version 0 so cached queries see deletions immediately.
		//! Valid entries are created on first use so non-source entities do not pay any extra storage.
		//! \param world World containing the sparse source-version state.
		//! \param entity Source entity whose archetype-membership version is requested.
		//! \return Tracked version, one for a newly tracked live entity, or zero for an invalid entity.
		inline uint32_t world_entity_archetype_version(const World& world, Entity entity) {
			if (world.try_live_record(entity) == nullptr)
				return 0;

			const auto key = EntityLookupKey(entity);
			auto it = world.m_srcEntityVersions.find(key);
			if (it != world.m_srcEntityVersions.end())
				return it->second;

			if (world.frozen())
				return 1;

			it = world.m_srcEntityVersions.try_emplace(key, 1).first;
			return it->second;
		}
	} // namespace ecs
} // namespace gaia

#if GAIA_OBSERVERS_ENABLED
namespace gaia {
	namespace ecs {
		inline ObserverBuilder World::observer() {
			// Create the observer
			auto e = add();
			EntityBuilder(*this, e) //
					.add<Observer_>();

			auto ss = acc_mut(e);
			auto& hdr = ss.smut<Observer_>();
			auto& obs = observers().data_add(e);
			{
				hdr.entity = e;
				obs.entity = e;
				obs.query = query();
			}
			return ObserverBuilder(*this, e);
		}
	} // namespace ecs
} // namespace gaia
#endif
