#pragma once

#include "ProgramInput.hpp"
#include "assembler/ObjectPassOne.hpp"
#include "linker/LinkPassTwo.hpp"
#include "linker/Linker.hpp"
#include "loader/RelocatingLoader.hpp"
#include "macros/MacroProcessor.hpp"

namespace flow {

enum class Mode { Relocatable, Absolute };
enum class Operation { Expand, AssembleOne, AssembleTwo, LinkOne, LinkTwo, PrepareLoad };

struct Source {
    std::string name;
    std::string text;
    std::string readError;
};

struct Step {
    Operation operation;
    std::optional<std::size_t> segment;
};

struct Segment {
    Source source;
    std::optional<macro::MacroSuccess> expansion;
    std::vector<macro::MacroEvent> macroEvents;
    std::optional<assembler::ObjectPassOneResult> layout;
    std::string objectRecords;
};

struct Diagnostic {
    linker::ObjectPosition position;
    std::string message;
};

struct Failure {
    std::vector<Diagnostic> diagnostics;
    bool retryable{};
};

// A session owns each pass result and advances only on an explicit operation.
class Session {
public:
    Session(std::vector<Source> sources, Mode mode);

    bool advance(std::optional<std::uint32_t> loadAddress = {});
    void invalidateRelocatableLoad();

    Mode mode() const {
        return mode_;
    }
    const std::vector<Step>& steps() const {
        return steps_;
    }
    std::size_t completed() const {
        return completed_;
    }
    const std::optional<Failure>& failure() const {
        return failure_;
    }
    const std::vector<Segment>& segments() const {
        return segments_;
    }
    const std::vector<linker::ObjectModule>& modules() const {
        return modules_;
    }
    const std::optional<linker::LinkPassOneResult>& layout() const {
        return layout_;
    }
    const std::optional<linker::LinkPassTwoResult>& linked() const {
        return linked_;
    }
    const std::vector<linker::LinkFieldChange>& linkChanges() const {
        return linkChanges_;
    }
    const std::vector<loader::LoadFieldChange>& loadChanges() const {
        return loadChanges_;
    }
    const linker::RelocatableLinkOutput* combinedObject() const;
    const ProgramInput* absoluteImage() const;
    const ProgramInput* program() const;

private:
    Mode mode_;
    std::vector<Step> steps_;
    std::size_t completed_{};
    std::vector<Segment> segments_;
    std::vector<linker::ObjectModule> modules_;
    std::optional<linker::LinkPassOneResult> layout_;
    std::optional<linker::LinkPassTwoResult> linked_;
    std::vector<linker::LinkFieldChange> linkChanges_;
    std::vector<loader::LoadFieldChange> loadChanges_;
    std::variant<std::monostate, linker::RelocatableLinkOutput, ProgramInput> output_;
    std::optional<ProgramInput> relocated_;
    std::optional<Failure> failure_;

    bool prepareSegment(const Step& step);
    bool finalize(std::optional<std::uint32_t> loadAddress);
    bool prepareLoad(std::optional<std::uint32_t> loadAddress);
    bool reject(Diagnostic diagnostic, bool retryable = false);
    bool reject(const std::vector<linker::ObjectDiagnostic>& diagnostics, bool retryable = false);
};

} // namespace flow
