#pragma once
#include "gaia/config/config.h"

#include "gaia/core/hashing_policy.h"
#include "gaia/core/span.h"

namespace gaia {
	namespace meta {
		//! \cond INTERNAL
		namespace detail {
			GAIA_NODISCARD constexpr size_t
			find_first_of(const char* data, size_t len, char toFind, size_t startPos = 0) noexcept {
				for (size_t i = startPos; i < len; ++i) {
					if (data[i] == toFind)
						return i;
				}
				return size_t(-1);
			}

			GAIA_NODISCARD constexpr size_t
			find_last_of(const char* data, size_t len, char c, size_t startPos = size_t(-1)) noexcept {
				if (len == 0)
					return size_t(-1);
				const auto minValue = startPos <= len - 1 ? startPos : len - 1;
				for (int64_t i = (int64_t)minValue; i >= 0; --i) {
					if (data[i] == c)
						return (size_t)i;
				}
				return size_t(-1);
			}

			GAIA_NODISCARD constexpr bool
			starts_with_at(const char* data, size_t len, size_t offset, const char* prefix, size_t prefixLen) noexcept {
				if (offset > len || prefixLen > len - offset)
					return false;
				for (size_t i = 0; i < prefixLen; ++i) {
					if (data[offset + i] != prefix[i])
						return false;
				}
				return true;
			}

			GAIA_NODISCARD constexpr size_t
			find_substr(const char* data, size_t len, const char* needle, size_t needleLen, size_t startPos = 0) noexcept {
				if (needleLen == 0 || startPos > len || needleLen > len - startPos)
					return size_t(-1);
				const size_t limit = len - needleLen;
				for (size_t i = startPos; i <= limit; ++i) {
					if (starts_with_at(data, len, i, needle, needleLen))
						return i;
				}
				return size_t(-1);
			}

			GAIA_NODISCARD constexpr std::span<const char> parse_type_name_msvc(std::span<const char> sig) noexcept {
				const auto* data = sig.data();
				const auto len = sig.size();

				size_t openPos = find_substr(data, len, "type_info::name<", 16);
				if (openPos != size_t(-1)) {
					openPos += 15;
				} else {
					openPos = find_substr(data, len, "name<", 5);
					if (openPos != size_t(-1))
						openPos += 4;
					else
						openPos = find_first_of(data, len, '<');
				}

				const auto end = find_last_of(data, len, '>');
				if (openPos == size_t(-1) || end == size_t(-1) || openPos + 1 > end)
					return {};

				size_t start = openPos + 1;
				if (starts_with_at(data, end, start, "struct ", 7))
					start += 7;
				else if (starts_with_at(data, end, start, "class ", 6))
					start += 6;
				else if (starts_with_at(data, end, start, "enum ", 5))
					start += 5;
				else if (starts_with_at(data, end, start, "union ", 6))
					start += 6;

				return sig.subspan(start, end - start);
			}

			GAIA_NODISCARD constexpr std::span<const char> parse_type_name_pretty(std::span<const char> sig) noexcept {
				const auto* data = sig.data();
				const auto len = sig.size();

				const auto prefixPos = find_first_of(data, len, '=');
				if (prefixPos == size_t(-1))
					return {};
				const auto start = find_first_of(data, len, ' ', prefixPos + 1);
				const auto end = find_last_of(data, len, ']');
				if (start == size_t(-1) || end == size_t(-1) || start + 1 > end)
					return {};

				return sig.subspan(start + 1, end - start - 1);
			}
		} // namespace detail
		//! \endcond

		//----------------------------------------------------------------------
		// Type meta data
		//----------------------------------------------------------------------

		//! Provides compile-time compiler-derived names and hashes for C++ types.
		struct type_info final {
		public:
			//! Returns the complete compiler function signature containing T.
			//! \tparam T Type to describe.
			//! \return Null-terminated compiler signature string.
			template <typename T>
			GAIA_NODISCARD static constexpr const char* full_name() noexcept {
				return GAIA_PRETTY_FUNCTION;
			}

			//! Extracts the unqualified compiler spelling of T from the function signature.
			//! \tparam T Type to describe.
			//! \return Span covering the extracted type name.
			template <typename T>
			GAIA_NODISCARD static constexpr auto name() noexcept {
				// MSVC:
				//		auto __cdecl gaia::meta::type_info::name<struct ecs::EnfEntity>(void) noexcept
				//   -> ecs::EnfEntity
				// Clang/Clang-cl/GCC:
				//		const ecs::type_info::name() [T = ecs::EnfEntity]
				//   -> ecs::EnfEntity

				// Note:
				//		We don't want to use std::string_view here because it would only make it harder on compile-times.
				//		In fact, even if we did, we need to be afraid of compiler issues.
				// 		Clang 8 and older wouldn't compile because their string_view::find_last_of doesn't work
				//		in constexpr context. Tested with and without LIBCPP
				//		https://stackoverflow.com/questions/56484834/constexpr-stdstring-viewfind-last-of-doesnt-work-on-clang-8-with-libstdc
				//		As a workaround find_first_of and find_last_of were implemented

				size_t strLen = 0;
				while (GAIA_PRETTY_FUNCTION[strLen] != '\0')
					++strLen;

				const std::span<const char> sig{GAIA_PRETTY_FUNCTION, strLen};
#if GAIA_COMPILER_MSVC && !GAIA_COMPILER_CLANG
				return detail::parse_type_name_msvc(sig);
#else
				return detail::parse_type_name_pretty(sig);
#endif
			}

			//! Calculates the stable Gaia-ECS hash of the compiler spelling of T.
			//! \tparam T Type to hash.
			//! \return 64-bit hash of name<T>().
			template <typename T>
			GAIA_NODISCARD static constexpr auto hash() noexcept {
#if GAIA_COMPILER_MSVC && _MSC_VER <= 1916
				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(4307)
#endif

				auto n = name<T>();
				return core::calculate_hash64(n.data(), n.size());

#if GAIA_COMPILER_MSVC && _MSC_VER <= 1916
				GAIA_MSVC_WARNING_POP()
#endif
			}
		};

	} // namespace meta
} // namespace gaia
