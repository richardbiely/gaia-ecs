#pragma once
#include "gaia/config/config.h"

#include "gaia/core/algorithm.h"

#if GAIA_JSON_ENABLED

	#include <cstdio>
	#include <cstring>

	#include "gaia/ser/ser_json.h"

namespace gaia {
	namespace ecs {
		//! \cond INTERNAL
		namespace detail {
			//! Maximum supported nesting depth for reflected runtime JSON values.
			static constexpr uint32_t RuntimeJsonMaxDepth = 32;

			//! Resolves the primitive JSON serialization type for registered runtime metadata.
			//! \param typeItem Registered runtime type metadata.
			//! \param out Receives the primitive serialization type.
			//! \return True when the metadata resolves to a supported primitive type.
			GAIA_NODISCARD inline bool
			runtime_type_json_type(const ComponentCacheItem& typeItem, ser::serialization_type_id& out) noexcept {
				const auto primitiveType = typeItem.primitive_type();
				if (primitiveType != EntityBad)
					return runtime_primitive_serialization_type(primitiveType, out);
				out = ser::serialization_type_id::ignore;
				return false;
			}

			//! Checks whether reflected metadata represents an 8-bit character value.
			//! \param pType Optional registered runtime type metadata.
			//! \param typeEntity Primitive type entity used when \a pType is null.
			//! \return True when the resolved type is `Char8`.
			GAIA_NODISCARD inline bool
			runtime_json_is_char8_type(const ComponentCacheItem* pType, Entity typeEntity) noexcept {
				ser::serialization_type_id type = ser::serialization_type_id::ignore;
				if (pType != nullptr)
					return runtime_type_json_type(*pType, type) && type == ser::serialization_type_id::c8;
				return runtime_primitive_serialization_type(typeEntity, type) && type == ser::serialization_type_id::c8;
			}

			//! Finds registered runtime metadata for a reflected type.
			//! \param pCache Optional component metadata cache.
			//! \param typeEntity Reflected type entity.
			//! \return Registered type metadata or null when unavailable.
			GAIA_NODISCARD inline const ComponentCacheItem*
			find_runtime_json_type(const ComponentCache* pCache, Entity typeEntity) noexcept {
				return pCache != nullptr ? pCache->find(typeEntity) : nullptr;
			}

			//! Resolves the storage size of a registered or primitive runtime type.
			//! \param pType Optional registered runtime type metadata.
			//! \param typeEntity Primitive type entity used when \a pType is null.
			//! \param outSize Receives the storage size in bytes.
			//! \return True when the type has a known non-zero size.
			GAIA_NODISCARD inline bool
			runtime_json_type_size(const ComponentCacheItem* pType, Entity typeEntity, uint32_t& outSize) noexcept {
				if (pType != nullptr) {
					outSize = pType->comp.size();
					return true;
				}
				outSize = ComponentCacheItem::primitive_type_size(typeEntity);
				return outSize != 0;
			}

			//! Resolved storage layout for one registered runtime field.
			struct RuntimeJsonFieldLayout final {
				//! Registered element type metadata when available.
				const ComponentCacheItem* pType = nullptr;
				//! Reflected element type entity.
				Entity type = EntityBad;
				//! Element size in bytes.
				uint32_t elemSize = 0;
				//! Number of elements represented by the field.
				uint32_t elemCount = 0;
			};

			//! Resolves the effective element type, size, and count for a runtime field.
			//! \param pCache Optional component metadata cache.
			//! \param field Registered field metadata.
			//! \param out Receives the resolved field layout.
			//! \return True when the field has a valid non-empty layout.
			GAIA_NODISCARD inline bool resolve_runtime_json_field_layout(
					const ComponentCache* pCache, const RuntimeFieldDesc& field, RuntimeJsonFieldLayout& out) noexcept {
				out = {};
				const auto* pFieldType = find_runtime_json_type(pCache, field.type);
				out.type = field.type;
				out.pType = pFieldType;
				out.elemCount = ComponentCacheItem::field_element_count(field);

				if (pFieldType != nullptr && pFieldType->typeKind == RuntimeTypeKind::Array) {
					if (field.count != 0)
						return false;
					out.type = pFieldType->element_type();
					out.elemCount = pFieldType->element_count();
					out.pType = find_runtime_json_type(pCache, out.type);
				}

				return out.elemCount != 0 && runtime_json_type_size(out.pType, out.type, out.elemSize);
			}

			//! Reads an integer runtime value as its width-preserving unsigned bit pattern.
			//! \param pData Runtime value bytes.
			//! \param type Reflected integer storage type.
			//! \param valueSize Size of \a pData in bytes.
			//! \param out Receives the normalized bit pattern.
			//! \return True when \a type is a supported integer type and \a valueSize matches it.
			GAIA_NODISCARD inline bool runtime_json_integer_bits(
					const uint8_t* pData, ser::serialization_type_id type, uint32_t valueSize, uint64_t& out) noexcept {
				switch (type) {
					case ser::serialization_type_id::s8:
					case ser::serialization_type_id::u8: {
						if (valueSize != sizeof(uint8_t))
							return false;
						uint8_t value = 0;
						memcpy(&value, pData, sizeof(value));
						out = value;
						return true;
					}
					case ser::serialization_type_id::s16:
					case ser::serialization_type_id::u16: {
						if (valueSize != sizeof(uint16_t))
							return false;
						uint16_t value = 0;
						memcpy(&value, pData, sizeof(value));
						out = value;
						return true;
					}
					case ser::serialization_type_id::s32:
					case ser::serialization_type_id::u32: {
						if (valueSize != sizeof(uint32_t))
							return false;
						uint32_t value = 0;
						memcpy(&value, pData, sizeof(value));
						out = value;
						return true;
					}
					case ser::serialization_type_id::s64:
					case ser::serialization_type_id::u64: {
						if (valueSize != sizeof(uint64_t))
							return false;
						memcpy(&out, pData, sizeof(out));
						return true;
					}
					default:
						return false;
				}
			}

			//! Normalizes a registered runtime constant to its underlying integer width.
			//! \param type Reflected integer storage type.
			//! \param value Registered constant value.
			//! \param out Receives the normalized bit pattern.
			//! \return True when \a type is a supported integer type.
			GAIA_NODISCARD inline bool
			runtime_json_constant_bits(ser::serialization_type_id type, int64_t value, uint64_t& out) noexcept {
				switch (type) {
					case ser::serialization_type_id::s8:
						if (value < INT8_MIN || value > INT8_MAX)
							return false;
						out = (uint8_t)value;
						return true;
					case ser::serialization_type_id::u8:
						if (value < 0 || value > UINT8_MAX)
							return false;
						out = (uint8_t)value;
						return true;
					case ser::serialization_type_id::s16:
						if (value < INT16_MIN || value > INT16_MAX)
							return false;
						out = (uint16_t)value;
						return true;
					case ser::serialization_type_id::u16:
						if (value < 0 || value > UINT16_MAX)
							return false;
						out = (uint16_t)value;
						return true;
					case ser::serialization_type_id::s32:
						if (value < INT32_MIN || value > INT32_MAX)
							return false;
						out = (uint32_t)value;
						return true;
					case ser::serialization_type_id::u32:
						if (value < 0 || (uint64_t)value > UINT32_MAX)
							return false;
						out = (uint32_t)value;
						return true;
					case ser::serialization_type_id::s64:
						out = (uint64_t)value;
						return true;
					case ser::serialization_type_id::u64:
						if (value < 0)
							return false;
						out = (uint64_t)value;
						return true;
					default:
						return false;
				}
			}

			//! Writes a width-preserving integer bit pattern to runtime value bytes.
			//! \param pData Destination runtime value bytes.
			//! \param type Reflected integer storage type.
			//! \param valueSize Size of \a pData in bytes.
			//! \param value Normalized bit pattern to write.
			//! \return True when \a type is a supported integer type and \a valueSize matches it.
			GAIA_NODISCARD inline bool runtime_json_write_integer_bits(
					uint8_t* pData, ser::serialization_type_id type, uint32_t valueSize, uint64_t value) noexcept {
				switch (type) {
					case ser::serialization_type_id::s8:
					case ser::serialization_type_id::u8: {
						if (valueSize != sizeof(uint8_t))
							return false;
						const auto narrowed = (uint8_t)value;
						memcpy(pData, &narrowed, sizeof(narrowed));
						return true;
					}
					case ser::serialization_type_id::s16:
					case ser::serialization_type_id::u16: {
						if (valueSize != sizeof(uint16_t))
							return false;
						const auto narrowed = (uint16_t)value;
						memcpy(pData, &narrowed, sizeof(narrowed));
						return true;
					}
					case ser::serialization_type_id::s32:
					case ser::serialization_type_id::u32: {
						if (valueSize != sizeof(uint32_t))
							return false;
						const auto narrowed = (uint32_t)value;
						memcpy(pData, &narrowed, sizeof(narrowed));
						return true;
					}
					case ser::serialization_type_id::s64:
					case ser::serialization_type_id::u64:
						if (valueSize != sizeof(uint64_t))
							return false;
						memcpy(pData, &value, sizeof(value));
						return true;
					default:
						return false;
				}
			}

			//! Checks whether a registered type is represented by one direct semantic JSON value.
			//! \param item Registered runtime type metadata.
			//! \return True when the value is not represented as a keyed field object.
			GAIA_NODISCARD inline bool runtime_json_is_direct_value(const ComponentCacheItem& item) noexcept {
				switch (item.typeKind) {
					case RuntimeTypeKind::Primitive:
					case RuntimeTypeKind::Enum:
					case RuntimeTypeKind::Bitmask:
					case RuntimeTypeKind::Array:
					case RuntimeTypeKind::Vector:
						return true;
					case RuntimeTypeKind::Opaque:
						return item.opaque_adapter() != nullptr;
					default:
						return false;
				}
			}

			//! Checks whether a registered type can be edited as one runtime JSON leaf.
			//! \param item Registered runtime type metadata.
			//! \return True for supported primitive, enum, and bitmask values.
			GAIA_NODISCARD inline bool runtime_json_leaf_editable(const ComponentCacheItem& item) noexcept {
				return item.typeKind == RuntimeTypeKind::Primitive || item.typeKind == RuntimeTypeKind::Enum ||
							 item.typeKind == RuntimeTypeKind::Bitmask;
			}

			//! Stack-linked node representing a logical diagnostic path segment without heap allocation.
			struct RuntimeJsonDiagPath final {
				//! Parent path node, or nullptr for the root node.
				const RuntimeJsonDiagPath* pParent = nullptr;
				//! Field or component name when \a isIndex is false.
				ser::json_str_view name{};
				//! Sequence element index when \a isIndex is true.
				uint32_t index = 0;
				//! True when this node represents an indexed sequence element.
				bool isIndex = false;

				//! Creates a root diagnostic path node from a string view.
				//! \param rootName Root component or value path.
				RuntimeJsonDiagPath(ser::json_str_view rootName) noexcept:
						pParent(nullptr), name(rootName), index(0), isIndex(false) {}

				//! Creates a child field diagnostic path node.
				//! \param parent Parent diagnostic path node.
				//! \param childName Child field name.
				RuntimeJsonDiagPath(const RuntimeJsonDiagPath& parent, ser::json_str_view childName) noexcept:
						pParent(&parent), name(childName), index(0), isIndex(false) {}

				//! Creates a sequence element diagnostic path node.
				//! \param parent Parent diagnostic path node.
				//! \param elemIndex Sequence element index.
				RuntimeJsonDiagPath(const RuntimeJsonDiagPath& parent, uint32_t elemIndex) noexcept:
						pParent(&parent), name{}, index(elemIndex), isIndex(true) {}
			};

			//! Formats a stack-linked diagnostic path into a dot-and-bracket string.
			//! \param leaf Leaf diagnostic path node.
			//! \return Formatted diagnostic path string.
			GAIA_NODISCARD inline ser::json_str format_runtime_json_diag_path(const RuntimeJsonDiagPath& leaf) {
				cnt::darray_ext<const RuntimeJsonDiagPath*, 32> chain;
				for (const auto* pNode = &leaf; pNode != nullptr; pNode = pNode->pParent)
					chain.push_back(pNode);

				ser::json_str path;
				for (uint32_t idx = chain.size(); idx > 0; --idx) {
					const auto& node = *chain[idx - 1];
					if (node.isIndex) {
						path.append('[');
						char buf[16]{};
						const int len = snprintf(buf, sizeof(buf), "%u", node.index);
						if (len > 0)
							path.append(buf, (uint32_t)len);
						path.append(']');
					} else if (!node.name.empty()) {
						if (!path.empty())
							path.append('.');
						path.append(node.name.data(), node.name.size());
					}
				}
				return path;
			}

			//! Counts elements in the JSON array at the reader's current position without consuming the reader.
			//! \param reader JSON reader positioned at an array value.
			//! \param outCount Receives the element count.
			//! \return True when the current value is a valid JSON array.
			GAIA_NODISCARD inline bool count_runtime_json_array_elements(ser::ser_json& reader, uint32_t& outCount) {
				outCount = 0;
				reader.ws();
				const auto* start = reader.pos();
				const auto* end = reader.end();
				if (start == nullptr || end == nullptr || start > end)
					return false;

				ser::ser_json counter(start, (uint32_t)(end - start));
				if (!counter.expect('['))
					return false;
				counter.ws();
				if (counter.consume(']'))
					return true;

				while (true) {
					if (!counter.skip_value())
						return false;
					++outCount;
					if (counter.consume(','))
						continue;
					return counter.consume(']');
				}
			}

			//! Writes one reflected runtime value recursively.
			//! \param pCache Optional component metadata cache.
			//! \param pType Optional registered type metadata.
			//! \param typeEntity Reflected value type.
			//! \param pData Value storage.
			//! \param valueSize Size of \a pData in bytes.
			//! \param writer JSON writer receiving the value.
			//! \param policy Runtime enum and bitmask presentation policy.
			//! \param depth Current recursive type depth.
			//! \return True when the complete value was serialized.
			inline bool write_runtime_json_value(
					const ComponentCache* pCache, const ComponentCacheItem* pType, Entity typeEntity, const uint8_t* pData,
					uint32_t valueSize, ser::ser_json& writer, const ser::RuntimeJsonPolicy& policy, uint32_t depth);

			//! Writes the value of one field whose layout is already resolved and checked.
			//! \param pCache Optional component metadata cache.
			//! \param field Registered field metadata.
			//! \param layout The field's resolved element type, size, and count.
			//! \param pFieldData Field value storage, `layout.elemSize * layout.elemCount` bytes.
			//! \param writer JSON writer receiving the field value.
			//! \param policy Runtime enum and bitmask presentation policy.
			//! \param depth Current recursive type depth.
			//! \return True when the field was serialized completely.
			inline bool write_runtime_json_field_data(
					const ComponentCache* pCache, const RuntimeFieldDesc& field, const RuntimeJsonFieldLayout& layout,
					const uint8_t* pFieldData, ser::ser_json& writer, const ser::RuntimeJsonPolicy& policy, uint32_t depth) {
				if (layout.elemCount == 1 || field.jsonEncoding == RuntimeJsonEncoding::Utf8String ||
						runtime_json_is_char8_type(layout.pType, layout.type))
					return write_runtime_json_value(
							pCache, layout.pType, layout.type, pFieldData, layout.elemSize * layout.elemCount, writer, policy,
							depth + 1);

				bool ok = true;
				writer.begin_array();
				GAIA_FOR(layout.elemCount) {
					const auto* pElemData = pFieldData + (uintptr_t)layout.elemSize * i;
					ok = write_runtime_json_value(
									 pCache, layout.pType, layout.type, pElemData, layout.elemSize, writer, policy, depth + 1) &&
							 ok;
				}
				writer.end_array();
				return ok;
			}

			//! Writes one field from a reflected struct value.
			//! \param pCache Optional component metadata cache.
			//! \param owner Registered struct metadata.
			//! \param field Registered field metadata.
			//! \param pBase Struct value storage.
			//! \param writer JSON writer receiving the field value.
			//! \param policy Runtime enum and bitmask presentation policy.
			//! \param depth Current recursive type depth.
			//! \return True when the field was serialized completely.
			inline bool write_runtime_json_field(
					const ComponentCache* pCache, const ComponentCacheItem& owner, const RuntimeFieldDesc& field,
					const uint8_t* pBase, ser::ser_json& writer, const ser::RuntimeJsonPolicy& policy, uint32_t depth) {
				RuntimeJsonFieldLayout layout{};
				if (!resolve_runtime_json_field_layout(pCache, field, layout)) {
					writer.value_null();
					return false;
				}

				const auto fieldSize64 = (uint64_t)layout.elemSize * (uint64_t)layout.elemCount;
				const auto end = (uint64_t)field.offset + fieldSize64;
				if (layout.elemSize == 0 || fieldSize64 > UINT32_MAX || end > owner.comp.size()) {
					writer.value_null();
					return false;
				}

				return write_runtime_json_field_data(pCache, field, layout, pBase + field.offset, writer, policy, depth);
			}

			//! Writes a reflected struct as a keyed JSON object.
			//! \param pCache Optional component metadata cache.
			//! \param item Registered struct metadata.
			//! \param pData Struct value storage.
			//! \param writer JSON writer receiving the object.
			//! \param policy Runtime enum and bitmask presentation policy.
			//! \param depth Current recursive type depth.
			//! \return True when every field was serialized completely.
			inline bool write_runtime_json_struct(
					const ComponentCache* pCache, const ComponentCacheItem& item, const uint8_t* pData, ser::ser_json& writer,
					const ser::RuntimeJsonPolicy& policy, uint32_t depth) {
				if (depth >= RuntimeJsonMaxDepth) {
					writer.value_null();
					return false;
				}

				bool ok = true;
				writer.begin_object();
				GAIA_FOR(item.field_count()) {
					const auto* pField = item.field(i);
					GAIA_ASSERT(pField != nullptr);
					const auto& field = *pField;
					const auto fieldName = item.field_name(field);
					writer.key(fieldName.data(), fieldName.size());
					ok = write_runtime_json_field(pCache, item, field, pData, writer, policy, depth + 1) && ok;
				}
				writer.end_object();
				return ok;
			}

			inline bool write_runtime_json_value(
					const ComponentCache* pCache, const ComponentCacheItem* pType, Entity typeEntity, const uint8_t* pData,
					uint32_t valueSize, ser::ser_json& writer, const ser::RuntimeJsonPolicy& policy, uint32_t depth) {
				if (depth >= RuntimeJsonMaxDepth) {
					writer.value_null();
					return false;
				}

				if (pType != nullptr && pType->typeKind == RuntimeTypeKind::Array) {
					const auto elemCount = pType->element_count();
					const auto elementType = pType->element_type();
					const auto* pElementType = find_runtime_json_type(pCache, elementType);
					uint32_t elemSize = 0;
					if (elemCount == 0 || !runtime_json_type_size(pElementType, elementType, elemSize) ||
							(uint64_t)elemSize * elemCount != valueSize) {
						writer.value_null();
						return false;
					}

					bool ok = true;
					writer.begin_array();
					GAIA_FOR(elemCount) {
						const auto* pElemData = pData + (uintptr_t)elemSize * i;
						ok = write_runtime_json_value(
										 pCache, pElementType, elementType, pElemData, elemSize, writer, policy, depth + 1) &&
								 ok;
					}
					writer.end_array();
					return ok;
				}

				if (pType != nullptr && pType->typeKind == RuntimeTypeKind::Vector) {
					const auto* adapter = pType->sequence_adapter();
					const auto elementType = pType->element_type();
					const auto* pElementType = find_runtime_json_type(pCache, elementType);
					if (adapter == nullptr || adapter->count == nullptr || adapter->element == nullptr) {
						writer.value_null();
						return false;
					}
					RuntimeSequenceScope sequence{typeEntity, pData, nullptr, valueSize};
					uint32_t elemCount = 0;
					if (!adapter->count(adapter->ctx, sequence, elemCount)) {
						writer.value_null();
						return false;
					}
					if (pType->jsonEncoding == RuntimeJsonEncoding::Utf8String) {
						if (elementType != Char8) {
							writer.value_null();
							return false;
						}

						ser::json_str text;
						text.reserve(elemCount);
						GAIA_FOR(elemCount) {
							RuntimeSequenceElement element{};
							element.type = elementType;
							if (!adapter->element(adapter->ctx, sequence, i, element) || element.data == nullptr ||
									element.size != sizeof(char) || (element.type != EntityBad && element.type != Char8)) {
								writer.value_null();
								return false;
							}
							text.append(*(const char*)element.data);
						}
						writer.value_string(text.empty() ? "" : text.data(), text.size());
						return true;
					}

					bool ok = true;
					writer.begin_array();
					GAIA_FOR(elemCount) {
						RuntimeSequenceElement element{};
						element.type = elementType;
						if (!adapter->element(adapter->ctx, sequence, i, element)) {
							writer.value_null();
							ok = false;
							continue;
						}
						if (element.type == EntityBad)
							element.type = elementType;
						ok = write_runtime_json_value(
										 pCache, pElementType, element.type, (const uint8_t*)element.data, element.size, writer, policy,
										 depth + 1) &&
								 ok;
					}
					writer.end_array();
					return ok;
				}

				if (pType != nullptr && pType->typeKind == RuntimeTypeKind::Opaque) {
					const auto* adapter = pType->opaque_adapter();
					const auto semanticType = pType->opaque_as_type();
					const auto* pSemanticType = find_runtime_json_type(pCache, semanticType);
					if (adapter == nullptr || adapter->project == nullptr || pSemanticType == nullptr) {
						writer.value_null();
						return false;
					}
					RuntimeOpaqueScope opaque{typeEntity, pData, nullptr, valueSize};
					RuntimeOpaqueValue projected{};
					projected.type = semanticType;
					if (!adapter->project(adapter->ctx, opaque, projected)) {
						writer.value_null();
						return false;
					}
					if (projected.type == EntityBad)
						projected.type = semanticType;
					if (projected.type != semanticType || projected.data == nullptr) {
						writer.value_null();
						return false;
					}
					return write_runtime_json_value(
							pCache, pSemanticType, projected.type, (const uint8_t*)projected.data, projected.size, writer, policy,
							depth + 1);
				}

				if (pType != nullptr && pType->typeKind == RuntimeTypeKind::Struct)
					return write_runtime_json_struct(pCache, *pType, pData, writer, policy, depth + 1);

				ser::serialization_type_id type = ser::serialization_type_id::ignore;
				if (pType != nullptr) {
					if (!runtime_type_json_type(*pType, type)) {
						writer.value_null();
						return false;
					}
				} else if (!runtime_primitive_serialization_type(typeEntity, type)) {
					writer.value_null();
					return false;
				}

				uint64_t valueBits = 0;
				if (pType != nullptr && policy.symbolicEnums && pType->typeKind == RuntimeTypeKind::Enum &&
						runtime_json_integer_bits(pData, type, valueSize, valueBits)) {
					GAIA_FOR(pType->constant_count()) {
						const auto* pConstant = pType->constant(i);
						GAIA_ASSERT(pConstant != nullptr);
						uint64_t constantBits = 0;
						if (runtime_json_constant_bits(type, pConstant->value, constantBits) && constantBits == valueBits) {
							const auto constantName = pType->constant_name(*pConstant);
							writer.value_string(constantName.data(), constantName.size());
							return true;
						}
					}
				}

				if (pType != nullptr && policy.symbolicBitmasks && pType->typeKind == RuntimeTypeKind::Bitmask &&
						runtime_json_integer_bits(pData, type, valueSize, valueBits)) {
					uint64_t remaining = valueBits;
					GAIA_FOR(pType->constant_count()) {
						const auto* pConstant = pType->constant(i);
						GAIA_ASSERT(pConstant != nullptr);
						uint64_t flagBits = 0;
						if (runtime_json_constant_bits(type, pConstant->value, flagBits) && flagBits != 0 &&
								(flagBits & (flagBits - 1)) == 0 && (remaining & flagBits) == flagBits)
							remaining &= ~flagBits;
					}

					if (remaining == 0) {
						writer.begin_array();
						remaining = valueBits;
						GAIA_FOR(pType->constant_count()) {
							const auto* pConstant = pType->constant(i);
							GAIA_ASSERT(pConstant != nullptr);
							uint64_t flagBits = 0;
							if (runtime_json_constant_bits(type, pConstant->value, flagBits) && flagBits != 0 &&
									(flagBits & (flagBits - 1)) == 0 && (remaining & flagBits) == flagBits) {
								const auto constantName = pType->constant_name(*pConstant);
								writer.value_string(constantName.data(), constantName.size());
								remaining &= ~flagBits;
							}
						}
						writer.end_array();
						return true;
					}
				}

				return ser::detail::write_runtime_field_json(writer, pData, type, valueSize);
			}

			//! Values shared while reading nested JSON.
			struct RuntimeJsonReadContext final {
				//! Component type information, when available.
				const ComponentCache* pCache;
				//! JSON reader at the current value.
				ser::ser_json& reader;
				//! Warnings reported while values are read.
				ser::JsonDiagnostics& diagnostics;
				//! Controls whether enum and bitmask names are accepted.
				const ser::RuntimeJsonPolicy& policy;
				//! Becomes false when the JSON is valid but cannot be applied.
				bool& ok;
			};

			//! Reads one reflected runtime value recursively.
			//! \param ctx Shared import state.
			//! \param pType Optional registered type metadata.
			//! \param typeEntity Reflected destination type.
			//! \param pData Destination value storage.
			//! \param valueSize Size of \a pData in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the JSON value is malformed for the expected shape.
			inline bool read_runtime_json_value(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem* pType, Entity typeEntity, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path, uint32_t depth);

			//! Reads a fixed number of contiguous reflected values from a JSON array.
			//! \param ctx Shared import state.
			//! \param pType Optional registered type metadata shared by all elements.
			//! \param typeEntity Reflected element type.
			//! \param pData Storage for the first element.
			//! \param elemSize Size of each element in bytes.
			//! \param elemCount Number of elements required.
			//! \param path Logical array path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the JSON value is malformed for the expected array shape.
			inline bool read_runtime_json_elements(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem* pType, Entity typeEntity, uint8_t* pData,
					uint32_t elemSize, uint32_t elemCount, const RuntimeJsonDiagPath& path, uint32_t depth) {
				auto& reader = ctx.reader;
				if (!reader.expect('['))
					return false;

				GAIA_FOR(elemCount) {
					if (i > 0 && !reader.expect(','))
						return false;

					const RuntimeJsonDiagPath elemPath(path, i);
					auto* pElemData = pData + (uintptr_t)elemSize * i;

					if (!read_runtime_json_value(ctx, pType, typeEntity, pElemData, elemSize, elemPath, depth))
						return false;
				}

				return reader.expect(']');
			}

			//! Reads one numeric value when its reflected type and storage size match \a T.
			//! \tparam T Numeric storage type.
			//! \param type Reflected type of the value.
			//! \param expectedType Reflected type required for \a T.
			//! \param data Value storage.
			//! \param size Size of \a data in bytes.
			//! \param value Receives the value converted to double.
			//! \return True when the type and storage size match.
			template <typename T>
			inline bool
			runtime_patch_numeric_value_as(Entity type, Entity expectedType, const void* data, uint32_t size, double& value) {
				if (type != expectedType || data == nullptr || size != sizeof(T))
					return false;

				T result{};
				memcpy(&result, data, sizeof(result));
				value = (double)result;
				return true;
			}

			//! Reads a supported primitive, enum, or bitmask value as a double for range validation.
			//! \param pType Optional registered type metadata.
			//! \param type Reflected value type.
			//! \param data Value storage.
			//! \param size Size of \a data in bytes.
			//! \param value Receives the converted value.
			//! \return True when the value uses a supported numeric type.
			inline bool runtime_patch_numeric_value(
					const ComponentCacheItem* pType, Entity type, const void* data, uint32_t size, double& value) {
				if (pType != nullptr &&
						(pType->typeKind == RuntimeTypeKind::Enum || pType->typeKind == RuntimeTypeKind::Bitmask))
					type = pType->underlyingType;

				return runtime_patch_numeric_value_as<int8_t>(type, S8, data, size, value) ||
							 runtime_patch_numeric_value_as<uint8_t>(type, U8, data, size, value) ||
							 runtime_patch_numeric_value_as<int16_t>(type, S16, data, size, value) ||
							 runtime_patch_numeric_value_as<uint16_t>(type, U16, data, size, value) ||
							 runtime_patch_numeric_value_as<int32_t>(type, S32, data, size, value) ||
							 runtime_patch_numeric_value_as<uint32_t>(type, U32, data, size, value) ||
							 runtime_patch_numeric_value_as<int64_t>(type, S64, data, size, value) ||
							 runtime_patch_numeric_value_as<uint64_t>(type, U64, data, size, value) ||
							 runtime_patch_numeric_value_as<float>(type, F32, data, size, value) ||
							 runtime_patch_numeric_value_as<double>(type, F64, data, size, value);
			}

			//! Adds one runtime JSON error to diagnostics.
			//! \param diagnostics Diagnostic collection receiving the error.
			//! \param reason Machine-readable error reason.
			//! \param path Logical value path.
			//! \param message Human-readable error message.
			inline void fail_runtime_json(
					ser::JsonDiagnostics& diagnostics, ser::JsonDiagReason reason, const RuntimeJsonDiagPath& path,
					const char* message) {
				if (path.pParent == nullptr && !path.isIndex) {
					diagnostics.add(ser::JsonDiagSeverity::Error, reason, path.name, message);
					return;
				}
				const auto formatted = format_runtime_json_diag_path(path);
				diagnostics.add(ser::JsonDiagSeverity::Error, reason, formatted, message);
			}

			//! Adds one runtime JSON warning to diagnostics.
			//! \param diagnostics Diagnostic collection receiving the warning.
			//! \param reason Machine-readable warning reason.
			//! \param path Logical value path.
			//! \param message Human-readable warning message.
			inline void warn_runtime_json(
					ser::JsonDiagnostics& diagnostics, ser::JsonDiagReason reason, const RuntimeJsonDiagPath& path,
					const char* message) {
				if (path.pParent == nullptr && !path.isIndex) {
					diagnostics.add(ser::JsonDiagSeverity::Warning, reason, path.name, message);
					return;
				}
				const auto formatted = format_runtime_json_diag_path(path);
				diagnostics.add(ser::JsonDiagSeverity::Warning, reason, formatted, message);
			}

			//! Reads one field into a reflected struct value.
			//! \param ctx Shared import state.
			//! \param owner Registered struct metadata.
			//! \param field Registered field metadata.
			//! \param pBase Destination struct storage.
			//! \param path Logical field path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the JSON value is malformed for the expected field shape.
			inline bool read_runtime_json_field(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& owner, const RuntimeFieldDesc& field, uint8_t* pBase,
					const RuntimeJsonDiagPath& path, uint32_t depth) {
				auto& reader = ctx.reader;
				RuntimeJsonFieldLayout layout{};

				if (!resolve_runtime_json_field_layout(ctx.pCache, field, layout)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime field uses an unknown reflected type.");
					return reader.skip_value();
				}

				const auto fieldSize64 = (uint64_t)layout.elemSize * (uint64_t)layout.elemCount;
				const auto end = (uint64_t)field.offset + fieldSize64;

				if (layout.elemSize == 0 || fieldSize64 > UINT32_MAX || end > owner.comp.size()) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime field points outside component size or uses an unsupported type.");
					return reader.skip_value();
				}

				auto* pFieldData = pBase + field.offset;
				const bool ranged = ctx.policy.enforceRanges &&
														(field.flags & (RuntimeFieldFlag_HasMinimum | RuntimeFieldFlag_HasMaximum)) != 0;
				// A ranged field is read into a copy first, so a value out of range never reaches storage.
				cnt::darray_ext<uint8_t, 64> staged;
				auto* pTarget = pFieldData;
				if (ranged) {
					staged.resize((uint32_t)fieldSize64);
					memcpy(staged.data(), pFieldData, (size_t)fieldSize64);
					pTarget = staged.data();
				}

				const bool parsed =
						layout.elemCount == 1 || field.jsonEncoding == RuntimeJsonEncoding::Utf8String ||
										runtime_json_is_char8_type(layout.pType, layout.type)
								? read_runtime_json_value(
											ctx, layout.pType, layout.type, pTarget, (uint32_t)fieldSize64, path, depth + 1)
								: read_runtime_json_elements(
											ctx, layout.pType, layout.type, pTarget, layout.elemSize, layout.elemCount, path, depth + 1);
				if (!parsed || !ranged)
					return parsed;

				GAIA_FOR(layout.elemCount) {
					double number = 0.0;
					if (!runtime_patch_numeric_value(
									layout.pType, layout.type, pTarget + (uintptr_t)layout.elemSize * i, layout.elemSize, number)) {
						ctx.ok = false;
						fail_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::UnsupportedPatchValue, path,
								"Runtime field range applies to a non-numeric field.");
						return true;
					}
					if (((field.flags & RuntimeFieldFlag_HasMinimum) != 0 && number < field.minimum) ||
							((field.flags & RuntimeFieldFlag_HasMaximum) != 0 && number > field.maximum)) {
						ctx.ok = false;
						fail_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::RangeViolation, path,
								"Runtime field value is outside the authored field range.");
						return true;
					}
				}
				memcpy(pFieldData, pTarget, (size_t)fieldSize64);
				return true;
			}

			//! Reports every field of \a item that the struct JSON just read left out.
			//! \param ctx Shared import state.
			//! \param item Registered struct metadata.
			//! \param seen One flag per field of \a item, set for the fields the JSON named.
			//! \param path Logical object path used in diagnostics.
			inline void report_missing_runtime_json_fields(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, const cnt::darray_ext<uint8_t, 64>& seen,
					const RuntimeJsonDiagPath& path) {
				GAIA_FOR(item.field_count()) {
					if (seen[i] != 0)
						continue;
					const auto fieldName = item.field_name(*item.field(i));
					const RuntimeJsonDiagPath fieldPath(path, ser::json_str_view(fieldName.data(), fieldName.size()));
					ctx.ok = false;
					fail_runtime_json(ctx.diagnostics, ser::JsonDiagReason::MissingField, fieldPath, "Runtime field is missing.");
				}
			}

			//! Reads a keyed JSON object into a reflected struct value.
			//! \param ctx Shared import state.
			//! \param item Registered struct metadata.
			//! \param pData Destination struct storage.
			//! \param path Logical object path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the JSON value is malformed for the expected struct shape.
			inline bool read_runtime_json_struct(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, uint8_t* pData, const RuntimeJsonDiagPath& path,
					uint32_t depth) {
				auto& reader = ctx.reader;

				if (depth >= RuntimeJsonMaxDepth) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path, "Runtime JSON nesting is too deep.");
					return reader.skip_value();
				}

				if (reader.parse_null()) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::NullComponentPayload, path, "Runtime object payload is null.");
					return true;
				}

				if (!reader.expect('{'))
					return false;

				// Only a strict import pays for tracking which fields the object names.
				cnt::darray_ext<uint8_t, 64> seen;
				if (ctx.policy.requireAllFields)
					seen.resize(item.field_count(), 0);

				reader.ws();
				if (reader.consume('}')) {
					if (ctx.policy.requireAllFields)
						report_missing_runtime_json_fields(ctx, item, seen, path);
					return true;
				}

				while (true) {
					ser::json_str_view key;
					bool keyFromScratch = false;
					if (!reader.parse_string_view(key, &keyFromScratch))
						return false;

					// Escaped names are temporary, so keep a copy while reading the field value.
					ser::json_str keyStorage;
					if (keyFromScratch) {
						keyStorage.assign(key.data(), key.size());
						key = keyStorage;
					}

					if (!reader.expect(':'))
						return false;

					const auto* pField = item.field(util::str_view(key.data(), (uint32_t)key.size()));
					const RuntimeJsonDiagPath fieldPath(path, key);

					if (pField == nullptr) {
						ctx.ok = false;
						warn_runtime_json(ctx.diagnostics, ser::JsonDiagReason::UnknownField, fieldPath, "Unknown runtime field.");
						if (!reader.skip_value())
							return false;
					} else {
						if (ctx.policy.requireAllFields)
							seen[(uint32_t)(pField - item.field(0))] = 1;
						if (!read_runtime_json_field(ctx, item, *pField, pData, fieldPath, depth + 1))
							return false;
					}

					reader.ws();
					if (reader.consume(','))
						continue;
					if (reader.consume('}'))
						break;
					return false;
				}

				if (ctx.policy.requireAllFields)
					report_missing_runtime_json_fields(ctx, item, seen, path);
				return true;
			}

			//! Reads one reflected fixed-size array.
			//! \param ctx Shared import state.
			//! \param item Registered array metadata.
			//! \param pData Destination array storage.
			//! \param valueSize Size of the destination array in bytes.
			//! \param path Logical array path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the JSON value is malformed for the expected array shape.
			inline bool read_runtime_json_array(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, uint8_t* pData, uint32_t valueSize,
					const RuntimeJsonDiagPath& path, uint32_t depth) {
				const auto elemCount = item.element_count();
				const auto elementType = item.element_type();
				const auto* pElementType = find_runtime_json_type(ctx.pCache, elementType);
				uint32_t elemSize = 0;

				if (elemCount == 0 || !runtime_json_type_size(pElementType, elementType, elemSize) ||
						(uint64_t)elemSize * elemCount != valueSize) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime array payload uses an invalid reflected element type.");
					return ctx.reader.skip_value();
				}

				return read_runtime_json_elements(ctx, pElementType, elementType, pData, elemSize, elemCount, path, depth + 1);
			}

			//! Reads a UTF-8 string through a reflected sequence adapter.
			//! \param ctx Shared import state.
			//! \param item Registered vector metadata.
			//! \param typeEntity Reflected vector type.
			//! \param pData Destination vector storage.
			//! \param valueSize Size of the destination vector object in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \return False when the value is not a JSON string or the required adapter entry points are unavailable.
			inline bool read_runtime_json_utf8_vector(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, Entity typeEntity, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path) {
				const auto* adapter = item.sequence_adapter();
				ser::json_str_view text;

				if (item.element_type() != Char8 || adapter == nullptr || adapter->resize == nullptr ||
						adapter->element == nullptr) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime UTF-8 string cannot be resized or traversed.");
					return false;
				}
				if (!ctx.reader.parse_string_view(text)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::InvalidJson, path,
							"Runtime UTF-8 string payload must be a JSON string.");
					return false;
				}

				RuntimeSequenceScope sequence{typeEntity, pData, pData, valueSize};

				if (!adapter->resize(adapter->ctx, sequence, text.size())) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime UTF-8 string adapter rejected the requested byte count.");
					return true;
				}

				// Escaped text is temporary, so copy its bytes before reading anything else.
				// Each byte is stored as one Char8 element.
				GAIA_FOR(text.size()) {
					RuntimeSequenceElement element{};
					element.type = Char8;

					if (!adapter->element(adapter->ctx, sequence, i, element) || element.mutData == nullptr ||
							element.size != sizeof(char) || (element.type != EntityBad && element.type != Char8)) {
						ctx.ok = false;
						warn_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
								"Runtime UTF-8 string adapter rejected an element.");
						return true;
					}

					*(char*)element.mutData = text.data()[i];

					if (adapter->commitElement != nullptr && !adapter->commitElement(adapter->ctx, sequence, element)) {
						ctx.ok = false;
						warn_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
								"Runtime UTF-8 string adapter rejected element commit.");
						return true;
					}
				}

				return true;
			}

			//! Reads one reflected variable-size sequence.
			//! \param ctx Shared import state.
			//! \param item Registered vector metadata.
			//! \param typeEntity Reflected vector type.
			//! \param pData Destination vector storage.
			//! \param valueSize Size of the destination vector object in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the JSON array or one of its nested values is malformed.
			inline bool read_runtime_json_vector(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, Entity typeEntity, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path, uint32_t depth) {
				if (item.jsonEncoding == RuntimeJsonEncoding::Utf8String)
					return read_runtime_json_utf8_vector(ctx, item, typeEntity, pData, valueSize, path);

				const auto* adapter = item.sequence_adapter();
				const auto elementType = item.element_type();
				const auto* pElementType = find_runtime_json_type(ctx.pCache, elementType);
				uint32_t elemCount = 0;

				ctx.reader.ws();
				if (ctx.reader.eof() || ctx.reader.peek() != '[') {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::InvalidJson, path,
							"Runtime vector payload must be a JSON array.");
					return false;
				}

				if (adapter == nullptr || adapter->resize == nullptr || adapter->element == nullptr) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime vector payload cannot be resized or traversed.");
					return ctx.reader.skip_value();
				}

				// Count first because the adapter must resize the sequence before it can return its elements.
				if (!count_runtime_json_array_elements(ctx.reader, elemCount)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::InvalidJson, path,
							"Runtime vector payload is not a valid JSON array.");
					return false;
				}

				RuntimeSequenceScope sequence{typeEntity, pData, pData, valueSize};

				if (!adapter->resize(adapter->ctx, sequence, elemCount)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime vector adapter rejected the requested element count.");
					return ctx.reader.skip_value();
				}

				if (!ctx.reader.expect('['))
					return false;

				GAIA_FOR(elemCount) {
					if (i > 0 && !ctx.reader.expect(','))
						return false;

					RuntimeSequenceElement element{};
					element.type = elementType;

					if (!adapter->element(adapter->ctx, sequence, i, element) || element.mutData == nullptr) {
						ctx.ok = false;
						warn_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
								"Runtime vector adapter rejected an element.");
						if (!ctx.reader.skip_value())
							return false;
						for (uint32_t j = i + 1; j < elemCount; ++j) {
							if (!ctx.reader.expect(',') || !ctx.reader.skip_value())
								return false;
						}
						return ctx.reader.expect(']');
					}

					if (element.type == EntityBad)
						element.type = elementType;

					const RuntimeJsonDiagPath elemPath(path, i);

					if (!read_runtime_json_value(
									ctx, pElementType, element.type, (uint8_t*)element.mutData, element.size, elemPath, depth + 1))
						return false;

					if (adapter->commitElement != nullptr && !adapter->commitElement(adapter->ctx, sequence, element)) {
						ctx.ok = false;
						warn_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, elemPath,
								"Runtime vector adapter rejected element commit.");
					}
				}

				return ctx.reader.expect(']');
			}

			//! Reads one reflected opaque value through its semantic adapter.
			//! \param ctx Shared import state.
			//! \param item Registered opaque type metadata.
			//! \param typeEntity Reflected opaque type.
			//! \param pData Destination opaque storage.
			//! \param valueSize Size of the destination opaque value in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \param depth Current recursive type depth.
			//! \return False only when the projected JSON value is malformed.
			inline bool read_runtime_json_opaque(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, Entity typeEntity, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path, uint32_t depth) {
				const auto* adapter = item.opaque_adapter();
				const auto semanticType = item.opaque_as_type();
				const auto* pSemanticType = find_runtime_json_type(ctx.pCache, semanticType);

				if (adapter == nullptr || adapter->project == nullptr || pSemanticType == nullptr) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime opaque payload cannot be projected.");
					return ctx.reader.skip_value();
				}

				RuntimeOpaqueScope opaque{typeEntity, pData, pData, valueSize};
				RuntimeOpaqueValue projected{};
				projected.type = semanticType;

				if (!adapter->project(adapter->ctx, opaque, projected) || projected.mutData == nullptr) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime opaque adapter rejected projection.");
					return ctx.reader.skip_value();
				}

				// EntityBad means "use the type from the schema."
				if (projected.type == EntityBad)
					projected.type = semanticType;

				if (projected.type != semanticType) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime opaque adapter projected an unexpected semantic type.");
					return ctx.reader.skip_value();
				}

				// Isolate ok tracking so unrelated warnings in earlier sibling fields do not suppress committing this field.
				bool opaqueOk = true;
				RuntimeJsonReadContext opaqueCtx{ctx.pCache, ctx.reader, ctx.diagnostics, ctx.policy, opaqueOk};
				const bool parsed = read_runtime_json_value(
						opaqueCtx, pSemanticType, projected.type, (uint8_t*)projected.mutData, projected.size, path, depth + 1);
				if (!opaqueOk)
					ctx.ok = false;

				// The adapter may be using a temporary value. Commit it only if this opaque value decoded without issues.
				if (parsed && opaqueOk && adapter->commit != nullptr && !adapter->commit(adapter->ctx, opaque, projected)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path, "Runtime opaque adapter rejected commit.");
				}

				return parsed;
			}

			//! Reads one symbolic enum name.
			//! \param ctx Shared import state.
			//! \param item Registered enum metadata.
			//! \param type Underlying integer storage type.
			//! \param pData Destination enum storage.
			//! \param valueSize Size of the destination enum in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \return False only when the JSON value is not a valid string token.
			inline bool read_runtime_json_enum_symbol(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, ser::serialization_type_id type, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path) {
				ser::json_str_view symbol;
				if (!ctx.reader.parse_string_view(symbol))
					return false;

				const auto* pConstant = item.constant(util::str_view(symbol.data(), (uint32_t)symbol.size()));
				uint64_t constantBits = 0;

				if (pConstant == nullptr || !runtime_json_constant_bits(type, pConstant->value, constantBits) ||
						!runtime_json_write_integer_bits(pData, type, valueSize, constantBits)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::UnknownRuntimeConstant, path,
							"Runtime enum symbol is unknown or incompatible with its underlying type.");
				}

				return true;
			}

			//! Reads one array of symbolic bitmask flags.
			//! \param ctx Shared import state.
			//! \param item Registered bitmask metadata.
			//! \param type Underlying integer storage type.
			//! \param pData Destination bitmask storage.
			//! \param valueSize Size of the destination bitmask in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \return False only when the JSON value is not a well-formed array of strings.
			inline bool read_runtime_json_bitmask_symbols(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem& item, ser::serialization_type_id type, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path) {
				auto& reader = ctx.reader;

				if (!reader.expect('['))
					return false;

				uint64_t valueBits = 0;
				bool symbolsOk = true;

				reader.ws();
				if (!reader.consume(']')) {
					while (true) {
						ser::json_str_view symbol;
						if (!reader.parse_string_view(symbol))
							return false;

						// Keep reading after a bad name so the next JSON value starts in the right place.
						if (symbolsOk) {
							const auto* pConstant = item.constant(util::str_view(symbol.data(), (uint32_t)symbol.size()));
							uint64_t flagBits = 0;

							if (pConstant == nullptr) {
								symbolsOk = false;
								ctx.ok = false;
								warn_runtime_json(
										ctx.diagnostics, ser::JsonDiagReason::UnknownRuntimeConstant, path,
										"Runtime bitmask symbol is unknown.");
							} else if (
									!runtime_json_constant_bits(type, pConstant->value, flagBits) || flagBits == 0 ||
									(flagBits & (flagBits - 1)) != 0 || (valueBits & flagBits) != 0) {
								symbolsOk = false;
								ctx.ok = false;
								warn_runtime_json(
										ctx.diagnostics, ser::JsonDiagReason::InvalidRuntimeConstant, path,
										"Runtime bitmask symbol is not a distinct one-bit flag.");
							} else {
								valueBits |= flagBits;
							}
						}

						reader.ws();
						if (reader.consume(','))
							continue;
						if (reader.consume(']'))
							break;
						return false;
					}
				}

				// Leave the old value alone if any name is invalid.
				if (symbolsOk && !runtime_json_write_integer_bits(pData, type, valueSize, valueBits)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
							"Runtime bitmask symbols are incompatible with the underlying field size.");
				}

				return true;
			}

			//! Reads one primitive, enum, or bitmask runtime value.
			//! \param ctx Shared import state.
			//! \param pType Optional registered type metadata.
			//! \param typeEntity Reflected destination type.
			//! \param pData Destination value storage.
			//! \param valueSize Size of the destination value in bytes.
			//! \param path Logical value path used in diagnostics.
			//! \return False only when the JSON value is malformed for the destination type.
			inline bool read_runtime_json_scalar(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem* pType, Entity typeEntity, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path) {
				ser::serialization_type_id type = ser::serialization_type_id::ignore;

				if (pType != nullptr) {
					if (!runtime_type_json_type(*pType, type)) {
						ctx.ok = false;
						warn_runtime_json(
								ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path,
								"Runtime field uses an unsupported reflected type.");
						return ctx.reader.skip_value();
					}
				} else if (!runtime_primitive_serialization_type(typeEntity, type)) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path, "Runtime field type is unknown.");
					return ctx.reader.skip_value();
				}

				ctx.reader.ws();
				// Names are optional. Numbers still work for enum and bitmask values.
				if (pType != nullptr && ctx.policy.symbolicEnums && pType->typeKind == RuntimeTypeKind::Enum &&
						!ctx.reader.eof() && ctx.reader.peek() == '"')
					return read_runtime_json_enum_symbol(ctx, *pType, type, pData, valueSize, path);
				if (pType != nullptr && ctx.policy.symbolicBitmasks && pType->typeKind == RuntimeTypeKind::Bitmask &&
						!ctx.reader.eof() && ctx.reader.peek() == '[')
					return read_runtime_json_bitmask_symbols(ctx, *pType, type, pData, valueSize, path);

				// Valid JSON can still lose data when it is converted to the field's type.
				bool fieldOk = true;
				if (!ser::detail::read_runtime_field_json(ctx.reader, pData, type, valueSize, fieldOk)) {
					// The import stops here, so name the field the author has to fix.
					fail_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::InvalidJson, path,
							"Runtime field value is not the JSON kind its type needs.");
					return false;
				}

				if (!fieldOk) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldValueAdjusted, path,
							"Field value was lossy, truncated, or unsupported for the target runtime field type.");
				}

				return true;
			}

			inline bool read_runtime_json_value(
					RuntimeJsonReadContext& ctx, const ComponentCacheItem* pType, Entity typeEntity, uint8_t* pData,
					uint32_t valueSize, const RuntimeJsonDiagPath& path, uint32_t depth) {
				if (depth >= RuntimeJsonMaxDepth) {
					ctx.ok = false;
					warn_runtime_json(
							ctx.diagnostics, ser::JsonDiagReason::FieldOutOfBounds, path, "Runtime JSON nesting is too deep.");
					return ctx.reader.skip_value();
				}

				if (pType != nullptr) {
					switch (pType->typeKind) {
						case RuntimeTypeKind::Array:
							return read_runtime_json_array(ctx, *pType, pData, valueSize, path, depth);
						case RuntimeTypeKind::Vector:
							return read_runtime_json_vector(ctx, *pType, typeEntity, pData, valueSize, path, depth);
						case RuntimeTypeKind::Opaque:
							return read_runtime_json_opaque(ctx, *pType, typeEntity, pData, valueSize, path, depth);
						case RuntimeTypeKind::Struct:
							return read_runtime_json_struct(ctx, *pType, pData, path, depth + 1);
						default:
							break;
					}
				}

				return read_runtime_json_scalar(ctx, pType, typeEntity, pData, valueSize, path);
			}
		} // namespace detail
		//! \endcond

		//! Serializes a single component instance into key/value JSON using runtime field metadata in \a item.
		//! \param item Component metadata and optional runtime fields.
		//! \param pComponentData Pointer to one component value.
		//! \param writer Destination JSON writer.
		//! \param policy Explicit symbolic presentation policy.
		//! \return False when some field types are unsupported or out of bounds. Those fields are emitted as null.
		inline bool component_to_json(
				const ComponentCacheItem& item, const void* pComponentData, ser::ser_json& writer,
				const ser::RuntimeJsonPolicy& policy = {}) {
			GAIA_ASSERT(pComponentData != nullptr);
			if (pComponentData == nullptr)
				return false;

			return detail::write_runtime_json_value(
					item.owner_cache(), &item, item.entity, reinterpret_cast<const uint8_t*>(pComponentData), item.comp.size(),
					writer, policy, 0);
		}

		//! Convenience overload returning JSON as a string.
		//! \param item Component metadata and optional runtime fields.
		//! \param pComponentData Pointer to one component value.
		//! \param ok Receives whether the component value was serialized completely.
		//! \return The serialized JSON value.
		inline ser::json_str component_to_json(const ComponentCacheItem& item, const void* pComponentData, bool& ok) {
			ser::ser_json writer;
			ok = component_to_json(item, pComponentData, writer);
			return writer.str();
		}

		//! Deserializes a single component instance from a JSON object previously emitted by component_to_json()
		//! or from a raw payload object in the form {"$raw":[...]}.
		//! \param item Component metadata and optional runtime fields.
		//! \param pComponentData Pointer to destination component memory for exactly one component instance.
		//! \param reader JSON parser positioned at the beginning of the component JSON value.
		//! \param diagnostics Receives structured warnings/errors for lossy or unsupported payload content.
		//! \param policy Explicit symbolic import policy.
		//! \param componentPath Logical component path used in diagnostics.
		//! \return False only when JSON is malformed for the expected component payload shape.
		inline bool json_to_component(
				const ComponentCacheItem& item, void* pComponentData, ser::ser_json& reader, ser::JsonDiagnostics& diagnostics,
				const ser::RuntimeJsonPolicy& policy = {}, ser::json_str_view componentPath = {}) {
			GAIA_ASSERT(pComponentData != nullptr);
			if (pComponentData == nullptr)
				return false;

			const detail::RuntimeJsonDiagPath rootPath(componentPath);

			if (reader.parse_null()) {
				detail::warn_runtime_json(
						diagnostics, ser::JsonDiagReason::NullComponentPayload, rootPath, "Component payload is null.");
				return true;
			}

			if (detail::runtime_json_is_direct_value(item)) {
				bool ok = true;
				detail::RuntimeJsonReadContext ctx{item.owner_cache(), reader, diagnostics, policy, ok};
				return detail::read_runtime_json_value(
						ctx, &item, item.entity, reinterpret_cast<uint8_t*>(pComponentData), item.comp.size(), rootPath, 0);
			}

			bool rawFound = false;
			bool fieldFound = false;
			bool ok = true;

			detail::RuntimeJsonReadContext ctx{item.owner_cache(), reader, diagnostics, policy, ok};
			ser::ser_buffer_binary rawPayload;
			auto* pBase = reinterpret_cast<uint8_t*>(pComponentData);

			if (!reader.expect('{'))
				return false;

			// Only a strict import pays for tracking which fields the object names.
			const bool requireAllFields = policy.requireAllFields && item.field_count() != 0 && item.comp.soa() == 0;
			cnt::darray_ext<uint8_t, 64> seen;
			if (requireAllFields)
				seen.resize(item.field_count(), 0);

			reader.ws();
			if (reader.consume('}')) {
				detail::warn_runtime_json(
						diagnostics, ser::JsonDiagReason::MissingRuntimeFieldsOrRawPayload, rootPath,
						"Component object is empty and contains no runtime fields or $raw payload.");
				if (requireAllFields)
					detail::report_missing_runtime_json_fields(ctx, item, seen, rootPath);
				return true;
			}

			while (true) {
				ser::json_str_view key;
				bool keyFromScratch = false;
				if (!reader.parse_string_view(key, &keyFromScratch))
					return false;

				// Escaped names are temporary, so keep a copy while reading the component value.
				ser::json_str keyStorage;
				if (keyFromScratch) {
					keyStorage.assign(key.data(), key.size());
					key = keyStorage;
				}

				if (!reader.expect(':'))
					return false;

				const detail::RuntimeJsonDiagPath fieldPath(rootPath, key);

				if (key == "$raw") {
					rawFound = true;
					if (!ser::detail::parse_json_byte_array(reader, rawPayload))
						return false;
				} else if (item.field_count() != 0 && item.comp.soa() == 0) {
					const auto* pField = item.field(util::str_view(key.data(), (uint32_t)key.size()));
					if (pField == nullptr) {
						ok = false;
						detail::warn_runtime_json(
								diagnostics, ser::JsonDiagReason::UnknownField, fieldPath, "Unknown runtime field.");
						if (!reader.skip_value())
							return false;
					} else {
						fieldFound = true;
						if (requireAllFields)
							seen[(uint32_t)(pField - item.field(0))] = 1;
						if (!detail::read_runtime_json_field(ctx, item, *pField, pBase, fieldPath, 0))
							return false;
					}
				} else {
					ok = false;
					detail::warn_runtime_json(
							diagnostics, ser::JsonDiagReason::MissingRuntimeFieldsOrRawPayload, fieldPath,
							"Runtime field metadata is unavailable for keyed field payloads.");
					if (!reader.skip_value())
						return false;
				}

				reader.ws();
				if (reader.consume(','))
					continue;
				if (reader.consume('}'))
					break;
				return false;
			}

			if (rawFound) {
				const detail::RuntimeJsonDiagPath rawPath(rootPath, ser::json_str_view("$raw", 4));
				if (item.comp.soa() != 0) {
					detail::warn_runtime_json(
							diagnostics, ser::JsonDiagReason::SoaRawUnsupported, rawPath,
							"$raw payload is not supported for SoA components.");
					return true;
				}

				// Apply $raw last. If both forms are present, $raw wins regardless of key order.
				auto s = ser::make_serializer(rawPayload);
				s.seek(0);
				item.load(s, pBase, 0, 1, 1);
				if (s.failed()) {
					detail::fail_runtime_json(
							diagnostics, ser::JsonDiagReason::InvalidJson, rawPath, "$raw payload is truncated or invalid.");
					return false;
				}
			}

			if (!rawFound && !fieldFound)
				detail::warn_runtime_json(
						diagnostics, ser::JsonDiagReason::MissingRuntimeFieldsOrRawPayload, rootPath,
						"Component payload contains neither recognized runtime fields nor $raw data.");
			// A $raw payload sets every byte, so it leaves no field missing.
			if (requireAllFields && !rawFound)
				detail::report_missing_runtime_json_fields(ctx, item, seen, rootPath);

			return true;
		}

		//! Convenience overload reporting best-effort status as a boolean.
		//! \param item Component metadata and optional runtime fields.
		//! \param pComponentData Pointer to destination component memory.
		//! \param reader JSON parser positioned at the component value.
		//! \param ok Receives whether import completed without diagnostics.
		//! \return False only when the JSON shape is malformed.
		inline bool
		json_to_component(const ComponentCacheItem& item, void* pComponentData, ser::ser_json& reader, bool& ok) {
			ser::JsonDiagnostics diagnostics;
			const bool parsed = json_to_component(item, pComponentData, reader, diagnostics);

			ok = !diagnostics.has_issues();
			return parsed;
		}

		inline bool
		World::save_json(ser::ser_json& writer, ser::JsonSaveFlags flags, const ser::RuntimeJsonPolicy& policy) const {
			bool ok = true;
			const bool includeBinarySnapshot = (flags & ser::JsonSaveFlags::BinarySnapshot) != 0;
			const bool allowRawFallback = (flags & ser::JsonSaveFlags::RawFallback) != 0;

			auto write_component_key = [&](Entity component, const ComponentCacheItem* pItem) {
				if (!component.pair()) {
					// A plain entity used as a tag has no component cache item, so it goes by its entity name
					const auto componentName = pItem != nullptr ? comp_cache().symbol_name(*pItem) : name(component);
					if (componentName.empty())
						return false;
					writer.key(componentName.data(), componentName.size());
					return true;
				}

				const auto relation = pair_rel(*this, component);
				auto relationName = symbol(relation);
				if (relationName.empty())
					relationName = name(relation);
				const auto target = pair_tgt(*this, component);
				auto targetName = symbol(target);
				if (targetName.empty())
					targetName = name(target);
				if (relationName.empty() || targetName.empty())
					return false;

				util::str pairName;
				pairName.append("(");
				pairName.append(relationName.data(), relationName.size());
				pairName.append(",");
				pairName.append(targetName.data(), targetName.size());
				pairName.append(")");
				writer.key(pairName.data(), pairName.size());
				return true;
			};

			ser::ser_buffer_binary rawScratch;
			auto write_raw_component = [&](const ComponentCacheItem& item, const uint8_t* pData, uint32_t from, uint32_t to,
																		 uint32_t cap) {
				rawScratch.reset();
				auto s = ser::make_serializer(rawScratch);
				item.save(s, pData, from, to, cap);

				writer.begin_object();
				writer.key("$raw");
				writer.value_byte_array(rawScratch.data(), rawScratch.bytes());
				writer.end_object();
			};

			auto write_sparse_component_value =
					[&](Entity owner, const SparseComponentStoreErased* pStore, const ComponentCacheItem& item) {
						if (item.comp.size() == 0) {
							writer.value_bool(true);
							return;
						}

						const auto* pData = pStore != nullptr ? (const uint8_t*)pStore->func_get(pStore->pStore, owner) : nullptr;
						GAIA_ASSERT(pData != nullptr);
						if (pData == nullptr) {
							writer.value_null();
							ok = false;
							return;
						}

						if (item.field_count() != 0 || detail::runtime_json_is_direct_value(item))
							ok = ecs::component_to_json(item, pData, writer, policy) && ok;
						else if (allowRawFallback)
							write_raw_component(item, pData, 0, 1, 1);
						else {
							writer.value_null();
							ok = false;
						}
					};

			struct ArchColJsonMeta {
				const ComponentCacheItem* pItem = nullptr;
				const SparseComponentStoreErased* pSparseStore = nullptr;
				util::str_view keyView{};
				util::str ownedPairKey;
				bool keyMissing = false;
				bool isPair = false;
				bool isTag = false;
				bool isSparse = false;
				bool isSemantic = false;
			};

			// Non-fragmenting ids are absent from archetype component lists. Index their owners once so
			// each value can still be emitted inside its owner's normal semantic JSON entry.
			EntityArrayMap nonFragmentingSparseByOwner;
			for (const auto& [compKey, store]: m_sparseComponentsByComp) {
				const auto component = compKey.entity();
				if (!component_is_non_fragmenting(component) || store.func_count(store.pStore) == 0)
					continue;

				cnt::darray<Entity> owners;
				store.func_collect_entities(store.pStore, owners);
				for (auto owner: owners) {
					if (valid(owner))
						nonFragmentingSparseByOwner[EntityLookupKey(owner)].push_back(component);
				}
			}
			for (auto& [owner, components]: nonFragmentingSparseByOwner) {
				(void)owner;
				core::sort(components, core::is_smaller<Entity>{});
			}

			ser::bin_stream binarySnapshot;
			if (includeBinarySnapshot) {
				auto s = ser::make_serializer(binarySnapshot);
				s.reset();
				save_to(s);
			}

			writer.clear();
			writer.begin_object();
			writer.key("format");
			writer.value_int(WorldSerializerJSONVersion);
			writer.key("worldVersion");
			writer.value_int(m_worldVersion);
			if (includeBinarySnapshot) {
				writer.key("binary");
				writer.value_byte_array((const uint8_t*)binarySnapshot.data(), binarySnapshot.bytes());
			}
			writer.key("archetypes");
			writer.begin_array();

			for (const auto* pArchetype: m_archetypes) {
				if (pArchetype == nullptr || pArchetype->chunks().empty())
					continue;

				writer.begin_object();
				writer.key("id");
				writer.value_int((uint32_t)pArchetype->id());
				writer.key("hash");
				writer.value_int((uint64_t)pArchetype->lookup_hash().hash);

				writer.key("components");
				writer.begin_array();
				{
					for (const auto entity: pArchetype->ids_view()) {
						const auto itemName = name(entity);
						if (!itemName.empty())
							writer.value_string(itemName.data(), itemName.size());
						else
							writer.value_string("<unnamed>");
					}
				}
				writer.end_array();

				writer.key("entities");
				writer.begin_array();
				{
					const Chunk* pFirstChunk = nullptr;
					for (const auto* pChunk: pArchetype->chunks()) {
						if (pChunk != nullptr && !pChunk->empty()) {
							pFirstChunk = pChunk;
							break;
						}
					}

					cnt::darray_ext<ArchColJsonMeta, ChunkHeader::MAX_COMPONENTS> colMeta;
					if (pFirstChunk != nullptr) {
						const auto firstRecs = pFirstChunk->comp_rec_view();
						const auto firstIds = pFirstChunk->ids_view();
						colMeta.resize((uint32_t)firstRecs.size());
						GAIA_FOR_((uint32_t)firstRecs.size(), j) {
							auto& col = colMeta[j];
							const auto& rec = firstRecs[j];
							const auto component = firstIds[j];
							col.pItem = rec.pItem;
							col.isPair = component.pair();
							col.isTag = rec.comp.size() == 0;

							if (!col.isPair) {
								const auto componentName =
										rec.pItem != nullptr ? comp_cache().symbol_name(*rec.pItem) : name(component);
								if (componentName.empty())
									col.keyMissing = true;
								else
									col.keyView = componentName;
							} else {
								const auto relation = pair_rel(*this, component);
								auto relationName = symbol(relation);
								if (relationName.empty())
									relationName = name(relation);
								const auto target = pair_tgt(*this, component);
								auto targetName = symbol(target);
								if (targetName.empty())
									targetName = name(target);
								if (relationName.empty() || targetName.empty()) {
									col.keyMissing = true;
								} else {
									col.ownedPairKey.reserve(relationName.size() + targetName.size() + 3U);
									col.ownedPairKey.append("(");
									col.ownedPairKey.append(relationName.data(), relationName.size());
									col.ownedPairKey.append(",");
									col.ownedPairKey.append(targetName.data(), targetName.size());
									col.ownedPairKey.append(")");
									col.keyView = util::str_view(col.ownedPairKey.data(), col.ownedPairKey.size());
								}
							}

							if (!col.isTag) {
								GAIA_ASSERT(rec.pItem != nullptr);
								col.isSparse = gaia::ecs::component_uses_sparse_storage(rec.comp);
								if (col.isSparse)
									col.pSparseStore = sparse_component_store_erased(component);
								else
									col.isSemantic =
											(rec.pItem->field_count() != 0 || detail::runtime_json_is_direct_value(*rec.pItem)) &&
											rec.comp.soa() == 0;
							}
						}
					}

					const bool hasNonFragSparse = !nonFragmentingSparseByOwner.empty();
					for (const auto* pChunk: pArchetype->chunks()) {
						if (pChunk == nullptr || pChunk->empty())
							continue;

						const auto ents = pChunk->entity_view();
						const auto recs = pChunk->comp_rec_view();
						GAIA_ASSERT(recs.size() == colMeta.size());
						GAIA_FOR((uint32_t)ents.size()) {
							const auto entity = ents[i];

							writer.begin_object();
							{
								writer.key("entity");
								{
									writer.begin_object();
									writer.key("id");
									writer.value_int(entity.id());
									writer.key("gen");
									writer.value_int(entity.gen());
									writer.key("pair");
									writer.value_bool(entity.pair());
									const auto entityName = name(entity);
									if (!entityName.empty()) {
										writer.key("name");
										writer.value_string(entityName.data(), entityName.size());
									}
									writer.end_object();
								}

								writer.key("components");
								writer.begin_object();
								{
									GAIA_FOR_((uint32_t)recs.size(), j) {
										const auto& col = colMeta[j];
										if (col.keyMissing) {
											writer.key("<unnamed>");
											if (col.isPair && !includeBinarySnapshot)
												ok = false;
										} else {
											writer.key(col.keyView.data(), col.keyView.size());
										}

										// Tags have no associated payload.
										if (col.isTag) {
											writer.value_bool(true);
											continue;
										}

										// Components with a payload are always registered in the component cache.
										GAIA_ASSERT(col.pItem != nullptr);
										const auto& item = *col.pItem;
										if (col.isSparse) {
											write_sparse_component_value(entity, col.pSparseStore, item);
											continue;
										}

										const auto row = i;

										if (col.isSemantic) {
											const auto* pCompData = pChunk->comp_ptr(j, row);
											ok = ecs::component_to_json(item, pCompData, writer, policy) && ok;
										} else {
											if (allowRawFallback)
												write_raw_component(item, recs[j].pData, row, row + 1, pChunk->capacity());
											else {
												writer.value_null();
												ok = false;
											}
										}
									}

									if (hasNonFragSparse) {
										const auto sparseIt = nonFragmentingSparseByOwner.find(EntityLookupKey(entity));
										if (sparseIt != nonFragmentingSparseByOwner.end()) {
											for (auto component: sparseIt->second) {
												// Non-exclusive Sparse + DontFragment pairs also live on the entity's archetype, so avoid duplicates.
												if (pArchetype->has(component))
													continue;

												const auto* pItem =
														component.pair() ? comp_cache().find_pair_payload(component) : comp_cache().find(component);
												if (!write_component_key(component, pItem)) {
													writer.key("<unnamed>");
													if (component.pair() && !includeBinarySnapshot)
														ok = false;
												}
												if (pItem == nullptr || pItem->comp.size() == 0)
													writer.value_bool(true);
												else
													write_sparse_component_value(entity, sparse_component_store_erased(component), *pItem);
											}
										}
									}
									writer.end_object();
								}
							}
							writer.end_object();
						}
					}
				}

				writer.end_array();
				writer.end_object();
			}

			writer.end_array();
			writer.end_object();
			return ok;
		}

		inline ser::json_str World::save_json(bool& ok, ser::JsonSaveFlags flags) const {
			ser::ser_json writer;
			ok = save_json(writer, flags);
			return writer.str();
		}

		inline bool World::load_json(
				const char* json, uint32_t len, ser::JsonDiagnostics& diagnostics, const ser::RuntimeJsonPolicy& policy) {
			diagnostics.clear();
			if (json == nullptr)
				return false;
			if (len == 0) {
				diagnostics.add(
						ser::JsonDiagSeverity::Error, ser::JsonDiagReason::InvalidJson, "$",
						"Input JSON length must be provided and non-zero.");
				return false;
			}

			const auto dataLen = len;
			auto warn = [&](ser::JsonDiagReason reason, ser::json_str_view path, const char* message) {
				diagnostics.add(ser::JsonDiagSeverity::Warning, reason, path, message);
			};
			auto error = [&](ser::JsonDiagReason reason, ser::json_str_view path, const char* message) {
				diagnostics.add(ser::JsonDiagSeverity::Error, reason, path, message);
			};

			ser::bin_stream binarySnapshot;
			bool hasBinarySnapshot = false;
			cnt::darray_ext<ser::json_str_view, 2> archetypeSlices;

			// Validate top-level metadata, collect any binary snapshot, and locate archetype slices in one pass.
			{
				ser::ser_json header(json, dataLen);
				if (!header.expect('{')) {
					error(ser::JsonDiagReason::InvalidJson, "$", "Root JSON value must be an object.");
					return false;
				}

				bool hasFormat = false;
				uint32_t formatValue = 0;

				header.ws();
				if (!header.consume('}')) {
					while (true) {
						ser::json_str_view key;
						if (!header.parse_string_view(key))
							return false;
						if (!header.expect(':'))
							return false;

						if (key == "format") {
							double d = 0.0;
							if (!header.parse_number(d))
								return false;
							if (d < 0.0 || d > 4294967295.0)
								return false;
							const auto v = (uint32_t)d;
							if ((double)v != d)
								return false;
							formatValue = v;
							hasFormat = true;
						} else if (key == "binary") {
							if (hasBinarySnapshot)
								return false;
							hasBinarySnapshot = true;
							if (!ser::detail::parse_json_byte_array(header, binarySnapshot))
								return false;
						} else if (key == "archetypes") {
							header.ws();
							const char* archBegin = header.pos();
							if (!header.skip_value())
								return false;
							const char* archEnd = header.pos();
							if (archBegin == nullptr || archEnd == nullptr || archEnd < archBegin)
								return false;
							archetypeSlices.push_back(ser::json_str_view(archBegin, (uint32_t)(archEnd - archBegin)));
						} else {
							if (!header.skip_value())
								return false;
						}

						header.ws();
						if (header.consume(','))
							continue;
						if (header.consume('}'))
							break;
						return false;
					}
				}

				header.ws();
				if (!header.eof())
					return false;

				if (!hasFormat) {
					error(ser::JsonDiagReason::MissingFormatField, "$.format", "Missing required 'format' field.");
					return false;
				}

				if (formatValue != WorldSerializerJSONVersion) {
					error(
							ser::JsonDiagReason::UnsupportedFormatVersion, "$.format",
							"Unsupported format version. Expected numeric value 1.");
					return false;
				}
			}

			if (hasBinarySnapshot) {
				if (!load(binarySnapshot)) {
					error(ser::JsonDiagReason::InvalidJson, "$.binary", "Binary world snapshot is invalid or incompatible.");
					return false;
				}
				return true;
			}

			if (archetypeSlices.empty()) {
				error(ser::JsonDiagReason::MissingArchetypesSection, "$.archetypes", "Missing required 'archetypes' section.");
				return false;
			}

			// Fallback: semantic world JSON parser over the located archetype slices.
			ser::ser_json jp;

			struct ResolvedJsonComp {
				Entity component = EntityBad;
				const ComponentCacheItem* pItem = nullptr;
				bool isInternal = false;
				bool isSparse = false;
				bool isTag = false;
			};

			// Component names from unescaped JSON keys point into the immutable input buffer for the entire load.
			cnt::map<core::StringLookupKey, ResolvedJsonComp> resolvedCompCache;

			auto resolve_component_entry = [&](ser::json_str_view compName, bool compNameFromScratch) -> ResolvedJsonComp {
				const core::StringLookupKey lookupKey(compName.data(), compName.size(), 0);
				const auto it = resolvedCompCache.find(lookupKey);
				if (it != resolvedCompCache.end())
					return it->second;

				ResolvedJsonComp entry{};
				const auto componentName = util::str_view(compName.data(), compName.size());
				const bool nameIsInternal = ComponentCache::is_internal_symbol(componentName);
				const auto componentEntity = nameIsInternal ? EntityBad : name_to_entity({compName.data(), compName.size()});
				const bool componentEntityUsable =
						componentEntity != EntityBad && componentEntity != All && !is_wildcard(componentEntity);

				const ComponentCacheItem* pItem = nullptr;
				if (componentEntityUsable) {
					if (componentEntity.pair())
						pItem = comp_cache().find_pair_payload(componentEntity);
					else
						pItem = comp_cache().find(componentEntity);
				}

				const auto itemName = pItem != nullptr ? comp_cache().symbol_name(*pItem) : util::str_view{};
				const bool itemIsInternal = ComponentCache::is_internal_symbol(itemName);
				const auto relationName =
						componentEntityUsable && componentEntity.pair() ? symbol(pair_rel(*this, componentEntity)) : util::str_view{};
				const bool relationIsInternal = ComponentCache::is_internal_symbol(relationName);

				entry.component = componentEntity;
				entry.pItem = pItem;
				entry.isInternal = nameIsInternal || itemIsInternal || relationIsInternal;
				if (pItem != nullptr) {
					entry.isTag = pItem->comp.size() == 0;
					entry.isSparse = !entry.isTag && gaia::ecs::component_uses_sparse_storage(pItem->comp);
				}

				// Only cache resolved registered components or internal symbols backed by the immutable input buffer.
				if (!compNameFromScratch && (entry.isInternal || entry.pItem != nullptr))
					resolvedCompCache.emplace(lookupKey, entry);
				return entry;
			};

			struct ComponentApplyInput {
				Entity entity = EntityBad;
				Entity component = EntityBad;
				const ComponentCacheItem& item;
				bool isSparse = false;
				ser::json_str_view compPath;
				ser::ser_json& reader;
			};

			auto parse_and_apply_component_value = [&](const ComponentApplyInput& in) -> bool {
				in.reader.ws();
				if (in.reader.eof())
					return false;

				if (in.reader.parse_null()) {
					warn(
							ser::JsonDiagReason::NullComponentPayload, in.compPath,
							"Null component payload is ignored in semantic mode.");
					return true;
				}

				uint8_t* pRowData = nullptr;
				if (in.isSparse) {
					if (!has_direct(in.entity, in.component)) {
						(void)add_sparse_component_inter(in.entity, in.component, sparse_storage_mode(in.component), [&]() {
							auto& store = sparse_component_store_erased_mut(in.component, in.item);
							pRowData = (uint8_t*)store.func_add(store.pStore, in.entity);
						});
					}
					if (pRowData == nullptr) {
						auto& store = sparse_component_store_erased_mut(in.component, in.item);
						pRowData = (uint8_t*)store.func_mut(store.pStore, in.entity);
					}
				} else {
					if (!has_direct(in.entity, in.component)) {
						if (in.component.pair())
							add(in.entity, Pair(pair_rel(*this, in.component), pair_tgt(*this, in.component)));
						else
							add(in.entity, in.component);
					}

					auto& ec = fetch(in.entity);
					const auto compIdx = core::get_index(ec.pChunk->ids_view(), in.component);
					if (compIdx != BadIndex)
						pRowData = ec.pChunk->comp_ptr_mut(compIdx, ec.row);
				}

				if (pRowData == nullptr) {
					warn(
							ser::JsonDiagReason::MissingComponentStorage, in.compPath,
							"Component storage is unavailable on the target entity.");
					return in.reader.skip_value();
				}

				if (!ecs::json_to_component(in.item, pRowData, in.reader, diagnostics, policy, in.compPath))
					return false;

				return true;
			};

			struct EntityParseState {
				bool isPair = false;
				bool hasEntityMeta = false;
				ser::json_str entityName;
				Entity entity = EntityBad;
				bool created = false;
			};

			auto parse_entity_meta = [&](EntityParseState& state) -> bool {
				if (!jp.expect('{'))
					return false;

				state.hasEntityMeta = true;
				jp.ws();
				if (jp.consume('}'))
					return true;

				while (true) {
					ser::json_str_view key;
					if (!jp.parse_string_view(key))
						return false;
					if (!jp.expect(':'))
						return false;

					if (key == "pair") {
						if (!jp.parse_bool(state.isPair))
							return false;
					} else if (key == "name") {
						if (!jp.parse_string(state.entityName))
							return false;
					} else {
						if (!jp.skip_value())
							return false;
					}

					jp.ws();
					if (jp.consume(','))
						continue;
					if (jp.consume('}'))
						break;
					return false;
				}

				return true;
			};

			auto parse_components_for_entity = [&](ser::ser_json& reader, EntityParseState& state) -> bool {
				if (!reader.expect('{'))
					return false;

				reader.ws();
				if (reader.consume('}'))
					return true;

				while (true) {
					ser::json_str_view compName;
					bool compNameFromScratch = false;
					if (!reader.parse_string_view(compName, &compNameFromScratch))
						return false;

					// Escaped names are temporary, so keep a copy while reading the component value.
					ser::json_str compNameStorage;
					if (compNameFromScratch) {
						compNameStorage.assign(compName.data(), compName.size());
						compName = compNameStorage;
					}

					if (!reader.expect(':'))
						return false;

					if (state.isPair) {
						if (!reader.skip_value())
							return false;
					} else {
						const auto resolved = resolve_component_entry(compName, compNameFromScratch);
						if (resolved.isInternal) {
							if (!reader.skip_value())
								return false;
						} else if (resolved.pItem == nullptr) {
							warn(
									ser::JsonDiagReason::UnknownComponent, compName,
									"Component is not registered in the component cache.");
							if (!reader.skip_value())
								return false;
						} else if (resolved.isTag) {
							// Ignore tag-only components in semantic mode for now.
							warn(
									ser::JsonDiagReason::TagComponentUnsupported, compName,
									"Tag-only component semantic JSON loading is currently unsupported.");
							if (!reader.skip_value())
								return false;
						} else {
							if (!state.created) {
								state.entity = add();
								state.created = true;

								if (!state.entityName.empty()) {
									const auto nameLen = (uint32_t)state.entityName.size();
									bool invalidName = nameLen >= ComponentCacheItem::MaxNameLength;
									if (!invalidName) {
										GAIA_FOR(nameLen) {
											if (state.entityName.data()[i] == '.') {
												invalidName = true;
												break;
											}
										}
									}
									if (invalidName) {
										warn(
												ser::JsonDiagReason::InvalidJson, "entity.name",
												"Entity name is too long or contains '.'; skipping name assignment.");
									} else {
										const auto itExisting =
												m_nameToEntity.find(EntityNameLookupKey(state.entityName.data(), nameLen, 0));
										if (itExisting == m_nameToEntity.end())
											name(state.entity, state.entityName.data(), nameLen);
										else
											warn(
													ser::JsonDiagReason::DuplicateEntityName, "entity.name",
													"Entity name already exists; keeping existing mapping.");
									}
								}
							}

							const ComponentApplyInput applyInput{
									state.entity, resolved.component, *resolved.pItem, resolved.isSparse, compName, reader};
							if (!parse_and_apply_component_value(applyInput))
								return false;
						}
					}

					reader.ws();
					if (reader.consume(','))
						continue;
					if (reader.consume('}'))
						break;
					return false;
				}

				return true;
			};

			auto parse_entity_entry = [&]() -> bool {
				if (!jp.expect('{')) {
					error(ser::JsonDiagReason::InvalidJson, "entities", "Entity entry must be a JSON object.");
					return false;
				}

				EntityParseState state{};
				ser::json_str_view deferredComponents;
				bool hasDeferredComponents = false;

				jp.ws();
				if (jp.consume('}'))
					return true;

				while (true) {
					ser::json_str_view key;
					if (!jp.parse_string_view(key))
						return false;
					if (!jp.expect(':'))
						return false;

					if (key == "entity") {
						if (!parse_entity_meta(state))
							return false;
						if (hasDeferredComponents) {
							ser::ser_json deferredReader(deferredComponents.data(), deferredComponents.size());
							if (!parse_components_for_entity(deferredReader, state))
								return false;
							deferredReader.ws();
							if (!deferredReader.eof())
								return false;
							hasDeferredComponents = false;
						}
					} else if (key == "components") {
						if (state.hasEntityMeta) {
							if (!parse_components_for_entity(jp, state))
								return false;
						} else {
							// Defer parsing components until "entity" (name and isPair) has been seen or the entry ends.
							jp.ws();
							const char* compsBegin = jp.pos();
							if (!jp.skip_value())
								return false;
							const char* compsEnd = jp.pos();
							if (compsBegin == nullptr || compsEnd == nullptr || compsEnd < compsBegin)
								return false;
							deferredComponents = ser::json_str_view(compsBegin, (uint32_t)(compsEnd - compsBegin));
							hasDeferredComponents = true;
						}
					} else {
						if (!jp.skip_value())
							return false;
					}

					jp.ws();
					if (jp.consume(','))
						continue;
					if (jp.consume('}'))
						break;
					return false;
				}

				if (hasDeferredComponents) {
					ser::ser_json deferredReader(deferredComponents.data(), deferredComponents.size());
					if (!parse_components_for_entity(deferredReader, state))
						return false;
					deferredReader.ws();
					if (!deferredReader.eof())
						return false;
				}

				return true;
			};

			auto parse_archetypes = [&]() -> bool {
				if (!jp.expect('['))
					return false;

				jp.ws();
				if (jp.consume(']'))
					return true;

				while (true) {
					if (!jp.expect('{'))
						return false;

					jp.ws();
					if (!jp.consume('}')) {
						while (true) {
							ser::json_str_view key;
							if (!jp.parse_string_view(key))
								return false;
							if (!jp.expect(':'))
								return false;

							if (key == "entities") {
								if (!jp.expect('['))
									return false;

								jp.ws();
								if (!jp.consume(']')) {
									while (true) {
										if (!parse_entity_entry())
											return false;

										jp.ws();
										if (jp.consume(','))
											continue;
										if (jp.consume(']'))
											break;
										return false;
									}
								}
							} else {
								if (!jp.skip_value())
									return false;
							}

							jp.ws();
							if (jp.consume(','))
								continue;
							if (jp.consume('}'))
								break;
							return false;
						}
					}

					jp.ws();
					if (jp.consume(','))
						continue;
					if (jp.consume(']'))
						break;
					return false;
				}

				return true;
			};

			for (const auto& slice: archetypeSlices) {
				jp = ser::ser_json(slice.data(), slice.size());
				if (!parse_archetypes())
					return false;
				jp.ws();
				if (!jp.eof())
					return false;
			}

			return true;
		}

		inline bool World::load_json(const char* json, uint32_t len) {
			ser::JsonDiagnostics diagnostics;
			const bool parsed = load_json(json, len, diagnostics);
			return parsed && !diagnostics.has_issues();
		}

		inline bool
		World::load_json(ser::json_str_view json, ser::JsonDiagnostics& diagnostics, const ser::RuntimeJsonPolicy& policy) {
			return load_json(json.data(), json.size(), diagnostics, policy);
		}

		inline bool World::load_json(ser::json_str_view json) {
			ser::JsonDiagnostics diagnostics;
			const bool parsed = load_json(json.data(), json.size(), diagnostics);
			return parsed && !diagnostics.has_issues();
		}
	} // namespace ecs
} // namespace gaia

#endif
