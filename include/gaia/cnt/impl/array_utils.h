#pragma once
#include "gaia/config/config.h"

#include <cstdlib>

#include "gaia/core/utility.h"
#include "gaia/mem/mem_utils.h"

namespace gaia {
	namespace cnt {
		//! How a dynamic array's resize() grows its capacity once the new size outgrows it.
		enum class ResizePolicy : uint8_t {
			//! Allocate exactly the new size.
			Exact,
			//! Grow capacity by half again, as appending does, or to the new size when that is larger,
			//! so growing an array a few elements at a time relocates it only a logarithmic number of
			//! times.
			Scale,
		};

		//! \cond INTERNAL
		namespace detail {
			//! Dynamic arrays require both a representable byte size and a signed iterator distance.
			template <typename Policy>
			inline constexpr uint32_t array_limit = core::get_min(Policy::max_count(), (uint32_t)INT32_MAX);

			//! These APIs cannot report a failed growth. Never allocate a wrapped byte count.
			constexpr void check_capacity(uint32_t count, uint32_t limit) noexcept {
				if GAIA_UNLIKELY (count > limit) {
					GAIA_ASSERT(false && "Dynamic array capacity exceeded");
					std::abort();
				}
			}

			//! Scale by one half, rounding up and saturating at the layout limit.
			GAIA_NODISCARD constexpr uint32_t
			resize_capacity(ResizePolicy policy, uint32_t cap, uint32_t count, uint32_t limit) noexcept {
				check_capacity(count, limit);
				if (policy == ResizePolicy::Exact)
					return count;
				const auto scaled = cap + (cap + 1) / 2;
				return core::get_min(limit, core::get_max(count, scaled));
			}

			//! Capacity for a single append to a full array. Start with up to four slots.
			GAIA_NODISCARD constexpr uint32_t append_capacity(uint32_t cap, uint32_t limit) noexcept {
				if (cap == 0)
					return core::get_min(4U, limit);
				return resize_capacity(ResizePolicy::Scale, cap, cap + 1, limit);
			}

			//! Stably compacts an array using assignment, then destroys the discarded AoS tail.
			//! SoA moves fields through the existing memory helper without destroying AoS objects.
			//! The caller adjusts sanitizer annotations after this function returns.
			//! \tparam SOA Whether the array uses SoA field storage.
			//! \tparam Array Gaia array implementation.
			//! \tparam Func Predicate callable type.
			//! \param arr Array whose live elements are compacted.
			//! \param count Reference to the array's live size, updated after compaction.
			//! \param func Predicate called once per element in order. May modify the element,
			//! but must not change the array's size or storage.
			//! \return Number of retained elements.
			template <bool SOA, typename Array, typename Func>
			uint32_t retain_array(Array& arr, uint32_t& count, Func&& func) {
				using T = typename Array::value_type;
				uint32_t erased = 0;
				uint32_t idxDst = 0;
				uint32_t idxSrc = 0;

				while (idxSrc < count) {
					if (func(arr[idxSrc])) {
						if (idxDst < idxSrc) {
							auto* ptr = (uint8_t*)arr.data();
							mem::move_element<T, SOA>(ptr, ptr, idxDst, idxSrc, arr.capacity(), arr.capacity());
						}
						++idxDst;
					} else {
						++erased;
					}
					++idxSrc;
				}

				//! Assignment destinations must remain alive throughout the scan.
				if constexpr (!SOA) {
					if (erased != 0)
						core::call_dtor_n(arr.data() + idxDst, erased);
				}
				count -= erased;
				return idxDst;
			}
		} // namespace detail
		//! \endcond
	} // namespace cnt
} // namespace gaia
