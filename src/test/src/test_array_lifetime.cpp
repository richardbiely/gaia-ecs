#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS
#include <doctest/doctest.h>

#if defined(GAIA_TEST_SINGLE_HEADER) && GAIA_TEST_SINGLE_HEADER
	#include <gaia.h>
#else
	#include "gaia/cnt/bitset.h"
	#include "gaia/cnt/darray.h"
	#include "gaia/cnt/darray_ext.h"
	#include "gaia/cnt/darray_ext_soa.h"
	#include "gaia/cnt/darray_soa.h"
	#include "gaia/cnt/dbitset.h"
	#include "gaia/cnt/fwd_llist.h"
	#include "gaia/cnt/paged_storage.h"
	#include "gaia/cnt/sarray_ext.h"
	#include "gaia/cnt/sarray_ext_soa.h"
	#include "gaia/cnt/sparse_storage.h"
	#include "gaia/mem/paged_allocator.h"
#endif

using namespace gaia;

namespace {
	//! Owning value that counts every live object, including moved-from objects.
	struct ArrayOwner {
		inline static int live = 0;
		int* value;

		ArrayOwner(int v = 42): value(new int(v)) {
			++live;
		}
		ArrayOwner(const ArrayOwner& other): ArrayOwner(*other.value) {}
		ArrayOwner(ArrayOwner&& other) noexcept: value(other.value) {
			other.value = nullptr;
			++live;
		}
		ArrayOwner& operator=(const ArrayOwner& other) {
			if (this != &other) {
				delete value;
				value = new int(*other.value);
			}
			return *this;
		}
		ArrayOwner& operator=(ArrayOwner&& other) noexcept {
			if (this != &other) {
				delete value;
				value = other.value;
				other.value = nullptr;
			}
			return *this;
		}
		~ArrayOwner() {
			delete value;
			--live;
		}
	};

	//! Exercises capacity changes without constructing spare objects.
	template <typename Array>
	void array_capacity_lifetime() {
		REQUIRE(ArrayOwner::live == 0);
		{
			Array values;
			values.reserve(8);
			CHECK(values.empty());
			CHECK(ArrayOwner::live == 0);
			values.resize(2);
			CHECK(ArrayOwner::live == 2);
			CHECK(*values[0].value == 42);
			values[0] = ArrayOwner(7);
			values.reserve(16);
			CHECK(ArrayOwner::live == 2);
			CHECK(*values[0].value == 7);
			values.resize(20);
			CHECK(ArrayOwner::live == 20);
			CHECK(*values.back().value == 42);
			values.resize(1);
			CHECK(ArrayOwner::live == 1);
			values.clear();
			CHECK(ArrayOwner::live == 0);
		}
		CHECK(ArrayOwner::live == 0);
		{
			Array values(6);
			CHECK(ArrayOwner::live == 6);
			CHECK(*values.back().value == 42);
		}
		CHECK(ArrayOwner::live == 0);
		{
			Array values;
			for (int i = 0; i < 12; ++i)
				values.emplace_back(i);
			CHECK(ArrayOwner::live == 12);
			for (int i = 0; i < 12; ++i)
				CHECK(*values[(uint32_t)i].value == i);
			values.insert(values.begin() + 1, ArrayOwner(50));
			CHECK(ArrayOwner::live == 13);
			CHECK(*values[1].value == 50);
			CHECK(*values[2].value == 1);
			Array copy(values);
			CHECK(ArrayOwner::live == 26);
			copy = values;
			CHECK(ArrayOwner::live == 26);
		}
		CHECK(ArrayOwner::live == 0);
	}
} // namespace

TEST_CASE("Array lifetime - capacity contains only live size") {
	SUBCASE("heap") {
		array_capacity_lifetime<cnt::darray<ArrayOwner>>();
	}
	SUBCASE("inline and heap") {
		array_capacity_lifetime<cnt::darray_ext<ArrayOwner, 4>>();
	}
}

TEST_CASE("Array lifetime - inline relocation and destruction") {
	using Array = cnt::darray_ext<ArrayOwner, 4>;
	REQUIRE(ArrayOwner::live == 0);
	{
		Array source(2);
		Array moved(GAIA_MOV(source));
		CHECK(source.empty());
		CHECK(ArrayOwner::live == 2);
		source.emplace_back(8);
		Array dest(3);
		dest = GAIA_MOV(moved);
		CHECK(ArrayOwner::live == 3);
		CHECK(moved.empty());
		moved.resize(2);
		CHECK(ArrayOwner::live == 5);
		moved.resize(7);
		CHECK(ArrayOwner::live == 10);
		CHECK(*moved.back().value == 42);
		dest = GAIA_MOV(moved);
		CHECK(ArrayOwner::live == 8);
		CHECK(*dest.back().value == 42);
	}
	CHECK(ArrayOwner::live == 0);
}

TEST_CASE("Array lifetime - reserve supports non-default-constructible values") {
	struct Value {
		int value;
		Value() = delete;
		explicit Value(int v): value(v) {}
		Value(Value&& other) noexcept: value(other.value) {}
		Value& operator=(Value&&) = default;
	};
	cnt::darray<Value> values;
	values.reserve(1);
	values.emplace_back(17);
	values.reserve(4);
	CHECK(values[0].value == 17);
	while (values.size() < values.capacity())
		values.emplace_back(17);
	values.emplace_back(values[0].value);
	CHECK(values.back().value == 17);
}

TEST_CASE("Array lifetime - sparse pages destroy only occupied slots") {
	REQUIRE(ArrayOwner::live == 0);
	{
		cnt::detail::sparse_page<ArrayOwner, 16, mem::DefaultAllocatorAdaptor> page;
		page.add();
		page.set_id(9) = 0;
		page.add_data(9, ArrayOwner(19));
		CHECK(ArrayOwner::live == 1);
		CHECK(*page.get_data(9).value == 19);
	}
	CHECK(ArrayOwner::live == 0);
}

namespace {
	//! Forces retention to use ownership-transferring moves.
	struct ArrayMoveOnly: ArrayOwner {
		using ArrayOwner::ArrayOwner;
		ArrayMoveOnly(ArrayMoveOnly&&) = default;
		ArrayMoveOnly& operator=(ArrayMoveOnly&&) = default;
	};

	//! Checks compaction into rejected slots, tail destruction, and predicate order.
	template <typename Array>
	void array_retain_lifetime() {
		REQUIRE(ArrayOwner::live == 0);
		{
			Array values;
			CHECK(values.retain([](const auto&) {
				return false;
			}) == 0);
			for (int i = 0; i < 6; ++i)
				values.emplace_back(i);
			int visited = 0;
			CHECK(values.retain([&](const auto& value) {
				CHECK(*value.value == visited++);
				return *value.value % 2 != 0;
			}) == 3);
			CHECK(visited == 6);
			CHECK(ArrayOwner::live == 3);
			for (int i = 0; i < 3; ++i)
				CHECK(*values[(uint32_t)i].value == 2 * i + 1);
			CHECK(values.retain([](const auto&) {
				return true;
			}) == 3);
			CHECK(ArrayOwner::live == 3);
			CHECK(values.retain([](const auto&) {
				return false;
			}) == 0);
			CHECK(ArrayOwner::live == 0);
			values.emplace_back(19);
		}
		CHECK(ArrayOwner::live == 0);

		//! Cover every rejection pattern, including kept prefixes and discarded suffixes.
		for (uint32_t mask = 0; mask < 64; ++mask) {
			Array values;
			for (int i = 0; i < 6; ++i)
				values.emplace_back(i);
			int visited = 0;
			const auto count = values.retain([&](const auto& value) {
				CHECK(ArrayOwner::live == 6);
				CHECK(values.size() == 6);
				CHECK(*value.value == visited++);
				return (mask & (1U << *value.value)) != 0;
			});
			CHECK(visited == 6);
			uint32_t expected = 0;
			for (int i = 0; i < 6; ++i) {
				if ((mask & (1U << i)) == 0)
					continue;
				REQUIRE(expected < values.size());
				CHECK(*values[expected++].value == i);
			}
			CHECK(count == expected);
			CHECK(values.size() == expected);
			CHECK(ArrayOwner::live == (int)expected);
		}
		CHECK(ArrayOwner::live == 0);
	}

	//! Trivial fields used to check SoA storage variants.
	struct ArraySoA {
		GAIA_LAYOUT(SoA);
		int x;
		float y;
	};

	template <typename Array>
	void array_retain_soa() {
		//! Match the AoS coverage for all keep/reject patterns and both SoA fields.
		for (uint32_t mask = 0; mask < 64; ++mask) {
			Array values;
			CHECK(values.retain([](auto&&) {
				return true;
			}) == 0);
			for (int i = 0; i < 6; ++i)
				values.push_back({i, (float)(10 + i)});
			const auto capacity = values.capacity();
			const auto* data = values.data();
			int visited = 0;
			const auto count = values.retain([&](auto&& proxy) {
				const ArraySoA value = proxy;
				CHECK(values.size() == 6);
				CHECK(value.x == visited++);
				CHECK(value.y == (float)(10 + value.x));
				//! Predicate writes must survive subsequent compaction.
				proxy = ArraySoA{value.x, value.y + 100};
				return (mask & (1U << value.x)) != 0;
			});
			CHECK(visited == 6);
			CHECK(values.capacity() == capacity);
			CHECK(values.data() == data);
			uint32_t expected = 0;
			for (int i = 0; i < 6; ++i) {
				if ((mask & (1U << i)) == 0)
					continue;
				REQUIRE(expected < values.size());
				const ArraySoA value = values[expected++];
				CHECK(value.x == i);
				CHECK(value.y == (float)(110 + i));
			}
			CHECK(count == expected);
			CHECK(values.size() == expected);
			CHECK(values.retain([](auto&&) {
				return true;
			}) == expected);
			CHECK(values.retain([](auto&&) {
				return false;
			}) == 0);
			values.push_back({19, 29});
			const ArraySoA reused = values[0];
			CHECK(reused.x == 19);
			CHECK(reused.y == 29);
		}
	}
} // namespace

TEST_CASE("Array lifetime - retain compacts live objects") {
	SUBCASE("heap") {
		array_retain_lifetime<cnt::darray<ArrayMoveOnly>>();
	}
	SUBCASE("extended inline") {
		array_retain_lifetime<cnt::darray_ext<ArrayMoveOnly, 8>>();
	}
	SUBCASE("extended heap") {
		array_retain_lifetime<cnt::darray_ext<ArrayMoveOnly, 2>>();
	}
	SUBCASE("fixed capacity") {
		array_retain_lifetime<cnt::sarray_ext<ArrayMoveOnly, 8>>();
	}
	SUBCASE("SoA heap") {
		array_retain_soa<cnt::darray_soa<ArraySoA>>();
	}
	SUBCASE("SoA extended inline") {
		array_retain_soa<cnt::darray_ext_soa<ArraySoA, 8>>();
	}
	SUBCASE("SoA extended heap") {
		array_retain_soa<cnt::darray_ext_soa<ArraySoA, 2>>();
	}
	SUBCASE("SoA fixed capacity") {
		array_retain_soa<cnt::sarray_ext_soa<ArraySoA, 8>>();
	}
}

namespace {
	//! Runs aliasing paths with and without heap relocation.
	template <typename Array>
	void array_alias_inputs() {
		{
			Array values;
			values.reserve(4);
			while (values.size() < values.capacity())
				values.emplace_back(17);
			values.push_back(values[0]);
			CHECK(*values.back().value == 17);
			values.resize(values.capacity() + 3, values[0]);
			CHECK(*values.back().value == 17);
			values.resize(1, values.back());
			CHECK(*values[0].value == 17);
			values.clear();
			while (values.size() < values.capacity())
				values.emplace_back(23);
			values.emplace_back(*values[0].value);
			CHECK(*values.back().value == 23);
			values.clear();
			while (values.size() < values.capacity())
				values.emplace_back(29);
			values.push_back(GAIA_MOV(values[0]));
			CHECK(*values.back().value == 29);
			CHECK(values[0].value == nullptr);
		}
		CHECK(ArrayOwner::live == 0);
	}

	template <typename Array>
	void array_alias_insert(bool fillCapacity) {
		{
			Array values;
			values.emplace_back(10);
			values.emplace_back(20);
			values.emplace_back(30);
			if (fillCapacity)
				while (values.size() < values.capacity())
					values.emplace_back(40);
			values.insert(values.begin(), values[2]);
			CHECK(*values[0].value == 30);
			CHECK(*values[1].value == 10);
			CHECK(*values[2].value == 20);
			CHECK(*values[3].value == 30);
			values.insert(values.begin() + 1, GAIA_MOV(values[3]));
			CHECK(*values[1].value == 30);
			CHECK(*values[2].value == 10);
			CHECK(*values[3].value == 20);
			CHECK(values[4].value == nullptr);
		}
		CHECK(ArrayOwner::live == 0);
	}
} // namespace

TEST_CASE("Array lifetime - aliased append and resize") {
	SUBCASE("heap") {
		array_alias_inputs<cnt::darray<ArrayOwner>>();
	}
	SUBCASE("extended") {
		array_alias_inputs<cnt::darray_ext<ArrayOwner, 4>>();
	}
}

TEST_CASE("Array lifetime - aliased insertion") {
	SUBCASE("heap growth") {
		array_alias_insert<cnt::darray<ArrayOwner>>(true);
	}
	SUBCASE("heap spare capacity") {
		array_alias_insert<cnt::darray<ArrayOwner>>(false);
	}
	SUBCASE("inline to heap") {
		array_alias_insert<cnt::darray_ext<ArrayOwner, 4>>(true);
	}
	SUBCASE("inline spare capacity") {
		array_alias_insert<cnt::darray_ext<ArrayOwner, 8>>(false);
	}
	SUBCASE("fixed capacity") {
		array_alias_insert<cnt::sarray_ext<ArrayOwner, 8>>(false);
	}
}

TEST_CASE("Array lifetime - SoA emplacement consumes aliased proxies before growth") {
	auto run = [](auto& values) {
		const ArraySoA source{37, 4.0f};
		values.push_back(source);
		while (values.size() < values.capacity())
			values.push_back(source);
		values.emplace_back(values[0]);
		const ArraySoA result = values[values.size() - 1];
		CHECK(result.x == 37);
		CHECK(result.y == 4.0f);
	};
	SUBCASE("heap") {
		cnt::darray_soa<ArraySoA> values;
		run(values);
	}
	SUBCASE("inline to heap") {
		cnt::darray_ext_soa<ArraySoA, 4> values;
		run(values);
	}
}

namespace {
	template <typename Array>
	void array_erase_overlap() {
		const uint32_t ranges[][2] = {{1, 2}, {0, 3}, {3, 8}, {0, 8}};
		for (const auto& range: ranges) {
			Array values;
			for (int i = 0; i < 8; ++i)
				values.push_back(i);
			const auto first = range[0];
			const auto last = range[1];
			const auto it = values.erase(values.begin() + first, values.begin() + last);
			CHECK(values.size() == 8 - (last - first));
			CHECK(it == values.begin() + first);
			for (uint32_t i = 0; i < values.size(); ++i)
				CHECK(values[i] == (int)(i < first ? i : i + last - first));
		}
	}
} // namespace

TEST_CASE("Array lifetime - overlapping range erase") {
	SUBCASE("heap") {
		array_erase_overlap<cnt::darray<int>>();
	}
	SUBCASE("inline") {
		array_erase_overlap<cnt::darray_ext<int, 16>>();
	}
	SUBCASE("extended heap") {
		array_erase_overlap<cnt::darray_ext<int, 2>>();
	}
	SUBCASE("fixed capacity") {
		array_erase_overlap<cnt::sarray_ext<int, 16>>();
	}
	SUBCASE("owning values") {
		REQUIRE(ArrayOwner::live == 0);
		{
			cnt::darray<ArrayOwner> values;
			for (int i = 0; i < 8; ++i)
				values.emplace_back(i);
			values.erase(values.begin() + 1, values.begin() + 2);
			CHECK(ArrayOwner::live == 7);
			for (uint32_t i = 0; i < values.size(); ++i)
				CHECK(*values[i].value == (int)(i == 0 ? 0 : i + 1));
		}
		CHECK(ArrayOwner::live == 0);
	}
}

namespace {
	//! Checks compaction, heap-to-inline ownership, empty release, and reuse.
	template <typename Array>
	void array_shrink_storage(uint32_t inlineCapacity) {
		using T = typename Array::value_type;
		Array values;
		auto* initialData = values.data();
		auto append = [](Array& arr, int n) {
			if constexpr (std::is_same_v<T, ArrayOwner> || std::is_same_v<T, int>)
				arr.emplace_back(n);
			else
				arr.push_back({n, (float)n});
		};
		auto verify = [](const Array& arr) {
			for (uint32_t i = 0; i < arr.size(); ++i) {
				if constexpr (std::is_same_v<T, ArrayOwner>)
					CHECK(*arr[i].value == (int)i);
				else if constexpr (std::is_same_v<T, int>)
					CHECK(arr[i] == (int)i);
				else {
					const T value = arr[i];
					CHECK(value.x == (int)i);
					CHECK(value.y == (float)i);
				}
			}
		};
		values.shrink_to_fit();
		CHECK(values.capacity() == inlineCapacity);
		values.reserve(20);
		for (int i = 0; i < 8; ++i)
			append(values, i);
		values.shrink_to_fit();
		CHECK(values.capacity() == 8);
		verify(values);
		auto* compactData = values.data();
		values.shrink_to_fit();
		CHECK(values.data() == compactData);
		values.resize(4);
		values.shrink_to_fit();
		CHECK(values.capacity() == 4);
		verify(values);
		if (inlineCapacity != 0)
			CHECK(values.data() == initialData);
		append(values, 4);
		verify(values);
		values.reserve(24);
		values.resize(2);
		values.shrink_to_fit();
		CHECK(values.capacity() == (inlineCapacity != 0 ? inlineCapacity : 2));
		verify(values);
		Array moved(GAIA_MOV(values));
		verify(moved);
		CHECK(values.empty());
		append(values, 0);
		values = GAIA_MOV(moved);
		verify(values);
		values.clear();
		values.shrink_to_fit();
		CHECK(values.capacity() == inlineCapacity);
		if (inlineCapacity == 0)
			CHECK(values.data() == nullptr);
		append(values, 0);
		verify(values);
		values.reserve(16);
		values.clear();
		values.shrink_to_fit();
		CHECK(values.capacity() == inlineCapacity);
	}
} // namespace

TEST_CASE("Array lifetime - shrink releases capacity and preserves ownership") {
	REQUIRE(ArrayOwner::live == 0);
	SUBCASE("AoS heap") {
		array_shrink_storage<cnt::darray<int>>(0);
	}
	SUBCASE("AoS extended") {
		array_shrink_storage<cnt::darray_ext<int, 4>>(4);
	}
	SUBCASE("owning AoS heap") {
		array_shrink_storage<cnt::darray<ArrayOwner>>(0);
	}
	SUBCASE("owning AoS extended") {
		array_shrink_storage<cnt::darray_ext<ArrayOwner, 4>>(4);
	}
	SUBCASE("SoA heap") {
		array_shrink_storage<cnt::darray_soa<ArraySoA>>(0);
	}
	SUBCASE("SoA extended") {
		array_shrink_storage<cnt::darray_ext_soa<ArraySoA, 4>>(4);
	}
	CHECK(ArrayOwner::live == 0);
}

namespace test_bugfix {
	//! Tag types for PagedAllocator teardown regression coverage.
	struct TeardownPageTag {};
	struct TeardownFullPageTag {};

	//! Frees blocks after dyn_singleton teardown marks the allocator done.
	struct PagedAllocatorTeardownGuard {
		using AllocatorSingle = mem::PagedAllocator<TeardownPageTag, 64>;
		using AllocatorFull = mem::PagedAllocator<TeardownFullPageTag, 64>;

		void* pSingleBlock = nullptr;
		cnt::darray<void*> fullPageBlocks;

		~PagedAllocatorTeardownGuard() {
			if (pSingleBlock != nullptr) {
				AllocatorSingle::get().free(pSingleBlock);
				pSingleBlock = nullptr;
			}
			for (void* ptr: fullPageBlocks)
				AllocatorFull::get().free(ptr);
			fullPageBlocks.clear();
		}
	};

	//! Owning AoS record for page_storage and sparse_storage lifecycle tests.
	struct PgOwnItem {
		inline static int live = 0;
		uint32_t id = 0;
		int* value = nullptr;

		PgOwnItem(): value(new int(0)) {
			++live;
		}
		PgOwnItem(uint32_t itemId, int v): id(itemId), value(new int(v)) {
			++live;
		}
		PgOwnItem(const PgOwnItem& other): id(other.id), value(new int(*other.value)) {
			++live;
		}
		PgOwnItem(PgOwnItem&& other) noexcept: id(other.id), value(other.value) {
			other.value = nullptr;
			++live;
		}
		PgOwnItem& operator=(const PgOwnItem& other) {
			if (this != &other) {
				id = other.id;
				delete value;
				value = new int(*other.value);
			}
			return *this;
		}
		PgOwnItem& operator=(PgOwnItem&& other) noexcept {
			if (this != &other) {
				id = other.id;
				delete value;
				value = other.value;
				other.value = nullptr;
			}
			return *this;
		}
		~PgOwnItem() {
			delete value;
			--live;
		}

		bool operator==(const PgOwnItem& other) const {
			if (id != other.id)
				return false;
			if (value == nullptr || other.value == nullptr)
				return value == other.value;
			return *value == *other.value;
		}
	};

	//! Non-default-constructible owning AoS record for page_storage emplacement tests.
	struct PgNoDefItem {
		inline static int live = 0;
		uint32_t id;
		int* value;

		PgNoDefItem() = delete;
		PgNoDefItem(uint32_t itemId, int v): id(itemId), value(new int(v)) {
			++live;
		}
		PgNoDefItem(const PgNoDefItem& other): id(other.id), value(new int(*other.value)) {
			++live;
		}
		PgNoDefItem(PgNoDefItem&& other) noexcept: id(other.id), value(other.value) {
			other.value = nullptr;
			++live;
		}
		PgNoDefItem& operator=(const PgNoDefItem& other) {
			if (this != &other) {
				id = other.id;
				delete value;
				value = new int(*other.value);
			}
			return *this;
		}
		PgNoDefItem& operator=(PgNoDefItem&& other) noexcept {
			if (this != &other) {
				id = other.id;
				delete value;
				value = other.value;
				other.value = nullptr;
			}
			return *this;
		}
		~PgNoDefItem() {
			delete value;
			--live;
		}

		bool operator==(const PgNoDefItem& other) const {
			return id == other.id && *value == *other.value;
		}
	};

	GAIA_MSVC_WARNING_PUSH()
	GAIA_MSVC_WARNING_DISABLE(4324)

	//! Over-aligned AoS record exceeding PagedAllocator's 16-byte block alignment.
	struct alignas(64) PgAligned64 {
		uint32_t id = 0;
		uint32_t data = 0;

		bool operator==(const PgAligned64& other) const {
			return id == other.id && data == other.data;
		}
	};

	GAIA_MSVC_WARNING_POP()

	//! 8-wide SoA record requiring 32-byte alignment.
	struct PgSoA8 {
		GAIA_LAYOUT(SoA8);
		uint32_t id;
		uint32_t data;

		bool operator==(const PgSoA8& other) const {
			return id == other.id && data == other.data;
		}
	};

	//! 16-wide SoA record requiring 64-byte alignment.
	struct PgSoA16 {
		GAIA_LAYOUT(SoA16);
		uint32_t id;
		float x;
		uint8_t tag;

		bool operator==(const PgSoA16& other) const {
			return id == other.id && x == other.x && tag == other.tag;
		}
	};

	//! Empty tag record for sparse_storage<SpTag> tests.
	struct SpTag {};
} // namespace test_bugfix

namespace gaia {
	namespace cnt {
		template <>
		struct to_page_storage_id<test_bugfix::PgOwnItem> {
			static page_storage_id get(const test_bugfix::PgOwnItem& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<test_bugfix::PgNoDefItem> {
			static page_storage_id get(const test_bugfix::PgNoDefItem& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<test_bugfix::PgAligned64> {
			static page_storage_id get(const test_bugfix::PgAligned64& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<test_bugfix::PgSoA8> {
			static page_storage_id get(const test_bugfix::PgSoA8& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<test_bugfix::PgSoA16> {
			static page_storage_id get(const test_bugfix::PgSoA16& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_sparse_id<test_bugfix::PgOwnItem> {
			static sparse_id get(const test_bugfix::PgOwnItem& item) noexcept {
				return item.id;
			}
		};
	} // namespace cnt
} // namespace gaia

namespace {
	//! Verifies inverse forward and reverse bitset iteration against expected unset bit indices.
	template <typename Bitset>
	void verify_bitset_inverse_iteration(const Bitset& bs, std::span<const uint32_t> expected) {
		cnt::darray<uint32_t> visitedFwd;
		for (auto it = bs.ibegin(); it != bs.iend(); ++it) {
			const uint32_t bit = *it;
			REQUIRE(bit < bs.size());
			visitedFwd.push_back(bit);
		}
		CHECK(visitedFwd.size() == (uint32_t)expected.size());
		for (uint32_t i = 0; i < visitedFwd.size(); ++i)
			CHECK(visitedFwd[i] == expected[i]);

		cnt::darray<uint32_t> visitedRev;
		for (auto it = bs.ribegin(); it != bs.riend(); ++it) {
			const uint32_t bit = *it;
			REQUIRE(bit < bs.size());
			visitedRev.push_back(bit);
		}
		CHECK(visitedRev.size() == (uint32_t)expected.size());
		for (uint32_t i = 0; i < visitedRev.size(); ++i)
			CHECK(visitedRev[i] == expected[visitedRev.size() - i - 1U]);
	}

	//! Exercises inverse iteration patterns on a fixed-size bitset.
	template <uint32_t NBits>
	void test_fixed_bitset_inverse_patterns() {
		{
			cnt::bitset<NBits> bs;
			bs.set();
			verify_bitset_inverse_iteration(bs, {});
		}
		{
			cnt::bitset<NBits> bs;
			cnt::darray<uint32_t> allBits;
			for (uint32_t i = 0; i < NBits; ++i)
				allBits.push_back(i);
			verify_bitset_inverse_iteration(bs, {allBits.data(), allBits.size()});
		}
		{
			// Highest addressable bit set: inverse iterator must stop at NBits - 1, not overrun padding bits.
			cnt::bitset<NBits> bs;
			bs.set(NBits - 1);
			cnt::darray<uint32_t> expected;
			for (uint32_t i = 0; i + 1 < NBits; ++i)
				expected.push_back(i);
			verify_bitset_inverse_iteration(bs, {expected.data(), expected.size()});
		}
		if constexpr (NBits >= 3) {
			cnt::bitset<NBits> bs;
			bs.set();
			bs.reset(0);
			bs.reset(NBits - 1);
			const uint32_t expected[] = {0, NBits - 1};
			verify_bitset_inverse_iteration(bs, expected);
		}
	}

	//! Exercises inverse iteration patterns on a dynamic bitset of a given bit count.
	void test_dbitset_inverse_patterns(uint32_t bitCount) {
		{
			cnt::dbitset bs;
			bs.resize(bitCount);
			bs.set();
			verify_bitset_inverse_iteration(bs, {});
		}
		{
			cnt::dbitset bs;
			bs.resize(bitCount);
			cnt::darray<uint32_t> allBits;
			for (uint32_t i = 0; i < bitCount; ++i)
				allBits.push_back(i);
			verify_bitset_inverse_iteration(bs, {allBits.data(), allBits.size()});
		}
		{
			cnt::dbitset bs;
			bs.resize(bitCount);
			bs.set(bitCount - 1);
			cnt::darray<uint32_t> expected;
			for (uint32_t i = 0; i + 1 < bitCount; ++i)
				expected.push_back(i);
			verify_bitset_inverse_iteration(bs, {expected.data(), expected.size()});
		}
	}
} // namespace

TEST_CASE("BUG-090 - fwd_llist::empty() and PagedAllocator teardown free") {
	struct Node: cnt::fwd_llist_base<Node> {
		uint32_t id = 0;
	};

	cnt::fwd_llist<Node> list;
	CHECK(list.empty());
	CHECK(list.size() == 0);

	Node nodes[3];
	nodes[0].id = 1;
	nodes[1].id = 2;
	nodes[2].id = 3;

	list.link(&nodes[0]);
	CHECK_FALSE(list.empty());
	CHECK(list.size() == 1);

	list.link(&nodes[1]);
	list.link(&nodes[2]);
	CHECK_FALSE(list.empty());
	CHECK(list.size() == 3);

	list.unlink(&nodes[1]);
	CHECK_FALSE(list.empty());
	list.unlink(&nodes[2]);
	CHECK_FALSE(list.empty());
	list.unlink(&nodes[0]);
	CHECK(list.empty());
	CHECK(list.size() == 0);

	// Constructed before PagedAllocator singletons so its destructor runs after done().
	static test_bugfix::PagedAllocatorTeardownGuard s_teardownGuard;
	if (s_teardownGuard.pSingleBlock == nullptr)
		s_teardownGuard.pSingleBlock = test_bugfix::PagedAllocatorTeardownGuard::AllocatorSingle::get().alloc(0);
	if (s_teardownGuard.fullPageBlocks.empty()) {
		constexpr uint32_t nBlocks = mem::MemoryPage<test_bugfix::TeardownFullPageTag, 64>::NBlocks;
		for (uint32_t i = 0; i < nBlocks; ++i)
			s_teardownGuard.fullPageBlocks.push_back(
					test_bugfix::PagedAllocatorTeardownGuard::AllocatorFull::get().alloc(0));
	}
}

TEST_CASE("BUG-098 - bitset inverse iteration and operator!=") {
	SUBCASE("fixed bitset inverse iteration across word and non-word sizes") {
		test_fixed_bitset_inverse_patterns<1>();
		test_fixed_bitset_inverse_patterns<5>();
		test_fixed_bitset_inverse_patterns<10>();
		test_fixed_bitset_inverse_patterns<32>();
		test_fixed_bitset_inverse_patterns<33>();
		test_fixed_bitset_inverse_patterns<64>();
		test_fixed_bitset_inverse_patterns<65>();
		test_fixed_bitset_inverse_patterns<100>();
		test_fixed_bitset_inverse_patterns<128>();
	}

	SUBCASE("dbitset inverse iteration across word and non-word sizes") {
		test_dbitset_inverse_patterns(1);
		test_dbitset_inverse_patterns(10);
		test_dbitset_inverse_patterns(32);
		test_dbitset_inverse_patterns(64);
		test_dbitset_inverse_patterns(65);
		test_dbitset_inverse_patterns(128);
		test_dbitset_inverse_patterns(130);
	}

	SUBCASE("bitset operator!= when words partially match") {
		cnt::bitset<10> a;
		cnt::bitset<10> b;
		CHECK(a == b);
		CHECK_FALSE(a != b);

		a.set(3);
		CHECK_FALSE(a == b);
		CHECK(a != b);

		// Multi-word bitset where word 0 matches and only word 1 differs.
		cnt::bitset<128> m1;
		cnt::bitset<128> m2;
		m1.set(5);
		m2.set(5);
		CHECK(m1 == m2);
		CHECK_FALSE(m1 != m2);

		m2.set(100);
		CHECK_FALSE(m1 == m2);
		CHECK(m1 != m2);
	}

	SUBCASE("dbitset operator!= when words partially match") {
		cnt::dbitset a;
		cnt::dbitset b;
		a.resize(128);
		b.resize(128);
		a.set(7);
		b.set(7);
		CHECK(a == b);
		CHECK_FALSE(a != b);

		b.set(100);
		CHECK_FALSE(a == b);
		CHECK(a != b);
	}
}

TEST_CASE("BUG-099 - dbitset flip, equality, shrink resize, move, and all()") {
	SUBCASE("flip() on word-multiple and non-word-multiple sizes") {
		const uint32_t sizes[] = {1, 10, 32, 64, 65, 128, 256};
		for (uint32_t sz: sizes) {
			cnt::dbitset bs;
			bs.resize(sz);
			bs.flip();
			CHECK(bs.size() == sz);
			CHECK(bs.count() == sz);
			CHECK(bs.all());
			CHECK(bs.any());
			CHECK_FALSE(bs.none());

			bs.flip();
			CHECK(bs.count() == 0);
			CHECK_FALSE(bs.all());
			CHECK_FALSE(bs.any());
			CHECK(bs.none());
		}
	}

	SUBCASE("operator== and operator!= across unequal sizes") {
		cnt::dbitset small;
		small.resize(10);
		cnt::dbitset large;
		large.resize(128);

		CHECK_FALSE(small == large);
		CHECK_FALSE(large == small);
		CHECK(small != large);
		CHECK(large != small);

		small.set(2);
		large.set(2);
		CHECK_FALSE(small == large);
		CHECK(small != large);
	}

	SUBCASE("shrinking resize clears stale high bits") {
		cnt::dbitset bs;
		bs.resize(128);
		bs.set();
		bs.resize(10);
		CHECK(bs.size() == 10);
		CHECK(bs.count() == 10);
		CHECK(bs.all());
		verify_bitset_inverse_iteration(bs, {});

		cnt::darray<uint32_t> fwd;
		for (uint32_t bit: bs)
			fwd.push_back(bit);
		CHECK(fwd.size() == 10);
		for (uint32_t i = 0; i < 10; ++i)
			CHECK(fwd[i] == i);

		// Growing back must reveal zero-initialized bits, not resurrected old bits.
		bs.resize(20);
		CHECK(bs.count() == 10);
		for (uint32_t i = 10; i < 20; ++i)
			CHECK_FALSE(bs.test(i));

		// Same-word shrink.
		cnt::dbitset sameWord;
		sameWord.resize(50);
		sameWord.set();
		sameWord.resize(10);
		CHECK(sameWord.count() == 10);
		CHECK(sameWord.all());

		// Multi-word shrink where only bits above the target size were set.
		cnt::dbitset highOnly;
		highOnly.resize(128);
		highOnly.set(100);
		highOnly.resize(10);
		CHECK(highOnly.count() == 0);
		CHECK_FALSE(highOnly.any());
		CHECK(highOnly.none());

		cnt::dbitset expectedEmpty10;
		expectedEmpty10.resize(10);
		CHECK(highOnly == expectedEmpty10);
	}

	SUBCASE("moved-from dbitset destruction, move-assignment, and all()") {
		cnt::dbitset src;
		src.resize(90);
		src.set(3);
		src.set(89);

		cnt::dbitset movedCtor(GAIA_MOV(src));
		CHECK(src.size() == 0);
		CHECK(src.capacity() == 0);
		CHECK_FALSE(src.all());
		CHECK_FALSE(src.any());
		CHECK(src.none());
		CHECK(src.count() == 0);

		// Move-assignment onto a live heap-allocated target must free the target's old buffer.
		cnt::dbitset dst;
		dst.resize(256);
		dst.set(200);
		dst = GAIA_MOV(movedCtor);
		CHECK(dst.size() == 90);
		CHECK(dst.test(3));
		CHECK(dst.test(89));
		CHECK(movedCtor.size() == 0);
		CHECK_FALSE(movedCtor.all());

		// Reusing a moved-from dbitset.
		src.set(5);
		CHECK(src.size() == 6);
		CHECK(src.test(5));
	}
}

TEST_CASE("BUG-100 - sarr_ext move lifetime and aliased shrink resize") {
	REQUIRE(ArrayOwner::live == 0);
	{
		cnt::sarr_ext<ArrayOwner, 8> src;
		src.emplace_back(10);
		src.emplace_back(20);
		CHECK(ArrayOwner::live == 2);

		// Move constructor must construct only src.size() elements and destroy moved-from elements.
		cnt::sarr_ext<ArrayOwner, 8> moved(GAIA_MOV(src));
		CHECK(src.empty());
		CHECK(moved.size() == 2);
		CHECK(ArrayOwner::live == 2);
		CHECK(*moved[0].value == 10);
		CHECK(*moved[1].value == 20);

		// Appending into moved and reused src must not double-construct.
		moved.emplace_back(30);
		src.emplace_back(40);
		CHECK(ArrayOwner::live == 4);

		// Move assignment must destroy old destination elements and moved-from source elements.
		cnt::sarr_ext<ArrayOwner, 8> dst;
		dst.emplace_back(1);
		dst.emplace_back(2);
		dst.emplace_back(3);
		dst.emplace_back(4);
		CHECK(ArrayOwner::live == 8);

		dst = GAIA_MOV(moved);
		CHECK(moved.empty());
		CHECK(dst.size() == 3);
		CHECK(*dst[0].value == 10);
		CHECK(*dst[1].value == 20);
		CHECK(*dst[2].value == 30);
		CHECK(ArrayOwner::live == 4);

		// Aliased shrink resize(count, value) where value lives inside [count, oldCount).
		dst.resize(1, dst.back());
		CHECK(dst.size() == 1);
		CHECK(*dst[0].value == 10);
		CHECK(ArrayOwner::live == 2);

		// Aliased grow resize(count, value).
		dst.resize(4, dst.front());
		CHECK(dst.size() == 4);
		for (uint32_t i = 0; i < 4; ++i)
			CHECK(*dst[i].value == 10);
		CHECK(ArrayOwner::live == 5);
	}
	CHECK(ArrayOwner::live == 0);

	// Non-default-constructible move-only element type in sarr_ext move ctor/assign.
	struct NoDefMoveOnly {
		int val;
		NoDefMoveOnly() = delete;
		explicit NoDefMoveOnly(int v): val(v) {}
		NoDefMoveOnly(NoDefMoveOnly&& other) noexcept: val(other.val) {
			other.val = -1;
		}
		NoDefMoveOnly& operator=(NoDefMoveOnly&& other) noexcept {
			val = other.val;
			other.val = -1;
			return *this;
		}
	};
	cnt::sarr_ext<NoDefMoveOnly, 4> m1;
	m1.emplace_back(7);
	m1.emplace_back(9);
	cnt::sarr_ext<NoDefMoveOnly, 4> m2(GAIA_MOV(m1));
	CHECK(m1.empty());
	CHECK(m2.size() == 2);
	CHECK(m2[0].val == 7);
	CHECK(m2[1].val == 9);
	m1 = GAIA_MOV(m2);
	CHECK(m2.empty());
	CHECK(m1.size() == 2);
	CHECK(m1[0].val == 7);
	CHECK(m1[1].val == 9);
}

TEST_CASE("BUG-101 - page_storage lifecycle, empty iteration, alignment, move, equality, and compilation") {
	SUBCASE("owning non-trivial lifecycle constructs only inserted items") {
		using test_bugfix::PgOwnItem;
		REQUIRE(PgOwnItem::live == 0);
		{
			cnt::page_storage<PgOwnItem> storage;
			storage.add(PgOwnItem{5, 50});
			CHECK(PgOwnItem::live == 1);
			CHECK(*storage[5].value == 50);

			storage.add(PgOwnItem{storage.PageCapacity * 2 + 3, 99});
			CHECK(PgOwnItem::live == 2);

			cnt::page_storage<PgOwnItem> copy(storage);
			CHECK(PgOwnItem::live == 4);
			CHECK(copy == storage);

			cnt::page_storage<PgOwnItem> assigned;
			assigned.add(PgOwnItem{1, 10});
			assigned = copy;
			CHECK(PgOwnItem::live == 6);
			CHECK(assigned == storage);

			assigned.del(5);
			CHECK(PgOwnItem::live == 5);
			CHECK(assigned != storage);
		}
		CHECK(PgOwnItem::live == 0);
	}

	SUBCASE("non-default-constructible items and mem_page::emplace_data / back() const") {
		using test_bugfix::PgNoDefItem;
		REQUIRE(PgNoDefItem::live == 0);
		{
			cnt::page_storage<PgNoDefItem> storage;
			storage.add(PgNoDefItem{10, 100});
			storage.add(PgNoDefItem{4100, 200});
			CHECK(PgNoDefItem::live == 2);
			const auto& constStorage = storage;
			CHECK(*constStorage.front().value == 100);
			CHECK(*constStorage.back().value == 200);

			using Page = cnt::page_storage<PgNoDefItem>::page_type;
			Page page;
			page.add();
			page.emplace_data(3, 3u, 333);
			page.add();
			page.emplace_data(17, 17u, 777);
			CHECK(PgNoDefItem::live == 4);
			const Page& constPage = page;
			CHECK(*constPage.front().value == 333);
			CHECK(*constPage.back().value == 777);
		}
		CHECK(PgNoDefItem::live == 0);
	}

	SUBCASE("empty iteration on fresh and cleared/all-deleted storage") {
		auto checkEmpty = [](auto& storage) {
			CHECK(storage.empty());
			CHECK(storage.begin() == storage.end());
			CHECK(storage.cbegin() == storage.cend());
			CHECK(storage.rbegin() == storage.rend());
			CHECK(storage.crbegin() == storage.crend());

			const auto& constStorage = storage;
			CHECK(constStorage.begin() == constStorage.end());
			CHECK(constStorage.rbegin() == constStorage.rend());
		};

		cnt::page_storage<test_bugfix::PgOwnItem> aos;
		checkEmpty(aos);
		aos.add(test_bugfix::PgOwnItem{aos.PageCapacity * 2 + 1, 7});
		aos.del(aos.PageCapacity * 2 + 1);
		checkEmpty(aos);

		cnt::page_storage<test_bugfix::PgSoA16> soa;
		checkEmpty(soa);
		soa.add(test_bugfix::PgSoA16{soa.PageCapacity + 4, 1.5f, 3});
		soa.del(soa.PageCapacity + 4);
		checkEmpty(soa);
	}

	SUBCASE("over-aligned AoS, SoA8, and SoA16 under PagedAllocator") {
		{
			cnt::page_storage<test_bugfix::PgAligned64> alignedStorage;
			const uint32_t ids[] = {0, 1, alignedStorage.PageCapacity - 1, alignedStorage.PageCapacity * 2 + 4095};
			for (uint32_t id: ids) {
				alignedStorage.add(test_bugfix::PgAligned64{id, id + 7});
				CHECK(((uintptr_t)&alignedStorage[id] % 64) == 0);
				CHECK(alignedStorage[id].data == id + 7);
			}
			const auto& constAligned = alignedStorage;
			CHECK(constAligned.back().id == alignedStorage.PageCapacity * 2 + 4095);
		}
		{
			cnt::page_storage<test_bugfix::PgSoA8> soa8;
			const uint32_t ids[] = {0, 7, soa8.PageCapacity - 1, soa8.PageCapacity + 4095};
			for (uint32_t id: ids)
				soa8.add(test_bugfix::PgSoA8{id, id * 3});
			const auto& constSoa8 = soa8;
			for (uint32_t id: ids) {
				const test_bugfix::PgSoA8 val = soa8[id];
				CHECK(val == test_bugfix::PgSoA8{id, id * 3});
				CHECK(constSoa8[id] == test_bugfix::PgSoA8{id, id * 3});
			}
			CHECK(constSoa8.front() == test_bugfix::PgSoA8{0, 0});
			CHECK(constSoa8.back() == test_bugfix::PgSoA8{soa8.PageCapacity + 4095, (soa8.PageCapacity + 4095) * 3});

			cnt::page_storage<test_bugfix::PgSoA8> copy(soa8);
			CHECK(copy == soa8);
		}
		{
			cnt::page_storage<test_bugfix::PgSoA16> soa16;
			const uint32_t ids[] = {0, 15, soa16.PageCapacity - 1, soa16.PageCapacity * 2 + 4095};
			for (uint32_t id: ids)
				soa16.add(test_bugfix::PgSoA16{id, (float)id + 0.5f, (uint8_t)(id & 0xFF)});
			const auto& constSoa16 = soa16;
			for (uint32_t id: ids) {
				const test_bugfix::PgSoA16 val = soa16[id];
				CHECK(val == test_bugfix::PgSoA16{id, (float)id + 0.5f, (uint8_t)(id & 0xFF)});
				CHECK(constSoa16[id] == test_bugfix::PgSoA16{id, (float)id + 0.5f, (uint8_t)(id & 0xFF)});
			}
			CHECK(constSoa16.front() == test_bugfix::PgSoA16{0, 0.5f, 0});
			CHECK(
					constSoa16.back() ==
					test_bugfix::PgSoA16{
							soa16.PageCapacity * 2 + 4095, (float)(soa16.PageCapacity * 2 + 4095) + 0.5f, (uint8_t)0xFF});

			using Page = cnt::page_storage<test_bugfix::PgSoA16>::page_type;
			Page page;
			page.add();
			page.emplace_data(4095, 4095u, 4.25f, (uint8_t)9);
			const Page& constPage = page;
			CHECK(constPage.back() == test_bugfix::PgSoA16{4095u, 4.25f, (uint8_t)9});
		}
	}

	SUBCASE("move zeroes source m_itemCnt and operator== handles unallocated/trailing pages") {
		cnt::page_storage<test_bugfix::PgAligned64> a;
		a.add(test_bugfix::PgAligned64{a.PageCapacity * 2 + 5, 42});

		cnt::page_storage<test_bugfix::PgAligned64> b(a);
		CHECK(a == b);
		CHECK_FALSE(a != b);

		// Trailing empty page after del() must compare equal to storage without that page.
		b.add(test_bugfix::PgAligned64{b.PageCapacity * 4 + 1, 99});
		CHECK(a != b);
		b.del(b.PageCapacity * 4 + 1);
		CHECK(a == b);

		// Empty after del() vs default-constructed empty.
		a.del(a.PageCapacity * 2 + 5);
		cnt::page_storage<test_bugfix::PgAligned64> emptyFresh;
		CHECK(a == emptyFresh);

		// Move constructor and move assignment must zero source item count.
		cnt::page_storage<test_bugfix::PgAligned64> movedCtor(GAIA_MOV(b));
		CHECK(b.empty());
		CHECK(b.size() == 0);
		CHECK(b.begin() == b.end());
		CHECK(movedCtor.size() == 1);

		b.add(test_bugfix::PgAligned64{1, 1});
		b = GAIA_MOV(movedCtor);
		CHECK(movedCtor.empty());
		CHECK(movedCtor.size() == 0);
		CHECK(movedCtor.begin() == movedCtor.end());
		CHECK(b.size() == 1);
		CHECK(b[b.PageCapacity * 2 + 5].data == 42);
	}
}

TEST_CASE("BUG-102 - sparse_storage operator==, empty-tag del/front/back, and sparse_page copy/eq") {
	SUBCASE("non-empty sparse_storage::operator== compares against other") {
		cnt::sparse_storage<test_bugfix::PgOwnItem> a;
		cnt::sparse_storage<test_bugfix::PgOwnItem> b;
		a.add(test_bugfix::PgOwnItem{0, 111});
		b.add(test_bugfix::PgOwnItem{0, 222});
		CHECK_FALSE(a == b);
		CHECK(a != b);

		a.add(test_bugfix::PgOwnItem{5000, 333});
		b.add(test_bugfix::PgOwnItem{5000, 333});
		CHECK_FALSE(a == b);

		b.set(0) = test_bugfix::PgOwnItem{0, 111};
		CHECK(a == b);
		CHECK_FALSE(a != b);
	}
	CHECK(test_bugfix::PgOwnItem::live == 0);

	SUBCASE("non-empty sparse_page copy ctor and operator==") {
		using Page = cnt::sparse_storage<test_bugfix::PgOwnItem, 16>::page_type;
		{
			Page emptyPage;
			Page emptyCopy(emptyPage);
			CHECK((emptyCopy == emptyPage));

			Page p1;
			p1.add();
			p1.set_id(9) = 0;
			p1.add_data(9, test_bugfix::PgOwnItem{9, 77});

			Page p2(p1);
			CHECK((p2 == p1));
			CHECK_FALSE((p2 != p1));

			Page p3;
			p3.add();
			p3.set_id(9) = 0;
			p3.add_data(9, test_bugfix::PgOwnItem{9, 88});
			CHECK_FALSE((p3 == p1));
			CHECK((p3 != p1));

			Page p4;
			p4.add();
			p4.set_id(10) = 0;
			p4.add_data(10, test_bugfix::PgOwnItem{10, 77});
			CHECK_FALSE((p4 == p1));
		}
		CHECK(test_bugfix::PgOwnItem::live == 0);
	}

	SUBCASE("empty-tag sparse_page copy ctor and operator==") {
		using TagPage = cnt::sparse_storage<test_bugfix::SpTag, 16>::page_type;
		TagPage emptyPage;
		TagPage emptyCopy(emptyPage);
		CHECK((emptyCopy == emptyPage));

		TagPage p1;
		p1.add();
		p1.set_id(11) = 0;

		TagPage p2(p1);
		CHECK((p2 == p1));
		CHECK_FALSE((p2 != p1));

		TagPage p3;
		p3.add();
		p3.set_id(12) = 0;
		CHECK_FALSE((p3 == p1));
		CHECK((p3 != p1));
	}

	SUBCASE("empty-tag sparse_storage del() reclaims pages and front()/back() compile") {
		cnt::sparse_storage<test_bugfix::SpTag, 16> tags;
		tags.add(3);
		tags.add(100);
		CHECK(tags.size() == 2);
		CHECK(tags.front() == 3);
		CHECK(tags.back() == 100);

		const auto& constTags = tags;
		CHECK(constTags.front() == 3);
		CHECK(constTags.back() == 100);

		// Delete tag on page 6 (id 100); page count must drop and page must deallocate.
		tags.del(100);
		CHECK(tags.size() == 1);
		CHECK_FALSE(tags.has(100));
		CHECK(tags.has(3));
		CHECK(tags.front() == 3);
		CHECK(tags.back() == 3);

		// Repeatedly add/delete across pages to exercise page deallocation and reuse.
		for (uint64_t sid = 32; sid < 512; sid += 16) {
			tags.add(sid);
			CHECK(tags.has(sid));
			tags.del(sid);
			CHECK_FALSE(tags.has(sid));
		}
		CHECK(tags.size() == 1);

		tags.del(3);
		CHECK(tags.empty());
	}
}

namespace {
	struct CountedCopyItem {
		static inline int live = 0;
		static inline int defaultCtors = 0;
		static inline int copyCtors = 0;
		static inline int moveCtors = 0;
		static inline int copyAssigns = 0;

		int value = 0;

		static void reset_counts() {
			defaultCtors = 0;
			copyCtors = 0;
			moveCtors = 0;
			copyAssigns = 0;
		}

		CountedCopyItem(): value(-1) {
			++live;
			++defaultCtors;
		}
		explicit CountedCopyItem(int v): value(v) {
			++live;
		}
		CountedCopyItem(const CountedCopyItem& other): value(other.value) {
			++live;
			++copyCtors;
		}
		CountedCopyItem(CountedCopyItem&& other) noexcept: value(other.value) {
			++live;
			++moveCtors;
			other.value = -999;
		}
		CountedCopyItem& operator=(const CountedCopyItem& other) {
			value = other.value;
			++copyAssigns;
			return *this;
		}
		CountedCopyItem& operator=(CountedCopyItem&& other) noexcept {
			value = other.value;
			other.value = -999;
			return *this;
		}
		~CountedCopyItem() {
			--live;
		}
	};

	struct NoDefaultCopyItem {
		static inline int live = 0;
		int value;
		NoDefaultCopyItem() = delete;
		explicit NoDefaultCopyItem(int v): value(v) {
			++live;
		}
		NoDefaultCopyItem(const NoDefaultCopyItem& other): value(other.value) {
			++live;
		}
		NoDefaultCopyItem& operator=(const NoDefaultCopyItem& other) {
			value = other.value;
			return *this;
		}
		~NoDefaultCopyItem() {
			--live;
		}
	};
} // namespace

TEST_CASE("Containers - placement copy-construct AoS elements in darr, darr_ext, and sarr_ext") {
	REQUIRE(CountedCopyItem::live == 0);
	REQUIRE(NoDefaultCopyItem::live == 0);

	auto verify_dynamic = [](auto tag) {
		using Arr = decltype(tag);
		{
			Arr src;
			for (int i = 0; i < 6; ++i)
				src.emplace_back(i + 1);

			// 1. Copy construction performs zero default-ctors and zero copy-assigns.
			CountedCopyItem::reset_counts();
			Arr copy(src);
			CHECK(CountedCopyItem::defaultCtors == 0);
			CHECK(CountedCopyItem::copyAssigns == 0);
			CHECK(CountedCopyItem::copyCtors == 6);
			CHECK(copy.size() == 6);
			for (uint32_t i = 0; i < 6; ++i)
				CHECK(copy[i].value == (int)i + 1);

			// 2. Range construction performs zero default-ctors and zero copy-assigns.
			CountedCopyItem::reset_counts();
			Arr ranged(src.begin(), src.end());
			CHECK(CountedCopyItem::defaultCtors == 0);
			CHECK(CountedCopyItem::copyAssigns == 0);
			CHECK(CountedCopyItem::copyCtors == 6);

			// 3. Growing copy assignment exceeding capacity destroys old without moving old elements.
			Arr dst;
			dst.emplace_back(100);
			dst.emplace_back(200);
			CountedCopyItem::reset_counts();
			dst = src;
			CHECK(CountedCopyItem::defaultCtors == 0);
			CHECK(CountedCopyItem::moveCtors == 0);
			CHECK(CountedCopyItem::copyAssigns == 0);
			CHECK(CountedCopyItem::copyCtors == 6);
			CHECK(dst.size() == 6);
			for (uint32_t i = 0; i < 6; ++i)
				CHECK(dst[i].value == (int)i + 1);

			// 4. Shrinking copy assignment assigns existing and destroys tail with zero default-ctors.
			Arr small;
			small.emplace_back(77);
			small.emplace_back(88);
			CountedCopyItem::reset_counts();
			dst = small;
			CHECK(CountedCopyItem::defaultCtors == 0);
			CHECK(CountedCopyItem::copyCtors == 0);
			CHECK(CountedCopyItem::copyAssigns == 2);
			CHECK(dst.size() == 2);
			CHECK(dst[0].value == 77);
			CHECK(dst[1].value == 88);

			// 5. In-place growing copy assignment assigns existing [0..2) and copy-constructs [2..6).
			CountedCopyItem::reset_counts();
			dst = src;
			CHECK(CountedCopyItem::defaultCtors == 0);
			CHECK(CountedCopyItem::copyAssigns == 2);
			CHECK(CountedCopyItem::copyCtors == 4);
			CHECK(dst.size() == 6);

			// 6. Fill resize(count, value) placement copy-constructs new elements and stays alias-safe.
			CountedCopyItem::reset_counts();
			dst.resize(10, dst[0]);
			CHECK(CountedCopyItem::defaultCtors == 0);
			CHECK(CountedCopyItem::copyAssigns == 0);
			CHECK(dst.size() == 10);
			for (uint32_t i = 6; i < 10; ++i)
				CHECK(dst[i].value == 1);
		}
		CHECK(CountedCopyItem::live == 0);
	};

	verify_dynamic(cnt::darr<CountedCopyItem>{});
	verify_dynamic(cnt::darr_ext<CountedCopyItem, 2>{});

	// sarr_ext placement copy-construct paths.
	{
		cnt::sarr_ext<CountedCopyItem, 12> src;
		for (int i = 0; i < 6; ++i)
			src.emplace_back(i + 10);

		CountedCopyItem::reset_counts();
		cnt::sarr_ext<CountedCopyItem, 12> copy(src);
		CHECK(CountedCopyItem::defaultCtors == 0);
		CHECK(CountedCopyItem::copyAssigns == 0);
		CHECK(CountedCopyItem::copyCtors == 6);

		cnt::sarr_ext<CountedCopyItem, 12> dst;
		dst.emplace_back(99);
		dst.emplace_back(98);
		CountedCopyItem::reset_counts();
		dst = src;
		CHECK(CountedCopyItem::defaultCtors == 0);
		CHECK(CountedCopyItem::copyAssigns == 2);
		CHECK(CountedCopyItem::copyCtors == 4);

		CountedCopyItem::reset_counts();
		dst.resize(9, dst[0]);
		CHECK(CountedCopyItem::defaultCtors == 0);
		CHECK(CountedCopyItem::copyAssigns == 0);
		CHECK(dst.size() == 9);
		for (uint32_t i = 6; i < 9; ++i)
			CHECK(dst[i].value == 10);
	}
	CHECK(CountedCopyItem::live == 0);

	// Non-default-constructible copyable elements work in copy ctor, assign, and fill resize.
	{
		const NoDefaultCopyItem seed(42);
		cnt::darr<NoDefaultCopyItem> a(4, seed);
		cnt::darr<NoDefaultCopyItem> b(a);
		cnt::darr<NoDefaultCopyItem> c;
		c = b;
		c.resize(8, c[0]);
		CHECK(c.size() == 8);
		CHECK(c[7].value == 42);

		cnt::darr_ext<NoDefaultCopyItem, 2> ea(4, seed);
		cnt::darr_ext<NoDefaultCopyItem, 2> eb(ea);
		cnt::darr_ext<NoDefaultCopyItem, 2> ec;
		ec = eb;
		ec.resize(6, ec[0]);
		CHECK(ec.size() == 6);
		CHECK(ec[5].value == 42);

		cnt::sarr_ext<NoDefaultCopyItem, 8> sa(3, seed);
		cnt::sarr_ext<NoDefaultCopyItem, 8> sb(sa);
		cnt::sarr_ext<NoDefaultCopyItem, 8> sc;
		sc = sb;
		sc.resize(6, sc[0]);
		CHECK(sc.size() == 6);
		CHECK(sc[5].value == 42);
	}
	CHECK(NoDefaultCopyItem::live == 0);
}
