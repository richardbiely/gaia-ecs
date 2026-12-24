#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <cstdio>
#include <tuple>
#include <type_traits>
#include <utility>

#if GAIA_PLATFORM_WINDOWS
	#include <malloc.h>
#else
	#include <alloca.h>
#endif

#include "gaia/core/type_traits.h"

namespace gaia {
	//! Sentinel index value returned by helpers when a lookup fails.
	constexpr uint32_t BadIndex = uint32_t(-1);

#if GAIA_COMPILER_MSVC || GAIA_PLATFORM_WINDOWS
	#define GAIA_STRCPY(var, max_len, text)                                                                              \
		strncpy_s((var), (text), (max_len));                                                                               \
		(var)[(max_len) - 1] = 0;
	#define GAIA_STRFMT(var, max_len, fmt, ...) sprintf_s((var), (max_len), fmt, __VA_ARGS__)
	#define GAIA_STRLEN(var, max_len) strnlen_s((var), (max_len))
#else
	#define GAIA_STRCPY(var, max_len, text)                                                                              \
		{                                                                                                                  \
			strncpy((var), (text), (max_len));                                                                               \
			(var)[(max_len) - 1] = 0;                                                                                        \
		}
	#define GAIA_STRFMT(var, max_len, fmt, ...) snprintf((var), (max_len), fmt, __VA_ARGS__)
	#define GAIA_STRLEN(var, max_len) strnlen((var), (max_len))
#endif

	namespace core {
		//! Tag type used to request zero-initialization in APIs that accept marker objects.
		struct zero_t {
			explicit constexpr zero_t() = default;
		};

		//! Shared zero-initialization tag instance.
		inline constexpr zero_t zero{};

		//! Obtains the actual address of an object, even in the presence of overloaded `operator&`.
		//! \tparam T Object type.
		//! \param obj Object to address.
		//! \return Pointer to \a obj.
		template <typename T>
		constexpr T* addressof(T& obj) noexcept {
#if GAIA_COMPILER_CLANG || GAIA_COMPILER_GCC || GAIA_COMPILER_MSVC
			return __builtin_addressof(obj);
#else
			//! Classic Intel may lack the intrinsic. Functions cannot overload unary address-of.
			if constexpr (std::is_function_v<T>)
				return &obj;
			else
				return reinterpret_cast<T*>(&const_cast<char&>(reinterpret_cast<const volatile char&>(obj)));
#endif
		}

		//! Rvalue overload is deleted to prevent taking the address of const rvalues.
		//! \tparam T Object type.
		template <typename T>
		const T* addressof(const T&&) = delete;

		//! Checks whether \a ptr satisfies the alignment requirements of \a T.
		//! \tparam T Pointee type used for alignment validation.
		//! \param ptr Pointer to validate.
		//! \return True if \a ptr is aligned for \a T.
		template <typename T>
		constexpr bool check_alignment(const T* ptr) noexcept {
			return (reinterpret_cast<uintptr_t>(ptr)) % alignof(T) == 0;
		}

		//! RAII helper that calls `lock()` on construction and `unlock()` on destruction.
		//! \tparam T Lockable type exposing `lock()` and `unlock()`.
		template <typename T>
		struct lock_scope {
			//! Guarded lockable object.
			T& m_ctx;

			//! Acquires the lock represented by \a ctx.
			//! \param ctx Lockable object to guard for the lifetime of this scope.
			lock_scope(T& ctx): m_ctx(ctx) {
				ctx.lock();
			}
			//! Releases the guarded lock.
			~lock_scope() {
				m_ctx.unlock();
			}

			//! Copy construction is disabled because the lock ownership is scoped.
			lock_scope(const lock_scope&) = delete;
			//! Copy assignment is disabled because the lock ownership is scoped.
			lock_scope& operator=(const lock_scope&) = delete;
			//! Move construction is disabled because the lock ownership is scoped.
			lock_scope(lock_scope&&) = delete;
			//! Move assignment is disabled because the lock ownership is scoped.
			lock_scope& operator=(lock_scope&&) = delete;
		};

		//----------------------------------------------------------------------
		// Element construction / destruction
		//----------------------------------------------------------------------

		//! Constructs an object of type \a T in the uninitialized storage at the memory address \a pData.
		//! \tparam T Type to construct.
		//! \param pData Pointer to where the object will be constructed. Must not be null.
		template <typename T>
		void call_ctor_raw(T* pData) {
			GAIA_ASSERT(pData != nullptr);
			(void)::new (const_cast<void*>(static_cast<const volatile void*>(core::addressof(*pData)))) T;
		}

		//! Constructs \a cnt objects of type \a T in the uninitialized storage at the memory address \a pData.
		//! \tparam T Type to construct.
		//! \param pData Pointer to where the object will be constructed. Must not be null.
		//! \param cnt Number of objects to construct.
		template <typename T>
		void call_ctor_raw_n(T* pData, size_t cnt) {
			GAIA_ASSERT(pData != nullptr);
			for (size_t i = 0; i < cnt; ++i) {
				auto* ptr = pData + i;
				(void)::new (const_cast<void*>(static_cast<const volatile void*>(core::addressof(*ptr)))) T;
			}
		}

		//! Value-constructs an object of type \a T in the uninitialized storage at the memory address \a pData.
		//! \tparam T Type to construct.
		//! \param pData Pointer to where the object will be constructed. Must not be null.
		template <typename T>
		void call_ctor_val(T* pData) {
			GAIA_ASSERT(pData != nullptr);
			(void)::new (const_cast<void*>(static_cast<const volatile void*>(core::addressof(*pData)))) T();
		}

		//! Value-constructs \a cnt objects of type \a T in the uninitialized storage at the memory address \a pData.
		//! \tparam T Type to construct.
		//! \param pData Pointer to where the object will be constructed. Must not be null.
		//! \param cnt Number of objects to construct.
		template <typename T>
		void call_ctor_val_n(T* pData, size_t cnt) {
			GAIA_ASSERT(pData != nullptr);
			for (size_t i = 0; i < cnt; ++i) {
				auto* ptr = pData + i;
				(void)::new (const_cast<void*>(static_cast<const volatile void*>(core::addressof(*ptr)))) T();
			}
		}

		//! Constructs an object of type \a T at the given memory address.
		//! \tparam T Type to construct
		//! \param pData Pointer to the memory where the object should be constructed.
		//! \warning pData must not be nullptr.
		template <typename T>
		void call_ctor([[maybe_unused]] T* pData) {
			GAIA_ASSERT(pData != nullptr);
			if constexpr (!std::is_trivially_constructible_v<T>) {
				(void)::new (pData) T();
			}
		}

		//! Constructs \a cnt objects of type \a T at the memory address \a pData.
		//! \tparam T Type to construct.
		//! \param pData Pointer to where the object will be constructed. Must not be null.
		//! \param cnt Number of objects to construct.
		template <typename T>
		void call_ctor_n([[maybe_unused]] T* pData, [[maybe_unused]] size_t cnt) {
			GAIA_ASSERT(pData != nullptr);
			if constexpr (!std::is_trivially_constructible_v<T>) {
				for (size_t i = 0; i < cnt; ++i)
					(void)::new (pData + i) T();
			}
		}

		//! Constructs an object of type \a T at the memory address \a pData using forwarded arguments.
		//! \tparam T Type to construct.
		//! \tparam Args Constructor argument types.
		//! \param pData Pointer to the memory where the object should be constructed. Must not be null.
		//! \param args Arguments forwarded to the constructor of \a T.
		template <typename T, typename... Args>
		void call_ctor(T* pData, Args&&... args) {
			GAIA_ASSERT(pData != nullptr);
			if constexpr (std::is_constructible_v<T, Args...>)
				(void)::new (pData) T(GAIA_FWD(args)...);
			else
				(void)::new (pData) T{GAIA_FWD(args)...};
		}

		//! Destructs an object of type \a T at the given memory address.
		//! \tparam T Type to destruct
		//! \param pData Pointer to the memory where the object should be destructed.
		//! \warning pData must not be nullptr.
		template <typename T>
		void call_dtor([[maybe_unused]] T* pData) {
			GAIA_ASSERT(pData != nullptr);
			if constexpr (!std::is_trivially_destructible_v<T>) {
				pData->~T();
			}
		}

		//! Destructs \a cnt objects of type \a T at the memory address \a pData.
		//! \tparam T Type to construct.
		//! \param pData Pointer to where the object will be destructed. Must not be null.
		//! \param cnt Number of objects to construct.
		template <typename T>
		void call_dtor_n([[maybe_unused]] T* pData, [[maybe_unused]] size_t cnt) {
			GAIA_ASSERT(pData != nullptr);
			if constexpr (!std::is_trivially_destructible_v<T>) {
				for (size_t i = 0; i < cnt; ++i)
					pData[i].~T();
			}
		}

		//----------------------------------------------------------------------
		// Element swapping
		//----------------------------------------------------------------------

		//! \cond INTERNAL
		namespace detail {
			template <typename T, typename = void>
			struct has_proxy_swap: std::false_type {};

			template <typename T>
			struct has_proxy_swap<T, std::void_t<decltype(std::declval<T&>().proxy_swap(std::declval<T&>()))>>:
					std::true_type {};
		} // namespace detail
		//! \endcond

		//! Swaps \a left and \a right using move operations, or proxy_swap for value proxies.
		//! \tparam T Value type.
		//! \param left Left operand.
		//! \param right Right operand.
		template <typename T>
		constexpr void swap(T& left, T& right) {
			if constexpr (detail::has_proxy_swap<T>::value) {
				left.proxy_swap(right);
			} else {
				T tmp = GAIA_MOV(left);
				left = GAIA_MOV(right);
				right = GAIA_MOV(tmp);
			}
		}

		//----------------------------------------------------------------------
		// Value range checking
		//----------------------------------------------------------------------

		//! Returns the smaller of two values.
		//! \tparam T Value type.
		//! \param a Left operand.
		//! \param b Right operand.
		//! \return Smaller operand.
		template <class T>
		constexpr const T& get_min(const T& a, const T& b) {
			return (b < a) ? b : a;
		}

		//! Returns the greater of two values.
		//! \tparam T Value type.
		//! \param a Left operand.
		//! \param b Right operand.
		//! \return Greater operand.
		template <class T>
		constexpr const T& get_max(const T& a, const T& b) {
			return (b > a) ? b : a;
		}

		//----------------------------------------------------------------------
		// Comparison
		//----------------------------------------------------------------------

		//! Equality comparison functor using `operator==`.
		//! \tparam T Value type.
		template <typename T>
		struct equal_to {
			//! Compares two values for equality.
			//! \param lhs Left operand.
			//! \param rhs Right operand.
			//! \return Result of the wrapped comparison operator.
			constexpr bool operator()(const T& lhs, const T& rhs) const {
				return lhs == rhs;
			}
		};

		//! Strict weak ordering functor using `operator<`.
		//! \tparam T Value type.
		template <typename T>
		struct is_smaller {
			//! Compares whether the left value is smaller than the right value.
			//! \param lhs Left operand.
			//! \param rhs Right operand.
			//! \return Result of the wrapped comparison operator.
			constexpr bool operator()(const T& lhs, const T& rhs) const {
				return lhs < rhs;
			}
		};

		//! Comparison functor using `operator<=`.
		//! \tparam T Value type.
		template <typename T>
		struct is_smaller_or_equal {
			//! Compares whether the left value is smaller than or equal to the right value.
			//! \param lhs Left operand.
			//! \param rhs Right operand.
			//! \return Result of the wrapped comparison operator.
			constexpr bool operator()(const T& lhs, const T& rhs) const {
				return lhs <= rhs;
			}
		};

		//! Strict weak ordering functor using `operator>`.
		//! \tparam T Value type.
		template <typename T>
		struct is_greater {
			//! Compares whether the left value is greater than the right value.
			//! \param lhs Left operand.
			//! \param rhs Right operand.
			//! \return Result of the wrapped comparison operator.
			constexpr bool operator()(const T& lhs, const T& rhs) const {
				return lhs > rhs;
			}
		};

		//----------------------------------------------------------------------
		// Looping
		//----------------------------------------------------------------------

		//! \cond INTERNAL
		namespace detail {
			//! Expands a compile-time integer sequence into repeated callable invocations.
			//! \tparam FirstIdx First logical index to expose to the callable.
			//! \tparam Iters Number of iterations in the sequence.
			//! \tparam Func Callable type.
			//! \tparam Is Generated zero-based sequence indexes.
			//! \param func Callable invoked once for each generated index.
			template <auto FirstIdx, auto Iters, typename Func, auto... Is>
			constexpr void each_impl(Func func, std::integer_sequence<decltype(Iters), Is...> /*no_name*/) {
				if constexpr ((std::is_invocable_v<Func&&, std::integral_constant<decltype(Is), Is>> && ...))
					(func(std::integral_constant<decltype(Is), FirstIdx + Is>{}), ...);
				else
					(((void)Is, func()), ...);
			}

			//! Expands tuple element types into repeated callable invocations without a tuple instance.
			//! \tparam FirstIdx First tuple index to expose.
			//! \tparam Tuple Tuple-like type to inspect.
			//! \tparam Func Callable type.
			//! \tparam Is Generated zero-based sequence indexes.
			//! \param func Callable invoked once for each selected tuple element type.
			template <auto FirstIdx, typename Tuple, typename Func, auto... Is>
			void each_tuple_impl(Func func, std::integer_sequence<decltype(FirstIdx), Is...> /*no_name*/) {
				if constexpr (
						(std::is_invocable_v<
								 Func&&, decltype(std::tuple_element_t<FirstIdx + Is, Tuple>{}),
								 std::integral_constant<decltype(FirstIdx), Is>> &&
						 ...))
					// func(Args&& arg, uint32_t idx)
					(func(
							 std::tuple_element_t<FirstIdx + Is, Tuple>{},
							 std::integral_constant<decltype(FirstIdx), FirstIdx + Is>{}),
					 ...);
				else
					// func(Args&& arg)
					(func(std::tuple_element_t<FirstIdx + Is, Tuple>{}), ...);
			}

			//! Expands tuple elements from an instance into repeated callable invocations.
			//! \tparam FirstIdx First tuple index to expose.
			//! \tparam Tuple Tuple-like object type.
			//! \tparam Func Callable type.
			//! \tparam Is Generated zero-based sequence indexes.
			//! \param tuple Tuple-like object to read.
			//! \param func Callable invoked once for each selected tuple element.
			template <auto FirstIdx, typename Tuple, typename Func, auto... Is>
			void each_tuple_impl(Tuple&& tuple, Func func, std::integer_sequence<decltype(FirstIdx), Is...> /*no_name*/) {
				if constexpr (
						(std::is_invocable_v<
								 Func&&, decltype(std::get<FirstIdx + Is>(tuple)), std::integral_constant<decltype(FirstIdx), Is>> &&
						 ...))
					// func(Args&& arg, uint32_t idx)
					(func(std::get<FirstIdx + Is>(tuple), std::integral_constant<decltype(FirstIdx), FirstIdx + Is>{}), ...);
				else
					// func(Args&& arg)
					(func(std::get<FirstIdx + Is>(tuple)), ...);
			}
		} // namespace detail
		//! \endcond

		//! Compile-time for loop. Performs \a Iters iterations.
		//! \tparam Iters Number of iterations.
		//! \tparam Func Callable type.
		//! \param func Callable invoked for each iteration.
		//!
		//! Example 1 (index argument):
		//! sarray<int, 10> arr = { ... };
		//! each<arr.size()>([&arr](auto i) {
		//!    GAIA_LOG_N("%d", i);
		//! });
		//!
		//! Example 2 (no index argument):
		//! uint32_t cnt = 0;
		//! each<10>([&cnt]() {
		//!    GAIA_LOG_N("Invocation number: %u", cnt++);
		//! });
		template <auto Iters, typename Func>
		constexpr void each(Func func) {
			using TIters = decltype(Iters);
			constexpr TIters First = 0;
			detail::each_impl<First, Iters, Func>(func, std::make_integer_sequence<TIters, Iters>());
		}

		//! Compile-time for loop with adjustable range.
		//! Iteration starts at \a FirstIdx and ends at \a LastIdx, excluding \a LastIdx.
		//! \tparam FirstIdx First index to visit.
		//! \tparam LastIdx One-past-last index.
		//! \tparam Func Callable type.
		//! \param func Callable invoked for each iteration.
		//!
		//! Example 1 (index argument):
		//! sarray<int, 10> arr;
		//! each_ext<0, 10>([&arr](auto i) {
		//!    GAIA_LOG_N("%d", i);
		//! });
		//!
		//! Example 2 (no argument):
		//! uint32_t cnt = 0;
		//! each_ext<0, 10>([&cnt]() {
		//!    GAIA_LOG_N("Invocation number: %u", cnt++);
		//! });
		template <auto FirstIdx, auto LastIdx, typename Func>
		constexpr void each_ext(Func func) {
			static_assert(LastIdx >= FirstIdx);
			const auto Iters = LastIdx - FirstIdx;
			detail::each_impl<FirstIdx, Iters, Func>(func, std::make_integer_sequence<decltype(Iters), Iters>());
		}

		//! Compile-time for loop with adjustable range and iteration size.
		//! Iteration starts at \a FirstIdx and ends before \a LastIdx using steps of \a Inc.
		//! \tparam FirstIdx First index to visit.
		//! \tparam LastIdx One-past-last index.
		//! \tparam Inc Step size between visits.
		//! \tparam Func Callable type.
		//! \param func Callable invoked for each iteration.
		//!
		//! Example 1 (index argument):
		//! sarray<int, 10> arr;
		//! each_ext<0, 10, 2>([&arr](auto i) {
		//!    GAIA_LOG_N("%d", i);
		//! });
		//!
		//! Example 2 (no argument):
		//! uint32_t cnt = 0;
		//! each_ext<0, 10, 2>([&cnt]() {
		//!    GAIA_LOG_N("Invocation number: %u", cnt++);
		//! });
		template <auto FirstIdx, auto LastIdx, auto Inc, typename Func>
		constexpr void each_ext(Func func) {
			if constexpr (FirstIdx < LastIdx) {
				if constexpr (std::is_invocable_v<Func&&, std::integral_constant<decltype(FirstIdx), FirstIdx>>)
					func(std::integral_constant<decltype(FirstIdx), FirstIdx>());
				else
					func();

				each_ext<FirstIdx + Inc, LastIdx, Inc>(func);
			}
		}

		//! Compile-time for loop over parameter packs.
		//! \tparam Func Callable type.
		//! \tparam Args Argument types.
		//! \param func Callable invoked for each forwarded argument.
		//! \param args Arguments to visit.
		//!
		//! Example:
		//! template<typename... Args>
		//! void print(const Args&... args) {
		//!  each_pack([](const auto& value) {
		//!    std::cout << value << std::endl;
		//!  });
		//! }
		//! print(69, "likes", 420.0f);
		template <typename Func, typename... Args>
		constexpr void each_pack(Func func, Args&&... args) {
			(func(GAIA_FWD(args)), ...);
		}

		//! Compile-time for loop over tuples and other objects implementing
		//! tuple_size (sarray, std::pair etc).
		//! \tparam Tuple Tuple-like object type.
		//! \tparam Func Callable type.
		//! \param tuple Tuple-like object to visit.
		//! \param func Callable invoked for each element.
		//!
		//! Example:
		//! each_tuple(
		//!		std::make_tuple(69, "likes", 420.0f),
		//!		[](const auto& value) {
		//! 		std::cout << value << std::endl;
		//! 	});
		//! Output:
		//! 69
		//! likes
		//! 420.0f
		template <typename Tuple, typename Func>
		constexpr void each_tuple(Tuple&& tuple, Func func) {
			using TTSize = uint32_t;
			constexpr auto TSize = (TTSize)std::tuple_size<std::remove_reference_t<Tuple>>::value;
			detail::each_tuple_impl<(TTSize)0>(GAIA_FWD(tuple), func, std::make_integer_sequence<TTSize, TSize>{});
		}

		//! Compile-time for loop over tuples and other objects implementing
		//! tuple_size (sarray, std::pair etc).
		//! \tparam Tuple Tuple-like type to inspect.
		//! \tparam Func Callable type.
		//! \param func Callable invoked for each element type.
		//! \warning This does not use a tuple instance, only the type.
		//!          Use for compile-time operations only.
		//!
		//! Example:
		//! each_tuple(
		//!		std::make_tuple(69, "likes", 420.0f),
		//!		[](const auto& value) {
		//! 		std::cout << value << std::endl;
		//! 	});
		//! Output:
		//! 0
		//! nullptr
		//! 0.0f
		template <typename Tuple, typename Func>
		constexpr void each_tuple(Func func) {
			using TTSize = uint32_t;
			constexpr auto TSize = (TTSize)std::tuple_size<std::remove_reference_t<Tuple>>::value;
			detail::each_tuple_impl<(TTSize)0, Tuple>(func, std::make_integer_sequence<TTSize, TSize>{});
		}

		//! Compile-time for loop over tuples and other objects implementing
		//! tuple_size (sarray, std::pair etc).
		//! Iteration starts at \a FirstIdx and ends before \a LastIdx.
		//! \tparam FirstIdx First tuple index to visit.
		//! \tparam LastIdx One-past-last tuple index.
		//! \tparam Tuple Tuple-like object type.
		//! \tparam Func Callable type.
		//! \param tuple Tuple-like object to visit.
		//! \param func Callable invoked for each selected element.
		//!
		//! Example:
		//! each_tuple_ext<1, 3>(
		//!		std::make_tuple(69, "likes", 420.0f),
		//!		[](const auto& value) {
		//! 		std::cout << value << std::endl;
		//! 	});
		//! Output:
		//! likes
		//! 420.0f
		template <auto FirstIdx, auto LastIdx, typename Tuple, typename Func>
		constexpr void each_tuple_ext(Tuple&& tuple, Func func) {
			constexpr auto TSize = std::tuple_size<std::remove_reference_t<Tuple>>::value;
			static_assert(LastIdx >= FirstIdx);
			static_assert(LastIdx <= TSize);
			constexpr auto Iters = LastIdx - FirstIdx;
			detail::each_tuple_impl<FirstIdx>(GAIA_FWD(tuple), func, std::make_integer_sequence<decltype(FirstIdx), Iters>{});
		}

		//! Compile-time for loop over tuples and other objects implementing
		//! tuple_size (sarray, std::pair etc).
		//! Iteration starts at \a FirstIdx and ends before \a LastIdx.
		//! \tparam FirstIdx First tuple index to visit.
		//! \tparam LastIdx One-past-last tuple index.
		//! \tparam Tuple Tuple-like type to inspect.
		//! \tparam Func Callable type.
		//! \param func Callable invoked for each selected element type.
		//! \warning This does not use a tuple instance, only the type.
		//!          Use for compile-time operations only.
		//!
		//! Example:
		//! each_tuple(
		//!		1, 3, std::make_tuple(69, "likes", 420.0f),
		//!		[](const auto& value) {
		//! 		std::cout << value << std::endl;
		//! 	});
		//! Output:
		//! nullptr
		//! 0.0f
		template <auto FirstIdx, auto LastIdx, typename Tuple, typename Func>
		constexpr void each_tuple_ext(Func func) {
			constexpr auto TSize = std::tuple_size<std::remove_reference_t<Tuple>>::value;
			static_assert(LastIdx >= FirstIdx);
			static_assert(LastIdx <= TSize);
			constexpr auto Iters = LastIdx - FirstIdx;
			detail::each_tuple_impl<FirstIdx, Tuple>(func, std::make_integer_sequence<decltype(FirstIdx), Iters>{});
		}
	} // namespace core
} // namespace gaia
