#pragma once
#include "gaia/config/config.h"

#include <type_traits>
#include <utility>

#include "gaia/core/type_traits.h"

#include "gaia/meta/reflection.h"
#include "gaia/ser/ser_common.h"

namespace gaia {
	namespace ser {
		namespace detail {
			//! \cond INTERNAL
			template <typename T>
			using dispatch_t =
					std::conditional_t<std::is_array_v<core::rem_cvref_t<T>>, core::rem_cvref_t<T>, core::raw_t<T>>;

			template <typename Serializer, typename T, typename SaveTrivial>
			void save_dispatch(Serializer& s, const T& arg, SaveTrivial&& saveTrivial) {
				using U = dispatch_t<T>;

				// Custom save() has precedence
				if constexpr (has_func_save<U, Serializer&>::value) {
					arg.save(s);
				} else if constexpr (has_tag_save<Serializer, U>::value) {
					tag_invoke(save_v, s, static_cast<const U&>(arg));
				}
				// Fixed-size C-arrays
				else if constexpr (std::is_array_v<U>) {
					for (const auto& e: arg)
						save_dispatch(s, e, saveTrivial);
				}
				// Trivially serializable types
				else if constexpr (is_trivially_serializable<U>::value) {
					saveTrivial(s, arg);
				}
				// Types which have size(), begin() and end() member functions
				else if constexpr (core::has_size_begin_end<U>::value) {
					const auto size = arg.size();
					saveTrivial(s, size);

					for (const auto& e: std::as_const(arg))
						save_dispatch(s, e, saveTrivial);
				}
				// Classes
				else if constexpr (std::is_class_v<U>) {
					meta::each_member(GAIA_FWD(arg), [&s, &saveTrivial](auto&&... items) {
						// TODO: Handle contiguous blocks of trivially copyable types
						(save_dispatch(s, items, saveTrivial), ...);
					});
				} else
					static_assert(!sizeof(U), "Type is not supported for serialization, yet");
			}

			template <typename T, typename = void>
			struct has_func_max_size: std::false_type {};
			template <typename T>
			struct has_func_max_size<T, std::void_t<decltype(std::declval<const T&>().max_size())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_failed: std::false_type {};
			template <typename T>
			struct has_serializer_failed<T, std::void_t<decltype(static_cast<bool>(std::declval<const T&>().failed()))>>:
					std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_fail: std::false_type {};
			template <typename T>
			struct has_serializer_fail<T, std::void_t<decltype(std::declval<T&>().fail())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_bytes: std::false_type {};
			template <typename T>
			struct has_serializer_bytes<T, std::void_t<decltype(std::declval<const T&>().bytes())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_tell: std::false_type {};
			template <typename T>
			struct has_serializer_tell<T, std::void_t<decltype(std::declval<const T&>().tell())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_has_bytes: std::false_type {};
			template <typename T>
			struct has_serializer_has_bytes<
					T, std::void_t<decltype(static_cast<bool>(std::declval<const T&>().has_bytes()))>>: std::true_type {};

			template <typename Serializer>
			GAIA_NODISCARD inline bool serializer_failed(const Serializer& s) {
				if constexpr (has_serializer_failed<Serializer>::value)
					return s.failed();
				else
					return false;
			}

			template <typename Serializer>
			inline void serializer_fail(Serializer& s) {
				if constexpr (has_serializer_fail<Serializer>::value)
					s.fail();
			}

			template <typename Serializer>
			GAIA_NODISCARD inline bool serializer_has_remaining(const Serializer& s, uint64_t& outRemaining) {
				if constexpr (has_serializer_bytes<Serializer>::value && has_serializer_tell<Serializer>::value) {
					if constexpr (has_serializer_has_bytes<Serializer>::value) {
						if (!s.has_bytes()) {
							outRemaining = 0;
							return false;
						}
					}
					const auto total = (uint64_t)s.bytes();
					const auto pos = (uint64_t)s.tell();
					outRemaining = pos <= total ? total - pos : 0ULL;
					return true;
				} else {
					(void)s;
					outRemaining = 0;
					return false;
				}
			}

			template <typename Serializer, typename T>
			constexpr uint32_t min_serialized_size();

			template <typename Serializer, typename Tuple>
			struct min_serialized_tuple_size {
				static constexpr uint32_t value = 0U;
			};

			template <typename Serializer, typename... Members>
			struct min_serialized_tuple_size<Serializer, std::tuple<Members...>> {
				static constexpr uint32_t compute() {
					uint64_t total = 0;
					((total += min_serialized_size<Serializer, Members>()), ...);
					return total > (uint64_t)uint32_t(-1) ? uint32_t(-1) : (uint32_t)total;
				}
				static constexpr uint32_t value = compute();
			};

			//! Compile-time visitor that forwards aggregate members as a reference tuple without copying or decaying arrays.
			struct member_ref_tuple_visitor {
				//! Forwards member references into a tuple.
				//! \tparam Members Aggregate member types.
				//! \param members Aggregate member references.
				//! \return Tuple of const references to each member.
				template <typename... Members>
				auto operator()(const Members&... members) const {
					return std::forward_as_tuple(members...);
				}
			};

			template <typename Serializer, typename T>
			constexpr uint32_t min_serialized_size() {
				using U = dispatch_t<T>;
				if constexpr (has_func_load<U, Serializer&>::value || has_tag_load<Serializer, U>::value)
					return 0U;
				else if constexpr (std::is_array_v<U>) {
					constexpr uint64_t elemMin = min_serialized_size<Serializer, std::remove_extent_t<U>>();
					constexpr uint64_t totalMin = (uint64_t)std::extent_v<U> * elemMin;
					return totalMin > (uint64_t)uint32_t(-1) ? uint32_t(-1) : (uint32_t)totalMin;
				} else if constexpr (is_trivially_serializable<U>::value)
					return std::is_empty_v<U> ? 0U : (uint32_t)sizeof(U);
				else if constexpr (core::has_size_begin_end<U>::value)
					return (uint32_t)sizeof(decltype(std::declval<const U&>().size()));
				else if constexpr (std::is_class_v<U> && meta::detail::struct_member_count_v<U> > 0) {
					using TupleType = decltype(meta::each_member(std::declval<const U&>(), member_ref_tuple_visitor{}));
					return min_serialized_tuple_size<Serializer, TupleType>::value;
				} else
					return 0U;
			}

			template <typename Serializer, typename T, typename LoadTrivial>
			void load_dispatch(Serializer& s, T& arg, LoadTrivial&& loadTrivial) {
				if (serializer_failed(s))
					return;

				using U = dispatch_t<T>;

				// Custom load() has precedence
				if constexpr (has_func_load<U, Serializer&>::value) {
					arg.load(s);
				} else if constexpr (has_tag_load<Serializer, U>::value) {
					tag_invoke(load_v, s, static_cast<U&>(arg));
				}
				// Fixed-size C-arrays
				else if constexpr (std::is_array_v<U>) {
					for (auto& e: arg) {
						load_dispatch(s, e, loadTrivial);
						if (serializer_failed(s))
							return;
					}
				}
				// Trivially serializable types
				else if constexpr (is_trivially_serializable<U>::value) {
					loadTrivial(s, arg);
				}
				// Types which have size(), begin() and end() member functions
				else if constexpr (core::has_size_begin_end<U>::value) {
					auto size = arg.size();
					using SizeType = decltype(size);
					size = SizeType{};
					loadTrivial(s, size);
					if (serializer_failed(s))
						return;

					const auto requestedSize = (uint64_t)size;
					if constexpr (has_func_max_size<U>::value) {
						if (requestedSize > (uint64_t)arg.max_size()) {
							serializer_fail(s);
							return;
						}
					}

					using elem_type = core::raw_t<decltype(*std::declval<U&>().begin())>;
					constexpr uint32_t minElemBytes = min_serialized_size<Serializer, elem_type>();
					if constexpr (minElemBytes > 0) {
						uint64_t remaining = 0;
						if (serializer_has_remaining(s, remaining) && requestedSize > remaining / minElemBytes) {
							serializer_fail(s);
							return;
						}
					}

					if constexpr (has_func_resize<U, size_t>::value) {
						// If resize is present, use it
						arg.resize(size);

						// NOTE: We can't do it this way. If there are containers with the overloaded
						//       operator=, the result might not be what one would expect.
						//       E.g., in our case, SoA containers need specific handling.
						// for (auto&& e: arg)
						// 	load_dispatch(s, e, loadTrivial);

						if constexpr (std::is_lvalue_reference_v<decltype(*std::declval<U&>().begin())>) {
							for (auto& e: arg) {
								load_dispatch(s, e, loadTrivial);
								if (serializer_failed(s))
									return;
							}
						} else {
							uint32_t i = 0;
							for (auto e: arg) {
								load_dispatch(s, e, loadTrivial);
								if (serializer_failed(s))
									return;
								arg[i] = GAIA_MOV(e);
								++i;
							}
						}
					} else {
						if (requestedSize > (uint64_t)arg.size()) {
							serializer_fail(s);
							return;
						}

						// With no resize present, write directly into memory
						if constexpr (std::is_lvalue_reference_v<decltype(*std::declval<U&>().begin())>) {
							GAIA_FOR(size) {
								load_dispatch(s, arg[i], loadTrivial);
								if (serializer_failed(s))
									return;
							}
						} else {
							GAIA_FOR(size) {
								elem_type val{};
								load_dispatch(s, val, loadTrivial);
								if (serializer_failed(s))
									return;
								arg[i] = GAIA_MOV(val);
							}
						}
					}
				}
				// Classes
				else if constexpr (std::is_class_v<U>) {
					meta::each_member(GAIA_FWD(arg), [&s, &loadTrivial](auto&&... items) {
						// TODO: Handle contiguous blocks of trivially copyable types
						(load_dispatch(s, items, loadTrivial), ...);
					});
				} else
					static_assert(!sizeof(U), "Type is not supported for serialization, yet");
			}
			//! \endcond
		} // namespace detail
	} // namespace ser
} // namespace gaia
