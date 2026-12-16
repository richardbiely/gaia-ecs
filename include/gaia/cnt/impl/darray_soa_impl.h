#pragma once
#include "gaia/config/config.h"

#include <cstddef>
#include <initializer_list>
#include <type_traits>
#include <utility>

#include "gaia/cnt/impl/array_utils.h"
#include "gaia/core/iterator.h"
#include "gaia/core/utility.h"
#include "gaia/mem/data_layout_policy.h"
#include "gaia/mem/mem_sani.h"
#include "gaia/mem/mem_utils.h"

namespace gaia {
	namespace cnt {
		//! \cond INTERNAL
		namespace darr_soa_detail {
			using difference_type = int32_t;
			using size_type = uint32_t;
		} // namespace darr_soa_detail
		//! \endcond

		//! \cond INTERNAL
		template <typename T>
		struct darr_soa_iterator {
			//! Element type stored by the container.
			using value_type = T;
			// using pointer = T*; not supported
			// using reference = T&; not supported
			//! Type used for iterator differences.
			using difference_type = darr_soa_detail::difference_type;
			//! Unsigned type used for sizes and indices.
			using size_type = darr_soa_detail::size_type;

			using iterator = darr_soa_iterator;
			//! Iterator category exposed by the container.
			using iterator_category = core::random_access_iterator_tag;

		private:
			uint8_t* m_ptr;
			size_type m_cnt;
			size_type m_idx;

		public:
			darr_soa_iterator(uint8_t* ptr, size_type cnt, size_type idx): m_ptr(ptr), m_cnt(cnt), m_idx(idx) {}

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

		template <typename T>
		struct const_darr_soa_iterator {
			using value_type = T;
			// using pointer = T*; not supported
			// using reference = T&; not supported
			using difference_type = darr_soa_detail::difference_type;
			using size_type = darr_soa_detail::size_type;

			using iterator = const_darr_soa_iterator;
			using iterator_category = core::random_access_iterator_tag;

		private:
			const uint8_t* m_ptr;
			size_type m_cnt;
			size_type m_idx;

		public:
			const_darr_soa_iterator(const uint8_t* ptr, size_type cnt, size_type idx): m_ptr(ptr), m_cnt(cnt), m_idx(idx) {}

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
		//! \endcond

		//! Array with variable size of elements of type \tparam T allocated on heap.
		//! Interface compatiblity with std::vector where it matters.
		//! Can be used only with SoA types.
		template <typename T, typename Allocator = mem::DefaultAllocatorAdaptor>
		class darr_soa {
			static_assert(mem::is_soa_layout_v<T>, "darr_soa can be used only with soa types");

		public:
			//! Element type stored by the container.
			using value_type = T;
			//! Mutable element reference type.
			using reference = T&;
			//! Read-only element reference type.
			using const_reference = const T&;
			//! Mutable element pointer type.
			using pointer = T*;
			//! Read-only element pointer type.
			using const_pointer = const T*;
			//! Data-layout access policy used by the container.
			using view_policy = mem::data_view_policy_soa<T::gaia_Data_Layout, T>;
			//! Type used for iterator differences.
			using difference_type = darr_soa_detail::difference_type;
			//! Unsigned type used for sizes and indices.
			using size_type = darr_soa_detail::size_type;

			//! Mutable random-access iterator type.
			using iterator = darr_soa_iterator<T>;
			//! Read-only random-access iterator type.
			using const_iterator = const_darr_soa_iterator<T>;
			//! Mutable reverse random-access iterator type.
			using reverse_iterator = core::reverse_iterator<iterator, difference_type>;
			//! Read-only reverse random-access iterator type.
			using const_reverse_iterator = core::reverse_iterator<const_iterator, difference_type>;
			//! Iterator category exposed by the container.
			using iterator_category = core::random_access_iterator_tag;

		private:
			uint8_t* m_pData = nullptr;
			size_type m_cnt = size_type(0);
			size_type m_cap = size_type(0);

			void try_grow() {
				const auto cnt = size();
				const auto cap = capacity();

				// Unless we reached the capacity don't do anything
				if GAIA_LIKELY (cap != 0 && cnt < cap)
					return;

				// If no data is allocated go with at least 4 elements
				if GAIA_UNLIKELY (m_pData == nullptr) {
					m_pData = view_policy::template alloc<Allocator>(m_cap = detail::append_capacity(0, max_size()));
					view_policy::mem_add_block(m_pData, m_cap, cnt);
					return;
				}

				// We increase the capacity in multiples of 1.5 which is about the golden ratio (1.618).
				// This effectively means we prefer more frequent allocations over memory fragmentation.
				m_cap = detail::append_capacity(cap, max_size());

				auto* pDataOld = m_pData;
				m_pData = view_policy::template alloc<Allocator>(m_cap);
				view_policy::mem_add_block(m_pData, m_cap, cnt);
				mem::move_elements<T, true>(m_pData, pDataOld, cnt, 0, m_cap, cap);
				view_policy::template free<Allocator>(pDataOld, cap, cnt);
			}

		public:
			darr_soa() noexcept = default;
			//! Constructs a value-initialized container.
			darr_soa(core::zero_t) noexcept {}

			//! Constructs a container with copies of a value.
			//! \param count Number of elements.
			//! \param value Value assigned to each new element.
			darr_soa(size_type count, const_reference value) {
				resize(count, value);
			}

			//! Constructs a container with the requested number of value-initialized elements.
			//! \param count Number of elements.
			darr_soa(size_type count) {
				resize(count);
			}

			//! Constructs a container from an iterator range.
			//! \tparam InputIt Input iterator type.
			//! \param first Iterator to the first source element.
			//! \param last Iterator one past the last source element.
			template <typename InputIt>
			darr_soa(InputIt first, InputIt last) {
				const auto count = (size_type)core::distance(first, last);
				resize(count);

				for (size_type i = 0; i < count; ++i, ++first)
					operator[](i) = *first;
			}

			//! Constructs a container from an initializer list.
			//! \param il Initializer list supplying the elements.
			darr_soa(std::initializer_list<T> il): darr_soa(il.begin(), il.end()) {}

			//! Copy-constructs a container.
			//! \param other Container to copy or move from.
			darr_soa(const darr_soa& other): darr_soa(other.begin(), other.end()) {}

			//! Move-constructs a container.
			//! \param other Container to copy or move from.
			darr_soa(darr_soa&& other) noexcept {
				// This is a newly constructed object.
				// It can't have any memory allocated, yet.
				GAIA_ASSERT(m_pData == nullptr);

				m_pData = other.m_pData;
				m_cnt = other.m_cnt;
				m_cap = other.m_cap;

				other.m_cnt = size_type(0);
				other.m_cap = size_type(0);
				other.m_pData = nullptr;
			}

			//! Replaces the elements from an initializer list.
			//! \param il Initializer list supplying the elements.
			//! \return Reference to this container.
			darr_soa& operator=(std::initializer_list<T> il) {
				*this = darr_soa(il.begin(), il.end());
				return *this;
			}

			//! Copy-assigns the container.
			//! \param other Container to copy or move from.
			//! \return Reference to this container.
			darr_soa& operator=(const darr_soa& other) {
				GAIA_ASSERT(core::addressof(other) != this);

				resize(other.size());
				mem::copy_elements<T, true>(
						(uint8_t*)m_pData, (const uint8_t*)other.m_pData, other.size(), 0, capacity(), other.capacity());

				return *this;
			}

			//! Move-assigns the container.
			//! \param other Container to copy or move from.
			//! \return Reference to this container.
			darr_soa& operator=(darr_soa&& other) noexcept {
				GAIA_ASSERT(core::addressof(other) != this);

				// Release previously allocated memory if there was anything
				view_policy::template free<Allocator>(m_pData, m_cap, m_cnt);

				m_pData = other.m_pData;
				m_cnt = other.m_cnt;
				m_cap = other.m_cap;

				other.m_pData = nullptr;
				other.m_cnt = size_type(0);
				other.m_cap = size_type(0);

				return *this;
			}

			~darr_soa() {
				view_policy::template free<Allocator>(m_pData, m_cap, m_cnt);
			}

			GAIA_CLANG_WARNING_PUSH()
			// Memory is aligned so we can silence this warning
			GAIA_CLANG_WARNING_DISABLE("-Wcast-align")

			//! Returns a pointer to the element storage.
			//! \return Pointer to the first element storage location.
			GAIA_NODISCARD pointer data() noexcept {
				return reinterpret_cast<pointer>(m_pData);
			}

			//! Returns a pointer to the element storage.
			//! \return Pointer to the first element storage location.
			GAIA_NODISCARD const_pointer data() const noexcept {
				return reinterpret_cast<const_pointer>(m_pData);
			}

			//! Accesses an element without bounds checking in optimized builds.
			//! \param pos Zero-based element index.
			//! \return Reference to the selected element.
			GAIA_NODISCARD decltype(auto) operator[](size_type pos) noexcept {
				GAIA_ASSERT(pos < size());
				return view_policy::set({(typename view_policy::TargetCastType)m_pData, capacity()}, pos);
			}

			//! Accesses an element without bounds checking in optimized builds.
			//! \param pos Zero-based element index.
			//! \return Reference to the selected element.
			GAIA_NODISCARD decltype(auto) operator[](size_type pos) const noexcept {
				GAIA_ASSERT(pos < size());
				return view_policy::get({(typename view_policy::TargetCastType)m_pData, capacity()}, pos);
			}

			GAIA_CLANG_WARNING_POP()

			//! Ensures storage for at least the requested number of elements.
			//! \param cap Requested element capacity.
			void reserve(size_type cap) {
				if (cap <= m_cap)
					return;
				detail::check_capacity(cap, max_size());

				auto* pDataOld = m_pData;
				m_pData = view_policy::template alloc<Allocator>(cap);

				view_policy::mem_add_block(m_pData, cap, m_cnt);
				if (pDataOld != nullptr) {
					mem::move_elements<T, true>(m_pData, pDataOld, m_cnt, 0, cap, m_cap);
					view_policy::template free<Allocator>(pDataOld, m_cap, m_cnt);
				}

				m_cap = cap;
			}

			//! Changes the number of elements.
			//! \param count Number of elements.
			//! \param policy How capacity grows when \a count exceeds it.
			void resize(size_type count, ResizePolicy policy = ResizePolicy::Exact) {
				if (count == m_cnt)
					return;

				// Fresh allocation
				if (m_pData == nullptr) {
					if (count > 0) {
						detail::check_capacity(count, max_size());
						m_pData = view_policy::template alloc<Allocator>(count);
						view_policy::mem_add_block(m_pData, count, count);
						m_cap = count;
						m_cnt = count;
					}
					return;
				}

				// Resizing to a smaller size
				if (count < m_cnt) {
					view_policy::mem_pop_block(m_pData, m_cap, m_cnt, m_cnt - count);

					m_cnt = count;
					return;
				}

				// Resizing to a bigger size but still within allocated capacity
				if (count <= m_cap) {
					view_policy::mem_push_block(m_pData, m_cap, m_cnt, count - m_cnt);

					m_cnt = count;
					return;
				}

				const auto cap = detail::resize_capacity(policy, m_cap, count, max_size());
				auto* pDataOld = m_pData;
				m_pData = view_policy::template alloc<Allocator>(cap);
				view_policy::mem_add_block(m_pData, cap, count);
				// Move old data to the new location
				mem::move_elements<T, true>(m_pData, pDataOld, m_cnt, 0, cap, m_cap);
				// Release old memory
				view_policy::template free<Allocator>(pDataOld, m_cap, m_cnt);

				m_cap = cap;
				m_cnt = count;
			}

			//! Changes the size and initializes new elements from a value.
			//! \param count Number of elements.
			//! \param value Value assigned to each new element.
			//! \param policy How capacity grows when \a count exceeds it.
			void resize(size_type count, const_reference value, ResizePolicy policy = ResizePolicy::Exact) {
				const auto oldCount = m_cnt;
				if (count <= oldCount) {
					resize(count, policy);
					return;
				}

				if constexpr (std::is_copy_constructible_v<value_type>) {
					const value_type valueCopy = value;
					resize(count, policy);
					for (size_type i = oldCount; i < m_cnt; ++i)
						operator[](i) = valueCopy;
				} else {
					resize(count, policy);
					for (size_type i = oldCount; i < m_cnt; ++i)
						operator[](i) = value;
				}
			}

			//! Appends an element.
			//! \param arg Element value to append.
			void push_back(const T& arg) {
				try_grow();

				view_policy::mem_push_block(m_pData, m_cap, m_cnt, 1);
				operator[](m_cnt++) = arg;
			}

			//! Appends an element.
			//! \param arg Element value to append.
			void push_back(T&& arg) {
				try_grow();

				view_policy::mem_push_block(m_pData, m_cap, m_cnt, 1);
				operator[](m_cnt++) = GAIA_MOV(arg);
			}

			//! Constructs and appends an element.
			//! \tparam Args Types of the forwarded constructor arguments.
			//! \param args Arguments forwarded to the element constructor.
			//! \return No value. The deduced return type is void.
			template <typename... Args>
			decltype(auto) emplace_back(Args&&... args) {
				T value(GAIA_FWD(args)...);
				try_grow();

				view_policy::mem_push_block(m_pData, m_cap, m_cnt, 1);
				operator[](m_cnt++) = GAIA_MOV(value);
			}

			//! Removes the last element.
			void pop_back() noexcept {
				GAIA_ASSERT(!empty());

				view_policy::mem_pop_block(m_pData, m_cap, m_cnt, 1);

				--m_cnt;
			}

			//! Insert the element to the position given by iterator \a pos
			//! \return Iterator to the inserted element.
			//! \param pos Position in the container
			//! \param arg Data to insert
			iterator insert(iterator pos, const T& arg) {
				GAIA_ASSERT(pos >= begin());
				GAIA_ASSERT(pos <= end());

				const auto idxSrc = (size_type)(pos - begin());
				try_grow();
				const auto idxDst = size();

				view_policy::mem_push_block(m_pData, m_cap, m_cnt, 1);
				mem::shift_elements_right<T, true>(m_pData, idxDst, idxSrc, m_cap);

				++m_cnt;
				operator[](idxSrc) = arg;

				return iterator(m_pData, capacity(), idxSrc);
			}

			//! Insert the element to the position given by iterator \a pos
			//! \return Iterator to the inserted element.
			//! \param pos Position in the container
			//! \param arg Data to insert
			iterator insert(iterator pos, T&& arg) {
				GAIA_ASSERT(pos >= begin());
				GAIA_ASSERT(pos <= end());

				const auto idxSrc = (size_type)(pos - begin());
				try_grow();
				const auto idxDst = size();

				view_policy::mem_push_block(m_pData, m_cap, m_cnt, 1);
				mem::shift_elements_right<T, true>(m_pData, idxDst, idxSrc, m_cap);

				++m_cnt;
				operator[](idxSrc) = GAIA_MOV(arg);

				return iterator(m_pData, capacity(), idxSrc);
			}

			//! Removes the element at pos
			//! \return Iterator to the element following the removed element or range.
			//! \param pos Iterator to the element to remove
			iterator erase(iterator pos) noexcept {
				GAIA_ASSERT(empty() || (pos >= begin() && pos < end()));

				if (empty())
					return end();

				const auto idxSrc = (size_type)(pos - begin());
				const auto idxDst = size() - 1;

				mem::shift_elements_left<T, true>(m_pData, idxDst, idxSrc, m_cap);
				view_policy::mem_pop_block(m_pData, m_cap, m_cnt, 1);

				--m_cnt;

				return iterator(m_pData, capacity(), idxSrc);
			}

			//! Removes the elements in the range [first, last)
			//! \return Iterator to the element following the removed element or range.
			//! \param first Iterator to the element to remove
			//! \param last Iterator to the one beyond the last element to remove
			iterator erase(iterator first, iterator last) noexcept {
				GAIA_ASSERT(first >= begin() && first <= end());
				GAIA_ASSERT(last >= first && last <= end());
				if (first == last)
					return first;

				const auto idxSrc = (size_type)(first - begin());
				const auto idxDst = size();
				const auto cnt = (size_type)(last - first);

				mem::shift_elements_left_fast<T, true>(m_pData, idxDst, idxSrc, cnt, m_cap);
				view_policy::mem_pop_block(m_pData, m_cap, m_cnt, cnt);

				m_cnt -= cnt;

				return iterator(m_pData, capacity(), idxSrc);
			}

			//! Removes all elements.
			void clear() noexcept {
				resize(0);
			}

			//! Reduces allocated storage to match the current size when possible.
			void shrink_to_fit() {
				const auto cap = capacity();
				const auto cnt = size();
				if (cap == cnt)
					return;

				auto* pDataOld = m_pData;
				m_pData = cnt != 0 ? view_policy::template alloc<Allocator>(cnt) : nullptr;
				if (cnt != 0) {
					view_policy::mem_add_block(m_pData, cnt, cnt);
					mem::move_elements<T, true>(m_pData, pDataOld, cnt, 0, cnt, cap);
				}
				view_policy::template free<Allocator>(pDataOld, cap, cnt);
				m_cap = cnt;
			}

			//! Removes all elements that fail the predicate.
			//! The predicate may modify its element but must not change the array's size or storage.
			//! \tparam Func Predicate callable type.
			//! \param func A lambda or a functor with the bool operator()(Container::value_type&) overload.
			//! \return The new size of the array.
			template <typename Func>
			auto retain(Func&& func) noexcept {
				const auto oldCount = m_cnt;
				const auto newSize = detail::retain_array<true>(*this, m_cnt, func);
				view_policy::mem_pop_block(data(), m_cap, oldCount, oldCount - m_cnt);
				return newSize;
			}

			//! Returns the number of elements.
			//! \return Current element count.
			GAIA_NODISCARD size_type size() const noexcept {
				return m_cnt;
			}

			//! Checks whether the container has no elements.
			//! \return True if the container contains no elements.
			GAIA_NODISCARD bool empty() const noexcept {
				return size() == 0;
			}

			//! Returns the number of elements that fit without reallocation.
			//! \return Current element capacity.
			GAIA_NODISCARD size_type capacity() const noexcept {
				return m_cap;
			}

			//! Maximum element count allowed by the byte layout and signed iterator distance.
			//! \return Maximum supported element count.
			GAIA_NODISCARD constexpr size_type max_size() const noexcept {
				return detail::array_limit<view_policy>;
			}

			//! Accesses the first element.
			//! \return Reference to the first element.
			GAIA_NODISCARD decltype(auto) front() noexcept {
				GAIA_ASSERT(!empty());
				return operator[](0);
			}

			//! Accesses the first element.
			//! \return Reference to the first element.
			GAIA_NODISCARD decltype(auto) front() const noexcept {
				GAIA_ASSERT(!empty());
				return operator[](0);
			}

			//! Accesses the last element.
			//! \return Reference to the last element.
			GAIA_NODISCARD decltype(auto) back() noexcept {
				GAIA_ASSERT(!empty());
				return operator[](m_cnt - 1);
			}

			//! Accesses the last element.
			//! \return Reference to the last element.
			GAIA_NODISCARD decltype(auto) back() const noexcept {
				GAIA_ASSERT(!empty());
				return operator[](m_cnt - 1);
			}

			//! Returns an iterator to the first element.
			//! \return Iterator to the first element.
			GAIA_NODISCARD auto begin() noexcept {
				return iterator(m_pData, capacity(), 0);
			}

			//! Returns an iterator to the first element.
			//! \return Iterator to the first element.
			GAIA_NODISCARD auto begin() const noexcept {
				return const_iterator(m_pData, capacity(), 0);
			}

			//! Returns a read-only iterator to the first element.
			//! \return Iterator to the first element.
			GAIA_NODISCARD auto cbegin() const noexcept {
				return const_iterator(m_pData, capacity(), 0);
			}

			//! Returns a reverse traversal iterator to the last element.
			//! \return Iterator to the last element.
			GAIA_NODISCARD auto rbegin() noexcept {
				return reverse_iterator(end());
			}

			//! Returns a reverse traversal iterator to the last element.
			//! \return Iterator to the last element.
			GAIA_NODISCARD auto rbegin() const noexcept {
				return const_reverse_iterator(end());
			}

			//! Returns a read-only reverse traversal iterator to the last element.
			//! \return Iterator to the last element.
			GAIA_NODISCARD auto crbegin() const noexcept {
				return const_reverse_iterator(cend());
			}

			//! Returns an iterator one past the last element.
			//! \return Iterator one past the last element.
			GAIA_NODISCARD auto end() noexcept {
				return iterator(m_pData, capacity(), size());
			}

			//! Returns an iterator one past the last element.
			//! \return Iterator one past the last element.
			GAIA_NODISCARD auto end() const noexcept {
				return const_iterator(m_pData, capacity(), size());
			}

			//! Returns a read-only iterator one past the last element.
			//! \return Iterator one past the last element.
			GAIA_NODISCARD auto cend() const noexcept {
				return const_iterator(m_pData, capacity(), size());
			}

			//! Returns the reverse traversal sentinel preceding the first element.
			//! \return Reverse traversal sentinel preceding the first element.
			GAIA_NODISCARD auto rend() noexcept {
				return reverse_iterator(begin());
			}

			//! Returns the reverse traversal sentinel preceding the first element.
			//! \return Reverse traversal sentinel preceding the first element.
			GAIA_NODISCARD auto rend() const noexcept {
				return const_reverse_iterator(begin());
			}

			//! Returns the read-only reverse traversal sentinel preceding the first element.
			//! \return Reverse traversal sentinel preceding the first element.
			GAIA_NODISCARD auto crend() const noexcept {
				return const_reverse_iterator(cbegin());
			}

			//! Compares two containers element by element.
			//! \param other Container to copy or move from.
			//! \return True if both containers contain equal elements.
			GAIA_NODISCARD bool operator==(const darr_soa& other) const noexcept {
				if (m_cnt != other.m_cnt)
					return false;
				const size_type n = size();
				for (size_type i = 0; i < n; ++i)
					if (!(operator[](i) == other[i]))
						return false;
				return true;
			}

			//! Checks whether two containers differ.
			//! \param other Container to copy or move from.
			//! \return True if the containers differ.
			GAIA_NODISCARD constexpr bool operator!=(const darr_soa& other) const noexcept {
				return !operator==(other);
			}

			//! Returns a mutable view of one structure-of-arrays member.
			//! \tparam Item Zero-based member index in the structure-of-arrays element.
			//! \return Mutable view of the selected member.
			template <size_t Item>
			auto view_mut() noexcept {
				using Policy = mem::data_view_policy<T::gaia_Data_Layout, T>;
				if (m_pData == nullptr || m_cnt == 0)
					return std::span<typename Policy::template value_type<Item>>{};
				return Policy::template set<Item>(std::span<uint8_t>{GAIA_ACC((uint8_t*)m_pData), capacity()})
						.subspan(0, size());
			}

			//! Returns a read-only view of one structure-of-arrays member.
			//! \tparam Item Zero-based member index in the structure-of-arrays element.
			//! \return Read-only view of the selected member.
			template <size_t Item>
			auto view() const noexcept {
				using Policy = mem::data_view_policy<T::gaia_Data_Layout, T>;
				if (m_pData == nullptr || m_cnt == 0)
					return std::span<const typename Policy::template value_type<Item>>{};
				return Policy::template get<Item>(std::span<const uint8_t>{GAIA_ACC((const uint8_t*)m_pData), capacity()})
						.subspan(0, size());
			}
		};
	} // namespace cnt

} // namespace gaia
