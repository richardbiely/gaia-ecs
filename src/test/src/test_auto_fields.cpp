#if !defined(GAIA_ECS_AUTO_COMPONENT_FIELDS)
	#error GAIA_ECS_AUTO_COMPONENT_FIELDS must be defined by the build
#endif
#if !GAIA_ECS_AUTO_COMPONENT_FIELDS
	#error This target verifies an auto-component-fields build
#endif

#include <gaia.h>

#include <cstddef>

namespace {
	struct Position {
		float x, y, z;
	};

	struct Tag {};

	struct VecAndHp {
		float v[3];
		float m[2][2];
		int* ptr;
		int hp;
	};

	struct Big16 {
		int a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16;
	};

	struct NonAgg {
		int v = 1;
		NonAgg() = default;
		explicit NonAgg(int x): v(x) {}
	};

	struct ExplicitMeta {
		int score;
	};
} // namespace

int main() {
	gaia::ecs::World w;

	// Aggregate struct gets reflected primitive fields with accurate offsets.
	{
		const auto& item = w.add<Position>();
		if (!item.has_fields())
			return 1;
		const auto* f0 = item.field(gaia::util::str_view("f0", 2));
		const auto* f1 = item.field(gaia::util::str_view("f1", 2));
		const auto* f2 = item.field(gaia::util::str_view("f2", 2));
		if (f0 == nullptr || f1 == nullptr || f2 == nullptr || item.field(3) != nullptr)
			return 2;
		if (f0->type != gaia::ecs::F32 || f0->offset != offsetof(Position, x))
			return 3;
		if (f1->type != gaia::ecs::F32 || f1->offset != offsetof(Position, y))
			return 4;
		if (f2->type != gaia::ecs::F32 || f2->offset != offsetof(Position, z))
			return 5;
	}

	// Scalar component gets a single "value" field.
	{
		const auto& item = w.add<int>();
		const auto* f = item.field(gaia::util::str_view("value", 5));
		if (f == nullptr || item.field(1) != nullptr)
			return 6;
		if (f->type != gaia::ecs::S32 || f->offset != 0U)
			return 7;
	}

	// Empty tag has no reflected fields.
	{
		const auto& item = w.add<Tag>();
		if (item.has_fields())
			return 8;
	}

	// Aggregate with 1D C-array, 2D C-array, pointer, and scalar reflects only 1D array (count=3) and scalar.
	{
		const auto& item = w.add<VecAndHp>();
		const auto* f0 = item.field(gaia::util::str_view("f0", 2));
		const auto* f1 = item.field(gaia::util::str_view("f1", 2));
		if (f0 == nullptr || f1 == nullptr || item.field(2) != nullptr)
			return 9;
		if (f0->type != gaia::ecs::F32 || f0->offset != offsetof(VecAndHp, v) || f0->count != 3U)
			return 10;
		if (f1->type != gaia::ecs::S32 || f1->offset != offsetof(VecAndHp, hp) || f1->count != 0U)
			return 15;
	}

	// Aggregates exceeding StructToTupleMaxTypes or non-aggregates register safely with 0 auto-fields.
	{
		const auto& itemBig = w.add<Big16>();
		if (itemBig.has_fields())
			return 11;

		const auto& itemNonAgg = w.add<NonAgg>();
		if (itemNonAgg.has_fields())
			return 12;
	}

	// Explicit RuntimeTypeDesc path must preserve user-authored metadata.
	{
		const gaia::ecs::RuntimeFieldInit explicitFields[] = {
				{gaia::util::str_view("score", 5), gaia::ecs::S32, (uint32_t)offsetof(ExplicitMeta, score), 0U},
		};
		gaia::ecs::RuntimeTypeDesc rt{};
		rt.fields = explicitFields;
		rt.fieldCount = 1U;
		auto* pItem = gaia::ecs::ComponentCacheItem::create<ExplicitMeta>(gaia::ecs::Entity(100, 0, false, false), rt);
		if (pItem == nullptr)
			return 13;
		const auto* f = pItem->field(gaia::util::str_view("score", 5));
		const bool ok = f != nullptr && pItem->field(1) == nullptr && f->type == gaia::ecs::S32 &&
										f->offset == offsetof(ExplicitMeta, score);
		gaia::ecs::ComponentCacheItem::destroy(pItem);
		if (!ok)
			return 14;
	}

	return 0;
}
