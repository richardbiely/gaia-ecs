#pragma once
#include "gaia/config/config.h"

#include <cstring>
#include <type_traits>
#include <utility>

#include "gaia/core/utility.h"
#include "gaia/ser/impl/ser_dispatch.h"
#include "gaia/ser/ser_buffer_binary.h"
#include "gaia/ser/ser_common.h"

namespace gaia {
	namespace ser {
		//! Type-erased callback that writes raw serialized bytes.
		using save_raw_fn = void (*)(void*, const void*, uint32_t, serialization_type_id);
		//! Type-erased callback that reads raw serialized bytes.
		using load_raw_fn = void (*)(void*, void*, uint32_t, serialization_type_id);
		//! Type-erased callback that returns the backing data pointer.
		using data_fn = const char* (*)(const void*);
		//! Type-erased callback that resets a backend.
		using reset_fn = void (*)(void*);
		//! Type-erased callback that returns the current cursor.
		using tell_fn = uint32_t (*)(const void*);
		//! Type-erased callback that returns the byte count.
		using bytes_fn = uint32_t (*)(const void*);
		//! Type-erased callback that moves the cursor.
		using seek_fn = void (*)(void*, uint32_t);
		//! Type-erased callback that resizes buffered byte count.
		using resize_fn = void (*)(void*, uint32_t);
		//! Type-erased callback that queries sticky failure state.
		using failed_fn = bool (*)(const void*);
		//! Type-erased callback that marks a backend as failed.
		using fail_fn = void (*)(void*);

		//! Opaque runtime serializer context passed around as a single object.
		struct serializer_ctx {
			//! Opaque backend instance.
			void* user = nullptr;
			//! Raw-write callback.
			save_raw_fn save_raw = nullptr;
			//! Raw-read callback.
			load_raw_fn load_raw = nullptr;
			//! Optional backing-data callback.
			data_fn data = nullptr;
			//! Optional reset callback.
			reset_fn reset = nullptr;
			//! Cursor-query callback.
			tell_fn tell = nullptr;
			//! Optional byte-count callback.
			bytes_fn bytes = nullptr;
			//! Cursor-movement callback.
			seek_fn seek = nullptr;
			//! Optional resize callback.
			resize_fn resize = nullptr;
			//! Optional sticky failure query callback.
			failed_fn failed = nullptr;
			//! Optional failure-marking callback.
			fail_fn fail = nullptr;
		};

		namespace detail {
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
			struct has_data_ptr: std::false_type {};
			template <typename T>
			struct has_data_ptr<T, std::void_t<decltype(std::declval<const T&>().data())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_reset_fn: std::false_type {};
			template <typename T>
			struct has_reset_fn<T, std::void_t<decltype(std::declval<T&>().reset())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_tell_fn: std::false_type {};
			template <typename T>
			struct has_tell_fn<T, std::void_t<decltype(std::declval<const T&>().tell())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_bytes_fn: std::false_type {};
			template <typename T>
			struct has_bytes_fn<T, std::void_t<decltype(std::declval<const T&>().bytes())>>: std::true_type {};

			template <typename T, typename = void>
			struct has_seek_fn: std::false_type {};
			template <typename T>
			struct has_seek_fn<T, std::void_t<decltype(std::declval<T&>().seek(uint32_t{}))>>: std::true_type {};

			template <typename T, typename = void>
			struct has_resize_fn: std::false_type {};
			template <typename T>
			struct has_resize_fn<T, std::void_t<decltype(std::declval<T&>().resize(uint32_t{}))>>: std::true_type {};

			template <typename T, typename = void>
			struct has_failed_fn: std::false_type {};
			template <typename T>
			struct has_failed_fn<T, std::void_t<decltype(static_cast<bool>(std::declval<const T&>().failed()))>>:
					std::true_type {};

			template <typename T, typename = void>
			struct has_fail_fn: std::false_type {};
			template <typename T>
			struct has_fail_fn<T, std::void_t<decltype(std::declval<T&>().fail())>>: std::true_type {};
		} // namespace detail

		//! Runtime serializer type-erased handle.
		//! Traversal logic is shared with compile-time serialization, while raw I/O is delegated
		//! through function pointers bound to a concrete serializer instance.
		//! This is a binary traversal API. JSON document I/O uses ser::ser_json.
		struct serializer {
			//! Bound backend context and callback table.
			serializer_ctx m_ctx{};
			//! Sticky failure flag tracking deserialization or bounds errors.
			bool m_failed = false;

			serializer() = default;

			//! Creates a serializer from an existing callback context.
			//! \param ctx Backend context to copy.
			explicit serializer(const serializer_ctx& ctx): m_ctx(ctx) {}

			//! Returns true when the serializer or its bound backend has recorded a failure.
			GAIA_NODISCARD bool failed() const {
				return m_failed || (m_ctx.failed != nullptr && m_ctx.failed(m_ctx.user));
			}

			//! Marks the serializer and its bound backend as failed.
			void fail() {
				m_failed = true;
				if (m_ctx.fail != nullptr)
					m_ctx.fail(m_ctx.user);
			}

			//! Returns true when the bound backend reports total buffered byte size via bytes().
			GAIA_NODISCARD bool has_bytes() const {
				return m_ctx.bytes != nullptr;
			}

			//! Checks whether mandatory backend callbacks are bound.
			//! \return True when save, load, tell, and seek are available.
			GAIA_NODISCARD bool valid() const {
				return m_ctx.user != nullptr && m_ctx.save_raw != nullptr && m_ctx.load_raw != nullptr &&
							 m_ctx.tell != nullptr && m_ctx.seek != nullptr;
			}

			//! Serializes a value through generic traversal.
			//! \tparam T Value type.
			//! \param arg Value to serialize.
			template <typename T>
			void save(const T& arg) {
				auto saveTrivial = [](auto& serializer, const auto& value) {
					serializer.save_raw(value);
				};
				detail::save_dispatch(*this, arg, saveTrivial);
			}

			//! Deserializes a value through generic traversal.
			//! \tparam T Value type.
			//! \param[out] arg Destination value.
			template <typename T>
			void load(T& arg) {
				auto loadTrivial = [](auto& serializer, auto& value) {
					serializer.load_raw(value);
				};
				detail::load_dispatch(*this, arg, loadTrivial);
			}

#if GAIA_ASSERT_ENABLED
			template <typename T>
			void check(const T& arg) {
				T tmp{};

				// Make sure that we write just as many bytes as we read.
				// If positions are the same there is a good chance that save and load match.
				const auto pos0 = tell();
				const auto bytes0 = bytes();
				if (m_ctx.resize != nullptr && pos0 >= bytes0) {
					save(arg);
					const auto pos1 = tell();
					seek(pos0);
					load(tmp);
					const auto pos2 = tell();
					GAIA_ASSERT(!failed());
					GAIA_ASSERT(pos2 == pos1);

					// Return back to the original cursor and byte count so unused check bytes do not leak.
					seek(pos0);
					resize(bytes0);
					return;
				}

				// Fall back to an isolated scratch buffer when the backend cannot shrink or has unread trailing bytes.
				ser_buffer_binary scratch;
				auto scratchSer = serializer::bind(scratch);
				scratchSer.save(arg);
				const auto pos1 = scratchSer.tell();
				scratchSer.seek(0);
				scratchSer.load(tmp);
				const auto pos2 = scratchSer.tell();
				GAIA_ASSERT(!scratchSer.failed());
				GAIA_ASSERT(pos2 == pos1);
			}
#endif

			//! Writes the object representation of a typed value.
			//! \tparam T Value type.
			//! \param value Value to write.
			template <typename T>
			void save_raw(const T& value) {
				save_raw(&value, sizeof(value), ser::type_id<T>());
			}

			//! Reads an object representation into a typed value.
			//! \tparam T Value type.
			//! \param[out] value Destination value.
			template <typename T>
			void load_raw(T& value) {
				load_raw(&value, sizeof(value), ser::type_id<T>());
			}

			//! Writes raw bytes through the bound backend.
			//! \param src Source bytes.
			//! \param size Number of bytes.
			//! \param id Serialization representation.
			void save_raw(const void* src, uint32_t size, serialization_type_id id) {
				GAIA_ASSERT(m_ctx.save_raw != nullptr);
				if (failed())
					return;
				m_ctx.save_raw(m_ctx.user, src, size, id);
				if (m_ctx.failed != nullptr && m_ctx.failed(m_ctx.user))
					m_failed = true;
			}

			//! Reads raw bytes through the bound backend.
			//! \param[out] src Destination bytes.
			//! \param size Number of bytes.
			//! \param id Serialization representation.
			void load_raw(void* src, uint32_t size, serialization_type_id id) {
				GAIA_ASSERT(m_ctx.load_raw != nullptr);
				if (failed()) {
					if (src != nullptr && size > 0)
						memset(src, 0, size);
					return;
				}
				m_ctx.load_raw(m_ctx.user, src, size, id);
				if (m_ctx.failed != nullptr && m_ctx.failed(m_ctx.user))
					m_failed = true;
			}

			//! Returns the backend data pointer when exposed.
			//! \return Backing data pointer, or null when unsupported.
			GAIA_NODISCARD const char* data() const {
				if (m_ctx.data == nullptr)
					return nullptr;
				return m_ctx.data(m_ctx.user);
			}

			//! Resets the backend when supported.
			void reset() {
				m_failed = false;
				if (m_ctx.reset == nullptr)
					return;
				m_ctx.reset(m_ctx.user);
			}

			//! Returns the current backend cursor.
			//! \return Cursor position in bytes.
			GAIA_NODISCARD uint32_t tell() const {
				GAIA_ASSERT(m_ctx.tell != nullptr);
				return m_ctx.tell(m_ctx.user);
			}

			//! Returns the backend byte count when exposed.
			//! \return Byte count, or zero when unsupported.
			GAIA_NODISCARD uint32_t bytes() const {
				if (m_ctx.bytes == nullptr)
					return 0;
				return m_ctx.bytes(m_ctx.user);
			}

			//! Moves the backend cursor.
			//! \param pos Absolute byte position.
			void seek(uint32_t pos) {
				GAIA_ASSERT(m_ctx.seek != nullptr);
				m_ctx.seek(m_ctx.user, pos);
			}

			//! Resizes buffered bytes when supported by the bound backend.
			//! \param size New byte size.
			void resize(uint32_t size) {
				if (m_ctx.resize != nullptr)
					m_ctx.resize(m_ctx.user, size);
			}

			//! Creates a callback context bound to a concrete backend.
			//! \tparam TSerializer Backend type.
			//! \param obj Backend instance that must outlive the context.
			//! \return Type-erased callback context.
			template <typename TSerializer>
			static serializer_ctx bind_ctx(TSerializer& obj) {
				static_assert(detail::has_save_raw_ptr<TSerializer>::value, "Serializer must expose save_raw(ptr,size,id)");
				static_assert(detail::has_load_raw_ptr<TSerializer>::value, "Serializer must expose load_raw(ptr,size,id)");
				static_assert(detail::has_tell_fn<TSerializer>::value, "Serializer must expose tell()");
				static_assert(detail::has_seek_fn<TSerializer>::value, "Serializer must expose seek(pos)");

				serializer_ctx ctx;
				ctx.user = &obj;
				ctx.save_raw = [](void* ctx, const void* src, uint32_t size, serialization_type_id id) {
					auto& s = *reinterpret_cast<TSerializer*>(ctx);
					s.save_raw(src, size, id);
				};
				ctx.load_raw = [](void* ctx, void* src, uint32_t size, serialization_type_id id) {
					auto& s = *reinterpret_cast<TSerializer*>(ctx);
					s.load_raw(src, size, id);
				};

				if constexpr (detail::has_data_ptr<TSerializer>::value) {
					ctx.data = [](const void* ctx) {
						const auto& s = *reinterpret_cast<const TSerializer*>(ctx);
						return (const char*)s.data();
					};
				}

				if constexpr (detail::has_reset_fn<TSerializer>::value) {
					ctx.reset = [](void* ctx) {
						auto& s = *reinterpret_cast<TSerializer*>(ctx);
						s.reset();
					};
				}

				ctx.tell = [](const void* ctx) {
					const auto& s = *reinterpret_cast<const TSerializer*>(ctx);
					return (uint32_t)s.tell();
				};

				if constexpr (detail::has_bytes_fn<TSerializer>::value) {
					ctx.bytes = [](const void* ctx) {
						const auto& s = *reinterpret_cast<const TSerializer*>(ctx);
						return (uint32_t)s.bytes();
					};
				}

				ctx.seek = [](void* ctx, uint32_t pos) {
					auto& s = *reinterpret_cast<TSerializer*>(ctx);
					s.seek(pos);
				};

				if constexpr (detail::has_resize_fn<TSerializer>::value) {
					ctx.resize = [](void* ctx, uint32_t size) {
						auto& s = *reinterpret_cast<TSerializer*>(ctx);
						s.resize(size);
					};
				}

				if constexpr (detail::has_failed_fn<TSerializer>::value) {
					ctx.failed = [](const void* ctx) {
						const auto& s = *reinterpret_cast<const TSerializer*>(ctx);
						return (bool)s.failed();
					};
				}

				if constexpr (detail::has_fail_fn<TSerializer>::value) {
					ctx.fail = [](void* ctx) {
						auto& s = *reinterpret_cast<TSerializer*>(ctx);
						s.fail();
					};
				}

				return ctx;
			}

			//! Creates a runtime serializer bound to a concrete backend.
			//! \tparam TSerializer Backend type.
			//! \param obj Backend instance that must outlive the serializer.
			//! \return Bound runtime serializer.
			template <typename TSerializer>
			static serializer bind(TSerializer& obj) {
				return serializer(bind_ctx(obj));
			}
		};

		//! Returns a runtime serializer handle as-is.
		//! \param s Serializer handle to return.
		//! \return The supplied serializer handle.
		inline serializer make_serializer(serializer s) {
			return s;
		}

		//! Binds an object exposing save_raw/load_raw/tell/seek into a runtime serializer handle.
		//! \tparam TSerializer Backend type.
		//! \param s Backend instance that must outlive the serializer.
		//! \return Bound runtime serializer.
		template <typename TSerializer>
		inline serializer make_serializer(TSerializer& s) {
			return serializer::bind(s);
		}
	} // namespace ser
} // namespace gaia
