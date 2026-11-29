#include "ObjectProgramReader.hpp"

#include <array>
#include <fstream>
#include <utility>

ObjectProgramResult ObjectProgramReader::read(const std::filesystem::path& path,
                                              std::uint32_t loadAddress) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        return InputFault{InputFaultCode::OpenFailed};
    }
    std::ifstream input(path, std::ios::binary);
    if (!input.is_open()) {
        return InputFault{InputFaultCode::OpenFailed};
    }
    std::string records;
    std::array<char, 4096> buffer{};
    while (input.read(buffer.data(), buffer.size()) || input.gcount() != 0) {
        records.append(buffer.data(), static_cast<std::size_t>(input.gcount()));
    }
    if (input.bad() || !input.eof()) {
        return InputFault{InputFaultCode::ReadFailed};
    }

    const auto fileName = path.u8string();
    auto result = loader::prepareRelocatableLoad(
        records, loadAddress, std::string(fileName.begin(), fileName.end()));
    if (auto* image = std::get_if<loader::LoadImage>(&result)) {
        return ProgramInput{std::move(image->bytes), image->loadAddress, image->initialPc};
    }
    return std::get<loader::LoadDiagnostic>(std::move(result));
}
