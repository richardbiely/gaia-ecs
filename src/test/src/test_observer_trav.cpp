#include "test_common.h"

#define TestWorld SparseTestWorld
#if GAIA_OBSERVERS_ENABLED

TEST_CASE("Observer - direct source term changes trigger OnAdd and OnDel") {
	TestWorld twld;

	const auto source = wld.add();
	const auto matched = wld.add();
	const auto unmatched = wld.add();
	wld.add<Position>(matched, {1.0f, 2.0f, 3.0f});
	wld.add<Rotation>(unmatched, {4.0f, 5.0f, 6.0f, 7.0f});

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<Position>()
			.all<Acceleration>(ecs::QueryTermOptions{}.src(source))
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++addHits;
					added.push_back(entities[i]);
				}
			});

	wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<Position>()
			.all<Acceleration>(ecs::QueryTermOptions{}.src(source))
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++delHits;
					removed.push_back(entities[i]);
				}
			});

	wld.add<Acceleration>(source, {8.0f, 9.0f, 10.0f});
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	if (added.size() == 1)
		CHECK(added[0] == matched);

	wld.del<Acceleration>(source);
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	if (removed.size() == 1)
		CHECK(removed[0] == matched);
}

TEST_CASE("Observer - deleting a direct source emits OnDel") {
	TestWorld twld;

	const auto source = wld.add();
	wld.add<Acceleration>(source, {1.0f, 2.0f, 3.0f});

	const auto matched = wld.add();
	wld.add<Position>(matched, {4.0f, 5.0f, 6.0f});

	uint32_t hits = 0;
	cnt::darr<ecs::Entity> removed;
	wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<Position>()
			.all<Acceleration>(ecs::QueryTermOptions{}.src(source))
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++hits;
					removed.push_back(entities[i]);
				}
			});

	wld.del(source);
	CHECK(hits == 1);
	CHECK(removed.size() == 1);
	if (removed.size() == 1)
		CHECK(removed[0] == matched);
}

TEST_CASE("Observer - direct source ignores recycled source ids") {
	TestWorld twld;

	const auto source = wld.add();
	const auto matched = wld.add();
	wld.add<Position>(matched, {1.0f, 2.0f, 3.0f});

	uint32_t hits = 0;
	cnt::darr<ecs::Entity> added;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<Position>()
			.all<Acceleration>(ecs::QueryTermOptions{}.src(source))
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++hits;
					added.push_back(entities[i]);
				}
			});

	wld.add<Acceleration>(source, {4.0f, 5.0f, 6.0f});
	CHECK(hits == 1);
	CHECK(added.size() == 1);
	if (added.size() == 1)
		CHECK(added[0] == matched);

	hits = 0;
	added.clear();

	wld.del(source);
	wld.update();

	ecs::Entity recycled = ecs::EntityBad;
	for (uint32_t i = 0; i < 256 && recycled == ecs::EntityBad; ++i) {
		const auto candidate = wld.add();
		if (candidate.id() == source.id())
			recycled = candidate;
	}
	CHECK(recycled != ecs::EntityBad);
	if (recycled != ecs::EntityBad) {
		CHECK(recycled.id() == source.id());
		CHECK(recycled.gen() != source.gen());
		wld.add<Acceleration>(recycled, {7.0f, 8.0f, 9.0f});
	}

	CHECK(hits == 0);
	CHECK(added.empty());
}

TEST_CASE("Observer - direct source or term changes trigger OnAdd and OnDel") {
	TestWorld twld;

	const auto source = wld.add();
	const auto matched = wld.add();
	wld.add<Position>(matched, {1.0f, 2.0f, 3.0f});

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<Position>()
			.or_<Acceleration>(ecs::QueryTermOptions{}.src(source))
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++addHits;
					added.push_back(entities[i]);
				}
			});

	wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<Position>()
			.or_<Acceleration>(ecs::QueryTermOptions{}.src(source))
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++delHits;
					removed.push_back(entities[i]);
				}
			});

	wld.add<Acceleration>(source, {4.0f, 5.0f, 6.0f});
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	if (added.size() == 1)
		CHECK(added[0] == matched);

	wld.del<Acceleration>(source);
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	if (removed.size() == 1)
		CHECK(removed[0] == matched);
}

TEST_CASE("Observer - identical traversed observers keep local cached query state by default") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	cnt::darray<ecs::Entity> observers;
	observers.reserve(200);

	const auto makeObserver = [&twld, connectedTo] {
		return wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([](ecs::Iter&) {})
				.entity();
	};

	const auto observer0 = makeObserver();
	const auto expectedHandle = ecs::QueryInfo::handle(wld.observers().data(observer0).query.fetch());
	observers.push_back(observer0);

	for (uint32_t i = 1; i < 200; ++i) {
		const auto observer = makeObserver();
		const auto handle = ecs::QueryInfo::handle(wld.observers().data(observer).query.fetch());
		CHECK(handle != expectedHandle);
		observers.push_back(observer);
	}

	CHECK(observers.size() == 200);
}

TEST_CASE("Observer - identical traversed observers delete cleanly") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);

	cnt::darr<ecs::Entity> observers;
	const auto makeObserver = [&twld, connectedTo](ecs::ObserverEvent event) {
		return wld.observer()
				.event(event)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([](ecs::Iter&) {})
				.entity();
	};

	observers.push_back(makeObserver(ecs::ObserverEvent::OnAdd));
	observers.push_back(makeObserver(ecs::ObserverEvent::OnDel));
	observers.push_back(makeObserver(ecs::ObserverEvent::OnAdd));
	observers.push_back(makeObserver(ecs::ObserverEvent::OnDel));

	const auto positionTerm = wld.add<Position>().entity;
	const auto accelerationTerm = wld.add<Acceleration>().entity;
	CHECK(wld.observers().has_observers(positionTerm));
	CHECK(wld.observers().has_observers(accelerationTerm));

	wld.del(observers[0]);
	wld.del(observers[1]);
	CHECK(wld.observers().has_observers(positionTerm));
	CHECK(wld.observers().has_observers(accelerationTerm));

	wld.del(observers[2]);
	wld.del(observers[3]);
	CHECK_FALSE(wld.observers().has_observers(positionTerm));
	CHECK_FALSE(wld.observers().has_observers(accelerationTerm));
}

TEST_CASE("Observer - duplicate traversed observer cleanup leaves no stale observed terms") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);

	const auto makeObserver = [&twld, connectedTo] {
		return wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([](ecs::Iter&) {})
				.entity();
	};

	const auto observer0 = makeObserver();
	const auto observer1 = makeObserver();
	const auto positionTerm = wld.add<Position>().entity;
	const auto accelerationTerm = wld.add<Acceleration>().entity;

	CHECK(wld.observers().has_observers(positionTerm));
	CHECK(wld.observers().has_observers(accelerationTerm));

	wld.del(observer0);
	CHECK(wld.observers().has_observers(positionTerm));
	CHECK(wld.observers().has_observers(accelerationTerm));

	wld.del(observer1);
	CHECK_FALSE(wld.observers().has_observers(positionTerm));
	CHECK_FALSE(wld.observers().has_observers(accelerationTerm));
}

namespace {
	bool entity_less(ecs::Entity left, ecs::Entity right) {
		if (left.id() != right.id())
			return left.id() < right.id();
		return left.gen() < right.gen();
	}

	void sort_entities(cnt::darr<ecs::Entity>& entities) {
		core::sort(entities, entity_less);
	}

	template <typename TQuery>
	cnt::darr<ecs::Entity> collect_sorted_entities(TQuery query) {
		cnt::darr<ecs::Entity> out;
		query.each([&](ecs::Entity entity) {
			out.push_back(entity);
		});
		sort_entities(out);
		return out;
	}

	cnt::darr<ecs::Entity> sorted_entity_diff(const cnt::darr<ecs::Entity>& lhs, const cnt::darr<ecs::Entity>& rhs) {
		cnt::darr<ecs::Entity> out;
		out.reserve(lhs.size());
		uint32_t i = 0;
		uint32_t j = 0;
		while (i < lhs.size() && j < rhs.size()) {
			if (entity_less(lhs[i], rhs[j])) {
				out.push_back(lhs[i]);
				++i;
			} else if (entity_less(rhs[j], lhs[i])) {
				++j;
			} else {
				++i;
				++j;
			}
		}
		while (i < lhs.size()) {
			out.push_back(lhs[i]);
			++i;
		}
		return out;
	}

	util::str entity_list_string(const cnt::darr<ecs::Entity>& entities) {
		util::str out;
		out.append("[");
		for (uint32_t i = 0; i < entities.size(); ++i) {
			if (i != 0)
				out.append(", ");
			char buf[32];
			const int n = snprintf(buf, sizeof(buf), "%u:%u", entities[i].id(), entities[i].gen());
			if (n > 0)
				out.append(buf, (uint32_t)n);
		}
		out.append("]");
		out.append('\0');
		return out;
	}

	ecs::Entity recycle_same_id(ecs::World& world, ecs::Entity stale, uint32_t maxAttempts = 256) {
		for (uint32_t i = 0; i < maxAttempts; ++i) {
			const auto candidate = world.add();
			if (candidate.id() == stale.id())
				return candidate;
		}

		return ecs::EntityBad;
	}

	template <typename MutateFunc>
	void expect_traversed_observer_changes(
			ecs::World& world, ecs::Entity bindingRelation, ecs::QueryTermOptions traversalOptions, MutateFunc&& mutate,
			ecs::ObserverPlan::ExecKind expectedExecKind = ecs::ObserverPlan::ExecKind::DiffPropagated) {
		auto termOptions = traversalOptions;
		termOptions.src(ecs::Var0);

		auto buildQuery = [&world, bindingRelation, termOptions]() {
			return world.uquery()
					.template all<Position>()
					.all(ecs::Pair(bindingRelation, ecs::Var0))
					.template all<Acceleration>(termOptions);
		};

		auto added = std::make_shared<cnt::darr<ecs::Entity>>();
		auto removed = std::make_shared<cnt::darr<ecs::Entity>>();

		const auto addObserver = world.observer()
																 .event(ecs::ObserverEvent::OnAdd)
																 .template all<Position>()
																 .all(ecs::Pair(bindingRelation, ecs::Var0))
																 .template all<Acceleration>(termOptions)
																 .on_each([added](ecs::Iter& it) {
																	 auto entities = it.view<ecs::Entity>();
																	 GAIA_EACH(it) {
																		 added->push_back(entities[i]);
																	 }
																 })
																 .entity();
		const auto delObserver = world.observer()
																 .event(ecs::ObserverEvent::OnDel)
																 .template all<Position>()
																 .all(ecs::Pair(bindingRelation, ecs::Var0))
																 .template all<Acceleration>(termOptions)
																 .on_each([removed](ecs::Iter& it) {
																	 auto entities = it.view<ecs::Entity>();
																	 GAIA_EACH(it) {
																		 removed->push_back(entities[i]);
																	 }
																 })
																 .entity();

		const auto& addData = world.observers().data(addObserver);
		const auto& delData = world.observers().data(delObserver);
		CHECK(addData.plan.exec_kind() == expectedExecKind);
		CHECK(delData.plan.exec_kind() == expectedExecKind);

		const auto before = collect_sorted_entities(buildQuery());
		mutate();
		const auto after = collect_sorted_entities(buildQuery());

		sort_entities(*added);
		sort_entities(*removed);

		const auto expectedAdded = sorted_entity_diff(after, before);
		const auto expectedRemoved = sorted_entity_diff(before, after);

		INFO("before=" << entity_list_string(before).data());
		INFO("after=" << entity_list_string(after).data());
		INFO("added=" << entity_list_string(*added).data());
		INFO("expectedAdded=" << entity_list_string(expectedAdded).data());
		INFO("removed=" << entity_list_string(*removed).data());
		INFO("expectedRemoved=" << entity_list_string(expectedRemoved).data());

		CHECK(*added == expectedAdded);
		CHECK(*removed == expectedRemoved);
		(void)addObserver;
		(void)delObserver;
	}
} // namespace

TEST_CASE("Observer - traversed source propagation on ancestor term changes") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	int addHits = 0;
	int delHits = 0;
	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;

	const auto makeObserver = [&twld, connectedTo](ecs::ObserverEvent event, int& hits, cnt::darr<ecs::Entity>& out) {
		return wld.observer()
				.event(event)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([&](ecs::Iter& it) {
					auto entities = it.view<ecs::Entity>();
					GAIA_EACH(it) {
						++hits;
						out.push_back(entities[i]);
					}
				})
				.entity();
	};

	(void)makeObserver(ecs::ObserverEvent::OnAdd, addHits, added);
	(void)makeObserver(ecs::ObserverEvent::OnDel, delHits, removed);

	wld.add<Acceleration>(root);
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	CHECK(added[0] == cable);

	wld.del<Acceleration>(root);
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	CHECK(removed[0] == cable);
}

TEST_CASE("Observer - traversed source propagation on ancestor term changes and unrelated existing matches") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto rootHot = wld.add();
	const auto childHot = wld.add();
	wld.child(childHot, rootHot);

	const auto rootCold = wld.add();
	const auto childCold = wld.add();
	wld.child(childCold, rootCold);
	wld.add<Acceleration>(rootCold);

	const auto cableCold = wld.add();
	wld.add<Position>(cableCold);
	wld.add(cableCold, ecs::Pair(connectedTo, childCold));

	const auto cableHot = wld.add();
	wld.add<Position>(cableHot);
	wld.add(cableHot, ecs::Pair(connectedTo, childHot));

	int addHits = 0;
	cnt::darr<ecs::Entity> added;

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++addHits;
					added.push_back(entities[i]);
				}
			});

	wld.add<Acceleration>(rootHot);
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	CHECK(added[0] == cableHot);
}

TEST_CASE("Observer - traversed source propagation on unrelated ancestor term changes emits nothing") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto rootMatching = wld.add();
	const auto childMatching = wld.add();
	wld.child(childMatching, rootMatching);
	wld.add<Acceleration>(rootMatching);

	const auto cableMatching = wld.add();
	wld.add<Position>(cableMatching);
	wld.add(cableMatching, ecs::Pair(connectedTo, childMatching));

	const auto rootUnrelated = wld.add();
	const auto childUnrelated = wld.add();
	wld.child(childUnrelated, rootUnrelated);

	int addHits = 0;
	cnt::darr<ecs::Entity> added;

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++addHits;
					added.push_back(entities[i]);
				}
			});

	wld.add<Acceleration>(rootUnrelated);
	CHECK(addHits == 0);
	CHECK(added.empty());
}

TEST_CASE("Observer - traversed source propagation on source binding pair changes") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);

	int addHits = 0;
	int delHits = 0;
	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;

	const auto makeObserver = [&twld, connectedTo](ecs::ObserverEvent event, int& hits, cnt::darr<ecs::Entity>& out) {
		return wld.observer()
				.event(event)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([&](ecs::Iter& it) {
					auto entities = it.view<ecs::Entity>();
					GAIA_EACH(it) {
						++hits;
						out.push_back(entities[i]);
					}
				})
				.entity();
	};

	(void)makeObserver(ecs::ObserverEvent::OnAdd, addHits, added);
	(void)makeObserver(ecs::ObserverEvent::OnDel, delHits, removed);

	wld.add(cable, ecs::Pair(connectedTo, child));
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	CHECK(added[0] == cable);

	wld.del(cable, ecs::Pair(connectedTo, child));
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	CHECK(removed[0] == cable);
}

TEST_CASE("Observer - traversed source local pair change only diffs touched entity") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cableExisting = wld.add();
	wld.add<Position>(cableExisting);
	wld.add(cableExisting, ecs::Pair(connectedTo, child));

	const auto cableAdded = wld.add();
	wld.add<Position>(cableAdded);

	int addHits = 0;
	cnt::darr<ecs::Entity> added;

	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++addHits;
					added.push_back(entities[i]);
				}
			});

	wld.add(cableAdded, ecs::Pair(connectedTo, child));
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	CHECK(added[0] == cableAdded);

	int delHits = 0;
	cnt::darr<ecs::Entity> removed;
	wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					++delHits;
					removed.push_back(entities[i]);
				}
			});

	wld.del(cableAdded, ecs::Pair(connectedTo, child));
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	CHECK(removed[0] == cableAdded);
}

TEST_CASE("Observer - traversed source propagation on relation edge changes") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));
	auto q = wld.query()
							 .template all<Position>()
							 .all(ecs::Pair(connectedTo, ecs::Var0))
							 .template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav());
	CHECK(q.count() == 0);

	int addHits = 0;
	int delHits = 0;
	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;

	const auto makeObserver = [&twld, connectedTo](ecs::ObserverEvent event, int& hits, cnt::darr<ecs::Entity>& out) {
		return wld.observer()
				.event(event)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([&](ecs::Iter& it) {
					auto entities = it.view<ecs::Entity>();
					GAIA_EACH(it) {
						++hits;
						out.push_back(entities[i]);
					}
				})
				.entity();
	};
	const auto buildQuery = [&twld, connectedTo] {
		return wld.uquery()
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav());
	};

	(void)makeObserver(ecs::ObserverEvent::OnAdd, addHits, added);
	(void)makeObserver(ecs::ObserverEvent::OnDel, delHits, removed);

	wld.child(child, root);
	CHECK(wld.target(child, ecs::ChildOf) == root);
	CHECK(buildQuery().count() == 1);
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	if (!added.empty())
		CHECK(added[0] == cable);

	wld.del(child, ecs::Pair(ecs::ChildOf, root));
	CHECK(wld.target(child, ecs::ChildOf) == ecs::EntityBad);
	CHECK(buildQuery().count() == 0);
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	if (!removed.empty())
		CHECK(removed[0] == cable);
}

TEST_CASE("Observer - Parent traversed source propagation on relation edge changes") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));
	auto q = wld.query()
							 .template all<Position>()
							 .all(ecs::Pair(connectedTo, ecs::Var0))
							 .template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav(ecs::Parent));
	CHECK(q.count() == 0);

	int addHits = 0;
	int delHits = 0;
	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;

	const auto makeObserver = [&twld, connectedTo](ecs::ObserverEvent event, int& hits, cnt::darr<ecs::Entity>& out) {
		return wld.observer()
				.event(event)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav(ecs::Parent))
				.on_each([&](ecs::Iter& it) {
					auto entities = it.view<ecs::Entity>();
					GAIA_EACH(it) {
						++hits;
						out.push_back(entities[i]);
					}
				})
				.entity();
	};
	const auto buildQuery = [&twld, connectedTo] {
		return wld.uquery()
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav(ecs::Parent));
	};

	(void)makeObserver(ecs::ObserverEvent::OnAdd, addHits, added);
	(void)makeObserver(ecs::ObserverEvent::OnDel, delHits, removed);

	wld.parent(child, root);
	CHECK(wld.target(child, ecs::Parent) == root);
	CHECK(buildQuery().count() == 1);
	CHECK(addHits == 1);
	CHECK(added.size() == 1);
	if (!added.empty())
		CHECK(added[0] == cable);

	wld.del(child, ecs::Pair(ecs::Parent, root));
	CHECK(wld.target(child, ecs::Parent) == ecs::EntityBad);
	CHECK(buildQuery().count() == 0);
	CHECK(delHits == 1);
	CHECK(removed.size() == 1);
	if (!removed.empty())
		CHECK(removed[0] == cable);
}

TEST_CASE("Observer - traversed source propagation and unrelated pair relation changes") {
	TestWorld twld;

	const auto connectedToA = wld.add();
	const auto connectedToB = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);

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

	wld.add(cable, ecs::Pair(connectedToA, child));
	CHECK(hitsA == 1);
	CHECK(hitsB == 0);
}

TEST_CASE("Observer - ancestor component diffs with many descendants") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	const auto grandChild = wld.add();
	wld.child(childA, root);
	wld.child(childB, root);
	wld.child(grandChild, childA);

	const auto cableA = wld.add();
	const auto cableB = wld.add();
	const auto cableC = wld.add();
	wld.add<Position>(cableA);
	wld.add<Position>(cableB);
	wld.add<Position>(cableC);
	wld.add(cableA, ecs::Pair(connectedTo, childA));
	wld.add(cableB, ecs::Pair(connectedTo, childB));
	wld.add(cableC, ecs::Pair(connectedTo, grandChild));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.add<Acceleration>(root);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del<Acceleration>(root);
	});
}

TEST_CASE("Observer - self-up closer-match transitions") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.add<Acceleration>(child);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del<Acceleration>(root);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del<Acceleration>(child);
	});
}

TEST_CASE("Observer - bounded parent traversal") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto parent = wld.add();
	const auto leaf = wld.add();
	wld.child(parent, root);
	wld.child(leaf, parent);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav_parent(), [&] {
		wld.add<Acceleration>(root);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav_parent(), [&] {
		wld.add<Acceleration>(parent);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav_parent(), [&] {
		wld.del<Acceleration>(parent);
	});
}

TEST_CASE("Observer - bounded self-parent transitions") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto parent = wld.add();
	const auto leaf = wld.add();
	wld.child(parent, root);
	wld.child(leaf, parent);
	wld.add<Acceleration>(leaf);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav_self_parent(), [&] {
		wld.add<Acceleration>(parent);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav_self_parent(), [&] {
		wld.del<Acceleration>(leaf);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav_self_parent(), [&] {
		wld.del<Acceleration>(parent);
	});
}

TEST_CASE("Observer - repeated reachability paths") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto linkedTo = wld.add();
	const auto root = wld.add();
	const auto midA = wld.add();
	const auto midB = wld.add();
	const auto leaf = wld.add();

	wld.add(midA, ecs::Pair(linkedTo, root));
	wld.add(midB, ecs::Pair(linkedTo, root));
	wld.add(leaf, ecs::Pair(linkedTo, midA));
	wld.add(leaf, ecs::Pair(linkedTo, midB));

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(linkedTo), [&] {
		wld.add<Acceleration>(root);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(linkedTo), [&] {
		wld.del<Acceleration>(root);
	});
}

TEST_CASE("Observer - duplicate-path relation edge additions") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto linkedTo = wld.add();
	const auto root = wld.add();
	const auto midA = wld.add();
	const auto midB = wld.add();
	const auto leaf = wld.add();

	wld.add<Acceleration>(root);
	wld.add(midA, ecs::Pair(linkedTo, root));
	wld.add(midB, ecs::Pair(linkedTo, root));
	wld.add(leaf, ecs::Pair(linkedTo, midA));

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(linkedTo), [&] {
		wld.add(leaf, ecs::Pair(linkedTo, midB));
	});
}

TEST_CASE("Observer - duplicate-path relation edge removals with remaining path") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto linkedTo = wld.add();
	const auto root = wld.add();
	const auto midA = wld.add();
	const auto midB = wld.add();
	const auto leaf = wld.add();

	wld.add<Acceleration>(root);
	wld.add(midA, ecs::Pair(linkedTo, root));
	wld.add(midB, ecs::Pair(linkedTo, root));
	wld.add(leaf, ecs::Pair(linkedTo, midA));
	wld.add(leaf, ecs::Pair(linkedTo, midB));

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(linkedTo), [&] {
		wld.del(leaf, ecs::Pair(linkedTo, midB));
	});
}

TEST_CASE("Observer - deleting one repeated-path intermediate keeps the match") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto linkedTo = wld.add();
	const auto root = wld.add();
	const auto midA = wld.add();
	const auto midB = wld.add();
	const auto leaf = wld.add();

	wld.add<Acceleration>(root);
	wld.add(midA, ecs::Pair(linkedTo, root));
	wld.add(midB, ecs::Pair(linkedTo, root));
	wld.add(leaf, ecs::Pair(linkedTo, midA));
	wld.add(leaf, ecs::Pair(linkedTo, midB));

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(linkedTo), [&] {
		wld.del(midB);
	});
}

TEST_CASE("Observer - deleting the last repeated-path intermediate removes the match") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto linkedTo = wld.add();
	const auto root = wld.add();
	const auto midA = wld.add();
	const auto midB = wld.add();
	const auto leaf = wld.add();

	wld.add<Acceleration>(root);
	wld.add(midA, ecs::Pair(linkedTo, root));
	wld.add(midB, ecs::Pair(linkedTo, root));
	wld.add(leaf, ecs::Pair(linkedTo, midA));
	wld.add(leaf, ecs::Pair(linkedTo, midB));

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, leaf));

	wld.del(midB);
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(linkedTo), [&] {
		wld.del(midA);
	});
}

TEST_CASE("Observer - removing one of multiple matching binding pairs") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	wld.child(childA, root);
	wld.child(childB, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, childA));
	wld.add(cable, ecs::Pair(connectedTo, childB));

	expect_traversed_observer_changes(
			wld, connectedTo, ecs::QueryTermOptions{}.trav(),
			[&] {
				wld.del(cable, ecs::Pair(connectedTo, childB));
			},
			ecs::ObserverPlan::ExecKind::DiffPropagated);

	expect_traversed_observer_changes(
			wld, connectedTo, ecs::QueryTermOptions{}.trav(),
			[&] {
				wld.del(cable, ecs::Pair(connectedTo, childA));
			},
			ecs::ObserverPlan::ExecKind::DiffPropagated);
}

TEST_CASE("Observer - another bound source still matches") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto rootA = wld.add();
	const auto rootB = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	wld.child(childA, rootA);
	wld.child(childB, rootB);
	wld.add<Acceleration>(rootA);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, childA));
	wld.add(cable, ecs::Pair(connectedTo, childB));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.add<Acceleration>(rootB);
	});
	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del<Acceleration>(rootA);
	});
}

TEST_CASE("Observer - deleting a matching ancestor updates all descendants") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	const auto grandChild = wld.add();
	wld.child(childA, root);
	wld.child(childB, root);
	wld.child(grandChild, childA);
	wld.add<Acceleration>(root);

	const auto cableA = wld.add();
	const auto cableB = wld.add();
	const auto cableC = wld.add();
	wld.add<Position>(cableA);
	wld.add<Position>(cableB);
	wld.add<Position>(cableC);
	wld.add(cableA, ecs::Pair(connectedTo, childA));
	wld.add(cableB, ecs::Pair(connectedTo, childB));
	wld.add(cableC, ecs::Pair(connectedTo, grandChild));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del(root);
	});
}

TEST_CASE("Observer - deleting one bound source with another still matching") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto rootA = wld.add();
	const auto rootB = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	wld.child(childA, rootA);
	wld.child(childB, rootB);
	wld.add<Acceleration>(rootA);
	wld.add<Acceleration>(rootB);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, childA));
	wld.add(cable, ecs::Pair(connectedTo, childB));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del(childB);
	});
}

TEST_CASE("Observer - deleting the only bound source emits removal") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del(child);
	});
}

TEST_CASE("Observer - recycled bound source does not resurrect traversed matches") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del(child);
		wld.update();

		const auto recycled = recycle_same_id(wld, child);
		CHECK(recycled != ecs::EntityBad);
		if (recycled != ecs::EntityBad) {
			CHECK(recycled.id() == child.id());
			CHECK(recycled.gen() != child.gen());
			wld.child(recycled, root);
		}
	});
}

TEST_CASE("Observer - recycled ancestor does not resurrect traversed matches") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));

	expect_traversed_observer_changes(wld, connectedTo, ecs::QueryTermOptions{}.trav(), [&] {
		wld.del(root);
		wld.update();

		const auto recycled = recycle_same_id(wld, root);
		CHECK(recycled != ecs::EntityBad);
		if (recycled != ecs::EntityBad) {
			CHECK(recycled.id() == root.id());
			CHECK(recycled.gen() != root.gen());
			wld.add<Acceleration>(recycled);
		}
	});
}

TEST_CASE("Observer - unsupported traversal diff shape") {
	TestWorld twld;

	struct Shield {};

	const auto connectedTo = wld.add();
	const auto guardedBy = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	const auto guardian = wld.add();
	wld.child(child, root);
	wld.child(guardian, root);

	const auto cable = wld.add();
	wld.add<Position>(cable);
	wld.add(cable, ecs::Pair(connectedTo, child));
	wld.add(cable, ecs::Pair(guardedBy, guardian));

	auto buildQuery = [&twld, connectedTo, guardedBy]() {
		return wld.uquery()
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.all(ecs::Pair(guardedBy, ecs::Var1))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.template all<Shield>(ecs::QueryTermOptions{}.src(ecs::Var1).trav_parent());
	};

	cnt::darr<ecs::Entity> added;
	cnt::darr<ecs::Entity> removed;
	const auto addObserver = wld.observer()
															 .event(ecs::ObserverEvent::OnAdd)
															 .template all<Position>()
															 .all(ecs::Pair(connectedTo, ecs::Var0))
															 .all(ecs::Pair(guardedBy, ecs::Var1))
															 .template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
															 .template all<Shield>(ecs::QueryTermOptions{}.src(ecs::Var1).trav_parent())
															 .on_each([&](ecs::Iter& it) {
																 auto entities = it.view<ecs::Entity>();
																 GAIA_EACH(it) {
																	 added.push_back(entities[i]);
																 }
															 })
															 .entity();
	const auto delObserver = wld.observer()
															 .event(ecs::ObserverEvent::OnDel)
															 .template all<Position>()
															 .all(ecs::Pair(connectedTo, ecs::Var0))
															 .all(ecs::Pair(guardedBy, ecs::Var1))
															 .template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
															 .template all<Shield>(ecs::QueryTermOptions{}.src(ecs::Var1).trav_parent())
															 .on_each([&](ecs::Iter& it) {
																 auto entities = it.view<ecs::Entity>();
																 GAIA_EACH(it) {
																	 removed.push_back(entities[i]);
																 }
															 })
															 .entity();

	CHECK(wld.observers().data(addObserver).plan.uses_fallback_diff_dispatch());
	CHECK(wld.observers().data(delObserver).plan.uses_fallback_diff_dispatch());

	const auto before = collect_sorted_entities(buildQuery());
	wld.add<Acceleration>(root);
	const auto middle = collect_sorted_entities(buildQuery());
	wld.add<Shield>(root);
	const auto after = collect_sorted_entities(buildQuery());

	sort_entities(added);
	sort_entities(removed);

	const auto expectedAddedFirst = sorted_entity_diff(middle, before);
	const auto expectedAddedSecond = sorted_entity_diff(after, middle);
	cnt::darr<ecs::Entity> expectedAdded = expectedAddedFirst;
	for (auto entity: expectedAddedSecond)
		expectedAdded.push_back(entity);
	sort_entities(expectedAdded);

	CHECK(added == expectedAdded);
	CHECK(removed.empty());
}

TEST_CASE("Observer - traversed source copy_ext_n fires for all new entities") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto src = wld.add();
	wld.add<Position>(src);
	wld.add(src, ecs::Pair(connectedTo, child));

	auto buildQuery = [&twld, connectedTo]() {
		return wld.uquery()
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav());
	};

	cnt::darr<ecs::Entity> added;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					added.push_back(entities[i]);
				}
			});

	const auto before = collect_sorted_entities(buildQuery());

	cnt::darr<ecs::Entity> copied;
	wld.copy_ext_n(src, 257, [&](ecs::Entity entity) {
		copied.push_back(entity);
	});

	const auto after = collect_sorted_entities(buildQuery());
	sort_entities(added);
	sort_entities(copied);

	const auto expectedAdded = sorted_entity_diff(after, before);
	CHECK(added == expectedAdded);
	CHECK(added == copied);
}

TEST_CASE("Observer - traversed source copy_ext_n with multiple matching binding pairs") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto rootA = wld.add();
	const auto rootB = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	wld.child(childA, rootA);
	wld.child(childB, rootB);
	wld.add<Acceleration>(rootA);
	wld.add<Acceleration>(rootB);

	const auto src = wld.add();
	wld.add<Position>(src);
	wld.add(src, ecs::Pair(connectedTo, childA));
	wld.add(src, ecs::Pair(connectedTo, childB));

	cnt::darr<ecs::Entity> added;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					added.push_back(entities[i]);
				}
			});

	cnt::darr<ecs::Entity> copied;
	wld.copy_ext_n(src, 193, [&](ecs::Entity entity) {
		copied.push_back(entity);
	});

	sort_entities(added);
	sort_entities(copied);

	CHECK(added == copied);
}

TEST_CASE("Observer - traversed source add_n fires for all new entities") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto archetypeSeed = wld.add();
	wld.add<Position>(archetypeSeed);
	wld.add(archetypeSeed, ecs::Pair(connectedTo, child));

	auto buildQuery = [&twld, connectedTo]() {
		return wld.uquery()
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav());
	};

	cnt::darr<ecs::Entity> added;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					added.push_back(entities[i]);
				}
			});

	const auto before = collect_sorted_entities(buildQuery());

	cnt::darr<ecs::Entity> created;
	wld.add_n(archetypeSeed, 257, [&](ecs::Entity entity) {
		created.push_back(entity);
	});

	const auto after = collect_sorted_entities(buildQuery());
	sort_entities(added);
	sort_entities(created);

	const auto expectedAdded = sorted_entity_diff(after, before);
	CHECK(added == expectedAdded);
	CHECK(added == created);
}

TEST_CASE("Observer - traversed source add_n with multiple matching binding pairs") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto rootA = wld.add();
	const auto rootB = wld.add();
	const auto childA = wld.add();
	const auto childB = wld.add();
	wld.child(childA, rootA);
	wld.child(childB, rootB);
	wld.add<Acceleration>(rootA);
	wld.add<Acceleration>(rootB);

	const auto archetypeSeed = wld.add();
	wld.add<Position>(archetypeSeed);
	wld.add(archetypeSeed, ecs::Pair(connectedTo, childA));
	wld.add(archetypeSeed, ecs::Pair(connectedTo, childB));

	cnt::darr<ecs::Entity> added;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(connectedTo, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					added.push_back(entities[i]);
				}
			});

	cnt::darr<ecs::Entity> created;
	wld.add_n(archetypeSeed, 193, [&](ecs::Entity entity) {
		created.push_back(entity);
	});

	sort_entities(added);
	sort_entities(created);

	CHECK(added == created);
}

TEST_CASE("Observer - parented instantiate_n traversed source fires for all new roots") {
	TestWorld twld;

	const auto scene = wld.add();
	wld.add<Acceleration>(scene);

	const auto animal = wld.add();
	wld.add<Position>(animal);

	auto buildQuery = [&twld]() {
		return wld.uquery()
				.template all<Position>()
				.all(ecs::Pair(ecs::Parent, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav_self_parent());
	};

	cnt::darr<ecs::Entity> added;
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.template all<Position>()
			.all(ecs::Pair(ecs::Parent, ecs::Var0))
			.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav_self_parent())
			.on_each([&](ecs::Iter& it) {
				auto entities = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					added.push_back(entities[i]);
				}
			});

	const auto before = collect_sorted_entities(buildQuery());

	cnt::darr<ecs::Entity> created;
	wld.instantiate_n(animal, scene, 129, [&](ecs::Entity entity) {
		created.push_back(entity);
	});

	const auto after = collect_sorted_entities(buildQuery());
	sort_entities(added);
	sort_entities(created);

	const auto expectedAdded = sorted_entity_diff(after, before);
	CHECK(added == expectedAdded);
	CHECK(created.size() == 129);
}

TEST_CASE("Observer - many identical traversed observers each fire once for batched copy_ext_n") {
	TestWorld twld;

	const auto connectedTo = wld.add();
	const auto root = wld.add();
	const auto child = wld.add();
	wld.child(child, root);
	wld.add<Acceleration>(root);

	const auto src = wld.add();
	wld.add<Position>(src);
	wld.add(src, ecs::Pair(connectedTo, child));

	struct ObsCapture {
		cnt::darr<ecs::Entity> hits;
	};

	cnt::darr<ObsCapture> captures(24);
	for (auto& capture: captures) {
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.template all<Position>()
				.all(ecs::Pair(connectedTo, ecs::Var0))
				.template all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([&capture](ecs::Iter& it) {
					auto entities = it.view<ecs::Entity>();
					GAIA_EACH(it) {
						capture.hits.push_back(entities[i]);
					}
				});
	}

	cnt::darr<ecs::Entity> copied;
	wld.copy_ext_n(src, 97, [&](ecs::Entity entity) {
		copied.push_back(entity);
	});
	sort_entities(copied);

	for (auto& capture: captures) {
		sort_entities(capture.hits);
		CHECK(capture.hits == copied);
	}
}

namespace {
	struct TypedSrcObsCfg {
		int scale = 0;
	};

	struct TypedSrcObsInheritArmor {
		int value = 0;
	};
} // namespace

TEST_CASE("Observer - typed on_each resolves fixed, inherited, traversed, and variable src() terms") {
	SUBCASE("Fixed src() combined with self term (read and write) and src-only callback") {
		TestWorld twld;

		const auto cfg = wld.add();
		wld.add<TypedSrcObsCfg>(cfg, {7});
		const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);

		uint32_t readHits = 0;
		float sumX = 0.0f;
		int sumScale = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<TypedSrcObsCfg>(srcCfgOpt)
				.on_each([&](const Position& p, const TypedSrcObsCfg& c) {
					++readHits;
					sumX += p.x;
					sumScale += c.scale;
				});

		uint32_t srcOnlyHits = 0;
		int srcOnlyScale = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<TypedSrcObsCfg>(srcCfgOpt)
				.on_each([&](ecs::Entity, const TypedSrcObsCfg& c) {
					++srcOnlyHits;
					srcOnlyScale += c.scale;
				});

		uint32_t cfgOnSetHits = 0;
		ecs::Entity cfgOnSetEntity = ecs::EntityBad;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<TypedSrcObsCfg>().on_each([&](ecs::Iter& it) {
			++cfgOnSetHits;
			cfgOnSetEntity = it.view<ecs::Entity>()[0];
		});

		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<TypedSrcObsCfg&>(srcCfgOpt)
				.on_each([](const Position&, TypedSrcObsCfg& c) {
					c.scale += 3;
				});

		const auto e = wld.add();
		wld.add<Position>(e, {4.0f, 5.0f, 6.0f});

		CHECK(readHits == 1);
		CHECK(sumX == 4.0f);
		CHECK(sumScale == 7);
		CHECK(srcOnlyHits == 1);
		CHECK(srcOnlyScale == 7);
		CHECK(wld.get<TypedSrcObsCfg>(cfg).scale == 10);
		CHECK(cfgOnSetHits == 1);
		CHECK(cfgOnSetEntity == cfg);
	}

	SUBCASE("Fixed src() combined with inherited self term") {
		TestWorld twld;

		const auto armorId = wld.add<TypedSrcObsInheritArmor>().entity;
		wld.add(armorId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto cfg = wld.add();
		wld.add<TypedSrcObsCfg>(cfg, {11});
		const auto srcCfgOpt = ecs::QueryTermOptions{}.src(cfg);

		const auto base = wld.prefab();
		wld.add<TypedSrcObsInheritArmor>(base, {42});

		uint32_t hits = 0;
		int armorSeen = 0;
		int cfgSeen = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<TypedSrcObsInheritArmor>()
				.all<TypedSrcObsCfg>(srcCfgOpt)
				.on_each([&](const TypedSrcObsInheritArmor& a, const TypedSrcObsCfg& c) {
					++hits;
					armorSeen = a.value;
					cfgSeen = c.scale;
				});

		const auto child = wld.add();
		wld.as(child, base);
		CHECK(hits == 1);
		CHECK(armorSeen == 42);
		CHECK(cfgSeen == 11);
	}

	SUBCASE("Traversed fixed src() and variable src() resolve owning ancestor in typed on_each") {
		TestWorld twld;

		const auto root = wld.add();
		wld.add<TypedSrcObsCfg>(root, {29});
		const auto mid = wld.add();
		wld.child(mid, root);

		uint32_t travFixedHits = 0;
		int travFixedVal = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all<TypedSrcObsCfg>(ecs::QueryTermOptions{}.src(mid).trav())
				.on_each([&](const Position& p, const TypedSrcObsCfg& c) {
					CHECK(p.x == 3.0f);
					++travFixedHits;
					travFixedVal = c.scale;
				});

		uint32_t varTravHits = 0;
		int varTravVal = 0;
		wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.all(ecs::Pair(ecs::ChildOf, ecs::Var0))
				.all<TypedSrcObsCfg>(ecs::QueryTermOptions{}.src(ecs::Var0).trav())
				.on_each([&](const Position& p, const TypedSrcObsCfg& c) {
					CHECK(p.x == 3.0f);
					++varTravHits;
					varTravVal = c.scale;
				});

		const auto leaf = wld.add();
		wld.child(leaf, mid);
		wld.add<Position>(leaf, {3.0f, 0.0f, 0.0f});

		CHECK(travFixedHits == 1);
		CHECK(travFixedVal == 29);
		CHECK(varTravHits == 1);
		CHECK(varTravVal == 29);
	}
}

TEST_CASE("Observer - Propagated Up and Down traversal") {
	TestWorld twld;
	const auto bindRel = wld.add();
	const auto travRel = wld.add();
	const auto parentNode = wld.add();
	const auto childNode = wld.add();
	const auto boundToParent = wld.add();
	const auto boundToChild = wld.add();

	wld.add(childNode, ecs::Pair(travRel, parentNode));
	wld.add(boundToParent, ecs::Pair(bindRel, parentNode));
	wld.add(boundToChild, ecs::Pair(bindRel, childNode));

	uint32_t upDownHits = 0;
	ecs::QueryTermOptions opts{};
	opts.src(ecs::Var0).trav(travRel).trav_kind(ecs::QueryTravKind::Self | ecs::QueryTravKind::Up | ecs::QueryTravKind::Down);
	wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all(ecs::Pair(bindRel, ecs::Var0))
			.all<Position>(opts)
			.on_each([&](ecs::Iter& it) {
				upDownHits += it.size();
			});

	// Adding Position on childNode reaches boundToChild (Self) and boundToParent (Down from parentNode -> childNode).
	wld.add<Position>(childNode, {1, 2, 3});
	CHECK(upDownHits == 2);
}

namespace {
	struct MovedTargetTag {};

	enum class FixedSrcTargetAction : uint8_t { Stay, Move, DeleteInCallback, DeleteEntityEvent };

	//! Writes a fixed-source term from an observer callback and checks which entity reports OnSet.
	//! \tparam TSrc Component written on the fixed source.
	//! \param action Target lifecycle action exercised during or triggering the callback.
	template <typename TSrc>
	void test_fixed_src_write_on_set(FixedSrcTargetAction action) {
		TestWorld twld;
		(void)wld.add<MovedTargetTag>();

		const auto source = wld.add();
		wld.add<TSrc>(source, {1.0f, 1.0f, 1.0f});

		// The target owns the same component, so a write reported for the wrong entity is visible.
		const auto target = wld.add();
		wld.add<Position>(target, {1.0f, 2.0f, 3.0f});
		wld.add<TSrc>(target, {5.0f, 5.0f, 5.0f});

		cnt::darr<ecs::Entity> written;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<TSrc>().on_each([&](ecs::Iter& it) {
			auto entities = it.view<ecs::Entity>();
			GAIA_EACH(it) {
				written.push_back(entities[i]);
			}
		});

		const auto triggerEvent =
				action == FixedSrcTargetAction::DeleteEntityEvent ? ecs::ObserverEvent::OnDel : ecs::ObserverEvent::OnSet;
		wld.observer()
				.event(triggerEvent)
				.all<Position>()
				.all<TSrc&>(ecs::QueryTermOptions{}.src(source))
				.on_each([&](ecs::Iter& it) {
					it.view_any_mut<TSrc>()[0] = {2.0f, 2.0f, 2.0f};
					if (action == FixedSrcTargetAction::Move)
						wld.add<MovedTargetTag>(target);
					else if (action == FixedSrcTargetAction::DeleteInCallback)
						wld.del(target);
				});

		if (action == FixedSrcTargetAction::DeleteEntityEvent)
			wld.del(target);
		else
			wld.set<Position>(target) = {4.0f, 5.0f, 6.0f};

		if (action == FixedSrcTargetAction::DeleteInCallback || action == FixedSrcTargetAction::DeleteEntityEvent) {
			CHECK_FALSE(wld.valid(target));
		} else {
			CHECK(wld.has<MovedTargetTag>(target) == (action == FixedSrcTargetAction::Move));
			CHECK(wld.get<TSrc>(target).x == 5.0f);
		}
		CHECK(wld.get<TSrc>(source).x == 2.0f);
		CHECK(written.size() == 1);
		if (written.size() == 1)
			CHECK(written[0] == source);
	}
} // namespace

TEST_CASE("Observer - fixed source writes emit OnSet for the source") {
	SUBCASE("table, target stays") {
		test_fixed_src_write_on_set<Acceleration>(FixedSrcTargetAction::Stay);
	}
	SUBCASE("table, target moves") {
		test_fixed_src_write_on_set<Acceleration>(FixedSrcTargetAction::Move);
	}
	SUBCASE("table, target deleted in callback") {
		test_fixed_src_write_on_set<Acceleration>(FixedSrcTargetAction::DeleteInCallback);
	}
	SUBCASE("table, target deleted via OnDel") {
		test_fixed_src_write_on_set<Acceleration>(FixedSrcTargetAction::DeleteEntityEvent);
	}
	SUBCASE("sparse, target stays") {
		test_fixed_src_write_on_set<PositionSparse>(FixedSrcTargetAction::Stay);
	}
	SUBCASE("sparse, target moves") {
		test_fixed_src_write_on_set<PositionSparse>(FixedSrcTargetAction::Move);
	}
	SUBCASE("sparse, target deleted in callback") {
		test_fixed_src_write_on_set<PositionSparse>(FixedSrcTargetAction::DeleteInCallback);
	}
	SUBCASE("sparse, target deleted via OnDel") {
		test_fixed_src_write_on_set<PositionSparse>(FixedSrcTargetAction::DeleteEntityEvent);
	}
}

#if GAIA_ECS_TEST_HOOKS
TEST_CASE("Observer - propagated target cache evicts deleted entities and clears when last observer is removed") {
	TestWorld twld;

	const auto rel = wld.add();
	uint32_t delHits = 0;
	const auto obs = wld.observer()
											 .event(ecs::ObserverEvent::OnDel)
											 .all<Position>()
											 .all(ecs::Pair(rel, ecs::Var0))
											 .all<Acceleration>(ecs::QueryTermOptions{}.src(ecs::Var0).trav_self_parent(ecs::ChildOf))
											 .on_each([&](ecs::Iter& it) {
												 delHits += it.size();
											 })
											 .entity();

	constexpr uint32_t ChurnCnt = 1000;
	GAIA_FOR(ChurnCnt) {
		const auto root = wld.add();
		wld.add<Acceleration>(root, {1.0f, 0.0f, 0.0f});
		const auto child = wld.add();
		wld.add<Position>(child, {1.0f, 0.0f, 0.0f});
		wld.add(child, ecs::Pair(rel, root));
		wld.del(root);
		wld.del(child);
	}

	CHECK(delHits == ChurnCnt);
	CHECK(wld.observers().test_propagated_target_cache_size() > 0U);

	// Finalizing deleted entities must evict all dead root entries from the cache.
	wld.update();
	CHECK(wld.observers().test_propagated_target_cache_size() == 0U);

	// Populate a live entry, then delete the last observer and verify the cache clears.
	const auto liveRoot = wld.add();
	wld.add<Acceleration>(liveRoot, {2.0f, 0.0f, 0.0f});
	const auto liveChild = wld.add();
	wld.add<Position>(liveChild, {2.0f, 0.0f, 0.0f});
	wld.add(liveChild, ecs::Pair(rel, liveRoot));
	wld.del<Acceleration>(liveRoot);
	CHECK(wld.observers().test_propagated_target_cache_size() > 0U);

	wld.del(obs);
	CHECK(wld.observers().test_propagated_target_cache_size() == 0U);
}
#endif

TEST_CASE("Observer - recycled pair relation preserves live observer source-term gate") {
	TestWorld twld;

	const auto target = wld.add();
	const auto rel1 = wld.add();
	const auto src = wld.add();
	const auto child = wld.add();
	wld.add<Position>(child, {1.0f, 2.0f, 3.0f});

	uint32_t obs1Hits = 0;
	const auto obs1 = wld.observer()
												.event(ecs::ObserverEvent::OnAdd)
												.all<Position>()
												.all(ecs::Pair(rel1, target), ecs::QueryTermOptions().src(src))
												.on_each([&](ecs::Entity) {
													++obs1Hits;
												})
												.entity();

	// Attach Pair(rel1, target) to a carrier entity so World::assign_pair() creates a real pair record
	// that reaches ObserverRegistry::del() when rel1 is deleted.
	const auto carrier = wld.add();
	wld.add(carrier, ecs::Pair(rel1, target));

	// Delete rel1 and finalize so its entity id is recycled into rel2 with the same pair key.
	wld.del(rel1);
	wld.update();

	const auto rel2 = wld.add();
	CHECK(rel2.id() == rel1.id());
	CHECK(rel2 != rel1);

	uint32_t obs2Hits = 0;
	const auto obs2 = wld.observer()
												.event(ecs::ObserverEvent::OnAdd)
												.all<Position>()
												.all(ecs::Pair(rel2, target), ecs::QueryTermOptions().src(src))
												.on_each([&](ecs::Entity e) {
													if (e == child)
														++obs2Hits;
												})
												.entity();

	// Deleting obs1 after rel1's id was recycled must not drop obs2's source-term entry.
	wld.del(obs1);
	wld.update();

	wld.add(src, ecs::Pair(rel2, target));
	CHECK(obs1Hits == 0U);
	CHECK(obs2Hits == 1U);

	wld.del(obs2);
}

#endif
