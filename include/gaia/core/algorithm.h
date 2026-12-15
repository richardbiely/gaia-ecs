#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <type_traits>

#include "gaia/core/iterator.h"
#include "gaia/core/type_traits.h"
#include "gaia/core/utility.h"

namespace gaia {
	namespace core {
		//----------------------------------------------------------------------
		// Conditional swapping
		//----------------------------------------------------------------------

		//! Swaps two elements in a contiguous range when they are out of order according to \a cmpFunc.
		//! \tparam T Element type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \param c Pointer to the first element of the range.
		//! \param lhs Left index.
		//! \param rhs Right index.
		//! \param cmpFunc Ordering predicate.
		template <typename T, typename TCmpFunc>
		constexpr void swap_if(T* c, size_t lhs, size_t rhs, TCmpFunc cmpFunc) noexcept {
			if (!cmpFunc(c[lhs], c[rhs]))
				core::swap(c[lhs], c[rhs]);
		}

		//! Swaps \a lhs and \a rhs when they are out of order according to \a cmpFunc.
		//! \tparam T Value type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \param lhs Left operand.
		//! \param rhs Right operand.
		//! \param cmpFunc Ordering predicate.
		template <typename T, typename TCmpFunc>
		constexpr void swap_if(T& lhs, T& rhs, TCmpFunc cmpFunc) noexcept {
			if (!cmpFunc(lhs, rhs))
				core::swap(lhs, rhs);
		}

		//! Swaps \a lhs and \a rhs when \a cmpFunc reports the current order should be inverted.
		//! \tparam T Value type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \param lhs Left operand.
		//! \param rhs Right operand.
		//! \param cmpFunc Ordering predicate.
		template <typename T, typename TCmpFunc>
		constexpr void swap_if_not(T& lhs, T& rhs, TCmpFunc cmpFunc) noexcept {
			if (cmpFunc(lhs, rhs))
				core::swap(lhs, rhs);
		}

		//! Invokes \a swapFunc for two indexed elements when they are out of order according to \a cmpFunc.
		//! \tparam T Element type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \tparam TSwapFunc Swap callback type.
		//! \param c Pointer to the first element of the range.
		//! \param lhs Left index.
		//! \param rhs Right index.
		//! \param cmpFunc Ordering predicate.
		//! \param swapFunc Callback performing the actual swap.
		template <typename T, typename TCmpFunc, typename TSwapFunc>
		constexpr void try_swap_if(T* c, uint32_t lhs, uint32_t rhs, TCmpFunc cmpFunc, TSwapFunc swapFunc) noexcept {
			if (!cmpFunc(c[lhs], c[rhs]))
				swapFunc(lhs, rhs);
		}

		//! Invokes \a swapFunc for container indices when the elements are out of order according to \a cmpFunc.
		//! \tparam C Container type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \tparam TSwapFunc Swap callback type.
		//! \param c Container to inspect.
		//! \param lhs Left index.
		//! \param rhs Right index.
		//! \param cmpFunc Ordering predicate.
		//! \param swapFunc Callback performing the actual swap.
		template <typename C, typename TCmpFunc, typename TSwapFunc>
		constexpr void try_swap_if(
				C& c, typename C::size_type lhs, typename C::size_type rhs, TCmpFunc cmpFunc, TSwapFunc swapFunc) noexcept {
			if (!cmpFunc(c[lhs], c[rhs]))
				swapFunc(lhs, rhs);
		}

		//! Invokes \a swapFunc for container indices when \a cmpFunc reports the current order should be inverted.
		//! \tparam C Container type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \tparam TSwapFunc Swap callback type.
		//! \param c Container to inspect.
		//! \param lhs Left index.
		//! \param rhs Right index.
		//! \param cmpFunc Ordering predicate.
		//! \param swapFunc Callback performing the actual swap.
		template <typename C, typename TCmpFunc, typename TSwapFunc>
		constexpr void try_swap_if_not(
				C& c, typename C::size_type lhs, typename C::size_type rhs, TCmpFunc cmpFunc, TSwapFunc swapFunc) noexcept {
			if (cmpFunc(c[lhs], c[rhs]))
				swapFunc(lhs, rhs);
		}

		//----------------------------------------------------------------------
		// Value filling
		//----------------------------------------------------------------------

		//! Assigns \a value to every element in the range [`first`, `last`).
		//! \tparam ForwardIt Iterator type.
		//! \tparam T Value type.
		//! \param first First element in the range.
		//! \param last One-past-last element in the range.
		//! \param value Value to assign.
		template <class ForwardIt, class T>
		constexpr void fill(ForwardIt first, ForwardIt last, const T& value) {
			for (; first != last; ++first) {
				*first = value;
			}
		}


		//! Applies \a func to every element in the iterator range [`first`, `last`).
		//! \tparam InputIt Iterator type.
		//! \tparam Func Callable type.
		//! \param first First element in the range.
		//! \param last One-past-last element in the range.
		//! \param func Callable invoked for each dereferenced element.
		//! \return The callable object after iteration.
		template <typename InputIt, typename Func>
		constexpr Func each(InputIt first, InputIt last, Func func) {
			for (; first != last; ++first)
				func(*first);
			return func;
		}

		//! Applies \a func to every element in \a arr.
		//! \tparam C Container type.
		//! \tparam Func Callable type.
		//! \param arr Container to iterate.
		//! \param func Callable invoked for each element.
		//! \return The callable object after iteration.
		template <typename C, typename Func>
		constexpr auto each(const C& arr, Func func) {
			return each(arr.begin(), arr.end(), func);
		}


		//! \cond INTERNAL
		GAIA_DEFINE_HAS_MEMBER_FUNC(find);
		GAIA_DEFINE_HAS_MEMBER_FUNC(find_if);
		GAIA_DEFINE_HAS_MEMBER_FUNC(find_if_not);
		//! \endcond


		//----------------------------------------------------------------------
		// Lookups
		//----------------------------------------------------------------------

		//! Searches the iterator range [`first`, `last`) for the first element equal to \a value.
		//! \tparam InputIt Iterator type.
		//! \tparam T Lookup value type.
		//! \param first First element in the range.
		//! \param last One-past-last element in the range.
		//! \param value Value to find.
		//! \return Iterator to the first matching element or \a last when no match is found.
		template <typename InputIt, typename T>
		constexpr InputIt find(InputIt first, InputIt last, const T& value) {
			if constexpr (std::is_pointer_v<InputIt>) {
				auto size = distance(first, last);
				auto it = first;
				for (decltype(size) i = 0; i < size; ++i, ++it) {
					if (*it == value)
						return it;
				}
			} else if constexpr (is_random_iter_v<InputIt>) {
				auto size = distance(first, last);
				auto it = first;
				for (decltype(size) i = 0; i < size; ++i, ++it) {
					if (*it == value)
						return it;
				}
			} else {
				for (; first != last; ++first) {
					if (*first == value)
						return first;
				}
			}
			return last;
		}

		//! Searches \a arr for the first element equal to \a item.
		//! \tparam C Container type.
		//! \tparam V Lookup value type.
		//! \param arr Container to inspect.
		//! \param item Value to find.
		//! \return Iterator returned by the container lookup or `arr.end()` when no match is found.
		template <typename C, typename V>
		constexpr auto find(const C& arr, const V& item) {
			if constexpr (has_func_find<const C&, const V&>::value)
				return arr.find(item);
			else
				return core::find(arr.begin(), arr.end(), item);
		}

		//! Searches the iterator range [`first`, `last`) for the first element satisfying \a func.
		//! \tparam InputIt Iterator type.
		//! \tparam Func Predicate type.
		//! \param first First element in the range.
		//! \param last One-past-last element in the range.
		//! \param func Predicate used for matching.
		//! \return Iterator to the first matching element or \a last when no match is found.
		template <typename InputIt, typename Func>
		constexpr InputIt find_if(InputIt first, InputIt last, Func func) {
			if constexpr (std::is_pointer_v<InputIt>) {
				auto size = distance(first, last);
				auto it = first;
				for (decltype(size) i = 0; i < size; ++i, ++it) {
					if (func(*it))
						return it;
				}
			} else if constexpr (std::is_same_v<typename InputIt::iterator_category, core::random_access_iterator_tag>) {
				auto size = distance(first, last);
				auto it = first;
				for (decltype(size) i = 0; i < size; ++i, ++it) {
					if (func(*it))
						return it;
				}
			} else {
				for (; first != last; ++first) {
					if (func(*first))
						return first;
				}
			}
			return last;
		}

		//! Searches \a arr for the first element satisfying \a predicate.
		//! \tparam UnaryPredicate Predicate type.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param predicate Predicate used for matching.
		//! \return Iterator returned by the container lookup or `arr.end()` when no match is found.
		template <typename UnaryPredicate, typename C>
		constexpr auto find_if(const C& arr, UnaryPredicate predicate) {
			if constexpr (has_func_find_if<const C&, UnaryPredicate&>::value)
				return arr.find_if(predicate);
			else
				return core::find_if(arr.begin(), arr.end(), predicate);
		}

		//! Searches the iterator range [`first`, `last`) for the first element that does not satisfy \a func.
		//! \tparam InputIt Iterator type.
		//! \tparam Func Predicate type.
		//! \param first First element in the range.
		//! \param last One-past-last element in the range.
		//! \param func Predicate used for matching.
		//! \return Iterator to the first non-matching element or \a last when all elements match.
		template <typename InputIt, typename Func>
		constexpr InputIt find_if_not(InputIt first, InputIt last, Func func) {
			if constexpr (std::is_pointer_v<InputIt>) {
				auto size = distance(first, last);
				auto it = first;
				for (decltype(size) i = 0; i < size; ++i, ++it) {
					if (!func(*it))
						return it;
				}
			} else if constexpr (std::is_same_v<typename InputIt::iterator_category, core::random_access_iterator_tag>) {
				auto size = distance(first, last);
				auto it = first;
				for (decltype(size) i = 0; i < size; ++i, ++it) {
					if (!func(*it))
						return it;
				}
			} else {
				for (; first != last; ++first) {
					if (!func(*first))
						return first;
				}
			}
			return last;
		}

		//! Searches \a arr for the first element that does not satisfy \a predicate.
		//! \tparam UnaryPredicate Predicate type.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param predicate Predicate used for matching.
		//! \return Iterator returned by the container lookup or `arr.end()` when all elements match.
		template <typename UnaryPredicate, typename C>
		constexpr auto find_if_not(const C& arr, UnaryPredicate predicate) {
			if constexpr (has_func_find_if_not<C, UnaryPredicate>::value)
				return arr.find_if_not(predicate);
			else
				return core::find_if_not(arr.begin(), arr.end(), predicate);
		}

		//----------------------------------------------------------------------

		//! Checks whether \a arr contains \a item.
		//! \tparam C Container type.
		//! \tparam V Lookup value type.
		//! \param arr Container to inspect.
		//! \param item Value to find.
		//! \return True if \a item is present.
		template <typename C, typename V>
		constexpr bool has(const C& arr, const V& item) {
			const auto it = find(arr, item);
			return it != arr.end();
		}

		//! Checks whether any element in \a arr satisfies \a predicate.
		//! \tparam UnaryPredicate Predicate type.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param predicate Predicate used for matching.
		//! \return True if any element satisfies \a predicate.
		template <typename UnaryPredicate, typename C>
		constexpr bool has_if(const C& arr, UnaryPredicate predicate) {
			const auto it = find_if(arr, predicate);
			return it != arr.end();
		}

		//----------------------------------------------------------------------

		//! Returns the index of \a item in \a arr or `BadIndex` when the item is not present.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param item Value to locate.
		//! \return Index of \a item or `BadIndex` when absent.
		template <typename C>
		constexpr auto get_index(const C& arr, typename C::const_reference item) {
			const auto it = find(arr, item);
			if (it == arr.end())
				return BadIndex;

			return (decltype(BadIndex))core::distance(arr.begin(), it);
		}

		//! Returns the index of \a item in \a arr without checking whether the item exists.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param item Value to locate.
		//! \return Index of \a item.
		//! \warning Returns an invalid index when \a item is not present.
		template <typename C>
		constexpr auto get_index_unsafe(const C& arr, typename C::const_reference item) {
			return (decltype(BadIndex))core::distance(arr.begin(), find(arr, item));
		}

		//! Returns the index of the first element satisfying \a predicate or `BadIndex` when none matches.
		//! \tparam UnaryPredicate Predicate type.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param predicate Predicate used for matching.
		//! \return Index of the first matching element or `BadIndex` when absent.
		template <typename UnaryPredicate, typename C>
		constexpr auto get_index_if(const C& arr, UnaryPredicate predicate) {
			const auto it = find_if(arr, predicate);
			if (it == arr.end())
				return BadIndex;

			return (decltype(BadIndex))core::distance(arr.begin(), it);
		}

		//! Returns the index of the first element satisfying \a predicate without checking whether a match exists.
		//! \tparam UnaryPredicate Predicate type.
		//! \tparam C Container type.
		//! \param arr Container to inspect.
		//! \param predicate Predicate used for matching.
		//! \return Index of the first matching element.
		//! \warning Returns an invalid index when no element satisfies \a predicate.
		template <typename UnaryPredicate, typename C>
		constexpr auto get_index_if_unsafe(const C& arr, UnaryPredicate predicate) {
			return (decltype(BadIndex))core::distance(arr.begin(), find_if(arr, predicate));
		}

		//----------------------------------------------------------------------
		// Erasure
		//----------------------------------------------------------------------

		//! Replaces the item at \a idx in the array \a arr with the last item of the array if possible and
		//! removes its last item. Use when shifting of the entire array is not wanted.
		//! \tparam C Container type.
		//! \param arr Array.
		//! \param idx Array index.
		//! \warning If the item order is important and the size of the array changes after calling this function you need
		//!          to sort the array.
		//! \warning Does not do bound checks. Undefined behavior when \a idx is out of bounds.
		template <typename C>
		void swap_erase_unsafe(C& arr, typename C::size_type idx) {
			GAIA_ASSERT(idx < arr.size());

			if (idx + 1 != arr.size())
				arr[idx] = arr[arr.size() - 1];

			arr.pop_back();
		}

		//! Replaces the item at \a idx in the array \a arr with the last item of the array if possible and
		//! removes its last item. Use when shifting of the entire array is not wanted.
		//! \tparam C Container type.
		//! \param arr Array.
		//! \param idx Array index.
		//! \warning If the item order is important and the size of the array changes after calling this function you need
		//!          to sort the array.
		template <typename C>
		void swap_erase(C& arr, typename C::size_type idx) {
			if (idx >= arr.size())
				return;

			if (idx + 1 != arr.size())
				arr[idx] = arr[arr.size() - 1];

			arr.pop_back();
		}

		//----------------------------------------------------------------------
		// Sorting
		//----------------------------------------------------------------------

		//! \cond INTERNAL
		namespace detail {
			//! Selects the median index among three positions without mutating the range.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \param arr Range containing the candidate values.
			//! \param low First candidate index.
			//! \param mid Second candidate index.
			//! \param high Third candidate index.
			//! \param cmpFunc Ordering predicate.
			//! \return Index whose value is the median of the three candidates.
			template <typename Container, typename TCmpFunc>
			int sort_median_of_three(Container& arr, int low, int mid, int high, TCmpFunc cmpFunc) {
				if (cmpFunc(arr[(uint32_t)low], arr[(uint32_t)mid])) {
					if (cmpFunc(arr[(uint32_t)mid], arr[(uint32_t)high]))
						return mid;
					return cmpFunc(arr[(uint32_t)low], arr[(uint32_t)high]) ? high : low;
				}

				if (cmpFunc(arr[(uint32_t)low], arr[(uint32_t)high]))
					return low;
				return cmpFunc(arr[(uint32_t)mid], arr[(uint32_t)high]) ? high : mid;
			}

			//! Chooses a pivot index for the custom-swap quicksort path.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \param arr Range being partitioned.
			//! \param low First index in the partition range.
			//! \param high Last index in the partition range.
			//! \param cmpFunc Ordering predicate.
			//! \return Pivot index selected by median-of-three or ninther sampling.
			template <typename Container, typename TCmpFunc>
			int sort_choose_pivot(Container& arr, int low, int high, TCmpFunc cmpFunc) {
				const int size = high - low + 1;
				const int mid = low + (size >> 1);
				if (size > 1024) {
					const int step = size >> 3;
					const int lowMed = sort_median_of_three(arr, low, low + step, low + step + step, cmpFunc);
					const int midMed = sort_median_of_three(arr, mid - step, mid, mid + step, cmpFunc);
					const int highMed = sort_median_of_three(arr, high - step - step, high - step, high, cmpFunc);
					return sort_median_of_three(arr, lowMed, midMed, highMed, cmpFunc);
				}

				return sort_median_of_three(arr, low, mid, high, cmpFunc);
			}

			//! Sorts a small inclusive index range by adjacent swaps.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range containing values used for comparisons.
			//! \param low First index in the inclusive range.
			//! \param high Last index in the inclusive range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes, allowing external arrays to stay synchronized.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			void insertion_sort_range(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				for (int i = low + 1; i <= high; ++i) {
					for (int j = i; j > low && cmpFunc(arr[(uint32_t)j], arr[(uint32_t)(j - 1)]); --j)
						swapFunc((uint32_t)(j - 1), (uint32_t)j);
				}
			}

			//! Sorts a small inclusive index range by shifting elements through a temporary value.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \param arr Range containing values to sort.
			//! \param low First index in the inclusive range.
			//! \param high Last index in the inclusive range.
			//! \param cmpFunc Ordering predicate.
			//! \note This overload is used by the default sort path because shifting avoids repeated adjacent swaps on
			//! random data.
			template <typename Container, typename TCmpFunc>
			void insertion_sort_range(Container& arr, int low, int high, TCmpFunc cmpFunc) {
				for (int i = low + 1; i <= high; ++i) {
					if (cmpFunc(arr[(uint32_t)i], arr[(uint32_t)(i - 1)])) {
						auto tmp = GAIA_MOV(arr[(uint32_t)i]);
						int j = i;
						do {
							arr[(uint32_t)j] = GAIA_MOV(arr[(uint32_t)(j - 1)]);
							--j;
						} while (j > low && cmpFunc(tmp, arr[(uint32_t)(j - 1)]));
						arr[(uint32_t)j] = GAIA_MOV(tmp);
					}
				}
			}

			//! Orders three indexed values in-place.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range containing the candidate values.
			//! \param lhs First candidate index.
			//! \param mid Second candidate index.
			//! \param rhs Third candidate index.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			void sort_order_three(Container& arr, int lhs, int mid, int rhs, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				if (cmpFunc(arr[(uint32_t)mid], arr[(uint32_t)lhs]))
					swapFunc((uint32_t)lhs, (uint32_t)mid);
				if (cmpFunc(arr[(uint32_t)rhs], arr[(uint32_t)mid])) {
					swapFunc((uint32_t)mid, (uint32_t)rhs);
					if (cmpFunc(arr[(uint32_t)mid], arr[(uint32_t)lhs]))
						swapFunc((uint32_t)lhs, (uint32_t)mid);
				}
			}

			//! Prepares the default quicksort partition by moving a sampled pivot to \a low.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range being partitioned.
			//! \param low First index in the partition range.
			//! \param high Last index in the partition range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes.
			//! \note Uses median-of-three for smaller ranges and Tukey ninther sampling for larger ranges.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			void sort_prepare_pivot_first(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				constexpr int NintherThreshold = 128;
				const int size = high - low + 1;
				const int mid = low + (size >> 1);

				if (size > NintherThreshold) {
					sort_order_three(arr, low, mid, high, cmpFunc, swapFunc);
					sort_order_three(arr, low + 1, mid - 1, high - 1, cmpFunc, swapFunc);
					sort_order_three(arr, low + 2, mid + 1, high - 2, cmpFunc, swapFunc);
					sort_order_three(arr, mid - 1, mid, mid + 1, cmpFunc, swapFunc);
					swapFunc((uint32_t)low, (uint32_t)mid);
				} else {
					sort_order_three(arr, mid, low, high, cmpFunc, swapFunc);
				}
			}

			//! Partitions an inclusive range around the pivot stored at \a low.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range being partitioned.
			//! \param low First index in the partition range. Contains the prepared pivot.
			//! \param high Last index in the partition range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes.
			//! \return Final pivot index, with smaller values before it and greater-or-equal values after it.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			int quick_sort_partition_pivot_first(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				const int begin = low;
				int first = low;
				int last = high + 1;
				const int end = last;
				auto pivot = GAIA_MOV(arr[(uint32_t)first]);

				do {
					++first;
				} while (first != end && cmpFunc(arr[(uint32_t)first], pivot));

				if (begin == first - 1) {
					while (first < last && !cmpFunc(arr[(uint32_t)(--last)], pivot)) {
					}
				} else {
					do {
						--last;
					} while (!cmpFunc(arr[(uint32_t)last], pivot));
				}

				while (first < last) {
					swapFunc((uint32_t)first, (uint32_t)last);
					do {
						++first;
					} while (cmpFunc(arr[(uint32_t)first], pivot));
					do {
						--last;
					} while (!cmpFunc(arr[(uint32_t)last], pivot));
				}

				const int pivotPos = first - 1;
				if (begin != pivotPos)
					arr[(uint32_t)begin] = GAIA_MOV(arr[(uint32_t)pivotPos]);
				arr[(uint32_t)pivotPos] = GAIA_MOV(pivot);
				return pivotPos;
			}

			//! Fast-paths already sorted or fully reversed ranges before quicksort.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param beg Pointer to the first element.
			//! \param n Number of elements in the range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback used to reverse the range when needed.
			//! \return True if the range is now sorted and no further sorting is needed.
			template <typename T, typename TCmpFunc, typename TSwapFunc>
			bool try_sorted_or_reversed(T* beg, uint32_t n, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				if (n <= 1)
					return true;

				bool sorted = true;
				for (uint32_t i = 1; i < n; ++i) {
					if (cmpFunc(beg[i], beg[i - 1])) {
						sorted = false;
						break;
					}
				}
				if (sorted)
					return true;

				bool reversed = true;
				for (uint32_t i = 1; i < n; ++i) {
					if (cmpFunc(beg[i - 1], beg[i])) {
						reversed = false;
						break;
					}
				}
				if (!reversed)
					return false;

				for (uint32_t i = 0, j = n - 1; i < j; ++i, --j)
					swapFunc(i, j);
				return true;
			}

			//! Hoare-partitions an inclusive range for the custom-swap quicksort path.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range being partitioned.
			//! \param low First index in the partition range.
			//! \param high Last index in the partition range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes, allowing external arrays to stay synchronized.
			//! \return Split index separating the two recursive Hoare partitions.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			int quick_sort_partition_hoare(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				const int pivotIdx = sort_choose_pivot(arr, low, high, cmpFunc);
				const auto pivot = arr[(uint32_t)pivotIdx];

				int i = low - 1;
				int j = high + 1;

				while (true) {
					do {
						++i;
					} while (cmpFunc(arr[(uint32_t)i], pivot));

					do {
						--j;
					} while (cmpFunc(pivot, arr[(uint32_t)j]));

					if (i >= j)
						return j;

					swapFunc((uint32_t)i, (uint32_t)j);
				}
			}

			//! Restores the heap property for a node inside an inclusive heap range.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range containing the heap.
			//! \param low First index of the heap range.
			//! \param root Index to sift down.
			//! \param high Last index of the heap range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			void heap_sift_down(Container& arr, int low, int root, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				while (true) {
					const int left = low + ((root - low) << 1) + 1;
					if (left > high)
						return;

					int child = left;
					const int right = left + 1;
					if (right <= high && cmpFunc(arr[(uint32_t)child], arr[(uint32_t)right]))
						child = right;

					if (!cmpFunc(arr[(uint32_t)root], arr[(uint32_t)child]))
						return;

					swapFunc((uint32_t)root, (uint32_t)child);
					root = child;
				}
			}

			//! Sorts an inclusive range with heapsort as the introsort depth fallback.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range to sort.
			//! \param low First index in the inclusive range.
			//! \param high Last index in the inclusive range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			void heap_sort_range(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				for (int start = low + ((high - low - 1) >> 1); start >= low; --start)
					heap_sift_down(arr, low, start, high, cmpFunc, swapFunc);

				for (int end = high; end > low; --end) {
					swapFunc((uint32_t)low, (uint32_t)end);
					heap_sift_down(arr, low, low, end - 1, cmpFunc, swapFunc);
				}
			}

			//! Calculates the introsort recursion-depth budget for a range length.
			//! \param n Number of elements to sort.
			//! \return Twice floor(log2(\a n)), matching the usual introsort fallback budget.
			inline uint32_t sort_depth_limit(uint32_t n) {
				uint32_t depth = 0;
				while (n > 1) {
					++depth;
					n >>= 1;
				}
				return depth * 2;
			}

			//! Introsort implementation for callers that supply a swap callback.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param arr Range to sort.
			//! \param low First index in the inclusive range.
			//! \param high Last index in the inclusive range.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes, allowing external arrays to stay synchronized.
			//! \param depthLimit Remaining recursion-depth budget before heapsort fallback.
			template <typename Container, typename TCmpFunc, typename TSwapFunc>
			void
			quick_sort_impl(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc, uint32_t depthLimit) {
				constexpr int InsertionSortThreshold = 24;

				while (high - low > InsertionSortThreshold) {
					if (depthLimit == 0) {
						heap_sort_range(arr, low, high, cmpFunc, swapFunc);
						return;
					}
					--depthLimit;

					const int split = quick_sort_partition_hoare(arr, low, high, cmpFunc, swapFunc);
					const int leftSize = split - low + 1;
					const int rightSize = high - split;

					if (leftSize < rightSize) {
						quick_sort_impl(arr, low, split, cmpFunc, swapFunc, depthLimit);
						low = split + 1;
					} else {
						quick_sort_impl(arr, split + 1, high, cmpFunc, swapFunc, depthLimit);
						high = split;
					}
				}

				if (low < high)
					insertion_sort_range(arr, low, high, cmpFunc, swapFunc);
			}

			//! Introsort implementation for the default in-place sort path.
			//! \tparam Container Random-access container or pointer-like range type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \param arr Range to sort.
			//! \param low First index in the inclusive range.
			//! \param high Last index in the inclusive range.
			//! \param cmpFunc Ordering predicate.
			//! \param depthLimit Remaining recursion-depth budget before heapsort fallback.
			//! \note Uses pivot-position partitioning and move-based insertion sort because this path owns the element
			//! order directly.
			template <typename Container, typename TCmpFunc>
			void quick_sort_impl(Container& arr, int low, int high, TCmpFunc cmpFunc, uint32_t depthLimit) {
				constexpr int InsertionSortThreshold = 24;
				auto swapFunc = [&arr](uint32_t a, uint32_t b) {
					core::swap(arr[a], arr[b]);
				};

				while (high - low > InsertionSortThreshold) {
					if (depthLimit == 0) {
						heap_sort_range(arr, low, high, cmpFunc, swapFunc);
						return;
					}
					--depthLimit;

					sort_prepare_pivot_first(arr, low, high, cmpFunc, swapFunc);
					const int pivot = quick_sort_partition_pivot_first(arr, low, high, cmpFunc, swapFunc);
					const int leftSize = pivot - low;
					const int rightSize = high - pivot;

					if (leftSize < rightSize) {
						quick_sort_impl(arr, low, pivot - 1, cmpFunc, depthLimit);
						low = pivot + 1;
					} else {
						quick_sort_impl(arr, pivot + 1, high, cmpFunc, depthLimit);
						high = pivot - 1;
					}
				}

				if (low < high)
					insertion_sort_range(arr, low, high, cmpFunc);
			}

			//! Largest range sorted by a sorting network.
			inline constexpr uint32_t SortNetworkMaxN = 17;
			//! Largest range sorted without introsort, by a sorting network or insertion sort.
			inline constexpr uint32_t SortSmallMaxN = 32;

			//! Compare-exchange pairs of a sorting network for \a N elements, in execution order.
			//! Every network uses the smallest known number of comparators. The unit tests verify each one exhaustively
			//! with the 0-1 principle.
			//! \tparam N Number of elements.
			template <uint32_t N>
			struct sort_network;
			template <>
			struct sort_network<2> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 1}};
			};
			template <>
			struct sort_network<3> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{1, 2}, {0, 2}, {0, 1}};
			};
			template <>
			struct sort_network<4> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 1}, {2, 3}, {0, 2}, {1, 3}, {1, 2}};
			};
			template <>
			struct sort_network<5> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 1}, {3, 4}, {2, 4}, {2, 3}, {1, 4}, {0, 3}, {0, 2}, {1, 3}, {1, 2}};
			};
			template <>
			struct sort_network<6> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{1, 2}, {4, 5}, {0, 2}, {3, 5}, {0, 1}, {3, 4},
																							 {2, 5}, {0, 3}, {1, 4}, {2, 4}, {1, 3}, {2, 3}};
			};
			template <>
			struct sort_network<7> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{1, 2}, {3, 4}, {5, 6}, {0, 2}, {3, 5}, {4, 6}, {0, 1}, {4, 5},
																							 {2, 6}, {0, 4}, {1, 5}, {0, 3}, {2, 5}, {1, 3}, {2, 4}, {2, 3}};
			};
			template <>
			struct sort_network<8> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6},
																							 {5, 7}, {1, 2}, {5, 6}, {0, 4}, {3, 7}, {1, 5}, {2, 6},
																							 {1, 4}, {3, 6}, {2, 4}, {3, 5}, {3, 4}};
			};
			template <>
			struct sort_network<9> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 1}, {3, 4}, {6, 7}, {1, 2}, {4, 5}, {7, 8}, {0, 1}, {3, 4}, {6, 7},
																							 {0, 3}, {3, 6}, {0, 3}, {1, 4}, {4, 7}, {1, 4}, {2, 5}, {5, 8}, {2, 5},
																							 {1, 3}, {5, 7}, {2, 6}, {4, 6}, {2, 4}, {2, 3}, {5, 6}};
			};
			template <>
			struct sort_network<10> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 8}, {1, 9}, {2, 7}, {3, 5}, {4, 6}, {0, 2}, {1, 4}, {5, 8},
																							 {7, 9}, {0, 3}, {2, 4}, {5, 7}, {6, 9}, {0, 1}, {3, 6}, {8, 9},
																							 {1, 5}, {2, 3}, {4, 8}, {6, 7}, {1, 2}, {3, 5}, {4, 6}, {7, 8},
																							 {2, 3}, {4, 5}, {6, 7}, {3, 4}, {5, 6}};
			};
			template <>
			struct sort_network<11> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {
						{0, 9}, {1, 6},	 {2, 4}, {3, 7}, {5, 8}, {0, 1}, {3, 5}, {4, 10}, {6, 9}, {7, 8}, {1, 3}, {2, 5},
						{4, 7}, {8, 10}, {0, 4}, {1, 2}, {3, 7}, {5, 9}, {6, 8}, {0, 1},	{2, 6}, {4, 5}, {7, 8}, {9, 10},
						{2, 4}, {3, 6},	 {5, 7}, {8, 9}, {1, 2}, {3, 4}, {5, 6}, {7, 8},	{2, 3}, {4, 5}, {6, 7}};
			};
			template <>
			struct sort_network<12> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {{0, 8}, {1, 7},	{2, 6}, {3, 11},	{4, 10}, {5, 9},	{0, 1},	 {2, 5},
																							 {3, 4}, {6, 9},	{7, 8}, {10, 11}, {0, 2},	 {1, 6},	{5, 10}, {9, 11},
																							 {0, 3}, {1, 2},	{4, 6}, {5, 7},		{8, 11}, {9, 10}, {1, 4},	 {3, 5},
																							 {6, 8}, {7, 10}, {1, 3}, {2, 5},		{6, 9},	 {8, 10}, {2, 3},	 {4, 5},
																							 {6, 7}, {8, 9},	{4, 6}, {5, 7},		{3, 4},	 {5, 6},	{7, 8}};
			};
			template <>
			struct sort_network<13> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {
						{0, 12}, {1, 10}, {2, 9}, {3, 7},	 {5, 11},	 {6, 8}, {1, 6},	 {2, 3},	{4, 11},	{7, 9}, {8, 10}, {0, 4},
						{1, 2},	 {3, 6},	{7, 8}, {9, 10}, {11, 12}, {4, 6}, {5, 9},	 {8, 11}, {10, 12}, {0, 5}, {3, 8},	 {4, 7},
						{6, 11}, {9, 10}, {0, 1}, {2, 5},	 {6, 9},	 {7, 8}, {10, 11}, {1, 3},	{2, 4},		{5, 6}, {9, 10}, {1, 2},
						{3, 4},	 {5, 7},	{6, 8}, {2, 3},	 {4, 5},	 {6, 7}, {8, 9},	 {3, 4},	{5, 6}};
			};
			template <>
			struct sort_network<14> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {
						{0, 1},		{2, 3},		{4, 5},	 {6, 7},	{8, 9},	 {10, 11}, {12, 13}, {0, 2},	{1, 3},		{4, 8}, {5, 9},
						{10, 12}, {11, 13}, {0, 4},	 {1, 2},	{3, 7},	 {5, 8},	 {6, 10},	 {9, 13}, {11, 12}, {0, 6}, {1, 5},
						{3, 9},		{4, 10},	{7, 13}, {8, 12}, {2, 10}, {3, 11},	 {4, 6},	 {7, 9},	{1, 3},		{2, 8}, {5, 11},
						{6, 7},		{10, 12}, {1, 4},	 {2, 6},	{3, 5},	 {7, 11},	 {8, 10},	 {9, 12}, {2, 4},		{3, 6}, {5, 8},
						{7, 10},	{9, 11},	{3, 4},	 {5, 6},	{7, 8},	 {9, 10},	 {6, 7}};
			};
			template <>
			struct sort_network<15> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {
						{1, 2},		{3, 10}, {4, 14},	 {5, 8},	 {6, 13},	 {7, 12}, {9, 11}, {0, 14},	 {1, 5},	{2, 8},
						{3, 7},		{6, 9},	 {10, 12}, {11, 13}, {0, 7},	 {1, 6},	{2, 9},	 {4, 10},	 {5, 11}, {8, 13},
						{12, 14}, {0, 6},	 {2, 4},	 {3, 5},	 {7, 11},	 {8, 10}, {9, 12}, {13, 14}, {0, 3},	{1, 2},
						{4, 7},		{5, 9},	 {6, 8},	 {10, 11}, {12, 13}, {0, 1},	{2, 3},	 {4, 6},	 {7, 9},	{10, 12},
						{11, 13}, {1, 2},	 {3, 5},	 {8, 10},	 {11, 12}, {3, 4},	{5, 6},	 {7, 8},	 {9, 10}, {2, 3},
						{4, 5},		{6, 7},	 {8, 9},	 {10, 11}, {5, 6},	 {7, 8}};
			};
			template <>
			struct sort_network<16> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {
						{0, 13},	{1, 12},	{2, 15},	{3, 14},	{4, 8},		{5, 6},		{7, 11}, {9, 10},	 {0, 5},	 {1, 7},
						{2, 9},		{3, 4},		{6, 13},	{8, 14},	{10, 15}, {11, 12}, {0, 1},	 {2, 3},	 {4, 5},	 {6, 8},
						{7, 9},		{10, 11}, {12, 13}, {14, 15}, {0, 2},		{1, 3},		{4, 10}, {5, 11},	 {6, 7},	 {8, 9},
						{12, 14}, {13, 15}, {1, 2},		{3, 12},	{4, 6},		{5, 7},		{8, 10}, {9, 11},	 {13, 14}, {1, 4},
						{2, 6},		{5, 8},		{7, 10},	{9, 13},	{11, 14}, {2, 4},		{3, 6},	 {9, 12},	 {11, 13}, {3, 5},
						{6, 8},		{7, 9},		{10, 12}, {3, 4},		{5, 6},		{7, 8},		{9, 10}, {11, 12}, {6, 7},	 {8, 9}};
			};
			template <>
			struct sort_network<17> {
				//! Compare-exchange pairs.
				static constexpr uint8_t pairs[][2] = {
						{0, 11},	{1, 15},	{2, 10},	{3, 5},	 {4, 6},	 {8, 12},	 {9, 16},	 {13, 14}, {0, 6},
						{1, 13},	{2, 8},		{4, 14},	{5, 15}, {7, 11},	 {0, 8},	 {3, 7},	 {4, 9},	 {6, 16},
						{10, 11}, {12, 14}, {0, 2},		{1, 4},	 {5, 6},	 {7, 13},	 {8, 9},	 {10, 12}, {11, 14},
						{15, 16}, {0, 3},		{2, 5},		{6, 11}, {7, 10},	 {9, 13},	 {12, 15}, {14, 16}, {0, 1},
						{3, 4},		{5, 10},	{6, 9},		{7, 8},	 {11, 15}, {13, 14}, {1, 2},	 {3, 7},	 {4, 8},
						{6, 12},	{11, 13}, {14, 15}, {1, 3},	 {2, 7},	 {4, 5},	 {9, 11},	 {10, 12}, {13, 14},
						{2, 3},		{4, 6},		{5, 7},		{8, 10}, {3, 4},	 {6, 8},	 {7, 9},	 {10, 12}, {5, 6},
						{7, 8},		{9, 10},	{11, 12}, {4, 5},	 {6, 7},	 {8, 9},	 {10, 11}, {12, 13}};
			};

			//! Runs the sorting network for \a N elements.
			//! \tparam N Number of elements.
			//! \tparam TCompareExchange Callable that orders the elements at two indices, the lower index first.
			//! \tparam I Indices of the compare-exchange pairs.
			//! \param cex Compare-exchange callable.
			template <uint32_t N, typename TCompareExchange, size_t... I>
			void sort_network_run(TCompareExchange& cex, std::index_sequence<I...>) {
				(cex(sort_network<N>::pairs[I][0], sort_network<N>::pairs[I][1]), ...);
			}

			//! Runs the sorting network for \a n elements, one of \a N through \a Last.
			//! Networks above \a Last are never instantiated.
			//! \tparam N Smallest network size considered.
			//! \tparam Last Largest network size that can be reached.
			//! \tparam TCompareExchange Callable that orders the elements at two indices, the lower index first.
			//! \param n Number of elements. Ranges below \a N are left untouched.
			//! \param cex Compare-exchange callable.
			template <uint32_t N, uint32_t Last, typename TCompareExchange>
			void sort_network_dispatch(uint32_t n, TCompareExchange& cex) {
				if (n == N) {
					constexpr size_t Pairs = sizeof(sort_network<N>::pairs) / sizeof(sort_network<N>::pairs[0]);
					sort_network_run<N>(cex, std::make_index_sequence<Pairs>{});
					return;
				}
				if constexpr (N < Last)
					sort_network_dispatch<N + 1, Last>(n, cex);
			}

			//! True when the in-place sort uses a sorting network for small ranges of \a T.
			//! Only values that fit a machine word and copy trivially qualify: their compare-exchange compiles to two
			//! selects without branches. Insertion sort is faster for anything larger and much cheaper to compile.
			//! \tparam T Element type.
			template <typename T>
			inline constexpr bool sort_uses_network = std::is_trivially_copyable_v<T> && sizeof(T) <= 8;

			//! Compare-exchange of the in-place sorting network. Orders two elements with two selects, without branches.
			//! A named type rather than a lambda, so sorts that differ only in their length bound share one instantiation
			//! of each network.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			template <typename T, typename TCmpFunc>
			struct sort_cex_select {
				//! First element of the range.
				T* beg;
				//! Ordering predicate.
				TCmpFunc& cmpFunc;

				//! Orders the elements at \a lhs and \a rhs.
				//! \param lhs Lower index.
				//! \param rhs Higher index.
				void operator()(uint32_t lhs, uint32_t rhs) const {
					const T a = beg[lhs];
					const T b = beg[rhs];
					const bool swap = cmpFunc(b, a);
					beg[lhs] = swap ? b : a;
					beg[rhs] = swap ? a : b;
				}
			};

			//! Compare-exchange of the sorting network used with a swap callback.
			//! A named type rather than a lambda, so sorts that differ only in their length bound share one instantiation
			//! of each network.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			template <typename T, typename TCmpFunc, typename TSwapFunc>
			struct sort_cex_swap {
				//! First element of the range.
				T* beg;
				//! Ordering predicate.
				TCmpFunc& cmpFunc;
				//! Callback swapping two indices.
				TSwapFunc& swapFunc;

				//! Swaps the elements at \a lhs and \a rhs through the callback when they are out of order.
				//! \param lhs Lower index.
				//! \param rhs Higher index.
				void operator()(uint32_t lhs, uint32_t rhs) const {
					if (cmpFunc(beg[rhs], beg[lhs]))
						swapFunc(lhs, rhs);
				}
			};

			//! Sorts ranges of up to SortSmallMaxN elements in place.
			//! Values qualifying for sort_uses_network use a branchless sorting network up to SortNetworkMaxN
			//! elements. Everything else uses insertion sort.
			//! \tparam MaxN Largest range length the caller can pass. Networks above it are not instantiated.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \param beg Pointer to the first element.
			//! \param n Number of elements.
			//! \param cmpFunc Ordering predicate.
			//! \return True if the range was small enough to be sorted here.
			template <uint32_t MaxN, typename T, typename TCmpFunc>
			bool sort_small(T* beg, uint32_t n, TCmpFunc& cmpFunc) {
				if constexpr (MaxN > SortSmallMaxN) {
					if (n > SortSmallMaxN)
						return false;
				}

				if constexpr (sort_uses_network<T>) {
					constexpr uint32_t Last = MaxN < SortNetworkMaxN ? MaxN : SortNetworkMaxN;
					if constexpr (Last >= 2) {
						if (n <= Last) {
							sort_cex_select<T, TCmpFunc> cex{beg, cmpFunc};
							sort_network_dispatch<2, Last>(n, cex);
							return true;
						}
					}
				}

				T* arr = beg;
				insertion_sort_range(arr, 0, (int)n - 1, cmpFunc);
				return true;
			}

			//! Sorts ranges of up to SortSmallMaxN elements through a swap callback.
			//! Uses a sorting network up to SortNetworkMaxN elements and insertion sort above that.
			//! \tparam MaxN Largest range length the caller can pass. Networks above it are not instantiated.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param beg Pointer to the first element.
			//! \param n Number of elements.
			//! \param cmpFunc Ordering predicate.
			//! \param swapFunc Callback that swaps two indexes, allowing external arrays to stay synchronized.
			//! \return True if the range was small enough to be sorted here.
			template <uint32_t MaxN, typename T, typename TCmpFunc, typename TSwapFunc>
			bool sort_small(T* beg, uint32_t n, TCmpFunc& cmpFunc, TSwapFunc& swapFunc) {
				if constexpr (MaxN > SortSmallMaxN) {
					if (n > SortSmallMaxN)
						return false;
				}

				constexpr uint32_t Last = MaxN < SortNetworkMaxN ? MaxN : SortNetworkMaxN;
				if constexpr (Last >= 2) {
					if (n <= Last) {
						sort_cex_swap<T, TCmpFunc, TSwapFunc> cex{beg, cmpFunc, swapFunc};
						sort_network_dispatch<2, Last>(n, cex);
						return true;
					}
				}

				insertion_sort_range(beg, 0, (int)n - 1, cmpFunc, swapFunc);
				return true;
			}
		} // namespace detail
		//! \endcond

		//! Forward declaration for the custom-swap quicksort overload.
		template <typename Container, typename TCmpFunc, typename TSwapFunc>
		void quick_sort(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc);

		//! Recursively quick-sorts the index range [`low`, `high`] in \a arr.
		//! \tparam Container Container type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \param arr Container to sort.
		//! \param low First index in the range.
		//! \param high Last index in the range.
		//! \param cmpFunc Ordering predicate.
		template <typename Container, typename TCmpFunc>
		void quick_sort(Container& arr, int low, int high, TCmpFunc cmpFunc) {
			if (low >= high)
				return;
			detail::quick_sort_impl(arr, low, high, cmpFunc, detail::sort_depth_limit((uint32_t)(high - low + 1)));
		}

		//! Recursively quick-sorts the index range [`low`, `high`] in \a arr using a custom swap callback.
		//! \tparam Container Container type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \tparam TSwapFunc Swap callback type.
		//! \param arr Container to sort.
		//! \param low First index in the range.
		//! \param high Last index in the range.
		//! \param cmpFunc Ordering predicate.
		//! \param swapFunc Callback performing the actual swap.
		template <typename Container, typename TCmpFunc, typename TSwapFunc>
		void quick_sort(Container& arr, int low, int high, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
			if (low >= high)
				return;
			detail::quick_sort_impl(arr, low, high, cmpFunc, swapFunc, detail::sort_depth_limit((uint32_t)(high - low + 1)));
		}

		namespace detail {
			//! Sorts [`beg`, `end`) in place. Ranges are never longer than \a MaxN.
			//! \tparam MaxN Upper bound on the range length, see sort_small().
			//! \tparam T Element type.
			//! \tparam TCmpFunc Comparison functor type.
			//! \param beg Pointer to first element.
			//! \param end Pointer to one-past-last element.
			//! \param cmpFunc Comparison function.
			template <uint32_t MaxN, typename T, typename TCmpFunc>
			void sort_bounded(T* beg, T* end, TCmpFunc cmpFunc) {
				const auto n = (uint32_t)(end - beg);
				if (try_sorted_or_reversed(beg, n, cmpFunc, [beg](uint32_t lhs, uint32_t rhs) {
							core::swap(beg[lhs], beg[rhs]);
						}))
					return;
				if (sort_small<MaxN>(beg, n, cmpFunc))
					return;

				if constexpr (MaxN > SortSmallMaxN)
					core::quick_sort(beg, 0, (int)n - 1, cmpFunc);
			}

			//! Sorts [`beg`, `end`) with a swap callback. Ranges are never longer than \a MaxN.
			//! \tparam MaxN Upper bound on the range length, see sort_small().
			//! \tparam T Element type.
			//! \tparam TCmpFunc Comparison functor type.
			//! \tparam TSwapFunc Swap callback type.
			//! \param beg Pointer to first element.
			//! \param end Pointer to one-past-last element.
			//! \param cmpFunc Comparison function.
			//! \param swapFunc Swap callback.
			template <uint32_t MaxN, typename T, typename TCmpFunc, typename TSwapFunc>
			void sort_bounded(T* beg, T* end, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
				const auto n = (uint32_t)(end - beg);
				if (try_sorted_or_reversed(beg, n, cmpFunc, swapFunc))
					return;
				if (sort_small<MaxN>(beg, n, cmpFunc, swapFunc))
					return;

				if constexpr (MaxN > SortSmallMaxN)
					core::quick_sort(beg, 0, (int)n - 1, cmpFunc, swapFunc);
			}
		} // namespace detail

		//! Sorts a range of elements in place.
		//! Up to 17 trivially copyable values of at most 8 bytes are sorted by a branchless sorting network.
		//! Other ranges of up to 32 elements use insertion sort. Larger ranges use introsort-style quicksort with
		//! heapsort fallback.
		//! \tparam MaxN Largest range length this call can receive. Pass the capacity when sorting a fixed-size buffer
		//!              so only the code it can reach is instantiated. Unbounded by default.
		//! \tparam T Element type
		//! \tparam TCmpFunc Functor type for comparison: bool cmpFunc(i, j)
		//! \param beg Pointer to first element
		//! \param end Pointer to one-past-last element
		//! \param cmpFunc Comparison function
		template <uint32_t MaxN = (uint32_t)-1, typename T, typename TCmpFunc>
		void sort(T* beg, T* end, TCmpFunc cmpFunc) {
			GAIA_ASSERT((uintptr_t)(end - beg) <= MaxN);
			detail::sort_bounded<MaxN>(beg, end, cmpFunc);
		}

		//! Sorts all elements in \a c using \a cmpFunc.
		//! \tparam C Container type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \param c Container to sort.
		//! \param cmpFunc Ordering predicate.
		template <typename C, typename TCmpFunc>
		void sort(C& c, TCmpFunc cmpFunc) {
			constexpr uint32_t Cap = fixed_capacity<std::remove_cv_t<C>>::value;
			detail::sort_bounded<Cap != 0 ? Cap : (uint32_t)-1>(c.begin(), c.end(), cmpFunc);
		}

		//! Sorts a range of elements given a comparison function \a cmpFunc.
		//! If \a cmpFunc returns true it performs \a swapFunc which can perform the sorting.
		//! Sorting networks are used up to 17 elements. Insertion sort is used up to 32 elements.
		//! For larger ranges, introsort-style quicksort is used with heapsort fallback.
		//! Use when it is necessary to sort multiple arrays at once.
		//! \tparam MaxN Largest range length this call can receive. Pass the capacity when sorting a fixed-size buffer
		//!              so only the sorting networks it can reach are instantiated. Unbounded by default.
		//! \tparam T Element type
		//! \tparam TCmpFunc Functor type for comparison: bool cmpFunc(i, j)
		//! \tparam TSwapFunc Functor type for swapping: void swapFunc(i, j)
		//! \param beg Pointer to first element
		//! \param end Pointer to one-past-last element
		//! \param cmpFunc Comparison function
		//! \param swapFunc Sorting function
		template <uint32_t MaxN = (uint32_t)-1, typename T, typename TCmpFunc, typename TSwapFunc>
		void sort(T* beg, T* end, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
			GAIA_ASSERT((uintptr_t)(end - beg) <= MaxN);
			detail::sort_bounded<MaxN>(beg, end, cmpFunc, swapFunc);
		}

		//! Sorts all elements in \a c using \a cmpFunc and a custom swap callback.
		//! \tparam C Container type.
		//! \tparam TCmpFunc Comparison functor type.
		//! \tparam TSwapFunc Swap callback type.
		//! \param c Container to sort.
		//! \param cmpFunc Ordering predicate.
		//! \param swapFunc Callback performing the actual swap.
		template <typename C, typename TCmpFunc, typename TSwapFunc>
		void sort(C& c, TCmpFunc cmpFunc, TSwapFunc swapFunc) {
			constexpr uint32_t Cap = fixed_capacity<std::remove_cv_t<C>>::value;
			detail::sort_bounded<Cap != 0 ? Cap : (uint32_t)-1>(c.begin(), c.end(), cmpFunc, swapFunc);
		}

		//----------------------------------------------------------------------
		// Binary heap algorithms (hole-shifting sift-up + Floyd bottom-up sift-down)
		//----------------------------------------------------------------------

		//! \cond INTERNAL
		namespace detail {
			//! Bounds for a binary-heap sift-down operation.
			struct HeapSiftRange {
				//! Root index of the subtree being restored.
				size_t rootIdx;
				//! Total number of elements in the heap.
				size_t len;
			};

			//! Sifts \a val upward from \a range.len (starting hole) toward \a range.rootIdx using single-move hole shifting.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate: true when first operand has lower priority.
			//! \param pData Contiguous heap storage.
			//! \param range Subtree root (`rootIdx`) and starting hole index (`len`).
			//! \param val Element being placed into the heap.
			//! \param cmpFunc Priority comparator.
			template <typename T, typename TCmpFunc>
			GAIA_FORCEINLINE void heap_sift_up_hole(T* pData, HeapSiftRange range, T&& val, TCmpFunc cmpFunc) {
				size_t hole = range.len;
				const size_t topIdx = range.rootIdx;
				while (hole > topIdx) {
					const size_t parent = (hole - 1U) >> 1;
					if (!cmpFunc(pData[parent], val))
						break;
					pData[hole] = GAIA_MOV(pData[parent]);
					hole = parent;
				}
				pData[hole] = GAIA_MOV(val);
			}

			//! Restores the binary-heap invariant at \a range.rootIdx using top-down hole shifting.
			//! Optimal for make_heap() where many interior nodes already satisfy the heap property and exit with zero moves.
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate: true when first operand has lower priority.
			//! \param pData Contiguous heap storage.
			//! \param range Subtree root and total heap length (must have `len >= 2`).
			//! \param cmpFunc Priority comparator.
			template <typename T, typename TCmpFunc>
			GAIA_FORCEINLINE void heap_sift_down_top_down(T* pData, HeapSiftRange range, TCmpFunc cmpFunc) {
				const size_t len = range.len;
				const size_t twoChildLimit = (len - 1U) >> 1;
				size_t hole = range.rootIdx;

				// Fast exit when the root is already >= its children (avoids moving the root at all).
				size_t child = (hole << 1) + 1U;
				if (hole < twoChildLimit) {
					const size_t right = child + 1U;
					child = cmpFunc(pData[child], pData[right]) ? right : child;
				}
				if (!cmpFunc(pData[hole], pData[child]))
					return;

				T val = GAIA_MOV(pData[hole]);
				pData[hole] = GAIA_MOV(pData[child]);
				hole = child;

				while (hole < twoChildLimit) {
					const size_t left = (hole << 1) + 1U;
					const size_t right = left + 1U;
					const size_t best = cmpFunc(pData[left], pData[right]) ? right : left;
					if (!cmpFunc(val, pData[best])) {
						pData[hole] = GAIA_MOV(val);
						return;
					}
					pData[hole] = GAIA_MOV(pData[best]);
					hole = best;
				}
				if ((len & 1U) == 0U && hole == ((len - 2U) >> 1)) {
					const size_t left = (hole << 1) + 1U;
					if (cmpFunc(val, pData[left])) {
						pData[hole] = GAIA_MOV(pData[left]);
						hole = left;
					}
				}
				pData[hole] = GAIA_MOV(val);
			}

			//! Restores the binary-heap invariant at root 0 using Floyd's bottom-up sift-down.
			//! Optimal for pop_heap() because the displaced leaf element almost always settles near the bottom,
			//! cutting comparisons roughly in half (one branchless child comparison per level down).
			//! \tparam T Element type.
			//! \tparam TCmpFunc Strict weak ordering predicate: true when first operand has lower priority.
			//! \param pData Contiguous heap storage.
			//! \param len Remaining heap length after extracting the root (must be >= 2).
			//! \param val Displaced tail element being reinserted.
			//! \param cmpFunc Priority comparator.
			template <typename T, typename TCmpFunc>
			GAIA_FORCEINLINE void heap_sift_down_bottom_up(T* pData, size_t len, T&& val, TCmpFunc cmpFunc) {
				const size_t twoChildLimit = (len - 1U) >> 1;
				size_t hole = 0U;
				while (hole < twoChildLimit) {
					const size_t left = (hole << 1) + 1U;
					const size_t right = left + 1U;
					const size_t best = cmpFunc(pData[left], pData[right]) ? right : left;
					pData[hole] = GAIA_MOV(pData[best]);
					hole = best;
				}
				if ((len & 1U) == 0U && hole == ((len - 2U) >> 1)) {
					const size_t left = (hole << 1) + 1U;
					pData[hole] = GAIA_MOV(pData[left]);
					hole = left;
				}
				heap_sift_up_hole(pData, HeapSiftRange{0U, hole}, GAIA_MOV(val), cmpFunc);
			}
		} // namespace detail
		//! \endcond

		//! Inserts the last element of `[pData, pData + cnt)` into the binary max-heap `[pData, pData + cnt - 1)`.
		//! Uses single-move hole shifting for O(log N) comparisons and at most log2(N) + 2 moves.
		//! \tparam T Element type.
		//! \tparam TCmpFunc Strict weak ordering predicate: true when \a lhs has lower priority than \a rhs.
		//! \param pData Contiguous heap storage.
		//! \param cnt Total element count including the newly appended tail element.
		//! \param cmpFunc Ordering predicate.
		template <typename T, typename TCmpFunc>
		GAIA_FORCEINLINE void push_heap(T* pData, size_t cnt, TCmpFunc cmpFunc) {
			if GAIA_UNLIKELY (cnt <= 1U)
				return;
			GAIA_ASSERT(pData != nullptr);
			const size_t tailIdx = cnt - 1U;
			const size_t parent = (tailIdx - 1U) >> 1;
			if (!cmpFunc(pData[parent], pData[tailIdx]))
				return;
			T val = GAIA_MOV(pData[tailIdx]);
			pData[tailIdx] = GAIA_MOV(pData[parent]);
			detail::heap_sift_up_hole(pData, detail::HeapSiftRange{0U, parent}, GAIA_MOV(val), cmpFunc);
		}

		//! Inserts the last element of \a c into the binary max-heap formed by the preceding elements.
		//! \tparam C Contiguous Gaia container exposing `data()` and `size()`.
		//! \tparam TCmpFunc Strict weak ordering predicate.
		//! \param c Container holding the heap plus the newly appended element at `c.back()`.
		//! \param cmpFunc Ordering predicate.
		template <typename C, typename TCmpFunc>
		GAIA_FORCEINLINE void push_heap(C& c, TCmpFunc cmpFunc) {
			push_heap(c.data(), c.size(), cmpFunc);
		}

		//! Moves the highest-priority root element of `[pData, pData + cnt)` to `pData[cnt - 1]` and restores
		//! the binary max-heap invariant on `[pData, pData + cnt - 1)` using Floyd's bottom-up sift-down.
		//! \tparam T Element type.
		//! \tparam TCmpFunc Strict weak ordering predicate: true when \a lhs has lower priority than \a rhs.
		//! \param pData Contiguous heap storage.
		//! \param cnt Element count before removal.
		//! \param cmpFunc Ordering predicate.
		template <typename T, typename TCmpFunc>
		GAIA_FORCEINLINE void pop_heap(T* pData, size_t cnt, TCmpFunc cmpFunc) {
			if GAIA_UNLIKELY (cnt <= 1U)
				return;
			GAIA_ASSERT(pData != nullptr);
			const size_t newLen = cnt - 1U;
			if GAIA_UNLIKELY (newLen == 1U) {
				core::swap(pData[0], pData[1]);
				return;
			}
			T tail = GAIA_MOV(pData[newLen]);
			pData[newLen] = GAIA_MOV(pData[0]);
			detail::heap_sift_down_bottom_up(pData, newLen, GAIA_MOV(tail), cmpFunc);
		}

		//! Moves the root element of \a c to `c.back()` and restores the heap on the preceding elements.
		//! \tparam C Contiguous Gaia container exposing `data()` and `size()`.
		//! \tparam TCmpFunc Strict weak ordering predicate.
		//! \param c Container holding the heap.
		//! \param cmpFunc Ordering predicate.
		template <typename C, typename TCmpFunc>
		GAIA_FORCEINLINE void pop_heap(C& c, TCmpFunc cmpFunc) {
			pop_heap(c.data(), c.size(), cmpFunc);
		}

		//! Establishes a binary max-heap over `[pData, pData + cnt)` in O(N) time.
		//! \tparam T Element type.
		//! \tparam TCmpFunc Strict weak ordering predicate: true when \a lhs has lower priority than \a rhs.
		//! \param pData Contiguous storage to heapify.
		//! \param cnt Number of elements in \a pData.
		//! \param cmpFunc Ordering predicate.
		template <typename T, typename TCmpFunc>
		GAIA_FORCEINLINE void make_heap(T* pData, size_t cnt, TCmpFunc cmpFunc) {
			if GAIA_UNLIKELY (cnt <= 1U)
				return;
			GAIA_ASSERT(pData != nullptr);
			for (size_t idx = cnt >> 1; idx > 0U;) {
				--idx;
				detail::heap_sift_down_top_down(pData, detail::HeapSiftRange{idx, cnt}, cmpFunc);
			}
		}

		//! Establishes a binary max-heap over all elements of \a c in O(N) time.
		//! \tparam C Contiguous Gaia container exposing `data()` and `size()`.
		//! \tparam TCmpFunc Strict weak ordering predicate.
		//! \param c Container to heapify.
		//! \param cmpFunc Ordering predicate.
		template <typename C, typename TCmpFunc>
		GAIA_FORCEINLINE void make_heap(C& c, TCmpFunc cmpFunc) {
			make_heap(c.data(), c.size(), cmpFunc);
		}
	} // namespace core
} // namespace gaia
