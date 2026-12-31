#include <bit>
#include <cstdint>
#include <format>
#include <variant>

#include "def/def.hpp"
#include "dump/names.hpp"
#include "dump/printer.hpp"
#include "types/adt/adt.hpp"

namespace mosaic::mir {

namespace {

void escape(std::string& out, std::string_view text) {
    for (const char c : text) {
        switch (c) {
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        default:
            out += c;
        }
    }
}

}

Printer::Printer(const Body& body, const Env& env) :
    body_(body), env_(env), types_(body.types, env.package, env.interner, nullptr) {
}

std::string Printer::type_text(sema::TypeRef type) {
    return types_.show(type);
}

void Printer::def_name(std::string& out, sema::DefId def) {
    const sema::Def& data = env_.package.defs[def];
    if (data.kind == sema::DefKind::Method && data.parent.valid()) {
        sema::DefId owner = data.parent;
        if (env_.package.defs[owner].kind == sema::DefKind::Extend) {
            owner = env_.package.defs[owner].parent;
        }

        if (owner.valid()) {
            out += env_.interner.resolve(env_.package.defs[owner].name);
            out += '.';
        }
    }
    out += env_.interner.resolve(data.name);
}

void Printer::variant_name(std::string& out, sema::TypeRef type, std::uint32_t variant) {
    const sema::AdtInfo* info = body_.types.kind(type) == sema::TypeKind::Adt
        ? env_.typed.adts.find(body_.types.adt_def(type))
        : nullptr;
    const auto variants =
        info != nullptr ? env_.typed.adts.variants_of(*info) : std::span<const sema::VariantInfo>();

    out += type_text(type);
    out += "::";
    out += variant < variants.size() ? env_.interner.resolve(variants[variant].name)
                                     : std::string_view("?");
}

void Printer::place(std::string& out, const Place& place) {
    const auto projections = body_.projections_of(place);
    std::string text = std::format("_{}", place.local.value);

    for (const Projection& projection : projections) {
        switch (projection.kind) {
        case ProjectionKind::Field:
            text += std::format(".{}", projection.value);
            break;
        case ProjectionKind::Deref:
            text.insert(0, "(*");
            text += ')';
            break;
        case ProjectionKind::Index:
            text +=
                std::format("[_{}{}]", projection.value, projection.checked ? "" : " unchecked");
            break;
        case ProjectionKind::Downcast:
            text.insert(0, "(");
            text += " as ";
            text += std::to_string(projection.value);
            text += ')';
            break;
        }
    }
    out += text;
}

void Printer::constant(std::string& out, const Constant& constant) {
    const sema::TypeKind type_kind = body_.types.kind(constant.type);

    switch (constant.kind) {
    case ConstKind::Unit:
        out += "()";
        break;
    case ConstKind::Bool:
        out += constant.bits != 0 ? "true" : "false";
        break;
    case ConstKind::Int:
        if (sema::is_signed(type_kind)) {
            out += std::format("{}", static_cast<std::int64_t>(constant.bits));
        } else {
            out += std::format("{}", constant.bits);
        }
        out += '_';
        out += type_text(constant.type);
        break;
    case ConstKind::Float:
        out += std::format("{}", std::bit_cast<double>(constant.bits));
        out += '_';
        out += type_text(constant.type);
        break;
    case ConstKind::Char:
        out += std::format("char({})", constant.bits);
        break;
    case ConstKind::Str:
        out += '"';
        escape(out, body_.text_of(constant.text));
        out += '"';
        break;
    case ConstKind::Null:
        out += "null";
        break;
    case ConstKind::Item:
        def_name(out, constant.def);
        type_args(out, constant.type_args);
        break;
    }
}

void Printer::operand(std::string& out, const Operand& operand) {
    switch (operand.kind) {
    case OperandKind::Copy:
        out += "copy ";
        place(out, operand.place);
        break;
    case OperandKind::Move:
    case OperandKind::Destructure:
        out += "move ";
        place(out, operand.place);
        break;
    case OperandKind::Constant:
        out += "const ";
        constant(out, body_.constant(operand.constant));
        break;
    }
}

void Printer::operands(std::string& out, List<Operand> list) {
    bool first = true;
    for (const Operand& item : body_.operands_of(list)) {
        out += first ? "" : ", ";
        operand(out, item);
        first = false;
    }
}

void Printer::type_args(std::string& out, List<TypeArg> list) {
    if (list.empty()) {
        return;
    }

    out += "::<";
    bool first = true;
    for (const TypeArg& arg : body_.type_args[list]) {
        out += first ? "" : ", ";
        out += type_text(arg.param) + " = " + type_text(arg.type);
        first = false;
    }
    out += '>';
}

void Printer::aggregate(std::string& out, const Aggregate& value) {
    switch (value.kind) {
    case AggregateKind::Struct:
        out += type_text(value.type) + " {";
        break;
    case AggregateKind::Variant:
        variant_name(out, value.type, value.variant);
        out += " {";
        break;
    case AggregateKind::Array:
        out += "[";
        break;
    case AggregateKind::Closure:
        out += type_text(value.type) + " {";
        break;
    }

    if (value.kind == AggregateKind::Array) {
        operands(out, value.operands);
        out += ']';
        return;
    }

    out += ' ';
    operands(out, value.operands);
    out += value.operands.empty() ? "}" : " }";
}

void Printer::rvalue(std::string& out, const Rvalue& value) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Use>) {
                operand(out, data.operand);
            } else if constexpr (std::is_same_v<T, Binary>) {
                out += std::string(name_of(data.op)) + "(";
                operand(out, data.lhs);
                out += ", ";
                operand(out, data.rhs);
                out += ')';
            } else if constexpr (std::is_same_v<T, Unary>) {
                out += std::string(name_of(data.op)) + "(";
                operand(out, data.operand);
                out += ')';
            } else if constexpr (std::is_same_v<T, Cast>) {
                operand(out, data.operand);
                out +=
                    " as " + type_text(data.target) + " (" + std::string(name_of(data.kind)) + ")";
            } else if constexpr (std::is_same_v<T, Aggregate>) {
                aggregate(out, data);
            } else if constexpr (std::is_same_v<T, Borrow>) {
                out += data.kind == BorrowKind::Shared ? "&"
                    : data.kind == BorrowKind::Mut     ? "&mut "
                                                       : "&raw mut ";
                place(out, data.place);
            } else if constexpr (std::is_same_v<T, Discriminant>) {
                out += "discriminant(";
                place(out, data.place);
                out += ')';
            } else if constexpr (std::is_same_v<T, Len>) {
                out += "len(";
                place(out, data.place);
                out += ')';
            } else if constexpr (std::is_same_v<T, Subslice>) {
                out += data.is_mut ? "subslice_mut(" : "subslice(";
                place(out, data.place);
                out += ", ";
                operand(out, data.lower);
                out += ", ";
                operand(out, data.upper);
                out += ')';
            } else if constexpr (std::is_same_v<T, ViewParts>) {
                out += "view_parts(";
                operand(out, data.pointer);
                out += ", ";
                operand(out, data.length);
                out += ')';
            } else if constexpr (std::is_same_v<T, CStringRaw>) {
                out += data.op == CStringRawOp::FromRaw ? "c_string_from_raw(" : "c_string_as_raw(";
                operand(out, data.operand);
                out += ')';
            } else if constexpr (std::is_same_v<T, SizeOf>) {
                out += "size_of<" + type_text(data.type) + ">";
            } else if constexpr (std::is_same_v<T, AlignOf>) {
                out += "align_of<" + type_text(data.type) + ">";
            } else if constexpr (std::is_same_v<T, ArrayRepeat>) {
                out += "array_repeat(";
                operand(out, data.value);
                out += ')';
            } else if constexpr (std::is_same_v<T, Zero>) {
                out += "zero<" + type_text(data.type) + ">";
            } else if constexpr (std::is_same_v<T, ConstGeneric>) {
                out += "const_generic<" + type_text(data.type) + ">";
            } else if constexpr (std::is_same_v<T, EarlyPending>) {
                out += "early_pending";
            } else if constexpr (std::is_same_v<T, EarlySlot>) {
                out += "early_slot";
            } else if constexpr (std::is_same_v<T, EarlySet>) {
                out += "early_set";
            } else if constexpr (std::is_same_v<T, EarlyEnter>) {
                out += "early_enter(";
                operand(out, data.flag);
                out += ", ";
                operand(out, data.slot);
                out += ')';
            } else if constexpr (std::is_same_v<T, EarlyLeave>) {
                out += "early_leave";
            } else if constexpr (std::is_same_v<T, RawMemory>) {
                switch (data.op) {
                case RawMemoryOp::Read:
                    out += "ptr_read(";
                    break;
                case RawMemoryOp::Write:
                    out += "ptr_write(";
                    break;
                case RawMemoryOp::Copy:
                    out += "ptr_copy(";
                    break;
                }
                operand(out, data.pointer);
                if (data.op != RawMemoryOp::Read) {
                    out += ", ";
                    operand(out, data.value);
                }
                if (data.op == RawMemoryOp::Copy) {
                    out += ", ";
                    operand(out, data.count);
                }
                out += ')';
            } else if constexpr (std::is_same_v<T, SetTrapHandler>) {
                out += "trap_set_handler(";
                operand(out, data.handler);
                out += ')';
            } else if constexpr (std::is_same_v<T, Atomic>) {
                switch (data.op) {
                case AtomicOp::Load:
                    out += "atomic_load(";
                    break;
                case AtomicOp::Store:
                    out += "atomic_store(";
                    break;
                case AtomicOp::Swap:
                    out += "atomic_swap(";
                    break;
                case AtomicOp::CompareExchange:
                    out += "atomic_cas(";
                    break;
                case AtomicOp::FetchAdd:
                    out += "atomic_add(";
                    break;
                case AtomicOp::FetchSub:
                    out += "atomic_sub(";
                    break;
                case AtomicOp::FetchAnd:
                    out += "atomic_and(";
                    break;
                case AtomicOp::FetchOr:
                    out += "atomic_or(";
                    break;
                case AtomicOp::FetchXor:
                    out += "atomic_xor(";
                    break;
                }
                operand(out, data.pointer);
                if (data.op == AtomicOp::CompareExchange) {
                    out += ", ";
                    operand(out, data.expected);
                }
                if (data.op != AtomicOp::Load) {
                    out += ", ";
                    operand(out, data.value);
                }
                out += ')';
            } else if constexpr (std::is_same_v<T, Thread>) {
                if (data.op == ThreadOp::Spawn) {
                    out += "thread_spawn(";
                } else if (data.op == ThreadOp::Detach) {
                    out += "thread_detach(";
                } else {
                    out += "thread_join(";
                }
                operand(out, data.op == ThreadOp::Spawn ? data.entry : data.handle);
                out += ')';
            } else if constexpr (std::is_same_v<T, Channel>) {
                switch (data.op) {
                case ChannelOp::Create:
                    out += "channel_create(";
                    operand(out, data.buffer);
                    out += ", ";
                    operand(out, data.capacity);
                    out += ", ";
                    operand(out, data.allocator);
                    out += ", ";
                    operand(out, data.release);
                    break;
                case ChannelOp::Send:
                    out += "channel_send(";
                    operand(out, data.handle);
                    out += ", ";
                    operand(out, data.value);
                    break;
                case ChannelOp::Recv:
                    out += "channel_recv(";
                    operand(out, data.handle);
                    break;
                case ChannelOp::CloseSender:
                    out += "channel_close_sender(";
                    operand(out, data.handle);
                    break;
                case ChannelOp::CloseReceiver:
                    out += "channel_close_receiver(";
                    operand(out, data.handle);
                    break;
                case ChannelOp::CloneSender:
                    out += "channel_clone_sender(";
                    operand(out, data.handle);
                    break;
                }
                out += ')';
            } else {
                out += "unsupported";
            }
        },
        value
    );
}

}
