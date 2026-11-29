#include "loader/RelocatingLoader.hpp"

#include <gtest/gtest.h>

namespace {

TEST(RelocatingLoaderTest, AppliesSignedTermsToOneFieldAndPreservesFlagsAndHoles) {
    const auto loaded = loader::prepareRelocatableLoad("HDEMO  00000000000B\n"
                                                       "T000002074B100005FFFFF0\n"
                                                       "M00000305-DEMO  \n"
                                                       "M00000305+demo  \n"
                                                       "M00000305+DEMO  \n"
                                                       "M00000606+DEMO  \n"
                                                       "M00000606+DEMO  \n"
                                                       "E000002\n",
                                                       0x100);
    const auto* image = std::get_if<loader::LoadImage>(&loaded);
    ASSERT_NE(image, nullptr);
    EXPECT_EQ(image->loadAddress, 0x100U);
    EXPECT_EQ(image->initialPc, 0x102U);
    EXPECT_EQ(image->bytes,
              (std::vector<std::uint8_t>{0, 0, 0x4B, 0x10, 0x01, 0x05, 0, 0x01, 0xF0, 0, 0}));
}

TEST(RelocatingLoaderTest, UsesTheLoadAddressForAnImplicitEntryAndAcceptsDefinitions) {
    const auto loaded = loader::prepareRelocatableLoad("HDEMO  000000000003\n"
                                                       "DVALUE 000000\n"
                                                       "T00000003000000\n"
                                                       "M00000006-DEMO  \n"
                                                       "E\n",
                                                       0xFFFFD);
    const auto* image = std::get_if<loader::LoadImage>(&loaded);
    ASSERT_NE(image, nullptr);
    EXPECT_EQ(image->initialPc, 0xFFFFDU);
    EXPECT_EQ(image->bytes, (std::vector<std::uint8_t>{0xF0, 0x00, 0x03}));
}

TEST(RelocatingLoaderTest, RejectsInvalidObjectsAndRelocationsWithRecordPositions) {
    using loader::LoadErrorCode;
    struct InvalidLoad {
        std::string_view name;
        std::string_view object;
        std::uint32_t loadAddress;
        LoadErrorCode code;
        std::size_t record;
        std::size_t column;
    };
    const InvalidLoad cases[]{
        {"unresolved reference",
         "HDEMO  000000000003\nROTHER \nT00000003000000\nM00000006+OTHER \nE\n",
         0,
         LoadErrorCode::UnresolvedExternal,
         2,
         2},
        {"undeclared external modification",
         "HDEMO  000000000003\nT00000003000000\nM00000006+OTHER \nE\n",
         0,
         LoadErrorCode::InvalidObject,
         3,
         11},
        {"modification over a hole",
         "HDEMO  000000000003\nT000000020000\nM00000006\nE\n",
         0,
         LoadErrorCode::InvalidObject,
         3,
         2},
        {"overlapping text",
         "HDEMO  000000000004\nT00000003000000\nT00000201FF\nE\n",
         0,
         LoadErrorCode::InvalidObject,
         3,
         2},
        {"overlapping modifications",
         "HDEMO  000000000004\nT0000000400000000\nM00000006\nM00000105\nE\n",
         0,
         LoadErrorCode::OverlappingModification,
         4,
         1},
        {"mixed widths at the same offset",
         "HDEMO  000000000003\nT00000003000000\nM00000005\nM00000006\nE\n",
         0,
         LoadErrorCode::OverlappingModification,
         4,
         1},
        {"address overflow",
         "HDEMO  000000000003\nT000000031FFFFF\nM00000005\nE\n",
         1,
         LoadErrorCode::RelocationOutOfRange,
         3,
         1},
        {"address underflow",
         "HDEMO  000000000003\nT00000003100000\nM00000005-DEMO  \nE\n",
         1,
         LoadErrorCode::RelocationOutOfRange,
         3,
         1},
        {"image exceeds memory",
         "HDEMO  000000000003\nE\n",
         0xFFFFE,
         LoadErrorCode::ImageOutOfRange,
         1,
         1},
        {"load address outside architecture",
         "HDEMO  000000000003\nE\n",
         0xFFFFFFFF,
         LoadErrorCode::ImageOutOfRange,
         1,
         1},
        {"empty image", "HDEMO  000000000000\nE\n", 0, LoadErrorCode::EmptyImage, 1, 1},
        {"entry outside image",
         "HDEMO  000000000003\nE000003\n",
         0,
         LoadErrorCode::InvalidObject,
         2,
         2},
        {"missing end record", "HDEMO  000000000003\n", 0, LoadErrorCode::InvalidObject, 2, 1},
    };
    for (const auto& item : cases) {
        SCOPED_TRACE(item.name);
        const auto loaded =
            loader::prepareRelocatableLoad(item.object, item.loadAddress, "bad.obj");
        const auto* error = std::get_if<loader::LoadDiagnostic>(&loaded);
        ASSERT_NE(error, nullptr);
        EXPECT_EQ(error->code, item.code);
        EXPECT_EQ(error->position, (linker::ObjectPosition{"bad.obj", item.record, item.column}));
    }
}

} // namespace
