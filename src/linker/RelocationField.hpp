#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace linker {

enum class RelocationWidth : std::uint8_t {
    Address = 5,
    Word = 6,
};

constexpr std::uint32_t relocationMask(RelocationWidth width) noexcept {
    return width == RelocationWidth::Address ? 0xFFFFFU : 0xFFFFFFU;
}

// Bound the signed load term before multiplying. It may bring a negative
// or oversized value back within the 20-bit address range.
constexpr std::optional<std::uint32_t>
relocateAddress(std::int64_t before, std::int64_t coefficient, std::uint32_t load) noexcept {
    const auto maxAddress = relocationMask(RelocationWidth::Address);
    const auto base = static_cast<std::uint64_t>(before);
    auto value = base;
    if (load != 0 && coefficient < 0) {
        const auto magnitude = 0U - static_cast<std::uint64_t>(coefficient);
        if (before < 0 || magnitude > base / load) {
            return std::nullopt;
        }
        value -= magnitude * load;
    } else if (load != 0 && coefficient > 0) {
        const auto magnitude = static_cast<std::uint64_t>(coefficient);
        // Unsigned subtraction also represents the distance from a negative base.
        if (before > maxAddress || magnitude > (maxAddress - base) / load) {
            return std::nullopt;
        }
        value += magnitude * load;
    }
    if (value > maxAddress) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

constexpr std::uint32_t
relocateWord(std::int64_t before, std::int64_t coefficient, std::uint32_t load) noexcept {
    // Unsigned arithmetic preserves the low 24 bits even for negative terms.
    const auto value =
        static_cast<std::uint64_t>(before) + static_cast<std::uint64_t>(coefficient) * load;
    return static_cast<std::uint32_t>(value & relocationMask(RelocationWidth::Word));
}

// Both fields occupy three big-endian bytes. M05 excludes the high nibble.
constexpr std::uint32_t readRelocationField(std::span<const std::uint8_t, 3> bytes,
                                            RelocationWidth width) noexcept {
    const auto encoded = (static_cast<std::uint32_t>(bytes[0]) << 16U) |
                         (static_cast<std::uint32_t>(bytes[1]) << 8U) | bytes[2];
    return encoded & relocationMask(width);
}

// Stores the low bits of value and preserves the high nibble for M05.
constexpr void writeRelocationField(std::span<std::uint8_t, 3> bytes,
                                    RelocationWidth width,
                                    std::uint32_t value) noexcept {
    const auto firstByte = value >> 16U;
    bytes[0] = static_cast<std::uint8_t>(
        width == RelocationWidth::Address ? (bytes[0] & 0xF0U) | (firstByte & 0x0FU) : firstByte);
    bytes[1] = static_cast<std::uint8_t>(value >> 8U);
    bytes[2] = static_cast<std::uint8_t>(value);
}

} // namespace linker
