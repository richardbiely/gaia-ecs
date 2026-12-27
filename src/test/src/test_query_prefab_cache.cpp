#include "test_common.h"

#define TestWorld SparseTestWorld

TEST_CASE("Query - Iter is query component access") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto rabbit = wld.add();

	wld.as(mammal, animal);
	wld.as(rabbit, mammal);

	wld.add<Position>(animal, {4, 0, 0});
	wld.add<Position>(mammal, {1, 0, 0});
	wld.add<Position>(rabbit, {2, 0, 0});

	float semanticX = 0.0f;
	float directX = 0.0f;

	auto qSemantic = wld.query().all<Position>().is(animal);
	qSemantic.each([&](ecs::Iter& it) {
		auto posView = it.view<Position>();
		GAIA_EACH(it) {
			semanticX += posView[i].x;
		}
	});

	auto qDirect = wld.query().all<Position>().is(animal, ecs::QueryTermOptions{}.direct());
	qDirect.each([&](ecs::Iter& it) {
		auto posView = it.view<Position>();
		GAIA_EACH(it) {
			directX += posView[i].x;
		}
	});

	CHECK(semanticX == doctest::Approx(7.0f));
	CHECK(directX == doctest::Approx(1.0f));
}

TEST_CASE("Query - cached direct Is query without transitive descendants") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	wld.add(mammal, ecs::Pair(ecs::Is, animal));

	ecs::QueryTermOptions directOpts;
	directOpts.direct();

	auto q = wld.query().all(ecs::Pair(ecs::Is, animal), directOpts);
	auto& info = q.fetch();
	q.match_all(info);
	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == 1);

	const auto wolf = wld.add();
	wld.add(wolf, ecs::Pair(ecs::Is, mammal));
	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == 1);

	const auto reptile = wld.add();
	wld.add(reptile, ecs::Pair(ecs::Is, animal));
	CHECK(q.count() == 2);
	expect_exact_entities(q, {mammal, reptile});
	CHECK(info.cache_archetype_view().size() == 1);
}

TEST_CASE("Query - mixed semantic and direct Is terms") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto herbivore = wld.add();
	const auto carnivore = wld.add();
	const auto rabbit = wld.add();
	const auto hare = wld.add();
	const auto wolf = wld.add();

	wld.as(herbivore, animal);
	wld.as(carnivore, animal);
	wld.as(rabbit, herbivore);
	wld.as(hare, herbivore);
	wld.as(wolf, carnivore);

	ecs::QueryTermOptions directOpts;
	directOpts.direct();

	auto qDirectHerbivoreChildren =
			wld.uquery().all(ecs::Pair(ecs::Is, animal)).all(ecs::Pair(ecs::Is, herbivore), directOpts);
	CHECK(qDirectHerbivoreChildren.count() == 2);
	expect_exact_entities(qDirectHerbivoreChildren, {rabbit, hare});

	auto qExcludeDirectHerbivoreChildren =
			wld.uquery().all(ecs::Pair(ecs::Is, animal)).no(ecs::Pair(ecs::Is, herbivore), directOpts);
	CHECK(qExcludeDirectHerbivoreChildren.count() == 4);
	expect_exact_entities(qExcludeDirectHerbivoreChildren, {animal, herbivore, carnivore, wolf});
}

TEST_CASE("Query - direct Is QueryInput item with direct stored edges") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto wolf = wld.add();
	wld.add(mammal, ecs::Pair(ecs::Is, animal));
	wld.add(wolf, ecs::Pair(ecs::Is, mammal));

	ecs::QueryInput item{};
	item.op = ecs::QueryOpKind::All;
	item.access = ecs::QueryAccess::None;
	item.id = ecs::Pair(ecs::Is, animal);
	item.matchKind = ecs::QueryMatchKind::Direct;

	auto q = wld.query();
	q.add(item);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {mammal});
}

TEST_CASE("Query - cached query reverse-index revision changes only on membership changes") {
	TestWorld twld;

	auto q = wld.query().all<Position&>().all<Acceleration&>();
	auto& info = q.fetch();
	q.match_all(info);
	const auto revBefore = info.result_cache_rev();

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});
	CHECK(info.result_cache_rev() == revBefore);

	wld.add<Acceleration>(e, {4, 5, 6});
	const auto revAfterMembershipChange = info.result_cache_rev();
	CHECK(revAfterMembershipChange != revBefore);
	CHECK(info.cache_archetype_view().size() == 1);

	info.invalidate_result();
	q.match_all(info);
	CHECK(info.result_cache_rev() == revAfterMembershipChange);
	CHECK(info.cache_archetype_view().size() == 1);
}

TEST_CASE("Query - cached direct typed query excludes prefab archetypes") {
	TestWorld twld;

	const auto entity = wld.add();
	wld.add<Position>(entity, {1, 0, 0});

	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {10, 0, 0});

	auto q = wld.query().all<Position>();
	auto& info = q.fetch();

	uint32_t count = 0;
	float sum = 0.0f;
	q.each([&](const Position& pos) {
		++count;
		sum += pos.x;
	});

	CHECK(info.result_cache_may_need_prefab_filter());
	CHECK(count == 1);
	CHECK(sum == doctest::Approx(1.0f));
}

TEST_CASE("Query - cached flattened direct typed query maps single callback arg") {
	TestWorld twld;

	constexpr uint32_t EntityCount = 1100;
	GAIA_FOR(EntityCount) {
		const auto parent = wld.add();
		const auto entity = wld.add();
		wld.add<Position>(entity, {1.0f, 0.0f, 0.0f});
		wld.add<Acceleration>(entity, {7.0f, 0.0f, 0.0f});
		wld.add(entity, ecs::Pair(ecs::ChildOf, parent));
	}

	auto q = wld.query().all<Position>().all<Acceleration>();
	uint32_t count = 0;
	float sum = 0.0f;
	q.each([&](const Acceleration& accel) {
		++count;
		sum += accel.x;
	});

	CHECK(count == EntityCount);
	CHECK(sum == doctest::Approx((float)EntityCount * 7.0f));
}

TEST_CASE("Query - cached flattened direct typed query maps multiple callback args") {
	TestWorld twld;

	constexpr uint32_t EntityCount = 1100;
	GAIA_FOR(EntityCount) {
		const auto parent = wld.add();
		const auto entity = wld.add();
		wld.add<Position>(entity, {1.0f, 0.0f, 0.0f});
		wld.add<Acceleration>(entity, {3.0f, 0.0f, 0.0f});
		wld.add<Rotation>(entity, {5.0f, 0.0f, 0.0f, 1.0f});
		wld.add(entity, ecs::Pair(ecs::ChildOf, parent));
	}

	auto q = wld.query().all<Position>().all<Acceleration>().all<Rotation>();
	uint32_t count = 0;
	float sum = 0.0f;
	q.each([&](const Rotation& rot, const Acceleration& accel) {
		++count;
		sum += rot.x + accel.x;
	});

	CHECK(count == EntityCount);
	CHECK(sum == doctest::Approx((float)EntityCount * 8.0f));
}

TEST_CASE("Query - cached dynamic query after input changes") {
	TestWorld twld;

	auto rel = wld.add();
	auto tgtA = wld.add();
	auto tgtB = wld.add();

	auto eA = wld.add();
	wld.add(eA, ecs::Pair(rel, tgtA));

	auto eB = wld.add();
	wld.add(eB, ecs::Pair(rel, tgtB));

	auto q = wld.query().all(ecs::Pair(rel, ecs::Var0));
	q.set_var(ecs::Var0, tgtA);

	auto& info = q.fetch();
	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(info.cache_archetype_view().size() == 1);
	CHECK(q.count() == 1);

	q.match_all(info);
	CHECK(info.result_cache_rev() == revA);
	CHECK(q.count() == 1);

	q.set_var(ecs::Var0, tgtB);
	auto& infoB = q.fetch();
	CHECK(&infoB == &info);
	q.match_all(infoB);
	const auto revB = info.result_cache_rev();
	CHECK(revB != revA);
	CHECK(info.cache_archetype_view().size() == 1);
	CHECK(q.count() == 1);

	q.match_all(info);
	CHECK(info.result_cache_rev() == revB);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached direct-source query after source changes") {
	TestWorld twld;

	auto source = wld.add();
	auto q = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(source));
	auto& info = q.fetch();

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});

	q.match_all(info);
	const auto revEmpty = info.result_cache_rev();
	CHECK(q.count() == 0);

	q.match_all(info);
	CHECK(info.result_cache_rev() == revEmpty);
	CHECK(q.count() == 0);

	wld.add<Acceleration>(source, {1, 2, 3});
	q.match_all(info);
	const auto revFilled = info.result_cache_rev();
	CHECK(revFilled != revEmpty);
	CHECK(q.count() == 1);
	CHECK(info.result_cache_rev() == revFilled);

	wld.del<Acceleration>(source);
	q.match_all(info);
	CHECK(info.result_cache_rev() != revFilled);
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached direct-source query with unrelated archetype changes") {
	TestWorld twld;

	auto source = wld.add();
	wld.add<Acceleration>(source, {1, 2, 3});

	auto q = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(source));
	auto& info = q.fetch();

	auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(q.count() == 1);

	auto unrelated = wld.add();
	wld.add<Rotation>(unrelated, {4, 5, 6, 0});
	wld.add<Scale>(unrelated, {7, 8, 9});

	q.match_all(info);
	CHECK(info.result_cache_rev() == revA);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached direct-source query with deleted source entities") {
	TestWorld twld;

	auto source = wld.add();
	wld.add<Acceleration>(source, {1, 2, 3});

	auto q = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(source));
	auto& info = q.fetch();

	auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(q.count() == 1);

	wld.del(source);

	q.match_all(info);
	CHECK(info.result_cache_rev() != revA);
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached direct-source query ignores recycled source ids") {
	TestWorld twld;

	const auto source = wld.add();
	wld.add<Acceleration>(source, {1, 2, 3});

	auto q = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(source));
	auto& info = q.fetch();

	const auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(q.count() == 1);

	wld.del(source);
	wld.update();

	const auto recycled = wld.add();
	CHECK(recycled.id() == source.id());
	CHECK(recycled.gen() != source.gen());
	wld.add<Acceleration>(recycled, {4, 5, 6});

	q.match_all(info);
	CHECK(info.result_cache_rev() != revA);
	CHECK(q.count() == 0);

	auto freshQuery = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(recycled));
	CHECK(freshQuery.count() == 1);
}

TEST_CASE("Query - direct-source query ignores recycled source ids") {
	TestWorld twld;

	const auto source = wld.add();
	wld.add<Acceleration>(source, {1, 2, 3});

	auto q = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(source));

	const auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	CHECK(q.count() == 1);

	wld.del(source);
	wld.update();

	const auto recycled = wld.add();
	CHECK(recycled.id() == source.id());
	CHECK(recycled.gen() != source.gen());
	wld.add<Acceleration>(recycled, {4, 5, 6});

	CHECK(q.count() == 0);

	auto freshQuery = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(recycled));
	CHECK(freshQuery.count() == 1);
}

TEST_CASE("Query - direct-source negative term tracks source changes") {
	TestWorld twld;

	struct Blocked {};

	const auto source = wld.add();
	const auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	auto q = wld.query().all<Position>().no<Blocked>(ecs::QueryTermOptions{}.src(source));
	CHECK(q.count() == 1);

	wld.add<Blocked>(source);
	CHECK(q.count() == 0);

	wld.del<Blocked>(source);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached direct-source negative term tracks source changes") {
	TestWorld twld;

	struct Blocked {};

	const auto source = wld.add();
	const auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	auto q = wld.query().all<Position>().no<Blocked>(ecs::QueryTermOptions{}.src(source));
	auto& info = q.fetch();

	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(q.count() == 1);

	wld.add<Blocked>(source);
	q.match_all(info);
	const auto revB = info.result_cache_rev();
	CHECK(revB != revA);
	CHECK(q.count() == 0);

	wld.del<Blocked>(source);
	q.match_all(info);
	CHECK(info.result_cache_rev() != revB);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - direct-source or term tracks source changes") {
	TestWorld twld;

	const auto source = wld.add();
	const auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	auto q = wld.query().all<Position>().or_<Acceleration>(ecs::QueryTermOptions{}.src(source));
	CHECK(q.count() == 0);

	wld.add<Acceleration>(source, {4, 5, 6});
	CHECK(q.count() == 1);

	wld.del<Acceleration>(source);
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached direct-source or term tracks source changes") {
	TestWorld twld;

	const auto source = wld.add();
	const auto matched = wld.add();
	wld.add<Position>(matched, {1, 2, 3});

	auto q = wld.query().all<Position>().or_<Acceleration>(ecs::QueryTermOptions{}.src(source));
	auto& info = q.fetch();

	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(q.count() == 0);

	wld.add<Acceleration>(source, {4, 5, 6});
	q.match_all(info);
	const auto revB = info.result_cache_rev();
	CHECK(revB != revA);
	CHECK(q.count() == 1);

	wld.del<Acceleration>(source);
	q.match_all(info);
	CHECK(info.result_cache_rev() != revB);
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached traversed-source query after traversal changes") {
	TestWorld twld;

	auto root = wld.add();
	auto parent = wld.add();
	auto scene = wld.add();
	wld.child(scene, parent);
	wld.child(parent, root);

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});

	auto q = wld.query()
							 .cache_src_trav(ecs::MaxCacheSrcTrav)
							 .all<Position>()
							 .all<Acceleration>(ecs::QueryTermOptions{}.src(scene).trav_parent());
	auto& info = q.fetch();

	q.match_all(info);
	const auto revEmpty = info.result_cache_rev();
	CHECK(q.count() == 0);

	q.match_all(info);
	CHECK(info.result_cache_rev() == revEmpty);
	CHECK(q.count() == 0);

	wld.add<Acceleration>(parent, {1, 2, 3});
	q.match_all(info);
	const auto revParent = info.result_cache_rev();
	CHECK(revParent != revEmpty);
	CHECK(q.count() == 1);

	q.match_all(info);
	CHECK(info.result_cache_rev() == revParent);
	CHECK(q.count() == 1);

	wld.del<Acceleration>(parent);
	wld.add<Acceleration>(root, {4, 5, 6});
	q.match_all(info);
	CHECK(info.result_cache_rev() != revParent);
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached Parent traversed-source query after reparent") {
	TestWorld twld;

	const auto rootA = wld.add();
	const auto rootB = wld.add();
	const auto parentA = wld.add();
	const auto parentB = wld.add();
	const auto scene = wld.add();
	wld.parent(scene, parentA);
	wld.parent(parentA, rootA);
	wld.parent(parentB, rootB);
	wld.add<Acceleration>(parentA, {1, 2, 3});

	const auto e = wld.add();
	wld.add<Position>(e, {4, 5, 6});

	auto q = wld.query()
							 .cache_src_trav(ecs::MaxCacheSrcTrav)
							 .all<Position>()
							 .all<Acceleration>(ecs::QueryTermOptions{}.src(scene).trav_parent(ecs::Parent));
	auto& info = q.fetch();

	q.match_all(info);
	const auto revParentA = info.result_cache_rev();
	CHECK(q.count() == 1);

	wld.parent(scene, parentB);
	q.match_all(info);
	const auto revParentB = info.result_cache_rev();
	CHECK(revParentB != revParentA);
	CHECK(q.count() == 0);

	wld.add<Acceleration>(parentB, {7, 8, 9});
	q.match_all(info);
	CHECK(info.result_cache_rev() != revParentB);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached Parent traversed-source query after source subtree delete") {
	TestWorld twld;

	const auto root = wld.add();
	const auto parent = wld.add();
	const auto scene = wld.add();
	wld.parent(scene, parent);
	wld.parent(parent, root);
	wld.add<Acceleration>(parent, {1, 2, 3});

	const auto e = wld.add();
	wld.add<Position>(e, {4, 5, 6});

	auto q = wld.query()
							 .cache_src_trav(ecs::MaxCacheSrcTrav)
							 .all<Position>()
							 .all<Acceleration>(ecs::QueryTermOptions{}.src(scene).trav_parent(ecs::Parent));
	auto& info = q.fetch();

	q.match_all(info);
	const auto revParent = info.result_cache_rev();
	CHECK(q.count() == 1);

	wld.del(parent);
	wld.update();

	q.match_all(info);
	CHECK(info.result_cache_rev() != revParent);
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached traversed-source query with unrelated archetype changes") {
	TestWorld twld;

	auto root = wld.add();
	auto parent = wld.add();
	auto scene = wld.add();
	wld.child(scene, parent);
	wld.child(parent, root);
	wld.add<Acceleration>(parent, {1, 2, 3});

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});

	auto q = wld.query()
							 .cache_src_trav(ecs::MaxCacheSrcTrav)
							 .all<Position>()
							 .all<Acceleration>(ecs::QueryTermOptions{}.src(scene).trav_parent());
	auto& info = q.fetch();

	q.match_all(info);
	const auto revA = info.result_cache_rev();
	CHECK(q.count() == 1);

	auto unrelated = wld.add();
	wld.add<Rotation>(unrelated, {4, 5, 6, 0});
	wld.add<Scale>(unrelated, {7, 8, 9});

	q.match_all(info);
	CHECK(info.result_cache_rev() == revA);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached down traversed-source query after reparent") {
	TestWorld twld;

	const auto childOfRootA = wld.add();
	const auto childOfRootB = wld.add();
	const auto childOfSource = wld.add();
	const auto parentRootA = wld.add();
	const auto parentRootB = wld.add();
	const auto parentSource = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add<Acceleration>(childOfSource, {4, 5, 6});
	wld.add<Acceleration>(parentSource, {7, 8, 9});
	wld.child(childOfSource, childOfRootA);
	wld.parent(parentSource, parentRootA);

	auto childOfOldRoot = wld.query()
														.cache_src_trav(ecs::MaxCacheSrcTrav)
														.all<Position>()
														.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRootA).trav_down(ecs::ChildOf));
	auto childOfNewRoot = wld.query()
														.cache_src_trav(ecs::MaxCacheSrcTrav)
														.all<Position>()
														.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRootB).trav_down(ecs::ChildOf));
	auto parentOldRoot = wld.query()
													 .cache_src_trav(ecs::MaxCacheSrcTrav)
													 .all<Position>()
													 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRootA).trav_down(ecs::Parent));
	auto parentNewRoot = wld.query()
													 .cache_src_trav(ecs::MaxCacheSrcTrav)
													 .all<Position>()
													 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRootB).trav_down(ecs::Parent));

	auto& childOfOldInfo = childOfOldRoot.fetch();
	auto& childOfNewInfo = childOfNewRoot.fetch();
	auto& parentOldInfo = parentOldRoot.fetch();
	auto& parentNewInfo = parentNewRoot.fetch();

	childOfOldRoot.match_all(childOfOldInfo);
	childOfNewRoot.match_all(childOfNewInfo);
	parentOldRoot.match_all(parentOldInfo);
	parentNewRoot.match_all(parentNewInfo);
	const auto childOfOldRev = childOfOldInfo.result_cache_rev();
	const auto childOfNewRev = childOfNewInfo.result_cache_rev();
	const auto parentOldRev = parentOldInfo.result_cache_rev();
	const auto parentNewRev = parentNewInfo.result_cache_rev();
	CHECK(childOfOldRoot.count() == 1);
	CHECK(childOfNewRoot.count() == 0);
	CHECK(parentOldRoot.count() == 1);
	CHECK(parentNewRoot.count() == 0);

	wld.child(childOfSource, childOfRootB);
	wld.parent(parentSource, parentRootB);

	childOfOldRoot.match_all(childOfOldInfo);
	childOfNewRoot.match_all(childOfNewInfo);
	parentOldRoot.match_all(parentOldInfo);
	parentNewRoot.match_all(parentNewInfo);
	CHECK(childOfOldInfo.result_cache_rev() != childOfOldRev);
	CHECK(childOfNewInfo.result_cache_rev() != childOfNewRev);
	CHECK(parentOldInfo.result_cache_rev() != parentOldRev);
	CHECK(parentNewInfo.result_cache_rev() != parentNewRev);
	CHECK(childOfOldRoot.count() == 0);
	CHECK(childOfNewRoot.count() == 1);
	CHECK(parentOldRoot.count() == 0);
	CHECK(parentNewRoot.count() == 1);
}

TEST_CASE("Query - cached down traversed-source query after subtree delete") {
	TestWorld twld;

	const auto childOfRoot = wld.add();
	const auto childOfSource = wld.add();
	const auto childOfLeaf = wld.add();
	const auto parentRoot = wld.add();
	const auto parentSource = wld.add();
	const auto parentLeaf = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add<Acceleration>(childOfLeaf, {4, 5, 6});
	wld.add<Acceleration>(parentLeaf, {7, 8, 9});
	wld.child(childOfSource, childOfRoot);
	wld.child(childOfLeaf, childOfSource);
	wld.parent(parentSource, parentRoot);
	wld.parent(parentLeaf, parentSource);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRoot).trav_down(ecs::ChildOf));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRoot).trav_down(ecs::Parent));
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.del(childOfSource);
	wld.del(parentSource);
	wld.update();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRev);
	CHECK(parentInfo.result_cache_rev() != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);
}

TEST_CASE("Query - cached down traversed-source query skips disabled subtrees") {
	TestWorld twld;

	const auto childOfRoot = wld.add();
	const auto childOfSource = wld.add();
	const auto childOfLeaf = wld.add();
	const auto parentRoot = wld.add();
	const auto parentSource = wld.add();
	const auto parentLeaf = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add<Acceleration>(childOfLeaf, {4, 5, 6});
	wld.add<Acceleration>(parentLeaf, {7, 8, 9});
	wld.child(childOfSource, childOfRoot);
	wld.child(childOfLeaf, childOfSource);
	wld.parent(parentSource, parentRoot);
	wld.parent(parentLeaf, parentSource);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRoot).trav_down(ecs::ChildOf));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRoot).trav_down(ecs::Parent));
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.enable(childOfSource, false);
	wld.enable(parentSource, false);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRev);
	CHECK(parentInfo.result_cache_rev() != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);

	wld.enable(childOfSource, true);
	wld.enable(parentSource, true);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);
}

TEST_CASE("Query - cached up traversed-source query skips disabled ancestors") {
	TestWorld twld;

	const auto childOfRoot = wld.add();
	const auto childOfParent = wld.add();
	const auto childOfSource = wld.add();
	const auto parentRoot = wld.add();
	const auto parentParent = wld.add();
	const auto parentSource = wld.add();
	const auto childOfMatch = wld.add();
	const auto parentMatch = wld.add();

	wld.add<Position>(childOfMatch, {1, 2, 3});
	wld.add<Position>(parentMatch, {4, 5, 6});
	wld.add<Acceleration>(childOfParent, {7, 8, 9});
	wld.add<Acceleration>(parentParent, {10, 11, 12});
	wld.child(childOfSource, childOfParent);
	wld.child(childOfParent, childOfRoot);
	wld.parent(parentSource, parentParent);
	wld.parent(parentParent, parentRoot);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfSource).trav_parent(ecs::ChildOf));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentSource).trav_parent(ecs::Parent));
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 2);
	CHECK(parentQuery.count() == 2);

	wld.enable(childOfParent, false);
	wld.enable(parentParent, false);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRev);
	CHECK(parentInfo.result_cache_rev() != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);

	wld.enable(childOfParent, true);
	wld.enable(parentParent, true);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfQuery.count() == 2);
	CHECK(parentQuery.count() == 2);
}

TEST_CASE("Query - mixed dynamic traversed-source query after reparent") {
	TestWorld twld;

	const auto tagRel = wld.add();
	const auto tag = wld.add();
	const auto childOfRootA = wld.add();
	const auto childOfRootB = wld.add();
	const auto childOfSource = wld.add();
	const auto parentRootA = wld.add();
	const auto parentRootB = wld.add();
	const auto parentSource = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add(match, ecs::Pair(tagRel, tag));
	wld.add<Acceleration>(childOfSource, {4, 5, 6});
	wld.add<Acceleration>(parentSource, {7, 8, 9});
	wld.child(childOfSource, childOfRootA);
	wld.parent(parentSource, parentRootA);

	auto childOfOldRoot = wld.query()
														.cache_src_trav(ecs::MaxCacheSrcTrav)
														.all<Position>()
														.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRootA).trav_down(ecs::ChildOf))
														.all(ecs::Pair(tagRel, ecs::Var0));
	auto childOfNewRoot = wld.query()
														.cache_src_trav(ecs::MaxCacheSrcTrav)
														.all<Position>()
														.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRootB).trav_down(ecs::ChildOf))
														.all(ecs::Pair(tagRel, ecs::Var0));
	auto parentOldRoot = wld.query()
													 .cache_src_trav(ecs::MaxCacheSrcTrav)
													 .all<Position>()
													 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRootA).trav_down(ecs::Parent))
													 .all(ecs::Pair(tagRel, ecs::Var0));
	auto parentNewRoot = wld.query()
													 .cache_src_trav(ecs::MaxCacheSrcTrav)
													 .all<Position>()
													 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRootB).trav_down(ecs::Parent))
													 .all(ecs::Pair(tagRel, ecs::Var0));
	childOfOldRoot.set_var(ecs::Var0, tag);
	childOfNewRoot.set_var(ecs::Var0, tag);
	parentOldRoot.set_var(ecs::Var0, tag);
	parentNewRoot.set_var(ecs::Var0, tag);

	auto& childOfOldInfo = childOfOldRoot.fetch();
	auto& childOfNewInfo = childOfNewRoot.fetch();
	auto& parentOldInfo = parentOldRoot.fetch();
	auto& parentNewInfo = parentNewRoot.fetch();

	childOfOldRoot.match_all(childOfOldInfo);
	childOfNewRoot.match_all(childOfNewInfo);
	parentOldRoot.match_all(parentOldInfo);
	parentNewRoot.match_all(parentNewInfo);
	const auto childOfOldRev = childOfOldInfo.result_cache_rev();
	const auto childOfNewRev = childOfNewInfo.result_cache_rev();
	const auto parentOldRev = parentOldInfo.result_cache_rev();
	const auto parentNewRev = parentNewInfo.result_cache_rev();
	CHECK(childOfOldRoot.count() == 1);
	CHECK(childOfNewRoot.count() == 0);
	CHECK(parentOldRoot.count() == 1);
	CHECK(parentNewRoot.count() == 0);

	wld.child(childOfSource, childOfRootB);
	wld.parent(parentSource, parentRootB);

	childOfOldRoot.match_all(childOfOldInfo);
	childOfNewRoot.match_all(childOfNewInfo);
	parentOldRoot.match_all(parentOldInfo);
	parentNewRoot.match_all(parentNewInfo);
	CHECK(childOfOldInfo.result_cache_rev() != childOfOldRev);
	CHECK(childOfNewInfo.result_cache_rev() != childOfNewRev);
	CHECK(parentOldInfo.result_cache_rev() != parentOldRev);
	CHECK(parentNewInfo.result_cache_rev() != parentNewRev);
	CHECK(childOfOldRoot.count() == 0);
	CHECK(childOfNewRoot.count() == 1);
	CHECK(parentOldRoot.count() == 0);
	CHECK(parentNewRoot.count() == 1);
}

TEST_CASE("Query - mixed dynamic up traversed-source query after reparent") {
	TestWorld twld;

	const auto tagRel = wld.add();
	const auto tag = wld.add();
	const auto childOfParentA = wld.add();
	const auto childOfParentB = wld.add();
	const auto childOfSource = wld.add();
	const auto parentParentA = wld.add();
	const auto parentParentB = wld.add();
	const auto parentSource = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add(match, ecs::Pair(tagRel, tag));
	wld.add<Acceleration>(childOfParentA, {4, 5, 6});
	wld.add<Acceleration>(parentParentA, {7, 8, 9});
	wld.child(childOfSource, childOfParentA);
	wld.parent(parentSource, parentParentA);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfSource).trav_parent(ecs::ChildOf))
													.all(ecs::Pair(tagRel, ecs::Var0));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentSource).trav_parent(ecs::Parent))
												 .all(ecs::Pair(tagRel, ecs::Var0));
	childOfQuery.set_var(ecs::Var0, tag);
	parentQuery.set_var(ecs::Var0, tag);
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRevA = childOfInfo.result_cache_rev();
	const auto parentRevA = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.child(childOfSource, childOfParentB);
	wld.parent(parentSource, parentParentB);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRevB = childOfInfo.result_cache_rev();
	const auto parentRevB = parentInfo.result_cache_rev();
	CHECK(childOfRevB != childOfRevA);
	CHECK(parentRevB != parentRevA);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);

	wld.add<Acceleration>(childOfParentB, {10, 11, 12});
	wld.add<Acceleration>(parentParentB, {13, 14, 15});

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRevB);
	CHECK(parentInfo.result_cache_rev() != parentRevB);
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);
}

TEST_CASE("Query - mixed dynamic up traversed-source query skips disabled ancestors") {
	TestWorld twld;

	const auto tagRel = wld.add();
	const auto tag = wld.add();
	const auto childOfRoot = wld.add();
	const auto childOfParent = wld.add();
	const auto childOfSource = wld.add();
	const auto parentRoot = wld.add();
	const auto parentParent = wld.add();
	const auto parentSource = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add(match, ecs::Pair(tagRel, tag));
	wld.add<Acceleration>(childOfParent, {4, 5, 6});
	wld.add<Acceleration>(parentParent, {7, 8, 9});
	wld.child(childOfSource, childOfParent);
	wld.child(childOfParent, childOfRoot);
	wld.parent(parentSource, parentParent);
	wld.parent(parentParent, parentRoot);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfSource).trav_parent(ecs::ChildOf))
													.all(ecs::Pair(tagRel, ecs::Var0));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentSource).trav_parent(ecs::Parent))
												 .all(ecs::Pair(tagRel, ecs::Var0));
	childOfQuery.set_var(ecs::Var0, tag);
	parentQuery.set_var(ecs::Var0, tag);
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.enable(childOfParent, false);
	wld.enable(parentParent, false);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfDisabledRev = childOfInfo.result_cache_rev();
	const auto parentDisabledRev = parentInfo.result_cache_rev();
	CHECK(childOfDisabledRev != childOfRev);
	CHECK(parentDisabledRev != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);

	wld.enable(childOfParent, true);
	wld.enable(parentParent, true);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfDisabledRev);
	CHECK(parentInfo.result_cache_rev() != parentDisabledRev);
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);
}

TEST_CASE("Query - mixed dynamic up traversed-source query after source subtree delete") {
	TestWorld twld;

	const auto tagRel = wld.add();
	const auto tag = wld.add();
	const auto childOfRoot = wld.add();
	const auto childOfParent = wld.add();
	const auto childOfSource = wld.add();
	const auto parentRoot = wld.add();
	const auto parentParent = wld.add();
	const auto parentSource = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add(match, ecs::Pair(tagRel, tag));
	wld.add<Acceleration>(childOfParent, {4, 5, 6});
	wld.add<Acceleration>(parentParent, {7, 8, 9});
	wld.child(childOfSource, childOfParent);
	wld.child(childOfParent, childOfRoot);
	wld.parent(parentSource, parentParent);
	wld.parent(parentParent, parentRoot);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfSource).trav_parent(ecs::ChildOf))
													.all(ecs::Pair(tagRel, ecs::Var0));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentSource).trav_parent(ecs::Parent))
												 .all(ecs::Pair(tagRel, ecs::Var0));
	childOfQuery.set_var(ecs::Var0, tag);
	parentQuery.set_var(ecs::Var0, tag);
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.del(childOfParent);
	wld.del(parentParent);
	wld.update();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRev);
	CHECK(parentInfo.result_cache_rev() != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);
}

TEST_CASE("Query - mixed dynamic traversed-source query skips disabled subtrees") {
	TestWorld twld;

	const auto tagRel = wld.add();
	const auto tag = wld.add();
	const auto childOfRoot = wld.add();
	const auto childOfSource = wld.add();
	const auto childOfLeaf = wld.add();
	const auto parentRoot = wld.add();
	const auto parentSource = wld.add();
	const auto parentLeaf = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add(match, ecs::Pair(tagRel, tag));
	wld.add<Acceleration>(childOfLeaf, {4, 5, 6});
	wld.add<Acceleration>(parentLeaf, {7, 8, 9});
	wld.child(childOfSource, childOfRoot);
	wld.child(childOfLeaf, childOfSource);
	wld.parent(parentSource, parentRoot);
	wld.parent(parentLeaf, parentSource);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRoot).trav_down(ecs::ChildOf))
													.all(ecs::Pair(tagRel, ecs::Var0));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRoot).trav_down(ecs::Parent))
												 .all(ecs::Pair(tagRel, ecs::Var0));
	childOfQuery.set_var(ecs::Var0, tag);
	parentQuery.set_var(ecs::Var0, tag);
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.enable(childOfSource, false);
	wld.enable(parentSource, false);

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRev);
	CHECK(parentInfo.result_cache_rev() != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);
}

TEST_CASE("Query - mixed dynamic traversed-source query after subtree delete") {
	TestWorld twld;

	const auto tagRel = wld.add();
	const auto tag = wld.add();
	const auto childOfRoot = wld.add();
	const auto childOfSource = wld.add();
	const auto childOfLeaf = wld.add();
	const auto parentRoot = wld.add();
	const auto parentSource = wld.add();
	const auto parentLeaf = wld.add();
	const auto match = wld.add();

	wld.add<Position>(match, {1, 2, 3});
	wld.add(match, ecs::Pair(tagRel, tag));
	wld.add<Acceleration>(childOfLeaf, {4, 5, 6});
	wld.add<Acceleration>(parentLeaf, {7, 8, 9});
	wld.child(childOfSource, childOfRoot);
	wld.child(childOfLeaf, childOfSource);
	wld.parent(parentSource, parentRoot);
	wld.parent(parentLeaf, parentSource);

	auto childOfQuery = wld.query()
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>()
													.all<Acceleration>(ecs::QueryTermOptions{}.src(childOfRoot).trav_down(ecs::ChildOf))
													.all(ecs::Pair(tagRel, ecs::Var0));
	auto parentQuery = wld.query()
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>()
												 .all<Acceleration>(ecs::QueryTermOptions{}.src(parentRoot).trav_down(ecs::Parent))
												 .all(ecs::Pair(tagRel, ecs::Var0));
	childOfQuery.set_var(ecs::Var0, tag);
	parentQuery.set_var(ecs::Var0, tag);
	auto& childOfInfo = childOfQuery.fetch();
	auto& parentInfo = parentQuery.fetch();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	const auto childOfRev = childOfInfo.result_cache_rev();
	const auto parentRev = parentInfo.result_cache_rev();
	CHECK(childOfQuery.count() == 1);
	CHECK(parentQuery.count() == 1);

	wld.del(childOfSource);
	wld.del(parentSource);
	wld.update();

	childOfQuery.match_all(childOfInfo);
	parentQuery.match_all(parentInfo);
	CHECK(childOfInfo.result_cache_rev() != childOfRev);
	CHECK(parentInfo.result_cache_rev() != parentRev);
	CHECK(childOfQuery.count() == 0);
	CHECK(parentQuery.count() == 0);
}

TEST_CASE("Query - source traversal snapshot caching is opt-in for cached traversed-source queries") {
	TestWorld twld;

	auto source = wld.add();
	auto rel = wld.add();

	auto qDefault = wld.query().all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(source).trav(rel));
	auto qOptIn = wld.query()
										.cache_src_trav(ecs::MaxCacheSrcTrav)
										.all<Position>()
										.all<Acceleration>(ecs::QueryTermOptions{}.src(source).trav(rel));

	CHECK(qDefault.cache_policy() == ecs::QueryCachePolicy::Dynamic);
	CHECK(qOptIn.cache_policy() == ecs::QueryCachePolicy::Dynamic);
	CHECK(qDefault.cache_src_trav() == 0);
	CHECK(qOptIn.cache_src_trav() > 0);
}

TEST_CASE("Query - capped traversed-source snapshots fall back to lazy rebuild") {
	TestWorld twld;

	auto root = wld.add();
	auto parent = wld.add();
	auto scene = wld.add();
	wld.child(scene, parent);
	wld.child(parent, root);

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});
	wld.add<Acceleration>(root, {4, 5, 6});

	auto q = wld.query().cache_src_trav(2).all<Position>().all<Acceleration>(ecs::QueryTermOptions{}.src(scene).trav());
	auto& info = q.fetch();

	q.match_all(info);
	CHECK(q.count() == 1);
	const auto revA = info.result_cache_rev();
	const auto passA = info.test_match_pass_count();

	q.match_all(info);
	const auto revB = info.result_cache_rev();
	CHECK(revB == revA);
	CHECK(info.test_match_pass_count() == passA + 1);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - dependency metadata") {
	TestWorld twld;

	auto rel = wld.add();
	auto source = wld.add();

	auto qStructural = wld.query().all<Position>().or_<Scale>().no<Acceleration>().any<Rotation>();
	const auto& depsStructural = qStructural.fetch().ctx().data.deps;
	CHECK(depsStructural.has_dep_flag(ecs::QueryCtx::DependencyHasPositiveTerms));
	CHECK(depsStructural.has_dep_flag(ecs::QueryCtx::DependencyHasNegativeTerms));
	CHECK(depsStructural.has_dep_flag(ecs::QueryCtx::DependencyHasAnyTerms));
	CHECK(!depsStructural.has_dep_flag(ecs::QueryCtx::DependencyHasSourceTerms));
	CHECK(!depsStructural.has_dep_flag(ecs::QueryCtx::DependencyHasVariableTerms));
	CHECK(depsStructural.create_selectors_view().size() == 1);
	CHECK(depsStructural.exclusions_view().size() == 1);
	CHECK(core::has(depsStructural.create_selectors_view(), wld.get<Position>()));
	CHECK(core::has(depsStructural.exclusions_view(), wld.get<Acceleration>()));

	auto qOrOnly = wld.query().or_<Position>().or_<Scale>();
	const auto& depsOrOnly = qOrOnly.fetch().ctx().data.deps;
	CHECK(depsOrOnly.has_dep_flag(ecs::QueryCtx::DependencyHasPositiveTerms));
	CHECK(depsOrOnly.create_selectors_view().size() == 2);
	CHECK(core::has(depsOrOnly.create_selectors_view(), wld.get<Position>()));
	CHECK(core::has(depsOrOnly.create_selectors_view(), wld.get<Scale>()));

	auto qSource = wld.query().all<Position>(ecs::QueryTermOptions{}.src(source));
	const auto& depsSource = qSource.fetch().ctx().data.deps;
	CHECK(depsSource.has_dep_flag(ecs::QueryCtx::DependencyHasSourceTerms));
	CHECK(!depsSource.has_dep_flag(ecs::QueryCtx::DependencyHasPositiveTerms));
	CHECK(depsSource.create_selectors_view().empty());
	CHECK(depsSource.src_entities_view().size() == 1);
	CHECK(core::has(depsSource.src_entities_view(), source));

	auto qVar = wld.query().all(ecs::Pair(rel, ecs::Var0));
	const auto& depsVar = qVar.fetch().ctx().data.deps;
	CHECK(depsVar.has_dep_flag(ecs::QueryCtx::DependencyHasVariableTerms));
	CHECK(!depsVar.has_dep_flag(ecs::QueryCtx::DependencyHasPositiveTerms));
	CHECK(depsVar.create_selectors_view().empty());
	CHECK(depsVar.relations_view().size() == 1);
	CHECK(core::has(depsVar.relations_view(), rel));

	auto qTrav = wld.query().all<Position>(ecs::QueryTermOptions{}.src(source).trav(rel));
	const auto& depsTrav = qTrav.fetch().ctx().data.deps;
	CHECK(depsTrav.has_dep_flag(ecs::QueryCtx::DependencyHasSourceTerms));
	CHECK(depsTrav.has_dep_flag(ecs::QueryCtx::DependencyHasTraversalTerms));
	CHECK(depsTrav.relations_view().size() == 1);
	CHECK(core::has(depsTrav.relations_view(), rel));

	auto qSorted = wld.query().all<Position>().sort_by<Position>(
			[]([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
				const auto& p0 = *static_cast<const Position*>(pData0);
				const auto& p1 = *static_cast<const Position*>(pData1);
				if (p0.x < p1.x)
					return -1;
				if (p0.x > p1.x)
					return 1;
				return 0;
			});
	CHECK(qSorted.fetch().ctx().data.deps.has_dep_flag(ecs::QueryCtx::DependencyHasSort));

	auto eats = wld.add();
	auto qGrouped = wld.query().all<Position>().group_by(eats);
	const auto& depsGrouped = qGrouped.fetch().ctx().data.deps;
	CHECK(depsGrouped.has_dep_flag(ecs::QueryCtx::DependencyHasGroup));
	CHECK(depsGrouped.relations_view().size() == 1);
	CHECK(core::has(depsGrouped.relations_view(), eats));

	// The body must differ from group_by_func_default. Built-in grouping functions are recognized by address and
	// linkers with identical code folding (MSVC /OPT:ICF) give identical functions one address.
	auto custom_group_by = []([[maybe_unused]] const ecs::World& world, const ecs::Archetype& archetype,
														ecs::Entity groupBy) {
		if (archetype.pairs() > 0) {
			auto ids = archetype.ids_view();
			for (auto id: ids) {
				if (!id.pair() || id.id() != groupBy.id())
					continue;

				return ecs::GroupId(id.gen() + 1);
			}
		}

		return ecs::GroupId(0);
	};

	auto qGroupedCustom = wld.query().all<Position>().group_by(eats, custom_group_by);
	const auto& depsGroupedCustom = qGroupedCustom.fetch().ctx().data.deps;
	CHECK(depsGroupedCustom.has_dep_flag(ecs::QueryCtx::DependencyHasGroup));
	CHECK(depsGroupedCustom.relations_view().empty());

	auto qGroupedCustomDep = wld.query().all<Position>().group_by(eats, custom_group_by).group_dep(eats);
	const auto& depsGroupedCustomDep = qGroupedCustomDep.fetch().ctx().data.deps;
	CHECK(depsGroupedCustomDep.has_dep_flag(ecs::QueryCtx::DependencyHasGroup));
	CHECK(depsGroupedCustomDep.relations_view().size() == 1);
	CHECK(core::has(depsGroupedCustomDep.relations_view(), eats));

	auto parent = wld.add();
	auto qGroupedCustomDeps =
			wld.query().all<Position>().group_by(eats, custom_group_by).group_dep(eats).group_dep(parent);
	const auto& depsGroupedCustomDeps = qGroupedCustomDeps.fetch().ctx().data.deps;
	CHECK(depsGroupedCustomDeps.has_dep_flag(ecs::QueryCtx::DependencyHasGroup));
	CHECK(depsGroupedCustomDeps.relations_view().size() == 2);
	CHECK(core::has(depsGroupedCustomDeps.relations_view(), eats));
	CHECK(core::has(depsGroupedCustomDeps.relations_view(), parent));
}

TEST_CASE("Query - create selectors with narrowest ALL term") {
	TestWorld twld;

	GAIA_FOR(8) {
		auto e = wld.add();
		wld.add(e, wld.add());
		wld.add<Position>(e, {(float)i, 0, 0});
	}

	auto selective = wld.add();
	wld.add(selective, wld.add());
	wld.add<Position>(selective, {1, 2, 3});
	wld.add<Acceleration>(selective, {1, 2, 3});

	auto q = wld.query().all<Position>().all<Acceleration>();
	const auto& deps = q.fetch().ctx().data.deps;
	CHECK(deps.create_selectors_view().size() == 1);
	CHECK(deps.create_selectors_view()[0] == wld.get<Acceleration>());
}

TEST_CASE("Query - create selectors with wildcard pair over broad exact term on empty world") {
	TestWorld twld;

	auto rel = wld.add();
	auto q = wld.query().all<Position>().all(ecs::Pair(rel, ecs::All));
	const auto& deps = q.fetch().ctx().data.deps;
	CHECK(deps.create_selectors_view().size() == 1);
	CHECK(deps.create_selectors_view()[0] == ecs::Pair(rel, ecs::All));
}

TEST_CASE("Query - kind and policy") {
	TestWorld twld;

	auto source = wld.add();
	auto rel = wld.add();

	auto qCachedImmediate = wld.query().all<Position>();
	auto qCachedLazy = wld.query().no<Position>();
	auto qCachedDynamic = wld.query().all<Position>(ecs::QueryTermOptions{}.src(source));
	auto qCachedDynamicOptIn =
			wld.query().cache_src_trav(ecs::MaxCacheSrcTrav).all<Position>(ecs::QueryTermOptions{}.src(source).trav(rel));
	auto qCachedVar = wld.query().all(ecs::Pair(rel, ecs::Var0));
	auto qSharedImmediate = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>();
	auto qNoneImmediate = wld.query().kind(ecs::QueryCacheKind::None).all<Position>();
	auto qUncachedImmediate = wld.uquery().all<Position>();

	CHECK(qCachedImmediate.kind() == ecs::QueryCacheKind::Default);
	CHECK(qCachedImmediate.scope() == ecs::QueryCacheScope::Local);
	CHECK(qCachedImmediate.cache_policy() == ecs::QueryCachePolicy::Immediate);

	CHECK(qCachedLazy.kind() == ecs::QueryCacheKind::Default);
	CHECK(qCachedLazy.scope() == ecs::QueryCacheScope::Local);
	CHECK(qCachedLazy.cache_policy() == ecs::QueryCachePolicy::Lazy);

	CHECK(qCachedDynamic.kind() == ecs::QueryCacheKind::Default);
	CHECK(qCachedDynamic.scope() == ecs::QueryCacheScope::Local);
	CHECK(qCachedDynamic.cache_policy() == ecs::QueryCachePolicy::Dynamic);
	CHECK(qCachedDynamic.cache_src_trav() == 0);

	CHECK(qCachedDynamicOptIn.kind() == ecs::QueryCacheKind::Default);
	CHECK(qCachedDynamicOptIn.scope() == ecs::QueryCacheScope::Local);
	CHECK(qCachedDynamicOptIn.cache_policy() == ecs::QueryCachePolicy::Dynamic);
	CHECK(qCachedDynamicOptIn.cache_src_trav() == 32);

	CHECK(qCachedVar.kind() == ecs::QueryCacheKind::Default);
	CHECK(qCachedVar.scope() == ecs::QueryCacheScope::Local);
	CHECK(qCachedVar.cache_policy() == ecs::QueryCachePolicy::Dynamic);

	CHECK(qSharedImmediate.kind() == ecs::QueryCacheKind::Default);
	CHECK(qSharedImmediate.scope() == ecs::QueryCacheScope::Shared);
	CHECK(qSharedImmediate.cache_policy() == ecs::QueryCachePolicy::Immediate);

	CHECK(qNoneImmediate.kind() == ecs::QueryCacheKind::None);
	CHECK(qNoneImmediate.scope() == ecs::QueryCacheScope::Local);
	CHECK(qNoneImmediate.cache_policy() == ecs::QueryCachePolicy::Immediate);

	CHECK(qUncachedImmediate.kind() == ecs::QueryCacheKind::None);
	CHECK(qUncachedImmediate.scope() == ecs::QueryCacheScope::Local);
	CHECK(qUncachedImmediate.cache_policy() == ecs::QueryCachePolicy::Immediate);
}

TEST_CASE("Query - kind") {
	TestWorld twld;

	ecs::Query::SilenceInvalidCacheKindAssertions = true;

	auto source = wld.add();
	auto rel = wld.add();

	auto qDefault = wld.query().kind(ecs::QueryCacheKind::Default).all<Position>();
	auto qDefaultSrcTrav = wld.query()
														 .kind(ecs::QueryCacheKind::Default)
														 .cache_src_trav(ecs::MaxCacheSrcTrav)
														 .all<Position>(ecs::QueryTermOptions{}.src(source).trav(rel));
	auto qAuto = wld.query().kind(ecs::QueryCacheKind::Auto).no<Position>();
	auto qAutoDirectSrc = wld.query().kind(ecs::QueryCacheKind::Auto).all<Position>(ecs::QueryTermOptions{}.src(source));
	auto qAutoTraversedSrc =
			wld.query().kind(ecs::QueryCacheKind::Auto).all<Position>(ecs::QueryTermOptions{}.src(source).trav(rel));
	auto qAutoSrcTrav = wld.query()
													.kind(ecs::QueryCacheKind::Auto)
													.cache_src_trav(ecs::MaxCacheSrcTrav)
													.all<Position>(ecs::QueryTermOptions{}.src(source).trav(rel));
	auto qNone = wld.query().kind(ecs::QueryCacheKind::None).all<Position>();
	auto qAll = wld.query().kind(ecs::QueryCacheKind::All).all<Position>();
	auto qAllFail = wld.query().kind(ecs::QueryCacheKind::All).no<Position>();
	auto qAllDynamic = wld.query().kind(ecs::QueryCacheKind::All).all<Position>(ecs::QueryTermOptions{}.src(source));
	auto qAllSrcTrav = wld.query()
												 .kind(ecs::QueryCacheKind::All)
												 .cache_src_trav(ecs::MaxCacheSrcTrav)
												 .all<Position>(ecs::QueryTermOptions{}.src(source).trav(rel));
	auto qDynamic = wld.query().kind(ecs::QueryCacheKind::Default).all<Position>(ecs::QueryTermOptions{}.src(source));

	CHECK(qDefault.kind() == ecs::QueryCacheKind::Default);
	CHECK(qDefault.valid());
	CHECK(qDefault.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qDefault.cache_policy() == ecs::QueryCachePolicy::Immediate);

	CHECK(qDefaultSrcTrav.kind() == ecs::QueryCacheKind::Default);
	CHECK(qDefaultSrcTrav.valid());
	CHECK(qDefaultSrcTrav.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qDefaultSrcTrav.cache_src_trav() > 0);

	CHECK(qAuto.kind() == ecs::QueryCacheKind::Auto);
	CHECK(qAuto.valid());
	CHECK(qAuto.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qAuto.cache_policy() == ecs::QueryCachePolicy::Lazy);

	CHECK(qAutoDirectSrc.kind() == ecs::QueryCacheKind::Auto);
	CHECK(qAutoDirectSrc.valid());
	CHECK(qAutoDirectSrc.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qAutoDirectSrc.cache_policy() == ecs::QueryCachePolicy::Dynamic);
	CHECK(qAutoDirectSrc.cache_src_trav() == 0);

	CHECK(qAutoTraversedSrc.kind() == ecs::QueryCacheKind::Auto);
	CHECK(qAutoTraversedSrc.valid());
	CHECK(qAutoTraversedSrc.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qAutoTraversedSrc.cache_policy() == ecs::QueryCachePolicy::Dynamic);
	CHECK(qAutoTraversedSrc.cache_src_trav() == 0);

	CHECK(qAutoSrcTrav.kind() == ecs::QueryCacheKind::Auto);
	CHECK(!qAutoSrcTrav.valid());
	CHECK(qAutoSrcTrav.kind_error() == ecs::QueryKindRes::AutoSrcTrav);
	CHECK(cstr_view(qAutoSrcTrav.kind_error_str()).find("Auto") != BadIndex);
	CHECK(qAutoSrcTrav.count() == 0);

	CHECK(qNone.kind() == ecs::QueryCacheKind::None);
	CHECK(qNone.valid());
	CHECK(qNone.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qNone.cache_policy() == ecs::QueryCachePolicy::Immediate);

	CHECK(qAll.kind() == ecs::QueryCacheKind::All);
	CHECK(qAll.valid());
	CHECK(qAll.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qAll.cache_policy() == ecs::QueryCachePolicy::Immediate);

	CHECK(qAllFail.kind() == ecs::QueryCacheKind::All);
	CHECK(!qAllFail.valid());
	CHECK(qAllFail.kind_error() == ecs::QueryKindRes::AllNotIm);
	CHECK(cstr_view(qAllFail.kind_error_str()).find("immediate") != BadIndex);
	CHECK(qAllFail.count() == 0);

	CHECK(qAllDynamic.kind() == ecs::QueryCacheKind::All);
	CHECK(!qAllDynamic.valid());
	CHECK(qAllDynamic.kind_error() == ecs::QueryKindRes::AllNotIm);
	CHECK(qAllDynamic.count() == 0);

	CHECK(qAllSrcTrav.kind() == ecs::QueryCacheKind::All);
	CHECK(!qAllSrcTrav.valid());
	CHECK(qAllSrcTrav.kind_error() == ecs::QueryKindRes::AllSrcTrav);
	CHECK(cstr_view(qAllSrcTrav.kind_error_str()).find("snapshot") != BadIndex);
	CHECK(qAllSrcTrav.count() == 0);

	CHECK(qDynamic.valid());
	CHECK(qDynamic.kind_error() == ecs::QueryKindRes::OK);
	CHECK(qDynamic.cache_policy() == ecs::QueryCachePolicy::Dynamic);

	ecs::Query::SilenceInvalidCacheKindAssertions = false;
}

TEST_CASE("Query - cache_src_trav and traversed source cache keys") {
	TestWorld twld;

	auto root = wld.add();
	auto leaf = wld.add();
	wld.child(leaf, root);
	auto qNoSource = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>();
	auto qNoSourceSrcTrav =
			wld.query().scope(ecs::QueryCacheScope::Shared).cache_src_trav(ecs::MaxCacheSrcTrav).all<Position>();
	auto qDirectSource = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>(ecs::QueryTermOptions{}.src(root));
	auto qDirectSourceSrcTrav = wld.query()
																	.scope(ecs::QueryCacheScope::Shared)
																	.cache_src_trav(ecs::MaxCacheSrcTrav)
																	.all<Position>(ecs::QueryTermOptions{}.src(root));
	auto qTraversedSource =
			wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>(ecs::QueryTermOptions{}.src(leaf).trav());
	auto qTraversedSourceSrcTrav = wld.query()
																		 .scope(ecs::QueryCacheScope::Shared)
																		 .cache_src_trav(ecs::MaxCacheSrcTrav)
																		 .all<Position>(ecs::QueryTermOptions{}.src(leaf).trav());

	const auto& ctxNoSource = qNoSource.fetch().ctx();
	const auto& ctxNoSourceSrcTrav = qNoSourceSrcTrav.fetch().ctx();
	const auto& ctxDirectSource = qDirectSource.fetch().ctx();
	const auto& ctxDirectSourceSrcTrav = qDirectSourceSrcTrav.fetch().ctx();
	const auto& ctxTraversedSource = qTraversedSource.fetch().ctx();
	const auto& ctxTraversedSourceSrcTrav = qTraversedSourceSrcTrav.fetch().ctx();

	CHECK(ctxNoSource.hashLookup.hash == ctxNoSourceSrcTrav.hashLookup.hash);
	CHECK(ctxDirectSource.hashLookup.hash == ctxDirectSourceSrcTrav.hashLookup.hash);
	CHECK(ctxTraversedSource.hashLookup.hash != ctxTraversedSourceSrcTrav.hashLookup.hash);
	CHECK(ctxNoSourceSrcTrav.data.cacheSrcTrav == 0);
	CHECK(ctxDirectSourceSrcTrav.data.cacheSrcTrav == 0);
	CHECK(ctxTraversedSourceSrcTrav.data.cacheSrcTrav == ecs::MaxCacheSrcTrav);
}

TEST_CASE("Query - shared cache for identical traversed queries") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	const auto buildQuery = [&twld, connectedTo] {
		return wld.query()
				.scope(ecs::QueryCacheScope::Shared)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav());
	};

	cnt::darray<ecs::Query> queries;
	queries.reserve(200);

	auto q0 = buildQuery();
	const auto expectedHandle = ecs::QueryInfo::handle(q0.fetch());
	CHECK(q0.count() == 1);
	queries.push_back(GAIA_MOV(q0));

	for (uint32_t i = 1; i < 200; ++i) {
		auto q = buildQuery();
		CHECK(ecs::QueryInfo::handle(q.fetch()) == expectedHandle);
		queries.push_back(GAIA_MOV(q));
	}

	CHECK(queries.size() == 200);
}

TEST_CASE("Query - cached broad NOT query after archetype creation") {
	TestWorld twld;

	auto excluded = wld.add();
	auto q = wld.query().no(excluded);
	auto qUncached = wld.uquery().no(excluded);
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});

	// Selector-less structural queries use the lazy cached path.
	CHECK(info.cache_archetype_view().size() == archetypeCntBefore);
	CHECK(q.count() == qUncached.count());
	CHECK(info.cache_archetype_view().size() == archetypeCntBefore + 1);
}

TEST_CASE("Query - cached broad NOT query with non-matching archetypes") {
	TestWorld twld;

	auto excluded = wld.add();
	auto q = wld.query().no(excluded);
	auto qUncached = wld.uquery().no(excluded);
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();
	const auto entityCntBefore = qUncached.count();

	auto e = wld.add();
	wld.add(e, excluded);

	CHECK(info.cache_archetype_view().size() == archetypeCntBefore);
	CHECK(q.count() == entityCntBefore);
	CHECK(q.count() == qUncached.count());
}

TEST_CASE("Query - cached broad NOT wildcard pair query after archetype creation") {
	TestWorld twld;

	auto relExcluded = wld.add();
	auto relOther = wld.add();
	auto tgt = wld.add();
	auto q = wld.query().no(ecs::Pair(relExcluded, ecs::All));
	auto qUncached = wld.uquery().no(ecs::Pair(relExcluded, ecs::All));
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();

	auto e = wld.add();
	wld.add(e, ecs::Pair(relOther, tgt));

	CHECK(info.cache_archetype_view().size() == archetypeCntBefore);
	CHECK(q.count() == qUncached.count());
	CHECK(info.cache_archetype_view().size() == archetypeCntBefore + 1);
}

TEST_CASE("Query - cached broad NOT wildcard pair query with excluded archetypes") {
	TestWorld twld;

	auto relExcluded = wld.add();
	auto tgt = wld.add();
	auto q = wld.query().no(ecs::Pair(relExcluded, ecs::All));
	auto qUncached = wld.uquery().no(ecs::Pair(relExcluded, ecs::All));
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();

	auto e = wld.add();
	wld.add(e, ecs::Pair(relExcluded, tgt));

	CHECK(info.cache_archetype_view().size() == archetypeCntBefore);
	CHECK(q.count() == qUncached.count());
}

TEST_CASE("Query - cached multi-NOT query after archetype creation") {
	TestWorld twld;

	auto excludedA = wld.add();
	auto excludedB = wld.add();
	auto included = wld.add();
	auto q = wld.query().no(excludedA).no(excludedB);
	auto qUncached = wld.uquery().no(excludedA).no(excludedB);
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();

	auto e = wld.add();
	wld.add(e, included);

	CHECK(info.cache_archetype_view().size() == archetypeCntBefore);
	CHECK(q.count() == qUncached.count());
	CHECK(info.cache_archetype_view().size() == archetypeCntBefore + 1);
}

TEST_CASE("Query - cached multi-NOT query with excluded ids") {
	TestWorld twld;

	auto excludedA = wld.add();
	auto excludedB = wld.add();
	auto q = wld.query().no(excludedA).no(excludedB);
	auto qUncached = wld.uquery().no(excludedA).no(excludedB);
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();

	auto e = wld.add();
	wld.add(e, excludedB);

	CHECK(info.cache_archetype_view().size() == archetypeCntBefore);
	CHECK(q.count() == qUncached.count());
}

TEST_CASE("Query - cached structural query after warm match and new archetype") {
	TestWorld twld;

	auto e0 = wld.add();
	wld.add<Position>(e0, {1, 0, 0});

	auto q = wld.query().all<Position>();
	CHECK(q.count() == 1);
	CHECK(q.count() == 1);

	auto& info = q.fetch();
	CHECK(info.cache_archetype_view().size() == 1);

	auto e1 = wld.add();
	wld.add<Position>(e1, {2, 0, 0});
	wld.add<Something>(e1, {false});

	CHECK(info.cache_archetype_view().size() == 2);
	CHECK(q.count() == 2);
}

TEST_CASE("Query - cached wildcard pair query after matching archetype creation") {
	TestWorld twld;

	auto rel = wld.add();
	auto tgt = wld.add();

	auto qRel = wld.query().all(ecs::Pair{rel, ecs::All});
	auto qTgt = wld.query().all(ecs::Pair{ecs::All, tgt});

	auto& infoRel = qRel.fetch();
	auto& infoTgt = qTgt.fetch();
	qRel.match_all(infoRel);
	qTgt.match_all(infoTgt);

	CHECK(infoRel.cache_archetype_view().empty());
	CHECK(infoTgt.cache_archetype_view().empty());

	auto e = wld.add();
	wld.add(e, ecs::Pair(rel, tgt));

	CHECK(infoRel.cache_archetype_view().size() == 1);
	CHECK(infoTgt.cache_archetype_view().size() == 1);
	CHECK(qRel.count() == 1);
	CHECK(qTgt.count() == 1);
}

TEST_CASE("Query - cached exact and wildcard pair query after matching archetype creation") {
	TestWorld twld;

	auto rel = wld.add();
	auto tgt = wld.add();

	auto q = wld.query().all<Position>().all(ecs::Pair{rel, ecs::All});
	auto& info = q.fetch();
	q.match_all(info);

	CHECK(info.cache_archetype_view().empty());
	CHECK(q.count() == 0);

	auto e = wld.add();
	wld.add(e, ecs::Pair(rel, tgt));
	wld.add<Position>(e, {1, 0, 0});

	CHECK(info.cache_archetype_view().size() == 1);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached exact and NOT query after matching archetype creation") {
	TestWorld twld;

	auto q = wld.query().all<Position>().no<Scale>();
	auto& info = q.fetch();
	q.match_all(info);

	CHECK(info.cache_archetype_view().empty());
	CHECK(q.count() == 0);

	auto e = wld.add();
	wld.add<Position>(e, {1, 0, 0});

	CHECK(info.cache_archetype_view().size() == 1);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - cached exact and NOT query with excluded archetype creation") {
	TestWorld twld;

	auto q = wld.query().all<Position>().no<Scale>();
	auto& info = q.fetch();
	q.match_all(info);

	CHECK(info.cache_archetype_view().empty());
	CHECK(q.count() == 0);

	auto e = wld.add();
	wld.build(e).add<Scale>().add<Position>();

	CHECK(info.cache_archetype_view().empty());
	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached any-pair query after matching archetype creation") {
	TestWorld twld;

	auto rel = wld.add();
	auto tgt = wld.add();

	auto q = wld.query().all(ecs::Pair{ecs::All, ecs::All});
	auto& info = q.fetch();
	q.match_all(info);
	const auto archetypeCntBefore = info.cache_archetype_view().size();
	const auto entityCntBefore = q.count();

	auto e = wld.add();
	wld.build(e).add({rel, tgt});

	CHECK(info.cache_archetype_view().size() == archetypeCntBefore + 1);
	CHECK(q.count() == entityCntBefore + 1);
}

TEST_CASE("Query - cached any-pair query after pair removal") {
	TestWorld twld;

	auto rel = wld.add();
	auto tgt = wld.add();
	auto e = wld.add();
	wld.add(e, ecs::Pair(rel, tgt));

	auto q = wld.query().all(ecs::Pair{ecs::All, ecs::All}).no<ecs::Core_>().no<ecs::System_>();
	auto& info = q.fetch();
	q.match_all(info);
	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == 1);

	wld.del(e, ecs::Pair(rel, tgt));

	CHECK(q.count() == 0);
}

TEST_CASE("Query - cached wildcard pair query on pair-heavy archetypes") {
	TestWorld twld;

	auto rel = wld.add();
	auto tgt0 = wld.add();
	auto tgt1 = wld.add();

	auto q = wld.query().all(ecs::Pair{rel, ecs::All});
	auto& info = q.fetch();
	q.match_all(info);
	CHECK(info.cache_archetype_view().empty());

	auto e = wld.add();
	wld.build(e).add({rel, tgt0}).add({rel, tgt1});

	const auto archetypeCntAfterBuild = info.cache_archetype_view().size();
	CHECK(archetypeCntAfterBuild >= 1);
	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == archetypeCntAfterBuild);
}

TEST_CASE("Query - cached sorted query after archetype creation") {
	TestWorld twld;

	auto q = wld.query().all<Position>().sort_by(
			wld.get<Position>(), []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
				const auto& p0 = *static_cast<const Position*>(pData0);
				const auto& p1 = *static_cast<const Position*>(pData1);
				if (p0.x < p1.x)
					return -1;
				if (p0.x > p1.x)
					return 1;
				return 0;
			});

	auto& info = q.fetch();
	q.match_all(info);
	CHECK(info.cache_archetype_view().empty());

	auto e = wld.add();
	wld.add<Position>(e, {1, 0, 0});

	// Sorted queries keep using the normal read-time refresh path.
	CHECK(info.cache_archetype_view().empty());
	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == 1);
}

TEST_CASE("Query - sorted query identity hash includes sort payload") {
	TestWorld twld;

	auto pos = wld.add<Position>().entity;
	auto e = wld.add();
	wld.add<Position>(e, {1, 0, 0});

	auto sort_ascending = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		if (p0.x < p1.x)
			return -1;
		if (p0.x > p1.x)
			return 1;
		return 0;
	};
	auto sort_descending = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		if (p0.x > p1.x)
			return -1;
		if (p0.x < p1.x)
			return 1;
		return 0;
	};

	auto qAscending = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>().sort_by(pos, sort_ascending);
	auto qDescending = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>().sort_by(pos, sort_descending);
	auto qUnsorted = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>();

	CHECK(qAscending.count() == 1);
	CHECK(qDescending.count() == 1);
	CHECK(qUnsorted.count() == 1);

	const auto hashAscending = qAscending.fetch().ctx().hashLookup.hash;
	const auto hashDescending = qDescending.fetch().ctx().hashLookup.hash;
	const auto hashUnsorted = qUnsorted.fetch().ctx().hashLookup.hash;

	CHECK(hashAscending != 0);
	CHECK(hashDescending != 0);
	CHECK(hashUnsorted != 0);
	CHECK(hashAscending != hashDescending);
	CHECK(hashAscending != hashUnsorted);
	CHECK(hashDescending != hashUnsorted);
}

TEST_CASE("Query - cached sorted query exact sort term lookup across archetypes") {
	TestWorld twld;

	auto e0 = wld.add();
	auto e1 = wld.add();
	auto e2 = wld.add();
	auto e3 = wld.add();

	wld.add<Position>(e0, {4, 0, 0});
	wld.add<Position>(e1, {2, 0, 0});
	wld.add<Position>(e2, {3, 0, 0});
	wld.add<Position>(e3, {1, 0, 0});

	wld.add<Something>(e1, {true});
	wld.add<Else>(e2, {true});
	wld.add<Something>(e3, {true});
	wld.add<Else>(e3, {true});

	for (auto entity: {e0, e1, e2, e3}) {
		const auto& ec = wld.fetch(entity);
		const auto compIdxIndex = ecs::world_component_index_comp_idx(wld, *ec.pArchetype, wld.get<Position>());
		const auto compIdxChunk = ec.pChunk->comp_idx(wld.get<Position>());
		CHECK(compIdxIndex == compIdxChunk);
	}

	auto q = wld.query().all<Position>().sort_by(
			wld.get<Position>(), []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
				const auto& p0 = *static_cast<const Position*>(pData0);
				const auto& p1 = *static_cast<const Position*>(pData1);
				if (p0.x < p1.x)
					return -1;
				if (p0.x > p1.x)
					return 1;
				return 0;
			});

	auto& info = q.fetch();
	q.match_all(info);
	CHECK(!info.cache_archetype_view().empty());

	cnt::darray<ecs::Entity> ordered;
	q.each([&](ecs::Iter& it) {
		auto ents = it.view<ecs::Entity>();
		GAIA_EACH(ents) ordered.push_back(ents[i]);
	});

	CHECK(ordered.size() == 4);
	CHECK(wld.get<Position>(ordered[0]).x == doctest::Approx(1.0f));
	CHECK(wld.get<Position>(ordered[3]).x == doctest::Approx(4.0f));
	CHECK(info.cache_archetype_view().size() >= 4);
	{
		cnt::darray<ecs::Entity> orderedArr;
		q.arr(orderedArr);
		CHECK(orderedArr.size() == 4);
		CHECK(orderedArr[0] == ordered[0]);
		CHECK(orderedArr[1] == ordered[1]);
		CHECK(orderedArr[2] == ordered[2]);
		CHECK(orderedArr[3] == ordered[3]);
	}

	auto e4 = wld.add();
	wld.add<Position>(e4, {0, 0, 0});
	wld.add<Empty>(e4);

	ordered.clear();
	q.each([&](ecs::Iter& it) {
		auto ents = it.view<ecs::Entity>();
		GAIA_EACH(ents) ordered.push_back(ents[i]);
	});

	CHECK(ordered.size() == 5);
	CHECK(wld.get<Position>(ordered[0]).x == doctest::Approx(0.0f));
	CHECK(wld.get<Position>(ordered[1]).x == doctest::Approx(1.0f));
	CHECK(wld.get<Position>(ordered[4]).x == doctest::Approx(4.0f));
	CHECK(info.cache_archetype_view().size() >= 5);

	wld.del(e2);
	for (auto entity: {e0, e1, e3, e4}) {
		const auto& ec = wld.fetch(entity);
		const auto compIdxIndex = ecs::world_component_index_comp_idx(wld, *ec.pArchetype, wld.get<Position>());
		const auto compIdxChunk = ec.pChunk->comp_idx(wld.get<Position>());
		CHECK(compIdxIndex == compIdxChunk);
	}
}

TEST_CASE("Query - cached sorted query external exact sort term lookup across archetypes") {
	TestWorld twld;

	auto e0 = wld.add();
	auto e1 = wld.add();
	auto e2 = wld.add();
	auto e3 = wld.add();

	wld.add<Position>(e0, {4, 0, 0});
	wld.add<Position>(e1, {2, 0, 0});
	wld.add<Position>(e2, {3, 0, 0});
	wld.add<Position>(e3, {1, 0, 0});

	wld.add<Scale>(e0, {1, 1, 1});
	wld.add<Scale>(e1, {1, 1, 1});
	wld.add<Scale>(e2, {1, 1, 1});
	wld.add<Scale>(e3, {1, 1, 1});

	wld.add<Something>(e1, {true});
	wld.add<Else>(e2, {true});
	wld.add<Something>(e3, {true});
	wld.add<Else>(e3, {true});

	for (auto entity: {e0, e1, e2, e3}) {
		const auto& ec = wld.fetch(entity);
		const auto compIdxIndex = ecs::world_component_index_comp_idx(wld, *ec.pArchetype, wld.get<Position>());
		const auto compIdxChunk = ec.pChunk->comp_idx(wld.get<Position>());
		CHECK(compIdxIndex == compIdxChunk);
	}

	auto q = wld.query().all<Scale>().sort_by(
			wld.get<Position>(), []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
				const auto& p0 = *static_cast<const Position*>(pData0);
				const auto& p1 = *static_cast<const Position*>(pData1);
				if (p0.x < p1.x)
					return -1;
				if (p0.x > p1.x)
					return 1;
				return 0;
			});

	auto& info = q.fetch();
	q.match_all(info);
	CHECK(!info.cache_archetype_view().empty());

	cnt::darray<ecs::Entity> ordered;
	q.each([&](ecs::Iter& it) {
		auto ents = it.view<ecs::Entity>();
		GAIA_EACH(ents) ordered.push_back(ents[i]);
	});

	CHECK(ordered.size() == 4);
	CHECK(wld.get<Position>(ordered[0]).x == doctest::Approx(1.0f));
	CHECK(wld.get<Position>(ordered[3]).x == doctest::Approx(4.0f));
	CHECK(info.cache_archetype_view().size() >= 4);

	auto e4 = wld.add();
	wld.add<Position>(e4, {0, 0, 0});
	wld.add<Scale>(e4, {1, 1, 1});
	wld.add<Empty>(e4);

	ordered.clear();
	q.each([&](ecs::Iter& it) {
		auto ents = it.view<ecs::Entity>();
		GAIA_EACH(ents) ordered.push_back(ents[i]);
	});

	CHECK(ordered.size() == 5);
	CHECK(wld.get<Position>(ordered[0]).x == doctest::Approx(0.0f));
	CHECK(wld.get<Position>(ordered[1]).x == doctest::Approx(1.0f));
	CHECK(wld.get<Position>(ordered[4]).x == doctest::Approx(4.0f));
	CHECK(info.cache_archetype_view().size() >= 5);
}

TEST_CASE("Query - sorted query handles empty archetypes after chunk expiry") {
	auto sortPosX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		return (p0.x < p1.x) ? -1 : ((p0.x > p1.x) ? 1 : 0);
	};
	auto sortEntityAsc = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& e0 = *static_cast<const ecs::Entity*>(pData0);
		const auto& e1 = *static_cast<const ecs::Entity*>(pData1);
		return (e0.id() < e1.id()) ? -1 : ((e0.id() > e1.id()) ? 1 : 0);
	};

	auto run_case = [&](bool byComponent) {
		TestWorld twld;

		const auto e0 = wld.add();
		const auto e1 = wld.add();
		wld.build(e0).add<Position>().add<Something>();
		wld.set<Position>(e0) = {10.0f, 0, 0};
		wld.set<Something>(e0) = {true};
		wld.build(e1).add<Position>().add<Else>();
		wld.set<Position>(e1) = {20.0f, 0, 0};
		wld.set<Else>(e1) = {true};

		const auto* pArch0 = wld.fetch(e0).pArchetype;
		auto q = byComponent ? wld.query().all<Position>().sort_by<Position>(sortPosX)
												 : wld.query().all<Position>().sort_by(ecs::EntityBad, sortEntityAsc);

		CHECK(q.count() == 2);
		const auto& info = q.fetch();
		auto hasCachedArchetype = [&](const ecs::Archetype* pArch) {
			for (const auto* pItem: info.cache_archetype_view()) {
				if (pItem == pArch)
					return true;
			}
			return false;
		};
		const auto cachedArchetypeCnt = info.cache_archetype_view().size();
		CHECK(cachedArchetypeCnt >= 2);
		CHECK(hasCachedArchetype(pArch0));

		// Delete e0 and expire its chunk while keeping its archetype alive in the query cache.
		wld.del(e0);
		GAIA_FOR(ecs::ChunkHeader::MAX_CHUNK_LIFESPAN + 2) wld.update();
		CHECK(pArch0->chunks().empty());
		CHECK(info.cache_archetype_view().size() == cachedArchetypeCnt);
		CHECK(hasCachedArchetype(pArch0));

		cnt::darray<ecs::Entity> seen;
		q.each([&](ecs::Entity e) {
			seen.push_back(e);
		});
		CHECK(seen.size() == 1);
		if (seen.size() == 1)
			CHECK(seen[0] == e1);

		// Trigger another sort while the empty cached archetype has zero chunks.
		const auto e2 = wld.add();
		wld.build(e2).add<Position>().add<Else>();
		wld.set<Position>(e2) = {5.0f, 0, 0};
		wld.set<Else>(e2) = {false};

		seen.clear();
		q.each([&](ecs::Entity e) {
			seen.push_back(e);
		});
		CHECK(seen.size() == 2);
		if (seen.size() == 2) {
			if (byComponent) {
				CHECK(seen[0] == e2);
				CHECK(seen[1] == e1);
			} else {
				// e2 may reuse e0's recycled entity id, so compare actual entity ids.
				const ecs::Entity first = e1.id() < e2.id() ? e1 : e2;
				const ecs::Entity second = e1.id() < e2.id() ? e2 : e1;
				CHECK(seen[0] == first);
				CHECK(seen[1] == second);
			}
		}

		// Also verify resorting when every cached archetype has expired chunks.
		const auto* pArch1 = wld.fetch(e1).pArchetype;
		wld.del(e1);
		wld.del(e2);
		GAIA_FOR(ecs::ChunkHeader::MAX_CHUNK_LIFESPAN + 2) wld.update();
		CHECK(pArch1->chunks().empty());

		seen.clear();
		q.each([&](ecs::Entity e) {
			seen.push_back(e);
		});
		CHECK(seen.empty());
	};

	SUBCASE("Sort by component") {
		run_case(true);
	}
	SUBCASE("Sort by entity") {
		run_case(false);
	}
}

TEST_CASE("Query - sorted query k-way merge across 3+ and >128 archetypes") {
	auto sortPosX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		return (p0.x < p1.x) ? -1 : ((p0.x > p1.x) ? 1 : 0);
	};

	SUBCASE("3+ archetypes merge order") {
		TestWorld twld;

		const auto t0 = wld.add();
		const auto t1 = wld.add();
		const auto t2 = wld.add();
		const auto t3 = wld.add();

		auto addItem = [&](ecs::Entity tag, float x) {
			const auto e = wld.add();
			wld.add<Position>(e, {x, 0, 0});
			wld.add(e, tag);
		};

		// First archetype starts at 5, second at 1, third at 10 (plus interleaved extras).
		addItem(t0, 5.0f);
		addItem(t0, 8.0f);
		addItem(t1, 1.0f);
		addItem(t1, 6.0f);
		addItem(t2, 10.0f);
		addItem(t2, 2.0f);
		addItem(t3, 3.0f);

		auto q = wld.query().all<Position>().sort_by<Position>(sortPosX);
		cnt::darray<float> xs;
		q.each([&](const Position& p) {
			xs.push_back(p.x);
		});

		const float expected[] = {1.0f, 2.0f, 3.0f, 5.0f, 6.0f, 8.0f, 10.0f};
		CHECK(xs.size() == 7);
		if (xs.size() == 7) {
			GAIA_FOR(7) CHECK(xs[i] == doctest::Approx(expected[i]));
		}

		cnt::darray<Position> arr;
		q.arr(arr);
		CHECK(arr.size() == 7);
		if (arr.size() == 7) {
			GAIA_FOR(7) CHECK(arr[i].x == doctest::Approx(expected[i]));
		}
	}

	SUBCASE(">128 archetypes") {
		TestWorld twld;

		constexpr uint32_t ArchetypeCnt = 200;
		for (uint32_t i = 0; i < ArchetypeCnt; ++i) {
			const auto tag = wld.add();
			const auto e0 = wld.add();
			const float val0 = (float)((i * 73U) % ArchetypeCnt) * 2.0f + 1.0f;
			wld.add<Position>(e0, {val0, 0, 0});
			wld.add(e0, tag);
			if ((i & 3U) == 0U) {
				const auto e1 = wld.add();
				wld.add<Position>(e1, {val0 + 0.5f, 0, 0});
				wld.add(e1, tag);
			}
		}

		auto q = wld.query().all<Position>().sort_by<Position>(sortPosX);

		cnt::darray<float> xs;
		q.each([&](const Position& p) {
			xs.push_back(p.x);
		});
		CHECK(q.fetch().cache_archetype_view().size() >= ArchetypeCnt);
		const uint32_t expectedCnt = ArchetypeCnt + (ArchetypeCnt / 4U);
		CHECK(xs.size() == expectedCnt);
		for (uint32_t i = 1; i < xs.size(); ++i)
			CHECK(xs[i - 1] < xs[i]);

		cnt::darray<Position> arr;
		q.arr(arr);
		CHECK(arr.size() == expectedCnt);
		if (arr.size() == expectedCnt && xs.size() == expectedCnt) {
			GAIA_FOR(expectedCnt) CHECK(arr[i].x == doctest::Approx(xs[i]));
		}
	}
}

TEST_CASE("Query - sorted query merges disabled and enabled partitions across chunks") {
	struct BigSortPad {
		uint8_t bytes[4096];
	};

	auto sortPosX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		return (p0.x < p1.x) ? -1 : ((p0.x > p1.x) ? 1 : 0);
	};

	SUBCASE("Multi-archetype disabled and enabled partitions") {
		TestWorld twld;

		const auto t0 = wld.add();
		const auto t1 = wld.add();
		const auto t2 = wld.add();

		auto makeEnt = [&](ecs::Entity tag, float x, bool enabled) {
			const auto e = wld.add();
			wld.add<Position>(e, {x, 0, 0});
			wld.add(e, tag);
			if (!enabled)
				wld.enable(e, false);
			return e;
		};

		makeEnt(t0, 100.0f, false);
		makeEnt(t0, 200.0f, false);
		makeEnt(t0, 50.0f, true);
		makeEnt(t0, 1.0f, true);

		makeEnt(t1, 150.0f, false);
		makeEnt(t1, 10.0f, true);

		makeEnt(t2, 5.0f, false);
		makeEnt(t2, 25.0f, true);

		auto q = wld.query().all<Position>().sort_by<Position>(sortPosX);
		cnt::darray<float> xs;
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) xs.push_back(pos[i].x);
				},
				ecs::Constraints::AcceptAll);

		const float expected[] = {1.0f, 5.0f, 10.0f, 25.0f, 50.0f, 100.0f, 150.0f, 200.0f};
		CHECK(xs.size() == 8);
		if (xs.size() == 8) {
			GAIA_FOR(8) CHECK(xs[i] == doctest::Approx(expected[i]));
		}

		cnt::darray<Position> arr;
		q.arr(arr, ecs::Constraints::AcceptAll);
		CHECK(arr.size() == 8);
		if (arr.size() == 8) {
			GAIA_FOR(8) CHECK(arr[i].x == doctest::Approx(expected[i]));
		}

		// Every slice must stay inside a single partition of its chunk.
		for (const auto& slice: q.fetch().cache_sort_view()) {
			const auto disabledCnt = slice.pChunk->size_disabled();
			const auto sliceEnd = (uint16_t)(slice.startRow + slice.count);
			const bool inDisabled = sliceEnd <= disabledCnt;
			const bool inEnabled = slice.startRow >= disabledCnt && sliceEnd <= slice.pChunk->size();
			CHECK((inDisabled || inEnabled));
		}
	}

	SUBCASE("Multi-chunk archetype with disabled and enabled rows") {
		TestWorld twld;

		const auto e0 = wld.add();
		wld.build(e0).add<Position>().add<BigSortPad>();
		wld.set<Position>(e0) = {10.0f, 0, 0};
		const uint32_t cap = wld.fetch(e0).pArchetype->props().capacity;
		const uint32_t total = cap * 2 + 1;
		wld.del(e0);

		ecs::Entity lastEnt = ecs::EntityBad;
		for (uint32_t i = 0; i < total; ++i) {
			const auto e = wld.add();
			const float x = (float)(total - i) * 3.0f + ((i % 2U == 0U) ? 1000.0f : 0.0f);
			wld.build(e).add<Position>().add<BigSortPad>();
			wld.set<Position>(e) = {x, 0, 0};
			if (i % 2U == 0U)
				wld.enable(e, false);
			lastEnt = e;
		}

		CHECK(wld.fetch(lastEnt).pArchetype->chunks().size() >= 2);
		auto q = wld.query().all<Position>().sort_by<Position>(sortPosX);

		cnt::darray<float> xs;
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) xs.push_back(pos[i].x);
				},
				ecs::Constraints::AcceptAll);
		CHECK(xs.size() == total);
		for (uint32_t i = 1; i < xs.size(); ++i)
			CHECK(xs[i - 1] < xs[i]);
	}

	SUBCASE("Multi-chunk entity-id sort with mixed disabled and enabled rows") {
		TestWorld twld;

		const auto e0 = wld.add();
		wld.build(e0).add<Position>().add<BigSortPad>();
		const uint32_t cap = wld.fetch(e0).pArchetype->props().capacity;
		const uint32_t total = cap * 2 + 1;
		wld.del(e0);

		ecs::Entity lastEnt = ecs::EntityBad;
		uint32_t enabledCnt = 0;
		uint32_t disabledCnt = 0;
		for (uint32_t i = 0; i < total; ++i) {
			const auto e = wld.add();
			wld.build(e).add<Position>().add<BigSortPad>();
			if (i % 2U == 0U) {
				wld.enable(e, false);
				++disabledCnt;
			} else {
				++enabledCnt;
			}
			lastEnt = e;
		}

		CHECK(wld.fetch(lastEnt).pArchetype->chunks().size() >= 2);
		auto sortEntityDesc = [](const ecs::World&, const void* pA, const void* pB) -> int {
			const auto a = *(const ecs::Entity*)pA;
			const auto b = *(const ecs::Entity*)pB;
			if (a.id() > b.id())
				return -1;
			if (a.id() < b.id())
				return 1;
			return 0;
		};
		auto q = wld.query().all<Position>().sort_by(ecs::EntityBad, sortEntityDesc);

		cnt::darray<ecs::Entity> enabledIds;
		q.each(
				[&](ecs::Iter& it) {
					auto ents = it.view<ecs::Entity>();
					GAIA_EACH(it) enabledIds.push_back(ents[i]);
				},
				ecs::Constraints::EnabledOnly);
		CHECK(enabledIds.size() == enabledCnt);
		for (uint32_t i = 1; i < enabledIds.size(); ++i)
			CHECK(enabledIds[i - 1].id() > enabledIds[i].id());

		cnt::darray<ecs::Entity> disabledIds;
		q.each(
				[&](ecs::Iter& it) {
					auto ents = it.view<ecs::Entity>();
					GAIA_EACH(it) disabledIds.push_back(ents[i]);
				},
				ecs::Constraints::DisabledOnly);
		CHECK(disabledIds.size() == disabledCnt);
		for (uint32_t i = 1; i < disabledIds.size(); ++i)
			CHECK(disabledIds[i - 1].id() > disabledIds[i].id());
	}
}

TEST_CASE("Query - sorted query slice clamping skips excluded slices without underflow") {
	TestWorld twld;

	const auto t0 = wld.add();
	const auto t1 = wld.add();

	auto makeEnt = [&](ecs::Entity tag, float x, bool enabled) {
		const auto e = wld.add();
		wld.build(e).add(tag).add<Position>();
		wld.set<Position>(e) = {x, 0, 0};
		if (!enabled)
			wld.enable(e, false);
		return e;
	};

	// Archetype 0 has rowFirstEnabledEntity == 2:
	//   disabled slices [0, 1) (x=1) and [1, 2) (x=10)
	//   enabled slices  [2, 3) (x=2) and [3, 4) (x=20)
	// Interleaving with archetype 1 splits slices so EnabledOnly sees [0, 1) strictly before minStartRow (2)
	// and DisabledOnly sees [3, 4) strictly after minEndRow (2).
	makeEnt(t0, 1.0f, false);
	makeEnt(t0, 10.0f, false);
	makeEnt(t0, 2.0f, true);
	makeEnt(t0, 20.0f, true);

	makeEnt(t1, 5.0f, false);
	makeEnt(t1, 15.0f, true);

	auto sortPosX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		return (p0.x < p1.x) ? -1 : ((p0.x > p1.x) ? 1 : 0);
	};

	auto q = wld.query().all<Position>().sort_by<Position>(sortPosX);

	// Verify typed each (EnabledOnly)
	{
		cnt::darray<float> xs;
		q.each([&](const Position& p) {
			xs.push_back(p.x);
		});
		CHECK(xs.size() == 3);
		if (xs.size() == 3) {
			CHECK(xs[0] == doctest::Approx(2.0f));
			CHECK(xs[1] == doctest::Approx(15.0f));
			CHECK(xs[2] == doctest::Approx(20.0f));
		}
	}

	// Verify Iter each across EnabledOnly, DisabledOnly, AcceptAll
	{
		cnt::darray<float> enabledXs;
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) enabledXs.push_back(pos[i].x);
				},
				ecs::Constraints::EnabledOnly);
		CHECK(enabledXs.size() == 3);
		if (enabledXs.size() == 3) {
			CHECK(enabledXs[0] == doctest::Approx(2.0f));
			CHECK(enabledXs[1] == doctest::Approx(15.0f));
			CHECK(enabledXs[2] == doctest::Approx(20.0f));
		}

		cnt::darray<float> disabledXs;
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) disabledXs.push_back(pos[i].x);
				},
				ecs::Constraints::DisabledOnly);
		CHECK(disabledXs.size() == 3);
		if (disabledXs.size() == 3) {
			CHECK(disabledXs[0] == doctest::Approx(1.0f));
			CHECK(disabledXs[1] == doctest::Approx(5.0f));
			CHECK(disabledXs[2] == doctest::Approx(10.0f));
		}

		cnt::darray<float> allXs;
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) allXs.push_back(pos[i].x);
				},
				ecs::Constraints::AcceptAll);
		const float expectedAll[] = {1.0f, 2.0f, 5.0f, 10.0f, 15.0f, 20.0f};
		CHECK(allXs.size() == 6);
		if (allXs.size() == 6) {
			GAIA_FOR(6) CHECK(allXs[i] == doctest::Approx(expectedAll[i]));
		}
	}

	// Verify parallel typed each and parallel Iter each
	{
		std::atomic<uint32_t> seenTyped{0};
		std::atomic<uint32_t> sumTyped{0};
		q.each(
				[&](const Position& p) {
					seenTyped.fetch_add(1, std::memory_order_relaxed);
					sumTyped.fetch_add((uint32_t)p.x, std::memory_order_relaxed);
				},
				ecs::QueryExecType::Parallel);
		CHECK(seenTyped.load() == 3);
		CHECK(sumTyped.load() == 37);

		std::atomic<uint32_t> seenEnabled{0};
		std::atomic<uint32_t> sumEnabled{0};
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) {
						seenEnabled.fetch_add(1, std::memory_order_relaxed);
						sumEnabled.fetch_add((uint32_t)pos[i].x, std::memory_order_relaxed);
					}
				},
				ecs::QueryExecType::Parallel, ecs::Constraints::EnabledOnly);
		CHECK(seenEnabled.load() == 3);
		CHECK(sumEnabled.load() == 37);

		std::atomic<uint32_t> seenDisabled{0};
		std::atomic<uint32_t> sumDisabled{0};
		q.each(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) {
						seenDisabled.fetch_add(1, std::memory_order_relaxed);
						sumDisabled.fetch_add((uint32_t)pos[i].x, std::memory_order_relaxed);
					}
				},
				ecs::QueryExecType::Parallel, ecs::Constraints::DisabledOnly);
		CHECK(seenDisabled.load() == 3);
		CHECK(sumDisabled.load() == 16);
	}

	// Verify arr across EnabledOnly, DisabledOnly, AcceptAll
	{
		cnt::darray<Position> enabledArr;
		q.arr(enabledArr, ecs::Constraints::EnabledOnly);
		CHECK(enabledArr.size() == 3);
		if (enabledArr.size() == 3) {
			CHECK(enabledArr[0].x == doctest::Approx(2.0f));
			CHECK(enabledArr[1].x == doctest::Approx(15.0f));
			CHECK(enabledArr[2].x == doctest::Approx(20.0f));
		}

		cnt::darray<Position> disabledArr;
		q.arr(disabledArr, ecs::Constraints::DisabledOnly);
		CHECK(disabledArr.size() == 3);
		if (disabledArr.size() == 3) {
			CHECK(disabledArr[0].x == doctest::Approx(1.0f));
			CHECK(disabledArr[1].x == doctest::Approx(5.0f));
			CHECK(disabledArr[2].x == doctest::Approx(10.0f));
		}

		cnt::darray<Position> allArr;
		q.arr(allArr, ecs::Constraints::AcceptAll);
		const float expectedAll[] = {1.0f, 2.0f, 5.0f, 10.0f, 15.0f, 20.0f};
		CHECK(allArr.size() == 6);
		if (allArr.size() == 6) {
			GAIA_FOR(6) CHECK(allArr[i].x == doctest::Approx(expectedAll[i]));
		}
	}

	// Verify job() collection (Default and Parallel)
	{
		cnt::darray<float> jobXs;
		auto jobDefault = q.job(
				[&](const Position& p) {
					jobXs.push_back(p.x);
				},
				ecs::QueryExecType::Default);
		CHECK(jobDefault.valid());
		if (jobDefault.valid()) {
			jobDefault.submit();
			jobDefault.wait();
		}
		CHECK(jobXs.size() == 3);
		if (jobXs.size() == 3) {
			CHECK(jobXs[0] == doctest::Approx(2.0f));
			CHECK(jobXs[1] == doctest::Approx(15.0f));
			CHECK(jobXs[2] == doctest::Approx(20.0f));
		}

		std::atomic<uint32_t> jobParSeen{0};
		std::atomic<uint32_t> jobParSum{0};
		auto jobPar = q.job(
				[&](ecs::Iter& it) {
					auto pos = it.view<Position>();
					GAIA_EACH(it) {
						jobParSeen.fetch_add(1, std::memory_order_relaxed);
						jobParSum.fetch_add((uint32_t)pos[i].x, std::memory_order_relaxed);
					}
				},
				ecs::QueryExecType::Parallel);
		CHECK(jobPar.valid());
		if (jobPar.valid()) {
			jobPar.submit();
			jobPar.wait();
		}
		CHECK(jobParSeen.load() == 3);
		CHECK(jobParSum.load() == 37);
	}
}

TEST_CASE("Query - cached grouped query after archetype creation") {
	TestWorld twld;

	auto eats = wld.add();
	auto carrot = wld.add();

	auto q = wld.query().all<Position>().group_by(eats);

	auto& info = q.fetch();
	q.match_all(info);
	CHECK(info.cache_archetype_view().empty());

	auto e = wld.add();
	wld.add<Position>(e, {1, 0, 0});
	wld.add(e, ecs::Pair(eats, carrot));

	// Grouped queries keep using the normal read-time refresh path.
	CHECK(info.cache_archetype_view().empty());
	CHECK(q.count() == 1);
	CHECK(!info.cache_archetype_view().empty());
	q.group_id(carrot);
	CHECK(q.count() == 1);
}

TEST_CASE("Query - grouped query identity hash includes group payload") {
	TestWorld twld;

	auto eats = wld.add();
	auto drinks = wld.add();
	auto carrot = wld.add();
	auto water = wld.add();

	auto e = wld.add();
	wld.add<Position>(e, {1, 0, 0});
	wld.add(e, ecs::Pair(eats, carrot));
	wld.add(e, ecs::Pair(drinks, water));

	auto qUnGrouped = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>();
	auto qGroupedEats = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>().group_by(eats);
	auto qGroupedDrinks = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>().group_by(drinks);

	CHECK(qUnGrouped.count() == 1);
	CHECK(qGroupedEats.count() == 1);
	CHECK(qGroupedDrinks.count() == 1);

	const auto hashUnGrouped = qUnGrouped.fetch().ctx().hashLookup.hash;
	const auto hashGroupedEats = qGroupedEats.fetch().ctx().hashLookup.hash;
	const auto hashGroupedDrinks = qGroupedDrinks.fetch().ctx().hashLookup.hash;

	CHECK(hashUnGrouped != 0);
	CHECK(hashGroupedEats != 0);
	CHECK(hashGroupedDrinks != 0);
	CHECK(hashUnGrouped != hashGroupedEats);
	CHECK(hashUnGrouped != hashGroupedDrinks);
	CHECK(hashGroupedEats != hashGroupedDrinks);
}

TEST_CASE("Query - custom grouped query refreshes on multiple group deps") {
	TestWorld twld;

	struct Marker {};

	auto root = wld.add();
	auto mid = wld.add();
	auto parentA = wld.add();
	auto parentB = wld.add();
	auto leafA = wld.add();
	auto leafB = wld.add();

	wld.add(parentA, ecs::Pair(ecs::Parent, mid));
	wld.add(mid, ecs::Pair(ecs::Parent, root));
	wld.add(parentB, ecs::Pair(ecs::Parent, root));

	wld.add(leafA, ecs::Pair(ecs::ChildOf, parentA));
	wld.add(leafB, ecs::Pair(ecs::ChildOf, parentB));

	wld.add<Position>(leafA, {0, 0, 0});
	wld.add<Position>(leafB, {0, 0, 0});
	wld.add<Marker>(leafA);
	wld.add<Marker>(leafB);

	auto group_by_parent_depth = []([[maybe_unused]] const ecs::World& world, const ecs::Archetype& archetype,
																	ecs::Entity groupBy) {
		if (archetype.pairs() == 0)
			return ecs::GroupId(0);

		auto ids = archetype.ids_view();
		for (auto id: ids) {
			if (!id.pair() || id.id() != groupBy.id())
				continue;

			auto curr = world.try_get(id.gen());
			ecs::GroupId depth = 1;
			constexpr uint32_t MaxTraversalDepth = 2048;
			GAIA_FOR(MaxTraversalDepth) {
				const auto next = world.target(curr, ecs::Parent);
				if (next == ecs::EntityBad || next == curr)
					break;
				++depth;
				curr = next;
			}

			return depth;
		}

		return ecs::GroupId(0);
	};

	auto q = wld.query()
							 .all<Position>()
							 .all<Marker>()
							 .group_by(ecs::ChildOf, group_by_parent_depth)
							 .group_dep(ecs::ChildOf)
							 .group_dep(ecs::Parent);

	auto collect_group = [&](ecs::GroupId groupId) {
		cnt::darr<ecs::Entity> ents;
		q.group_id(groupId).each([&](ecs::Entity e) {
			ents.push_back(e);
		});
		return ents;
	};

	{
		auto ents = collect_group(2);
		CHECK(ents.size() == 1);
		CHECK(ents[0] == leafB);
	}
	{
		auto ents = collect_group(3);
		CHECK(ents.size() == 1);
		CHECK(ents[0] == leafA);
	}

	wld.del(parentA, ecs::Pair(ecs::Parent, mid));

	{
		auto ents = collect_group(1);
		CHECK(ents.size() == 1);
		CHECK(ents[0] == leafA);
	}
	{
		auto ents = collect_group(2);
		CHECK(ents.size() == 1);
		CHECK(ents[0] == leafB);
	}
	CHECK(collect_group(3).empty());
}

TEST_CASE("Query - cached grouped queries with instance-local group filters") {
	TestWorld twld;

	auto eats = wld.add();
	auto carrot = wld.add();
	auto salad = wld.add();

	auto eCarrotA = wld.add();
	wld.add<Position>(eCarrotA, {1, 0, 0});
	wld.add(eCarrotA, ecs::Pair(eats, carrot));

	auto eCarrotB = wld.add();
	wld.add<Position>(eCarrotB, {2, 0, 0});
	wld.add(eCarrotB, ecs::Pair(eats, carrot));

	auto eSaladA = wld.add();
	wld.add<Position>(eSaladA, {3, 0, 0});
	wld.add(eSaladA, ecs::Pair(eats, salad));

	auto eSaladB = wld.add();
	wld.add<Position>(eSaladB, {4, 0, 0});
	wld.add(eSaladB, ecs::Pair(eats, salad));

	auto qCarrot = wld.query().all<Position>().group_by(eats);
	auto qSalad = wld.query().all<Position>().group_by(eats);

	qCarrot.group_id(carrot);
	qSalad.group_id(salad);

	CHECK(qCarrot.count() == 2);
	CHECK(qSalad.count() == 2);
	expect_exact_entities(qCarrot, {eCarrotA, eCarrotB});
	expect_exact_entities(qSalad, {eSaladA, eSaladB});
	{
		cnt::darray<ecs::Entity> carrotArr;
		cnt::darray<ecs::Entity> saladArr;
		qCarrot.arr(carrotArr);
		qSalad.arr(saladArr);
		CHECK(carrotArr.size() == 2);
		CHECK(saladArr.size() == 2);
		CHECK(carrotArr[0] == eCarrotA);
		CHECK(carrotArr[1] == eCarrotB);
		CHECK(saladArr[0] == eSaladA);
		CHECK(saladArr[1] == eSaladB);
	}
	CHECK(qCarrot.count() == 2);
	expect_exact_entities(qCarrot, {eCarrotA, eCarrotB});
}

TEST_CASE("QueryInfo - uncached transient single-archetype grouping") {
	TestWorld twld;

	const auto eats = wld.add();
	const auto carrot = wld.add();
	const auto salad = wld.add();

	const auto eCarrot = wld.add();
	wld.add<Position>(eCarrot, {1, 0, 0});
	wld.add(eCarrot, ecs::Pair(eats, carrot));

	const auto eSalad = wld.add();
	wld.add<Position>(eSalad, {2, 0, 0});
	wld.add<Something>(eSalad, {true});
	wld.add(eSalad, ecs::Pair(eats, salad));

	auto q = wld.uquery().all<Position>().group_by(eats);
	auto& info = q.fetch();

	const auto* pCarrotArchetype = wld.fetch(eCarrot).pArchetype;
	const auto* pSaladArchetype = wld.fetch(eSalad).pArchetype;
	CHECK(pCarrotArchetype != nullptr);
	CHECK(pSaladArchetype != nullptr);
	if (pCarrotArchetype == nullptr || pSaladArchetype == nullptr)
		return;

	info.test_add_transient_archetype(pCarrotArchetype);
	CHECK(info.cache_archetype_view().size() == 1);
	CHECK(info.group_data_view().size() == 1);
	CHECK(info.group_id(0) == ecs::GroupId(carrot.id()));
	{
		const auto* pCarrotGroup = info.selected_group_data(ecs::GroupId(carrot.id()));
		CHECK(pCarrotGroup != nullptr);
		if (pCarrotGroup == nullptr)
			return;
		CHECK(pCarrotGroup->groupId == ecs::GroupId(carrot.id()));
		CHECK(pCarrotGroup->idxFirst == 0);
		CHECK(pCarrotGroup->idxLast == 0);
	}
	CHECK(info.selected_group_data(ecs::GroupId(salad.id())) == nullptr);

	info.test_add_transient_archetype(pSaladArchetype);
	CHECK(info.cache_archetype_view().size() == 1);
	CHECK(info.group_data_view().size() == 1);
	CHECK(info.group_id(0) == ecs::GroupId(salad.id()));

	q.match_all(info);
	CHECK(q.count() == 2);
	CHECK(!info.cache_archetype_view().empty());
	CHECK(info.group_data_view().size() >= 2);
	{
		const auto* pCarrotGroup = info.selected_group_data(ecs::GroupId(carrot.id()));
		CHECK(pCarrotGroup != nullptr);
		if (pCarrotGroup != nullptr)
			CHECK(pCarrotGroup->groupId == ecs::GroupId(carrot.id()));
	}
	{
		const auto* pSaladGroup = info.selected_group_data(ecs::GroupId(salad.id()));
		CHECK(pSaladGroup != nullptr);
		if (pSaladGroup != nullptr)
			CHECK(pSaladGroup->groupId == ecs::GroupId(salad.id()));
	}
}

TEST_CASE("QueryInfo - inherited data view exposes inherited prefab payload") {
	TestWorld twld;

	const auto prefabAnimal = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefabAnimal, {5, 6, 7});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto instance = wld.instantiate(prefabAnimal);
	const auto* pInstanceArchetype = wld.fetch(instance).pArchetype;
	CHECK(pInstanceArchetype != nullptr);
	if (pInstanceArchetype == nullptr)
		return;

	auto q = wld.uquery().all<Position>();
	auto& info = q.fetch();
	CHECK(q.count() == 1);
	info.test_add_transient_archetype(pInstanceArchetype);

	const auto archetypes = info.cache_archetype_view();
	CHECK(archetypes.size() == 1);
	if (archetypes.size() != 1)
		return;
	const auto* pArchetype = archetypes[0];
	CHECK(pArchetype != nullptr);
	if (pArchetype == nullptr)
		return;

	CHECK(info.try_inherited_data_view(pArchetype).empty());

	const auto inheritedData = info.inherited_data_view(pArchetype);
	const auto terms = info.ctx().data.terms_view();
	CHECK(terms.size() == 1);
	if (terms.size() != 1)
		return;
	const auto fieldIdx = terms[0].fieldIndex;
	CHECK(fieldIdx < inheritedData.size());
	if (fieldIdx >= inheritedData.size())
		return;

	const auto* pInheritedPos = static_cast<const Position*>(inheritedData[fieldIdx]);
	CHECK(pInheritedPos != nullptr);
	if (pInheritedPos == nullptr)
		return;
	CHECK(pInheritedPos->x == doctest::Approx(5.0f));
	CHECK(pInheritedPos->y == doctest::Approx(6.0f));
	CHECK(pInheritedPos->z == doctest::Approx(7.0f));

	const auto inheritedDataCached = info.try_inherited_data_view(pArchetype);
	CHECK(fieldIdx < inheritedDataCached.size());
	if (fieldIdx >= inheritedDataCached.size())
		return;
	CHECK(inheritedDataCached[fieldIdx] == inheritedData[fieldIdx]);

	CHECK(wld.has(instance));
}

TEST_CASE("QueryInfo - diagnostics and explicit invalidation stay stable") {
	TestWorld twld;

	const auto e0 = wld.add();
	const auto e1 = wld.add();
	wld.add<Position>(e0, {1, 0, 0});
	wld.add<Position>(e1, {2, 0, 0});
	wld.add<Rotation>(e1, {3, 0, 0, 1});

	auto qA = wld.query().all<Position>();
	auto qB = wld.query().all<Position>();
	auto qC = wld.query().all<Position>().no<Rotation>();

	auto& infoA = qA.fetch();
	auto& infoB = qB.fetch();
	auto& infoC = qC.fetch();

	CHECK(infoA.op_count() > 0);
	CHECK(infoA.op_signature() != 0);
	CHECK(infoA.op_count() == infoB.op_count());
	CHECK(infoA.op_signature() == infoB.op_signature());
	CHECK(infoA.op_signature() != infoC.op_signature());

	qA.match_all(infoA);
	CHECK(qA.count() == 2);
	const auto archetypeCntBefore = infoA.cache_archetype_view().size();

	infoA.invalidate_seed();
	qA.match_all(infoA);
	CHECK(qA.count() == 2);
	CHECK(infoA.cache_archetype_view().size() == archetypeCntBefore);

	infoA.invalidate_result();
	qA.match_all(infoA);
	CHECK(qA.count() == 2);
	CHECK(infoA.cache_archetype_view().size() == archetypeCntBefore);
}

TEST_CASE("Query - cached relation wildcard query after repeated pair additions") {
	TestWorld twld;
	static constexpr uint32_t PairCount = 30;

	auto rel = wld.add();
	cnt::darray<ecs::Entity> targets;
	targets.reserve(PairCount);
	GAIA_FOR(PairCount) {
		targets.push_back(wld.add());
	}

	auto q = wld.query().all(ecs::Pair{rel, ecs::All}).no<ecs::Core_>().no<ecs::System_>();
	CHECK(q.count() == 0);

	auto e = wld.add();
	GAIA_FOR(PairCount) {
		wld.add(e, ecs::Pair(rel, targets[i]));
	}

	CHECK(q.count() == 1);
}

TEST_CASE("Component index exact and wildcard pair match counts") {
	TestWorld twld;

	const auto rel0 = wld.add();
	const auto rel1 = wld.add();
	const auto tgt0 = wld.add();
	const auto tgt1 = wld.add();

	const auto e = wld.add();
	wld.add(e, ecs::Pair(rel0, tgt0));
	wld.add(e, ecs::Pair(rel0, tgt1));
	wld.add(e, ecs::Pair(rel1, tgt1));

	const auto* pArchetype = wld.fetch(e).pArchetype;
	CHECK(pArchetype != nullptr);
	if (pArchetype == nullptr)
		return;

	CHECK(ecs::world_component_index_match_count(wld, *pArchetype, ecs::Pair(rel0, tgt0)) == 1);
	CHECK(ecs::world_component_index_match_count(wld, *pArchetype, ecs::Pair(rel0, tgt1)) == 1);
	CHECK(ecs::world_component_index_match_count(wld, *pArchetype, ecs::Pair(rel1, tgt1)) == 1);
	CHECK(ecs::world_component_index_match_count(wld, *pArchetype, ecs::Pair(rel0, ecs::All)) == 2);
	CHECK(ecs::world_component_index_match_count(wld, *pArchetype, ecs::Pair(ecs::All, tgt1)) == 2);
	CHECK(ecs::world_component_index_match_count(wld, *pArchetype, ecs::Pair(ecs::All, ecs::All)) == 3);
}

TEST_CASE("Component index exact term entries across add and delete archetype moves") {
	TestWorld twld;

	const auto pos = wld.add<Position>().entity;
	const auto game = wld.add();

	const auto* pRootArchetype = wld.fetch(game).pArchetype;
	CHECK(pRootArchetype != nullptr);
	if (pRootArchetype == nullptr)
		return;
	CHECK(ecs::world_component_index_comp_idx(wld, *pRootArchetype, pos) == BadIndex);
	CHECK(ecs::world_component_index_match_count(wld, *pRootArchetype, pos) == 0);

	wld.add<Position>(game, {1, 2, 3});
	const auto* pValueArchetype = wld.fetch(game).pArchetype;
	CHECK(pValueArchetype != nullptr);
	if (pValueArchetype == nullptr)
		return;
	CHECK(ecs::world_component_index_comp_idx(wld, *pValueArchetype, pos) != BadIndex);
	CHECK(ecs::world_component_index_match_count(wld, *pValueArchetype, pos) == 1);

	wld.del<Position>(game);
	const auto* pRootAgain = wld.fetch(game).pArchetype;
	CHECK(pRootAgain != nullptr);
	if (pRootAgain == nullptr)
		return;
	CHECK(ecs::world_component_index_comp_idx(wld, *pRootAgain, pos) == BadIndex);
	CHECK(ecs::world_component_index_match_count(wld, *pRootAgain, pos) == 0);
}

TEST_CASE("Query - exact owned term matcher with inherited fallback") {
	TestWorld twld;

	const auto owned = wld.add();
	const auto ownedEntity = wld.add();
	wld.add(ownedEntity, owned);

	const auto prefab = wld.prefab();
	wld.add(prefab, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<Position>(prefab, {1, 2, 3});

	const auto instance = wld.instantiate(prefab);

	auto qOwned = wld.uquery().all(owned);
	CHECK(qOwned.count() == 1);
	expect_exact_entities(qOwned, {ownedEntity});

	auto qInherited = wld.uquery().all<Position>();
	CHECK(qInherited.count() == 1);
	expect_exact_entities(qInherited, {instance});
}

TEST_CASE("Query - cached local and shared query state is immediately updated by cache propagation") {
	TestWorld twld;

	auto qShared = wld.query().scope(ecs::QueryCacheScope::Shared).all<Position>();
	auto qLocal = wld.query().all<Position>();
	auto qNone = wld.query().kind(ecs::QueryCacheKind::None).all<Position>();
	auto qUncached = wld.uquery().all<Position>();

	auto& sharedInfo = qShared.fetch();
	auto& localInfo = qLocal.fetch();
	auto& noneInfo = qNone.fetch();
	auto& uncachedInfo = qUncached.fetch();
	qShared.match_all(sharedInfo);
	qLocal.match_all(localInfo);
	qNone.match_all(noneInfo);
	qUncached.match_all(uncachedInfo);

	CHECK(sharedInfo.cache_archetype_view().empty());
	CHECK(localInfo.cache_archetype_view().empty());
	CHECK(noneInfo.cache_archetype_view().empty());
	CHECK(uncachedInfo.cache_archetype_view().empty());

	auto e = wld.add();
	wld.add<Position>(e, {1, 0, 0});

	CHECK(sharedInfo.cache_archetype_view().size() == 1);
	CHECK(localInfo.cache_archetype_view().size() == 1);
	CHECK(noneInfo.cache_archetype_view().empty());
	CHECK(uncachedInfo.cache_archetype_view().empty());
	CHECK(qShared.count() == 1);
	CHECK(qLocal.count() == 1);
	CHECK(qNone.count() == 1);
	CHECK(qUncached.count() == 1);
}

TEST_CASE("Query - cached cursor resets after lookup bucket revision changes") {
	static_assert(std::is_trivially_destructible_v<ecs::QueryCtx>);
	ecs::QueryArchetypeCacheIndexMap cursors;
	const auto key = ecs::EntityLookupKey(ecs::Entity(42, 0));

	CHECK(ecs::vm::detail::handle_last_archetype_match(&cursors, key, 5, 1) == 0);
	CHECK(cursors[key].index == 5);
	CHECK(cursors[key].revision == 1);

	CHECK(ecs::vm::detail::handle_last_archetype_match(&cursors, key, 7, 1) == 5);
	CHECK(cursors[key].index == 7);
	CHECK(cursors[key].revision == 1);

	CHECK(ecs::vm::detail::handle_last_archetype_match(&cursors, key, 6, 2) == 0);
	CHECK(cursors[key].index == 6);
	CHECK(cursors[key].revision == 2);

	CHECK(ecs::vm::detail::handle_last_archetype_match(&cursors, ecs::EntityBadLookupKey, 4, 1) == 0);
	CHECK(cursors[ecs::EntityBadLookupKey].index == 4);
	CHECK(cursors[ecs::EntityBadLookupKey].revision == 1);

	CHECK(ecs::vm::detail::handle_last_archetype_match(&cursors, ecs::EntityBadLookupKey, 3, 2) == 0);
	CHECK(cursors[ecs::EntityBadLookupKey].index == 3);
	CHECK(cursors[ecs::EntityBadLookupKey].revision == 2);
}

TEST_CASE("Query - cached structural query drops deleted archetypes after gc") {
	TestWorld twld;

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});
	wld.add<Acceleration>(e, {4, 5, 6});
	wld.set_max_lifespan(e, 1);

	auto q = wld.query().all<Position&>().all<Acceleration&>();
	CHECK(q.count() == 1);

	auto& info = q.fetch();
	CHECK(info.cache_archetype_view().size() == 1);

	wld.del<Acceleration>(e);
	twld.update();

	CHECK(q.count() == 0);
	CHECK(info.cache_archetype_view().empty());
}

namespace {
	//! Updates allowed before an emptied archetype counts as kept.
	constexpr uint32_t ArchetypeLifespanUpdateLimit = 4 * ecs::Archetype::MAX_ARCHETYPE_LIFESPAN;

	//! Empties the archetype of an entity holding Position and Acceleration by removing Acceleration,
	//! then counts the world updates until the archetype is deleted.
	//! \param w World holding the entity.
	//! \param e Entity holding Position and Acceleration, the only one in its archetype.
	//! \return Updates run until the archetype was deleted, or ArchetypeLifespanUpdateLimit when it is
	//!         still there after that many.
	uint32_t updates_until_emptied_archetype_deleted(ecs::World& w, ecs::Entity e) {
		auto q = w.query().all<Position&>().all<Acceleration&>();
		CHECK(q.count() == 1);
		auto& info = q.fetch();
		CHECK(info.cache_archetype_view().size() == 1);

		w.del<Acceleration>(e);
		GAIA_FOR(ArchetypeLifespanUpdateLimit) {
			w.update();
			if (info.cache_archetype_view().empty())
				return i + 1;
		}
		return ArchetypeLifespanUpdateLimit;
	}

	//! Adds an entity holding Position and Acceleration.
	//! \param w World to add the entity to.
	//! \return The new entity.
	ecs::Entity add_position_acceleration(ecs::World& w) {
		auto e = w.add();
		w.add<Position>(e, {1, 2, 3});
		w.add<Acceleration>(e, {4, 5, 6});
		return e;
	}

	//! Counts the updates an emptied archetype set to live one update survives, the shortest lifespan.
	//! \return Updates until that archetype is deleted.
	uint32_t updates_until_shortest_lived_archetype_deleted() {
		ecs::World w;
		auto e = add_position_acceleration(w);
		w.set_max_lifespan(e, 1);
		return updates_until_emptied_archetype_deleted(w, e);
	}
} // namespace

TEST_CASE("World - an emptied archetype stays for the documented default lifespan") {
	const uint32_t shortest = updates_until_shortest_lived_archetype_deleted();
	CHECK(shortest < ArchetypeLifespanUpdateLimit);

	ecs::World w;
	auto e = add_position_acceleration(w);
	// Each lifespan tick beyond the first keeps the archetype one update longer.
	CHECK(updates_until_emptied_archetype_deleted(w, e) == shortest + ecs::Archetype::MAX_ARCHETYPE_LIFESPAN - 1);
}

TEST_CASE("World - default archetype lifespan applies to archetypes created after it is set") {
	const uint32_t shortest = updates_until_shortest_lived_archetype_deleted();

	{
		ecs::World w;
		CHECK(w.default_max_lifespan() == ecs::Archetype::MAX_ARCHETYPE_LIFESPAN);
		w.set_default_max_lifespan(5);
		CHECK(w.default_max_lifespan() == 5);
		auto e = add_position_acceleration(w);
		CHECK(updates_until_emptied_archetype_deleted(w, e) == shortest + 4);
	}
	{
		// Zero keeps an emptied archetype for good.
		ecs::World w;
		w.set_default_max_lifespan(0);
		auto e = add_position_acceleration(w);
		CHECK(updates_until_emptied_archetype_deleted(w, e) == ArchetypeLifespanUpdateLimit);
	}
	{
		// An archetype keeps the lifespan it was created with.
		ecs::World w;
		auto e = add_position_acceleration(w);
		w.set_default_max_lifespan(0);
		CHECK(updates_until_emptied_archetype_deleted(w, e) == shortest + ecs::Archetype::MAX_ARCHETYPE_LIFESPAN - 1);
	}
	{
		// Resetting an archetype's lifespan gives it the world's default.
		ecs::World w;
		w.set_default_max_lifespan(5);
		auto e = add_position_acceleration(w);
		w.set_max_lifespan(e, 0);
		w.set_max_lifespan(e);
		CHECK(updates_until_emptied_archetype_deleted(w, e) == shortest + 4);
	}
	{
		// Clearing the world keeps the setting.
		ecs::World w;
		w.set_default_max_lifespan(7);
		w.cleanup();
		CHECK(w.default_max_lifespan() == 7);
	}
}

TEST_CASE("Query - cached structural query matches uncached count across archetype reuse") {
	struct CTransform {
		float x = 0.0f;
		float y = 0.0f;
	};
	struct CProjectile {
		float vx = 0.0f;
		float vy = 0.0f;
	};

	enum class Mode : uint8_t { PersistentCached, LocalCachedEachFrame };

	auto runScenario = [](Mode mode, int& failCycle, uint32_t& cachedCountOut, uint32_t& referenceCountOut) {
		ecs::World world;
		auto qReference = world.uquery().all<CTransform&>().all<CProjectile&>();
		ecs::Query qPersistent;
		if (mode == Mode::PersistentCached)
			qPersistent = world.query().all<CTransform&>().all<CProjectile&>();

		for (int cycle = 0; cycle < 100; ++cycle) {
			{
				auto& cb = world.cmd_buffer_st();
				const auto e = cb.add();
				cb.add<CTransform>(e, {1.0f, 2.0f});
				cb.add<CProjectile>(e, {3.0f, 4.0f});
				cb.commit();
			}

			uint32_t cachedCount = 0;
			if (mode == Mode::PersistentCached) {
				cachedCount = qPersistent.count();
			} else {
				auto qLocal = world.query().all<CTransform&>().all<CProjectile&>();
				cachedCount = qLocal.count();
			}

			const uint32_t referenceCount = qReference.count();
			if (cachedCount != referenceCount) {
				failCycle = cycle;
				cachedCountOut = cachedCount;
				referenceCountOut = referenceCount;
				return false;
			}

			cnt::darr<ecs::Entity> toDelete;
			qReference.each([&](ecs::Iter& it) {
				const auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					toDelete.push_back(entities[i]);
				}
			});

			auto& cb = world.cmd_buffer_st();
			for (const auto e: toDelete)
				cb.del(e);
			cb.commit();

			world.update();
			if ((cycle % 7) == 0)
				world.update();
		}

		return true;
	};

	int failCycle = -1;
	uint32_t cachedCount = 0;
	uint32_t referenceCount = 0;
	CHECK(runScenario(Mode::PersistentCached, failCycle, cachedCount, referenceCount));
	CHECK(failCycle == -1);
	CHECK(cachedCount == referenceCount);

	failCycle = -1;
	cachedCount = 0;
	referenceCount = 0;
	CHECK(runScenario(Mode::LocalCachedEachFrame, failCycle, cachedCount, referenceCount));
	CHECK(failCycle == -1);
	CHECK(cachedCount == referenceCount);
}

TEST_CASE("Query - cached structural queries stay coherent across deterministic archetype changes") {
	struct CacheStressA {
		uint32_t v = 0;
	};
	struct CacheStressB {
		uint32_t v = 0;
	};
	struct CacheStressC {
		uint32_t v = 0;
	};
	struct CacheStressD {
		uint32_t v = 0;
	};

	TestWorld twld;

	const auto compA = wld.add<CacheStressA>().entity;
	const auto compB = wld.add<CacheStressB>().entity;
	const auto compC = wld.add<CacheStressC>().entity;
	const auto compD = wld.add<CacheStressD>().entity;
	const auto rel0 = wld.add();
	const auto rel1 = wld.add();
	const auto tgt0 = wld.add();
	const auto tgt1 = wld.add();

	auto qA = wld.query().all(compA);
	auto qAB = wld.query().all(compA).all(compB);
	auto qOrBC = wld.query().or_(compB).or_(compC);
	auto qNoD = wld.query().all(compA).no(compD);
	auto qPairExact = wld.query().all(ecs::Pair(rel0, tgt0));
	auto qPairRelAny = wld.query().all(ecs::Pair(rel0, ecs::All));
	auto qPairTgtAny = wld.query().all(ecs::Pair(ecs::All, tgt0));

	cnt::darr<ecs::Entity> live;
	cnt::darr<ecs::Entity> cachedEntities;
	cnt::darr<ecs::Entity> referenceEntities;

	uint32_t rng = 0x12345678;
	auto nextRand = [&]() {
		rng = rng * 1664525U + 1013904223U;
		return rng;
	};

	auto collect = [](ecs::Query& query, cnt::darr<ecs::Entity>& out) {
		out.clear();
		query.each([&](ecs::Entity entity) {
			out.push_back(entity);
		});
	};

	auto sameEntitySet = [](const cnt::darr<ecs::Entity>& left, const cnt::darr<ecs::Entity>& right) {
		if (left.size() != right.size())
			return false;

		for (const auto entity: left) {
			bool found = false;
			for (const auto candidate: right) {
				if (candidate != entity)
					continue;

				found = true;
				break;
			}

			if (!found)
				return false;
		}

		return true;
	};

	auto addEntity = [&](uint32_t seed, uint32_t cycle) {
		const auto entity = wld.add();
		if ((seed & 0x01U) != 0)
			wld.add<CacheStressA>(entity, {cycle});
		if ((seed & 0x02U) != 0)
			wld.add<CacheStressB>(entity, {cycle + 1});
		if ((seed & 0x04U) != 0)
			wld.add<CacheStressC>(entity, {cycle + 2});
		if ((seed & 0x08U) != 0)
			wld.add<CacheStressD>(entity, {cycle + 3});
		if ((seed & 0x10U) != 0)
			wld.add(entity, ecs::Pair(rel0, tgt0));
		if ((seed & 0x20U) != 0)
			wld.add(entity, ecs::Pair(rel0, tgt1));
		if ((seed & 0x40U) != 0)
			wld.add(entity, ecs::Pair(rel1, tgt0));

		live.push_back(entity);
	};

	auto pickLive = [&]() {
		return nextRand() % live.size();
	};

	auto mutateLiveEntity = [&](uint32_t cycle) {
		if (live.empty())
			return;

		const auto liveIdx = pickLive();
		const auto entity = live[liveIdx];
		if (!wld.has(entity)) {
			core::swap_erase(live, liveIdx);
			return;
		}

		switch (nextRand() % 8U) {
			case 0:
				if (wld.has<CacheStressA>(entity))
					wld.del<CacheStressA>(entity);
				else
					wld.add<CacheStressA>(entity, {cycle});
				break;
			case 1:
				if (wld.has<CacheStressB>(entity))
					wld.del<CacheStressB>(entity);
				else
					wld.add<CacheStressB>(entity, {cycle});
				break;
			case 2:
				if (wld.has<CacheStressC>(entity))
					wld.del<CacheStressC>(entity);
				else
					wld.add<CacheStressC>(entity, {cycle});
				break;
			case 3:
				if (wld.has<CacheStressD>(entity))
					wld.del<CacheStressD>(entity);
				else
					wld.add<CacheStressD>(entity, {cycle});
				break;
			case 4:
				if (wld.has(entity, ecs::Pair(rel0, tgt0)))
					wld.del(entity, ecs::Pair(rel0, tgt0));
				else
					wld.add(entity, ecs::Pair(rel0, tgt0));
				break;
			case 5:
				if (wld.has(entity, ecs::Pair(rel0, tgt1)))
					wld.del(entity, ecs::Pair(rel0, tgt1));
				else
					wld.add(entity, ecs::Pair(rel0, tgt1));
				break;
			case 6:
				if (wld.has(entity, ecs::Pair(rel1, tgt0)))
					wld.del(entity, ecs::Pair(rel1, tgt0));
				else
					wld.add(entity, ecs::Pair(rel1, tgt0));
				break;
			default:
				wld.del(entity);
				core::swap_erase(live, liveIdx);
				break;
		}
	};

	auto compare = [&](const char* label, uint32_t cycle, ecs::Query& cached, ecs::Query reference) {
		CAPTURE(label);
		CAPTURE(cycle);

		collect(cached, cachedEntities);
		collect(reference, referenceEntities);

		CHECK(cachedEntities.size() == referenceEntities.size());
		CHECK(sameEntitySet(cachedEntities, referenceEntities));
		CHECK(wld.verify_query_cache());
	};

	for (uint32_t cycle = 0; cycle < 160; ++cycle) {
		const auto addCount = 1 + (nextRand() % 3U);
		for (uint32_t i = 0; i < addCount; ++i)
			addEntity(nextRand(), cycle);

		const auto mutationCount = 1 + (nextRand() % 4U);
		for (uint32_t i = 0; i < mutationCount; ++i)
			mutateLiveEntity(cycle);

		if ((cycle % 5U) == 0)
			wld.update();
		if ((cycle % 17U) == 0)
			twld.update();

		compare("all A", cycle, qA, wld.uquery().all(compA));
		compare("all A B", cycle, qAB, wld.uquery().all(compA).all(compB));
		compare("or B C", cycle, qOrBC, wld.uquery().or_(compB).or_(compC));
		compare("all A no D", cycle, qNoD, wld.uquery().all(compA).no(compD));
		compare("pair exact", cycle, qPairExact, wld.uquery().all(ecs::Pair(rel0, tgt0)));
		compare("pair rel wildcard", cycle, qPairRelAny, wld.uquery().all(ecs::Pair(rel0, ecs::All)));
		compare("pair tgt wildcard", cycle, qPairTgtAny, wld.uquery().all(ecs::Pair(ecs::All, tgt0)));

		auto qLocal = wld.query().all(compA).all(ecs::Pair(rel0, ecs::All));
		compare("local all A pair rel wildcard", cycle, qLocal, wld.uquery().all(compA).all(ecs::Pair(rel0, ecs::All)));
	}

	twld.update();
	CHECK(wld.verify_query_cache());
}

TEST_CASE("Query - cached structural query across immediate add and gc") {
	TestWorld twld;

	auto e0 = wld.add();
	wld.add<Position>(e0, {1, 0, 0});
	wld.add<Something>(e0, {false});

	auto q = wld.query().all<Position>().all<Something>();
	auto& info = q.fetch();

	CHECK(q.count() == 1);
	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == 1);

	auto e1 = wld.add();
	wld.add<Position>(e1, {2, 0, 0});
	wld.add<Something>(e1, {true});
	wld.add<Acceleration>(e1, {1, 0, 0});
	// The archetype e1 leaves goes at the first gc after it empties
	wld.set_max_lifespan(e1, 1);
	CHECK(info.cache_archetype_view().size() == 2);
	CHECK(q.count() == 2);
	CHECK(info.cache_archetype_view().size() == 2);

	wld.del<Something>(e1);
	twld.update();

	CHECK(q.count() == 1);
	CHECK(info.cache_archetype_view().size() == 1);
}

TEST_CASE("Query - cached query destruction unregisters archetype reverse index") {
	TestWorld twld;

	auto e = wld.add();
	wld.add<Position>(e, {1, 2, 3});
	wld.add<Acceleration>(e, {4, 5, 6});
	wld.set_max_lifespan(e, 1);

	{
		auto q = wld.query().all<Position&>().all<Acceleration&>();
		CHECK(q.count() == 1);
	}

	wld.del<Acceleration>(e);
	twld.update();

	CHECK(wld.query().all<Position&>().all<Acceleration&>().count() == 0);
}

TEST_CASE("Query - cached reverse index across repeated immediate add gc and destruction") {
	TestWorld twld;
	for (int i = 0; i < 256; ++i) {
		auto e0 = wld.add();
		wld.add<Position>(e0, {1, 0, 0});
		wld.add<Something>(e0, {false});

		{
			auto q = wld.query().all<Position>().all<Something>();
			auto& info = q.fetch();

			CHECK(q.count() == 1);
			CHECK(info.cache_archetype_view().size() == 1);

			auto e1 = wld.add();
			wld.add<Position>(e1, {2, 0, 0});
			wld.add<Something>(e1, {true});
			wld.add<Acceleration>(e1, {1, 0, 0});
			// The archetype e1 leaves goes at the first gc after it empties
			wld.set_max_lifespan(e1, 1);

			CHECK(info.cache_archetype_view().size() == 2);

			wld.del<Something>(e1);
			twld.update();

			CHECK(q.count() == 1);
			CHECK(info.cache_archetype_view().size() == 1);
		}

		CHECK(wld.query().all<Position>().all<Something>().count() == 1);

		wld.del(e0);
		twld.update();

		CHECK(wld.query().all<Position>().all<Something>().count() == 0);
	}
}

TEST_CASE("Query - inherited term data handles Any, Or, and Not without owner") {
	struct InheritArmor {
		int value;
	};

	auto run_case = [](bool useCached) {
		TestWorld twld;

		const auto armorComp = wld.add<InheritArmor>().entity;
		wld.add(armorComp, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto prefab = wld.prefab();
		wld.add<InheritArmor>(prefab, {50});

		const auto instWithArmor = wld.instantiate(prefab);
		wld.add<Position>(instWithArmor, {1.0f, 2.0f, 3.0f});

		const auto plainNoArmor = wld.add();
		wld.add<Position>(plainNoArmor, {4.0f, 5.0f, 6.0f});

		// ALL + ANY inherited term: archetype without owner must leave cached pointer null without crashing.
		{
			auto qAny = useCached ? wld.query() : wld.uquery();
			qAny.all<Position>().any<InheritArmor>();

			uint32_t seenCount = 0;
			int armorSum = 0;
			qAny.each([&](ecs::Iter& it) {
				const auto ents = it.view<ecs::Entity>();
				if (it.size() > 0 && wld.has<InheritArmor>(ents[0])) {
					const auto armor = it.view_any<InheritArmor>(1);
					GAIA_EACH(it) {
						CHECK(ents[i] == instWithArmor);
						armorSum += armor[i].value;
						++seenCount;
					}
				} else {
					GAIA_EACH(it) {
						CHECK(ents[i] == plainNoArmor);
						++seenCount;
					}
				}
			});
			CHECK(seenCount == 2);
			CHECK(armorSum == 50);
		}

		// OR with inherited term: archetype without owner must still iterate safely.
		{
			auto qOr = useCached ? wld.query() : wld.uquery();
			qOr.or_<Position>().or_<InheritArmor>();

			uint32_t seenCount = 0;
			int armorSum = 0;
			qOr.each([&](ecs::Iter& it) {
				const auto ents = it.view<ecs::Entity>();
				if (it.size() > 0 && wld.has<InheritArmor>(ents[0])) {
					const auto armor = it.view_any<InheritArmor>(1);
					GAIA_EACH(it) {
						armorSum += armor[i].value;
						++seenCount;
					}
				} else {
					seenCount += it.size();
				}
			});
			CHECK(seenCount == 2);
			CHECK(armorSum == 50);
		}

		// ALL + NOT inherited term: Not terms must be skipped when building inherited data pointers.
		{
			auto qNo = useCached ? wld.query() : wld.uquery();
			qNo.all<Position>().no<InheritArmor>();

			cnt::darr<ecs::Entity> seen;
			qNo.each([&](ecs::Entity e, const Position& p) {
				(void)p;
				seen.push_back(e);
			});
			CHECK(seen.size() == 1);
			if (seen.size() == 1)
				CHECK(seen[0] == plainNoArmor);
		}

		// Empty matched inherited archetype must not assert when rebuilding inherited data, and must recover when repopulated.
		{
			auto qAll = useCached ? wld.query() : wld.uquery();
			qAll.all<Position>().all<InheritArmor>();
			CHECK(qAll.count() == 1);

			wld.del(instWithArmor);
			wld.update();

			uint32_t cntEmpty = 0;
			qAll.each([&](const Position&, const InheritArmor&) {
				++cntEmpty;
			});
			CHECK(cntEmpty == 0);

			const auto instFresh = wld.instantiate(prefab);
			wld.add<Position>(instFresh, {7.0f, 8.0f, 9.0f});
			int hpRead = 0;
			qAll.each([&](const Position&, const InheritArmor& a) {
				hpRead += a.value;
			});
			CHECK(hpRead == 50);
		}
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

TEST_CASE("Query - inherited cached pointers invalidate when owner moves, swaps rows, or frees chunk") {
	struct InheritHealth {
		int hp;
	};

	auto run_case = [](bool useCached) {
		TestWorld twld;

		const auto healthComp = wld.add<InheritHealth>().entity;
		wld.add(healthComp, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		// Place prefabA (row 0) and prefabB (row 1) in the same archetype & chunk.
		const auto prefabA = wld.prefab();
		wld.add<InheritHealth>(prefabA, {100});
		const auto prefabB = wld.prefab();
		wld.add<InheritHealth>(prefabB, {200});

		const auto instB = wld.instantiate(prefabB);
		wld.add<Position>(instB, {1.0f, 0.0f, 0.0f});

		// qAny exercises QueryInfo::archetypeInheritedData directly through the archetype cache.
		auto qAny = useCached ? wld.query() : wld.uquery();
		qAny.all<Position>().any<InheritHealth>();

		// qAll exercises semantic ALL inherited reads across the same owner transitions.
		auto qAll = useCached ? wld.query() : wld.uquery();
		qAll.all<Position>().all<InheritHealth>();

		auto read_hp_typed = [&]() {
			int total = 0;
			qAll.each([&](const Position&, const InheritHealth& h) {
				total += h.hp;
			});
			return total;
		};

		auto read_hp_any_iter = [&]() {
			int total = 0;
			qAny.each([&](ecs::Iter& it) {
				const auto health = it.view_any<InheritHealth>(1);
				GAIA_EACH(it) {
					total += health[i].hp;
				}
			});
			return total;
		};

		CHECK(read_hp_typed() == 200);
		CHECK(read_hp_any_iter() == 200);

		const auto* pInstArch = ecs::world_entity_archetype(wld, instB);
		CHECK(pInstArch != nullptr);
		if (pInstArch == nullptr)
			return;

		if (useCached) {
			auto& info = qAny.fetch();
			const auto cached = info.try_inherited_data_view(pInstArch);
			CHECK_FALSE(cached.empty());
			if (!cached.empty())
				CHECK(cached[1] == static_cast<const void*>(&wld.get<InheritHealth>(prefabB)));
		}

		// 1. Delete prefabA so prefabB swaps from row 1 -> row 0 in its chunk.
		wld.del(prefabA);
		wld.update();

		if (useCached) {
			auto& info = qAny.fetch();
			CHECK(info.try_inherited_data_view(pInstArch).empty());
		}

		wld.set<InheritHealth>(prefabB) = {250};
		CHECK(read_hp_typed() == 250);
		CHECK(read_hp_any_iter() == 250);

		if (useCached) {
			auto& info = qAny.fetch();
			const auto refreshed = info.try_inherited_data_view(pInstArch);
			CHECK_FALSE(refreshed.empty());
			if (!refreshed.empty())
				CHECK(refreshed[1] == static_cast<const void*>(&wld.get<InheritHealth>(prefabB)));
		}

		// 2. Move prefabB to a new archetype and pump updates until del_empty_chunks() frees its old chunk.
		wld.add<Scale>(prefabB, {2.0f, 2.0f, 2.0f});
		GAIA_FOR(ecs::ChunkHeader::MAX_CHUNK_LIFESPAN + 2) {
			wld.update();
		}

		if (useCached) {
			auto& info = qAny.fetch();
			CHECK(info.try_inherited_data_view(pInstArch).empty());
		}

		wld.set<InheritHealth>(prefabB) = {300};
		CHECK(read_hp_typed() == 300);
		CHECK(read_hp_any_iter() == 300);

		if (useCached) {
			auto& info = qAny.fetch();
			const auto refreshed = info.try_inherited_data_view(pInstArch);
			CHECK_FALSE(refreshed.empty());
			if (!refreshed.empty())
				CHECK(refreshed[1] == static_cast<const void*>(&wld.get<InheritHealth>(prefabB)));
		}

		// 3. Swap prefabB's row inside its chunk via enable/disable with a sibling prefab in the same chunk.
		const auto prefabC = wld.prefab();
		wld.add<InheritHealth>(prefabC, {400});
		wld.add<Scale>(prefabC, {1.0f, 1.0f, 1.0f});

		wld.enable(prefabB, false);
		if (useCached) {
			auto& info = qAny.fetch();
			CHECK(info.try_inherited_data_view(pInstArch).empty());
		}
		wld.set<InheritHealth>(prefabB) = {350};
		CHECK(read_hp_typed() == 350);
		CHECK(read_hp_any_iter() == 350);

		if (useCached) {
			auto& info = qAny.fetch();
			const auto refreshed = info.try_inherited_data_view(pInstArch);
			CHECK_FALSE(refreshed.empty());
			if (!refreshed.empty())
				CHECK(refreshed[1] == static_cast<const void*>(&wld.get<InheritHealth>(prefabB)));
		}
	};

	SUBCASE("Cached") {
		run_case(true);
	}
	SUBCASE("Uncached") {
		run_case(false);
	}
}

TEST_CASE("Query - shared cache deduplicates reordered group_dep and terms") {
	TestWorld twld;

	const auto r0 = wld.add();
	const auto r1 = wld.add();
	const auto r2 = wld.add();

	auto q0 = wld.query()
								.scope(ecs::QueryCacheScope::Shared)
								.all<Position>()
								.all<Scale>()
								.changed<Position>()
								.changed<Scale>()
								.group_dep(r0)
								.group_dep(r1);
	auto q1 = wld.query()
								.scope(ecs::QueryCacheScope::Shared)
								.all<Scale>()
								.all<Position>()
								.changed<Scale>()
								.changed<Position>()
								.group_dep(r1)
								.group_dep(r0);
	auto q2 = wld.query()
								.scope(ecs::QueryCacheScope::Shared)
								.all<Position>()
								.all<Scale>()
								.changed<Position>()
								.changed<Scale>()
								.group_dep(r0)
								.group_dep(r2);

	auto& info0 = q0.fetch();
	auto& info1 = q1.fetch();
	auto& info2 = q2.fetch();

	CHECK(&info0 == &info1);
	CHECK(&info0 != &info2);
	CHECK(info0.ctx().hashLookup == info1.ctx().hashLookup);
	CHECK(info0.ctx().data.group_deps_lookup_view().size() == 2);
	CHECK(info0.ctx().data.group_deps_lookup_view()[0] == info1.ctx().data.group_deps_lookup_view()[0]);
	CHECK(info0.ctx().data.group_deps_lookup_view()[1] == info1.ctx().data.group_deps_lookup_view()[1]);
}

TEST_CASE("QueryInfo - in-place result refresh preserves membership and derived payloads") {
	SUBCASE("Grouped directChunks refreshes when 1024+ archetype groups swap ids via Parent") {
		TestWorld twld;

		const auto groupRel = wld.add();
		const auto bucket1 = wld.add();
		const auto bucket2 = wld.add();
		CHECK(bucket1.id() < bucket2.id());
		const auto grpA = wld.add();
		const auto grpB = wld.add();
		wld.parent(grpA, bucket1);
		wld.parent(grpB, bucket2);

		cnt::sarr<ecs::Entity, 10> tags{};
		GAIA_FOR(10U) tags[i] = wld.add();

		constexpr uint32_t GroupArchCnt = 1024U;
		GAIA_FOR(GroupArchCnt) {
			const auto eA = wld.add();
			auto bA = wld.build(eA);
			bA.add<Position>().add(ecs::Pair(groupRel, grpA));
			GAIA_FOR_(10U, bit) {
				if ((i & (1U << bit)) != 0U)
					bA.add(tags[bit]);
			}
			bA.commit();
			wld.set<Position>(eA) = {1.0f, 0.0f, 0.0f};

			const auto eB = wld.add();
			auto bB = wld.build(eB);
			bB.add<Position>().add(ecs::Pair(groupRel, grpB));
			GAIA_FOR_(10U, bit) {
				if ((i & (1U << bit)) != 0U)
					bB.add(tags[bit]);
			}
			bB.commit();
			wld.set<Position>(eB) = {2.0f, 0.0f, 0.0f};
		}

		auto groupFn = [](const ecs::World& w, const ecs::Archetype& arch, ecs::Entity rel) -> ecs::GroupId {
			for (const auto id: arch.ids_view()) {
				if (id.pair() && id.id() == rel.id()) {
					const auto tgt = w.get(id.gen());
					const auto p = w.target(tgt, ecs::Parent);
					return p != ecs::EntityBad ? p.id() : 0U;
				}
			}
			return 0U;
		};

		auto q = wld.query().all<Position>().group_by(groupRel, groupFn).group_dep(ecs::Parent);
		uint32_t cnt = 0;
		float sum = 0.0f;
		q.group_id(bucket1.id()).each([&](const Position& p) {
			++cnt;
			sum += p.x;
		});
		CHECK(cnt == GroupArchCnt);
		CHECK(sum == doctest::Approx(1024.0f));

		const auto revBefore = q.fetch().result_cache_rev();
		const auto worldVerBefore = wld.world_version();

		// Swap group ids using non-fragmenting Parent so world_version and [idxFrom, idxTo) remain identical.
		wld.parent(grpA, bucket2);
		wld.parent(grpB, bucket1);
		CHECK(wld.world_version() == worldVerBefore);

		cnt = 0;
		sum = 0.0f;
		q.group_id(bucket1.id()).each([&](const Position& p) {
			++cnt;
			sum += p.x;
		});
		CHECK(cnt == GroupArchCnt);
		CHECK(sum == doctest::Approx(2048.0f));
		CHECK(q.fetch().result_cache_rev() == revBefore);

		cnt = 0;
		sum = 0.0f;
		q.group_id(bucket2.id()).each([&](const Position& p) {
			++cnt;
			sum += p.x;
		});
		CHECK(cnt == GroupArchCnt);
		CHECK(sum == doctest::Approx(1024.0f));
	}

	SUBCASE("Result invalidation combines cleanly with new archetypes, removals, and match_one") {
		TestWorld twld;

		const auto tagA = wld.add();
		const auto root = wld.add();
		const auto nodeA = wld.add();
		const auto nodeB = wld.add();
		wld.add(nodeA, ecs::Pair(ecs::DependsOn, root));
		wld.add(nodeB, ecs::Pair(ecs::DependsOn, nodeA));
		// Pre-create the archetype Pair(DependsOn, nodeB) so rewiring nodeA later allocates no new archetype.
		const auto preArch = wld.add();
		wld.add(preArch, ecs::Pair(ecs::DependsOn, nodeB));

		const auto eRoot = wld.add();
		wld.add<Position>(eRoot, {1.0f, 0.0f, 0.0f});
		const auto eChild = wld.add();
		wld.build(eChild).add<Position>().add(ecs::Pair(ecs::DependsOn, nodeA)).commit();
		wld.set<Position>(eChild) = {2.0f, 0.0f, 0.0f};
		const auto eRem = wld.add();
		wld.build(eRem).add<Position>().add(tagA).commit();
		wld.set<Position>(eRem) = {3.0f, 0.0f, 0.0f};

		auto q = wld.query().all<Position>().depth_order(ecs::DependsOn);
		CHECK(q.count() == 3U);
		auto& info = q.fetch();
		const auto revInitial = info.result_cache_rev();

		// Pure result invalidation preserves resultCacheRevision when membership does not change.
		info.invalidate_result();
		CHECK(q.count() == 3U);
		CHECK(info.result_cache_rev() == revInitial);

		// Result invalidation combined with a new archetype created before refresh.
		info.invalidate_result();
		const auto eNew = wld.add();
		wld.build(eNew).add<Position>().add(ecs::Pair(ecs::DependsOn, nodeB)).commit();
		wld.set<Position>(eNew) = {4.0f, 0.0f, 0.0f};
		cnt::darr<ecs::Entity> order;
		q.each([&](ecs::Entity e) {
			order.push_back(e);
		});
		CHECK(order.size() == 4U);
		CHECK(order[2] == eChild);
		CHECK(order[3] == eNew);
		CHECK(info.result_cache_rev() != revInitial);

		// Result invalidation after a DependsOn rewire combined with match_one() running before the next match().
		// Rewiring nodeA -> nodeB flips eChild (depth 2) and eNew (depth 1) without creating any new archetype,
		// so match_one() calls refresh_result_cache() and the next match() early-out must sort groups.
		wld.del(nodeB, ecs::Pair(ecs::DependsOn, nodeA));
		wld.del(nodeA, ecs::Pair(ecs::DependsOn, root));
		wld.add(nodeA, ecs::Pair(ecs::DependsOn, nodeB));
		CHECK(q.match_one(info, *wld.fetch(eNew).pArchetype, ecs::EntitySpan{&eNew, 1}));
		order.clear();
		q.each([&](ecs::Entity e) {
			order.push_back(e);
		});
		CHECK(order.size() == 4U);
		CHECK(order[2] == eNew);
		CHECK(order[3] == eChild);

		// Result invalidation active before an expired archetype is removed.
		const auto revBeforeDel = info.result_cache_rev();
		CHECK(info.cache_archetype_view().size() == 4U);
		info.invalidate_result();
		wld.set_max_lifespan(eRem, 1);
		wld.del(eRem);
		twld.update();
		CHECK(info.cache_archetype_view().size() == 3U);
		order.clear();
		q.each([&](ecs::Entity e) {
			order.push_back(e);
		});
		CHECK(order.size() == 3U);
		CHECK(order[0] == eRoot);
		CHECK(order[1] == eNew);
		CHECK(order[2] == eChild);
		CHECK(info.result_cache_rev() != revBeforeDel);
	}

	SUBCASE("Regrouped Iter access keeps archetypeCompIndices aligned across different column layouts") {
		TestWorld twld;

		const auto groupRel = wld.add();
		const auto bucket1 = wld.add();
		const auto bucket2 = wld.add();
		const auto grpA = wld.add();
		const auto grpB = wld.add();
		wld.parent(grpA, bucket1);
		wld.parent(grpB, bucket2);

		// Place Position at different column indices in each archetype.
		const auto e0 = wld.add();
		wld.add<Position>(e0, {10.0f, 0.0f, 0.0f});
		wld.add(e0, ecs::Pair(groupRel, grpA));

		const auto e1 = wld.add();
		wld.add<Acceleration>(e1, {1.0f, 1.0f, 1.0f});
		wld.add<Position>(e1, {20.0f, 0.0f, 0.0f});
		wld.add(e1, ecs::Pair(groupRel, grpB));

		const auto e2 = wld.add();
		wld.add<Rotation>(e2, {0.0f, 0.0f, 0.0f, 1.0f});
		wld.add<Scale>(e2, {1.0f, 1.0f, 1.0f});
		wld.add<Position>(e2, {30.0f, 0.0f, 0.0f});
		wld.add(e2, ecs::Pair(groupRel, grpB));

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
		// Warm compIndices before swapping groups.
		q.group_id(bucket1.id()).each([&](ecs::Iter& it) {
			const auto pos = it.view<Position>();
			CHECK(pos.size() == 1U);
			CHECK(pos[0].x == doctest::Approx(10.0f));
		});

		wld.parent(grpA, bucket2);
		wld.parent(grpB, bucket1);

		float sumB1 = 0.0f;
		q.group_id(bucket1.id()).each([&](ecs::Iter& it) {
			const auto pos = it.view<Position>();
			GAIA_EACH(it) sumB1 += pos[i].x;
		});
		CHECK(sumB1 == doctest::Approx(50.0f));

		float sumB2 = 0.0f;
		q.group_id(bucket2.id()).each([&](ecs::Iter& it) {
			const auto pos = it.view<Position>();
			GAIA_EACH(it) sumB2 += pos[i].x;
		});
		CHECK(sumB2 == doctest::Approx(10.0f));
	}

	SUBCASE("group_by combined with sort_by stays ordered across result invalidation") {
		TestWorld twld;

		const auto groupRel = wld.add();
		const auto bucket1 = wld.add();
		const auto bucket2 = wld.add();
		const auto grpA = wld.add();
		const auto grpB = wld.add();
		wld.parent(grpA, bucket1);
		wld.parent(grpB, bucket2);

		const auto e0 = wld.add();
		wld.add<Position>(e0, {30.0f, 0.0f, 0.0f});
		wld.add(e0, ecs::Pair(groupRel, grpA));

		const auto e1 = wld.add();
		wld.add<Acceleration>(e1, {0.0f, 0.0f, 0.0f});
		wld.add<Position>(e1, {10.0f, 0.0f, 0.0f});
		wld.add(e1, ecs::Pair(groupRel, grpB));

		const auto e2 = wld.add();
		wld.add<Position>(e2, {20.0f, 0.0f, 0.0f});
		wld.add(e2, ecs::Pair(groupRel, grpB));

		auto groupFn = [](const ecs::World& w, const ecs::Archetype& arch, ecs::Entity rel) -> ecs::GroupId {
			for (const auto id: arch.ids_view()) {
				if (id.pair() && id.id() == rel.id()) {
					const auto p = w.target(w.get(id.gen()), ecs::Parent);
					return p != ecs::EntityBad ? p.id() : 0U;
				}
			}
			return 0U;
		};
		auto sortFn = [](const ecs::World&, const void* a, const void* b) -> int {
			const auto& pa = *static_cast<const Position*>(a);
			const auto& pb = *static_cast<const Position*>(b);
			if (pa.x < pb.x)
				return -1;
			if (pa.x > pb.x)
				return 1;
			return 0;
		};

		auto q = wld.query().all<Position>().group_by(groupRel, groupFn).group_dep(ecs::Parent).sort_by<Position>(sortFn);
		cnt::darr<float> xs;
		q.group_id(bucket1.id()).each([&](const Position& p) {
			xs.push_back(p.x);
		});
		CHECK(xs.size() == 1U);
		CHECK(xs[0] == doctest::Approx(30.0f));

		// Swap groups so ensure_group_data() reorders archetypes and must rebuild sort_by slices.
		wld.parent(grpA, bucket2);
		wld.parent(grpB, bucket1);
		xs.clear();
		q.group_id(bucket1.id()).each([&](const Position& p) {
			xs.push_back(p.x);
		});
		CHECK(xs.size() == 2U);
		CHECK(xs[0] == doctest::Approx(10.0f));
		CHECK(xs[1] == doctest::Approx(20.0f));

		xs.clear();
		q.group_id(bucket2.id()).each([&](const Position& p) {
			xs.push_back(p.x);
		});
		CHECK(xs.size() == 1U);
		CHECK(xs[0] == doctest::Approx(30.0f));
	}
}
