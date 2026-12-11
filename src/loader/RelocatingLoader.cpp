#include "RelocatingLoader.hpp"

#include "linker/ObjectRecords.hpp"
#include "linker/RelocationField.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace loader {
namespace {

struct LoadTerms {
    std::int64_t coefficient;
    const linker::ModificationRecord* firstRecord;
};

} // namespace

RelocatingLoadResult prepareRelocatableLoad(std::string_view records,
                                            std::uint32_t loadAddress,
                                            std::string_view fileName,
                                            std::vector<LoadFieldChange>* changes) {
    if (changes)
        changes->clear();
    auto parsed = linker::parseObject(records, fileName);
    if (auto* failure = std::get_if<linker::ObjectFailure>(&parsed)) {
        auto& diagnostic = failure->diagnostics.front();
        return LoadDiagnostic{LoadErrorCode::InvalidObject,
                              std::move(diagnostic.position),
                              std::move(diagnostic.message)};
    }
    const auto& object = std::get<linker::ObjectModule>(parsed);
    if (!object.references.empty()) {
        const auto& reference = object.references.front();
        return LoadDiagnostic{LoadErrorCode::UnresolvedExternal,
                              reference.position,
                              "Referencia externa pendente: '" + reference.name +
                                  "'. Ligue o objeto antes de carregar."};
    }
    const auto& header = object.header;
    if (header.length == 0) {
        return LoadDiagnostic{LoadErrorCode::EmptyImage, header.position, "A imagem esta vazia."};
    }
    if (loadAddress >= linker::ObjectAddressSpaceBytes ||
        header.length > linker::ObjectAddressSpaceBytes - loadAddress) {
        return LoadDiagnostic{LoadErrorCode::ImageOutOfRange,
                              header.position,
                              "A imagem ultrapassa o espaco de carga de 20 bits."};
    }

    // The parser validates E, T and M, including that each M targets initialized bytes.
    // With no R records, every M targets the section itself.
    LoadImage image{{}, loadAddress, loadAddress + object.entry.offset.value_or(0)};
    image.bytes.resize(header.length);
    for (const auto& text : object.text) {
        std::copy(text.bytes.begin(), text.bytes.end(), image.bytes.begin() + text.offset);
    }

    using Field = std::pair<std::uint32_t, linker::RelocationWidth>;
    std::map<Field, LoadTerms> fields;
    for (const auto& modification : object.modifications) {
        const Field key{modification.offset,
                        static_cast<linker::RelocationWidth>(modification.halfBytes)};
        auto entry = fields.try_emplace(key, LoadTerms{0, &modification}).first;
        entry->second.coefficient += modification.sign == linker::ModificationSign::Add ? 1 : -1;
    }

    std::size_t previousEnd = 0;
    for (const auto& [key, terms] : fields) {
        const auto [offset, width] = key;
        const auto& position = terms.firstRecord->position;
        if (offset < previousEnd) {
            return LoadDiagnostic{LoadErrorCode::OverlappingModification,
                                  position,
                                  "Campos de modificacao distintos compartilham bytes."};
        }
        const std::span<std::uint8_t, 3> bytes{image.bytes.data() + offset, 3};
        const std::array beforeBytes{bytes[0], bytes[1], bytes[2]};
        const auto before = linker::readRelocationField(bytes, width);
        if (width == linker::RelocationWidth::Address) {
            const auto address = linker::relocateAddress(before, terms.coefficient, loadAddress);
            if (!address) {
                return LoadDiagnostic{LoadErrorCode::RelocationOutOfRange,
                                      position,
                                      "Endereco de formato 4 fora dos 20 bits."};
            }
            linker::writeRelocationField(bytes, width, *address);
        } else {
            linker::writeRelocationField(
                bytes, width, linker::relocateWord(before, terms.coefficient, loadAddress));
        }
        if (changes)
            changes->push_back({offset,
                                loadAddress + offset,
                                static_cast<std::uint8_t>(width),
                                terms.coefficient,
                                before,
                                linker::readRelocationField(bytes, width),
                                beforeBytes,
                                {bytes[0], bytes[1], bytes[2]}});
        previousEnd = offset + bytes.size();
    }
    return image;
}

} // namespace loader
