#pragma once
#include "gaia/config/config.h"

#include <cinttypes>

#include "gaia/mem/raw_data_holder.h"

namespace gaia {
	namespace mem {
		//! \cond INTERNAL
		namespace detail {
			//! Every payload is immediately preceded by the stack state to recover on pop.
			struct alignas(void*) AllocationInfo {
				uint32_t prevTop;
				uint32_t cnt;
			};

			//! Only over-aligned or non-trivial objects need a saved cursor or destructor.
			struct StackRecord {
				void (*destroy)(void*, uint32_t);
				uint32_t prev;
				uint32_t pos;
			};
		} // namespace detail
		//! \endcond

		// MSVC might warn about applying additional padding to an instance of StackAllocator.
		// This is perfectly fine, but might make builds with warning-as-error turned on to fail.
		GAIA_MSVC_WARNING_PUSH()
		GAIA_MSVC_WARNING_DISABLE(4324)

		//! Stack allocator capable of instantiating any default-constructible object on stack.
		//! A header precedes each payload. Over-aligned and non-trivial types also need a StackRecord.
		//! Only records form a linked list, so reset skips ordinary trivial allocations.
		//! \tparam CapacityInBytes Size of the inline allocation buffer in bytes.
		template <uint32_t CapacityInBytes = 1024>
		class StackAllocator {
			using alloc_info = detail::AllocationInfo;
			using record = detail::StackRecord;
			static_assert(alignof(record) <= alignof(alloc_info));

			//! Internal stack buffer aligned to 16B boundary
			detail::raw_data_holder<CapacityInBytes, 16> m_buffer;
			//! Next aligned header position. Rounding the final byte can exceed UINT32_MAX.
			uint64_t m_pos = 0;
			//! Byte offset of the most recent payload with a record, or zero.
			uint32_t m_lastRecord = 0;
#if GAIA_ASSERT_ENABLED
			//! Offset of the latest payload, including trivial objects.
			uint32_t m_top = 0;
#endif

			//! Restore the preceding record and return the cursor before padding and metadata.
			uint32_t release_record(uint8_t* ptr, const alloc_info* info) {
				auto* rec = (const record*)(const void*)(ptr - sizeof(alloc_info) - sizeof(record));
				if (rec->destroy != nullptr)
					rec->destroy(ptr, info->cnt);
				m_lastRecord = rec->prev;
				return rec->pos;
			}

		public:
			StackAllocator() = default;

			~StackAllocator() {
				reset();
			}

			StackAllocator(const StackAllocator&) = delete;
			StackAllocator(StackAllocator&&) = delete;
			StackAllocator& operator=(const StackAllocator&) = delete;
			StackAllocator& operator=(StackAllocator&&) = delete;

			//! Allocates objects inside the buffer.
			//! No default initialization is done so the object is returned in a non-initialized
			//! state unless a custom constructor is provided.
			//! \tparam T Object type.
			//! \param cnt Number of objects to allocate.
			//! \return Pointer to the first allocated object, or null for zero count or insufficient space.
			template <typename T>
			GAIA_NODISCARD T* alloc(uint32_t cnt) {
				if constexpr (sizeof(T) > CapacityInBytes) {
					(void)cnt;
					return nullptr;
				} else {
					constexpr bool trivial = std::is_trivially_destructible_v<T>;
					constexpr bool needsRecord = !trivial || alignof(T) > alignof(alloc_info);
					constexpr auto overhead = sizeof(alloc_info) + (needsRecord ? sizeof(record) : 0U);
					constexpr auto alignment = alignof(T) > alignof(alloc_info) ? alignof(T) : alignof(alloc_info);
					const auto addrBuff = (uintptr_t)((uint8_t*)m_buffer);
					uint64_t start = m_pos + overhead;
					if constexpr (alignment > alignof(alloc_info))
						start += padding<alignment>((uintptr_t)(addrBuff + start));
					const uint64_t end = start + (uint64_t)sizeof(T) * cnt;
					if GAIA_UNLIKELY (cnt == 0 || end > CapacityInBytes)
						return nullptr;
					const auto aligned = addrBuff + (uintptr_t)start;
					auto* pData = (T*)aligned;
					auto* info = ::new ((void*)(aligned - sizeof(alloc_info))) alloc_info;
					info->cnt = cnt;
#if GAIA_ASSERT_ENABLED
					info->prevTop = m_top;
					m_top = (uint32_t)start;
#endif
					if constexpr (needsRecord) {
						[[maybe_unused]] auto* rec =
								::new ((void*)(aligned - overhead)) record{nullptr, m_lastRecord, (uint32_t)m_pos};
						if constexpr (!trivial)
							rec->destroy = [](void* ptr, uint32_t n) {
								core::call_dtor_n((T*)ptr, n);
							};
						m_lastRecord = (uint32_t)start;
					}

					core::call_ctor_raw_n(pData, cnt);
					constexpr auto mask = (uint64_t)alignof(alloc_info) - 1;
					m_pos = (end + mask) & ~mask;
					return pData;
				}
			}

			//! Frees the last allocated object from the stack.
			//! \param pData Pointer to the last allocated object on the stack
			//! \param cnt Number of objects that were allocated on the given memory address
			void free([[maybe_unused]] void* pData, [[maybe_unused]] uint32_t cnt) {
				auto* ptr = (uint8_t*)pData;
				auto* base = (uint8_t*)m_buffer;
				GAIA_ASSERT(ptr != nullptr && m_pos != 0 && ptr == base + m_top);
				const auto* info = (const alloc_info*)(const void*)(ptr - sizeof(alloc_info));
				GAIA_ASSERT(cnt == info->cnt);
				if (ptr == base + m_lastRecord)
					m_pos = release_record(ptr, info);
				else
					m_pos = (uintptr_t)ptr - (uintptr_t)base - sizeof(alloc_info);
#if GAIA_ASSERT_ENABLED
				m_top = info->prevTop;
#endif
			}

			//! Destroys outstanding objects in reverse order and rewinds the allocation cursor.
			void reset() {
				while (m_lastRecord != 0) {
					auto* ptr = (uint8_t*)m_buffer + m_lastRecord;
					release_record(ptr, (const alloc_info*)(const void*)(ptr - sizeof(alloc_info)));
				}
				m_pos = 0;
#if GAIA_ASSERT_ENABLED
				m_top = 0;
#endif
			}

			//! Returns the fixed buffer capacity.
			//! \return Capacity in bytes.
			GAIA_NODISCARD constexpr uint32_t capacity() const noexcept {
				return CapacityInBytes;
			}
		};

		GAIA_MSVC_WARNING_POP()
	} // namespace mem
} // namespace gaia
