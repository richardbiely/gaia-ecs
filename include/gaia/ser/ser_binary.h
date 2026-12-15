#pragma once
#include "gaia/config/config.h"

#include <cstring>

#include "gaia/mem/mem_alloc.h"
#include "gaia/ser/ser_buffer_binary.h"
#include "gaia/ser/ser_rt.h"

namespace gaia {
	namespace ser {
		//! Default in-memory binary backend used by ECS world/runtime serialization.
		//! Provides aligned raw read/write and can be wrapped into serializer via make_serializer().
		class bin_stream {
			ser_buffer_binary m_buffer;

			//! Makes sure write cursor is aligned, zero-fills any padding, and ensures enough capacity
			void align_write(uint32_t size, serialization_type_id id) {
				if (m_buffer.failed())
					return;

				const auto pos = m_buffer.tell();
				const auto alignBytes = serialization_type_size(id, size);
				const auto posAligned64 = mem::align((uint64_t)pos, (uint64_t)alignBytes);
				constexpr uint64_t MaxBytes = (uint64_t)uint32_t(-1);
				if (posAligned64 > MaxBytes) {
					m_buffer.fail();
					return;
				}
				const auto offset = (uint32_t)(posAligned64 - pos);
				const auto needed = (uint64_t)offset + size;
				if (needed > MaxBytes) {
					m_buffer.fail();
					return;
				}
				m_buffer.reserve((uint32_t)needed);
				if (!m_buffer.failed() && offset > 0)
					m_buffer.write_zero(offset);
			}

			//! Validates read alignment and remaining bytes before advancing cursor
			bool align_read(uint32_t size, serialization_type_id id) {
				if (m_buffer.failed())
					return false;

				const auto pos = m_buffer.tell();
				const auto totalBytes = m_buffer.bytes();
				if (pos > totalBytes) {
					m_buffer.fail();
					return false;
				}

				const auto alignBytes = serialization_type_size(id, size);
				const auto posAligned64 = mem::align((uint64_t)pos, (uint64_t)alignBytes);
				if (posAligned64 > totalBytes || size > totalBytes - posAligned64) {
					m_buffer.fail();
					return false;
				}

				const auto offset = (uint32_t)(posAligned64 - pos);
				if (offset > 0)
					m_buffer.skip(offset);
				return true;
			}

		public:
			//! Writes raw bytes with type-aware alignment.
			void save_raw(const void* src, uint32_t size, serialization_type_id id) {
				align_write(size, id);
				if (m_buffer.failed())
					return;
				m_buffer.save_raw((const char*)src, size, id);
			}

			//! Reads raw bytes with type-aware alignment.
			void load_raw(void* src, uint32_t size, serialization_type_id id) {
				if (!align_read(size, id)) {
					if (src != nullptr && size > 0)
						memset(src, 0, size);
					return;
				}
				m_buffer.load_raw((char*)src, size, id);
			}

			//! Returns pointer to serialized bytes.
			const char* data() const {
				return (const char*)m_buffer.data();
			}

			//! Clears buffered data and resets stream position.
			void reset() {
				m_buffer.reset();
			}

			//! Returns current stream cursor position in bytes.
			uint32_t tell() const {
				return m_buffer.tell();
			}

			//! Returns total buffered byte count.
			uint32_t bytes() const {
				return m_buffer.bytes();
			}

			//! Moves stream cursor to an absolute byte position.
			void seek(uint32_t pos) {
				m_buffer.seek(pos);
			}

			//! Resizes underlying buffered byte count.
			void resize(uint32_t size) {
				m_buffer.resize(size);
			}

			//! Returns true when a read/alignment bounds error occurred since last reset.
			GAIA_NODISCARD bool failed() const {
				return m_buffer.failed();
			}

			//! Marks stream as failed.
			void fail() {
				m_buffer.fail();
			}

			//! Clears the sticky failure state.
			void clear_error() {
				m_buffer.clear_error();
			}

			//! Convenience typed save routed through serializer traversal.
			template <typename T>
			void save(const T& data) {
				auto s = make_serializer(*this);
				s.save(data);
			}

			//! Convenience typed load routed through serializer traversal.
			template <typename T>
			void load(T& data) {
				auto s = make_serializer(*this);
				s.load(data);
			}
		};
	} // namespace ser
} // namespace gaia
