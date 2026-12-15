#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#define GAIA_ASSERT_ENABLED 1
#if GAIA_ASSERT_ENABLED
static std::atomic<bool> assertionExpected{false};

//! Distinguishes the intended concurrent-use assertion from setup failures and unrelated crashes.
//! Uses _Exit because a sibling thread may still be parked inside the guarded callback.
[[noreturn]] static void query_concurrent_assert(const char* expression) {
	std::fprintf(stderr, "Query concurrent execution assertion: %s\n", expression);
	std::fflush(stderr);
	std::_Exit(assertionExpected.load(std::memory_order_acquire) ? 86 : 87);
}
	#define GAIA_ASSERT(condition)                                                                                       \
		{                                                                                                                  \
			GAIA_MSVC_WARNING_PUSH()                                                                                         \
			GAIA_MSVC_WARNING_DISABLE(4127)                                                                                  \
			if (!(condition))                                                                                                \
				query_concurrent_assert(#condition);                                                                           \
			GAIA_MSVC_WARNING_POP()                                                                                          \
		}
	#define GAIA_ASSERT2(condition, message) GAIA_ASSERT(condition)
#endif
#define GAIA_SYSTEMS_ENABLED 1
#include <gaia.h>

using namespace gaia;

namespace {

struct Payload {
	int value;
};

struct Tick {};

void wait_until(const std::atomic<bool>& flag, std::chrono::milliseconds timeout) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while (!flag.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();
}

} // namespace

int main(int argc, char** argv) {
	if (argc != 2)
		return 2;
	const auto is = [&](const char* mode) {
		return std::strcmp(argv[1], mode) == 0;
	};

	mt::ThreadPool::get().set_max_workers(4, 4);

	ecs::World world;
	constexpr uint32_t EntityCount = 64;
	for (uint32_t i = 0; i < EntityCount; ++i) {
		const auto e = world.add();
		world.add<Payload>(e, {(int)i});
	}
	const auto tick = world.add();
	world.add<Tick>(tick);

	if (is("valid")) {
		auto query = world.query().all<Payload>().compile();

		// 1. Same-thread re-entrant iteration, probes, and copy are permitted.
		uint32_t innerVisits = 0;
		bool copyOk = true;
		query.each([&](ecs::Entity) {
			query.each([&](const Payload&) {
				++innerVisits;
			});
			if (query.count() != EntityCount || query.empty())
				copyOk = false;
			auto sameThreadCopy = query;
			if (sameThreadCopy.count() != EntityCount)
				copyOk = false;
		});
		if (!copyOk || innerVisits != EntityCount * EntityCount)
			return 3;

		// 2. Internal parallel execution (typed and Iter + each_iter) is permitted.
		std::atomic<uint32_t> parCount{0};
		query.each(
				[&](const Payload&) {
					parCount.fetch_add(1, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		if (parCount.load(std::memory_order_relaxed) != EntityCount)
			return 4;

		parCount.store(0, std::memory_order_relaxed);
		query.each(
				[&](ecs::Iter& it) {
					query.each_iter(it, [&](const Payload&) {
						parCount.fetch_add(1, std::memory_order_relaxed);
					});
				},
				ecs::QueryExecType::Parallel);
		if (parCount.load(std::memory_order_relaxed) != EntityCount)
			return 5;

		// 3. Sequential cross-thread handoff is permitted once the earlier thread completes.
		std::atomic<uint32_t> handoffCount{0};
		{
			std::thread t1([&] {
				query.each([&](const Payload&) {
					handoffCount.fetch_add(1, std::memory_order_relaxed);
				});
			});
			t1.join();
			std::thread t2([&] {
				query.each([&](const Payload&) {
					handoffCount.fetch_add(1, std::memory_order_relaxed);
				});
			});
			t2.join();
		}
		if (handoffCount.load(std::memory_order_relaxed) != EntityCount * 2)
			return 6;

		// 4. Copy and move of an idle Query are permitted.
		auto movedFrom = world.query().all<Payload>().compile();
		auto movedTo = GAIA_MOV(movedFrom);
		if (movedTo.count() != EntityCount)
			return 7;

		// 5. Two parallel systems each iterating their own compiled Query run concurrently safely.
		auto queryA = world.query().all<Payload>().compile();
		auto queryB = world.query().all<Payload>().compile();
		std::atomic<uint32_t> arrived{0};
		std::atomic<uint32_t> sumA{0};
		std::atomic<uint32_t> sumB{0};
		const auto phase = world.add();
		world.system()
				.phase(phase)
				.mode(ecs::QueryExecType::Parallel)
				.all<Tick>()
				.on_each([&](ecs::Iter&) {
					bool barrierDone = false;
					queryA.each([&](const Payload& p) {
						if (!barrierDone) {
							barrierDone = true;
							arrived.fetch_add(1, std::memory_order_acq_rel);
							const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
							while (arrived.load(std::memory_order_acquire) < 2 && std::chrono::steady_clock::now() < deadline)
								std::this_thread::yield();
						}
						sumA.fetch_add((uint32_t)p.value, std::memory_order_relaxed);
					});
				});
		world.system()
				.phase(phase)
				.mode(ecs::QueryExecType::Parallel)
				.all<Tick>()
				.on_each([&](ecs::Iter&) {
					bool barrierDone = false;
					queryB.each([&](const Payload& p) {
						if (!barrierDone) {
							barrierDone = true;
							arrived.fetch_add(1, std::memory_order_acq_rel);
							const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
							while (arrived.load(std::memory_order_acquire) < 2 && std::chrono::steady_clock::now() < deadline)
								std::this_thread::yield();
						}
						sumB.fetch_add((uint32_t)p.value, std::memory_order_relaxed);
					});
				});
		world.systems_run(phase);
		const uint32_t expectedSum = (EntityCount * (EntityCount - 1)) / 2;
		if (sumA.load(std::memory_order_relaxed) != expectedSum ||
				sumB.load(std::memory_order_relaxed) != expectedSum)
			return 8;

		return 0;
	}

	// All misuse scenarios run inside a frozen World::systems_run(phase) where World::lock() is a
	// no-op, ensuring every assertion comes specifically from QueryImpl's per-instance concurrency guard.
	auto sharedQuery = world.query().all<Payload>().compile();
	std::atomic<bool> inCallback{false};
	std::atomic<bool> release{false};
	const auto phase = world.add();
	const bool holdWithIter = is("concurrent-each-iter");

	world.system()
			.phase(phase)
			.mode(ecs::QueryExecType::Parallel)
			.all<Tick>()
			.on_each([&](ecs::Iter&) {
				bool waited = false;
				if (holdWithIter) {
					sharedQuery.each([&](ecs::Iter&) {
						if (!waited) {
							waited = true;
							inCallback.store(true, std::memory_order_release);
							wait_until(release, std::chrono::seconds(3));
						}
					});
				} else {
					sharedQuery.each([&](const Payload&) {
						if (!waited) {
							waited = true;
							inCallback.store(true, std::memory_order_release);
							wait_until(release, std::chrono::seconds(3));
						}
					});
				}
			});
	world.system()
			.phase(phase)
			.mode(ecs::QueryExecType::Parallel)
			.all<Tick>()
			.on_each([&](ecs::Iter&) {
				wait_until(inCallback, std::chrono::seconds(3));
				if (is("concurrent-each-iter")) {
					sharedQuery.each([](ecs::Iter&) {});
				} else if (is("concurrent-each-typed") || is("concurrent-systems-shared-query")) {
					sharedQuery.each([](const Payload&) {});
				} else if (is("concurrent-each-count")) {
					(void)sharedQuery.count();
				} else if (is("concurrent-each-arr")) {
					cnt::darr<Payload> out;
					sharedQuery.arr(out);
				}
				release.store(true, std::memory_order_release);
			});

	if (!is("concurrent-each-iter") && !is("concurrent-each-typed") && !is("concurrent-each-count") &&
			!is("concurrent-each-arr") && !is("concurrent-systems-shared-query")) {
		return 2;
	}

	assertionExpected.store(true, std::memory_order_release);
	world.systems_run(phase);
	assertionExpected.store(false, std::memory_order_release);
	return 0;
}
