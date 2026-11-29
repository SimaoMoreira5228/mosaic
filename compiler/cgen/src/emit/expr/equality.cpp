#include "emit/generator.hpp"

namespace mosaic::cgen {

bool Generator::is_scalar_equal(sema::TypeKind kind) const {
    return sema::is_numeric(kind) || kind == sema::TypeKind::Bool || kind == sema::TypeKind::Char ||
        kind == sema::TypeKind::Ref || kind == sema::TypeKind::RefMut ||
        kind == sema::TypeKind::Raw || sema::is_fn_signature(kind);
}

std::string Generator::eq_call(RType type, std::string_view lhs, std::string_view rhs) {
    const sema::TypeKind kind = types_.kind(type);

    if (is_scalar_equal(kind)) {
        return "((" + std::string(lhs) + ") == (" + std::string(rhs) + "))";
    }

    if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never) {
        return "1";
    }

    if (kind == sema::TypeKind::String || kind == sema::TypeKind::StringView ||
        kind == sema::TypeKind::CStringView || kind == sema::TypeKind::ByteView) {
        return "mo_str_eq(" + std::string(lhs) + ", " + std::string(rhs) + ")";
    }

    std::uint32_t id = IdTable::none;
    for (std::size_t i = 0; i < equalities_.size(); ++i) {
        if (equalities_[i].first == type.value) {
            id = equalities_[i].second;
        }
    }

    if (id == IdTable::none) {
        id = static_cast<std::uint32_t>(equalities_.size());
        equalities_.emplace_back(type.value, id);
        write_equality(type, "mo_eq" + std::to_string(id));
    }

    return "mo_eq" + std::to_string(id) + "(" + std::string(lhs) + ", " + std::string(rhs) + ")";
}

void Generator::write_equality(RType type, const std::string& name) {
    const std::string type_name(ctypes_.name(type));
    const std::string head = "int " + name + "(" + type_name + " a, " + type_name + " b)";
    protos_ << head << ";\n";

    Buffer out;
    out << head << " {\n    (void)a;\n    (void)b;\n";

    const sema::TypeKind kind = types_.kind(type);

    if (kind == sema::TypeKind::Array || kind == sema::TypeKind::Slice ||
        kind == sema::TypeKind::SliceMut) {
        const RType element = types_.inner(type);
        const bool array = kind == sema::TypeKind::Array;

        out << "    uint64_t i;\n";
        if (!array) {
            out << "    if (a.len != b.len) {\n        return 0;\n    }\n";
        }
        out << "    for (i = 0; i < ";
        if (array) {
            out << "UINT64_C(" << types_.array_length(type) << ")";
        } else {
            out << "a.len";
        }
        out << "; i++) {\n        if (!"
            << eq_call(element, array ? "a.v[i]" : "a.ptr[i]", array ? "b.v[i]" : "b.ptr[i]")
            << ") {\n            return 0;\n        }\n    }\n    return 1;\n}\n\n";
        helpers_ << out.view();
        return;
    }

    const interp::Layout layout = layouts_.of(type);

    if (layout.is_union) {
        out << "    return memcmp(&a, &b, " << layout.size << ") == 0;\n}\n\n";
        helpers_ << out.view();
        return;
    }

    if (layout.is_enum) {
        out << "    if (a.tag != b.tag) {\n        return 0;\n    }\n    switch (a.tag) {\n";
    }

    for (std::uint32_t variant = 0; variant < layout.variants; ++variant) {
        const std::uint32_t count = layouts_.field_count(layout, variant);
        if (layout.is_enum && count != 0) {
            out << "    case " << variant << ":\n";
        }

        for (std::uint32_t i = 0; i < count; ++i) {
            const RType member = layouts_.field(layout, variant, i).type;
            const std::string path = layout.is_enum
                ? ".u.v" + std::to_string(variant) + ".f" + std::to_string(i)
                : ".f" + std::to_string(i);

            out << "        if (!" << eq_call(member, "a" + path, "b" + path)
                << ") {\n            return 0;\n        }\n";
        }

        if (layout.is_enum && count != 0) {
            out << "        break;\n";
        }
    }

    if (layout.is_enum) {
        out << "    default:\n        break;\n    }\n";
    }
    out << "    return 1;\n}\n\n";
    helpers_ << out.view();
}

}
