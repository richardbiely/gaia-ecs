#pragma once
#include "gaia/config/config.h"

#include "gaia/ecs/exec_dag_planner.h"
#include "gaia/ecs/world.h"

namespace gaia {
	namespace ecs {
		//! Reusable coordinator-owned execution graph. Registration copies callbacks, but retains non-owning query
		//! references. Queries and World must outlive the batch and must not move during its lifetime. All graph access is
		//! coordinator-only. run() prepares each visibility phase only after the preceding phase has joined and applied its
		//! effects. Explicit dependencies take precedence over registration order. Undeclared accesses remain the caller's
		//! responsibility. Registration/scratch capacity is retained across runs. Query::job still owns per-execution
		//! scheduler resources.
		class QueryJobBatch final {
		public:
			//! Outcome of a synchronous graph run. Empty means no registered nodes, not rejected query work.
			enum class Result : uint8_t {
				//! All registered phases completed successfully.
				Completed,
				//! No query nodes were registered in the batch.
				Empty,
				//! The batch is already running or the World is currently locked/frozen.
				Busy,
				//! Explicit dependencies or backward barrier crossings form a cycle.
				Cycle,
				//! A registered query belongs to a different World than this batch.
				WrongWorld,
				//! The installed ecs::Sched lacks required callbacks (add/add_par/submit/wait/del/dep).
				UnsupportedScheduler,
				//! A query node rejected preparation (see failure() for the handle and QueryJobStatus).
				PreparationFailed
			};

			//! Non-owning registration identifier, valid only for its originating batch lifetime.
			struct Handle {
				//! Owning QueryJobBatch pointer, or nullptr for an invalid handle.
				const QueryJobBatch* owner = nullptr;
				//! Zero-based registration index within \a owner, or `(uint32_t)-1` when invalid.
				uint32_t index = (uint32_t)-1;
			};

			//! Query preparation rejection from the latest non-busy run.
			//! Status is meaningful only when handle.owner is non-null. Graph and scheduler errors have no query status.
			struct Failure {
				//! Handle of the registration that rejected preparation.
				Handle handle{};
				//! Preparation status reported by the rejected query.
				QueryJobStatus status = QueryJobStatus::Ready;
			};

		private:
			//! Type-erased retained callback and non-owning query registration.
			struct Node {
				Query* query;
				void* context;
				SchedJob (*prepare)(void*, Query&, QueryExecType, QueryJobStatus&);
				void (*execute)(void*, Query&);
				void (*destroy)(void*);
				QueryExecType mode;
				uint32_t group;
			};

			World& m_world;
			cnt::darray<Node> m_nodes;
			detail::ExecDagPlanner m_planner;
			cnt::darray<SchedJob> m_jobs;
			cnt::darray<SchedJob*> m_phaseJobPtrs;
			cnt::darray<uint32_t> m_nodeSchedVersions;
			uint32_t m_group = 0;
			uint32_t m_planBaseVersion = 0;
			bool m_planValid = false;
			bool m_planNeedsAdd = false;
			bool m_planNeedsAddPar = false;
			bool m_running = false;
			Failure m_failure;

			//! Validates a batch-local handle without touching query state.
			//! \param h Handle to inspect.
			//! \return True for a live registration in this batch.
			bool valid(Handle h) const {
				return h.owner == this && h.index < m_nodes.size();
			}

			//! Stores a dependency, rejecting mutation during execution.
			//! \param a Prerequisite registration.
			//! \param b Dependent registration.
			//! \param visibility Whether effects must be applied before dependent preparation.
			//! \return False for invalid handles or an active run. Cycles are diagnosed by run().
			bool edge(Handle a, Handle b, bool visibility) {
				if (m_running || !valid(a) || !valid(b))
					return false;
				if (m_planner.add_edge({a.index, b.index, visibility}))
					m_planValid = false;
				return true;
			}

		public:
			//! Creates an unlocked, empty registration graph.
			//! \param world World used by every registered query and its scheduler.
			explicit QueryJobBatch(World& world): m_world(world) {}
			~QueryJobBatch() {
				for (auto& n: m_nodes)
					n.destroy(n.context);
			}

			QueryJobBatch(const QueryJobBatch&) = delete;
			QueryJobBatch(QueryJobBatch&&) = delete;
			QueryJobBatch& operator=(const QueryJobBatch&) = delete;
			QueryJobBatch& operator=(QueryJobBatch&&) = delete;

			//! Copies a callable without preparing/matching its query or locking World.
			//! \tparam Func Copyable query callback type.
			//! \param query Non-owning, stable query reference. Its current configuration is read by each run.
			//! \param func Callback copied into retained registration storage and then into each prepared query job.
			//! \param mode Query job execution mode.
			//! \return Batch-local handle, or an invalid handle if called during run().
			template <typename Func>
			Handle add(Query& query, Func func, QueryExecType mode = QueryExecType::Default) {
				if (m_running)
					return {};

				auto* retained = new Func(GAIA_MOV(func));
				const auto idx = (uint32_t)m_nodes.size();
				m_nodes.push_back(
						{&query, retained,
						 [](void* p, Query& q, QueryExecType m, QueryJobStatus& status) {
							 return q.job(*static_cast<Func*>(p), m, &status);
						 },
						 [](void* p, Query& q) {
							 auto callback = *static_cast<Func*>(p);
							 q.each(callback, QueryExecType::Default);
						 },
						 [](void* p) {
							 delete static_cast<Func*>(p);
						 },
						 mode, m_group});
				m_planValid = false;
				return {this, idx};
			}

			//! Requires prerequisite effects (including structural commands and observers) before dependent matching.
			//! \param first Prerequisite handle.
			//! \param second Dependent handle.
			//! \return Whether the edge was recorded.
			bool dep(Handle first, Handle second) {
				return edge(first, second, true);
			}

			//! Orders payload execution only. Both queries may be prepared against the same pre-execution World.
			//! \param first Prerequisite handle.
			//! \param second Dependent handle.
			//! \return Whether the edge was recorded.
			//! \warning Does not make structural commands, observer reactions, or changed-query filters visible to the
			//! successor.
			bool dep_payload(Handle first, Handle second) {
				return edge(first, second, false);
			}

			//! Starts a new registration group whose preparation observes effects of all preceding groups.
			//! \return False during execution. True when the boundary was recorded.
			bool barrier() {
				if (m_running)
					return false;

				++m_group;
				m_planValid = false;
				return true;
			}

			//! Returns the latest query preparation rejection without changing the run result.
			//! \return Failure with an invalid handle unless a query registration rejected preparation.
			//! \note Cleared before each non-busy run. Busy attempts preserve the previous or active run diagnostic.
			Failure failure() const {
				return m_failure;
			}

			//! Validates the graph, then owns all preparation, dependency wiring, submission, joins and deletion.
			//! \return Actionable run status. PreparationFailed can occur after earlier phases already completed.
			//! \note Requires add for Default worker nodes and add_par for parallel worker nodes, plus submit/wait/del.
			//! dep is needed only for same-phase edges. Requirements conservatively include empty matching nodes.
			//! Main-thread-only graphs need no scheduler callbacks. Main-thread queries execute on the calling coordinator,
			//! with completion boundaries before and after, regardless of their requested execution mode.
			//! \note Empty matching queries are successful registrations. Callback-local mutable copies reset each run.
			//! \warning Do not call from a scheduler worker or overlap unrelated prepared jobs on this World.
			Result run() {
				if (m_running || m_world.locked() || m_world.m_execScope != nullptr || m_world.m_deferredExecCount != 0)
					return Result::Busy;

				m_failure = {};
				if (m_nodes.empty())
					return Result::Empty;

				const auto& s = m_world.sched();

				m_running = true;
				struct RunGuard {
					bool& flag;
					~RunGuard() {
						flag = false;
					}
				} guard{m_running};

				const auto n = (uint32_t)m_nodes.size();
				const uint32_t currBaseVersion = detail::world_component_base_version(m_world);
				bool planFresh = m_planValid && m_planBaseVersion == currBaseVersion && m_nodeSchedVersions.size() == n;
				if (planFresh) {
					for (uint32_t a = 0; a < n; ++a) {
						const auto& node = m_nodes[a];
						if (node.query->sched_version() != m_nodeSchedVersions[a]) {
							planFresh = false;
							break;
						}
					}
				}

				if (!planFresh) {
					m_planValid = false;
					auto groupOf = [&](uint32_t idx) {
						return m_nodes[idx].group;
					};
					if (!m_planner.compute_topo_order(n, groupOf))
						return Result::Cycle;

					for (uint32_t a = 0; a < n; ++a) {
						auto& node = m_nodes[a];
						if (node.mode != QueryExecType::Default && node.mode != QueryExecType::Parallel &&
								node.mode != QueryExecType::ParallelPerf && node.mode != QueryExecType::ParallelEff) {
							m_failure = {{this, a}, QueryJobStatus::InvalidMode};
							return Result::PreparationFailed;
						}
						if (node.query->fetch().world() != &m_world)
							return Result::WrongWorld;
					}

					// Explicit order determines conflict direction. Different groups already have completion boundaries.
					for (uint32_t i = 0; i < n; ++i) {
						for (uint32_t j = i + 1; j < n; ++j) {
							const auto a = m_planner.order[i];
							const auto b = m_planner.order[j];
							if (m_nodes[a].group != m_nodes[b].group)
								break;
							if (m_nodes[a].query->conflicts_for_visibility(*m_nodes[b].query))
								m_planner.add_inferred_edge({a, b, true});
							else if (m_nodes[a].query->conflicts_with(*m_nodes[b].query))
								m_planner.add_inferred_edge({a, b, false});
						}
					}

					m_planner.build_phases(n, groupOf, [&](uint32_t idx) {
						return m_nodes[idx].query->main_thread_required();
					});
					m_jobs.resize(n);

					m_planNeedsAdd = false;
					m_planNeedsAddPar = false;
					for (const auto& node: m_nodes) {
						if (node.query->main_thread_required())
							continue;
						if (node.mode == QueryExecType::Default)
							m_planNeedsAdd = true;
						else
							m_planNeedsAddPar = true;
					}

					m_nodeSchedVersions.resize(n);
					for (uint32_t a = 0; a < n; ++a)
						m_nodeSchedVersions[a] = m_nodes[a].query->sched_version();
					m_planBaseVersion = currBaseVersion;
					m_planValid = true;
				}

				// Check the complete plan against the active scheduler before preparing any jobs or consuming changed filters.
				if ((m_planNeedsAdd || m_planNeedsAddPar) && (!s.submit || !s.wait || !s.del))
					return Result::UnsupportedScheduler;
				if ((m_planNeedsAdd && !s.add) || (m_planNeedsAddPar && !s.add_par))
					return Result::UnsupportedScheduler;
				if (m_planner.has_same_phase_edge() && !s.dep)
					return Result::UnsupportedScheduler;

				const uint32_t totalPhases = m_planner.phase_cnt();
				for (uint32_t phase = 0; phase < totalPhases; ++phase) {
					const auto phaseNodes = m_planner.phase_nodes(phase);
					if (m_planner.phase_is_main_thread(phase)) {
						auto& node = m_nodes[phaseNodes[0]];
						node.execute(node.context, *node.query);
						continue;
					}

					QueryJobScope scope(m_world);
					bool failed = false;
					m_phaseJobPtrs.clear();
					for (const auto a: phaseNodes) {
						auto& node = m_nodes[a];
						QueryJobStatus status;
						m_jobs[a] = node.prepare(node.context, *node.query, node.mode, status);
						if (!m_jobs[a].valid()) {
							if (status != QueryJobStatus::Empty) {
								m_failure = {{this, a}, status};
								failed = true;
								break;
							}

							// Empty matches retain a lightweight scheduler junction only when they have successors.
							// This preserves arbitrary sparse dependency chains without dense transitive closure.
							if (m_planner.node_has_intra_phase_succ(a)) {
								if (s.add != nullptr) {
									SchedTaskDesc desc{};
									desc.invoke = [](void*) {};
									m_jobs[a] = SchedJob(s, s.add(s.pCtx, &desc), false, nullptr, nullptr);
								} else {
									SchedParDesc desc{};
									desc.invoke = [](void*, uint32_t, uint32_t) {};
									desc.itemCount = 1;
									desc.groupSize = 1;
									desc.execType = node.mode;
									m_jobs[a] = SchedJob(s, s.add_par(s.pCtx, &desc), false, nullptr, nullptr);
								}
							}
						}
						if (m_jobs[a].valid())
							m_phaseJobPtrs.push_back(&m_jobs[a]);
					}

					if (!failed) {
						for (const auto& edge: m_planner.phase_edges(phase)) {
							const auto a = phaseNodes[edge.firstLocalIdx];
							const auto b = phaseNodes[edge.secondLocalIdx];
							if (m_jobs[a].valid() && m_jobs[b].valid())
								m_jobs[b].dep(m_jobs[a]);
						}

						if (!m_phaseJobPtrs.empty()) {
							const std::span<SchedJob* const> phaseJobs(m_phaseJobPtrs.data(), m_phaseJobPtrs.size());
							sched_submit_jobs(s, phaseJobs);
							sched_wait_jobs(s, phaseJobs);
						}
					}

					for (const auto a: phaseNodes)
						m_jobs[a].del();

					scope.finish();
					if (failed)
						return Result::PreparationFailed;
				}

				return Result::Completed;
			}
		};
	} // namespace ecs
} // namespace gaia
