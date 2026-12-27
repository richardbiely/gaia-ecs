#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <cstring>
#include <type_traits>

#include "gaia/core/utility.h"
#include "gaia/ecs/component_cache.h"
#include "gaia/ecs/component_cache_item.h"
#include "gaia/ecs/id.h"
#include "gaia/util/str.h"

namespace gaia {
	namespace ecs {
		class World;
		//! Finishes a cursor write through the owning world.
		//! \param world World owning the component value.
		//! \param term Written component or relationship id.
		//! \param entity Entity owning the written value.
		void world_finish_write(World& world, Entity term, Entity entity);

		//! Flags describing the state of a raw component byte view.
		//! Kept as a plain bitmask so raw views can stay compact and cheap to return by value.
		enum ComponentRawViewFlags : uint32_t {
			//! No payload was resolved.
			ComponentRawViewFlag_None = 0,
			//! The view resolved to an existing supported payload or tag.
			ComponentRawViewFlag_Valid = 1U << 0
		};

		//! Non-owning read-only view over raw component bytes on an entity.
		//!
		//! The view intentionally stores only a pointer, byte size, and flags. The component id is
		//! omitted because callers already pass it to `World::get_raw(...)`. Keeping it out of the view
		//! keeps the return value compact. A valid tag is represented by `data == nullptr`, `size == 0`,
		//! and `ComponentRawViewFlag_Valid` set.
		//! \note Treat the view as a short-lived borrow. Structural changes can invalidate `data`.
		//! \note Use valid() instead of checking `data`: tags are valid views with a null pointer.
		struct ComponentRawView {
			//! Raw component payload bytes. Null for tags and invalid views.
			const void* data = nullptr;
			//! Payload size in bytes.
			uint32_t size = 0;
			//! Bitmask of ComponentRawViewFlags values.
			uint32_t flags = ComponentRawViewFlag_None;

			//! \return True if the view resolved to an existing supported component payload or tag.
			GAIA_NODISCARD bool valid() const noexcept {
				return (flags & ComponentRawViewFlag_Valid) != 0;
			}
		};
		static_assert(
				sizeof(ComponentRawView) == sizeof(void*) + sizeof(uint32_t) * 2, "ComponentRawView must not contain padding");
		static_assert(sizeof(ComponentRawView) <= 16, "ComponentRawView must stay compact");

		//! Non-owning mutable view over raw component bytes on an entity.
		//!
		//! The view intentionally stores only a pointer, byte size, and flags. The component id is
		//! omitted because callers already pass it to `World::mut_raw(...)`. Keeping it out of the view
		//! keeps the return value compact. A valid tag is represented by `data == nullptr`, `size == 0`,
		//! and `ComponentRawViewFlag_Valid` set.
		//! \note Treat the view as a short-lived borrow. Structural changes can invalidate `data`.
		//! \note `mut_raw(...)` is a silent mutation path. Call `World::modify_raw(...)` after writing
		//! through `data` directly. ComponentCursor::set_raw() finishes the root component write itself.
		struct ComponentRawMutView {
			//! Raw component payload bytes. Null for tags and invalid views.
			void* data = nullptr;
			//! Payload size in bytes.
			uint32_t size = 0;
			//! Bitmask of ComponentRawViewFlags values.
			uint32_t flags = ComponentRawViewFlag_None;

			//! \return True if the view resolved to an existing supported component payload or tag.
			GAIA_NODISCARD bool valid() const noexcept {
				return (flags & ComponentRawViewFlag_Valid) != 0;
			}
		};
		static_assert(
				sizeof(ComponentRawMutView) == sizeof(void*) + sizeof(uint32_t) * 2,
				"ComponentRawMutView must not contain padding");
		static_assert(sizeof(ComponentRawMutView) <= 16, "ComponentRawMutView must stay compact");

		//! Resolves raw read-only bytes for iterator entity-backed access.
		//! \param world World containing the component value.
		//! \param entity Entity owning or inheriting the component value.
		//! \param component Runtime component entity or exact relationship pair.
		//! \return Raw payload view, or an invalid view when unavailable.
		ComponentRawView world_get_raw(const World& world, Entity entity, Entity component);
		//! Resolves raw mutable bytes for iterator entity-backed access.
		//! \param world World containing the component value.
		//! \param entity Entity directly owning the component value.
		//! \param component Runtime component entity or exact relationship pair.
		//! \return Mutable payload view, or an invalid view when unavailable.
		ComponentRawMutView world_mut_raw(World& world, Entity entity, Entity component);

		//! Resolves one read-only SoA field for cursor traversal.
		//! \param world World containing the component value.
		//! \param entity Entity owning or inheriting the component value.
		//! \param component Runtime component entity.
		//! \param fieldIdx SoA field array index.
		//! \return Read-only field view, or an invalid view when unavailable.
		ComponentRawView world_get_raw_field(const World& world, Entity entity, Entity component, uint32_t fieldIdx);
		//! Resolves one mutable SoA field for cursor traversal.
		//! \param world World containing the component value.
		//! \param entity Entity directly owning the component value.
		//! \param component Runtime component entity.
		//! \param fieldIdx SoA field array index.
		//! \return Mutable field view, or an invalid view when unavailable.
		ComponentRawMutView world_mut_raw_field(World& world, Entity entity, Entity component, uint32_t fieldIdx);

		//! Result status for ComponentCursor operations.
		enum class CursorStatus : uint8_t {
			//! Operation completed successfully.
			Ok,
			//! Cursor or selected value is invalid.
			Invalid,
			//! Operation requires mutable access but the cursor is read-only.
			ReadOnly,
			//! Requested value type does not match the selected field type.
			TypeMismatch,
			//! Requested element or field index is outside the valid range.
			OutOfRange
		};

		//! Result of reading or writing through a ComponentCursor.
		//! \tparam T Value type returned by the operation.
		template <typename T>
		struct CursorResult final {
			//! Operation status.
			CursorStatus status = CursorStatus::Invalid;
			//! Value returned by a successful read operation.
			T value{};

			//! \return True when the operation succeeded.
			GAIA_NODISCARD bool ok() const noexcept {
				return status == CursorStatus::Ok;
			}

			//! \return True when the operation succeeded.
			GAIA_NODISCARD explicit operator bool() const noexcept {
				return ok();
			}
		};

		//! Result of writing through a ComponentCursor.
		template <>
		struct CursorResult<void> final {
			//! Operation status.
			CursorStatus status = CursorStatus::Invalid;

			//! \return True when the operation succeeded.
			GAIA_NODISCARD bool ok() const noexcept {
				return status == CursorStatus::Ok;
			}

			//! \return True when the operation succeeded.
			GAIA_NODISCARD explicit operator bool() const noexcept {
				return ok();
			}
		};

		//! \return True when \a result has status \a status.
		GAIA_NODISCARD inline bool operator==(CursorResult<void> result, CursorStatus status) noexcept {
			return result.status == status;
		}

		//! \return True when \a result has status \a status.
		GAIA_NODISCARD inline bool operator==(CursorStatus status, CursorResult<void> result) noexcept {
			return result.status == status;
		}

		//! \return True when \a result does not have status \a status.
		GAIA_NODISCARD inline bool operator!=(CursorResult<void> result, CursorStatus status) noexcept {
			return result.status != status;
		}

		//! \return True when \a result does not have status \a status.
		GAIA_NODISCARD inline bool operator!=(CursorStatus status, CursorResult<void> result) noexcept {
			return result.status != status;
		}

		//! Stack-only cursor over raw component bytes and runtime field metadata.
		//!
		//! The cursor is a short-lived non-owning view. It never owns component bytes or metadata and is
		//! invalidated by structural changes that can move component storage. Field navigation is strict:
		//! missing fields, unsupported type metadata, and out-of-bounds field ranges leave the cursor unchanged.
		struct ComponentCursor {
			//! Maximum nested field depth tracked by the cursor.
			static constexpr uint32_t MaxDepth = 32;
			static_assert(MaxDepth <= 32, "Adapter bitmasks require MaxDepth <= 32");

			ComponentCursor() noexcept {}

			//! Creates a read-only cursor from a raw component view.
			//! \param components Component metadata registry used for field/type lookup.
			//! \param component Component/type entity represented by \a view.
			//! \param view Raw component view returned by World::get_raw().
			//! \return Cursor positioned at the root component payload, or invalid cursor when \a view is invalid.
			GAIA_NODISCARD static ComponentCursor
			from_raw(const ComponentCache& components, Entity component, ComponentRawView view) {
				ComponentCursor cursor{};
				if (!view.valid())
					return cursor;

				cursor.m_components = &components;
				Scope root{};
				root.type = component;
				root.data = view.data;
				root.size = view.size;
				root.elemSize = view.size;
				core::call_ctor(&cursor.m_stack[0], root);
				cursor.m_valid = true;
				return cursor;
			}

			//! Creates a mutable cursor from a raw component view.
			//! \param world World owning the mutated chunk storage.
			//! \param components Component metadata registry used for field/type lookup.
			//! \param entity Entity whose component payload is represented by \a view.
			//! \param component Component/type entity represented by \a view.
			//! \param view Raw component view returned by World::mut_raw().
			//! \return Cursor positioned at the root component payload, or invalid cursor when \a view is invalid.
			GAIA_NODISCARD static ComponentCursor from_raw(
					World& world, const ComponentCache& components, Entity entity, Entity component, ComponentRawMutView view) {
				ComponentCursor cursor{};
				if (!view.valid())
					return cursor;

				cursor.m_world = &world;
				cursor.m_components = &components;
				cursor.m_entity = entity;
				cursor.m_rootType = component;
				Scope root{};
				root.type = component;
				root.data = view.data;
				root.mutData = view.data;
				root.size = view.size;
				root.elemSize = view.size;
				root.writable = true;
				core::call_ctor(&cursor.m_stack[0], root);
				cursor.m_valid = true;
				return cursor;
			}

			//! Creates a read-only cursor over a non-contiguous SoA component value.
			//! \param world World owning the SoA storage.
			//! \param components Component metadata registry used for field/type lookup.
			//! \param entity Entity owning the resolved component value.
			//! \param component Component/type entity represented by the cursor.
			//! \param size Logical AoS value size represented by the SoA fields.
			//! \return Cursor positioned at the non-contiguous root component scope.
			GAIA_NODISCARD static ComponentCursor
			from_soa(const World& world, const ComponentCache& components, Entity entity, Entity component, uint32_t size) {
				ComponentCursor cursor{};
				cursor.m_readWorld = &world;
				cursor.m_components = &components;
				cursor.m_entity = entity;
				cursor.m_rootType = component;
				Scope root{};
				root.type = component;
				root.size = size;
				root.elemSize = size;
				core::call_ctor(&cursor.m_stack[0], root);
				cursor.m_rootSoa = true;
				cursor.m_valid = true;
				return cursor;
			}

			//! Creates a mutable cursor over a non-contiguous SoA component value.
			//! \param world World owning the SoA storage.
			//! \param components Component metadata registry used for field/type lookup.
			//! \param entity Entity owning the component value.
			//! \param component Component/type entity represented by the cursor.
			//! \param size Logical AoS value size represented by the SoA fields.
			//! \return Cursor positioned at the non-contiguous writable root component scope.
			GAIA_NODISCARD static ComponentCursor
			from_soa(World& world, const ComponentCache& components, Entity entity, Entity component, uint32_t size) {
				auto cursor = from_soa((const World&)world, components, entity, component, size);
				cursor.m_world = &world;
				cursor.m_stack[0].writable = true;
				return cursor;
			}

			//! \return True when the cursor points at a valid component payload, tag, or field.
			GAIA_NODISCARD bool valid() const noexcept {
				return m_valid;
			}

			//! \return Current nesting depth. Root payload is depth 0.
			GAIA_NODISCARD uint32_t depth() const noexcept {
				return m_depth;
			}

			//! \return Current component/type entity, or EntityBad for an invalid cursor.
			GAIA_NODISCARD Entity type() const noexcept {
				return m_valid ? m_stack[m_depth].type : EntityBad;
			}

			//! Returns the runtime type kind at the current cursor scope.
			//! \return Runtime type kind of the current scope, RuntimeTypeKind::None for invalid cursors.
			GAIA_NODISCARD RuntimeTypeKind type_kind() const noexcept {
				const auto* pItem = current_item();
				return pItem != nullptr ? pItem->typeKind : RuntimeTypeKind::None;
			}

			//! Returns the semantic runtime type exposed by the current opaque scope, or EntityBad otherwise.
			//! \return Semantic runtime type, or EntityBad when not in an opaque scope.
			GAIA_NODISCARD Entity opaque_as_type() const noexcept {
				const auto* pItem = current_item();
				return pItem != nullptr ? pItem->opaque_as_type() : EntityBad;
			}

			//! Returns the element type for the current sequence scope, or EntityBad otherwise.
			//! \return Element type of the current sequence scope, or EntityBad.
			GAIA_NODISCARD Entity element_type() const noexcept {
				const auto* pItem = current_item();
				if (pItem == nullptr)
					return EntityBad;
				if (pItem->typeKind == RuntimeTypeKind::Opaque && pItem->opaque_adapter() != nullptr) {
					const auto* pSemantic = opaque_semantic_item(*pItem);
					return pSemantic != nullptr ? pSemantic->element_type() : EntityBad;
				}
				return pItem->element_type();
			}

			//! Returns the current payload or field size in bytes.
			//! \return Current payload or field size in bytes, or zero for an invalid cursor.
			GAIA_NODISCARD uint32_t size() const noexcept {
				return m_valid ? m_stack[m_depth].size : 0;
			}

			//! \return Read-only pointer at the current cursor position. Null for tags and invalid cursors.
			GAIA_NODISCARD const void* ptr() const noexcept {
				return m_valid ? m_stack[m_depth].data : nullptr;
			}

			//! \return Mutable pointer at the current cursor position. Null for read-only cursors, tags, and invalid cursors.
			GAIA_NODISCARD void* mut_ptr() const noexcept {
				return m_valid ? m_stack[m_depth].mutData : nullptr;
			}

			//! \return Number of reflected fields on the current type.
			GAIA_NODISCARD uint32_t field_count() const {
				if (!m_valid || m_stack[m_depth].elemCount != 1)
					return 0;
				const auto* pItem = current_item();
				if (pItem == nullptr)
					return 0;
				if (pItem->typeKind == RuntimeTypeKind::Opaque && pItem->opaque_adapter() != nullptr) {
					const auto* pSemantic = opaque_semantic_item(*pItem);
					return pSemantic != nullptr ? pSemantic->field_count() : 0;
				}
				return pItem->field_count();
			}

			//! Returns the element count for the current fixed or adapted sequence scope.
			//! \return Element count and read status.
			GAIA_NODISCARD CursorResult<uint32_t> count() const noexcept {
				CursorResult<uint32_t> result{};
				if (!m_valid) {
					result.status = CursorStatus::Invalid;
					return result;
				}

				const auto& current = m_stack[m_depth];
				if (current.elemCount > 1) {
					result.status = CursorStatus::Ok;
					result.value = current.elemCount;
					return result;
				}

				const auto* pType = current_item();
				if (pType == nullptr) {
					result.status = CursorStatus::TypeMismatch;
					return result;
				}
				if (pType->typeKind == RuntimeTypeKind::Opaque) {
					ProjectedOpaque projected{};
					if (!project_opaque_scope(*pType, projected)) {
						result.status = CursorStatus::Invalid;
						return result;
					}
					const auto* pSemantic = m_components != nullptr ? m_components->find(projected.scope.type) : nullptr;
					if (pSemantic == nullptr) {
						result.status = CursorStatus::TypeMismatch;
						return result;
					}
					return count_for_scope(projected.scope, *pSemantic);
				}
				return count_for_scope(current, *pType);
			}

			//! Descends into the reflected field at \a index.
			//! \param index Reflected field index on the current type.
			//! \return True when the cursor moved to the field.
			bool field(uint32_t index) {
				if (!m_valid || m_stack[m_depth].elemCount != 1)
					return false;
				const auto* pItem = current_item();
				if (pItem == nullptr)
					return false;

				if (pItem->typeKind == RuntimeTypeKind::Opaque)
					return field_opaque(index);

				const RuntimeFieldDesc* pField = pItem->field(index);
				return pField != nullptr ? descend_from(m_stack[m_depth], *pField, index) : false;
			}

			//! Descends into the reflected field named \a name.
			//! \param name Reflected field name on the current type.
			//! \return True when the cursor moved to the field.
			bool field(util::str_view name) {
				if (!m_valid || m_stack[m_depth].elemCount != 1)
					return false;
				const auto* pItem = current_item();
				if (pItem == nullptr)
					return false;

				if (pItem->typeKind == RuntimeTypeKind::Opaque)
					return field_opaque(name);

				const RuntimeFieldDesc* pField = pItem->field(name);
				if (pField == nullptr)
					return false;

				const auto index = find_field_index(*pItem, pField);
				return index < pItem->field_count() && descend_from(m_stack[m_depth], *pField, index);
			}

			//! Descends into element \a index of the current fixed inline or named array scope.
			//! \param index Element index inside the current field.
			//! \return True when the cursor moved to the element.
			bool elem(uint32_t index) noexcept {
				if (!m_valid || m_depth + 1 >= MaxDepth)
					return false;

				const auto& current = m_stack[m_depth];
				ElemStepResult step{};
				ProjectedOpaque projected{};
				bool hasOpaque = false;
				if (current.elemCount > 1) {
					if (index >= current.elemCount || current.elemSize == 0)
						return false;
					if ((uint64_t)current.elemSize * ((uint64_t)index + 1) > current.size)
						return false;

					step.next.type = current.type;
					step.next.size = current.elemSize;
					step.next.elemSize = current.elemSize;
					step.next.elemCount = 1;
					step.next.writable = current.writable;
					if (current.data != nullptr)
						step.next.data = (const uint8_t*)current.data + (uint64_t)current.elemSize * index;
					if (current.mutData != nullptr)
						step.next.mutData = (uint8_t*)current.mutData + (uint64_t)current.elemSize * index;
				} else {
					const auto* pType = current_item();
					if (pType == nullptr)
						return false;

					if (pType->typeKind == RuntimeTypeKind::Opaque) {
						if (!project_opaque_scope(*pType, projected))
							return false;
						const auto* pSemantic = m_components != nullptr ? m_components->find(projected.scope.type) : nullptr;
						if (pSemantic == nullptr)
							return false;
						if (!elem_from_scope(projected.scope, *pSemantic, index, step))
							return false;
						hasOpaque = true;
					} else if (!elem_from_scope(current, *pType, index, step)) {
						return false;
					}
				}

				const uint32_t nextDepth = m_depth + 1;
				const uint32_t bit = 1U << nextDepth;
				GAIA_ASSERT(((m_seqMask | m_opaqueMask) & bit) == 0);
				core::call_ctor(&m_stack[nextDepth], step.next);
				if (step.hasSeq) {
					core::call_ctor(&m_seqFrames[nextDepth], step.seqFrame);
					m_seqMask |= bit;
				}
				if (hasOpaque) {
					core::call_ctor(&m_opaqueFrames[nextDepth], projected.frame);
					m_opaqueMask |= bit;
				}
				m_depth = nextDepth;
				return true;
			}

			//! Resizes the current adapted dynamic sequence scope.
			//! \return Resize status.
			CursorResult<void> resize(uint32_t count) noexcept {
				if (!m_valid)
					return {CursorStatus::Invalid};
				const auto* pType = current_item();
				if (pType == nullptr)
					return {CursorStatus::TypeMismatch};

				if (pType->typeKind == RuntimeTypeKind::Opaque) {
					ProjectedOpaque projected{};
					if (!project_opaque_scope(*pType, projected))
						return {CursorStatus::Invalid};
					const auto* pSemantic = m_components != nullptr ? m_components->find(projected.scope.type) : nullptr;
					if (pSemantic == nullptr || pSemantic->typeKind != RuntimeTypeKind::Vector)
						return {CursorStatus::TypeMismatch};
					const auto* seqAdapter = pSemantic->sequence_adapter();
					if (seqAdapter == nullptr || seqAdapter->resize == nullptr)
						return {CursorStatus::TypeMismatch};
					if (!projected.scope.writable || m_world == nullptr || m_entity == EntityBad || m_rootType == EntityBad)
						return {CursorStatus::ReadOnly};
					RuntimeSequenceScope sequence{
							projected.scope.type, projected.scope.data, projected.scope.mutData, projected.scope.size};
					if (!seqAdapter->resize(seqAdapter->ctx, sequence, count))
						return {CursorStatus::OutOfRange};
					if (projected.frame.adapter != nullptr && projected.frame.adapter->commit != nullptr) {
						RuntimeOpaqueScope opaque = make_opaque_scope(m_stack[m_depth]);
						if (!projected.frame.adapter->commit(projected.frame.adapter->ctx, opaque, projected.frame.value))
							return {CursorStatus::Invalid};
					}
					if (!commit_current_sequence_element())
						return {CursorStatus::Invalid};
					world_finish_write(*m_world, m_rootType, m_entity);
					return {CursorStatus::Ok};
				}

				if (pType->typeKind != RuntimeTypeKind::Vector)
					return {CursorStatus::TypeMismatch};
				const auto* adapter = pType->sequence_adapter();
				if (adapter == nullptr || adapter->resize == nullptr)
					return {CursorStatus::TypeMismatch};
				if (!m_stack[m_depth].writable || m_world == nullptr || m_entity == EntityBad || m_rootType == EntityBad)
					return {CursorStatus::ReadOnly};
				RuntimeSequenceScope sequence{
						m_stack[m_depth].type, m_stack[m_depth].data, m_stack[m_depth].mutData, m_stack[m_depth].size};
				if (!adapter->resize(adapter->ctx, sequence, count))
					return {CursorStatus::OutOfRange};
				if (!commit_current_sequence_element())
					return {CursorStatus::Invalid};
				world_finish_write(*m_world, m_rootType, m_entity);
				return {CursorStatus::Ok};
			}

			//! Moves back to the parent cursor scope.
			//! \return True when the cursor moved to the parent. False at root or when invalid.
			bool parent() noexcept {
				if (!m_valid || m_depth == 0)
					return false;
				const uint32_t bit = 1U << m_depth;
				m_seqMask &= ~bit;
				m_opaqueMask &= ~bit;
				--m_depth;
				return true;
			}

			//! Reads the current cursor value as a bool.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<bool> b() const noexcept {
				return read_primitive<bool>(Bool);
			}

			//! Writes \a value to the current cursor value as a bool.
			//! \param value Value to write.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> b(bool value) noexcept {
				return write_primitive(Bool, value);
			}

			//! Reads the current cursor value as a scalar c8.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<char> c8() const noexcept {
				return read_primitive<char>(Char8);
			}

			//! Writes \a value to the current cursor value as a scalar c8.
			//! \param value Value to write.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> c8(char value) noexcept {
				return write_primitive(Char8, value);
			}

			//! Reads the current fixed c8 buffer.
			//! \param dst Destination buffer receiving bytes.
			//! \param cap Destination buffer size in bytes. Must be at least the reflected field count.
			//! \return Read result and copied byte count.
			GAIA_NODISCARD CursorResult<uint32_t> c8(char* dst, uint32_t cap) noexcept {
				return const_cast<const ComponentCursor&>(*this).c8(dst, cap);
			}

			//! Reads the current fixed c8 buffer.
			//! \param dst Destination buffer receiving bytes.
			//! \param cap Destination buffer size in bytes. Must be at least the reflected field count.
			//! \return Read result and copied byte count.
			GAIA_NODISCARD CursorResult<uint32_t> c8(char* dst, uint32_t cap) const noexcept {
				CursorResult<uint32_t> result{};
				const auto status = validate_primitive(Char8, false, false);
				if (status != CursorStatus::Ok) {
					result.status = status;
					return result;
				}
				if (m_stack[m_depth].elemCount <= 1) {
					result.status = CursorStatus::TypeMismatch;
					return result;
				}
				if (dst == nullptr) {
					result.status = CursorStatus::Invalid;
					return result;
				}
				if (cap < size()) {
					result.status = CursorStatus::OutOfRange;
					return result;
				}

				memcpy(dst, ptr(), size());
				result.status = CursorStatus::Ok;
				result.value = size();
				return result;
			}

			//! Writes bytes to the current fixed c8 buffer.
			//! \param src Source bytes to copy.
			//! \param len Source byte count. Must fit in the reflected field count.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> c8(const char* src, uint32_t len) noexcept {
				const auto status = validate_primitive(Char8, true, false);
				if (status != CursorStatus::Ok)
					return {status};
				if (m_stack[m_depth].elemCount <= 1)
					return {CursorStatus::TypeMismatch};
				if (len > size())
					return {CursorStatus::OutOfRange};
				if (len != 0 && src == nullptr)
					return {CursorStatus::Invalid};
				if (len != 0)
					memcpy(mut_ptr(), src, len);
				if (!commit_current_sequence_element())
					return {CursorStatus::Invalid};
				world_finish_write(*m_world, m_rootType, m_entity);
				return {CursorStatus::Ok};
			}

			//! Reads the current cursor value as a scalar c16.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<char16_t> c16() const noexcept {
				return read_primitive<char16_t>(Char16);
			}

			//! Writes \a value to the current cursor value as a scalar c16.
			//! \param value Value to write.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> c16(char16_t value) noexcept {
				return write_primitive(Char16, value);
			}

			//! Reads the current cursor value as a scalar c32.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<char32_t> c32() const noexcept {
				return read_primitive<char32_t>(Char32);
			}

			//! Writes \a value to the current cursor value as a scalar c32.
			//! \param value Value to write.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> c32(char32_t value) noexcept {
				return write_primitive(Char32, value);
			}

			//! Reads the current cursor value as an s8.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<int8_t> s8() const noexcept {
				return read_primitive<int8_t>(S8);
			}

			//! Writes \a value to the current cursor value as an s8.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> s8(int8_t value) noexcept {
				return write_primitive(S8, value);
			}

			//! Reads the current cursor value as a u8.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<uint8_t> u8() const noexcept {
				return read_primitive<uint8_t>(U8);
			}

			//! Writes \a value to the current cursor value as a u8.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> u8(uint8_t value) noexcept {
				return write_primitive(U8, value);
			}

			//! Reads the current cursor value as an s16.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<int16_t> s16() const noexcept {
				return read_primitive<int16_t>(S16);
			}

			//! Writes \a value to the current cursor value as an s16.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> s16(int16_t value) noexcept {
				return write_primitive(S16, value);
			}

			//! Reads the current cursor value as a u16.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<uint16_t> u16() const noexcept {
				return read_primitive<uint16_t>(U16);
			}

			//! Writes \a value to the current cursor value as a u16.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> u16(uint16_t value) noexcept {
				return write_primitive(U16, value);
			}

			//! Reads the current cursor value as an s32.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<int32_t> s32() const noexcept {
				return read_primitive<int32_t>(S32);
			}

			//! Writes \a value to the current cursor value as an s32.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> s32(int32_t value) noexcept {
				return write_primitive(S32, value);
			}

			//! Reads the current cursor value as a u32.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<uint32_t> u32() const noexcept {
				return read_primitive<uint32_t>(U32);
			}

			//! Writes \a value to the current cursor value as a u32.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> u32(uint32_t value) noexcept {
				return write_primitive(U32, value);
			}

			//! Reads the current cursor value as an s64.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<int64_t> s64() const noexcept {
				return read_primitive<int64_t>(S64);
			}

			//! Writes \a value to the current cursor value as an s64.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> s64(int64_t value) noexcept {
				return write_primitive(S64, value);
			}

			//! Reads the current cursor value as a u64.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<uint64_t> u64() const noexcept {
				return read_primitive<uint64_t>(U64);
			}

			//! Writes \a value to the current cursor value as a u64.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> u64(uint64_t value) noexcept {
				return write_primitive(U64, value);
			}

			//! Reads the current cursor value as an f32.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<float> f32() const noexcept {
				return read_primitive<float>(F32);
			}

			//! Writes \a value to the current cursor value as an f32.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> f32(float value) noexcept {
				return write_primitive(F32, value);
			}

			//! Reads the current cursor value as an f64.
			//! \return Read result and value.
			GAIA_NODISCARD CursorResult<double> f64() const noexcept {
				return read_primitive<double>(F64);
			}

			//! Writes \a value to the current cursor value as an f64.
			//! \return Write result.
			GAIA_NODISCARD CursorResult<void> f64(double value) noexcept {
				return write_primitive(F64, value);
			}

			//! Copies exact bytes from the current cursor position.
			//!
			//! This is the cursor read path for runtime component data. It performs no type conversion and
			//! copies the whole current cursor scope. Use field navigation to choose the address being read.
			//! \param data Destination bytes. Must be non-null when the current scope size is non-zero.
			//! \param byteCount Destination capacity in bytes. Must be at least the current scope size.
			//! \return Ok and copied byte count when bytes were copied, otherwise the reason the read failed.
			GAIA_NODISCARD CursorResult<uint32_t> get_raw(void* data, uint32_t byteCount) const noexcept {
				CursorResult<uint32_t> result{};
				if (!m_valid) {
					result.status = CursorStatus::Invalid;
					return result;
				}
				if (byteCount < size()) {
					result.status = CursorStatus::OutOfRange;
					return result;
				}
				if (size() != 0 && (data == nullptr || ptr() == nullptr)) {
					result.status = CursorStatus::Invalid;
					return result;
				}
				if (size() != 0)
					memcpy(data, ptr(), size());
				result.status = CursorStatus::Ok;
				result.value = size();
				return result;
			}

			//! Writes exact bytes to the current cursor position.
			//!
			//! This is the cursor write path for runtime component data. It performs no type conversion and
			//! requires \a byteCount to match the current cursor scope size. Use field navigation to choose
			//! the address being written.
			//! Successful writes finish the root component write, so normal chunk write tracking and OnSet observers run.
			//! \param data Bytes to copy. Must be non-null when \a byteCount is non-zero.
			//! \param byteCount Number of bytes to copy.
			//! \return Ok when bytes were copied, otherwise the reason the write failed.
			CursorResult<void> set_raw(const void* data, uint32_t byteCount) noexcept {
				return set_raw(data, byteCount, true);
			}

		private:
			friend class World;

			CursorResult<void> set_raw(const void* data, uint32_t byteCount, bool commitWrite) noexcept {
				if (!m_valid)
					return {CursorStatus::Invalid};
				if (!m_stack[m_depth].writable || m_world == nullptr || m_entity == EntityBad || m_rootType == EntityBad)
					return {CursorStatus::ReadOnly};
				if (byteCount != size())
					return {CursorStatus::OutOfRange};
				if (byteCount == 0)
					return {CursorStatus::Ok};
				if (data == nullptr || mut_ptr() == nullptr)
					return {CursorStatus::Invalid};

				memcpy(mut_ptr(), data, byteCount);
				if (commitWrite) {
					if (!commit_current_sequence_element())
						return {CursorStatus::Invalid};
					world_finish_write(*m_world, m_rootType, m_entity);
				}
				return {CursorStatus::Ok};
			}

			struct Scope {
				Entity type = EntityBad;
				const void* data = nullptr;
				void* mutData = nullptr;
				uint32_t size = 0;
				uint32_t elemSize = 0;
				uint32_t elemCount = 1;
				bool writable = false;
			};
			static_assert(sizeof(Scope) <= 40, "ComponentCursor::Scope must stay compact");

			struct SequenceFrame {
				const RuntimeSequenceAdapter* adapter = nullptr;
				void* elementToken = nullptr;
			};

			struct OpaqueFrame {
				const RuntimeOpaqueAdapter* adapter = nullptr;
				RuntimeOpaqueValue value{};
			};

			struct ElemStepResult {
				Scope next{};
				SequenceFrame seqFrame{};
				bool hasSeq = false;
			};

			struct ProjectedOpaque {
				Scope scope{};
				OpaqueFrame frame{};
			};

			World* m_world = nullptr;
			//! World used to resolve read-only fields for a non-contiguous SoA root.
			const World* m_readWorld = nullptr;
			const ComponentCache* m_components = nullptr;
			//! Entity owning the root component value.
			Entity m_entity = EntityBad;
			Entity m_rootType = EntityBad;
			//! Active scope stack, left uninitialized until each depth is entered.
			union {
				Scope m_stack[MaxDepth];
			};
			//! Sequence adapter frames indexed by the scope depth that introduced them.
			union {
				SequenceFrame m_seqFrames[MaxDepth];
			};
			//! Opaque adapter frames indexed by the scope depth that introduced them.
			union {
				OpaqueFrame m_opaqueFrames[MaxDepth];
			};
			//! Bitmask of depths holding an active SequenceFrame.
			uint32_t m_seqMask = 0;
			//! Bitmask of depths holding an active OpaqueFrame.
			uint32_t m_opaqueMask = 0;
			uint32_t m_depth = 0;
			bool m_valid = false;
			//! True when the root component is represented by separate SoA field arrays.
			bool m_rootSoa = false;

			GAIA_NODISCARD const ComponentCacheItem* current_item() const noexcept {
				if (!m_valid || m_components == nullptr)
					return nullptr;
				const auto type = m_stack[m_depth].type;
				return type.pair() ? m_components->find_pair_payload(type) : m_components->find(type);
			}

			GAIA_NODISCARD const ComponentCacheItem* opaque_semantic_item(const ComponentCacheItem& item) const noexcept {
				if (m_components == nullptr || item.typeKind != RuntimeTypeKind::Opaque)
					return nullptr;
				return m_components->find(item.opaque_as_type());
			}

			GAIA_NODISCARD static RuntimeOpaqueScope make_opaque_scope(const Scope& scope) noexcept {
				return {scope.type, scope.data, scope.mutData, scope.size};
			}

			GAIA_NODISCARD static uint32_t
			find_field_index(const ComponentCacheItem& item, const RuntimeFieldDesc* pField) noexcept {
				uint32_t index = 0;
				const auto fieldCount = item.field_count();
				while (index < fieldCount && item.field(index) != pField)
					++index;
				return index;
			}

			GAIA_NODISCARD CursorResult<uint32_t>
			count_for_scope(const Scope& scope, const ComponentCacheItem& typeItem) const noexcept {
				CursorResult<uint32_t> result{};
				if (typeItem.typeKind == RuntimeTypeKind::Array) {
					result.status = CursorStatus::Ok;
					result.value = typeItem.element_count();
					return result;
				}
				if (typeItem.typeKind == RuntimeTypeKind::Vector) {
					const auto* adapter = typeItem.sequence_adapter();
					if (adapter == nullptr || adapter->count == nullptr) {
						result.status = CursorStatus::TypeMismatch;
						return result;
					}
					RuntimeSequenceScope sequence{scope.type, scope.data, scope.mutData, scope.size};
					uint32_t value = 0;
					if (!adapter->count(adapter->ctx, sequence, value)) {
						result.status = CursorStatus::Invalid;
						return result;
					}
					result.status = CursorStatus::Ok;
					result.value = value;
					return result;
				}
				result.status = CursorStatus::TypeMismatch;
				return result;
			}

			bool elem_from_scope(
					const Scope& base, const ComponentCacheItem& typeItem, uint32_t index, ElemStepResult& out) const noexcept {
				if (typeItem.typeKind == RuntimeTypeKind::Vector) {
					const auto* adapter = typeItem.sequence_adapter();
					if (adapter == nullptr || adapter->count == nullptr || adapter->element == nullptr)
						return false;
					RuntimeSequenceScope sequence{base.type, base.data, base.mutData, base.size};
					uint32_t elemCount = 0;
					if (!adapter->count(adapter->ctx, sequence, elemCount) || index >= elemCount)
						return false;
					RuntimeSequenceElement element{};
					element.type = typeItem.element_type();
					if (!adapter->element(adapter->ctx, sequence, index, element))
						return false;
					if (element.type == EntityBad)
						element.type = typeItem.element_type();
					if (element.type == EntityBad || element.size == 0 || element.data == nullptr)
						return false;

					out.next.type = element.type;
					out.next.data = element.data;
					out.next.mutData = element.mutData;
					out.next.size = element.size;
					out.next.elemSize = element.size;
					out.next.elemCount = 1;
					out.next.writable = base.writable && element.mutData != nullptr;
					out.seqFrame = {adapter, element.token};
					out.hasSeq = true;
					return true;
				}

				if (typeItem.typeKind == RuntimeTypeKind::Array) {
					const auto elemCount = typeItem.element_count();
					const auto elementType = typeItem.element_type();
					const auto* pElementType = m_components->find(elementType);
					if (pElementType == nullptr || elemCount == 0 || index >= elemCount)
						return false;

					const auto elemSize = pElementType->comp.size();
					if (elemSize == 0)
						return false;
					if ((uint64_t)elemSize * ((uint64_t)index + 1) > base.size)
						return false;

					out.next.type = elementType;
					out.next.size = elemSize;
					out.next.elemSize = elemSize;
					out.next.elemCount = 1;
					out.next.writable = base.writable;
					if (base.data != nullptr)
						out.next.data = (const uint8_t*)base.data + (uint64_t)elemSize * index;
					if (base.mutData != nullptr)
						out.next.mutData = (uint8_t*)base.mutData + (uint64_t)elemSize * index;
					out.hasSeq = false;
					return true;
				}

				return false;
			}

			bool project_opaque_scope(const ComponentCacheItem& item, ProjectedOpaque& out) const noexcept {
				const auto* adapter = item.opaque_adapter();
				const auto* pSemantic = opaque_semantic_item(item);
				if (adapter == nullptr || adapter->project == nullptr || pSemantic == nullptr)
					return false;
				const auto& current = m_stack[m_depth];
				RuntimeOpaqueScope opaque = make_opaque_scope(current);
				RuntimeOpaqueValue value{};
				value.type = item.opaque_as_type();
				if (!adapter->project(adapter->ctx, opaque, value))
					return false;
				if (value.type == EntityBad)
					value.type = item.opaque_as_type();
				if (value.type != item.opaque_as_type() || value.data == nullptr || value.size != pSemantic->comp.size())
					return false;

				out.scope = Scope{};
				out.scope.type = value.type;
				out.scope.data = value.data;
				out.scope.mutData = value.mutData;
				out.scope.size = value.size;
				out.scope.elemSize = value.size;
				out.scope.writable = current.writable && value.mutData != nullptr;
				out.frame = OpaqueFrame{adapter, value};
				return true;
			}

			bool field_opaque(uint32_t index) noexcept {
				if (m_depth + 1 >= MaxDepth)
					return false;
				const auto* pItem = current_item();
				if (pItem == nullptr)
					return false;
				ProjectedOpaque projected{};
				if (!project_opaque_scope(*pItem, projected))
					return false;
				const auto* pSemantic = m_components->find(projected.scope.type);
				const auto* pField = pSemantic != nullptr ? pSemantic->field(index) : nullptr;
				if (pField == nullptr)
					return false;
				return descend_from(projected.scope, *pField, index, &projected.frame);
			}

			bool field_opaque(util::str_view name) noexcept {
				if (m_depth + 1 >= MaxDepth)
					return false;
				const auto* pItem = current_item();
				if (pItem == nullptr)
					return false;
				ProjectedOpaque projected{};
				if (!project_opaque_scope(*pItem, projected))
					return false;
				const auto* pSemantic = m_components->find(projected.scope.type);
				const auto* pField = pSemantic != nullptr ? pSemantic->field(name) : nullptr;
				if (pField == nullptr)
					return false;
				const auto fieldIdx = find_field_index(*pSemantic, pField);
				return fieldIdx < pSemantic->field_count() &&
							 descend_from(projected.scope, *pField, fieldIdx, &projected.frame);
			}

			GAIA_NODISCARD static RuntimeSequenceScope make_sequence_scope(const Scope& scope) noexcept {
				return {scope.type, scope.data, scope.mutData, scope.size};
			}

			GAIA_NODISCARD static RuntimeSequenceElement
			make_sequence_element(const Scope& scope, void* elementToken) noexcept {
				return {scope.type, scope.data, scope.mutData, scope.size, elementToken};
			}

			bool commit_current_sequence_element() noexcept {
				if ((m_seqMask | m_opaqueMask) == 0)
					return true;

				for (uint32_t d = m_depth; d > 0; --d) {
					const uint32_t bit = 1U << d;
					const bool hasOpaqueAtStep = (m_opaqueMask & bit) != 0;
					const bool hasSeqAtStep = (m_seqMask & bit) != 0;
					if (hasSeqAtStep) {
						const auto& seqFrame = m_seqFrames[d];
						if (seqFrame.adapter != nullptr && seqFrame.adapter->commitElement != nullptr) {
							RuntimeSequenceScope sequence =
									hasOpaqueAtStep ? RuntimeSequenceScope{
																				m_opaqueFrames[d].value.type, m_opaqueFrames[d].value.data,
																				m_opaqueFrames[d].value.mutData, m_opaqueFrames[d].value.size}
																	: make_sequence_scope(m_stack[d - 1]);
							RuntimeSequenceElement element = make_sequence_element(m_stack[d], seqFrame.elementToken);
							if (!seqFrame.adapter->commitElement(seqFrame.adapter->ctx, sequence, element))
								return false;
						}
					}
					if (hasOpaqueAtStep) {
						const auto& opqFrame = m_opaqueFrames[d];
						if (opqFrame.adapter != nullptr && opqFrame.adapter->commit != nullptr) {
							RuntimeOpaqueScope opaque = make_opaque_scope(m_stack[d - 1]);
							RuntimeOpaqueValue value = opqFrame.value;
							if (!opqFrame.adapter->commit(opqFrame.adapter->ctx, opaque, value))
								return false;
						}
					}
				}
				return true;
			}

			GAIA_NODISCARD CursorStatus
			validate_primitive(Entity expectedType, bool requireWrite, bool requireScalar) const noexcept {
				if (!m_valid)
					return CursorStatus::Invalid;
				const auto& current = m_stack[m_depth];
				if (current.type != expectedType) {
					const auto* pCurrentType = m_components != nullptr ? m_components->find(current.type) : nullptr;
					if (pCurrentType == nullptr || pCurrentType->primitive_type() != expectedType)
						return CursorStatus::TypeMismatch;
				}
				if (requireScalar && current.elemCount != 1)
					return CursorStatus::TypeMismatch;
				if (current.size != current.elemSize * current.elemCount)
					return CursorStatus::OutOfRange;
				if (current.size == 0)
					return CursorStatus::TypeMismatch;
				if (ptr() == nullptr)
					return CursorStatus::Invalid;
				if (requireWrite) {
					if (!current.writable || m_world == nullptr || m_entity == EntityBad || m_rootType == EntityBad)
						return CursorStatus::ReadOnly;
					if (mut_ptr() == nullptr)
						return CursorStatus::Invalid;
				}
				return CursorStatus::Ok;
			}

			template <typename T>
			GAIA_NODISCARD CursorResult<T> read_primitive(Entity expectedType) const noexcept {
				CursorResult<T> result{};
				const auto status = validate_primitive(expectedType, false, true);
				if (status != CursorStatus::Ok) {
					result.status = status;
					return result;
				}
				if (size() != sizeof(T)) {
					result.status = CursorStatus::TypeMismatch;
					return result;
				}

				memcpy(&result.value, ptr(), sizeof(T));
				result.status = CursorStatus::Ok;
				return result;
			}

			template <typename T>
			GAIA_NODISCARD CursorResult<void> write_primitive(Entity expectedType, const T& value) noexcept {
				const auto status = validate_primitive(expectedType, true, true);
				if (status != CursorStatus::Ok)
					return {status};
				if (size() != sizeof(T))
					return {CursorStatus::TypeMismatch};

				memcpy(mut_ptr(), &value, sizeof(T));
				if (!commit_current_sequence_element())
					return {CursorStatus::Invalid};
				world_finish_write(*m_world, m_rootType, m_entity);
				return {CursorStatus::Ok};
			}

			bool descend_from(
					const Scope& base, const RuntimeFieldDesc& field, uint32_t fieldIdx = UINT32_MAX,
					const OpaqueFrame* pOpaqueFrame = nullptr) noexcept {
				if (!m_valid || m_components == nullptr || m_depth + 1 >= MaxDepth)
					return false;

				const auto* pType = m_components->find(field.type);
				if (pType == nullptr)
					return false;

				Entity scopeType = field.type;
				uint32_t elemSize = pType->comp.size();
				uint32_t elemCount = ComponentCacheItem::field_element_count(field);
				if (pType->typeKind == RuntimeTypeKind::Array) {
					if (field.count != 0)
						return false;
					const auto elementType = pType->element_type();
					const auto* pElementType = m_components->find(elementType);
					if (pElementType == nullptr || pType->element_count() == 0)
						return false;
					scopeType = elementType;
					elemSize = pElementType->comp.size();
					elemCount = pType->element_count();
				}
				const auto fieldSize64 = (uint64_t)elemSize * (uint64_t)elemCount;
				const auto end = (uint64_t)field.offset + fieldSize64;
				if (fieldSize64 > UINT32_MAX || end > base.size)
					return false;

				Scope next{};
				next.type = scopeType;
				next.size = (uint32_t)fieldSize64;
				next.elemSize = elemSize;
				next.elemCount = elemCount;
				next.writable = base.writable;
				const bool directSoaRoot = m_rootSoa && m_depth == 0 && pOpaqueFrame == nullptr;
				if (directSoaRoot) {
					if (fieldIdx == UINT32_MAX || m_readWorld == nullptr)
						return false;

					if (m_world != nullptr) {
						const auto view = world_mut_raw_field(*m_world, m_entity, m_rootType, fieldIdx);
						if (!view.valid() || view.size != next.size)
							return false;
						next.data = view.data;
						next.mutData = view.data;
					} else {
						const auto view = world_get_raw_field(*m_readWorld, m_entity, m_rootType, fieldIdx);
						if (!view.valid() || view.size != next.size)
							return false;
						next.data = view.data;
					}
				} else {
					if (base.data != nullptr)
						next.data = (const uint8_t*)base.data + field.offset;
					if (base.mutData != nullptr)
						next.mutData = (uint8_t*)base.mutData + field.offset;
				}

				const uint32_t nextDepth = m_depth + 1;
				const uint32_t bit = 1U << nextDepth;
				GAIA_ASSERT(((m_seqMask | m_opaqueMask) & bit) == 0);
				core::call_ctor(&m_stack[nextDepth], next);
				if (pOpaqueFrame != nullptr) {
					core::call_ctor(&m_opaqueFrames[nextDepth], *pOpaqueFrame);
					m_opaqueMask |= bit;
				}
				m_depth = nextDepth;
				return true;
			}
		};
		static_assert(sizeof(ComponentCursor) < 4096, "ComponentCursor must stay below one stack page");
		static_assert(std::is_trivially_copyable_v<ComponentCursor>, "ComponentCursor must stay trivially copyable");
		static_assert(
				std::is_trivially_destructible_v<ComponentCursor>, "ComponentCursor must stay trivially destructible");
	} // namespace ecs
} // namespace gaia
