#pragma once

#include <gtest/gtest.h>

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "check/check.hpp"
#include "resolve_fixture.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

class Checked : public Workspace {
  public:
    explicit Checked(std::string text) : Workspace(std::move(text)) {
        run();
    }

    explicit Checked(std::vector<Source> files) : Workspace(std::move(files)) {
        run();
    }

    [[nodiscard]] std::vector<std::string> warnings() const {
        std::vector<std::string> result;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            if (diagnostic.severity == base::Severity::Warning) {
                result.emplace_back(diagnostic.code);
            }
        }
        return result;
    }

    [[nodiscard]] std::string show(TypeRef type) const {
        return type_name(typed, resolved.package, interner, type);
    }

    [[nodiscard]] std::string
    name_type(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        return show(typed.units[unit_index].of(name_expr(name, nth, unit_index)));
    }

    [[nodiscard]] std::string
    binding_type(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        return show(typed.units[unit_index].of(binding(name, nth, unit_index)));
    }

    [[nodiscard]] std::string
    member_type(std::string_view name, std::size_t nth = 0, std::size_t unit_index = 0) const {
        return show(typed.units[unit_index].of(member_expr(name, nth, unit_index)));
    }

    Typed typed;

  private:
    void run() {
        if (!clean()) {
            return;
        }

        typed = check_package(resolved, interner, diagnostics);
    }
};

inline void expect_ok(const Checked& checked) {
    EXPECT_EQ(checked.parse_errors, 0U);

    for (const std::string& message : checked.messages()) {
        ADD_FAILURE() << message;
    }
}

inline void expect_ok(std::string text) {
    expect_ok(Checked(std::move(text)));
}

inline void expect_errors(std::string text, std::initializer_list<std::string_view> codes) {
    const Checked checked(std::move(text));

    EXPECT_EQ(checked.parse_errors, 0U);
    EXPECT_EQ(checked.codes(), errors(codes));
}

}
