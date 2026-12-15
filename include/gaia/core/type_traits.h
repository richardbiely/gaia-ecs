#pragma once
#include "gaia/config/config.h"

#include <cstddef>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <utility>

namespace gaia {
	namespace core {
		//! Compile-time capacity of a container that can never grow. Zero for containers that can.
		//! Fixed-capacity containers specialize this so algorithms skip code for sizes they can never hold,
		//! e.g. sort() only instantiates the sorting networks and the introsort path this capacity can reach.
		//! \tparam C Container type.
		template <typename C>
		struct fixed_capacity: std::integral_constant<uint32_t, 0> {};

		//! \cond INTERNAL
		namespace detail {
			//! Removes reference and pointer qualifiers for internal type traits.
			//! \tparam T Type to normalize.
			template <class T>
			struct rem_rp {
				//! Type after removing reference and pointer qualifiers.
				using type = std::remove_reference_t<std::remove_pointer_t<T>>;
			};

			//! Detects mutable pointer or reference types for internal forwarding traits.
			//! \tparam T Type to inspect.
			template <typename T>
			struct is_mut:
					std::bool_constant<
							!std::is_const_v<typename rem_rp<T>::type> &&
							(std::is_pointer<T>::value || std::is_reference<T>::value)> {};

			//! False branch for incomplete-type detection.
			//! \tparam Type Type being inspected.
			//! \tparam SizeProbe SFINAE parameter used by the complete-type specialization.
			template <typename Type, typename SizeProbe = size_t>
			struct is_complete: std::false_type {};

			//! True branch for complete-type detection.
			//! \tparam T Type whose size can be evaluated.
			template <typename T>
			struct is_complete<T, decltype(sizeof(T))>: std::true_type {};

			//! Returns the size of a mutable container exposing `size()`.
			//! \tparam C Container type.
			//! \param c Container to inspect.
			//! \return Number of elements reported by the container.
			template <typename C>
			constexpr auto size(C& c) noexcept -> decltype(c.size()) {
				return c.size();
			}
			//! Returns the size of a const container exposing `size()`.
			//! \tparam C Container type.
			//! \param c Container to inspect.
			//! \return Number of elements reported by the container.
			template <typename C>
			constexpr auto size(const C& c) noexcept -> decltype(c.size()) {
				return c.size();
			}
			//! Returns the compile-time size of a C array.
			//! \tparam T Array element type.
			//! \tparam N Number of elements in the array.
			//! \return Number of elements in the array.
			template <typename T, auto N>
			constexpr auto size(const T (&)[N]) noexcept {
				return N;
			}

			//! Returns the mutable data pointer of a container exposing `data()`.
			//! \tparam C Container type.
			//! \param c Container to inspect.
			//! \return Pointer returned by the container.
			template <typename C>
			constexpr auto data(C& c) noexcept -> decltype(c.data()) {
				return c.data();
			}
			//! Returns the const data pointer of a container exposing `data()`.
			//! \tparam C Container type.
			//! \param c Container to inspect.
			//! \return Pointer returned by the container.
			template <typename C>
			constexpr auto data(const C& c) noexcept -> decltype(c.data()) {
				return c.data();
			}
			//! Returns a mutable pointer to the first element of a C array.
			//! \tparam T Array element type.
			//! \tparam N Number of elements in the array.
			//! \param array Array to inspect.
			//! \return Pointer to the first element.
			template <typename T, auto N>
			constexpr T* data(T (&array)[N]) noexcept {
				return array;
			}
		} // namespace detail
		//! \endcond

		//! Removes both reference and pointer qualifiers from \a T.
		//! \tparam T Type to normalize.
		template <typename T>
		using rem_rp_t = typename detail::rem_rp<T>::type;

		//! Removes cv-qualifiers and reference qualifiers from \a T without decaying arrays or stripping pointers.
		//! \tparam T Type to normalize.
		template <typename T>
		using rem_cvref_t = std::remove_cv_t<std::remove_reference_t<T>>;

		//! True when \a T is a mutable pointer or reference type.
		//! \tparam T Type to inspect.
		template <typename T>
		inline constexpr bool is_mut_v = detail::is_mut<T>::value;

		//! Decayed value type after removing an optional pointer qualifier from \a T.
		//! \tparam T Type to normalize.
		template <typename T>
		using raw_t = typename std::decay_t<std::remove_pointer_t<T>>;

		//! True when \a T already is a non-array raw value type.
		//! \tparam T Type to inspect.
		template <typename T>
		inline constexpr bool is_raw_v = std::is_same_v<T, raw_t<T>> && !std::is_array_v<T>;

		//! True when \a T is a complete type at the point of instantiation.
		//! \tparam T Type to inspect.
		template <typename T>
		inline constexpr bool is_complete_v = detail::is_complete<T>::value;

		//----------------------------------------------------------------------
		// Container identification
		//----------------------------------------------------------------------

		//! Detects containers exposing both `data()` and `size()`.
		//! \tparam T Type to inspect.
		//! \tparam Probe SFINAE probe parameter.
		template <typename T, typename Probe = void>
		struct has_data_size: std::false_type {};

		//! True branch for containers exposing both `data()` and `size()`.
		//! \tparam T Container type.
		template <typename T>
		struct has_data_size<
				T, std::void_t< //
							 decltype(detail::data(std::declval<T>())), //
							 decltype(detail::size(std::declval<T>())) //
							 >>: std::true_type {};

		//! Detects containers exposing `begin()`, `end()`, and `size()`.
		//! \tparam T Type to inspect.
		//! \tparam Probe SFINAE probe parameter.
		template <typename T, typename Probe = void>
		struct has_size_begin_end: std::false_type {};

		//! True branch for containers exposing `begin()`, `end()`, and `size()`.
		//! \tparam T Container type.
		template <typename T>
		struct has_size_begin_end<
				T, std::void_t< //
							 decltype(std::declval<T>().begin()), //
							 decltype(std::declval<T>().end()), //
							 decltype(detail::size(std::declval<T>())) //
							 >>: std::true_type {};

		//----------------------------------------------------------------------
		// Checking if a template arg is unique among the rest
		//----------------------------------------------------------------------

		//! Compile-time predicate checking whether every type in a pack is unique.
		//! \tparam Types Types to inspect.
		template <typename... Types>
		inline constexpr auto is_unique = std::true_type{};

		//! Recursive uniqueness check for a non-empty type pack.
		//! \tparam T First type in the pack.
		//! \tparam Rest Remaining types in the pack.
		template <typename T, typename... Rest>
		inline constexpr auto is_unique<T, Rest...> =
				std::bool_constant<(!std::is_same_v<T, Rest> && ...) && is_unique<Rest...>>{};

		//! \cond INTERNAL
		namespace detail {
			//! Carries \a T as a nested `type` alias.
			//! \tparam T Type to carry.
			template <typename T>
			struct type_identity {
				//! Carried type.
				using type = T;
			};
		} // namespace detail
		//! \endcond

		//! Builds a tuple type from the first occurrence of each type in a parameter pack.
		//! \tparam T Initial accumulator or first type.
		//! \tparam Ts Remaining types to inspect.
		template <typename T, typename... Ts>
		struct unique: detail::type_identity<T> {}; // TODO: In C++20 we could use std::type_identity

		//! Recursive unique-tuple builder specialization.
		//! \tparam Ts Types already present in the accumulator tuple.
		//! \tparam U Candidate type to append when not already present.
		//! \tparam Us Remaining candidate types.
		template <typename... Ts, typename U, typename... Us>
		struct unique<std::tuple<Ts...>, U, Us...>:
				std::conditional_t<
						(std::is_same_v<U, Ts> || ...), unique<std::tuple<Ts...>, Us...>, unique<std::tuple<Ts..., U>, Us...>> {};

		//! Tuple type containing only the first occurrence of each type in \a Ts.
		//! \tparam Ts Types to deduplicate.
		template <typename... Ts>
		using unique_tuple = typename unique<std::tuple<>, Ts...>::type;

		//----------------------------------------------------------------------
		// Calculating total size of all types of tuple
		//----------------------------------------------------------------------

		//! Returns the sum of `sizeof(...)` for all types stored in the tuple type.
		//! \tparam Args Tuple element types.
		//! \param tuple Tuple value used only for type deduction.
		//! \return Sum of the element type sizes.
		template <typename... Args>
		constexpr unsigned get_args_size(std::tuple<Args...> const& tuple) {
			(void)tuple;
			return (0U + ... + (unsigned)sizeof(Args));
		}

		//----------------------------------------------------------------------
		// Function arguments type checks
		//----------------------------------------------------------------------

		//! Lightweight carrier for a function argument type pack.
		//! \tparam Type Function argument types.
		template <typename... Type>
		struct func_type_list {};

		//! Extracts the argument list from a const member function pointer.
		//! \tparam Class Member-function class type.
		//! \tparam Ret Member-function return type.
		//! \tparam Args Member-function argument types.
		//! \return Type-list carrier containing \a Args.
		template <typename Class, typename Ret, typename... Args>
		func_type_list<Args...> func_args(Ret (Class::*)(Args...) const);

		//----------------------------------------------------------------------
		// Member function checks
		//----------------------------------------------------------------------

#if __cpp_concepts
	#define GAIA_DEFINE_HAS_MEMBER_FUNC(function_name)                                                                   \
		template <typename T, typename... Args>                                                                            \
		concept has_mfunc_check_##function_name = requires(T&& t, Args&&... args) { t.function_name(GAIA_FWD(args)...); }; \
                                                                                                                       \
		template <typename T, typename... Args>                                                                            \
		struct has_func_##function_name {                                                                                  \
			static constexpr bool value = has_mfunc_check_##function_name<T, Args...>;                                       \
		}
#else
		//! \cond INTERNAL
		namespace detail {
			//! False branch for member-function detection.
			//! \tparam Default Fallback type when the operation is unavailable.
			//! \tparam AlwaysVoid SFINAE probe parameter.
			//! \tparam Op Operation alias to test.
			//! \tparam Args Operation argument types.
			template <class Default, class AlwaysVoid, template <class...> class Op, class... Args>
			struct member_func_checker {
				//! Probe result type.
				using value_t = std::false_type;
				//! Fallback type returned when the probe fails.
				using type = Default;
			};

			//! True branch for member-function detection.
			//! \tparam Default Fallback type, unused when the operation is available.
			//! \tparam Op Operation alias that was successfully formed.
			//! \tparam Args Operation argument types.
			template <class Default, template <class...> class Op, class... Args>
			struct member_func_checker<Default, std::void_t<Op<Args...>>, Op, Args...> {
				//! Probe result type.
				using value_t = std::true_type;
				//! Successfully formed operation type.
				using type = Op<Args...>;
			};

			//! Sentinel type used when a member-function probe fails.
			struct member_func_none {
				~member_func_none() = delete;
				member_func_none(member_func_none const&) = delete;
				member_func_none(member_func_none&&) = delete;
				void operator=(member_func_none const&) = delete;
				void operator=(member_func_none&&) = delete;
			};
		} // namespace detail
		//! \endcond

		//! Detects whether a member-function probe alias can be formed.
		//! \tparam Op Probe alias template.
		//! \tparam Args Probe argument types.
		template <template <class...> class Op, typename... Args>
		using has_mfunc = typename detail::member_func_checker<detail::member_func_none, void, Op, Args...>::value_t;

	#define GAIA_DEFINE_HAS_MEMBER_FUNC(function_name)                                                                   \
		template <typename T, typename... Args>                                                                            \
		using has_mfunc_check_##function_name = decltype(std::declval<T>().function_name(std::declval<Args>()...));        \
                                                                                                                       \
		template <typename T, typename... Args>                                                                            \
		struct has_func_##function_name {                                                                                  \
			static constexpr bool value = gaia::core::has_mfunc<has_mfunc_check_##function_name, T, Args...>::value;         \
		}
#endif

		//----------------------------------------------------------------------
		// Special function checks
		//----------------------------------------------------------------------

		//! \cond INTERNAL
		namespace detail {
			//! True overload selected when \a T exposes member `operator==`.
			//! \tparam T Type to inspect.
			//! \return `std::true_type` when the expression is valid.
			template <typename T>
			constexpr auto has_mfunc_equals_check(int)
					-> decltype(std::declval<T>().operator==(std::declval<T>()), std::true_type{});
			//! False overload selected when member `operator==` is unavailable.
			//! \tparam T Type to inspect.
			//! \tparam Args Unused fallback argument types.
			//! \return `std::false_type`.
			template <typename T, typename... Args>
			constexpr std::false_type has_mfunc_equals_check(...);

			//! True overload selected when \a T supports free `operator==`.
			//! \tparam T Type to inspect.
			//! \return `std::true_type` when the expression is valid.
			template <typename T>
			constexpr auto has_ffunc_equals_check(int)
					-> decltype(operator==(std::declval<T>(), std::declval<T>()), std::true_type{});
			//! False overload selected when free `operator==` is unavailable.
			//! \tparam T Type to inspect.
			//! \tparam Args Unused fallback argument types.
			//! \return `std::false_type`.
			template <typename T, typename... Args>
			constexpr std::false_type has_ffunc_equals_check(...);
		} // namespace detail
		//! \endcond

		//! Detects whether \a T defines `operator==` as a member function.
		//! \tparam T Type to inspect.
		template <typename T>
		struct has_func_equals {
			//! True when the member equality operator probe succeeds.
			static constexpr bool value = decltype(detail::has_mfunc_equals_check<T>(0))::value;
		};

		//! Detects whether \a T supports a free `operator==`.
		//! \tparam T Type to inspect.
		template <typename T>
		struct has_ffunc_equals {
			//! True when the free equality operator probe succeeds.
			static constexpr bool value = decltype(detail::has_ffunc_equals_check<T>(0))::value;
		};

		//----------------------------------------------------------------------
		// Type helpers
		//----------------------------------------------------------------------

		//! Compile-time list of types.
		//! \tparam Type Stored types.
		template <typename... Type>
		struct type_list {
			//! Alias to this type-list instance.
			using types = type_list;
			//! Number of stored types.
			static constexpr auto size = sizeof...(Type);
		};

		//! Concatenates two \ref type_list instances.
		//! \tparam TypesA First type-list.
		//! \tparam TypesB Second type-list.
		template <typename TypesA, typename TypesB>
		struct type_list_concat;

		//! Concatenation specialization for two \ref type_list instances.
		//! \tparam TypesA Types from the first list.
		//! \tparam TypesB Types from the second list.
		template <typename... TypesA, typename... TypesB>
		struct type_list_concat<type_list<TypesA...>, type_list<TypesB...>> {
			//! Concatenated type-list.
			using type = type_list<TypesA..., TypesB...>;
		};
	} // namespace core
} // namespace gaia
