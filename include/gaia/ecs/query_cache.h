#pragma once
#include "gaia/config/config.h"

#include "gaia/core/algorithm.h"
#include "gaia/core/utility.h"

#include "gaia/cnt/darray.h"
#include "gaia/cnt/map.h"
#include "gaia/cnt/paged_storage.h"

#include "gaia/ecs/component.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/query_common.h"
#include "gaia/ecs/query_info.h"

//! \cond INTERNAL
namespace gaia {
	namespace cnt {
		template <>
		struct to_page_storage_id<ecs::QueryInfo> {
			//! Storage key used by paged storage for a QueryInfo record.
			//! \param item QueryInfo record.
			//! \return Storage page id of \a item.
			static page_storage_id get(const ecs::QueryInfo& item) noexcept {
				return item.idx;
			}
		};
	} // namespace cnt

	namespace ecs {
		class QueryLookupKey {
			QueryLookupHash m_hash;
			const QueryCtx* m_pCtx;

		public:
			static constexpr bool IsDirectHashKey = true;

			QueryLookupKey(): m_hash({0}), m_pCtx(nullptr) {}
			explicit QueryLookupKey(QueryLookupHash hash, const QueryCtx* pCtx): m_hash(hash), m_pCtx(pCtx) {}

			//! Returns the lookup hash of this key.
			//! \return Stored lookup hash.
			size_t hash() const {
				return (size_t)m_hash.hash;
			}

			bool operator==(const QueryLookupKey& other) const {
				// Hash doesn't match we don't have a match.
				// Hash collisions are expected to be very unlikely so optimize for this case.
				if GAIA_LIKELY (m_hash != other.m_hash)
					return false;

				if (m_pCtx == other.m_pCtx)
					return true;

				const auto lhsReal = m_pCtx->q.handle.id() != QueryIdBad;
				const auto rhsReal = other.m_pCtx->q.handle.id() != QueryIdBad;

				// Two persisted cached-query keys with different stable context pointers cannot represent
				// the same query.
				if (lhsReal && rhsReal)
					return false;

				// At least one side is a temporary lookup key. Fall back to structural comparison so cached
				// queries deduplicate correctly regardless of comparison direction.
				return QueryCtx::equals_no_handle_assumption(*m_pCtx, *other.m_pCtx);
			}
		};

		class QueryCache {
		public:
			//! Categories of changes that can invalidate cached query results.
			enum class ChangeKind : uint8_t {
				// Query membership may have changed due to structural world changes.
				Structural,
				// Only dynamic/source-driven results may have changed.
				DynamicResult,
				// Full query cache invalidation.
				All,
			};

		private:
			//! Registers \a info under \a handle with every reverse query index.
			//! \param handle Query handle.
			//! \param info QueryInfo record to register.
			//! \return Reference to \a info.
			QueryInfo& register_query_info(QueryHandle handle, QueryInfo& info) {
				// Add the entity->query pair
				add_entity_to_query_pairs(info.ctx().data.ids_view(), handle);
				add_rel_to_query_pairs(info.ctx(), handle);
				add_sort_to_query_pairs(info.ctx(), handle);
				add_sorted_query(info.ctx(), handle);
				add_create_to_query_pairs(info.ctx(), handle);
				m_syncDirty = true;

				return info;
			}

			//! Create-time query candidate together with the selector id that woke it.
			//! Direct structural registration can use that selector to skip one redundant term check.
			struct CreateQueryCandidate {
				QueryHandle handle;
				Entity matchedSelector = EntityBad;
			};

			//! Pair-selector categories used by create-time routing to skip wildcard buckets that
			//! no cached query currently depends on.
			enum class CreateSelectorKind : uint8_t {
				Other,
				ExactPair,
				RelWildcardPair,
				TgtWildcardPair,
				AnyPairWildcard,
				Count
			};

			//! Archetypes tracked for one cached query plus the cache revision they were synced at.
			struct TrackedArchetypes {
				cnt::set<const Archetype*> archetypes;
				uint32_t syncedRevision = 0;
			};

			//! Query cache
			cnt::map<QueryLookupKey, QueryInfo*> m_pCache;
			//! QueryInfo records are kept in paged storage so growth does not relocate live queries.
			cnt::paged_ilist<QueryInfo, QueryHandle> m_queryArr;
			//! Lifetime of the world's query state, independent of recycled slot generations.
			uint64_t m_epoch = 0;

			//! Entity -> query mapping
			cnt::map<EntityLookupKey, cnt::darray<QueryHandle>> m_entityToQuery;
			//! Relation entity -> queries with relation/traversal dependencies on it.
			cnt::map<EntityLookupKey, cnt::darray<QueryHandle>> m_relationToQuery;
			//! Sort key entity -> cached sorted queries that need their sorted slices refreshed after writes.
			cnt::map<EntityLookupKey, cnt::darray<QueryHandle>> m_sortEntityToQuery;
			//! Cached sorted queries that need their sorted slices refreshed after row-order changes.
			cnt::darray<QueryHandle> m_sortedQueries;
			//! Positive structural term -> cached queries that may match a newly created archetype containing that id.
			cnt::map<EntityLookupKey, cnt::darray<QueryHandle>> m_entityToCreateQuery;
			//! Archetype -> cached queries whose current result cache contains it
			cnt::map<ArchetypeIdLookupKey, cnt::darray<QueryHandle>> m_archetypeToQuery;
			//! Cached query -> tracked result archetypes currently registered in m_archetypeToQuery
			cnt::map<QueryHandleLookupKey, TrackedArchetypes> m_queryToArchetype;
			//! Scratch candidate list reused while routing a newly created archetype to cached queries.
			cnt::darray<CreateQueryCandidate> m_createQueryHandleScratch;
			//! Handle-id stamp table used to deduplicate create candidates in O(1) per hit.
			cnt::darray<uint32_t> m_createQueryHandleStampById;
			uint32_t m_createQueryHandleStamp = 1;
			//! Counts of cached create selectors by pair shape so archetype registration can skip miss-only buckets.
			uint32_t m_createQuerySelectorCnt[(size_t)CreateSelectorKind::Count] = {};
			//! True when any cached query may need matching, group, or reverse-index synchronization before freezing.
			bool m_syncDirty = false;

		public:
			QueryCache() {
				m_queryArr.reserve(256);
			}

			~QueryCache() = default;

			QueryCache(QueryCache&&) = delete;
			QueryCache(const QueryCache&) = delete;
			QueryCache& operator=(QueryCache&&) = delete;
			QueryCache& operator=(const QueryCache&) = delete;

			//! Returns whether \a handle refers to a live cached query.
			//! \param handle Query handle.
			//! \return True if \a handle is valid.
			GAIA_NODISCARD bool valid(QueryHandle handle) const {
				if (handle.id() == QueryIdBad)
					return false;

				if (!m_queryArr.has(handle.id()))
					return false;

				const auto& h = m_queryArr[handle.id()];
				return h.idx == handle.id() && h.gen == handle.gen();
			}

			//! Removes every cached query and clears all reverse indices.
			void clear() {
				++m_epoch;
				m_pCache.clear();
				m_queryArr.clear();
				m_entityToQuery.clear();
				m_relationToQuery.clear();
				m_sortEntityToQuery.clear();
				m_sortedQueries.clear();
				m_entityToCreateQuery.clear();
				m_archetypeToQuery.clear();
				m_queryToArchetype.clear();
				m_createQueryHandleScratch.clear();
				m_createQueryHandleStampById.clear();
				m_createQueryHandleStamp = 1;
				for (auto& cnt: m_createQuerySelectorCnt)
					cnt = 0;
				m_syncDirty = false;
			}

			//! Returns whether cached queries may require synchronization before freezing the world.
			//! \return True when any cached query or archetype state changed since the last sync_queries().
			GAIA_NODISCARD bool sync_dirty() const {
				return m_syncDirty;
			}

			//! Marks cached queries as needing synchronization before the next frozen execution.
			void mark_sync_dirty() {
				m_syncDirty = true;
			}

			//! Clears the pending synchronization flag after World::sync_queries() completes.
			void clear_sync_dirty() {
				m_syncDirty = false;
			}

			//! Returns the lifetime of the current query state.
			//! \return Epoch advanced whenever clear() invalidates all queries.
			GAIA_NODISCARD uint64_t epoch() const {
				return m_epoch;
			}

			//! Clears only the reverse indices that keep raw archetype pointers alive.
			//! Used during world shutdown before archetypes begin running chunk/component dtors.
			void clear_archetype_tracking() {
				m_archetypeToQuery.clear();
				m_queryToArchetype.clear();
				m_syncDirty = !m_queryArr.empty();
			}

			//! Returns a QueryInfo object associated with \a handle.
			//! \param handle Query handle
			//! \return Query info
			QueryInfo* try_get(QueryHandle handle) {
				if (!valid(handle))
					return nullptr;

				auto& info = m_queryArr[handle.id()];
				GAIA_ASSERT(info.idx == handle.id());
				GAIA_ASSERT(info.gen == handle.gen());
				return &info;
			}

			//! Returns a QueryInfo object associated with \a handle.
			//! \param handle Query handle
			//! \return Query info
			const QueryInfo* try_get(QueryHandle handle) const {
				if (!valid(handle))
					return nullptr;

				const auto& info = m_queryArr[handle.id()];
				GAIA_ASSERT(info.idx == handle.id());
				GAIA_ASSERT(info.gen == handle.gen());
				return &info;
			}

#if GAIA_ECS_TEST_HOOKS
			//! Verifies the bidirectional archetype reverse index used by cached queries.
			GAIA_NODISCARD bool verify_archetype_tracking() const {
				for (const auto& pair: m_queryToArchetype) {
					const auto handle = pair.first.handle();
					const auto* pInfo = try_get(handle);
					if (pInfo == nullptr || pInfo->refs() == 0)
						return false;

					const auto& tracked = pair.second.archetypes;
					for (const auto* pArchetype: tracked) {
						if (pArchetype == nullptr)
							return false;

						if (!archetype_span_contains(pInfo->cache_archetype_view(), pArchetype))
							return false;

						const auto archetypeKey = ArchetypeIdLookupKey(pArchetype->id(), pArchetype->id_hash());
						const auto reverseIt = m_archetypeToQuery.find(archetypeKey);
						if (reverseIt == m_archetypeToQuery.end() || !core::has(reverseIt->second, handle))
							return false;
					}
				}

				for (const auto& pair: m_archetypeToQuery) {
					const auto& handles = pair.second;
					for (uint32_t i = 0; i < handles.size(); ++i) {
						const auto handle = handles[i];
						const auto* pInfo = try_get(handle);
						if (pInfo == nullptr || pInfo->refs() == 0)
							return false;

						for (uint32_t j = i + 1; j < handles.size(); ++j) {
							if (handles[j] == handle)
								return false;
						}

						const auto trackedIt = m_queryToArchetype.find(QueryHandleLookupKey(handle));
						if (trackedIt == m_queryToArchetype.end())
							return false;

						if (!tracked_archetypes_contain(trackedIt->second.archetypes, pair.first))
							return false;
					}
				}

				return true;
			}

			//! Returns the live cached-query record count for tests.
			//! \return Number of live cached-query records.
			GAIA_NODISCARD uint32_t test_query_count() const {
				return (uint32_t)m_queryArr.item_count();
			}
#endif

			//! Returns a QueryInfo object associated with \a handle.
			//! \param handle Query handle
			//! \return Query info
			QueryInfo& get(QueryHandle handle) {
				GAIA_ASSERT(valid(handle));

				auto& info = m_queryArr[handle.id()];
				GAIA_ASSERT(info.idx == handle.id());
				GAIA_ASSERT(info.gen == handle.gen());
				return info;
			}

			//! Registers the provided query lookup context \a ctx. If it already exists it is returned.
			//! \param ctx Query context
			//! \param entityToArchetypeMap Map of all archetypes
			//! \param allArchetypes Array of all archetypes
			//! \return Reference to the newly created or an already existing QueryInfo object.
			QueryInfo&
			add(QueryCtx&& ctx, //
					const EntityToArchetypeMap& entityToArchetypeMap, //
					std::span<const Archetype*> allArchetypes) {
				GAIA_ASSERT(ctx.hashLookup.hash != 0);

				// First check if the query cache record exists
				auto ret = m_pCache.try_emplace(QueryLookupKey(ctx.hashLookup, &ctx), nullptr);
				if (!ret.second) {
					auto* pInfo = ret.first->second;
					GAIA_ASSERT(pInfo != nullptr);
					pInfo->add_ref();
					return *pInfo;
				}

				// No record exists, let us create a new one
				QueryInfoCreationCtx creationCtx{};
				creationCtx.pQueryCtx = &ctx;
				creationCtx.pEntityToArchetypeMap = &entityToArchetypeMap;
				creationCtx.allArchetypes = allArchetypes;
				auto handle = m_queryArr.alloc(&creationCtx);

				// We are moving the rvalue to "ctx". As a result, the pointer stored in m_pCache.emplace above is no longer
				// going to be valid. Therefore we swap the map key with a one with a valid pointer.
				auto& info = get(handle);
				info.add_ref();
				ret.first->second = &info;
				auto new_p = robin_hood::pair(std::make_pair(QueryLookupKey(ctx.hashLookup, &info.ctx()), &info));
				ret.first->swap(new_p);

				return register_query_info(handle, info);
			}

			//! Registers a cached query without deduplicating against the shared lookup map.
			//! \param ctx Query context.
			//! \param entityToArchetypeMap Map of all archetypes.
			//! \param allArchetypes Array of all archetypes.
			//! \return Reference to the registered QueryInfo object.
			QueryInfo& add_local(
					QueryCtx&& ctx, //
					const EntityToArchetypeMap& entityToArchetypeMap, //
					std::span<const Archetype*> allArchetypes) {
				QueryInfoCreationCtx creationCtx{};
				creationCtx.pQueryCtx = &ctx;
				creationCtx.pEntityToArchetypeMap = &entityToArchetypeMap;
				creationCtx.allArchetypes = allArchetypes;
				auto handle = m_queryArr.alloc(&creationCtx);

				auto& info = get(handle);
				info.add_ref();
				return register_query_info(handle, info);
			}

			//! Deletes an existing QueryInfo object given the provided query handle.
			//! \param handle Query handle
			//! \return True if handle was found. False otherwise.
			bool del(QueryHandle handle) {
				auto* pInfo = try_get(handle);
				if (pInfo == nullptr)
					return false;

				pInfo->dec_ref();
				if (pInfo->refs() != 0)
					return false;

				unregister_query_archetypes(handle);

				// If this was the last reference to the query, we can safely remove it
				auto it = m_pCache.find(QueryLookupKey(pInfo->ctx().hashLookup, &pInfo->ctx()));
				if (it != m_pCache.end())
					m_pCache.erase(it);

				// Remove the entity->query pair
				del_entity_to_query_pairs(pInfo->ctx().data.ids_view(), handle);
				del_rel_to_query_pairs(pInfo->ctx(), handle);
				del_sort_to_query_pairs(pInfo->ctx(), handle);
				del_sorted_query(pInfo->ctx(), handle);
				del_create_to_query_pairs(pInfo->ctx(), handle);
				m_queryArr.free(handle);

				return true;
			}

			//! Returns an iterator to the first cached QueryInfo record.
			auto begin() {
				return m_queryArr.begin();
			}

			//! Returns the end iterator of the cached QueryInfo records.
			auto end() {
				return m_queryArr.end();
			}

			//! Returns whether any cached query depends on relation-version invalidation.
			//! \return True if relation changes may need to invalidate query results.
			GAIA_NODISCARD bool has_relation_query_dependencies() const {
				return !m_relationToQuery.empty();
			}

			//! Invalidates all cached queries that work with the given entity
			//! This covers the following kinds of query terms:
			//! 1) X
			//! 2) (*, X)
			//! 3) (X, *)
			//! \param entityKey Entity lookup key
			//! \param changeKind Type of change that invalidated the cached queries.
			void invalidate_queries_for_entity(EntityLookupKey entityKey, ChangeKind changeKind) {
				auto it = m_entityToQuery.find(entityKey);
				if (it == m_entityToQuery.end())
					return;

				const auto& handles = it->second;
				if (!handles.empty())
					m_syncDirty = true;
				for (const auto& handle: handles) {
					auto& info = get(handle);
					// World mutations invalidate cached results, but they do not change query shape.
					// Recomputing QueryCtx metadata here only adds overhead to the invalidation path.
					info.invalidate(select_invalidation_kind(info, changeKind));
				}
			}

			//! Invalidates cached queries whose dynamic result depends on \a relation.
			//! \param relation Relation entity.
			//! \param changeKind Type of change that invalidated the cached queries.
			void invalidate_queries_for_rel(Entity relation, ChangeKind changeKind) {
				auto it = m_relationToQuery.find(EntityLookupKey(relation));
				if (it != m_relationToQuery.end()) {
					if (!it->second.empty())
						m_syncDirty = true;
					for (const auto handle: it->second) {
						auto& info = get(handle);
						// Relation changes affect dynamic freshness, not the query definition itself.
						info.invalidate(select_invalidation_kind(info, changeKind));
					}
				}

				if (relation == All)
					return;

				auto itWild = m_relationToQuery.find(EntityLookupKey(All));
				if (itWild == m_relationToQuery.end() || itWild->second.empty())
					return;

				m_syncDirty = true;
				cnt::darray_ext<QueryHandle, 16> wildHandles;
				wildHandles.reserve((uint32_t)itWild->second.size());
				for (const auto handle: itWild->second)
					wildHandles.push_back(handle);

				for (const auto handle: wildHandles) {
					auto* pInfo = try_get(handle);
					if (pInfo == nullptr || pInfo->refs() == 0)
						continue;

					const auto currMask = pInfo->ctx().compute_entity_filter_term_mask();
					if (currMask != pInfo->ctx().data.entityFilterTermMask) {
						del_create_to_query_pairs(pInfo->ctx(), handle);
						del_rel_to_query_pairs(pInfo->ctx(), handle);
						pInfo->ctx().refresh();
						pInfo->ctx().data.flags |= QueryCtx::QueryFlags::Recompile;
						add_create_to_query_pairs(pInfo->ctx(), handle);
						add_rel_to_query_pairs(pInfo->ctx(), handle);
						pInfo->invalidate(QueryInfo::InvalidationKind::All);
					} else if (currMask != 0 || pInfo->cache_policy() == QueryCtx::CachePolicy::Dynamic) {
						pInfo->invalidate(select_invalidation_kind(*pInfo, changeKind));
					}
				}
			}

			//! Checks whether any cached sorted query is registered.
			//! \return True when at least one sorted query is cached.
			GAIA_NODISCARD bool has_sorted_queries() const {
				return !m_sortedQueries.empty();
			}

			//! Checks whether any cached sorted query depends on \a entity being written.
			//! \param entity Entity.
			//! \return True when at least one cached sorted query reads a component of \a entity.
			GAIA_NODISCARD bool has_sorted_queries_for_entity(Entity entity) const {
				const auto it = m_sortEntityToQuery.find(EntityLookupKey(entity));
				return it != m_sortEntityToQuery.end() && !it->second.empty();
			}

			//! Invalidates cached sorted queries whose row ordering depends on \a entity.
			//! \param entity Entity.
			void invalidate_sorted_queries_for_entity(Entity entity) {
				auto it = m_sortEntityToQuery.find(EntityLookupKey(entity));
				if (it == m_sortEntityToQuery.end())
					return;

				if (!it->second.empty())
					m_syncDirty = true;
				for (const auto handle: it->second) {
					auto* pInfo = try_get(handle);
					if (pInfo == nullptr || pInfo->refs() == 0)
						continue;

					pInfo->invalidate_sort();
				}
			}

			//! Invalidates all cached sorted queries after chunk row order changes.
			void invalidate_sorted_queries() {
				for (const auto handle: m_sortedQueries) {
					auto* pInfo = try_get(handle);
					if (pInfo == nullptr || pInfo->refs() == 0)
						continue;

					pInfo->invalidate_sort();
				}
			}

			//! Invalidates cached sorted queries other than \a skipHandle whose matched archetypes intersect \a archetypes.
			//! \param skipHandle Handle of the sorted query that updated chunk row order, or invalid for uncached callers.
			//! \param archetypes Sorted archetypes whose chunk row order changed.
			void invalidate_conflicting_sorted_queries(
					QueryHandle skipHandle, std::span<const Archetype* const> archetypes) {
				if (archetypes.empty() || m_sortedQueries.empty())
					return;
				if (m_sortedQueries.size() == 1 && m_sortedQueries[0] == skipHandle)
					return;

				for (const auto handle: m_sortedQueries) {
					if (handle == skipHandle)
						continue;
					auto* pInfo = try_get(handle);
					if (pInfo == nullptr || pInfo->refs() == 0 || pInfo->sort_dirty())
						continue;
					if (!pInfo->shares_any_archetype(archetypes))
						continue;

					pInfo->invalidate_sort();
					m_syncDirty = true;
				}
			}

			//! Refreshes and invalidates cached queries whose compiled metadata depends on the OnInstantiate policy of \a source.
			//! \param source Component entity, relation entity, or exact pair whose OnInstantiate policy changed.
			void refresh_queries_for_inherit_policy(Entity source) {
				if (m_queryArr.empty() || source == EntityBad)
					return;

				const auto matchesSource = [source](Entity termId) {
					if (termId == source)
						return true;
					if (!termId.pair())
						return false;
					if (source.pair()) {
						const bool relMatch = termId.id() == All.id() || termId.id() == source.id();
						const bool tgtMatch = termId.gen() == All.id() || termId.gen() == source.gen();
						return relMatch && tgtMatch;
					}
					return termId.id() == All.id() || termId.id() == source.id();
				};

				for (auto& info: m_queryArr) {
					if (info.refs() == 0)
						continue;

					bool affected = false;
					for (const auto& term: info.ctx().data.terms_view()) {
						if (matchesSource(term.id)) {
							affected = true;
							break;
						}
					}
					if (!affected)
						continue;

					const auto handle = QueryInfo::handle(info);
					del_create_to_query_pairs(info.ctx(), handle);
					del_rel_to_query_pairs(info.ctx(), handle);
					info.ctx().refresh();
					info.ctx().data.flags |= QueryCtx::QueryFlags::Recompile;
					add_create_to_query_pairs(info.ctx(), handle);
					add_rel_to_query_pairs(info.ctx(), handle);
					info.invalidate(QueryInfo::InvalidationKind::All);
					m_syncDirty = true;
				}
			}

			//! Invalidates every live cached query so its matches and sort order rebuild on next use.
			void invalidate_all() {
				if (m_queryArr.empty())
					return;

				m_syncDirty = true;
				for (auto& info: m_queryArr) {
					if (info.refs() == 0)
						continue;
					info.invalidate(QueryInfo::InvalidationKind::All);
				}
				invalidate_sorted_queries();
			}

			//! Reconciles the reverse archetype index for \a queryInfo with its current result archetypes.
			//! \param queryInfo QueryInfo whose tracked archetypes must match its cache.
			void sync_archetype_cache(QueryInfo& queryInfo) {
				const auto handle = QueryInfo::handle(queryInfo);
				if (!valid(handle))
					return;

				const auto archetypes = queryInfo.cache_archetype_view();
				const auto key = QueryHandleLookupKey(handle);
				auto it = m_queryToArchetype.find(key);
				if (it != m_queryToArchetype.end() && it->second.syncedRevision == queryInfo.result_cache_rev())
					return;

				unregister_query_archetypes(handle);

				if (archetypes.empty())
					return;

				auto [trackedIt, inserted] = m_queryToArchetype.try_emplace(key);
				auto& tracked = trackedIt->second.archetypes;
				if (!inserted)
					tracked.clear();

				tracked.reserve(archetypes.size());
				for (const auto* pArchetype: archetypes) {
					tracked.insert(pArchetype);
					add_archetype_query_pair(pArchetype, handle);
				}
				trackedIt->second.syncedRevision = queryInfo.result_cache_rev();
			}

			//! Removes \a pArchetype from every cached query result that references it.
			//! \param pArchetype Archetype leaving the world.
			void remove_archetype_from_queries(Archetype* pArchetype) {
				m_syncDirty = true;
				const auto archetypeKey = ArchetypeIdLookupKey(pArchetype->id(), pArchetype->id_hash());
				auto it = m_archetypeToQuery.find(archetypeKey);
				if (it == m_archetypeToQuery.end())
					return;

				auto handles = GAIA_MOV(it->second);
				m_archetypeToQuery.erase(it);
				for (const auto handle: handles) {
					auto* pInfo = try_get(handle);
					if (pInfo != nullptr && pInfo->refs() != 0)
						pInfo->remove(pArchetype);

					auto trackedIt = m_queryToArchetype.find(QueryHandleLookupKey(handle));
					if (trackedIt == m_queryToArchetype.end())
						continue;

					auto& tracked = trackedIt->second.archetypes;
					tracked.erase(pArchetype);
					if (tracked.empty())
						m_queryToArchetype.erase(trackedIt);
				}
			}

			//! Registers a newly created \a pArchetype with every cached query that may match it.
			//! \param pArchetype Newly created archetype.
			void register_archetype_with_queries(const Archetype* pArchetype) {
				m_syncDirty = true;
				if (m_entityToCreateQuery.empty()) {
					(void)pArchetype;
					return;
				}

				auto& handles = prepare_create_query_handles();
				const bool needsExactPairSelectors = has_create_selector_kind(CreateSelectorKind::ExactPair);
				const bool needsRelWildcardSelectors = has_create_selector_kind(CreateSelectorKind::RelWildcardPair);
				const bool needsTgtWildcardSelectors = has_create_selector_kind(CreateSelectorKind::TgtWildcardPair);
				const bool needsAnyPairWildcardSelectors = has_create_selector_kind(CreateSelectorKind::AnyPairWildcard);
				bool hasAnyPair = false;
				cnt::darray_ext<Entity, 16> pairWildcardRelations;
				for (const auto entity: pArchetype->ids_view()) {
					if (!entity.pair()) {
						add_create_query_handles(entity, handles);
						continue;
					}

					hasAnyPair = true;
					if (needsExactPairSelectors)
						add_create_query_handles(entity, handles);

					// Pair ids retain the relation and target ids. That is enough to
					// rebuild wildcard pair lookup keys without touching the world record storage.
					const auto rel = Entity((EntityId)entity.id(), 0, false, false);
					const auto tgt = Entity((EntityId)entity.gen(), 0, false, false);
					if (needsTgtWildcardSelectors)
						add_create_query_handles(Pair(All, tgt), handles);
					if (needsRelWildcardSelectors && !core::has(pairWildcardRelations, rel)) {
						pairWildcardRelations.push_back(rel);
						add_create_query_handles(Pair(rel, All), handles);
					}
				}

				if (hasAnyPair && needsAnyPairWildcardSelectors)
					add_create_query_handles(Pair(All, All), handles);

				// Queries selecting a base also match archetypes that store a derived component
				if (const auto* pBases = pArchetype->base_index()) {
					for (const auto base: pBases->bases)
						add_create_query_handles(base, handles);
				}

				for (const auto& candidate: handles) {
					auto* pInfo = try_get(candidate.handle);
					if (pInfo == nullptr || pInfo->refs() == 0)
						continue;

					if (!pInfo->register_archetype(*pArchetype, candidate.matchedSelector, true))
						continue;

					register_query_archetype(candidate.handle, pArchetype, pInfo->result_cache_rev());
				}
			}

		private:
#if GAIA_ECS_TEST_HOOKS
			//! Returns whether \a archetypes contains \a pArchetype.
			//! \param archetypes Archetype span to scan.
			//! \param pArchetype Archetype to find.
			//! \return True when found.
			GAIA_NODISCARD static bool
			archetype_span_contains(std::span<const Archetype*> archetypes, const Archetype* pArchetype) {
				for (const auto* pCachedArchetype: archetypes) {
					if (pCachedArchetype == pArchetype)
						return true;
				}
				return false;
			}

			//! Returns whether \a archetypes contains an archetype with \a archetypeKey.
			//! \param archetypes Archetype list to scan.
			//! \param archetypeKey Archetype key to find.
			//! \return True when found.
			GAIA_NODISCARD static bool tracked_archetypes_contain(
					const cnt::set<const Archetype*>& archetypes, const ArchetypeIdLookupKey& archetypeKey) {
				for (const auto* pArchetype: archetypes) {
					if (pArchetype == nullptr)
						return false;

					if (ArchetypeIdLookupKey(pArchetype->id(), pArchetype->id_hash()) == archetypeKey)
						return true;
				}
				return false;
			}
#endif

			//! Classifies only the pair selector shapes that matter to create-time wildcard routing.
			static CreateSelectorKind classify_create_selector(Entity entity) {
				if (!entity.pair())
					return CreateSelectorKind::Other;
				if (is_wildcard(entity.id()))
					return is_wildcard(entity.gen()) ? CreateSelectorKind::AnyPairWildcard : CreateSelectorKind::TgtWildcardPair;
				if (is_wildcard(entity.gen()))
					return CreateSelectorKind::RelWildcardPair;
				return CreateSelectorKind::ExactPair;
			}

			//! Returns the selector-category array index for \a kind.
			//! \param kind Selector category.
			//! \return Index into the selector-category counters.
			GAIA_NODISCARD static constexpr uint32_t selector_kind_idx(CreateSelectorKind kind) {
				return (uint32_t)kind;
			}

			//! Returns whether any cached create selector belongs to \a kind.
			//! \param kind Selector category.
			//! \return True when the category counter is nonzero.
			GAIA_NODISCARD bool has_create_selector_kind(CreateSelectorKind kind) const {
				return m_createQuerySelectorCnt[selector_kind_idx(kind)] != 0;
			}

			//! Tracks how many cached create selectors are registered for each selector category.
			void track_create_selector(Entity entity) {
				const auto kind = classify_create_selector(entity);
				++m_createQuerySelectorCnt[selector_kind_idx(kind)];
			}

			//! Mirrors track_create_selector() when a cached query is removed.
			void untrack_create_selector(Entity entity) {
				const auto kind = classify_create_selector(entity);
				auto& cnt = m_createQuerySelectorCnt[selector_kind_idx(kind)];
				GAIA_ASSERT(cnt != 0);
				--cnt;
			}

			//! Maps a change category to the invalidation kind a query needs.
			//! \param info Affected cached query.
			//! \param changeKind Change category.
			//! \return Invalidation kind to apply to \a info.
			static QueryInfo::InvalidationKind select_invalidation_kind(const QueryInfo& info, ChangeKind changeKind) {
				switch (changeKind) {
					case ChangeKind::DynamicResult:
						return QueryInfo::InvalidationKind::Result;
					case ChangeKind::All:
						return QueryInfo::InvalidationKind::All;
					case ChangeKind::Structural:
						// Structural changes invalidate seed caches for structural queries.
						// Dynamic queries reuse structural compilation state and only need their
						// final result refreshed on the next read.
						return (info.ctx().data.deps.has_dep_flag(QueryCtx::DependencyHasSourceTerms) ||
										info.ctx().data.deps.has_dep_flag(QueryCtx::DependencyHasVariableTerms))
											 ? QueryInfo::InvalidationKind::Result
											 : QueryInfo::InvalidationKind::Seed;
				}

				GAIA_ASSERT(false);
				return QueryInfo::InvalidationKind::All;
			}

			//! Adds an entity to the <entity, query> map
			//! \param entity Entity getting added
			//! \param handle Query handle
			void add_entity_query_pair(Entity entity, QueryHandle handle) {
				EntityLookupKey entityKey(entity);
				const auto it = m_entityToQuery.find(entityKey);
				if (it == m_entityToQuery.end()) {
					m_entityToQuery.try_emplace(entityKey, cnt::darray<QueryHandle>{handle});
					return;
				}

				auto& handles = it->second;
				if (!core::has(handles, handle))
					handles.push_back(handle);
			}

			//! Deletes an entity from the <entity, query> map
			//! \param entity Entity getting removed
			//! \param handle Query handle
			void del_entity_query_pair(Entity entity, QueryHandle handle) {
				auto it = m_entityToQuery.find(EntityLookupKey(entity));
				if (it == m_entityToQuery.end())
					return;

				auto& handles = it->second;
				const auto idx = core::get_index_unsafe(handles, handle);
				core::swap_erase_unsafe(handles, idx);

				// Remove the mapping if there are no more matches
				if (handles.empty())
					m_entityToQuery.erase(it);
			}

			//! Adds an entity to the <entity, query> map
			//! \param entities Entities getting added
			//! \param handle Query receiving the entity mapping.
			void add_entity_to_query_pairs(EntitySpan entities, QueryHandle handle) {
				for (auto entity: entities) {
					add_entity_query_pair(entity, handle);
				}
			}

			//! Deletes an entity from the <entity, query> map
			//! \param entities Entities getting deleted
			//! \param handle Query losing the entity mapping.
			void del_entity_to_query_pairs(EntitySpan entities, QueryHandle handle) {
				for (auto entity: entities) {
					del_entity_query_pair(entity, handle);
				}
			}

			//! Adds \a handle to the create-query map entry for \a entity.
			//! \param entity Positive structural selector.
			//! \param handle Query handle awaiting a matching archetype.
			void add_create_to_query_pair(Entity entity, QueryHandle handle) {
				EntityLookupKey entityKey(entity);
				const auto it = m_entityToCreateQuery.find(entityKey);
				if (it == m_entityToCreateQuery.end()) {
					m_entityToCreateQuery.try_emplace(entityKey, cnt::darray<QueryHandle>{handle});
					track_create_selector(entity);
					return;
				}

				auto& handles = it->second;
				if (!core::has(handles, handle)) {
					handles.push_back(handle);
					track_create_selector(entity);
				}
			}

			//! Adds \a handle to the sort-key map entry for \a entity.
			//! \param entity Sort key entity.
			//! \param handle Query handle sorting by \a entity.
			void add_sort_to_query_pair(Entity entity, QueryHandle handle) {
				auto it = m_sortEntityToQuery.find(EntityLookupKey(entity));
				if (it == m_sortEntityToQuery.end()) {
					m_sortEntityToQuery.try_emplace(EntityLookupKey(entity), cnt::darray<QueryHandle>{handle});
					return;
				}

				auto& handles = it->second;
				if (!core::has(handles, handle))
					handles.push_back(handle);
			}

			//! Removes \a handle from the sort-key map entry for \a entity.
			//! \param entity Sort key entity.
			//! \param handle Query handle that sorted by \a entity.
			void del_sort_to_query_pair(Entity entity, QueryHandle handle) {
				auto it = m_sortEntityToQuery.find(EntityLookupKey(entity));
				if (it == m_sortEntityToQuery.end())
					return;

				auto& handles = it->second;
				core::swap_erase(handles, core::get_index(handles, handle));
				if (handles.empty())
					m_sortEntityToQuery.erase(it);
			}

			//! Adds \a handle to every sort-key entry found in \a ctx.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void add_sort_to_query_pairs(const QueryCtx& ctx, QueryHandle handle) {
				if (ctx.data.sortByFunc == nullptr || ctx.data.sortBy == EntityBad)
					return;

				add_sort_to_query_pair(ctx.data.sortBy, handle);
			}

			//! Removes \a handle from every sort-key entry found in \a ctx.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void del_sort_to_query_pairs(const QueryCtx& ctx, QueryHandle handle) {
				if (ctx.data.sortByFunc == nullptr || ctx.data.sortBy == EntityBad)
					return;

				del_sort_to_query_pair(ctx.data.sortBy, handle);
			}

			//! Appends \a handle to the global sorted-query list when \a ctx sorts rows.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void add_sorted_query(const QueryCtx& ctx, QueryHandle handle) {
				if (ctx.data.sortByFunc == nullptr)
					return;

				m_sortedQueries.push_back(handle);
			}

			//! Removes \a handle from the global sorted-query list.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void del_sorted_query(const QueryCtx& ctx, QueryHandle handle) {
				if (ctx.data.sortByFunc == nullptr)
					return;

				const auto idx = core::get_index(m_sortedQueries, handle);
				GAIA_ASSERT(idx != BadIndex);
				if (idx != BadIndex)
					core::swap_erase(m_sortedQueries, idx);
			}

			//! Removes \a handle from the create-query map entry for \a entity.
			//! \param entity Positive structural selector.
			//! \param handle Query handle.
			void del_create_to_query_pair(Entity entity, QueryHandle handle) {
				auto it = m_entityToCreateQuery.find(EntityLookupKey(entity));
				if (it == m_entityToCreateQuery.end())
					return;

				auto& handles = it->second;
				core::swap_erase(handles, core::get_index(handles, handle));
				untrack_create_selector(entity);
				if (handles.empty())
					m_entityToCreateQuery.erase(it);
			}

			//! Registers \a handle for every positive structural selector in \a ctx.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void add_create_to_query_pairs(const QueryCtx& ctx, QueryHandle handle) {
				if (ctx.data.cachePolicy != QueryCtx::CachePolicy::Immediate)
					return;

				// Only structural queries with positive selector dependencies are tracked here.
				// Dependency metadata is refreshed together with cache policy classification so
				// create-time propagation can consume it without re-deriving query shape here.
				for (const auto entity: ctx.data.deps.create_selectors_view())
					add_create_to_query_pair(entity, handle);
			}

			//! Unregisters \a handle from every positive structural selector in \a ctx.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void del_create_to_query_pairs(const QueryCtx& ctx, QueryHandle handle) {
				if (ctx.data.cachePolicy != QueryCtx::CachePolicy::Immediate)
					return;

				for (const auto entity: ctx.data.deps.create_selectors_view())
					del_create_to_query_pair(entity, handle);
			}

			//! Appends to \a handles every live query registered for \a selector.
			//! \param selector Positive structural selector.
			//! \param handles Candidate list to append to.
			void add_create_query_handles(Entity selector, cnt::darray<CreateQueryCandidate>& handles) {
				const auto it = m_entityToCreateQuery.find(EntityLookupKey(selector));
				if (it == m_entityToCreateQuery.end())
					return;

				if (!it->second.empty())
					m_syncDirty = true;
				for (const auto handle: it->second) {
					if (mark_create_query_handle(handle))
						handles.push_back(CreateQueryCandidate{handle, selector});
				}
			}

			//! Clears the scratch candidate list and advances the dedup stamp.
			//! \return Cleared, ready-to-fill candidate list.
			GAIA_NODISCARD cnt::darray<CreateQueryCandidate>& prepare_create_query_handles() {
				m_createQueryHandleScratch.clear();

				// Archetype creation can fan out through many positive selector ids. Use a monotonic stamp table
				// keyed by query-handle id so duplicate candidates do not devolve into repeated linear scans.
				++m_createQueryHandleStamp;
				if (m_createQueryHandleStamp == 0) {
					m_createQueryHandleStampById = {};
					m_createQueryHandleStamp = 1;
				}

				return m_createQueryHandleScratch;
			}

			//! Marks \a handle as seen in the current routing pass.
			//! \param handle Query handle.
			//! \return True on first visit in the current pass.
			GAIA_NODISCARD bool mark_create_query_handle(QueryHandle handle) {
				const auto handleId = (uint32_t)handle.id();
				// darray::resize() leaves trivial types uninitialized. Zero-fill new slots explicitly,
				// otherwise recycled heap memory may already hold the current stamp and the query gets skipped.
				if (handleId >= m_createQueryHandleStampById.size())
					m_createQueryHandleStampById.resize(handleId + 1, 0U, cnt::ResizePolicy::Scale);

				auto& stamp = m_createQueryHandleStampById[handleId];
				if (stamp == m_createQueryHandleStamp)
					return false;

				stamp = m_createQueryHandleStamp;
				return true;
			}

			//! Adds \a handle to the reverse archetype map entry for \a pArchetype.
			//! \param pArchetype Archetype.
			//! \param handle Query handle.
			void add_archetype_query_pair(const Archetype* pArchetype, QueryHandle handle) {
				const auto archetypeKey = ArchetypeIdLookupKey(pArchetype->id(), pArchetype->id_hash());
				const auto it = m_archetypeToQuery.find(archetypeKey);
				if (it == m_archetypeToQuery.end()) {
					m_archetypeToQuery.try_emplace(archetypeKey, cnt::darray<QueryHandle>{handle});
					return;
				}

				auto& handles = it->second;
				// Callers only register a <query, archetype> edge after they proved that edge is new.
				GAIA_ASSERT(!core::has(handles, handle));
				handles.push_back(handle);
			}

			//! Removes \a handle from the reverse archetype map entry for \a pArchetype.
			//! \param pArchetype Archetype.
			//! \param handle Query handle.
			void del_archetype_query_pair(const Archetype* pArchetype, QueryHandle handle) {
				auto it = m_archetypeToQuery.find(ArchetypeIdLookupKey(pArchetype->id(), pArchetype->id_hash()));
				if (it == m_archetypeToQuery.end())
					return;

				auto& handles = it->second;
				const auto idx = core::get_index(handles, handle);
				GAIA_ASSERT(idx != BadIndex);
				core::swap_erase(handles, idx);
				if (handles.empty())
					m_archetypeToQuery.erase(it);
			}

			//! Removes every archetype tracked for \a handle from the reverse index.
			//! \param handle Query handle.
			void unregister_query_archetypes(QueryHandle handle) {
				auto it = m_queryToArchetype.find(QueryHandleLookupKey(handle));
				if (it == m_queryToArchetype.end())
					return;

				const auto& tracked = it->second.archetypes;
				for (const auto* pArchetype: tracked)
					del_archetype_query_pair(pArchetype, handle);

				m_queryToArchetype.erase(it);
			}

			//! Records that \a pArchetype belongs to the result cache of \a handle.
			//! \param handle Query handle.
			//! \param pArchetype Archetype to track.
			//! \param syncedRevision Cache revision the archetype is registered at.
			void register_query_archetype(QueryHandle handle, const Archetype* pArchetype, uint32_t syncedRevision) {
				auto [trackedIt, inserted] = m_queryToArchetype.try_emplace(QueryHandleLookupKey(handle));
				auto& tracked = trackedIt->second.archetypes;

				// Newly-created archetypes and sync_archetype_cache() both route through a deduplicated edge set,
				// so reverse-index registration can insert directly in O(1).
				GAIA_ASSERT(inserted || !tracked.contains(pArchetype));
				tracked.insert(pArchetype);
				trackedIt->second.syncedRevision = syncedRevision;
				add_archetype_query_pair(pArchetype, handle);
			}

			//! Adds \a handle to the relation-query map entry for \a relation.
			//! \param relation Relation entity.
			//! \param handle Query handle.
			void add_rel_query_pair(Entity relation, QueryHandle handle) {
				const auto key = EntityLookupKey(relation);
				const auto it = m_relationToQuery.find(key);
				if (it == m_relationToQuery.end()) {
					m_relationToQuery.try_emplace(key, cnt::darray<QueryHandle>{handle});
					return;
				}

				auto& handles = it->second;
				if (!core::has(handles, handle))
					handles.push_back(handle);
			}

			//! Removes \a handle from the relation-query map entry for \a relation.
			//! \param relation Relation entity.
			//! \param handle Query handle.
			void del_rel_query_pair(Entity relation, QueryHandle handle) {
				auto it = m_relationToQuery.find(EntityLookupKey(relation));
				if (it == m_relationToQuery.end())
					return;

				auto& handles = it->second;
				core::swap_erase(handles, core::get_index(handles, handle));
				if (handles.empty())
					m_relationToQuery.erase(it);
			}

			//! Adds \a handle for every relation dependency found in \a ctx.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void add_rel_to_query_pairs(const QueryCtx& ctx, QueryHandle handle) {
				for (const auto relation: ctx.data.deps.relations_view())
					add_rel_query_pair(relation, handle);
			}

			//! Removes \a handle for every relation dependency found in \a ctx.
			//! \param ctx Query context.
			//! \param handle Query handle.
			void del_rel_to_query_pairs(const QueryCtx& ctx, QueryHandle handle) {
				for (const auto relation: ctx.data.deps.relations_view())
					del_rel_query_pair(relation, handle);
			}
		};
	} // namespace ecs
} // namespace gaia
//! \endcond
