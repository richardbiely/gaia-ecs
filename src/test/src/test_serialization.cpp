#include "test_common.h"

template <typename T>
bool CompareSerializableType(const T& a, const T& b) {
	if constexpr (
			!std::is_trivially_copyable_v<T> || core::has_func_equals<T>::value || core::has_ffunc_equals<T>::value) {
		return a == b;
	} else {
		return !std::memcmp((const void*)&a, (const void*)&b, sizeof(a));
	}
}

template <typename T>
bool CompareSerializableTypes(const T& a, const T& b) {
	if constexpr (std::is_fundamental<T>::value || core::has_func_equals<T>::value || core::has_ffunc_equals<T>::value) {
		return a == b;
	} else {
		// Convert inputs into tuples where each struct member is an element of the tuple
		auto ta = meta::struct_to_tuple(a);
		auto tb = meta::struct_to_tuple(b);

		// Do element-wise comparison
		bool ret = true;
		core::each<std::tuple_size<decltype(ta)>::value>([&](auto i) {
			const auto& aa = std::get<i>(ta);
			const auto& bb = std::get<i>(tb);
			ret = ret && CompareSerializableType(aa, bb);
		});
		return ret;
	}
}

struct FooNonTrivial {
	uint32_t a = 0;

	explicit FooNonTrivial(uint32_t value): a(value) {}
	FooNonTrivial() noexcept = default;
	~FooNonTrivial() = default;
	FooNonTrivial(const FooNonTrivial&) = default;
	FooNonTrivial(FooNonTrivial&&) noexcept = default;
	FooNonTrivial& operator=(const FooNonTrivial&) = default;
	FooNonTrivial& operator=(FooNonTrivial&&) noexcept = default;

	bool operator==(const FooNonTrivial& other) const {
		return a == other.a;
	}
};

struct SerializeStruct1 {
	int a1;
	int a2;
	bool b;
	float c;
};

struct SerializeStruct2 {
	FooNonTrivial d;
	int a1;
	int a2;
	bool b;
	float c;
};

struct CustomStruct {
	char* ptr;
	uint32_t size;
};

struct RuntimeSchemaPosition {
	float x;
	float y;
	float z;
};

namespace runtime_schema_first {
	struct Shared {
		float value;
	};
} // namespace runtime_schema_first

namespace runtime_schema_second {
	struct Shared {
		float value;
	};
} // namespace runtime_schema_second

struct RuntimeDynamicString {
	gaia::cnt::darray<char> value;
};

struct RuntimeFloatVector {
	gaia::cnt::darray<float> values;
};

struct RuntimePatchNested {
	float value;
};

struct RuntimePatchComponent {
	float x;
	float locked;
	float hidden;
	RuntimePatchNested nested;
	float values[2];
	char name[8];
};

struct RuntimeStrictInner {
	uint32_t x;
	uint32_t y;
};

struct RuntimeStrictOuter {
	uint32_t a;
	uint32_t b;
	RuntimeStrictInner inner;
};

struct RuntimeRejectingOpaque {
	float value;
};

struct SerializedEmptyDontFragmentTag {
	GAIA_STORAGE(DontFragment);
};

struct SparseSerializedValue {
	GAIA_STORAGE(Sparse);
	uint32_t value = 0;

	template <typename Serializer>
	void save(Serializer& s) const {
		s.save(value);
	}

	template <typename Serializer>
	void load(Serializer& s) {
		s.load(value);
	}
};

bool operator==(const CustomStruct& a, const CustomStruct& b) {
	return a.size == b.size && 0 == memcmp(a.ptr, b.ptr, a.size);
}
namespace gaia::ser {
	template <typename Serializer>
	void tag_invoke(save_tag, Serializer& s, const CustomStruct& data) {
		s.save(data.size);
		s.save((uintptr_t)data.ptr); // expect that the memory is alive somewhere
	}

	template <typename Serializer>
	void tag_invoke(load_tag, Serializer& s, CustomStruct& data) {
		s.load(data.size);
		uintptr_t mem;
		s.load(mem);
		data.ptr = (char*)mem;
	}
} // namespace gaia::ser

struct CustomStructInternal {
	char* ptr;
	uint32_t size;

	bool operator==(const CustomStructInternal& other) const {
		return size == other.size && 0 == memcmp(ptr, other.ptr, other.size);
	}

	template <typename Serializer>
	void save(Serializer& s) const {
		s.save(size);
		s.save((uintptr_t)ptr); // expect that the memory is alive somewhere
	}

	template <typename Serializer>
	void load(Serializer& s) {
		s.load(size);
		uintptr_t mem;
		s.load(mem);
		ptr = (char*)mem;
	}
};

TEST_CASE("Serialization - custom") {
	SUBCASE("external") {
		CustomStruct in, out;
		in.ptr = new char[5];
		in.ptr[0] = 'g';
		in.ptr[1] = 'a';
		in.ptr[2] = 'i';
		in.ptr[3] = 'a';
		in.ptr[4] = '\0';
		in.size = 5;

		ser::ser_buffer_binary s;

		static_assert(!ser::has_func_save<CustomStruct, ser::ser_buffer_binary&>::value);
		static_assert(ser::has_tag_save<ser::ser_buffer_binary, CustomStruct>::value);

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
		delete[] in.ptr;
	}
	SUBCASE("internal") {
		CustomStructInternal in, out;
		in.ptr = new char[5];
		in.ptr[0] = 'g';
		in.ptr[1] = 'a';
		in.ptr[2] = 'i';
		in.ptr[3] = 'a';
		in.ptr[4] = '\0';
		in.size = 5;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
		delete[] in.ptr;
	}
}

TEST_CASE("Serialization - bytes") {
	{
		SerializeStruct2 in{FooNonTrivial(111), 1, 2, true, 3.12345f};

		ser::ser_buffer_binary s;
		ser::save(s, in);

		const auto expectedBytes = ser::bytes(in);
		CHECK(expectedBytes == s.bytes());
	}
	{
		cnt::darr<uint32_t> in{};
		in.resize(10);
		GAIA_EACH(in) in[i] = i;

		ser::ser_buffer_binary s;
		ser::save(s, in);

		const auto expectedBytes = ser::bytes(in);
		CHECK(expectedBytes == s.bytes());
	}
	{
		CustomStructInternal in{};
		char data[] = {'g', 'a', 'i', 'a', '\0'};
		in.ptr = data;
		in.size = 5;

		ser::ser_buffer_binary s;
		ser::save(s, in);

		const auto expectedBytes = ser::bytes(in);
		CHECK(expectedBytes == s.bytes());
	}
}

TEST_CASE_TEMPLATE(
		"Serialization - binary buffer grows geometrically", Buffer, ser::ser_buffer_binary, ser::ser_buffer_binary_dyn,
		ser::bin_stream) {
	// 256 KiB written 4 bytes at a time. Growing by a fixed 128 bytes relocates the buffer ~2048 times,
	// growing by half again from 128 bytes takes ~20.
	constexpr uint32_t WriteCnt = 64 * 1024;

	Buffer s;
	const char* pData = (const char*)s.data();
	uint32_t relocations = 0;
	GAIA_FOR(WriteCnt) {
		s.save_raw(&i, (uint32_t)sizeof(i), ser::serialization_type_id::u32);
		if ((const char*)s.data() != pData) {
			pData = (const char*)s.data();
			++relocations;
		}
	}
	CHECK(s.bytes() == WriteCnt * (uint32_t)sizeof(uint32_t));
	CHECK(relocations <= 32);

	s.seek(0);
	uint32_t mismatches = 0;
	GAIA_FOR(WriteCnt) {
		uint32_t value = 0;
		s.load_raw(&value, (uint32_t)sizeof(value), ser::serialization_type_id::u32);
		mismatches += value != i;
	}
	CHECK(mismatches == 0);
}

TEST_CASE("Serialization - ser_json") {
	SUBCASE("supports nested objects and arrays") {
		ser::ser_json writer;
		writer.begin_object();
		writer.key("meta");
		writer.begin_object();
		writer.key("name");
		writer.value_string("gaia");
		writer.key("version");
		writer.value_int(1);
		writer.key("tags");
		writer.begin_array();
		writer.value_string("ecs");
		writer.value_string("runtime");
		writer.end_array();
		writer.end_object();
		writer.key("values");
		writer.begin_array();
		writer.value_int(3);
		writer.value_int(5);
		writer.value_int(8);
		writer.end_array();
		writer.end_object();

		CHECK(
				writer.str() ==
				"{\"meta\":{\"name\":\"gaia\",\"version\":1,\"tags\":[\"ecs\",\"runtime\"]},\"values\":[3,5,8]}");
	}

	SUBCASE("escapes string control characters") {
		ser::ser_json writer;
		writer.begin_object();
		writer.key("text");
		writer.value_string("a\"b\\c\n\r\t");
		writer.end_object();

		CHECK(writer.str() == "{\"text\":\"a\\\"b\\\\c\\n\\r\\t\"}");
	}

	SUBCASE("parses values and skips nested payloads") {
		ser::ser_json reader(
				"{\"name\":\"gaia\",\"payload\":[1,{\"x\":true}],\"enabled\":false,\"count\":12.5,\"nothing\":null}");
		ser::json_str key;
		ser::json_str text;
		double number = 0.0;
		bool b = true;

		CHECK(reader.expect('{'));
		CHECK(reader.parse_string(key));
		CHECK(key == "name");
		CHECK(reader.expect(':'));
		CHECK(reader.parse_string(text));
		CHECK(text == "gaia");
		CHECK(reader.consume(','));

		CHECK(reader.parse_string(key));
		CHECK(key == "payload");
		CHECK(reader.expect(':'));
		CHECK(reader.skip_value());
		CHECK(reader.consume(','));

		CHECK(reader.parse_string(key));
		CHECK(key == "enabled");
		CHECK(reader.expect(':'));
		CHECK(reader.parse_bool(b));
		CHECK(b == false);
		CHECK(reader.consume(','));

		CHECK(reader.parse_string(key));
		CHECK(key == "count");
		CHECK(reader.expect(':'));
		CHECK(reader.parse_number(number));
		CHECK(number == 12.5);
		CHECK(reader.consume(','));

		CHECK(reader.parse_string(key));
		CHECK(key == "nothing");
		CHECK(reader.expect(':'));
		CHECK(reader.parse_null());
		CHECK(reader.expect('}'));
		reader.ws();
		CHECK(reader.eof());
	}

	SUBCASE("parses numbers only within the input length") {
		// Each input is a prefix of a longer buffer that is not terminated at the given length.
		auto parse_prefix = [](const char* buffer, uint32_t len, double& value) {
			ser::ser_json reader(buffer, len);
			if (!reader.parse_number(value))
				return false;
			reader.ws();
			return reader.eof();
		};

		double value = 0.0;
		CHECK(parse_prefix("6.0456789", 3, value));
		CHECK(value == 6.0);
		CHECK(parse_prefix("1234", 2, value));
		CHECK(value == 12.0);
		CHECK(parse_prefix("1e23", 3, value));
		CHECK(value == 100.0);
		CHECK(parse_prefix("-0.55", 4, value));
		CHECK(value == -0.5);
		CHECK(parse_prefix("2.5E+10", 6, value));
		CHECK(value == 2.5e1);

		// A token that is incomplete within the input fails instead of reading the bytes past it.
		CHECK_FALSE(parse_prefix("1e5", 2, value));
		CHECK_FALSE(parse_prefix("1e+5", 3, value));
		CHECK_FALSE(parse_prefix("-5", 1, value));

		// A number at the end of a nested view is followed by digits in memory.
		const char* nested = "[7.2599]";
		ser::ser_json reader(nested, 5);
		CHECK(reader.expect('['));
		CHECK(reader.parse_number(value));
		CHECK(value == 7.25);
		CHECK_FALSE(reader.expect(']'));

		// A token longer than the parser's bound fails cleanly.
		char longNumber[513];
		memset(longNumber, '1', sizeof(longNumber) - 1);
		longNumber[sizeof(longNumber) - 1] = 0;
		CHECK_FALSE(parse_prefix(longNumber, (uint32_t)(sizeof(longNumber) - 1), value));
	}
}

TEST_CASE("Serialization - json runtime fields") {
	struct JsonRuntimeComp {
		int32_t a;
		float b;
		bool c;
		char name[8];
	};
	constexpr uint32_t RuntimeJsonPayloadSize = 12;
	constexpr uint32_t RuntimeJsonXOffset = 0;
	constexpr uint32_t RuntimeJsonYOffset = 4;
	constexpr uint32_t RuntimeJsonZOffset = 8;
	auto write_runtime_json_xyz = [&](void* data, float x, float y, float z) {
		auto* bytes = (uint8_t*)data;
		memcpy(bytes + RuntimeJsonXOffset, &x, sizeof(x));
		memcpy(bytes + RuntimeJsonYOffset, &y, sizeof(y));
		memcpy(bytes + RuntimeJsonZOffset, &z, sizeof(z));
	};
	auto read_runtime_json_f32 = [](const void* data, uint32_t offset) {
		float value = 0.0f;
		memcpy(&value, (const uint8_t*)data + offset, sizeof(value));
		return value;
	};

	SUBCASE("runtime fields are emitted and loaded through reflected metadata") {
		TestWorld twld;
		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("x"), ecs::F32, RuntimeJsonXOffset, 0}, //
				{util::str_view("y"), ecs::F32, RuntimeJsonYOffset, 0}, //
				{util::str_view("z"), ecs::F32, RuntimeJsonZOffset, 0} //
		};
		auto& item = add_runtime_component_with_fields(
				wld, "Runtime_Component_Json_Runtime_Fields", RuntimeJsonPayloadSize, ecs::DataStorageType::Table, 4, fields,
				3);

		uint8_t value[RuntimeJsonPayloadSize]{};
		write_runtime_json_xyz(value, 1.25f, -2.5f, 3.0f);

		ser::ser_json writer;
		const bool ok = ecs::component_to_json(item, value, writer);
		CHECK(ok);
		CHECK(writer.str() == "{\"x\":1.25,\"y\":-2.5,\"z\":3}");

		uint8_t out[RuntimeJsonPayloadSize]{};
		ser::ser_json reader("{\"x\":4.5,\"y\":5.25,\"z\":-6.75}");
		bool okRead = false;
		CHECK(ecs::json_to_component(item, out, reader, okRead));
		CHECK(okRead);
		CHECK(read_runtime_json_f32(out, RuntimeJsonXOffset) == doctest::Approx(4.5f));
		CHECK(read_runtime_json_f32(out, RuntimeJsonYOffset) == doctest::Approx(5.25f));
		CHECK(read_runtime_json_f32(out, RuntimeJsonZOffset) == doctest::Approx(-6.75f));
	}

	SUBCASE("runtime fields are emitted as json object") {
		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonRuntimeComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offA = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.a) - pBase);
		const auto offB = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.b) - pBase);
		const auto offC = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.c) - pBase);
		const auto offName = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.name) - pBase);

		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "a", 0, ser::serialization_type_id::s32, offA, (uint32_t)sizeof(layout.a)));
		CHECK(add_runtime_field(fields, "b", 0, ser::serialization_type_id::f32, offB, (uint32_t)sizeof(layout.b)));
		CHECK(add_runtime_field(fields, "c", 0, ser::serialization_type_id::b, offC, (uint32_t)sizeof(layout.c)));
		CHECK(add_runtime_field(fields, "name", 0, ser::serialization_type_id::c8, offName, (uint32_t)sizeof(layout.name)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json", (uint32_t)sizeof(JsonRuntimeComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRuntimeComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonRuntimeComp value{};
		value.a = 42;
		value.b = 1.5f;
		value.c = true;
		GAIA_STRCPY(value.name, sizeof(value.name), "gaia");

		ser::ser_json writer;
		const bool ok = ecs::component_to_json(item, &value, writer);
		CHECK(ok);
		CHECK(writer.str() == "{\"a\":42,\"b\":1.5,\"c\":true,\"name\":\"gaia\"}");

		bool okStr = false;
		const auto json = ecs::component_to_json(item, &value, okStr);
		CHECK(okStr);
		CHECK(json == writer.str());
	}

	SUBCASE("nested struct fields are emitted using runtime field names and offsets") {
		struct Vec3 {
			float x, y, z;
		};
		struct TransformLike {
			int32_t id;
			Vec3 position;
			Vec3 velocity;
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		TransformLike layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offId = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.id) - pBase);
		const auto offPosX = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.position.x) - pBase);
		const auto offPosY = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.position.y) - pBase);
		const auto offPosZ = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.position.z) - pBase);
		const auto offVelX = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.velocity.x) - pBase);
		const auto offVelY = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.velocity.y) - pBase);
		const auto offVelZ = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.velocity.z) - pBase);

		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "id", 0, ser::serialization_type_id::s32, offId, (uint32_t)sizeof(layout.id)));
		CHECK(add_runtime_field(
				fields, "position.x", 0, ser::serialization_type_id::f32, offPosX, (uint32_t)sizeof(layout.position.x)));
		CHECK(add_runtime_field(
				fields, "position.y", 0, ser::serialization_type_id::f32, offPosY, (uint32_t)sizeof(layout.position.y)));
		CHECK(add_runtime_field(
				fields, "position.z", 0, ser::serialization_type_id::f32, offPosZ, (uint32_t)sizeof(layout.position.z)));
		CHECK(add_runtime_field(
				fields, "velocity.x", 0, ser::serialization_type_id::f32, offVelX, (uint32_t)sizeof(layout.velocity.x)));
		CHECK(add_runtime_field(
				fields, "velocity.y", 0, ser::serialization_type_id::f32, offVelY, (uint32_t)sizeof(layout.velocity.y)));
		CHECK(add_runtime_field(
				fields, "velocity.z", 0, ser::serialization_type_id::f32, offVelZ, (uint32_t)sizeof(layout.velocity.z)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Nested", (uint32_t)sizeof(TransformLike), ecs::DataStorageType::Table,
				(uint32_t)alignof(TransformLike), fields.fields, fields.count);
		auto& item = cc.get(entity);

		TransformLike value{};
		value.id = 7;
		value.position = {1.25f, -2.5f, 0.0f};
		value.velocity = {10.0f, 11.5f, -12.0f};

		ser::ser_json writer;
		const bool ok = ecs::component_to_json(item, &value, writer);
		CHECK(ok);
		CHECK(
				writer.str() == "{\"id\":7,\"position.x\":1.25,\"position.y\":-2.5,\"position.z\":0,\"velocity.x\":10,"
												"\"velocity.y\":11.5,\"velocity.z\":-12}");
	}

	SUBCASE("array and array-of-struct fields are emitted using runtime field names and offsets") {
		struct InventoryEntry {
			uint16_t id;
			uint8_t count;
		};
		struct RuntimeArraysComp {
			float weights[3];
			InventoryEntry inventory[2];
			bool active[2];
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		RuntimeArraysComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offW0 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.weights[0]) - pBase);
		const auto offW1 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.weights[1]) - pBase);
		const auto offW2 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.weights[2]) - pBase);
		const auto offInv0Id = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.inventory[0].id) - pBase);
		const auto offInv0Count = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.inventory[0].count) - pBase);
		const auto offInv1Id = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.inventory[1].id) - pBase);
		const auto offInv1Count = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.inventory[1].count) - pBase);
		const auto offActive0 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.active[0]) - pBase);
		const auto offActive1 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.active[1]) - pBase);

		RuntimeFieldSet fields;
		CHECK(add_runtime_field(
				fields, "weights[0]", 0, ser::serialization_type_id::f32, offW0, (uint32_t)sizeof(layout.weights[0])));
		CHECK(add_runtime_field(
				fields, "weights[1]", 0, ser::serialization_type_id::f32, offW1, (uint32_t)sizeof(layout.weights[1])));
		CHECK(add_runtime_field(
				fields, "weights[2]", 0, ser::serialization_type_id::f32, offW2, (uint32_t)sizeof(layout.weights[2])));
		CHECK(add_runtime_field(
				fields, "inventory[0].id", 0, ser::serialization_type_id::u16, offInv0Id,
				(uint32_t)sizeof(layout.inventory[0].id)));
		CHECK(add_runtime_field(
				fields, "inventory[0].count", 0, ser::serialization_type_id::u8, offInv0Count,
				(uint32_t)sizeof(layout.inventory[0].count)));
		CHECK(add_runtime_field(
				fields, "inventory[1].id", 0, ser::serialization_type_id::u16, offInv1Id,
				(uint32_t)sizeof(layout.inventory[1].id)));
		CHECK(add_runtime_field(
				fields, "inventory[1].count", 0, ser::serialization_type_id::u8, offInv1Count,
				(uint32_t)sizeof(layout.inventory[1].count)));
		CHECK(add_runtime_field(
				fields, "active[0]", 0, ser::serialization_type_id::b, offActive0, (uint32_t)sizeof(layout.active[0])));
		CHECK(add_runtime_field(
				fields, "active[1]", 0, ser::serialization_type_id::b, offActive1, (uint32_t)sizeof(layout.active[1])));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Arrays", (uint32_t)sizeof(RuntimeArraysComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(RuntimeArraysComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		RuntimeArraysComp value{};
		value.weights[0] = 0.25f;
		value.weights[1] = 0.5f;
		value.weights[2] = 1.0f;
		value.inventory[0].id = 101;
		value.inventory[0].count = 3;
		value.inventory[1].id = 202;
		value.inventory[1].count = 9;
		value.active[0] = true;
		value.active[1] = false;

		ser::ser_json writer;
		const bool ok = ecs::component_to_json(item, &value, writer);
		CHECK(ok);
		CHECK(
				writer.str() ==
				"{\"weights[0]\":0.25,\"weights[1]\":0.5,\"weights[2]\":1,\"inventory[0].id\":101,\"inventory[0].count\":"
				"3,"
				"\"inventory[1].id\":202,\"inventory[1].count\":9,\"active[0]\":true,\"active[1]\":false}");
	}

	SUBCASE("nested runtime metadata is emitted and loaded as semantic objects and arrays") {
		struct Vec3 {
			float x, y, z;
		};
		struct RuntimeTransformComp {
			int32_t id;
			Vec3 position;
			Vec3 samples[2];
			uint32_t mode;
		};

		TestWorld twld;
		RuntimeTransformComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offId = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.id) - pBase);
		const auto offPosition = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.position) - pBase);
		const auto offSamples = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.samples) - pBase);
		const auto offMode = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.mode) - pBase);

		const ecs::RuntimeFieldInit vec3Fields[] = {
				{util::str_view("x"), ecs::F32, 0, 0}, //
				{util::str_view("y"), ecs::F32, 4, 0}, //
				{util::str_view("z"), ecs::F32, 8, 0} //
		};
		ecs::ComponentDesc vec3Desc{};
		vec3Desc.name = runtime_component_name_view("Runtime_Type_Json_Vec3");
		vec3Desc.size = (uint32_t)sizeof(Vec3);
		vec3Desc.alig = (uint32_t)alignof(Vec3);
		vec3Desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		vec3Desc.runtimeType.fields = vec3Fields;
		vec3Desc.runtimeType.fieldCount = 3;
		auto& vec3Type = wld.add(vec3Desc);

		ecs::ComponentDesc vec3ArrayDesc{};
		vec3ArrayDesc.name = runtime_component_name_view("Runtime_Type_Json_Vec3_Array_2");
		vec3ArrayDesc.size = (uint32_t)sizeof(Vec3) * 2;
		vec3ArrayDesc.alig = (uint32_t)alignof(Vec3);
		vec3ArrayDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
		vec3ArrayDesc.runtimeType.elementType = vec3Type.entity;
		vec3ArrayDesc.runtimeType.elementCount = 2;
		auto& vec3ArrayType = wld.add(vec3ArrayDesc);

		const ecs::RuntimeConstantInit modeConstants[] = {
				{util::str_view("Idle"), 0}, //
				{util::str_view("Move"), 1}, //
				{util::str_view("Jump"), 2} //
		};
		ecs::ComponentDesc modeDesc{};
		modeDesc.name = runtime_component_name_view("Runtime_Type_Json_Mode");
		modeDesc.size = (uint32_t)sizeof(uint32_t);
		modeDesc.alig = (uint32_t)alignof(uint32_t);
		modeDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		modeDesc.runtimeType.underlyingType = ecs::U32;
		modeDesc.runtimeType.constants = modeConstants;
		modeDesc.runtimeType.constantCount = 3;
		auto& modeType = wld.add(modeDesc);

		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("id"), ecs::S32, offId, 0}, //
				{util::str_view("position"), vec3Type.entity, offPosition, 0}, //
				{util::str_view("samples"), vec3ArrayType.entity, offSamples, 0}, //
				{util::str_view("mode"), modeType.entity, offMode, 0} //
		};
		auto& item = add_runtime_component_with_fields(
				wld, "Runtime_Component_Json_Semantic_Nested", (uint32_t)sizeof(RuntimeTransformComp),
				ecs::DataStorageType::Table, (uint32_t)alignof(RuntimeTransformComp), fields, 4);

		RuntimeTransformComp value{};
		value.id = 7;
		value.position = {1.25f, -2.5f, 3.0f};
		value.samples[0] = {4.0f, 5.5f, 6.25f};
		value.samples[1] = {-7.0f, 8.0f, 9.5f};
		value.mode = 2;

		ser::ser_json writer;
		const bool ok = ecs::component_to_json(item, &value, writer);
		CHECK(ok);
		CHECK(
				writer.str() ==
				"{\"id\":7,\"position\":{\"x\":1.25,\"y\":-2.5,\"z\":3},\"samples\":[{\"x\":4,\"y\":5.5,\"z\":6.25},"
				"{\"x\":-7,\"y\":8,\"z\":9.5}],\"mode\":2}");

		RuntimeTransformComp out{};
		ser::ser_json reader(writer.str().data(), (uint32_t)writer.str().size());
		bool okRead = false;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK(okRead);
		reader.ws();
		CHECK(reader.eof());
		CHECK(out.id == value.id);
		CHECK(out.position.x == value.position.x);
		CHECK(out.position.y == value.position.y);
		CHECK(out.position.z == value.position.z);
		CHECK(out.samples[0].x == value.samples[0].x);
		CHECK(out.samples[0].y == value.samples[0].y);
		CHECK(out.samples[0].z == value.samples[0].z);
		CHECK(out.samples[1].x == value.samples[1].x);
		CHECK(out.samples[1].y == value.samples[1].y);
		CHECK(out.samples[1].z == value.samples[1].z);
		CHECK(out.mode == value.mode);
	}

	SUBCASE("runtime enum and bitmask symbols require an explicit json policy") {
		TestWorld twld;

		const ecs::RuntimeConstantInit modeConstants[] = {
				{util::str_view("Idle"), 0}, //
				{util::str_view("Move"), 1}, //
				{util::str_view("Jump"), 2} //
		};
		ecs::ComponentDesc modeDesc{};
		modeDesc.name = runtime_component_name_view("Runtime_Type_Json_Symbolic_Mode");
		modeDesc.size = (uint32_t)sizeof(uint32_t);
		modeDesc.alig = (uint32_t)alignof(uint32_t);
		modeDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		modeDesc.runtimeType.underlyingType = ecs::U32;
		modeDesc.runtimeType.constants = modeConstants;
		modeDesc.runtimeType.constantCount = 3;
		auto& modeType = wld.add(modeDesc);

		const ecs::RuntimeConstantInit flagConstants[] = {
				{util::str_view("Static"), 1}, //
				{util::str_view("Dynamic"), 2}, //
				{util::str_view("Trigger"), 4} //
		};
		ecs::ComponentDesc flagsDesc{};
		flagsDesc.name = runtime_component_name_view("Runtime_Type_Json_Symbolic_Flags");
		flagsDesc.size = (uint32_t)sizeof(uint32_t);
		flagsDesc.alig = (uint32_t)alignof(uint32_t);
		flagsDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Bitmask;
		flagsDesc.runtimeType.underlyingType = ecs::U32;
		flagsDesc.runtimeType.constants = flagConstants;
		flagsDesc.runtimeType.constantCount = 3;
		auto& flagsType = wld.add(flagsDesc);

		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("mode"), modeType.entity, 0, 0}, //
				{util::str_view("flags"), flagsType.entity, 4, 0} //
		};
		ecs::ComponentDesc componentDesc{};
		componentDesc.name = runtime_component_name_view("Runtime_Component_Json_Symbolic");
		componentDesc.size = (uint32_t)(sizeof(uint32_t) * 2);
		componentDesc.alig = (uint32_t)alignof(uint32_t);
		componentDesc.runtimeType.fields = fields;
		componentDesc.runtimeType.fieldCount = 2;
		auto& component = wld.add(componentDesc);

		uint32_t value[] = {2, 1 | 4};
		ser::ser_json numericWriter;
		CHECK(ecs::component_to_json(component, value, numericWriter));
		CHECK(numericWriter.str() == "{\"mode\":2,\"flags\":5}");

		ser::RuntimeJsonPolicy policy{};
		policy.symbolicEnums = true;
		ser::ser_json enumWriter;
		CHECK(ecs::component_to_json(component, value, enumWriter, policy));
		CHECK(enumWriter.str() == "{\"mode\":\"Jump\",\"flags\":5}");

		policy.symbolicBitmasks = true;
		ser::ser_json symbolicWriter;
		CHECK(ecs::component_to_json(component, value, symbolicWriter, policy));
		CHECK(symbolicWriter.str() == "{\"mode\":\"Jump\",\"flags\":[\"Static\",\"Trigger\"]}");

		uint32_t directMode = 2;
		ser::ser_json directNumericModeWriter;
		CHECK(ecs::component_to_json(modeType, &directMode, directNumericModeWriter));
		CHECK(directNumericModeWriter.str() == "2");
		uint32_t directNumericModeOut = 0;
		ser::ser_json directNumericModeReader(
				directNumericModeWriter.str().data(), (uint32_t)directNumericModeWriter.str().size());
		ser::JsonDiagnostics directNumericModeDiagnostics;
		CHECK(
				ecs::json_to_component(modeType, &directNumericModeOut, directNumericModeReader, directNumericModeDiagnostics));
		CHECK_FALSE(directNumericModeDiagnostics.has_issues());
		CHECK(directNumericModeOut == directMode);

		ser::ser_json directModeWriter;
		CHECK(ecs::component_to_json(modeType, &directMode, directModeWriter, policy));
		CHECK(directModeWriter.str() == "\"Jump\"");
		uint32_t directModeOut = 0;
		ser::ser_json directModeReader(directModeWriter.str().data(), (uint32_t)directModeWriter.str().size());
		ser::JsonDiagnostics directModeDiagnostics;
		CHECK(ecs::json_to_component(modeType, &directModeOut, directModeReader, directModeDiagnostics, policy));
		CHECK_FALSE(directModeDiagnostics.has_issues());
		CHECK(directModeOut == directMode);

		uint32_t directFlags = 1 | 4;
		ser::ser_json directFlagsWriter;
		CHECK(ecs::component_to_json(flagsType, &directFlags, directFlagsWriter, policy));
		CHECK(directFlagsWriter.str() == "[\"Static\",\"Trigger\"]");
		uint32_t directFlagsOut = 0;
		ser::ser_json directFlagsReader(directFlagsWriter.str().data(), (uint32_t)directFlagsWriter.str().size());
		ser::JsonDiagnostics directFlagsDiagnostics;
		CHECK(ecs::json_to_component(flagsType, &directFlagsOut, directFlagsReader, directFlagsDiagnostics, policy));
		CHECK_FALSE(directFlagsDiagnostics.has_issues());
		CHECK(directFlagsOut == directFlags);

		const ecs::RuntimeConstantInit wideEnumConstants[] = {
				{util::str_view("Zero"), 0} //
		};
		ecs::ComponentDesc wideEnumDesc{};
		wideEnumDesc.name = runtime_component_name_view("Runtime_Json_Wide_Enum");
		wideEnumDesc.size = (uint32_t)sizeof(int64_t);
		wideEnumDesc.alig = (uint32_t)alignof(int64_t);
		wideEnumDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		wideEnumDesc.runtimeType.underlyingType = ecs::S64;
		wideEnumDesc.runtimeType.constants = wideEnumConstants;
		wideEnumDesc.runtimeType.constantCount = 1;
		auto& wideEnumType = wld.add(wideEnumDesc);
		const int64_t wideEnum = -9007199254740993LL;
		ser::ser_json wideEnumWriter;
		CHECK(ecs::component_to_json(wideEnumType, &wideEnum, wideEnumWriter, policy));
		CHECK(wideEnumWriter.str() == "-9007199254740993");
		int64_t wideEnumOut = 0;
		ser::ser_json wideEnumReader(wideEnumWriter.str().data(), (uint32_t)wideEnumWriter.str().size());
		ser::JsonDiagnostics wideEnumDiagnostics;
		CHECK(ecs::json_to_component(wideEnumType, &wideEnumOut, wideEnumReader, wideEnumDiagnostics, policy));
		CHECK_FALSE(wideEnumDiagnostics.has_issues());
		CHECK(wideEnumOut == wideEnum);
		int64_t wideEnumMaxOut = 0;
		ser::ser_json wideEnumMaxReader("9223372036854775807e0");
		wideEnumDiagnostics.clear();
		CHECK(ecs::json_to_component(wideEnumType, &wideEnumMaxOut, wideEnumMaxReader, wideEnumDiagnostics, policy));
		CHECK_FALSE(wideEnumDiagnostics.has_issues());
		CHECK(wideEnumMaxOut == INT64_MAX);
		int64_t wideEnumNegativeExponentOut = 0;
		ser::ser_json wideEnumNegativeExponentReader("90071992547409930e-1");
		wideEnumDiagnostics.clear();
		CHECK(
				ecs::json_to_component(
						wideEnumType, &wideEnumNegativeExponentOut, wideEnumNegativeExponentReader, wideEnumDiagnostics, policy));
		CHECK_FALSE(wideEnumDiagnostics.has_issues());
		CHECK(wideEnumNegativeExponentOut == 9007199254740993LL);
		int64_t wideEnumFractionalExponentOut = 0;
		ser::ser_json wideEnumFractionalExponentReader("15e-1");
		wideEnumDiagnostics.clear();
		CHECK(
				ecs::json_to_component(
						wideEnumType, &wideEnumFractionalExponentOut, wideEnumFractionalExponentReader, wideEnumDiagnostics,
						policy));
		CHECK(wideEnumDiagnostics.hasWarnings);
		CHECK_FALSE(wideEnumDiagnostics.hasErrors);
		CHECK(wideEnumFractionalExponentOut == 1);

		int64_t malformedIntegerOut = 7;
		ser::ser_json leadingZeroReader("01");
		wideEnumDiagnostics.clear();
		CHECK_FALSE(
				ecs::json_to_component(wideEnumType, &malformedIntegerOut, leadingZeroReader, wideEnumDiagnostics, policy));
		CHECK(malformedIntegerOut == 7);
		ser::ser_json negativeLeadingZeroReader("-01");
		CHECK_FALSE(
				ecs::json_to_component(
						wideEnumType, &malformedIntegerOut, negativeLeadingZeroReader, wideEnumDiagnostics, policy));
		CHECK(malformedIntegerOut == 7);
		ser::ser_json exponentLeadingZeroReader("00e0");
		CHECK_FALSE(
				ecs::json_to_component(
						wideEnumType, &malformedIntegerOut, exponentLeadingZeroReader, wideEnumDiagnostics, policy));
		CHECK(malformedIntegerOut == 7);
		ser::ser_json missingFractionReader("1.");
		CHECK_FALSE(
				ecs::json_to_component(wideEnumType, &malformedIntegerOut, missingFractionReader, wideEnumDiagnostics, policy));
		CHECK(malformedIntegerOut == 7);
		ser::ser_json missingExponentReader("1e");
		CHECK_FALSE(
				ecs::json_to_component(wideEnumType, &malformedIntegerOut, missingExponentReader, wideEnumDiagnostics, policy));
		CHECK(malformedIntegerOut == 7);

		const ecs::RuntimeConstantInit wideBitmaskConstants[] = {
				{util::str_view("Known"), 1} //
		};
		ecs::ComponentDesc wideBitmaskDesc{};
		wideBitmaskDesc.name = runtime_component_name_view("Runtime_Json_Wide_Bitmask");
		wideBitmaskDesc.size = (uint32_t)sizeof(uint64_t);
		wideBitmaskDesc.alig = (uint32_t)alignof(uint64_t);
		wideBitmaskDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Bitmask;
		wideBitmaskDesc.runtimeType.underlyingType = ecs::U64;
		wideBitmaskDesc.runtimeType.constants = wideBitmaskConstants;
		wideBitmaskDesc.runtimeType.constantCount = 1;
		auto& wideBitmaskType = wld.add(wideBitmaskDesc);
		const uint64_t wideBitmask = (UINT64_C(1) << 54) | UINT64_C(1);
		ser::ser_json wideBitmaskWriter;
		CHECK(ecs::component_to_json(wideBitmaskType, &wideBitmask, wideBitmaskWriter, policy));
		CHECK(wideBitmaskWriter.str() == "18014398509481985");
		uint64_t wideBitmaskOut = 0;
		ser::ser_json wideBitmaskReader(wideBitmaskWriter.str().data(), (uint32_t)wideBitmaskWriter.str().size());
		ser::JsonDiagnostics wideBitmaskDiagnostics;
		CHECK(ecs::json_to_component(wideBitmaskType, &wideBitmaskOut, wideBitmaskReader, wideBitmaskDiagnostics, policy));
		CHECK_FALSE(wideBitmaskDiagnostics.has_issues());
		CHECK(wideBitmaskOut == wideBitmask);
		uint64_t wideBitmaskMaxOut = 0;
		ser::ser_json wideBitmaskMaxReader("18446744073709551615e0");
		wideBitmaskDiagnostics.clear();
		CHECK(
				ecs::json_to_component(
						wideBitmaskType, &wideBitmaskMaxOut, wideBitmaskMaxReader, wideBitmaskDiagnostics, policy));
		CHECK_FALSE(wideBitmaskDiagnostics.has_issues());
		CHECK(wideBitmaskMaxOut == UINT64_MAX);
		uint64_t wideBitmaskDecimalOut = 0;
		ser::ser_json wideBitmaskDecimalReader("18446744073709551615.0");
		wideBitmaskDiagnostics.clear();
		CHECK(
				ecs::json_to_component(
						wideBitmaskType, &wideBitmaskDecimalOut, wideBitmaskDecimalReader, wideBitmaskDiagnostics, policy));
		CHECK(wideBitmaskDiagnostics.hasWarnings);
		CHECK_FALSE(wideBitmaskDiagnostics.hasErrors);
		CHECK(wideBitmaskDecimalOut == UINT64_MAX);

		uint32_t zeroValue[] = {0, 0};
		ser::ser_json zeroWriter;
		CHECK(ecs::component_to_json(component, zeroValue, zeroWriter, policy));
		CHECK(zeroWriter.str() == "{\"mode\":\"Idle\",\"flags\":[]}");
		uint32_t zeroOut[] = {2, 7};
		ser::ser_json zeroReader(zeroWriter.str().data(), (uint32_t)zeroWriter.str().size());
		ser::JsonDiagnostics zeroDiagnostics;
		CHECK(ecs::json_to_component(component, zeroOut, zeroReader, zeroDiagnostics, policy));
		CHECK_FALSE(zeroDiagnostics.has_issues());
		CHECK(zeroOut[0] == 0);
		CHECK(zeroOut[1] == 0);

		uint32_t out[] = {0, 0};
		ser::ser_json symbolicReader(symbolicWriter.str().data(), (uint32_t)symbolicWriter.str().size());
		ser::JsonDiagnostics diagnostics;
		CHECK(ecs::json_to_component(component, out, symbolicReader, diagnostics, policy));
		CHECK_FALSE(diagnostics.has_issues());
		CHECK(out[0] == 2);
		CHECK(out[1] == (1 | 4));

		uint32_t unknownValue[] = {99, 8};
		ser::ser_json unknownWriter;
		CHECK(ecs::component_to_json(component, unknownValue, unknownWriter, policy));
		CHECK(unknownWriter.str() == "{\"mode\":99,\"flags\":8}");

		uint32_t rejected[] = {1, 2};
		ser::ser_json unknownReader("{\"mode\":\"Fly\",\"flags\":[\"Static\",\"Missing\"]}");
		diagnostics.clear();
		CHECK(ecs::json_to_component(component, rejected, unknownReader, diagnostics, policy));
		CHECK(diagnostics.hasWarnings);
		CHECK_FALSE(diagnostics.hasErrors);
		CHECK(diagnostics.items.size() == 2);
		CHECK(diagnostics.items[0].reason == ser::JsonDiagReason::UnknownRuntimeConstant);
		CHECK(diagnostics.items[1].reason == ser::JsonDiagReason::UnknownRuntimeConstant);
		CHECK(rejected[0] == 1);
		CHECK(rejected[1] == 2);

		uint32_t duplicate[] = {0, 2};
		ser::ser_json duplicateReader("{\"mode\":\"Idle\",\"flags\":[\"Static\",\"Static\"]}");
		diagnostics.clear();
		CHECK(ecs::json_to_component(component, duplicate, duplicateReader, diagnostics, policy));
		CHECK(diagnostics.hasWarnings);
		CHECK_FALSE(diagnostics.hasErrors);
		CHECK(diagnostics.items.size() == 1);
		CHECK(diagnostics.items[0].reason == ser::JsonDiagReason::InvalidRuntimeConstant);
		CHECK(duplicate[0] == 0);
		CHECK(duplicate[1] == 2);

		ser::ser_json strictReader(symbolicWriter.str().data(), (uint32_t)symbolicWriter.str().size());
		bool strictOk = true;
		CHECK_FALSE(ecs::json_to_component(component, out, strictReader, strictOk));
	}

	SUBCASE("recursive named runtime arrays are emitted and loaded as nested arrays") {
		struct Vec3 {
			float x, y, z;
		};
		struct RuntimeGridComp {
			Vec3 grid[2][2];
		};

		TestWorld twld;
		RuntimeGridComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offGrid = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.grid) - pBase);

		const ecs::RuntimeFieldInit vec3Fields[] = {
				{util::str_view("x"), ecs::F32, 0, 0}, //
				{util::str_view("y"), ecs::F32, 4, 0}, //
				{util::str_view("z"), ecs::F32, 8, 0} //
		};
		ecs::ComponentDesc vec3Desc{};
		vec3Desc.name = runtime_component_name_view("Runtime_Type_Json_Recursive_Vec3");
		vec3Desc.size = (uint32_t)sizeof(Vec3);
		vec3Desc.alig = (uint32_t)alignof(Vec3);
		vec3Desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		vec3Desc.runtimeType.fields = vec3Fields;
		vec3Desc.runtimeType.fieldCount = 3;
		auto& vec3Type = wld.add(vec3Desc);

		ecs::ComponentDesc rowDesc{};
		rowDesc.name = runtime_component_name_view("Runtime_Type_Json_Recursive_Vec3_Row_2");
		rowDesc.size = (uint32_t)sizeof(Vec3) * 2;
		rowDesc.alig = (uint32_t)alignof(Vec3);
		rowDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
		rowDesc.runtimeType.elementType = vec3Type.entity;
		rowDesc.runtimeType.elementCount = 2;
		auto& rowType = wld.add(rowDesc);

		ecs::ComponentDesc gridTypeDesc{};
		gridTypeDesc.name = runtime_component_name_view("Runtime_Type_Json_Recursive_Vec3_Grid_2x2");
		gridTypeDesc.size = (uint32_t)sizeof(RuntimeGridComp);
		gridTypeDesc.alig = (uint32_t)alignof(Vec3);
		gridTypeDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
		gridTypeDesc.runtimeType.elementType = rowType.entity;
		gridTypeDesc.runtimeType.elementCount = 2;
		auto& gridType = wld.add(gridTypeDesc);

		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("grid"), gridType.entity, offGrid, 0} //
		};
		auto& item = add_runtime_component_with_fields(
				wld, "Runtime_Component_Json_Recursive_Array", (uint32_t)sizeof(RuntimeGridComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(RuntimeGridComp), fields, 1);

		RuntimeGridComp value{};
		value.grid[0][0] = {1.0f, 2.0f, 3.0f};
		value.grid[0][1] = {4.0f, 5.0f, 6.0f};
		value.grid[1][0] = {7.0f, 8.0f, 9.0f};
		value.grid[1][1] = {10.0f, 11.0f, 12.0f};

		ser::ser_json writer;
		const bool ok = ecs::component_to_json(item, &value, writer);
		CHECK(ok);
		CHECK(
				writer.str() == "{\"grid\":[[{\"x\":1,\"y\":2,\"z\":3},{\"x\":4,\"y\":5,\"z\":6}],"
												"[{\"x\":7,\"y\":8,\"z\":9},{\"x\":10,\"y\":11,\"z\":12}]]}");

		RuntimeGridComp out{};
		ser::ser_json reader(writer.str().data(), (uint32_t)writer.str().size());
		bool okRead = false;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK(okRead);
		reader.ws();
		CHECK(reader.eof());
		CHECK(out.grid[0][0].x == value.grid[0][0].x);
		CHECK(out.grid[0][1].z == value.grid[0][1].z);
		CHECK(out.grid[1][0].y == value.grid[1][0].y);
		CHECK(out.grid[1][1].z == value.grid[1][1].z);
	}

	SUBCASE("json_to_component loads runtime field payload") {
		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonRuntimeComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offA = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.a) - pBase);
		const auto offB = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.b) - pBase);
		const auto offC = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.c) - pBase);
		const auto offName = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.name) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "a", 0, ser::serialization_type_id::s32, offA, (uint32_t)sizeof(layout.a)));
		CHECK(add_runtime_field(fields, "b", 0, ser::serialization_type_id::f32, offB, (uint32_t)sizeof(layout.b)));
		CHECK(add_runtime_field(fields, "c", 0, ser::serialization_type_id::b, offC, (uint32_t)sizeof(layout.c)));
		CHECK(add_runtime_field(fields, "name", 0, ser::serialization_type_id::c8, offName, (uint32_t)sizeof(layout.name)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Read", (uint32_t)sizeof(JsonRuntimeComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRuntimeComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonRuntimeComp in{};
		in.a = -123;
		in.b = 9.25f;
		in.c = true;
		GAIA_STRCPY(in.name, sizeof(in.name), "reader");

		bool okWrite = false;
		const auto json = ecs::component_to_json(item, &in, okWrite);
		CHECK(okWrite);

		JsonRuntimeComp out{};
		ser::ser_json reader(json.data(), (uint32_t)json.size());
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK(okRead);
		reader.ws();
		CHECK(reader.eof());

		CHECK(out.a == in.a);
		CHECK(out.b == in.b);
		CHECK(out.c == in.c);
		CHECK(strcmp(out.name, in.name) == 0);
	}

	SUBCASE("json_to_component loads raw payload") {
		struct JsonRawComp {
			uint32_t a;
			float b;
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();
		(void)add_runtime_component(
				cc, entity, "Runtime_Component_Json_Raw_Read", (uint32_t)sizeof(JsonRawComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRawComp));
		auto& item = cc.get(entity);

		JsonRawComp in{77u, 1.75f};

		ser::ser_buffer_binary raw;
		{
			auto s = ser::make_serializer(raw);
			item.save(s, &in, 0, 1, 1);
		}

		ser::ser_json writer;
		writer.begin_object();
		writer.key("$raw");
		writer.begin_array();
		{
			const auto* pData = raw.data();
			GAIA_FOR(raw.bytes()) writer.value_int(pData[i]);
		}
		writer.end_array();
		writer.end_object();

		JsonRawComp out{};
		ser::ser_json reader(writer.str().data(), (uint32_t)writer.str().size());
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK(okRead);
		reader.ws();
		CHECK(reader.eof());

		CHECK(out.a == in.a);
		CHECK(out.b == in.b);
	}

	SUBCASE("json_to_component marks unknown fields as best-effort failures but keeps parsing") {
		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonRuntimeComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offA = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.a) - pBase);
		const auto offB = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.b) - pBase);
		const auto offC = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.c) - pBase);
		const auto offName = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.name) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "a", 0, ser::serialization_type_id::s32, offA, (uint32_t)sizeof(layout.a)));
		CHECK(add_runtime_field(fields, "b", 0, ser::serialization_type_id::f32, offB, (uint32_t)sizeof(layout.b)));
		CHECK(add_runtime_field(fields, "c", 0, ser::serialization_type_id::b, offC, (uint32_t)sizeof(layout.c)));
		CHECK(add_runtime_field(fields, "name", 0, ser::serialization_type_id::c8, offName, (uint32_t)sizeof(layout.name)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Unknown_Fields", (uint32_t)sizeof(JsonRuntimeComp),
				ecs::DataStorageType::Table, (uint32_t)alignof(JsonRuntimeComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonRuntimeComp out{};
		ser::ser_json reader("{\"a\":11,\"unknown\":{\"nested\":[1,true,\"x\"]},\"b\":2.25,\"c\":false,\"name\":\"ok\"}");
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK_FALSE(okRead);
		reader.ws();
		CHECK(reader.eof());

		CHECK(out.a == 11);
		CHECK(out.b == 2.25f);
		CHECK(out.c == false);
		CHECK(strcmp(out.name, "ok") == 0);
	}

	SUBCASE("json_to_component fails on malformed runtime field payload type") {
		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonRuntimeComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offA = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.a) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "a", 0, ser::serialization_type_id::s32, offA, (uint32_t)sizeof(layout.a)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Bad_Type", (uint32_t)sizeof(JsonRuntimeComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRuntimeComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonRuntimeComp out{};
		ser::ser_json reader("{\"a\":\"bad\"}");
		bool okRead = true;
		CHECK_FALSE(ecs::json_to_component(item, &out, reader, okRead));
	}

	SUBCASE("json_to_component treats null field values as best-effort failures") {
		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonRuntimeComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offA = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.a) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "a", 0, ser::serialization_type_id::s32, offA, (uint32_t)sizeof(layout.a)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Null_Field", (uint32_t)sizeof(JsonRuntimeComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRuntimeComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonRuntimeComp out{};
		out.a = 123;
		ser::ser_json reader("{\"a\":null}");
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK_FALSE(okRead);
		CHECK(out.a == 123);
	}

	SUBCASE("json_to_component clamps out-of-range integers and marks best-effort failure") {
		struct JsonIntsComp {
			uint8_t u8;
			uint16_t u16;
			int8_t s8;
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonIntsComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offU8 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.u8) - pBase);
		const auto offU16 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.u16) - pBase);
		const auto offS8 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.s8) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "u8", 0, ser::serialization_type_id::u8, offU8, (uint32_t)sizeof(layout.u8)));
		CHECK(add_runtime_field(fields, "u16", 0, ser::serialization_type_id::u16, offU16, (uint32_t)sizeof(layout.u16)));
		CHECK(add_runtime_field(fields, "s8", 0, ser::serialization_type_id::s8, offS8, (uint32_t)sizeof(layout.s8)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Ints", (uint32_t)sizeof(JsonIntsComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonIntsComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonIntsComp out{};
		ser::ser_json reader("{\"u8\":-3,\"u16\":70000,\"s8\":300.9}");
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK_FALSE(okRead);
		CHECK(out.u8 == (uint8_t)0);
		CHECK(out.u16 == (uint16_t)65535);
		CHECK(out.s8 == (int8_t)127);
	}

	SUBCASE("json_to_component reports string truncation as best-effort failure") {
		struct JsonNameComp {
			char name[4];
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonNameComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offName = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.name) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(fields, "name", 0, ser::serialization_type_id::c8, offName, (uint32_t)sizeof(layout.name)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_String_Truncate", (uint32_t)sizeof(JsonNameComp),
				ecs::DataStorageType::Table, (uint32_t)alignof(JsonNameComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonNameComp out{};
		ser::ser_json reader("{\"name\":\"abcdef\"}");
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK_FALSE(okRead);
		CHECK(strcmp(out.name, "abc") == 0);
	}

	SUBCASE("json_to_component fails on malformed raw byte arrays") {
		struct JsonRawComp {
			uint32_t a;
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();
		(void)add_runtime_component(
				cc, entity, "Runtime_Component_Json_Raw_Malformed", (uint32_t)sizeof(JsonRawComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRawComp));
		auto& item = cc.get(entity);

		{
			JsonRawComp out{};
			ser::ser_json reader("{\"$raw\":[1,2.5]}");
			bool okRead = true;
			CHECK_FALSE(ecs::json_to_component(item, &out, reader, okRead));
		}

		{
			JsonRawComp out{};
			ser::ser_json reader("{\"$raw\":[1,256]}");
			bool okRead = true;
			CHECK_FALSE(ecs::json_to_component(item, &out, reader, okRead));
		}
	}

	SUBCASE("json_to_component marks payloads without runtime fields or raw data as best-effort failures") {
		struct JsonRawComp {
			uint32_t a;
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();
		(void)add_runtime_component(
				cc, entity, "Runtime_Component_Json_No_Data", (uint32_t)sizeof(JsonRawComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonRawComp));
		auto& item = cc.get(entity);

		JsonRawComp out{};
		ser::ser_json reader("{\"foo\":1}");
		bool okRead = true;
		CHECK(ecs::json_to_component(item, &out, reader, okRead));
		CHECK_FALSE(okRead);
	}

	SUBCASE("json_to_component reports structured diagnostics") {
		struct JsonDiagComp {
			uint8_t value;
			char name[4];
		};

		TestWorld twld;
		auto& cc = wld.comp_cache_mut();
		const auto entity = wld.add();

		JsonDiagComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offValue = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.value) - pBase);
		const auto offName = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.name) - pBase);
		RuntimeFieldSet fields;
		CHECK(add_runtime_field(
				fields, "value", 0, ser::serialization_type_id::u8, offValue, (uint32_t)sizeof(layout.value)));
		CHECK(add_runtime_field(fields, "name", 0, ser::serialization_type_id::c8, offName, (uint32_t)sizeof(layout.name)));
		(void)add_runtime_component_with_fields(
				cc, entity, "Runtime_Component_Json_Diagnostics", (uint32_t)sizeof(JsonDiagComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonDiagComp), fields.fields, fields.count);
		auto& item = cc.get(entity);

		JsonDiagComp out{};
		ser::ser_json reader("{\"value\":-2,\"name\":\"abcdef\",\"unknown\":1}");
		ser::JsonDiagnostics diagnostics;
		CHECK(ecs::json_to_component(item, &out, reader, diagnostics, {}, "Runtime_Component_Json_Diagnostics"));
		CHECK(diagnostics.hasWarnings);

		bool hasUnknownField = false;
		bool hasAdjustedValue = false;
		bool hasAdjustedName = false;
		for (const auto& diag: diagnostics.items) {
			if (diag.reason == ser::JsonDiagReason::UnknownField && diag.path == "Runtime_Component_Json_Diagnostics.unknown")
				hasUnknownField = true;
			if (diag.reason == ser::JsonDiagReason::FieldValueAdjusted &&
					diag.path == "Runtime_Component_Json_Diagnostics.value")
				hasAdjustedValue = true;
			if (diag.reason == ser::JsonDiagReason::FieldValueAdjusted &&
					diag.path == "Runtime_Component_Json_Diagnostics.name")
				hasAdjustedName = true;
		}
		CHECK(hasUnknownField);
		CHECK(hasAdjustedValue);
		CHECK(hasAdjustedName);
	}
}

TEST_CASE("Serialization - runtime context init") {
	ser::bin_stream stream;

	const auto ctx = ser::serializer::bind_ctx(stream);
	ser::serializer serializer{ctx};
	CHECK(serializer.valid());

	uint32_t in = 0xDEADBEEF;
	uint32_t out = 0;
	serializer.save(in);
	serializer.seek(0);
	serializer.load(out);
	CHECK(in == out);
}

#if GAIA_ASSERT_ENABLED
TEST_CASE("Serialization - runtime serializer::check preserves backends with resize and no bytes") {
	struct ResizeOnlyStream {
		ser::bin_stream inner;
		uint32_t resizeCalls = 0;

		void save_raw(const void* src, uint32_t size, ser::serialization_type_id id) {
			inner.save_raw(src, size, id);
		}
		void load_raw(void* dst, uint32_t size, ser::serialization_type_id id) {
			inner.load_raw(dst, size, id);
		}
		uint32_t tell() const {
			return inner.tell();
		}
		void seek(uint32_t pos) {
			inner.seek(pos);
		}
		void resize(uint32_t size) {
			++resizeCalls;
			inner.resize(size);
		}
	};

	ResizeOnlyStream stream;
	auto s = ser::serializer::bind(stream);
	CHECK_FALSE(s.has_bytes());

	const uint32_t header = 0x12345678U;
	s.save(header);
	s.check(uint32_t{0xAABBCCDDU});
	CHECK(stream.resizeCalls == 0U);
	CHECK(stream.inner.bytes() == sizeof(header));

	s.seek(0);
	uint32_t out = 0;
	s.load(out);
	CHECK(out == header);
}
#endif

TEST_CASE("Serialization - simple") {
	{
		Int3 in{1, 2, 3}, out{};

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		Position in{1, 2, 3}, out{};

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		PositionSoA in{1, 2, 3}, out{};

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStruct1 in{1, 2, true, 3.12345f}, out{};

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStruct2 in{FooNonTrivial(111), 1, 2, true, 3.12345f}, out{};

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}
}

struct SerializeStructSArray {
	cnt::sarray<uint32_t, 8> arr;
	float f;
};

GAIA_MSVC_WARNING_PUSH()
GAIA_MSVC_WARNING_DISABLE(4324)

struct SerializeStructSArray_PositionSoA {
	cnt::sarray_soa<PositionSoA, 8> arr;
	float f;

	bool operator==(const SerializeStructSArray_PositionSoA& other) const {
		return f == other.f && arr == other.arr;
	}
};

GAIA_MSVC_WARNING_POP()

struct SerializeStructSArrayNonTrivial {
	cnt::sarray<FooNonTrivial, 8> arr;
	float f;

	bool operator==(const SerializeStructSArrayNonTrivial& other) const {
		return f == other.f && arr == other.arr;
	}
};

GAIA_MSVC_WARNING_PUSH()
GAIA_MSVC_WARNING_DISABLE(4324)

struct SerializeStructDArray_PositionSoA {
	cnt::darr_soa<PositionSoA> arr;
	float f;

	bool operator==(const SerializeStructDArray_PositionSoA& other) const {
		return f == other.f && arr == other.arr;
	}
};

struct SerializeStructDArray_PositionSoA_AOS {
	cnt::darr<PositionSoA> arr;
	float f;

	bool operator==(const SerializeStructDArray_PositionSoA_AOS& other) const {
		return f == other.f && arr == other.arr;
	}
};

GAIA_MSVC_WARNING_POP()

struct SerializeStructDArray {
	cnt::darr<uint32_t> arr;
	float f;
};

struct SerializeStructDArrayNonTrivial {
	cnt::darr<uint32_t> arr;
	float f;

	bool operator==(const SerializeStructDArrayNonTrivial& other) const {
		return f == other.f && arr == other.arr;
	}
};

struct SerializeCustomStructInternalDArray {
	cnt::darr<CustomStructInternal> arr;
	float f;

	bool operator==(const SerializeCustomStructInternalDArray& other) const {
		return f == other.f && arr == other.arr;
	}
};

TEST_CASE("Serialization - arrays") {
	{
		SerializeStructSArray in{}, out{};
		GAIA_EACH(in.arr) in.arr[i] = i;
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStructSArray_PositionSoA in{}, out{};
		GAIA_EACH(in.arr) {
			in.arr.view_mut<0>()[i] = (float)i;
			in.arr.view_mut<1>()[i] = (float)i;
			in.arr.view_mut<2>()[i] = (float)i;
		}
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStructSArrayNonTrivial in{}, out{};
		GAIA_EACH(in.arr) in.arr[i] = FooNonTrivial(i);
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStructDArray in{}, out{};
		in.arr.resize(10);
		GAIA_EACH(in.arr) in.arr[i] = i;
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStructDArray_PositionSoA_AOS in{}, out{};
		GAIA_FOR(10) {
			in.arr.push_back({(float)i, (float)i, (float)i});
		}
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeStructDArray_PositionSoA in{}, out{};
		GAIA_FOR(10) {
			in.arr.push_back({(float)i, (float)i, (float)i});
		}
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));
	}

	{
		SerializeCustomStructInternalDArray in{}, out{};
		in.arr.resize(10);
		for (auto& a: in.arr) {
			a.ptr = new char[5];
			a.ptr[0] = 'g';
			a.ptr[1] = 'a';
			a.ptr[2] = 'i';
			a.ptr[3] = 'a';
			a.ptr[4] = '\0';
			a.size = 5;
		}
		in.f = 3.12345f;

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(CompareSerializableTypes(in, out));

		for (auto& a: in.arr)
			delete[] a.ptr;
	}
}

TEST_CASE("Serialization - hashmap") {
	{
		gaia::cnt::map<int, CustomStruct> in{}, out{};
		GAIA_FOR(5) {
			CustomStruct str;
			str.ptr = new char[6];
			str.ptr[0] = 'g';
			str.ptr[1] = 'a';
			str.ptr[2] = 'i';
			str.ptr[3] = 'a';
			str.ptr[4] = '0' + (char)i;
			str.ptr[5] = '\0';
			str.size = 6;
			in.insert({i, str});
		}

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(in.size() == out.size());
		if (in.size() == out.size()) {
			auto it0 = in.begin();
			auto it1 = out.begin();
			while (it0 != in.end()) {
				CHECK(CompareSerializableTypes(it0->first, it1->first));
				CHECK(CompareSerializableTypes(it0->second, it1->second));
				++it0;
				++it1;
			}
		}

		for (auto& it: in)
			delete[] it.second.ptr;
	}
}

TEST_CASE("Serialization - hashset") {
	{
		gaia::cnt::set<CustomStruct> in{}, out{};
		GAIA_FOR(5) {
			CustomStruct str;
			str.ptr = new char[6];
			str.ptr[0] = 'g';
			str.ptr[1] = 'a';
			str.ptr[2] = 'i';
			str.ptr[3] = 'a';
			str.ptr[4] = '0' + (char)i;
			str.ptr[5] = '\0';
			str.size = 6;
			in.insert({str});
		}

		ser::ser_buffer_binary s;

		ser::save(s, in);
		s.seek(0);
		ser::load(s, out);

		CHECK(in.size() == out.size());
		// TODO: Hashset does not necessasrily return iterated items in the same order
		//.      in which we inserted them. Sort before comparing.
		// if (in.size() == out.size()) {
		// 	auto it0 = in.begin();
		// 	auto it1 = out.begin();
		// 	while (it0 != in.end()) {
		// 		CHECK(CompareSerializableTypes(*it0, *it1));
		// 		++it0;
		// 		++it1;
		// 	}
		// }

		for (auto& it: in)
			delete[] it.ptr;
	}
}

static uint32_t find_serialized_entity_archetype_idx(ecs::World& world, ecs::Entity entity) {
	ser::bin_stream buffer;
	world.set_serializer(buffer);
	world.save();

	auto s = ser::make_serializer(buffer);
	s.seek(0);

	uint32_t version = 0;
	uint32_t lastCoreComponentId = 0;
	uint32_t newEntities = 0;
	s.load(version);
	s.load(lastCoreComponentId);
	if (version >= 6) {
		uint32_t componentCnt = 0;
		s.load(componentCnt);
		GAIA_FOR(componentCnt) {
			ecs::Identifier entityValue = ecs::IdentifierBad;
			ecs::Identifier componentValue = ecs::IdentifierBad;
			uint32_t symbolLen = 0;
			s.load(entityValue);
			s.load(componentValue);
			s.load(symbolLen);
			s.seek(s.tell() + symbolLen);
			(void)entityValue;
			(void)componentValue;
		}
	}
	s.load(newEntities);
	(void)version;
	(void)lastCoreComponentId;

	GAIA_FOR(newEntities) {
		bool isAlive = false;
		s.load(isAlive);
		if (isAlive) {
			uint32_t idx = 0;
			uint32_t dataRaw = 0;
			uint16_t row = 0;
			uint16_t flags = 0;
			uint32_t refCnt = 0;
			uint32_t archetypeIdx = 0;
			uint32_t chunkIdx = 0;
			s.load(idx);
			s.load(dataRaw);
			s.load(row);
			s.load(flags);
			s.load(refCnt);
			s.load(archetypeIdx);
			s.load(chunkIdx);
			(void)dataRaw;
			(void)row;
			(void)flags;
			(void)refCnt;
			(void)chunkIdx;

			if (idx == entity.id())
				return archetypeIdx;
		} else {
			ecs::Identifier id = ecs::IdentifierBad;
			uint32_t nextFreeIdx = ecs::Entity::IdMask;
			s.load(id);
			s.load(nextFreeIdx);
			(void)id;
			(void)nextFreeIdx;
		}
	}

	return BadIndex;
}

static ser::bin_stream
make_legacy_named_entity_snapshot(uint32_t oldLastCoreComponentId, uint32_t archetypeIdx, const char* name) {
	ser::bin_stream buffer;
	auto s = ser::make_serializer(buffer);

	const auto legacyEntity = ecs::Entity((ecs::EntityId)(oldLastCoreComponentId + 1), 0, true, false);
	ecs::EntityContainerCtx ctx{true, false};
	auto ec = ecs::EntityContainer::create(legacyEntity.id(), legacyEntity.gen(), &ctx);
	ec.row = 0;
	ec.flags = 0;
	ec.refCnt = 1;

	s.save((uint32_t)2); // WorldSerializerVersion
	s.save(oldLastCoreComponentId);

	s.save((uint32_t)1); // newEntities
	s.save(true);
	s.save(ec.idx);
	s.save(ec.dataRaw);
	s.save(ec.row);
	s.save(ec.flags);
	s.save(ec.refCnt);
	s.save(archetypeIdx);
	s.save((uint32_t)0); // chunkIdx

	s.save((uint32_t)0); // pairsCnt
	s.save((uint32_t)ecs::Entity::IdMask);
	s.save((uint32_t)0); // freeItems

	s.save((uint32_t)1); // archetypesSize
	s.save((uint32_t)1); // idsSize
	s.save(ecs::GAIA_ID(EntityDesc));
	s.save((uint32_t)0); // firstFreeChunkIdx
	s.save(archetypeIdx);
	s.save((uint32_t)1); // chunkCnt
	s.save((uint32_t)0); // chunkIdx
	s.save((uint16_t)1); // count
	s.save((uint16_t)1); // countEnabled
	s.save((uint16_t)0); // dead
	s.save((uint16_t)0); // lifespanCountdown
	s.save(legacyEntity);
	s.save(ecs::EntityDesc{});
	s.save((uint32_t)0); // worldVersion

	s.save((uint32_t)1); // namesCnt
	s.save(legacyEntity);
	s.save(true); // isOwned
	const auto len = (uint32_t)strlen(name);
	s.save(len);
	s.save_raw(name, len, ser::serialization_type_id::c8);

	s.save((uint32_t)0); // aliasCnt

	return buffer;
}

static util::str make_binary_snapshot_json(const ser::bin_stream& buffer) {
	util::str json;
	json.append("{\"format\":1,\"binary\":[");
	const auto* pData = (const uint8_t*)buffer.data();
	GAIA_FOR(buffer.bytes()) {
		if (i != 0)
			json.append(",");
		char buf[16];
		const int n = snprintf(buf, sizeof(buf), "%u", (uint32_t)pData[i]);
		if (n > 0)
			json.append(buf, (uint32_t)n);
	}
	json.append("]}");
	return json;
}

TEST_CASE("Serialization - world self") {
	auto initComponents = [](ecs::World& w) {
		(void)w.add<Position>();
		(void)w.add<PositionSoA>();
	};

	ecs::World in;
	initComponents(in);

	ecs::Entity eats = in.add();
	ecs::Entity carrot = in.add();
	in.del(carrot);
	in.update();
	carrot = in.add();
	ecs::Entity salad = in.add();
	ecs::Entity apple = in.add();

	in.add<Position>(eats, {1, 2, 3});
	in.add<PositionSoA>(eats, {10, 20, 30});
	in.name(eats, "Eats");
	in.name(carrot, "Carrot");
	in.name(salad, "Salad");
	in.name(apple, "Apple");

	in.save();

	//--------
	in.cleanup();
	initComponents(in);
	CHECK(in.load());

	Position pos = in.get<Position>(eats);
	CHECK(pos.x == 1.f);
	CHECK(pos.y == 2.f);
	CHECK(pos.z == 3.f);

	PositionSoA pos_soa = in.get<PositionSoA>(eats);
	CHECK(pos_soa.x == 10.f);
	CHECK(pos_soa.y == 20.f);
	CHECK(pos_soa.z == 30.f);

	auto eats2 = in.get("Eats");
	auto carrot2 = in.get("Carrot");
	auto salad2 = in.get("Salad");
	auto apple2 = in.get("Apple");
	CHECK(eats2 == eats);
	CHECK(carrot2 == carrot);
	CHECK(salad2 == salad);
	CHECK(apple2 == apple);
}

TEST_CASE("Serialization - world other") {
	ecs::World in;
	auto initComponents = [](ecs::World& w) {
		(void)w.add<Position>();
		(void)w.add<PositionSoA>();
	};

	initComponents(in);

	ecs::Entity eats = in.add();
	ecs::Entity carrot = in.add();
	ecs::Entity salad = in.add();
	ecs::Entity apple = in.add();

	in.add<Position>(eats, {1, 2, 3});
	in.add<PositionSoA>(eats, {10, 20, 30});
	in.name(eats, "Eats");
	in.name(carrot, "Carrot");
	in.name(salad, "Salad");
	in.name(apple, "Apple");

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	TestWorld twld;
	initComponents(wld);
	CHECK(wld.load(buffer));

	Position pos = wld.get<Position>(eats);
	CHECK(pos.x == 1.f);
	CHECK(pos.y == 2.f);
	CHECK(pos.z == 3.f);

	PositionSoA pos_soa = in.get<PositionSoA>(eats);
	CHECK(pos_soa.x == 10.f);
	CHECK(pos_soa.y == 20.f);
	CHECK(pos_soa.z == 30.f);

	auto eats2 = wld.get("Eats");
	auto carrot2 = wld.get("Carrot");
	auto salad2 = wld.get("Salad");
	auto apple2 = wld.get("Apple");
	CHECK(eats2 == eats);
	CHECK(carrot2 == carrot);
	CHECK(salad2 == salad);
	CHECK(apple2 == apple);
}

TEST_CASE("Serialization - world rejects mismatched component registration order") {
	ecs::World in;
	const auto positionIn = in.add<Position>().entity;
	const auto accelerationIn = in.add<Acceleration>().entity;
	const auto entity = in.add();
	in.add<Position>(entity, {1.0f, 2.0f, 3.0f});
	in.add<Acceleration>(entity, {4.0f, 5.0f, 6.0f});

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	ecs::World out;
	const auto accelerationOut = out.add<Acceleration>().entity;
	const auto positionOut = out.add<Position>().entity;
	CHECK(positionIn == accelerationOut);
	CHECK(accelerationIn == positionOut);
	CHECK_FALSE(out.load(buffer));
	CHECK(out.add<Position>().entity == positionOut);
	CHECK(out.add<Acceleration>().entity == accelerationOut);
}

TEST_CASE("Serialization - world preserves Parent non-fragmenting relations") {
	ecs::World in;

	const auto root = in.add();
	const auto child = in.add();
	in.name(root, "Root");
	in.name(child, "Child");
	in.parent(child, root);

	CHECK(in.has(ecs::Pair(ecs::Parent, root)));
	CHECK(in.has(child, ecs::Pair(ecs::Parent, root)));
	CHECK(in.target(child, ecs::Parent) == root);

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	TestWorld twld;
	CHECK(wld.load(buffer));

	const auto loadedRoot = wld.get("Root");
	const auto loadedChild = wld.get("Child");
	CHECK(loadedRoot == root);
	CHECK(loadedChild == child);
	CHECK(wld.has(ecs::Pair(ecs::Parent, loadedRoot)));
	CHECK(wld.has(loadedChild, ecs::Pair(ecs::Parent, loadedRoot)));
	CHECK(wld.target(loadedChild, ecs::Parent) == loadedRoot);

	cnt::darray<ecs::Entity> sources;
	wld.sources(ecs::Parent, loadedRoot, [&](ecs::Entity source) {
		sources.push_back(source);
	});
	CHECK(sources.size() == 1);
	if (!sources.empty())
		CHECK(sources[0] == loadedChild);
}

TEST_CASE("Serialization - world preserves Is relations and prefab inheritance") {
	ecs::World in;
	const auto position = in.add<Position>().entity;
	in.add(position, ecs::Pair(ecs::OnInstantiate, ecs::Inherit));

	const auto base = in.add();
	const auto derived = in.add();
	const auto leaf = in.add();
	in.name(base, "Base");
	in.name(derived, "Derived");
	in.name(leaf, "Leaf");
	in.as(derived, base);
	in.as(leaf, derived);

	const auto prefab = in.prefab();
	in.name(prefab, "Prefab");
	in.add<Position>(prefab, {1.0f, 2.0f, 3.0f});
	const auto instance = in.instantiate(prefab);
	in.name(instance, "Instance");

	CHECK(in.is(leaf, base));
	CHECK(in.has<Position>(instance));

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	TestWorld twld;
	(void)wld.add<Position>();
	CHECK(wld.load(buffer));

	const auto loadedBase = wld.get("Base");
	const auto loadedDerived = wld.get("Derived");
	const auto loadedLeaf = wld.get("Leaf");
	const auto loadedPrefab = wld.get("Prefab");
	const auto loadedInstance = wld.get("Instance");
	CHECK(loadedBase == base);
	CHECK(loadedLeaf == leaf);
	CHECK(loadedInstance == instance);

	// Entity inheritance
	CHECK(wld.has(loadedDerived, ecs::Pair(ecs::Is, loadedBase)));
	CHECK(wld.has(loadedLeaf, ecs::Pair(ecs::Is, loadedDerived)));
	CHECK(wld.is(loadedDerived, loadedBase));
	CHECK(wld.is(loadedLeaf, loadedBase));
	CHECK(wld.uquery().is(loadedBase).count() == 3);

	// Prefab instances keep reading data from their prefab
	CHECK(wld.is(loadedInstance, loadedPrefab));
	CHECK(wld.has<Position>(loadedInstance));
	CHECK_FALSE(wld.has_direct(loadedInstance, position));
	if (wld.has<Position>(loadedInstance)) {
		const auto& pos = wld.get<Position>(loadedInstance);
		CHECK(pos.x == 1.0f);
		CHECK(pos.y == 2.0f);
		CHECK(pos.z == 3.0f);
	}
	CHECK(wld.uquery().all<Position>().count() == 1);

	// New edges keep working on top of the loaded ones
	const auto newLeaf = wld.add();
	wld.as(newLeaf, loadedLeaf);
	CHECK(wld.is(newLeaf, loadedBase));
	CHECK(wld.uquery().is(loadedBase).count() == 4);

	// JSON snapshots load through the same path
	bool okJson = false;
	const auto json = in.save_json(okJson);
	CHECK(okJson);
	TestWorld twldJson;
	(void)twldJson.m_w.add<Position>();
	CHECK(twldJson.m_w.load_json(json));
	auto& wj = twldJson.m_w;
	CHECK(wj.is(wj.get("Leaf"), wj.get("Base")));
	CHECK(wj.is(wj.get("Instance"), wj.get("Prefab")));
	CHECK(wj.has<Position>(wj.get("Instance")));
	CHECK(wj.uquery().all<Position>().count() == 1);
}

TEST_CASE("Serialization - world preserves exact pair records") {
	ecs::World in;
	(void)in.add<Position>();

	const auto relation = in.add();
	const auto target = in.add();
	const auto owner = in.add();
	const auto pair = ecs::Pair(relation, target);
	in.add(owner, pair);
	in.add<Position>(pair, {1.0f, 2.0f, 3.0f});

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	TestWorld twld;
	(void)wld.add<Position>();
	CHECK(wld.load(buffer));
	CHECK(wld.has(pair));
	CHECK(wld.has(owner, pair));
	CHECK(wld.has<Position>(pair));
	const auto& position = wld.get<Position>(pair);
	CHECK(position.x == 1.0f);
	CHECK(position.y == 2.0f);
	CHECK(position.z == 3.0f);
	CHECK(wld.query().all<Position>().count() == 1);
}

TEST_CASE("Serialization - world preserves sparse component payloads") {
	SUBCASE("fragmenting typed sparse payload") {
		ecs::World in;
		(void)in.add<PositionSparse>();
		const auto entity = in.add();
		in.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		(void)out.add<PositionSparse>();
		CHECK(out.load(buffer));
		CHECK(out.has<PositionSparse>(entity));
		if (out.has<PositionSparse>(entity)) {
			const auto& value = out.get<PositionSparse>(entity);
			CHECK(value.x == 1.0f);
			CHECK(value.y == 2.0f);
			CHECK(value.z == 3.0f);
		}
	}

	SUBCASE("fragmenting sparse relationship payload") {
		ecs::World in;
		const auto relation = in.add<PositionSparse>().entity;
		const auto target = in.add();
		const auto owner = in.add();
		const auto pair = ecs::Pair(relation, target);
		in.add<PositionSparse>(owner, pair, {7.0f, 8.0f, 9.0f});

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		CHECK(out.add<PositionSparse>().entity == relation);
		CHECK(out.load(buffer));
		CHECK(out.has(owner, pair));
		if (out.has(owner, pair)) {
			const auto& value = out.get<PositionSparse>(owner, pair);
			CHECK(value.x == 7.0f);
			CHECK(value.y == 8.0f);
			CHECK(value.z == 9.0f);
		}
	}

	SUBCASE("non-fragmenting sparse relationship payload") {
		ecs::World in;
		const auto relation = in.add<PositionSparse>().entity;
		in.add(relation, ecs::Exclusive);
		in.add(relation, ecs::DontFragment);
		const auto target = in.add();
		const auto owner = in.add();
		const auto pair = ecs::Pair(relation, target);
		const auto* pArchetype = in.fetch(owner).pArchetype;
		in.add<PositionSparse>(owner, pair, {10.0f, 11.0f, 12.0f});
		CHECK(in.fetch(owner).pArchetype == pArchetype);

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		CHECK(out.add<PositionSparse>().entity == relation);
		out.add(relation, ecs::Exclusive);
		out.add(relation, ecs::DontFragment);
		CHECK(out.load(buffer));
		CHECK(out.has(owner, pair));
		if (out.has(owner, pair)) {
			const auto& value = out.get<PositionSparse>(owner, pair);
			CHECK(value.x == 10.0f);
			CHECK(value.y == 11.0f);
			CHECK(value.z == 12.0f);
		}
	}

	SUBCASE("non-fragmenting typed sparse payloads on entity and exact pair") {
		ecs::World in;
		const auto sparse = in.add<PositionSparse>().entity;
		in.add(sparse, ecs::DontFragment);
		const auto relation = in.add();
		const auto target = in.add();
		const auto owner = in.add();
		const auto pair = ecs::Pair(relation, target);
		in.add(owner, pair);
		in.add<PositionSparse>(relation, {4.0f, 5.0f, 6.0f});
		in.add<PositionSparse>(pair, {7.0f, 8.0f, 9.0f});

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		const auto outSparse = out.add<PositionSparse>().entity;
		out.add(outSparse, ecs::DontFragment);
		CHECK(out.load(buffer));
		CHECK(out.has<PositionSparse>(relation));
		CHECK(out.has<PositionSparse>(pair));
		if (out.has<PositionSparse>(relation) && out.has<PositionSparse>(pair)) {
			CHECK(out.get<PositionSparse>(relation).x == 4.0f);
			CHECK(out.get<PositionSparse>(pair).x == 7.0f);
		}
		CHECK(out.query().all<PositionSparse>().count() == 2);
	}

	SUBCASE("non-fragmenting runtime sparse payload") {
		ecs::World in;
		const auto& runtimeItem = add_runtime_component(
				in, "Serialized_Runtime_Sparse_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
				(uint32_t)alignof(Position));
		const auto runtime = runtimeItem.entity;
		in.add(runtime, ecs::DontFragment);
		const auto entity = in.add();
		in.add(entity, runtime, Position{10.0f, 11.0f, 12.0f});

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		const auto& outRuntimeItem = add_runtime_component(
				out, "Serialized_Runtime_Sparse_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
				(uint32_t)alignof(Position));
		const auto outRuntime = outRuntimeItem.entity;
		out.add(outRuntime, ecs::DontFragment);
		CHECK(outRuntime == runtime);
		CHECK(out.load(buffer));
		CHECK(out.has(entity, runtime));
		if (out.has(entity, runtime)) {
			const auto& value = out.get<Position>(entity, runtime);
			CHECK(value.x == 10.0f);
			CHECK(value.y == 11.0f);
			CHECK(value.z == 12.0f);
		}
	}

	SUBCASE("non-fragmenting empty tag") {
		ecs::World in;
		(void)in.add<SerializedEmptyDontFragmentTag>();
		const auto entity = in.add();
		const auto* pArchetypeBefore = in.fetch(entity).pArchetype;
		in.add<SerializedEmptyDontFragmentTag>(entity);
		CHECK(in.fetch(entity).pArchetype == pArchetypeBefore);
		CHECK_FALSE(in.fetch(entity).pArchetype->has(in.add<SerializedEmptyDontFragmentTag>().entity));

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		const auto& outItem = out.add<SerializedEmptyDontFragmentTag>();
		CHECK(out.load(buffer));
		CHECK(out.has<SerializedEmptyDontFragmentTag>(entity));
		CHECK_FALSE(out.fetch(entity).pArchetype->has(outItem.entity));
		CHECK(out.query().all<SerializedEmptyDontFragmentTag>().count() == 1);

		bool okJson = false;
		const auto json = in.save_json(okJson);
		CHECK(okJson);
		ecs::World outJson;
		(void)outJson.add<SerializedEmptyDontFragmentTag>();
		CHECK(outJson.load_json(json));
		CHECK(outJson.has<SerializedEmptyDontFragmentTag>(entity));
		CHECK(outJson.query().all<SerializedEmptyDontFragmentTag>().count() == 1);
	}

	SUBCASE("non-fragmenting empty tag without destination registration") {
		ecs::World in;
		(void)in.add<SerializedEmptyDontFragmentTag>();
		const auto entity = in.add();
		in.add<SerializedEmptyDontFragmentTag>(entity);

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		CHECK_FALSE(out.load(buffer));

		bool okJson = false;
		const auto json = in.save_json(okJson);
		CHECK(okJson);
		ecs::World outJson;
		(void)outJson.load_json(json);
		if (outJson.valid(entity))
			CHECK_FALSE(outJson.has<SerializedEmptyDontFragmentTag>(entity));
	}

	SUBCASE("custom sparse serializer") {
		ecs::World in;
		(void)in.add<SparseSerializedValue>();
		const auto entity = in.add();
		in.add<SparseSerializedValue>(entity, {42});

		ser::bin_stream buffer;
		in.set_serializer(buffer);
		in.save();

		ecs::World out;
		(void)out.add<SparseSerializedValue>();
		CHECK(out.load(buffer));
		CHECK(out.has<SparseSerializedValue>(entity));
		if (out.has<SparseSerializedValue>(entity))
			CHECK(out.get<SparseSerializedValue>(entity).value == 42);
	}
}

TEST_CASE("Serialization - world preserves non-fragmenting edges on exact pair sources") {
	ecs::World in;

	const auto relation = in.add();
	const auto target = in.add();
	const auto owner = in.add();
	const auto rootA = in.add();
	const auto rootB = in.add();
	const auto pair = ecs::Pair(relation, target);
	in.add(owner, pair);
	in.parent(relation, rootA);
	in.parent(pair, rootB);

	ser::bin_stream buffer;
	in.set_serializer(buffer);
	in.save();

	TestWorld twld;
	CHECK(wld.load(buffer));
	CHECK(wld.has(pair));
	CHECK(wld.target(relation, ecs::Parent) == rootA);
	CHECK(wld.target(pair, ecs::Parent) == rootB);
	CHECK(wld.query().all(ecs::Pair(ecs::Parent, ecs::All)).count() == 2);

	cnt::darray<ecs::Entity> sources;
	wld.sources(ecs::Parent, rootB, [&](ecs::Entity source) {
		sources.push_back(source);
	});
	CHECK(sources.size() == 1);
	if (sources.size() == 1)
		CHECK(sources[0] == (ecs::Entity)pair);
}

TEST_CASE("Serialization - world compatibility when core components are added later") {
	TestWorld archetypeWorld;
	const auto warmup = archetypeWorld.m_w.add();
	archetypeWorld.m_w.name(warmup, "Warmup");

	const auto archetypeIdx = find_serialized_entity_archetype_idx(archetypeWorld.m_w, warmup);
	CHECK(archetypeIdx != BadIndex);
	if (archetypeIdx == BadIndex)
		return;

	const auto currLastCoreComponentId = ecs::GAIA_ID(LastCoreComponent).id();
	CHECK(currLastCoreComponentId > 0);
	if (currLastCoreComponentId == 0)
		return;
	auto legacyBuffer = make_legacy_named_entity_snapshot(currLastCoreComponentId - 1, archetypeIdx, "Legacy");

	TestWorld twldOut;
	CHECK(twldOut.m_w.load(legacyBuffer));

	const auto legacy = twldOut.m_w.get("Legacy");
	CHECK(legacy != ecs::EntityBad);
	CHECK(legacy.id() == currLastCoreComponentId + 1);

	const auto next = twldOut.m_w.add();
	CHECK(next.id() == legacy.id() + 1);
}

TEST_CASE("Serialization - world json") {
	TestWorld twld;
	(void)wld.add<Position>();
	(void)wld.add<PositionSoA>();

	const auto e = wld.add();
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.add<PositionSoA>(e, {10.0f, 20.0f, 30.0f});
	wld.name(e, "Player");

	ser::ser_json writer;
	const bool ok = wld.save_json(writer);
	CHECK(ok);

	const auto& json = writer.str();
	CHECK(json.find("\"format\":1") != BadIndex);
	CHECK(json.find("\"name\":\"Player\"") != BadIndex);
	CHECK(json.find("\"Position\":{\"$raw\":[") != BadIndex);
	CHECK(json.find("\"PositionSoA\":{\"$raw\":[") != BadIndex);

	bool okStr = false;
	const auto jsonStr = wld.save_json(okStr);
	CHECK(okStr);
	CHECK(jsonStr.find("\"format\":1") != BadIndex);
	CHECK(jsonStr.find("\"binary\":[") != BadIndex);

	TestWorld twldOut;
	(void)twldOut.m_w.add<Position>();
	(void)twldOut.m_w.add<PositionSoA>();
	CHECK(twldOut.m_w.load_json(jsonStr));

	const auto loaded = twldOut.m_w.get("Player");
	CHECK(loaded != ecs::EntityBad);

	const auto posLoaded = twldOut.m_w.get<Position>(loaded);
	CHECK(posLoaded.x == 1.0f);
	CHECK(posLoaded.y == 2.0f);
	CHECK(posLoaded.z == 3.0f);

	const auto posSoaLoaded = twldOut.m_w.get<PositionSoA>(loaded);
	CHECK(posSoaLoaded.x == 10.0f);
	CHECK(posSoaLoaded.y == 20.0f);
	CHECK(posSoaLoaded.z == 30.0f);

	CHECK_FALSE(twldOut.m_w.load_json("{\"format\":1}"));

	ser::ser_json noBinaryWriter;
	const bool okNoBinary = wld.save_json(noBinaryWriter, ser::JsonSaveFlags::RawFallback);
	CHECK(okNoBinary);
	CHECK(noBinaryWriter.str().find("\"binary\":[") == BadIndex);
	TestWorld twldNoBinary;
	(void)twldNoBinary.m_w.add<Position>();
	(void)twldNoBinary.m_w.add<PositionSoA>();
	CHECK_FALSE(twldNoBinary.m_w.load_json(noBinaryWriter.str()));

	ser::ser_json strictWriter;
	const bool okStrict = wld.save_json(strictWriter, ser::JsonSaveFlags::BinarySnapshot /*no raw fallback on purpose*/);
	CHECK_FALSE(okStrict);
	CHECK(strictWriter.str().find("\"PositionSoA\":null") != BadIndex);
	ser::ser_json strictNoBinaryWriter;
	const bool okStrictNoBinary = wld.save_json(strictNoBinaryWriter, ser::JsonSaveFlags::None);
	CHECK_FALSE(okStrictNoBinary);
	TestWorld twldStrictNoBinary;
	(void)twldStrictNoBinary.m_w.add<Position>();
	(void)twldStrictNoBinary.m_w.add<PositionSoA>();
	CHECK_FALSE(twldStrictNoBinary.m_w.load_json(strictNoBinaryWriter.str()));

	TestWorld twldNoBinaryDiag;
	(void)twldNoBinaryDiag.m_w.add<Position>();
	(void)twldNoBinaryDiag.m_w.add<PositionSoA>();
	ser::JsonDiagnostics noBinaryDiagnostics;
	CHECK(twldNoBinaryDiag.m_w.load_json(noBinaryWriter.str(), noBinaryDiagnostics));
	CHECK(noBinaryDiagnostics.hasWarnings);
	bool hasSoaRawWarning = false;
	for (const auto& diag: noBinaryDiagnostics.items) {
		if (diag.reason == ser::JsonDiagReason::SoaRawUnsupported) {
			hasSoaRawWarning = true;
			break;
		}
	}
	CHECK(hasSoaRawWarning);

	ser::JsonDiagnostics missingArchetypesDiagnostics;
	CHECK_FALSE(twldNoBinaryDiag.m_w.load_json("{\"format\":1}", missingArchetypesDiagnostics));
	CHECK(missingArchetypesDiagnostics.hasErrors);
	bool hasMissingArchetypesError = false;
	for (const auto& diag: missingArchetypesDiagnostics.items) {
		if (diag.reason == ser::JsonDiagReason::MissingArchetypesSection) {
			hasMissingArchetypesError = true;
			break;
		}
	}
	CHECK(hasMissingArchetypesError);

	ser::JsonDiagnostics missingFormatDiagnostics;
	CHECK_FALSE(twldNoBinaryDiag.m_w.load_json("{\"archetypes\":[]}", missingFormatDiagnostics));
	CHECK(missingFormatDiagnostics.hasErrors);
	bool hasMissingFormatError = false;
	for (const auto& diag: missingFormatDiagnostics.items) {
		if (diag.reason == ser::JsonDiagReason::MissingFormatField) {
			hasMissingFormatError = true;
			break;
		}
	}
	CHECK(hasMissingFormatError);

	ser::JsonDiagnostics unsupportedFormatDiagnostics;
	CHECK_FALSE(twldNoBinaryDiag.m_w.load_json("{\"format\":2,\"archetypes\":[]}", unsupportedFormatDiagnostics));
	CHECK(unsupportedFormatDiagnostics.hasErrors);
	bool hasUnsupportedFormatError = false;
	for (const auto& diag: unsupportedFormatDiagnostics.items) {
		if (diag.reason == ser::JsonDiagReason::UnsupportedFormatVersion) {
			hasUnsupportedFormatError = true;
			break;
		}
	}
	CHECK(hasUnsupportedFormatError);
}

TEST_CASE("Serialization - world json with plain entities used as tags") {
	TestWorld twld;
	(void)wld.add<Position>();

	// Plain entities used as tags have no component cache item
	const auto marked = wld.add();
	wld.name(marked, "Marked");
	const auto unnamed = wld.add();

	const auto e = wld.add();
	wld.name(e, "Player");
	wld.add<Position>(e, {1.0f, 2.0f, 3.0f});
	wld.add(e, marked);
	wld.add(e, unnamed);

	ser::ser_json semanticWriter;
	CHECK(wld.save_json(semanticWriter, ser::JsonSaveFlags::RawFallback));
	const auto& semanticJson = semanticWriter.str();
	CHECK(semanticJson.find("\"Marked\":true") != BadIndex);
	CHECK(semanticJson.find("\"<unnamed>\":true") != BadIndex);
	CHECK(semanticJson.find("\"Position\":{\"$raw\":[") != BadIndex);

	// The binary snapshot restores the tags
	ser::ser_json writer;
	CHECK(wld.save_json(writer));

	TestWorld twldOut;
	(void)twldOut.m_w.add<Position>();
	CHECK(twldOut.m_w.load_json(writer.str()));

	const auto loaded = twldOut.m_w.get("Player");
	const auto markedLoaded = twldOut.m_w.get("Marked");
	CHECK(loaded != ecs::EntityBad);
	CHECK(markedLoaded != ecs::EntityBad);
	if (loaded == ecs::EntityBad || markedLoaded == ecs::EntityBad)
		return;
	CHECK(twldOut.m_w.has(loaded, markedLoaded));
	CHECK(twldOut.m_w.get<Position>(loaded).y == 2.0f);
}

TEST_CASE("Serialization - semantic world json preserves sparse component payloads") {
	SUBCASE("fragmenting sparse payload") {
		ecs::World in;
		(void)in.add<SparseSerializedValue>();
		const auto entity = in.add();
		in.name(entity, "SparseFragmenting");
		in.add<SparseSerializedValue>(entity, {42});

		ser::ser_json writer;
		CHECK(in.save_json(writer, ser::JsonSaveFlags::RawFallback));
		CHECK(writer.str().find("\"SparseSerializedValue\":{\"$raw\":[42,0,0,0]}") != BadIndex);

		ecs::World out;
		(void)out.add<SparseSerializedValue>();
		ser::JsonDiagnostics diagnostics;
		CHECK(out.load_json(writer.str(), diagnostics));
		const auto loaded = out.get("SparseFragmenting");
		CHECK(loaded != ecs::EntityBad);
		CHECK(out.has<SparseSerializedValue>(loaded));
		if (out.has<SparseSerializedValue>(loaded))
			CHECK(out.get<SparseSerializedValue>(loaded).value == 42);
	}

	SUBCASE("non-fragmenting sparse payload") {
		ecs::World in;
		const auto sparse = in.add<SparseSerializedValue>().entity;
		in.add(sparse, ecs::DontFragment);
		const auto entity = in.add();
		in.name(entity, "SparseNonFragmenting");
		in.add<SparseSerializedValue>(entity, {99});

		ser::ser_json writer;
		CHECK(in.save_json(writer, ser::JsonSaveFlags::RawFallback));
		CHECK(writer.str().find("\"SparseSerializedValue\":{\"$raw\":[99,0,0,0]}") != BadIndex);

		ecs::World out;
		const auto outSparse = out.add<SparseSerializedValue>().entity;
		out.add(outSparse, ecs::DontFragment);
		ser::JsonDiagnostics diagnostics;
		CHECK(out.load_json(writer.str(), diagnostics));
		const auto loaded = out.get("SparseNonFragmenting");
		CHECK(loaded != ecs::EntityBad);
		CHECK(out.has<SparseSerializedValue>(loaded));
		if (out.has<SparseSerializedValue>(loaded))
			CHECK(out.get<SparseSerializedValue>(loaded).value == 99);
	}

	SUBCASE("non-fragmenting runtime sparse payload") {
		ecs::World in;
		const auto& runtimeItem = add_runtime_component(
				in, "Semantic_Runtime_Sparse_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
				(uint32_t)alignof(Position));
		const auto runtime = runtimeItem.entity;
		in.add(runtime, ecs::DontFragment);
		const auto entity = in.add();
		in.name(entity, "RuntimeSparseNonFragmenting");
		in.add(entity, runtime, Position{10.0f, 20.0f, 30.0f});

		ser::ser_json writer;
		CHECK(in.save_json(writer, ser::JsonSaveFlags::RawFallback));

		ecs::World out;
		const auto& outRuntimeItem = add_runtime_component(
				out, "Semantic_Runtime_Sparse_Position", (uint32_t)sizeof(Position), ecs::DataStorageType::Sparse,
				(uint32_t)alignof(Position));
		const auto outRuntime = outRuntimeItem.entity;
		out.add(outRuntime, ecs::DontFragment);
		CHECK(outRuntime == runtime);
		ser::JsonDiagnostics diagnostics;
		CHECK(out.load_json(writer.str(), diagnostics));
		const auto loaded = out.get("RuntimeSparseNonFragmenting");
		CHECK(loaded != ecs::EntityBad);
		CHECK(out.has(loaded, runtime));
		if (out.has(loaded, runtime)) {
			const auto& value = out.get<Position>(loaded, runtime);
			CHECK(value.x == 10.0f);
			CHECK(value.y == 20.0f);
			CHECK(value.z == 30.0f);
		}
	}
}

TEST_CASE("Serialization - semantic world json only recognizes a top-level binary snapshot") {
	ecs::World in;
	const auto& binaryItem = add_runtime_component(
			in, "binary", (uint32_t)sizeof(Position), ecs::DataStorageType::Table, (uint32_t)alignof(Position));
	const auto binaryComponent = binaryItem.entity;
	const auto entity = in.add();
	in.name(entity, "BinaryKeyOwner");
	in.add(entity, binaryComponent, Position{1.0f, 2.0f, 3.0f});

	ser::ser_json writer;
	CHECK(in.save_json(writer, ser::JsonSaveFlags::RawFallback));
	CHECK(writer.str().find("\"binary\":{\"$raw\":[") != BadIndex);

	ecs::World out;
	const auto& outBinaryItem = add_runtime_component(
			out, "binary", (uint32_t)sizeof(Position), ecs::DataStorageType::Table, (uint32_t)alignof(Position));
	CHECK(outBinaryItem.entity == binaryComponent);
	ser::JsonDiagnostics diagnostics;
	CHECK(out.load_json(writer.str(), diagnostics));
	const auto loaded = out.get("BinaryKeyOwner");
	CHECK(loaded != ecs::EntityBad);
	CHECK(out.has(loaded, binaryComponent));
	if (out.has(loaded, binaryComponent)) {
		const auto& value = out.get<Position>(loaded, binaryComponent);
		CHECK(value.x == 1.0f);
		CHECK(value.y == 2.0f);
		CHECK(value.z == 3.0f);
	}
}

TEST_CASE("Serialization - world json compatibility when core components are added later") {
	TestWorld archetypeWorld;
	const auto warmup = archetypeWorld.m_w.add();
	archetypeWorld.m_w.name(warmup, "Warmup");

	const auto archetypeIdx = find_serialized_entity_archetype_idx(archetypeWorld.m_w, warmup);
	CHECK(archetypeIdx != BadIndex);
	if (archetypeIdx == BadIndex)
		return;

	const auto currLastCoreComponentId = ecs::GAIA_ID(LastCoreComponent).id();
	CHECK(currLastCoreComponentId > 0);
	if (currLastCoreComponentId == 0)
		return;
	auto legacyBuffer = make_legacy_named_entity_snapshot(currLastCoreComponentId - 1, archetypeIdx, "LegacyJson");
	const auto json = make_binary_snapshot_json(legacyBuffer);

	TestWorld twldOut;
	CHECK(twldOut.m_w.load_json(json.data(), json.size()));

	const auto legacy = twldOut.m_w.get("LegacyJson");
	CHECK(legacy != ecs::EntityBad);
	CHECK(legacy.id() == currLastCoreComponentId + 1);
}

TEST_CASE("Serialization - world json runtime fields nested arrays") {
	struct Vec3 {
		float x, y, z;
	};
	struct JsonComplexComp {
		Vec3 transform[2];
		uint16_t itemCounts[3];
		bool active[2];
		char label[12];
	};

	auto register_component = [](ecs::World& world) -> ecs::ComponentCacheItem& {
		JsonComplexComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offT0X = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.transform[0].x) - pBase);
		const auto offT0Y = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.transform[0].y) - pBase);
		const auto offT0Z = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.transform[0].z) - pBase);
		const auto offT1X = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.transform[1].x) - pBase);
		const auto offT1Y = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.transform[1].y) - pBase);
		const auto offT1Z = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.transform[1].z) - pBase);
		const auto offCount0 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.itemCounts[0]) - pBase);
		const auto offCount1 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.itemCounts[1]) - pBase);
		const auto offCount2 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.itemCounts[2]) - pBase);
		const auto offActive0 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.active[0]) - pBase);
		const auto offActive1 = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.active[1]) - pBase);
		const auto offLabel = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.label[0]) - pBase);

		RuntimeFieldSet fields;
		CHECK(add_runtime_field(
				fields, "transform[0].x", 0, ser::serialization_type_id::f32, offT0X, (uint32_t)sizeof(layout.transform[0].x)));
		CHECK(add_runtime_field(
				fields, "transform[0].y", 0, ser::serialization_type_id::f32, offT0Y, (uint32_t)sizeof(layout.transform[0].y)));
		CHECK(add_runtime_field(
				fields, "transform[0].z", 0, ser::serialization_type_id::f32, offT0Z, (uint32_t)sizeof(layout.transform[0].z)));
		CHECK(add_runtime_field(
				fields, "transform[1].x", 0, ser::serialization_type_id::f32, offT1X, (uint32_t)sizeof(layout.transform[1].x)));
		CHECK(add_runtime_field(
				fields, "transform[1].y", 0, ser::serialization_type_id::f32, offT1Y, (uint32_t)sizeof(layout.transform[1].y)));
		CHECK(add_runtime_field(
				fields, "transform[1].z", 0, ser::serialization_type_id::f32, offT1Z, (uint32_t)sizeof(layout.transform[1].z)));
		CHECK(add_runtime_field(
				fields, "itemCounts[0]", 0, ser::serialization_type_id::u16, offCount0,
				(uint32_t)sizeof(layout.itemCounts[0])));
		CHECK(add_runtime_field(
				fields, "itemCounts[1]", 0, ser::serialization_type_id::u16, offCount1,
				(uint32_t)sizeof(layout.itemCounts[1])));
		CHECK(add_runtime_field(
				fields, "itemCounts[2]", 0, ser::serialization_type_id::u16, offCount2,
				(uint32_t)sizeof(layout.itemCounts[2])));
		CHECK(add_runtime_field(
				fields, "active[0]", 0, ser::serialization_type_id::b, offActive0, (uint32_t)sizeof(layout.active[0])));
		CHECK(add_runtime_field(
				fields, "active[1]", 0, ser::serialization_type_id::b, offActive1, (uint32_t)sizeof(layout.active[1])));
		CHECK(add_runtime_field(
				fields, "label", 0, ser::serialization_type_id::c8, offLabel, (uint32_t)sizeof(layout.label)));

		return add_runtime_component_with_fields(
				world, "Runtime_Component_Json_Complex", (uint32_t)sizeof(JsonComplexComp), ecs::DataStorageType::Table,
				(uint32_t)alignof(JsonComplexComp), fields.fields, fields.count);
	};

	TestWorld twld;
	auto& comp = register_component(wld);

	const auto e = wld.add();
	JsonComplexComp value{};
	value.transform[0] = {1.25f, 2.5f, 3.75f};
	value.transform[1] = {4.0f, 5.25f, 6.5f};
	value.itemCounts[0] = 11;
	value.itemCounts[1] = 22;
	value.itemCounts[2] = 33;
	value.active[0] = true;
	value.active[1] = false;
	GAIA_STRCPY(value.label, sizeof(value.label), "crate");
	CHECK(wld.add_raw(e, comp.entity, &value, (uint32_t)sizeof(value)));
	wld.name(e, "ComplexEntity");

	ser::ser_json writer;
	CHECK(wld.save_json(writer));
	const auto& json = writer.str();
	const auto compSymbol = wld.symbol(comp.entity);
	util::str jsonCompPrefix;
	jsonCompPrefix.append('"');
	jsonCompPrefix.append(compSymbol);
	jsonCompPrefix.append("\":{\"transform[0].x\":1.25");
	CHECK(json.find(jsonCompPrefix.view()) != BadIndex);
	CHECK(json.find("\"transform[1].z\":6.5") != BadIndex);
	CHECK(json.find("\"itemCounts[2]\":33") != BadIndex);
	CHECK(json.find("\"active[0]\":true") != BadIndex);
	CHECK(json.find("\"label\":\"crate\"") != BadIndex);

	TestWorld twldOut;
	auto& compOut = register_component(twldOut.m_w);
	CHECK(twldOut.m_w.load_json(json));

	const auto loaded = twldOut.m_w.get("ComplexEntity");
	CHECK(loaded != ecs::EntityBad);
	const auto loadedPayload = twldOut.m_w.get_raw(loaded, compOut.entity);
	CHECK(loadedPayload.valid());
	CHECK(loadedPayload.size == sizeof(JsonComplexComp));
	CHECK(loadedPayload.data != nullptr);
	JsonComplexComp loadedComp{};
	memcpy(&loadedComp, loadedPayload.data, sizeof(loadedComp));
	CHECK(loadedComp.transform[0].x == 1.25f);
	CHECK(loadedComp.transform[0].y == 2.5f);
	CHECK(loadedComp.transform[0].z == 3.75f);
	CHECK(loadedComp.transform[1].x == 4.0f);
	CHECK(loadedComp.transform[1].y == 5.25f);
	CHECK(loadedComp.transform[1].z == 6.5f);
	CHECK(loadedComp.itemCounts[0] == 11);
	CHECK(loadedComp.itemCounts[1] == 22);
	CHECK(loadedComp.itemCounts[2] == 33);
	CHECK(loadedComp.active[0] == true);
	CHECK(loadedComp.active[1] == false);
	CHECK(strcmp(loadedComp.label, "crate") == 0);
}

TEST_CASE("Serialization - world json runtime semantic nested metadata") {
	struct Vec3 {
		float x, y, z;
	};
	struct RuntimeTransformComp {
		int32_t id;
		Vec3 position;
		Vec3 samples[2];
		uint32_t mode;
	};

	auto register_component = [](ecs::World& world) -> ecs::ComponentCacheItem& {
		RuntimeTransformComp layout{};
		const auto* pBase = reinterpret_cast<const uint8_t*>(&layout);
		const auto offId = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.id) - pBase);
		const auto offPosition = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.position) - pBase);
		const auto offSamples = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.samples) - pBase);
		const auto offMode = (uint32_t)(reinterpret_cast<const uint8_t*>(&layout.mode) - pBase);

		const ecs::RuntimeFieldInit vec3Fields[] = {
				{util::str_view("x"), ecs::F32, 0, 0}, //
				{util::str_view("y"), ecs::F32, 4, 0}, //
				{util::str_view("z"), ecs::F32, 8, 0} //
		};
		ecs::ComponentDesc vec3Desc{};
		vec3Desc.name = runtime_component_name_view("Runtime_Type_World_Json_Vec3");
		vec3Desc.size = (uint32_t)sizeof(Vec3);
		vec3Desc.alig = (uint32_t)alignof(Vec3);
		vec3Desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		vec3Desc.runtimeType.fields = vec3Fields;
		vec3Desc.runtimeType.fieldCount = 3;
		auto& vec3Type = world.add(vec3Desc);

		ecs::ComponentDesc vec3ArrayDesc{};
		vec3ArrayDesc.name = runtime_component_name_view("Runtime_Type_World_Json_Vec3_Array_2");
		vec3ArrayDesc.size = (uint32_t)sizeof(Vec3) * 2;
		vec3ArrayDesc.alig = (uint32_t)alignof(Vec3);
		vec3ArrayDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
		vec3ArrayDesc.runtimeType.elementType = vec3Type.entity;
		vec3ArrayDesc.runtimeType.elementCount = 2;
		auto& vec3ArrayType = world.add(vec3ArrayDesc);

		const ecs::RuntimeConstantInit modeConstants[] = {
				{util::str_view("Idle"), 0}, //
				{util::str_view("Move"), 1}, //
				{util::str_view("Jump"), 2} //
		};
		ecs::ComponentDesc modeDesc{};
		modeDesc.name = runtime_component_name_view("Runtime_Type_World_Json_Mode");
		modeDesc.size = (uint32_t)sizeof(uint32_t);
		modeDesc.alig = (uint32_t)alignof(uint32_t);
		modeDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		modeDesc.runtimeType.underlyingType = ecs::U32;
		modeDesc.runtimeType.constants = modeConstants;
		modeDesc.runtimeType.constantCount = 3;
		auto& modeType = world.add(modeDesc);

		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("id"), ecs::S32, offId, 0}, //
				{util::str_view("position"), vec3Type.entity, offPosition, 0}, //
				{util::str_view("samples"), vec3ArrayType.entity, offSamples, 0}, //
				{util::str_view("mode"), modeType.entity, offMode, 0} //
		};
		return add_runtime_component_with_fields(
				world, "Runtime_Component_World_Json_Semantic_Nested", (uint32_t)sizeof(RuntimeTransformComp),
				ecs::DataStorageType::Table, (uint32_t)alignof(RuntimeTransformComp), fields, 4);
	};

	TestWorld twld;
	auto& comp = register_component(wld);
	const auto e = wld.add();
	wld.name(e, "SemanticNestedEntity");
	RuntimeTransformComp value{};
	value.id = 7;
	value.position = {1.25f, -2.5f, 3.0f};
	value.samples[0] = {4.0f, 5.5f, 6.25f};
	value.samples[1] = {-7.0f, 8.0f, 9.5f};
	value.mode = 2;
	CHECK(wld.add_raw(e, comp.entity, &value, (uint32_t)sizeof(value)));

	ser::ser_json writer;
	CHECK(wld.save_json(writer, ser::JsonSaveFlags::RawFallback));
	const auto& json = writer.str();
	CHECK(json.find("\"binary\":[") == BadIndex);
	CHECK(json.find("\"SemanticNestedEntity\"") != BadIndex);
	CHECK(json.find("\"position\":{\"x\":1.25,\"y\":-2.5,\"z\":3}") != BadIndex);
	CHECK(json.find("\"samples\":[{\"x\":4,\"y\":5.5,\"z\":6.25},{\"x\":-7,\"y\":8,\"z\":9.5}]") != BadIndex);
	CHECK(json.find("\"mode\":2") != BadIndex);

	ser::RuntimeJsonPolicy policy{};
	policy.symbolicEnums = true;
	ser::ser_json symbolicWriter;
	CHECK(wld.save_json(symbolicWriter, ser::JsonSaveFlags::RawFallback, policy));
	const auto& symbolicJson = symbolicWriter.str();
	CHECK(symbolicJson.find("\"mode\":\"Jump\"") != BadIndex);

	TestWorld twldOut;
	auto& compOut = register_component(twldOut.m_w);
	CHECK(twldOut.m_w.load_json(json));

	const auto loaded = twldOut.m_w.get("SemanticNestedEntity");
	CHECK(loaded != ecs::EntityBad);
	const auto loadedPayload = twldOut.m_w.get_raw(loaded, compOut.entity);
	CHECK(loadedPayload.valid());
	CHECK(loadedPayload.size == sizeof(RuntimeTransformComp));
	CHECK(loadedPayload.data != nullptr);
	RuntimeTransformComp loadedComp{};
	memcpy(&loadedComp, loadedPayload.data, sizeof(loadedComp));
	CHECK(loadedComp.id == value.id);
	CHECK(loadedComp.position.x == value.position.x);
	CHECK(loadedComp.position.y == value.position.y);
	CHECK(loadedComp.position.z == value.position.z);
	CHECK(loadedComp.samples[0].x == value.samples[0].x);
	CHECK(loadedComp.samples[0].y == value.samples[0].y);
	CHECK(loadedComp.samples[0].z == value.samples[0].z);
	CHECK(loadedComp.samples[1].x == value.samples[1].x);
	CHECK(loadedComp.samples[1].y == value.samples[1].y);
	CHECK(loadedComp.samples[1].z == value.samples[1].z);
	CHECK(loadedComp.mode == value.mode);

	TestWorld twldSymbolic;
	auto& symbolicComp = register_component(twldSymbolic.m_w);
	ser::JsonDiagnostics diagnostics;
	CHECK(twldSymbolic.m_w.load_json(symbolicJson, diagnostics, policy));
	CHECK_FALSE(diagnostics.has_issues());
	const auto symbolicEntity = twldSymbolic.m_w.get("SemanticNestedEntity");
	CHECK(symbolicEntity != ecs::EntityBad);
	const auto symbolicPayload = twldSymbolic.m_w.get_raw(symbolicEntity, symbolicComp.entity);
	CHECK(symbolicPayload.valid());
	RuntimeTransformComp symbolicValue{};
	memcpy(&symbolicValue, symbolicPayload.data, sizeof(symbolicValue));
	CHECK(symbolicValue.mode == value.mode);
}

TEST_CASE("Serialization - world json runtime-created components") {
	constexpr const char* RuntimeJsonComponentName = "Runtime_Component_World_Json";
	constexpr uint32_t RuntimeJsonPayloadSize = 12;
	constexpr uint32_t RuntimeJsonXOffset = 0;
	constexpr uint32_t RuntimeJsonYOffset = 4;
	constexpr uint32_t RuntimeJsonZOffset = 8;

	auto write_xyz = [&](void* data, float x, float y, float z) {
		auto* bytes = (uint8_t*)data;
		memcpy(bytes + RuntimeJsonXOffset, &x, sizeof(x));
		memcpy(bytes + RuntimeJsonYOffset, &y, sizeof(y));
		memcpy(bytes + RuntimeJsonZOffset, &z, sizeof(z));
	};

	auto read_f32 = [](const void* data, uint32_t offset) {
		float value = 0.0f;
		memcpy(&value, (const uint8_t*)data + offset, sizeof(value));
		return value;
	};

	auto register_runtime_component = [&](ecs::World& world) -> ecs::ComponentCacheItem& {
		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("x"), ecs::F32, RuntimeJsonXOffset, 0}, //
				{util::str_view("y"), ecs::F32, RuntimeJsonYOffset, 0}, //
				{util::str_view("z"), ecs::F32, RuntimeJsonZOffset, 0} //
		};
		return add_runtime_component_with_fields(
				world, RuntimeJsonComponentName, RuntimeJsonPayloadSize, ecs::DataStorageType::Table, 4, fields, 3);
	};

	TestWorld twld;
	auto& runtimeComp = register_runtime_component(wld);
	const auto entity = wld.add();
	wld.name(entity, "RuntimeJsonEntity");

	uint8_t payload[RuntimeJsonPayloadSize]{};
	write_xyz(payload, 1.25f, -2.5f, 3.0f);
	CHECK(wld.add_raw(entity, runtimeComp.entity, payload, RuntimeJsonPayloadSize));

	ser::ser_json writer;
	CHECK(wld.save_json(writer, ser::JsonSaveFlags::RawFallback));
	const auto& json = writer.str();
	CHECK(json.find("\"binary\":[") == BadIndex);
	CHECK(json.find("\"RuntimeJsonEntity\"") != BadIndex);
	CHECK(json.find("\"Runtime_Component_World_Json\":{\"x\":1.25,\"y\":-2.5,\"z\":3}") != BadIndex);

	TestWorld twldOut;
	auto& runtimeCompOut = register_runtime_component(twldOut.m_w);
	CHECK(twldOut.m_w.load_json(json));

	const auto loaded = twldOut.m_w.get("RuntimeJsonEntity");
	CHECK(loaded != ecs::EntityBad);

	const auto loadedPayload = twldOut.m_w.get_raw(loaded, runtimeCompOut.entity);
	CHECK(loadedPayload.valid());
	CHECK(loadedPayload.size == RuntimeJsonPayloadSize);
	CHECK(loadedPayload.data != nullptr);
	CHECK(read_f32(loadedPayload.data, RuntimeJsonXOffset) == doctest::Approx(1.25f));
	CHECK(read_f32(loadedPayload.data, RuntimeJsonYOffset) == doctest::Approx(-2.5f));
	CHECK(read_f32(loadedPayload.data, RuntimeJsonZOffset) == doctest::Approx(3.0f));

	uint32_t hits = 0;
	auto q = twldOut.m_w.query().all(runtimeCompOut.entity);
	q.each([&](ecs::Entity matched) {
		CHECK(matched == loaded);
		const auto queriedPayload = twldOut.m_w.get_raw(matched, runtimeCompOut.entity);
		CHECK(queriedPayload.valid());
		CHECK(queriedPayload.size == RuntimeJsonPayloadSize);
		CHECK(queriedPayload.data != nullptr);
		CHECK(read_f32(queriedPayload.data, RuntimeJsonXOffset) == doctest::Approx(1.25f));
		++hits;
	});
	CHECK(hits == 1);
}

TEST_CASE("Serialization - world json direct runtime enum and bitmask components") {
	const ecs::RuntimeConstantInit modeConstants[] = {
			{util::str_view("Idle"), 0}, //
			{util::str_view("Move"), 1}, //
			{util::str_view("Jump"), 2} //
	};
	const ecs::RuntimeConstantInit flagConstants[] = {
			{util::str_view("Static"), 1}, //
			{util::str_view("Dynamic"), 2}, //
			{util::str_view("Trigger"), 4} //
	};

	auto register_types = [&](ecs::World& world, ecs::ComponentCacheItem*& modeType,
														ecs::ComponentCacheItem*& flagsType) {
		ecs::ComponentDesc modeDesc{};
		modeDesc.name = runtime_component_name_view("Runtime_Direct_Json_Mode");
		modeDesc.size = (uint32_t)sizeof(uint32_t);
		modeDesc.alig = (uint32_t)alignof(uint32_t);
		modeDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		modeDesc.runtimeType.underlyingType = ecs::U32;
		modeDesc.runtimeType.constants = modeConstants;
		modeDesc.runtimeType.constantCount = 3;
		modeType = &world.add(modeDesc);

		ecs::ComponentDesc flagsDesc{};
		flagsDesc.name = runtime_component_name_view("Runtime_Direct_Json_Flags");
		flagsDesc.size = (uint32_t)sizeof(uint32_t);
		flagsDesc.alig = (uint32_t)alignof(uint32_t);
		flagsDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Bitmask;
		flagsDesc.runtimeType.underlyingType = ecs::U32;
		flagsDesc.runtimeType.constants = flagConstants;
		flagsDesc.runtimeType.constantCount = 3;
		flagsType = &world.add(flagsDesc);
	};

	TestWorld twld;
	ecs::ComponentCacheItem* modeType = nullptr;
	ecs::ComponentCacheItem* flagsType = nullptr;
	register_types(wld, modeType, flagsType);
	const auto entity = wld.add();
	wld.name(entity, "DirectRuntimeJsonEntity");
	const uint32_t mode = 2;
	const uint32_t flags = 1 | 4;
	CHECK(wld.add_raw(entity, modeType->entity, &mode, sizeof(mode)));
	CHECK(wld.add_raw(entity, flagsType->entity, &flags, sizeof(flags)));
	ser::ser_json numericWriter;
	CHECK(wld.save_json(numericWriter, ser::JsonSaveFlags::RawFallback));
	CHECK(numericWriter.str().find("\"Runtime_Direct_Json_Mode\":2") != BadIndex);
	CHECK(numericWriter.str().find("\"Runtime_Direct_Json_Flags\":5") != BadIndex);

	ser::RuntimeJsonPolicy policy{};
	policy.symbolicEnums = true;
	policy.symbolicBitmasks = true;
	ser::ser_json writer;
	CHECK(wld.save_json(writer, ser::JsonSaveFlags::RawFallback, policy));
	const auto& json = writer.str();
	CHECK(json.find("\"Runtime_Direct_Json_Mode\":\"Jump\"") != BadIndex);
	CHECK(json.find("\"Runtime_Direct_Json_Flags\":[\"Static\",\"Trigger\"]") != BadIndex);

	TestWorld twldOut;
	ecs::ComponentCacheItem* modeTypeOut = nullptr;
	ecs::ComponentCacheItem* flagsTypeOut = nullptr;
	register_types(twldOut.m_w, modeTypeOut, flagsTypeOut);
	ser::JsonDiagnostics diagnostics;
	CHECK(twldOut.m_w.load_json(json, diagnostics, policy));
	CHECK_FALSE(diagnostics.has_issues());
	const auto loaded = twldOut.m_w.get("DirectRuntimeJsonEntity");
	CHECK(loaded != ecs::EntityBad);
	const auto loadedMode = twldOut.m_w.get_raw(loaded, modeTypeOut->entity);
	const auto loadedFlags = twldOut.m_w.get_raw(loaded, flagsTypeOut->entity);
	CHECK(loadedMode.valid());
	CHECK(loadedFlags.valid());
	CHECK(*(const uint32_t*)loadedMode.data == mode);
	CHECK(*(const uint32_t*)loadedFlags.data == flags);
}

TEST_CASE("Serialization - world json opaque boolean component") {
	ecs::RuntimeOpaqueAdapter adapter{};
	adapter.project = [](void*, const ecs::RuntimeOpaqueScope& opaque, ecs::RuntimeOpaqueValue& value) {
		if (opaque.size != sizeof(bool) || opaque.data == nullptr)
			return false;
		value.type = ecs::Bool;
		value.data = opaque.data;
		value.mutData = opaque.mutData;
		value.size = (uint32_t)sizeof(bool);
		return true;
	};

	auto register_type = [&](ecs::World& world) -> ecs::ComponentCacheItem& {
		ecs::ComponentDesc desc{};
		desc.name = runtime_component_name_view("Runtime_Json_Opaque_Bool");
		desc.size = (uint32_t)sizeof(bool);
		desc.alig = (uint32_t)alignof(bool);
		desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		desc.runtimeType.opaqueAsType = ecs::Bool;
		desc.runtimeType.opaqueAdapter = &adapter;
		return world.add(desc);
	};

	TestWorld twld;
	auto& type = register_type(wld);
	const auto entity = wld.add();
	wld.name(entity, "OpaqueBooleanEntity");
	const bool value = false;
	CHECK(wld.add_raw(entity, type.entity, &value, sizeof(value)));

	ser::ser_json writer;
	CHECK(wld.save_json(writer, ser::JsonSaveFlags::RawFallback));
	CHECK(writer.str().find("\"Runtime_Json_Opaque_Bool\":false") != BadIndex);

	TestWorld twldOut;
	auto& typeOut = register_type(twldOut.m_w);
	ser::JsonDiagnostics diagnostics;
	CHECK(twldOut.m_w.load_json(writer.str(), diagnostics));
	CHECK_FALSE(diagnostics.has_issues());
	const auto loaded = twldOut.m_w.get("OpaqueBooleanEntity");
	CHECK(loaded != ecs::EntityBad);
	const auto loadedValue = twldOut.m_w.get_raw(loaded, typeOut.entity);
	CHECK(loadedValue.valid());
	if (loadedValue.valid())
		CHECK_FALSE(*(const bool*)loadedValue.data);
}

TEST_CASE("Serialization - world + query") {
	auto initComponents = [](ecs::World& w) {
		(void)w.add<Position>();
		(void)w.add<PositionSoA>();
		(void)w.add<CustomStruct>();
	};

	char testStr[5] = {'g', 'a', 'i', 'a', '\0'};

	TestWorld in;
	initComponents(in.m_w);

	const uint32_t N = 2;

	cnt::darr<ecs::Entity> ents;
	ents.reserve(N);

	auto create = [&](uint32_t i) {
		auto e = in.m_w.add();
		ents.push_back(e);
		in.m_w.add<Position>(e, {(float)i, (float)i, (float)i});
		in.m_w.add<PositionSoA>(e, {(float)(i * 10), (float)(i * 10), (float)(i * 10)});
		in.m_w.add<CustomStruct>(e, {testStr, 5});
	};
	GAIA_FOR(N) create(i);

	ser::bin_stream buffer;
	in.m_w.set_serializer(buffer);
	in.m_w.save();

	// Load

	TestWorld twld;
	initComponents(wld);
	CHECK(wld.load(buffer));

	auto q1 = wld.query().template all<Position>();
	auto q2 = wld.query().template all<PositionSoA>();
	auto q3 = wld.query().template all<CustomStruct>();

	{
		const auto cnt = q1.count();
		CHECK(cnt == N);
	}
	{
		const auto cnt = q2.count();
		CHECK(cnt == N);
	}
	{
		const auto cnt = q3.count();
		CHECK(cnt == N);
	}

	{
		cnt::darr<ecs::Entity> arr;
		q1.arr(arr);

		// Make sure the same entities are returned by each and arr
		// and that they match out expectations.
		CHECK(arr.size() == N);
		GAIA_EACH(arr) CHECK(arr[i] == ents[i]);

		uint32_t entIdx = 0;
		q1.each([&](ecs::Entity ent) {
			CHECK(ent == arr[entIdx++]);
		});
		entIdx = 0;
		q1.each([&](ecs::Iter& it) {
			auto entView = it.view<ecs::Entity>();
			GAIA_EACH(it) CHECK(entView[i] == arr[entIdx++]);
		});
	}

	{
		cnt::darr<Position> arr;
		q1.arr(arr);
		CHECK(arr.size() == N);
		GAIA_EACH(arr) {
			const auto& pos = arr[i];
			CHECK(pos.x == (float)i);
			CHECK(pos.y == (float)i);
			CHECK(pos.z == (float)i);
		}
	}
	{
		cnt::darr<PositionSoA> arr;
		q2.arr(arr);
		CHECK(arr.size() == N);
		GAIA_EACH(arr) {
			const auto& pos = arr[i];
			CHECK(pos.x == (float)(i * 10));
			CHECK(pos.y == (float)(i * 10));
			CHECK(pos.z == (float)(i * 10));
		}
	}
	{
		cnt::darr_soa<PositionSoA> arr;
		q2.arr(arr);
		CHECK(arr.size() == N);
		auto ppx = arr.view<0>();
		auto ppy = arr.view<1>();
		auto ppz = arr.view<2>();
		GAIA_EACH(arr) {
			const auto x = ppx[i];
			const auto y = ppy[i];
			const auto z = ppz[i];
			CHECK(x == (float)(i * 10));
			CHECK(y == (float)(i * 10));
			CHECK(z == (float)(i * 10));
		}
	}
	{
		cnt::darr<CustomStruct> arr;
		q3.arr(arr);
		CHECK(arr.size() == N);
		GAIA_EACH(arr) {
			const auto& val = arr[i];
			CHECK(val.size == 5);
			const int cmp_res = strncmp(val.ptr, testStr, 5);
			CHECK(cmp_res == 0);
		}
	}
}

TEST_CASE("Serialization - world json runtime pair payload") {
	struct RuntimePairSchema {
		ecs::Entity relation = ecs::EntityBad;
		ecs::Entity target = ecs::EntityBad;
	};
	struct RuntimePairPayload {
		float weight;
		uint32_t flags;
	};

	ecs::DataStorageType storageType = ecs::DataStorageType::Table;
	bool dontFragment = false;
	SUBCASE("table payload") {
		storageType = ecs::DataStorageType::Table;
	}
	SUBCASE("sparse payload") {
		storageType = ecs::DataStorageType::Sparse;
	}
	SUBCASE("non-fragmenting sparse payload") {
		storageType = ecs::DataStorageType::Sparse;
		dontFragment = true;
	}

	auto register_schema = [storageType, dontFragment](ecs::World& world) {
		ecs::ComponentDesc targetDesc{};
		targetDesc.name = runtime_component_name_view("Runtime_Pair_Json_Target");
		targetDesc.size = 0;
		targetDesc.alig = 1;
		targetDesc.storageType = ecs::DataStorageType::Table;
		auto& target = world.add(targetDesc);

		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("weight"), ecs::F32, 0, 0}, {util::str_view("flags"), ecs::U32, sizeof(float), 0}};
		ecs::ComponentDesc relationDesc{};
		relationDesc.name = runtime_component_name_view("Runtime_Pair_Json_Relation");
		relationDesc.size = sizeof(RuntimePairPayload);
		relationDesc.alig = alignof(RuntimePairPayload);
		relationDesc.storageType = storageType;
		relationDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		relationDesc.runtimeType.fields = fields;
		relationDesc.runtimeType.fieldCount = 2;
		auto& relation = world.add(relationDesc);
		if (dontFragment) {
			world.add(relation.entity, ecs::Exclusive);
			world.add(relation.entity, ecs::DontFragment);
		}

		return RuntimePairSchema{relation.entity, target.entity};
	};

	TestWorld twld;
	const auto schema = register_schema(wld);
	const auto source = wld.add();
	wld.name(source, "RuntimePairJsonSource");
	const auto pair = (ecs::Entity)ecs::Pair(schema.relation, schema.target);
	const RuntimePairPayload payload{3.5f, 7};
	const bool added = wld.add_raw(source, pair, &payload, sizeof(payload));
	CHECK(added);
	if (!added)
		return;

	ser::ser_json writer;
	const bool saved = wld.save_json(writer, ser::JsonSaveFlags::RawFallback);
	CHECK(saved);
	if (!saved)
		return;
	const auto& json = writer.str();
	CHECK(json.find("\"binary\":[") == BadIndex);
	CHECK(json.find("\"(Runtime_Pair_Json_Relation,Runtime_Pair_Json_Target)\":") != BadIndex);
	CHECK(json.find("\"weight\":3.5") != BadIndex);
	CHECK(json.find("\"flags\":7") != BadIndex);

	TestWorld twldOut;
	const auto schemaOut = register_schema(twldOut.m_w);
	const bool loadedWorld = twldOut.m_w.load_json(json);
	CHECK(loadedWorld);
	if (!loadedWorld)
		return;
	const auto sourceOut = twldOut.m_w.get("RuntimePairJsonSource");
	CHECK(sourceOut != ecs::EntityBad);
	if (sourceOut == ecs::EntityBad)
		return;
	const auto pairOut = (ecs::Entity)ecs::Pair(schemaOut.relation, schemaOut.target);
	CHECK(twldOut.m_w.has(sourceOut, pairOut));
	const auto loaded = twldOut.m_w.get_raw(sourceOut, pairOut);
	CHECK(loaded.valid());
	if (!loaded.valid())
		return;
	CHECK(loaded.size == sizeof(RuntimePairPayload));
	RuntimePairPayload loadedPayload{};
	memcpy(&loadedPayload, loaded.data, sizeof(loadedPayload));
	CHECK(loadedPayload.weight == doctest::Approx(payload.weight));
	CHECK(loadedPayload.flags == payload.flags);
}

TEST_CASE("Serialization - world json diagnoses malformed runtime pair key") {
	auto register_schema = [](ecs::World& world, ecs::Entity& target) {
		ecs::ComponentDesc targetDesc{};
		targetDesc.name = runtime_component_name_view("Runtime_Pair_Malformed_Target");
		targetDesc.alig = 1;
		targetDesc.storageType = ecs::DataStorageType::Table;
		target = world.add(targetDesc).entity;

		ecs::ComponentDesc relationDesc{};
		relationDesc.name = runtime_component_name_view("Runtime_Pair_Malformed_Relation");
		relationDesc.size = sizeof(uint32_t);
		relationDesc.alig = alignof(uint32_t);
		relationDesc.storageType = ecs::DataStorageType::Table;
		return world.add(relationDesc).entity;
	};

	TestWorld twld;
	ecs::Entity target = ecs::EntityBad;
	const auto relation = register_schema(wld, target);
	const auto source = wld.add();
	wld.name(source, "MalformedPairSource");

	auto resolve = [&](const char* expression) {
		return wld.name_to_entity(std::span<const char>{expression, strlen(expression)});
	};
	CHECK(resolve("") == ecs::EntityBad);
	CHECK(resolve("(") == ecs::EntityBad);
	CHECK(resolve("(MissingComma)") == ecs::EntityBad);
	CHECK(resolve("(,Target)") == ecs::EntityBad);
	CHECK(resolve("(Relation,)") == ecs::EntityBad);
	CHECK(resolve("(Relation,(Target,Other))") == ecs::EntityBad);
	const auto pair = (ecs::Entity)ecs::Pair(relation, target);
	const uint32_t payload = 17;
	CHECK(wld.add_raw(source, pair, &payload, sizeof(payload)));

	ser::ser_json writer;
	CHECK(wld.save_json(writer, ser::JsonSaveFlags::RawFallback));
	const auto& json = writer.str();
	constexpr char pairName[] = "(Runtime_Pair_Malformed_Relation,Runtime_Pair_Malformed_Target)";
	const auto pairPos = util::str_view(json.data(), json.size()).find(pairName);
	CHECK(pairPos != BadIndex);
	if (pairPos == BadIndex)
		return;
	util::str malformed;
	malformed.append(json.data(), pairPos);
	malformed.append("(MalformedProbe)");
	malformed.append(json.data() + pairPos + sizeof(pairName) - 1, json.size() - pairPos - (sizeof(pairName) - 1));

	TestWorld twldOut;
	ecs::Entity targetOut = ecs::EntityBad;
	(void)register_schema(twldOut.m_w, targetOut);
	ser::JsonDiagnostics diagnostics;
	CHECK(twldOut.m_w.load_json(malformed.data(), malformed.size(), diagnostics));
	bool diagnosed = false;
	for (const auto& diag: diagnostics.items) {
		if (diag.reason == ser::JsonDiagReason::UnknownComponent)
			diagnosed = true;
	}
	CHECK(diagnosed);
}

TEST_CASE("Serialization - world json rejects unnamed runtime pair target") {
	TestWorld twld;
	ecs::ComponentDesc relationDesc{};
	relationDesc.name = runtime_component_name_view("Runtime_Pair_Unnamed_Relation");
	relationDesc.size = sizeof(uint32_t);
	relationDesc.alig = alignof(uint32_t);
	relationDesc.storageType = ecs::DataStorageType::Table;
	const auto relation = wld.add(relationDesc).entity;
	const auto target = wld.add();
	const auto source = wld.add();
	const auto pair = (ecs::Entity)ecs::Pair(relation, target);
	const uint32_t payload = 23;
	CHECK(wld.add_raw(source, pair, &payload, sizeof(payload)));

	ser::ser_json writer;
	CHECK_FALSE(wld.save_json(writer, ser::JsonSaveFlags::RawFallback));
}

TEST_CASE("Serialization - runtime schema manifest") {
	TestWorld twld;
	const auto positionSemantic = wld.module("app.semantic.vector3");
	ecs::RuntimeFieldInit fields[] = {
			{util::str_view("x"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, x), 0},
			{util::str_view("y"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, y), 0},
			{util::str_view("z"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, z), 0}};
	fields[0].flags = ecs::RuntimeFieldFlag_HasMinimum | ecs::RuntimeFieldFlag_HasMaximum | ecs::RuntimeFieldFlag_HasStep;
	fields[0].unit = util::str_view("m");
	fields[0].minimum = -100.0;
	fields[0].maximum = 100.0;
	fields[0].step = 0.1;
	fields[1].flags = ecs::RuntimeFieldFlag_ReadOnly;
	ecs::RuntimeTypeDesc schema{};
	schema.typeKind = ecs::RuntimeTypeKind::Struct;
	schema.semantic = positionSemantic;
	schema.fields = fields;
	schema.fieldCount = 3;
	(void)wld.add<RuntimeSchemaPosition>(schema);
	const ecs::RuntimeConstantInit constants[] = {{util::str_view("Idle"), 0}, {util::str_view("Running"), 1}};
	ecs::ComponentDesc enumDesc{};
	enumDesc.name = util::str_view("RuntimeSchemaMode");
	enumDesc.size = sizeof(uint32_t);
	enumDesc.alig = alignof(uint32_t);
	enumDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
	enumDesc.runtimeType.underlyingType = ecs::U32;
	enumDesc.runtimeType.constants = constants;
	enumDesc.runtimeType.constantCount = 2;
	(void)wld.add(enumDesc);
	ecs::ComponentDesc charArrayDesc{};
	charArrayDesc.name = util::str_view("RuntimeSchemaCharArray8");
	charArrayDesc.size = 8;
	charArrayDesc.alig = alignof(char);
	charArrayDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
	charArrayDesc.runtimeType.elementType = ecs::Char8;
	charArrayDesc.runtimeType.elementCount = 8;
	const auto& charArray = wld.add(charArrayDesc);
	const ecs::RuntimeFieldInit labelFields[] = {{util::str_view("label"), charArray.entity, 0, 0}};
	ecs::ComponentDesc labelDesc{};
	labelDesc.name = util::str_view("RuntimeSchemaLabel");
	labelDesc.size = 8;
	labelDesc.alig = alignof(char);
	labelDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
	labelDesc.runtimeType.fields = labelFields;
	labelDesc.runtimeType.fieldCount = 1;
	(void)wld.add(labelDesc);

	ser::ser_json writer;
	CHECK(wld.save_runtime_schema_json(writer));
	const auto& json = writer.str();
	ser::ser_json manifestReader(json.data(), json.size());
	CHECK(manifestReader.skip_value());
	manifestReader.ws();
	CHECK(manifestReader.eof());
	CHECK(json.find("\"format\":\"gaia.ecs.schema\"") != BadIndex);
	CHECK(json.find("\"version\":2") != BadIndex);
	CHECK(json.find("\"hash\":\"") != BadIndex);
	CHECK(json.find("\"symbol\":\"RuntimeSchemaPosition\"") != BadIndex);
	CHECK(json.find("\"kind\":\"struct\"") != BadIndex);
	CHECK(json.find("\"semantic\":{\"name\":\"vector3\",\"path\":\"app.semantic.vector3\"") != BadIndex);
	CHECK(json.find("\"jsonEncoding\":\"default\"") != BadIndex);
	CHECK(json.find("\"storage\":\"table\"") != BadIndex);
	CHECK(json.find("\"layout\":\"aos\"") != BadIndex);
	CHECK(json.find("\"name\":\"x\"") != BadIndex);
	CHECK(json.find("\"unit\":\"m\"") != BadIndex);
	CHECK(json.find("\"minimum\":-100") != BadIndex);
	CHECK(json.find("\"maximum\":100") != BadIndex);
	CHECK(json.find("\"step\":0.1") != BadIndex);
	CHECK(json.find("\"name\":\"y\"") != BadIndex);
	CHECK(json.find("\"readOnly\":true") != BadIndex);
	CHECK(json.find("\"symbol\":\"RuntimeSchemaMode\"") != BadIndex);
	CHECK(json.find("\"underlyingType\":{\"symbol\":") != BadIndex);
	CHECK(json.find("\"constants\":[{\"name\":\"Idle\",\"value\":0}") != BadIndex);
	CHECK(json.find("\"capacity\":8") != BadIndex);
	const auto schemaHash = wld.runtime_schema_hash();
	CHECK(schemaHash != 0);

	ser::ser_json secondWriter;
	CHECK(wld.save_runtime_schema_json(secondWriter));
	CHECK(secondWriter.str() == json);
	CHECK(wld.runtime_schema_hash() == schemaHash);
	CHECK(wld.save_runtime_schema_json() == json);

	auto addRuntimeTypes = [](ecs::World& world, bool reverse) {
		if (reverse)
			(void)world.add();
		const auto semanticScope = world.module("app.semantic");
		const auto semantic = world.add();
		world.name(semantic, "hash-test");
		world.add(semantic, ecs::Pair(ecs::ChildOf, semanticScope));
		const ecs::RuntimeFieldInit scalarField[] = {{util::str_view("value"), ecs::F32, 0, 0}};
		ecs::ComponentDesc first{};
		first.name = util::str_view("Runtime_Hash_First");
		first.size = sizeof(float);
		first.alig = alignof(float);
		first.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		first.runtimeType.semantic = semantic;
		first.runtimeType.fields = scalarField;
		first.runtimeType.fieldCount = 1;
		ecs::ComponentDesc second = first;
		second.name = util::str_view("Runtime_Hash_Second");
		if (reverse) {
			(void)world.add(second);
			(void)world.add(first);
		} else {
			(void)world.add(first);
			(void)world.add(second);
		}
	};
	ecs::World ordered;
	ecs::World reversed;
	addRuntimeTypes(ordered, false);
	addRuntimeTypes(reversed, true);
	CHECK(ordered.runtime_schema_hash() == reversed.runtime_schema_hash());
	CHECK(ordered.save_runtime_schema_json().find("\"path\":\"app.semantic.hash-test\"") != BadIndex);

	auto semanticPathHash = [](const char* scopeName) {
		ecs::World world;
		const auto semanticScope = world.module(scopeName);
		const auto semantic = world.add();
		world.name(semantic, "shared");
		world.add(semantic, ecs::Pair(ecs::ChildOf, semanticScope));
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("value"), ecs::F32, 0, 0}};
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Runtime_Semantic_Path");
		desc.size = sizeof(float);
		desc.alig = alignof(float);
		desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		desc.runtimeType.semantic = semantic;
		desc.runtimeType.fields = fields;
		desc.runtimeType.fieldCount = 1;
		(void)world.add(desc);
		return world.runtime_schema_hash();
	};
	CHECK(semanticPathHash("app.semantic.first") != semanticPathHash("app.semantic.second"));

	auto addScopedRuntimeTypes = [](ecs::World& world, bool reverse) {
		const auto firstScope = world.module("app.first");
		const auto secondScope = world.module("app.second");
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("value"), ecs::F32, 0, 0}};
		ecs::RuntimeTypeDesc schema{};
		schema.fields = fields;
		schema.fieldCount = 1;
		auto addFirst = [&] {
			world.scope(firstScope, [&] {
				(void)world.add<runtime_schema_first::Shared>(schema);
			});
		};
		auto addSecond = [&] {
			world.scope(secondScope, [&] {
				(void)world.add<runtime_schema_second::Shared>(schema);
			});
		};
		if (reverse) {
			addSecond();
			addFirst();
		} else {
			addFirst();
			addSecond();
		}
	};
	ecs::World scopedOrdered;
	ecs::World scopedReversed;
	addScopedRuntimeTypes(scopedOrdered, false);
	addScopedRuntimeTypes(scopedReversed, true);
	CHECK(scopedOrdered.runtime_schema_hash() == scopedReversed.runtime_schema_hash());
}

TEST_CASE("Serialization - runtime schema descriptions") {
	TestWorld twld;
	ecs::RuntimeFieldInit fields[] = {
			{util::str_view("x"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, x), 0},
			{util::str_view("y"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, y), 0},
			{util::str_view("z"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, z), 0}};
	fields[0].description = util::str_view("Distance east of the origin.");
	ecs::RuntimeTypeDesc schema{};
	schema.fields = fields;
	schema.fieldCount = 3;
	schema.description = util::str_view("A point in the world.");
	const auto& positionCI = wld.add<RuntimeSchemaPosition>(schema);
	CHECK(positionCI.type_description() == util::str_view("A point in the world."));
	CHECK(positionCI.field_description(*positionCI.field("x")) == util::str_view("Distance east of the origin."));
	CHECK(positionCI.field_description(*positionCI.field("y")).empty());

	const ecs::RuntimeConstantInit constants[] = {
			{util::str_view("Idle"), 0, util::str_view("Standing still.")}, {util::str_view("Running"), 1}};
	ecs::ComponentDesc enumDesc{};
	enumDesc.name = util::str_view("RuntimeDescribedMode");
	enumDesc.size = sizeof(uint32_t);
	enumDesc.alig = alignof(uint32_t);
	enumDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
	enumDesc.runtimeType.underlyingType = ecs::U32;
	enumDesc.runtimeType.constants = constants;
	enumDesc.runtimeType.constantCount = 2;
	const auto& modeCI = wld.add(enumDesc);
	CHECK(modeCI.type_description().empty());
	CHECK(modeCI.constant_description(*modeCI.constant("Idle")) == util::str_view("Standing still."));
	CHECK(modeCI.constant_description(*modeCI.constant("Running")).empty());

	const auto json = wld.save_runtime_schema_json();
	CHECK(json.find("\"description\":\"A point in the world.\"") != BadIndex);
	CHECK(json.find("\"description\":\"Distance east of the origin.\"") != BadIndex);
	CHECK(json.find("{\"name\":\"Idle\",\"value\":0,\"description\":\"Standing still.\"}") != BadIndex);
	CHECK(json.find("{\"name\":\"Running\",\"value\":1}") != BadIndex);

	// A schema without descriptions writes no description keys, so its manifest and hash stay as they were.
	const ecs::RuntimeFieldInit plainFields[] = {{util::str_view("seconds"), ecs::F32, 0, 0}};
	ecs::ComponentDesc plainDesc{};
	plainDesc.name = util::str_view("RuntimeUndescribed");
	plainDesc.size = sizeof(float);
	plainDesc.alig = alignof(float);
	plainDesc.runtimeType.fields = plainFields;
	plainDesc.runtimeType.fieldCount = 1;
	ecs::World plainWorld;
	(void)plainWorld.add(plainDesc);
	CHECK(plainWorld.save_runtime_schema_json().find("\"description\"") == BadIndex);
}

TEST_CASE("Serialization - runtime descriptions longer than 255 characters") {
	// From just past 255 characters up to the longest description RuntimeDescriptionMaxLength allows.
	constexpr uint32_t Lengths[] = {256, ecs::RuntimeDescriptionMaxLength - 1};
	static char typeText[ecs::RuntimeDescriptionMaxLength];
	static char fieldText[ecs::RuntimeDescriptionMaxLength];
	static char constantText[ecs::RuntimeDescriptionMaxLength];
	for (uint32_t i = 0; i < ecs::RuntimeDescriptionMaxLength; ++i)
		typeText[i] = (char)('a' + (i * 7U) % 26U);
	memcpy(fieldText, typeText, sizeof(typeText));
	memcpy(constantText, typeText, sizeof(typeText));

	for (const uint32_t len: Lengths) {
		CAPTURE(len);
		const util::str_view description(typeText, len);
		// Each text comes from its own buffer, so only the symbol lookup can join them.
		ecs::RuntimeFieldInit fields[] = {
				{util::str_view("x"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, x), 0},
				{util::str_view("y"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, y), 0},
				{util::str_view("z"), ecs::F32, (uint32_t)offsetof(RuntimeSchemaPosition, z), 0}};
		fields[0].description = util::str_view(fieldText, len);
		fields[1].description = util::str_view(fieldText, len);
		ecs::RuntimeTypeDesc schema{};
		schema.fields = fields;
		schema.fieldCount = 3;
		schema.description = description;

		ecs::World world;
		const auto& positionCI = world.add<RuntimeSchemaPosition>(schema);
		const auto* pX = positionCI.field("x");
		const auto* pY = positionCI.field("y");
		CHECK(pX != nullptr);
		CHECK(pY != nullptr);
		if (pX == nullptr || pY == nullptr)
			return;
		CHECK(positionCI.type_description() == description);
		CHECK(positionCI.field_description(*pX) == description);
		CHECK(positionCI.field_description(*pY) == description);
		// The text is interned once: the type and both fields share one symbol.
		CHECK(pX->description == positionCI.description);
		CHECK(pY->description == positionCI.description);

		const ecs::RuntimeConstantInit constants[] = {
				{util::str_view("Idle"), 0, util::str_view(constantText, len)},
				{util::str_view("Running"), 1, util::str_view(constantText, len)}};
		ecs::ComponentDesc enumDesc{};
		enumDesc.name = util::str_view("RuntimeLongDescribedMode");
		enumDesc.size = sizeof(uint32_t);
		enumDesc.alig = alignof(uint32_t);
		enumDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		enumDesc.runtimeType.underlyingType = ecs::U32;
		enumDesc.runtimeType.constants = constants;
		enumDesc.runtimeType.constantCount = 2;
		const auto& modeCI = world.add(enumDesc);
		const auto* pIdle = modeCI.constant("Idle");
		const auto* pRunning = modeCI.constant("Running");
		CHECK(pIdle != nullptr);
		CHECK(pRunning != nullptr);
		if (pIdle == nullptr || pRunning == nullptr)
			return;
		CHECK(modeCI.constant_description(*pIdle) == description);
		CHECK(modeCI.constant_description(*pRunning) == description);
		// One world interns every component's text in one table.
		CHECK(pIdle->description == positionCI.description);
		CHECK(pRunning->description == positionCI.description);
	}
}

TEST_CASE("Serialization - strict runtime json import") {
	TestWorld twld;
	const ecs::RuntimeFieldInit innerFields[] = {
			{util::str_view("x"), ecs::U32, (uint32_t)offsetof(RuntimeStrictInner, x), 0},
			{util::str_view("y"), ecs::U32, (uint32_t)offsetof(RuntimeStrictInner, y), 0}};
	ecs::RuntimeTypeDesc innerSchema{};
	innerSchema.fields = innerFields;
	innerSchema.fieldCount = 2;
	const auto& innerCI = wld.add<RuntimeStrictInner>(innerSchema);

	ecs::RuntimeFieldInit outerFields[] = {
			{util::str_view("a"), ecs::U32, (uint32_t)offsetof(RuntimeStrictOuter, a), 0},
			{util::str_view("b"), ecs::U32, (uint32_t)offsetof(RuntimeStrictOuter, b), 0},
			{util::str_view("inner"), innerCI.entity, (uint32_t)offsetof(RuntimeStrictOuter, inner), 0}};
	outerFields[1].flags = ecs::RuntimeFieldFlag_HasMinimum | ecs::RuntimeFieldFlag_HasMaximum;
	outerFields[1].minimum = 10.0;
	outerFields[1].maximum = 100.0;
	ecs::RuntimeTypeDesc outerSchema{};
	outerSchema.fields = outerFields;
	outerSchema.fieldCount = 3;
	const auto& outerCI = wld.add<RuntimeStrictOuter>(outerSchema);

	auto load = [&](const char* json, RuntimeStrictOuter& value, ser::JsonDiagnostics& diagnostics,
									const ser::RuntimeJsonPolicy& policy) {
		ser::ser_json reader(json, (uint32_t)strlen(json));
		diagnostics.clear();
		return ecs::json_to_component(outerCI, &value, reader, diagnostics, policy);
	};

	const ser::RuntimeJsonPolicy lenient{};
	ser::RuntimeJsonPolicy strict{};
	strict.requireAllFields = true;
	strict.enforceRanges = true;
	ser::JsonDiagnostics diagnostics;

	// By default an absent field keeps its value and an out-of-range value loads.
	RuntimeStrictOuter value{1, 50, {2, 3}};
	CHECK(load("{\"a\":7,\"b\":999}", value, diagnostics, lenient));
	CHECK_FALSE(diagnostics.has_issues());
	CHECK(value.a == 7);
	CHECK(value.b == 999);
	CHECK(value.inner.x == 2);

	// A strict import names every absent field, nested ones included.
	value = {1, 50, {2, 3}};
	CHECK(load("{\"a\":7,\"inner\":{\"y\":4}}", value, diagnostics, strict));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.size() == 2);
	bool missingB = false;
	bool missingInnerX = false;
	for (const auto& diag: diagnostics.items) {
		CHECK(diag.reason == ser::JsonDiagReason::MissingField);
		missingB = missingB || diag.path == "b";
		missingInnerX = missingInnerX || diag.path == "inner.x";
	}
	CHECK(missingB);
	CHECK(missingInnerX);
	CHECK(value.a == 7);
	CHECK(value.inner.y == 4);

	// An empty object is missing every field.
	CHECK(load("{}", value, diagnostics, strict));
	uint32_t missing = 0;
	for (const auto& diag: diagnostics.items)
		missing += diag.reason == ser::JsonDiagReason::MissingField ? 1U : 0U;
	CHECK(missing == 3);

	// A strict import refuses a value outside the authored range and leaves the field as it was.
	value = {1, 50, {2, 3}};
	CHECK(load("{\"a\":7,\"b\":999,\"inner\":{\"x\":5,\"y\":6}}", value, diagnostics, strict));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.size() == 1);
	CHECK(diagnostics.items[0].reason == ser::JsonDiagReason::RangeViolation);
	CHECK(diagnostics.items[0].path == "b");
	CHECK(value.b == 50);
	CHECK(value.inner.x == 5);

	CHECK(load("{\"a\":7,\"b\":9,\"inner\":{\"x\":5,\"y\":6}}", value, diagnostics, strict));
	CHECK(diagnostics.items.size() == 1);
	CHECK(value.b == 50);

	// A complete document within range loads without a diagnostic.
	CHECK(load("{\"a\":7,\"b\":100,\"inner\":{\"x\":5,\"y\":6}}", value, diagnostics, strict));
	CHECK_FALSE(diagnostics.has_issues());
	CHECK(value.b == 100);
}

TEST_CASE("Serialization - runtime json value of the wrong kind names its field") {
	TestWorld twld;
	const ecs::RuntimeFieldInit innerFields[] = {
			{util::str_view("x"), ecs::U32, (uint32_t)offsetof(RuntimeStrictInner, x), 0},
			{util::str_view("y"), ecs::U32, (uint32_t)offsetof(RuntimeStrictInner, y), 0}};
	ecs::RuntimeTypeDesc innerSchema{};
	innerSchema.fields = innerFields;
	innerSchema.fieldCount = 2;
	const auto& innerCI = wld.add<RuntimeStrictInner>(innerSchema);
	const ecs::RuntimeFieldInit outerFields[] = {
			{util::str_view("a"), ecs::U32, (uint32_t)offsetof(RuntimeStrictOuter, a), 0},
			{util::str_view("b"), ecs::U32, (uint32_t)offsetof(RuntimeStrictOuter, b), 0},
			{util::str_view("inner"), innerCI.entity, (uint32_t)offsetof(RuntimeStrictOuter, inner), 0}};
	ecs::RuntimeTypeDesc outerSchema{};
	outerSchema.fields = outerFields;
	outerSchema.fieldCount = 3;
	const auto& outerCI = wld.add<RuntimeStrictOuter>(outerSchema);

	const auto failsAt = [&](const char* json, util::str_view path) {
		RuntimeStrictOuter value{};
		ser::ser_json reader(json, (uint32_t)strlen(json));
		ser::JsonDiagnostics diagnostics;
		return !ecs::json_to_component(outerCI, &value, reader, diagnostics) && diagnostics.items.size() == 1 &&
					 diagnostics.items[0].reason == ser::JsonDiagReason::InvalidJson && diagnostics.items[0].path == path;
	};

	CHECK(failsAt("{\"a\":\"seven\",\"b\":1,\"inner\":{\"x\":5,\"y\":6}}", "a"));
	CHECK(failsAt("{\"a\":7,\"b\":1,\"inner\":{\"x\":true,\"y\":6}}", "inner.x"));
}

TEST_CASE("Serialization - runtime UTF-8 semantic string") {
	TestWorld twld;
	const auto stringSemantic = wld.module("app.semantic.localization-key");
	ecs::RuntimeSequenceAdapter sequenceAdapter{};
	sequenceAdapter.count = [](void*, const ecs::RuntimeSequenceScope& sequence, uint32_t& count) {
		if (sequence.data == nullptr || sequence.size != sizeof(gaia::cnt::darray<char>))
			return false;
		count = (uint32_t)((const gaia::cnt::darray<char>*)sequence.data)->size();
		return true;
	};
	sequenceAdapter.element = [](void*, const ecs::RuntimeSequenceScope& sequence, uint32_t index,
															 ecs::RuntimeSequenceElement& element) {
		if (sequence.data == nullptr || sequence.size != sizeof(gaia::cnt::darray<char>))
			return false;
		const auto& value = *(const gaia::cnt::darray<char>*)sequence.data;
		if (index >= value.size())
			return false;
		element.type = ecs::Char8;
		element.data = &value[index];
		if (sequence.mutData != nullptr)
			element.mutData = &(*(gaia::cnt::darray<char>*)sequence.mutData)[index];
		element.size = sizeof(char);
		return true;
	};
	sequenceAdapter.resize = [](void*, ecs::RuntimeSequenceScope& sequence, uint32_t count) {
		if (sequence.mutData == nullptr || sequence.size != sizeof(gaia::cnt::darray<char>))
			return false;
		((gaia::cnt::darray<char>*)sequence.mutData)->resize(count);
		return true;
	};

	ecs::ComponentDesc stringTypeDesc{};
	stringTypeDesc.name = util::str_view("Runtime_Type_String");
	stringTypeDesc.size = sizeof(gaia::cnt::darray<char>);
	stringTypeDesc.alig = alignof(gaia::cnt::darray<char>);
	stringTypeDesc.storageType = ecs::DataStorageType::Table;
	stringTypeDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
	stringTypeDesc.runtimeType.semantic = stringSemantic;
	stringTypeDesc.runtimeType.jsonEncoding = ecs::RuntimeJsonEncoding::Utf8String;
	stringTypeDesc.runtimeType.elementType = ecs::Char8;
	stringTypeDesc.runtimeType.sequenceAdapter = &sequenceAdapter;
	const auto& stringType = wld.add(stringTypeDesc);
	ecs::ComponentDesc charVectorTypeDesc = stringTypeDesc;
	charVectorTypeDesc.name = util::str_view("Runtime_Type_CharVector");
	charVectorTypeDesc.runtimeType.jsonEncoding = ecs::RuntimeJsonEncoding::Default;
	const auto& charVectorType = wld.add(charVectorTypeDesc);

	ecs::RuntimeOpaqueAdapter opaqueAdapter{};
	opaqueAdapter.project = [](void*, const ecs::RuntimeOpaqueScope& opaque, ecs::RuntimeOpaqueValue& projected) {
		if (opaque.data == nullptr || opaque.size != sizeof(RuntimeDynamicString))
			return false;
		projected.data = &((const RuntimeDynamicString*)opaque.data)->value;
		if (opaque.mutData != nullptr)
			projected.mutData = &((RuntimeDynamicString*)opaque.mutData)->value;
		projected.size = sizeof(gaia::cnt::darray<char>);
		return true;
	};
	ecs::RuntimeTypeDesc stringSchema{};
	stringSchema.typeKind = ecs::RuntimeTypeKind::Opaque;
	stringSchema.semantic = stringSemantic;
	stringSchema.opaqueAsType = stringType.entity;
	stringSchema.opaqueAdapter = &opaqueAdapter;
	const auto& item = wld.add<RuntimeDynamicString>(stringSchema);
	const auto manifest = wld.save_runtime_schema_json();
	CHECK(manifest.find("\"symbol\":\"Runtime_Type_String\"") != BadIndex);
	CHECK(
			manifest.find("\"semantic\":{\"name\":\"localization-key\",\"path\":\"app.semantic.localization-key\"") !=
			BadIndex);
	CHECK(manifest.find("\"jsonEncoding\":\"utf8-string\"") != BadIndex);
	CHECK(manifest.find("\"encoding\":\"utf-8\"") != BadIndex);
	CHECK(manifest.find("\"resizable\":true") != BadIndex);

	RuntimeDynamicString value{};
	value.value.resize(4);
	memcpy(value.value.data(), "gaia", 4);
	ser::ser_json writer;
	CHECK(ecs::component_to_json(item, &value, writer));
	CHECK(writer.str() == "\"gaia\"");
	ser::ser_json charVectorWriter;
	CHECK(ecs::component_to_json(charVectorType, &value.value, charVectorWriter));
	CHECK(charVectorWriter.str() == "[\"g\",\"a\",\"i\",\"a\"]");

	RuntimeDynamicString loaded{};
	ser::ser_json reader("\"sample\"");
	ser::JsonDiagnostics diagnostics;
	CHECK(ecs::json_to_component(item, &loaded, reader, diagnostics));
	CHECK_FALSE(diagnostics.has_issues());
	CHECK(loaded.value.size() == 6);
	if (loaded.value.size() == 6)
		CHECK(memcmp(loaded.value.data(), "sample", 6) == 0);

	RuntimeDynamicString escaped{};
	ser::ser_json escapedReader("\"caf\\u00e9 \\ud83d\\ude00\"");
	diagnostics.clear();
	CHECK(ecs::json_to_component(item, &escaped, escapedReader, diagnostics));
	CHECK_FALSE(diagnostics.has_issues());
	CHECK(escaped.value.size() == 10);
	if (escaped.value.size() == 10)
		CHECK(memcmp(escaped.value.data(), "caf\xc3\xa9 \xf0\x9f\x98\x80", 10) == 0);
}

TEST_CASE("Serialization - validated runtime component patch") {
	TestWorld twld;
	const auto nameSemantic = wld.module("app.semantic.name");
	const ecs::RuntimeFieldInit nestedFields[] = {
			{util::str_view("value"), ecs::F32, offsetof(RuntimePatchNested, value), 0}};
	ecs::RuntimeTypeDesc nestedSchema{};
	nestedSchema.fields = nestedFields;
	nestedSchema.fieldCount = 1;
	const auto& nestedType = wld.add<RuntimePatchNested>(nestedSchema);

	ecs::RuntimeFieldInit fields[] = {
			{util::str_view("x"), ecs::F32, offsetof(RuntimePatchComponent, x), 0},
			{util::str_view("locked"), ecs::F32, offsetof(RuntimePatchComponent, locked), 0},
			{util::str_view("hidden"), ecs::F32, offsetof(RuntimePatchComponent, hidden), 0},
			{util::str_view("nested"), nestedType.entity, offsetof(RuntimePatchComponent, nested), 0},
			{util::str_view("values"), ecs::F32, offsetof(RuntimePatchComponent, values), 2},
			{util::str_view("name"), ecs::Char8, offsetof(RuntimePatchComponent, name), 8}};
	fields[0].flags = ecs::RuntimeFieldFlag_HasMinimum | ecs::RuntimeFieldFlag_HasMaximum;
	fields[0].minimum = 0.0;
	fields[0].maximum = 10.0;
	fields[1].flags = ecs::RuntimeFieldFlag_ReadOnly;
	fields[2].flags = ecs::RuntimeFieldFlag_Hidden;
	fields[5].semantic = nameSemantic;
	fields[5].jsonEncoding = ecs::RuntimeJsonEncoding::Utf8String;
	ecs::RuntimeTypeDesc schema{};
	schema.fields = fields;
	schema.fieldCount = (uint32_t)(sizeof(fields) / sizeof(fields[0]));
	const auto& component = wld.add<RuntimePatchComponent>(schema);

	const auto entity = wld.add();
	RuntimePatchComponent value{};
	value.x = 1.0f;
	value.locked = 2.0f;
	value.hidden = 9.0f;
	value.nested.value = 3.0f;
	value.values[0] = 4.0f;
	value.values[1] = 5.0f;
	memcpy(value.name, "old", 4);
	wld.add<RuntimePatchComponent>(entity, value);

	ser::JsonDiagnostics diagnostics;
	CHECK(wld.patch_comp_json(entity, component.entity, "/x", "4.5", diagnostics));
	CHECK_FALSE(diagnostics.has_issues());
	CHECK(wld.get<RuntimePatchComponent>(entity).x == doctest::Approx(4.5f));

	// The value view ends before the rest of the buffer, which is not part of the patch.
	diagnostics.clear();
	CHECK(wld.patch_comp_json(entity, component.entity, "/x", util::str_view("6.0456789", 3), diagnostics));
	CHECK_FALSE(diagnostics.has_issues());
	CHECK(wld.get<RuntimePatchComponent>(entity).x == 6.0f);

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/x", util::str_view("1e0", 2), diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(wld.get<RuntimePatchComponent>(entity).x == 6.0f);

	diagnostics.clear();
	CHECK(wld.patch_comp_json(entity, component.entity, "/x", "4.5", diagnostics));

	diagnostics.clear();
	CHECK(wld.patch_comp_json(entity, component.entity, "/nested/value", "6.5", diagnostics));
	CHECK(wld.get<RuntimePatchComponent>(entity).nested.value == doctest::Approx(6.5f));

	diagnostics.clear();
	CHECK(wld.patch_comp_json(entity, component.entity, "/values/1", "7.5", diagnostics));
	CHECK(wld.get<RuntimePatchComponent>(entity).values[1] == doctest::Approx(7.5f));

	diagnostics.clear();
	CHECK(wld.patch_comp_json(entity, component.entity, "/name", "\"Gaia\"", diagnostics));
	CHECK(wld.patch_comp_json(entity, component.entity, "/name/0", "\"g\"", diagnostics));
	CHECK(strcmp(wld.get<RuntimePatchComponent>(entity).name, "gaia") == 0);

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/locked", "8.0", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::ReadOnlyField);
	CHECK(wld.get<RuntimePatchComponent>(entity).locked == doctest::Approx(2.0f));

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/hidden", "8.0", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::HiddenField);
	CHECK(wld.get<RuntimePatchComponent>(entity).hidden == doctest::Approx(9.0f));

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/x", "11.0", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::RangeViolation);
	CHECK(wld.get<RuntimePatchComponent>(entity).x == doctest::Approx(4.5f));

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/missing", "1", diagnostics));
	CHECK(diagnostics.hasErrors);

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/values/2", "1", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(wld.get<RuntimePatchComponent>(entity).values[1] == doctest::Approx(7.5f));

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/nested", "{}", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::UnsupportedPatchValue);

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/~2", "1", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::InvalidPatchPath);

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "x", "1", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::InvalidPatchPath);

	diagnostics.clear();
	CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/x", "5.0 6.0", diagnostics));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::InvalidJson);
	CHECK(wld.get<RuntimePatchComponent>(entity).x == doctest::Approx(4.5f));

	diagnostics.clear();
	CHECK_FALSE(
			wld.patch_comp_json(entity, component.entity, "/x", "5.0", diagnostics, {}, wld.runtime_schema_hash() + 1));
	CHECK(diagnostics.hasErrors);
	CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::StaleSchema);
	CHECK(wld.get<RuntimePatchComponent>(entity).x == doctest::Approx(4.5f));
}

TEST_CASE("Serialization - runtime json pointer read") {
	TestWorld twld;
	const ecs::RuntimeFieldInit nestedFields[] = {
			{util::str_view("value"), ecs::F32, offsetof(RuntimePatchNested, value), 0}};
	ecs::RuntimeTypeDesc nestedSchema{};
	nestedSchema.fields = nestedFields;
	nestedSchema.fieldCount = 1;
	const auto& nestedType = wld.add<RuntimePatchNested>(nestedSchema);

	ecs::RuntimeFieldInit fields[] = {
			{util::str_view("x"), ecs::F32, offsetof(RuntimePatchComponent, x), 0},
			{util::str_view("locked"), ecs::F32, offsetof(RuntimePatchComponent, locked), 0},
			{util::str_view("hidden"), ecs::F32, offsetof(RuntimePatchComponent, hidden), 0},
			{util::str_view("nested"), nestedType.entity, offsetof(RuntimePatchComponent, nested), 0},
			{util::str_view("values"), ecs::F32, offsetof(RuntimePatchComponent, values), 2},
			{util::str_view("name"), ecs::Char8, offsetof(RuntimePatchComponent, name), 8}};
	fields[1].flags = ecs::RuntimeFieldFlag_ReadOnly;
	fields[2].flags = ecs::RuntimeFieldFlag_Hidden;
	fields[5].jsonEncoding = ecs::RuntimeJsonEncoding::Utf8String;
	ecs::RuntimeTypeDesc schema{};
	schema.fields = fields;
	schema.fieldCount = (uint32_t)(sizeof(fields) / sizeof(fields[0]));
	const auto& component = wld.add<RuntimePatchComponent>(schema);

	RuntimePatchComponent value{};
	value.x = 1.5f;
	value.locked = 2.0f;
	value.hidden = 9.0f;
	value.nested.value = 3.25f;
	value.values[0] = 4.5f;
	value.values[1] = 5.5f;
	memcpy(value.name, "gaia", 5);

	ser::JsonDiagnostics diagnostics;
	const auto reads = [&](util::str_view pointer, util::str_view expected) {
		ser::ser_json writer;
		return ecs::component_to_json_at(component, &value, pointer, writer, diagnostics) && writer.str() == expected;
	};

	CHECK(reads("/x", "1.5"));
	CHECK(reads("/nested/value", "3.25"));
	CHECK(reads("/nested", "{\"value\":3.25}"));
	CHECK(reads("/values", "[4.5,5.5]"));
	CHECK(reads("/values/1", "5.5"));
	CHECK(reads("/name", "\"gaia\""));
	CHECK(reads("/name/1", "\"a\""));
	// Reading leaves what a patch may not change visible.
	CHECK(reads("/locked", "2"));
	CHECK(reads("/hidden", "9"));
	CHECK_FALSE(diagnostics.has_issues());

	// The whole component, as component_to_json writes it.
	ser::ser_json whole;
	CHECK(ecs::component_to_json(component, &value, whole));
	ser::ser_json root;
	CHECK(ecs::component_to_json_at(component, &value, "", root, diagnostics));
	CHECK(root.str() == whole.str());

	const auto refuses = [&](util::str_view pointer, ser::JsonDiagReason reason) {
		diagnostics.clear();
		ser::ser_json writer;
		return !ecs::component_to_json_at(component, &value, pointer, writer, diagnostics) && writer.str().empty() &&
					 diagnostics.hasErrors && diagnostics.items.back().reason == reason;
	};
	CHECK(refuses("/missing", ser::JsonDiagReason::InvalidPatchPath));
	CHECK(refuses("/values/2", ser::JsonDiagReason::InvalidPatchPath));
	CHECK(refuses("/x/0", ser::JsonDiagReason::InvalidPatchPath));
	CHECK(refuses("/~2", ser::JsonDiagReason::InvalidPatchPath));
	CHECK(refuses("/nested/", ser::JsonDiagReason::InvalidPatchPath));
	CHECK(refuses("x", ser::JsonDiagReason::InvalidPatchPath));

	SUBCASE("escaped symbolic enum field") {
		const ecs::RuntimeConstantInit constants[] = {{util::str_view("Idle"), 0}, {util::str_view("Running"), 1}};
		ecs::ComponentDesc enumDesc{};
		enumDesc.name = util::str_view("Runtime_Read_Mode");
		enumDesc.size = sizeof(uint32_t);
		enumDesc.alig = alignof(uint32_t);
		enumDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		enumDesc.runtimeType.underlyingType = ecs::U32;
		enumDesc.runtimeType.constants = constants;
		enumDesc.runtimeType.constantCount = 2;
		const auto& mode = wld.add(enumDesc);
		const ecs::RuntimeFieldInit modeFields[] = {{util::str_view("mode/value"), mode.entity, 0, 0}};
		ecs::ComponentDesc componentDesc{};
		componentDesc.name = util::str_view("Runtime_Read_Enum_Component");
		componentDesc.size = sizeof(uint32_t);
		componentDesc.alig = alignof(uint32_t);
		componentDesc.runtimeType.fields = modeFields;
		componentDesc.runtimeType.fieldCount = 1;
		const auto& modeComponent = wld.add(componentDesc);

		const uint32_t running = 1;
		ser::RuntimeJsonPolicy policy{};
		policy.symbolicEnums = true;
		ser::ser_json symbolic;
		CHECK(ecs::component_to_json_at(modeComponent, &running, "/mode~1value", symbolic, diagnostics, policy));
		CHECK(symbolic.str() == "\"Running\"");
		ser::ser_json numeric;
		CHECK(ecs::component_to_json_at(modeComponent, &running, "/mode~1value", numeric, diagnostics));
		CHECK(numeric.str() == "1");
	}
}

TEST_CASE("Serialization - validated runtime patch storage paths") {
	SUBCASE("SoA field") {
		TestWorld twld;
		constexpr uint8_t soaSizes[] = {sizeof(uint32_t), sizeof(double)};
		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("health"), ecs::U32, 0, 0}, {util::str_view("score"), ecs::F64, 8, 0}};
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Runtime_Patch_SoA");
		desc.size = 16;
		desc.alig = 8;
		desc.soa = 2;
		desc.pSoaSizes = soaSizes;
		desc.runtimeType.fields = fields;
		desc.runtimeType.fieldCount = 2;
		const auto& component = wld.add(desc);
		const auto entity = wld.add();
		wld.add(entity, component.entity);

		ser::JsonDiagnostics diagnostics;
		CHECK(wld.patch_comp_json(entity, component.entity, "/score", "3.5", diagnostics));
		const auto value = wld.get_raw_field(entity, component.entity, 1);
		CHECK(value.valid());
		if (value.valid())
			CHECK(*(const double*)value.data == doctest::Approx(3.5));
	}

	SUBCASE("typed sparse field") {
		TestWorld twld;
		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("x"), ecs::F32, offsetof(PositionSparse, x), 0},
				{util::str_view("y"), ecs::F32, offsetof(PositionSparse, y), 0},
				{util::str_view("z"), ecs::F32, offsetof(PositionSparse, z), 0}};
		ecs::RuntimeTypeDesc schema{};
		schema.fields = fields;
		schema.fieldCount = 3;
		const auto& component = wld.add<PositionSparse>(schema);
		const auto entity = wld.add();
		wld.add<PositionSparse>(entity, {1.0f, 2.0f, 3.0f});

		ser::JsonDiagnostics diagnostics;
		CHECK(wld.patch_comp_json(entity, component.entity, "/x", "2.5", diagnostics));
		CHECK(wld.get<PositionSparse>(entity).x == doctest::Approx(2.5f));
	}

	SUBCASE("pair payload") {
		TestWorld twld;
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("value"), ecs::F32, 0, 0}};
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Runtime_Patch_Relation");
		desc.size = sizeof(float);
		desc.alig = alignof(float);
		desc.runtimeType.fields = fields;
		desc.runtimeType.fieldCount = 1;
		const auto relation = wld.add(desc).entity;
		const auto target = wld.add();
		const auto source = wld.add();
		const auto pair = (ecs::Entity)ecs::Pair(relation, target);
		const float initial = 1.0f;
		CHECK(wld.add_raw(source, pair, &initial, sizeof(initial)));

		ser::JsonDiagnostics diagnostics;
		CHECK(wld.patch_comp_json(source, pair, "/value", "9.5", diagnostics));
		const auto value = wld.get_raw(source, pair);
		CHECK(value.valid());
		if (value.valid())
			CHECK(*(const float*)value.data == doctest::Approx(9.5f));
	}

	SUBCASE("dynamic vector element") {
		TestWorld twld;
		uint32_t commitCalls = 0;
		const ecs::RuntimeSequenceAdapter adapter{
				&commitCalls,
				[](void*, const ecs::RuntimeSequenceScope& scope, uint32_t& count) {
					const auto* value = (const RuntimeFloatVector*)scope.data;
					if (value == nullptr)
						return false;
					count = (uint32_t)value->values.size();
					return true;
				},
				[](void*, const ecs::RuntimeSequenceScope& scope, uint32_t index, ecs::RuntimeSequenceElement& out) {
					const auto* value = (const RuntimeFloatVector*)scope.data;
					if (value == nullptr || index >= value->values.size())
						return false;
					out.type = ecs::F32;
					out.data = &value->values[index];
					if (scope.mutData != nullptr)
						out.mutData = &((RuntimeFloatVector*)scope.mutData)->values[index];
					out.size = sizeof(float);
					return true;
				},
				nullptr,
				[](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement& element) {
					++*(uint32_t*)ctx;
					return *(const float*)element.data != 9.0f;
				}};
		ecs::RuntimeTypeDesc schema{};
		schema.typeKind = ecs::RuntimeTypeKind::Vector;
		schema.elementType = ecs::F32;
		schema.sequenceAdapter = &adapter;
		const auto& component = wld.add<RuntimeFloatVector>(schema);
		const auto entity = wld.add();
		RuntimeFloatVector value{};
		value.values.push_back(1.0f);
		value.values.push_back(2.0f);
		wld.add<RuntimeFloatVector>(entity, value);
		uint32_t setHits = 0;
		const auto onSet = wld.observer()
													 .event(ecs::ObserverEvent::OnSet)
													 .all(component.entity)
													 .on_each([&](ecs::Entity observed) {
														 CHECK(observed == entity);
														 ++setHits;
													 })
													 .entity();
		(void)onSet;

		ser::JsonDiagnostics diagnostics;
		CHECK(wld.patch_comp_json(entity, component.entity, "/1", "4.5", diagnostics));
		CHECK(wld.get<RuntimeFloatVector>(entity).values[1] == doctest::Approx(4.5f));
		CHECK(setHits == 1);
		CHECK(commitCalls == 1);
		diagnostics.clear();
		CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/1", "9.0", diagnostics));
		CHECK(wld.get<RuntimeFloatVector>(entity).values[1] == doctest::Approx(4.5f));
		CHECK(setHits == 1);
		CHECK(commitCalls == 2);
	}

	SUBCASE("escaped symbolic enum field") {
		TestWorld twld;
		const ecs::RuntimeConstantInit constants[] = {{util::str_view("Idle"), 0}, {util::str_view("Running"), 1}};
		ecs::ComponentDesc enumDesc{};
		enumDesc.name = util::str_view("Runtime_Patch_Mode");
		enumDesc.size = sizeof(uint32_t);
		enumDesc.alig = alignof(uint32_t);
		enumDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Enum;
		enumDesc.runtimeType.underlyingType = ecs::U32;
		enumDesc.runtimeType.constants = constants;
		enumDesc.runtimeType.constantCount = 2;
		const auto& mode = wld.add(enumDesc);
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("mode/value"), mode.entity, 0, 0}};
		ecs::ComponentDesc componentDesc{};
		componentDesc.name = util::str_view("Runtime_Patch_Enum_Component");
		componentDesc.size = sizeof(uint32_t);
		componentDesc.alig = alignof(uint32_t);
		componentDesc.runtimeType.fields = fields;
		componentDesc.runtimeType.fieldCount = 1;
		const auto& component = wld.add(componentDesc);
		const auto entity = wld.add();
		const uint32_t initial = 0;
		CHECK(wld.add_raw(entity, component.entity, &initial, sizeof(initial)));
		ser::RuntimeJsonPolicy policy{};
		policy.symbolicEnums = true;
		ser::JsonDiagnostics diagnostics;
		CHECK(wld.patch_comp_json(entity, component.entity, "/mode~1value", "\"Running\"", diagnostics, policy));
		const auto value = wld.get_raw(entity, component.entity);
		CHECK(value.valid());
		if (value.valid())
			CHECK(*(const uint32_t*)value.data == 1);
	}

	SUBCASE("tag endpoint") {
		TestWorld twld;
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Runtime_Patch_Tag");
		const auto& component = wld.add(desc);
		const auto entity = wld.add();
		wld.add(entity, component.entity);
		ser::JsonDiagnostics diagnostics;
		CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "", "1", diagnostics));
		CHECK(diagnostics.hasErrors);
		CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::MissingComponentStorage);
	}

	SUBCASE("failed opaque commit rolls back") {
		TestWorld twld;
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("value"), ecs::F32, 0, 0}};
		ecs::ComponentDesc projectedDesc{};
		projectedDesc.name = util::str_view("Runtime_Patch_Opaque_Projection");
		projectedDesc.size = sizeof(float);
		projectedDesc.alig = alignof(float);
		projectedDesc.runtimeType.fields = fields;
		projectedDesc.runtimeType.fieldCount = 1;
		const auto& projected = wld.add(projectedDesc);
		auto projectedType = projected.entity;
		const ecs::RuntimeOpaqueAdapter adapter{
				&projectedType,
				[](void* ctx, const ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& out) {
					out.data = scope.data;
					out.mutData = scope.mutData;
					out.size = sizeof(RuntimeRejectingOpaque);
					out.type = *(const ecs::Entity*)ctx;
					return true;
				},
				[](void*, ecs::RuntimeOpaqueScope&, ecs::RuntimeOpaqueValue&) {
					return false;
				}};
		ecs::RuntimeTypeDesc schema{};
		schema.typeKind = ecs::RuntimeTypeKind::Opaque;
		schema.opaqueAsType = projected.entity;
		schema.opaqueAdapter = &adapter;
		const auto& component = wld.add<RuntimeRejectingOpaque>(schema);
		const auto entity = wld.add();
		wld.add<RuntimeRejectingOpaque>(entity, {1.0f});

		ser::JsonDiagnostics diagnostics;
		CHECK_FALSE(wld.patch_comp_json(entity, component.entity, "/value", "2.0", diagnostics));
		CHECK(diagnostics.hasErrors);
		CHECK(diagnostics.items.back().reason == ser::JsonDiagReason::UnsupportedPatchValue);
		CHECK(wld.get<RuntimeRejectingOpaque>(entity).value == doctest::Approx(1.0f));
	}
}

#if GAIA_USE_SAFE_ENTITY
namespace {
	struct LoadResetSafeHolderTable {
		ecs::SafeEntity ref;
	};

	struct LoadResetSafeHolderDf {
		GAIA_STORAGE(DontFragment);
		ecs::SafeEntity ref;
	};

	struct LoadTempSafeCtx {
		ecs::World* pWorld = nullptr;
		ecs::Entity target = ecs::EntityBad;
		uint32_t loadCalls = 0;
	};
	LoadTempSafeCtx g_loadTempSafeCtx{};

	struct LoadTempSafeTable {
		uint32_t val = 0;

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(val);
		}
		template <typename Serializer>
		void load(Serializer& s) {
			s.load(val);
			if (g_loadTempSafeCtx.pWorld != nullptr && g_loadTempSafeCtx.target != ecs::EntityBad) {
				++g_loadTempSafeCtx.loadCalls;
				// Storage-dependent lookups must safely reject detached core records during load.
				(void)g_loadTempSafeCtx.pWorld->has_direct(g_loadTempSafeCtx.target, ecs::Core);
				ecs::SafeEntity tmp(*g_loadTempSafeCtx.pWorld, g_loadTempSafeCtx.target);
				CHECK(g_loadTempSafeCtx.pWorld->fetch(g_loadTempSafeCtx.target).refCnt >= 2U);
			}
		}
	};

	struct LoadTempSafeDf {
		GAIA_STORAGE(DontFragment);
		uint32_t val = 0;

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(val);
		}
		template <typename Serializer>
		void load(Serializer& s) {
			s.load(val);
			if (g_loadTempSafeCtx.pWorld != nullptr && g_loadTempSafeCtx.target != ecs::EntityBad) {
				++g_loadTempSafeCtx.loadCalls;
				// Storage-dependent lookups must safely reject detached core records during load.
				(void)g_loadTempSafeCtx.pWorld->has_direct(g_loadTempSafeCtx.target, ecs::Core);
				ecs::SafeEntity tmp(*g_loadTempSafeCtx.pWorld, g_loadTempSafeCtx.target);
				CHECK(g_loadTempSafeCtx.pWorld->fetch(g_loadTempSafeCtx.target).refCnt >= 2U);
			}
		}
	};

	struct LoadPairSafeComp {
		ecs::Entity savedPair = ecs::EntityBad;
		ecs::SafeEntity loadedRef;

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(savedPair);
		}
		template <typename Serializer>
		void load(Serializer& s) {
			if (g_loadTempSafeCtx.pWorld != nullptr) {
				++g_loadTempSafeCtx.loadCalls;
				ecs::SafeEntity bound(*g_loadTempSafeCtx.pWorld, ecs::Core);
				bound.load(s);
				loadedRef = GAIA_MOV(bound);
				savedPair = loadedRef.entity();
			} else {
				s.load(savedPair);
			}
		}
	};
} // namespace

TEST_CASE("Serialization - entities referenced by SafeEntity") {
	auto reuses_id = [](ecs::World& w, ecs::Entity entity) {
		for (uint32_t i = 0; i < 64; ++i) {
			if (w.add().id() == entity.id())
				return true;
		}
		return false;
	};

	// how: 0 = held, 1 = held with a deferred del(), 2 = held and deleted by a cleanup rule
	for (uint32_t how = 0; how < 3; ++how) {
		ser::bin_stream buffer;
		ecs::Entity e;
		{
			ecs::World in;
			e = in.add();
			const auto parent = in.add();
			const ecs::SafeEntity held(in, e);
			if (how == 1)
				in.del(e);
			else if (how == 2) {
				in.child(e, parent);
				in.del(parent);
			}
			in.update();
			CHECK(in.valid(e) == (how != 2));

			in.set_serializer(buffer);
			in.save();
		}

		TestWorld twld;
		CHECK(wld.load(buffer));
		// SafeEntity handles do not survive a load. The world's own reference is all that is left.
		if (how != 2) {
			CHECK(wld.valid(e));
			wld.del(e);
		}
		twld.update();
		CHECK_FALSE(wld.valid(e));
		CHECK(reuses_id(wld, e));
	}

	SUBCASE("pair whose endpoint a cleanup rule deleted") {
		ser::bin_stream buffer;
		ecs::Entity rel;
		ecs::Entity tgt;
		ecs::Entity src;
		{
			ecs::World in;
			const auto parent = in.add();
			rel = in.add();
			tgt = in.add();
			src = in.add();
			in.add(src, ecs::Pair(rel, tgt));
			in.child(rel, parent);
			const ecs::SafeEntity held(in, ecs::Pair(rel, tgt));
			in.del(parent);
			in.update();
			CHECK_FALSE(in.valid(rel));

			in.set_serializer(buffer);
			in.save();
		}

		TestWorld twld;
		CHECK(wld.load(buffer));
		twld.update();
		CHECK_FALSE(wld.valid(rel));
		CHECK(wld.valid(tgt));
		CHECK(wld.valid(src));
		CHECK_FALSE(wld.has(src, ecs::Pair(rel, tgt)));

		ecs::Entity fresh = ecs::EntityBad;
		for (uint32_t i = 0; i < 64 && fresh == ecs::EntityBad; ++i) {
			const auto candidate = wld.add();
			if (candidate.id() == rel.id())
				fresh = candidate;
		}
		CHECK(fresh != ecs::EntityBad);
		CHECK_FALSE(wld.has(src, ecs::Pair(fresh, tgt)));
	}

	SUBCASE("load defers SafeEntity deletion triggered by component destructors during reset") {
		ser::bin_stream buffer;
		ecs::Entity savedEnt;
		{
			ecs::World in;
			(void)in.add<Position>();
			(void)in.add<LoadResetSafeHolderTable>();
			(void)in.add<LoadResetSafeHolderDf>();
			savedEnt = in.add();
			in.add<Position>(savedEnt, {7.0f, 8.0f, 9.0f});
			in.set_serializer(buffer);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<LoadResetSafeHolderTable>();
		(void)wld.add<LoadResetSafeHolderDf>();

		// Put targetTable and holderTable in the same archetype so an immediate del(targetTable) from
		// holderTable's destructor during strip_non_core_rows_for_load mutates the chunk mid-strip.
		const auto targetTable = wld.add();
		wld.add<Position>(targetTable, {1.0f, 0.0f, 0.0f});
		wld.add<LoadResetSafeHolderTable>(targetTable);
		const auto holderTable = wld.add();
		wld.add<Position>(holderTable, {2.0f, 0.0f, 0.0f});
		wld.add<LoadResetSafeHolderTable>(holderTable, {ecs::SafeEntity(wld, targetTable)});

		// Also hold a deleted entity via a DontFragment sparse component so its destructor runs
		// while reset_state_for_load clears m_sparseComponentsByComp.
		const auto targetSparse = wld.add();
		wld.add<Position>(targetSparse, {3.0f, 0.0f, 0.0f});
		const auto holderSparse = wld.add();
		wld.add<LoadResetSafeHolderDf>(holderSparse, {ecs::SafeEntity(wld, targetSparse)});

		wld.del(targetTable);
		wld.del(targetSparse);
		CHECK(wld.valid(targetTable));
		CHECK(wld.valid(targetSparse));

		uint32_t delObserverHits = 0;
#if GAIA_OBSERVERS_ENABLED
		wld.observer().event(ecs::ObserverEvent::OnDel).all<Position>().on_each([&](ecs::Entity) {
			++delObserverHits;
		});
#endif

		CHECK(wld.load(buffer));
		CHECK(delObserverHits == 0U);
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<Position>(savedEnt).x == doctest::Approx(7.0f));
		// Deferred SafeEntity deletions queued during reset must not delete loaded entities on update.
		twld.update();
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<Position>(savedEnt).x == doctest::Approx(7.0f));
	}

	SUBCASE("SafeEntity held by a component on a core entity does not release a newly loaded entity") {
		ser::bin_stream buffer;
		ecs::Entity savedEnt;
		{
			ecs::World in;
			(void)in.add<Position>();
			(void)in.add<LoadResetSafeHolderTable>();
			savedEnt = in.add();
			in.add<Position>(savedEnt, {11.0f, 12.0f, 13.0f});
			in.set_serializer(buffer);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<LoadResetSafeHolderTable>();

		// Attach a SafeEntity holder directly onto a core entity referencing the same handle as savedEnt.
		const auto oldTarget = wld.add();
		CHECK(oldTarget == savedEnt);
		wld.add<Position>(oldTarget, {1.0f, 0.0f, 0.0f});
		wld.add<LoadResetSafeHolderTable>(ecs::Parent, {ecs::SafeEntity(wld, oldTarget)});
		// Also hold SafeEntity refs to surviving core entities and preserved core pairs in discarded pre-load rows.
		const auto coreRefHolder = wld.add();
		wld.add<LoadResetSafeHolderTable>(coreRefHolder, {ecs::SafeEntity(wld, ecs::Parent)});
		const auto corePairRefHolder = wld.add();
		const auto preservedCorePair = ecs::Pair(ecs::OnDelete, ecs::Error);
		wld.add<LoadResetSafeHolderTable>(corePairRefHolder, {ecs::SafeEntity(wld, preservedCorePair)});
		CHECK(wld.fetch(ecs::Parent).refCnt > 1U);
		CHECK(wld.fetch(preservedCorePair).refCnt > 1U);

		CHECK(wld.load(buffer));
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<Position>(savedEnt).x == doctest::Approx(11.0f));
		CHECK(wld.fetch(ecs::Parent).refCnt == 1U);
		CHECK(wld.fetch(preservedCorePair).refCnt == 1U);
		twld.update();
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<Position>(savedEnt).x == doctest::Approx(11.0f));

		wld.del(savedEnt);
		twld.update();
		CHECK_FALSE(wld.valid(savedEnt));
	}

	SUBCASE("SafeEntity held by a component on a preserved core pair is discarded and reconciled on load") {
		ser::bin_stream buffer;
		ecs::Entity savedEnt;
		{
			ecs::World in;
			(void)in.add<Position>();
			(void)in.add<LoadResetSafeHolderTable>();
			savedEnt = in.add();
			in.add<Position>(savedEnt, {21.0f, 22.0f, 23.0f});
			in.set_serializer(buffer);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<LoadResetSafeHolderTable>();

		const auto initCorePair = ecs::Pair(ecs::OnDeleteTarget, ecs::Delete);
		const auto* pCleanArch = wld.fetch(initCorePair).pArchetype;
		const auto oldTarget = wld.add();
		CHECK(oldTarget == savedEnt);
		wld.add<Position>(oldTarget, {1.0f, 0.0f, 0.0f});
		wld.add<LoadResetSafeHolderTable>(initCorePair, {ecs::SafeEntity(wld, oldTarget)});
		CHECK(wld.has<LoadResetSafeHolderTable>(initCorePair));
		CHECK(wld.fetch(initCorePair).pArchetype != pCleanArch);

		CHECK(wld.load(buffer));
		CHECK_FALSE(wld.has<LoadResetSafeHolderTable>(initCorePair));
		CHECK(wld.fetch(initCorePair).pArchetype == pCleanArch);
		CHECK(wld.valid(savedEnt));
		CHECK(wld.fetch(savedEnt).refCnt == 1U);
		CHECK(wld.get<Position>(savedEnt).x == doctest::Approx(21.0f));

		twld.update();
		CHECK(wld.valid(savedEnt));
		wld.del(savedEnt);
		twld.update();
		CHECK_FALSE(wld.valid(savedEnt));
	}

	SUBCASE("temporary SafeEntity acquired in custom component loaders releases symmetrically") {
		ser::bin_stream buffer;
		ecs::Entity savedEnt;
		{
			ecs::World in;
			(void)in.add<LoadTempSafeTable>();
			(void)in.add<LoadTempSafeDf>();
			savedEnt = in.add();
			in.add<LoadTempSafeTable>(savedEnt, {77U});
			in.add<LoadTempSafeDf>(savedEnt, {88U});
			// Also attach the custom table component to ecs::Parent so loading exercises detached core-record fetch.
			in.add<LoadTempSafeTable>(ecs::Parent, {99U});
			in.set_serializer(buffer);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<LoadTempSafeTable>();
		(void)wld.add<LoadTempSafeDf>();
		// Put ecs::Parent in the same archetype pre-load so non-merge pre-clear detaches its record before load().
		wld.add<LoadTempSafeTable>(ecs::Parent, {11U});

		g_loadTempSafeCtx = {&wld, ecs::Parent, 0U};
		const bool loadedCoreRef = wld.load(buffer);
		const auto coreLoadCalls = g_loadTempSafeCtx.loadCalls;
		g_loadTempSafeCtx = {};

		CHECK(loadedCoreRef);
		CHECK(coreLoadCalls == 3U);
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<LoadTempSafeTable>(ecs::Parent).val == 99U);
		CHECK(wld.fetch(ecs::Parent).refCnt == 1U);

		g_loadTempSafeCtx = {&wld, savedEnt, 0U};
		const bool loaded = wld.load(buffer);
		const auto loadCalls = g_loadTempSafeCtx.loadCalls;
		g_loadTempSafeCtx = {};

		CHECK(loaded);
		CHECK(loadCalls == 3U);
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<LoadTempSafeTable>(savedEnt).val == 77U);
		CHECK(wld.get<LoadTempSafeDf>(savedEnt).val == 88U);
		CHECK(wld.fetch(savedEnt).refCnt == 1U);

		wld.del(savedEnt);
		twld.update();
		CHECK_FALSE(wld.valid(savedEnt));
	}

	SUBCASE("SafeEntity::load retains exact core pair references during component deserialization") {
		const auto targetPair = ecs::Pair(ecs::OnDeleteTarget, ecs::Delete);
		ser::bin_stream buffer;
		{
			ecs::World in;
			(void)in.add<LoadPairSafeComp>();
			in.add<LoadPairSafeComp>(targetPair, {targetPair, {}});
			in.set_serializer(buffer);
			in.save();
		}

		ecs::World dst;
		(void)dst.add<LoadPairSafeComp>();
		g_loadTempSafeCtx = {&dst, targetPair, 0U};
		const bool loaded = dst.load(buffer);
		const auto loadCalls = g_loadTempSafeCtx.loadCalls;
		g_loadTempSafeCtx = {};

		CHECK(loaded);
		CHECK(loadCalls == 1U);
		CHECK(dst.has<LoadPairSafeComp>(targetPair));
		const auto& comp = dst.get<LoadPairSafeComp>(targetPair);
		CHECK(comp.savedPair == targetPair);
		CHECK(comp.loadedRef.entity() == targetPair);
		CHECK(dst.fetch(targetPair).refCnt == 2U);

		// A delete-requested exact pair must still be rejected by SafeEntity::load() during load.
		{
			ser::bin_stream delPairBuf;
			ecs::Entity rel = ecs::EntityBad;
			ecs::Entity tgt = ecs::EntityBad;
			ecs::Entity holder = ecs::EntityBad;
			ecs::Entity delPair = ecs::EntityBad;
			{
				ecs::World in;
				(void)in.add<LoadPairSafeComp>();
				rel = in.add();
				tgt = in.add();
				holder = in.add();
				delPair = ecs::Pair(rel, tgt);
				in.add(holder, ecs::Pair(rel, tgt));
				in.add<LoadPairSafeComp>(holder, {delPair, {}});
				in.del(delPair);
				in.set_serializer(delPairBuf);
				in.save();
			}

			ecs::World delDst;
			(void)delDst.add<LoadPairSafeComp>();
			g_loadTempSafeCtx = {&delDst, delPair, 0U};
			const bool delLoaded = delDst.load(delPairBuf);
			const auto delLoadCalls = g_loadTempSafeCtx.loadCalls;
			g_loadTempSafeCtx = {};

			CHECK(delLoaded);
			CHECK(delLoadCalls == 1U);
			CHECK_FALSE(delDst.valid(delPair));
			CHECK(delDst.valid(rel));
			CHECK(delDst.valid(tgt));
			const auto& rejectedRef = delDst.get<LoadPairSafeComp>(holder).loadedRef;
			CHECK(rejectedRef.entity() == ecs::EntityBad);
			// Copying or copy-assigning a rejected world-bound SafeEntity must remain safe.
			const ecs::SafeEntity copiedRef(rejectedRef);
			CHECK(copiedRef.entity() == ecs::EntityBad);
			ecs::SafeEntity assignedRef(delDst, rel);
			assignedRef = rejectedRef;
			CHECK(assignedRef.entity() == ecs::EntityBad);
			CHECK(delDst.fetch(rel).refCnt == 1U);
			CHECK(delDst.fetch(tgt).refCnt == 1U);
		}
	}

	SUBCASE("older snapshot load strips user SafeEntity holders attached to newer built-ins") {
		const uint32_t currLastCoreId = ecs::GAIA_ID(LastCoreComponent).id();
		CHECK(currLastCoreId >= 2U);
		if (currLastCoreId < 2U)
			return;
		const uint32_t savedLastCoreId = currLastCoreId - 2U;

		TestWorld twld;
		const auto& compItem = wld.add<LoadResetSafeHolderTable>();
		const auto compSymbol = compItem.symbol_name();

		const ecs::Entity oldCompEntity(savedLastCoreId + 1U, 0, false, false);
		ecs::Component oldComp = compItem.comp;
		oldComp.data.id = oldCompEntity.id();
		const ecs::Entity oldUserEntity(savedLastCoreId + 2U, 0, true, false);
		const ecs::Entity expectedUserEntity(currLastCoreId + 2U, 0, true, false);

		ser::bin_stream fwdBuf;
		auto s = ser::make_serializer(fwdBuf);
		s.save((uint32_t)7U);
		s.save(savedLastCoreId);

		s.save((uint32_t)1U);
		s.save(oldCompEntity.val);
		s.save(oldComp.val);
		s.save(compSymbol.size());
		s.save_raw(compSymbol.data(), compSymbol.size(), ser::serialization_type_id::c8);

		s.save((uint32_t)2U);
		{
			ecs::EntityContainer ec{};
			ec.idx = oldCompEntity.id();
			ec.data.gen = oldCompEntity.gen();
			ec.data.ent = 0;
			ec.data.pair = 0;
			ec.row = 0;
			s.save(true);
			s.save(ec.idx);
			s.save(ec.dataRaw);
			s.save(ec.row);
			s.save(ec.flags);
			s.save((uint32_t)1U);
			s.save((uint32_t)0U);
			s.save((uint32_t)0U);
		}
		{
			ecs::EntityContainer ec{};
			ec.idx = oldUserEntity.id();
			ec.data.gen = oldUserEntity.gen();
			ec.data.ent = 1;
			ec.data.pair = 0;
			ec.row = 0;
			s.save(true);
			s.save(ec.idx);
			s.save(ec.dataRaw);
			s.save(ec.row);
			s.save(ec.flags);
			s.save((uint32_t)1U);
			s.save((uint32_t)1U);
			s.save((uint32_t)0U);
		}

		s.save((uint32_t)0U);
		s.save(ecs::Entity::IdMask);
		s.save((uint32_t)0U);

		s.save((uint32_t)2U);
		{
			const auto* pCompArch = wld.fetch(ecs::GAIA_ID(Component)).pArchetype;
			CHECK(pCompArch != nullptr);
			if (pCompArch == nullptr)
				return;
			const auto compArchIds = pCompArch->ids_view();
			s.save((uint32_t)compArchIds.size());
			for (auto id: compArchIds)
				s.save(id);
			s.save((uint32_t)0U);
			s.save((uint32_t)0U);
			s.save((uint32_t)1U);
			s.save((uint32_t)0U);
			s.save((uint16_t)1U);
			s.save((uint16_t)1U);
			s.save((uint16_t)0U);
			s.save((uint16_t)0U);
			s.save(oldCompEntity);
			ecs::EntityDesc savedDesc{};
			savedDesc.name = compSymbol.data();
			savedDesc.name_len = compSymbol.size();
			wld.comp_cache().get(ecs::GAIA_ID(EntityDesc)).save(s, &savedDesc, 0, 1, 1);
			wld.comp_cache().get(ecs::GAIA_ID(Component)).save(s, &oldComp, 0, 1, 1);
			s.save(false);
		}
		{
			s.save((uint32_t)1U);
			s.save(oldCompEntity);
			s.save((uint32_t)0U);
			s.save((uint32_t)1U);
			s.save((uint32_t)1U);
			s.save((uint32_t)0U);
			s.save((uint16_t)1U);
			s.save((uint16_t)1U);
			s.save((uint16_t)0U);
			s.save((uint16_t)0U);
			s.save(oldUserEntity);
			LoadResetSafeHolderTable emptyHolder{};
			compItem.save(s, &emptyHolder, 0, 1, 1);
			s.save(false);
		}

		s.save((uint32_t)1U);
		s.save((uint32_t)0U);
		s.save((uint32_t)0U);
		s.save((uint32_t)1U);
		s.save(oldCompEntity);
		s.save((uint8_t)2U);
		s.save((uint32_t)0U);

		// Attach a SafeEntity holder referencing expectedUserEntity onto ecs::Inheritable (absent from the older snapshot).
		const auto preLoadTarget = wld.add();
		CHECK(preLoadTarget == expectedUserEntity);
		wld.add<LoadResetSafeHolderTable>(ecs::Inheritable, {ecs::SafeEntity(wld, preLoadTarget)});
		CHECK(wld.has<LoadResetSafeHolderTable>(ecs::Inheritable));

		CHECK(wld.load(fwdBuf));
		CHECK_FALSE(wld.has<LoadResetSafeHolderTable>(ecs::Inheritable));
		CHECK(wld.valid(ecs::Inheritable));
		CHECK(wld.valid(expectedUserEntity));
		CHECK(wld.fetch(expectedUserEntity).refCnt == 1U);

		twld.update();
		CHECK(wld.valid(expectedUserEntity));
		wld.del(expectedUserEntity);
		twld.update();
		CHECK_FALSE(wld.valid(expectedUserEntity));
	}
}
#endif

struct Bug070DynVec {
	cnt::darray<uint32_t> values;
};

TEST_CASE("Serialization - BUG-070 unchecked binary bounds and ser_dispatch") {
	SUBCASE("World::load_json rejects empty and truncated binary snapshots cleanly") {
		ecs::World w;
		ser::JsonDiagnostics diag;
		CHECK_FALSE(w.load_json("{\"format\":1,\"binary\":[]}", diag));
		CHECK(diag.hasErrors);
		CHECK_FALSE(w.load_json("{\"format\":1,\"binary\":[]}"));

		ser::ser_json saved;
		{
			ecs::World src;
			(void)src.add<Position>();
			const auto e = src.add();
			src.add<Position>(e, {1.0f, 2.0f, 3.0f});
			CHECK(src.save_json(saved, ser::JsonSaveFlags::Default));
		}

		// Parse saved binary array, then feed multiple truncated prefixes through JSON.
		const auto& savedStr = saved.str();
		const auto binKeyPos = savedStr.find("\"binary\":[");
		CHECK(binKeyPos != BadIndex);
		const auto arrBegin = binKeyPos != BadIndex ? savedStr.find('[', binKeyPos) : BadIndex;
		const auto arrEnd = arrBegin != BadIndex ? savedStr.find(']', arrBegin) : BadIndex;
		CHECK(arrBegin != BadIndex);
		CHECK(arrEnd != BadIndex);

		ser::ser_buffer_binary fullBin;
		if (arrBegin != BadIndex && arrEnd != BadIndex) {
			ser::ser_json arrReader(savedStr.data() + arrBegin, arrEnd - arrBegin + 1U);
			CHECK(ser::detail::parse_json_byte_array(arrReader, fullBin));
		}
		CHECK(fullBin.bytes() > 8);

		const uint32_t cutPoints[] = {4U, 8U, 12U, fullBin.bytes() / 2U, fullBin.bytes() > 0 ? fullBin.bytes() - 1U : 0U};
		for (uint32_t cutLen: cutPoints) {
			ser::ser_json payload;
			payload.begin_object();
			payload.key("format");
			payload.value_int(1);
			payload.key("binary");
			payload.begin_array();
			const auto* pBytes = (const uint8_t*)fullBin.data();
			GAIA_FOR(cutLen) payload.value_int(pBytes[i]);
			payload.end_array();
			payload.end_object();

			ecs::World dst;
			(void)dst.add<Position>();
			ser::JsonDiagnostics truncDiag;
			CHECK_FALSE(dst.load_json(payload.str(), truncDiag));
			CHECK(truncDiag.hasErrors);
		}
	}

	SUBCASE("json_to_component fails with diagnostics on truncated $raw") {
		ecs::World w;
		const auto& comp = w.add<Bug070DynVec>();
		Bug070DynVec out{};
		ser::JsonDiagnostics diag;
		ser::ser_json reader("{\"$raw\":[1,2]}");
		CHECK_FALSE(ecs::json_to_component(comp, &out, reader, diag));
		CHECK(diag.hasErrors);

		bool ok = true;
		ser::ser_json reader2("{\"$raw\":[1,2]}");
		CHECK_FALSE(ecs::json_to_component(comp, &out, reader2, ok));
		CHECK_FALSE(ok);
	}

	SUBCASE("World::load bounds idsSize, chunkCnt, chunkIdx, and chunk count") {
		ser::bin_stream base;
		uint32_t versionOffset = 0;
		(void)versionOffset;
		{
			ecs::World src;
			const auto e = src.add();
			src.name(e, "e0");
			src.set_serializer(base);
			src.save();
		}

		// Corrupt idsSize directly after entities/nextFreeIdx/freeItems/archetypesSize in a crafted minimal v6 snapshot.
		uint32_t versionHdr = 0;
		uint32_t lastCoreId = 0;
		{
			ser::bin_stream probe;
			ecs::World emptySrc;
			emptySrc.set_serializer(probe);
			emptySrc.save();
			probe.seek(0);
			probe.load_raw(&versionHdr, sizeof(versionHdr), ser::serialization_type_id::u32);
			probe.load_raw(&lastCoreId, sizeof(lastCoreId), ser::serialization_type_id::u32);
		}

		ser::ser_buffer_binary badArch;
		badArch.save(versionHdr);
		badArch.save(lastCoreId);
		badArch.save((uint32_t)0); // savedComponentCnt
		badArch.save((uint32_t)0); // newEntities
		badArch.save((uint32_t)0); // pairsCnt
		badArch.save((uint32_t)0); // m_nextFreeIdx
		cnt::darray<uint32_t> freeItems;
		ser::save(badArch, freeItems);
		badArch.save((uint32_t)1); // archetypesSize
		badArch.save((uint32_t)(ecs::ChunkHeader::MAX_COMPONENTS + 1)); // invalid idsSize!

		ecs::World dst;
		auto s = ser::make_serializer(badArch);
		CHECK_FALSE(dst.load(s));
		CHECK(s.failed());

		// Also corrupt chunkIdx >= chunkCnt for a 0-component archetype.
		ser::ser_buffer_binary badChunk;
		badChunk.save(versionHdr);
		badChunk.save(lastCoreId);
		badChunk.save((uint32_t)0); // savedComponentCnt
		badChunk.save((uint32_t)0); // newEntities
		badChunk.save((uint32_t)0); // pairsCnt
		badChunk.save((uint32_t)0); // m_nextFreeIdx
		ser::save(badChunk, freeItems);
		badChunk.save((uint32_t)1); // archetypesSize
		badChunk.save((uint32_t)0); // idsSize = 0
		badChunk.save((uint32_t)0); // firstFreeChunkIdx
		badChunk.save((uint32_t)0); // listIdx
		badChunk.save((uint32_t)1); // chunkCnt = 1
		badChunk.save((uint32_t)5); // out-of-range chunkIdx = 5!

		ecs::World dst2;
		auto s2 = ser::make_serializer(badChunk);
		CHECK_FALSE(dst2.load(s2));
		CHECK(s2.failed());

		// Also reject duplicate chunkIdx = 0 when chunkCnt = 2 immediately upon reading the duplicate index.
		ser::ser_buffer_binary dupChunk;
		dupChunk.save(versionHdr);
		dupChunk.save(lastCoreId);
		dupChunk.save((uint32_t)0); // savedComponentCnt
		dupChunk.save((uint32_t)0); // newEntities
		dupChunk.save((uint32_t)0); // pairsCnt
		dupChunk.save((uint32_t)0); // m_nextFreeIdx
		ser::save(dupChunk, freeItems);
		dupChunk.save((uint32_t)1); // archetypesSize
		dupChunk.save((uint32_t)0); // idsSize = 0
		dupChunk.save((uint32_t)0); // firstFreeChunkIdx
		dupChunk.save((uint32_t)0); // listIdx
		dupChunk.save((uint32_t)2); // chunkCnt = 2
		dupChunk.save((uint32_t)0); // first chunk claims chunkIdx = 0
		dupChunk.save((uint16_t)0); // chunk count = 0
		dupChunk.save((uint32_t)0); // duplicate chunkIdx = 0!
		const auto dupIdxEndPos = dupChunk.tell();
		// Supply a complete trailing payload so rejection cannot be masked by EOF.
		dupChunk.save((uint16_t)0);
		dupChunk.save(false); // reqDel
		dupChunk.save((uint32_t)1); // m_worldVersion
		dupChunk.save((uint32_t)0); // non-fragmenting relation edges
		dupChunk.save((uint32_t)0); // sparse store count
		dupChunk.save((uint32_t)0); // named entities
		dupChunk.save((uint32_t)0); // aliased entities

		ecs::World dst3;
		auto s3 = ser::make_serializer(dupChunk);
		CHECK_FALSE(dst3.load(s3));
		CHECK(s3.failed());
		CHECK(s3.tell() == dupIdxEndPos);

		// Also reject duplicate chunkIdx = 0 in the preserveMerge older-snapshot path immediately.
		if (lastCoreId >= 2U) {
			const uint32_t savedLastCoreId = lastCoreId - 2U;
			ecs::World dst4;
			const auto* pCompArch = dst4.fetch(ecs::GAIA_ID(Component)).pArchetype;
			CHECK(pCompArch != nullptr);
			if (pCompArch != nullptr) {
				ser::ser_buffer_binary dupMergeChunk;
				dupMergeChunk.save((uint32_t)7U);
				dupMergeChunk.save(savedLastCoreId);
				dupMergeChunk.save((uint32_t)0U); // savedComponentCnt
				dupMergeChunk.save((uint32_t)0U); // newEntities
				dupMergeChunk.save((uint32_t)0U); // pairsCnt
				dupMergeChunk.save((uint32_t)0U); // m_nextFreeIdx
				ser::save(dupMergeChunk, freeItems);
				dupMergeChunk.save((uint32_t)1U); // archetypesSize
				const auto compArchIds = pCompArch->ids_view();
				dupMergeChunk.save((uint32_t)compArchIds.size());
				for (auto id: compArchIds)
					dupMergeChunk.save(id);
				dupMergeChunk.save((uint32_t)0U); // firstFreeChunkIdx
				dupMergeChunk.save((uint32_t)0U); // listIdx
				dupMergeChunk.save((uint32_t)2U); // chunkCnt = 2
				dupMergeChunk.save((uint32_t)0U); // first chunk claims chunkIdx = 0
				dupMergeChunk.save((uint16_t)0U); // chunk count = 0
				dupMergeChunk.save((uint32_t)0U); // duplicate chunkIdx = 0!
				const auto dupMergeIdxEndPos = dupMergeChunk.tell();
				dupMergeChunk.save((uint16_t)0U);
				dupMergeChunk.save(false);
				dupMergeChunk.save((uint32_t)1U);
				dupMergeChunk.save((uint32_t)0U);
				dupMergeChunk.save((uint32_t)0U);
				dupMergeChunk.save((uint32_t)0U);
				dupMergeChunk.save((uint32_t)0U);

				auto s4 = ser::make_serializer(dupMergeChunk);
				CHECK_FALSE(dst4.load(s4));
				CHECK(s4.failed());
				CHECK(s4.tell() == dupMergeIdxEndPos);
			}
		}
	}

	SUBCASE("ser_dispatch enforces bounds for fixed-capacity sarray, sarray_ext, and darray") {
		// 1. cnt::sarray<uint32_t, 2> with serialized count = 10 must fail cleanly without OOB write.
		{
			ser::ser_buffer_binary buf;
			cnt::sarray<uint32_t, 2> src{};
			src[0] = 11U;
			src[1] = 22U;
			ser::save(buf, src);

			// Overwrite the leading uint32_t size field to 10.
			buf.seek(0);
			buf.save((uint32_t)10U);
			buf.seek(0);

			struct Guarded {
				cnt::sarray<uint32_t, 2> arr{};
				uint32_t canary = 0xCAFEBABEU;
			} guarded{};
			auto s = ser::make_serializer(buf);
			s.load(guarded.arr);
			CHECK(s.failed());
			CHECK(guarded.canary == 0xCAFEBABEU);
		}

		// 2. cnt::sarray_ext<uint32_t, 2> with serialized count = 5 must fail without asserting max_size.
		{
			ser::ser_buffer_binary buf;
			cnt::sarray_ext<uint32_t, 2> src;
			src.push_back(7U);
			ser::save(buf, src);
			buf.seek(0);
			buf.save((uint32_t)5U);
			buf.seek(0);

			cnt::sarray_ext<uint32_t, 2> dst;
			auto s = ser::make_serializer(buf);
			s.load(dst);
			CHECK(s.failed());
		}

		// 3. cnt::darray<uint32_t> with huge count on short buffer fails without OOM.
		{
			ser::ser_buffer_binary buf;
			buf.save((uint32_t)0x7fffffffU);
			buf.save((uint32_t)1U);
			buf.seek(0);

			cnt::darray<uint32_t> dst;
			auto s = ser::make_serializer(buf);
			s.load(dst);
			CHECK(s.failed());
			CHECK(dst.empty());
		}

		// 4. bin_stream load_raw on empty buffer fails without asserting.
		{
			ser::bin_stream bs;
			uint64_t val = 99U;
			bs.load_raw(&val, sizeof(val), ser::serialization_type_id::u64);
			CHECK(bs.failed());
			CHECK(val == 0U);
		}
	}
}

struct Bug071DynVec {
	cnt::darray<uint32_t> values;
};

TEST_CASE("Serialization - BUG-071 func_save check leak and SoA offset safety") {
	SUBCASE("World::save_json row 1 $raw does not include trailing bytes from row 0") {
		ecs::World w;
		const auto e0 = w.add();
		const auto e1 = w.add();
		w.add<Bug071DynVec>(e0);
		w.add<Bug071DynVec>(e1);

		{
			auto mut0 = w.set<Bug071DynVec>(e0);
			GAIA_FOR(10) mut0.values.push_back(100U + i);
		}
		{
			auto mut1 = w.set<Bug071DynVec>(e1);
			mut1.values.push_back(42U);
		}

		ser::ser_json writer;
		CHECK(w.save_json(writer, ser::JsonSaveFlags::RawFallback));
		const auto& json = writer.str();

		// Find both Bug071DynVec "$raw":[...] payloads specifically (other archetype entities like ComponentDesc also emit
		// $raw).
		constexpr util::str_view rawKeyPrefix("\"Bug071DynVec\":{\"$raw\":[");
		uint32_t firstPos = json.find(rawKeyPrefix);
		CHECK(firstPos != BadIndex);
		uint32_t secondPos = firstPos != BadIndex ? json.find(rawKeyPrefix, firstPos + 1U) : BadIndex;
		CHECK(secondPos != BadIndex);

		auto decodeRaw = [&](uint32_t rawKeyPos) -> Bug071DynVec {
			Bug071DynVec out{};
			if (rawKeyPos == BadIndex)
				return out;
			const uint32_t arrStart = json.find('[', rawKeyPos);
			CHECK(arrStart != BadIndex);
			const uint32_t arrEnd = arrStart != BadIndex ? json.find(']', arrStart) : BadIndex;
			CHECK(arrEnd != BadIndex);
			if (arrStart == BadIndex || arrEnd == BadIndex)
				return out;
			ser::ser_buffer_binary raw;
			ser::ser_json r(json.data() + arrStart, arrEnd - arrStart + 1U);
			CHECK(ser::detail::parse_json_byte_array(r, raw));
			raw.seek(0);
			ser::load(raw, out);
			CHECK_FALSE(raw.failed());
			return out;
		};

		const auto v0 = decodeRaw(firstPos);
		const auto v1 = decodeRaw(secondPos);
		CHECK((v0.values.size() == 10U || v1.values.size() == 10U));
		CHECK((v0.values.size() == 1U || v1.values.size() == 1U));

		// Check exact byte lengths of the two "$raw" arrays: 4 + 40 = 44 bytes and 4 + 4 = 8 bytes.
		auto countBytes = [&](uint32_t rawKeyPos) -> uint32_t {
			if (rawKeyPos == BadIndex)
				return 0U;
			const uint32_t arrStart = json.find('[', rawKeyPos);
			const uint32_t arrEnd = arrStart != BadIndex ? json.find(']', arrStart) : BadIndex;
			if (arrStart == BadIndex || arrEnd == BadIndex)
				return 0U;
			ser::ser_buffer_binary raw;
			ser::ser_json r(json.data() + arrStart, arrEnd - arrStart + 1U);
			CHECK(ser::detail::parse_json_byte_array(r, raw));
			return raw.bytes();
		};
		const uint32_t len0 = countBytes(firstPos);
		const uint32_t len1 = countBytes(secondPos);
		CHECK(((len0 == 44U && len1 == 8U) || (len0 == 8U && len1 == 44U)));
	}

	SUBCASE("serializer::check and SoA func_save starting at row > 0 leave no trailing bytes") {
		ser::ser_buffer_binary buf;
		auto s = ser::make_serializer(buf);
		s.save((uint32_t)123U);
		CHECK(buf.tell() == 4U);
		CHECK(buf.bytes() == 4U);
#if GAIA_ASSERT_ENABLED
		Bug071DynVec big{};
		GAIA_FOR(8) big.values.push_back(i);
		s.check(big);
		CHECK(buf.tell() == 4U);
		CHECK(buf.bytes() == 4U);
#endif

		ecs::World w;
		const auto& soaItem = w.add<PositionSoA>();
		const auto e0 = w.add();
		const auto e1 = w.add();
		w.add<PositionSoA>(e0, {1.0f, 2.0f, 3.0f});
		w.add<PositionSoA>(e1, {4.0f, 5.0f, 6.0f});
		const auto& ec1 = w.fetch(e1);
		const auto compIdx = core::get_index(ec1.pChunk->ids_view(), soaItem.entity);
		CHECK(compIdx != BadIndex);
		if (compIdx != BadIndex) {
			const auto recs = ec1.pChunk->comp_rec_view();
			const auto& rec = recs[compIdx];

			ser::ser_buffer_binary row1Raw;
			auto row1Ser = ser::make_serializer(row1Raw);
			soaItem.save(row1Ser, rec.pData, ec1.row, ec1.row + 1U, ec1.pChunk->capacity());
			PositionSoA out{};
			row1Raw.seek(0);
			ser::load(row1Raw, out);
			CHECK_FALSE(row1Raw.failed());
			CHECK(out.x == doctest::Approx(4.0f));
			CHECK(out.y == doctest::Approx(5.0f));
			CHECK(out.z == doctest::Approx(6.0f));
		}
	}
}

TEST_CASE("Serialization - BUG-072 Char8 scalar and typed runtime field size bounds") {
	SUBCASE("1-byte Char8 scalar survives component_to_json and json_to_component") {
		struct CharFieldComp {
			char ch = '\0';
			uint32_t tag = 0;
		};
		ecs::World w;
		const ecs::RuntimeFieldInit fields[] = {
				{util::str_view("ch"), ecs::Char8, offsetof(CharFieldComp, ch), 0},
				{util::str_view("tag"), ecs::U32, offsetof(CharFieldComp, tag), 0}};
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Bug072_Scalar_Char8");
		desc.size = (uint32_t)sizeof(CharFieldComp);
		desc.alig = (uint32_t)alignof(CharFieldComp);
		desc.runtimeType.fields = fields;
		desc.runtimeType.fieldCount = 2;
		const auto& comp = w.add(desc);

		CharFieldComp in{'A', 7U};
		bool writeOk = false;
		const auto json = ecs::component_to_json(comp, &in, writeOk);
		CHECK(writeOk);
		CHECK(json.find("\"ch\":\"A\"") != BadIndex);

		CharFieldComp out{'Z', 0U};
		ser::ser_json reader(json.data(), json.size());
		bool readOk = false;
		CHECK(ecs::json_to_component(comp, &out, reader, readOk));
		CHECK(readOk);
		CHECK(out.ch == 'A');
		CHECK(out.tag == 7U);

		// Multi-character string warns and truncates to the first byte for 1-byte Char8.
		CharFieldComp truncOut{'\0', 0U};
		ser::ser_json truncReader("{\"ch\":\"BC\",\"tag\":1}");
		bool truncOk = true;
		CHECK(ecs::json_to_component(comp, &truncOut, truncReader, truncOk));
		CHECK_FALSE(truncOk);
		CHECK(truncOut.ch == 'B');
	}

	SUBCASE("write_runtime_field_json and read_runtime_field_json guard exact sizes") {
		const uint8_t oneByte[1]{0x2AU};
		auto checkShortWrite = [&](ser::serialization_type_id type, uint32_t size) {
			ser::ser_json writer;
			CHECK_FALSE(ser::detail::write_runtime_field_json(writer, oneByte, type, size));
			CHECK(writer.str() == "null");
		};
		checkShortWrite(ser::serialization_type_id::s16, 1U);
		checkShortWrite(ser::serialization_type_id::u32, 1U);
		checkShortWrite(ser::serialization_type_id::u64, 1U);
		checkShortWrite(ser::serialization_type_id::f32, 2U);
		checkShortWrite(ser::serialization_type_id::f64, 4U);
		checkShortWrite(ser::serialization_type_id::b, 0U);
		checkShortWrite(ser::serialization_type_id::c8, 0U);

		uint8_t smallBuf[1]{};
		bool ok = true;
		ser::ser_json rInt("123");
		CHECK_FALSE(ser::detail::read_runtime_field_json(rInt, smallBuf, ser::serialization_type_id::s32, 1U, ok));
		CHECK_FALSE(ok);

		ok = true;
		ser::ser_json rFloat("1.5");
		CHECK_FALSE(ser::detail::read_runtime_field_json(rFloat, smallBuf, ser::serialization_type_id::f64, 4U, ok));
		CHECK_FALSE(ok);

		ok = true;
		ser::ser_json rBool("true");
		CHECK_FALSE(ser::detail::read_runtime_field_json(rBool, smallBuf, ser::serialization_type_id::b, 0U, ok));
		CHECK_FALSE(ok);
	}
}

TEST_CASE("Serialization - BUG-073 empty DontFragment tags and non-exclusive sparse DontFragment pairs") {
	SUBCASE("runtime empty DontFragment tag serializes cleanly as true") {
		ecs::World w;
		ecs::ComponentDesc tagDesc{};
		tagDesc.name = util::str_view("Bug073_Empty_DF_Tag");
		tagDesc.size = 0;
		tagDesc.alig = 1;
		tagDesc.storageType = ecs::DataStorageType::Sparse;
		const auto& tagItem = w.add(tagDesc);
		w.add(tagItem.entity, ecs::DontFragment);

		const auto e = w.add();
		w.name(e, "tagged");
		w.add(e, tagItem.entity);

		const auto bareDfTag = w.add();
		w.name(bareDfTag, "Bug073_Bare_DF_Tag");
		w.add(bareDfTag, ecs::DontFragment);
		w.add(e, bareDfTag);

		ser::ser_json writer;
		CHECK(w.save_json(writer, ser::JsonSaveFlags::RawFallback));
		CHECK(writer.str().find("\"Bug073_Empty_DF_Tag\":true") != BadIndex);
		CHECK(writer.str().find("\"Bug073_Bare_DF_Tag\":true") != BadIndex);
	}

	SUBCASE("non-exclusive Sparse + DontFragment pair is emitted only once") {
		ecs::World w;
		const auto rel = w.add<PositionSparse>().entity;
		w.add(rel, ecs::DontFragment);
		const auto tgt = w.add();
		w.name(tgt, "Bug073Tgt");
		const auto owner = w.add();
		w.name(owner, "Bug073Owner");
		w.add<PositionSparse>(owner, ecs::Pair(rel, tgt), {1.0f, 2.0f, 3.0f});

		ser::ser_json writer;
		CHECK(w.save_json(writer, ser::JsonSaveFlags::RawFallback));
		const auto& json = writer.str();
		constexpr util::str_view needle("\"(PositionSparse,Bug073Tgt)\":");
		const auto first = json.find(needle);
		CHECK(first != BadIndex);
		if (first != BadIndex)
			CHECK(json.find(needle, first + 1U) == BadIndex);
	}
}

template <typename A, typename B>
struct Bug074TemplateRel {
	int value = 0;
};

TEST_CASE("Serialization - BUG-074 JSON key order, wildcards, and multi-arg template pairs") {
	SUBCASE("components appearing before entity preserves name and skips pair entities") {
		ecs::World w;
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("x"), ecs::F32, 0, 0}};
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Bug074_Pos1");
		desc.size = sizeof(float);
		desc.alig = alignof(float);
		desc.runtimeType.fields = fields;
		desc.runtimeType.fieldCount = 1;
		const auto& pos = w.add(desc);

		constexpr ser::json_str_view doc =
				"{"
				"\"format\":1,"
				"\"archetypes\":[{\"entities\":["
				"{\"components\":{\"Bug074_Pos1\":{\"x\":9.5}},\"entity\":{\"id\":1,\"gen\":0,\"pair\":false,"
				"\"name\":\"hero\"}},"
				"{\"components\":{\"Bug074_Pos1\":{\"x\":4.0}},\"entity\":{\"id\":2,\"gen\":0,\"pair\":true}}"
				"]}]"
				"}";
		ser::JsonDiagnostics diag;
		CHECK(w.load_json(doc, diag));
		CHECK_FALSE(diag.has_issues());

		const auto hero = w.get("hero");
		CHECK(hero != ecs::EntityBad);
		if (hero != ecs::EntityBad) {
			const auto raw = w.get_raw(hero, pos.entity);
			CHECK(raw.valid());
			if (raw.valid())
				CHECK(*(const float*)raw.data == doctest::Approx(9.5f));
		}
		CHECK(w.query().all(pos.entity).count() == 1U);
	}

	SUBCASE("wildcard pair keys diagnose UnknownComponent instead of asserting") {
		ecs::World w;
		const ecs::RuntimeFieldInit fields[] = {{util::str_view("x"), ecs::F32, 0, 0}};
		ecs::ComponentDesc desc{};
		desc.name = util::str_view("Bug074_Rel");
		desc.size = sizeof(float);
		desc.alig = alignof(float);
		desc.runtimeType.fields = fields;
		desc.runtimeType.fieldCount = 1;
		(void)w.add(desc);

		constexpr ser::json_str_view doc =
				"{"
				"\"format\":1,"
				"\"archetypes\":[{\"entities\":["
				"{\"entity\":{\"name\":\"e\"},\"components\":{\"*\":true,\"(Bug074_Rel,*)\":{\"x\":1.0},"
				"\"(*,Bug074_Rel)\":true,\"(*,*)\":true}}"
				"]}]"
				"}";
		ser::JsonDiagnostics diag;
		CHECK(w.load_json(doc, diag));
		CHECK(diag.hasWarnings);
		CHECK_FALSE(diag.hasErrors);
		CHECK(diag.items.size() == 4U);
		for (const auto& item: diag.items)
			CHECK(item.reason == ser::JsonDiagReason::UnknownComponent);
	}

	SUBCASE("multi-argument template pair relation round-trips through save_json and load_json") {
		ecs::World src;
		const auto& rel = src.add<Bug074TemplateRel<int, float>>();
		const auto tgt = src.add();
		src.name(tgt, "TgtEntity");
		const auto owner = src.add();
		src.name(owner, "PairOwner");
		src.add<Bug074TemplateRel<int, float>>(owner, ecs::Pair(rel.entity, tgt), {77});

		// Verify name_to_entity ignores commas inside <...> in both relation and target positions.
		const auto relSym = src.symbol(rel.entity);
		util::str pairExpr("(");
		pairExpr.append(relSym.data(), relSym.size());
		pairExpr.append(",TgtEntity)");
		CHECK(src.name_to_entity(pairExpr) == ecs::Pair(rel.entity, tgt));

		ser::ser_json saved;
		CHECK(src.save_json(saved, ser::JsonSaveFlags::RawFallback));

		ecs::World dst;
		const auto& dstRel = dst.add<Bug074TemplateRel<int, float>>();
		const auto dstTgt = dst.add();
		dst.name(dstTgt, "TgtEntity");
		ser::JsonDiagnostics diag;
		CHECK(dst.load_json(saved.str(), diag));
		CHECK_FALSE(diag.has_issues());
		const auto dstOwner = dst.get("PairOwner");
		CHECK(dstOwner != ecs::EntityBad);
		if (dstOwner != ecs::EntityBad) {
			CHECK(dst.has(dstOwner, ecs::Pair(dstRel.entity, dstTgt)));
			if (dst.has(dstOwner, ecs::Pair(dstRel.entity, dstTgt)))
				CHECK(dst.get<Bug074TemplateRel<int, float>>(dstOwner, ecs::Pair(dstRel.entity, dstTgt)).value == 77);
		}
	}
}

struct Bug075InlineItem {
	float x = 0.0f;
	uint32_t id = 0;
};

struct Bug075InlineContainer {
	Bug075InlineItem items[2]{};
};

struct Bug075NamedCharContainer {
	char label[12]{};
	uint32_t tag = 0;
};

TEST_CASE("Serialization - BUG-075 pointers, ComponentCursor adapters, vector and opaque readers") {
	SUBCASE("patch_comp_json and component_to_json_at traverse inline struct array and named Array<Char8, N>") {
		ecs::World w;
		const ecs::RuntimeFieldInit itemFields[] = {
				{util::str_view("x"), ecs::F32, offsetof(Bug075InlineItem, x), 0},
				{util::str_view("id"), ecs::U32, offsetof(Bug075InlineItem, id), 0}};
		ecs::ComponentDesc itemDesc{};
		itemDesc.name = util::str_view("Bug075_InlineItem");
		itemDesc.size = (uint32_t)sizeof(Bug075InlineItem);
		itemDesc.alig = (uint32_t)alignof(Bug075InlineItem);
		itemDesc.runtimeType.fields = itemFields;
		itemDesc.runtimeType.fieldCount = 2;
		const auto& itemType = w.add(itemDesc);

		const ecs::RuntimeFieldInit containerFields[] = {{util::str_view("items"), itemType.entity, 0, 2}};
		ecs::ComponentDesc containerDesc{};
		containerDesc.name = util::str_view("Bug075_InlineContainer");
		containerDesc.size = (uint32_t)sizeof(Bug075InlineContainer);
		containerDesc.alig = (uint32_t)alignof(Bug075InlineContainer);
		containerDesc.runtimeType.fields = containerFields;
		containerDesc.runtimeType.fieldCount = 1;
		const auto& containerType = w.add(containerDesc);

		const auto e = w.add();
		Bug075InlineContainer init{{{1.0f, 10U}, {2.0f, 20U}}};
		CHECK(w.add_raw(e, containerType.entity, &init, sizeof(init)));

		ser::JsonDiagnostics diag;
		CHECK(w.patch_comp_json(e, containerType.entity, "/items/0/x", "42.5", diag));
		CHECK_FALSE(diag.has_issues());

		const auto gotView = w.get_raw(e, containerType.entity);
		CHECK(gotView.valid());
		if (gotView.valid()) {
			const auto& got = *(const Bug075InlineContainer*)gotView.data;
			CHECK(got.items[0].x == doctest::Approx(42.5f));
			CHECK(got.items[1].x == doctest::Approx(2.0f));

			ser::ser_json readOut;
			CHECK(ecs::component_to_json_at(containerType, &got, "/items/0/x", readOut, diag));
			CHECK(readOut.str() == "42.5");
		}

		// Named Array<Char8, N> struct field
		ecs::ComponentDesc charArrDesc{};
		charArrDesc.name = util::str_view("Bug075_Char12");
		charArrDesc.size = 12;
		charArrDesc.alig = 1;
		charArrDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
		charArrDesc.runtimeType.elementType = ecs::Char8;
		charArrDesc.runtimeType.elementCount = 12;
		charArrDesc.runtimeType.jsonEncoding = ecs::RuntimeJsonEncoding::Utf8String;
		const auto& charArrType = w.add(charArrDesc);

		const ecs::RuntimeFieldInit namedFields[] = {
				{util::str_view("label"), charArrType.entity, offsetof(Bug075NamedCharContainer, label), 0},
				{util::str_view("tag"), ecs::U32, offsetof(Bug075NamedCharContainer, tag), 0}};
		ecs::ComponentDesc namedDesc{};
		namedDesc.name = util::str_view("Bug075_NamedCharContainer");
		namedDesc.size = (uint32_t)sizeof(Bug075NamedCharContainer);
		namedDesc.alig = (uint32_t)alignof(Bug075NamedCharContainer);
		namedDesc.runtimeType.fields = namedFields;
		namedDesc.runtimeType.fieldCount = 2;
		const auto& namedType = w.add(namedDesc);

		const auto e2 = w.add();
		Bug075NamedCharContainer c2{"init", 9U};
		CHECK(w.add_raw(e2, namedType.entity, &c2, sizeof(c2)));

		diag.clear();
		CHECK(w.patch_comp_json(e2, namedType.entity, "/label", "\"patched\"", diag));
		CHECK_FALSE(diag.has_issues());
		const auto got2View = w.get_raw(e2, namedType.entity);
		CHECK(got2View.valid());
		if (got2View.valid()) {
			const auto& got2 = *(const Bug075NamedCharContainer*)got2View.data;
			CHECK(strcmp(got2.label, "patched") == 0);

			ser::ser_json labelOut;
			CHECK(ecs::component_to_json_at(namedType, &got2, "/label", labelOut, diag));
			CHECK(labelOut.str() == "\"patched\"");
		}
	}

	SUBCASE("ComponentCursor field_opaque depth, adapter preservation, and Opaque sequences") {
		ecs::World w;
		struct OpaquePair {
			float a = 0.0f;
			float b = 0.0f;
		};
		struct OpaqueProj {
			uint32_t projectCalls = 0;
			uint32_t commitCalls = 0;
			OpaquePair staging{};
		} state{};

		const ecs::RuntimeFieldInit pairFields[] = {
				{util::str_view("a"), ecs::F32, offsetof(OpaquePair, a), 0},
				{util::str_view("b"), ecs::F32, offsetof(OpaquePair, b), 0}};
		ecs::ComponentDesc semDesc{};
		semDesc.name = util::str_view("Bug075_OpaqueSem");
		semDesc.size = (uint32_t)sizeof(OpaquePair);
		semDesc.alig = (uint32_t)alignof(OpaquePair);
		semDesc.runtimeType.fields = pairFields;
		semDesc.runtimeType.fieldCount = 2;
		const auto& semType = w.add(semDesc);

		ecs::RuntimeOpaqueAdapter opaqueAdapter{};
		opaqueAdapter.ctx = &state;
		opaqueAdapter.project = [](void* ctx, const ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& out) {
			auto& st = *(OpaqueProj*)ctx;
			++st.projectCalls;
			st.staging = *(const OpaquePair*)scope.data;
			out.type = ecs::EntityBad;
			out.data = &st.staging;
			out.mutData = scope.mutData != nullptr ? &st.staging : nullptr;
			out.size = (uint32_t)sizeof(OpaquePair);
			return true;
		};
		opaqueAdapter.commit = [](void* ctx, ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& val) {
			auto& st = *(OpaqueProj*)ctx;
			++st.commitCalls;
			*(OpaquePair*)scope.mutData = *(const OpaquePair*)val.data;
			return true;
		};

		ecs::ComponentDesc opqDesc{};
		opqDesc.name = util::str_view("Bug075_OpaqueWrap");
		opqDesc.size = (uint32_t)sizeof(OpaquePair);
		opqDesc.alig = (uint32_t)alignof(OpaquePair);
		opqDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		opqDesc.runtimeType.opaqueAsType = semType.entity;
		opqDesc.runtimeType.opaqueAdapter = &opaqueAdapter;
		const auto& opqType = w.add(opqDesc);

		// Vector of OpaquePair wrapped inside named Array<OpaquePair, 1> AND Vector to test nested adapters
		struct VecStore {
			OpaquePair data[2]{{1.0f, 2.0f}, {3.0f, 4.0f}};
			uint32_t commitElemCalls = 0;
		} vecState{};

		ecs::RuntimeSequenceAdapter seqAdapter{};
		seqAdapter.ctx = &vecState;
		seqAdapter.count = [](void*, const ecs::RuntimeSequenceScope&, uint32_t& outCount) {
			outCount = 2;
			return true;
		};
		seqAdapter.element = [](void* ctx, const ecs::RuntimeSequenceScope&, uint32_t index,
														ecs::RuntimeSequenceElement& out) {
			auto& st = *(VecStore*)ctx;
			if (index >= 2)
				return false;
			out.data = &st.data[index];
			out.mutData = &st.data[index];
			out.size = (uint32_t)sizeof(OpaquePair);
			return true;
		};
		seqAdapter.commitElement = [](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement&) {
			auto& st = *(VecStore*)ctx;
			++st.commitElemCalls;
			return true;
		};

		ecs::ComponentDesc vecDesc{};
		vecDesc.name = util::str_view("Bug075_OpaqueVec");
		vecDesc.size = (uint32_t)sizeof(uint8_t);
		vecDesc.alig = 1;
		vecDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		vecDesc.runtimeType.elementType = opqType.entity;
		vecDesc.runtimeType.sequenceAdapter = &seqAdapter;
		const auto& vecType = w.add(vecDesc);

		const auto e = w.add();
		OpaquePair rootVal{5.0f, 6.0f};
		w.add_raw(e, opqType.entity, &rootVal, sizeof(rootVal));

		// Verify field_opaque pushes exactly ONE frame (parent() once returns to root).
		auto cur = w.cursor_mut(e, opqType.entity);
		CHECK(cur.depth() == 0U);
		CHECK(cur.field(util::str_view("a")));
		CHECK(cur.depth() == 1U);
		CHECK(cur.f32(99.0f));
		CHECK(cur.parent());
		CHECK(cur.depth() == 0U);
		CHECK_FALSE(cur.parent());
		const auto rawRoot = w.get_raw(e, opqType.entity);
		CHECK(((const OpaquePair*)rawRoot.data)->a == doctest::Approx(99.0f));

		// Vector -> elem(1) [Opaque] -> field("b") commits opaque THEN sequence element, depth 0 -> 1 -> 2.
		const auto eVec = w.add();
		uint8_t dummy = 0;
		w.add_raw(eVec, vecType.entity, &dummy, sizeof(dummy));
		auto vecCur = w.cursor_mut(eVec, vecType.entity);
		CHECK(vecCur.elem(1U));
		CHECK(vecCur.depth() == 1U);
		CHECK(vecCur.field(util::str_view("b")));
		CHECK(vecCur.depth() == 2U);
		CHECK(vecCur.f32(77.0f));
		CHECK(vecState.commitElemCalls == 1U);
		CHECK(vecState.data[1].b == doctest::Approx(77.0f));
		CHECK(vecCur.parent());
		CHECK(vecCur.parent());
		CHECK_FALSE(vecCur.parent());

		// Named Array<float, 2> inside Vector preserves sequenceAdapter across elem()!
		ecs::ComponentDesc arr2Desc{};
		arr2Desc.name = util::str_view("Bug075_Arr2");
		arr2Desc.size = (uint32_t)sizeof(float) * 2U;
		arr2Desc.alig = (uint32_t)alignof(float);
		arr2Desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Array;
		arr2Desc.runtimeType.elementType = ecs::F32;
		arr2Desc.runtimeType.elementCount = 2U;
		const auto& arr2Type = w.add(arr2Desc);

		vecState.commitElemCalls = 0;
		ecs::RuntimeSequenceAdapter arrVecAdapter{};
		arrVecAdapter.ctx = &vecState;
		arrVecAdapter.count = [](void*, const ecs::RuntimeSequenceScope&, uint32_t& outCount) {
			outCount = 1;
			return true;
		};
		arrVecAdapter.element = [](void* ctx, const ecs::RuntimeSequenceScope&, uint32_t index,
															 ecs::RuntimeSequenceElement& out) {
			auto& st = *(VecStore*)ctx;
			if (index != 0)
				return false;
			out.data = &st.data[0];
			out.mutData = &st.data[0];
			out.size = (uint32_t)sizeof(float) * 2U;
			return true;
		};
		arrVecAdapter.commitElement = [](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement&) {
			++((VecStore*)ctx)->commitElemCalls;
			return true;
		};
		ecs::ComponentDesc arrVecDesc{};
		arrVecDesc.name = util::str_view("Bug075_ArrVec");
		arrVecDesc.size = 1;
		arrVecDesc.alig = 1;
		arrVecDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		arrVecDesc.runtimeType.elementType = arr2Type.entity;
		arrVecDesc.runtimeType.sequenceAdapter = &arrVecAdapter;
		const auto& arrVecType = w.add(arrVecDesc);

		const auto eArrVec = w.add();
		w.add_raw(eArrVec, arrVecType.entity, &dummy, sizeof(dummy));
		auto avCur = w.cursor_mut(eArrVec, arrVecType.entity);
		CHECK(avCur.elem(0));
		CHECK(avCur.elem(1));
		CHECK(avCur.f32(55.0f));
		CHECK(vecState.commitElemCalls == 1U);
		CHECK(vecState.data[0].b == doctest::Approx(55.0f));

		// Opaque projecting directly to Array supports element_type(), count(), and elem().
		ecs::ComponentDesc opqArrDesc{};
		opqArrDesc.name = util::str_view("Bug075_OpaqueToArray");
		opqArrDesc.size = (uint32_t)sizeof(OpaquePair);
		opqArrDesc.alig = (uint32_t)alignof(OpaquePair);
		opqArrDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		opqArrDesc.runtimeType.opaqueAsType = arr2Type.entity;
		opqArrDesc.runtimeType.opaqueAdapter = &opaqueAdapter;
		const auto& opqArrType = w.add(opqArrDesc);

		const auto eOpqArr = w.add();
		OpaquePair initArr{10.0f, 20.0f};
		w.add_raw(eOpqArr, opqArrType.entity, &initArr, sizeof(initArr));
		auto oaCur = w.cursor_mut(eOpqArr, opqArrType.entity);
		CHECK(oaCur.element_type() == ecs::F32);
		const auto oaCnt = oaCur.count();
		CHECK(oaCnt.ok());
		CHECK(oaCnt.value == 2U);
		CHECK(oaCur.elem(1U));
		CHECK(oaCur.f32(88.0f));
		const auto rawOpqArr = w.get_raw(eOpqArr, opqArrType.entity);
		CHECK(((const OpaquePair*)rawOpqArr.data)->b == doctest::Approx(88.0f));

		// Opaque projecting directly to Vector supports element_type(), count(), elem(), write, and resize().
		struct OpaqueVecWrap {
			float vals[2]{1.0f, 2.0f};
			uint32_t len = 2U;
		};
		struct OpaqueVecState {
			OpaqueVecWrap projected{};
			uint32_t commitCalls = 0U;
		} ovState{};
		ecs::RuntimeSequenceAdapter ovSeqAdapter{};
		ovSeqAdapter.ctx = &ovState;
		ovSeqAdapter.count = [](void*, const ecs::RuntimeSequenceScope& scope, uint32_t& outCount) {
			outCount = ((const OpaqueVecWrap*)scope.data)->len;
			return true;
		};
		ovSeqAdapter.element = [](void*, const ecs::RuntimeSequenceScope& scope, uint32_t index,
															ecs::RuntimeSequenceElement& out) {
			auto* pWrap = (OpaqueVecWrap*)scope.mutData;
			const auto* cpWrap = (const OpaqueVecWrap*)scope.data;
			if (cpWrap == nullptr || index >= cpWrap->len)
				return false;
			out.data = &cpWrap->vals[index];
			out.mutData = pWrap != nullptr ? &pWrap->vals[index] : nullptr;
			out.size = sizeof(float);
			return true;
		};
		ovSeqAdapter.resize = [](void*, ecs::RuntimeSequenceScope& scope, uint32_t newCount) {
			if (scope.mutData == nullptr || newCount > 2U)
				return false;
			((OpaqueVecWrap*)scope.mutData)->len = newCount;
			return true;
		};
		ecs::ComponentDesc ovSeqDesc{};
		ovSeqDesc.name = util::str_view("Bug075_OpaqueVecInner");
		ovSeqDesc.size = (uint32_t)sizeof(OpaqueVecWrap);
		ovSeqDesc.alig = (uint32_t)alignof(OpaqueVecWrap);
		ovSeqDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		ovSeqDesc.runtimeType.elementType = ecs::F32;
		ovSeqDesc.runtimeType.sequenceAdapter = &ovSeqAdapter;
		const auto& ovSeqType = w.add(ovSeqDesc);

		ecs::RuntimeOpaqueAdapter ovOpqAdapter{};
		ovOpqAdapter.ctx = &ovState;
		ovOpqAdapter.project = [](void* ctx, const ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& out) {
			auto& st = *(OpaqueVecState*)ctx;
			st.projected = *(const OpaqueVecWrap*)scope.data;
			out.data = &st.projected;
			out.mutData = scope.mutData != nullptr ? &st.projected : nullptr;
			out.size = (uint32_t)sizeof(OpaqueVecWrap);
			return true;
		};
		ovOpqAdapter.commit = [](void* ctx, ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& val) {
			++((OpaqueVecState*)ctx)->commitCalls;
			*(OpaqueVecWrap*)scope.mutData = *(const OpaqueVecWrap*)val.data;
			return true;
		};
		ecs::ComponentDesc ovOpqDesc{};
		ovOpqDesc.name = util::str_view("Bug075_OpaqueToVector");
		ovOpqDesc.size = (uint32_t)sizeof(OpaqueVecWrap);
		ovOpqDesc.alig = (uint32_t)alignof(OpaqueVecWrap);
		ovOpqDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		ovOpqDesc.runtimeType.opaqueAsType = ovSeqType.entity;
		ovOpqDesc.runtimeType.opaqueAdapter = &ovOpqAdapter;
		const auto& ovOpqType = w.add(ovOpqDesc);

		const auto eOv = w.add();
		OpaqueVecWrap initOv{};
		w.add_raw(eOv, ovOpqType.entity, &initOv, sizeof(initOv));
		auto ovCur = w.cursor_mut(eOv, ovOpqType.entity);
		CHECK(ovCur.element_type() == ecs::F32);
		CHECK(ovCur.count().value == 2U);
		CHECK(ovCur.elem(0U));
		CHECK(ovCur.f32(33.0f));
		CHECK(ovState.commitCalls == 1U);
		CHECK(ovCur.parent());
		CHECK(ovCur.resize(1U).ok());
		CHECK(ovState.commitCalls == 2U);
		const auto rawOv = w.get_raw(eOv, ovOpqType.entity);
		CHECK(((const OpaqueVecWrap*)rawOv.data)->vals[0] == doctest::Approx(33.0f));
		CHECK(((const OpaqueVecWrap*)rawOv.data)->len == 1U);
	}

	SUBCASE("ComponentCursor commits full nested adapter chain in inner-to-outer order with projected scopes") {
		ecs::World w;

		struct InnerStruct {
			float x = 0.0f;
			float y = 0.0f;
		};
		struct OuterVecRaw {
			InnerStruct items[2]{{1.0f, 2.0f}, {3.0f, 4.0f}};
			uint32_t len = 2U;
		};
		struct ChainState {
			OuterVecRaw outerStaging{};
			InnerStruct innerStaging{};
			ecs::Entity midVecType = ecs::EntityBad;
			cnt::darray<uint32_t> order;
			bool midSeqSawProjectedScope = false;
		} st{};

		const ecs::RuntimeFieldInit innerFields[] = {
				{util::str_view("x"), ecs::F32, offsetof(InnerStruct, x), 0},
				{util::str_view("y"), ecs::F32, offsetof(InnerStruct, y), 0}};
		ecs::ComponentDesc innerSemDesc{};
		innerSemDesc.name = util::str_view("Chain_InnerSem");
		innerSemDesc.size = (uint32_t)sizeof(InnerStruct);
		innerSemDesc.alig = (uint32_t)alignof(InnerStruct);
		innerSemDesc.runtimeType.fields = innerFields;
		innerSemDesc.runtimeType.fieldCount = 2;
		const auto& innerSemType = w.add(innerSemDesc);

		ecs::RuntimeOpaqueAdapter innerOpqAdapter{};
		innerOpqAdapter.ctx = &st;
		innerOpqAdapter.project = [](void* ctx, const ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& out) {
			auto& s = *(ChainState*)ctx;
			s.innerStaging = *(const InnerStruct*)scope.data;
			out.data = &s.innerStaging;
			out.mutData = scope.mutData != nullptr ? &s.innerStaging : nullptr;
			out.size = (uint32_t)sizeof(InnerStruct);
			return true;
		};
		innerOpqAdapter.commit = [](void* ctx, ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& val) {
			auto& s = *(ChainState*)ctx;
			s.order.push_back(1U);
			*(InnerStruct*)scope.mutData = *(const InnerStruct*)val.data;
			return true;
		};

		ecs::ComponentDesc innerOpqDesc{};
		innerOpqDesc.name = util::str_view("Chain_InnerOpq");
		innerOpqDesc.size = (uint32_t)sizeof(InnerStruct);
		innerOpqDesc.alig = (uint32_t)alignof(InnerStruct);
		innerOpqDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		innerOpqDesc.runtimeType.opaqueAsType = innerSemType.entity;
		innerOpqDesc.runtimeType.opaqueAdapter = &innerOpqAdapter;
		const auto& innerOpqType = w.add(innerOpqDesc);

		ecs::RuntimeSequenceAdapter midSeqAdapter{};
		midSeqAdapter.ctx = &st;
		midSeqAdapter.count = [](void*, const ecs::RuntimeSequenceScope& scope, uint32_t& outCount) {
			outCount = ((const OuterVecRaw*)scope.data)->len;
			return true;
		};
		midSeqAdapter.element = [](void*, const ecs::RuntimeSequenceScope& scope, uint32_t index,
															 ecs::RuntimeSequenceElement& out) {
			const auto* pC = (const OuterVecRaw*)scope.data;
			auto* pM = (OuterVecRaw*)scope.mutData;
			if (pC == nullptr || index >= pC->len)
				return false;
			out.data = &pC->items[index];
			out.mutData = pM != nullptr ? &pM->items[index] : nullptr;
			out.size = (uint32_t)sizeof(InnerStruct);
			return true;
		};
		midSeqAdapter.commitElement = [](void* ctx, ecs::RuntimeSequenceScope& scope, ecs::RuntimeSequenceElement&) {
			auto& s = *(ChainState*)ctx;
			s.order.push_back(2U);
			s.midSeqSawProjectedScope = (scope.type == s.midVecType && scope.data == &s.outerStaging);
			return true;
		};

		ecs::ComponentDesc midVecDesc{};
		midVecDesc.name = util::str_view("Chain_MidVec");
		midVecDesc.size = (uint32_t)sizeof(OuterVecRaw);
		midVecDesc.alig = (uint32_t)alignof(OuterVecRaw);
		midVecDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		midVecDesc.runtimeType.elementType = innerOpqType.entity;
		midVecDesc.runtimeType.sequenceAdapter = &midSeqAdapter;
		const auto& midVecType = w.add(midVecDesc);
		st.midVecType = midVecType.entity;

		ecs::RuntimeOpaqueAdapter outerOpqAdapter{};
		outerOpqAdapter.ctx = &st;
		outerOpqAdapter.project = [](void* ctx, const ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& out) {
			auto& s = *(ChainState*)ctx;
			s.outerStaging = *(const OuterVecRaw*)scope.data;
			out.data = &s.outerStaging;
			out.mutData = scope.mutData != nullptr ? &s.outerStaging : nullptr;
			out.size = (uint32_t)sizeof(OuterVecRaw);
			return true;
		};
		outerOpqAdapter.commit = [](void* ctx, ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& val) {
			auto& s = *(ChainState*)ctx;
			s.order.push_back(3U);
			*(OuterVecRaw*)scope.mutData = *(const OuterVecRaw*)val.data;
			return true;
		};

		ecs::ComponentDesc outerOpqDesc{};
		outerOpqDesc.name = util::str_view("Chain_OuterOpq");
		outerOpqDesc.size = (uint32_t)sizeof(OuterVecRaw);
		outerOpqDesc.alig = (uint32_t)alignof(OuterVecRaw);
		outerOpqDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		outerOpqDesc.runtimeType.opaqueAsType = midVecType.entity;
		outerOpqDesc.runtimeType.opaqueAdapter = &outerOpqAdapter;
		const auto& outerOpqType = w.add(outerOpqDesc);

		const auto e = w.add();
		OuterVecRaw init{};
		w.add_raw(e, outerOpqType.entity, &init, sizeof(init));

		auto cur = w.cursor_mut(e, outerOpqType.entity);
		CHECK(cur.elem(1U));
		CHECK(cur.depth() == 1U);
		CHECK(cur.field(util::str_view("x")));
		CHECK(cur.depth() == 2U);
		CHECK(cur.f32(123.0f).ok());

		CHECK(st.midSeqSawProjectedScope);
		CHECK(st.order.size() == 3U);
		if (st.order.size() == 3U) {
			CHECK(st.order[0] == 1U);
			CHECK(st.order[1] == 2U);
			CHECK(st.order[2] == 3U);
		}

		const auto rawAfter = w.get_raw(e, outerOpqType.entity);
		CHECK(((const OuterVecRaw*)rawAfter.data)->items[1].x == doctest::Approx(123.0f));
		CHECK(((const OuterVecRaw*)rawAfter.data)->items[1].y == doctest::Approx(4.0f));

		// Also verify nested Vector -> Vector commits inner then outer sequence adapter
		struct NestedVecState {
			float grid[2][2]{{1.0f, 2.0f}, {3.0f, 4.0f}};
			cnt::darray<uint32_t> order;
		} nv{};

		ecs::RuntimeSequenceAdapter innerVecAdp{};
		innerVecAdp.ctx = &nv;
		innerVecAdp.count = [](void*, const ecs::RuntimeSequenceScope&, uint32_t& outCount) {
			outCount = 2U;
			return true;
		};
		innerVecAdp.element = [](void*, const ecs::RuntimeSequenceScope& scope, uint32_t index,
														 ecs::RuntimeSequenceElement& out) {
			if (index >= 2U)
				return false;
			const auto* pRowC = (const float*)scope.data;
			auto* pRowM = (float*)scope.mutData;
			out.data = &pRowC[index];
			out.mutData = pRowM != nullptr ? &pRowM[index] : nullptr;
			out.size = sizeof(float);
			return true;
		};
		innerVecAdp.commitElement = [](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement&) {
			((NestedVecState*)ctx)->order.push_back(10U);
			return true;
		};

		ecs::ComponentDesc innerVecDesc{};
		innerVecDesc.name = util::str_view("Chain_InnerVec");
		innerVecDesc.size = sizeof(float) * 2U;
		innerVecDesc.alig = alignof(float);
		innerVecDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		innerVecDesc.runtimeType.elementType = ecs::F32;
		innerVecDesc.runtimeType.sequenceAdapter = &innerVecAdp;
		const auto& innerVecType = w.add(innerVecDesc);

		ecs::RuntimeSequenceAdapter outerVecAdp{};
		outerVecAdp.ctx = &nv;
		outerVecAdp.count = [](void*, const ecs::RuntimeSequenceScope&, uint32_t& outCount) {
			outCount = 2U;
			return true;
		};
		outerVecAdp.element = [](void* ctx, const ecs::RuntimeSequenceScope&, uint32_t index,
														 ecs::RuntimeSequenceElement& out) {
			auto& s = *(NestedVecState*)ctx;
			if (index >= 2U)
				return false;
			out.data = s.grid[index];
			out.mutData = s.grid[index];
			out.size = sizeof(float) * 2U;
			return true;
		};
		outerVecAdp.commitElement = [](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement&) {
			((NestedVecState*)ctx)->order.push_back(20U);
			return true;
		};

		ecs::ComponentDesc outerVecDesc{};
		outerVecDesc.name = util::str_view("Chain_OuterVec");
		outerVecDesc.size = 1U;
		outerVecDesc.alig = 1U;
		outerVecDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		outerVecDesc.runtimeType.elementType = innerVecType.entity;
		outerVecDesc.runtimeType.sequenceAdapter = &outerVecAdp;
		const auto& outerVecType = w.add(outerVecDesc);

		const auto eVec = w.add();
		uint8_t dummy = 0;
		w.add_raw(eVec, outerVecType.entity, &dummy, sizeof(dummy));
		auto vCur = w.cursor_mut(eVec, outerVecType.entity);
		CHECK(vCur.elem(1U));
		CHECK(vCur.elem(0U));
		CHECK(vCur.f32(88.0f).ok());
		CHECK(nv.order.size() == 2U);
		if (nv.order.size() == 2U) {
			CHECK(nv.order[0] == 10U);
			CHECK(nv.order[1] == 20U);
		}
		CHECK(nv.grid[1][0] == doctest::Approx(88.0f));

		// Copy a mid-traversal cursor and branch both copies independently
		auto vRoot = w.cursor_mut(eVec, outerVecType.entity);
		CHECK(vRoot.elem(0U));
		auto vBranchA = vRoot;
		auto vBranchB = vRoot;
		CHECK(vBranchA.elem(0U));
		CHECK(vBranchB.elem(1U));
		CHECK(vBranchA.f32(11.0f).ok());
		CHECK(vBranchB.f32(22.0f).ok());
		CHECK(nv.grid[0][0] == doctest::Approx(11.0f));
		CHECK(nv.grid[0][1] == doctest::Approx(22.0f));

		// Leaving an adapted field via parent() must clear its mask bit so sibling writes do not re-commit it
		struct SiblingParentPod {
			InnerStruct opq{};
			float plain = 0.0f;
		};
		const ecs::RuntimeFieldInit sibFields[] = {
				{util::str_view("opq"), innerOpqType.entity, offsetof(SiblingParentPod, opq), 0},
				{util::str_view("plain"), ecs::F32, offsetof(SiblingParentPod, plain), 0}};
		ecs::ComponentDesc sibDesc{};
		sibDesc.name = util::str_view("Chain_SiblingParentPod");
		sibDesc.size = (uint32_t)sizeof(SiblingParentPod);
		sibDesc.alig = (uint32_t)alignof(SiblingParentPod);
		sibDesc.runtimeType.fields = sibFields;
		sibDesc.runtimeType.fieldCount = 2;
		const auto& sibType = w.add(sibDesc);

		const auto eSib = w.add();
		SiblingParentPod sibInit{{5.0f, 6.0f}, 7.0f};
		w.add_raw(eSib, sibType.entity, &sibInit, sizeof(sibInit));
		st.order.clear();
		auto sibCur = w.cursor_mut(eSib, sibType.entity);
		CHECK(sibCur.field(util::str_view("opq")));
		CHECK(sibCur.field(util::str_view("x")));
		CHECK(sibCur.f32(15.0f).ok());
		CHECK(st.order.size() == 1U);
		CHECK(sibCur.parent());
		CHECK(sibCur.parent());
		CHECK(sibCur.depth() == 0U);
		CHECK(sibCur.field(util::str_view("plain")));
		CHECK(sibCur.f32(25.0f).ok());
		CHECK(st.order.size() == 1U);
		const auto sibAfter = w.get_raw(eSib, sibType.entity);
		CHECK(((const SiblingParentPod*)sibAfter.data)->opq.x == doctest::Approx(15.0f));
		CHECK(((const SiblingParentPod*)sibAfter.data)->plain == doctest::Approx(25.0f));

		// Recursive sequence descent reaches MaxDepth - 1 (31) and rejects depth 32 cleanly
		struct DeepState {
			float leaf = 1.0f;
			uint32_t commits = 0;
			ecs::Entity selfType = ecs::EntityBad;
		} deep{};
		ecs::RuntimeSequenceAdapter deepAdp{};
		deepAdp.ctx = &deep;
		deepAdp.count = [](void*, const ecs::RuntimeSequenceScope&, uint32_t& outCount) {
			outCount = 1U;
			return true;
		};
		deepAdp.element = [](void* ctx, const ecs::RuntimeSequenceScope&, uint32_t index,
												 ecs::RuntimeSequenceElement& out) {
			auto& d = *(DeepState*)ctx;
			if (index != 0U)
				return false;
			out.type = d.selfType;
			out.data = &d.leaf;
			out.mutData = &d.leaf;
			out.size = sizeof(float);
			return true;
		};
		deepAdp.commitElement = [](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement&) {
			++((DeepState*)ctx)->commits;
			return true;
		};
		ecs::ComponentDesc deepDesc{};
		deepDesc.name = util::str_view("Chain_DeepRecVec");
		deepDesc.size = sizeof(float);
		deepDesc.alig = alignof(float);
		deepDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		deepDesc.runtimeType.elementType = ecs::F32;
		deepDesc.runtimeType.sequenceAdapter = &deepAdp;
		const auto& deepType = w.add(deepDesc);
		deep.selfType = deepType.entity;

		const auto eDeep = w.add();
		float deepVal = 3.0f;
		w.add_raw(eDeep, deepType.entity, &deepVal, sizeof(deepVal));
		auto deepCur = w.cursor_mut(eDeep, deepType.entity);
		GAIA_FOR(ecs::ComponentCursor::MaxDepth - 1U) {
			CHECK(deepCur.elem(0U));
		}
		CHECK(deepCur.depth() == ecs::ComponentCursor::MaxDepth - 1U);
		CHECK_FALSE(deepCur.elem(0U));
		CHECK(deepCur.depth() == ecs::ComponentCursor::MaxDepth - 1U);
		float newDeepVal = 9.5f;
		CHECK(deepCur.set_raw(&newDeepVal, sizeof(newDeepVal)).ok());
		CHECK(deep.leaf == doctest::Approx(9.5f));
		CHECK(deep.commits == ecs::ComponentCursor::MaxDepth - 1U);
	}

	SUBCASE(
			"read_runtime_json_vector commits elements, consumes tail on error, and read_runtime_json_opaque isolates ok") {
		ecs::World w;
		struct VecHarness {
			uint32_t items[3]{0U, 0U, 0U};
			uint32_t count = 0;
			uint32_t commitElemCalls = 0;
			bool failSecondElement = false;
		} vecH{};

		ecs::RuntimeSequenceAdapter vecAdapter{};
		vecAdapter.ctx = &vecH;
		vecAdapter.count = [](void* ctx, const ecs::RuntimeSequenceScope&, uint32_t& outCount) {
			outCount = ((VecHarness*)ctx)->count;
			return true;
		};
		vecAdapter.resize = [](void* ctx, ecs::RuntimeSequenceScope&, uint32_t newCount) {
			auto& h = *(VecHarness*)ctx;
			if (newCount > 3U)
				return false;
			h.count = newCount;
			return true;
		};
		vecAdapter.element = [](void* ctx, const ecs::RuntimeSequenceScope&, uint32_t index,
														ecs::RuntimeSequenceElement& out) {
			auto& h = *(VecHarness*)ctx;
			if (h.failSecondElement && index == 1U)
				return false;
			if (index >= h.count)
				return false;
			out.data = &h.items[index];
			out.mutData = &h.items[index];
			out.size = sizeof(uint32_t);
			return true;
		};
		vecAdapter.commitElement = [](void* ctx, ecs::RuntimeSequenceScope&, ecs::RuntimeSequenceElement&) {
			++((VecHarness*)ctx)->commitElemCalls;
			return true;
		};

		ecs::ComponentDesc vecDesc{};
		vecDesc.name = util::str_view("Bug075_U32Vec");
		vecDesc.size = sizeof(uint8_t);
		vecDesc.alig = 1;
		vecDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Vector;
		vecDesc.runtimeType.elementType = ecs::U32;
		vecDesc.runtimeType.sequenceAdapter = &vecAdapter;
		const auto& vecType = w.add(vecDesc);

		struct OpaqueBox {
			uint32_t value = 0;
			uint32_t commitCalls = 0;
		};
		ecs::RuntimeOpaqueAdapter opqAdapter{};
		opqAdapter.project = [](void*, const ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue& out) {
			auto* pBox = (OpaqueBox*)scope.mutData;
			if (pBox == nullptr)
				return false;
			out.data = &pBox->value;
			out.mutData = &pBox->value;
			out.size = sizeof(uint32_t);
			return true;
		};
		opqAdapter.commit = [](void*, ecs::RuntimeOpaqueScope& scope, ecs::RuntimeOpaqueValue&) {
			++((OpaqueBox*)scope.mutData)->commitCalls;
			return true;
		};
		ecs::ComponentDesc opqDesc{};
		opqDesc.name = util::str_view("Bug075_OpaqueU32");
		opqDesc.size = (uint32_t)sizeof(OpaqueBox);
		opqDesc.alig = (uint32_t)alignof(OpaqueBox);
		opqDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Opaque;
		opqDesc.runtimeType.opaqueAsType = ecs::U32;
		opqDesc.runtimeType.opaqueAdapter = &opqAdapter;
		const auto& opqType = w.add(opqDesc);

		struct SiblingComp {
			uint8_t warnByte = 0;
			uint8_t vecDummy = 0;
			OpaqueBox box{};
			uint32_t tail = 0;
		};
		const ecs::RuntimeFieldInit rootFields[] = {
				{util::str_view("warnByte"), ecs::U8, offsetof(SiblingComp, warnByte), 0},
				{util::str_view("vec"), vecType.entity, offsetof(SiblingComp, vecDummy), 0},
				{util::str_view("box"), opqType.entity, offsetof(SiblingComp, box), 0},
				{util::str_view("tail"), ecs::U32, offsetof(SiblingComp, tail), 0}};
		ecs::ComponentDesc rootDesc{};
		rootDesc.name = util::str_view("Bug075_SiblingRoot");
		rootDesc.size = (uint32_t)sizeof(SiblingComp);
		rootDesc.alig = (uint32_t)alignof(SiblingComp);
		rootDesc.runtimeType.fields = rootFields;
		rootDesc.runtimeType.fieldCount = 4;
		const auto& rootType = w.add(rootDesc);

		// Case A: sibling warning + commitElement + isolated opaque commit.
		{
			SiblingComp dst{};
			ser::JsonDiagnostics diag;
			ser::ser_json r("{\"warnByte\":999,\"vec\":[10,20,30],\"box\":123,\"tail\":77}");
			CHECK(ecs::json_to_component(rootType, &dst, r, diag));
			CHECK(diag.hasWarnings);
			CHECK_FALSE(diag.hasErrors);
			CHECK(vecH.commitElemCalls == 3U);
			CHECK(vecH.items[0] == 10U);
			CHECK(vecH.items[2] == 30U);
			CHECK(dst.box.value == 123U);
			CHECK(dst.box.commitCalls == 1U);
			CHECK(dst.tail == 77U);
		}

		// Case B: adapter->element failure mid-array still consumes array tail through ']' so tail is parsed.
		{
			vecH.failSecondElement = true;
			SiblingComp dst{};
			ser::JsonDiagnostics diag;
			ser::ser_json r("{\"warnByte\":5,\"vec\":[1,2,3],\"box\":45,\"tail\":88}");
			CHECK(ecs::json_to_component(rootType, &dst, r, diag));
			CHECK(diag.hasWarnings);
			CHECK(dst.box.value == 45U);
			CHECK(dst.box.commitCalls == 1U);
			CHECK(dst.tail == 88U);
		}
	}
}

TEST_CASE("Serialization - BUG-076 ser_json parser and writer strictness") {
	SUBCASE("parse_string_view rejects unterminated escaped quotes and raw control bytes") {
		ser::json_str_view view;
		ser::ser_json unclosedEsc("\"abc\\\"");
		CHECK_FALSE(unclosedEsc.parse_string_view(view));

		const char ctrlInput[] = {'"', 'a', '\x01', 'b', '"'};
		ser::ser_json rawCtrl(ctrlInput, (uint32_t)sizeof(ctrlInput));
		CHECK_FALSE(rawCtrl.parse_string_view(view));
	}

	SUBCASE("key and value_string respect explicit len == 0 and nullable view") {
		ser::ser_json w;
		w.begin_object();
		w.key("hello", 0U);
		w.value_string("world", 0U);
		w.key(util::str_view{});
		w.value_string(util::str_view{});
		w.key("norm");
		w.value_string("ok");
		w.end_object();
		CHECK(w.str() == "{\"\":\"\",\"\":\"\",\"norm\":\"ok\"}");
	}

	SUBCASE("add_escaped escapes all ASCII control bytes 0x00..0x1F cleanly") {
		const char raw[] = {'\b', '\f', '\n', '\r', '\t', '\x00', '\x01', '\x1f'};
		ser::ser_json w;
		w.value_string(raw, (uint32_t)sizeof(raw));
		CHECK(w.str() == "\"\\b\\f\\n\\r\\t\\u0000\\u0001\\u001f\"");

		ser::ser_json r(w.str().data(), w.str().size());
		ser::json_str decoded;
		CHECK(r.parse_string(decoded));
		CHECK(decoded.size() == sizeof(raw));
		if (decoded.size() == sizeof(raw))
			CHECK(memcmp(decoded.data(), raw, sizeof(raw)) == 0);
	}

	SUBCASE("parse_number, value_float, and read_runtime_field_json enforce JSON numbers and F32 range") {
		double num = 0.0;
		const char* invalidNumbers[] = {"0x10", "nan", "NaN", "inf", "-inf", "+1", ".5", "01", "-01", "1.", "1e"};
		for (const char* tok: invalidNumbers) {
			ser::ser_json r(tok, (uint32_t)strlen(tok));
			CHECK_FALSE(r.parse_number(num));
		}

		// World::load_json rejects non-JSON format token without UB.
		ecs::World dst;
		CHECK_FALSE(dst.load_json("{\"format\":nan}"));

		// F32 overflow sets ok = false instead of narrowing to inf with ok = true.
		float f32Out = 1.0f;
		bool ok = true;
		ser::ser_json overflowReader("1e300");
		CHECK(
				ser::detail::read_runtime_field_json(
						overflowReader, (uint8_t*)&f32Out, ser::serialization_type_id::f32, sizeof(f32Out), ok));
		CHECK_FALSE(ok);
		CHECK(std::isfinite(f32Out));

		// value_float emits valid JSON null for non-finite values.
		ser::ser_json fw;
		fw.begin_array();
		fw.value_float(std::numeric_limits<float>::quiet_NaN());
		fw.value_float(std::numeric_limits<double>::infinity());
		fw.value_float(-std::numeric_limits<double>::infinity());
		fw.end_array();
		CHECK(fw.str() == "[null,null,null]");
	}

	SUBCASE("skip_value fails cleanly beyond recursion depth cap") {
		ser::json_str deep;
		constexpr uint32_t Depth = 300U;
		deep.reserve(Depth * 2U);
		GAIA_FOR(Depth) deep.append('[');
		GAIA_FOR(Depth) deep.append(']');

		ser::ser_json r(deep.data(), deep.size());
		CHECK_FALSE(r.skip_value());
	}
}

namespace {
	struct TrackedPaddedSerializedItem {
		static inline int32_t s_live = 0;

		uint32_t value = 0;
		uint8_t pad[508]{};

		TrackedPaddedSerializedItem() {
			++s_live;
		}
		explicit TrackedPaddedSerializedItem(uint32_t v): value(v) {
			++s_live;
		}
		TrackedPaddedSerializedItem(const TrackedPaddedSerializedItem& other): value(other.value) {
			++s_live;
		}
		TrackedPaddedSerializedItem(TrackedPaddedSerializedItem&& other) noexcept: value(other.value) {
			++s_live;
		}
		TrackedPaddedSerializedItem& operator=(const TrackedPaddedSerializedItem& other) {
			value = other.value;
			return *this;
		}
		TrackedPaddedSerializedItem& operator=(TrackedPaddedSerializedItem&& other) noexcept {
			value = other.value;
			return *this;
		}
		~TrackedPaddedSerializedItem() {
			--s_live;
		}

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(value);
		}

		template <typename Serializer>
		void load(Serializer& s) {
			s.load(value);
		}
	};
} // namespace

TEST_CASE("Serialization - Chunk::load ctor/dtor counts and disabled entities") {
	TrackedPaddedSerializedItem::s_live = 0;

	SUBCASE("direct Chunk::load into non-empty chunk handles equal, grow, shrink, and zero counts") {
		{
			ecs::World srcGrow;
			ecs::World srcShrink;
			ecs::World dst;

			(void)srcGrow.add<TrackedPaddedSerializedItem>();
			(void)srcShrink.add<TrackedPaddedSerializedItem>();
			(void)dst.add<TrackedPaddedSerializedItem>();

			constexpr uint32_t CountLarge = 80;
			constexpr uint32_t CountSmall = 7;

			ecs::Entity srcGrowEntity = ecs::EntityBad;
			GAIA_FOR(CountLarge) {
				auto e = srcGrow.add();
				srcGrow.add<TrackedPaddedSerializedItem>(e, TrackedPaddedSerializedItem(100 + i));
				srcGrowEntity = e;
			}
			ecs::Entity srcShrinkEntity = ecs::EntityBad;
			GAIA_FOR(CountSmall) {
				auto e = srcShrink.add();
				srcShrink.add<TrackedPaddedSerializedItem>(e, TrackedPaddedSerializedItem(200 + i));
				srcShrinkEntity = e;
			}
			ecs::Entity dstEntity = ecs::EntityBad;
			GAIA_FOR(CountLarge) {
				auto e = dst.add();
				dst.add<TrackedPaddedSerializedItem>(e, TrackedPaddedSerializedItem(300 + i));
				dstEntity = e;
			}

			auto* pSrcGrowChunk = srcGrow.fetch(srcGrowEntity).pChunk;
			auto* pSrcShrinkChunk = srcShrink.fetch(srcShrinkEntity).pChunk;
			auto* pDstChunk = dst.fetch(dstEntity).pChunk;
			CHECK(pSrcGrowChunk != nullptr);
			CHECK(pSrcShrinkChunk != nullptr);
			CHECK(pDstChunk != nullptr);
			if (pSrcGrowChunk == nullptr || pSrcShrinkChunk == nullptr || pDstChunk == nullptr)
				return;

			CHECK(pDstChunk->size() == CountLarge);
			CHECK(pDstChunk->size() + pSrcGrowChunk->size() > pDstChunk->capacity());

			const int32_t expectedBaseLive = (int32_t)(CountLarge + CountSmall + CountLarge);
			CHECK(TrackedPaddedSerializedItem::s_live == expectedBaseLive);

			ser::bin_stream bufLarge;
			{
				auto s = ser::make_serializer(bufLarge);
				pSrcGrowChunk->save(s);
			}
			ser::bin_stream bufSmall;
			{
				auto s = ser::make_serializer(bufSmall);
				pSrcShrinkChunk->save(s);
			}
			ser::bin_stream bufZero;
			{
				auto s = ser::make_serializer(bufZero);
				s.save((uint16_t)0);
			}

			{
				bufLarge.seek(0);
				auto s = ser::make_serializer(bufLarge);
				CHECK(pDstChunk->load(s));
				CHECK(pDstChunk->size() == CountLarge);
				CHECK(TrackedPaddedSerializedItem::s_live == expectedBaseLive);
			}

			{
				bufSmall.seek(0);
				auto s = ser::make_serializer(bufSmall);
				CHECK(pDstChunk->load(s));
				CHECK(pDstChunk->size() == CountSmall);
				CHECK(TrackedPaddedSerializedItem::s_live == (int32_t)(CountLarge + CountSmall + CountSmall));
			}

			{
				bufLarge.seek(0);
				auto s = ser::make_serializer(bufLarge);
				CHECK(pDstChunk->load(s));
				CHECK(pDstChunk->size() == CountLarge);
				CHECK(TrackedPaddedSerializedItem::s_live == expectedBaseLive);
			}

			{
				bufZero.seek(0);
				auto s = ser::make_serializer(bufZero);
				CHECK(pDstChunk->load(s));
				CHECK(pDstChunk->size() == 0);
				CHECK(pDstChunk->size_enabled() == 0);
				CHECK(pDstChunk->size_disabled() == 0);
				CHECK(TrackedPaddedSerializedItem::s_live == (int32_t)(CountLarge + CountSmall));
			}
		}

		CHECK(TrackedPaddedSerializedItem::s_live == 0);
	}

	SUBCASE("World::load preserves non-trivial live count and disabled entity partitions") {
		{
			ser::bin_stream buf;
			ecs::Entity e0 = ecs::EntityBad;
			ecs::Entity e1 = ecs::EntityBad;
			ecs::Entity e2 = ecs::EntityBad;
			{
				ecs::World in;
				(void)in.add<TrackedPaddedSerializedItem>();
				e0 = in.add();
				e1 = in.add();
				e2 = in.add();
				in.add<TrackedPaddedSerializedItem>(e0, TrackedPaddedSerializedItem(11));
				in.add<TrackedPaddedSerializedItem>(e1, TrackedPaddedSerializedItem(22));
				in.add<TrackedPaddedSerializedItem>(e2, TrackedPaddedSerializedItem(33));
				in.enable(e0, false);
				in.enable(e2, false);
				CHECK_FALSE(in.enabled(e0));
				CHECK(in.enabled(e1));
				CHECK_FALSE(in.enabled(e2));

				in.set_serializer(buf);
				in.save();
			}
			CHECK(TrackedPaddedSerializedItem::s_live == 0);

			TestWorld twld;
			(void)wld.add<TrackedPaddedSerializedItem>();
			CHECK(wld.load(buf));
			CHECK(TrackedPaddedSerializedItem::s_live == 3);
			CHECK(wld.valid(e0));
			CHECK(wld.valid(e1));
			CHECK(wld.valid(e2));
			CHECK_FALSE(wld.enabled(e0));
			CHECK(wld.enabled(e1));
			CHECK_FALSE(wld.enabled(e2));
			CHECK(wld.get<TrackedPaddedSerializedItem>(e0).value == 11);
			CHECK(wld.get<TrackedPaddedSerializedItem>(e1).value == 22);
			CHECK(wld.get<TrackedPaddedSerializedItem>(e2).value == 33);

			uint32_t enabledCount = 0;
			wld.query().all<TrackedPaddedSerializedItem>().each([&](ecs::Entity e, const TrackedPaddedSerializedItem& item) {
				CHECK(e == e1);
				CHECK(item.value == 22);
				++enabledCount;
			});
			CHECK(enabledCount == 1);

			uint32_t disabledCount = 0;
			wld.query().all<TrackedPaddedSerializedItem>().each(
					[&](ecs::Iter& it) {
						auto ev = it.view<ecs::Entity>();
						GAIA_EACH(it) {
							const auto e = ev[i];
							CHECK((e == e0 || e == e2));
							++disabledCount;
						}
					},
					ecs::Constraints::DisabledOnly);
			CHECK(disabledCount == 2);

			wld.enable(e0, true);
			wld.enable(e1, false);
			CHECK(wld.enabled(e0));
			CHECK_FALSE(wld.enabled(e1));
			CHECK(wld.query().all<TrackedPaddedSerializedItem>().count() == 1);
		}
		CHECK(TrackedPaddedSerializedItem::s_live == 0);
	}
}

TEST_CASE("Serialization - World::load rebuilds pair lookup for fragmenting and non-fragmenting relations") {
	ser::bin_stream buf;
	ecs::Entity rel = ecs::EntityBad;
	ecs::Entity nfRel = ecs::EntityBad;
	ecs::Entity tgt1 = ecs::EntityBad;
	ecs::Entity tgt2 = ecs::EntityBad;
	ecs::Entity src1 = ecs::EntityBad;
	ecs::Entity src2 = ecs::EntityBad;

	{
		ecs::World in;
		rel = in.add();
		nfRel = in.add();
		in.add(nfRel, ecs::Exclusive);
		in.add(nfRel, ecs::DontFragment);
		tgt1 = in.add();
		tgt2 = in.add();
		src1 = in.add();
		src2 = in.add();

		in.add(src1, ecs::Pair(rel, tgt1));
		in.add(src1, ecs::Pair(rel, tgt2));
		in.add(src1, ecs::Pair(nfRel, tgt1));
		in.add(src2, ecs::Pair(ecs::Parent, tgt2));

		in.set_serializer(buf);
		in.save();
	}

	TestWorld twld;
	CHECK(wld.load(buf));

	const auto* pRelTargets = wld.targets(rel);
	CHECK(pRelTargets != nullptr);
	if (pRelTargets != nullptr) {
		CHECK(pRelTargets->size() == 2);
		CHECK(pRelTargets->contains(ecs::EntityLookupKey(tgt1)));
		CHECK(pRelTargets->contains(ecs::EntityLookupKey(tgt2)));
	}

	const auto* pNfTargets = wld.targets(nfRel);
	CHECK(pNfTargets != nullptr);
	if (pNfTargets != nullptr) {
		CHECK(pNfTargets->size() == 1);
		CHECK(pNfTargets->contains(ecs::EntityLookupKey(tgt1)));
	}

	const auto* pParentTargets = wld.targets(ecs::Parent);
	CHECK(pParentTargets != nullptr);
	if (pParentTargets != nullptr)
		CHECK(pParentTargets->contains(ecs::EntityLookupKey(tgt2)));

	const auto* pTgt1Rels = wld.relations(tgt1);
	CHECK(pTgt1Rels != nullptr);
	if (pTgt1Rels != nullptr) {
		CHECK(pTgt1Rels->contains(ecs::EntityLookupKey(rel)));
		CHECK(pTgt1Rels->contains(ecs::EntityLookupKey(nfRel)));
	}

	wld.del(tgt1);
	twld.update();
	CHECK_FALSE(wld.valid(tgt1));
	CHECK_FALSE(wld.has(src1, ecs::Pair(rel, tgt1)));
	CHECK_FALSE(wld.has(src1, ecs::Pair(nfRel, tgt1)));
	CHECK(wld.has(src1, ecs::Pair(rel, tgt2)));
	const auto* pRelTargetsAfter = wld.targets(rel);
	CHECK(pRelTargetsAfter != nullptr);
	if (pRelTargetsAfter != nullptr) {
		CHECK(pRelTargetsAfter->size() == 1);
		CHECK(pRelTargetsAfter->contains(ecs::EntityLookupKey(tgt2)));
	}
	CHECK(wld.relations(tgt1) == nullptr);
}

TEST_CASE("Serialization - World::save_to preserves user-created core-to-core pairs") {
	ser::bin_stream buf;
	ecs::Entity e1 = ecs::EntityBad;
	ecs::Entity e2 = ecs::EntityBad;

	{
		ecs::World in;
		e1 = in.add();
		e2 = in.add();
		in.add(e1, ecs::Pair(ecs::ChildOf, ecs::Prefab));
		in.add(e2, ecs::Pair(ecs::DependsOn, ecs::Prefab));

		in.set_serializer(buf);
		in.save();
	}

	TestWorld twld;
	CHECK(wld.load(buf));

	const auto childOfPrefab = ecs::Pair(ecs::ChildOf, ecs::Prefab);
	const auto dependsOnPrefab = ecs::Pair(ecs::DependsOn, ecs::Prefab);

	CHECK(wld.valid(childOfPrefab));
	CHECK(wld.valid(dependsOnPrefab));
	CHECK(wld.has(e1, childOfPrefab));
	CHECK(wld.has(e2, dependsOnPrefab));
	CHECK(wld.fetch(childOfPrefab).pArchetype != nullptr);
	CHECK(wld.fetch(dependsOnPrefab).pArchetype != nullptr);

	const auto* pPrefabRels = wld.relations(ecs::Prefab);
	CHECK(pPrefabRels != nullptr);
	if (pPrefabRels != nullptr) {
		CHECK(pPrefabRels->contains(ecs::EntityLookupKey(ecs::ChildOf)));
		CHECK(pPrefabRels->contains(ecs::EntityLookupKey(ecs::DependsOn)));
	}

	wld.del(e1, childOfPrefab);
	CHECK_FALSE(wld.has(e1, childOfPrefab));
	twld.update();
}

namespace {
	struct ReorderCompA {
		uint32_t a = 0;
	};

	struct ReorderCompB {
		uint32_t b = 0;
	};

	struct ReorderCompC {
		uint32_t c = 0;
	};
} // namespace

TEST_CASE("Serialization - World::load remaps saved archetype indices when creation order differs") {
	auto registerComponents = [](ecs::World& w) {
		(void)w.add<ReorderCompA>();
		(void)w.add<ReorderCompB>();
		(void)w.add<ReorderCompC>();
	};

	ser::bin_stream buf;
	ecs::Entity eA = ecs::EntityBad;
	ecs::Entity eAB = ecs::EntityBad;
	ecs::Entity eABC = ecs::EntityBad;
	ecs::Entity eC = ecs::EntityBad;

	{
		ecs::World in;
		registerComponents(in);

		eA = in.add();
		in.add<ReorderCompA>(eA, {10});

		eAB = in.add();
		in.add<ReorderCompA>(eAB, {20});
		in.add<ReorderCompB>(eAB, {21});

		eABC = in.add();
		in.add<ReorderCompA>(eABC, {30});
		in.add<ReorderCompB>(eABC, {31});
		in.add<ReorderCompC>(eABC, {32});

		eC = in.add();
		in.add<ReorderCompC>(eC, {40});

		in.set_serializer(buf);
		in.save();
	}

	TestWorld twld;
	registerComponents(wld);

	// Pre-create archetypes in a different order before calling load().
	{
		wld.set_default_max_lifespan(0);
		auto d1 = wld.add();
		wld.add<ReorderCompC>(d1, {901});
		auto d2 = wld.add();
		wld.add<ReorderCompB>(d2, {902});
		wld.add<ReorderCompC>(d2, {903});
		auto d3 = wld.add();
		wld.add<ReorderCompA>(d3, {904});
		wld.add<ReorderCompC>(d3, {905});
		auto d4 = wld.add();
		wld.add<ReorderCompA>(d4, {906});
		wld.add<ReorderCompB>(d4, {907});
		wld.add<ReorderCompC>(d4, {908});
		auto d5 = wld.add();
		wld.add<ReorderCompA>(d5, {909});
		wld.del(d1);
		wld.del(d2);
		wld.del(d3);
		wld.del(d4);
		wld.del(d5);
		twld.update();
	}

	CHECK(wld.load(buf));

	CHECK(wld.valid(eA));
	CHECK(wld.valid(eAB));
	CHECK(wld.valid(eABC));
	CHECK(wld.valid(eC));
	CHECK(wld.get<ReorderCompA>(eA).a == 10);
	CHECK(wld.get<ReorderCompA>(eAB).a == 20);
	CHECK(wld.get<ReorderCompB>(eAB).b == 21);
	CHECK(wld.get<ReorderCompA>(eABC).a == 30);
	CHECK(wld.get<ReorderCompB>(eABC).b == 31);
	CHECK(wld.get<ReorderCompC>(eABC).c == 32);
	CHECK(wld.get<ReorderCompC>(eC).c == 40);

	CHECK(wld.query().all<ReorderCompA>().count() == 3);
	CHECK(wld.query().all<ReorderCompB>().count() == 2);
	CHECK(wld.query().all<ReorderCompC>().count() == 2);

	wld.add<ReorderCompB>(eC, {41});
	CHECK(wld.get<ReorderCompB>(eC).b == 41);
	wld.del(eAB);
	twld.update();
	CHECK_FALSE(wld.valid(eAB));
	CHECK(wld.query().all<ReorderCompA>().count() == 2);
}

namespace {
	struct StreamingOnlySerializer {
		cnt::darray<uint8_t> storage;
		uint32_t cursor = 0;

		void reset() {
			storage.clear();
			cursor = 0;
		}

		uint32_t bytes() const {
			return (uint32_t)storage.size();
		}

		uint32_t tell() const {
			return cursor;
		}

		void seek(uint32_t pos) {
			cursor = pos;
		}

		void save_raw(const void* pSrc, uint32_t size, ser::serialization_type_id) {
			const auto* pBytes = (const uint8_t*)pSrc;
			if (cursor + size > storage.size())
				storage.resize(cursor + size);
			if (size > 0)
				std::memcpy(storage.data() + cursor, pBytes, size);
			cursor += size;
		}

		void load_raw(void* pDst, uint32_t size, ser::serialization_type_id) {
			GAIA_ASSERT(cursor + size <= storage.size());
			if (size > 0)
				std::memcpy(pDst, storage.data() + cursor, size);
			cursor += size;
		}
	};
} // namespace

TEST_CASE("Serialization - streaming serializer with null data()") {
	StreamingOnlySerializer stream;
	auto bound = ser::make_serializer(stream);
	CHECK(bound.data() == nullptr);

	ecs::Entity eNamed = ecs::EntityBad;
	ecs::Entity eRaw = ecs::EntityBad;
	const char* RawStaticName = "StreamingRawStaticName";

	{
		ecs::World in;
		(void)in.add<Position>();
		(void)in.add<PositionSoA>();

		eNamed = in.add();
		in.add<Position>(eNamed, {1.5f, 2.5f, 3.5f});
		in.name(eNamed, "StreamingOwnedEntity");
		in.alias(eNamed, "StreamingAlias");

		eRaw = in.add();
		in.add<PositionSoA>(eRaw, {4.f, 5.f, 6.f});
		in.name_raw(eRaw, RawStaticName);

		in.set_serializer(stream);
		in.save();
	}

	{
		ecs::World mismatch;
		CHECK_FALSE(mismatch.load(stream));
	}

	TestWorld twld;
	(void)wld.add<Position>();
	(void)wld.add<PositionSoA>();
	CHECK(wld.load(stream));

	CHECK(wld.valid(eNamed));
	CHECK(wld.valid(eRaw));
	CHECK(wld.get<Position>(eNamed).x == 1.5f);
	CHECK(wld.get<PositionSoA>(eRaw).z == 6.f);
	CHECK(wld.get("StreamingOwnedEntity") == eNamed);
	CHECK(wld.get("StreamingAlias") == eNamed);
	CHECK(wld.get(RawStaticName) == eRaw);
}

namespace {
	struct LoadRequiresBase {
		uint32_t baseVal = 0;
	};

	struct LoadRequiresDerived {
		uint32_t derivedVal = 0;
	};

	struct LoadShortNamedComp {
		uint32_t v = 0;
	};

	struct LoadOwnedNamedComp {
		uint32_t v = 0;
	};

	struct LoadForwardCompatComp {
		uint32_t payload = 0;
	};
} // namespace

TEST_CASE("Serialization - World::load state restoration, custom component names, core boundary, and sparse failure") {
	SUBCASE("Requires policy is restored across load") {
		ser::bin_stream buf;
		{
			ecs::World in;
			const auto baseComp = in.add<LoadRequiresBase>().entity;
			const auto derivedComp = in.add<LoadRequiresDerived>().entity;
			in.add(derivedComp, ecs::Pair(ecs::Requires, baseComp));

			in.set_serializer(buf);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<LoadRequiresBase>();
		(void)wld.add<LoadRequiresDerived>();
		CHECK(wld.load(buf));

		const auto e = wld.add();
		wld.add<LoadRequiresDerived>(e, {42});
		CHECK(wld.has<LoadRequiresDerived>(e));
		CHECK(wld.has<LoadRequiresBase>(e));

		wld.del<LoadRequiresBase>(e);
		CHECK(wld.has<LoadRequiresBase>(e));

		wld.del<LoadRequiresDerived>(e);
		wld.del<LoadRequiresBase>(e);
		CHECK_FALSE(wld.has<LoadRequiresBase>(e));
	}

	SUBCASE("pending m_reqArchetypesToDel survives save before update without zombie rows") {
		ser::bin_stream buf;
		ecs::Entity parent = ecs::EntityBad;
		ecs::Entity child = ecs::EntityBad;
		{
			ecs::World in;
			(void)in.add<Position>();
			parent = in.add();
			child = in.add();
			in.add<Position>(child, {7.f, 8.f, 9.f});
			in.add(child, ecs::Pair(ecs::ChildOf, parent));
			in.del(parent);
			in.set_serializer(buf);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<Position>();
		CHECK(wld.load(buf));

		CHECK_FALSE(wld.valid(parent));
		CHECK_FALSE(wld.valid(child));
		CHECK(wld.query().all<Position>().count() == 0);

		twld.update();
		CHECK_FALSE(wld.valid(parent));
		CHECK_FALSE(wld.valid(child));

		uint32_t iteratedRows = 0;
		wld.query().all<Position>().each([&](ecs::Entity) {
			++iteratedRows;
		});
		CHECK(iteratedRows == 0);
	}

	SUBCASE("component entity renamed via name_raw and owned name survives save/load") {
		static constexpr char LongRawCompName[] = "MuchLongerCustomComponentNameThanDefaultSymbol";
		ser::bin_stream buf;
		ecs::Entity shortCompEnt = ecs::EntityBad;
		ecs::Entity ownedCompEnt = ecs::EntityBad;
		{
			ecs::World in;
			shortCompEnt = in.add<LoadShortNamedComp>().entity;
			ownedCompEnt = in.add<LoadOwnedNamedComp>().entity;
			in.name_raw(shortCompEnt, LongRawCompName);
			in.name(ownedCompEnt, "OwnedCustomComponentName");

			in.set_serializer(buf);
			in.save();
		}

		TestWorld twld;
		(void)wld.add<LoadShortNamedComp>();
		(void)wld.add<LoadOwnedNamedComp>();
		CHECK(wld.load(buf));

		CHECK(wld.name(shortCompEnt) == util::str_view(LongRawCompName));
		CHECK(wld.get(LongRawCompName) == shortCompEnt);
		CHECK(wld.name(ownedCompEnt) == util::str_view("OwnedCustomComponentName"));
		CHECK(wld.get("OwnedCustomComponentName") == ownedCompEnt);

		ser::bin_stream buf2;
		wld.set_serializer(buf2);
		wld.save();

		TestWorld twld2;
		(void)twld2.m_w.add<LoadShortNamedComp>();
		(void)twld2.m_w.add<LoadOwnedNamedComp>();
		CHECK(twld2.m_w.load(buf2));
		CHECK(twld2.m_w.get(LongRawCompName) == shortCompEnt);
		CHECK(twld2.m_w.get("OwnedCustomComponentName") == ownedCompEnt);
	}

	SUBCASE("empty world snapshot starts newEntities at lastCoreComponentId + 1") {
		ser::bin_stream buf;
		{
			ecs::World emptyWorld;
			emptyWorld.set_serializer(buf);
			emptyWorld.save();
		}

		buf.seek(0);
		uint32_t version = 0;
		uint32_t lastCoreId = 0;
		uint32_t compCnt = 0;
		uint32_t newEntities = 999;
		ser::load(buf, version);
		ser::load(buf, lastCoreId);
		ser::load(buf, compCnt);
		ser::load(buf, newEntities);
		CHECK(version == 7);
		CHECK(lastCoreId == ecs::GAIA_ID(LastCoreComponent).id());
		CHECK(compCnt == 0);
		CHECK(newEntities == 0);
	}

	SUBCASE("load frees pre-existing owned names and aliases without requiring cleanup") {
		ser::bin_stream buf;
		ecs::Entity savedEntity = ecs::EntityBad;
		{
			ecs::World in;
			savedEntity = in.add();
			in.name(savedEntity, "FreshLoadedName");
			in.alias(savedEntity, "FreshLoadedAlias");
			in.set_serializer(buf);
			in.save();
		}

		TestWorld twld;
		GAIA_FOR(16) {
			auto stale = wld.add();
			char nameTmp[64];
			char aliasTmp[64];
			std::snprintf(nameTmp, sizeof(nameTmp), "StaleOwnedName_%u", i);
			std::snprintf(aliasTmp, sizeof(aliasTmp), "StaleOwnedAlias_%u", i);
			wld.name(stale, nameTmp);
			wld.alias(stale, aliasTmp);
		}
		CHECK(wld.load(buf));
		CHECK(wld.get("StaleOwnedName_0") == ecs::EntityBad);
		CHECK(wld.get("StaleOwnedAlias_0") == ecs::EntityBad);
		CHECK(wld.get("FreshLoadedName") == savedEntity);
		CHECK(wld.get("FreshLoadedAlias") == savedEntity);
		twld.update();
	}

	SUBCASE("forward-compatible load preserves newer core entities and names inside shared core archetypes") {
		const uint32_t currLastCoreId = ecs::GAIA_ID(LastCoreComponent).id();
		CHECK(currLastCoreId >= 2);
		if (currLastCoreId < 2)
			return;
		const uint32_t savedLastCoreId = currLastCoreId - 2;

		TestWorld twld;
		const auto& compItem = wld.add<LoadForwardCompatComp>();
		const auto compSymbol = compItem.symbol_name();

		const ecs::Entity oldCompEntity(savedLastCoreId + 1, 0, false, false);
		ecs::Component oldComp = compItem.comp;
		oldComp.data.id = oldCompEntity.id();
		const ecs::Entity oldUserEntity(savedLastCoreId + 2, 0, true, false);

		ser::bin_stream fwdBuf;
		auto s = ser::make_serializer(fwdBuf);
		s.save((uint32_t)7);
		s.save(savedLastCoreId);

		s.save((uint32_t)1);
		s.save(oldCompEntity.val);
		s.save(oldComp.val);
		s.save(compSymbol.size());
		s.save_raw(compSymbol.data(), compSymbol.size(), ser::serialization_type_id::c8);

		s.save((uint32_t)2);
		{
			ecs::EntityContainer ec{};
			ec.idx = oldCompEntity.id();
			ec.data.gen = oldCompEntity.gen();
			ec.data.ent = 0;
			ec.data.pair = 0;
			ec.row = 0;
			s.save(true);
			s.save(ec.idx);
			s.save(ec.dataRaw);
			s.save(ec.row);
			s.save(ec.flags);
#if GAIA_USE_SAFE_ENTITY
			s.save((uint32_t)1);
#else
			s.save((uint32_t)0);
#endif
			s.save((uint32_t)0);
			s.save((uint32_t)0);
		}
		{
			ecs::EntityContainer ec{};
			ec.idx = oldUserEntity.id();
			ec.data.gen = oldUserEntity.gen();
			ec.data.ent = 1;
			ec.data.pair = 0;
			ec.row = 0;
			s.save(true);
			s.save(ec.idx);
			s.save(ec.dataRaw);
			s.save(ec.row);
			s.save(ec.flags);
#if GAIA_USE_SAFE_ENTITY
			s.save((uint32_t)1);
#else
			s.save((uint32_t)0);
#endif
			s.save((uint32_t)1);
			s.save((uint32_t)0);
		}

		// Init core pairs are preserved automatically; no user pairs in this snapshot.
		s.save((uint32_t)0);
		s.save(ecs::Entity::IdMask);
		s.save((uint32_t)0);

		s.save((uint32_t)2);
		{
			const auto* pCompArch = wld.fetch(ecs::GAIA_ID(Component)).pArchetype;
			CHECK(pCompArch != nullptr);
			if (pCompArch == nullptr)
				return;
			const auto compArchIds = pCompArch->ids_view();
			s.save((uint32_t)compArchIds.size());
			for (auto id: compArchIds)
				s.save(id);
			s.save((uint32_t)0);
			s.save((uint32_t)0);
			s.save((uint32_t)1);
			s.save((uint32_t)0);
			s.save((uint16_t)1);
			s.save((uint16_t)1);
			s.save((uint16_t)0);
			s.save((uint16_t)0);
			s.save(oldCompEntity);
			ecs::EntityDesc savedDesc{};
			savedDesc.name = compSymbol.data();
			savedDesc.name_len = compSymbol.size();
			wld.comp_cache().get(ecs::GAIA_ID(EntityDesc)).save(s, &savedDesc, 0, 1, 1);
			wld.comp_cache().get(ecs::GAIA_ID(Component)).save(s, &oldComp, 0, 1, 1);
			s.save(false);
		}
		{
			s.save((uint32_t)1);
			s.save(oldCompEntity);
			s.save((uint32_t)0);
			s.save((uint32_t)1);
			s.save((uint32_t)1);
			s.save((uint32_t)0);
			s.save((uint16_t)1);
			s.save((uint16_t)1);
			s.save((uint16_t)0);
			s.save((uint16_t)0);
			s.save(oldUserEntity);
			LoadForwardCompatComp savedVal{777};
			compItem.save(s, &savedVal, 0, 1, 1);
			s.save(false);
		}

		s.save((uint32_t)1);
		s.save((uint32_t)0);
		s.save((uint32_t)0);

		s.save((uint32_t)1);
		s.save(oldCompEntity);
		s.save((uint8_t)2);

		s.save((uint32_t)0);

		// Attach a user component and built-in tags (including behavioral Exclusive) to ecs::Inheritable
		// (absent from the older snapshot) and ensure load restores its exact init archetype and flags.
		wld.add<LoadForwardCompatComp>(ecs::Inheritable, {999});
		wld.add(ecs::Inheritable, ecs::Prefab);
		wld.add(ecs::Inheritable, ecs::Exclusive);
		CHECK(wld.has<LoadForwardCompatComp>(ecs::Inheritable));
		CHECK(wld.has(ecs::Inheritable, ecs::Prefab));
		CHECK(wld.has(ecs::Inheritable, ecs::Exclusive));
		CHECK((wld.fetch(ecs::Inheritable).flags & ecs::EntityContainerFlags::IsExclusive) != 0);

		CHECK(wld.load(fwdBuf));

		const ecs::Entity expectedUserEntity(currLastCoreId + 2, 0, true, false);
		CHECK(wld.valid(ecs::F64));
		CHECK(wld.valid(ecs::Inheritable));
		CHECK_FALSE(wld.has<LoadForwardCompatComp>(ecs::Inheritable));
		CHECK_FALSE(wld.has(ecs::Inheritable, ecs::Prefab));
		CHECK_FALSE(wld.has(ecs::Inheritable, ecs::Exclusive));
		CHECK((wld.fetch(ecs::Inheritable).flags & ecs::EntityContainerFlags::IsExclusive) == 0);
		CHECK(wld.has(ecs::Inheritable, ecs::Requires));
		CHECK(wld.get("gaia::ecs::F64") == ecs::F64);
		CHECK(wld.get("gaia::ecs::S8") == ecs::S8);
		CHECK(wld.valid(expectedUserEntity));
		CHECK(wld.has<LoadForwardCompatComp>(expectedUserEntity));
		CHECK(wld.get<LoadForwardCompatComp>(expectedUserEntity).payload == 777);
		CHECK(wld.get(compSymbol.data()) == compItem.entity);
		twld.update();
	}

	SUBCASE("reloading a snapshot preserves modified behavioral flags on core entities") {
		ecs::World src;
		src.add(ecs::Inheritable, ecs::Exclusive);
		const auto child = src.add();
		src.child(child, ecs::Inheritable);
		const auto parentChild = src.add();
		src.parent(parentChild, ecs::Prefab);
		const auto base = src.add();
		src.as(ecs::Inheritable, base);

		const auto expectedInheritableFlags = src.fetch(ecs::Inheritable).flags;
		const auto expectedPrefabFlags = src.fetch(ecs::Prefab).flags;
		CHECK(src.has(ecs::Inheritable, ecs::Exclusive));
		CHECK((expectedInheritableFlags & ecs::EntityContainerFlags::IsExclusive) != 0);
		CHECK((expectedInheritableFlags & ecs::EntityContainerFlags::OnDeleteTarget_Delete) != 0);
		CHECK((expectedInheritableFlags & ecs::EntityContainerFlags::HasAliasOf) == 0);
		CHECK((expectedPrefabFlags & ecs::EntityContainerFlags::OnDeleteTarget_Delete) != 0);

		ser::bin_stream snap;
		src.set_serializer(snap);
		src.save();

		auto verifyLoadedFlags = [&](ecs::World& target) {
			snap.seek(0);
			CHECK(target.load(snap));
			CHECK(target.has(ecs::Inheritable, ecs::Exclusive));
			CHECK(target.fetch(ecs::Inheritable).flags == expectedInheritableFlags);
			CHECK(target.fetch(ecs::Prefab).flags == expectedPrefabFlags);

			const auto holder = target.add();
			const auto tgt1 = target.add();
			const auto tgt2 = target.add();
			target.add(holder, ecs::Pair(ecs::Inheritable, tgt1));
			target.add(holder, ecs::Pair(ecs::Inheritable, tgt2));
			CHECK_FALSE(target.has(holder, ecs::Pair(ecs::Inheritable, tgt1)));
			CHECK(target.has(holder, ecs::Pair(ecs::Inheritable, tgt2)));
		};

		// Reload into the same world and into a fresh world.
		verifyLoadedFlags(src);
		ecs::World fresh;
		verifyLoadedFlags(fresh);

		// A self-attached init core pair must not acquire IsSingleton during reload.
		{
			ecs::World pairSrc;
			const auto p = ecs::Pair(ecs::OnDeleteTarget, ecs::Delete);
			pairSrc.add(p, p);
			const auto expectedPairFlags = pairSrc.fetch(p).flags;
			CHECK((expectedPairFlags & ecs::EntityContainerFlags::IsSingleton) == 0);

			ser::bin_stream pairSnap;
			pairSrc.set_serializer(pairSnap);
			pairSrc.save();

			ecs::World pairDst;
			CHECK(pairDst.load(pairSnap));
			CHECK(pairDst.fetch(p).flags == expectedPairFlags);
			CHECK((pairDst.fetch(p).flags & ecs::EntityContainerFlags::IsSingleton) == 0);
		}

		// Non-fragmenting Is edges must restore semantic inheritance after reload.
		{
			ecs::World isSrc;
			isSrc.add(ecs::Is, ecs::Exclusive);
			isSrc.add(ecs::Is, ecs::DontFragment);
			const auto baseEnt = isSrc.add();
			const auto derivedEnt = isSrc.add();
			isSrc.as(derivedEnt, baseEnt);
			CHECK(isSrc.is(derivedEnt, baseEnt));
			CHECK(isSrc.is_base(baseEnt));

			ser::bin_stream isSnap;
			isSrc.set_serializer(isSnap);
			isSrc.save();

			ecs::World isDst;
			CHECK(isDst.load(isSnap));
			CHECK(isDst.target(derivedEnt, ecs::Is) == baseEnt);
			CHECK(isDst.is(derivedEnt, baseEnt));
			CHECK(isDst.is_base(baseEnt));
		}
	}

	SUBCASE("reloading a snapshot restores CantCombine policy from core pairs and non-fragmenting edges") {
		{
			ecs::World src;
			const auto x = src.add();
			const auto corePair = ecs::Pair(ecs::OnDeleteTarget, ecs::Delete);
			src.add(corePair, ecs::Pair(ecs::CantCombine, x));
			CHECK((src.fetch(corePair).flags & ecs::EntityContainerFlags::HasCantCombine) != 0);

			ser::bin_stream snap;
			src.set_serializer(snap);
			src.save();

			ecs::World dst;
			CHECK(dst.load(snap));
			CHECK((dst.fetch(corePair).flags & ecs::EntityContainerFlags::HasCantCombine) != 0);
	#if !GAIA_ASSERT_ENABLED
			const auto holder = dst.add();
			dst.add(holder, x);
			dst.add(holder, corePair);
			CHECK_FALSE(dst.has(holder, corePair));
	#endif
		}

		{
			ecs::World src;
			src.add(ecs::CantCombine, ecs::Exclusive);
			src.add(ecs::CantCombine, ecs::DontFragment);
			const auto x = src.add();
			src.add(ecs::Prefab, ecs::Pair(ecs::CantCombine, x));
			CHECK((src.fetch(ecs::Prefab).flags & ecs::EntityContainerFlags::HasCantCombine) != 0);

			ser::bin_stream snap;
			src.set_serializer(snap);
			src.save();

			ecs::World dst;
			CHECK(dst.load(snap));
			CHECK((dst.fetch(ecs::CantCombine).flags & ecs::EntityContainerFlags::IsExclusive) != 0);
			CHECK((dst.fetch(ecs::CantCombine).flags & ecs::EntityContainerFlags::IsDontFragment) != 0);
			CHECK((dst.fetch(ecs::Prefab).flags & ecs::EntityContainerFlags::HasCantCombine) != 0);
			CHECK(dst.has(ecs::Prefab, ecs::Pair(ecs::CantCombine, x)));
	#if !GAIA_ASSERT_ENABLED
			const auto holder = dst.add();
			dst.add(holder, x);
			dst.add(holder, ecs::Prefab);
			CHECK_FALSE(dst.has(holder, ecs::Prefab));
	#endif
		}
	}

	SUBCASE("sparse store load failure leaves no integer-cast pointers or Load flags in records") {
		const uint32_t lastCoreId = ecs::GAIA_ID(LastCoreComponent).id();
		const ecs::Entity userEntity(lastCoreId + 1, 0, true, false);

		ser::bin_stream badSparseBuf;
		auto s = ser::make_serializer(badSparseBuf);
		s.save((uint32_t)5);
		s.save(lastCoreId);

		s.save((uint32_t)2);
		{
			ecs::EntityContainer ec{};
			ec.idx = lastCoreId;
			ec.data.gen = 0;
			ec.data.ent = 0;
			ec.data.pair = 0;
			ec.row = 0;
			s.save(true);
			s.save(ec.idx);
			s.save(ec.dataRaw);
			s.save(ec.row);
			s.save(ec.flags);
#if GAIA_USE_SAFE_ENTITY
			s.save((uint32_t)1);
#else
			s.save((uint32_t)0);
#endif
			s.save((uint32_t)0);
			s.save((uint32_t)0);
		}
		{
			ecs::EntityContainer ec{};
			ec.idx = userEntity.id();
			ec.data.gen = userEntity.gen();
			ec.data.ent = 1;
			ec.data.pair = 0;
			ec.row = 0;
			s.save(true);
			s.save(ec.idx);
			s.save(ec.dataRaw);
			s.save(ec.row);
			s.save(ec.flags);
#if GAIA_USE_SAFE_ENTITY
			s.save((uint32_t)1);
#else
			s.save((uint32_t)0);
#endif
			s.save((uint32_t)0);
			s.save((uint32_t)0);
		}

		s.save((uint32_t)0);
		s.save(ecs::Entity::IdMask);
		s.save((uint32_t)0);

		s.save((uint32_t)1);
		s.save((uint32_t)0);
		s.save((uint32_t)0);
		s.save((uint32_t)0);
		s.save((uint32_t)1);
		s.save((uint32_t)0);
		s.save((uint16_t)1);
		s.save((uint16_t)1);
		s.save((uint16_t)0);
		s.save((uint16_t)0);
		s.save(userEntity);
		s.save((uint32_t)1);

		s.save((uint32_t)1);
		s.save(ecs::Entity(lastCoreId + 99, 0, false, false));
		s.save((uint32_t)0);

		TestWorld twld;
		CHECK_FALSE(wld.load(badSparseBuf));

		CHECK(wld.valid(userEntity));
		const auto& ec = wld.fetch(userEntity);
		CHECK(ec.pArchetype != nullptr);
		CHECK(ec.pChunk != nullptr);
		CHECK(ec.pEntity != nullptr);
		CHECK((ec.flags & ecs::EntityContainerFlags::Load) == 0);
		twld.update();
	}
}

namespace {
	GAIA_NOINLINE void poison_stack_frame(uint8_t fillByte) {
		volatile uint8_t scratch[4096];
		for (uint32_t i = 0; i < sizeof(scratch); ++i)
			scratch[i] = fillByte;
	}
} // namespace

TEST_CASE("Serialization - bin_stream and ser_buffer_binary zero-initialize padding and gap bytes") {
	SUBCASE("bin_stream zeros alignment padding bytes in inline and heap buffers") {
		alignas(ser::bin_stream) uint8_t rawA[sizeof(ser::bin_stream)];
		alignas(ser::bin_stream) uint8_t rawB[sizeof(ser::bin_stream)];
		memset(rawA, 0xAA, sizeof(rawA));
		memset(rawB, 0x55, sizeof(rawB));

		auto* pStreamA = new (rawA) ser::bin_stream();
		auto* pStreamB = new (rawB) ser::bin_stream();

		auto writePattern = [](ser::bin_stream& s) {
			const uint8_t b0 = 0x11;
			const uint32_t u32 = 0x22334455U;
			const uint8_t b1 = 0x66;
			const uint64_t u64 = 0x0102030405060708ULL;
			const char chars[5] = {'h', 'e', 'l', 'l', 'o'};
			s.save_raw(&b0, sizeof(b0), ser::serialization_type_id::u8);
			s.save_raw(&u32, sizeof(u32), ser::serialization_type_id::u32);
			s.save_raw(&b1, sizeof(b1), ser::serialization_type_id::u8);
			s.save_raw(&u64, sizeof(u64), ser::serialization_type_id::u64);
			s.save_raw(chars, sizeof(chars), ser::serialization_type_id::c8);

			// Cross the 128-byte inline storage boundary with an unaligned 64-bit write.
			uint8_t padBlock[110]{};
			GAIA_FOR(110) padBlock[i] = (uint8_t)(i + 1U);
			s.save_raw(padBlock, sizeof(padBlock), ser::serialization_type_id::c8);
			s.save_raw(&u64, sizeof(u64), ser::serialization_type_id::u64);
		};

		writePattern(*pStreamA);
		writePattern(*pStreamB);

		CHECK(pStreamA->bytes() == pStreamB->bytes());
		CHECK(pStreamA->bytes() > 128U);
		if (pStreamA->bytes() == pStreamB->bytes() && pStreamA->bytes() > 128U) {
			CHECK(memcmp(pStreamA->data(), pStreamB->data(), pStreamA->bytes()) == 0);

			const auto* bytes = (const uint8_t*)pStreamA->data();
			// Bytes [1..3] align u32 at offset 4.
			CHECK(bytes[1] == 0);
			CHECK(bytes[2] == 0);
			CHECK(bytes[3] == 0);
			// Bytes [9..15] align u64 at offset 16.
			for (uint32_t i = 9; i < 16; ++i)
				CHECK(bytes[i] == 0);
			// Trailing alignment padding before the heap-crossing u64 must also be zero.
			const uint32_t u64Start = pStreamA->bytes() - (uint32_t)sizeof(uint64_t);
			const uint32_t prePadStart = 16U + (uint32_t)sizeof(uint64_t) + 5U + 110U;
			CHECK(u64Start > prePadStart);
			for (uint32_t i = prePadStart; i < u64Start; ++i)
				CHECK(bytes[i] == 0);
		}

		pStreamB->~bin_stream();
		pStreamA->~bin_stream();
	}

	SUBCASE("zero-sized aligned save_raw, backward seek, and forward seek zero skipped bytes") {
		ser::bin_stream s;
		const uint8_t marker = 0x7FU;
		s.save_raw(&marker, sizeof(marker), ser::serialization_type_id::u8);
		s.save_raw(nullptr, 0, ser::serialization_type_id::u32);
		CHECK(s.tell() == 4U);
		CHECK(s.bytes() == 4U);
		const auto* bytes = (const uint8_t*)s.data();
		CHECK(bytes[0] == 0x7FU);
		CHECK(bytes[1] == 0U);
		CHECK(bytes[2] == 0U);
		CHECK(bytes[3] == 0U);

		s.seek(0);
		uint8_t outMarker = 0;
		s.load_raw(&outMarker, sizeof(outMarker), ser::serialization_type_id::u8);
		s.load_raw(nullptr, 0, ser::serialization_type_id::u32);
		CHECK_FALSE(s.failed());
		CHECK(outMarker == 0x7FU);
		CHECK(s.tell() == 4U);

		// Backward seek into dirty bytes must zero newly created alignment padding.
		ser::bin_stream bs;
		const uint8_t dirty[16] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x11, 0x22,
															 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0x00};
		bs.save_raw(dirty, sizeof(dirty), ser::serialization_type_id::c8);
		bs.seek(1);
		const uint32_t val = 0x12345678U;
		bs.save_raw(&val, sizeof(val), ser::serialization_type_id::u32);
		const auto* bsBytes = (const uint8_t*)bs.data();
		CHECK(bsBytes[0] == 0xAAU);
		CHECK(bsBytes[1] == 0U);
		CHECK(bsBytes[2] == 0U);
		CHECK(bsBytes[3] == 0U);

		// Forward seek and resize on ser_buffer_binary must zero gap/grown bytes.
		alignas(ser::ser_buffer_binary) uint8_t rawBuf[sizeof(ser::ser_buffer_binary)];
		memset(rawBuf, 0xCC, sizeof(rawBuf));
		auto* pBuf = new (rawBuf) ser::ser_buffer_binary();
		pBuf->seek(6);
		pBuf->save((uint16_t)0xABCDU);
		CHECK(pBuf->bytes() == 8U);
		const auto* bufBytes = pBuf->data();
		GAIA_FOR(6) CHECK(bufBytes[i] == 0U);
		pBuf->resize(16);
		CHECK(pBuf->bytes() == 16U);
		for (uint32_t i = 8; i < 16; ++i)
			CHECK(bufBytes[i] == 0U);
		pBuf->~ser_buffer_binary();
	}

	SUBCASE("World::save and World::save_json snapshots are deterministic across dirty memory") {
		ecs::World w;
		(void)w.add<Position>();
		const auto e0 = w.add();
		const auto e1 = w.add();
		w.name(e0, "alpha");
		w.alias(e0, "a");
		w.add<Position>(e0, {1.0f, 2.0f, 3.0f});
		w.name(e1, "beta_name");
		w.add<Position>(e1, {4.0f, 5.0f, 6.0f});
		w.del(e1);

		alignas(ser::bin_stream) uint8_t rawA[sizeof(ser::bin_stream)];
		alignas(ser::bin_stream) uint8_t rawB[sizeof(ser::bin_stream)];
		memset(rawA, 0xAA, sizeof(rawA));
		memset(rawB, 0x55, sizeof(rawB));
		auto* pStreamA = new (rawA) ser::bin_stream();
		auto* pStreamB = new (rawB) ser::bin_stream();

		const auto flags = ser::JsonSaveFlags::Default;
		w.set_serializer(*pStreamA);
		w.save();
		poison_stack_frame(0xAA);
		bool okA = false;
		const auto jsonA = w.save_json(okA, flags);

		w.set_serializer(*pStreamB);
		w.save();
		poison_stack_frame(0x55);
		bool okB = false;
		const auto jsonB = w.save_json(okB, flags);

		CHECK(okA);
		CHECK(okB);
		CHECK(pStreamA->bytes() == pStreamB->bytes());
		if (pStreamA->bytes() == pStreamB->bytes())
			CHECK(memcmp(pStreamA->data(), pStreamB->data(), pStreamA->bytes()) == 0);
		CHECK(jsonA == jsonB);

		ecs::World loaded;
		(void)loaded.add<Position>();
		ser::JsonDiagnostics diag;
		CHECK(loaded.load_json(jsonA, diag));
		const auto loadedAlpha = loaded.get("alpha");
		CHECK(loaded.valid(loadedAlpha));
		CHECK(loaded.get<Position>(loadedAlpha).x == doctest::Approx(1.0f));
		CHECK(loaded.get("beta_name") == ecs::EntityBad);

		pStreamB->~bin_stream();
		pStreamA->~bin_stream();
	}
}

namespace {
	struct NonTrivialWithCArrays {
		float v[3]{};
		float m[2][2]{};
		cnt::darray<uint8_t> chunks[2];
		cnt::darray<uint32_t> ids;
	};
} // namespace

TEST_CASE("Serialization - automatic serialization of non-trivial structs with C-array members") {
	auto makeSample = []() {
		NonTrivialWithCArrays s;
		s.v[0] = 1.25f;
		s.v[1] = -2.5f;
		s.v[2] = 3.75f;
		s.m[0][0] = 10.0f;
		s.m[0][1] = 20.0f;
		s.m[1][0] = 30.0f;
		s.m[1][1] = 40.0f;
		s.chunks[0].push_back(0xAAU);
		s.chunks[0].push_back(0xBBU);
		s.chunks[1].push_back(0xCCU);
		s.ids.push_back(12345U);
		s.ids.push_back(67890U);
		return s;
	};

	auto verifyEqual = [](const NonTrivialWithCArrays& dst, const NonTrivialWithCArrays& src) {
		GAIA_FOR(3) CHECK(dst.v[i] == doctest::Approx(src.v[i]));
		GAIA_FOR(2) GAIA_FOR_(2, j) CHECK(dst.m[i][j] == doctest::Approx(src.m[i][j]));
		GAIA_FOR(2) {
			CHECK(dst.chunks[i].size() == src.chunks[i].size());
			if (dst.chunks[i].size() == src.chunks[i].size()) {
				GAIA_FOR_(dst.chunks[i].size(), j) CHECK(dst.chunks[i][j] == src.chunks[i][j]);
			}
		}
		CHECK(dst.ids.size() == src.ids.size());
		if (dst.ids.size() == src.ids.size()) {
			GAIA_FOR(dst.ids.size()) CHECK(dst.ids[i] == src.ids[i]);
		}
	};

	const auto src = makeSample();

	SUBCASE("bin_stream round-trip") {
		ser::bin_stream bs;
		bs.save(src);
		CHECK_FALSE(bs.failed());

		NonTrivialWithCArrays dst;
		bs.seek(0);
		bs.load(dst);
		CHECK_FALSE(bs.failed());
		verifyEqual(dst, src);
	}

	SUBCASE("ser_buffer_binary compile-time and runtime serializer round-trip") {
		ser::ser_buffer_binary buf;
		ser::save(buf, src);
		CHECK_FALSE(buf.failed());

		NonTrivialWithCArrays dstCt;
		buf.seek(0);
		ser::load(buf, dstCt);
		CHECK_FALSE(buf.failed());
		verifyEqual(dstCt, src);

		ser::ser_buffer_binary rtBuf;
		auto rtSer = ser::make_serializer(rtBuf);
		rtSer.save(src);
		CHECK_FALSE(rtSer.failed());

		NonTrivialWithCArrays dstRt;
		rtSer.seek(0);
		rtSer.load(dstRt);
		CHECK_FALSE(rtSer.failed());
		verifyEqual(dstRt, src);
	}

	SUBCASE("truncated stream fails cleanly while loading C-array members") {
		ser::ser_buffer_binary buf;
		ser::save(buf, src);
		const uint32_t truncatedBytes = buf.bytes() / 2U;
		ser::ser_buffer_binary shortBuf;
		shortBuf.save_raw(buf.data(), truncatedBytes, ser::serialization_type_id::data_and_size);
		shortBuf.seek(0);

		NonTrivialWithCArrays dst;
		ser::load(shortBuf, dst);
		CHECK(shortBuf.failed());
	}

	SUBCASE("World save and load round-trip") {
		ecs::World w;
		(void)w.add<NonTrivialWithCArrays>();
		const auto e = w.add();
		w.add<NonTrivialWithCArrays>(e);
		w.set<NonTrivialWithCArrays>(e) = src;

		ser::ser_buffer_binary buf;
		w.set_serializer(buf);
		w.save();
		CHECK_FALSE(buf.failed());

		ecs::World loaded;
		(void)loaded.add<NonTrivialWithCArrays>();
		buf.seek(0);
		loaded.set_serializer(buf);
		CHECK(loaded.load());
		CHECK(loaded.valid(e));
		CHECK(loaded.has<NonTrivialWithCArrays>(e));
		if (loaded.valid(e) && loaded.has<NonTrivialWithCArrays>(e))
			verifyEqual(loaded.get<NonTrivialWithCArrays>(e), src);
	}
}

namespace {
	struct IncompleteForTypeId;
	enum class Char16Enum : char16_t { A = u'A' };
	enum class LongEnum : long { A = 1L };
	enum class LongLongEnum : long long { A = 1LL };
	enum class SizeTEnum : size_t { A = 1U };
} // namespace

TEST_CASE("Serialization - type_id and int_kind_id classify all standard integral and character types") {
	using ser::int_kind_id;
	using ser::is_flt_kind_id;
	using ser::is_int_kind_id;
	using ser::serialization_type_id;
	using ser::type_id;

	static_assert(is_int_kind_id<bool>::value);
	static_assert(is_int_kind_id<char>::value);
	static_assert(is_int_kind_id<signed char>::value);
	static_assert(is_int_kind_id<unsigned char>::value);
	static_assert(is_int_kind_id<char16_t>::value);
	static_assert(is_int_kind_id<char32_t>::value);
	static_assert(is_int_kind_id<wchar_t>::value);
	static_assert(is_int_kind_id<short>::value);
	static_assert(is_int_kind_id<unsigned short>::value);
	static_assert(is_int_kind_id<int>::value);
	static_assert(is_int_kind_id<unsigned int>::value);
	static_assert(is_int_kind_id<long>::value);
	static_assert(is_int_kind_id<unsigned long>::value);
	static_assert(is_int_kind_id<long long>::value);
	static_assert(is_int_kind_id<unsigned long long>::value);
	static_assert(is_int_kind_id<size_t>::value);
	static_assert(is_int_kind_id<ptrdiff_t>::value);
	static_assert(is_int_kind_id<const uint32_t>::value);
	static_assert(!is_int_kind_id<void>::value);
	static_assert(!is_int_kind_id<IncompleteForTypeId>::value);
	static_assert(!is_int_kind_id<float>::value);
	static_assert(!is_int_kind_id<int*>::value);

	static_assert(is_flt_kind_id<float>::value);
	static_assert(is_flt_kind_id<const double>::value);
	static_assert(!is_flt_kind_id<int>::value);

	static_assert(type_id<bool>() == serialization_type_id::b);
	static_assert(type_id<char>() == serialization_type_id::s8);
	static_assert(type_id<signed char>() == serialization_type_id::s8);
	static_assert(type_id<unsigned char>() == serialization_type_id::u8);
	static_assert(type_id<char16_t>() == serialization_type_id::c16);
	static_assert(type_id<char32_t>() == serialization_type_id::c32);
	static_assert(type_id<const char16_t>() == serialization_type_id::c16);
	static_assert(type_id<const char32_t>() == serialization_type_id::c32);
	static_assert(
			type_id<wchar_t>() == (sizeof(wchar_t) == 1
																 ? serialization_type_id::c8
																 : (sizeof(wchar_t) == 2 ? serialization_type_id::c16 : serialization_type_id::c32)));
#if defined(__cpp_char8_t)
	static_assert(is_int_kind_id<char8_t>::value);
	static_assert(type_id<char8_t>() == serialization_type_id::c8);
#endif

	static_assert(type_id<long>() == (sizeof(long) == 4 ? serialization_type_id::s32 : serialization_type_id::s64));
	static_assert(
			type_id<unsigned long>() ==
			(sizeof(unsigned long) == 4 ? serialization_type_id::u32 : serialization_type_id::u64));
	static_assert(type_id<long long>() == serialization_type_id::s64);
	static_assert(type_id<unsigned long long>() == serialization_type_id::u64);
	static_assert(
			int_kind_id<size_t>() == (sizeof(size_t) == 4 ? serialization_type_id::u32 : serialization_type_id::u64));
	static_assert(type_id<size_t>() == (sizeof(size_t) == 4 ? serialization_type_id::u32 : serialization_type_id::u64));
	static_assert(
			type_id<ptrdiff_t>() == (sizeof(ptrdiff_t) == 4 ? serialization_type_id::s32 : serialization_type_id::s64));

	static_assert(type_id<Char16Enum>() == serialization_type_id::c16);
	static_assert(type_id<LongEnum>() == (sizeof(long) == 4 ? serialization_type_id::s32 : serialization_type_id::s64));
	static_assert(type_id<LongLongEnum>() == serialization_type_id::s64);
	static_assert(
			type_id<SizeTEnum>() == (sizeof(size_t) == 4 ? serialization_type_id::u32 : serialization_type_id::u64));
	static_assert(type_id<const float>() == serialization_type_id::f32);
	static_assert(type_id<const double>() == serialization_type_id::f64);

	SUBCASE("serialization round-trip for wide characters and platform-width integers") {
		const char16_t srcC16 = u'\u03A9';
		const char32_t srcC32 = U'\U0001F600';
		const wchar_t srcW = L'Z';
		const long srcL = -123456789L;
		const unsigned long srcUL = 987654321UL;
		const long long srcLL = -9876543210123LL;
		const unsigned long long srcULL = 12345678901234ULL;
		const size_t srcSz = 424242U;

		ser::bin_stream bs;
		auto rt = ser::make_serializer(bs);
		rt.save(srcC16);
		rt.save(srcC32);
		rt.save(srcW);
		rt.save(srcL);
		rt.save(srcUL);
		rt.save(srcLL);
		rt.save(srcULL);
		rt.save(srcSz);
		CHECK_FALSE(rt.failed());

		char16_t dstC16 = 0;
		char32_t dstC32 = 0;
		wchar_t dstW = 0;
		long dstL = 0;
		unsigned long dstUL = 0;
		long long dstLL = 0;
		unsigned long long dstULL = 0;
		size_t dstSz = 0;

		rt.seek(0);
		rt.load(dstC16);
		rt.load(dstC32);
		rt.load(dstW);
		rt.load(dstL);
		rt.load(dstUL);
		rt.load(dstLL);
		rt.load(dstULL);
		rt.load(dstSz);
		CHECK_FALSE(rt.failed());

		CHECK(dstC16 == srcC16);
		CHECK(dstC32 == srcC32);
		CHECK(dstW == srcW);
		CHECK(dstL == srcL);
		CHECK(dstUL == srcUL);
		CHECK(dstLL == srcLL);
		CHECK(dstULL == srcULL);
		CHECK(dstSz == srcSz);
	}
}

struct RegMoveOnlySerItem {
	int value = 0;
	RegMoveOnlySerItem() = default;
	explicit RegMoveOnlySerItem(int v): value(v) {}
	RegMoveOnlySerItem(const RegMoveOnlySerItem&) = delete;
	RegMoveOnlySerItem& operator=(const RegMoveOnlySerItem&) = delete;
	RegMoveOnlySerItem(RegMoveOnlySerItem&&) noexcept = default;
	RegMoveOnlySerItem& operator=(RegMoveOnlySerItem&&) noexcept = default;
	template <typename S>
	void save(S& s) const {
		ser::save(s, value);
	}
	template <typename S>
	void load(S& s) {
		ser::load(s, value);
	}
};

TEST_CASE("Serialization - is_trivially_serializable rejects pointers and views") {
	static_assert(!ser::is_trivially_serializable<int*>::value);
	static_assert(!ser::is_trivially_serializable<const char*>::value);
	static_assert(!ser::is_trivially_serializable<std::nullptr_t>::value);
	static_assert(!ser::is_trivially_serializable<std::span<int>>::value);
	static_assert(!ser::is_trivially_serializable<std::string_view>::value);
	static_assert(!ser::is_trivially_serializable<util::str_view>::value);
	static_assert(ser::is_trivially_serializable<Position>::value);
	CHECK(true);
}

TEST_CASE("Serialization - min_serialized_size rejects truncated aggregate count") {
	struct NonTrivialAgg {
		int id = 0;
		cnt::darray<uint32_t> items;
	};
	constexpr uint32_t minBytes = ser::detail::min_serialized_size<ser::ser_buffer_binary, NonTrivialAgg>();
	CHECK(minBytes >= sizeof(int));

	// Crafted buffer claiming 1'000'000 NonTrivialAgg elements in 8 bytes must fail bounds check without huge allocation
	ser::ser_buffer_binary badBuf;
	const uint32_t hugeCount = 1000000U;
	ser::save(badBuf, hugeCount);
	badBuf.seek(0);
	cnt::darray<NonTrivialAgg> outAggs;
	ser::load(badBuf, outAggs);
	CHECK(badBuf.failed());
	CHECK(outAggs.empty());
}

TEST_CASE("Serialization - move-only container load") {
	cnt::darray<RegMoveOnlySerItem> srcItems;
	srcItems.push_back(RegMoveOnlySerItem(11));
	srcItems.push_back(RegMoveOnlySerItem(22));
	ser::ser_buffer_binary moBuf;
	ser::save(moBuf, srcItems);
	moBuf.seek(0);
	cnt::darray<RegMoveOnlySerItem> dstItems;
	ser::load(moBuf, dstItems);
	CHECK_FALSE(moBuf.failed());
	CHECK(dstItems.size() == 2);
	CHECK(dstItems[0].value == 11);
	CHECK(dstItems[1].value == 22);
}

TEST_CASE("Serialization - ser_rt::save_raw skips writes after failure") {
	ser::bin_stream bs;
	auto rt = ser::make_serializer(bs);
	rt.fail();
	const uint32_t beforeBytes = bs.bytes();
	const uint32_t payload = 42;
	rt.save_raw(&payload, sizeof(payload), ser::serialization_type_id::u32);
	CHECK(rt.failed());
	CHECK(bs.bytes() == beforeBytes);
}

TEST_CASE("Serialization - JSON whitespace follows RFC 8259") {
	const char* rfcWs = " \t\r\n\v123";
	ser::ser_json jp(rfcWs, 8);
	jp.ws();
	CHECK(jp.peek() == '\v');
}

TEST_CASE("World JSON - name validation and alias lookup") {
	TestWorld twld;
	(void)wld.add<Position>();

	// Register an entity with alias "shared_label" (not its name)
	const auto aliasOwner = wld.add();
	wld.alias(aliasOwner, "shared_label");

	// Semantic JSON with:
	// 1. Entity named "shared_label" (should NOT collide with alias on aliasOwner)
	// 2. Entity with dotted name "bad.name" (must warn, not assert)
	constexpr char semanticJson[] = R"({
		"format": 1,
		"archetypes": [
			{
				"entities": [
					{ "entity": { "name": "shared_label" }, "components": { "Position": { "$raw": [0,0,128,63, 0,0,0,64, 0,0,64,64] } } },
					{ "entity": { "name": "bad.name" }, "components": { "Position": { "$raw": [0,0,128,63, 0,0,0,64, 0,0,64,64] } } }
				]
			}
		]
	})";
	ser::JsonDiagnostics diag;
	CHECK(wld.load_json(util::str_view(semanticJson), diag));
	CHECK_FALSE(diag.hasErrors);
	bool sawInvalidNameWarn = false;
	bool sawDupNameWarn = false;
	for (const auto& issue: diag.items) {
		if (issue.reason == ser::JsonDiagReason::InvalidJson && issue.path == "entity.name")
			sawInvalidNameWarn = true;
		if (issue.reason == ser::JsonDiagReason::DuplicateEntityName)
			sawDupNameWarn = true;
	}
	CHECK(sawInvalidNameWarn);
	CHECK_FALSE(sawDupNameWarn);
}

TEST_CASE("World JSON - invalid entity entry diagnostic path") {
	TestWorld twld;
	constexpr char badEntryJson[] = R"({
		"format": 1,
		"archetypes": [
			{ "entities": [ 123 ] }
		]
	})";
	ser::JsonDiagnostics diag;
	CHECK_FALSE(wld.load_json(util::str_view(badEntryJson), diag));
	CHECK(diag.hasErrors);
	bool sawEntitiesPath = false;
	for (const auto& issue: diag.items) {
		if (issue.path == "entities")
			sawEntitiesPath = true;
	}
	CHECK(sawEntitiesPath);
}

TEST_CASE("World JSON - patch_comp_json pointer index and empty char") {
	TestWorld twld;
	struct PatchEdgeComp {
		float values[2];
		char ch;
	};
	const ecs::RuntimeFieldInit fields[] = {
			{util::str_view("values"), ecs::F32, (uint32_t)offsetof(PatchEdgeComp, values), 2},
			{util::str_view("ch"), ecs::Char8, (uint32_t)offsetof(PatchEdgeComp, ch), 0},
	};
	ecs::RuntimeTypeDesc typeDesc{};
	typeDesc.fields = fields;
	typeDesc.fieldCount = 2;
	const auto& patchComp = wld.add<PatchEdgeComp>(typeDesc);

	const auto pe = wld.add();
	wld.add<PatchEdgeComp>(pe, {{1.0f, 2.0f}, 'A'});

	ser::JsonDiagnostics diag;
	CHECK_FALSE(wld.patch_comp_json(pe, patchComp.entity, "/values/01", "9.0", diag));
	CHECK(diag.hasErrors);
	CHECK(wld.get<PatchEdgeComp>(pe).values[1] == 2.0f);

	diag.clear();
	CHECK(wld.patch_comp_json(pe, patchComp.entity, "/ch", "\"\"", diag));
	CHECK_FALSE(diag.has_issues());
	CHECK(wld.get<PatchEdgeComp>(pe).ch == '\0');
}

TEST_CASE("Serialization - is_trivially_serializable strips cv-qualifiers") {
	static_assert(!ser::is_trivially_serializable<const std::span<int>>::value);
	static_assert(!ser::is_trivially_serializable<volatile std::span<int>>::value);
	static_assert(!ser::is_trivially_serializable<const std::string_view>::value);
	static_assert(!ser::is_trivially_serializable<const util::str_view>::value);
	static_assert(ser::is_trivially_serializable<const uint32_t>::value);
	CHECK_FALSE(ser::is_trivially_serializable<const std::span<int>>::value);
	CHECK_FALSE(ser::is_trivially_serializable<const util::str_view>::value);
}

namespace {
	struct MoveOnlyPayload {
		uint32_t v = 0;
		MoveOnlyPayload() = default;
		explicit MoveOnlyPayload(uint32_t val): v(val) {}
		MoveOnlyPayload(const MoveOnlyPayload&) = delete;
		MoveOnlyPayload& operator=(const MoveOnlyPayload&) = delete;
		MoveOnlyPayload(MoveOnlyPayload&&) noexcept = default;
		MoveOnlyPayload& operator=(MoveOnlyPayload&&) noexcept = default;

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(v);
		}
		template <typename Serializer>
		void load(Serializer& s) {
			s.load(v);
		}
	};

	struct MoveOnlyAggregate {
		MoveOnlyPayload payload;
		uint32_t tag = 0;
	};
} // namespace

TEST_CASE("Serialization - min_serialized_size handles non-copyable aggregates") {
	ser::bin_stream s;
	MoveOnlyAggregate src{MoveOnlyPayload(77U), 99U};
	ser::save(s, src);
	s.seek(0);

	MoveOnlyAggregate dst{};
	ser::load(s, dst);
	CHECK_FALSE(s.failed());
	CHECK(dst.payload.v == 77U);
	CHECK(dst.tag == 99U);
}

namespace {
	struct MoveOnlyElem {
		uint32_t v = 0;
		MoveOnlyElem() = default;
		explicit MoveOnlyElem(uint32_t val): v(val) {}
		MoveOnlyElem(const MoveOnlyElem&) = delete;
		MoveOnlyElem& operator=(const MoveOnlyElem&) = delete;
		MoveOnlyElem(MoveOnlyElem&&) noexcept = default;
		MoveOnlyElem& operator=(MoveOnlyElem&&) noexcept = default;

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(v);
		}
		template <typename Serializer>
		void load(Serializer& s) {
			s.load(v);
		}
	};
} // namespace

TEST_CASE("Serialization - load_dispatch loads non-resizable move-only elements") {
	cnt::sarray<MoveOnlyElem, 2> src;
	src[0] = MoveOnlyElem(11U);
	src[1] = MoveOnlyElem(22U);

	ser::bin_stream s;
	ser::save(s, src);
	s.seek(0);

	cnt::sarray<MoveOnlyElem, 2> dst;
	ser::load(s, dst);
	CHECK_FALSE(s.failed());
	CHECK(dst[0].v == 11U);
	CHECK(dst[1].v == 22U);
}

TEST_CASE("Serialization - ser_buffer_binary ignores writes after failure") {
	ser::ser_buffer_binary buf;
	uint32_t out = 0;
	buf.load(out);
	CHECK(buf.failed());
	CHECK(buf.bytes() == 0);

	const uint32_t val = 1234U;
	buf.save(val);
	buf.save_raw(&val, sizeof(val), ser::serialization_type_id::u32);
	CHECK(buf.failed());
	CHECK(buf.bytes() == 0);
	CHECK(buf.tell() == 0);
}

TEST_CASE("Serialization - ser_buffer_binary and ser::bytes handle non-trivial types") {
	cnt::darray<uint32_t> src;
	src.push_back(10U);
	src.push_back(20U);
	src.push_back(30U);

	ser::ser_buffer_binary buf;
	buf.save(src);
	CHECK_FALSE(buf.failed());
	CHECK(buf.bytes() == ser::bytes(src));

	buf.seek(0);
	cnt::darray<uint32_t> dst;
	buf.load(dst);
	CHECK_FALSE(buf.failed());
	CHECK(dst.size() == 3);
	CHECK(dst[0] == 10U);
	CHECK(dst[1] == 20U);
	CHECK(dst[2] == 30U);
}

TEST_CASE("Serialization - runtime JSON vector error diagnostics and unnamed sparse tags") {
	TestWorld twld;
	const ecs::RuntimeSequenceAdapter adapter{
			nullptr,
			[](void*, const ecs::RuntimeSequenceScope& scope, uint32_t& count) {
				const auto* value = (const RuntimeFloatVector*)scope.data;
				if (value == nullptr)
					return false;
				count = (uint32_t)value->values.size();
				return true;
			},
			[](void*, const ecs::RuntimeSequenceScope& scope, uint32_t index, ecs::RuntimeSequenceElement& out) {
				const auto* value = (const RuntimeFloatVector*)scope.data;
				if (value == nullptr || index >= value->values.size())
					return false;
				out.type = ecs::F32;
				out.data = &value->values[index];
				if (scope.mutData != nullptr)
					out.mutData = &((RuntimeFloatVector*)scope.mutData)->values[index];
				out.size = sizeof(float);
				return true;
			},
			[](void*, ecs::RuntimeSequenceScope& scope, uint32_t newSize) {
				auto* value = (RuntimeFloatVector*)scope.mutData;
				if (value == nullptr)
					return false;
				value->values.resize(newSize);
				return true;
			},
			nullptr};

	ecs::RuntimeTypeDesc schema{};
	schema.typeKind = ecs::RuntimeTypeKind::Vector;
	schema.elementType = ecs::F32;
	schema.sequenceAdapter = &adapter;
	const auto& vecItem = wld.add<RuntimeFloatVector>(schema);
	const auto e = wld.add();
	RuntimeFloatVector v{};
	v.values.push_back(42.5f);
	wld.add<RuntimeFloatVector>(e, v);

	// Non-array JSON payload in load_json reports InvalidJson.
	bool vecSaveOk = false;
	const auto validJson = wld.save_json(vecSaveOk, ser::JsonSaveFlags::RawFallback);
	CHECK(vecSaveOk);
	const std::string_view validView(validJson.data(), validJson.size());
	const size_t arrStart = validView.find("[42.5]");
	const size_t arrEnd = arrStart != std::string_view::npos ? arrStart + 5 : std::string_view::npos;
	CHECK(arrStart != std::string_view::npos);
	CHECK(arrEnd != std::string_view::npos);
	if (arrStart != std::string_view::npos && arrEnd != std::string_view::npos) {
		cnt::darray<char> badJson;
		GAIA_FOR((uint32_t)arrStart) badJson.push_back(validView[i]);
		badJson.push_back('1');
		badJson.push_back('2');
		badJson.push_back('3');
		for (size_t i = arrEnd + 1; i < validView.size(); ++i)
			badJson.push_back(validView[i]);

		TestWorld dstTwld;
		(void)dstTwld.m_w.add<RuntimeFloatVector>(schema);
		ser::JsonDiagnostics diag;
		CHECK_FALSE(dstTwld.m_w.load_json(util::str_view(badJson.data(), badJson.size()), diag));
		bool sawInvalidJson = false;
		for (const auto& item: diag.items) {
			if (item.reason == ser::JsonDiagReason::InvalidJson)
				sawInvalidJson = true;
		}
		CHECK(sawInvalidJson);
	}

	// Direct EOF and malformed array inputs classify as InvalidJson (never FieldOutOfBounds or UB peek).
	{
		ser::ser_json eofReader("");
		ser::JsonDiagnostics diag;
		ser::RuntimeJsonPolicy policy{};
		bool ok = true;
		ecs::detail::RuntimeJsonReadContext ctx{&wld.comp_cache(), eofReader, diag, policy, ok};
		RuntimeFloatVector target{};
		CHECK_FALSE(
				ecs::detail::read_runtime_json_vector(
						ctx, vecItem, vecItem.entity, (uint8_t*)&target, sizeof(target), util::str_view("$"), 0));
		CHECK_FALSE(ok);
		CHECK_FALSE(diag.items.empty());
		if (!diag.items.empty())
			CHECK(diag.items[0].reason == ser::JsonDiagReason::InvalidJson);
	}
	{
		ser::ser_json badArrReader("[1.0, ");
		ser::JsonDiagnostics diag;
		ser::RuntimeJsonPolicy policy{};
		bool ok = true;
		ecs::detail::RuntimeJsonReadContext ctx{&wld.comp_cache(), badArrReader, diag, policy, ok};
		RuntimeFloatVector target{};
		CHECK_FALSE(
				ecs::detail::read_runtime_json_vector(
						ctx, vecItem, vecItem.entity, (uint8_t*)&target, sizeof(target), util::str_view("$"), 0));
		CHECK_FALSE(ok);
		CHECK_FALSE(diag.items.empty());
		if (!diag.items.empty())
			CHECK(diag.items[0].reason == ser::JsonDiagReason::InvalidJson);
	}

	// Unnamed non-fragmenting sparse tag matches archetype unnamed tag save_json return status.
	const auto unnamedSparseTag = wld.add();
	wld.add(unnamedSparseTag, ecs::DontFragment);
	const auto eTag = wld.add();
	wld.add(eTag, unnamedSparseTag);

	bool saveOk = false;
	const auto jsonText = wld.save_json(saveOk, ser::JsonSaveFlags::RawFallback);
	CHECK(saveOk);
	CHECK_FALSE(jsonText.empty());
}

TEST_CASE("Serialization - World::load rejects corrupted name and alias metadata") {
	auto findBytes = [](const char* data, uint32_t size, const char* needle, uint32_t needleLen) -> uint32_t {
		if (needleLen == 0 || size < needleLen)
			return BadIndex;
		for (uint32_t i = 0; i + needleLen <= size; ++i) {
			if (memcmp(data + i, needle, needleLen) == 0)
				return i;
		}
		return BadIndex;
	};

	TestWorld srcTwld;
	const auto e = srcTwld.m_w.add();
	srcTwld.m_w.name(e, "ValidNameX");
	srcTwld.m_w.alias(e, "ValidAlias");

	ser::bin_stream saved;
	srcTwld.m_w.set_serializer(ser::make_serializer(saved));
	srcTwld.m_w.save();

	// 1. Corrupted owned name containing '.' must fail cleanly without asserting.
	{
		ser::bin_stream badStream;
		badStream.save_raw(saved.data(), saved.bytes(), ser::serialization_type_id::c8);
		const uint32_t off = findBytes(badStream.data(), badStream.bytes(), "ValidNameX", 10);
		CHECK(off != BadIndex);
		if (off != BadIndex) {
			const_cast<char*>(badStream.data())[off + 5] = '.';
			badStream.seek(0);
			TestWorld dstTwld;
			CHECK_FALSE(dstTwld.m_w.load(badStream));
		}
	}

	// 2. Corrupted alias containing '.' must fail cleanly without asserting.
	{
		ser::bin_stream badStream;
		badStream.save_raw(saved.data(), saved.bytes(), ser::serialization_type_id::c8);
		const uint32_t off = findBytes(badStream.data(), badStream.bytes(), "ValidAlias", 10);
		CHECK(off != BadIndex);
		if (off != BadIndex) {
			const_cast<char*>(badStream.data())[off + 5] = '.';
			badStream.seek(0);
			TestWorld dstTwld;
			CHECK_FALSE(dstTwld.m_w.load(badStream));
		}
	}

	// 3. Corrupted nameStorageKind == 2 on a non-component entity must fail cleanly instead of crashing.
	{
		ser::bin_stream badStream;
		badStream.save_raw(saved.data(), saved.bytes(), ser::serialization_type_id::c8);
		const uint32_t off = findBytes(badStream.data(), badStream.bytes(), "ValidNameX", 10);
		CHECK(off != BadIndex);
		// Layout before owned name bytes in version 7: [uint8_t nameStorageKind=1][pad to 4][uint32_t len=10][bytes...]
		if (off != BadIndex && off >= 8) {
			auto* raw = const_cast<char*>(badStream.data());
			// Locate the uint32_t len == 10 immediately preceding the string bytes, then the storage kind byte before it.
			uint32_t lenOff = off - 4;
			uint32_t kindOff = lenOff - 1;
			while (kindOff > 0 && raw[kindOff] == 0)
				--kindOff;
			if (raw[kindOff] == 1) {
				raw[kindOff] = 2;
				badStream.seek(0);
				TestWorld dstTwld;
				CHECK_FALSE(dstTwld.m_w.load(badStream));
			}
		}
	}
}

TEST_CASE("Serialization - is_flt_kind_id and type_id handle long double") {
	static_assert(ser::is_flt_kind_id<float>::value);
	static_assert(ser::is_flt_kind_id<const double>::value);
	static_assert(!ser::is_flt_kind_id<long double>::value);
	static_assert(ser::type_id<float>() == ser::serialization_type_id::f32);
	static_assert(ser::type_id<double>() == ser::serialization_type_id::f64);
	static_assert(ser::type_id<long double>() == ser::serialization_type_id::trivial_wrapper);

	ser::bin_stream s;
	const long double srcVal = 3.141592653589793238L;
	ser::save(s, srcVal);
	s.seek(0);

	long double dstVal = 0.0L;
	ser::load(s, dstVal);
	CHECK_FALSE(s.failed());
	CHECK(dstVal == srcVal);
}

TEST_CASE("Serialization - runtime_schema_hash cache invalidates on metadata and semantic changes") {
	TestWorld twld;

	const auto scopeA = wld.add();
	wld.name(scopeA, "SemScopeA");
	const auto scopeB = wld.add();
	wld.name(scopeB, "SemScopeB");
	const auto sem = wld.add();
	wld.name(sem, "Meters");
	wld.add(sem, ecs::Pair(ecs::ChildOf, scopeA));

	const ecs::RuntimeFieldInit fields[] = {
			{"value", ecs::F32, 0U, 0U, sem},
	};
	ecs::ComponentDesc desc{};
	desc.name = "SchemaHashCachedComp";
	desc.size = sizeof(float);
	desc.alig = alignof(float);
	desc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
	desc.runtimeType.fields = fields;
	desc.runtimeType.fieldCount = 1U;
	const auto compId = wld.add(desc).entity;

	const auto h0 = wld.runtime_schema_hash();
	CHECK(h0 != 0U);
	CHECK(wld.runtime_schema_hash() == h0);

	// Frozen read returns cached hash safely.
	{
		ecs::ExecScope scope(wld);
		CHECK(wld.runtime_schema_hash() == h0);
	}

	// Changing component path invalidates cache.
	CHECK(wld.path(compId, "Custom.SchemaHashCachedComp"));
	const auto h1 = wld.runtime_schema_hash();
	CHECK(h1 != h0);

	// Renaming semantic entity invalidates cache.
	wld.name(sem, "Centimeters");
	const auto h2 = wld.runtime_schema_hash();
	CHECK(h2 != h1);

	// Reparenting semantic entity invalidates cache.
	wld.del(sem, ecs::Pair(ecs::ChildOf, scopeA));
	wld.add(sem, ecs::Pair(ecs::ChildOf, scopeB));
	const auto h3 = wld.runtime_schema_hash();
	CHECK(h3 != h2);

	// Registering another component invalidates cache.
	(void)wld.add<Position>();
	const auto h4 = wld.runtime_schema_hash();
	CHECK(h4 != h3);

	// Deleting semantic entity invalidates cache.
	wld.del(sem);
	wld.update();
	const auto h5 = wld.runtime_schema_hash();
	CHECK(h5 != h4);

	// Cleanup resets scope path cache and invalidates the runtime schema hash cache.
	wld.cleanup();
	CHECK(wld.runtime_schema_hash() != h5);
}

TEST_CASE("Serialization - ser_json fast byte arrays, integer formatting, escaping, and skip_number") {
	// 1. value_int boundary values.
	{
		ser::ser_json w;
		w.begin_array();
		w.value_int((int64_t)0);
		w.value_int((int64_t)-1);
		w.value_int(std::numeric_limits<int64_t>::min());
		w.value_int(std::numeric_limits<int64_t>::max());
		w.value_int(std::numeric_limits<uint64_t>::max());
		w.end_array();
		CHECK(w.str() == "[0,-1,-9223372036854775808,9223372036854775807,18446744073709551615]");
	}

	// 2. value_byte_array + parse_json_byte_array round-trip across >256 bytes (staging boundary).
	{
		cnt::darray<uint8_t> src;
		src.reserve(515U);
		GAIA_FOR(515U) src.push_back((uint8_t)(i & 0xffU));

		ser::ser_json w;
		w.value_byte_array(src.data(), (uint32_t)src.size());

		ser::ser_buffer_binary parsed;
		ser::ser_json r(w.str().data(), w.str().size());
		CHECK(ser::detail::parse_json_byte_array(r, parsed));
		CHECK(parsed.bytes() == src.size());
		CHECK(memcmp(parsed.data(), src.data(), src.size()) == 0);

		// Empty byte array
		ser::ser_json wEmpty;
		wEmpty.value_byte_array(nullptr, 0U);
		CHECK(wEmpty.str() == "[]");
		ser::ser_buffer_binary parsedEmpty;
		ser::ser_json rEmpty(wEmpty.str().data(), wEmpty.str().size());
		CHECK(ser::detail::parse_json_byte_array(rEmpty, parsedEmpty));
		CHECK(parsedEmpty.bytes() == 0U);

		// Fallback forms & invalid forms
		ser::ser_buffer_binary parsedFallback;
		ser::ser_json rFallback("[0, 1.0, 2e2, 255]");
		CHECK(ser::detail::parse_json_byte_array(rFallback, parsedFallback));
		CHECK(parsedFallback.bytes() == 4U);
		CHECK(parsedFallback.data()[0] == 0U);
		CHECK(parsedFallback.data()[1] == 1U);
		CHECK(parsedFallback.data()[2] == 200U);
		CHECK(parsedFallback.data()[3] == 255U);

		const char* badInputs[] = {"[01]", "[256]", "[-1]", "[1.5]", "[1a]"};
		for (const char* bad: badInputs) {
			ser::ser_buffer_binary outBad;
			ser::ser_json rBad(bad, (uint32_t)strlen(bad));
			CHECK_FALSE(ser::detail::parse_json_byte_array(rBad, outBad));
		}
	}

	// 3. Chunked string escaping preserves all control and special characters.
	{
		const char raw[] = "plain_prefix\"quote\\slash\b\f\n\r\t\x01\x1fplain_suffix";
		ser::ser_json w;
		w.value_string(raw, (uint32_t)(sizeof(raw) - 1U));
		ser::ser_json r(w.str().data(), w.str().size());
		ser::json_str decoded;
		CHECK(r.parse_string(decoded));
		CHECK(decoded.size() == (uint32_t)(sizeof(raw) - 1U));
		CHECK(memcmp(decoded.data(), raw, decoded.size()) == 0);
	}

	// 4. skip_number enforces RFC 8259 syntax without strtod.
	{
		const char* validNums[] = {"0", "-0", "42", "-123.456", "1e10", "-2.5E-3"};
		for (const char* num: validNums) {
			ser::ser_json r(num, (uint32_t)strlen(num));
			CHECK(r.skip_value());
			CHECK(r.eof());
		}
		const char* invalidNums[] = {"01", "+1", ".5", "1.", "1e", "1e+", "NaN"};
		for (const char* num: invalidNums) {
			ser::ser_json r(num, (uint32_t)strlen(num));
			CHECK_FALSE(r.skip_value());
		}
	}
}

TEST_CASE("Serialization - binary save/load preserves aliases on enabled and disabled entities") {
	{
		TestWorld srcTwld;
		auto& src = srcTwld.m_w;
		(void)src.add<Position>();
		const auto e1 = src.add();
		src.add<Position>(e1, {1, 2, 3});

		ser::bin_stream s;
		src.set_serializer(s);
		src.save();

		TestWorld dstTwld;
		auto& dst = dstTwld.m_w;
		(void)dst.add<Position>();
		s.seek(0);
		CHECK(dst.load(s));
		CHECK(dst.alias(e1).empty());
	}

	{
		TestWorld srcTwld;
		auto& src = srcTwld.m_w;
		(void)src.add<Position>();
		const auto e1 = src.add();
		const auto e2 = src.add();
		const auto e3 = src.add();
		src.add<Position>(e1, {1, 2, 3});
		src.add<Position>(e2, {4, 5, 6});
		src.add<Position>(e3, {7, 8, 9});
		src.alias(e1, "FirstAlias");
		src.alias(e2, "DisabledAlias");
		src.enable(e2, false);
		src.name(e3, "NamedOnly");

		ser::bin_stream s;
		src.set_serializer(s);
		src.save();

		TestWorld dstTwld;
		auto& dst = dstTwld.m_w;
		(void)dst.add<Position>();
		s.seek(0);
		CHECK(dst.load(s));
		CHECK(dst.alias(e1) == "FirstAlias");
		CHECK(dst.alias(e2) == "DisabledAlias");
		CHECK_FALSE(dst.enabled(e2));
		CHECK(dst.alias(e3).empty());
		CHECK(dst.get("FirstAlias") == e1);
		CHECK(dst.get("DisabledAlias") == e2);
	}
}

#if GAIA_JSON_ENABLED
TEST_CASE("Serialization - JSON lazy diagnostic paths, root archetype slices, and escaped pointer patches") {
	struct InnerPair {
		float x;
		uint32_t count;
	};
	struct OuterComp {
		InnerPair items[2];
		float slashTilde;
	};

	auto register_outer = [](ecs::World& w) -> ecs::Entity {
		static const ecs::RuntimeFieldInit innerFields[] = {
				{"x", ecs::F32, (uint32_t)offsetof(InnerPair, x), 0},
				{"count", ecs::U32, (uint32_t)offsetof(InnerPair, count), 0},
		};
		ecs::ComponentDesc innerDesc{};
		innerDesc.name = "InnerPairDiag";
		innerDesc.size = sizeof(InnerPair);
		innerDesc.alig = alignof(InnerPair);
		innerDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		innerDesc.runtimeType.fields = innerFields;
		innerDesc.runtimeType.fieldCount = 2;
		const auto innerId = w.add(innerDesc).entity;

		const ecs::RuntimeFieldInit outerFields[] = {
				{"items", innerId, (uint32_t)offsetof(OuterComp, items), 2},
				{"a/b~c", ecs::F32, (uint32_t)offsetof(OuterComp, slashTilde), 0},
		};
		ecs::ComponentDesc outerDesc{};
		outerDesc.name = "OuterCompDiag";
		outerDesc.size = sizeof(OuterComp);
		outerDesc.alig = alignof(OuterComp);
		outerDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		outerDesc.runtimeType.fields = outerFields;
		outerDesc.runtimeType.fieldCount = 2;
		return w.add(outerDesc).entity;
	};

	// 1. Lazy diagnostic path formatting produces exact dot/index paths on errors and warnings.
	{
		TestWorld twld;
		const auto outerId = register_outer(wld);
		const auto* pOuter = wld.comp_cache().find(outerId);
		CHECK(pOuter != nullptr);
		if (pOuter != nullptr) {
			OuterComp val{};
			const char* json = R"({"items":[{"x":1.5,"extra":9},{"x":2.5}],"a/b~c":3.5})";
			ser::ser_json reader(json, (uint32_t)strlen(json));
			ser::JsonDiagnostics diag;
			ser::RuntimeJsonPolicy policy{};
			policy.requireAllFields = true;
			CHECK(ecs::json_to_component(*pOuter, &val, reader, diag, policy, "OuterCompDiag"));
			CHECK(val.items[0].x == doctest::Approx(1.5f));
			CHECK(val.items[1].x == doctest::Approx(2.5f));
			CHECK(val.slashTilde == doctest::Approx(3.5f));

			bool sawUnknown = false;
			bool sawMissing0 = false;
			bool sawMissing1 = false;
			for (const auto& item: diag.items) {
				if (item.reason == ser::JsonDiagReason::UnknownField && item.path == "OuterCompDiag.items[0].extra")
					sawUnknown = true;
				if (item.reason == ser::JsonDiagReason::MissingField && item.path == "OuterCompDiag.items[0].count")
					sawMissing0 = true;
				if (item.reason == ser::JsonDiagReason::MissingField && item.path == "OuterCompDiag.items[1].count")
					sawMissing1 = true;
			}
			CHECK(sawUnknown);
			CHECK(sawMissing0);
			CHECK(sawMissing1);
		}

		// Empty root path formats indexed and child paths identically to legacy helpers.
		const ecs::detail::RuntimeJsonDiagPath emptyRoot(ser::json_str_view{});
		const ecs::detail::RuntimeJsonDiagPath idx0(emptyRoot, 0U);
		const ecs::detail::RuntimeJsonDiagPath childX(idx0, "x");
		CHECK(ecs::detail::format_runtime_json_diag_path(idx0) == "[0]");
		CHECK(ecs::detail::format_runtime_json_diag_path(childX) == "[0].x");
	}

	// 2. load_json parses recorded archetype slices cleanly and rejects missing/trailing root syntax.
	{
		TestWorld twld;
		const auto outerId = register_outer(wld);

		const char* multiSlice =
				R"({"extraBefore":{"nested":[1,2,3]},"archetypes":[{"entities":[{"entity":{"name":"E1"},"components":{"OuterCompDiag":{"items":[{"x":1.0,"count":2},{"x":3.0,"count":4}],"a/b~c":5.0}}}]}],"format":1,"archetypes":[{"entities":[{"entity":{"name":"E2"},"components":{"OuterCompDiag":{"items":[{"x":6.0,"count":7},{"x":8.0,"count":9}],"a/b~c":10.0}}}]}],"extraAfter":true})";
		ser::JsonDiagnostics diag;
		CHECK(wld.load_json(multiSlice, (uint32_t)strlen(multiSlice), diag, ser::RuntimeJsonPolicy{}));
		CHECK_FALSE(diag.has_issues());

		const auto e1 = wld.get("E1");
		const auto e2 = wld.get("E2");
		CHECK(wld.valid(e1));
		CHECK(wld.valid(e2));
		const auto c1 = wld.cursor(e1, outerId);
		const auto c2 = wld.cursor(e2, outerId);
		CHECK(c1.valid());
		CHECK(c2.valid());
		if (c1.valid() && c2.valid()) {
			const auto* p1 = (const OuterComp*)c1.ptr();
			const auto* p2 = (const OuterComp*)c2.ptr();
			CHECK(p1->items[0].count == 2U);
			CHECK(p2->items[1].count == 9U);
		}

		// Trailing garbage fails before mutating world.
		const char* trailing =
				R"({"format":1,"archetypes":[{"entities":[{"entity":{"name":"ShouldNotExist"},"components":{"OuterCompDiag":{"a/b~c":1.0}}}]}]} trailing)";
		CHECK_FALSE(wld.load_json(trailing, (uint32_t)strlen(trailing), diag, ser::RuntimeJsonPolicy{}));
		CHECK(wld.get("ShouldNotExist") == ecs::EntityBad);

		// Missing archetypes reports MissingArchetypesSection.
		const char* missingArch = R"({"format":1,"worldVersion":0})";
		CHECK_FALSE(wld.load_json(missingArch, (uint32_t)strlen(missingArch), diag, ser::RuntimeJsonPolicy{}));
		CHECK_FALSE(diag.items.empty());
		if (!diag.items.empty())
			CHECK(diag.items[0].reason == ser::JsonDiagReason::MissingArchetypesSection);
	}

	// 3. JSON Pointer walk supports zero-alloc unescaped segments, RFC 6901 escapes (~0, ~1), and rejects bad escapes.
	{
		TestWorld twld;
		const auto outerId = register_outer(wld);
		const auto* pOuter = wld.comp_cache().find(outerId);
		CHECK(pOuter != nullptr);
		const auto e = wld.add();
		wld.add(e, outerId);

		ser::JsonDiagnostics diag;
		CHECK(wld.patch_comp_json(e, outerId, "/items/1/x", "12.5", diag, ser::RuntimeJsonPolicy{}, 0));
		CHECK(wld.patch_comp_json(e, outerId, "/a~1b~0c", "99.25", diag, ser::RuntimeJsonPolicy{}, 0));
		CHECK_FALSE(wld.patch_comp_json(e, outerId, "/a~2b", "1.0", diag, ser::RuntimeJsonPolicy{}, 0));
		CHECK_FALSE(wld.patch_comp_json(e, outerId, "/a~", "1.0", diag, ser::RuntimeJsonPolicy{}, 0));

		const auto c = wld.cursor(e, outerId);
		CHECK(c.valid());
		if (c.valid() && pOuter != nullptr) {
			const auto* pVal = (const OuterComp*)c.ptr();
			CHECK(pVal->items[1].x == doctest::Approx(12.5f));
			CHECK(pVal->slashTilde == doctest::Approx(99.25f));

			ser::ser_json out;
			diag.clear();
			CHECK(ecs::component_to_json_at(*pOuter, pVal, "/a~1b~0c", out, diag, ser::RuntimeJsonPolicy{}));
			CHECK(out.str() == "99.25");
		}
	}
}

TEST_CASE("Serialization - save_json archetype column cache and load_json component resolution cache") {
	struct RawBlob {
		uint32_t a;
		uint32_t b;
	};
	struct SparseVal {
		float v;
	};
	struct StructVal {
		int32_t k;
	};

	auto register_types = [](ecs::World& w) {
		struct Ids {
			ecs::Entity rawId;
			ecs::Entity sparseId;
			ecs::Entity structId;
			ecs::Entity relId;
			ecs::Entity tgtId;
		};
		Ids ids{};

		ecs::ComponentDesc rawDesc{};
		rawDesc.name = "RawBlobCacheTest";
		rawDesc.size = sizeof(RawBlob);
		rawDesc.alig = alignof(RawBlob);
		ids.rawId = w.add(rawDesc).entity;

		static const ecs::RuntimeFieldInit sparseFields[] = {
				{"v", ecs::F32, (uint32_t)offsetof(SparseVal, v), 0},
		};
		ecs::ComponentDesc sparseDesc{};
		sparseDesc.name = "SparseValCacheTest";
		sparseDesc.size = sizeof(SparseVal);
		sparseDesc.alig = alignof(SparseVal);
		sparseDesc.storageType = ecs::DataStorageType::Sparse;
		sparseDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		sparseDesc.runtimeType.fields = sparseFields;
		sparseDesc.runtimeType.fieldCount = 1;
		ids.sparseId = w.add(sparseDesc).entity;

		static const ecs::RuntimeFieldInit structFields[] = {
				{"k", ecs::S32, (uint32_t)offsetof(StructVal, k), 0},
		};
		ecs::ComponentDesc structDesc{};
		structDesc.name = "StructValCacheTest";
		structDesc.size = sizeof(StructVal);
		structDesc.alig = alignof(StructVal);
		structDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		structDesc.runtimeType.fields = structFields;
		structDesc.runtimeType.fieldCount = 1;
		ids.structId = w.add(structDesc).entity;

		ids.relId = w.add();
		w.name(ids.relId, "RelCacheTest");
		ids.tgtId = w.add();
		w.name(ids.tgtId, "TgtCacheTest");
		return ids;
	};

	// 1. Multi-chunk save_json round-trip with raw fallback, sparse, struct, and named pair columns.
	ser::json_str savedJson;
	{
		TestWorld twld;
		const auto ids = register_types(wld);
		constexpr uint32_t EntityCount = 128;
		GAIA_FOR(EntityCount) {
			const auto e = wld.add();
			char ename[32]{};
			snprintf(ename, sizeof(ename), "Ent_%u", i);
			wld.name(e, ename);
			const RawBlob rb{i + 10U, i * 3U};
			const SparseVal sv{(float)i + 0.5f};
			const StructVal st{(int32_t)i - 50};
			wld.add(e, ids.rawId);
			wld.add(e, ids.sparseId, sv);
			wld.add(e, ids.structId);
			wld.add(e, ecs::Pair(ids.relId, ids.tgtId));

			CHECK(wld.cursor_mut(e, ids.rawId).set_raw(&rb, sizeof(rb)));
			CHECK(wld.cursor_mut(e, ids.structId).set_raw(&st, sizeof(st)));
		}

		ser::ser_json writer;
		CHECK(wld.save_json(writer, ser::JsonSaveFlags::RawFallback));
		savedJson = writer.str();
		CHECK(strstr(savedJson.data(), "\"(RelCacheTest,TgtCacheTest)\":true") != nullptr);
	}

	{
		TestWorld twld;
		const auto ids = register_types(wld);
		ser::JsonDiagnostics diag;
		CHECK(wld.load_json(savedJson.data(), savedJson.size(), diag, ser::RuntimeJsonPolicy{}));
		for (const auto& item: diag.items)
			CHECK(item.severity != ser::JsonDiagSeverity::Error);

		constexpr uint32_t EntityCount = 128;
		GAIA_FOR(EntityCount) {
			char ename[32]{};
			snprintf(ename, sizeof(ename), "Ent_%u", i);
			const auto e = wld.get(ename);
			CHECK(wld.valid(e));

			const auto cRaw = wld.cursor(e, ids.rawId);
			const auto cSparse = wld.cursor(e, ids.sparseId);
			const auto cStruct = wld.cursor(e, ids.structId);
			CHECK(cRaw.valid());
			CHECK(cSparse.valid());
			CHECK(cStruct.valid());
			if (cRaw.valid() && cSparse.valid() && cStruct.valid()) {
				const auto* pRaw = (const RawBlob*)cRaw.ptr();
				const auto* pSparse = (const SparseVal*)cSparse.ptr();
				const auto* pStruct = (const StructVal*)cStruct.ptr();
				CHECK(pRaw->a == i + 10U);
				CHECK(pRaw->b == i * 3U);
				CHECK(pSparse->v == doctest::Approx((float)i + 0.5f));
				CHECK(pStruct->k == (int32_t)i - 50);
			}
		}
	}

	// 2. load_json handles escaped component names, duplicate sparse keys, and uncached unknown names.
	{
		TestWorld twld;
		const auto ids = register_types(wld);
		const char* json =
				R"({"format":1,"archetypes":[{"entities":[{"entity":{"name":"EscEnt"},"components":{"\u0053tructValCacheTest":{"k":77},"SparseValCacheTest":{"v":1.25},"SparseValCacheTest":{"v":9.75},"UnknownOnce":{"a":1}}},{"entity":{"name":"SecondEnt"},"components":{"StructValCacheTest":{"k":88},"UnknownOnce":{"a":2}}}]}]})";
		ser::JsonDiagnostics diag;
		CHECK(wld.load_json(json, (uint32_t)strlen(json), diag, ser::RuntimeJsonPolicy{}));

		uint32_t unknownWarnings = 0;
		for (const auto& item: diag.items) {
			if (item.reason == ser::JsonDiagReason::UnknownComponent)
				++unknownWarnings;
		}
		CHECK(unknownWarnings == 2U);

		const auto e1 = wld.get("EscEnt");
		const auto e2 = wld.get("SecondEnt");
		CHECK(wld.valid(e1));
		CHECK(wld.valid(e2));
		const auto c1 = wld.cursor(e1, ids.structId);
		const auto cs1 = wld.cursor(e1, ids.sparseId);
		const auto c2 = wld.cursor(e2, ids.structId);
		CHECK(c1.valid());
		CHECK(cs1.valid());
		CHECK(c2.valid());
		if (c1.valid() && cs1.valid() && c2.valid()) {
			CHECK(((const StructVal*)c1.ptr())->k == 77);
			CHECK(((const SparseVal*)cs1.ptr())->v == doctest::Approx(9.75f));
			CHECK(((const StructVal*)c2.ptr())->k == 88);
		}
	}
}
#endif

struct BulkCustomHookPod {
	uint32_t value = 0;

	template <typename Serializer>
	void save(Serializer& s) const {
		const uint32_t encoded = value ^ 0x5A5A5A5AU;
		s.save(encoded);
	}

	template <typename Serializer>
	void load(Serializer& s) {
		uint32_t encoded = 0;
		s.load(encoded);
		value = encoded ^ 0x5A5A5A5AU;
	}
};
static_assert(std::is_trivially_copyable_v<BulkCustomHookPod>);

TEST_CASE("Serialization - bulk contiguous containers and C-arrays match element-wise layout") {
	struct Vec3NonPow2 {
		float x;
		float y;
		float z;
	};
	static_assert(sizeof(Vec3NonPow2) == 12U);
	static_assert(std::is_trivially_copyable_v<Vec3NonPow2>);

	cnt::darray<uint32_t> emptyInts;
	cnt::darray<uint32_t> ints;
	ints.push_back(11U);
	ints.push_back(22U);
	ints.push_back(33U);
	ints.push_back(44U);

	cnt::darray_ext<uint64_t, 2> extInts;
	extInts.push_back(100ULL);
	extInts.push_back(200ULL);
	extInts.push_back(300ULL);

	cnt::sarray<int16_t, 5> fixedArr{1, -2, 3, -4, 5};
	cnt::sarray_ext<double, 8> extFixed;
	extFixed.push_back(1.25);
	extFixed.push_back(-2.5);
	extFixed.push_back(3.75);

	cnt::darray<Vec3NonPow2> vecs;
	vecs.push_back({1.0f, 2.0f, 3.0f});
	vecs.push_back({4.0f, 5.0f, 6.0f});
	vecs.push_back({7.0f, 8.0f, 9.0f});

	float cArr1D[5] = {0.5f, 1.5f, 2.5f, 3.5f, 4.5f};
	Vec3NonPow2 cArrVec[3] = {{1.f, 2.f, 3.f}, {4.f, 5.f, 6.f}, {7.f, 8.f, 9.f}};
	uint32_t cArr2D[2][3] = {{1U, 2U, 3U}, {4U, 5U, 6U}};
	cnt::darray<char> charArr;
	for (char ch: std::string_view("bulk_hello"))
		charArr.push_back(ch);

	// 1. Byte-for-byte parity on aligned bin_stream starting from unaligned 1-byte offset.
	{
		ser::bin_stream bulkStream;
		auto sb = ser::make_serializer(bulkStream);
		sb.save((uint8_t)0xAA);
		sb.save(emptyInts);
		sb.save((uint8_t)0xBB);
		sb.save(ints);
		sb.save(extInts);
		sb.save(fixedArr);
		sb.save(extFixed);
		sb.save((uint8_t)0xCC);
		sb.save(vecs);
		sb.save((uint8_t)0xDD);
		sb.save(cArr1D);
		sb.save((uint8_t)0xEE);
		sb.save(cArrVec);
		sb.save(cArr2D);
		sb.save(charArr);

		ser::bin_stream refStream;
		auto sr = ser::make_serializer(refStream);
		sr.save((uint8_t)0xAA);
		sr.save(emptyInts.size());
		sr.save((uint8_t)0xBB);
		sr.save(ints.size());
		for (const auto& v: ints)
			sr.save(v);
		sr.save(extInts.size());
		for (const auto& v: extInts)
			sr.save(v);
		sr.save(fixedArr.size());
		for (const auto& v: fixedArr)
			sr.save(v);
		sr.save(extFixed.size());
		for (const auto& v: extFixed)
			sr.save(v);
		sr.save((uint8_t)0xCC);
		sr.save(vecs.size());
		for (const auto& v: vecs)
			sr.save(v);
		sr.save((uint8_t)0xDD);
		for (const auto& v: cArr1D)
			sr.save(v);
		sr.save((uint8_t)0xEE);
		for (const auto& v: cArrVec)
			sr.save(v);
		for (const auto& row: cArr2D)
			for (const auto& v: row)
				sr.save(v);
		sr.save(charArr.size());
		for (const auto& ch: charArr)
			sr.save(ch);

		CHECK(bulkStream.bytes() == refStream.bytes());
		if (bulkStream.bytes() == refStream.bytes())
			CHECK(memcmp(bulkStream.data(), refStream.data(), bulkStream.bytes()) == 0);

		// Round-trip load via bin_stream.
		sb.seek(0);
		uint8_t m0 = 0, m1 = 0, m2 = 0, m3 = 0, m4 = 0;
		cnt::darray<uint32_t> outEmpty, outInts;
		cnt::darray_ext<uint64_t, 2> outExtInts;
		cnt::sarray<int16_t, 5> outFixed{};
		cnt::sarray_ext<double, 8> outExtFixed;
		cnt::darray<Vec3NonPow2> outVecs;
		float outArr1D[5]{};
		Vec3NonPow2 outArrVec[3]{};
		uint32_t outArr2D[2][3]{};
		cnt::darray<char> outChars;

		sb.load(m0);
		sb.load(outEmpty);
		sb.load(m1);
		sb.load(outInts);
		sb.load(outExtInts);
		sb.load(outFixed);
		sb.load(outExtFixed);
		sb.load(m2);
		sb.load(outVecs);
		sb.load(m3);
		sb.load(outArr1D);
		sb.load(m4);
		sb.load(outArrVec);
		sb.load(outArr2D);
		sb.load(outChars);

		CHECK_FALSE(sb.failed());
		CHECK(sb.tell() == bulkStream.bytes());
		CHECK(m0 == 0xAA);
		CHECK(m1 == 0xBB);
		CHECK(m2 == 0xCC);
		CHECK(m3 == 0xDD);
		CHECK(m4 == 0xEE);
		CHECK(outEmpty.empty());
		CHECK(outInts == ints);
		CHECK(outExtInts == extInts);
		CHECK(outFixed == fixedArr);
		CHECK(outExtFixed == extFixed);
		CHECK(outVecs.size() == vecs.size());
		CHECK(memcmp(outVecs.data(), vecs.data(), vecs.size() * sizeof(Vec3NonPow2)) == 0);
		CHECK(memcmp(outArr1D, cArr1D, sizeof(cArr1D)) == 0);
		CHECK(memcmp(outArrVec, cArrVec, sizeof(cArrVec)) == 0);
		CHECK(memcmp(outArr2D, cArr2D, sizeof(cArr2D)) == 0);
		CHECK(outChars == charArr);
	}

	// 2. ser_buffer_binary parity and ser::bytes exact byte count match.
	{
		ser::ser_buffer_binary buf;
		ser::save(buf, ints);
		ser::save(buf, vecs);
		ser::save(buf, cArrVec);
		CHECK(buf.bytes() == ser::bytes(ints) + ser::bytes(vecs) + ser::bytes(cArrVec));

		buf.seek(0);
		cnt::darray<uint32_t> outInts;
		cnt::darray<Vec3NonPow2> outVecs;
		Vec3NonPow2 outArrVec[3]{};
		ser::load(buf, outInts);
		ser::load(buf, outVecs);
		ser::load(buf, outArrVec);
		CHECK_FALSE(buf.failed());
		CHECK(outInts == ints);
		CHECK(memcmp(outVecs.data(), vecs.data(), vecs.size() * sizeof(Vec3NonPow2)) == 0);
		CHECK(memcmp(outArrVec, cArrVec, sizeof(cArrVec)) == 0);
	}

	// 3. Custom element save()/load() hooks are still invoked (never bypassed by bulk path).
	{
		cnt::darray<BulkCustomHookPod> hooks;
		hooks.push_back({1U});
		hooks.push_back({2U});
		BulkCustomHookPod hookArr[2] = {{3U}, {4U}};

		ser::ser_buffer_binary buf;
		ser::save(buf, hooks);
		ser::save(buf, hookArr);

		// Raw bytes must contain XOR-encoded values, not plain 1, 2, 3, 4.
		uint32_t encodedFirst = 0;
		memcpy(&encodedFirst, buf.data() + sizeof(uint32_t), sizeof(uint32_t));
		CHECK(encodedFirst == (1U ^ 0x5A5A5A5AU));

		buf.seek(0);
		cnt::darray<BulkCustomHookPod> outHooks;
		BulkCustomHookPod outHookArr[2]{};
		ser::load(buf, outHooks);
		ser::load(buf, outHookArr);
		CHECK_FALSE(buf.failed());
		CHECK(outHooks.size() == 2U);
		CHECK(outHooks[0].value == 1U);
		CHECK(outHooks[1].value == 2U);
		CHECK(outHookArr[0].value == 3U);
		CHECK(outHookArr[1].value == 4U);
	}

	// 4. Truncated streams fail cleanly on bulk load.
	{
		ser::bin_stream s;
		auto serHandle = ser::make_serializer(s);
		serHandle.save(vecs);
		s.resize(s.bytes() - 4U);
		serHandle.seek(0);
		cnt::darray<Vec3NonPow2> outVecs;
		serHandle.load(outVecs);
		CHECK(serHandle.failed());
	}
}

namespace {
	struct SaveOnlyCtWriter {
		uint32_t totalBytes = 0;
		uint32_t calls = 0;

		template <typename T>
		void save(const T&) {
			totalBytes += (uint32_t)sizeof(T);
			++calls;
		}
	};

	struct NonAggregateSerPayload {
		int32_t a = 0;
		float b = 0.0f;

		NonAggregateSerPayload() = default;
		NonAggregateSerPayload(int32_t x, float y): a(x), b(y) {}
	};

	struct FixedNoSubscriptRange {
		uint32_t data[4]{};

		// User-provided destructor keeps this an aggregate while preventing trivial-blob dispatch.
		~FixedNoSubscriptRange() {}

		GAIA_NODISCARD uint32_t size() const {
			return 4U;
		}
		GAIA_NODISCARD uint32_t* begin() {
			return data;
		}
		GAIA_NODISCARD uint32_t* end() {
			return data + 4U;
		}
		GAIA_NODISCARD const uint32_t* begin() const {
			return data;
		}
		GAIA_NODISCARD const uint32_t* end() const {
			return data + 4U;
		}
	};

	struct DerivedSerBuf: ser::ser_buffer_binary {
		uint32_t saveCalls = 0;
		uint32_t loadCalls = 0;

		template <typename T>
		void save(const T& value) {
			++saveCalls;
			ser::ser_buffer_binary::save(value);
		}

		template <typename T>
		void load(T& value) {
			++loadCalls;
			ser::ser_buffer_binary::load(value);
		}
	};

	struct DerivedWriterPayload {
		cnt::darray<uint32_t> values;
		int32_t tag = 0;
	};

	template <typename T>
	struct RecursiveTreeList {
		T* pData = nullptr;
		uint32_t cnt = 0;

		RecursiveTreeList() = default;
		RecursiveTreeList(const RecursiveTreeList&) = delete;
		RecursiveTreeList& operator=(const RecursiveTreeList&) = delete;
		~RecursiveTreeList() {
			delete[] pData;
		}

		GAIA_NODISCARD uint32_t size() const {
			return cnt;
		}
		void resize(size_t n) {
			delete[] pData;
			cnt = (uint32_t)n;
			pData = cnt != 0 ? new T[cnt]() : nullptr;
		}
		GAIA_NODISCARD T* begin() {
			return pData;
		}
		GAIA_NODISCARD T* end() {
			return pData + cnt;
		}
		GAIA_NODISCARD const T* begin() const {
			return pData;
		}
		GAIA_NODISCARD const T* end() const {
			return pData + cnt;
		}
		GAIA_NODISCARD T& operator[](size_t i) {
			return pData[i];
		}
		GAIA_NODISCARD const T& operator[](size_t i) const {
			return pData[i];
		}
	};

	struct RecursiveTreeNode {
		int32_t id = 0;
		RecursiveTreeList<RecursiveTreeNode> children;
	};
} // namespace

TEST_CASE("Serialization - compile-time save-only writer, non-aggregate, and check cursor preservation") {
	static_assert(!std::is_aggregate_v<NonAggregateSerPayload>);

	// Save-only compile-time writer without load() or save_raw() works across scalars, arrays, and containers.
	{
		SaveOnlyCtWriter w;
		uint32_t arr[3] = {1U, 2U, 3U};
		cnt::darray<uint16_t> vec;
		vec.push_back(10U);
		vec.push_back(20U);
		ser::save(w, (uint64_t)7U);
		ser::save(w, arr);
		ser::save(w, vec);
		CHECK(w.totalBytes == sizeof(uint64_t) + sizeof(arr) + sizeof(vec.size()) + 2U * sizeof(uint16_t));
		CHECK(w.calls == 1U + 3U + 1U + 2U);
	}

	// Non-aggregate all-public payload still round-trips through ser_buffer_binary and bin_stream.
	{
		const NonAggregateSerPayload src(42, 3.5f);
		ser::ser_buffer_binary buf;
		ser::save(buf, src);
#if GAIA_ASSERT_ENABLED
		ser::check(buf, src);
		// Mid-buffer check exercises the scratch-buffer fallback without altering bytes or cursor.
		buf.seek(0);
		ser::check(buf, src);
		CHECK(buf.tell() == 0U);
#endif
		buf.seek(0);
		NonAggregateSerPayload dst;
		ser::load(buf, dst);
		CHECK_FALSE(buf.failed());
		CHECK(dst.a == 42);
		CHECK(dst.b == doctest::Approx(3.5f));

		ser::bin_stream bs;
		auto s = ser::make_serializer(bs);
		s.save(src);
#if GAIA_ASSERT_ENABLED
		s.check(src);
		s.seek(0);
		s.check(src);
		CHECK(s.tell() == 0U);
#endif
		s.seek(0);
		NonAggregateSerPayload dst2;
		s.load(dst2);
		CHECK_FALSE(s.failed());
		CHECK(dst2.a == 42);
		CHECK(dst2.b == doctest::Approx(3.5f));
	}

	// Fixed-size pointer-range container without operator[] loads via bulk path without instantiating arg[i].
	{
		static_assert(!std::is_trivially_copyable_v<FixedNoSubscriptRange>);
		FixedNoSubscriptRange src{{11U, 22U, 33U, 44U}};
		FixedNoSubscriptRange dst{};
		ser::ser_buffer_binary buf;
		ser::save(buf, src);
		CHECK(buf.bytes() == 5U * sizeof(uint32_t));
		buf.seek(0);
		ser::load(buf, dst);
		CHECK_FALSE(buf.failed());
		CHECK(dst.data[0] == 11U);
		CHECK(dst.data[1] == 22U);
		CHECK(dst.data[2] == 33U);
		CHECK(dst.data[3] == 44U);

		ser::bin_stream bs;
		auto s = ser::make_serializer(bs);
		s.save(src);
		CHECK(s.bytes() == 5U * sizeof(uint32_t));
		s.seek(0);
		FixedNoSubscriptRange dst2{};
		s.load(dst2);
		CHECK_FALSE(s.failed());
		CHECK(dst2.data[0] == 11U);
		CHECK(dst2.data[3] == 44U);
	}

	// A writer derived from ser_buffer_binary that hides save()/load() must still receive scalar and size calls.
	{
		DerivedWriterPayload src{};
		src.values.push_back(7U);
		src.values.push_back(9U);
		src.tag = 55;

		DerivedSerBuf derived;
		ser::save(derived, src);
		// Expect one call for values.size() and one for tag (elements use bulk save_raw).
		CHECK(derived.saveCalls == 2U);

		derived.seek(0);
		DerivedWriterPayload dst{};
		ser::load(derived, dst);
		CHECK_FALSE(derived.failed());
		CHECK(derived.loadCalls == 2U);
		CHECK(dst.values.size() == 2U);
		CHECK(dst.values[0] == 7U);
		CHECK(dst.values[1] == 9U);
		CHECK(dst.tag == 55);
	}

	// Recursive aggregate containing a container of itself compiles and round-trips cleanly.
	{
		RecursiveTreeNode root{};
		root.id = 1;
		root.children.resize(2);
		root.children[0].id = 2;
		root.children[1].id = 3;
		root.children[0].children.resize(1);
		root.children[0].children[0].id = 4;

		ser::ser_buffer_binary buf;
		ser::save(buf, root);
		buf.seek(0);
		RecursiveTreeNode out{};
		ser::load(buf, out);
		CHECK_FALSE(buf.failed());
		CHECK(out.id == 1);
		CHECK(out.children.size() == 2U);
		CHECK(out.children[0].id == 2);
		CHECK(out.children[0].children.size() == 1U);
		CHECK(out.children[0].children[0].id == 4);
		CHECK(out.children[1].id == 3);
	}
}

#if GAIA_JSON_ENABLED
TEST_CASE("JSON - trailing commas, stableId formatting, and range/missing diagnostic reasons") {
	// 1. Trailing commas must be rejected by ser_json primitives.
	{
		const char* badInputs[] = {"{\"a\":1,}", "[1,2,]", "{\"a\":[1,]}"};
		for (const char* text: badInputs) {
			ser::ser_json r(text, (uint32_t)strlen(text));
			CHECK_FALSE(r.skip_value());
		}

		const char* badBytes = "[1,2,]";
		ser::ser_json br(badBytes, (uint32_t)strlen(badBytes));
		ser::ser_buffer_binary sink;
		CHECK_FALSE(ser::detail::parse_json_byte_array(br, sink));
	}

	// 2. Trailing commas must be rejected across World::load_json container loops.
	{
		const char* badWorlds[] = {
				"{\"format\":1,\"archetypes\":[],}", "{\"format\":1,\"archetypes\":[{},]}",
				"{\"format\":1,\"archetypes\":[{\"entities\":[{},]}]}",
				"{\"format\":1,\"archetypes\":[{\"entities\":[{\"entity\":{\"name\":\"e\",},\"components\":{}}]}]}",
				"{\"format\":1,\"archetypes\":[{\"entities\":[{\"entity\":{\"name\":\"e\"},\"components\":{\"X\":1,}}]}]}"};
		for (const char* text: badWorlds) {
			ecs::World w;
			ser::JsonDiagnostics diag;
			CHECK_FALSE(w.load_json(text, (uint32_t)strlen(text), diag));
		}
	}

	// 3. Exact 16-char lowercase hex stableId formatting and runtime range/bitmask/missing diagnostics.
	{
		struct CharTestComp {
			int32_t value = 10;
			uint32_t flags = 0;
		};

		ecs::World w;
		const ecs::RuntimeConstantInit flagConsts[] = {{util::str_view("A"), 1}, {util::str_view("B"), 2}};
		ecs::ComponentDesc flagDesc{};
		flagDesc.name = util::str_view("CharTestFlags");
		flagDesc.size = sizeof(uint32_t);
		flagDesc.alig = alignof(uint32_t);
		flagDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Bitmask;
		flagDesc.runtimeType.underlyingType = ecs::U32;
		flagDesc.runtimeType.constants = flagConsts;
		flagDesc.runtimeType.constantCount = 2;
		const auto& flagCI = w.add(flagDesc);

		ecs::RuntimeFieldInit fields[2]{};
		fields[0].name = util::str_view("value");
		fields[0].type = ecs::S32;
		fields[0].offset = (uint32_t)offsetof(CharTestComp, value);
		fields[0].flags = ecs::RuntimeFieldFlag_HasMinimum | ecs::RuntimeFieldFlag_HasMaximum;
		fields[0].minimum = 0.0;
		fields[0].maximum = 100.0;
		fields[1].name = util::str_view("flags");
		fields[1].type = flagCI.entity;
		fields[1].offset = (uint32_t)offsetof(CharTestComp, flags);

		ecs::ComponentDesc compDesc{};
		compDesc.name = util::str_view("CharTestComp");
		compDesc.size = sizeof(CharTestComp);
		compDesc.alig = alignof(CharTestComp);
		compDesc.runtimeType.typeKind = ecs::RuntimeTypeKind::Struct;
		compDesc.runtimeType.fields = fields;
		compDesc.runtimeType.fieldCount = 2;
		const auto& compCI = w.add(compDesc);

		// Verify exact lowercase 16-hex stableId matches hashLookup.hash.
		const auto schemaJson = w.save_runtime_schema_json();
		char expectedStableId[32]{};
		const int stableLen = snprintf(
				expectedStableId, sizeof(expectedStableId), "\"stableId\":\"%016llx\"",
				(unsigned long long)compCI.hashLookup.hash);
		CHECK(stableLen == 29);
		CHECK(schemaJson.find(util::str_view(expectedStableId, (uint32_t)stableLen)) != BadIndex);

		// Trailing comma in component object and symbolic bitmask array must fail.
		CharTestComp out{};
		ser::RuntimeJsonPolicy policy;
		policy.symbolicBitmasks = true;
		policy.requireAllFields = true;
		policy.enforceRanges = true;

		{
			const char* trailingObj = "{\"value\":5,\"flags\":[\"A\"],}";
			ser::ser_json r(trailingObj, (uint32_t)strlen(trailingObj));
			ser::JsonDiagnostics diag;
			CHECK_FALSE(ecs::json_to_component(compCI, &out, r, diag, policy));
		}
		{
			const char* trailingMask = "{\"value\":5,\"flags\":[\"A\",]}";
			ser::ser_json r(trailingMask, (uint32_t)strlen(trailingMask));
			ser::JsonDiagnostics diag;
			CHECK_FALSE(ecs::json_to_component(compCI, &out, r, diag, policy));
		}

		// Out-of-range value reports RangeViolation and leaves field unchanged, missing field reports MissingField.
		{
			out.value = 10;
			const char* outOfRange = "{\"value\":500}";
			ser::ser_json r(outOfRange, (uint32_t)strlen(outOfRange));
			ser::JsonDiagnostics diag;
			CHECK(ecs::json_to_component(compCI, &out, r, diag, policy));
			CHECK(out.value == 10);
			bool sawRange = false;
			bool sawMissing = false;
			for (const auto& item: diag.items) {
				if (item.reason == ser::JsonDiagReason::RangeViolation) {
					sawRange = true;
					CHECK(item.message == "Runtime field value is outside the authored field range.");
				}
				if (item.reason == ser::JsonDiagReason::MissingField)
					sawMissing = true;
			}
			CHECK(sawRange);
			CHECK(sawMissing);

			const auto ent = w.add();
			w.add(ent, compCI.entity);
			ser::JsonDiagnostics patchDiag;
			CHECK_FALSE(w.patch_comp_json(ent, compCI.entity, "/value", "500", patchDiag, policy));
			CHECK(patchDiag.hasErrors);
			CHECK(patchDiag.items.back().reason == ser::JsonDiagReason::RangeViolation);
			CHECK(patchDiag.items.back().message == "Component patch value is outside the authored field range.");
		}

		// Empty component object reports MissingRuntimeFieldsOrRawPayload plus MissingField when requireAllFields is set.
		{
			const char* emptyObj = "{}";
			ser::ser_json r(emptyObj, (uint32_t)strlen(emptyObj));
			ser::JsonDiagnostics diag;
			CHECK(ecs::json_to_component(compCI, &out, r, diag, policy));
			bool sawEmpty = false;
			uint32_t missingCount = 0;
			for (const auto& item: diag.items) {
				if (item.reason == ser::JsonDiagReason::MissingRuntimeFieldsOrRawPayload)
					sawEmpty = true;
				if (item.reason == ser::JsonDiagReason::MissingField)
					++missingCount;
			}
			CHECK(sawEmpty);
			CHECK(missingCount == 2U);
		}
	}
}
#endif

namespace {
	struct LoadTeardownReentrantCtx {
		ecs::World* pWorld = nullptr;
		ser::bin_stream* pBuf = nullptr;
		uint32_t attempts = 0;
		bool lastResult = true;
	};
	static LoadTeardownReentrantCtx g_loadTeardownReentrantCtx{};

	struct LoadTeardownComp {
		uint32_t value = 0;

		template <typename Serializer>
		void save(Serializer& s) const {
			s.save(value);
		}
		template <typename Serializer>
		void load(Serializer& s) {
			s.load(value);
			if (g_loadTeardownReentrantCtx.pWorld != nullptr && g_loadTeardownReentrantCtx.pBuf != nullptr) {
				++g_loadTeardownReentrantCtx.attempts;
				g_loadTeardownReentrantCtx.lastResult = g_loadTeardownReentrantCtx.pWorld->load(*g_loadTeardownReentrantCtx.pBuf);
			}
		}
	};

	struct LoadTeardownCmdDtorState {
		ecs::World* pWorld = nullptr;
		uint32_t dtorCalls = 0;
		bool armed = false;
	};

	struct LoadTeardownCmdDtorComp {
		LoadTeardownCmdDtorState* pState = nullptr;

		LoadTeardownCmdDtorComp() = default;
		explicit LoadTeardownCmdDtorComp(LoadTeardownCmdDtorState* s) noexcept: pState(s) {}
		LoadTeardownCmdDtorComp(const LoadTeardownCmdDtorComp&) = default;
		LoadTeardownCmdDtorComp& operator=(const LoadTeardownCmdDtorComp&) = default;
		LoadTeardownCmdDtorComp(LoadTeardownCmdDtorComp&& o) noexcept: pState(o.pState) {
			o.pState = nullptr;
		}
		LoadTeardownCmdDtorComp& operator=(LoadTeardownCmdDtorComp&& o) noexcept {
			if (this != &o) {
				pState = o.pState;
				o.pState = nullptr;
			}
			return *this;
		}
		~LoadTeardownCmdDtorComp() {
			if (pState != nullptr && pState->armed) {
				pState->armed = false;
				++pState->dtorCalls;
				const auto eSt = pState->pWorld->cmd_buffer_st().add();
				pState->pWorld->cmd_buffer_st().add<Position>(eSt, {1.0f, 2.0f, 3.0f});
				const auto eMt = pState->pWorld->cmd_buffer_mt().add();
				pState->pWorld->cmd_buffer_mt().add<Position>(eMt, {4.0f, 5.0f, 6.0f});
			}
		}
		template <typename Serializer>
		void save(Serializer&) const {}
		template <typename Serializer>
		void load(Serializer&) {}
	};

	struct LoadTeardownLateComp {
		uint32_t tag = 0;
	};
} // namespace

TEST_CASE("Serialization - World::load tears down registries, clears flags/buffers, and guards reentry") {
	ser::bin_stream validBuf;
	ecs::Entity savedEnt = ecs::EntityBad;
	{
		ecs::World src;
		(void)src.add<Position>();
		(void)src.add<LoadTeardownComp>();
#if GAIA_OBSERVERS_ENABLED
		// Register an observer before saving so the observed component entity carries IsObserved in the stream.
		(void)src.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().on_each([](ecs::Entity) {});
		CHECK((src.fetch(src.get<Position>()).flags & ecs::EntityContainerFlags::IsObserved) != 0);
#endif
		savedEnt = src.add();
		src.add<Position>(savedEnt, {1.0f, 2.0f, 3.0f});
		src.add<LoadTeardownComp>(savedEnt, {42U});
		src.set_serializer(validBuf);
		src.save();
	}

	SUBCASE("World::load retires observers/systems, masks IsObserved, and leaves target intact on mismatch") {
		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<LoadTeardownComp>();

		uint32_t obsHits = 0;
		uint32_t sysHits = 0;
#if GAIA_OBSERVERS_ENABLED
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.on_each([&](ecs::Entity) {
					++obsHits;
				});
		// Also populate propagated target cache via traversed observer.
		const auto root = wld.add();
		const auto child = wld.add();
		wld.add(child, ecs::Pair(ecs::ChildOf, root));
		wld.add<Position>(root, {9.0f, 9.0f, 9.0f});
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnSet)
				.all<Position>(ecs::QueryTermOptions{}.trav(ecs::ChildOf))
				.on_each([&](ecs::Entity) {
					++obsHits;
				});
		wld.set<Position>(root) = {10.0f, 10.0f, 10.0f};
#endif
#if GAIA_SYSTEMS_ENABLED
		(void)wld.system()
				.all<Position>()
				.mode(ecs::QueryExecType::Serial)
				.on_each([&](const Position&) {
					++sysHits;
				});
#endif

		// Incompatible snapshot leaves existing observers and systems alive.
		ser::bin_stream badBuf;
		badBuf.save((uint32_t)0U);
		CHECK_FALSE(wld.load(badBuf));
#if GAIA_OBSERVERS_ENABLED
		CHECK(wld.observers().has_runtime_entries());
#endif
#if GAIA_SYSTEMS_ENABLED
		CHECK(wld.systems().has_runtime_entries());
#endif

		const uint32_t obsBefore = obsHits;
		const uint32_t sysBefore = sysHits;
		CHECK(wld.load(validBuf));
		CHECK(wld.valid(savedEnt));
		CHECK(wld.get<LoadTeardownComp>(savedEnt).value == 42U);

#if GAIA_OBSERVERS_ENABLED
		CHECK_FALSE(wld.observers().has_runtime_entries());
		// Loaded observed component record and archetype must not retain stale observation state.
		CHECK((wld.fetch(wld.get<Position>()).flags & ecs::EntityContainerFlags::IsObserved) == 0);
		CHECK_FALSE(wld.fetch(savedEnt).pArchetype->has_observed_terms());
		const auto ePost = wld.add();
		wld.add<Position>(ePost, {7.0f, 8.0f, 9.0f});
		CHECK(obsHits == obsBefore);
#endif
#if GAIA_SYSTEMS_ENABLED
		CHECK_FALSE(wld.systems().has_runtime_entries());
		wld.systems_run();
		CHECK(sysHits == sysBefore);
#endif

		// Capture destructor that registers a new component during World::load() aborts before reset.
#if GAIA_OBSERVERS_ENABLED
		struct LayoutMutGuard {
			ecs::World* pWorld = nullptr;
			bool* pArmed = nullptr;
			~LayoutMutGuard() {
				if (pWorld != nullptr && pArmed != nullptr && *pArmed) {
					*pArmed = false;
					(void)pWorld->add<LoadTeardownLateComp>();
				}
			}
		};
		bool armedLayout = false;
		LayoutMutGuard layoutGuard{&wld, &armedLayout};
		(void)wld.observer()
				.event(ecs::ObserverEvent::OnAdd)
				.all<Position>()
				.on_each([layoutGuard](ecs::Entity) {
					(void)layoutGuard;
				});
		armedLayout = true;
		CHECK_FALSE(wld.load(validBuf));
		CHECK_FALSE(armedLayout);
		CHECK(wld.valid(savedEnt));
#endif
	}

	SUBCASE("Teardown detaches registries safely, drains lifespans, clears command buffers, and avoids stale system aliasing") {
		// Stale System_ entity after direct systems().teardown() must not execute a newly created system twice.
#if GAIA_SYSTEMS_ENABLED
		{
			ecs::World aliasWld;
			(void)aliasWld.add<Position>();
			const auto e = aliasWld.add();
			aliasWld.add<Position>(e, {1.0f, 2.0f, 3.0f});

			const auto sys1 = aliasWld.system()
														.all<Position>()
														.mode(ecs::QueryExecType::Serial)
														.on_each([](const Position&) {})
														.entity();
			aliasWld.systems().teardown();
			CHECK_FALSE(aliasWld.systems().has_runtime_entries());

			uint32_t sys2Runs = 0;
			(void)aliasWld.system()
					.all<Position>()
					.mode(ecs::QueryExecType::Serial)
					.on_each([&](const Position&) {
						++sys2Runs;
					});

			// Direct exec on stale sys1 and full systems_run() must run sys2 only once.
			aliasWld.acc_mut(sys1).smut<ecs::System_>().exec(aliasWld);
			CHECK(sys2Runs == 0U);
			aliasWld.systems_run();
			CHECK(sys2Runs == 1U);
		}

		// World::teardown() joins already-submitted System_::job_handle() jobs before tearing down.
		{
			auto& tp = mt::ThreadPool::get();
			tp.set_max_workers(2, 1);

			ecs::World joinWld;
			(void)joinWld.add<Position>();
			const auto e = joinWld.add();
			joinWld.add<Position>(e, {1.0f, 2.0f, 3.0f});

			std::atomic<bool> started{false};
			std::atomic<bool> release{false};
			std::atomic<uint32_t> completed{0};
			const auto sys = joinWld.system()
													 .all<Position>()
													 .mode(ecs::QueryExecType::Serial)
													 .on_each([&](const Position&) {
														 started.store(true, std::memory_order_release);
														 while (!release.load(std::memory_order_acquire))
															 std::this_thread::yield();
														 completed.fetch_add(1U, std::memory_order_release);
													 })
													 .entity();
			const auto hJob = joinWld.acc_mut(sys).smut<ecs::System_>().job_handle(joinWld);
			joinWld.enable(sys, false);
			tp.submit(hJob);

			while (!started.load(std::memory_order_acquire))
				std::this_thread::yield();
			std::thread releaser([&]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
				release.store(true, std::memory_order_release);
			});

			joinWld.teardown();
			releaser.join();
			CHECK(completed.load(std::memory_order_acquire) == 1U);
			CHECK(joinWld.tearing_down());
			CHECK_FALSE(joinWld.systems().has_runtime_entries());
		}
#endif

		// Replacing ObserverBuilder::on_each() whose old capture deletes its own observer stays safe under DispatchScope.
#if GAIA_OBSERVERS_ENABLED
		{
			ecs::World replWld;
			(void)replWld.add<Position>();
			struct SelfDelObsState {
				ecs::World* pWorld = nullptr;
				ecs::Entity obs = ecs::EntityBad;
				bool armed = false;
			};
			struct SelfDelObsGuard {
				SelfDelObsState* pState = nullptr;
				~SelfDelObsGuard() {
					if (pState != nullptr && pState->armed) {
						pState->armed = false;
						pState->pWorld->del(pState->obs);
					}
				}
			};
			const auto obsEnt = replWld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().entity();
			SelfDelObsState st{&replWld, obsEnt, false};
			SelfDelObsGuard g{&st};
			ecs::ObserverBuilder(replWld, obsEnt).on_each([g](ecs::Entity) {
				(void)g;
			});
			st.armed = true;
			ecs::ObserverBuilder(replWld, obsEnt).on_each([](ecs::Entity) {});
			CHECK_FALSE(st.armed);
			CHECK_FALSE(replWld.valid(obsEnt));
			CHECK_FALSE(replWld.observers().has_runtime_entries());

			// Reentrant on_each() replacement from the old capture destructor preserves the reentrant callback
			// across both inline and spilled observer callbacks.
			struct ReentrantObsReplaceState {
				ecs::World* pWorld = nullptr;
				ecs::Entity obs = ecs::EntityBad;
				uint32_t* pHits = nullptr;
				bool armed = false;
			};
			struct ReentrantObsReplaceGuard {
				ReentrantObsReplaceState* pState = nullptr;
				ReentrantObsReplaceGuard(ReentrantObsReplaceState* state): pState(state) {}
				ReentrantObsReplaceGuard(const ReentrantObsReplaceGuard& other): pState(other.pState) {}
				ReentrantObsReplaceGuard(ReentrantObsReplaceGuard&& other) noexcept: pState(other.pState) {
					other.pState = nullptr;
				}
				ReentrantObsReplaceGuard& operator=(const ReentrantObsReplaceGuard&) = default;
				ReentrantObsReplaceGuard& operator=(ReentrantObsReplaceGuard&&) = default;
				~ReentrantObsReplaceGuard() {
					if (pState != nullptr && pState->armed) {
						pState->armed = false;
						uint32_t* pHits = pState->pHits;
						ecs::ObserverBuilder(*pState->pWorld, pState->obs).on_each([pHits](ecs::Iter&) {
							*pHits += 100U;
						});
					}
				}
			};
			for (uint32_t pass = 0; pass < 3U; ++pass) {
				uint32_t hits = 0;
				const auto obsReent = replWld.observer().event(ecs::ObserverEvent::OnAdd).all<Position>().entity();
				ReentrantObsReplaceState rst{&replWld, obsReent, &hits, false};
				ReentrantObsReplaceGuard rg(&rst);
				if (pass == 0U) {
					ecs::ObserverBuilder(replWld, obsReent).on_each([rg](ecs::Iter&) {
						(void)rg;
					});
				} else if (pass == 1U) {
					struct SmallBlockPad {
						uint64_t words[16]{};
					};
					SmallBlockPad pad{};
					ecs::ObserverBuilder(replWld, obsReent).on_each([rg, pad](ecs::Iter&) {
						(void)rg;
						(void)pad;
					});
				} else {
					struct HeapPad {
						uint64_t words[160]{};
					};
					HeapPad pad{};
					ecs::ObserverBuilder(replWld, obsReent).on_each([rg, pad](ecs::Iter&) {
						(void)rg;
						(void)pad;
					});
				}
				rst.armed = true;
				ecs::ObserverBuilder(replWld, obsReent).on_each([&hits](ecs::Iter&) {
					hits += 1U;
				});
				CHECK_FALSE(rst.armed);
				const auto eTrigger = replWld.add();
				replWld.add<Position>(eTrigger, {1.0f, 2.0f, 3.0f});
				CHECK(hits == 100U);
				replWld.del(obsReent);
			}
		}
#endif

		// World::teardown() drains multi-tick mortal lifespans, SafeEntity releases, and clears ST/MT command buffers.
		{
			ecs::World drainWld;
			(void)drainWld.add<Position>();
			(void)drainWld.add<Acceleration>();
			drainWld.set_default_max_lifespan(4);

			uint32_t baseArchs = 0;
			uint32_t baseChunks = 0;
			uint32_t baseEnts = 0;
			uint32_t baseActive = 0;
			drainWld.runtime_counters(baseArchs, baseChunks, baseEnts, baseActive);

			const auto eLifespan = drainWld.add();
			drainWld.add<Acceleration>(eLifespan, {1.0f, 2.0f, 3.0f});
			drainWld.del(eLifespan);

			const auto staleSt = drainWld.cmd_buffer_st().add();
			drainWld.cmd_buffer_st().add<Position>(staleSt, {9.0f, 9.0f, 9.0f});
			const auto staleMt = drainWld.cmd_buffer_mt().add();
			drainWld.cmd_buffer_mt().add<Position>(staleMt, {8.0f, 8.0f, 8.0f});

			drainWld.teardown();
			CHECK(drainWld.tearing_down());
			CHECK(drainWld.cmd_buffer_st().op_cnt() == 0U);
			CHECK(drainWld.cmd_buffer_mt().op_cnt() == 0U);

			uint32_t afterArchs = 0;
			uint32_t afterChunks = 0;
			uint32_t afterEnts = 0;
			uint32_t afterActive = 0;
			drainWld.runtime_counters(afterArchs, afterChunks, afterEnts, afterActive);
			CHECK(afterArchs == baseArchs);
			CHECK(afterChunks == baseChunks);
		}

		// World::cleanup() drops both pre-queued and dtor-queued ST/MT commands.
		{
			ecs::World cleanCmdWld;
			(void)cleanCmdWld.add<Position>();
			(void)cleanCmdWld.add<LoadTeardownCmdDtorComp>();
			LoadTeardownCmdDtorState dtorSt{&cleanCmdWld, 0U, false};
			const auto eDtor = cleanCmdWld.add();
			cleanCmdWld.add<LoadTeardownCmdDtorComp>(eDtor, LoadTeardownCmdDtorComp(&dtorSt));
			const auto preSt = cleanCmdWld.cmd_buffer_st().add();
			cleanCmdWld.cmd_buffer_st().add<Position>(preSt, {1.0f, 0.0f, 0.0f});
			const auto preMt = cleanCmdWld.cmd_buffer_mt().add();
			cleanCmdWld.cmd_buffer_mt().add<Position>(preMt, {2.0f, 0.0f, 0.0f});
			dtorSt.armed = true;

			cleanCmdWld.cleanup();
			CHECK(dtorSt.dtorCalls == 1U);
			CHECK(cleanCmdWld.cmd_buffer_st().op_cnt() == 0U);
			CHECK(cleanCmdWld.cmd_buffer_mt().op_cnt() == 0U);
			(void)cleanCmdWld.add<Position>();
			cleanCmdWld.cmd_buffer_st().commit();
			cleanCmdWld.cmd_buffer_mt().commit();
			CHECK(cleanCmdWld.query().all<Position>().count() == 0U);
		}

		// World::load() drops both pre-queued and dtor-queued ST/MT commands.
		{
			ser::bin_stream cmdBuf;
			{
				ecs::World src;
				(void)src.add<Position>();
				(void)src.add<LoadTeardownCmdDtorComp>();
				src.set_serializer(cmdBuf);
				src.save();
			}
			ecs::World loadCmdWld;
			(void)loadCmdWld.add<Position>();
			(void)loadCmdWld.add<LoadTeardownCmdDtorComp>();
			LoadTeardownCmdDtorState dtorSt{&loadCmdWld, 0U, false};
			const auto eDtor = loadCmdWld.add();
			loadCmdWld.add<LoadTeardownCmdDtorComp>(eDtor, LoadTeardownCmdDtorComp(&dtorSt));
			const auto preSt = loadCmdWld.cmd_buffer_st().add();
			loadCmdWld.cmd_buffer_st().add<Position>(preSt, {1.0f, 0.0f, 0.0f});
			const auto preMt = loadCmdWld.cmd_buffer_mt().add();
			loadCmdWld.cmd_buffer_mt().add<Position>(preMt, {2.0f, 0.0f, 0.0f});
			dtorSt.armed = true;

			CHECK(loadCmdWld.load(cmdBuf));
			CHECK(dtorSt.dtorCalls == 1U);
			loadCmdWld.cmd_buffer_st().commit();
			loadCmdWld.cmd_buffer_mt().commit();
			CHECK(loadCmdWld.query().all<Position>().count() == 0U);
		}
	}

#if !GAIA_ASSERT_ENABLED
	SUBCASE("World::load rejects reentry while locked, in ExecScope, dispatching, executing, submitted, or torn down") {
		TestWorld twld;
		(void)wld.add<Position>();
		(void)wld.add<LoadTeardownComp>();

		ecs::lock(wld);
		CHECK_FALSE(wld.load(validBuf));
		ecs::unlock(wld);

		{
			ecs::ExecScope scope(wld);
			CHECK_FALSE(wld.load(validBuf));
			CHECK(scope.commit());
		}

		const auto eTrig = wld.add();
	#if GAIA_OBSERVERS_ENABLED
		bool obsTried = false;
		bool obsLoadRes = true;
		const auto obs = wld.observer()
												 .event(ecs::ObserverEvent::OnAdd)
												 .all<Position>()
												 .on_each([&](ecs::Entity) {
													 obsTried = true;
													 obsLoadRes = wld.load(validBuf);
												 })
												 .entity();
	#endif
		wld.add<Position>(eTrig, {1.0f, 2.0f, 3.0f});
	#if GAIA_OBSERVERS_ENABLED
		CHECK(obsTried);
		CHECK_FALSE(obsLoadRes);
		wld.del(obs);
	#endif

	#if GAIA_SYSTEMS_ENABLED
		bool sysTried = false;
		bool sysLoadRes = true;
		const auto sys = wld.system()
												 .all<Position>()
												 .mode(ecs::QueryExecType::Serial)
												 .on_each([&](const Position&) {
													 sysTried = true;
													 sysLoadRes = wld.load(validBuf);
												 })
												 .entity();
		wld.systems_run();
		CHECK(sysTried);
		CHECK_FALSE(sysLoadRes);
		wld.del(sys);
		wld.frame_cleanup();

		// Reject nonblockingly while a submitted-but-not-yet-started System_::job_handle() is pending
		// (0 spawned frame workers isolates has_submitted_jobs() without systems().is_executing()).
		auto& tp = mt::ThreadPool::get();
		const uint32_t prevFrameTotal = tp.workers() + 1U;
		const uint32_t prevBg = tp.background_workers();
		tp.set_background_workers(0);
		tp.set_max_workers(1, 0);
		std::atomic<uint32_t> jobRuns{0};
		const auto jobSys = wld.system()
														.all<Position>()
														.mode(ecs::QueryExecType::Serial)
														.on_each([&](const Position&) {
															jobRuns.fetch_add(1U, std::memory_order_release);
														})
														.entity();
		const auto hJob = wld.acc_mut(jobSys).smut<ecs::System_>().job_handle(wld);
		wld.enable(jobSys, false);
		tp.submit(hJob);
		CHECK(jobRuns.load(std::memory_order_acquire) == 0U);
		CHECK_FALSE(wld.systems().is_executing());
		CHECK(wld.systems().has_submitted_jobs());
		CHECK_FALSE(wld.load(validBuf));
		tp.wait(hJob);
		CHECK(jobRuns.load(std::memory_order_acquire) == 1U);
		CHECK_FALSE(wld.systems().has_submitted_jobs());
		tp.set_background_workers(prevBg);
		tp.set_max_workers(prevFrameTotal, prevFrameTotal > 1U ? prevFrameTotal - 1U : 0U);
	#endif

		// Reject recursive World::load() from custom component deserialization.
		ser::bin_stream nestedBuf = validBuf;
		g_loadTeardownReentrantCtx = {&wld, &nestedBuf, 0U, true};
		CHECK(wld.load(validBuf));
		CHECK(g_loadTeardownReentrantCtx.attempts == 1U);
		CHECK_FALSE(g_loadTeardownReentrantCtx.lastResult);
		g_loadTeardownReentrantCtx = {};

		// Reject load while torn down, then succeed after cleanup().
		wld.teardown();
		CHECK_FALSE(wld.load(validBuf));
		wld.cleanup();
		(void)wld.add<Position>();
		(void)wld.add<LoadTeardownComp>();
		CHECK(wld.load(validBuf));
		CHECK(wld.valid(savedEnt));
	}
#endif
}
