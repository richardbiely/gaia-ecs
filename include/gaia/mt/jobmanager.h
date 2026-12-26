#pragma once
#include "gaia/config/config.h"
#include "gaia/config/profiler.h"

#include <atomic>
#include <cinttypes>

#include "gaia/core/bit_utils.h"
#include "gaia/core/span.h"
#include "gaia/core/utility.h"

#include "gaia/cnt/ilist.h"
#include "gaia/mem/mem_alloc.h"
#include "gaia/mt/jobcommon.h"
#include "gaia/mt/jobhandle.h"

#ifndef GAIA_LOG_JOB_STATES
	#define GAIA_LOG_JOB_STATES 0
#endif

namespace gaia {
	namespace mt {
		//! \cond INTERNAL
		//! Packed job state layout used inside \ref JobContainer::state.
		enum JobState : uint32_t {
			DEP_BITS_START = 0,
			DEP_BITS = 27,
			DEP_BITS_MASK = (uint32_t)((1u << DEP_BITS) - 1),

			STATE_BITS_START = DEP_BITS_START + DEP_BITS,
			STATE_BITS = 4,
			STATE_BITS_MASK = (uint32_t)(((1u << STATE_BITS) - 1) << STATE_BITS_START),

			// STATE

			//! Submitted
			Submitted = 0x01 << STATE_BITS_START,
			//! Processing has begun, the job is in one of the job buffers
			Processing = 0x02 << STATE_BITS_START,
			//! Being executed
			Executing = 0x03 << STATE_BITS_START,
			//! Finished executing
			Done = 0x04 << STATE_BITS_START,
			//! Released
			Released = 0x05 << STATE_BITS_START
		};

		struct JobContainer;

		namespace detail {
			inline void signal_edge(JobContainer& jobData);
		}

		//! Outgoing dependency edges for a job.
		//! Stores either a single dependent job handle or a heap-allocated array of handles.
		struct JobEdges {
			//! Dependency or an array of dependencies.
			//! depCnt decides which one is used.
			union {
				JobHandle dep;
				JobHandle* pDeps;
			};
			//! Number of dependencies
			uint32_t depCnt = 0;

			JobEdges(): dep{} {}
			JobEdges(const JobEdges&) = delete;
			JobEdges& operator=(const JobEdges&) = delete;

			~JobEdges() {
				clear();
			}

			//! Transfer ownership of the outgoing edges, releasing any replaced array.
			JobEdges& operator=(JobEdges&& other) noexcept {
				if (this == &other)
					return *this;
				clear();
				depCnt = other.depCnt;
				if (depCnt > 1) {
					pDeps = other.pDeps;
					::new ((void*)&other.dep) JobHandle();
				} else if (depCnt == 1)
					dep = other.dep;
				other.depCnt = 0;
				return *this;
			}

			//! Release storage owned by this job. A single edge lives inline.
			void clear() {
				if (depCnt > 1) {
					mem::AllocHelper::free(pDeps);
					::new ((void*)&dep) JobHandle();
				}
				depCnt = 0;
			}
		};

		//! Internal storage for a scheduled job and its dependency metadata.
		struct JobContainer {
			//! Current state of the job
			//! Consist of upper and bottom part.
			//! Least significant bits = special purpose.
			//! Most significant bits = state.
			//! JobCore states:
			//!           x  | edge count
			//!   Submitted  | edge count, must be 0 in order to move to Processing
			//!   Processing | 0, pushed into one of the worker jobs queues
			//!   Executing  | worker_idx of the worker executing the job
			//!   Done       | 0, wait() stops when job reaches this state
			std::atomic_uint32_t state{0};
			//! Waiters read generation and creation flags in one atomic snapshot. Its lifetime
			//! spans slot reuse, unlike the job callable and dependency metadata.
			std::atomic_uint32_t identity{0};
			//! Stable slot index in the job pool.
			uint32_t idx = (uint32_t)-1;
			//! Job priority
			JobPriority prio = JobPriority::High;
			//! Job flags
			JobCreationFlags flags = JobCreationFlags::Default;
			//! Dependency graph
			JobEdges edges;
			//! Function to execute when running the job. See Job::func for when it is destroyed.
			JobFunc func;

			//! Generation of the published job, or the next generation after release.
			GAIA_NODISCARD uint32_t generation() const {
				return identity.load(std::memory_order_acquire) & JobHandle::GenMask;
			}

			JobContainer() = default;
			~JobContainer() = default;

			JobContainer(const JobContainer& other) = delete;
			JobContainer& operator=(const JobContainer& other) = delete;

			JobContainer(JobContainer&& other) noexcept {
				state.store(other.state.load(std::memory_order_relaxed), std::memory_order_relaxed);
				identity.store(other.identity.load(std::memory_order_relaxed), std::memory_order_relaxed);
				idx = other.idx;
				other.idx = (uint32_t)-1;
				prio = other.prio;
				flags = other.flags;
				func = GAIA_MOV(other.func);

				edges = GAIA_MOV(other.edges);
			}
			JobContainer& operator=(JobContainer&& other) noexcept {
				GAIA_ASSERT(core::addressof(other) != this);
				state.store(other.state.load(std::memory_order_relaxed), std::memory_order_relaxed);
				identity.store(other.identity.load(std::memory_order_relaxed), std::memory_order_relaxed);
				idx = other.idx;
				other.idx = (uint32_t)-1;
				prio = other.prio;
				flags = other.flags;
				func = GAIA_MOV(other.func);

				edges = GAIA_MOV(other.edges);

				return *this;
			}

			//! Creates a new job container for the intrusive storage.
			//! \param index Stable slot index in the job pool.
			//! \param generation Generation assigned to the slot.
			//! \param pCtx Allocation context carrying the requested job priority.
			//! \return Initialized job container.
			GAIA_NODISCARD static JobContainer create(uint32_t index, uint32_t generation, void* pCtx) {
				auto* ctx = (JobAllocCtx*)pCtx;

				JobContainer jc{};
				jc.idx = index;
				jc.identity.store(generation, std::memory_order_relaxed);
				jc.prio = ctx->priority;

				return jc;
			}

			//! Returns the public handle associated with \a jc.
			//! \param jc Job container to inspect.
			//! \return Handle referencing \a jc.
			GAIA_NODISCARD static JobHandle handle(const JobContainer& jc) {
				return JobHandle(jc.idx, jc.generation(), (jc.prio == JobPriority::Low) != 0);
			}
		};

		//! Handle identifying a shared callback used by parallel jobs.
		struct ParallelCallbackHandle {
			//! Every live callback is referenced by at least one live job, so callbacks never outnumber jobs.
			static constexpr uint32_t IdMask = JobHandle::IdMask;

			uint32_t m_id = IdMask;
			uint32_t m_gen = 0;

			ParallelCallbackHandle() = default;
			//! Creates a callback handle from the given identifier and generation.
			//! \param id Slot identifier.
			//! \param gen Slot generation.
			ParallelCallbackHandle(uint32_t id, uint32_t gen): m_id(id), m_gen(gen) {}

			//! Returns the slot identifier.
			GAIA_NODISCARD uint32_t id() const {
				return m_id;
			}

			//! Returns the slot generation.
			GAIA_NODISCARD uint32_t gen() const {
				return m_gen;
			}

			//! Checks whether two callback handles reference the same record.
			GAIA_NODISCARD bool operator==(const ParallelCallbackHandle& other) const {
				return m_id == other.m_id && m_gen == other.m_gen;
			}
		};

		//! Allocation context used when creating shared parallel callbacks.
		struct ParallelCallbackAllocCtx {
			JobArgsFunc callback;
			uint32_t refs = 0;
		};

		//! Internal storage record for a shared parallel callback.
		struct ParallelCallbackRecord {
			JobArgsFunc callback;
			std::atomic_uint32_t refs = 0;
			//! Stable slot index in the callback pool.
			uint32_t idx = (uint32_t)-1;
			//! Generation assigned to the callback slot.
			uint32_t gen = 0;

			ParallelCallbackRecord() = default;
			~ParallelCallbackRecord() = default;

			ParallelCallbackRecord(const ParallelCallbackRecord&) = delete;
			ParallelCallbackRecord& operator=(const ParallelCallbackRecord&) = delete;

			ParallelCallbackRecord(ParallelCallbackRecord&& other) noexcept:
					callback(GAIA_MOV(other.callback)), idx(other.idx), gen(other.gen) {
				refs.store(other.refs.load(std::memory_order_relaxed), std::memory_order_relaxed);
				other.idx = (uint32_t)-1;
				other.gen = (uint32_t)-1;
			}

			ParallelCallbackRecord& operator=(ParallelCallbackRecord&& other) noexcept {
				GAIA_ASSERT(core::addressof(other) != this);
				callback = GAIA_MOV(other.callback);
				refs.store(other.refs.load(std::memory_order_relaxed), std::memory_order_relaxed);
				idx = other.idx;
				gen = other.gen;
				other.idx = (uint32_t)-1;
				other.gen = (uint32_t)-1;
				return *this;
			}

			//! Creates a new callback record for the intrusive storage.
			//! \param index Stable slot index in the callback pool.
			//! \param generation Generation assigned to the slot.
			//! \param pCtx Allocation context carrying the callback and reference count.
			//! \return Initialized callback record.
			GAIA_NODISCARD static ParallelCallbackRecord create(uint32_t index, uint32_t generation, void* pCtx) {
				auto* ctx = (ParallelCallbackAllocCtx*)pCtx;

				ParallelCallbackRecord record{};
				record.idx = index;
				record.gen = generation;
				record.callback = GAIA_MOV(ctx->callback);
				record.refs.store(ctx->refs, std::memory_order_relaxed);
				return record;
			}

			//! Returns the public handle associated with \a record.
			//! \param record Callback record to inspect.
			//! \return Handle referencing \a record.
			GAIA_NODISCARD static ParallelCallbackHandle handle(const ParallelCallbackRecord& record) {
				return ParallelCallbackHandle(record.idx, record.gen);
			}
		};

		//! Storage and lifecycle manager for internal job and parallel callback records.
		class JobManager {
			using JobDataLayout = cnt::paged_ilist<JobContainer, JobHandle>;
			static constexpr uint32_t JobDataPageCount = JobDataLayout::page_count_for_capacity(JobHandle::IdMask);
			using ParallelCallbackLayout = cnt::paged_ilist<ParallelCallbackRecord, ParallelCallbackHandle>;
			static constexpr uint32_t ParallelCallbackPageCount =
					ParallelCallbackLayout::page_count_for_capacity(ParallelCallbackHandle::IdMask);

			//! Paged implicit list of jobs with a fixed page table.
			//! Payload pages are still allocated lazily, but the page table never moves while background jobs are running.
			cnt::paged_ilist<JobContainer, JobHandle, JobDataPageCount> m_jobData;
			//! Shared callback records for parallel jobs, paged with a fixed page table for the same reason as m_jobData:
			//! workers invoke and release records without the job allocation lock while new records are allocated.
			cnt::paged_ilist<ParallelCallbackRecord, ParallelCallbackHandle, ParallelCallbackPageCount> m_parallelCallbacks;

		public:
			//! Checks whether \a jobHandle identifies its current live job.
			//! \param jobHandle Handle to validate.
			//! \return True when the slot is live and its generation matches.
			GAIA_NODISCARD bool valid(JobHandle jobHandle) const {
				return m_jobData.has(jobHandle);
			}

			//! Returns mutable internal storage for \a jobHandle.
			//! \param jobHandle Handle of the job to inspect.
			JobContainer& data(JobHandle jobHandle) {
				return m_jobData.payload_unsafe(jobHandle.id());
			}
			//! Returns immutable internal storage for \a jobHandle.
			//! \param jobHandle Handle of the job to inspect.
			const JobContainer& data(JobHandle jobHandle) const {
				return m_jobData.payload_unsafe(jobHandle.id());
			}

			//! Allocates a new job container identified by a unique JobHandle.
			//! \return JobHandle
			//! \warning Caller must serialize job-pool allocation/free access.
			GAIA_NODISCARD JobHandle alloc_job(Job job) {
				JobHandle handle;
				if (m_jobData.get_free_items() != 0) {
					const auto id = m_jobData.get_next_free_item();
					handle = JobHandle(id, m_jobData.generation(id), job.priority == JobPriority::Low);
					m_jobData.revive(handle);
				} else {
					JobAllocCtx ctx{job.priority};
					handle = m_jobData.alloc(&ctx);
				}
				auto& j = m_jobData[handle.id()];

				// Make sure there is not state yet
				GAIA_ASSERT(j.state == 0 || j.state == JobState::Released);

				GAIA_ASSERT(j.edges.depCnt == 0);
				j.prio = job.priority;
				j.flags = job.flags;
				j.func = GAIA_MOV(job.func);
				j.identity.store(handle.gen() | ((uint32_t)job.flags << JobHandle::GenBits), std::memory_order_release);
				j.state.store(0, std::memory_order_release);
				return handle;
			}

			//! Allocates a shared callback record used by parallel jobs.
			//! \param callback Callback to invoke.
			//! \param refs Initial reference count.
			//! \return Handle identifying the new callback record.
			GAIA_NODISCARD ParallelCallbackHandle alloc_parallel_callback(JobArgsFunc callback, uint32_t refs) {
				ParallelCallbackAllocCtx ctx{};
				ctx.callback = GAIA_MOV(callback);
				ctx.refs = refs;
				return m_parallelCallbacks.alloc(&ctx);
			}

			//! Invalidates \a jobHandle by resetting its index in the job pool.
			//! Every time a job is deallocated its generation is increased by one.
			//! \param jobHandle Job handle.
			//! \return The job's callable, moved out of the slot. Destroy it after releasing the lock that serializes
			//!         job-pool access so its destructor never runs under that lock.
			//! \warning Caller must serialize job-pool allocation/free access.
			GAIA_NODISCARD JobFunc free_job(JobHandle jobHandle) {
				auto& jobData = m_jobData.payload_unsafe(jobHandle.id());
				GAIA_ASSERT(is_clear(jobData) || done(jobData));
				JobFunc func = GAIA_MOV(jobData.func);
				free_edges(jobData);
				jobData.state.store(JobState::Released, std::memory_order_release);
				const auto nextGen = (jobHandle.gen() + 1) & JobHandle::GenMask;
				jobData.identity.store(nextGen, std::memory_order_release);
				m_jobData.free_keep_live(jobHandle);
				return func;
			}

			//! Releases a shared callback record.
			//! \param handle Handle of the callback record to free.
			//! \return The record's callback, moved out. Destroy it after releasing the lock that serializes
			//!         job-pool access so its destructor never runs under that lock.
			GAIA_NODISCARD JobArgsFunc free_parallel_callback(ParallelCallbackHandle handle) {
				auto& record = m_parallelCallbacks[handle.id()];
				JobArgsFunc callback = GAIA_MOV(record.callback);
				record.refs.store(0, std::memory_order_relaxed);
				m_parallelCallbacks.free(handle);
				return callback;
			}

			//! Resets the job pool.
			void reset() {
				m_jobData.clear();
				m_parallelCallbacks.clear();
			}

			//! Execute the functor associated with the job container
			//! \param jobData Container with internal job specific data
			static void run(JobContainer& jobData) {
				if (jobData.func.operator bool())
					jobData.func();
			}

			//! Signals that one dependency edge of \a jobData has completed.
			//! \param jobData Job whose dependency counter should be decremented.
			//! \return True when the job has no remaining dependencies and can be processed.
			static bool signal_edge(JobContainer& jobData) {
				// Subtract from dependency counter
				const auto state = jobData.state.fetch_sub(1, std::memory_order_acq_rel) - 1;

				// If the job is not submitted, we can't accept it
				const auto s = state & JobState::STATE_BITS_MASK;
				if (s != JobState::Submitted)
					return false;

				// If the job still has some dependencies left we can't accept it
				const auto deps = state & JobState::DEP_BITS_MASK;
				return deps == 0;
			}

			//! Releases heap storage used for the dependency list of \a jobData.
			//! \param jobData Job whose dependency edge storage should be released.
			static void free_edges(JobContainer& jobData) {
				jobData.edges.clear();
			}

			//! Makes \a jobSecond depend on \a jobFirst.
			//! This means \a jobSecond will not run until \a jobFirst finishes.
			//! \param jobFirst The job that must complete first.
			//! \param jobSecond The job that will run after \a jobFirst.
			//! \warning This must be called before any of the listed jobs are scheduled.
			void dep(JobHandle jobFirst, JobHandle jobSecond) {
				dep(std::span(&jobFirst, 1), jobSecond);
			}

			//! Makes \a jobSecond depend on the jobs listed in \a jobsFirst.
			//! This means \a jobSecond will not run until all jobs from \a jobsFirst finish.
			//! \param jobsFirst Jobs that must complete first.
			//! \param jobSecond The job that will run after \a jobsFirst.
			//! \warning This must must to be called before any of the listed jobs are scheduled.
			void dep(std::span<JobHandle> jobsFirst, JobHandle jobSecond) {
				GAIA_ASSERT(!jobsFirst.empty());

				GAIA_PROF_SCOPE(JobManager::dep);

				auto& secondData = data(jobSecond);

#if GAIA_ASSERT_ENABLED
				GAIA_ASSERT(!busy(const_cast<const JobContainer&>(secondData)));
				for (auto jobFirst: jobsFirst) {
					const auto& firstData = data(jobFirst);
					GAIA_ASSERT(!busy(firstData));
				}
#endif

				for (auto jobFirst: jobsFirst)
					dep_internal(jobFirst, jobSecond);

				// Tell jobSecond that it has new dependencies
				// secondData.canWait = true;
				const uint32_t cnt = (uint32_t)jobsFirst.size();
				[[maybe_unused]] const uint32_t statePrev = secondData.state.fetch_add(cnt);
				GAIA_ASSERT((statePrev & JobState::DEP_BITS_MASK) < DEP_BITS_MASK - 1);
			}

			//! Makes \a jobSecond depend on the jobs listed in \a jobsFirst.
			//! This means \a jobSecond will not run until all jobs from \a jobsFirst finish.
			//! \param jobsFirst Jobs that must complete first.
			//! \param jobSecond The job that will run after \a jobsFirst.
			//! \note Unlike dep() this function needs to be called when job handles are reused.
			//! \warning This must be called before any of the listed jobs are scheduled.
			void dep_refresh(std::span<JobHandle> jobsFirst, JobHandle jobSecond) {
				GAIA_ASSERT(!jobsFirst.empty());

				GAIA_PROF_SCOPE(JobManager::dep_refresh);

				auto& secondData = data(jobSecond);

#if GAIA_ASSERT_ENABLED
				GAIA_ASSERT(!busy(const_cast<const JobContainer&>(secondData)));
				for (auto jobFirst: jobsFirst) {
					const auto& firstData = data(jobFirst);
					GAIA_ASSERT(!busy(firstData));
				}

				for (auto jobFirst: jobsFirst)
					dep_refresh_internal(jobFirst, jobSecond);
#endif

				// Tell jobSecond that it has new dependencies
				// secondData.canWait = true;
				const uint32_t cnt = (uint32_t)jobsFirst.size();
				[[maybe_unused]] const uint32_t statePrev = secondData.state.fetch_add(cnt);
				GAIA_ASSERT((statePrev & JobState::DEP_BITS_MASK) < DEP_BITS_MASK - 1);
			}

			//! Marks a job as submitted.
			//! \param jobData Job to transition.
			//! \return Updated packed state value after the transition.
			static uint32_t submit(JobContainer& jobData) {
				[[maybe_unused]] const auto state = jobData.state.load(std::memory_order_acquire) & JobState::STATE_BITS_MASK;
				GAIA_ASSERT(state < JobState::Submitted);
#if GAIA_LOG_JOB_STATES
				GAIA_LOG_N("JobHandle %u.%u - SUBMITTED", jobData.idx, jobData.generation());
#endif
				const auto val =
						jobData.state.fetch_add(JobState::Submitted, std::memory_order_release) + (uint32_t)JobState::Submitted;
				return val;
			}

			//! Marks a job as queued for worker processing.
			//! \param jobData Job to transition.
			static void processing(JobContainer& jobData) {
				GAIA_ASSERT(submitted(const_cast<const JobContainer&>(jobData)));
				jobData.state.store(JobState::Processing, std::memory_order_release);
#if GAIA_LOG_JOB_STATES
				GAIA_LOG_N("JobHandle %u.%u - PROCESSING", jobData.idx, jobData.generation());
#endif
			}

			//! Marks a job as executing on the worker identified by \a workerIdx.
			//! \param jobData Job to transition.
			//! \param workerIdx Worker executing the job.
			static void executing(JobContainer& jobData, uint32_t workerIdx) {
				GAIA_ASSERT(processing(const_cast<const JobContainer&>(jobData)));
				jobData.state.store(JobState::Executing | (workerIdx & JobState::DEP_BITS_MASK), std::memory_order_release);
#if GAIA_LOG_JOB_STATES
				GAIA_LOG_N("JobHandle %u.%u - EXECUTING", jobData.idx, jobData.generation());
#endif
			}

			//! Marks a job as finished.
			//! \param jobData Job to transition.
			//! \note The store is sequentially consistent so it forms a Dekker pair with
			//!       ThreadPool::m_waiterCount checked right after finalize() vs. ThreadPool::wait()
			//!       incrementing m_waiterCount and re-reading jobData.state before sleeping.
			static void finalize(JobContainer& jobData) {
#if GAIA_LOG_JOB_STATES
				GAIA_LOG_N("JobHandle %u.%u - DONE", jobData.idx, jobData.generation());
#endif
				jobData.state.store(JobState::Done, std::memory_order_seq_cst);
			}

			//! Resets a completed or never-submitted job back to the clear state.
			//! \param jobData Job to reset.
			static void reset_state(JobContainer& jobData) {
				[[maybe_unused]] const auto state = jobData.state.load() & JobState::STATE_BITS_MASK;
				// The job needs to be either clear or finalize for us to allow a reset
				GAIA_ASSERT(state == 0 || state == JobState::Done);
				jobData.state.store(0);
#if GAIA_LOG_JOB_STATES
				GAIA_LOG_N("JobHandle %u.%u - RESET_STATE", jobData.idx, jobData.generation());
#endif
			}

			//! Checks whether the job referenced by \a jobHandle is in the clear state.
			//! \param jobHandle Handle of the job to inspect.
			//! \return True when the packed state is zero.
			GAIA_NODISCARD bool is_clear(JobHandle jobHandle) const {
				const auto& jobData = data(jobHandle);
				const auto state = jobData.state.load();
				return state == 0;
			}

			//! Checks whether \a jobData is in the clear state.
			//! \param jobData Job to inspect.
			//! \return True when the packed state is zero.
			GAIA_NODISCARD static bool is_clear(JobContainer& jobData) {
				const auto state = jobData.state.load();
				return state == 0;
			}

			//! Checks whether \a jobData has been submitted but not yet queued for execution.
			//! \param jobData Job to inspect.
			//! \return True when the state bits equal JobState::Submitted.
			GAIA_NODISCARD static bool submitted(const JobContainer& jobData) {
				const auto state = jobData.state.load(std::memory_order_acquire) & JobState::STATE_BITS_MASK;
				return state == JobState::Submitted;
			}

			//! Checks whether \a jobData is queued for worker processing.
			//! \param jobData Job to inspect.
			//! \return True when the state bits equal JobState::Processing.
			GAIA_NODISCARD static bool processing(const JobContainer& jobData) {
				const auto state = jobData.state.load(std::memory_order_acquire) & JobState::STATE_BITS_MASK;
				return state == JobState::Processing;
			}

			//! Checks whether \a jobData currently is executing or queued for execution.
			//! \param jobData Job to inspect.
			//! \return True when the job is busy.
			GAIA_NODISCARD static bool busy(const JobContainer& jobData) {
				const auto state = jobData.state.load() & JobState::STATE_BITS_MASK;
				return state == JobState::Executing || state == JobState::Processing;
			}

			//! Checks whether \a jobData has finished executing.
			//! \param jobData Job to inspect.
			//! \return True when the state bits equal JobState::Done.
			GAIA_NODISCARD static bool done(const JobContainer& jobData) {
				const auto state = jobData.state.load(std::memory_order_acquire) & JobState::STATE_BITS_MASK;
				return state == JobState::Done;
			}

			//! Invokes the shared callback referenced by \a handle.
			//! \param handle Callback handle.
			//! \param args Arguments forwarded to the callback.
			void invoke_parallel_callback(ParallelCallbackHandle handle, const JobArgs& args) {
				//! A live reference pins the payload. Other slots may change the page's occupancy mask.
				auto& record = m_parallelCallbacks.payload_unsafe(handle.id());
				GAIA_ASSERT(record.gen == handle.gen());
				record.callback(args);
			}

			//! Releases one reference to the callback referenced by \a handle.
			//! \param handle Callback handle.
			//! \return True when the released reference was the last one.
			GAIA_NODISCARD bool release_parallel_callback_ref(ParallelCallbackHandle handle) {
				//! A live reference pins the payload. Other slots may change the page's occupancy mask.
				auto& record = m_parallelCallbacks.payload_unsafe(handle.id());
				GAIA_ASSERT(record.gen == handle.gen());
				return record.refs.fetch_sub(1, std::memory_order_acq_rel) == 1;
			}

		private:
			void dep_internal(JobHandle jobFirst, JobHandle jobSecond) {
				GAIA_ASSERT(jobFirst != (JobHandle)JobNull_t{});
				GAIA_ASSERT(jobSecond != (JobHandle)JobNull_t{});

				auto& firstData = data(jobFirst);
				const auto depCnt0 = firstData.edges.depCnt;
				const auto depCnt1 = ++firstData.edges.depCnt;

#if GAIA_LOG_JOB_STATES
				GAIA_LOG_N(
						"DEP %u.%u, %u -> %u.%u", jobFirst.id(), jobFirst.gen(), firstData.edges.depCnt, jobSecond.id(),
						jobSecond.gen());
#endif

				if (depCnt1 <= 1) {
					firstData.edges.dep = jobSecond;
				} else if (depCnt1 == 2) {
					auto prev = firstData.edges.dep;
					// TODO: Use custom allocator
					firstData.edges.pDeps = mem::AllocHelper::alloc<JobHandle>(depCnt1);
					firstData.edges.pDeps[0] = prev;
					firstData.edges.pDeps[1] = jobSecond;
				} else {
					// Reallocate if the previous value was a power of 2
					const bool isPow2 = core::is_pow2(depCnt0);
					if (isPow2) {
						const auto nextPow2 = depCnt0 << 1;
						auto* pPrev = firstData.edges.pDeps;
						// TODO: Use custom allocator
						firstData.edges.pDeps = mem::AllocHelper::alloc<JobHandle>(nextPow2);
						if (pPrev != nullptr) {
							GAIA_FOR(depCnt0) firstData.edges.pDeps[i] = pPrev[i];
							mem::AllocHelper::free(pPrev);
						}
					}

					// Append new dependencies
					firstData.edges.pDeps[depCnt0] = jobSecond;
				}
			}

#if GAIA_ASSERT_ENABLED
			void dep_refresh_internal(JobHandle jobFirst, JobHandle jobSecond) const {
				GAIA_ASSERT(jobFirst != (JobHandle)JobNull_t{});
				GAIA_ASSERT(jobSecond != (JobHandle)JobNull_t{});

				const auto& firstData = data(jobFirst);
				const auto depCnt = firstData.edges.depCnt;

				if (depCnt <= 1) {
					GAIA_ASSERT(firstData.edges.dep == jobSecond);
				} else {
					GAIA_ASSERT(firstData.edges.pDeps != nullptr);
					bool found = false;
					GAIA_FOR(firstData.edges.depCnt) {
						if (firstData.edges.pDeps[i] == jobSecond) {
							found = true;
							break;
						}
					}
					GAIA_ASSERT(found);
				}
			}
#endif
		};

		namespace detail {
			void signal_edge(JobContainer& jobData) {
				JobManager::signal_edge(jobData);
			}
		} // namespace detail
		//! \endcond
	} // namespace mt
} // namespace gaia
