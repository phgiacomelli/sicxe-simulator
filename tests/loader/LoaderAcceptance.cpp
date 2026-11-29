#include "application/ObjectProgramReader.hpp"
#include "application/RawBinaryReader.hpp"
#include "core/Machine.hpp"

#include <charconv>
#include <iostream>
#include <optional>
#include <string_view>

namespace {

std::optional<std::uint32_t> reportedAddress(std::string_view text) {
    if (!text.starts_with("0x") || text.size() == 2) {
        return std::nullopt;
    }
    text.remove_prefix(2);
    std::uint32_t address{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, address, 16);
    if (result.ec != std::errc{} || result.ptr != end) {
        return std::nullopt;
    }
    return address;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 5) {
        return 2;
    }
    const auto load = reportedAddress(argv[3]);
    const auto pc = reportedAddress(argv[4]);
    if (!load || !pc || *pc != *load + 1U) {
        std::cerr << "The absolute path did not report the nonzero entry offset.\n";
        return 1;
    }
    const auto relocatable = ObjectProgramReader::read(argv[1], *load);
    const auto absolute = RawBinaryReader::read(argv[2], *load, *pc);
    const auto* program = std::get_if<ProgramInput>(&relocatable);
    const auto* binary = std::get_if<ProgramInput>(&absolute);
    if (!program || !binary || *program != *binary || program->bytes.size() != 25U) {
        std::cerr << "Relocatable and absolute loading produced different program inputs.\n";
        return 1;
    }

    Machine objectMachine(0x1000);
    Machine binaryMachine(0x1000);
    if (!std::holds_alternative<LoadSuccess>(
            objectMachine.loadProgram(program->bytes, program->loadAddress, program->initialPc)) ||
        !std::holds_alternative<LoadSuccess>(
            binaryMachine.loadProgram(binary->bytes, binary->loadAddress, binary->initialPc))) {
        std::cerr << "The VM could not load both images.\n";
        return 1;
    }
    for (int step = 0; step < 5; ++step) {
        if (!std::holds_alternative<StepSuccess>(objectMachine.step()) ||
            !std::holds_alternative<StepSuccess>(binaryMachine.step())) {
            std::cerr << "The VM failed at step " << step + 1 << '\n';
            return 1;
        }
    }
    const auto objectState = objectMachine.snapshot();
    const auto binaryState = binaryMachine.snapshot();
    if (objectState.registers != binaryState.registers ||
        objectState.memory != binaryState.memory || objectState.registers.a != 14 ||
        objectState.registers.l != *load + 5 || objectState.registers.pc != *load + 8 ||
        objectState.memory[*load + 0xE] != 0 || objectState.memory[*load + 0xF] != 0 ||
        objectState.memory[*load + 0x10] != 14) {
        std::cerr << "Unexpected registers or stored result after five steps.\n";
        return 1;
    }
    return 0;
}
