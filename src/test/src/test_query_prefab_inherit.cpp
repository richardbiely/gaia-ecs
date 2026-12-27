#include "test_common.h"

#define TestWorld SparseTestWorld

struct PrefabSyncRelation {};
struct PrefabSyncPayload {
	int value;
};
struct PrefabPairOverrideRelation {};
struct PrefabPairInheritRelation {};
struct PrefabPairDontInheritRelation {};

TEST_CASE("Prefab - instantiate creates a non-prefab instance with copied data") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto prefabAnimal = wld.prefab();
	wld.as(prefabAnimal, animal);
	wld.add<Position>(prefabAnimal, {7, 0, 0});

	int positionHits = 0;
	wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Iter&) {
		++positionHits;
	});

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, ecs::Prefab));
	CHECK(wld.has_direct(instance, ecs::Pair(ecs::Is, prefabAnimal)));
	CHECK_FALSE(wld.has_direct(instance, ecs::Pair(ecs::Is, animal)));
	CHECK(wld.has(instance, ecs::Pair(ecs::Is, animal)));
	CHECK(wld.get<Position>(instance).x == 7.0f);
	CHECK(positionHits == 1);

	auto qDefault = wld.query().is(prefabAnimal);
	CHECK(qDefault.count() == 1);
	expect_exact_entities(qDefault, {instance});

	auto qPrefab = wld.query().is(prefabAnimal).match_prefab();
	CHECK(qPrefab.count() == 2);
	expect_exact_entities(qPrefab, {prefabAnimal, instance});
}

TEST_CASE("Prefab - instantiate does not copy the prefab name") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	wld.name(prefabAnimal, "prefab_animal");

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK(!wld.name(prefabAnimal).empty());
	CHECK(wld.name(prefabAnimal) == "prefab_animal");
	CHECK(wld.name(instance).empty());
}

TEST_CASE("Prefab - instantiate respects DontInherit policy") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {7, 0, 0});
	wld.add<Scale>(prefabAnimal, {3, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has<Position>(instance));
	CHECK(wld.has<Scale>(instance));
	CHECK(wld.get<Scale>(instance).x == 3.0f);
	CHECK(wld.has_direct(instance, ecs::Pair(ecs::Is, prefabAnimal)));
}

TEST_CASE("Prefab - explicit Override policy still copies data") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {9, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Override));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK(wld.has<Position>(instance));
	CHECK(wld.get<Position>(instance).x == 9.0f);
}

TEST_CASE("Prefab - explicit Override policy copies sparse data") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<PositionSparse>().entity;
	wld.add<PositionSparse>(prefabAnimal, {9, 1, 2});

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK(wld.has_direct(instance, position));
	const auto pos = wld.get<PositionSparse>(instance);
	CHECK(pos.x == doctest::Approx(9.0f));
	CHECK(pos.y == doctest::Approx(1.0f));
	CHECK(pos.z == doctest::Approx(2.0f));

	const auto prefabPos = wld.get<PositionSparse>(prefabAnimal);
	CHECK(prefabPos.x == doctest::Approx(9.0f));
	CHECK(prefabPos.y == doctest::Approx(1.0f));
	CHECK(prefabPos.z == doctest::Approx(2.0f));
}

TEST_CASE("Prefab - exact pair instantiation policies") {
	using OverridePairType = ecs::pair<PrefabPairOverrideRelation, PrefabSyncPayload>;
	using InheritPairType = ecs::pair<PrefabPairInheritRelation, PrefabSyncPayload>;
	using DontInheritPairType = ecs::pair<PrefabPairDontInheritRelation, PrefabSyncPayload>;

	TestWorld twld;
	const auto overrideRelation = wld.add<PrefabPairOverrideRelation>().entity;
	const auto inheritRelation = wld.add<PrefabPairInheritRelation>().entity;
	const auto dontInheritRelation = wld.add<PrefabPairDontInheritRelation>().entity;
	const auto payload = wld.add<PrefabSyncPayload>().entity;
	const auto overridePair = ecs::Pair(overrideRelation, payload);
	const auto inheritPair = ecs::Pair(inheritRelation, payload);
	const auto dontInheritPair = ecs::Pair(dontInheritRelation, payload);

	const auto prefab = wld.prefab();
	wld.add<OverridePairType>(prefab, {11});
	wld.add<InheritPairType>(prefab, {22});
	wld.add<DontInheritPairType>(prefab, {33});
	wld.add(inheritPair, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add(dontInheritPair, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));

	const auto instance = wld.instantiate(prefab);
	CHECK(wld.has_direct(instance, overridePair));
	CHECK(wld.has(instance, overridePair));
	CHECK(wld.get<OverridePairType>(instance).value == 11);
	CHECK_FALSE(wld.has_direct(instance, inheritPair));
	CHECK(wld.has(instance, inheritPair));
	CHECK(wld.get<InheritPairType>(instance).value == 22);
	CHECK_FALSE(wld.has_direct(instance, dontInheritPair));
	CHECK_FALSE(wld.has(instance, dontInheritPair));
}

TEST_CASE("Prefab - Inherit policy before local override") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, position));
	CHECK(wld.has<Position>(instance));
	CHECK(wld.get<Position>(instance).x == 5.0f);

	wld.add<Position>(instance, {8, 0, 0});
	CHECK(wld.has_direct(instance, position));
	CHECK(wld.get<Position>(instance).x == 8.0f);
}

TEST_CASE("Prefab - inherited query survives empty before iteration") {
	TestWorld twld;

	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {1, 2, 3});

	static constexpr uint32_t InstanceCnt = 128;
	wld.instantiate_n(prefab, InstanceCnt);

	auto q = wld.query().all<Position>().is(prefab);
	CHECK_FALSE(q.empty());

	uint32_t cntEach = 0;
	uint64_t sumEach = 0;
	q.each([&](const Position& p) {
		sumEach += (uint64_t)(p.x + p.y + p.z);
		++cntEach;
	});
	CHECK(cntEach == InstanceCnt);
	CHECK(sumEach == 6ULL * InstanceCnt);
}

TEST_CASE("Prefab - explicit override and inherited ownership") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);
	uint32_t observerHits = 0;
	float observedValue = 0.0f;
	auto observer = wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity entity) {
		++observerHits;
		observedValue = wld.get<Position>(entity).x;
	});
	(void)observer;

	CHECK_FALSE(wld.has_direct(instance, position));
	CHECK(wld.override<Position>(instance));
	CHECK(wld.has_direct(instance, position));
	CHECK(wld.get<Position>(instance).x == doctest::Approx(5.0f));
	CHECK(observerHits == 1);
	CHECK(observedValue == doctest::Approx(5.0f));
	CHECK_FALSE(wld.override<Position>(instance));
	CHECK(wld.get<Position>(prefabAnimal).x == doctest::Approx(5.0f));
}

TEST_CASE("Prefab - direct and inherited reads use the owner's column") {
	TestWorld twld;

	// Register Position last so it does not sit in the first column of the archetypes below.
	(void)wld.add<Acceleration>();
	(void)wld.add<Rotation>();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto prefab = wld.prefab();
	wld.add<Acceleration>(prefab, {7, 7, 7});
	wld.add<Rotation>(prefab, {9, 9, 9, 9});
	wld.add<Position>(prefab, {3, 4, 5});

	// The instance copies Acceleration and Rotation and reads Position from the prefab.
	const auto instance = wld.instantiate(prefab);

	const auto direct = wld.add();
	wld.add<Rotation>(direct, {2, 2, 2, 2});
	wld.add<Position>(direct, {6, 7, 8});

	const auto check_reads = [&](ecs::Entity entity, const Position& expected) {
		const auto& typed = wld.get<Position>(entity);
		CHECK(typed.x == doctest::Approx(expected.x));
		CHECK(typed.y == doctest::Approx(expected.y));
		CHECK(typed.z == doctest::Approx(expected.z));

		const auto& byId = wld.get<Position>(entity, position);
		CHECK(byId.x == doctest::Approx(expected.x));
		CHECK(byId.y == doctest::Approx(expected.y));
		CHECK(byId.z == doctest::Approx(expected.z));

		const auto raw = wld.get_raw(entity, position);
		CHECK(raw.valid());
		CHECK(raw.size == sizeof(Position));
		if (!raw.valid())
			return;
		Position rawValue{};
		memcpy(&rawValue, raw.data, sizeof(Position));
		CHECK(rawValue.x == doctest::Approx(expected.x));
		CHECK(rawValue.y == doctest::Approx(expected.y));
		CHECK(rawValue.z == doctest::Approx(expected.z));
	};

	// Column indices differ, so reusing one entity's index on another entity's chunk would read the wrong data.
	const auto directIdx = wld.fetch(direct).pChunk->comp_idx(position);
	const auto prefabIdx = wld.fetch(prefab).pChunk->comp_idx(position);
	CHECK(directIdx > 0);
	CHECK(prefabIdx > 0);
	CHECK(directIdx != prefabIdx);

	CHECK(wld.has_direct(direct, position));
	check_reads(direct, {6, 7, 8});

	CHECK_FALSE(wld.has_direct(instance, position));
	check_reads(instance, {3, 4, 5});
	CHECK(wld.get_raw(instance, position).data == wld.get_raw(prefab, position).data);

	// Neighbouring columns still resolve to their own data.
	CHECK(wld.get<Rotation>(direct).x == doctest::Approx(2.0f));
	CHECK(wld.get<Rotation>(instance).x == doctest::Approx(9.0f));
	CHECK(wld.get<Acceleration>(instance).x == doctest::Approx(7.0f));
}

TEST_CASE("Is inheritance - explicit pair override copies payload") {
	using PairType = ecs::pair<PrefabSyncRelation, PrefabSyncPayload>;

	TestWorld twld;
	const auto relation = wld.add<PrefabSyncRelation>().entity;
	const auto payload = wld.add<PrefabSyncPayload>().entity;
	const auto pair = ecs::Pair(relation, payload);
	const auto base = wld.add();
	const auto derived = wld.add();
	wld.add<PairType>(base, {42});
	wld.add(pair, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.as(derived, base);

	CHECK_FALSE(wld.has_direct(derived, pair));
	CHECK(wld.has(derived, pair));
	CHECK(wld.get<PairType>(derived).value == 42);

	uint32_t observerHits = 0;
	int observedValue = 0;
	auto observer = wld.observer().event(ecs::ObserverEvent::OnAdd).all<PairType>().on_each([&](ecs::Entity entity) {
		++observerHits;
		observedValue = wld.get<PairType>(entity).value;
	});
	(void)observer;

	CHECK(wld.override(derived, pair));
	CHECK(wld.has_direct(derived, pair));
	CHECK(wld.get<PairType>(derived).value == 42);
	CHECK(observerHits == 1);
	CHECK(observedValue == 42);
	CHECK_FALSE(wld.override(derived, pair));
}

TEST_CASE("Prefab - explicit override and inherited tags") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto tag = wld.add();
	wld.add(prefabAnimal, tag);
	wld.add(tag, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, tag));
	CHECK(wld.has(instance, tag));
	CHECK(wld.override(instance, tag));
	CHECK(wld.has_direct(instance, tag));
	CHECK_FALSE(wld.override(instance, tag));
}

TEST_CASE("Is inheritance - explicit override and inherited ownership") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto rabbit = wld.add();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(animal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.as(rabbit, animal);

	CHECK_FALSE(wld.has_direct(rabbit, position));
	CHECK(wld.has<Position>(rabbit));
	CHECK(wld.get<Position>(rabbit).x == doctest::Approx(5.0f));
	CHECK(wld.override<Position>(rabbit));
	CHECK(wld.has_direct(rabbit, position));
	CHECK(wld.get<Position>(rabbit).x == doctest::Approx(5.0f));
	CHECK_FALSE(wld.override<Position>(rabbit));
	CHECK(wld.get<Position>(animal).x == doctest::Approx(5.0f));
}

TEST_CASE("Is inheritance - explicit override and inherited tags") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto rabbit = wld.add();
	const auto tag = wld.add();
	wld.add(animal, tag);
	wld.add(tag, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.as(rabbit, animal);

	CHECK_FALSE(wld.has_direct(rabbit, tag));
	CHECK(wld.has(rabbit, tag));
	CHECK(wld.override(rabbit, tag));
	CHECK(wld.has_direct(rabbit, tag));
	CHECK_FALSE(wld.override(rabbit, tag));
}

TEST_CASE("Prefab - inherited component query writes local overrides") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	auto qRead = wld.query().all<Position>();
	CHECK(qRead.count() == 1);
	expect_exact_entities(qRead, {instance});

	float xRead = 0.0f;
	qRead.each([&](const Position& pos) {
		xRead += pos.x;
	});
	CHECK(xRead == doctest::Approx(5.0f));

	auto qWrite = wld.query().all<Position&>();
	qWrite.each([&](Position& pos) {
		pos.x += 3.0f;
	});

	CHECK(wld.has_direct(instance, position));
	CHECK(wld.get<Position>(instance).x == doctest::Approx(8.0f));
	CHECK(wld.get<Position>(prefabAnimal).x == doctest::Approx(5.0f));
}

TEST_CASE("Is inheritance - inherited component queries see derived entities and create local overrides on write") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto rabbit = wld.add();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(animal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.as(rabbit, animal);

	auto qRead = wld.query().all<Position>();
	CHECK(qRead.count() == 2);
	expect_exact_entities(qRead, {animal, rabbit});

	float xRead = 0.0f;
	qRead.each([&](const Position& pos) {
		xRead += pos.x;
	});
	CHECK(xRead == doctest::Approx(10.0f));

	auto qWrite = wld.query().all<Position&>();
	qWrite.each([&](Position& pos) {
		pos.x += 3.0f;
	});

	CHECK(wld.has_direct(rabbit, position));
	CHECK(wld.get<Position>(animal).x == doctest::Approx(8.0f));
	CHECK(wld.get<Position>(rabbit).x == doctest::Approx(11.0f));
}

TEST_CASE("Is inheritance - explicit override and query membership") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto rabbit = wld.add();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(animal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.as(rabbit, animal);

	auto q = wld.query().all<Position>();
	CHECK(q.count() == 2);
	expect_exact_entities(q, {animal, rabbit});

	CHECK(wld.override<Position>(rabbit));
	CHECK(q.count() == 2);
	expect_exact_entities(q, {animal, rabbit});
}

TEST_CASE("Prefab - inherited sparse component query writes local overrides") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<PositionSparse>().entity;
	wld.add<PositionSparse>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	auto qRead = wld.query().all<PositionSparse>();
	CHECK(qRead.count() == 1);
	expect_exact_entities(qRead, {instance});

	float xRead = 0.0f;
	qRead.each([&](const PositionSparse& pos) {
		xRead += pos.x;
	});
	CHECK(xRead == doctest::Approx(5.0f));

	auto qWrite = wld.query().all<PositionSparse&>();
	qWrite.each([&](PositionSparse& pos) {
		pos.x += 3.0f;
	});

	CHECK(wld.has_direct(instance, position));
	CHECK(wld.get<PositionSparse>(instance).x == doctest::Approx(8.0f));
	CHECK(wld.get<PositionSparse>(prefabAnimal).x == doctest::Approx(5.0f));
}

TEST_CASE("Prefab - inherited writable query over a stable snapshot") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instanceA = wld.instantiate(prefabAnimal);
	const auto instanceB = wld.instantiate(prefabAnimal);

	uint32_t hits = 0;
	auto qWrite = wld.query().all<Position&>();
	qWrite.each([&](Position& pos) {
		++hits;
		pos.x += 2.0f;
	});

	CHECK(hits == 2);
	CHECK(wld.has_direct(instanceA, position));
	CHECK(wld.has_direct(instanceB, position));
	CHECK(wld.get<Position>(instanceA).x == doctest::Approx(7.0f));
	CHECK(wld.get<Position>(instanceB).x == doctest::Approx(7.0f));
	CHECK(wld.get<Position>(prefabAnimal).x == doctest::Approx(5.0f));
}

TEST_CASE("Prefab - inherited Iter query writes local overrides") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instanceA = wld.instantiate(prefabAnimal);
	const auto instanceB = wld.instantiate(prefabAnimal);

	auto qRead = wld.query().all<Position>();
	float xRead = 0.0f;
	uint32_t rowsRead = 0;
	qRead.each([&](ecs::Iter& it) {
		auto posView = it.view_any<Position>(0);
		GAIA_EACH(it) {
			xRead += posView[i].x;
			++rowsRead;
		}
	});
	CHECK(rowsRead == 2);
	CHECK(xRead == doctest::Approx(10.0f));

	auto qWrite = wld.query().all<Position&>();
	qWrite.each([&](ecs::Iter& it) {
		auto posView = it.view_any_mut<Position>(0);
		GAIA_EACH(it) {
			posView[i].x += 4.0f;
		}
	});

	CHECK(wld.has_direct(instanceA, position));
	CHECK(wld.has_direct(instanceB, position));
	CHECK(wld.get<Position>(instanceA).x == doctest::Approx(9.0f));
	CHECK(wld.get<Position>(instanceB).x == doctest::Approx(9.0f));
	CHECK(wld.get<Position>(prefabAnimal).x == doctest::Approx(5.0f));
}

TEST_CASE("Prefab - inherited Iter query swaps inherited payload across archetypes") {
	TestWorld twld;

	const auto prefabA = wld.prefab();
	const auto prefabB = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabA, {5, 1, 0});
	wld.add<Position>(prefabB, {9, 2, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instanceA = wld.instantiate(prefabA);
	const auto instanceB = wld.instantiate(prefabB);

	uint32_t batchCnt = 0;
	uint32_t rowCnt = 0;
	float sumX = 0.0f;
	float sumY = 0.0f;
	cnt::darray<int32_t> firstXs;
	auto q = wld.query().all<Position>();
	q.each([&](ecs::Iter& it) {
		auto posView = it.view_any<Position>(0);
		CHECK(posView.data() == nullptr);
		CHECK(it.size() == 1);
		++batchCnt;
		firstXs.push_back((int32_t)posView[0].x);
		GAIA_EACH(it) {
			++rowCnt;
			sumX += posView[i].x;
			sumY += posView[i].y;
		}
	});

	CHECK(batchCnt == 2);
	CHECK(rowCnt == 2);
	CHECK(sumX == doctest::Approx(14.0f));
	CHECK(sumY == doctest::Approx(3.0f));
	CHECK(core::has(firstXs, (int32_t)5));
	CHECK(core::has(firstXs, (int32_t)9));
	CHECK(wld.has(instanceA));
	CHECK(wld.has(instanceB));
}

TEST_CASE("Prefab - inherited Iter SoA query writes local overrides") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<PositionSoA>().entity;
	wld.add<PositionSoA>(prefabAnimal, {5, 6, 7});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	auto qRead = wld.query().all<PositionSoA>();
	float xRead = 0.0f;
	float yRead = 0.0f;
	qRead.each([&](ecs::Iter& it) {
		auto posView = it.view_any<PositionSoA>(0);
		auto xs = posView.template get<0>();
		auto ys = posView.template get<1>();
		GAIA_EACH(it) {
			xRead += xs[i];
			yRead += ys[i];
		}
	});
	CHECK(xRead == doctest::Approx(5.0f));
	CHECK(yRead == doctest::Approx(6.0f));

	auto qWrite = wld.query().all<PositionSoA&>();
	qWrite.each([&](ecs::Iter& it) {
		auto posView = it.view_any_mut<PositionSoA>(0);
		auto xs = posView.template set<0>();
		auto ys = posView.template set<1>();
		GAIA_EACH(it) {
			xs[i] = xs[i] + 3.0f;
			ys[i] = ys[i] + 4.0f;
		}
	});

	CHECK(wld.has_direct(instance, position));
	const auto pos = wld.get<PositionSoA>(instance);
	CHECK(pos.x == doctest::Approx(8.0f));
	CHECK(pos.y == doctest::Approx(10.0f));
	CHECK(pos.z == doctest::Approx(7.0f));

	const auto prefabPos = wld.get<PositionSoA>(prefabAnimal);
	CHECK(prefabPos.x == doctest::Approx(5.0f));
	CHECK(prefabPos.y == doctest::Approx(6.0f));
	CHECK(prefabPos.z == doctest::Approx(7.0f));
}

TEST_CASE("Prefab - explicit override and inherited SoA components") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<PositionSoA>().entity;
	wld.add<PositionSoA>(prefabAnimal, {5, 6, 7});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, position));
	CHECK(wld.override<PositionSoA>(instance));
	CHECK(wld.has_direct(instance, position));

	const auto pos = wld.get<PositionSoA>(instance);
	CHECK(pos.x == doctest::Approx(5.0f));
	CHECK(pos.y == doctest::Approx(6.0f));
	CHECK(pos.z == doctest::Approx(7.0f));
	CHECK_FALSE(wld.override<PositionSoA>(instance));
}

TEST_CASE("Prefab - explicit override and inherited sparse components") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<PositionSparse>().entity;
	wld.add<PositionSparse>(prefabAnimal, {5, 6, 7});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, position));
	CHECK(wld.override<PositionSparse>(instance));
	CHECK(wld.has_direct(instance, position));

	const auto pos = wld.get<PositionSparse>(instance);
	CHECK(pos.x == doctest::Approx(5.0f));
	CHECK(pos.y == doctest::Approx(6.0f));
	CHECK(pos.z == doctest::Approx(7.0f));
	CHECK_FALSE(wld.override<PositionSparse>(instance));
}

TEST_CASE("Prefab - explicit override by id and inherited runtime sparse components") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Sparse_Prefab_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeComp.entity, ecs::DontFragment);
	wld.add(prefabAnimal, runtimeComp.entity, Position{2, 3, 4});
	wld.add(runtimeComp.entity, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, runtimeComp.entity));
	CHECK(wld.has(instance, runtimeComp.entity));
	CHECK(wld.override(instance, runtimeComp.entity));
	CHECK(wld.has_direct(instance, runtimeComp.entity));
	CHECK_FALSE(wld.override(instance, runtimeComp.entity));

	const auto& pos = wld.get<Position>(instance, runtimeComp.entity);
	CHECK(pos.x == doctest::Approx(2.0f));
	CHECK(pos.y == doctest::Approx(3.0f));
	CHECK(pos.z == doctest::Approx(4.0f));
}

TEST_CASE("Prefab - inherited runtime sparse component set by id writes local override") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Sparse_Prefab_Position_Query", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeComp.entity, ecs::DontFragment);
	wld.add(prefabAnimal, runtimeComp.entity, Position{2, 3, 4});
	wld.add(runtimeComp.entity, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);

	CHECK_FALSE(wld.has_direct(instance, runtimeComp.entity));
	CHECK(wld.has(instance, runtimeComp.entity));

	{
		auto pos = wld.set<Position>(instance, runtimeComp.entity);
		pos = {7, 10, 4};
	}

	CHECK(wld.has_direct(instance, runtimeComp.entity));

	const auto& pos = wld.get<Position>(instance, runtimeComp.entity);
	CHECK(pos.x == doctest::Approx(7.0f));
	CHECK(pos.y == doctest::Approx(10.0f));
	CHECK(pos.z == doctest::Approx(4.0f));

	const auto& prefabPos = wld.get<Position>(prefabAnimal, runtimeComp.entity);
	CHECK(prefabPos.x == doctest::Approx(2.0f));
	CHECK(prefabPos.y == doctest::Approx(3.0f));
	CHECK(prefabPos.z == doctest::Approx(4.0f));
}

TEST_CASE("Prefab - instantiate recurses Parent-owned prefab children") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.parent(leafPrefab, childPrefab);

	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add<Position>(leafPrefab, {3, 0, 0});

	const auto rootInstance = wld.instantiate(rootPrefab);

	auto q = wld.query().all<Position>().match_prefab();
	cnt::darray<ecs::Entity> entities;
	q.arr(entities);

	ecs::Entity childInstance = ecs::EntityBad;
	ecs::Entity leafInstance = ecs::EntityBad;
	for (const auto entity: entities) {
		if (entity == rootPrefab || entity == childPrefab || entity == leafPrefab || entity == rootInstance)
			continue;
		if (wld.has_direct(entity, ecs::Pair(ecs::Is, childPrefab)))
			childInstance = entity;
		else if (wld.has_direct(entity, ecs::Pair(ecs::Is, leafPrefab)))
			leafInstance = entity;
	}

	CHECK(childInstance != ecs::EntityBad);
	CHECK(leafInstance != ecs::EntityBad);

	CHECK(wld.has_direct(rootInstance, ecs::Pair(ecs::Is, rootPrefab)));
	CHECK(wld.has_direct(childInstance, ecs::Pair(ecs::Is, childPrefab)));
	CHECK(wld.has_direct(leafInstance, ecs::Pair(ecs::Is, leafPrefab)));

	CHECK(wld.has(childInstance, ecs::Pair(ecs::Parent, rootInstance)));
	CHECK(wld.has(leafInstance, ecs::Pair(ecs::Parent, childInstance)));

	CHECK_FALSE(wld.has_direct(rootInstance, ecs::Prefab));
	CHECK_FALSE(wld.has_direct(childInstance, ecs::Prefab));
	CHECK_FALSE(wld.has_direct(leafInstance, ecs::Prefab));

	CHECK(wld.get<Position>(rootInstance).x == 1.0f);
	CHECK(wld.get<Position>(childInstance).x == 2.0f);
	CHECK(wld.get<Position>(leafInstance).x == 3.0f);
}

TEST_CASE("Prefab - instantiate recurses ChildOf-owned prefab children") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.child(leafPrefab, childPrefab);

	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add<Position>(leafPrefab, {3, 0, 0});

	const auto rootInstance = wld.instantiate(rootPrefab);
	const auto childInstance = wld.find_prefab_instance(rootInstance, childPrefab);
	const auto leafInstance = wld.find_prefab_instance(rootInstance, leafPrefab);

	CHECK(childInstance != ecs::EntityBad);
	CHECK(leafInstance != ecs::EntityBad);
	if (childInstance != ecs::EntityBad && leafInstance != ecs::EntityBad) {
		CHECK(wld.has(childInstance, ecs::Pair(ecs::ChildOf, rootInstance)));
		CHECK(wld.has(leafInstance, ecs::Pair(ecs::ChildOf, childInstance)));
		CHECK_FALSE(wld.has(childInstance, ecs::Pair(ecs::ChildOf, rootPrefab)));
		CHECK_FALSE(wld.has(leafInstance, ecs::Pair(ecs::ChildOf, childPrefab)));
		CHECK(wld.get<Position>(childInstance).x == doctest::Approx(2.0f));
		CHECK(wld.get<Position>(leafInstance).x == doctest::Approx(3.0f));
	}

	cnt::darray<ecs::Entity> roots;
	wld.instantiate_n(rootPrefab, 2, [&](ecs::Entity instance) {
		roots.push_back(instance);
	});

	CHECK(roots.size() == 2);
	for (const auto instance: roots) {
		const auto child = wld.find_prefab_instance(instance, childPrefab);
		const auto leaf = wld.find_prefab_instance(instance, leafPrefab);
		CHECK(child != ecs::EntityBad);
		CHECK(leaf != ecs::EntityBad);
		if (child == ecs::EntityBad || leaf == ecs::EntityBad)
			continue;

		CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, instance)));
		CHECK(wld.has(leaf, ecs::Pair(ecs::ChildOf, child)));
		CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));
		CHECK(wld.get<Position>(leaf).x == doctest::Approx(3.0f));
	}
}

TEST_CASE("Prefab - instantiate can parent the spawned subtree under an existing entity") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.parent(leafPrefab, childPrefab);

	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add<Position>(leafPrefab, {3, 0, 0});

	const auto rootInstance = wld.instantiate(rootPrefab, scene);

	auto q = wld.query().all<Position>().match_prefab();
	cnt::darray<ecs::Entity> entities;
	q.arr(entities);

	ecs::Entity childInstance = ecs::EntityBad;
	ecs::Entity leafInstance = ecs::EntityBad;
	for (const auto entity: entities) {
		if (entity == rootPrefab || entity == childPrefab || entity == leafPrefab || entity == rootInstance)
			continue;
		if (wld.has_direct(entity, ecs::Pair(ecs::Is, childPrefab)))
			childInstance = entity;
		else if (wld.has_direct(entity, ecs::Pair(ecs::Is, leafPrefab)))
			leafInstance = entity;
	}

	CHECK(rootInstance != ecs::EntityBad);
	CHECK(childInstance != ecs::EntityBad);
	CHECK(leafInstance != ecs::EntityBad);

	CHECK(wld.has(rootInstance, ecs::Pair(ecs::Parent, scene)));
	CHECK(wld.has(childInstance, ecs::Pair(ecs::Parent, rootInstance)));
	CHECK(wld.has(leafInstance, ecs::Pair(ecs::Parent, childInstance)));
}

TEST_CASE("Instantiate - non-prefab parented fallback as copy plus parent") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto animal = wld.add();
	wld.name(animal, "animal");
	wld.add<Position>(animal, {4, 5, 6});

	const auto instance = wld.instantiate(animal, scene);

	CHECK(instance != animal);
	CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
	CHECK_FALSE(wld.has_direct(instance, ecs::Prefab));
	CHECK_FALSE(wld.has_direct(instance, ecs::Pair(ecs::Is, animal)));
	CHECK(wld.name(instance).empty());
	CHECK(wld.get<Position>(instance).x == doctest::Approx(4.0f));
	CHECK(wld.get<Position>(instance).y == doctest::Approx(5.0f));
	CHECK(wld.get<Position>(instance).z == doctest::Approx(6.0f));
}

TEST_CASE("Prefab - instantiate_n spawns multiple prefab instances") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	wld.add<Position>(prefabAnimal, {1, 2, 3});

	cnt::darray<ecs::Entity> roots;
	wld.instantiate_n(prefabAnimal, 4, [&](ecs::Entity instance) {
		roots.push_back(instance);
	});

	CHECK(roots.size() == 4);
	for (const auto instance: roots) {
		CHECK_FALSE(wld.has_direct(instance, ecs::Prefab));
		CHECK(wld.has_direct(instance, ecs::Pair(ecs::Is, prefabAnimal)));
		CHECK(wld.get<Position>(instance).x == doctest::Approx(1.0f));
		CHECK(wld.get<Position>(instance).y == doctest::Approx(2.0f));
		CHECK(wld.get<Position>(instance).z == doctest::Approx(3.0f));
	}
}

TEST_CASE("Prefab - instantiate_n does not copy prefab names") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	wld.name(prefabAnimal, "prefab_animal_bulk");

	cnt::darray<ecs::Entity> roots;
	wld.instantiate_n(prefabAnimal, 5, [&](ecs::Entity instance) {
		roots.push_back(instance);
	});

	CHECK(roots.size() == 5);
	CHECK(!wld.name(prefabAnimal).empty());
	CHECK(wld.name(prefabAnimal) == "prefab_animal_bulk");
	for (const auto instance: roots)
		CHECK(wld.name(instance).empty());
}

TEST_CASE("Instantiate_n - non-prefab parented fallback with CopyIter callbacks") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto animal = wld.add();
	wld.add<Position>(animal, {1, 2, 3});

	uint32_t hits = 0;
	uint32_t seen = 0;
	cnt::darray<ecs::Entity> roots;
	roots.reserve(6);
	wld.instantiate_n(animal, scene, 6, [&](ecs::CopyIter& it) {
		++hits;
		seen += it.size();

		auto entityView = it.view<ecs::Entity>();
		auto posView = it.view<Position>();
		GAIA_EACH(it) {
			roots.push_back(entityView[i]);
			CHECK(wld.has(entityView[i], ecs::Pair(ecs::Parent, scene)));
			CHECK(posView[i].x == doctest::Approx(1.0f));
			CHECK(posView[i].y == doctest::Approx(2.0f));
			CHECK(posView[i].z == doctest::Approx(3.0f));
		}
	});

	CHECK(hits >= 1);
	CHECK(seen == 6);
	CHECK(roots.size() == 6);
	for (const auto instance: roots) {
		CHECK_FALSE(wld.has_direct(instance, ecs::Prefab));
		CHECK_FALSE(wld.has_direct(instance, ecs::Pair(ecs::Is, animal)));
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
	}
}

TEST_CASE("Instantiate_n - non-prefab parented fallback with entity callbacks after parenting") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto animal = wld.add();
	wld.add<Position>(animal, {7, 8, 9});

	uint32_t seen = 0;
	cnt::darray<ecs::Entity> roots;
	roots.reserve(5);
	wld.instantiate_n(animal, scene, 5, [&](ecs::Entity instance) {
		++seen;
		roots.push_back(instance);
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
		const auto& pos = wld.get<Position>(instance);
		CHECK(pos.x == doctest::Approx(7.0f));
		CHECK(pos.y == doctest::Approx(8.0f));
		CHECK(pos.z == doctest::Approx(9.0f));
	});

	CHECK(seen == 5);
	CHECK(roots.size() == 5);
	for (const auto instance: roots)
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
}

TEST_CASE("Instantiate_n - non-prefab parented fallback copies non-fragmenting relation pairs") {
	TestWorld twld;

	const auto relation = wld.add();
	wld.add(relation, ecs::Exclusive);
	wld.add(relation, ecs::DontFragment);
	const auto target = wld.add();
	const auto scene = wld.add();
	const auto animal = wld.add();
	wld.add<Position>(animal, {7, 8, 9});
	wld.add(animal, ecs::Pair(relation, target));

	uint32_t seen = 0;
	wld.instantiate_n(animal, scene, 5, [&](ecs::Entity instance) {
		++seen;
		CHECK(wld.has(instance, ecs::Pair(relation, target)));
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
		const auto& pos = wld.get<Position>(instance);
		CHECK(pos.x == doctest::Approx(7.0f));
		CHECK(pos.y == doctest::Approx(8.0f));
		CHECK(pos.z == doctest::Approx(9.0f));
	});

	CHECK(seen == 5);
	auto q = wld.query().all(ecs::Pair(relation, target));
	CHECK(q.count() == 6);
}

TEST_CASE("Observer - instantiate_n non-prefab parented fallback and Parent pair") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto animal = wld.add();
	wld.add<Position>(animal, {7, 8, 9});

	uint32_t hits = 0;
	uint32_t seen = 0;
	auto obs =
			wld.observer().event(ecs::ObserverEvent::OnAdd).all(ecs::Pair(ecs::Parent, scene)).on_each([&](ecs::Iter& it) {
				++hits;
				seen += it.size();

				auto entityView = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					CHECK(wld.has(entityView[i], ecs::Pair(ecs::Parent, scene)));
				}
			});
	(void)obs;

	wld.instantiate_n(animal, scene, 5, [&](ecs::Entity instance) {
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
	});

	CHECK(hits >= 1);
	CHECK(seen == 5);
}

TEST_CASE("Observer - parented prefab instantiate matches Parent pair") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {1, 2, 3});

	uint32_t hits = 0;
	uint32_t seen = 0;
	auto obs = wld.observer() //
								 .event(ecs::ObserverEvent::OnAdd) //
								 .all(ecs::Pair(ecs::Parent, scene)) //
								 .on_each([&](ecs::Iter& it) {
									 ++hits;
									 seen += it.size();

									 auto entityView = it.view<ecs::Entity>();
									 GAIA_EACH(it) {
										 CHECK(wld.has(entityView[i], ecs::Pair(ecs::Parent, scene)));
									 }
								 });
	(void)obs;

	const auto instance = wld.instantiate(prefab, scene);
	CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
	CHECK(hits == 1);
	CHECK(seen == 1);
}

TEST_CASE("Prefab - instantiate_n CopyIter callbacks for spawned roots") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	wld.add<Position>(prefabAnimal, {1, 2, 3});

	uint32_t hits = 0;
	uint32_t seen = 0;
	cnt::darray<ecs::Entity> roots;
	roots.reserve(8);
	wld.instantiate_n(prefabAnimal, 8, [&](ecs::CopyIter& it) {
		++hits;
		seen += it.size();

		auto entityView = it.view<ecs::Entity>();
		auto posView = it.view<Position>();
		GAIA_EACH(it) {
			roots.push_back(entityView[i]);
			CHECK(posView[i].x == doctest::Approx(1.0f));
			CHECK(posView[i].y == doctest::Approx(2.0f));
			CHECK(posView[i].z == doctest::Approx(3.0f));
		}
	});

	CHECK(hits >= 1);
	CHECK(seen == 8);
	CHECK(roots.size() == 8);
	for (const auto instance: roots) {
		CHECK_FALSE(wld.has_direct(instance, ecs::Prefab));
		CHECK(wld.has_direct(instance, ecs::Pair(ecs::Is, prefabAnimal)));
	}
}

TEST_CASE("Prefab - instantiate_n inherited component queries and local overrides") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	cnt::darray<ecs::Entity> instances;
	wld.instantiate_n(prefabAnimal, 4, [&](ecs::Entity instance) {
		instances.push_back(instance);
	});

	CHECK(instances.size() == 4);

	uint32_t hits = 0;
	wld.query().all<Position&>().each([&](Position& pos) {
		++hits;
		pos.x += 2.0f;
	});

	CHECK(hits == 4);
	for (const auto instance: instances) {
		CHECK(wld.has_direct(instance, position));
		CHECK(wld.get<Position>(instance).x == doctest::Approx(7.0f));
	}
	CHECK(wld.get<Position>(prefabAnimal).x == doctest::Approx(5.0f));
}

TEST_CASE("Prefab - instantiate_n parented roots support CopyIter callbacks") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});

	uint32_t rootCount = 0;
	cnt::darray<ecs::Entity> roots;
	roots.reserve(4);
	wld.instantiate_n(rootPrefab, scene, 4, [&](ecs::CopyIter& it) {
		rootCount += it.size();
		auto entityView = it.view<ecs::Entity>();
		auto posView = it.view<Position>();
		GAIA_EACH(it) {
			roots.push_back(entityView[i]);
			CHECK(posView[i].x == doctest::Approx(1.0f));
			CHECK(wld.has(entityView[i], ecs::Pair(ecs::Parent, scene)));
		}
	});

	CHECK(rootCount == 4);
	CHECK(roots.size() == 4);

	uint32_t childCount = 0;
	for (const auto instance: roots) {
		wld.sources(ecs::Parent, instance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::Parent, instance)));
		});
	}
	CHECK(childCount == 4);
}

TEST_CASE("Prefab - instantiate_n parented ChildOf roots support CopyIter callbacks") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});

	uint32_t rootCount = 0;
	cnt::darray<ecs::Entity> roots;
	roots.reserve(4);
	wld.instantiate_n(rootPrefab, scene, 4, [&](ecs::CopyIter& it) {
		rootCount += it.size();
		auto entityView = it.view<ecs::Entity>();
		auto posView = it.view<Position>();
		GAIA_EACH(it) {
			const auto root = entityView[i];
			roots.push_back(root);
			CHECK(posView[i].x == doctest::Approx(1.0f));
			CHECK(wld.has(root, ecs::Pair(ecs::Parent, scene)));

			const auto child = wld.find_prefab_instance(root, childPrefab);
			CHECK(child != ecs::EntityBad);
			if (child == ecs::EntityBad)
				continue;

			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, root)));
			CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));
		}
	});

	CHECK(rootCount == 4);
	CHECK(roots.size() == 4);

	uint32_t childCount = 0;
	for (const auto instance: roots) {
		wld.sources(ecs::ChildOf, instance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, instance)));
		});
	}
	CHECK(childCount == 4);
}

TEST_CASE("Prefab - instantiate_n can parent each spawned subtree") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});

	cnt::darray<ecs::Entity> rootInstances;
	wld.instantiate_n(rootPrefab, scene, 3, [&](ecs::Entity instance) {
		rootInstances.push_back(instance);
	});

	CHECK(rootInstances.size() == 3);

	uint32_t childCount = 0;
	for (const auto instance: rootInstances) {
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
		wld.sources(ecs::Parent, instance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::Parent, instance)));
			CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));
		});
	}

	CHECK(childCount == 3);
}

TEST_CASE("Prefab - instantiate_n can parent each spawned ChildOf subtree") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});

	cnt::darray<ecs::Entity> rootInstances;
	wld.instantiate_n(rootPrefab, scene, 3, [&](ecs::Entity instance) {
		rootInstances.push_back(instance);
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));

		const auto child = wld.find_prefab_instance(instance, childPrefab);
		CHECK(child != ecs::EntityBad);
		if (child == ecs::EntityBad)
			return;

		CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
		CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, instance)));
		CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));
	});

	CHECK(rootInstances.size() == 3);

	uint32_t childCount = 0;
	for (const auto instance: rootInstances) {
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
		wld.sources(ecs::ChildOf, instance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, instance)));
		});
	}

	CHECK(childCount == 3);
}

TEST_CASE("Prefab - instantiate_n can parent each spawned nested ChildOf subtree") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.child(leafPrefab, childPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add<Position>(leafPrefab, {3, 0, 0});

	cnt::darray<ecs::Entity> rootInstances;
	wld.instantiate_n(rootPrefab, scene, 3, [&](ecs::Entity instance) {
		rootInstances.push_back(instance);
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));

		const auto child = wld.find_prefab_instance(instance, childPrefab);
		const auto leaf = wld.find_prefab_instance(instance, leafPrefab);
		CHECK(child != ecs::EntityBad);
		CHECK(leaf != ecs::EntityBad);
		if (child == ecs::EntityBad || leaf == ecs::EntityBad)
			return;

		CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
		CHECK(wld.has_direct(leaf, ecs::Pair(ecs::Is, leafPrefab)));
		CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, instance)));
		CHECK(wld.has(leaf, ecs::Pair(ecs::ChildOf, child)));
		CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));
		CHECK(wld.get<Position>(leaf).x == doctest::Approx(3.0f));
	});

	CHECK(rootInstances.size() == 3);

	uint32_t childCount = 0;
	uint32_t leafCount = 0;
	for (const auto instance: rootInstances) {
		CHECK(wld.has(instance, ecs::Pair(ecs::Parent, scene)));
		wld.sources(ecs::ChildOf, instance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, instance)));

			wld.sources(ecs::ChildOf, child, [&](ecs::Entity leaf) {
				++leafCount;
				CHECK(wld.has_direct(leaf, ecs::Pair(ecs::Is, leafPrefab)));
				CHECK(wld.has(leaf, ecs::Pair(ecs::ChildOf, child)));
			});
		});
	}

	CHECK(childCount == 3);
	CHECK(leafCount == 3);
}

TEST_CASE("Prefab - instantiate_n callbacks see spawned child subtrees") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});

	uint32_t entityCallbackRoots = 0;
	wld.instantiate_n(rootPrefab, 3, [&](ecs::Entity instance) {
		++entityCallbackRoots;

		uint32_t childCount = 0;
		wld.sources(ecs::Parent, instance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::Parent, instance)));
		});
		CHECK(childCount == 1);
	});
	CHECK(entityCallbackRoots == 3);

	uint32_t copyIterCallbackRoots = 0;
	wld.instantiate_n(rootPrefab, 4, [&](ecs::CopyIter& it) {
		copyIterCallbackRoots += it.size();
		auto entityView = it.view<ecs::Entity>();
		GAIA_EACH(it) {
			uint32_t childCount = 0;
			wld.sources(ecs::Parent, entityView[i], [&](ecs::Entity child) {
				++childCount;
				CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
				CHECK(wld.has(child, ecs::Pair(ecs::Parent, entityView[i])));
			});
			CHECK(childCount == 1);
		}
	});
	CHECK(copyIterCallbackRoots == 4);
}

TEST_CASE("Prefab - instantiate_n CopyIter callbacks see spawned ChildOf subtrees") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});

	uint32_t copyIterCallbackRoots = 0;
	wld.instantiate_n(rootPrefab, 4, [&](ecs::CopyIter& it) {
		copyIterCallbackRoots += it.size();
		auto entityView = it.view<ecs::Entity>();
		GAIA_EACH(it) {
			const auto child = wld.find_prefab_instance(entityView[i], childPrefab);
			CHECK(child != ecs::EntityBad);
			if (child == ecs::EntityBad)
				continue;

			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, entityView[i])));
			CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));
		}
	});

	CHECK(copyIterCallbackRoots == 4);
}

TEST_CASE("Prefab - instantiate_n recurses nested prefab children") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.parent(leafPrefab, childPrefab);

	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add<Position>(leafPrefab, {3, 0, 0});

	cnt::darray<ecs::Entity> roots;
	wld.instantiate_n(rootPrefab, 2, [&](ecs::Entity instance) {
		roots.push_back(instance);
	});

	CHECK(roots.size() == 2);

	uint32_t childCount = 0;
	uint32_t leafCount = 0;
	for (const auto rootInstance: roots) {
		wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity child) {
			++childCount;
			CHECK(wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)));
			CHECK(wld.get<Position>(child).x == doctest::Approx(2.0f));

			wld.sources(ecs::Parent, child, [&](ecs::Entity leaf) {
				++leafCount;
				CHECK(wld.has_direct(leaf, ecs::Pair(ecs::Is, leafPrefab)));
				CHECK(wld.get<Position>(leaf).x == doctest::Approx(3.0f));
			});
		});
	}

	CHECK(childCount == 2);
	CHECK(leafCount == 2);
}

TEST_CASE("Prefab - nested Parent prefab children can be found through shared source helpers") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.parent(childPrefab, rootPrefab);
	wld.parent(leafPrefab, childPrefab);

	const auto rootInstance = wld.instantiate(rootPrefab);

	cnt::darray<ecs::Entity> children;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity child) {
		children.push_back(child);
	});
	uint32_t visitedUntilStop = 0;
	wld.sources_if(ecs::Parent, rootInstance, [&](ecs::Entity) {
		++visitedUntilStop;
		return false;
	});

	CHECK(children.size() == 1);
	CHECK(visitedUntilStop == 1);
	if (children.size() == 1) {
		CHECK(wld.has_direct(children[0], ecs::Pair(ecs::Is, childPrefab)));

		cnt::darray<ecs::Entity> leaves;
		ecs::sources(wld, ecs::Parent, children[0], [&](ecs::Entity leaf) {
			leaves.push_back(leaf);
		});

		CHECK(leaves.size() == 1);
		if (leaves.size() == 1) {
			CHECK(wld.has_direct(leaves[0], ecs::Pair(ecs::Is, leafPrefab)));
			CHECK(wld.has(leaves[0], ecs::Pair(ecs::Parent, children[0])));
		}
	}

	cnt::darray<ecs::Entity> descendants;
	wld.sources_bfs(ecs::Parent, rootInstance, [&](ecs::Entity descendant) {
		descendants.push_back(descendant);
	});
	CHECK(descendants.size() == 2);

	const bool stoppedOnLeaf = ecs::sources_bfs_if(wld, ecs::Parent, rootInstance, [&](ecs::Entity descendant) {
		return wld.has_direct(descendant, ecs::Pair(ecs::Is, leafPrefab));
	});
	CHECK(stoppedOnLeaf);
}

TEST_CASE("Prefab - prefab instance lookup maps nested child prefabs under a spawned root") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();
	const auto missingPrefab = wld.prefab();

	wld.name(rootPrefab, "prefab_lookup_root");
	wld.name(childPrefab, "prefab_lookup_child");
	wld.name(leafPrefab, "prefab_lookup_leaf");
	wld.name(missingPrefab, "prefab_lookup_missing");

	wld.parent(childPrefab, rootPrefab);
	wld.parent(leafPrefab, childPrefab);

	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add<Position>(leafPrefab, {3, 0, 0});

	const auto returnedRoot = wld.instantiate(rootPrefab);
	const auto returnedChild = wld.find_prefab_instance(returnedRoot, childPrefab);
	const auto returnedLeaf = wld.find_prefab_instance(returnedRoot, leafPrefab);
	CHECK(returnedChild != ecs::EntityBad);
	CHECK(returnedLeaf != ecs::EntityBad);
	if (returnedChild != ecs::EntityBad && returnedLeaf != ecs::EntityBad) {
		uint32_t directChildCount = 0;
		wld.sources(ecs::Parent, returnedRoot, [&](ecs::Entity child) {
			++directChildCount;
			CHECK(child == returnedChild);
		});
		CHECK(directChildCount == 1);
		CHECK(wld.has(returnedLeaf, ecs::Pair(ecs::Parent, returnedChild)));
	}

	cnt::darray<ecs::Entity> roots;
	wld.instantiate_n(rootPrefab, 2, [&](ecs::CopyIter& it) {
		auto entityView = it.view<ecs::Entity>();
		GAIA_EACH(it) {
			roots.push_back(entityView[i]);
		}
	});

	CHECK(roots.size() == 2);
	for (const auto rootInstance: roots) {
		const auto rootLookup = wld.find_prefab_instance(rootInstance, rootPrefab);
		const auto childInstance = wld.find_prefab_instance(rootInstance, childPrefab);
		const auto leafInstance = wld.find_prefab_instance(rootInstance, leafPrefab);

		CHECK(rootLookup == rootInstance);
		CHECK(childInstance != ecs::EntityBad);
		CHECK(leafInstance != ecs::EntityBad);
		CHECK(wld.find_prefab_instance(rootInstance, missingPrefab) == ecs::EntityBad);
		if (childInstance == ecs::EntityBad || leafInstance == ecs::EntityBad)
			continue;

		CHECK(wld.name(childInstance).empty());
		CHECK(wld.name(leafInstance).empty());
		CHECK(wld.has(childInstance, ecs::Pair(ecs::Parent, rootInstance)));
		CHECK(wld.has(leafInstance, ecs::Pair(ecs::Parent, childInstance)));
		CHECK(wld.has_direct(childInstance, ecs::Pair(ecs::Is, childPrefab)));
		CHECK(wld.has_direct(leafInstance, ecs::Pair(ecs::Is, leafPrefab)));
		CHECK(wld.get<Position>(childInstance).x == doctest::Approx(2.0f));
		CHECK(wld.get<Position>(leafInstance).x == doctest::Approx(3.0f));
	}
}

TEST_CASE("Prefab - instantiate_n with zero count does nothing") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto prefabAnimal = wld.prefab();
	wld.add<Position>(prefabAnimal, {1.0f, 2.0f, 3.0f});

	uint32_t entityHits = 0;
	wld.instantiate_n(prefabAnimal, 0, [&](ecs::Entity) {
		++entityHits;
	});
	CHECK(entityHits == 0);

	uint32_t iterHits = 0;
	wld.instantiate_n(prefabAnimal, scene, 0, [&](ecs::CopyIter& it) {
		iterHits += it.size();
	});
	CHECK(iterHits == 0);

	auto q = wld.query().all<Position>();
	CHECK(q.count() == 0);
}

TEST_CASE("Prefab - sync adds missing copied data to existing instances") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto instance = wld.instantiate(prefab);

	auto prefabBuilder = wld.build(prefab);
	prefabBuilder.add<Position>();
	prefabBuilder.commit();
	wld.set<Position>(prefab) = {1.0f, 2.0f, 3.0f};

	CHECK_FALSE(wld.has<Position>(instance));

	const auto changes = wld.sync(prefab);
	CHECK(changes == 1);
	CHECK(wld.has_direct(instance, wld.add<Position>().entity));
	CHECK(wld.get<Position>(instance).x == doctest::Approx(1.0f));
	CHECK(wld.get<Position>(instance).y == doctest::Approx(2.0f));
	CHECK(wld.get<Position>(instance).z == doctest::Approx(3.0f));
}

TEST_CASE("Prefab - sync copies missing pair payloads to existing instances") {
	using PairType = ecs::pair<PrefabSyncRelation, PrefabSyncPayload>;

	TestWorld twld;
	const auto prefab = wld.prefab();
	const auto instance = wld.instantiate(prefab);
	wld.add<PairType>(prefab, {42});

	uint32_t observerHits = 0;
	int observedValue = 0;
	auto observer = wld.observer().event(ecs::ObserverEvent::OnAdd).all<PairType>().on_each([&](ecs::Entity entity) {
		++observerHits;
		observedValue = wld.get<PairType>(entity).value;
	});
	(void)observer;

	CHECK_FALSE(wld.has<PairType>(instance));
	CHECK(wld.sync(prefab) == 1);
	CHECK(wld.has<PairType>(instance));
	CHECK(wld.get<PairType>(instance).value == 42);
	CHECK(observerHits == 1);
	CHECK(observedValue == 42);
	CHECK(wld.sync(prefab) == 0);
}

TEST_CASE("Prefab - sync spawns missing prefab children on existing instances") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto rootInstance = wld.instantiate(rootPrefab);
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	auto childBuilder = wld.build(childPrefab);
	childBuilder.add<Position>();
	childBuilder.add(ecs::Pair(ecs::Parent, rootPrefab));
	childBuilder.commit();
	wld.set<Position>(childPrefab) = {2.0f, 0.0f, 0.0f};
	wld.parent(leafPrefab, childPrefab);
	wld.add<Scale>(leafPrefab, {3.0f, 0.0f, 0.0f});

	CHECK_FALSE(wld.has(rootInstance, ecs::Pair(ecs::Parent, rootPrefab)));

	const auto changes = wld.sync(rootPrefab);
	CHECK(changes == 1);

	cnt::darray<ecs::Entity> childInstances;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity child) {
		if (wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)))
			childInstances.push_back(child);
	});

	CHECK(childInstances.size() == 1);
	CHECK(wld.get<Position>(childInstances[0]).x == doctest::Approx(2.0f));
	CHECK(wld.find_prefab_instance(rootInstance, childPrefab) == childInstances[0]);
	const auto leafInstance = wld.find_prefab_instance(rootInstance, leafPrefab);
	CHECK(leafInstance != ecs::EntityBad);
	if (leafInstance != ecs::EntityBad) {
		CHECK(wld.has(leafInstance, ecs::Pair(ecs::Parent, childInstances[0])));
		CHECK(wld.get<Scale>(leafInstance).x == doctest::Approx(3.0f));
	}

	const auto changesAgain = wld.sync(rootPrefab);
	CHECK(changesAgain == 0);
}

TEST_CASE("Prefab - sync spawns missing ChildOf prefab children on existing instances") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto rootInstance = wld.instantiate(rootPrefab);
	const auto childPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.add<Position>(childPrefab, {4.0f, 0.0f, 0.0f});

	CHECK(wld.find_prefab_instance(rootInstance, childPrefab) == ecs::EntityBad);

	const auto changes = wld.sync(rootPrefab);
	CHECK(changes == 1);

	const auto childInstance = wld.find_prefab_instance(rootInstance, childPrefab);
	CHECK(childInstance != ecs::EntityBad);
	if (childInstance != ecs::EntityBad) {
		CHECK(wld.has(childInstance, ecs::Pair(ecs::ChildOf, rootInstance)));
		CHECK_FALSE(wld.has(childInstance, ecs::Pair(ecs::ChildOf, rootPrefab)));
		CHECK(wld.get<Position>(childInstance).x == doctest::Approx(4.0f));
	}

	const auto changesAgain = wld.sync(rootPrefab);
	CHECK(changesAgain == 0);
}

TEST_CASE("Prefab - sync spawns missing prefab children across multiple existing root instances") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto rootInst0 = wld.instantiate(rootPrefab);
	const auto rootInst1 = wld.instantiate(rootPrefab);

	const auto childPrefab = wld.prefab();
	wld.parent(childPrefab, rootPrefab);
	wld.add<Position>(childPrefab, {5.0f, 0.0f, 0.0f});

	CHECK(wld.find_prefab_instance(rootInst0, childPrefab) == ecs::EntityBad);
	CHECK(wld.find_prefab_instance(rootInst1, childPrefab) == ecs::EntityBad);

	const auto changes = wld.sync(rootPrefab);
	CHECK(changes == 2U);

	const auto childInst0 = wld.find_prefab_instance(rootInst0, childPrefab);
	const auto childInst1 = wld.find_prefab_instance(rootInst1, childPrefab);
	CHECK(childInst0 != ecs::EntityBad);
	CHECK(childInst1 != ecs::EntityBad);
	CHECK(childInst0 != childInst1);
	if (childInst0 != ecs::EntityBad) {
		CHECK(wld.has(childInst0, ecs::Pair(ecs::Parent, rootInst0)));
		CHECK(wld.get<Position>(childInst0).x == doctest::Approx(5.0f));
	}
	if (childInst1 != ecs::EntityBad) {
		CHECK(wld.has(childInst1, ecs::Pair(ecs::Parent, rootInst1)));
		CHECK(wld.get<Position>(childInst1).x == doctest::Approx(5.0f));
	}

	CHECK(wld.sync(rootPrefab) == 0U);
}

TEST_CASE("Prefab - sync recurses into existing child instances") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	{
		auto childBuilder = wld.build(childPrefab);
		childBuilder.add(ecs::Pair(ecs::Parent, rootPrefab));
		childBuilder.commit();
	}

	const auto rootInstance = wld.instantiate(rootPrefab);

	ecs::Entity childInstance = ecs::EntityBad;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity child) {
		if (wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)))
			childInstance = child;
	});
	CHECK(childInstance != ecs::EntityBad);
	if (childInstance == ecs::EntityBad)
		return;

	{
		auto childBuilder = wld.build(childPrefab);
		childBuilder.add<Scale>();
		childBuilder.commit();
	}
	wld.set<Scale>(childPrefab) = {1.0f, 0.5f, 0.25f};

	CHECK_FALSE(wld.has<Scale>(childInstance));

	const auto changes = wld.sync(rootPrefab);
	CHECK(changes == 1);
	CHECK(wld.has_direct(childInstance, wld.add<Scale>().entity));
	CHECK(wld.get<Scale>(childInstance).x == doctest::Approx(1.0f));
	CHECK(wld.get<Scale>(childInstance).y == doctest::Approx(0.5f));
	CHECK(wld.get<Scale>(childInstance).z == doctest::Approx(0.25f));
}

TEST_CASE("Prefab - removing inherited prefab data on existing instances") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<Position>(prefab, {1.0f, 2.0f, 3.0f});

	const auto instance = wld.instantiate(prefab);
	CHECK(wld.has<Position>(instance));

	wld.del<Position>(prefab);

	CHECK_FALSE(wld.has<Position>(instance));
	CHECK_FALSE(wld.has_direct(instance, position));
	CHECK(wld.sync(prefab) == 0);
	CHECK_FALSE(wld.has<Position>(instance));
}

TEST_CASE("Prefab - sync does not delete copied override data removed from prefab") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {4.0f, 5.0f, 6.0f});

	const auto instance = wld.instantiate(prefab);
	CHECK(wld.has_direct(instance, wld.add<Position>().entity));

	wld.del<Position>(prefab);

	CHECK(wld.has<Position>(instance));
	CHECK(wld.sync(prefab) == 0);
	CHECK(wld.has<Position>(instance));
	CHECK(wld.get<Position>(instance).x == doctest::Approx(4.0f));
	CHECK(wld.get<Position>(instance).y == doctest::Approx(5.0f));
	CHECK(wld.get<Position>(instance).z == doctest::Approx(6.0f));
}

TEST_CASE("Prefab - sync does not delete existing child instances when prefab child is removed") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	wld.parent(childPrefab, rootPrefab);
	wld.add<Position>(childPrefab, {2.0f, 0.0f, 0.0f});

	const auto rootInstance = wld.instantiate(rootPrefab);

	cnt::darray<ecs::Entity> childInstances;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity child) {
		if (wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)))
			childInstances.push_back(child);
	});

	CHECK(childInstances.size() == 1);
	if (childInstances.size() != 1)
		return;
	const auto childInstance = childInstances[0];

	wld.del(childPrefab, ecs::Pair(ecs::Parent, rootPrefab));

	CHECK(wld.sync(rootPrefab) == 0);
	CHECK(wld.has(childInstance, ecs::Pair(ecs::Parent, rootInstance)));
	CHECK(wld.has_direct(childInstance, ecs::Pair(ecs::Is, childPrefab)));
	CHECK(wld.get<Position>(childInstance).x == doctest::Approx(2.0f));
}

TEST_CASE("Prefab - cached exact Is query ignores recycled prefab ids after delete") {
	TestWorld twld;

	const auto recycle_same_id = [&](ecs::Entity stale) {
		ecs::Entity recycled = ecs::EntityBad;
		for (uint32_t i = 0; i < 256 && recycled == ecs::EntityBad; ++i) {
			const auto candidate = wld.add();
			if (candidate.id() == stale.id())
				recycled = candidate;
		}
		return recycled;
	};

	const auto prefab = wld.prefab();
	const auto oldInstance = wld.instantiate(prefab);

	ecs::QueryTermOptions directOpts;
	directOpts.direct();

	auto q = wld.query().all(ecs::Pair(ecs::Is, prefab), directOpts);
	auto& info = q.fetch();
	q.match_all(info);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {oldInstance});

	wld.del(prefab);
	twld.update();

	q.match_all(info);
	CHECK(q.count() == 0);

	const auto recycled = recycle_same_id(prefab);
	CHECK(recycled != ecs::EntityBad);
	if (recycled == ecs::EntityBad)
		return;
	CHECK(recycled.gen() != prefab.gen());

	wld.add(recycled, ecs::Prefab);

	q.match_all(info);
	CHECK(q.count() == 0);

	auto qFresh = wld.query().all(ecs::Pair(ecs::Is, recycled), directOpts);
	CHECK(qFresh.count() == 0);

	const auto newInstance = wld.instantiate(recycled);

	q.match_all(info);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {newInstance});

	CHECK(qFresh.count() == 1);
	expect_exact_entities(qFresh, {newInstance});
	CHECK_FALSE(wld.has_direct(oldInstance, ecs::Pair(ecs::Is, recycled)));
}

TEST_CASE("Prefab - inherited component query ignores recycled prefab ids after delete") {
	TestWorld twld;

	const auto recycle_same_id = [&](ecs::Entity stale) {
		ecs::Entity recycled = ecs::EntityBad;
		for (uint32_t i = 0; i < 256 && recycled == ecs::EntityBad; ++i) {
			const auto candidate = wld.add();
			if (candidate.id() == stale.id())
				recycled = candidate;
		}
		return recycled;
	};

	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {1.0f, 2.0f, 3.0f});

	const auto oldInstance = wld.instantiate(prefab);

	auto q = wld.query().all<Position>();
	auto& info = q.fetch();
	q.match_all(info);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {oldInstance});

	wld.del(prefab);
	twld.update();

	q.match_all(info);
	CHECK(q.count() == 0);
	CHECK_FALSE(wld.has<Position>(oldInstance));

	const auto recycled = recycle_same_id(prefab);
	CHECK(recycled != ecs::EntityBad);
	if (recycled == ecs::EntityBad)
		return;
	CHECK(recycled.gen() != prefab.gen());

	wld.add(recycled, ecs::Prefab);
	wld.add<Position>(recycled, {7.0f, 8.0f, 9.0f});

	q.match_all(info);
	CHECK(q.count() == 0);
	CHECK_FALSE(wld.has<Position>(oldInstance));

	const auto newInstance = wld.instantiate(recycled);

	q.match_all(info);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {newInstance});
	CHECK_FALSE(wld.has<Position>(oldInstance));
	CHECK(wld.get<Position>(newInstance).x == doctest::Approx(7.0f));
	CHECK(wld.get<Position>(newInstance).y == doctest::Approx(8.0f));
	CHECK(wld.get<Position>(newInstance).z == doctest::Approx(9.0f));
}

TEST_CASE("Prefab - instantiate with non-prefab Parent children excluded") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto plainChild = wld.add();

	wld.parent(plainChild, rootPrefab);
	wld.add<Position>(rootPrefab, {1, 0, 0});
	wld.add<Position>(plainChild, {2, 0, 0});

	const auto rootInstance = wld.instantiate(rootPrefab);

	uint32_t childCount = 0;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity) {
		++childCount;
	});

	CHECK(childCount == 0);
	CHECK(wld.get<Position>(rootInstance).x == doctest::Approx(1.0f));
}

TEST_CASE("Prefab - child instantiation respects DontInherit policy") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto position = wld.add<Position>().entity;

	wld.parent(childPrefab, rootPrefab);
	wld.add<Scale>(rootPrefab, {1, 0, 0});
	wld.add<Position>(childPrefab, {2, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));

	const auto rootInstance = wld.instantiate(rootPrefab);

	ecs::Entity childInstance = ecs::EntityBad;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity entity) {
		childInstance = entity;
	});

	CHECK(childInstance != ecs::EntityBad);
	CHECK_FALSE(wld.has<Position>(childInstance));
	CHECK(wld.has_direct(childInstance, ecs::Pair(ecs::Is, childPrefab)));
}

namespace {
	struct InheritedArmor {
		int rating = 0;
	};
} // namespace

TEST_CASE("Query - inherited and semantic Is terms work on non-EntitySeed query paths") {
	auto run_case = [](bool useCached) {
		TestWorld twld;
		auto make_query = [&](ecs::World& world) {
			return useCached ? world.query() : world.uquery();
		};

		const auto armorEntity = wld.add<InheritedArmor>().entity;
		wld.add(armorEntity, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto groupRel = wld.add();
		const auto groupA = wld.add();
		const auto groupB = wld.add();

		const auto rootBase = wld.add();
		const auto midBase = wld.add();
		wld.as(midBase, rootBase);
		wld.add<InheritedArmor>(midBase, {50});
		wld.add<Position>(midBase, {20.0f, 0.0f, 0.0f});
		wld.add(midBase, ecs::Pair(groupRel, groupA));

		const auto directOnly = wld.add();
		wld.add<InheritedArmor>(directOnly, {10});

		const auto directWithPos = wld.add();
		wld.add<InheritedArmor>(directWithPos, {30});
		wld.add<Position>(directWithPos, {10.0f, 0.0f, 0.0f});
		wld.add(directWithPos, ecs::Pair(groupRel, groupA));

		const auto childInherited = wld.add();
		wld.as(childInherited, midBase);
		wld.add<Position>(childInherited, {30.0f, 0.0f, 0.0f});
		wld.add(childInherited, ecs::Pair(groupRel, groupB));

		const auto childNoPos = wld.add();
		wld.as(childNoPos, midBase);

		const auto rootOnlyWithPos = wld.add();
		wld.as(rootOnlyWithPos, rootBase);
		wld.add<Position>(rootOnlyWithPos, {40.0f, 0.0f, 0.0f});

		const auto unrelated = wld.add();
		wld.add<Position>(unrelated, {5.0f, 0.0f, 0.0f});
		wld.add<Scale>(unrelated, {1.0f, 1.0f, 1.0f});

		// Only InheritedArmor + any<Scale> (no EntitySeed because of any<Scale>)
		auto qArmorAny = make_query(wld).all<InheritedArmor>().any<Scale>();
		CHECK(qArmorAny.count() == 5);
		expect_exact_entities(qArmorAny, {midBase, directOnly, directWithPos, childInherited, childNoPos});
		{
			int ratingSum = 0;
			qArmorAny.each([&](ecs::Entity entity) {
				ratingSum += wld.get<InheritedArmor>(entity).rating;
			});
			CHECK(ratingSum == (50 + 10 + 30 + 50 + 50));
		}

		// Registering a new inheriting archetype after initial matching must also appear.
		const auto newChild = wld.add();
		wld.as(newChild, midBase);
		wld.add<Rotation>(newChild, {1.0f, 0.0f, 0.0f, 0.0f});
		CHECK(qArmorAny.count() == 6);

		// Structural Position + InheritedArmor + any<Scale>
		auto qPosArmorAny = make_query(wld).all<Position>().all<InheritedArmor>().any<Scale>();
		CHECK(qPosArmorAny.count() == 3);
		expect_exact_entities(qPosArmorAny, {midBase, directWithPos, childInherited});

		// Structural Position + InheritedArmor + sort_by<Position>
		auto qPosArmorSorted = make_query(wld).all<Position>().all<InheritedArmor>().sort_by<Position>(
				[](const ecs::World&, const void* a, const void* b) {
					const auto& lhs = *static_cast<const Position*>(a);
					const auto& rhs = *static_cast<const Position*>(b);
					return lhs.x < rhs.x ? -1 : (lhs.x > rhs.x ? 1 : 0);
				});
		CHECK(qPosArmorSorted.count() == 3);
		{
			cnt::darray<ecs::Entity> sortedEntities;
			qPosArmorSorted.each([&](ecs::Entity entity) {
				sortedEntities.push_back(entity);
			});
			CHECK(sortedEntities.size() == 3);
			if (sortedEntities.size() == 3) {
				CHECK(sortedEntities[0] == directWithPos);
				CHECK(sortedEntities[1] == midBase);
				CHECK(sortedEntities[2] == childInherited);
			}
		}

		// group_by on inherited query
		auto qPosArmorGrouped = make_query(wld).all<Position>().all<InheritedArmor>().group_by(groupRel);
		CHECK(qPosArmorGrouped.count() == 3);
		CHECK(qPosArmorGrouped.group_id(groupA).count() == 2);
		CHECK(qPosArmorGrouped.group_id(groupB).count() == 1);

		// Semantic is(rootBase) and in(rootBase) with non-EntitySeed paths
		auto qIsAny = make_query(wld).is(rootBase).any<Scale>();
		CHECK(qIsAny.count() == 6);
		expect_exact_entities(qIsAny, {rootBase, midBase, childInherited, childNoPos, newChild, rootOnlyWithPos});

		auto qPosIsAny = make_query(wld).all<Position>().is(rootBase).any<Scale>();
		CHECK(qPosIsAny.count() == 3);
		expect_exact_entities(qPosIsAny, {midBase, childInherited, rootOnlyWithPos});

		auto qPosInAny = make_query(wld).all<Position>().in(rootBase).any<Scale>();
		CHECK(qPosInAny.count() == 3);
		expect_exact_entities(qPosInAny, {midBase, childInherited, rootOnlyWithPos});

		auto qPosInMidAny = make_query(wld).all<Position>().in(midBase).any<Scale>();
		CHECK(qPosInMidAny.count() == 1);
		expect_exact_entities(qPosInMidAny, {childInherited});

		auto qPosIsSorted =
				make_query(wld).all<Position>().is(rootBase).sort_by<Position>([](const ecs::World&, const void* a, const void* b) {
					const auto& lhs = *static_cast<const Position*>(a);
					const auto& rhs = *static_cast<const Position*>(b);
					return lhs.x < rhs.x ? -1 : (lhs.x > rhs.x ? 1 : 0);
				});
		CHECK(qPosIsSorted.count() == 3);

		// Exclusion and OR terms involving inherited and semantic Is terms
		auto qPosNoArmorAny = make_query(wld).all<Position>().no<InheritedArmor>().any<Scale>();
		CHECK(qPosNoArmorAny.count() == 2);
		expect_exact_entities(qPosNoArmorAny, {rootOnlyWithPos, unrelated});

		auto qPosNoIsAny = make_query(wld).all<Position>().no(ecs::Pair(ecs::Is, rootBase)).any<Scale>();
		CHECK(qPosNoIsAny.count() == 2);
		expect_exact_entities(qPosNoIsAny, {directWithPos, unrelated});

		auto qPosOrArmorScale = make_query(wld).all<Position>().or_<InheritedArmor>().or_<Scale>();
		CHECK(qPosOrArmorScale.count() == 4);
		expect_exact_entities(qPosOrArmorScale, {midBase, directWithPos, childInherited, unrelated});

		auto qArmorNoRotAny = make_query(wld).all<InheritedArmor>().no<Rotation>().any<Scale>();
		CHECK(qArmorNoRotAny.count() == 5);
		expect_exact_entities(qArmorNoRotAny, {midBase, directOnly, directWithPos, childInherited, childNoPos});

		auto qIsNoRotAny = make_query(wld).is(rootBase).no<Rotation>().any<Scale>();
		CHECK(qIsNoRotAny.count() == 5);
		expect_exact_entities(qIsNoRotAny, {rootBase, midBase, childInherited, childNoPos, rootOnlyWithPos});
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

namespace {
	struct DfInheritTag {
		GAIA_STORAGE(DontFragment);
	};

	struct DfInheritArmor {
		GAIA_STORAGE(DontFragment);
		int value = 0;
	};
} // namespace

TEST_CASE("Query - direct term helpers and queries on inherited DontFragment and non-fragmenting relations") {
	auto make_query = [](TestWorld& twld, bool cached) {
		return cached ? twld.m_w.query() : twld.m_w.uquery();
	};

	auto run_case = [&](bool cached) {
		SUBCASE("Compile-time DontFragment tag and data with OnInstantiate Inherit") {
			TestWorld twld;
			const auto tagId = wld.add<DfInheritTag>().entity;
			const auto armorId = wld.add<DfInheritArmor>().entity;
			wld.add(tagId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
			wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto base = wld.add();
			wld.add<Position>(base, {1.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(base);
			wld.add<DfInheritArmor>(base, {42});

			const auto directOnly = wld.add();
			wld.add<DfInheritTag>(directOnly);
			wld.add<DfInheritArmor>(directOnly, {10});

			const auto child = wld.add();
			wld.add<Position>(child, {2.0f, 0.0f, 0.0f});
			wld.as(child, base);

			const auto childOverride = wld.add();
			wld.add<Position>(childOverride, {3.0f, 0.0f, 0.0f});
			wld.as(childOverride, base);
			wld.add<DfInheritArmor>(childOverride, {99});

			CHECK(wld.count_direct_term_entities_direct(tagId) == 2);
			CHECK(wld.count_direct_term_entities(tagId) == 4);
			CHECK(wld.count_direct_term_entities_direct(armorId) == 3);
			CHECK(wld.count_direct_term_entities(armorId) == 4);

			cnt::darray<ecs::Entity> collected;
			wld.collect_direct_term_entities(armorId, collected);
			CHECK(collected.size() == 4);

			auto qTag = make_query(twld, cached).all<DfInheritTag>();
			CHECK(qTag.count() == 4);
			expect_exact_entities(qTag, {base, directOnly, child, childOverride});

			auto qArmor = make_query(twld, cached).all<DfInheritArmor>();
			CHECK(qArmor.count() == 4);
			expect_exact_entities(qArmor, {base, directOnly, child, childOverride});

			auto qArmorPos = make_query(twld, cached).all<DfInheritArmor>().all<Position>();
			CHECK(qArmorPos.count() == 3);
			expect_exact_entities(qArmorPos, {base, child, childOverride});
		}

		SUBCASE("Runtime DontFragment tag and data with OnInstantiate Inherit") {
			TestWorld twld;
			ecs::ComponentDesc tagDesc{};
			tagDesc.name = util::str_view("RtDfInheritTag");
			tagDesc.size = 0;
			tagDesc.alig = 1;
			tagDesc.storageType = ecs::DataStorageType::Sparse;
			const auto rtTag = wld.add(tagDesc).entity;
			wld.add(rtTag, ecs::DontFragment);
			wld.add(rtTag, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			ecs::ComponentDesc dataDesc{};
			dataDesc.name = util::str_view("RtDfInheritVal");
			dataDesc.size = sizeof(int);
			dataDesc.alig = alignof(int);
			dataDesc.storageType = ecs::DataStorageType::Sparse;
			const auto rtVal = wld.add(dataDesc).entity;
			wld.add(rtVal, ecs::DontFragment);
			wld.add(rtVal, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto base = wld.prefab();
			wld.add(base, rtTag);
			wld.add(base, rtVal, 77);

			const auto inst = wld.instantiate(base);
			const auto direct = wld.add();
			wld.add(direct, rtTag);
			wld.add(direct, rtVal, 12);

			CHECK(wld.count_direct_term_entities_direct(rtTag) == 2);
			CHECK(wld.count_direct_term_entities(rtTag) == 3);
			CHECK(wld.count_direct_term_entities_direct(rtVal) == 2);
			CHECK(wld.count_direct_term_entities(rtVal) == 3);

			auto qRtTag = make_query(twld, cached).all(rtTag);
			CHECK(qRtTag.count() == 2);
			expect_exact_entities(qRtTag, {inst, direct});

			auto qRtVal = make_query(twld, cached).all(rtVal);
			CHECK(qRtVal.count() == 2);
			expect_exact_entities(qRtVal, {inst, direct});
		}

		SUBCASE("Non-exclusive sparse DontFragment pair with OnInstantiate Inherit") {
			TestWorld twld;
			const auto rel = wld.add();
			wld.add(rel, ecs::DontFragment);
			const auto tgt = wld.add<DfInheritArmor>().entity;
			const auto pair = ecs::Pair(rel, tgt);

			const auto base = wld.add();
			wld.add<DfInheritArmor>(base, pair, {55});
			wld.add(pair, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto inst = wld.add();
			wld.as(inst, base);

			CHECK(wld.count_direct_term_entities_direct(pair) == 1);
			CHECK(wld.count_direct_term_entities(pair) == 2);

			cnt::darray<ecs::Entity> collected;
			wld.collect_direct_term_entities(pair, collected);
			CHECK(collected.size() == 2);

			uint32_t visited = 0;
			(void)wld.each_direct_term_entity(pair, &visited, [](void* ctx, ecs::Entity) {
				++(*static_cast<uint32_t*>(ctx));
				return true;
			});
			CHECK(visited == 2);

			auto qPair = make_query(twld, cached).all(pair);
			CHECK(qPair.count() == 2);
			expect_exact_entities(qPair, {base, inst});
		}

		SUBCASE("Exclusive non-fragmenting relation with OnInstantiate Inherit") {
			TestWorld twld;
			const auto rel = wld.add();
			wld.add(rel, ecs::Exclusive);
			wld.add(rel, ecs::DontFragment);
			const auto tgt = wld.add();
			const auto otherTgt = wld.add();
			const auto pair = ecs::Pair(rel, tgt);

			const auto base = wld.add();
			wld.add(base, pair);
			wld.add(pair, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto inst = wld.add();
			wld.as(inst, base);

			const auto instOverride = wld.add();
			wld.as(instOverride, base);
			wld.add(instOverride, ecs::Pair(rel, otherTgt));

			CHECK(wld.has(inst, pair));
			CHECK(wld.has(inst, ecs::Pair(rel, ecs::All)));
			CHECK(wld.has(inst, ecs::Pair(ecs::All, tgt)));
			CHECK_FALSE(wld.has(instOverride, pair));
			CHECK_FALSE(wld.has(instOverride, ecs::Pair(ecs::All, tgt)));
			CHECK(wld.has(instOverride, ecs::Pair(ecs::All, otherTgt)));

			CHECK(wld.count_direct_term_entities_direct(pair) == 1);
			CHECK(wld.count_direct_term_entities(pair) == 2);
			CHECK(wld.count_direct_term_entities(ecs::Pair(rel, ecs::All)) == 3);

			auto qPair = make_query(twld, cached).all(pair);
			CHECK(qPair.count() == 2);
			expect_exact_entities(qPair, {base, inst});

			auto qWild = make_query(twld, cached).all(ecs::Pair(rel, ecs::All));
			CHECK(qWild.count() == 3);
			expect_exact_entities(qWild, {base, inst, instOverride});

			auto qWildAny = make_query(twld, cached).all(ecs::Pair(rel, ecs::All)).any<Position>();
			CHECK(qWildAny.count() == 3);
			expect_exact_entities(qWildAny, {base, inst, instOverride});

			auto qWildTgt = make_query(twld, cached).all(ecs::Pair(ecs::All, tgt));
			CHECK(qWildTgt.count() == 2);
			expect_exact_entities(qWildTgt, {base, inst});
		}

		SUBCASE("Exclusive non-fragmenting relation with OnInstantiate Inherit on relation entity") {
			TestWorld twld;
			const auto rel = wld.add();
			wld.add(rel, ecs::Exclusive);
			wld.add(rel, ecs::DontFragment);
			wld.add(rel, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto tgtA = wld.add();
			const auto tgtB = wld.add();
			const auto pairA = ecs::Pair(rel, tgtA);
			const auto pairB = ecs::Pair(rel, tgtB);

			const auto base = wld.add();
			wld.add(base, pairA);

			const auto midDontInherit = wld.add();
			wld.as(midDontInherit, base);
			wld.add(midDontInherit, pairB);
			wld.add(pairB, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));

			const auto childViaMid = wld.add();
			wld.as(childViaMid, midDontInherit);

			const auto inst = wld.add();
			wld.as(inst, base);

			CHECK(wld.has(inst, pairA));
			CHECK_FALSE(wld.has(childViaMid, pairA));
			CHECK_FALSE(wld.has(childViaMid, pairB));
			CHECK_FALSE(wld.has(childViaMid, ecs::Pair(rel, ecs::All)));

			CHECK(wld.count_direct_term_entities_direct(pairA) == 1);
			CHECK(wld.count_direct_term_entities(pairA) == 2);
			CHECK(wld.count_direct_term_entities(ecs::Pair(rel, ecs::All)) == 3);

			auto qPairA = make_query(twld, cached).all(pairA);
			CHECK(qPairA.count() == 2);
			expect_exact_entities(qPairA, {base, inst});

			auto qWild = make_query(twld, cached).all(ecs::Pair(rel, ecs::All));
			CHECK(qWild.count() == 3);
			expect_exact_entities(qWild, {base, midDontInherit, inst});
		}
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

namespace {
	struct ViewSrcConfig {
		int scale = 0;
	};

	struct ViewRuntimeDfValue {
		int value = 0;
	};

	struct ViewDenseInheritValue {
		int value = 0;
	};

	struct ViewInhBase {
		GAIA_INHERITABLE();
		int hp = 0;
	};

	struct ViewInhDerived {
		int hp = 0;
		int extra = 0;
		double pad[2]{};
	};
} // namespace

TEST_CASE("Query - unindexed views and arr resolve src, inherited, derived, and runtime DontFragment") {
	auto make_query = [](TestWorld& twld, bool cached) {
		return cached ? twld.m_w.query() : twld.m_w.uquery();
	};
	auto sortPosX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& lhs = *static_cast<const Position*>(pData0);
		const auto& rhs = *static_cast<const Position*>(pData1);
		return lhs.x < rhs.x ? -1 : (lhs.x > rhs.x ? 1 : 0);
	};

	auto run_case = [&](bool cached) {
		SUBCASE("Fixed src components across Iter views, typed mapped/sorted/parallel/traversal paths, and arr") {
			TestWorld twld;
			const auto travRel = wld.add();
			const auto cfg = wld.add();
			const auto rtDfCfgId = wld.add<ViewRuntimeDfValue>().entity;
			wld.add(rtDfCfgId, ecs::DontFragment);

			const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);
			wld.add<ViewSrcConfig>(cfg, {17});
			wld.add<PositionSparse>(cfg, {5.0f, 6.0f, 7.0f});
			wld.add<ViewRuntimeDfValue>(cfg, {41});
			wld.add<PositionSoA>(cfg, {8.0f, 9.0f, 10.0f});

			const auto root = wld.add();
			wld.add<Position>(root, {2.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(root);

			const auto child = wld.add();
			wld.add<Position>(child, {1.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(child);
			wld.add(child, ecs::Pair(travRel, root));

			// EntitySeed path with .src(cfg)
			int seedCfgSum = 0;
			make_query(twld, cached)
					.all<DfInheritTag>()
					.all<ViewSrcConfig>(srcCfgOpt)
					.each([&](const ViewSrcConfig& c) {
						seedCfgSum += c.scale;
					});
			CHECK(seedCfgSum == 34);

			cnt::darray<ViewSrcConfig> seedArr;
			make_query(twld, cached).all<DfInheritTag>().all<ViewSrcConfig>(srcCfgOpt).arr(seedArr);
			CHECK(seedArr.size() == 2);
			CHECK(seedArr[0].scale == 17);
			CHECK(seedArr[1].scale == 17);

			// Mapped Iter::view_any + typed each
			int mappedSum = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig>(srcCfgOpt)
					.all<PositionSparse>(srcCfgOpt)
					.all<ViewRuntimeDfValue>(srcCfgOpt)
					.any<Scale>()
					.each([&](ecs::Iter& it) {
						const auto pv = it.view_any<Position>();
						const auto cv = it.view_any<ViewSrcConfig>();
						const auto sv = it.view_any<PositionSparse>();
						const auto dv = it.view_any<ViewRuntimeDfValue>();
						GAIA_FOR(it.size()) {
							CHECK(pv[i].x > 0.0f);
							CHECK(cv[i].scale == 17);
							CHECK(sv[i].x == 5.0f);
							CHECK(dv[i].value == 41);
							mappedSum += cv[i].scale + dv[i].value;
						}
					});
			CHECK(mappedSum == 2 * (17 + 41));

			// Sorted typed each
			cnt::darray<float> sortedXs;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig>(srcCfgOpt)
					.sort_by<Position>(sortPosX)
					.each([&](const Position& p, const ViewSrcConfig& c) {
						sortedXs.push_back(p.x);
						CHECK(c.scale == 17);
					});
			CHECK(sortedXs.size() == 2);
			CHECK(sortedXs[0] == 1.0f);
			CHECK(sortedXs[1] == 2.0f);

			// Parallel with dense/sparse/runtime-DF .src(cfg)
			std::atomic<int> parSum{0};
			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig>(srcCfgOpt)
					.all<PositionSparse>(srcCfgOpt)
					.all<ViewRuntimeDfValue>(srcCfgOpt)
					.each(
							[&](const Position&, const ViewSrcConfig& c, const PositionSparse& sp, const ViewRuntimeDfValue& df) {
								CHECK(c.scale == 17);
								CHECK(sp.x == 5.0f);
								CHECK(df.value == 41);
								parSum.fetch_add(c.scale + df.value, std::memory_order_relaxed);
							},
							ecs::QueryExecType::Parallel);
			CHECK(parSum.load() == 2 * (17 + 41));

			// Traversal mapped typed each
			int travSum = 0;
			auto qTrav = make_query(twld, cached).all<Position>().all<ViewSrcConfig>(srcCfgOpt);
			qTrav.order_by(travRel, ecs::TravOrder::Down).each([&](const Position&, const ViewSrcConfig& c) {
				travSum += c.scale;
			});
			CHECK(travSum == 34);

			// Writable .src(cfg) via Iter::view_any_mut / sview_any_mut / typed each notifies only cfg
			uint32_t cfgSetCount = 0;
			uint32_t rowSetCount = 0;
			wld.observer()
					.event(ecs::ObserverEvent::OnSet)
					.all<ViewSrcConfig>()
					.on_each([&](ecs::Iter& it) {
						const auto ev = it.view<ecs::Entity>();
						GAIA_FOR(it.size()) {
							if (ev[i] == cfg)
								++cfgSetCount;
							else
								++rowSetCount;
						}
					});
			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig&>(srcCfgOpt)
					.any<Scale>()
					.each([&](ecs::Iter& it) {
						auto cv = it.view_any_mut<ViewSrcConfig>();
						cv[0].scale += 3;
					});
			// root and child live in distinct archetypes because child also has (travRel, root).
			CHECK(wld.get<ViewSrcConfig>(cfg).scale == 23);
			CHECK(cfgSetCount == 2);
			CHECK(rowSetCount == 0);

			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig&>(srcCfgOpt)
					.any<Scale>()
					.each([&](ecs::Iter& it) {
						auto cv = it.sview_any_mut<ViewSrcConfig>();
						cv[0].scale += 1;
					});
			CHECK(wld.get<ViewSrcConfig>(cfg).scale == 25);
			CHECK(cfgSetCount == 2);
			CHECK(rowSetCount == 0);

			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig&>(srcCfgOpt)
					.each([&](const Position&, ViewSrcConfig& c) {
						++c.scale;
					});
			CHECK(wld.get<ViewSrcConfig>(cfg).scale == 27);
			CHECK(cfgSetCount == 4);
			CHECK(rowSetCount == 0);

			// SoA .src(cfg) via view_any, view_any_mut, and arr
			make_query(twld, cached)
					.all<Position>()
					.all<PositionSoA&>(srcCfgOpt)
					.any<Scale>()
					.each([&](ecs::Iter& it) {
						auto soaMut = it.view_any_mut<PositionSoA>();
						const auto v = (PositionSoA)soaMut[0];
						CHECK(v.x >= 8.0f);
						soaMut[0] = PositionSoA{v.x + 1.0f, v.y, v.z};
					});
			CHECK(wld.get<PositionSoA>(cfg).x == 10.0f);

			cnt::darray<PositionSoA> soaArr;
			make_query(twld, cached).all<Position>().all<PositionSoA>(srcCfgOpt).any<Scale>().arr(soaArr);
			CHECK(soaArr.size() == 2);
			CHECK(soaArr[0].x == 10.0f);

			// arr() for dense, sparse, runtime DontFragment .src(cfg)
			cnt::darray<ViewSrcConfig> cfgArr;
			cnt::darray<PositionSparse> spArr;
			cnt::darray<ViewRuntimeDfValue> dfArr;
			auto qCfgArr = make_query(twld, cached)
											 .all<Position>()
											 .all<ViewSrcConfig>(srcCfgOpt)
											 .all<PositionSparse>(srcCfgOpt)
											 .all<ViewRuntimeDfValue>(srcCfgOpt)
											 .any<Scale>();
			qCfgArr.arr(cfgArr);
			qCfgArr.arr(spArr);
			qCfgArr.arr(dfArr);
			CHECK(cfgArr.size() == 2);
			CHECK(cfgArr[0].scale == 27);
			CHECK(spArr.size() == 2);
			CHECK(spArr[0].x == 5.0f);
			CHECK(dfArr.size() == 2);
			CHECK(dfArr[0].value == 41);
		}

		SUBCASE("const EntityTermViewSet on fixed src repeats single element across chunk") {
			TestWorld twld;
			const auto cfg = wld.add();
			const auto cfgNeighbor = wld.add();
			wld.add<ViewSrcConfig>(cfg, {77});
			wld.add<ViewSrcConfig>(cfgNeighbor, {999});

			for (uint32_t i = 0; i < 3; ++i) {
				const auto e = wld.add();
				wld.add<Position>(e, {(float)i, 0.0f, 0.0f});
			}

			uint32_t seen = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig&>(ecs::QueryTermOptions{}.src(cfg))
					.each([&](ecs::Iter& it) {
						const auto cv = it.view_any_mut<ViewSrcConfig>();
						CHECK(it.size() == 3);
						GAIA_FOR(it.size()) {
							CHECK(cv[i].scale == 77);
							++seen;
						}
					});
			CHECK(seen == 3);
		}

		SUBCASE("indexed view_any, view_any_mut, and sview_any_mut resolve fixed src across AoS, SoA, and sparse") {
			TestWorld twld;
			const auto cfg = wld.add();
			wld.add<ViewSrcConfig>(cfg, {17});
			wld.add<PositionSoA>(cfg, {8.0f, 9.0f, 10.0f});
			wld.add<PositionSparse>(cfg, {5.0f, 6.0f, 7.0f});

			for (uint32_t i = 0; i < 2; ++i) {
				const auto e = wld.add();
				wld.add<Position>(e, {(float)(i + 1), 0.0f, 0.0f});
				// Give iterated rows distinct values so resolving against the row instead of cfg fails loudly.
				wld.add<ViewSrcConfig>(e, {100 + (int)i});
				wld.add<PositionSoA>(e, {100.0f, 0.0f, 0.0f});
				wld.add<PositionSparse>(e, {100.0f, 0.0f, 0.0f});
			}

			const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);

			uint32_t readSeen = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig>(srcCfgOpt)
					.all<PositionSoA>(srcCfgOpt)
					.all<PositionSparse>(srcCfgOpt)
					.each([&](ecs::Iter& it) {
						const auto pos = it.view_any<Position>(0);
						const auto srcCfg = it.view_any<ViewSrcConfig>(1);
						const auto srcSoa = it.view_any<PositionSoA>(2);
						const auto srcSparse = it.view_any<PositionSparse>(3);
						GAIA_FOR(it.size()) {
							CHECK(pos[i].x >= 1.0f);
							CHECK(srcCfg[i].scale == 17);
							CHECK(srcSoa[i].x == 8.0f);
							CHECK(srcSparse[i].x == 5.0f);
							++readSeen;
						}
					});
			CHECK(readSeen == 2);

			// Indexed view_any_mut notifies cfg via OnSet, sview_any_mut writes silently
			uint32_t cfgSetCount = 0;
			wld.observer().event(ecs::ObserverEvent::OnSet).all<ViewSrcConfig>().on_each([&](ecs::Iter& it) {
				const auto ev = it.view<ecs::Entity>();
				GAIA_FOR(it.size()) {
					if (ev[i] == cfg)
						++cfgSetCount;
				}
			});

			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig&>(srcCfgOpt)
					.all<PositionSoA&>(srcCfgOpt)
					.all<PositionSparse&>(srcCfgOpt)
					.each([&](ecs::Iter& it) {
						auto cv = it.view_any_mut<ViewSrcConfig>(1);
						auto sv = it.view_any_mut<PositionSoA>(2);
						auto spv = it.view_any_mut<PositionSparse>(3);
						cv[0].scale += 3;
						const auto cur = (PositionSoA)sv[0];
						sv[0] = PositionSoA{cur.x + 1.0f, cur.y, cur.z};
						spv[0].x += 2.0f;
					});
			CHECK(wld.get<ViewSrcConfig>(cfg).scale == 20);
			CHECK(wld.get<PositionSoA>(cfg).x == 9.0f);
			CHECK(wld.get<PositionSparse>(cfg).x == 7.0f);
			CHECK(cfgSetCount == 1);

			make_query(twld, cached)
					.all<Position>()
					.all<ViewSrcConfig&>(srcCfgOpt)
					.all<PositionSoA&>(srcCfgOpt)
					.all<PositionSparse&>(srcCfgOpt)
					.each([&](ecs::Iter& it) {
						auto cv = it.sview_any_mut<ViewSrcConfig>(1);
						auto sv = it.sview_any_mut<PositionSoA>(2);
						auto spv = it.sview_any_mut<PositionSparse>(3);
						cv[0].scale += 5;
						const auto cur = (PositionSoA)sv[0];
						sv[0] = PositionSoA{cur.x + 2.0f, cur.y, cur.z};
						spv[0].x += 4.0f;
					});
			CHECK(wld.get<ViewSrcConfig>(cfg).scale == 25);
			CHECK(wld.get<PositionSoA>(cfg).x == 11.0f);
			CHECK(wld.get<PositionSparse>(cfg).x == 11.0f);
			CHECK(cfgSetCount == 1);

			// Fixed-source exact pair terms resolve via the term's pair id instead of plain payload type id
			const auto pairTgt = wld.add();
			const auto relCfg = wld.add<ViewSrcConfig>().entity;
			const auto relSoa = wld.add<PositionSoA>().entity;
			const auto relSparse = wld.add<PositionSparse>().entity;
			const auto pairCfg = ecs::Pair(relCfg, pairTgt);
			const auto pairSoa = ecs::Pair(relSoa, pairTgt);
			const auto pairSparse = ecs::Pair(relSparse, pairTgt);
			wld.add(cfg, pairCfg, ViewSrcConfig{41});
			wld.add(cfg, pairSoa, PositionSoA{21.0f, 22.0f, 23.0f});
			wld.add(cfg, pairSparse, PositionSparse{31.0f, 32.0f, 33.0f});

			uint32_t pairReadSeen = 0;
			make_query(twld, cached)
					.all<Position>()
					.all(pairCfg, srcCfgOpt)
					.all(pairSoa, srcCfgOpt)
					.all(pairSparse, srcCfgOpt)
					.each([&](ecs::Iter& it) {
						const auto pCfg = it.view_any<ViewSrcConfig>(1);
						const auto pSoa = it.view_any<PositionSoA>(2);
						const auto pSparse = it.view_any<PositionSparse>(3);
						GAIA_FOR(it.size()) {
							CHECK(pCfg[i].scale == 41);
							CHECK(pSoa[i].x == 21.0f);
							CHECK(pSparse[i].x == 31.0f);
							++pairReadSeen;
						}
					});
			CHECK(pairReadSeen == 2);

			uint32_t pairSetCount = 0;
			wld.observer().event(ecs::ObserverEvent::OnSet).all(pairCfg).on_each([&](ecs::Iter& it) {
				const auto ev = it.view<ecs::Entity>();
				GAIA_FOR(it.size()) {
					if (ev[i] == cfg)
						++pairSetCount;
				}
			});

			const auto srcCfgWriteOpt = ecs::QueryTermOptions{}.src(cfg).write();
			make_query(twld, cached)
					.all<Position>()
					.all(pairCfg, srcCfgWriteOpt)
					.all(pairSoa, srcCfgWriteOpt)
					.all(pairSparse, srcCfgWriteOpt)
					.each([&](ecs::Iter& it) {
						auto pCfg = it.view_any_mut<ViewSrcConfig>(1);
						auto pSoa = it.view_any_mut<PositionSoA>(2);
						auto pSparse = it.view_any_mut<PositionSparse>(3);
						pCfg[0].scale += 4;
						const auto cur = (PositionSoA)pSoa[0];
						pSoa[0] = PositionSoA{cur.x + 2.0f, cur.y, cur.z};
						pSparse[0].x += 3.0f;
					});
			CHECK(wld.get<ViewSrcConfig>(cfg, pairCfg).scale == 45);
			CHECK(wld.get<PositionSoA>(cfg, pairSoa).x == 23.0f);
			CHECK(wld.get<PositionSparse>(cfg, pairSparse).x == 34.0f);
			CHECK(pairSetCount == 1);
			// Plain ViewSrcConfig on cfg must stay untouched
			CHECK(wld.get<ViewSrcConfig>(cfg).scale == 25);

			make_query(twld, cached)
					.all<Position>()
					.all(pairCfg, srcCfgWriteOpt)
					.all(pairSoa, srcCfgWriteOpt)
					.all(pairSparse, srcCfgWriteOpt)
					.each([&](ecs::Iter& it) {
						auto pCfg = it.sview_any_mut<ViewSrcConfig>(1);
						auto pSoa = it.sview_any_mut<PositionSoA>(2);
						auto pSparse = it.sview_any_mut<PositionSparse>(3);
						pCfg[0].scale += 6;
						const auto cur = (PositionSoA)pSoa[0];
						pSoa[0] = PositionSoA{cur.x + 5.0f, cur.y, cur.z};
						pSparse[0].x += 7.0f;
					});
			CHECK(wld.get<ViewSrcConfig>(cfg, pairCfg).scale == 51);
			CHECK(wld.get<PositionSoA>(cfg, pairSoa).x == 28.0f);
			CHECK(wld.get<PositionSparse>(cfg, pairSparse).x == 41.0f);
			CHECK(pairSetCount == 1);
		}

		SUBCASE("Inherited dense and runtime DontFragment resolve per entity across shared archetype") {
			TestWorld twld;
			const auto travRel = wld.add();
			const auto rtArmorId = wld.add<ViewRuntimeDfValue>().entity;
			const auto denseArmorId = wld.add<ViewDenseInheritValue>().entity;
			wld.add(rtArmorId, ecs::DontFragment);
			wld.add(rtArmorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
			wld.add(denseArmorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto cfg = wld.add();
			const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);
			wld.add<ViewSrcConfig>(cfg, {5});

			const auto base1 = wld.prefab();
			wld.add<ViewRuntimeDfValue>(base1, {10});
			wld.add<ViewDenseInheritValue>(base1, {100});

			const auto base2 = wld.prefab();
			wld.add<ViewRuntimeDfValue>(base2, {20});
			wld.add<ViewDenseInheritValue>(base2, {200});

			// All three instances share the exact {Position} archetype (plus travRel on inst2/instOverride).
			const auto inst1 = wld.add();
			wld.add<Position>(inst1, {1.0f, 0.0f, 0.0f});
			wld.as(inst1, base1);

			const auto instOverride = wld.add();
			wld.add<Position>(instOverride, {2.0f, 0.0f, 0.0f});
			wld.as(instOverride, base1);
			wld.add<ViewRuntimeDfValue>(instOverride, {99});
			wld.add<ViewDenseInheritValue>(instOverride, {999});

			const auto inst2 = wld.add();
			wld.add<Position>(inst2, {3.0f, 0.0f, 0.0f});
			wld.as(inst2, base2);

			wld.add(instOverride, ecs::Pair(travRel, inst1));
			wld.add(inst2, ecs::Pair(travRel, inst1));

			// Mapped typed each (via .any<Scale>()) + unindexed view_any<T>()
			int rtSum = 0;
			int denseSum = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewRuntimeDfValue>()
					.all<ViewDenseInheritValue>()
					.any<Scale>()
					.each([&](const Position&, const ViewRuntimeDfValue& rt, const ViewDenseInheritValue& dn) {
						rtSum += rt.value;
						denseSum += dn.value;
					});
			CHECK(rtSum == 10 + 99 + 20);
			CHECK(denseSum == 100 + 999 + 200);

			int viewSum = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewRuntimeDfValue>()
					.all<ViewDenseInheritValue>()
					.any<Scale>()
					.each([&](ecs::Iter& it) {
						const auto rv = it.view_any<ViewRuntimeDfValue>();
						const auto dv = it.view_any<ViewDenseInheritValue>();
						GAIA_FOR(it.size()) {
							viewSum += rv[i].value + dv[i].value;
						}
					});
			CHECK(viewSum == (10 + 99 + 20) + (100 + 999 + 200));

			// Parallel & QueryWork with inherited + runtime DontFragment + .src(cfg)
			std::atomic<int> parSum{0};
			make_query(twld, cached)
					.all<Position>()
					.all<ViewRuntimeDfValue>()
					.all<ViewDenseInheritValue>()
					.all<ViewSrcConfig>(srcCfgOpt)
					.any<Scale>()
					.each(
							[&](const Position&, const ViewRuntimeDfValue& rt, const ViewDenseInheritValue& dn,
									const ViewSrcConfig& c) {
								parSum.fetch_add(rt.value + dn.value + c.scale, std::memory_order_relaxed);
							},
							ecs::QueryExecType::Parallel);
			CHECK(parSum.load() == (10 + 99 + 20) + (100 + 999 + 200) + 3 * 5);

			if (cached) {
				int workSum = 0;
				ecs::ExecPool pool(wld, 2);
				ecs::ExecScope scope(wld, {&pool, false});
				ecs::QueryWork work;
				auto qWork = wld.query()
												 .all<Position>()
												 .all<ViewRuntimeDfValue>()
												 .all<ViewDenseInheritValue>()
												 .all<ViewSrcConfig>(srcCfgOpt)
												 .any<Scale>();
				auto workFunc = [&](const Position&, const ViewRuntimeDfValue& rt, const ViewDenseInheritValue& dn,
														const ViewSrcConfig& c) {
					workSum += rt.value + dn.value + c.scale;
				};
				CHECK(work.prepare_typed<decltype(workFunc)>(qWork) == ecs::QueryJobStatus::Ready);
				work.run_range({0, work.batch_cnt()}, pool.worker(0), workFunc);
				CHECK(scope.commit());
				CHECK(workSum == (10 + 99 + 20) + (100 + 999 + 200) + 3 * 5);
			}

			// Traversal + sorted paths
			int travSum = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewRuntimeDfValue>()
					.order_by(travRel, ecs::TravOrder::Down)
					.each([&](const Position&, const ViewRuntimeDfValue& rt) {
						travSum += rt.value;
					});
			CHECK(travSum == 10 + 99 + 20);

			int sortedSum = 0;
			make_query(twld, cached)
					.all<Position>()
					.all<ViewRuntimeDfValue>()
					.sort_by<Position>(sortPosX)
					.each([&](const Position&, const ViewRuntimeDfValue& rt) {
						sortedSum += rt.value;
					});
			CHECK(sortedSum == 10 + 99 + 20);

			// arr() on inherited dense & runtime DontFragment
			cnt::darray<ViewRuntimeDfValue> rtArr;
			cnt::darray<ViewDenseInheritValue> dnArr;
			auto qArr =
					make_query(twld, cached).all<Position>().all<ViewRuntimeDfValue>().all<ViewDenseInheritValue>().any<Scale>();
			qArr.arr(rtArr);
			qArr.arr(dnArr);
			CHECK(rtArr.size() == 3);
			CHECK(dnArr.size() == 3);
			int arrRtSum = 0;
			for (const auto& r: rtArr)
				arrRtSum += r.value;
			int arrDnSum = 0;
			for (const auto& d: dnArr)
				arrDnSum += d.value;
			CHECK(arrRtSum == 10 + 99 + 20);
			CHECK(arrDnSum == 100 + 999 + 200);
		}

		SUBCASE("C++ component inheritance works via unindexed view_any, view_any_mut, and arr") {
			TestWorld twld;
			const auto baseId = wld.add<ViewInhBase>().entity;
			const auto derivedId = wld.add<ViewInhDerived>().entity;
			wld.as(derivedId, baseId);

			const auto eDerived = wld.add();
			wld.add<ViewInhDerived>(eDerived, {45, 7, {}});

			const auto eDirect = wld.add();
			wld.add<ViewInhBase>(eDirect, {15});

			make_query(twld, cached).all<ViewInhBase&>().any<Scale>().each([&](ecs::Iter& it) {
				auto bv = it.view_any_mut<ViewInhBase>();
				GAIA_FOR(it.size()) {
					bv[i].hp += 5;
				}
			});
			CHECK(wld.get<ViewInhDerived>(eDerived).hp == 50);
			CHECK(wld.get<ViewInhBase>(eDirect).hp == 20);

			int sum = 0;
			make_query(twld, cached).all<ViewInhBase>().any<Scale>().each([&](ecs::Iter& it) {
				const auto bv = it.view_any<ViewInhBase>();
				GAIA_FOR(it.size()) {
					sum += bv[i].hp;
				}
			});
			CHECK(sum == 70);

			cnt::darray<ViewInhBase> arr;
			make_query(twld, cached).all<ViewInhBase>().any<Scale>().arr(arr);
			CHECK(arr.size() == 2);
			CHECK(arr[0].hp + arr[1].hp == 70);
		}
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

TEST_CASE("Query - per-entity is(base) and sparse inherited predicates are not conflated by shared archetype") {
	auto make_query = [](TestWorld& twld, bool cached) {
		return cached ? twld.m_w.query() : twld.m_w.uquery();
	};

	auto run_case = [&](bool cached) {
		SUBCASE("all<DFTag>().is(base) with base and unrelated entity in the same archetype") {
			TestWorld twld;
			const auto base = wld.add();
			wld.add<Position>(base, {1.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(base);

			// Unrelated entity sharing the exact {Position} archetype with base.
			const auto other = wld.add();
			wld.add<Position>(other, {2.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(other);

			// Give base enough descendants so is(base) has more entities than DfInheritTag,
			// forcing direct-seed planning to seed from DfInheritTag and filter by is(base).
			GAIA_FOR(8) {
				const auto desc = wld.add();
				wld.as(desc, base);
			}

			auto q = make_query(twld, cached).all<DfInheritTag>().is(base);
			CHECK(q.count() == 1);
			CHECK_FALSE(q.empty());
			expect_exact_entities(q, {base});

			uint32_t visited = 0;
			q.each([&](ecs::Entity e) {
				CHECK(e == base);
				++visited;
			});
			CHECK(visited == 1);
		}

		SUBCASE("all<DFTag>().is(base) when unrelated entity precedes base in seed order") {
			TestWorld twld;
			const auto other = wld.add();
			wld.add<Position>(other, {1.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(other);

			const auto base = wld.add();
			wld.add<Position>(base, {2.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(base);

			GAIA_FOR(8) {
				const auto desc = wld.add();
				wld.as(desc, base);
			}

			auto q = make_query(twld, cached).all<DfInheritTag>().is(base);
			CHECK(q.count() == 1);
			expect_exact_entities(q, {base});
		}

		SUBCASE("all<DFTag>().all<SparseInherited>() with owner and unrelated entity in the same archetype") {
			TestWorld twld;
			const auto armorId = wld.add<DfInheritArmor>().entity;
			wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto owner = wld.add();
			wld.add<Position>(owner, {1.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(owner);
			wld.add<DfInheritArmor>(owner, {42});

			const auto other = wld.add();
			wld.add<Position>(other, {2.0f, 0.0f, 0.0f});
			wld.add<DfInheritTag>(other);

			// Give owner many descendants so DfInheritArmor has more matching entities than DfInheritTag.
			GAIA_FOR(8) {
				const auto desc = wld.add();
				wld.as(desc, owner);
			}

			auto q = make_query(twld, cached).all<DfInheritTag>().all<DfInheritArmor>();
			CHECK(q.count() == 1);
			expect_exact_entities(q, {owner});

			int sum = 0;
			q.each([&](const DfInheritArmor& a) {
				sum += a.value;
			});
			CHECK(sum == 42);
		}

		SUBCASE("is(base) paired with exclusive inherited relation respects child override") {
			TestWorld twld;
			const auto rel = wld.add();
			wld.add(rel, ecs::Exclusive);
			wld.add(rel, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
			const auto tgtA = wld.add();
			const auto tgtB = wld.add();
			const auto pairA = ecs::Pair(rel, tgtA);
			const auto pairB = ecs::Pair(rel, tgtB);

			const auto base = wld.add();
			wld.add(base, pairA);

			const auto childKeep = wld.add();
			wld.as(childKeep, base);

			const auto childOverride = wld.add();
			wld.as(childOverride, base);
			wld.add(childOverride, pairB);

			auto q = make_query(twld, cached).is(base).all(pairA);
			CHECK(q.count() == 2);
			expect_exact_entities(q, {base, childKeep});
		}
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

TEST_CASE("QueryCache - updates for derived archetypes, OnInstantiate policy toggles, and inherited owners") {
	SUBCASE("VM-matched cached queries register newly created C++ derived archetypes") {
		TestWorld twld;
		const auto baseId = wld.add<ViewInhBase>().entity;
		const auto derivedId = wld.add<ViewInhDerived>().entity;
		wld.as(derivedId, baseId);

		const auto rel = wld.add();
		const auto tgt = wld.add();

		// Prime cached queries BEFORE any ViewInhDerived archetype exists.
		// Using wildcard pair / OR terms forces VM matching in QueryInfo::register_archetype().
		auto qPair = wld.query().all<ViewInhBase>().all(ecs::Pair(rel, ecs::All));
		auto qOr = wld.query().all<ViewInhBase>().or_<Position>().or_<Acceleration>();
		CHECK(qPair.count() == 0);
		CHECK(qOr.count() == 0);

		const auto eDerived = wld.add();
		wld.add<ViewInhDerived>(eDerived, {77, 3, {}});
		wld.add<Position>(eDerived, {1.0f, 0.0f, 0.0f});
		wld.add(eDerived, ecs::Pair(rel, tgt));

		CHECK(qPair.count() == 1);
		expect_exact_entities(qPair, {eDerived});
		int pairHp = 0;
		qPair.each([&](const ViewInhBase& b) {
			pairHp += b.hp;
		});
		CHECK(pairHp == 77);

		CHECK(qOr.count() == 1);
		expect_exact_entities(qOr, {eDerived});
	}

	SUBCASE("Cached queries refresh when OnInstantiate Inherit policy is toggled on components and relations") {
		TestWorld twld;
		const auto armorId = wld.add<ViewDenseInheritValue>().entity;
		const auto rel = wld.add();
		const auto tgt = wld.add();
		const auto pair = ecs::Pair(rel, tgt);

		const auto base = wld.prefab();
		wld.add<ViewDenseInheritValue>(base, {33});
		wld.add(base, pair);

		const auto inst = wld.add();
		wld.add<Position>(inst, {1.0f, 0.0f, 0.0f});
		wld.as(inst, base);

		auto qComp = wld.query().all<Position>().all<ViewDenseInheritValue>().any<Scale>();
		auto qRel = wld.query().all<Position>().all(pair).any<Scale>();
		auto qRelWild = wld.query().all<Position>().all(ecs::Pair(rel, ecs::All)).any<Scale>();

		// Initially neither armorId nor rel has (OnInstantiate, Inherit).
		CHECK(qComp.count() == 0);
		CHECK(qRel.count() == 0);
		CHECK(qRelWild.count() == 0);

		// Enable (OnInstantiate, Inherit) while queries are already cached.
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
		wld.add(rel, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		CHECK(qComp.count() == 1);
		expect_exact_entities(qComp, {inst});
		int sum = 0;
		qComp.each([&](const Position&, const ViewDenseInheritValue& v) {
			sum += v.value;
		});
		CHECK(sum == 33);
		CHECK(qRel.count() == 1);
		CHECK(qRelWild.count() == 1);

		// Disable (OnInstantiate, Inherit) while queries are still cached.
		wld.del(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
		wld.del(rel, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		CHECK(qComp.count() == 0);
		CHECK(qRel.count() == 0);
		CHECK(qRelWild.count() == 0);
	}

	SUBCASE("Cached queries invalidate on transitive Is edits and owner component/archetype changes") {
		TestWorld twld;
		const auto armorId = wld.add<ViewDenseInheritValue>().entity;
		const auto dfArmorId = wld.add<DfInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
		wld.add(dfArmorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto grandBase = wld.prefab();
		wld.add<ViewDenseInheritValue>(grandBase, {50});
		wld.add<DfInheritArmor>(grandBase, {70});

		const auto mid = wld.prefab();
		const auto child = wld.add();
		wld.add<Position>(child, {1.0f, 0.0f, 0.0f});
		wld.as(child, mid);

		auto qDense = wld.query().all<Position>().all<ViewDenseInheritValue>().any<Scale>();
		auto qSparse = wld.query().all<Position>().all<DfInheritArmor>().any<Scale>();
		CHECK(qDense.count() == 0);
		CHECK(qSparse.count() == 0);

		// Link mid -> grandBase without changing child's archetype.
		wld.as(mid, grandBase);
		CHECK(qDense.count() == 1);
		CHECK(qSparse.count() == 1);
		int denseVal = 0;
		qDense.each([&](const Position&, const ViewDenseInheritValue& v) {
			denseVal = v.value;
		});
		CHECK(denseVal == 50);

		// Move grandBase to a different archetype while child keeps inheriting ViewDenseInheritValue.
		wld.add<Acceleration>(grandBase, {1.0f, 2.0f, 3.0f});
		wld.set<ViewDenseInheritValue>(grandBase) = {55};
		denseVal = 0;
		qDense.each([&](const Position&, const ViewDenseInheritValue& v) {
			denseVal = v.value;
		});
		CHECK(denseVal == 55);

		// Unlink mid -> grandBase without changing child's archetype.
		wld.del(mid, ecs::Pair(ecs::Is, grandBase));
		CHECK(qDense.count() == 0);
		CHECK(qSparse.count() == 0);

		// Add and remove inherited component directly on mid while qDense/qSparse are cached.
		wld.add<ViewDenseInheritValue>(mid, {88});
		wld.add<DfInheritArmor>(mid, {99});
		CHECK(qDense.count() == 1);
		CHECK(qSparse.count() == 1);
		wld.del<ViewDenseInheritValue>(mid);
		wld.del<DfInheritArmor>(mid);
		CHECK(qDense.count() == 0);
		CHECK(qSparse.count() == 0);
	}
}

TEST_CASE("Query - changed() tracks bound sparse typed each, arr consumption, derived fallbacks, and inherited owners") {
	auto make_query = [](TestWorld& twld, bool cached) {
		return cached ? twld.m_w.query() : twld.m_w.uquery();
	};

	auto run_case = [&](bool cached) {
		SUBCASE("Bound sparse typed each marks changed() for both fragmenting and DontFragment sparse storage") {
			TestWorld twld;
			const auto e0 = wld.add();
			wld.add<Position>(e0, {1.0f, 0.0f, 0.0f});
			wld.add<PositionSparse>(e0, {10.0f, 0.0f, 0.0f});
			wld.add<DfInheritArmor>(e0, {20});

			auto qChangedFrag = make_query(twld, cached).all<Position>().all<PositionSparse>().changed<PositionSparse>();
			auto qChangedDf = make_query(twld, cached).all<Position>().all<DfInheritArmor>().changed<DfInheritArmor>();

			// Consume initial creation changes.
			uint32_t seenFrag = 0;
			qChangedFrag.each([&](ecs::Entity) {
				++seenFrag;
			});
			CHECK(seenFrag == 1);
			CHECK(qChangedFrag.count() == 0);

			uint32_t seenDf = 0;
			qChangedDf.each([&](ecs::Entity) {
				++seenDf;
			});
			CHECK(seenDf == 1);
			CHECK(qChangedDf.count() == 0);

			// Mutate via bound sparse-store typed each (chunk path and EntitySeed path).
			make_query(twld, cached).all<Position>().all<PositionSparse&>().each([](const Position&, PositionSparse& sp) {
				sp.x += 1.0f;
			});
			CHECK(qChangedFrag.count() == 1);
			seenFrag = 0;
			qChangedFrag.each([&](ecs::Entity) {
				++seenFrag;
			});
			CHECK(seenFrag == 1);
			CHECK(qChangedFrag.count() == 0);

			make_query(twld, cached).all<DfInheritArmor&>().each([](DfInheritArmor& a) {
				a.value += 5;
			});
			CHECK(qChangedDf.count() == 1);
			seenDf = 0;
			qChangedDf.each([&](ecs::Entity) {
				++seenDf;
			});
			CHECK(seenDf == 1);
			CHECK(qChangedDf.count() == 0);

			// Also verify mapped bound sparse typed each (.any<Scale>()).
			make_query(twld, cached)
					.all<Position>()
					.all<PositionSparse&>()
					.any<Scale>()
					.each([](const Position&, PositionSparse& sp) {
						sp.x += 2.0f;
					});
			CHECK(qChangedFrag.count() == 1);
		}

		SUBCASE("Query::arr() consumes changed() state after returning changed entities") {
			TestWorld twld;
			const auto e0 = wld.add();
			wld.add<Position>(e0, {1.0f, 2.0f, 3.0f});

			auto qChanged = make_query(twld, cached).all<Position>().changed<Position>();
			cnt::darray<ecs::Entity> out;
			qChanged.arr(out);
			CHECK(out.size() == 1);
			CHECK(out[0] == e0);

			// Repeated arr() without any write must now be empty.
			out.clear();
			qChanged.arr(out);
			CHECK(out.empty());
			CHECK(qChanged.count() == 0);

			// After another write, arr() returns the entity once and consumes again.
			wld.set<Position>(e0) = {4.0f, 5.0f, 6.0f};
			qChanged.arr(out);
			CHECK(out.size() == 1);
			CHECK(out[0] == e0);

			out.clear();
			qChanged.arr(out);
			CHECK(out.empty());
		}

		SUBCASE("changed() detects modifications on inherited owners (dense and DontFragment)") {
			TestWorld twld;
			const auto denseId = wld.add<ViewDenseInheritValue>().entity;
			const auto dfId = wld.add<DfInheritArmor>().entity;
			wld.add(denseId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
			wld.add(dfId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

			const auto base = wld.prefab();
			wld.add<ViewDenseInheritValue>(base, {10});
			wld.add<DfInheritArmor>(base, {20});

			const auto child = wld.add();
			wld.add<Position>(child, {1.0f, 0.0f, 0.0f});
			wld.as(child, base);

			auto qDense =
					make_query(twld, cached).all<Position>().all<ViewDenseInheritValue>().changed<ViewDenseInheritValue>();
			auto qDf = make_query(twld, cached).all<Position>().all<DfInheritArmor>().changed<DfInheritArmor>();

			// Consume initial state.
			cnt::darray<ecs::Entity> seen;
			qDense.arr(seen);
			CHECK(seen.size() == 1);
			CHECK(seen[0] == child);
			CHECK(qDense.count() == 0);

			seen.clear();
			qDf.arr(seen);
			CHECK(seen.size() == 1);
			CHECK(seen[0] == child);
			CHECK(qDf.count() == 0);

			// Modifying the base updates changed() for inheriting children.
			wld.set<ViewDenseInheritValue>(base) = {99};
			CHECK(qDense.count() == 1);
			seen.clear();
			qDense.arr(seen);
			CHECK(seen.size() == 1);
			CHECK(seen[0] == child);
			CHECK(qDense.count() == 0);

			wld.set<DfInheritArmor>(base) = {88};
			CHECK(qDf.count() == 1);
			seen.clear();
			qDf.arr(seen);
			CHECK(seen.size() == 1);
			CHECK(seen[0] == child);
			CHECK(qDf.count() == 0);
		}

		SUBCASE("changed() resolves C++ derived component columns on source-term fallback") {
			TestWorld twld;
			const auto baseId = wld.add<ViewInhBase>().entity;
			const auto derivedId = wld.add<ViewInhDerived>().entity;
			wld.as(derivedId, baseId);

			const auto cfg = wld.add();
			wld.add<ViewSrcConfig>(cfg, {7});
			const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);

			const auto eDerived = wld.add();
			wld.add<ViewInhDerived>(eDerived, {12, 1, {}});

			auto qChanged = make_query(twld, cached)
													.all<ViewInhBase>()
													.all<ViewSrcConfig>(srcCfgOpt)
													.changed<ViewInhBase>();
			cnt::darray<ecs::Entity> seen;
			qChanged.arr(seen);
			CHECK(seen.size() == 1);
			CHECK(seen[0] == eDerived);
			CHECK(qChanged.count() == 0);

			// Mutate ViewInhDerived directly: changed<ViewInhBase>() must detect it via derived column fallback.
			wld.set<ViewInhDerived>(eDerived) = {25, 2, {}};
			CHECK(qChanged.count() == 1);
			seen.clear();
			qChanged.arr(seen);
			CHECK(seen.size() == 1);
			CHECK(seen[0] == eDerived);
			CHECK(qChanged.count() == 0);
		}
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

TEST_CASE("Query - typed mapped each with entity-filter terms only finalizes writes for matching rows") {
	auto make_query = [](TestWorld& twld, bool cached) {
		return cached ? twld.m_w.query() : twld.m_w.uquery();
	};

	auto run_case = [&](bool cached) {
		TestWorld twld;

		const auto eMatch = wld.add();
		wld.add<Position>(eMatch, {1.0f, 0.0f, 0.0f});
		wld.add<DfInheritTag>(eMatch);

		const auto eSkip = wld.add();
		wld.add<Position>(eSkip, {2.0f, 0.0f, 0.0f});

		const auto cfg = wld.add();
		wld.add<ViewSrcConfig>(cfg, {10});
		const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);

		cnt::darray<ecs::Entity> posSetEntities;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](ecs::Iter& it) {
			const auto entities = it.view<ecs::Entity>();
			GAIA_FOR(it.size()) {
				posSetEntities.push_back(entities[i]);
			}
		});

		uint32_t cfgSets = 0;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<ViewSrcConfig>().on_each([&](ecs::Iter& it) {
			cfgSets += it.size();
		});

		// Mapped serial each(): .any<Scale>() forces mapped chunk path; eMatch and eSkip share {Position}.
		make_query(twld, cached)
				.all<Position&>()
				.all<DfInheritTag>()
				.any<Scale>()
				.each([](Position& p) {
					p.x += 10.0f;
				});
		CHECK(posSetEntities.size() == 1);
		CHECK(posSetEntities[0] == eMatch);
		CHECK(wld.get<Position>(eMatch).x == 11.0f);
		CHECK(wld.get<Position>(eSkip).x == 2.0f);

		// Mapped parallel each() must also only fire OnSet for eMatch.
		posSetEntities.clear();
		make_query(twld, cached)
				.all<Position&>()
				.all<DfInheritTag>()
				.any<Scale>()
				.each(
						[](Position& p) {
							p.x += 5.0f;
						},
						ecs::QueryExecType::Parallel);
		CHECK(posSetEntities.size() == 1);
		CHECK(posSetEntities[0] == eMatch);
		CHECK(wld.get<Position>(eMatch).x == 16.0f);
		CHECK(wld.get<Position>(eSkip).x == 2.0f);

		// When zero rows in a chunk match the entity filter, neither row nor fixed-src OnSet should fire.
		posSetEntities.clear();
		wld.del<DfInheritTag>(eMatch);
		make_query(twld, cached)
				.all<Position&>()
				.all<DfInheritTag>()
				.all<ViewSrcConfig&>(srcCfgOpt)
				.any<Scale>()
				.each([](Position& p, ViewSrcConfig& c) {
					p.x += 1.0f;
					c.scale += 1;
				});
		CHECK(posSetEntities.empty());
		CHECK(cfgSets == 0);
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

TEST_CASE("Query - reparenting an Is base invalidates cached inherited Parent queries for the old parent") {
	const auto runCase = [](bool withObserver) {
		TestWorld twld;
		wld.add(ecs::Parent, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		if (withObserver) {
			wld.observer().event(ecs::ObserverEvent::OnAdd).all<Rotation>().on_each([](ecs::Iter&) {});
		}

		const auto parentA = wld.add();
		const auto parentB = wld.add();
		const auto base = wld.prefab();
		wld.parent(base, parentA);

		const auto inst = wld.add();
		wld.add<Position>(inst, {1.0f, 2.0f, 3.0f});
		wld.as(inst, base);

		auto qOld = wld.query().all<Position>().all(ecs::Pair(ecs::Parent, parentA)).any<Scale>();
		auto qNoOld = wld.query().all<Position>().no(ecs::Pair(ecs::Parent, parentA)).any<Scale>();
		auto qNew = wld.query().all<Position>().all(ecs::Pair(ecs::Parent, parentB)).any<Scale>();
		auto qWildTgt = wld.query().all<Position>().all(ecs::Pair(ecs::All, parentA)).any<Scale>();
		auto qNoWildTgt = wld.query().all<Position>().no(ecs::Pair(ecs::All, parentA)).any<Scale>();
		CHECK(qOld.count() == 1);
		CHECK(qNoOld.count() == 0);
		CHECK(qNew.count() == 0);
		CHECK(qWildTgt.count() == 1);
		CHECK(qNoWildTgt.count() == 0);

		wld.parent(base, parentB);
		CHECK(qOld.count() == 0);
		CHECK(qNoOld.count() == 1);
		CHECK(qNew.count() == 1);
		CHECK(qWildTgt.count() == 0);
		CHECK(qNoWildTgt.count() == 1);
	};

	SUBCASE("Without observers") {
		runCase(false);
	}
	SUBCASE("With observers") {
		runCase(true);
	}
	SUBCASE("Exact-pair inherit policy on displaced parent only") {
		TestWorld twld;
		const auto parentA = wld.add();
		const auto parentB = wld.add();
		const auto oldPair = ecs::Pair(ecs::Parent, parentA);

		const auto base = wld.prefab();
		wld.parent(base, parentA);
		wld.add(oldPair, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto inst = wld.add();
		wld.add<Position>(inst, {1.0f, 2.0f, 3.0f});
		wld.as(inst, base);

		auto qOld = wld.query().all<Position>().all(oldPair).any<Scale>();
		auto qNew = wld.query().all<Position>().all(ecs::Pair(ecs::Parent, parentB)).any<Scale>();
		CHECK(qOld.count() == 1);
		CHECK(qNew.count() == 0);

		wld.parent(base, parentB);
		CHECK(qOld.count() == 0);
		CHECK(qNew.count() == 0);
	}
}
