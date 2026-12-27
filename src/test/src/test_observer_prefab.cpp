#include "test_common.h"

#define TestWorld SparseTestWorld

#if GAIA_OBSERVERS_ENABLED

TEST_CASE("Observer - Is pair semantic inheritance") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto wolf = wld.add();

	int hits = 0;
	cnt::darr<ecs::Entity> observed;
	const auto observerIs = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.all(ecs::Pair(ecs::Is, animal))
															.on_each([&](ecs::Iter& it) {
																auto entities = it.view<ecs::Entity>();
																GAIA_EACH(it) {
																	++hits;
																	observed.push_back(entities[i]);
																}
															})
															.entity();
	(void)observerIs;

	wld.as(mammal, animal);
	CHECK(hits == 1);
	CHECK(observed.size() == 1);
	if (!observed.empty())
		CHECK(observed[0] == mammal);

	wld.as(wolf, mammal);
	auto& observerIsData = wld.observers().data(observerIs);
	auto& observerQueryInfo = observerIsData.query.fetch();
	const auto& wolfEc = wld.fetch(wolf);
	CHECK(observerIsData.query.matches_any(observerQueryInfo, *wolfEc.pArchetype, ecs::EntitySpan{&wolf, 1}));
	CHECK(hits == 2);
	CHECK(observed.size() == 2);
	if (observed.size() >= 2)
		CHECK(observed[1] == wolf);
}

TEST_CASE("Observer - direct Is pair with direct stored edges") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto wolf = wld.add();

	ecs::QueryTermOptions directOpts;
	directOpts.direct();

	int hits = 0;
	cnt::darr<ecs::Entity> observed;
	const auto observerIs = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.all(ecs::Pair(ecs::Is, animal), directOpts)
															.on_each([&](ecs::Iter& it) {
																auto entities = it.view<ecs::Entity>();
																GAIA_EACH(it) {
																	++hits;
																	observed.push_back(entities[i]);
																}
															})
															.entity();
	(void)observerIs;

	wld.as(mammal, animal);
	CHECK(hits == 1);
	CHECK(observed.size() == 1);
	if (!observed.empty())
		CHECK(observed[0] == mammal);

	wld.as(wolf, mammal);
	CHECK(hits == 1);
	CHECK(observed.size() == 1);
}

TEST_CASE("Observer - direct Is pair via QueryInput with direct stored edges") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto wolf = wld.add();

	ecs::QueryInput item{};
	item.op = ecs::QueryOpKind::All;
	item.access = ecs::QueryAccess::None;
	item.id = ecs::Pair(ecs::Is, animal);
	item.matchKind = ecs::QueryMatchKind::Direct;

	int hits = 0;
	cnt::darr<ecs::Entity> observed;
	const auto observerIs = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.add(item)
															.on_each([&](ecs::Iter& it) {
																auto entities = it.view<ecs::Entity>();
																GAIA_EACH(it) {
																	++hits;
																	observed.push_back(entities[i]);
																}
															})
															.entity();
	(void)observerIs;

	wld.as(mammal, animal);
	CHECK(hits == 1);
	CHECK(observed.size() == 1);
	if (!observed.empty())
		CHECK(observed[0] == mammal);

	wld.as(wolf, mammal);
	CHECK(hits == 1);
	CHECK(observed.size() == 1);
}

TEST_CASE("Observer - is sugar matches semantic and direct Is terms") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto wolf = wld.add();

	int semanticHits = 0;
	const auto obsSemantic = wld.observer()
															 .event(ecs::ObserverEvent::OnAdd)
															 .is(animal)
															 .on_each([&](ecs::Iter&) {
																 ++semanticHits;
															 })
															 .entity();

	int directHits = 0;
	const auto obsDirect = wld.observer()
														 .event(ecs::ObserverEvent::OnAdd)
														 .is(animal, ecs::QueryTermOptions{}.direct())
														 .on_each([&](ecs::Iter&) {
															 ++directHits;
														 })
														 .entity();

	wld.as(mammal, animal);
	CHECK(semanticHits == 1);
	CHECK(directHits == 1);

	wld.as(wolf, mammal);
	CHECK(semanticHits == 2);
	CHECK(directHits == 1);

	(void)obsSemantic;
	(void)obsDirect;
}

TEST_CASE("Observer - in sugar matches descendants but excludes the base entity") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto mammal = wld.add();
	const auto wolf = wld.add();

	int hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.in(animal)
														.on_each([&](ecs::Iter&) {
															++hits;
														})
														.entity();

	wld.as(mammal, animal);
	CHECK(hits == 1);

	wld.as(wolf, mammal);
	CHECK(hits == 2);

	(void)observer;
}

TEST_CASE("Observer - prefabs are excluded by default and can be matched explicitly") {
	TestWorld twld;

	uint32_t defaultHits = 0;
	const auto obsDefault = wld.observer()
															.event(ecs::ObserverEvent::OnAdd)
															.all<Position>()
															.on_each([&](ecs::Iter&) {
																++defaultHits;
															})
															.entity();

	uint32_t prefabHits = 0;
	const auto obsMatchPrefab = wld.observer()
																	.event(ecs::ObserverEvent::OnAdd)
																	.all<Position>()
																	.match_prefab()
																	.on_each([&](ecs::Iter&) {
																		++prefabHits;
																	})
																	.entity();

	const auto prefab = wld.prefab();
	const auto entity = wld.add();

	wld.add<Position>(prefab, {1, 0, 0});
	wld.add<Position>(entity, {2, 0, 0});

	CHECK(defaultHits == 1);
	CHECK(prefabHits == 2);

	(void)obsDefault;
	(void)obsMatchPrefab;
}

TEST_CASE("Observer - inherited prefab data matches on instantiate") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefab, {4, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															hits += it.size();
														})
														.entity();

	const auto instance = wld.instantiate(prefab);

	CHECK(hits == 1);
	CHECK(wld.has(instance, position));
	CHECK_FALSE(wld.has_direct(instance, position));

	(void)observer;
}

TEST_CASE("Observer - inherited Is data matches when derived entity is linked to a base") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto rabbit = wld.add();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(animal, {4, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															hits += it.size();
														})
														.entity();

	wld.as(rabbit, animal);

	CHECK(hits == 1);
	CHECK(wld.has(rabbit, position));
	CHECK_FALSE(wld.has_direct(rabbit, position));

	(void)observer;
}

TEST_CASE("Observer - inherited Is override and local ownership") {
	TestWorld twld;

	const auto animal = wld.add();
	const auto rabbit = wld.add();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(animal, {4, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.as(rabbit, animal);

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															hits += it.size();
														})
														.entity();

	CHECK(wld.override<Position>(rabbit));
	CHECK(hits == 1);

	(void)observer;
}

TEST_CASE("Observer - inherited prefab data matches on instantiate_n") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add<Position>(prefab, {4, 0, 0});
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															hits += it.size();
														})
														.entity();

	cnt::darray<ecs::Entity> instances;
	wld.instantiate_n(prefab, 5, [&](ecs::Entity instance) {
		instances.push_back(instance);
	});

	CHECK(hits == 5);
	CHECK(instances.size() == 5);
	for (const auto instance: instances) {
		CHECK(wld.has(instance, position));
		CHECK_FALSE(wld.has_direct(instance, position));
	}

	(void)observer;
}

TEST_CASE("Observer - prefab sync copied data matches existing instances") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	Position pos{};

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															auto posView = it.view<Position>();
															observed = entityView[0];
															pos = posView[0];
														})
														.entity();

	auto prefabBuilder = wld.build(prefab);
	prefabBuilder.add<Position>();
	prefabBuilder.commit();
	wld.set<Position>(prefab) = {7.0f, 8.0f, 9.0f};

	hits = 0;
	observed = ecs::EntityBad;
	pos = {};

	CHECK(wld.sync(prefab) == 1);
	CHECK(hits == 1);
	CHECK(observed == instance);
	CHECK(pos.x == doctest::Approx(7.0f));
	CHECK(pos.y == doctest::Approx(8.0f));
	CHECK(pos.z == doctest::Approx(9.0f));

	(void)observer;
}

TEST_CASE("Observer - prefab sync sparse copied data matches existing instances") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	PositionSparse pos{};

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<PositionSparse>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															auto posView = it.view_any<PositionSparse>();
															observed = entityView[0];
															pos = posView[0];
														})
														.entity();

	wld.add<PositionSparse>(prefab, {2.0f, 3.0f, 4.0f});

	hits = 0;
	observed = ecs::EntityBad;
	pos = {};

	CHECK(wld.sync(prefab) == 1);
	CHECK(hits == 1);
	CHECK(observed == instance);
	CHECK(pos.x == doctest::Approx(2.0f));
	CHECK(pos.y == doctest::Approx(3.0f));
	CHECK(pos.z == doctest::Approx(4.0f));

	(void)observer;
}

TEST_CASE("Observer - inherited prefab data matches on delete from prefab") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<Position>(prefab, {4.0f, 5.0f, 6.0f});
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	Position pos{};

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															auto posView = it.view_any<Position>(0);
															observed = entityView[0];
															pos = posView[0];
														})
														.entity();

	wld.del<Position>(prefab);

	CHECK(hits == 1);
	CHECK(observed == instance);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));
	CHECK_FALSE(wld.has<Position>(instance));
	CHECK(wld.sync(prefab) == 0);
	CHECK(hits == 1);

	(void)observer;
}

TEST_CASE("Observer - inherited sparse prefab data matches on delete from prefab") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto positionSparse = wld.add<PositionSparse>().entity;
	wld.add(positionSparse, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<PositionSparse>(prefab, {2.0f, 3.0f, 4.0f});
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	PositionSparse pos{};

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<PositionSparse>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															auto posView = it.view_any<PositionSparse>(0);
															observed = entityView[0];
															pos = posView[0];
														})
														.entity();

	wld.del<PositionSparse>(prefab);

	CHECK(hits == 1);
	CHECK(observed == instance);
	CHECK(pos.x == doctest::Approx(2.0f));
	CHECK(pos.y == doctest::Approx(3.0f));
	CHECK(pos.z == doctest::Approx(4.0f));
	CHECK_FALSE(wld.has<PositionSparse>(instance));
	CHECK(wld.sync(prefab) == 0);
	CHECK(hits == 1);

	(void)observer;
}

TEST_CASE("Observer - inherited prefab removal does not fire when another source still provides the term") {
	TestWorld twld;

	const auto root = wld.prefab();
	const auto branchA = wld.prefab();
	const auto branchB = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	wld.as(branchA, root);
	wld.as(branchB, root);
	wld.add<Position>(branchA, {1.0f, 2.0f, 3.0f});
	wld.add<Position>(branchB, {4.0f, 5.0f, 6.0f});

	const auto instance = wld.instantiate(branchA);
	wld.as(instance, branchB);

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<Position>()
														.on_each([&](ecs::Iter&) {
															++hits;
														})
														.entity();

	wld.del<Position>(branchA);

	CHECK(hits == 0);
	CHECK(wld.has<Position>(instance));
	const auto& pos = wld.get<Position>(instance);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));

	(void)observer;
}

TEST_CASE("Observer - inherited prefab removal enters no<T> query") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<Position>(prefab, {9.0f, 8.0f, 7.0f});
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.no<Position>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observed = entityView[0];
														})
														.entity();

	wld.del<Position>(prefab);

	CHECK(hits == 1);
	CHECK(observed == instance);
	CHECK_FALSE(wld.has<Position>(instance));

	(void)observer;
}

TEST_CASE("Observer - inherited prefab removal typed OnDel payload") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<Position>(prefab, {11.0f, 12.0f, 13.0f});
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	Position observedPos{};
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<const Position>()
														.on_each([&](const Position& pos) {
															++hits;
															observedPos = pos;
														})
														.entity();

	wld.del<Position>(prefab);

	CHECK(hits == 1);
	CHECK(observedPos.x == doctest::Approx(11.0f));
	CHECK(observedPos.y == doctest::Approx(12.0f));
	CHECK(observedPos.z == doctest::Approx(13.0f));
	CHECK_FALSE(wld.has<Position>(instance));

	(void)observer;
}

TEST_CASE("Observer - prefab sync spawned child matches Parent pair") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto rootInstance = wld.instantiate(rootPrefab);
	const auto childPrefab = wld.prefab();

	uint32_t hits = 0;
	ecs::Entity observedChild = ecs::EntityBad;

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all(ecs::Pair(ecs::Parent, rootInstance))
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observedChild = entityView[0];
														})
														.entity();

	auto childBuilder = wld.build(childPrefab);
	childBuilder.add(ecs::Pair(ecs::Parent, rootPrefab));
	childBuilder.commit();

	hits = 0;
	observedChild = ecs::EntityBad;

	CHECK(wld.sync(rootPrefab) == 1);
	CHECK(hits == 1);
	CHECK(observedChild != ecs::EntityBad);
	CHECK(wld.has_direct(observedChild, ecs::Pair(ecs::Parent, rootInstance)));
	CHECK(wld.has_direct(observedChild, ecs::Pair(ecs::Is, childPrefab)));

	(void)observer;
}

TEST_CASE("Observer - prefab sync spawned child matches ChildOf pair") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto rootInstance = wld.instantiate(rootPrefab);
	const auto childPrefab = wld.prefab();

	uint32_t hits = 0;
	ecs::Entity observedChild = ecs::EntityBad;

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all(ecs::Pair(ecs::ChildOf, rootInstance))
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observedChild = entityView[0];
														})
														.entity();

	wld.child(childPrefab, rootPrefab);

	hits = 0;
	observedChild = ecs::EntityBad;

	CHECK(wld.sync(rootPrefab) == 1);
	CHECK(hits == 1);
	CHECK(observedChild != ecs::EntityBad);
	CHECK(wld.has_direct(observedChild, ecs::Pair(ecs::ChildOf, rootInstance)));
	CHECK(wld.has_direct(observedChild, ecs::Pair(ecs::Is, childPrefab)));

	(void)observer;
}

TEST_CASE("Observer - instantiate_n parented ChildOf prefab subtree emits hierarchy pairs") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.child(leafPrefab, childPrefab);
	wld.add<Position>(rootPrefab, {1.0f, 0.0f, 0.0f});
	wld.add<Position>(childPrefab, {2.0f, 0.0f, 0.0f});
	wld.add<Position>(leafPrefab, {3.0f, 0.0f, 0.0f});

	uint32_t rootPairHits = 0;
	uint32_t childOfPairHits = 0;
	cnt::darr<ecs::Entity> roots;
	cnt::darr<ecs::Entity> childOfEntities;

	const auto rootObserver = wld.observer()
																.event(ecs::ObserverEvent::OnAdd)
																.all(ecs::Pair(ecs::Parent, scene))
																.on_each([&](ecs::Iter& it) {
																	rootPairHits += it.size();
																	auto entityView = it.view<ecs::Entity>();
																	GAIA_EACH(it) {
																		roots.push_back(entityView[i]);
																	}
																})
																.entity();
	const auto childOfObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnAdd)
																	 .all(ecs::Pair(ecs::ChildOf, ecs::All))
																	 .on_each([&](ecs::Iter& it) {
																		 childOfPairHits += it.size();
																		 auto entityView = it.view<ecs::Entity>();
																		 GAIA_EACH(it) {
																			 childOfEntities.push_back(entityView[i]);
																		 }
																	 })
																	 .entity();
	(void)rootObserver;
	(void)childOfObserver;

	wld.instantiate_n(rootPrefab, scene, 3, [&](ecs::Entity root) {
		CHECK(wld.has(root, ecs::Pair(ecs::Parent, scene)));
	});

	CHECK(rootPairHits == 3);
	CHECK(roots.size() == 3);
	CHECK(childOfPairHits == 6);
	CHECK(childOfEntities.size() == 6);

	for (const auto root: roots) {
		const auto child = wld.find_prefab_instance(root, childPrefab);
		const auto leaf = wld.find_prefab_instance(root, leafPrefab);
		CHECK(child != ecs::EntityBad);
		CHECK(leaf != ecs::EntityBad);
		if (child == ecs::EntityBad || leaf == ecs::EntityBad)
			continue;

		CHECK(wld.has(child, ecs::Pair(ecs::ChildOf, root)));
		CHECK(wld.has(leaf, ecs::Pair(ecs::ChildOf, child)));

		bool observedChild = false;
		bool observedLeaf = false;
		for (const auto observed: childOfEntities) {
			observedChild |= observed == child;
			observedLeaf |= observed == leaf;
		}
		CHECK(observedChild);
		CHECK(observedLeaf);
	}
}

TEST_CASE("Observer - deleting parented ChildOf prefab subtree emits hierarchy pair removal") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	const auto leafPrefab = wld.prefab();

	wld.child(childPrefab, rootPrefab);
	wld.child(leafPrefab, childPrefab);
	wld.add<Position>(rootPrefab, {1.0f, 0.0f, 0.0f});
	wld.add<Position>(childPrefab, {2.0f, 0.0f, 0.0f});
	wld.add<Position>(leafPrefab, {3.0f, 0.0f, 0.0f});

	cnt::darr<ecs::Entity> roots;
	cnt::darr<ecs::Entity> children;
	cnt::darr<ecs::Entity> leaves;
	wld.instantiate_n(rootPrefab, scene, 2, [&](ecs::Entity root) {
		const auto child = wld.find_prefab_instance(root, childPrefab);
		const auto leaf = wld.find_prefab_instance(root, leafPrefab);
		CHECK(child != ecs::EntityBad);
		CHECK(leaf != ecs::EntityBad);
		if (child == ecs::EntityBad || leaf == ecs::EntityBad)
			return;

		roots.push_back(root);
		children.push_back(child);
		leaves.push_back(leaf);
	});

	CHECK(roots.size() == 2);
	CHECK(children.size() == 2);
	CHECK(leaves.size() == 2);

	uint32_t rootPairDelHits = 0;
	uint32_t childOfPairDelHits = 0;
	cnt::darr<ecs::Entity> removedRoots;
	cnt::darr<ecs::Entity> removedChildOfEntities;

	const auto rootObserver = wld.observer()
																.event(ecs::ObserverEvent::OnDel)
																.all(ecs::Pair(ecs::Parent, scene))
																.on_each([&](ecs::Iter& it) {
																	rootPairDelHits += it.size();
																	auto entityView = it.view<ecs::Entity>();
																	GAIA_EACH(it) {
																		removedRoots.push_back(entityView[i]);
																	}
																})
																.entity();
	const auto childOfObserver = wld.observer()
																	 .event(ecs::ObserverEvent::OnDel)
																	 .all(ecs::Pair(ecs::ChildOf, ecs::All))
																	 .on_each([&](ecs::Iter& it) {
																		 childOfPairDelHits += it.size();
																		 auto entityView = it.view<ecs::Entity>();
																		 GAIA_EACH(it) {
																			 removedChildOfEntities.push_back(entityView[i]);
																		 }
																	 })
																	 .entity();
	(void)rootObserver;
	(void)childOfObserver;

	for (const auto root: roots)
		wld.del(root);

	CHECK(rootPairDelHits == 2);
	CHECK(removedRoots.size() == 2);
	CHECK(childOfPairDelHits == 4);
	CHECK(removedChildOfEntities.size() == 4);

	for (const auto root: roots) {
		bool observedRoot = false;
		for (const auto removedRoot: removedRoots)
			observedRoot |= removedRoot == root;
		CHECK(observedRoot);
	}

	for (uint32_t i = 0; i < children.size(); ++i) {
		bool observedChild = false;
		bool observedLeaf = false;
		for (const auto removed: removedChildOfEntities) {
			observedChild |= removed == children[i];
			observedLeaf |= removed == leaves[i];
		}
		CHECK(observedChild);
		CHECK(observedLeaf);
	}
}

TEST_CASE("Observer - prefab sync child removal emits no OnDel") {
	TestWorld twld;

	const auto rootPrefab = wld.prefab();
	const auto childPrefab = wld.prefab();
	wld.parent(childPrefab, rootPrefab);
	const auto rootInstance = wld.instantiate(rootPrefab);

	ecs::Entity childInstance = ecs::EntityBad;
	wld.sources(ecs::Parent, rootInstance, [&](ecs::Entity child) {
		if (wld.has_direct(child, ecs::Pair(ecs::Is, childPrefab)))
			childInstance = child;
	});

	CHECK(childInstance != ecs::EntityBad);
	if (childInstance == ecs::EntityBad)
		return;

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all(ecs::Pair(ecs::Parent, rootInstance))
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observed = entityView[0];
														})
														.entity();

	wld.del(childPrefab, ecs::Pair(ecs::Parent, rootPrefab));
	CHECK(wld.sync(rootPrefab) == 0);

	CHECK(hits == 0);
	CHECK(observed == ecs::EntityBad);
	CHECK(wld.has_direct(childInstance, ecs::Pair(ecs::Parent, rootInstance)));

	(void)observer;
}

TEST_CASE("Observer - prefab sync removed copied override emits no OnDel") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {4.0f, 5.0f, 6.0f});
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observed = entityView[0];
														})
														.entity();

	wld.del<Position>(prefab);
	CHECK(wld.sync(prefab) == 0);

	CHECK(hits == 0);
	CHECK(observed == ecs::EntityBad);
	CHECK(wld.has<Position>(instance));
	const auto& pos = wld.get<Position>(instance);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));

	(void)observer;
}

TEST_CASE("Observer - prefab sync removed sparse copied override emits no OnDel") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	wld.add<PositionSparse>(prefab, {4.0f, 5.0f, 6.0f});
	const auto instance = wld.instantiate(prefab);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<PositionSparse>()
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observed = entityView[0];
														})
														.entity();

	wld.del<PositionSparse>(prefab);
	CHECK(wld.sync(prefab) == 0);

	CHECK(hits == 0);
	CHECK(observed == ecs::EntityBad);
	CHECK(wld.has<PositionSparse>(instance));
	const auto& pos = wld.get<PositionSparse>(instance);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));

	(void)observer;
}

TEST_CASE("Observer - del runtime sparse id payload") {
	TestWorld twld;

	const auto sparseId = wld.add<PositionSparse>().entity;

	uint32_t hits = 0;
	ecs::Entity observedEntity = ecs::EntityBad;
	PositionSparse pos{};

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all(sparseId)
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															auto posView = it.view_any<PositionSparse>(0);
															observedEntity = entityView[0];
															pos = posView[0];
														})
														.entity();

	const auto e = wld.add();
	wld.add<PositionSparse>(e, {21.0f, 22.0f, 23.0f});

	hits = 0;
	observedEntity = ecs::EntityBad;
	pos = {};

	wld.del(e, sparseId);

	CHECK(hits == 1);
	CHECK(observedEntity == e);
	CHECK(pos.x == doctest::Approx(21.0f));
	CHECK(pos.y == doctest::Approx(22.0f));
	CHECK(pos.z == doctest::Approx(23.0f));

	(void)observer;
}

TEST_CASE("Observer - prefab sparse override data matches on instantiate") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	wld.add<PositionSparse>(prefab, {4, 0, 0});

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<PositionSparse>()
														.on_each([&](ecs::Iter& it) {
															hits += it.size();
														})
														.entity();

	const auto instance = wld.instantiate(prefab);

	CHECK(hits == 1);
	CHECK(wld.has<PositionSparse>(instance));
	(void)observer;
}

TEST_CASE("Observer - prefab sparse override data matches on instantiate_n") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	wld.add<PositionSparse>(prefab, {4, 0, 0});

	uint32_t hits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnAdd)
														.all<PositionSparse>()
														.on_each([&](ecs::Iter& it) {
															hits += it.size();
														})
														.entity();

	cnt::darray<ecs::Entity> instances;
	wld.instantiate_n(prefab, 5, [&](ecs::Entity instance) {
		instances.push_back(instance);
	});

	CHECK(hits == 5);
	CHECK(instances.size() == 5);
	for (const auto instance: instances)
		CHECK(wld.has<PositionSparse>(instance));

	(void)observer;
}

TEST_CASE("Observer - add(QueryInput) registration and fast path") {
	TestWorld twld;

	const auto positionTerm = wld.add<Position>().entity;

	ecs::QueryInput simpleItem{};
	simpleItem.op = ecs::QueryOpKind::All;
	simpleItem.access = ecs::QueryAccess::Read;
	simpleItem.id = positionTerm;

	uint32_t hits = 0;
	const auto observerSimple = wld.observer()
																	.event(ecs::ObserverEvent::OnAdd)
																	.add(simpleItem)
																	.on_each([&hits](ecs::Iter&) {
																		++hits;
																	})
																	.entity();

	const auto& dataSimple = wld.observers().data(observerSimple);
	CHECK(dataSimple.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);

	const auto e = wld.add();
	wld.add<Position>(e, {});
	CHECK(hits == 1);

	ecs::QueryInput srcItem{};
	srcItem.op = ecs::QueryOpKind::All;
	srcItem.access = ecs::QueryAccess::Read;
	srcItem.id = positionTerm;
	srcItem.entSrc = wld.add();

	const auto observerSrc =
			wld.observer().event(ecs::ObserverEvent::OnAdd).add(srcItem).on_each([](ecs::Iter&) {}).entity();

	const auto& dataSrc = wld.observers().data(observerSrc);
	CHECK(dataSrc.plan.fastPath == ecs::ObserverPlan::FastPath::Disabled);
}

TEST_CASE("Observer - single negative fast path runtime") {
	TestWorld twld;

	uint32_t onAddHits = 0;
	uint32_t onDelHits = 0;
	uint32_t lateOnDelHits = 0;

	const auto observerOnAddNoPos = wld.observer()
																			.event(ecs::ObserverEvent::OnAdd)
																			.no<Position>()
																			.on_each([&onAddHits](ecs::Iter&) {
																				++onAddHits;
																			})
																			.entity();
	const auto observerOnDelNoPos = wld.observer()
																			.event(ecs::ObserverEvent::OnDel)
																			.no<Position>()
																			.on_each([&onDelHits](ecs::Iter&) {
																				++onDelHits;
																			})
																			.entity();
	const auto observerOnDelNoAcc = wld.observer()
																			.no<Acceleration>()
																			.event(ecs::ObserverEvent::OnDel)
																			.on_each([&lateOnDelHits](ecs::Iter&) {
																				++lateOnDelHits;
																			})
																			.entity();

	const auto& dataOnAddNoPos = wld.observers().data(observerOnAddNoPos);
	const auto& dataOnDelNoPos = wld.observers().data(observerOnDelNoPos);
	CHECK(dataOnAddNoPos.plan.fastPath == ecs::ObserverPlan::FastPath::SingleNegativeTerm);
	CHECK(dataOnDelNoPos.plan.fastPath == ecs::ObserverPlan::FastPath::SingleNegativeTerm);
	CHECK(wld.observers().data(observerOnDelNoAcc).plan.fastPath == ecs::ObserverPlan::FastPath::SingleNegativeTerm);

	const auto e = wld.add();
	wld.add<Position>(e, {});
	CHECK(onAddHits == 0);
	CHECK(onDelHits == 1);

	wld.del<Position>(e);
	CHECK(onAddHits == 1);
	CHECK(onDelHits == 1);

	wld.add<Acceleration>(e, {});
	CHECK(lateOnDelHits == 1);
}

TEST_CASE("Observer - single positive OnDel fast path runtime") {
	TestWorld twld;

	uint32_t onDelHits = 0;
	ecs::Entity observed = ecs::EntityBad;

	const auto observerOnDelPos = wld.observer()
																		.event(ecs::ObserverEvent::OnDel)
																		.all<Position>()
																		.on_each([&](ecs::Iter& it) {
																			++onDelHits;
																			auto entityView = it.view<ecs::Entity>();
																			observed = entityView[0];
																		})
																		.entity();

	const auto& dataOnDelPos = wld.observers().data(observerOnDelPos);
	CHECK(dataOnDelPos.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);

	const auto e = wld.add();
	wld.add<Position>(e, {});
	onDelHits = 0;
	observed = ecs::EntityBad;

	wld.del<Position>(e);
	CHECK(onDelHits == 1);
	CHECK(observed == e);
}

TEST_CASE("Observer - fixed pair OnDel fast path runtime") {
	TestWorld twld;

	const auto relation = wld.add();
	const auto target = wld.add();
	const auto pair = ecs::Pair(relation, target);

	uint32_t hits = 0;
	ecs::Entity observed = ecs::EntityBad;

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all(pair)
														.on_each([&](ecs::Iter& it) {
															++hits;
															auto entityView = it.view<ecs::Entity>();
															observed = entityView[0];
														})
														.entity();

	const auto& data = wld.observers().data(observer);
	CHECK(data.plan.fastPath == ecs::ObserverPlan::FastPath::SinglePositiveTerm);

	const auto e = wld.add();
	wld.add(e, pair);
	hits = 0;
	observed = ecs::EntityBad;

	wld.del(e, pair);
	CHECK(hits == 1);
	CHECK(observed == e);

	(void)observer;
}

TEST_CASE("Observer - deleting prefab entity leaves instances and emits no standalone inherited OnDel") {
	TestWorld twld;

	const auto prefab = wld.prefab();
	const auto position = wld.add<Position>().entity;
	wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
	wld.add<Position>(prefab, {31.0f, 32.0f, 33.0f});

	const auto a = wld.instantiate(prefab);
	const auto b = wld.instantiate(prefab);

	uint32_t hits = 0;
	cnt::darray<ecs::Entity> observed;
	observed.reserve(2);

	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnDel)
														.all<Position>()
														.on_each([&](ecs::Iter& it) {
															auto entityView = it.view<ecs::Entity>();
															GAIA_EACH(it) {
																++hits;
																observed.push_back(entityView[i]);
															}
														})
														.entity();

	wld.del(prefab);
	wld.update();

	CHECK(hits == 0);
	CHECK(observed.empty());
	CHECK_FALSE(wld.valid(prefab));
	CHECK(wld.valid(a));
	CHECK(wld.valid(b));

	(void)observer;
}

namespace {
	struct DelOrderInheritArmor {
		int value = 0;
	};

	struct DelOrderDfSparse {
		int value = 0;
	};

	struct DelOrderCtSparse {
		GAIA_STORAGE(Sparse);
		int value = 0;
	};

	struct DelOrderCtSparseRead {
		GAIA_STORAGE(Sparse);
		int value = 0;
	};

	struct DelOrderRealDf {
		GAIA_STORAGE(DontFragment);
		int value = 0;
	};
} // namespace

TEST_CASE("Observer - deleting entity fires monitor and filtered OnDel for Is, inherited, and DontFragment sparse") {
	SUBCASE("Deleting child inheriting component fires monitor and filtered OnDel observers") {
		TestWorld twld;

		const auto armorId = wld.add<DelOrderInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto base = wld.prefab();
		wld.add<DelOrderInheritArmor>(base, {42});

		const auto child = wld.add();
		wld.add<Position>(child, {1.0f, 2.0f, 3.0f});
		wld.as(child, base);

		const auto sibling = wld.add();
		wld.add<Position>(sibling, {4.0f, 5.0f, 6.0f});
		wld.as(sibling, base);

		uint32_t leftArmor = 0;
		ecs::Entity leftArmorEnt = ecs::EntityBad;
		wld.observer().monitor().all<DelOrderInheritArmor>().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnDel) {
				++leftArmor;
				leftArmorEnt = it.view<ecs::Entity>()[0];
			}
		});

		uint32_t leftIs = 0;
		ecs::Entity leftIsEnt = ecs::EntityBad;
		wld.observer().monitor().is(base).on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnDel) {
				++leftIs;
				leftIsEnt = it.view<ecs::Entity>()[0];
			}
		});

		uint32_t filteredIsDel = 0;
		wld.observer().event(ecs::ObserverEvent::OnDel).is(base).all<Position>().on_each([&](ecs::Iter& it) {
			CHECK(it.view<ecs::Entity>()[0] == child);
			++filteredIsDel;
		});

		uint32_t filteredArmorDel = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnDel)
				.all<DelOrderInheritArmor>()
				.all<Position>()
				.on_each([&](ecs::Iter& it) {
					CHECK(it.view<ecs::Entity>()[0] == child);
					++filteredArmorDel;
				});

		wld.del(child);
		CHECK(leftArmor == 1);
		CHECK(leftArmorEnt == child);
		CHECK(leftIs == 1);
		CHECK(leftIsEnt == child);
		CHECK(filteredIsDel == 1);
		CHECK(filteredArmorDel == 1);
	}

	SUBCASE("Deleting entity with DontFragment sparse component fires monitor OnDel after sparse cleanup") {
		TestWorld twld;

		const auto dfId = wld.add<DelOrderDfSparse>().entity;
		wld.add(dfId, ecs::DontFragment);

		const auto e0 = wld.add();
		wld.add<Position>(e0, {1.0f, 0.0f, 0.0f});
		wld.add<DelOrderDfSparse>(e0, {11});

		const auto e1 = wld.add();
		wld.add<Position>(e1, {2.0f, 0.0f, 0.0f});
		wld.add<DelOrderDfSparse>(e1, {22});

		uint32_t leftDf = 0;
		ecs::Entity leftDfEnt = ecs::EntityBad;
		wld.observer().monitor().all<DelOrderDfSparse>().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnDel) {
				++leftDf;
				leftDfEnt = it.view<ecs::Entity>()[0];
			}
		});

		wld.del(e0);
		CHECK(leftDf == 1);
		CHECK(leftDfEnt == e0);

		wld.del(e1);
		CHECK(leftDf == 2);
		CHECK(leftDfEnt == e1);
	}

	SUBCASE("Read-only entity-backed views honor single-entity override and active snapshots") {
		TestWorld twld;

		const auto dfId = wld.add<DelOrderDfSparse>().entity;
		wld.add(dfId, ecs::DontFragment);
		const auto armorId = wld.add<DelOrderInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto base0 = wld.prefab();
		wld.add<DelOrderInheritArmor>(base0, {100});
		const auto base1 = wld.prefab();
		wld.add<DelOrderInheritArmor>(base1, {200});

		const auto e0 = wld.add();
		wld.add<Position>(e0, {1.0f, 0.0f, 0.0f});
		wld.add<DelOrderDfSparse>(e0, {11});
		wld.add<DelOrderCtSparse>(e0, {101});
		wld.add<DelOrderCtSparseRead>(e0, {111});
		wld.as(e0, base0);

		const auto e1 = wld.add();
		wld.add<Position>(e1, {2.0f, 0.0f, 0.0f});
		wld.add<DelOrderDfSparse>(e1, {22});
		wld.add<DelOrderCtSparse>(e1, {202});
		wld.add<DelOrderCtSparseRead>(e1, {222});
		wld.as(e1, base0);

		// First check unlocked each_walk iteration after an active entity snapshot and row relocation
		uint32_t queryHits = 0;
		auto q = wld.query().all<Position>().all<DelOrderCtSparseRead>();
		q.each_walk(
				[&](ecs::Iter& it) {
					++queryHits;
					auto mutSparse = it.view_any_mut<DelOrderCtSparse>();
					CHECK(it.size() == 2U);
					const auto firstEnt = it.view<ecs::Entity>()[0];
					const auto secondEnt = it.view<ecs::Entity>()[1];
					CHECK(firstEnt == e0);
					CHECK(secondEnt == e1);
					// Relocate e0 out of this chunk while e1 swaps into row 0
					wld.add<Acceleration>(e0, {9.0f, 9.0f, 9.0f});
					wld.del(e0, ecs::Pair(ecs::Is, base0));
					wld.as(e0, base1);
					mutSparse[0].value += 1;

					const auto sparseByType = it.view_any<DelOrderCtSparseRead>();
					const auto sparseByIdx = it.view_any<DelOrderCtSparseRead>(1U);
					const auto rawDf = it.view_raw_any(dfId);
					const auto armorView = it.view_any<DelOrderInheritArmor>();

					CHECK(sparseByType[0].value == 111);
					CHECK(sparseByType[1].value == 222);
					CHECK(sparseByIdx[0].value == 111);
					CHECK(sparseByIdx[1].value == 222);
					CHECK(rawDf[0].valid());
					CHECK(((const DelOrderDfSparse*)rawDf[0].data)->value == 11);
					CHECK(((const DelOrderDfSparse*)rawDf[1].data)->value == 22);
					CHECK(armorView[0].value == 200);
					CHECK(armorView[1].value == 100);
				},
				ecs::ChildOf);
		CHECK(queryHits == 1U);

		// Also verify mapped inherited query term skips stale m_inheritedData after unlocked snapshot + re-base
		wld.del(e0, ecs::Pair(ecs::Is, base1));
		wld.as(e0, base0);
		wld.del<Acceleration>(e0);
		uint32_t mappedArmorHits = 0;
		auto qMapped =
				wld.query().all<Position>().all<DelOrderCtSparseRead>().all<DelOrderInheritArmor>().changed<Position>();
		qMapped.each_walk(
				[&](ecs::Iter& it) {
					CHECK_FALSE(it.inherited_data().empty());
					auto mutSparse = it.view_any_mut<DelOrderCtSparse>();
					const auto ent = it.view<ecs::Entity>()[0];
					if (ent == e0) {
						++mappedArmorHits;
						wld.del(e0, ecs::Pair(ecs::Is, base0));
						wld.as(e0, base1);
						mutSparse[0].value += 1;
						const auto armorView = it.view_any<DelOrderInheritArmor>();
						const auto armorByIdx = it.view_any<DelOrderInheritArmor>(2U);
						CHECK(armorView[0].value == 200);
						CHECK(armorByIdx[0].value == 200);

						// Even if a nested locked query runs after the unlocked snapshot diverged,
						// the outer iterator must still bypass stale archetype-wide inherited caches.
						auto qNested = wld.query().all<Position>();
						bool checkedNested = false;
						qNested.each([&](ecs::Entity) {
							if (checkedNested)
								return;
							checkedNested = true;
							CHECK(wld.locked());
							CHECK(it.view_any<DelOrderInheritArmor>()[0].value == 200);
							CHECK(it.view_any<DelOrderInheritArmor>(2U)[0].value == 200);
						});
						CHECK(checkedNested);
					}
				},
				ecs::ChildOf);
		CHECK(mappedArmorHits == 1U);

		// Now check monitor OnDel single-entity override after d0 is swapped out of its chunk by d1
		const auto posId = wld.add<Position>().entity;
		const auto realDfId = wld.add<DelOrderRealDf>().entity;
		const auto d0 = wld.add();
		wld.add<Position>(d0, {1.0f, 0.0f, 0.0f});
		wld.add<DelOrderDfSparse>(d0, {31});
		wld.add<DelOrderRealDf>(d0, {310});
		const auto d1 = wld.add();
		wld.add<Position>(d1, {2.0f, 0.0f, 0.0f});
		wld.add<DelOrderDfSparse>(d1, {42});
		wld.add<DelOrderRealDf>(d1, {420});

		uint32_t delHits = 0;
		wld.observer().monitor().all<DelOrderRealDf>().on_each([&](ecs::Iter& it) {
			if (it.event() != ecs::ObserverEvent::OnDel)
				return;
			++delHits;
			CHECK(it.view<ecs::Entity>()[0] == d0);
			const auto rawDf = it.view_raw_any(realDfId);
			CHECK_FALSE(rawDf.empty());
			CHECK(rawDf.size() == 1U);
			CHECK_FALSE(rawDf[0].valid());
			const auto rawPos = it.view_raw_any(posId);
			CHECK_FALSE(rawPos.empty());
			CHECK(rawPos.size() == 1U);
			CHECK_FALSE(rawPos[0].valid());
		});

		wld.del(d0);
		CHECK(delHits == 1U);
	}
}

TEST_CASE("Observer - DiffDispatcher handles inherited components, transitive Is, fluent monitor order, and MatchPrefab") {
	SUBCASE("Monitor on inherited component tracks Is link/unlink and ancestor component add/del") {
		TestWorld twld;

		const auto armorId = wld.add<DelOrderInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto base = wld.prefab();
		wld.add<DelOrderInheritArmor>(base, {50});

		uint32_t addedBefore = 0;
		uint32_t removedBefore = 0;
		wld.observer().monitor().all<DelOrderInheritArmor>().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnAdd)
				addedBefore += it.size();
			else if (it.event() == ecs::ObserverEvent::OnDel)
				removedBefore += it.size();
		});

		uint32_t addedAfter = 0;
		uint32_t removedAfter = 0;
		wld.observer().all<DelOrderInheritArmor>().monitor().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnAdd)
				addedAfter += it.size();
			else if (it.event() == ecs::ObserverEvent::OnDel)
				removedAfter += it.size();
		});

		const auto child = wld.add();
		wld.as(child, base);
		CHECK(addedBefore == 1);
		CHECK(addedAfter == 1);
		CHECK(removedBefore == 0);
		CHECK(removedAfter == 0);

		wld.del(child, ecs::Pair(ecs::Is, base));
		CHECK(removedBefore == 1);
		CHECK(removedAfter == 1);

		// Ancestor mutation propagates to existing inheriting descendant.
		const auto base2 = wld.prefab();
		const auto child2 = wld.add();
		wld.as(child2, base2);
		CHECK(addedBefore == 1);
		CHECK(addedAfter == 1);

		wld.add<DelOrderInheritArmor>(base2, {75});
		CHECK(addedBefore == 2);
		CHECK(addedAfter == 2);

		wld.del<DelOrderInheritArmor>(base2);
		CHECK(removedBefore == 2);
		CHECK(removedAfter == 2);
	}

	SUBCASE("Transitive is(grandBase) monitor works in both fluent orders") {
		TestWorld twld;

		const auto grandBase = wld.prefab();
		const auto mid = wld.prefab();

		uint32_t addOrderA = 0;
		uint32_t delOrderA = 0;
		wld.observer().monitor().is(grandBase).on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnAdd)
				addOrderA += it.size();
			else if (it.event() == ecs::ObserverEvent::OnDel)
				delOrderA += it.size();
		});

		uint32_t addOrderB = 0;
		uint32_t delOrderB = 0;
		wld.observer().is(grandBase).monitor().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnAdd)
				addOrderB += it.size();
			else if (it.event() == ecs::ObserverEvent::OnDel)
				delOrderB += it.size();
		});

		const auto child = wld.add();
		wld.as(child, mid);
		CHECK(addOrderA == 0);
		CHECK(addOrderB == 0);

		// Linking mid -> grandBase transitively brings child into is(grandBase).
		wld.as(mid, grandBase);
		CHECK(addOrderA == 1);
		CHECK(addOrderB == 1);

		// Linking a second child directly to mid also brings it into is(grandBase).
		const auto child2 = wld.add();
		wld.as(child2, mid);
		CHECK(addOrderA == 2);
		CHECK(addOrderB == 2);

		// Unlinking mid -> grandBase removes both child and child2 from is(grandBase).
		wld.del(mid, ecs::Pair(ecs::Is, grandBase));
		CHECK(delOrderA == 2);
		CHECK(delOrderB == 2);
	}

	SUBCASE("Sibling MatchPrefab and non-prefab monitors do not share match cache") {
		TestWorld twld;

		uint32_t nonPrefabCnt = 0;
		uint32_t prefabCnt = 0;

		wld.observer().monitor().all<Position>().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnAdd)
				nonPrefabCnt += it.size();
		});

		wld.observer().match_prefab().monitor().all<Position>().on_each([&](ecs::Iter& it) {
			if (it.event() == ecs::ObserverEvent::OnAdd)
				prefabCnt += it.size();
		});

		const auto prefab = wld.prefab();
		wld.add<Position>(prefab, {1.0f, 2.0f, 3.0f});
		CHECK(nonPrefabCnt == 0);
		CHECK(prefabCnt == 1);

		const auto regular = wld.add();
		wld.add<Position>(regular, {4.0f, 5.0f, 6.0f});
		CHECK(nonPrefabCnt == 1);
		CHECK(prefabCnt == 2);
	}
}

namespace {
	struct DirectObsInhBase {
		GAIA_INHERITABLE();
		int armor = 0;
	};

	struct DirectObsInhDerived {
		int armor = 0;
		int bonus = 0;
	};
} // namespace

TEST_CASE("Observer - DirectDispatcher prevents duplicate/spurious inherited and diamond Is events and covers sparse/derived bases") {
	SUBCASE("Direct override suppresses spurious OnAdd and OnDel on Is link/unlink") {
		TestWorld twld;

		const auto armorId = wld.add<DelOrderInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto base = wld.prefab();
		wld.add<DelOrderInheritArmor>(base, {10});

		const auto e = wld.add();
		wld.add<DelOrderInheritArmor>(e, {99});

		uint32_t adds = 0;
		uint32_t dels = 0;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<DelOrderInheritArmor>().on_each([&](ecs::Iter& it) {
			adds += it.size();
		});
		wld.observer().event(ecs::ObserverEvent::OnDel).all<DelOrderInheritArmor>().on_each([&](ecs::Iter& it) {
			dels += it.size();
		});

		wld.as(e, base);
		CHECK(adds == 0);
		CHECK(dels == 0);

		wld.del(e, ecs::Pair(ecs::Is, base));
		CHECK(adds == 0);
		CHECK(dels == 0);
	}

	SUBCASE("Diamond Is addition and removal fire OnAdd and OnDel exactly once") {
		TestWorld twld;

		const auto armorId = wld.add<DelOrderInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto grandBase = wld.prefab();
		wld.add<DelOrderInheritArmor>(grandBase, {25});
		const auto base1 = wld.prefab();
		const auto base2 = wld.prefab();
		wld.as(base1, grandBase);
		wld.as(base2, grandBase);

		uint32_t armorAdds = 0;
		uint32_t armorDels = 0;
		uint32_t isAdds = 0;
		uint32_t isDels = 0;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<DelOrderInheritArmor>().on_each([&](ecs::Iter& it) {
			armorAdds += it.size();
		});
		wld.observer().event(ecs::ObserverEvent::OnDel).all<DelOrderInheritArmor>().on_each([&](ecs::Iter& it) {
			armorDels += it.size();
		});
		wld.observer().event(ecs::ObserverEvent::OnAdd).is(grandBase).on_each([&](ecs::Iter& it) {
			isAdds += it.size();
		});
		wld.observer().event(ecs::ObserverEvent::OnDel).is(grandBase).on_each([&](ecs::Iter& it) {
			isDels += it.size();
		});

		const auto child = wld.add();
		wld.as(child, base1);
		CHECK(armorAdds == 1);
		CHECK(isAdds == 1);
		CHECK(armorDels == 0);
		CHECK(isDels == 0);

		// Adding second diamond path must not fire duplicate OnAdd.
		wld.as(child, base2);
		CHECK(armorAdds == 1);
		CHECK(isAdds == 1);

		// Removing first diamond path must not fire spurious OnDel while base2 remains.
		wld.del(child, ecs::Pair(ecs::Is, base1));
		CHECK(armorDels == 0);
		CHECK(isDels == 0);

		// Removing last diamond path fires OnDel once.
		wld.del(child, ecs::Pair(ecs::Is, base2));
		CHECK(armorDels == 1);
		CHECK(isDels == 1);
	}

	SUBCASE("DirectDispatcher fires OnAdd and OnDel for sparse DontFragment inherited components") {
		TestWorld twld;

		const auto dfId = wld.add<DelOrderDfSparse>().entity;
		wld.add(dfId, ecs::DontFragment);
		wld.add(dfId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto base = wld.prefab();
		wld.add<DelOrderDfSparse>(base, {77});

		uint32_t adds = 0;
		uint32_t dels = 0;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<DelOrderDfSparse>().on_each([&](ecs::Iter& it) {
			adds += it.size();
		});
		wld.observer().event(ecs::ObserverEvent::OnDel).all<DelOrderDfSparse>().on_each([&](ecs::Iter& it) {
			dels += it.size();
		});

		const auto child = wld.add();
		wld.as(child, base);
		CHECK(adds == 1);
		CHECK(dels == 0);

		wld.del(child, ecs::Pair(ecs::Is, base));
		CHECK(adds == 1);
		CHECK(dels == 1);

		// Direct sparse override suppresses spurious OnAdd/OnDel on Is link/unlink.
		const auto directOwner = wld.add();
		wld.add<DelOrderDfSparse>(directOwner, {5});
		adds = 0;
		dels = 0;
		wld.as(directOwner, base);
		CHECK(adds == 0);
		wld.del(directOwner, ecs::Pair(ecs::Is, base));
		CHECK(dels == 0);
	}

	SUBCASE("DirectDispatcher fires OnAdd and OnDel for C++ derived-supplied inherited base") {
		TestWorld twld;

		const auto baseCompId = wld.add<DirectObsInhBase>().entity;
		const auto derivedCompId = wld.add<DirectObsInhDerived>().entity;
		wld.as(derivedCompId, baseCompId);
		wld.add(derivedCompId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto proto = wld.prefab();
		wld.add<DirectObsInhDerived>(proto, {30, 5});

		uint32_t baseAdds = 0;
		uint32_t baseDels = 0;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<DirectObsInhBase>().on_each([&](ecs::Iter& it) {
			baseAdds += it.size();
		});
		wld.observer().event(ecs::ObserverEvent::OnDel).all<DirectObsInhBase>().on_each([&](ecs::Iter& it) {
			baseDels += it.size();
		});

		const auto child = wld.add();
		wld.as(child, proto);
		CHECK(baseAdds == 1);
		CHECK(baseDels == 0);

		wld.del(child, ecs::Pair(ecs::Is, proto));
		CHECK(baseAdds == 1);
		CHECK(baseDels == 1);
	}
}

TEST_CASE("Observer - parented prefab instantiate and instantiate_n diff observer fires once") {
	TestWorld twld;

	const auto scene = wld.add();
	wld.add<Acceleration>(scene, {1.0f, 2.0f, 3.0f});

	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {10.0f, 20.0f, 30.0f});

	cnt::darray<ecs::Entity> observed;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<Position>()
			.all(ecs::Pair(ecs::Parent, scene))
			.all<Acceleration>(ecs::QueryTermOptions{}.src(scene))
			.on_each([&](ecs::Iter& it) {
				auto ev = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					observed.push_back(ev[i]);
				}
			});

	const auto single = wld.instantiate(prefab, scene);
	CHECK(wld.has(single, ecs::Pair(ecs::Parent, scene)));
	CHECK(observed.size() == 1);
	CHECK(observed[0] == single);

	observed.clear();
	cnt::darray<ecs::Entity> batchRoots;
	wld.instantiate_n(prefab, scene, 3, [&](ecs::Entity root) {
		CHECK(wld.has(root, ecs::Pair(ecs::Parent, scene)));
		batchRoots.push_back(root);
	});
	CHECK(batchRoots.size() == 3);
	CHECK(observed.size() == 3);
	for (const auto root: batchRoots)
		CHECK(core::has(observed, root));
}

TEST_CASE("Observer - instantiate_n with OnAdd observer mutating targets keeps callback intact") {
	TestWorld twld;

	const auto scene = wld.add();
	const auto prefab = wld.prefab();
	wld.add<Position>(prefab, {5.0f, 6.0f, 7.0f});

	// Pre-populate a bystander in the destination archetype.
	const auto bystander = wld.instantiate(prefab);

	cnt::darray<ecs::Entity> obsSeen;
	wld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([&](ecs::Entity e, const Position& p) {
		CHECK(wld.has(e, ecs::Pair(ecs::Parent, scene)));
		CHECK(p.x == 42.0f);
		obsSeen.push_back(e);
		if (obsSeen.size() == 1)
			wld.del(e);
	});

	cnt::darray<ecs::Entity> callbackSeen;
	wld.instantiate_n(prefab, scene, 4, [&](ecs::CopyIter& it) {
		auto ev = it.view<ecs::Entity>();
		auto pv = it.view_mut<Position>();
		GAIA_EACH(it) {
			CHECK(ev[i] != bystander);
			CHECK(wld.has(ev[i], ecs::Pair(ecs::Parent, scene)));
			pv[i].x = 42.0f;
			callbackSeen.push_back(ev[i]);
		}
	});

	CHECK(callbackSeen.size() == 4);
	CHECK(obsSeen.size() == 4);
	CHECK_FALSE(wld.valid(obsSeen[0]));
	for (uint32_t i = 1; i < 4; ++i)
		CHECK(wld.valid(obsSeen[i]));
}

TEST_CASE("Observer - inherited OnDel survives traversal cache rehash inside callback") {
	TestWorld twld;

	const auto posId = wld.add<Position>().entity;
	wld.add(posId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto base = wld.prefab();
	wld.add<Position>(base, {1.0f, 2.0f, 3.0f});

	const auto d0 = wld.add();
	const auto d1 = wld.add();
	wld.as(d0, base);
	wld.as(d1, base);

	// Prepare unrelated Is hierarchies whose traversal populates and rehashes m_entityToAsRelationsTravCache.
	constexpr uint32_t OtherBaseCount = 64U;
	ecs::Entity otherBases[OtherBaseCount]{};
	GAIA_FOR(OtherBaseCount) {
		otherBases[i] = wld.prefab();
		const auto leaf = wld.add();
		wld.as(leaf, otherBases[i]);
	}

	cnt::darray<ecs::Entity> seen;
	bool rehashedCache = false;
	wld.observer().event(ecs::ObserverEvent::OnDel).all<Position>().on_each([&](ecs::Entity e) {
		seen.push_back(e);
		if (!rehashedCache) {
			rehashedCache = true;
			GAIA_FOR(OtherBaseCount) {
				wld.as_relations_trav(otherBases[i], [](ecs::Entity) {});
			}
		}
	});

	wld.del<Position>(base);
	CHECK(rehashedCache);
	CHECK(core::has(seen, d0));
	CHECK(core::has(seen, d1));
}

#endif
