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
		namespace darr_detail {
			using difference_type = int32_t;
			using size_type = uint32_t;
		} // namespace darr_detail
		//! \endcond

		//! Array with variable size of elements of type \tparam T allocated on heap.
		//! Interface compatiblity with std::vector where it matters.
		template <typename T, typename Allocator = mem::DefaultAllocatorAdaptor>
		class darr {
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
			using view_policy = mem::data_view_policy_aos<T>;
			//! Type used for iterator differences.
			using difference_type = darr_detail::difference_type;
			//! Unsigned type used for sizes and indices.
			using size_type = darr_detail::size_type;

			//! Mutable random-access iterator type.
			using iterator = pointer;
			//! Read-only random-access iterator type.
			using const_iterator = const_pointer;
			//! Mutable reverse random-access iterator type.
			using reverse_iterator = core::reverse_iterator<iterator, difference_type>;
			//! Read-only reverse random-access iterator type.
			using const_reverse_iterator = core::reverse_iterator<const_iterator, difference_type>;
			//! Iterator category exposed by the container.
			using iterator_category = core::random_access_iterator_tag;

			//! Size of one element in bytes.
			static constexpr size_t value_size = sizeof(T);

		private:
			uint8_t* m_pData = nullptr;
			size_type m_cnt = size_type(0);
			size_type m_cap = size_type(0);

			void try_grow() {
				if (m_cnt == m_cap)
					reserve(detail::append_capacity(m_cap, max_size()));
			}

		public:
			darr() noexcept = default;
			//! Constructs a value-initialized container.
			darr(core::zero_t) noexcept {}

			//! Constructs a container with copies of a value.
			//! \param count Number of elements.
			//! \param value Value assigned to each new element.
			darr(size_type count, const_reference value) {
				resize(count, value);
			}

			//! Constructs a container with the requested number of value-initialized elements.
			//! \param count Number of elements.
			darr(size_type count) {
				resize(count);
			}

			//! Constructs a container from an iterator range.
			//! \tparam InputIt Input iterator type.
			//! \param first Iterator to the first source element.
			//! \param last Iterator one past the last source element.
			template <typename InputIt>
			darr(InputIt first, InputIt last) {
				const auto count = (size_type)core::distance(first, last);
				if (count == 0)
					return;

				if constexpr (std::is_constructible_v<T, decltype(*first)>) {
					detail::check_capacity(count, max_size());
					m_pData = view_policy::template alloc<Allocator>(count);
					GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, count, count);
					auto* pDst = data();
					for (size_type i = 0; i < count; ++i, ++first)
						core::call_ctor(&pDst[i], *first);
					m_cap = count;
					m_cnt = count;
				} else {
					resize(count);
					for (size_type i = 0; i < count; ++i, ++first)
						operator[](i) = *first;
				}
			}

			//! Constructs a container from an initializer list.
			//! \param il Initializer list supplying the elements.
			darr(std::initializer_list<T> il): darr(il.begin(), il.end()) {}

			//! Copy-constructs a container.
			//! \param other Container to copy or move from.
			darr(const darr& other) {
				const auto count = other.size();
				if (count == 0)
					return;

				if constexpr (std::is_trivially_copyable_v<T>) {
					detail::check_capacity(count, max_size());
					m_pData = view_policy::template alloc<Allocator>(count);
					GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, count, count);
					memcpy(m_pData, other.m_pData, sizeof(T) * count);
					m_cap = count;
					m_cnt = count;
				} else if constexpr (std::is_copy_constructible_v<T>) {
					detail::check_capacity(count, max_size());
					m_pData = view_policy::template alloc<Allocator>(count);
					GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, count, count);
					auto* pDst = data();
					const auto* pSrc = other.data();
					for (size_type i = 0; i < count; ++i)
						core::call_ctor(&pDst[i], pSrc[i]);
					m_cap = count;
					m_cnt = count;
				} else {
					resize(count);
					mem::copy_elements<T, false>(
							m_pData, (const uint8_t*)other.m_pData, count, 0, capacity(), other.capacity());
				}
			}

			//! Move-constructs a container.
			//! \param other Container to copy or move from.
			darr(darr&& other) noexcept: m_pData(other.m_pData), m_cnt(other.m_cnt), m_cap(other.m_cap) {
				other.m_pData = nullptr;
				other.m_cnt = size_type(0);
				other.m_cap = size_type(0);
			}

			//! Replaces the elements from an initializer list.
			//! \param il Initializer list supplying the elements.
			//! \return Reference to this container.
			darr& operator=(std::initializer_list<T> il) {
				*this = darr(il.begin(), il.end());
				return *this;
			}

			//! Copy-assigns the container.
			//! \param other Container to copy or move from.
			//! \return Reference to this container.
			darr& operator=(const darr& other) {
				GAIA_ASSERT(core::addressof(other) != this);

				const auto otherCount = other.size();
				if constexpr (std::is_trivially_copyable_v<T>) {
					if (otherCount > m_cap) {
						view_policy::template free<Allocator>(m_pData, m_cap, m_cnt);
						detail::check_capacity(otherCount, max_size());
						m_pData = view_policy::template alloc<Allocator>(otherCount);
						GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, otherCount, otherCount);
						memcpy(m_pData, other.m_pData, sizeof(T) * otherCount);
						m_cap = otherCount;
						m_cnt = otherCount;
						return *this;
					}
					if (otherCount < m_cnt)
						GAIA_MEM_SANI_POP_N(value_size, m_pData, m_cap, m_cnt, m_cnt - otherCount);
					else if (otherCount > m_cnt)
						GAIA_MEM_SANI_PUSH_N(value_size, m_pData, m_cap, m_cnt, otherCount - m_cnt);
					if (otherCount > 0)
						memcpy(m_pData, other.m_pData, sizeof(T) * otherCount);
					m_cnt = otherCount;
					return *this;
				} else if constexpr (std::is_copy_constructible_v<T>) {
					if (otherCount > m_cap) {
						view_policy::template free<Allocator>(m_pData, m_cap, m_cnt);
						detail::check_capacity(otherCount, max_size());
						m_pData = view_policy::template alloc<Allocator>(otherCount);
						GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, otherCount, otherCount);
						auto* pDst = data();
						const auto* pSrc = other.data();
						for (size_type i = 0; i < otherCount; ++i)
							core::call_ctor(&pDst[i], pSrc[i]);
						m_cap = otherCount;
						m_cnt = otherCount;
						return *this;
					}
					if constexpr (std::is_copy_assignable_v<T>) {
						auto* pDst = data();
						const auto* pSrc = other.data();
						if (otherCount <= m_cnt) {
							for (size_type i = 0; i < otherCount; ++i)
								pDst[i] = pSrc[i];
							if (otherCount < m_cnt) {
								core::call_dtor_n(&pDst[otherCount], m_cnt - otherCount);
								GAIA_MEM_SANI_POP_N(value_size, m_pData, m_cap, m_cnt, m_cnt - otherCount);
							}
						} else {
							for (size_type i = 0; i < m_cnt; ++i)
								pDst[i] = pSrc[i];
							GAIA_MEM_SANI_PUSH_N(value_size, m_pData, m_cap, m_cnt, otherCount - m_cnt);
							for (size_type i = m_cnt; i < otherCount; ++i)
								core::call_ctor(&pDst[i], pSrc[i]);
						}
						m_cnt = otherCount;
						return *this;
					} else {
						if (m_cnt > 0) {
							core::call_dtor_n(data(), m_cnt);
							GAIA_MEM_SANI_POP_N(value_size, m_pData, m_cap, m_cnt, m_cnt);
						}
						if (otherCount > 0) {
							GAIA_MEM_SANI_PUSH_N(value_size, m_pData, m_cap, 0, otherCount);
							auto* pDst = data();
							const auto* pSrc = other.data();
							for (size_type i = 0; i < otherCount; ++i)
								core::call_ctor(&pDst[i], pSrc[i]);
						}
						m_cnt = otherCount;
						return *this;
					}
				} else {
					resize(otherCount);
					mem::copy_elements<T, false>(
							m_pData, (const uint8_t*)other.m_pData, otherCount, 0, capacity(), other.capacity());
					return *this;
				}
			}

			//! Move-assigns the container.
			//! \param other Container to copy or move from.
			//! \return Reference to this container.
			darr& operator=(darr&& other) noexcept {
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

			~darr() {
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
				GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, cap, m_cnt);
				if (pDataOld != nullptr) {
					mem::move_ctor_elements<T>(m_pData, pDataOld, m_cnt);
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
						GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, count, count);
						core::call_ctor_n(data(), count);
						m_cap = count;
						m_cnt = count;
					}
					return;
				}

				// Resizing to a smaller size
				if (count < m_cnt) {
					// Destroy elements at the end
					core::call_dtor_n(&data()[count], m_cnt - count);
					GAIA_MEM_SANI_POP_N(value_size, m_pData, m_cap, m_cnt, m_cnt - count);

					m_cnt = count;
					return;
				}

				// Resizing to a bigger size but still within allocated capacity
				if (count <= m_cap) {
					// Construct new elements
					GAIA_MEM_SANI_PUSH_N(value_size, m_pData, m_cap, m_cnt, count - m_cnt);
					core::call_ctor_n(&data()[m_cnt], count - m_cnt);

					m_cnt = count;
					return;
				}

				const auto cap = detail::resize_capacity(policy, m_cap, count, max_size());
				auto* pDataOld = m_pData;
				m_pData = view_policy::template alloc<Allocator>(cap);
				GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, cap, count);
				// Move old data to the new location
				mem::move_ctor_elements<T>(m_pData, pDataOld, m_cnt);
				// Default-construct new items
				core::call_ctor_n(&data()[m_cnt], count - m_cnt);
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
				if (count <= m_cnt) {
					if (count < m_cnt) {
						core::call_dtor_n(&data()[count], m_cnt - count);
						GAIA_MEM_SANI_POP_N(value_size, m_pData, m_cap, m_cnt, m_cnt - count);
						m_cnt = count;
					}
					return;
				}

				if constexpr (std::is_copy_constructible_v<value_type>) {
					const value_type valueCopy = value;
					if (m_pData == nullptr) {
						detail::check_capacity(count, max_size());
						m_pData = view_policy::template alloc<Allocator>(count);
						GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, count, count);
						auto* pDst = data();
						for (size_type i = 0; i < count; ++i)
							core::call_ctor(&pDst[i], valueCopy);
						m_cap = count;
						m_cnt = count;
						return;
					}
					if (count <= m_cap) {
						GAIA_MEM_SANI_PUSH_N(value_size, m_pData, m_cap, m_cnt, count - m_cnt);
						auto* pDst = data();
						for (size_type i = m_cnt; i < count; ++i)
							core::call_ctor(&pDst[i], valueCopy);
						m_cnt = count;
						return;
					}
					const auto cap = detail::resize_capacity(policy, m_cap, count, max_size());
					auto* pDataOld = m_pData;
					m_pData = view_policy::template alloc<Allocator>(cap);
					GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, cap, count);
					mem::move_ctor_elements<T>(m_pData, pDataOld, m_cnt);
					auto* pDst = data();
					for (size_type i = m_cnt; i < count; ++i)
						core::call_ctor(&pDst[i], valueCopy);
					view_policy::template free<Allocator>(pDataOld, m_cap, m_cnt);
					m_cap = cap;
					m_cnt = count;
				} else {
					const auto oldCount = m_cnt;
					value_type valueCopy;
					valueCopy = value;
					resize(count, policy);
					for (size_type i = oldCount; i < m_cnt; ++i)
						operator[](i) = valueCopy;
				}
			}

			//! Appends an element.
			//! \param arg Element value to append.
			void push_back(const T& arg) {
				emplace_back(arg);
			}

			//! Appends an element.
			//! \param arg Element value to append.
			void push_back(T&& arg) {
				emplace_back(GAIA_MOV(arg));
			}

			//! Constructs and appends an element.
			//! \tparam Args Types of the forwarded constructor arguments.
			//! \param args Arguments forwarded to the element constructor.
			//! \return Reference to the appended element.
			template <typename... Args>
			decltype(auto) emplace_back(Args&&... args) {
				if GAIA_UNLIKELY (m_cnt == m_cap) {
					const auto cap = detail::append_capacity(m_cnt, max_size());
					auto* pDataNew = view_policy::template alloc<Allocator>(cap);
					GAIA_MEM_SANI_ADD_BLOCK(value_size, pDataNew, cap, m_cnt + 1);
					//! Consume arguments before relocation invalidates references into this array.
					core::call_ctor(&static_cast<T*>(static_cast<void*>(pDataNew))[m_cnt], GAIA_FWD(args)...);
					mem::move_ctor_elements<T>(pDataNew, m_pData, m_cnt);
					view_policy::template free<Allocator>(m_pData, m_cap, m_cnt);
					m_pData = pDataNew;
					m_cap = cap;
				} else {
					GAIA_MEM_SANI_PUSH(value_size, m_pData, m_cap, m_cnt);
					core::call_ctor(&data()[m_cnt], GAIA_FWD(args)...);
				}
				return (reference)data()[m_cnt++];
			}

			//! Removes the last element.
			void pop_back() noexcept {
				GAIA_ASSERT(!empty());

				auto* ptr = &data()[m_cnt - 1];
				core::call_dtor(ptr);
				GAIA_MEM_SANI_POP(value_size, m_pData, m_cap, m_cnt);

				--m_cnt;
			}

			//! Insert the element to the position given by iterator \a pos
			//! \return Iterator to the inserted element.
			//! \param pos Position in the container
			//! \param arg Data to insert
			iterator insert(iterator pos, const T& arg) {
				GAIA_ASSERT(pos >= data());
				GAIA_ASSERT(pos <= iterator(data() + size()));

				T value(arg);
				const auto idxSrc = (size_type)core::distance(begin(), pos);
				try_grow();
				const auto idxDst = (size_type)core::distance(begin(), end());

				GAIA_MEM_SANI_PUSH(value_size, m_pData, m_cap, m_cnt);
				auto* ptr = &data()[idxSrc];
				if (idxSrc == idxDst) {
					core::call_ctor(ptr, std::move_if_noexcept(value));
				} else {
					mem::move_ctor_elements<T>((uint8_t*)&data()[idxDst], (uint8_t*)&data()[idxDst - 1], 1);
					mem::shift_elements_right<T, false>(m_pData, idxDst - 1, idxSrc, m_cap);
					mem::move_element<T, false>((uint8_t*)ptr, (uint8_t*)&value, 0, 0, 1, 1);
				}

				++m_cnt;

				return iterator(&data()[idxSrc]);
			}

			//! Insert the element to the position given by iterator \a pos
			//! \return Iterator to the inserted element.
			//! \param pos Position in the container
			//! \param arg Data to insert
			iterator insert(iterator pos, T&& arg) {
				GAIA_ASSERT(pos >= data());
				GAIA_ASSERT(pos <= iterator(data() + size()));

				T value(GAIA_MOV(arg));
				const auto idxSrc = (size_type)core::distance(begin(), pos);
				try_grow();
				const auto idxDst = (size_type)core::distance(begin(), end());

				GAIA_MEM_SANI_PUSH(value_size, m_pData, m_cap, m_cnt);
				auto* ptr = &data()[idxSrc];
				if (idxSrc == idxDst) {
					core::call_ctor(ptr, std::move_if_noexcept(value));
				} else {
					mem::move_ctor_elements<T>((uint8_t*)&data()[idxDst], (uint8_t*)&data()[idxDst - 1], 1);
					mem::shift_elements_right<T, false>(m_pData, idxDst - 1, idxSrc, m_cap);
					mem::move_element<T, false>((uint8_t*)ptr, (uint8_t*)&value, 0, 0, 1, 1);
				}

				++m_cnt;

				return iterator(&data()[idxSrc]);
			}

			//! Removes the element at pos
			//! \return Iterator to the element following the removed element or range.
			//! \param pos Iterator to the element to remove
			iterator erase(iterator pos) noexcept {
				GAIA_ASSERT(pos >= data());
				GAIA_ASSERT(empty() || (pos < iterator(data() + size())));

				if (empty())
					return end();

				const auto idxSrc = (size_type)core::distance(begin(), pos);
				const auto idxDst = (size_type)core::distance(begin(), end()) - 1;

				mem::shift_elements_left<T, false>(m_pData, idxDst, idxSrc, m_cap);
				// Destroy if it's the last element
				auto* ptr = &data()[m_cnt - 1];
				core::call_dtor(ptr);
				GAIA_MEM_SANI_POP(value_size, m_pData, m_cap, m_cnt);

				--m_cnt;

				return iterator(&data()[idxSrc]);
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

				const auto idxSrc = (size_type)core::distance(begin(), first);
				const auto idxDst = size();
				const auto cnt = (size_type)(last - first);

				mem::shift_elements_left_fast<T, false>(m_pData, idxDst, idxSrc, cnt, m_cap);
				// Destroy if it's the last element
				auto* ptr = &data()[m_cnt - cnt];
				core::call_dtor_n(ptr, cnt);
				GAIA_MEM_SANI_POP_N(value_size, data(), m_cap, m_cnt, cnt);

				m_cnt -= cnt;

				return iterator(&data()[idxSrc]);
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
					GAIA_MEM_SANI_ADD_BLOCK(value_size, m_pData, cnt, cnt);
					mem::move_ctor_elements<T>(m_pData, pDataOld, cnt);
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
			auto retain(Func&& func) {
				const auto oldCount = m_cnt;
				const auto newSize = detail::retain_array<false>(*this, m_cnt, func);
				GAIA_MEM_SANI_POP_N(value_size, data(), m_cap, oldCount, oldCount - m_cnt);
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
				return (reference)*begin();
			}

			//! Accesses the first element.
			//! \return Reference to the first element.
			GAIA_NODISCARD decltype(auto) front() const noexcept {
				GAIA_ASSERT(!empty());
				return (const_reference)*begin();
			}

			//! Accesses the last element.
			//! \return Reference to the last element.
			GAIA_NODISCARD decltype(auto) back() noexcept {
				GAIA_ASSERT(!empty());
				return (reference)(operator[](m_cnt - 1));
			}

			//! Accesses the last element.
			//! \return Reference to the last element.
			GAIA_NODISCARD decltype(auto) back() const noexcept {
				GAIA_ASSERT(!empty());
				return (const_reference) operator[](m_cnt - 1);
			}

			//! Returns an iterator to the first element.
			//! \return Iterator to the first element.
			GAIA_NODISCARD auto begin() noexcept {
				return iterator(data());
			}

			//! Returns an iterator to the first element.
			//! \return Iterator to the first element.
			GAIA_NODISCARD auto begin() const noexcept {
				return cbegin();
			}

			//! Returns a read-only iterator to the first element.
			//! \return Iterator to the first element.
			GAIA_NODISCARD auto cbegin() const noexcept {
				return const_iterator(data());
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
				return iterator(data() + size());
			}

			//! Returns an iterator one past the last element.
			//! \return Iterator one past the last element.
			GAIA_NODISCARD auto end() const noexcept {
				return const_iterator(data() + size());
			}

			//! Returns a read-only iterator one past the last element.
			//! \return Iterator one past the last element.
			GAIA_NODISCARD auto cend() const noexcept {
				return const_iterator(data() + size());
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
			GAIA_NODISCARD bool operator==(const darr& other) const noexcept {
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
			GAIA_NODISCARD constexpr bool operator!=(const darr& other) const noexcept {
				return !operator==(other);
			}
		};
	} // namespace cnt

} // namespace gaia
