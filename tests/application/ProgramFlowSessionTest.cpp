#include "application/ProgramFlowSession.hpp"

#include "assembler/ObjectAssembler.hpp"
#include "core/Machine.hpp"
#include "linker/ObjectRecords.hpp"

#include <algorithm>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>

namespace {

flow::Source example(const char* name) {
    std::ifstream file(std::string(PROGRAM_FLOW_EXAMPLES) + '/' + name, std::ios::binary);
    EXPECT_TRUE(file.is_open());
    return {name, {std::istreambuf_iterator<char>{file}, {}}, {}};
}

std::vector<flow::Source> demonstration() {
    return {example("main.asm"), example("twice.asm")};
}

void advanceTo(flow::Session& session, std::size_t completed, std::uint32_t address = 0x100) {
    while (session.completed() < completed) {
        const auto before = session.completed();
        ASSERT_TRUE(session.advance(address)) << "Failed at step " << before;
        ASSERT_EQ(session.completed(), before + 1);
    }
}

TEST(ProgramFlowSessionTest, ExpandsNestedMacrosAndEmitsIndependentModulesInOrder) {
    const auto sources = demonstration();
    flow::Session session(sources, flow::Mode::Relocatable);
    ASSERT_EQ(session.steps().size(), 9U);
    ASSERT_TRUE(session.advance());
    ASSERT_TRUE(session.segments()[0].expansion);
    EXPECT_TRUE(session.segments()[0].macroEvents.empty());
    EXPECT_TRUE(session.modules().empty());
    advanceTo(session, 6);
    ASSERT_EQ(session.modules().size(), 2U);
    EXPECT_EQ(session.modules()[0].header.name, "MAIN");
    EXPECT_EQ(session.modules()[1].header.name, "LIB");
    const auto& lib = session.segments()[1];
    ASSERT_EQ(lib.macroEvents.size(), 4U);
    ASSERT_EQ(lib.macroEvents[1].arguments.size(), 2U);
    ASSERT_EQ(lib.macroEvents[3].arguments.size(), 2U);
    EXPECT_EQ(lib.macroEvents[0].name, "TWOVAL");
    EXPECT_EQ(lib.macroEvents[1].arguments[1].second, "7");
    EXPECT_EQ(lib.macroEvents[2].name, "LOADN");
    EXPECT_EQ(lib.macroEvents[3].arguments[1].second, "7");
    const auto& expansion = *lib.expansion;
    const auto generated =
        std::find_if(expansion.origins.begin(), expansion.origins.end(), [](const auto& origin) {
            return origin.calls.size() == 2;
        });
    ASSERT_NE(generated, expansion.origins.end());
    EXPECT_EQ(generated->calls[0].macroName, "TWOVAL");
    EXPECT_EQ(generated->calls[1].macroName, "LOADN");
    const auto& lines = lib.layout->lines;
    const auto assembledLine = std::find_if(lines.begin(), lines.end(), [&](const auto& line) {
        return line.source().number == generated->expandedLine;
    });
    ASSERT_NE(assembledLine, lines.end());
    const auto& statement = assembledLine->source().statement;
    ASSERT_TRUE(statement && statement->label && statement->operand);
    EXPECT_EQ(statement->label->key, "TWICE");
    EXPECT_EQ(statement->operation.key, "LDA");
    EXPECT_EQ(statement->operand->text, "#7");
    EXPECT_FALSE(session.segments()[0].layout->findSymbol("TWICE"));
    EXPECT_FALSE(lib.layout->findSymbol("ENTRY"));
    for (std::size_t index = 0; index < sources.size(); ++index) {
        const auto expanded = macro::expand(sources[index].text);
        const auto assembled =
            assembler::assembleObject(std::get<macro::MacroSuccess>(expanded).expandedText);
        const auto rendered = linker::renderObject(std::get<linker::ObjectModule>(assembled));
        EXPECT_EQ(session.segments()[index].objectRecords, std::get<std::string>(rendered));
    }
}

TEST(ProgramFlowSessionTest, LoadsBothModesAndMatchesTheProductionLinker) {
    flow::Session absolute(demonstration(), flow::Mode::Absolute);
    flow::Session relocatable(demonstration(), flow::Mode::Relocatable);
    advanceTo(absolute, 9);
    advanceTo(relocatable, 9);
    ASSERT_NE(absolute.program(), nullptr);
    ASSERT_NE(relocatable.program(), nullptr);
    EXPECT_EQ(*absolute.program(), *relocatable.program());
    EXPECT_EQ(absolute.program()->initialPc, 0x101U);
    const auto output = linker::link(absolute.modules(), linker::AbsoluteLinkMode{0x100});
    EXPECT_EQ(absolute.program()->bytes, std::get<linker::AbsoluteLinkOutput>(output).bytes);
    const auto object = linker::link(relocatable.modules(), linker::RelocatableLinkMode{});
    ASSERT_NE(relocatable.combinedObject(), nullptr);
    EXPECT_EQ(relocatable.combinedObject()->records,
              std::get<linker::RelocatableLinkOutput>(object).records);
    ASSERT_FALSE(relocatable.linkChanges().empty());
    const auto& call = relocatable.linkChanges().front();
    ASSERT_EQ(call.terms.size(), 1U);
    EXPECT_EQ(call.terms.front().symbol, "TWICE");
    EXPECT_EQ(call.terms.front().globalOffset, 0x11U);
    ASSERT_FALSE(relocatable.loadChanges().empty());
    const auto& adjustment = relocatable.loadChanges().front();
    EXPECT_EQ(adjustment.before, 0x11U);
    EXPECT_EQ(adjustment.after, 0x111U);
    EXPECT_EQ(adjustment.memoryAddress, 0x102U);
    const auto& program = *relocatable.program();
    Machine machine;
    ASSERT_TRUE(std::holds_alternative<LoadSuccess>(
        machine.loadProgram(program.bytes, program.loadAddress, program.initialPc)));
    for (int step = 0; step < 5; ++step)
        ASSERT_TRUE(std::holds_alternative<StepSuccess>(machine.step()));
    const auto snapshot = machine.snapshot();
    EXPECT_EQ(snapshot.registers.a, 14U);
    EXPECT_EQ(snapshot.memory[0x110], 14U);
}

TEST(ProgramFlowSessionTest, SupportsOneAndThreeSectionsInTheGivenOrder) {
    flow::Session single({{"one.asm", "ONLY START 0\nENTRY LDA #7\n      END ENTRY\n", {}}},
                         flow::Mode::Relocatable);
    advanceTo(single, 6);
    ASSERT_NE(single.program(), nullptr);
    EXPECT_EQ(single.program()->bytes, (std::vector<std::uint8_t>{1, 0, 7}));
    ASSERT_EQ(single.layout()->sections.size(), 1U);

    auto main = example("main.asm");
    flow::Source data{
        "data.asm", "DATA  START 0\n      EXTDEF VALUE\nVALUE WORD 7\n      END\n", {}};
    flow::Source lib{"lib.asm",
                     "LIB   START 0\n      EXTDEF TWICE\n      EXTREF VALUE\nTWICE +LDA VALUE\n"
                     "      ADDR A,A\n      RSUB\n      END\n",
                     {}};
    flow::Session triple({std::move(main), std::move(data), std::move(lib)},
                         flow::Mode::Relocatable);
    advanceTo(triple, 12);
    ASSERT_NE(triple.program(), nullptr);
    ASSERT_EQ(triple.layout()->sections.size(), 3U);
    EXPECT_EQ(triple.layout()->sections[1].name, "DATA");
    EXPECT_EQ(triple.layout()->sections[1].baseOffset, 0x11U);
    EXPECT_EQ(triple.layout()->sections[2].name, "LIB");
    EXPECT_EQ(triple.layout()->sections[2].baseOffset, 0x14U);
    EXPECT_EQ(triple.program()->bytes[4], 0x14);
}

TEST(ProgramFlowSessionTest, RetriesAnAddressWithoutPreparingTheSectionsAgain) {
    flow::Session absolute(demonstration(), flow::Mode::Absolute);
    advanceTo(absolute, 7);
    EXPECT_FALSE(absolute.advance(0xFFFFF));
    ASSERT_TRUE(absolute.failure()->retryable);
    ASSERT_TRUE(absolute.linked()->succeeded());
    const auto* originalLink = &absolute.linked()->intermediate->text;
    advanceTo(absolute, 9, 0xA00);
    ASSERT_NE(absolute.program(), nullptr);
    EXPECT_EQ(absolute.program()->initialPc, 0xA01U);
    EXPECT_EQ(&absolute.linked()->intermediate->text, originalLink);

    flow::Session relocatable(demonstration(), flow::Mode::Relocatable);
    advanceTo(relocatable, 8);
    EXPECT_FALSE(relocatable.advance(0xFFFFF));
    ASSERT_TRUE(relocatable.failure()->retryable);
    const auto* object = relocatable.combinedObject();
    advanceTo(relocatable, 9);
    relocatable.invalidateRelocatableLoad();
    EXPECT_EQ(relocatable.completed(), 8U);
    EXPECT_EQ(relocatable.program(), nullptr);
    advanceTo(relocatable, 9, 0xA00);
    ASSERT_NE(relocatable.program(), nullptr);
    EXPECT_EQ(relocatable.combinedObject(), object);
    EXPECT_EQ(*relocatable.program(), *absolute.program());
}

TEST(ProgramFlowSessionTest, KeepsCompletedStepsAfterSourceAndLinkingFailures) {
    flow::Session invalid({example("main.asm"), {"missing.asm", {}, "Arquivo inacessível."}},
                          flow::Mode::Relocatable);
    advanceTo(invalid, 3);
    EXPECT_FALSE(invalid.advance());
    ASSERT_TRUE(invalid.failure());
    EXPECT_FALSE(invalid.failure()->retryable);
    EXPECT_EQ(invalid.failure()->diagnostics.front().position.file, "missing.asm");
    EXPECT_EQ(invalid.modules().front().header.name, "MAIN");
    EXPECT_EQ(invalid.program(), nullptr);

    flow::Session invalidAssembly(
        {example("main.asm"), {"bad.asm", "BAD START 0\n    UNKNOWN #1\n    END\n", {}}},
        flow::Mode::Relocatable);
    advanceTo(invalidAssembly, 4);
    EXPECT_FALSE(invalidAssembly.advance());
    ASSERT_TRUE(invalidAssembly.failure());
    const auto& position = invalidAssembly.failure()->diagnostics.front().position;
    EXPECT_EQ(position.file, "bad.asm");
    EXPECT_EQ(position.record, 2U);
    EXPECT_EQ(invalidAssembly.modules().front().header.name, "MAIN");

    flow::Session unresolved({example("main.asm")}, flow::Mode::Relocatable);
    advanceTo(unresolved, 4);
    EXPECT_FALSE(unresolved.advance(0x100));
    ASSERT_TRUE(unresolved.failure());
    EXPECT_FALSE(unresolved.failure()->retryable);
    EXPECT_NE(unresolved.failure()->diagnostics.front().message.find("TWICE"), std::string::npos);
    EXPECT_FALSE(unresolved.advance());
    EXPECT_EQ(unresolved.completed(), 4U);
}

TEST(ProgramFlowSessionTest, LocatesLinkErrorsInTheOriginalSourceAfterExpansion) {
    flow::Session session({{"macro.asm",
                            "        MCDEFN\n"
                            "MARK    CALLER V\n"
                            "MARK    +JSUB V\n"
                            "        MCEND\n"
                            "MAIN    START 0\n"
                            "        EXTREF TWICE\n"
                            "ENTRY   CALLER TWICE\n"
                            "        +JSUB TWICE\n"
                            "        END ENTRY\n",
                            {}}},
                          flow::Mode::Relocatable);
    advanceTo(session, 4);
    EXPECT_FALSE(session.advance());
    ASSERT_TRUE(session.failure());
    const auto& diagnostics = session.failure()->diagnostics;
    ASSERT_EQ(diagnostics.size(), 2U);
    EXPECT_EQ(diagnostics[0].position, (linker::ObjectPosition{"macro.asm", 7, 9}));
    EXPECT_EQ(diagnostics[1].position, (linker::ObjectPosition{"macro.asm", 8, 15}));
}

} // namespace
