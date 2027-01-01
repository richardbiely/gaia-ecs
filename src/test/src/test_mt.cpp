#include "test_common.h"

#include <chrono>
#include <limits>
#include <thread>

//------------------------------------------------------------------------------
// Multithreading
//------------------------------------------------------------------------------

struct JobParallelRefProbe {
	std::atomic_uint32_t items = 0;
	std::atomic_uint32_t batches = 0;

	static void invoke(void* pCtx, const mt::JobArgs& args) {
		auto& ctx = *(JobParallelRefProbe*)pCtx;
		ctx.items.fetch_add(args.idxEnd - args.idxStart, std::memory_order_relaxed);
		ctx.batches.fetch_add(1, std::memory_order_relaxed);
	}
};

struct ExternalExecProbeComp {
	uint32_t value = 0;
};

struct ExternalSchedProbe {
	ecs::SchedParDesc addedParallel[8]{};
	uint32_t waitsBeforeParallelAdd[8]{};
	ecs::SchedTaskDesc addedTasks[8]{};
	uint32_t runParallelCalls = 0;
	uint32_t addTaskCalls = 0;
	uint32_t addParallelCalls = 0;
	uint32_t submitCalls = 0;
	uint32_t depCalls = 0;
	uint32_t waitCalls = 0;
	uint32_t delCalls = 0;
	uint32_t invokeCalls = 0;
	uint32_t itemsProcessed = 0;
	ecs::QueryExecType lastExecType = ecs::QueryExecType::Default;
	uint32_t lastItemCount = 0;
	uint32_t lastGroupSize = 0;
	ecs::SchedToken depFirst[8]{};
	ecs::SchedToken depSecond[8]{};

	static ecs::SchedToken run_parallel(void* pCtx, const ecs::SchedParDesc* pDesc) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		++probe.runParallelCalls;
		probe.lastExecType = pDesc->execType;
		probe.lastItemCount = pDesc->itemCount;
		probe.lastGroupSize = pDesc->groupSize;

		const auto mid = pDesc->itemCount > 1 ? pDesc->itemCount / 2 : pDesc->itemCount;
		if (mid != 0) {
			pDesc->invoke(pDesc->pCtx, 0, mid);
			++probe.invokeCalls;
			probe.itemsProcessed += mid;
		}
		if (mid < pDesc->itemCount) {
			pDesc->invoke(pDesc->pCtx, mid, pDesc->itemCount);
			++probe.invokeCalls;
			probe.itemsProcessed += pDesc->itemCount - mid;
		}

		ecs::SchedToken token{};
		token.value[0] = probe.runParallelCalls;
		token.value[1] = pDesc->itemCount;
		return token;
	}

	static ecs::SchedToken add_task(void* pCtx, const ecs::SchedTaskDesc* pDesc) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		++probe.addTaskCalls;
		probe.addedTasks[probe.addTaskCalls - 1] = *pDesc;

		ecs::SchedToken token{};
		token.value[0] = probe.addTaskCalls;
		token.value[1] = 0;
		return token;
	}

	static ecs::SchedToken add_parallel(void* pCtx, const ecs::SchedParDesc* pDesc) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		++probe.addParallelCalls;
		probe.lastExecType = pDesc->execType;
		probe.lastItemCount = pDesc->itemCount;
		probe.lastGroupSize = pDesc->groupSize;
		probe.addedParallel[probe.addParallelCalls - 1] = *pDesc;
		probe.waitsBeforeParallelAdd[probe.addParallelCalls - 1] = probe.waitCalls;

		ecs::SchedToken token{};
		token.value[0] = probe.addParallelCalls;
		token.value[1] = pDesc->itemCount;
		return token;
	}

	static void submit(void* pCtx, ecs::SchedToken token) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		++probe.submitCalls;
		if (token.value[1] == 0) {
			auto& desc = probe.addedTasks[(uint32_t)token.value[0] - 1];
			desc.invoke(desc.pCtx);
			++probe.invokeCalls;
			return;
		}

		auto& desc = probe.addedParallel[(uint32_t)token.value[0] - 1];
		const auto mid = desc.itemCount > 1 ? desc.itemCount / 2 : desc.itemCount;
		if (mid != 0) {
			desc.invoke(desc.pCtx, 0, mid);
			++probe.invokeCalls;
			probe.itemsProcessed += mid;
		}
		if (mid < desc.itemCount) {
			desc.invoke(desc.pCtx, mid, desc.itemCount);
			++probe.invokeCalls;
			probe.itemsProcessed += desc.itemCount - mid;
		}
	}

	static void dep(void* pCtx, ecs::SchedToken tokenFirst, ecs::SchedToken tokenSecond) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		probe.depFirst[probe.depCalls] = tokenFirst;
		probe.depSecond[probe.depCalls] = tokenSecond;
		++probe.depCalls;
	}

	static void wait(void* pCtx, ecs::SchedToken) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		++probe.waitCalls;
	}

	static void del(void* pCtx, ecs::SchedToken) {
		auto& probe = *(ExternalSchedProbe*)pCtx;
		++probe.delCalls;
	}

	GAIA_NODISCARD ecs::Sched sched() {
		ecs::Sched sched{};
		sched.pCtx = this;
		sched.sched_par = &ExternalSchedProbe::run_parallel;
		sched.add = &ExternalSchedProbe::add_task;
		sched.add_par = &ExternalSchedProbe::add_parallel;
		sched.submit = &ExternalSchedProbe::submit;
		sched.dep = &ExternalSchedProbe::dep;
		sched.wait = &ExternalSchedProbe::wait;
		sched.del = &ExternalSchedProbe::del;
		return sched;
	}
};

TEST_CASE("ECS - Query job batches retain effects until unrelated jobs release protection") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());
	auto entity = wld.add();
	wld.add<ExternalExecProbeComp>(entity, {1});
	auto query = wld.query().all<ExternalExecProbeComp&>();
	uint32_t notifications = 0;
	wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<ExternalExecProbeComp>()
			.on_each([&](const ExternalExecProbeComp&) {
				++notifications;
			});
	auto unrelatedQuery = wld.query().all<const ExternalExecProbeComp>();
	auto unrelated = unrelatedQuery.job([](const ExternalExecProbeComp&) {}, ecs::QueryExecType::Parallel);
	{
		ecs::QueryJobScope batch(wld);
		auto job = query.job(
				[](ExternalExecProbeComp& value) {
					++value.value;
				},
				ecs::QueryExecType::Parallel);
		CHECK_FALSE(batch.finish());
		job.submit();
		job.wait();
		CHECK(notifications == 0);
		CHECK(batch.finish());
		// A finished batch cannot deliver callbacks while an unrelated job still protects the world.
		CHECK(notifications == 0);
	}
	unrelated.del();
	CHECK(notifications == 1);
}

TEST_CASE("ECS - Query jobs use external scheduler wrappers") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 29;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
	}

	uint32_t hitsA = 0;
	uint32_t hitsB = 0;
	auto queryA = wld.query().all<ExternalExecProbeComp>();
	auto queryB = wld.query().all<ExternalExecProbeComp>();

	auto jobA = queryA.job(
			[&](ecs::Iter& it) {
				hitsA += (uint32_t)it.entity_rows().size();
			},
			ecs::QueryExecType::Default);
	auto jobB = queryB.job(
			[&](ecs::Iter& it) {
				hitsB += (uint32_t)it.entity_rows().size();
			},
			ecs::QueryExecType::Default);

	CHECK(probe.addTaskCalls == 2);
	CHECK(probe.addParallelCalls == 0);
	CHECK(probe.submitCalls == 0);
	CHECK(probe.waitCalls == 0);
	CHECK(probe.delCalls == 0);
	CHECK(hitsA == 0);
	CHECK(hitsB == 0);

	jobA.submit();
	jobB.submit();
	CHECK(probe.submitCalls == 2);
	CHECK(hitsA == EntityCount);
	CHECK(hitsB == EntityCount);

	jobA.wait();
	jobB.wait();
	jobA.del();
	jobB.del();

	CHECK(probe.waitCalls == 2);
	CHECK(probe.delCalls == 2);
}

//! Default jobs snapshot changed-filter membership during coordinator preparation.
TEST_CASE("ECS - Default query jobs snapshot changed filters before execution") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	const auto entity = wld.add();
	wld.add<ExternalExecProbeComp>(entity, {1});
	auto query = wld.query().all<ExternalExecProbeComp>().changed<ExternalExecProbeComp>();
	query.each([](const ExternalExecProbeComp&) {});
	uint32_t hits = 0;
	query.each([&](const ExternalExecProbeComp&) {
		++hits;
	});
	CHECK(hits == 0);

	auto job = query.job(
			[&](const ExternalExecProbeComp& value) {
				CHECK(value.value == 2);
				++hits;
			},
			ecs::QueryExecType::Default);
	CHECK_FALSE(job.valid());
	CHECK(hits == 0);
	// Payload changes after preparation cannot add rows to the prepared set.
	wld.set<ExternalExecProbeComp>(entity) = {2};
	job.submit();
	job.wait();
	CHECK(hits == 0);
	query.each([&](const ExternalExecProbeComp& value) {
		CHECK(value.value == 2);
		++hits;
	});
	CHECK(hits == 1);
}

TEST_CASE("ECS - Prepared jobs reject eager schedulers without consuming changes") {
	TestWorld twld;
	ExternalSchedProbe probe;
	auto entity = wld.add();
	wld.add<ExternalExecProbeComp>(entity, {1});

	auto query = wld.query().all<ExternalExecProbeComp>().changed<ExternalExecProbeComp>();
	query.each([](const ExternalExecProbeComp&) {});
	wld.set<ExternalExecProbeComp>(entity) = {2};

	auto eager = probe.sched();
	eager.sched = eager.add;
	eager.add = nullptr;
	eager.sched_par = eager.add_par;
	eager.add_par = nullptr;
	wld.set_sched(eager);

	ecs::SchedJob job;
	job = query.job([](const ExternalExecProbeComp&) {});
	CHECK_FALSE(job.valid());
	CHECK(probe.addTaskCalls == 0);
	job.del();
	job = query.job([](const ExternalExecProbeComp&) {}, ecs::QueryExecType::Parallel);
	CHECK_FALSE(job.valid());
	CHECK(probe.addParallelCalls == 0);
	job.del();
	for (uint32_t missing = 0; missing < 3; ++missing) {
		auto incomplete = probe.sched();
		if (missing == 0)
			incomplete.submit = nullptr;
		if (missing == 1)
			incomplete.wait = nullptr;
		if (missing == 2)
			incomplete.del = nullptr;
		wld.set_sched(incomplete);
		job = query.job([](const ExternalExecProbeComp&) {});
		CHECK_FALSE(job.valid());
		job = query.job([](const ExternalExecProbeComp&) {}, ecs::QueryExecType::Parallel);
		CHECK_FALSE(job.valid());
	}

	wld.set_sched(probe.sched());
	uint32_t hits = 0;
	job = query.job([&](const ExternalExecProbeComp&) {
		++hits;
	});

	CHECK(job.valid());
	if (!job.valid())
		return;

	job.submit();
	job.wait();
	CHECK(hits == 1);
}

TEST_CASE("ECS - Query jobs snapshot filters and support grouped sparse and seeded plans") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());
	const auto entity = wld.add();
	wld.add<ExternalExecProbeComp>(entity, {1});

	auto query = wld.query().all<ExternalExecProbeComp>();
	uint32_t hits = 0;
	ecs::SchedJob job;
	job = query.job([&](const ExternalExecProbeComp& value) {
		CHECK(value.value == 1);
		++hits;
	});

	CHECK(job.valid());
	CHECK(hits == 0);
	job.submit();
	job.wait();
	CHECK(hits == 1);
	job.del();
	auto filtered = wld.query().all<ExternalExecProbeComp>().changed<ExternalExecProbeComp>();
	filtered.each([](const ExternalExecProbeComp&) {});
	job = filtered.job([&](ecs::Iter&) {
		++hits;
	});

	CHECK_FALSE(job.valid());
	wld.set<ExternalExecProbeComp>(entity) = {2};
	CHECK(hits == 1);
	auto grouped = wld.query().all<ExternalExecProbeComp>().group_by(ecs::ChildOf);
	job = grouped.job([&](ecs::Iter& it) {
		hits += it.size();
	});

	CHECK(job.valid());
	job.submit();
	job.wait();
	CHECK(hits == 2);
	job.del();
	grouped.group_id(entity);
	job = grouped.job([](ecs::Iter&) {});
	CHECK_FALSE(job.valid());
	auto sparseEntity = wld.add();
	wld.add<PositionSparse>(sparseEntity, {1, 2, 3});
	auto seeded = wld.query().is(sparseEntity);
	uint32_t seededHits = 0;
	job = seeded.job([&](ecs::Iter& it) {
		seededHits += it.size();
	});

	CHECK(job.valid());
	job.submit();
	job.wait();
	CHECK(seededHits == 1);
	job.del();
	auto sparse = wld.query().all<PositionSparse>();
	uint32_t sparseHits = 0;

	job = sparse.job([&](const PositionSparse& value) {
		CHECK(value.x == 1);
		CHECK(value.y == 2);
		CHECK(value.z == 3);
		++sparseHits;
	});

	CHECK(job.valid());
	job.submit();
	job.wait();
	CHECK(sparseHits == 1);
}

TEST_CASE("ECS - Prepared query jobs preserve sorted ranges and execution modes") {
	TestWorld twld;
	GAIA_FOR(12) {
		auto entity = wld.add();
		wld.add<Position>(entity, {float(12 - i), 0, 0});
		if (i == 0)
			wld.enable(entity, false);
	}

	const auto sortPos = [](const ecs::World&, const void* a, const void* b) {
		return (((const Position*)a)->x > ((const Position*)b)->x) ? 1 : -1;
	};

	auto query = wld.query().all<Position>().sort_by<Position>(sortPos);
	const ecs::QueryExecType modes[] = {
			ecs::QueryExecType::Default, ecs::QueryExecType::Parallel, ecs::QueryExecType::ParallelPerf,
			ecs::QueryExecType::ParallelEff};

	for (auto mode: modes) {
		ExternalSchedProbe probe;
		wld.set_sched(probe.sched());
		uint32_t hits = 0;
		float last = 0;
		ecs::SchedJob job;
		job = query.job(
				[&](const Position& value) {
					CHECK(value.x > last);
					last = value.x;
					++hits;
				},
				mode);
		CHECK(job.valid());
		if (!job.valid())
			return;
		job.submit();
		job.wait();
		CHECK(hits == 11);
	}
}

TEST_CASE("ECS - Parallel query jobs add scheduler work without running it") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 31;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
	}

	uint32_t hitsA = 0;
	uint32_t hitsB = 0;
	auto queryA = wld.query().all<ExternalExecProbeComp>();
	auto queryB = wld.query().all<ExternalExecProbeComp>();

	auto jobA = queryA.job(
			[&](ecs::Iter& it) {
				hitsA += (uint32_t)it.entity_rows().size();
			},
			ecs::QueryExecType::Parallel);
	auto jobB = queryB.job(
			[&](ecs::Iter& it) {
				hitsB += (uint32_t)it.entity_rows().size();
			},
			ecs::QueryExecType::Parallel);

	CHECK(probe.addTaskCalls == 0);
	CHECK(probe.addParallelCalls == 2);
	CHECK(probe.submitCalls == 0);
	CHECK(probe.waitCalls == 0);
	CHECK(probe.delCalls == 0);
	CHECK(hitsA == 0);
	CHECK(hitsB == 0);

	jobB.dep(jobA);
	CHECK(probe.depCalls == 1);

	jobA.submit();
	jobB.submit();
	CHECK(probe.submitCalls == 2);
	CHECK(hitsA == EntityCount);
	CHECK(hitsB == EntityCount);

	jobA.wait();
	jobB.wait();
	jobA.del();
	jobB.del();

	CHECK(probe.waitCalls == 2);
	CHECK(probe.delCalls == 2);
}

TEST_CASE("ECS - Grouped parallel query jobs expose prepared scheduler ranges") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	const auto groupRel = wld.add();
	const auto selectedGroup = wld.add();
	const auto otherGroup = wld.add();

	constexpr uint32_t SelectedCount = 7;
	constexpr uint32_t OtherCount = 5;
	GAIA_FOR(SelectedCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
		wld.add(e, ecs::Pair(groupRel, selectedGroup));
	}
	GAIA_FOR(OtherCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
		wld.add(e, ecs::Pair(groupRel, otherGroup));
	}

	uint32_t hits = 0;
	auto query = wld.query().all<ExternalExecProbeComp>().group_by(groupRel);
	query.group_id(selectedGroup);
	auto job = query.job(
			[&](ecs::Iter& it) {
				hits += (uint32_t)it.entity_rows().size();
			},
			ecs::QueryExecType::Parallel);

	CHECK(probe.addTaskCalls == 0);
	CHECK(probe.addParallelCalls == 1);
	CHECK(probe.submitCalls == 0);
	CHECK(hits == 0);

	job.submit();
	CHECK(probe.submitCalls == 1);
	CHECK(probe.invokeCalls >= 1);
	CHECK(hits == SelectedCount);

	job.wait();
	job.del();
	CHECK(probe.waitCalls >= 1);
	CHECK(probe.delCalls >= 1);
}

TEST_CASE("ECS - Typed query jobs add scheduler parallel work without blocking internally") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 27;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
	}

	uint32_t hits = 0;
	auto query = wld.query().all<ExternalExecProbeComp&>();
	auto job = query.job(
			[&](ExternalExecProbeComp& comp) {
				++hits;
				++comp.value;
			},
			ecs::QueryExecType::Parallel);

	CHECK(probe.addTaskCalls == 0);
	CHECK(probe.addParallelCalls == 1);
	CHECK(probe.runParallelCalls == 0);
	CHECK(probe.submitCalls == 0);
	CHECK(hits == 0);

	job.submit();
	CHECK(probe.submitCalls == 1);
	CHECK(probe.invokeCalls >= 1);
	CHECK(hits == EntityCount);

	job.wait();
	uint32_t mutated = 0;
	wld.query().all<const ExternalExecProbeComp>().each([&](const ExternalExecProbeComp& comp) {
		CHECK(comp.value == 2);
		++mutated;
	});
	CHECK(mutated == EntityCount);

	job.del();
	CHECK(probe.waitCalls == 1);
	CHECK(probe.delCalls == 1);
}

TEST_CASE("ECS - System jobs use external scheduler wrappers") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 23;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
	}

	uint32_t hits = 0;
	auto sys = wld.system().all<ExternalExecProbeComp>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		hits += (uint32_t)it.entity_rows().size();
	});

	auto job = sys.job();
	CHECK(probe.addTaskCalls == 0);
	CHECK(probe.addParallelCalls == 1);
	CHECK(probe.submitCalls == 0);
	CHECK(hits == 0);

	job.submit();
	CHECK(probe.submitCalls == 1);
	CHECK(hits == EntityCount);

	job.wait();
	job.del();
	CHECK(probe.waitCalls == 1);
	CHECK(probe.delCalls == 1);
}

TEST_CASE("ECS - Scheduler descriptors preserve background flags for external schedulers") {
	ExternalSchedProbe probe;
	const auto sched = probe.sched();

	std::atomic_bool taskRan = false;
	ecs::SchedTaskDesc taskDesc{};
	taskDesc.pCtx = &taskRan;
	taskDesc.invoke = [](void* pCtx) {
		((std::atomic_bool*)pCtx)->store(true, std::memory_order_release);
	};
	taskDesc.execType = ecs::QueryExecType::Default;
	taskDesc.flags = ecs::SchedFlags::Background;

	auto taskJob = ecs::sched_add(sched, taskDesc, nullptr, nullptr);
	CHECK(taskJob.valid());
	CHECK(probe.addTaskCalls == 1);
	CHECK(probe.addedTasks[0].flags == ecs::SchedFlags::Background);
	CHECK(ecs::sched_flags_has(probe.addedTasks[0].flags, ecs::SchedFlags::Background));
	CHECK_FALSE(taskRan.load(std::memory_order_acquire));

	taskJob.submit();
	CHECK(taskRan.load(std::memory_order_acquire));
	taskJob.wait();
	taskJob.del();

	std::atomic_uint32_t items = 0;
	ecs::SchedParDesc parDesc{};
	parDesc.pCtx = &items;
	parDesc.invoke = [](void* pCtx, uint32_t idxStart, uint32_t idxEnd) {
		((std::atomic_uint32_t*)pCtx)->fetch_add(idxEnd - idxStart, std::memory_order_release);
	};
	parDesc.itemCount = 4;
	parDesc.groupSize = 2;
	parDesc.execType = ecs::QueryExecType::Parallel;
	parDesc.flags = ecs::SchedFlags::Background;

	auto parJob = ecs::sched_add_par(sched, parDesc, nullptr, nullptr);
	CHECK(parJob.valid());
	CHECK(probe.addParallelCalls == 1);
	CHECK(probe.addedParallel[0].flags == ecs::SchedFlags::Background);
	CHECK(ecs::sched_flags_has(probe.addedParallel[0].flags, ecs::SchedFlags::Background));
	CHECK(items.load(std::memory_order_acquire) == 0);

	parJob.submit();
	CHECK(items.load(std::memory_order_acquire) == parDesc.itemCount);
	parJob.wait();
	parJob.del();

	CHECK(probe.submitCalls == 2);
	CHECK(probe.waitCalls == 2);
	CHECK(probe.delCalls == 2);
}

TEST_CASE("ECS - Default scheduler routes background flags outside frame update") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);
	tp.set_background_workers(1);

	struct BackgroundSchedCtx {
		std::atomic_bool release = false;
		std::atomic_bool blockingStarted = false;
		std::atomic_bool blockingDone = false;
		std::atomic_bool blockingCtxOk = false;
		std::atomic_bool queuedRan = false;
		std::atomic_bool queuedCtxOk = false;
	};

	BackgroundSchedCtx ctx;
	ecs::SchedTaskDesc blockingDesc{};
	blockingDesc.pCtx = &ctx;
	blockingDesc.invoke = [](void* pCtx) {
		auto& ctx = *(BackgroundSchedCtx*)pCtx;
		auto* workerCtx = mt::detail::tl_workerCtx.pCtx;
		ctx.blockingCtxOk.store(workerCtx != nullptr && workerCtx->background, std::memory_order_release);
		ctx.blockingStarted.store(true, std::memory_order_release);
		while (!ctx.release.load(std::memory_order_acquire))
			std::this_thread::yield();
		ctx.blockingDone.store(true, std::memory_order_release);
	};
	blockingDesc.flags = ecs::SchedFlags::Background;

	auto blockingJob = ecs::sched_add(ecs::Sched{}, blockingDesc, nullptr, nullptr);
	blockingJob.submit();

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (!ctx.blockingStarted.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();

	CHECK(ctx.blockingStarted.load(std::memory_order_acquire));
	CHECK(ctx.blockingCtxOk.load(std::memory_order_acquire));

	ecs::SchedTaskDesc queuedDesc{};
	queuedDesc.pCtx = &ctx;
	queuedDesc.invoke = [](void* pCtx) {
		auto& ctx = *(BackgroundSchedCtx*)pCtx;
		auto* workerCtx = mt::detail::tl_workerCtx.pCtx;
		ctx.queuedCtxOk.store(workerCtx != nullptr && workerCtx->background, std::memory_order_release);
		ctx.queuedRan.store(true, std::memory_order_release);
	};
	queuedDesc.flags = ecs::SchedFlags::Background;

	auto queuedJob = ecs::sched_add(ecs::Sched{}, queuedDesc, nullptr, nullptr);
	queuedJob.submit();

	std::atomic_bool frameRan = false;
	mt::Job frameJob;
	frameJob.flags = mt::JobCreationFlags::ManualDelete;
	frameJob.func = [&]() {
		frameRan.store(true, std::memory_order_release);
	};

	const auto frameHandle = tp.sched(GAIA_MOV(frameJob));
	tp.wait(frameHandle);
	tp.del(frameHandle);

	GAIA_FOR(64) {
		tp.update();
		std::this_thread::yield();
	}

	CHECK(frameRan.load(std::memory_order_acquire));
	CHECK_FALSE(ctx.blockingDone.load(std::memory_order_acquire));
	CHECK_FALSE(ctx.queuedRan.load(std::memory_order_acquire));

	ctx.release.store(true, std::memory_order_release);
	blockingJob.wait();
	queuedJob.wait();

	CHECK(ctx.blockingDone.load(std::memory_order_acquire));
	CHECK(ctx.queuedRan.load(std::memory_order_acquire));
	CHECK(ctx.queuedCtxOk.load(std::memory_order_acquire));

	blockingJob.del();
	queuedJob.del();
	tp.set_background_workers(0);
}

TEST_CASE("Multithreading - JobHandle") {
	const mt::JobHandle defaultHandle;
	CHECK(defaultHandle.id() == mt::JobHandle::IdMask);
	CHECK(defaultHandle.gen() == mt::JobHandle::GenMask);
	CHECK(defaultHandle.prio() == mt::JobHandle::PrioMask);
	CHECK(defaultHandle == mt::JobNull);
	CHECK_FALSE(defaultHandle != mt::JobNull);

	const mt::JobHandle handle(123, 45, 1);
	CHECK(handle.id() == 123);
	CHECK(handle.gen() == 45);
	CHECK(handle.prio() == 1);
	CHECK(handle != defaultHandle);
	CHECK(handle != mt::JobNull);
	CHECK_FALSE(handle == mt::JobNull);

	const mt::JobHandle handleFromValue((uint32_t)handle.value());
	CHECK(handleFromValue == handle);
	CHECK(handleFromValue.value() == handle.value());
}

TEST_CASE("Multithreading - Event") {
	mt::Event event;
	CHECK_FALSE(event.is_set());

	event.set();
	CHECK(event.is_set());
	event.wait();
	CHECK_FALSE(event.is_set());

	std::atomic<bool> waiterStarted = false;
	std::atomic<bool> waiterFinished = false;

	std::thread waiter([&]() {
		waiterStarted.store(true, std::memory_order_release);
		event.wait();
		waiterFinished.store(true, std::memory_order_release);
	});

	while (!waiterStarted.load(std::memory_order_acquire)) {
	}
	CHECK_FALSE(waiterFinished.load(std::memory_order_acquire));

	event.set();
	waiter.join();
	CHECK(waiterFinished.load(std::memory_order_acquire));

	event.reset();
	CHECK_FALSE(event.is_set());
}

TEST_CASE("Multithreading - ScheduleParallelRef") {
	auto& tp = mt::ThreadPool::get();
	CHECK(mt::ThreadPool::hw_thread_cnt() >= 1);
	CHECK(mt::ThreadPool::hw_efficiency_cores_cnt() <= mt::ThreadPool::hw_thread_cnt());

	JobParallelRefProbe ctx;
	mt::JobParallelRef jobRef{&ctx, &JobParallelRefProbe::invoke, mt::JobPriority::High};

	tp.set_max_workers(0, 0);
	CHECK(tp.workers() == 0);

	auto handle = tp.sched_par(jobRef, 7, 16);
	tp.wait(handle);
	CHECK(ctx.items.load(std::memory_order_relaxed) == 7);
	CHECK(ctx.batches.load(std::memory_order_relaxed) == 1);

	ctx.items.store(0, std::memory_order_relaxed);
	ctx.batches.store(0, std::memory_order_relaxed);

	handle = tp.sched_par(jobRef, 25, 4);
	tp.wait(handle);
	CHECK(ctx.items.load(std::memory_order_relaxed) == 25);
	CHECK(ctx.batches.load(std::memory_order_relaxed) > 1);

	tp.set_max_workers(2, 2);
	CHECK(tp.workers() == 1);

	ctx.items.store(0, std::memory_order_relaxed);
	ctx.batches.store(0, std::memory_order_relaxed);

	handle = tp.sched_par(jobRef, 32, 0);
	tp.wait(handle);
	CHECK(ctx.items.load(std::memory_order_relaxed) == 32);
	CHECK(ctx.batches.load(std::memory_order_relaxed) >= 1);
}

TEST_CASE("Multithreading - ScheduleParallel handles full uint32 range") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(0, 0);

	std::atomic_uint32_t calls = 0;
	std::atomic_uint32_t begin = 0;
	std::atomic_uint32_t end = 0;
	mt::JobParallel job;
	job.func = [&](const mt::JobArgs& args) {
		calls.fetch_add(1, std::memory_order_relaxed);
		begin.store(args.idxStart, std::memory_order_relaxed);
		end.store(args.idxEnd, std::memory_order_relaxed);
	};

	const auto max = std::numeric_limits<uint32_t>::max();
	const auto handle = tp.sched_par(GAIA_MOV(job), max, max);
	tp.wait(handle);

	CHECK(calls.load(std::memory_order_relaxed) == 1);
	CHECK(begin.load(std::memory_order_relaxed) == 0);
	CHECK(end.load(std::memory_order_relaxed) == max);
}

TEST_CASE("Multithreading - ScheduleParallel without matching workers") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(1, 1);

	std::atomic_uint32_t items = 0;
	mt::JobParallel job;
	job.priority = mt::JobPriority::Low;
	job.func = [&](const mt::JobArgs& args) {
		items.fetch_add(args.idxEnd - args.idxStart, std::memory_order_relaxed);
	};

	const auto handle = tp.sched_par(GAIA_MOV(job), 64, 0);
	tp.wait(handle);

	CHECK(items.load(std::memory_order_relaxed) == 64);
}

TEST_CASE("ECS - Query uses external scheduler") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 37;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {i});
	}

	uint32_t sum = 0;
	auto q = wld.query().all<ExternalExecProbeComp>();
	q.each(
			[&](const ExternalExecProbeComp& comp) {
				sum += comp.value;
			},
			ecs::QueryExecType::ParallelEff);

	CHECK(probe.runParallelCalls == 1);
	CHECK(probe.waitCalls == 1);
	CHECK(probe.delCalls == 1);
	CHECK(probe.invokeCalls >= 1);
	CHECK(probe.itemsProcessed == probe.lastItemCount);
	CHECK(probe.lastExecType == ecs::QueryExecType::ParallelEff);
	CHECK(probe.lastItemCount >= 1);
	CHECK(sum == (EntityCount - 1) * EntityCount / 2);
}

#if GAIA_OBSERVERS_ENABLED
TEST_CASE("ECS - Parallel query writes notify OnSet observers on the caller thread") {
	auto& tp = mt::ThreadPool::get();
	const auto threads = tp.hw_thread_cnt();
	tp.set_max_workers(threads, threads);

	TestWorld twld;

	// Enough entities to span many chunks. A small count fits into a single batch,
	// the work never fans out, and the test would pass vacuously.
	constexpr uint32_t EntityCount = 20000;

	const auto mainThread = std::this_thread::get_id();
	std::atomic_uint32_t observerCalls = 0;
	std::atomic_uint32_t observerForeignThreadCalls = 0;

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Position>()
			.on_each([&](ecs::Entity, const Position&) {
				observerCalls.fetch_add(1, std::memory_order_relaxed);
				if (std::this_thread::get_id() != mainThread)
					observerForeignThreadCalls.fetch_add(1, std::memory_order_relaxed);
			})
			.entity();

	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
		wld.add<Acceleration>(e, {1.0F, 2.0F, 3.0F});
	}

	observerCalls.store(0, std::memory_order_relaxed);
	observerForeignThreadCalls.store(0, std::memory_order_relaxed);

	auto q = wld.query().all<Position&>().all<const Acceleration>();
	auto job = q.job(
			[](ecs::Iter& it) {
				auto pos = it.view_mut<Position>(0);
				auto acc = it.view<Acceleration>(1);
				GAIA_FOR_(it.size(), i) {
					pos[i].x += acc[i].x;
					pos[i].y += acc[i].y;
				}
			},
			ecs::QueryExecType::Parallel);
	job.submit();
	job.wait();
	job.del();

	// Observers must fire exactly once per written entity and never from a worker thread.
	CHECK(observerCalls.load(std::memory_order_relaxed) == EntityCount);
	CHECK(observerForeignThreadCalls.load(std::memory_order_relaxed) == 0);

	// The payload has to match what a serial run would have produced.
	uint32_t rows = 0;
	double sum = 0.0;
	wld.query().all<const Position>().each([&](ecs::Iter& it) {
		auto pos = it.view<Position>(0);
		GAIA_FOR_(it.size(), i) {
			++rows;
			sum += (double)pos[i].x + (double)pos[i].y;
		}
	});
	CHECK(rows == EntityCount);
	CHECK(sum == doctest::Approx((double)EntityCount * (EntityCount - 1) / 2.0 + (double)EntityCount * 3.0));
}
#endif

// Parallel writes bump component versions on worker threads. When a sorted query on the
// written component is registered, that reaches QueryInfo::invalidate_sort
// (Chunk::update_world_version -> world_invalidate_sorted_queries_for_entity) from every
// worker concurrently - a non-atomic flag write that is a data race under TSan. This keeps
// the scenario covered and asserts the cached sorted order stays valid after a parallel write.
TEST_CASE("ECS - Parallel query writes keep sorted-query cache valid") {
	auto& tp = mt::ThreadPool::get();
	const auto threads = tp.hw_thread_cnt();
	tp.set_max_workers(threads, threads);

	TestWorld twld;

	constexpr uint32_t EntityCount = 20000;

	// Register a sorted query keyed by Position so the parallel write below reaches the
	// sorted-query invalidation path (invalidate_sort) from worker threads.
	const auto sortByX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		return (p0.x < p1.x) ? -1 : ((p0.x > p1.x) ? 1 : 0);
	};
	auto qSorted = wld.query().all<Position>().sort_by<Position>(sortByX);
	qSorted.fetch(); // compile and register into the query cache

	// Start Pos.x descending so a correct ascending re-sort is distinguishable.
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(EntityCount - 1 - i), 0.0F, 0.0F});
		wld.add<Acceleration>(e, {1.0F, 2.0F, 3.0F});
	}

	// Parallel write that mutates Position across many chunks: worker threads bump component
	// versions and invalidate the cached sorted slices concurrently with each other.
	auto q = wld.query().all<Position&>().all<const Acceleration>();
	auto job = q.job(
			[](ecs::Iter& it) {
				auto pos = it.view_mut<Position>(0);
				auto acc = it.view<Acceleration>(1);
				GAIA_FOR_(it.size(), i) {
					pos[i].x += acc[i].x;
					pos[i].y += acc[i].y;
				}
			},
			ecs::QueryExecType::Parallel);
	job.submit();
	job.wait();
	job.del();

	// The cache must still yield strictly ascending Pos.x after the parallel write.
	float prev = -std::numeric_limits<float>::max();
	uint32_t rows = 0;
	qSorted.each([&](ecs::Iter& it) {
		auto pos = it.view<Position>(0);
		GAIA_FOR_(it.size(), i) {
			CHECK(pos[i].x >= prev);
			prev = pos[i].x;
			++rows;
		}
	});
	CHECK(rows == EntityCount);
}

TEST_CASE("ECS - Systems use external scheduler") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 19;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<ExternalExecProbeComp>(e, {1});
	}

	uint32_t hits = 0;
	wld.system()
			.all<ExternalExecProbeComp>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](const ExternalExecProbeComp&) {
				++hits;
			});

	wld.update();

	CHECK(probe.runParallelCalls == 0);
	CHECK(probe.addTaskCalls == 0);
	CHECK(probe.addParallelCalls == 1);
	CHECK(probe.submitCalls == 1);
	CHECK(probe.waitCalls == 1);
	CHECK(probe.delCalls == 1);
	CHECK(probe.lastExecType == ecs::QueryExecType::Parallel);
	CHECK(probe.itemsProcessed == probe.lastItemCount);
	CHECK(probe.lastItemCount >= 1);
	CHECK(hits == EntityCount);
}

TEST_CASE("ECS - System update wires parallel job dependencies from query access") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 17;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
		wld.add<Acceleration>(e, {1.0F, 0.0F, 0.0F});
	}

	uint32_t posWritesA = 0;
	uint32_t posWritesB = 0;
	uint32_t accelReads = 0;
	wld.system().all<Position&>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		posWritesA += (uint32_t)it.entity_rows().size();
	});
	wld.system().all<Position&>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		posWritesB += (uint32_t)it.entity_rows().size();
	});
	wld.system().all<const Acceleration>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		accelReads += (uint32_t)it.entity_rows().size();
	});

	wld.update();

	CHECK(probe.addParallelCalls == 3);
	CHECK(probe.submitCalls == 3);
	CHECK(probe.waitCalls == 3);
	CHECK(probe.delCalls == 3);
	CHECK(probe.depCalls == 1);
	CHECK(probe.depFirst[0].value[0] == 1);
	CHECK(probe.depSecond[0].value[0] == 2);
	CHECK(probe.waitsBeforeParallelAdd[1] == 0);
	CHECK(probe.waitsBeforeParallelAdd[2] == 0);
	CHECK(posWritesA == EntityCount);
	CHECK(posWritesB == EntityCount);
	CHECK(accelReads == EntityCount);
}

TEST_CASE("ECS - Presence-only system terms omit payload dependency edges") {
	for (const bool presenceOnly: {false, true}) {
		TestWorld twld;
		ExternalSchedProbe probe;
		wld.set_sched(probe.sched());
		const auto entity = wld.add();
		wld.add<Position>(entity, {1, 0, 0});
		wld.add<Acceleration>(entity, {2, 0, 0});

		auto reader = wld.system().all<Position&>().all<const Acceleration>().mode(ecs::QueryExecType::Parallel);
		if (presenceOnly)
			reader.no_access();
		reader.on_each([](Position& position) {
			position.x += 1;
		});

		wld.system().all<Acceleration&>().mode(ecs::QueryExecType::Parallel).on_each([](Acceleration& acceleration) {
			acceleration.x += 1;
		});

		wld.update();
		CHECK(probe.addParallelCalls == 2);
		CHECK(probe.submitCalls == 2);
		CHECK(probe.depCalls == (presenceOnly ? 0 : 1));
		CHECK(probe.waitsBeforeParallelAdd[1] == 0);
		CHECK(wld.get<Position>(entity).x == 2);
		CHECK(wld.get<Acceleration>(entity).x == 3);
	}
}

TEST_CASE("ECS - Pair payload defaults determine scheduler dependency edges") {
	for (const uint32_t mode: {0U, 1U, 2U}) {
		TestWorld twld;
		ExternalSchedProbe probe;
		wld.set_sched(probe.sched());
		const auto relation = mode == 0 ? wld.add<Empty>().entity : wld.add<Position>().entity;
		const auto target = wld.add();
		const auto pair = ecs::Pair(relation, target);
		const auto entity = wld.add();
		wld.add(entity, pair);
		uint32_t readRows = 0;
		uint32_t writeRows = 0;
		auto read = wld.system().all(pair).mode(ecs::QueryExecType::Parallel);
		if (mode == 2)
			read.no_access();
		read.on_each([&](ecs::Iter& it) {
			readRows += it.size();
		});
		wld.system()
				.all(pair, ecs::QueryTermOptions{}.write())
				.mode(ecs::QueryExecType::Parallel)
				.on_each([&](ecs::Iter& it) {
					writeRows += it.size();
				});
		wld.update();
		CHECK(probe.addParallelCalls == 2);
		CHECK(probe.submitCalls == 2);
		CHECK(probe.waitCalls == 2);
		CHECK(probe.depCalls == (mode == 1 ? 1 : 0));
		CHECK(probe.waitsBeforeParallelAdd[1] == 0);
		CHECK(readRows == 1);
		CHECK(writeRows == 1);
	}
}

TEST_CASE("ECS - Optional system payload access determines dependency edges") {
	for (const auto access: {ecs::QueryAccess::Read, ecs::QueryAccess::Write, ecs::QueryAccess::Match}) {
		TestWorld twld;
		ExternalSchedProbe probe;
		wld.set_sched(probe.sched());
		const auto present = wld.add();
		wld.add<Position>(present, {1, 0, 0});
		wld.add<Acceleration>(present, {2, 0, 0});
		const auto absent = wld.add();
		wld.add<Position>(absent, {3, 0, 0});

		uint32_t rows = 0;
		float readValue = 0;
		auto optional = wld.system().all<Position&>().mode(ecs::QueryExecType::Parallel);
		if (access == ecs::QueryAccess::Write)
			optional.any<Acceleration&>();
		else
			optional.any<const Acceleration>();
		if (access == ecs::QueryAccess::Match)
			optional.no_access();
		optional.on_each([&](ecs::Iter& it) {
			rows += it.size();
			auto positions = it.view_mut<Position>();
			GAIA_EACH(it) positions[i].x += 1;
			if (access == ecs::QueryAccess::Match || !it.has<Acceleration>())
				return;
			if (access == ecs::QueryAccess::Write) {
				auto values = it.view_mut<Acceleration>();
				GAIA_EACH(it) values[i].x += 2;
			} else {
				auto values = it.view<Acceleration>();
				GAIA_EACH(it) readValue += values[i].x;
			}
		});
		wld.system().all<Acceleration&>().mode(ecs::QueryExecType::Parallel).on_each([](Acceleration& value) {
			value.x += 1;
		});

		wld.update();
		CHECK(probe.addParallelCalls == 2);
		CHECK(probe.submitCalls == 2);
		CHECK(probe.waitCalls == 2);
		CHECK(probe.depCalls == (access == ecs::QueryAccess::Match ? 0 : 1));
		CHECK(probe.waitsBeforeParallelAdd[1] == 0);
		CHECK(rows == 2);
		CHECK(readValue == (access == ecs::QueryAccess::Read ? 2 : 0));
		CHECK(wld.get<Position>(present).x == 2);
		CHECK(wld.get<Position>(absent).x == 4);
		CHECK(wld.get<Acceleration>(present).x == (access == ecs::QueryAccess::Write ? 5 : 3));
		CHECK_FALSE(wld.has<Acceleration>(absent));
	}
}

TEST_CASE("ECS - System update wires custom access dependencies") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 13;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
	}

	uint32_t writerHits = 0;
	uint32_t readerHits = 0;
	uint32_t independentHits = 0;
	wld.system()
			.all<const Position>()
			.writes<Acceleration>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter& it) {
				writerHits += (uint32_t)it.entity_rows().size();
			});
	wld.system()
			.all<const Position>()
			.reads<Acceleration>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter& it) {
				readerHits += (uint32_t)it.entity_rows().size();
			});
	wld.system().all<const Position>().reads<Scale>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		independentHits += (uint32_t)it.entity_rows().size();
	});

	wld.update();

	CHECK(probe.addParallelCalls == 3);
	CHECK(probe.submitCalls == 3);
	CHECK(probe.depCalls == 1);
	CHECK(probe.depFirst[0].value[0] == 1);
	CHECK(probe.depSecond[0].value[0] == 2);
	CHECK(probe.waitsBeforeParallelAdd[1] == 0);
	CHECK(probe.waitsBeforeParallelAdd[2] == 0);
	CHECK(writerHits == EntityCount);
	CHECK(readerHits == EntityCount);
	CHECK(independentHits == EntityCount);
}

TEST_CASE("ECS - System update wires shared context resource dependencies") {
	struct SharedContext {
		uint32_t value = 0;
	};

	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 11;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
	}

	SharedContext context{};
	const auto contextResource = wld.add();
	uint32_t observed = 0;
	wld.system()
			.ctx(&context)
			.all<const Position>()
			.writes(contextResource)
			.mode(ecs::QueryExecType::Parallel)
			.on_each([](ecs::Iter& it) {
				auto& ctx = *static_cast<SharedContext*>(it.ctx());
				ctx.value += (uint32_t)it.entity_rows().size();
			});
	wld.system()
			.ctx(&context)
			.all<const Position>()
			.reads(contextResource)
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter& it) {
				const auto& ctx = *static_cast<const SharedContext*>(it.ctx());
				observed += ctx.value;
			});

	wld.update();

	CHECK(probe.addParallelCalls == 2);
	CHECK(probe.submitCalls == 2);
	CHECK(probe.depCalls == 1);
	CHECK(probe.depFirst[0].value[0] == 1);
	CHECK(probe.depSecond[0].value[0] == 2);
	CHECK(probe.waitsBeforeParallelAdd[1] == 0);
	CHECK(context.value == EntityCount);
	CHECK(observed == EntityCount);
}

TEST_CASE("ECS - System update treats phase boundaries as depth-first job barriers") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 7;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
		wld.add<Acceleration>(e, {1.0F, 0.0F, 0.0F});
	}

	const auto phaseA = wld.add();
	const auto phaseB = wld.add();
	wld.add(phaseB, {ecs::DependsOn, phaseA});

	uint32_t phaseAHits = 0;
	uint32_t phaseBHits = 0;
	wld.system().phase(phaseA).all<Position&>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		CHECK(phaseBHits == EntityCount);
		phaseAHits += (uint32_t)it.entity_rows().size();
	});
	wld.system().phase(phaseB).all<const Acceleration>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		CHECK(probe.submitCalls == 1);
		CHECK(probe.waitCalls == 0);
		CHECK(probe.delCalls == 0);
		CHECK(phaseAHits == 0);
		phaseBHits += (uint32_t)it.entity_rows().size();
	});

	wld.update();

	CHECK(probe.addParallelCalls == 2);
	CHECK(probe.submitCalls == 2);
	CHECK(probe.waitCalls == 2);
	CHECK(probe.delCalls == 2);
	CHECK(probe.depCalls == 0);
	CHECK(phaseAHits == EntityCount);
	CHECK(phaseBHits == EntityCount);
}

TEST_CASE("ECS - systems_run(phase) prepares only that phase's scheduler jobs") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 7;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
		wld.add<Acceleration>(e, {1.0F, 0.0F, 0.0F});
	}

	const auto phaseA = wld.add();
	const auto phaseB = wld.add();
	wld.add(phaseB, {ecs::DependsOn, phaseA});

	uint32_t phaseAHits = 0;
	uint32_t phaseBHits = 0;
	wld.system().phase(phaseA).all<Position&>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		CHECK(phaseBHits == EntityCount);
		phaseAHits += (uint32_t)it.entity_rows().size();
	});
	wld.system().phase(phaseB).all<const Acceleration>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		CHECK(phaseAHits == 0);
		phaseBHits += (uint32_t)it.entity_rows().size();
	});

	wld.systems_run(phaseB);
	CHECK(probe.addParallelCalls == 1);
	CHECK(probe.submitCalls == 1);
	CHECK(probe.waitCalls == 1);
	CHECK(probe.delCalls == 1);
	CHECK(phaseAHits == 0);
	CHECK(phaseBHits == EntityCount);

	wld.systems_run(phaseA);
	CHECK(probe.addParallelCalls == 2);
	CHECK(probe.submitCalls == 2);
	CHECK(probe.waitCalls == 2);
	CHECK(probe.delCalls == 2);
	CHECK(phaseAHits == EntityCount);
	CHECK(phaseBHits == EntityCount);
}

TEST_CASE("ECS - System update treats main-thread systems as job barriers") {
	TestWorld twld;
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	constexpr uint32_t EntityCount = 11;
	GAIA_FOR(EntityCount) {
		auto e = wld.add();
		wld.add<Position>(e, {float(i), 0.0F, 0.0F});
		wld.add<Acceleration>(e, {1.0F, 0.0F, 0.0F});
	}

	uint32_t beforeHits = 0;
	uint32_t mainHits = 0;
	uint32_t afterHits = 0;
	wld.system().all<Position&>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		beforeHits += (uint32_t)it.entity_rows().size();
	});
	wld.system().all<const Position>().main_thread().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		mainHits += (uint32_t)it.entity_rows().size();
		CHECK(probe.submitCalls == 1);
		CHECK(probe.waitCalls == 1);
		CHECK(probe.delCalls == 1);
	});
	wld.system().all<const Acceleration>().mode(ecs::QueryExecType::Parallel).on_each([&](ecs::Iter& it) {
		afterHits += (uint32_t)it.entity_rows().size();
	});

	wld.update();

	CHECK(probe.addParallelCalls == 2);
	CHECK(probe.submitCalls == 2);
	CHECK(probe.waitCalls == 3);
	CHECK(probe.delCalls == 3);
	CHECK(probe.depCalls == 0);
	CHECK(beforeHits == EntityCount);
	CHECK(mainHits == EntityCount);
	CHECK(afterHits == EntityCount);
}

template <typename TQueue>
void TestJobQueue_PushPopSteal(bool reverse) {
	mt::JobHandle handle;
	TQueue q;
	bool res;

	for (uint32_t i = 0; i < 5; ++i) {
		CHECK(q.empty());
		res = q.try_push(mt::JobHandle(1, 0, 0));
		CHECK(res);
		CHECK_FALSE(q.empty());
		res = q.try_push(mt::JobHandle(2, 0, 0));
		CHECK(res);
		CHECK_FALSE(q.empty());
		res = q.try_push(mt::JobHandle(3, 0, 0));
		CHECK(res);
		CHECK_FALSE(q.empty());

		res = q.try_pop(handle);
		CHECK(res);
		CHECK_FALSE(q.empty());
		res = q.try_pop(handle);
		CHECK(res);
		CHECK_FALSE(q.empty());
		res = q.try_pop(handle);
		CHECK(res);
		CHECK(q.empty());
		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
	}

	{
		mt::JobHandle handles[3] = {mt::JobHandle(1, 0, 0), mt::JobHandle(2, 0, 0), mt::JobHandle(3, 0, 0)};
		res = q.try_push(std::span(handles, 3));
		CHECK(res);
		CHECK_FALSE(q.empty());

		res = q.try_pop(handle);
		CHECK(res);
		CHECK_FALSE(q.empty());
		res = q.try_pop(handle);
		CHECK(res);
		CHECK_FALSE(q.empty());
		res = q.try_pop(handle);
		CHECK(res);
		CHECK(q.empty());
		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
	}

	{
		CHECK(q.empty());
		(void)q.try_push(mt::JobHandle(1, 0, 0));
		CHECK_FALSE(q.empty());
		(void)q.try_push(mt::JobHandle(2, 0, 0));
		CHECK_FALSE(q.empty());

		res = q.try_pop(handle);
		CHECK(res);
		CHECK_FALSE(q.empty());
		if (reverse)
			CHECK(handle.id() == 1);
		else
			CHECK(handle.id() == 2);

		res = q.try_pop(handle);
		CHECK(res);
		CHECK(q.empty());
		if (reverse)
			CHECK(handle.id() == 2);
		else
			CHECK(handle.id() == 1);

		res = q.try_pop(handle);
		CHECK_FALSE(res);
		CHECK(q.empty());
	}

	{
		(void)q.try_push(mt::JobHandle(1, 0, 0));
		CHECK_FALSE(q.empty());
		(void)q.try_push(mt::JobHandle(2, 0, 0));
		CHECK_FALSE(q.empty());

		res = q.try_steal(handle);
		CHECK(res);
		CHECK_FALSE(q.empty());
		if (reverse)
			CHECK(handle.id() == 2);
		else
			CHECK(handle.id() == 1);

		res = q.try_steal(handle);
		CHECK(res);
		CHECK(q.empty());
		if (reverse)
			CHECK(handle.id() == 1);
		else
			CHECK(handle.id() == 2);

		res = q.try_steal(handle);
		CHECK(res);
		CHECK(handle == (mt::JobHandle)mt::JobNull_t{});
		CHECK(q.empty());
	}
}

template <typename TQueue>
void TestJobQueue_PushPop(bool reverse) {
	mt::JobHandle handle;
	TQueue q;

	{
		q.try_push(mt::JobHandle(1, 0, 0));
		q.try_push(mt::JobHandle(2, 0, 0));

		auto res = q.try_pop(handle);
		CHECK(res);
		if (reverse)
			CHECK(handle.id() == 1);
		else
			CHECK(handle.id() == 2);

		res = q.try_pop(handle);
		CHECK(res);
		if (reverse)
			CHECK(handle.id() == 2);
		else
			CHECK(handle.id() == 1);

		res = q.try_pop(handle);
		CHECK_FALSE(res);
	}
}

constexpr uint32_t JobQueueMTTesterItems = 500;

template <typename TQueue>
struct JobQueueMTTester_PushPopSteal {
	using QueueType = TQueue;

	TQueue* q;
	std::atomic_bool* terminate;
	uint32_t thread_idx;

	std::thread t;
	uint32_t processed = 0;

	JobQueueMTTester_PushPopSteal(TQueue* q_, std::atomic_bool* terminate_, uint32_t idx):
			q(q_), terminate(terminate_), thread_idx(idx) {}
	JobQueueMTTester_PushPopSteal() = default;

	void init() {
		processed = 0;
		t = std::thread([this]() {
			run();
		});
	}

	void fini() {
		if (t.joinable())
			t.join();
	}

	void run() {
		mt::JobHandle handle;

		if (0 == thread_idx) {
			rnd::pseudo_random rng{};
			uint32_t itemsToInsert = JobQueueMTTesterItems;

			// This thread generates 2 items per tick and consumes one
			while (itemsToInsert > 0) {
				// Keep inserting items
				if (!q->try_push(mt::JobHandle(itemsToInsert, 0, 0))) {
					std::this_thread::yield();
					continue;
				}

				--itemsToInsert;

				if (rng.range(0, 1) == 0)
					std::this_thread::yield();

				if (!q->try_pop(handle))
					std::this_thread::yield();
				else
					++processed;
			}

			// Make sure all items are consumed
			while (!q->empty())
				std::this_thread::yield();
			terminate->store(true, std::memory_order_release);
		} else {
			while (!terminate->load(std::memory_order_acquire)) {
				// Other threads steal work
				const bool res = q->try_steal(handle);

				// Failed race, try again
				if (!res)
					continue;

				// Empty queue, wait a bit and try again
				if (res && handle == (mt::JobHandle)mt::JobNull_t{}) {
					std::this_thread::yield();
					continue;
				}

				// Processed
				++processed;
			}
		}
	}
};

template <typename TQueue>
struct JobQueueMTTester_PushPop {
	using QueueType = TQueue;

	TQueue* q;
	std::atomic_bool* terminate;
	uint32_t thread_idx;

	std::thread t;
	uint32_t processed = 0;

	JobQueueMTTester_PushPop(TQueue* q_, std::atomic_bool* terminate_, uint32_t idx):
			q(q_), terminate(terminate_), thread_idx(idx) {}
	JobQueueMTTester_PushPop() = default;

	void init() {
		processed = 0;
		t = std::thread([this]() {
			run();
		});
	}

	void fini() {
		if (t.joinable())
			t.join();
	}

	void run() {
		mt::JobHandle handle;

		if (0 == thread_idx) {
			rnd::pseudo_random rng{};
			uint32_t itemsToInsert = JobQueueMTTesterItems;

			// This thread generates 2 items per tick and consumes one
			while (itemsToInsert > 0) {
				// Keep inserting items
				if (!q->try_push(mt::JobHandle(itemsToInsert, 0, 0))) {
					std::this_thread::yield();
					continue;
				}

				--itemsToInsert;

				if (rng.range(0, 1) == 0)
					std::this_thread::yield();

				if (!q->try_pop(handle))
					std::this_thread::yield();
				else
					++processed;
			}

			// Make sure all items are consumed
			while (!q->empty())
				std::this_thread::yield();
			terminate->store(true, std::memory_order_release);
		} else {
			while (!terminate->load(std::memory_order_acquire)) {
				// Other threads steal work
				if (!q->try_pop(handle)) {
					std::this_thread::yield();
					continue;
				}

				++processed;
			}
		}
	}
};

template <typename TTestType>
void TestJobQueueMT(uint32_t threadCnt) {
	CHECK(threadCnt > 1);

	typename TTestType::QueueType q;
	std::atomic_bool terminate = false;
	cnt::darray<TTestType> testers;
	GAIA_FOR(threadCnt) testers.push_back(TTestType(&q, &terminate, i));

	GAIA_FOR_(100, j) {
		GAIA_FOR(threadCnt) testers[i].init();
		GAIA_FOR(threadCnt) testers[i].fini();
		uint32_t total = 0;
		GAIA_FOR(threadCnt) {
			total += testers[i].processed;
		}
		CHECK(total == JobQueueMTTesterItems);
		terminate = false;
	}
}

TEST_CASE("JobQueue") {
	using jc = mt::JobQueue<1024>;
	using mpmc = mt::MpmcQueue<mt::JobHandle, 1024>;

	SUBCASE("Basic") {
		TestJobQueue_PushPopSteal<jc>(false);
		TestJobQueue_PushPop<mpmc>(true);
	}

	using mt_tester_jc = JobQueueMTTester_PushPopSteal<jc>;
	using mt_tester_mpmc = JobQueueMTTester_PushPop<mpmc>;

	SUBCASE("MT - 2 threads") {
		TestJobQueueMT<mt_tester_jc>(2);
		TestJobQueueMT<mt_tester_mpmc>(2);
	}

	SUBCASE("MT - 4 threads") {
		TestJobQueueMT<mt_tester_jc>(4);
		TestJobQueueMT<mt_tester_mpmc>(4);
	}

	SUBCASE("MT - 16 threads") {
		TestJobQueueMT<mt_tester_jc>(16);
		TestJobQueueMT<mt_tester_mpmc>(16);
	}
}

static uint32_t JobSystemFunc(std::span<const uint32_t> arr) {
	uint32_t sum = 0;
	GAIA_EACH(arr) sum += arr[i];
	return sum;
}

template <typename Func>
void Run_Schedule_Simple(
		const uint32_t* pArr, uint32_t* pRes, uint32_t jobCnt, uint32_t ItemsPerJob, Func func, uint32_t depCnt) {
	auto& tp = mt::ThreadPool::get();
	std::atomic_uint32_t cnt = 0;

	auto* pHandles = (mt::JobHandle*)alloca(sizeof(mt::JobHandle) * jobCnt);
	GAIA_FOR(jobCnt) {
		mt::Job job;
		job.func = [&, i, func]() {
			const auto idxStart = i * ItemsPerJob;
			const auto idxEnd = (i + 1) * ItemsPerJob;
			pRes[i] += func({pArr + idxStart, idxEnd - idxStart});
			cnt.fetch_add(1, std::memory_order_relaxed);
		};
		pHandles[i] = tp.add(GAIA_MOV(job));
	}

	auto* pDepHandles = (mt::JobHandle*)alloca(sizeof(mt::JobHandle) * depCnt);
	GAIA_FOR(depCnt) {
		mt::Job dependencyJob;
		dependencyJob.func = [&]() {
			const bool isLast = cnt.load(std::memory_order_acquire) == jobCnt;
			CHECK(isLast);
		};
		pDepHandles[i] = tp.add(GAIA_MOV(dependencyJob));
		tp.dep(std::span(pHandles, jobCnt), pDepHandles[i]);
		tp.submit(pDepHandles[i]);
	}

	tp.submit(std::span(pHandles, jobCnt));

	GAIA_FOR(depCnt) {
		tp.wait(pDepHandles[i]);
	}

	GAIA_FOR(jobCnt) CHECK(pRes[i] == ItemsPerJob);
	CHECK(cnt == jobCnt);
}

TEST_CASE("Multithreading - Schedule") {
	auto& tp = mt::ThreadPool::get();

	constexpr uint32_t JobCount = 64;
	constexpr uint32_t ItemsPerJob = 5000;
	constexpr uint32_t N = JobCount * ItemsPerJob;

	cnt::sarray<uint32_t, JobCount> res;

	cnt::darr<uint32_t> arr;
	arr.resize(N);
	GAIA_EACH(arr) arr[i] = 1;

	SUBCASE("Max workers") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 1);
	}
	SUBCASE("Max workers Deps2") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 2);
	}
	SUBCASE("Max workers Deps3") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 3);
	}
	SUBCASE("Max workers Deps4") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 4);
	}
	SUBCASE("0 workers") {
		tp.set_max_workers(0, 0);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 1);
	}
	SUBCASE("0 workers Deps2") {
		tp.set_max_workers(0, 0);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 2);
	}
	SUBCASE("0 workers Deps3") {
		tp.set_max_workers(0, 0);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 3);
	}
	SUBCASE("0 workers Deps4") {
		tp.set_max_workers(0, 0);

		GAIA_FOR(res.max_size()) res[i] = 0;
		Run_Schedule_Simple(arr.data(), res.data(), JobCount, ItemsPerJob, JobSystemFunc, 4);
	}
}

TEST_CASE("Multithreading - Priority dependent jobs keep queue ownership") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(3, 1);

	std::atomic_bool highRanOnHighWorker = false;
	std::atomic_bool lowRanOnLowWorker = false;
	std::atomic_bool lowDone = false;

	mt::Job highJob;
	highJob.flags = mt::JobCreationFlags::ManualDelete;
	highJob.priority = mt::JobPriority::High;
	highJob.func = [&]() {
		auto* ctx = mt::detail::tl_workerCtx.pCtx;
		highRanOnHighWorker.store(
				ctx != nullptr && ctx->workerIdx != 0 && ctx->prio == mt::JobPriority::High, std::memory_order_release);
	};

	mt::Job lowJob;
	lowJob.flags = mt::JobCreationFlags::ManualDelete;
	lowJob.priority = mt::JobPriority::Low;
	lowJob.func = [&]() {
		auto* ctx = mt::detail::tl_workerCtx.pCtx;
		lowRanOnLowWorker.store(
				ctx != nullptr && ctx->workerIdx != 0 && ctx->prio == mt::JobPriority::Low, std::memory_order_release);
		lowDone.store(true, std::memory_order_release);
	};

	const auto highHandle = tp.add(GAIA_MOV(highJob));
	const auto lowHandle = tp.add(GAIA_MOV(lowJob));
	tp.dep(highHandle, lowHandle);
	tp.submit(lowHandle);
	tp.submit(highHandle);

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (!lowDone.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();

	CHECK(highRanOnHighWorker.load(std::memory_order_acquire));
	CHECK(lowDone.load(std::memory_order_acquire));
	CHECK(lowRanOnLowWorker.load(std::memory_order_acquire));

	tp.wait(lowHandle);
	tp.del(lowHandle);
	tp.del(highHandle);
}

TEST_CASE("Multithreading - Priority overflow does not inline cross-priority work") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(3, 1);

	constexpr uint32_t LowJobs = 1536;

	std::atomic_bool releaseLowJobs = false;
	std::atomic_bool lowRanOnHighWorker = false;
	std::atomic_uint32_t lowStarted = 0;

	mt::Job highJob;
	highJob.flags = mt::JobCreationFlags::ManualDelete;
	highJob.priority = mt::JobPriority::High;
	highJob.func = []() {};

	const auto highHandle = tp.add(GAIA_MOV(highJob));

	cnt::darr<mt::JobHandle> lowHandles;
	lowHandles.resize(LowJobs);

	GAIA_FOR(LowJobs) {
		mt::Job lowJob;
		lowJob.flags = mt::JobCreationFlags::ManualDelete;
		lowJob.priority = mt::JobPriority::Low;
		lowJob.func = [&]() {
			auto* ctx = mt::detail::tl_workerCtx.pCtx;
			if (ctx != nullptr && ctx->workerIdx != 0 && ctx->prio == mt::JobPriority::High)
				lowRanOnHighWorker.store(true, std::memory_order_release);

			lowStarted.fetch_add(1, std::memory_order_release);
			while (!releaseLowJobs.load(std::memory_order_acquire))
				std::this_thread::yield();
		};

		lowHandles[i] = tp.add(GAIA_MOV(lowJob));
		tp.dep(highHandle, lowHandles[i]);
		tp.submit(lowHandles[i]);
	}

	tp.submit(highHandle);

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (lowStarted.load(std::memory_order_acquire) == 0 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();

	CHECK(lowStarted.load(std::memory_order_acquire) > 0);

	// Give the releasing worker enough time to hit the full low-priority queue path.
	std::this_thread::sleep_for(std::chrono::milliseconds(50));

	CHECK_FALSE(lowRanOnHighWorker.load(std::memory_order_acquire));

	releaseLowJobs.store(true, std::memory_order_release);

	GAIA_EACH(lowHandles) {
		tp.wait(lowHandles[i]);
		tp.del(lowHandles[i]);
	}
	tp.del(highHandle);
}

TEST_CASE("Multithreading - Background jobs are isolated from frame update") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);
	tp.set_background_workers(1);
	CHECK(tp.workers() == 1);
	CHECK(tp.background_workers() == 1);

	std::atomic_bool releaseBackground = false;
	std::atomic_bool backgroundStarted = false;
	std::atomic_bool backgroundDone = false;
	std::atomic_bool backgroundCtxOk = false;
	std::atomic_bool queuedBackgroundRan = false;
	std::atomic_bool queuedBackgroundCtxOk = false;
	std::atomic_bool frameDone = false;
	std::atomic_bool frameCtxOk = false;

	mt::Job backgroundJob;
	backgroundJob.flags = mt::JobCreationFlags::ManualDelete;
	backgroundJob.func = [&]() {
		auto* ctx = mt::detail::tl_workerCtx.pCtx;
		backgroundCtxOk.store(ctx != nullptr && ctx->background, std::memory_order_release);
		backgroundStarted.store(true, std::memory_order_release);
		while (!releaseBackground.load(std::memory_order_acquire))
			std::this_thread::yield();
		backgroundDone.store(true, std::memory_order_release);
	};

	const auto backgroundHandle = tp.sched_background(GAIA_MOV(backgroundJob));

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (!backgroundStarted.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();

	CHECK(backgroundStarted.load(std::memory_order_acquire));
	CHECK(backgroundCtxOk.load(std::memory_order_acquire));

	mt::Job queuedBackgroundJob;
	queuedBackgroundJob.flags = mt::JobCreationFlags::ManualDelete;
	queuedBackgroundJob.func = [&]() {
		auto* ctx = mt::detail::tl_workerCtx.pCtx;
		queuedBackgroundCtxOk.store(ctx != nullptr && ctx->background, std::memory_order_release);
		queuedBackgroundRan.store(true, std::memory_order_release);
	};

	const auto queuedBackgroundHandle = tp.sched_background(GAIA_MOV(queuedBackgroundJob));

	mt::Job frameJob;
	frameJob.flags = mt::JobCreationFlags::ManualDelete;
	frameJob.func = [&]() {
		auto* ctx = mt::detail::tl_workerCtx.pCtx;
		frameCtxOk.store(ctx != nullptr && !ctx->background, std::memory_order_release);
		frameDone.store(true, std::memory_order_release);
	};

	const auto frameHandle = tp.sched(GAIA_MOV(frameJob));
	tp.wait(frameHandle);
	tp.del(frameHandle);

	GAIA_FOR(64) {
		tp.update();
		std::this_thread::yield();
	}

	CHECK(frameDone.load(std::memory_order_acquire));
	CHECK(frameCtxOk.load(std::memory_order_acquire));
	CHECK_FALSE(backgroundDone.load(std::memory_order_acquire));
	CHECK_FALSE(queuedBackgroundRan.load(std::memory_order_acquire));

	releaseBackground.store(true, std::memory_order_release);
	tp.wait(backgroundHandle);
	tp.wait(queuedBackgroundHandle);

	CHECK(backgroundDone.load(std::memory_order_acquire));
	CHECK(queuedBackgroundRan.load(std::memory_order_acquire));
	CHECK(queuedBackgroundCtxOk.load(std::memory_order_acquire));

	tp.del(backgroundHandle);
	tp.del(queuedBackgroundHandle);
	tp.set_background_workers(0);
}

TEST_CASE("Multithreading - Background wait runs without background workers") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(1, 1);
	tp.set_background_workers(0);

	std::atomic_bool backgroundRan = false;

	mt::Job backgroundJob;
	backgroundJob.flags = mt::JobCreationFlags::ManualDelete;
	backgroundJob.func = [&]() {
		backgroundRan.store(true, std::memory_order_release);
	};

	const auto backgroundHandle = tp.sched_background(GAIA_MOV(backgroundJob));
	GAIA_FOR(16)
	tp.update();

	CHECK_FALSE(backgroundRan.load(std::memory_order_acquire));

	tp.wait(backgroundHandle);
	CHECK(backgroundRan.load(std::memory_order_acquire));
	tp.del(backgroundHandle);
}

TEST_CASE("Multithreading - done polls a background job without waiting") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);
	tp.set_background_workers(1);

	std::atomic_bool releaseBackground = false;
	// Plain memory the job writes: done() must make it visible to the main thread.
	uint32_t result = 0;

	mt::Job backgroundJob;
	backgroundJob.flags = mt::JobCreationFlags::ManualDelete;
	backgroundJob.func = [&]() {
		while (!releaseBackground.load(std::memory_order_acquire))
			std::this_thread::yield();
		result = 42;
	};

	const auto backgroundHandle = tp.sched_background(GAIA_MOV(backgroundJob));
	GAIA_FOR(16) {
		CHECK_FALSE(tp.done(backgroundHandle));
		tp.update();
	}

	releaseBackground.store(true, std::memory_order_release);
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	bool finished = false;
	while (!(finished = tp.done(backgroundHandle)) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();

	CHECK(finished);
	CHECK(result == 42);
	// A finished job stays done until it is deleted.
	CHECK(tp.done(backgroundHandle));

	tp.wait(backgroundHandle);
	tp.del(backgroundHandle);
	tp.set_background_workers(0);
}

TEST_CASE("Multithreading - ScheduleParallel") {
	auto& tp = mt::ThreadPool::get();

	constexpr uint32_t JobCount = 64;
	constexpr uint32_t ItemsPerJob = 5000;
	constexpr uint32_t N = JobCount * ItemsPerJob;

	cnt::darr<uint32_t> arr;
	arr.resize(N);
	GAIA_EACH(arr) arr[i] = 1;

	std::atomic_uint32_t sum1 = 0;

	auto work = [&]() {
		mt::JobParallel j;
		j.func = [&arr, &sum1](const mt::JobArgs& args) {
			sum1 += JobSystemFunc({arr.data() + args.idxStart, args.idxEnd - args.idxStart});
		};

		auto jobHandle = tp.sched_par(GAIA_MOV(j), N, ItemsPerJob);
		tp.wait(jobHandle);
		CHECK(sum1 == N);
	};

	SUBCASE("Max workers") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		work();
	}
	SUBCASE("0 workers") {
		tp.set_max_workers(0, 0);

		work();
	}
}

TEST_CASE("Multithreading - complete") {
	auto& tp = mt::ThreadPool::get();

	constexpr uint32_t Jobs = 15000;

	cnt::darr<mt::JobHandle> handles;
	cnt::darr<uint32_t> res;

	handles.resize(Jobs);
	res.resize(Jobs);

	std::atomic_uint32_t cnt = 0;

	auto work = [&]() {
		GAIA_EACH(res) res[i] = BadIndex;

		GAIA_FOR(Jobs) {
			mt::Job job;
			job.flags = mt::JobCreationFlags::ManualDelete;
			job.func = [&, i]() {
				res[i] = i;
				++cnt;
			};
			handles[i] = tp.add(GAIA_MOV(job));
		}

		tp.submit(std::span(handles.data(), handles.size()));

		GAIA_FOR(Jobs) {
			tp.wait(handles[i]);
			CHECK(res[i] == i);
			tp.del(handles[i]);
		}

		CHECK(cnt == Jobs);
	};

	SUBCASE("Max workers") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		work();
	}
	SUBCASE("0 workers") {
		tp.set_max_workers(0, 0);

		work();
	}
}

TEST_CASE("Multithreading - CompleteMany") {
	auto& tp = mt::ThreadPool::get();

	constexpr uint32_t Iters = 15000;

	auto work = [&]() {
		srand(0);
		uint32_t res = BadIndex;

		GAIA_FOR(Iters) {
			mt::Job job0{[&res, i]() {
				res = (i + 1);
			}};
			mt::Job job1{[&res, i]() {
				res *= (i + 1);
			}};
			mt::Job job2{[&res, i]() {
				res /= (i + 1); // we add +1 everywhere to avoid division by zero at i==0
			}};

			const mt::JobHandle jobHandle[] = {tp.add(GAIA_MOV(job0)), tp.add(GAIA_MOV(job1)), tp.add(GAIA_MOV(job2))};

			tp.dep(jobHandle[0], jobHandle[1]);
			tp.dep(jobHandle[1], jobHandle[2]);

			// 2, 0, 1 -> wrong sum
			// Submit jobs in random order to make sure this doesn't work just by accident
			const uint32_t startIdx0 = (uint32_t)rand() % 3;
			const uint32_t startIdx1 = (startIdx0 + 1) % 3;
			const uint32_t startIdx2 = (startIdx0 + 2) % 3;
			tp.submit(jobHandle[startIdx0]);
			tp.submit(jobHandle[startIdx1]);
			tp.submit(jobHandle[startIdx2]);

			tp.wait(jobHandle[2]);

			CHECK(res == (i + 1));
		}
	};

	SUBCASE("Max workers") {
		const auto threads = tp.hw_thread_cnt();
		tp.set_max_workers(threads, threads);

		work();
	}
	SUBCASE("0 workers") {
		tp.set_max_workers(0, 0);

		work();
	}
}

TEST_CASE("Multithreading - Reset reusable handles") {
	auto& tp = mt::ThreadPool::get();

	constexpr uint32_t Iters = 1024;

	std::atomic_uint32_t stage = 0;
	std::atomic_uint32_t firstCnt = 0;
	std::atomic_uint32_t secondCnt = 0;
	std::atomic_bool ordered = true;

	mt::Job job1;
	job1.flags = mt::JobCreationFlags::ManualDelete;
	job1.func = [&]() {
		firstCnt.fetch_add(1, std::memory_order_relaxed);
		stage.store(1, std::memory_order_release);
	};

	mt::Job job2;
	job2.flags = mt::JobCreationFlags::ManualDelete;
	job2.func = [&]() {
		if (stage.load(std::memory_order_acquire) != 1)
			ordered.store(false, std::memory_order_relaxed);
		secondCnt.fetch_add(1, std::memory_order_relaxed);
	};

	auto handle1 = tp.add(GAIA_MOV(job1));
	auto handle2 = tp.add(GAIA_MOV(job2));
	mt::JobHandle handles[] = {handle1, handle2};

	tp.dep(handle1, handle2);
	GAIA_FOR(Iters) {
		stage.store(0, std::memory_order_relaxed);

		tp.submit(handle2);
		tp.submit(handle1);
		tp.reset(std::span(handles, 2));

		CHECK(ordered.load(std::memory_order_relaxed));
		tp.dep_refresh(handle1, handle2);
	}

	// Final run leaves handles in Done state so they can be deleted.
	stage.store(0, std::memory_order_relaxed);
	tp.submit(handle2);
	tp.submit(handle1);
	tp.wait(handle2);

	CHECK(ordered.load(std::memory_order_relaxed));
	CHECK(firstCnt.load(std::memory_order_relaxed) == Iters + 1);
	CHECK(secondCnt.load(std::memory_order_relaxed) == Iters + 1);

	tp.del(handle1);
	tp.del(handle2);
}

TEST_CASE("Multithreading - Reset reusable handle with multiple dependents") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	mt::Job firstJob;
	firstJob.flags = mt::JobCreationFlags::ManualDelete;
	firstJob.func = [] {};

	mt::Job secondJobA;
	secondJobA.flags = mt::JobCreationFlags::ManualDelete;
	secondJobA.func = [] {};

	mt::Job secondJobB;
	secondJobB.flags = mt::JobCreationFlags::ManualDelete;
	secondJobB.func = [] {};

	const auto first = tp.add(GAIA_MOV(firstJob));
	const auto secondA = tp.add(GAIA_MOV(secondJobA));
	const auto secondB = tp.add(GAIA_MOV(secondJobB));
	mt::JobHandle handles[] = {first, secondA, secondB};

	tp.dep(first, secondA);
	tp.dep(first, secondB);

	constexpr uint32_t Iters = 1024;
	GAIA_FOR(Iters) {
		tp.submit(secondA);
		tp.submit(secondB);
		tp.submit(first);
		tp.reset(std::span(handles));
		tp.dep_refresh(first, secondA);
		tp.dep_refresh(first, secondB);
	}

	tp.submit(secondA);
	tp.submit(secondB);
	tp.submit(first);
	tp.wait(secondA);
	tp.wait(secondB);
	tp.wait(first);
	tp.del(first);
	tp.del(secondA);
	tp.del(secondB);
}

TEST_CASE("Multithreading - Schedule job with prerequisite") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	std::atomic_uint32_t stage = 0;
	std::atomic_bool ordered = true;

	mt::Job prerequisite;
	prerequisite.flags = mt::JobCreationFlags::ManualDelete;
	prerequisite.func = [&]() {
		stage.store(1, std::memory_order_release);
	};
	const auto prerequisiteHandle = tp.add(GAIA_MOV(prerequisite));

	mt::Job dependent;
	dependent.flags = mt::JobCreationFlags::ManualDelete;
	dependent.func = [&]() {
		if (stage.load(std::memory_order_acquire) != 1)
			ordered.store(false, std::memory_order_release);
	};
	const auto dependentHandle = tp.sched(GAIA_MOV(dependent), prerequisiteHandle);

	tp.submit(prerequisiteHandle);
	tp.wait(dependentHandle);
	tp.wait(prerequisiteHandle);

	CHECK(ordered.load(std::memory_order_acquire));
	tp.del(dependentHandle);
	tp.del(prerequisiteHandle);
}

TEST_CASE("Multithreading - Stale handle does not address reused slot") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(0, 0);

	mt::Job oldJob;
	oldJob.flags = mt::JobCreationFlags::ManualDelete;
	oldJob.func = [] {};
	const auto stale = tp.sched(GAIA_MOV(oldJob));
	tp.wait(stale);
	tp.del(stale);

	std::atomic_uint32_t calls = 0;
	mt::Job currentJob;
	currentJob.flags = mt::JobCreationFlags::ManualDelete;
	currentJob.func = [&]() {
		calls.fetch_add(1, std::memory_order_relaxed);
	};
	const auto current = tp.add(GAIA_MOV(currentJob));

	CHECK(stale.id() == current.id());
	CHECK(stale.gen() != current.gen());
	tp.submit(stale);
	tp.update();
	CHECK(calls.load(std::memory_order_relaxed) == 0);

	tp.submit(current);
	tp.wait(current);
	CHECK(calls.load(std::memory_order_relaxed) == 1);
	tp.del(current);
}

TEST_CASE("Multithreading - Delete clear job") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(0, 0);

	mt::Job job;
	job.flags = mt::JobCreationFlags::ManualDelete;
	const auto handle = tp.add(GAIA_MOV(job));
	tp.del(handle);
}

TEST_CASE("Multithreading - Transfer main thread") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	std::atomic_bool ran = false;
	std::thread newMain([&]() {
		tp.make_main_thread();

		mt::Job job{[&]() {
			ran.store(true, std::memory_order_release);
		}};
		const auto handle = tp.sched(GAIA_MOV(job));
		tp.wait(handle);
	});
	newMain.join();

	CHECK(ran.load(std::memory_order_acquire));
	tp.make_main_thread();
}

#if GAIA_SYSTEMS_ENABLED

struct SomeData1 {
	uint32_t val;
};
struct SomeData2 {
	uint32_t val;
};

TEST_CASE("Multithreading - Systems") {
	auto& tp = mt::ThreadPool::get();

	uint32_t data1 = 0;
	uint32_t data2 = 0;
	TestWorld twld;

	constexpr uint32_t Iters = 15000;

	{
		// 10k of SomeData1
		auto e = wld.add();
		wld.add<SomeData1>(e, {0});
		wld.copy_n(e, 9999);

		// 10k of SomeData1, SomeData2
		auto e2 = wld.add();
		wld.add<SomeData1>(e2, {0});
		wld.add<SomeData2>(e2, {0});
		wld.copy_n(e2, 9999);
	}

	auto sys1 = wld.system()
									.name("sys1")
									.all<SomeData1>()
									.all<SomeData2>() //
									.on_each([&](SomeData1, SomeData2) {
										++data1;
										++data2;
									});
	auto sys2 = wld.system()
									.name("sys2")
									.all<SomeData1>() //
									.on_each([&](SomeData1) {
										++data1;
									});

	auto handle1 = sys1.job_handle();
	auto handle2 = sys2.job_handle();

	tp.dep(handle1, handle2);
	GAIA_FOR(Iters - 1) {
		tp.submit(handle2);
		tp.submit(handle1);
		tp.wait(handle2);
		GAIA_ASSERT(data1 == 30000);
		GAIA_ASSERT(data2 == 10000);

		data1 = 0;
		data2 = 0;
		tp.reset_state(handle1);
		tp.reset_state(handle2);
		tp.dep_refresh(handle1, handle2);
	}
	{
		tp.submit(handle2);
		tp.submit(handle1);
		tp.wait(handle2);
		GAIA_ASSERT(data1 == 30000);
		GAIA_ASSERT(data2 == 10000);
	}
}

TEST_CASE("Multithreading - System_ move copy relocation and unsubmitted job_handle") {
	static_assert(std::is_copy_constructible_v<ecs::System_>);
	static_assert(std::is_copy_assignable_v<ecs::System_>);
	static_assert(std::is_move_constructible_v<ecs::System_>);
	static_assert(std::is_move_assignable_v<ecs::System_>);

	struct RelocTag {};
	struct Payload {
		uint32_t value = 0;
	};

	auto& tp = mt::ThreadPool::get();

	// Part 1: relocating systems via swap-erase, enable/disable swap, and chunk migration
	// after job_handle() has been acquired must not UAF `this` or double-delete jobHandle.
	{
		TestWorld twld;

		const auto target = wld.add();
		wld.add<Payload>(target, {1U});

		uint32_t ran1 = 0;
		uint32_t ran2 = 0;
		uint32_t ran3 = 0;
		uint32_t ran4 = 0;

		auto sys1 = wld.system().name("reloc1").all<Payload>().on_each([&](Payload) {
			++ran1;
		});
		auto sys2 = wld.system().name("reloc2").all<Payload>().on_each([&](Payload) {
			++ran2;
		});
		auto sys3 = wld.system().name("reloc3").all<Payload>().on_each([&](Payload) {
			++ran3;
		});
		auto sys4 = wld.system().name("reloc4").all<Payload>().on_each([&](Payload) {
			++ran4;
		});

		auto h2 = sys2.job_handle();
		auto h3 = sys3.job_handle();
		auto h4 = sys4.job_handle();

		// Swap-erase relocates sys4 into sys1's row inside the same chunk.
		wld.del(sys1.entity());
		// Disable/enable swaps rows inside the chunk via swap_chunk_entities().
		wld.enable(sys3.entity(), false);
		wld.enable(sys3.entity(), true);
		// Adding a tag moves sys2 across chunks via move_foreign_entity_data().
		wld.add<RelocTag>(sys2.entity());

		// Copying a system entity leaves the copy with JobNull so destroying it does not free h2.
		const auto sys2Copy = wld.copy(sys2.entity());
		wld.del(sys2Copy);

		tp.dep(h2, h3);
		tp.dep(h3, h4);
		tp.submit(h4);
		tp.submit(h3);
		tp.submit(h2);
		tp.wait(h4);

		CHECK(ran1 == 0U);
		CHECK(ran2 == 1U);
		CHECK(ran3 == 1U);
		CHECK(ran4 == 1U);
	}

	// Part 2: direct System_ copy/move semantics leave the stable SystemRegistry jobHandle intact.
	{
		TestWorld twld;
		const auto target = wld.add();
		wld.add<Payload>(target, {1U});

		uint32_t directRuns = 0;
		auto sys = wld.system().all<Payload>().on_each([&](Payload) {
			++directRuns;
		});
		const auto handle = sys.job_handle();

		ecs::System_& liveSys = wld.acc_mut(sys.entity()).smut<ecs::System_>();
		{
			ecs::System_ copied(liveSys);
			CHECK(copied.entity == ecs::EntityBad);
			CHECK(copied.runtimeHandle == ecs::EntityBad);
			ecs::System_ assigned;
			assigned = liveSys;
			CHECK(assigned.entity == ecs::EntityBad);
			CHECK(assigned.runtimeHandle == ecs::EntityBad);
			// Intentional self-assignment coverage.
			ecs::System_& selfRef = assigned;
			assigned = selfRef;
		}
		CHECK(liveSys.entity == sys.entity());
		CHECK(wld.systems().data(sys.entity()).jobHandle == handle);

		tp.submit(handle);
		tp.wait(handle);
		CHECK(directRuns == 1U);
	}

	// Part 3: job_handle() acquired and never submitted (or reset via reset_state) tears down cleanly
	// in both explicit wld.del() and World::~World() -> systems_done() / ~System_().
	{
		TestWorld twld;
		const auto target = wld.add();
		wld.add<Payload>(target, {1U});

		uint32_t resetRuns = 0;
		auto sysUnsubDel = wld.system().all<Payload>().on_each([](Payload) {});
		auto sysUnsubTeardown = wld.system().all<Payload>().on_each([](Payload) {});
		auto sysReset = wld.system().all<Payload>().on_each([&](Payload) {
			++resetRuns;
		});

		(void)sysUnsubDel.job_handle();
		(void)sysUnsubTeardown.job_handle();
		const auto hReset = sysReset.job_handle();

		tp.submit(hReset);
		tp.wait(hReset);
		CHECK(resetRuns == 1U);
		tp.reset_state(hReset);

		wld.del(sysUnsubDel.entity());
		// sysUnsubTeardown and sysReset stay alive until twld teardown (systems_done + chunk dtor).
	}

	// Part 4: teardown waits for an in-flight job_handle() on a disabled system before m_systems.teardown().
	{
		tp.set_max_workers(2, 2);
		std::atomic_bool started{false};
		std::atomic_bool release{false};
		std::atomic_uint32_t completed{0};
		std::thread releaser;

		{
			TestWorld twld;
			const auto target = wld.add();
			wld.add<Payload>(target, {7U});

			auto sys = wld.system().all<Payload>().on_each([&](Payload) {
				started.store(true, std::memory_order_release);
				while (!release.load(std::memory_order_acquire))
					std::this_thread::yield();
				completed.fetch_add(1, std::memory_order_release);
			});

			const auto handle = sys.job_handle();
			wld.enable(sys.entity(), false);
			tp.submit(handle);

			while (!started.load(std::memory_order_acquire))
				std::this_thread::yield();

			// Release the worker shortly after ~World() enters teardown()/systems_done().
			releaser = std::thread([&]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
				release.store(true, std::memory_order_release);
			});
		}

		if (releaser.joinable())
			releaser.join();
		CHECK(completed.load(std::memory_order_acquire) == 1U);
	}
}

#endif

TEST_CASE("Multithreading - Reset handles missing TLS worker context") {
	auto& tp = mt::ThreadPool::get();

	// Keep this deterministic regardless of previous tests.
	tp.set_max_workers(2, 2);
	CHECK(tp.workers() == 1);

	// Simulate shutdown from a thread that has no TLS worker context bound.
	mt::detail::tl_workerCtx = {};

	// set_max_workers() calls reset() internally when counts change, which used to dereference null TLS context.
	tp.set_max_workers(1, 1);
	CHECK(tp.workers() == 0);
}

TEST_CASE("Multithreading - Update auto-delete job") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(0, 0);
	CHECK(tp.workers() == 0);

	std::atomic_uint32_t executed = 0;

	// update() drives main_thread_tick() and must not double-delete auto jobs.
	constexpr uint32_t Iters = 1024;
	GAIA_FOR(Iters) {
		mt::Job job;
		job.func = [&]() {
			executed.fetch_add(1, std::memory_order_relaxed);
		};

		const auto handle = tp.add(GAIA_MOV(job));
		tp.submit(handle);
		tp.update();
	}

	CHECK(executed.load(std::memory_order_relaxed) == Iters);
}

TEST_CASE("Multithreading - Update auto-delete with workers") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);
	CHECK(tp.workers() == 1);

	constexpr uint32_t Jobs = 2048;
	std::atomic_uint32_t executed = 0;

	cnt::darr<mt::JobHandle> handles;
	handles.resize(Jobs);

	GAIA_FOR(Jobs) {
		mt::Job job;
		job.func = [&]() {
			executed.fetch_add(1, std::memory_order_relaxed);
		};
		handles[i] = tp.add(GAIA_MOV(job));
	}

	mt::Job sync;
	sync.flags = mt::JobCreationFlags::ManualDelete;
	const auto syncHandle = tp.add(GAIA_MOV(sync));
	tp.dep(std::span(handles.data(), handles.size()), syncHandle);

	tp.submit(syncHandle);
	tp.submit(std::span(handles.data(), handles.size()));

	// Keep ticking from the main thread while worker threads are active.
	// This exercises the same path that previously double-deleted auto jobs.
	while (executed.load(std::memory_order_relaxed) < Jobs) {
		tp.update();
	}

	tp.wait(syncHandle);
	tp.del(syncHandle);
	CHECK(executed.load(std::memory_order_relaxed) == Jobs);
}

namespace {
	//! State shared with the ThreadPool test hook used by the job completion ordering test.
	struct FinalizeStall {
		inline static mt::JobHandle sync = mt::JobNull;
		inline static std::thread::id mainThread{};
		inline static std::atomic_bool claimed{false};
		inline static std::atomic_bool waitReturned{false};
		inline static std::atomic_bool sawEarlyReturn{false};
		inline static std::atomic_bool done{false};

		//! Stalls the first child finishing on a worker thread right before it publishes Done,
		//! then records whether the main thread already returned from waiting on the sync job.
		static void hook(mt::JobHandle jobHandle) {
			if (jobHandle == sync || std::this_thread::get_id() == mainThread)
				return;
			if (claimed.exchange(true))
				return;

			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			sawEarlyReturn = waitReturned.load();
			done = true;
		}
	};
} // namespace

TEST_CASE("Multithreading - A job is done before its dependents can complete") {
	// Mirrors a parallel ECS system: children feed one sync job, and the caller deletes every child as soon
	// as the sync job is done. A child used to signal the sync job before publishing its own Done state, so
	// the sync job could complete while a child was still finishing. The caller then deleted a running job.
	auto& tp = mt::ThreadPool::get();
	const auto threads = tp.hw_thread_cnt();
	tp.set_max_workers(threads, threads);
	// The stalled child must run on a worker thread
	CHECK(tp.workers() > 0);
	if (tp.workers() == 0)
		return;

	constexpr uint32_t Children = 16;
	mt::JobHandle handles[Children + 1];
	for (uint32_t i = 0; i < Children; ++i) {
		mt::Job job;
		job.flags = mt::JobCreationFlags::ManualDelete;
		job.func = []() {};
		handles[i] = tp.add(GAIA_MOV(job));
	}
	mt::Job sync;
	sync.flags = mt::JobCreationFlags::ManualDelete;
	handles[Children] = tp.add(GAIA_MOV(sync));
	tp.dep(std::span(handles, Children), handles[Children]);

	FinalizeStall::sync = handles[Children];
	FinalizeStall::mainThread = std::this_thread::get_id();
	mt::ThreadPool::s_testBeforeFinalize = &FinalizeStall::hook;

	tp.submit(std::span(handles, Children + 1));
	// wait() lets the main thread run children too, and it could run all of them before any worker does.
	// Only start waiting once a worker is stalled right before publishing a child's Done state.
	while (!FinalizeStall::claimed)
		std::this_thread::yield();
	tp.wait(handles[Children]);
	FinalizeStall::waitReturned = true;
	while (!FinalizeStall::done)
		std::this_thread::yield();

	mt::ThreadPool::s_testBeforeFinalize = nullptr;
	CHECK(FinalizeStall::claimed);
	CHECK_FALSE(FinalizeStall::sawEarlyReturn);

	for (auto handle: handles)
		tp.del(handle);
}

TEST_CASE("Multithreading - Handle reuse mixed delete modes") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);
	CHECK(tp.workers() == 1);

	std::atomic_uint32_t autoCnt = 0;
	std::atomic_uint32_t manualCnt = 0;

	constexpr uint32_t Iters = 4096;
	GAIA_FOR(Iters) {
		mt::Job autoJob;
		autoJob.func = [&]() {
			autoCnt.fetch_add(1, std::memory_order_relaxed);
		};

		mt::Job manualJob;
		manualJob.flags = mt::JobCreationFlags::ManualDelete;
		manualJob.func = [&]() {
			manualCnt.fetch_add(1, std::memory_order_relaxed);
		};

		const auto autoHandle = tp.add(GAIA_MOV(autoJob));
		const auto manualHandle = tp.add(GAIA_MOV(manualJob));

		tp.submit(autoHandle);
		tp.submit(manualHandle);
		tp.wait(manualHandle);
		tp.del(manualHandle);

		if ((i & 7) == 0)
			tp.update();
	}

	// Drain any remaining auto jobs.
	while (autoCnt.load(std::memory_order_relaxed) < Iters)
		tp.update();

	CHECK(autoCnt.load(std::memory_order_relaxed) == Iters);
	CHECK(manualCnt.load(std::memory_order_relaxed) == Iters);
}

#if GAIA_ASSERT_ENABLED && GAIA_ECS_TEST_HOOKS
// Query::each() always takes the per-World structural lock. Two threads calling
// each() on one World, even for disjoint pre-warmed queries, overlap that lock.
// TEST_HOOKS counts instead of aborting so the suite can assert the detector.
TEST_CASE("ECS - World lock detects concurrent multi-thread use") {
	TestWorld twld;
	const auto before = wld.test_lock_violations();

	ecs::lock(wld);
	ecs::lock(wld);
	ecs::unlock(wld);
	ecs::unlock(wld);
	CHECK(wld.test_lock_violations() == before);

	std::atomic<bool> entered{false};
	std::atomic<bool> release{false};

	std::thread holder([&] {
		ecs::lock(wld);
		entered.store(true, std::memory_order_release);
		while (!release.load(std::memory_order_acquire)) {
		}
		ecs::unlock(wld);
	});

	while (!entered.load(std::memory_order_acquire)) {
	}
	ecs::lock(wld);
	ecs::unlock(wld);

	release.store(true, std::memory_order_release);
	holder.join();

	CHECK(wld.test_lock_violations() > before);
}
#endif

//! Two external scheduler jobs can own the same local slot without sharing deferred queues.
struct ConcurrentQuerySched {
	ecs::SchedTaskDesc tasks[2]{};
	ecs::SchedParDesc desc[2]{};
	static ecs::SchedToken add_task(void* ctx, const ecs::SchedTaskDesc* d) {
		auto& self = *(ConcurrentQuerySched*)ctx;
		const auto idx = self.count++;
		self.tasks[idx] = *d;
		ecs::SchedToken token{};
		token.value[0] = idx + 1;
		return token;
	}
	std::thread threads[2];
	uint32_t count = 0;
	static ecs::SchedToken add(void* ctx, const ecs::SchedParDesc* d) {
		auto& self = *(ConcurrentQuerySched*)ctx;
		const auto idx = self.count++;
		self.desc[idx] = *d;
		ecs::SchedToken token{};
		token.value[0] = idx + 1;
		return token;
	}
	static void submit(void* ctx, ecs::SchedToken token) {
		auto& self = *(ConcurrentQuerySched*)ctx;
		const auto idx = token.value[0] - 1;
		self.threads[idx] = std::thread([&self, idx] {
			if (self.tasks[idx].invoke != nullptr) {
				auto& d = self.tasks[idx];
				d.invoke(d.pCtx);
				return;
			}
			auto& d = self.desc[idx];
			GAIA_FOR(d.itemCount) d.invoke(d.pCtx, i, i + 1);
		});
	}
	static void wait(void* ctx, ecs::SchedToken token) {
		auto& thread = ((ConcurrentQuerySched*)ctx)->threads[token.value[0] - 1];
		if (thread.joinable())
			thread.join();
	}
	static void del(void*, ecs::SchedToken) {}
	ecs::Sched sched() {
		ecs::Sched s{};
		s.pCtx = this;
		s.add = add_task;
		s.add_par = add;
		s.submit = submit;
		s.wait = wait;
		s.del = del;
		return s;
	}
};

#if GAIA_OBSERVERS_ENABLED
TEST_CASE("ECS - Unscoped sibling OnSet waits for gated writes to join") {
	ecs::QueryExecType mode = ecs::QueryExecType::Default;
	SUBCASE("default") {}
	SUBCASE("parallel") {
		mode = ecs::QueryExecType::Parallel;
	}
	ecs::World world;
	ConcurrentQuerySched scheduler;
	world.set_sched(scheduler.sched());
	const auto entity = world.add();
	world.add<Position>(entity, {0, 0, 0});
	world.add<Acceleration>(entity, {0, 0, 0});
	auto qa = world.query().all<Position&>();
	auto qb = world.query().all<Acceleration&>();
	uint32_t notifications = 0;
	float observedY = -1;
	world.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](const Position&) {
		++notifications;
		observedY = world.get<Acceleration>(entity).x;
	});
	std::atomic_bool enteredB{false};
	std::atomic_bool releaseB{false};
	auto ja = qa.job(
			[&](Position& value) {
				while (!enteredB.load())
					std::this_thread::yield();
				value.x = 1;
			},
			mode);
	auto jb = qb.job(
			[&](Acceleration& value) {
				enteredB.store(true);
				while (!releaseB.load())
					std::this_thread::yield();
				value.x = 2;
			},
			mode);
	CHECK(ja.valid());
	CHECK(jb.valid());
	if (!ja.valid() || !jb.valid())
		return;
	ja.submit();
	jb.submit();
	ja.wait();
	// B cannot write until this check completes, so even the RED observer read is race-free.
	CHECK(notifications == 0);
	// Always release B after a failed CHECK, before joining or destroying either job.
	releaseB.store(true);
	jb.wait();
	CHECK(notifications == 1);
	CHECK(observedY == 2);
	CHECK(world.get<Position>(entity).x == 1);
	CHECK(world.get<Acceleration>(entity).x == 2);
}
#endif

TEST_CASE("ECS - Prepared jobs own deterministic command buffers") {
	ecs::World world;
	(void)world.add<ExternalExecProbeComp>();
	const auto a = world.add();
	world.add<Position>(a, {0, 0, 0});
	const auto b = world.add();
	world.add<Acceleration>(b, {0, 0, 0});
	auto qa = world.query().all<Position>();
	auto qb = world.query().all<Acceleration>();
	for (uint32_t repeat = 0; repeat < 8; ++repeat) {
		ConcurrentQuerySched scheduler;
		world.set_sched(scheduler.sched());
		ecs::CommandBufferST* buffers[2]{};
		std::atomic_uint32_t entered{0};
		auto record = [&](ecs::Iter& it, uint32_t index) {
			buffers[index] = &it.cmd_buffer_st();
			entered.fetch_add(1);
			while (entered.load() != 2)
				std::this_thread::yield();
			// Avoid racing the old shared buffer while establishing the regression.
			if (buffers[0] == buffers[1])
				return;
			buffers[index]->add<ExternalExecProbeComp>(a, {index + 1});
		};
		ecs::QueryJobScope batch(world);
		auto ja = qa.job([&](ecs::Iter& it) {
			record(it, 0);
		});
		auto jb = qb.job([&](ecs::Iter& it) {
			record(it, 1);
		});
		ja.submit();
		jb.submit();
		jb.wait();
		ja.wait();
		CHECK(buffers[0] != buffers[1]);
		CHECK(batch.finish());
		CHECK(world.has<ExternalExecProbeComp>(a));
		if (world.has<ExternalExecProbeComp>(a)) {
			CHECK(world.get<ExternalExecProbeComp>(a).value == 2);
			world.del<ExternalExecProbeComp>(a);
		}
	}
}

TEST_CASE("ECS - Prepared commands wait for structural protection") {
	ecs::World world;
	(void)world.add<ExternalExecProbeComp>();
	const auto entity = world.add();
	world.add<Position>(entity, {0, 0, 0});
	auto query = world.query().all<Position>();
	auto blockerQuery = world.query().all<Position>();
	auto job = query.job([&](ecs::Iter& it) {
		it.cmd_buffer_st().add<ExternalExecProbeComp>(entity, {9});
	});
	auto blocker = blockerQuery.job([](const Position&) {});
	job.submit();
	job.wait();
	CHECK_FALSE(world.has<ExternalExecProbeComp>(entity));
	blocker.del();
	CHECK(world.has<ExternalExecProbeComp>(entity));
	if (world.has<ExternalExecProbeComp>(entity))
		CHECK(world.get<ExternalExecProbeComp>(entity).value == 9);
}

TEST_CASE("ECS - Prepared query jobs overlap and reuse cleared effects") {
	bool sharedChunk = false;
	SUBCASE("separate chunks") {}
	SUBCASE("disjoint components in one chunk") {
		sharedChunk = true;
	}
	ecs::World world;
	const auto a = world.add();
	world.add<Position>(a, {0, 0, 0});
	const auto b = sharedChunk ? a : world.add();
	world.add<Acceleration>(b, {0, 0, 0});
	auto qa = world.query().all<Position&>();
	auto qb = world.query().all<Acceleration&>();
	uint32_t notifications = 0;
#if GAIA_OBSERVERS_ENABLED
	world.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](const Position&) {
		++notifications;
	});
	world.observer().event(ecs::ObserverEvent::OnSet).all<Acceleration>().on_each([&](const Acceleration&) {
		++notifications;
	});
#endif
	GAIA_FOR(20) {
		ConcurrentQuerySched scheduler;
		const auto mode = (i & 1) == 0 ? ecs::QueryExecType::Default : ecs::QueryExecType::Parallel;
		world.set_sched(scheduler.sched());
		std::atomic_uint32_t entered{0};
		auto barrier = [&] {
			entered.fetch_add(1);
			while (entered.load() != 2)
				std::this_thread::yield();
		};
		ecs::QueryJobScope batch(world);
		auto ja = qa.job(
				[&](Position& value) {
					barrier();
					++value.x;
				},
				mode);
		auto jb = qb.job(
				[&](ecs::Iter& it) {
					barrier();
					auto values = it.view_mut<Acceleration>();
					for (uint32_t row = 0; row < it.entity_rows().size(); ++row)
						++values[row].x;
				},
				mode);
		CHECK(ja.valid());
		CHECK(jb.valid());
		if (!ja.valid() || !jb.valid())
			return;
		ja.submit();
		jb.submit();
		ja.wait();
		jb.wait();
		CHECK(notifications == (GAIA_OBSERVERS_ENABLED ? i * 2 : 0));
		CHECK(batch.finish());
#if GAIA_OBSERVERS_ENABLED
		CHECK(notifications == (i + 1) * 2);
#endif
	}
	CHECK(world.get<Position>(a).x == 20);
	CHECK(world.get<Acceleration>(b).x == 20);
}

TEST_CASE("ECS - Cancelling an unsubmitted prepared job releases retained effects") {
	ecs::World world;
	ConcurrentQuerySched scheduler;
	world.set_sched(scheduler.sched());
	const auto a = world.add();
	world.add<Position>(a, {1, 0, 0});
	const auto b = world.add();
	world.add<Acceleration>(b, {1, 0, 0});
	auto qa = world.query().all<Position&>();
	auto qb = world.query().all<Acceleration&>();
	uint32_t notifications = 0;
#if GAIA_OBSERVERS_ENABLED
	world.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](const Position&) {
		++notifications;
	});
#endif
	ecs::QueryJobScope batch(world);
	bool cancelledRan = false;
	auto ja = qa.job(
			[](Position& value) {
				value.x = 2;
			},
			ecs::QueryExecType::Parallel);
	auto jb = qb.job(
			[&](Acceleration&) {
				cancelledRan = true;
			},
			ecs::QueryExecType::Parallel);
	CHECK(ja.valid());
	CHECK(jb.valid());
	ja.submit();
	ja.wait();
	CHECK(notifications == 0);
	CHECK_FALSE(batch.finish());
	jb.del();
	CHECK(notifications == 0);
	CHECK(batch.finish());
	CHECK_FALSE(cancelledRan);
#if GAIA_OBSERVERS_ENABLED
	CHECK(notifications == 1);
#endif
	// Cancellation must release the structural lock as well as the retained queues.
	world.add<Acceleration>(a, {3, 0, 0});
	CHECK(world.get<Position>(a).x == 2);
	CHECK(world.get<Acceleration>(a).x == 3);
	CHECK(world.get<Acceleration>(b).x == 1);
}

TEST_CASE("ECS - Concurrent query jobs own deferred effects until their batch finishes") {
	ecs::World world;
	ConcurrentQuerySched scheduler;
	world.set_sched(scheduler.sched());
	constexpr uint32_t Count = 2000;
	GAIA_FOR(Count) {
		if (i < Count / 2) {
			auto a = world.add();
			world.add<Position>(a, {float(i), 0, 0});
		}
		auto b = world.add();
		world.add<Acceleration>(b, {float(i), 0, 0});
	}
	auto qa = world.query().all<Position&>();
	auto qb = world.query().all<Acceleration&>();
	const auto sortPos = [](const ecs::World&, const void* a, const void* b) {
		return (((const Position*)a)->x > ((const Position*)b)->x) ? 1 : -1;
	};
	const auto sortAcc = [](const ecs::World&, const void* a, const void* b) {
		return (((const Acceleration*)a)->x > ((const Acceleration*)b)->x) ? 1 : -1;
	};
	auto sortedA = world.query().all<Position>().sort_by<Position>(sortPos);
	auto sortedB = world.query().all<Acceleration>().sort_by<Acceleration>(sortAcc);
	sortedA.each([](const Position&) {});
	sortedB.each([](const Acceleration&) {});
	uint32_t notifications = 0;
#if GAIA_OBSERVERS_ENABLED
	const auto caller = std::this_thread::get_id();
	world.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](const Position&) {
		CHECK(std::this_thread::get_id() == caller);
		// The first prepared query delivers before the second even when waits are reversed.
		CHECK(notifications < Count / 2);
		++notifications;
	});
	world.observer().event(ecs::ObserverEvent::OnSet).all<Acceleration>().on_each([&](const Acceleration&) {
		CHECK(std::this_thread::get_id() == caller);
		CHECK(notifications >= Count / 2);
		++notifications;
	});
#endif
	bool staggered = true;
	bool reverseWait = false;
	SUBCASE("Sibling cleanup while another callback is running") {}
	SUBCASE("Overlapping deferred writes") {
		staggered = false;
	}
	SUBCASE("Reverse completion order") {
		staggered = false;
		reverseWait = true;
	}
	std::atomic_uint32_t entered{0};
	std::atomic_bool releaseB{!staggered};
	bool firstA = true, firstB = true;
	ecs::QueryJobScope batch(world);
	auto ja = qa.job(
			[&](Position& p) {
				if (firstA) {
					firstA = false;
					entered.fetch_add(1);
					while (entered.load() != 2)
						std::this_thread::yield();
				}
				p.x = -p.x;
			},
			ecs::QueryExecType::Parallel);
	auto jb = qb.job(
			[&](ecs::Iter& it) {
				if (firstB) {
					firstB = false;
					entered.fetch_add(1);
					while (entered.load() != 2)
						std::this_thread::yield();
				}
				auto values = it.view_mut<Acceleration>(0);
				GAIA_FOR(it.size()) values[i].x = -values[i].x;
				// Hold the final batch alive while the coordinator cleans up its sibling.
				if (it.entity_rows().size() != 0)
					while (!releaseB.load())
						std::this_thread::yield();
			},
			ecs::QueryExecType::Parallel);
	ja.submit();
	jb.submit();
	if (reverseWait)
		jb.wait();
	ja.wait();
	if (staggered)
		CHECK(notifications == 0);
	releaseB.store(true);
	jb.wait();
	CHECK(notifications == 0);
	CHECK(batch.finish());
#if GAIA_OBSERVERS_ENABLED
	CHECK(notifications == Count + Count / 2);
#endif
	float prev = -float(Count);
	uint32_t rows = 0;
	sortedA.each([&](const Position& p) {
		CHECK(p.x >= prev);
		prev = p.x;
		++rows;
	});
	CHECK(rows == Count / 2);
	prev = -float(Count);
	rows = 0;
	sortedB.each([&](const Acceleration& p) {
		CHECK(p.x >= prev);
		prev = p.x;
		++rows;
	});
	CHECK(rows == Count);
}

#include "test_query_job_batch_owned.inl"
#include "test_query_job_bindings.inl"
#include "test_query_jobs_refactor.inl"
#include "test_system_job_batch.inl"

//! Job capture that counts its own destruction. A moved-from instance does not count, so the counter tells how
//! many captures were actually destroyed.
struct JobCaptureProbe {
	std::atomic_uint32_t* pDtors = nullptr;

	explicit JobCaptureProbe(std::atomic_uint32_t& dtors): pDtors(&dtors) {}
	JobCaptureProbe(JobCaptureProbe&& other) noexcept: pDtors(other.pDtors) {
		other.pDtors = nullptr;
	}
	JobCaptureProbe(const JobCaptureProbe&) = delete;
	JobCaptureProbe& operator=(const JobCaptureProbe&) = delete;
	JobCaptureProbe& operator=(JobCaptureProbe&&) = delete;
	~JobCaptureProbe() {
		if (pDtors != nullptr)
			pDtors->fetch_add(1, std::memory_order_relaxed);
	}
};

//! Payload that pushes a job callable past the inline storage.
struct JobLargeCapture {
	uint8_t bytes[64]{};
};

//! Job capture whose destructor deletes another job.
struct JobDeletingCapture {
	mt::JobHandle other = mt::JobNull;

	explicit JobDeletingCapture(mt::JobHandle handle): other(handle) {}
	JobDeletingCapture(JobDeletingCapture&& rhs) noexcept: other(rhs.other) {
		rhs.other = mt::JobNull;
	}
	JobDeletingCapture(const JobDeletingCapture&) = delete;
	JobDeletingCapture& operator=(const JobDeletingCapture&) = delete;
	JobDeletingCapture& operator=(JobDeletingCapture&&) = delete;
	~JobDeletingCapture() {
		if (other != mt::JobNull)
			mt::ThreadPool::get().del(other);
	}
};

TEST_CASE("Multithreading - Job callables store small callables inline") {
	std::atomic_uint32_t dtors = 0;
	uint32_t calls = 0;

	auto small = [&calls]() {
		++calls;
	};
	auto large = [probe = JobCaptureProbe(dtors), payload = JobLargeCapture{}, &calls]() {
		calls += 1U + (uint32_t)payload.bytes[0];
	};
	static_assert(mt::JobFunc::stores_inline<decltype(small)>());
	static_assert(!mt::JobFunc::stores_inline<decltype(large)>());

	mt::JobFunc smallFunc = small;
	smallFunc();
	CHECK(calls == 1);

	{
		mt::JobFunc largeFunc = GAIA_MOV(large);
		mt::JobFunc moved = GAIA_MOV(largeFunc);
		CHECK_FALSE((bool)largeFunc);
		CHECK((bool)moved);
		moved();
		CHECK(calls == 2);
		CHECK(dtors.load(std::memory_order_relaxed) == 0);

		moved.reset();
		CHECK_FALSE((bool)moved);
		CHECK(dtors.load(std::memory_order_relaxed) == 1);
	}
	CHECK(dtors.load(std::memory_order_relaxed) == 1);

	mt::JobArgsFunc argsFunc = [&calls](const mt::JobArgs& args) {
		calls += args.idxEnd - args.idxStart;
	};
	argsFunc(mt::JobArgs{3, 8});
	CHECK(calls == 7);

	// finish() ends the callable's lifetime. Heap storage stays, and can still be moved, until reset() releases it.
	{
		std::atomic_uint32_t finished = 0;
		mt::JobFunc heapFunc = [probe = JobCaptureProbe(finished), payload = JobLargeCapture{}]() {
			(void)payload;
		};
		heapFunc.finish();
		CHECK(finished.load(std::memory_order_relaxed) == 1);
		CHECK((bool)heapFunc);

		mt::JobFunc moved = GAIA_MOV(heapFunc);
		CHECK_FALSE((bool)heapFunc);
		CHECK((bool)moved);
		moved.reset();
		CHECK_FALSE((bool)moved);
		CHECK(finished.load(std::memory_order_relaxed) == 1);

		mt::JobFunc inlineFunc = [probe = JobCaptureProbe(finished)]() {};
		inlineFunc.finish();
		CHECK(finished.load(std::memory_order_relaxed) == 2);
		CHECK_FALSE((bool)inlineFunc);
	}
}

TEST_CASE("Multithreading - Auto-deleted job destroys its captures before it is done") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	for (uint32_t storage = 0; storage < 2; ++storage) {
		CAPTURE(storage);

		std::atomic_uint32_t dtors = 0;
		std::atomic_uint32_t ran = 0;
		std::atomic_uint32_t dtorsSeenByDependent = UINT32_MAX;

		mt::Job job;
		if (storage == 0) {
			auto func = [probe = JobCaptureProbe(dtors), &ran]() {
				ran.fetch_add(1, std::memory_order_relaxed);
			};
			static_assert(mt::JobFunc::stores_inline<decltype(func)>());
			job.func = GAIA_MOV(func);
		} else {
			auto func = [probe = JobCaptureProbe(dtors), payload = JobLargeCapture{}, &ran]() {
				ran.fetch_add(1U + (uint32_t)payload.bytes[0], std::memory_order_relaxed);
			};
			static_assert(!mt::JobFunc::stores_inline<decltype(func)>());
			job.func = GAIA_MOV(func);
		}

		// The dependent runs only after the auto-deleted job is done, so it must already see the captures destroyed.
		mt::Job dependent;
		dependent.flags = mt::JobCreationFlags::ManualDelete;
		dependent.func = [&]() {
			dtorsSeenByDependent.store(dtors.load(std::memory_order_relaxed), std::memory_order_relaxed);
		};

		const auto handle = tp.add(GAIA_MOV(job));
		const auto dependentHandle = tp.add(GAIA_MOV(dependent));
		tp.dep(handle, dependentHandle);
		tp.submit(dependentHandle);
		tp.submit(handle);
		tp.wait(dependentHandle);

		CHECK(ran.load(std::memory_order_relaxed) == 1);
		CHECK(dtorsSeenByDependent.load(std::memory_order_relaxed) == 1);
		CHECK(dtors.load(std::memory_order_relaxed) == 1);
		tp.del(dependentHandle);
	}
}

TEST_CASE("Multithreading - ManualDelete job keeps its callable until deleted") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	std::atomic_uint32_t dtors = 0;
	std::atomic_uint32_t runs = 0;

	mt::Job job;
	job.flags = mt::JobCreationFlags::ManualDelete;
	job.func = [probe = JobCaptureProbe(dtors), &runs]() {
		runs.fetch_add(1, std::memory_order_relaxed);
	};

	const auto handle = tp.add(GAIA_MOV(job));
	tp.submit(handle);
	tp.wait(handle);
	CHECK(runs.load(std::memory_order_relaxed) == 1);
	CHECK(dtors.load(std::memory_order_relaxed) == 0);

	// A reset job runs its callable again.
	tp.reset(handle);
	tp.submit(handle);
	tp.wait(handle);
	CHECK(runs.load(std::memory_order_relaxed) == 2);
	CHECK(dtors.load(std::memory_order_relaxed) == 0);

	tp.del(handle);
	CHECK(dtors.load(std::memory_order_relaxed) == 1);
}

TEST_CASE("Multithreading - Deleting a job that never ran destroys its callable") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	for (uint32_t manual = 0; manual < 2; ++manual) {
		CAPTURE(manual);

		std::atomic_uint32_t dtors = 0;
		bool ran = false;

		mt::Job job;
		if (manual != 0)
			job.flags = mt::JobCreationFlags::ManualDelete;
		job.func = [probe = JobCaptureProbe(dtors), &ran]() {
			ran = true;
		};

		const auto handle = tp.add(GAIA_MOV(job));
		CHECK(dtors.load(std::memory_order_relaxed) == 0);
		tp.del(handle);
		CHECK(dtors.load(std::memory_order_relaxed) == 1);
		CHECK_FALSE(ran);
	}
}

TEST_CASE("Multithreading - Job callable destructor may use the thread pool") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);

	std::atomic_uint32_t otherDtors = 0;
	mt::Job other;
	other.func = [probe = JobCaptureProbe(otherDtors)]() {};
	const auto otherHandle = tp.add(GAIA_MOV(other));

	// Deleting the job destroys its callable, whose destructor deletes the other job. That must not deadlock on
	// the lock that serializes job allocation.
	mt::Job job;
	job.flags = mt::JobCreationFlags::ManualDelete;
	job.func = [capture = JobDeletingCapture(otherHandle)]() {};
	const auto handle = tp.add(GAIA_MOV(job));
	tp.submit(handle);
	tp.wait(handle);
	CHECK(otherDtors.load(std::memory_order_relaxed) == 0);

	tp.del(handle);
	CHECK(otherDtors.load(std::memory_order_relaxed) == 1);
}

TEST_CASE("Multithreading - Parallel job callbacks are destroyed before the job is done") {
	auto& tp = mt::ThreadPool::get();
	const auto threads = tp.hw_thread_cnt();
	tp.set_max_workers(threads, threads);

	struct Case {
		uint32_t items;
		uint32_t groupSize;
	};
	// One group job, then many.
	const Case cases[] = {{1, 0}, {4096, 16}};
	for (const auto& c: cases) {
		CAPTURE(c.items);

		std::atomic_uint32_t dtors = 0;
		std::atomic_uint32_t items = 0;

		mt::JobParallel job;
		job.func = [probe = JobCaptureProbe(dtors), &items](const mt::JobArgs& args) {
			items.fetch_add(args.idxEnd - args.idxStart, std::memory_order_relaxed);
		};

		const auto handle = tp.sched_par(GAIA_MOV(job), c.items, c.groupSize);
		tp.wait(handle);

		CHECK(items.load(std::memory_order_relaxed) == c.items);
		CHECK(dtors.load(std::memory_order_relaxed) == 1);
	}
}

TEST_CASE("Multithreading - Jobs leave no SmallBlockAllocator allocations behind") {
	auto& tp = mt::ThreadPool::get();
	const auto threads = tp.hw_thread_cnt();
	tp.set_max_workers(threads, threads);

	auto& alloc = mem::SmallBlockAllocator::get();
	alloc.flush(true);
	const auto before = alloc.stats();

	std::atomic_uint32_t sum = 0;
	{
		// Single jobs, inline and heap-stored.
		mt::Job small;
		small.func = [&sum]() {
			sum.fetch_add(1, std::memory_order_relaxed);
		};
		mt::Job large;
		large.func = [payload = JobLargeCapture{}, &sum]() {
			sum.fetch_add(1U + (uint32_t)payload.bytes[0], std::memory_order_relaxed);
		};
		const auto smallHandle = tp.add(GAIA_MOV(small));
		const auto largeHandle = tp.add(GAIA_MOV(large));
		tp.submit(smallHandle);
		tp.submit(largeHandle);
		tp.wait(smallHandle);
		tp.wait(largeHandle);

		// Owning and non-owning parallel jobs, with one group job and with many.
		JobParallelRefProbe refProbe;
		mt::JobParallelRef jobRef;
		jobRef.pCtx = &refProbe;
		jobRef.invoke = &JobParallelRefProbe::invoke;
		const uint32_t itemCounts[] = {1, 4096};
		for (const auto items: itemCounts) {
			mt::JobParallel job;
			job.func = [payload = JobLargeCapture{}, &sum](const mt::JobArgs& args) {
				sum.fetch_add(args.idxEnd - args.idxStart + (uint32_t)payload.bytes[0], std::memory_order_relaxed);
			};
			tp.wait(tp.sched_par(GAIA_MOV(job), items, items == 1 ? 0 : 16));
			tp.wait(tp.sched_par(jobRef, items, items == 1 ? 0 : 16));
		}
		CHECK(refProbe.items.load(std::memory_order_relaxed) == 1 + 4096);

		// A parallel query job goes through the ECS scheduler.
		TestWorld twld;
		GAIA_FOR(1000) {
			auto e = wld.add();
			wld.add<Position>(e, {1, 0, 0});
		}
		auto q = wld.query().all<Position&>();
		auto queryJob = q.job(
				[](ecs::Iter& it) {
					auto pos = it.view_mut<Position>(0);
					GAIA_FOR_(it.size(), i) pos[i].x += 1.0f;
				},
				ecs::QueryExecType::Parallel);
		queryJob.submit();
		queryJob.wait();
		queryJob.del();
	}
	CHECK(sum.load(std::memory_order_relaxed) == 2 + 1 + 4096);

	alloc.flush(true);
	const auto after = alloc.stats();
	GAIA_FOR(mem::SmallBlockSizeTypeCount) {
		CAPTURE(i);
		CHECK(after.stats[i].num_pages == before.stats[i].num_pages);
		CHECK(after.stats[i].mem_used == before.stats[i].mem_used);
	}
}

TEST_CASE("Multithreading - Nested worker fork-join and dependencies") {
	auto& tp = mt::ThreadPool::get();
	const uint32_t configs[] = {1U, 2U, core::get_max(2U, tp.hw_thread_cnt())};

	for (const uint32_t workerCfg: configs) {
		CAPTURE(workerCfg);
		tp.set_max_workers(workerCfg, workerCfg);

		constexpr uint32_t OuterItems = 32;
		constexpr uint32_t InnerItems = 64;
		std::atomic_uint32_t innerSum{0};
		std::atomic_uint32_t depSum{0};

		mt::JobParallel outerJob;
		outerJob.func = [&tp, &innerSum, &depSum](const mt::JobArgs& outerArgs) {
			for (uint32_t o = outerArgs.idxStart; o < outerArgs.idxEnd; ++o) {
				mt::JobParallel innerJob;
				innerJob.func = [&innerSum](const mt::JobArgs& innerArgs) {
					for (uint32_t k = innerArgs.idxStart; k < innerArgs.idxEnd; ++k)
						innerSum.fetch_add(1, std::memory_order_relaxed);
				};
				const auto innerHandle = tp.sched_par(GAIA_MOV(innerJob), InnerItems, 8);

				// Also build a small dependent subgraph from inside a worker thread.
				std::atomic_uint32_t step{0};
				mt::Job first;
				first.flags = mt::JobCreationFlags::ManualDelete;
				first.func = [&step]() {
					step.store(1, std::memory_order_release);
				};
				mt::Job second;
				second.flags = mt::JobCreationFlags::ManualDelete;
				second.func = [&step, &depSum]() {
					if (step.load(std::memory_order_acquire) == 1)
						depSum.fetch_add(1, std::memory_order_relaxed);
				};
				const auto h1 = tp.add(GAIA_MOV(first));
				const auto h2 = tp.add(GAIA_MOV(second));
				tp.dep(h1, h2);
				tp.submit(h2);
				tp.submit(h1);

				tp.wait(innerHandle);
				tp.wait(h2);
				CHECK(tp.done(h1));
				CHECK(tp.done(h2));
				tp.del(h2);
				tp.del(h1);
			}
		};

		const auto outerHandle = tp.sched_par(GAIA_MOV(outerJob), OuterItems, 1);
		tp.wait(outerHandle);

		CHECK(innerSum.load(std::memory_order_relaxed) == OuterItems * InnerItems);
		CHECK(depSum.load(std::memory_order_relaxed) == OuterItems);
	}
}

TEST_CASE("Multithreading - Cross-priority nested wait does not deadlock") {
	auto& tp = mt::ThreadPool::get();
	// 1 High worker + 1 Low worker (+ main thread).
	tp.set_max_workers(3, 1);

	constexpr uint32_t Rounds = 32;
	std::atomic_uint32_t completed{0};

	for (uint32_t r = 0; r < Rounds; ++r) {
		mt::Job highParent;
		highParent.priority = mt::JobPriority::High;
		highParent.flags = mt::JobCreationFlags::ManualDelete;
		highParent.func = [&tp, &completed]() {
			mt::Job lowChild;
			lowChild.priority = mt::JobPriority::Low;
			lowChild.func = [&completed]() {
				completed.fetch_add(1, std::memory_order_relaxed);
			};
			const auto lowH = tp.sched(GAIA_MOV(lowChild));
			tp.wait(lowH);
		};

		mt::Job lowParent;
		lowParent.priority = mt::JobPriority::Low;
		lowParent.flags = mt::JobCreationFlags::ManualDelete;
		lowParent.func = [&tp, &completed]() {
			mt::Job highChild;
			highChild.priority = mt::JobPriority::High;
			highChild.func = [&completed]() {
				completed.fetch_add(1, std::memory_order_relaxed);
			};
			const auto highH = tp.sched(GAIA_MOV(highChild));
			tp.wait(highH);
		};

		const auto hh = tp.add(GAIA_MOV(highParent));
		const auto lh = tp.add(GAIA_MOV(lowParent));
		tp.submit(hh);
		tp.submit(lh);
		tp.wait(hh);
		tp.wait(lh);
		tp.del(hh);
		tp.del(lh);
	}

	CHECK(completed.load(std::memory_order_relaxed) == Rounds * 2U);
}

TEST_CASE("Multithreading - Multi-waiter and external thread wait with slot recycling") {
	auto& tp = mt::ThreadPool::get();
	const auto threads = core::get_max(2U, tp.hw_thread_cnt());
	tp.set_max_workers(threads, threads);

	constexpr uint32_t Waiters = 4;
	constexpr uint32_t Rounds = 64;
	std::atomic_uint32_t waiterOk{0};

	for (uint32_t r = 0; r < Rounds; ++r) {
		std::atomic_uint32_t payload{0};
		mt::Job job;
		job.flags = mt::JobCreationFlags::ManualDelete;
		job.func = [&payload, &tp]() {
			// Allocate and run auto-deleted churn jobs to stress liveGen slot reuse.
			GAIA_FOR(8) {
				mt::Job churn;
				churn.func = []() {};
				const auto ch = tp.sched(GAIA_MOV(churn));
				tp.wait(ch);
			}
			payload.store(42, std::memory_order_release);
		};
		const auto h = tp.add(GAIA_MOV(job));
		tp.submit(h);

		std::thread extThreads[Waiters];
		GAIA_FOR(Waiters) {
			extThreads[i] = std::thread([&tp, h, &payload, &waiterOk]() {
				CHECK(tp.worker_idx() == mt::BadWorkerIdx);
				CHECK_FALSE(tp.is_main_thread());
				CHECK_FALSE(tp.is_worker_thread());
				tp.wait(h);
				if (tp.done(h) && payload.load(std::memory_order_acquire) == 42)
					waiterOk.fetch_add(1, std::memory_order_relaxed);
			});
		}

		tp.wait(h);
		GAIA_FOR(Waiters) extThreads[i].join();
		CHECK(tp.done(h));
		tp.del(h);
	}

	CHECK(waiterOk.load(std::memory_order_relaxed) == Rounds * Waiters);
}

TEST_CASE("Multithreading - Worker identity, lifecycle hooks, and >27 workers") {
	auto& tp = mt::ThreadPool::get();

	struct HookState {
		mt::ThreadPool* tp = nullptr;
		std::atomic_uint32_t starts{0};
		std::atomic_uint32_t exits{0};
		std::atomic_uint32_t idxMatches{0};
	} state{&tp};

	mt::WorkerHooks hooks{};
	hooks.pCtx = &state;
	hooks.onStart = [](void* pCtx, uint32_t workerIdx) {
		auto& s = *static_cast<HookState*>(pCtx);
		s.starts.fetch_add(1, std::memory_order_relaxed);
		if (s.tp->worker_idx() == workerIdx && s.tp->is_worker_thread() && !s.tp->is_main_thread())
			s.idxMatches.fetch_add(1, std::memory_order_relaxed);
	};
	hooks.onExit = [](void* pCtx, uint32_t workerIdx) {
		auto& s = *static_cast<HookState*>(pCtx);
		s.exits.fetch_add(1, std::memory_order_relaxed);
		if (s.tp->worker_idx() == workerIdx)
			s.idxMatches.fetch_add(1, std::memory_order_relaxed);
	};

	tp.set_max_workers(4, 2);
	tp.set_background_workers(1);
	CHECK(tp.total_workers() == 5U);
	CHECK(tp.worker_idx() == 0U);
	CHECK(tp.is_main_thread());
	CHECK_FALSE(tp.is_worker_thread());

	tp.set_worker_hooks(hooks);
	// Run a small barrier job so all spawned workers have definitely started.
	std::atomic_uint32_t seenMask{0};
	mt::JobParallel probe;
	probe.func = [&tp, &seenMask](const mt::JobArgs&) {
		const auto idx = tp.worker_idx();
		CHECK(idx < tp.total_workers());
		seenMask.fetch_or(1U << idx, std::memory_order_relaxed);
	};
	tp.wait(tp.sched_par(GAIA_MOV(probe), 64, 1));
	CHECK(seenMask.load(std::memory_order_relaxed) != 0);

	// Clear hooks -> triggers onExit for all 4 spawned workers (3 frame + 1 background).
	tp.set_worker_hooks({});
	CHECK(state.starts.load(std::memory_order_relaxed) == 4U);
	CHECK(state.exits.load(std::memory_order_relaxed) == 4U);
	CHECK(state.idxMatches.load(std::memory_order_relaxed) == 8U);

	// Verify >27 workers works cleanly (old cap was 27).
	tp.set_background_workers(0);
	tp.set_max_workers(32, 16);
	CHECK(tp.workers() == 31U);
	CHECK(tp.total_workers() == 32U);

	std::atomic_uint32_t sum{0};
	mt::JobParallel wideJob;
	wideJob.func = [&tp, &sum](const mt::JobArgs& args) {
		CHECK(tp.worker_idx() < 32U);
		sum.fetch_add(args.idxEnd - args.idxStart, std::memory_order_relaxed);
	};
	tp.wait(tp.sched_par(GAIA_MOV(wideJob), 1024, 16));
	CHECK(sum.load(std::memory_order_relaxed) == 1024U);

	// Restore default worker count.
	const auto hw = tp.hw_thread_cnt();
	tp.set_max_workers(hw, hw);
}

TEST_CASE("ECS - Sched optional extensions and batch helpers") {
	auto& tp = mt::ThreadPool::get();
	const auto hw = core::get_max(2U, tp.hw_thread_cnt());
	tp.set_max_workers(hw, hw);

	const auto& def = ecs::sched_def();
	CHECK(ecs::sched_worker_cnt(def) == tp.total_workers());
	CHECK(ecs::sched_worker_idx(def) == 0U);

	// Batch submit & batch wait across multiple tasks.
	constexpr uint32_t TaskCnt = 8;
	std::atomic_uint32_t counter{0};
	ecs::SchedToken tokens[TaskCnt]{};
	GAIA_FOR(TaskCnt) {
		ecs::SchedTaskDesc desc{};
		desc.pCtx = &counter;
		desc.invoke = [](void* pCtx) {
			auto& c = *static_cast<std::atomic_uint32_t*>(pCtx);
			c.fetch_add(1, std::memory_order_relaxed);
		};
		tokens[i] = def.add(def.pCtx, &desc);
	}
	ecs::sched_submit_n(def, tokens, TaskCnt);
	ecs::sched_wait_n(def, tokens, TaskCnt);
	GAIA_FOR(TaskCnt) {
		CHECK(ecs::sched_done(def, tokens[i]));
		ecs::sched_del(def, tokens[i]);
	}
	CHECK(counter.load(std::memory_order_relaxed) == TaskCnt);

	// SchedJob::done() check.
	ecs::SchedTaskDesc singleDesc{};
	singleDesc.pCtx = &counter;
	singleDesc.invoke = [](void* pCtx) {
		auto& c = *static_cast<std::atomic_uint32_t*>(pCtx);
		c.fetch_add(1, std::memory_order_relaxed);
	};
	auto job = ecs::sched_add(def, singleDesc, nullptr, nullptr);
	CHECK_FALSE(job.done());
	job.submit();
	job.wait();
	CHECK(job.done());
	job.del();
	CHECK(counter.load(std::memory_order_relaxed) == TaskCnt + 1U);

	// External scheduler without optional extensions falls back safely.
	ecs::Sched minimal{};
	minimal.sched = [](void*, const ecs::SchedTaskDesc* pDesc) -> ecs::SchedToken {
		pDesc->invoke(pDesc->pCtx);
		return {};
	};
	minimal.wait = [](void*, ecs::SchedToken) {};
	minimal.del = [](void*, ecs::SchedToken) {};
	CHECK(ecs::sched_worker_cnt(minimal) == 0U);
	CHECK(ecs::sched_worker_idx(minimal) == mt::BadWorkerIdx);
	CHECK_FALSE(ecs::sched_done(minimal, {}));
}

TEST_CASE("ECS - External pull scheduler drives ExecPool, ExecScope, and QueryWork") {
	ecs::World world;
	// Register components used by deferred commands before freezing the World.
	(void)world.add<Acceleration>();
	constexpr uint32_t Count = 1500;
	cnt::darray<ecs::Entity> entities;
	entities.reserve(Count);
	GAIA_FOR(Count) {
		auto e = world.add();
		world.add<Position>(e, {float(i), 0.0f, 0.0f});
		world.add<Rotation>(e, {1.0f, 2.0f, 3.0f, 0.0f});
		entities.push_back(e);
	}

	auto q = world.query().all<Position&>().all<const Rotation>();
	auto qChanged = world.query().all<const Position>().changed<Position>();
	qChanged.each([](const Position&) {});

	uint32_t onSetCount = 0;
#if GAIA_OBSERVERS_ENABLED
	const auto coordThread = std::this_thread::get_id();
	world.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](const Position&) {
		CHECK(std::this_thread::get_id() == coordThread);
		++onSetCount;
	});
#endif

	constexpr uint32_t ExtThreads = 4;
	ecs::ExecPool pool(world, ExtThreads);
	ecs::QueryWork work;

	// Run two frames reusing the same ExecPool and QueryWork.
	for (uint32_t frame = 0; frame < 2; ++frame) {
		onSetCount = 0;
		ecs::ExecScopeDesc scopeDesc{};
		scopeDesc.pPool = &pool;
		ecs::ExecScope scope(world, scopeDesc);
		CHECK(world.frozen());
		CHECK(world.locked());

		const auto status = work.prepare(q);
		CHECK(status == ecs::QueryJobStatus::Ready);
		CHECK_FALSE(work.empty());
		CHECK(work.entity_cnt() == Count);
		CHECK(work.batch_cnt() > 0U);

		uint32_t rowCheck = 0;
		GAIA_FOR(work.batch_cnt()) {
			const auto range = work.batch_row_range(i);
			CHECK(work.batch_chunk(i) != nullptr);
			CHECK(work.batch_rows(i) == range.idxEnd - range.idxStart);
			rowCheck += work.batch_rows(i);
		}
		CHECK(rowCheck == Count);

		// External pull scheduler using raw std::thread (no ecs::Sched / ThreadPool).
		const uint32_t batchCnt = work.batch_cnt();
		const uint32_t perThread = (batchCnt + ExtThreads - 1U) / ExtThreads;
		std::thread threads[ExtThreads];
		GAIA_FOR(ExtThreads) {
			const uint32_t from = i * perThread;
			const uint32_t to = core::get_min(from + perThread, batchCnt);
			threads[i] = std::thread([&work, &pool, i, from, to, frame]() {
				if (from >= to)
					return;
				work.run_range(ecs::ExecRange{from, to}, pool.worker(i), [frame](ecs::Iter& it) {
					auto pos = it.view_mut<Position>(0);
					auto rot = it.view<Rotation>(1);
					auto ents = it.view<ecs::Entity>();
					auto& cmd = it.cmd_buffer_st();
					GAIA_FOR_(it.size(), r) {
						pos[r].x += rot[r].x;
						pos[r].y += rot[r].y;
						if (frame == 0 && (r == 0)) {
							auto spawned = cmd.add();
							cmd.add<Acceleration>(spawned, {float(ents[r].id()), 0.0f, 0.0f});
						}
					}
				});
			});
		}
		GAIA_FOR(ExtThreads) threads[i].join();

		CHECK(onSetCount == 0U);
		CHECK(scope.commit());
		CHECK_FALSE(world.frozen());
		CHECK_FALSE(world.locked());
#if GAIA_OBSERVERS_ENABLED
		CHECK(onSetCount == Count);
#endif
	}

	// Verify both frames accumulated accurately.
	GAIA_FOR(Count) {
		const auto& p = world.get<Position>(entities[i]);
		CHECK(p.x == doctest::Approx(float(i) + 2.0f));
		CHECK(p.y == doctest::Approx(4.0f));
	}

	// Verify deferred chunk versions were published for changed<Position>().
	uint32_t changedHits = 0;
	qChanged.each([&](const Position&) {
		++changedHits;
	});
	CHECK(changedHits == Count);

	// Verify deterministic command slices spawned one Acceleration entity per batch in frame 0.
	uint32_t accCount = 0;
	world.query().all<const Acceleration>().each([&](const Acceleration&) {
		++accCount;
	});
	CHECK(accCount == work.batch_cnt());

	// Also verify typed QueryWork::prepare_typed + run_range.
	{
		ecs::ExecScopeDesc scopeDesc{};
		scopeDesc.pPool = &pool;
		ecs::ExecScope scope(world, scopeDesc);
		auto fn = [](Position& p, const Rotation& v) {
			p.z += v.z;
		};
		CHECK(work.prepare_typed<decltype(fn)>(q) == ecs::QueryJobStatus::Ready);
		work.run_range(ecs::ExecRange{0, work.batch_cnt()}, pool.worker(0), fn);
		CHECK(scope.commit());
	}
	CHECK(world.get<Position>(entities[0]).z == doctest::Approx(3.0f));
}

TEST_CASE("ECS - Query::each parallel cmd_buffer_st and QueryExecDesc threshold") {
	ecs::World world;
	(void)world.add<Acceleration>();
	constexpr uint32_t Count = 500;
	GAIA_FOR(Count) {
		auto e = world.add();
		world.add<Position>(e, {float(i), 0.0f, 0.0f});
	}

	// Custom counting scheduler to verify minEntitiesForParallel serial fallback.
	struct CountSched {
		std::atomic_uint32_t parCalls{0};
		uint32_t lastGroupSize = 0;

		ecs::Sched sched() {
			ecs::Sched s = ecs::sched_def();
			s.pCtx = this;
			s.sched_par = [](void* pCtx, const ecs::SchedParDesc* pDesc) -> ecs::SchedToken {
				auto& self = *static_cast<CountSched*>(pCtx);
				self.parCalls.fetch_add(1, std::memory_order_relaxed);
				self.lastGroupSize = pDesc->groupSize;
				return ecs::sched_def().sched_par(ecs::sched_def().pCtx, pDesc);
			};
			return s;
		}
	} counter;
	world.set_sched(counter.sched());

	auto q = world.query().all<Position&>();

	// Below threshold -> executes serially with zero scheduler calls.
	ecs::QueryExecDesc belowDesc{};
	belowDesc.execType = ecs::QueryExecType::Parallel;
	belowDesc.minEntitiesForParallel = Count + 1U;
	q.each(
			[](ecs::Iter& it) {
				auto pos = it.view_mut<Position>(0);
				GAIA_FOR_(it.size(), i) pos[i].x += 1.0f;
			},
			belowDesc);
	CHECK(counter.parCalls.load(std::memory_order_relaxed) == 0U);

	// Above threshold -> dispatches in parallel with custom groupSize and safe per-worker cmd_buffer_st().
	ecs::QueryExecDesc aboveDesc{};
	aboveDesc.execType = ecs::QueryExecType::Parallel;
	aboveDesc.groupSize = 2;
	aboveDesc.minEntitiesForParallel = 100;
	q.each(
			[](ecs::Iter& it) {
				auto pos = it.view_mut<Position>(0);
				auto ents = it.view<ecs::Entity>();
				auto& cmd = it.cmd_buffer_st();
				GAIA_FOR_(it.size(), i) {
					pos[i].x += 1.0f;
					cmd.add<Acceleration>(ents[i], {pos[i].x, 0.0f, 0.0f});
				}
			},
			aboveDesc);
	CHECK(counter.parCalls.load(std::memory_order_relaxed) == 1U);
	CHECK(counter.lastGroupSize == 2U);

	uint32_t accMatches = 0;
	world.query().all<const Position>().all<const Acceleration>().each([&](const Position& p, const Acceleration& v) {
		CHECK(v.x == doctest::Approx(p.x));
		++accMatches;
	});
	CHECK(accMatches == Count);
}

TEST_CASE("ECS - Frozen World supports concurrent retained queries, uquery, relations, groups, and nested parallel") {
	auto& tp = mt::ThreadPool::get();
	const auto hw = core::get_max(4U, tp.hw_thread_cnt());
	tp.set_max_workers(hw, hw);

	ecs::World world;
	const auto rel = world.add();
	const auto root = world.add();
	const auto basePrefab = world.add();
	world.add<Position>(basePrefab, {7.0f, 0.0f, 0.0f});

	const auto grpA = world.add();
	const auto grpB = world.add();

	constexpr uint32_t Count = 600;
	cnt::darray<ecs::Entity> entities;
	entities.reserve(Count);
	GAIA_FOR(Count) {
		auto e = world.add();
		world.add<Position>(e, {float(i), 0.0f, 0.0f});
		world.add<Rotation>(e, {1.0f, 0.0f, 0.0f, 0.0f});
		world.add<Acceleration>(e, {2.0f, 0.0f, 0.0f});
		world.add(e, ecs::Pair(rel, (i == 0) ? root : entities[i - 1]));
		world.add(e, ecs::Pair(ecs::ChildOf, (i & 1) == 0 ? grpA : grpB));
		world.as(e, basePrefab);
		entities.push_back(e);
	}

	// Pre-created retained queries (compiled before ExecScope; syncQueries warms them).
	auto qPosWrite = world.query().all<Position&>();
	auto qRotWrite = world.query().all<Rotation&>();
	auto qSharedRead1 = world.query().all<const Acceleration>();
	auto qSharedRead2 = world.query().all<const Acceleration>();
	auto qGrouped1 = world.query().all<const Position>().group_by(ecs::ChildOf);
	auto qGrouped2 = world.query().all<const Position>().group_by(ecs::ChildOf);
	// Compile cached queries once on coordinator before freezing.
	(void)qPosWrite.fetch();
	(void)qRotWrite.fetch();
	(void)qSharedRead1.fetch();
	(void)qSharedRead2.fetch();
	(void)qGrouped1.fetch();
	(void)qGrouped2.fetch();

	std::atomic_uint32_t sharedReadSum{0};
	std::atomic_uint32_t uquerySum{0};
	std::atomic_uint32_t relationHits{0};
	std::atomic_uint32_t groupHitsA{0};
	std::atomic_uint32_t groupHitsB{0};

	{
		ecs::ExecScopeDesc scopeDesc{};
		scopeDesc.syncQueries = true;
		ecs::ExecScope scope(world, scopeDesc);
		CHECK(world.frozen());

		// Launch 6 concurrent systems on the same frozen World (removing CityZens's 1-World-system wall!).
		mt::Job jobs[6];
		jobs[0].func = [&]() {
			// Disjoint write + nested parallel inside an ExecScope!
			qPosWrite.each(
					[](ecs::Iter& it) {
						auto pos = it.view_mut<Position>(0);
						GAIA_FOR_(it.size(), i) pos[i].x += 10.0f;
					},
					ecs::QueryExecType::Parallel);
		};
		jobs[1].func = [&]() {
			// Disjoint write on Rotation via serial retained query on a worker thread.
			ecs::WorkerBind bind(scope.pool().worker(tp.worker_idx()), uint64_t(scope.next_work_order()) << 32);
			qRotWrite.each([](Rotation& r) {
				r.x += 5.0f;
			});
		};
		jobs[2].func = [&]() {
			// Concurrent shared-QueryInfo read + grouped query on grpA.
			qSharedRead1.each([&](const Acceleration& a) {
				sharedReadSum.fetch_add((uint32_t)a.x, std::memory_order_relaxed);
			});
			qGrouped1.group_id(grpA).each([&](const Position&) {
				groupHitsA.fetch_add(1, std::memory_order_relaxed);
			});
		};
		jobs[3].func = [&]() {
			// Concurrent shared-QueryInfo read + grouped query on grpB (same QueryInfo, different group!).
			qSharedRead2.each([&](const Acceleration& a) {
				sharedReadSum.fetch_add((uint32_t)a.x, std::memory_order_relaxed);
			});
			qGrouped2.group_id(grpB).each([&](const Position&) {
				groupHitsB.fetch_add(1, std::memory_order_relaxed);
			});
		};
		jobs[4].func = [&]() {
			// Concurrent uncached uquery() construction and execution on frozen World!
			GAIA_FOR(4) {
				world.uquery().all<const Acceleration>().each([&](const Acceleration& a) {
					uquerySum.fetch_add((uint32_t)a.x, std::memory_order_relaxed);
				});
			}
		};
		jobs[5].func = [&]() {
			// Concurrent cold relation traversal queries (targets_all, sources_all, as_targets, is, target).
			GAIA_FOR(50) {
				const auto e = entities[i];
				if (world.is(e, basePrefab))
					relationHits.fetch_add(1, std::memory_order_relaxed);
				if (world.target(e, rel) != ecs::EntityBad)
					relationHits.fetch_add(1, std::memory_order_relaxed);
				if (world.target(e, ecs::All) != ecs::EntityBad)
					relationHits.fetch_add(1, std::memory_order_relaxed);
				world.sources(ecs::All, e, [&](ecs::Entity) {
					relationHits.fetch_add(1, std::memory_order_relaxed);
				});
			}
		};

		mt::JobHandle handles[6];
		GAIA_FOR(6) {
			jobs[i].flags = mt::JobCreationFlags::ManualDelete;
			handles[i] = tp.add(GAIA_MOV(jobs[i]));
		}
		tp.submit(std::span(handles, 6));
		GAIA_FOR(6) {
			tp.wait(handles[i]);
			tp.del(handles[i]);
		}

		CHECK(scope.commit());
	}

	CHECK(sharedReadSum.load(std::memory_order_relaxed) == Count * 4U);
	CHECK(uquerySum.load(std::memory_order_relaxed) == Count * 8U);
	CHECK(groupHitsA.load(std::memory_order_relaxed) == Count / 2U);
	CHECK(groupHitsB.load(std::memory_order_relaxed) == Count / 2U);
	CHECK(relationHits.load(std::memory_order_relaxed) >= 150U);
	CHECK(world.get<Position>(entities[0]).x == doctest::Approx(10.0f));
	CHECK(world.get<Position>(entities[Count - 1]).x == doctest::Approx(float(Count - 1) + 10.0f));
	CHECK(world.get<Rotation>(entities[0]).x == doctest::Approx(6.0f));
}

namespace {
	struct Phase4SchedBase {
		GAIA_INHERITABLE();
		int hp = 0;
	};
	struct Phase4SchedDerived {
		int hp = 0;
		int armor = 0;
	};
} // namespace

TEST_CASE("ECS - Component inheritance conflict aliasing and inherited prefab QueryWork") {
	using SchedBase = Phase4SchedBase;
	using SchedDerived = Phase4SchedDerived;

	TestWorld twld;
	const auto baseId = wld.add<SchedBase>().entity;
	const auto derivedId = wld.add<SchedDerived>().entity;
	wld.as(derivedId, baseId);

	auto qWriteDerived = wld.query().all<SchedDerived&>();
	auto qReadBase = wld.query().all<const SchedBase>();
	auto qWriteBase = wld.query().all<SchedBase&>();
	auto qReadDerived = wld.query().all<const SchedDerived>();
	auto qIndependent = wld.query().all<const Position>();

	// Both directions must detect aliasing between derived and inheritable base components.
	CHECK(qWriteDerived.conflicts_with(qReadBase));
	CHECK(qReadBase.conflicts_with(qWriteDerived));
	CHECK(qWriteBase.conflicts_with(qReadDerived));
	CHECK(qReadDerived.conflicts_with(qWriteBase));
	CHECK_FALSE(qReadBase.conflicts_with(qReadDerived));
	CHECK_FALSE(qWriteDerived.conflicts_with(qIndependent));

	// Verify systems_run() wires sched.dep between Derived writer and Base reader.
	ExternalSchedProbe probe;
	wld.set_sched(probe.sched());

	const auto e = wld.add();
	wld.add<SchedDerived>(e, {10, 5});
	int observedHp = 0;
	wld.system()
			.all<SchedDerived&>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([](SchedDerived& d) {
				d.hp += 7;
			});
	wld.system()
			.all<const SchedBase>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](const SchedBase& b) {
				observedHp += b.hp;
			});

	wld.update();
	CHECK(probe.addParallelCalls == 2);
	CHECK(probe.depCalls == 1);
	CHECK(probe.depFirst[0].value[0] == 1);
	CHECK(probe.depSecond[0].value[0] == 2);
	CHECK(observedHp == 17);
	wld.reset_sched();

	// Verify QueryWork::prepare_typed() and Query::job() resolve inherited base via non-inheriting intermediate prefab.
	wld.add(baseId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add(derivedId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	const auto rootPrefab = wld.prefab();
	wld.add<SchedDerived>(rootPrefab, {42, 9});
	const auto midPrefab = wld.prefab();
	wld.as(midPrefab, rootPrefab);
	const auto instance = wld.add();
	wld.as(instance, midPrefab);
	wld.add<Position>(instance, {1.0f, 2.0f, 3.0f});

	auto qInst = wld.query().all<const Position>().all<const SchedBase>();
	int serialSum = 0;
	qInst.each([&](const Position&, const SchedBase& b) {
		serialSum += b.hp;
	});
	CHECK(serialSum == 42);

	int workSum = 0;
	ecs::ExecPool pool(wld, 2);
	{
		ecs::ExecScope scope(wld, {&pool, false});
		ecs::QueryWork work;
		auto func = [&](const Position&, const SchedBase& b) {
			workSum += b.hp;
		};
		CHECK(work.prepare_typed<decltype(func)>(qInst) == ecs::QueryJobStatus::Ready);
		work.run_range({0, work.batch_cnt()}, pool.worker(0), func);
		CHECK(scope.commit());
	}
	CHECK(workSum == serialSum);
}

TEST_CASE("ECS - systems_run pipelines payload deps and flushes on structural and changed visibility") {
	SUBCASE("structural(true) flushes before conflicting successor") {
		TestWorld twld;
		ExternalSchedProbe probe;
		wld.set_sched(probe.sched());

		constexpr uint32_t Count = 8;
		GAIA_FOR(Count) {
			auto e = wld.add();
			wld.add<Position>(e, {float(i), 0.0f, 0.0f});
		}

		uint32_t seenAfterDelete = 0;
		wld.system()
				.all<Position&>()
				.structural(true)
				.mode(ecs::QueryExecType::Parallel)
				.on_each([](ecs::Iter& it) {
					auto entities = it.view<ecs::Entity>();
					auto pos = it.view_mut<Position>();
					auto& cmds = it.cmd_buffer_st();
					GAIA_EACH(it) {
						if (pos[i].x < 4.0f)
							cmds.del(entities[i]);
					}
				});
		wld.system()
				.all<const Position>()
				.mode(ecs::QueryExecType::Parallel)
				.on_each([&](ecs::Iter& it) {
					seenAfterDelete += it.size();
				});

		wld.update();
		CHECK(probe.addParallelCalls == 2);
		CHECK(probe.depCalls == 0);
		CHECK(probe.waitsBeforeParallelAdd[1] == 1);
		CHECK(seenAfterDelete == 4);
	}

	SUBCASE("changed<T>() flushes before preparing successor") {
		TestWorld twld;
		ExternalSchedProbe probe;
		wld.set_sched(probe.sched());

		constexpr uint32_t Count = 6;
		GAIA_FOR(Count) {
			auto e = wld.add();
			wld.add<Position>(e, {float(i), 0.0f, 0.0f});
		}

		uint32_t changedHits = 0;
		auto writer = wld.system()
											.all<Position&>()
											.mode(ecs::QueryExecType::Parallel)
											.on_each([](Position& p) {
												p.x += 1.0f;
											});
		auto reader = wld.system()
											.all<const Position>()
											.changed<Position>()
											.mode(ecs::QueryExecType::Parallel)
											.on_each([&](const Position&) {
												++changedHits;
											});
		(void)writer;
		(void)reader;

		// First update: writer writes Position, visibility flush commits versions, reader sees all 6 changed entities.
		wld.update();
		CHECK(probe.addParallelCalls == 2);
		CHECK(probe.depCalls == 0);
		CHECK(probe.waitsBeforeParallelAdd[1] == 1);
		CHECK(changedHits == Count);
	}
}

TEST_CASE("ECS - Compiled ExecGraph supports Queries, Systems, Custom Tasks in Push and Pull modes") {
	struct GraphTag {};
	TestWorld twld;
	(void)wld.add<GraphTag>();

	constexpr uint32_t Count = 512;
	cnt::darray<ecs::Entity> entities;
	entities.reserve(Count);
	GAIA_FOR(Count) {
		auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});
		wld.add<Acceleration>(e, {2.0f, 0.0f, 0.0f});
		entities.push_back(e);
	}

	const auto customRes = wld.add();
	auto qAddAcc = wld.query().all<Position&>().all<const Acceleration>();
	auto qTagCheck = wld.query().all<const GraphTag>();

	std::atomic_uint32_t systemVisits{0};
	const auto sysDoublePos = wld.system()
																.all<Position&>()
																.mode(ecs::QueryExecType::Parallel)
																.on_each([&](Position& p) {
																	p.x *= 2.0f;
																	systemVisits.fetch_add(1, std::memory_order_relaxed);
																})
																.entity();

	struct TaskState {
		std::atomic_uint32_t parSum{0};
		uint32_t mainThreadRuns = 0;
		uint32_t tagHits = 0;
		std::thread::id coordinatorTid{};
		cnt::darray<ecs::Entity>* pEntities = nullptr;
	} state{};
	state.coordinatorTid = std::this_thread::get_id();
	state.pEntities = &entities;

	ecs::ExecGraph graph(wld);

	// 1. Query node: Position.x += Acceleration.x (1 -> 3 on first run)
	const auto hQuery = graph.add_query(
			qAddAcc,
			[](Position& p, const Acceleration& a) {
				p.x += a.x;
			},
			ecs::QueryExecType::Parallel);
	// 2. System node: Position.x *= 2 (conflicts payload-only with hQuery -> intra-phase DAG edge!)
	const auto hSys = graph.add_system(sysDoublePos);

	// 3. ParallelFor custom task: writes customRes & emits structural add<GraphTag> on first 8 entities.
	const ecs::Entity tagEntity = wld.add<GraphTag>().entity;
	const ecs::Entity taskWrites[2] = {customRes, tagEntity};
	ecs::ExecTaskDesc parTask{};
	parTask.pCtx = &state;
	parTask.mode = ecs::ExecTaskMode::ParallelFor;
	parTask.execType = ecs::QueryExecType::Parallel;
	parTask.itemCntFn = [](void*) -> uint32_t {
		return 8U;
	};
	parTask.invokeParFn = [](void* pCtx, ecs::ExecRange range, ecs::WorkerExecCtx& workerCtx) {
		auto& s = *static_cast<TaskState*>(pCtx);
		auto& cmds = workerCtx.cmd_buffer();
		for (uint32_t i = range.idxStart; i < range.idxEnd; ++i) {
			s.parSum.fetch_add(i + 1U, std::memory_order_relaxed);
			cmds.add<GraphTag>((*s.pEntities)[i]);
		}
	};
	parTask.writes = std::span<const ecs::Entity>(taskWrites, 2);
	parTask.structural = true;
	const auto hParTask = graph.add_task(parTask);

	// 4. Query node reading GraphTag (conflicts structurally with hParTask -> placed in later visibility phase!)
	const auto hTagQuery = graph.add_query(
			qTagCheck,
			[&](ecs::Iter& it) {
				state.tagHits += it.size();
			},
			ecs::QueryExecType::Default);

	// 5. MainThread custom task reading customRes (exclusive phase on coordinator).
	const ecs::Entity mainReads[1] = {customRes};
	ecs::ExecTaskDesc mainTask{};
	mainTask.pCtx = &state;
	mainTask.mode = ecs::ExecTaskMode::MainThread;
	mainTask.reads = std::span<const ecs::Entity>(mainReads, 1);
	mainTask.invokeFn = [](void* pCtx, ecs::WorkerExecCtx* pWorkerCtx) {
		auto& s = *static_cast<TaskState*>(pCtx);
		CHECK(pWorkerCtx == nullptr);
		CHECK(std::this_thread::get_id() == s.coordinatorTid);
		++s.mainThreadRuns;
	};
	const auto hMainTask = graph.add_task(mainTask);
	CHECK(hQuery.valid());
	CHECK(hSys.valid());
	CHECK(hParTask.valid());
	CHECK(hTagQuery.valid());
	CHECK(hMainTask.valid());

	// Cycle check on a separate graph:
	{
		ecs::ExecGraph cyclic(wld);
		auto a = cyclic.add_query(qAddAcc, [](ecs::Iter&) {});
		auto b = cyclic.add_query(qTagCheck, [](ecs::Iter&) {});
		CHECK(cyclic.dep({a, b, true}));
		CHECK(cyclic.dep({b, a, true}));
		CHECK(cyclic.compile() == ecs::ExecGraph::Result::Cycle);
	}

	// Compile once and verify steady-state compilation stays clean.
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.compiled());
	CHECK(graph.phase_cnt() >= 3U);

	// Push mode run #1 (uses World::sched()):
	CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.compiled());
	CHECK(wld.get<Position>(entities[0]).x == doctest::Approx(6.0f)); // (1 + 2) * 2
	CHECK(systemVisits.load(std::memory_order_relaxed) == Count);
	CHECK(state.parSum.load(std::memory_order_relaxed) == 36U); // 1..8
	CHECK(state.tagHits == 8U);
	CHECK(state.mainThreadRuns == 1U);

	// Pull mode run #2 (external std::thread pool driving phases directly without ecs::Sched!):
	ecs::ExecPool extPool(wld, 4);
	for (uint32_t p = 0; p < graph.phase_cnt(); ++p) {
		if (graph.phase_is_main_thread(p)) {
			CHECK(graph.run_main_thread_phase(p) == ecs::ExecGraph::Result::Completed);
			continue;
		}

		ecs::ExecScope scope(wld, {&extPool, false});
		ecs::ExecGraph::PreparedPhase phase;
		CHECK(graph.prepare_phase(p, scope, phase) == ecs::QueryJobStatus::Ready);

		const auto nodes = phase.nodes();
		const auto deps = phase.deps();
		const auto n = (uint32_t)nodes.size();

		// Simple topological wave runner using raw std::threads (respecting intra-phase DAG deps).
		cnt::darray<uint8_t> done;
		done.resize(n, 0);
		uint32_t remaining = n;
		while (remaining > 0) {
			cnt::darray<uint32_t> ready;
			for (uint32_t i = 0; i < n; ++i) {
				if (done[i] != 0)
					continue;
				bool allDepsDone = true;
				for (const auto& edge: deps) {
					if (edge.secondLocalIdx == i && done[edge.firstLocalIdx] == 0) {
						allDepsDone = false;
						break;
					}
				}
				if (allDepsDone)
					ready.push_back(i);
			}
			CHECK(!ready.empty());

			// Dispatch ready wave across external std::threads (splitting multi-item nodes into 2 halves!).
			cnt::darray<std::thread> threads;
			uint32_t nextSlot = 0;
			for (const auto localIdx: ready) {
				const auto items = nodes[localIdx].itemCnt;
				if (items == 0)
					continue;
				if (nodes[localIdx].pWork != nullptr)
					CHECK(nodes[localIdx].pWork->batch_cnt() == items);
				if (items >= 2 && nextSlot + 2 <= extPool.worker_cnt()) {
					const uint32_t mid = items / 2;
					const uint32_t s0 = nextSlot++;
					const uint32_t s1 = nextSlot++;
					threads.push_back(std::thread([&, localIdx, mid, s0]() {
						phase.run_range(localIdx, {0, mid}, extPool.worker(s0));
					}));
					threads.push_back(std::thread([&, localIdx, mid, items, s1]() {
						phase.run_range(localIdx, {mid, items}, extPool.worker(s1));
					}));
				} else {
					const uint32_t s0 = nextSlot++ % extPool.worker_cnt();
					threads.push_back(std::thread([&, localIdx, s0]() {
						phase.run_node(localIdx, extPool.worker(s0));
					}));
				}
			}
			for (auto& t: threads)
				t.join();
			for (const auto localIdx: ready) {
				done[localIdx] = 1;
				--remaining;
			}
		}

		CHECK(scope.commit());
	}

	CHECK(wld.get<Position>(entities[0]).x == doctest::Approx(16.0f)); // (6 + 2) * 2
	CHECK(systemVisits.load(std::memory_order_relaxed) == Count * 2U);
	CHECK(state.parSum.load(std::memory_order_relaxed) == 72U);
	CHECK(state.tagHits == 16U);
	CHECK(state.mainThreadRuns == 2U);
}

TEST_CASE("ECS - World teardown and queries survive post-TLS process exit fallback") {
	// Simulates a static-duration World being destroyed during exit() after main-thread
	// thread_local destructors have already torn down ThreadQueryMatchScratch.
	auto& tlsDestroyed = ecs::detail::thread_query_match_scratch_destroyed();
	const bool prevDestroyed = tlsDestroyed;
	struct Guard {
		bool& flag;
		bool prev;
		~Guard() {
			flag = prev;
		}
	} guard{tlsDestroyed, prevDestroyed};

	{
		ecs::World w;
		const auto e = w.add();
		w.add<Position>(e, {1.0f, 2.0f, 3.0f});
		w.system().all<const Position>().on_each([](const Position&) {});

		// Flip the post-TLS flag before teardown/query matching runs.
		tlsDestroyed = true;

		uint32_t matched = 0;
		w.query().all<const Position>().each([&](const Position&) {
			++matched;
		});
		CHECK(matched == 1U);
		// World::~World() -> teardown() -> systems_done() -> query_match_scratch_acquire()
		// must use World-owned fallback storage cleanly without touching destroyed TLS.
	}
}

TEST_CASE("ECS - Query::compile() and systems_run() sync retained queries for parallel workers") {
	ecs::World world;

	// Compile retained cached queries at construction on the coordinator before any worker runs.
	auto qPos = world.query().all<const Position>().compile();
	auto qGrouped = world.query().all<const Position>().group_by(ecs::ChildOf).compile();
	CHECK(qPos.id() != ecs::QueryIdBad);
	CHECK(qPos.is_cached());
	CHECK(qGrouped.id() != ecs::QueryIdBad);
	CHECK(qGrouped.is_cached());

	const auto grpA = world.add();
	const auto grpB = world.add();
	const auto e0 = world.add();
	world.add<Position>(e0, {1.0f, 0.0f, 0.0f});
	world.child(e0, grpA);

	struct ParallelTickTag {};
	const auto tick = world.add();
	world.add<ParallelTickTag>(tick);

	std::atomic_uint32_t posSum{0};
	std::atomic_uint32_t grpASum{0};
	std::atomic_uint32_t siblingRuns{0};

	// Two independent parallel systems in the same batch: one iterates compiled retained queries
	// (ungrouped + grouped), the other runs concurrently alongside it on ThreadPool workers.
	world.system()
			.all<ParallelTickTag>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter&) {
				qPos.each([&](const Position& p) {
					posSum.fetch_add((uint32_t)p.x, std::memory_order_relaxed);
				});
				qGrouped.group_id(grpA).each([&](const Position& p) {
					grpASum.fetch_add((uint32_t)p.x, std::memory_order_relaxed);
				});
			});
	world.system()
			.all<ParallelTickTag>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter&) {
				siblingRuns.fetch_add(1U, std::memory_order_relaxed);
			});

	// Run multiple ticks before and after introducing a brand-new archetype so run_system_schedule()
	// exercises both the dirty sync path and the O(1) clean fast path.
	for (uint32_t i = 0; i < 4; ++i)
		world.systems_run();
	CHECK(posSum.load(std::memory_order_relaxed) == 4U);
	CHECK(grpASum.load(std::memory_order_relaxed) == 4U);
	CHECK(siblingRuns.load(std::memory_order_relaxed) == 4U);

	// Add a brand-new archetype (Position + Acceleration + ChildOf grpA) and a second group (grpB)
	// without manually calling world.sync_queries().
	const auto e1 = world.add();
	world.add<Position>(e1, {2.0f, 0.0f, 0.0f});
	world.add<Acceleration>(e1, {3.0f, 0.0f, 0.0f});
	world.child(e1, grpA);
	const auto e2 = world.add();
	world.add<Position>(e2, {5.0f, 0.0f, 0.0f});
	world.child(e2, grpB);

	for (uint32_t i = 0; i < 4; ++i)
		world.systems_run();
	CHECK(posSum.load(std::memory_order_relaxed) == 4U + 4U * (1U + 2U + 5U));
	CHECK(grpASum.load(std::memory_order_relaxed) == 4U + 4U * (1U + 2U));
	CHECK(siblingRuns.load(std::memory_order_relaxed) == 8U);

	// Also verify explicit worker execution inside a frozen ExecScope with a compiled query.
	world.sync_queries();
	std::atomic_uint32_t workerSum{0};
	{
		ecs::ExecScope scope(world);
		std::thread worker([&]() {
			qPos.each([&](const Position& p) {
				workerSum.fetch_add((uint32_t)p.x, std::memory_order_relaxed);
			});
		});
		worker.join();
		CHECK(scope.commit());
	}
	CHECK(workerSum.load(std::memory_order_relaxed) == 8U);
}

#if GAIA_SYSTEMS_ENABLED

TEST_CASE("Multithreading - Concurrent parallel systems commit OnSet, sorted invalidation, and CmdBufferST") {
	struct BatchCompA {
		uint32_t v = 0;
	};
	struct BatchCompB {
		uint32_t v = 0;
	};
	struct BatchSortKey {
		int32_t key = 0;
	};
	struct BatchSpawnedTag {};

	TestWorld twld;
	(void)wld.add<BatchSpawnedTag>();

	// Create 1 chunk for BatchCompA and 20 distinct archetypes/chunks for BatchCompB + BatchSortKey
	// so parallel systems run concurrently with unequal batch counts.
	const auto ea = wld.add();
	wld.add<BatchCompA>(ea, {1U});

	constexpr uint32_t GroupBCount = 20;
	cnt::darr<ecs::Entity> bEntities;
	for (uint32_t i = 0; i < GroupBCount; ++i) {
		const auto uniqueTag = wld.add();
		const auto eb = wld.add();
		wld.add<BatchCompB>(eb, {i + 1U});
		wld.add<BatchSortKey>(eb, {(int32_t)(GroupBCount - i)});
		wld.add(eb, uniqueTag);
		bEntities.push_back(eb);
	}

	uint32_t onSetACnt = 0;
	uint32_t onSetBCnt = 0;
	wld.observer().event(ecs::ObserverEvent::OnSet).all<BatchCompA>().on_each([&](const BatchCompA&) {
		++onSetACnt;
	});
	wld.observer().event(ecs::ObserverEvent::OnSet).all<BatchCompB>().on_each([&](const BatchCompB&) {
		++onSetBCnt;
	});

	const auto sortDesc = []([[maybe_unused]] const ecs::World& world, const void* p0, const void* p1) {
		const auto a = static_cast<const BatchSortKey*>(p0)->key;
		const auto b = static_cast<const BatchSortKey*>(p1)->key;
		return (a < b) ? -1 : ((a > b) ? 1 : 0);
	};
	auto qSorted = wld.query().all<BatchSortKey>().sort_by<BatchSortKey>(sortDesc).compile();

	// Prime the sorted cache before parallel writes mutate BatchSortKey.
	cnt::darr<int32_t> sortedBefore;
	qSorted.each([&](const BatchSortKey& s) {
		sortedBefore.push_back(s.key);
	});
	CHECK(sortedBefore.size() == GroupBCount);
	CHECK(sortedBefore[0] == 1);
	CHECK(sortedBefore.back() == (int32_t)GroupBCount);

	// Disjoint parallel systems in the same systems_run() batch:
	// - sysA writes BatchCompA (1 batch) + notifies OnSet<BatchCompA>
	// - sysB writes BatchCompB (20 batches) + notifies OnSet<BatchCompB> + emits cmd_buffer_st()
	// - sysSort inverts BatchSortKey across 20 batches so sorted query invalidation must propagate
	wld.system()
			.all<BatchCompA&>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([](BatchCompA& a) {
				++a.v;
			});
	wld.system()
			.all<BatchCompB&>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([](ecs::Iter& it) {
				auto bs = it.view_mut<BatchCompB>(0);
				auto entities = it.view<ecs::Entity>();
				auto& cmd = it.cmd_buffer_st();
				GAIA_FOR(it.size()) {
					++bs[i].v;
					cmd.add<BatchSpawnedTag>(entities[i]);
				}
			});
	wld.system()
			.all<BatchSortKey&>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([](BatchSortKey& s) {
				s.key = -s.key;
			});

	wld.systems_run();

	CHECK(wld.get<BatchCompA>(ea).v == 2U);
	CHECK(onSetACnt == 1U);
	CHECK(onSetBCnt == GroupBCount);
	for (uint32_t i = 0; i < GroupBCount; ++i) {
		CHECK(wld.get<BatchCompB>(bEntities[i]).v == i + 2U);
		CHECK(wld.has<BatchSpawnedTag>(bEntities[i]));
	}

	cnt::darr<int32_t> sortedAfter;
	qSorted.each([&](const BatchSortKey& s) {
		sortedAfter.push_back(s.key);
	});
	CHECK(sortedAfter.size() == GroupBCount);
	CHECK(sortedAfter[0] == -(int32_t)GroupBCount);
	CHECK(sortedAfter.back() == -1);
}

struct MtNfSeedTag {
	GAIA_STORAGE(DontFragment);
};
struct MtNfSeedVal {
	GAIA_STORAGE(DontFragment);
	uint32_t val = 0;
};

TEST_CASE("Multithreading - Parallel EntitySeed, first-run Iter grouped systems, and uquery") {
	struct DensePos {
		uint32_t val = 0;
	};
	struct SiblingWork {
		uint32_t val = 0;
	};

	TestWorld twld;

	const auto grpA = wld.add();
	const auto grpB = wld.add();
	const auto grpEmpty = wld.add();

	constexpr uint32_t N = 12;
	for (uint32_t i = 0; i < N; ++i) {
		const auto e = wld.add();
		wld.add<DensePos>(e, {i + 1U});
		if (i < 5U) {
			wld.child(e, grpA);
			wld.add<MtNfSeedTag>(e);
			wld.add<MtNfSeedVal>(e, {10U + i});
		} else {
			wld.child(e, grpB);
		}

		const auto es = wld.add();
		wld.add<SiblingWork>(es, {1U});
	}

	std::atomic_uint32_t entitySeedIterSum{0};
	std::atomic_uint32_t entitySeedTypedCnt{0};
	std::atomic_uint32_t firstRunGroupedIterSum{0};
	std::atomic_uint32_t emptyGroupIterCnt{0};
	std::atomic_uint32_t emptyGroupTypedCnt{0};
	std::atomic_uint32_t siblingWorkCnt{0};

	// Sibling parallel system runs alongside EntitySeed and grouped systems in one batch.
	wld.system()
			.all<SiblingWork>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](SiblingWork s) {
				siblingWorkCnt.fetch_add(s.val, std::memory_order_relaxed);
			});

	// EntitySeed via DontFragment tag + payload on both Iter& and typed callbacks.
	wld.system()
			.all<MtNfSeedTag>()
			.all<MtNfSeedVal>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter& it) {
				auto vals = it.view_any<MtNfSeedVal>(1);
				GAIA_FOR(it.size())
					entitySeedIterSum.fetch_add(vals[i].val, std::memory_order_relaxed);
			});
	wld.system()
			.all<MtNfSeedTag>()
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Entity) {
				entitySeedTypedCnt.fetch_add(1U, std::memory_order_relaxed);
			});

	// First-run Iter& grouped system WITHOUT pre-compiling: run_system_schedule() must compile before sync_queries().
	wld.system()
			.all<DensePos>()
			.group_by(ecs::ChildOf)
			.group_id(grpA)
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter& it) {
				auto pos = it.view<DensePos>(0);
				GAIA_FOR(it.size())
					firstRunGroupedIterSum.fetch_add(pos[i].val, std::memory_order_relaxed);
			});

	// Empty selected group in both Iter& and typed parallel systems must return Empty (0 matches).
	wld.system()
			.all<DensePos>()
			.group_by(ecs::ChildOf)
			.group_id(grpEmpty)
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](ecs::Iter& it) {
				emptyGroupIterCnt.fetch_add(it.size(), std::memory_order_relaxed);
			});
	wld.system()
			.all<DensePos>()
			.group_by(ecs::ChildOf)
			.group_id(grpEmpty)
			.mode(ecs::QueryExecType::Parallel)
			.on_each([&](const DensePos&) {
				emptyGroupTypedCnt.fetch_add(1U, std::memory_order_relaxed);
			});

	wld.systems_run();

	// 10 + 11 + 12 + 13 + 14 = 60; 1 + 2 + 3 + 4 + 5 = 15
	CHECK(siblingWorkCnt.load(std::memory_order_relaxed) == N);
	CHECK(entitySeedIterSum.load(std::memory_order_relaxed) == 60U);
	CHECK(entitySeedTypedCnt.load(std::memory_order_relaxed) == 5U);
	CHECK(firstRunGroupedIterSum.load(std::memory_order_relaxed) == 15U);
	CHECK(emptyGroupIterCnt.load(std::memory_order_relaxed) == 0U);
	CHECK(emptyGroupTypedCnt.load(std::memory_order_relaxed) == 0U);

	// Uncached grouped query via .job() and inside frozen ExecScope via .each() / .count().
	auto uGroupedIter = wld.uquery().all<DensePos>().group_by(ecs::ChildOf).group_id(grpA);
	auto uGroupedTyped = wld.uquery().all<DensePos>().group_by(ecs::ChildOf).group_id(grpA);
	auto uGroupedEmpty = wld.uquery().all<DensePos>().group_by(ecs::ChildOf).group_id(grpEmpty);

	std::atomic_uint32_t uJobSum{0};
	auto jh = uGroupedTyped.job([&](const DensePos& p) {
		uJobSum.fetch_add(p.val, std::memory_order_relaxed);
	});
	jh.submit();
	jh.wait();
	jh.del();
	CHECK(uJobSum.load(std::memory_order_relaxed) == 15U);

	std::atomic_uint32_t uFrozenIterSum{0};
	std::atomic_uint32_t uFrozenEmptyCnt{0};
	{
		ecs::ExecScope scope(wld);
		uGroupedIter.each([&](ecs::Iter& it) {
			auto pos = it.view<DensePos>(0);
			GAIA_FOR(it.size())
				uFrozenIterSum.fetch_add(pos[i].val, std::memory_order_relaxed);
		});
		uFrozenEmptyCnt.store(uGroupedEmpty.count(), std::memory_order_relaxed);
		CHECK(scope.commit());
	}
	CHECK(uFrozenIterSum.load(std::memory_order_relaxed) == 15U);
	CHECK(uFrozenEmptyCnt.load(std::memory_order_relaxed) == 0U);

	// arr() on a grouped query respects selected group.
	cnt::darray<ecs::Entity> arrA;
	uGroupedTyped.arr(arrA);
	CHECK(arrA.size() == 5U);
}

TEST_CASE("Multithreading - WorkerExecCtx::record_version does not coalesce distinct versions") {
	TestWorld twld;
	uint32_t versions[4]{0U, 0U, 0U, 0U};

	{
		ecs::ExecScope scope(wld);
		auto& worker = scope.pool().worker(0);
		worker.record_version(versions, 0U, 11U);
		worker.record_version(versions, 1U, 22U);
		worker.record_version(versions, 2U, 22U);
		CHECK(scope.commit());
	}

	CHECK(versions[0] == 0U);
	CHECK(versions[1] == 11U);
	CHECK(versions[2] == 22U);
	CHECK(versions[3] == 22U);
}

TEST_CASE("Multithreading - Conflicting sort_by parallel systems and ExecGraph preserve each sort order") {
	TestWorld twld;

	for (const float x: {3.0f, 1.0f, 4.0f, 2.0f}) {
		const auto e = wld.add();
		wld.add<Position>(e, {x, 0.0f, 0.0f});
	}

	const auto sortAsc = []([[maybe_unused]] const ecs::World& world, const void* lhs, const void* rhs) {
		const auto& a = *static_cast<const Position*>(lhs);
		const auto& b = *static_cast<const Position*>(rhs);
		return (a.x < b.x) ? -1 : ((a.x > b.x) ? 1 : 0);
	};
	const auto sortDesc = []([[maybe_unused]] const ecs::World& world, const void* lhs, const void* rhs) {
		const auto& a = *static_cast<const Position*>(lhs);
		const auto& b = *static_cast<const Position*>(rhs);
		return (a.x > b.x) ? -1 : ((a.x < b.x) ? 1 : 0);
	};

	mt::SpinLock lock;
	cnt::darr<float> ascObserved;
	cnt::darr<float> descObserved;
	const auto sysAsc = wld.system()
													.all<Position>()
													.mode(ecs::QueryExecType::Parallel)
													.on_each([&](ecs::Iter& it) {
														core::lock_scope guard(lock);
														auto pos = it.view<Position>(0);
														GAIA_EACH(it) ascObserved.push_back(pos[i].x);
													})
													.entity();
	wld.acc_mut(sysAsc).smut<ecs::System_>().query(wld).sort_by<Position>(sortAsc);
	const auto sysDesc = wld.system()
													 .all<Position>()
													 .mode(ecs::QueryExecType::Parallel)
													 .on_each([&](ecs::Iter& it) {
														 core::lock_scope guard(lock);
														 auto pos = it.view<Position>(0);
														 GAIA_EACH(it) descObserved.push_back(pos[i].x);
													 })
													 .entity();
	wld.acc_mut(sysDesc).smut<ecs::System_>().query(wld).sort_by<Position>(sortDesc);

	// Run multiple ticks to verify both cold and already-compiled schedule paths.
	for (uint32_t tick = 0; tick < 3U; ++tick) {
		ascObserved.clear();
		descObserved.clear();
		wld.systems_run();

		CHECK(ascObserved.size() == 4U);
		if (ascObserved.size() == 4U) {
			CHECK(ascObserved[0] == doctest::Approx(1.0f));
			CHECK(ascObserved[1] == doctest::Approx(2.0f));
			CHECK(ascObserved[2] == doctest::Approx(3.0f));
			CHECK(ascObserved[3] == doctest::Approx(4.0f));
		}

		CHECK(descObserved.size() == 4U);
		if (descObserved.size() == 4U) {
			CHECK(descObserved[0] == doctest::Approx(4.0f));
			CHECK(descObserved[1] == doctest::Approx(3.0f));
			CHECK(descObserved[2] == doctest::Approx(2.0f));
			CHECK(descObserved[3] == doctest::Approx(1.0f));
		}
	}

	// Verify ExecGraph separates conflicting sorted queries across visibility phases.
	auto qAsc = wld.query().all<Position>().sort_by<Position>(sortAsc);
	auto qDesc = wld.query().all<Position>().sort_by<Position>(sortDesc);
	cnt::darr<float> graphAsc;
	cnt::darr<float> graphDesc;

	ecs::ExecGraph graph(wld);
	const auto hAsc = graph.add_query(
			qAsc,
			[&](ecs::Iter& it) {
				core::lock_scope guard(lock);
				auto pos = it.view<Position>(0);
				GAIA_EACH(it) graphAsc.push_back(pos[i].x);
			},
			ecs::QueryExecType::Parallel);
	const auto hDesc = graph.add_query(
			qDesc,
			[&](ecs::Iter& it) {
				core::lock_scope guard(lock);
				auto pos = it.view<Position>(0);
				GAIA_EACH(it) graphDesc.push_back(pos[i].x);
			},
			ecs::QueryExecType::Parallel);
	CHECK(hAsc.valid());
	CHECK(hDesc.valid());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.phase_cnt() >= 2U);

	for (uint32_t tick = 0; tick < 2U; ++tick) {
		graphAsc.clear();
		graphDesc.clear();
		CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
		CHECK(graphAsc.size() == 4U);
		CHECK(graphDesc.size() == 4U);
		if (graphAsc.size() == 4U) {
			CHECK(graphAsc[0] == doctest::Approx(1.0f));
			CHECK(graphAsc[1] == doctest::Approx(2.0f));
			CHECK(graphAsc[2] == doctest::Approx(3.0f));
			CHECK(graphAsc[3] == doctest::Approx(4.0f));
		}
		if (graphDesc.size() == 4U) {
			CHECK(graphDesc[0] == doctest::Approx(4.0f));
			CHECK(graphDesc[1] == doctest::Approx(3.0f));
			CHECK(graphDesc[2] == doctest::Approx(2.0f));
			CHECK(graphDesc[3] == doctest::Approx(1.0f));
		}
	}

	// Verify QueryJobBatch inserts a visibility completion boundary between conflicting sorted queries.
	cnt::darr<float> batchAsc;
	cnt::darr<float> batchDesc;
	ecs::QueryJobBatch batch(wld);
	batch.add(qAsc, [&](ecs::Iter& it) {
		core::lock_scope guard(lock);
		auto pos = it.view<Position>(0);
		GAIA_EACH(it) batchAsc.push_back(pos[i].x);
	});
	batch.add(qDesc, [&](ecs::Iter& it) {
		core::lock_scope guard(lock);
		auto pos = it.view<Position>(0);
		GAIA_EACH(it) batchDesc.push_back(pos[i].x);
	});
	CHECK(batch.run() == ecs::QueryJobBatch::Result::Completed);
	CHECK(batchAsc.size() == 4U);
	CHECK(batchDesc.size() == 4U);
	if (batchAsc.size() == 4U) {
		CHECK(batchAsc[0] == doctest::Approx(1.0f));
		CHECK(batchAsc[1] == doctest::Approx(2.0f));
		CHECK(batchAsc[2] == doctest::Approx(3.0f));
		CHECK(batchAsc[3] == doctest::Approx(4.0f));
	}
	if (batchDesc.size() == 4U) {
		CHECK(batchDesc[0] == doctest::Approx(4.0f));
		CHECK(batchDesc[1] == doctest::Approx(3.0f));
		CHECK(batchDesc[2] == doctest::Approx(2.0f));
		CHECK(batchDesc[3] == doctest::Approx(1.0f));
	}
}

#endif

TEST_CASE("Multithreading - Parse hybrid processor CPU lists") {
	CHECK(mt::detail::cpu_list_count("0-3,5,7-9\n") == 8);
	CHECK(mt::detail::cpu_list_count("12") == 1);
	CHECK(mt::detail::cpu_list_count("") == 0);
	CHECK(mt::detail::cpu_list_count("1-0") == 0);
	CHECK(mt::detail::cpu_list_count("0-3,3-5") == 0);
	CHECK(mt::detail::cpu_list_count("3-") == 0);
	CHECK(mt::detail::cpu_list_count("4294967296") == 0);
}

#if GAIA_ECS_TEST_HOOKS
TEST_CASE("Multithreading - MPMC readiness survives both sequence boundaries") {
	for (auto start: {UINT32_MAX, (uint32_t)INT32_MAX}) {
		mt::MpmcQueue<uint32_t, 4> queue(start);
		GAIA_FOR(8) {
			CHECK(queue.empty());
			CHECK(queue.try_push(i));
			CHECK_FALSE(queue.empty());
			uint32_t out = 0;
			CHECK(queue.try_pop(out));
			CHECK(out == i);
		}
	}
}
#endif

TEST_CASE("Multithreading - Job containers own outgoing dependency arrays") {
#if UINTPTR_MAX == UINT64_MAX
	static_assert(sizeof(mt::JobContainer) == 64);
	static_assert(sizeof(mt::ParallelCallbackRecord) == 48);
#endif
	mt::JobContainer a{}, b{};
	a.edges.pDeps = mem::AllocHelper::alloc<mt::JobHandle>(2);
	a.edges.depCnt = 2;
	b.edges.pDeps = mem::AllocHelper::alloc<mt::JobHandle>(3);
	b.edges.depCnt = 3;
	const auto* edges = a.edges.pDeps;
	b = GAIA_MOV(a);
	CHECK(a.edges.depCnt == 0);
	CHECK(b.edges.depCnt == 2);
	CHECK(b.edges.pDeps == edges);
}

TEST_CASE("Multithreading - Waiting on an old generation ignores an unsubmitted replacement") {
	auto& tp = mt::ThreadPool::get();
	tp.set_background_workers(0);
	tp.set_max_workers(1, 1);
	mt::Job first;
	first.func = [] {};
	const auto old = tp.sched(GAIA_MOV(first));
	tp.wait(old);
	mt::Job next;
	next.flags = mt::JobCreationFlags::ManualDelete;
	const auto replacement = tp.add(GAIA_MOV(next));
	CHECK(old.id() == replacement.id());
	CHECK(old.gen() != replacement.gen());
	tp.wait(old);
	tp.del(replacement);
}

TEST_CASE("Multithreading - Reset skips automatic jobs while rearming manual jobs") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(2, 2);
	std::atomic_uint32_t calls{0};
	mt::Job manual;
	manual.flags = mt::JobCreationFlags::ManualDelete;
	manual.func = [&] { ++calls; };
	const auto retained = tp.add(GAIA_MOV(manual));
	GAIA_FOR(128) {
		mt::Job automatic;
		automatic.func = [&] { ++calls; };
		mt::JobHandle handles[] = {tp.add(GAIA_MOV(automatic)), retained};
		tp.submit(std::span(handles));
		tp.reset(std::span(handles));
	}
	tp.del(retained);
	CHECK(calls.load() == 256);
}

TEST_CASE("Multithreading - Pool reconfiguration drains frame and background dependency chains") {
	auto& tp = mt::ThreadPool::get();
	tp.set_background_workers(0);
	tp.set_max_workers(1, 1);
	std::atomic_uint32_t calls{0};
	mt::Job a, b, c;
	a.func = [&] { ++calls; };
	b.func = [&] { ++calls; };
	c.func = [&] { ++calls; };
	b.flags = mt::JobCreationFlags::Background;
	const auto first = tp.add(GAIA_MOV(a));
	const auto second = tp.add(GAIA_MOV(b));
	const auto third = tp.add(GAIA_MOV(c));
	tp.dep(first, second);
	tp.dep(second, third);
	tp.submit(third);
	tp.submit(second);
	tp.submit(first);
	tp.set_max_workers(3, 1);
	CHECK(calls.load() == 3);

	std::atomic_bool lowExited{false};
	mt::WorkerHooks hooks{};
	hooks.pCtx = &lowExited;
	hooks.onExit = [](void* ctx, uint32_t idx) {
		if (idx == 2)
			((std::atomic_bool*)ctx)->store(true);
	};
	tp.set_worker_hooks(hooks);
	std::atomic_bool started{false};
	mt::Job high, low;
	high.func = [&] {
		started.store(true);
		while (!lowExited.load())
			std::this_thread::yield();
	};
	low.priority = mt::JobPriority::Low;
	low.func = [&] { ++calls; };
	const auto source = tp.add(GAIA_MOV(high));
	const auto target = tp.add(GAIA_MOV(low));
	tp.dep(source, target);
	tp.submit(target);
	tp.submit(source);
	while (!started.load())
		std::this_thread::yield();
	tp.set_worker_hooks({});
	CHECK(calls.load() == 4);
}

#if GAIA_ECS_TEST_HOOKS
TEST_CASE("Multithreading - Worker completion wakes a waiter on an unstaffed queue") {
	auto& tp = mt::ThreadPool::get();
	tp.set_background_workers(0);
	for (const bool background: {false, true}) {
		tp.set_max_workers(2, background ? 1U : 0U);
		std::atomic_bool running{false};
		std::atomic_bool ran{false};
		mt::Job source, target;
		source.priority = background ? mt::JobPriority::High : mt::JobPriority::Low;
		source.func = [&] {
			running.store(true);
			while (!tp.test_has_waiter())
				std::this_thread::yield();
		};
		target.flags = background ? mt::JobCreationFlags::Background : mt::JobCreationFlags::Default;
		target.func = [&] { ran.store(true); };
		const auto a = tp.add(GAIA_MOV(source));
		const auto b = tp.add(GAIA_MOV(target));
		tp.dep(a, b);
		tp.submit(b);
		tp.submit(a);
		while (!running.load())
			std::this_thread::yield();
		tp.wait(b);
		CHECK(ran.load());
	}
}
#endif

TEST_CASE("Multithreading - Stealing during repeated mixed priority startup") {
	auto& tp = mt::ThreadPool::get();
	tp.set_background_workers(1);
	std::atomic_uint32_t count{0};
	GAIA_FOR(12) {
		tp.set_max_workers(5, i % 5);
		mt::Job high, low;
		high.func = [&] { ++count; };
		low.priority = mt::JobPriority::Low;
		low.func = [&] { ++count; };
		const auto a = tp.sched(GAIA_MOV(high));
		const auto b = tp.sched(GAIA_MOV(low));
		tp.wait(a);
		tp.wait(b);
	}
	CHECK(count.load() == 24);
	tp.set_background_workers(0);
	tp.set_max_workers(tp.hw_thread_cnt(), tp.hw_thread_cnt());
}

TEST_CASE("Multithreading - SemaphoreFast initial count") {
	mt::SemaphoreFast sem(2);
	sem.wait();
	sem.wait();
	sem.release(1);
	sem.wait();
	CHECK(true);
}

TEST_CASE("Multithreading - Event is non-copyable and non-movable") {
	static_assert(!std::is_copy_constructible_v<mt::Event>);
	static_assert(!std::is_copy_assignable_v<mt::Event>);
	static_assert(!std::is_move_constructible_v<mt::Event>);
	static_assert(!std::is_move_assignable_v<mt::Event>);
	CHECK(true);
}

TEST_CASE("ECS - Custom ExecPool deferred drain") {
	TestWorld twld;
	(void)wld.add<Acceleration>();
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

	ecs::ExecPool customPool(wld, 2);
	auto qOuter = wld.query().all<Position>();
	auto q = wld.query().all<Position&>();
	wld.sync_queries();
	ecs::QueryWork work;

	// Hold an outer World lock via an outer query iteration while ExecScope uses a custom ExecPool.
	qOuter.each([&](ecs::Iter&) {
		ecs::ExecScopeDesc desc{};
		desc.pPool = &customPool;
		desc.syncQueries = false;
		ecs::ExecScope scope(wld, desc);
		CHECK(work.prepare(q) == ecs::QueryJobStatus::Ready);
		auto& worker = customPool.worker(0);
		work.run_range({0, work.batch_cnt()}, worker, [&](ecs::Iter& it) {
			auto pv = it.view_mut<Position>();
			pv[0].x = 42.0f;
			worker.cmd_buffer().add<Acceleration>(it.view<ecs::Entity>()[0], {7.0f, 8.0f, 9.0f});
		});
		CHECK(scope.commit());
		// Outer lock still held: deferred command has not replayed yet.
		CHECK_FALSE(wld.has<Acceleration>(e));
	});

	// Releasing the outer lock must drain the custom ExecPool's deferred command slices.
	CHECK(wld.has<Acceleration>(e));
	CHECK(wld.get<Acceleration>(e).x == 7.0f);
	CHECK(wld.get<Position>(e).x == 42.0f);
}

TEST_CASE("ECS - ExecGraph task to sorted query barrier") {
	TestWorld twld;
	cnt::darray<ecs::Entity> ents;
	GAIA_FOR(16) {
		const auto e = wld.add();
		wld.add<Position>(e, {(float)(16 - i), 0.0f, 0.0f});
		ents.push_back(e);
	}

	const ecs::Entity posId = wld.add<Position>().entity;
	auto qSorted = wld.query().all<Position>().sort_by<Position>([](const ecs::World&, const void* a, const void* b) {
		const auto& pa = *static_cast<const Position*>(a);
		const auto& pb = *static_cast<const Position*>(b);
		return pa.x < pb.x ? -1 : (pa.x > pb.x ? 1 : 0);
	});
	// Prime initial sort order (1..16)
	CHECK(qSorted.count() == 16);

	struct SortTaskCtx {
		ecs::World* pWorld;
		cnt::darray<ecs::Entity>* pEnts;
		cnt::darray<float> seen;
	};
	SortTaskCtx ctx{&wld, &ents, {}};

	ecs::ExecGraph graph(wld);
	ecs::ExecTaskDesc task{};
	task.pCtx = &ctx;
	task.mode = ecs::ExecTaskMode::Serial;
	task.execType = ecs::QueryExecType::Parallel;
	task.writes = std::span<const ecs::Entity>(&posId, 1);
	task.invokeFn = [](void* p, ecs::WorkerExecCtx*) {
		auto& c = *static_cast<SortTaskCtx*>(p);
		// Flip sort keys so e0 becomes largest and e15 becomes smallest.
		GAIA_EACH(*c.pEnts) {
			c.pWorld->sset<Position>((*c.pEnts)[i]) = {(float)(i + 100), 0.0f, 0.0f};
			c.pWorld->modify<Position, false>((*c.pEnts)[i]);
		}
	};
	const auto hTask = graph.add_task(task);
	const auto hQuery = graph.add_query(
			qSorted,
			[&](const Position& p) {
				ctx.seen.push_back(p.x);
			},
			ecs::QueryExecType::Default);
	CHECK(hTask.valid());
	CHECK(hQuery.valid());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	// Task writing Position -> sorted Query reading Position must be split across visibility phases.
	CHECK(graph.phase_cnt() >= 2U);
	CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
	CHECK(ctx.seen.size() == 16U);
	for (uint32_t i = 1; i < ctx.seen.size(); ++i)
		CHECK(ctx.seen[i - 1] <= ctx.seen[i]);
}

TEST_CASE("ECS - ExecGraph sorted query to task barrier and plan freshness") {
	TestWorld twld;
	const ecs::Entity posId = wld.add<Position>().entity;
	GAIA_FOR(8) {
		const auto e = wld.add();
		wld.add<Position>(e, {(float)(8 - i), 0.0f, 0.0f});
	}

	auto qSorted = wld.query().all<Position>().sort_by<Position>([](const ecs::World&, const void* a, const void* b) {
		const auto& pa = *static_cast<const Position*>(a);
		const auto& pb = *static_cast<const Position*>(b);
		return pa.x < pb.x ? -1 : (pa.x > pb.x ? 1 : 0);
	});

	ecs::ExecGraph graph(wld);
	uint32_t queryHits = 0;
	uint32_t taskHits = 0;
	ecs::ExecTaskDesc task{};
	task.pCtx = &taskHits;
	task.mode = ecs::ExecTaskMode::Serial;
	task.execType = ecs::QueryExecType::Parallel;
	task.reads = std::span<const ecs::Entity>(&posId, 1);
	task.invokeFn = [](void* p, ecs::WorkerExecCtx*) {
		++(*static_cast<uint32_t*>(p));
	};
	const auto hQuery = graph.add_query(
			qSorted,
			[&](const Position&) {
				++queryHits;
			},
			ecs::QueryExecType::Default);
	const auto hTask = graph.add_task(task);
	CHECK(hQuery.valid());
	CHECK(hTask.valid());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.compiled());
	// Sorted query -> task reading the sorted component must be separated across visibility phases.
	CHECK(graph.phase_cnt() >= 2U);
	CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
	CHECK(queryHits == 8U);
	CHECK(taskHits == 1U);

	// Mutating a registered query invalidates the cached plan and compile() rebuilds it.
	qSorted.main_thread(true);
	CHECK_FALSE(graph.compiled());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.compiled());

	// Prefab instantiation and non-inheritable Is edges do not invalidate the cached plan.
	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {1.0f, 0.0f, 0.0f});
	(void)wld.instantiate(prefab);
	const auto plainA = wld.add();
	const auto plainB = wld.add();
	wld.add(plainA, ecs::Pair(ecs::Is, plainB));
	CHECK(graph.compiled());

	// Changing component inheritance (Is targeting an Inheritable base) invalidates the cached plan.
	const auto base = wld.add();
	const auto derived = wld.add();
	wld.add(base, ecs::Inheritable);
	wld.add(derived, ecs::Pair(ecs::Is, base));
	CHECK_FALSE(graph.compiled());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.compiled());

	// Even with component bases present, instantiating a prefab still keeps the cached plan fresh.
	(void)wld.instantiate(prefab);
	CHECK(graph.compiled());

	// Compiling an empty graph reports compiled() == true even when component inheritance exists in the world.
	ecs::ExecGraph emptyGraph(wld);
	CHECK(emptyGraph.compile() == ecs::ExecGraph::Result::Empty);
	CHECK(emptyGraph.compiled());
}

TEST_CASE("ECS - ExecGraph task reading component to sorted query barrier") {
	TestWorld twld;
	const ecs::Entity posId = wld.add<Position>().entity;
	GAIA_FOR(8) {
		const auto e = wld.add();
		wld.add<Position>(e, {(float)(8 - i), 0.0f, 0.0f});
	}

	auto qSorted = wld.query().all<Position>().sort_by<Position>([](const ecs::World&, const void* a, const void* b) {
		const auto& pa = *static_cast<const Position*>(a);
		const auto& pb = *static_cast<const Position*>(b);
		return pa.x < pb.x ? -1 : (pa.x > pb.x ? 1 : 0);
	});

	struct ReadCtx {
		ecs::World* pWorld;
		float firstSeen = -1.0f;
	};
	ReadCtx readCtx{&wld};
	ecs::ExecTaskDesc task{};
	task.pCtx = &readCtx;
	task.mode = ecs::ExecTaskMode::Serial;
	task.execType = ecs::QueryExecType::Parallel;
	task.reads = std::span<const ecs::Entity>(&posId, 1);
	task.invokeFn = [](void* p, ecs::WorkerExecCtx*) {
		auto& c = *static_cast<ReadCtx*>(p);
		c.pWorld->uquery().all<Position>().each([&](const Position& pos) {
			if (c.firstSeen < 0.0f)
				c.firstSeen = pos.x;
		});
	};

	cnt::darray<float> sortedSeen;
	ecs::ExecGraph graph(wld);
	const auto hTask = graph.add_task(task);
	const auto hQuery = graph.add_query(
			qSorted,
			[&](const Position& p) {
				sortedSeen.push_back(p.x);
			},
			ecs::QueryExecType::Default);
	CHECK(hTask.valid());
	CHECK(hQuery.valid());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	// Task reading Position -> sorted Query reading Position must be separated across visibility phases.
	CHECK(graph.phase_cnt() >= 2U);
	CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
	CHECK(readCtx.firstSeen == 8.0f);
	CHECK(sortedSeen.size() == 8U);
	for (uint32_t i = 1; i < sortedSeen.size(); ++i)
		CHECK(sortedSeen[i - 1] <= sortedSeen[i]);

	// Sorting reorders whole chunk rows, so a task reading an unrelated component on the same entities
	// must also be separated from the sorted query in both directions.
	{
		TestWorld twld2;
		const ecs::Entity rotId = twld2.m_w.add<Rotation>().entity;
		GAIA_FOR(8) {
			const auto e = twld2.m_w.add();
			twld2.m_w.add<Position>(e, {(float)(8 - i), 0.0f, 0.0f});
			twld2.m_w.add<Rotation>(e, {(float)(8 - i), 0.0f, 0.0f, 0.0f});
		}
		auto qSortPos = twld2.m_w.query().all<Position>().sort_by<Position>(
				[](const ecs::World&, const void* a, const void* b) {
					const auto& pa = *static_cast<const Position*>(a);
					const auto& pb = *static_cast<const Position*>(b);
					return pa.x < pb.x ? -1 : (pa.x > pb.x ? 1 : 0);
				});

		struct RotReadCtx {
			ecs::World* pWorld;
			float firstSeen = -1.0f;
		};
		RotReadCtx rotCtx{&twld2.m_w};
		ecs::ExecTaskDesc rotTask{};
		rotTask.pCtx = &rotCtx;
		rotTask.mode = ecs::ExecTaskMode::Serial;
		rotTask.execType = ecs::QueryExecType::Parallel;
		rotTask.reads = std::span<const ecs::Entity>(&rotId, 1);
		rotTask.invokeFn = [](void* p, ecs::WorkerExecCtx*) {
			auto& c = *static_cast<RotReadCtx*>(p);
			c.pWorld->uquery().all<Rotation>().each([&](const Rotation& r) {
				if (c.firstSeen < 0.0f)
					c.firstSeen = r.x;
			});
		};

		ecs::ExecGraph gBefore(twld2.m_w);
		gBefore.add_task(rotTask);
		gBefore.add_query(qSortPos, [](const Position&) {}, ecs::QueryExecType::Default);
		CHECK(gBefore.compile() == ecs::ExecGraph::Result::Completed);
		CHECK(gBefore.phase_cnt() >= 2U);
		CHECK(gBefore.run() == ecs::ExecGraph::Result::Completed);
		CHECK(rotCtx.firstSeen == 8.0f);

		ecs::ExecGraph gAfter(twld2.m_w);
		gAfter.add_query(qSortPos, [](const Position&) {}, ecs::QueryExecType::Default);
		gAfter.add_task(rotTask);
		CHECK(gAfter.compile() == ecs::ExecGraph::Result::Completed);
		CHECK(gAfter.phase_cnt() >= 2U);
	}
}

namespace {
	struct PullPlanBase {
		GAIA_INHERITABLE();
		int hp = 0;
	};
	struct PullPlanMid {
		GAIA_INHERITABLE();
		int hp = 0;
		int armor = 0;
	};
	struct PullPlanLeaf {
		int hp = 0;
		int armor = 0;
		int rage = 0;
	};
} // namespace

TEST_CASE("ECS - ExecGraph pull mode keeps the compiled plan until the next compile") {
	TestWorld twld;

	struct Ctx {
		ecs::World* pWorld;
		ecs::Entity base, mid, leaf;
		uint32_t firstRuns = 0;
		uint32_t lastRuns = 0;
	};
	Ctx ctx{&wld, wld.add<PullPlanBase>().entity, wld.add<PullPlanMid>().entity, wld.add<PullPlanLeaf>().entity};

	auto qBase = wld.query().all<PullPlanBase&>();
	auto qMid = wld.query().all<PullPlanMid&>();
	auto qLeaf = wld.query().all<PullPlanLeaf&>();
	qBase.structural(true);
	qMid.structural(true);
	qLeaf.structural(true);

	uint32_t baseRuns = 0;
	uint32_t midRuns = 0;
	uint32_t leafRuns = 0;

	ecs::ExecTaskDesc first{};
	first.pCtx = &ctx;
	first.mode = ecs::ExecTaskMode::MainThread;
	first.invokeFn = [](void* p, ecs::WorkerExecCtx*) {
		auto& c = *static_cast<Ctx*>(p);
		if (c.firstRuns++ != 0)
			return;
		// Linking the components makes all three queries conflict, which changes the phase layout.
		c.pWorld->as(c.mid, c.base);
		c.pWorld->as(c.leaf, c.mid);
		c.pWorld->add<PullPlanLeaf>(c.pWorld->add(), {1, 2, 3});
	};
	ecs::ExecTaskDesc last{};
	last.pCtx = &ctx;
	last.mode = ecs::ExecTaskMode::MainThread;
	last.invokeFn = [](void* p, ecs::WorkerExecCtx*) {
		++static_cast<Ctx*>(p)->lastRuns;
	};

	ecs::ExecGraph graph(wld);
	graph.add_task(first);
	graph.add_query(qBase, [&](ecs::Iter&) {
		++baseRuns;
	});
	graph.add_query(qMid, [&](ecs::Iter&) {
		++midRuns;
	});
	graph.add_query(qLeaf, [&](ecs::Iter&) {
		++leafRuns;
	});
	graph.add_task(last);

	ecs::ExecPool pool(wld, 1);
	auto run_frame = [&] {
		for (uint32_t p = 0; p < graph.phase_cnt(); ++p) {
			if (graph.phase_is_main_thread(p)) {
				CHECK(graph.run_main_thread_phase(p) == ecs::ExecGraph::Result::Completed);
				continue;
			}

			ecs::ExecScope scope(wld, {&pool, false});
			ecs::ExecGraph::PreparedPhase phase;
			CHECK(graph.prepare_phase(p, scope, phase) == ecs::QueryJobStatus::Ready);
			const auto nodes = phase.nodes();
			for (uint32_t i = 0; i < nodes.size(); ++i) {
				if (nodes[i].itemCnt != 0)
					phase.run_range(i, {0, nodes[i].itemCnt}, pool.worker(0));
			}
			scope.commit();
		}
	};

	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.phase_cnt() == 3U);

	// The first task changes the plan inputs, but this frame keeps stepping through the plan it started with.
	run_frame();
	CHECK(graph.phase_cnt() == 3U);
	CHECK(ctx.firstRuns == 1U);
	CHECK(baseRuns == 1U);
	CHECK(midRuns == 1U);
	CHECK(leafRuns == 1U);
	CHECK(ctx.lastRuns == 1U);

	// The next compile() picks the change up and splits the conflicting queries into their own phases.
	CHECK_FALSE(graph.compiled());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.phase_cnt() == 5U);
	run_frame();
	CHECK(ctx.firstRuns == 2U);
	CHECK(baseRuns == 2U);
	CHECK(midRuns == 2U);
	CHECK(leafRuns == 2U);
	CHECK(ctx.lastRuns == 2U);
}

TEST_CASE("ECS - ExecGraph All wildcard conflict") {
	TestWorld twld;
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

	// Wildcard All on Task writes must conflict with a Query reading any component.
	ecs::ExecGraph wildcardGraph(wld);
	const ecs::Entity allId = ecs::All;
	ecs::ExecTaskDesc allTask{};
	allTask.mode = ecs::ExecTaskMode::Serial;
	allTask.execType = ecs::QueryExecType::Parallel;
	allTask.writes = std::span<const ecs::Entity>(&allId, 1);
	allTask.structural = true;
	allTask.invokeFn = [](void*, ecs::WorkerExecCtx*) {};
	auto qReadPos = wld.query().all<Position>();
	CHECK(wildcardGraph.add_task(allTask).valid());
	CHECK(wildcardGraph.add_query(qReadPos, [](const Position&) {}, ecs::QueryExecType::Parallel).valid());
	CHECK(wildcardGraph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(wildcardGraph.phase_cnt() >= 2U);
}

TEST_CASE("ECS - ExecGraph per-range mutable query callback") {
	TestWorld twld;
	GAIA_FOR(2048) {
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});
	}

	auto q = wld.query().all<Position&>();
	std::atomic_uint32_t totalVisited{0};
	uint32_t localScratch = 0;

	ecs::ExecGraph graph(wld);
	const auto h = graph.add_query(
			q,
			[localScratch, &totalVisited](ecs::Iter& it) mutable {
				auto pv = it.view_mut<Position>();
				GAIA_EACH(it) {
					++localScratch;
					pv[i].y = (float)localScratch;
					totalVisited.fetch_add(1, std::memory_order_relaxed);
				}
			},
			ecs::QueryExecType::Parallel);
	CHECK(h.valid());
	CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
	CHECK(totalVisited.load() == 2048U);
	// Outer localScratch must remain untouched because each range ran on its own copy.
	CHECK(localScratch == 0U);
}

TEST_CASE("ExecScope - commit defers drains while world is locked") {
	TestWorld twld;
	(void)wld.add<Acceleration>();
	(void)wld.add<Rotation>();
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

	ecs::ExecPool poolA(wld, 1);
	ecs::ExecPool poolB(wld, 1);
	auto qOuter = wld.query().all<Position>();
	auto qWork = wld.query().all<Position>();
	wld.sync_queries();
	ecs::QueryWork work;

	qOuter.each([&](ecs::Iter&) {
		{
			ecs::ExecScopeDesc descA{};
			descA.pPool = &poolA;
			descA.syncQueries = false;
			ecs::ExecScope scopeA(wld, descA);
			CHECK(work.prepare(qWork) == ecs::QueryJobStatus::Ready);
			auto& w0 = poolA.worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter& it) {
				w0.cmd_buffer().add<Acceleration>(it.view<ecs::Entity>()[0], {5.0f, 6.0f, 7.0f});
			});
			CHECK(scopeA.commit());
		}
		{
			ecs::ExecScopeDesc descB{};
			descB.pPool = &poolB;
			descB.syncQueries = false;
			ecs::ExecScope scopeB(wld, descB);
			CHECK(work.prepare(qWork) == ecs::QueryJobStatus::Ready);
			auto& w0 = poolB.worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter& it) {
				w0.cmd_buffer().add<Rotation>(it.view<ecs::Entity>()[0], {1.0f, 2.0f, 3.0f, 4.0f});
			});
			CHECK(scopeB.commit());
		}
		CHECK_FALSE(wld.has<Acceleration>(e));
		CHECK_FALSE(wld.has<Rotation>(e));
	});

	CHECK(wld.has<Acceleration>(e));
	CHECK(wld.has<Rotation>(e));
	CHECK(wld.get<Acceleration>(e).x == 5.0f);
	CHECK(wld.get<Rotation>(e).w == 4.0f);
}

TEST_CASE("ExecScope - deferred drains preserve global commit order") {
	TestWorld twld;
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});
	wld.add<Scale>(e, {0.0f, 0.0f, 0.0f});

	cnt::darray<float> seenValues;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Position>()
			.on_each([&](const Position& p) {
				seenValues.push_back(p.x);
			})
			.entity();

	ecs::ExecPool* pNestedPool = nullptr;
	auto qWork = wld.query().all<Position>();
	wld.sync_queries();
	ecs::QueryWork work;

	auto runWorkOnPool = [&](ecs::ExecPool& pool, const ecs::QueryWork& prepared, float val) {
		auto& w0 = pool.worker(0);
		prepared.run_range({0, prepared.batch_cnt()}, w0, [&](ecs::Iter& it) {
			w0.cmd_buffer().set<Position>(it.view<ecs::Entity>()[0], {val, 0.0f, 0.0f});
		});
	};

	auto runScope = [&](ecs::ExecPool* pPool, float first, float second = 0.0f) {
		ecs::ExecScope scope(wld, {pPool, false});
		auto& pool = scope.pool();
		auto record = [&](float val) {
			CHECK(work.prepare(qWork) == ecs::QueryJobStatus::Ready);
			runWorkOnPool(pool, work, val);
		};
		record(first);
		if (second != 0.0f)
			record(second);
		CHECK(scope.commit());
	};

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Scale>()
			.on_each([&](const Scale&) {
				if (pNestedPool != nullptr) {
					auto* pPool = pNestedPool;
					pNestedPool = nullptr;
					ecs::lock(wld);
					runScope(pPool, 99.0f);
					ecs::unlock(wld);
				}
			})
			.entity();

	auto checkSequence = [&](std::initializer_list<float> expected) {
		CHECK(seenValues.size() == (uint32_t)expected.size());
		if (seenValues.size() == (uint32_t)expected.size()) {
			uint32_t idx = 0;
			float last = 0.0f;
			for (float v: expected) {
				CHECK(seenValues[idx++] == v);
				last = v;
			}
			CHECK(wld.get<Position>(e).x == last);
		}
	};

	// 1. Two distinct custom pools under an outer lock replay A then B.
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::ExecPool poolB(wld, 1);
		ecs::lock(wld);
		runScope(&poolA, 10.0f);
		runScope(&poolB, 20.0f);
		CHECK(wld.get<Position>(e).x == 1.0f);
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({10.0f, 20.0f});
	}

	// 2. Custom pool A then default pool under an outer lock replay A then default.
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::lock(wld);
		runScope(&poolA, 11.0f);
		runScope(nullptr, 21.0f);
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({11.0f, 21.0f});
	}

	// 3. Repeated pool A, B, A under an outer lock replays 1 -> 2 -> 3 without interleaving.
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::ExecPool poolB(wld, 1);
		ecs::lock(wld);
		runScope(&poolA, 12.0f);
		runScope(&poolB, 22.0f);
		runScope(&poolA, 32.0f);
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({12.0f, 22.0f, 32.0f});
	}

	// 4. Pool A committed under lock, then unlock, then pool B commits while unlocked -> A then B.
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::ExecPool poolB(wld, 1);
		ecs::lock(wld);
		runScope(&poolA, 13.0f);
		ecs::unlock(wld);
		runScope(&poolB, 23.0f);
		checkSequence({13.0f, 23.0f});
	}

	// 5. Two scopes on the default pool under an outer lock keep commit order across scopes.
	{
		seenValues.clear();
		ecs::lock(wld);
		runScope(nullptr, 14.0f, 24.0f);
		runScope(nullptr, 34.0f);
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({14.0f, 24.0f, 34.0f});
	}

	// 6. Destroying an earlier pending pool preserves commit order of the remaining pools.
	{
		seenValues.clear();
		ecs::ExecPool poolB(wld, 1);
		ecs::ExecPool poolC(wld, 1);
		ecs::lock(wld);
		auto* pPoolA = new ecs::ExecPool(wld, 1);
		runScope(pPoolA, 15.0f);
		runScope(&poolB, 25.0f);
		runScope(&poolC, 35.0f);
		delete pPoolA;
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({25.0f, 35.0f});
	}

	// 7. Reused QueryWork, reverse-prepared works, and explicit workOrders still respect commit order.
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::ExecPool poolB(wld, 1);
		ecs::QueryWork reused;
		CHECK(reused.prepare(qWork) == ecs::QueryJobStatus::Ready);
		ecs::lock(wld);
		{
			ecs::ExecScope s(wld, {&poolA, false});
			runWorkOnPool(poolA, reused, 16.0f);
			CHECK(s.commit());
		}
		{
			ecs::ExecScope s(wld, {&poolB, false});
			runWorkOnPool(poolB, reused, 26.0f);
			CHECK(s.commit());
		}
		{
			ecs::ExecScope s(wld, {&poolA, false});
			runWorkOnPool(poolA, reused, 36.0f);
			CHECK(s.commit());
		}
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({16.0f, 26.0f, 36.0f});
	}
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::ExecPool poolB(wld, 1);
		ecs::lock(wld);
		{
			ecs::ExecScope s(wld, {&poolA, false});
			ecs::QueryWork explicitHigh;
			CHECK(explicitHigh.prepare(qWork, {ecs::Constraints::EnabledOnly, 5U}) == ecs::QueryJobStatus::Ready);
			runWorkOnPool(poolA, explicitHigh, 17.0f);
			CHECK(s.commit());
		}
		{
			ecs::ExecScope s(wld, {&poolB, false});
			ecs::QueryWork explicitLow;
			CHECK(explicitLow.prepare(qWork, {ecs::Constraints::EnabledOnly, 3U}) == ecs::QueryJobStatus::Ready);
			runWorkOnPool(poolB, explicitLow, 27.0f);
			CHECK(s.commit());
		}
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({17.0f, 27.0f});
	}

	// 8. Scope-local workOrder stays invariant across frames when mixed with explicit workOrder.
	{
		ecs::ExecPool poolA(wld, 1);
		GAIA_FOR_(120, frame) {
			(void)frame;
			ecs::ExecScope s(wld, {&poolA, false});
			ecs::QueryWork autoWork, explicitWork;
			CHECK(autoWork.prepare(qWork) == ecs::QueryJobStatus::Ready);
			CHECK(explicitWork.prepare(qWork, {ecs::Constraints::EnabledOnly, 50U}) == ecs::QueryJobStatus::Ready);
			runWorkOnPool(poolA, autoWork, 1.0f);
			runWorkOnPool(poolA, explicitWork, 2.0f);
			CHECK(s.commit());
			CHECK(wld.get<Position>(e).x == 2.0f);
		}
	}

	// 9. An observer committing a nested scope under a balanced lock drains before commit_cmd_buffer_st returns.
	{
		seenValues.clear();
		ecs::ExecPool poolA(wld, 1);
		ecs::ExecPool poolB(wld, 1);
		ecs::ExecPool poolC(wld, 1);
		pNestedPool = &poolC;
		ecs::lock(wld);
		{
			ecs::ExecScope s(wld, {&poolA, false});
			CHECK(work.prepare(qWork) == ecs::QueryJobStatus::Ready);
			auto& w0 = poolA.worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter& it) {
				w0.cmd_buffer().set<Scale>(it.view<ecs::Entity>()[0], {1.0f, 1.0f, 1.0f});
			});
			CHECK(s.commit());
		}
		runScope(&poolB, 28.0f);
		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);
		checkSequence({28.0f, 99.0f});
	}

	// 10. Parked slices from an unlocked commit X must replay before a newer scope Y committed by X's OnSet observer.
	{
		TestWorld twldPark;
		(void)twldPark.m_w.add<Acceleration>();
		const auto ep = twldPark.m_w.add();
		twldPark.m_w.add<Position>(ep, {0.0f, 0.0f, 0.0f});
		twldPark.m_w.add<Acceleration>(ep, {0.0f, 0.0f, 0.0f});

		ecs::ExecPool poolX(twldPark.m_w, 1);
		ecs::ExecPool poolY(twldPark.m_w, 1);
		auto qMut = twldPark.m_w.query().all<Position&>();
		auto qRead = twldPark.m_w.query().all<Position>();
		bool armed = false;

		auto runParkScope = [&](ecs::ExecPool& p, ecs::Query& q, bool touchPos, float val) {
			ecs::ExecScope s(twldPark.m_w, {&p, false});
			ecs::QueryWork pw;
			CHECK(pw.prepare(q) == ecs::QueryJobStatus::Ready);
			auto& ctx = p.worker(0);
			pw.run_range({0, pw.batch_cnt()}, ctx, [&](ecs::Iter& it) {
				if (touchPos)
					it.view_mut<Position>(0)[0].x = 1.0f;
				ctx.cmd_buffer().set<Acceleration>(ep, {val, 0.0f, 0.0f});
			});
			CHECK(s.commit());
		};

		(void)twldPark.m_w.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position&) {
					if (!armed)
						return;
					armed = false;
					ecs::lock(twldPark.m_w);
					runParkScope(poolY, qRead, false, 2.0f);
				})
				.entity();

		twldPark.m_w.sync_queries();
		armed = true;
		runParkScope(poolX, qMut, true, 1.0f);
		ecs::unlock(twldPark.m_w);
		ecs::commit_cmd_buffer_st(twldPark.m_w);
		CHECK(twldPark.m_w.get<Acceleration>(ep).x == 2.0f);
	}

	// 11. Component versions published across multiple pools never overwrite a newer version with an older one.
	{
		TestWorld twldVer;
		const auto ev = twldVer.m_w.add();
		twldVer.m_w.add<Position>(ev, {0.0f, 0.0f, 0.0f});

		ecs::ExecPool poolA(twldVer.m_w, 1);
		ecs::ExecPool poolB(twldVer.m_w, 1);
		auto qMut = twldVer.m_w.query().all<Position&>();
		auto qChanged = twldVer.m_w.query().all<Position>().changed<Position>();

		auto countChanged = [&]() {
			uint32_t hits = 0U;
			qChanged.each([&](const Position&) {
				++hits;
			});
			return hits;
		};
		auto writePos = [&](ecs::ExecPool& p, float val) {
			ecs::ExecScope s(twldVer.m_w, {&p, false});
			ecs::QueryWork pw;
			CHECK(pw.prepare(qMut) == ecs::QueryJobStatus::Ready);
			pw.run_range({0, pw.batch_cnt()}, p.worker(0), [&](ecs::Iter& it) {
				it.view_mut<Position>(0)[0].x = val;
			});
			CHECK(s.commit());
		};

		twldVer.m_w.sync_queries();
		(void)countChanged();
		CHECK(countChanged() == 0U);
		ecs::lock(twldVer.m_w);
		writePos(poolA, 1.0f);
		writePos(poolB, 2.0f);
		CHECK(countChanged() == 0U);
		writePos(poolA, 3.0f);
		ecs::unlock(twldVer.m_w);
		ecs::commit_cmd_buffer_st(twldVer.m_w);
		CHECK(countChanged() == 1U);
		CHECK(twldVer.m_w.get<Position>(ev).x == 3.0f);
	}

	// 12. Overlapping unscoped Query::job()s finalizing out of order stay deterministic and race-free.
	{
		auto runOverlap = [](bool slowRecordsEarly) -> float {
			TestWorld twldJob;
			(void)twldJob.m_w.add<Acceleration>();
			const auto target = twldJob.m_w.add();
			twldJob.m_w.add<Acceleration>(target, {0.0f, 0.0f, 0.0f});
			const auto ea = twldJob.m_w.add();
			twldJob.m_w.add<Position>(ea, {0.0f, 0.0f, 0.0f});
			const auto eb = twldJob.m_w.add();
			twldJob.m_w.add<Rotation>(eb, {0.0f, 0.0f, 0.0f, 1.0f});

			auto qa = twldJob.m_w.query().all<Position>();
			auto qb = twldJob.m_w.query().all<Rotation>();

			std::atomic_bool started{false};
			std::atomic_bool release{false};
			auto slow = qa.job(
					[&, target](ecs::Iter& it) {
						if (slowRecordsEarly)
							it.cmd_buffer_st().set<Acceleration>(target, {1.0f, 0.0f, 0.0f});
						started.store(true, std::memory_order_release);
						while (!release.load(std::memory_order_acquire))
							std::this_thread::yield();
						if (!slowRecordsEarly)
							it.cmd_buffer_st().set<Acceleration>(target, {1.0f, 0.0f, 0.0f});
					},
					ecs::QueryExecType::Parallel);
			auto fast = qb.job(
					[target](ecs::Iter& it) {
						it.cmd_buffer_st().set<Acceleration>(target, {2.0f, 0.0f, 0.0f});
					},
					ecs::QueryExecType::Parallel);

			slow.submit();
			while (!started.load(std::memory_order_acquire))
				std::this_thread::yield();
			fast.submit();
			fast.wait();
			fast.del();
			release.store(true, std::memory_order_release);
			slow.wait();
			slow.del();
			ecs::commit_cmd_buffer_st(twldJob.m_w);
			return twldJob.m_w.get<Acceleration>(target).x;
		};
		CHECK(runOverlap(true) == 2.0f);
		CHECK(runOverlap(false) == 2.0f);
	}
}

TEST_CASE("ExecPool - drain_pending_cmd_slices recycles buffers into overflow workers") {
	TestWorld twld;
	const auto posComp = wld.add<Position>().entity;
	(void)wld.add<Rotation>();
	(void)wld.add<Acceleration>();
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});
	wld.add<Rotation>(e, {0.0f, 0.0f, 0.0f, 1.0f});

	bool lockedOnce = false;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Position>()
			.on_each([&](const Position&) {
				if (!lockedOnce) {
					lockedOnce = true;
					ecs::lock(wld);
				}
			})
			.entity();

	ecs::ExecPool pool(wld, 1);
	ecs::WorkerExecCtx* pOverflowCtx = nullptr;
	uint32_t overflowIdx = 0U;

	{
		ecs::ExecScope scope(wld, {&pool, false});
		auto lease0 = ecs::detail::exec_worker_acquire(wld, pool, 0);
		CHECK(lease0.pCtx != nullptr);
		if (lease0.pCtx != nullptr) {
			CHECK(lease0.pCtx->worker_idx() == 0U);

			ecs::detail::exec_worker_set_batch(*lease0.pCtx, (1ULL << 32) | 1U);
			lease0.pCtx->cmd_buffer().set<Rotation>(e, {10.0f, 0.0f, 0.0f, 1.0f});
			lease0.pCtx->cmd_buffer().add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
			lease0.pCtx->record_on_set(posComp, e);

			std::thread overflowThread([&]() {
				auto lease1 = ecs::detail::exec_worker_acquire(wld, pool, 0);
				if (lease1.pCtx != nullptr) {
					pOverflowCtx = lease1.pCtx;
					overflowIdx = lease1.pCtx->worker_idx();
					ecs::detail::exec_worker_set_batch(*lease1.pCtx, (1ULL << 32) | 2U);
					lease1.pCtx->cmd_buffer().set<Rotation>(e, {20.0f, 0.0f, 0.0f, 1.0f});
					ecs::detail::exec_worker_release(lease1);
				}
			});
			overflowThread.join();

			ecs::detail::exec_worker_release(lease0);
		}
		CHECK(scope.commit());
	}

	CHECK(pOverflowCtx != nullptr);
	CHECK(overflowIdx == pool.worker_cnt());
	CHECK(lockedOnce);

	// The observer locked the world during drain_to_world, parking both slices and detaching both buffers.
	ecs::unlock(wld);
	CHECK(wld.get<Rotation>(e).x == 0.0f);
	CHECK_FALSE(wld.has<Acceleration>(e));
	CHECK_FALSE(pool.worker(0).test_has_cmd_buffer());
	if (pOverflowCtx != nullptr)
		CHECK_FALSE(pOverflowCtx->test_has_cmd_buffer());

	// Direct pending-slice drain must replay both slices in sortKey order and recycle both buffers.
	ecs::ExecPool::drain_pending_cmd_slices(wld, &pool);
	CHECK(wld.get<Rotation>(e).x == 20.0f);
	CHECK(wld.has<Acceleration>(e));
	CHECK(wld.get<Acceleration>(e).x == 1.0f);
	CHECK(pool.worker(0).test_has_cmd_buffer());
	if (pOverflowCtx != nullptr)
		CHECK(pOverflowCtx->test_has_cmd_buffer());

	wld.update();
}

TEST_CASE("ExecScope - unscoped job finalized during ExecScope does not leak world lock") {
	TestWorld twld;
	(void)wld.add<Acceleration>();
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

	auto qJob = wld.query().all<Position>();
	auto job = qJob.job([e](ecs::Iter& it) {
		it.cmd_buffer_st().add<Acceleration>(e, {7.0f, 8.0f, 9.0f});
	});
	CHECK(job.valid());
	CHECK(ecs::locked(wld));

	{
		ecs::ExecScope scope(wld);
		job.submit();
		job.wait();
		// Deleting the unscoped job while ExecScope holds m_frozen must defer its unlock, not drop it.
		job.del();
		CHECK(scope.commit());
	}

	CHECK_FALSE(ecs::locked(wld));
	CHECK(wld.has<Acceleration>(e));
	if (wld.has<Acceleration>(e))
		CHECK(wld.get<Acceleration>(e).x == 7.0f);

	// Custom-pool ExecScope with no outer lock: unscoped job(10) finalized during scope(20) replays 10 then 20.
	{
		TestWorld twldOrder;
		const auto eo = twldOrder.m_w.add();
		twldOrder.m_w.add<Position>(eo, {1.0f, 0.0f, 0.0f});
		cnt::darray<float> seen;
		(void)twldOrder.m_w.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position& p) {
					seen.push_back(p.x);
				})
				.entity();

		ecs::ExecPool customPool(twldOrder.m_w, 1);
		auto q = twldOrder.m_w.query().all<Position>();
		twldOrder.m_w.sync_queries();

		auto j = q.job([eo](ecs::Iter& it) {
			it.cmd_buffer_st().set<Position>(eo, {10.0f, 0.0f, 0.0f});
		});
		CHECK(j.valid());
		{
			ecs::ExecScope scope(twldOrder.m_w, {&customPool, false});
			j.submit();
			j.wait();
			j.del();
			ecs::QueryWork work;
			CHECK(work.prepare(q) == ecs::QueryJobStatus::Ready);
			auto& w0 = customPool.worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter&) {
				w0.cmd_buffer().set<Position>(eo, {20.0f, 0.0f, 0.0f});
			});
			CHECK(scope.commit());
		}
		CHECK_FALSE(ecs::locked(twldOrder.m_w));
		CHECK(twldOrder.m_w.get<Position>(eo).x == 20.0f);
		CHECK(seen.size() == 2U);
		if (seen.size() == 2U) {
			CHECK(seen[0] == 10.0f);
			CHECK(seen[1] == 20.0f);
		}
	}

	// Under an outer lock: unscoped job(10) finalized in custom-pool scope(20), then default-pool scope(30) -> 10, 20, 30.
	{
		TestWorld twldOrder;
		const auto eo = twldOrder.m_w.add();
		twldOrder.m_w.add<Position>(eo, {1.0f, 0.0f, 0.0f});
		cnt::darray<float> seen;
		(void)twldOrder.m_w.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position& p) {
					seen.push_back(p.x);
				})
				.entity();

		ecs::ExecPool customPool(twldOrder.m_w, 1);
		auto q = twldOrder.m_w.query().all<Position>();
		twldOrder.m_w.sync_queries();

		ecs::lock(twldOrder.m_w);
		auto j = q.job([eo](ecs::Iter& it) {
			it.cmd_buffer_st().set<Position>(eo, {10.0f, 0.0f, 0.0f});
		});
		CHECK(j.valid());
		{
			ecs::ExecScope scope(twldOrder.m_w, {&customPool, false});
			j.submit();
			j.wait();
			j.del();
			ecs::QueryWork work;
			CHECK(work.prepare(q) == ecs::QueryJobStatus::Ready);
			auto& w0 = customPool.worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter&) {
				w0.cmd_buffer().set<Position>(eo, {20.0f, 0.0f, 0.0f});
			});
			CHECK(scope.commit());
		}
		{
			ecs::ExecScope scopeDef(twldOrder.m_w, {nullptr, false});
			ecs::QueryWork work;
			CHECK(work.prepare(q) == ecs::QueryJobStatus::Ready);
			auto& w0 = scopeDef.pool().worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter&) {
				w0.cmd_buffer().set<Position>(eo, {30.0f, 0.0f, 0.0f});
			});
			CHECK(scopeDef.commit());
		}
		ecs::unlock(twldOrder.m_w);
		ecs::commit_cmd_buffer_st(twldOrder.m_w);

		CHECK_FALSE(ecs::locked(twldOrder.m_w));
		CHECK(twldOrder.m_w.get<Position>(eo).x == 30.0f);
		CHECK(seen.size() == 3U);
		if (seen.size() == 3U) {
			CHECK(seen[0] == 10.0f);
			CHECK(seen[1] == 20.0f);
			CHECK(seen[2] == 30.0f);
		}
	}
}

TEST_CASE("ExecScope - overlapping default-pool scope avoids workOrder collision with unscoped job") {
	TestWorld twld;
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

	cnt::darray<float> seenValues;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Position>()
			.on_each([&](const Position& p) {
				seenValues.push_back(p.x);
			})
			.entity();

	auto qJob = wld.query().all<Position>();
	auto qWork = wld.query().all<Position>();
	wld.sync_queries();

	// Prepare the unscoped job first (workOrder = 1) but run it AFTER the overlapping ExecScope work.
	auto job = qJob.job([e](ecs::Iter& it) {
		it.cmd_buffer_st().set<Position>(e, {10.0f, 0.0f, 0.0f});
	});
	CHECK(job.valid());

	{
		ecs::ExecScope scope(wld, {nullptr, false});
		ecs::QueryWork work;
		CHECK(work.prepare(qWork) == ecs::QueryJobStatus::Ready);
		auto& w0 = scope.pool().worker(0);
		work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter&) {
			w0.cmd_buffer().set<Position>(e, {20.0f, 0.0f, 0.0f});
		});
		CHECK(scope.commit());
	}

	// Still locked by the live unscoped job.
	CHECK(ecs::locked(wld));
	job.submit();
	job.wait();
	job.del();

	CHECK_FALSE(ecs::locked(wld));
	CHECK(wld.get<Position>(e).x == 20.0f);
	CHECK(seenValues.size() == 2U);
	if (seenValues.size() == 2U) {
		CHECK(seenValues[0] == 10.0f);
		CHECK(seenValues[1] == 20.0f);
	}
}

TEST_CASE("ExecPool - mid-replay world lock parks remaining command slices in commit order") {
	// 1. Two slices in one worker buffer (second using a temp entity); slice 0's OnAdd observer locks and commits Y.
	{
		TestWorld twld;
		(void)wld.add<Acceleration>();
		(void)wld.add<Rotation>();
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

		cnt::darray<float> seenPos;
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position& p) {
					seenPos.push_back(p.x);
				})
				.entity();

		ecs::ExecPool poolX(wld, 1);
		ecs::ExecPool poolY(wld, 1);
		auto qPos = wld.query().all<Position>();
		bool armed = false;

		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Acceleration>()
				.on_each([&](const Acceleration&) {
					if (!armed)
						return;
					armed = false;
					ecs::lock(wld);
					ecs::ExecScope scopeY(wld, {&poolY, false});
					ecs::QueryWork workY;
					CHECK(workY.prepare(qPos) == ecs::QueryJobStatus::Ready);
					auto& wy = poolY.worker(0);
					workY.run_range({0, workY.batch_cnt()}, wy, [&](ecs::Iter&) {
						wy.cmd_buffer().set<Position>(e, {20.0f, 0.0f, 0.0f});
					});
					CHECK(scopeY.commit());
				})
				.entity();

		wld.sync_queries();
		armed = true;
		{
			ecs::ExecScope scopeX(wld, {&poolX, false});
			auto& w0 = poolX.worker(0);
			w0.begin_batch((1ULL << 32) | 0U);
			w0.cmd_buffer().add<Acceleration>(e, {5.0f, 0.0f, 0.0f});
			w0.begin_batch((1ULL << 32) | 1U);
			auto& cb = w0.cmd_buffer();
			const auto tmp = cb.add();
			cb.add<Rotation>(tmp, {1.0f, 2.0f, 3.0f, 4.0f});
			cb.set<Position>(e, {10.0f, 0.0f, 0.0f});
			w0.end_batch();
			CHECK(scopeX.commit());
		}

		// Slice 0 ran and locked the world; slice 1 and scope Y must both still be parked.
		CHECK(ecs::locked(wld));
		CHECK(wld.has<Acceleration>(e));
		CHECK(wld.get<Position>(e).x == 1.0f);
		CHECK(wld.query().all<Rotation>().count() == 0U);

		ecs::unlock(wld);
		ecs::commit_cmd_buffer_st(wld);

		// Slice 1 (same commit as slice 0) must replay before scope Y, with its temp entity intact.
		CHECK_FALSE(ecs::locked(wld));
		CHECK(wld.get<Position>(e).x == 20.0f);
		CHECK(seenPos.size() == 2U);
		if (seenPos.size() == 2U) {
			CHECK(seenPos[0] == 10.0f);
			CHECK(seenPos[1] == 20.0f);
		}
		CHECK(wld.query().all<Rotation>().count() == 1U);
	}

	// 2. Slice 0's OnAdd observer leaves a live Query::job() holding the world lock; slice 1 waits until job.del().
	{
		TestWorld twld;
		(void)wld.add<Acceleration>();
		(void)wld.add<Rotation>();
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

		ecs::ExecPool poolX(wld, 1);
		auto qHold = wld.query().all<Position>();
		ecs::SchedJob heldJob;
		bool armed = false;

		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Acceleration>()
				.on_each([&](const Acceleration&) {
					if (!armed)
						return;
					armed = false;
					heldJob = qHold.job([](const Position&) {});
				})
				.entity();

		wld.sync_queries();
		armed = true;
		{
			ecs::ExecScope scopeX(wld, {&poolX, false});
			auto& w0 = poolX.worker(0);
			w0.begin_batch((1ULL << 32) | 0U);
			w0.cmd_buffer().add<Acceleration>(e, {5.0f, 0.0f, 0.0f});
			w0.begin_batch((1ULL << 32) | 1U);
			auto& cb = w0.cmd_buffer();
			const auto tmp = cb.add();
			cb.add<Rotation>(tmp, {1.0f, 2.0f, 3.0f, 4.0f});
			cb.set<Position>(e, {15.0f, 0.0f, 0.0f});
			w0.end_batch();
			CHECK(scopeX.commit());
		}

		CHECK(heldJob.valid());
		CHECK(ecs::locked(wld));
		CHECK(wld.get<Position>(e).x == 1.0f);
		CHECK(wld.query().all<Rotation>().count() == 0U);

		heldJob.submit();
		heldJob.wait();
		heldJob.del();

		CHECK_FALSE(ecs::locked(wld));
		CHECK(wld.get<Position>(e).x == 15.0f);
		CHECK(wld.query().all<Rotation>().count() == 1U);
	}
}

TEST_CASE("ExecPool - observer destroying custom pool during drain does not use-after-free") {
	// 1. OnSet observer deletes the pool being drained by drain_to_world while a command slice still replays.
	{
		TestWorld twld;
		(void)wld.add<Acceleration>();
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

		auto* pPool = new ecs::ExecPool(wld, 1);
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position&) {
					if (pPool != nullptr) {
						delete pPool;
						pPool = nullptr;
					}
				})
				.entity();

		auto qMut = wld.query().all<Position&>();
		wld.sync_queries();
		{
			ecs::ExecScope scope(wld, {pPool, false});
			ecs::QueryWork work;
			CHECK(work.prepare(qMut) == ecs::QueryJobStatus::Ready);
			auto& w0 = pPool->worker(0);
			work.run_range({0, work.batch_cnt()}, w0, [&](ecs::Iter& it) {
				it.view_mut<Position>(0)[0].x = 9.0f;
				w0.cmd_buffer().add<Acceleration>(e, {3.0f, 4.0f, 5.0f});
			});
			CHECK(scope.commit());
		}

		CHECK(pPool == nullptr);
		CHECK(wld.get<Position>(e).x == 9.0f);
		CHECK(wld.has<Acceleration>(e));
		if (wld.has<Acceleration>(e))
			CHECK(wld.get<Acceleration>(e).x == 3.0f);
	}

	// 2. OnAdd observer during slice 0 deletes the pool in drain_to_world; slice 1 still replays cleanly.
	{
		TestWorld twld;
		(void)wld.add<Acceleration>();
		(void)wld.add<Rotation>();
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

		auto* pPool = new ecs::ExecPool(wld, 1);
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Acceleration>()
				.on_each([&](const Acceleration&) {
					if (pPool != nullptr) {
						delete pPool;
						pPool = nullptr;
					}
				})
				.entity();

		wld.sync_queries();
		{
			ecs::ExecScope scope(wld, {pPool, false});
			auto& w0 = pPool->worker(0);
			w0.begin_batch((1ULL << 32) | 0U);
			w0.cmd_buffer().add<Acceleration>(e, {1.0f, 0.0f, 0.0f});
			w0.begin_batch((1ULL << 32) | 1U);
			w0.cmd_buffer().add<Rotation>(e, {2.0f, 0.0f, 0.0f, 1.0f});
			w0.end_batch();
			CHECK(scope.commit());
		}

		CHECK(pPool == nullptr);
		CHECK(wld.has<Acceleration>(e));
		CHECK(wld.has<Rotation>(e));
		if (wld.has<Rotation>(e))
			CHECK(wld.get<Rotation>(e).x == 2.0f);
	}

	// 3. OnAdd observer deletes pRecyclePool during ExecPool::drain_pending_cmd_slices().
	{
		TestWorld twld;
		const auto posComp = wld.add<Position>().entity;
		(void)wld.add<Acceleration>();
		(void)wld.add<Rotation>();
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

		auto* pPool = new ecs::ExecPool(wld, 1);
		bool lockedOnce = false;
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>()
				.on_each([&](const Position&) {
					if (!lockedOnce) {
						lockedOnce = true;
						ecs::lock(wld);
					}
				})
				.entity();
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Acceleration>()
				.on_each([&](const Acceleration&) {
					if (pPool != nullptr) {
						delete pPool;
						pPool = nullptr;
					}
				})
				.entity();

		wld.sync_queries();
		{
			ecs::ExecScope scope(wld, {pPool, false});
			auto& w0 = pPool->worker(0);
			w0.begin_batch((1ULL << 32) | 0U);
			w0.cmd_buffer().add<Acceleration>(e, {1.0f, 0.0f, 0.0f});
			w0.record_on_set(posComp, e);
			w0.begin_batch((1ULL << 32) | 1U);
			w0.cmd_buffer().add<Rotation>(e, {4.0f, 0.0f, 0.0f, 1.0f});
			w0.end_batch();
			CHECK(scope.commit());
		}

		CHECK(lockedOnce);
		CHECK(pPool != nullptr);
		ecs::unlock(wld);
		ecs::ExecPool::drain_pending_cmd_slices(wld, pPool);
		CHECK(pPool == nullptr);
		CHECK(wld.has<Acceleration>(e));
		CHECK(wld.has<Rotation>(e));
		if (wld.has<Rotation>(e))
			CHECK(wld.get<Rotation>(e).x == 4.0f);
	}
}

TEST_CASE("Multithreading - set_max_workers priority split") {
	auto& tp = mt::ThreadPool::get();
	tp.set_max_workers(4, 2);
	CHECK(tp.workers() == 3);

	std::atomic_uint32_t highRuns{0};
	std::atomic_uint32_t lowRuns{0};
	mt::Job hiJob{};
	hiJob.priority = mt::JobPriority::High;
	hiJob.func = [&]() {
		highRuns.fetch_add(1, std::memory_order_relaxed);
	};
	mt::Job loJob{};
	loJob.priority = mt::JobPriority::Low;
	loJob.func = [&]() {
		lowRuns.fetch_add(1, std::memory_order_relaxed);
	};

	const auto h1 = tp.add(GAIA_MOV(hiJob));
	const auto h2 = tp.add(GAIA_MOV(loJob));
	tp.submit(h1);
	tp.submit(h2);
	tp.wait(h1);
	tp.wait(h2);
	CHECK(highRuns.load() == 1);
	CHECK(lowRuns.load() == 1);

	// Re-splitting priorities and background workers keeps worker counts and execution intact.
	tp.set_background_workers(1);
	CHECK(tp.workers() == 3);
	CHECK(tp.background_workers() == 1);
	CHECK(tp.total_workers() == 5);

	auto verify_two_concurrent_workers = [&](mt::JobPriority prio) {
		std::atomic_uint32_t entered{0};
		std::atomic_uint32_t done{0};
		std::atomic_bool abortBarrier{false};

		auto makeJob = [&]() {
			mt::Job j{};
			j.priority = prio;
			j.func = [&]() {
				entered.fetch_add(1, std::memory_order_acq_rel);
				while (entered.load(std::memory_order_acquire) < 2 && !abortBarrier.load(std::memory_order_acquire))
					std::this_thread::yield();
				done.fetch_add(1, std::memory_order_release);
			};
			return j;
		};

		const auto hA = tp.add(makeJob());
		const auto hB = tp.add(makeJob());
		tp.submit(hA);
		tp.submit(hB);

		// Poll without calling wait() so the main thread does not help execute the jobs.
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		while (done.load(std::memory_order_acquire) < 2 && std::chrono::steady_clock::now() < deadline)
			std::this_thread::yield();
		const bool met = done.load(std::memory_order_acquire) == 2;
		if (!met)
			abortBarrier.store(true, std::memory_order_release);

		tp.wait(hA);
		tp.wait(hB);
		CHECK(met);
	};

	tp.set_workers_low_prio(2);
	CHECK(tp.workers() == 3);
	CHECK(tp.background_workers() == 1);
	verify_two_concurrent_workers(mt::JobPriority::Low);

	tp.set_workers_high_prio(2);
	CHECK(tp.workers() == 3);
	CHECK(tp.background_workers() == 1);
	verify_two_concurrent_workers(mt::JobPriority::High);

	std::atomic_uint32_t bgRuns{0};
	mt::Job bgJob{};
	bgJob.flags = mt::JobCreationFlags::Background;
	bgJob.func = [&]() {
		bgRuns.fetch_add(1, std::memory_order_relaxed);
	};
	const auto hBg = tp.sched(GAIA_MOV(bgJob));
	tp.wait(hBg);
	CHECK(bgRuns.load() == 1);

	tp.set_background_workers(0);
	CHECK(tp.background_workers() == 0);
}

TEST_CASE("Multithreading - worker setters skip recreation when effective counts are unchanged") {
	auto& tp = mt::ThreadPool::get();
	const uint32_t prevFrameTotal = tp.workers() + 1U;
	const uint32_t prevBg = tp.background_workers();

	tp.set_background_workers(1);
	tp.set_max_workers(4, 2);
	CHECK(tp.workers() == 3);
	CHECK(tp.background_workers() == 1);

	struct HookCounts {
		std::atomic_uint32_t starts{0};
		std::atomic_uint32_t exits{0};
	} counts;

	auto waitForStarts = [&](uint32_t expected) {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		while (counts.starts.load(std::memory_order_acquire) < expected && std::chrono::steady_clock::now() < deadline)
			std::this_thread::yield();
		CHECK(counts.starts.load(std::memory_order_acquire) == expected);
	};

	mt::WorkerHooks hooks{};
	hooks.pCtx = &counts;
	hooks.onStart = [](void* pCtx, uint32_t) {
		static_cast<HookCounts*>(pCtx)->starts.fetch_add(1U, std::memory_order_release);
	};
	hooks.onExit = [](void* pCtx, uint32_t) {
		static_cast<HookCounts*>(pCtx)->exits.fetch_add(1U, std::memory_order_release);
	};
	tp.set_worker_hooks(hooks);
	waitForStarts(4U);
	CHECK(counts.exits.load(std::memory_order_acquire) == 0U);

	// Same effective counts do not tear down or recreate worker threads.
	tp.set_max_workers(4, 2);
	tp.set_workers_high_prio(2);
	tp.set_workers_low_prio(1);
	tp.set_background_workers(1);
	CHECK(counts.starts.load(std::memory_order_acquire) == 4U);
	CHECK(counts.exits.load(std::memory_order_acquire) == 0U);

	// Clamped high-priority counts that match the active worker split are also no-ops.
	tp.set_max_workers(4, 4);
	CHECK(counts.exits.load(std::memory_order_acquire) == 4U);
	waitForStarts(8U);

	tp.set_max_workers(4, 3);
	tp.set_max_workers(4, 99);
	tp.set_workers_high_prio(3);
	tp.set_workers_high_prio(99);
	tp.set_workers_low_prio(0);
	CHECK(counts.exits.load(std::memory_order_acquire) == 4U);
	CHECK(counts.starts.load(std::memory_order_acquire) == 8U);

	// Changing any effective count still recreates workers and fires lifecycle hooks.
	tp.set_workers_low_prio(2);
	CHECK(counts.exits.load(std::memory_order_acquire) == 8U);
	waitForStarts(12U);

	tp.set_workers_low_prio(2);
	tp.set_workers_high_prio(1);
	CHECK(counts.exits.load(std::memory_order_acquire) == 8U);
	CHECK(counts.starts.load(std::memory_order_acquire) == 12U);

	tp.set_background_workers(0);
	CHECK(counts.exits.load(std::memory_order_acquire) == 12U);
	waitForStarts(15U);

	tp.set_background_workers(0);
	CHECK(counts.exits.load(std::memory_order_acquire) == 12U);
	CHECK(counts.starts.load(std::memory_order_acquire) == 15U);

	// Zero-worker configurations (0 or 1 total contexts) are also idempotent.
	tp.set_max_workers(0, 0);
	CHECK(tp.workers() == 0U);
	CHECK(counts.exits.load(std::memory_order_acquire) == 15U);
	CHECK(counts.starts.load(std::memory_order_acquire) == 15U);

	tp.set_max_workers(0, 0);
	tp.set_max_workers(1, 0);
	tp.set_max_workers(1, 1);
	tp.set_workers_high_prio(0);
	tp.set_workers_low_prio(0);
	CHECK(counts.exits.load(std::memory_order_acquire) == 15U);
	CHECK(counts.starts.load(std::memory_order_acquire) == 15U);

	tp.set_worker_hooks({});
	tp.set_background_workers(prevBg);
	tp.set_max_workers(prevFrameTotal, prevFrameTotal > 1U ? prevFrameTotal - 1U : 0U);
}

TEST_CASE("Multithreading - default scheduler startGate orders fan-in parallel dependencies via submit and submit_n") {
	auto sched = ecs::sched_def();

	auto run_case = [&](bool useBatchSubmit) {
		constexpr uint32_t PredGroups = 4U;
		constexpr uint32_t Items = 16U;

		struct GateCtx {
			std::atomic_uint32_t predDone{0};
			std::atomic_uint32_t succDone{0};
			std::atomic_uint32_t violations{0};
			uint32_t expectedPredDone = 0;
		};

		GateCtx ctx{};
		ctx.expectedPredDone = PredGroups * Items;

		auto predWork = [](void* pRaw, uint32_t from, uint32_t to) {
			auto& c = *static_cast<GateCtx*>(pRaw);
			c.predDone.fetch_add(to - from, std::memory_order_release);
		};
		auto succWork = [](void* pRaw, uint32_t from, uint32_t to) {
			auto& c = *static_cast<GateCtx*>(pRaw);
			if (c.predDone.load(std::memory_order_acquire) != c.expectedPredDone)
				c.violations.fetch_add(1U, std::memory_order_relaxed);
			c.succDone.fetch_add(to - from, std::memory_order_relaxed);
		};

		ecs::SchedToken preds[PredGroups]{};
		GAIA_FOR(PredGroups) {
			ecs::SchedParDesc desc{};
			desc.pCtx = &ctx;
			desc.invoke = predWork;
			desc.itemCount = Items;
			desc.groupSize = 1;
			desc.execType = ecs::QueryExecType::ParallelPerf;
			preds[i] = sched.add_par(sched.pCtx, &desc);
		}

		ecs::SchedParDesc succDesc{};
		succDesc.pCtx = &ctx;
		succDesc.invoke = succWork;
		succDesc.itemCount = Items;
		succDesc.groupSize = 1;
		succDesc.execType = ecs::QueryExecType::ParallelPerf;
		const auto succ = sched.add_par(sched.pCtx, &succDesc);

		GAIA_FOR(PredGroups) {
			sched.dep(sched.pCtx, preds[i], succ);
		}

		if (useBatchSubmit) {
			ecs::SchedToken all[PredGroups + 1]{};
			GAIA_FOR(PredGroups) {
				all[i] = preds[i];
			}
			all[PredGroups] = succ;
			sched.submit_n(sched.pCtx, all, PredGroups + 1);
		} else {
			GAIA_FOR(PredGroups) {
				sched.submit(sched.pCtx, preds[i]);
			}
			sched.submit(sched.pCtx, succ);
		}

		sched.wait(sched.pCtx, succ);
		GAIA_FOR(PredGroups) {
			sched.wait(sched.pCtx, preds[i]);
			sched.del(sched.pCtx, preds[i]);
		}
		sched.del(sched.pCtx, succ);

		CHECK(ctx.predDone.load() == PredGroups * Items);
		CHECK(ctx.succDone.load() == Items);
		CHECK(ctx.violations.load() == 0U);
	};

	run_case(false);
	run_case(true);
}

TEST_CASE("ExecGraph - O(1) edge deduplication upgrades payload to visibility and resets cleanly on clear") {
	TestWorld twld;
	ecs::ExecGraph g(wld);

	cnt::darr<uint32_t> order;
	auto make_task = [&](uint32_t id) {
		ecs::ExecTaskDesc desc{};
		desc.pCtx = &order;
		desc.invokeFn = [](void* pRaw, ecs::WorkerExecCtx*) {
			(void)pRaw;
		};
		(void)id;
		return g.add_task(desc);
	};

	const auto a = make_task(0);
	const auto b = make_task(1);
	const auto c = make_task(2);

	// Duplicate payload edge is deduplicated and upgraded to visibility on subsequent dep().
	CHECK(g.dep_payload({a, b}));
	CHECK(g.dep_payload({a, b}));
	CHECK(g.compile() == ecs::ExecGraph::Result::Completed);
	const auto phasesPayload = g.phase_cnt();
	CHECK(phasesPayload == 1U);

	CHECK(g.dep({a, b, true}));
	CHECK(g.dep({a, b, false}));
	CHECK(g.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(g.phase_cnt() == 2U);

	// Gap in raw phases (a -> b visibility, c in same group, plus barrier) compacts cleanly.
	CHECK(g.barrier());
	const auto d = make_task(3);
	CHECK(g.dep({b, c, true}));
	CHECK(g.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(g.phase_cnt() == 4U);
	(void)d;

	// Clearing resets m_edgeIndex so the same handle indices can be wired with fresh semantics.
	g.clear();
	const auto a2 = make_task(10);
	const auto b2 = make_task(11);
	CHECK(g.dep_payload({a2, b2}));
	CHECK(g.compile() == ecs::ExecGraph::Result::Completed);
	CHECK(g.phase_cnt() == 1U);
}

TEST_CASE("QueryJobBatch - caches plan across runs, invalidates on query mutation, and batches submit_n/wait_n") {
	TestWorld twld;
	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.add<Scale>(e, {4.0f, 5.0f, 6.0f});

	auto qA = wld.query().all<Position>();
	auto qB = wld.query().all<Scale>();

	std::atomic_uint32_t hitsA{0};
	std::atomic_uint32_t hitsB{0};

	ecs::QueryJobBatch batch(wld);
	const auto hA = batch.add(
			qA,
			[&](ecs::Iter& it) {
				hitsA.fetch_add(it.size(), std::memory_order_relaxed);
			},
			ecs::QueryExecType::Parallel);
	const auto hB = batch.add(
			qB,
			[&](ecs::Iter& it) {
				hitsB.fetch_add(it.size(), std::memory_order_relaxed);
			},
			ecs::QueryExecType::Parallel);

	// Duplicate payload edge is deduplicated and upgraded cleanly.
	CHECK(batch.dep_payload(hA, hB));
	CHECK(batch.dep_payload(hA, hB));

	// The first run builds the plan, and the second run hits the cached plan.
	CHECK(batch.run() == ecs::QueryJobBatch::Result::Completed);
	CHECK(batch.run() == ecs::QueryJobBatch::Result::Completed);
	CHECK(hitsA.load() == 2U);
	CHECK(hitsB.load() == 2U);

	// Mutating a registered query bumps sched_version() and triggers plan rebuild.
	const auto verBefore = qB.sched_version();
	qB.main_thread(true);
	CHECK(qB.sched_version() != verBefore);
	CHECK(batch.run() == ecs::QueryJobBatch::Result::Completed);
	CHECK(hitsA.load() == 3U);
	CHECK(hitsB.load() == 3U);

	// Reassigning a registered query with the same builder call count or a divergent copy still yields a new stamp.
	{
		TestWorld twld2;
		const auto e2 = twld2.m_w.add();
		twld2.m_w.add<Position>(e2, {1.0f, 0.0f, 0.0f});
		twld2.m_w.add<Rotation>(e2, {1.0f, 0.0f, 0.0f, 0.0f});
		twld2.m_w.add<Scale>(e2, {1.0f, 1.0f, 1.0f});

		auto q1 = twld2.m_w.query().all<Position>();
		auto q2 = twld2.m_w.query().all<Position>();

		// ExecGraph: read -> write replacement with identical builder call count must invalidate and add conflict edge.
		ecs::ExecGraph graph(twld2.m_w);
		graph.add_query(q1, [](ecs::Iter&) {}, ecs::QueryExecType::Parallel);
		graph.add_query(q2, [](ecs::Iter&) {}, ecs::QueryExecType::Parallel);
		CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
		CHECK(graph.compiled());
		{
			ecs::ExecPool pool(twld2.m_w, 1);
			ecs::ExecScope scope(twld2.m_w, {&pool, false});
			ecs::ExecGraph::PreparedPhase phase;
			CHECK(graph.prepare_phase(0, scope, phase) == ecs::QueryJobStatus::Ready);
			CHECK(phase.deps().empty());
		}

		// Assigning an unmodified copy of an already-read query keeps the stamp and plan fresh.
		const auto q1Copy = q1;
		q1 = q1Copy;
		CHECK(graph.compiled());

		// Reassigning q1 to a new query with the same 1-term builder call count invalidates the plan and adds the dep.
		const auto stampRead = q1.sched_version();
		q1 = twld2.m_w.query().all<Position&>();
		CHECK(q1.sched_version() != stampRead);
		CHECK_FALSE(graph.compiled());
		CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
		CHECK(graph.compiled());
		{
			ecs::ExecPool pool(twld2.m_w, 1);
			ecs::ExecScope scope(twld2.m_w, {&pool, false});
			ecs::ExecGraph::PreparedPhase phase;
			CHECK(graph.prepare_phase(0, scope, phase) == ecs::QueryJobStatus::Ready);
			CHECK(phase.deps().size() == 1U);
		}

		// Divergent copy: copy q1, mutate both copies once so both have identical local step counts, then assign back.
		auto qDiv = q1;
		q1.all<Rotation&>();
		qDiv.all<Scale&>();
		CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
		CHECK(graph.compiled());
		const auto stampBeforeDiv = q1.sched_version();
		q1 = qDiv;
		CHECK(q1.sched_version() != stampBeforeDiv);
		CHECK_FALSE(graph.compiled());
		CHECK(graph.compile() == ecs::ExecGraph::Result::Completed);
		CHECK(graph.compiled());

		// Clearing access declarations via no_access() on a pending term also invalidates the scheduling stamp.
		auto qNoAccess = twld2.m_w.query().all<Position>();
		const auto stampBeforeNoAccess = qNoAccess.sched_version();
		qNoAccess.no_access();
		CHECK(qNoAccess.sched_version() != stampBeforeNoAccess);

		// QueryJobBatch: same-call-count replacement and divergent copy both trigger a real plan rebuild.
		ecs::Sched noDep = ecs::sched_def();
		noDep.dep = nullptr;

		auto qb1 = twld2.m_w.query().all<Position>();
		auto qb2 = twld2.m_w.query().all<Position>();
		std::atomic<uint32_t> batchHits{0};
		ecs::QueryJobBatch rbatch(twld2.m_w);
		rbatch.add(
				qb1,
				[&](ecs::Iter&) {
					batchHits.fetch_add(1U, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		rbatch.add(
				qb2,
				[&](ecs::Iter&) {
					batchHits.fetch_add(1U, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		CHECK(rbatch.run() == ecs::QueryJobBatch::Result::Completed);
		const auto bStamp1 = qb1.sched_version();
		qb1 = twld2.m_w.query().all<Position&>();
		CHECK(qb1.sched_version() != bStamp1);
		twld2.m_w.set_sched(noDep);
		CHECK(rbatch.run() == ecs::QueryJobBatch::Result::UnsupportedScheduler);
		twld2.m_w.set_sched(ecs::sched_def());
		CHECK(rbatch.run() == ecs::QueryJobBatch::Result::Completed);

		auto qb3 = twld2.m_w.query().all<Position>();
		auto qb4 = twld2.m_w.query().all<Scale>();
		auto qbDiv = qb3;
		qb3.all<Rotation>();
		qbDiv.all<Scale&>();
		ecs::QueryJobBatch rbatchDiv(twld2.m_w);
		rbatchDiv.add(
				qb3,
				[&](ecs::Iter&) {
					batchHits.fetch_add(1U, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		rbatchDiv.add(
				qb4,
				[&](ecs::Iter&) {
					batchHits.fetch_add(1U, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		CHECK(rbatchDiv.run() == ecs::QueryJobBatch::Result::Completed);
		const auto bStamp2 = qb3.sched_version();
		qb3 = qbDiv;
		CHECK(qb3.sched_version() != bStamp2);
		twld2.m_w.set_sched(noDep);
		CHECK(rbatchDiv.run() == ecs::QueryJobBatch::Result::UnsupportedScheduler);
		twld2.m_w.set_sched(ecs::sched_def());
		CHECK(rbatchDiv.run() == ecs::QueryJobBatch::Result::Completed);
		CHECK(batchHits.load() == 8U);
	}

	// Swapping to an incomplete scheduler still diagnoses UnsupportedScheduler on cached plan.
	qB.main_thread(false);
	CHECK(batch.run() == ecs::QueryJobBatch::Result::Completed);
	ecs::Sched broken{};
	broken.submit = ecs::sched_def().submit;
	broken.wait = ecs::sched_def().wait;
	broken.del = ecs::sched_def().del;
	wld.set_sched(broken);
	CHECK(batch.run() == ecs::QueryJobBatch::Result::UnsupportedScheduler);
	wld.set_sched(ecs::sched_def());
}


TEST_CASE("Sched - sched_submit_n and sched_wait_n respect custom submit/wait wrappers") {
	struct WrapperProbe {
		ecs::Sched base = ecs::sched_def();
		uint32_t submits = 0;
		uint32_t waits = 0;
		uint32_t batchSubmits = 0;
		uint32_t batchWaits = 0;
	};

	auto run_noop = [](void*) {};

	// 1. Wrapper copying sched_def() and overriding only submit/wait must invoke those overrides.
	{
		WrapperProbe probe{};
		ecs::Sched wrapped = probe.base;
		wrapped.pCtx = &probe;
		wrapped.submit = [](void* p, ecs::SchedToken t) {
			auto& pr = *static_cast<WrapperProbe*>(p);
			++pr.submits;
			pr.base.submit(pr.base.pCtx, t);
		};
		wrapped.wait = [](void* p, ecs::SchedToken t) {
			auto& pr = *static_cast<WrapperProbe*>(p);
			++pr.waits;
			pr.base.wait(pr.base.pCtx, t);
		};

		ecs::SchedTaskDesc desc{};
		desc.invoke = run_noop;
		ecs::SchedToken tokens[2] = {
				wrapped.add(wrapped.pCtx, &desc),
				wrapped.add(wrapped.pCtx, &desc),
		};
		ecs::sched_submit_n(wrapped, tokens, 2U);
		ecs::sched_wait_n(wrapped, tokens, 2U);
		GAIA_FOR(2U) ecs::sched_del(wrapped, tokens[i]);
		CHECK(probe.submits == 2U);
		CHECK(probe.waits == 2U);
	}

	// 2. Wrapper providing custom submit_n/wait_n dispatches through the custom batch hooks.
	{
		WrapperProbe probe{};
		ecs::Sched wrapped = probe.base;
		wrapped.pCtx = &probe;
		wrapped.submit = [](void* p, ecs::SchedToken t) {
			auto& pr = *static_cast<WrapperProbe*>(p);
			++pr.submits;
			pr.base.submit(pr.base.pCtx, t);
		};
		wrapped.wait = [](void* p, ecs::SchedToken t) {
			auto& pr = *static_cast<WrapperProbe*>(p);
			++pr.waits;
			pr.base.wait(pr.base.pCtx, t);
		};
		wrapped.submit_n = [](void* p, const ecs::SchedToken* pTokens, uint32_t count) {
			auto& pr = *static_cast<WrapperProbe*>(p);
			++pr.batchSubmits;
			pr.base.submit_n(pr.base.pCtx, pTokens, count);
		};
		wrapped.wait_n = [](void* p, const ecs::SchedToken* pTokens, uint32_t count) {
			auto& pr = *static_cast<WrapperProbe*>(p);
			++pr.batchWaits;
			pr.base.wait_n(pr.base.pCtx, pTokens, count);
		};

		ecs::SchedTaskDesc desc{};
		desc.invoke = run_noop;
		ecs::SchedToken tokens[2] = {
				wrapped.add(wrapped.pCtx, &desc),
				wrapped.add(wrapped.pCtx, &desc),
		};
		ecs::sched_submit_n(wrapped, tokens, 2U);
		ecs::sched_wait_n(wrapped, tokens, 2U);
		GAIA_FOR(2U) ecs::sched_del(wrapped, tokens[i]);
		CHECK(probe.batchSubmits == 1U);
		CHECK(probe.batchWaits == 1U);
		CHECK(probe.submits == 0U);
		CHECK(probe.waits == 0U);
	}
}

TEST_CASE("Multithreading - FutexBucket and SemaphoreFast cache-line isolation and CanWait completion") {
	static_assert(alignof(mt::detail::FutexBucket) >= GAIA_CACHELINE_SIZE);
	static_assert(sizeof(mt::detail::FutexBucket) >= GAIA_CACHELINE_SIZE);
	static_assert(alignof(mt::SemaphoreFast) >= GAIA_CACHELINE_SIZE);
	static_assert(sizeof(mt::SemaphoreFast) >= GAIA_CACHELINE_SIZE);

	// Adjacent FutexBuckets occupy distinct cache lines.
	std::atomic_uint32_t futexes[2]{};
	const auto addr0 = reinterpret_cast<uintptr_t>(&mt::detail::FutexBucket::get(&futexes[0]));
	const auto addr1 = reinterpret_cast<uintptr_t>(&mt::detail::FutexBucket::get(&futexes[1]));
	const auto diff = addr0 > addr1 ? addr0 - addr1 : addr1 - addr0;
	CHECK(diff >= GAIA_CACHELINE_SIZE);

	// Jobs marked CanWait still complete and wake ThreadPool::wait() cleanly.
	auto& tp = mt::ThreadPool::get();
	const auto prevWorkers = tp.workers();
	tp.set_max_workers(2, 0);

	std::atomic_uint32_t counter{0};
	mt::Job sync{};
	sync.flags = (mt::JobCreationFlags)((uint8_t)mt::JobCreationFlags::ManualDelete | (uint8_t)mt::JobCreationFlags::CanWait);
	const auto syncHandle = tp.add(GAIA_MOV(sync));

	constexpr uint32_t JobCount = 64U;
	GAIA_FOR(JobCount) {
		mt::Job j{};
		j.flags = mt::JobCreationFlags::CanWait;
		j.func = [&counter]() {
			counter.fetch_add(1U, std::memory_order_relaxed);
		};
		const auto h = tp.add(GAIA_MOV(j));
		tp.dep(h, syncHandle);
		tp.submit(h);
	}
	tp.submit(syncHandle);
	tp.wait(syncHandle);
	tp.del(syncHandle);

	CHECK(counter.load() == JobCount);
	tp.set_max_workers(prevWorkers, prevWorkers);
}

TEST_CASE("Multithreading - JobQueue empty fast-path, wrap-around, and concurrent stealing") {
	// 1. Empty fast-path and wrap-around beyond queue capacity.
	{
		mt::JobQueue<16> q;
		mt::JobHandle out = (mt::JobHandle)mt::JobNull_t{};
		CHECK_FALSE(q.try_pop(out));
		CHECK(q.empty());

		// Push/pop across multiple wrap-arounds of capacity 16.
		for (uint32_t round = 0; round < 5U; ++round) {
			for (uint32_t i = 0; i < 12U; ++i) {
				const auto h = mt::JobHandle(round * 12U + i + 1U, 1U, 0U);
				CHECK(q.try_push(h));
			}
			for (uint32_t i = 12U; i > 0U; --i) {
				CHECK(q.try_pop(out));
				CHECK(out.id() == round * 12U + i);
			}
			CHECK_FALSE(q.try_pop(out));
			CHECK(q.empty());
		}
	}

	// 2. Concurrent owner pop + 3 stealers consume every pushed handle exactly once.
	{
		constexpr uint32_t TotalItems = 2048U;
		mt::JobQueue<256> q;
		std::atomic_uint32_t seen[TotalItems]{};
		GAIA_FOR(TotalItems) seen[i].store(0U, std::memory_order_relaxed);

		std::atomic_bool producerDone{false};
		std::atomic_uint32_t consumed{0U};

		std::thread stealers[3];
		for (auto& th: stealers) {
			th = std::thread([&]() {
				mt::JobHandle h = (mt::JobHandle)mt::JobNull_t{};
				while (!producerDone.load(std::memory_order_acquire) || !q.empty()) {
					if (q.try_steal(h) && h != (mt::JobHandle)mt::JobNull_t{}) {
						seen[h.id() - 1U].fetch_add(1U, std::memory_order_relaxed);
						consumed.fetch_add(1U, std::memory_order_relaxed);
					} else {
						GAIA_YIELD_CPU;
					}
				}
			});
		}

		mt::JobHandle local = (mt::JobHandle)mt::JobNull_t{};
		for (uint32_t i = 1U; i <= TotalItems; ++i) {
			const auto h = mt::JobHandle(i, 1U, 0U);
			while (!q.try_push(h)) {
				if (q.try_pop(local)) {
					seen[local.id() - 1U].fetch_add(1U, std::memory_order_relaxed);
					consumed.fetch_add(1U, std::memory_order_relaxed);
				}
			}
			if ((i & 3U) == 0U && q.try_pop(local)) {
				seen[local.id() - 1U].fetch_add(1U, std::memory_order_relaxed);
				consumed.fetch_add(1U, std::memory_order_relaxed);
			}
		}
		while (q.try_pop(local)) {
			seen[local.id() - 1U].fetch_add(1U, std::memory_order_relaxed);
			consumed.fetch_add(1U, std::memory_order_relaxed);
		}
		producerDone.store(true, std::memory_order_release);

		for (auto& th: stealers)
			th.join();

		CHECK(consumed.load() == TotalItems);
		GAIA_FOR(TotalItems) CHECK(seen[i].load() == 1U);
	}

	// 3. ThreadPool nested fan-out stealing across High and Low worker classes with rotating victims.
	{
		auto& tp = mt::ThreadPool::get();
		const auto prevWorkers = tp.workers();
		tp.set_max_workers(3, 2);

		std::atomic_uint32_t done{0U};
		mt::Job sync{};
		sync.flags = mt::JobCreationFlags::ManualDelete;
		const auto syncHandle = tp.add(GAIA_MOV(sync));

		for (uint32_t p = 0; p < 6U; ++p) {
			mt::Job parent{};
			parent.priority = (p & 1U) == 0U ? mt::JobPriority::High : mt::JobPriority::Low;
			parent.func = [&tp, &done, syncHandle, prio = parent.priority]() {
				mt::JobHandle children[12];
				GAIA_FOR(12U) {
					mt::Job child{};
					child.priority = prio;
					child.func = [&done]() {
						done.fetch_add(1U, std::memory_order_relaxed);
					};
					children[i] = tp.add(GAIA_MOV(child));
					tp.dep(children[i], syncHandle);
				}
				tp.submit(std::span<mt::JobHandle>(children, 12U));
			};
			const auto ph = tp.add(GAIA_MOV(parent));
			tp.dep(ph, syncHandle);
			tp.submit(ph);
		}

		tp.submit(syncHandle);
		tp.wait(syncHandle);
		tp.del(syncHandle);
		CHECK(done.load() == 72U);

		tp.set_max_workers(prevWorkers, prevWorkers);
	}
}

GAIA_MSVC_WARNING_PUSH()
GAIA_MSVC_WARNING_DISABLE(4324)
TEST_CASE("Multithreading - Query::job handles oversized and over-aligned callback captures") {
	struct LargeCapture {
		uint64_t values[8]{1, 2, 3, 4, 5, 6, 7, 8};
	};
	struct VeryLargeCapture {
		uint64_t values[64]{};
	};
	struct alignas(16) Aligned16Capture {
		uint64_t a = 11;
		uint64_t b = 22;
		std::atomic_bool* pAlignedOk = nullptr;

		Aligned16Capture() = default;
		explicit Aligned16Capture(std::atomic_bool* pOk): pAlignedOk(pOk) {}
		Aligned16Capture(const Aligned16Capture& other): a(other.a), b(other.b), pAlignedOk(other.pAlignedOk) {
			const volatile uintptr_t srcAddr = reinterpret_cast<uintptr_t>(&other);
			if (pAlignedOk != nullptr && (srcAddr & 15U) != 0U)
				pAlignedOk->store(false, std::memory_order_relaxed);
		}
		Aligned16Capture(Aligned16Capture&& other) noexcept: a(other.a), b(other.b), pAlignedOk(other.pAlignedOk) {
			const volatile uintptr_t srcAddr = reinterpret_cast<uintptr_t>(&other);
			if (pAlignedOk != nullptr && (srcAddr & 15U) != 0U)
				pAlignedOk->store(false, std::memory_order_relaxed);
		}
	};
	struct alignas(32) Aligned32Capture {
		uint64_t a = 33;
		uint64_t b = 44;
		std::atomic_bool* pAlignedOk = nullptr;

		Aligned32Capture() = default;
		explicit Aligned32Capture(std::atomic_bool* pOk): pAlignedOk(pOk) {}
		Aligned32Capture(const Aligned32Capture& other): a(other.a), b(other.b), pAlignedOk(other.pAlignedOk) {
			const volatile uintptr_t srcAddr = reinterpret_cast<uintptr_t>(&other);
			if (pAlignedOk != nullptr && (srcAddr & 31U) != 0U)
				pAlignedOk->store(false, std::memory_order_relaxed);
		}
		Aligned32Capture(Aligned32Capture&& other) noexcept: a(other.a), b(other.b), pAlignedOk(other.pAlignedOk) {
			const volatile uintptr_t srcAddr = reinterpret_cast<uintptr_t>(&other);
			if (pAlignedOk != nullptr && (srcAddr & 31U) != 0U)
				pAlignedOk->store(false, std::memory_order_relaxed);
		}
	};

	TestWorld twld;
	GAIA_FOR(16U) {
		const auto e = wld.add();
		wld.add<Position>(e, {(float)i, 0.0f, 0.0f});
	}

	// 1. Typed Query::job with a 64B capture exceeds SmallBlockMaxSize once combined with TypedQueryExecState.
	{
		LargeCapture cap{};
		std::atomic_uint64_t sum{0};
		auto q = wld.query().all<Position>();
		ecs::QueryJobStatus status = ecs::QueryJobStatus::Empty;
		auto job = q.job(
				[cap, &sum](const Position& pos) {
					sum.fetch_add(cap.values[0] + cap.values[7] + (uint64_t)pos.x, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel, &status);
		CHECK(status == ecs::QueryJobStatus::Ready);
		CHECK(job.valid());
		if (job.valid()) {
			job.submit();
			job.wait();
			job.del();
		}
		CHECK(sum.load() == 16U * 9U + 120U);
	}

	// 2. Iter& Query::job with a 512B capture exceeds SmallBlockMaxSize directly.
	{
		VeryLargeCapture cap{};
		cap.values[0] = 3;
		cap.values[63] = 7;
		std::atomic_uint64_t sum{0};
		auto q = wld.query().all<Position>();
		ecs::QueryJobStatus status = ecs::QueryJobStatus::Empty;
		auto job = q.job(
				[cap, &sum](ecs::Iter& it) {
					sum.fetch_add((cap.values[0] + cap.values[63]) * it.size(), std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel, &status);
		CHECK(status == ecs::QueryJobStatus::Ready);
		CHECK(job.valid());
		if (job.valid()) {
			job.submit();
			job.wait();
			job.del();
		}
		CHECK(sum.load() == 160U);
	}

	// 3. Over-aligned captures (16B-only on Iter& and 32B on typed) verify heap QueryJobCtx alignment on copy-out.
	{
		std::atomic_bool alignedOk{true};
		Aligned16Capture cap16(&alignedOk);
		std::atomic_uint64_t sum{0};
		auto q = wld.query().all<Position>();
		auto job = q.job(
				[cap16, &sum](ecs::Iter& it) {
					sum.fetch_add((cap16.a + cap16.b) * it.size(), std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		CHECK(job.valid());
		if (job.valid()) {
			job.submit();
			job.wait();
			job.del();
		}
		CHECK(alignedOk.load());
		CHECK(sum.load() == 16U * 33U);
	}
	{
		std::atomic_bool alignedOk{true};
		Aligned16Capture cap16(&alignedOk);
		Aligned32Capture cap32(&alignedOk);
		std::atomic_uint64_t sum{0};
		auto q = wld.query().all<Position>();
		auto job = q.job(
				[cap16, cap32, &sum](const Position&) {
					sum.fetch_add(cap16.a + cap16.b + cap32.a + cap32.b, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		CHECK(job.valid());
		if (job.valid()) {
			job.submit();
			job.wait();
			job.del();
		}
		CHECK(alignedOk.load());
		CHECK(sum.load() == 16U * 110U);
	}

#if GAIA_SYSTEMS_ENABLED
	// 4. Parallel typed system with a 64B capture exercises the Query::job path via systems_run() and sys.job().
	{
		LargeCapture cap{};
		std::atomic_uint64_t sum{0};
		auto sys = wld.system()
									 .all<Position>()
									 .mode(ecs::QueryExecType::Parallel)
									 .on_each([cap, &sum](const Position& pos) {
										 sum.fetch_add(cap.values[1] + cap.values[6] + (uint64_t)pos.x, std::memory_order_relaxed);
									 });
		wld.systems_run();
		CHECK(sum.load() == 16U * 9U + 120U);

		sum.store(0, std::memory_order_relaxed);
		auto job = sys.job();
		CHECK(job.valid());
		if (job.valid()) {
			job.submit();
			job.wait();
			job.del();
		}
		CHECK(sum.load() == 16U * 9U + 120U);
		wld.del(sys.entity());
	}
#endif
}
GAIA_MSVC_WARNING_POP()

TEST_CASE("Multithreading - ExecGraph::run snapshots World scheduler across main-thread set_sched") {
	TestWorld twld;
	GAIA_FOR(8U) {
		const auto e = wld.add();
		wld.add<Position>(e, {(float)i, 0.0f, 0.0f});
	}

	auto dummySched = [](void*, const ecs::SchedTaskDesc* pDesc) -> ecs::SchedToken {
		if (pDesc != nullptr && pDesc->invoke != nullptr)
			pDesc->invoke(pDesc->pCtx);
		return {};
	};
	ecs::Sched incompleteSched{};
	incompleteSched.sched = dummySched;

	struct SwapCtx {
		ecs::World* pWorld = nullptr;
		ecs::Sched nextSched{};
	} swapCtx{&wld, incompleteSched};

	ecs::ExecGraph graph(wld);
	ecs::ExecTaskDesc mainTask{};
	mainTask.mode = ecs::ExecTaskMode::MainThread;
	mainTask.pCtx = &swapCtx;
	mainTask.invokeFn = [](void* pCtx, ecs::WorkerExecCtx*) {
		auto& ctx = *static_cast<SwapCtx*>(pCtx);
		ctx.pWorld->set_sched(ctx.nextSched);
	};
	const auto hMain = graph.add_task(mainTask);

	std::atomic_uint32_t firstHits{0};
	std::atomic_uint32_t secondHits{0};
	auto q1 = wld.query().all<Position>();
	auto q2 = wld.query().all<Position>();
	const auto hPar1 = graph.add_query(
			q1,
			[&](const Position&) {
				firstHits.fetch_add(1U, std::memory_order_relaxed);
			},
			ecs::QueryExecType::Parallel);
	const auto hPar2 = graph.add_query(
			q2,
			[&](const Position&) {
				secondHits.fetch_add(1U, std::memory_order_relaxed);
			},
			ecs::QueryExecType::Parallel);
	CHECK(graph.dep({hMain, hPar1, true}));
	CHECK(graph.dep_payload({hPar1, hPar2}));

	// Even though the main-thread phase installs a scheduler lacking add_par/dep,
	// ExecGraph::run() snapshots the validated scheduler for the remainder of the run.
	CHECK(graph.run() == ecs::ExecGraph::Result::Completed);
	CHECK(firstHits.load() == 8U);
	CHECK(secondHits.load() == 8U);

	wld.reset_sched();
}

#if GAIA_ASSERT_ENABLED
TEST_CASE("Exec - relation query invalidation advances structural epoch for QueryWork checks") {
	TestWorld twld;

	const auto groupRel = wld.add();
	const auto b1 = wld.add();
	const auto b2 = wld.add();
	const auto grp = wld.add();
	wld.parent(grp, b1);

	const auto e = wld.add();
	wld.build(e).add<Position>().add(ecs::Pair(groupRel, grp)).commit();

	auto groupFn = [](const ecs::World& w, const ecs::Archetype& arch, ecs::Entity rel) -> ecs::GroupId {
		for (const auto id: arch.ids_view()) {
			if (id.pair() && id.id() == rel.id()) {
				const auto p = w.target(w.get(id.gen()), ecs::Parent);
				return p != ecs::EntityBad ? p.id() : 0U;
			}
		}
		return 0U;
	};

	auto q = wld.query().all<Position>().group_by(groupRel, groupFn).group_dep(ecs::Parent);
	CHECK(q.count() == 1U);

	const auto epochBefore = wld.structural_epoch();
	wld.parent(grp, b2);
	CHECK(wld.structural_epoch() != epochBefore);
}
#endif

TEST_CASE("Multithreading - former main thread refreshes stale worker context after make_main_thread") {
	auto& tp = mt::ThreadPool::get();
	const uint32_t prevFrameTotal = tp.workers() + 1U;
	const uint32_t prevBg = tp.background_workers();

	// Pass 0 leaves worker storage untouched (exercises the slot-0 main_thread() guard).
	// Pass 1 reallocates worker storage (exercises the m_workerStorageGen guard without dangling reads).
	for (uint32_t pass = 0; pass < 2U; ++pass) {
		const bool reallocateStorage = pass == 1U;
		tp.set_background_workers(0);
		tp.set_max_workers(2, 0);

		std::atomic<bool> handedOff{false};
		std::atomic<bool> doneChecking{false};
		std::thread newMain([&]() {
			tp.make_main_thread();
			if (reallocateStorage) {
				tp.set_max_workers(3, 0);
				tp.set_max_workers(2, 0);
			}
			handedOff.store(true, std::memory_order_release);
			while (!doneChecking.load(std::memory_order_acquire))
				std::this_thread::yield();
		});

		while (!handedOff.load(std::memory_order_acquire))
			std::this_thread::yield();

		CHECK_FALSE(tp.is_main_thread());
		CHECK_FALSE(tp.is_worker_thread());
		CHECK(tp.worker_idx() == mt::BadWorkerIdx);

		// Former main thread waiting on an unstaffed High job executes it as an external thread (BadWorkerIdx).
		std::atomic<uint32_t> highWorkerIdx{0U};
		std::atomic<uint32_t> highRuns{0U};
		mt::Job highJob;
		highJob.priority = mt::JobPriority::High;
		highJob.flags = mt::JobCreationFlags::ManualDelete;
		highJob.func = [&]() {
			highWorkerIdx.store(tp.worker_idx(), std::memory_order_release);
			highRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hHigh = tp.add(GAIA_MOV(highJob));
		tp.submit(hHigh);
		tp.wait(hHigh);
		tp.del(hHigh);
		CHECK(highRuns.load(std::memory_order_acquire) == 1U);
		CHECK(highWorkerIdx.load(std::memory_order_acquire) == mt::BadWorkerIdx);

		// Former main thread waiting on a staffed Low job lets the Low worker run it without touching slot 0.
		std::atomic<uint32_t> lowWorkerIdx{0U};
		std::atomic<uint32_t> lowRuns{0U};
		mt::Job lowJob;
		lowJob.priority = mt::JobPriority::Low;
		lowJob.flags = mt::JobCreationFlags::ManualDelete;
		lowJob.func = [&]() {
			lowWorkerIdx.store(tp.worker_idx(), std::memory_order_release);
			lowRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hLow = tp.add(GAIA_MOV(lowJob));
		tp.submit(hLow);
		tp.wait(hLow);
		tp.del(hLow);
		CHECK(lowRuns.load(std::memory_order_acquire) == 1U);
		CHECK(lowWorkerIdx.load(std::memory_order_acquire) != 0U);
		CHECK(lowWorkerIdx.load(std::memory_order_acquire) != mt::BadWorkerIdx);

		doneChecking.store(true, std::memory_order_release);
		newMain.join();
		tp.make_main_thread();
		CHECK(tp.is_main_thread());
		CHECK(tp.worker_idx() == 0U);
	}

	// Serialized former-main reconfiguration (both reuse via set_workers_high_prio and reallocation via set_max_workers)
	// must not bind slot 0 on the non-main caller, while the true main thread refreshes its slot-0 context cleanly.
	{
		tp.set_background_workers(0);
		tp.set_max_workers(2, 0);

		std::atomic<bool> handedOff{false};
		std::atomic<bool> reconfigured{false};
		std::atomic<bool> newMainOk{false};
		std::thread newMain([&]() {
			tp.make_main_thread();
			handedOff.store(true, std::memory_order_release);
			while (!reconfigured.load(std::memory_order_acquire))
				std::this_thread::yield();

			const bool isMain = tp.is_main_thread();
			const uint32_t idx = tp.worker_idx();
			std::atomic<uint32_t> mainJobRan{0U};
			mt::Job mainJob;
			mainJob.priority = mt::JobPriority::High;
			mainJob.flags = mt::JobCreationFlags::ManualDelete;
			mainJob.func = [&]() {
				mainJobRan.fetch_add(1U, std::memory_order_release);
			};
			const auto hMain = tp.add(GAIA_MOV(mainJob));
			tp.submit(hMain);
			tp.update();
			tp.wait(hMain);
			tp.del(hMain);
			newMainOk.store(
					isMain && idx == 0U && mainJobRan.load(std::memory_order_acquire) == 1U, std::memory_order_release);
		});

		while (!handedOff.load(std::memory_order_acquire))
			std::this_thread::yield();

		tp.set_workers_high_prio(1);
		CHECK_FALSE(tp.is_main_thread());
		CHECK_FALSE(tp.is_worker_thread());
		CHECK(tp.worker_idx() == mt::BadWorkerIdx);

		tp.set_max_workers(2, 0);
		CHECK_FALSE(tp.is_main_thread());
		CHECK_FALSE(tp.is_worker_thread());
		CHECK(tp.worker_idx() == mt::BadWorkerIdx);

		reconfigured.store(true, std::memory_order_release);
		newMain.join();
		CHECK(newMainOk.load(std::memory_order_acquire));

		tp.make_main_thread();
		CHECK(tp.is_main_thread());
		CHECK(tp.worker_idx() == 0U);
	}

	// Non-main reset() draining a High job P that calls wait(C) on a Low job after the Low worker has exited
	// must complete without deadlocking and without exposing slot 0 through worker_idx().
	{
		tp.set_background_workers(0);
		tp.set_max_workers(2, 0);

		std::atomic<bool> lowExited{false};
		mt::WorkerHooks hooks{};
		hooks.pCtx = &lowExited;
		hooks.onExit = [](void* ctx, uint32_t idx) {
			if (idx == 1U)
				((std::atomic<bool>*)ctx)->store(true, std::memory_order_release);
		};
		tp.set_worker_hooks(hooks);

		std::atomic<bool> handedOff{false};
		std::atomic<bool> done{false};
		std::thread newMain([&]() {
			tp.make_main_thread();
			handedOff.store(true, std::memory_order_release);
			while (!done.load(std::memory_order_acquire))
				std::this_thread::yield();
		});
		while (!handedOff.load(std::memory_order_acquire))
			std::this_thread::yield();

		std::atomic<uint32_t> cRuns{0U};
		std::atomic<uint32_t> pRuns{0U};
		std::atomic<uint32_t> pWorkerIdx{0U};
		std::atomic<bool> pSawMain{true};

		mt::Job childJob;
		childJob.priority = mt::JobPriority::Low;
		childJob.flags = mt::JobCreationFlags::ManualDelete;
		childJob.func = [&]() {
			cRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hChild = tp.add(GAIA_MOV(childJob));

		mt::Job parentJob;
		parentJob.priority = mt::JobPriority::High;
		parentJob.flags = mt::JobCreationFlags::ManualDelete;
		parentJob.func = [&]() {
			pWorkerIdx.store(tp.worker_idx(), std::memory_order_release);
			pSawMain.store(tp.is_main_thread(), std::memory_order_release);
			tp.wait(hChild);
			pRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hParent = tp.add(GAIA_MOV(parentJob));

		mt::Job prereqJob;
		prereqJob.priority = mt::JobPriority::High;
		prereqJob.flags = mt::JobCreationFlags::ManualDelete;
		prereqJob.func = [&]() {
			while (!lowExited.load(std::memory_order_acquire))
				std::this_thread::yield();
		};
		const auto hPrereq = tp.add(GAIA_MOV(prereqJob));

		tp.dep(hPrereq, hParent);
		tp.dep(hPrereq, hChild);
		tp.submit(hChild);
		tp.submit(hParent);
		tp.submit(hPrereq);

		// Reconfigure from the non-main thread: triggers reset() which drains H -> P -> wait(C) after Low exits.
		tp.set_workers_high_prio(1);
		tp.del(hPrereq);
		tp.del(hParent);
		tp.del(hChild);

		CHECK(cRuns.load(std::memory_order_acquire) == 1U);
		CHECK(pRuns.load(std::memory_order_acquire) == 1U);
		CHECK(pWorkerIdx.load(std::memory_order_acquire) == mt::BadWorkerIdx);
		CHECK_FALSE(pSawMain.load(std::memory_order_acquire));
		CHECK_FALSE(tp.is_main_thread());
		CHECK(tp.worker_idx() == mt::BadWorkerIdx);

		done.store(true, std::memory_order_release);
		newMain.join();
		tp.make_main_thread();
		tp.set_worker_hooks({});
	}

	// Non-main reset() draining High P that waits on already-executing Low C must not pick up
	// unrelated queued background job B waiting on P.
	{
		tp.set_background_workers(0);
		tp.set_max_workers(2, 0);

		std::atomic<bool> handedOff{false};
		std::atomic<bool> done{false};
		std::thread newMain([&]() {
			tp.make_main_thread();
			handedOff.store(true, std::memory_order_release);
			while (!done.load(std::memory_order_acquire))
				std::this_thread::yield();
		});
		while (!handedOff.load(std::memory_order_acquire))
			std::this_thread::yield();

		std::atomic<bool> childStarted{false};
		std::atomic<bool> pEnteringWait{false};
		std::atomic<bool> releaseChild{false};
		std::atomic<uint32_t> cRuns{0U};
		std::atomic<uint32_t> pRuns{0U};
		std::atomic<uint32_t> bRuns{0U};

		mt::Job childJob;
		childJob.priority = mt::JobPriority::Low;
		childJob.flags = mt::JobCreationFlags::ManualDelete;
		childJob.func = [&]() {
			childStarted.store(true, std::memory_order_release);
			while (!releaseChild.load(std::memory_order_acquire))
				std::this_thread::yield();
			cRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hChild = tp.add(GAIA_MOV(childJob));

		mt::Job parentJob;
		parentJob.priority = mt::JobPriority::High;
		parentJob.flags = mt::JobCreationFlags::ManualDelete;
		parentJob.func = [&]() {
			pEnteringWait.store(true, std::memory_order_release);
			tp.wait(hChild);
			pRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hParent = tp.add(GAIA_MOV(parentJob));

		mt::Job bgJob;
		bgJob.priority = mt::JobPriority::Low;
		bgJob.flags = (mt::JobCreationFlags)((uint8_t)mt::JobCreationFlags::ManualDelete |
																				 (uint8_t)mt::JobCreationFlags::Background);
		bgJob.func = [&]() {
			tp.wait(hParent);
			bRuns.fetch_add(1U, std::memory_order_release);
		};
		const auto hBg = tp.add(GAIA_MOV(bgJob));

		std::thread releaser([&]() {
			while (!pEnteringWait.load(std::memory_order_acquire))
				std::this_thread::yield();
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			releaseChild.store(true, std::memory_order_release);
		});

		tp.submit(hChild);
		while (!childStarted.load(std::memory_order_acquire))
			std::this_thread::yield();
		tp.submit(hBg);
		tp.submit(hParent);

		tp.set_workers_high_prio(1);
		releaser.join();
		tp.del(hBg);
		tp.del(hParent);
		tp.del(hChild);

		CHECK(cRuns.load(std::memory_order_acquire) == 1U);
		CHECK(pRuns.load(std::memory_order_acquire) == 1U);
		CHECK(bRuns.load(std::memory_order_acquire) == 1U);

		done.store(true, std::memory_order_release);
		newMain.join();
		tp.make_main_thread();
	}

	tp.set_background_workers(prevBg);
	tp.set_max_workers(prevFrameTotal, prevFrameTotal > 1U ? prevFrameTotal - 1U : 0U);
}
