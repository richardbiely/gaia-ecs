#include <cstdint>

#include <gaia.h>

namespace {
	struct Position {
		float x;
	};

	struct PositionSparse {
		GAIA_STORAGE(Sparse);
		float x;
	};

	struct Unit {
		GAIA_INHERITABLE();
		int hp;
	};

	struct Warrior {
		int hp;
		int rage;
		double gear[3];
	};
} // namespace

int main() {
	gaia::ecs::World world;

	const auto e = world.add();
	world.add<Position>(e, {1.0f});
	world.add<PositionSparse>(e, {1.0f});

	// Removing a sparse component frees its payload even though no hook or observer consumes the removed ids
	world.del<PositionSparse>(e);
	if (world.has<PositionSparse>(e))
		return 1;
	world.add<PositionSparse>(e, {7.0f});
	if (!world.has<PositionSparse>(e) || world.get<PositionSparse>(e).x != 7.0f)
		return 2;

	gaia::ecs::CommandBufferST cb(world);
	cb.del<PositionSparse>(e);
	cb.set<Position>(e, {5.0f});
	cb.commit();
	if (world.has<PositionSparse>(e) || world.get<Position>(e).x != 5.0f)
		return 3;

	world.del(e);
	world.update();
	if (world.has(e))
		return 4;

	// Exercise component inheritance value-init add, base re-add, row > 0 command buffer set, and prefab override
	const auto unit = world.add<Unit>().entity;
	const auto warrior = world.add<Warrior>().entity;
	world.as(warrior, unit);

	gaia::ecs::Entity warriors[4];
	for (int i = 0; i < 4; ++i) {
		warriors[i] = world.add();
		world.add<Warrior>(warriors[i], {10 + i, 100 + i, {(double)i, 0.0, 0.0}});
	}
	if (!world.has<Unit>(warriors[2]) || world.get<Unit>(warriors[2]).hp != 12)
		return 5;

	world.add<Unit>(warriors[2], {43});
	if (world.get<Warrior>(warriors[2]).hp != 43 || world.get<Warrior>(warriors[2]).rage != 102)
		return 6;

	{
		gaia::ecs::CommandBufferST cbInh(world);
		cbInh.set<Unit>(warriors[3], {77});
		cbInh.commit();
	}
	if (world.get<Warrior>(warriors[0]).hp != 10 || world.get<Warrior>(warriors[3]).hp != 77)
		return 7;

	world.add(warrior, gaia::ecs::Pair(gaia::ecs::OnInstantiate, gaia::ecs::Inherit));
	gaia::ecs::Entity prefabs[3];
	for (int i = 0; i < 3; ++i) {
		prefabs[i] = world.prefab();
		world.add<Warrior>(prefabs[i], {20 + i, 200 + i, {(double)i, 0.0, 0.0}});
	}
	const auto inst = world.instantiate(prefabs[2]);
	if (!world.override<Unit>(inst) || world.get<Unit>(inst).hp != 22)
		return 8;

	return 0;
}
