#pragma once
#include "gaia/config/config.h"

#include <cstdint>

#include "gaia/cnt/darray.h"
#include "gaia/cnt/map.h"
#include "gaia/cnt/set.h"
#include "gaia/core/hashing_policy.h"
#include "gaia/core/utility.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/sched.h"

namespace gaia {
	namespace ecs {
		class World;
		struct SystemRuntimeData;

		namespace detail {
			//! Pending scheduler-backed system job owned by World::systems_run().
			struct PendingSystemJob {
				//! Stable runtime slot pointer owned by SystemRegistry for the duration of the schedule pass.
				SystemRuntimeData* pRuntime = nullptr;
				//! Deferred system work.
				SchedJob job;

				PendingSystemJob() = default;
				//! Creates a pending entry for a system job.
				//! \param pSystemRuntime Stable runtime slot pointer for the system.
				//! \param systemJob Deferred system job moved into this entry.
				PendingSystemJob(SystemRuntimeData* pSystemRuntime, SchedJob&& systemJob):
						pRuntime(pSystemRuntime), job(GAIA_MOV(systemJob)) {}
			};

			//! Scheduling key for one enabled system entity.
			struct SystemScheduleItem {
				//! System entity to run.
				Entity entity = EntityBad;
				//! Generational slot handle identifying \a entity in SystemRegistry.
				Entity runtimeHandle = EntityBad;
				//! Phase entity assigned with SystemBuilder::phase(), or EntityBad for unphased systems.
				Entity phase = EntityBad;
				//! Depth of \a phase in the phase DependsOn graph.
				uint32_t phaseDepth = 0;
				//! Depth of the system in the DependsOn graph, excluding the phase marker target.
				uint32_t systemDepth = 0;
				//! Deterministic child-before-target order of \a phase.
				uint32_t phaseOrder = 0;
				//! Deterministic child-before-target order of \a entity inside its scheduling group.
				uint32_t systemOrder = 0;
				//! True when \a phase is valid.
				bool hasPhase = false;
			};

			//! Scheduling key for one explicit phase entity.
			struct SystemPhaseScheduleItem {
				//! Phase entity.
				Entity phase = EntityBad;
				//! Depth of \a phase in the phase DependsOn graph.
				uint32_t depth = 0;
				//! Deterministic child-before-target order of \a phase.
				uint32_t order = 0;
			};

			//! Direct child-before-target scheduling edge between collected systems.
			struct SystemScheduleEdge {
				//! Item index that must run first.
				uint32_t child = 0;
				//! Item index that must run after \a child.
				uint32_t target = 0;
				//! Next edge index in the same child adjacency list.
				uint32_t next = UINT32_MAX;
			};

			//! Direct-hashed lookup key for memoizing DependsOn depth per (entity, skipTarget).
			struct SystemDepDepthKey {
				//! Direct hash type used for depth memo lookups.
				using LookupHash = core::direct_hash_key<uint64_t>;
				//! Marks this key as a direct hash key for cnt::map.
				static constexpr bool IsDirectHashKey = true;

				//! Entity whose depth is queried.
				Entity entity = EntityBad;
				//! Target ignored during traversal (usually the system's phase marker).
				Entity skipTarget = EntityBad;
				//! Precomputed combined hash of \a entity and \a skipTarget.
				LookupHash hashVal{};

				SystemDepDepthKey() = default;
				//! Constructs a lookup key for (\a ent, \a skip).
				//! \param ent Entity whose depth is queried.
				//! \param skip Target ignored during traversal.
				SystemDepDepthKey(Entity ent, Entity skip):
						entity(ent), skipTarget(skip),
						hashVal{core::hash_combine(core::calculate_hash64(ent.value()), core::calculate_hash64(skip.value()))} {}

				//! Returns the precomputed hash value.
				//! \return Combined hash value.
				GAIA_NODISCARD size_t hash() const {
					return (size_t)hashVal.hash;
				}

				//! Compares two lookup keys for equality.
				//! \param other Key to compare against.
				//! \return True when both entity and skipTarget match.
				GAIA_NODISCARD bool operator==(const SystemDepDepthKey& other) const {
					if GAIA_LIKELY (hashVal != other.hashVal)
						return false;
					return entity == other.entity && skipTarget == other.skipTarget;
				}
			};

			//! Reusable scratch arrays for one system schedule ordering pass.
			struct SystemScheduleScratch {
				//! Collected systems for the current run.
				cnt::darray<SystemScheduleItem> items;
				//! Collected unique phases for the current run.
				cnt::darray<SystemPhaseScheduleItem> phases;
				//! Map from phase entity to its index in \a phases.
				cnt::map<EntityLookupKey, uint32_t> phaseIndexMap;
				//! Memoized acyclic DependsOn depths keyed by (entity, skipTarget).
				cnt::map<SystemDepDepthKey, uint32_t> depthMemo;
				//! Explicit dependency edges for the current run.
				cnt::darray<SystemScheduleEdge> edges;
				//! Ordered item output used when explicit edges exist.
				cnt::darray<SystemScheduleItem> ordered;
				//! Final ordered position per pre-order item index.
				cnt::darray<uint32_t> orderedPosByOldIdx;
				//! Maximum ordered index of any explicit DependsOn predecessor per ordered item, or UINT32_MAX.
				cnt::darray<uint32_t> maxPredPos;
				//! Shared entity traversal stack.
				cnt::darray<Entity> entityStack;
				//! Item indices sorted by entity id.
				cnt::darray<uint32_t> entityIndices;
				//! Primary dependency target per item.
				cnt::darray<uint32_t> primaryTargets;
				//! First child index per target item.
				cnt::darray<uint32_t> firstChildren;
				//! Next sibling index per child item.
				cnt::darray<uint32_t> nextSiblings;
				//! Phase indices sorted by entity id.
				cnt::darray<uint32_t> sortedPhases;
				//! Primary dependency target per phase.
				cnt::darray<uint32_t> primaryPhases;
				//! Direct child count per target item.
				cnt::darray<uint32_t> childCounts;
				//! Item indices sorted by final deterministic key.
				cnt::darray<uint32_t> sortedIndices;
				//! First edge index per child item.
				cnt::darray<uint32_t> firstEdges;
				//! Binary min-heap of ready items for Kahn topological passes.
				cnt::darray<uint32_t> readyHeap;
				//! Visit states reused by group and phase traversal.
				cnt::darray<uint8_t> states;
				//! Visit states for the final topological pass.
				cnt::darray<uint8_t> visited;
				//! Target deduplication stamps indexed by active item or phase index.
				cnt::darray<uint32_t> targetSeenStamp;
				//! Breadth-first queue of inactive or empty nodes traversed for transitive DependsOn edges.
				cnt::darray<Entity> inactiveQueue;
				//! Visited set guarding cycles while traversing inactive or empty DependsOn subgraphs.
				cnt::set<EntityLookupKey> inactiveVisited;
				//! Reusable pending scheduler jobs for run_system_schedule().
				cnt::darray<PendingSystemJob> pendingJobs;
				//! Reusable dependency indices for prepare_system_entity().
				cnt::darray<uint32_t> depIndices;
				//! Monotonic stamp value for \a targetSeenStamp.
				uint32_t targetSeenGen = 0;
				//! True while an active systems_run() frame owns this scratch instance.
				bool inUse = false;
			};

			//! Context used while collecting system scheduling keys.
			struct SystemCollectCtx {
				//! World that owns collected systems.
				World* pWorld = nullptr;
				//! Output array receiving scheduling keys.
				cnt::darray<SystemScheduleItem>* pItems = nullptr;
			};

			//! Context used by the erased system run callback.
			struct SystemRunCtx {
				//! World that owns collected systems.
				World* pWorld = nullptr;
				//! Pending scheduler jobs in the current phase/system-dependency batch.
				cnt::darray<PendingSystemJob>* pPending = nullptr;
				//! Reusable scratch indices of pending jobs that the current system depends on via sched.dep.
				cnt::darray<uint32_t>* pDepIndices = nullptr;
				//! Maximum ordered predecessor index per ordered item, or null when no explicit edges exist.
				const cnt::darray<uint32_t>* pMaxPredPos = nullptr;
				//! Current scheduling batch key.
				SystemScheduleItem current{};
				//! First ordered item index belonging to the current batch.
				uint32_t batchStart = 0;
				//! True once \a current has been initialized.
				bool hasCurrent = false;
				//! True when the active scheduler can prepare dependency-ready jobs.
				bool canScheduleSystems = false;
			};
		} // namespace detail
	} // namespace ecs
} // namespace gaia
