#include "fuzz/minimize/minimize.hpp"

#include <algorithm>

namespace mosaic::fuzz {

namespace {

std::size_t indent_of(const std::string& line) {
    std::size_t count = 0;
    while (count < line.size() && line[count] == ' ') {
        ++count;
    }
    return count;
}

bool ends_with_open_brace(const std::string& line) {
    return !line.empty() && line.back() == '{';
}

std::size_t block_end(const std::vector<std::string>& lines, std::size_t start) {
    const std::size_t indent = indent_of(lines[start]);
    for (std::size_t i = start + 1; i < lines.size(); ++i) {
        const bool closes = indent_of(lines[i]) == indent && lines[i].size() > indent &&
            lines[i][indent] == '}' && !ends_with_open_brace(lines[i]);
        if (closes) {
            return i;
        }
    }
    return lines.size() - 1;
}

class Reducer {
  public:
    Reducer(
        std::vector<std::string> lines,
        std::size_t protected_prefix,
        const StillFails& still_fails,
        const MinimizeBudget& budget
    ) :
        lines_(std::move(lines)), protected_(protected_prefix), still_fails_(still_fails),
        budget_(budget) {
    }

    std::vector<std::string> run() {
        reduce_chunks();

        bool changed = true;
        while (changed && runs_ < budget_.max_runs) {
            changed = reduce_blocks();
            changed = reduce_lines() || changed;
        }
        return lines_;
    }

  private:
    bool attempt(const std::vector<std::string>& candidate) {
        if (runs_ >= budget_.max_runs) {
            return false;
        }

        ++runs_;
        if (!still_fails_(candidate)) {
            return false;
        }

        lines_ = candidate;
        return true;
    }

    [[nodiscard]] std::vector<std::string> without(std::size_t first, std::size_t last) const {
        const auto first_offset = static_cast<std::ptrdiff_t>(first);
        const auto last_offset = static_cast<std::ptrdiff_t>(last);
        std::vector<std::string> candidate(lines_.begin(), lines_.begin() + first_offset);
        candidate.insert(candidate.end(), lines_.begin() + last_offset + 1, lines_.end());
        return candidate;
    }

    void reduce_chunks() {
        std::size_t chunk = (lines_.size() - protected_) / 2;
        while (chunk >= 1 && runs_ < budget_.max_runs) {
            std::size_t start = protected_;
            while (start + chunk <= lines_.size() && runs_ < budget_.max_runs) {
                if (!attempt(without(start, start + chunk - 1))) {
                    start += chunk;
                }
            }
            chunk /= 2;
        }
    }

    bool reduce_blocks() {
        bool changed = false;
        std::size_t index = protected_;

        while (index < lines_.size() && runs_ < budget_.max_runs) {
            if (!ends_with_open_brace(lines_[index])) {
                ++index;
                continue;
            }

            const std::size_t end = block_end(lines_, index);
            if (attempt(without(index, end))) {
                changed = true;
                continue;
            }

            std::vector<std::string> unwrapped = lines_;
            unwrapped.erase(unwrapped.begin() + static_cast<std::ptrdiff_t>(end));
            unwrapped.erase(unwrapped.begin() + static_cast<std::ptrdiff_t>(index));
            if (attempt(unwrapped)) {
                changed = true;
                continue;
            }
            ++index;
        }
        return changed;
    }

    bool reduce_lines() {
        bool changed = false;
        std::size_t index = protected_;

        while (index < lines_.size() && runs_ < budget_.max_runs) {
            if (lines_[index].empty() || attempt(without(index, index)) == false) {
                ++index;
                continue;
            }
            changed = true;
        }
        return changed;
    }

    std::vector<std::string> lines_;
    std::size_t protected_;
    const StillFails& still_fails_;
    MinimizeBudget budget_;
    std::size_t runs_ = 0;
};

}

std::vector<std::string> minimize_lines(
    std::vector<std::string> lines,
    std::size_t protected_prefix,
    const StillFails& still_fails,
    const MinimizeBudget& budget
) {
    Reducer reducer(std::move(lines), protected_prefix, still_fails, budget);
    return reducer.run();
}

}
