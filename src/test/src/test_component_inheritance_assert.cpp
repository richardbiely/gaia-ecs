#include <cstdio>
#include <cstdlib>
#include <cstring>

#define GAIA_ASSERT_ENABLED 1
#if GAIA_ASSERT_ENABLED
static bool assertionExpected = false;

//! Distinguishes the intended misuse assertion from setup failures and unrelated crashes.
[[noreturn]] static void component_inheritance_assert(const char* expression) {
	std::fprintf(stderr, "Component inheritance assertion: %s\n", expression);
	std::exit(assertionExpected ? 86 : 87);
}
	#define GAIA_ASSERT(condition)                                                                                       \
		{                                                                                                                  \
			GAIA_MSVC_WARNING_PUSH()                                                                                         \
			GAIA_MSVC_WARNING_DISABLE(4127)                                                                                  \
			if (!(condition))                                                                                                \
				component_inheritance_assert(#condition);                                                                      \
			GAIA_MSVC_WARNING_POP()                                                                                          \
		}
	#define GAIA_ASSERT2(condition, message) GAIA_ASSERT(condition)
#endif
#include <gaia.h>

using namespace gaia;

struct Unit {
	GAIA_INHERITABLE();
	int64_t hp;
};
struct Warrior {
	int64_t hp;
	int rage;
};
struct Plain {
	int value;
};
struct Tag {};
struct Small {
	int value;
};
struct SparseDerived {
	GAIA_STORAGE(Sparse);
	int64_t hp;
	int rage;
};
struct SoADerived {
	GAIA_LAYOUT(SoA);
	int64_t hp;
	int64_t rage;
};

int main(int argc, char** argv) {
	if (argc != 2)
		return 2;
	const auto is = [&](const char* mode) {
		return std::strcmp(argv[1], mode) == 0;
	};

	ecs::World world;
	const auto unit = world.add<Unit>().entity;
	const auto warrior = world.add<Warrior>().entity;

	if (is("valid")) {
		world.as(warrior, unit);
		const auto e = world.add();
		world.add<Warrior>(e, {1, 2});
		return world.get<Unit>(e).hp == 1 ? 0 : 3;
	}

	if (is("typed-trait")) {
		const auto plain = world.add<Plain>().entity;
		assertionExpected = true;
		world.add(plain, ecs::Inheritable);
	} else if (is("edge-after-use")) {
		const auto e = world.add();
		world.add<Warrior>(e, {1, 2});
		assertionExpected = true;
		world.as(warrior, unit);
	} else if (is("tag-derived")) {
		const auto tag = world.add<Tag>().entity;
		assertionExpected = true;
		world.as(tag, unit);
	} else if (is("small-derived")) {
		const auto small = world.add<Small>().entity;
		assertionExpected = true;
		world.as(small, unit);
	} else if (is("sparse-derived")) {
		const auto sparse = world.add<SparseDerived>().entity;
		assertionExpected = true;
		world.as(sparse, unit);
	} else if (is("soa-derived")) {
		const auto soa = world.add<SoADerived>().entity;
		assertionExpected = true;
		world.as(soa, unit);
	} else {
		return 2;
	}

	// The misuse did not assert
	return 1;
}
