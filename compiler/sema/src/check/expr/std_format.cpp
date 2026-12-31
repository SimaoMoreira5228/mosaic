#include <array>
#include <format>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "check/body/checker.hpp"
#include "types/core/bounds.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

DefId BodyChecker::find_std_def(std::string_view module_path, std::string_view name) const {
    for (std::uint32_t index = 0; index < package_.defs.size(); ++index) {
        const DefId def{index};
        const Def& data = package_.defs[def];
        if (data.unit >= package_.unit_modules.size()) {
            continue;
        }
        const ModuleId module = package_.unit_modules[data.unit];
        if (module.value >= package_.modules.size()) {
            continue;
        }
        if (text(package_.modules[module].path) != module_path || text(data.name) != name) {
            continue;
        }
        return def;
    }
    return {};
}

namespace {

struct FormatScan {
    bool ok = true;
    std::size_t placeholders = 0;
    std::string message;
};

FormatScan scan_format(std::string_view text) {
    FormatScan result;
    const std::size_t size = text.size();
    std::size_t index = 0;

    while (index < size) {
        const char byte = text[index];
        if (byte == '{') {
            if (index + 1 < size && text[index + 1] == '{') {
                index += 2;
                continue;
            }
            if (index + 1 < size && text[index + 1] == '}') {
                result.placeholders += 1;
                index += 2;
                continue;
            }
            result.ok = false;
            result.message =
                "format string placeholders must be `{}`; use `{{` and `}}` for braces";
            return result;
        }
        if (byte == '}') {
            if (index + 1 < size && text[index + 1] == '}') {
                index += 2;
                continue;
            }
            result.ok = false;
            result.message = "unmatched `}` in format string";
            return result;
        }
        index += 1;
    }
    return result;
}

}

TypeRef BodyChecker::check_format_intrinsic(
    std::string_view name,
    base::Span span,
    std::span<const front::ExprId> args
) {
    if (args.size() < 2) {
        check_args_only(args);
        error(
            type_error::arity,
            span,
            std::format("`{}` expects a destination, a format string and values", name)
        );
        return primitive(TypeKind::Error);
    }

    std::vector<TypeRef> types;
    types.reserve(args.size());
    for (const front::ExprId arg : args) {
        types.push_back(check_expr(arg));
    }

    const auto fail = [&](std::string_view message) {
        error(type_error::format_string, span, std::string(message));
        return primitive(TypeKind::Error);
    };

    const front::ExprId template_id = args[1];
    const auto* literal = std::get_if<front::LiteralExpr>(&ast().exprs[template_id].data);
    if (literal == nullptr || literal->literal.kind != front::LiteralKind::String) {
        return fail("a format string must be a string literal");
    }

    const std::string_view text = ast().strings[literal->literal.bytes()];
    const FormatScan scan = scan_format(text);
    if (!scan.ok) {
        return fail(scan.message);
    }

    const std::size_t values = args.size() - 2;
    if (values != scan.placeholders) {
        error(
            type_error::format_string,
            span_of(template_id),
            std::format(
                "format string has {} placeholder(s), but {} value(s) were given",
                scan.placeholders,
                values
            )
        );
        return primitive(TypeKind::Error);
    }

    const DefId display = find_std_def("std.fmt", "Display");
    const DefId format_error = find_std_def("std.fmt", "FormatError");
    if (!display.valid() || !format_error.valid()) {
        return fail(std::format("`{}` requires `import std.fmt;`", name));
    }

    for (std::size_t i = 2; i < args.size(); ++i) {
        const TypeRef type = infer_.resolve(types[i]);
        if (kind(type) == TypeKind::Error) {
            continue;
        }
        if (!type_satisfies_bound(
                package_,
                ctx_.interner,
                ctx_.lowerer,
                ctx_.typed,
                types_,
                type,
                display,
                0
            )) {
            error(
                type_error::interface_missing,
                span_of(args[i]),
                std::format("format value of type `{}` does not implement `Display`", show(type))
            );
        }
    }

    const DefId result_def = ctx_.typed.prelude.result;
    if (!result_def.valid()) {
        return primitive(TypeKind::Error);
    }

    if (name == "write_fmt") {
        const TypeRef writer_type = infer_.resolve(types[0]);
        if (kind(writer_type) != TypeKind::RefMut) {
            return fail("write_fmt expects a `&mut W` writer");
        }
        const TypeRef writer = infer_.resolve(types_.inner(writer_type));
        const DefId writer_interface = find_std_def("std.io", "Writer");
        if (!writer_interface.valid()) {
            return fail("`write_fmt` requires `import std.fmt;`");
        }
        if (kind(writer) != TypeKind::Error &&
            !type_satisfies_bound(
                package_,
                ctx_.interner,
                ctx_.lowerer,
                ctx_.typed,
                types_,
                writer,
                writer_interface,
                0
            )) {
            error(
                type_error::interface_missing,
                span_of(args[0]),
                std::format("writer type `{}` does not implement `io.Writer`", show(writer))
            );
        }
        const DefId io_error = find_std_def("std.io", "IoError");
        if (!io_error.valid()) {
            return fail("`write_fmt` requires `import std.fmt;`");
        }
        const TypeRef error_type = types_.adt(io_error, {});
        const TypeRef result_type =
            types_.adt(result_def, std::array<TypeRef, 2>{primitive(TypeKind::Usize), error_type});
        return result_type;
    }

    const TypeRef allocator = infer_.resolve(types[0]);
    const DefId allocator_interface = find_std_def("std.core.alloc", "Allocator");
    if (!allocator_interface.valid()) {
        return fail("`format` requires `import std.fmt;`");
    }
    if (kind(allocator) != TypeKind::Error &&
        !type_satisfies_bound(
            package_,
            ctx_.interner,
            ctx_.lowerer,
            ctx_.typed,
            types_,
            allocator,
            allocator_interface,
            0
        )) {
        error(
            type_error::interface_missing,
            span_of(args[0]),
            std::format("allocator type `{}` does not implement `Allocator`", show(allocator))
        );
    }
    const DefId string_def = find_std_def("std.alloc.string", "String");
    if (!string_def.valid()) {
        return fail("`format` requires `import std.fmt;`");
    }
    const TypeRef string_type = types_.adt(string_def, std::span(&allocator, 1));
    const TypeRef error_type = types_.adt(format_error, {});
    return types_.adt(result_def, std::array<TypeRef, 2>{string_type, error_type});
}

}
