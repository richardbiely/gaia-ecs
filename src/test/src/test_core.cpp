#include "test_common.h"

TEST_CASE("EntityContainer - default storage pointers are null") {
	ecs::EntityContainer container;
	CHECK(container.pArchetype == nullptr);
	CHECK(container.pChunk == nullptr);
	CHECK(container.pEntity == nullptr);
}

TEST_CASE("StringLookupKey") {
	constexpr uint32_t MaxLen = 32;
	char tmp0[MaxLen];
	char tmp1[MaxLen];
	GAIA_STRFMT(tmp0, MaxLen, "%s", "some string");
	GAIA_STRFMT(tmp1, MaxLen, "%s", "some string");
	core::StringLookupKey l0(tmp0, (uint32_t)GAIA_STRLEN(tmp0, MaxLen), 0);
	core::StringLookupKey l1(tmp1, (uint32_t)GAIA_STRLEN(tmp1, MaxLen), 0);
	CHECK(l0.len() == l1.len());
	// Two different addresses in memory have to return the same hash if the string is the same
	CHECK(l0.hash() == l1.hash());
}

//! Fills \a pText with \a len lowercase letters in a fixed pattern.
//! \param pText Destination buffer.
//! \param len Number of characters to write.
static void fill_lookup_text(char* pText, uint32_t len) {
	for (uint32_t i = 0; i < len; ++i)
		pText[i] = (char)('a' + (i * 7U) % 26U);
}

TEST_CASE("StringLookupKey compares strings of any length") {
	// Lengths on both sides of 256 and 512 and of the runtime description limit (1024), and a longer one:
	// names, component paths and descriptions share this key.
	constexpr uint32_t Lengths[] = {255, 256, 511, 512, 1023, 1024, 4096};
	constexpr uint32_t MaxLen = 4096;
	using Key = core::StringLookupKey;
	static char a[MaxLen];
	static char b[MaxLen];
	static char c[MaxLen];
	fill_lookup_text(a, MaxLen);
	memcpy(b, a, MaxLen);
	memcpy(c, a, MaxLen);

	for (const uint32_t len: Lengths) {
		CAPTURE(len);
		const Key ka(a, len, 0);
		const Key kb(b, len, 0);
		// The same text at another address has the same hash and compares equal.
		CHECK(ka.hash() == kb.hash());
		CHECK(ka == kb);
		CHECK_FALSE(ka != kb);

		// Text differing only in its last character compares unequal even when its hash matches,
		// so the comparison reads every character.
		c[len - 1] = 'Z';
		const Key kc(c, len, 0, Key::LookupHash{ka.hash()});
		CHECK(kc.hash() == ka.hash());
		CHECK_FALSE(ka == kc);
		CHECK(ka != kc);
		c[len - 1] = a[len - 1];
	}
}

TEST_CASE("SymbolTable interns text of any length") {
	constexpr uint32_t Lengths[] = {255, 256, 1023, 1024, 4096};
	constexpr uint32_t MaxLen = 4096;
	static char a[MaxLen];
	static char b[MaxLen];
	fill_lookup_text(a, MaxLen);
	memcpy(b, a, MaxLen);

	ecs::SymbolTable symbols;
	for (const uint32_t len: Lengths) {
		CAPTURE(len);
		const auto id = symbols.intern(util::str_view(a, len));
		CHECK(id.valid());
		if (!id.valid())
			return;
		CHECK(symbols.view(id) == util::str_view(a, len));
		// The same text from another buffer resolves to the symbol already interned.
		CHECK(symbols.intern(util::str_view(b, len)) == id);

		// Text differing in its last character is another symbol.
		b[len - 1] = 'Z';
		const auto other = symbols.intern(util::str_view(b, len));
		CHECK(other.valid());
		CHECK(other != id);
		CHECK(symbols.view(other) == util::str_view(b, len));
		b[len - 1] = a[len - 1];
	}
}

TEST_CASE("calculate_hash64 reads every byte as unsigned") {
	// Byte 0 has its high bit set. Widened as a signed char it would fill the upper 56 bits of the
	// word with ones and hide bytes 1-7, so these two words would share one hash.
	constexpr char a[] = {'\x80', '\x01', '\x02', '\x03', '\x04', '\x05', '\x06', '\x07'};
	constexpr char b[] = {'\x80', '\x7f', '\x7e', '\x7d', '\x7c', '\x7b', '\x7a', '\x79'};
	static_assert(core::calculate_hash64(a, sizeof(a)) != core::calculate_hash64(b, sizeof(b)));
	CHECK(core::calculate_hash64(a, sizeof(a)) != core::calculate_hash64(b, sizeof(b)));

	// A char and the unsigned byte of the same bits hash alike, so the hash is the same wherever
	// char is signed or not, and bytes past 0x7f never collapse.
	char text[19];
	uint8_t bytes[19];
	for (uint32_t i = 0; i < 19; ++i) {
		bytes[i] = (uint8_t)(0xf0U - i * 13U);
		memcpy(&text[i], &bytes[i], 1);
	}
	for (uint32_t len = 0; len <= 19; ++len) {
		const auto hash = core::calculate_hash64(text, len);
		// Each prefix differs in its last byte from the same prefix with that byte cleared.
		if (len > 0) {
			char other[19];
			memcpy(other, text, len);
			other[len - 1] = 0;
			CHECK(hash != core::calculate_hash64(other, len));
		}
#if GAIA_ECS_HASH == GAIA_ECS_HASH_MURMUR2A
		// The compile-time MurmurHash64A agrees with the runtime one robin_hood hashes bytes with,
		// which leaves out the final mix for its tables to apply.
		uint64_t murmur = (uint64_t)robin_hood::hash_bytes(bytes, len) * 0xc6a4a7935bd1e995ULL;
		murmur ^= murmur >> 47;
		CHECK(hash == murmur);
#endif
	}
}

TEST_CASE("Span rejects temporary initializer-list storage") {
#if !GAIA_USE_STD_SPAN
	static_assert(!std::is_constructible_v<std::span<const uint32_t>, std::initializer_list<uint32_t>>);
#endif
	static_assert(!std::is_constructible_v<std::span<uint32_t>, std::initializer_list<uint32_t>>);

	const uint32_t values[] = {1, 2, 3};
	const std::span<const uint32_t> view{values};
	CHECK(view.size() == 3);
	CHECK(view[0] == 1);
	CHECK(view[2] == 3);
}

//------------------------------------------------------------------------------
// Logging (for code coverage only)
//------------------------------------------------------------------------------

void custom_log_line_func(gaia::util::LogLevel level, const char* msg) {
	(void)level;
	(void)msg;
}

void custom_log_flush_func() {}

TEST_CASE("logging") {
	gaia::util::log_enable(util::LogLevel::Debug, false);
	gaia::util::log_enable(util::LogLevel::Info, false);
	gaia::util::log_enable(util::LogLevel::Warning, false);
	gaia::util::log_enable(util::LogLevel::Error, false);

	GAIA_FOR(gaia::util::detail::LOG_RECORD_LIMIT) {
		GAIA_LOG_D("");
		GAIA_LOG_N("");
		GAIA_LOG_W("");
		GAIA_LOG_E("");
		GAIA_LOG_D("dummy");
		GAIA_LOG_N("dummy");
		GAIA_LOG_W("dummy");
		GAIA_LOG_E("dummy");
	}
	{
		ecs::World w;
		GAIA_FOR(1000) w.diag_archetypes();
	}
	gaia::util::log_flush();

	gaia::util::log_enable(util::LogLevel::Debug, true);
	gaia::util::log_enable(util::LogLevel::Info, true);
	gaia::util::log_enable(util::LogLevel::Warning, true);
	gaia::util::log_enable(util::LogLevel::Error, true);

	gaia::util::set_log_line_func(custom_log_line_func);

	GAIA_FOR(gaia::util::detail::LOG_RECORD_LIMIT) {
		GAIA_LOG_D("");
		GAIA_LOG_N("");
		GAIA_LOG_W("");
		GAIA_LOG_E("");
		GAIA_LOG_D("dummy");
		GAIA_LOG_N("dummy");
		GAIA_LOG_W("dummy");
		GAIA_LOG_E("dummy");
	}
	{
		ecs::World w;
		GAIA_FOR(1000) w.diag_archetypes();
	}
	gaia::util::log_flush();

	gaia::util::set_log_line_func(nullptr);

	gaia::util::set_log_flush_func(custom_log_flush_func);
	gaia::util::log_flush();
	gaia::util::set_log_flush_func(nullptr);
	gaia::util::log_flush();
}

//------------------------------------------------------------------------------
// Utility functions
//------------------------------------------------------------------------------

struct Dummy0 {
	Dummy0* foo(const Dummy0&) const {
		return nullptr;
	}
	void foo(int dummy) {
		(void)dummy;
	}
};
inline bool operator==(const Dummy0&, const Dummy0&) {
	return true;
}
struct Dummy1 {
	bool operator==(const Dummy1&) const {
		return true;
	}
};

GAIA_DEFINE_HAS_MEMBER_FUNC(some_func_local);
struct HasFuncDummy {
	void some_func_local(int, float*, short&) {}
};

TEST_CASE("has_XYZ_check") {
	SUBCASE("member_func") {
		constexpr auto hasFunc1_0 = has_func_some_func_local<HasFuncDummy, int>::value;
		constexpr auto hasFunc1_1 = has_func_some_func_local<HasFuncDummy, int, float, short>::value;
		constexpr auto hasFunc1_2 = has_func_some_func_local<HasFuncDummy, int, float*, short>::value;
		constexpr auto hasFunc1_3 = has_func_some_func_local<HasFuncDummy, int, float*, short*>::value;
		constexpr auto hasFunc1_4 = has_func_some_func_local<HasFuncDummy, int, float*, short&>::value;
		constexpr auto hasFunc1_5 = has_func_some_func_local<HasFuncDummy, int, float&, short&>::value;
		constexpr auto hasFunc1_6 = has_func_some_func_local<HasFuncDummy, int&, float&, short&>::value;
		CHECK_FALSE(hasFunc1_0);
		static_assert(!hasFunc1_0);
		CHECK_FALSE(hasFunc1_1);
		static_assert(!hasFunc1_1);
		CHECK_FALSE(hasFunc1_2);
		static_assert(!hasFunc1_2);
		CHECK_FALSE(hasFunc1_3);
		static_assert(!hasFunc1_3);
		CHECK(hasFunc1_4);
		static_assert(hasFunc1_4);
		CHECK_FALSE(hasFunc1_5);
		static_assert(!hasFunc1_5);
		CHECK_FALSE(hasFunc1_6);
		static_assert(!hasFunc1_6);
	}
}

TEST_CASE("has_XYZ_equals_check") {
	{
		constexpr auto hasMember = core::has_func_equals<Dummy0>::value;
		constexpr auto hasGlobal = core::has_ffunc_equals<Dummy0>::value;
		constexpr auto hasFoo1 = has_func_foo<Dummy0, const Dummy0&>::value;
		constexpr auto hasFoo2 = has_func_foo<Dummy0, int>::value;
		constexpr auto hasFood = has_func_food<Dummy0>::value;
		CHECK_FALSE(hasMember);
		CHECK(hasGlobal);
		CHECK(hasFoo1);
		CHECK(hasFoo2);
		CHECK_FALSE(hasFood);
	}
	{
		constexpr auto hasMember = core::has_func_equals<Dummy1>::value;
		constexpr auto hasGlobal = core::has_ffunc_equals<Dummy1>::value;
		constexpr auto hasFoo = has_func_foo<Dummy1>::value;
		CHECK(hasMember);
		CHECK_FALSE(hasGlobal);
		CHECK_FALSE(hasFoo);
	}
}

TEST_CASE("Intrinsics") {
	SUBCASE("POPCNT") {
		const uint32_t zero32 = GAIA_POPCNT(0);
		CHECK(zero32 == 0);
		const uint64_t zero64 = GAIA_POPCNT64(0);
		CHECK(zero64 == 0);

		const uint32_t val32 = GAIA_POPCNT(0x0003002);
		CHECK(val32 == 3);
		const uint64_t val64_1 = GAIA_POPCNT64(0x0003002);
		CHECK(val64_1 == 3);
		const uint64_t val64_2 = GAIA_POPCNT64(0x00030020000000);
		CHECK(val64_2 == 3);
		const uint64_t val64_3 = GAIA_POPCNT64(0x00030020003002);
		CHECK(val64_3 == 6);
	}
	SUBCASE("CLZ") {
		const uint32_t zero32 = GAIA_CLZ(0);
		CHECK(zero32 == 32);
		const uint64_t zero64 = GAIA_CLZ64(0);
		CHECK(zero64 == 64);

		const uint32_t val32 = GAIA_CLZ(0x0003002);
		CHECK(val32 == 18);
		const uint64_t val64_1 = GAIA_CLZ64(0x0003002);
		CHECK(val64_1 == 50);
		const uint64_t val64_2 = GAIA_CLZ64(0x00030020000000);
		CHECK(val64_2 == 22);
		const uint64_t val64_3 = GAIA_CLZ64(0x00030020003002);
		CHECK(val64_3 == 22);
		CHECK(GAIA_CLZ(1ULL << 32) == 32);

		uint32_t calls = 0;
		auto next = [&]() {
			++calls;
			return 0x0003002U;
		};
		CHECK(GAIA_CLZ(next()) == 18);
		CHECK(calls == 1);
#if !GAIA_COMPILER_MSVC
		static_assert(GAIA_CLZ(0U) == 32U);
		static_assert(GAIA_CLZ(0x0003002U) == 18U);
		static_assert(GAIA_CLZ64(0ULL) == 64U);
		static_assert(GAIA_CLZ64(0x0003002ULL) == 50U);
#endif
	}
	SUBCASE("CTZ") {
		const uint32_t zero32 = GAIA_CTZ(0);
		CHECK(zero32 == 32);
		const uint64_t zero64 = GAIA_CTZ64(0);
		CHECK(zero64 == 64);

		const uint32_t val32 = GAIA_CTZ(0x0003002);
		CHECK(val32 == 1);
		const uint64_t val64_1 = GAIA_CTZ64(0x0003002);
		CHECK(val64_1 == 1);
		const uint64_t val64_2 = GAIA_CTZ64(0x00030020000000);
		CHECK(val64_2 == 29);
		const uint64_t val64_3 = GAIA_CTZ64(0x00030020003002);
		CHECK(val64_3 == 1);
		CHECK(GAIA_CTZ(1ULL << 32) == 32);

		uint32_t calls = 0;
		auto next = [&]() {
			++calls;
			return 0x0003002U;
		};
		CHECK(GAIA_CTZ(next()) == 1);
		CHECK(calls == 1);
#if !GAIA_COMPILER_MSVC
		static_assert(GAIA_CTZ(0U) == 32U);
		static_assert(GAIA_CTZ(0x0003002U) == 1U);
		static_assert(GAIA_CTZ64(0ULL) == 64U);
		static_assert(GAIA_CTZ64(0x00030020000000ULL) == 29U);
#endif
	}
	SUBCASE("FFS") {
		const uint32_t zero32 = GAIA_FFS(0);
		CHECK(zero32 == 0);
		const uint64_t zero64 = GAIA_FFS64(0);
		CHECK(zero64 == 0);

		const uint32_t val32 = GAIA_FFS(0x0003002);
		CHECK(val32 == 2);
		const uint64_t val64_1 = GAIA_FFS64(0x0003002);
		CHECK(val64_1 == 2);
		const uint64_t val64_2 = GAIA_FFS64(0x00030020000000);
		CHECK(val64_2 == 30);
		const uint64_t val64_3 = GAIA_FFS64(0x00030020003002);
		CHECK(val64_3 == 2);
	}
}

TEST_CASE("Memory allocation") {
	SUBCASE("mem_alloc") {
		void* pMem = mem::mem_alloc(311);
		CHECK(pMem != nullptr);
		mem::mem_free(pMem);
	}
	SUBCASE("mem_alloc_alig A") {
		void* pMem = mem::mem_alloc_alig(1, 16);
		CHECK(pMem != nullptr);
		mem::mem_free_alig(pMem);
	}
	SUBCASE("mem_alloc_alig B") {
		void* pMem = mem::mem_alloc_alig(311, 16);
		CHECK(pMem != nullptr);
		mem::mem_free_alig(pMem);
	}
}

TEST_CASE("pow2") {
	SUBCASE("is_pow2") {
		CHECK_FALSE(core::is_pow2(0));
		CHECK(core::is_pow2(1));
		CHECK(core::is_pow2(2));
		CHECK(core::is_pow2(4));
		CHECK(core::is_pow2(8));
		CHECK(core::is_pow2(16));
		CHECK(core::is_pow2(32));
		CHECK(core::is_pow2(64));
		CHECK_FALSE(core::is_pow2(3));
		CHECK_FALSE(core::is_pow2(5));
		CHECK_FALSE(core::is_pow2(7));
		CHECK_FALSE(core::is_pow2(9));
		CHECK_FALSE(core::is_pow2(11));
		CHECK_FALSE(core::is_pow2(13));
		CHECK_FALSE(core::is_pow2(48));
		CHECK_FALSE(core::is_pow2(96));
		CHECK_FALSE(core::is_pow2(127));
	}

	SUBCASE("closest_pow2") {
		constexpr uint8_t test0 = 0;
		constexpr uint8_t test2 = 2;
		constexpr uint8_t test8 = 19;
		constexpr uint16_t test16 = 1023;
		constexpr uint32_t test32 = 123456;
		constexpr uint64_t test64 = 123456789123456789ULL;

		constexpr auto result0 = core::closest_pow2(test0);
		constexpr auto result2 = core::closest_pow2(test2);
		constexpr auto result8 = core::closest_pow2(test8);
		constexpr auto result16 = core::closest_pow2(test16);
		constexpr auto result32 = core::closest_pow2(test32);
		constexpr auto result64 = core::closest_pow2(test64);

		constexpr auto result0_isPow2 = core::is_pow2(result0);
		constexpr auto result2_isPow2 = core::is_pow2(result2);
		constexpr auto result8_isPow2 = core::is_pow2(result8);
		constexpr auto result16_isPow2 = core::is_pow2(result16);
		constexpr auto result32_isPow2 = core::is_pow2(result32);
		constexpr auto result64_isPow2 = core::is_pow2(result64);

		CHECK(result0 == 0);
		CHECK_FALSE(result0_isPow2);
		CHECK(result2_isPow2);
		CHECK(result8_isPow2);
		CHECK(result16_isPow2);
		CHECK(result32_isPow2);
		CHECK(result64_isPow2);
	}
}

TEST_CASE("bit_view") {
	constexpr uint32_t BlockBits = 6;
	using view = core::bit_view<BlockBits>;
	// Number of BlockBits-sized elements
	constexpr uint32_t NBlocks = view::MaxValue + 1;
	// Number of bytes necessary to host "Blocks" number of BlockBits-sized elements
	constexpr uint32_t N = (BlockBits * NBlocks + 7) / 8;

	uint8_t arr[N]{};
	view bv{arr};

	GAIA_FOR(NBlocks) {
		bv.set(i * BlockBits, (uint8_t)i);

		const uint8_t val = bv.get(i * BlockBits);
		CHECK(val == i);
	}

	// Make sure nothing was overriden
	GAIA_FOR(NBlocks) {
		const uint8_t val = bv.get(i * BlockBits);
		CHECK(val == i);
	}

	uint8_t mask = 0b10000010;
	core::swap_bits(mask, 1, 4);
	CHECK(mask == 0b10010000);
	core::swap_bits(mask, 0, 7);
	CHECK(mask == 0b00010001);
}

namespace {
	//! Computes the expected result of swapping bits \a left and \a right in \a value.
	//! \tparam T Integral mask type.
	//! \param value Input mask.
	//! \param left First bit index.
	//! \param right Second bit index.
	//! \return Copy of \a value with bits \a left and \a right swapped.
	template <typename T>
	T expected_swap_bits(T value, uint32_t left, uint32_t right) {
		using U = std::make_unsigned_t<T>;
		const U raw = static_cast<U>(value);
		const U bitLeft = (raw >> left) & U(1);
		const U bitRight = (raw >> right) & U(1);
		U cleared = raw & ~(U(1) << left) & ~(U(1) << right);
		cleared |= (bitLeft << right) | (bitRight << left);
		return static_cast<T>(cleared);
	}

	//! Exhaustively checks core::swap_bits across all bit-pair combinations for \tparam T.
	//! \tparam T Integral mask type.
	template <typename T>
	void check_swap_bits_all_pairs(const T* patterns, uint32_t patternCount) {
		constexpr uint32_t BitCount = uint32_t(sizeof(T) * 8U);
		GAIA_FOR(patternCount) {
			const T initial = patterns[i];
			GAIA_FOR_(BitCount, left) {
				GAIA_FOR_(BitCount, right) {
					T actual = initial;
					core::swap_bits(actual, left, right);
					const T expected = expected_swap_bits(initial, left, right);
					CHECK(actual == expected);

					// Swapping the same bit pair a second time must restore the original mask.
					core::swap_bits(actual, left, right);
					CHECK(actual == initial);
				}
			}
		}
	}
} // namespace

TEST_CASE("swap_bits") {
	{
		const uint8_t patterns[] = {0x00u, 0x01u, 0x80u, 0x81u, 0xA5u, 0xFFu};
		check_swap_bits_all_pairs(patterns, (uint32_t)(sizeof(patterns) / sizeof(patterns[0])));
	}

	{
		uint16_t mask = uint16_t(1u << 9);
		core::swap_bits(mask, 0, 9);
		CHECK(mask == 0x0001u);

		core::swap_bits(mask, 0, 9);
		CHECK(mask == uint16_t(1u << 9));

		uint16_t highMask = 0x8000u;
		core::swap_bits(highMask, 8, 15);
		CHECK(highMask == 0x0100u);

		const uint16_t patterns[] = {0x0000u, 0x0001u, 0x0200u, 0x8001u, 0xA55Au, 0xFFFFu};
		check_swap_bits_all_pairs(patterns, (uint32_t)(sizeof(patterns) / sizeof(patterns[0])));
	}

	{
		uint32_t mask = 0x80000000u;
		core::swap_bits(mask, 0, 31);
		CHECK(mask == 0x00000001u);

		core::swap_bits(mask, 31, 0);
		CHECK(mask == 0x80000000u);

		const uint32_t patterns[] = {0x00000000u, 0x00000001u, 0x00010200u, 0x80000001u, 0xA55AA55Au, 0xFFFFFFFFu};
		check_swap_bits_all_pairs(patterns, (uint32_t)(sizeof(patterns) / sizeof(patterns[0])));
	}

	{
		uint64_t mask = 0x8000000000000000ULL;
		core::swap_bits(mask, 0, 63);
		CHECK(mask == 0x0000000000000001ULL);

		core::swap_bits(mask, 63, 0);
		CHECK(mask == 0x8000000000000000ULL);

		uint64_t highMask = uint64_t(1) << 40;
		core::swap_bits(highMask, 5, 40);
		CHECK(highMask == (uint64_t(1) << 5));

		uint64_t upperPair = uint64_t(1) << 32;
		core::swap_bits(upperPair, 32, 63);
		CHECK(upperPair == (uint64_t(1) << 63));

		const uint64_t patterns[] = {0x0000000000000000ULL, 0x0000000000000001ULL, 0x0000010000000000ULL,
																 0x8000000000000001ULL, 0xA55AA55AA55AA55AULL, 0xFFFFFFFFFFFFFFFFULL};
		check_swap_bits_all_pairs(patterns, (uint32_t)(sizeof(patterns) / sizeof(patterns[0])));
	}

	{
		const int8_t s8[] = {int8_t(0), int8_t(1), int8_t(-128), int8_t(-86)};
		check_swap_bits_all_pairs(s8, (uint32_t)(sizeof(s8) / sizeof(s8[0])));

		const int16_t s16[] = {int16_t(0), int16_t(1), int16_t(-32768), int16_t(-21846)};
		check_swap_bits_all_pairs(s16, (uint32_t)(sizeof(s16) / sizeof(s16[0])));

		const int32_t s32[] = {0, 1, INT32_MIN, int32_t(0xA55AA55Au)};
		check_swap_bits_all_pairs(s32, (uint32_t)(sizeof(s32) / sizeof(s32[0])));

		const int64_t s64[] = {0, 1, INT64_MIN, int64_t(0xA55AA55AA55AA55AULL)};
		check_swap_bits_all_pairs(s64, (uint32_t)(sizeof(s64) / sizeof(s64[0])));
	}
}

TEST_CASE("trim") {
	{
		util::str_view str = "  \t\n  Gaia-ECS  \t\n  ";
		const auto t = util::trim(str);
		CHECK(t == "Gaia-ECS");
	}

	{
		util::str_view str = "Gaia-ECS";
		const auto t = util::trim(str);
		CHECK(t == "Gaia-ECS");
	}

	{
		util::str_view str = "";
		const auto t = util::trim(str);
		CHECK(t.empty());
	}

	{
		util::str_view sv = " \t\n  Gaia-ECS  \r\n";
		const auto t = util::trim(sv);
		CHECK(t == "Gaia-ECS");
	}

	{
		util::str_view sv = " \t\r\n ";
		const auto t = util::trim(sv);
		CHECK(t.empty());
	}

	{
		util::str_view sv{};
		const auto t = util::trim(sv);
		CHECK(t.empty());
	}
}

TEST_CASE("util::str") {
	using util::str;
	using util::str_view;

	static_assert(str_view("Gaia-ECS").size() == 8);
	static_assert(!str_view("Gaia-ECS").empty());
	static_assert(str_view("Gaia-ECS").find("ECS") == 5);
	static_assert(str_view("Gaia-ECS").find('-') == 4);
	static_assert(str_view("Gaia-ECS").find_first_of("xyzE") == 5);
	static_assert(str_view("Gaia-ECS").find_last_of('a') == 3);
	static_assert(str_view("Gaia-ECS").find_first_not_of("Ga") == 2);
	static_assert(str_view("Gaia-ECS").find_last_not_of("CS") == 5);
	static_assert(str_view("Gaia-ECS") == str_view("Gaia-ECS"));
	static_assert(str_view("Gaia-ECS") != str_view("gaia-ecs"));
	static_assert(util::trim(str_view(" \tGaia-ECS\n")) == str_view("Gaia-ECS"));

	SUBCASE("basic ownership and empty semantics") {
		str s;
		CHECK(s.empty());
		CHECK(s.size() == 0);
		CHECK(s.find("x") == BadIndex);

		s.append('a');
		CHECK_FALSE(s.empty());
		CHECK(s.size() == 1);
		CHECK(s == "a");

		s.clear();
		CHECK(s.empty());
		CHECK(s.size() == 0);

		s.assign("abc", 3);
		CHECK(s == "abc");
		s.append("def", 3);
		CHECK(s == "abcdef");
		s.reserve(64);
		CHECK(s == "abcdef");
	}

	SUBCASE("span and iterator range compatibility") {
		const str_view sv("Gaia-ECS");
		const std::span<const char> svSpan(sv);
		CHECK(svSpan.size() == 8);
		CHECK(*sv.begin() == 'G');
		CHECK(*(sv.end() - 1) == 'S');

		str s("Gaia-ECS");
		const std::span<const char> sSpan(s);
		CHECK(sSpan.size() == 8);
		CHECK(*s.begin() == 'G');
		CHECK(*(s.end() - 1) == 'S');
	}

	SUBCASE("append grows the buffer geometrically") {
		constexpr uint32_t AppendCount = 4096;
		str s;

		// Every relocation moves the data to a new block, so a changed data pointer counts one.
		uint32_t relocations = 0;
		const char* pLast = s.data();
		GAIA_FOR(AppendCount) {
			s.append("ab", 2);
			if (s.data() != pLast) {
				++relocations;
				pLast = s.data();
			}
		}

		CHECK(s.size() == AppendCount * 2);
		CHECK(s.find("abab") == 0);
		// Growing by half again relocates about log1.5(8192) = 23 times. Exact growth relocated on every append.
		CHECK(relocations <= 32);
	}

	SUBCASE("find supports positional substring and character search") {
		const str s("ababa_xyz_aba");

		CHECK(s.find("aba") == 0);
		CHECK(s.find("aba", 1) == 2);
		CHECK(s.find("aba", 3) == 10);
		CHECK(s.find("aba", 11) == BadIndex);

		CHECK(s.find('x') == 6);
		CHECK(s.find('a', 1) == 2);
		CHECK(s.find('q') == BadIndex);

		CHECK(s.find("", 0) == 0);
		CHECK(s.find("", 4) == 4);
		CHECK(s.find("", (uint32_t)s.size()) == s.size());
		CHECK(s.find("", (uint32_t)s.size() + 1) == BadIndex);
	}

	SUBCASE("find_first_of and find_last_of") {
		const str s("0123abc3210");

		CHECK(s.find_first_of("abc") == 4);
		CHECK(s.find_first_of("c") == 6);
		CHECK(s.find_first_of('2') == 2);
		CHECK(s.find_first_of("xyz") == BadIndex);

		CHECK(s.find_last_of("abc") == 6);
		CHECK(s.find_last_of("abc", 5) == 5);
		CHECK(s.find_last_of('3') == 7);
		CHECK(s.find_last_of('3', 6) == 3);
		CHECK(s.find_last_of("xyz") == BadIndex);
		CHECK(s.find_last_of("") == BadIndex);
	}

	SUBCASE("find_first_not_of and find_last_not_of") {
		const str s("000abc000");

		CHECK(s.find_first_not_of('0') == 3);
		CHECK(s.find_first_not_of("0") == 3);
		CHECK(s.find_first_not_of("0abc") == BadIndex);
		CHECK(s.find_first_not_of("") == 0);

		CHECK(s.find_last_not_of('0') == 5);
		CHECK(s.find_last_not_of("0") == 5);
		CHECK(s.find_last_not_of("0abc") == BadIndex);
		CHECK(s.find_last_not_of("") == 8);
		CHECK(s.find_last_not_of("", 3) == 3);

		const str empty;
		CHECK(empty.find_first_not_of("") == BadIndex);
		CHECK(empty.find_last_not_of("") == BadIndex);
	}

	SUBCASE("str_view search parity") {
		const str_view v("cabba", 5);

		CHECK(v.find("abb") == 1);
		CHECK(v.find('a') == 1);
		CHECK(v.find('a', 2) == 4);
		CHECK(v.find("bb", 3) == BadIndex);

		CHECK(v.find_first_of("bx") == 2);
		CHECK(v.find_last_of("ab") == 4);
		CHECK(v.find_last_of('b') == 3);

		CHECK(v.find_first_not_of("ca") == 2);
		CHECK(v.find_last_not_of("ab") == 0);

		CHECK(v.find("", 5) == 5);
		CHECK(v.find("", 6) == BadIndex);
	}
}

//------------------------------------------------------------------------------
// Containers
//------------------------------------------------------------------------------

TEST_CASE("fwd_llist") {
	struct Foo: cnt::fwd_llist_base<Foo> {
		uint32_t value = 0;
	};

	constexpr uint32_t N = 16;
	cnt::darray<Foo*> foos_backup;
	cnt::darray<Foo*> foos;
	foos_backup.resize(N);
	foos.resize(N);
	GAIA_FOR(N) {
		auto*& f = foos[i];
		f = new Foo();
		f->value = i;

		foos_backup[i] = f;
	}

	cnt::fwd_llist<Foo> list;
	GAIA_FOR(N) list.link(foos[i]);
	CHECK(list.size() == N);
	CHECK(list.has(foos[0]));
	CHECK(list.has(foos[N - 1]));

	// Check forward pointers
	{
		CHECK(foos[0]->get_fwd_llist_link().next == nullptr);
		GAIA_FOR(N - 1) {
			CHECK(foos[i + 1]->get_fwd_llist_link().next == foos[i]);
		}
		GAIA_FOR(N) {
			CHECK(foos[i]->get_fwd_llist_link().linked());
		}
	}

	// Check via assigned indices
	{
		uint32_t idx = 0;
		for (const auto& foo: list) {
			const auto foosIdx = foos.size() - idx - 1;
			const auto* f = foos[foosIdx];
			CHECK(foo.value == f->value);
			++idx;
		}
		CHECK(idx == N);
	}

	// Check explicit iterator API
	{
		auto it = list.begin();
		CHECK(it->value == N - 1);
		const auto itPrev = it++;
		CHECK(itPrev->value == N - 1);
		CHECK(it->value == N - 2);

		const auto& listConst = list;
		auto cit = listConst.begin();
		CHECK(cit->value == N - 1);
		CHECK(listConst.cbegin() == listConst.begin());
		CHECK(listConst.cend() == listConst.end());
	}

	// Check forward pointers after a node from the middle of the list is removed
	{
		list.unlink(foos[5]);
		CHECK_FALSE(foos[5]->get_fwd_llist_link().linked());
		CHECK_FALSE(list.has(foos[5]));
		foos.retain([](const Foo* f) {
			return f->value != 5;
		});

		uint32_t idx = 0;
		for (const auto& foo: list) {
			const auto foosIdx = foos.size() - idx - 1;
			const auto* f = foos[foosIdx];
			CHECK(foo.value == f->value);
			++idx;
		}
		CHECK(idx == N - 1);
	}

	// Check forward pointers after a node at the end is removed
	{
		list.unlink(foos.back());
		CHECK_FALSE(foos.back()->get_fwd_llist_link().linked());
		foos.retain([&](const Foo* f) {
			return f->value != N - 1;
		});

		uint32_t idx = 0;
		for (const auto& foo: list) {
			const auto foosIdx = foos.size() - idx - 1;
			const auto* f = foos[foosIdx];
			CHECK(foo.value == f->value);
			++idx;
		}
		CHECK(idx == N - 2);
	}

	// Check forward pointers after a node at the beginning is removed
	{
		list.unlink(foos.front());
		CHECK_FALSE(foos.front()->get_fwd_llist_link().linked());
		foos.retain([&](const Foo* f) {
			return f->value != 0;
		});

		uint32_t idx = 0;
		for (const auto& foo: list) {
			const auto foosIdx = foos.size() - idx - 1;
			const auto* f = foos[foosIdx];
			CHECK(foo.value == f->value);
			++idx;
		}
		CHECK(idx == N - 3);
	}

	list.clear();
	CHECK(list.size() == 0);
	CHECK(list.empty());

	for (auto* f: foos_backup)
		delete f;
}

template <typename Container>
void fixed_arr_test() {
	using cont_item = typename Container::value_type;

	constexpr auto N = Container::extent;
	static_assert(N > 2); // we need at least 2 items to complete this test
	Container arr;

	GAIA_FOR(N) {
		arr[i] = i;
		CHECK(arr[i] == i);
	}
	CHECK(arr.back() == N - 1);
	// Verify the values remain the same even after the internal buffer is reallocated
	GAIA_FOR(N) CHECK(arr[i] == i);
	// Copy assignment
	{
		Container arrCopy = arr;
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
	}
	// Copy constructor
	{
		Container arrCopy(arr);
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
	}
	// Move assignment
	{
		Container arrCopy = GAIA_MOV(arr);
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}
	// Move constructor
	{
		Container arrCopy(GAIA_MOV(arr));
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}

	// Container comparison
	{
		Container arrEmpty(core::zero);
		CHECK_FALSE(arrEmpty == arr);

		Container arr2(arr);
		CHECK(arr2 == arr);
	}

	uint32_t cnt = 0;
	for (auto val: arr) {
		CHECK(val == cnt);
		++cnt;
	}
	CHECK(cnt == N);
	CHECK(cnt == arr.size());

	std::span<const cont_item> view{arr.data(), arr.size()};

	CHECK(core::find(arr, 0U) == arr.cbegin());
	CHECK(core::find(arr, N) == arr.cend());
	CHECK(core::find(view, 0U) == view.begin());
	CHECK(core::find(view, N) == view.end());

	CHECK(core::has(arr, 0U));
	CHECK(core::has(view, 0U));
	CHECK_FALSE(core::has(arr, N));
	CHECK_FALSE(core::has(view, N));
}

TEST_CASE("Containers - sarr") {
	constexpr uint32_t N = 100;
	using TrivialT = cnt::sarr<uint32_t, N>;
	using NonTrivialT = cnt::sarr<TypeNonTrivial<uint32_t>, N>;
	SUBCASE("trivial_types") {
		fixed_arr_test<TrivialT>();
	}
	SUBCASE("non_trivial_types") {
		fixed_arr_test<NonTrivialT>();
	}
}

template <typename Container>
void resizable_arr_test(uint32_t N) {
	using cont_item = typename Container::value_type;
	GAIA_ASSERT(N > 2); // we need at least 2 items to complete this test

	Container arr;
	GAIA_FOR(N) {
		arr.push_back(i);
		CHECK(arr[i] == i);
		CHECK(arr.back() == i);
	}

	// Verify the values remain the same even after the internal buffer is reallocated
	GAIA_FOR(N) CHECK(arr[i] == i);

	arr = {};
	arr.resize(N);
	GAIA_FOR(N) {
		arr[i] = i;
		CHECK(arr[i] == i);
	}

	arr = {};
	arr.resize(2, cont_item(7));
	CHECK(arr.size() == 2);
	CHECK(arr[0] == cont_item(7));
	CHECK(arr[1] == cont_item(7));

	arr[0] = cont_item(0);
	arr[1] = cont_item(1);
	arr.resize(N, cont_item(9));
	CHECK(arr.size() == N);
	CHECK(arr[0] == cont_item(0));
	CHECK(arr[1] == cont_item(1));
	GAIA_FOR2(2, N) CHECK(arr[i] == cont_item(9));

	arr = {};
	arr.resize(N);
	GAIA_FOR(N) {
		arr[i] = i;
		CHECK(arr[i] == i);
	}

	// Verify the values remain the same even after the internal buffer is reallocated
	GAIA_FOR(N) CHECK(arr[i] == i);

	// Copy assignment
	{
		Container arrCopy = arr;
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
	}
	// Copy constructor
	{
		Container arrCopy(arr);
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
	}
	// Move assignment
	{
		Container arrCopy = GAIA_MOV(arr);
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}
	// Move constructor
	{
		Container arrCopy(GAIA_MOV(arr));
		GAIA_FOR(N) CHECK(arrCopy[i] == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}

	// Container comparison
	{
		Container arrEmpty(core::zero);
		CHECK_FALSE(arrEmpty == arr);

		Container arr2(arr);
		CHECK(arr2 == arr);
	}

	uint32_t cnt = 0;
	for (auto&& val: arr) {
		CHECK(val == cnt);
		++cnt;
	}
	CHECK(cnt == N);
	CHECK(cnt == arr.size());

	std::span<const cont_item> view{arr.data(), arr.size()};

	CHECK(core::find(arr, 0U) == arr.cbegin());
	CHECK(core::find(arr, N) == arr.cend());
	CHECK(core::find(view, 0U) == view.begin());
	CHECK(core::find(view, N) == view.end());

	CHECK(core::has(arr, 0U));
	CHECK(core::has(view, 0U));
	CHECK_FALSE(core::has(arr, N));
	CHECK_FALSE(core::has(view, N));

	arr.erase(arr.begin());
	CHECK(arr.size() == (N - 1));
	CHECK(core::find(arr, 0U) == arr.cend());
	GAIA_EACH(arr)
	CHECK(arr[i] == i + 1);

	arr.clear();
	CHECK(arr.empty());

	arr.push_back(11);
	arr.erase(arr.begin());
	CHECK(arr.empty());

	arr.push_back(11);
	arr.push_back(12);
	arr.push_back(13);
	arr.push_back(14);
	arr.push_back(15);
	arr.erase(arr.begin() + 1, arr.begin() + 4);
	CHECK(arr.size() == 2);
	CHECK(arr[0] == 11);
	CHECK(arr[1] == 15);

	arr.erase(arr.begin(), arr.end());
	CHECK(arr.empty());

	arr.push_back(11);
	arr.push_back(12);
	arr.push_back(13);
	arr.push_back(14);
	arr.push_back(15);
	arr.erase(arr.begin() + 1);
	CHECK(arr.size() == 4);
	CHECK(arr[0] == 11);
	CHECK(arr[1] == 13);
	CHECK(arr[2] == 14);
	CHECK(arr[3] == 15);
	arr.erase(arr.begin() + 3);
	CHECK(arr.size() == 3);
	CHECK(arr[0] == 11);
	CHECK(arr[1] == 13);
	CHECK(arr[2] == 14);
	arr.erase(arr.begin());
	arr.erase(arr.begin());
	arr.erase(arr.begin());
	CHECK(arr.size() == 0);
	CHECK(arr.empty());

	// Insert before capacity changes
	{
		arr = {};
		arr.push_back(11);
		arr.push_back(13);
		arr.push_back(14);
		arr.insert(arr.begin() + 1, 12);
		CHECK(arr.size() == 4);
		CHECK(arr[0] == 11);
		CHECK(arr[1] == 12);
		CHECK(arr[2] == 13);
		CHECK(arr[3] == 14);

		arr.insert(arr.begin(), 10);
		CHECK(arr.size() == 5);
		CHECK(arr[0] == 10);
		CHECK(arr[1] == 11);
		CHECK(arr[2] == 12);
		CHECK(arr[3] == 13);
		CHECK(arr[4] == 14);
	}

	// Insert with capacity change
	{
		arr = {};
		arr.push_back(11);
		arr.push_back(13);
		arr.push_back(14);
		arr.push_back(15);
		arr.insert(arr.begin() + 1, 12);
		CHECK(arr.size() == 5);
		CHECK(arr[0] == 11);
		CHECK(arr[1] == 12);
		CHECK(arr[2] == 13);
		CHECK(arr[3] == 14);
		CHECK(arr[4] == 15);

		arr.insert(arr.begin(), 10);
		CHECK(arr.size() == 6);
		CHECK(arr[0] == 10);
		CHECK(arr[1] == 11);
		CHECK(arr[2] == 12);
		CHECK(arr[3] == 13);
		CHECK(arr[4] == 14);
		CHECK(arr[5] == 15);
	}
}

template <typename Container>
void resizable_arr_soa_resize_fill_test(uint32_t count) {
	using cont_item = typename Container::value_type;
	GAIA_ASSERT(count > 2);

	const cont_item first{1, 2, 3};
	const cont_item second{4, 5, 6};
	const cont_item third{7, 8, 9};

	Container arr;
	arr.resize(2, first);
	CHECK(arr.size() == 2);
	CHECK(arr[0] == first);
	CHECK(arr[1] == first);

	arr[0] = second;
	arr[1] = third;
	arr.resize(count, first);

	CHECK(arr.size() == count);
	CHECK(arr[0] == second);
	CHECK(arr[1] == third);
	GAIA_FOR2(2, count) CHECK(arr[i] == first);
}

template <typename Container>
void soa_iterator_subtraction_test(Container& arr) {
	const auto last = *(arr.end() - 1);
	CHECK(last.x == 4.0f);
	CHECK(last.y == 5.0f);
	CHECK(last.z == 6.0f);

	const auto& constArr = arr;
	const auto second = *(constArr.cend() - 3);
	CHECK(second.x == 2.0f);
	CHECK(second.y == 3.0f);
	CHECK(second.z == 4.0f);
}

template <typename T>
struct test_forward_iterator {
	using iterator_category = core::forward_iterator_tag;
	using value_type = T;
	using difference_type = std::ptrdiff_t;
	using pointer = const T*;
	using reference = const T&;

	pointer ptr;

	reference operator*() const {
		return *ptr;
	}
	test_forward_iterator& operator++() {
		++ptr;
		return *this;
	}
	bool operator!=(const test_forward_iterator& other) const {
		return ptr != other.ptr;
	}
};

template <typename Container, typename T, size_t N>
void input_range_constructor_test(const T (&values)[N]) {
	Container arr(test_forward_iterator<T>{values}, test_forward_iterator<T>{values + N});
	CHECK(arr.size() == N);
	GAIA_FOR(N) CHECK(arr[i] == values[i]);
}

template <typename Container, typename T>
void lvalue_insert_test(const T& first, const T& insertedValue, const T& third, const T& fourth) {
	Container arr;
	arr.push_back(first);
	arr.push_back(third);
	arr.push_back(fourth);

	const auto inserted = arr.insert(arr.begin() + 1, insertedValue);
	CHECK(inserted == arr.begin() + 1);
	CHECK(arr.size() == 4);
	CHECK(arr[0] == first);
	CHECK(arr[1] == insertedValue);
	CHECK(arr[2] == third);
	CHECK(arr[3] == fourth);
}

//! Grows a container one element at a time with resize: an exact resize keeps capacity at the
//! size, a scaled one reallocates only a logarithmic number of times. Every element keeps its value.
//! \tparam Container Dynamic array type under test.
//! \tparam Make Callable type producing a value from an index.
//! \param make Produces the value stored at each index.
template <typename Container, typename Make>
void resize_policy_test(Make&& make) {
	constexpr uint32_t Count = 10000;
	for (const auto policy: {cnt::ResizePolicy::Exact, cnt::ResizePolicy::Scale}) {
		Container arr;
		uint32_t reallocations = 0;
		auto capacity = arr.capacity();
		for (uint32_t i = 0; i < Count; ++i) {
			arr.resize(i + 1, policy);
			arr[i] = make(i);
			if (arr.capacity() != capacity) {
				++reallocations;
				capacity = arr.capacity();
			}
		}
		CHECK(arr.size() == Count);
		if (policy == cnt::ResizePolicy::Exact)
			CHECK(arr.capacity() == Count);
		else
			CHECK(reallocations <= 32);
		bool same = true;
		GAIA_FOR(Count) same = same && arr[i] == make(i);
		CHECK(same);
	}
	Container filled;
	filled.resize(3, make(7), cnt::ResizePolicy::Scale);
	filled.resize(5, make(8), cnt::ResizePolicy::Scale);
	CHECK(filled.size() == 5);
	CHECK(filled[2] == make(7));
	CHECK(filled[4] == make(8));
}

//! Inserts at end() into an empty and a non-empty container, by copy and by move: each value lands
//! last and insert returns an iterator to it.
//! \tparam Container Array type under test, holding uint32_t values.
template <typename Container>
void end_insert_test() {
	Container arr;
	auto it = arr.insert(arr.end(), 1U);
	CHECK(it == arr.begin());
	arr.push_back(2U);
	const uint32_t third = 3U;
	it = arr.insert(arr.end(), third);
	CHECK(it == arr.begin() + 2);
	it = arr.insert(arr.end(), 4U);
	CHECK(it == arr.begin() + 3);
	CHECK(arr.size() == 4);
	GAIA_FOR(4) CHECK(arr[i] == i + 1U);
}

template <typename Container>
void soa_mutation_test() {
	using T = typename Container::value_type;
	const T values[] = {{1, 11, 21}, {2, 12, 22}, {3, 13, 23}, {4, 14, 24}, {5, 15, 25}, {6, 16, 26}};

	Container arr;
	arr.push_back(values[0]);
	arr.push_back(values[2]);
	arr.push_back(values[4]);

	auto it = arr.insert(arr.begin() + 1, values[1]);
	CHECK(it == arr.begin() + 1);
	it = arr.insert(arr.end() - 1, T(values[3]));
	CHECK(it == arr.begin() + 3);
	it = arr.insert(arr.end(), values[5]);
	CHECK(it == arr.begin() + 5);
	CHECK(arr.size() == 6);
	GAIA_FOR(6) CHECK(arr[i] == values[i]);

	it = arr.erase(arr.begin() + 1);
	CHECK(it == arr.begin() + 1);
	CHECK(*it == values[2]);
	it = arr.erase(arr.begin() + 2, arr.begin() + 4);
	CHECK(it == arr.begin() + 2);
	CHECK(*it == values[5]);
	CHECK(arr.size() == 3);
	CHECK(arr[0] == values[0]);
	CHECK(arr[1] == values[2]);
	CHECK(arr[2] == values[5]);

	it = arr.erase(arr.begin() + 2, arr.end());
	CHECK(it == arr.end());
	CHECK(arr.size() == 2);
	CHECK(arr[0] == values[0]);
	CHECK(arr[1] == values[2]);
}

template <typename Container, bool Fixed = false, typename T, size_t N>
void reverse_array_test(const T (&values)[N]) {
	static_assert(std::is_same_v<typename Container::difference_type, int32_t>);
	static_assert(std::is_signed_v<typename Container::difference_type>);
	static_assert(sizeof(typename Container::difference_type) == sizeof(typename Container::size_type));

	Container arr;
	if constexpr (Fixed) {
		CHECK(arr.size() == N);
		GAIA_FOR(N) arr[i] = values[i];
	} else {
		GAIA_FOR(N) arr.push_back(values[i]);
	}

	auto it = arr.rbegin();
	const auto itEnd = arr.rend();
	CHECK(itEnd - it == (typename Container::reverse_iterator::difference_type)N);
	CHECK(*(it + 2) == values[N - 3]);
	CHECK((itEnd - (typename Container::reverse_iterator::difference_type)N) == it);
	GAIA_FOR(N) CHECK(it[(typename Container::difference_type)i] == values[N - i - 1]);
	GAIA_FOR(N) {
		CHECK(*it == values[N - i - 1]);
		++it;
	}
	CHECK(it == itEnd);

	const auto& constArr = arr;
	auto constIt = constArr.crbegin();
	const auto constItEnd = constArr.crend();
	GAIA_FOR(N) {
		CHECK(*constIt == values[N - i - 1]);
		++constIt;
	}
	CHECK(constIt == constItEnd);

	if constexpr (!Fixed) {
		Container empty;
		CHECK(empty.rbegin() == empty.rend());
		const auto& constEmpty = empty;
		CHECK(constEmpty.crbegin() == constEmpty.crend());
	}
}

template <typename Container>
void retainable_arr_test() {
	using cont_item = typename Container::value_type;

	constexpr cont_item original[] = {2, 5, 10, 8, 9, 21, 22, 24, 36, 7};
	constexpr cont_item expected[] = {2, 10, 8, 22, 24, 36};

	constexpr auto cntOriginal = sizeof(original) / sizeof(cont_item);
	constexpr auto cntExpected = sizeof(expected) / sizeof(cont_item);

	Container arr;
	arr.resize(cntOriginal);
	GAIA_EACH(arr) arr[i] = original[i];

	arr.retain([](const cont_item& item) {
		// Keep only even numbers
		return item % 2 == 0;
	});

	CHECK(arr.size() == cntExpected);
	GAIA_EACH(arr) {
		CHECK(arr[i] == expected[i]);
	}
}

TEST_CASE("Containers - sarr_ext") {
	constexpr uint32_t N = 100;
	using TrivialT = cnt::sarr_ext<uint32_t, 100>;
	using NonTrivialT = cnt::sarr_ext<TypeNonTrivial<uint32_t>, 100>;
	using NonTrivialT3 = cnt::darr<TypeNonTrivialC<uint32_t>>;
	using NonTrivialT4 = cnt::darr<TypeNonTrivialM<uint32_t>>;
	SUBCASE("trivial_types") {
		resizable_arr_test<TrivialT>(N);
	}
	SUBCASE("non_trivial_types") {
		resizable_arr_test<NonTrivialT>(N);
		resizable_arr_test<NonTrivialT3>(N);
		resizable_arr_test<NonTrivialT4>(N);
	}
	SUBCASE("retain") {
		retainable_arr_test<TrivialT>();
	}
}

TEST_CASE("Containers - darr") {
	constexpr uint32_t N = 100;
	constexpr uint32_t M = 10000;
	using TrivialT = cnt::darr<uint32_t>;
	using NonTrivialT = cnt::darr<TypeNonTrivial<uint32_t>>;
	using NonTrivialT3 = cnt::darr<TypeNonTrivialC<uint32_t>>;
	using NonTrivialT4 = cnt::darr<TypeNonTrivialM<uint32_t>>;
	SUBCASE("trivial_types") {
		resizable_arr_test<TrivialT>(N);
		resizable_arr_test<TrivialT>(M);
	}
	SUBCASE("non_trivial_types") {
		resizable_arr_test<NonTrivialT>(N);
		resizable_arr_test<NonTrivialT>(M);

		resizable_arr_test<NonTrivialT3>(N);
		resizable_arr_test<NonTrivialT3>(M);

		resizable_arr_test<NonTrivialT4>(N);
		resizable_arr_test<NonTrivialT4>(M);
	}
	SUBCASE("retain") {
		retainable_arr_test<TrivialT>();
	}
}

TEST_CASE("Containers - darr_ext") {
	constexpr uint32_t N = 100;
	constexpr uint32_t M = 10000;
	using TrivialT1 = cnt::darr_ext<uint32_t, 50>;
	using TrivialT2 = cnt::darr_ext<uint32_t, 100>;
	using NonTrivialT1 = cnt::darr_ext<TypeNonTrivial<uint32_t>, 50>;
	using NonTrivialT2 = cnt::darr_ext<TypeNonTrivial<uint32_t>, 100>;
	using NonTrivialT3 = cnt::darr_ext<TypeNonTrivialC<uint32_t>, 100>;
	using NonTrivialT4 = cnt::darr_ext<TypeNonTrivialM<uint32_t>, 100>;

	SUBCASE("trivial_types") {
		resizable_arr_test<TrivialT1>(N);
		resizable_arr_test<TrivialT1>(M);
		resizable_arr_test<TrivialT1>(M);

		resizable_arr_test<TrivialT2>(N);
		resizable_arr_test<TrivialT2>(M);
	}
	SUBCASE("non_trivial_types") {
		resizable_arr_test<NonTrivialT1>(N);
		resizable_arr_test<NonTrivialT1>(M);

		resizable_arr_test<NonTrivialT2>(N);
		resizable_arr_test<NonTrivialT2>(M);

		resizable_arr_test<NonTrivialT3>(N);
		resizable_arr_test<NonTrivialT3>(M);

		resizable_arr_test<NonTrivialT4>(N);
		resizable_arr_test<NonTrivialT4>(M);
	}
	SUBCASE("retain") {
		retainable_arr_test<TrivialT1>();
	}
	SUBCASE("compact layout and inline-to-heap growth transitions") {
#if UINTPTR_MAX == UINT64_MAX
		static_assert(sizeof(cnt::darr_ext<uint32_t, 4>) == 32);
		static_assert(sizeof(cnt::darr_ext_soa<PositionSoA, 4>) == 64);
#endif
		// Exercise first-growth-past-inline via push_back, insert, shrink_to_fit, and regrow on SoA.
		cnt::darr_ext_soa<PositionSoA, 4> soa;
		GAIA_FOR(4) soa.push_back(PositionSoA{(float)i, (float)(i * 2), (float)(i * 3)});
		CHECK(soa.capacity() == 4);

		// First transition from inline storage to heap via try_grow() in push_back().
		soa.push_back(PositionSoA{4.0f, 8.0f, 12.0f});
		CHECK(soa.size() == 5);
		CHECK(soa.capacity() > 4);
		GAIA_FOR(5) CHECK(soa[i] == PositionSoA{(float)i, (float)(i * 2), (float)(i * 3)});

		// Heap-to-heap growth via try_grow() and insert().
		const auto capBefore = soa.capacity();
		while (soa.size() < capBefore)
			soa.emplace_back((float)soa.size(), (float)(soa.size() * 2), (float)(soa.size() * 3));
		soa.insert(soa.begin() + 2, PositionSoA{99.0f, 198.0f, 297.0f});
		CHECK(soa.capacity() > capBefore);
		CHECK(soa[2] == PositionSoA{99.0f, 198.0f, 297.0f});
		CHECK(soa[3] == PositionSoA{2.0f, 4.0f, 6.0f});

		// Shrink back to inline storage, then regrow via push_back() again.
		soa.resize(3);
		soa.shrink_to_fit();
		CHECK(soa.capacity() == 4);
		CHECK(soa[0] == PositionSoA{0.0f, 0.0f, 0.0f});
		CHECK(soa[1] == PositionSoA{1.0f, 2.0f, 3.0f});
		CHECK(soa[2] == PositionSoA{99.0f, 198.0f, 297.0f});

		soa.push_back(PositionSoA{10.0f, 20.0f, 30.0f});
		soa.push_back(PositionSoA{11.0f, 22.0f, 33.0f});
		CHECK(soa.size() == 5);
		CHECK(soa.capacity() > 4);
		CHECK(soa[4] == PositionSoA{11.0f, 22.0f, 33.0f});
	}
}

TEST_CASE("Containers - SoA resize fill") {
	resizable_arr_soa_resize_fill_test<cnt::darr_soa<PositionSoA>>(16);
	resizable_arr_soa_resize_fill_test<cnt::darr_ext_soa<PositionSoA, 8>>(16);
	resizable_arr_soa_resize_fill_test<cnt::sarr_ext_soa<PositionSoA, 16>>(16);
}

TEST_CASE("Containers - SoA resize within capacity") {
	cnt::darr_soa<PositionSoA> arr;
	arr.reserve(16);
	arr.resize(4, PositionSoA{1, 2, 3});
	arr.resize(12, PositionSoA{4, 5, 6});
	CHECK(arr.size() == 12);
	GAIA_FOR(4) CHECK(arr[i] == PositionSoA{1, 2, 3});
	GAIA_FOR2(4, 12) CHECK(arr[i] == PositionSoA{4, 5, 6});
}

TEST_CASE("Containers - SoA iterator subtraction") {
	cnt::sarr_soa<PositionSoA, 4> fixed;
	GAIA_EACH(fixed) fixed[i] = {(float)i + 1.0f, (float)i + 2.0f, (float)i + 3.0f};
	soa_iterator_subtraction_test(fixed);

	cnt::sarr_ext_soa<PositionSoA, 4> inlineResizable;
	inlineResizable.resize(4);
	GAIA_EACH(inlineResizable)
	inlineResizable[i] = {(float)i + 1.0f, (float)i + 2.0f, (float)i + 3.0f};
	soa_iterator_subtraction_test(inlineResizable);

	cnt::darr_soa<PositionSoA> dynamic;
	dynamic.resize(4);
	GAIA_EACH(dynamic) dynamic[i] = {(float)i + 1.0f, (float)i + 2.0f, (float)i + 3.0f};
	soa_iterator_subtraction_test(dynamic);

	cnt::darr_ext_soa<PositionSoA, 4> dynamicInline;
	dynamicInline.resize(4);
	GAIA_EACH(dynamicInline) dynamicInline[i] = {(float)i + 1.0f, (float)i + 2.0f, (float)i + 3.0f};
	soa_iterator_subtraction_test(dynamicInline);
}

TEST_CASE("Containers - forward iterator range construction") {
	const uint32_t aosValues[] = {10, 20, 30, 40};
	input_range_constructor_test<cnt::sarr<uint32_t, 4>>(aosValues);
	input_range_constructor_test<cnt::sarr_ext<uint32_t, 4>>(aosValues);
	input_range_constructor_test<cnt::darr<uint32_t>>(aosValues);
	input_range_constructor_test<cnt::darr_ext<uint32_t, 4>>(aosValues);

	const PositionSoA soaValues[] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, {10, 11, 12}};
	input_range_constructor_test<cnt::sarr_soa<PositionSoA, 4>>(soaValues);
	input_range_constructor_test<cnt::sarr_ext_soa<PositionSoA, 4>>(soaValues);
	input_range_constructor_test<cnt::darr_soa<PositionSoA>>(soaValues);
	input_range_constructor_test<cnt::darr_ext_soa<PositionSoA, 4>>(soaValues);
}

TEST_CASE("Containers - dynamic lvalue insertion") {
	lvalue_insert_test<cnt::darr<uint32_t>>(1U, 2U, 3U, 4U);
	lvalue_insert_test<cnt::darr_ext<uint32_t, 4>>(1U, 2U, 3U, 4U);
}

TEST_CASE("Containers - resize policy") {
	const auto number = [](uint32_t i) {
		return i * 3U + 1U;
	};
	resize_policy_test<cnt::darr<uint32_t>>(number);
	resize_policy_test<cnt::darr_ext<uint32_t, 4>>(number);
	const auto position = [](uint32_t i) {
		return PositionSoA{(float)i, (float)(i + 1), (float)(i + 2)};
	};
	resize_policy_test<cnt::darr_soa<PositionSoA>>(position);
	resize_policy_test<cnt::darr_ext_soa<PositionSoA, 4>>(position);
}

TEST_CASE("Containers - insertion at the end") {
	end_insert_test<cnt::darr<uint32_t>>();
	end_insert_test<cnt::darr_ext<uint32_t, 2>>();
	end_insert_test<cnt::darr_ext<uint32_t, 8>>();
	end_insert_test<cnt::sarr_ext<uint32_t, 8>>();
}

TEST_CASE("Containers - SoA mutation iterators") {
	soa_mutation_test<cnt::sarr_ext_soa<PositionSoA, 8>>();
	soa_mutation_test<cnt::darr_soa<PositionSoA>>();
	soa_mutation_test<cnt::darr_ext_soa<PositionSoA, 4>>();
}

TEST_CASE("Containers - reverse array iteration") {
	const uint32_t aosValues[] = {10, 20, 30, 40};
	reverse_array_test<cnt::sarr<uint32_t, 4>, true>(aosValues);
	reverse_array_test<cnt::sarr_ext<uint32_t, 4>>(aosValues);
	reverse_array_test<cnt::darr<uint32_t>>(aosValues);
	reverse_array_test<cnt::darr_ext<uint32_t, 4>>(aosValues);

	const PositionSoA soaValues[] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, {10, 11, 12}};
	reverse_array_test<cnt::sarr_soa<PositionSoA, 4>, true>(soaValues);
	reverse_array_test<cnt::sarr_ext_soa<PositionSoA, 4>>(soaValues);
	reverse_array_test<cnt::darr_soa<PositionSoA>>(soaValues);
	reverse_array_test<cnt::darr_ext_soa<PositionSoA, 4>>(soaValues);
}

//! Counts copies so tests can prove that rvalues are moved through generic forwarding code.
struct CopyCounted {
	inline static uint32_t copies = 0;
	CopyCounted() = default;
	CopyCounted(const CopyCounted&) {
		++copies;
	}
	CopyCounted(CopyCounted&&) noexcept = default;
	CopyCounted& operator=(const CopyCounted&) {
		++copies;
		return *this;
	}
	CopyCounted& operator=(CopyCounted&&) noexcept = default;
};

TEST_CASE("Containers - map emplace moves rvalue values") {
	cnt::map<uint32_t, CopyCounted> m;

	CopyCounted::copies = 0;
	m.try_emplace(1U, CopyCounted{});
	m.emplace(2U, CopyCounted{});
	GAIA_FOR(64) m.try_emplace(i + 3U, CopyCounted{});
	CHECK(m.size() == 66);
	CHECK(CopyCounted::copies == 0);
}

//------------------------------------------------------------------------------
// Signals
//------------------------------------------------------------------------------

using sig_func_t = void(ecs::Entity, ecs::Entity, uint32_t&);
void test_func([[maybe_unused]] ecs::Entity e1, [[maybe_unused]] ecs::Entity e2, uint32_t& cnt) {
	GAIA_ASSERT(e1 == e2);
	++cnt;
}

struct SigFoo {
	void on_event([[maybe_unused]] ecs::Entity e1, [[maybe_unused]] ecs::Entity e2, uint32_t& cnt) {
		GAIA_ASSERT(e1 == e2);
		++cnt;
	}
};

TEST_CASE("Delegates") {
	TestWorld twld;
	auto e1 = wld.add();
	auto e2 = wld.add();
	(void)e2;

	// free function
	{
		util::delegate<sig_func_t> d;
		CHECK_FALSE(d.operator bool());
		d.bind<test_func>();
		CHECK(d.operator bool());

		uint32_t i = 0;
		d(e1, e1, i);
		CHECK(i == 1);

		d.reset();
		CHECK_FALSE(d.operator bool());
	}

	// class
	{
		SigFoo f;
		util::delegate<sig_func_t> d;
		CHECK_FALSE(d.operator bool());
		d.bind<&SigFoo::on_event>(f);
		CHECK(d.operator bool());

		uint32_t i = 0;
		d(e1, e1, i);
		CHECK(i == 1);
	}

	// non-capturing lambda-like construct
	{
		struct dummyCtx {
			void operator()([[maybe_unused]] ecs::Entity e1, [[maybe_unused]] ecs::Entity e2, uint32_t& cnt) {
				GAIA_ASSERT(e1 == e2);
				++cnt;
			}
		} dummy;
		util::delegate<sig_func_t> d;
		d.bind<&dummyCtx::operator()>(dummy);

		uint32_t i = 0;
		d(e1, e1, i);
		CHECK(i);
	}
}

void take_copy_counted(CopyCounted) {}

struct CopyCountedSink {
	void take(CopyCounted) {}
};

TEST_CASE("Delegates - by-value arguments are moved to callables taking fewer parameters") {
	// Binding a callable with fewer parameters than the delegate goes through the tuple-forwarding path.
	util::delegate<void(CopyCounted, uint32_t)> d;
	d.bind<take_copy_counted>();
	CopyCounted::copies = 0;
	d(CopyCounted{}, 1U);
	CHECK(CopyCounted::copies == 0);

	CopyCountedSink sink;
	d.bind<&CopyCountedSink::take>(sink);
	CopyCounted::copies = 0;
	d(CopyCounted{}, 1U);
	CHECK(CopyCounted::copies == 0);
}

TEST_CASE("Signals") {
	TestWorld twld;
	auto e1 = wld.add();
	auto e2 = wld.add();
	auto e3 = wld.add();
	util::signal<sig_func_t> sig;

	{
		util::sink<sig_func_t> sink{sig};
		CHECK(sig.size() == 0);
		CHECK(sig.empty());

		// No bindings, zero expected
		uint32_t cnt = 0;
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 0);

		// Free function bound
		cnt = 0;
		sink.bind<test_func>();
		CHECK(sig.size() == 1);
		CHECK(!sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 3);

		// Unbind the function, zero expected
		cnt = 0;
		sink.unbind<test_func>();
		CHECK(sig.size() == 0);
		CHECK(sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 0);

		// Bind again
		cnt = 0;
		sink.bind<test_func>();
		CHECK(sig.size() == 1);
		CHECK(!sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 3);

		// Reset the sink object, zero expected
		cnt = 0;
		sink.reset();
		CHECK(sig.size() == 0);
		CHECK(sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 0);
	}
	{
		SigFoo f;

		util::sink<sig_func_t> sink{sig};
		CHECK(sig.size() == 0);
		CHECK(sig.empty());

		// No bindings, zero expected
		uint32_t cnt = 0;
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 0);

		// Free function bound
		cnt = 0;
		sink.bind<&SigFoo::on_event>(f);
		CHECK(sig.size() == 1);
		CHECK(!sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 3);

		// Unbind the function, zero expected
		cnt = 0;
		sink.unbind<&SigFoo::on_event>(f);
		CHECK(sig.size() == 0);
		CHECK(sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 0);

		// Bind again
		cnt = 0;
		sink.bind<&SigFoo::on_event>(f);
		CHECK(sig.size() == 1);
		CHECK(!sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 3);

		// Reset the sink object, zero expected
		cnt = 0;
		sink.reset();
		CHECK(sig.size() == 0);
		CHECK(sig.empty());
		sig.emit(e1, e1, cnt);
		sig.emit(e2, e2, cnt);
		sig.emit(e3, e3, cnt);
		CHECK(cnt == 0);
	}
}

//------------------------------------------------------------------------------
// Allocators and storages
//------------------------------------------------------------------------------

TEST_CASE("StackAllocator") {
	struct TFoo {
		int a;
		bool b;
	};

	mem::StackAllocator a;
	{
		auto* pPosN = a.alloc<PositionNonTrivial>(3);
		GAIA_FOR(3) {
			CHECK(pPosN[i].x == 1);
			CHECK(pPosN[i].y == 2);
			CHECK(pPosN[i].z == 3);
		}
	}
	a.reset();
	{
		auto* pInt = a.alloc<int>(1);
		*pInt = 10;
		a.free(pInt, 1);
		pInt = a.alloc<int>(1);
		CHECK(*pInt == 10);

		auto* pPos = a.alloc<Position>(10);
		GAIA_FOR(10) {
			pPos[i].x = (float)i;
			pPos[i].y = (float)i + 1.f;
			pPos[i].z = (float)i + 2.f;
		}
		a.free(pPos, 10);
		pPos = a.alloc<Position>(10);
		GAIA_FOR(10) {
			CHECK(pPos[i].x == (float)i);
			CHECK(pPos[i].y == (float)i + 1.f);
			CHECK(pPos[i].z == (float)i + 2.f);
		}

		auto* pPosN = a.alloc<PositionNonTrivial>(3);
		GAIA_FOR(3) {
			CHECK(pPosN[i].x == 1.f);
			CHECK(pPosN[i].y == 2.f);
			CHECK(pPosN[i].z == 3.f);
		}

		// Alloc and release some more objects
		auto* pFoo = a.alloc<TFoo>(1);
		auto* pInt5 = a.alloc<int>(5);
		a.free(pInt5, 5);
		a.free(pFoo, 1);

		// Make sure the previously stored positions are still intact
		GAIA_FOR(3) {
			CHECK(pPosN[i].x == 1);
			CHECK(pPosN[i].y == 2);
			CHECK(pPosN[i].z == 3);
		}
	}
}

struct SparseTestItem {
	uint32_t id;
	uint32_t data;
};
bool operator==(const SparseTestItem& a, const SparseTestItem& b) {
	return a.id == b.id && a.data == b.data;
}

struct PagedSoAItem {
	GAIA_LAYOUT(SoA);
	uint32_t id;
	uint32_t data;
};
bool operator==(const PagedSoAItem& a, const PagedSoAItem& b) {
	return a.id == b.id && a.data == b.data;
}

struct SparseTestItem_NonTrivial {
	uint32_t id;
	uint32_t data;

	SparseTestItem_NonTrivial(): id(0), data(0) {}
	SparseTestItem_NonTrivial(uint32_t xx, uint32_t yy): id(xx), data(yy) {}
};
bool operator==(const SparseTestItem_NonTrivial& a, const SparseTestItem_NonTrivial& b) {
	return a.id == b.id && a.data == b.data;
}

namespace gaia {
	namespace cnt {
		template <>
		struct to_sparse_id<SparseTestItem> {
			static sparse_id get(const SparseTestItem& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_sparse_id<SparseTestItem_NonTrivial> {
			static sparse_id get(const SparseTestItem_NonTrivial& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<SparseTestItem> {
			static page_storage_id get(const SparseTestItem& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<SparseTestItem_NonTrivial> {
			static page_storage_id get(const SparseTestItem_NonTrivial& item) noexcept {
				return item.id;
			}
		};
		template <>
		struct to_page_storage_id<PagedSoAItem> {
			static page_storage_id get(const PagedSoAItem& item) noexcept {
				return item.id;
			}
		};
	} // namespace cnt
} // namespace gaia

template <typename Container>
void sparse_storage_test(uint32_t N) {
	using cont_item = typename Container::value_type;

	constexpr uint32_t CONV = 100;
	auto to_sid = [&](uint32_t i) {
		return i * CONV;
	};
	auto new_item = [to_sid](uint32_t i) {
		return cont_item{to_sid(i), i};
	};

	GAIA_ASSERT(N > 2); // we need at least 2 items to complete this test
	Container arr;

	GAIA_FOR(N) {
		arr.add(new_item(i));
		CHECK(arr[to_sid(i)].data == i);
		CHECK(arr.back().data == i);
	}

	// Verify the values remain the same even after the internal buffer is reallocated
	GAIA_FOR(N) CHECK(arr[to_sid(i)].data == i);
	// Copy assignment
	{
		Container arrCopy = arr;
		GAIA_FOR(N) {
			const auto& item = arrCopy[to_sid(i)];
			CHECK(item.data == i);
		}
	}
	// Copy constructor
	{
		Container arrCopy(arr);
		GAIA_FOR(N) CHECK(arrCopy[to_sid(i)].data == i);
	}
	// Move assignment
	{
		Container arrCopy = GAIA_MOV(arr);
		GAIA_FOR(N) CHECK(arrCopy[to_sid(i)].data == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}
	// Move constructor
	{
		Container arrCopy(GAIA_MOV(arr));
		GAIA_FOR(N) CHECK(arrCopy[to_sid(i)].data == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}

	// Container comparison
	{
		Container arrEmpty;
		CHECK_FALSE(arrEmpty == arr);

		Container arr2(arr);
		CHECK(arr2 == arr);
	}

	uint32_t cnt = 0;
	for (auto val: arr) {
		CHECK(val.id == to_sid(cnt));
		CHECK(val.data == cnt);
		++cnt;
	}
	CHECK(cnt == N);
	CHECK(cnt == arr.size());

	CHECK(core::find(arr, cont_item{0U, 0U}) == arr.cbegin());
	CHECK(core::find(arr, cont_item{N, N}) == arr.cend());
	CHECK(core::has(arr, cont_item{0U, 0U}));
	CHECK_FALSE(core::has(arr, cont_item{N, N}));

	// ------------------

	arr.clear();
	CHECK(arr.empty());
	CHECK(arr.size() == 0);

	arr.add(new_item(11));
	arr.add(new_item(12));
	arr.add(new_item(13));
	arr.add(new_item(14));
	arr.add(new_item(15));

	CHECK_FALSE(arr.empty());
	CHECK(arr.size() == 5);

	arr.del(new_item(13));
	CHECK(arr.size() == 4);
	CHECK(arr[to_sid(11)].data == 11);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(15)].data == 15);

	arr.del(new_item(11));
	CHECK(arr.size() == 3);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(15)].data == 15);

	arr.del(new_item(15));
	CHECK(arr.size() == 2);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);

	arr.add(new_item(9));
	CHECK(arr.size() == 3);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);

	arr.add(new_item(9000));
	CHECK(arr.size() == 4);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(9000)].data == 9000);

	arr.add(new_item(9001));
	arr.add(new_item(9002));
	arr.add(new_item(9003));
	arr.add(new_item(9030));
	CHECK(arr.size() == 8);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(9000)].data == 9000);
	CHECK(arr[to_sid(9001)].data == 9001);
	CHECK(arr[to_sid(9002)].data == 9002);
	CHECK(arr[to_sid(9003)].data == 9003);
	CHECK(arr[to_sid(9030)].data == 9030);

	arr.del(new_item(9002));
	CHECK(arr.size() == 7);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(9000)].data == 9000);
	CHECK(arr[to_sid(9001)].data == 9001);
	CHECK(arr[to_sid(9003)].data == 9003);
	CHECK(arr[to_sid(9030)].data == 9030);

	{
		uint32_t indices[] = {14, 12, 9, 9000, 9001, 9030, 9003};
		cnt = 0;
		for (auto val: arr) {
			const auto id = indices[cnt];
			CHECK(val.id == to_sid(id));
			CHECK(val.data == id);
			++cnt;
		}
		CHECK(cnt == 7);
	}

	auto& ref = arr.set(to_sid(14));
	ref.data = 400;
	CHECK(arr.size() == 7);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 400);
	CHECK(arr[to_sid(9000)].data == 9000);
	CHECK(arr[to_sid(9001)].data == 9001);
	CHECK(arr[to_sid(9003)].data == 9003);
	CHECK(arr[to_sid(9030)].data == 9030);

	{
		uint32_t indices[] = {14, 12, 9, 9000, 9001, 9030, 9003};
		uint32_t values[] = {400, 12, 9, 9000, 9001, 9030, 9003};
		cnt = 0;
		for (auto val: arr) {
			CHECK(val.id == to_sid(indices[cnt]));
			CHECK(val.data == values[cnt]);
			++cnt;
		}
		CHECK(cnt == 7);
	}

	ref.data = 4000;
	CHECK(arr.size() == 7);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 4000);
	CHECK(arr[to_sid(9000)].data == 9000);
	CHECK(arr[to_sid(9001)].data == 9001);
	CHECK(arr[to_sid(9003)].data == 9003);
	CHECK(arr[to_sid(9030)].data == 9030);
}

template <typename Container>
void sparse_storage_test_tag(uint32_t N) {
	constexpr uint32_t CONV = 100;
	auto to_sid = [&](uint32_t i) {
		return i * CONV;
	};

	Container arr;

	GAIA_FOR(N) {
		arr.add(to_sid(i));
		CHECK(arr.has(to_sid(i)));
	}

	// Verify the values remain the same even after all the adds
	GAIA_FOR(N) CHECK(arr.has(to_sid(i)));

	// Copy assignment
	{
		Container arrCopy = arr;
		GAIA_FOR(N) CHECK(arrCopy.has(to_sid(i)));
	}
	// Copy constructor
	{
		Container arrCopy(arr);
		GAIA_FOR(N) CHECK(arrCopy.has(to_sid(i)));
	}
	// Move assignment
	{
		Container arrCopy = GAIA_MOV(arr);
		GAIA_FOR(N) CHECK(arrCopy.has(to_sid(i)));
		// move back
		arr = GAIA_MOV(arrCopy);
	}
	// Move constructor
	{
		Container arrCopy(GAIA_MOV(arr));
		GAIA_FOR(N) CHECK(arrCopy.has(to_sid(i)));
		// move back
		arr = GAIA_MOV(arrCopy);
	}

	// Container comparison
	{
		Container arrEmpty;
		CHECK_FALSE(arrEmpty == arr);

		Container arr2(arr);
		CHECK(arr2 == arr);
	}

	uint32_t cnt = 0;
	for (const auto& val: arr) {
		CHECK(val == to_sid(cnt));
		++cnt;
	}
	CHECK(cnt == N);
	CHECK(cnt == arr.size());

	// ------------------

	arr.clear();
	CHECK(arr.empty());
	CHECK(arr.size() == 0);

	arr.add(to_sid(11));
	arr.add(to_sid(12));
	arr.add(to_sid(13));
	arr.add(to_sid(14));
	arr.add(to_sid(15));

	CHECK_FALSE(arr.empty());
	CHECK(arr.size() == 5);

	arr.del(to_sid(13));
	CHECK(arr.size() == 4);
	CHECK(arr.has(to_sid(11)));
	CHECK(arr.has(to_sid(12)));
	CHECK_FALSE(arr.has(to_sid(13)));
	CHECK(arr.has(to_sid(14)));
	CHECK(arr.has(to_sid(15)));

	arr.del(to_sid(11));
	CHECK(arr.size() == 3);
	CHECK_FALSE(arr.has(to_sid(11)));
	CHECK(arr.has(to_sid(12)));
	CHECK(arr.has(to_sid(14)));
	CHECK(arr.has(to_sid(15)));

	arr.del(to_sid(15));
	CHECK(arr.size() == 2);
	CHECK(arr.has(to_sid(12)));
	CHECK(arr.has(to_sid(14)));
	CHECK_FALSE(arr.has(to_sid(15)));

	arr.add(to_sid(9));
	CHECK(arr.size() == 3);
	CHECK(arr.has(to_sid(9)));
	CHECK(arr.has(to_sid(12)));
	CHECK(arr.has(to_sid(14)));

	arr.add(to_sid(9001));
	arr.add(to_sid(9002));
	arr.add(to_sid(9003));
	arr.add(to_sid(9030));
	CHECK(arr.size() == 7);
	CHECK(arr.has(to_sid(9)));
	CHECK(arr.has(to_sid(12)));
	CHECK(arr.has(to_sid(14)));
	CHECK(arr.has(to_sid(9001)));
	CHECK(arr.has(to_sid(9002)));
	CHECK(arr.has(to_sid(9003)));
	CHECK(arr.has(to_sid(9030)));

	arr.del(to_sid(9002));
	CHECK(arr.size() == 6);
	CHECK(arr.has(to_sid(9)));
	CHECK(arr.has(to_sid(12)));
	CHECK(arr.has(to_sid(14)));
	CHECK(arr.has(to_sid(9001)));
	CHECK_FALSE(arr.has(to_sid(9002)));
	CHECK(arr.has(to_sid(9003)));
	CHECK(arr.has(to_sid(9030)));

	{
		uint32_t indices[] = {14, 12, 9, 9001, 9030, 9003};
		cnt = 0;
		for (auto val: arr) {
			const auto id = indices[cnt];
			CHECK(val == to_sid(id));
			++cnt;
		}
		CHECK(cnt == 6);
	}
}

TEST_CASE("Containers - sparse_storage") {
	constexpr uint32_t N = 100;
	constexpr uint32_t M = 10000;
	using TagT = cnt::sparse_storage<Empty>;
	using TrivialT = cnt::sparse_storage<SparseTestItem>;
	using NonTrivialT = cnt::sparse_storage<SparseTestItem_NonTrivial>;
	SUBCASE("trivial_types") {
		sparse_storage_test_tag<TagT>(N);
	}
	SUBCASE("trivial_types") {
		sparse_storage_test<TrivialT>(N);
		sparse_storage_test<TrivialT>(M);
	}
	SUBCASE("non_trivial_types") {
		sparse_storage_test<NonTrivialT>(N);
		sparse_storage_test<NonTrivialT>(M);
	}
}

template <typename Storage>
void sparse_storage_test_empty_iteration(Storage& arr) {
	CHECK(arr.begin() == arr.end());
	CHECK(arr.end() - arr.begin() == 0);
	CHECK(arr.begin() + 0 == arr.end());

	const auto& arrConst = arr;
	CHECK(arrConst.begin() == arrConst.end());
	CHECK(arrConst.cbegin() == arrConst.cend());
	CHECK(arrConst.end() - arrConst.begin() == 0);
	CHECK(arrConst.cend() - arrConst.cbegin() == 0);
	CHECK(arrConst.cbegin() + 0 == arrConst.cend());

	uint32_t count = 0;
	for ([[maybe_unused]] const auto& item: arr)
		++count;
	CHECK(count == 0);
}

TEST_CASE("Containers - sparse_storage empty iteration") {
	SUBCASE("payload storage") {
		cnt::sparse_storage<SparseTestItem> arr;
		sparse_storage_test_empty_iteration(arr);

		arr.add(SparseTestItem{1, 1});
		arr.clear();
		sparse_storage_test_empty_iteration(arr);
	}

	SUBCASE("tag storage") {
		cnt::sparse_storage<Empty> arr;
		sparse_storage_test_empty_iteration(arr);

		arr.add(1);
		arr.clear();
		sparse_storage_test_empty_iteration(arr);
	}
}

TEST_CASE("Containers - sparse_storage empty page reuse and cross-page delete remap") {
	SUBCASE("trivial payload") {
		cnt::sparse_storage<SparseTestItem> arr;

		arr.add(SparseTestItem{1, 11});
		arr.del(1);
		CHECK_FALSE(arr.has(1));

		// Reusing an id on a page that just became empty must not touch freed page storage.
		arr.add(SparseTestItem{1, 22});
		CHECK(arr.has(1));
		CHECK(arr[1].data == 22);

		arr.add(SparseTestItem{5000, 33});
		arr.del(1);
		CHECK(arr.has(5000));
		CHECK(arr[5000].data == 33);
	}

	SUBCASE("tag payload") {
		cnt::sparse_storage<Empty> arr;

		arr.add(1);
		arr.del(1);
		CHECK_FALSE(arr.has(1));

		arr.add(1);
		CHECK(arr.has(1));

		arr.add(5000);
		arr.del(1);
		CHECK(arr.has(5000));
	}
}

template <typename Container>
void paged_storage_test(uint32_t N) {
	using cont_item = typename Container::value_type;

	auto to_sid = [&](uint32_t i) {
		return i;
	};
	auto new_item = [&](uint32_t i) {
		return cont_item{to_sid(i), i};
	};

	GAIA_ASSERT(N > 2); // we need at least 2 items to complete this test
	Container arr;

	GAIA_FOR(N) {
		arr.add(new_item(i));
		CHECK(arr[to_sid(i)].data == i);
		CHECK(arr.back().data == i);
	}

	{
		auto first = arr.begin();
		auto second = first;
		++second;
		CHECK(first != second);
		CHECK_FALSE(first == second);

		auto last = arr.rbegin();
		auto beforeLast = last;
		++beforeLast;
		CHECK(last != beforeLast);
		CHECK_FALSE(last == beforeLast);

		const auto& constArr = arr;
		auto constFirst = constArr.begin();
		auto constSecond = constFirst;
		++constSecond;
		CHECK(constFirst != constSecond);
		CHECK_FALSE(constFirst == constSecond);

		auto constLast = constArr.rbegin();
		auto constBeforeLast = constLast;
		++constBeforeLast;
		CHECK(constLast != constBeforeLast);
		CHECK_FALSE(constLast == constBeforeLast);
	}

	// Verify the values remain the same even after the internal buffer is reallocated
	GAIA_FOR(N) CHECK(arr[to_sid(i)].data == i);
	// Copy assignment
	{
		Container arrCopy = arr;
		GAIA_FOR(N) {
			const auto& item = arrCopy[to_sid(i)];
			CHECK(item.data == i);
		}
	}
	// Copy constructor
	{
		Container arrCopy(arr);
		GAIA_FOR(N) CHECK(arrCopy[to_sid(i)].data == i);
	}
	// Move assignment
	{
		Container arrCopy = GAIA_MOV(arr);
		GAIA_FOR(N) CHECK(arrCopy[to_sid(i)].data == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}
	// Move constructor
	{
		Container arrCopy(GAIA_MOV(arr));
		GAIA_FOR(N) CHECK(arrCopy[to_sid(i)].data == i);
		// move back
		arr = GAIA_MOV(arrCopy);
	}

	// Container comparison
	{
		Container arrEmpty;
		CHECK_FALSE(arrEmpty == arr);

		Container arr2(arr);
		CHECK(arr2 == arr);
	}

	uint32_t cnt = 0;
	for (auto val: arr) {
		CHECK(val.id == to_sid(cnt));
		CHECK(val.data == cnt);
		++cnt;
	}
	CHECK(cnt == N);
	CHECK(cnt == arr.size());

	CHECK(core::find(arr, cont_item{0U, 0U}) == arr.cbegin());
	CHECK(core::find(arr, cont_item{N, N}) == arr.cend());
	CHECK(core::has(arr, cont_item{0U, 0U}));
	CHECK_FALSE(core::has(arr, cont_item{N, N}));

	// ------------------

	arr.clear();
	CHECK(arr.empty());
	CHECK(arr.size() == 0);

	arr.add(new_item(11));
	arr.add(new_item(12));
	arr.add(new_item(13));
	arr.add(new_item(14));
	arr.add(new_item(15));

	CHECK_FALSE(arr.empty());
	CHECK(arr.size() == 5);

	arr.del(new_item(13));
	CHECK(arr.size() == 4);
	CHECK(arr[to_sid(11)].data == 11);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(15)].data == 15);

	arr.del(new_item(11));
	CHECK(arr.size() == 3);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(15)].data == 15);

	arr.del(new_item(15));
	CHECK(arr.size() == 2);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);

	arr.add(new_item(9));
	CHECK(arr.size() == 3);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);

	arr.add(new_item(4000));
	CHECK(arr.size() == 4);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(4000)].data == 4000);

	arr.add(new_item(4001));
	arr.add(new_item(4002));
	arr.add(new_item(4003));
	arr.add(new_item(4030));
	CHECK(arr.size() == 8);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(4000)].data == 4000);
	CHECK(arr[to_sid(4001)].data == 4001);
	CHECK(arr[to_sid(4002)].data == 4002);
	CHECK(arr[to_sid(4003)].data == 4003);
	CHECK(arr[to_sid(4030)].data == 4030);

	arr.del(new_item(4002));
	CHECK(arr.size() == 7);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 14);
	CHECK(arr[to_sid(4000)].data == 4000);
	CHECK(arr[to_sid(4001)].data == 4001);
	CHECK(arr[to_sid(4003)].data == 4003);
	CHECK(arr[to_sid(4030)].data == 4030);

	{
		uint32_t indices[] = {9, 12, 14, 4000, 4001, 4003, 4030};
		cnt = 0;
		for (auto val: arr) {
			const auto id = indices[cnt];
			CHECK(val.id == to_sid(id));
			CHECK(val.data == id);
			++cnt;
		}
		CHECK(cnt == 7);
	}

	auto& ref = arr.set(to_sid(14));
	ref.data = 400;
	CHECK(arr.size() == 7);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 400);
	CHECK(arr[to_sid(4000)].data == 4000);
	CHECK(arr[to_sid(4001)].data == 4001);
	CHECK(arr[to_sid(4003)].data == 4003);
	CHECK(arr[to_sid(4030)].data == 4030);

	{
		uint32_t indices[] = {9, 12, 14, 4000, 4001, 4003, 4030};
		uint32_t values[] = {9, 12, 400, 4000, 4001, 4003, 4030};
		cnt = 0;
		for (auto val: arr) {
			CHECK(val.id == to_sid(indices[cnt]));
			CHECK(val.data == values[cnt]);
			++cnt;
		}
		CHECK(cnt == 7);
	}

	ref.data = 200;
	CHECK(arr.size() == 7);
	CHECK(arr[to_sid(9)].data == 9);
	CHECK(arr[to_sid(12)].data == 12);
	CHECK(arr[to_sid(14)].data == 200);
	CHECK(arr[to_sid(4000)].data == 4000);
	CHECK(arr[to_sid(4001)].data == 4001);
	CHECK(arr[to_sid(4003)].data == 4003);
	CHECK(arr[to_sid(4030)].data == 4030);
}

TEST_CASE("Containers - paged storage") {
	constexpr uint32_t N = 100;
	constexpr uint32_t M = 10000;
	using TrivialT = cnt::page_storage<SparseTestItem>;
	using NonTrivialT = cnt::page_storage<SparseTestItem_NonTrivial>;
	SUBCASE("trivial_types") {
		paged_storage_test<TrivialT>(N);
		paged_storage_test<TrivialT>(M);
	}
	SUBCASE("non_trivial_types") {
		paged_storage_test<NonTrivialT>(N);
		paged_storage_test<NonTrivialT>(M);
	}

	// Only for coverage.
	// Hide logging so it does not spam the results of unit testing.
	const auto logLevelBackup = util::g_logLevelMask;
	util::g_logLevelMask = 0;
	TrivialT::Allocator::get().flush();
	TrivialT::Allocator::get().diag();
	NonTrivialT::Allocator::get().flush();
	NonTrivialT::Allocator::get().diag();
	util::g_logLevelMask = logLevelBackup;
}

TEST_CASE("Containers - paged storage skips empty pages") {
	using Storage = cnt::page_storage<SparseTestItem>;
	constexpr uint32_t FirstId = 1;
	constexpr uint32_t LastId = Storage::PageCapacity * 2 + 7;

	Storage arr;
	arr.add(SparseTestItem{FirstId, 11});
	arr.add(SparseTestItem{LastId, 22});

	auto verify = [](auto& storage) {
		const uint32_t forwardIds[] = {FirstId, LastId};
		auto it = storage.begin();
		const auto itEnd = storage.end();
		GAIA_FOR(2) {
			CHECK(it != itEnd);
			CHECK(it->id == forwardIds[i]);
			++it;
		}
		CHECK(it == itEnd);

		const uint32_t reverseIds[] = {LastId, FirstId};
		auto reverseIt = storage.rbegin();
		const auto reverseItEnd = storage.rend();
		GAIA_FOR(2) {
			CHECK(reverseIt != reverseItEnd);
			CHECK(reverseIt->id == reverseIds[i]);
			++reverseIt;
		}
		CHECK(reverseIt == reverseItEnd);
	};

	verify(arr);
	const auto& constArr = arr;
	verify(constArr);
}

TEST_CASE("Containers - paged storage SoA iteration") {
	using Storage = cnt::page_storage<PagedSoAItem>;
	static_assert(std::is_same_v<typename Storage::iterator, typename Storage::iterator_soa>);
	static_assert(std::is_same_v<typename Storage::iterator_reverse, typename Storage::iterator_soa_reverse>);
	static_assert(std::is_same_v<typename Storage::const_iterator, typename Storage::const_iterator_soa>);
	static_assert(std::is_same_v<typename Storage::const_iterator_reverse, typename Storage::const_iterator_soa_reverse>);

	constexpr uint32_t FirstId = 2;
	constexpr uint32_t LastId = Storage::PageCapacity * 2 + 9;
	const PagedSoAItem first{FirstId, 12};
	const PagedSoAItem last{LastId, 29};

	Storage arr;
	arr.add(first);
	arr.add(last);
	CHECK(arr.size() == 2);
	CHECK(arr[FirstId] == first);
	CHECK(arr[LastId] == last);
	CHECK(arr.front() == first);
	CHECK(arr.back() == last);

	auto verify = [&](auto& storage) {
		const PagedSoAItem forwardItems[] = {first, last};
		auto it = storage.begin();
		const auto itEnd = storage.end();
		GAIA_FOR(2) {
			CHECK(it != itEnd);
			CHECK(*it == forwardItems[i]);
			++it;
		}
		CHECK(it == itEnd);

		const PagedSoAItem reverseItems[] = {last, first};
		auto reverseIt = storage.rbegin();
		const auto reverseItEnd = storage.rend();
		GAIA_FOR(2) {
			CHECK(reverseIt != reverseItEnd);
			CHECK(*reverseIt == reverseItems[i]);
			++reverseIt;
		}
		CHECK(reverseIt == reverseItEnd);
	};

	verify(arr);
	const auto& constArr = arr;
	verify(constArr);
	CHECK(constArr.front() == first);
	CHECK(constArr.back() == last);
}

namespace {
	//! Number of ids page_table_growth_id() produces.
	constexpr uint32_t PageTableGrowthIdCnt = 68;

	//! Returns an id that drives a paged container's page table through every growth path.
	//! The first 64 ids each open the next page, so the table repeatedly outgrows its capacity and also
	//! grows inside the spare capacity left by earlier relocations. The next id jumps far past the capacity.
	//! The one after it relocates the table again, the next one grows it inside the new spare capacity while
	//! skipping pages, and the last one lands in a gap without growing it.
	//! \param pageCapacity Number of items per page.
	//! \param i Index of the id, smaller than PageTableGrowthIdCnt.
	//! \return Id of the i-th item.
	uint32_t page_table_growth_id(uint32_t pageCapacity, uint32_t i) {
		if (i < 64)
			return (i * pageCapacity) + (i % 7);
		if (i == 64)
			return (1000 * pageCapacity) + 3;
		if (i == 65)
			return (1001 * pageCapacity) + 5;
		if (i == 66)
			return (1400 * pageCapacity) + 2;
		return (500 * pageCapacity) + 1;
	}

	//! Returns an id on a page page_table_growth_id() never touches, or past the last one.
	//! \param pageCapacity Number of items per page.
	//! \param i Index of the id, smaller than 4.
	//! \return Id of the i-th unused page.
	uint32_t page_table_growth_gap_id(uint32_t pageCapacity, uint32_t i) {
		const uint32_t pages[] = {300, 1200, 1450, 2000};
		return pages[i] * pageCapacity;
	}
} // namespace

template <typename Container>
void paged_page_table_growth_test(uint32_t pageCapacity) {
	using Item = typename Container::value_type;

	Container arr;
	GAIA_FOR(PageTableGrowthIdCnt) {
		arr.add(Item{page_table_growth_id(pageCapacity, i), i});

		// Items added earlier must survive whatever growth this add caused
		for (uint32_t j = 0; j <= i; ++j) {
			const auto id = page_table_growth_id(pageCapacity, j);
			CHECK(arr.has(id));
			CHECK(arr[id].data == j);
		}
	}
	CHECK(arr.size() == PageTableGrowthIdCnt);
	GAIA_FOR(4) CHECK_FALSE(arr.has(page_table_growth_gap_id(pageCapacity, i)));

	uint32_t cnt = 0;
	for (const auto& item: arr) {
		CHECK(arr[item.id].data == item.data);
		++cnt;
	}
	CHECK(cnt == PageTableGrowthIdCnt);

	const Container arrCopy(arr);
	GAIA_FOR(PageTableGrowthIdCnt) CHECK(arrCopy[page_table_growth_id(pageCapacity, i)].data == i);

	const auto farId = page_table_growth_id(pageCapacity, 66);
	arr.del(farId);
	CHECK_FALSE(arr.has(farId));
	arr.add(Item{farId, 1234});
	CHECK(arr[farId].data == 1234);
	CHECK(arr.size() == PageTableGrowthIdCnt);
}

template <typename Container>
void sparse_tag_page_table_growth_test(uint32_t pageCapacity) {
	Container arr;
	GAIA_FOR(PageTableGrowthIdCnt) {
		arr.add(page_table_growth_id(pageCapacity, i));

		// Ids added earlier must survive whatever growth this add caused
		for (uint32_t j = 0; j <= i; ++j)
			CHECK(arr.has(page_table_growth_id(pageCapacity, j)));
	}
	CHECK(arr.size() == PageTableGrowthIdCnt);
	GAIA_FOR(4) CHECK_FALSE(arr.has(page_table_growth_gap_id(pageCapacity, i)));

	const Container arrCopy(arr);
	GAIA_FOR(PageTableGrowthIdCnt) CHECK(arrCopy.has(page_table_growth_id(pageCapacity, i)));

	const auto farId = page_table_growth_id(pageCapacity, 66);
	arr.del(farId);
	CHECK_FALSE(arr.has(farId));
	arr.add(farId);
	CHECK(arr.has(farId));
	CHECK(arr.size() == PageTableGrowthIdCnt);
}

TEST_CASE("Containers - page tables keep pages across growth") {
	// sparse_storage uses its default page capacity
	constexpr uint32_t SparsePageCapacity = 4096;

	SUBCASE("sparse_storage trivial payload") {
		paged_page_table_growth_test<cnt::sparse_storage<SparseTestItem>>(SparsePageCapacity);
	}
	SUBCASE("sparse_storage non-trivial payload") {
		paged_page_table_growth_test<cnt::sparse_storage<SparseTestItem_NonTrivial>>(SparsePageCapacity);
	}
	SUBCASE("sparse_storage tag") {
		sparse_tag_page_table_growth_test<cnt::sparse_storage<Empty>>(SparsePageCapacity);
	}
	SUBCASE("page_storage trivial payload") {
		using Storage = cnt::page_storage<SparseTestItem>;
		paged_page_table_growth_test<Storage>(Storage::PageCapacity);
	}
	SUBCASE("page_storage non-trivial payload") {
		using Storage = cnt::page_storage<SparseTestItem_NonTrivial>;
		paged_page_table_growth_test<Storage>(Storage::PageCapacity);
	}
	SUBCASE("archetype match stamps") {
		using Stamps = ecs::ArchetypeMatchStamps;
		Stamps stamps;
		GAIA_FOR(PageTableGrowthIdCnt) {
			stamps.set(page_table_growth_id(Stamps::PageSize, i), i + 1);

			// Stamps set earlier must survive whatever growth this set caused
			for (uint32_t j = 0; j <= i; ++j) {
				const auto sid = page_table_growth_id(Stamps::PageSize, j);
				CHECK(stamps.has(sid));
				CHECK(stamps.get(sid) == j + 1);
			}
		}
		// Pages exposed by growth but never set must read as missing, not as garbage
		GAIA_FOR(4) CHECK_FALSE(stamps.has(page_table_growth_gap_id(Stamps::PageSize, i)));

		// Clearing keeps the pages and only zeroes their stamps
		stamps.clear();
		GAIA_FOR(PageTableGrowthIdCnt) {
			const auto sid = page_table_growth_id(Stamps::PageSize, i);
			CHECK(stamps.has(sid));
			CHECK(stamps.get(sid) == 0);
		}

		const auto farSid = page_table_growth_id(Stamps::PageSize, 66);
		Stamps moved(GAIA_MOV(stamps));
		CHECK(moved.has(farSid));
		CHECK_FALSE(stamps.has(farSid));
	}
}

TEST_CASE("Containers - alignment check") {
	using TArrInter = cnt::sarr<ecs::QueryTerm, 3>;
	struct TFoo {
		uint8_t b;
		TArrInter arr;

		bool operator==(const TFoo& other) const {
			return b == other.b && arr == other.arr;
		}
	};
	using TArr = cnt::sarr_ext<TFoo, 100>;
	TArr arr;
	arr.resize(2);

	// Make sure alignment is right
	{
		using TPolicy = mem::data_view_policy_aos<ecs::QueryTerm>;
		constexpr auto TPolicyAlign = TPolicy::Alignment;
		const auto addr = (uintptr_t)arr.data();
		CHECK(addr % TPolicyAlign == 0);
	}

	{
		auto& a = arr[0];
		a.b = 16;
		a.arr = {
				{ecs::Entity(1, 2), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(2, 30), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(3, 400), {}, {}, {}, 0, {}, nullptr, {}}};
	}
	{
		auto& a = arr[1];
		a.b = 214;
		a.arr = {
				{ecs::Entity(10, 2), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(20, 90), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(30, 421), {}, {}, {}, 0, {}, nullptr, {}}};
	}
	{
		auto& a = arr[0];
		CHECK(a.b == 16);
		CHECK(a.arr[0].id == ecs::Entity(1, 2));
		CHECK(a.arr[1].id == ecs::Entity(2, 30));
		CHECK(a.arr[2].id == ecs::Entity(3, 400));

		TArrInter test = {
				{ecs::Entity(1, 2), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(2, 30), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(3, 400), {}, {}, {}, 0, {}, nullptr, {}}};
		CHECK(test == a.arr);
	}
	{
		auto& a = arr[1];
		CHECK(a.b == 214);
		CHECK(a.arr[0].id == ecs::Entity(10, 2));
		CHECK(a.arr[1].id == ecs::Entity(20, 90));
		CHECK(a.arr[2].id == ecs::Entity(30, 421));

		TArrInter test = {
				{ecs::Entity(10, 2), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(20, 90), {}, {}, {}, 0, {}, nullptr, {}},
				{ecs::Entity(30, 421), {}, {}, {}, 0, {}, nullptr, {}}};
		CHECK(test == a.arr);
	}
}

TEST_CASE("Data layout - erased SoA field addressing matches typed policy") {
	constexpr uint32_t Capacity = 7;
	constexpr uint32_t Row = 3;
	using Policy = mem::auto_view_policy<DummySoA>;
	constexpr uint32_t Bytes = Policy::get_min_byte_size(0, Capacity);
	mem::raw_data_holder<DummySoA, Bytes> storage{};
	std::span<uint8_t> data{storage.data, Capacity};
	const uint8_t fieldSizes[] = {
			(uint8_t)sizeof(float), (uint8_t)sizeof(float), (uint8_t)sizeof(bool), (uint8_t)sizeof(float)};
	const std::span<const uint8_t> sizes{fieldSizes};

	auto x = Policy::set<0>(data);
	auto y = Policy::set<1>(data);
	auto b = Policy::set<2>(data);
	auto w = Policy::set<3>(data);
	CHECK(
			mem::data_view_policy_soa_erased::set(storage.data, Policy::Alignment, sizes, 0, Row, Capacity) ==
			(uint8_t*)&x[Row]);
	CHECK(
			mem::data_view_policy_soa_erased::set(storage.data, Policy::Alignment, sizes, 1, Row, Capacity) ==
			(uint8_t*)&y[Row]);
	CHECK(
			mem::data_view_policy_soa_erased::set(storage.data, Policy::Alignment, sizes, 2, Row, Capacity) ==
			(uint8_t*)&b[Row]);
	CHECK(
			mem::data_view_policy_soa_erased::set(storage.data, Policy::Alignment, sizes, 3, Row, Capacity) ==
			(uint8_t*)&w[Row]);

	const auto* pStorage = (const uint8_t*)storage.data;
	CHECK(
			mem::data_view_policy_soa_erased::get(pStorage, Policy::Alignment, sizes, 0, Row, Capacity) ==
			(const uint8_t*)&x[Row]);
	CHECK(
			mem::data_view_policy_soa_erased::get(pStorage, Policy::Alignment, sizes, 1, Row, Capacity) ==
			(const uint8_t*)&y[Row]);
	CHECK(
			mem::data_view_policy_soa_erased::get(pStorage, Policy::Alignment, sizes, 2, Row, Capacity) ==
			(const uint8_t*)&b[Row]);
	CHECK(
			mem::data_view_policy_soa_erased::get(pStorage, Policy::Alignment, sizes, 3, Row, Capacity) ==
			(const uint8_t*)&w[Row]);
}

namespace {
	struct NonDefaultSoAField {
		int v;
		NonDefaultSoAField() = delete;
		constexpr explicit NonDefaultSoAField(int x): v(x) {}
	};
	struct NonDefaultSoA {
		GAIA_LAYOUT(SoA);
		NonDefaultSoAField a;
		float b;
		uint8_t c;
	};
	struct MixedWidthSoA {
		GAIA_LAYOUT(SoA);
		uint64_t a;
		float b;
		uint16_t c;
		uint8_t d;

		friend bool operator==(const MixedWidthSoA& lhs, const MixedWidthSoA& rhs) {
			return lhs.a == rhs.a && lhs.b == rhs.b && lhs.c == rhs.c && lhs.d == rhs.d;
		}
	};
} // namespace

TEST_CASE("Data layout - SoA policy works without default-constructing values") {
	static_assert(!std::is_default_constructible_v<NonDefaultSoA>);

	constexpr uint32_t Capacity = 8;
	using Policy = mem::auto_view_policy<NonDefaultSoA>;
	constexpr uint32_t Bytes = Policy::get_min_byte_size(0, Capacity);
	mem::raw_data_holder<NonDefaultSoA, Bytes> storage{};
	std::span<uint8_t> span{storage.data, Capacity};
	std::span<const uint8_t> cspan{storage.data, Capacity};

	Policy::mem_add_block(storage.data, Capacity, 0);
	Policy::mem_push_block(storage.data, Capacity, 0, 2);
	Policy::set(span, 0) = NonDefaultSoA{NonDefaultSoAField{11}, 2.5f, 7};
	Policy::set(span, 1) = NonDefaultSoA{NonDefaultSoAField{22}, -3.25f, 9};

	const NonDefaultSoA v0 = Policy::get(cspan, 0);
	const NonDefaultSoA v1 = Policy::set(span, 1);
	CHECK(v0.a.v == 11);
	CHECK(v0.b == 2.5f);
	CHECK(v0.c == 7);
	CHECK(v1.a.v == 22);
	CHECK(v1.b == -3.25f);
	CHECK(v1.c == 9);

	Policy::mem_pop_block(storage.data, Capacity, 2, 1);
	Policy::mem_del_block(storage.data, Capacity, 1);
}

TEST_CASE("Data layout - SoA bulk copy and overlapping shifts preserve mixed-width fields") {
	const auto makeVal = [](uint32_t k) {
		return MixedWidthSoA{
				0x100000000ULL * (uint64_t)(k + 1) + k, (float)k * 1.25f, (uint16_t)(k * 37U + 5U), (uint8_t)(k * 13U + 1U)};
	};

	// Copy between buffers with different capacities across small (<= 32) and bulk (> 32) ranges.
	cnt::darr_soa<MixedWidthSoA> src;
	src.reserve(73);
	GAIA_FOR(64) src.push_back(makeVal(i));

	cnt::darr_soa<MixedWidthSoA> dst;
	dst.reserve(101);
	dst.resize(64);
	mem::copy_elements<MixedWidthSoA, true>(
			(uint8_t*)dst.data(), (const uint8_t*)src.data(), 1, 0, dst.capacity(), src.capacity());
	mem::copy_elements<MixedWidthSoA, true>(
			(uint8_t*)dst.data(), (const uint8_t*)src.data(), 7, 1, dst.capacity(), src.capacity());
	mem::copy_elements<MixedWidthSoA, true>(
			(uint8_t*)dst.data(), (const uint8_t*)src.data(), 64, 7, dst.capacity(), src.capacity());
	GAIA_FOR(64) CHECK(dst[i] == makeVal(i));

	// Overlapping shift right by 1: small (cnt == 1 near end) and bulk (cnt > 32 near start).
	dst.insert(dst.end() - 1, makeVal(100));
	CHECK(dst.size() == 65);
	CHECK(dst[63] == makeVal(100));
	CHECK(dst[64] == makeVal(63));

	dst.insert(dst.begin() + 2, makeVal(101));
	CHECK(dst.size() == 66);
	CHECK(dst[0] == makeVal(0));
	CHECK(dst[1] == makeVal(1));
	CHECK(dst[2] == makeVal(101));
	CHECK(dst[3] == makeVal(2));
	CHECK(dst[64] == makeVal(100));
	CHECK(dst[65] == makeVal(63));

	// Overlapping shift left by 1 (small cnt == 1 near end) and by range (bulk cnt > 32 near start).
	dst.erase(dst.end() - 2);
	CHECK(dst.size() == 65);
	CHECK(dst[64] == makeVal(63));

	dst.erase(dst.begin() + 2, dst.begin() + 5);
	CHECK(dst.size() == 62);
	CHECK(dst[0] == makeVal(0));
	CHECK(dst[1] == makeVal(1));
	CHECK(dst[2] == makeVal(4));
	CHECK(dst[61] == makeVal(63));
}

TEST_CASE("Containers - sringbuffer") {
	{
		auto makeWrapped = [](cnt::sringbuffer<uint32_t, 5>& arr) {
			arr = {0, 1, 2, 3, 4};
			uint32_t val{};
			arr.pop_front(val);
			arr.pop_front(val);
			arr.pop_front(val);
			arr.push_back(5);
		};
		auto checkWrapped = [](const cnt::sringbuffer<uint32_t, 5>& arr) {
			CHECK(arr.size() == 3);
			auto it = arr.cbegin();
			CHECK(*it++ == 3);
			CHECK(*it++ == 4);
			CHECK(*it++ == 5);
			CHECK(it == arr.cend());
		};

		cnt::sringbuffer<uint32_t, 5> copySource;
		makeWrapped(copySource);
		cnt::sringbuffer<uint32_t, 5> copyConstructed(copySource);
		checkWrapped(copyConstructed);

		cnt::sringbuffer<uint32_t, 5> copyAssigned;
		copyAssigned = copySource;
		checkWrapped(copyAssigned);

		cnt::sringbuffer<uint32_t, 5> moveConstructSource;
		makeWrapped(moveConstructSource);
		cnt::sringbuffer<uint32_t, 5> moveConstructed(GAIA_MOV(moveConstructSource));
		checkWrapped(moveConstructed);
		CHECK(moveConstructSource.empty());

		cnt::sringbuffer<uint32_t, 5> moveAssignSource;
		makeWrapped(moveAssignSource);
		cnt::sringbuffer<uint32_t, 5> moveAssigned;
		moveAssigned = GAIA_MOV(moveAssignSource);
		checkWrapped(moveAssigned);
		CHECK(moveAssignSource.empty());
	}

	{
		cnt::sringbuffer<uint32_t, 5> emptyA;
		cnt::sringbuffer<uint32_t, 5> emptyB;
		CHECK(emptyA == emptyB);
		CHECK_FALSE(emptyA != emptyB);

		cnt::sringbuffer<uint32_t, 5> wrapped = {0, 1, 2, 3, 4};
		uint32_t val{};
		wrapped.pop_front(val);
		wrapped.pop_front(val);
		wrapped.push_back(5);
		wrapped.push_back(6);

		cnt::sringbuffer<uint32_t, 5> contiguous = {2, 3, 4, 5, 6};
		CHECK(wrapped == contiguous);
		CHECK_FALSE(wrapped != contiguous);

		cnt::sringbuffer<uint32_t, 5> differentValue = {2, 3, 4, 5, 7};
		CHECK_FALSE(wrapped == differentValue);
		CHECK(wrapped != differentValue);

		contiguous.pop_back(val);
		CHECK_FALSE(wrapped == contiguous);
		CHECK(wrapped != contiguous);
	}

	{
		cnt::sringbuffer<uint32_t, 5> arr = {0, 1, 2, 3, 4};
		uint32_t copied{};
		arr.pop_back(copied);
		CHECK(copied == 4);
		CHECK(arr.size() == 4);

		uint32_t moved{};
		arr.pop_back(GAIA_MOV(moved));
		CHECK(moved == 3);
		CHECK(arr.size() == 3);
		CHECK(arr.back() == 2);
	}

	{
		cnt::sarray<uint32_t, 5> comparearr = {0, 1, 2, 3, 4};
		cnt::sringbuffer<uint32_t, 5> arr = {0, 1, 2, 3, 4};
		uint32_t val{};

		// Iteration
		{
			uint32_t i = 0;
			for (auto curr: arr) {
				const auto expected = comparearr[i++];
				CHECK(curr == expected);
			}
			CHECK(i == 5);
		}

		CHECK_FALSE(arr.empty());
		CHECK(arr.front() == 0);
		CHECK(arr.back() == 4);

		arr.pop_front(val);
		CHECK(val == 0);
		CHECK_FALSE(arr.empty());
		CHECK(arr.front() == 1);
		CHECK(arr.back() == 4);

		arr.pop_front(val);
		CHECK(val == 1);
		CHECK_FALSE(arr.empty());
		CHECK(arr.front() == 2);
		CHECK(arr.back() == 4);

		arr.pop_front(val);
		CHECK(val == 2);
		CHECK_FALSE(arr.empty());
		CHECK(arr.front() == 3);
		CHECK(arr.back() == 4);

		arr.pop_back(val);
		CHECK(val == 4);
		CHECK_FALSE(arr.empty());
		CHECK(arr.front() == 3);
		CHECK(arr.back() == 3);

		arr.pop_back(val);
		CHECK(val == 3);
		CHECK(arr.empty());
	}

	{
		cnt::sringbuffer<uint32_t, 5> arr;
		uint32_t val{};

		CHECK(arr.empty());

		// Iteration
		{
			uint32_t i = 0;
			for ([[maybe_unused]] auto curr: arr) {
				++i;
			}
			CHECK(i == 0);
		}

		{
			arr.push_back(0);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 0);
			CHECK(arr.back() == 0);

			arr.push_back(1);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 0);
			CHECK(arr.back() == 1);

			arr.push_back(2);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 0);
			CHECK(arr.back() == 2);

			arr.push_back(3);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 0);
			CHECK(arr.back() == 3);

			arr.push_back(4);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 0);
			CHECK(arr.back() == 4);
		}
		{
			arr.pop_front(val);
			CHECK(val == 0);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 1);
			CHECK(arr.back() == 4);

			arr.pop_front(val);
			CHECK(val == 1);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 2);
			CHECK(arr.back() == 4);

			arr.pop_front(val);
			CHECK(val == 2);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 3);
			CHECK(arr.back() == 4);

			arr.pop_back(val);
			CHECK(val == 4);
			CHECK_FALSE(arr.empty());
			CHECK(arr.front() == 3);
			CHECK(arr.back() == 3);

			arr.pop_back(val);
			CHECK(val == 3);
			CHECK(arr.empty());
		}
	}

	{
		cnt::sringbuffer<uint32_t, 5> arr = {0, 1, 2, 3, 4};
		uint32_t val{};
		arr.pop_front(val);
		arr.pop_front(val);
		arr.push_back(5);
		arr.push_back(6);

		auto first = arr.begin();
		auto last = arr.end();
		CHECK(*(first[0]) == 2);
		CHECK(*(first[2]) == 4);
		CHECK(*(first + 3) == 5);
		CHECK(*(last - 1) == 6);
		CHECK(last - first == 5);
		CHECK(first - last == -5);

		const auto& constArr = arr;
		CHECK(core::find(arr, 5U) == constArr.cbegin() + 3);
		CHECK(*(constArr.cbegin()[4]) == 6);
		CHECK(constArr.cend() - constArr.cbegin() == 5);
	}
}

TEST_CASE("Containers - ilist") {
	struct EntityContainer: cnt::ilist_item {
		int value = 0;

		EntityContainer() = default;
		EntityContainer(uint32_t index, uint32_t generation): cnt::ilist_item(index, generation) {}

		GAIA_NODISCARD static EntityContainer create(uint32_t index, uint32_t generation, void*) {
			return EntityContainer(index, generation);
		}

		GAIA_NODISCARD static ecs::Entity handle(const EntityContainer& item) {
			return ecs::Entity(item.idx, item.data.gen);
		}
	};
	SUBCASE("0 -> 1 -> 2") {
		cnt::ilist<EntityContainer, ecs::Entity> il;
		ecs::Entity handles[3];

		handles[0] = il.alloc();
		il[handles[0].id()].value = 100;
		CHECK(handles[0].id() == 0);
		CHECK(il[0].idx == 0);
		CHECK(handles[0].gen() == il[0].data.gen);
		CHECK(il[0].data.gen == 0);
		handles[1] = il.alloc();
		il[handles[1].id()].value = 200;
		CHECK(handles[1].id() == 1);
		CHECK(il[1].idx == 1);
		CHECK(handles[1].gen() == il[1].data.gen);
		CHECK(il[1].data.gen == 0);
		handles[2] = il.alloc();
		il[handles[2].id()].value = 300;
		CHECK(handles[2].id() == 2);
		CHECK(il[2].idx == 2);
		CHECK(handles[2].gen() == il[2].data.gen);
		CHECK(il[2].data.gen == 0);

		il.free(handles[2]);
		CHECK(il[2].idx == ecs::Entity::IdMask);
		CHECK(il[2].data.gen == 1);
		il.free(handles[1]);
		CHECK(il[1].idx == 2);
		CHECK(il[1].data.gen == 1);
		il.free(handles[0]);
		CHECK(il[0].idx == 1);
		CHECK(il[0].data.gen == 1);

		handles[0] = il.alloc();
		CHECK(handles[0].id() == 0);
		CHECK(il[0].value == 100);
		CHECK(il[0].idx == handles[0].id());
		CHECK(handles[0].gen() == il[0].data.gen);
		CHECK(il[0].data.gen == 1);
		handles[1] = il.alloc();
		CHECK(handles[1].id() == 1);
		CHECK(il[1].value == 200);
		CHECK(il[1].idx == handles[1].id());
		CHECK(handles[1].gen() == il[1].data.gen);
		CHECK(il[1].data.gen == 1);
		handles[2] = il.alloc();
		CHECK(handles[2].id() == 2);
		CHECK(il[2].value == 300);
		CHECK(il[2].idx == handles[2].id());
		CHECK(handles[2].gen() == il[2].data.gen);
		CHECK(il[2].data.gen == 1);
	}
	SUBCASE("2 -> 1 -> 0") {
		cnt::ilist<EntityContainer, ecs::Entity> il;
		ecs::Entity handles[3];

		handles[0] = il.alloc();
		il[handles[0].id()].value = 100;
		CHECK(handles[0].id() == 0);
		CHECK(il[0].idx == 0);
		CHECK(handles[0].gen() == il[0].data.gen);
		CHECK(il[0].data.gen == 0);
		handles[1] = il.alloc();
		il[handles[1].id()].value = 200;
		CHECK(handles[1].id() == 1);
		CHECK(il[1].idx == 1);
		CHECK(handles[1].gen() == il[1].data.gen);
		CHECK(il[1].data.gen == 0);
		handles[2] = il.alloc();
		il[handles[2].id()].value = 300;
		CHECK(handles[2].id() == 2);
		CHECK(il[2].idx == 2);
		CHECK(handles[2].gen() == il[2].data.gen);
		CHECK(il[2].data.gen == 0);

		il.free(handles[0]);
		CHECK(il[0].idx == ecs::Entity::IdMask);
		CHECK(il[0].data.gen == 1);
		il.free(handles[1]);
		CHECK(il[1].idx == 0);
		CHECK(il[1].data.gen == 1);
		il.free(handles[2]);
		CHECK(il[2].idx == 1);
		CHECK(il[2].data.gen == 1);

		handles[0] = il.alloc();
		CHECK(handles[0].id() == 2);
		const auto idx0 = handles[0].id();
		CHECK(il[idx0].value == 300);
		CHECK(il[idx0].idx == handles[0].id());
		CHECK(handles[0].gen() == il[idx0].data.gen);
		CHECK(il[idx0].data.gen == 1);
		handles[1] = il.alloc();
		CHECK(handles[1].id() == 1);
		const auto idx1 = handles[1].id();
		CHECK(il[idx1].value == 200);
		CHECK(il[idx1].idx == handles[1].id());
		CHECK(handles[1].gen() == il[idx1].data.gen);
		CHECK(il[idx1].data.gen == 1);
		handles[2] = il.alloc();
		CHECK(handles[2].id() == 0);
		const auto idx2 = handles[2].id();
		CHECK(il[idx2].value == 100);
		CHECK(il[idx2].idx == handles[2].id());
		CHECK(handles[2].gen() == il[idx2].data.gen);
		CHECK(il[idx2].data.gen == 1);
	}
}

template <uint32_t NBits>
void test_bitset() {
	// Following tests expect at least 5 bits of space
	static_assert(NBits >= 5);

	SUBCASE("Bit operations") {
		cnt::bitset<NBits> bs;
		CHECK(bs.count() == 0);
		CHECK(bs.size() == NBits);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);

		bs.set(0, true);
		CHECK(bs.test(0) == true);
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.set(1, true);
		CHECK(bs.test(1) == true);
		CHECK(bs.count() == 2);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.set(1, false);
		CHECK(bs.test(1) == false);
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.flip(1);
		CHECK(bs.test(1) == true);
		CHECK(bs.count() == 2);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.flip(1);
		CHECK(bs.test(1) == false);
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.reset(0);
		CHECK(bs.test(0) == false);
		CHECK(bs.count() == 0);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);

		bs.set();
		CHECK(bs.count() == NBits);
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.flip();
		CHECK(bs.count() == 0);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);

		bs.flip();
		CHECK(bs.count() == NBits);
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.reset();
		CHECK(bs.count() == 0);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);
	}
	SUBCASE("Iteration") {
		{
			cnt::bitset<NBits> bs;
			uint32_t i = 0;
			for ([[maybe_unused]] auto val: bs)
				++i;
			CHECK(i == 0);
			CHECK(bs.rbegin() == bs.rend());
			for (auto it = bs.rbegin(); it != bs.rend(); ++it)
				++i;
			CHECK(i == 0);
		}
		auto fwd_iterator_test = [](std::span<uint32_t> vals) {
			cnt::bitset<NBits> bs;
			for (uint32_t bit: vals)
				bs.set(bit);
			const uint32_t c = bs.count();

			uint32_t i = 0;
			for (const auto val: bs) {
				const auto valExpected = vals[i];
				CHECK(valExpected == val);
				++i;
			}
			CHECK(i == c);
			CHECK(i == (uint32_t)vals.size());
		};
		auto fwd_iterator_test2 = [](std::span<uint32_t> vals) {
			cnt::bitset<NBits> bs;
			for (uint32_t bit: vals)
				bs.set(bit);
			const uint32_t c = bs.count();

			uint32_t i = 0;
			for (auto it = bs.begin(); it != bs.end(); ++it) {
				const auto val = *it;
				const auto valExpected = vals[i];
				CHECK(valExpected == val);
				++i;
			}
			CHECK(i == c);
			CHECK(i == (uint32_t)vals.size());
		};
		auto bwd_iterator_test = [](std::span<uint32_t> vals) {
			cnt::bitset<NBits> bs;
			for (uint32_t bit: vals)
				bs.set(bit);
			const uint32_t c = bs.count();
			const uint32_t valsN = (uint32_t)vals.size();

			uint32_t i = 0;
			auto itEnd = bs.rend();
			for (auto it = bs.rbegin(); it != itEnd; ++it) {
				const auto val = *it;
				const auto valExpected = vals[valsN - i - 1U];
				CHECK(valExpected == val);
				++i;
			}
			CHECK(i == c);
			CHECK(i == valsN);
		};
		{
			uint32_t vals[]{1, 2, 3};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{0, 2, 3};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{1, 3, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{1, NBits - 2, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{0, 1, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{0, 3, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
	}
}

TEST_CASE("Containers - bitset") {
	SUBCASE("5 bits") {
		test_bitset<5>();
	}
	SUBCASE("11 bits") {
		test_bitset<11>();
	}
	SUBCASE("32 bits") {
		test_bitset<32>();
	}
	SUBCASE("33 bits") {
		test_bitset<33>();
	}
	SUBCASE("64 bits") {
		test_bitset<64>();
	}
	SUBCASE("90 bits") {
		test_bitset<90>();
	}
	SUBCASE("128 bits") {
		test_bitset<128>();
	}
	SUBCASE("150 bits") {
		test_bitset<150>();
	}
	SUBCASE("512 bits") {
		test_bitset<512>();
	}
	SUBCASE("Ranges 11 bits") {
		cnt::bitset<11> bs;
		bs.set(1);
		bs.set(10);
		bs.flip(2, 9);
		for (uint32_t i = 1; i <= 10; ++i)
			CHECK(bs.test(i) == true);
		bs.flip(2, 9);
		for (uint32_t i = 2; i < 10; ++i)
			CHECK(bs.test(i) == false);
		CHECK(bs.test(1));
		CHECK(bs.test(10));

		bs.reset();
		bs.flip(0, 0);
		CHECK(bs.test(0));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(10, 10);
		CHECK(bs.test(10));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(0, 10);
		CHECK(bs.count() == 11);
		CHECK(bs.all() == true);
		bs.flip(0, 10);
		CHECK(bs.count() == 0);
		CHECK(bs.none() == true);
	}
	SUBCASE("Ranges 64 bits") {
		cnt::bitset<64> bs;
		bs.set(1);
		bs.set(10);
		bs.flip(2, 9);
		for (uint32_t i = 1; i <= 10; ++i)
			CHECK(bs.test(i) == true);
		bs.flip(2, 9);
		for (uint32_t i = 2; i < 10; ++i)
			CHECK(bs.test(i) == false);
		CHECK(bs.test(1));
		CHECK(bs.test(10));

		bs.reset();
		bs.flip(0, 0);
		CHECK(bs.test(0));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(63, 63);
		CHECK(bs.test(63));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(0, 63);
		CHECK(bs.count() == 64);
		CHECK(bs.all() == true);
		bs.flip(0, 63);
		CHECK(bs.count() == 0);
		CHECK(bs.none() == true);
	}
	SUBCASE("Ranges 101 bits") {
		cnt::bitset<101> bs;
		bs.set(1);
		bs.set(100);
		bs.flip(2, 99);
		for (uint32_t i = 1; i <= 100; ++i)
			CHECK(bs.test(i) == true);
		bs.flip(2, 99);
		for (uint32_t i = 2; i < 100; ++i)
			CHECK(bs.test(i) == false);
		CHECK(bs.test(1));
		CHECK(bs.test(100));

		bs.reset();
		bs.flip(0, 0);
		CHECK(bs.test(0));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(100, 100);
		CHECK(bs.test(100));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(0, 100);
		CHECK(bs.count() == 101);
		CHECK(bs.all() == true);
		bs.flip(0, 100);
		CHECK(bs.count() == 0);
		CHECK(bs.none() == true);
	}
}

template <uint32_t NBits>
void test_dbitset() {
	// Following tests expect at least 5 bits of space
	static_assert(NBits >= 5);

	SUBCASE("Bit operations") {
		cnt::dbitset bs;
		CHECK(bs.count() == 0);
		CHECK(bs.size() == 1);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);

		bs.set(0, true);
		CHECK(bs.test(0) == true);
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.set(1, true);
		CHECK(bs.test(1) == true);
		CHECK(bs.count() == 2);
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.set(1, false);
		CHECK(bs.test(1) == false);
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.flip(1);
		CHECK(bs.test(1) == true);
		CHECK(bs.count() == 2);
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.flip(1);
		CHECK(bs.test(1) == false);
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.reset(0);
		CHECK(bs.test(0) == false);
		CHECK(bs.count() == 0);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);

		bs.set();
		CHECK(bs.count() == bs.size());
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.flip();
		CHECK(bs.count() == 0);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);

		bs.flip();
		CHECK(bs.count() == bs.size());
		CHECK(bs.any() == true);
		CHECK(bs.all() == true); // 2 bits are set
		CHECK(bs.none() == false);

		const auto ss = bs.size();
		bs.reserve(256);
		CHECK(bs.size() == 2);
		CHECK(bs.count() == ss); // size doesn't change
		CHECK(bs.any() == true);
		CHECK(bs.all() == true);
		CHECK(bs.none() == false);

		bs.resize(128);
		CHECK(bs.size() == 128);
		CHECK(bs.count() == 2);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.resize(512);
		CHECK(bs.size() == 512);
		CHECK(bs.count() == 2);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);
		CHECK(bs.none() == false);

		bs.reset();
		CHECK(bs.count() == 0);
		CHECK(bs.any() == false);
		CHECK(bs.all() == false);
		CHECK(bs.none() == true);
	}
	SUBCASE("Iteration") {
		{
			cnt::dbitset bs;
			uint32_t i = 0;
			for ([[maybe_unused]] auto val: bs)
				++i;
			CHECK(i == 0);
			CHECK(bs.rbegin() == bs.rend());
			for (auto it = bs.rbegin(); it != bs.rend(); ++it)
				++i;
			CHECK(i == 0);
		}
		auto fwd_iterator_test = [](std::span<uint32_t> vals) {
			cnt::dbitset bs;
			for (uint32_t bit: vals)
				bs.set(bit);
			const uint32_t c = bs.count();

			uint32_t i = 0;
			for (auto val: bs) {
				CHECK(vals[i] == val);
				++i;
			}
			CHECK(i == c);
			CHECK(i == (uint32_t)vals.size());
		};
		auto fwd_iterator_test2 = [](std::span<uint32_t> vals) {
			cnt::dbitset bs;
			for (uint32_t bit: vals)
				bs.set(bit);
			const uint32_t c = bs.count();

			uint32_t i = 0;
			for (auto it = bs.begin(); it != bs.end(); ++it) {
				const auto val = *it;
				const auto valExpected = vals[i];
				CHECK(valExpected == val);
				++i;
			}
			CHECK(i == c);
			CHECK(i == (uint32_t)vals.size());
		};
		auto bwd_iterator_test = [](std::span<uint32_t> vals) {
			cnt::dbitset bs;
			for (uint32_t bit: vals)
				bs.set(bit);
			const uint32_t c = bs.count();
			const uint32_t valsN = (uint32_t)vals.size();

			uint32_t i = 0;
			auto itEnd = bs.rend();
			for (auto it = bs.rbegin(); it != itEnd; ++it) {
				const auto val = *it;
				const auto valExpected = vals[valsN - i - 1U];
				CHECK(valExpected == val);
				++i;
			}
			CHECK(i == c);
			CHECK(i == valsN);
		};
		{
			uint32_t vals[]{1, 2, 3};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{0, 2, 3};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{1, 3, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{1, NBits - 2, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{0, 1, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
		{
			uint32_t vals[]{0, 3, NBits - 1};
			fwd_iterator_test(vals);
			fwd_iterator_test2(vals);
			bwd_iterator_test(vals);
		}
	}
}

TEST_CASE("Containers - dbitset") {
	SUBCASE("5 bits") {
		test_dbitset<5>();
	}
	SUBCASE("11 bits") {
		test_dbitset<11>();
	}
	SUBCASE("32 bits") {
		test_dbitset<32>();
	}
	SUBCASE("33 bits") {
		test_dbitset<33>();
	}
	SUBCASE("64 bits") {
		test_dbitset<64>();
	}
	SUBCASE("90 bits") {
		test_dbitset<90>();
	}
	SUBCASE("128 bits") {
		test_dbitset<128>();
	}
	SUBCASE("150 bits") {
		test_dbitset<150>();
	}
	SUBCASE("512 bits") {
		test_dbitset<512>();
	}
	SUBCASE("Shrink copies only overlapping storage") {
		cnt::dbitset bs;
		bs.resize(2304);
		bs.set(0);
		bs.set(71);
		bs.set(2303);

		bs.resize(72);

		CHECK(bs.size() == 72);
		CHECK(bs.test(0));
		CHECK(bs.test(71));
		CHECK(bs.count() == 2);
	}
	SUBCASE("Ranges 11 bits") {
		cnt::dbitset bs;
		bs.resize(11);

		bs.set(1);
		bs.set(10);
		bs.flip(2, 9);
		for (uint32_t i = 1; i <= 10; ++i)
			CHECK(bs.test(i) == true);
		bs.flip(2, 9);
		for (uint32_t i = 2; i < 10; ++i)
			CHECK(bs.test(i) == false);
		CHECK(bs.test(1));
		CHECK(bs.test(10));

		bs.reset();
		bs.flip(0, 0);
		CHECK(bs.test(0));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(10, 10);
		CHECK(bs.test(10));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(0, 10);
		CHECK(bs.count() == 11);
		CHECK(bs.all() == true);
		bs.flip(0, 10);
		CHECK(bs.count() == 0);
		CHECK(bs.none() == true);
	}
	SUBCASE("Ranges 64 bits") {
		cnt::dbitset bs;
		bs.resize(64);

		bs.set(1);
		bs.set(10);
		bs.flip(2, 9);
		for (uint32_t i = 1; i <= 10; ++i)
			CHECK(bs.test(i) == true);
		bs.flip(2, 9);
		for (uint32_t i = 2; i < 10; ++i)
			CHECK(bs.test(i) == false);
		CHECK(bs.test(1));
		CHECK(bs.test(10));

		bs.reset();
		bs.flip(0, 0);
		CHECK(bs.test(0));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(63, 63);
		CHECK(bs.test(63));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(0, 63);
		CHECK(bs.count() == 64);
		CHECK(bs.all() == true);
		bs.flip(0, 63);
		CHECK(bs.count() == 0);
		CHECK(bs.none() == true);
	}
	SUBCASE("Ranges 101 bits") {
		cnt::dbitset bs;
		bs.resize(101);

		bs.set(1);
		bs.set(100);
		bs.flip(2, 99);
		for (uint32_t i = 1; i <= 100; ++i)
			CHECK(bs.test(i) == true);
		bs.flip(2, 99);
		for (uint32_t i = 2; i < 100; ++i)
			CHECK(bs.test(i) == false);
		CHECK(bs.test(1));
		CHECK(bs.test(100));

		bs.reset();
		bs.flip(0, 0);
		CHECK(bs.test(0));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(100, 100);
		CHECK(bs.test(100));
		CHECK(bs.count() == 1);
		CHECK(bs.any() == true);
		CHECK(bs.all() == false);

		bs.reset();
		bs.flip(0, 100);
		CHECK(bs.count() == 101);
		CHECK(bs.all() == true);
		bs.flip(0, 100);
		CHECK(bs.count() == 0);
		CHECK(bs.none() == true);
	}
}

//-----------------------------------------------------------------
// Iteration
//-----------------------------------------------------------------

TEST_CASE("each") {
	constexpr uint32_t N = 10;
	SUBCASE("index argument") {
		uint32_t cnt = 0;
		core::each<N>([&cnt](auto i) {
			cnt += i;
		});
		CHECK(cnt == 0 + 1 + 2 + 3 + 4 + 5 + 6 + 7 + 8 + 9);
	}
	SUBCASE("no index argument") {
		uint32_t cnt = 0;
		core::each<N>([&cnt]() {
			++cnt;
		});
		CHECK(cnt == N);
	}
}

TEST_CASE("each_ext") {
	constexpr uint32_t N = 10;
	SUBCASE("index argument") {
		uint32_t cnt = 0;
		core::each_ext<2, N - 1, 2>([&cnt](auto i) {
			cnt += (uint32_t)i;
		});
		CHECK(cnt == 2 + 4 + 6 + 8);
	}
	SUBCASE("no index argument") {
		uint32_t cnt = 0;
		core::each_ext<2, N - 1, 2>([&cnt]() {
			++cnt;
		});
		CHECK(cnt == 4);
	}
}

TEST_CASE("each_tuple") {
	SUBCASE("func(Args)") {
		uint32_t val = 0;
		core::each_tuple(std::make_tuple(69, 10, 20), [&val](const auto& value) {
			val += (uint32_t)value;
		});
		CHECK(val == 99);
	}
	SUBCASE("func(Args, iter)") {
		uint32_t val = 0;
		uint32_t iter = 0;
		core::each_tuple(std::make_tuple(69, 10, 20), [&](const auto& value, uint32_t i) {
			val += (uint32_t)value;
			CHECK(i == iter);
			++iter;
		});
		CHECK(val == 99);
	}
}

TEST_CASE("each_tuple_ext") {
	SUBCASE("func(Args)") {
		uint32_t val = 0;
		core::each_tuple_ext<1, 3>(std::make_tuple(69, 10, 20), [&val](const auto& value) {
			val += (uint32_t)value;
		});
		CHECK(val == 30);
	}
	SUBCASE("func(Args, iter)") {
		uint32_t val = 0;
		uint32_t iter = 1;
		core::each_tuple_ext<1, 3>(std::make_tuple(69, 10, 20), [&](const auto& value, uint32_t i) {
			val += (uint32_t)value;
			CHECK(i == iter);
			++iter;
		});
		CHECK(val == 30);
	}
}

TEST_CASE("each_tuple2") {
	SUBCASE("func(Args)") {
		uint32_t val = 0;
		using TTuple = std::tuple<int, int, double>;
		core::each_tuple<TTuple>([&val](auto&& item) {
			val += sizeof(item);
		});
		CHECK(val == 16);
	}
	SUBCASE("func(Args, iter)") {
		uint32_t val = 0;
		uint32_t iter = 0;
		using TTuple = std::tuple<int, int, double>;
		core::each_tuple<TTuple>([&](auto&& item, uint32_t i) {
			val += sizeof(item);
			CHECK(i == iter);
			++iter;
		});
		CHECK(val == 16);
	}
}

TEST_CASE("each_tuple_ext2") {
	SUBCASE("func(Args)") {
		uint32_t val = 0;
		using TTuple = std::tuple<int, int, double>;
		core::each_tuple_ext<1, 3, TTuple>([&val](auto&& item) {
			val += sizeof(item);
		});
		CHECK(val == 12);
	}
	SUBCASE("func(Args, iter)") {
		uint32_t val = 0;
		uint32_t iter = 1;
		using TTuple = std::tuple<int, int, double>;
		core::each_tuple_ext<1, 3, TTuple>([&](auto&& item, uint32_t i) {
			val += sizeof(item);
			CHECK(i == iter);
			++iter;
		});
		CHECK(val == 12);
	}
}

TEST_CASE("each_pack") {
	uint32_t val = 0;
	core::each_pack(
			[&val](const auto& value) {
				val += (uint32_t)value;
			},
			69, 10, 20);
	CHECK(val == 99);
}

//-----------------------------------------------------------------
// Sorting
//-----------------------------------------------------------------

template <typename C>
void sort_descending(C&& arr) {
	using TValue = typename C::value_type;

	// Default swap function

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort(arr, core::is_greater<TValue>());
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] > arr[i]);
	}

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort(arr.begin(), arr.end(), core::is_greater<TValue>());
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] > arr[i]);
	}

	// Custom swap function

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort(arr, core::is_greater<TValue>(), [&](uint32_t a, uint32_t b) {
			core::swap(arr[a], arr[b]);
		});
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] > arr[i]);
	}

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort<C::extent>(arr.begin(), arr.end(), core::is_greater<TValue>(), [&](uint32_t a, uint32_t b) {
			core::swap(arr[a], arr[b]);
		});
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] > arr[i]);
	}
}

template <typename C>
void sort_ascending(C&& arr) {
	using TValue = typename C::value_type;

	// Default swap function

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort(arr, core::is_smaller<TValue>());
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] < arr[i]);
	}

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort(arr.begin(), arr.end(), core::is_smaller<TValue>());
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] < arr[i]);
	}

	// Custom swap function

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort(arr, core::is_smaller<TValue>(), [&](uint32_t a, uint32_t b) {
			core::swap(arr[a], arr[b]);
		});
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] < arr[i]);
	}

	{
		for (TValue i = 0; i < (TValue)arr.size(); ++i)
			arr[i] = i;
		core::sort<C::extent>(arr.begin(), arr.end(), core::is_smaller<TValue>(), [&](uint32_t a, uint32_t b) {
			core::swap(arr[a], arr[b]);
		});
		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] < arr[i]);
	}
}

TEST_CASE("Sort descending") {
	sort_descending(cnt::sarray<uint32_t, 2>{});
	sort_descending(cnt::sarray<uint32_t, 3>{});
	sort_descending(cnt::sarray<uint32_t, 4>{});
	sort_descending(cnt::sarray<uint32_t, 5>{});
	sort_descending(cnt::sarray<uint32_t, 6>{});
	sort_descending(cnt::sarray<uint32_t, 7>{});
	sort_descending(cnt::sarray<uint32_t, 8>{});
	sort_descending(cnt::sarray<uint32_t, 9>{});
	sort_descending(cnt::sarray<uint32_t, 10>{});
	sort_descending(cnt::sarray<uint32_t, 11>{});
	sort_descending(cnt::sarray<uint32_t, 12>{});
	sort_descending(cnt::sarray<uint32_t, 13>{});
	sort_descending(cnt::sarray<uint32_t, 14>{});
	sort_descending(cnt::sarray<uint32_t, 15>{});
	sort_descending(cnt::sarray<uint32_t, 16>{});
	sort_descending(cnt::sarray<uint32_t, 17>{});
	sort_descending(cnt::sarray<uint32_t, 18>{});
	sort_descending(cnt::sarray<uint32_t, 45>{});
}

TEST_CASE("Sort ascending") {
	sort_ascending(cnt::sarray<uint32_t, 2>{});
	sort_ascending(cnt::sarray<uint32_t, 3>{});
	sort_ascending(cnt::sarray<uint32_t, 4>{});
	sort_ascending(cnt::sarray<uint32_t, 5>{});
	sort_ascending(cnt::sarray<uint32_t, 6>{});
	sort_ascending(cnt::sarray<uint32_t, 7>{});
	sort_ascending(cnt::sarray<uint32_t, 8>{});
	sort_ascending(cnt::sarray<uint32_t, 9>{});
	sort_ascending(cnt::sarray<uint32_t, 10>{});
	sort_ascending(cnt::sarray<uint32_t, 11>{});
	sort_ascending(cnt::sarray<uint32_t, 12>{});
	sort_ascending(cnt::sarray<uint32_t, 13>{});
	sort_ascending(cnt::sarray<uint32_t, 14>{});
	sort_ascending(cnt::sarray<uint32_t, 15>{});
	sort_ascending(cnt::sarray<uint32_t, 16>{});
	sort_ascending(cnt::sarray<uint32_t, 17>{});
	sort_ascending(cnt::sarray<uint32_t, 18>{});
	sort_ascending(cnt::sarray<uint32_t, 45>{});
}

TEST_CASE("Sort avoids quadratic ordered and duplicate-heavy inputs") {
	{
		cnt::sarray<uint32_t, 1024> arr;
		GAIA_FOR(arr.size())
		arr[i] = i;

		uint32_t comparisons = 0;
		core::sort(arr, [&](uint32_t lhs, uint32_t rhs) {
			++comparisons;
			return lhs < rhs;
		});

		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] < arr[i]);
		CHECK(comparisons < 50000);
	}

	{
		cnt::sarray<uint32_t, 1024> arr;
		GAIA_FOR(arr.size())
		arr[i] = (uint32_t)arr.size() - i;

		uint32_t comparisons = 0;
		core::sort(arr, [&](uint32_t lhs, uint32_t rhs) {
			++comparisons;
			return lhs < rhs;
		});

		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] < arr[i]);
		CHECK(comparisons < 5000);
	}

	{
		cnt::sarray<uint32_t, 4096> arr;
		uint32_t rng = 0x12345678U;
		GAIA_FOR(arr.size()) {
			rng ^= rng << 13U;
			rng ^= rng >> 17U;
			rng ^= rng << 5U;
			arr[i] = rng;
		}

		uint32_t comparisons = 0;
		core::sort(arr, [&](uint32_t lhs, uint32_t rhs) {
			++comparisons;
			return lhs < rhs;
		});

		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] <= arr[i]);
		CHECK(comparisons < 61000);
	}

	{
		cnt::sarray<uint32_t, 4096> arr;
		uint32_t rng = 0x12345678U;
		GAIA_FOR(arr.size()) {
			rng ^= rng << 13U;
			rng ^= rng >> 17U;
			rng ^= rng << 5U;
			arr[i] = rng & 1023U;
		}

		uint32_t comparisons = 0;
		core::sort(arr, [&](uint32_t lhs, uint32_t rhs) {
			++comparisons;
			return lhs < rhs;
		});

		for (uint32_t i = 1; i < arr.size(); ++i)
			CHECK(arr[i - 1] <= arr[i]);
		CHECK(comparisons < 80000);
	}
}

TEST_CASE("Sort networks sort every 0-1 input") {
	// 0-1 principle: a comparator network sorts every input if and only if it sorts every input of zeros and ones.
	// core::sort runs a network for these lengths, so this checks every network exhaustively, for both overloads.
	constexpr uint32_t MaxN = core::detail::SortNetworkMaxN;
	for (uint32_t n = 2; n <= MaxN; ++n) {
		CAPTURE(n);
		uint32_t failures = 0;
		for (uint32_t mask = 0; mask < (1U << n); ++mask) {
			uint8_t inPlace[MaxN];
			uint8_t swapped[MaxN];
			GAIA_FOR(n) {
				inPlace[i] = (uint8_t)((mask >> i) & 1U);
				swapped[i] = inPlace[i];
			}

			core::sort(inPlace, inPlace + n, core::is_smaller<uint8_t>{});
			core::sort(swapped, swapped + n, core::is_smaller<uint8_t>{}, [&swapped](uint32_t lhs, uint32_t rhs) {
				core::swap(swapped[lhs], swapped[rhs]);
			});

			for (uint32_t i = 1; i < n; ++i) {
				if (inPlace[i] < inPlace[i - 1] || swapped[i] < swapped[i - 1]) {
					++failures;
					break;
				}
			}
		}
		CHECK(failures == 0);
	}
}

namespace {
	//! Wider than a machine word, so core::sort uses insertion sort instead of a network for small ranges.
	struct SortWideValue {
		uint64_t key;
		uint64_t payload[3];
	};

	//! Reference sort used to check core::sort results.
	template <typename T, typename TCmpFunc>
	void sort_reference(T* values, uint32_t n, TCmpFunc cmpFunc) {
		for (uint32_t i = 1; i < n; ++i) {
			for (uint32_t j = i; j > 0 && cmpFunc(values[j], values[j - 1]); --j)
				core::swap(values[j], values[j - 1]);
		}
	}
} // namespace

TEST_CASE("Sort random ranges around the small-range limits") {
	// Random values with many duplicates, every length from empty to past the limit where introsort takes over.
	// Words take the network path, SortWideValue the insertion path, and the callback overload its own network.
	constexpr uint32_t MaxN = 40;
	uint32_t rng = 0x9E3779B9U;
	auto next = [&rng]() {
		rng ^= rng << 13U;
		rng ^= rng >> 17U;
		rng ^= rng << 5U;
		return rng;
	};
	auto byKey = [](const SortWideValue& lhs, const SortWideValue& rhs) {
		return lhs.key < rhs.key;
	};

	for (uint32_t n = 0; n <= MaxN; ++n) {
		CAPTURE(n);
		uint32_t failures = 0;
		for (uint32_t trial = 0; trial < 500; ++trial) {
			uint32_t words[MaxN];
			uint32_t swapped[MaxN];
			uint32_t expected[MaxN];
			SortWideValue wide[MaxN];
			GAIA_FOR(n) {
				words[i] = next() % 8U;
				swapped[i] = words[i];
				expected[i] = words[i];
				wide[i] = {words[i], {i, 0, 0}};
			}
			sort_reference(expected, n, core::is_smaller<uint32_t>{});

			core::sort(words, words + n, core::is_smaller<uint32_t>{});
			core::sort(swapped, swapped + n, core::is_smaller<uint32_t>{}, [&swapped](uint32_t lhs, uint32_t rhs) {
				core::swap(swapped[lhs], swapped[rhs]);
			});
			core::sort(wide, wide + n, byKey);

			GAIA_FOR(n) {
				if (words[i] != expected[i] || swapped[i] != expected[i] || wide[i].key != expected[i]) {
					++failures;
					break;
				}
			}
		}
		CHECK(failures == 0);
	}
}

//-----------------------------------------------------------------

namespace {
	struct ListHandle {
		static constexpr uint32_t IdMask = uint32_t(-1);

		uint32_t m_id = IdMask;
		uint32_t m_gen = 0;

		ListHandle() = default;
		ListHandle(uint32_t id, uint32_t gen): m_id(id), m_gen(gen) {}

		GAIA_NODISCARD uint32_t id() const noexcept {
			return m_id;
		}
		GAIA_NODISCARD uint32_t gen() const noexcept {
			return m_gen;
		}

		GAIA_NODISCARD bool operator==(const ListHandle& other) const noexcept {
			return m_id == other.m_id && m_gen == other.m_gen;
		}
		GAIA_NODISCARD bool operator!=(const ListHandle& other) const noexcept {
			return !(*this == other);
		}
	};

	struct ListItemCtx {
		uint32_t value = 0;
	};

	struct ListItem {
		uint32_t idx = 0;
		struct ItemData {
			uint32_t gen = 0;
		} data;
		uint32_t value = 0;

		ListItem() = default;
		ListItem(uint32_t index, uint32_t generation): idx(index) {
			data.gen = generation;
		}

		GAIA_NODISCARD static ListItem create(uint32_t index, uint32_t generation, void* pCtx) {
			ListItem item(index, generation);
			if (pCtx != nullptr)
				item.value = ((ListItemCtx*)pCtx)->value;
			return item;
		}

		GAIA_NODISCARD static ListHandle handle(const ListItem& item) {
			return ListHandle(item.idx, item.data.gen);
		}
	};
} // namespace

TEST_CASE("ilist - slot reuse bumps generation") {
	cnt::ilist<ListItem, ListHandle> list;
	list.reserve(8);

	ListItemCtx ctx0{10};
	ListItemCtx ctx1{20};
	ListItemCtx ctx2{30};
	const auto h0 = list.alloc(&ctx0);
	const auto h1 = list.alloc(&ctx1);
	const auto h2 = list.alloc(&ctx2);

	CHECK(h0 == ListHandle(0, 0));
	CHECK(h1 == ListHandle(1, 0));
	CHECK(h2 == ListHandle(2, 0));
	CHECK(list.item_count() == 3);

	const auto& dead1 = list.free(h1);
	CHECK(dead1.data.gen == 1);
	CHECK(dead1.idx == ListHandle::IdMask);
	CHECK(list.get_free_items() == 1);
	list.validate();

	const auto& dead2 = list.free(h2);
	CHECK(dead2.data.gen == 1);
	CHECK(dead2.idx == 1);
	CHECK(list.get_next_free_item() == 2);
	CHECK(list.get_free_items() == 2);
	list.validate();

	ListItemCtx ctx3{40};
	const auto h3 = list.alloc(&ctx3);
	CHECK(h3 == ListHandle(2, 1));
	CHECK(list[h3.id()].value == 40);

	ListItemCtx ctx4{50};
	const auto h4 = list.alloc(&ctx4);
	CHECK(h4 == ListHandle(1, 1));
	CHECK(list[h4.id()].value == 50);
	CHECK(list.get_free_items() == 0);
	CHECK(list.item_count() == 3);
	list.validate();
}

TEST_CASE("paged_ilist - restore preserves free list metadata") {
	cnt::paged_ilist<ListItem, ListHandle> list;

	list.add_free(ListHandle(9, 5), ListHandle::IdMask);
	list.add_free(ListHandle(4, 2), 9);
	CHECK(list.get_next_free_item() == 4);
	CHECK(list.get_free_items() == 2);

	auto live = ListItem::create(11, 3, nullptr);
	live.value = 77;
	list.add_live(GAIA_MOV(live));

	CHECK(list.size() == 12);
	CHECK_FALSE(list.has(4));
	CHECK_FALSE(list.has(9));
	CHECK(list.has(11));
	CHECK(list.handle(4) == ListHandle(4, 2));
	CHECK(list.handle(9) == ListHandle(9, 5));
	CHECK(list.next_free(4) == 9);
	CHECK(list.next_free(9) == ListHandle::IdMask);
	CHECK(list[11].value == 77);
	list.validate();

	ListItemCtx ctx0{100};
	const auto h0 = list.alloc(&ctx0);
	CHECK(h0 == ListHandle(4, 2));
	CHECK(list[4].value == 100);

	ListItemCtx ctx1{200};
	const auto h1 = list.alloc(&ctx1);
	CHECK(h1 == ListHandle(9, 5));
	CHECK(list[9].value == 200);
	CHECK(list.get_free_items() == 0);
	list.validate();
}

TEST_CASE("paged_ilist - page table grows geometrically") {
	cnt::paged_ilist<ListItem, ListHandle> list;
	constexpr uint32_t PageCount = 1024;
	const uint32_t itemCount = PageCount * list.page_capacity();

	// Count how often the page table relocates while items are allocated one by one.
	uint32_t relocations = 0;
	uint32_t lastCapacity = list.capacity();
	GAIA_FOR(itemCount) {
		ListItemCtx ctx{i};
		(void)list.alloc(&ctx);
		if (list.capacity() != lastCapacity) {
			++relocations;
			lastCapacity = list.capacity();
		}
	}

	CHECK(list.item_count() == itemCount);
	CHECK(list.capacity() >= itemCount);
	// Growing by half again relocates about log1.5(1024) = 18 times; exact resize relocated once per page.
	CHECK(relocations <= 24);
	list.validate();
}

TEST_CASE("paged_ilist - iterates only live items across pages") {
	cnt::paged_ilist<ListItem, ListHandle> list;
	cnt::darray<ListHandle> handles;
	constexpr uint32_t ItemCount = 600;
	handles.reserve(ItemCount);

	GAIA_FOR(ItemCount) {
		ListItemCtx ctx{i + 1};
		handles.push_back(list.alloc(&ctx));
	}

	uint32_t expectedLive = ItemCount;
	uint64_t expectedSum = (uint64_t)ItemCount * (ItemCount + 1) / 2;

	GAIA_FOR(ItemCount) {
		if ((i % 3) != 0)
			continue;

		list.free(handles[i]);
		--expectedLive;
		expectedSum -= (uint64_t)(i + 1);
		CHECK_FALSE(list.has(handles[i]));
		CHECK(list.try_get(handles[i].id()) == nullptr);
	}
	list.validate();

	uint32_t actualLive = 0;
	uint64_t actualSum = 0;
	for (const auto& item: list) {
		++actualLive;
		actualSum += item.value;
	}

	CHECK(list.item_count() == expectedLive);
	CHECK(actualLive == expectedLive);
	CHECK(actualSum == expectedSum);
	CHECK(list.has(handles[1]));
	CHECK(list.try_get(handles[1].id()) != nullptr);
}

TEST_CASE("paged_ilist - unified page table and payload without gen member") {
	struct IdxOnlyItem {
		uint32_t idx = 0;
		uint32_t packed = 0;

		static IdxOnlyItem create(uint32_t index, uint32_t generation, void* pCtx) {
			const uint32_t val = pCtx != nullptr ? *(const uint32_t*)pCtx : 0U;
			return {index, (generation << 16U) | (val & 0xFFFFU)};
		}

		static ListHandle handle(const IdxOnlyItem& item) {
			return ListHandle(item.idx, item.packed >> 16U);
		}
	};

	static_assert(sizeof(cnt::paged_ilist<IdxOnlyItem, ListHandle, 4>) <
								sizeof(cnt::darray<void*>) + sizeof(void*) * 4 + sizeof(uint32_t) * 4);

	cnt::paged_ilist<IdxOnlyItem, ListHandle, 4> fixedList;
	uint32_t v1 = 42;
	uint32_t v2 = 99;
	const auto h1 = fixedList.alloc(&v1);
	const auto h2 = fixedList.alloc(&v2);
	CHECK(fixedList.has(h1));
	CHECK((fixedList[h1.id()].packed & 0xFFFFU) == 42U);
	fixedList.free(h1);
	CHECK_FALSE(fixedList.has(h1));

	// Move-construct and move-assign fixed page table.
	cnt::paged_ilist<IdxOnlyItem, ListHandle, 4> movedFixed(GAIA_MOV(fixedList));
	CHECK(fixedList.empty());
	CHECK(movedFixed.has(h2));
	CHECK((movedFixed[h2.id()].packed & 0xFFFFU) == 99U);

	// Restore via add_live without a gen member on the payload.
	movedFixed.add_live(IdxOnlyItem::create(5, 3, &v1));
	CHECK(movedFixed.has(ListHandle(5, 3)));
	CHECK((movedFixed[5].packed & 0xFFFFU) == 42U);
	movedFixed.validate();

	cnt::paged_ilist<IdxOnlyItem, ListHandle, 4> assignedFixed;
	assignedFixed = GAIA_MOV(movedFixed);
	CHECK(movedFixed.empty());
	CHECK(assignedFixed.has(h2));
	CHECK(assignedFixed.has(ListHandle(5, 3)));
	assignedFixed.validate();
}

TEST_CASE("Core - Binary heap (make_heap, push_heap, pop_heap)") {
	const auto less = [](uint32_t a, uint32_t b) {
		return a < b;
	};
	const auto greater = [](uint32_t a, uint32_t b) {
		return a > b;
	};
	const auto checkHeapInvariant = [](const cnt::darray<uint32_t>& h, auto cmp) {
		for (uint32_t i = 1; i < h.size(); ++i) {
			const uint32_t parent = (i - 1U) >> 1;
			CHECK_FALSE(cmp(h[parent], h[i]));
		}
	};

	// Edge sizes 0..33: push_heap + pop_heap and make_heap + pop_heap for both min- and max-heaps.
	for (uint32_t n = 0; n <= 33; ++n) {
		cnt::darray<uint32_t> vals;
		vals.reserve(n);
		uint32_t seed = 0x9E3779B9U ^ (n * 2654435761U);
		GAIA_FOR(n) {
			seed ^= seed << 13;
			seed ^= seed >> 17;
			seed ^= seed << 5;
			vals.push_back(seed % (n > 4 ? n / 2 : 5)); // includes duplicates
		}

		cnt::darray<uint32_t> sorted = vals;
		core::sort(sorted, less);

		// Max-heap via push_heap
		cnt::darray<uint32_t> maxHeap;
		for (uint32_t v: vals) {
			maxHeap.push_back(v);
			core::push_heap(maxHeap, less);
			checkHeapInvariant(maxHeap, less);
		}
		for (uint32_t k = n; k > 0; --k) {
			core::pop_heap(maxHeap, less);
			CHECK(maxHeap.back() == sorted[k - 1U]);
			maxHeap.pop_back();
			checkHeapInvariant(maxHeap, less);
		}

		// Min-heap via make_heap + interleaved push/pop
		cnt::darray<uint32_t> minHeap = vals;
		core::make_heap(minHeap, greater);
		checkHeapInvariant(minHeap, greater);
		for (uint32_t k = 0; k < n; ++k) {
			core::pop_heap(minHeap, greater);
			CHECK(minHeap.back() == sorted[k]);
			minHeap.pop_back();
			checkHeapInvariant(minHeap, greater);
		}
	}

	// Larger pseudo-random stress + move-only type verification.
	struct MoveOnlyKey {
		uint32_t key = 0;
		MoveOnlyKey() = default;
		explicit MoveOnlyKey(uint32_t k): key(k) {}
		MoveOnlyKey(const MoveOnlyKey&) = delete;
		MoveOnlyKey& operator=(const MoveOnlyKey&) = delete;
		MoveOnlyKey(MoveOnlyKey&& o) noexcept: key(o.key) {
			o.key = UINT32_MAX;
		}
		MoveOnlyKey& operator=(MoveOnlyKey&& o) noexcept {
			if (this != &o) {
				key = o.key;
				o.key = UINT32_MAX;
			}
			return *this;
		}
	};
	constexpr uint32_t BigN = 1024;
	cnt::darray<MoveOnlyKey> moveHeap;
	moveHeap.reserve(BigN);
	const auto keyGreater = [](const MoveOnlyKey& a, const MoveOnlyKey& b) {
		return a.key > b.key;
	};
	uint32_t s = 0x12345678U;
	GAIA_FOR(BigN) {
		s = s * 1664525U + 1013904223U;
		moveHeap.push_back(MoveOnlyKey{s & 0xFFFFU});
	}
	core::make_heap(moveHeap, keyGreater);
	uint32_t prev = 0;
	GAIA_FOR(BigN) {
		core::pop_heap(moveHeap, keyGreater);
		const uint32_t cur = moveHeap.back().key;
		moveHeap.pop_back();
		CHECK(cur >= prev);
		prev = cur;
	}
}

namespace {
	template <typename A, typename B>
	struct TypeInfoPair {};

	enum class TypeInfoEnum : uint8_t {
		Zero
	};

	union TypeInfoUnion {
		uint32_t u;
		float f;
	};

	GAIA_NODISCARD constexpr util::str_view to_str_view(std::span<const char> s) noexcept {
		return util::str_view(s.data(), (uint32_t)s.size());
	}

	GAIA_NODISCARD constexpr uint64_t hash_span(std::span<const char> s) noexcept {
		return core::calculate_hash64(s.data(), s.size());
	}
} // namespace

TEST_CASE("meta::type_info extracts distinct names and hashes") {
	SUBCASE("live compiler signatures") {
		constexpr auto nameInt = to_str_view(meta::type_info::name<int>());
		constexpr auto nameUInt = to_str_view(meta::type_info::name<unsigned int>());
		constexpr auto nameChar = to_str_view(meta::type_info::name<char>());
		constexpr auto nameSChar = to_str_view(meta::type_info::name<signed char>());
		constexpr auto nameUChar = to_str_view(meta::type_info::name<unsigned char>());
		constexpr auto nameDouble = to_str_view(meta::type_info::name<double>());
		constexpr auto nameLDouble = to_str_view(meta::type_info::name<long double>());
		constexpr auto nameIntPtr = to_str_view(meta::type_info::name<int*>());
		constexpr auto nameFloatPtr = to_str_view(meta::type_info::name<float*>());
		constexpr auto nameConstInt = to_str_view(meta::type_info::name<const int>());
		constexpr auto nameFloatArr = to_str_view(meta::type_info::name<float[3]>());
		constexpr auto nameIntArr = to_str_view(meta::type_info::name<int[3]>());
		constexpr auto nameChar16 = to_str_view(meta::type_info::name<char16_t>());
		constexpr auto nameChar32 = to_str_view(meta::type_info::name<char32_t>());
		constexpr auto namePos = to_str_view(meta::type_info::name<Position>());
		constexpr auto nameEnum = to_str_view(meta::type_info::name<TypeInfoEnum>());
		constexpr auto nameUnion = to_str_view(meta::type_info::name<TypeInfoUnion>());
		constexpr auto nameTempl = to_str_view(meta::type_info::name<TypeInfoPair<int, unsigned int>>());

		static_assert(!nameInt.empty() && !nameUInt.empty());
		static_assert(nameInt != nameUInt);
		static_assert(nameChar != nameUChar);
		static_assert(nameChar != nameSChar);
		static_assert(nameDouble != nameLDouble);
		static_assert(nameIntPtr != nameFloatPtr);
		static_assert(nameInt != nameConstInt);
		static_assert(nameFloatArr != nameIntArr);
		static_assert(nameChar16 != nameChar32);
		static_assert(!namePos.empty() && !nameEnum.empty() && !nameUnion.empty() && !nameTempl.empty());

		static_assert(meta::type_info::hash<int>() != meta::type_info::hash<unsigned int>());
		static_assert(meta::type_info::hash<char>() != meta::type_info::hash<unsigned char>());
		static_assert(meta::type_info::hash<double>() != meta::type_info::hash<long double>());
		static_assert(meta::type_info::hash<int*>() != meta::type_info::hash<float*>());
		static_assert(meta::type_info::hash<int>() != meta::type_info::hash<const int>());
		static_assert(meta::type_info::hash<float[3]>() != meta::type_info::hash<int[3]>());

		CHECK(nameInt != nameUInt);
		CHECK(nameChar != nameUChar);
		CHECK(nameDouble != nameLDouble);
		CHECK(namePos == util::str_view("Position"));
		CHECK(meta::type_info::hash<int>() != meta::type_info::hash<unsigned int>());
#if defined(__cpp_char8_t)
		static_assert(meta::type_info::hash<char8_t>() != meta::type_info::hash<char>());
		CHECK(to_str_view(meta::type_info::name<char8_t>()) != nameChar);
#endif
	}

	SUBCASE("MSVC __FUNCSIG__ parser") {
		auto parseMsvc = [](const char* sig) constexpr {
			size_t len = 0;
			while (sig[len] != '\0')
				++len;
			return meta::detail::parse_type_name_msvc(std::span<const char>{sig, len});
		};

		constexpr auto mInt = parseMsvc("auto __cdecl gaia::meta::type_info::name<int>(void) noexcept");
		constexpr auto mUInt = parseMsvc("auto __cdecl gaia::meta::type_info::name<unsigned int>(void) noexcept");
		constexpr auto mSChar = parseMsvc("auto __cdecl gaia::meta::type_info::name<signed char>(void) noexcept");
		constexpr auto mUChar = parseMsvc("auto __cdecl gaia::meta::type_info::name<unsigned char>(void) noexcept");
		constexpr auto mDouble = parseMsvc("auto __cdecl gaia::meta::type_info::name<double>(void) noexcept");
		constexpr auto mLDouble = parseMsvc("auto __cdecl gaia::meta::type_info::name<long double>(void) noexcept");
		constexpr auto mI64 = parseMsvc("auto __cdecl gaia::meta::type_info::name<__int64>(void) noexcept");
		constexpr auto mU64 = parseMsvc("auto __cdecl gaia::meta::type_info::name<unsigned __int64>(void) noexcept");
		constexpr auto mIntPtr = parseMsvc("auto __cdecl gaia::meta::type_info::name<int *>(void) noexcept");
		constexpr auto mFloatPtr = parseMsvc("auto __cdecl gaia::meta::type_info::name<float *>(void) noexcept");
		constexpr auto mConstInt = parseMsvc("auto __cdecl gaia::meta::type_info::name<const int>(void) noexcept");
		constexpr auto mArr = parseMsvc("auto __cdecl gaia::meta::type_info::name<float [3]>(void) noexcept");
		constexpr auto mStruct =
				parseMsvc("auto __cdecl gaia::meta::type_info::name<struct gaia::ecs::EnfEntity>(void) noexcept");
		constexpr auto mLegacyStruct = parseMsvc("const char* __cdecl ecs::type_info::name<struct ecs::EnfEntity>(void)");
		constexpr auto mClass = parseMsvc("auto __cdecl gaia::meta::type_info::name<class MyClass>(void) noexcept");
		constexpr auto mEnum = parseMsvc("auto __cdecl gaia::meta::type_info::name<enum MyEnum>(void) noexcept");
		constexpr auto mUnion = parseMsvc("auto __cdecl gaia::meta::type_info::name<union MyUnion>(void) noexcept");
		constexpr auto mTempl =
				parseMsvc("auto __cdecl gaia::meta::type_info::name<struct Pair<struct A,class B>>(void) noexcept");
		constexpr auto mSpanRet =
				parseMsvc("class std::span<char const ,-1> __cdecl gaia::meta::type_info::name<struct Foo>(void) noexcept");
		constexpr auto mConstStruct =
				parseMsvc("auto __cdecl gaia::meta::type_info::name<const struct Foo>(void) noexcept");
		constexpr auto mStructPtr =
				parseMsvc("auto __cdecl gaia::meta::type_info::name<struct Foo *>(void) noexcept");
		constexpr auto mEmpty = parseMsvc("");
		constexpr auto mMalformed = parseMsvc("no angle brackets");
		constexpr auto mReversed = parseMsvc("><");

		static_assert(to_str_view(mInt) == util::str_view("int"));
		static_assert(to_str_view(mUInt) == util::str_view("unsigned int"));
		static_assert(to_str_view(mSChar) == util::str_view("signed char"));
		static_assert(to_str_view(mUChar) == util::str_view("unsigned char"));
		static_assert(to_str_view(mDouble) == util::str_view("double"));
		static_assert(to_str_view(mLDouble) == util::str_view("long double"));
		static_assert(to_str_view(mI64) == util::str_view("__int64"));
		static_assert(to_str_view(mU64) == util::str_view("unsigned __int64"));
		static_assert(to_str_view(mIntPtr) == util::str_view("int *"));
		static_assert(to_str_view(mFloatPtr) == util::str_view("float *"));
		static_assert(to_str_view(mConstInt) == util::str_view("const int"));
		static_assert(to_str_view(mArr) == util::str_view("float [3]"));
		static_assert(to_str_view(mStruct) == util::str_view("gaia::ecs::EnfEntity"));
		static_assert(to_str_view(mLegacyStruct) == util::str_view("ecs::EnfEntity"));
		static_assert(to_str_view(mClass) == util::str_view("MyClass"));
		static_assert(to_str_view(mEnum) == util::str_view("MyEnum"));
		static_assert(to_str_view(mUnion) == util::str_view("MyUnion"));
		static_assert(to_str_view(mTempl) == util::str_view("Pair<struct A,class B>"));
		static_assert(to_str_view(mSpanRet) == util::str_view("Foo"));
		static_assert(to_str_view(mConstStruct) == util::str_view("const struct Foo"));
		static_assert(to_str_view(mStructPtr) == util::str_view("Foo *"));
		static_assert(mEmpty.empty() && mMalformed.empty() && mReversed.empty());

		static_assert(hash_span(mInt) != hash_span(mUInt));
		static_assert(hash_span(mSChar) != hash_span(mUChar));
		static_assert(hash_span(mDouble) != hash_span(mLDouble));
		static_assert(hash_span(mIntPtr) != hash_span(mFloatPtr));
		static_assert(hash_span(mInt) != hash_span(mConstInt));
		static_assert(hash_span(mSpanRet) != hash_span(mConstStruct));

		CHECK(to_str_view(mInt) == util::str_view("int"));
		CHECK(to_str_view(mUInt) == util::str_view("unsigned int"));
		CHECK(hash_span(mInt) != hash_span(mUInt));
	}

	SUBCASE("GCC/Clang __PRETTY_FUNCTION__ parser") {
		auto parsePretty = [](const char* sig) constexpr {
			size_t len = 0;
			while (sig[len] != '\0')
				++len;
			return meta::detail::parse_type_name_pretty(std::span<const char>{sig, len});
		};

		constexpr auto pClang = parsePretty("static auto gaia::meta::type_info::name() [T = unsigned int]");
		constexpr auto pGcc = parsePretty("static constexpr auto gaia::meta::type_info::name() [with T = float [3]]");
		constexpr auto pMalformed = parsePretty("invalid signature");

		static_assert(to_str_view(pClang) == util::str_view("unsigned int"));
		static_assert(to_str_view(pGcc) == util::str_view("float [3]"));
		static_assert(pMalformed.empty());

		CHECK(to_str_view(pClang) == util::str_view("unsigned int"));
		CHECK(to_str_view(pGcc) == util::str_view("float [3]"));
	}
}

namespace {
	struct ReflEmpty {};
	struct ReflInner {
		float x, y, z;
	};
	struct ReflNonMovable {
		int v = 7;
		ReflNonMovable() = default;
		ReflNonMovable(const ReflNonMovable&) = delete;
		ReflNonMovable(ReflNonMovable&&) = delete;
	};
	struct ReflNonDef {
		int v;
		ReflNonDef(int x): v(x) {}
	};

	struct ReflArr1 {
		float v[3];
	};
	struct ReflArrBig {
		char buf[64];
	};
	struct ReflArr2D {
		float m[2][2];
	};
	struct ReflArrAndScalar {
		float v[3];
		int hp;
	};
	struct ReflNested {
		ReflInner a;
		int b;
	};
	struct ReflSArray {
		cnt::sarray<int, 3> a;
		float b;
	};
	struct ReflEmptyFirst {
		ReflEmpty e;
		int x;
	};
	struct ReflEmptyMid {
		int x;
		ReflEmpty e;
		int y;
	};
	struct ReflEmptyLast {
		int x;
		ReflEmpty e;
	};
	struct ReflNonMov {
		ReflNonMovable a;
		int b;
	};
	struct ReflNonDef2 {
		int x;
		int y;
		ReflNonDef2(int a, int b): x(a), y(b) {}
	};
	struct ReflNonDefNonMovable {
		int x;
		ReflNonDefNonMovable(int v): x(v) {}
		ReflNonDefNonMovable(const ReflNonDefNonMovable&) = delete;
		ReflNonDefNonMovable(ReflNonDefNonMovable&&) = delete;
	};
	struct ReflInnerNonDef {
		ReflNonDef a;
		int b;
	};
	struct ReflNonDef1 {
		ReflNonDef a;
	};
	struct ReflNonDefAndArr {
		ReflNonDef a;
		float v[3];
	};
	struct ReflArrAndNonDef {
		float v[3];
		ReflNonDef a;
	};
	struct ReflNonDefAndBigArr {
		ReflNonDef a;
		float v[64];
	};
	struct ReflBigArrAndNonDef {
		float v[64];
		ReflNonDef a;
	};
	struct ReflNonDef2AndArr {
		ReflNonDef2 a;
		float v[3];
	};
	struct ReflNonDefNonMovAndArr {
		ReflNonDefNonMovable a;
		float v[3];
	};
	struct ReflNestedNonDefAndScalar {
		ReflInnerNonDef in;
		int c;
	};
	struct ReflDefaultWithNonDef {
		int a = 0;
		ReflNonDef b = ReflNonDef(42);
	};
	struct ReflDefaultWithNonDefAndArr {
		int a = 0;
		ReflNonDef b = ReflNonDef(42);
		float v[3] = {};
	};
	struct ReflNonDefMixed1 {
		ReflEmpty e;
		ReflNonDef a;
	};
	struct ReflMax15 {
		int a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15;
	};
	struct ReflOver16 {
		int a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16;
	};
	struct Refl15PlusEmpty {
		int a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15;
		ReflEmpty e;
	};
	struct ReflNonDefOver16 {
		ReflNonDef a1;
		int a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16;
	};
} // namespace

TEST_CASE("meta::reflection - aggregate member count without brace elision") {
	static_assert(meta::struct_member_count<ReflEmpty>() == 0);
	static_assert(meta::struct_member_count<ReflArr1>() == 1);
	static_assert(meta::struct_member_count<ReflArrBig>() == 1);
	static_assert(meta::struct_member_count<ReflArr2D>() == 1);
	static_assert(meta::struct_member_count<ReflArrAndScalar>() == 2);
	static_assert(meta::struct_member_count<ReflNested>() == 2);
	static_assert(meta::struct_member_count<ReflSArray>() == 2);
	static_assert(meta::struct_member_count<ReflEmptyFirst>() == 2);
	static_assert(meta::struct_member_count<ReflEmptyMid>() == 3);
	static_assert(meta::struct_member_count<ReflEmptyLast>() == 2);
	static_assert(meta::struct_member_count<ReflNonMov>() == 2);
	static_assert(meta::struct_member_count<ReflNonDef1>() == 1);
	static_assert(meta::struct_member_count<ReflNonDefAndArr>() == 2);
	static_assert(meta::struct_member_count<ReflArrAndNonDef>() == 2);
	static_assert(meta::struct_member_count<ReflNonDefAndBigArr>() == 2);
	static_assert(meta::struct_member_count<ReflBigArrAndNonDef>() == 2);
	static_assert(meta::struct_member_count<ReflNonDef2AndArr>() == 2);
	static_assert(meta::struct_member_count<ReflNonDefNonMovAndArr>() == 2);
	static_assert(meta::struct_member_count<ReflNestedNonDefAndScalar>() == 2);
	static_assert(meta::struct_member_count<ReflDefaultWithNonDef>() == 2);
	static_assert(meta::struct_member_count<ReflDefaultWithNonDefAndArr>() == 3);
	static_assert(meta::struct_member_count<ReflNonDefMixed1>() == 2);
	static_assert(meta::struct_member_count<ReflMax15>() == 15);
	static_assert(meta::detail::struct_member_count_v<ReflOver16> == -1);
	static_assert(meta::detail::struct_member_count_v<Refl15PlusEmpty> == -1);
	static_assert(meta::detail::struct_member_count_v<ReflNonDefOver16> == -1);

	SUBCASE("each_member and struct_to_tuple bind C-array and nested aggregate members cleanly") {
		ReflArr1 a1{{1.5f, 2.5f, 3.5f}};
		uint32_t visits = 0;
		meta::each_member(a1, [&](auto& m) {
			static_assert(std::is_same_v<std::remove_reference_t<decltype(m)>, float[3]>);
			CHECK(m[0] == doctest::Approx(1.5f));
			CHECK(m[2] == doctest::Approx(3.5f));
			m[1] = 9.0f;
			++visits;
		});
		CHECK(visits == 1U);
		CHECK(a1.v[1] == doctest::Approx(9.0f));

		auto tupEmpty = meta::struct_to_tuple(ReflEmpty{});
		static_assert(std::is_same_v<decltype(tupEmpty), std::tuple<>>);
		(void)tupEmpty;

		auto tup1 = meta::struct_to_tuple(a1);
		static_assert(std::is_same_v<decltype(tup1), std::tuple<float*>>);
		CHECK(std::get<0>(tup1)[1] == doctest::Approx(9.0f));

		const ReflArr1 ca1 = a1;
		auto tup1Const = meta::struct_to_tuple(ca1);
		static_assert(std::is_same_v<decltype(tup1Const), std::tuple<const float*>>);
		CHECK(std::get<0>(tup1Const)[1] == doctest::Approx(9.0f));

		ReflArr2D a2{{{1.0f, 2.0f}, {3.0f, 4.0f}}};
		visits = 0;
		meta::each_member(a2, [&](auto& m) {
			static_assert(std::is_same_v<std::remove_reference_t<decltype(m)>, float[2][2]>);
			CHECK(m[1][1] == doctest::Approx(4.0f));
			++visits;
		});
		CHECK(visits == 1U);

		ReflArrAndScalar combined{{10.0f, 20.0f, 30.0f}, 42};
		auto tupCombined = meta::struct_to_tuple(combined);
		static_assert(std::is_same_v<decltype(tupCombined), std::tuple<float*, int>>);
		CHECK(std::get<0>(tupCombined)[2] == doctest::Approx(30.0f));
		CHECK(std::get<1>(tupCombined) == 42);
		meta::each_member(combined, [&](auto& arr, auto& hp) {
			static_assert(std::is_same_v<std::remove_reference_t<decltype(arr)>, float[3]>);
			static_assert(std::is_same_v<std::remove_reference_t<decltype(hp)>, int>);
			CHECK(arr[0] == doctest::Approx(10.0f));
			CHECK(arr[2] == doctest::Approx(30.0f));
			CHECK(hp == 42);
		});

		ReflMax15 m15{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
		auto tup15 = meta::struct_to_tuple(m15);
		static_assert(std::tuple_size_v<decltype(tup15)> == 15);
		CHECK(std::get<0>(tup15) == 1);
		CHECK(std::get<14>(tup15) == 15);

		ReflNested nested{{1.0f, 2.0f, 3.0f}, 99};
		meta::each_member(nested, [&](auto& inner, auto& b) {
			static_assert(std::is_same_v<std::remove_reference_t<decltype(inner)>, ReflInner>);
			CHECK(inner.z == doctest::Approx(3.0f));
			CHECK(b == 99);
		});
	}
}

TEST_CASE("core::rem_cvref_t strips cv-ref without decaying arrays or stripping pointers") {
	static_assert(std::is_same_v<core::rem_cvref_t<int>, int>);
	static_assert(std::is_same_v<core::rem_cvref_t<const int&>, int>);
	static_assert(std::is_same_v<core::rem_cvref_t<volatile int&&>, int>);
	static_assert(std::is_same_v<core::rem_cvref_t<const volatile int&>, int>);
	static_assert(std::is_same_v<core::rem_cvref_t<int* const&>, int*>);
	static_assert(std::is_same_v<core::rem_cvref_t<const int* const&>, const int*>);
	static_assert(std::is_same_v<core::rem_cvref_t<const float (&)[3]>, float[3]>);
	static_assert(std::is_same_v<core::rem_cvref_t<float (&)[2][2]>, float[2][2]>);
	CHECK(true);
}

TEST_CASE("A const span preserves the element type at both ends") {
	int values[] = {2, 4};
	const std::span<int> view(values, 2);
	static_assert(std::is_signed_v<std::span<int>::difference_type>);
	CHECK(core::find(view.begin(), view.end(), 4) == view.begin() + 1);
	CHECK(view[1] == 4);
}

static_assert(!core::is_pow2(0U));
static_assert(!core::is_pow2(INT32_MIN));
static_assert(!core::is_pow2(-2));
static_assert(core::is_pow2(1U << 31));

TEST_CASE("Container lookup dispatches to const member functions") {
	struct Lookup {
		int find(int key) const {
			return key;
		}
		int find_if(bool (*predicate)(int)) const {
			return predicate(7) ? 7 : 0;
		}
	};
	CHECK(core::find(Lookup{}, 3) == 3);
	CHECK(core::find_if(Lookup{}, [](int i) { return i == 7; }) == 7);
}

namespace {
	struct AddressProbe {
		int value;
		const AddressProbe* operator&() const = delete;
	};

	int address_function(int value) {
		return value;
	}
} // namespace

TEST_CASE("addressof supports cv-qualified objects, deleted operators and functions") {
	static constexpr AddressProbe values[] = {{42}};
#if GAIA_COMPILER_CLANG || GAIA_COMPILER_GCC || GAIA_COMPILER_MSVC
	static_assert(core::addressof(values[0]) == values);
#endif
	const volatile AddressProbe& ref = values[0];
	static_assert(std::is_same_v<decltype(core::addressof(ref)), const volatile AddressProbe*>);
	CHECK(core::addressof(ref) == values);
	static_assert(core::addressof(address_function) == &address_function);
}

TEST_CASE("addressof bypasses overloaded address operators") {
	struct Value {
		Value* operator&() {
			return nullptr;
		}
	};
	Value v;
	CHECK(core::addressof(v) != nullptr);
}

TEST_CASE("Delegates preserve returned references") {
	struct Value {
		int n = 1;
		int& get() {
			return n;
		}
	};
	Value value;
	util::delegate<int&()> call;
	call.bind<&Value::get>(value);
	call() = 42;
	CHECK(value.n == 42);
}

TEST_CASE("Sinks ignore null functions and moves from the same signal") {
	util::signal<void()> signal;
	util::sink sink(signal);
	sink.bind(nullptr, &signal);
	CHECK(signal.empty());
	sink.bind([](const void*) {});
	auto alias = sink;
	sink.move_from(alias);
	CHECK(signal.size() == 1);
	signal.emit();
}

TEST_CASE("Small alignment requests work with named and unnamed allocations") {
	for (size_t alignment = 1; alignment <= 16; alignment *= 2) {
		auto* p = mem::DefaultAllocator::alloc_alig(17, alignment);
		CHECK(p != nullptr);
		CHECK((uintptr_t)p % alignment == 0);
		mem::DefaultAllocator::free_alig(p);
		p = mem::DefaultAllocator::alloc_alig("small", 17, alignment);
		CHECK(p != nullptr);
		CHECK((uintptr_t)p % alignment == 0);
		mem::DefaultAllocator::free_alig("small", p);
	}
}

TEST_CASE("AoS storage respects over-aligned elements on the heap") {
	GAIA_MSVC_WARNING_PUSH()
	GAIA_MSVC_WARNING_DISABLE(4324)
	struct alignas(64) Value {
		int n;
	};
	GAIA_MSVC_WARNING_POP()
	cnt::darray<Value> dynamic;
	cnt::darray_ext<Value, 2> extended;
	for (uint32_t n = 3; n < 20; ++n) {
		dynamic.resize(n);
		extended.resize(n);
		CHECK((uintptr_t)dynamic.data() % alignof(Value) == 0);
		CHECK((uintptr_t)extended.data() % alignof(Value) == 0);
	}
}

TEST_CASE("StackAllocator handles exact fits, excessive counts and wide alignment") {
	mem::StackAllocator<16> exact;
	CHECK(exact.alloc<int>(0) == nullptr);
	CHECK(exact.alloc<uint64_t>(UINT32_MAX / 8 + 1) == nullptr);
	CHECK(exact.alloc<uint8_t>(9) == nullptr);
	CHECK(exact.alloc<uint8_t>(8) != nullptr);
	CHECK(exact.alloc<uint8_t>(1) == nullptr);

	GAIA_MSVC_WARNING_PUSH()
	GAIA_MSVC_WARNING_DISABLE(4324)
	struct alignas(512) Wide {
		unsigned* destroyed = nullptr;
		~Wide() {
			++*destroyed;
		}
	};
	GAIA_MSVC_WARNING_POP()
	unsigned destroyed = 0;
	alignas(512) mem::StackAllocator<2048> stack;
	auto* wide = stack.alloc<Wide>(2);
	CHECK(wide != nullptr);
	CHECK((uintptr_t)wide % alignof(Wide) == 0);
	wide[0].destroyed = wide[1].destroyed = &destroyed;
	auto* next = stack.alloc<int>(1);
	CHECK(next != nullptr);
	CHECK((uintptr_t)next >= (uintptr_t)(wide + 2));
	stack.free(next, 1);
	stack.free((void*)wide, 2);
	CHECK(destroyed == 2);

	struct alignas(256) Aligned {
		char bytes[256];
	};
	auto* first = stack.alloc<char>(3);
	auto* aligned = stack.alloc<Aligned>(1);
	CHECK(aligned != nullptr);
	CHECK((uintptr_t)aligned % alignof(Aligned) == 0);
	stack.free(aligned, 1);
	stack.free((void*)first, 3);
	auto* again = stack.alloc<Wide>(2);
	CHECK(again == wide);
	again[0].destroyed = again[1].destroyed = &destroyed;
	CHECK(stack.alloc<char>(1) != nullptr);
	stack.reset();
	CHECK(destroyed == 4);
}

TEST_CASE("Owned strings accept subviews across resize") {
	util::str s("abcdef");
	s.assign(s.data() + 1, 4);
	CHECK(s.view() == util::str_view("bcde"));
	s.append(s.view());
	CHECK(s.view() == util::str_view("bcdebcde"));
	s.append(s.data() + 2, 6);
	CHECK(s.view() == util::str_view("bcdebcdedebcde"));
	s.assign(s.view());
	CHECK(s.size() == 14);
}

namespace {
	template <typename T>
	struct AllocatorCategoryWithALongDescriptiveName {};
} // namespace

TEST_CASE("PagedAllocator bounds profiler names for long types") {
	using A = AllocatorCategoryWithALongDescriptiveName<int>;
	using B = AllocatorCategoryWithALongDescriptiveName<AllocatorCategoryWithALongDescriptiveName<A>>;
	using C = AllocatorCategoryWithALongDescriptiveName<AllocatorCategoryWithALongDescriptiveName<B>>;
	using D = AllocatorCategoryWithALongDescriptiveName<AllocatorCategoryWithALongDescriptiveName<C>>;
	CHECK(meta::type_info::name<D>().size() > 256);
	auto& arena = mem::PagedAllocator<D>::get();
	auto* block = arena.alloc(0);
	arena.free(block);
	arena.flush();
}

#if GAIA_ASSERT_ENABLED && GAIA_ECS_TEST_HOOKS && !GAIA_ALLOC_ARENA_LOCK
TEST_CASE("Nested arena checks retain ownership until the outer scope exits") {
	using Guard = mem::detail::ArenaLock;
	const auto before = Guard::test_violations();
	const Guard outer;
	{
		const Guard inner;
	}
	std::thread other([]() { const Guard overlap; });
	other.join();
	CHECK(Guard::test_violations() == before + 1);
}
#endif

TEST_CASE("AoS transfers support construction without assignment or a default constructor") {
	struct Value {
		int n;
		explicit Value(int v): n(v) {}
		Value(const Value& v): n(v.n) {}
		Value(Value&& v) noexcept: n(v.n) {}
		Value& operator=(const Value&) = delete;
		Value& operator=(Value&&) = delete;
	};
	Value a(3), b(7);
	mem::detail::copy_element_aos(&a, &b, 0, 0);
	CHECK(a.n == 7);
	mem::raw_data_holder<Value, sizeof(Value)> bytes;
	auto* raw = (Value*)(void*)(uint8_t*)bytes;
	mem::detail::copy_ctor_element_aos(raw, &a, 0, 0);
	CHECK(raw->n == 7);
	core::call_dtor(raw);
	mem::detail::move_ctor_element_aos(raw, &a, 0, 0);
	mem::detail::move_element_aos(&b, raw, 0, 0);
	CHECK(b.n == 7);
	core::call_dtor(raw);
}

TEST_CASE("swap_elements supports elements in the same allocation") {
	int a[] = {1, 2};
	auto* bytes = (uint8_t*)a;
	mem::swap_elements<int>(bytes, bytes, 0, 1, 2, 2);
	mem::swap_elements<int>(bytes, bytes, 1, 1, 2, 2);
	CHECK(a[0] == 2);
	CHECK(a[1] == 1);

	struct AssignmentOnly {
		int value = 0;
		AssignmentOnly() = default;
		AssignmentOnly(const AssignmentOnly&) = delete;
		AssignmentOnly& operator=(const AssignmentOnly&) = default;
	};
	AssignmentOnly pair[2];
	pair[0].value = 42;
	mem::swap_elements<AssignmentOnly>((uint8_t*)pair, (uint8_t*)pair, 0, 1, 2, 2);
	CHECK(pair[0].value == 0);
	CHECK(pair[1].value == 42);
}

TEST_CASE("Fast shifts stay inside the same half-open AoS and SoA range") {
	int a[] = {0, 1, 2, 3, 4};
	mem::shift_elements_right_fast<int>((uint8_t*)a, 5, 0, 1, 5);
	for (int i = 1; i < 5; ++i)
		CHECK(a[i] == i - 1);
	mem::shift_elements_left_fast<int>((uint8_t*)a, 5, 1, UINT32_MAX, 5);
	CHECK(a[4] == 3);
	util::str words[] = {util::str("a"), util::str("b"), util::str("c"), util::str("d")};
	mem::shift_elements_right_fast<util::str>((uint8_t*)words, 4, 0, 1, 4);
	CHECK(words[1] == "a");
	CHECK(words[2] == "b");
	CHECK(words[3] == "c");
	cnt::darray_soa<PagedSoAItem> items;
	items.resize(6);
	GAIA_FOR(6) items[i] = PagedSoAItem{i, i};
	mem::shift_elements_right_fast<PagedSoAItem>((uint8_t*)items.data(), 5, 0, 2, items.capacity());
	CHECK(((PagedSoAItem)items[4]).id == 2);
	CHECK(((PagedSoAItem)items[5]).id == 5);
}

TEST_CASE("Empty erase ranges preserve elements, including at end") {
	auto check = [](auto& a) {
		CHECK(a.erase(a.end(), a.end()) == a.end());
		a.resize(2);
		CHECK(a.erase(a.begin(), a.begin()) == a.begin());
		CHECK(a.erase(a.end(), a.end()) == a.end());
		CHECK(a.size() == 2);
	};
	cnt::darray<cnt::darray<int>> a;
	cnt::darray_ext<int, 4> b;
	cnt::sarray_ext<int, 4> c;
	cnt::darray_soa<PagedSoAItem> d;
	cnt::darray_ext_soa<PagedSoAItem, 4> e;
	cnt::sarray_ext_soa<PagedSoAItem, 4> f;
	check(a);
	a[0].push_back(3);
	a.erase(a.begin(), a.begin());
	CHECK(a[0].size() == 1);
	check(b);
	check(c);
	check(d);
	check(e);
	check(f);
}

TEST_CASE("Range constructors accept Gaia reverse iterators") {
	const cnt::sarray<int, 2> a{3, 5};
	const auto first = a.rbegin();
	const auto last = a.rend();
	CHECK(cnt::darray<int>(first, last).front() == 5);
	CHECK((cnt::darray_ext<int, 1>(first, last).front() == 5));
	CHECK((cnt::sarray<int, 2>(first, last).front() == 5));
	CHECK((cnt::sarray_ext<int, 2>(first, last).front() == 5));
	CHECK((cnt::sringbuffer<int, 2>(first, last).front() == 5));

	cnt::sarray<PagedSoAItem, 2> rows{PagedSoAItem{1, 2}, PagedSoAItem{3, 4}};
	const auto from = rows.rbegin();
	const auto to = rows.rend();
	const cnt::darray_soa<PagedSoAItem> d(from, to);
	const cnt::darray_ext_soa<PagedSoAItem, 1> de(from, to);
	const cnt::sarray_soa<PagedSoAItem, 2> s(from, to);
	const cnt::sarray_ext_soa<PagedSoAItem, 2> se(from, to);
	CHECK(d[0].id == 3);
	CHECK(de[0].id == 3);
	CHECK(s[0].id == 3);
	CHECK(se[0].id == 3);
}

TEST_CASE("Built-in array conversions select distinct container families") {
	const int a[] = {2, 3};
	CHECK(cnt::to_array(a)[1] == 3);
	CHECK(cnt::to_sarray(a).size() == 2);
	CHECK(cnt::to_darray_ext(a)[0] == 2);
	CHECK(cnt::to_sringbuffer(a).size() == 2);
	const PagedSoAItem rows[] = {{1, 2}, {3, 4}};
	CHECK(cnt::to_array_soa(rows).size() == 2);
	CHECK(cnt::to_sarray_soa(rows).size() == 2);
	CHECK(cnt::to_darray_ext_soa(rows).size() == 2);
}

namespace {
	struct PaddedArrayRow {
		GAIA_LAYOUT(SoA);
		uint32_t key;
		uint8_t tag;
	};
} // namespace

TEST_CASE("Extended dynamic arrays can grow past their inline capacity") {
	cnt::darray_ext<int, 2> a;
	cnt::darray_ext_soa<PagedSoAItem, 2> b;
	a.resize(8);
	b.resize(8);
	CHECK(a.max_size() >= a.size());
	CHECK(b.max_size() >= b.size());
	CHECK(a.max_size() == cnt::darray<int>{}.max_size());
	CHECK(b.max_size() == cnt::darray_soa<PagedSoAItem>{}.max_size());
	constexpr uint64_t maxBytes = PTRDIFF_MAX < UINT32_MAX ? PTRDIFF_MAX : UINT32_MAX;
	CHECK(a.max_size() == maxBytes / sizeof(int));
	CHECK(cnt::darray<char>{}.max_size() == (uint32_t)INT32_MAX);

	const auto limit = cnt::darray_ext_soa<PaddedArrayRow, 4>{}.max_size();
	auto bytes = [](uint64_t n) {
		constexpr uint64_t mask = 15;
		return ((n * 4 + mask) & ~mask) + ((n + mask) & ~mask);
	};
	CHECK(bytes(limit) <= maxBytes);
	CHECK(bytes((uint64_t)limit + 1) > maxBytes);
	CHECK(limit == cnt::darray_soa<PaddedArrayRow>{}.max_size());
	CHECK(cnt::detail::append_capacity(limit - 1, limit) == limit);
	CHECK(cnt::detail::append_capacity(INT32_MAX - 1, INT32_MAX) == (uint32_t)INT32_MAX);
	CHECK(cnt::detail::resize_capacity(cnt::ResizePolicy::Scale, limit - 5, limit - 2, limit) == limit);
	ser::ser_buffer_binary buffer;
	buffer.reserve((uint32_t)INT32_MAX + 1);
	CHECK(buffer.failed());
	buffer.reset();
	GAIA_FOR(a.size()) a[i] = (int)i;
	ser::save(buffer, a);
	buffer.seek(0);
	cnt::darray_ext<int, 2> loaded;
	ser::load(buffer, loaded);
	CHECK_FALSE(buffer.failed());
	CHECK(loaded == a);
	buffer.reset();
	ser::save(buffer, a.max_size() + 1U);
	buffer.seek(0);
	ser::load(buffer, loaded);
	CHECK(buffer.failed());
	CHECK(loaded == a);
}

TEST_CASE("SoA iterators read values and front writes through the view") {
	auto check = [](auto& a) {
		a.front() = PagedSoAItem{7, 11};
		CHECK(a.begin()->id == 7);
		CHECK(a.begin()[0].data == 11);
		const auto& c = a;
		CHECK(c.begin()->id == 7);
		CHECK(c.end()[-2].data == 11);
	};
	cnt::darray_soa<PagedSoAItem> a(2);
	cnt::darray_ext_soa<PagedSoAItem, 4> b(2);
	cnt::sarray_soa<PagedSoAItem, 2> c;
	cnt::sarray_ext_soa<PagedSoAItem, 4> d(2);
	check(a);
	check(b);
	check(c);
	check(d);
}

#if GAIA_USE_MEM_SANI
TEST_CASE("Dynamic array annotations track fresh capacity and inline transitions") {
	auto check = [](auto& a) {
		a.reserve(8);
		CHECK(__asan_address_is_poisoned(a.data()) != 0);
		a.resize(2);
		CHECK(__asan_address_is_poisoned(a.data()) == 0);
		CHECK(__asan_address_is_poisoned((uint8_t*)a.data() + 8) != 0);
		a.clear();
		CHECK(__asan_address_is_poisoned(a.data()) != 0);
	};
	cnt::darray<int> a;
	cnt::darray_soa<PagedSoAItem> b;
	cnt::darray_ext<int, 8> c;
	cnt::darray_ext_soa<PagedSoAItem, 8> d;
	check(a);
	check(b);
	check(c);
	check(d);
	auto* initial = d.data();
	GAIA_FOR(9) d.push_back(PagedSoAItem{i, i});
	CHECK(__asan_address_is_poisoned(initial) == 0);
	auto moved = GAIA_MOV(d);
	CHECK(__asan_address_is_poisoned(d.data()) != 0);
	CHECK(moved.size() == 9);
	cnt::darray_soa<PagedSoAItem> fresh;
	fresh.push_back(PagedSoAItem{1, 2});
	CHECK(__asan_address_is_poisoned((uint8_t*)fresh.data() + 4) != 0);
}
#endif

TEST_CASE("ilist restores a recycled slot index without a creation context") {
	cnt::ilist<ListItem, ListHandle> list;
	const auto h = list.alloc();
	(void)list.free(h);
	const auto next = list.alloc();
	CHECK(list[next.id()].idx == next.id());
	CHECK(next.gen() == h.gen() + 1);
}

TEST_CASE("Kept payloads remain constructed but cannot be visited or looked up") {
	cnt::paged_ilist<ListItem, ListHandle> list;
	const auto h = list.alloc();
	list[h.id()].value = 12;
	list.free_keep_live(h);
	CHECK_FALSE(list.has(h.id()));
	CHECK_FALSE(list.has(list.handle(h.id())));
	CHECK(list.begin() == list.end());
	CHECK(list.payload_unsafe(h.id()).value == 12);
	const auto next = list.alloc();
	CHECK(next.id() == h.id());
	CHECK(list.has(next));
	CHECK(list[next.id()].value == 0);
}

TEST_CASE("Paged list restores sparse free chains independently of record order") {
	struct ZeroHandle: ListHandle {
		using ListHandle::ListHandle;
		ZeroHandle(): ListHandle(0, 0) {}
		ZeroHandle(ListHandle h): ListHandle(h) {}
	};
	cnt::paged_ilist<ListItem, ZeroHandle> list;
	list.add_free(2, 1, 4);
	list.add_free(8, 2, ListHandle::IdMask);
	list.add_live(ListItem(0, 7));
	list.add_free(4, 3, 8);
	list.add_free(4, 5, 8);
	list.validate();
	CHECK(list.get_next_free_item() == 2);
	CHECK(list.get_free_items() == 3);
	CHECK(list.item_count() == 1);
	list.add_live(ListItem(4, 9));
	CHECK(list.next_free(2) == 8);
	list.validate();
	CHECK(list.alloc() == ListHandle(2, 1));
	CHECK(list.alloc() == ListHandle(8, 2));
	CHECK(list.get_free_items() == 0);
	CHECK(list.item_count() == 4);
}

TEST_CASE("util::str - inequality") {
	util::str a("gaia");
	util::str b("ecs");
	CHECK_FALSE(a != "gaia");
	CHECK(a != "ecs");
	CHECK_FALSE(a != util::str_view("gaia"));
	CHECK(a != util::str_view("ecs"));
	CHECK_FALSE(a != a);
	CHECK(a != b);
}

struct NonConstFindIfNotContainer {
	int data[3]{2, 4, 5};
	const int* begin() const {
		return data;
	}
	const int* end() const {
		return data + 3;
	}
	template <typename Pred>
	int* find_if_not(Pred) {
		return data;
	}
};

TEST_CASE("Core - find_if and find_if_not on raw pointers") {
	// Raw pointers have no ::iterator_category member typedef
	const int vals[] = {1, 2, 3, 4};
	const auto* pFound = core::find_if(vals, vals + 4, [](int v) {
		return v == 3;
	});
	CHECK(pFound == vals + 2);
	const auto* pNotFound = core::find_if_not(vals, vals + 4, [](int v) {
		return v < 3;
	});
	CHECK(pNotFound == vals + 2);
}

TEST_CASE("Core - find_if_not const container fallback") {
	// Container with only non-const find_if_not member should fall back cleanly on const ref
	const NonConstFindIfNotContainer c{};
	const auto* pOdd = core::find_if_not(c, [](int v) {
		return (v % 2) == 0;
	});
	CHECK(pOdd == c.data + 2);
}

TEST_CASE("Core - swap_erase with move-only values") {
	// swap_erase / swap_erase_unsafe must move rather than copy
	struct MoveOnlyVal {
		int v = 0;
		MoveOnlyVal() = default;
		explicit MoveOnlyVal(int x): v(x) {}
		MoveOnlyVal(const MoveOnlyVal&) = delete;
		MoveOnlyVal& operator=(const MoveOnlyVal&) = delete;
		MoveOnlyVal(MoveOnlyVal&& other) noexcept: v(other.v) {
			other.v = -1;
		}
		MoveOnlyVal& operator=(MoveOnlyVal&& other) noexcept {
			v = other.v;
			other.v = -1;
			return *this;
		}
	};
	cnt::darray<MoveOnlyVal> arr;
	arr.push_back(MoveOnlyVal(10));
	arr.push_back(MoveOnlyVal(20));
	arr.push_back(MoveOnlyVal(30));
	core::swap_erase(arr, 0);
	CHECK(arr.size() == 2);
	CHECK(arr[0].v == 30);
	CHECK(arr[1].v == 20);
	core::swap_erase_unsafe(arr, 0);
	CHECK(arr.size() == 1);
	CHECK(arr[0].v == 20);
}

TEST_CASE("Core - get_args_size on empty tuple") {
	constexpr unsigned emptySize = core::get_args_size(std::tuple<>{});
	CHECK(emptySize == 0U);
}

TEST_CASE("meta::reflection - default-initialized and explicit-default members") {
	struct NonDefault {
		int x;
		explicit NonDefault(int v): x(v) {}
	};
	struct ExplicitDefault {
		int y = 0;
		explicit ExplicitDefault() = default;
	};
	struct AggWithDefaultInit {
		int a = 1;
		NonDefault b{2};
	};
	struct AggWithExplicitDefault {
		int a = 1;
		ExplicitDefault b;
		int c = 3;
	};

	CHECK(meta::struct_member_count<AggWithDefaultInit>() == 2);
	CHECK(meta::struct_member_count<AggWithExplicitDefault>() == 3);
}

TEST_CASE("SmallBlockAllocator - delete nullptr") {
	struct SmallObj {
		GAIA_USE_SMALLBLOCK(SmallObj)
		int v = 0;
	};
	SmallObj* pNull = nullptr;
	delete pNull;
	SmallObj* pArrNull = nullptr;
	delete[] pArrNull;
	CHECK(true);
}

TEST_CASE("Containers - SoA views and resize") {
	SUBCASE("const_pointer and view size") {
		static_assert(std::is_same_v<cnt::sarray_soa<PositionSoA, 4>::const_pointer, const PositionSoA*>);

		cnt::sarray_ext_soa<PositionSoA, 8> sesoa;
		sesoa.push_back({1.0f, 2.0f, 3.0f});
		sesoa.push_back({4.0f, 5.0f, 6.0f});
		CHECK(sesoa.view<0>().size() == 2);
		CHECK(sesoa.view_mut<0>().size() == 2);
	}

	SUBCASE("darray_soa resize shrink and grow") {
		cnt::darray_soa<PositionSoA> dsoa;
		dsoa.reserve(16);
		dsoa.push_back({1.0f, 2.0f, 3.0f});
		dsoa.push_back({4.0f, 5.0f, 6.0f});
		CHECK(dsoa.view<0>().size() == 2);
		CHECK(dsoa.view_mut<0>().size() == 2);
		dsoa.resize(1, PositionSoA{9.0f, 9.0f, 9.0f});
		CHECK(dsoa.size() == 1);
		CHECK(PositionSoA(dsoa[0]).x == 1.0f);
		const PositionSoA seed0 = dsoa[0];
		dsoa.resize(20, seed0);
		CHECK(dsoa.size() == 20);
		const PositionSoA last0 = dsoa[19];
		CHECK(last0.x == 1.0f);
		CHECK(last0.y == 2.0f);
		CHECK(last0.z == 3.0f);
	}

	SUBCASE("darray_ext_soa resize grow") {
		cnt::darray_ext_soa<PositionSoA, 4> desoa;
		desoa.push_back({7.0f, 8.0f, 9.0f});
		CHECK(desoa.view<0>().size() == 1);
		CHECK(desoa.view_mut<0>().size() == 1);
		const PositionSoA seed1 = desoa[0];
		desoa.resize(12, seed1);
		CHECK(desoa.size() == 12);
		const PositionSoA last1 = desoa[11];
		CHECK(last1.x == 7.0f);
		CHECK(last1.z == 9.0f);
	}
}

TEST_CASE("Meta - reflection member count and visitor bounds") {
	struct SmallAgg {
		int a;
		float b;
	};
	struct TooManyMembers {
		int m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15;
	};

	static_assert(meta::struct_member_count<SmallAgg>() == 2);
	static_assert(meta::detail::struct_member_count_v<TooManyMembers> == -1);

	SmallAgg s{3, 4.5f};
	const auto tup = meta::struct_to_tuple(s);
	CHECK(std::get<0>(tup) == 3);
	CHECK(std::get<1>(tup) == 4.5f);

	int visitedA = 0;
	float visitedB = 0.0f;
	meta::each_member(s, [&](int a, float b) {
		visitedA = a;
		visitedB = b;
	});
	CHECK(visitedA == 3);
	CHECK(visitedB == 4.5f);
}

TEST_CASE("Containers - empty darray_soa view and view_mut") {
	cnt::darray_soa<PositionSoA> emptyArr;
	CHECK(emptyArr.view<0>().empty());
	CHECK(emptyArr.view_mut<0>().empty());
	CHECK(emptyArr.view<1>().empty());
	CHECK(emptyArr.view_mut<2>().empty());

	emptyArr.push_back({1.0f, 2.0f, 3.0f});
	CHECK(emptyArr.view<0>().size() == 1);
	CHECK(emptyArr.view<0>()[0] == 1.0f);
	emptyArr.clear();
	CHECK(emptyArr.view<0>().empty());
	CHECK(emptyArr.view_mut<0>().empty());
}

TEST_CASE("Containers - sringbuffer pop_front and pop_back move elements") {
	struct MoveOnlyVal {
		uint32_t v = 0;
		MoveOnlyVal() = default;
		explicit MoveOnlyVal(uint32_t val): v(val) {}
		MoveOnlyVal(const MoveOnlyVal&) = delete;
		MoveOnlyVal& operator=(const MoveOnlyVal&) = delete;
		MoveOnlyVal(MoveOnlyVal&& other) noexcept: v(other.v) {
			other.v = 0;
		}
		MoveOnlyVal& operator=(MoveOnlyVal&& other) noexcept {
			v = other.v;
			other.v = 0;
			return *this;
		}
	};

	cnt::sringbuffer<MoveOnlyVal, 4> rb;
	rb.push_back(MoveOnlyVal(10U));
	rb.push_back(MoveOnlyVal(20U));
	rb.push_back(MoveOnlyVal(30U));

	MoveOnlyVal frontOut;
	rb.pop_front(frontOut);
	CHECK(frontOut.v == 10U);
	CHECK(rb.size() == 2);

	MoveOnlyVal backOut;
	rb.pop_back(backOut);
	CHECK(backOut.v == 30U);
	CHECK(rb.size() == 1);
}
TEST_CASE("Memory - PagedAllocator alloc and free") {
	struct PagedAllocTestTag {};
	auto& alloc = mem::PagedAllocator<PagedAllocTestTag, 64>::get();
	void* p0 = alloc.alloc(64);
	void* p1 = alloc.alloc(64);
	CHECK(p0 != nullptr);
	CHECK(p1 != nullptr);
	CHECK(p0 != p1);
	alloc.free(p0);
	alloc.free(p1);
	alloc.flush();
}
TEST_CASE("Signals - unbind preserves listener order") {
	struct Listener {
		uint32_t id = 0;
		void on_emit(cnt::darr<uint32_t>& out) {
			out.push_back(id);
		}
	};

	Listener l1{1};
	Listener l2{2};
	Listener l3{3};
	Listener l4{4};

	util::signal<void(cnt::darr<uint32_t>&)> sig;
	util::sink<void(cnt::darr<uint32_t>&)> sink{sig};
	sink.bind<&Listener::on_emit>(l1);
	sink.bind<&Listener::on_emit>(l2);
	sink.bind<&Listener::on_emit>(l3);
	sink.bind<&Listener::on_emit>(l4);

	sink.unbind<&Listener::on_emit>(l1);
	cnt::darr<uint32_t> order1;
	sig.emit(order1);
	CHECK(order1.size() == 3);
	CHECK(order1[0] == 2);
	CHECK(order1[1] == 3);
	CHECK(order1[2] == 4);

	sink.unbind(&l2);
	cnt::darr<uint32_t> order2;
	sig.emit(order2);
	CHECK(order2.size() == 2);
	CHECK(order2[0] == 3);
	CHECK(order2[1] == 4);
}
TEST_CASE("Config - CheckEndianess and GAIA_ASSERT in if-else") {
	CHECK(gaia::CheckEndianess());
	static_assert(GAIA_CACHELINE_SIZE >= 32);

	int branch = 0;
	const bool takeFirst = false;
	if (takeFirst)
		GAIA_ASSERT(true);
	else
		branch = 1;
	CHECK(branch == 1);

	if (takeFirst)
		GAIA_ASSERT2(true, "branch check");
	else
		branch = 2;
	CHECK(branch == 2);
}

TEST_CASE("Core - StringLookupKey equality and constexpr calculate_hash64 parity") {
	// 1. StringLookupKey equality covers empty/null, equal, hash-mismatch, length-mismatch, and content-mismatch.
	{
		const core::StringLookupKey emptyDefaultA;
		const core::StringLookupKey emptyDefaultB;
		CHECK(emptyDefaultA == emptyDefaultB);
		CHECK_FALSE(emptyDefaultA != emptyDefaultB);

		const core::StringLookupKey emptyNull(nullptr, 0U, 0U);
		const core::StringLookupKey emptyLit("", 0U, 0U);
		CHECK(emptyNull == emptyLit);
		CHECK_FALSE(emptyNull != emptyLit);

		const char s1[] = "gaia::ecs::ComponentTypeAlpha_0123456789_0123456789";
		const char s2[] = "gaia::ecs::ComponentTypeAlpha_0123456789_0123456789";
		const char s3[] = "gaia::ecs::ComponentTypeAlpha_0123456789_0123456780";
		const uint32_t len = (uint32_t)(sizeof(s1) - 1U);

		const core::StringLookupKey k1(s1, len, 0U);
		const core::StringLookupKey k2(s2, len, 0U);
		const core::StringLookupKey k3(s3, len, 0U);
		CHECK(k1 == k2);
		CHECK_FALSE(k1 != k2);
		CHECK(k1 != k3);

		// Forced hash collision with different lengths and different contents.
		const core::StringLookupKey forcedSameHashShort(s1, len - 1U, 0U, core::StringLookupKey::LookupHash{k1.hash()});
		const core::StringLookupKey forcedSameHashDiff(s3, len, 0U, core::StringLookupKey::LookupHash{k1.hash()});
		CHECK_FALSE(k1 == forcedSameHashShort);
		CHECK_FALSE(k1 == forcedSameHashDiff);
	}

	// 2. Constexpr calculate_hash64 matches runtime across tail lengths 0..15 and long strings.
	{
		constexpr char sample[] = "0123456789abcdef_extra_payload_for_block_hashing";
		constexpr uint64_t h0 = core::calculate_hash64(sample, 0U);
		constexpr uint64_t h1 = core::calculate_hash64(sample, 1U);
		constexpr uint64_t h7 = core::calculate_hash64(sample, 7U);
		constexpr uint64_t h8 = core::calculate_hash64(sample, 8U);
		constexpr uint64_t h15 = core::calculate_hash64(sample, 15U);
		constexpr uint64_t hFull = core::calculate_hash64(sample);

		const char* runtimePtr = sample;
		CHECK(h0 == core::calculate_hash64(runtimePtr, 0U));
		CHECK(h1 == core::calculate_hash64(runtimePtr, 1U));
		CHECK(h7 == core::calculate_hash64(runtimePtr, 7U));
		CHECK(h8 == core::calculate_hash64(runtimePtr, 8U));
		CHECK(h15 == core::calculate_hash64(runtimePtr, 15U));
		CHECK(hFull == core::calculate_hash64(runtimePtr, (uint64_t)(sizeof(sample) - 1U)));

		// Known Murmur2A reference values when compiled with GAIA_ECS_HASH_MURMUR2A.
#if GAIA_ECS_HASH == GAIA_ECS_HASH_MURMUR2A
		constexpr uint64_t refEmpty = core::detail::murmur2a::hash_murmur2a_64_ct("", 0U, core::detail::murmur2a::seed_64_const);
		constexpr uint64_t refHello =
				core::detail::murmur2a::hash_murmur2a_64_ct("hello world!", 12U, core::detail::murmur2a::seed_64_const);
		CHECK(refEmpty == h0);
		CHECK(refHello == core::calculate_hash64("hello world!", 12U));
#endif
	}
}
