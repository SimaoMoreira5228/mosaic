#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/ids.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "ir/mir_ids.hpp"
#include "ir/operand.hpp"
#include "ir/place.hpp"
#include "ir/pool.hpp"
#include "ir/stmt.hpp"
#include "ir/terminator.hpp"
#include "types/core/table.hpp"
#include "types/core/type.hpp"

namespace mosaic::mir {

enum class BodyKind : std::uint8_t {
    Function,
    Test,
    Const,
    Closure,
};

enum class LocalKind : std::uint8_t {
    Return,
    Arg,
    Var,
    Temp,
};

struct LocalDecl {
    sema::TypeRef type;
    LocalKind kind = LocalKind::Temp;
    base::Symbol name = {};
    bool is_mut = false;
    bool has_name = false;
    bool manual = false;
};

struct BasicBlock {
    List<Statement> statements;
    Terminator terminator;
};

struct Body {
    explicit Body(sema::TypeTable table) : types(std::move(table)) {
    }

    BodyKind kind = BodyKind::Function;
    sema::DefId def;
    front::ItemId item;
    std::uint32_t unit = 0;
    base::Symbol name;
    std::uint32_t arg_count = 0;
    std::uint32_t closure = 0;
    bool has_errors = false;

    sema::TypeTable types;
    std::vector<LocalDecl> locals;
    std::vector<BasicBlock> blocks;
    std::vector<Obligation> obligations;
    std::vector<Constant> constants;
    Pool<Statement> statements;
    Pool<Operand> operands;
    Pool<Projection> projections;
    Pool<SwitchCase> cases;
    Pool<TypeArg> type_args;
    std::string strings;

    static constexpr LocalId return_local{0};
    static constexpr BlockId entry{0};

    [[nodiscard]] std::span<const Statement> statements_of(const BasicBlock& block) const {
        return statements[block.statements];
    }

    [[nodiscard]] std::span<const Projection> projections_of(const Place& place) const {
        return projections[place.projections];
    }

    [[nodiscard]] std::span<const Operand> operands_of(List<Operand> list) const {
        return operands[list];
    }

    [[nodiscard]] const LocalDecl& local(LocalId id) const {
        return locals[id.value];
    }

    [[nodiscard]] const BasicBlock& block(BlockId id) const {
        return blocks[id.value];
    }

    [[nodiscard]] const Constant& constant(ConstId id) const {
        return constants[id.value];
    }

    [[nodiscard]] std::string_view text_of(front::ByteRange range) const {
        return std::string_view(strings).substr(range.start, range.count);
    }
};

struct Mir {
    std::vector<Body> bodies;
};

}
