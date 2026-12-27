#include "test_common.h"

namespace {
	template <uint32_t Idx>
	struct SparseTouchProbe {
		GAIA_STORAGE(Sparse);
		uint32_t value = 0;
	};

	// Large enough to overwrite chunk header/records if constructed at offset 0.
	struct SparseHeaderFill {
		GAIA_STORAGE(Sparse);
		static constexpr uint32_t Size = 512;
		uint8_t bytes[Size];

		SparseHeaderFill() {
			GAIA_FOR(Size) bytes[i] = 0xAB;
		}
	};

	template <uint32_t Idx, uint32_t Count>
	void add_sparse_touch_probes(ecs::World& world, ecs::Entity entity) {
		using Probe = SparseTouchProbe<Idx>;
		const auto& item = world.add<Probe>();
		world.add(item.entity, ecs::DontFragment);
		world.add<Probe>(entity);
		if constexpr (Idx + 1 < Count)
			add_sparse_touch_probes<Idx + 1, Count>(world, entity);
	}

	struct DontFragmentEmptyTag {
		GAIA_STORAGE(DontFragment);
	};

	struct DontFragmentEmptyTagB {
		GAIA_STORAGE(DontFragment);
	};

	template <uint32_t Idx>
	struct DontFragmentEmptyTagN {
		GAIA_STORAGE(DontFragment);
	};

	template <uint32_t Idx, uint32_t Count>
	void add_empty_dontfrag_tags(ecs::World& world, ecs::Entity entity) {
		world.add<DontFragmentEmptyTagN<Idx>>(entity);
		if constexpr (Idx + 1 < Count)
			add_empty_dontfrag_tags<Idx + 1, Count>(world, entity);
	}

	template <uint32_t Idx, uint32_t Count>
	void expect_empty_dontfrag_tags(ecs::World& world, ecs::Entity entity) {
		CHECK(world.has<DontFragmentEmptyTagN<Idx>>(entity));
		CHECK_FALSE(world.fetch(entity).pArchetype->has(world.add<DontFragmentEmptyTagN<Idx>>().entity));
		if constexpr (Idx + 1 < Count)
			expect_empty_dontfrag_tags<Idx + 1, Count>(world, entity);
	}

	struct DontFragmentPayload {
		GAIA_STORAGE(DontFragment);
		float x = 0.0f;
	};

	struct DontFragmentRuntimeLatchTag {};

	struct DontFragmentLatchAfterInstancesTag {};

#if GAIA_ENABLE_ADD_DEL_HOOKS
	thread_local uint32_t g_emptyDontFragAddHooks = 0;
	thread_local uint32_t g_emptyDontFragDelHooks = 0;
#endif

	template <uint32_t Idx, uint32_t Count>
	void write_sparse_touch_probes(ecs::Iter& it) {
		using Probe = SparseTouchProbe<Idx>;
		auto view = it.view_any_mut<Probe>();
		if constexpr (Idx < ecs::ChunkHeader::MAX_COMPONENTS) {
			CHECK(view.size() == 1);
			view[0].value = Idx + 1;
		} else {
			CHECK(view.size() == 0);
			if (view.size() != 0)
				view[0].value = Idx + 1;
		}

		if constexpr (Idx + 1 < Count)
			write_sparse_touch_probes<Idx + 1, Count>(it);
	}

	void collect_iter_entities(ecs::Query& query, cnt::darray<ecs::Entity>& out, uint32_t& callbackCnt) {
		callbackCnt = 0;
		out.clear();
		query.each([&](ecs::Iter& it) {
			++callbackCnt;
			CHECK(it.size() > 0);
			const auto entities = it.entity_rows();
			GAIA_EACH(it) {
				out.push_back(entities[i]);
			}
		});
	}

	void expect_iter_entities(ecs::Query& query, std::initializer_list<ecs::Entity> expected) {
		cnt::darray<ecs::Entity> actual;
		uint32_t callbacks = 0;
		collect_iter_entities(query, actual, callbacks);
		CHECK(query.count() == (uint32_t)expected.size());
		CHECK(actual.size() == expected.size());
		for (const auto exp: expected) {
			bool found = false;
			for (const auto got: actual) {
				if (got != exp)
					continue;
				found = true;
				break;
			}
			CHECK(found);
		}
	}

	void collect_ids(
			const ecs::World& world, ecs::Entity entity, cnt::darray<ecs::Entity>& out, ecs::EntityIdOptions options = {}) {
		out.clear();
		world.ids(
				entity,
				[&](ecs::Entity id) {
					out.push_back(id);
				},
				options);
	}

	GAIA_NODISCARD bool contains_id(const cnt::darray<ecs::Entity>& ids, ecs::Entity id) {
		return core::get_index(ids, id) != gaia::BadIndex;
	}

	void expect_unique_ids(const cnt::darray<ecs::Entity>& ids) {
		GAIA_FOR_((uint32_t)ids.size(), idx) {
			GAIA_FOR2_(idx + 1, (uint32_t)ids.size(), other) {
				CHECK(ids[idx] != ids[other]);
			}
		}
	}

	struct OverAlignedTag {};
	struct OverAlignedByte {
		uint8_t value;
	};
	struct alignas(16) OverAligned16 {
		float x, y, z, w;
	};
	GAIA_MSVC_WARNING_PUSH()
	GAIA_MSVC_WARNING_DISABLE(4324)
	struct alignas(64) OverAligned64 {
		uint32_t value;
	};
	struct alignas(std::max_align_t) OverAlignedSparse {
		GAIA_STORAGE(Sparse);
		uint32_t value;
	};
	GAIA_MSVC_WARNING_POP()

	bool is_aligned_to(const void* ptr, uintptr_t alig) {
		return (uintptr_t)ptr % alig == 0;
	}

	void expect_unique_direct_ids(const ecs::World& world, ecs::Entity entity, const cnt::darray<ecs::Entity>& ids) {
		expect_unique_ids(ids);
		GAIA_FOR_((uint32_t)ids.size(), idx) {
			CHECK(world.has_direct(entity, ids[idx]));
		}
	}
} // namespace

TEST_CASE("Bare Requires prevents direct trait removal") {
	TestWorld twld;

	const auto requiredTrait = wld.add();
	const auto removableTrait = wld.add();
	const auto entity = wld.add();
	wld.add(requiredTrait, ecs::Requires);
	wld.add(entity, requiredTrait);
	wld.add(entity, removableTrait);

	wld.del(entity, requiredTrait);
	wld.del(entity, removableTrait);
	CHECK(wld.has_direct(entity, requiredTrait));
	CHECK_FALSE(wld.has_direct(entity, removableTrait));
}

TEST_CASE("Bare Requires deletion check ignores unassigned pairs") {
	TestWorld twld;

	const auto relation = wld.add();
	const auto target = wld.add();
	const auto entity = wld.add();
	wld.del(entity, ecs::Pair(relation, target));

	CHECK(wld.has(entity));
}

TEST_CASE("Sparse storage traits carry Requires") {
	SparseTestWorld twld;

	CHECK(wld.has_direct(ecs::Sparse, ecs::Requires));
	CHECK(wld.has_direct(ecs::DontFragment, ecs::Requires));
}

TEST_CASE("Required DontFragment cannot be removed from a relation") {
	SparseTestWorld twld;

	const auto relation = wld.add();
	wld.add(relation, ecs::Exclusive);
	wld.add(relation, ecs::DontFragment);
	wld.del(relation, ecs::DontFragment);
	CHECK(wld.has_direct(relation, ecs::DontFragment));
}

TEST_CASE("Sparse DontFragment component and non-fragmenting relation storage") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);
	wld.del(compItem.entity, ecs::DontFragment);
	CHECK(wld.has(compItem.entity, ecs::DontFragment));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<PositionSparse>(e);
	CHECK(wld.has<PositionSparse>(e));
	CHECK(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);

	{
		auto pos = wld.set<PositionSparse>(e);
		pos = {1.0f, 2.0f, 3.0f};
	}

	const auto& posConst = wld.get<PositionSparse>(e);
	CHECK(posConst.x == doctest::Approx(1.0f));
	CHECK(posConst.y == doctest::Approx(2.0f));
	CHECK(posConst.z == doctest::Approx(3.0f));

	wld.del<PositionSparse>(e);
	CHECK_FALSE(wld.has<PositionSparse>(e));
	CHECK_FALSE(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Sparse storage - table transitions do not construct sparse payloads in chunk headers") {
	auto expect_sparse_fill = [](const ecs::World& world, ecs::Entity entity) {
		CHECK(world.valid(entity));
		CHECK(world.has<SparseHeaderFill>(entity));
		const auto& fill = world.get<SparseHeaderFill>(entity);
		CHECK(fill.bytes[0] == 0xAB);
		CHECK(fill.bytes[SparseHeaderFill::Size - 1] == 0xAB);
	};

	SUBCASE("Sparse first then later table extension") {
		TestWorld twld;
		(void)wld.add<SparseHeaderFill>();
		(void)wld.add<Position>();
		(void)wld.add<Acceleration>();
		const auto e = wld.add();

		wld.add<SparseHeaderFill>(e);
		expect_sparse_fill(wld, e);

		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
		expect_sparse_fill(wld, e);
		CHECK(wld.get<Position>(e).x == doctest::Approx(1.0f));
		CHECK(wld.get<Position>(e).z == doctest::Approx(3.0f));

		wld.add<Acceleration>(e, {4.0f, 5.0f, 6.0f});
		expect_sparse_fill(wld, e);
		CHECK(wld.get<Position>(e).y == doctest::Approx(2.0f));
		CHECK(wld.get<Acceleration>(e).y == doctest::Approx(5.0f));
	}

	SUBCASE("Table components then sparse") {
		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<Acceleration>();
		(void)wld.add<SparseHeaderFill>();
		const auto e = wld.add();

		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
		wld.add<Acceleration>(e, {4.0f, 5.0f, 6.0f});
		wld.add<SparseHeaderFill>(e);

		expect_sparse_fill(wld, e);
		CHECK(wld.valid(e));
		CHECK(wld.get<Position>(e).x == doctest::Approx(1.0f));
		CHECK(wld.get<Acceleration>(e).z == doctest::Approx(6.0f));
	}
}

TEST_CASE("Sparse storage - tag queries stay consistent through archetype churn") {
	TestWorld twld;
	(void)wld.add<Empty>();
	(void)wld.add<Position>();
	(void)wld.add<SparseHeaderFill>();

	uint32_t rounds = 16;
	uint32_t batchSize = 64;
	SUBCASE("Ordinary archetype cache") {}
	SUBCASE("Flattened chunk cache") {
		rounds = 2;
		batchSize = 2048;
	}

	cnt::sarray<ecs::Entity, 11> shapeTags;
	for (uint32_t i = 0; i < shapeTags.size(); ++i)
		shapeTags[i] = wld.add();
	cnt::darray<ecs::Entity> live;
	auto retained = wld.query().all<Empty>();
	auto uncached = wld.uquery().all<Empty>();

	auto checkQuery = [&](ecs::Query& query) {
		uint32_t expected = 0;
		for (uint32_t i = 0; i < live.size(); ++i) {
			if (wld.has<Empty>(live[i]) && wld.enabled(live[i]))
				++expected;
		}

		uint32_t count = 0;
		query.each([&](ecs::Entity entity) {
			CHECK(entity != ecs::Core);
			const bool valid = wld.valid(entity);
			CHECK(valid);
			if (!valid)
				return;
			CHECK(wld.has<Empty>(entity));
			CHECK(wld.enabled(entity));
			const bool hasPosition = wld.has<Position>(entity);
			CHECK(hasPosition);
			if (hasPosition)
				CHECK(wld.get<Position>(entity).x == doctest::Approx((float)entity.id()));
			++count;
		});
		CHECK(count == expected);
		CHECK(query.count() == expected);
		CHECK(query.empty() == (expected == 0));

		count = 0;
		query.each([&](ecs::Iter& it) {
			const auto entities = it.view<ecs::Entity>();
			for (uint32_t i = 0; i < it.size(); ++i) {
				CHECK(entities[i] != ecs::Core);
				CHECK(wld.has<Empty>(entities[i]));
				++count;
			}
		});
		CHECK(count == expected);
	};
	auto check = [&]() {
		checkQuery(retained);
		checkQuery(uncached);
		auto fresh = wld.query().all<Empty>();
		checkQuery(fresh);
	};

	check();
	for (uint32_t round = 0; round < rounds; ++round) {
		for (uint32_t i = 0; i < batchSize; ++i) {
			const auto entity = wld.add();
			live.push_back(entity);
			if ((i & 1) == 0)
				wld.add<SparseHeaderFill>(entity);
			wld.add<Empty>(entity);
			wld.add<Position>(entity, {(float)entity.id(), 2.0f, 3.0f});
			for (uint32_t bit = 0; bit < shapeTags.size(); ++bit) {
				if ((i & (1U << bit)) != 0)
					wld.add(entity, shapeTags[bit]);
			}
			if ((i & 1) != 0)
				wld.add<SparseHeaderFill>(entity);
		}
		check();

		for (uint32_t i = 0; i < live.size(); ++i) {
			if ((i & 3) == 0)
				wld.del<Empty>(live[i]);
			if ((i & 3) == 1)
				wld.enable(live[i], false);
		}
		check();

		for (uint32_t i = 0; i < live.size(); ++i)
			wld.del(live[i]);
		live.clear();
		check();
		// Expire empty chunks and archetypes while the queries retain their previous matches.
		for (uint32_t tick = 0; tick < 32; ++tick)
			wld.frame_cleanup();
		check();
	}
}

TEST_CASE("Sparse DontFragment relationship payload stays outside archetype storage") {
	SparseTestWorld twld;

	const auto& relationItem = wld.add<PositionSparse>();
	wld.add(relationItem.entity, ecs::Exclusive);
	wld.add(relationItem.entity, ecs::DontFragment);

	const auto target = wld.add();
	const auto otherTarget = wld.add();
	const auto pair = ecs::Pair(relationItem.entity, target);
	const auto otherPair = ecs::Pair(relationItem.entity, otherTarget);
	const auto entity = wld.add();
	const auto* pArchetypeBefore = wld.fetch(entity).pArchetype;

	wld.add<PositionSparse>(entity, pair, {1.0f, 2.0f, 3.0f});
	const auto* pPayloadBefore = wld.get_raw(entity, pair).data;
	CHECK(wld.fetch(entity).pArchetype == pArchetypeBefore);
	CHECK(wld.has(entity, pair));
	CHECK(wld.get<PositionSparse>(entity, pair).y == doctest::Approx(2.0f));
	CHECK(wld.query().all(pair).count() == 1);

	const auto raw = wld.get_raw(entity, pair);
	CHECK(raw.valid());
	if (raw.valid()) {
		CHECK(raw.size == sizeof(PositionSparse));
		CHECK(((const PositionSparse*)raw.data)->z == doctest::Approx(3.0f));
	}

	// The relationship payload is not a chunk column, so unrelated archetype moves do not relocate it.
	wld.add<Rotation>(entity, {4.0f, 5.0f, 6.0f, 0.0f});
	CHECK(wld.fetch(entity).pArchetype != pArchetypeBefore);
	CHECK(wld.get_raw(entity, pair).data == pPayloadBefore);

	// Replacing an exclusive target removes the old exact-pair payload before constructing the new one.
	wld.add<PositionSparse>(entity, otherPair, {7.0f, 8.0f, 9.0f});
	CHECK_FALSE(wld.has(entity, pair));
	CHECK_FALSE(wld.get_raw(entity, pair).valid());
	CHECK(wld.has(entity, otherPair));
	CHECK(wld.get<PositionSparse>(entity, otherPair).x == doctest::Approx(7.0f));

	const auto copy = wld.copy(entity);
	CHECK(wld.has(copy, otherPair));
	CHECK(wld.get<PositionSparse>(copy, otherPair).z == doctest::Approx(9.0f));

	wld.del(entity, otherPair);
	CHECK_FALSE(wld.has(entity, otherPair));
	CHECK_FALSE(wld.get_raw(entity, otherPair).valid());
	CHECK(wld.has(copy, otherPair));
}

TEST_CASE("Sparse relationship payload keeps exact pair stores independent") {
	SparseTestWorld twld;

	const auto& relationItem = wld.add<PositionSparse>();
	const auto targetA = wld.add();
	const auto targetB = wld.add();
	const auto pairA = ecs::Pair(relationItem.entity, targetA);
	const auto pairB = ecs::Pair(relationItem.entity, targetB);
	const auto entity = wld.add();

	wld.add<PositionSparse>(entity, pairA, {1.0f, 2.0f, 3.0f});
	wld.add<PositionSparse>(entity, pairB, {4.0f, 5.0f, 6.0f});

	CHECK(wld.has(entity, pairA));
	CHECK(wld.has(entity, pairB));
	CHECK(wld.get<PositionSparse>(entity, pairA).x == doctest::Approx(1.0f));
	CHECK(wld.get<PositionSparse>(entity, pairB).x == doctest::Approx(4.0f));
	CHECK(wld.get_raw(entity, pairA).data != wld.get_raw(entity, pairB).data);
	CHECK(wld.query().all(pairA).count() == 1);
	CHECK(wld.query().all(pairB).count() == 1);

	wld.del(entity, pairA);
	CHECK_FALSE(wld.has(entity, pairA));
	CHECK_FALSE(wld.get_raw(entity, pairA).valid());
	CHECK(wld.has(entity, pairB));
	CHECK(wld.get<PositionSparse>(entity, pairB).z == doctest::Approx(6.0f));
	CHECK(wld.sparse_component_store<PositionSparse>((ecs::Entity)pairB) != nullptr);
	wld.add<PositionSparse>(entity, pairA, {10.0f, 11.0f, 12.0f});

	wld.del(targetB);
	wld.update();
	CHECK_FALSE(wld.has(entity, pairB));
	const auto* pPairStore = wld.sparse_component_store<PositionSparse>((ecs::Entity)pairB);
	const bool payloadRemoved = pPairStore == nullptr || !pPairStore->has(entity);
	CHECK(payloadRemoved);
	CHECK(wld.has(entity, pairA));
	CHECK(wld.get<PositionSparse>(entity, pairA).x == doctest::Approx(10.0f));
}

TEST_CASE("Typed sparse mutable views reject touched-term capacity exhaustion") {
	TestWorld twld;

	constexpr uint32_t ProbeCount = ecs::ChunkHeader::MAX_COMPONENTS + 1;
	const auto entity = wld.add();
	wld.add<Position>(entity);
	add_sparse_touch_probes<0, ProbeCount>(wld, entity);

	wld.query().all<Position>().each([&](ecs::Iter& it) {
		write_sparse_touch_probes<0, ProbeCount>(it);
	});

	CHECK(
			wld.get<SparseTouchProbe<ecs::ChunkHeader::MAX_COMPONENTS - 1>>(entity).value ==
			ecs::ChunkHeader::MAX_COMPONENTS);
	CHECK(wld.get<SparseTouchProbe<ecs::ChunkHeader::MAX_COMPONENTS>>(entity).value == 0);
}

TEST_CASE("Builder handles sticky traits and non-fragmenting relation ids") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.build(compItem.entity).add(ecs::DontFragment).del(ecs::DontFragment).add(ecs::Sparse).del(ecs::Sparse);
	CHECK(wld.has(compItem.entity, ecs::DontFragment));
	CHECK(wld.has(compItem.entity, ecs::Sparse));
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Sparse);

	const auto parent = wld.add();
	const auto child = wld.add();
	const auto* pArchetypeBefore = wld.fetch(child).pArchetype;

	wld.build(child).add(ecs::Pair(ecs::Parent, parent));
	CHECK(wld.has(ecs::Pair(ecs::Parent, parent)));
	CHECK(wld.target(child, ecs::Parent) == parent);
	CHECK(wld.fetch(child).pArchetype == pArchetypeBefore);

	wld.build(child).add(ecs::Pair(ecs::Parent, parent));
	CHECK(wld.has(ecs::Pair(ecs::Parent, parent)));
	CHECK(wld.target(child, ecs::Parent) == parent);
	CHECK(wld.fetch(child).pArchetype == pArchetypeBefore);

	wld.build(child).del(ecs::Pair(ecs::Parent, parent));
	CHECK_FALSE(wld.has(child, ecs::Pair(ecs::Parent, parent)));
	CHECK(wld.fetch(child).pArchetype == pArchetypeBefore);
}

TEST_CASE("Sparse DontFragment component runtime object add with value") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	const auto e = wld.add();
	wld.add(e, compItem.entity, PositionSparse{4.0f, 5.0f, 6.0f});

	CHECK(wld.has<PositionSparse>(e));
	CHECK(wld.has(e, compItem.entity));

	const auto& pos = wld.get<PositionSparse>(e);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));
}

TEST_CASE("Sparse DontFragment component direct query terms are evaluated as entity filters") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	const auto eA = wld.add();
	const auto eB = wld.add();
	const auto eC = wld.add();

	wld.add<Position>(eA);
	wld.add<Position>(eB);
	wld.add<Position>(eC);
	wld.add<Scale>(eC);

	wld.add<PositionSparse>(eA);

	auto qAll = wld.query().all<Position>().all<PositionSparse>();
	CHECK(qAll.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	CHECK(qAll.count() == 1);
	expect_exact_entities(qAll, {eA});
	expect_iter_entities(qAll, {eA});

	auto qNo = wld.query().all<Position>().no<PositionSparse>();
	CHECK(qNo.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::General);
	CHECK((qNo.test_iter_plan().flags & ecs::detail::QueryImpl::QueryPlanFlag_EntityFilter) != 0);
	CHECK(qNo.count() == 2);
	expect_exact_entities(qNo, {eB, eC});
	expect_iter_entities(qNo, {eB, eC});

	auto qOr = wld.query().or_<PositionSparse>().or_<Scale>();
	CHECK(qOr.count() == 2);
	expect_exact_entities(qOr, {eA, eC});
	expect_iter_entities(qOr, {eA, eC});
}

TEST_CASE("Iter each splits DontFragment entity-filter ranges and keeps views aligned") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	constexpr uint32_t N = 80;
	cnt::darray<ecs::Entity> entities;
	entities.reserve(N);
	GAIA_FOR(N) {
		const auto e = wld.add();
		wld.add<Position>(e, {(float)i, (float)i, 0.0f});
		if ((i & 1U) == 0U)
			wld.add<PositionSparse>(e);
		entities.push_back(e);
	}

	auto qNo = wld.query().all<Position>().no<PositionSparse>();
	CHECK(qNo.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::General);
	CHECK(qNo.count() == N / 2);

	uint32_t callbacks = 0;
	uint32_t hits = 0;
	qNo.each([&](ecs::Iter& it) {
		++callbacks;
		CHECK(it.size() > 0);
		const auto rows = it.entity_rows();
		const auto positions = it.view<Position>();
		GAIA_EACH(it) {
			++hits;
			uint32_t entIdx = N;
			for (uint32_t e = 0; e < N; ++e) {
				if (entities[e] != rows[i])
					continue;
				entIdx = e;
				break;
			}
			CHECK(entIdx < N);
			CHECK((entIdx & 1U) == 1U);
			CHECK(positions[i].x == doctest::Approx((float)entIdx));
			CHECK_FALSE(wld.has<PositionSparse>(rows[i]));
		}
	});
	CHECK(hits == N / 2);
	CHECK(callbacks == N / 2);

	qNo.each([&](ecs::Iter& it) {
		auto positions = it.view_mut<Position>();
		GAIA_EACH(it) {
			positions[i].x += 100.0f;
		}
	});
	GAIA_FOR(N) {
		const auto x = wld.get<Position>(entities[i]).x;
		if ((i & 1U) == 0U)
			CHECK(x == doctest::Approx((float)i));
		else
			CHECK(x == doctest::Approx((float)i + 100.0f));
	}

	wld.enable(entities[1], false);
	CHECK(qNo.count() == N / 2 - 1);
	uint32_t enabledHits = 0;
	qNo.each([&](ecs::Iter& it) {
		const auto rows = it.entity_rows();
		GAIA_EACH(it) {
			++enabledHits;
			CHECK(rows[i] != entities[1]);
			CHECK_FALSE(wld.has<PositionSparse>(rows[i]));
		}
	});
	CHECK(enabledHits == N / 2 - 1);

	auto qAllMarked = wld.query().all<Position>().all<PositionSparse>();
	CHECK(qAllMarked.count() == N / 2);
	cnt::darray<ecs::Entity> marked;
	uint32_t markedCallbacks = 0;
	collect_iter_entities(qAllMarked, marked, markedCallbacks);
	CHECK(marked.size() == N / 2);
	CHECK(markedCallbacks == N / 2);
	for (const auto e: marked)
		CHECK(wld.has<PositionSparse>(e));

	auto qEmpty = wld.query().all<Position>().no<PositionSparse>().all<Scale>();
	uint32_t emptyCallbacks = 0;
	qEmpty.each([&](ecs::Iter& it) {
		++emptyCallbacks;
		(void)it;
	});
	CHECK(qEmpty.count() == 0);
	CHECK(emptyCallbacks == 0);
}

TEST_CASE("System Iter each respects DontFragment entity filters") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	const auto eA = wld.add();
	const auto eB = wld.add();
	wld.add<Position>(eA, {1.0f, 0.0f, 0.0f});
	wld.add<Position>(eB, {2.0f, 0.0f, 0.0f});
	wld.add<PositionSparse>(eA);

	uint32_t hits = 0;
	float sum = 0.0f;
	wld.system().all<Position>().no<PositionSparse>().on_each([&](ecs::Iter& it) {
		const auto rows = it.entity_rows();
		const auto positions = it.view<Position>();
		GAIA_EACH(it) {
			++hits;
			sum += positions[i].x;
			CHECK(rows[i] == eB);
			CHECK_FALSE(wld.has<PositionSparse>(rows[i]));
		}
	});
	wld.update();
	CHECK(hits == 1);
	CHECK(sum == doctest::Approx(2.0f));
}

TEST_CASE("Sparse DontFragment typed callbacks bind direct payloads per entity") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	const auto eA = wld.add();
	const auto eB = wld.add();
	const auto eC = wld.add();
	for (const auto entity: {eA, eB, eC})
		wld.add<Position>(entity, {1.0f, 2.0f, 3.0f});

	auto q = wld.query().all<Position&>().all<PositionSparse&>();
	uint32_t hits = 0;
	q.each([&](Position& pos, PositionSparse& sparse) {
		pos.x += sparse.x;
		sparse.y += 10.0f;
		++hits;
	});
	CHECK(hits == 0);

	wld.add<PositionSparse>(eA, {4.0f, 5.0f, 6.0f});
	wld.add<PositionSparse>(eC, {7.0f, 8.0f, 9.0f});

	q.each([&](Position& pos, PositionSparse& sparse) {
		pos.x += sparse.x;
		sparse.y += 10.0f;
		++hits;
	});
	CHECK(hits == 2);
	CHECK(wld.get<Position>(eA).x == doctest::Approx(5.0f));
	CHECK(wld.get<Position>(eB).x == doctest::Approx(1.0f));
	CHECK(wld.get<Position>(eC).x == doctest::Approx(8.0f));
	CHECK(wld.get<PositionSparse>(eA).y == doctest::Approx(15.0f));
	CHECK(wld.get<PositionSparse>(eC).y == doctest::Approx(18.0f));

	float sum = 0.0f;
	wld.query().all<PositionSparse>().each([&](const PositionSparse& sparse) {
		sum += sparse.x;
	});
	CHECK(sum == doctest::Approx(11.0f));
}

TEST_CASE("Typed systems bind sparse callback payloads per run") {
	SUBCASE("Fragmenting") {
		SparseTestWorld twld;
		uint32_t hits = 0;
		wld.system().all<PositionSparse&>().on_each([&](PositionSparse& sparse) {
			sparse.x += 4.0f;
			++hits;
		});
		wld.systems_run();
		CHECK(hits == 0);

		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});
		wld.systems_run();
		CHECK(hits == 1);
		CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(5.0f));

		wld.del<PositionSparse>(entity);
		wld.systems_run();
		CHECK(hits == 1);

		wld.add<PositionSparse>(entity, {2.0f, 3.0f, 4.0f});
		wld.systems_run();
		CHECK(hits == 2);
		CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(6.0f));
	}

	SUBCASE("DontFragment") {
		SparseTestWorld twld;
		const auto& compItem = wld.add<PositionSparse>();
		wld.add(compItem.entity, ecs::DontFragment);
		uint32_t hits = 0;
		wld.system().all<PositionSparse&>().on_each([&](PositionSparse& sparse) {
			sparse.x += 4.0f;
			++hits;
		});
		wld.systems_run();
		CHECK(hits == 0);

		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});
		wld.systems_run();
		CHECK(hits == 1);
		CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(5.0f));

		wld.del<PositionSparse>(entity);
		wld.systems_run();
		CHECK(hits == 1);

		wld.add<PositionSparse>(entity, {2.0f, 3.0f, 4.0f});
		wld.systems_run();
		CHECK(hits == 2);
		CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(6.0f));
	}
}

TEST_CASE("Mutable sparse iterator views keep inherited rows stable and notify after writes") {
	SparseTestWorld twld;

	const auto parent = wld.add();
	wld.add<PositionSparse>(parent, {100.0f, 0.0f, 0.0f});
	const auto sparseId = wld.add<PositionSparse>().entity;
	wld.add(sparseId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto direct = wld.add();
	wld.add<Position>(direct);
	wld.add<PositionSparse>(direct, {1.0f, 0.0f, 0.0f});

	constexpr uint32_t ChildCount = 3;
	ecs::Entity children[ChildCount];
	GAIA_FOR(ChildCount) {
		children[i] = wld.add();
		wld.add<Position>(children[i]);
		wld.as(children[i], parent);
		CHECK_FALSE(wld.has_direct(children[i], sparseId));
	}

	uint32_t setHits = 0;
	const auto observer = wld.observer()
														.event(ecs::ObserverEvent::OnSet)
														.all<PositionSparse>()
														.on_each([&](ecs::Entity entity) {
															CHECK(entity != parent);
															CHECK(wld.get<PositionSparse>(entity).x >= 10.0f);
															++setHits;
														})
														.entity();
	(void)observer;

	wld.query().all<Position>().all<PositionSparse&>().each([&](ecs::Iter& it) {
		const auto entities = it.view<ecs::Entity>();
		auto sparse = it.view_any_mut<PositionSparse>();
		GAIA_EACH(it) {
			if (entities[i] == direct)
				sparse[i].x = 11.0f;
			else
				sparse[i].x = 200.0f + (float)i;
		}
	});

	CHECK(setHits == ChildCount + 1);
	CHECK(wld.get<PositionSparse>(direct).x == doctest::Approx(11.0f));
	CHECK(wld.get<PositionSparse>(parent).x == doctest::Approx(100.0f));
	GAIA_FOR(ChildCount) {
		CHECK(wld.has_direct(children[i], sparseId));
		CHECK(wld.get<PositionSparse>(children[i]).x >= 200.0f);
	}
}

TEST_CASE("Sparse DontFragment component can change directly during serial query iteration") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	const auto eA = wld.add();
	const auto eB = wld.add();
	const auto eC = wld.add();
	wld.add<Position>(eA);
	wld.add<Position>(eB);
	wld.add<Position>(eC);
	wld.add<PositionSparse>(eC, {9.0f, 10.0f, 11.0f});

	const auto* pArchetypeA = wld.fetch(eA).pArchetype;
	const auto* pArchetypeB = wld.fetch(eB).pArchetype;
	const auto* pArchetypeC = wld.fetch(eC).pArchetype;

	uint32_t hits = 0;
	wld.query().all<Position>().each([&](ecs::Iter& it) {
		const auto entities = it.view<ecs::Entity>();
		GAIA_EACH(it) {
			const auto entity = entities[i];
			if (entity == eA) {
				wld.add<PositionSparse>(entity);
			} else if (entity == eB) {
				wld.add<PositionSparse>(entity, {4.0f, 5.0f, 6.0f});
			} else if (entity == eC) {
				wld.del<PositionSparse>(entity);
			}
			++hits;
		}
	});

	CHECK(hits == 3);
	CHECK(wld.has<PositionSparse>(eA));
	CHECK(wld.has<PositionSparse>(eB));
	CHECK_FALSE(wld.has<PositionSparse>(eC));
	CHECK(wld.fetch(eA).pArchetype == pArchetypeA);
	CHECK(wld.fetch(eB).pArchetype == pArchetypeB);
	CHECK(wld.fetch(eC).pArchetype == pArchetypeC);

	const auto& posB = wld.get<PositionSparse>(eB);
	CHECK(posB.x == doctest::Approx(4.0f));
	CHECK(posB.y == doctest::Approx(5.0f));
	CHECK(posB.z == doctest::Approx(6.0f));
}

TEST_CASE("Entity-seed each commits iterator command buffers") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);
	(void)wld.add<Scale>();

	const auto eKeep = wld.add();
	const auto eDrop = wld.add();
	const auto eAdd = wld.add();
	wld.add<PositionSparse>(eKeep, {1.0f, 2.0f, 3.0f});
	wld.add<PositionSparse>(eDrop, {4.0f, 5.0f, 6.0f});
	wld.add<PositionSparse>(eAdd, {7.0f, 8.0f, 9.0f});

	auto q = wld.query().all<PositionSparse>();
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);

	q.each([&](ecs::Iter& it) {
		const auto entities = it.view<ecs::Entity>();
		auto& cb = it.cmd_buffer_st();
		GAIA_EACH(it) {
			const auto entity = entities[i];
			if (entity == eDrop)
				cb.del<PositionSparse>(entity);
			else if (entity == eAdd)
				cb.add<Scale>(entity, {1.0f, 2.0f, 3.0f});
		}
	});

	CHECK(wld.has<PositionSparse>(eKeep));
	CHECK_FALSE(wld.has<PositionSparse>(eDrop));
	CHECK(wld.has<PositionSparse>(eAdd));
	CHECK(wld.has<Scale>(eAdd));
	CHECK_FALSE(wld.has<Scale>(eKeep));
	CHECK_FALSE(wld.has<Scale>(eDrop));

	uint32_t n = 0;
	wld.query().all<PositionSparse>().each([&](ecs::Entity) {
		++n;
	});
	CHECK(n == 2);

	const auto eSet = wld.add();
	wld.add<PositionSparse>(eSet, {1.0f, 2.0f, 3.0f});

	auto qWrite = wld.query().all<PositionSparse&>();
	CHECK(qWrite.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	qWrite.each([&](ecs::Iter& it) {
		const auto entities = it.view<ecs::Entity>();
		auto& cb = it.cmd_buffer_st();
		GAIA_EACH(it) {
			if (entities[i] == eSet)
				cb.set<PositionSparse>(entities[i], {10.0f, 11.0f, 12.0f});
		}
	});

	const auto& pos = wld.get<PositionSparse>(eSet);
	CHECK(pos.x == doctest::Approx(10.0f));
	CHECK(pos.y == doctest::Approx(11.0f));
	CHECK(pos.z == doctest::Approx(12.0f));
}

TEST_CASE("Compile-time sparse component uses sparse storage and still fragments") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	CHECK(wld.has(compItem.entity, ecs::Sparse));
	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<PositionSparse>(e, {1.0f, 2.0f, 3.0f});
	CHECK(wld.has<PositionSparse>(e));
	CHECK(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(compItem.entity));

	auto q = wld.query().all<PositionSparse&>();
	uint32_t hits = 0;
	q.each([&](PositionSparse& pos) {
		pos.x += 1.0f;
		++hits;
	});
	CHECK(hits == 1);
	CHECK(wld.get<PositionSparse>(e).x == doctest::Approx(2.0f));

	wld.del<PositionSparse>(e);
	CHECK_FALSE(wld.has<PositionSparse>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Sparse component default add still makes direct storage") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<PositionSparse>(e);
	CHECK(wld.has<PositionSparse>(e));
	CHECK(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(compItem.entity));

	{
		auto pos = wld.set<PositionSparse>(e);
		pos = {2.0f, 3.0f, 4.0f};
	}

	const auto& pos = wld.get<PositionSparse>(e);
	CHECK(pos.x == doctest::Approx(2.0f));
	CHECK(pos.y == doctest::Approx(3.0f));
	CHECK(pos.z == doctest::Approx(4.0f));
}

TEST_CASE("Compile-time table component storage is authoritative") {
	TestWorld twld;

	const auto& compItem = wld.add<Position>();
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.has(compItem.entity, ecs::Sparse));

	wld.add(compItem.entity, ecs::Sparse);
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.has(compItem.entity, ecs::Sparse));
	CHECK_FALSE(wld.component_uses_sparse_storage(compItem.entity));
	wld.add(compItem.entity, ecs::DontFragment);
	CHECK_FALSE(wld.has(compItem.entity, ecs::DontFragment));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	CHECK(wld.has<Position>(e));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(compItem.entity));

	const auto& pos = wld.get<Position>(e);
	CHECK(pos.x == doctest::Approx(1.0f));
	CHECK(pos.y == doctest::Approx(2.0f));
	CHECK(pos.z == doctest::Approx(3.0f));
}

TEST_CASE("Compile-time DontFragment empty tag stays outside archetype identity") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentEmptyTag>();
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK(compItem.comp.size() == 0);
	CHECK(wld.has(compItem.entity, ecs::DontFragment));
	CHECK_FALSE(wld.has(compItem.entity, ecs::Sparse));
	CHECK_FALSE(wld.component_uses_sparse_storage(compItem.entity));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<DontFragmentEmptyTag>(e);
	CHECK(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(e).pArchetype->has(compItem.entity));

	auto q = wld.query().all<DontFragmentEmptyTag>();
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {e});

	wld.del<DontFragmentEmptyTag>(e);
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(e));
	CHECK_FALSE(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK(q.count() == 0);

	wld.add<DontFragmentEmptyTag>(e);
	wld.build(e).del<DontFragmentEmptyTag>();
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Compile-time DontFragment AoS payload uses sparse non-fragmenting storage") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentPayload>();
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Sparse);
	CHECK(wld.has(compItem.entity, ecs::DontFragment));
	CHECK(wld.has(compItem.entity, ecs::Sparse));
	CHECK(wld.component_uses_sparse_storage(compItem.entity));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<DontFragmentPayload>(e, {4.0f});
	CHECK(wld.has<DontFragmentPayload>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(e).pArchetype->has(compItem.entity));
	CHECK(wld.get<DontFragmentPayload>(e).x == doctest::Approx(4.0f));

	{
		auto payload = wld.set<DontFragmentPayload>(e);
		payload.x = 8.0f;
	}
	CHECK(wld.get<DontFragmentPayload>(e).x == doctest::Approx(8.0f));

	wld.del<DontFragmentPayload>(e);
	CHECK_FALSE(wld.has<DontFragmentPayload>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Runtime DontFragment latches on a fresh empty typed tag") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentRuntimeLatchTag>();
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.has(compItem.entity, ecs::DontFragment));
	CHECK_FALSE(wld.has(compItem.entity, ecs::Sparse));

	wld.add(compItem.entity, ecs::DontFragment);
	CHECK(wld.has(compItem.entity, ecs::DontFragment));
	CHECK(compItem.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.component_uses_sparse_storage(compItem.entity));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, compItem.entity);
	CHECK(wld.has<DontFragmentRuntimeLatchTag>(e));
	CHECK(wld.has(e, compItem.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(e).pArchetype->has(compItem.entity));

	auto q = wld.query().all<DontFragmentRuntimeLatchTag>();
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {e});

	wld.del(e, compItem.entity);
	CHECK_FALSE(wld.has<DontFragmentRuntimeLatchTag>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Runtime DontFragment latches on a fresh empty runtime tag") {
	TestWorld twld;

	const auto& runtimeComp =
			add_runtime_component(wld, "Runtime_Empty_DontFragment_Tag", 0, ecs::DataStorageType::Table, 1);
	CHECK(runtimeComp.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.has(runtimeComp.entity, ecs::DontFragment));

	wld.add(runtimeComp.entity, ecs::DontFragment);
	CHECK(wld.has(runtimeComp.entity, ecs::DontFragment));
	CHECK(runtimeComp.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.component_uses_sparse_storage(runtimeComp.entity));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, runtimeComp.entity);
	CHECK(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(e).pArchetype->has(runtimeComp.entity));

	auto q = wld.query().all(runtimeComp.entity);
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {e});

	wld.del(e, runtimeComp.entity);
	CHECK_FALSE(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Runtime DontFragment does not latch on an empty tag that already has instances") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentLatchAfterInstancesTag>();
	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<DontFragmentLatchAfterInstancesTag>(e);
	CHECK(wld.has<DontFragmentLatchAfterInstancesTag>(e));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(compItem.entity));

	wld.add(compItem.entity, ecs::DontFragment);
	CHECK_FALSE(wld.has(compItem.entity, ecs::DontFragment));
	CHECK(wld.fetch(e).pArchetype->has(compItem.entity));
}

TEST_CASE("Copy keeps empty DontFragment tag membership outside the archetype") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentEmptyTag>();
	const auto src = wld.add();
	const auto* pArchetypeBefore = wld.fetch(src).pArchetype;
	wld.add<DontFragmentEmptyTag>(src);

	const auto dst = wld.copy(src);
	CHECK(wld.has<DontFragmentEmptyTag>(src));
	CHECK(wld.has<DontFragmentEmptyTag>(dst));
	CHECK(wld.fetch(src).pArchetype == pArchetypeBefore);
	CHECK(wld.fetch(dst).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(dst).pArchetype->has(compItem.entity));

	wld.del<DontFragmentEmptyTag>(src);
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(src));
	CHECK(wld.has<DontFragmentEmptyTag>(dst));
}

TEST_CASE("Direct OR query empty respects matches, exclusions, and enabled state") {
	for (const bool cached: {false, true}) {
		TestWorld twld;
		(void)wld.add<DontFragmentEmptyTag>();
		(void)wld.add<DontFragmentEmptyTagB>();
		(void)wld.add<DontFragmentPayload>();
		auto query = (cached ? wld.query() : wld.uquery()).or_<DontFragmentEmptyTag>().or_<DontFragmentEmptyTagB>();
		auto filtered = (cached ? wld.query() : wld.uquery())
												.or_<DontFragmentEmptyTag>()
												.or_<DontFragmentEmptyTagB>()
												.no<DontFragmentPayload>();
		auto expect = [](ecs::Query& q, uint32_t count, ecs::Constraints constraints = ecs::Constraints::EnabledOnly) {
			CHECK(q.count(constraints) == count);
			CHECK(q.empty(constraints) == (count == 0));
		};
		expect(query, 0);
		expect(filtered, 0);

		const auto both = wld.add();
		wld.add<DontFragmentEmptyTagB>(both);
		expect(query, 1);
		wld.add<DontFragmentEmptyTag>(both);
		expect(query, 1);
		expect(filtered, 1);

		wld.add<DontFragmentPayload>(both);
		expect(query, 1);
		expect(filtered, 0);
		const auto other = wld.add();
		wld.add<DontFragmentEmptyTag>(other);
		expect(filtered, 1);

		wld.enable(other, false);
		expect(filtered, 0);
		expect(filtered, 1, ecs::Constraints::DisabledOnly);
		expect(filtered, 1, ecs::Constraints::AcceptAll);
		expect(query, 1);
		expect(query, 1, ecs::Constraints::DisabledOnly);
		expect(query, 2, ecs::Constraints::AcceptAll);

		wld.del<DontFragmentPayload>(both);
		expect(filtered, 1);
		wld.del<DontFragmentEmptyTag>(both);
		wld.del<DontFragmentEmptyTagB>(both);
		wld.del<DontFragmentEmptyTag>(other);
		expect(query, 0, ecs::Constraints::AcceptAll);
		expect(filtered, 0, ecs::Constraints::AcceptAll);
	}
}

TEST_CASE("Direct query scratch - nested OR queries keep their own seen stamps") {
	for (const bool cached: {false, true}) {
		TestWorld twld;
		(void)wld.add<DontFragmentEmptyTag>();
		(void)wld.add<DontFragmentEmptyTagB>();
		(void)wld.add<DontFragmentPayload>();
		cnt::sarray<ecs::Entity, 4> entities;
		GAIA_FOR(4) {
			entities[i] = wld.add();
			if (i != 3)
				wld.add<DontFragmentEmptyTag>(entities[i]);
			if (i != 2)
				wld.add<DontFragmentEmptyTagB>(entities[i]);
		}
		auto outer = (cached ? wld.query() : wld.uquery()).or_<DontFragmentEmptyTag>().or_<DontFragmentEmptyTagB>();
		auto inner = (cached ? wld.uquery() : wld.query()).or_<DontFragmentEmptyTag>().or_<DontFragmentEmptyTagB>();
		auto bucket = wld.query().all<DontFragmentEmptyTag>();
		CHECK_FALSE(inner.empty());

		// Repeated runs also exercise scratch reuse after an early-returning empty() call.
		for (uint32_t mode = 0; mode < 6; ++mode) {
			for (uint32_t repeat = 0; repeat < 2; ++repeat) {
				uint32_t visits[4]{};
				auto visit = [&](ecs::Entity entity) {
					const auto idx = core::get_index(entities, entity);
					CHECK(idx != BadIndex);
					if (idx == BadIndex)
						return;
					++visits[idx];
					if (mode == 0) {
						CHECK(inner.count() == 4);
					} else if (mode == 1) {
						CHECK_FALSE(inner.empty());
					} else if (mode == 2) {
						cnt::darray<ecs::Entity> result;
						inner.arr(result);
						CHECK(result.size() == 4);
					} else if (mode == 3) {
						uint32_t innerVisits = 0;
						inner.each([&](ecs::Entity) {
							++innerVisits;
							CHECK(outer.count() == 4);
						});
						CHECK(innerVisits == 4);
					} else if (mode == 4) {
						CHECK(bucket.count() == 3);
					} else {
						CHECK(outer.count() == 4);
					}
				};
				if (repeat == 0) {
					outer.each([&](ecs::Iter& it) {
						const auto view = it.view<ecs::Entity>();
						GAIA_FOR(it.size()) visit(view[i]);
					});
				} else {
					outer.each(visit);
				}
				for (const auto count: visits)
					CHECK(count == 1);
			}
		}
	}
}

TEST_CASE("Direct query scratch - nested worlds preserve writable entity snapshots") {
	for (const bool cached: {false, true}) {
		TestWorld twld;
		ecs::World innerWorld;
		for (auto* world: {&wld, &innerWorld}) {
			(void)world->add<DontFragmentEmptyTag>();
			(void)world->add<DontFragmentEmptyTagB>();
			(void)world->add<DontFragmentPayload>();
		}
		cnt::sarray<ecs::Entity, 4> entities;
		GAIA_FOR(4) {
			entities[i] = wld.add();
			wld.add<DontFragmentPayload>(entities[i]);
			wld.add<DontFragmentEmptyTag>(entities[i]);
			wld.add<DontFragmentEmptyTagB>(entities[i]);
		}
		// A larger nested seed forces growth if it accidentally shares the outer snapshot.
		GAIA_FOR(257) {
			const auto entity = innerWorld.add();
			innerWorld.add<DontFragmentPayload>(entity);
			innerWorld.add<DontFragmentEmptyTag>(entity);
			innerWorld.add<DontFragmentEmptyTagB>(entity);
		}
		auto outer = (cached ? wld.query() : wld.uquery()).all<DontFragmentPayload&>();
		auto inner = innerWorld.query().all<DontFragmentEmptyTag>();
		auto innerOr = innerWorld.uquery().or_<DontFragmentEmptyTag>().or_<DontFragmentEmptyTagB>();
		auto outerOr = wld.query().or_<DontFragmentEmptyTag>().or_<DontFragmentEmptyTagB>();
		for (uint32_t repeat = 0; repeat < 2; ++repeat) {
			uint32_t visits = 0;
			auto nested = [&]() {
				++visits;
				CHECK(inner.count() == 257);
				CHECK(innerOr.count() == 257);
			};
			if (repeat == 0) {
				outer.each([&](ecs::Iter& it) {
					auto values = it.view_any_mut<DontFragmentPayload>();
					for (uint32_t row = 0; row < it.size(); ++row) {
						nested();
						values[row].x += 1;
					}
				});
			} else {
				outer.each([&](DontFragmentPayload& value) {
					nested();
					value.x += 1;
				});
			}
			CHECK(visits == 4);
			for (const auto entity: entities)
				CHECK(wld.get<DontFragmentPayload>(entity).x == float(repeat + 1));
			visits = 0;
			outerOr.each([&](ecs::Entity) {
				nested();
			});
			CHECK(visits == 4);
		}
	}
}

TEST_CASE("Empty DontFragment tag query all, no, and or with a table neighbor") {
	TestWorld twld;

	const auto eA = wld.add();
	const auto eB = wld.add();
	const auto eC = wld.add();
	wld.add<Position>(eA);
	wld.add<Position>(eB);
	wld.add<Position>(eC);
	wld.add<Scale>(eC);
	wld.add<DontFragmentEmptyTag>(eA);

	auto qAll = wld.query().all<Position>().all<DontFragmentEmptyTag>();
	CHECK(qAll.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	CHECK(qAll.count() == 1);
	expect_exact_entities(qAll, {eA});
	expect_iter_entities(qAll, {eA});

	auto qNo = wld.query().all<Position>().no<DontFragmentEmptyTag>();
	CHECK(qNo.count() == 2);
	expect_exact_entities(qNo, {eB, eC});
	expect_iter_entities(qNo, {eB, eC});

	auto qOr = wld.query().or_<DontFragmentEmptyTag>().or_<Scale>();
	CHECK(qOr.count() == 2);
	expect_exact_entities(qOr, {eA, eC});
	expect_iter_entities(qOr, {eA, eC});
}

#if GAIA_OBSERVERS_ENABLED
TEST_CASE("Empty DontFragment tag observers fire on add and del") {
	TestWorld twld;

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnAdd)
			.all<DontFragmentEmptyTag>()
			.on_each([&]() {
				++addHits;
			})
			.entity();
	(void)wld.observer()
			.event(ecs::ObserverEvent::OnDel)
			.all<DontFragmentEmptyTag>()
			.on_each([&]() {
				++delHits;
			})
			.entity();

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;
	wld.add<DontFragmentEmptyTag>(e);
	CHECK(addHits == 1);
	wld.del<DontFragmentEmptyTag>(e);
	CHECK(delHits == 1);
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}
#endif

TEST_CASE("Empty DontFragment tag command buffers, instantiate, clear, and entity delete") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentEmptyTag>();
	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	ecs::CommandBufferST commandBuffer(wld);
	commandBuffer.add<DontFragmentEmptyTag>(e);
	commandBuffer.commit();
	CHECK(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);

	commandBuffer.del<DontFragmentEmptyTag>(e);
	commandBuffer.commit();
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);

	const auto prefab = wld.prefab();
	wld.add<DontFragmentEmptyTag>(prefab);
	const auto instance = wld.instantiate(prefab);
	CHECK(wld.has<DontFragmentEmptyTag>(instance));
	CHECK_FALSE(wld.fetch(instance).pArchetype->has(compItem.entity));

	wld.add<DontFragmentEmptyTag>(e);
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	const auto* pArchetypeWithPosition = wld.fetch(e).pArchetype;
	wld.clear(e);
	CHECK(wld.has(e));
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(e));
	CHECK_FALSE(wld.has<Position>(e));
	CHECK(wld.fetch(e).pArchetype != pArchetypeWithPosition);

	wld.add<DontFragmentEmptyTag>(e);
	CHECK(wld.query().all<DontFragmentEmptyTag>().count() == 2);
	wld.del(e);
	CHECK_FALSE(wld.has(e));
	CHECK(wld.query().all<DontFragmentEmptyTag>().count() == 1);
	expect_exact_entities(wld.query().all<DontFragmentEmptyTag>(), {instance});
}

TEST_CASE("Empty DontFragment tag query each reads a table neighbor") {
	TestWorld twld;

	const auto eA = wld.add();
	const auto eB = wld.add();
	wld.add<Position>(eA, {1.0f, 2.0f, 3.0f});
	wld.add<Position>(eB, {4.0f, 5.0f, 6.0f});
	wld.add<DontFragmentEmptyTag>(eA);

	auto q = wld.query().all<Position>().all<DontFragmentEmptyTag>();
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);

	float sum = 0.0f;
	uint32_t hits = 0;
	q.each([&](ecs::Iter& it) {
		auto pos = it.view<Position>();
		GAIA_EACH(it) {
			sum += pos[i].x;
			++hits;
		}
	});
	CHECK(hits == 1);
	CHECK(sum == doctest::Approx(1.0f));

	auto qWrite = wld.query().all<Position&>().all<DontFragmentEmptyTag>();
	CHECK(qWrite.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	hits = 0;
	qWrite.each([&](Position& p) {
		p.x += 10.0f;
		++hits;
	});
	CHECK(hits == 1);
	CHECK(wld.get<Position>(eA).x == doctest::Approx(11.0f));
	CHECK(wld.get<Position>(eB).x == doctest::Approx(4.0f));
}

TEST_CASE("Empty DontFragment tag uncached query") {
	TestWorld twld;

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.add<DontFragmentEmptyTag>(e);

	auto q = wld.uquery().all<Position>().all<DontFragmentEmptyTag>();
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	CHECK(q.count() == 1);
	expect_exact_entities(q, {e});

	float sum = 0.0f;
	q.each([&](ecs::Iter& it) {
		auto pos = it.view<Position>();
		GAIA_EACH(it) sum += pos[i].x;
	});
	CHECK(sum == doctest::Approx(1.0f));
}

TEST_CASE("Empty DontFragment tag disabled entities") {
	TestWorld twld;

	const auto eEnabled = wld.add();
	const auto eDisabled = wld.add();
	wld.add<DontFragmentEmptyTag>(eEnabled);
	wld.add<DontFragmentEmptyTag>(eDisabled);
	wld.enable(eDisabled, false);

	auto q = wld.query().all<DontFragmentEmptyTag>();
	CHECK(q.count() == 1);
	expect_exact_entities(q, {eEnabled});
	CHECK(q.count(ecs::Constraints::DisabledOnly) == 1);
	CHECK(q.count(ecs::Constraints::AcceptAll) == 2);

	uint32_t disabledHits = 0;
	q.each(
			[&](ecs::Iter& it) {
				auto ents = it.view<ecs::Entity>();
				GAIA_EACH(it) {
					CHECK(ents[i] == eDisabled);
					++disabledHits;
				}
			},
			ecs::Constraints::DisabledOnly);
	CHECK(disabledHits == 1);

	uint32_t acceptHits = 0;
	q.each(
			[&](ecs::Iter& it) {
				acceptHits += it.size();
			},
			ecs::Constraints::AcceptAll);
	CHECK(acceptHits == 2);
}

TEST_CASE("Empty DontFragment tag recycled entity slots") {
	TestWorld twld;

	const auto entity = wld.add();
	wld.add<DontFragmentEmptyTag>(entity);
	CHECK(wld.has<DontFragmentEmptyTag>(entity));

	wld.del(entity);
	wld.update();

	const auto recycled = wld.add();
	CHECK(recycled.id() == entity.id());
	CHECK(recycled.gen() != entity.gen());
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(recycled));
	CHECK(wld.query().all<DontFragmentEmptyTag>().count() == 0);

	ecs::CommandBufferST commandBuffer(wld);
	commandBuffer.add<DontFragmentEmptyTag>(recycled);
	commandBuffer.commit();
	CHECK(wld.has<DontFragmentEmptyTag>(recycled));
	CHECK(wld.query().all<DontFragmentEmptyTag>().count() == 1);
	expect_exact_entities(wld.query().all<DontFragmentEmptyTag>(), {recycled});
}

TEST_CASE("Empty DontFragment tag CommandBufferMT and iterator command buffers") {
	TestWorld twld;

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	ecs::CommandBufferMT commandBuffer(wld);
	commandBuffer.add<DontFragmentEmptyTag>(e);
	commandBuffer.commit();
	CHECK(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);

	commandBuffer.del<DontFragmentEmptyTag>(e);
	commandBuffer.commit();
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);

	const auto eKeep = wld.add();
	const auto eDrop = wld.add();
	wld.add<DontFragmentEmptyTag>(eKeep);
	wld.add<DontFragmentEmptyTag>(eDrop);

	auto q = wld.query().all<DontFragmentEmptyTag>();
	CHECK(q.test_iter_plan().mode == ecs::detail::QueryImpl::QueryPlanMode::EntitySeed);
	q.each([&](ecs::Iter& it) {
		const auto entities = it.view<ecs::Entity>();
		auto& cb = it.cmd_buffer_mt();
		GAIA_EACH(it) {
			if (entities[i] == eDrop)
				cb.del<DontFragmentEmptyTag>(entities[i]);
		}
	});

	CHECK(wld.has<DontFragmentEmptyTag>(eKeep));
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(eDrop));
	expect_exact_entities(wld.query().all<DontFragmentEmptyTag>(), {eKeep});
}

#if GAIA_OBSERVERS_ENABLED
TEST_CASE("Empty DontFragment tag monitor observers") {
	TestWorld twld;

	uint32_t addHits = 0;
	uint32_t delHits = 0;
	ecs::Entity callbackEntity = ecs::EntityBad;
	const auto observer = wld.observer()
														.monitor()
														.all<DontFragmentEmptyTag>()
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
	CHECK(addHits == 0);
	CHECK(delHits == 0);

	wld.add<DontFragmentEmptyTag>(entity);
	CHECK(addHits == 1);
	CHECK(delHits == 0);
	CHECK(callbackEntity == entity);

	wld.add<Scale>(entity);
	CHECK(addHits == 1);
	CHECK(delHits == 0);

	wld.del<DontFragmentEmptyTag>(entity);
	CHECK(addHits == 1);
	CHECK(delHits == 1);
	CHECK(callbackEntity == entity);
	(void)observer;
}
#endif

#if GAIA_ENABLE_ADD_DEL_HOOKS
TEST_CASE("Empty DontFragment tag add and del hooks") {
	TestWorld twld;

	const auto& item = wld.add<DontFragmentEmptyTag>();
	g_emptyDontFragAddHooks = 0;
	g_emptyDontFragDelHooks = 0;
	ecs::ComponentCache::hooks(item).func_add = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_emptyDontFragAddHooks;
	};
	ecs::ComponentCache::hooks(item).func_del = [](const ecs::World&, const ecs::ComponentCacheItem&, ecs::Entity) {
		++g_emptyDontFragDelHooks;
	};

	const auto entity = wld.add();
	wld.add<DontFragmentEmptyTag>(entity);
	CHECK(g_emptyDontFragAddHooks == 1);
	CHECK(g_emptyDontFragDelHooks == 0);

	wld.del<DontFragmentEmptyTag>(entity);
	CHECK(g_emptyDontFragAddHooks == 1);
	CHECK(g_emptyDontFragDelHooks == 1);

	wld.add<DontFragmentEmptyTag>(entity);
	const auto copied = wld.copy_ext(entity);
	CHECK(g_emptyDontFragAddHooks == 3);
	CHECK(wld.has<DontFragmentEmptyTag>(copied));
}
#endif

#if GAIA_SYSTEMS_ENABLED
TEST_CASE("Empty DontFragment tag systems") {
	TestWorld twld;

	uint32_t hits = 0;
	wld.system().all<DontFragmentEmptyTag>().all<Position&>().on_each([&](Position& p) {
		p.x += 1.0f;
		++hits;
	});

	const auto eTagged = wld.add();
	const auto ePlain = wld.add();
	wld.add<Position>(eTagged, {1.0f, 0.0f, 0.0f});
	wld.add<Position>(ePlain, {4.0f, 0.0f, 0.0f});
	wld.add<DontFragmentEmptyTag>(eTagged);

	wld.systems_run();
	CHECK(hits == 1);
	CHECK(wld.get<Position>(eTagged).x == doctest::Approx(2.0f));
	CHECK(wld.get<Position>(ePlain).x == doctest::Approx(4.0f));

	wld.del<DontFragmentEmptyTag>(eTagged);
	wld.systems_run();
	CHECK(hits == 1);
	CHECK(wld.get<Position>(eTagged).x == doctest::Approx(2.0f));
}
#endif

TEST_CASE("Empty DontFragment tag copy_ext and copy_n") {
	TestWorld twld;

	const auto& compItem = wld.add<DontFragmentEmptyTag>();
	const auto src = wld.add();
	const auto* pArchetypeBefore = wld.fetch(src).pArchetype;
	wld.add<DontFragmentEmptyTag>(src);
	wld.add<Position>(src, {1.0f, 2.0f, 3.0f});

	const auto dstExt = wld.copy_ext(src);
	CHECK(wld.has<DontFragmentEmptyTag>(src));
	CHECK(wld.has<DontFragmentEmptyTag>(dstExt));
	CHECK(wld.has<Position>(dstExt));
	CHECK_FALSE(wld.fetch(dstExt).pArchetype->has(compItem.entity));

	cnt::darray<ecs::Entity> copies;
	wld.copy_n(src, 3, [&](ecs::Entity entity) {
		copies.push_back(entity);
	});
	CHECK(copies.size() == 3);
	for (const auto entity: copies) {
		CHECK(wld.has<DontFragmentEmptyTag>(entity));
		CHECK(wld.has<Position>(entity));
		CHECK_FALSE(wld.fetch(entity).pArchetype->has(compItem.entity));
	}

	cnt::darray<ecs::Entity> observedCopies;
	wld.copy_ext_n(src, 2, [&](ecs::Entity entity) {
		observedCopies.push_back(entity);
	});
	CHECK(observedCopies.size() == 2);
	for (const auto entity: observedCopies) {
		CHECK(wld.has<DontFragmentEmptyTag>(entity));
		CHECK_FALSE(wld.fetch(entity).pArchetype->has(compItem.entity));
	}

	CHECK(wld.fetch(src).pArchetype != pArchetypeBefore);
}

TEST_CASE("add_n copies non-table type without table values") {
	TestWorld twld;

	const auto parent = wld.add();
	const auto src = wld.add();
	wld.name(src, "NamedAddNSource");
	wld.add<Position>(src, {1.0f, 2.0f, 3.0f});
	wld.add<PositionSparse>(src, {4.0f, 5.0f, 6.0f});
	wld.add<DontFragmentEmptyTag>(src);
	wld.add<DontFragmentPayload>(src, {7.0f});
	wld.child(src, parent);

	uint32_t created = 0;
	wld.add_n(src, 2, [&](ecs::Entity entity) {
		CHECK_FALSE(entity.pair());
		CHECK(wld.has<Position>(entity));
		CHECK(wld.has<PositionSparse>(entity));
		CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(0.0f));
		CHECK(wld.has<DontFragmentEmptyTag>(entity));
		CHECK(wld.has<DontFragmentPayload>(entity));
		CHECK(wld.get<DontFragmentPayload>(entity).x == doctest::Approx(7.0f));
		CHECK(wld.is_child(entity, parent));
		CHECK(wld.name(entity).empty());
		++created;
	});
	CHECK(created == 2);
	CHECK(wld.get<Position>(src).x == doctest::Approx(1.0f));
	CHECK(wld.get<PositionSparse>(src).x == doctest::Approx(4.0f));
	CHECK(wld.name(src) == "NamedAddNSource");
}

TEST_CASE("Empty DontFragment tag multiple tags on one entity") {
	TestWorld twld;

	const auto& tagA = wld.add<DontFragmentEmptyTag>();
	const auto& tagB = wld.add<DontFragmentEmptyTagB>();
	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add<DontFragmentEmptyTag>(e);
	wld.add<DontFragmentEmptyTagB>(e);
	CHECK(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.has<DontFragmentEmptyTagB>(e));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(e).pArchetype->has(tagA.entity));
	CHECK_FALSE(wld.fetch(e).pArchetype->has(tagB.entity));

	auto qBoth = wld.query().all<DontFragmentEmptyTag>().all<DontFragmentEmptyTagB>();
	CHECK(qBoth.count() == 1);
	expect_exact_entities(qBoth, {e});

	wld.del<DontFragmentEmptyTag>(e);
	CHECK_FALSE(wld.has<DontFragmentEmptyTag>(e));
	CHECK(wld.has<DontFragmentEmptyTagB>(e));
	CHECK(qBoth.count() == 0);
	expect_exact_entities(wld.query().all<DontFragmentEmptyTagB>(), {e});
}

TEST_CASE("Empty DontFragment tag does not consume archetype component capacity") {
	TestWorld twld;

	ecs::Entity ids[ecs::ChunkHeader::MAX_COMPONENTS]{};
	const auto entity = wld.add();
	GAIA_FOR(ecs::ChunkHeader::MAX_COMPONENTS) {
		ids[i] = wld.add();
		wld.add(entity, ids[i]);
	}

	const auto archetypeSize = wld.fetch(entity).pArchetype->ids_view().size();
	CHECK(archetypeSize == ecs::ChunkHeader::MAX_COMPONENTS);

	wld.add<DontFragmentEmptyTag>(entity);
	CHECK(wld.has<DontFragmentEmptyTag>(entity));
	CHECK(wld.fetch(entity).pArchetype->ids_view().size() == archetypeSize);
	GAIA_FOR(ecs::ChunkHeader::MAX_COMPONENTS) CHECK(wld.has(entity, ids[i]));

	const auto many = wld.add();
	const auto sizeBefore = wld.fetch(many).pArchetype->ids_view().size();
	add_empty_dontfrag_tags<0, ecs::ChunkHeader::MAX_COMPONENTS + 1>(wld, many);
	expect_empty_dontfrag_tags<0, ecs::ChunkHeader::MAX_COMPONENTS + 1>(wld, many);
	CHECK(wld.fetch(many).pArchetype->ids_view().size() == sizeBefore);
}

TEST_CASE("Empty DontFragment tag query any, changed, sort, and group") {
	TestWorld twld;

	const auto eats = wld.add();
	const auto carrot = wld.add();
	const auto salad = wld.add();

	const auto eA = wld.add();
	const auto eB = wld.add();
	const auto eC = wld.add();
	wld.add<Position>(eA, {3.0f, 0.0f, 0.0f});
	wld.add<Position>(eB, {1.0f, 0.0f, 0.0f});
	wld.add<Position>(eC, {2.0f, 0.0f, 0.0f});
	wld.add(eA, ecs::Pair(eats, carrot));
	wld.add(eB, ecs::Pair(eats, carrot));
	wld.add(eC, ecs::Pair(eats, salad));
	wld.add<DontFragmentEmptyTag>(eA);
	wld.add<DontFragmentEmptyTag>(eC);

	auto qAny = wld.query().all<Position>().any<DontFragmentEmptyTag>();
	CHECK(qAny.count() == 3);
	expect_exact_entities(qAny, {eA, eB, eC});

	auto qChanged = wld.query().all<DontFragmentEmptyTag>().changed<DontFragmentEmptyTag>();
	expect_changed_consume_exact(qChanged, {eA, eC});
	expect_changed_consume_exact(qChanged, {});

	wld.del<DontFragmentEmptyTag>(eC);
	expect_changed_consume_exact(qChanged, {});
	wld.add<DontFragmentEmptyTag>(eC);
	expect_changed_consume_exact(qChanged, {eC});

	const auto sortByX = []([[maybe_unused]] const ecs::World& world, const void* pData0, const void* pData1) {
		const auto& p0 = *static_cast<const Position*>(pData0);
		const auto& p1 = *static_cast<const Position*>(pData1);
		return (p0.x < p1.x) ? -1 : ((p0.x > p1.x) ? 1 : 0);
	};
	auto qSorted = wld.query().all<Position>().all<DontFragmentEmptyTag>().sort_by<Position>(sortByX);
	cnt::darray<ecs::Entity> ordered;
	qSorted.each([&](ecs::Entity entity) {
		ordered.push_back(entity);
	});
	CHECK(ordered.size() == 2);
	CHECK(ordered[0] == eC);
	CHECK(ordered[1] == eA);

	auto qGrouped = wld.query().all<Position>().all<DontFragmentEmptyTag>().group_by(eats);
	CHECK(qGrouped.count() == 2);
	qGrouped.group_id(carrot);
	CHECK(qGrouped.count() == 1);
	expect_exact_entities(qGrouped, {eA});
	qGrouped.group_id(salad);
	CHECK(qGrouped.count() == 1);
	expect_exact_entities(qGrouped, {eC});
}

TEST_CASE("Fragmenting sparse neighbor keeps table view_mut") {
	TestWorld twld;

	const auto& sparseItem = wld.add<PositionSparse>();
	CHECK_FALSE(wld.has(sparseItem.entity, ecs::DontFragment));

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.add<PositionSparse>(e, {4.0f, 5.0f, 6.0f});
	CHECK(wld.fetch(e).pArchetype->has(sparseItem.entity));
	CHECK(wld.fetch(e).pArchetype->has(wld.add<Position>().entity));

	auto q = wld.query().all<Position&>();
	uint32_t hits = 0;
	q.each([&](ecs::Iter& it) {
		auto posView = it.view_mut<Position>();
		auto posSView = it.sview_mut<Position>();
		CHECK(posView.data() != nullptr);
		CHECK(posSView.data() != nullptr);
		CHECK(posView.size() == 1);
		CHECK(posSView.size() == 1);
		posView[0].x += 10.0f;
		posSView[0].y += 20.0f;
		++hits;
	});

	CHECK(hits == 1);
	CHECK(wld.get<Position>(e).x == doctest::Approx(11.0f));
	CHECK(wld.get<Position>(e).y == doctest::Approx(22.0f));
	CHECK(wld.get<PositionSparse>(e).x == doctest::Approx(4.0f));
}

TEST_CASE("Sparse prefab instantiate copies sparse payload") {
	SparseTestWorld twld;

	const auto& compItem = wld.add<PositionSparse>();
	const auto prefab = wld.prefab();
	wld.add<PositionSparse>(prefab, {4.0f, 5.0f, 6.0f});

	const auto instance = wld.instantiate(prefab);

	CHECK(wld.has<PositionSparse>(instance));
	CHECK(wld.fetch(instance).pArchetype->has(compItem.entity));

	const auto& pos = wld.get<PositionSparse>(instance);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));
}

TEST_CASE("Sparse prefab sync keeps copied sparse payload after prefab delete") {
	SparseTestWorld twld;

	const auto prefab = wld.prefab();
	wld.add<PositionSparse>(prefab, {4.0f, 5.0f, 6.0f});
	const auto instance = wld.instantiate(prefab);

	wld.del<PositionSparse>(prefab);
	CHECK(wld.sync(prefab) == 0);

	CHECK(wld.has<PositionSparse>(instance));
	const auto& pos = wld.get<PositionSparse>(instance);
	CHECK(pos.x == doctest::Approx(4.0f));
	CHECK(pos.y == doctest::Approx(5.0f));
	CHECK(pos.z == doctest::Approx(6.0f));
}

namespace {
	struct SyncDontFragComp {
		GAIA_STORAGE(DontFragment);
		int value = 0;
	};
	struct SyncDontFragPairRel {
		GAIA_STORAGE(DontFragment);
		int weight = 0;
	};
} // namespace

TEST_CASE("Sparse prefab sync updates DontFragment queries, attaches sparse pairs, and honors CantCombine") {
	// 1. DontFragment sparse component synced onto an existing instance must invalidate cached queries
	{
		SparseTestWorld twld;
		const auto prefab = wld.prefab();
		const auto instance = wld.instantiate(prefab);

		auto q = wld.query().all<SyncDontFragComp>();
		CHECK(q.count() == 0);

		wld.add<SyncDontFragComp>(prefab, {42});
		CHECK(wld.sync(prefab) == 1);
		CHECK(wld.has<SyncDontFragComp>(instance));
		CHECK(wld.get<SyncDontFragComp>(instance).value == 42);
		CHECK(q.count() == 1);
	}

	// 2. DontFragment + Exclusive sparse pair synced onto an existing instance must attach the relation pair
	{
		SparseTestWorld twld;
		const auto rel = wld.add<SyncDontFragPairRel>().entity;
		wld.add(rel, ecs::Exclusive);
		const auto tgt = wld.add();
		const auto prefab = wld.prefab();
		const auto instance = wld.instantiate(prefab);

		wld.add(prefab, ecs::Pair(rel, tgt), SyncDontFragPairRel{77});
		CHECK(wld.sync(prefab) == 1);
		CHECK(wld.has(instance, ecs::Pair(rel, tgt)));
		CHECK(wld.target(instance, rel) == tgt);
		CHECK(wld.get<SyncDontFragPairRel>(instance, ecs::Pair(rel, tgt)).weight == 77);
	}

	// 3. Requires policy on a sparse component is applied when syncing onto an existing instance
	{
		SparseTestWorld twld;
		const auto reqTag = wld.add();
		const auto compDontFrag = wld.add<SyncDontFragComp>().entity;
		const auto prefab = wld.prefab();
		const auto instance = wld.instantiate(prefab);

		wld.add<SyncDontFragComp>(prefab, {55});
		wld.add(compDontFrag, ecs::Pair(ecs::Requires, reqTag));
		CHECK_FALSE(wld.has(instance, reqTag));

		CHECK(wld.sync(prefab) == 1);
		CHECK(wld.has<SyncDontFragComp>(instance));
		CHECK(wld.get<SyncDontFragComp>(instance).value == 55);
		CHECK(wld.has(instance, reqTag));
	}

#if !GAIA_ASSERT_ENABLED
	// 4. CantCombine rejection during sparse prefab sync leaves no orphan payload and emits no OnAdd
	{
		SparseTestWorld twld;
		const auto compPos = wld.add<Position>().entity;
		const auto compFragSparse = wld.add<PositionSparse>().entity;
		const auto compDontFrag = wld.add<SyncDontFragComp>().entity;
		wld.add(compFragSparse, ecs::Pair(ecs::CantCombine, compPos));
		wld.add(compDontFrag, ecs::Pair(ecs::CantCombine, compPos));

		uint32_t fragAddHits = 0;
		uint32_t dontFragAddHits = 0;
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<PositionSparse>().on_each([&](ecs::Iter&) {
			++fragAddHits;
		});
		wld.observer().event(ecs::ObserverEvent::OnAdd).all<SyncDontFragComp>().on_each([&](ecs::Iter&) {
			++dontFragAddHits;
		});

		const auto prefab = wld.prefab();
		const auto instance = wld.instantiate(prefab);
		wld.add<Position>(instance, {1.0f, 2.0f, 3.0f});

		wld.add<PositionSparse>(prefab, {10.0f, 20.0f, 30.0f});
		wld.add<SyncDontFragComp>(prefab, {99});
		fragAddHits = 0;
		dontFragAddHits = 0;

		CHECK(wld.sync(prefab) == 0);
		CHECK_FALSE(wld.has<PositionSparse>(instance));
		CHECK_FALSE(wld.has<SyncDontFragComp>(instance));
		CHECK_FALSE(wld.get_raw(instance, compFragSparse).valid());
		CHECK_FALSE(wld.get_raw(instance, compDontFrag).valid());
		CHECK(fragAddHits == 0);
		CHECK(dontFragAddHits == 0);
	}
#endif
}

TEST_CASE("Chunk-backed query view keeps contiguous data access") {
	TestWorld twld;

	const auto e0 = wld.add();
	const auto e1 = wld.add();
	wld.add<Position>(e0, {1.0f, 2.0f, 3.0f});
	wld.add<Position>(e1, {4.0f, 5.0f, 6.0f});

	auto q = wld.query().all<Position>();
	uint32_t hits = 0;
	q.each([&](ecs::Iter& it) {
		auto posView = it.view<Position>();
		CHECK(posView.data() != nullptr);
		CHECK(posView.size() == 2);
		CHECK(posView.data()[0].x == doctest::Approx(1.0f));
		CHECK(posView.data()[1].x == doctest::Approx(4.0f));
		++hits;
	});
	CHECK(hits == 1);
}

TEST_CASE("Sparse query view does not expose contiguous data") {
	SparseTestWorld twld;

	const auto e = wld.add();
	wld.add<PositionSparse>(e, {1.0f, 2.0f, 3.0f});

	auto q = wld.query().all<PositionSparse>();
	uint32_t hits = 0;
	q.each([&](ecs::Iter& it) {
		auto posView = it.view_any<PositionSparse>();
		CHECK(posView.data() == nullptr);
		CHECK(posView.size() == 1);
		CHECK(posView[0].x == doctest::Approx(1.0f));
		CHECK(posView[0].y == doctest::Approx(2.0f));
		CHECK(posView[0].z == doctest::Approx(3.0f));
		++hits;
	});
	CHECK(hits == 1);
}

TEST_CASE("Chunk-backed sview_mut keeps contiguous data access") {
	TestWorld twld;

	const auto e0 = wld.add();
	const auto e1 = wld.add();
	wld.add<Position>(e0, {1.0f, 2.0f, 3.0f});
	wld.add<Position>(e1, {4.0f, 5.0f, 6.0f});

	auto q = wld.query().all<Position&>();
	uint32_t hits = 0;
	q.each([&](ecs::Iter& it) {
		auto posView = it.sview_mut<Position>();
		auto posTermView = it.sview_mut<Position>(0);
		CHECK(posView.data() != nullptr);
		CHECK(posTermView.data() != nullptr);
		CHECK(posView.data() == posTermView.data());
		CHECK(posView.size() == 2);
		CHECK(posTermView.size() == 2);

		posView[0].x += 10.0f;
		posTermView[1].x += 20.0f;
		++hits;
	});

	CHECK(hits == 1);
	CHECK(wld.get<Position>(e0).x == doctest::Approx(11.0f));
	CHECK(wld.get<Position>(e1).x == doctest::Approx(24.0f));
}

TEST_CASE("Sparse DontFragment runtime-registered component typed object access") {
	TestWorld twld;

	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Sparse_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeComp.entity, ecs::DontFragment);

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, runtimeComp.entity, Position{7.0f, 8.0f, 9.0f});
	CHECK(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);

	{
		auto posMut = wld.set<Position>(e, runtimeComp.entity);
		posMut = {10.0f, 11.0f, 12.0f};
	}

	const auto& pos = wld.get<Position>(e, runtimeComp.entity);
	CHECK(pos.x == doctest::Approx(10.0f));
	CHECK(pos.y == doctest::Approx(11.0f));
	CHECK(pos.z == doctest::Approx(12.0f));

	wld.del(e, runtimeComp.entity);
	CHECK_FALSE(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Sparse runtime-registered component uses sparse storage and still fragments") {
	TestWorld twld;

	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Sparse_Fragmenting_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	CHECK(wld.has(runtimeComp.entity, ecs::Sparse));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, runtimeComp.entity, Position{7.0f, 8.0f, 9.0f});
	CHECK(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(runtimeComp.entity));

	{
		auto posMut = wld.set<Position>(e, runtimeComp.entity);
		posMut = {10.0f, 11.0f, 12.0f};
	}

	const auto& pos = wld.get<Position>(e, runtimeComp.entity);
	CHECK(pos.x == doctest::Approx(10.0f));
	CHECK(pos.y == doctest::Approx(11.0f));
	CHECK(pos.z == doctest::Approx(12.0f));

	wld.del(e, runtimeComp.entity);
	CHECK_FALSE(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Runtime sparse mode drives add/has/get behavior") {
	TestWorld twld;

	const auto& fragComp = add_runtime_component(
			wld, "Runtime_Sparse_Mode_Frag", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	const auto& nonFragComp = add_runtime_component(
			wld, "Runtime_Sparse_Mode_NonFrag", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(nonFragComp.entity, ecs::DontFragment);

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, fragComp.entity, Position{1.0f, 2.0f, 3.0f});
	wld.add(e, nonFragComp.entity, Position{4.0f, 5.0f, 6.0f});

	CHECK(wld.has(e, fragComp.entity));
	CHECK(wld.has(e, nonFragComp.entity));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(fragComp.entity));
	CHECK_FALSE(wld.fetch(e).pArchetype->has(nonFragComp.entity));

	const auto& fragPos = wld.get<Position>(e, fragComp.entity);
	CHECK(fragPos.x == doctest::Approx(1.0f));
	CHECK(fragPos.y == doctest::Approx(2.0f));
	CHECK(fragPos.z == doctest::Approx(3.0f));

	const auto& nonFragPos = wld.get<Position>(e, nonFragComp.entity);
	CHECK(nonFragPos.x == doctest::Approx(4.0f));
	CHECK(nonFragPos.y == doctest::Approx(5.0f));
	CHECK(nonFragPos.z == doctest::Approx(6.0f));
}

TEST_CASE("Sparse copy keeps frag and non-frag payloads") {
	TestWorld twld;

	const auto& fragComp = add_runtime_component(
			wld, "Runtime_Sparse_Copy_Frag", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	const auto& nonFragComp = add_runtime_component(
			wld, "Runtime_Sparse_Copy_NonFrag", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(nonFragComp.entity, ecs::DontFragment);

	const auto src = wld.add();
	wld.add(src, fragComp.entity, Position{1.0f, 2.0f, 3.0f});
	wld.add(src, nonFragComp.entity, Position{4.0f, 5.0f, 6.0f});

	const auto dst = wld.copy(src);
	CHECK(wld.has(dst, fragComp.entity));
	CHECK(wld.has(dst, nonFragComp.entity));
	CHECK(wld.fetch(dst).pArchetype->has(fragComp.entity));
	CHECK_FALSE(wld.fetch(dst).pArchetype->has(nonFragComp.entity));

	{
		auto pos = wld.set<Position>(src, fragComp.entity);
		pos = {10.0f, 11.0f, 12.0f};
	}
	{
		auto pos = wld.set<Position>(src, nonFragComp.entity);
		pos = {13.0f, 14.0f, 15.0f};
	}

	const auto& fragPos = wld.get<Position>(dst, fragComp.entity);
	CHECK(fragPos.x == doctest::Approx(1.0f));
	CHECK(fragPos.y == doctest::Approx(2.0f));
	CHECK(fragPos.z == doctest::Approx(3.0f));

	const auto& nonFragPos = wld.get<Position>(dst, nonFragComp.entity);
	CHECK(nonFragPos.x == doctest::Approx(4.0f));
	CHECK(nonFragPos.y == doctest::Approx(5.0f));
	CHECK(nonFragPos.z == doctest::Approx(6.0f));
}

TEST_CASE("Runtime-registered table component can opt into sparse storage via trait") {
	TestWorld twld;

	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Table_Position_Becomes_Sparse", (uint32_t)sizeof(Position), ecs::DataStorageType::Table,
			(uint32_t)alignof(Position));
	CHECK(runtimeComp.comp.storage_type() == ecs::DataStorageType::Table);
	CHECK_FALSE(wld.has(runtimeComp.entity, ecs::Sparse));

	wld.add(runtimeComp.entity, ecs::Sparse);
	CHECK(runtimeComp.comp.storage_type() == ecs::DataStorageType::Sparse);
	CHECK(wld.has(runtimeComp.entity, ecs::Sparse));
	CHECK(wld.component_uses_sparse_storage(runtimeComp.entity));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, runtimeComp.entity, Position{7.0f, 8.0f, 9.0f});
	CHECK(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype != pArchetypeBefore);
	CHECK(wld.fetch(e).pArchetype->has(runtimeComp.entity));

	const auto& pos = wld.get<Position>(e, runtimeComp.entity);
	CHECK(pos.x == doctest::Approx(7.0f));
	CHECK(pos.y == doctest::Approx(8.0f));
	CHECK(pos.z == doctest::Approx(9.0f));
}

TEST_CASE("DontFragment runtime-registered table component typed object access") {
	TestWorld twld;

	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Table_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Table,
			(uint32_t)alignof(Position));
	wld.add(runtimeComp.entity, ecs::DontFragment);
	CHECK(runtimeComp.comp.storage_type() == ecs::DataStorageType::Sparse);
	CHECK(wld.component_uses_sparse_storage(runtimeComp.entity));

	const auto e = wld.add();
	const auto* pArchetypeBefore = wld.fetch(e).pArchetype;

	wld.add(e, runtimeComp.entity, Position{7.0f, 8.0f, 9.0f});
	CHECK(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
	CHECK_FALSE(wld.fetch(e).pArchetype->has(runtimeComp.entity));

	{
		auto posMut = wld.set<Position>(e, runtimeComp.entity);
		posMut = {10.0f, 11.0f, 12.0f};
	}

	const auto& pos = wld.get<Position>(e, runtimeComp.entity);
	CHECK(pos.x == doctest::Approx(10.0f));
	CHECK(pos.y == doctest::Approx(11.0f));
	CHECK(pos.z == doctest::Approx(12.0f));

	wld.del(e, runtimeComp.entity);
	CHECK_FALSE(wld.has(e, runtimeComp.entity));
	CHECK(wld.fetch(e).pArchetype == pArchetypeBefore);
}

TEST_CASE("Typed component accessors route table and sparse storage") {
	auto run = [](auto value, bool pairRecord = false) {
		using T = decltype(value);
		TestWorld twld;
		const auto component = wld.add<T>().entity;
		auto entity = ecs::EntityBad;
		if (pairRecord) {
			const auto relation = wld.add();
			const auto target = wld.add();
			const auto pair = ecs::Pair(relation, target);
			wld.add(wld.add(), pair);
			entity = pair;
		} else {
			entity = wld.add();
		}
		value.x = 1.0f;
		wld.add<T>(entity, value);

		uint32_t setHits = 0;
		float expectedValue = 5.0f;
		wld.observer().event(ecs::ObserverEvent::OnSet).all<T>().on_each([&](ecs::Entity changed) {
			CHECK(changed == entity);
			CHECK(wld.get<T>(changed).x == doctest::Approx(expectedValue));
			++setHits;
		});
		auto query = wld.query().all<T>().template changed<T>();
		expect_changed_consume_exact(query, {entity});

		const auto getter = wld.acc(entity);
		auto setter = wld.acc_mut(entity);
		CHECK(&getter.template get<T>() == &wld.get<T>(entity));
		CHECK(&setter.template get<T>() == &getter.template get<T>(component));
		setter.template mut<T>().x = 2.0f;
		CHECK(getter.template get<T>().x == doctest::Approx(2.0f));
		setter.template smut<T>().x = 3.0f;
		CHECK(getter.template get<T>().x == doctest::Approx(3.0f));
		value.x = 4.0f;
		CHECK(&setter.template sset<T>(value) == &setter);
		CHECK(getter.template get<T>().x == doctest::Approx(4.0f));
		CHECK(setHits == 0);
		expect_changed_consume_exact(query, {});

		value.x = expectedValue;
		CHECK(&setter.template set<T>(value) == &setter);
		CHECK(getter.template get<T>().x == doctest::Approx(expectedValue));
		CHECK(setHits == 1);
		if constexpr (ecs::uses_ct_sparse_storage_v<T>) {
			expect_changed_consume_exact(query, {entity});
			expect_changed_consume_exact(query, {});
		}

		expectedValue = 6.0f;
		value.x = expectedValue;
		setter.template set<T>(GAIA_MOV(value));
		CHECK(getter.template get<T>().x == doctest::Approx(expectedValue));
		CHECK(setHits == 2);
		if constexpr (ecs::uses_ct_sparse_storage_v<T>)
			expect_changed_consume_exact(query, {entity});
	};

	SUBCASE("table") {
		run(Position{});
	}
	SUBCASE("fragmenting sparse") {
		run(PositionSparse{});
	}
	SUBCASE("non-fragmenting sparse") {
		run(DontFragmentPayload{});
	}
	SUBCASE("sparse component on an exact pair record") {
		run(DontFragmentPayload{}, true);
	}
}

TEST_CASE("Typed component accessors route sparse relationship payloads") {
	TestWorld twld;
	using PairType = ecs::pair<PositionSparse, Position>;
	const auto relation = wld.add<PositionSparse>().entity;
	const auto target = wld.add<Position>().entity;
	const auto pair = ecs::Pair(relation, target);
	const auto entity = wld.add();
	wld.add<PositionSparse>(entity, pair, {1.0f, 2.0f, 3.0f});
	uint32_t setHits = 0;
	wld.observer().event(ecs::ObserverEvent::OnSet).all(pair).on_each([&](ecs::Entity changed) {
		CHECK(changed == entity);
		CHECK(wld.get<PairType>(changed).x == doctest::Approx(5.0f));
		++setHits;
	});

	const auto getter = wld.acc(entity);
	auto setter = wld.acc_mut(entity);
	CHECK(getter.get<PairType>().x == doctest::Approx(1.0f));
	setter.mut<PairType>().x = 2.0f;
	setter.smut<PairType>().x = 3.0f;
	setter.sset<PairType>({4.0f, 2.0f, 3.0f});
	CHECK(getter.get<PairType>().x == doctest::Approx(4.0f));
	CHECK(setHits == 0);
	setter.set<PairType>({5.0f, 2.0f, 3.0f});
	CHECK(getter.get<PairType>().x == doctest::Approx(5.0f));
	CHECK(setHits == 1);
}

TEST_CASE("Runtime-registered component accessor object setter paths") {
	TestWorld twld;

	const auto& runtimeTableComp = add_runtime_component(
			wld, "Runtime_Table_Position_Setter", (uint32_t)sizeof(Position), ecs::DataStorageType::Table,
			(uint32_t)alignof(Position));
	const auto& runtimeSparseComp = add_runtime_component(
			wld, "Runtime_Sparse_Position_Setter", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeSparseComp.entity, ecs::DontFragment);

	const auto e = wld.add();
	wld.add(e, runtimeTableComp.entity, Position{1.0f, 2.0f, 3.0f});
	wld.add(e, runtimeSparseComp.entity, Position{4.0f, 5.0f, 6.0f});

	auto setter = wld.acc_mut(e);
	setter.set<Position>(runtimeTableComp.entity, Position{7.0f, 8.0f, 9.0f});
	setter.sset<Position>(runtimeTableComp.entity, Position{10.0f, 11.0f, 12.0f});
	setter.set<Position>(runtimeSparseComp.entity, Position{13.0f, 14.0f, 15.0f});
	setter.sset<Position>(runtimeSparseComp.entity, Position{16.0f, 17.0f, 18.0f});

	const auto getter = wld.acc(e);
	const auto& tablePos = getter.get<Position>(runtimeTableComp.entity);
	CHECK(tablePos.x == doctest::Approx(10.0f));
	CHECK(tablePos.y == doctest::Approx(11.0f));
	CHECK(tablePos.z == doctest::Approx(12.0f));

	const auto& sparsePos = getter.get<Position>(runtimeSparseComp.entity);
	CHECK(sparsePos.x == doctest::Approx(16.0f));
	CHECK(sparsePos.y == doctest::Approx(17.0f));
	CHECK(sparsePos.z == doctest::Approx(18.0f));
}

TEST_CASE("Sparse DontFragment runtime-registered component is removed on entity delete") {
	TestWorld twld;

	const auto& runtimeComp = add_runtime_component(
			wld, "Runtime_Sparse_Position_Delete", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
			(uint32_t)alignof(Position));
	wld.add(runtimeComp.entity, ecs::DontFragment);

	const auto e = wld.add();
	wld.add(e, runtimeComp.entity, Position{1.0f, 2.0f, 3.0f});
	CHECK(wld.has(e, runtimeComp.entity));

	wld.del(e);
	wld.update();

	CHECK_FALSE(wld.has(e));
}

TEST_CASE("Clear removes table and sparse component state") {
	SparseTestWorld twld;

	const auto e = wld.add();
	wld.add<PositionSparse>(e, {4.0f, 5.0f, 6.0f});
	wld.add<Rotation>(e, {7.0f, 8.0f, 9.0f, 10.0f});

	CHECK(wld.has<PositionSparse>(e));
	CHECK(wld.has<Rotation>(e));

	wld.clear(e);

	CHECK(wld.has(e));
	CHECK_FALSE(wld.has<PositionSparse>(e));
	CHECK_FALSE(wld.has<Rotation>(e));

	wld.add<PositionSparse>(e);

	{
		auto posSparse = wld.set<PositionSparse>(e);
		posSparse = {14.0f, 15.0f, 16.0f};
	}

	CHECK(wld.get<PositionSparse>(e).x == doctest::Approx(14.0f));
}

TEST_CASE("Clear removes non-fragmenting sparse component state") {
	SparseTestWorld twld;
	const auto& compItem = wld.add<PositionSparse>();
	wld.add(compItem.entity, ecs::DontFragment);

	const auto entity = wld.add();
	const auto* pArchetype = wld.fetch(entity).pArchetype;
	wld.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});
	CHECK(wld.has<PositionSparse>(entity));
	CHECK(wld.fetch(entity).pArchetype == pArchetype);

	wld.clear(entity);
	CHECK(wld.has(entity));
	CHECK_FALSE(wld.has<PositionSparse>(entity));
	CHECK(wld.fetch(entity).pArchetype == pArchetype);

	wld.add<PositionSparse>(entity, {4.0f, 5.0f, 6.0f});
	CHECK(wld.has<PositionSparse>(entity));
	CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(4.0f));
}

TEST_CASE("Command buffer sparse lifecycle does not leak across recycled entity slots") {
	SparseTestWorld twld;

	const auto entity = wld.add();
	ecs::CommandBufferST commandBuffer(wld);
	commandBuffer.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});
	commandBuffer.commit();

	CHECK(wld.has<PositionSparse>(entity));
	CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(1.0f));

	commandBuffer.set<PositionSparse>(entity, {10.0f, 11.0f, 12.0f});
	commandBuffer.commit();
	CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(10.0f));

	commandBuffer.del<PositionSparse>(entity);
	commandBuffer.commit();
	CHECK_FALSE(wld.has<PositionSparse>(entity));

	wld.add<PositionSparse>(entity, {4.0f, 5.0f, 6.0f});
	wld.del(entity);
	wld.update();

	const auto recycled = wld.add();
	CHECK(recycled.id() == entity.id());
	CHECK(recycled.gen() != entity.gen());
	CHECK_FALSE(wld.has<PositionSparse>(recycled));

	commandBuffer.add<PositionSparse>(recycled, {7.0f, 8.0f, 9.0f});
	commandBuffer.commit();
	CHECK(wld.has<PositionSparse>(recycled));
	CHECK(wld.get<PositionSparse>(recycled).x == doctest::Approx(7.0f));
}

TEST_CASE("Command buffer table payload replay addresses exact pair records") {
	TestWorld twld;
	(void)wld.add<Position>();
	const auto relation = wld.add();
	const auto target = wld.add();
	const auto owner = wld.add();
	const auto pair = ecs::Pair(relation, target);
	wld.add(owner, pair);

	ecs::CommandBufferST commandBuffer(wld);
	commandBuffer.add<Position>(pair, Position{1.0f, 2.0f, 3.0f});
	commandBuffer.commit();
	CHECK(wld.has<Position>(pair));
	CHECK_FALSE(wld.has<Position>(relation));
	CHECK(wld.get<Position>(pair).x == doctest::Approx(1.0f));

	commandBuffer.set<Position>(pair, Position{4.0f, 5.0f, 6.0f});
	commandBuffer.commit();
	CHECK(wld.get<Position>(pair).x == doctest::Approx(4.0f));
	CHECK(wld.get<Position>(pair).y == doctest::Approx(5.0f));
	CHECK(wld.get<Position>(pair).z == doctest::Approx(6.0f));

	commandBuffer.del<Position>(pair);
	commandBuffer.commit();
	CHECK_FALSE(wld.has<Position>(pair));
	CHECK_FALSE(wld.has<Position>(relation));
}

TEST_CASE("Command buffer sparse payload replay addresses exact pair records") {
	SparseTestWorld twld;
	const auto relation = wld.add();
	const auto target = wld.add();
	const auto owner = wld.add();
	const auto pair = ecs::Pair(relation, target);
	wld.add(owner, pair);

	ecs::CommandBufferST commandBuffer(wld);
	commandBuffer.add<PositionSparse>(pair, PositionSparse{1.0f, 2.0f, 3.0f});
	commandBuffer.commit();
	CHECK(wld.has<PositionSparse>(pair));
	CHECK_FALSE(wld.has<PositionSparse>(relation));
	CHECK(wld.get<PositionSparse>(pair).x == doctest::Approx(1.0f));

	commandBuffer.set<PositionSparse>(pair, PositionSparse{4.0f, 5.0f, 6.0f});
	commandBuffer.commit();
	CHECK(wld.get<PositionSparse>(pair).x == doctest::Approx(4.0f));
	CHECK(wld.get<PositionSparse>(pair).y == doctest::Approx(5.0f));
	CHECK(wld.get<PositionSparse>(pair).z == doctest::Approx(6.0f));
	CHECK_FALSE(wld.has<PositionSparse>(relation));

	commandBuffer.del<PositionSparse>(pair);
	commandBuffer.commit();
	CHECK_FALSE(wld.has<PositionSparse>(pair));
	CHECK_FALSE(wld.has<PositionSparse>(relation));
}

TEST_CASE("Command buffer delays entity deletion until relationship replay finishes") {
	auto run = [](bool targetBeforeSource) {
		TestWorld twld;
		const auto relation = wld.add();
		ecs::Entity source;
		ecs::Entity target;
		if (targetBeforeSource) {
			target = wld.add();
			source = wld.add();
		} else {
			source = wld.add();
			target = wld.add();
		}
		const auto pair = ecs::Pair(relation, target);

		ecs::CommandBufferST commandBuffer(wld);
		commandBuffer.del(target);
		commandBuffer.add(source, pair);
		commandBuffer.commit();

		CHECK_FALSE(wld.has(target));
		CHECK(wld.has(source));
		CHECK_FALSE(wld.has(source, pair));
		CHECK(wld.target(source, relation) == ecs::EntityBad);
	};

	SUBCASE("target id sorts before source id") {
		run(true);
	}
	SUBCASE("source id sorts before target id") {
		run(false);
	}
}

TEST_CASE("Changed filters track direct and buffered sparse writes") {
	SUBCASE("fragmenting sparse storage") {
		SparseTestWorld twld;
		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});

		auto query = wld.query().all<PositionSparse>().changed<PositionSparse>();
		expect_changed_consume_exact(query, {entity});

		wld.set<PositionSparse>(entity) = {4.0f, 5.0f, 6.0f};
		expect_changed_consume_exact(query, {entity});

		ecs::CommandBufferST commandBuffer(wld);
		commandBuffer.set<PositionSparse>(entity, {7.0f, 8.0f, 9.0f});
		commandBuffer.commit();
		expect_changed_consume_exact(query, {entity});
	}

	SUBCASE("non-fragmenting sparse storage") {
		SparseTestWorld twld;
		const auto& compItem = wld.add<PositionSparse>();
		wld.add(compItem.entity, ecs::DontFragment);
		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});

		auto query = wld.query().all<PositionSparse>().changed<PositionSparse>();
		expect_changed_consume_exact(query, {entity});

		wld.set<PositionSparse>(entity) = {4.0f, 5.0f, 6.0f};
		expect_changed_consume_exact(query, {entity});

		ecs::CommandBufferST commandBuffer(wld);
		commandBuffer.set<PositionSparse>(entity, {7.0f, 8.0f, 9.0f});
		commandBuffer.commit();
		expect_changed_consume_exact(query, {entity});
	}
}

TEST_CASE("EntityContainer cached entity slot across row swap and archetype move") {
	TestWorld twld;

	const auto targetA = wld.add();
	const auto targetB = wld.add();
	const auto sourceA = wld.add();
	const auto sourceB = wld.add();

	wld.child(sourceA, targetA);
	wld.child(sourceB, targetB);

	const auto* pTargetBBefore = wld.fetch(targetB).pEntity;
	CHECK(pTargetBBefore != nullptr);
	if (pTargetBBefore != nullptr)
		CHECK(*pTargetBBefore == targetB);
	CHECK(wld.target(sourceB, ecs::ChildOf) == targetB);

	wld.del(targetA);

	const auto& targetBAfterDelete = wld.fetch(targetB);
	CHECK(targetBAfterDelete.pEntity != nullptr);
	if (targetBAfterDelete.pEntity != nullptr)
		CHECK(*targetBAfterDelete.pEntity == targetB);
	CHECK(wld.target(sourceB, ecs::ChildOf) == targetB);

	wld.add<Position>(targetB, {1.0f, 2.0f, 3.0f});

	const auto& targetBAfterMove = wld.fetch(targetB);
	CHECK(targetBAfterMove.pEntity != nullptr);
	if (targetBAfterMove.pEntity != nullptr)
		CHECK(*targetBAfterMove.pEntity == targetB);
	CHECK(wld.target(sourceB, ecs::ChildOf) == targetB);
}

TEST_CASE("World set writes back when the proxy finishes") {
	SparseTestWorld twld;

	SUBCASE("chunk-backed component") {
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});

		{
			auto pos = wld.set<Position>(e);
			pos.x = 10.0f;
			pos.y = 11.0f;
			pos.z = 12.0f;

			const auto& current = wld.get<Position>(e);
			CHECK(current.x == doctest::Approx(1.0f));
			CHECK(current.y == doctest::Approx(2.0f));
			CHECK(current.z == doctest::Approx(3.0f));
		}

		const auto& updated = wld.get<Position>(e);
		CHECK(updated.x == doctest::Approx(10.0f));
		CHECK(updated.y == doctest::Approx(11.0f));
		CHECK(updated.z == doctest::Approx(12.0f));
	}

	SUBCASE("sparse component") {
		const auto e = wld.add();
		wld.add<PositionSparse>(e, {4.0f, 5.0f, 6.0f});

		{
			auto pos = wld.set<PositionSparse>(e);
			pos.x = 14.0f;
			pos.y = 15.0f;
			pos.z = 16.0f;

			const auto& current = wld.get<PositionSparse>(e);
			CHECK(current.x == doctest::Approx(4.0f));
			CHECK(current.y == doctest::Approx(5.0f));
			CHECK(current.z == doctest::Approx(6.0f));
		}

		const auto& updated = wld.get<PositionSparse>(e);
		CHECK(updated.x == doctest::Approx(14.0f));
		CHECK(updated.y == doctest::Approx(15.0f));
		CHECK(updated.z == doctest::Approx(16.0f));
	}
}

TEST_CASE("World ids enumeration") {
	SparseTestWorld twld;

	const auto position = wld.add<Position>().entity;
	const auto sparse = wld.add<PositionSparse>().entity;
	const auto emptyTag = wld.add<DontFragmentEmptyTag>().entity;
	const auto payload = wld.add<DontFragmentPayload>().entity;
	const auto relation = wld.add();
	const auto target = wld.add();
	const auto fragmentingPair = ecs::Pair(relation, target);
	const auto parent = wld.add();
	const auto childParent = wld.add();

	SUBCASE("empty entity has no direct ids") {
		const auto e = wld.add();
		cnt::darray<ecs::Entity> ids;
		collect_ids(wld, e, ids);
		CHECK(ids.empty());
		expect_unique_direct_ids(wld, e, ids);
	}

	SUBCASE("complete direct type across storage kinds") {
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
		wld.add<PositionSparse>(e, {4.0f, 5.0f, 6.0f});
		wld.add<DontFragmentEmptyTag>(e);
		wld.add<DontFragmentPayload>(e, {7.0f});
		wld.add(e, fragmentingPair);
		wld.parent(e, parent);
		wld.child(e, childParent);
		wld.name(e, "ids_inspector");

		cnt::darray<ecs::Entity> ids;
		collect_ids(wld, e, ids);
		expect_unique_direct_ids(wld, e, ids);

		const auto archIds = wld.fetch(e).pArchetype->ids_view();
		CHECK(ids.size() == archIds.size() + 3);
		GAIA_FOR((uint32_t)archIds.size()) {
			CHECK(ids[i] == archIds[i]);
		}

		CHECK(contains_id(ids, position));
		CHECK(contains_id(ids, sparse));
		CHECK(contains_id(ids, emptyTag));
		CHECK(contains_id(ids, payload));
		CHECK(contains_id(ids, (ecs::Entity)fragmentingPair));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::ChildOf, childParent)));
		CHECK(contains_id(ids, ecs::GAIA_ID(EntityDesc)));

		CHECK(wld.fetch(e).pArchetype->has(position));
		CHECK(wld.fetch(e).pArchetype->has(sparse));
		CHECK(wld.fetch(e).pArchetype->has((ecs::Entity)fragmentingPair));
		CHECK(wld.fetch(e).pArchetype->has((ecs::Entity)ecs::Pair(ecs::ChildOf, childParent)));
		CHECK_FALSE(wld.fetch(e).pArchetype->has(emptyTag));
		CHECK_FALSE(wld.fetch(e).pArchetype->has(payload));
		CHECK_FALSE(wld.fetch(e).pArchetype->has((ecs::Entity)ecs::Pair(ecs::Parent, parent)));

		uint32_t visited = 0;
		wld.ids_if(e, [&](ecs::Entity id) {
			++visited;
			(void)id;
			return visited < 2;
		});
		CHECK(visited == 2);

		wld.del<DontFragmentEmptyTag>(e);
		wld.del(e, ecs::Pair(ecs::Parent, parent));
		collect_ids(wld, e, ids);
		expect_unique_direct_ids(wld, e, ids);
		CHECK_FALSE(contains_id(ids, emptyTag));
		CHECK_FALSE(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));
		CHECK(contains_id(ids, payload));
	}

	SUBCASE("EntityIdOptions restrict storage and kind") {
		const auto e = wld.add();
		wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
		wld.add<PositionSparse>(e, {4.0f, 5.0f, 6.0f});
		wld.add<DontFragmentEmptyTag>(e);
		wld.add<DontFragmentPayload>(e, {7.0f});
		wld.add(e, fragmentingPair);
		wld.parent(e, parent);
		wld.child(e, childParent);
		wld.name(e, "ids_options");

		const auto archIds = wld.fetch(e).pArchetype->ids_view();
		cnt::darray<ecs::Entity> ids;

		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.archetype());
		expect_unique_direct_ids(wld, e, ids);
		CHECK(ids.size() == archIds.size());
		GAIA_FOR((uint32_t)archIds.size()) {
			CHECK(ids[i] == archIds[i]);
		}
		CHECK_FALSE(contains_id(ids, emptyTag));
		CHECK_FALSE(contains_id(ids, payload));
		CHECK_FALSE(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));

		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.dont_fragment());
		expect_unique_direct_ids(wld, e, ids);
		CHECK(ids.size() == 2);
		CHECK(contains_id(ids, emptyTag));
		CHECK(contains_id(ids, payload));

		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.relation());
		expect_unique_direct_ids(wld, e, ids);
		CHECK(ids.size() == 1);
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));

		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.pairs());
		expect_unique_direct_ids(wld, e, ids);
		CHECK(contains_id(ids, (ecs::Entity)fragmentingPair));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::ChildOf, childParent)));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));
		CHECK_FALSE(contains_id(ids, position));
		CHECK_FALSE(contains_id(ids, emptyTag));

		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.components());
		expect_unique_direct_ids(wld, e, ids);
		CHECK(contains_id(ids, position));
		CHECK(contains_id(ids, sparse));
		CHECK(contains_id(ids, emptyTag));
		CHECK(contains_id(ids, payload));
		CHECK(contains_id(ids, ecs::GAIA_ID(EntityDesc)));
		CHECK_FALSE(contains_id(ids, (ecs::Entity)fragmentingPair));
		CHECK_FALSE(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));
		CHECK_FALSE(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::ChildOf, childParent)));

		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.dont_fragment().relation());
		expect_unique_direct_ids(wld, e, ids);
		CHECK(ids.size() == 3);
		CHECK(contains_id(ids, emptyTag));
		CHECK(contains_id(ids, payload));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Parent, parent)));

		cnt::darray<ecs::Entity> defaultIds;
		collect_ids(wld, e, defaultIds);
		collect_ids(wld, e, ids, ecs::EntityIdOptions{}.components().pairs());
		CHECK(ids.size() == defaultIds.size());
		GAIA_FOR((uint32_t)ids.size()) {
			CHECK(ids[i] == defaultIds[i]);
		}
	}

	SUBCASE("in() includes inherited ids") {
		wld.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));
		const auto prefab = wld.prefab();
		wld.add<Position>(prefab, {9.0f, 0.0f, 0.0f});
		const auto instance = wld.instantiate(prefab);

		CHECK(wld.has<Position>(instance));
		CHECK_FALSE(wld.has_direct(instance, position));

		cnt::darray<ecs::Entity> ids;
		collect_ids(wld, instance, ids);
		expect_unique_direct_ids(wld, instance, ids);
		CHECK_FALSE(contains_id(ids, position));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Is, prefab)));

		collect_ids(wld, instance, ids, ecs::EntityIdOptions{}.components().pairs().in());
		expect_unique_ids(ids);
		CHECK(contains_id(ids, position));
		CHECK(contains_id(ids, (ecs::Entity)ecs::Pair(ecs::Is, prefab)));
		CHECK(wld.has(instance, position));
		CHECK_FALSE(wld.has_direct(instance, position));
	}
}

TEST_CASE("Component storage alignment matches alignof") {
	// Natural alignment is kept as-is, small types are not padded to pointer size.
	static_assert(mem::auto_view_policy<OverAlignedByte>::Alignment == 1);
	static_assert(mem::auto_view_policy<uint16_t>::Alignment == alignof(uint16_t));
	static_assert(mem::auto_view_policy<OverAligned16>::Alignment == 16);
	static_assert(mem::auto_view_policy<OverAligned64>::Alignment == 64);
	static_assert(mem::auto_view_policy<OverAlignedTag>::Alignment == 0);

	TestWorld twld;
	CHECK(wld.add<OverAligned16>().comp.alig() == 16);
	CHECK(wld.add<OverAligned64>().comp.alig() == 64);
}

TEST_CASE("Over-aligned table components stay aligned across archetype moves") {
	TestWorld twld;

	// Each add moves the entity to a new archetype. The 1-byte column ahead of
	// the over-aligned ones forces padding in every layout.
	constexpr uint32_t N = 100;
	cnt::darray<ecs::Entity> entities;
	GAIA_FOR(N) {
		const auto e = wld.add();
		wld.add<OverAlignedByte>(e, {(uint8_t)i});
		wld.add<OverAligned16>(e, {(float)i, 2.0f, 3.0f, 4.0f});
		wld.add<OverAligned64>(e, {i});
		wld.add<OverAlignedTag>(e);
		entities.push_back(e);
	}

	GAIA_FOR(N) {
		const auto e = entities[i];
		const auto& v16 = wld.get<OverAligned16>(e);
		const auto& v64 = wld.get<OverAligned64>(e);
		CHECK(is_aligned_to(&v16, alignof(OverAligned16)));
		CHECK(is_aligned_to(&v64, alignof(OverAligned64)));
		CHECK(v16.x == doctest::Approx((float)i));
		CHECK(v16.w == doctest::Approx(4.0f));
		CHECK(v64.value == i);
		CHECK(wld.get<OverAlignedByte>(e).value == (uint8_t)i);
	}

	// Moving back out of the over-aligned archetypes keeps the remaining data intact.
	GAIA_FOR(N) {
		const auto e = entities[i];
		wld.del<OverAlignedByte>(e);
		const auto& v64 = wld.get<OverAligned64>(e);
		CHECK(is_aligned_to(&v64, alignof(OverAligned64)));
		CHECK(v64.value == i);
	}
}

TEST_CASE("Over-aligned sparse component is aligned") {
	TestWorld twld;

	cnt::darray<ecs::Entity> entities;
	GAIA_FOR(100) {
		const auto e = wld.add();
		wld.add<OverAlignedByte>(e, {(uint8_t)i});
		wld.add<OverAlignedSparse>(e, {i});
		entities.push_back(e);
	}

	GAIA_FOR(100) {
		const auto& value = wld.get<OverAlignedSparse>(entities[i]);
		CHECK(is_aligned_to(&value, alignof(OverAlignedSparse)));
		CHECK(value.value == i);
	}
}

TEST_CASE("Over-aligned runtime table component stays aligned across archetype moves") {
	TestWorld twld;

	constexpr uint32_t Alig = 32;
	const auto& item = add_runtime_component(wld, "Runtime_OverAligned32", Alig, ecs::DataStorageType::Table, Alig);
	CHECK(item.comp.alig() == Alig);

	cnt::darray<ecs::Entity> entities;
	GAIA_FOR(100) {
		const auto e = wld.add();
		wld.add<OverAlignedByte>(e, {(uint8_t)i});
		uint8_t payload[Alig]{};
		payload[0] = (uint8_t)i;
		CHECK(wld.add_raw(e, item.entity, payload, Alig));
		entities.push_back(e);
	}

	GAIA_FOR(100) {
		const auto view = wld.get_raw(entities[i], item.entity);
		CHECK(view.valid());
		if (!view.valid())
			continue;
		CHECK(is_aligned_to(view.data, Alig));
		CHECK(((const uint8_t*)view.data)[0] == (uint8_t)i);
	}
}

struct RegFragSparseComp {
	GAIA_STORAGE(Sparse);
	int v = 77;
};
struct RegDontFragSparseComp {
	GAIA_STORAGE(DontFragment);
	int v = 88;
};

TEST_CASE("EntityBuilder allocates fragmenting sparse payloads") {
	TestWorld twld;
	uint32_t fragHits = 0;
	wld.observer().event(ecs::ObserverEvent::OnAdd).all<RegFragSparseComp>().on_each([&](ecs::Iter&) {
		++fragHits;
	});

	const auto e = wld.add();
	wld.build(e).add<RegFragSparseComp>().commit();
	CHECK(wld.has<RegFragSparseComp>(e));
	CHECK(wld.get<RegFragSparseComp>(e).v == 77);
	CHECK(fragHits == 1);
}

TEST_CASE("Sparse duplicate add ignores existing payload") {
	TestWorld twld;
	uint32_t fragHits = 0;
	uint32_t dfHits = 0;
	wld.observer().event(ecs::ObserverEvent::OnAdd).all<RegFragSparseComp>().on_each([&](ecs::Iter&) {
		++fragHits;
	});
	wld.observer().event(ecs::ObserverEvent::OnAdd).all<RegDontFragSparseComp>().on_each([&](ecs::Iter&) {
		++dfHits;
	});

	const auto e = wld.add();
	wld.add<RegFragSparseComp>(e, {123});
	wld.add<RegFragSparseComp>(e, {999});
	CHECK(wld.get<RegFragSparseComp>(e).v == 123);
	CHECK(fragHits == 1);

	wld.add<RegDontFragSparseComp>(e, {55});
	CHECK(wld.get<RegDontFragSparseComp>(e).v == 55);
	CHECK(dfHits == 1);
	wld.add<RegDontFragSparseComp>(e, {66});
	CHECK(wld.get<RegDontFragSparseComp>(e).v == 55);
	CHECK(dfHits == 1);
}

TEST_CASE("Runtime DontFragment component registration") {
	TestWorld twld;
	const auto& dfItem = add_runtime_component(
			wld, "Runtime_DontFrag_U32", sizeof(uint32_t), ecs::DataStorageType::DontFragment, alignof(uint32_t));
	CHECK(wld.has(dfItem.entity, ecs::DontFragment));
	CHECK(dfItem.comp.storage_type() == ecs::DataStorageType::Sparse);

	const auto e1 = wld.add();
	const auto e2 = wld.add();
	const uint32_t val = 0xCAFEBABEU;
	CHECK(wld.add_raw(e1, dfItem.entity, &val, sizeof(val)));
	CHECK(wld.fetch(e1).pArchetype == wld.fetch(e2).pArchetype);
	const auto raw = wld.get_raw(e1, dfItem.entity);
	CHECK(raw.valid());
	CHECK(*static_cast<const uint32_t*>(raw.data) == val);
}

TEST_CASE("Runtime SoA default save and load") {
	TestWorld twld;
	const uint8_t soaSizes[2] = {sizeof(float), sizeof(float)};
	ecs::ComponentDesc soaDesc{};
	soaDesc.name = util::str_view("Runtime_SoA_Vec2");
	soaDesc.size = sizeof(float) * 2;
	soaDesc.alig = alignof(float);
	soaDesc.soa = 2;
	soaDesc.pSoaSizes = soaSizes;
	const auto& soaItem = wld.add(soaDesc);
	CHECK(soaItem.func_save == nullptr);
	CHECK(soaItem.func_load == nullptr);

	// Allocate two SoA buffers with capacity 4, fill row 1, save row 1, load into dst row 2
	alignas(16) uint8_t srcBuf[64]{};
	alignas(16) uint8_t dstBuf[64]{};
	const std::span<const uint8_t> fieldSpan{soaSizes, 2};
	const float sx = 3.5f;
	const float sy = -7.25f;
	memcpy(mem::data_view_policy_soa_erased::set(srcBuf, alignof(float), fieldSpan, 0, 1, 4), &sx, sizeof(float));
	memcpy(mem::data_view_policy_soa_erased::set(srcBuf, alignof(float), fieldSpan, 1, 1, 4), &sy, sizeof(float));

	ser::bin_stream stream;
	auto serRt = ser::make_serializer(stream);
	soaItem.save(serRt, srcBuf, 1, 2, 4);
	CHECK_FALSE(serRt.failed());
	serRt.seek(0);
	soaItem.load(serRt, dstBuf, 2, 3, 4);
	CHECK_FALSE(serRt.failed());

	float dx = 0.0f;
	float dy = 0.0f;
	memcpy(&dx, mem::data_view_policy_soa_erased::get(dstBuf, alignof(float), fieldSpan, 0, 2, 4), sizeof(float));
	memcpy(&dy, mem::data_view_policy_soa_erased::get(dstBuf, alignof(float), fieldSpan, 1, 2, 4), sizeof(float));
	CHECK(dx == 3.5f);
	CHECK(dy == -7.25f);
}

TEST_CASE("ComponentCacheItem transfer methods cover AoS, SoA, empty, and non-trivial components") {
	TestWorld twld;

	// 1. Runtime AoS (plain memcpy/memmove fallback)
	{
		const auto& item = add_runtime_component(
				wld, "Runtime_Transfer_AoS", sizeof(uint32_t) * 2, ecs::DataStorageType::Table, alignof(uint32_t));
		uint32_t src[6] = {10u, 20u, 30u, 40u, 50u, 60u};
		uint32_t dst[6] = {};
		item.ctor_copy(dst, src, 1, 2, 3, 3);
		CHECK(dst[2] == 50u);
		CHECK(dst[3] == 60u);
		item.ctor_move(dst, src, 0, 1, 3, 3);
		CHECK(dst[0] == 30u);
		CHECK(dst[1] == 40u);
		item.copy(dst, src, 2, 0, 3, 3);
		CHECK(dst[4] == 10u);
		CHECK(dst[5] == 20u);
		// Same-buffer move between distinct rows
		item.move(dst, dst, 0, 2, 3, 3);
		CHECK(dst[0] == 10u);
		CHECK(dst[1] == 20u);
	}

	// 2. Runtime SoA
	{
		const uint8_t soaSizes[2] = {sizeof(float), sizeof(int32_t)};
		ecs::ComponentDesc soaDesc{};
		soaDesc.name = util::str_view("Runtime_Transfer_SoA");
		soaDesc.size = sizeof(float) + sizeof(int32_t);
		soaDesc.alig = alignof(float);
		soaDesc.soa = 2;
		soaDesc.pSoaSizes = soaSizes;
		const auto& soaItem = wld.add(soaDesc);
		const std::span<const uint8_t> fieldSpan{soaSizes, 2};

		alignas(16) uint8_t srcBuf[64]{};
		alignas(16) uint8_t dstBuf[64]{};
		const float fVal = 6.25f;
		const int32_t iVal = -99;
		memcpy(mem::data_view_policy_soa_erased::set(srcBuf, alignof(float), fieldSpan, 0, 1, 4), &fVal, sizeof(float));
		memcpy(mem::data_view_policy_soa_erased::set(srcBuf, alignof(float), fieldSpan, 1, 1, 4), &iVal, sizeof(int32_t));

		soaItem.ctor_copy(dstBuf, srcBuf, 2, 1, 4, 4);
		float outF = 0.0f;
		int32_t outI = 0;
		memcpy(&outF, mem::data_view_policy_soa_erased::get(dstBuf, alignof(float), fieldSpan, 0, 2, 4), sizeof(float));
		memcpy(&outI, mem::data_view_policy_soa_erased::get(dstBuf, alignof(float), fieldSpan, 1, 2, 4), sizeof(int32_t));
		CHECK(outF == 6.25f);
		CHECK(outI == -99);

		soaItem.ctor_move(dstBuf, dstBuf, 3, 2, 4, 4);
		outF = 0.0f;
		outI = 0;
		memcpy(&outF, mem::data_view_policy_soa_erased::get(dstBuf, alignof(float), fieldSpan, 0, 3, 4), sizeof(float));
		memcpy(&outI, mem::data_view_policy_soa_erased::get(dstBuf, alignof(float), fieldSpan, 1, 3, 4), sizeof(int32_t));
		CHECK(outF == 6.25f);
		CHECK(outI == -99);
	}

	// 3. Size-0 empty runtime tag (no-op fallback)
	{
		const auto& emptyItem = add_runtime_component(wld, "Runtime_Transfer_Empty", 0, ecs::DataStorageType::Table, 1);
		uint8_t dummyA[2] = {1, 3};
		uint8_t dummyB[2] = {2, 4};
		emptyItem.ctor_copy(dummyA, dummyB, 0, 1, 2, 2);
		emptyItem.ctor_move(dummyA, dummyB, 0, 1, 2, 2);
		emptyItem.copy(dummyA, dummyB, 0, 1, 2, 2);
		emptyItem.move(dummyA, dummyB, 0, 1, 2, 2);
		CHECK(dummyA[0] == 1);
		CHECK(dummyA[1] == 3);
		CHECK(dummyB[0] == 2);
		CHECK(dummyB[1] == 4);
	}

	// 4. Typed non-trivial component (dispatches lifecycle callbacks)
	{
		const auto& ntItem = wld.add<PositionNonTrivial>();
		alignas(PositionNonTrivial) uint8_t srcStorage[sizeof(PositionNonTrivial) * 2]{};
		alignas(PositionNonTrivial) uint8_t dstStorage[sizeof(PositionNonTrivial) * 2]{};
		auto* pSrc = reinterpret_cast<PositionNonTrivial*>(srcStorage);
		auto* pDst = reinterpret_cast<PositionNonTrivial*>(dstStorage);
		new (&pSrc[0]) PositionNonTrivial{1.0f, 2.0f, 3.0f};
		new (&pSrc[1]) PositionNonTrivial{4.0f, 5.0f, 6.0f};

		ntItem.ctor_copy(dstStorage, srcStorage, 0, 0, 2, 2);
		ntItem.ctor_move(dstStorage, srcStorage, 1, 1, 2, 2);
		CHECK(pDst[0].x == 1.0f);
		CHECK(pDst[0].z == 3.0f);
		CHECK(pDst[1].x == 4.0f);
		CHECK(pDst[1].z == 6.0f);

		ntItem.copy(dstStorage, srcStorage, 1, 0, 2, 2);
		CHECK(pDst[1].x == 1.0f);
		ntItem.move(dstStorage, dstStorage, 0, 1, 2, 2);
		CHECK(pDst[0].x == 1.0f);

		pDst[0].~PositionNonTrivial();
		pDst[1].~PositionNonTrivial();
		pSrc[0].~PositionNonTrivial();
		pSrc[1].~PositionNonTrivial();
	}
}

TEST_CASE("Chunk::modify works on typed pairs with version bump and set hook") {
	struct PairModifyTag {};
	TestWorld twld;

	const auto e = wld.add();
	wld.add<ecs::pair<Position, PairModifyTag>>(e, {1.0f, 2.0f, 3.0f});
	const auto& posItem = wld.add<Position>();
	const auto& tagItem = wld.add<PairModifyTag>();
	const auto pairId = ecs::Pair(posItem.entity, tagItem.entity);

#if GAIA_ENABLE_SET_HOOKS
	static uint32_t pairSetHookHits = 0;
	pairSetHookHits = 0;
	ecs::ComponentCache::hooks(posItem).func_set = [](const ecs::World&, const ecs::ComponentRecord&, ecs::Chunk&) {
		++pairSetHookHits;
	};
#endif

	auto qChanged = wld.query().all<ecs::pair<Position, PairModifyTag>>().changed(pairId);
	uint32_t hits = 0;
	qChanged.each([&](ecs::Iter&) {
		++hits;
	});
	CHECK(hits == 1);
	wld.update();
	CHECK(qChanged.count() == 0);

	auto& ec = wld.fetch(e);
	ec.pChunk->modify<ecs::pair<Position, PairModifyTag>, false>();
	CHECK(qChanged.count() == 1);
#if GAIA_ENABLE_SET_HOOKS
	CHECK(pairSetHookHits == 0);
#endif

	hits = 0;
	qChanged.each([&](ecs::Iter&) {
		++hits;
	});
	CHECK(hits == 1);
	wld.update();
	CHECK(qChanged.count() == 0);

	ec.pChunk->modify<ecs::pair<Position, PairModifyTag>, true>();
	CHECK(qChanged.count() == 1);
#if GAIA_ENABLE_SET_HOOKS
	CHECK(pairSetHookHits == 1);
#endif
}

TEST_CASE("DontFragment component detached when component entity is deleted") {
	TestWorld twld;
	const auto& dfItem = add_runtime_component(
			wld, "Runtime_DontFrag_DeleteTest", sizeof(uint32_t), ecs::DataStorageType::DontFragment, alignof(uint32_t));
	const auto e1 = wld.add();
	const auto e2 = wld.add();
	const uint32_t v = 77U;
	CHECK(wld.add_raw(e1, dfItem.entity, &v, sizeof(v)));
	CHECK(wld.add_raw(e2, dfItem.entity, &v, sizeof(v)));
	CHECK(wld.has(e1, dfItem.entity));
	CHECK(wld.has(e2, dfItem.entity));

	wld.del(dfItem.entity);
	CHECK_FALSE(wld.has(e1, dfItem.entity));
	CHECK_FALSE(wld.has(e2, dfItem.entity));
}

TEST_CASE("ComponentCacheItem::cmp rejects raw memcmp for runtime SoA") {
	TestWorld twld;
	const uint8_t soaSizes[2] = {sizeof(float), sizeof(float)};
	ecs::ComponentDesc soaDesc{};
	soaDesc.name = util::str_view("Runtime_SoA_CmpTest");
	soaDesc.size = sizeof(float) * 2;
	soaDesc.alig = alignof(float);
	soaDesc.soa = 2;
	soaDesc.pSoaSizes = soaSizes;
	const auto& soaItem = wld.add(soaDesc);
	CHECK(soaItem.func_cmp == nullptr);
#if !GAIA_ASSERT_ENABLED
	alignas(16) uint8_t bufA[32]{};
	alignas(16) uint8_t bufB[32]{};
	CHECK_FALSE(soaItem.cmp(bufA, bufB));
#endif
}

TEST_CASE("Runtime SoA preserves field values across move, swap, and binary save/load") {
	TestWorld twld;
	const uint8_t soaSizes[4] = {sizeof(uint32_t), sizeof(uint16_t), sizeof(uint8_t), sizeof(double)};
	ecs::ComponentDesc desc{};
	desc.name = util::str_view("Runtime_SoA_LinearOps");
	desc.size = sizeof(uint32_t) + sizeof(uint16_t) + sizeof(uint8_t) + sizeof(double);
	desc.alig = 16;
	desc.soa = 4;
	desc.pSoaSizes = soaSizes;
	const auto& item = wld.add(desc);

	const uint32_t cap = 4;
	const uint32_t bytes = item.calc_new_mem_offset(0, cap);
	CHECK(bytes % item.comp.alig() == 0U);
	cnt::darray<uint8_t> bufA(bytes + 16U);
	cnt::darray<uint8_t> bufB(bytes + 16U);
	memset(bufA.data(), 0, bufA.size());
	memset(bufB.data(), 0, bufB.size());
	auto* pA = (uint8_t*)mem::align<16>((uintptr_t)bufA.data());
	auto* pB = (uint8_t*)mem::align<16>((uintptr_t)bufB.data());
	const std::span<const uint8_t> fieldSpan{soaSizes, 4};

	auto writeRow = [&](uint8_t* base, uint32_t row, uint32_t a, uint16_t b, uint8_t c, double d) {
		memcpy(mem::data_view_policy_soa_erased::set(base, 16, fieldSpan, 0, row, cap), &a, sizeof(a));
		memcpy(mem::data_view_policy_soa_erased::set(base, 16, fieldSpan, 1, row, cap), &b, sizeof(b));
		memcpy(mem::data_view_policy_soa_erased::set(base, 16, fieldSpan, 2, row, cap), &c, sizeof(c));
		memcpy(mem::data_view_policy_soa_erased::set(base, 16, fieldSpan, 3, row, cap), &d, sizeof(d));
	};
	auto checkRow = [&](const uint8_t* base, uint32_t row, uint32_t ea, uint16_t eb, uint8_t ec, double ed) {
		uint32_t a = 0;
		uint16_t b = 0;
		uint8_t c = 0;
		double d = 0.0;
		memcpy(&a, mem::data_view_policy_soa_erased::get(base, 16, fieldSpan, 0, row, cap), sizeof(a));
		memcpy(&b, mem::data_view_policy_soa_erased::get(base, 16, fieldSpan, 1, row, cap), sizeof(b));
		memcpy(&c, mem::data_view_policy_soa_erased::get(base, 16, fieldSpan, 2, row, cap), sizeof(c));
		memcpy(&d, mem::data_view_policy_soa_erased::get(base, 16, fieldSpan, 3, row, cap), sizeof(d));
		CHECK(a == ea);
		CHECK(b == eb);
		CHECK(c == ec);
		CHECK(d == ed);
	};

	writeRow(pA, 0, 101U, 202U, 7U, 3.25);
	writeRow(pA, 1, 303U, 404U, 9U, -6.5);

	// Test O(K) move & swap via copy/move/swap
	item.copy(pB, pA, 2, 0, cap, cap);
	item.move(pB, pA, 3, 1, cap, cap);
	checkRow(pB, 2, 101U, 202U, 7U, 3.25);
	checkRow(pB, 3, 303U, 404U, 9U, -6.5);

	item.swap(pB, pB, 2, 3, cap, cap);
	checkRow(pB, 2, 303U, 404U, 9U, -6.5);
	checkRow(pB, 3, 101U, 202U, 7U, 3.25);

	// Test O(K + N*K) save/load round-trip
	ser::bin_stream s;
	auto serObj = ser::make_serializer(s);
	item.save(serObj, pB, 2, 4, cap);
	serObj.seek(0);
	memset(pA, 0, bytes);
	item.load(serObj, pA, 0, 2, cap);
	checkRow(pA, 0, 303U, 404U, 9U, -6.5);
	checkRow(pA, 1, 101U, 202U, 7U, 3.25);
}

TEST_CASE("SoA ECS view proxy-to-proxy assignment writes through") {
	auto verifyView = [](auto&& assignFn, PositionSoA expected0) {
		TestWorld twld;
		const auto e0 = wld.add();
		const auto e1 = wld.add();
		wld.add<PositionSoA>(e0, {1.0f, 10.0f, 100.0f});
		wld.add<PositionSoA>(e1, {2.0f, 20.0f, 200.0f});

		wld.query().all<PositionSoA&>().each([&](ecs::Iter& it) {
			assignFn(it);
		});

		const auto got = wld.get<PositionSoA>(e0);
		CHECK(got.x == expected0.x);
		CHECK(got.y == expected0.y);
		CHECK(got.z == expected0.z);
	};

	SUBCASE("view_mut row") {
		verifyView(
				[](ecs::Iter& it) {
					auto v = it.view_mut<PositionSoA>();
					auto dst = v[0];
					auto dstCopy = dst;
					dstCopy = v[1];
				},
				{2.0f, 20.0f, 200.0f});
	}

	SUBCASE("sview_mut row") {
		verifyView(
				[](ecs::Iter& it) {
					auto v = it.sview_mut<PositionSoA>();
					auto dst = v[0];
					auto dstCopy = dst;
					dstCopy = v[1];
				},
				{2.0f, 20.0f, 200.0f});
	}

	SUBCASE("view_any_mut row") {
		verifyView(
				[](ecs::Iter& it) {
					auto v = it.view_any_mut<PositionSoA>();
					auto dst = v[0];
					auto dstCopy = dst;
					dstCopy = v[1];
				},
				{2.0f, 20.0f, 200.0f});
	}

	SUBCASE("view_any_mut field") {
		verifyView(
				[](ecs::Iter& it) {
					auto v = it.view_any_mut<PositionSoA>();
					auto y = v.set<1>();
					auto dst = y[0];
					auto dstCopy = dst;
					dstCopy = y[1];
				},
				{1.0f, 20.0f, 100.0f});
	}

	SUBCASE("core::swap on ECS SoA view proxies swaps underlying values") {
		TestWorld twld;
		const auto e0 = wld.add();
		const auto e1 = wld.add();
		wld.add<PositionSoA>(e0, {1.0f, 10.0f, 100.0f});
		wld.add<PositionSoA>(e1, {2.0f, 20.0f, 200.0f});

		wld.query().all<PositionSoA&>().each([](ecs::Iter& it) {
			auto v = it.view_mut<PositionSoA>();
			auto p0 = v[0];
			auto p1 = v[1];
			core::swap(p0, p1);
		});
		CHECK(wld.get<PositionSoA>(e0) == PositionSoA{2.0f, 20.0f, 200.0f});
		CHECK(wld.get<PositionSoA>(e1) == PositionSoA{1.0f, 10.0f, 100.0f});

		wld.query().all<PositionSoA&>().each([](ecs::Iter& it) {
			auto v = it.view_any_mut<PositionSoA>();
			auto y = v.set<1>();
			auto f0 = y[0];
			auto f1 = y[1];
			core::swap(f0, f1);
		});
		CHECK(wld.get<PositionSoA>(e0) == PositionSoA{2.0f, 10.0f, 200.0f});
		CHECK(wld.get<PositionSoA>(e1) == PositionSoA{1.0f, 20.0f, 100.0f});

		// Cross-component SoA write proxies must not implicitly convert via their shared state base
		static_assert(!std::is_assignable_v<
									ecs::detail::SoATermRowWriteProxy<PositionSoA>&, ecs::detail::SoATermRowWriteProxy<RotationSoA>>);
		// Cross-field assignment through ElementProxy must remain unambiguous via value conversion
		static_assert(std::is_assignable_v<
									ecs::detail::SoATermFieldWriteProxy<PositionSoA, 0>::ElementProxy&,
									ecs::detail::SoATermFieldWriteProxy<PositionSoA, 1>::ElementProxy>);
	}
}

TEST_CASE("Indexed sview_any_mut and entity-backed SoA fallback views") {
	SUBCASE("sview_any_mut(termIdx) writes AoS, SoA, and sparse values without triggering OnSet") {
		TestWorld twld;
		const auto e0 = wld.add();
		const auto e1 = wld.add();
		wld.add<Position>(e0, {1.0f, 2.0f, 3.0f});
		wld.add<Position>(e1, {4.0f, 5.0f, 6.0f});
		wld.add<PositionSoA>(e0, {10.0f, 20.0f, 30.0f});
		wld.add<PositionSoA>(e1, {40.0f, 50.0f, 60.0f});
		wld.add<PositionSparse>(e0, {7.0f, 8.0f, 9.0f});
		wld.add<PositionSparse>(e1, {11.0f, 12.0f, 13.0f});

		uint32_t posSetHits = 0;
		uint32_t soaSetHits = 0;
		uint32_t spSetHits = 0;
#if GAIA_OBSERVERS_ENABLED
		wld.observer().event(ecs::ObserverEvent::OnSet).all<Position>().on_each([&](ecs::Iter&) {
			++posSetHits;
		});
		wld.observer().event(ecs::ObserverEvent::OnSet).all<PositionSoA>().on_each([&](ecs::Iter&) {
			++soaSetHits;
		});
		wld.observer().event(ecs::ObserverEvent::OnSet).all<PositionSparse>().on_each([&](ecs::Iter&) {
			++spSetHits;
		});
#endif

		auto qChanged = wld.query().all<Position>().changed<Position>();
		qChanged.each([](const Position&) {});

		wld.query().all<Position&>().all<PositionSoA&>().all<PositionSparse&>().each([](ecs::Iter& it) {
			auto pv = it.sview_any_mut<Position>(0);
			auto sv = it.sview_any_mut<PositionSoA>(1);
			auto spv = it.sview_any_mut<PositionSparse>(2);
			auto sy = sv.set<1>();
			GAIA_FOR(it.size()) {
				pv[i].x += 100.0f;
				sy[i] += 5.0f;
				spv[i].z += 1.0f;
			}
		});

		CHECK(wld.get<Position>(e0).x == 101.0f);
		CHECK(wld.get<Position>(e1).x == 104.0f);
		CHECK(wld.get<PositionSoA>(e0).y == 25.0f);
		CHECK(wld.get<PositionSoA>(e1).y == 55.0f);
		CHECK(wld.get<PositionSparse>(e0).z == 10.0f);
		CHECK(wld.get<PositionSparse>(e1).z == 14.0f);
		CHECK(posSetHits == 0U);
		CHECK(soaSetHits == 0U);
		CHECK(spSetHits == 0U);
		CHECK(qChanged.count() == 0U);
	}

	SUBCASE("entity-backed inherited SoA view_any, view_any_mut, and sview_any_mut proxies") {
		TestWorld twld;
		const auto soaId = wld.add<PositionSoA>().entity;
		wld.add(soaId, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

		const auto prefab = wld.prefab();
		wld.add<PositionSoA>(prefab, {1.0f, 10.0f, 100.0f});
		const auto inst0 = wld.instantiate(prefab);
		const auto inst1 = wld.instantiate(prefab);
		wld.add<Position>(inst0, {1.0f, 0.0f, 0.0f});
		wld.add<Position>(inst1, {2.0f, 0.0f, 0.0f});

		// Read inherited SoA via entity-backed view_any row and field accessors
		wld.query().all<Position>().all<PositionSoA>().each([](ecs::Iter& it) {
			const auto v = it.view_any<PositionSoA>();
			const auto y = v.get<1>();
			GAIA_FOR(it.size()) {
				CHECK(v[i].x == 1.0f);
				CHECK(y[i] == 10.0f);
			}
		});

		// Silent field write materializes local override and preserves prefab value
		wld.query().all<Position>().all<PositionSoA&>().each([](ecs::Iter& it) {
			const auto pv = it.view<Position>();
			auto v = it.sview_any_mut<PositionSoA>();
			auto x = v.set<0>();
			auto y = v.set<1>();
			GAIA_FOR(it.size()) {
				if (pv[i].x == 1.0f)
					x[i] = 5.0f;
				else
					y[i] += 7.0f;
			}
		});
		CHECK(wld.get<PositionSoA>(prefab) == PositionSoA{1.0f, 10.0f, 100.0f});
		CHECK(wld.get<PositionSoA>(inst0) == PositionSoA{5.0f, 10.0f, 100.0f});
		CHECK(wld.get<PositionSoA>(inst1) == PositionSoA{1.0f, 17.0f, 100.0f});

		// Tracked row and field writes on fresh entity-backed inherited instances
		const auto inst2 = wld.instantiate(prefab);
		const auto inst3 = wld.instantiate(prefab);
		wld.add<Position>(inst2, {3.0f, 0.0f, 0.0f});
		wld.add<Position>(inst3, {4.0f, 0.0f, 0.0f});
		wld.query().all<Position>().all<PositionSoA&>().each([](ecs::Iter& it) {
			const auto pv = it.view<Position>();
			auto v = it.view_any_mut<PositionSoA>();
			auto z = v.set<2>();
			GAIA_FOR(it.size()) {
				if (pv[i].x == 3.0f) {
					const auto cur = (PositionSoA)v[i];
					v[i] = PositionSoA{cur.x + 2.0f, cur.y + 3.0f, cur.z};
				} else if (pv[i].x == 4.0f) {
					z[i] += 50.0f;
				}
			}
		});
		CHECK(wld.get<PositionSoA>(prefab) == PositionSoA{1.0f, 10.0f, 100.0f});
		CHECK(wld.get<PositionSoA>(inst2) == PositionSoA{3.0f, 13.0f, 100.0f});
		CHECK(wld.get<PositionSoA>(inst3) == PositionSoA{1.0f, 10.0f, 150.0f});
	}
}

namespace {
	struct SnapshotTestSparseA {
		GAIA_STORAGE(Sparse);
		uint32_t value = 0;
	};

	struct SnapshotTestSparseB {
		GAIA_STORAGE(Sparse);
		uint32_t value = 0;
	};

	struct SnapshotTestTagSmall1 {};
	struct SnapshotTestTagLarge {};
	struct SnapshotTestTagSmall2 {};
} // namespace

TEST_CASE("Iter entity snapshot spills to heap cleanly across chunk sizes, nesting, and parallel runs") {
	static_assert(sizeof(ecs::Iter) <= 1024, "Iter should stay well below one stack page");

	SUBCASE("Small, large, and small chunks share one Iter snapshot buffer") {
		TestWorld twld;

		cnt::darray<ecs::Entity> allEnts;
		auto makeEnt = [&](uint32_t val, uint32_t bucket) {
			const auto e = wld.add();
			wld.add<Position>(e, {(float)val, 0.0f, 0.0f});
			wld.add<SnapshotTestSparseA>(e, {val});
			if (bucket == 0)
				wld.add<SnapshotTestTagSmall1>(e);
			else if (bucket == 1)
				wld.add<SnapshotTestTagLarge>(e);
			else
				wld.add<SnapshotTestTagSmall2>(e);
			allEnts.push_back(e);
		};

		// Small chunk (<= 16), large chunk (> 16, spills to heap), then small chunk (<= 16)
		GAIA_FOR(6U) makeEnt(100U + i, 0U);
		GAIA_FOR(120U) makeEnt(1000U + i, 1U);
		GAIA_FOR(5U) makeEnt(2000U + i, 2U);

		uint32_t chunksSeen = 0;
		uint32_t rowsSeen = 0;
		wld.query().all<Position>().all<SnapshotTestSparseA&>().each([&](ecs::Iter& it) {
			++chunksSeen;
			auto sparse = it.view_any_mut<SnapshotTestSparseA>();
			GAIA_FOR(it.size()) {
				sparse[i].value += 7U;
				++rowsSeen;
			}
		});

		CHECK(chunksSeen >= 3U);
		CHECK(rowsSeen == allEnts.size());
		for (auto e: allEnts) {
			const auto expected = (uint32_t)wld.get<Position>(e).x + 7U;
			CHECK(wld.get<SnapshotTestSparseA>(e).value == expected);
		}
	}

	SUBCASE("Nested mutable sparse queries keep independent heap snapshots") {
		TestWorld twld;

		cnt::darray<ecs::Entity> outerEnts;
		cnt::darray<ecs::Entity> innerEnts;
		GAIA_FOR(40U) {
			const auto e = wld.add();
			wld.add<Position>(e, {(float)i, 0.0f, 0.0f});
			wld.add<SnapshotTestSparseA>(e, {i + 1U});
			outerEnts.push_back(e);
		}
		GAIA_FOR(50U) {
			const auto e = wld.add();
			wld.add<Acceleration>(e, {(float)i, 0.0f, 0.0f});
			wld.add<SnapshotTestSparseB>(e, {i + 10U});
			innerEnts.push_back(e);
		}

		auto innerQ = wld.query().all<Acceleration>().all<SnapshotTestSparseB&>();
		uint32_t outerChunks = 0;
		wld.query().all<Position>().all<SnapshotTestSparseA&>().each([&](ecs::Iter& outerIt) {
			++outerChunks;
			auto outerView = outerIt.view_any_mut<SnapshotTestSparseA>();
			const auto outerSize = outerIt.size();
			CHECK(outerSize > 16U);

			innerQ.each([&](ecs::Iter& innerIt) {
				auto innerView = innerIt.view_any_mut<SnapshotTestSparseB>();
				CHECK(innerIt.size() > 16U);
				GAIA_FOR(innerIt.size()) innerView[i].value += 1U;
			});

			// Outer view must still read and mutate its own intact snapshot after inner Iter destroyed
			GAIA_FOR(outerSize) {
				outerView[i].value += 100U;
			}
		});

		CHECK(outerChunks >= 1U);
		GAIA_EACH(outerEnts) CHECK(wld.get<SnapshotTestSparseA>(outerEnts[i]).value == i + 101U);
		GAIA_EACH(innerEnts) CHECK(wld.get<SnapshotTestSparseB>(innerEnts[i]).value == i + 10U + outerChunks);
	}

	SUBCASE("Parallel mutable sparse iteration allocates per-worker snapshots safely") {
		TestWorld twld;

		constexpr uint32_t N = 600U;
		cnt::darray<ecs::Entity> ents;
		ents.reserve(N);
		GAIA_FOR(N) {
			const auto e = wld.add();
			wld.add<Position>(e, {(float)i, 0.0f, 0.0f});
			wld.add<SnapshotTestSparseA>(e, {i});
			ents.push_back(e);
		}

		wld.query().all<Position>().all<SnapshotTestSparseA&>().each(
				[](ecs::Iter& it) {
					auto sparse = it.view_any_mut<SnapshotTestSparseA>();
					GAIA_FOR(it.size()) sparse[i].value += 3U;
				},
				ecs::QueryExecType::Parallel);

		GAIA_FOR(N) CHECK(wld.get<SnapshotTestSparseA>(ents[i]).value == i + 3U);
	}
}

namespace {
	struct CopyRehashPad {
		uint64_t words[64]{};
	};

	struct CopyRehashDf {
		GAIA_STORAGE(DontFragment);
		uint32_t value = 0;
	};
} // namespace

TEST_CASE("Storage - copy_n survives m_sparseComponentsByComp rehash across chunks") {
	TestWorld twld;

	cnt::darray<ecs::Entity> extraComps;
	extraComps.reserve(48U);
	GAIA_FOR(48U) {
		char nameBuf[32];
		std::snprintf(nameBuf, sizeof(nameBuf), "CopyRehashDfComp_%u", i);
		ecs::ComponentDesc desc{};
		desc.name = util::str_view(nameBuf);
		desc.size = sizeof(uint32_t);
		desc.alig = alignof(uint32_t);
		desc.storageType = ecs::DataStorageType::DontFragment;
		extraComps.push_back(wld.add(desc).entity);
	}

	const auto src = wld.add();
	wld.add<CopyRehashPad>(src);
	wld.add<CopyRehashDf>(src, {77U});
	const auto other = wld.add();

	bool rehashed = false;
	cnt::darray<ecs::Entity> clones;
	constexpr uint32_t CloneCnt = 300U;
	clones.reserve(CloneCnt);
	wld.copy_n(src, CloneCnt, [&](ecs::Entity e) {
		clones.push_back(e);
		if (!rehashed) {
			rehashed = true;
			GAIA_EACH(extraComps) {
				const uint32_t v = i + 1U;
				wld.add_raw(other, extraComps[i], &v, sizeof(v));
			}
		}
	});

	CHECK(clones.size() == CloneCnt);
	for (const auto e: clones) {
		CHECK(wld.has<CopyRehashDf>(e));
		CHECK(wld.get<CopyRehashDf>(e).value == 77U);
	}
}
