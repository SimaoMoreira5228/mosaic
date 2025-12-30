#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "format_fixture.hpp"

namespace mosaic::fmt {

namespace {

void expect_idempotent(const std::string& label, const std::string& text) {
    const auto once = try_format(text);
    ASSERT_TRUE(once.has_value()) << label << ": " << format_error_message(once.error());

    const auto twice = try_format(*once);
    ASSERT_TRUE(twice.has_value()) << label << ": second pass failed";
    EXPECT_EQ(*once, *twice) << label;
}

}

TEST(Idempotency, FormattingFmtGoldenInputsTwiceChangesNothing) {
    std::size_t checked = 0;
    for (const auto& path : mos_files(MOSAIC_FMT_GOLDEN_DIR)) {
        if (path.filename() != "input.mos") {
            continue;
        }

        expect_idempotent(path.string(), read_text(path));
        ++checked;
    }
    EXPECT_GT(checked, 10U);
}

TEST(Idempotency, ExpectedGoldenOutputsAreFixpoints) {
    for (const auto& path : mos_files(MOSAIC_FMT_GOLDEN_DIR)) {
        if (path.filename() != "expected.mos") {
            continue;
        }

        const std::string text = read_text(path);
        EXPECT_EQ(format_text(text), text) << path;
    }
}

TEST(Idempotency, FrontGoldensAreIdempotent) {
    std::size_t checked = 0;
    for (const auto& path : mos_files(MOSAIC_FRONT_GOLDEN_DIR)) {
        const std::string text = read_text(path);
        if (!try_format(text)) {
            continue;
        }

        expect_idempotent(path.string(), text);
        ++checked;
    }
    EXPECT_GT(checked, 5U);
}

TEST(Idempotency, FrontGoldensWithSyntaxErrorsAreRejected) {
    for (const char* name : {"lifetime_reserved.mos", "literal_overflow.mos"}) {
        const auto result =
            try_format(read_text(std::filesystem::path(MOSAIC_FRONT_GOLDEN_DIR) / name));
        ASSERT_FALSE(result.has_value()) << name;
        EXPECT_EQ(result.error(), FormatError::ParseErrors);
    }
}

TEST(Idempotency, InjectedCommentsAreStable) {
    const std::vector<std::string> kinds = {
        " // c\n",
        "\n// own\n",
        " /* b */ ",
        "/* b */",
        "\n\n// blank\n\n",
    };

    std::size_t checked = 0;
    for (const auto& path : mos_files(MOSAIC_FRONT_GOLDEN_DIR)) {
        const std::string text = read_text(path);
        if (!try_format(text)) {
            continue;
        }

        for (std::size_t kind = 0; kind < kinds.size(); ++kind) {
            std::string variant;
            std::size_t counter = 0;
            for (std::size_t i = 0; i < text.size(); ++i) {
                variant.push_back(text[i]);
                const bool boundary = text[i] == ';' || text[i] == '{' || text[i] == ',';
                if (boundary && counter++ % 3 == kind % 3) {
                    variant += kinds[kind];
                }
            }

            if (!try_format(variant)) {
                continue;
            }

            expect_idempotent(path.string() + " variant " + std::to_string(kind), variant);
            ++checked;
        }
    }
    EXPECT_GT(checked, 20U);
}

}
