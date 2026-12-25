#pragma once
#include "gaia/config/config.h"

#include <cstdint>

#include "gaia/core/algorithm.h"
#include "gaia/core/span.h"

#include "gaia/cnt/darray.h"

#include "gaia/ecs/exec.h"
#include "gaia/ecs/world.h"

namespace gaia {
	namespace ecs {
		//! Kind of node registered in an ExecGraph.
		enum class ExecNodeKind : uint8_t {
			//! Query + retained callback node.
			Query,
			//! Existing ECS System entity node (requires GAIA_SYSTEMS_ENABLED).
			System,
			//! Custom serial, parallel-for, or main-thread task node with explicit resource dependencies.
			Task
		};

		//! Execution mode for a custom Task node in an ExecGraph.
		enum class ExecTaskMode : uint8_t {
			//! Single task run on a worker (or coordinator fallback).
			Serial,
			//! Parallel-for range task over [0, itemCnt).
			ParallelFor,
			//! Exclusive main-thread task with completion boundaries before and after.
			MainThread
		};

		//! Descriptor for registering a custom non-query task inside an ExecGraph.
		struct ExecTaskDesc {
			//! User-owned context pointer passed to callbacks. Must outlive graph execution.
			void* pCtx = nullptr;
			//! Callback used when mode is Serial or MainThread. \a pWorkerCtx is null for MainThread.
			void (*invokeFn)(void* pCtx, WorkerExecCtx* pWorkerCtx) = nullptr;
			//! Callback used when mode is ParallelFor for half-open range [range.idxStart, range.idxEnd).
			void (*invokeParFn)(void* pCtx, ExecRange range, WorkerExecCtx& workerCtx) = nullptr;
			//! Optional dynamic item count callback for ParallelFor (overrides \a itemCnt when non-null).
			uint32_t (*itemCntFn)(void* pCtx) = nullptr;
			//! Static item count for ParallelFor when \a itemCntFn is null.
			uint32_t itemCnt = 0;
			//! Optional group-size hint for ParallelFor (0 = auto).
			uint32_t groupSize = 0;
			//! Execution mode (Serial, ParallelFor, or MainThread).
			ExecTaskMode mode = ExecTaskMode::Serial;
			//! Scheduler priority hint used when driven by World::sched().
			QueryExecType execType = QueryExecType::Parallel;
			//! Resource or component entity ids read by this task (copied on registration).
			std::span<const Entity> reads{};
			//! Resource or component entity ids written by this task (copied on registration).
			std::span<const Entity> writes{};
			//! When true, conflicting successors require a visibility boundary (phase commit) before preparing.
			bool structural = false;
		};

		//! Reusable compiled execution graph supporting Queries, Systems, and Custom Tasks in both push and pull modes.
		//!
		//! Unlike QueryJobBatch (which only accepts Query callbacks), ExecGraph compiles its DAG once (rebuilding on
		//! compile() / run() when the graph, registered query scheduling state, or component inheritance changes, or
		//! after invalidate()), reuses per-node QueryWork snapshots across frames with zero steady-state allocations,
		//! and supports:
		//! - **Push mode** (`run()`): drives `World::sched()` synchronously across phases using `ExecScope` and
		//!   batched submit/wait.
		//! - **Pull mode** (`phase_cnt()`, `phase_is_main_thread()`, `run_main_thread_phase()`, `prepare_phase()`):
		//!   exposes compiled phases, per-node `QueryWork` batch counts, and intra-phase dependency edges so external
		//!   threading systems (Taskflow, EnkiTS, TBB, custom frame graphs) can drive phases directly without `ecs::Sched`.
		//!
		//! All graph mutations and preparation are coordinator-only. Referenced Queries, System entities, task contexts,
		//! and the World must outlive the graph.
		class ExecGraph final {
		public:
			//! Outcome of compiling or running an ExecGraph.
			enum class Result : uint8_t {
				//! Compilation or synchronous run completed successfully.
				Completed,
				//! No nodes are registered in the graph.
				Empty,
				//! The graph is already running or the World is currently locked/frozen.
				Busy,
				//! Explicit dependencies or backward barrier crossings form a cycle.
				Cycle,
				//! A registered Query belongs to a different World than this graph.
				WrongWorld,
				//! A registered System entity is invalid/missing System_ or a Task lacks a required callback.
				InvalidNode,
				//! The installed ecs::Sched lacks required callbacks (add/add_par/submit/wait/del/dep).
				UnsupportedScheduler,
				//! A Query or System node rejected preparation (see failure() for details).
				PreparationFailed
			};

			//! Non-owning registration identifier, valid only for its originating ExecGraph lifetime.
			struct Handle {
				//! Owning ExecGraph pointer, or nullptr for an invalid handle.
				const ExecGraph* pOwner = nullptr;
				//! Zero-based node index within \a pOwner, or `(uint32_t)-1` when invalid.
				uint32_t idx = (uint32_t)-1;

				//! Returns whether this handle references a registered node.
				//! \return True when \a pOwner is non-null and \a idx is valid.
				GAIA_NODISCARD bool valid() const {
					return pOwner != nullptr && idx != (uint32_t)-1;
				}
			};

			//! Directed dependency edge descriptor.
			struct EdgeDesc {
				//! Prerequisite node handle.
				Handle first{};
				//! Dependent node handle.
				Handle second{};
				//! When true, prerequisite effects commit before dependent prepares; when false, orders payload only.
				bool visibility = true;
			};

			//! Query or system preparation rejection recorded by the latest compile(), run(), or prepare_phase().
			struct Failure {
				//! Handle of the node that rejected preparation (invalid if no preparation failure occurred).
				Handle handle{};
				//! Preparation status reported by the failing node.
				QueryJobStatus status = QueryJobStatus::Ready;
			};

			//! Metadata for one prepared node inside a parallel phase.
			struct PreparedPhaseNode {
				//! Global node index inside ExecGraph.
				uint32_t nodeIdx = (uint32_t)-1;
				//! Node kind (Query, System, or Task).
				ExecNodeKind kind = ExecNodeKind::Query;
				//! Schedulable item count (QueryWork::batch_cnt() for Query/System, 1 for Serial Task, itemCnt for ParallelFor).
				//! Zero means the node has no work to run this frame.
				uint32_t itemCnt = 0;
				//! Total matched entities for Query/System nodes; equals \a itemCnt for Task nodes.
				uint32_t entityCnt = 0;
				//! Optional group-size hint (0 = auto).
				uint32_t groupSize = 0;
				//! Execution mode / priority hint.
				QueryExecType execType = QueryExecType::Default;
				//! Non-null for Query and System nodes, allowing external schedulers to inspect batch_rows() / batch_chunk().
				const QueryWork* pWork = nullptr;
			};

			//! Directed intra-phase dependency between two phase-local node indices.
			struct PhaseDepEdge {
				//! Prerequisite index into PreparedPhase::nodes().
				uint32_t firstLocalIdx = 0;
				//! Dependent index into PreparedPhase::nodes().
				uint32_t secondLocalIdx = 0;
			};

			//! Non-owning view of one prepared parallel phase for external pull schedulers.
			//! Valid until the enclosing ExecScope commits or the next prepare_phase() / run() call.
			class PreparedPhase final {
				friend class ExecGraph;

				const ExecGraph* m_pGraph = nullptr;
				uint32_t m_phaseIdx = (uint32_t)-1;
				std::span<const PreparedPhaseNode> m_nodes{};
				std::span<const PhaseDepEdge> m_deps{};

			public:
				//! Constructs an empty prepared-phase view.
				PreparedPhase() = default;

				//! Returns the phase index within the owning ExecGraph.
				//! \return Compiled phase index, or `(uint32_t)-1` when empty.
				GAIA_NODISCARD uint32_t phase_idx() const {
					return m_phaseIdx;
				}

				//! Returns all prepared nodes in this phase, in deterministic topological order.
				//! \return Read-only span of prepared node descriptors.
				GAIA_NODISCARD std::span<const PreparedPhaseNode> nodes() const {
					return m_nodes;
				}

				//! Returns deduplicated intra-phase DAG dependency edges between local node indices.
				//! \return Read-only span of intra-phase dependency edges.
				GAIA_NODISCARD std::span<const PhaseDepEdge> deps() const {
					return m_deps;
				}

				//! Worker-safe execution of [range.idxStart, range.idxEnd) for local node \a localNodeIdx on any thread.
				//! \param localNodeIdx Index into nodes().
				//! \param range Half-open item range [idxStart, idxEnd) within [0, nodes()[localNodeIdx].itemCnt).
				//! \param workerCtx Private WorkerExecCtx owned by the calling worker thread.
				void run_range(uint32_t localNodeIdx, ExecRange range, WorkerExecCtx& workerCtx) const {
					GAIA_ASSERT(m_pGraph != nullptr);
					m_pGraph->run_prepared_node(localNodeIdx, range, workerCtx);
				}

				//! Worker-safe execution of all items [0, itemCnt) for local node \a localNodeIdx on one worker.
				//! \param localNodeIdx Index into nodes().
				//! \param workerCtx Private WorkerExecCtx owned by the calling worker thread.
				void run_node(uint32_t localNodeIdx, WorkerExecCtx& workerCtx) const {
					GAIA_ASSERT(localNodeIdx < m_nodes.size());
					const auto count = m_nodes[localNodeIdx].itemCnt;
					if (count != 0)
						run_range(localNodeIdx, ExecRange{0, count}, workerCtx);
				}
			};

		private:
			struct Node {
				ExecNodeKind kind = ExecNodeKind::Query;
				QueryExecType execType = QueryExecType::Default;
				uint32_t group = 0;

				// Query / System fields:
				Query* pQuery = nullptr;
				Entity systemEntity = EntityBad;
				QueryWork* pWork = nullptr;
				void* pCallbackCtx = nullptr;
				QueryJobStatus (*prepareQuery)(void* pCtx, Query& query, QueryWork& work, QueryPrepareDesc desc) = nullptr;
				void (*runQueryRange)(void* pCtx, const QueryWork& work, ExecRange range, WorkerExecCtx& workerCtx) = nullptr;
				void (*execMainThread)(void* pCtx, Query& query) = nullptr;
				void (*destroyCallback)(void* pCtx) = nullptr;

				// Custom Task fields:
				ExecTaskMode taskMode = ExecTaskMode::Serial;
				void* pTaskCtx = nullptr;
				void (*taskInvokeFn)(void* pCtx, WorkerExecCtx* pWorkerCtx) = nullptr;
				void (*taskInvokeParFn)(void* pCtx, ExecRange range, WorkerExecCtx& workerCtx) = nullptr;
				uint32_t (*taskItemCntFn)(void* pCtx) = nullptr;
				uint32_t taskItemCnt = 0;
				uint32_t taskGroupSize = 0;
				cnt::darray<Entity> taskReads;
				cnt::darray<Entity> taskWrites;
				bool taskStructural = false;
			};

			struct Edge {
				uint32_t first = 0;
				uint32_t second = 0;
				bool visibility = true;
			};

			struct PreparedRunner {
				uint32_t nodeIdx = (uint32_t)-1;
				uint32_t workOrder = 0;
#if GAIA_SYSTEMS_ENABLED
				SystemWorkBinding sysBinding{};
#endif
			};

			struct PushRunCtx {
				const ExecGraph* pGraph = nullptr;
				World* pWorld = nullptr;
				ExecPool* pPool = nullptr;
				const Sched* pSched = nullptr;
				uint32_t localNodeIdx = 0;
				uint32_t itemCnt = 0;
			};

			World& m_world;
			cnt::darray<Node> m_nodes;
			cnt::darray<Edge> m_edges;
			cnt::map<uint64_t, uint32_t> m_edgeIndex;
			cnt::darray<Edge> m_compiledEdges;

			// Compilation scratch & cached schedule tables:
			cnt::darray<uint32_t> m_order;
			cnt::darray<uint32_t> m_indegree;
			cnt::darray<uint32_t> m_phase;
			cnt::darray<uint32_t> m_head;
			cnt::darray<uint32_t> m_next;
			cnt::darray<uint32_t> m_ready;
			cnt::darray<uint32_t> m_phaseNodeOffsets;
			cnt::darray<uint32_t> m_phaseNodes;
			cnt::darray<uint8_t> m_phaseIsMainThread;
			cnt::darray<uint32_t> m_nodeLocalIdx;
			cnt::darray<uint8_t> m_nodeHasIntraPhaseSucc;
			cnt::darray<uint32_t> m_phaseEdgeOffsets;
			cnt::darray<PhaseDepEdge> m_phaseEdges;

			// Reused per-phase execution scratch (zero heap allocations in steady state):
			cnt::darray<PreparedPhaseNode> m_preparedNodes;
			cnt::darray<PreparedRunner> m_preparedRunners;
			cnt::darray<PushRunCtx> m_pushRunCtxs;
			cnt::darray<SchedToken> m_pushTokens;
			cnt::darray<uint8_t> m_pushHasToken;
			cnt::darray<SchedToken> m_pushValidTokens;
			cnt::darray<uint32_t> m_nodeSchedVersions;

			uint32_t m_group = 0;
			uint32_t m_planBaseVersion = 0;
			bool m_dirty = true;
			bool m_running = false;
			Failure m_failure{};

			void destroy_node_payloads() {
				for (auto& n: m_nodes) {
					if (n.destroyCallback != nullptr && n.pCallbackCtx != nullptr)
						n.destroyCallback(n.pCallbackCtx);
					if (n.pWork != nullptr)
						delete n.pWork;
				}
			}

			GAIA_NODISCARD bool valid_handle(Handle h) const {
				return h.pOwner == this && h.idx < m_nodes.size();
			}

			GAIA_NODISCARD Query* node_query_mut(const Node& node) const {
				if (node.kind == ExecNodeKind::Query)
					return node.pQuery;
#if GAIA_SYSTEMS_ENABLED
				if (node.kind == ExecNodeKind::System && m_world.valid(node.systemEntity) &&
						m_world.has(node.systemEntity, System)) {
					auto* pRuntime = m_world.systems().data_try(node.systemEntity);
					return pRuntime != nullptr ? &pRuntime->query : nullptr;
				}
#endif
				return nullptr;
			}

			GAIA_NODISCARD QueryExecType node_exec_type(const Node& node) const {
				if (node.kind == ExecNodeKind::Query)
					return node.execType;
#if GAIA_SYSTEMS_ENABLED
				if (node.kind == ExecNodeKind::System && m_world.valid(node.systemEntity) &&
						m_world.has(node.systemEntity, System)) {
					const auto* pRuntime = m_world.systems().data_try(node.systemEntity);
					return pRuntime != nullptr ? pRuntime->execType : node.execType;
				}
#endif
				return node.execType;
			}

			GAIA_NODISCARD bool node_is_main_thread(const Node& node) const {
				if (node.kind == ExecNodeKind::Task)
					return node.taskMode == ExecTaskMode::MainThread;
				if (auto* pQ = node_query_mut(node))
					return pQ->main_thread_required();
				return false;
			}

			GAIA_NODISCARD bool entity_ids_overlap(Entity a, Entity b) const {
				if (a == b)
					return true;
				if (a == EntityBad || b == EntityBad)
					return false;
				if (a == All || b == All)
					return true;
				if (a.pair() && b.pair()) {
					const auto ep = [](EntityId x, EntityId y) {
						return x == y || is_wildcard(x) || is_wildcard(y) || is_variable(x) || is_variable(y);
					};
					return ep((EntityId)a.id(), (EntityId)b.id()) && ep((EntityId)a.gen(), (EntityId)b.gen());
				}
				if (!a.pair() && !b.pair() && detail::world_has_component_bases(m_world))
					return detail::world_component_ids_alias(m_world, {a, b});
				return false;
			}

			GAIA_NODISCARD bool task_writes_overlap_query_changed(const Node& taskNode, Query& query) const {
				const auto changed = query.fetch().ctx().data.changed_view();
				if (changed.empty() || taskNode.taskWrites.empty())
					return false;
				for (const auto writeId: taskNode.taskWrites) {
					for (const auto changedId: changed) {
						if (entity_ids_overlap(writeId, changedId))
							return true;
					}
				}
				return false;
			}

			GAIA_NODISCARD bool task_writes_overlap_query_terms(const Node& taskNode, Query& query) const {
				const auto terms = query.fetch().ctx().data.terms_view();
				if (terms.empty() || taskNode.taskWrites.empty())
					return false;
				for (const auto writeId: taskNode.taskWrites) {
					for (const auto& term: terms) {
						if (term.id != EntityBad && entity_ids_overlap(writeId, term.id))
							return true;
					}
				}
				return false;
			}

			GAIA_NODISCARD bool classify_conflict(uint32_t aIdx, uint32_t bIdx, bool& outVisibility) const {
				const auto& nodeA = m_nodes[aIdx];
				const auto& nodeB = m_nodes[bIdx];
				outVisibility = false;

				auto* pQA = node_query_mut(nodeA);
				auto* pQB = node_query_mut(nodeB);

				// Query/System vs Query/System:
				if (pQA != nullptr && pQB != nullptr) {
					if (pQA->conflicts_for_visibility(*pQB)) {
						outVisibility = true;
						return true;
					}
					if (pQA->conflicts_with(*pQB)) {
						outVisibility = false;
						return true;
					}
					return false;
				}

				// Task A -> Query/System B:
				if (nodeA.kind == ExecNodeKind::Task && pQB != nullptr) {
					if (pQB->has_sort_by() && (!nodeA.taskWrites.empty() || !nodeA.taskReads.empty())) {
						outVisibility = true;
						return true;
					}
					if (task_writes_overlap_query_changed(nodeA, *pQB)) {
						outVisibility = true;
						return true;
					}
					if (nodeA.taskStructural && task_writes_overlap_query_terms(nodeA, *pQB)) {
						outVisibility = true;
						return true;
					}
					for (const auto writeId: nodeA.taskWrites) {
						if (pQB->access(writeId) != QueryAccess::None) {
							outVisibility = nodeA.taskStructural;
							return true;
						}
					}
					for (const auto readId: nodeA.taskReads) {
						if (pQB->access(readId) == QueryAccess::Write) {
							outVisibility = false;
							return true;
						}
					}
					return false;
				}

				// Query/System A -> Task B:
				if (pQA != nullptr && nodeB.kind == ExecNodeKind::Task) {
					if (pQA->has_sort_by() && (!nodeB.taskWrites.empty() || !nodeB.taskReads.empty())) {
						outVisibility = true;
						return true;
					}
					for (const auto writeId: nodeB.taskWrites) {
						if (pQA->access(writeId) != QueryAccess::None) {
							outVisibility = pQA->is_structural();
							return true;
						}
					}
					for (const auto readId: nodeB.taskReads) {
						if (pQA->access(readId) == QueryAccess::Write) {
							outVisibility = pQA->is_structural();
							return true;
						}
					}
					return false;
				}

				// Task A -> Task B:
				if (nodeA.kind == ExecNodeKind::Task && nodeB.kind == ExecNodeKind::Task) {
					for (const auto writeA: nodeA.taskWrites) {
						for (const auto readB: nodeB.taskReads) {
							if (entity_ids_overlap(writeA, readB)) {
								outVisibility = nodeA.taskStructural;
								return true;
							}
						}
						for (const auto writeB: nodeB.taskWrites) {
							if (entity_ids_overlap(writeA, writeB)) {
								outVisibility = nodeA.taskStructural;
								return true;
							}
						}
					}
					for (const auto readA: nodeA.taskReads) {
						for (const auto writeB: nodeB.taskWrites) {
							if (entity_ids_overlap(readA, writeB)) {
								outVisibility = false;
								return true;
							}
						}
					}
				}

				return false;
			}

			void build_adjacency() {
				m_head.resize(m_nodes.size());
				m_next.resize(m_compiledEdges.size());
				for (auto& head: m_head)
					head = (uint32_t)-1;
				for (uint32_t i = 0; i < m_compiledEdges.size(); ++i) {
					const auto a = m_compiledEdges[i].first;
					m_next[i] = m_head[a];
					m_head[a] = i;
				}
			}

			GAIA_NODISCARD bool compute_topo_order() {
				const auto n = (uint32_t)m_nodes.size();
				m_order.clear();
				m_ready.clear();
				m_indegree.resize(n);
				for (auto& deg: m_indegree)
					deg = 0;
				for (const auto& e: m_compiledEdges) {
					if (m_nodes[e.first].group > m_nodes[e.second].group)
						return false;
					++m_indegree[e.second];
				}

				build_adjacency();
				auto later = [&](uint32_t a, uint32_t b) {
					if (m_nodes[a].group != m_nodes[b].group)
						return m_nodes[a].group > m_nodes[b].group;
					return a > b;
				};

				for (uint32_t i = 0; i < n; ++i) {
					if (m_indegree[i] == 0)
						m_ready.push_back(i);
				}
				core::make_heap(m_ready, later);

				while (!m_ready.empty()) {
					core::pop_heap(m_ready, later);
					const auto a = m_ready.back();
					m_ready.pop_back();
					m_order.push_back(a);
					for (auto e = m_head[a]; e != (uint32_t)-1; e = m_next[e]) {
						const auto b = m_compiledEdges[e].second;
						if (--m_indegree[b] == 0) {
							m_ready.push_back(b);
							core::push_heap(m_ready, later);
						}
					}
				}

				return m_order.size() == n;
			}

			void run_prepared_node(uint32_t localNodeIdx, ExecRange range, WorkerExecCtx& workerCtx) const {
				GAIA_ASSERT(localNodeIdx < m_preparedNodes.size());
				GAIA_ASSERT(localNodeIdx < m_preparedRunners.size());
				if (range.idxStart >= range.idxEnd)
					return;

				const auto& runner = m_preparedRunners[localNodeIdx];
				const auto& node = m_nodes[runner.nodeIdx];

				if (node.kind == ExecNodeKind::Query) {
					node.runQueryRange(node.pCallbackCtx, *node.pWork, range, workerCtx);
					return;
				}

#if GAIA_SYSTEMS_ENABLED
				if (node.kind == ExecNodeKind::System) {
					if (runner.sysBinding.runRange != nullptr)
						runner.sysBinding.runRange(runner.sysBinding.pInvokeCtx, *node.pWork, range, workerCtx);
					return;
				}
#endif

				if (node.kind == ExecNodeKind::Task) {
					WorkerBind bind(workerCtx, (uint64_t(runner.workOrder) << 32) | uint64_t(range.idxStart));
					if (node.taskMode == ExecTaskMode::ParallelFor) {
						if (node.taskInvokeParFn != nullptr)
							node.taskInvokeParFn(node.pTaskCtx, range, workerCtx);
					} else if (node.taskInvokeFn != nullptr) {
						node.taskInvokeFn(node.pTaskCtx, &workerCtx);
					}
				}
			}

			static void push_invoke_serial(void* pCtx) {
				const auto& ctx = *static_cast<const PushRunCtx*>(pCtx);
				const auto workerIdx = sched_worker_idx(*ctx.pSched);
				auto lease = detail::exec_worker_acquire(*ctx.pWorld, *ctx.pPool, workerIdx);
				ctx.pGraph->run_prepared_node(ctx.localNodeIdx, ExecRange{0, ctx.itemCnt}, *lease.pCtx);
				detail::exec_worker_release(lease);
			}

			static void push_invoke_par(void* pCtx, uint32_t idxStart, uint32_t idxEnd) {
				const auto& ctx = *static_cast<const PushRunCtx*>(pCtx);
				const auto workerIdx = sched_worker_idx(*ctx.pSched);
				auto lease = detail::exec_worker_acquire(*ctx.pWorld, *ctx.pPool, workerIdx);
				ctx.pGraph->run_prepared_node(ctx.localNodeIdx, ExecRange{idxStart, idxEnd}, *lease.pCtx);
				detail::exec_worker_release(lease);
			}

			GAIA_NODISCARD bool plan_fresh(uint32_t currBaseVersion) const {
				if (m_dirty || m_planBaseVersion != currBaseVersion || m_nodeSchedVersions.size() != m_nodes.size())
					return false;
				for (uint32_t i = 0, n = (uint32_t)m_nodes.size(); i < n; ++i) {
					const auto& node = m_nodes[i];
					if (node.kind == ExecNodeKind::Task)
						continue;
					const auto* pQ = node_query_mut(node);
					if (pQ == nullptr || pQ->sched_version() != m_nodeSchedVersions[i])
						return false;
				}
				return true;
			}

			void run_main_thread_phase_inter(uint32_t phaseIdx) {
				const uint32_t begin = m_phaseNodeOffsets[phaseIdx];
				[[maybe_unused]] const uint32_t end = m_phaseNodeOffsets[phaseIdx + 1];
				GAIA_ASSERT(end == begin + 1);
				const auto& node = m_nodes[m_phaseNodes[begin]];

				if (node.kind == ExecNodeKind::Query) {
					node.execMainThread(node.pCallbackCtx, *node.pQuery);
					return;
				}
#if GAIA_SYSTEMS_ENABLED
				if (node.kind == ExecNodeKind::System) {
					if (!m_world.valid(node.systemEntity) || !m_world.has(node.systemEntity, System) ||
							m_world.systems().data_try(node.systemEntity) == nullptr ||
							!m_world.enabled_hierarchy(node.systemEntity, ChildOf))
						return;
					auto ss = m_world.acc_mut(node.systemEntity);
					ss.smut<System_>().exec(m_world);
					return;
				}
#endif
				if (node.kind == ExecNodeKind::Task && node.taskInvokeFn != nullptr)
					node.taskInvokeFn(node.pTaskCtx, nullptr);
			}

			QueryJobStatus prepare_phase_inter(uint32_t phaseIdx, ExecScope& scope) {
				const uint32_t begin = m_phaseNodeOffsets[phaseIdx];
				const uint32_t end = m_phaseNodeOffsets[phaseIdx + 1];
				const uint32_t count = end - begin;

				m_preparedNodes.resize(count);
				m_preparedRunners.resize(count);

				for (uint32_t localIdx = 0; localIdx < count; ++localIdx) {
					const uint32_t nodeIdx = m_phaseNodes[begin + localIdx];
					auto& node = m_nodes[nodeIdx];
					auto& outNode = m_preparedNodes[localIdx];
					auto& outRunner = m_preparedRunners[localIdx];

					outNode = {};
					outNode.nodeIdx = nodeIdx;
					outNode.kind = node.kind;
					outRunner = {};
					outRunner.nodeIdx = nodeIdx;

					if (node.kind == ExecNodeKind::Query) {
						outNode.execType = node.execType;
						outNode.pWork = node.pWork;
						const auto status =
								node.prepareQuery(node.pCallbackCtx, *node.pQuery, *node.pWork, QueryPrepareDesc{});
						if (status != QueryJobStatus::Ready && status != QueryJobStatus::Empty) {
							m_failure = {{this, nodeIdx}, status};
							return status;
						}
						if (status == QueryJobStatus::Ready) {
							outNode.itemCnt = node.pWork->batch_cnt();
							outNode.entityCnt = node.pWork->entity_cnt();
							outRunner.workOrder = node.pWork->work_order();
						}
					}
#if GAIA_SYSTEMS_ENABLED
					else if (node.kind == ExecNodeKind::System) {
						outNode.pWork = node.pWork;
						auto* pRuntime = m_world.systems().data_try(node.systemEntity);
						if (!m_world.valid(node.systemEntity) || !m_world.has(node.systemEntity, System) || pRuntime == nullptr ||
								!m_world.enabled_hierarchy(node.systemEntity, ChildOf)) {
							node.pWork->reset();
							continue;
						}
						auto ss = m_world.acc_mut(node.systemEntity);
						auto& sys = ss.smut<System_>();
						outNode.execType = pRuntime->execType;
						outRunner.sysBinding = {};
						outRunner.sysBinding.pWork = node.pWork;
						outRunner.sysBinding.prepareDesc = QueryPrepareDesc{};
						const auto status = sys.prepare_work(m_world, outRunner.sysBinding);
						if (status != QueryJobStatus::Ready && status != QueryJobStatus::Empty) {
							m_failure = {{this, nodeIdx}, status};
							return status;
						}
						if (status == QueryJobStatus::Ready) {
							outNode.itemCnt = node.pWork->batch_cnt();
							outNode.entityCnt = node.pWork->entity_cnt();
							outRunner.workOrder = node.pWork->work_order();
						}
					}
#endif
					else if (node.kind == ExecNodeKind::Task) {
						outNode.execType = node.execType;
						outNode.groupSize = node.taskGroupSize;
						outRunner.workOrder = scope.next_work_order();
						if (node.taskMode == ExecTaskMode::ParallelFor) {
							const uint32_t items =
									node.taskItemCntFn != nullptr ? node.taskItemCntFn(node.pTaskCtx) : node.taskItemCnt;
							outNode.itemCnt = items;
							outNode.entityCnt = items;
						} else {
							outNode.itemCnt = node.taskInvokeFn != nullptr ? 1U : 0U;
							outNode.entityCnt = outNode.itemCnt;
						}
					}
				}

				return QueryJobStatus::Ready;
			}

		public:
			//! Creates an empty execution graph bound to \a world.
			//! \param world World used by all nodes in this graph.
			explicit ExecGraph(World& world): m_world(world) {}

			//! Destroys the graph and releases all retained callbacks and QueryWork snapshots.
			~ExecGraph() {
				destroy_node_payloads();
			}

			ExecGraph(const ExecGraph&) = delete;
			ExecGraph(ExecGraph&&) = delete;
			ExecGraph& operator=(const ExecGraph&) = delete;
			ExecGraph& operator=(ExecGraph&&) = delete;

			//! Registers a Query and callback node. Marks the graph dirty for recompilation.
			//! \tparam Func Copyable query callback type (Iter& or typed component signature).
			//! \param query Non-owning, stable Query reference.
			//! \param func Callback copied into graph storage and reused across runs without per-frame allocation.
			//! \param mode Execution mode (Default, Parallel, ParallelPerf, or ParallelEff).
			//! \return Handle to the registered node, or an invalid handle if called during run().
			template <typename Func>
			Handle add_query(Query& query, Func func, QueryExecType mode = QueryExecType::Default) {
				if (m_running)
					return {};

				auto* pRetained = new Func(GAIA_MOV(func));
				auto* pWork = new QueryWork();
				const auto idx = (uint32_t)m_nodes.size();

				Node node{};
				node.kind = ExecNodeKind::Query;
				node.execType = mode;
				node.group = m_group;
				node.pQuery = &query;
				node.pWork = pWork;
				node.pCallbackCtx = pRetained;
				node.prepareQuery = [](void*, Query& q, QueryWork& w, QueryPrepareDesc desc) -> QueryJobStatus {
					if constexpr (detail::is_query_iter_callback_v<Func>)
						return w.prepare(q, desc);
					else
						return w.template prepare_typed<Func>(q, desc);
				};
				node.runQueryRange = [](void* p, const QueryWork& w, ExecRange range, WorkerExecCtx& workerCtx) {
					if constexpr (std::is_copy_constructible_v<Func>) {
						auto callback = *static_cast<const Func*>(p);
						w.run_range(range, workerCtx, callback);
					} else {
						w.run_range(range, workerCtx, *static_cast<Func*>(p));
					}
				};
				node.execMainThread = [](void* p, Query& q) {
					auto callback = *static_cast<Func*>(p);
					q.each(callback, QueryExecType::Default);
				};
				node.destroyCallback = [](void* p) {
					delete static_cast<Func*>(p);
				};

				m_nodes.push_back(GAIA_MOV(node));
				m_dirty = true;
				return {this, idx};
			}

#if GAIA_SYSTEMS_ENABLED
			//! Registers an existing ECS System entity node. Marks the graph dirty for recompilation.
			//! \param systemEntity Entity carrying a System_ component in this graph's World.
			//! \return Handle to the registered node, or an invalid handle if called during run().
			Handle add_system(Entity systemEntity) {
				if (m_running)
					return {};

				auto* pWork = new QueryWork();
				const auto idx = (uint32_t)m_nodes.size();

				Node node{};
				node.kind = ExecNodeKind::System;
				node.group = m_group;
				node.systemEntity = systemEntity;
				node.pWork = pWork;

				m_nodes.push_back(GAIA_MOV(node));
				m_dirty = true;
				return {this, idx};
			}
#endif

			//! Registers a custom serial, parallel-for, or main-thread task node. Marks the graph dirty.
			//! \param desc Task callbacks, mode, and explicit resource reads/writes.
			//! \return Handle to the registered node, or an invalid handle if called during run().
			Handle add_task(const ExecTaskDesc& desc) {
				if (m_running)
					return {};

				const auto idx = (uint32_t)m_nodes.size();

				Node node{};
				node.kind = ExecNodeKind::Task;
				node.execType = desc.execType;
				node.group = m_group;
				node.taskMode = desc.mode;
				node.pTaskCtx = desc.pCtx;
				node.taskInvokeFn = desc.invokeFn;
				node.taskInvokeParFn = desc.invokeParFn;
				node.taskItemCntFn = desc.itemCntFn;
				node.taskItemCnt = desc.itemCnt;
				node.taskGroupSize = desc.groupSize;
				node.taskStructural = desc.structural;
				node.taskReads.reserve((uint32_t)desc.reads.size());
				for (const auto id: desc.reads)
					node.taskReads.push_back(id);
				node.taskWrites.reserve((uint32_t)desc.writes.size());
				for (const auto id: desc.writes)
					node.taskWrites.push_back(id);

				m_nodes.push_back(GAIA_MOV(node));
				m_dirty = true;
				return {this, idx};
			}

			//! Records an explicit directed dependency edge (visibility or payload depending on \a edge.visibility).
			//! \param edge Dependency descriptor with prerequisite, dependent, and visibility flag.
			//! \return False for invalid handles or during an active run().
			bool dep(EdgeDesc edge) {
				if (m_running || !valid_handle(edge.first) || !valid_handle(edge.second))
					return false;
				const uint64_t key = ((uint64_t)edge.first.idx << 32) | (uint64_t)edge.second.idx;
				const auto res = m_edgeIndex.try_emplace(key, (uint32_t)m_edges.size());
				if (!res.second) {
					auto& existing = m_edges[res.first->second];
					if (edge.visibility && !existing.visibility) {
						existing.visibility = true;
						m_dirty = true;
					}
					return true;
				}
				m_edges.push_back({edge.first.idx, edge.second.idx, edge.visibility});
				m_dirty = true;
				return true;
			}

			//! Records a payload-only dependency edge (both nodes may prepare in the same ExecScope).
			//! \param edge Dependency descriptor (\a visibility is forced to false).
			//! \return False for invalid handles or during an active run().
			bool dep_payload(EdgeDesc edge) {
				edge.visibility = false;
				return dep(edge);
			}

			//! Starts a new barrier group whose phases execute only after all preceding groups commit.
			//! \return False during an active run().
			bool barrier() {
				if (m_running)
					return false;
				++m_group;
				m_dirty = true;
				return true;
			}

			//! Marks the compiled schedule dirty so the next compile() / run() recomputes conflict edges and phases.
			//! Query scheduling mutations, query replacements, and component-inheritance changes are detected automatically
			//! on compile() / run(); call this to force a rebuild manually.
			void invalidate() {
				if (!m_running)
					m_dirty = true;
			}

			//! Removes all registered nodes and edges while retaining scratch buffer capacity.
			void clear() {
				if (m_running)
					return;
				destroy_node_payloads();
				m_nodes.clear();
				m_edges.clear();
				m_edgeIndex.clear();
				m_compiledEdges.clear();
				m_phaseNodeOffsets.clear();
				m_phaseNodes.clear();
				m_phaseIsMainThread.clear();
				m_phaseEdgeOffsets.clear();
				m_phaseEdges.clear();
				m_nodeSchedVersions.clear();
				m_group = 0;
				m_planBaseVersion = 0;
				m_dirty = true;
				m_failure = {};
			}

			//! Returns whether the graph is currently compiled and up to date.
			//! \return True when compile() has succeeded and no graph, query sched_version(), or component-inheritance changes
			//! occurred since.
			GAIA_NODISCARD bool compiled() const {
				return plan_fresh(detail::world_component_base_version(m_world));
			}

			//! Returns the total number of registered nodes.
			//! \return Registered node count.
			GAIA_NODISCARD uint32_t node_cnt() const {
				return (uint32_t)m_nodes.size();
			}

			//! Returns the number of compiled phases (valid after compile() returns Result::Completed).
			//! \return Compiled phase count.
			GAIA_NODISCARD uint32_t phase_cnt() const {
				return (uint32_t)m_phaseIsMainThread.size();
			}

			//! Returns whether compiled phase \a phaseIdx is an exclusive main-thread phase.
			//! \param phaseIdx Compiled phase index in `[0, phase_cnt())`.
			//! \return True if the phase runs a single main-thread node on the coordinator; false for a parallel phase.
			GAIA_NODISCARD bool phase_is_main_thread(uint32_t phaseIdx) const {
				GAIA_ASSERT(phaseIdx < m_phaseIsMainThread.size());
				return m_phaseIsMainThread[phaseIdx] != 0;
			}

			//! Returns the latest preparation failure diagnostic.
			//! \return Failure handle and QueryJobStatus from the latest compile(), run(), or prepare_phase().
			GAIA_NODISCARD Failure failure() const {
				return m_failure;
			}

			//! Compiles topological order, inferred conflict edges, and phase buckets.
			//! Steady-state calls when the graph, node sched_version() values, and component-inheritance version are unchanged
			//! skip rebuilding with zero allocations.
			//! \return Completed, Empty, Cycle, WrongWorld, InvalidNode, or PreparationFailed.
			Result compile() {
				if (m_running)
					return Result::Busy;
				const uint32_t currBaseVersion = detail::world_component_base_version(m_world);
				if (m_nodes.empty()) {
					m_phaseNodeOffsets.clear();
					m_phaseNodes.clear();
					m_phaseIsMainThread.clear();
					m_phaseEdgeOffsets.clear();
					m_phaseEdges.clear();
					m_nodeSchedVersions.clear();
					m_planBaseVersion = currBaseVersion;
					m_dirty = false;
					return Result::Empty;
				}
				if (plan_fresh(currBaseVersion))
					return Result::Completed;

				m_failure = {};
				const auto n = (uint32_t)m_nodes.size();

				// Validate nodes before sorting/inferring conflicts.
				for (uint32_t i = 0; i < n; ++i) {
					const auto& node = m_nodes[i];
					if (node.kind == ExecNodeKind::Query) {
						if (node.execType != QueryExecType::Default && node.execType != QueryExecType::Parallel &&
								node.execType != QueryExecType::ParallelPerf && node.execType != QueryExecType::ParallelEff) {
							m_failure = {{this, i}, QueryJobStatus::InvalidMode};
							return Result::PreparationFailed;
						}
						if (node.pQuery == nullptr || node.pQuery->fetch().world() != &m_world)
							return Result::WrongWorld;
					}
#if GAIA_SYSTEMS_ENABLED
					else if (node.kind == ExecNodeKind::System) {
						if (!m_world.valid(node.systemEntity) || !m_world.has(node.systemEntity, System) ||
								m_world.systems().data_try(node.systemEntity) == nullptr)
							return Result::InvalidNode;
						const auto mode = node_exec_type(node);
						if (mode != QueryExecType::Default && mode != QueryExecType::Parallel &&
								mode != QueryExecType::ParallelPerf && mode != QueryExecType::ParallelEff) {
							m_failure = {{this, i}, QueryJobStatus::InvalidMode};
							return Result::PreparationFailed;
						}
					}
#endif
					else if (node.kind == ExecNodeKind::Task) {
						if (node.taskMode == ExecTaskMode::ParallelFor && node.taskInvokeParFn == nullptr)
							return Result::InvalidNode;
						if (node.taskMode != ExecTaskMode::ParallelFor && node.taskInvokeFn == nullptr)
							return Result::InvalidNode;
					}
				}

				m_compiledEdges = m_edges;
				if (!compute_topo_order())
					return Result::Cycle;

				// Infer payload & visibility conflicts within each barrier group using topological order.
				for (uint32_t i = 0; i < n; ++i) {
					for (uint32_t j = i + 1; j < n; ++j) {
						const auto a = m_order[i];
						const auto b = m_order[j];
						if (m_nodes[a].group != m_nodes[b].group)
							break;
						bool visibility = false;
						if (classify_conflict(a, b, visibility))
							m_compiledEdges.push_back({a, b, visibility});
					}
				}

				build_adjacency();
				m_phase.resize(n);
				for (auto& p: m_phase)
					p = 0;

				uint32_t maxPhase = 0;
				uint32_t floor = 0;
				uint32_t group = m_nodes[m_order[0]].group;
				for (const auto a: m_order) {
					if (group != m_nodes[a].group) {
						floor = maxPhase + 1;
						group = m_nodes[a].group;
					}
					const bool isMain = node_is_main_thread(m_nodes[a]);
					if (isMain)
						floor = maxPhase + 1;
					m_phase[a] = core::get_max(m_phase[a], floor);
					maxPhase = core::get_max(maxPhase, m_phase[a]);
					if (isMain)
						floor = maxPhase + 1;

					for (auto e = m_head[a]; e != (uint32_t)-1; e = m_next[e]) {
						const auto& edge = m_compiledEdges[e];
						m_phase[edge.second] = core::get_max(m_phase[edge.second], m_phase[a] + (uint32_t)edge.visibility);
					}
				}

				// Compact non-empty phases so external schedulers never see empty phase slots.
				const uint32_t rawPhaseCount = maxPhase + 1;
				m_indegree.resize(rawPhaseCount);
				for (auto& c: m_indegree)
					c = 0;
				for (const auto a: m_order)
					++m_indegree[m_phase[a]];

				// Remap raw phase -> compact phase index in-place inside m_indegree.
				uint32_t compactPhaseCount = 0;
				for (uint32_t p = 0; p < rawPhaseCount; ++p)
					m_indegree[p] = m_indegree[p] != 0 ? compactPhaseCount++ : (uint32_t)-1;
				for (uint32_t i = 0; i < n; ++i)
					m_phase[i] = m_indegree[m_phase[i]];

				// Build compact per-phase node table.
				m_phaseNodeOffsets.resize(compactPhaseCount + 1);
				m_phaseIsMainThread.resize(compactPhaseCount);
				for (uint32_t p = 0; p <= compactPhaseCount; ++p)
					m_phaseNodeOffsets[p] = 0;
				for (uint32_t p = 0; p < compactPhaseCount; ++p)
					m_phaseIsMainThread[p] = 0;

				for (const auto a: m_order)
					++m_phaseNodeOffsets[m_phase[a] + 1];
				for (uint32_t p = 0; p < compactPhaseCount; ++p)
					m_phaseNodeOffsets[p + 1] += m_phaseNodeOffsets[p];

				m_phaseNodes.resize(n);
				m_nodeLocalIdx.resize(n);
				m_ready.resize(compactPhaseCount);
				for (uint32_t p = 0; p < compactPhaseCount; ++p)
					m_ready[p] = m_phaseNodeOffsets[p];

				for (const auto a: m_order) {
					const auto p = m_phase[a];
					const auto pos = m_ready[p]++;
					m_phaseNodes[pos] = a;
					m_nodeLocalIdx[a] = pos - m_phaseNodeOffsets[p];
					if (node_is_main_thread(m_nodes[a]))
						m_phaseIsMainThread[p] = 1;
				}

				// Build deduplicated intra-phase edge table.
				m_phaseEdgeOffsets.resize(compactPhaseCount + 1);
				m_phaseEdges.clear();
				m_nodeHasIntraPhaseSucc.resize(n);
				for (auto& flag: m_nodeHasIntraPhaseSucc)
					flag = 0;

				m_indegree.resize(n);
				for (auto& stamp: m_indegree)
					stamp = (uint32_t)-1;

				m_phaseEdgeOffsets[0] = 0;
				for (uint32_t p = 0; p < compactPhaseCount; ++p) {
					const uint32_t begin = m_phaseNodeOffsets[p];
					const uint32_t end = m_phaseNodeOffsets[p + 1];
					for (uint32_t idx = begin; idx < end; ++idx) {
						const uint32_t a = m_phaseNodes[idx];
						for (auto e = m_head[a]; e != (uint32_t)-1; e = m_next[e]) {
							const uint32_t b = m_compiledEdges[e].second;
							if (m_phase[b] == p && m_indegree[b] != a) {
								m_indegree[b] = a;
								m_nodeHasIntraPhaseSucc[a] = 1;
								m_phaseEdges.push_back({m_nodeLocalIdx[a], m_nodeLocalIdx[b]});
							}
						}
					}
					m_phaseEdgeOffsets[p + 1] = (uint32_t)m_phaseEdges.size();
				}

				m_nodeSchedVersions.resize(n);
				for (uint32_t i = 0; i < n; ++i) {
					const auto* pQ = node_query_mut(m_nodes[i]);
					m_nodeSchedVersions[i] = pQ != nullptr ? pQ->sched_version() : 0U;
				}
				m_planBaseVersion = currBaseVersion;
				m_dirty = false;
				return Result::Completed;
			}

			//! Pull mode: executes an exclusive main-thread phase synchronously on the coordinator.
			//! Must be called outside any ExecScope after compile().
			//! \param phaseIdx Compiled phase index where phase_is_main_thread(phaseIdx) is true.
			//! \return Completed, Busy, or InvalidNode.
			//! \note Query and Is-relation changes made since compile() are ignored until the next compile(). Rebuilding here
			//! would renumber phases while the caller is stepping through them.
			Result run_main_thread_phase(uint32_t phaseIdx) {
				if (m_dirty) {
					const auto res = compile();
					if (res != Result::Completed)
						return res;
				}
				if (phaseIdx >= phase_cnt() || !phase_is_main_thread(phaseIdx))
					return Result::InvalidNode;
				if (m_running || m_world.locked() || m_world.m_execScope != nullptr || m_world.m_deferredExecCount != 0)
					return Result::Busy;

				m_running = true;
				struct RunGuard {
					bool& flag;
					~RunGuard() {
						flag = false;
					}
				} guard{m_running};

				run_main_thread_phase_inter(phaseIdx);
				return Result::Completed;
			}

			//! Pull mode: prepares all nodes in parallel phase \a phaseIdx inside an active coordinator ExecScope.
			//! External schedulers then inspect \a outPhase.nodes() / \a outPhase.deps() and dispatch
			//! \a outPhase.run_range() across their own threads before calling scope.commit().
			//! \param phaseIdx Compiled parallel phase index where phase_is_main_thread(phaseIdx) is false.
			//! \param scope Active ExecScope opened on this graph's World.
			//! \param outPhase Output view of prepared phase nodes and intra-phase DAG dependencies.
			//! \return QueryJobStatus::Ready on success, or an error status recorded in failure().
			QueryJobStatus prepare_phase(uint32_t phaseIdx, ExecScope& scope, PreparedPhase& outPhase) {
				outPhase = {};
				GAIA_ASSERT(!m_running && "ExecGraph::prepare_phase() cannot re-enter while running");
				GAIA_ASSERT(!m_dirty && "Call ExecGraph::compile() before prepare_phase()");
				GAIA_ASSERT(phaseIdx < phase_cnt());
				GAIA_ASSERT(!phase_is_main_thread(phaseIdx));
				GAIA_ASSERT(scope.world() == &m_world);
				if (m_running || m_dirty || phaseIdx >= phase_cnt() || phase_is_main_thread(phaseIdx) ||
						scope.world() != &m_world)
					return QueryJobStatus::InvalidMode;

				m_failure = {};
				const auto status = prepare_phase_inter(phaseIdx, scope);
				if (status != QueryJobStatus::Ready)
					return status;

				const uint32_t edgeBegin = m_phaseEdgeOffsets[phaseIdx];
				const uint32_t edgeEnd = m_phaseEdgeOffsets[phaseIdx + 1];
				outPhase.m_pGraph = this;
				outPhase.m_phaseIdx = phaseIdx;
				outPhase.m_nodes = {m_preparedNodes.data(), m_preparedNodes.size()};
				outPhase.m_deps = {m_phaseEdges.data() + edgeBegin, edgeEnd - edgeBegin};
				return QueryJobStatus::Ready;
			}

			//! Push mode: compiles if stale and executes all phases synchronously via World::sched().
			//! Zero heap allocations occur in steady state across frames.
			//! \return Completed, Empty, Busy, Cycle, WrongWorld, InvalidNode, UnsupportedScheduler, or PreparationFailed.
			Result run() {
				if (m_running || m_world.locked() || m_world.m_execScope != nullptr || m_world.m_deferredExecCount != 0)
					return Result::Busy;

				const auto compileRes = compile();
				if (compileRes != Result::Completed)
					return compileRes;

				const auto& s = m_world.sched();
				// Verify scheduler capabilities for all non-main-thread nodes before preparing any phase.
				bool hasAnyParallelPhase = false;
				for (uint32_t i = 0; i < m_nodes.size(); ++i) {
					const auto& node = m_nodes[i];
					if (node_is_main_thread(node))
						continue;
					hasAnyParallelPhase = true;
					const bool needsPar = (node.kind == ExecNodeKind::Task)
																		? (node.taskMode == ExecTaskMode::ParallelFor)
																		: (node_exec_type(node) != QueryExecType::Default);
					if (s.submit == nullptr || s.wait == nullptr || s.del == nullptr ||
							(needsPar ? (s.add_par == nullptr) : (s.add == nullptr)))
						return Result::UnsupportedScheduler;
				}
				if (hasAnyParallelPhase && !m_phaseEdges.empty() && s.dep == nullptr)
					return Result::UnsupportedScheduler;

				m_running = true;
				struct RunGuard {
					bool& flag;
					~RunGuard() {
						flag = false;
					}
				} guard{m_running};

				m_failure = {};
				const uint32_t totalPhases = phase_cnt();
				for (uint32_t p = 0; p < totalPhases; ++p) {
					if (m_phaseIsMainThread[p] != 0) {
						run_main_thread_phase_inter(p);
						continue;
					}

					ExecScope scope(m_world);
					const auto prepStatus = prepare_phase_inter(p, scope);
					if (prepStatus != QueryJobStatus::Ready) {
						scope.commit();
						return Result::PreparationFailed;
					}

					const auto localCount = (uint32_t)m_preparedNodes.size();
					m_pushRunCtxs.resize(localCount);
					m_pushTokens.resize(localCount);
					m_pushHasToken.resize(localCount);
					m_pushValidTokens.clear();

					for (uint32_t localIdx = 0; localIdx < localCount; ++localIdx) {
						const auto& prep = m_preparedNodes[localIdx];
						const auto& node = m_nodes[prep.nodeIdx];
						m_pushTokens[localIdx] = SchedToken{};
						m_pushHasToken[localIdx] = 0;

						if (prep.itemCnt == 0) {
							// Retain a lightweight junction only when intra-phase successors depend on this node.
							if (m_nodeHasIntraPhaseSucc[prep.nodeIdx] != 0) {
								if (s.add != nullptr) {
									SchedTaskDesc desc{};
									desc.invoke = [](void*) {};
									m_pushTokens[localIdx] = s.add(s.pCtx, &desc);
									m_pushHasToken[localIdx] = 1;
								} else {
									SchedParDesc desc{};
									desc.invoke = [](void*, uint32_t, uint32_t) {};
									desc.itemCount = 1;
									desc.groupSize = 1;
									desc.execType = prep.execType;
									m_pushTokens[localIdx] = s.add_par(s.pCtx, &desc);
									m_pushHasToken[localIdx] = 1;
								}
							}
							continue;
						}

						auto& rctx = m_pushRunCtxs[localIdx];
						rctx.pGraph = this;
						rctx.pWorld = &m_world;
						rctx.pPool = &scope.pool();
						rctx.pSched = &s;
						rctx.localNodeIdx = localIdx;
						rctx.itemCnt = prep.itemCnt;

						const bool usePar = (node.kind == ExecNodeKind::Task)
																		? (node.taskMode == ExecTaskMode::ParallelFor)
																		: (prep.execType != QueryExecType::Default);
						if (usePar) {
							SchedParDesc desc{};
							desc.pCtx = &rctx;
							desc.invoke = &ExecGraph::push_invoke_par;
							desc.itemCount = prep.itemCnt;
							desc.groupSize = prep.groupSize;
							desc.execType = prep.execType;
							m_pushTokens[localIdx] = s.add_par(s.pCtx, &desc);
							m_pushHasToken[localIdx] = 1;
						} else {
							SchedTaskDesc desc{};
							desc.pCtx = &rctx;
							desc.invoke = &ExecGraph::push_invoke_serial;
							m_pushTokens[localIdx] = s.add(s.pCtx, &desc);
							m_pushHasToken[localIdx] = 1;
						}
					}

					const uint32_t edgeBegin = m_phaseEdgeOffsets[p];
					const uint32_t edgeEnd = m_phaseEdgeOffsets[p + 1];
					for (uint32_t e = edgeBegin; e < edgeEnd; ++e) {
						const auto& edge = m_phaseEdges[e];
						if (m_pushHasToken[edge.firstLocalIdx] != 0 && m_pushHasToken[edge.secondLocalIdx] != 0)
							s.dep(s.pCtx, m_pushTokens[edge.firstLocalIdx], m_pushTokens[edge.secondLocalIdx]);
					}

					for (uint32_t localIdx = 0; localIdx < localCount; ++localIdx) {
						if (m_pushHasToken[localIdx] != 0)
							m_pushValidTokens.push_back(m_pushTokens[localIdx]);
					}

					if (!m_pushValidTokens.empty()) {
						sched_submit_n(s, m_pushValidTokens.data(), (uint32_t)m_pushValidTokens.size());
						sched_wait_n(s, m_pushValidTokens.data(), (uint32_t)m_pushValidTokens.size());
						for (const auto& tok: m_pushValidTokens)
							s.del(s.pCtx, tok);
					}

					[[maybe_unused]] const bool committed = scope.commit();
					GAIA_ASSERT(committed);
				}

				return Result::Completed;
			}
		};
	} // namespace ecs
} // namespace gaia
