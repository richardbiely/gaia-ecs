#pragma once
#include "gaia/config/config.h"

#if GAIA_SYSTEMS_ENABLED
namespace gaia {
	namespace ecs {
		namespace detail {
			//! Returns whether \a lhs entity id sorts before \a rhs entity id.
			//! \param lhs First entity.
			//! \param rhs Second entity.
			//! \return True when \a lhs has a smaller id/generation tuple.
			GAIA_NODISCARD inline bool entity_schedule_less(Entity lhs, Entity rhs) {
				if (lhs.id() != rhs.id())
					return lhs.id() < rhs.id();
				return lhs.gen() < rhs.gen();
			}

			//! Returns whether \a stack already contains \a entity.
			//! \param stack Current dependency traversal stack.
			//! \param entity Entity to find.
			//! \return True when \a entity is already being visited.
			GAIA_NODISCARD inline bool system_schedule_stack_contains(const cnt::darray<Entity>& stack, Entity entity) {
				for (auto item: stack) {
					if (item == entity)
						return true;
				}
				return false;
			}

			//! Context passed to memoized DependsOn depth calculation.
			struct SystemDepDepthCtx {
				//! World containing queried entities.
				World* pWorld = nullptr;
				//! Target ignored during traversal (usually the system's phase marker).
				Entity skipTarget = EntityBad;
				//! Active DFS stack guarding cycles.
				cnt::darray<Entity>* pStack = nullptr;
				//! Memoization table storing verified acyclic depths.
				cnt::map<SystemDepDepthKey, uint32_t>* pMemo = nullptr;
			};

			//! Computes a cycle-safe, memoized DependsOn depth for one scheduling key.
			//! \param ctx World, skip target, active stack, and memoization table.
			//! \param entity Entity whose DependsOn targets are inspected.
			//! \param outHitCycle Set to true if traversal encountered a cycle below \a entity.
			//! \return Longest target chain reachable from \a entity, or zero when a cycle is hit.
			GAIA_NODISCARD inline uint32_t
			system_schedule_dep_depth(SystemDepDepthCtx& ctx, Entity entity, bool& outHitCycle) {
				if (entity == EntityBad)
					return 0;

				auto& stack = *ctx.pStack;
				if (system_schedule_stack_contains(stack, entity)) {
					outHitCycle = true;
					return 0;
				}

				const SystemDepDepthKey key(entity, ctx.skipTarget);
				const auto itMemo = ctx.pMemo->find(key);
				if (itMemo != ctx.pMemo->end())
					return itMemo->second;

				stack.push_back(entity);
				uint32_t depth = 0;
				bool localHitCycle = false;
				ctx.pWorld->targets(entity, DependsOn, [&](Entity target) {
					if (target == ctx.skipTarget)
						return;
					bool childHitCycle = false;
					const auto targetDepth = system_schedule_dep_depth(ctx, target, childHitCycle) + 1;
					if (childHitCycle)
						localHitCycle = true;
					if (targetDepth > depth)
						depth = targetDepth;
				});
				stack.pop_back();

				if (localHitCycle)
					outHitCycle = true;
				else
					ctx.pMemo->emplace(key, depth);

				return depth;
			}

			//! Returns the phase assigned to \a systemEntity, if any.
			//! \param world World containing \a systemEntity.
			//! \param systemEntity System entity to inspect.
			//! \return Phase entity or EntityBad when the system has no phase assignment.
			GAIA_NODISCARD inline Entity system_phase(World& world, Entity systemEntity) {
				const auto phase = world.target(systemEntity, ChildOf);
				if (phase == EntityBad)
					return EntityBad;
				if (!world.has(systemEntity, Pair(DependsOn, phase)))
					return EntityBad;
				return phase;
			}

			//! Builds the scheduling key for \a systemEntity.
			//! \param world World containing \a systemEntity.
			//! \param systemEntity System entity to inspect.
			//! \return Scheduling key used by World::systems_run().
			GAIA_NODISCARD inline SystemScheduleItem system_schedule_item(World& world, Entity systemEntity) {
				SystemScheduleItem item{};
				item.entity = systemEntity;
				item.runtimeHandle = world.acc(systemEntity).get<System_>().runtimeHandle;
				item.phase = system_phase(world, systemEntity);
				item.hasPhase = item.phase != EntityBad;
				return item;
			}

			//! Submits, waits for, deletes, and clears all pending system jobs in a single batch.
			//! \param sched Active resolved world scheduler.
			//! \param pending Pending jobs to flush.
			//! \param jobPtrs Reusable pointer scratch forwarded to sched_submit_jobs() and sched_wait_jobs().
			inline void flush_pending_system_jobs(
					const Sched& sched, cnt::darray<PendingSystemJob>& pending, cnt::darray<SchedJob*>& jobPtrs) {
				if (pending.empty())
					return;
				jobPtrs.clear();
				jobPtrs.reserve(pending.size());
				for (auto& item: pending)
					jobPtrs.push_back(&item.job);
				const std::span<SchedJob* const> jobs(jobPtrs.data(), jobPtrs.size());
				sched_submit_jobs(sched, jobs);
				sched_wait_jobs(sched, jobs);
				for (auto& item: pending)
					item.job.del();
				pending.clear();
			}

			//! Returns whether \a sched supports deferred system jobs and dependency edges.
			//! \param sched Scheduler descriptor to inspect after default-resolution.
			//! \return True when system_update can add, depend, submit, wait, and delete jobs safely.
			GAIA_NODISCARD inline bool sched_supports_deferred_system_jobs(const Sched& sched) {
				const auto& resolved = sched_resolve(sched);
				return resolved.add != nullptr && resolved.add_par != nullptr && resolved.submit != nullptr &&
							 resolved.dep != nullptr && resolved.wait != nullptr && resolved.del != nullptr;
			}

			//! Builds item indices sorted by system entity id.
			//! \param items All collected scheduling keys.
			//! \param outIndices Output item indices sorted by entity id.
			inline void
			system_schedule_entity_indices(const cnt::darray<SystemScheduleItem>& items, cnt::darray<uint32_t>& outIndices) {
				outIndices.clear();
				outIndices.reserve(items.size());
				for (uint32_t i = 0; i < items.size(); ++i)
					outIndices.push_back(i);
				core::sort(outIndices, [&](uint32_t lhs, uint32_t rhs) {
					return entity_schedule_less(items[lhs].entity, items[rhs].entity);
				});
			}

			//! Returns the index of \a entity in \a items using sorted entity indices.
			//! \param items All collected scheduling keys.
			//! \param entityIndices Item indices sorted by system entity id.
			//! \param entity Entity to find.
			//! \return Item index in \a items or UINT32_MAX when not found.
			GAIA_NODISCARD inline uint32_t system_schedule_find_item_by_entity(
					const cnt::darray<SystemScheduleItem>& items, const cnt::darray<uint32_t>& entityIndices, Entity entity) {
				uint32_t lo = 0;
				uint32_t hi = entityIndices.size();
				while (lo < hi) {
					const uint32_t mid = lo + (hi - lo) / 2;
					const auto midEntity = items[entityIndices[mid]].entity;
					if (midEntity == entity)
						return entityIndices[mid];
					if (entity_schedule_less(midEntity, entity))
						lo = mid + 1;
					else
						hi = mid;
				}
				return UINT32_MAX;
			}

			//! Returns whether two schedule items belong to the same explicit system-dependency group.
			//! \param lhs First schedule item.
			//! \param rhs Second schedule item.
			//! \return True when explicit system DependsOn edges may order \a lhs and \a rhs.
			GAIA_NODISCARD inline bool
			system_schedule_same_group(const SystemScheduleItem& lhs, const SystemScheduleItem& rhs) {
				if (lhs.hasPhase != rhs.hasPhase)
					return false;
				if (!lhs.hasPhase)
					return true;
				return lhs.phase == rhs.phase;
			}

			//! Advances and returns a non-zero target deduplication stamp for \a count entries.
			//! \param scratch Reusable scheduler scratch storage.
			//! \param count Number of active schedule entries that can be stamped.
			//! \return Non-zero stamp value unique for the current node's edge emission pass.
			GAIA_NODISCARD inline uint32_t
			system_schedule_next_seen_stamp(SystemScheduleScratch& scratch, uint32_t count) {
				if (scratch.targetSeenStamp.size() < count)
					scratch.targetSeenStamp.resize(count, 0);
				if (++scratch.targetSeenGen == 0) {
					for (auto& stamp: scratch.targetSeenStamp)
						stamp = 0;
					scratch.targetSeenGen = 1;
				}
				return scratch.targetSeenGen;
			}

			GAIA_NODISCARD inline uint32_t schedule_item_depth(const SystemScheduleItem& item) {
				return item.systemDepth;
			}
			GAIA_NODISCARD inline Entity schedule_item_entity(const SystemScheduleItem& item) {
				return item.entity;
			}
			inline void schedule_item_set_order(SystemScheduleItem& item, uint32_t order) {
				item.systemOrder = order;
			}

			GAIA_NODISCARD inline uint32_t schedule_item_depth(const SystemPhaseScheduleItem& item) {
				return item.depth;
			}
			GAIA_NODISCARD inline Entity schedule_item_entity(const SystemPhaseScheduleItem& item) {
				return item.phase;
			}
			inline void schedule_item_set_order(SystemPhaseScheduleItem& item, uint32_t order) {
				item.order = order;
			}

			//! Mutable state threaded through primary-target postorder DFS.
			struct SystemPrimaryVisitCtx {
				SystemScheduleScratch* pScratch = nullptr;
				uint32_t order = 0;
			};

			//! Assigns deterministic postorder keys below \a nodeIdx over primary-target adjacency.
			//! \tparam TItems Array of SystemScheduleItem or SystemPhaseScheduleItem.
			//! \param items Collected scheduling keys to update.
			//! \param ctx DFS scratch pointer and monotonic order counter.
			//! \param nodeIdx Current node index to visit.
			template <typename TItems>
			inline void system_schedule_visit_primary_children(TItems& items, SystemPrimaryVisitCtx& ctx, uint32_t nodeIdx) {
				auto& scratch = *ctx.pScratch;
				if (scratch.states[nodeIdx] != 0)
					return;

				scratch.states[nodeIdx] = 1;
				for (uint32_t childIdx = scratch.firstChildren[nodeIdx]; childIdx != UINT32_MAX;
						 childIdx = scratch.nextSiblings[childIdx])
					system_schedule_visit_primary_children(items, ctx, childIdx);
				schedule_item_set_order(items[nodeIdx], ctx.order++);
				scratch.states[nodeIdx] = 2;
			}

			//! Assigns compact primary-target DFS order keys to active systems or phases from prebuilt edges.
			//! \tparam TItems Array of SystemScheduleItem or SystemPhaseScheduleItem.
			//! \param items Collected scheduling keys to update.
			//! \param sortedIndices Node indices sorted by entity id for deterministic traversal and cycle fallback.
			//! \param scratch Reusable scheduler scratch storage holding prebuilt edges.
			template <typename TItems>
			inline void system_schedule_assign_primary_orders(
					TItems& items, const cnt::darray<uint32_t>& sortedIndices, SystemScheduleScratch& scratch) {
				auto& primaryTargets = scratch.primaryTargets;
				auto& firstChildren = scratch.firstChildren;
				auto& nextSiblings = scratch.nextSiblings;
				auto& states = scratch.states;

				primaryTargets.clear();
				primaryTargets.resize(items.size(), UINT32_MAX);
				for (const auto& edge: scratch.edges) {
					auto& bestIdx = primaryTargets[edge.child];
					const auto targetIdx = edge.target;
					const auto targetDepth = schedule_item_depth(items[targetIdx]);
					if (bestIdx == UINT32_MAX || targetDepth > schedule_item_depth(items[bestIdx]) ||
							(targetDepth == schedule_item_depth(items[bestIdx]) &&
							 entity_schedule_less(schedule_item_entity(items[targetIdx]), schedule_item_entity(items[bestIdx])))) {
						bestIdx = targetIdx;
					}
				}

				firstChildren.clear();
				nextSiblings.clear();
				firstChildren.resize(items.size(), UINT32_MAX);
				nextSiblings.resize(items.size(), UINT32_MAX);
				for (uint32_t i = sortedIndices.size(); i > 0; --i) {
					const auto nodeIdx = sortedIndices[i - 1];
					const auto targetIdx = primaryTargets[nodeIdx];
					if (targetIdx == UINT32_MAX)
						continue;
					nextSiblings[nodeIdx] = firstChildren[targetIdx];
					firstChildren[targetIdx] = nodeIdx;
				}

				states.clear();
				states.resize(items.size(), 0);

				SystemPrimaryVisitCtx visitCtx{&scratch, 0};
				for (auto nodeIdx: sortedIndices) {
					if (states[nodeIdx] == 0 && primaryTargets[nodeIdx] == UINT32_MAX)
						system_schedule_visit_primary_children(items, visitCtx, nodeIdx);
				}

				// Remaining nodes are in a DependsOn cycle. The cycle is invalid, but the update stays deterministic.
				for (auto nodeIdx: sortedIndices) {
					if (states[nodeIdx] == 0) {
						schedule_item_set_order(items[nodeIdx], visitCtx.order++);
						states[nodeIdx] = 2;
					}
				}
			}

			//! Prepares outgoing edge links, zeroed visit states, and the initial ready min-heap for a Kahn pass.
			//! \tparam TGreater Max-heap comparator inverted from the scheduling priority order.
			//! \param count Number of nodes in the Kahn pass.
			//! \param seedIndices Node indices scanned to populate zero-indegree heap roots.
			//! \param scratch Reusable scheduler scratch holding edges and receiving heap/adjacency state.
			//! \param greaterFn Inverted comparator passed to core::make_heap.
			template <typename TGreater>
			inline void system_schedule_prepare_kahn(
					uint32_t count, const cnt::darray<uint32_t>& seedIndices, SystemScheduleScratch& scratch,
					const TGreater& greaterFn) {
				auto& edges = scratch.edges;
				auto& firstEdges = scratch.firstEdges;
				auto& readyHeap = scratch.readyHeap;
				auto& states = scratch.states;

				firstEdges.clear();
				firstEdges.resize(count, UINT32_MAX);
				for (uint32_t i = edges.size(); i > 0; --i) {
					auto& edge = edges[i - 1];
					edge.next = firstEdges[edge.child];
					firstEdges[edge.child] = i - 1;
				}

				states.clear();
				states.resize(count, 0);

				readyHeap.clear();
				readyHeap.reserve(count);
				for (auto nodeIdx: seedIndices) {
					if (scratch.childCounts[nodeIdx] == 0)
						readyHeap.push_back(nodeIdx);
				}
				core::make_heap(readyHeap, greaterFn);
			}

			//! Marks \a nodeIdx visited, invokes \a onEmit, and pushes newly unblocked targets onto readyHeap.
			//! \tparam TGreater Max-heap comparator inverted from the scheduling priority order.
			//! \tparam OnEmitFn Callback invoked with \a nodeIdx.
			//! \param scratch Reusable scheduler scratch holding adjacency, childCounts, states, and readyHeap.
			//! \param nodeIdx Node index to emit.
			//! \param greaterFn Inverted comparator passed to core::push_heap.
			//! \param onEmit Callback receiving the emitted node index.
			template <typename TGreater, typename OnEmitFn>
			inline void system_schedule_kahn_emit(
					SystemScheduleScratch& scratch, uint32_t nodeIdx, const TGreater& greaterFn, OnEmitFn&& onEmit) {
				scratch.states[nodeIdx] = 1;
				onEmit(nodeIdx);

				for (uint32_t edgeIdx = scratch.firstEdges[nodeIdx]; edgeIdx != UINT32_MAX;
						 edgeIdx = scratch.edges[edgeIdx].next) {
					const auto targetIdx = scratch.edges[edgeIdx].target;
					if (scratch.states[targetIdx] != 0)
						continue;
					GAIA_ASSERT(scratch.childCounts[targetIdx] > 0);
					if (scratch.childCounts[targetIdx] > 0) {
						--scratch.childCounts[targetIdx];
						if (scratch.childCounts[targetIdx] == 0) {
							scratch.readyHeap.push_back(targetIdx);
							core::push_heap(scratch.readyHeap, greaterFn);
						}
					}
				}
			}

			//! Drains all currently unblocked nodes from scratch.readyHeap in priority order.
			//! \tparam TGreater Max-heap comparator inverted from the scheduling priority order.
			//! \tparam OnEmitFn Callback invoked for each emitted node index.
			//! \param scratch Reusable scheduler scratch holding readyHeap and outgoing edges.
			//! \param greaterFn Inverted comparator passed to core::pop_heap and core::push_heap.
			//! \param onEmit Callback receiving each emitted node index.
			template <typename TGreater, typename OnEmitFn>
			inline void system_schedule_drain_ready_heap(
					SystemScheduleScratch& scratch, const TGreater& greaterFn, OnEmitFn&& onEmit) {
				auto& readyHeap = scratch.readyHeap;
				while (!readyHeap.empty()) {
					core::pop_heap(readyHeap, greaterFn);
					const auto nodeIdx = readyHeap.back();
					readyHeap.pop_back();
					system_schedule_kahn_emit(scratch, nodeIdx, greaterFn, onEmit);
				}
			}

			//! Returns the index of \a phase using \a phaseIndexMap.
			//! \param phaseIndexMap Map from phase entity to phase array index.
			//! \param phase Phase entity to find.
			//! \return Phase index or UINT32_MAX when not found.
			GAIA_NODISCARD inline uint32_t
			system_schedule_find_phase(const cnt::map<EntityLookupKey, uint32_t>& phaseIndexMap, Entity phase) {
				const auto it = phaseIndexMap.find(EntityLookupKey(phase));
				return it != phaseIndexMap.end() ? it->second : UINT32_MAX;
			}

			//! Adds one explicit direct dependency edge.
			//! \param edges Output edge list.
			//! \param childCounts Direct child count per target item.
			//! \param childIdx Item index that must run first.
			//! \param targetIdx Item index that must run after \a childIdx.
			inline void system_schedule_add_edge(
					cnt::darray<SystemScheduleEdge>& edges, cnt::darray<uint32_t>& childCounts, uint32_t childIdx,
					uint32_t targetIdx) {
				SystemScheduleEdge edge{};
				edge.child = childIdx;
				edge.target = targetIdx;
				edges.push_back(edge);
				++childCounts[targetIdx];
			}

			//! Builds direct and transitive phase dependency edges across empty or inactive phases.
			//! \param world World containing the phase entities.
			//! \param phases Active phases collected for the current run.
			//! \param scratch Reusable scheduler scratch receiving \a edges and \a childCounts.
			inline void system_schedule_build_phase_edges(
					World& world, const cnt::darray<SystemPhaseScheduleItem>& phases, SystemScheduleScratch& scratch) {
				auto& edges = scratch.edges;
				auto& childCounts = scratch.childCounts;
				auto& inactiveQueue = scratch.entityStack;
				auto& inactiveVisited = scratch.inactiveVisited;

				edges.clear();
				childCounts.clear();
				childCounts.resize(phases.size(), 0);
				inactiveQueue.clear();

				// Build phase edges from DependsOn pairs, walking through any intermediate phases with no
				// active systems so transitive phase ordering is preserved.
				for (uint32_t phaseIdx = 0; phaseIdx < phases.size(); ++phaseIdx) {
					const uint32_t seenMark = system_schedule_next_seen_stamp(scratch, phases.size());
					auto try_emit_target = [&](Entity target) -> bool {
						const auto targetIdx = system_schedule_find_phase(scratch.phaseIndexMap, target);
						if (targetIdx == UINT32_MAX)
							return false;
						if (targetIdx != phaseIdx && scratch.targetSeenStamp[targetIdx] != seenMark) {
							scratch.targetSeenStamp[targetIdx] = seenMark;
							system_schedule_add_edge(edges, childCounts, phaseIdx, targetIdx);
						}
						return true;
					};

					world.targets(phases[phaseIdx].phase, DependsOn, [&](Entity target) {
						if (!try_emit_target(target))
							inactiveQueue.push_back(target);
					});

					if (inactiveQueue.empty())
						continue;

					if (!inactiveVisited.empty())
						inactiveVisited.clear();
					inactiveVisited.insert(EntityLookupKey(phases[phaseIdx].phase));

					for (uint32_t qIdx = 0; qIdx < inactiveQueue.size(); ++qIdx) {
						const auto curr = inactiveQueue[qIdx];
						if (!inactiveVisited.insert(EntityLookupKey(curr)).second)
							continue;

						world.targets(curr, DependsOn, [&](Entity next) {
							if (try_emit_target(next))
								return;
							if (!inactiveVisited.contains(EntityLookupKey(next)))
								inactiveQueue.push_back(next);
						});
					}
					inactiveQueue.clear();
				}
			}

			//! Assigns deterministic order keys to collected phases.
			//! \param world World containing the phase entities.
			//! \param phases Phase keys to update.
			//! \param scratch Reusable scheduler scratch storage owned by the world.
			inline void system_schedule_assign_phase_orders(
					World& world, cnt::darray<SystemPhaseScheduleItem>& phases, SystemScheduleScratch& scratch) {
				// Phase ordering has two layers:
				// 1. A cheap DFS postorder over each phase's primary DependsOn target. This gives stable depth/path
				//    keys and a deterministic fallback for cycles.
				// 2. A DependsOn topological pass (including transitive edges across empty phases). This preserves
				//    all explicit phase targets, including multi-target dependencies that the primary-target path
				//    cannot represent by itself.
				auto& sortedPhases = scratch.sortedPhases;

				// Work in entity-id order whenever the graph does not force a different order. That keeps
				// independent phases deterministic and makes cycle fallback stable.
				sortedPhases.clear();
				sortedPhases.reserve(phases.size());
				for (uint32_t i = 0; i < phases.size(); ++i)
					sortedPhases.push_back(i);
				core::sort(sortedPhases, [&](uint32_t lhs, uint32_t rhs) {
					return entity_schedule_less(phases[lhs].phase, phases[rhs].phase);
				});

				system_schedule_build_phase_edges(world, phases, scratch);
				system_schedule_assign_primary_orders(phases, sortedPhases, scratch);

				if (scratch.edges.empty())
					return;

				auto phase_greater = [&](uint32_t lhs, uint32_t rhs) {
					const auto& lhsPhase = phases[lhs];
					const auto& rhsPhase = phases[rhs];
					if (lhsPhase.order != rhsPhase.order)
						return lhsPhase.order > rhsPhase.order;
					if (lhsPhase.depth != rhsPhase.depth)
						return lhsPhase.depth < rhsPhase.depth;
					return entity_schedule_less(rhsPhase.phase, lhsPhase.phase);
				};

				system_schedule_prepare_kahn(phases.size(), sortedPhases, scratch, phase_greater);

				auto& ordered = scratch.sortedIndices;
				ordered.clear();
				ordered.reserve(phases.size());
				system_schedule_drain_ready_heap(scratch, phase_greater, [&](uint32_t phaseIdx) {
					ordered.push_back(phaseIdx);
				});

				if (ordered.size() != phases.size()) {
					// A direct phase dependency cycle cannot be topologically sorted. Keep the acyclic prefix and
					// append the remaining phases in entity order so execution is still deterministic.
					for (auto phaseIdx: sortedPhases) {
						if (scratch.states[phaseIdx] == 0)
							ordered.push_back(phaseIdx);
					}
				}

				for (uint32_t i = 0; i < ordered.size(); ++i)
					phases[ordered[i]].order = i;
			}

			//! Assigns depth and phase ordering keys to all collected schedule items.
			//! \param world World containing the system entities.
			//! \param items Scheduling keys to update.
			//! \param scratch Reusable scheduler scratch storage owned by the world.
			inline void system_schedule_assign_phase_and_depth_keys(
					World& world, cnt::darray<SystemScheduleItem>& items, SystemScheduleScratch& scratch) {
				auto& stack = scratch.entityStack;
				auto& phases = scratch.phases;
				auto& phaseIndexMap = scratch.phaseIndexMap;
				auto& depthMemo = scratch.depthMemo;

				if (!depthMemo.empty())
					depthMemo.clear();
				SystemDepDepthCtx depthCtx{&world, EntityBad, &stack, &depthMemo};

				for (auto& item: items) {
					stack.clear();
					depthCtx.skipTarget = item.phase;
					bool hitCycle = false;
					item.systemDepth = system_schedule_dep_depth(depthCtx, item.entity, hitCycle);
				}

				phases.clear();
				if (!phaseIndexMap.empty())
					phaseIndexMap.clear();
				depthCtx.skipTarget = EntityBad;
				for (auto& item: items) {
					if (!item.hasPhase)
						continue;
					const auto phaseKey = EntityLookupKey(item.phase);
					if (phaseIndexMap.find(phaseKey) != phaseIndexMap.end())
						continue;
					SystemPhaseScheduleItem phaseItem{};
					phaseItem.phase = item.phase;
					stack.clear();
					bool hitCycle = false;
					phaseItem.depth = system_schedule_dep_depth(depthCtx, phaseItem.phase, hitCycle);
					const uint32_t newIdx = phases.size();
					phases.push_back(phaseItem);
					phaseIndexMap.emplace(phaseKey, newIdx);
				}

				system_schedule_assign_phase_orders(world, phases, scratch);
				for (auto& item: items) {
					if (!item.hasPhase)
						continue;
					const auto phaseIdx = system_schedule_find_phase(phaseIndexMap, item.phase);
					if (phaseIdx == UINT32_MAX)
						continue;
					item.phaseOrder = phases[phaseIdx].order;
					item.phaseDepth = phases[phaseIdx].depth;
				}
			}

			//! Compares two system scheduling keys.
			//!
			//! Phased systems are ordered phase-by-phase using the same child-before-target rule as unphased systems.
			//! Systems inside one phase are then ordered by explicit system DependsOn keys. Systems without a
			//! dependency relation are tie-broken by entity id so the order is deterministic, not random.
			//!
			//! \param lhs First scheduling key.
			//! \param rhs Second scheduling key.
			//! \return True when \a lhs must be visited before \a rhs.
			GAIA_NODISCARD inline bool system_schedule_less(const SystemScheduleItem& lhs, const SystemScheduleItem& rhs) {
				if (lhs.hasPhase != rhs.hasPhase)
					return lhs.hasPhase;

				if (lhs.hasPhase && lhs.phase != rhs.phase) {
					if (lhs.phaseOrder != rhs.phaseOrder)
						return lhs.phaseOrder < rhs.phaseOrder;
					if (lhs.phaseDepth != rhs.phaseDepth)
						return lhs.phaseDepth > rhs.phaseDepth;
					return entity_schedule_less(lhs.phase, rhs.phase);
				}

				if (lhs.systemOrder != rhs.systemOrder)
					return lhs.systemOrder < rhs.systemOrder;
				if (lhs.systemDepth != rhs.systemDepth)
					return lhs.systemDepth > rhs.systemDepth;
				return entity_schedule_less(lhs.entity, rhs.entity);
			}

			//! Builds direct and transitive intra-group dependency edges across disabled or inactive entities.
			//! \param world World containing the system entities.
			//! \param items Scheduling keys to inspect.
			//! \param entityIndices Item indices sorted by system entity id.
			//! \param scratch Reusable scheduler scratch receiving \a edges and \a childCounts.
			inline void system_schedule_build_edges(
					World& world, const cnt::darray<SystemScheduleItem>& items, const cnt::darray<uint32_t>& entityIndices,
					SystemScheduleScratch& scratch) {
				auto& edges = scratch.edges;
				auto& childCounts = scratch.childCounts;
				auto& inactiveQueue = scratch.entityStack;
				auto& inactiveVisited = scratch.inactiveVisited;

				edges.clear();
				childCounts.clear();
				childCounts.resize(items.size(), 0);
				edges.reserve(items.size());
				inactiveQueue.clear();

				for (uint32_t childIdx = 0; childIdx < items.size(); ++childIdx) {
					const auto& child = items[childIdx];
					const uint32_t seenMark = system_schedule_next_seen_stamp(scratch, items.size());

					auto try_emit_target = [&](Entity target) -> bool {
						const auto targetIdx = system_schedule_find_item_by_entity(items, entityIndices, target);
						if (targetIdx == UINT32_MAX)
							return false;
						if (targetIdx != childIdx && system_schedule_same_group(child, items[targetIdx]) &&
								scratch.targetSeenStamp[targetIdx] != seenMark) {
							scratch.targetSeenStamp[targetIdx] = seenMark;
							system_schedule_add_edge(edges, childCounts, childIdx, targetIdx);
						}
						return true;
					};

					world.targets(child.entity, DependsOn, [&](Entity target) {
						if (target == child.phase)
							return;
						if (!try_emit_target(target))
							inactiveQueue.push_back(target);
					});

					if (inactiveQueue.empty())
						continue;

					if (!inactiveVisited.empty())
						inactiveVisited.clear();
					inactiveVisited.insert(EntityLookupKey(child.entity));

					for (uint32_t qIdx = 0; qIdx < inactiveQueue.size(); ++qIdx) {
						const auto curr = inactiveQueue[qIdx];
						if (!inactiveVisited.insert(EntityLookupKey(curr)).second)
							continue;

						const auto currPhase = system_phase(world, curr);
						if (currPhase != EntityBad && (!child.hasPhase || currPhase != child.phase))
							continue;

						world.targets(curr, DependsOn, [&](Entity next) {
							if (next == child.phase || (currPhase != EntityBad && next == currPhase))
								return;
							if (try_emit_target(next))
								return;
							if (!inactiveVisited.contains(EntityLookupKey(next)))
								inactiveQueue.push_back(next);
						});
					}
					inactiveQueue.clear();
				}
			}

			//! Orders system scheduling keys with a deterministic child-before-target pass.
			//!
			//! Direct and transitive DependsOn edges are respected first. The compact order keys provide deterministic
			//! subtree-like tie-breaking. Invalid cycles fall back to the same deterministic order so release updates keep
			//! running.
			//!
			//! \param world World containing the system entities.
			//! \param items Scheduling keys to reorder.
			//! \param scratch Reusable scheduler scratch storage owned by the world.
			inline void order_system_schedule_items(
					World& world, cnt::darray<SystemScheduleItem>& items, SystemScheduleScratch& scratch) {
				auto& entityIndices = scratch.entityIndices;
				auto& edges = scratch.edges;
				auto& sortedIndices = scratch.sortedIndices;
				auto& ordered = scratch.ordered;
				auto& orderedPosByOldIdx = scratch.orderedPosByOldIdx;
				auto& maxPredPos = scratch.maxPredPos;

				system_schedule_entity_indices(items, entityIndices);
				system_schedule_assign_phase_and_depth_keys(world, items, scratch);
				system_schedule_build_edges(world, items, entityIndices, scratch);
				system_schedule_assign_primary_orders(items, entityIndices, scratch);

				maxPredPos.clear();
				if (edges.empty()) {
					core::sort(items, [](const SystemScheduleItem& lhs, const SystemScheduleItem& rhs) {
						return system_schedule_less(lhs, rhs);
					});
					return;
				}

				sortedIndices.clear();
				sortedIndices.reserve(items.size());
				for (uint32_t i = 0; i < items.size(); ++i)
					sortedIndices.push_back(i);
				core::sort(sortedIndices, [&](uint32_t lhs, uint32_t rhs) {
					return system_schedule_less(items[lhs], items[rhs]);
				});

				ordered.clear();
				ordered.reserve(items.size());
				orderedPosByOldIdx.clear();
				orderedPosByOldIdx.resize(items.size(), UINT32_MAX);

				auto item_greater = [&](uint32_t lhs, uint32_t rhs) {
					return system_schedule_less(items[rhs], items[lhs]);
				};
				auto onEmit = [&](uint32_t itemIdx) {
					orderedPosByOldIdx[itemIdx] = ordered.size();
					ordered.push_back(items[itemIdx]);
				};

				system_schedule_prepare_kahn(items.size(), sortedIndices, scratch, item_greater);

				uint32_t cycleCursor = 0;
				while (ordered.size() < items.size()) {
					system_schedule_drain_ready_heap(scratch, item_greater, onEmit);
					if (ordered.size() >= items.size())
						break;

					while (cycleCursor < sortedIndices.size() && scratch.states[sortedIndices[cycleCursor]] != 0)
						++cycleCursor;
					GAIA_ASSERT(cycleCursor < sortedIndices.size());
					if (cycleCursor >= sortedIndices.size())
						break;
					system_schedule_kahn_emit(scratch, sortedIndices[cycleCursor++], item_greater, onEmit);
				}

				// Record the latest explicit DependsOn predecessor position per ordered item so batch
				// preparation can check in O(1) whether an earlier system in the current batch must commit first.
				maxPredPos.resize(ordered.size(), UINT32_MAX);
				for (const auto& edge: edges) {
					const uint32_t cPos = orderedPosByOldIdx[edge.child];
					const uint32_t tPos = orderedPosByOldIdx[edge.target];
					if (cPos < tPos && (maxPredPos[tPos] == UINT32_MAX || cPos > maxPredPos[tPos]))
						maxPredPos[tPos] = cPos;
				}

				items = ordered;
			}

			//! Returns whether \a lhs and \a rhs belong to different phase groups.
			//! \param lhs Current batch key.
			//! \param rhs Candidate system key.
			//! \return True when pending jobs must be flushed before \a rhs runs.
			GAIA_NODISCARD inline bool
			system_schedule_batch_changed(const SystemScheduleItem& lhs, const SystemScheduleItem& rhs) {
				if (lhs.hasPhase != rhs.hasPhase)
					return true;
				return lhs.hasPhase && lhs.phase != rhs.phase;
			}

			//! Returns whether ordered system \a itemIdx has an explicit DependsOn predecessor inside the active batch.
			//! \param pMaxPredPos Per-item latest predecessor position array, or null when no explicit edges exist.
			//! \param batchStart First ordered item index belonging to the active batch.
			//! \param itemIdx Candidate ordered item index.
			//! \return True when a predecessor in \c [batchStart, itemIdx) must commit before \a itemIdx runs.
			GAIA_NODISCARD inline bool system_schedule_has_pred_in_batch(
					const cnt::darray<uint32_t>* pMaxPredPos, uint32_t batchStart, uint32_t itemIdx) {
				if (pMaxPredPos == nullptr || pMaxPredPos->empty())
					return false;
				const uint32_t predPos = (*pMaxPredPos)[itemIdx];
				return predPos != UINT32_MAX && predPos >= batchStart;
			}

			//! Returns whether \a type asks Gaia-ECS to prepare scheduler work for a system.
			//! \param type System query execution type.
			//! \return True for parallel execution modes.
			GAIA_NODISCARD inline bool system_exec_uses_scheduler(QueryExecType type) {
				return type == QueryExecType::Parallel || type == QueryExecType::ParallelPerf ||
							 type == QueryExecType::ParallelEff;
			}

			//! Resolves live system runtime data for \a item, verifying that the slot still belongs to \a item.entity.
			//! \param world World containing the system registry.
			//! \param item Scheduling item holding the system entity and cached runtime handle.
			//! \return Mutable runtime data, or nullptr when unbound, retired, or owned by another system.
			GAIA_NODISCARD GAIA_FORCEINLINE SystemRuntimeData*
			try_schedule_system_runtime(World& world, const SystemScheduleItem& item) {
				auto* pRuntime = world.systems().data_try_by_handle(item.runtimeHandle);
				return (pRuntime != nullptr && pRuntime->entity == item.entity) ? pRuntime : nullptr;
			}

			//! Prepares one compatible system inside the current query-job completion scope.
			//! \param ctx World, pending jobs, and current scheduling key.
			//! \param item Precomputed scheduling key for the system to prepare.
			//! \param itemIdx Ordered index of \a item in the current schedule.
			//! \return True when consumed, false when a completed batch is required first.
			inline bool prepare_system_entity(SystemRunCtx& ctx, const SystemScheduleItem& item, uint32_t itemIdx) {
				auto& world = *ctx.pWorld;
				auto& pending = *ctx.pPending;
				auto& depIndices = *ctx.pDepIndices;
				const auto systemEntity = item.entity;
				if (!world.valid(systemEntity) || !world.has(systemEntity, System))
					return true;
				if (!world.enabled_hierarchy(systemEntity, ChildOf))
					return true;

				if (ctx.hasCurrent &&
						(system_schedule_batch_changed(ctx.current, item) ||
						 system_schedule_has_pred_in_batch(ctx.pMaxPredPos, ctx.batchStart, itemIdx)))
					return false;

				auto* pRuntime = try_schedule_system_runtime(world, item);
				if (pRuntime == nullptr)
					return true;
				if (!system_exec_uses_scheduler(pRuntime->execType) || pRuntime->query.main_thread_required())
					return false;

				// Visibility conflicts (structural mutations, changed() filters, unmatched custom writes) require the
				// earlier batch to commit before this system prepares. Payload-only conflicts stay in the same ExecScope
				// and are ordered through sched.dep so independent systems continue to overlap.
				depIndices.clear();
				for (uint32_t i = 0; i < pending.size(); ++i) {
					auto& prevRuntime = *pending[i].pRuntime;
					if (prevRuntime.query.conflicts_for_visibility(pRuntime->query))
						return false;
					if (prevRuntime.query.conflicts_with(pRuntime->query))
						depIndices.push_back(i);
				}

				ctx.current = item;
				ctx.hasCurrent = true;
				QueryJobStatus status = QueryJobStatus::Ready;
				auto job = ecs::System_::job_runtime(*pRuntime, &status);
				if (job.valid()) {
					for (const uint32_t depIdx: depIndices)
						job.dep(pending[depIdx].job);
					pending.emplace_back(pRuntime, GAIA_MOV(job));
				} else {
					GAIA_ASSERT(status == QueryJobStatus::Empty || status == QueryJobStatus::Ready);
				}

				return true;
			}

			//! Collects one system scheduling key from the erased system-query callback path.
			//! \param pCtx Pointer to SystemCollectCtx.
			//! \param systemEntity System entity to collect.
			inline void collect_system_schedule_item_erased(void* pCtx, Entity systemEntity) {
				auto& ctx = *static_cast<SystemCollectCtx*>(pCtx);
				GAIA_ASSERT(ctx.pWorld != nullptr);
				GAIA_ASSERT(ctx.pItems != nullptr);
				if (ctx.pWorld == nullptr || ctx.pItems == nullptr)
					return;
				ctx.pItems->push_back(system_schedule_item(*ctx.pWorld, systemEntity));
			}

			//! Collects enabled systems assigned to \a phase.
			//! Direct `(ChildOf, phase)` + `(DependsOn, phase)` matches only. Descendant phases are not included.
			//! \param world World containing the phase and system entities.
			//! \param phase Phase entity assigned with SystemBuilder::phase().
			//! \param items Output array receiving scheduling keys for that phase only.
			inline void
			collect_phase_system_schedule_items(World& world, Entity phase, cnt::darray<SystemScheduleItem>& items) {
				world.sources(ChildOf, phase, [&](Entity source) {
					if (!world.has(source, System))
						return;
					if (!world.has(source, Pair(DependsOn, phase)))
						return;
					if (!world.enabled(source))
						return;
					items.push_back(system_schedule_item(world, source));
				});
			}

			//! Runs already-collected system scheduling keys with the systems_run() scheduler path.
			//! \param world World that owns the systems.
			//! \param scratch Scheduler scratch owning ordered \a items, predecessor bounds, and reusable run buffers.
			inline void run_system_schedule(World& world, SystemScheduleScratch& scratch) {
				const auto& items = scratch.items;
				if (items.empty())
					return;

				auto& pending = scratch.pendingJobs;
				auto& depIndices = scratch.depIndices;
				pending.clear();
				depIndices.clear();

				SystemRegistry::ExecScope execScope(world.systems());

				SystemRunCtx ctx{};
				ctx.pWorld = &world;
				ctx.pPending = &pending;
				ctx.pDepIndices = &depIndices;
				ctx.pMaxPredPos = &scratch.maxPredPos;
				ctx.canScheduleSystems = sched_supports_deferred_system_jobs(world_sched(world));

				uint32_t next = 0;
				while (next < items.size()) {
					const auto& item = items[next];
					const auto entity = item.entity;
					if (!world.valid(entity) || !world.has(entity, System) || !world.enabled_hierarchy(entity, ChildOf)) {
						++next;
						continue;
					}

					// Serial callbacks must run outside the scope, with all earlier effects already committed.
					{
						auto* pRuntime = try_schedule_system_runtime(world, item);
						if (pRuntime == nullptr) {
							++next;
							continue;
						}
						if (!ctx.canScheduleSystems || !system_exec_uses_scheduler(pRuntime->execType) ||
								pRuntime->query.main_thread_required()) {
							ecs::System_::exec_runtime_in_scope(*pRuntime);
							ctx.canScheduleSystems = sched_supports_deferred_system_jobs(world_sched(world));
							++next;
							continue;
						}
					}

					// Compile uncompiled parallel batch queries before sync_queries() so cached callbacks
					// (including Iter& systems that defer fetch()) are registered before freezing.
					const auto& batchHead = items[next];
					const uint32_t batchStart = next;
					bool batchHasSortBy = false;
					uint32_t probeEnd = next;
					for (uint32_t probe = next; probe < items.size(); ++probe) {
						const auto probeEntity = items[probe].entity;
						if (!world.valid(probeEntity) || !world.has(probeEntity, System) ||
								!world.enabled_hierarchy(probeEntity, ChildOf))
							continue;
						if (probe != next &&
								(system_schedule_batch_changed(batchHead, items[probe]) ||
								 system_schedule_has_pred_in_batch(ctx.pMaxPredPos, batchStart, probe)))
							break;

						auto* pProbeRuntime = try_schedule_system_runtime(world, items[probe]);
						if (pProbeRuntime == nullptr)
							continue;
						if (!system_exec_uses_scheduler(pProbeRuntime->execType) || pProbeRuntime->query.main_thread_required())
							break;

						const bool probeHasSortBy = pProbeRuntime->query.has_sort_by();
						if (batchHasSortBy || probeHasSortBy) {
							bool conflicts = false;
							for (uint32_t prev = next; prev < probe; ++prev) {
								const auto prevEntity = items[prev].entity;
								if (!world.valid(prevEntity) || !world.has(prevEntity, System) ||
										!world.enabled_hierarchy(prevEntity, ChildOf))
									continue;
								auto* pPrevRuntime = try_schedule_system_runtime(world, items[prev]);
								if (pPrevRuntime != nullptr && pPrevRuntime->query.conflicts_for_visibility(pProbeRuntime->query)) {
									conflicts = true;
									break;
								}
							}
							if (conflicts)
								break;
							batchHasSortBy |= probeHasSortBy;
						}

						(void)pProbeRuntime->query.compile();
						probeEnd = probe + 1;
					}

					// Prepare only independent jobs together. No worker runs while another query is being prepared.
					// Refresh dirty cached queries on the coordinator before freezing so parallel system callbacks
					// that iterate compiled retained queries stay read-only across workers.
					world.sync_queries();
					if GAIA_UNLIKELY (batchHasSortBy) {
						for (uint32_t probe = next; probe < probeEnd; ++probe) {
							const auto probeEntity = items[probe].entity;
							if (!world.valid(probeEntity) || !world.has(probeEntity, System) ||
									!world.enabled_hierarchy(probeEntity, ChildOf))
								continue;
							auto* pProbeRuntime = try_schedule_system_runtime(world, items[probe]);
							if (pProbeRuntime != nullptr && pProbeRuntime->query.has_sort_by())
								pProbeRuntime->query.match_all(pProbeRuntime->query.fetch());
						}
					}
					QueryJobScope batch(world);
					ctx.batchStart = batchStart;
					ctx.hasCurrent = false;
					while (next < items.size() && prepare_system_entity(ctx, items[next], next))
						++next;

					flush_pending_system_jobs(world_sched(world), pending, scratch.pendingJobPtrs);
					[[maybe_unused]] const bool finished = batch.finish();
					GAIA_ASSERT(finished);
				}
			}

			//! Orders collected scheduling keys and runs them.
			//! \param world World that owns the systems and scheduler scratch.
			//! \param scratch Reusable scheduler scratch containing the collected items.
			inline void order_and_run_system_schedule(World& world, SystemScheduleScratch& scratch) {
				order_system_schedule_items(world, scratch.items, scratch);
				run_system_schedule(world, scratch);
			}

			//! RAII ownership guard marking a SystemScheduleScratch instance active on the stack.
			struct SystemScheduleScratchGuard {
				SystemScheduleScratch& scratch;

				//! Marks \a target as in use for the enclosing systems_run() frame.
				//! \param target Scratch storage owned by the active run.
				explicit SystemScheduleScratchGuard(SystemScheduleScratch& target) noexcept: scratch(target) {
					scratch.inUse = true;
				}

				SystemScheduleScratchGuard(const SystemScheduleScratchGuard&) = delete;
				SystemScheduleScratchGuard& operator=(const SystemScheduleScratchGuard&) = delete;

				~SystemScheduleScratchGuard() {
					scratch.inUse = false;
				}
			};

			//! Runs a nested systems_run() invocation with isolated stack-local schedule scratch.
			//! \tparam CollectFn Callable populating the supplied item array.
			//! \param world World executing the nested schedule.
			//! \param collectFn Collector receiving the temporary item array.
			template <typename CollectFn>
			GAIA_NOINLINE inline void run_system_schedule_reentrant(World& world, CollectFn&& collectFn) {
				SystemScheduleScratch reentrantScratch;
				SystemScheduleScratchGuard guard(reentrantScratch);
				collectFn(reentrantScratch.items);
				order_and_run_system_schedule(world, reentrantScratch);
			}

			//! Executes a systems_run() pass using \a primaryScratch or an isolated fallback when re-entered.
			//! \tparam CollectFn Callable populating the supplied item array.
			//! \param world World executing the system schedule.
			//! \param primaryScratch World-owned reusable scratch storage.
			//! \param collectFn Collector receiving the active item array.
			template <typename CollectFn>
			inline void run_with_system_schedule_scratch(
					World& world, SystemScheduleScratch& primaryScratch, CollectFn&& collectFn) {
				if GAIA_UNLIKELY (primaryScratch.inUse) {
					run_system_schedule_reentrant(world, GAIA_FWD(collectFn));
					return;
				}

				SystemScheduleScratchGuard guard(primaryScratch);
				primaryScratch.items.clear();
				collectFn(primaryScratch.items);
				order_and_run_system_schedule(world, primaryScratch);
			}
		} // namespace detail

		inline void World::systems_init() {
			m_systemsQuery = query().all(System);
		}

		inline void World::systems_run() {
			if GAIA_UNLIKELY (tearing_down() || m_loading)
				return;

			detail::run_with_system_schedule_scratch(
					*this, m_systemScheduleScratch, [&](cnt::darray<detail::SystemScheduleItem>& items) {
						detail::SystemCollectCtx collectCtx{};
						collectCtx.pWorld = this;
						collectCtx.pItems = &items;
						m_systemsQuery.each_entity_enabled(&collectCtx, detail::collect_system_schedule_item_erased);
					});
		}

		inline void World::systems_run(Entity phase) {
			if GAIA_UNLIKELY (tearing_down() || m_loading)
				return;

			GAIA_ASSERT(valid(phase));
			GAIA_ASSERT(!phase.pair());
			if (!valid(phase) || phase.pair())
				return;
			if (!enabled_hierarchy(phase, ChildOf))
				return;

			detail::run_with_system_schedule_scratch(
					*this, m_systemScheduleScratch, [&](cnt::darray<detail::SystemScheduleItem>& items) {
						detail::collect_phase_system_schedule_items(*this, phase, items);
					});
		}

		inline void World::systems_done() {
			m_systems.teardown();
			m_systemsQuery = {};
		}

		inline SystemBuilder World::system() {
			// Create the system
			auto e = add();
			EntityBuilder(*this, e) //
					.add<System_>();

			auto ss = acc_mut(e);
			auto& sys = ss.smut<System_>();
			Entity runtimeHandle = EntityBad;
			auto& sysRuntime = systems().data_add(e, &runtimeHandle);
			{
				sys.entity = e;
				sys.runtimeHandle = runtimeHandle;
				sysRuntime.entity = e;
				sysRuntime.query = query();
				sysRuntime.execType = QueryExecType::Default;
				sysRuntime.jobHandle = mt::JobNull;
				sysRuntime.on_each_func = {};
			}
			return SystemBuilder(*this, e);
		}
	} // namespace ecs
} // namespace gaia
#endif
