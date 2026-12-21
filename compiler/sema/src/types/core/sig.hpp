#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/ids.hpp"
#include "ast/item.hpp"
#include "ids.hpp"
#include "span.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

struct BitfieldAccess {
    std::uint32_t offset = 0;
    std::uint32_t width = 0;
    bool is_signed = false;
    std::string name;
};

struct FnSig {
    TypeRef type;
    TypeRef self_type;
    front::Receiver receiver = front::Receiver::None;
    bool is_static = false;
    bool is_unsafe = false;
    bool has_body = false;
    bool is_c_global = false;
    bool is_c_variadic = false;
    std::uint32_t unit = 0;
    front::List<front::GenericParam> generics;
    DefId owner;
    front::ItemId item;
    std::string export_name;
    std::string c_symbol;
    std::string_view deprecated;
    bool must_use = false;
    bool checkfree = false;
    bool is_extern_c = false;
    bool noinline = false;
    bool used = false;
    std::optional<BitfieldAccess> bitfield;
};

struct FromImpl {
    DefId target;
    TypeRef source;
    DefId method;
    std::uint32_t unit = 0;
    base::Span span;
};

class Signatures {
  public:
    void prepare(std::size_t def_count) {
        fn_index_.assign(def_count, none);
        values_.assign(def_count, TypeRef{});
    }

    void add_fn(DefId def, const FnSig& sig) {
        fn_index_[def.value] = static_cast<std::uint32_t>(fns_.size());
        fns_.push_back(sig);
    }

    [[nodiscard]] const FnSig* fn(DefId def) const {
        if (!def.valid() || def.value >= fn_index_.size() || fn_index_[def.value] == none) {
            return nullptr;
        }
        return &fns_[fn_index_[def.value]];
    }

    void set_value(DefId def, TypeRef type) {
        values_[def.value] = type;
    }

    [[nodiscard]] TypeRef value(DefId def) const {
        return def.valid() && def.value < values_.size() ? values_[def.value] : TypeRef{};
    }

    void add_conformance(DefId type, DefId interface) {
        conformances_.insert(key(type, interface));
    }

    [[nodiscard]] bool conforms(DefId type, DefId interface) const {
        return conformances_.contains(key(type, interface));
    }

    void add_conformance_args(DefId type, DefId interface, std::vector<TypeRef> args) {
        conformance_args_.emplace(key(type, interface), std::move(args));
    }

    [[nodiscard]] std::span<const TypeRef> conformance_args(DefId type, DefId interface) const {
        const auto found = conformance_args_.find(key(type, interface));
        if (found == conformance_args_.end()) {
            return {};
        }
        return found->second;
    }

    void add_from(const FromImpl& impl) {
        froms_.push_back(impl);
    }

    [[nodiscard]] std::span<const FromImpl> froms() const {
        return froms_;
    }

  private:
    static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

    static std::uint64_t key(DefId type, DefId interface) {
        return (static_cast<std::uint64_t>(type.value) << 32U) | interface.value;
    }

    std::vector<std::uint32_t> fn_index_;
    std::vector<FnSig> fns_;
    std::vector<TypeRef> values_;
    std::vector<FromImpl> froms_;
    std::unordered_set<std::uint64_t> conformances_;
    std::unordered_map<std::uint64_t, std::vector<TypeRef>> conformance_args_;
};

}
