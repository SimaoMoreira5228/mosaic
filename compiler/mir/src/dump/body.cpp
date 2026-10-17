#include <format>
#include <type_traits>
#include <variant>

#include "dump/dump.hpp"
#include "dump/names.hpp"
#include "dump/printer.hpp"

namespace mosaic::mir {

void Printer::callee_text(std::string& out, const Callee& callee) {
    if (callee.kind == CalleeKind::Indirect) {
        out += "(";
        operand(out, callee.value);
        out += ")";
        return;
    }

    def_name(out, callee.def);
    type_args(out, callee.type_args);
}

void Printer::statement(std::string& out, const Statement& statement) {
    out += "        ";

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Assign>) {
                place(out, data.dest);
                out += " = ";
                rvalue(out, data.value);
            } else if constexpr (std::is_same_v<T, ObligationEvent>) {
                const Obligation& obligation = body_.obligations[data.id.value];
                out += std::string(name_of(data.action)) + " " +
                    std::string(name_of(obligation.kind)) + " #" + std::to_string(data.id.value);
            } else if constexpr (std::is_same_v<T, RequireConsumed>) {
                out += data.overwrite ? "require_consumed_before_write(" : "require_consumed(";
                place(out, data.place);
                out += ')';
            } else if constexpr (std::is_same_v<T, MarkConsumed>) {
                out += "mark_consumed(";
                place(out, data.place);
                out += ')';
            } else if constexpr (std::is_same_v<T, StorageDead>) {
                out += "storage_dead(";
                place(out, data.place);
                out += ')';
            } else {
                out += data.run_glue ? "drop_if_available(" : "forget(";
                place(out, data.place);
                out += ')';
            }
        },
        statement.data
    );
    out += ";\n";
}

void Printer::terminator(std::string& out, const Terminator& terminator) {
    out += "        ";

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, Goto>) {
                out += std::format("goto -> bb{}", data.target.value);
            } else if constexpr (std::is_same_v<T, Branch>) {
                out += "branch ";
                operand(out, data.condition);
                out += std::format(
                    " -> [true: bb{}, false: bb{}]",
                    data.then_block.value,
                    data.else_block.value
                );
            } else if constexpr (std::is_same_v<T, Switch>) {
                out += "switch ";
                operand(out, data.discriminant);
                out += " -> [";
                for (const SwitchCase& arm : body_.cases[data.cases]) {
                    out += std::format("{}: bb{}, ", arm.value, arm.target.value);
                }
                out += std::format("otherwise: bb{}]", data.otherwise.value);
            } else if constexpr (std::is_same_v<T, Return>) {
                out += "return";
            } else if constexpr (std::is_same_v<T, Call>) {
                place(out, data.dest);
                out += " = call ";
                callee_text(out, data.callee);
                out += '(';
                operands(out, data.args);
                out += ')';
                out += data.target.valid() ? std::format(" -> bb{}", data.target.value)
                                           : std::string(" -> diverge");
            } else if constexpr (std::is_same_v<T, Checked>) {
                place(out, data.dest);
                out += " = checked " + std::string(name_of(data.op)) + "(";
                operand(out, data.lhs);
                out += ", ";
                operand(out, data.rhs);
                out += std::format(
                    ") -> [success: bb{}, trap: bb{}]",
                    data.target.value,
                    data.trap.value
                );
            } else if constexpr (std::is_same_v<T, Trap>) {
                out += "trap(" + std::string(name_of(data.kind)) + ")";
            } else if constexpr (std::is_same_v<T, Unreachable>) {
                out += "unreachable";
            } else {
                out += "unterminated";
            }
        },
        terminator.data
    );
    out += ";\n";
}

void Printer::block(std::string& out, BlockId id) {
    const BasicBlock& data = body_.block(id);

    out += std::format("    bb{}: {{\n", id.value);
    for (const Statement& item : body_.statements_of(data)) {
        statement(out, item);
    }
    terminator(out, data.terminator);
    out += "    }\n";
}

void Printer::header(std::string& out) {
    const std::string_view name = env_.interner.resolve(body_.name);

    if (body_.kind == BodyKind::Test) {
        out += "test \"" + std::string(name) + "\"";
    } else if (body_.kind == BodyKind::Const) {
        out += "const " + std::string(name);
    } else if (body_.kind == BodyKind::Closure) {
        out += std::format("closure#{} in {}", body_.closure, name);
    } else {
        out += "fn ";
        std::string qualified;
        def_name(qualified, body_.def);
        out += qualified;
    }

    out += '(';
    for (std::uint32_t i = 1; i <= body_.arg_count; ++i) {
        out += i > 1 ? ", " : "";
        out += std::format("_{}: {}", i, type_text(body_.locals[i].type));
    }
    out += ") -> " + type_text(body_.locals[0].type) + " {\n";
}

std::string Printer::body_text() {
    std::string out;
    header(out);

    for (std::uint32_t i = 1; i <= body_.arg_count; ++i) {
        if (body_.locals[i].has_name) {
            out += std::format(
                "    debug {} => _{};\n",
                env_.interner.resolve(body_.locals[i].name),
                i
            );
        }
    }

    for (std::size_t i = body_.arg_count + 1; i < body_.locals.size(); ++i) {
        const LocalDecl& local = body_.locals[i];
        out +=
            std::format("    let {}_{}: {};", local.is_mut ? "mut " : "", i, type_text(local.type));
        if (local.has_name) {
            out += std::format(" // {}", env_.interner.resolve(local.name));
        }
        out += '\n';
    }

    if (!body_.locals.empty()) {
        out += '\n';
    }

    for (std::uint32_t i = 0; i < body_.blocks.size(); ++i) {
        out += i > 0 ? "\n" : "";
        block(out, BlockId{i});
    }

    out += "}\n";
    return out;
}

std::string dump(const Body& body, const Env& env) {
    return Printer(body, env).body_text();
}

std::string dump(const Mir& mir, const Env& env) {
    std::string out;
    for (const Body& body : mir.bodies) {
        out += out.empty() ? "" : "\n";
        out += dump(body, env);
    }
    return out;
}

}
