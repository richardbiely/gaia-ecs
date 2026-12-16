#pragma once
#include "gaia/config/config.h"

#include <cstring>
#include <type_traits>

#include "gaia/cnt/darray.h"
#include "gaia/cnt/darray_ext.h"
#include "gaia/cnt/impl/array_utils.h"
#include "gaia/ser/impl/ser_dispatch.h"

namespace gaia {
	namespace ser {
		enum class serialization_type_id : uint8_t;

		namespace detail {
			//! \cond INTERNAL
			static constexpr uint32_t SerializationBufferCapacityIncreaseSize = 128U;

			template <typename DataContainer>
			//! In-memory binary read/write stream used by compile-time and runtime serializers.
			class ser_buffer_binary_impl {
			protected:
				//! Smallest capacity step. Capacity is rounded up to a multiple of it and grows geometrically beyond it.
				static constexpr uint32_t CapacityIncreaseSize = SerializationBufferCapacityIncreaseSize;

				//! Buffer holding raw data
				DataContainer m_data;
				//! Current position in the buffer
				uint32_t m_dataPos = 0;
				//! Sticky read/bounds failure flag
				bool m_failed = false;

				//! Zero-fills any unwritten gap before \a offset when the cursor jumped ahead of buffered bytes.
				GAIA_NOINLINE void zero_gap(uint32_t oldSize, uint32_t offset) {
					memset((void*)&m_data[oldSize], 0, offset - oldSize);
				}

			public:
				void reset() {
					m_dataPos = 0;
					m_failed = false;
					m_data.clear();
				}

				//! Returns true if a read or capacity overflow error occurred since the last reset/clear_error.
				GAIA_NODISCARD bool failed() const {
					return m_failed;
				}

				//! Marks the buffer stream as failed.
				void fail() {
					m_failed = true;
				}

				//! Clears the sticky failure state without modifying buffered bytes or cursor.
				void clear_error() {
					m_failed = false;
				}

				//! Returns the number of bytes written in the buffer
				GAIA_NODISCARD uint32_t bytes() const {
					return (uint32_t)m_data.size();
				}

				//! Returns true if there is no data written in the buffer
				GAIA_NODISCARD bool empty() const {
					return m_data.empty();
				}

				//! Returns the pointer to the data in the buffer
				GAIA_NODISCARD const auto* data() const {
					return m_data.data();
				}

				//! Makes sure there is enough capacity in our data container to hold another \a size bytes of data.
				//! Once the capacity is outgrown, it grows by half again, or to the next multiple of
				//! CapacityIncreaseSize above the required size when that is larger. Writing N bytes in small
				//! pieces therefore relocates the buffer O(log N) times.
				//! \param size Minimum number of bytes that must fit after the current position.
				void reserve(uint32_t size) {
					const auto nextSize64 = (uint64_t)m_dataPos + size;
					const uint32_t MaxBytes = m_data.max_size();
					if (nextSize64 > MaxBytes) {
						m_failed = true;
						return;
					}

					const auto nextSize = (uint32_t)nextSize64;
					const auto cap = (uint32_t)m_data.capacity();
					if (nextSize <= cap)
						return;

					const auto minCap64 = (uint64_t)((nextSize / CapacityIncreaseSize) * CapacityIncreaseSize) + CapacityIncreaseSize;
					const auto clampedMinCap = minCap64 > MaxBytes ? (uint32_t)MaxBytes : (uint32_t)minCap64;
					m_data.reserve(cnt::detail::resize_capacity(cnt::ResizePolicy::Scale, cap, clampedMinCap, MaxBytes));
				}

				//! Resizes the internal buffer to \a size bytes.
				//! Any newly added bytes are zero-initialized.
				//! \param size Position in the buffer to move to.
				void resize(uint32_t size) {
					if (size > m_data.max_size()) {
						m_failed = true;
						return;
					}
					const auto oldSize = (uint32_t)m_data.size();
					m_data.resize(size);
					if (size > oldSize)
						memset((void*)&m_data[oldSize], 0, size - oldSize);
				}

				//! Writes \a size zero bytes at the current position and advances the cursor.
				//! \param size Number of zero bytes to write.
				void write_zero(uint32_t size) {
					if (m_failed || size == 0)
						return;

					reserve(size);
					if (m_failed)
						return;

					const auto oldSize = (uint32_t)m_data.size();
					const auto cnt = m_dataPos + size;
					const auto zeroFrom = m_dataPos > oldSize ? oldSize : m_dataPos;
					if (cnt > oldSize)
						m_data.resize(cnt);
					memset((void*)&m_data[zeroFrom], 0, cnt - zeroFrom);

					m_dataPos += size;
				}

				//! Changes the current position in the buffer.
				//! \param pos Position in the buffer to move to.
				void seek(uint32_t pos) {
					m_dataPos = pos;
				}

				//! Advances \a size bytes from the current buffer position.
				//! \param size Number of bytes to skip
				void skip(uint32_t size) {
					const auto nextPos64 = (uint64_t)m_dataPos + size;
					constexpr uint64_t MaxBytes = (uint64_t)uint32_t(-1);
					if (nextPos64 > MaxBytes) {
						m_failed = true;
						return;
					}
					m_dataPos = (uint32_t)nextPos64;
				}

				//! Returns the current position in the buffer
				GAIA_NODISCARD uint32_t tell() const {
					return m_dataPos;
				}

				//! Writes a trivially serializable \a value directly to the buffer.
				//! \tparam T Trivially serializable type.
				//! \param value Value to store.
				template <typename T>
				void save_trivial(const T& value) {
					if (m_failed)
						return;
					reserve((uint32_t)sizeof(T));
					if (m_failed)
						return;

					const auto oldSize = (uint32_t)m_data.size();
					const auto cnt = m_dataPos + (uint32_t)sizeof(T);
					if (cnt > oldSize) {
						m_data.resize(cnt);
						if GAIA_UNLIKELY (m_dataPos > oldSize)
							zero_gap(oldSize, m_dataPos);
					}
					mem::unaligned_ref<T> mem((void*)&m_data[m_dataPos]);
					mem = value;

					m_dataPos += (uint32_t)sizeof(T);
				}

				//! Writes \a value to the buffer.
				//! \tparam T Serializable type.
				//! \param value Value to store.
				template <typename T>
				void save(const T& value) {
					using U = dispatch_t<T>;
					if constexpr (
							is_trivially_serializable<U>::value && !has_func_save<U, ser_buffer_binary_impl&>::value &&
							!has_tag_save<ser_buffer_binary_impl, U>::value) {
						save_trivial(value);
					} else {
						save_dispatch(*this, value, [](auto& writer, const auto& item) {
							writer.save_trivial(item);
						});
					}
				}

				//! Writes \a size bytes of data starting at the address \a pSrc to the buffer
				//! \param pSrc Pointer to serialized data
				//! \param size Size of serialized data in bytes
				//! \param id Type of serialized data
				void save_raw(const void* pSrc, uint32_t size, [[maybe_unused]] ser::serialization_type_id id) {
					if (m_failed || size == 0)
						return;

					reserve(size);
					if (m_failed)
						return;

					// Copy "size" bytes of raw data starting at pSrc
					const auto oldSize = (uint32_t)m_data.size();
					const auto cnt = m_dataPos + size;
					if (cnt > oldSize) {
						m_data.resize(cnt);
						if GAIA_UNLIKELY (m_dataPos > oldSize)
							zero_gap(oldSize, m_dataPos);
					}
					memcpy((void*)&m_data[m_dataPos], pSrc, size);

					m_dataPos += size;
				}

				//! Loads a trivially serializable \a value directly from the buffer.
				//! \tparam T Trivially serializable type.
				//! \param[out] value Value to load.
				template <typename T>
				void load_trivial(T& value) {
					const auto totalBytes = bytes();
					if (m_failed || m_dataPos > totalBytes || (uint64_t)sizeof(T) > (uint64_t)(totalBytes - m_dataPos)) {
						m_failed = true;
						if constexpr (std::is_default_constructible_v<T> && std::is_assignable_v<T&, T>)
							value = T{};
						else if constexpr (std::is_trivially_copyable_v<T>)
							memset(&value, 0, sizeof(T));
						return;
					}

					const auto& cdata = std::as_const(m_data);
					value = mem::unaligned_ref<T>((void*)&cdata[m_dataPos]);

					m_dataPos += (uint32_t)sizeof(T);
				}

				//! Loads \a value from the buffer.
				//! \tparam T Deserializable type.
				//! \param[out] value Value to load.
				template <typename T>
				void load(T& value) {
					using U = dispatch_t<T>;
					if constexpr (
							is_trivially_serializable<U>::value && !has_func_load<U, ser_buffer_binary_impl&>::value &&
							!has_tag_load<ser_buffer_binary_impl, U>::value) {
						load_trivial(value);
					} else {
						load_dispatch(*this, value, [](auto& reader, auto& item) {
							reader.load_trivial(item);
						});
					}
				}

				//! Loads \a size bytes of data from the buffer and writes it to the address \a pDst
				//! \param[out] pDst Pointer to where deserialized data is written
				//! \param size Size of serialized data in bytes
				//! \param id Type of serialized data
				void load_raw(void* pDst, uint32_t size, [[maybe_unused]] ser::serialization_type_id id) {
					if (m_failed) {
						if (pDst != nullptr && size > 0)
							memset(pDst, 0, size);
						return;
					}
					if (size == 0)
						return;

					const auto totalBytes = bytes();
					if (pDst == nullptr || m_dataPos > totalBytes || size > totalBytes - m_dataPos) {
						m_failed = true;
						if (pDst != nullptr)
							memset(pDst, 0, size);
						return;
					}

					const auto& cdata = std::as_const(m_data);
					memmove(pDst, (const void*)&cdata[m_dataPos], size);

					m_dataPos += size;
				}
			};
			//! \endcond
		} // namespace detail

		//! Storage used by ser_buffer_binary. The first SerializationBufferCapacityIncreaseSize bytes live inline.
		using ser_buffer_binary_storage = gaia::cnt::darray_ext<uint8_t, detail::SerializationBufferCapacityIncreaseSize>;
		//! Dynamic storage used by ser_buffer_binary_dyn.
		using ser_buffer_binary_storage_dyn = gaia::cnt::darray<uint8_t>;

		//! Minimal in-memory binary serializer.
		//! It stores raw bytes only (no schema, versioning, or type metadata).
		//! Small buffers stay in inline storage, larger ones grow geometrically on the heap.
		class ser_buffer_binary: public detail::ser_buffer_binary_impl<ser_buffer_binary_storage> {};
		//! Same API as ser_buffer_binary, but backed by fully dynamic storage.
		class ser_buffer_binary_dyn: public detail::ser_buffer_binary_impl<ser_buffer_binary_storage_dyn> {};
	} // namespace ser
} // namespace gaia
