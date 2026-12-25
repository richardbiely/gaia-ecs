#pragma once
#include "gaia/config/config.h"

#include "gaia/cnt/map.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/query.h"
#include "gaia/util/move_func.h"

#if GAIA_SYSTEMS_ENABLED
namespace gaia {
	namespace ecs {
		//! Type-erased pull-mode work binding populated by System_::prepare_work().
		struct SystemWorkBinding {
			//! Reusable QueryWork snapshot filled during preparation.
			QueryWork* pWork = nullptr;
			//! Non-owning pointer to the system's stored callback object.
			void* pInvokeCtx = nullptr;
			//! Worker-safe range invocation callback.
			void (*runRange)(void* pInvokeCtx, const QueryWork& work, ExecRange range, WorkerExecCtx& workerCtx) = nullptr;
			//! Query preparation constraints.
			QueryPrepareDesc prepareDesc{};
		};

		//! Runtime payload for systems kept outside ECS component storage.
		//!
		//! System entities store their stable configuration in the ECS world, while the callable payload lives here so
		//! non-trivial function objects do not become component data. The registry owns the callable and clears it during
		//! teardown or deletion.
		//! \see SystemRegistry
		struct SystemRuntimeData {
			//! Execution path requested from a system runtime callback.
			enum class RunMode {
				//! Run the system immediately and return an empty scheduler job.
				Immediate,
				//! Prepare scheduler work and return it without submitting it.
				DeferredJob,
				//! Prepare a reusable QueryWork snapshot and worker-safe range invoker for pull execution.
				PrepareWork
			};

			//! Arguments passed to a system's erased runtime callback.
			struct RunArgs {
				//! System's underlying Query instance.
				Query* pQuery = nullptr;
				//! Execution mode configured on the system.
				QueryExecType execType = QueryExecType::Default;
				//! Requested dispatch path (immediate, deferred job, or pull work).
				RunMode mode = RunMode::Immediate;
				//! Optional output receiving preparation status for DeferredJob or PrepareWork.
				QueryJobStatus* pStatus = nullptr;
				//! Pull-mode output binding used when mode is RunMode::PrepareWork.
				SystemWorkBinding* pWorkBinding = nullptr;
			};

			//! Type-erased callback used for immediate, deferred, and pull-work system execution.
			//! \see QueryImpl::ctx(void*)
			//! \see QueryImpl::job(Func, QueryExecType, QueryJobStatus*)
			//! \see Iter::ctx() const
			using TSystemRunFunc = util::MoveFunc<SchedJob(const RunArgs&)>;

			//! Called when the system runs immediately, is added as deferred scheduler work, or prepares pull work.
			TSystemRunFunc on_each_func;
		};

		//! Runtime storage for system callbacks kept outside ECS component storage.
		//!
		//! The registry maps system entities to their callable runtime payload. It deliberately does not participate in
		//! normal component serialization: systems are expected to be rebuilt by setup code after loading a world.
		//! \see SystemRuntimeData
		class SystemRegistry {
			cnt::map<EntityLookupKey, SystemRuntimeData> m_system_data;

		public:
			//! Clears all registered system callbacks.
			//!
			//! Existing system entities/components are not removed from the world by this call. Only the callable
			//! payload outside ECS component storage is released.
			void teardown() {
				for (auto& it: m_system_data) {
					it.second.on_each_func = {};
				}

				m_system_data = {};
			}

			//! Creates or returns runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Mutable runtime payload associated with \a system.
			SystemRuntimeData& data_add(Entity system) {
				return m_system_data[EntityLookupKey(system)];
			}

			//! Tries to find runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Mutable runtime payload, or null when \a system has no registry entry.
			GAIA_NODISCARD SystemRuntimeData* data_try(Entity system) {
				const auto it = m_system_data.find(EntityLookupKey(system));
				if (it == m_system_data.end())
					return nullptr;
				return &it->second;
			}

			//! Tries to find runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Immutable runtime payload, or null when \a system has no registry entry.
			GAIA_NODISCARD const SystemRuntimeData* data_try(Entity system) const {
				const auto it = m_system_data.find(EntityLookupKey(system));
				if (it == m_system_data.end())
					return nullptr;
				return &it->second;
			}

			//! Returns runtime data for a registered system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Mutable runtime payload associated with \a system.
			//! \warning Asserts if \a system has no registry entry.
			GAIA_NODISCARD SystemRuntimeData& data(Entity system) {
				auto* pData = data_try(system);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Returns runtime data for a registered system entity.
			//! \param system Entity carrying the System_ component.
			//! \return Immutable runtime payload associated with \a system.
			//! \warning Asserts if \a system has no registry entry.
			GAIA_NODISCARD const SystemRuntimeData& data(Entity system) const {
				const auto* pData = data_try(system);
				GAIA_ASSERT(pData != nullptr);
				return *pData;
			}

			//! Deletes runtime data for a system entity.
			//! \param system Entity carrying the System_ component.
			//!
			//! Missing entries are ignored. The callback is cleared before erasing the map entry so captured data is released
			//! promptly.
			void del(Entity system) {
				if (m_system_data.empty())
					return;

				const auto it = m_system_data.find(EntityLookupKey(system));
				if (it == m_system_data.end())
					return;

				it->second.on_each_func = {};
				m_system_data.erase(it);
			}
		};
	} // namespace ecs
} // namespace gaia
#endif
