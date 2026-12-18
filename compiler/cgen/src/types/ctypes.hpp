#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "emit.hpp"
#include "ir/env.hpp"
#include "text/buffer.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::cgen {

using interp::RType;

class CTypes {
  public:
    CTypes(
        interp::TypeStore& store,
        interp::Layouts& layouts,
        const mir::Env& env,
        CProfile profile = CProfile::Portable
    ) : store_(store), layouts_(layouts), env_(env), profile_(profile) {
    }

    [[nodiscard]] std::string_view name(RType type);

    [[nodiscard]] std::string_view tag_name(sema::TypeKind kind) const {
        return scalar_name(kind);
    }

    [[nodiscard]] std::string record_attribute(RType type);
    [[nodiscard]] std::string align_prefix(RType type);

    void define_all();

    [[nodiscard]] const Buffer& forwards() const {
        return forwards_;
    }

    [[nodiscard]] const Buffer& definitions() const {
        return definitions_;
    }

    [[nodiscard]] bool failed() const {
        return failed_ || !profile_error_.empty();
    }

    [[nodiscard]] const std::string& profile_error() const {
        return profile_error_;
    }

  private:
    enum class State : std::uint8_t {
        Unnamed,
        Named,
        Defining,
        Defined,
    };

    struct Entry {
        std::uint32_t offset = 0;
        std::uint32_t length = 0;
        State state = State::Unnamed;
    };

    [[nodiscard]] std::string_view view(RType type) const;
    void assign(RType type, std::string_view text, State state);
    [[nodiscard]] std::string_view scalar_name(sema::TypeKind kind) const;
    [[nodiscard]] std::string_view name_struct(RType type, sema::TypeKind kind);
    [[nodiscard]] std::string_view name_pointer(RType type);
    [[nodiscard]] std::string_view name_slice(RType type);

    void define(RType type);
    void define_slice(RType type);
    void define_array(RType type);
    void define_record(RType type);

    interp::TypeStore& store_;
    interp::Layouts& layouts_;
    const mir::Env& env_;
    CProfile profile_ = CProfile::Portable;
    std::vector<Entry> entries_;
    std::vector<RType> pending_;
    std::string pool_;
    std::uint32_t structs_ = 0;
    bool failed_ = false;
    std::string profile_error_;
    Buffer forwards_;
    Buffer definitions_;
};

}
