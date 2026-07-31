#include "emit/generator.hpp"

namespace mosaic::cgen {

std::string Generator::drop_call(RType type, std::string_view pointer) {
    std::uint32_t id = IdTable::none;
    for (const auto& [known, glue] : drop_glues_) {
        if (known == type.value) {
            id = glue;
        }
    }

    if (id == IdTable::none) {
        id = static_cast<std::uint32_t>(drop_glues_.size());
        drop_glues_.emplace_back(type.value, id);
        write_drop_glue(type, "mo_drop" + std::to_string(id));
    }

    return "mo_drop" + std::to_string(id) + "(" + std::string(pointer) + ");";
}

void Generator::write_user_drop(RType type, Buffer& out) {
    const std::uint32_t body = drop_body(type);
    if (body == no_body) {
        return;
    }

    const mir::Body& callee = mir_.bodies[body];
    if (callee.arg_count != 1) {
        return;
    }

    call_subst_.clear();
    const sema::DefId adt{types_.node(type).a};
    const sema::AdtInfo* info = env_.typed.adts.find(adt);
    const std::span<const std::uint32_t> args = types_.words(type);
    for (std::uint32_t i = 0; info != nullptr && i < info->param_count && i < args.size(); ++i) {
        call_subst_.push_back(
            SubstEntry{.unit = info->unit, .index = info->param_base + i, .type = RType{args[i]}}
        );
    }

    const sema::TypeKind receiver = callee.types.kind(callee.locals[1].type);
    const bool by_pointer = receiver == sema::TypeKind::Ref || receiver == sema::TypeKind::RefMut;
    const std::uint32_t target = instance(body, call_subst_);

    out << "    " << instance_name(target) << '(' << (by_pointer ? "p" : "*p") << ");\n";
}

void Generator::write_drop_glue(RType type, const std::string& name) {
    const std::string head = "void " + name + "(" + std::string(ctypes_.name(type)) + "* p)";
    protos_ << head << ";\n";

    Buffer out;
    out << head << " {\n    (void)p;\n";
    write_user_drop(type, out);

    if (types_.kind(type) == sema::TypeKind::Array) {
        const RType element = types_.inner(type);
        if (drops_.needs_drop(element)) {
            out << "    for (uint64_t i = 0; i < UINT64_C(" << types_.array_length(type)
                << "); i++) {\n        " << drop_call(element, "&p->v[i]") << "\n    }\n";
        }
        out << "}\n\n";
        helpers_ << out.view();
        return;
    }

    const interp::Layout layout = layouts_.of(type);
    if (layout.ok() && !layout.is_union) {
        write_field_glue(layout, out);
    }
    out << "}\n\n";
    helpers_ << out.view();
}

void Generator::write_field_glue(const interp::Layout& layout, Buffer& out) {
    if (layout.is_enum) {
        out << "    switch (p->tag) {\n";
    }

    for (std::uint32_t variant = 0; variant < layout.variants; ++variant) {
        Buffer arm;
        const std::uint32_t count = layouts_.field_count(layout, variant);

        for (std::uint32_t i = 0; i < count; ++i) {
            const RType member = layouts_.field(layout, variant, i).type;
            if (!drops_.needs_drop(member)) {
                continue;
            }

            const std::string path = layout.is_enum
                ? "&p->u.v" + std::to_string(variant) + ".f" + std::to_string(i)
                : "&p->f" + std::to_string(i);
            arm << "        " << drop_call(member, path) << "\n";
        }

        if (layout.is_enum && !arm.view().empty()) {
            out << "    case " << variant << ":\n" << arm.view() << "        break;\n";
        } else if (!layout.is_enum) {
            out << arm.view();
        }
    }

    if (layout.is_enum) {
        out << "    default:\n        break;\n    }\n";
    }
}

void Generator::emit_drop(const mir::DropIfAvailable& drop) {
    const bool plain = drop.place.projections.empty();
    const mir::LocalId local = drop.place.local;

    if (plain && !is_flagged(local)) {
        return;
    }

    if (!drop.run_glue) {
        body_ << "    d" << local.value << " = 0;\n";
        return;
    }

    const Val value = place_val(drop.place, 0, true);
    if (!value.ok || !drops_.needs_drop(value.type)) {
        return;
    }

    const std::string call = drop_call(value.type, "&" + std::string(text(value)));
    if (!plain) {
        body_ << "    " << call << "\n";
        return;
    }

    body_ << "    if (d" << local.value << ") {\n        d" << local.value << " = 0;\n        "
          << call << "\n    }\n";
}

}
