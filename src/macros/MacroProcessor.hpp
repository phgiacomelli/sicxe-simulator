#pragma once

#include "MacroResult.hpp"

#include <string_view>
#include <utility>

namespace macro {

enum class MacroEventKind { Definition, BindArguments };

struct MacroEvent {
    MacroEventKind kind;
    std::string name;
    SourcePosition position;
    std::vector<ExpansionFrame> calls;
    std::vector<std::pair<std::string, std::string>> arguments;
};

// Limits per source: 128 active calls and 100000 instantiated body lines.
// No I/O, Qt, VM, assembly or shared state between invocations.
MacroResult expand(std::string_view sourceText, std::vector<MacroEvent>* events = nullptr);

} // namespace macro
