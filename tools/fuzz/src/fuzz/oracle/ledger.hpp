#pragma once

#include <string>
#include <string_view>

namespace mosaic::fuzz {

struct LedgerVerdict {
    bool leaked = false;
    bool double_dropped = false;
    std::string detail;
};

[[nodiscard]] LedgerVerdict check_drop_ledger(std::string_view program_output);

}
