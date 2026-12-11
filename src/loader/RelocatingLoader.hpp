#pragma once

#include "linker/ObjectDiagnostic.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace loader {

struct LoadImage {
    std::vector<std::uint8_t> bytes;
    std::uint32_t loadAddress{};
    std::uint32_t initialPc{};
};

enum class LoadErrorCode {
    InvalidObject,
    UnresolvedExternal,
    EmptyImage,
    ImageOutOfRange,
    OverlappingModification,
    RelocationOutOfRange,
};

struct LoadDiagnostic {
    LoadErrorCode code;
    linker::ObjectPosition position;
    std::string message;
};

using RelocatingLoadResult = std::variant<LoadImage, LoadDiagnostic>;

struct LoadFieldChange {
    std::uint32_t programOffset;
    std::uint32_t memoryAddress;
    std::uint8_t halfBytes;
    std::int64_t coefficient;
    std::uint32_t before;
    std::uint32_t after;
    std::array<std::uint8_t, 3> beforeBytes;
    std::array<std::uint8_t, 3> afterBytes;
};

// Prepares one linked, zero-origin object. Reserved bytes in the image are zero.
// E supplies the entry offset. An E record without an offset starts at the load address.
RelocatingLoadResult prepareRelocatableLoad(std::string_view records,
                                            std::uint32_t loadAddress,
                                            std::string_view fileName = {},
                                            std::vector<LoadFieldChange>* changes = nullptr);

} // namespace loader
