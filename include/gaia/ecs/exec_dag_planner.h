#pragma once
#include "gaia/config/config.h"

#include <cstdint>

#include "gaia/core/algorithm.h"
#include "gaia/core/span.h"

#include "gaia/cnt/darray.h"
#include "gaia/cnt/map.h"

namespace gaia {
	namespace ecs {
		//! Directed intra-phase dependency between two phase-local node indices.
		struct ExecPhaseDepEdge {
			//! Prerequisite index into a phase's local node array.
			uint32_t firstLocalIdx = 0;
			//! Dependent index into a phase's local node array.
			uint32_t secondLocalIdx = 0;
		};

		//! \cond INTERNAL
		namespace detail {
			//! Directed dependency edge used by execution DAG planners.
			struct ExecDagEdge {
				uint32_t first = 0;
				uint32_t second = 0;
				//! When true, prerequisite effects commit before dependent prepares.
				bool visibility = true;
			};

			//! Shared DAG compilation engine for QueryJobBatch and ExecGraph.
			//!
			//! Owns explicit user edges, inferred compilation edges, linked-list outgoing adjacency,
			//! group-first registration-stable topological sorting, compact phase buckets, and
			//! deduplicated intra-phase edges. All scratch buffers retain capacity across rebuilds.
			struct ExecDagPlanner {
				cnt::darray<ExecDagEdge> edges;
				cnt::map<uint64_t, uint32_t> edgeIndex;
				cnt::darray<ExecDagEdge> compiledEdges;

				cnt::darray<uint32_t> order;
				cnt::darray<uint32_t> indegree;
				cnt::darray<uint32_t> phase;
				cnt::darray<uint32_t> head;
				cnt::darray<uint32_t> next;
				cnt::darray<uint32_t> ready;

				cnt::darray<uint32_t> phaseNodeOffsets;
				cnt::darray<uint32_t> phaseNodes;
				cnt::darray<uint8_t> phaseIsMainThread;
				cnt::darray<uint32_t> nodeLocalIdx;
				cnt::darray<uint8_t> nodeHasIntraPhaseSucc;
				cnt::darray<uint32_t> phaseEdgeOffsets;
				cnt::darray<ExecPhaseDepEdge> phaseEdges;

				//! Records or upgrades an explicit user dependency edge.
				//! \param edge Dependency descriptor with node indices and visibility flag.
				//! \return True when the stored edge set changed (inserted or upgraded to visibility).
				GAIA_NODISCARD bool add_edge(ExecDagEdge edge) {
					const uint64_t key = ((uint64_t)edge.first << 32) | (uint64_t)edge.second;
					const auto res = edgeIndex.try_emplace(key, (uint32_t)edges.size());
					if (!res.second) {
						auto& existing = edges[res.first->second];
						if (edge.visibility && !existing.visibility) {
							existing.visibility = true;
							return true;
						}
						return false;
					}
					edges.push_back(edge);
					return true;
				}

				//! Appends an inferred conflict edge to the current compilation without mutating user edges.
				//! \param edge Inferred edge between topological earlier and later nodes.
				void add_inferred_edge(ExecDagEdge edge) {
					compiledEdges.push_back(edge);
				}

				//! Clears compiled phase tables while retaining buffer capacities.
				void clear_plan() {
					compiledEdges.clear();
					phaseNodeOffsets.clear();
					phaseNodes.clear();
					phaseIsMainThread.clear();
					phaseEdgeOffsets.clear();
					phaseEdges.clear();
				}

				//! Clears all user edges and compiled phase tables while retaining buffer capacities.
				void clear_all() {
					edges.clear();
					edgeIndex.clear();
					clear_plan();
				}

				//! Builds linked-list outgoing adjacency over compiledEdges, preserving edge traversal order.
				//! \param nodeCount Number of nodes in the graph.
				void build_adjacency(uint32_t nodeCount) {
					head.resize(nodeCount);
					next.resize((uint32_t)compiledEdges.size());
					for (auto& h: head)
						h = (uint32_t)-1;
					for (uint32_t i = 0, cnt = (uint32_t)compiledEdges.size(); i < cnt; ++i) {
						const auto a = compiledEdges[i].first;
						next[i] = head[a];
						head[a] = i;
					}
				}

				//! Copies user edges into compiledEdges and computes group-first, registration-stable topological order.
				//! \tparam GroupOfFn Callable returning the barrier group index for a node index.
				//! \param nodeCount Number of nodes in the graph.
				//! \param groupOf Barrier-group accessor for each node index.
				//! \return False if explicit edges or backward barrier crossings form a cycle.
				template <typename GroupOfFn>
				GAIA_NODISCARD bool compute_topo_order(uint32_t nodeCount, GroupOfFn&& groupOf) {
					compiledEdges = edges;
					order.clear();
					ready.clear();
					indegree.resize(nodeCount);
					for (auto& deg: indegree)
						deg = 0;

					for (const auto& e: compiledEdges) {
						if (groupOf(e.first) > groupOf(e.second))
							return false;
						++indegree[e.second];
					}

					build_adjacency(nodeCount);
					auto later = [&](uint32_t a, uint32_t b) {
						const auto groupA = groupOf(a);
						const auto groupB = groupOf(b);
						if (groupA != groupB)
							return groupA > groupB;
						return a > b;
					};

					for (uint32_t i = 0; i < nodeCount; ++i) {
						if (indegree[i] == 0)
							ready.push_back(i);
					}
					core::make_heap(ready, later);

					while (!ready.empty()) {
						core::pop_heap(ready, later);
						const auto a = ready.back();
						ready.pop_back();
						order.push_back(a);
						for (auto e = head[a]; e != (uint32_t)-1; e = next[e]) {
							const auto b = compiledEdges[e].second;
							if (--indegree[b] == 0) {
								ready.push_back(b);
								core::push_heap(ready, later);
							}
						}
					}

					return order.size() == nodeCount;
				}

				//! Assigns phases, compacts non-empty phase buckets, and builds deduplicated intra-phase edges.
				//! Call after compute_topo_order() succeeds and any owner-specific inferred edges have been added.
				//! \tparam GroupOfFn Callable returning the barrier group index for a node index.
				//! \tparam IsMainThreadFn Callable returning whether a node requires an exclusive main-thread phase.
				//! \param nodeCount Number of nodes in the graph.
				//! \param groupOf Barrier-group accessor for each node index.
				//! \param isMainThread Main-thread predicate for each node index.
				template <typename GroupOfFn, typename IsMainThreadFn>
				void build_phases(uint32_t nodeCount, GroupOfFn&& groupOf, IsMainThreadFn&& isMainThread) {
					build_adjacency(nodeCount);
					phase.resize(nodeCount);
					for (auto& p: phase)
						p = 0;

					uint32_t maxPhase = 0;
					uint32_t floor = 0;
					uint32_t group = groupOf(order[0]);
					for (const auto a: order) {
						const auto nodeGroup = groupOf(a);
						if (group != nodeGroup) {
							floor = maxPhase + 1;
							group = nodeGroup;
						}
						const bool isMain = isMainThread(a);
						if (isMain)
							floor = maxPhase + 1;
						phase[a] = core::get_max(phase[a], floor);
						maxPhase = core::get_max(maxPhase, phase[a]);
						if (isMain)
							floor = maxPhase + 1;

						for (auto e = head[a]; e != (uint32_t)-1; e = next[e]) {
							const auto& edge = compiledEdges[e];
							phase[edge.second] = core::get_max(phase[edge.second], phase[a] + (uint32_t)edge.visibility);
						}
					}

					// Compact non-empty phases so schedulers never see empty phase slots.
					const uint32_t rawPhaseCount = maxPhase + 1;
					indegree.resize(rawPhaseCount);
					for (auto& c: indegree)
						c = 0;
					for (const auto a: order)
						++indegree[phase[a]];

					// Remap raw phase -> compact phase index in-place inside indegree.
					uint32_t compactPhaseCount = 0;
					for (uint32_t p = 0; p < rawPhaseCount; ++p)
						indegree[p] = indegree[p] != 0 ? compactPhaseCount++ : (uint32_t)-1;
					for (uint32_t i = 0; i < nodeCount; ++i)
						phase[i] = indegree[phase[i]];

					// Build compact per-phase node table.
					phaseNodeOffsets.resize(compactPhaseCount + 1);
					phaseIsMainThread.resize(compactPhaseCount);
					for (uint32_t p = 0; p <= compactPhaseCount; ++p)
						phaseNodeOffsets[p] = 0;
					for (uint32_t p = 0; p < compactPhaseCount; ++p)
						phaseIsMainThread[p] = 0;

					for (const auto a: order)
						++phaseNodeOffsets[phase[a] + 1];
					for (uint32_t p = 0; p < compactPhaseCount; ++p)
						phaseNodeOffsets[p + 1] += phaseNodeOffsets[p];

					phaseNodes.resize(nodeCount);
					nodeLocalIdx.resize(nodeCount);
					ready.resize(compactPhaseCount);
					for (uint32_t p = 0; p < compactPhaseCount; ++p)
						ready[p] = phaseNodeOffsets[p];

					for (const auto a: order) {
						const auto p = phase[a];
						const auto pos = ready[p]++;
						phaseNodes[pos] = a;
						nodeLocalIdx[a] = pos - phaseNodeOffsets[p];
						if (isMainThread(a))
							phaseIsMainThread[p] = 1;
					}

					// Build deduplicated intra-phase edge table in linked-list adjacency order.
					phaseEdgeOffsets.resize(compactPhaseCount + 1);
					phaseEdges.clear();
					nodeHasIntraPhaseSucc.resize(nodeCount);
					for (auto& flag: nodeHasIntraPhaseSucc)
						flag = 0;

					indegree.resize(nodeCount);
					for (auto& stamp: indegree)
						stamp = (uint32_t)-1;

					phaseEdgeOffsets[0] = 0;
					for (uint32_t p = 0; p < compactPhaseCount; ++p) {
						const uint32_t begin = phaseNodeOffsets[p];
						const uint32_t end = phaseNodeOffsets[p + 1];
						for (uint32_t idx = begin; idx < end; ++idx) {
							const uint32_t a = phaseNodes[idx];
							for (auto e = head[a]; e != (uint32_t)-1; e = next[e]) {
								const uint32_t b = compiledEdges[e].second;
								if (phase[b] == p && indegree[b] != a) {
									indegree[b] = a;
									nodeHasIntraPhaseSucc[a] = 1;
									phaseEdges.push_back({nodeLocalIdx[a], nodeLocalIdx[b]});
								}
							}
						}
						phaseEdgeOffsets[p + 1] = (uint32_t)phaseEdges.size();
					}
				}

				GAIA_NODISCARD uint32_t phase_cnt() const {
					return (uint32_t)phaseIsMainThread.size();
				}

				GAIA_NODISCARD bool phase_is_main_thread(uint32_t phaseIdx) const {
					GAIA_ASSERT(phaseIdx < phaseIsMainThread.size());
					return phaseIsMainThread[phaseIdx] != 0;
				}

				GAIA_NODISCARD std::span<const uint32_t> phase_nodes(uint32_t phaseIdx) const {
					GAIA_ASSERT(phaseIdx < phase_cnt());
					const uint32_t begin = phaseNodeOffsets[phaseIdx];
					const uint32_t end = phaseNodeOffsets[phaseIdx + 1];
					return {phaseNodes.data() + begin, end - begin};
				}

				GAIA_NODISCARD std::span<const ExecPhaseDepEdge> phase_edges(uint32_t phaseIdx) const {
					GAIA_ASSERT(phaseIdx < phase_cnt());
					const uint32_t begin = phaseEdgeOffsets[phaseIdx];
					const uint32_t end = phaseEdgeOffsets[phaseIdx + 1];
					return {phaseEdges.data() + begin, end - begin};
				}

				GAIA_NODISCARD bool node_has_intra_phase_succ(uint32_t nodeIdx) const {
					GAIA_ASSERT(nodeIdx < nodeHasIntraPhaseSucc.size());
					return nodeHasIntraPhaseSucc[nodeIdx] != 0;
				}

				GAIA_NODISCARD bool has_same_phase_edge() const {
					return !phaseEdges.empty();
				}
			};
		} // namespace detail
		//! \endcond
	} // namespace ecs
} // namespace gaia
