#include "test_common.h"

namespace {
	struct InhUnit {
		GAIA_INHERITABLE();
		int hp;
	};
	struct InhWarrior {
		int hp;
		int rage;
		double gear[3];
	};
	struct InhWizard {
		int hp;
		int mana;
	};
	struct InhElite {
		int hp;
		int rage;
		double gear[3];
		int rank;
	};
	struct InhNamed {
		GAIA_INHERITABLE();
		int hp;
		int rage;
		double gear[3];
	};
	struct InhPlain {
		int hp;
	};
	struct InhOther {
		int hp;
	};

	//! Registers the shared Unit hierarchy: Warrior and Wizard are Units.
	struct UnitHierarchy {
		ecs::Entity unit;
		ecs::Entity warrior;
		ecs::Entity wizard;

		explicit UnitHierarchy(ecs::World& w) {
			unit = w.add<InhUnit>().entity;
			warrior = w.add<InhWarrior>().entity;
			wizard = w.add<InhWizard>().entity;
			w.as(warrior, unit);
			w.as(wizard, unit);
		}
	};
} // namespace

TEST_CASE("Component inheritance - trait latches from the marker and is sticky") {
	TestWorld twld;

	const auto unit = wld.add<InhUnit>().entity;
	const auto plain = wld.add<InhPlain>().entity;
	CHECK(wld.has(unit, ecs::Inheritable));
	CHECK_FALSE(wld.has(plain, ecs::Inheritable));

	// Bare Requires keeps the trait attached
	wld.del(unit, ecs::Inheritable);
	CHECK(wld.has(unit, ecs::Inheritable));

	// Plain entities and runtime components accept the trait at runtime
	const auto tag = wld.add();
	wld.add(tag, ecs::Inheritable);
	CHECK(wld.has(tag, ecs::Inheritable));
}

TEST_CASE("Component inheritance - tag bases") {
	TestWorld twld;

	const auto living = wld.add();
	wld.add(living, ecs::Inheritable);
	const auto animal = wld.add();
	const auto plant = wld.add();
	wld.as(animal, living);
	wld.as(plant, living);

	auto q = wld.query().all(living);

	const auto cat = wld.add();
	wld.add(cat, animal);
	const auto tree = wld.add();
	wld.add(tree, plant);
	const auto rock = wld.add();
	wld.add<Position>(rock, {});

	CHECK(wld.has(cat, living));
	CHECK(wld.has(tree, living));
	CHECK_FALSE(wld.has(rock, living));
	CHECK(wld.has_direct(cat, living));
	CHECK(q.count() == 2);
	expect_exact_entities(q, {cat, tree});
	CHECK(wld.uquery().all(living).count() == 2);
	CHECK(wld.uquery().no(living).all<Position>().count() == 1);
}

TEST_CASE("Component inheritance - an Is edge without the trait keeps its meaning") {
	TestWorld twld;

	const auto plain = wld.add<InhPlain>().entity;
	const auto other = wld.add<InhOther>().entity;
	wld.as(other, plain);

	const auto e = wld.add();
	wld.add<InhOther>(e, {5});
	CHECK_FALSE(wld.has<InhPlain>(e));
	CHECK(wld.uquery().all<InhPlain>().count() == 0);
	CHECK(wld.is(other, plain));
}

TEST_CASE("Component inheritance - data base reads and writes through wider columns") {
	TestWorld twld;
	UnitHierarchy h(wld);

	cnt::darray<ecs::Entity> warriors;
	GAIA_FOR(8) {
		const auto e = wld.add();
		wld.add<InhWarrior>(e, {(int)i * 10, 100 + (int)i, {}});
		warriors.push_back(e);
	}
	const auto wizard = wld.add();
	wld.add<InhWizard>(wizard, {50, 9});
	const auto direct = wld.add();
	wld.add<InhUnit>(direct, {70});

	GAIA_EACH(warriors) {
		CHECK(wld.has<InhUnit>(warriors[i]));
		CHECK(wld.get<InhUnit>(warriors[i]).hp == (int)i * 10);
		CHECK(wld.get<InhUnit>(warriors[i], h.unit).hp == (int)i * 10);
		CHECK(wld.acc(warriors[i]).get<InhUnit>().hp == (int)i * 10);
	}
	CHECK(wld.get<InhUnit>(wizard).hp == 50);
	CHECK(wld.get<InhUnit>(direct).hp == 70);

	wld.set<InhUnit>(warriors[3]) = {333};
	wld.mut<InhUnit>(warriors[4]).hp = 444;
	wld.sset<InhUnit>(warriors[5]).hp = 555;
	wld.acc_mut(warriors[6]).set<InhUnit>(InhUnit{666});
	wld.set<InhUnit>(wizard) = {55};

	GAIA_EACH(warriors) {
		const auto& w = wld.get<InhWarrior>(warriors[i]);
		const int expected = i >= 3 && i <= 6 ? (int)i * 111 : (int)i * 10;
		CHECK(w.hp == expected);
		CHECK(w.rage == 100 + (int)i);
	}
	CHECK(wld.get<InhWizard>(wizard).hp == 55);
	CHECK(wld.get<InhWizard>(wizard).mana == 9);

	// Raw access reports the base payload over the derived column
	const auto raw = wld.get_raw(warriors[7], h.unit);
	CHECK(raw.size == sizeof(InhUnit));
	if (raw.data != nullptr) {
		const auto* pUnit = (const InhUnit*)raw.data;
		CHECK(pUnit->hp == 70);
	}
}

TEST_CASE("Component inheritance - first derived id in archetype order supplies the base") {
	TestWorld twld;
	UnitHierarchy h(wld);
	CHECK(h.warrior.id() < h.wizard.id());

	const auto both = wld.add();
	wld.add<InhWarrior>(both, {1, 0, {}});
	wld.add<InhWizard>(both, {2, 0});
	CHECK(wld.get<InhUnit>(both).hp == 1);

	// A directly stored base wins over derived ones
	const auto withDirect = wld.add();
	wld.add<InhUnit>(withDirect, {3});
	wld.add<InhWarrior>(withDirect, {1, 0, {}});
	CHECK(wld.get<InhUnit>(withDirect).hp == 3);
	CHECK(wld.get<InhWarrior>(withDirect).hp == 1);
	CHECK(wld.uquery().all<InhUnit>().count() == 2);

	// Once a derived component provides the base, adding the base with a value writes through the derived column
	const auto derivedFirst = wld.add();
	wld.add<InhWarrior>(derivedFirst, {1, 0, {}});
	wld.add<InhUnit>(derivedFirst, {4});
	CHECK(wld.get<InhWarrior>(derivedFirst).hp == 4);
}

TEST_CASE("Component inheritance - chains provide every inheritable base") {
	TestWorld twld;
	UnitHierarchy h(wld);
	const auto named = wld.add<InhNamed>().entity;
	const auto elite = wld.add<InhElite>().entity;
	wld.as(elite, h.warrior);
	wld.as(elite, named);

	const auto e = wld.add();
	wld.add<InhElite>(e, {7, 8, {}, 9});
	CHECK(wld.has<InhUnit>(e));
	CHECK(wld.has<InhNamed>(e));
	// Warrior is not inheritable, so Elite does not count as a Warrior
	CHECK_FALSE(wld.has<InhWarrior>(e));
	CHECK(wld.get<InhUnit>(e).hp == 7);
	CHECK(wld.get<InhNamed>(e).rage == 8);
	CHECK(wld.uquery().all<InhUnit>().all<InhNamed>().count() == 1);
}

TEST_CASE("Component inheritance - cached and uncached queries") {
	TestWorld twld;
	UnitHierarchy h(wld);

	auto qBefore = wld.query().all<InhUnit>();
	auto qNo = wld.query().no<InhUnit>().all<Position>();
	(void)qBefore.count();
	(void)qNo.count();

	const auto warrior = wld.add();
	wld.add<InhWarrior>(warrior, {1, 0, {}});
	wld.add<Position>(warrior, {});
	const auto wizard = wld.add();
	wld.add<InhWizard>(wizard, {2, 0});
	const auto direct = wld.add();
	wld.add<InhUnit>(direct, {3});
	const auto none = wld.add();
	wld.add<Position>(none, {});

	auto qAfter = wld.query().all<InhUnit>();
	CHECK(qBefore.count() == 3);
	CHECK(qAfter.count() == 3);
	expect_exact_entities(qBefore, {warrior, wizard, direct});
	CHECK(qNo.count() == 1);
	expect_exact_entities(qNo, {none});
	CHECK(wld.uquery().all<InhUnit>().count() == 3);
	CHECK(wld.uquery().or_<InhUnit>().or_<Position>().count() == 4);
	CHECK(wld.uquery().all<InhWarrior>().count() == 1);

	int sum = 0;
	qBefore.each([&](ecs::Iter& it) {
		auto entities = it.view<ecs::Entity>();
		GAIA_EACH(entities) sum += wld.get<InhUnit>(entities[i]).hp;
	});
	CHECK(sum == 6);
}

TEST_CASE("Component inheritance - writes through either id bump the shared column version") {
	TestWorld twld;
	UnitHierarchy h(wld);

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});

	auto qUnit = wld.query().all<InhUnit>().changed<InhUnit>();
	auto qWarrior = wld.query().all<InhWarrior>().changed<InhWarrior>();
	const auto rows = [](ecs::Query& q) {
		uint32_t cnt = 0;
		q.each([&](ecs::Iter& it) {
			cnt += it.size();
		});
		return cnt;
	};
	// The first run always reports
	CHECK(rows(qUnit) == 1);
	CHECK(rows(qWarrior) == 1);
	CHECK(rows(qUnit) == 0);
	CHECK(rows(qWarrior) == 0);

	wld.set<InhWarrior>(e) = {2, 0, {}};
	CHECK(rows(qUnit) == 1);
	CHECK(rows(qWarrior) == 1);
	CHECK(rows(qUnit) == 0);
	CHECK(rows(qWarrior) == 0);

	wld.set<InhUnit>(e) = {3};
	CHECK(rows(qUnit) == 1);
	CHECK(rows(qWarrior) == 1);
}

TEST_CASE("Component inheritance - structural rules") {
	TestWorld twld;
	UnitHierarchy h(wld);

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 2, {}});

	// Adding a base the entity already provides is a no-op
	wld.add<InhUnit>(e);
	CHECK(wld.has<InhWarrior>(e));
	CHECK_FALSE(wld.has_direct(e, ecs::Pair(ecs::Is, h.unit)));
	CHECK(wld.get<InhUnit>(e).hp == 1);
	CHECK(wld.get<InhWarrior>(e).rage == 2);
	CHECK(wld.uquery().all<InhUnit>().count() == 1);

	// Removing a base supplied by a derived id is a no-op
	wld.del<InhUnit>(e);
	CHECK(wld.has<InhUnit>(e));
	CHECK(wld.has<InhWarrior>(e));

	// Removing the derived id removes the base
	wld.del<InhWarrior>(e);
	CHECK_FALSE(wld.has<InhUnit>(e));
	CHECK(wld.uquery().all<InhUnit>().count() == 0);

	// A directly stored base is removed normally
	wld.add<InhUnit>(e, {4});
	wld.add<InhWarrior>(e, {5, 0, {}});
	wld.del<InhUnit>(e);
	CHECK(wld.has<InhUnit>(e));
	CHECK(wld.get<InhUnit>(e).hp == 5);
}

TEST_CASE("Component inheritance - command buffers") {
	TestWorld twld;
	UnitHierarchy h(wld);

	const auto e = wld.add();
	{
		ecs::CommandBufferST cb(wld);
		cb.add<InhWarrior>(e, {1, 2, {}});
		cb.add<Position>(e, {});
		cb.commit();
	}
	CHECK(wld.has<InhUnit>(e));

	{
		ecs::CommandBufferST cb(wld);
		cb.add<InhUnit>(e);
		cb.del<Position>(e);
		cb.commit();
	}
	CHECK(wld.has<InhWarrior>(e));
	CHECK(wld.get<InhUnit>(e).hp == 1);

	{
		ecs::CommandBufferST cb(wld);
		cb.set<InhUnit>(e, {9});
		cb.del<InhUnit>(e);
		cb.add<Position>(e, {});
		cb.commit();
	}
	CHECK(wld.has<InhUnit>(e));
	CHECK(wld.has<InhWarrior>(e));
	CHECK(wld.get<InhWarrior>(e).hp == 9);
	CHECK(wld.get<InhWarrior>(e).rage == 2);
}

TEST_CASE("Component inheritance - runtime components") {
	TestWorld twld;

	ecs::ComponentDesc baseDesc{};
	baseDesc.name = "Inh_Runtime_Base";
	baseDesc.size = 4;
	baseDesc.alig = 4;
	const auto base = wld.add(baseDesc).entity;
	wld.add(base, ecs::Inheritable);

	ecs::ComponentDesc derivedDesc{};
	derivedDesc.name = "Inh_Runtime_Derived";
	derivedDesc.size = 12;
	derivedDesc.alig = 4;
	const auto derived = wld.add(derivedDesc).entity;
	wld.as(derived, base);

	cnt::darray<ecs::Entity> entities;
	GAIA_FOR(4) {
		const auto e = wld.add();
		wld.add(e, derived);
		const uint32_t payload[3] = {i, 100 + i, 200 + i};
		wld.acc_mut(e).set_raw(derived, payload, sizeof(payload));
		entities.push_back(e);
	}

	GAIA_EACH(entities) {
		CHECK(wld.has(entities[i], base));
		const auto raw = wld.get_raw(entities[i], base);
		CHECK(raw.size == 4);
		if (raw.data != nullptr)
			CHECK(*(const uint32_t*)raw.data == i);
	}

	const uint32_t value = 77;
	wld.acc_mut(entities[2]).set_raw(base, &value, sizeof(value));
	const auto raw = wld.get_raw(entities[2], derived);
	if (raw.data != nullptr) {
		const auto* pData = (const uint32_t*)raw.data;
		CHECK(pData[0] == 77);
		CHECK(pData[1] == 102);
	}
	CHECK(wld.uquery().all(base).count() == 4);
}

TEST_CASE("Component inheritance - removing edges and deleting bases") {
	TestWorld twld;
	UnitHierarchy h(wld);

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});
	const auto w = wld.add();
	wld.add<InhWizard>(w, {2, 0});
	auto q = wld.query().all<InhUnit>();
	CHECK(q.count() == 2);

	// Removing the edge stops the derived component from providing the base
	wld.del(h.wizard, ecs::Pair(ecs::Is, h.unit));
	CHECK_FALSE(wld.has<InhUnit>(w));
	CHECK(q.count() == 1);
	expect_exact_entities(q, {e});

	// Deleting the base drops it everywhere
	wld.del(h.unit);
	CHECK(wld.has<InhWarrior>(e));
	CHECK_FALSE(wld.has(e, h.unit));
	CHECK(q.count() == 0);
	CHECK(wld.uquery().all<InhWarrior>().count() == 1);
	wld.update();
	CHECK_FALSE(wld.has(e, h.unit));
	CHECK(q.count() == 0);
}

TEST_CASE("Component inheritance - snapshot round trip") {
	ecs::World in;
	const auto unit = in.add<InhUnit>().entity;
	const auto warrior = in.add<InhWarrior>().entity;
	in.as(warrior, unit);
	const auto living = in.add();
	in.name(living, "Living");
	in.add(living, ecs::Inheritable);
	const auto animal = in.add();
	in.name(animal, "Animal");
	in.as(animal, living);

	const auto e = in.add();
	in.name(e, "E");
	in.add<InhWarrior>(e, {11, 12, {}});
	in.add(e, animal);

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	TestWorld twld;
	(void)wld.add<InhUnit>();
	(void)wld.add<InhWarrior>();
	CHECK(wld.load(buffer));

	const auto loaded = wld.get("E");
	const auto loadedLiving = wld.get("Living");
	CHECK(wld.has<InhUnit>(loaded));
	CHECK(wld.has(loaded, loadedLiving));
	CHECK(wld.get<InhUnit>(loaded).hp == 11);
	CHECK(wld.uquery().all<InhUnit>().count() == 1);
	auto q = wld.query().all<InhUnit>().all(loadedLiving);
	CHECK(q.count() == 1);

	// New entities created after load use the restored hierarchy
	const auto fresh = wld.add();
	wld.add<InhWarrior>(fresh, {5, 0, {}});
	CHECK(wld.get<InhUnit>(fresh).hp == 5);
	CHECK(wld.uquery().all<InhUnit>().count() == 2);

#if GAIA_JSON_ENABLED
	// JSON snapshots restore the same hierarchy
	bool okJson = false;
	const auto json = in.save_json(okJson);
	CHECK(okJson);
	TestWorld twldJson;
	auto& wj = twldJson.m_w;
	(void)wj.add<InhUnit>();
	(void)wj.add<InhWarrior>();
	CHECK(wj.load_json(json));
	const auto loadedJson = wj.get("E");
	CHECK(wj.has<InhUnit>(loadedJson));
	CHECK(wj.has(loadedJson, wj.get("Living")));
	CHECK(wj.get<InhUnit>(loadedJson).hp == 11);
	CHECK(wj.uquery().all<InhUnit>().count() == 1);
#endif
}

TEST_CASE("Component inheritance - typed iteration over mixed column widths") {
	TestWorld twld;
	UnitHierarchy h(wld);

	int64_t expected = 0;
	GAIA_FOR(300) {
		const auto e = wld.add();
		if (i % 3 == 0)
			wld.add<InhUnit>(e, {(int)i});
		else if (i % 3 == 1)
			wld.add<InhWarrior>(e, {(int)i, 7, {}});
		else
			wld.add<InhWizard>(e, {(int)i, 9});
		wld.add<Position>(e, {1.0f, 0, 0});
		expected += i;
	}

	auto q = wld.query().all<InhUnit>();
	auto qMut = wld.query().all<InhUnit&>();

	int64_t sum = 0;
	q.each([&](const InhUnit& u) {
		sum += u.hp;
	});
	CHECK(sum == expected);

	sum = 0;
	wld.query().all<InhUnit>().all<Position>().each([&](const InhUnit& u, const Position& p) {
		sum += u.hp + (int64_t)p.x - 1;
	});
	CHECK(sum == expected);

	qMut.each([&](InhUnit& u) {
		u.hp += 1;
	});
	sum = 0;
	q.each([&](InhUnit u) {
		sum += u.hp;
	});
	CHECK(sum == expected + 300);

	qMut.each([&](ecs::Iter& it) {
		auto v = it.view_mut<InhUnit>();
		GAIA_EACH(v) v[i].hp -= 1;
	});

	const auto viewSum = [&](auto&& getView) {
		int64_t total = 0;
		q.each([&](ecs::Iter& it) {
			auto v = getView(it);
			GAIA_EACH(v) total += v[i].hp;
		});
		return total;
	};
	CHECK(viewSum([](ecs::Iter& it) {
					return it.view<InhUnit>();
				}) == expected);
	CHECK(viewSum([](ecs::Iter& it) {
					return it.view<InhUnit>(0);
				}) == expected);
	CHECK(viewSum([](ecs::Iter& it) {
					return it.view_any<InhUnit>();
				}) == expected);
	CHECK(viewSum([](ecs::Iter& it) {
					return it.view_any<InhUnit>(0);
				}) == expected);

	int64_t silent = 0;
	qMut.each([&](ecs::Iter& it) {
		auto v = it.sview_mut<InhUnit>();
		GAIA_EACH(v) silent += v[i].hp;
	});
	CHECK(silent == expected);

	// Writes through the base never touch the rest of the derived payload
	int64_t rage = 0;
	int64_t mana = 0;
	wld.query().all<InhWarrior>().each([&](const InhWarrior& w) {
		rage += w.rage;
	});
	wld.query().all<InhWizard>().each([&](const InhWizard& w) {
		mana += w.mana;
	});
	CHECK(rage == 7 * 100);
	CHECK(mana == 9 * 100);
}

TEST_CASE("Component inheritance - raw iteration and sorting") {
	TestWorld twld;
	UnitHierarchy h(wld);

	GAIA_FOR(50) {
		const auto e = wld.add();
		if ((i & 1) != 0)
			wld.add<InhUnit>(e, {100 - (int)i});
		else
			wld.add<InhWarrior>(e, {100 - (int)i, 3, {}});
	}

	int64_t sum = 0;
	uint32_t payloadSize = 0;
	wld.query().all<InhUnit>().each([&](ecs::Iter& it) {
		auto v = it.view_raw(0);
		GAIA_EACH(v) {
			sum += *(const int*)v[i].data;
			payloadSize = v[i].size;
		}
	});
	CHECK(sum == 3775);
	CHECK(payloadSize == sizeof(InhUnit));

	auto qSorted = wld.query().all<InhUnit>().sort_by(h.unit, [](const ecs::World&, const void* a, const void* b) {
		return ((const InhUnit*)a)->hp - ((const InhUnit*)b)->hp;
	});
	int prev = -1;
	uint32_t outOfOrder = 0;
	uint32_t rows = 0;
	qSorted.each([&](const InhUnit& u) {
		if (u.hp < prev)
			++outOfOrder;
		prev = u.hp;
		++rows;
	});
	CHECK(rows == 50);
	CHECK(outOfOrder == 0);
}

TEST_CASE("Component inheritance - plans, grouping, parallel each and arr") {
	using PlanMode = ecs::detail::QueryImpl::QueryPlanMode;

	TestWorld twld;
	UnitHierarchy h(wld);
	const auto team = wld.add();
	const auto red = wld.add();
	const auto blue = wld.add();

	int64_t expected = 0;
	int64_t expectedRed = 0;
	GAIA_FOR(3000) {
		const auto e = wld.add();
		if (i % 3 == 0)
			wld.add<InhUnit>(e, {(int)i});
		else if (i % 3 == 1)
			wld.add<InhWarrior>(e, {(int)i, 7, {}});
		else
			wld.add<InhWizard>(e, {(int)i, 9});
		const bool isRed = (i & 1) != 0;
		wld.add(e, ecs::Pair(team, isRed ? red : blue));
		expected += i;
		if (isRed)
			expectedRed += i;
	}

	// Mixed column widths keep the direct dense plan
	auto q = wld.query().all<InhUnit>();
	CHECK(q.test_typed_plan([](const InhUnit&) {}).mode == PlanMode::DirectDense);

	std::atomic<int64_t> parallelSum{0};
	q.each(
			[&](const InhUnit& u) {
				parallelSum.fetch_add(u.hp, std::memory_order_relaxed);
			},
			ecs::QueryExecType::Parallel);
	CHECK(parallelSum.load() == expected);

	auto qMut = wld.query().all<InhUnit&>();
	qMut.each(
			[](InhUnit& u) {
				u.hp += 2;
			},
			ecs::QueryExecType::Parallel);
	int64_t sum = 0;
	q.each([&](const InhUnit& u) {
		sum += u.hp;
	});
	CHECK(sum == expected + 2 * 3000);
	qMut.each([](InhUnit& u) {
		u.hp -= 2;
	});

	int64_t redSum = 0;
	uint32_t redRows = 0;
	auto qGrouped = wld.query().all<InhUnit>().group_by(team);
	qGrouped.group_id(red).each([&](const InhUnit& u) {
		redSum += u.hp;
		++redRows;
	});
	CHECK(redSum == expectedRed);
	CHECK(redRows == 1500);

	cnt::darr<InhUnit> values;
	q.arr(values);
	CHECK(values.size() == 3000);
	int64_t arrSum = 0;
	GAIA_EACH(values) arrSum += values[i].hp;
	CHECK(arrSum == expected);
}

TEST_CASE("Component inheritance - prefab instances") {
	SUBCASE("a derived component using the Inherit policy lends its base") {
		TestWorld twld;
		UnitHierarchy h(wld);
		wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
		auto qCached = wld.query().all<InhUnit>();

		const auto prefab = wld.prefab();
		wld.add<InhWarrior>(prefab, {42, 5, {}});
		const auto inst = wld.instantiate(prefab);
		const auto plain = wld.add();
		wld.add<InhUnit>(plain, {1});

		CHECK(wld.has<InhWarrior>(inst));
		CHECK(wld.has<InhUnit>(inst));
		CHECK_FALSE(wld.has_direct(inst, h.unit));
		CHECK(wld.get<InhUnit>(inst).hp == 42);

		int64_t sum = 0;
		uint32_t rows = 0;
		wld.query().all<InhUnit>().each([&](const InhUnit& u) {
			sum += u.hp;
			++rows;
		});
		CHECK(rows == 2);
		CHECK(sum == 43);
		CHECK(qCached.count() == 2);
		CHECK(wld.uquery().all<InhUnit>().count() == 2);
	}

	SUBCASE("a directly stored base follows only its own policy") {
		TestWorld twld;
		UnitHierarchy h(wld);
		wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto prefab = wld.prefab();
		wld.add<InhUnit>(prefab, {7});
		const auto inst = wld.instantiate(prefab);
		CHECK(wld.has_direct(inst, h.unit));

		wld.del<InhUnit>(inst);
		CHECK_FALSE(wld.has<InhUnit>(inst));
		CHECK(wld.query().all<InhUnit>().count() == 0);
		CHECK(wld.uquery().all<InhUnit>().count() == 0);
	}

	SUBCASE("a base using the Inherit policy over a copied derived component") {
		TestWorld twld;
		UnitHierarchy h(wld);
		wld.add(h.unit, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto prefab = wld.prefab();
		wld.add<InhWarrior>(prefab, {9, 1, {}});
		const auto inst = wld.instantiate(prefab);
		CHECK(wld.has_direct(inst, h.warrior));
		CHECK(wld.has<InhUnit>(inst));
		CHECK(wld.get<InhUnit>(inst).hp == 9);
		CHECK(wld.query().all<InhUnit>().count() == 1);
	}
}

TEST_CASE("Component inheritance - observers follow membership") {
	TestWorld twld;
	UnitHierarchy h(wld);

	uint32_t added = 0;
	uint32_t removed = 0;
	const auto onAdd = wld.observer()
												 .event(ecs::ObserverEvent::OnAdd)
												 .all<InhUnit>()
												 .on_each([&](ecs::Iter& it) {
													 added += it.size();
												 })
												 .entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<InhUnit>()
			.on_each([&](ecs::Iter& it) {
				removed += it.size();
			})
			.entity();

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 2, {}});
	CHECK(added == 1);

	// Membership does not change for a second provider, a no-op add of the base or an unrelated id
	wld.add<InhWizard>(e, {3, 4});
	wld.add<InhUnit>(e);
	wld.add<Position>(e);
	CHECK(added == 1);
	CHECK(removed == 0);

	// The base leaves with its last provider
	wld.del<InhWarrior>(e);
	CHECK(removed == 0);
	wld.del<InhWizard>(e);
	CHECK(removed == 1);

	// Removing a stored base that a derived column still supplies changes nothing
	const auto direct = wld.add();
	wld.add<InhUnit>(direct, {5});
	CHECK(added == 2);
	wld.add<InhWarrior>(direct, {6, 0, {}});
	CHECK(added == 2);
	wld.del<InhUnit>(direct);
	CHECK(removed == 1);

	// Command buffers, observed copies and instances report the base like direct adds
	{
		ecs::CommandBufferST cb(wld);
		const auto deferred = wld.add();
		cb.add<InhWarrior>(deferred, InhWarrior{1, 1, {}});
		cb.commit();
	}
	CHECK(added == 3);
	(void)wld.copy_ext(direct);
	CHECK(added == 4);
	const auto prefab = wld.prefab();
	wld.add<InhWizard>(prefab, {1, 1});
	(void)wld.instantiate(prefab);
	CHECK(added == 5);

	// Deleting entities reports the base they held through derived columns
	wld.del(direct);
	CHECK(removed == 2);

	// Observers can go away after derived archetypes exist without unbalancing the archetype counters
	wld.del(onAdd);
	const auto later = wld.add();
	wld.add<InhWarrior>(later, {1, 0, {}});
	wld.del<InhWarrior>(later);
	CHECK(added == 5);
	CHECK(removed == 3);
}

TEST_CASE("Component inheritance - multi-term observers follow membership") {
	TestWorld twld;
	UnitHierarchy h(wld);

	uint32_t entered = 0;
	uint32_t left = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.no<Position>()
			.on_each([&](ecs::Iter& it) {
				entered += it.size();
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<InhUnit>()
			.no<Position>()
			.on_each([&](ecs::Iter& it) {
				left += it.size();
			})
			.entity();

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});
	CHECK(entered == 1);
	wld.add<Position>(e);
	CHECK(left == 1);
	wld.del<Position>(e);
	CHECK(entered == 2);
	wld.del<InhWarrior>(e);
	CHECK(left == 2);
}

TEST_CASE("Component inheritance - OnSet follows the written column") {
	TestWorld twld;
	UnitHierarchy h(wld);

	uint32_t unitSets = 0;
	uint32_t warriorSets = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<InhUnit>()
			.on_each([&](ecs::Iter& it) {
				unitSets += it.size();
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<InhWarrior>()
			.on_each([&](ecs::Iter& it) {
				warriorSets += it.size();
			})
			.entity();

	// One column carries both ids, so a write through either is a write of both
	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});
	wld.set<InhWarrior>(e) = {2, 0, {}};
	CHECK(unitSets == 1);
	CHECK(warriorSets == 1);
	wld.set<InhUnit>(e) = {3};
	CHECK(unitSets == 2);
	CHECK(warriorSets == 2);

	// A directly stored base has its own column
	const auto both = wld.add();
	wld.add<InhUnit>(both, {1});
	wld.add<InhWarrior>(both, {1, 0, {}});
	wld.set<InhWarrior>(both) = {4, 0, {}};
	CHECK(unitSets == 2);
	CHECK(warriorSets == 3);
	wld.set<InhUnit>(both) = {5};
	CHECK(unitSets == 3);
	CHECK(warriorSets == 3);
}

#if GAIA_ENABLE_ADD_DEL_HOOKS
namespace {
	uint32_t g_inhWarriorAddHooks = 0;
	uint32_t g_inhWarriorDelHooks = 0;
	uint32_t g_inhUnitAddHooks = 0;
	uint32_t g_inhUnitDelHooks = 0;
} // namespace

TEST_CASE("Component inheritance - hooks see stored ids while observers see membership") {
	TestWorld twld;
	UnitHierarchy h(wld);
	g_inhWarriorAddHooks = g_inhWarriorDelHooks = g_inhUnitAddHooks = g_inhUnitDelHooks = 0;

	auto& warriorHooks = ecs::ComponentCache::hooks(wld.add<InhWarrior>());
	warriorHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhWarriorAddHooks;
	};
	warriorHooks.func_del = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhWarriorDelHooks;
	};
	auto& unitHooks = ecs::ComponentCache::hooks(wld.add<InhUnit>());
	unitHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhUnitAddHooks;
	};
	unitHooks.func_del = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhUnitDelHooks;
	};

	uint32_t unitAdds = 0;
	uint32_t unitDels = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.on_each([&](ecs::Iter& it) {
				unitAdds += it.size();
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<InhUnit>()
			.on_each([&](ecs::Iter& it) {
				unitDels += it.size();
			})
			.entity();

	uint32_t bothAdds = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.all<InhWarrior>()
			.on_each([&](ecs::Iter& it) {
				bothAdds += it.size();
			})
			.entity();

	// Hooks belong to the stored component. Observers of the base follow membership.
	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});
	CHECK(g_inhWarriorAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(unitAdds == 1);
	CHECK(bothAdds == 1);

	wld.del<InhWarrior>(e);
	CHECK(g_inhWarriorDelHooks == 1);
	CHECK(g_inhUnitDelHooks == 0);
	CHECK(unitDels == 1);

	// Value-less adds run both hooks and observers inside one commit_move_bases()
	const auto eValueless = wld.add();
	wld.add<InhWarrior>(eValueless);
	CHECK(g_inhWarriorAddHooks == 2);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(unitAdds == 2);
	CHECK(bothAdds == 2);

	const auto eBuilt = wld.add();
	wld.build(eBuilt).add<InhWarrior>();
	CHECK(g_inhWarriorAddHooks == 3);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(unitAdds == 3);
	CHECK(bothAdds == 3);

	// A directly stored base runs its own hooks
	wld.add<InhUnit>(e, {2});
	CHECK(g_inhUnitAddHooks == 1);
	CHECK(unitAdds == 4);
	wld.del<InhUnit>(e);
	CHECK(g_inhUnitDelHooks == 1);
	CHECK(unitDels == 2);

	warriorHooks.func_add = nullptr;
	warriorHooks.func_del = nullptr;
	unitHooks.func_add = nullptr;
	unitHooks.func_del = nullptr;
}

TEST_CASE("Component inheritance - prefab instantiation skips add hooks for non-stored bases") {
	TestWorld twld;
	UnitHierarchy h(wld);
	g_inhWarriorAddHooks = g_inhUnitAddHooks = 0;

	auto& warriorHooks = ecs::ComponentCache::hooks(wld.add<InhWarrior>());
	warriorHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhWarriorAddHooks;
	};
	auto& unitHooks = ecs::ComponentCache::hooks(wld.add<InhUnit>());
	unitHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhUnitAddHooks;
	};

	uint32_t unitAdds = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.on_each([&](ecs::Iter& it) {
				unitAdds += it.size();
			})
			.entity();

	const auto prefab = wld.prefab();
	wld.add<InhWarrior>(prefab, {11, 22, {}});
	g_inhWarriorAddHooks = 0;
	g_inhUnitAddHooks = 0;
	unitAdds = 0;

	const auto inst = wld.instantiate(prefab);
	CHECK(wld.get<InhUnit>(inst).hp == 11);
	CHECK(g_inhWarriorAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(unitAdds == 1);

	cnt::darray<ecs::Entity> batch;
	wld.instantiate_n(prefab, 3, [&](ecs::Entity e) {
		batch.push_back(e);
	});
	CHECK(batch.size() == 3);
	CHECK(g_inhWarriorAddHooks == 4);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(unitAdds == 4);

	const auto syncPrefab = wld.prefab();
	const auto s0 = wld.instantiate(syncPrefab);
	const auto s1 = wld.instantiate(syncPrefab);
	wld.add<InhWarrior>(syncPrefab, {33, 44, {}});
	g_inhWarriorAddHooks = 0;
	g_inhUnitAddHooks = 0;
	unitAdds = 0;
	CHECK(wld.sync(syncPrefab) == 2);
	CHECK(wld.get<InhUnit>(s0).hp == 33);
	CHECK(wld.get<InhUnit>(s1).hp == 33);
	CHECK(g_inhWarriorAddHooks == 2);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(unitAdds == 2);

	warriorHooks.func_add = nullptr;
	unitHooks.func_add = nullptr;
}
#endif

TEST_CASE("Component inheritance - OnSet observers added and removed between writes") {
	TestWorld twld;
	UnitHierarchy h(wld);

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});
	wld.add<InhPlain>(e, {1});
	const auto plain = wld.add<InhPlain>().entity;

	// Writes before any OnSet observer exists notify nobody
	wld.set<InhWarrior>(e) = {2, 0, {}};
	wld.set<InhPlain>(e) = {2};

	uint32_t unitSets = 0;
	uint32_t plainSets = 0;
	const auto unitObs = wld.observer()
													 .event(ecs::ObserverEvent::OnSet)
													 .all<InhUnit>()
													 .on_each([&](ecs::Iter& it) {
														 unitSets += it.size();
													 })
													 .entity();
	const auto plainObs = wld.observer()
														.event(ecs::ObserverEvent::OnSet)
														.all<InhPlain>()
														.on_each([&](ecs::Iter& it) {
															plainSets += it.size();
														})
														.entity();

	// Typed writes, raw writes and raw modifications all reach the observers once each
	wld.set<InhWarrior>(e) = {3, 0, {}};
	wld.set<InhPlain>(e) = {3};
	CHECK(unitSets == 1);
	CHECK(plainSets == 1);

	const InhWarrior warrior{4, 0, {}};
	CHECK(wld.set_raw(e, h.warrior, &warrior, sizeof(warrior)));
	const InhPlain plainValue{4};
	CHECK(wld.set_raw(e, plain, &plainValue, sizeof(plainValue)));
	CHECK(unitSets == 2);
	CHECK(plainSets == 2);

	wld.modify_raw(e, h.warrior);
	wld.modify_raw(e, plain);
	CHECK(unitSets == 3);
	CHECK(plainSets == 3);

	// After the observers are gone the same writes notify nobody
	wld.del(unitObs);
	wld.del(plainObs);
	wld.update();
	wld.set<InhWarrior>(e) = {5, 0, {}};
	wld.set<InhPlain>(e) = {5};
	CHECK(wld.set_raw(e, h.warrior, &warrior, sizeof(warrior)));
	wld.modify_raw(e, plain);
	CHECK(unitSets == 3);
	CHECK(plainSets == 3);
	CHECK(wld.get<InhUnit>(e).hp == 4);
}

TEST_CASE("Component inheritance - command buffer writes notify base OnSet observers") {
	TestWorld twld;
	UnitHierarchy h(wld);

	uint32_t unitSets = 0;
	uint32_t plainSets = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<InhUnit>()
			.on_each([&](ecs::Iter& it) {
				unitSets += it.size();
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnSet)
			.all<InhPlain>()
			.on_each([&](ecs::Iter& it) {
				plainSets += it.size();
			})
			.entity();

	// Only the base is observed. Queued operations on the derived id must notify it exactly as the same operations
	// notify a directly observed component, so the buffer may not reduce their lifetime differently.
	const auto e = wld.add();
	wld.add<InhWarrior>(e, {1, 0, {}});
	wld.add<InhPlain>(e, {1});
	unitSets = 0;
	plainSets = 0;
	{
		ecs::CommandBufferST cb(wld);
		cb.set<InhWarrior>(e, {2, 0, {}});
		cb.set<InhWarrior>(e, {3, 0, {}});
		cb.set<InhPlain>(e, {2});
		cb.set<InhPlain>(e, {3});
		cb.commit();
	}
	CHECK(plainSets > 0);
	CHECK_EQ(unitSets, plainSets);
	CHECK(wld.get<InhUnit>(e).hp == 3);

	// A delete in the middle of the lifetime keeps both writes around it
	unitSets = 0;
	plainSets = 0;
	{
		ecs::CommandBufferST cb(wld);
		cb.set<InhWarrior>(e, {4, 0, {}});
		cb.del<InhWarrior>(e);
		cb.add<InhWarrior>(e, {5, 0, {}});
		cb.set<InhWarrior>(e, {6, 0, {}});
		cb.set<InhPlain>(e, {4});
		cb.del<InhPlain>(e);
		cb.add<InhPlain>(e, {5});
		cb.set<InhPlain>(e, {6});
		cb.commit();
	}
	CHECK(plainSets == 2);
	CHECK_EQ(unitSets, plainSets);
	CHECK(wld.get<InhUnit>(e).hp == 6);

	// Re-adding a deleted component with data is an add, not a write
	unitSets = 0;
	plainSets = 0;
	{
		ecs::CommandBufferST cb(wld);
		cb.del<InhWarrior>(e);
		cb.add<InhWarrior>(e, {7, 0, {}});
		cb.del<InhPlain>(e);
		cb.add<InhPlain>(e, {7});
		cb.commit();
	}
	CHECK(plainSets == 0);
	CHECK_EQ(unitSets, plainSets);
	CHECK(wld.get<InhUnit>(e).hp == 7);

	// The same through a group of entities in one buffer
	cnt::darray<ecs::Entity> ents;
	for (uint32_t i = 0; i < 4; ++i) {
		const auto x = wld.add();
		wld.add<InhWarrior>(x, {1, 0, {}});
		wld.add<InhPlain>(x, {1});
		ents.push_back(x);
	}
	unitSets = 0;
	plainSets = 0;
	{
		ecs::CommandBufferST cb(wld);
		for (uint32_t i = 0; i < ents.size(); ++i) {
			cb.set<InhWarrior>(ents[i], {5, 0, {}});
			cb.set<InhWarrior>(ents[i], {6, 0, {}});
		}
		for (uint32_t i = 0; i < ents.size(); ++i) {
			cb.set<InhPlain>(ents[i], {5});
			cb.set<InhPlain>(ents[i], {6});
		}
		cb.commit();
	}
	CHECK(plainSets > 0);
	CHECK_EQ(unitSets, plainSets);
	for (uint32_t i = 0; i < ents.size(); ++i)
		CHECK(wld.get<InhUnit>(ents[i]).hp == 6);

	// Deleting and re-adding a derived component alongside an unobserved component must enter replay_batch
	// without letting it turn the re-add into an OnSet write
	unitSets = 0;
	{
		ecs::CommandBufferST cb(wld);
		for (uint32_t i = 0; i < ents.size(); ++i) {
			cb.del<InhWarrior>(ents[i]);
			cb.add<InhWarrior>(ents[i], {10 + (int)i, 20 + (int)i, {}});
			cb.add<Position>(ents[i], {(float)i, 0.0f, 0.0f});
		}
		cb.commit();
	}
	CHECK(unitSets == 0);
	for (uint32_t i = 0; i < ents.size(); ++i) {
		CHECK(wld.get<InhUnit>(ents[i]).hp == 10 + (int)i);
		CHECK(wld.get<InhWarrior>(ents[i]).rage == 20 + (int)i);
		CHECK(wld.has<Position>(ents[i]));
	}
}

TEST_CASE("Component inheritance - command buffer base writes preserve row stride") {
	TestWorld twld;
	UnitHierarchy h(wld);

	cnt::darray<ecs::Entity> ents;
	GAIA_FOR(4) {
		const auto e = wld.add();
		wld.add<InhWarrior>(e, {(int)i, 100 + (int)i, {(double)i, 0.0, 0.0}});
		ents.push_back(e);
	}

	{
		ecs::CommandBufferST cb(wld);
		cb.set<InhUnit>(ents[2], {77});
		cb.add<InhUnit>(ents[3], {88});
		cb.commit();
	}
	CHECK(wld.get<InhWarrior>(ents[0]).hp == 0);
	CHECK(wld.get<InhWarrior>(ents[0]).rage == 100);
	CHECK(wld.get<InhWarrior>(ents[1]).hp == 1);
	CHECK(wld.get<InhWarrior>(ents[1]).rage == 101);
	CHECK(wld.get<InhWarrior>(ents[2]).hp == 77);
	CHECK(wld.get<InhWarrior>(ents[2]).rage == 102);
	CHECK(wld.get<InhWarrior>(ents[3]).hp == 88);
	CHECK(wld.get<InhWarrior>(ents[3]).rage == 103);

	// Without OnSet observers, replay_batch handles a base set+del alongside another component on rows > 0
	{
		ecs::CommandBufferST cb(wld);
		GAIA_EACH(ents) {
			cb.set<InhUnit>(ents[i], {50 + (int)i});
			cb.del<InhUnit>(ents[i]);
			cb.add<Position>(ents[i], {(float)i, 1.0f, 2.0f});
		}
		cb.commit();
	}
	GAIA_EACH(ents) {
		CHECK(wld.has<InhWarrior>(ents[i]));
		CHECK(wld.has<Position>(ents[i]));
		CHECK(wld.get<InhWarrior>(ents[i]).hp == 50 + (int)i);
		CHECK(wld.get<InhWarrior>(ents[i]).rage == 100 + (int)i);
	}
}

TEST_CASE("Component inheritance - prefab override copies base from wider column at row > 0") {
	SUBCASE("typed base") {
		TestWorld twld;
		UnitHierarchy h(wld);
		wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		cnt::darray<ecs::Entity> prefabs;
		GAIA_FOR(4) {
			const auto p = wld.prefab();
			wld.add<InhWarrior>(p, {10 + (int)i, 200 + (int)i, {(double)i, 0.0, 0.0}});
			prefabs.push_back(p);
		}

		cnt::darray<ecs::Entity> insts;
		GAIA_FOR(4) {
			const auto inst = wld.instantiate(prefabs[i]);
			insts.push_back(inst);
		}

		CHECK(wld.override<InhUnit>(insts[2]));
		CHECK(wld.override<InhUnit>(insts[3]));
		CHECK(wld.has_direct(insts[2], h.unit));
		CHECK(wld.has_direct(insts[3], h.unit));
		CHECK(wld.get<InhUnit>(insts[2]).hp == 12);
		CHECK(wld.get<InhUnit>(insts[3]).hp == 13);
		CHECK(wld.get<InhWarrior>(prefabs[0]).hp == 10);
		CHECK(wld.get<InhWarrior>(prefabs[0]).rage == 200);
	}

	SUBCASE("runtime base") {
		TestWorld twld;
		ecs::ComponentDesc baseDesc{};
		baseDesc.name = "Inh_Override_Runtime_Base";
		baseDesc.size = 4;
		baseDesc.alig = 4;
		const auto base = wld.add(baseDesc).entity;
		wld.add(base, ecs::Inheritable);

		ecs::ComponentDesc derivedDesc{};
		derivedDesc.name = "Inh_Override_Runtime_Derived";
		derivedDesc.size = 16;
		derivedDesc.alig = 4;
		const auto derived = wld.add(derivedDesc).entity;
		wld.as(derived, base);
		wld.add(derived, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		cnt::darray<ecs::Entity> prefabs;
		GAIA_FOR(3) {
			const auto p = wld.prefab();
			const uint32_t payload[4] = {30 + i, 400 + i, 500 + i, 600 + i};
			CHECK(wld.add_raw(p, derived, payload, sizeof(payload)));
			prefabs.push_back(p);
		}

		const auto inst = wld.instantiate(prefabs[2]);
		CHECK(wld.override(inst, base));
		const auto raw = wld.get_raw(inst, base);
		CHECK(raw.valid());
		if (raw.data != nullptr)
			CHECK(*(const uint32_t*)raw.data == 32);
	}
}

TEST_CASE("Component inheritance - value-initializing adds notify base OnAdd once after payload write") {
	TestWorld twld;
	UnitHierarchy h(wld);

	// Pre-populate the chunk so tested entities sit at rows > 0
	GAIA_FOR(2) {
		const auto seed = wld.add();
		wld.add<InhWarrior>(seed, {1000 + (int)i, 2000 + (int)i, {}});
	}

	int seenHp = -1;
	uint32_t unitAdds = 0;
	uint32_t bothAdds = 0;
	uint32_t unitNoPosAdds = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.on_each([&](ecs::Entity e) {
				++unitAdds;
				seenHp = wld.get<InhUnit>(e).hp;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.all<InhWarrior>()
			.on_each([&](ecs::Iter& it) {
				bothAdds += it.size();
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.no<Position>()
			.on_each([&](ecs::Iter& it) {
				unitNoPosAdds += it.size();
			})
			.entity();

	const auto reset = [&]() {
		seenHp = -1;
		unitAdds = 0;
		bothAdds = 0;
		unitNoPosAdds = 0;
	};

	// 1. World::add<T>(e, val) and re-adding an already provided base
	const auto e1 = wld.add();
	reset();
	wld.add<InhWarrior>(e1, {42, 5, {}});
	CHECK(unitAdds == 1);
	CHECK(seenHp == 42);
	CHECK(bothAdds == 1);
	CHECK(unitNoPosAdds == 1);

	reset();
	wld.add<InhUnit>(e1, {43});
	CHECK(unitAdds == 0);
	CHECK(bothAdds == 0);
	CHECK(wld.get<InhWarrior>(e1).hp == 43);

	// Adding a derived component when the entity already owns the base
	const auto eExisting = wld.add();
	wld.add<InhUnit>(eExisting, {10});
	reset();
	wld.add<InhWarrior>(eExisting, {55, 6, {}});
	CHECK(unitAdds == 0);
	CHECK(bothAdds == 1);

	// 2. World::add(e, obj, val)
	const auto e2 = wld.add();
	reset();
	wld.add(e2, h.warrior, InhWarrior{61, 7, {}});
	CHECK(unitAdds == 1);
	CHECK(seenHp == 61);
	CHECK(bothAdds == 1);
	CHECK(unitNoPosAdds == 1);

	reset();
	wld.add(e2, h.unit, InhUnit{62});
	CHECK(unitAdds == 0);
	CHECK(wld.get<InhWarrior>(e2).hp == 62);

	// 3. World::add_raw
	const auto e3 = wld.add();
	const InhWarrior rawVal{71, 8, {}};
	reset();
	CHECK(wld.add_raw(e3, h.warrior, &rawVal, sizeof(rawVal)));
	CHECK(unitAdds == 1);
	CHECK(seenHp == 71);
	CHECK(bothAdds == 1);
	CHECK(unitNoPosAdds == 1);

	// 4. CommandBuffer::replay_add_data
	const auto e4 = wld.add();
	reset();
	{
		ecs::CommandBufferST cb(wld);
		cb.add<InhWarrior>(e4, {81, 9, {}});
		cb.commit();
	}
	CHECK(unitAdds == 1);
	CHECK(seenHp == 81);
	CHECK(bothAdds == 1);
	CHECK(unitNoPosAdds == 1);

	reset();
	{
		ecs::CommandBufferST cb(wld);
		cb.add<InhUnit>(e4, {82});
		cb.commit();
	}
	CHECK(unitAdds == 0);
	CHECK(wld.get<InhWarrior>(e4).hp == 82);

	// 5. World::copy_owned_id_from_entity via sync_prefab
	const auto prefabSync = wld.prefab();
	const auto instSync = wld.instantiate(prefabSync);
	wld.add<InhWarrior>(prefabSync, {95, 10, {}});
	reset();
	CHECK(wld.sync(prefabSync) == 1);
	CHECK(wld.get<InhUnit>(instSync).hp == 95);
	CHECK(unitAdds == 1);
	CHECK(seenHp == 95);
	CHECK(bothAdds == 1);
	CHECK(unitNoPosAdds == 1);

	// 6. World::override_inter
	wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	const auto prefabInh = wld.prefab();
	wld.add<InhWarrior>(prefabInh, {91, 11, {}});
	const auto instInh = wld.instantiate(prefabInh);
	reset();
	CHECK(wld.override<InhWarrior>(instInh));
	CHECK(unitAdds == 1);
	CHECK(seenHp == 91);

	// Requires target on derived component must not release base OnAdd before payload write
	const auto pos = wld.add<Position>().entity;
	wld.add(h.warrior, ecs::Pair(ecs::Requires, pos));
	const auto eReq = wld.add();
	reset();
	wld.add<InhWarrior>(eReq, {99, 12, {}});
	CHECK(unitAdds == 1);
	CHECK(seenHp == 99);
	CHECK(bothAdds == 1);
}

TEST_CASE("Component inheritance - inherited const query helpers respect inheritance policy") {
	TestWorld twld;
	UnitHierarchy h(wld);
	wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	// prefabA owns InhUnit directly without Inherit policy, while prefabB lends InhUnit through InhWarrior
	const auto prefabB = wld.prefab();
	wld.add<InhWarrior>(prefabB, {42, 5, {}});
	const auto prefabA = wld.prefab();
	wld.as(prefabA, prefabB);
	wld.add<InhUnit>(prefabA, {1});

	cnt::darray<ecs::Entity> insts;
	GAIA_FOR(4) {
		const auto inst = wld.add();
		wld.as(inst, prefabA);
		insts.push_back(inst);
		CHECK(wld.get<InhUnit>(inst).hp == 42);
	}

	// Uncached view_any<InhUnit>(0) uses world_init_query_entity_arg_by_id_chunk_stable_const
	uint32_t seen = 0;
	wld.uquery().all<InhUnit>().each([&](ecs::Iter& it) {
		auto v = it.view_any<InhUnit>(0);
		GAIA_EACH(v) {
			CHECK(v[i].hp == 42);
			++seen;
		}
	});
	CHECK(seen == 4);

	// Cached const helper must pick the same inherited owner across rows
	const ecs::Archetype* pLastArchetype = nullptr;
	ecs::Entity cachedOwner = ecs::EntityBad;
	bool cachedDirect = false;
	GAIA_EACH(insts) {
		const auto& u = ecs::world_query_entity_arg_by_id_cached_const<const InhUnit&>(
				wld, insts[i], h.unit, pLastArchetype, cachedOwner, cachedDirect);
		CHECK(u.hp == 42);
	}
}

TEST_CASE("Component inheritance - value-initializing add with Requires base or sibling derived") {
	SUBCASE("derived requires base") {
		for (int withDiff = 0; withDiff < 2; ++withDiff) {
			TestWorld twld;
			UnitHierarchy h(wld);
			wld.add(h.warrior, ecs::Pair(ecs::Requires, h.unit));

			uint32_t unitAdds = 0;
			uint32_t warriorAdds = 0;
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhUnit>()
					.on_each([&](ecs::Entity) {
						++unitAdds;
					})
					.entity();
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhWarrior>()
					.on_each([&](ecs::Entity) {
						++warriorAdds;
					})
					.entity();
			if (withDiff != 0) {
				(void)wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.no<Rotation>()
						.on_each([&](ecs::Entity) {})
						.entity();
			}

			const auto e = wld.add();
			wld.add<InhWarrior>(e, {42, 5, {}});
			CHECK(unitAdds == 1);
			CHECK(warriorAdds == 1);
		}
	}

	SUBCASE("derived requires sibling derived") {
		for (int withDiff = 0; withDiff < 2; ++withDiff) {
			TestWorld twld;
			UnitHierarchy h(wld);
			wld.add(h.warrior, ecs::Pair(ecs::Requires, h.wizard));

			uint32_t unitAdds = 0;
			uint32_t warriorAdds = 0;
			uint32_t wizardAdds = 0;
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhUnit>()
					.on_each([&](ecs::Entity) {
						++unitAdds;
					})
					.entity();
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhWarrior>()
					.on_each([&](ecs::Entity) {
						++warriorAdds;
					})
					.entity();
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhWizard>()
					.on_each([&](ecs::Entity) {
						++wizardAdds;
					})
					.entity();
			if (withDiff != 0) {
				(void)wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<Position>()
						.no<Rotation>()
						.on_each([&](ecs::Entity) {})
						.entity();
			}

			const auto e = wld.add();
			wld.add<InhWarrior>(e, {42, 5, {}});
			CHECK(unitAdds == 1);
			CHECK(warriorAdds == 1);
			CHECK(wizardAdds == 1);
		}
	}

	SUBCASE("multi-level derived requires intermediate base and diff observer on base") {
		for (int withDiff = 0; withDiff < 2; ++withDiff) {
			TestWorld twld;
			const auto unit = wld.add<InhUnit>().entity;
			const auto named = wld.add<InhNamed>().entity;
			const auto elite = wld.add<InhElite>().entity;
			wld.as(named, unit);
			wld.as(elite, named);
			wld.add(elite, ecs::Pair(ecs::Requires, named));

			uint32_t unitAdds = 0;
			uint32_t namedAdds = 0;
			uint32_t eliteAdds = 0;
			uint32_t unitDiffAdds = 0;
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhUnit>()
					.on_each([&](ecs::Entity) {
						++unitAdds;
					})
					.entity();
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhNamed>()
					.on_each([&](ecs::Entity) {
						++namedAdds;
					})
					.entity();
			(void)wld.observer()
					.event(ecs::ObserverEvent::OnAdd)
					.all<InhElite>()
					.on_each([&](ecs::Entity) {
						++eliteAdds;
					})
					.entity();
			if (withDiff != 0) {
				(void)wld.observer()
						.event(ecs::ObserverEvent::OnAdd)
						.all<InhUnit>()
						.no<Position>()
						.on_each([&](ecs::Iter& it) {
							unitDiffAdds += it.size();
						})
						.entity();
			}

			const auto e = wld.add();
			wld.add<InhElite>(e, {42, 5, {}, 1});
			CHECK(unitAdds == 1);
			CHECK(namedAdds == 1);
			CHECK(eliteAdds == 1);
			if (withDiff != 0)
				CHECK(unitDiffAdds == 1);
		}
	}
}

TEST_CASE("Component inheritance - value-initializing adds with direct-only OnAdd observers") {
	TestWorld twld;
	UnitHierarchy h(wld);

	// Pre-populate the chunk so tested entities sit at rows > 0
	GAIA_FOR(2) {
		const auto seed = wld.add();
		wld.add<InhWarrior>(seed, {1000 + (int)i, 2000 + (int)i, {}});
	}

#if GAIA_ENABLE_ADD_DEL_HOOKS
	g_inhWarriorAddHooks = 0;
	g_inhUnitAddHooks = 0;
	static uint32_t s_wizardAddHooks = 0;
	s_wizardAddHooks = 0;
	auto& warriorHooks = ecs::ComponentCache::hooks(wld.add<InhWarrior>());
	warriorHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhWarriorAddHooks;
	};
	auto& unitHooks = ecs::ComponentCache::hooks(wld.add<InhUnit>());
	unitHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhUnitAddHooks;
	};
	auto& wizardHooks = ecs::ComponentCache::hooks(wld.add<InhWizard>());
	wizardHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++s_wizardAddHooks;
	};
#endif

	// Register only direct OnAdd observers so has_diff_on_add_observers() stays false
	int seenHp = -1;
	uint32_t unitAdds = 0;
	uint32_t bothAdds = 0;
	uint32_t wizardAdds = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.on_each([&](ecs::Entity e) {
				++unitAdds;
				seenHp = wld.get<InhUnit>(e).hp;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.all<InhWarrior>()
			.on_each([&](ecs::Iter& it) {
				bothAdds += it.size();
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhWizard>()
			.on_each([&](ecs::Iter& it) {
				wizardAdds += it.size();
			})
			.entity();

	const auto reset = [&]() {
		seenHp = -1;
		unitAdds = 0;
		bothAdds = 0;
		wizardAdds = 0;
#if GAIA_ENABLE_ADD_DEL_HOOKS
		g_inhWarriorAddHooks = 0;
		g_inhUnitAddHooks = 0;
		s_wizardAddHooks = 0;
#endif
	};

	// 1. World::add<T>(e, val) and re-adding an already provided base
	const auto e1 = wld.add();
	reset();
	wld.add<InhWarrior>(e1, {42, 5, {}});
	CHECK(unitAdds == 1);
	CHECK(seenHp == 42);
	CHECK(bothAdds == 1);
#if GAIA_ENABLE_ADD_DEL_HOOKS
	CHECK(g_inhWarriorAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);
#endif

	reset();
	wld.add<InhUnit>(e1, {43});
	CHECK(unitAdds == 0);
	CHECK(bothAdds == 0);
	CHECK(wld.get<InhWarrior>(e1).hp == 43);
#if GAIA_ENABLE_ADD_DEL_HOOKS
	CHECK(g_inhWarriorAddHooks == 0);
	CHECK(g_inhUnitAddHooks == 0);
#endif

	// Adding a second derived component sharing InhUnit notifies only the new derived component
	reset();
	wld.add<InhWizard>(e1, {44, 9});
	CHECK(unitAdds == 0);
	CHECK(wizardAdds == 1);
#if GAIA_ENABLE_ADD_DEL_HOOKS
	CHECK(s_wizardAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);
#endif

	// Adding InhWarrior to an entity that stores InhUnit directly takes the base_index() == nullptr path
	const auto eDirect = wld.add();
	wld.add<InhUnit>(eDirect, {10});
	reset();
	wld.add<InhWarrior>(eDirect, {55, 6, {}});
	CHECK(unitAdds == 0);
	CHECK(bothAdds == 1);
#if GAIA_ENABLE_ADD_DEL_HOOKS
	CHECK(g_inhWarriorAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);
#endif

	// 2. World::add(e, obj, val)
	const auto e2 = wld.add();
	reset();
	wld.add(e2, h.warrior, InhWarrior{61, 7, {}});
	CHECK(unitAdds == 1);
	CHECK(seenHp == 61);
	CHECK(bothAdds == 1);

	reset();
	wld.add(e2, h.unit, InhUnit{62});
	CHECK(unitAdds == 0);
	CHECK(wld.get<InhWarrior>(e2).hp == 62);
#if GAIA_ENABLE_ADD_DEL_HOOKS
	CHECK(g_inhUnitAddHooks == 0);
#endif

	// 3. World::add_raw
	const auto e3 = wld.add();
	const InhWarrior rawVal{71, 8, {}};
	reset();
	CHECK(wld.add_raw(e3, h.warrior, &rawVal, sizeof(rawVal)));
	CHECK(unitAdds == 1);
	CHECK(seenHp == 71);
	CHECK(bothAdds == 1);

	// 4. CommandBuffer::add with value
	const auto e4 = wld.add();
	reset();
	{
		ecs::CommandBufferST cb(wld);
		cb.add<InhWarrior>(e4, {81, 9, {}});
		cb.commit();
	}
	CHECK(unitAdds == 1);
	CHECK(seenHp == 81);
	CHECK(bothAdds == 1);

	reset();
	{
		ecs::CommandBufferST cb(wld);
		cb.add<InhUnit>(e4, {82});
		cb.commit();
	}
	CHECK(unitAdds == 0);
	CHECK(wld.get<InhWarrior>(e4).hp == 82);
#if GAIA_ENABLE_ADD_DEL_HOOKS
	CHECK(g_inhUnitAddHooks == 0);
#endif

	// 5. World::sync / copy_owned_id_from_entity
	const auto prefabSync = wld.prefab();
	const auto instSync = wld.instantiate(prefabSync);
	wld.add<InhWarrior>(prefabSync, {95, 10, {}});
	reset();
	CHECK(wld.sync(prefabSync) == 1);
	CHECK(wld.get<InhUnit>(instSync).hp == 95);
	CHECK(unitAdds == 1);
	CHECK(seenHp == 95);
	CHECK(bothAdds == 1);

	// 6. World::override
	wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	const auto prefabInh = wld.prefab();
	wld.add<InhWarrior>(prefabInh, {91, 11, {}});
	const auto instInh = wld.instantiate(prefabInh);
	reset();
	CHECK(wld.override<InhWarrior>(instInh));
	CHECK(unitAdds == 1);
	CHECK(seenHp == 91);
	CHECK(bothAdds == 1);

	// Multi-level hierarchy: entity storing GrandBase directly gains Derived
	const auto named = wld.add<InhNamed>().entity;
	const auto elite = wld.add<InhElite>().entity;
	wld.as(named, h.unit);
	wld.as(elite, named);

	uint32_t namedAdds = 0;
	uint32_t eliteAdds = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhNamed>()
			.on_each([&](ecs::Entity) {
				++namedAdds;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhElite>()
			.on_each([&](ecs::Entity) {
				++eliteAdds;
			})
			.entity();

	const auto eMulti = wld.add();
	wld.add<InhUnit>(eMulti, {5});
	reset();
	wld.add<InhElite>(eMulti, {77, 12, {}, 3});
	CHECK(unitAdds == 0);
	CHECK(namedAdds == 1);
	CHECK(eliteAdds == 1);

#if GAIA_ENABLE_ADD_DEL_HOOKS
	warriorHooks.func_add = nullptr;
	unitHooks.func_add = nullptr;
	wizardHooks.func_add = nullptr;
#endif
}

#if GAIA_ENABLE_ADD_DEL_HOOKS
TEST_CASE("Component inheritance - hooks-only value-init add suppresses base hook when derived present") {
	TestWorld twld;
	UnitHierarchy h(wld);
	g_inhWarriorAddHooks = 0;
	g_inhUnitAddHooks = 0;

	auto& warriorHooks = ecs::ComponentCache::hooks(wld.add<InhWarrior>());
	warriorHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhWarriorAddHooks;
	};
	auto& unitHooks = ecs::ComponentCache::hooks(wld.add<InhUnit>());
	unitHooks.func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_inhUnitAddHooks;
	};

	const auto e = wld.add();
	wld.add<InhWarrior>(e, {15, 3, {}});
	CHECK(g_inhWarriorAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);

	wld.add<InhUnit>(e, {99});
	CHECK(g_inhWarriorAddHooks == 1);
	CHECK(g_inhUnitAddHooks == 0);
	CHECK(wld.get<InhWarrior>(e).hp == 99);
	CHECK(wld.get<InhWarrior>(e).rage == 3);

	warriorHooks.func_add = nullptr;
	unitHooks.func_add = nullptr;
}
#endif

TEST_CASE("Component inheritance - direct base stored alongside derived column at row > 0") {
	TestWorld twld;
	UnitHierarchy h(wld);

	cnt::darray<ecs::Entity> ents;
	GAIA_FOR(4) {
		const auto e = wld.add();
		wld.add<InhUnit>(e, {10 + (int)i});
		wld.add<InhWarrior>(e, {100 + (int)i, 200 + (int)i, {(double)i, 0.0, 0.0}});
		ents.push_back(e);
	}

	{
		ecs::CommandBufferST cb(wld);
		cb.set<InhUnit>(ents[2], {77});
		cb.commit();
	}
	CHECK(wld.get<InhUnit>(ents[0]).hp == 10);
	CHECK(wld.get<InhUnit>(ents[1]).hp == 11);
	CHECK(wld.get<InhUnit>(ents[2]).hp == 77);
	CHECK(wld.get<InhUnit>(ents[3]).hp == 13);
	GAIA_FOR(4) {
		CHECK(wld.get<InhWarrior>(ents[i]).hp == 100 + (int)i);
		CHECK(wld.get<InhWarrior>(ents[i]).rage == 200 + (int)i);
	}

	// Override from [InhUnit, InhWarrior] prefab with inherited InhUnit copies the direct base column at row > 0
	wld.add(h.unit, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));
	cnt::darray<ecs::Entity> prefabsBoth;
	cnt::darray<ecs::Entity> instsFromBoth;
	GAIA_FOR(4) {
		const auto p = wld.prefab();
		wld.add<InhUnit>(p, {30 + (int)i});
		wld.add<InhWarrior>(p, {300 + (int)i, 400 + (int)i, {(double)i, 0.0, 0.0}});
		prefabsBoth.push_back(p);
		instsFromBoth.push_back(wld.instantiate(p));
	}
	CHECK(wld.override<InhUnit>(instsFromBoth[2]));
	CHECK(wld.get<InhUnit>(instsFromBoth[2]).hp == 32);
	CHECK(wld.get<InhUnit>(prefabsBoth[0]).hp == 30);
	CHECK(wld.get<InhWarrior>(prefabsBoth[2]).hp == 302);

	// Sync from [InhUnit, InhWarrior] prefab copies both columns with their own strides at row > 0
	wld.del(h.unit, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.del(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::DontInherit));
	cnt::darray<ecs::Entity> syncPrefabs;
	cnt::darray<ecs::Entity> syncInsts;
	GAIA_FOR(4) {
		const auto p = wld.prefab();
		const auto inst = wld.instantiate(p);
		wld.add<InhUnit>(p, {40 + (int)i});
		wld.add<InhWarrior>(p, {500 + (int)i, 600 + (int)i, {(double)i, 0.0, 0.0}});
		syncPrefabs.push_back(p);
		syncInsts.push_back(inst);
	}
	GAIA_FOR(4) {
		CHECK(wld.sync(syncPrefabs[i]) == 2);
	}
	CHECK(wld.get<InhUnit>(syncInsts[2]).hp == 42);
	CHECK(wld.get<InhWarrior>(syncInsts[2]).hp == 502);
	CHECK(wld.get<InhWarrior>(syncInsts[2]).rage == 602);

	// Override from [InhWarrior] prefab onto an entity that also gains InhWarrior preserves stride at row > 0
	wld.add(h.warrior, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	cnt::darray<ecs::Entity> prefabsDerived;
	cnt::darray<ecs::Entity> instsFromDerived;
	GAIA_FOR(4) {
		const auto p = wld.prefab();
		wld.add<InhWarrior>(p, {70 + (int)i, 800 + (int)i, {(double)i, 0.0, 0.0}});
		prefabsDerived.push_back(p);
		instsFromDerived.push_back(wld.instantiate(p));
	}
	CHECK(wld.override<InhUnit>(instsFromDerived[3]));
	CHECK(wld.get<InhUnit>(instsFromDerived[3]).hp == 73);
	CHECK(wld.override<InhWarrior>(instsFromDerived[3]));
	CHECK(wld.get<InhUnit>(instsFromDerived[3]).hp == 73);
	CHECK(wld.get<InhWarrior>(instsFromDerived[3]).hp == 73);
	CHECK(wld.get<InhWarrior>(instsFromDerived[3]).rage == 803);
}

TEST_CASE("Component inheritance - OnAdd observer lifecycle toggles fast path and pending command buffer") {
	TestWorld twld;
	UnitHierarchy h(wld);

	// Value-init add before any observer exists runs the fast path
	const auto eBefore = wld.add();
	wld.add<InhWarrior>(eBefore, {10, 1, {}});
	CHECK(wld.get<InhUnit>(eBefore).hp == 10);

	uint32_t diffAddHits = 0;
	int diffSeenHp = -1;
	uint32_t monitorAddHits = 0;
	int monitorSeenHp = -1;
	uint32_t negDelHits = 0;

	const auto obsDiff = wld.observer()
													 .event(ecs::ObserverEvent::OnAdd)
													 .all<InhUnit>()
													 .no<Position>()
													 .on_each([&](ecs::Entity e) {
														 ++diffAddHits;
														 diffSeenHp = wld.get<InhUnit>(e).hp;
													 })
													 .entity();
	const auto obsMonitor = wld.observer()
															.monitor()
															.all<InhUnit>()
															.no<Position>()
															.on_each([&](ecs::Iter& it) {
																if (it.event() == ecs::ObserverEvent::OnAdd) {
																	monitorAddHits += it.size();
																	monitorSeenHp = wld.get<InhUnit>(it.view<ecs::Entity>()[0]).hp;
																}
															})
															.entity();
	const auto obsNegDel = wld.observer()
														 .event(ecs::ObserverEvent::OnDel)
														 .all<Position>()
														 .no<InhUnit>()
														 .on_each([&](ecs::Iter& it) {
															 negDelHits += it.size();
														 })
														 .entity();

	const auto eNoPos = wld.add();
	wld.add<InhWarrior>(eNoPos, {25, 2, {}});
	CHECK(diffAddHits == 1);
	CHECK(diffSeenHp == 25);
	CHECK(monitorAddHits == 1);
	CHECK(monitorSeenHp == 25);
	CHECK(negDelHits == 0);

	const auto eWithPos = wld.add();
	wld.add<Position>(eWithPos, {1.0f, 2.0f, 3.0f});
	wld.add<InhWarrior>(eWithPos, {35, 3, {}});
	CHECK(diffAddHits == 1);
	CHECK(monitorAddHits == 1);
	CHECK(negDelHits == 1);

	// Removing all three observers returns value-init adds to the fast path
	wld.del(obsDiff);
	wld.del(obsMonitor);
	wld.del(obsNegDel);
	wld.update();

	const auto eAfter1 = wld.add();
	wld.add<InhWarrior>(eAfter1, {45, 4, {}});
	const auto eAfter2 = wld.add();
	wld.add<Position>(eAfter2, {4.0f, 5.0f, 6.0f});
	wld.add<InhWarrior>(eAfter2, {55, 5, {}});
	CHECK(diffAddHits == 1);
	CHECK(monitorAddHits == 1);
	CHECK(negDelHits == 1);
	CHECK(wld.get<InhUnit>(eAfter1).hp == 45);
	CHECK(wld.get<InhUnit>(eAfter2).hp == 55);

	// Observers registered after recording into a CommandBuffer still fire at commit()
	const auto eCb = wld.add();
	ecs::CommandBufferST cb(wld);
	cb.add<InhWarrior>(eCb, {42, 5, {}});

	uint32_t cbDirectHits = 0;
	int cbDirectHp = -1;
	uint32_t cbDiffHits = 0;
	int cbDiffHp = -1;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.on_each([&](ecs::Entity e) {
				++cbDirectHits;
				cbDirectHp = wld.get<InhUnit>(e).hp;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<InhUnit>()
			.no<Position>()
			.on_each([&](ecs::Entity e) {
				++cbDiffHits;
				cbDiffHp = wld.get<InhUnit>(e).hp;
			})
			.entity();

	cb.commit();
	CHECK(cbDirectHits == 1);
	CHECK(cbDirectHp == 42);
	CHECK(cbDiffHits == 1);
	CHECK(cbDiffHp == 42);
}

TEST_CASE("Component inheritance - deleting base or intermediate component cleans up inherited bases") {
	struct BaseCleanupCheck {
		ecs::Entity entity;
		ecs::Entity derived;
		ecs::Entity base;
	};
	const auto expect_base_cleared = [](ecs::World& w, ecs::Query& qBase, BaseCleanupCheck check) {
		CHECK_FALSE(w.has(check.entity, check.base));
		CHECK(qBase.count() == 0);
		if (w.valid(check.base))
			CHECK(w.uquery().all(check.base).count() == 0);
		CHECK_FALSE(w.test_has_component_bases(check.derived));
		const auto* pArch = w.test_entity_archetype(check.entity);
		CHECK(pArch != nullptr);
		if (pArch != nullptr) {
			CHECK(pArch->base_index() == nullptr);
			CHECK(pArch->base_col_idx(check.base) == BadIndex);
		}
		CHECK_FALSE(w.test_has_archetype_lookup(check.base));
	};

	SUBCASE("deleting an Inheritable base clears bases and lookup state before and after update") {
		TestWorld twld;
		UnitHierarchy h(wld);

		auto qUnit = wld.query().all(h.unit);
		(void)wld.observer().event(ecs::ObserverEvent::OnAdd).all<InhUnit>().on_each([](ecs::Entity) {}).entity();
		(void)wld.observer().event(ecs::ObserverEvent::OnDel).all<InhUnit>().on_each([](ecs::Entity) {}).entity();

		const auto e = wld.add();
		wld.add<InhWarrior>(e, {15, 25, {}});

		CHECK(qUnit.count() == 1);
		CHECK(wld.has(e, h.unit));
		CHECK(wld.test_has_component_bases(h.warrior));

		wld.del(h.unit);
		CHECK_FALSE(wld.valid(h.unit));
		expect_base_cleared(wld, qUnit, {e, h.warrior, h.unit});

		wld.update();
		wld.update();
		CHECK_FALSE(wld.valid(h.unit));
		expect_base_cleared(wld, qUnit, {e, h.warrior, h.unit});
		CHECK(wld.has<InhWarrior>(e));
		CHECK(wld.get<InhWarrior>(e).hp == 15);
		CHECK(wld.get<InhWarrior>(e).rage == 25);
	}

	SUBCASE("deleting an Inheritable base when directly stored alongside derived removes it everywhere") {
		TestWorld twld;
		UnitHierarchy h(wld);

		auto qUnit = wld.query().all(h.unit);
		const auto both = wld.add();
		wld.add<InhUnit>(both, {7});
		wld.add<InhWarrior>(both, {35, 45, {}});
		CHECK(qUnit.count() == 1);

		wld.del(h.unit);
		CHECK_FALSE(wld.valid(h.unit));
		CHECK_FALSE(wld.has(both, h.unit));
		CHECK(qUnit.count() == 0);
		CHECK_FALSE(wld.test_has_component_bases(h.warrior));
		CHECK(wld.test_entity_archetype(both)->base_index() == nullptr);

		// Empty directly-stored archetype retires after its empty chunk lifespan expires.
		GAIA_FOR(ecs::ChunkHeader::MAX_CHUNK_LIFESPAN + 3) wld.update();
		CHECK_FALSE(wld.valid(h.unit));
		expect_base_cleared(wld, qUnit, {both, h.warrior, h.unit});
		CHECK(wld.has<InhWarrior>(both));
		CHECK(wld.get<InhWarrior>(both).hp == 35);
	}

	SUBCASE("deleting an intermediate non-inheritable component clears transitive bases") {
		TestWorld twld;
		const auto base = add_runtime_component(wld, "Inh_DelMid_Base", 4, ecs::DataStorageType::Table, 4).entity;
		wld.add(base, ecs::Inheritable);
		const auto mid = add_runtime_component(wld, "Inh_DelMid_Mid", 8, ecs::DataStorageType::Table, 4).entity;
		const auto derived = add_runtime_component(wld, "Inh_DelMid_Derived", 12, ecs::DataStorageType::Table, 4).entity;
		wld.as(mid, base);
		wld.as(derived, mid);

		auto qBase = wld.query().all(base);
		const auto e = wld.add();
		wld.add(e, derived);
		const uint32_t payload[3] = {42, 77, 99};
		wld.acc_mut(e).set_raw(derived, payload, sizeof(payload));

		CHECK(wld.has(e, base));
		CHECK(qBase.count() == 1);

		wld.del(mid);
		CHECK_FALSE(wld.valid(mid));
		CHECK(wld.valid(base));
		CHECK(wld.has(e, derived));
		expect_base_cleared(wld, qBase, {e, derived, base});

		wld.update();
		CHECK_FALSE(wld.valid(mid));
		CHECK(wld.valid(base));
		CHECK(wld.has(e, derived));
		expect_base_cleared(wld, qBase, {e, derived, base});
		const auto raw = wld.get_raw(e, derived);
		CHECK(raw.data != nullptr);
		if (raw.data != nullptr) {
			CHECK(static_cast<const uint32_t*>(raw.data)[0] == 42);
			CHECK(static_cast<const uint32_t*>(raw.data)[1] == 77);
		}
	}

	SUBCASE("deleting an intermediate inheritable component clears itself and ancestor bases") {
		TestWorld twld;
		const auto grandBase = wld.add<InhUnit>().entity;
		const auto mid = wld.add<InhNamed>().entity;
		const auto derived = wld.add<InhElite>().entity;
		wld.as(mid, grandBase);
		wld.as(derived, mid);

		auto qGrand = wld.query().all(grandBase);
		auto qMid = wld.query().all(mid);

		const auto e = wld.add();
		wld.add<InhElite>(e, {11, 22, {}, 33});
		CHECK(wld.has(e, grandBase));
		CHECK(wld.has(e, mid));
		CHECK(qGrand.count() == 1);
		CHECK(qMid.count() == 1);

		wld.del(mid);
		expect_base_cleared(wld, qGrand, {e, derived, grandBase});
		expect_base_cleared(wld, qMid, {e, derived, mid});

		wld.update();
		expect_base_cleared(wld, qGrand, {e, derived, grandBase});
		expect_base_cleared(wld, qMid, {e, derived, mid});
		CHECK(wld.valid(grandBase));
		CHECK(wld.has<InhElite>(e));
		CHECK(wld.get<InhElite>(e).rank == 33);
	}

	SUBCASE("diamond inheritance retains base until last intermediate component is removed") {
		TestWorld twld;
		const auto base = wld.add<InhUnit>().entity;
		const auto mid1 = wld.add<InhNamed>().entity;
		const auto mid2 = wld.add<InhWarrior>().entity;
		const auto derived = wld.add<InhElite>().entity;
		wld.as(mid1, base);
		wld.as(mid2, base);
		wld.as(derived, mid1);
		wld.as(derived, mid2);

		auto qBase = wld.query().all(base);
		const auto e = wld.add();
		wld.add<InhElite>(e, {91, 92, {}, 93});
		CHECK(wld.has(e, base));
		CHECK(wld.has(e, mid1));
		CHECK(qBase.count() == 1);

		wld.del(mid1);
		wld.update();
		CHECK_FALSE(wld.has(e, mid1));
		CHECK(wld.has(e, base));
		CHECK(qBase.count() == 1);
		CHECK(wld.test_has_component_bases(derived));
		CHECK(wld.test_entity_archetype(e)->base_col_idx(base) != BadIndex);

		wld.del(mid2);
		wld.update();
		expect_base_cleared(wld, qBase, {e, derived, base});
	}

	SUBCASE("deleting Pair(Is, target) and conditional rem_from_entities refresh component bases") {
		TestWorld twld;
		const auto base = wld.add();
		wld.add(base, ecs::Inheritable);
		const auto mid = wld.add();
		const auto derived = wld.add();
		wld.as(mid, base);
		wld.as(derived, mid);

		auto qBase = wld.query().all(base);
		const auto e = wld.add();
		wld.add(e, derived);
		CHECK(wld.has(e, base));
		CHECK(qBase.count() == 1);

		// Deleting Pair(Is, mid) removes the incoming edge via rem_from_entities(Pair)
		wld.del(ecs::Pair(ecs::Is, mid));
		wld.update();
		expect_base_cleared(wld, qBase, {e, derived, base});
		CHECK(wld.valid(mid));
		CHECK(wld.valid(base));

		// Conditional overload rem_from_entities(Entity, Pair) also unlinks Is and refreshes bases
		const auto condDerived = wld.add();
		wld.as(condDerived, mid);
		const auto condEnt = wld.add();
		wld.add(condEnt, condDerived);
		CHECK(wld.has(condEnt, base));
		CHECK(qBase.count() == 1);

		const auto condTag = wld.add();
		const auto condTarget = wld.add();
		wld.add(ecs::Is, ecs::Pair(condTag, condTarget));
		wld.test_rem_from_entities(ecs::Pair(ecs::All, mid), ecs::Pair(condTag, condTarget));
		wld.del(ecs::Is, ecs::Pair(condTag, condTarget));

		CHECK_FALSE(wld.is(condDerived, mid));
		expect_base_cleared(wld, qBase, {condEnt, condDerived, base});

		// OnDeleteTarget_Delete on another relation leaves Pair(Is, base) to del_pair_entities -> rem_from_entities
		const auto relDel = wld.add();
		wld.add(relDel, ecs::Pair(ecs::OnDeleteTarget, ecs::Delete));
		const auto holder = wld.add();
		wld.add(holder, ecs::Pair(relDel, base));

		const auto directDerived = wld.add();
		wld.as(directDerived, base);
		const auto e2 = wld.add();
		wld.add(e2, directDerived);
		CHECK(wld.has(e2, base));
		CHECK(qBase.count() == 1);

		wld.del(base);
		wld.update();
		CHECK_FALSE(wld.valid(holder));
		expect_base_cleared(wld, qBase, {e2, directDerived, base});
	}
}

TEST_CASE_TEMPLATE(
		"Component inheritance - command buffer batch, reduction, and sorting order", CmdBuffer, ecs::CommandBufferST,
		ecs::CommandBufferMT, ecs::CommandBufferPlainST) {
	SUBCASE("deleting derived then adding base in batch or alone materializes direct base") {
		for (int withBatchPeers = 0; withBatchPeers < 2; ++withBatchPeers) {
			CAPTURE(withBatchPeers);
			TestWorld twld;
			UnitHierarchy h(wld);
			CmdBuffer cb(wld);

			const auto e = wld.add();
			wld.add<InhWarrior>(e, {10, 20, {1.0, 2.0, 3.0}});

			cb.template del<InhWarrior>(e);
			cb.template add<InhUnit>(e, {99});
			if (withBatchPeers != 0) {
				cb.template add<Position>(e, {1.0f, 2.0f, 3.0f});
				cb.template add<Acceleration>(e, {4.0f, 5.0f, 6.0f});
			}
			cb.commit();

			CHECK_FALSE(wld.has<InhWarrior>(e));
			CHECK(wld.has<InhUnit>(e));
			CHECK(wld.has_direct(e, h.unit));
			CHECK(wld.test_entity_archetype(e)->has_stored(h.unit));
			CHECK(wld.get<InhUnit>(e).hp == 99);
			if (withBatchPeers != 0) {
				CHECK(wld.get<Position>(e).x == 1.0f);
				CHECK(wld.get<Acceleration>(e).z == 6.0f);
			}

			// Opposite order: adding base while derived still provides it writes into derived, then delete removes both
			const auto eReverse = wld.add();
			wld.add<InhWarrior>(eReverse, {10, 20, {}});
			cb.template add<InhUnit>(eReverse, {77});
			cb.template del<InhWarrior>(eReverse);
			if (withBatchPeers != 0) {
				cb.template add<Position>(eReverse, {7.0f, 8.0f, 9.0f});
				cb.template add<Acceleration>(eReverse, {1.0f, 2.0f, 3.0f});
			}
			cb.commit();

			CHECK_FALSE(wld.has<InhWarrior>(eReverse));
			CHECK_FALSE(wld.has<InhUnit>(eReverse));
			if (withBatchPeers != 0)
				CHECK(wld.get<Position>(eReverse).y == 8.0f);

			// Bare add of base after deleting derived adds default-constructed direct base
			const auto eBare = wld.add();
			wld.add<InhWarrior>(eBare, {42, 7, {}});
			cb.template del<InhWarrior>(eBare);
			cb.template add<InhUnit>(eBare);
			if (withBatchPeers != 0) {
				cb.template add<Position>(eBare, {2.0f, 3.0f, 4.0f});
				cb.template add<Acceleration>(eBare, {5.0f, 6.0f, 7.0f});
			}
			cb.commit();

			CHECK_FALSE(wld.has<InhWarrior>(eBare));
			CHECK(wld.has<InhUnit>(eBare));
			CHECK(wld.test_entity_archetype(eBare)->has_stored(h.unit));
		}
	}

	SUBCASE("single-component reduction preserves writes around no-op base deletes") {
		TestWorld twld;
		UnitHierarchy h(wld);
		CmdBuffer cb(wld);

		// Entity provides InhUnit only through InhWarrior (providedByDerived)
		const auto e = wld.add();
		wld.add<InhWarrior>(e, {10, 20, {1.0, 2.0, 3.0}});

		cb.template set<InhUnit>(e, {77});
		cb.template del<InhUnit>(e);
		cb.commit();
		CHECK(wld.has<InhWarrior>(e));
		CHECK_FALSE(wld.test_entity_archetype(e)->has_stored(h.unit));
		CHECK(wld.get<InhWarrior>(e).hp == 77);
		CHECK(wld.get<InhWarrior>(e).rage == 20);

		cb.template del<InhUnit>(e);
		cb.template set<InhUnit>(e, {88});
		cb.commit();
		CHECK(wld.has<InhWarrior>(e));
		CHECK(wld.get<InhWarrior>(e).hp == 88);
		CHECK(wld.get<InhWarrior>(e).rage == 20);

		cb.template del<InhUnit>(e);
		cb.template add<InhUnit>(e, {99});
		cb.commit();
		CHECK(wld.has<InhWarrior>(e));
		CHECK_FALSE(wld.test_entity_archetype(e)->has_stored(h.unit));
		CHECK(wld.get<InhWarrior>(e).hp == 99);
		CHECK(wld.get<InhWarrior>(e).rage == 20);

		cb.template add<InhUnit>(e, {111});
		cb.template del<InhUnit>(e);
		cb.commit();
		CHECK(wld.has<InhWarrior>(e));
		CHECK(wld.get<InhWarrior>(e).hp == 111);
		CHECK(wld.get<InhWarrior>(e).rage == 20);

		// Bare re-add after no-op delete leaves derived payload intact
		cb.template del<InhUnit>(e);
		cb.template add<InhUnit>(e);
		cb.commit();
		CHECK(wld.has<InhWarrior>(e));
		CHECK(wld.get<InhWarrior>(e).hp == 111);
		CHECK(wld.get<InhWarrior>(e).rage == 20);

		// Entity storing both direct InhUnit and InhWarrior falls back to InhWarrior after direct base delete
		const auto both = wld.add();
		wld.add<InhUnit>(both, {5});
		wld.add<InhWarrior>(both, {50, 60, {}});
		cb.template del<InhUnit>(both);
		cb.template set<InhUnit>(both, {75});
		cb.commit();
		CHECK_FALSE(wld.test_entity_archetype(both)->has_stored(h.unit));
		CHECK(wld.has<InhUnit>(both));
		CHECK(wld.get<InhWarrior>(both).hp == 75);
		CHECK(wld.get<InhWarrior>(both).rage == 60);

		// Multi-level hierarchy single-group reduction
		const auto named = wld.add<InhNamed>().entity;
		const auto elite = wld.add<InhElite>().entity;
		wld.as(named, h.unit);
		wld.as(elite, named);
		const auto eMulti = wld.add();
		wld.add<InhElite>(eMulti, {11, 22, {}, 33});
		cb.template set<InhUnit>(eMulti, {44});
		cb.template del<InhUnit>(eMulti);
		cb.commit();
		CHECK(wld.get<InhElite>(eMulti).hp == 44);
		CHECK(wld.get<InhElite>(eMulti).rage == 22);
		CHECK(wld.get<InhElite>(eMulti).rank == 33);

		cb.template del<InhUnit>(eMulti);
		cb.template set<InhUnit>(eMulti, {55});
		cb.commit();
		CHECK(wld.get<InhElite>(eMulti).hp == 55);
		CHECK(wld.get<InhElite>(eMulti).rank == 33);

		// Directly stored base without any derived provider still reduces normally
		const auto direct = wld.add();
		wld.add<InhUnit>(direct, {10});
		cb.template set<InhUnit>(direct, {20});
		cb.template del<InhUnit>(direct);
		cb.commit();
		CHECK_FALSE(wld.has<InhUnit>(direct));
		wld.add<InhUnit>(direct, {25});
		cb.template del<InhUnit>(direct);
		cb.template add<InhUnit>(direct, {30});
		cb.commit();
		CHECK(wld.has<InhUnit>(direct));
		CHECK(wld.get<InhUnit>(direct).hp == 30);
		if constexpr (!std::is_same_v<CmdBuffer, ecs::CommandBufferPlainST>) {
			const auto absent = wld.add();
			cb.template del<InhUnit>(absent);
			cb.template add<InhUnit>(absent, {35});
			cb.commit();
			CHECK(wld.has<InhUnit>(absent));
			CHECK(wld.get<InhUnit>(absent).hp == 35);
		}
	}

	SUBCASE("operation sorting preserves recorded order between base and derived components") {
		for (int forceSort = 0; forceSort < 2; ++forceSort) {
			CAPTURE(forceSort);
			TestWorld twld;
			UnitHierarchy h(wld);
			(void)wld.add<Position>();
			(void)wld.add<Acceleration>();
			CHECK(h.unit.id() < h.warrior.id());
			CmdBuffer cb(wld);

			const auto seed = wld.add();
			const auto e1 = wld.add();
			const auto e2 = wld.add();
			const auto e3 = wld.add();
			const auto e4 = wld.add();
			const auto e5 = wld.add();
			const auto eTmp = cb.add();

			// add<Derived> then set<Base> (plus Position/Acceleration when forceSort != 0)
			cb.template add<InhWarrior>(e1, {10, 20, {}});
			if (forceSort != 0) {
				cb.template add<Position>(e1, {1.0f, 2.0f, 3.0f});
				cb.template add<Position>(seed, {9.0f, 9.0f, 9.0f});
			}
			cb.template set<InhUnit>(e1, {99});
			if (forceSort != 0)
				cb.template add<Acceleration>(e1, {4.0f, 5.0f, 6.0f});

			// add<Derived> then add<Base> writes into derived instead of storing direct base
			cb.template add<InhWarrior>(e2, {10, 25, {}});
			if (forceSort != 0)
				cb.template add<Position>(e2, {1.0f, 0.0f, 0.0f});
			cb.template add<InhUnit>(e2, {55});

			// add<Base> then add<Derived> keeps direct base separate from derived
			cb.template add<InhUnit>(e3, {55});
			if (forceSort != 0)
				cb.template add<Position>(e3, {2.0f, 0.0f, 0.0f});
			cb.template add<InhWarrior>(e3, {10, 30, {}});

			// set<Derived> then set<Base> vs set<Base> then set<Derived>
			wld.add<InhWarrior>(e4, {1, 2, {}});
			cb.template set<InhWarrior>(e4, {10, 35, {}});
			cb.template set<InhUnit>(e4, {88});

			wld.add<InhWarrior>(e5, {1, 2, {}});
			cb.template set<InhUnit>(e5, {77});
			if (forceSort != 0)
				cb.template add<Position>(e5, {3.0f, 0.0f, 0.0f});
			cb.template set<InhWarrior>(e5, {30, 40, {}});

			// Temporary entity with interleaved base/derived writes
			cb.template add<InhWarrior>(eTmp, {12, 34, {}});
			if (forceSort != 0)
				cb.template add<Position>(eTmp, {4.0f, 5.0f, 6.0f});
			cb.template set<InhUnit>(eTmp, {66});

			const auto tmpId = wld.size();
			cb.commit();

			CHECK(wld.get<InhWarrior>(e1).hp == 99);
			CHECK(wld.get<InhWarrior>(e1).rage == 20);
			if (forceSort != 0) {
				CHECK(wld.get<Position>(e1).x == 1.0f);
				CHECK(wld.get<Acceleration>(e1).z == 6.0f);
			}

			CHECK_FALSE(wld.test_entity_archetype(e2)->has_stored(h.unit));
			CHECK(wld.get<InhWarrior>(e2).hp == 55);
			CHECK(wld.get<InhWarrior>(e2).rage == 25);

			CHECK(wld.test_entity_archetype(e3)->has_stored(h.unit));
			CHECK(wld.get<InhUnit>(e3).hp == 55);
			CHECK(wld.get<InhWarrior>(e3).hp == 10);
			CHECK(wld.get<InhWarrior>(e3).rage == 30);

			CHECK(wld.get<InhWarrior>(e4).hp == 88);
			CHECK(wld.get<InhWarrior>(e4).rage == 35);

			CHECK(wld.get<InhWarrior>(e5).hp == 30);
			CHECK(wld.get<InhWarrior>(e5).rage == 40);

			const auto eTmpReal = wld.get(tmpId);
			CHECK(wld.get<InhWarrior>(eTmpReal).hp == 66);
			CHECK(wld.get<InhWarrior>(eTmpReal).rage == 34);
		}
	}

	SUBCASE("split groups and observers preserve base and derived semantics") {
		TestWorld twld;
		UnitHierarchy h(wld);

		uint32_t unitAdds = 0;
		int addSeenHp = -1;
		uint32_t unitSets = 0;
		int setSeenHp = -1;
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<InhUnit>()
				.on_each([&](ecs::Entity e) {
					++unitAdds;
					addSeenHp = wld.get<InhUnit>(e).hp;
				})
				.entity();
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<InhUnit>()
				.on_each([&](ecs::Entity e) {
					++unitSets;
					setSeenHp = wld.get<InhUnit>(e).hp;
				})
				.entity();

		CmdBuffer cb(wld);
		const auto e = wld.add();
		cb.template add<InhWarrior>(e, {15, 25, {}});
		cb.template set<InhUnit>(e, {85});
		cb.template add<Position>(e, {1.0f, 2.0f, 3.0f});
		cb.commit();
		CHECK(unitAdds == 1);
		CHECK(addSeenHp == 15);
		CHECK(unitSets == 1);
		CHECK(setSeenHp == 85);
		CHECK(wld.get<InhWarrior>(e).hp == 85);
		CHECK(wld.get<InhWarrior>(e).rage == 25);

		// Interleaved set -> add(Derived) -> set on an existing entity does not merge across Derived
		unitAdds = 0;
		unitSets = 0;
		const auto eSplit = wld.add();
		wld.add<InhWarrior>(eSplit, {1, 2, {}});
		unitAdds = 0;
		unitSets = 0;
		cb.template set<InhUnit>(eSplit, {11});
		cb.template del<InhWarrior>(eSplit);
		cb.template add<InhWarrior>(eSplit, {22, 33, {}});
		cb.template set<InhUnit>(eSplit, {44});
		cb.commit();
		CHECK(wld.get<InhWarrior>(eSplit).hp == 44);
		CHECK(wld.get<InhWarrior>(eSplit).rage == 33);
		CHECK(unitSets == 2);
		CHECK(setSeenHp == 44);
	}
}

TEST_CASE("Component inheritance - command buffer slice preserves inheritance order") {
	TestWorld twld;
	UnitHierarchy h(wld);
	ecs::CommandBufferST cb(wld);

	const auto e1 = wld.add();
	const auto e2 = wld.add();
	wld.add<InhWarrior>(e2, {5, 6, {}});

	const auto s0OpStart = cb.op_cnt();
	const auto s0TmpStart = cb.temp_cnt();
	cb.add<InhWarrior>(e1, {10, 20, {}});
	cb.set<InhUnit>(e1, {99});
	cb.add<Position>(e1, {1.0f, 2.0f, 3.0f});
	const ecs::CommandBufferSlice s0{s0OpStart, cb.op_cnt(), s0TmpStart, cb.temp_cnt()};

	const auto s1OpStart = cb.op_cnt();
	const auto s1TmpStart = cb.temp_cnt();
	cb.del<InhUnit>(e2);
	cb.set<InhUnit>(e2, {88});
	cb.del<InhWarrior>(e2);
	cb.add<InhUnit>(e2, {44});
	const ecs::CommandBufferSlice s1{s1OpStart, cb.op_cnt(), s1TmpStart, cb.temp_cnt()};

	cb.commit_slice(s0);
	cb.commit_slice(s1);
	cb.clear_buffer();

	CHECK(wld.get<InhWarrior>(e1).hp == 99);
	CHECK(wld.get<InhWarrior>(e1).rage == 20);
	CHECK(wld.get<Position>(e1).x == 1.0f);
	CHECK_FALSE(wld.has<InhWarrior>(e2));
	CHECK(wld.has<InhUnit>(e2));
	CHECK(wld.test_entity_archetype(e2)->has_stored(h.unit));
	CHECK(wld.get<InhUnit>(e2).hp == 44);
}

TEST_CASE_TEMPLATE(
		"Component inheritance - command buffer tags, multi-level, and sibling switches", CmdBuffer, ecs::CommandBufferST,
		ecs::CommandBufferMT, ecs::CommandBufferPlainST) {
	TestWorld twld;
	UnitHierarchy h(wld);
	(void)wld.add<Position>();
	(void)wld.add<Acceleration>();
	CmdBuffer cb(wld);

	// Tag inheritance: deleting derived tag then adding base tag (alongside batch peers) materializes base tag
	const auto tagBase = wld.add();
	wld.add(tagBase, ecs::Inheritable);
	const auto tagDerived = wld.add();
	wld.as(tagDerived, tagBase);

	const auto eTag = wld.add();
	wld.add(eTag, tagDerived);
	cb.del(eTag, tagDerived);
	cb.add(eTag, tagBase);
	cb.template add<Position>(eTag, {1.0f, 2.0f, 3.0f});
	cb.template add<Acceleration>(eTag, {4.0f, 5.0f, 6.0f});
	cb.commit();
	CHECK_FALSE(wld.has(eTag, tagDerived));
	CHECK(wld.has(eTag, tagBase));
	CHECK(wld.test_entity_archetype(eTag)->has_stored(tagBase));
	CHECK(wld.get<Position>(eTag).x == 1.0f);
	CHECK(wld.get<Acceleration>(eTag).z == 6.0f);

	// Multi-level: del<InhElite>; add<InhNamed>; set<InhUnit>
	const auto named = wld.add<InhNamed>().entity;
	const auto elite = wld.add<InhElite>().entity;
	wld.as(named, h.unit);
	wld.as(elite, named);
	const auto eMulti = wld.add();
	wld.add<InhElite>(eMulti, {1, 2, {}, 3});
	cb.template del<InhElite>(eMulti);
	cb.template add<InhNamed>(eMulti, {77, 88, {}});
	cb.template set<InhUnit>(eMulti, {99});
	cb.commit();
	CHECK_FALSE(wld.has<InhElite>(eMulti));
	CHECK(wld.has<InhNamed>(eMulti));
	CHECK(wld.has<InhUnit>(eMulti));
	CHECK_FALSE(wld.test_entity_archetype(eMulti)->has_stored(h.unit));
	CHECK(wld.get<InhNamed>(eMulti).hp == 99);
	CHECK(wld.get<InhNamed>(eMulti).rage == 88);

	// Sibling switch + base set: del<InhWarrior>; add<InhWizard>; set<InhUnit>
	const auto eSib = wld.add();
	wld.add<InhWarrior>(eSib, {10, 20, {}});
	cb.template del<InhWarrior>(eSib);
	cb.template add<InhWizard>(eSib, {2, 30});
	cb.template set<InhUnit>(eSib, {99});
	cb.template add<Position>(eSib, {5.0f, 6.0f, 7.0f});
	cb.template add<Acceleration>(eSib, {8.0f, 9.0f, 10.0f});
	cb.commit();
	CHECK_FALSE(wld.has<InhWarrior>(eSib));
	CHECK(wld.has<InhWizard>(eSib));
	CHECK(wld.get<InhWizard>(eSib).hp == 99);
	CHECK(wld.get<InhWizard>(eSib).mana == 30);
	CHECK(wld.get<Position>(eSib).y == 6.0f);

	// Base del+set mixed with two plain batch peers
	cb.template del<InhUnit>(eSib);
	cb.template set<InhUnit>(eSib, {123});
	cb.template set<Position>(eSib, {11.0f, 12.0f, 13.0f});
	cb.template set<Acceleration>(eSib, {14.0f, 15.0f, 16.0f});
	cb.commit();
	CHECK(wld.get<InhWizard>(eSib).hp == 123);
	CHECK(wld.get<InhWizard>(eSib).mana == 30);
	CHECK(wld.get<Position>(eSib).x == 11.0f);
	CHECK(wld.get<Acceleration>(eSib).z == 16.0f);
}

namespace {
	struct InheritedSparseVal {
		GAIA_STORAGE(Sparse);
		int v = 0;
	};
} // namespace

TEST_CASE("ComponentGetter::get resolves Is-inherited components") {
	TestWorld twld;
	const auto posEntity = wld.add<Position>().entity;
	const auto sparseEntity = wld.add<InheritedSparseVal>().entity;
	wld.add(posEntity, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add(sparseEntity, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto base = wld.prefab();
	wld.add<Position>(base, {10.0f, 20.0f, 30.0f});
	wld.add<InheritedSparseVal>(base, {99});

	const auto derived = wld.instantiate(base);

	const auto acc = wld.acc(derived);
	const auto& pos = acc.get<Position>();
	CHECK(pos.x == 10.0f);
	CHECK(pos.y == 20.0f);
	CHECK(pos.z == 30.0f);

	const auto& posByEntity = acc.get<Position>(posEntity);
	CHECK(posByEntity.x == 10.0f);

	const auto& sparseVal = acc.get<InheritedSparseVal>();
	CHECK(sparseVal.v == 99);
	CHECK(acc.get<InheritedSparseVal>(sparseEntity).v == 99);
}
