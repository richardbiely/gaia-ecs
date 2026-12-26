#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <cstring>
#include <type_traits>

#include "gaia/core/utility.h"
#include "gaia/mem/data_layout_policy.h"

namespace gaia {
	namespace mem {
		//! Reports whether a type supports a copy operation used by Gaia-ECS storage.
		//! \tparam T Type to inspect.
		//! \return True when the type is copyable or copy-constructible.
		template <typename T>
		constexpr bool is_copyable() {
			return std::is_trivially_copyable_v<T> || std::is_trivially_assignable_v<T, T> || //
						 std::is_copy_assignable_v<T> || std::is_copy_constructible_v<T>;
		}

		//! Reports whether a type supports a move operation used by Gaia-ECS storage.
		//! \tparam T Type to inspect.
		//! \return True when the type is movable or move-constructible.
		template <typename T>
		constexpr bool is_movable() {
			return std::is_trivially_move_assignable_v<T> || std::is_trivially_move_constructible_v<T> || //
						 std::is_move_assignable_v<T> || std::is_move_constructible_v<T>;
		}

		//! \cond INTERNAL
		namespace detail {
			template <typename T>
			void copy_ctor_element_aos(T* GAIA_RESTRICT dst, const T* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				if constexpr (std::is_trivially_copyable_v<T>) {
					memcpy(dst + idxDst, src + idxSrc, sizeof(T));
				} else if constexpr (std::is_copy_constructible_v<T>) {
					core::call_ctor(dst + idxDst, src[idxSrc]);
				} else {
					static_assert(std::is_default_constructible_v<T> && std::is_copy_assignable_v<T>);
					core::call_ctor(dst + idxDst);
					dst[idxDst] = src[idxSrc];
				}

				GAIA_MSVC_WARNING_POP()
			}

			template <typename T>
			void copy_element_aos(T* dst, const T* src, uint32_t idxDst, uint32_t idxSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				if constexpr (std::is_trivially_copyable_v<T>) {
					memcpy(dst + idxDst, src + idxSrc, sizeof(T));
				} else if constexpr (std::is_copy_assignable_v<T>) {
					dst[idxDst] = src[idxSrc];
				} else {
					static_assert(std::is_copy_constructible_v<T>);
					core::call_dtor(dst + idxDst);
					core::call_ctor(dst + idxDst, src[idxSrc]);
				}

				GAIA_MSVC_WARNING_POP()
			}

			template <typename T>
			void copy_elements_aos(T* GAIA_RESTRICT dst, const T* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				GAIA_ASSERT(idxSrc < idxDst);

				const auto cnt = idxDst - idxSrc;

				if constexpr (std::is_trivially_copyable_v<T>) {
					memcpy(dst + idxSrc, src + idxSrc, sizeof(T) * cnt);
				} else if constexpr (std::is_copy_assignable_v<T>) {
					const T* s = src + idxSrc;
					T* d = dst + idxSrc;
					GAIA_FOR(cnt) d[i] = s[i];
				} else {
					static_assert(std::is_copy_constructible_v<T>);
					const T* s = src + idxSrc;
					T* d = dst + idxSrc;
					GAIA_FOR(cnt) copy_element_aos(d, s, i, i);
				}

				GAIA_MSVC_WARNING_POP()
			}

			template <typename T>
			void copy_element_soa(
					uint8_t* dst, const uint8_t* src, uint32_t idxDst, uint32_t idxSrc,
					uint32_t sizeDst, uint32_t sizeSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				static_assert(mem::is_soa_layout_v<T>);

				(data_view_policy_soa_set<T::gaia_Data_Layout, T>({std::span{dst, sizeDst}}))[idxDst] =
						(data_view_policy_soa_get<T::gaia_Data_Layout, T>({std::span{(const uint8_t*)src, sizeSrc}}))[idxSrc];

				GAIA_MSVC_WARNING_POP()
			}

			struct SoaCopyRange {
				uint8_t* dst;
				const uint8_t* src;
				uint32_t idxSrc;
				uint32_t cnt;
				uint32_t sizeDst;
				uint32_t sizeSrc;
			};

			struct SoaShiftRange {
				uint8_t* dst;
				uint32_t idxSrc;
				uint32_t cnt;
				uint32_t n;
				uint32_t size;
			};

			//! Element count above which SoA range copies and shifts dispatch to per-field memcpy/memmove.
			//! Keeping small ranges (cnt <= 32) on the element-wise inline loop avoids per-field libc call
			//! overhead that regresses short moves, while outlining the bulk helpers keeps the small-range
			//! fast path compact.
			static constexpr uint32_t SoaBulkThreshold = 32;

			template <typename Policy, size_t... Ids>
			GAIA_NOINLINE void copy_elements_soa_bulk(SoaCopyRange range, std::index_sequence<Ids...> /*no_name*/) {
				[[maybe_unused]] auto dstAddr = mem::align<Policy::Alignment>((uintptr_t)range.dst);
				[[maybe_unused]] auto srcAddr = mem::align<Policy::Alignment>((uintptr_t)range.src);
				((
						 memcpy(
								 (uint8_t*)dstAddr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.idxSrc),
								 (const uint8_t*)srcAddr +
										 (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.idxSrc),
								 sizeof(typename Policy::template value_type<Ids>) * (size_t)range.cnt),
						 dstAddr = mem::align<Policy::Alignment>(
								 dstAddr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.sizeDst)),
						 srcAddr = mem::align<Policy::Alignment>(
								 srcAddr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.sizeSrc))),
				 ...);
			}

			template <typename Policy, size_t... Ids>
			GAIA_NOINLINE void shift_elements_left_soa_bulk(SoaShiftRange range, std::index_sequence<Ids...> /*no_name*/) {
				[[maybe_unused]] auto addr = mem::align<Policy::Alignment>((uintptr_t)range.dst);
				((
						 memmove(
								 (uint8_t*)addr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.idxSrc),
								 (const uint8_t*)addr +
										 (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)(range.idxSrc + range.n)),
								 sizeof(typename Policy::template value_type<Ids>) * (size_t)range.cnt),
						 addr = mem::align<Policy::Alignment>(
								 addr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.size))),
				 ...);
			}

			template <typename Policy, size_t... Ids>
			GAIA_NOINLINE void shift_elements_right_soa_bulk(SoaShiftRange range, std::index_sequence<Ids...> /*no_name*/) {
				[[maybe_unused]] auto addr = mem::align<Policy::Alignment>((uintptr_t)range.dst);
				((
						 memmove(
								 (uint8_t*)addr +
										 (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)(range.idxSrc + range.n)),
								 (const uint8_t*)addr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.idxSrc),
								 sizeof(typename Policy::template value_type<Ids>) * (size_t)range.cnt),
						 addr = mem::align<Policy::Alignment>(
								 addr + (sizeof(typename Policy::template value_type<Ids>) * (uintptr_t)range.size))),
				 ...);
			}

			template <typename T>
			void copy_elements_soa(
					uint8_t* GAIA_RESTRICT dst, const uint8_t* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc,
					uint32_t sizeDst, uint32_t sizeSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				static_assert(mem::is_soa_layout_v<T>);

				GAIA_ASSERT(idxSrc < idxDst);

				const auto cnt = idxDst - idxSrc;
				if (cnt > SoaBulkThreshold) {
					using Policy = data_view_policy_soa<T::gaia_Data_Layout, T>;
					SoaCopyRange range{};
					range.dst = dst;
					range.src = src;
					range.idxSrc = idxSrc;
					range.cnt = cnt;
					range.sizeDst = sizeDst;
					range.sizeSrc = sizeSrc;
					copy_elements_soa_bulk<Policy>(range, std::make_index_sequence<Policy::TTupleItems>{});
				} else {
					GAIA_FOR2(idxSrc, idxDst) {
						(data_view_policy_soa_set<T::gaia_Data_Layout, T>({std::span{dst, sizeDst}}))[i] =
								(data_view_policy_soa_get<T::gaia_Data_Layout, T>({std::span{(const uint8_t*)src, sizeSrc}}))[i];
					}
				}

				GAIA_MSVC_WARNING_POP()
			}

			template <typename T>
			void move_ctor_element_aos(T* GAIA_RESTRICT dst, T* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				if constexpr (std::is_trivially_move_constructible_v<T> && std::is_trivially_destructible_v<T>) {
					memcpy(dst + idxDst, src + idxSrc, sizeof(T));
				} else if constexpr (std::is_move_constructible_v<T>) {
					core::call_ctor(dst + idxDst, GAIA_MOV(src[idxSrc]));
				} else {
					static_assert(std::is_default_constructible_v<T> && std::is_move_assignable_v<T>);
					core::call_ctor(dst + idxDst);
					dst[idxDst] = GAIA_MOV(src[idxSrc]);
				}

				GAIA_MSVC_WARNING_POP()
			}

			template <typename T>
			void move_element_aos(T* dst, T* src, uint32_t idxDst, uint32_t idxSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				if constexpr (std::is_trivially_move_assignable_v<T>) {
					memcpy(dst + idxDst, src + idxSrc, sizeof(T));
				} else if constexpr (std::is_move_assignable_v<T>) {
					dst[idxDst] = GAIA_MOV(src[idxSrc]);
				} else {
					static_assert(std::is_move_constructible_v<T>);
					core::call_dtor(dst + idxDst);
					core::call_ctor(dst + idxDst, GAIA_MOV(src[idxSrc]));
				}

				GAIA_MSVC_WARNING_POP()
			}

			template <typename T>
			void move_elements_aos(T* GAIA_RESTRICT dst, T* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				GAIA_ASSERT(idxSrc < idxDst);

				if constexpr (std::is_trivially_move_assignable_v<T>) {
					memcpy((void*)&dst[idxSrc], (const void*)&src[idxSrc], sizeof(T) * (idxDst - idxSrc));
				} else if constexpr (std::is_move_assignable_v<T>) {
					GAIA_FOR2(idxSrc, idxDst) dst[i] = GAIA_MOV(src[i]);
				} else {
					static_assert(std::is_move_constructible_v<T>);
					GAIA_FOR2(idxSrc, idxDst) move_element_aos(dst, src, i, i);
				}

				GAIA_MSVC_WARNING_POP()
			}

			//! Shift elements at the address pointed to by \a dst to the left by \a n elements.
			//! \tparam T Data type
			//! \param[out] dst Destination pointer
			//! \param idxDst Destination index
			//! \param idxSrc Source index
			//! \param n Offset
			template <typename T>
			void shift_elements_left_aos(T* dst, uint32_t idxDst, uint32_t idxSrc, uint32_t n) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				GAIA_ASSERT(idxSrc < idxDst);

				if constexpr (std::is_trivially_copyable_v<T>) {
					memmove(dst + idxSrc, dst + idxSrc + n, sizeof(T) * (idxDst - idxSrc));
				} else {
					GAIA_FOR2(idxSrc, idxDst) {
						if constexpr (is_movable<T>())
							move_element_aos(dst, dst, i, i + n);
						else
							copy_element_aos(dst, dst, i, i + n);
					}
				}

				GAIA_MSVC_WARNING_POP()
			}

			//! Shift elements at the address pointed to by \a dst to the left by \a n elements.
			//! \tparam T Data type
			//! \param[out] dst Destination pointer
			//! \param idxDst Destination index
			//! \param idxSrc Source index
			//! \param n Offset
			//! \param size Number of elements
			template <typename T>
			void shift_elements_left_soa(uint8_t* dst, uint32_t idxDst, uint32_t idxSrc, uint32_t n, uint32_t size) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				static_assert(mem::is_soa_layout_v<T>);

				GAIA_ASSERT(idxSrc < idxDst);

				const auto cnt = idxDst - idxSrc;
				if (cnt > SoaBulkThreshold) {
					using Policy = data_view_policy_soa<T::gaia_Data_Layout, T>;
					SoaShiftRange range{};
					range.dst = dst;
					range.idxSrc = idxSrc;
					range.cnt = cnt;
					range.n = n;
					range.size = size;
					shift_elements_left_soa_bulk<Policy>(range, std::make_index_sequence<Policy::TTupleItems>{});
				} else {
					GAIA_FOR2(idxSrc, idxDst) {
						(data_view_policy_soa_set<T::gaia_Data_Layout, T>({std::span<uint8_t>{dst, size}}))[i] =
								(data_view_policy_soa_get<T::gaia_Data_Layout, T>(
										{std::span<const uint8_t>{(const uint8_t*)dst, size}}))[i + n];
					}
				}

				GAIA_MSVC_WARNING_POP()
			}

			//! Shift elements at the address pointed to by \a dst to the right by \a n elements.
			//! \tparam T Data type
			//! \param[out] dst Destination pointer
			//! \param idxDst Destination index
			//! \param idxSrc Source index
			//! \param n Offset
			template <typename T>
			void shift_elements_right_aos(T* dst, uint32_t idxDst, uint32_t idxSrc, uint32_t n) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				GAIA_ASSERT(idxSrc < idxDst);

				if constexpr (std::is_trivially_copyable_v<T>) {
					memmove(dst + idxSrc + n, dst + idxSrc, sizeof(T) * (idxDst - idxSrc));
				} else {
					for (auto i = idxDst; i > idxSrc; --i) {
						if constexpr (is_movable<T>())
							move_element_aos(dst, dst, i - 1 + n, i - 1);
						else
							copy_element_aos(dst, dst, i - 1 + n, i - 1);
					}
				}

				GAIA_MSVC_WARNING_POP()
			}

			//! Shift elements at the address pointed to by \a dst to the right by one.
			//! \tparam T Data type
			//! \param[out] dst Destination pointer
			//! \param idxDst Destination index
			//! \param idxSrc Source index
			//! \param n Offset
			//! \param size Number of one element in total
			template <typename T>
			void shift_elements_right_soa(uint8_t* dst, uint32_t idxDst, uint32_t idxSrc, uint32_t n, uint32_t size) {
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(6385)

				static_assert(mem::is_soa_layout_v<T>);

				GAIA_ASSERT(idxSrc < idxDst);

				const auto cnt = idxDst - idxSrc;
				if (cnt > SoaBulkThreshold) {
					using Policy = data_view_policy_soa<T::gaia_Data_Layout, T>;
					SoaShiftRange range{};
					range.dst = dst;
					range.idxSrc = idxSrc;
					range.cnt = cnt;
					range.n = n;
					range.size = size;
					shift_elements_right_soa_bulk<Policy>(range, std::make_index_sequence<Policy::TTupleItems>{});
				} else {
					GAIA_FOR(cnt) {
						const auto idx = idxDst - i - 1;
						(data_view_policy_soa_set<T::gaia_Data_Layout, T>({std::span<uint8_t>{dst, size}}))[idx + n] =
								(data_view_policy_soa_get<T::gaia_Data_Layout, T>(
										{std::span<const uint8_t>{(const uint8_t*)dst, size}}))[idx];
					}
				}

				GAIA_MSVC_WARNING_POP()
			}
		} // namespace detail
		//! \endcond

		GAIA_CLANG_WARNING_PUSH()
		// Memory is aligned so we can silence this warning
		GAIA_CLANG_WARNING_DISABLE("-Wcast-align")

		//! Copy \a size elements of type \a T from the address pointed to by \a src to \a dst
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param src Source pointer
		//! \param idxDst Destination index
		//! \param idxSrc Source index
		//! \param sizeDst Number of one element in total
		//! \param sizeSrc Number of one element in total
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void copy_ctor_element(
				uint8_t* GAIA_RESTRICT dst, const uint8_t* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			if GAIA_UNLIKELY (src == dst && idxSrc == idxDst)
				return;

			if constexpr (!SOA)
				detail::copy_ctor_element_aos<T>((T*)dst, (const T*)src, idxDst, idxSrc);
			else
				detail::copy_element_soa<T>(dst, src, idxDst, idxSrc, sizeDst, sizeSrc);
		}

		//! Copy one element of type \a T from the address pointed to by \a src to \a dst
		//! at relative offsets \a idxSrc and \a idxDst.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param src Source pointer
		//! \param idxDst Destination index
		//! \param idxSrc Source index
		//! \param sizeDst Number of elements in destination
		//! \param sizeSrc Number of elements in source
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void copy_element(
				uint8_t* GAIA_RESTRICT dst, const uint8_t* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			if GAIA_UNLIKELY (src == dst && idxSrc == idxDst)
				return;

			if constexpr (!SOA)
				detail::copy_element_aos<T>((T*)dst, (const T*)src, idxDst, idxSrc);
			else
				detail::copy_element_soa<T>(dst, src, idxDst, idxSrc, sizeDst, sizeSrc);
		}

		//! Copy elements of type \a T from the address pointed to by \a src to \a dst.
		//! at relative offsets \a idxSrc and \a idxDst. The number of moved elements is idxDst-idxSrc.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param src Source pointer
		//! \param idxDst Destination index
		//! \param idxSrc Source index
		//! \param sizeDst Number of elements in destination
		//! \param sizeSrc Number of elements in source
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void copy_elements(
				uint8_t* GAIA_RESTRICT dst, const uint8_t* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			GAIA_ASSERT(idxSrc <= idxDst);
			if GAIA_UNLIKELY (idxSrc == idxDst)
				return;

			if constexpr (!SOA)
				detail::copy_elements_aos<T>((T*)dst, (const T*)src, idxDst, idxSrc);
			else
				detail::copy_elements_soa<T>(dst, src, idxDst, idxSrc, sizeDst, sizeSrc);
		}

		//! Constructs an AoS destination from a live source at the specified indices.
		//! The source remains alive. SoA assigns fields using the two capacities.
		//! \tparam T Stored value type.
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param dst Uninitialized AoS destination or writable SoA field storage.
		//! \param src Live source storage.
		//! \param idxDst Destination element index.
		//! \param idxSrc Source element index.
		//! \param sizeDst Destination capacity for SoA field strides.
		//! \param sizeSrc Source capacity for SoA field strides.
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void move_ctor_element(
				uint8_t* GAIA_RESTRICT dst, uint8_t* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			if GAIA_UNLIKELY (src == dst && idxSrc == idxDst)
				return;

			if constexpr (!SOA) {
				if constexpr (is_movable<T>())
					detail::move_ctor_element_aos<T>((T*)dst, (T*)src, idxDst, idxSrc);
				else
					detail::copy_ctor_element_aos<T>((T*)dst, (const T*)src, idxDst, idxSrc);
			} else
				detail::copy_element_soa<T>(dst, src, idxDst, idxSrc, sizeDst, sizeSrc);
		}

		//! Assigns one live source element into a live destination at the specified indices.
		//! AoS uses move or copy assignment. SoA assigns fields using the two capacities.
		//! For non-assignable types the destination is destroyed and reconstructed in place.
		//! \tparam T Stored value type.
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param dst Live destination storage.
		//! \param src Live source storage, which may overlap the destination.
		//! \param idxDst Destination element index.
		//! \param idxSrc Source element index.
		//! \param sizeDst Destination capacity for SoA field strides.
		//! \param sizeSrc Source capacity for SoA field strides.
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void move_element(
				uint8_t* dst, uint8_t* src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			if GAIA_UNLIKELY (src == dst && idxSrc == idxDst)
				return;

			if constexpr (!SOA) {
				if constexpr (is_movable<T>())
					detail::move_element_aos<T>((T*)dst, (T*)src, idxDst, idxSrc);
				else
					detail::copy_element_aos<T>((T*)dst, (const T*)src, idxDst, idxSrc);
			} else
				detail::copy_element_soa<T>(dst, src, idxDst, idxSrc, sizeDst, sizeSrc);
		}

		//! Assigns the range [idxSrc, idxDst) to the same indices in separate storage.
		//! AoS destinations must already be alive. Use move_ctor_elements for raw AoS storage.
		//! SoA copies field ranges using the source and destination capacities for their strides.
		//! Does not destroy source elements. Use shift_elements_left for overlapping ranges.
		//! \tparam T Stored value type.
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param dst Destination storage, distinct from the source.
		//! \param src Live source storage.
		//! \param idxDst End of the range, exclusive.
		//! \param idxSrc Beginning of the range, inclusive.
		//! \param sizeDst Destination capacity for SoA field strides.
		//! \param sizeSrc Source capacity for SoA field strides.
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void move_elements(
				uint8_t* GAIA_RESTRICT dst, uint8_t* GAIA_RESTRICT src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			GAIA_ASSERT(idxSrc <= idxDst);
			if GAIA_UNLIKELY (idxSrc == idxDst)
				return;

			if constexpr (!SOA) {
				if constexpr (is_movable<T>())
					detail::move_elements_aos<T>((T*)dst, (T*)src, idxDst, idxSrc);
				else
					detail::copy_elements_aos<T>((T*)dst, (const T*)src, idxDst, idxSrc);
			} else
				detail::copy_elements_soa<T>(dst, src, idxDst, idxSrc, sizeDst, sizeSrc);
		}

		//! Constructs a range in raw AoS storage by moving or copying live source values.
		//! The source values remain alive and must be destroyed by the caller.
		//! \tparam T Stored value type.
		//! \param dst Uninitialized destination storage.
		//! \param src Live source storage, distinct from the destination.
		//! \param count Number of values to construct.
		template <typename T>
		void move_ctor_elements(uint8_t* dst, uint8_t* src, uint32_t count) {
			if (count == 0)
				return;
			if constexpr (std::is_trivially_copyable_v<T>) {
				memcpy(dst, src, sizeof(T) * count);
			} else {
				GAIA_FOR(count) {
					if constexpr (std::is_move_constructible_v<T>)
						core::call_ctor(&((T*)dst)[i], GAIA_MOV(((T*)src)[i]));
					else if constexpr (std::is_copy_constructible_v<T>)
						core::call_ctor(&((T*)dst)[i], ((const T*)src)[i]);
					else
						move_ctor_element<T, false>(dst, src, i, i, count, count);
				}
			}
		}

		//! Exchanges two live elements, including within one buffer.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param src Source pointer
		//! \param idxDst Destination index
		//! \param idxSrc Source index
		//! \param sizeSrc Number of elements in source
		//! \param sizeDst Number of elements in destination
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void swap_elements(
				uint8_t* dst, uint8_t* src, uint32_t idxDst, uint32_t idxSrc,
				[[maybe_unused]] uint32_t sizeDst, [[maybe_unused]] uint32_t sizeSrc) {
			if GAIA_UNLIKELY (src == dst && idxSrc == idxDst)
				return;

			if constexpr (!SOA) {
				auto* l = (T*)src;
				auto* r = (T*)dst;
				if constexpr (std::is_move_constructible_v<T>) {
					T tmp(GAIA_MOV(l[idxSrc]));
					detail::move_element_aos<T>(l, r, idxSrc, idxDst);
					detail::move_element_aos<T>(r, core::addressof(tmp), idxDst, 0);
				} else if constexpr (std::is_copy_constructible_v<T>) {
					T tmp(l[idxSrc]);
					detail::copy_element_aos<T>(l, r, idxSrc, idxDst);
					detail::copy_element_aos<T>(r, core::addressof(tmp), idxDst, 0);
				} else {
					//! Assignment-only elements still need a live temporary.
					T tmp{};
					if constexpr (std::is_move_assignable_v<T>) {
						tmp = GAIA_MOV(l[idxSrc]);
						l[idxSrc] = GAIA_MOV(r[idxDst]);
						r[idxDst] = GAIA_MOV(tmp);
					} else {
						tmp = l[idxSrc];
						l[idxSrc] = r[idxDst];
						r[idxDst] = tmp;
					}
				}
			} else {
				T tmp = mem::data_view_policy_soa_get<T::gaia_Data_Layout, T>{std::span{(const uint8_t*)src, sizeSrc}}[idxSrc];
				detail::copy_element_soa<T>(src, dst, idxSrc, idxDst, sizeSrc, sizeDst);
				mem::data_view_policy_soa_set<T::gaia_Data_Layout, T>{std::span{(const uint8_t*)dst, sizeDst}}[idxDst] = tmp;
			}
		}

		//! Shift elements at the address pointed to by \a dst to the left by one element.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param idxDst Destination index
		//! \param idxSrc Source index
		//! \param size Number of elements
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void shift_elements_left(uint8_t* dst, uint32_t idxDst, uint32_t idxSrc, [[maybe_unused]] uint32_t size) {
			GAIA_ASSERT(idxSrc <= idxDst);
			if GAIA_UNLIKELY (idxSrc == idxDst)
				return;

			if constexpr (SOA)
				detail::shift_elements_left_soa<T>(dst, idxDst, idxSrc, 1, size);
			else
				detail::shift_elements_left_aos<T>((T*)dst, idxDst, idxSrc, 1);
		}

		//! Shift elements at the address pointed to by \a dst to the left by one \a n elements.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param idxDst Exclusive end of the live range, including the shifted slots.
		//! \param idxSrc First index of the live range.
		//! \param n Offset
		//! \param size Number of elements
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void shift_elements_left_fast(
				uint8_t* dst, uint32_t idxDst, uint32_t idxSrc, uint32_t n, [[maybe_unused]] uint32_t size) {
			GAIA_ASSERT(idxSrc <= idxDst && idxDst <= size);
			if (n == 0 || idxSrc >= idxDst || n >= idxDst - idxSrc)
				return;

			if constexpr (SOA)
				detail::shift_elements_left_soa<T>(dst, idxDst - n, idxSrc, n, size);
			else
				detail::shift_elements_left_aos<T>((T*)dst, idxDst - n, idxSrc, n);
		}

		//! Shift elements at the address pointed to by \a dst to the right by one element.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param idxDst Destination index
		//! \param idxSrc Source index
		//! \param size Number of elements
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void shift_elements_right(uint8_t* dst, uint32_t idxDst, uint32_t idxSrc, [[maybe_unused]] uint32_t size) {
			GAIA_ASSERT(idxSrc <= idxDst);
			if GAIA_UNLIKELY (idxSrc == idxDst)
				return;

			if constexpr (SOA)
				detail::shift_elements_right_soa<T>(dst, idxDst, idxSrc, 1, size);
			else
				detail::shift_elements_right_aos<T>((T*)dst, idxDst, idxSrc, 1);
		}

		//! Shift elements at the address pointed to by \a dst to the right by \a n elements.
		//! \tparam T Data type
		//! \tparam SOA Structure of Arrays if true. Array of Structures otherwise.
		//! \param[out] dst Destination pointer
		//! \param idxDst Exclusive end of the live range, including the shifted slots.
		//! \param idxSrc First index of the live range.
		//! \param n Offset
		//! \param size Number of elements
		template <typename T, bool SOA = mem::is_soa_layout_v<T>>
		void shift_elements_right_fast(
				uint8_t* dst, uint32_t idxDst, uint32_t idxSrc, uint32_t n, [[maybe_unused]] uint32_t size) {
			GAIA_ASSERT(idxSrc <= idxDst && idxDst <= size);
			if (n == 0 || idxSrc >= idxDst || n >= idxDst - idxSrc)
				return;

			if constexpr (SOA)
				detail::shift_elements_right_soa<T>(dst, idxDst - n, idxSrc, n, size);
			else
				detail::shift_elements_right_aos<T>((T*)dst, idxDst - n, idxSrc, n);
		}

		GAIA_CLANG_WARNING_POP()
	} // namespace mem
} // namespace gaia
