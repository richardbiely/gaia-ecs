#pragma once

#include "gaia/config/config.h"
#include "gaia/config/profiler.h"

#if GAIA_PLATFORM_WINDOWS
	#include <cstdio>
	#include <cstdlib>
	#include <cwchar>

	#include "gaia/mt/win32.h"
#endif

#define GAIA_THREAD_OFF 0
#define GAIA_THREAD_STD 1
#define GAIA_THREAD_PTHREAD 2

#if GAIA_PLATFORM_WINDOWS || GAIA_PLATFORM_WASM
	#include <thread>
	// Emscripten supports std::thread if compiled with -sUSE_PTHREADS=1.
	// Otherwise, std::thread calls are no-ops that compile but do not run concurrently.
	#define GAIA_THREAD std::thread
	#define GAIA_THREAD_PLATFORM GAIA_THREAD_STD
#elif GAIA_PLATFORM_APPLE
	#include <cerrno>
	#include <pthread.h>
	#include <pthread/sched.h>
	#include <sys/qos.h>
	#include <sys/sysctl.h>
	#define GAIA_THREAD pthread_t
	#define GAIA_THREAD_PLATFORM GAIA_THREAD_PTHREAD
#elif GAIA_PLATFORM_LINUX
	#include <cerrno>
	#include <cstdio>
	#include <pthread.h>
	#include <unistd.h>
	#define GAIA_THREAD pthread_t
	#define GAIA_THREAD_PLATFORM GAIA_THREAD_PTHREAD
#elif GAIA_PLATFORM_FREEBSD
	#include <cerrno>
	#include <pthread.h>
	#include <sys/sysctl.h>
	#define GAIA_THREAD pthread_t
	#define GAIA_THREAD_PLATFORM GAIA_THREAD_PTHREAD
#endif

#include <atomic>
#include <thread>

#include "gaia/cnt/sarray_ext.h"
#include "gaia/core/span.h"
#include "gaia/core/utility.h"
#include "gaia/util/logging.h"

#include "gaia/mt/event.h"
#include "gaia/mt/futex.h"
#include "gaia/mt/jobcommon.h"
#include "gaia/mt/jobhandle.h"
#include "gaia/mt/jobmanager.h"
#include "gaia/mt/jobqueue.h"
#include "gaia/mt/semaphore_fast.h"
#include "gaia/mt/spinlock.h"

namespace gaia {
	namespace mt {

		namespace detail {
			//! Count the CPUs in a sorted sysfs list of single IDs and inclusive ranges.
			//! Return zero for an absent, malformed or overlapping range.
			inline uint32_t cpu_list_count(const char* list) {
				auto readId = [&](uint32_t& id) {
					id = 0;
					if (*list < '0' || *list > '9')
						return false;
					do {
						const auto digit = (uint32_t)(*list++ - '0');
						if (id > (UINT32_MAX - digit) / 10)
							return false;
						id = id * 10 + digit;
					} while (*list >= '0' && *list <= '9');
					return true;
				};

				uint32_t count = 0;
				uint32_t previous = 0;
				for (;;) {
					uint32_t first;
					if (!readId(first) || (count != 0 && first <= previous))
						return 0;
					uint32_t last = first;
					if (*list == '-') {
						++list;
						if (!readId(last) || last < first)
							return 0;
					}
					if (last - first >= UINT32_MAX - count)
						return 0;
					count += last - first + 1;
					previous = last;
					if (*list != ',')
						return *list == 0 || (*list == '\n' && list[1] == 0) ? count : 0;
					++list;
				}
			}

			//! Thread-local worker context pointer paired with the generation captured when bound.
			struct WorkerCtxTls {
				ThreadCtx* pCtx = nullptr;
				uint64_t gen = 0;
			};

			//! Worker context for threads allocated by our thread pool
			inline thread_local WorkerCtxTls tl_workerCtx{};

			//! Stack-backed temporary JobHandle buffer that spills to AllocHelper only for large batches.
			//! Avoids large alloca() frames on worker threads with smaller default stacks.
			template <uint32_t InlineCap = 256>
			class TempJobHandles {
				JobHandle m_inline[InlineCap];
				JobHandle* m_ptr = m_inline;
				uint32_t m_count = 0;

			public:
				explicit TempJobHandles(uint32_t count): m_count(count) {
					if GAIA_UNLIKELY (count > InlineCap)
						m_ptr = mem::AllocHelper::alloc<JobHandle>(count);
				}

				~TempJobHandles() {
					if GAIA_UNLIKELY (m_ptr != m_inline)
						mem::AllocHelper::free(m_ptr);
				}

				TempJobHandles(const TempJobHandles&) = delete;
				TempJobHandles& operator=(const TempJobHandles&) = delete;

				GAIA_NODISCARD JobHandle* data() {
					return m_ptr;
				}
				GAIA_NODISCARD uint32_t size() const {
					return m_count;
				}
			};
		} // namespace detail

		GAIA_MSVC_WARNING_PUSH()
		GAIA_MSVC_WARNING_DISABLE(4324)

		//! Process-wide worker pool for dependent frame and background jobs.
		class GAIA_API ThreadPool final {
			friend class JobManager;

			//! Maximum total execution contexts supported (main + frame workers + background workers).
			static constexpr uint32_t MaxWorkers = 1024;

			//! ID of the main thread
			std::atomic<std::thread::id> m_mainThreadId{};

			//! When true the pool is supposed to finish all work and terminate all threads
			std::atomic_bool m_stop{};
			//! Packed generation: upper 32 bits bump before freeing m_workersCtx, lower 32 bits bump on make_main_thread().
			static constexpr uint64_t WorkerStorageGenStep = 1ULL << 32;
			static constexpr uint64_t MainThreadGenMask = 0xFFFFFFFFULL;
			std::atomic<uint64_t> m_ctxGen{WorkerStorageGenStep | 1ULL};
			//! Dynamically allocated array of worker threads (size = m_workersArrCnt)
			GAIA_THREAD* m_workers = nullptr;
			uint32_t m_workersArrCnt = 0;
			//! Dynamically allocated cache-line-aligned array of worker contexts (size = m_workersCtxCnt)
			ThreadCtx* m_workersCtx = nullptr;
			uint32_t m_workersCtxCnt = 0;
			//! Optional lifecycle callbacks invoked on each spawned worker thread
			WorkerHooks m_workerHooks{};
			//! Global job queue
			MpmcQueue<JobHandle, 1024> m_jobQueue[JobPriorityCnt];
			//! Global queue for background jobs that may span multiple frames.
			MpmcQueue<JobHandle, 1024> m_jobQueueBackground;
			//! The number of spawned frame worker threads.
			uint32_t m_frameWorkersCnt = 0;
			//! The number of spawned background worker threads.
			uint32_t m_backgroundWorkersCnt = 0;
			//! The number of workers dedicated for a given level of job priority
			uint32_t m_workersCnt[JobPriorityCnt]{};
			//! The number of spawned worker threads dedicated for a given level of job priority.
			//! Unlike m_workersCnt this excludes the main thread.
			//! Due to some nuances, it makes things easier to keep this a separate variable
			//! along m_workerCnt.
			uint32_t m_workerThreadsCnt[JobPriorityCnt]{};
			//! Semaphores controlling if the worker threads are allowed to run
			SemaphoreFast m_sem[JobPriorityCnt];
			//! Semaphore controlling if background worker threads are allowed to run
			SemaphoreFast m_semBackground;

			//! Number of threads currently inside the blocking phase of wait().
			//! Forms a Dekker pair with JobManager::finalize() and process() so completion has zero
			//! mutex/futex overhead when no thread is sleeping in wait().
			alignas(GAIA_CACHELINE_SIZE) std::atomic_uint32_t m_waiterCount{0};
			//! Monotonic futex generation bumped whenever a waiter should re-check completion/work.
			alignas(GAIA_CACHELINE_SIZE) std::atomic_uint32_t m_waitEventGen{0};

			//! Manager for internal jobs
			alignas(GAIA_CACHELINE_SIZE) JobManager m_jobManager;
			//! Job allocation mutex
			//! \note Job creation and freeing can happen from any thread, so allocation metadata remains locked.
			//! \note Job storage uses a fixed page table for the full handle range, so adding a job while
			//! unrelated jobs are running does not move existing job containers.
			alignas(GAIA_CACHELINE_SIZE) GAIA_PROF_MUTEX(SpinLock, m_jobAllocMtx);

#if GAIA_ECS_TEST_HOOKS
		public:
			//! Test hook invoked right before a finished job publishes its Done state.
			//! Lets tests stall a job inside that window to check what other threads may observe.
			inline static void (*s_testBeforeFinalize)(JobHandle jobHandle) = nullptr;

			//! True once a waiter has registered to sleep on the pool event.
			bool test_has_waiter() const {
				return m_waiterCount.load(std::memory_order_acquire) != 0;
			}
#endif

		private:
			//! Calls the test hook installed in s_testBeforeFinalize. Does nothing outside test builds.
			//! \param jobHandle Job about to publish its Done state.
			static void test_before_finalize([[maybe_unused]] JobHandle jobHandle) {
#if GAIA_ECS_TEST_HOOKS
				if (s_testBeforeFinalize != nullptr)
					s_testBeforeFinalize(jobHandle);
#endif
			}

		private:
			//! Controls whether restart_workers keeps or reallocates the worker storage arrays.
			//! Reuse keeps m_workersCtx in place so a former main thread's thread-local context pointer
			//! cannot dangle across priority or hook updates that preserve the total slot count.
			enum class WorkerStorageAction : uint8_t { Reuse, Reallocate };

			void bind_main_worker_context() {
				if (m_workersCtxCnt != 0) {
					m_workersCtx[0].tp = this;
					m_workersCtx[0].workerIdx = 0;
					m_workersCtx[0].prio = JobPriority::High;
					if (main_thread())
						detail::tl_workerCtx = {&m_workersCtx[0], m_ctxGen.load(std::memory_order_acquire)};
				}
			}

			GAIA_NOINLINE ThreadCtx* refresh_main_worker_ctx() const noexcept {
				if (m_workersCtxCnt == 0 || !main_thread())
					return nullptr;
				auto* pMainCtx = &m_workersCtx[0];
				detail::tl_workerCtx = {pMainCtx, m_ctxGen.load(std::memory_order_acquire)};
				return pMainCtx;
			}

			//! Returns the validated ThreadCtx for the calling thread on this pool, or nullptr for external
			//! threads and former main threads after make_main_thread() handoff or worker-storage reallocation.
			GAIA_NODISCARD GAIA_FORCEINLINE ThreadCtx* current_worker_ctx() const noexcept {
				auto& tls = detail::tl_workerCtx;
				auto* ctx = tls.pCtx;
				if GAIA_UNLIKELY (ctx == nullptr)
					return nullptr;
				const uint64_t gen = m_ctxGen.load(std::memory_order_relaxed);
				if GAIA_LIKELY (tls.gen == gen)
					return ctx->tp == this ? ctx : nullptr;
				const uint64_t acqGen = m_ctxGen.load(std::memory_order_acquire);
				if ((tls.gen >> 32) != (acqGen >> 32))
					return nullptr;
				if (ctx->tp != this || ctx->workerIdx == 0)
					return nullptr;
				tls.gen = acqGen;
				return ctx;
			}

			void restart_workers(JobPriority splitPrio, uint32_t splitCount, WorkerStorageAction storageAction) {
				if (storageAction == WorkerStorageAction::Reallocate) {
					alloc_worker_storage(m_frameWorkersCnt + 1U + m_backgroundWorkersCnt);
				} else {
					GAIA_FOR(m_workersCtxCnt) m_workersCtx[i].reset();
					GAIA_FOR(m_workersArrCnt) m_workers[i] = {};
				}

				// First worker is considered the main thread.
				// It is also assigned high priority, though the main thread can steal both high and low priority jobs.
				bind_main_worker_context();

				// Create a new set of high and low priority frame threads, then append background threads.
				uint32_t workerIdx = 1;
				if (splitPrio == JobPriority::High)
					set_workers_high_prio_inter(workerIdx, splitCount);
				else
					set_workers_low_prio_inter(workerIdx, splitCount);
				create_background_worker_threads(workerIdx);
			}

			void free_worker_storage() {
				if (m_workers != nullptr) {
					core::call_dtor_n(m_workers, m_workersArrCnt);
					mem::AllocHelper::free(m_workers);
					m_workers = nullptr;
					m_workersArrCnt = 0;
				}
				if (m_workersCtx != nullptr) {
					m_ctxGen.fetch_add(WorkerStorageGenStep, std::memory_order_acq_rel);
					core::call_dtor_n(m_workersCtx, m_workersCtxCnt);
					mem::AllocHelper::free_alig(m_workersCtx);
					m_workersCtx = nullptr;
					m_workersCtxCnt = 0;
				}
			}

			void alloc_worker_storage(uint32_t totalCtxCnt) {
				GAIA_ASSERT(totalCtxCnt >= 1U);
				free_worker_storage();

				m_workersCtx = mem::AllocHelper::alloc_alig<ThreadCtx>(alignof(ThreadCtx), totalCtxCnt);
				GAIA_FOR(totalCtxCnt) new (&m_workersCtx[i]) ThreadCtx();
				m_workersCtxCnt = totalCtxCnt;

				const uint32_t threadCnt = totalCtxCnt - 1U;
				if (threadCnt != 0) {
					m_workers = mem::AllocHelper::alloc<GAIA_THREAD>(threadCnt);
					GAIA_FOR(threadCnt) new (&m_workers[i]) GAIA_THREAD();
					m_workersArrCnt = threadCnt;
				}
			}

			void notify_waiters() {
				if GAIA_UNLIKELY (m_waiterCount.load(std::memory_order_seq_cst) != 0) {
					m_waitEventGen.fetch_add(1, std::memory_order_acq_rel);
					Futex::wake(&m_waitEventGen, detail::WaitMaskAll);
				}
			}

			GAIA_NODISCARD static uint32_t calc_par_group_size(uint32_t itemsToProcess, uint32_t cntWorkers) {
				const uint32_t workers = core::get_max(1U, cntWorkers);
				uint32_t targetTasks = workers;
				if (itemsToProcess > workers * 8U)
					targetTasks = workers * 4U;
				else if (itemsToProcess > workers * 2U)
					targetTasks = workers * 2U;
				const uint32_t groupSize = itemsToProcess / targetTasks + (itemsToProcess % targetTasks != 0U ? 1U : 0U);
				return core::get_max(1U, groupSize);
			}

			ThreadPool() {
				m_stop.store(false);

				make_main_thread();

				const auto hwThreads = hw_thread_cnt();
				const auto hwEffThreads = hw_efficiency_cores_cnt();
				uint32_t hiPrioWorkers = hwThreads;
				if (hwEffThreads < hwThreads)
					hiPrioWorkers -= hwEffThreads;
				// Main thread occupies one high-priority execution context.
				if (hiPrioWorkers > 0)
					--hiPrioWorkers;

				set_max_workers(hwThreads, hiPrioWorkers);
			}

			ThreadPool(ThreadPool&&) = delete;
			ThreadPool(const ThreadPool&) = delete;
			ThreadPool& operator=(ThreadPool&&) = delete;
			ThreadPool& operator=(const ThreadPool&) = delete;

		public:
			//! Returns the process-wide thread-pool instance.
			//! \return Singleton thread pool.
			static ThreadPool& get() {
				static ThreadPool threadPool;
				return threadPool;
			}

			~ThreadPool() {
				reset();
				free_worker_storage();
			}

			//! Make the calling thread the effective main thread from the thread pool perspective
			void make_main_thread() {
				m_mainThreadId.store(std::this_thread::get_id(), std::memory_order_release);
				// Bump only the lower 32-bit main-thread generation without carrying into the upper storage generation.
				uint64_t cur = m_ctxGen.load(std::memory_order_relaxed);
				uint64_t next = 0;
				do {
					const uint64_t nextMain = (cur + 1ULL) & MainThreadGenMask;
					next = (cur & ~MainThreadGenMask) | (nextMain != 0ULL ? nextMain : 1ULL);
				} while (!m_ctxGen.compare_exchange_weak(cur, next, std::memory_order_acq_rel, std::memory_order_relaxed));
				if (m_workersCtxCnt != 0)
					detail::tl_workerCtx = {&m_workersCtx[0], next};
			}

			//! Returns the number of frame worker threads
			//! \return Spawned frame worker count, excluding the main thread.
			GAIA_NODISCARD uint32_t workers() const {
				return m_frameWorkersCnt;
			}

			//! Returns the number of background worker threads
			//! \return Spawned background worker count.
			GAIA_NODISCARD uint32_t background_workers() const {
				return m_backgroundWorkersCnt;
			}

			//! Returns total execution contexts in the pool (main thread + frame workers + background workers).
			//! Dense worker indices returned by worker_idx() lie in [0, total_workers()).
			//! \return Total execution context count.
			GAIA_NODISCARD uint32_t total_workers() const {
				return 1U + m_frameWorkersCnt + m_backgroundWorkersCnt;
			}

			//! Returns the dense worker index of the calling thread.
			//! \return 0 for the effective main thread, 1..total_workers()-1 for spawned pool workers,
			//!         or BadWorkerIdx for external threads.
			GAIA_NODISCARD uint32_t worker_idx() const {
				const auto* ctx = current_worker_ctx();
				if (ctx != nullptr)
					return ctx->workerIdx;
				return main_thread() ? 0U : BadWorkerIdx;
			}

			//! Returns whether the calling thread is the effective main thread of this pool.
			//! \return True on the effective main thread. False otherwise.
			GAIA_NODISCARD bool is_main_thread() const {
				return main_thread();
			}

			//! Returns whether the calling thread is a spawned worker thread of this pool.
			//! \return True on a spawned pool worker thread. False on the main thread or external threads.
			GAIA_NODISCARD bool is_worker_thread() const {
				const auto* ctx = current_worker_ctx();
				return ctx != nullptr && ctx->workerIdx != 0;
			}

			//! Installs optional lifecycle callbacks invoked on each spawned worker thread.
			//! If worker threads are already running, they are cleanly stopped (invoking any previous onExit hook)
			//! and recreated (invoking the new onStart hook).
			//! \param hooks Lifecycle hooks to install.
			//! \warning Must be called from the effective main thread. All active jobs are drained before recreating workers.
			void set_worker_hooks(WorkerHooks hooks) {
				GAIA_ASSERT(main_thread());

				const auto highWorkersCntOld = m_workerThreadsCnt[0];
				reset();

				m_workerHooks = hooks;
				restart_workers(JobPriority::High, highWorkersCntOld, WorkerStorageAction::Reuse);
			}

			//! Set the maximum number of frame execution contexts for this system.
			//! \param count Requested frame execution contexts, including the main thread.
			//!              The number of spawned frame worker threads is one less.
			//! \param countHighPrio Number of spawned high-priority frame worker threads, excluding the main thread.
			//!                      Values larger than the spawned frame worker count are clamped.
			//! \note No-op when the pool is already initialized with the resulting frame and high-priority worker counts.
			//! \warning When counts change, all jobs finish first before worker threads are recreated.
			void set_max_workers(uint32_t count, uint32_t countHighPrio) {
				const auto maxFrameWorkers = MaxWorkers - m_backgroundWorkersCnt;
				const auto workersCnt = core::get_max(core::get_min(maxFrameWorkers, count), 1U);
				const auto frameWorkersCnt = workersCnt - 1U;
				const auto highPrioCnt = core::get_min(countHighPrio, frameWorkersCnt);
				if (m_workersCtxCnt != 0 && m_frameWorkersCnt == frameWorkersCnt && m_workerThreadsCnt[0] == highPrioCnt)
					return;

				// Stop all threads first
				reset();

				m_frameWorkersCnt = frameWorkersCnt;
				restart_workers(JobPriority::High, highPrioCnt, WorkerStorageAction::Reallocate);
			}

			//! Updates the number of worker threads participating at high priority workloads.
			//! \param[out] workerIdx Number of high priority workers.
			//! \param count Requested number of high priority workers.
			//! \warning All jobs are finished first before threads are recreated.
			void set_workers_high_prio_inter(uint32_t& workerIdx, uint32_t count) {
				count = gaia::core::get_min(count, m_frameWorkersCnt);
				m_workerThreadsCnt[0] = count;
				m_workerThreadsCnt[1] = m_frameWorkersCnt - count;
				m_workersCnt[0] = count + 1; // Main thread is always a priority worker
				m_workersCnt[1] = m_workerThreadsCnt[1];

				// Create a new set of high and low priority threads (if any)
				create_worker_threads(workerIdx, JobPriority::High, m_workerThreadsCnt[0]);
				create_worker_threads(workerIdx, JobPriority::Low, m_workerThreadsCnt[1]);
			}

			//! Updates the number of worker threads participating at low priority workloads.
			//! \param[out] workerIdx Number of low priority workers.
			//! \param count Requested number of low priority workers.
			//! \warning All jobs are finished first before threads are recreated.
			void set_workers_low_prio_inter(uint32_t& workerIdx, uint32_t count) {
				const uint32_t realCnt = gaia::core::get_min(count, m_frameWorkersCnt);
				m_workerThreadsCnt[0] = m_frameWorkersCnt - realCnt;
				m_workerThreadsCnt[1] = realCnt;
				m_workersCnt[0] = m_workerThreadsCnt[0] + 1; // Main thread is always a priority worker
				m_workersCnt[1] = m_workerThreadsCnt[1];

				// Create a new set of high and low priority threads (if any)
				create_worker_threads(workerIdx, JobPriority::High, m_workerThreadsCnt[0]);
				create_worker_threads(workerIdx, JobPriority::Low, m_workerThreadsCnt[1]);
			}

			//! Updates the number of worker threads participating at high priority workloads.
			//! \param count Requested number of high-priority frame worker threads.
			//! \note No-op when the pool is already initialized with the resulting high-priority worker count.
			//! \warning When the count changes, all jobs finish first before worker threads are recreated.
			void set_workers_high_prio(uint32_t count) {
				const auto highPrioCnt = core::get_min(count, m_frameWorkersCnt);
				if (m_workersCtxCnt != 0 && m_workerThreadsCnt[0] == highPrioCnt)
					return;

				// Stop all threads first
				reset();
				restart_workers(JobPriority::High, highPrioCnt, WorkerStorageAction::Reuse);
			}

			//! Updates the number of worker threads participating at low priority workloads.
			//! \param count Requested number of low-priority frame worker threads.
			//! \note No-op when the pool is already initialized with the resulting low-priority worker count.
			//! \warning When the count changes, all jobs finish first before worker threads are recreated.
			void set_workers_low_prio(uint32_t count) {
				const auto lowPrioCnt = core::get_min(count, m_frameWorkersCnt);
				if (m_workersCtxCnt != 0 && m_workerThreadsCnt[1] == lowPrioCnt)
					return;

				// Stop all threads first
				reset();
				restart_workers(JobPriority::Low, lowPrioCnt, WorkerStorageAction::Reuse);
			}

			//! Updates the number of worker threads dedicated to background jobs.
			//! Background workers run jobs submitted through sched_background() and
			//! are not used by update(). They share the MaxWorkers limit with frame workers.
			//! \param count Requested number of background worker threads.
			//! \note No-op when the pool is already initialized with the resulting background worker count.
			//! \warning When the count changes, all jobs finish first before worker threads are recreated.
			void set_background_workers(uint32_t count) {
				const auto maxBackgroundWorkers = MaxWorkers - 1;
				count = core::get_min(maxBackgroundWorkers, count);
				if (m_workersCtxCnt != 0 && m_backgroundWorkersCnt == count)
					return;

				const auto frameWorkersCntOld = m_frameWorkersCnt;
				const auto highWorkersCntOld = m_workerThreadsCnt[0];

				// Stop all threads first
				reset();

				m_backgroundWorkersCnt = count;

				const auto maxFrameWorkers = MaxWorkers - m_backgroundWorkersCnt - 1;
				m_frameWorkersCnt = core::get_min(frameWorkersCntOld, maxFrameWorkers);

				restart_workers(JobPriority::High, highWorkersCntOld, WorkerStorageAction::Reallocate);
			}

			//! Makes \a jobSecond depend on \a jobFirst.
			//! This means \a jobSecond will not run until \a jobFirst finishes.
			//! \param jobFirst The job that must complete first.
			//! \param jobSecond The job that will run after \a jobFirst.
			//! \warning This must be called before any of the listed jobs are scheduled.
			void dep(JobHandle jobFirst, JobHandle jobSecond) {
				m_jobManager.dep(std::span(&jobFirst, 1), jobSecond);
			}

			//! Makes \a jobSecond depend on the jobs listed in \a jobsFirst.
			//! This means \a jobSecond will not run until all jobs from \a jobsFirst finish.
			//! \param jobsFirst Jobs that must complete first.
			//! \param jobSecond The job that will run after \a jobsFirst.
			//! \warning This must be called before any of the listed jobs are scheduled.
			void dep(std::span<JobHandle> jobsFirst, JobHandle jobSecond) {
				m_jobManager.dep(jobsFirst, jobSecond);
			}

			//! Makes \a jobSecond depend on \a jobFirst.
			//! This means \a jobSecond will not run until \a jobFirst finishes.
			//! \param jobFirst The job that must complete first.
			//! \param jobSecond The job that will run after \a jobFirst.
			//! \note Unlike dep() this function needs to be called when job handles are reused.
			//! \warning This must be called before any of the listed jobs are scheduled.
			void dep_refresh(JobHandle jobFirst, JobHandle jobSecond) {
				m_jobManager.dep_refresh(std::span(&jobFirst, 1), jobSecond);
			}

			//! Makes \a jobSecond depend on the jobs listed in \a jobsFirst.
			//! This means \a jobSecond will not run until all jobs from \a jobsFirst finish.
			//! \param jobsFirst Jobs that must complete first.
			//! \param jobSecond The job that will run after \a jobsFirst.
			//! \note Unlike dep() this function needs to be called when job handles are reused.
			//! \warning This must be called before any of the listed jobs are scheduled.
			void dep_refresh(std::span<JobHandle> jobsFirst, JobHandle jobSecond) {
				m_jobManager.dep_refresh(jobsFirst, jobSecond);
			}

			//! Creates a threadpool job from \a job.
			//! May be called from the main thread, a pool worker thread, or an external thread.
			//! \tparam TJob Job descriptor type convertible to Job.
			//! \param job Job descriptor to allocate.
			//! \return Job handle of the allocated job.
			template <typename TJob>
			JobHandle add(TJob job) {
				job.priority = final_prio(job);

				auto& mtx = GAIA_PROF_EXTRACT_MUTEX(m_jobAllocMtx);
				core::lock_scope lock(mtx);
				GAIA_PROF_LOCK_MARK(m_jobAllocMtx);

				return m_jobManager.alloc_job(GAIA_MOV(job));
			}

		private:
			void add_n(JobPriority prio, std::span<JobHandle> jobHandles) {
				GAIA_ASSERT(!jobHandles.empty());

				auto& mtx = GAIA_PROF_EXTRACT_MUTEX(m_jobAllocMtx);
				core::lock_scope lock(mtx);
				GAIA_PROF_LOCK_MARK(m_jobAllocMtx);

				for (auto& jobHandle: jobHandles)
					jobHandle = m_jobManager.alloc_job({{}, prio, JobCreationFlags::Default});
			}

			GAIA_NODISCARD ParallelCallbackHandle add_parallel_callback(JobArgsFunc callback, uint32_t refs) {
				auto& mtx = GAIA_PROF_EXTRACT_MUTEX(m_jobAllocMtx);
				core::lock_scope lock(mtx);
				GAIA_PROF_LOCK_MARK(m_jobAllocMtx);

				return m_jobManager.alloc_parallel_callback(GAIA_MOV(callback), refs);
			}

			void release_parallel_callback(ParallelCallbackHandle handle) {
				if (!m_jobManager.release_parallel_callback_ref(handle))
					return;

				// Destroyed once the lock is released so the callback's destructor may use the thread pool.
				JobArgsFunc callback;
				{
					auto& mtx = GAIA_PROF_EXTRACT_MUTEX(m_jobAllocMtx);
					core::lock_scope lock(mtx);
					GAIA_PROF_LOCK_MARK(m_jobAllocMtx);

					callback = m_jobManager.free_parallel_callback(handle);
				}
			}

			void release_job(JobHandle jobHandle) {
				// run() already ended the callable's lifetime. What is left, a trivially destructible callable or heap
				// storage, is released once the lock is released.
				JobFunc func;
				{
					auto& mtx = GAIA_PROF_EXTRACT_MUTEX(m_jobAllocMtx);
					core::lock_scope lock(mtx);
					GAIA_PROF_LOCK_MARK(m_jobAllocMtx);

					func = m_jobManager.free_job(jobHandle);
				}
			}

			//! Creates the job callable that runs items [\a idxStart, \a idxEnd) of the shared parallel callback
			//! \a callbackHandle and then drops this job's reference to it.
			//! \param callbackHandle Shared callback of the parallel job.
			//! \param idxStart First item index processed by the job.
			//! \param idxEnd One-past-the-last item index processed by the job.
			//! \return Callable stored inline in the job.
			GAIA_NODISCARD JobFunc
			parallel_group_func(ParallelCallbackHandle callbackHandle, uint32_t idxStart, uint32_t idxEnd) {
				auto func = [this, callbackHandle, idxStart, idxEnd]() {
					JobArgs args;
					args.idxStart = idxStart;
					args.idxEnd = idxEnd;
					m_jobManager.invoke_parallel_callback(callbackHandle, args);
					release_parallel_callback(callbackHandle);
				};
				static_assert(JobFunc::stores_inline<decltype(func)>(), "Parallel group jobs must not allocate");
				return JobFunc(GAIA_MOV(func));
			}

			//! Creates the job callable that runs items [\a idxStart, \a idxEnd) of the non-owning parallel job \a job.
			//! \param job Non-owning parallel job descriptor.
			//! \param idxStart First item index processed by the job.
			//! \param idxEnd One-past-the-last item index processed by the job.
			//! \return Callable stored inline in the job.
			GAIA_NODISCARD static JobFunc parallel_group_func(const JobParallelRef& job, uint32_t idxStart, uint32_t idxEnd) {
				auto func = [pCtx = job.pCtx, invoke = job.invoke, idxStart, idxEnd]() {
					JobArgs args;
					args.idxStart = idxStart;
					args.idxEnd = idxEnd;
					invoke(pCtx, args);
				};
				static_assert(JobFunc::stores_inline<decltype(func)>(), "Parallel group jobs must not allocate");
				return JobFunc(GAIA_MOV(func));
			}

		public:
			//! Deletes a job handle \a jobHandle from the threadpool.
			//! The job's callable, and everything it captured, is destroyed on the calling thread.
			//! \param jobHandle Completed or clear job to delete.
			//! \warning Job handle must not be used by any worker thread and can not be used
			//!          by any active job handles as a dependency.
			void del([[maybe_unused]] JobHandle jobHandle) {
				GAIA_ASSERT(jobHandle != (JobHandle)JobNull_t{});

				// Destroyed once the lock is released so the callable's destructor may use the thread pool.
				JobFunc func;
				{
					auto& mtx = GAIA_PROF_EXTRACT_MUTEX(m_jobAllocMtx);
					core::lock_scope lock(mtx);
					GAIA_PROF_LOCK_MARK(m_jobAllocMtx);
					if (!m_jobManager.valid(jobHandle))
						return;

#if GAIA_ASSERT_ENABLED
					{
						const auto& jobData = m_jobManager.data(jobHandle);
						GAIA_ASSERT(jobData.state == 0 || m_jobManager.done(jobData));
					}
#endif

					func = m_jobManager.free_job(jobHandle);
				}
			}

			//! Pushes \a jobHandles into the internal queue so worker threads
			//! can pick them up and execute them.
			//! If there are more jobs than the queue can handle it puts the calling
			//! thread to sleep until workers consume enough jobs.
			//! \warning Once submitted, dependencies can't be modified for this job.
			//! \param jobHandles Jobs to submit.
			void submit(std::span<JobHandle> jobHandles) {
				if (jobHandles.empty())
					return;

				GAIA_PROF_SCOPE(tp::submitn);

				detail::TempJobHandles<256> tmpHandles((uint32_t)jobHandles.size());
				auto* pHandles = tmpHandles.data();

				uint32_t cnt = 0;
				for (auto handle: jobHandles) {
					GAIA_ASSERT(handle != (JobHandle)JobNull_t{});

					auto& jobData = m_jobManager.data(handle);
					if GAIA_UNLIKELY (jobData.generation() != handle.gen())
						continue;

					const auto state = m_jobManager.submit(jobData) & JobState::DEP_BITS_MASK;
					// Jobs that were already submitted won't be submitted again.
					// We can only accept the job if it has no pending dependencies.
					if (state != 0)
						continue;

					pHandles[cnt++] = handle;
				}

				auto* ctx = current_worker_ctx();
				process(std::span(pHandles, cnt), ctx);
			}

			//! Pushes \a jobHandle into the internal queue so worker threads
			//! can pick it up and execute it.
			//! If there are more jobs than the queue can handle it puts the calling
			//! thread to sleep until workers consume enough jobs.
			//! \warning Once submitted, dependencies can't be modified for this job.
			//! \param jobHandle Job to submit.
			void submit(JobHandle jobHandle) {
				GAIA_ASSERT(jobHandle != (JobHandle)JobNull_t{});
				GAIA_PROF_SCOPE(tp::submit);

				auto& jobData = m_jobManager.data(jobHandle);
				if GAIA_UNLIKELY (jobData.generation() != jobHandle.gen())
					return;

				const auto state = m_jobManager.submit(jobData) & JobState::DEP_BITS_MASK;
				if (state != 0)
					return;

				auto* ctx = current_worker_ctx();
				process(std::span(&jobHandle, 1), ctx);
			}

			//! Resets completed jobs to the clear reusable state without waiting.
			//! \param jobHandles Completed jobs to reset.
			void reset_state(std::span<JobHandle> jobHandles) {
				if (jobHandles.empty())
					return;

				GAIA_PROF_SCOPE(tp::reset);

				for (auto handle: jobHandles) {
					auto& jobData = m_jobManager.data(handle);
					m_jobManager.reset_state(jobData);
				}
			}

			//! Resets a completed job to the clear reusable state without waiting.
			//! \param jobHandle Completed job to reset.
			void reset_state(JobHandle jobHandle) {
				reset_state(std::span(&jobHandle, 1));
			}

			//! Waits for \a jobHandles to finish and resets them to a reusable state.
			//! \param jobHandles Jobs to wait for and reset.
			//! \warning Handles that were auto-deleted (non-manual jobs) are skipped.
			void reset(std::span<JobHandle> jobHandles) {
				if (jobHandles.empty())
					return;

				GAIA_PROF_SCOPE(tp::reset_wait);

				// Wait first to avoid resetting one handle while another one still depends on it.
				for (auto handle: jobHandles) {
					if (handle == (JobHandle)JobNull_t{})
						continue;
					wait(handle);
				}

				for (auto handle: jobHandles) {
					if (handle == (JobHandle)JobNull_t{})
						continue;

					auto& jobData = m_jobManager.data(handle);
					//! Automatic jobs belong to the worker even between Done and Released.
					const auto identity = jobData.identity.load(std::memory_order_acquire);
					if ((identity & JobHandle::GenMask) != handle.gen() ||
							((identity >> JobHandle::GenBits) & JobCreationFlags::ManualDelete) == 0U)
						continue;

					m_jobManager.reset_state(jobData);
				}
			}

			//! Waits for \a jobHandle to finish and resets it to a reusable state.
			//! \param jobHandle Job to wait for and reset.
			void reset(JobHandle jobHandle) {
				reset(std::span(&jobHandle, 1));
			}

			//! Schedules a job to run on a worker thread.
			//! \param job Job descriptor
			//! \warning Must be used from the main thread.
			//! \warning Dependencies can't be modified for this job.
			//! \return Job handle of the scheduled job.
			JobHandle sched(Job job) {
				JobHandle jobHandle = add(GAIA_MOV(job));
				submit(jobHandle);
				return jobHandle;
			}

			//! Schedules a job to run on background workers.
			//! Background jobs are not drained by update() and may span multiple frames.
			//! If no background workers are configured, wait() is the explicit fallback
			//! path that can execute queued background work on the calling thread.
			//! \param job Job descriptor.
			//! \warning Must be used from the main thread.
			//! \warning Dependencies can't be modified for this job.
			//! \return Job handle of the scheduled background job.
			JobHandle sched_background(Job job) {
				job.flags = (JobCreationFlags)((uint8_t)job.flags | (uint8_t)JobCreationFlags::Background);
				JobHandle jobHandle = add(GAIA_MOV(job));
				submit(jobHandle);
				return jobHandle;
			}

			//! Schedules a job to run on a worker thread.
			//! \param job Job descriptor
			//! \param dependsOn Job we depend on
			//! \warning Must be used from the main thread.
			//! \warning Dependencies can't be modified for this job.
			//! \return Job handle of the scheduled job.
			JobHandle sched(Job job, JobHandle dependsOn) {
				JobHandle jobHandle = add(GAIA_MOV(job));
				dep(dependsOn, jobHandle);
				submit(jobHandle);
				return jobHandle;
			}

			//! Schedules a job to run on worker threads in parallel.
			//! \param job Job descriptor
			//! \param itemsToProcess Total number of work items
			//! \param groupSize Group size per created job. If zero the threadpool decides the group size.
			//! \warning Must be used from the main thread.
			//! \warning Dependencies can't be modified for this job.
			//! \return Job handle of the scheduled batch of jobs.
			JobHandle sched_par(JobParallel job, uint32_t itemsToProcess, uint32_t groupSize) {
				// Empty data set are considered wrong inputs
				GAIA_ASSERT(itemsToProcess != 0);
				if (itemsToProcess == 0)
					return JobNull;

				// Don't add new jobs once stop was requested
				if GAIA_UNLIKELY (m_stop)
					return JobNull;

				// Make sure the right priority is selected
				const auto prio = job.priority = final_prio(job);

				// No group size was given, make a guess based on the set size
				if (groupSize == 0)
					groupSize = calc_par_group_size(itemsToProcess, m_workersCnt[(uint32_t)prio]);

				const auto jobs = (itemsToProcess / groupSize) + (itemsToProcess % groupSize != 0U ? 1U : 0U);

				// Only one job is created, use the job directly.
				if (jobs == 1) {
					const uint32_t groupJobIdxEnd = groupSize < itemsToProcess ? groupSize : itemsToProcess;
					// The only job owns the callback directly. The closure is larger than JobFunc::InlineSize, so it is
					// allocated on the general heap and destroyed by the worker once the job ran. That is cheaper than a
					// shared callback record, which would take the job allocation lock twice.
					auto groupJobFunc = [func = GAIA_MOV(job.func), groupJobIdxEnd]() {
						JobArgs args;
						args.idxStart = 0;
						args.idxEnd = groupJobIdxEnd;
						func(args);
					};
					auto handle = add(Job{GAIA_MOV(groupJobFunc), prio, JobCreationFlags::Default});
					submit(handle);
					return handle;
				}

				// Multiple jobs need to be parallelized. They share the callback through the callback pool. The last job
				// to finish with it destroys it, before that job is reported done. Each job stores only an inline callable.
				auto callbackHandle = add_parallel_callback(GAIA_MOV(job.func), jobs);

				// Create a sync job and assign it as their dependency.
				detail::TempJobHandles<256> tmpHandles(jobs + 1);
				auto* pHandles = tmpHandles.data();
				std::span<JobHandle> handles(pHandles, jobs + 1);

				add_n(prio, handles);

#if GAIA_ASSERT_ENABLED
				for (auto jobHandle: handles)
					GAIA_ASSERT(m_jobManager.is_clear(jobHandle));
#endif

				// Work jobs
				for (uint32_t jobIndex = 0; jobIndex < jobs; ++jobIndex) {
					const uint32_t groupJobIdxStart = jobIndex * groupSize;
					const uint32_t groupJobIdxEnd =
							core::get_min(groupSize, itemsToProcess - groupJobIdxStart) + groupJobIdxStart;

					auto& jobData = m_jobManager.data(pHandles[jobIndex]);
					jobData.func = parallel_group_func(callbackHandle, groupJobIdxStart, groupJobIdxEnd);
					jobData.prio = prio;
				}
				// Sync job
				{
					auto& jobData = m_jobManager.data(pHandles[jobs]);
					jobData.prio = prio;
				}

				// Assign the sync job as a dependency for work jobs
				dep(handles.subspan(0, jobs), pHandles[jobs]);

				// Submit the jobs to the threadpool.
				// This is a point of no return. After this point no more changes to jobs are possible.
				const JobHandle syncHandle = pHandles[jobs];
				submit(handles);
				return syncHandle;
			}

			//! Schedules a non-owning parallel job descriptor on worker threads.
			//! May be called from the main thread, a pool worker thread, or an external thread.
			//! \param job Non-owning job descriptor.
			//! \param itemsToProcess Total number of work items.
			//! \param groupSize Group size per created job. If zero the threadpool decides the group size.
			//! \warning The pointed-to context must remain alive until the returned handle completes.
			//! \return Job handle of the scheduled batch of jobs.
			JobHandle sched_par(JobParallelRef job, uint32_t itemsToProcess, uint32_t groupSize) {
				GAIA_ASSERT(job.pCtx != nullptr);
				GAIA_ASSERT(job.invoke != nullptr);

				GAIA_ASSERT(itemsToProcess != 0);
				if (itemsToProcess == 0)
					return JobNull;

				if GAIA_UNLIKELY (m_stop)
					return JobNull;

				const auto prio = job.priority = final_prio(job);

				if (groupSize == 0)
					groupSize = calc_par_group_size(itemsToProcess, m_workersCnt[(uint32_t)prio]);

				const auto jobs = itemsToProcess / groupSize + (itemsToProcess % groupSize != 0U ? 1U : 0U);

				if (jobs == 1) {
					const uint32_t groupJobIdxEnd = groupSize < itemsToProcess ? groupSize : itemsToProcess;
					auto handle = add(Job{parallel_group_func(job, 0, groupJobIdxEnd), prio, JobCreationFlags::Default});
					submit(handle);
					return handle;
				}

				detail::TempJobHandles<256> tmpHandles(jobs + 1);
				auto* pHandles = tmpHandles.data();
				std::span<JobHandle> handles(pHandles, jobs + 1);

				add_n(prio, handles);

#if GAIA_ASSERT_ENABLED
				for (auto jobHandle: handles)
					GAIA_ASSERT(m_jobManager.is_clear(jobHandle));
#endif

				for (uint32_t jobIndex = 0; jobIndex < jobs; ++jobIndex) {
					const uint32_t groupJobIdxStart = jobIndex * groupSize;
					const uint32_t groupJobIdxEnd =
							core::get_min(groupSize, itemsToProcess - groupJobIdxStart) + groupJobIdxStart;

					auto& jobData = m_jobManager.data(pHandles[jobIndex]);
					jobData.func = parallel_group_func(job, groupJobIdxStart, groupJobIdxEnd);
					jobData.prio = prio;
				}
				{
					auto& jobData = m_jobManager.data(pHandles[jobs]);
					jobData.prio = prio;
				}

				dep(handles.subspan(0, jobs), pHandles[jobs]);
				const JobHandle syncHandle = pHandles[jobs];
				submit(handles);
				return syncHandle;
			}

			//! Checks whether \a jobHandle finished executing, without waiting and without running any job.
			//! Once it returns true, everything the job wrote is visible to the calling thread.
			//! \param jobHandle A ManualDelete job that was submitted and not deleted yet. An automatically deleted
			//!                  job releases its handle when it finishes, so it can not be polled.
			//! \return True when the job is done.
			GAIA_NODISCARD bool done(JobHandle jobHandle) const {
				GAIA_ASSERT(jobHandle != (JobHandle)JobNull_t{});

				const auto& jobData = m_jobManager.data(jobHandle);
				GAIA_ASSERT(jobData.generation() == jobHandle.gen());
				return JobManager::done(jobData);
			}

			//! Returns true when \a jobHandle is still live and has been submitted without finishing yet.
			//! Safe for ManualDelete jobs that were created or reset without submission.
			//! \param jobHandle Job handle to inspect.
			//! \return True when \a jobHandle is currently submitted or running.
			GAIA_NODISCARD bool is_submitted(JobHandle jobHandle) const {
				if (jobHandle == (JobHandle)JobNull_t{})
					return false;

				const auto& jobData = m_jobManager.data(jobHandle);
				const auto expectedGen = jobHandle.gen();
				if (jobData.generation() != expectedGen)
					return false;

				const auto stateBits = jobData.state.load(std::memory_order_acquire) & JobState::STATE_BITS_MASK;
				if (jobData.generation() != expectedGen)
					return false;

				return stateBits >= JobState::Submitted && stateBits < JobState::Done;
			}

			//! Waits for \a jobHandle only if it is still live and has been submitted.
			//! Safe for ManualDelete jobs that were created or reset without submission.
			//! \param jobHandle Job handle to inspect and optionally wait on.
			void wait_if_submitted(JobHandle jobHandle) {
				if (is_submitted(jobHandle))
					wait(jobHandle);
			}

			//! Wait until a job associated with the jobHandle finishes executing.
			//! May be called from the main thread, a pool worker thread (supporting nested fork-join),
			//! or an external thread.
			//! Pool threads participate in job processing while waiting so nested waits cannot deadlock.
			//! For background jobs, frame threads only run background work when no background workers are configured.
			//! \param jobHandle Job handle to wait for.
			void wait(JobHandle jobHandle) {
				GAIA_PROF_SCOPE(tp::wait);

				// Skip waiting for unset job handles.
				if (jobHandle == (JobHandle)JobNull_t{})
					return;

				auto& jobData = m_jobManager.data(jobHandle);
				const auto expectedGen = jobHandle.gen();
				const auto identity = jobData.identity.load(std::memory_order_acquire);
				if ((identity & JobHandle::GenMask) != expectedGen)
					return;

				const bool waitBackground = ((identity >> JobHandle::GenBits) & JobCreationFlags::Background) != 0U;
				const auto targetPrio = jobHandle.prio() != 0 ? JobPriority::Low : JobPriority::High;

				auto* ctx = current_worker_ctx();
				if GAIA_UNLIKELY (ctx == nullptr)
					ctx = refresh_main_worker_ctx();

				auto isDone = [&]() -> bool {
					const auto state = jobData.state.load(std::memory_order_acquire);
					if ((state & JobState::STATE_BITS_MASK) >= JobState::Done)
						return true;
					return jobData.generation() != expectedGen;
				};

				if (isDone())
					return;

				// Waiting for a job that has not been initialized is nonsense.
				GAIA_ASSERT(
						jobData.state.load(std::memory_order_acquire) != 0 ||
						jobData.generation() != expectedGen);

				auto tryHelpWork = [&](JobHandle& outHandle) -> bool {
					auto* helpCtx = ctx;
					if GAIA_UNLIKELY (helpCtx == nullptr && m_workersCtxCnt != 0 && m_stop.load(std::memory_order_acquire))
						helpCtx = &m_workersCtx[0];
					if (helpCtx != nullptr) {
						const bool canHelpBackground = waitBackground &&
								(helpCtx->background || m_backgroundWorkersCnt == 0 || m_stop.load(std::memory_order_acquire));
						if (canHelpBackground && try_fetch_background_job(outHandle))
							return true;
						if (try_fetch_job(*helpCtx, outHandle))
							return true;
						// Cross-priority nested wait(): if our own queue has no work and we are waiting on a frame
						// job of another priority class, help that target priority so workers cannot deadlock.
						if (!waitBackground && (helpCtx->background || (helpCtx->workerIdx != 0 && helpCtx->prio != targetPrio))) {
							if (try_fetch_prio(*helpCtx, targetPrio, outHandle))
								return true;
						}
						return false;
					}

					// External non-pool thread: only help execute when there are no spawned workers for the target lane.
					if (waitBackground)
						return m_backgroundWorkersCnt == 0 && try_fetch_background_job(outHandle);

					if (m_workerThreadsCnt[(uint32_t)targetPrio] == 0) {
						if (m_jobQueue[(uint32_t)targetPrio].try_pop(outHandle))
							return true;
						if (try_steal_job(BadWorkerIdx, targetPrio, outHandle))
							return true;
					}
					return false;
				};

				while (!isDone()) {
					JobHandle otherJobHandle;
					if (tryHelpWork(otherJobHandle)) {
						if (run(otherJobHandle, ctx))
							continue;
					}

					// Dekker-ordered sleep protocol paired with notify_waiters() in run() and process().
					const uint32_t gen = m_waitEventGen.load(std::memory_order_acquire);
					m_waiterCount.fetch_add(1, std::memory_order_seq_cst);

					const auto state = jobData.state.load(std::memory_order_seq_cst);
					const bool finished = ((state & JobState::STATE_BITS_MASK) >= JobState::Done) ||
																(jobData.generation() != expectedGen);
					if (!finished) {
						if (tryHelpWork(otherJobHandle)) {
							m_waiterCount.fetch_sub(1, std::memory_order_relaxed);
							(void)run(otherJobHandle, ctx);
							continue;
						}
						Futex::wait(&m_waitEventGen, gen, detail::WaitMaskAny);
					}

					m_waiterCount.fetch_sub(1, std::memory_order_relaxed);
				}
			}

			//! Uses the main thread to help with frame job processing.
			//! Background jobs are intentionally excluded from update().
			void update() {
				GAIA_ASSERT(main_thread());
				main_thread_tick();
			}

			//! Returns the number of HW threads available on the system. 1 is minimum.
			//! \return The number of hardware threads or 1 if failed.
			GAIA_NODISCARD static uint32_t hw_thread_cnt() {
				auto hwThreads = (uint32_t)std::thread::hardware_concurrency();
				return core::get_max(1U, hwThreads);
			}

			//! Returns the number of efficiency cores of the system.
			//! \return The number of efficiency cores. 0 if failed, or if there are no such cores.
			GAIA_NODISCARD static uint32_t hw_efficiency_cores_cnt() {
				uint32_t efficiencyCores = 0;
#if GAIA_PLATFORM_APPLE
				size_t size = sizeof(efficiencyCores);
				if (sysctlbyname("hw.perflevel1.logicalcpu", &efficiencyCores, &size, nullptr, 0) != 0)
					return 0;
#elif GAIA_PLATFORM_FREEBSD
				int cpuIndex = 0;
				char oidName[32];
				int coreType;
				size_t size = sizeof(coreType);
				while (true) {
					GAIA_STRFMT(oidName, sizeof(oidName), "dev.cpu.%d.coretype", cpuIndex);
					if (sysctlbyname(oidName, &coreType, &size, nullptr, 0) != 0)
						break; // Stop on the last CPU index

					// 0 = performance core
					// 1 = efficiency core
					if (coreType == 1)
						++efficiencyCores;

					++cpuIndex;
				}
#elif GAIA_PLATFORM_WINDOWS
				const auto getProcessorInfo =
						win32::kernel32_func<win32::GetLogicalProcessorInformationExFunc>("GetLogicalProcessorInformationEx");
				if (getProcessorInfo == nullptr)
					return 0;

				unsigned long length = 0;

				//! The size probe reports insufficient buffer and sets the required byte count.
				(void)getProcessorInfo(win32::RelationProcessorCore, nullptr, &length);
				if (length == 0)
					return 0;

				// Allocate enough memory
				auto* pBuffer = (char*)malloc(length);
				if (pBuffer == nullptr)
					return 0;

				// Retrieve the data
				if (!getProcessorInfo(win32::RelationProcessorCore, pBuffer, &length)) {
					free(pBuffer);
					return 0;
				}

				uint32_t heterogenousCnt = 0;

				// Iterate over processor core entries.
				// On Windows we can't directly tell  whether a core is an efficiency core or a performance core.
				// Instead:
				// - lower EfficiencyClass values correspond to more efficient cores
				// - higher EfficiencyClass values correspond to higher performance cores
				// - EfficiencyClass is zero for homogeneous CPU architectures
				// Therefore, to count efficiency cores on Windows, we will count cores where EfficiencyClass == 0.
				// On heterogeneous this should gives us the correct results.
				// On homogenous architectures, the value is always 0 so rather than calculating the number of efficiency
				// cores, we would calculate the number of performance cores. For the sake of correctness, if all cores return
				// 0, we use 0 for the number of efficiency cores.
				// Each SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX entry starts with its relationship and its size.
				for (const char* ptr = pBuffer; ptr < pBuffer + length;) {
					int relationship = 0;
					unsigned long size = 0;
					memcpy(&relationship, ptr, sizeof(relationship));
					memcpy(&size, ptr + sizeof(relationship), sizeof(size));
					if (size == 0)
						break;
					if (relationship == win32::RelationProcessorCore) {
						const auto efficiencyClass = (uint8_t)ptr[win32::ProcessorInfoEfficiencyClassOffset];
						if (efficiencyClass == 0)
							++efficiencyCores;
						else
							++heterogenousCnt;
					}
					ptr += size;
				}

				if (heterogenousCnt == 0)
					efficiencyCores = 0;

				free(pBuffer);
#elif GAIA_PLATFORM_LINUX
				//! Intel hybrid systems expose a CPU list in a regular sysfs attribute.
				auto* file = std::fopen("/sys/devices/cpu_atom/cpus", "r");
				if (file == nullptr)
					return 0;
				char list[4096];
				if (std::fgets(list, sizeof(list), file) != nullptr && std::fgetc(file) == EOF && !std::ferror(file))
					efficiencyCores = detail::cpu_list_count(list);
				std::fclose(file);
#endif
				return efficiencyCores;
			}

		private:
			static void* thread_func(void* pCtx) {
				auto& ctx = *(ThreadCtx*)pCtx;

				detail::tl_workerCtx = {&ctx, ctx.tp->m_ctxGen.load(std::memory_order_acquire)};

				// Set the worker thread name.
				// Needs to be called from inside the thread because some platforms
				// can change the name only when run from the specific thread.
				ctx.tp->set_thread_name(ctx.workerIdx, ctx.prio);

				// Set the worker thread priority
				ctx.tp->set_thread_priority(ctx.workerIdx, ctx.prio);

				if (ctx.tp->m_workerHooks.onStart != nullptr)
					ctx.tp->m_workerHooks.onStart(ctx.tp->m_workerHooks.pCtx, ctx.workerIdx);

				// Process jobs
				ctx.tp->worker_loop(ctx);

				if (ctx.tp->m_workerHooks.onExit != nullptr)
					ctx.tp->m_workerHooks.onExit(ctx.tp->m_workerHooks.pCtx, ctx.workerIdx);

				detail::tl_workerCtx = {};

				return nullptr;
			}

			//! Creates a thread
			//! \param workerIdx Worker index
			//! \param prio Priority used for the thread
			//! \param background True when creating a background worker
			void create_thread(uint32_t workerIdx, JobPriority prio, bool background) {
				// Idx 0 is reserved for the main thread
				GAIA_ASSERT(workerIdx > 0);

				auto& ctx = m_workersCtx[workerIdx];
				ctx.tp = this;
				ctx.workerIdx = workerIdx;
				ctx.prio = prio;
				ctx.background = background;
				ctx.threadCreated = false;

#if GAIA_THREAD_PLATFORM == GAIA_THREAD_STD
				m_workers[workerIdx - 1] = std::thread([&ctx]() {
					thread_func((void*)&ctx);
				});
#else
				pthread_attr_t attr{};
				int ret = pthread_attr_init(&attr);
				if (ret != 0) {
					GAIA_LOG_W("pthread_attr_init failed for worker thread %u. ErrCode = %d", workerIdx, ret);
					return;
				}

				///////////////////////////////////////////////////////////////////////////
				// Apple's recommendation for Apple Silicon for games / high-perf software
				// ========================================================================
				// Per frame              | Scheduling policy     | QoS class / Priority
				// ========================================================================
				// Main thread            |     SCHED_OTHER       | QOS_CLASS_USER_INTERACTIVE (47)
				// Render/Audio thread    |     SCHED_RR          | 45
				// Workers High Prio      |     SCHED_RR          | 39-41
				// Workers Low Prio       |     SCHED_OTHER       | QOS_CLASS_USER_INTERACTIVE (38)
				// ========================================================================
				// Multiple-frames        |                       |
				// ========================================================================
				// Async Workers High Prio|     SCHED_OTHER       | QOS_CLASS_USER_INITIATED (37)
				// Async Workers Low Prio |     SCHED_OTHER       | QOS_CLASS_DEFAULT (31)
				// Prefetching/Streaming  |     SCHED_OTHER       | QOS_CLASS_UTILITY (20)
				// ========================================================================

				if (prio == JobPriority::Low) {
	#if GAIA_PLATFORM_APPLE
					ret = pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INTERACTIVE, -9); // 47-9=38
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_set_qos_class_np failed for worker thread %u [prio=%u]. ErrCode = %d", workerIdx,
								(uint32_t)prio, ret);
					}
	#else
					ret = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_setinheritsched PTHREAD_EXPLICIT_SCHED failed for worker thread %u [prio=%u]. ErrCode = %d",
								workerIdx, (uint32_t)prio, ret);
					}

					ret = pthread_attr_setschedpolicy(&attr, SCHED_OTHER);
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_setschedpolicy SCHED_OTHER failed for worker thread %u [prio=%u]. ErrCode = %d",
								workerIdx, (uint32_t)prio, ret);
					}

					int prioMax = core::get_min(38, sched_get_priority_max(SCHED_OTHER));
					int prioMin = core::get_min(prioMax, sched_get_priority_min(SCHED_OTHER));
					int prioUse = core::get_min(prioMin + 5, prioMax);
					prioUse = core::get_max(prioUse, prioMin);
					sched_param param{};
					param.sched_priority = prioUse;

					ret = pthread_attr_setschedparam(&attr, &param);
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_setschedparam %d failed for worker thread %u [prio=%u]. ErrCode = %d",
								param.sched_priority, workerIdx, (uint32_t)prio, ret);
					}
	#endif
				} else {
					ret = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_setinheritsched PTHREAD_EXPLICIT_SCHED failed for worker thread %u [prio=%u]. ErrCode = %d",
								workerIdx, (uint32_t)prio, ret);
					}

					ret = pthread_attr_setschedpolicy(&attr, SCHED_RR);
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_setschedpolicy SCHED_RR failed for worker thread %u [prio=%u]. ErrCode = %d", workerIdx,
								(uint32_t)prio, ret);
					}

					int prioMax = core::get_min(41, sched_get_priority_max(SCHED_RR));
					int prioMin = core::get_min(prioMax, sched_get_priority_min(SCHED_RR));
					int prioUse = core::get_max(prioMax - 5, prioMin);
					prioUse = core::get_min(prioUse, prioMax);
					sched_param param{};
					param.sched_priority = prioUse;

					ret = pthread_attr_setschedparam(&attr, &param);
					if (ret != 0) {
						GAIA_LOG_W(
								"pthread_attr_setschedparam %d failed for worker thread %u [prio=%u]. ErrCode = %d",
								param.sched_priority, workerIdx, (uint32_t)prio, ret);
					}
				}

				// Create the thread with given attributes
				ret = pthread_create(&m_workers[workerIdx - 1], &attr, thread_func, (void*)&ctx);
				if (ret == EPERM) {
					pthread_attr_t fallbackAttr{};
					if (pthread_attr_init(&fallbackAttr) == 0) {
						ret = pthread_create(&m_workers[workerIdx - 1], &fallbackAttr, thread_func, (void*)&ctx);
						pthread_attr_destroy(&fallbackAttr);
					}
				}
				if (ret != 0) {
					GAIA_LOG_W("pthread_create failed for worker thread %u. ErrCode = %d", workerIdx, ret);
				} else {
					ctx.threadCreated = true;
				}

				pthread_attr_destroy(&attr);
#endif

				// Stick each thread to a specific CPU core if possible
				set_thread_affinity(workerIdx);
			}

			//! Joins a worker thread with the main thread (graceful thread termination)
			//! \param workerIdx Worker index
			void join_thread(uint32_t workerIdx) {
				if GAIA_UNLIKELY (workerIdx == 0 || workerIdx > m_workersArrCnt)
					return;

#if GAIA_THREAD_PLATFORM == GAIA_THREAD_STD
				auto& t = m_workers[workerIdx - 1];
				if (t.joinable())
					t.join();
#else
				auto& ctx = m_workersCtx[workerIdx];
				if (!ctx.threadCreated)
					return;

				auto& t = m_workers[workerIdx - 1];
				pthread_join(t, nullptr);
				ctx.threadCreated = false;
#endif
			}

			void create_worker_threads(uint32_t& workerIdx, JobPriority prio, uint32_t count) {
				for (uint32_t i = 0; i < count; ++i)
					create_thread(workerIdx++, prio, false);
			}

			void create_background_worker_threads(uint32_t& workerIdx) {
				for (uint32_t i = 0; i < m_backgroundWorkersCnt; ++i)
					create_thread(workerIdx++, JobPriority::Low, true);
			}

			void set_thread_priority([[maybe_unused]] uint32_t workerIdx, [[maybe_unused]] JobPriority priority) {
#if GAIA_PLATFORM_WINDOWS
				void* nativeHandle = ::GetCurrentThread();

				const auto setThreadInfo = win32::kernel32_func<win32::SetThreadInformationFunc>("SetThreadInformation");
				if (setThreadInfo == nullptr)
					return;

				win32::ThreadPowerThrottlingState state{};
				state.Version = win32::ThreadPowerThrottlingCurrentVersion;
				if (priority == JobPriority::High) {
					// HighQoS
					// Turn EXECUTION_SPEED throttling off.
					// ControlMask selects the mechanism and StateMask is set to zero as mechanisms should be turned off.
					state.ControlMask = win32::ThreadPowerThrottlingExecutionSpeed;
					state.StateMask = 0;
				} else {
					// EcoQoS
					// Turn EXECUTION_SPEED throttling on.
					// ControlMask selects the mechanism and StateMask declares which mechanism should be on or off.
					state.ControlMask = win32::ThreadPowerThrottlingExecutionSpeed;
					state.StateMask = win32::ThreadPowerThrottlingExecutionSpeed;
				}

				const int ret = setThreadInfo(nativeHandle, win32::ThreadPowerThrottling, &state, sizeof(state));
				if (ret == 0) {
					GAIA_LOG_W("SetThreadInformation failed for thread %u", workerIdx);
					return;
				}
#else
				// Done when the thread is created
#endif
			}

			void set_thread_affinity([[maybe_unused]] uint32_t workerIdx) {
				// NOTE:
				// Some cores might have multiple logic threads, there might be
				// more sockets and some cores might even be physically different
				// form others (performance vs efficiency cores).
				// Because of that, do not handle affinity and let the OS figure it out.
				// All treads created by the pool are setting thread priorities to make
				// it easier for the OS.

				// #if GAIA_PLATFORM_WINDOWS
				// 				HANDLE nativeHandle = (HANDLE)m_workers[workerIdx-1].native_handle();
				//
				// 				auto mask = SetThreadAffinityMask(nativeHandle, 1ULL << workerIdx);
				// 				if (mask <= 0)
				// 					GAIA_LOG_W("Issue setting thread affinity for worker thread %u!", workerIdx);
				// #elif GAIA_PLATFORM_APPLE
				// 				// Do not do affinity for MacOS. If is not supported for Apple Silicon and
				// 				// Intel MACs are deprecated anyway.
				// 				// TODO: Consider supporting this at least for Intel MAC as there are still
				// 				//       quite of few of them out there.
				// #elif GAIA_PLATFORM_LINUX || GAIA_PLATFORM_FREEBSD
				// 				pthread_t nativeHandle = (pthread_t)m_workers[workerIdx-1].native_handle();
				//
				// 				cpu_set_t cpuSet;
				// 				CPU_ZERO(&cpuSet);
				// 				CPU_SET(workerIdx, &cpuSet);
				//
				// 				auto ret = pthread_setaffinity_np(nativeHandle, sizeof(cpuSet), &cpuSet);
				// 				if (ret != 0)
				// 					GAIA_LOG_W("Issue setting thread affinity for worker thread %u!", workerIdx);
				//
				// 				ret = pthread_getaffinity_np(nativeHandle, sizeof(cpuSet), &cpuSet);
				// 				if (ret != 0)
				// 					GAIA_LOG_W("Thread affinity could not be set for worker thread %u!", workerIdx);
				// #endif
			}

			//! Updates the name of a given thread. It is based on the index and priority of the worker.
			//! \param workerIdx Index of the worker
			//! \param prio Worker priority
			void set_thread_name([[maybe_unused]] uint32_t workerIdx, [[maybe_unused]] JobPriority prio) {
				[[maybe_unused]] const bool background = m_workersCtx[workerIdx].background;
				[[maybe_unused]] const char* workerKind = background ? "BG" : (prio == JobPriority::High ? "HI" : "LO");
#if GAIA_PLATFORM_WINDOWS
				{
					void* nativeHandle = ::GetCurrentThread();
					const wchar_t* workerKindW = background ? L"BG" : prio == JobPriority::High ? L"HI" : L"LO";

					const auto pSetThreadDescFunc = win32::kernel32_func<win32::SetThreadDescriptionFunc>("SetThreadDescription");
					if (pSetThreadDescFunc != nullptr) {
						wchar_t threadName[16]{};
						swprintf_s(threadName, 16, L"worker_%ls_%u", workerKindW, workerIdx);

						const long hr = pSetThreadDescFunc(nativeHandle, threadName);
						if (hr < 0) {
							GAIA_LOG_W("Issue setting name for worker %s thread %u!", workerKind, workerIdx);
						}
					}
				}
#elif GAIA_PLATFORM_APPLE
				{
					char threadName[16]{};
					GAIA_STRFMT(threadName, 16, "worker_%s_%u", workerKind, workerIdx);
					auto ret = pthread_setname_np(threadName);
					if (ret != 0)
						GAIA_LOG_W("Issue setting name for worker %s thread %u!", workerKind, workerIdx);
				}
#elif GAIA_PLATFORM_LINUX || GAIA_PLATFORM_FREEBSD
				{
					auto nativeHandle = pthread_self();

					// Linux limits thread names to 15 characters plus the terminator. Format the full name
					// and cut it explicitly, so the limit is not left to a silently truncating snprintf.
					char threadName[32]{};
					GAIA_STRFMT(threadName, 32, "worker_%s_%u", workerKind, workerIdx);
					threadName[15] = 0;
					auto ret = pthread_setname_np(nativeHandle, threadName);
					if (ret != 0)
						GAIA_LOG_W("Issue setting name for worker %s thread %u!", workerKind, workerIdx);
				}
#endif
#if GAIA_PROF_USE_PROFILER_THREAD_NAME
				{
					char threadName[32]{};
					GAIA_STRFMT(threadName, 32, "worker_%s_%u", workerKind, workerIdx);
					GAIA_PROF_THREAD_NAME(threadName);
				}
#endif
			}

			//! Checks if the calling thread is considered the main thread
			//! \return True if the calling thread is the main thread. False otherwise.
			GAIA_NODISCARD bool main_thread() const {
				return std::this_thread::get_id() == m_mainThreadId.load(std::memory_order_acquire);
			}

			//! Runs one main-thread work-drain pass.
			//! Pops ready jobs from the queues and executes them until no more work is immediately available.
			void main_thread_tick() {
				GAIA_ASSERT(m_workersCtxCnt != 0);
				auto& ctx = m_workersCtx[0];
				detail::tl_workerCtx = {&ctx, m_ctxGen.load(std::memory_order_acquire)};

				// Keep executing while there is work
				while (true) {
					JobHandle jobHandle;
					if (!try_fetch_job(ctx, jobHandle))
						break;

					(void)run(jobHandle, &ctx);
				}
			}

			//! Search only the frame queues in this priority class. The counts and all queues
			//! are initialized before any thread starts. A peer's context flags may still be
			//! under construction when a worker first tries to steal.
			//! \param workerIdx Queue to skip, or BadWorkerIdx for an external waiter.
			//! \param prio Priority class to search.
			//! \param[out] jobHandle Receives the stolen job handle when one is available.
			//! \return True when a valid job was obtained.
			GAIA_NODISCARD bool try_steal_job(uint32_t workerIdx, JobPriority prio, JobHandle& jobHandle) {
				// Index 0 is the main thread, which never pushes into its local deque. Skip it when stealing High work.
				const uint32_t classBegin = prio == JobPriority::High ? 0U : m_workersCnt[0];
				const uint32_t first = prio == JobPriority::High ? 1U : classBegin;
				const uint32_t end = classBegin + m_workersCnt[(uint32_t)prio];
				const uint32_t cnt = end > first ? (end - first) : 0U;
				if (cnt == 0U)
					return false;

				uint32_t startOffset = 0U;
				if (workerIdx >= first && workerIdx < end) {
					if (cnt == 1U)
						return false;
					startOffset = (workerIdx - first + 1U) % cnt;
				}

				while (true) {
					bool sawContention = false;
					GAIA_FOR(cnt) {
						const uint32_t idx = first + ((startOffset + i) % cnt);
						if (idx == workerIdx)
							continue;

						// On a contested steal, yield and probe other victims before retrying so a hot queue
						// does not starve peers, while still guaranteeing every queue is seen empty before returning false.
						if (!m_workersCtx[idx].jobQueue.try_steal(jobHandle)) {
							sawContention = true;
							GAIA_YIELD_CPU;
							continue;
						}
						if (jobHandle != (JobHandle)JobNull_t{})
							return true;
					}
					if (!sawContention)
						return false;
				}
			}

			//! Attempts to fetch work from the global queue or peer workers of one priority class.
			//! \param ctx Worker requesting more work.
			//! \param prio Priority class to search.
			//! \param[out] jobHandle Receives the ready job handle when one is available.
			//! \return True when a valid job was obtained. False otherwise.
			GAIA_NODISCARD bool try_fetch_prio(ThreadCtx& ctx, JobPriority prio, JobHandle& jobHandle) {
				if (m_jobQueue[(uint32_t)prio].try_pop(jobHandle))
					return true;

				return try_steal_job(ctx.workerIdx, prio, jobHandle);
			}

			//! Attempts to fetch background work.
			//! \param[out] jobHandle Receives the next ready background job when one is available.
			//! \return True when a valid background job was obtained. False otherwise.
			GAIA_NODISCARD bool try_fetch_background_job(JobHandle& jobHandle) {
				return m_jobQueueBackground.try_pop(jobHandle);
			}

			//! Attempts to fetch the next runnable job for a worker.
			//! \param ctx Worker requesting more work.
			//! \param[out] jobHandle Receives the next ready job handle when one is available.
			//! \return True when a valid job was obtained. False otherwise.
			GAIA_NODISCARD bool try_fetch_job(ThreadCtx& ctx, JobHandle& jobHandle) {
				if (ctx.background)
					return try_fetch_background_job(jobHandle);

				// The main thread never pushes into its local deque, so help with both global queues and stealing directly.
				if (ctx.workerIdx == 0) {
					if (try_fetch_prio(ctx, JobPriority::High, jobHandle))
						return true;

					return try_fetch_prio(ctx, JobPriority::Low, jobHandle);
				}

				// Try getting a job from the local queue
				if (ctx.jobQueue.try_pop(jobHandle))
					return true;

				return try_fetch_prio(ctx, ctx.prio, jobHandle);
			}

			//! Checks whether \a ctx is allowed to execute \a jobData inline.
			//! \param ctx Calling worker context. Null when the submission comes from outside worker execution.
			//! \param jobData Job being considered.
			//! \return True when inline execution is allowed for forward progress.
			GAIA_NODISCARD bool can_run_inline(const ThreadCtx* ctx, const JobContainer& jobData) const {
				//! During shutdown the destination workers may already have exited.
				if (m_stop.load(std::memory_order_acquire))
					return true;
				const bool background = is_background(jobData);
				if (background)
					return (ctx != nullptr && ctx->background) || m_backgroundWorkersCnt == 0;

				// The main thread is allowed to help with both priority classes.
				if (ctx == nullptr || ctx->workerIdx == 0)
					return true;

				// Matching worker classes may execute their own overflow inline.
				if (!ctx->background && ctx->prio == jobData.prio)
					return true;

				// If there are no spawned workers for the target priority we need to preserve
				// the forward-progress guarantee and allow inline fallback.
				return m_workerThreadsCnt[(uint32_t)jobData.prio] == 0;
			}

			//! Helps the scheduler make progress when a priority queue is temporarily full.
			//! \param ctx Calling worker context. May be null for external threads.
			//! \param jobData Job whose target queue is saturated.
			void wait_for_queue_space(ThreadCtx* ctx, const JobContainer& jobData) {
				const bool background = is_background(jobData);

				// Wake one worker from the target class in case all of them are asleep while
				// the producer is waiting for queue space to become available.
				if (background) {
					if (m_backgroundWorkersCnt != 0)
						m_semBackground.release(1);
				} else {
					const auto prioIdx = (uint32_t)jobData.prio;
					if (m_workerThreadsCnt[prioIdx] != 0)
						m_sem[prioIdx].release(1);
				}

				// Keep the current worker productive without violating the priority boundary.
				if (ctx == nullptr)
					ctx = refresh_main_worker_ctx();
				if (ctx != nullptr) {
					JobHandle otherJobHandle;
					const bool hasWork = ctx->background ? try_fetch_background_job(otherJobHandle)
																							 : try_fetch_prio(*ctx, ctx->prio, otherJobHandle);
					if (hasWork) {
						(void)run(otherJobHandle, ctx);
						return;
					}
				}

				std::this_thread::yield();
			}

			//! Main worker-thread loop.
			//! Pops ready jobs from the queues and executes them until the pool shuts down.
			//! \param ctx Thread-local worker context.
			void worker_loop(ThreadCtx& ctx) {
				while (true) {
					// Wait for work
					if (ctx.background)
						m_semBackground.wait();
					else
						m_sem[(uint32_t)ctx.prio].wait();

					// Keep executing while there is work
					while (true) {
						JobHandle jobHandle;
						if (!try_fetch_job(ctx, jobHandle))
							break;

						(void)run(jobHandle, &ctx);
					}

					// Check if the worker can keep running
					const bool stop = m_stop.load();
					if (stop)
						break;
				}
			}

			//! Finishes all jobs and stops all worker threads
			void reset() {
				if (m_workersCtxCnt == 0)
					return;

				// Request stopping
				m_stop.store(true);
				notify_waiters();

				// Signal all threads
				GAIA_FOR(JobPriorityCnt) {
					if (m_workerThreadsCnt[i] != 0)
						m_sem[i].release((int32_t)m_workerThreadsCnt[i]);
				}
				if (m_backgroundWorkersCnt != 0)
					m_semBackground.release((int32_t)m_backgroundWorkersCnt);

				auto* ctx = current_worker_ctx();
				if (ctx == nullptr) {
					// reset() can be reached during static teardown or reconfiguration from a thread
					// without a bound pool context. Use slot 0 locally for draining without publishing
					// a slot-0 TLS binding for a non-main caller.
					ctx = &m_workersCtx[0];
				}

				//! Frame and background jobs can release one another. Drain both until
				//! neither has work, including when the only context is the main thread.
				auto drain = [&]() {
					JobHandle jobHandle;
					while (try_fetch_job(*ctx, jobHandle) || try_fetch_background_job(jobHandle))
						(void)run(jobHandle, ctx);
				};
				drain();

				GAIA_FOR(m_workersArrCnt) join_thread(i + 1);

				//! A worker may have published a dependent after the destination workers exited.
				if (m_workersArrCnt != 0)
					drain();
				detail::tl_workerCtx = {};

				// All threads have been stopped. Allow new threads to run if necessary.
				m_stop.store(false);
			}

			//! Makes sure the priority is right for the given set of allocated frame workers
			JobPriority final_frame_prio(JobPriority priority) {
				const auto cntWorkers = m_workersCnt[(uint32_t)priority];
				return cntWorkers > 0
									 // If there is enough workers, keep the priority
									 ? priority
									 // Not enough workers, use the other priority that has workers
									 : (JobPriority)(((uint32_t)priority + 1U) % (uint32_t)JobPriorityCnt);
			}

			//! Makes sure the priority is right for the given set of allocated workers
			JobPriority final_prio(const Job& job) {
				if ((job.flags & JobCreationFlags::Background) != 0U)
					return job.priority;

				return final_frame_prio(job.priority);
			}

			//! Makes sure the priority is right for the given set of allocated workers
			template <typename TJob>
			JobPriority final_prio(const TJob& job) {
				return final_frame_prio(job.priority);
			}

			//! Checks whether \a jobData is routed through the background worker queue.
			//! \param jobData Job to inspect.
			//! \return True when the job is a background job.
			GAIA_NODISCARD static bool is_background(const JobContainer& jobData) {
				return (jobData.flags & JobCreationFlags::Background) != 0U;
			}

			//! Copies the outgoing dependency edges of \a jobData into \a pEdges.
			//! \param jobData Job whose edges to copy.
			//! \param pEdges Output array with room for jobData.edges.depCnt handles.
			static void copy_edges(const JobContainer& jobData, JobHandle* pEdges) {
				const auto cnt = jobData.edges.depCnt;
				if (cnt == 1) {
					pEdges[0] = jobData.edges.dep;
					return;
				}
				GAIA_FOR(cnt) pEdges[i] = jobData.edges.pDeps[i];
			}

			//! Signals every job in \a edges that one of its prerequisites completed.
			//! \param edges Dependent jobs to signal.
			//! \param pReadyHandles Output for the jobs that became ready. May alias edges.data().
			//! \return Number of jobs written to \a pReadyHandles.
			uint32_t signal_edges(std::span<const JobHandle> edges, JobHandle* pReadyHandles) {
				uint32_t cnt = 0;
				for (const auto depHandle: edges) {
#if GAIA_LOG_JOB_STATES
					GAIA_LOG_N("SIGNAL -> %u.%u", depHandle.id(), depHandle.gen());
#endif
					auto& depData = m_jobManager.data(depHandle);
					if (!JobManager::signal_edge(depData))
						continue;

					pReadyHandles[cnt++] = depHandle;
				}

				return cnt;
			}

			//! Moves ready jobs into execution queues or runs them inline when queue capacity is exhausted.
			//! \param jobHandles Ready job handles to process.
			//! \param ctx Calling worker context. Null when the submission comes from outside worker execution.
			void process(std::span<JobHandle> jobHandles, ThreadCtx* ctx) {
				if (jobHandles.empty())
					return;

				detail::TempJobHandles<256> tmpHandles((uint32_t)jobHandles.size());
				auto* pHandles = tmpHandles.data();
				uint32_t handlesCnt = 0;

				for (auto handle: jobHandles) {
					auto& jobData = m_jobManager.data(handle);
					m_jobManager.processing(jobData);

					// Jobs that have no functor assigned don't need to be enqueued.
					// We can "run" them right away. The only time where it makes
					// sense to create such a job is to create a sync job. E.g. when you
					// need to wait for N jobs, rather than waiting for each of them
					// separately you make them a dependency of a dummy/sync job and
					// wait just for that one.
					if (!jobData.func.operator bool())
						(void)run(handle, ctx);
					else
						pHandles[handlesCnt++] = handle;
				}

				std::span handles(pHandles, handlesCnt);
				while (!handles.empty()) {
					// Try pushing all jobs while preserving their priority queue ownership.
					uint32_t pushed = 0;
					uint32_t released[JobPriorityCnt]{};
					uint32_t backgroundReleased = 0;
					for (; pushed < handles.size(); ++pushed) {
						const auto handle = handles[pushed];
						const auto& jobData = m_jobManager.data(handle);
						if (is_background(jobData)) {
							if (!m_jobQueueBackground.try_push(handle))
								break;

							++backgroundReleased;
							continue;
						}

						const auto prio = jobData.prio;
						// Worker-local queues are reserved for work that matches the worker's own
						// priority class. Cross-priority releases must go through the matching
						// global queue so the right workers can pick them up.
						const bool useLocalQueue = ctx != nullptr && !ctx->background && ctx->workerIdx != 0 && ctx->prio == prio;
						const bool res =
								useLocalQueue ? ctx->jobQueue.try_push(handle) : m_jobQueue[(uint32_t)prio].try_push(handle);
						if (!res)
							break;

						released[(uint32_t)prio]++;
					}

					GAIA_FOR(JobPriorityCnt) {
						// Only spawned worker threads block on semaphores. The main thread helps by
						// draining queues opportunistically from wait() and update().
						const auto cnt = core::get_min(released[i], m_workerThreadsCnt[i]);
						if (cnt != 0)
							m_sem[i].release((int32_t)cnt);
					}
					const auto backgroundCnt = core::get_min(backgroundReleased, m_backgroundWorkersCnt);
					if (backgroundCnt != 0)
						m_semBackground.release((int32_t)backgroundCnt);

					// Wake any threads sleeping inside wait() so they can help steal newly pushed nested work.
					if (pushed != 0) {
						std::atomic_thread_fence(std::memory_order_seq_cst);
						notify_waiters();
					}

					handles = handles.subspan(pushed);
					if (!handles.empty()) {
						const auto handle = handles[0];
						const auto& jobData = m_jobManager.data(handle);

						if (can_run_inline(ctx, jobData)) {
							// The queue was full. Execute the job right away only when the
							// current execution context is allowed to run this priority class.
							run(handle, ctx);
							handles = handles.subspan(1);
						} else {
							wait_for_queue_space(ctx, jobData);
						}
					}
				}
			}

			bool run(JobHandle jobHandle, ThreadCtx* ctx) {
				if (jobHandle == (JobHandle)JobNull_t{})
					return false;

				auto& jobData = m_jobManager.data(jobHandle);
				const bool manualDelete = (jobData.flags & JobCreationFlags::ManualDelete) != 0U;

				m_jobManager.executing(jobData, ctx != nullptr ? ctx->workerIdx : 0U);

				GAIA_ASSERT(jobData.idx == jobHandle.id() && jobData.generation() == jobHandle.gen());

				// Run the functor associated with the job
				m_jobManager.run(jobData);

				// An automatically deleted job can never run again. End its callable's lifetime, and that of everything it
				// captured, now on this thread, so nobody can see the job done while its captures are still alive. Only a
				// callable with a non-trivial destructor has anything to end. Its storage is released with the job slot,
				// after Done, which keeps the work between the job body and Done to a minimum.
				if (!manualDelete)
					jobData.func.finish();

				if (jobData.edges.depCnt == 0) {
					test_before_finalize(jobHandle);
					JobManager::finalize(jobData);
					notify_waiters();
				} else {
					// Copy the outgoing edges first. Once Done is published, whoever owns this job may delete it,
					// which frees the edge storage and recycles the slot.
					const auto edgeCnt = jobData.edges.depCnt;
					detail::TempJobHandles<64> tmpEdges(edgeCnt);
					auto* pEdges = tmpEdges.data();
					copy_edges(jobData, pEdges);
					if (!manualDelete)
						JobManager::free_edges(jobData);

					// Publish completion before signaling dependents. A dependent made ready here can run and
					// finish, and whoever waits for it may then delete this job (e.g. the children of a parallel
					// job once its sync job is done). This job must already be Done by then.
					test_before_finalize(jobHandle);
					JobManager::finalize(jobData);
					notify_waiters();

					const auto readyCnt = signal_edges(std::span<const JobHandle>(pEdges, edgeCnt), pEdges);
					process(std::span(pEdges, readyCnt), ctx);
				}

				if (!manualDelete)
					release_job(jobHandle);

				return true;
			}
		};

		GAIA_MSVC_WARNING_POP()
	} // namespace mt
} // namespace gaia
