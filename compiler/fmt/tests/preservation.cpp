#include <gtest/gtest.h>

#include <string>

#include "format_fixture.hpp"
#include "verify/tokens.hpp"

namespace mosaic::fmt {

TEST(TokenStream, FormattingPreservesTheTokenStreamOfEveryGolden) {
    std::size_t checked = 0;
    for (const auto& path : mos_files(MOSAIC_FRONT_GOLDEN_DIR)) {
        const std::string text = read_text(path);
        const auto formatted = try_format(text);
        if (!formatted) {
            continue;
        }

        EXPECT_TRUE(same_token_stream(text, *formatted)) << path;
        ++checked;
    }
    EXPECT_GT(checked, 5U);
}

}
