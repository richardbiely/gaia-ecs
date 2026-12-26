#pragma once
#include "gaia/config/config.h"

#include <type_traits>
#include <utility>

#include "gaia/core/type_traits.h"

#include "gaia/meta/reflection.h"
#include "gaia/ser/ser_common.h"

namespace gaia {
	namespace ser {
		struct serializer;

		namespace detail {
			//! \cond INTERNAL
			template <typename T>
			using dispatch_t =
					std::conditional_t<std::is_array_v<core::rem_cvref_t<T>>, core::rem_cvref_t<T>, core::raw_t<T>>;

			template <typename T, typename = void>
			struct has_save_raw_ptr: std::false_type {};
			template <typename T>
			struct has_save_raw_ptr<
					T, std::void_t<decltype(std::declval<T&>().save_raw(
								 (const void*)nullptr, uint32_t{}, ser::serialization_type_id{}))>>: std::true_type {};

			template <typename T, typename = void>
			struct has_load_raw_ptr: std::false_type {};
			template <typename T>
			struct has_load_raw_ptr<
					T,
					std::void_t<decltype(std::declval<T&>().load_raw((void*)nullptr, uint32_t{}, ser::serialization_type_id{}))>>:
					std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_failed: std::false_type {};
			template <typename T>
			struct has_serializer_failed<T, std::void_t<decltype(static_cast<bool>(std::declval<const T&>().failed()))>>:
					std::true_type {};

			template <typename Serializer>
			GAIA_NODISCARD inline bool serializer_failed(const Serializer& s) {
				if constexpr (has_serializer_failed<Serializer>::value)
					return s.failed();
				else
					return false;
			}

			//! Writes \a totalBytes raw bytes to \a s in chunks aligned to 8 bytes so element alignment is preserved.
			//! \tparam Serializer Target serializer type providing save_raw.
			//! \param s Destination serializer.
			//! \param pData Pointer to the source byte buffer.
			//! \param totalBytes Total number of bytes to write.
			//! \param id Serialization type identifier passed to save_raw.
			template <typename Serializer>
			inline void save_raw_bytes(Serializer& s, const void* pData, size_t totalBytes, serialization_type_id id) {
				// Multiple of 8 so every fixed-width primitive alignment (1, 2, 4, 8) stays aligned across chunks.
				constexpr size_t MaxChunk = 0xFFFFFFF8U;
				const auto* pBytes = static_cast<const uint8_t*>(pData);
				while (totalBytes > 0) {
					const uint32_t chunk = totalBytes > MaxChunk ? (uint32_t)MaxChunk : (uint32_t)totalBytes;
					s.save_raw(pBytes, chunk, id);
					pBytes += chunk;
					totalBytes -= chunk;
				}
			}

			//! Reads \a totalBytes raw bytes from \a s in chunks aligned to 8 bytes so element alignment is preserved.
			//! \tparam Serializer Source serializer type providing load_raw.
			//! \param s Source serializer.
			//! \param pData Pointer to the destination byte buffer.
			//! \param totalBytes Total number of bytes to read.
			//! \param id Serialization type identifier passed to load_raw.
			template <typename Serializer>
			inline void load_raw_bytes(Serializer& s, void* pData, size_t totalBytes, serialization_type_id id) {
				constexpr size_t MaxChunk = 0xFFFFFFF8U;
				auto* pBytes = static_cast<uint8_t*>(pData);
				while (totalBytes > 0) {
					const uint32_t chunk = totalBytes > MaxChunk ? (uint32_t)MaxChunk : (uint32_t)totalBytes;
					s.load_raw(pBytes, chunk, id);
					if (serializer_failed(s))
						return;
					pBytes += chunk;
					totalBytes -= chunk;
				}
			}

			template <typename Serializer, typename T>
			GAIA_FORCEINLINE void save_trivial_value(Serializer& s, const T& value) {
				if constexpr (std::is_same_v<Serializer, serializer>)
					s.save_raw(value);
				else
					s.save(value);
			}

			template <typename Serializer, typename T>
			GAIA_FORCEINLINE void load_trivial_value(Serializer& s, T& value) {
				if constexpr (std::is_same_v<Serializer, serializer>)
					s.load_raw(value);
				else
					s.load(value);
			}

			template <typename Serializer, typename Elem>
			inline constexpr bool can_bulk_save_elem_v =
					!std::is_array_v<Elem> && !std::is_empty_v<Elem> && is_trivially_serializable<Elem>::value &&
					!has_func_save<Elem, Serializer&>::value && !has_tag_save<Serializer, Elem>::value;

			template <typename Serializer, typename Elem>
			inline constexpr bool can_bulk_load_elem_v =
					!std::is_array_v<Elem> && !std::is_empty_v<Elem> && is_trivially_serializable<Elem>::value &&
					!has_func_load<Elem, Serializer&>::value && !has_tag_load<Serializer, Elem>::value;

			template <typename Serializer, typename BeginT, typename EndT>
			constexpr bool can_bulk_save_range() noexcept {
				if constexpr (
						has_save_raw_ptr<Serializer>::value && std::is_pointer_v<BeginT> && std::is_same_v<BeginT, EndT>) {
					using Elem = std::remove_cv_t<std::remove_pointer_t<BeginT>>;
					return can_bulk_save_elem_v<Serializer, Elem>;
				} else {
					return false;
				}
			}

			template <typename Serializer, typename BeginT, typename EndT>
			constexpr bool can_bulk_load_range() noexcept {
				if constexpr (
						has_load_raw_ptr<Serializer>::value && std::is_pointer_v<BeginT> && std::is_same_v<BeginT, EndT> &&
						!std::is_const_v<std::remove_pointer_t<BeginT>>) {
					using Elem = std::remove_cv_t<std::remove_pointer_t<BeginT>>;
					return can_bulk_load_elem_v<Serializer, Elem>;
				} else {
					return false;
				}
			}

			template <typename Serializer, typename Elem>
			GAIA_FORCEINLINE void save_bulk_range(Serializer& s, const Elem* pBegin, size_t count) {
				if (count == 0)
					return;
				constexpr auto ElemId = ser::type_id<Elem>();
				if constexpr (ElemId == serialization_type_id::trivial_wrapper) {
					save_trivial_value(s, pBegin[0]);
					if (count > 1)
						save_raw_bytes(s, pBegin + 1, (count - 1) * sizeof(Elem), serialization_type_id::u8);
				} else {
					save_raw_bytes(s, pBegin, count * sizeof(Elem), ElemId);
				}
			}

			template <typename Serializer, typename Elem>
			GAIA_FORCEINLINE void load_bulk_range(Serializer& s, Elem* pBegin, size_t count) {
				if (count == 0)
					return;
				constexpr auto ElemId = ser::type_id<Elem>();
				if constexpr (ElemId == serialization_type_id::trivial_wrapper) {
					load_trivial_value(s, pBegin[0]);
					if (count > 1 && !serializer_failed(s))
						load_raw_bytes(s, pBegin + 1, (count - 1) * sizeof(Elem), serialization_type_id::u8);
				} else {
					load_raw_bytes(s, pBegin, count * sizeof(Elem), ElemId);
				}
			}

			template <typename Serializer, typename T>
			GAIA_FORCEINLINE void save_dispatch(Serializer& s, const T& arg);

			//! Forwards aggregate members into save_dispatch without generating per-type closure classes.
			template <typename Serializer>
			struct save_members_visitor {
				Serializer& s;

				template <typename... Members>
				GAIA_FORCEINLINE void operator()(Members&&... items) const {
					(save_dispatch(s, items), ...);
				}
			};

			// Keep forced inline so bin_stream callers retain devirtualization across container and struct dispatch.
			template <typename Serializer, typename T>
			GAIA_FORCEINLINE void save_dispatch(Serializer& s, const T& arg) {
				using U = dispatch_t<T>;

				// Custom save() has precedence
				if constexpr (has_func_save<U, Serializer&>::value) {
					arg.save(s);
				} else if constexpr (has_tag_save<Serializer, U>::value) {
					tag_invoke(save_v, s, static_cast<const U&>(arg));
				}
				// Fixed-size C-arrays
				else if constexpr (std::is_array_v<U>) {
					using Elem = std::remove_cv_t<std::remove_extent_t<U>>;
					if constexpr (has_save_raw_ptr<Serializer>::value && can_bulk_save_elem_v<Serializer, Elem>) {
						save_bulk_range(s, static_cast<const Elem*>(arg), std::extent_v<U>);
					} else {
						for (const auto& e: arg)
							save_dispatch(s, e);
					}
				}
				// Trivially serializable types
				else if constexpr (is_trivially_serializable<U>::value) {
					save_trivial_value(s, arg);
				}
				// Types which have size(), begin() and end() member functions
				else if constexpr (core::has_size_begin_end<U>::value) {
					const auto size = arg.size();
					save_trivial_value(s, size);

					using BeginT = decltype(std::as_const(arg).begin());
					using EndT = decltype(std::as_const(arg).end());
					if constexpr (can_bulk_save_range<Serializer, BeginT, EndT>()) {
						const auto* pBegin = std::as_const(arg).begin();
						const size_t count = (size_t)(std::as_const(arg).end() - pBegin);
						save_bulk_range(s, pBegin, count);
					} else {
						for (const auto& e: std::as_const(arg))
							save_dispatch(s, e);
					}
				}
				// Classes
				else if constexpr (std::is_class_v<U>) {
					// TODO: Handle contiguous blocks of trivially copyable types
					meta::each_member(GAIA_FWD(arg), save_members_visitor<Serializer>{s});
				} else
					static_assert(!sizeof(U), "Type is not supported for serialization, yet");
			}

			template <typename T, typename = void>
			struct has_func_max_size: std::false_type {};
			template <typename T>
			struct has_func_max_size<T, std::void_t<decltype(std::declval<const T&>().max_size())>>: std::true_type {};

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
			struct has_serializer_resize: std::false_type {};
			template <typename T>
			struct has_serializer_resize<T, std::void_t<decltype(std::declval<T&>().resize(uint32_t{}))>>: std::true_type {};

			template <typename T, typename = void>
			struct has_serializer_has_bytes: std::false_type {};
			template <typename T>
			struct has_serializer_has_bytes<
					T, std::void_t<decltype(static_cast<bool>(std::declval<const T&>().has_bytes()))>>: std::true_type {};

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

			template <typename Serializer, typename T>
			GAIA_FORCEINLINE void load_dispatch(Serializer& s, T& arg);

			//! Forwards aggregate members into load_dispatch without generating per-type closure classes.
			template <typename Serializer>
			struct load_members_visitor {
				Serializer& s;

				template <typename... Members>
				GAIA_FORCEINLINE void operator()(Members&&... items) const {
					(load_dispatch(s, items), ...);
				}
			};

			// Keep forced inline so bin_stream callers retain devirtualization across container and struct dispatch.
			template <typename Serializer, typename T>
			GAIA_FORCEINLINE void load_dispatch(Serializer& s, T& arg) {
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
					using Elem = std::remove_cv_t<std::remove_extent_t<U>>;
					if constexpr (has_load_raw_ptr<Serializer>::value && can_bulk_load_elem_v<Serializer, Elem>) {
						load_bulk_range(s, static_cast<Elem*>(arg), std::extent_v<U>);
					} else {
						for (auto& e: arg) {
							load_dispatch(s, e);
							if (serializer_failed(s))
								return;
						}
					}
				}
				// Trivially serializable types
				else if constexpr (is_trivially_serializable<U>::value) {
					load_trivial_value(s, arg);
				}
				// Types which have size(), begin() and end() member functions
				else if constexpr (core::has_size_begin_end<U>::value) {
					auto size = arg.size();
					using SizeType = decltype(size);
					size = SizeType{};
					load_trivial_value(s, size);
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

						using BeginT = decltype(arg.begin());
						using EndT = decltype(arg.end());
						if constexpr (can_bulk_load_range<Serializer, BeginT, EndT>()) {
							auto* pBegin = arg.begin();
							const size_t count = (size_t)(arg.end() - pBegin);
							load_bulk_range(s, pBegin, count);
						} else if constexpr (std::is_lvalue_reference_v<decltype(*std::declval<U&>().begin())>) {
							for (auto& e: arg) {
								load_dispatch(s, e);
								if (serializer_failed(s))
									return;
							}
						} else {
							// Proxy iterators (such as SoA views) return values, so write each loaded element back via operator[].
							uint32_t i = 0;
							for (auto e: arg) {
								load_dispatch(s, e);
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

						using BeginT = decltype(arg.begin());
						using EndT = decltype(arg.end());
						if constexpr (can_bulk_load_range<Serializer, BeginT, EndT>()) {
							load_bulk_range(s, arg.begin(), (size_t)requestedSize);
						} else if constexpr (std::is_lvalue_reference_v<decltype(*std::declval<U&>().begin())>) {
							GAIA_FOR(size) {
								load_dispatch(s, arg[i]);
								if (serializer_failed(s))
									return;
							}
						} else {
							// Proxy iterators (such as SoA views) return values, so write each loaded element back via operator[].
							GAIA_FOR(size) {
								elem_type val{};
								load_dispatch(s, val);
								if (serializer_failed(s))
									return;
								arg[i] = GAIA_MOV(val);
							}
						}
					}
				}
				// Classes
				else if constexpr (std::is_class_v<U>) {
					// TODO: Handle contiguous blocks of trivially copyable types
					meta::each_member(GAIA_FWD(arg), load_members_visitor<Serializer>{s});
				} else
					static_assert(!sizeof(U), "Type is not supported for serialization, yet");
			}

#if GAIA_ASSERT_ENABLED
			//! Verifies that serializing and deserializing \a arg at \a pos0 advances \a s identically without failing.
			//! Calls save_dispatch and load_dispatch directly to avoid backend recursion.
			template <typename Serializer, typename T>
			inline void check_roundtrip_at(Serializer& s, const T& arg, uint32_t pos0) {
				T tmp{};
				save_dispatch(s, arg);
				const auto pos1 = s.tell();
				s.seek(pos0);
				load_dispatch(s, tmp);
				GAIA_ASSERT(!serializer_failed(s));
				GAIA_ASSERT(s.tell() == pos1);
			}
#endif
			//! \endcond
		} // namespace detail
	} // namespace ser
} // namespace gaia
