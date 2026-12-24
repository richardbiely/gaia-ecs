#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <type_traits>

namespace gaia {
	namespace cnt {
		//! Bitset iterator
		//! \tparam TBitset Iterator's bitset parent
		//! \tparam IsFwd If true the iterator moves forward. Backwards iterations otherwise.
		//! \tparam IsInverse If true, all values are inverse
		template <typename TBitset, bool IsFwd, bool IsInverse>
		class bitset_const_iterator {
		public:
			//! Bit-index value type.
			using value_type = uint32_t;
			//! Backing-word type used by the parent bit set.
			using size_type = typename TBitset::size_type;

		private:
			const TBitset* m_bitset = nullptr;
			value_type m_pos = 0;

			GAIA_NODISCARD size_type item(uint32_t wordIdx) const noexcept {
				if constexpr (IsInverse) {
					size_type val = ~m_bitset->data(wordIdx);
					const uint32_t rem = m_bitset->size() % TBitset::BitsPerItem;
					if (rem != 0 && wordIdx + 1 == m_bitset->items())
						val &= (size_type(1) << rem) - 1;
					return val;
				} else {
					return m_bitset->data(wordIdx);
				}
			}

			GAIA_NODISCARD bool check_bit(uint32_t pos) const noexcept {
				if constexpr (IsInverse)
					return !m_bitset->test(pos);
				else
					return m_bitset->test(pos);
			}

			GAIA_NODISCARD uint32_t find_next_set_bit(uint32_t pos) const noexcept {
				value_type wordIndex = pos / TBitset::BitsPerItem;
				const auto item_count = m_bitset->items();
				GAIA_ASSERT(wordIndex < item_count);
				size_type word = 0;

				const size_type posInWord = pos % TBitset::BitsPerItem + 1;
				if GAIA_LIKELY (posInWord < TBitset::BitsPerItem) {
					const size_type mask = (size_type(1) << posInWord) - 1;
					word = item(wordIndex) & (~mask);
				}

				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(4244)
				while (true) {
					if (word != 0) {
						if constexpr (TBitset::BitsPerItem == 32)
							return wordIndex * TBitset::BitsPerItem + GAIA_FFS(word) - 1;
						else
							return wordIndex * TBitset::BitsPerItem + GAIA_FFS64(word) - 1;
					}

					// No set bit in the current word, move to the next one
					if (++wordIndex >= item_count)
						return pos;

					word = item(wordIndex);
				}
				GAIA_MSVC_WARNING_POP()
			}

			GAIA_NODISCARD uint32_t find_prev_set_bit(uint32_t pos) const noexcept {
				value_type wordIndex = pos / TBitset::BitsPerItem;
				GAIA_ASSERT(wordIndex < m_bitset->items());

				const size_type posInWord = pos % TBitset::BitsPerItem;
				const size_type mask = (size_type(1) << posInWord) - 1;
				size_type word = item(wordIndex) & mask;

				GAIA_MSVC_WARNING_PUSH()
				GAIA_MSVC_WARNING_DISABLE(4244)
				while (true) {
					if (word != 0) {
						if constexpr (TBitset::BitsPerItem == 32)
							return TBitset::BitsPerItem * (wordIndex + 1) - GAIA_CLZ(word) - 1;
						else
							return TBitset::BitsPerItem * (wordIndex + 1) - GAIA_CLZ64(word) - 1;
					}

					// No set bit in the current word, move to the previous one
					if (wordIndex == 0)
						return pos;

					word = item(--wordIndex);
				}
				GAIA_MSVC_WARNING_POP()
			}

		public:
			bitset_const_iterator() = default;

			//! \param bitset Parent bit set.
			//! \param pos Initial bit position or boundary.
			//! \param fwd True to search toward increasing indices. False to search toward decreasing indices.
			bitset_const_iterator(const TBitset& bitset, value_type pos, bool fwd): m_bitset(&bitset), m_pos(pos) {
				if GAIA_UNLIKELY (bitset.size() == 0) {
					m_pos = IsFwd ? 0 : (value_type)-1;
					return;
				}

				if (fwd) {
					if constexpr (!IsFwd) {
						// Find the first set bit
						if (pos != 0 || !check_bit(0)) {
							pos = find_next_set_bit(m_pos);
							// Point before the last item if no set bit was found
							if (pos == m_pos)
								pos = (value_type)-1;
							else
								--pos;
						} else
							--pos;
					} else {
						// Find the first set bit
						if (pos != 0 || !check_bit(0)) {
							pos = find_next_set_bit(m_pos);
							// Point beyond the last item if no set bit was found
							if (pos == m_pos)
								pos = bitset.size();
						}
					}
					m_pos = pos;
				} else {
					const auto bitsetSize = bitset.size();
					const auto lastBit = bitsetSize - 1;

					// Stay inside bounds
					if (pos >= bitsetSize)
						pos = bitsetSize - 1;

					if constexpr (!IsFwd) {
						// Find the last set bit
						if (pos != lastBit || !check_bit(pos)) {
							const auto newPos = find_prev_set_bit(pos);
							// Use the reverse sentinel when no earlier set bit exists.
							pos = (newPos == pos) ? (value_type)-1 : newPos;
						}
					} else {
						// Find the last set bit
						if (pos != lastBit || !check_bit(pos)) {
							const auto newPos = find_prev_set_bit(pos);
							// Point one beyond the last found bit
							pos = (newPos == pos) ? bitsetSize : newPos + 1;
						}
						// Point one beyond the last found bit
						else
							++pos;
					}

					m_pos = pos;
				}
			}

			//! Returns the current bit index.
			//! \return Current matching bit index.
			GAIA_NODISCARD value_type operator*() const {
				return m_pos;
			}

			//! Returns the current bit index for arrow-style access.
			//! \return Current matching bit index.
			GAIA_NODISCARD value_type operator->() const {
				return m_pos;
			}

			//! Returns the current bit index.
			//! \return Current matching bit index.
			GAIA_NODISCARD value_type index() const {
				return m_pos;
			}

			//! Advances to the next matching bit in the iterator's direction.
			//! \return This iterator after advancement.
			bitset_const_iterator& operator++() {
				if constexpr (!IsFwd) {
					if (m_pos == (value_type)-1)
						return *this;

					auto newPos = find_prev_set_bit(m_pos);
					// Point one past the last item if no new bit was found
					if (newPos == m_pos)
						--newPos;
					m_pos = newPos;
				} else {
					auto newPos = find_next_set_bit(m_pos);
					// Point one past the last item if no new bit was found
					if (newPos == m_pos)
						++newPos;
					m_pos = newPos;
				}

				return *this;
			}

			//! Advances to the next matching bit in the iterator's direction.
			//! \return Iterator value before advancement.
			GAIA_NODISCARD bitset_const_iterator operator++(int) {
				bitset_const_iterator temp(*this);
				++*this;
				return temp;
			}

			//! Compares iterator positions.
			//! \param other Iterator to compare with.
			//! \return True when both iterators have the same position.
			GAIA_NODISCARD bool operator==(const bitset_const_iterator& other) const {
				return m_pos == other.m_pos;
			}

			//! Compares iterator positions.
			//! \param other Iterator to compare with.
			//! \return True when the iterators have different positions.
			GAIA_NODISCARD bool operator!=(const bitset_const_iterator& other) const {
				return m_pos != other.m_pos;
			}
		};

		//! Forward iterator over set bit indices.
		//! \tparam TBitset Parent bit-set type.
		template <typename TBitset>
		using const_iterator = bitset_const_iterator<TBitset, true, false>;
		//! Forward iterator over unset bit indices.
		//! \tparam TBitset Parent bit-set type.
		template <typename TBitset>
		using const_iterator_inverse = bitset_const_iterator<TBitset, true, true>;
		//! Reverse iterator over set bit indices.
		//! \tparam TBitset Parent bit-set type.
		template <typename TBitset>
		using const_reverse_iterator = bitset_const_iterator<TBitset, false, false>;
		//! Reverse iterator over unset bit indices.
		//! \tparam TBitset Parent bit-set type.
		template <typename TBitset>
		using const_reverse_inverse_iterator = bitset_const_iterator<TBitset, false, true>;
	} // namespace cnt
} // namespace gaia
