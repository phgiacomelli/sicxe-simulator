#pragma once

#include "ProgramInput.hpp"
#include "loader/RelocatingLoader.hpp"

#include <filesystem>

using ObjectProgramResult = std::variant<ProgramInput, InputFault, loader::LoadDiagnostic>;

class ObjectProgramReader {
public:
    static ObjectProgramResult read(const std::filesystem::path& path, std::uint32_t loadAddress);
};
