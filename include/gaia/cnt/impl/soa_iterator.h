#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <type_traits>

#include "gaia/core/iterator.h"
#include "gaia/mem/data_layout_policy.h"

namespace gaia {
	namespace cnt {
		//! \cond INTERNAL
		namespace detail {
			//! Shared random-access iterator for SoA array containers.
			//! \tparam T Element type stored by the container.
			//! \tparam IsConst Whether the iterator views immutable storage.
			template <typename T, bool IsConst>
			struct soa_iterator {
				//! Element type stored by the container.
				using value_type = T;
				using pointer = void;
				using reference = T;
				//! Type used for iterator differences.
				using difference_type = int32_t;
				//! Unsigned type used for sizes and indices.
				using size_type = uint32_t;

				using iterator = soa_iterator;
				//! Iterator category exposed by the container.
				using iterator_category = core::random_access_iterator_tag;

			private:
				using byte_ptr = std::conditional_t<IsConst, const uint8_t*, uint8_t*>;

				byte_ptr m_ptr;
				size_type m_cnt;
				size_type m_idx;

			public:
				soa_iterator(byte_ptr ptr, size_type cnt, size_type idx): m_ptr(ptr), m_cnt(cnt), m_idx(idx) {}

				T operator*() const {
					return mem::data_view_policy<T::gaia_Data_Layout, T>::get({m_ptr, m_cnt}, m_idx);
				}
				auto operator->() const {
					return typename mem::data_view_policy<T::gaia_Data_Layout, T>::arrow_proxy{**this};
				}
				T operator[](difference_type offset) const {
					return *(*this + offset);
				}

				iterator& operator+=(difference_type diff) {
					m_idx = (size_type)((difference_type)m_idx + diff);
					return *this;
				}
				iterator& operator-=(difference_type diff) {
					m_idx = (size_type)((difference_type)m_idx - diff);
					return *this;
				}
				iterator& operator++() {
					++m_idx;
					return *this;
				}
				iterator operator++(int) {
					iterator temp(*this);
					++*this;
					return temp;
				}
				iterator& operator--() {
					--m_idx;
					return *this;
				}
				iterator operator--(int) {
					iterator temp(*this);
					--*this;
					return temp;
				}

				iterator operator+(difference_type offset) const {
					return iterator(m_ptr, m_cnt, (size_type)((difference_type)m_idx + offset));
				}
				iterator operator-(difference_type offset) const {
					return iterator(m_ptr, m_cnt, (size_type)((difference_type)m_idx - offset));
				}
				difference_type operator-(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return (difference_type)(m_idx - other.m_idx);
				}

				GAIA_NODISCARD bool operator==(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return m_idx == other.m_idx;
				}
				GAIA_NODISCARD bool operator!=(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return m_idx != other.m_idx;
				}
				GAIA_NODISCARD bool operator>(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return m_idx > other.m_idx;
				}
				GAIA_NODISCARD bool operator>=(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return m_idx >= other.m_idx;
				}
				GAIA_NODISCARD bool operator<(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return m_idx < other.m_idx;
				}
				GAIA_NODISCARD bool operator<=(const iterator& other) const {
					GAIA_ASSERT(m_ptr == other.m_ptr);
					return m_idx <= other.m_idx;
				}
			};
		} // namespace detail
		//! \endcond
	} // namespace cnt
} // namespace gaia
