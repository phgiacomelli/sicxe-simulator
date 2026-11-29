#pragma once

#include "linker/ObjectDiagnostic.hpp"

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

// Prepares one linked, zero-origin object. Reserved bytes in the image are zero.
// E supplies the entry offset. An E record without an offset starts at the load address.
RelocatingLoadResult prepareRelocatableLoad(std::string_view records,
                                            std::uint32_t loadAddress,
                                            std::string_view fileName = {});

} // namespace loader
