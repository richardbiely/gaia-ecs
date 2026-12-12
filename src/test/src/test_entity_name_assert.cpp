#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(GAIA_TEST_ENTITY_NAME_RELEASE)
	// The release target checks what a build without asserts does.
	#undef GAIA_DISABLE_ASSERTS
	#define GAIA_DISABLE_ASSERTS 1
#else
	#define GAIA_ASSERT_ENABLED 1
//! Text of the assertion the running scenario expects, or nullptr when no assertion may fire.
static const char* expectedAssertion = nullptr;

//! Distinguishes the intended misuse assertion from setup failures and unrelated assertions.
[[noreturn]] static void entity_name_assert(const char* expression) {
	std::fprintf(stderr, "Entity name assertion: %s\n", expression);
	const bool expected = expectedAssertion != nullptr && std::strstr(expression, expectedAssertion) != nullptr;
	std::exit(expected ? 86 : 87);
}
	#define GAIA_ASSERT(condition)                                                                                       \
		{                                                                                                                  \
			GAIA_MSVC_WARNING_PUSH()                                                                                         \
			GAIA_MSVC_WARNING_DISABLE(4127)                                                                                  \
			if (!(condition))                                                                                                \
				entity_name_assert(#condition);                                                                                \
			GAIA_MSVC_WARNING_POP()                                                                                          \
		}
	#define GAIA_ASSERT2(condition, message) GAIA_ASSERT(condition)
#endif
#include <gaia.h>

using namespace gaia;

//! Longest test string. Longer than any limit Gaia puts on entity names.
static constexpr uint32_t MaxTestLength = 1024;

//! Fills \a buffer with \a len characters, none of them '.', followed by the terminator.
//! \param buffer Output buffer of at least \a len + 1 characters.
//! \param len Number of characters before the terminator.
//! \param first First character, so strings of the same length can differ.
static void fill_name(char* buffer, uint32_t len, char first) {
	GAIA_FOR(len) buffer[i] = (char)('a' + (i % 26));
	if (len > 0)
		buffer[0] = first;
	buffer[len] = 0;
}

//! Checks \a value holds exactly the first \a len characters of \a text.
static bool view_equals(util::str_view value, const char* text, uint32_t len) {
	return value.size() == len && std::memcmp(value.data(), text, len) == 0;
}

int main(int argc, char** argv) {
	if (argc != 2)
		return 2;
	const auto is = [&](const char* mode) {
		return std::strcmp(argv[1], mode) == 0;
	};

	constexpr uint32_t MaxLen = ecs::ComponentCacheItem::MaxNameLength;
	static char text[MaxTestLength + 1];

	ecs::World world;
	const auto entity = world.add();

#if !defined(GAIA_TEST_ENTITY_NAME_RELEASE)
	// The longest valid name and alias are accepted whether the length is passed or measured.
	if (is("valid")) {
		fill_name(text, MaxLen - 1, 'n');
		world.name(entity, text);
		if (!view_equals(world.name(entity), text, MaxLen - 1) || world.get(text) != entity)
			return 3;
		world.name(entity, nullptr);
		world.name_raw(entity, text, MaxLen - 1);
		if (!view_equals(world.name(entity), text, MaxLen - 1) || world.get(text, MaxLen - 1) != entity)
			return 4;

		static char aliasText[MaxTestLength + 1];
		fill_name(aliasText, MaxLen - 1, 'a');
		if (!world.alias(entity, aliasText) || !view_equals(world.alias(entity), aliasText, MaxLen - 1) ||
				world.alias(aliasText) != entity)
			return 5;
		if (!world.alias(entity, nullptr) || !world.alias_raw(entity, aliasText, MaxLen - 1) ||
				!view_equals(world.alias(entity), aliasText, MaxLen - 1))
			return 6;
		return 0;
	}

	// Misuse: a name or alias of MaxNameLength characters or more. A debug build asserts whether the caller passes
	// the length or lets Gaia measure it.
	struct Scenario {
		const char* name;
		uint32_t len;
		bool passLength;
		void (*apply)(ecs::World& world, ecs::Entity entity, const char* text, uint32_t len);
	};
	static const Scenario scenarios[] = {
			{"name-measured-256", MaxLen, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name(e, s, l);
			 }},
			{"name-measured-1024", MaxTestLength, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name(e, s, l);
			 }},
			{"name-raw-measured-256", MaxLen, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name_raw(e, s, l);
			 }},
			{"name-raw-measured-1024", MaxTestLength, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name_raw(e, s, l);
			 }},
			{"alias-measured-256", MaxLen, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias(e, s, l);
			 }},
			{"alias-measured-1024", MaxTestLength, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias(e, s, l);
			 }},
			{"alias-raw-measured-256", MaxLen, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias_raw(e, s, l);
			 }},
			{"alias-raw-measured-1024", MaxTestLength, false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias_raw(e, s, l);
			 }},
			{"name-passed-256", MaxLen, true,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name(e, s, l);
			 }},
			{"alias-passed-256", MaxLen, true,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias(e, s, l);
			 }},
	};
	for (const auto& scenario: scenarios) {
		if (!is(scenario.name))
			continue;

		fill_name(text, scenario.len, 'x');
		if ((uint32_t)std::strlen(text) != scenario.len)
			return 3;
		expectedAssertion = "MaxNameLength";
		scenario.apply(world, entity, text, scenario.passLength ? scenario.len : 0);
		expectedAssertion = nullptr;
		return 0;
	}

	// Misuse: a name or alias holding '.', which only a lookup may use to step down the hierarchy. A debug build
	// asserts whether the caller passes the length or lets Gaia measure it.
	struct DotScenario {
		const char* name;
		bool passLength;
		void (*apply)(ecs::World& world, ecs::Entity entity, const char* text, uint32_t len);
	};
	static const DotScenario dotScenarios[] = {
			{"name-dotted-measured", false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name(e, s, l);
			 }},
			{"name-raw-dotted-measured", false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name_raw(e, s, l);
			 }},
			{"alias-dotted-measured", false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias(e, s, l);
			 }},
			{"alias-raw-dotted-measured", false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias_raw(e, s, l);
			 }},
			{"builder-name-dotted-measured", false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.build(e).name(s, l);
			 }},
			{"builder-alias-dotted-measured", false,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.build(e).alias(s, l);
			 }},
			{"name-dotted-passed", true,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 w.name(e, s, l);
			 }},
			{"alias-dotted-passed", true,
			 [](ecs::World& w, ecs::Entity e, const char* s, uint32_t l) {
				 (void)w.alias(e, s, l);
			 }},
	};
	for (const auto& scenario: dotScenarios) {
		if (!is(scenario.name))
			continue;

		static const char dotted[] = "eur.ope";
		expectedAssertion = "Character '.'";
		scenario.apply(world, entity, dotted, scenario.passLength ? (uint32_t)sizeof(dotted) - 1 : 0);
		expectedAssertion = nullptr;
		return 0;
	}
#else
	// Release builds keep their behaviour: a measured name or alias that is too long is cut to its first
	// MaxNameLength characters.
	if (is("release-truncates")) {
		fill_name(text, MaxTestLength, 'n');
		world.name(entity, text);
		if (!view_equals(world.name(entity), text, MaxLen) || world.get(text, MaxLen) != entity)
			return 3;

		static char aliasText[MaxTestLength + 1];
		fill_name(aliasText, MaxTestLength, 'a');
		(void)world.alias(entity, aliasText);
		if (!view_equals(world.alias(entity), aliasText, MaxLen) || world.alias(aliasText, MaxLen) != entity)
			return 4;
		return 0;
	}

	// Release builds ignore a request to set a name or alias holding '.', whether the length is passed or measured.
	// Lookups still treat the dot as a step down the hierarchy.
	if (is("release-ignores-dots")) {
		static const char dotted[] = "eur.ope";
		constexpr uint32_t dottedLen = (uint32_t)sizeof(dotted) - 1;
		world.name(entity, dotted);
		if (!world.name(entity).empty() || world.get(dotted) != ecs::EntityBad)
			return 3;
		world.name_raw(entity, dotted);
		if (!world.name(entity).empty() || world.get(dotted) != ecs::EntityBad)
			return 4;
		world.name(entity, dotted, dottedLen);
		if (!world.name(entity).empty() || world.get(dotted) != ecs::EntityBad)
			return 5;
		(void)world.alias(entity, dotted);
		if (!world.alias(entity).empty() || world.alias(dotted) != ecs::EntityBad)
			return 6;
		(void)world.alias_raw(entity, dotted);
		if (!world.alias(entity).empty() || world.alias(dotted) != ecs::EntityBad)
			return 7;
		(void)world.alias(entity, dotted, dottedLen);
		if (!world.alias(entity).empty() || world.alias(dotted) != ecs::EntityBad)
			return 8;

		// The same text is a valid lookup path once "eur" and its child "ope" exist.
		const auto eur = world.add();
		world.name(eur, "eur");
		world.name(entity, "ope");
		world.child(entity, eur);
		if (world.get(dotted) != entity)
			return 9;

		// A flat "app.semantic" beside a nested app > semantic chain is refused, so the dotted text names only the
		// nested chain.
		const auto nested = world.module("app.semantic");
		const auto flat = world.add();
		world.name(flat, "app.semantic");
		if (!world.name(flat).empty() || world.get("app.semantic") != nested)
			return 10;
		return 0;
	}
#endif

	return 2;
}
