#pragma once
#include "gaia/config/config.h"

#include <cinttypes>
#include <cstdint>
#include <type_traits>

#include "gaia/core/algorithm.h"
#include "gaia/core/bit_utils.h"

#include "gaia/mem/data_layout_policy.h"

#include "gaia/ecs/api.h"
#include "gaia/ecs/archetype.h"
#include "gaia/ecs/chunk.h"
#include "gaia/ecs/command_buffer_fwd.h"
#include "gaia/ecs/component.h"
#include "gaia/ecs/component_cache_item.h"
#include "gaia/ecs/component_cursor.h"
#include "gaia/ecs/id.h"
#include "gaia/ecs/observer_event.h"
#include "gaia/ecs/query_common.h"

namespace gaia {
	namespace ecs {
		class World;

		//! Prebound operations for one runtime sparse component store.
		struct RawSparseStoreOps {
			//! Type-erased sparse store instance.
			const void* pStore = nullptr;
			//! Reads one component value from the store.
			const void* (*funcGet)(const void*, Entity) = nullptr;
			//! Acquires mutable access to one component value.
			void* (*funcMut)(void*, Entity) = nullptr;
			//! Tests whether an entity has a value in the store.
			bool (*funcHas)(const void*, Entity) = nullptr;
			//! Size of one stored component value in bytes.
			uint32_t elemSize = 0;
		};

		bool world_bind_raw_sparse_store(const World& world, Entity component, RawSparseStoreOps& ops);
		void world_notify_on_set_entity(World& world, Entity term, Entity entity);
		template <typename T>
		void* world_typed_sparse_store_ptr(World& world, Entity component);
		template <typename T>
		const T& world_typed_sparse_store_get(const void* pStore, Entity entity);
		template <typename T>
		T& world_typed_sparse_store_mut(void* pStore, Entity entity);
		template <typename T>
		bool world_typed_sparse_store_has(const void* pStore, Entity entity);
		template <typename T>
		decltype(auto) world_query_entity_arg_by_id_cached_const(
				World& world, Entity entity, Entity id, const Archetype*& pLastArchetype, Entity& cachedOwner,
				bool& cachedDirect);
		template <typename T>
		void world_init_query_entity_arg_by_id_chunk_stable_const(
				World& world, const Chunk& chunk, const Entity* pEntities, Entity id, bool& direct, uint32_t& compIdx,
				const core::rem_cvref_t<T>*& pDataInherited);
		template <typename T>
		const core::rem_cvref_t<T>*
		world_query_inherited_arg_data_const(World& world, Entity owner, Entity id);
		bool world_term_uses_inherit_policy(const World& world, Entity term);
		template <typename T>
		Entity world_query_arg_id(World& world);

		//! Selects which entity enablement states an iterator exposes.
		enum class Constraints : uint8_t {
			//! Iterate enabled entities only.
			EnabledOnly,
			//! Iterate disabled entities only.
			DisabledOnly,
			//! Iterate both disabled and enabled entities.
			AcceptAll
		};

		//! Options for preparing a reusable QueryWork snapshot on the coordinator.
		struct QueryPrepareDesc {
			//! Row enablement filter applied while collecting matching batches.
			Constraints constraints = Constraints::EnabledOnly;
			//! Explicit deterministic work order key. When 0, automatically assigned from the active ExecScope or World.
			uint32_t workOrder = 0;
		};

		//! \cond INTERNAL
		namespace detail {
			class ChunkIterImpl;

			struct IterTermDesc {
				Entity termId = EntityBad;
				bool isEntity = false;
				bool usesSparseStorage = false;
				bool storageKnown = false;
			};

			struct ChunkIterTypedOps {
				template <typename T>
				static IterTermDesc term_desc(const ChunkIterImpl& self);
				template <typename T>
				static auto view_any(const ChunkIterImpl& self);
				template <typename T>
				static auto view_any(ChunkIterImpl& self, uint32_t termIdx);
				template <typename T>
				static auto view(const ChunkIterImpl& self);
				template <typename T>
				static auto view(const ChunkIterImpl& self, uint32_t termIdx);
				template <typename T>
				static auto view_any_mut(ChunkIterImpl& self);
				template <typename T>
				static auto view_mut(ChunkIterImpl& self);
				template <typename T>
				static auto view_mut(ChunkIterImpl& self, uint32_t termIdx);
				template <typename T>
				static auto view_any_mut(ChunkIterImpl& self, uint32_t termIdx);
				template <typename T>
				static auto sview_any_mut(ChunkIterImpl& self);
				template <typename T>
				static auto sview_mut(ChunkIterImpl& self);
				template <typename T>
				static auto sview_mut(ChunkIterImpl& self, uint32_t termIdx);
				template <typename T>
				static auto sview_any_mut(ChunkIterImpl& self, uint32_t termIdx);

			private:
				template <typename T>
				static auto view_any_mapped_impl(const ChunkIterImpl& self, uint32_t termIdx, const IterTermDesc& desc);
				template <typename T, bool TrackWrite>
				static auto view_any_mut_impl(ChunkIterImpl& self);
			};

			struct BfsChunkRun {
				const Archetype* pArchetype = nullptr;
				Chunk* pChunk = nullptr;
				uint16_t from = 0;
				uint16_t to = 0;
				uint32_t offset = 0;
			};

			//! Read-only raw byte view over one contiguous directly chunk-backed iterator value range.
			struct RawTermViewGet {
				const uint8_t* pData = nullptr;
				uint32_t elemSize = 0;
				uint32_t cnt = 0;
				uint32_t flags = ComponentRawViewFlag_None;
				//! Distance between rows in bytes. Wider than elemSize when an inheritable base is read through the
				//! column of a derived component.
				uint32_t stride = 0;

				GAIA_NODISCARD ComponentRawView operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if ((flags & ComponentRawViewFlag_Valid) == 0 || idx >= cnt)
						return {};
					if (elemSize == 0)
						return {nullptr, 0, ComponentRawViewFlag_Valid};

					return {pData + (uintptr_t)stride * idx, elemSize, ComponentRawViewFlag_Valid};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable raw byte view for a directly chunk-backed AoS iterator term.
			struct RawTermViewSet {
				uint8_t* pData = nullptr;
				uint32_t elemSize = 0;
				uint32_t cnt = 0;
				uint32_t flags = ComponentRawViewFlag_None;
				//! Distance between rows in bytes. Wider than elemSize when an inheritable base is read through the
				//! column of a derived component.
				uint32_t stride = 0;

				GAIA_NODISCARD ComponentRawMutView operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if ((flags & ComponentRawViewFlag_Valid) == 0 || idx >= cnt)
						return {};
					if (elemSize == 0)
						return {nullptr, 0, ComponentRawViewFlag_Valid};

					return {pData + (uintptr_t)stride * idx, elemSize, ComponentRawViewFlag_Valid};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Read-only raw byte view resolved by entity id.
			//! Used when runtime payloads may live outside the current chunk column.
			struct RawTermViewGetEntity {
				const Entity* pEntities = nullptr;
				const World* pWorld = nullptr;
				Entity component = EntityBad;
				uint32_t cnt = 0;
				RawSparseStoreOps sparse{};

				GAIA_NODISCARD ComponentRawView operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pEntities == nullptr || pWorld == nullptr || component == EntityBad || idx >= cnt)
						return {};

					const auto entity = pEntities[idx];
					if (sparse.pStore != nullptr) {
						if (sparse.funcHas(sparse.pStore, entity))
							return {sparse.funcGet(sparse.pStore, entity), sparse.elemSize, ComponentRawViewFlag_Valid};
					}

					return world_get_raw(*pWorld, entity, component);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable raw byte view resolved by entity id.
			//! Used when runtime payloads may live outside the current chunk column.
			struct RawTermViewSetEntity {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity component = EntityBad;
				uint32_t cnt = 0;
				RawSparseStoreOps sparse{};

				GAIA_NODISCARD ComponentRawMutView operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pEntities == nullptr || pWorld == nullptr || component == EntityBad || idx >= cnt)
						return {};

					const auto entity = pEntities[idx];
					if (sparse.pStore != nullptr)
						return {
								sparse.funcMut(const_cast<void*>(sparse.pStore), entity), sparse.elemSize, ComponentRawViewFlag_Valid};

					return world_mut_raw(*pWorld, entity, component);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Read-only term view for chunk-backed AoS data.
			//! Used by direct iteration paths that can guarantee contiguous component storage.
			template <typename U>
			struct EntityTermViewGetPointer {
				const U* pData = nullptr;
				uint32_t cnt = 0;
				//! Distance between values in bytes. Read only for inheritable bases, whose values can sit in the wider
				//! column of a derived component. Other types index the column as an array of U.
				uint16_t stride = (uint16_t)sizeof(U);

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if constexpr (mem::is_strided_aos_v<U>)
						return *(const U*)(const void*)((const uint8_t*)pData + idx * stride);
					else
						return pData[idx];
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return pData;
				}
			};

			//! Mutable term view for chunk-backed AoS data.
			//! Exposes direct references to contiguous component storage without any world lookup.
			template <typename U>
			struct EntityTermViewSetPointer {
				U* pData = nullptr;
				uint32_t cnt = 0;
				//! Distance between values in bytes. Read only for inheritable bases, whose values can sit in the wider
				//! column of a derived component. Other types index the column as an array of U.
				uint16_t stride = (uint16_t)sizeof(U);

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					if constexpr (mem::is_strided_aos_v<U>)
						return *(U*)(void*)((uint8_t*)pData + idx * stride);
					else
						return pData[idx];
				}

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if constexpr (mem::is_strided_aos_v<U>)
						return *(const U*)(const void*)((const uint8_t*)pData + idx * stride);
					else
						return static_cast<const U&>(pData[idx]);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD U* data() noexcept {
					return pData;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return pData;
				}
			};

			//! Mutable term view for AoS data resolved through the world.
			//! Used when writes target sparse storage rather than archetype chunk columns.
			template <typename U, bool WriteIm>
			struct EntityTermViewSetEntity {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					if constexpr (WriteIm)
						return world_query_entity_arg_by_id<U&>(*pWorld, pEntities[idx], id);
					else
						return world_query_entity_arg_by_id_raw<U&>(*pWorld, pEntities[idx], id);
				}

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return world_query_entity_arg_by_id<const U&>(*pWorld, pEntities[idx], id);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD U* data() noexcept {
					return nullptr;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return nullptr;
				}
			};

			//! Read-only typed sparse view with a store bound once for the iterator range.
			template <typename U>
			struct EntityTermViewGetSparse {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				const void* pStore = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					if (world_typed_sparse_store_has<U>(pStore, entity))
						return world_typed_sparse_store_get<U>(pStore, entity);
					return world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return nullptr;
				}
			};

			//! Mutable typed sparse view with a store bound once for the iterator range.
			template <typename U>
			struct EntityTermViewSetSparse {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				void* pStore = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					if (world_typed_sparse_store_has<U>(pStore, entity))
						return world_typed_sparse_store_mut<U>(pStore, entity);
					return world_query_entity_arg_by_id_raw<U&>(*pWorld, entity, id);
				}

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					if (world_typed_sparse_store_has<U>(pStore, entity))
						return world_typed_sparse_store_get<U>(pStore, entity);
					return world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD U* data() noexcept {
					return nullptr;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return nullptr;
				}
			};

			//! Read-only AoS term view fallback for APIs where storage mode is known only at runtime.
			//! Direct iteration paths should use EntityTermViewGetPointer/Entity instead.
			template <typename U>
			struct EntityTermViewGet {
				const U* pData = nullptr;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				const U* pDataInherited = nullptr;
				mutable const Archetype* pLastArchetype = nullptr;
				mutable Entity cachedOwner = EntityBad;
				mutable bool cachedDirect = false;
				//! Distance between values in bytes. Read only for inheritable bases, whose values can sit in the wider
				//! column of a derived component. Other types index the column as an array of U.
				uint16_t stride = (uint16_t)sizeof(U);

				static EntityTermViewGet pointer(const U* pData, uint32_t cnt) {
					return {pData, nullptr, nullptr, EntityBad, cnt, nullptr, nullptr, EntityBad, false};
				}

				static EntityTermViewGet entity(const Entity* pEntities, World* pWorld, Entity id, uint32_t cnt) {
					return {nullptr, pEntities, pWorld, id, cnt, nullptr, nullptr, EntityBad, false};
				}

				static EntityTermViewGet inherited(const U* pDataInherited, uint32_t cnt) {
					return {nullptr, nullptr, nullptr, EntityBad, cnt, pDataInherited, nullptr, EntityBad, false};
				}

				static EntityTermViewGet entity_chunk_stable(
						const Entity* pEntities, const Chunk* pChunk, World* pWorld, Entity id, uint16_t rowBase, uint32_t cnt) {
					uint32_t compIdx = BadIndex;
					const U* pDataInherited = nullptr;
					bool direct = false;
					world_init_query_entity_arg_by_id_chunk_stable_const<U>(
							*pWorld, *pChunk, pEntities, id, direct, compIdx, pDataInherited);
					const U* pData = nullptr;
					if (direct)
						pData = reinterpret_cast<const U*>(pChunk->comp_ptr(compIdx, rowBase));

					EntityTermViewGet view{
							pData, (pData == nullptr && pDataInherited == nullptr) ? pEntities : nullptr, pWorld, id, cnt,
							pDataInherited, nullptr, EntityBad, false};
					if constexpr (mem::is_strided_aos_v<U>) {
						if (direct)
							view.stride = pChunk->comp_stride(compIdx);
					}
					return view;
				}

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pData != nullptr) {
						if constexpr (mem::is_strided_aos_v<U>)
							return *(const U*)(const void*)((const uint8_t*)pData + idx * stride);
						else
							return pData[idx];
					}
					if (pDataInherited != nullptr) {
						GAIA_ASSERT(pDataInherited != nullptr);
						return *pDataInherited;
					}

					return world_query_entity_arg_by_id_cached_const<const U&>(
							*pWorld, pEntities[idx], id, pLastArchetype, cachedOwner, cachedDirect);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return pData;
				}
			};

			//! Mutable AoS term view fallback for APIs where storage mode is known only at runtime.
			//! Direct iteration paths should use EntityTermViewSetPointer/Entity instead.
			template <typename U>
			struct EntityTermViewSet {
				U* pData = nullptr;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				bool writeIm = true;
				//! Distance between values in bytes. Read only for inheritable bases, whose values can sit in the wider
				//! column of a derived component. Other types index the column as an array of U.
				uint16_t stride = (uint16_t)sizeof(U);
				bool isSingle = false;

				static EntityTermViewSet pointer(U* pData, uint32_t cnt) {
					return {pData, nullptr, nullptr, EntityBad, cnt, true};
				}

				static EntityTermViewSet single(U* pData, uint32_t cnt) {
					return {pData, nullptr, nullptr, EntityBad, cnt, true, (uint16_t)sizeof(U), true};
				}

				static EntityTermViewSet
				entity(const Entity* pEntities, World* pWorld, Entity id, uint32_t cnt, bool writeIm = true) {
					return {nullptr, pEntities, pWorld, id, cnt, writeIm};
				}

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					if (pData != nullptr) {
						if (isSingle)
							return *pData;
						if constexpr (mem::is_strided_aos_v<U>)
							return *(U*)(void*)((uint8_t*)pData + idx * stride);
						else
							return pData[idx];
					}

					if (writeIm)
						return EntityTermViewSetEntity<U, true>{pEntities, pWorld, id, cnt}[idx];
					return EntityTermViewSetEntity<U, false>{pEntities, pWorld, id, cnt}[idx];
				}

				GAIA_NODISCARD decltype(auto) operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pData != nullptr) {
						if (isSingle)
							return static_cast<const U&>(*pData);
						if constexpr (mem::is_strided_aos_v<U>)
							return *(const U*)(const void*)((const uint8_t*)pData + idx * stride);
						else
							return static_cast<const U&>(pData[idx]);
					}

					return world_query_entity_arg_by_id<const U&>(*pWorld, pEntities[idx], id);
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}

				GAIA_NODISCARD U* data() noexcept {
					return pData;
				}

				GAIA_NODISCARD const U* data() const noexcept {
					return pData;
				}
			};

			//! Writable row proxy for chunk-backed SoA data.
			//! Reads and writes the full structured value directly from SoA storage.
			template <typename U>
			struct SoATermRowWriteProxyPointer {
				using raw_view_policy = mem::data_view_policy_soa<U::gaia_Data_Layout, U>;

				uint8_t* pData = nullptr;
				uint32_t dataSize = 0;
				uint32_t idx = 0;

				constexpr SoATermRowWriteProxyPointer() noexcept = default;
				constexpr SoATermRowWriteProxyPointer(uint8_t* data, uint32_t size, uint32_t index) noexcept:
						pData(data), dataSize(size), idx(index) {}
				constexpr SoATermRowWriteProxyPointer(const SoATermRowWriteProxyPointer&) noexcept = default;

				GAIA_NODISCARD operator U() const {
					return raw_view_policy::get(std::span<const uint8_t>{pData, dataSize}, idx);
				}

				SoATermRowWriteProxyPointer& operator=(const SoATermRowWriteProxyPointer& other) {
					return *this = (U)other;
				}

				void proxy_swap(SoATermRowWriteProxyPointer& other) {
					const U tmp = *this;
					*this = (U)other;
					other = tmp;
				}

				friend void swap(SoATermRowWriteProxyPointer lhs, SoATermRowWriteProxyPointer rhs) {
					lhs.proxy_swap(rhs);
				}

				SoATermRowWriteProxyPointer& operator=(const U& value) {
					raw_view_policy::set(std::span<uint8_t>{pData, dataSize}, idx) = value;
					return *this;
				}
			};

			//! Shared world-resolved write-proxy state for SoA entity rows and fields.
			struct SoATermEntityWriteState {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t idx = 0;
				Entity singleEntity = EntityBad;
			};

			//! Writable row proxy for SoA data resolved through the world.
			//! Reads and writes the full structured value through the world store.
			template <typename U, bool WriteIm>
			struct SoATermRowWriteProxyEntity: SoATermEntityWriteState {
				constexpr SoATermRowWriteProxyEntity() noexcept = default;
				explicit constexpr SoATermRowWriteProxyEntity(const SoATermEntityWriteState& state) noexcept:
						SoATermEntityWriteState(state) {}
				constexpr SoATermRowWriteProxyEntity(const SoATermRowWriteProxyEntity&) noexcept = default;

				GAIA_NODISCARD operator U() const {
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					return world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
				}

				SoATermRowWriteProxyEntity& operator=(const SoATermRowWriteProxyEntity& other) {
					return *this = (U)other;
				}

				void proxy_swap(SoATermRowWriteProxyEntity& other) {
					const U tmp = *this;
					*this = (U)other;
					other = tmp;
				}

				friend void swap(SoATermRowWriteProxyEntity lhs, SoATermRowWriteProxyEntity rhs) {
					lhs.proxy_swap(rhs);
				}

				SoATermRowWriteProxyEntity& operator=(const U& value) {
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					if constexpr (WriteIm)
						world_query_entity_arg_by_id<U&>(*pWorld, entity, id) = value;
					else
						world_query_entity_arg_by_id_raw<U&>(*pWorld, entity, id) = value;
					return *this;
				}
			};

			//! Read-only field proxy for a single SoA member in chunk-backed storage.
			//! Exposes a contiguous field span so the hot path can index it directly.
			template <typename U, size_t Item>
			struct SoATermFieldReadProxyPointer {
				using view_policy = mem::data_view_policy_soa_get<U::gaia_Data_Layout, U>;
				using value_type = typename view_policy::template data_view_policy_idx_info<Item>::const_value_type;

				const value_type* pData = nullptr;
				uint32_t cnt = 0;

				GAIA_NODISCARD value_type operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return pData[idx];
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Read-only field proxy for a single SoA member resolved through the world.
			//! Resolves the whole value via the world store and projects the requested field.
			template <typename U, size_t Item>
			struct SoATermFieldReadProxyEntity {
				using view_policy = mem::data_view_policy_soa_get<U::gaia_Data_Layout, U>;
				using value_type = typename view_policy::template data_view_policy_idx_info<Item>::const_value_type;

				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD value_type operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					const U value = world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
					return std::get<Item>(meta::struct_to_tuple(value));
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable field proxy for a single SoA member in chunk-backed storage.
			//! Returns raw references so arithmetic updates compile down to plain field writes.
			template <typename U, size_t Item>
			struct SoATermFieldWriteProxyPointer {
				using view_policy = mem::data_view_policy_soa_set<U::gaia_Data_Layout, U>;
				using value_type = typename view_policy::template data_view_policy_idx_info<Item>::value_type;

				value_type* pData = nullptr;
				uint32_t cnt = 0;

				GAIA_NODISCARD value_type& operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					return pData[idx];
				}

				GAIA_NODISCARD const value_type& operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return pData[idx];
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable field proxy for a single SoA member resolved through the world.
			//! Updates reconstruct the whole value, modify one field and store it back.
			template <typename U, size_t Item, bool WriteIm>
			struct SoATermFieldWriteProxyEntity {
				using view_policy = mem::data_view_policy_soa_set<U::gaia_Data_Layout, U>;
				using value_type = typename view_policy::template data_view_policy_idx_info<Item>::value_type;

				//! Proxy representing one writable field element resolved through the world.
				struct ElementProxy: SoATermEntityWriteState {
					constexpr ElementProxy() noexcept = default;
					explicit constexpr ElementProxy(const SoATermEntityWriteState& state) noexcept:
							SoATermEntityWriteState(state) {}
					constexpr ElementProxy(const ElementProxy&) noexcept = default;

					GAIA_NODISCARD operator value_type() const {
						const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
						const U value = world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
						return std::get<Item>(meta::struct_to_tuple(value));
					}

					ElementProxy& operator=(const ElementProxy& other) {
						return *this = (value_type)other;
					}

					void proxy_swap(ElementProxy& other) {
						const value_type tmp = *this;
						*this = (value_type)other;
						other = tmp;
					}

					friend void swap(ElementProxy lhs, ElementProxy rhs) {
						lhs.proxy_swap(rhs);
					}

					ElementProxy& operator=(const value_type& value) {
						const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
						auto data = world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
						auto tuple = meta::struct_to_tuple(data);
						std::get<Item>(tuple) = value;
						if constexpr (WriteIm)
							world_query_entity_arg_by_id<U&>(*pWorld, entity, id) = meta::tuple_to_struct<U>(GAIA_MOV(tuple));
						else
							world_query_entity_arg_by_id_raw<U&>(*pWorld, entity, id) = meta::tuple_to_struct<U>(GAIA_MOV(tuple));
						return *this;
					}

					template <typename V>
					ElementProxy& operator+=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current + GAIA_FWD(value));
					}

					template <typename V>
					ElementProxy& operator-=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current - GAIA_FWD(value));
					}

					template <typename V>
					ElementProxy& operator*=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current * GAIA_FWD(value));
					}

					template <typename V>
					ElementProxy& operator/=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current / GAIA_FWD(value));
					}
				};

				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD ElementProxy operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return ElementProxy{{pEntities, pWorld, id, (uint32_t)idx, singleEntity}};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Read-only SoA term view for chunk-backed storage only.
			//! Used by direct iteration paths once the term has been resolved to a chunk column.
			template <typename U>
			struct SoATermViewGetPointer {
				using raw_view_policy = mem::data_view_policy_soa<U::gaia_Data_Layout, U>;
				using read_view_policy = mem::data_view_policy_soa_get<U::gaia_Data_Layout, U>;

				const uint8_t* pData = nullptr;
				uint32_t dataSize = 0;
				uint32_t idxBase = 0;
				uint32_t cnt = 0;

				GAIA_NODISCARD U operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return raw_view_policy::get(std::span<const uint8_t>{pData, dataSize}, idxBase + idx);
				}

				template <size_t Item>
				GAIA_NODISCARD auto get() const {
					const auto field = read_view_policy{std::span<const uint8_t>{pData, dataSize}}.template get<Item>();
					return SoATermFieldReadProxyPointer<U, Item>{field.data() + idxBase, cnt};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Read-only SoA term view resolved through the world.
			//! Used when the queried SoA payload is resolved by entity id.
			template <typename U>
			struct SoATermViewGetEntity {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD U operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					return world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
				}

				template <size_t Item>
				GAIA_NODISCARD auto get() const {
					return SoATermFieldReadProxyEntity<U, Item>{pEntities, pWorld, id, cnt, singleEntity};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable SoA term view for chunk-backed storage only.
			//! Provides direct row and field access without carrying any entity fallback state.
			template <typename U>
			struct SoATermViewSetPointer {
				using raw_view_policy = mem::data_view_policy_soa<U::gaia_Data_Layout, U>;
				using read_view_policy = mem::data_view_policy_soa_get<U::gaia_Data_Layout, U>;
				using write_view_policy = mem::data_view_policy_soa_set<U::gaia_Data_Layout, U>;

				uint8_t* pData = nullptr;
				uint32_t dataSize = 0;
				uint32_t idxBase = 0;
				uint32_t cnt = 0;

				GAIA_NODISCARD auto operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					return SoATermRowWriteProxyPointer<U>{pData, dataSize, idxBase + (uint32_t)idx};
				}

				GAIA_NODISCARD U operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return raw_view_policy::get(std::span<const uint8_t>{pData, dataSize}, idxBase + idx);
				}

				template <size_t Item>
				GAIA_NODISCARD auto get() const {
					const auto field = read_view_policy{std::span<const uint8_t>{pData, dataSize}}.template get<Item>();
					return SoATermFieldReadProxyPointer<U, Item>{field.data() + idxBase, cnt};
				}

				template <size_t Item>
				GAIA_NODISCARD auto set() {
					auto field = write_view_policy{std::span<uint8_t>{pData, dataSize}}.template set<Item>();
					return SoATermFieldWriteProxyPointer<U, Item>{field.data() + idxBase, cnt};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable SoA term view resolved through the world.
			//! Reads and writes rows and fields through the world store.
			template <typename U, bool WriteIm>
			struct SoATermViewSetEntity {
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD auto operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					return SoATermRowWriteProxyEntity<U, WriteIm>{{pEntities, pWorld, id, (uint32_t)idx, singleEntity}};
				}

				GAIA_NODISCARD U operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					const auto entity = singleEntity != EntityBad ? singleEntity : pEntities[idx];
					return world_query_entity_arg_by_id<const U&>(*pWorld, entity, id);
				}

				template <size_t Item>
				GAIA_NODISCARD auto get() const {
					return SoATermFieldReadProxyEntity<U, Item>{pEntities, pWorld, id, cnt, singleEntity};
				}

				template <size_t Item>
				GAIA_NODISCARD auto set() {
					return SoATermFieldWriteProxyEntity<U, Item, WriteIm>{pEntities, pWorld, id, cnt, singleEntity};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Shared runtime-fallback write-proxy state for SoA rows.
			struct SoATermRowWriteProxyState {
				uint8_t* pData = nullptr;
				uint32_t dataSize = 0;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t idx = 0;
				bool writeIm = true;
				Entity singleEntity = EntityBad;
			};

			//! Writable SoA row proxy fallback for APIs where storage mode is known only at runtime.
			//! Direct chunk-backed paths should use SoATermRowWriteProxyPointer instead.
			template <typename U>
			struct SoATermRowWriteProxy: SoATermRowWriteProxyState {
				constexpr SoATermRowWriteProxy() noexcept = default;
				explicit constexpr SoATermRowWriteProxy(const SoATermRowWriteProxyState& state) noexcept:
						SoATermRowWriteProxyState(state) {}
				constexpr SoATermRowWriteProxy(const SoATermRowWriteProxy&) noexcept = default;

				GAIA_NODISCARD operator U() const {
					if (pData != nullptr)
						return (U)SoATermRowWriteProxyPointer<U>{pData, dataSize, idx};

					if (writeIm)
						return (U)SoATermRowWriteProxyEntity<U, true>{{pEntities, pWorld, id, idx, singleEntity}};
					return (U)SoATermRowWriteProxyEntity<U, false>{{pEntities, pWorld, id, idx, singleEntity}};
				}

				SoATermRowWriteProxy& operator=(const SoATermRowWriteProxy& other) {
					return *this = (U)other;
				}

				void proxy_swap(SoATermRowWriteProxy& other) {
					const U tmp = *this;
					*this = (U)other;
					other = tmp;
				}

				friend void swap(SoATermRowWriteProxy lhs, SoATermRowWriteProxy rhs) {
					lhs.proxy_swap(rhs);
				}

				SoATermRowWriteProxy& operator=(const U& value) {
					if (pData != nullptr) {
						SoATermRowWriteProxyPointer<U>{pData, dataSize, idx} = value;
					} else if (writeIm)
						SoATermRowWriteProxyEntity<U, true>{{pEntities, pWorld, id, idx, singleEntity}} = value;
					else
						SoATermRowWriteProxyEntity<U, false>{{pEntities, pWorld, id, idx, singleEntity}} = value;
					return *this;
				}
			};

			//! Read-only SoA field proxy fallback for APIs where storage mode is known only at runtime.
			//! Direct chunk-backed paths should use SoATermFieldReadProxyPointer instead.
			template <typename U, size_t Item>
			struct SoATermFieldReadProxy {
				using value_type = typename SoATermFieldReadProxyPointer<U, Item>::value_type;

				const value_type* pData = nullptr;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD value_type operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pData != nullptr)
						return SoATermFieldReadProxyPointer<U, Item>{pData, cnt}[idx];

					return SoATermFieldReadProxyEntity<U, Item>{pEntities, pWorld, id, cnt, singleEntity}[idx];
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable SoA field proxy fallback for APIs where storage mode is known only at runtime.
			//! Direct chunk-backed paths should use SoATermFieldWriteProxyPointer instead.
			template <typename U, size_t Item>
			struct SoATermFieldWriteProxy {
				using value_type = typename SoATermFieldWriteProxyPointer<U, Item>::value_type;

				value_type* pData = nullptr;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t cnt = 0;
				bool writeIm = true;
				Entity singleEntity = EntityBad;

				//! Shared runtime-fallback write-proxy state for a single SoA field element.
				struct ElementState {
					value_type* pData = nullptr;
					const Entity* pEntities = nullptr;
					World* pWorld = nullptr;
					Entity id = EntityBad;
					uint32_t idx = 0;
					bool writeIm = true;
					Entity singleEntity = EntityBad;
				};

				//! Proxy representing a single writable SoA field element in the runtime fallback path only.
				//! Direct chunk-backed paths should use SoATermFieldWriteProxyPointer, which returns raw field references.
				struct ElementProxy {
					value_type* pData = nullptr;
					const Entity* pEntities = nullptr;
					World* pWorld = nullptr;
					Entity id = EntityBad;
					uint32_t idx = 0;
					bool writeIm = true;
					Entity singleEntity = EntityBad;

					constexpr ElementProxy() noexcept = default;
					explicit constexpr ElementProxy(const ElementState& state) noexcept:
							pData(state.pData), pEntities(state.pEntities), pWorld(state.pWorld), id(state.id), idx(state.idx),
							writeIm(state.writeIm), singleEntity(state.singleEntity) {}
					constexpr ElementProxy(const ElementProxy&) noexcept = default;

					GAIA_NODISCARD operator value_type() const {
						if (pData != nullptr)
							return SoATermFieldWriteProxyPointer<U, Item>{pData, idx + 1}[idx];

						if (writeIm)
							return SoATermFieldWriteProxyEntity<U, Item, true>{pEntities, pWorld, id, idx + 1, singleEntity}[idx];
						return SoATermFieldWriteProxyEntity<U, Item, false>{pEntities, pWorld, id, idx + 1, singleEntity}[idx];
					}

					ElementProxy& operator=(const ElementProxy& other) {
						return *this = (value_type)other;
					}

					void proxy_swap(ElementProxy& other) {
						const value_type tmp = *this;
						*this = (value_type)other;
						other = tmp;
					}

					friend void swap(ElementProxy lhs, ElementProxy rhs) {
						lhs.proxy_swap(rhs);
					}

					ElementProxy& operator=(const value_type& value) {
						if (pData != nullptr) {
							SoATermFieldWriteProxyPointer<U, Item>{pData, idx + 1}[idx] = value;
							return *this;
						}

						if (writeIm)
							SoATermFieldWriteProxyEntity<U, Item, true>{pEntities, pWorld, id, idx + 1, singleEntity}[idx] = value;
						else
							SoATermFieldWriteProxyEntity<U, Item, false>{pEntities, pWorld, id, idx + 1, singleEntity}[idx] = value;
						return *this;
					}

					template <typename V>
					ElementProxy& operator+=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current + GAIA_FWD(value));
					}

					template <typename V>
					ElementProxy& operator-=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current - GAIA_FWD(value));
					}

					template <typename V>
					ElementProxy& operator*=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current * GAIA_FWD(value));
					}

					template <typename V>
					ElementProxy& operator/=(V&& value) {
						const value_type current = operator value_type();
						return operator=(current / GAIA_FWD(value));
					}
				};

				GAIA_NODISCARD ElementProxy operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					return ElementProxy{{pData, pEntities, pWorld, id, (uint32_t)idx, writeIm, singleEntity}};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Read-only SoA term view fallback for APIs where storage mode is known only at runtime.
			//! Direct chunk-backed paths should use SoATermViewGetPointer instead.
			template <typename U>
			struct SoATermViewGet {
				const uint8_t* pData = nullptr;
				uint32_t dataSize = 0;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t idxBase = 0;
				uint32_t cnt = 0;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD U operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pData != nullptr)
						return SoATermViewGetPointer<U>{pData, dataSize, idxBase, cnt}[idx];

					return SoATermViewGetEntity<U>{pEntities, pWorld, id, cnt, singleEntity}[idx];
				}

				template <size_t Item>
				GAIA_NODISCARD auto get() const {
					if (pData != nullptr) {
						const auto field = SoATermViewGetPointer<U>{pData, dataSize, idxBase, cnt}.template get<Item>();
						return SoATermFieldReadProxy<U, Item>{field.pData, nullptr, pWorld, id, cnt};
					}

					const auto field = SoATermViewGetEntity<U>{pEntities, pWorld, id, cnt, singleEntity}.template get<Item>();
					return SoATermFieldReadProxy<U, Item>{
							nullptr, field.pEntities, field.pWorld, field.id, field.cnt, singleEntity};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			//! Mutable SoA term view fallback for APIs where storage mode is known only at runtime.
			//! Direct chunk-backed paths should use SoATermViewSetPointer instead.
			template <typename U>
			struct SoATermViewSet {
				uint8_t* pData = nullptr;
				uint32_t dataSize = 0;
				const Entity* pEntities = nullptr;
				World* pWorld = nullptr;
				Entity id = EntityBad;
				uint32_t idxBase = 0;
				uint32_t cnt = 0;
				bool writeIm = true;
				Entity singleEntity = EntityBad;

				GAIA_NODISCARD auto operator[](size_t idx) {
					GAIA_ASSERT(idx < cnt);
					return SoATermRowWriteProxy<U>{
							{pData, dataSize, pEntities, pWorld, id, idxBase + (uint32_t)idx, writeIm, singleEntity}};
				}

				GAIA_NODISCARD U operator[](size_t idx) const {
					GAIA_ASSERT(idx < cnt);
					if (pData != nullptr)
						return SoATermViewSetPointer<U>{pData, dataSize, idxBase, cnt}[idx];

					return SoATermViewSetEntity<U, true>{pEntities, pWorld, id, cnt, singleEntity}[idx];
				}

				template <size_t Item>
				GAIA_NODISCARD auto get() const {
					if (pData != nullptr) {
						const auto field = SoATermViewSetPointer<U>{pData, dataSize, idxBase, cnt}.template get<Item>();
						return SoATermFieldReadProxy<U, Item>{field.pData, nullptr, pWorld, id, cnt};
					}

					const auto field = SoATermViewSetEntity<U, true>{pEntities, pWorld, id, cnt, singleEntity}.template get<Item>();
					return SoATermFieldReadProxy<U, Item>{
							nullptr, field.pEntities, field.pWorld, field.id, field.cnt, singleEntity};
				}

				template <size_t Item>
				GAIA_NODISCARD auto set() {
					if (pData != nullptr) {
						auto field = SoATermViewSetPointer<U>{pData, dataSize, idxBase, cnt}.template set<Item>();
						return SoATermFieldWriteProxy<U, Item>{field.pData, nullptr, pWorld, id, cnt};
					}

					if (writeIm) {
						const auto field = SoATermViewSetEntity<U, true>{pEntities, pWorld, id, cnt, singleEntity}.template set<Item>();
						return SoATermFieldWriteProxy<U, Item>{
								nullptr, field.pEntities, field.pWorld, field.id, field.cnt, true, singleEntity};
					}

					const auto field = SoATermViewSetEntity<U, false>{pEntities, pWorld, id, cnt, singleEntity}.template set<Item>();
					return SoATermFieldWriteProxy<U, Item>{
							nullptr, field.pEntities, field.pWorld, field.id, field.cnt, false, singleEntity};
				}

				GAIA_NODISCARD constexpr size_t size() const noexcept {
					return cnt;
				}
			};

			class ChunkIterImpl {
				friend struct ChunkIterTypedOps;

			protected:
				using CompIndicesBitView = core::bit_view<ChunkHeader::MAX_COMPONENTS_BITS>;

				//! World pointer
				const World* m_pWorld = nullptr;
				//! Currently iterated archetype
				const Archetype* m_pArchetype = nullptr;
				//! Chunk currently associated with the iterator
				Chunk* m_pChunk = nullptr;
				//! ChunkHeader::MAX_COMPONENTS values for component indices mapping for the parent archetype
				const uint8_t* m_pCompIndices = nullptr;
				//! Query term declarations used for validation and `.src(...)` payload resolution.
				const QueryCtx::Data* m_pQueryAccess = nullptr;
				//! Optional inherited term data view for exact semantic self-source terms.
				InheritedTermDataView m_inheritedData;
				//! Optional per-term ids used by one-row direct iterators when a term resolves semantically.
				const Entity* m_pTermIdMapping = nullptr;
				//! Whether mutable access should finish writes immediately or defer them until the callback returns.
				bool m_writeIm = true;
				//! Which entity subset the iterator currently exposes from the chunk.
				Constraints m_constraints = Constraints::EnabledOnly;
#if GAIA_OBSERVERS_ENABLED
				//! Logical event exposed while an observer callback is running.
				ObserverEvent m_observerEvent = ObserverEvent::None;
#endif
				//! Chunk-backed columns that were exposed as mutable during the current callback.
				uint8_t m_touchedCompIndices[ChunkHeader::MAX_COMPONENTS];
				uint8_t m_touchedCompCnt = 0;
				//! Entity-backed terms that were exposed as mutable during the current callback.
				Entity m_touchedTerms[ChunkHeader::MAX_COMPONENTS];
				uint8_t m_touchedTermCnt = 0;
				//! Stable copy of the currently iterated entity rows for mutable world-resolved views.
				//! The union keeps the array uninitialized. Clearing it would dominate the cost of small queries.
				union {
					Entity m_entitySnapshot[ChunkHeader::MAX_CHUNK_ENTITIES];
				};
				bool m_entitySnapshotValid = false;
				//! Row of the first entity we iterate from
				uint16_t m_from;
				//! Row of the last entity we iterate to
				uint16_t m_to;
				//! GroupId. 0 if not set.
				GroupId m_groupId = 0;
				//! User-owned pointer supplied by the caller driving this iteration.
				void* m_pCtx = nullptr;

			public:
				ChunkIterImpl() {}
				~ChunkIterImpl() = default;
				ChunkIterImpl(ChunkIterImpl&&) noexcept = default;
				ChunkIterImpl& operator=(ChunkIterImpl&&) noexcept = default;
				ChunkIterImpl(const ChunkIterImpl&) = delete;
				ChunkIterImpl& operator=(const ChunkIterImpl&) = delete;

				void set_world(const World* pWorld) {
					GAIA_ASSERT(pWorld != nullptr);
					m_pWorld = pWorld;
				}

				GAIA_NODISCARD World* world() {
					GAIA_ASSERT(m_pWorld != nullptr);
					return const_cast<World*>(m_pWorld);
				}

				GAIA_NODISCARD const World* world() const {
					GAIA_ASSERT(m_pWorld != nullptr);
					return m_pWorld;
				}

				void set_archetype(const Archetype* pArchetype) {
					GAIA_ASSERT(pArchetype != nullptr);
					m_pArchetype = pArchetype;
				}

				// GAIA_NODISCARD Archetype* archetype() {
				// 	GAIA_ASSERT(m_pArchetype != nullptr);
				// 	return m_pArchetype;
				// }

				GAIA_NODISCARD const Archetype* archetype() const {
					GAIA_ASSERT(m_pArchetype != nullptr);
					return m_pArchetype;
				}

				void set_chunk(Chunk* pChunk) {
					GAIA_ASSERT(pChunk != nullptr);
					m_pChunk = pChunk;
					m_entitySnapshotValid = false;
					m_from = start_index(m_pChunk, m_constraints);
					m_to = end_index(m_pChunk, m_constraints);
				}

				void set_chunk(Chunk* pChunk, uint16_t from, uint16_t to) {
					if (from == 0 && to == 0) {
						set_chunk(pChunk);
						return;
					}

					GAIA_ASSERT(pChunk != nullptr);
					m_pChunk = pChunk;
					m_entitySnapshotValid = false;
					m_from = from;
					m_to = to;
				}

				GAIA_NODISCARD const Chunk* chunk() const {
					GAIA_ASSERT(m_pChunk != nullptr);
					return m_pChunk;
				}

				void set_comp_indices(const uint8_t* pCompIndices) {
					m_pCompIndices = pCompIndices;
				}

				//! Binds compiled query term metadata for access validation and fixed-source payload resolution.
				//! \param pQueryAccess Compiled query access metadata, or nullptr outside query execution.
				void set_query_access(const QueryCtx::Data* pQueryAccess) {
					m_pQueryAccess = pQueryAccess;
				}
#if GAIA_ASSERT_ENABLED

				//! Rejects out-of-range query field indices and payload access through an explicitly presence-only query field.
				//! \param termIdx Authored query field index.
				//! \param fallbackId Typed payload id used by unmapped inherited accessors.
				void assert_term_access(uint32_t termIdx, Entity fallbackId = EntityBad) const {
					if (m_pQueryAccess == nullptr)
						return;
					GAIA_ASSERT(termIdx < m_pQueryAccess->idsCnt && "Query field index out of range");
					if (!m_pQueryAccess->has_match_terms())
						return;

					GAIA_FOR(m_pQueryAccess->idsCnt) {
						if (m_pQueryAccess->terms[i].fieldIndex == termIdx) {
							GAIA_ASSERT(
									m_pQueryAccess->terms[i].access != QueryAccess::Match &&
									"Presence-only terms have no payload access");
							return;
						}
					}
					if (fallbackId != EntityBad)
						assert_term_access(fallbackId);
				}

				//! Tests whether an entity-resolved payload is excluded by presence-only query terms.
				//! \param data Compiled query access metadata.
				//! \param component Component entity or exact relationship pair to access.
				//! \param selfSourceOnly True when access resolves only from the iterated entity.
				//! \return True unless only presence-only positive terms match the requested payload.
				GAIA_NODISCARD static bool
				allows_term_access(const QueryCtx::Data& data, Entity component, bool selfSourceOnly = true) {
					if (!data.has_match_terms())
						return true;

					bool matchOnly = false;
					GAIA_FOR(data.idsCnt) {
						const auto& term = data.terms[i];
						if (term.op == QueryOpKind::Not || (selfSourceOnly && !query_term_maps_to_current_archetype(term)))
							continue;

						const bool matches =
								term.id == component ||
								(term.id.pair() && component.pair() && (is_wildcard(term.id.id()) || term.id.id() == component.id()) &&
								 (is_wildcard(term.id.gen()) || term.id.gen() == component.gen()));
						if (!matches)
							continue;
						if (term.access != QueryAccess::Match)
							return true;
						matchOnly = true;
					}
					return !matchOnly;
				}

				//! Rejects payload access to explicitly presence-only terms resolved from the iterated entity.
				//! \param component Component entity or exact relationship pair to access.
				void assert_term_access(Entity component) const {
					GAIA_ASSERT(
							(m_pQueryAccess == nullptr || allows_term_access(*m_pQueryAccess, component)) &&
							"Presence-only terms have no payload access");
				}
#endif

				void set_inherited_data(InheritedTermDataView inheritedData) {
					m_inheritedData = inheritedData;
				}

				void set_term_ids(const Entity* pTermIds) {
					m_pTermIdMapping = pTermIds;
				}

				GAIA_NODISCARD const uint8_t* comp_indices() const {
					return m_pCompIndices;
				}

				GAIA_NODISCARD InheritedTermDataView inherited_data() const {
					return m_inheritedData;
				}

				GAIA_NODISCARD const Entity* term_ids() const {
					return m_pTermIdMapping;
				}

				void set_write_im(bool value) {
					m_writeIm = value;
					clear_touched_writes();
				}

				void set_constraints(Constraints constraints) {
					m_constraints = constraints;
					if (m_pChunk != nullptr) {
						m_from = start_index(m_pChunk, m_constraints);
						m_to = end_index(m_pChunk, m_constraints);
						m_entitySnapshotValid = false;
					}
				}

				//! Initializes stable query execution state stored by the iterator.
				//! \param pWorld World associated with the query iteration.
				//! \param constraints Entity-row subset exposed by the iterator.
				//! \param writeIm True to finish mutable views immediately. False to defer write finalization.
				void init_query_state(const World* pWorld, Constraints constraints, bool writeIm) {
					set_world(pWorld);
					m_constraints = constraints;
					m_writeIm = writeIm;
					clear_touched_writes();
				}

				//! Binds the iterator to the next query chunk and keeps archetype/mapping state on the iterator.
				//! \param pArchetype Archetype owning the chunk.
				//! \param pCompIndices Query-term to archetype-component index mapping for \a pArchetype.
				//! \param pChunk Chunk exposed by this iterator step.
				//! \param from First row exposed from \a pChunk.
				//! \param to One-past-the-end row exposed from \a pChunk.
				void set_query_chunk(
						const Archetype* pArchetype, const uint8_t* pCompIndices, Chunk* pChunk, uint16_t from, uint16_t to) {
					GAIA_ASSERT(pArchetype != nullptr);
					GAIA_ASSERT(pChunk != nullptr);
					if (m_pArchetype != pArchetype)
						m_pArchetype = pArchetype;
					if (m_pCompIndices != pCompIndices)
						m_pCompIndices = pCompIndices;
					m_pChunk = pChunk;
					m_entitySnapshotValid = false;
					m_from = from;
					m_to = to;
				}

				GAIA_NODISCARD bool write_im() const {
					return m_writeIm;
				}

				GAIA_NODISCARD Constraints constraints() const {
					return m_constraints;
				}

				void clear_touched_writes() {
					m_touchedCompCnt = 0;
					m_touchedTermCnt = 0;
				}

				void set_single_entity_override(Entity entity) {
					m_entitySnapshot[0] = entity;
					m_entitySnapshotValid = true;
				}

				GAIA_NODISCARD bool has_entity_snapshot() const {
					return m_entitySnapshotValid;
				}

				GAIA_NODISCARD const Entity* entity_snapshot() {
					if (!m_entitySnapshotValid) {
						const auto cnt = size();
						GAIA_ASSERT(cnt <= ChunkHeader::MAX_CHUNK_ENTITIES);

						const auto entities = m_pChunk->entity_view();
						GAIA_FOR(cnt) {
							m_entitySnapshot[i] = entities[from() + i];
						}

						m_entitySnapshotValid = true;
					}

					return m_entitySnapshot;
				}

				GAIA_NODISCARD auto touched_comp_indices() const {
					return std::span<const uint8_t>{m_touchedCompIndices, m_touchedCompCnt};
				}

				GAIA_NODISCARD auto touched_terms() const {
					return std::span<const Entity>{m_touchedTerms, m_touchedTermCnt};
				}

				GAIA_NODISCARD auto entity_rows() const {
					if (m_entitySnapshotValid)
						return std::span<const Entity>{m_entitySnapshot, size()};

					return std::span<const Entity>{m_pChunk->entity_view().data() + from(), size()};
				}

				template <typename U>
				GAIA_NODISCARD auto entity_view_set(Entity termId, bool writeIm) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(termId);
#endif
					return EntityTermViewSet<U>::entity(entity_snapshot(), world(), termId, size(), writeIm);
				}

				//! Returns an empty mutable AoS fallback view after access or tracking validation fails.
				template <typename U>
				GAIA_NODISCARD static auto entity_view_set_empty(bool writeIm) {
					return EntityTermViewSet<U>::entity(nullptr, nullptr, EntityBad, 0, writeIm);
				}

				template <typename U>
				GAIA_NODISCARD auto entity_soa_view_set(Entity termId, bool writeIm) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(termId);
#endif
					return SoATermViewSet<U>{nullptr, 0, entity_snapshot(), world(), termId, 0, size(), writeIm};
				}

				//! Returns an empty mutable SoA fallback view after access or tracking validation fails.
				template <typename U>
				GAIA_NODISCARD static auto entity_soa_view_set_empty(bool writeIm) {
					return SoATermViewSet<U>{nullptr, 0, nullptr, nullptr, EntityBad, 0, 0, writeIm};
				}

				void set_group_id(GroupId groupId) {
					m_groupId = groupId;
				}

				GAIA_NODISCARD GroupId group_id() const {
					return m_groupId;
				}

				//! \name Iterator context
				//! \{
				//! Carries the raw context pointer from the query or system currently driving the iterator callback.
				//! \see QueryImpl::ctx(void*)
				//! \see SystemBuilder::ctx(void*)

				//! Sets the user-owned context pointer visible through ctx().
				//! \param pCtx Context pointer supplied by query execution. May be null.
				void ctx(void* pCtx) {
					m_pCtx = pCtx;
				}

				//! Returns the user-owned context pointer supplied by the caller driving this iteration.
				//! \return Context pointer, or null when none was supplied.
				GAIA_NODISCARD void* ctx() const {
					return m_pCtx;
				}
				//! \}

				//! Returns the prepared work item's private buffer, or the World buffer outside prepared jobs.
				//! \return Reusable command buffer. Temporary entity ids belong to this buffer only.
				GAIA_NODISCARD CommandBufferST& cmd_buffer_st() const {
					auto* pWorld = const_cast<World*>(m_pWorld);
					return cmd_buffer_st_get(*pWorld);
				}

				GAIA_NODISCARD CommandBufferMT& cmd_buffer_mt() const {
					auto* pWorld = const_cast<World*>(m_pWorld);
					return cmd_buffer_mt_get(*pWorld);
				}

				GAIA_NODISCARD IterTermDesc resolved_term_desc(IterTermDesc desc) const {
					if (!desc.storageKnown && !desc.isEntity && desc.termId != EntityBad)
						desc.usesSparseStorage = world_component_uses_sparse_storage(*world(), desc.termId);

					return desc;
				}

				GAIA_NODISCARD uint32_t find_term_idx(Entity termId) const {
					if (termId == EntityBad)
						return BadIndex;

					if (m_pTermIdMapping != nullptr) {
						if (m_pQueryAccess != nullptr) {
							const auto terms = m_pQueryAccess->terms_view();
							for (const auto& term: terms) {
								if (term.op != QueryOpKind::Not && m_pTermIdMapping[term.fieldIndex] == termId)
									return term.fieldIndex;
							}
							return BadIndex;
						}

						GAIA_FOR(ChunkHeader::MAX_COMPONENTS) {
							if (m_pTermIdMapping[i] == EntityBad)
								break;
							if (m_pTermIdMapping[i] == termId)
								return i;
						}
						return BadIndex;
					}

					if (m_pQueryAccess != nullptr) {
						const auto terms = m_pQueryAccess->terms_view();
						for (const auto& term: terms) {
							if (term.op != QueryOpKind::Not && query_term_maps_to_current_archetype(term) && term.id == termId)
								return term.fieldIndex;
						}
					}
					return BadIndex;
				}

				GAIA_NODISCARD static Entity resolve_fixed_term_src(const QueryCtx::Data& data, Entity termId) {
					if (termId == EntityBad || (data.flags & QueryCtx::QueryFlags::HasSourceTerms) == 0)
						return EntityBad;

					const auto terms = data.terms_view();
					Entity fixedSrc = EntityBad;
					for (const auto& term: terms) {
						if (term.op == QueryOpKind::Not || term.id != termId)
							continue;
						if (query_term_maps_to_current_archetype(term))
							return EntityBad;
						if (fixedSrc == EntityBad && term.src != EntityBad && term.entTrav == EntityBad && !is_variable(term.src))
							fixedSrc = term.src;
					}
					return fixedSrc;
				}

				GAIA_NODISCARD Entity resolve_fixed_term_src(Entity termId) const {
					if (m_pQueryAccess == nullptr)
						return EntityBad;

					return resolve_fixed_term_src(*m_pQueryAccess, termId);
				}

				struct FixedTermSrc {
					Entity src = EntityBad;
					Entity id = EntityBad;
				};

				GAIA_NODISCARD static FixedTermSrc resolve_fixed_term_src_at(const QueryCtx::Data& data, uint32_t fieldIdx) {
					if ((data.flags & QueryCtx::QueryFlags::HasSourceTerms) == 0)
						return {};

					const auto terms = data.terms_view();
					for (const auto& term: terms) {
						if (term.fieldIndex != fieldIdx)
							continue;
						if (term.op == QueryOpKind::Not || query_term_maps_to_current_archetype(term))
							return {};
						if (term.src != EntityBad && term.entTrav == EntityBad && !is_variable(term.src))
							return {term.src, term.id};
						return {};
					}
					return {};
				}

				GAIA_NODISCARD FixedTermSrc resolve_fixed_term_src_at(uint32_t termIdx) const {
					if (m_pQueryAccess == nullptr)
						return {};

					return resolve_fixed_term_src_at(*m_pQueryAccess, termIdx);
				}

				//! Returns the concrete term id for a fixed-source term, falling back to \a fallbackId for wildcard or variable ids.
				GAIA_NODISCARD static Entity resolve_fixed_term_id(const FixedTermSrc& fixedSrc, Entity fallbackId) {
					if (fixedSrc.id != EntityBad && !is_wildcard(fixedSrc.id) && !is_variable((EntityId)fixedSrc.id.id()) &&
							(!fixedSrc.id.pair() || !is_variable((EntityId)fixedSrc.id.gen())))
						return fixedSrc.id;
					return fallbackId;
				}

				GAIA_NODISCARD IterTermDesc resolved_term_desc(uint32_t termIdx, IterTermDesc desc) const {
					if (m_pTermIdMapping != nullptr) {
						const auto mappedTermId = m_pTermIdMapping[termIdx];
						if (mappedTermId != EntityBad)
							desc.termId = mappedTermId;
					}

					return resolved_term_desc(desc);
				}

				void touch_comp_idx(uint8_t compIdx) {
					GAIA_ASSERT(compIdx != 0xFF);
					GAIA_FOR(m_touchedCompCnt) {
						if (m_touchedCompIndices[i] == compIdx)
							return;
					}

					GAIA_ASSERT(m_touchedCompCnt < ChunkHeader::MAX_COMPONENTS);
					m_touchedCompIndices[m_touchedCompCnt++] = compIdx;
				}

				GAIA_NODISCARD bool touch_term(Entity term) {
					GAIA_ASSERT(term != EntityBad);
					GAIA_FOR(m_touchedTermCnt) {
						if (m_touchedTerms[i] == term)
							return true;
					}

					if (m_touchedTermCnt >= ChunkHeader::MAX_COMPONENTS)
						return false;

					m_touchedTerms[m_touchedTermCnt++] = term;
					return true;
				}

				GAIA_NODISCARD bool touch_term_desc(const IterTermDesc& desc) {
					if (desc.isEntity)
						return true;
					if (desc.usesSparseStorage)
						return touch_term(desc.termId);
					const auto compIdx = m_pChunk->find_comp_idx(desc.termId);
					if (compIdx == BadIndex)
						return touch_term(desc.termId);
					touch_comp_idx((uint8_t)compIdx);
					return true;
				}

				//! Tracks a raw component write through the same storage identity used by direct iterator views.
				//! \param component Runtime component entity or exact relationship pair.
				//! \return True when the component was tracked.
				GAIA_NODISCARD bool touch_raw_component(Entity component) {
					if (!world_component_uses_sparse_storage(*world(), component)) {
						const auto compIdx = core::get_index(m_pChunk->ids_view(), component);
						if (compIdx != BadIndex) {
							touch_comp_idx((uint8_t)compIdx);
							return true;
						}
					}

					return touch_term(component);
				}

				//! Checks direct ownership for every currently iterated entity.
				//! \param component Runtime component entity or exact relationship pair.
				//! \return True when every row exposes mutable payload storage.
				GAIA_NODISCARD bool owns_raw_component(Entity component) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(component);
#endif
					const auto* pEntities = entity_snapshot();
					GAIA_FOR(size()) {
						if (!world_mut_raw(*world(), pEntities[i], component).valid())
							return false;
					}

					return true;
				}

				//! Returns the payload size a raw view exposes for a term.
				//! An inheritable base read through a derived column exposes only the base bytes.
				//! \param termIdx Query term index.
				//! \param compIdx Chunk column supplying the term.
				//! \param columnSize Size of the column's component.
				//! \return Payload size in bytes.
				GAIA_NODISCARD uint32_t raw_term_payload_size(uint32_t termIdx, uint8_t compIdx, uint32_t columnSize) const {
					if GAIA_LIKELY (m_pChunk->base_index() == nullptr || m_pTermIdMapping == nullptr)
						return columnSize;

					const auto termId = m_pTermIdMapping[termIdx];
					if (termId == EntityBad || termId.pair() || termId == m_pChunk->ids_view()[compIdx])
						return columnSize;

					const auto* pItem = comp_cache(*world()).find(termId);
					return pItem != nullptr ? pItem->comp.size() : columnSize;
				}

				GAIA_NODISCARD RawTermViewGet raw_term_view(uint32_t termIdx) const {
#if GAIA_ASSERT_ENABLED
					assert_term_access(termIdx);
#endif
					if (m_pCompIndices == nullptr || m_pChunk == nullptr)
						return {};

					const auto compIdx = m_pCompIndices[termIdx];
					if (compIdx == 0xFF)
						return {};

					const auto recs = m_pChunk->comp_rec_view();
					if (compIdx >= recs.size())
						return {};

					const auto& rec = recs[compIdx];
					if (rec.comp.soa() != 0)
						return {};

					const auto stride = rec.comp.size();
					const auto elemSize = raw_term_payload_size(termIdx, compIdx, stride);
					const auto row = (uint32_t)from();
					const auto* pData = elemSize != 0 ? m_pChunk->comp_ptr(compIdx, row) : nullptr;
					return {pData, elemSize, size(), ComponentRawViewFlag_Valid, stride};
				}

				//! Resolves one directly stored table runtime SoA field.
				//! Exact relationship pairs use the same contiguous chunk storage contract as component terms.
				//! \param termIdx Query term index.
				//! \param fieldIdx SoA field array index.
				//! \param compIdx Receives the chunk component index.
				//! \param pItem Receives the component metadata.
				//! \return True when the term and field support direct iterator access.
				GAIA_NODISCARD bool raw_term_field_info(
						uint32_t termIdx, uint32_t fieldIdx, uint8_t& compIdx, const ComponentCacheItem*& pItem) const {
#if GAIA_ASSERT_ENABLED
					assert_term_access(termIdx);
#endif
					if (m_pCompIndices == nullptr || m_pChunk == nullptr || size() == 0)
						return false;

					compIdx = m_pCompIndices[termIdx];
					if (compIdx == 0xFF)
						return false;

					const auto recs = m_pChunk->comp_rec_view();
					if (compIdx >= recs.size())
						return false;

					const auto& rec = recs[compIdx];
					pItem = rec.pItem;
					return pItem != nullptr && rec.comp.storage_type() == DataStorageType::Table && rec.comp.soa() != 0 &&
								 fieldIdx < rec.comp.soa() && pItem->soaSizes[fieldIdx] != 0;
				}

				//! Builds a read-only raw view over one directly stored runtime SoA field array.
				//! \param termIdx Query term index.
				//! \param fieldIdx SoA field array index.
				//! \return Contiguous field view, or an empty view when the term or field is unsupported.
				GAIA_NODISCARD RawTermViewGet raw_term_field_view(uint32_t termIdx, uint32_t fieldIdx) const {
					uint8_t compIdx;
					const ComponentCacheItem* pItem;
					if (!raw_term_field_info(termIdx, fieldIdx, compIdx, pItem))
						return {};

					const auto recs = m_pChunk->comp_rec_view();
					const auto& rec = recs[compIdx];
					const std::span<const uint8_t> fieldSizes{pItem->soaSizes, rec.comp.soa()};
					const auto* pData = mem::data_view_policy_soa_erased::get(
							m_pChunk->comp_ptr(compIdx), rec.comp.alig(), fieldSizes, fieldIdx, from(), m_pChunk->capacity());
					return {pData, pItem->soaSizes[fieldIdx], size(), ComponentRawViewFlag_Valid, pItem->soaSizes[fieldIdx]};
				}

				//! Builds a mutable raw view over one directly stored runtime SoA field array.
				//! \param termIdx Query term index.
				//! \param fieldIdx SoA field array index.
				//! \param trackWrite True to finish writes after the iterator callback.
				//! \return Contiguous mutable field view, or an empty view when unsupported.
				GAIA_NODISCARD RawTermViewSet raw_term_field_view_mut(uint32_t termIdx, uint32_t fieldIdx, bool trackWrite) {
					uint8_t compIdx;
					const ComponentCacheItem* pItem;
					if (!raw_term_field_info(termIdx, fieldIdx, compIdx, pItem))
						return {};

					if (trackWrite) {
						touch_comp_idx(compIdx);
						if (m_writeIm)
							m_pChunk->update_world_version(compIdx);
					}

					const auto recs = m_pChunk->comp_rec_view();
					const auto& rec = recs[compIdx];
					const std::span<const uint8_t> fieldSizes{pItem->soaSizes, rec.comp.soa()};
					auto* pData = mem::data_view_policy_soa_erased::set(
							m_pChunk->comp_ptr_mut(compIdx), rec.comp.alig(), fieldSizes, fieldIdx, from(), m_pChunk->capacity());
					return {pData, pItem->soaSizes[fieldIdx], size(), ComponentRawViewFlag_Valid, pItem->soaSizes[fieldIdx]};
				}

				GAIA_NODISCARD RawTermViewSet raw_term_view_mut(uint32_t termIdx, bool trackWrite) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(termIdx);
#endif
					if (m_pCompIndices == nullptr || m_pChunk == nullptr)
						return {};

					const auto compIdx = m_pCompIndices[termIdx];
					if (compIdx == 0xFF)
						return {};

					const auto recs = m_pChunk->comp_rec_view();
					if (compIdx >= recs.size())
						return {};

					const auto& rec = recs[compIdx];
					if (rec.comp.soa() != 0)
						return {};

					if (trackWrite) {
						touch_comp_idx(compIdx);
						if (m_writeIm)
							m_pChunk->update_world_version(compIdx);
					}

					const auto stride = rec.comp.size();
					const auto elemSize = raw_term_payload_size(termIdx, compIdx, stride);
					const auto row = (uint32_t)from();
					auto* pData = elemSize != 0 ? m_pChunk->comp_ptr_mut(compIdx, row) : nullptr;
					return {pData, elemSize, size(), ComponentRawViewFlag_Valid, stride};
				}

				//! Builds a mutable entity-resolved raw view.
				//! \param component Runtime component entity or exact relationship pair.
				//! \param trackWrite True to finish writes after the iterator callback.
				//! \return Entity-resolved mutable view, or an empty view when unsupported.
				GAIA_NODISCARD RawTermViewSetEntity raw_term_view_any_mut(Entity component, bool trackWrite) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(component);
#endif
					if (component == EntityBad || m_pChunk == nullptr || size() == 0)
						return {};

					const auto* pEntities = entity_snapshot();
					RawSparseStoreOps sparse{};
					if (world_bind_raw_sparse_store(*world(), component, sparse)) {
						GAIA_FOR(size()) {
							if (!sparse.funcHas(sparse.pStore, pEntities[i]))
								return {};
						}
					} else if (!owns_raw_component(component))
						return {};
					if (trackWrite && !touch_raw_component(component))
						return {};

					return {pEntities, world(), component, size(), sparse};
				}

				//! Returns a read-only raw byte view for a directly chunk-backed AoS component or exact pair query term.
				//! \param termIdx Query term index.
				//! \return Indexable raw view. Rows return invalid payloads when the term is unsupported.
				GAIA_NODISCARD RawTermViewGet view_raw(uint32_t termIdx) const {
					return raw_term_view(termIdx);
				}

				//! Returns a read-only raw view over one contiguous field array of a directly stored runtime SoA term.
				//! Exact relationship pairs are supported when their resolved payload metadata uses table SoA storage.
				//! Field-address resolution scans the preceding runtime field sizes once when the view is created.
				//! Sparse, wildcard, non-self-source, and inherited terms return an empty view.
				//! \param termIdx Query term index.
				//! \param fieldIdx SoA field array index.
				//! \return Contiguous field view for the current iterator range, or an empty view when unsupported.
				GAIA_NODISCARD RawTermViewGet view_raw_field(uint32_t termIdx, uint32_t fieldIdx) const {
					return raw_term_field_view(termIdx, fieldIdx);
				}

				//! Returns a mutable raw view over one contiguous field array of a directly stored runtime SoA term.
				//! Exact relationship pairs are supported when their resolved payload metadata uses table SoA storage.
				//! Writes are finished after the iterator callback through normal touched-write tracking.
				//! Sparse, wildcard, non-self-source, and inherited terms return an empty view.
				//! \param termIdx Query term index.
				//! \param fieldIdx SoA field array index.
				//! \return Contiguous mutable field view for the current iterator range, or an empty view when unsupported.
				GAIA_NODISCARD RawTermViewSet view_raw_field_mut(uint32_t termIdx, uint32_t fieldIdx) {
					return raw_term_field_view_mut(termIdx, fieldIdx, true);
				}

				//! Returns a mutable runtime SoA field view without marking the term modified.
				//! Exact relationship pairs are supported when their resolved payload metadata uses table SoA storage.
				//! Pair with modify_raw(termIdx) when set hooks or `OnSet` observers should run.
				//! Sparse, wildcard, non-self-source, and inherited terms return an empty view.
				//! \param termIdx Query term index.
				//! \param fieldIdx SoA field array index.
				//! \return Contiguous mutable field view for the current iterator range, or an empty view when unsupported.
				GAIA_NODISCARD RawTermViewSet sview_raw_field_mut(uint32_t termIdx, uint32_t fieldIdx) {
					return raw_term_field_view_mut(termIdx, fieldIdx, false);
				}

				//! Returns a mutable raw byte view for a directly chunk-backed AoS component or exact pair query term.
				//! Writes are finished after the iterator callback through normal touched-write tracking.
				//! \param termIdx Query term index.
				//! \return Indexable raw mutable view. Rows return invalid payloads when unsupported.
				GAIA_NODISCARD RawTermViewSet view_raw_mut(uint32_t termIdx) {
					return raw_term_view_mut(termIdx, true);
				}

				//! Returns a mutable raw byte view without marking the term modified.
				//! Pair with modify_raw(termIdx) when set hooks or `OnSet` observers should run.
				//! \param termIdx Query term index.
				//! \return Indexable raw mutable view. Rows return invalid payloads when unsupported.
				GAIA_NODISCARD RawTermViewSet sview_raw_mut(uint32_t termIdx) {
					return raw_term_view_mut(termIdx, false);
				}

				//! Returns a read-only raw byte view resolved separately for each iterated entity.
				//! Use this for sparse or inherited AoS runtime payloads that are not contiguous in the current chunk.
				//! \warning \a component must be present on every iterated entity.
				//! \param component Runtime component entity or exact relationship pair.
				//! \return Entity-resolved raw view. Rows return invalid payloads when unsupported.
				GAIA_NODISCARD RawTermViewGetEntity view_raw_any(Entity component) const {
#if GAIA_ASSERT_ENABLED
					assert_term_access(component);
#endif
					if (component == EntityBad || m_pChunk == nullptr || size() == 0)
						return {};

					const auto* pEntities = m_pChunk->entity_view().data() + from();
					RawSparseStoreOps sparse{};
					if (!world_bind_raw_sparse_store(*world(), component, sparse) &&
							!world_get_raw(*world(), pEntities[0], component).valid())
						return {};

					return {pEntities, world(), component, size(), sparse};
				}

				//! Returns a mutable raw byte view resolved separately for each iterated entity.
				//! Writes are finished after the iterator callback through normal touched-write tracking.
				//! \warning \a component must be directly owned by every iterated entity.
				//! At most ChunkHeader::MAX_COMPONENTS distinct sparse components can be tracked per callback.
				//! \param component Runtime component entity or exact relationship pair.
				//! \return Entity-resolved mutable raw view. Rows return invalid payloads when unsupported.
				GAIA_NODISCARD RawTermViewSetEntity view_raw_any_mut(Entity component) {
					return raw_term_view_any_mut(component, true);
				}

				//! Returns a mutable entity-resolved raw byte view without marking the component modified.
				//! Pair with modify_raw(component) when set hooks or `OnSet` observers should run.
				//! \warning \a component must be directly owned by every iterated entity.
				//! \param component Runtime component entity or exact relationship pair.
				//! \return Entity-resolved mutable raw view. Rows return invalid payloads when unsupported.
				GAIA_NODISCARD RawTermViewSetEntity sview_raw_any_mut(Entity component) {
					return raw_term_view_any_mut(component, false);
				}

				//! Marks a raw iterator term written through sview_raw_mut(termIdx) as modified.
				//! \param termIdx Query term index.
				void modify_raw(uint32_t termIdx) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(termIdx);
#endif
					if (m_pCompIndices == nullptr || m_pChunk == nullptr)
						return;

					const auto compIdx = m_pCompIndices[termIdx];
					if (compIdx == 0xFF || compIdx >= m_pChunk->comp_rec_view().size())
						return;

					const auto recs = m_pChunk->comp_rec_view();
					const auto& rec = recs[compIdx];
					if (rec.comp.soa() != 0) {
						uint8_t fieldCompIdx;
						const ComponentCacheItem* pItem;
						if (!raw_term_field_info(termIdx, 0, fieldCompIdx, pItem))
							return;
					}

					touch_comp_idx(compIdx);
				}

				//! Marks an entity-resolved raw component view as modified.
				//! \warning \a component must be directly owned by every iterated entity.
				//! At most ChunkHeader::MAX_COMPONENTS distinct sparse components can be tracked per callback.
				//! \param component Runtime component entity or exact relationship pair.
				//! \return True when the component was eligible and tracked.
				GAIA_NODISCARD bool modify_raw(Entity component) {
#if GAIA_ASSERT_ENABLED
					assert_term_access(component);
#endif
					if (component == EntityBad || m_pChunk == nullptr || size() == 0 || !owns_raw_component(component))
						return false;

					return touch_raw_component(component);
				}

				//! Returns a read-only entity or component view that can resolve sparse storage or inherited data.
				//! This is the fallback accessor for terms that may come from outside the archetype chunk column,
				//! such as inherited data or sparse storage.
				//! \warning If \a T is a component it is expected it is present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Entity of component view with read-only access
				template <typename T>
				GAIA_NODISCARD auto view_any() const {
					return ChunkIterTypedOps::template view_any<T>(*this);
				}

				//! Returns a read-only entity or component view for a query-term index that can resolve sparse storage,
				//! inherited data, or a fixed source entity (.src(entity)).
				//! Use this when the term may resolve outside the current archetype chunk column.
				//! Traversed sources (.src(x).trav()) are not resolved by view_any accessors, use a typed each callback.
				//! \warning It is expected the term index maps to a valid query term for \a T.
				//! \tparam T Component or Entity
				//! \param termIdx Query term index
				//! \return Entity or component view with read-only access
				template <typename T>
				GAIA_NODISCARD auto view_any(uint32_t termIdx) {
					return ChunkIterTypedOps::template view_any<T>(*this, termIdx);
				}

				//! Returns a read-only entity or component view for the owned chunk-backed fast path.
				//! This assumes the resolved term is stored directly in the current chunk range and therefore
				//! skips world-resolution dispatch.
				//! Use view_any() when the term may resolve to inherited data or sparse storage.
				//! \warning If \a T is a component it is expected it is present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Direct read-only entity or component view
				template <typename T>
				GAIA_NODISCARD auto view() const {
					return ChunkIterTypedOps::template view<T>(*this);
				}

				//! Returns a read-only entity or component view for a query-term owned chunk-backed term.
				//! The caller is responsible for passing a term index that maps to an archetype chunk column.
				//! Use view_any(termIdx) when the term may resolve to inherited data or sparse storage.
				//! \warning Passing a non-mapped or world-resolved term index is invalid.
				//! \tparam T Component or Entity
				//! \param termIdx Query term index
				//! \return Direct read-only entity or component view
				template <typename T>
				GAIA_NODISCARD auto view(uint32_t termIdx) const {
					return ChunkIterTypedOps::template view<T>(*this, termIdx);
				}

				//! Returns a mutable entity or component view that can resolve sparse storage or inherited data.
				//! This is the fallback accessor for inherited data or sparse storage terms
				//! that are not guaranteed to be backed by the current archetype chunk column.
				//! \warning If \a T is a component it is expected it is present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Entity or component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto view_any_mut() {
					return ChunkIterTypedOps::template view_any_mut<T>(*this);
				}

				//! Returns a mutable entity or component view for the owned chunk-backed fast path.
				//! Updates world versioning through the underlying chunk view and skips world-resolution dispatch.
				//! Use view_any_mut() when the term may resolve to inherited data or sparse storage.
				//! \tparam T Component or Entity
				//! \return Direct entity or component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto view_mut() {
					return ChunkIterTypedOps::template view_mut<T>(*this);
				}

				//! Returns a mutable entity or component view for a query-term owned chunk-backed term.
				//! Updates world versioning for the selected chunk column before handing out mutable access.
				//! Use view_any_mut(termIdx) when the term may resolve to inherited data or sparse storage.
				//! \warning Passing a non-mapped or world-resolved term index is invalid.
				//! \tparam T Component or Entity
				//! \param termIdx Query term index
				//! \return Direct entity or component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto view_mut(uint32_t termIdx) {
					return ChunkIterTypedOps::template view_mut<T>(*this, termIdx);
				}

				//! Returns a mutable entity or component view for a query-term index that can resolve sparse storage,
				//! inherited data, or a fixed source entity (.src(entity)).
				//! Use this when the term may resolve outside the current archetype chunk column.
				//! Traversed sources (.src(x).trav()) are not resolved by view_any accessors, use a typed each callback.
				//! Updates world versioning for chunk-backed terms before handing out mutable access.
				//! \warning It is expected the term index maps to a valid query term for \a T.
				//! \tparam T Component or Entity
				//! \param termIdx Query term index
				//! \return Entity or component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto view_any_mut(uint32_t termIdx) {
					return ChunkIterTypedOps::template view_any_mut<T>(*this, termIdx);
				}

				//! Returns a mutable component view that can resolve sparse storage or inherited data.
				//! This is the fallback accessor for inherited data or sparse storage terms
				//! that are not guaranteed to be backed by the current archetype chunk column.
				//! Doesn't update the world version when the access is acquired.
				//! \warning It is expected the component \a T is present. Undefined behavior otherwise.
				//! \tparam T Component
				//! \return Component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto sview_any_mut() {
					return ChunkIterTypedOps::template sview_any_mut<T>(*this);
				}

				//! Returns a mutable component view for the owned chunk-backed fast path.
				//! Doesn't update the world version when the access is acquired and skips world-resolution dispatch.
				//! Use sview_any_mut() when the term may resolve to inherited data or sparse storage.
				//! \tparam T Component
				//! \return Direct component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto sview_mut() {
					return ChunkIterTypedOps::template sview_mut<T>(*this);
				}

				//! Returns a mutable component view for a query-term owned chunk-backed term.
				//! Doesn't update the world version when the access is acquired.
				//! Use sview_any_mut(termIdx) when the term may resolve to inherited data or sparse storage.
				//! \warning Passing a non-mapped or world-resolved term index is invalid.
				//! \tparam T Component
				//! \param termIdx Query term index
				//! \return Direct component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto sview_mut(uint32_t termIdx) {
					return ChunkIterTypedOps::template sview_mut<T>(*this, termIdx);
				}

				//! Returns a mutable component view for a query-term index that can resolve sparse storage,
				//! inherited data, or a fixed source entity (.src(entity)).
				//! Use this when the term may resolve outside the current archetype chunk column.
				//! Traversed sources (.src(x).trav()) are not resolved by view_any accessors, use a typed each callback.
				//! Doesn't update the world version when the access is acquired.
				//! \warning It is expected the term index maps to a valid query term for \a T.
				//! \tparam T Component
				//! \param termIdx Query term index
				//! \return Component view with read-write access
				template <typename T>
				GAIA_NODISCARD auto sview_any_mut(uint32_t termIdx) {
					return ChunkIterTypedOps::template sview_any_mut<T>(*this, termIdx);
				}

				//! Marks the component \a T as modified. Best used with sview to manually trigger
				//! an update at user's whim.
				//! If \a TriggerHooks is true, also triggers the component's set hooks.
				template <typename T, bool TriggerHooks>
				void modify() {
#if GAIA_ASSERT_ENABLED
					assert_term_access(ChunkIterTypedOps::template term_desc<T>(*this).termId);
#endif
					m_pChunk->template modify<T, TriggerHooks>();
				}

				//! Returns either a mutable or immutable entity/component view for the owned chunk-backed fast path.
				//! Value and const types are treated as immutable. Mutable references select the mutable path.
				//! Use view_auto_any() when the term may resolve to inherited data or sparse storage.
				//! \warning If \a T is a component it is expected to be present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Direct entity or component view
				template <typename T>
				GAIA_NODISCARD auto view_auto() {
					using UOriginal = typename actual_type_t<T>::TypeOriginal;
					if constexpr (core::is_mut_v<UOriginal>)
						return view_mut<T>();
					else
						return view<T>();
				}

				//! Returns either a mutable or immutable entity/component view that can resolve sparse storage or inherited
				//! data. Value and const types are considered immutable. Anything else is mutable. Use this when the term may
				//! resolve to inherited data or sparse storage.
				//! \warning If \a T is a component it is expected to be present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Entity or component view
				template <typename T>
				GAIA_NODISCARD auto view_auto_any() {
					using UOriginal = typename actual_type_t<T>::TypeOriginal;
					if constexpr (core::is_mut_v<UOriginal>)
						return view_any_mut<T>();
					else
						return view_any<T>();
				}

				//! Returns either a mutable or immutable entity/component view that can resolve sparse storage or inherited
				//! data. Value and const types are considered immutable. Anything else is mutable. Use this when the term may
				//! resolve to inherited data or sparse storage. Doesn't update the world version when read-write access is
				//! acquired.
				//! \warning If \a T is a component it is expected to be present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Entity or component view
				template <typename T>
				GAIA_NODISCARD auto sview_auto_any() {
					using UOriginal = typename actual_type_t<T>::TypeOriginal;
					if constexpr (core::is_mut_v<UOriginal>)
						return sview_any_mut<T>();
					else
						return view_any<T>();
				}

				//! Returns either a mutable or immutable entity/component view for the owned chunk-backed fast path.
				//! Value and const types are treated as immutable. Mutable references select the mutable path.
				//! Doesn't update the world version when read-write access is acquired.
				//! Use sview_auto_any() when the term may resolve to inherited data or sparse storage.
				//! \warning If \a T is a component it is expected to be present. Undefined behavior otherwise.
				//! \tparam T Component or Entity
				//! \return Direct entity or component view
				template <typename T>
				GAIA_NODISCARD auto sview_auto() {
					using UOriginal = typename actual_type_t<T>::TypeOriginal;
					if constexpr (core::is_mut_v<UOriginal>)
						return sview_mut<T>();
					else
						return view<T>();
				}

				//! Checks if the entity at the current iterator index is enabled.
				//! \return True it the entity is enabled. False otherwise.
				GAIA_NODISCARD bool enabled(uint32_t index) const {
					const auto row = (uint16_t)(from() + index);
					return m_pChunk->enabled(row);
				}

				//! Checks if entity \a entity is present in the chunk.
				//! \param entity Entity
				//! \return True if the component is present. False otherwise.
				GAIA_NODISCARD bool has(Entity entity) const {
					return m_pChunk->has(entity);
				}

				//! Checks if relationship pair \a pair is present in the chunk.
				//! \param pair Relationship pair
				//! \return True if the component is present. False otherwise.
				GAIA_NODISCARD bool has(Pair pair) const {
					return m_pChunk->has((Entity)pair);
				}

				//! Checks if component \a T is present in the chunk.
				//! \tparam T Component
				//! \return True if the component is present. False otherwise.
				template <typename T>
				GAIA_NODISCARD bool has() const {
					return m_pChunk->template has<T>();
				}

				GAIA_NODISCARD static uint16_t start_index(Chunk* pChunk, Constraints constraints) noexcept {
					if (constraints == Constraints::EnabledOnly)
						return pChunk->size_disabled();
					return 0;
				}

				GAIA_NODISCARD static uint16_t end_index(Chunk* pChunk, Constraints constraints) noexcept {
					if (constraints == Constraints::DisabledOnly)
						return pChunk->size_disabled();
					return pChunk->size();
				}

				GAIA_NODISCARD static uint16_t size(Chunk* pChunk, Constraints constraints) noexcept {
					if (constraints == Constraints::EnabledOnly)
						return pChunk->size_enabled();
					if (constraints == Constraints::DisabledOnly)
						return pChunk->size_disabled();
					return pChunk->size();
				}

				//! Returns the number of entities accessible via the iterator
				GAIA_NODISCARD uint16_t size() const noexcept {
					return (uint16_t)(to() - from());
				}

				//! Returns the first row covered by the iterator in the current chunk.
				GAIA_NODISCARD uint16_t row_begin() const noexcept {
					return from();
				}

				//! Returns one-past-the-end row covered by the iterator in the current chunk.
				GAIA_NODISCARD uint16_t row_end() const noexcept {
					return to();
				}

				//! Returns the absolute index that should be used to access an item in the chunk.
				//! AoS indices map directly, SoA indices need some adjustments because the view is
				//! always considered {0..ChunkCapacity} instead of {FirstEnabled..ChunkSize}.
				template <typename T>
				uint32_t acc_index(uint32_t idx) const noexcept {
					using U = typename actual_type_t<T>::Type;
					if constexpr (mem::is_soa_layout_v<U>)
						return idx + from();
					else
						return idx;
				}

			protected:
				//! Returns the starting index of the iterator
				GAIA_NODISCARD uint16_t from() const noexcept {
					return m_from;
				}

				//! Returns the ending index of the iterator (one past the last valid index)
				GAIA_NODISCARD uint16_t to() const noexcept {
					return m_to;
				}
			};
		} // namespace detail
		//! \endcond

		//! Iterator for iterating entity subsets selected by Constraints.
		//! Disabled entities always precede enabled ones in AcceptAll mode.
		class GAIA_API Iter: public detail::ChunkIterImpl {
		public:
			//! Enablement constraint applied by this iterator type.
			static constexpr Constraints ConstraintMode = Constraints::EnabledOnly;

			using detail::ChunkIterImpl::size;

			Iter() {
				set_constraints(ConstraintMode);
			}

#if GAIA_OBSERVERS_ENABLED
			//! Sets the observer event reported by this iterator.
			//! Query and system iterators leave the value as ObserverEvent::None.
			//! \param value Logical event to expose to the callback.
			void event(ObserverEvent value) noexcept {
				m_observerEvent = value;
			}

			//! Returns the logical observer event for the current callback.
			//! Monitoring callbacks receive OnAdd when an entity starts matching the complete query
			//! and OnDel when an entity stops matching it. Ordinary query and system iterators
			//! return ObserverEvent::None.
			//! \return Event associated with the current observer callback.
			GAIA_NODISCARD ObserverEvent event() const noexcept {
				return m_observerEvent;
			}
#endif

			//! Returns the first enabled row in a chunk.
			//! \param pChunk Chunk whose enabled range is inspected.
			//! \return Index of the first enabled row.
			GAIA_NODISCARD static uint16_t start_index(Chunk* pChunk) noexcept {
				return detail::ChunkIterImpl::start_index(pChunk, ConstraintMode);
			}

			//! Returns the end of the enabled row range in a chunk.
			//! \param pChunk Chunk whose enabled range is inspected.
			//! \return One-past-the-last enabled row index.
			GAIA_NODISCARD static uint16_t end_index(Chunk* pChunk) noexcept {
				return detail::ChunkIterImpl::end_index(pChunk, ConstraintMode);
			}

			//! Returns the number of enabled rows in a chunk.
			//! \param pChunk Chunk whose enabled range is inspected.
			//! \return Number of enabled rows.
			GAIA_NODISCARD static uint16_t size(Chunk* pChunk) noexcept {
				return detail::ChunkIterImpl::size(pChunk, ConstraintMode);
			}

			//! Returns the number of enabled entities accessible via the iterator.
			//! \return Number of enabled entities in the current chunk.
			GAIA_NODISCARD uint16_t size_enabled() const noexcept {
				return m_pChunk->size_enabled();
			}

			//! Returns the number of disabled entities accessible via the iterator.
			//! Can be read also as "the index of the first enabled entity".
			//! \return Number of disabled entities in the current chunk.
			GAIA_NODISCARD uint16_t size_disabled() const noexcept {
				return m_pChunk->size_disabled();
			}
		};

		//! Iterator used when copying entities.
		class GAIA_API CopyIter final {
		protected:
			//! Bit view used to track component columns selected for copying.
			using CompIndicesBitView = core::bit_view<ChunkHeader::MAX_COMPONENTS_BITS>;

			//! World pointer
			const World* m_pWorld = nullptr;
			//! Currently iterated archetype
			const Archetype* m_pArchetype = nullptr;
			//! Chunk currently associated with the iterator
			Chunk* m_pChunk = nullptr;
			//! Row of the first entity we iterate from
			uint16_t m_from;
			//! The number of entities accessible via the iterator
			uint16_t m_cnt;

		public:
			CopyIter() = default;
			~CopyIter() = default;
			CopyIter(CopyIter&&) noexcept = default;
			CopyIter& operator=(CopyIter&&) noexcept = default;

			CopyIter& operator=(const CopyIter&) = delete;

			//! Sets the iterator's range.
			//! \param from Row of the first entity we want to iterate from
			//! \param cnt Number of entities we are going to iterate
			void set_range(uint16_t from, uint16_t cnt) {
				GAIA_ASSERT(from < m_pChunk->size());
				GAIA_ASSERT(from + cnt <= m_pChunk->size());
				m_from = from;
				m_cnt = cnt;
			}

			//! Associates the iterator with its owning world.
			//! \param pWorld Non-null world used for component access and command buffers.
			void set_world(const World* pWorld) {
				GAIA_ASSERT(pWorld != nullptr);
				m_pWorld = pWorld;
			}

			//! Returns mutable access to the associated world.
			//! \return Associated world.
			GAIA_NODISCARD World* world() {
				GAIA_ASSERT(m_pWorld != nullptr);
				return const_cast<World*>(m_pWorld);
			}

			//! Returns read-only access to the associated world.
			//! \return Associated world.
			GAIA_NODISCARD const World* world() const {
				GAIA_ASSERT(m_pWorld != nullptr);
				return m_pWorld;
			}

			//! Associates the iterator with the source archetype.
			//! \param pArchetype Non-null archetype being copied.
			void set_archetype(const Archetype* pArchetype) {
				GAIA_ASSERT(pArchetype != nullptr);
				m_pArchetype = pArchetype;
			}

			// GAIA_NODISCARD Archetype* archetype() {
			// 	GAIA_ASSERT(m_pArchetype != nullptr);
			// 	return m_pArchetype;
			// }

			//! Returns the associated source archetype.
			//! \return Source archetype.
			GAIA_NODISCARD const Archetype* archetype() const {
				GAIA_ASSERT(m_pArchetype != nullptr);
				return m_pArchetype;
			}

			//! Associates the iterator with a source chunk.
			//! \param pChunk Non-null chunk containing the copied rows.
			void set_chunk(Chunk* pChunk) {
				GAIA_ASSERT(pChunk != nullptr);
				m_pChunk = pChunk;
			}

			//! Returns the associated source chunk.
			//! \return Source chunk.
			GAIA_NODISCARD const Chunk* chunk() const {
				GAIA_ASSERT(m_pChunk != nullptr);
				return m_pChunk;
			}

			//! Returns a private recording buffer inside prepared query jobs.
			//! Allocated on first use and reused. Completion replays commands in job/range order.
			//! Outside prepared jobs this returns the World single-threaded buffer.
			//! \return World-owned buffer. Temporary ids must not cross buffer boundaries.
			GAIA_NODISCARD CommandBufferST& cmd_buffer_st() const {
				auto* pWorld = const_cast<World*>(m_pWorld);
				return cmd_buffer_st_get(*pWorld);
			}

			//! Returns the world's multi-threaded command buffer.
			//! \return Multi-threaded command buffer associated with the world.
			GAIA_NODISCARD CommandBufferMT& cmd_buffer_mt() const {
				auto* pWorld = const_cast<World*>(m_pWorld);
				return cmd_buffer_mt_get(*pWorld);
			}

			//! Returns a read-only entity or component view.
			//! \warning If \a T is a component it is expected it is present. Undefined behavior otherwise.
			//! \tparam T Component or Entity
			//! \return Entity of component view with read-only access
			template <typename T>
			GAIA_NODISCARD auto view() const {
				return m_pChunk->template view<T>(from(), to());
			}

			//! Returns a mutable entity or component view.
			//! \warning If \a T is a component it is expected it is present. Undefined behavior otherwise.
			//! \tparam T Component or Entity
			//! \return Entity or component view with read-write access
			template <typename T>
			GAIA_NODISCARD auto view_mut() {
				return m_pChunk->template view_mut<T>(from(), to());
			}

			//! Returns a mutable component view.
			//! Doesn't update the world version when the access is acquired.
			//! \warning It is expected the component \a T is present. Undefined behavior otherwise.
			//! \tparam T Component
			//! \return Component view with read-write access
			template <typename T>
			GAIA_NODISCARD auto sview_mut() {
				return m_pChunk->template sview_mut<T>(from(), to());
			}

			//! Marks the component \a T as modified. Best used with sview to manually trigger
			//! an update at user's whim.
			//! If \a TriggerHooks is true, also triggers the component's set hooks.
			template <typename T, bool TriggerHooks>
			void modify() {
				m_pChunk->template modify<T, TriggerHooks>();
			}

			//! Returns either a mutable or immutable entity/component view based on the requested type.
			//! Value and const types are considered immutable. Anything else is mutable.
			//! \warning If \a T is a component it is expected to be present. Undefined behavior otherwise.
			//! \tparam T Component or Entity
			//! \return Entity or component view
			template <typename T>
			GAIA_NODISCARD auto view_auto() {
				return m_pChunk->template view_auto<T>(from(), to());
			}

			//! Returns either a mutable or immutable entity/component view based on the requested type.
			//! Value and const types are considered immutable. Anything else is mutable.
			//! Doesn't update the world version when read-write access is acquired.
			//! \warning If \a T is a component it is expected to be present. Undefined behavior otherwise.
			//! \tparam T Component or Entity
			//! \return Entity or component view
			template <typename T>
			GAIA_NODISCARD auto sview_auto() {
				return m_pChunk->template sview_auto<T>(from(), to());
			}

			//! Checks if the entity at the current iterator index is enabled.
			//! \param index Iterator-relative entity index.
			//! \return True it the entity is enabled. False otherwise.
			GAIA_NODISCARD bool enabled(uint32_t index) const {
				const auto row = (uint16_t)(from() + index);
				return m_pChunk->enabled(row);
			}

			//! Checks if entity \a entity is present in the chunk.
			//! \param entity Entity
			//! \return True if the component is present. False otherwise.
			GAIA_NODISCARD bool has(Entity entity) const {
				return m_pChunk->has(entity);
			}

			//! Checks if relationship pair \a pair is present in the chunk.
			//! \param pair Relationship pair
			//! \return True if the component is present. False otherwise.
			GAIA_NODISCARD bool has(Pair pair) const {
				return m_pChunk->has((Entity)pair);
			}

			//! Checks if component \a T is present in the chunk.
			//! \tparam T Component
			//! \return True if the component is present. False otherwise.
			template <typename T>
			GAIA_NODISCARD bool has() const {
				return m_pChunk->template has<T>();
			}

			//! Returns the number of entities accessible via the iterator.
			//! \return Number of rows in the configured copy range.
			GAIA_NODISCARD uint16_t size() const noexcept {
				return m_cnt;
			}

		private:
			//! Returns the starting index of the iterator
			GAIA_NODISCARD uint16_t from() const noexcept {
				return m_from;
			}

			//! Returns the ending index of the iterator (one past the last valid index)
			GAIA_NODISCARD uint16_t to() const noexcept {
				return m_from + m_cnt;
			}
		};
	} // namespace ecs
} // namespace gaia

#include "gaia/ecs/chunk_iterator_typed.inl"
