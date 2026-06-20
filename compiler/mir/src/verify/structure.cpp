#include <format>
#include <variant>

#include "dump/dump.hpp"
#include "ir/successors.hpp"
#include "types/adt/adt.hpp"
#include "verify/verifier.hpp"

namespace mosaic::mir {

void Verifier::fail(std::string message) {
    errors_.push_back(
        VerifyError{.block = block_, .statement = statement_, .message = std::move(message)}
    );
}

bool Verifier::valid_block(BlockId id) const {
    return id.valid() && id.value < body_.blocks.size();
}

bool Verifier::valid_local(LocalId id) const {
    return id.valid() && id.value < body_.locals.size();
}

sema::TypeRef Verifier::place_type(const Place& place) const {
    if (!valid_local(place.local)) {
        return sema::TypeTable::primitive(sema::TypeKind::Error);
    }

    const auto projections = body_.projections_of(place);
    if (projections.empty()) {
        return body_.locals[place.local.value].type;
    }
    return projections.back().type;
}

sema::TypeRef Verifier::operand_type(const Operand& operand) const {
    if (operand.kind == OperandKind::Constant) {
        return body_.constant(operand.constant).type;
    }
    return place_type(operand.place);
}

bool Verifier::same(sema::TypeRef lhs, sema::TypeRef rhs) const {
    return lhs == rhs || kind(lhs) == sema::TypeKind::Error || kind(rhs) == sema::TypeKind::Error;
}

std::vector<VerifyError> Verifier::run() {
    check_locals();
    if (body_.blocks.empty()) {
        fail("body has no blocks");
        return std::move(errors_);
    }

    for (std::uint32_t i = 0; i < body_.blocks.size(); ++i) {
        check_block(BlockId{i});
    }

    if (errors_.empty()) {
        check_reachability();
        check_obligations();
    }
    return std::move(errors_);
}

void Verifier::check_locals() {
    if (body_.locals.empty() || body_.locals[0].kind != LocalKind::Return) {
        fail("local 0 must be the return place");
        return;
    }

    if (body_.arg_count + 1 > body_.locals.size()) {
        fail("argument count exceeds the local count");
        return;
    }

    for (std::uint32_t i = 1; i <= body_.arg_count; ++i) {
        if (body_.locals[i].kind != LocalKind::Arg) {
            fail(std::format("local {} must be an argument", i));
        }
    }
}

void Verifier::check_block(BlockId id) {
    block_ = id;
    statement_ = 0;
    const BasicBlock& block = body_.block(id);

    for (const Statement& statement : body_.statements_of(block)) {
        check_statement(statement);
        ++statement_;
    }

    if (std::holds_alternative<Unterminated>(block.terminator.data)) {
        fail("block is not terminated");
        return;
    }

    check_edges(id);
    check_terminator(block.terminator);
}

void Verifier::check_edges(BlockId id) {
    const Terminator& terminator = body_.block(id).terminator;

    const auto require = [&](BlockId target) {
        if (!valid_block(target)) {
            fail("terminator edge targets a missing block");
        }
    };

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Goto>) {
                require(data.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                require(data.then_block);
                require(data.else_block);
            } else if constexpr (std::is_same_v<T, Switch>) {
                for (const SwitchCase& arm : body_.cases[data.cases]) {
                    require(arm.target);
                }
                require(data.otherwise);
            } else if constexpr (std::is_same_v<T, Checked>) {
                require(data.target);
                require(data.trap);
            } else if constexpr (std::is_same_v<T, Call>) {
                if (data.target.valid()) {
                    require(data.target);
                }
            }
        },
        terminator.data
    );
}

void Verifier::check_reachability() {
    std::vector<bool> reached(body_.blocks.size(), false);
    std::vector<BlockId> work{Body::entry};
    reached[0] = true;

    while (!work.empty()) {
        const BlockId id = work.back();
        work.pop_back();

        for_each_successor(body_, body_.block(id).terminator, [&](BlockId target) {
            if (!reached[target.value]) {
                reached[target.value] = true;
                work.push_back(target);
            }
        });
    }

    for (std::uint32_t i = 0; i < reached.size(); ++i) {
        if (!reached[i]) {
            block_ = BlockId{i};
            fail("block is unreachable from the entry block");
        }
    }
}

void Verifier::check_place(const Place& place) {
    if (!valid_local(place.local)) {
        fail("place names a missing local");
        return;
    }

    sema::TypeRef current = body_.locals[place.local.value].type;
    std::optional<std::uint32_t> variant;

    for (const Projection& projection : body_.projections_of(place)) {
        const sema::TypeKind current_kind = kind(current);

        switch (projection.kind) {
        case ProjectionKind::Deref:
            if (!sema::is_reference(current_kind) && current_kind != sema::TypeKind::Raw) {
                fail("deref of a non-pointer type");
            } else if (!same(body_.types.inner(current), projection.type)) {
                fail("deref projection has the wrong type");
            }
            break;
        case ProjectionKind::Index:
            if (current_kind == sema::TypeKind::String ||
                current_kind == sema::TypeKind::StringView ||
                current_kind == sema::TypeKind::ByteView) {
                if (!same(projection.type, sema::TypeTable::primitive(sema::TypeKind::U8))) {
                    fail("index projection has the wrong type");
                }
            } else if (current_kind != sema::TypeKind::Array && !sema::is_slice(current_kind)) {
                fail("index of a non-sequence type");
            } else if (!same(body_.types.element(current), projection.type)) {
                fail("index projection has the wrong type");
            }
            if (!valid_local(LocalId{projection.value}) ||
                body_.locals[projection.value].type !=
                    sema::TypeTable::primitive(sema::TypeKind::Usize)) {
                fail("index projection needs a usize local");
            }
            break;
        case ProjectionKind::Downcast: {
            const sema::AdtInfo* info = current_kind == sema::TypeKind::Adt
                ? env_.typed.adts.find(body_.types.adt_def(current))
                : nullptr;
            if (info == nullptr || !info->is_enum || projection.value >= info->count) {
                fail("downcast to a missing variant");
            }
            variant = projection.value;
            break;
        }
        case ProjectionKind::Field: {
            if (current_kind == sema::TypeKind::Closure) {
                const sema::ClosureInfo& closure =
                    env_.typed.closures.info(body_.types.node(current).a);
                if (projection.value >= closure.capture_count) {
                    fail("closure field index is out of range");
                }
                break;
            }

            const sema::AdtInfo* info = current_kind == sema::TypeKind::Adt
                ? env_.typed.adts.find(body_.types.adt_def(current))
                : nullptr;
            if (info == nullptr) {
                fail("field of a non-aggregate type");
                break;
            }

            std::size_t count = 0;
            if (info->is_enum && variant) {
                count =
                    env_.typed.adts.payload(env_.typed.adts.variants_of(*info)[*variant]).size();
            } else if (!info->is_enum) {
                count = env_.typed.adts.fields(*info).size();
            }
            if (projection.value >= count) {
                fail("field index is out of range");
            }
            break;
        }
        }

        if (projection.kind != ProjectionKind::Downcast) {
            variant.reset();
        }
        current = projection.type;
    }
}

void Verifier::check_operand(const Operand& operand) {
    if (operand.kind == OperandKind::Constant) {
        if (!operand.constant.valid() || operand.constant.value >= body_.constants.size()) {
            fail("operand names a missing constant");
        }
        return;
    }
    check_place(operand.place);
}

std::vector<VerifyError> verify(const Body& body, const Env& env) {
    return Verifier(body, env).run();
}

std::vector<VerifyError> verify(const Mir& mir, const Env& env) {
    std::vector<VerifyError> all;
    for (const Body& body : mir.bodies) {
        for (VerifyError& error : verify(body, env)) {
            all.push_back(std::move(error));
        }
    }
    return all;
}

std::string render(const VerifyError& error, const Body& body, const Env& env) {
    std::string name;
    name = std::string(env.interner.resolve(body.name));
    return std::format(
        "{}: bb{} stmt {}: {}",
        name,
        error.block.value,
        error.statement,
        error.message
    );
}

}
