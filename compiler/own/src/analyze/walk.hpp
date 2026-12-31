#pragma once

#include <type_traits>
#include <variant>

#include "ir/body.hpp"

namespace mosaic::own {

template <typename Visit> void each_operand_place(const mir::Operand& operand, Visit&& visit) {
    if (operand.kind != mir::OperandKind::Constant) {
        visit(operand.place);
    }
}

template <typename Visit>
void each_rvalue_operand(const mir::Body& body, const mir::Rvalue& value, Visit&& visit) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (
                std::is_same_v<T, mir::Use> || std::is_same_v<T, mir::Unary> ||
                std::is_same_v<T, mir::Cast> || std::is_same_v<T, mir::CStringRaw>
            ) {
                visit(data.operand);
            } else if constexpr (std::is_same_v<T, mir::Binary>) {
                visit(data.lhs);
                visit(data.rhs);
            } else if constexpr (std::is_same_v<T, mir::Aggregate>) {
                for (const mir::Operand& operand : body.operands_of(data.operands)) {
                    visit(operand);
                }
            } else if constexpr (std::is_same_v<T, mir::ArrayRepeat>) {
                visit(data.value);
            } else if constexpr (std::is_same_v<T, mir::Subslice>) {
                visit(data.lower);
                visit(data.upper);
            } else if constexpr (std::is_same_v<T, mir::ViewParts>) {
                visit(data.pointer);
                visit(data.length);
            } else if constexpr (std::is_same_v<T, mir::SetTrapHandler>) {
                visit(data.handler);
            } else if constexpr (std::is_same_v<T, mir::RawMemory>) {
                visit(data.pointer);
                if (data.op != mir::RawMemoryOp::Read) {
                    visit(data.value);
                }
                if (data.op == mir::RawMemoryOp::Copy) {
                    visit(data.count);
                }
            } else if constexpr (std::is_same_v<T, mir::Atomic>) {
                visit(data.pointer);
                if (data.op == mir::AtomicOp::CompareExchange) {
                    visit(data.expected);
                }
                if (data.op != mir::AtomicOp::Load) {
                    visit(data.value);
                }
            } else if constexpr (std::is_same_v<T, mir::Thread>) {
                if (data.op == mir::ThreadOp::Spawn) {
                    visit(data.entry);
                } else {
                    visit(data.handle);
                }
            } else if constexpr (std::is_same_v<T, mir::Channel>) {
                switch (data.op) {
                case mir::ChannelOp::Create:
                    visit(data.buffer);
                    visit(data.capacity);
                    visit(data.allocator);
                    visit(data.release);
                    break;
                case mir::ChannelOp::Send:
                    visit(data.handle);
                    visit(data.value);
                    break;
                case mir::ChannelOp::Recv:
                case mir::ChannelOp::CloseSender:
                case mir::ChannelOp::CloseReceiver:
                case mir::ChannelOp::CloneSender:
                    visit(data.handle);
                    break;
                }
            }
        },
        value
    );
}

template <typename Visit>
void each_terminator_operand(
    const mir::Body& body,
    const mir::Terminator& terminator,
    Visit&& visit
) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, mir::Branch>) {
                visit(data.condition);
            } else if constexpr (std::is_same_v<T, mir::Switch>) {
                visit(data.discriminant);
            } else if constexpr (std::is_same_v<T, mir::Call>) {
                if (data.callee.kind == mir::CalleeKind::Indirect) {
                    visit(data.callee.value);
                }
                for (const mir::Operand& operand : body.operands_of(data.args)) {
                    visit(operand);
                }
            } else if constexpr (std::is_same_v<T, mir::Checked>) {
                visit(data.lhs);
                visit(data.rhs);
            }
        },
        terminator.data
    );
}

template <typename Visit>
void each_rvalue_place(const mir::Body& body, const mir::Rvalue& value, Visit&& visit) {
    each_rvalue_operand(body, value, [&](const mir::Operand& operand) {
        each_operand_place(operand, visit);
    });

    if (const auto* borrow = std::get_if<mir::Borrow>(&value)) {
        visit(borrow->place);
    } else if (const auto* discriminant = std::get_if<mir::Discriminant>(&value)) {
        visit(discriminant->place);
    } else if (const auto* len = std::get_if<mir::Len>(&value)) {
        visit(len->place);
    } else if (const auto* slice = std::get_if<mir::Subslice>(&value)) {
        visit(slice->place);
    }
}

template <typename Visit>
void each_terminator_place(
    const mir::Body& body,
    const mir::Terminator& terminator,
    Visit&& visit
) {
    each_terminator_operand(body, terminator, [&](const mir::Operand& operand) {
        each_operand_place(operand, visit);
    });
}

[[nodiscard]] inline const mir::Place* terminator_dest(const mir::Terminator& terminator) {
    if (const auto* call = std::get_if<mir::Call>(&terminator.data)) {
        return &call->dest;
    }
    if (const auto* checked = std::get_if<mir::Checked>(&terminator.data)) {
        return &checked->dest;
    }
    return nullptr;
}

}
