#pragma once
#include "gaia/config/config.h"

#include <tuple>
#include <type_traits>
#include <utility>

#include "gaia/core/type_traits.h"

namespace gaia {
	namespace meta {

		GAIA_MSVC_WARNING_PUSH()
		// Fix for MSVC bug:
		// ...
		// template <DataLayout TDataLayout, typename ValueType>
		// struct data_view_policy_soa {
		//		static_assert(std::is_copy_assignable_v<ValueType>);
		//		using TTuple = decltype(meta::struct_to_tuple(std::declval<ValueType>())); << unreachable code
		// ...
		GAIA_MSVC_WARNING_DISABLE(4702) // unreachable code

		//! \cond INTERNAL
		namespace detail {
			// Check if type T is constructible via T{Args...}
			struct any_type {
				template <typename T>
				constexpr operator T(); // non explicit
			};

			template <typename T, typename... TArgs>
			decltype((void)T{std::declval<TArgs>()...}, std::true_type{}) is_braces_constructible(int);

			template <typename, typename...>
			std::false_type is_braces_constructible(...);

			template <typename T, typename... TArgs>
			using is_braces_constructible_t = decltype(detail::is_braces_constructible<T, TArgs...>(0));

			// Tests aggregate initialization with N empty braced-init-lists `{}`.
			// Explicit braces prevent brace elision across C-array and nested aggregate members,
			// work for empty and non-movable default-constructible members, and avoid instantiating
			// any_type conversion operators.
			template <typename T, size_t N, typename = void>
			struct is_empty_brace_constructible: std::false_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 0>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 1, std::void_t<decltype((void)T{{}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 2, std::void_t<decltype((void)T{{}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 3, std::void_t<decltype((void)T{{}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 4, std::void_t<decltype((void)T{{}, {}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 5, std::void_t<decltype((void)T{{}, {}, {}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 6, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 7, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 8, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 9, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<T, 10, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<
					T, 11, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<
					T, 12, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<
					T, 13, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>: std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<
					T, 14, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<
					T, 15, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_brace_constructible<
					T, 16, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}})>>:
					std::true_type {};

			template <typename T, int Lo, int Hi>
			constexpr int search_max_empty_brace() noexcept {
				if constexpr (Lo >= Hi) {
					return Lo;
				} else {
					constexpr int Mid = (Lo + Hi + 1) / 2;
					if constexpr (is_empty_brace_constructible<T, (size_t)Mid>::value)
						return search_max_empty_brace<T, Mid, Hi>();
					else
						return search_max_empty_brace<T, Lo, Mid - 1>();
				}
			}

			GAIA_CLANG_WARNING_PUSH()
			GAIA_CLANG_WARNING_DISABLE("-Wmissing-braces")
			GAIA_CLANG_WARNING_DISABLE("-Wmissing-field-initializers")
			GAIA_GCC_WARNING_PUSH()
			GAIA_GCC_WARNING_DISABLE("-Wmissing-braces")
			GAIA_GCC_WARNING_DISABLE("-Wmissing-field-initializers")

			// Disambiguated braced-init probes: separating class/union conversions from scalar/pointer/enum
			// conversions prevents standard C++ ambiguity when copy-list-initializing a member with a
			// single-argument converting constructor (e.g. T(int) vs T(T&&)) inside `{ ... }`.
			struct any_class {
				template <
						typename U,
						typename = std::enable_if_t<std::is_class_v<core::raw_t<U>> || std::is_union_v<core::raw_t<U>>>>
				constexpr operator U();
			};

			struct any_scalar {
				template <
						typename U,
						typename = std::enable_if_t<!std::is_class_v<core::raw_t<U>> && !std::is_union_v<core::raw_t<U>>>>
				constexpr operator U();
			};

			// Tests aggregate initialization with N empty braced-init-lists `{}` followed by one `any_type`.
			// Detects default-constructible aggregates whose later members have default member initializers
			// for non-`{}`-constructible types without triggering copy-list-init ambiguity.
			template <typename T, size_t N, typename = void>
			struct is_empty_then_any: std::false_type {};
			template <typename T>
			struct is_empty_then_any<T, 1, std::void_t<decltype((void)T{{}, std::declval<any_type>()})>>: std::true_type {};
			template <typename T>
			struct is_empty_then_any<T, 2, std::void_t<decltype((void)T{{}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<T, 3, std::void_t<decltype((void)T{{}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<T, 4, std::void_t<decltype((void)T{{}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<T, 5, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<T, 6, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 7, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 8, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 9, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 10, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 11, std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 12,
					std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 13,
					std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 14,
					std::void_t<decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};
			template <typename T>
			struct is_empty_then_any<
					T, 15,
					std::void_t<
							decltype((void)T{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, std::declval<any_type>()})>>:
					std::true_type {};

			template <typename... Ts>
			struct type_list {};

			template <size_t>
			using any_for_idx = any_type;

			template <typename T, typename PrefixList, typename TailSeq, typename = void>
			struct is_braced_prefix_with_tail: std::false_type {};
			template <typename T, typename... Prefix, size_t... TailIs>
			struct is_braced_prefix_with_tail<
					T, type_list<Prefix...>, std::index_sequence<TailIs...>,
					std::void_t<decltype((void)T{{std::declval<Prefix>()}..., std::declval<any_for_idx<TailIs>>()...})>>:
					std::true_type {};

			template <typename T, typename NextList, size_t TailCnt, size_t MaxTail>
			constexpr bool can_init_braced_with_any_tail() noexcept {
				if constexpr (is_braced_prefix_with_tail<T, NextList, std::make_index_sequence<TailCnt>>::value)
					return true;
				else if constexpr (TailCnt < MaxTail)
					return can_init_braced_with_any_tail<T, NextList, TailCnt + 1, MaxTail>();
				else
					return false;
			}

			template <typename T, int MaxSupported, typename... Prefix>
			constexpr int detect_braced_tagged_count() noexcept {
				constexpr int Depth = (int)sizeof...(Prefix);
				if constexpr (Depth > MaxSupported) {
					return Depth;
				} else {
					// Once T{{Prefix}...} is valid, every remaining member (if any) is default-initializable,
					// so no trailing unbraced any_type padding is needed to probe the next slot.
					constexpr bool PrefixComplete =
							is_braced_prefix_with_tail<T, type_list<Prefix...>, std::index_sequence<>>::value;
					constexpr size_t MaxTail = PrefixComplete ? 0 : (size_t)(MaxSupported - Depth);

					if constexpr (can_init_braced_with_any_tail<T, type_list<Prefix..., any_class>, 0, MaxTail>()) {
						return detect_braced_tagged_count<T, MaxSupported, Prefix..., any_class>();
					} else if constexpr (can_init_braced_with_any_tail<T, type_list<Prefix..., any_scalar>, 0, MaxTail>()) {
						return detect_braced_tagged_count<T, MaxSupported, Prefix..., any_scalar>();
					} else if constexpr (is_braced_prefix_with_tail<T, type_list<Prefix...>, std::index_sequence<0>>::value) {
						// Another member exists but failed both braced probes (e.g. a class with a
						// 1-arg converting constructor from another class). Fall back to flat probing.
						return 0;
					} else {
						return PrefixComplete ? Depth : 0;
					}
				}
			}

			template <typename T, typename Seq, typename = void>
			struct is_flat_any_seq: std::false_type {};
			template <typename T, size_t... Is>
			struct is_flat_any_seq<
					T, std::index_sequence<Is...>, std::void_t<decltype((void)T{std::declval<any_for_idx<Is>>()...})>>:
					std::true_type {};

			template <typename T, size_t N>
			struct is_flat_any: is_flat_any_seq<T, std::make_index_sequence<N>> {};

			template <typename T, template <typename, size_t> class Pred, int N>
			constexpr int detect_linear_count() noexcept {
				if constexpr (N <= 0)
					return 0;
				else if constexpr (Pred<T, (size_t)N>::value)
					return N;
				else
					return detect_linear_count<T, Pred, N - 1>();
			}

			template <typename T>
			constexpr int detect_struct_member_count_fallback() noexcept {
				constexpr int MaxSupported = 15;
				constexpr int nBraced = detect_braced_tagged_count<T, MaxSupported>();
				if constexpr (nBraced > MaxSupported) {
					return -1;
				} else if constexpr (nBraced > 0) {
					return nBraced;
				} else {
					constexpr int nFlat = detect_linear_count<T, is_flat_any, MaxSupported + 1>();
					return (nFlat <= 0 || nFlat > MaxSupported) ? -1 : nFlat;
				}
			}

			template <typename T>
			constexpr int detect_struct_member_count() noexcept {
				if constexpr (std::is_empty_v<T>) {
					return 0;
				} else {
					constexpr int MaxSupported = 15;
					// Fast path for default-constructible aggregates: binary search with `{}` takes
					// 4-5 probes, avoids brace elision, and instantiates zero conversion operators.
					if constexpr (std::is_default_constructible_v<T>) {
						constexpr int nEmpty = search_max_empty_brace<T, 0, MaxSupported + 1>();
						if constexpr (nEmpty > MaxSupported)
							return -1;
						else if constexpr (nEmpty > 0) {
							// Guard against default-constructible aggregates whose later members have default member
							// initializers (non-default-constructible) or explicit default constructors, where `{}` stops early.
							if constexpr (is_empty_then_any<T, (size_t)nEmpty>::value)
								return detect_struct_member_count_fallback<T>();
							else
								return nEmpty;
						} else
							return detect_struct_member_count_fallback<T>();
					} else {
						return detect_struct_member_count_fallback<T>();
					}
				}
			}

			template <typename T>
			inline constexpr int struct_member_count_v = detect_struct_member_count<T>();

			GAIA_GCC_WARNING_POP()
			GAIA_CLANG_WARNING_POP()
		} // namespace detail
		//! \endcond

		//----------------------------------------------------------------------
		// Tuple to struct conversion
		//----------------------------------------------------------------------

		//! Constructs an aggregate from tuple elements selected by an index sequence.
		//! \tparam S Aggregate type to construct.
		//! \tparam Is Tuple element indices.
		//! \tparam Tuple Tuple type.
		//! \param tup Tuple supplying the aggregate members.
		//! \return Aggregate initialized from the selected tuple elements.
		template <typename S, size_t... Is, typename Tuple>
		GAIA_NODISCARD S tuple_to_struct(std::index_sequence<Is...> /*no_name*/, Tuple&& tup) {
			return {std::get<Is>(GAIA_FWD(tup))...};
		}

		//! Constructs an aggregate from every element of a tuple.
		//! \tparam S Aggregate type to construct.
		//! \tparam Tuple Tuple type.
		//! \param tup Tuple supplying the aggregate members.
		//! \return Aggregate initialized from all tuple elements.
		template <typename S, typename Tuple>
		GAIA_NODISCARD S tuple_to_struct(Tuple&& tup) {
			using T = std::remove_reference_t<Tuple>;

			return tuple_to_struct<S>(std::make_index_sequence<std::tuple_size<T>{}>{}, GAIA_FWD(tup));
		}

		//----------------------------------------------------------------------
		// Struct to tuple conversion
		//----------------------------------------------------------------------

		//! The number of bits necessary to fit the maximum supported number of members in a struct
		static constexpr uint32_t StructToTupleMaxTypes_Bits = 4;
		//! Maximum aggregate member count supported by the reflection helpers.
		static constexpr uint32_t StructToTupleMaxTypes = (1 << StructToTupleMaxTypes_Bits) - 1;

		//! Converts a struct to a tuple. The struct must support brace-initialization
		//! \tparam T Aggregate type.
		//! \param object Aggregate to decompose.
		//! \return Tuple containing decayed values of the aggregate members.
		template <typename T>
		auto struct_to_tuple(T&& object) {
			using type = core::raw_t<T>;
			constexpr int Count = detail::struct_member_count_v<type>;

			if constexpr (Count == 0) {
				return std::make_tuple();
			} else if constexpr (Count == 15) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15);
			} else if constexpr (Count == 14) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14);
			} else if constexpr (Count == 13) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13);
			} else if constexpr (Count == 12) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12);
			} else if constexpr (Count == 11) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11);
			} else if constexpr (Count == 10) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10);
			} else if constexpr (Count == 9) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8, p9);
			} else if constexpr (Count == 8) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7, p8);
			} else if constexpr (Count == 7) {
				auto&& [p1, p2, p3, p4, p5, p6, p7] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6, p7);
			} else if constexpr (Count == 6) {
				auto&& [p1, p2, p3, p4, p5, p6] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5, p6);
			} else if constexpr (Count == 5) {
				auto&& [p1, p2, p3, p4, p5] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4, p5);
			} else if constexpr (Count == 4) {
				auto&& [p1, p2, p3, p4] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3, p4);
			} else if constexpr (Count == 3) {
				auto&& [p1, p2, p3] = GAIA_FWD(object);
				return std::make_tuple(p1, p2, p3);
			} else if constexpr (Count == 2) {
				auto&& [p1, p2] = GAIA_FWD(object);
				return std::make_tuple(p1, p2);
			} else if constexpr (Count == 1) {
				auto&& [p1] = GAIA_FWD(object);
				return std::make_tuple(p1);
			} else {
				static_assert(Count >= 0, "Unsupported number of members");
			}
		}

		//----------------------------------------------------------------------
		// Struct member inspection
		//----------------------------------------------------------------------

		//! Returns the supported aggregate member count.
		//! \tparam T Aggregate type to inspect.
		//! \return Number of direct members in T (0..StructToTupleMaxTypes), or -1 if unsupported.
		template <typename T>
		GAIA_NODISCARD constexpr int struct_member_count() noexcept {
			using type = core::raw_t<T>;
			constexpr int Count = detail::struct_member_count_v<type>;
			if constexpr (Count < 0)
				GAIA_ASSERT2(false, "Unsupported number of members");
			return Count;
		}

		//! Invokes a visitor with every aggregate member as an argument.
		//! \tparam T Aggregate type.
		//! \tparam Func Visitor type.
		//! \param object Aggregate whose members are visited.
		//! \param visitor Callable receiving the aggregate members.
		//! \return The visitor result when the aggregate is non-empty. Otherwise returns void.
		template <typename T, typename Func>
		auto each_member(T&& object, Func&& visitor) {
			using type = core::raw_t<T>;
			constexpr int Count = detail::struct_member_count_v<type>;

			if constexpr (Count == 0) {
				visitor();
			} else if constexpr (Count == 15) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15);
			} else if constexpr (Count == 14) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14);
			} else if constexpr (Count == 13) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13);
			} else if constexpr (Count == 12) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12);
			} else if constexpr (Count == 11) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11);
			} else if constexpr (Count == 10) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9, p10] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9, p10);
			} else if constexpr (Count == 9) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8, p9] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8, p9);
			} else if constexpr (Count == 8) {
				auto&& [p1, p2, p3, p4, p5, p6, p7, p8] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7, p8);
			} else if constexpr (Count == 7) {
				auto&& [p1, p2, p3, p4, p5, p6, p7] = object;
				return visitor(p1, p2, p3, p4, p5, p6, p7);
			} else if constexpr (Count == 6) {
				auto&& [p1, p2, p3, p4, p5, p6] = object;
				return visitor(p1, p2, p3, p4, p5, p6);
			} else if constexpr (Count == 5) {
				auto&& [p1, p2, p3, p4, p5] = object;
				return visitor(p1, p2, p3, p4, p5);
			} else if constexpr (Count == 4) {
				auto&& [p1, p2, p3, p4] = object;
				return visitor(p1, p2, p3, p4);
			} else if constexpr (Count == 3) {
				auto&& [p1, p2, p3] = object;
				return visitor(p1, p2, p3);
			} else if constexpr (Count == 2) {
				auto&& [p1, p2] = object;
				return visitor(p1, p2);
			} else if constexpr (Count == 1) {
				auto&& [p1] = object;
				return visitor(p1);
			} else {
				static_assert(Count >= 0, "Unsupported number of members");
			}
		}

		GAIA_MSVC_WARNING_POP() // C4702
	} // namespace meta
} // namespace gaia
