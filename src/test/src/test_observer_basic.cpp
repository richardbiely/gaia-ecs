#include "test_common.h"

#define TestWorld SparseTestWorld

#if GAIA_OBSERVERS_ENABLED

TEST_CASE("Observer - simple") {
	TestWorld twld;
	uint32_t cnt = 0;
	bool negativeQueryHit = false;

	const auto on_add = wld.observer() //
													.event(ecs::ObserverEvent::OnAdd)
													.all<Position>()
													.all<Acceleration>()
													.on_each([&cnt, &negativeQueryHit]() {
														++cnt;
														negativeQueryHit = false;
													})
													.entity();
	(void)on_add;
	const auto on_empty = wld.observer() //
														.event(ecs::ObserverEvent::OnAdd)
														.no<Position>()
														.no<Acceleration>()
														.on_each([&cnt, &negativeQueryHit]() {
															++cnt;
															negativeQueryHit = true;
														})
														.entity();
	(void)on_empty;

	ecs::Entity e, e1, e2;

	// OnAdd
	{
		cnt = 0;
		e = wld.add();
		{
			// Observer will not trigger yet
			wld.add<Position>(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			// Both components were added, trigger the observer now.
			wld.add<Acceleration>(e);
			CHECK(cnt == 1);
			CHECK_FALSE(negativeQueryHit);
		}

		{
			cnt = 0;
			e1 = wld.copy(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
		}

		{
			cnt = 0;
			e2 = wld.copy_ext(e);
			CHECK(cnt == 1);
			CHECK_FALSE(negativeQueryHit);
		}

		{
			cnt = 0;
			ecs::Entity e3 = wld.add();
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			ecs::EntityBuilder builder = wld.build(e3);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			builder.add<Acceleration>().add<Position>();
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			// Commit changes. The observer will triggers now.
			builder.commit();
			CHECK(cnt == 1);
			CHECK_FALSE(negativeQueryHit);
		}
	}

	// OnAdd disabled
	{
		wld.enable(on_add, false);

		cnt = 0;
		e = wld.add();
		{
			// Observer will not trigger yet
			wld.add<Position>(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			// Both components were added, trigger the observer now.
			wld.add<Acceleration>(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
		}

		{
			cnt = 0;
			e1 = wld.copy(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
		}

		{
			cnt = 0;
			e2 = wld.copy_ext(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
		}

		{
			cnt = 0;
			ecs::Entity e3 = wld.add();
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			ecs::EntityBuilder builder = wld.build(e3);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			builder.add<Acceleration>().add<Position>();
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			// Commit changes. The observer will triggers now.
			builder.commit();
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
		}

		wld.enable(on_add, true);
	}

	// OnAdd for the all-negative query
	{
		cnt = 0;
		{
			// Observer will not trigger yet
			wld.del<Position>(e);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			// Both components were added, trigger the observer now.
			wld.del<Acceleration>(e);
			CHECK(cnt == 1);
			CHECK(negativeQueryHit);
		}

		{
			cnt = 0;
			negativeQueryHit = false;
			ecs::EntityBuilder builder = wld.build(e1);
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			builder.del<Acceleration>().del<Position>();
			CHECK(cnt == 0);
			CHECK_FALSE(negativeQueryHit);
			// Commit changes. The observer will triggers now.
			builder.commit();
			CHECK(cnt == 1);
			CHECK(negativeQueryHit);
		}
	}
}

TEST_CASE("Observer - all-negative membership transitions") {
	TestWorld twld;

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	const auto onAdd = wld.observer()
												 .event(ecs::ObserverEvent::OnAdd)
												 .no<Position>()
												 .no<Acceleration>()
												 .on_each([&] {
													 ++addHits;
												 })
												 .entity();
	const auto onDel = wld.observer()
												 .event(ecs::ObserverEvent::OnDel)
												 .no<Position>()
												 .no<Acceleration>()
												 .on_each([&] {
													 ++delHits;
												 })
												 .entity();

	CHECK(wld.observers().data(onAdd).plan.uses_diff_dispatch());
	CHECK(wld.observers().data(onDel).plan.uses_diff_dispatch());

	const auto entity = wld.add();
	wld.add<Position>(entity);
	CHECK(addHits == 0);
	CHECK(delHits == 1);

	wld.del<Position>(entity);
	CHECK(addHits == 1);
	CHECK(delHits == 1);

	wld.add<Acceleration>(entity);
	CHECK(addHits == 1);
	CHECK(delHits == 2);

	wld.del<Acceleration>(entity);
	CHECK(addHits == 2);
	CHECK(delHits == 2);
}

TEST_CASE("Observer - builder exposes kind and scope") {
	TestWorld twld;

	const auto observerEntity = wld.observer()
																	.event(ecs::ObserverEvent::OnAdd)
																	.kind(ecs::QueryCacheKind::All)
																	.scope(ecs::QueryCacheScope::Shared)
																	.all<Position>()
																	.on_each([](ecs::Iter&) {})
																	.entity();

	auto ss = wld.acc(observerEntity);
	const auto& obsHdr = ss.get<ecs::Observer_>();
	(void)obsHdr;
	const auto& obsData = wld.observers().data(observerEntity);
	CHECK(obsData.query.kind() == ecs::QueryCacheKind::All);
	CHECK(obsData.query.scope() == ecs::QueryCacheScope::Shared);
}

TEST_CASE("Observer - event can be selected after query terms") {
	SUBCASE("OnDel") {
		TestWorld twld;

		uint32_t hits = 0;
		const auto observer = wld.observer()
															.all<Position>()
															.event(ecs::ObserverEvent::OnDel)
															.on_each([&](ecs::Iter&) {
																++hits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		CHECK(hits == 0);

		wld.del<Position>(entity);
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("OnSet") {
		TestWorld twld;

		uint32_t hits = 0;
		const auto observer = wld.observer()
															.all<Position>()
															.event(ecs::ObserverEvent::OnSet)
															.on_each([&](ecs::Iter&) {
																++hits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		CHECK(hits == 0);

		wld.set<Position>(entity) = {1.0f, 2.0f, 3.0f};
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("event changed more than once") {
		TestWorld twld;

		uint32_t hits = 0;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnSet)
															.all<Position>()
															.event(ecs::ObserverEvent::OnDel)
															.on_each([&](ecs::Iter&) {
																++hits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		wld.set<Position>(entity) = {1.0f, 2.0f, 3.0f};
		CHECK(hits == 0);

		wld.del<Position>(entity);
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("dynamic pair term") {
		TestWorld twld;

		const auto relation = wld.add();
		const auto target = wld.add();
		const auto entity = wld.add();
		const auto pair = ecs::Pair(relation, target);
		uint32_t hits = 0;
		const auto observer = wld.observer()
															.all(ecs::Pair(relation, ecs::All))
															.event(ecs::ObserverEvent::OnDel)
															.on_each([&](ecs::Iter&) {
																++hits;
															})
															.entity();

		wld.add(entity, pair);
		CHECK(hits == 0);

		wld.del(entity, pair);
		CHECK(hits == 1);
		(void)observer;
	}
}

TEST_CASE("Observer - invalid kind reports reason") {
	TestWorld twld;

	const auto observerEntity = wld.observer()
																	.event(ecs::ObserverEvent::OnAdd)
																	.kind(ecs::QueryCacheKind::All)
																	.no<Position>()
																	.on_each([](ecs::Iter&) {})
																	.entity();

	auto& obsData = wld.observers().data(observerEntity);
	CHECK_FALSE(obsData.query.valid());
	CHECK(obsData.query.kind_error() == ecs::QueryKindRes::AllNotIm);
	CHECK(cstr_view(obsData.query.kind_error_str()).find("immediate") != BadIndex);
}

TEST_CASE("Observer - OnSet") {
	TestWorld twld;

	uint32_t hits = 0;
	ecs::Entity last = ecs::EntityBad;
	Position lastPos{};
	uint32_t sparseHits = 0;
	ecs::Entity sparseLast = ecs::EntityBad;
	PositionSparse lastSparsePos{};

	const auto observerSet = wld.observer()
															 .event(ecs::ObserverEvent::OnSet)
															 .all<Position>()
															 .on_each([&](ecs::Entity entity, const Position& pos) {
																 ++hits;
																 last = entity;
																 lastPos = pos;
															 })
															 .entity();
	(void)observerSet;

	const auto sparseObserverSet = wld.observer()
																		 .event(ecs::ObserverEvent::OnSet)
																		 .all<PositionSparse>()
																		 .on_each([&](ecs::Entity entity, const PositionSparse& pos) {
																			 ++sparseHits;
																			 sparseLast = entity;
																			 lastSparsePos = pos;
																		 })
																		 .entity();
	(void)sparseObserverSet;

	const auto e = wld.add();
	wld.add<Position>(e);
	wld.add<Rotation>(e, {4.0f, 5.0f, 6.0f, 0.0f});

	CHECK(hits == 0);

	wld.set<Rotation>(e) = {7.0f, 8.0f, 9.0f, 0.0f};
	CHECK(hits == 0);

	wld.set<Position>(e) = {10.0f, 11.0f, 12.0f};
	CHECK(hits == 1);
	CHECK(last == e);
	CHECK(lastPos.x == doctest::Approx(10.0f));
	CHECK(lastPos.y == doctest::Approx(11.0f));
	CHECK(lastPos.z == doctest::Approx(12.0f));

	wld.acc_mut(e).set<Position>({13.0f, 14.0f, 15.0f});
	CHECK(hits == 2);
	CHECK(last == e);
	CHECK(lastPos.x == doctest::Approx(13.0f));
	CHECK(lastPos.y == doctest::Approx(14.0f));
	CHECK(lastPos.z == doctest::Approx(15.0f));

	wld.acc_mut(e).sset<Position>({16.0f, 17.0f, 18.0f});
	CHECK(hits == 2);

	wld.modify<Position, false>(e);
	CHECK(hits == 2);

	wld.modify<Position, true>(e);
	CHECK(hits == 3);
	CHECK(last == e);

	wld.add<PositionSparse>(e);
	CHECK(sparseHits == 0);

	wld.set<PositionSparse>(e) = {19.0f, 20.0f, 21.0f};
	CHECK(sparseHits == 1);
	CHECK(sparseLast == e);
	CHECK(lastSparsePos.x == doctest::Approx(19.0f));
	CHECK(lastSparsePos.y == doctest::Approx(20.0f));
	CHECK(lastSparsePos.z == doctest::Approx(21.0f));

	const auto e2 = wld.add();
	wld.add<Position>(e2, {22.0f, 23.0f, 24.0f});
	CHECK(hits == 3);
	CHECK(last == e);

	wld.set<Position>(e2) = {25.0f, 26.0f, 27.0f};
	CHECK(hits == 4);
	CHECK(last == e2);
	CHECK(lastPos.x == doctest::Approx(25.0f));
	CHECK(lastPos.y == doctest::Approx(26.0f));
	CHECK(lastPos.z == doctest::Approx(27.0f));
}

TEST_CASE("Observer - command buffer preserves add payloads and set notifications") {
	TestWorld twld;

	uint32_t tableAddHits = 0;
	uint32_t sparseAddHits = 0;
	uint32_t tableSetHits = 0;
	uint32_t sparseSetHits = 0;
	Position addedTable{};
	PositionSparse addedSparse{};
	Position setTable{};
	PositionSparse setSparse{};

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<Position>()
			.on_each([&](const Position& value) {
				++tableAddHits;
				addedTable = value;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<PositionSparse>()
			.on_each([&](const PositionSparse& value) {
				++sparseAddHits;
				addedSparse = value;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Position>()
			.on_each([&](const Position& value) {
				++tableSetHits;
				setTable = value;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<PositionSparse>()
			.on_each([&](const PositionSparse& value) {
				++sparseSetHits;
				setSparse = value;
			})
			.entity();

	const auto tableEntity = wld.add();
	const auto sparseEntity = wld.add();
	ecs::CommandBufferST commandBuffer(wld);
	commandBuffer.add<Position>(tableEntity, {1.0f, 2.0f, 3.0f});
	commandBuffer.add<PositionSparse>(sparseEntity, {4.0f, 5.0f, 6.0f});
	commandBuffer.commit();

	CHECK(tableAddHits == 1);
	CHECK(sparseAddHits == 1);
	CHECK(addedTable.x == doctest::Approx(1.0f));
	CHECK(addedSparse.x == doctest::Approx(4.0f));
	CHECK(tableSetHits == 0);
	CHECK(sparseSetHits == 0);

	commandBuffer.set<Position>(tableEntity, {7.0f, 8.0f, 9.0f});
	commandBuffer.set<PositionSparse>(sparseEntity, {10.0f, 11.0f, 12.0f});
	commandBuffer.commit();

	CHECK(tableSetHits == 1);
	CHECK(sparseSetHits == 1);
	CHECK(setTable.x == doctest::Approx(7.0f));
	CHECK(setSparse.x == doctest::Approx(10.0f));
}

TEST_CASE("World modify emits OnSet for raw writes") {
	TestWorld twld;

	uint32_t hits = 0;
	Position lastPos{};
	uint32_t sparseHits = 0;
	PositionSparse lastSparsePos{};

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<Position>()
			.on_each([&](ecs::Entity, const Position& pos) {
				++hits;
				lastPos = pos;
			})
			.entity();

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<PositionSparse>()
			.on_each([&](ecs::Entity, const PositionSparse& pos) {
				++sparseHits;
				lastSparsePos = pos;
			})
			.entity();

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.add<PositionSparse>(e, {4.0f, 5.0f, 6.0f});

	{
		auto& pos = wld.mut<Position>(e);
		pos = {7.0f, 8.0f, 9.0f};
	}
	wld.modify<Position, false>(e);
	CHECK(hits == 0);
	wld.modify<Position, true>(e);
	CHECK(hits == 1);
	CHECK(lastPos.x == doctest::Approx(7.0f));
	CHECK(lastPos.y == doctest::Approx(8.0f));
	CHECK(lastPos.z == doctest::Approx(9.0f));

	{
		auto& pos = wld.mut<PositionSparse>(e);
		pos = {10.0f, 11.0f, 12.0f};
	}
	wld.modify<PositionSparse, false>(e);
	CHECK(sparseHits == 0);
	wld.modify<PositionSparse, true>(e);
	CHECK(sparseHits == 1);
	CHECK(lastSparsePos.x == doctest::Approx(10.0f));
	CHECK(lastSparsePos.y == doctest::Approx(11.0f));
	CHECK(lastSparsePos.z == doctest::Approx(12.0f));
}

TEST_CASE("World modify emits OnSet for raw object writes") {
	TestWorld twld;

	const auto& runtimeTableComp = add_runtime_component(
			wld, "Observer_Runtime_Table_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Table,
			(uint32_t)alignof(Position));
	const auto& runtimeSparseComp = add_runtime_component(
			wld, "Observer_Runtime_Sparse_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeSparseComp.entity, ecs::DontFragment);

	uint32_t tableHits = 0;
	ecs::Entity lastTable = ecs::EntityBad;
	uint32_t sparseHits = 0;
	ecs::Entity lastSparse = ecs::EntityBad;

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all(runtimeTableComp.entity)
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++tableHits;
					lastTable = entities[i];
				}
			})
			.entity();

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all(runtimeSparseComp.entity)
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++sparseHits;
					lastSparse = entities[i];
				}
			})
			.entity();

	const auto e = wld.add();
	wld.add(e, runtimeTableComp.entity, Position{1.0f, 2.0f, 3.0f});
	wld.add(e, runtimeSparseComp.entity, Position{4.0f, 5.0f, 6.0f});

	{
		auto& pos = wld.mut<Position>(e, runtimeTableComp.entity);
		pos = {7.0f, 8.0f, 9.0f};
	}
	wld.modify<Position, false>(e, runtimeTableComp.entity);
	CHECK(tableHits == 0);
	wld.modify<Position, true>(e, runtimeTableComp.entity);
	CHECK(tableHits == 1);
	CHECK(lastTable == e);
	{
		const auto& pos = wld.get<Position>(e, runtimeTableComp.entity);
		CHECK(pos.x == doctest::Approx(7.0f));
		CHECK(pos.y == doctest::Approx(8.0f));
		CHECK(pos.z == doctest::Approx(9.0f));
	}

	{
		auto& pos = wld.mut<Position>(e, runtimeSparseComp.entity);
		pos = {10.0f, 11.0f, 12.0f};
	}
	wld.modify<Position, false>(e, runtimeSparseComp.entity);
	CHECK(sparseHits == 0);
	wld.modify<Position, true>(e, runtimeSparseComp.entity);
	CHECK(sparseHits == 1);
	CHECK(lastSparse == e);
	{
		const auto& pos = wld.get<Position>(e, runtimeSparseComp.entity);
		CHECK(pos.x == doctest::Approx(10.0f));
		CHECK(pos.y == doctest::Approx(11.0f));
		CHECK(pos.z == doctest::Approx(12.0f));
	}
}

TEST_CASE("Observer - OnSet for immediate object writes") {
	TestWorld twld;

	const auto& runtimeTableComp = add_runtime_component(
			wld, "Observer_Runtime_Table_Position_Setter", (uint32_t)sizeof(Position), ecs::DataStorageType::Table,
			(uint32_t)alignof(Position));
	const auto& runtimeSparseComp = add_runtime_component(
			wld, "Observer_Runtime_Sparse_Position_Setter", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeSparseComp.entity, ecs::DontFragment);

	uint32_t tableHits = 0;
	ecs::Entity lastTable = ecs::EntityBad;
	uint32_t sparseHits = 0;
	ecs::Entity lastSparse = ecs::EntityBad;

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all(runtimeTableComp.entity)
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++tableHits;
					lastTable = entities[i];
				}
			})
			.entity();

	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all(runtimeSparseComp.entity)
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++sparseHits;
					lastSparse = entities[i];
				}
			})
			.entity();

	const auto e = wld.add();
	wld.add(e, runtimeTableComp.entity, Position{1.0f, 2.0f, 3.0f});
	wld.add(e, runtimeSparseComp.entity, Position{4.0f, 5.0f, 6.0f});

	auto setter = wld.acc_mut(e);
	setter.set<Position>(runtimeTableComp.entity, Position{7.0f, 8.0f, 9.0f});
	CHECK(tableHits == 1);
	CHECK(lastTable == e);

	setter.sset<Position>(runtimeTableComp.entity, Position{10.0f, 11.0f, 12.0f});
	CHECK(tableHits == 1);

	setter.set<Position>(runtimeSparseComp.entity, Position{13.0f, 14.0f, 15.0f});
	CHECK(sparseHits == 1);
	CHECK(lastSparse == e);

	setter.sset<Position>(runtimeSparseComp.entity, Position{16.0f, 17.0f, 18.0f});
	CHECK(sparseHits == 1);
}

TEST_CASE("Observer - OnSet after query write callbacks") {
	SUBCASE("typed chunk-backed query") {
		TestWorld twld;

		uint32_t hits = 0;
		Position lastPos{};
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnSet)
															.all<Position>()
															.on_each([&](const Position& pos) {
																++hits;
																lastPos = pos;
															})
															.entity();
		(void)observer;

		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
		hits = 0;

		wld.query().all<Position&>().each([&](Position& pos) {
			CHECK(hits == 0);
			pos.x = 10.0f;
			pos.y = 11.0f;
			pos.z = 12.0f;
			CHECK(hits == 0);
		});

		CHECK(hits == 1);
		CHECK(lastPos.x == doctest::Approx(10.0f));
		CHECK(lastPos.y == doctest::Approx(11.0f));
		CHECK(lastPos.z == doctest::Approx(12.0f));
	}

	SUBCASE("Iter chunk-backed query") {
		TestWorld twld;

		uint32_t hits = 0;
		Position lastPos{};
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnSet)
															.all<Position>()
															.on_each([&](const Position& pos) {
																++hits;
																lastPos = pos;
															})
															.entity();
		(void)observer;

		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
		hits = 0;

		wld.query().all<Position&>().each([&](ecs::Iter& it) {
			auto posView = it.view_mut<Position>();
			CHECK(hits == 0);
			GAIA_EACH(it) {
				posView[i].x = 20.0f;
				posView[i].y = 21.0f;
				posView[i].z = 22.0f;
				CHECK(hits == 0);
			}
		});

		CHECK(hits == 1);
		CHECK(lastPos.x == doctest::Approx(20.0f));
		CHECK(lastPos.y == doctest::Approx(21.0f));
		CHECK(lastPos.z == doctest::Approx(22.0f));
	}

	SUBCASE("typed sparse query") {
		TestWorld twld;

		uint32_t hits = 0;
		PositionSparse lastPos{};
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnSet)
															.all<PositionSparse>()
															.on_each([&](const PositionSparse& pos) {
																++hits;
																lastPos = pos;
															})
															.entity();
		(void)observer;

		const auto e = wld.add();
		wld.add<PositionSparse>(e, {1.0f, 2.0f, 3.0f});
		hits = 0;

		wld.query().all<PositionSparse&>().each([&](PositionSparse& pos) {
			CHECK(hits == 0);
			pos.x = 30.0f;
			pos.y = 31.0f;
			pos.z = 32.0f;
			CHECK(hits == 0);
		});

		CHECK(hits == 1);
		CHECK(lastPos.x == doctest::Approx(30.0f));
		CHECK(lastPos.y == doctest::Approx(31.0f));
		CHECK(lastPos.z == doctest::Approx(32.0f));
	}
}

TEST_CASE("Observer - write callbacks emit OnSet after callback completion") {
	SUBCASE("typed callback") {
		TestWorld twld;

		uint32_t onSetHits = 0;
		Position lastPos{};
		const auto onSetObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnSet)
																	 .all<Position>()
																	 .on_each([&](const Position& pos) {
																		 ++onSetHits;
																		 lastPos = pos;
																	 })
																	 .entity();
		(void)onSetObserver;

		const auto onAddObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnAdd)
																	 .all<Position&>()
																	 .on_each([&](Position& pos) {
																		 CHECK(onSetHits == 0);
																		 pos.x = 40.0f;
																		 pos.y = 41.0f;
																		 pos.z = 42.0f;
																		 CHECK(onSetHits == 0);
																	 })
																	 .entity();
		(void)onAddObserver;

		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});

		CHECK(onSetHits == 1);
		CHECK(lastPos.x == doctest::Approx(40.0f));
		CHECK(lastPos.y == doctest::Approx(41.0f));
		CHECK(lastPos.z == doctest::Approx(42.0f));
		const auto pos = wld.get<Position>(e);
		CHECK(pos.x == doctest::Approx(40.0f));
		CHECK(pos.y == doctest::Approx(41.0f));
		CHECK(pos.z == doctest::Approx(42.0f));
	}

	SUBCASE("Iter callback") {
		TestWorld twld;

		uint32_t onSetHits = 0;
		Position lastPos{};
		const auto onSetObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnSet)
																	 .all<Position>()
																	 .on_each([&](const Position& pos) {
																		 ++onSetHits;
																		 lastPos = pos;
																	 })
																	 .entity();
		(void)onSetObserver;

		const auto onAddObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnAdd)
																	 .all<Position&>()
																	 .on_each([&](ecs::Iter& it) {
																		 auto posView = it.view_mut<Position>();
																		 CHECK(onSetHits == 0);
																		 GAIA_EACH(it) {
																			 posView[i].x = 50.0f;
																			 posView[i].y = 51.0f;
																			 posView[i].z = 52.0f;
																			 CHECK(onSetHits == 0);
																		 }
																	 })
																	 .entity();
		(void)onAddObserver;

		const auto e = wld.add();
		wld.add<Position>(e, {4.0f, 5.0f, 6.0f});

		CHECK(onSetHits == 1);
		CHECK(lastPos.x == doctest::Approx(50.0f));
		CHECK(lastPos.y == doctest::Approx(51.0f));
		CHECK(lastPos.z == doctest::Approx(52.0f));
		const auto pos = wld.get<Position>(e);
		CHECK(pos.x == doctest::Approx(50.0f));
		CHECK(pos.y == doctest::Approx(51.0f));
		CHECK(pos.z == doctest::Approx(52.0f));
	}

	SUBCASE("Iter any callback") {
		TestWorld twld;

		uint32_t onSetHits = 0;
		Position lastPos{};
		const auto onSetObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnSet)
																	 .all<Position>()
																	 .on_each([&](const Position& pos) {
																		 ++onSetHits;
																		 lastPos = pos;
																	 })
																	 .entity();
		(void)onSetObserver;

		const auto onAddObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnAdd)
																	 .all<Position&>()
																	 .on_each([&](ecs::Iter& it) {
																		 auto posView = it.view_any_mut<Position>(0);
																		 CHECK(onSetHits == 0);
																		 GAIA_EACH(it) {
																			 posView[i].x = 60.0f;
																			 posView[i].y = 61.0f;
																			 posView[i].z = 62.0f;
																			 CHECK(onSetHits == 0);
																		 }
																	 })
																	 .entity();
		(void)onAddObserver;

		const auto e = wld.add();
		wld.add<Position>(e, {7.0f, 8.0f, 9.0f});

		CHECK(onSetHits == 1);
		CHECK(lastPos.x == doctest::Approx(60.0f));
		CHECK(lastPos.y == doctest::Approx(61.0f));
		CHECK(lastPos.z == doctest::Approx(62.0f));
		const auto pos = wld.get<Position>(e);
		CHECK(pos.x == doctest::Approx(60.0f));
		CHECK(pos.y == doctest::Approx(61.0f));
		CHECK(pos.z == doctest::Approx(62.0f));
	}
}

TEST_CASE("Observer - SoA callbacks materialize direct payloads correctly") {
	SUBCASE("typed OnSet callback") {
		TestWorld twld;

		uint32_t hits = 0;
		PositionSoA lastPos{};
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnSet)
															.all<PositionSoA>()
															.on_each([&](const PositionSoA& pos) {
																++hits;
																lastPos = pos;
															})
															.entity();
		(void)observer;

		const auto e = wld.add();
		wld.add<PositionSoA>(e, {1.0f, 2.0f, 3.0f});
		hits = 0;

		wld.set<PositionSoA>(e) = PositionSoA{4.0f, 5.0f, 6.0f};

		CHECK(hits == 1);
		CHECK(lastPos.x == doctest::Approx(4.0f));
		CHECK(lastPos.y == doctest::Approx(5.0f));
		CHECK(lastPos.z == doctest::Approx(6.0f));
	}

	SUBCASE("Iter callback can read direct SoA payload") {
		TestWorld twld;

		uint32_t hits = 0;
		float lastX = 0.0f;
		float lastY = 0.0f;
		float lastZ = 0.0f;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnSet)
															.all<PositionSoA>()
															.on_each([&](ecs::Iter& it) {
																++hits;
																auto posView = it.view_any<PositionSoA>(0);
																auto xs = posView.template get<0>();
																auto ys = posView.template get<1>();
																auto zs = posView.template get<2>();
																CHECK(it.size() == 1);
																lastX = xs[0];
																lastY = ys[0];
																lastZ = zs[0];
															})
															.entity();
		(void)observer;

		const auto e = wld.add();
		wld.add<PositionSoA>(e, {7.0f, 8.0f, 9.0f});
		hits = 0;

		wld.set<PositionSoA>(e) = PositionSoA{10.0f, 11.0f, 12.0f};

		CHECK(hits == 1);
		CHECK(lastX == doctest::Approx(10.0f));
		CHECK(lastY == doctest::Approx(11.0f));
		CHECK(lastZ == doctest::Approx(12.0f));
	}

	SUBCASE("Iter any write callback emits SoA OnSet after callback completion") {
		TestWorld twld;

		uint32_t onSetHits = 0;
		PositionSoA lastPos{};
		const auto onSetObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnSet)
																	 .all<PositionSoA>()
																	 .on_each([&](const PositionSoA& pos) {
																		 ++onSetHits;
																		 lastPos = pos;
																	 })
																	 .entity();
		(void)onSetObserver;

		const auto onAddObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnAdd)
																	 .all<PositionSoA&>()
																	 .on_each([&](ecs::Iter& it) {
																		 auto posView = it.view_any_mut<PositionSoA>(0);
																		 auto xs = posView.template set<0>();
																		 auto ys = posView.template set<1>();
																		 auto zs = posView.template set<2>();
																		 CHECK(onSetHits == 0);
																		 CHECK(it.size() == 1);
																		 xs[0] = 13.0f;
																		 ys[0] = 14.0f;
																		 zs[0] = 15.0f;
																		 CHECK(onSetHits == 0);
																	 })
																	 .entity();
		(void)onAddObserver;

		const auto e = wld.add();
		wld.add<PositionSoA>(e, {1.0f, 2.0f, 3.0f});

		CHECK(onSetHits == 1);
		CHECK(lastPos.x == doctest::Approx(13.0f));
		CHECK(lastPos.y == doctest::Approx(14.0f));
		CHECK(lastPos.z == doctest::Approx(15.0f));
		const auto pos = wld.get<PositionSoA>(e);
		CHECK(pos.x == doctest::Approx(13.0f));
		CHECK(pos.y == doctest::Approx(14.0f));
		CHECK(pos.z == doctest::Approx(15.0f));
	}
}

TEST_CASE("EntityBuilder single-step graph rebuild tolerates stale del edges") {
	TestWorld twld;

	auto A = wld.add();
	auto B = wld.add();
	auto C = wld.add();

	auto e = wld.add();
	wld.add(e, A);
	wld.add(e, B);
	wld.add(e, C);
	wld.del(A);

	for (int i = 0; i < 2000; ++i) {
		auto x = wld.add();
		wld.add(x, B);
		wld.add(x, C);
		wld.del(x, B);
		wld.del(x);
		wld.update();
	}
}

TEST_CASE("EntityBuilder batching and later single-step archetype moves") {
	TestWorld twld;

	const auto tagA = wld.add();
	const auto tagB = wld.add();
	const auto eBatch = wld.add();

	{
		auto builder = wld.build(eBatch);
		builder.add(tagA).add(tagB);
		builder.commit();
	}

	CHECK(wld.has(eBatch, tagA));
	CHECK(wld.has(eBatch, tagB));

	const auto eSingle = wld.add();
	wld.add(eSingle, tagA);
	wld.add(eSingle, tagB);
	CHECK(wld.has(eSingle, tagA));
	CHECK(wld.has(eSingle, tagB));
}

TEST_CASE("Observer - copy_ext payload") {
	TestWorld twld;

	uint32_t hits = 0;
	uint32_t iterSize = 0;
	uint32_t entityViewSize = 0;
	ecs::Entity observedEntity = ecs::EntityBad;
	Position pos{};
	Acceleration acc{};

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all<Position>()
											 .all<Acceleration>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 iterSize = it.size();
												 auto entityView = it.view<ecs::Entity>();
												 entityViewSize = (uint32_t)entityView.size();
												 observedEntity = entityView[0];
												 auto posView = it.view<Position>();
												 auto accView = it.view<Acceleration>();
												 pos = posView[0];
												 acc = accView[0];
											 })
											 .entity();
	(void)obs;

	const auto src = wld.add();
	wld.add<Position>(src, {11.0f, 22.0f, 33.0f});
	wld.add<Acceleration>(src, {44.0f, 55.0f, 66.0f});

	hits = 0;
	iterSize = 0;
	entityViewSize = 0;
	observedEntity = ecs::EntityBad;
	pos = {};
	acc = {};

	const auto dst = wld.copy_ext(src);

	CHECK(hits == 1);
	CHECK(iterSize == 1);
	CHECK(entityViewSize == 1);
	CHECK(observedEntity == dst);
	CHECK(pos.x == 11.0f);
	CHECK(pos.y == 22.0f);
	CHECK(pos.z == 33.0f);
	CHECK(acc.x == 44.0f);
	CHECK(acc.y == 55.0f);
	CHECK(acc.z == 66.0f);
}

TEST_CASE("Observer - add with value payload") {
	TestWorld twld;

	uint32_t hits = 0;
	ecs::Entity observedEntity = ecs::EntityBad;
	Position pos{};

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all<Position>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 auto entityView = it.view<ecs::Entity>();
												 auto posView = it.view<Position>();
												 observedEntity = entityView[0];
												 pos = posView[0];
											 })
											 .entity();
	(void)obs;

	const auto e = wld.add();
	wld.add(e, wld.add<Position>().entity, Position{3.0f, 4.0f, 5.0f});

	CHECK(hits == 1);
	CHECK(observedEntity == e);
	CHECK(pos.x == doctest::Approx(3.0f));
	CHECK(pos.y == doctest::Approx(4.0f));
	CHECK(pos.z == doctest::Approx(5.0f));
}

TEST_CASE("Observer - add sparse with value payload") {
	TestWorld twld;

	uint32_t hits = 0;
	ecs::Entity observedEntity = ecs::EntityBad;
	PositionSparse pos{};

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all<PositionSparse>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 auto entityView = it.view<ecs::Entity>();
												 auto posView = it.view_any<PositionSparse>();
												 observedEntity = entityView[0];
												 pos = posView[0];
											 })
											 .entity();
	(void)obs;

	const auto e = wld.add();
	wld.add(e, wld.add<PositionSparse>().entity, PositionSparse{6.0f, 7.0f, 8.0f});

	CHECK(hits == 1);
	CHECK(observedEntity == e);
	CHECK(pos.x == doctest::Approx(6.0f));
	CHECK(pos.y == doctest::Approx(7.0f));
	CHECK(pos.z == doctest::Approx(8.0f));
}

TEST_CASE("Observer - typed pair add emits once with initialized payload") {
	struct Relation {};
	struct Payload {
		float value;
	};
	using PairType = ecs::pair<Relation, Payload>;

	TestWorld twld;
	const auto relation = wld.add<Relation>().entity;
	const auto target = wld.add<Payload>().entity;
	uint32_t hits = 0;
	float observedValue = -1.0f;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all(ecs::Pair(relation, target))
														.on_each([&](ecs::Iter& it) {
															++hits;
															observedValue = it.view_any<PairType>()[0].value;
														})
														.entity();

	const auto initialized = wld.add();
	wld.add<PairType>(initialized, {42.0f});
	CHECK(hits == 1);
	CHECK(observedValue == doctest::Approx(42.0f));

	const auto defaultInitialized = wld.add();
	wld.build(defaultInitialized).add<PairType>();
	CHECK(hits == 2);
	CHECK(wld.has(defaultInitialized, ecs::Pair(relation, target)));
	wld.build(defaultInitialized).del<PairType>();
	CHECK_FALSE(wld.has(defaultInitialized, ecs::Pair(relation, target)));
	CHECK(hits == 2);
	(void)observer;
}

TEST_CASE("Observer - del sparse with value payload") {
	TestWorld twld;

	uint32_t hits = 0;
	ecs::Entity observedEntity = ecs::EntityBad;
	PositionSparse pos{};

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnDel)
											 .all<PositionSparse>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 auto entityView = it.view<ecs::Entity>();
												 auto posView = it.view_any<PositionSparse>();
												 observedEntity = entityView[0];
												 pos = posView[0];
											 })
											 .entity();
	(void)obs;

	const auto e = wld.add();
	wld.add<PositionSparse>(e, {6.0f, 7.0f, 8.0f});

	hits = 0;
	observedEntity = ecs::EntityBad;
	pos = {};

	wld.del<PositionSparse>(e);

	CHECK(hits == 1);
	CHECK(observedEntity == e);
	CHECK(pos.x == doctest::Approx(6.0f));
	CHECK(pos.y == doctest::Approx(7.0f));
	CHECK(pos.z == doctest::Approx(8.0f));
}

TEST_CASE("Observer - deleting an entity emits component OnDel") {
	SUBCASE("table component") {
		TestWorld twld;
		uint32_t hits = 0;
		float observedX = 0.0f;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnDel)
															.all<Position>()
															.on_each([&](ecs::Iter& it) {
																++hits;
																observedX = it.view_any<Position>()[0].x;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity, {1.0f, 2.0f, 3.0f});
		wld.del(entity);
		CHECK(hits == 1);
		CHECK(observedX == doctest::Approx(1.0f));
		wld.update();
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("fragmenting sparse component") {
		TestWorld twld;
		uint32_t hits = 0;
		float observedX = 0.0f;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnDel)
															.all<PositionSparse>()
															.on_each([&](ecs::Iter& it) {
																++hits;
																observedX = it.view_any<PositionSparse>()[0].x;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {4.0f, 5.0f, 6.0f});
		wld.del(entity);
		CHECK(hits == 1);
		CHECK(observedX == doctest::Approx(4.0f));
		wld.update();
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("non-fragmenting sparse component") {
		TestWorld twld;
		const auto component = wld.add<PositionSparse>().entity;
		wld.add(component, ecs::DontFragment);
		uint32_t hits = 0;
		float observedX = 0.0f;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnDel)
															.all<PositionSparse>()
															.on_each([&](ecs::Iter& it) {
																++hits;
																observedX = it.view_any<PositionSparse>()[0].x;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {7.0f, 8.0f, 9.0f});
		wld.del(entity);
		CHECK(hits == 1);
		CHECK(observedX == doctest::Approx(7.0f));
		wld.update();
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("multi-term observer runs once") {
		TestWorld twld;
		uint32_t hits = 0;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnDel)
															.all<Position>()
															.all<Rotation>()
															.on_each([&](ecs::Iter&) {
																++hits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		wld.add<Rotation>(entity);
		wld.del(entity);
		CHECK(hits == 1);
		wld.update();
		CHECK(hits == 1);
		(void)observer;
	}
}

TEST_CASE("Observer - cascade deletion emits owned component OnDel") {
	TestWorld twld;
	const auto relation = wld.add();
	const auto target = wld.add();
	wld.add(relation, ecs::Pair(ecs::OnDeleteTarget, ecs::Delete));
	const auto sparseComponent = wld.add<PositionSparse>().entity;
	wld.add(sparseComponent, ecs::DontFragment);

	uint32_t positionCount = 0;
	uint32_t pairCount = 0;
	uint32_t sparseCount = 0;
	float sparseX = 0.0f;
	const auto positionObserver = wld.observer()
																		.event(ecs::ObserverEvent::OnDel)
																		.all<Position>()
																		.on_each([&](ecs::Iter& it) {
																			positionCount += it.size();
																			const auto entities = it.view<ecs::Entity>();
																			GAIA_EACH(it) wld.del(entities[i]);
																		})
																		.entity();
	const auto pairObserver = wld.observer()
																.event(ecs::ObserverEvent::OnDel)
																.all(ecs::Pair(relation, target))
																.on_each([&](ecs::Iter& it) {
																	pairCount += it.size();
																})
																.entity();
	const auto sparseObserver = wld.observer()
																	.event(ecs::ObserverEvent::OnDel)
																	.all<PositionSparse>()
																	.on_each([&](ecs::Iter& it) {
																		sparseCount += it.size();
																		sparseX = it.view_any<PositionSparse>()[0].x;
																	})
																	.entity();

	const auto sourceA = wld.add();
	const auto sourceB = wld.add();
	wld.add<Position>(sourceA);
	wld.add<Position>(sourceB);
	wld.add(sourceA, ecs::Pair(relation, target));
	wld.add(sourceB, ecs::Pair(relation, target));
	wld.add<PositionSparse>(sourceA, {12.0f, 13.0f, 14.0f});

	wld.del(target);
	CHECK_FALSE(wld.valid(sourceA));
	CHECK_FALSE(wld.valid(sourceB));
	CHECK(positionCount == 2);
	CHECK(pairCount == 2);
	CHECK(sparseCount == 1);
	CHECK(sparseX == doctest::Approx(12.0f));
	wld.update();
	CHECK(positionCount == 2);
	CHECK(pairCount == 2);
	CHECK(sparseCount == 1);
	(void)positionObserver;
	(void)pairObserver;
	(void)sparseObserver;
}

TEST_CASE("Observer - copy_ext sparse payload") {
	TestWorld twld;

	uint32_t hits = 0;
	uint32_t iterSize = 0;
	ecs::Entity observedEntity = ecs::EntityBad;
	PositionSparse pos{};

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all<PositionSparse>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 iterSize = it.size();
												 auto entityView = it.view<ecs::Entity>();
												 observedEntity = entityView[0];
												 auto posView = it.view_any<PositionSparse>();
												 pos = posView[0];
											 })
											 .entity();
	(void)obs;

	const auto src = wld.add();
	wld.add<PositionSparse>(src, {7.0f, 8.0f, 9.0f});

	hits = 0;
	iterSize = 0;
	observedEntity = ecs::EntityBad;
	pos = {};

	const auto dst = wld.copy_ext(src);

	CHECK(hits == 1);
	CHECK(iterSize == 1);
	CHECK(observedEntity == dst);
	CHECK(pos.x == 7.0f);
	CHECK(pos.y == 8.0f);
	CHECK(pos.z == 9.0f);
}

TEST_CASE("Observer - copy_ext_n payload") {
	TestWorld twld;

	constexpr uint32_t N = 1536;
	const auto src = wld.add();
	wld.add<Position>(src, {1.0f, 2.0f, 3.0f});
	wld.add<Acceleration>(src, {4.0f, 5.0f, 6.0f});

	uint32_t hits = 0;
	uint32_t seen = 0;
	cnt::darr<ecs::Entity> observedEntities;
	observedEntities.reserve(N);
	Position pos{};
	Acceleration acc{};

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all<Position>()
											 .all<Acceleration>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 seen += it.size();
												 auto entityView = it.view<ecs::Entity>();
												 auto posView = it.view<Position>();
												 auto accView = it.view<Acceleration>();
												 GAIA_EACH(it) {
													 observedEntities.push_back(entityView[i]);
													 pos = posView[i];
													 acc = accView[i];
													 CHECK(pos.x == 1.0f);
													 CHECK(pos.y == 2.0f);
													 CHECK(pos.z == 3.0f);
													 CHECK(acc.x == 4.0f);
													 CHECK(acc.y == 5.0f);
													 CHECK(acc.z == 6.0f);
												 }
											 })
											 .entity();
	(void)obs;

	uint32_t callbackSeen = 0;
	wld.copy_ext_n(src, N, [&](ecs::CopyIter& it) {
		callbackSeen += it.size();
	});

	CHECK(hits >= 1);
	CHECK(seen == N);
	CHECK(callbackSeen == N);
	CHECK(observedEntities.size() == N);
}

TEST_CASE("Observer - copy_ext_n sparse payload") {
	TestWorld twld;

	constexpr uint32_t N = 1536;
	const auto src = wld.add();
	wld.add<PositionSparse>(src, {7.0f, 8.0f, 9.0f});

	uint32_t hits = 0;
	uint32_t seen = 0;
	cnt::darr<ecs::Entity> observedEntities;
	observedEntities.reserve(N);

	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all<PositionSparse>()
											 .on_each([&](ecs::Iter& it) {
												 ++hits;
												 seen += it.size();
												 auto entityView = it.view<ecs::Entity>();
												 auto posView = it.view_any<PositionSparse>();
												 GAIA_EACH(it) {
													 observedEntities.push_back(entityView[i]);
													 const auto pos = posView[i];
													 CHECK(pos.x == 7.0f);
													 CHECK(pos.y == 8.0f);
													 CHECK(pos.z == 9.0f);
												 }
											 })
											 .entity();
	(void)obs;

	uint32_t callbackSeen = 0;
	wld.copy_ext_n(src, N, [&](ecs::Entity entity) {
		++callbackSeen;
		CHECK(wld.has<PositionSparse>(entity));
		const auto& pos = wld.get<PositionSparse>(entity);
		CHECK(pos.x == 7.0f);
		CHECK(pos.y == 8.0f);
		CHECK(pos.z == 9.0f);
	});

	CHECK(hits >= 1);
	CHECK(seen == N);
	CHECK(callbackSeen == N);
	CHECK(observedEntities.size() == N);
}

TEST_CASE("Observer - copy_ext with unrelated traversed source observers") {
	TestWorld twld;

	const auto connectedToA = wld.add();
	const auto connectedToB = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto src = wld.add();
	wld.add<Position>(src);
	wld.add(src, ecs::Pair(connectedToA, child));

	int hitsA = 0;
	int hitsB = 0;

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedToA, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter&) {
				++hitsA;
			});

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedToB, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter&) {
				++hitsB;
			});

	(void)wld.copy_ext(src);
	CHECK(hitsA == 1);
	CHECK(hitsB == 0);
}

TEST_CASE("copy_ext_n without names and with sparse data") {
	TestWorld twld;

	const auto src = wld.add();
	wld.name(src, "copy-ext-n-source");
	wld.add<PositionSparse>(src, {3.0f, 4.0f, 5.0f});

	cnt::darr<ecs::Entity> copied;
	wld.copy_ext_n(src, 8, [&](ecs::Entity entity) {
		copied.push_back(entity);
	});

	CHECK(copied.size() == 8);
	CHECK(wld.get("copy-ext-n-source") == src);
	CHECK(wld.name(src) == "copy-ext-n-source");

	for (const auto entity: copied) {
		CHECK(wld.name(entity).empty());
		CHECK(wld.has<PositionSparse>(entity));
		const auto& pos = wld.get<PositionSparse>(entity);
		CHECK(pos.x == doctest::Approx(3.0f));
		CHECK(pos.y == doctest::Approx(4.0f));
		CHECK(pos.z == doctest::Approx(5.0f));
	}
}

TEST_CASE("Observer - relation wildcard observes add and delete") {
	TestWorld twld;

	const auto homeOf = wld.add();
	const auto homeA = wld.add();
	const auto homeB = wld.add();
	const auto citizen = wld.add();

	uint32_t addHits = 0;
	uint32_t delHits = 0;

	const auto onAdd = wld.observer()
												 .event(ecs::ObserverEvent::OnAdd)
												 .all(ecs::Pair(homeOf, ecs::All))
												 .on_each([&](ecs::Iter&) {
													 ++addHits;
												 })
												 .entity();
	const auto onDel = wld.observer()
												 .event(ecs::ObserverEvent::OnDel)
												 .all(ecs::Pair(homeOf, ecs::All))
												 .on_each([&](ecs::Iter&) {
													 ++delHits;
												 })
												 .entity();
	(void)onAdd;
	(void)onDel;

	wld.add(citizen, ecs::Pair(homeOf, homeA));
	CHECK(addHits == 1);
	CHECK(delHits == 0);

	wld.del(citizen, ecs::Pair(homeOf, homeA));
	CHECK(addHits == 1);
	CHECK(delHits == 1);

	wld.add(citizen, ecs::Pair(homeOf, homeB));
	CHECK(addHits == 2);
	CHECK(delHits == 1);
}

TEST_CASE("Observer - exact relation pair observes only its target") {
	TestWorld twld;

	const auto homeOf = wld.add();
	const auto homeA = wld.add();
	const auto homeB = wld.add();
	const auto citizenA = wld.add();
	const auto citizenB = wld.add();

	uint32_t hits = 0;
	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnAdd)
											 .all(ecs::Pair(homeOf, homeA))
											 .on_each([&](ecs::Iter&) {
												 ++hits;
											 })
											 .entity();
	(void)obs;

	wld.add(citizenA, ecs::Pair(homeOf, homeB));
	CHECK(hits == 0);

	wld.add(citizenB, ecs::Pair(homeOf, homeA));
	CHECK(hits == 1);
}

TEST_CASE("Observer - relation retarget is delete and add") {
	TestWorld twld;

	const auto homeOf = wld.add();
	const auto homeA = wld.add();
	const auto homeB = wld.add();
	const auto citizen = wld.add();

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	uint32_t setHits = 0;

	const auto onAdd = wld.observer()
												 .event(ecs::ObserverEvent::OnAdd)
												 .all(ecs::Pair(homeOf, ecs::All))
												 .on_each([&](ecs::Iter&) {
													 ++addHits;
												 })
												 .entity();
	const auto onDel = wld.observer()
												 .event(ecs::ObserverEvent::OnDel)
												 .all(ecs::Pair(homeOf, ecs::All))
												 .on_each([&](ecs::Iter&) {
													 ++delHits;
												 })
												 .entity();
	const auto onSet = wld.observer()
												 .event(ecs::ObserverEvent::OnSet)
												 .all(ecs::Pair(homeOf, ecs::All))
												 .on_each([&](ecs::Iter&) {
													 ++setHits;
												 })
												 .entity();
	(void)onAdd;
	(void)onDel;
	(void)onSet;

	wld.add(citizen, ecs::Pair(homeOf, homeA));
	CHECK(addHits == 1);
	CHECK(delHits == 0);
	CHECK(setHits == 0);

	wld.del(citizen, ecs::Pair(homeOf, homeA));
	wld.add(citizen, ecs::Pair(homeOf, homeB));

	CHECK(addHits == 2);
	CHECK(delHits == 1);
	CHECK(setHits == 0);
}

TEST_CASE("Observer - fast path") {
	TestWorld twld;

	const auto relation = wld.add();
	const auto target = wld.add();
	const auto fixedPair = (ecs::Entity)ecs::Pair(relation, target);

	const auto baseEntity = wld.add();
	const auto inheritingEntity = wld.add();
	wld.as(inheritingEntity, baseEntity);
	const auto isPair = (ecs::Entity)ecs::Pair(ecs::Is, baseEntity);
	const auto wildcardPair = (ecs::Entity)ecs::Pair(relation, ecs::All);

	const auto observerAllPos =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([](ecs::Iter&) {}).entity();
	const auto observerNoPos =
			wld.observer().event(ecs::ObserverEvent::OnDel).no<Position>().on_each([](ecs::Iter&) {}).entity();
	const auto observerPairFixed =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(fixedPair).on_each([](ecs::Iter&) {}).entity();
	const auto observerPairIs =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(isPair).on_each([](ecs::Iter&) {}).entity();
	const auto observerPairWildcard =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(wildcardPair).on_each([](ecs::Iter&) {}).entity();
	ecs::QueryTermOptions readOpts;
	readOpts.read();
	const auto observerAllPosRead =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>(readOpts).on_each([](ecs::Iter&) {}).entity();
	ecs::QueryTermOptions writeOpts;
	writeOpts.write();
	const auto observerAllPosWrite =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>(writeOpts).on_each([](ecs::Iter&) {}).entity();
	ecs::QueryTermOptions travKindOnlyOpts;
	travKindOnlyOpts.trav_kind(ecs::QueryTravKind::Down);
	const auto observerAllPosTravKindOnly = wld.observer()
																							.event(ecs::ObserverEvent::OnAdd)
																							.all<Position>(travKindOnlyOpts)
																							.on_each([](ecs::Iter&) {})
																							.entity();
	ecs::QueryTermOptions travDepthOnlyOpts;
	travDepthOnlyOpts.trav_depth(2);
	const auto observerAllPosTravDepthOnly = wld.observer()
																							 .event(ecs::ObserverEvent::OnAdd)
																							 .all<Position>(travDepthOnlyOpts)
																							 .on_each([](ecs::Iter&) {})
																							 .entity();
	ecs::QueryTermOptions srcOpts;
	srcOpts.src(wld.add());
	const auto observerAllPosSrc =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>(srcOpts).on_each([](ecs::Iter&) {}).entity();
	ecs::QueryTermOptions travOpts;
	travOpts.trav(ecs::ChildOf);
	const auto observerAllPosTrav =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>(travOpts).on_each([](ecs::Iter&) {}).entity();
	const auto observerCascade = wld.observer()
																	 .event(ecs::ObserverEvent::OnAdd)
																	 .all<Position>()
																	 .depth_order(ecs::ChildOf)
																	 .on_each([](ecs::Iter&) {})
																	 .entity();

	const auto& dataAllPos = wld.observers().data(observerAllPos);
	const auto& dataNoPos = wld.observers().data(observerNoPos);
	const auto& dataPairFixed = wld.observers().data(observerPairFixed);
	const auto& dataPairIs = wld.observers().data(observerPairIs);
	const auto& dataPairWildcard = wld.observers().data(observerPairWildcard);
	const auto& dataAllPosRead = wld.observers().data(observerAllPosRead);
	const auto& dataAllPosWrite = wld.observers().data(observerAllPosWrite);
	const auto& dataAllPosTravKindOnly = wld.observers().data(observerAllPosTravKindOnly);
	const auto& dataAllPosTravDepthOnly = wld.observers().data(observerAllPosTravDepthOnly);
	const auto& dataAllPosSrc = wld.observers().data(observerAllPosSrc);
	const auto& dataAllPosTrav = wld.observers().data(observerAllPosTrav);
	auto& dataCascade = wld.observers().data(observerCascade);

	CHECK(dataAllPos.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);
	CHECK(dataNoPos.plan.fastPath == ecs::ObserverPlan::FastPath::SingleNegativeTerm);
	CHECK(dataPairFixed.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);
	CHECK(dataPairIs.plan.fastPath == ecs::ObserverPlan::FastPath::Disabled);
	CHECK(dataPairWildcard.plan.fastPath == ecs::ObserverPlan::FastPath::Disabled);
	CHECK(dataAllPosRead.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);
	CHECK(dataAllPosWrite.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);
	CHECK(dataAllPosTravKindOnly.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);
	CHECK(dataAllPosTravDepthOnly.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);
	CHECK(dataAllPosSrc.plan.fastPath == ecs::ObserverPlan::FastPath::Disabled);
	CHECK(dataAllPosTrav.plan.fastPath == ecs::ObserverPlan::FastPath::Disabled);
	CHECK(dataCascade.query.fetch().ctx().data.groupBy == ecs::ChildOf);
	CHECK(dataCascade.query.fetch().ctx().data.groupByFunc != nullptr);

	int pairHits = 0;
	const auto observerPairRuntime = wld.observer()
																			 .event(ecs::ObserverEvent::OnAdd)
																			 .all(fixedPair)
																			 .on_each([&pairHits](ecs::Iter&) {
																				 ++pairHits;
																			 })
																			 .entity();
	const auto e = wld.add();
	wld.add(e, ecs::Pair(relation, target));
	CHECK(pairHits == 1);
	(void)observerPairRuntime;
}

TEST_CASE("Observer - OnSet callback deletes pending observer") {
	TestWorld twld;

	const auto entity = wld.add();
	wld.add<Position>(entity, {});

	uint32_t firstHits = 0;
	uint32_t secondHits = 0;
	ecs::Entity observerToDelete = ecs::EntityBad;
	const auto deletingObserver = wld.observer()
																		.event(ecs::ObserverEvent::OnSet)
																		.all<Position>()
																		.on_each([&](ecs::Iter&) {
																			++firstHits;
																			wld.del(observerToDelete);
																		})
																		.entity();
	observerToDelete = wld.observer()
												 .event(ecs::ObserverEvent::OnSet)
												 .all<Position>()
												 .on_each([&](ecs::Iter&) {
													 ++secondHits;
												 })
												 .entity();

	wld.set<Position>(entity) = {};

	CHECK(firstHits == 1);
	CHECK(secondHits == 0);
	CHECK_FALSE(wld.valid(observerToDelete));
	(void)deletingObserver;
}

TEST_CASE("Observer - OnSet callback deletes itself") {
	TestWorld twld;

	const auto entity = wld.add();
	wld.add<Position>(entity, {});

	uint32_t hits = 0;
	ecs::Entity observer = ecs::EntityBad;
	observer = wld.observer()
								 .event(ecs::ObserverEvent::OnSet)
								 .all<Position>()
								 .on_each([&](ecs::Iter&) {
									 ++hits;
									 wld.del(observer);
								 })
								 .entity();

	wld.set<Position>(entity) = {};
	CHECK(hits == 1);
	CHECK_FALSE(wld.valid(observer));

	wld.set<Position>(entity) = {};
	CHECK(hits == 1);
}

TEST_CASE("Observer - OnSet callback registers observer") {
	TestWorld twld;

	const auto entity = wld.add();
	wld.add<Position>(entity, {});

	uint32_t firstHits = 0;
	uint32_t addedHits = 0;
	ecs::Entity addedObserver = ecs::EntityBad;
	const auto firstObserver = wld.observer()
																 .event(ecs::ObserverEvent::OnSet)
																 .all<Position>()
																 .on_each([&](ecs::Iter&) {
																	 ++firstHits;
																	 if (addedObserver != ecs::EntityBad)
																		 return;
																	 addedObserver = wld.observer()
																											 .event(ecs::ObserverEvent::OnSet)
																											 .all<Position>()
																											 .on_each([&](ecs::Iter&) {
																												 ++addedHits;
																											 })
																											 .entity();
																 })
																 .entity();

	wld.set<Position>(entity) = {};
	CHECK(firstHits == 1);
	CHECK(addedHits == 0);
	CHECK(wld.valid(addedObserver));

	wld.set<Position>(entity) = {};
	CHECK(firstHits == 2);
	CHECK(addedHits == 1);
	(void)firstObserver;
}

TEST_CASE("Observer - nested OnSet dispatch preserves pending observers") {
	TestWorld twld;

	const auto firstEntity = wld.add();
	const auto nestedEntity = wld.add();
	wld.add<Position>(firstEntity, {});
	wld.add<Position>(nestedEntity, {});

	uint32_t firstHits = 0;
	uint32_t secondHits = 0;
	bool nested = false;
	const auto firstObserver = wld.observer()
																 .event(ecs::ObserverEvent::OnSet)
																 .all<Position>()
																 .on_each([&](ecs::Iter&) {
																	 ++firstHits;
																	 if (nested)
																		 return;
																	 nested = true;
																	 wld.set<Position>(nestedEntity) = {};
																	 nested = false;
																 })
																 .entity();
	const auto secondObserver = wld.observer()
																	.event(ecs::ObserverEvent::OnSet)
																	.all<Position>()
																	.on_each([&](ecs::Iter&) {
																		++secondHits;
																	})
																	.entity();

	wld.set<Position>(firstEntity) = {};

	CHECK(firstHits == 2);
	CHECK(secondHits == 2);
	(void)firstObserver;
	(void)secondObserver;
}

TEST_CASE("Observer - nested OnSet dispatch does not replay enclosing observers") {
	// The re-entering observer is registered first, so it runs while later observers are
	// still pending. It writes a different component. A shared scratch buffer would overwrite
	// those pending slots with the nested matches and either drop them or run them twice.
	const uint32_t spectatorCounts[] = {4U, 16U};

	for (uint32_t spectatorIdx = 0; spectatorIdx < 2; ++spectatorIdx) {
		const uint32_t spectatorCount = spectatorCounts[spectatorIdx];
		TestWorld twld;
		const auto entity = wld.add();
		wld.add<Position>(entity, {});
		wld.add<Acceleration>(entity, {});

		uint32_t moverHits = 0;
		uint32_t positionHits = 0;
		uint32_t accelerationHits = 0;
		bool inMover = false;
		bool nestedDuringMover = false;

		const auto mover = wld.observer()
													 .event(ecs::ObserverEvent::OnSet)
													 .all<Position>()
													 .on_each([&](ecs::Iter& it) {
														 moverHits += it.size();
														 inMover = true;
														 if (it.size() > 0)
															 wld.set<Acceleration>(it.view<ecs::Entity>()[0]) = {};
														 inMover = false;
													 })
													 .entity();
		(void)mover;

		for (uint32_t i = 0; i < spectatorCount; ++i) {
			const auto positionSpectator = wld.observer()
																				 .event(ecs::ObserverEvent::OnSet)
																				 .all<Position>()
																				 .on_each([&](ecs::Iter& it) {
																					 positionHits += it.size();
																				 })
																				 .entity();
			const auto accelerationSpectator = wld.observer()
																						 .event(ecs::ObserverEvent::OnSet)
																						 .all<Acceleration>()
																						 .on_each([&](ecs::Iter& it) {
																							 accelerationHits += it.size();
																							 if (inMover)
																								 nestedDuringMover = true;
																						 })
																						 .entity();
			(void)positionSpectator;
			(void)accelerationSpectator;
		}

		wld.set<Position>(entity) = {};

		CHECK_FALSE(inMover);
		CHECK(nestedDuringMover);
		CHECK(moverHits == 1);
		CHECK(positionHits == spectatorCount);
		CHECK(accelerationHits == spectatorCount);
	}
}

TEST_CASE("Observer - direct matching evaluates all query terms") {
	SUBCASE("Negative term") {
		TestWorld twld;

		uint32_t addHits = 0;
		uint32_t delHits = 0;
		const auto onAdd = wld.observer()
													 .event(ecs::ObserverEvent::OnAdd)
													 .all<Position>()
													 .no<Acceleration>()
													 .on_each([&]() {
														 ++addHits;
													 })
													 .entity();
		const auto onDel = wld.observer()
													 .event(ecs::ObserverEvent::OnDel)
													 .all<Position>()
													 .no<Acceleration>()
													 .on_each([&]() {
														 ++delHits;
													 })
													 .entity();

		const auto entity = wld.add();
		wld.add<Acceleration>(entity);
		wld.add<Position>(entity);
		CHECK(addHits == 0);

		wld.del<Position>(entity);
		CHECK(delHits == 0);

		wld.del<Acceleration>(entity);
		wld.add<Position>(entity);
		CHECK(addHits == 1);

		wld.del<Position>(entity);
		CHECK(delHits == 1);

		wld.add<Position>(entity);
		CHECK(addHits == 2);
		wld.add<Acceleration>(entity);
		CHECK(delHits == 2);
		(void)onAdd;
		(void)onDel;
	}

	SUBCASE("Or group") {
		TestWorld twld;

		uint32_t hits = 0;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.all<Position>()
															.or_<Acceleration>()
															.or_<Rotation>()
															.on_each([&]() {
																++hits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		CHECK(hits == 0);

		wld.add<Acceleration>(entity);
		CHECK(hits == 1);
		(void)observer;
	}

	SUBCASE("Semantic Is with negative term") {
		TestWorld twld;

		const auto base = wld.add();
		uint32_t addHits = 0;
		uint32_t delHits = 0;
		const auto onAdd = wld.observer()
													 .event(ecs::ObserverEvent::OnAdd)
													 .is(base)
													 .no<Acceleration>()
													 .on_each([&]() {
														 ++addHits;
													 })
													 .entity();
		const auto onDel = wld.observer()
													 .event(ecs::ObserverEvent::OnDel)
													 .is(base)
													 .no<Acceleration>()
													 .on_each([&]() {
														 ++delHits;
													 })
													 .entity();

		const auto rejected = wld.add();
		wld.add<Acceleration>(rejected);
		wld.add(rejected, ecs::Pair(ecs::Is, base));
		CHECK(addHits == 0);
		CHECK(delHits == 0);

		const auto matching = wld.add();
		wld.add(matching, ecs::Pair(ecs::Is, base));
		CHECK(addHits == 1);
		CHECK(delHits == 0);

		wld.add<Acceleration>(matching);
		CHECK(delHits == 1);
		wld.del<Acceleration>(matching);
		CHECK(addHits == 2);
		(void)onAdd;
		(void)onDel;
	}

	SUBCASE("Strict In with negative term") {
		TestWorld twld;

		const auto base = wld.add();
		uint32_t hits = 0;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.in(base)
															.no<Acceleration>()
															.on_each([&]() {
																++hits;
															})
															.entity();

		const auto rejected = wld.add();
		wld.add<Acceleration>(rejected);
		wld.add(rejected, ecs::Pair(ecs::Is, base));
		CHECK(hits == 0);

		const auto matching = wld.add();
		wld.add(matching, ecs::Pair(ecs::Is, base));
		CHECK(hits == 1);
		(void)observer;
	}
}

TEST_CASE("Observer - monitor exact query membership transitions") {
	SUBCASE("Positive and negative terms") {
		TestWorld twld;

		uint32_t addHits = 0;
		uint32_t delHits = 0;
		ecs::Entity callbackEntity = ecs::EntityBad;
		const auto observer = wld.observer()
															.monitor()
															.all<Position>()
															.no<Acceleration>()
															.on_each([&](ecs::Iter& it) {
																callbackEntity = it.view<ecs::Entity>()[0];
																if (it.event() == ecs::ObserverEvent::OnAdd)
																	++addHits;
																else if (it.event() == ecs::ObserverEvent::OnDel)
																	++delHits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		CHECK(addHits == 1);
		CHECK(delHits == 0);
		CHECK(callbackEntity == entity);

		wld.add<Rotation>(entity);
		CHECK(addHits == 1);
		CHECK(delHits == 0);

		wld.add<Acceleration>(entity);
		CHECK(addHits == 1);
		CHECK(delHits == 1);
		CHECK(callbackEntity == entity);

		wld.del<Acceleration>(entity);
		CHECK(addHits == 2);
		CHECK(delHits == 1);

		wld.del<Position>(entity);
		CHECK(addHits == 2);
		CHECK(delHits == 2);
		(void)observer;
	}

	SUBCASE("Wildcard pair remains matched until the last pair is removed") {
		TestWorld twld;

		const auto relation = wld.add();
		const auto targetA = wld.add();
		const auto targetB = wld.add();
		uint32_t addHits = 0;
		uint32_t delHits = 0;
		const auto observer = wld.observer()
															.monitor()
															.all<Position>()
															.all(ecs::Pair(relation, ecs::All))
															.on_each([&](ecs::Iter& it) {
																if (it.event() == ecs::ObserverEvent::OnAdd)
																	++addHits;
																else if (it.event() == ecs::ObserverEvent::OnDel)
																	++delHits;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		CHECK(addHits == 0);
		CHECK(delHits == 0);

		const auto pairA = ecs::Pair(relation, targetA);
		const auto pairB = ecs::Pair(relation, targetB);
		wld.add(entity, pairA);
		CHECK(addHits == 1);
		CHECK(delHits == 0);

		wld.add(entity, pairB);
		CHECK(addHits == 1);
		CHECK(delHits == 0);

		wld.del(entity, pairA);
		CHECK(addHits == 1);
		CHECK(delHits == 0);

		wld.del(entity, pairB);
		CHECK(addHits == 1);
		CHECK(delHits == 1);
		(void)observer;
	}

	SUBCASE("Event selected after terms") {
		TestWorld twld;

		uint32_t addHits = 0;
		uint32_t delHits = 0;
		const auto observer = wld.observer()
															.all<Position>()
															.no<Acceleration>()
															.monitor()
															.on_each([&](ecs::Iter& it) {
																addHits += it.event() == ecs::ObserverEvent::OnAdd;
																delHits += it.event() == ecs::ObserverEvent::OnDel;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		wld.add<Acceleration>(entity);
		CHECK(addHits == 1);
		CHECK(delHits == 1);
		(void)observer;
	}

	SUBCASE("Changing away from monitor restores ordinary dispatch") {
		TestWorld twld;

		uint32_t hits = 0;
		const auto observer = wld.observer()
															.monitor()
															.all<Position>()
															.no<Acceleration>()
															.event(ecs::ObserverEvent::OnAdd)
															.on_each([&](ecs::Iter& it) {
																CHECK(it.event() == ecs::ObserverEvent::OnAdd);
																++hits;
															})
															.entity();

		CHECK(wld.observers().data(observer).plan.uses_diff_dispatch());
		const auto entity = wld.add();
		wld.add<Acceleration>(entity);
		wld.add<Position>(entity);
		CHECK(hits == 0);
		wld.del<Acceleration>(entity);
		CHECK(hits == 1);
	}

	SUBCASE("Entity creation and deletion") {
		TestWorld twld;

		uint32_t addHits = 0;
		uint32_t delHits = 0;
		const auto observer = wld.observer()
															.monitor()
															.all<Position>()
															.on_each([&](ecs::Iter& it) {
																addHits += it.event() == ecs::ObserverEvent::OnAdd;
																delHits += it.event() == ecs::ObserverEvent::OnDel;
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		CHECK(addHits == 1);
		CHECK(delHits == 0);

		wld.del(entity);
		CHECK(addHits == 1);
		CHECK(delHits == 1);
		wld.update();
		CHECK(delHits == 1);
		(void)observer;
	}

	SUBCASE("Ordinary negative observer reports its logical event") {
		TestWorld twld;

		ecs::ObserverEvent reported = ecs::ObserverEvent::None;
		const auto observer = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.no<Position>()
															.on_each([&](ecs::Iter& it) {
																reported = it.event();
															})
															.entity();

		const auto entity = wld.add();
		wld.add<Position>(entity);
		wld.del<Position>(entity);
		CHECK(reported == ecs::ObserverEvent::OnAdd);
		(void)observer;
	}
}

TEST_CASE("Observer - self deletion, disable, and target deletion during multi-target dispatch") {
	SUBCASE("Typed observer deleting itself on first target stops cleanly") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {7.0f, 8.0f, 9.0f});

		ecs::Entity obsEntity = ecs::EntityBad;
		uint32_t hits = 0;
		auto obs = wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>();
		obsEntity = obs.entity();
		obs.on_each([&](ecs::Entity, const Position& p) {
			CHECK(p.x == 7.0f);
			++hits;
			wld.del(obsEntity);
		});

		cnt::darray<ecs::Entity> clones;
		wld.copy_ext_n(proto, 3, [&](ecs::Entity e) {
			clones.push_back(e);
		});
		CHECK(clones.size() == 3);
		CHECK(hits == 1);
	}

	SUBCASE("Observer disabling itself on first target skips remaining targets") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {3.0f, 4.0f, 5.0f});

		ecs::Entity obsEntity = ecs::EntityBad;
		uint32_t hits = 0;
		auto obs = wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>();
		obsEntity = obs.entity();
		obs.on_each([&](ecs::Iter&) {
			++hits;
			wld.enable(obsEntity, false);
		});

		cnt::darray<ecs::Entity> clones;
		wld.copy_ext_n(proto, 3, [&](ecs::Entity e) {
			clones.push_back(e);
		});
		CHECK(clones.size() == 3);
		CHECK(hits == 1);
	}

	SUBCASE("OnSet observer deleting itself or mutating/deleting targets during chunk write") {
		TestWorld twld;

		const auto e0 = wld.add();
		const auto e1 = wld.add();
		const auto e2 = wld.add();
		wld.add<Position>(e0, {1.0f, 0.0f, 0.0f});
		wld.add<Position>(e1, {2.0f, 0.0f, 0.0f});
		wld.add<Position>(e2, {3.0f, 0.0f, 0.0f});

		ecs::Entity selfDelObs = ecs::EntityBad;
		uint32_t selfDelHits = 0;
		auto obsA = wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>();
		selfDelObs = obsA.entity();
		obsA.on_each([&](ecs::Entity, const Position&) {
			++selfDelHits;
			wld.del(selfDelObs);
		});

		cnt::darray<ecs::Entity> targetDelVisited;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](ecs::Entity e, const Position&) {
			targetDelVisited.push_back(e);
			if (e == e0)
				wld.del(e1);
		});

		wld.query().all<Position&>().each([](Position& p) {
			p.x += 10.0f;
		});

		CHECK(selfDelHits == 1);
		CHECK(targetDelVisited.size() == 2);
		CHECK(core::has(targetDelVisited, e0));
		CHECK_FALSE(core::has(targetDelVisited, e1));
		CHECK(core::has(targetDelVisited, e2));
	}

	SUBCASE("Writable observer deleting its own target does not corrupt adjacent rows") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {5.0f, 0.0f, 0.0f});

		cnt::darray<ecs::Entity> seen;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position&>().on_each([&](ecs::Iter& it) {
			auto pv = it.view_mut<Position>();
			const auto ev = it.view<ecs::Entity>();
			pv[0].x += 1.0f;
			seen.push_back(ev[0]);
			if (seen.size() == 1)
				wld.del(ev[0]);
		});

		wld.copy_ext_n(proto, 2, [](ecs::Entity) {});
		CHECK(seen.size() == 2);
		CHECK_FALSE(wld.valid(seen[0]));
		CHECK(wld.valid(seen[1]));
		CHECK(wld.get<Position>(seen[1]).x == 6.0f);
	}

	SUBCASE("Two OnAdd observers where first moves or deletes targets across batch sizes") {
		const uint32_t batchSizes[] = {1, 4, 33};
		for (const uint32_t count: batchSizes) {
			TestWorld twld;

			const auto proto = wld.add();
			wld.add<Position>(proto, {11.0f, 22.0f, 33.0f});
			// Pre-populate a bystander in the same archetype so row-0 swap-remove moves a real entity into slot 0.
			const auto bystander = wld.add();
			wld.add<Position>(bystander, {99.0f, 99.0f, 99.0f});

			cnt::darray<ecs::Entity> obs1Seen;
			cnt::darray<ecs::Entity> obs2Seen;
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position& p) {
				CHECK(p.x == 11.0f);
				obs1Seen.push_back(e);
				if (obs1Seen.size() == 1)
					wld.del(e);
				else if (obs1Seen.size() == 2)
					wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
			});
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position& p) {
				CHECK(e != bystander);
				CHECK(p.x == 11.0f);
				obs2Seen.push_back(e);
			});

			wld.copy_ext_n(proto, count, [](ecs::Entity) {});
			CHECK(obs1Seen.size() == count);
			CHECK(obs2Seen.size() == count - 1);
			CHECK_FALSE(core::has(obs2Seen, obs1Seen[0]));
			for (uint32_t i = 1; i < count; ++i)
				CHECK(core::has(obs2Seen, obs1Seen[i]));
		}
	}

	SUBCASE("Two OnAdd observers where first removes sparse component read by second") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<PositionSparse>(proto, {7.0f, 8.0f, 9.0f});

		cnt::darray<ecs::Entity> obs1Seen;
		cnt::darray<ecs::Entity> obs2Seen;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<PositionSparse>()
				.on_each([&](ecs::Entity e, const PositionSparse& p) {
					CHECK(p.x == 7.0f);
					obs1Seen.push_back(e);
					wld.del<PositionSparse>(e);
				});
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<PositionSparse>()
				.on_each([&](ecs::Entity e, const PositionSparse& p) {
					(void)p;
					obs2Seen.push_back(e);
				});

		wld.copy_ext_n(proto, 4, [](ecs::Entity) {});
		CHECK(obs1Seen.size() == 4);
		CHECK(obs2Seen.empty());
	}

	SUBCASE("Single OnAdd observer removing sparse component from sibling target skips sibling") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<PositionSparse>(proto, {4.0f, 5.0f, 6.0f});

		cnt::darray<ecs::Entity> targets;
		cnt::darray<ecs::Entity> seen;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<PositionSparse>()
				.on_each([&](ecs::Entity e, const PositionSparse& p) {
					CHECK(p.x == 4.0f);
					seen.push_back(e);
					if (seen.size() == 1) {
						// Find another live PositionSparse entity created in the same batch and strip it.
						wld.query().all<PositionSparse>().each([&](ecs::Entity other) {
							if (other != proto && other != e)
								targets.push_back(other);
						});
						if (!targets.empty())
							wld.del<PositionSparse>(targets[0]);
					}
				});

		wld.copy_ext_n(proto, 3, [](ecs::Entity) {});
		CHECK(targets.size() == 2);
		CHECK(seen.size() == 2);
		CHECK_FALSE(core::has(seen, targets[0]));
	}

	SUBCASE("Two OnSet observers on 1-row chunk write where first deletes target does not fire second on swapped row") {
		TestWorld twld;

		const auto rel = wld.add();
		wld.add(rel, ecs::Exclusive);
		wld.add(rel, ecs::DontFragment);
		const auto target = wld.add();
		const auto e0 = wld.add();
		const auto e1 = wld.add();
		wld.add<Position>(e0, {1.0f, 0.0f, 0.0f});
		wld.add<Position>(e1, {2.0f, 0.0f, 0.0f});
		// Adding a DontFragment relation only to e0 keeps e0 and e1 in the same chunk while matching only row 0.
		wld.add(e0, ecs::Pair(rel, target));

		uint32_t chunkCount = 0;
		wld.query().all<Position>().each([&](ecs::Iter& it) {
			++chunkCount;
			CHECK(it.size() == 2U);
		});
		CHECK(chunkCount == 1U);

		uint32_t obs1Hits = 0;
		cnt::darray<ecs::Entity> obs2Seen;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](ecs::Entity e, const Position&) {
			++obs1Hits;
			if (e == e0)
				wld.del(e0);
		});
		wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](ecs::Entity e, const Position&) {
			obs2Seen.push_back(e);
		});

		// Query writes only row 0 (e0) and passes a live 1-row chunk slice into on_set.
		wld.query().all<Position&>().all(ecs::Pair(rel, target)).each([&](Position& p) {
			p.x = 10.0f;
		});
		CHECK(obs1Hits == 1);
		CHECK(obs2Seen.empty());
		CHECK(wld.valid(e1));
	}

	SUBCASE("First OnAdd observer disabling one target does not suppress or leak sibling targets in second observer") {
		for (const uint32_t disableIdx: {0U, 1U}) {
			TestWorld twld;

			const auto proto = wld.add();
			wld.add<Position>(proto, {5.0f, 6.0f, 7.0f});

			cnt::darray<ecs::Entity> obs1Seen;
			cnt::darray<ecs::Entity> obs2Seen;
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position&) {
				if (obs1Seen.size() == disableIdx)
					wld.enable(e, false);
				obs1Seen.push_back(e);
			});
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position&) {
				obs2Seen.push_back(e);
			});

			wld.copy_ext_n(proto, 4, [](ecs::Entity) {});
			CHECK(obs1Seen.size() == 4);
			CHECK(obs2Seen.size() == 3);
			CHECK_FALSE(core::has(obs2Seen, obs1Seen[disableIdx]));
			for (uint32_t i = 0; i < 4; ++i) {
				if (i != disableIdx)
					CHECK(core::has(obs2Seen, obs1Seen[i]));
			}
		}
	}

	SUBCASE("First OnAdd observer deleting a target does not crash a second multi-term DirectQuery observer") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});
		wld.add<Acceleration>(proto, {4.0f, 5.0f, 6.0f});

		cnt::darray<ecs::Entity> obs1Seen;
		cnt::darray<ecs::Entity> obs2Seen;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position&) {
			obs1Seen.push_back(e);
			if (obs1Seen.size() == 1)
				wld.del(e);
		});
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<Acceleration>()
				.on_each([&](ecs::Entity e, const Position& p, const Acceleration& a) {
					CHECK(p.x == 1.0f);
					CHECK(a.x == 4.0f);
					obs2Seen.push_back(e);
				});

		wld.copy_ext_n(proto, 4, [](ecs::Entity) {});
		CHECK(obs1Seen.size() == 4);
		CHECK(obs2Seen.size() == 3);
		CHECK_FALSE(core::has(obs2Seen, obs1Seen[0]));
		for (uint32_t i = 1; i < 4; ++i)
			CHECK(core::has(obs2Seen, obs1Seen[i]));
	}
}

TEST_CASE("Observer - EntityBuilder commit_move OnDel") {
	TestWorld twld;
	const auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});
	wld.add<Acceleration>(e, {4, 5, 6});

	uint32_t delHits = 0;
	wld.observer().event(ecs::ObserverEvent::OnDel).all<Position>().all<Acceleration>().on_each([&](ecs::Iter&) {
		++delHits;
	});

	wld.build(e).del<Position>().del<Acceleration>().commit();
	CHECK(delHits == 1);
}

TEST_CASE("Observer - Negative Is observer fires on add and del") {
	TestWorld twld;
	const auto base = wld.add();
	const auto derived = wld.add();
	wld.as(derived, base);

	uint32_t lostMatchHits = 0;
	uint32_t gainedMatchHits = 0;
	// Observer matching entities NOT deriving from base:
	// Adding Pair(Is, derived) causes entity to STOP matching -> OnDel fires.
	// Removing Pair(Is, derived) causes entity to START matching -> OnAdd fires.
	wld.observer().event(ecs::ObserverEvent::OnDel).no(ecs::Pair(ecs::Is, base)).on_each([&](ecs::Iter&) {
		++lostMatchHits;
	});
	wld.observer().event(ecs::ObserverEvent::OnAdd).no(ecs::Pair(ecs::Is, base)).on_each([&](ecs::Iter&) {
		++gainedMatchHits;
	});

	const auto e = wld.add();
	wld.add(e, ecs::Pair(ecs::Is, derived));
	CHECK(lostMatchHits == 1);
	CHECK(gainedMatchHits == 0);

	wld.del(e, ecs::Pair(ecs::Is, derived));
	CHECK(lostMatchHits == 1);
	CHECK(gainedMatchHits == 1);
}

TEST_CASE("Observer - Missing callback is a no-op") {
	TestWorld twld;
	(void)wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().entity();
	const auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});
	CHECK(wld.has<Position>(e));
}

namespace {
	struct CopySparseComp {
		GAIA_STORAGE(Sparse);
		int v = 0;
	};
} // namespace

TEST_CASE("Observer - copy fragmenting sparse component triggers diff observer") {
	TestWorld twld;
	(void)wld.add<CopySparseComp>();
	uint32_t diffHits = 0;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<Position>()
			.all<CopySparseComp>()
			.on_each([&](ecs::Iter&) {
				++diffHits;
			});

	const auto prefab = wld.prefab();
	const auto inst = wld.instantiate(prefab);
	wld.add<Position>(inst, {1, 2, 3});
	wld.add<CopySparseComp>(prefab, {55});
	CHECK(diffHits == 0);

	CHECK(wld.sync(prefab) == 1);
	CHECK(diffHits == 1);
	CHECK(wld.get<CopySparseComp>(inst).v == 55);
}

TEST_CASE("Observer - world is locked during parent and add_n observers") {
	TestWorld twld;
	const auto parentA = wld.add();
	const auto parentB = wld.add();
	uint32_t addHits = 0;
	uint32_t addLocked = 0;
	uint32_t parentAddHits = 0;
	uint32_t parentAddLocked = 0;
	uint32_t parentDelHits = 0;
	uint32_t parentDelLocked = 0;

	wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Iter&) {
		++addHits;
		if (wld.locked())
			++addLocked;
	});
	wld.observer().event(ecs::ObserverEvent::OnAdd).all(ecs::Pair(ecs::Parent, parentA)).on_each([&](ecs::Iter&) {
		++parentAddHits;
		if (wld.locked())
			++parentAddLocked;
	});
	wld.observer().event(ecs::ObserverEvent::OnAdd).all(ecs::Pair(ecs::Parent, parentB)).on_each([&](ecs::Iter&) {
		++parentAddHits;
		if (wld.locked())
			++parentAddLocked;
	});
	wld.observer().event(ecs::ObserverEvent::OnDel).all(ecs::Pair(ecs::Parent, parentA)).on_each([&](ecs::Iter&) {
		++parentDelHits;
		if (wld.locked())
			++parentDelLocked;
	});

	const auto proto = wld.add();
	wld.add<Position>(proto, {1, 2, 3});
	addHits = 0;
	addLocked = 0;
	wld.add_n(proto, 2);
	CHECK(addHits == 2);
	CHECK(addLocked == 2);

	const auto child = wld.add();
	wld.parent(child, parentA);
	CHECK(parentAddHits == 1);
	CHECK(parentAddLocked == 1);
	wld.parent(child, parentB);
	CHECK(parentDelHits == 1);
	CHECK(parentDelLocked == 1);
	CHECK(parentAddHits == 2);
	CHECK(parentAddLocked == 2);
}

TEST_CASE("Observer - EntityBuilder non-fragmenting relation diff snapshot") {
	TestWorld twld;
	const auto rel = wld.add();
	wld.add(rel, ecs::Exclusive);
	wld.add(rel, ecs::DontFragment);
	const auto t1 = wld.add();
	const auto t2 = wld.add();

	uint32_t compoundAddHits = 0;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all(ecs::Pair(rel, ecs::All))
			.all<Position>()
			.on_each([&](ecs::Iter&) {
				++compoundAddHits;
			});

	const auto e = wld.add();
	wld.build(e).add(ecs::Pair(rel, t1)).add<Position>().commit();
	CHECK(compoundAddHits == 1);

	wld.build(e).add(ecs::Pair(rel, t2)).commit();
	CHECK(compoundAddHits == 2);
}

TEST_CASE("Observer - direct negative Pair(Is, Base) uses diff dispatch") {
	TestWorld twld;
	const auto base = wld.add();
	const auto derived = wld.add();
	wld.add(derived, ecs::Pair(ecs::Is, base));

	uint32_t lostHits = 0;
	uint32_t gainedHits = 0;
	wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.no(ecs::Pair(ecs::Is, base), ecs::QueryTermOptions{}.direct())
			.on_each([&](ecs::Iter&) {
				++lostHits;
			});
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.no(ecs::Pair(ecs::Is, base), ecs::QueryTermOptions{}.direct())
			.on_each([&](ecs::Iter&) {
				++gainedHits;
			});

	const auto e = wld.add();
	// Indirect inheritance via derived must NOT satisfy direct Pair(Is, base), so observer stays matching.
	wld.add(e, ecs::Pair(ecs::Is, derived));
	CHECK(lostHits == 0);
	CHECK(gainedHits == 0);

	// Direct Pair(Is, base) causes entity to leave the negative direct observer, then re-enter on del.
	wld.add(e, ecs::Pair(ecs::Is, base));
	CHECK(lostHits == 1);
	CHECK(gainedHits == 0);

	wld.del(e, ecs::Pair(ecs::Is, base));
	CHECK(lostHits == 1);
	CHECK(gainedHits == 1);
}

TEST_CASE("Observer - monitor OnDel fires before deleted entity storage pointers clear for archetype cleanup") {
	TestWorld twld;

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	ecs::Entity deletedEnt = ecs::EntityBad;
	wld.observer().monitor().all<Position>().on_each([&](ecs::Iter& it) {
		if (it.event() == ecs::ObserverEvent::OnAdd)
			++addHits;
		else if (it.event() == ecs::ObserverEvent::OnDel) {
			++delHits;
			deletedEnt = it.view<ecs::Entity>()[0];
		}
	});

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	CHECK(addHits == 1);
	CHECK(delHits == 0);

	wld.del(e);
	CHECK(delHits == 1);
	CHECK(deletedEnt == e);

	// Advance enough updates to reclaim the now-empty archetype.
	GAIA_FOR(20U) {
		wld.update();
	}
	CHECK(delHits == 1);
}

TEST_CASE("Observer - tracked index unregistration cleans direct, Is, Set, and diff maps accurately") {
	TestWorld twld;

	const auto tagA = wld.add();
	const auto tagB = wld.add();
	const auto base = wld.add();
	const auto rel = wld.add();
	const auto src = wld.add();

	uint32_t addHits = 0;
	uint32_t setHits = 0;
	uint32_t monitorHits = 0;
	uint32_t isHits = 0;
	uint32_t keepHits = 0;

	auto obsAddBuilder = wld.observer().event(ecs::ObserverEvent::OnAdd).all(tagA);
	// Switch obsAdd to monitor and back to OnDel to exercise remove_observer_indices + rebuild_indices.
	obsAddBuilder.monitor();
	obsAddBuilder.event(ecs::ObserverEvent::OnDel);
	const auto obsAdd = obsAddBuilder
													.on_each([&](ecs::Iter&) {
														++addHits;
													})
													.entity();
	const auto obsSet = wld.observer()
													.event(ecs::ObserverEvent::OnSet)
													.all<Position>()
													.on_each([&](ecs::Iter&) {
														++setHits;
													})
													.entity();
	const auto obsIs = wld.observer()
												 .event(ecs::ObserverEvent::OnAdd)
												 .is(base)
												 .on_each([&](ecs::Iter&) {
													 ++isHits;
												 })
												 .entity();
	const auto obsDiff = wld.observer()
													 .monitor()
													 .all(tagB)
													 .all(ecs::Pair(rel, ecs::All))
													 .all(tagA, ecs::QueryTermOptions{}.src(src).trav_parent())
													 .on_each([&](ecs::Iter&) {
														 ++monitorHits;
													 })
													 .entity();
	const auto obsKeep = wld.observer()
													 .event(ecs::ObserverEvent::OnAdd)
													 .all(tagA)
													 .on_each([&](ecs::Iter&) {
														 ++keepHits;
													 })
													 .entity();

	CHECK(wld.observers().has_on_set_observers());

	// Delete obsSet, obsIs, obsDiff, and obsAdd while obsKeep stays registered and firing on tagA.
	wld.del(obsSet);
	CHECK_FALSE(wld.observers().has_on_set_observers());
	wld.del(obsIs);
	wld.del(obsDiff);
	wld.del(obsAdd);

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.set<Position>(e) = {4.0f, 5.0f, 6.0f};
	wld.as(e, base);
	wld.add(e, tagA);
	wld.add(e, tagB);
	wld.add(e, ecs::Pair(rel, tagB));
	CHECK(setHits == 0U);
	CHECK(isHits == 0U);
	CHECK(monitorHits == 0U);
	CHECK(addHits == 0U);
	CHECK(keepHits == 1U);

	// Deleting the final observer on tagA clears its observed flag.
	wld.del(obsKeep);
	const auto e2 = wld.add();
	wld.add(e2, tagA);
	CHECK(keepHits == 1U);
}

TEST_CASE("Observer - batched OnSet span revalidates targets across archetypes, deletion, and prefabs") {
	TestWorld twld;

	const auto tag = wld.add();
	const auto e0 = wld.add();
	const auto e1 = wld.add();
	const auto e2 = wld.add();
	const auto eOtherArch = wld.add();
	const auto eNoTag = wld.add();
	const auto ePrefab = wld.prefab();

	wld.add<Position>(e0, {1.0f, 0.0f, 0.0f});
	wld.add(e0, tag);
	wld.add<Position>(e1, {2.0f, 0.0f, 0.0f});
	wld.add(e1, tag);
	wld.add<Position>(e2, {3.0f, 0.0f, 0.0f});
	wld.add(e2, tag);
	wld.add<Position>(eOtherArch, {3.5f, 0.0f, 0.0f});
	wld.add<Scale>(eOtherArch, {1.0f, 1.0f, 1.0f});
	wld.add(eOtherArch, tag);
	wld.add<Position>(eNoTag, {4.0f, 0.0f, 0.0f});
	wld.add<Position>(ePrefab, {5.0f, 0.0f, 0.0f});
	wld.add(ePrefab, tag);

	cnt::darray<ecs::Entity> visited;
	wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>().all(tag).on_each([&](ecs::Entity e, const Position&) {
		visited.push_back(e);
		if (e == e0)
			wld.del(e1);
	});

	wld.query().all<Position&>().each([](Position& p) {
		p.x += 1.0f;
	});
	wld.set<Position>(ePrefab) = {6.0f, 0.0f, 0.0f};

	CHECK(visited.size() == 3U);
	CHECK(core::has(visited, e0));
	CHECK_FALSE(core::has(visited, e1));
	CHECK(core::has(visited, e2));
	CHECK(core::has(visited, eOtherArch));
	CHECK_FALSE(core::has(visited, eNoTag));
	CHECK_FALSE(core::has(visited, ePrefab));
}

TEST_CASE("Observer - disabling a diff observer mid-dispatch does not poison shared matchesAfterCache") {
	TestWorld twld;

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

	uint32_t obsAHits = 0;
	uint32_t obsBHits = 0;
	uint32_t obsCAdds = 0;
	uint32_t obsCDels = 0;
	ecs::Entity obsB = ecs::EntityBad;

	// Monitor A runs first on the same mutation and disables B before B runs.
	wld.observer().monitor().all<Rotation>().no<Scale>().on_each([&](ecs::Iter&) {
		++obsAHits;
		wld.enable(obsB, false);
	});

	// Monitors B and C share the exact same query ((Rotation || Position) && !Scale).
	obsB = wld.observer()
						 .monitor()
						 .or_<Rotation>()
						 .or_<Position>()
						 .no<Scale>()
						 .on_each([&](ecs::Iter&) {
							 ++obsBHits;
						 })
						 .entity();

	wld.observer().monitor().or_<Rotation>().or_<Position>().no<Scale>().on_each([&](ecs::Iter& it) {
		if (it.event() == ecs::ObserverEvent::OnAdd)
			obsCAdds += it.size();
		else if (it.event() == ecs::ObserverEvent::OnDel)
			obsCDels += it.size();
	});

	// Adding Rotation to e keeps e matching B and C.
	// A disables B; B must not cache empty matchesAfter for unrelated monitor C.
	wld.add<Rotation>(e, {2.0f, 0.0f, 0.0f, 0.0f});

	CHECK(obsAHits == 1U);
	CHECK(obsBHits == 0U);
	CHECK(obsCAdds == 0U);
	CHECK(obsCDels == 0U);
}

TEST_CASE("Observer - monitor disabling or deleting itself on OnAdd skips its OnDel callback") {
	auto run_case = [](bool useTyped, bool deleteSelf) {
		CAPTURE(useTyped);
		CAPTURE(deleteSelf);
		TestWorld twld;

		const auto rel = wld.add();
		const auto g = wld.add();
		const auto p = wld.add();
		const auto c = wld.add();
		wld.add<Position>(p, {1.0f, 0.0f, 0.0f});
		wld.add<Position>(c, {2.0f, 0.0f, 0.0f});
		wld.add(p, ecs::Pair(rel, g));
		wld.add(c, ecs::Pair(rel, p));
		wld.add<Rotation>(g, {1.0f, 0.0f, 0.0f, 0.0f});

		uint32_t firstCalls = 0;
		uint32_t callsAfter = 0;
		bool acted = false;
		ecs::Entity mon = ecs::EntityBad;

		auto b = wld.observer()
								 .monitor()
								 .all<Position>()
								 .all(ecs::Pair(rel, ecs::Var0))
								 .all<Rotation>(ecs::QueryTermOptions{}.src(ecs::Var0))
								 .no<Scale>();
		mon = b.entity();

		auto act = [&]() {
			acted = true;
			if (deleteSelf)
				wld.del(mon);
			else
				wld.enable(mon, false);
		};

		if (useTyped) {
			b.on_each([&](const Position&) {
				if (acted) {
					++callsAfter;
					return;
				}
				++firstCalls;
				act();
			});
		} else {
			b.on_each([&](ecs::Iter& it) {
				if (acted) {
					++callsAfter;
					return;
				}
				CHECK(it.event() == ecs::ObserverEvent::OnAdd);
				++firstCalls;
				act();
			});
		}

		// Adding Rotation and Scale to p simultaneously makes c enter (OnAdd) and p leave (OnDel).
		{
			auto builder = wld.build(p);
			builder.add<Rotation>().add<Scale>();
			builder.commit();
		}

		CHECK(firstCalls == 1U);
		CHECK(callsAfter == 0U);
	};

	run_case(false, false);
	run_case(false, true);
	run_case(true, false);
	run_case(true, true);
}

namespace {
	struct ObserverBatchNonFragPayload {
		GAIA_STORAGE(DontFragment);
		int value = 0;
	};

#if GAIA_ENABLE_ADD_DEL_HOOKS
	struct ObserverBatchPairPayloadHook {
		int value = 0;
	};

	uint32_t g_observerBatchPairPayloadHookHits = 0;

	void observer_batch_pair_payload_add_hook(const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_observerBatchPairPayloadHookHits;
	}
#endif
} // namespace

TEST_CASE("Observer - copy_ext_n and add_n callback ordering and mutation safety") {
	SUBCASE("copy_ext_n CopyIter runs before OnAdd and survives observer deleting targets") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});
		const auto bystander = wld.add();
		wld.add<Position>(bystander, {99.0f, 99.0f, 99.0f});

		cnt::darray<ecs::Entity> obsSeen;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position& p) {
			CHECK(e != bystander);
			CHECK(p.x == 77.0f);
			obsSeen.push_back(e);
			if (obsSeen.size() == 1)
				wld.del(e);
			else if (obsSeen.size() == 2)
				wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
		});

		cnt::darray<ecs::Entity> cbSeen;
		wld.copy_ext_n(proto, 4, [&](ecs::CopyIter& it) {
			auto ev = it.view<ecs::Entity>();
			auto pv = it.view_mut<Position>();
			GAIA_EACH(it) {
				CHECK(ev[i] != bystander);
				pv[i].x = 77.0f;
				cbSeen.push_back(ev[i]);
			}
		});

		CHECK(cbSeen.size() == 4);
		CHECK(obsSeen.size() == 4);
		CHECK_FALSE(wld.valid(obsSeen[0]));
		CHECK(wld.valid(obsSeen[1]));
		CHECK(wld.has<Acceleration>(obsSeen[1]));
	}

	SUBCASE("copy_ext_n Entity callback mutating or deleting created entities visits all and stays safe") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {3.0f, 4.0f, 5.0f});

		cnt::darray<ecs::Entity> obsSeen;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position&) {
			obsSeen.push_back(e);
		});

		cnt::darray<ecs::Entity> cbSeen;
		wld.copy_ext_n(proto, 6, [&](ecs::Entity e) {
			cbSeen.push_back(e);
			if (cbSeen.size() == 1)
				wld.del(e);
			else if (cbSeen.size() == 2)
				wld.del<Position>(e);
			else if (cbSeen.size() == 3)
				wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
		});

		CHECK(cbSeen.size() == 6);
		CHECK(obsSeen.size() == 4);
		CHECK_FALSE(core::has(obsSeen, cbSeen[0]));
		CHECK_FALSE(core::has(obsSeen, cbSeen[1]));
		for (uint32_t i = 2; i < 6; ++i)
			CHECK(core::has(obsSeen, cbSeen[i]));
	}

	SUBCASE("add_n Entity callback mutating or deleting created entities visits all and stays safe") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {0.0f, 0.0f, 0.0f});

		cnt::darray<ecs::Entity> obsSeen;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position&) {
			obsSeen.push_back(e);
		});

		cnt::darray<ecs::Entity> cbSeen;
		wld.add_n(proto, 6, [&](ecs::Entity e) {
			cbSeen.push_back(e);
			if (cbSeen.size() == 1)
				wld.del(e);
			else if (cbSeen.size() == 2)
				wld.del<Position>(e);
			else if (cbSeen.size() == 3)
				wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
		});

		CHECK(cbSeen.size() == 6);
		CHECK(obsSeen.size() == 4);
		CHECK_FALSE(core::has(obsSeen, cbSeen[0]));
		CHECK_FALSE(core::has(obsSeen, cbSeen[1]));
		for (uint32_t i = 2; i < 6; ++i)
			CHECK(core::has(obsSeen, cbSeen[i]));
	}

	SUBCASE("copy_ext_n callback deleting entity does not crash multi-term DirectQuery observer") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});
		wld.add<Acceleration>(proto, {4.0f, 5.0f, 6.0f});

		cnt::darray<ecs::Entity> obsSeen;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<Acceleration>()
				.on_each([&](ecs::Entity e, const Position&, const Acceleration&) {
					obsSeen.push_back(e);
				});

		cnt::darray<ecs::Entity> cbSeen;
		wld.copy_ext_n(proto, 4, [&](ecs::Entity e) {
			cbSeen.push_back(e);
			if (cbSeen.size() == 1)
				wld.del(e);
		});

		CHECK(cbSeen.size() == 4);
		CHECK(obsSeen.size() == 3);
		CHECK_FALSE(core::has(obsSeen, cbSeen[0]));
		for (uint32_t i = 1; i < 4; ++i)
			CHECK(core::has(obsSeen, cbSeen[i]));
	}

	SUBCASE("copy_ext_n callback adding component matching two-term observer fires OnAdd only once") {
		TestWorld twld;

		const auto proto = wld.add();
		wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});

		uint32_t densePairHits = 0;
		uint32_t nonFragPairHits = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<Acceleration>()
				.on_each([&](ecs::Entity, const Position&, const Acceleration&) {
					++densePairHits;
				});
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<ObserverBatchNonFragPayload>()
				.on_each([&](ecs::Entity, const Position&, const ObserverBatchNonFragPayload&) {
					++nonFragPairHits;
				});

		wld.copy_ext_n(proto, 4, [&](ecs::Entity e) {
			wld.add<Acceleration>(e, {7.0f, 8.0f, 9.0f});
			wld.add<ObserverBatchNonFragPayload>(e, {42});
		});

		CHECK(densePairHits == 4U);
		CHECK(nonFragPairHits == 4U);
	}

	SUBCASE("instantiate_n callback mutation preserves OnAdd for inherited and semantic-Is observers") {
		TestWorld twld;

		const auto animal = wld.add();
		const auto accComp = wld.add<Acceleration>().entity;
		wld.add(accComp, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto wolf = wld.prefab();
		wld.add<Position>(wolf, {1.0f, 2.0f, 3.0f});
		wld.add<Acceleration>(wolf, {10.0f, 20.0f, 30.0f});
		wld.add(wolf, ecs::Pair(ecs::Is, animal));

		uint32_t inheritedHits = 0;
		uint32_t semanticIsHits = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<Acceleration>()
				.on_each([&](ecs::Entity, const Position& p, const Acceleration& a) {
					CHECK(p.x == doctest::Approx(9.0f));
					CHECK(a.x == doctest::Approx(10.0f));
					++inheritedHits;
				});
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all(ecs::Pair(ecs::Is, animal))
				.on_each([&](ecs::Entity) {
					++semanticIsHits;
				});

		wld.instantiate_n(wolf, 3, [&](ecs::Entity e) {
			wld.set<Position>(e) = {9.0f, 2.0f, 3.0f};
		});

		CHECK(inheritedHits == 3U);
		CHECK(semanticIsHits == 3U);
	}

	SUBCASE("add_n from parented source preserves OnAdd with and without callback mutation") {
		TestWorld twld;

		const auto parent = wld.add();
		const auto child = wld.add();
		wld.add<Position>(child, {1.0f, 2.0f, 3.0f});
		wld.parent(child, parent);

		uint32_t hits = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all(ecs::Pair(ecs::Parent, parent))
				.on_each([&](ecs::Entity) {
					++hits;
				});

		wld.add_n(child, 3);
		CHECK(hits == 3U);

		wld.add_n(child, 2, [&](ecs::Entity e) {
			wld.set<Position>(e) = {5.0f, 6.0f, 7.0f};
		});
		CHECK(hits == 5U);
	}

	SUBCASE("Parented non-prefab instantiate_n callback adding terms fires direct and monitor OnAdd once") {
		TestWorld twld;

		const auto scene = wld.add();
		const auto src = wld.add();
		wld.add<Position>(src, {1.0f, 2.0f, 3.0f});

		uint32_t directHits = 0;
		uint32_t monitorHits = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all(ecs::Pair(ecs::Parent, scene))
				.all<ObserverBatchNonFragPayload>()
				.on_each([&](ecs::Entity, const ObserverBatchNonFragPayload&) {
					++directHits;
				});
		wld.observer()
				.monitor()
				.all(ecs::Pair(ecs::Parent, scene))
				.all<Acceleration>()
				.on_each([&](ecs::Entity, const Acceleration&) {
					++monitorHits;
				});

		wld.instantiate_n(src, scene, 3, [&](ecs::Entity e) {
			wld.add<ObserverBatchNonFragPayload>(e, {7});
			wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
		});

		CHECK(directHits == 3U);
		CHECK(monitorHits == 3U);
	}

#if GAIA_ENABLE_ADD_DEL_HOOKS
	SUBCASE("add_n fires pair-payload add hook after callback mutation") {
		TestWorld twld;

		const auto tag = wld.add();
		const auto& payloadItem = wld.add<ObserverBatchPairPayloadHook>();
		g_observerBatchPairPayloadHookHits = 0;
		ecs::ComponentCache::hooks(payloadItem).func_add = &observer_batch_pair_payload_add_hook;

		const auto proto = wld.add();
		wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});
		wld.add(proto, ecs::Pair(tag, payloadItem.entity));
		CHECK(g_observerBatchPairPayloadHookHits == 1U);

		g_observerBatchPairPayloadHookHits = 0;
		wld.add_n(proto, 3, [&](ecs::Entity e) {
			wld.set<Position>(e) = {4.0f, 5.0f, 6.0f};
		});
		CHECK(g_observerBatchPairPayloadHookHits == 3U);
	}
#endif

	SUBCASE("Parent observer deleting first target skips dead entity in callbacks and hooks") {
		// Entity callback
		{
			TestWorld twld;
			const auto scene = wld.add();
			const auto src = wld.add();
			wld.add<Position>(src, {1.0f, 2.0f, 3.0f});

			ecs::Entity deleted = ecs::EntityBad;
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(ecs::Pair(ecs::Parent, scene)).on_each([&](ecs::Entity e) {
				if (deleted == ecs::EntityBad) {
					deleted = e;
					wld.del(e);
				}
			});

			cnt::darray<ecs::Entity> seen;
			wld.instantiate_n(src, scene, 3, [&](ecs::Entity e) {
				CHECK(wld.valid(e));
				seen.push_back(e);
			});
			CHECK(deleted != ecs::EntityBad);
			CHECK(seen.size() == 2U);
			CHECK_FALSE(core::has(seen, deleted));
		}

		// CopyIter callback
		{
			TestWorld twld;
			const auto scene = wld.add();
			const auto src = wld.add();
			wld.add<Position>(src, {1.0f, 2.0f, 3.0f});

			ecs::Entity deleted = ecs::EntityBad;
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(ecs::Pair(ecs::Parent, scene)).on_each([&](ecs::Entity e) {
				if (deleted == ecs::EntityBad) {
					deleted = e;
					wld.del(e);
				}
			});

			cnt::darray<ecs::Entity> seen;
			wld.instantiate_n(src, scene, 3, [&](ecs::CopyIter& it) {
				auto ev = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					CHECK(wld.valid(ev[i]));
					seen.push_back(ev[i]);
				}
			});
			CHECK(deleted != ecs::EntityBad);
			CHECK(seen.size() == 2U);
			CHECK_FALSE(core::has(seen, deleted));
		}

#if GAIA_ENABLE_ADD_DEL_HOOKS
		// No-op callback with pair-payload add hook
		{
			TestWorld twld;
			const auto scene = wld.add();
			const auto tag = wld.add();
			const auto& payloadItem = wld.add<ObserverBatchPairPayloadHook>();
			g_observerBatchPairPayloadHookHits = 0;
			ecs::ComponentCache::hooks(payloadItem).func_add = &observer_batch_pair_payload_add_hook;

			const auto src = wld.add();
			wld.add<Position>(src, {1.0f, 2.0f, 3.0f});
			wld.add(src, ecs::Pair(tag, payloadItem.entity));
			CHECK(g_observerBatchPairPayloadHookHits == 1U);

			ecs::Entity deleted = ecs::EntityBad;
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(ecs::Pair(ecs::Parent, scene)).on_each([&](ecs::Entity e) {
				if (deleted == ecs::EntityBad) {
					deleted = e;
					wld.del(e);
				}
			});

			g_observerBatchPairPayloadHookHits = 0;
			wld.instantiate_n(src, scene, 3);
			CHECK(deleted != ecs::EntityBad);
			CHECK(g_observerBatchPairPayloadHookHits == 2U);
		}
#endif
	}

	SUBCASE("Batch entity callback deleting a later sibling skips the deleted sibling") {
		// copy_ext_n
		{
			TestWorld twld;

			const auto proto = wld.add();
			wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});

			ecs::Entity victim = ecs::EntityBad;
			cnt::darray<ecs::Entity> seen;
			wld.copy_ext_n(proto, 4, [&](ecs::Entity e) {
				CHECK(wld.valid(e));
				seen.push_back(e);
				if (seen.size() == 1U) {
					wld.query().all<Position>().each([&](ecs::Entity cand) {
						if (victim == ecs::EntityBad && cand != proto && cand != e)
							victim = cand;
					});
					CHECK(victim != ecs::EntityBad);
					wld.del(victim);
				}
			});
			CHECK(seen.size() == 3U);
			CHECK_FALSE(core::has(seen, victim));
		}

		// add_n
		{
			TestWorld twld;

			const auto proto = wld.add();
			wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});

			ecs::Entity victim = ecs::EntityBad;
			cnt::darray<ecs::Entity> seen;
			wld.add_n(proto, 4, [&](ecs::Entity e) {
				CHECK(wld.valid(e));
				seen.push_back(e);
				if (seen.size() == 1U) {
					wld.query().all<Position>().each([&](ecs::Entity cand) {
						if (victim == ecs::EntityBad && cand != proto && cand != e)
							victim = cand;
					});
					CHECK(victim != ecs::EntityBad);
					wld.del(victim);
				}
			});
			CHECK(seen.size() == 3U);
			CHECK_FALSE(core::has(seen, victim));
		}
	}

	SUBCASE("copy_ext_n callback adding inheritable or semantic-Is term fires OnAdd only once") {
		TestWorld twld;

		const auto animal = wld.add();
		const auto accComp = wld.add<Acceleration>().entity;
		wld.add(accComp, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto proto = wld.add();
		wld.add<Position>(proto, {1.0f, 2.0f, 3.0f});

		uint32_t inheritPairHits = 0;
		uint32_t semanticIsPairHits = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<Acceleration>()
				.on_each([&](ecs::Entity, const Position&, const Acceleration&) {
					++inheritPairHits;
				});
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all(ecs::Pair(ecs::Is, animal))
				.on_each([&](ecs::Entity) {
					++semanticIsPairHits;
				});

		wld.copy_ext_n(proto, 4, [&](ecs::Entity e) {
			wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
			wld.as(e, animal);
		});

		CHECK(inheritPairHits == 4U);
		CHECK(semanticIsPairHits == 4U);
	}

	SUBCASE("add_n from parented source with callback adding DontFragment term fires OnAdd only once") {
		TestWorld twld;

		const auto parent = wld.add();
		const auto child = wld.add();
		wld.add<Position>(child, {1.0f, 2.0f, 3.0f});
		wld.parent(child, parent);

		uint32_t hits = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<ObserverBatchNonFragPayload>()
				.on_each([&](ecs::Entity, const Position&, const ObserverBatchNonFragPayload&) {
					++hits;
				});

		wld.add_n(child, 3, [&](ecs::Entity e) {
			wld.add<ObserverBatchNonFragPayload>(e, {9});
		});

		CHECK(hits == 3U);
	}
}

#if GAIA_ECS_TEST_HOOKS
TEST_CASE("Observer - DiffDispatcher::same_query_ctx matches equivalent queries and distinguishes group_dep") {
	TestWorld twld;

	const auto relA = wld.add();
	const auto relB = wld.add();
	const auto src = wld.add();

	auto q1 = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(src));
	auto q2 = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(src));
	auto qDepA = wld.query()
									 .all<Position>()
									 .all<Acceleration>(ecs::QueryTermOptions{}.src(src))
									 .group_by(relA)
									 .group_dep(relA);
	auto qDepB = wld.query()
									 .all<Position>()
									 .all<Acceleration>(ecs::QueryTermOptions{}.src(src))
									 .group_by(relA)
									 .group_dep(relB);

	const auto& ctx1 = q1.fetch().ctx();
	const auto& ctx2 = q2.fetch().ctx();
	const auto& ctxDepA = qDepA.fetch().ctx();
	const auto& ctxDepB = qDepB.fetch().ctx();

	CHECK(ecs::ObserverRegistry::test_same_query_ctx(ctx1, ctx2));
	CHECK_FALSE(ecs::ObserverRegistry::test_same_query_ctx(ctxDepA, ctxDepB));
}
#endif

namespace {
	struct RehashVictimDf {
		GAIA_STORAGE(DontFragment);
		uint32_t value = 0;
	};
} // namespace

TEST_CASE("Observer - World::del survives m_sparseComponentsByComp rehash during DontFragment OnDel") {
	TestWorld twld;

	const auto victimComp = wld.add<RehashVictimDf>().entity;
	cnt::darray<ecs::Entity> extraComps;
	extraComps.reserve(48U);
	GAIA_FOR(48U) {
		char nameBuf[32];
		std::snprintf(nameBuf, sizeof(nameBuf), "RehashDfComp_%u", i);
		ecs::ComponentDesc desc{};
		desc.name = util::str_view(nameBuf);
		desc.size = sizeof(uint32_t);
		desc.alig = alignof(uint32_t);
		desc.storageType = ecs::DataStorageType::DontFragment;
		extraComps.push_back(wld.add(desc).entity);
	}
	const auto e = wld.add();
	const auto other = wld.add();
	wld.add<RehashVictimDf>(e, {42U});

	uint32_t hits = 0;
	wld.observer().event(ecs::ObserverEvent::OnDel).all<RehashVictimDf>().on_each([&](ecs::Entity ent) {
		++hits;
		CHECK(ent == e);
		// Populate enough DontFragment stores to force m_sparseComponentsByComp to rehash
		GAIA_EACH(extraComps) {
			const uint32_t v = i + 1U;
			wld.add_raw(other, extraComps[i], &v, sizeof(v));
		}
	});

	wld.del(e, victimComp);
	CHECK(hits == 1U);
	CHECK_FALSE(wld.has<RehashVictimDf>(e));
}

namespace {
	struct DiffDirectInhBase {
		GAIA_INHERITABLE();
		int baseVal = 0;
	};

	struct DiffDirectInhDerived {
		int baseVal = 0;
		int extraVal = 0;
	};
} // namespace

TEST_CASE("Observer - diff observers stay out of direct indexes and keep IsObserved balanced") {
	SUBCASE("Monitor and direct-to-diff flips keep direct maps empty and deliver once") {
		TestWorld twld;

		const auto posId = wld.add<Position>().entity;
		const auto rotId = wld.add<Rotation>().entity;
		const auto accId = wld.add<Acceleration>().entity;
		const auto rel = wld.add();
		const auto src = wld.add();
		wld.add<Scale>(src, {1.0f, 1.0f, 1.0f});

		uint32_t monBeforeAdds = 0;
		uint32_t monAfterAdds = 0;
		uint32_t noFlipAdds = 0;
		uint32_t srcFlipAdds = 0;
		uint32_t travFlipAdds = 0;
		uint32_t wildFlipAdds = 0;

		const auto obsMonBefore =
				wld.observer()
						.monitor()
						.all<Position>()
						.all<Rotation>()
						.on_each([&](ecs::Iter& it) {
							if (it.event() == ecs::ObserverEvent::OnAdd)
								monBeforeAdds += it.size();
						})
						.entity();
		const auto obsMonAfter =
				wld.observer()
						.all<Position>()
						.all<Rotation>()
						.monitor()
						.on_each([&](ecs::Iter& it) {
							if (it.event() == ecs::ObserverEvent::OnAdd)
								monAfterAdds += it.size();
						})
						.entity();
		const auto obsNoFlip =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.no<Acceleration>()
						.on_each([&](ecs::Iter& it) {
							noFlipAdds += it.size();
						})
						.entity();
		const auto obsSrcFlip =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.all<Scale>(ecs::QueryTermOptions{}.src(src))
						.on_each([&](ecs::Iter& it) {
							srcFlipAdds += it.size();
						})
						.entity();
		const auto obsTravFlip =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.all<Scale>(ecs::QueryTermOptions{}.src(src).trav())
						.on_each([&](ecs::Iter& it) {
							travFlipAdds += it.size();
						})
						.entity();
		const auto obsWildFlip =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.all(ecs::Pair(rel, ecs::All))
						.on_each([&](ecs::Iter& it) {
							wildFlipAdds += it.size();
						})
						.entity();
		const auto obsNone =
				wld.observer().event(ecs::ObserverEvent::None).all<Something>().on_each([](ecs::Iter&) {}).entity();
		const auto someId = wld.add<Something>().entity;

		CHECK_FALSE(wld.observers().has_direct_on_add_observers());
		CHECK_FALSE(wld.observers().has_direct_observers(posId));
		CHECK_FALSE(wld.observers().has_direct_observers(rotId));
		CHECK_FALSE(wld.observers().has_direct_observers(accId));
		CHECK_FALSE(wld.observers().has_direct_observers(someId));
		CHECK(wld.observers().has_observers(posId));
		CHECK(wld.observers().has_observers(rotId));
		CHECK(wld.observers().has_observers(accId));
		CHECK_FALSE(wld.observers().has_observers(someId));

		const auto tgt = wld.add();
		const auto e = wld.add();
		wld.build(e).add<Position>().add<Rotation>().add(ecs::Pair(rel, tgt)).commit();

		CHECK(monBeforeAdds == 1U);
		CHECK(monAfterAdds == 1U);
		CHECK(noFlipAdds == 1U);
		CHECK(srcFlipAdds == 1U);
		CHECK(travFlipAdds == 1U);
		CHECK(wildFlipAdds == 1U);

		wld.del(obsMonBefore);
		wld.del(obsMonAfter);
		wld.del(obsNoFlip);
		wld.del(obsSrcFlip);
		wld.del(obsTravFlip);
		wld.del(obsWildFlip);
		wld.del(obsNone);

		CHECK_FALSE(wld.observers().has_observers(posId));
		CHECK_FALSE(wld.observers().has_observers(rotId));
		CHECK_FALSE(wld.observers().has_observers(accId));
	}

	SUBCASE("OnSet with negative term stays registered in direct Set map regardless of fluent order") {
		TestWorld twld;

		const auto posId = wld.add<Position>().entity;
		uint32_t hitsBefore = 0;
		uint32_t hitsAfter = 0;

		const auto obsBefore =
				wld.observer()
						.event(ecs::ObserverEvent::OnSet)
						.all<Position>()
						.no<Acceleration>()
						.on_each([&](ecs::Entity) {
							++hitsBefore;
						})
						.entity();
		const auto obsAfter =
				wld.observer()
						.all<Position>()
						.no<Acceleration>()
						.event(ecs::ObserverEvent::OnSet)
						.on_each([&](ecs::Entity) {
							++hitsAfter;
						})
						.entity();

		CHECK(wld.observers().has_direct_observers(posId));
		CHECK(wld.observers().has_on_set_observers(posId));

		const auto eMatch = wld.add();
		wld.add<Position>(eMatch, {1.0f, 0.0f, 0.0f});
		wld.set<Position>(eMatch) = {2.0f, 0.0f, 0.0f};
		CHECK(hitsBefore == 1U);
		CHECK(hitsAfter == 1U);

		const auto eExcluded = wld.add();
		wld.add<Position>(eExcluded, {1.0f, 0.0f, 0.0f});
		wld.add<Acceleration>(eExcluded, {1.0f, 0.0f, 0.0f});
		wld.set<Position>(eExcluded) = {3.0f, 0.0f, 0.0f};
		CHECK(hitsBefore == 1U);
		CHECK(hitsAfter == 1U);

		wld.del(obsBefore);
		wld.del(obsAfter);
		CHECK_FALSE(wld.observers().has_direct_observers(posId));
		CHECK_FALSE(wld.observers().has_on_set_observers(posId));
	}

	SUBCASE("Adding direct OnDel observer after diff-only observer marks both old and new archetypes") {
		TestWorld twld;

		const auto tagNew = wld.add();
		const auto eOld = wld.add();
		wld.add<Position>(eOld, {1.0f, 0.0f, 0.0f});

		const auto monObs =
				wld.observer().monitor().all<Position>().on_each([](ecs::Iter&) {}).entity();
		const auto posId = wld.add<Position>().entity;
		CHECK_FALSE(wld.observers().has_direct_observers(posId));
		CHECK(wld.observers().has_observers(posId));

		// Create a second archetype while only the diff observer exists.
		const auto eNew = wld.add();
		wld.add<Position>(eNew, {2.0f, 0.0f, 0.0f});
		wld.add(eNew, tagNew);

		// Now attach a direct OnDel observer and verify both old and new archetypes fire OnDel on delete.
		uint32_t delHits = 0;
		const auto delObs =
				wld.observer()
						.event(ecs::ObserverEvent::OnDel)
						.all<Position>()
						.on_each([&](ecs::Entity) {
							++delHits;
						})
						.entity();
		CHECK(wld.observers().has_direct_observers(posId));

		wld.del(eOld);
		wld.del(eNew);
		CHECK(delHits == 2U);

		wld.del(delObs);
		CHECK_FALSE(wld.observers().has_direct_observers(posId));
		CHECK(wld.observers().has_observers(posId));
		wld.del(monObs);
		CHECK_FALSE(wld.observers().has_observers(posId));
	}

	SUBCASE("Adding direct OnDel observer on inheritable base after diff-only observer keeps base counts balanced") {
		TestWorld twld;

		const auto baseId = wld.add<DiffDirectInhBase>().entity;
		const auto derivedId = wld.add<DiffDirectInhDerived>().entity;
		wld.as(derivedId, baseId);

		const auto tagNew = wld.add();
		const auto eOld = wld.add();
		wld.add<DiffDirectInhDerived>(eOld, {1, 2});

		const auto monObs =
				wld.observer().monitor().all<DiffDirectInhBase>().on_each([](ecs::Iter&) {}).entity();
		CHECK_FALSE(wld.observers().has_direct_observers(baseId));

		const auto eNew = wld.add();
		wld.add<DiffDirectInhDerived>(eNew, {3, 4});
		wld.add(eNew, tagNew);

		uint32_t delHits = 0;
		const auto delObs =
				wld.observer()
						.event(ecs::ObserverEvent::OnDel)
						.all<DiffDirectInhBase>()
						.on_each([&](ecs::Entity) {
							++delHits;
						})
						.entity();

		wld.del(eOld);
		wld.del(eNew);
		CHECK(delHits == 2U);

		wld.del(delObs);
		wld.del(monObs);
		CHECK_FALSE(wld.observers().has_direct_observers(baseId));
		CHECK_FALSE(wld.observers().has_observers(baseId));
	}

	SUBCASE("Direct and diff observers sharing a term remove cleanly in either order") {
		TestWorld twld;

		const auto posId = wld.add<Position>().entity;
		const auto direct1 = wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([](ecs::Iter&) {}).entity();
		const auto diff1 = wld.observer().monitor().all<Position>().on_each([](ecs::Iter&) {}).entity();

		CHECK(wld.observers().has_direct_observers(posId));
		CHECK(wld.observers().has_observers(posId));

		// Remove direct first, then diff.
		wld.del(direct1);
		CHECK_FALSE(wld.observers().has_direct_observers(posId));
		CHECK(wld.observers().has_observers(posId));
		wld.del(diff1);
		CHECK_FALSE(wld.observers().has_observers(posId));

		const auto direct2 = wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([](ecs::Iter&) {}).entity();
		const auto diff2 = wld.observer().monitor().all<Position>().on_each([](ecs::Iter&) {}).entity();

		// Remove diff first, then direct.
		wld.del(diff2);
		CHECK(wld.observers().has_direct_observers(posId));
		CHECK(wld.observers().has_observers(posId));
		wld.del(direct2);
		CHECK_FALSE(wld.observers().has_direct_observers(posId));
		CHECK_FALSE(wld.observers().has_observers(posId));
	}

	SUBCASE("add_n with one direct mutating observer and one monitor runs single-observer direct path safely") {
		TestWorld twld;

		(void)wld.add<RehashVictimDf>();
		const auto src = wld.add();
		wld.add<Position>(src, {1.0f, 2.0f, 3.0f});

		cnt::darr<ecs::Entity> directSeen;
		cnt::darr<ecs::Entity> monitorSeen;

		const auto obsDirect =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.on_each([&](ecs::Entity e, const Position&) {
							directSeen.push_back(e);
							wld.add<RehashVictimDf>(e, {9U});
						})
						.entity();
		const auto obsMonitor =
				wld.observer()
						.monitor()
						.all<Position>()
						.on_each([&](ecs::Iter& it) {
							if (it.event() != ecs::ObserverEvent::OnAdd)
								return;
							const auto ents = it.view<ecs::Entity>();
							GAIA_EACH(it) monitorSeen.push_back(ents[i]);
						})
						.entity();

		CHECK(wld.observers().has_direct_on_add_observers());
		CHECK_FALSE(wld.observers().has_direct_on_del_observers());

		cnt::darr<ecs::Entity> created;
		wld.add_n(src, 6U, [&](ecs::Entity e) {
			created.push_back(e);
			if (created.size() == 1U)
				wld.del(e);
			else if (created.size() == 2U)
				wld.del<Position>(e);
			else if (created.size() == 3U)
				wld.add<Acceleration>(e, {1.0f, 2.0f, 3.0f});
		});

		CHECK(created.size() == 6U);
		CHECK(directSeen.size() == 4U);
		CHECK(monitorSeen.size() == 4U);
		for (const auto e: directSeen)
			CHECK(wld.has<RehashVictimDf>(e));

		wld.del(obsDirect);
		wld.del(obsMonitor);
	}

	SUBCASE("Switching a queued direct observer to monitor during dispatch skips direct execution") {
		TestWorld twld;

		uint32_t firstHits = 0;
		uint32_t secondHits = 0;
		ecs::ObserverBuilder* pSecondBuilder = nullptr;

		const auto firstObs =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.on_each([&](ecs::Iter& it) {
							firstHits += it.size();
							if (pSecondBuilder != nullptr)
								pSecondBuilder->monitor();
						})
						.entity();
		auto secondBuilder = wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Iter& it) {
			secondHits += it.size();
		});
		pSecondBuilder = &secondBuilder;

		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 0.0f, 0.0f});

		CHECK(firstHits == 1U);
		CHECK(secondHits == 0U);

		wld.del(firstObs);
		wld.del(secondBuilder.entity());
	}

	SUBCASE("DontFragment single-entity add and del respect direct and diff OnDel observer gating") {
		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<RehashVictimDf>();

		uint32_t directDelHits = 0;
		const auto obsDirectDel =
				wld.observer()
						.event(ecs::ObserverEvent::OnDel)
						.all<RehashVictimDf>()
						.on_each([&](ecs::Iter& it) {
							directDelHits += it.size();
						})
						.entity();

		CHECK(wld.observers().has_direct_on_del_observers());
		CHECK_FALSE(wld.observers().has_diff_on_del_observers());

		const auto e0 = wld.add();
		wld.add<RehashVictimDf>(e0, {1U});
		wld.del<RehashVictimDf>(e0);
		CHECK(directDelHits == 1U);

		wld.add<RehashVictimDf>(e0, {2U});
		wld.build(e0).del<RehashVictimDf>();
		CHECK(directDelHits == 2U);

		uint32_t monitorAddHits = 0;
		uint32_t monitorDelHits = 0;
		const auto obsMonitor =
				wld.observer()
						.monitor()
						.all<RehashVictimDf>()
						.on_each([&](ecs::Iter& it) {
							if (it.event() == ecs::ObserverEvent::OnAdd)
								monitorAddHits += it.size();
							else if (it.event() == ecs::ObserverEvent::OnDel)
								monitorDelHits += it.size();
						})
						.entity();

		CHECK(wld.observers().has_diff_on_add_observers());
		CHECK(wld.observers().has_diff_on_del_observers());

		wld.add<RehashVictimDf>(e0, {3U});
		CHECK(monitorAddHits == 1U);
		wld.del<RehashVictimDf>(e0);
		CHECK(directDelHits == 3U);
		CHECK(monitorDelHits == 1U);

		wld.add<RehashVictimDf>(e0, {4U});
		CHECK(monitorAddHits == 2U);
		wld.build(e0).del<RehashVictimDf>();
		CHECK(directDelHits == 4U);
		CHECK(monitorDelHits == 2U);

		wld.del(obsDirectDel);
		wld.del(obsMonitor);
		CHECK_FALSE(wld.observers().has_diff_on_del_observers());

		// An OnAdd observer with a negated DontFragment term also requires diff dispatch on removals.
		uint32_t negatedAddHits = 0;
		const auto obsNegatedAdd =
				wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.no<RehashVictimDf>()
						.on_each([&](ecs::Iter& it) {
							negatedAddHits += it.size();
						})
						.entity();
		CHECK(wld.observers().has_diff_on_del_observers());

		const auto e1 = wld.add();
		wld.add<RehashVictimDf>(e1, {10U});
		wld.add<Position>(e1, {1.0f, 2.0f, 3.0f});
		CHECK(negatedAddHits == 0U);
		wld.del<RehashVictimDf>(e1);
		CHECK(negatedAddHits == 1U);

		wld.add<RehashVictimDf>(e1, {11U});
		CHECK(negatedAddHits == 1U);
		wld.build(e1).del<RehashVictimDf>();
		CHECK(negatedAddHits == 2U);

		wld.del(obsNegatedAdd);
		CHECK_FALSE(wld.observers().has_diff_on_del_observers());
	}
}

#endif
