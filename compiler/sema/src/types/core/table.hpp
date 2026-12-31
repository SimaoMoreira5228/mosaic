#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "ids.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

class TypeTable {
  public:
    TypeTable();

    [[nodiscard]] static TypeTable overlay(const TypeTable& base);

    [[nodiscard]] static constexpr TypeRef primitive(TypeKind kind) {
        return TypeRef{static_cast<std::uint32_t>(kind)};
    }

    [[nodiscard]] TypeRef ref(TypeRef inner, bool is_mut);
    [[nodiscard]] TypeRef raw(TypeRef inner);
    [[nodiscard]] TypeRef slice(TypeRef inner, bool is_mut);
    [[nodiscard]] TypeRef array(TypeRef element, std::uint64_t length);
    [[nodiscard]] TypeRef array_with_length(TypeRef element, TypeRef length);
    [[nodiscard]] TypeRef constant(std::uint64_t bits);
    [[nodiscard]] TypeRef const_param(std::uint32_t unit, std::uint32_t index);
    [[nodiscard]] TypeRef adt(DefId def, std::span<const TypeRef> args);
    [[nodiscard]] TypeRef fn(std::span<const TypeRef> params, TypeRef ret);
    [[nodiscard]] TypeRef fn_once(std::span<const TypeRef> params, TypeRef ret);
    [[nodiscard]] TypeRef closure(std::uint32_t id);
    [[nodiscard]] TypeRef distinct(DefId def, TypeRef underlying);
    [[nodiscard]] TypeRef param(std::uint32_t unit, std::uint32_t index);
    [[nodiscard]] TypeRef self_param(DefId owner);
    [[nodiscard]] TypeRef infer(std::uint32_t var);

    [[nodiscard]] const TypeNode& node(TypeRef type) const {
        const std::uint32_t index = type.value;
        if (base_ != nullptr && index < base_size_) {
            return base_->nodes_[index];
        }
        return nodes_[index - base_size_];
    }

    [[nodiscard]] TypeKind kind(TypeRef type) const {
        return node(type).kind;
    }

    [[nodiscard]] std::span<const TypeRef> args_of(const TypeNode& node) const {
        if (base_ != nullptr && node.b < base_args_size_) {
            return std::span<const TypeRef>(base_->args_).subspan(node.b, node.c);
        }
        return std::span<const TypeRef>(args_).subspan(node.b - base_args_size_, node.c);
    }

    [[nodiscard]] TypeRef underlying(TypeRef type) const {
        constexpr std::size_t max_chain = 64;

        for (std::size_t i = 0; i < max_chain && kind(type) == TypeKind::Distinct; ++i) {
            type = TypeRef{node(type).b};
        }
        return type;
    }

    [[nodiscard]] TypeRef inner(TypeRef type) const {
        return TypeRef{node(type).a};
    }

    [[nodiscard]] TypeRef element(TypeRef type) const {
        return TypeRef{node(type).a};
    }

    [[nodiscard]] TypeRef ret(TypeRef type) const {
        return TypeRef{node(type).a};
    }

    [[nodiscard]] DefId adt_def(TypeRef type) const {
        return DefId{node(type).a};
    }

    [[nodiscard]] TypeRef array_length_type(TypeRef type) const {
        return args_of(node(type))[0];
    }

    [[nodiscard]] bool array_length_concrete(TypeRef type) const {
        return kind(array_length_type(type)) == TypeKind::Const;
    }

    [[nodiscard]] std::uint64_t const_bits(TypeRef type) const {
        const TypeNode& data = node(type);
        return static_cast<std::uint64_t>(data.a) | (static_cast<std::uint64_t>(data.b) << 32U);
    }

    [[nodiscard]] std::uint64_t array_length(TypeRef type) const {
        const TypeRef length = array_length_type(type);
        return kind(length) == TypeKind::Const ? const_bits(length) : 0;
    }

    [[nodiscard]] std::span<const TypeRef> args(TypeRef type) const {
        return args_of(node(type));
    }

    [[nodiscard]] std::size_t size() const {
        return base_size_ + nodes_.size();
    }

    [[nodiscard]] std::size_t base_size() const {
        return base_size_;
    }

    [[nodiscard]] bool is_local(TypeRef type) const {
        return type.value >= base_size_;
    }

    void reserve(std::size_t capacity);

  private:
    explicit TypeTable(const TypeTable* base);

    [[nodiscard]] TypeRef intern(
        TypeKind kind,
        std::uint32_t a,
        std::uint32_t b,
        std::uint32_t c,
        std::span<const TypeRef> args
    );

    [[nodiscard]] TypeRef find(
        std::uint64_t hash,
        TypeKind kind,
        std::uint32_t a,
        std::uint32_t b,
        std::uint32_t c,
        std::span<const TypeRef> args
    ) const;

    void insert(TypeRef type, std::uint64_t hash);
    void grow();

    const TypeTable* base_ = nullptr;
    std::uint32_t base_size_ = 0;
    std::uint32_t base_args_size_ = 0;
    std::vector<TypeNode> nodes_;
    std::vector<TypeRef> args_;
    std::vector<std::uint32_t> slots_;
    std::size_t occupied_ = 0;
};

[[nodiscard]] TypeRef
import_type(TypeTable& global, const TypeTable& local, TypeRef type, std::vector<TypeRef>& memo);

}
