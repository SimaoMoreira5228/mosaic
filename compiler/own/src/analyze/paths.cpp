#include <algorithm>
#include <variant>

#include "analyze/analyzer.hpp"
#include "analyze/bits.hpp"
#include "analyze/walk.hpp"
#include "borrow_origin.hpp"
#include "def/def.hpp"

namespace mosaic::own {

namespace {

constexpr std::size_t max_type_depth = 8;

bool is_indirection(mir::ProjectionKind kind) {
    return kind == mir::ProjectionKind::Deref || kind == mir::ProjectionKind::Index;
}

}

std::uint32_t
Analyzer::find_child(std::uint32_t parent, mir::ProjectionKind kind, std::uint32_t value) const {
    for (std::uint32_t child = facts_.paths[parent].first_child; child != none;
         child = facts_.paths[child].next_sibling) {
        const PathNode& node = facts_.paths[child];
        if (node.kind == kind && node.value == value) {
            return child;
        }
    }
    return none;
}

Resolved Analyzer::resolve(const mir::Place& place) const {
    std::uint32_t current = facts_.root_of[place.local.value];

    for (const mir::Projection& projection : body_->projections_of(place)) {
        if (is_indirection(projection.kind)) {
            return Resolved{.path = current, .indirect = true};
        }

        const std::uint32_t child = find_child(current, projection.kind, projection.value);
        if (child == none) {
            return Resolved{.path = current, .indirect = false};
        }
        current = child;
    }
    return Resolved{.path = current, .indirect = false};
}

void Analyzer::build_paths() {
    const mir::Body& body = *body_;
    const auto locals = static_cast<std::uint32_t>(body.locals.size());

    raw_.clear();
    for (std::uint32_t i = 0; i < locals; ++i) {
        raw_.push_back(PathNode{.local = mir::LocalId{i}, .type = body.locals[i].type});
    }

    const auto intern = [&](const mir::Place& place) {
        std::uint32_t current = place.local.value;

        for (const mir::Projection& projection : body.projections_of(place)) {
            if (is_indirection(projection.kind)) {
                break;
            }

            std::uint32_t child = raw_[current].first_child;
            while (child != none &&
                   (raw_[child].kind != projection.kind || raw_[child].value != projection.value)) {
                child = raw_[child].next_sibling;
            }

            if (child == none) {
                child = static_cast<std::uint32_t>(raw_.size());
                raw_.push_back(
                    PathNode{
                        .local = place.local,
                        .parent = current,
                        .kind = projection.kind,
                        .value = projection.value,
                        .type = projection.type,
                        .next_sibling = raw_[current].first_child,
                    }
                );
                raw_[current].first_child = child;
            }
            current = child;
        }
    };

    for (const mir::BasicBlock& block : body.blocks) {
        for (const mir::Statement& statement : body.statements_of(block)) {
            if (const auto* assign = std::get_if<mir::Assign>(&statement.data)) {
                intern(assign->dest);
                each_rvalue_place(body, assign->value, intern);
            } else if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
                intern(drop->place);
            } else if (const auto* require = std::get_if<mir::RequireConsumed>(&statement.data)) {
                intern(require->place);
            } else if (const auto* mark = std::get_if<mir::MarkConsumed>(&statement.data)) {
                intern(mark->place);
            }
        }

        each_terminator_place(body, block.terminator, intern);
        if (const mir::Place* dest = terminator_dest(block.terminator)) {
            intern(*dest);
        }
    }

    order_.clear();
    remap_.assign(raw_.size(), none);
    worklist_.clear();
    for (std::uint32_t root = 0; root < locals; ++root) {
        worklist_.push_back(root);
        while (!worklist_.empty()) {
            const std::uint32_t node = worklist_.back();
            worklist_.pop_back();

            remap_[node] = static_cast<std::uint32_t>(order_.size());
            order_.push_back(node);
            for (std::uint32_t child = raw_[node].first_child; child != none;
                 child = raw_[child].next_sibling) {
                worklist_.push_back(child);
            }
        }
    }

    const auto remapped = [&](std::uint32_t id) {
        return id == none ? none : remap_[id];
    };

    facts_.paths.resize(raw_.size());
    for (std::uint32_t i = 0; i < order_.size(); ++i) {
        PathNode node = raw_[order_[i]];
        node.parent = remapped(node.parent);
        node.first_child = remapped(node.first_child);
        node.next_sibling = remapped(node.next_sibling);
        node.end = i + 1;

        const sema::TypeKind kind = body.types.kind(node.type);
        node.tracked = kind != sema::TypeKind::Void && kind != sema::TypeKind::Never;
        facts_.paths[i] = node;
    }

    for (std::size_t i = facts_.paths.size(); i > 0; --i) {
        const PathNode& node = facts_.paths[i - 1];
        if (node.parent != none) {
            PathNode& parent = facts_.paths[node.parent];
            parent.end = std::max(parent.end, node.end);
        }
    }

    facts_.root_of.resize(locals);
    for (std::uint32_t i = 0; i < locals; ++i) {
        facts_.root_of[i] = remap_[i];
    }

    record_illegal_moves();
}

bool Analyzer::holds_refs(sema::TypeRef type, std::size_t depth) const {
    if (depth >= max_type_depth) {
        return false;
    }

    const sema::TypeTable& types = body_->types;
    switch (types.kind(type)) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::StringView:
    case sema::TypeKind::CStringView:
    case sema::TypeKind::ByteView:
    case sema::TypeKind::Closure:
        return true;
    case sema::TypeKind::Distinct:
        return holds_refs(types.underlying(type), depth + 1);
    case sema::TypeKind::Array:
        return holds_refs(types.element(type), depth + 1);
    case sema::TypeKind::Adt:
        if (uses_parameters(type, depth)) {
            for (const sema::TypeRef arg : types.args(type)) {
                if (holds_refs(arg, depth + 1)) {
                    return true;
                }
            }
        }
        return declares_refs(type, depth);
    default:
        return false;
    }
}

bool Analyzer::uses_parameters(sema::TypeRef type, std::size_t depth) const {
    const sema::AdtInfo* info = env_.typed.adts.find(body_->types.adt_def(type));
    if (info == nullptr) {
        return true;
    }

    if (!info->is_enum) {
        return std::ranges::any_of(env_.typed.adts.fields(*info), [&](const sema::Payload& field) {
            return mentions_parameter(field.type, depth + 1);
        });
    }

    for (const sema::VariantInfo& variant : env_.typed.adts.variants_of(*info)) {
        for (const sema::Payload& payload : env_.typed.adts.payload(variant)) {
            if (mentions_parameter(payload.type, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

bool Analyzer::mentions_parameter(sema::TypeRef type, std::size_t depth) const {
    if (depth >= max_type_depth) {
        return true;
    }

    const sema::TypeTable& types = body_->types;
    switch (types.kind(type)) {
    case sema::TypeKind::Param:
    case sema::TypeKind::SelfParam:
    case sema::TypeKind::Fn:
    case sema::TypeKind::FnOnce:
    case sema::TypeKind::Closure:
    case sema::TypeKind::Infer:
        return true;
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::Array:
        return mentions_parameter(types.element(type), depth + 1);
    case sema::TypeKind::Distinct:
        return mentions_parameter(types.underlying(type), depth + 1);
    case sema::TypeKind::Adt:
        return std::ranges::any_of(types.args(type), [&](sema::TypeRef arg) {
            return mentions_parameter(arg, depth + 1);
        });
    default:
        return false;
    }
}

bool Analyzer::declares_refs(sema::TypeRef type, std::size_t depth) const {
    const sema::AdtInfo* info = env_.typed.adts.find(body_->types.adt_def(type));
    if (info == nullptr) {
        return false;
    }

    if (!info->is_enum) {
        for (const sema::Payload& field : env_.typed.adts.fields(*info)) {
            if (holds_refs(field.type, depth + 1)) {
                return true;
            }
        }
        return false;
    }

    for (const sema::VariantInfo& variant : env_.typed.adts.variants_of(*info)) {
        for (const sema::Payload& payload : env_.typed.adts.payload(variant)) {
            if (holds_refs(payload.type, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

bool Analyzer::has_drop(sema::TypeRef type) const {
    if (!drop_symbol_ || body_->types.kind(type) != sema::TypeKind::Adt) {
        return false;
    }

    const sema::Package& package = env_.package;
    const sema::DefId member = package.members.find(body_->types.adt_def(type), *drop_symbol_);
    return member.valid() && package.defs[member].kind == sema::DefKind::Method;
}

void Analyzer::build_holders() {
    const auto locals = static_cast<std::uint32_t>(body_->locals.size());

    facts_.holder_of.assign(locals, none);
    facts_.holders.clear();
    for (std::uint32_t i = 0; i < locals; ++i) {
        if (holds_refs(body_->locals[i].type, 0)) {
            facts_.holder_of[i] = static_cast<std::uint32_t>(facts_.holders.size());
            facts_.holders.push_back(mir::LocalId{i});
        }
    }
    holder_words_ = static_cast<std::uint32_t>((facts_.holders.size() + 63) / 64);
}

void Analyzer::build_loans() {
    const mir::Body& body = *body_;

    loans_.clear();
    facts_.loan_of_statement.assign(body.statements.size(), none);
    facts_.loan_statement.clear();

    for (std::uint32_t b = 0; b < body.blocks.size(); ++b) {
        const mir::BasicBlock& block = body.blocks[b];
        const std::span<const mir::Statement> statements = body.statements_of(block);

        for (std::uint32_t i = 0; i < statements.size(); ++i) {
            const auto* assign = std::get_if<mir::Assign>(&statements[i].data);
            if (assign == nullptr) {
                continue;
            }

            Loan loan;
            if (const auto* borrow = std::get_if<mir::Borrow>(&assign->value)) {
                if (borrow->kind == mir::BorrowKind::Raw) {
                    continue;
                }
                loan.exclusive = borrow->kind == mir::BorrowKind::Mut;
                loan.place = borrow->place;
            } else if (const auto* slice = std::get_if<mir::Subslice>(&assign->value)) {
                if (views_pointee(slice->place)) {
                    continue;
                }
                loan.exclusive = slice->is_mut;
                loan.place = slice->place;
            } else {
                continue;
            }

            loan.statement = block.statements.start + i;
            loan.block = b;
            facts_.loan_of_statement[loan.statement] = static_cast<std::uint32_t>(loans_.size());
            facts_.loan_statement.push_back(loan.statement);
            loans_.push_back(loan);
        }
    }
    const std::uint32_t param_loans = param_loan_count(body);
    bool tracks_params = false;
    for (std::uint32_t arg = 1; arg <= param_loans; ++arg) {
        tracks_params = tracks_params || facts_.holder_of[arg] != none;
    }
    const std::size_t bits =
        loans_.size() + (tracks_params ? static_cast<std::size_t>(param_loans) : 0);
    facts_.loan_words = static_cast<std::uint32_t>((bits + 63) / 64);
}

void Analyzer::build_captures() {
    const mir::Body& body = *body_;
    const std::size_t locals = body.locals.size();

    captured_by_.assign(locals, none);
    weak_.assign(locals, 0);
    reserved_.assign(locals, 0);
    mentions_.assign(locals, 0);
    call_moves_.assign(locals, 0);

    for (std::uint32_t i = 0; i < body.obligations.size(); ++i) {
        const mir::Obligation& obligation = body.obligations[i];
        if (obligation.kind == mir::ObligationKind::Drop || !obligation.has_call) {
            continue;
        }

        for (const mir::Operand& operand : body.operands_of(obligation.args)) {
            each_operand_place(operand, [&](const mir::Place& place) {
                if (is_holder(place.local)) {
                    captured_by_[place.local.value] = i;
                    weak_[place.local.value] = 1;
                }
            });
        }
    }

    const auto mention = [&](const mir::Place& place) {
        ++mentions_[place.local.value];
        for (const mir::Projection& projection : body.projections_of(place)) {
            if (projection.kind == mir::ProjectionKind::Index) {
                ++mentions_[projection.value];
            }
        }
    };

    for (const mir::BasicBlock& block : body.blocks) {
        for (const mir::Statement& statement : body.statements_of(block)) {
            if (const auto* assign = std::get_if<mir::Assign>(&statement.data)) {
                mention(assign->dest);
                each_rvalue_place(body, assign->value, mention);
            }
        }

        each_terminator_place(body, block.terminator, mention);
        if (const mir::Place* dest = terminator_dest(block.terminator)) {
            mention(*dest);
        }

        if (const auto* call = std::get_if<mir::Call>(&block.terminator.data)) {
            for (const mir::Operand& operand : body.operands_of(call->args)) {
                if (mir::is_move_operand(operand.kind) && operand.place.projections.empty()) {
                    ++call_moves_[operand.place.local.value];
                }
            }
        }
    }

    for (const mir::BasicBlock& block : body.blocks) {
        for (const mir::Statement& statement : body.statements_of(block)) {
            const auto* assign = std::get_if<mir::Assign>(&statement.data);
            const auto* borrow =
                assign == nullptr ? nullptr : std::get_if<mir::Borrow>(&assign->value);
            if (borrow == nullptr || borrow->kind != mir::BorrowKind::Mut ||
                !assign->dest.projections.empty()) {
                continue;
            }

            const std::uint32_t local = assign->dest.local.value;
            const mir::LocalDecl& decl = body.locals[local];
            if (!decl.has_name && decl.kind == mir::LocalKind::Temp && mentions_[local] == 2 &&
                call_moves_[local] == 1) {
                reserved_[local] = 1;
                weak_[local] = 1;
            }
        }
    }
}

}
