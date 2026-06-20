#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "interner.hpp"
#include "resolve/resolution.hpp"

namespace mosaic::sema {

class Scope {
  public:
    void clear() {
        entries_.clear();
        marks_.clear();
        locals_.clear();
    }

    void push() {
        marks_.push_back(entries_.size());
    }

    void pop() {
        entries_.resize(marks_.back());
        marks_.pop_back();
    }

    std::uint32_t bind(const LocalDef& local) {
        const auto id = static_cast<std::uint32_t>(locals_.size());
        locals_.push_back(local);
        entries_.push_back(Entry{.name = local.name, .local = id});
        return id;
    }

    [[nodiscard]] std::uint32_t lookup(base::Symbol name) const {
        return find_from(name, 0);
    }

    [[nodiscard]] std::uint32_t lookup_current(base::Symbol name) const {
        return find_from(name, marks_.empty() ? 0 : marks_.back());
    }

    [[nodiscard]] std::uint32_t lookup_since(base::Symbol name, std::size_t start) const {
        return find_from(name, start);
    }

    [[nodiscard]] std::size_t entry_count() const {
        return entries_.size();
    }

    [[nodiscard]] const LocalDef& local(std::uint32_t id) const {
        return locals_[id];
    }

    [[nodiscard]] const std::vector<LocalDef>& locals() const {
        return locals_;
    }

    void names(std::vector<base::Symbol>& out) const {
        for (const Entry& entry : entries_) {
            out.push_back(entry.name);
        }
    }

  private:
    struct Entry {
        base::Symbol name;
        std::uint32_t local = 0;
    };

    [[nodiscard]] std::uint32_t find_from(base::Symbol name, std::size_t start) const {
        for (std::size_t i = entries_.size(); i > start; --i) {
            if (entries_[i - 1].name == name) {
                return entries_[i - 1].local;
            }
        }
        return Resolution::none;
    }

    std::vector<Entry> entries_;
    std::vector<std::size_t> marks_;
    std::vector<LocalDef> locals_;
};

}
