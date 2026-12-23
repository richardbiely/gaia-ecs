#if defined(_MSC_VER) && defined(_DEBUG)
int main() {
	// MSVC debug CRT headers require _DEBUG, which keeps GAIA_DEBUG_BUILD enabled.
	return 77;
}
#else
	#undef GAIA_FORCE_DEBUG
	#define GAIA_FORCE_DEBUG 1
	#undef GAIA_DISABLE_ASSERTS
	#define GAIA_DISABLE_ASSERTS 0
	#ifndef NDEBUG
		#define NDEBUG
	#endif
	#undef GAIA_LOG_JOB_STATES
	#define GAIA_LOG_JOB_STATES 1

	#include <atomic>
	#include <cstdint>
	#include <cstring>

	#include <gaia.h>

	#if GAIA_DEBUG_BUILD || !GAIA_ASSERT_ENABLED
		#error "Expected non-debug build with GAIA_FORCE_DEBUG simulated asserts enabled"
	#endif

namespace {
	struct Position {
		float x;
	};

	struct LogCapture {
		gaia::mt::SpinLock lock;
		uint32_t errorCount = 0;
		uint32_t infoCount = 0;
		char lastError[512]{};
	};

	LogCapture g_capture;

	void capture_log_line(gaia::util::LogLevel level, const char* msg) {
		gaia::core::lock_scope guard(g_capture.lock);
		if (level == gaia::util::LogLevel::Error) {
			++g_capture.errorCount;
			if (msg != nullptr) {
				const size_t len = gaia::core::get_min(std::strlen(msg), sizeof(g_capture.lastError) - 1);
				std::memcpy(g_capture.lastError, msg, len);
				g_capture.lastError[len] = '\0';
			} else {
				g_capture.lastError[0] = '\0';
			}
		} else if (level == gaia::util::LogLevel::Info) {
			++g_capture.infoCount;
		}
	}

	void reset_capture() {
		gaia::core::lock_scope guard(g_capture.lock);
		g_capture.errorCount = 0;
		g_capture.infoCount = 0;
		g_capture.lastError[0] = '\0';
	}
} // namespace

int main() {
	gaia::util::set_log_line_func(capture_log_line);

	// 1. Simulated GAIA_ASSERT logs on failure without aborting and stays silent on pass.
	GAIA_ASSERT(true);
	if (g_capture.errorCount != 0)
		return 1;

	GAIA_ASSERT(false);
	if (g_capture.errorCount != 1 || std::strstr(g_capture.lastError, "Assertion failed: 'false'.") == nullptr)
		return 2;

	// 2. Simulated GAIA_ASSERT2 evaluates its message only when the condition fails.
	uint32_t msgEvalCount = 0;
	auto makeMsg = [&]() -> const char* {
		++msgEvalCount;
		return "custom assert2 msg";
	};

	GAIA_ASSERT2(true, makeMsg());
	if (g_capture.errorCount != 1 || msgEvalCount != 0)
		return 3;

	GAIA_ASSERT2(false, makeMsg());
	if (g_capture.errorCount != 2 || msgEvalCount != 1 ||
			std::strstr(g_capture.lastError, "custom assert2 msg") == nullptr)
		return 4;

	const char* runtimeMsg = "runtime local msg";
	GAIA_ASSERT2(false, runtimeMsg);
	if (g_capture.errorCount != 3 || std::strstr(g_capture.lastError, "runtime local msg") == nullptr)
		return 5;

	// 3. Smoke-test World/Query/Observer and ThreadPool with GAIA_LOG_JOB_STATES=1.
	reset_capture();

	{
		gaia::ecs::World world;
		uint32_t onSetCount = 0;
		(void)world.observer()
				.event(gaia::ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position&) {
					++onSetCount;
				})
				.entity();

		const auto e = world.add();
		world.add<Position>(e, {1.0f});
		world.query().all<Position&>().each([](Position& p) {
			p.x += 2.0f;
		});
		if (world.get<Position>(e).x != 3.0f || onSetCount == 0)
			return 6;

		auto& tp = gaia::mt::ThreadPool::get();
		std::atomic_uint32_t jobsRun{0};
		gaia::mt::Job child{};
		child.flags = gaia::mt::JobCreationFlags::ManualDelete;
		child.func = [&]() {
			jobsRun.fetch_add(1U, std::memory_order_relaxed);
		};
		gaia::mt::Job parent{};
		parent.flags = gaia::mt::JobCreationFlags::ManualDelete;
		parent.func = [&]() {
			jobsRun.fetch_add(1U, std::memory_order_relaxed);
		};
		const auto childHandle = tp.add(GAIA_MOV(child));
		const auto parentHandle = tp.add(GAIA_MOV(parent));
		tp.dep(childHandle, parentHandle);
		tp.submit(parentHandle);
		tp.submit(childHandle);
		tp.wait(parentHandle);
		tp.wait(childHandle);
		tp.reset(parentHandle);
		tp.del(parentHandle);
		tp.del(childHandle);
		tp.set_max_workers(0, 0);

		if (jobsRun.load(std::memory_order_acquire) != 2U)
			return 7;

		world.del(e);
		world.update();
		if (world.has(e))
			return 8;
	}

	uint32_t finalErrors = 0;
	uint32_t finalInfos = 0;
	{
		gaia::core::lock_scope guard(g_capture.lock);
		finalErrors = g_capture.errorCount;
		finalInfos = g_capture.infoCount;
	}

	gaia::util::set_log_line_func(nullptr);

	if (finalErrors != 0)
		return 9;
	if (finalInfos == 0)
		return 10;
	return 0;
}
#endif
