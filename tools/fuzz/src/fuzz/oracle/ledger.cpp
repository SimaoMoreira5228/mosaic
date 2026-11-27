#include "fuzz/oracle/ledger.hpp"

#include <charconv>
#include <map>
#include <sstream>

namespace mosaic::fuzz {

namespace {

constexpr int id_limit = 1000;

struct Tally {
    int created = 0;
    int dropped = 0;
};

}

LedgerVerdict check_drop_ledger(std::string_view program_output) {
    std::map<int, Tally> tallies;
    std::istringstream lines{std::string(program_output)};
    std::string line;

    while (std::getline(lines, line)) {
        int value = 0;
        const auto parsed = std::from_chars(line.data(), line.data() + line.size(), value);
        const bool numeric = parsed.ec == std::errc{} && parsed.ptr == line.data() + line.size();
        if (!numeric || value == 0 || value >= id_limit || value <= -id_limit) {
            continue;
        }

        if (value > 0) {
            ++tallies[value].created;
        } else {
            ++tallies[-value].dropped;
        }
    }

    LedgerVerdict verdict;
    for (const auto& [id, tally] : tallies) {
        if (tally.dropped < tally.created) {
            verdict.leaked = true;
            verdict.detail = "value " + std::to_string(id) + " was created and never released";
        } else if (tally.dropped > tally.created) {
            verdict.double_dropped = true;
            verdict.detail = "value " + std::to_string(id) + " was released more than once";
        }
    }
    return verdict;
}

}
