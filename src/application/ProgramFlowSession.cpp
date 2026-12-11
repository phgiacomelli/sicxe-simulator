#include "ProgramFlowSession.hpp"

#include "assembler/ObjectPassTwo.hpp"
#include "linker/ObjectRecords.hpp"

#include <utility>

namespace flow {
namespace {

linker::ObjectPosition
originalPosition(const Segment& segment, std::size_t expandedLine, std::size_t expandedColumn) {
    const auto& origins = segment.expansion->origins;
    if (expandedLine == 0 || expandedLine > origins.size())
        return {segment.source.name, expandedLine, expandedColumn};

    const auto& origin = origins[expandedLine - 1];
    if (origin.calls.empty())
        return {segment.source.name, origin.source.line, expandedColumn};

    const auto& invocation = origin.calls.front().invocation;
    return {segment.source.name, invocation.line, invocation.column};
}

Diagnostic atExpandedLine(const Segment& segment,
                          assembler::SourcePosition position,
                          const std::string& message) {
    auto original = originalPosition(segment, position.line, position.column);
    if (original.record == position.line && original.column == position.column)
        return {std::move(original), message};

    return {std::move(original),
            message + " (linha expandida " + std::to_string(position.line) + ", coluna " +
                std::to_string(position.column) + ")"};
}

void mapModulePositions(linker::ObjectModule& module, const Segment& segment) {
    const auto map = [&segment](auto& record) {
        auto& position = record.position;
        position = originalPosition(segment, position.record, position.column);
    };
    const auto mapRecords = [&map](auto& records) {
        for (auto& record : records)
            map(record);
    };
    map(module.header);
    map(module.entry);
    mapRecords(module.definitions);
    mapRecords(module.references);
    mapRecords(module.text);
    mapRecords(module.modifications);
}

} // namespace

Session::Session(std::vector<Source> sources, Mode mode) : mode_(mode) {
    if (sources.empty())
        return;
    modules_.reserve(sources.size());
    segments_.reserve(sources.size());
    for (auto& source : sources) {
        const auto index = segments_.size();
        segments_.push_back({std::move(source), {}, {}, {}, {}});
        steps_.push_back({Operation::Expand, index});
        steps_.push_back({Operation::AssembleOne, index});
        steps_.push_back({Operation::AssembleTwo, index});
    }
    steps_.push_back({Operation::LinkOne, {}});
    steps_.push_back({Operation::LinkTwo, {}});
    steps_.push_back({Operation::PrepareLoad, {}});
}

bool Session::advance(std::optional<std::uint32_t> loadAddress) {
    if (completed_ == steps_.size() || (failure_ && !failure_->retryable))
        return false;
    failure_.reset();
    const auto& step = steps_[completed_];
    if (step.segment) {
        if (!prepareSegment(step))
            return false;
    } else if (step.operation == Operation::LinkOne) {
        layout_ = linker::LinkPassOne::run(modules_);
        if (!layout_->succeeded())
            return reject(layout_->diagnostics);
    } else if (step.operation == Operation::LinkTwo) {
        if (!finalize(loadAddress))
            return false;
    } else if (!prepareLoad(loadAddress)) {
        return false;
    }
    ++completed_;
    return true;
}

bool Session::prepareSegment(const Step& step) {
    auto& segment = segments_[*step.segment];
    if (step.operation == Operation::Expand) {
        if (!segment.source.readError.empty())
            return reject(Diagnostic{{segment.source.name, 0, 0}, segment.source.readError});
        auto expanded = macro::expand(segment.source.text, &segment.macroEvents);
        if (const auto* fail = std::get_if<macro::MacroFailure>(&expanded)) {
            failure_.emplace();
            for (const auto& diagnostic : fail->diagnostics) {
                auto message = diagnostic.message;
                for (const auto& call : diagnostic.calls)
                    message += "\n" + call.macroName + " (chamada na linha " +
                               std::to_string(call.invocation.line) + ")";
                failure_->diagnostics.push_back(
                    {{segment.source.name, diagnostic.position.line, diagnostic.position.column},
                     std::move(message)});
            }
            return false;
        }
        segment.expansion = std::get<macro::MacroSuccess>(std::move(expanded));
        return true;
    }
    if (step.operation == Operation::AssembleOne) {
        segment.layout = assembler::ObjectPassOne::run(segment.expansion->expandedText);
        if (!segment.layout->succeeded()) {
            failure_.emplace();
            for (const auto& diagnostic : segment.layout->diagnostics)
                failure_->diagnostics.push_back(
                    atExpandedLine(segment, diagnostic.position, diagnostic.message));
            return false;
        }
        return true;
    }

    auto assembled = assembler::ObjectPassTwo::run(*segment.layout);
    if (const auto* fail = std::get_if<assembler::AssemblyFailure>(&assembled)) {
        failure_.emplace();
        for (const auto& diagnostic : fail->diagnostics)
            failure_->diagnostics.push_back(
                atExpandedLine(segment, diagnostic.position, diagnostic.message));
        return false;
    }
    auto& module = std::get<linker::ObjectModule>(assembled);
    mapModulePositions(module, segment);
    auto rendered = linker::renderObject(module);
    if (const auto* fail = std::get_if<linker::ObjectFailure>(&rendered))
        return reject(fail->diagnostics);
    segment.objectRecords = std::get<std::string>(std::move(rendered));
    modules_.push_back(std::move(module));
    return true;
}

bool Session::finalize(std::optional<std::uint32_t> loadAddress) {
    if (!linked_)
        linked_ = linker::LinkPassTwo::run(modules_, *layout_, &linkChanges_);
    if (!linked_->succeeded())
        return reject(linked_->diagnostics);
    if (mode_ == Mode::Absolute && !loadAddress)
        return reject(Diagnostic{{"", 0, 0}, "Informe o endereço de carga em hexadecimal."}, true);

    const linker::LinkMode mode = mode_ == Mode::Absolute
                                      ? linker::LinkMode{linker::AbsoluteLinkMode{*loadAddress}}
                                      : linker::LinkMode{linker::RelocatableLinkMode{}};
    auto result = linker::finalizeLink(*layout_, *linked_, mode);
    if (const auto* fail = std::get_if<linker::ObjectFailure>(&result))
        return reject(fail->diagnostics, mode_ == Mode::Absolute && layout_->totalLength != 0);
    if (auto* image = std::get_if<linker::AbsoluteLinkOutput>(&result)) {
        output_ = ProgramInput{std::move(image->bytes), image->loadAddress, image->initialPc};
    } else {
        output_ = std::get<linker::RelocatableLinkOutput>(std::move(result));
    }
    return true;
}

bool Session::prepareLoad(std::optional<std::uint32_t> loadAddress) {
    if (mode_ == Mode::Absolute)
        return true;
    if (!loadAddress)
        return reject(Diagnostic{{"", 0, 0}, "Informe o endereço de carga em hexadecimal."}, true);
    auto loaded = loader::prepareRelocatableLoad(
        combinedObject()->records, *loadAddress, "Objeto combinado", &loadChanges_);
    if (const auto* error = std::get_if<loader::LoadDiagnostic>(&loaded)) {
        const bool retryable = error->code == loader::LoadErrorCode::ImageOutOfRange ||
                               error->code == loader::LoadErrorCode::RelocationOutOfRange;
        return reject(Diagnostic{error->position, error->message}, retryable);
    }
    auto& image = std::get<loader::LoadImage>(loaded);
    relocated_ = ProgramInput{std::move(image.bytes), image.loadAddress, image.initialPc};
    return true;
}

void Session::invalidateRelocatableLoad() {
    if (relocated_) {
        --completed_;
        relocated_.reset();
        loadChanges_.clear();
    }
}

const linker::RelocatableLinkOutput* Session::combinedObject() const {
    return std::get_if<linker::RelocatableLinkOutput>(&output_);
}

const ProgramInput* Session::absoluteImage() const {
    return std::get_if<ProgramInput>(&output_);
}

const ProgramInput* Session::program() const {
    if (steps_.empty() || completed_ != steps_.size())
        return nullptr;
    return relocated_ ? &*relocated_ : absoluteImage();
}

bool Session::reject(Diagnostic diagnostic, bool retryable) {
    failure_ = Failure{{std::move(diagnostic)}, retryable};
    return false;
}

bool Session::reject(const std::vector<linker::ObjectDiagnostic>& diagnostics, bool retryable) {
    failure_ = Failure{{}, retryable};
    for (const auto& diagnostic : diagnostics)
        failure_->diagnostics.push_back({diagnostic.position, diagnostic.message});
    return false;
}

} // namespace flow
