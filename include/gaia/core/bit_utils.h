#pragma once
#include "gaia/config/config.h"

#include <cstdint>
#include <type_traits>

#include "gaia/core/span.h"

namespace gaia {
	namespace core {
		//----------------------------------------------------------------------
		// Bit-byte conversion
		//----------------------------------------------------------------------

		//! Converts a byte count to a bit count.
		//! \tparam T Integral value type.
		//! \param value Number of bytes.
		//! \return Equivalent bit count.
		template <typename T>
		constexpr T as_bits(T value) {
			static_assert(std::is_integral_v<T>);
			return value * (T)8;
		}

		//! Converts a bit count to a byte count using integer division.
		//! \tparam T Integral value type.
		//! \param value Number of bits.
		//! \return Equivalent byte count rounded down.
		template <typename T>
		constexpr T as_bytes(T value) {
			static_assert(std::is_integral_v<T>);
			return value / (T)8;
		}

		//----------------------------------------------------------------------
		// Memory size helpers
		//----------------------------------------------------------------------

		//! Counts how many bits are required to represent \a number.
		//! \tparam T Integral value type.
		//! \param number Value to inspect.
		//! \return Number of bits required to represent \a number.
		template <typename T>
		constexpr uint32_t count_bits(T number) {
			uint32_t bits_needed = 0;
			while (number > 0U) {
				number >>= 1U;
				++bits_needed;
			}
			return bits_needed;
		}

		//! Checks whether \a number is a power of two.
		//! \tparam T Integral value type.
		//! \param number Value to inspect.
		//! \return True only for positive powers of two. Zero and negative values return false.
		template <typename T>
		constexpr bool is_pow2(T number) {
			static_assert(std::is_integral<T>::value, "is_pow2 must be used with integer types");

			return number > 0 && (number & (number - 1)) == 0;
		}

		//! Returns the highest power of two not greater than \a number.
		//! \tparam T Integral value type.
		//! \param number Value to inspect.
		//! \return Highest power of two not greater than \a number, or zero for zero input.
		template <typename T>
		constexpr T closest_pow2(T number) {
			static_assert(std::is_integral<T>::value, "closest_pow2 must be used with integer types");

			if (is_pow2(number))
				return number;

			// Collapse all bits below the highest set bit
			number |= number >> 1;
			number |= number >> 2;
			number |= number >> 4;
			if constexpr (sizeof(T) > 1)
				number |= number >> 8;
			if constexpr (sizeof(T) > 2)
				number |= number >> 16;
			if constexpr (sizeof(T) > 4)
				number |= number >> 32;

			// The result is now one less than the next power of two, so shift back
			return number - (number >> 1);
		}

		//! Provides packed access to fixed-width unsigned values stored in a byte span.
		//! \tparam BlockBits Number of bits occupied by each value.
		template <uint32_t BlockBits>
		struct bit_view {
			//! Largest value representable by one packed block.
			static constexpr uint32_t MaxValue = (1 << BlockBits) - 1;

			//! Bytes containing the packed values.
			std::span<uint8_t> m_data;

			//! Stores a packed value at the specified bit position.
			//! \param bitPosition Bit offset of the value within m_data.
			//! \param value Value to store. It must not exceed MaxValue.
			void set(uint32_t bitPosition, uint8_t value) noexcept {
				GAIA_ASSERT(bitPosition < (m_data.size() * 8));
				GAIA_ASSERT(value <= MaxValue);

				const uint32_t idxByte = bitPosition / 8;
				const uint32_t idxBit = bitPosition % 8;

				const uint32_t mask = ~(MaxValue << idxBit);
				m_data[idxByte] = (uint8_t)(((uint32_t)m_data[idxByte] & mask) | ((uint32_t)value << idxBit));

				const bool overlaps = idxBit + BlockBits > 8;
				if (overlaps) {
					// Value spans over two bytes
					const uint32_t shift2 = 8U - idxBit;
					const uint32_t mask2 = ~(MaxValue >> shift2);
					m_data[idxByte + 1] = (uint8_t)(((uint32_t)m_data[idxByte + 1] & mask2) | ((uint32_t)value >> shift2));
				}
			}

			//! Reads a packed value from the specified bit position.
			//! \param bitPosition Bit offset of the value within m_data.
			//! \return The decoded value.
			uint8_t get(uint32_t bitPosition) const noexcept {
				GAIA_ASSERT(bitPosition < (m_data.size() * 8));

				const uint32_t idxByte = bitPosition / 8;
				const uint32_t idxBit = bitPosition % 8;

				const uint8_t byte1 = (m_data[idxByte] >> idxBit) & MaxValue;

				const bool overlaps = idxBit + BlockBits > 8;
				if (overlaps) {
					// Value spans over two bytes
					const uint32_t shift2 = uint8_t(8U - idxBit);
					const uint32_t mask2 = MaxValue >> shift2;
					const uint8_t byte2 = uint8_t(((uint32_t)m_data[idxByte + 1] & mask2) << shift2);
					return byte1 | byte2;
				}

				return byte1;
			}
		};

		//! Swaps two individual bits in an integer-like mask.
		//! \tparam T Mask type supporting shifts and bitwise operators.
		//! \param mask Mask to modify in place.
		//! \param left Position of the first bit.
		//! \param right Position of the second bit.
		template <typename T>
		inline void swap_bits(T& mask, uint32_t left, uint32_t right) noexcept {
			if constexpr (std::is_integral_v<T>) {
				static_assert(!std::is_same_v<std::remove_cv_t<T>, bool>, "swap_bits does not support bool");

				using UnsignedMask = std::make_unsigned_t<T>;
				using WorkMask = std::conditional_t<(sizeof(UnsignedMask) < sizeof(uint32_t)), uint32_t, UnsignedMask>;

				GAIA_ASSERT(left < sizeof(UnsignedMask) * 8U);
				GAIA_ASSERT(right < sizeof(UnsignedMask) * 8U);

				const WorkMask value = static_cast<WorkMask>(static_cast<UnsignedMask>(mask));
				const WorkMask b0 = (value >> left) & WorkMask(1);
				const WorkMask b1 = (value >> right) & WorkMask(1);
				const WorkMask bxor = b0 ^ b1;
				const WorkMask m = (bxor << left) | (bxor << right);
				mask = static_cast<T>(static_cast<UnsignedMask>(value ^ m));
			} else {
				const T b0 = (mask >> left) & T(1);
				const T b1 = (mask >> right) & T(1);
				const T bxor = b0 ^ b1;
				const T m = (bxor << left) | (bxor << right);
				mask = mask ^ m;
			}
		}
	} // namespace core
} // namespace gaia
