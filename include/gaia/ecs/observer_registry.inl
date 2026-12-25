#if GAIA_OBSERVERS_ENABLED
namespace gaia {
	namespace ecs {
		inline void ObserverRegistry::DiffDispatcher::collect_query_matches(
				World& world, ObserverRuntimeData& obs, cnt::darray<Entity>& out) {
			out.clear();
			const auto* pEc = world.try_live_record(obs.entity);
			if (pEc == nullptr || !world.enabled(*pEc))
				return;

			// Reset the query iterator so this snapshot always starts from the first match.
			obs.query.reset();
			obs.query.collect_entities_enabled(out);

			// The later comparison walks two ordered lists instead of searching one list for every entity.
			core::sort(out, core::is_smaller<Entity>{});
		}

		inline void ObserverRegistry::DiffDispatcher::collect_query_target_matches(
				World& world, ObserverRuntimeData& obs, EntitySpan targets, cnt::darray<Entity>& out) {
			out.clear();
			const auto* pEc = world.try_live_record(obs.entity);
			if (pEc == nullptr || !world.enabled(*pEc))
				return;

			auto& queryInfo = obs.query.fetch();
			for (auto entity: targets) {
				const auto* pEcTarget = world.try_live_record(entity);
				if (pEcTarget == nullptr || pEcTarget->pArchetype == nullptr)
					continue;

				if (obs.query.matches_any(queryInfo, *pEcTarget->pArchetype, EntitySpan{&entity, 1}))
					out.push_back(entity);
			}
		}

		inline void
		ObserverRegistry::DiffDispatcher::add_valid_targets(World& world, cnt::darray<Entity>& out, EntitySpan targets) {
			for (auto entity: targets) {
				if (world.try_live_record(entity) != nullptr)
					out.push_back(entity);
			}
		}

		inline void ObserverRegistry::DiffDispatcher::copy_target_narrow_plan(
				const ObserverRuntimeData& obs, TargetNarrowCacheEntry& entry) {
			entry.kind = obs.plan.diff.dispatchKind;
			entry.bindingRelation = obs.plan.diff.bindingRelation;
			entry.traversalRelation = obs.plan.diff.traversalRelation;
			entry.travKind = obs.plan.diff.travKind;
			entry.travDepth = obs.plan.diff.travDepth;
			entry.triggerTermCount = obs.plan.diff.traversalTriggerTermCount;
			GAIA_FOR(obs.plan.diff.traversalTriggerTermCount) {
				entry.triggerTerms[i] = obs.plan.diff.traversalTriggerTerms[i];
			}
		}

		inline bool ObserverRegistry::DiffDispatcher::same_target_narrow_plan(
				const ObserverRuntimeData& obs, const TargetNarrowCacheEntry& entry) {
			if (obs.plan.diff.dispatchKind != entry.kind || obs.plan.diff.bindingRelation != entry.bindingRelation ||
					obs.plan.diff.traversalRelation != entry.traversalRelation || obs.plan.diff.travKind != entry.travKind ||
					obs.plan.diff.travDepth != entry.travDepth ||
					obs.plan.diff.traversalTriggerTermCount != entry.triggerTermCount)
				return false;

			GAIA_FOR(obs.plan.diff.traversalTriggerTermCount) {
				if (obs.plan.diff.traversalTriggerTerms[i] != entry.triggerTerms[i])
					return false;
			}

			return true;
		}

		inline void ObserverRegistry::DiffDispatcher::normalize_targets(cnt::darray<Entity>& targets) {
			if (targets.empty())
				return;

			// Sorting places duplicates next to each other and gives the diff pass a deterministic order.
			core::sort(targets, core::is_smaller<Entity>{});

			uint32_t outIdx = 0;
			for (uint32_t i = 0; i < targets.size(); ++i) {
				if (outIdx != 0 && targets[i] == targets[outIdx - 1])
					continue;
				targets[outIdx++] = targets[i];
			}
			targets.resize(outIdx);
		}

		inline uint64_t ObserverRegistry::DiffDispatcher::query_hash(ObserverRuntimeData& obs) {
			auto& queryInfo = obs.query.fetch();
			return queryInfo.ctx().hashLookup.hash;
		}

		inline bool ObserverRegistry::DiffDispatcher::same_query_ctx(const QueryCtx& left, const QueryCtx& right) {
			// The hash rejects different queries quickly. The field comparisons below make
			// cache sharing safe even if two different queries have the same hash.
			if (left.hashLookup != right.hashLookup)
				return false;

			const auto& leftData = left.data;
			const auto& rightData = right.data;
			constexpr uint16_t RelevantFlagsMask = QueryCtx::QueryFlags::MatchPrefab | QueryCtx::QueryFlags::OrderGroups;
			if (leftData.idsCnt != rightData.idsCnt || leftData.changedCnt != rightData.changedCnt ||
					leftData.readWriteMask != rightData.readWriteMask || leftData.cacheSrcTrav != rightData.cacheSrcTrav ||
					leftData.sortBy != rightData.sortBy || leftData.sortByFunc != rightData.sortByFunc ||
					leftData.groupBy != rightData.groupBy || leftData.groupByFunc != rightData.groupByFunc ||
					(leftData.flags & RelevantFlagsMask) != (rightData.flags & RelevantFlagsMask))
				return false;

			GAIA_FOR(leftData.idsCnt) {
				if (leftData.terms[i] != rightData.terms[i])
					return false;
			}

			GAIA_FOR(leftData.changedCnt) {
				if (leftData.changed[i] != rightData.changed[i])
					return false;
			}

			return true;
		}

		template <typename TMatchCache>
		inline int32_t
		ObserverRegistry::DiffDispatcher::find_match_cache_entry(TMatchCache& cache, ObserverRuntimeData& obs) {
			auto& queryInfo = obs.query.fetch();
			auto& queryCtx = queryInfo.ctx();
			const auto queryHash = queryCtx.hashLookup.hash;

			GAIA_FOR((uint32_t)cache.size()) {
				auto& entry = cache[i];

				// The same query object is an immediate match. Other observers may still use
				// an equivalent query, which is checked after the hash comparison.
				if (entry.pQueryInfoRepresentative == &queryInfo)
					return (int32_t)i;
				if (entry.queryHash != queryHash || entry.pObsRepresentative == nullptr)
					continue;

				auto& repQueryInfo = entry.pObsRepresentative->query.fetch();
				if (same_query_ctx(queryCtx, repQueryInfo.ctx()))
					return (int32_t)i;
			}

			return -1;
		}

		inline ObserverRegistry::DiffDispatcher::Context ObserverRegistry::DiffDispatcher::prepare(
				ObserverRegistry& registry, World& world, ObserverEvent event, EntitySpan terms, EntitySpan targetEntities) {
			Context ctx{};
			ctx.event = event;
			const auto& index = registry.diff_index(event);
			if (index.empty())
				return ctx;

			// Creating or deleting an entity also changes whether that entity itself can be
			// used as a query term. Such changes may affect entities beyond the supplied targets.
			bool hasEntityLifecycleTerm = false;
			if (!targetEntities.empty() && !terms.empty()) {
				for (auto term: terms) {
					if (term.pair())
						continue;

					for (auto target: targetEntities) {
						if (term == target) {
							hasEntityLifecycleTerm = true;
							break;
						}
					}

					if (hasEntityLifecycleTerm)
						break;
				}
			}

			// Look up observers through the narrowest available indexes. The match stamp
			// prevents one observer from being added more than once through different terms.
			CandidateScope candidateScope(registry);
			auto& relevantObservers = candidateScope.candidates();
			const auto matchStamp = ++registry.m_current_match_stamp;
			if (terms.empty()) {
				SharedDispatch::collect_diff_from_list(registry, world, index.all, matchStamp, relevantObservers);
			} else {
				for (auto term: terms) {
					SharedDispatch::collect_from_map<true>(registry, world, index.direct, term, matchStamp, relevantObservers);

					if (!term.pair())
						continue;

					if (!is_wildcard(term.id()) && world.valid_entity_id((EntityId)term.id())) {
						const auto relation = entity_from_id(world, term.id());
						if (world.valid(relation)) {
							SharedDispatch::collect_from_map<true>(
									registry, world, index.traversalRelation, relation, matchStamp, relevantObservers);
							SharedDispatch::collect_from_map<true>(
									registry, world, index.pairRelation, relation, matchStamp, relevantObservers);
						}
					}

					if (!is_wildcard(term.gen()) && world.valid_entity_id((EntityId)term.gen())) {
						const auto target = world.get(term.gen());
						if (world.valid(target))
							SharedDispatch::collect_from_map<true>(
									registry, world, index.pairTarget, target, matchStamp, relevantObservers);
					}
				}
			}

			// Entity lifetime changes and globally dynamic terms cannot be represented by
			// a single exact index lookup, so include their broader observer lists.
			if (hasEntityLifecycleTerm)
				SharedDispatch::collect_diff_from_list(registry, world, index.all, matchStamp, relevantObservers);
			if (!terms.empty() && !hasEntityLifecycleTerm)
				SharedDispatch::collect_diff_from_list(registry, world, index.global, matchStamp, relevantObservers);

			if (relevantObservers.empty())
				return ctx;

			// Use the supplied targets only when no observer depends on a source or relation
			// that can carry the change to other entities.
			if (!hasEntityLifecycleTerm && !targetEntities.empty() && !terms.empty() &&
					!SharedDispatch::has_terms(index.sourceTerm, terms) &&
					!SharedDispatch::has_pair_relations(world, index.traversalRelation, terms)) {
				ctx.targeted = true;
				ctx.targets.reserve((uint32_t)targetEntities.size());
				add_valid_targets(world, ctx.targets, targetEntities);
				normalize_targets(ctx.targets);
			}

			// A propagated observer may still turn a broad dispatch into a known target set.
			// Observers with the same propagation plan share the result of that work.
			if (!ctx.targeted && !targetEntities.empty()) {
				cnt::darray<Entity> narrowedTargets;
				cnt::darray<TargetNarrowCacheEntry> narrowCache;
				bool canNarrow = true;

				for (auto* pObs: relevantObservers) {
					if (pObs == nullptr)
						continue;

					const TargetNarrowCacheEntry* pEntry = nullptr;
					for (const auto& entry: narrowCache) {
						if (same_target_narrow_plan(*pObs, entry)) {
							pEntry = &entry;
							break;
						}
					}

					if (pEntry == nullptr) {
						narrowCache.push_back({});
						auto& entry = narrowCache.back();
						copy_target_narrow_plan(*pObs, entry);

						if (!collect_diff_targets_for_observer(registry, world, *pObs, terms, targetEntities, entry.targets)) {
							canNarrow = false;
							break;
						}

						pEntry = &entry;
					}

					for (auto entity: pEntry->targets)
						narrowedTargets.push_back(entity);
				}

				if (canNarrow) {
					normalize_targets(narrowedTargets);
					ctx.targeted = true;
					ctx.targets = GAIA_MOV(narrowedTargets);
				}
			}

			// Capture each distinct query once. Several observers may use the same query,
			// while keeping separate callbacks and event settings.
			ctx.active = true;
			for (auto* pObs: relevantObservers) {
				if (pObs == nullptr)
					continue;

				const auto* pEcObserver = world.try_live_record(pObs->entity);
				if (pEcObserver == nullptr)
					continue;

				ctx.observers.push_back({});
				auto& snapshot = ctx.observers.back();
				snapshot.observer = pObs->entity;

				const auto observerCompIdx = pEcObserver->pChunk->comp_idx(Observer);
				const auto& observerData =
						*reinterpret_cast<const Observer_*>(pEcObserver->pChunk->comp_ptr(observerCompIdx, pEcObserver->row));
				snapshot.event = observerData.event;
				snapshot.monitorsQuery = observerData.monitorsQuery;
				if (!ctx.resetTraversalCaches && observer_uses_changed_traversal_relation(world, *pObs, terms))
					ctx.resetTraversalCaches = true;

				auto cacheIdx = find_match_cache_entry(ctx.matchesBeforeCache, *pObs);
				if (cacheIdx == -1) {
					ctx.matchesBeforeCache.push_back({});
					auto& entry = ctx.matchesBeforeCache.back();
					entry.pObsRepresentative = pObs;
					entry.pQueryInfoRepresentative = &pObs->query.fetch();
					entry.queryHash = query_hash(*pObs);
					if (ctx.targeted)
						collect_query_target_matches(
								world, *pObs, EntitySpan{ctx.targets.data(), ctx.targets.size()}, entry.matches);
					else
						collect_query_matches(world, *pObs, entry.matches);
					cacheIdx = (int32_t)ctx.matchesBeforeCache.size() - 1;
				}

				snapshot.matchesBeforeIdx = (uint32_t)cacheIdx;
			}

			return ctx;
		}

		inline ObserverRegistry::DiffDispatcher::Context
		ObserverRegistry::DiffDispatcher::prepare_add_new(ObserverRegistry& registry, World& world, EntitySpan terms) {
			Context ctx{};
			ctx.event = ObserverEvent::OnAdd;
			const auto& index = registry.diff_index(ObserverEvent::OnAdd);
			if (index.empty())
				return ctx;

			// Source and traversal observers can affect existing entities. They require the
			// normal before snapshot even though the directly created entities are new.
			if (terms.empty() || SharedDispatch::has_terms(index.sourceTerm, terms) ||
					SharedDispatch::has_pair_relations(world, index.traversalRelation, terms)) {
				return prepare(registry, world, ObserverEvent::OnAdd, terms);
			}

			// Only observers reachable from the new entity's terms need to be considered.
			CandidateScope candidateScope(registry);
			auto& relevantObservers = candidateScope.candidates();
			const auto matchStamp = ++registry.m_current_match_stamp;
			for (auto term: terms) {
				SharedDispatch::collect_from_map<true>(registry, world, index.direct, term, matchStamp, relevantObservers);

				if (!term.pair())
					continue;

				if (!is_wildcard(term.id()) && world.valid_entity_id((EntityId)term.id())) {
					const auto relation = entity_from_id(world, term.id());
					if (world.valid(relation))
						SharedDispatch::collect_from_map<true>(
								registry, world, index.pairRelation, relation, matchStamp, relevantObservers);
				}

				if (!is_wildcard(term.gen()) && world.valid_entity_id((EntityId)term.gen())) {
					const auto target = world.get(term.gen());
					if (world.valid(target))
						SharedDispatch::collect_from_map<true>(
								registry, world, index.pairTarget, target, matchStamp, relevantObservers);
				}
			}
			SharedDispatch::collect_diff_from_list(registry, world, index.global, matchStamp, relevantObservers);

			if (relevantObservers.empty())
				return ctx;

			ctx.targeted = true;
			ctx.targetsAddedAfterPrepare = true;
			for (auto* pObs: relevantObservers) {
				if (pObs == nullptr)
					continue;

				const auto* pEcObserver = world.try_live_record(pObs->entity);
				if (pEcObserver == nullptr)
					continue;

				const auto observerCompIdx = pEcObserver->pChunk->comp_idx(Observer);
				const auto& observerData =
						*reinterpret_cast<const Observer_*>(pEcObserver->pChunk->comp_ptr(observerCompIdx, pEcObserver->row));
				// A newly created entity cannot leave a query because it had no prior membership.
				if (observerData.event != ObserverEvent::OnAdd && !observerData.monitorsQuery)
					continue;

				if (!ctx.resetTraversalCaches && observer_uses_changed_traversal_relation(world, *pObs, terms))
					ctx.resetTraversalCaches = true;
				ctx.observers.push_back({});
				ctx.observers.back().observer = pObs->entity;
				ctx.observers.back().event = observerData.event;
				ctx.observers.back().monitorsQuery = observerData.monitorsQuery;
			}
			ctx.active = !ctx.observers.empty();

			return ctx;
		}

		inline void ObserverRegistry::DiffDispatcher::add_targets(World& world, Context& ctx, EntitySpan targets) {
			if (!ctx.active || !ctx.targeted || targets.empty())
				return;

			add_valid_targets(world, ctx.targets, targets);
		}

		inline void ObserverRegistry::DiffDispatcher::finish(World& world, Context&& ctx) {
			if (!ctx.active)
				return;

			// A changed traversal relation can invalidate query paths even when no local
			// component changed on the entities returned by the query.
			if (ctx.resetTraversalCaches) {
				world.m_relationCachesPopulated = false;
				world.m_targetsTravCache = {};
				world.m_srcBfsTravCache = {};
				world.m_depthOrderCache = {};
				world.m_sourcesAllCache = {};
				world.m_targetsAllCache = {};
				world.m_entityToAsTargetsTravCache = {};
				world.m_entityToAsRelationsTravCache = {};
			}

			if (ctx.targeted)
				normalize_targets(ctx.targets);

			// As with the before snapshot, equivalent observer queries share one result.
			cnt::darray_ext<MatchCacheEntry, 4> matchesAfterCache;
			cnt::darray_ext<Entity, 16> delta;
			cnt::darray_ext<Entity, 16> monitorLeft;

			const auto dispatchWorldVersion = world.world_version();
			const auto dispatchRelVersion = world.rel_version(All);
			const auto execDiffTargets = [&](ObserverRuntimeData& obs, EntitySpan diffTargets, ObserverEvent event) {
				auto mode = ObserverExecMode::PreMatched;
				if (event == ObserverEvent::OnAdd) {
					const bool mutated =
							world.world_version() != dispatchWorldVersion || world.rel_version(All) != dispatchRelVersion;
					mode = mutated ? ObserverExecMode::ValidateSnapshottedTargets
												 : ObserverExecMode::PreMatchedSnapshottedRevalidateOnMutation;
				}
				SharedDispatch::execute_targets_with_mode(
						world, obs, SharedDispatch::ObserverDispatchDesc{diffTargets, event, mode});
			};

			for (auto& snapshot: ctx.observers) {
				auto* pObs = world.m_observers.data_try(snapshot.observer);
				const auto* pEcObs = pObs != nullptr ? world.try_live_record(snapshot.observer) : nullptr;
				if (pEcObs == nullptr || !world.enabled(*pEcObs))
					continue;

				auto afterCacheIdx = find_match_cache_entry(matchesAfterCache, *pObs);
				if (afterCacheIdx == -1) {
					matchesAfterCache.push_back({});
					auto& entry = matchesAfterCache.back();
					entry.pObsRepresentative = pObs;
					entry.pQueryInfoRepresentative = &pObs->query.fetch();
					entry.queryHash = query_hash(*pObs);
					if (ctx.targeted)
						collect_query_target_matches(
								world, *pObs, EntitySpan{ctx.targets.data(), ctx.targets.size()}, entry.matches);
					else
						collect_query_matches(world, *pObs, entry.matches);
					afterCacheIdx = (int32_t)matchesAfterCache.size() - 1;
				}

				const auto& matchesAfter = matchesAfterCache[(uint32_t)afterCacheIdx].matches;

				// Newly created entities have no meaningful before result. Every matching
				// entity in the after snapshot is therefore an added match.
				if (ctx.targetsAddedAfterPrepare && (snapshot.event == ObserverEvent::OnAdd || snapshot.monitorsQuery)) {
					execDiffTargets(*pObs, EntitySpan{matchesAfter}, ObserverEvent::OnAdd);
					continue;
				}

				// Both lists are sorted. Walk them together once. A monitor keeps additions
				// and removals separate because each group reports a different event.
				GAIA_ASSERT(snapshot.matchesBeforeIdx < ctx.matchesBeforeCache.size());
				const auto& before = ctx.matchesBeforeCache[snapshot.matchesBeforeIdx].matches;
				delta.clear();
				monitorLeft.clear();
				uint32_t beforeIdx = 0;
				uint32_t afterMatchIdx = 0;
				while (beforeIdx < before.size() || afterMatchIdx < matchesAfter.size()) {
					if (beforeIdx == before.size()) {
						if (snapshot.event == ObserverEvent::OnAdd || snapshot.monitorsQuery)
							delta.push_back(matchesAfter[afterMatchIdx]);
						++afterMatchIdx;
						continue;
					}

					if (afterMatchIdx == matchesAfter.size()) {
						if (snapshot.event == ObserverEvent::OnDel)
							delta.push_back(before[beforeIdx]);
						else if (snapshot.monitorsQuery)
							monitorLeft.push_back(before[beforeIdx]);
						++beforeIdx;
						continue;
					}

					const auto beforeEntity = before[beforeIdx];
					const auto afterEntity = matchesAfter[afterMatchIdx];
					if (beforeEntity == afterEntity) {
						++beforeIdx;
						++afterMatchIdx;
						continue;
					}

					if (beforeEntity < afterEntity) {
						if (snapshot.event == ObserverEvent::OnDel)
							delta.push_back(beforeEntity);
						else if (snapshot.monitorsQuery)
							monitorLeft.push_back(beforeEntity);
						++beforeIdx;
					} else {
						if (snapshot.event == ObserverEvent::OnAdd || snapshot.monitorsQuery)
							delta.push_back(afterEntity);
						++afterMatchIdx;
					}
				}

				if (snapshot.monitorsQuery) {
					execDiffTargets(*pObs, EntitySpan{delta.data(), delta.size()}, ObserverEvent::OnAdd);
					if (!monitorLeft.empty()) {
						pObs = world.m_observers.data_try(snapshot.observer);
						pEcObs = pObs != nullptr ? world.try_live_record(snapshot.observer) : nullptr;
						if (pEcObs != nullptr && world.enabled(*pEcObs)) {
							execDiffTargets(*pObs, EntitySpan{monitorLeft.data(), monitorLeft.size()}, ObserverEvent::OnDel);
						}
					}
				} else {
					execDiffTargets(*pObs, EntitySpan{delta.data(), delta.size()}, snapshot.event);
				}
			}
		}

		bool ObserverRegistry::DirectDispatcher::matches_creation_state(
				const StructuralDispatchDesc& desc, ObserverRuntimeData& obs, EntitySpan dispatchTargets,
				QueryInfo*& pQueryInfo) {
			if (pQueryInfo == nullptr)
				pQueryInfo = &obs.query.fetch();
			if (!obs.query.match_one(*pQueryInfo, desc.archetype, dispatchTargets))
				return false;
			if (!desc.termsAreCompleteCreationSet ||
					(!pQueryInfo->has_entity_filter_terms() && !pQueryInfo->has_potential_inherited_id_terms()))
				return true;

			const auto& world = desc.world;
			const auto& archetype = desc.archetype;
			const auto archIds = archetype.ids_view();
			const auto creationStateHasTerm = [&](const QueryTerm& term) -> bool {
				if (archetype.has(term.id) || core::has(desc.terms, term.id) || core::has(desc.extraCreationTerms, term.id))
					return true;

				if (is_semantic_is_term(term.id, term.matchKind)) {
					const auto targetBase = world.try_get(term.id.gen());
					if (targetBase == EntityBad)
						return false;
					for (const auto id: archIds) {
						if (!is_semantic_is_term(id))
							continue;
						const auto other = world.try_get(id.gen());
						if (other != EntityBad && (other == targetBase || world.is(other, targetBase)))
							return true;
					}
					return false;
				}

				if (!term_may_inherit(world, term.id, term.matchKind))
					return false;

				const bool inheritedPolicy = world.id_uses_inherit_policy(term.id);
				for (const auto id: archIds) {
					if (!is_semantic_is_term(id))
						continue;
					const auto other = world.try_get(id.gen());
					if (other == EntityBad)
						continue;
					if (inheritedPolicy) {
						if (world.has_inter(other, term.id, true))
							return true;
					} else {
						const auto* pOtherEc = world.try_live_record(other);
						if (pOtherEc != nullptr && pOtherEc->pArchetype != nullptr &&
								world.archetype_lends_through_derived(*pOtherEc->pArchetype, term.id))
							return true;
						if (world.inherited_id_owner_through_derived(other, term.id) != EntityBad)
							return true;
					}
				}
				return false;
			};

			for (const auto& term: pQueryInfo->ctx().data.terms_view()) {
				if (term.op != QueryOpKind::All || term.src != EntityBad || term.entTrav != EntityBad || is_wildcard(term.id))
					continue;
				if (!creationStateHasTerm(term))
					return false;
			}
			return true;
		}

		template <ObserverEvent Event>
		GAIA_FORCEINLINE void ObserverRegistry::DirectDispatcher::dispatch_structural(const StructuralDispatchDesc& desc) {
			static_assert(Event == ObserverEvent::OnAdd || Event == ObserverEvent::OnDel);
			auto& registry = desc.registry;
			auto& world = desc.world;
			const auto& archetype = desc.archetype;
			const auto& map = [&]() -> const auto& {
				if constexpr (Event == ObserverEvent::OnAdd)
					return registry.m_observer_map_add;
				else
					return registry.m_observer_map_del;
			}();
			const auto& isMap = [&]() -> const auto& {
				if constexpr (Event == ObserverEvent::OnAdd)
					return registry.m_observer_map_add_is;
				else
					return registry.m_observer_map_del_is;
			}();
			const auto terms = desc.terms;
			const auto targets = desc.targets;

			if GAIA_UNLIKELY (world.tearing_down())
				return;

			// Most mutations have no observers. Archetype and registry flags make that
			// common path return without building a candidate list.
			if (!archetype.has_observed_terms() && map.empty() && isMap.empty())
				return;

			if (!archetype.has_observed_terms() && !SharedDispatch::has_terms(map, terms) &&
					!SharedDispatch::has_semantic_is_terms(world, isMap, terms) &&
					!SharedDispatch::has_inherited_terms(world, map, terms))
				return;

			// Exact terms, semantic Is targets, and inherited terms can all lead to the
			// same observer. The match stamp keeps the candidate list unique.
			const bool archetypeIsPrefab = archetype.has(Prefab);
			bool hasSemanticIsEvent = false;
			CandidateScope candidateScope(registry);
			auto& relevantObservers = candidateScope.candidates();
			const auto matchStamp = ++registry.m_current_match_stamp;
			for (auto comp: terms) {
				SharedDispatch::collect_for_event_term(registry, world, map, comp, matchStamp, relevantObservers);
				if (!is_semantic_is_term(comp))
					continue;

				hasSemanticIsEvent = true;
				const auto target = world.get(comp.gen());
				if (!world.valid(target))
					continue;

				SharedDispatch::collect_for_is_target(registry, world, isMap, target, matchStamp, relevantObservers);
				for (auto inheritedTarget: world.as_targets_trav_cache(target))
					SharedDispatch::collect_for_is_target(registry, world, isMap, inheritedTarget, matchStamp, relevantObservers);
				SharedDispatch::collect_for_inherited_terms(registry, world, map, target, matchStamp, relevantObservers);
			}

			// Snapshot targets when multiple observers can run because an earlier observer may
			// move or delete a target and mutate live chunk storage behind targets.
			Entity singleTargetCopy = EntityBad;
			cnt::darray_ext<Entity, 32> targetSnapshot;
			EntitySpan stableTargets = targets;
			const bool targetsSnapshotted = relevantObservers.size() > 1 && !targets.empty();
			if (targetsSnapshotted) {
				if GAIA_LIKELY (targets.size() == 1) {
					singleTargetCopy = targets[0];
					stableTargets = EntitySpan{&singleTargetCopy, 1};
				} else {
					targetSnapshot.reserve((uint32_t)targets.size());
					for (auto entity: targets)
						targetSnapshot.push_back(entity);
					stableTargets = EntitySpan{targetSnapshot.data(), targetSnapshot.size()};
				}
			}

			[[maybe_unused]] uint32_t dispatchWorldVersion = 0;
			[[maybe_unused]] uint32_t dispatchRelVersion = 0;
			[[maybe_unused]] const bool trackDispatchMutation =
					Event == ObserverEvent::OnAdd && (desc.targetsPreMutated || relevantObservers.size() > 1);
			if constexpr (Event == ObserverEvent::OnAdd) {
				if (relevantObservers.size() > 1) {
					dispatchWorldVersion = world.world_version();
					dispatchRelVersion = world.rel_version(All);
				}
			}

			cnt::darray_ext<Entity, 32> filteredTargets;
			struct EmptyTargetScratch {};
			[[maybe_unused]] std::conditional_t<Event == ObserverEvent::OnAdd, cnt::darray_ext<Entity, 32>, EmptyTargetScratch>
					liveTargets;

			// The index only identifies possible observers. The plan and query decide
			// whether this archetype and these entities are actual matches.
			for (auto* pObs: relevantObservers) {
				if (pObs == nullptr)
					continue;

				const auto observer = pObs->entity;
				const auto* pObsEc = world.try_live_record(observer);
				if (pObsEc == nullptr || !world.enabled(*pObsEc))
					continue;

				auto& obs = *pObs;
				if (!obs.plan.uses_direct_dispatch())
					continue;

				QueryInfo* pQueryInfo = nullptr;
				if (archetypeIsPrefab) {
					pQueryInfo = &obs.query.fetch();
					if (!pQueryInfo->matches_prefab_entities())
						continue;
				}

				EntitySpan dispatchTargets = stableTargets;
				bool dispatchTargetsSnapshotted = targetsSnapshotted;
				if GAIA_UNLIKELY (hasSemanticIsEvent && SharedDispatch::obs_uses_semantic_is_or_inherit(world, obs)) {
					filteredTargets.clear();
					SharedDispatch::filter_direct_is_targets({world, obs, terms}, stableTargets, filteredTargets);
					if (filteredTargets.empty())
						continue;
					dispatchTargets = EntitySpan{filteredTargets.data(), filteredTargets.size()};
					dispatchTargetsSnapshotted = true;
				}

				bool dispatchMutated = false;
				if constexpr (Event == ObserverEvent::OnAdd) {
					if (!obs.plan.hasNegativeTerm && trackDispatchMutation) {
						dispatchMutated = desc.targetsPreMutated || world.world_version() != dispatchWorldVersion ||
															world.rel_version(All) != dispatchRelVersion;
						if GAIA_UNLIKELY (dispatchMutated) {
							liveTargets.clear();
							liveTargets.reserve((uint32_t)dispatchTargets.size());
							for (auto entity: dispatchTargets) {
								if (world.try_live_record(entity) != nullptr)
									liveTargets.push_back(entity);
							}
							if (liveTargets.empty())
								continue;
							dispatchTargets = EntitySpan{liveTargets.data(), liveTargets.size()};
							dispatchTargetsSnapshotted = true;

							// When a batch creation callback mutated the world before OnAdd ran, skip observers
							// whose query did not already match the creation state so terms added inside the
							// callback (which already fired their own OnAdd) do not cause duplicate delivery.
							if (desc.targetsPreMutated && obs.plan.exec_kind() == ObserverPlan::ExecKind::DirectQuery &&
									!matches_creation_state(desc, obs, dispatchTargets, pQueryInfo))
								continue;
						}
					}
				}

				if (SharedDispatch::matches_direct_targets(obs, archetype, dispatchTargets, pQueryInfo)) {
					constexpr auto oppositeEvent =
							Event == ObserverEvent::OnAdd ? ObserverEvent::OnDel : ObserverEvent::OnAdd;
					const auto reportedEvent = obs.plan.hasNegativeTerm ? oppositeEvent : Event;
					auto mode = ObserverExecMode::PreMatched;
					if constexpr (Event == ObserverEvent::OnAdd) {
						if (!obs.plan.hasNegativeTerm) {
							if (dispatchMutated) {
								GAIA_ASSERT(desc.targetsPreMutated || dispatchTargetsSnapshotted || dispatchTargets.size() == 1);
								mode = ObserverExecMode::ValidateSnapshottedTargets;
							} else if (dispatchTargets.size() > 1) {
								mode = dispatchTargetsSnapshotted ? ObserverExecMode::PreMatchedSnapshottedRevalidateOnMutation
																									: ObserverExecMode::PreMatchedRevalidateOnMutation;
							}
						}
					}
					SharedDispatch::execute_targets_with_mode(
							world, obs, SharedDispatch::ObserverDispatchDesc{dispatchTargets, reportedEvent, mode});
				}
			}
		}

		inline void ObserverRegistry::DirectDispatcher::on_add(
				ObserverRegistry& registry, World& world, const Archetype& archetype, EntitySpan entsAdded,
				EntitySpan targets) {
			StructuralDispatchDesc desc{registry, world, archetype};
			desc.terms = entsAdded;
			desc.targets = targets;
			dispatch_structural<ObserverEvent::OnAdd>(desc);
		}

		inline void ObserverRegistry::DirectDispatcher::on_add(const StructuralDispatchDesc& desc) {
			dispatch_structural<ObserverEvent::OnAdd>(desc);
		}

		inline void ObserverRegistry::DirectDispatcher::on_del(
				ObserverRegistry& registry, World& world, const Archetype& archetype, EntitySpan entsRemoved,
				EntitySpan targets) {
			StructuralDispatchDesc desc{registry, world, archetype};
			desc.terms = entsRemoved;
			desc.targets = targets;
			dispatch_structural<ObserverEvent::OnDel>(desc);
		}

		inline void ObserverRegistry::DirectDispatcher::on_set(
				ObserverRegistry& registry, World& world, Entity term, EntitySpan targets) {
			if GAIA_UNLIKELY (world.tearing_down())
				return;
			if (targets.empty())
				return;

			// A concrete pair can satisfy observers registered for the exact pair, either
			// wildcard endpoint, or both wildcard endpoints.
			CandidateScope candidateScope(registry);
			auto& relevantObservers = candidateScope.candidates();
			const auto matchStamp = ++registry.m_current_match_stamp;
			SharedDispatch::collect_from_map<false>(
					registry, world, registry.m_observer_map_set, term, matchStamp, relevantObservers);
			if (term.pair()) {
				Entity rel, tgt;
				pair_endpoint_entities(term, rel, tgt);
				SharedDispatch::collect_from_map<false>(
						registry, world, registry.m_observer_map_set, Pair(rel, All), matchStamp, relevantObservers);
				SharedDispatch::collect_from_map<false>(
						registry, world, registry.m_observer_map_set, Pair(All, tgt), matchStamp, relevantObservers);
				SharedDispatch::collect_from_map<false>(
						registry, world, registry.m_observer_map_set, Pair(All, All), matchStamp, relevantObservers);
			}
			// With component inheritance one column can carry the written id, the derived id storing it and the bases
			// that column supplies. A write through any of them is a write of all of them. Every target shares one
			// archetype here, a chunk range or a single entity.
			if (world.on_set_reaches_related(term)) {
				const auto* pEc = world.try_live_record(targets[0]);
				const auto* pBases = pEc != nullptr ? pEc->pArchetype->base_index() : nullptr;
				if (pBases != nullptr) {
					const auto ids = pEc->pArchetype->ids_view();
					auto col = core::get_index(ids, term);
					if (col == BadIndex)
						col = pBases->find(term);
					if (col != BadIndex) {
						if (ids[col] != term)
							SharedDispatch::collect_from_map<false>(
									registry, world, registry.m_observer_map_set, ids[col], matchStamp, relevantObservers);
						GAIA_EACH(pBases->bases) {
							if (pBases->compIdx[i] == col && pBases->bases[i] != term)
								SharedDispatch::collect_from_map<false>(
										registry, world, registry.m_observer_map_set, pBases->bases[i], matchStamp, relevantObservers);
						}
					}
				}
			}
			if (relevantObservers.empty())
				return;

			// OnSet is value based, so every target must still satisfy the complete query.
			// Snapshot targets when dispatching multiple entities or multiple observers because
			// targets may alias live chunk storage.
			Entity singleTargetCopy = EntityBad;
			cnt::darray_ext<Entity, 32> targetSnapshot;
			EntitySpan dispatchTargets = targets;
			if (targets.size() > 1 || relevantObservers.size() > 1) {
				if GAIA_LIKELY (targets.size() == 1) {
					singleTargetCopy = targets[0];
					dispatchTargets = EntitySpan{&singleTargetCopy, 1};
				} else {
					targetSnapshot.reserve((uint32_t)targets.size());
					for (auto entity: targets)
						targetSnapshot.push_back(entity);
					dispatchTargets = EntitySpan{targetSnapshot.data(), targetSnapshot.size()};
				}
			}

			for (auto* pObs: relevantObservers) {
				if (pObs == nullptr)
					continue;

				const auto obsEntity = pObs->entity;
				const auto* pObsEc = world.try_live_record(obsEntity);
				if (pObsEc == nullptr || !world.enabled(*pObsEc))
					continue;

				SharedDispatch::execute_targets_with_mode(
						world, *pObs,
						SharedDispatch::ObserverDispatchDesc{
								dispatchTargets, ObserverEvent::OnSet, ObserverExecMode::ValidateSnapshottedTargets});
			}
		}

		template <bool DiffOnly, typename TObserverMap, typename TObserverList>
		void ObserverRegistry::SharedDispatch::collect_from_map(
				ObserverRegistry& registry, World& world, const TObserverMap& map, Entity term, uint64_t matchStamp,
				TObserverList& out) {
			const auto it = map.find(EntityLookupKey(term));
			if (it == map.end())
				return;

			for (auto observer: it->second) {
				auto* pObs = registry.data_try(observer);
				GAIA_ASSERT(pObs != nullptr);
				if (pObs == nullptr)
					continue;
				// One mutation can find the same observer through several changed terms.
				if (pObs->lastMatchStamp == matchStamp)
					continue;

				const auto* pEc = world.try_live_record(observer);
				if (pEc == nullptr || !world.enabled(*pEc))
					continue;

				if constexpr (DiffOnly) {
					if (!pObs->plan.uses_diff_dispatch())
						continue;
				}

				pObs->lastMatchStamp = matchStamp;
				out.push_back(pObs);
			}
		}

		template <typename TObserverList>
		inline void ObserverRegistry::SharedDispatch::collect_diff_from_list(
				ObserverRegistry& registry, World& world, const cnt::darray<Entity>& observers, uint64_t matchStamp,
				TObserverList& out) {
			for (auto observer: observers) {
				auto* pObs = registry.data_try(observer);
				GAIA_ASSERT(pObs != nullptr);
				if (pObs == nullptr || !pObs->plan.uses_diff_dispatch())
					continue;
				if (pObs->lastMatchStamp == matchStamp)
					continue;

				const auto* pEc = world.try_live_record(observer);
				if (pEc == nullptr || !world.enabled(*pEc))
					continue;

				pObs->lastMatchStamp = matchStamp;
				out.push_back(pObs);
			}
		}

		template <typename TObserverMap>
		bool ObserverRegistry::SharedDispatch::has_pair_relations(World& world, const TObserverMap& map, EntitySpan terms) {
			for (auto term: terms) {
				if (!term.pair())
					continue;

				const auto relation = entity_from_id(world, term.id());
				if (!world.valid(relation))
					continue;

				const auto it = map.find(EntityLookupKey(relation));
				if (it != map.end() && !it->second.empty())
					return true;
			}

			return false;
		}

		template <typename TObserverMap, typename TObserverList>
		void ObserverRegistry::SharedDispatch::collect_for_event_term(
				ObserverRegistry& registry, World& world, const TObserverMap& map, Entity term, uint64_t matchStamp,
				TObserverList& out) {
			if (is_wildcard(term)) {
				collect_from_map<false>(registry, world, map, term, matchStamp, out);
				return;
			}

			const auto* pEc = world.try_fetch_record(term);
			if (pEc == nullptr)
				return;

			if (!is_semantic_is_term(term)) {
				if ((pEc->flags & EntityContainerFlags::IsObserved) == 0)
					return;
			}

			collect_from_map<false>(registry, world, map, term, matchStamp, out);
		}

		template <typename TObserverMap, typename TObserverList>
		void ObserverRegistry::SharedDispatch::collect_for_is_target(
				ObserverRegistry& registry, World& world, const TObserverMap& map, Entity target, uint64_t matchStamp,
				TObserverList& out) {
			collect_from_map<false>(registry, world, map, target, matchStamp, out);
		}

		template <typename Func>
		void ObserverRegistry::SharedDispatch::each_inherited_term(World& world, Entity baseEntity, Func&& func) {
			auto collectTerms = [&](Entity entity) {
				const auto* pEc = world.try_live_record(entity);
				if (pEc == nullptr || pEc->pArchetype == nullptr)
					return;

				const auto* pArchetype = pEc->pArchetype;
				const auto ids = pArchetype->ids_view();
				for (const auto id: ids) {
					if (is_wildcard(id))
						continue;
					if (id.pair() && id.id() == Is.id())
						continue;
					if (!world.id_uses_inherit_policy(id))
						continue;

					func(id);
				}

				if (const auto* pBases = pArchetype->base_index(); pBases != nullptr) {
					GAIA_EACH(pBases->bases) {
						const auto baseId = pBases->bases[i];
						const auto derivedId = ids[pBases->compIdx[i]];
						if (world.id_uses_inherit_policy(baseId) || world.id_uses_inherit_policy(derivedId))
							func(baseId);
					}
				}

				if (!world.m_sparseComponentsByComp.empty()) {
					for (const auto& [compKey, store]: world.m_sparseComponentsByComp) {
						const auto comp = compKey.entity();
						if (!world.component_is_non_fragmenting(comp) || !world.id_uses_inherit_policy(comp))
							continue;
						if (store.func_has(store.pStore, entity))
							func(comp);
					}
				}

				if (!world.m_nonFragmentingRelationsByRel.empty()) {
					for (const auto& [relKey, store]: world.m_nonFragmentingRelationsByRel) {
						const auto rel = relKey.entity();
						const auto tgt = store.target(entity);
						if (tgt == EntityBad)
							continue;
						const auto pair = Pair(rel, tgt);
						if (world.id_uses_inherit_policy(pair))
							func(pair);
					}
				}
			};

			collectTerms(baseEntity);
			for (const auto inheritedBase: world.as_targets_trav_cache(baseEntity))
				collectTerms(inheritedBase);
		}

		template <typename TObserverMap>
		bool
		ObserverRegistry::SharedDispatch::has_semantic_is_terms(World& world, const TObserverMap& map, EntitySpan terms) {
			for (auto term: terms) {
				if (!is_semantic_is_term(term))
					continue;

				const auto target = world.get(term.gen());
				if (!world.valid(target))
					continue;

				if (map.find(EntityLookupKey(target)) != map.end())
					return true;

				for (auto inheritedTarget: world.as_targets_trav_cache(target)) {
					if (map.find(EntityLookupKey(inheritedTarget)) != map.end())
						return true;
				}
			}

			return false;
		}

		template <typename TObserverMap>
		bool
		ObserverRegistry::SharedDispatch::has_inherited_terms(World& world, const TObserverMap& map, EntitySpan terms) {
			for (auto term: terms) {
				if (!is_semantic_is_term(term))
					continue;

				const auto target = world.get(term.gen());
				if (!world.valid(target))
					continue;

				bool found = false;
				each_inherited_term(world, target, [&](Entity inheritedId) {
					if (found)
						return;
					const auto it = map.find(EntityLookupKey(inheritedId));
					found = it != map.end() && !it->second.empty();
				});

				if (found)
					return true;
			}

			return false;
		}

		template <typename TObserverMap, typename TObserverList>
		void ObserverRegistry::SharedDispatch::collect_for_inherited_terms(
				ObserverRegistry& registry, World& world, const TObserverMap& map, Entity baseEntity, uint64_t matchStamp,
				TObserverList& out) {
			each_inherited_term(world, baseEntity, [&](Entity inheritedId) {
				collect_for_event_term(registry, world, map, inheritedId, matchStamp, out);
			});
		}

		inline void ObserverRegistry::SharedDispatch::execute_targets(
				World& world, ObserverRuntimeData& obs, EntitySpan targets, ObserverEvent event) {
			execute_targets_with_mode(world, obs, ObserverDispatchDesc{targets, event, ObserverExecMode::PreMatched});
		}

		inline void ObserverRegistry::SharedDispatch::execute_targets_with_mode(
				World& world, ObserverRuntimeData& obs, ObserverDispatchDesc desc) {
			if (desc.targets.empty())
				return;

			Iter it;
			it.set_world(&world);
			it.set_group_id(0);
			it.set_comp_indices(0);
			obs.exec_with_mode(it, desc.targets, desc.event, desc.mode);
		}

		inline bool ObserverRegistry::SharedDispatch::obs_uses_semantic_is_or_inherit(
				const World& world, const ObserverRuntimeData& obs) {
			GAIA_FOR((uint32_t)obs.plan.termCount) {
				const auto term = obs.queryTermIds[i];
				const auto matchKind = obs.queryTermMatchKinds[i];
				if (is_semantic_is_term(term, matchKind) || term_may_inherit(world, term, matchKind))
					return true;
			}
			return false;
		}

		inline bool ObserverRegistry::SharedDispatch::entity_has_term_without_ids(
				const World& world, Entity entity, const TermMatchDesc& desc, EntitySpan excludedIds) {
			const auto* pEc = world.try_fetch_record(entity);
			if (pEc == nullptr || pEc->pArchetype == nullptr)
				return false;

			const auto* pArchetype = pEc->pArchetype;
			const auto archIds = pArchetype->ids_view();

			if (is_semantic_is_term(desc.term, desc.matchKind)) {
				const auto targetBase = world.try_get(desc.term.gen());
				if (targetBase == EntityBad)
					return false;
				if (desc.matchKind == QueryMatchKind::Semantic && entity == targetBase)
					return true;

				for (const auto id: archIds) {
					if (!is_semantic_is_term(id) || core::has(excludedIds, id))
						continue;
					const auto other = world.try_get(id.gen());
					if (other != EntityBad && (other == targetBase || world.is(other, targetBase)))
						return true;
				}
				return false;
			}

			if (!core::has(excludedIds, desc.term)) {
				if (pArchetype->has_stored(desc.term))
					return true;
				if (const auto* pBases = pArchetype->base_index(); pBases != nullptr) {
					const auto col = pBases->find(desc.term);
					if (col != BadIndex && !core::has(excludedIds, archIds[col]))
						return true;
				}
				if (world.has_direct_sparse_component_inter(entity, desc.term))
					return true;
				if (desc.term.pair() && world.has_direct(entity, desc.term))
					return true;
			}

			if (!term_may_inherit(world, desc.term, desc.matchKind))
				return false;

			const bool inheritedPolicy = world.id_uses_inherit_policy(desc.term);
			for (const auto id: archIds) {
				if (!is_semantic_is_term(id) || core::has(excludedIds, id))
					continue;
				const auto other = world.try_get(id.gen());
				if (other == EntityBad)
					continue;
				if (inheritedPolicy) {
					if (world.has_inter(other, desc.term, true))
						return true;
				} else {
					const auto* pOtherEc = world.try_live_record(other);
					if (pOtherEc != nullptr && pOtherEc->pArchetype != nullptr &&
							world.archetype_lends_through_derived(*pOtherEc->pArchetype, desc.term))
						return true;
					if (world.inherited_id_owner_through_derived(other, desc.term) != EntityBad)
						return true;
				}
			}

			return false;
		}

		inline void ObserverRegistry::SharedDispatch::filter_direct_is_targets(
				const DirectIsFilterInput& input, EntitySpan targets, cnt::darray_ext<Entity, 32>& outTargets) {
			outTargets.clear();
			const auto termCnt = (uint32_t)input.obs.plan.termCount;
			for (const auto entity: targets) {
				bool transitioned = false;
				GAIA_FOR(termCnt) {
					const auto op = input.obs.queryTermOps[i];
					if (op == QueryOpKind::Any)
						continue;

					const auto term = input.obs.queryTermIds[i];
					const auto matchKind = input.obs.queryTermMatchKinds[i];
					if (is_semantic_is_term(term, matchKind) || term_may_inherit(input.world, term, matchKind)) {
						if (!entity_has_term_without_ids(input.world, entity, {term, matchKind}, input.excludedIds)) {
							transitioned = true;
							break;
						}
					} else if (core::has(input.excludedIds, term)) {
						transitioned = true;
						break;
					}
				}

				if (transitioned)
					outTargets.push_back(entity);
			}
		}

		inline bool ObserverRegistry::SharedDispatch::matches_direct_targets(
				ObserverRuntimeData& obs, const Archetype& archetype, EntitySpan targets, QueryInfo* pQueryInfo) {
			switch (obs.plan.exec_kind()) {
				case ObserverPlan::ExecKind::DirectFast:
					if (obs.plan.is_fast_positive() || obs.plan.is_fast_negative())
						return true;
					break;
				case ObserverPlan::ExecKind::DirectQuery:
					break;
				case ObserverPlan::ExecKind::DiffLocal:
				case ObserverPlan::ExecKind::DiffPropagated:
				case ObserverPlan::ExecKind::DiffFallback:
					return false;
			}

			auto& queryInfo = pQueryInfo != nullptr ? *pQueryInfo : obs.query.fetch();
			return obs.query.matches_any(queryInfo, archetype, targets);
		}

		inline bool ObserverRegistry::can_mark_term_observed(World& world, Entity term) {
			if (!term.pair())
				return world.valid(term);

			// A wildcard pair is a search pattern, not a concrete record owned by the world.
			if (is_wildcard(term))
				return false;

			const auto* pPair = world.m_recs.pair_record_find(term);
			return pPair != nullptr && world.valid(*pPair, term);
		}

		inline bool ObserverRegistry::is_semantic_is_term(Entity term, QueryMatchKind matchKind) {
			return matchKind != QueryMatchKind::Direct && term.pair() && term.id() == Is.id() && !is_wildcard(term.gen());
		}

		inline bool ObserverRegistry::term_may_inherit(const World& world, Entity term, QueryMatchKind matchKind) {
			if (term == EntityBad || term == All || matchKind == QueryMatchKind::Direct)
				return false;
			return world.id_may_inherit(term) || world.term_wildcard_may_inherit(term);
		}

		inline void ObserverRegistry::mark_term_observed(World& world, Entity term, bool observed) {
			auto& ec = world.fetch(term);
			const bool wasObserved = (ec.flags & EntityContainerFlags::IsObserved) != 0;
			if (wasObserved == observed)
				return;

			if (observed)
				ec.flags |= EntityContainerFlags::IsObserved;
			else
				ec.flags &= (EntityContainerFlagsType)(~(EntityContainerFlagsType)EntityContainerFlags::IsObserved);

			// Archetypes keep a counter so mutation dispatch can reject unobserved changes
			// without searching the registry. Keep every archetype containing this term in sync.
			const auto it = world.m_entityToArchetypeMap.find(EntityLookupKey(term));
			if (it == world.m_entityToArchetypeMap.end())
				return;

			for (const auto& record: it->second) {
				auto* pArchetype = record.pArchetype;
				if (observed)
					pArchetype->observed_terms_inc();
				else
					pArchetype->observed_terms_dec();
			}
		}

		inline void
		ObserverRegistry::remove_observer_indices(World& world, Entity observer, ObserverRuntimeData& obsData) {
			bool touchedSetMap = false;

			auto remove_from_bucket = [&](auto& map, Entity key, bool isDirectMap, bool isSetMap) {
				auto it = map.find(EntityLookupKey(key));
				if (it == map.end())
					return;

				auto& observers = it->second;
				remove_observer_from_list(observers, observer);
				if (!observers.empty())
					return;

				map.erase(it);
				if (isSetMap)
					touchedSetMap = true;
				if (isDirectMap && can_mark_term_observed(world, key) && !has_observers_for_term(key))
					mark_term_observed(world, key, false);
			};

			for (const auto& entry: obsData.indexEntries) {
				switch (entry.kind) {
					case ObserverIndexKind::Add:
						remove_from_bucket(m_observer_map_add, entry.key, true, false);
						break;
					case ObserverIndexKind::Del:
						remove_from_bucket(m_observer_map_del, entry.key, true, false);
						break;
					case ObserverIndexKind::Set:
						remove_from_bucket(m_observer_map_set, entry.key, true, true);
						break;
					case ObserverIndexKind::AddIs:
						remove_from_bucket(m_observer_map_add_is, entry.key, false, false);
						break;
					case ObserverIndexKind::DelIs:
						remove_from_bucket(m_observer_map_del_is, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffAddDirect:
						remove_from_bucket(m_diff_index_add.direct, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffAddSourceTerm:
						remove_from_bucket(m_diff_index_add.sourceTerm, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffAddTraversalRelation:
						remove_from_bucket(m_diff_index_add.traversalRelation, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffAddPairRelation:
						remove_from_bucket(m_diff_index_add.pairRelation, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffAddPairTarget:
						remove_from_bucket(m_diff_index_add.pairTarget, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffDelDirect:
						remove_from_bucket(m_diff_index_del.direct, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffDelSourceTerm:
						remove_from_bucket(m_diff_index_del.sourceTerm, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffDelTraversalRelation:
						remove_from_bucket(m_diff_index_del.traversalRelation, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffDelPairRelation:
						remove_from_bucket(m_diff_index_del.pairRelation, entry.key, false, false);
						break;
					case ObserverIndexKind::DiffDelPairTarget:
						remove_from_bucket(m_diff_index_del.pairTarget, entry.key, false, false);
						break;
				}
			}

			if (touchedSetMap)
				m_hasOnSetObservers = !m_observer_map_set.empty();

			if ((obsData.diffListMask & ObserverRuntimeData::DiffListAddAll) != 0)
				remove_observer_from_list(m_diff_index_add.all, observer);
			if ((obsData.diffListMask & ObserverRuntimeData::DiffListAddGlobal) != 0)
				remove_observer_from_list(m_diff_index_add.global, observer);
			if ((obsData.diffListMask & ObserverRuntimeData::DiffListDelAll) != 0)
				remove_observer_from_list(m_diff_index_del.all, observer);
			if ((obsData.diffListMask & ObserverRuntimeData::DiffListDelGlobal) != 0)
				remove_observer_from_list(m_diff_index_del.global, observer);

			obsData.indexEntries.clear();
			obsData.diffListMask = 0;
		}

		inline void ObserverRegistry::collect_traversal_descendants(
				World& world, Entity relation, Entity root, QueryTravKind travKind, uint8_t travDepth, uint64_t visitStamp,
				cnt::darray<Entity>& outTargets) {
			cnt::set<EntityLookupKey> visitedPairs;
			auto try_mark_visited = [&](Entity entity) {
				if (entity.pair())
					return visitedPairs.insert(EntityLookupKey(entity)).second;
				return world.try_mark_entity_visited(entity, visitStamp);
			};

			// Self is a query choice independent of walking the relation.
			if (query_trav_has(travKind, QueryTravKind::Self)) {
				if (try_mark_visited(root))
					outTargets.push_back(root);
			}

			if (!query_trav_has(travKind, QueryTravKind::Up))
				return;

			// Use the world's cached breadth-first traversal for the common unlimited path.
			if (travDepth == QueryTermOptions::TravDepthUnlimited && !query_trav_has(travKind, QueryTravKind::Down)) {
				world.sources_bfs(relation, root, [&](Entity source) {
					if (try_mark_visited(source))
						outTargets.push_back(source);
				});
				return;
			}

			if (travDepth == 1) {
				world.sources(relation, root, [&](Entity source) {
					if (try_mark_visited(source))
						outTargets.push_back(source);
				});
				return;
			}

			// Limited-depth traversal keeps the current depth beside each queued entity.
			cnt::darray_ext<Entity, 32> queue;
			cnt::darray_ext<uint8_t, 32> depths;
			queue.push_back(root);
			depths.push_back(0);

			for (uint32_t i = 0; i < queue.size(); ++i) {
				const auto curr = queue[i];
				const auto currDepth = depths[i];
				if (travDepth != QueryTermOptions::TravDepthUnlimited && currDepth >= travDepth)
					continue;

				world.sources(relation, curr, [&](Entity source) {
					if (!try_mark_visited(source))
						return;

					outTargets.push_back(source);
					queue.push_back(source);
					depths.push_back((uint8_t)(currDepth + 1));
				});
			}
		}

		inline ObserverRegistry::PropagatedTargetCacheEntry& ObserverRegistry::ensure_propagated_targets_cached(
				ObserverRegistry& registry, World& world, const ObserverRuntimeData& obs, Entity changedSource) {
			const PropagatedTargetCacheKey key{
					obs.plan.diff.bindingRelation, obs.plan.diff.traversalRelation, changedSource, obs.plan.diff.travKind,
					obs.plan.diff.travDepth};

			auto& entry = registry.m_propagated_target_cache[key];
			const auto bindingRelationVersion = world.rel_version(obs.plan.diff.bindingRelation);
			const auto traversalRelationVersion = world.rel_version(obs.plan.diff.traversalRelation);
			// Relation versions let this cache survive unrelated world mutations.
			const bool cacheValid = entry.initialized && entry.bindingRelationVersion == bindingRelationVersion &&
															entry.traversalRelationVersion == traversalRelationVersion;

			if (!cacheValid) {
				entry.bindingRelationVersion = bindingRelationVersion;
				entry.traversalRelationVersion = traversalRelationVersion;
				entry.initialized = true;
				entry.targets.clear();

				// First find the binding targets reachable from the changed source. Then find
				// entities whose binding relation points at any of those targets.
				const auto visitStamp = world.next_entity_visit_stamp();
				cnt::darray<Entity> bindingTargets;
				collect_traversal_descendants(
						world, obs.plan.diff.traversalRelation, changedSource, obs.plan.diff.travKind, obs.plan.diff.travDepth,
						visitStamp, bindingTargets);
				for (auto bindingTarget: bindingTargets) {
					world.sources(obs.plan.diff.bindingRelation, bindingTarget, [&](Entity source) {
						entry.targets.push_back(source);
					});
				}

				DiffDispatcher::normalize_targets(entry.targets);
			}

			return entry;
		}

		inline void ObserverRegistry::collect_propagated_targets_cached(
				ObserverRegistry& registry, World& world, const ObserverRuntimeData& obs, Entity changedSource,
				uint64_t visitStamp, cnt::set<EntityLookupKey>& visitedPairs, cnt::darray<Entity>& outTargets) {
			auto& entry = ensure_propagated_targets_cached(registry, world, obs, changedSource);

			for (auto source: entry.targets) {
				const bool isNew = source.pair() ? visitedPairs.insert(EntityLookupKey(source)).second
																				 : world.try_mark_entity_visited(source, visitStamp);
				if (isNew)
					outTargets.push_back(source);
			}
		}

		inline void ObserverRegistry::add_propagated_targets_cached(
				ObserverRegistry& registry, World& world, const ObserverRuntimeData& obs, Entity changedSource,
				cnt::darray<Entity>& outTargets) {
			auto& entry = ensure_propagated_targets_cached(registry, world, obs, changedSource);

			for (auto source: entry.targets)
				outTargets.push_back(source);
		}

		inline bool ObserverRegistry::collect_source_traversal_diff_targets(
				ObserverRegistry& registry, World& world, ObserverRuntimeData& obs, EntitySpan changedTerms,
				EntitySpan changedSources, cnt::darray<Entity>& outTargets) {
			if (changedSources.empty())
				return false;
			if (!obs.plan.uses_propagated_diff_targets())
				return false;
			if (obs.plan.diff.bindingRelation == EntityBad || obs.plan.diff.traversalRelation == EntityBad ||
					obs.plan.diff.traversalTriggerTermCount == 0)
				return false;

			// A source change matters only when it touches the source entity itself, the
			// traversal relation, or a term recorded as a traversal trigger by the plan.
			bool termTriggered = false;
			for (auto changedTerm: changedTerms) {
				for (auto changedSource: changedSources) {
					if (!changedTerm.pair() && changedTerm == changedSource) {
						termTriggered = true;
						break;
					}
				}
				if (termTriggered)
					break;

				if (changedTerm.pair() && entity_from_id(world, changedTerm.id()) == obs.plan.diff.traversalRelation) {
					termTriggered = true;
					break;
				}

				GAIA_FOR(obs.plan.diff.traversalTriggerTermCount) {
					if (obs.plan.diff.traversalTriggerTerms[i] == changedTerm) {
						termTriggered = true;
						break;
					}
				}

				if (termTriggered)
					break;
			}
			if (!termTriggered)
				return false;

			// One source needs no cross-source duplicate tracking. Multiple sources share
			// a visit stamp so the same bound entity is returned only once.
			if (changedSources.size() == 1) {
				add_propagated_targets_cached(registry, world, obs, changedSources[0], outTargets);
				return true;
			}

			const auto visitStamp = world.next_entity_visit_stamp();
			cnt::set<EntityLookupKey> visitedPairs;
			for (auto changedSource: changedSources)
				collect_propagated_targets_cached(registry, world, obs, changedSource, visitStamp, visitedPairs, outTargets);

			return true;
		}

		inline bool ObserverRegistry::collect_diff_targets_for_observer(
				ObserverRegistry& registry, World& world, ObserverRuntimeData& obs, EntitySpan changedTerms,
				EntitySpan changedTargets, cnt::darray<Entity>& outTargets) {
			switch (obs.plan.exec_kind()) {
				case ObserverPlan::ExecKind::DiffLocal:
					DiffDispatcher::add_valid_targets(world, outTargets, changedTargets);
					return true;
				case ObserverPlan::ExecKind::DiffPropagated:
					return collect_source_traversal_diff_targets(registry, world, obs, changedTerms, changedTargets, outTargets);
				case ObserverPlan::ExecKind::DiffFallback:
					return false;
				case ObserverPlan::ExecKind::DirectQuery:
				case ObserverPlan::ExecKind::DirectFast:
					return false;
			}

			return false;
		}

		inline bool ObserverRegistry::observer_uses_changed_traversal_relation(
				World& world, const ObserverRuntimeData& obs, EntitySpan changedTerms) {
			if (obs.plan.diff.traversalRelationCount == 0 || changedTerms.empty())
				return false;

			for (auto changedTerm: changedTerms) {
				if (!changedTerm.pair())
					continue;

				const auto relation = entity_from_id(world, changedTerm.id());
				if (!world.valid(relation))
					continue;

				GAIA_FOR(obs.plan.diff.traversalRelationCount) {
					if (obs.plan.diff.traversalRelations[i] == relation)
						return true;
				}
			}

			return false;
		}

		inline void ObserverRegistry::add_diff_observer_term(
				World& world, Entity observer, QueryOpKind op, Entity term, const QueryTermOptions& options) {
			GAIA_ASSERT(world.valid(observer));

			const auto* pEc = world.try_live_record(observer);
			if (pEc == nullptr)
				return;

			const auto& ec = *pEc;
			const auto compIdx = ec.pChunk->comp_idx(Observer);
			const auto& obs = *reinterpret_cast<const Observer_*>(ec.pChunk->comp_ptr(compIdx, ec.row));

			if (!obs.monitorsQuery) {
				switch (obs.event) {
					case ObserverEvent::OnAdd:
					case ObserverEvent::OnDel:
						break;
					case ObserverEvent::OnSet:
					case ObserverEvent::None:
						return;
				}
			}

			auto* pObsData = data_try(observer);
			GAIA_ASSERT(pObsData != nullptr);
			if (pObsData == nullptr)
				return;

			const auto register_index = [&](DiffObserverIndex& index, bool isAddIndex) {
				const auto directKind = isAddIndex ? ObserverIndexKind::DiffAddDirect : ObserverIndexKind::DiffDelDirect;
				const auto sourceTermKind =
						isAddIndex ? ObserverIndexKind::DiffAddSourceTerm : ObserverIndexKind::DiffDelSourceTerm;
				const auto travRelKind =
						isAddIndex ? ObserverIndexKind::DiffAddTraversalRelation : ObserverIndexKind::DiffDelTraversalRelation;
				const auto pairRelKind =
						isAddIndex ? ObserverIndexKind::DiffAddPairRelation : ObserverIndexKind::DiffDelPairRelation;
				const auto pairTgtKind =
						isAddIndex ? ObserverIndexKind::DiffAddPairTarget : ObserverIndexKind::DiffDelPairTarget;

				// Every diff observer remains available through the complete list for mutation
				// paths that cannot provide precise changed terms.
				add_observer_to_list(index.all, observer);
				pObsData->diffListMask |=
						isAddIndex ? ObserverRuntimeData::DiffListAddAll : ObserverRuntimeData::DiffListDelAll;

				bool registered = false;

				// Add every index key that can identify this dependency. Registration is
				// unique because one term may describe the same dependency in several ways.
				if (term != EntityBad && term != All) {
					add_observer_to_map_unique(index.direct, term, observer);
					pObsData->record_index_entry(term, directKind);
					registered = true;
				}

				if (term != EntityBad && term != All && options.entSrc != EntityBad) {
					add_observer_to_map_unique(index.sourceTerm, term, observer);
					pObsData->record_index_entry(term, sourceTermKind);
					registered = true;
				}

				if (is_semantic_is_term(term, options.matchKind)) {
					add_observer_to_map_unique(index.traversalRelation, Is, observer);
					pObsData->record_index_entry(Is, travRelKind);
					registered = true;
				} else if (term_may_inherit(world, term, options.matchKind)) {
					add_observer_to_map_unique(index.sourceTerm, term, observer);
					pObsData->record_index_entry(term, sourceTermKind);
					add_observer_to_map_unique(index.traversalRelation, Is, observer);
					pObsData->record_index_entry(Is, travRelKind);
					registered = true;
				}

				if (options.entTrav != EntityBad) {
					if (term != EntityBad && term != All) {
						add_observer_to_map_unique(index.sourceTerm, term, observer);
						pObsData->record_index_entry(term, sourceTermKind);
					}
					add_observer_to_map_unique(index.traversalRelation, options.entTrav, observer);
					pObsData->record_index_entry(options.entTrav, travRelKind);
					registered = true;
				}

				if (term.pair()) {
					const bool relDynamic = is_dynamic_pair_endpoint(term.id());
					const bool tgtDynamic = is_dynamic_pair_endpoint(term.gen());

					if (relDynamic && !tgtDynamic) {
						const auto pairTgt = world.get(term.gen());
						add_observer_to_map_unique(index.pairTarget, pairTgt, observer);
						pObsData->record_index_entry(pairTgt, pairTgtKind);
						registered = true;
					}

					if (tgtDynamic && !relDynamic) {
						const auto pairRel = entity_from_id(world, term.id());
						add_observer_to_map_unique(index.pairRelation, pairRel, observer);
						pObsData->record_index_entry(pairRel, pairRelKind);
						registered = true;
					}
				}

				// Fully dynamic terms cannot be found from a concrete changed term alone.
				if (!registered || is_observer_term_globally_dynamic(term)) {
					add_observer_to_list(index.global, observer);
					pObsData->diffListMask |=
							isAddIndex ? ObserverRuntimeData::DiffListAddGlobal : ObserverRuntimeData::DiffListDelGlobal;
				}
			};

			if (obs.monitorsQuery) {
				// Whole-query membership can change in either direction for every term,
				// including negative terms, so monitors listen to both mutation indexes.
				register_index(m_diff_index_add, true);
				register_index(m_diff_index_del, false);
			} else {
				const auto event = structural_event(obs.event, op);
				register_index(diff_index(event), event == ObserverEvent::OnAdd);
			}
		}

		inline ObserverRegistry::DiffDispatchCtx
		ObserverRegistry::prepare_diff(World& world, ObserverEvent event, EntitySpan terms, EntitySpan targetEntities) {
			if GAIA_UNLIKELY (world.tearing_down())
				return {};
			return DiffDispatcher::prepare(*this, world, event, terms, targetEntities);
		}

		inline ObserverRegistry::DiffDispatchCtx ObserverRegistry::prepare_diff_add_new(World& world, EntitySpan terms) {
			if GAIA_UNLIKELY (world.tearing_down())
				return {};
			return DiffDispatcher::prepare_add_new(*this, world, terms);
		}

		inline void ObserverRegistry::add_diff_targets(World& world, DiffDispatchCtx& ctx, EntitySpan targets) {
			DiffDispatcher::add_targets(world, ctx, targets);
		}

		inline void ObserverRegistry::finish_diff(World& world, DiffDispatchCtx&& ctx) {
			if GAIA_UNLIKELY (world.tearing_down())
				return;
			DispatchScope dispatchScope(*this);
			DiffDispatcher::finish(world, GAIA_MOV(ctx));
		}

		inline void ObserverRegistry::try_mark_term_observed(World& world, Entity term) {
			if (!has_on_add_observers() && !has_on_del_observers() && !m_hasOnSetObservers)
				return;
			if (!can_mark_term_observed(world, term))
				return;
			if (!has_observers_for_term(term))
				return;

			const auto* pEc = world.try_fetch_record(term);
			if (pEc == nullptr || (pEc->flags & EntityContainerFlags::IsObserved) != 0)
				return;

			mark_term_observed(world, term, true);
		}

		inline void
		ObserverRegistry::add(World& world, Entity term, Entity observer, QueryOpKind op, QueryMatchKind matchKind) {
			GAIA_ASSERT(!observer.pair());
			GAIA_ASSERT(world.valid(observer));
			// A concrete pair is valid only after the world has created its pair record.
			// Observers may register pair terms before that happens, so only plain terms
			// must already be valid here.
			GAIA_ASSERT(term.pair() || world.valid(term));

			// Mark the term only when the first observer is attached. Archetypes use this
			// state to skip registry work for terms that nobody observes.
			const auto wasObserved = has_observers_for_term(term);
			const auto canMarkObserved = can_mark_term_observed(world, term);

			const auto* pEc = world.try_live_record(observer);
			if (pEc == nullptr)
				return;

			auto* pObsData = data_try(observer);
			GAIA_ASSERT(pObsData != nullptr);
			if (pObsData == nullptr)
				return;

			const auto compIdx = pEc->pChunk->comp_idx(Observer);
			const auto& obs = *reinterpret_cast<const Observer_*>(pEc->pChunk->comp_ptr(compIdx, pEc->row));
			if (obs.monitorsQuery) {
				add_observer_to_map(m_observer_map_add, term, observer);
				pObsData->record_index_entry(term, ObserverIndexKind::Add);
				add_observer_to_map(m_observer_map_del, term, observer);
				pObsData->record_index_entry(term, ObserverIndexKind::Del);
				if (is_semantic_is_term(term, matchKind)) {
					const auto target = world.get(term.gen());
					add_observer_to_map(m_observer_map_add_is, target, observer);
					pObsData->record_index_entry(target, ObserverIndexKind::AddIs);
					add_observer_to_map(m_observer_map_del_is, target, observer);
					pObsData->record_index_entry(target, ObserverIndexKind::DelIs);
				}
			} else
				switch (structural_event(obs.event, op)) {
					case ObserverEvent::OnAdd:
						add_observer_to_map(m_observer_map_add, term, observer);
						pObsData->record_index_entry(term, ObserverIndexKind::Add);
						if (is_semantic_is_term(term, matchKind)) {
							const auto target = world.get(term.gen());
							add_observer_to_map(m_observer_map_add_is, target, observer);
							pObsData->record_index_entry(target, ObserverIndexKind::AddIs);
						}
						break;
					case ObserverEvent::OnDel:
						add_observer_to_map(m_observer_map_del, term, observer);
						pObsData->record_index_entry(term, ObserverIndexKind::Del);
						if (is_semantic_is_term(term, matchKind)) {
							const auto target = world.get(term.gen());
							add_observer_to_map(m_observer_map_del_is, target, observer);
							pObsData->record_index_entry(target, ObserverIndexKind::DelIs);
						}
						break;
					case ObserverEvent::OnSet:
						add_observer_to_map(m_observer_map_set, term, observer);
						pObsData->record_index_entry(term, ObserverIndexKind::Set);
						m_hasOnSetObservers = true;
						break;
					case ObserverEvent::None:
						break;
				}
			if (!wasObserved && canMarkObserved)
				mark_term_observed(world, term, true);
		}

		inline void ObserverRegistry::del(World& world, Entity term) {
			GAIA_ASSERT(world.valid(term));
			if (m_observer_data.empty())
				return;

			// First remove entries keyed directly by this entity. When term is an observer
			// entity, its runtime data tells us whether the broader indexes must be scanned.
			const auto termKey = EntityLookupKey(term);
			Entity erasedData = EntityBad;
			const auto itData = m_observer_data.find(termKey);
			if (itData != m_observer_data.end()) {
				erasedData = itData->second;
				m_observer_data.erase(itData);
			}
			const auto erasedOnAdd = m_observer_map_add.erase(termKey);
			const auto erasedOnDel = m_observer_map_del.erase(termKey);
			const auto erasedOnSet = m_observer_map_set.erase(termKey);
			if (erasedOnSet != 0)
				m_hasOnSetObservers = !m_observer_map_set.empty();
			m_observer_map_add_is.erase(termKey);
			m_observer_map_del_is.erase(termKey);
			if (is_semantic_is_term(term)) {
				const auto isKey = EntityLookupKey(world.get(term.gen()));
				m_observer_map_add_is.erase(isKey);
				m_observer_map_del_is.erase(isKey);
			}
			auto erase_term_from_diff_index = [&](DiffObserverIndex& index) {
				index.direct.erase(termKey);
				index.sourceTerm.erase(termKey);
				index.traversalRelation.erase(termKey);
				index.pairRelation.erase(termKey);
				index.pairTarget.erase(termKey);
			};
			erase_term_from_diff_index(m_diff_index_add);
			erase_term_from_diff_index(m_diff_index_del);
			if ((erasedOnAdd != 0 || erasedOnDel != 0 || erasedOnSet != 0) && can_mark_term_observed(world, term))
				mark_term_observed(world, term, false);

			if (erasedData == EntityBad)
				return;

			// The observer may appear under several query dependencies. Remove every
			// occurrence in O(K) and clear observed flags when the last registration disappears.
			remove_observer_indices(world, term, m_observer_runtime_slots[erasedData.id()].runtime);
			retire_observer_data(erasedData);
		}

		inline void
		ObserverRegistry::on_add(World& world, const Archetype& archetype, EntitySpan entsAdded, EntitySpan targets) {
			DispatchScope dispatchScope(*this);
			DirectDispatcher::on_add(*this, world, archetype, entsAdded, targets);
		}

		inline void ObserverRegistry::on_add(const DirectOnAddDesc& desc) {
			DispatchScope dispatchScope(*this);
			DirectDispatcher::StructuralDispatchDesc dispatchDesc{*this, desc.world, desc.archetype};
			dispatchDesc.terms = desc.entsAdded;
			dispatchDesc.targets = desc.targets;
			dispatchDesc.targetsPreMutated = desc.targetsPreMutated;
			dispatchDesc.termsAreCompleteCreationSet = desc.termsAreCompleteCreationSet;
			dispatchDesc.extraCreationTerms = desc.extraCreationTerms;
			DirectDispatcher::on_add(dispatchDesc);
		}

		inline void
		ObserverRegistry::on_del(World& world, const Archetype& archetype, EntitySpan entsRemoved, EntitySpan targets) {
			DispatchScope dispatchScope(*this);
			DirectDispatcher::on_del(*this, world, archetype, entsRemoved, targets);
		}

		inline void ObserverRegistry::on_set(World& world, Entity term, EntitySpan targets) {
			DispatchScope dispatchScope(*this);
			DirectDispatcher::on_set(*this, world, term, targets);
		}
	} // namespace ecs
} // namespace gaia
#endif
