#include <format>
#include <string_view>
#include <variant>

#include "report/report.hpp"
#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

namespace {

std::string_view describe(const Package& package, const Resolution& resolution) {
    switch (resolution.kind) {
    case ResKind::Local:
        return "variable";
    case ResKind::GenericParam:
        return "generic parameter";
    case ResKind::Field:
        return "field";
    case ResKind::Item:
        return def_kind_name(package.defs[DefId{resolution.id}].kind);
    case ResKind::Builtin: {
        const BuiltinKind kind = builtin_kind(package.defs[DefId{resolution.id}]);
        return kind == BuiltinKind::Variant ? "enum variant" : "builtin function";
    }
    case ResKind::Module:
        return "module";
    case ResKind::CNamespace:
        return "C namespace";
    case ResKind::CMember:
        return "C declaration";
    case ResKind::SelfType:
        return "type";
    case ResKind::Unresolved:
        break;
    }
    return "name";
}

bool is_type_def(const Package& package, const Resolution& resolution) {
    const Def& def = package.defs[DefId{resolution.id}];

    if (resolution.kind == ResKind::Builtin) {
        const BuiltinKind kind = builtin_kind(def);
        return kind != BuiltinKind::Variant && kind != BuiltinKind::Function;
    }

    return def.kind == DefKind::Struct || def.kind == DefKind::Enum ||
        def.kind == DefKind::Interface || def.kind == DefKind::TypeAlias;
}

bool is_constructor_def(const Package& package, const Resolution& resolution) {
    const Def& def = package.defs[DefId{resolution.id}];

    if (resolution.kind == ResKind::Builtin) {
        const BuiltinKind kind = builtin_kind(def);
        return kind == BuiltinKind::Variant || kind == BuiltinKind::Type;
    }

    return def.kind == DefKind::Struct || def.kind == DefKind::Variant ||
        def.kind == DefKind::Const || def.kind == DefKind::TypeAlias;
}

}

void Resolver::report_depth(base::Span span) {
    if (!depth_reported_) {
        depth_reported_ = true;
        error(resolve_error::depth, span, "nesting is too deep to resolve");
    }
}

void Resolver::report_wrong_kind(
    const Resolution& resolution,
    base::Span span,
    std::string_view wanted
) {
    error(
        resolve_error::wrong_kind,
        span,
        std::format("expected {}, found {}", wanted, describe(package_, resolution))
    );
}

void Resolver::check_type_kind(const Resolution& resolution, base::Span span) {
    switch (resolution.kind) {
    case ResKind::GenericParam:
    case ResKind::SelfType:
    case ResKind::CMember:
    case ResKind::Unresolved:
        return;
    case ResKind::Item:
    case ResKind::Builtin:
        if (!is_type_def(package_, resolution)) {
            report_wrong_kind(resolution, span, "a type");
        }
        return;
    default:
        report_wrong_kind(resolution, span, "a type");
        return;
    }
}

void Resolver::check_constructor_kind(const Resolution& resolution, base::Span span) {
    switch (resolution.kind) {
    case ResKind::SelfType:
    case ResKind::CMember:
    case ResKind::Unresolved:
        return;
    case ResKind::Item:
    case ResKind::Builtin:
        if (!is_constructor_def(package_, resolution)) {
            report_wrong_kind(resolution, span, "a struct, variant or constant");
        }
        return;
    default:
        report_wrong_kind(resolution, span, "a struct, variant or constant");
        return;
    }
}

void Resolver::resolve_types(front::List<front::TypeId> types) {
    for (const front::TypeId id : ast().type_lists[types]) {
        resolve_type(id);
    }
}

void Resolver::resolve_type_arguments(front::List<front::TypeId> types) {
    for (const front::TypeId id : ast().type_lists[types]) {
        resolve_type(id, true);
    }
}

void Resolver::resolve_type(front::TypeId id, bool allow_const) {
    if (!id.valid()) {
        return;
    }

    const DepthGuard guard(*this);
    const front::Type& type = ast().types[id];
    if (!guard.ok()) {
        report_depth(type.span);
        return;
    }

    if (const auto* path = std::get_if<front::PathType>(&type.data)) {
        const auto segments = ast().symbol_lists[path->segments];
        const Resolution resolution = resolve_segments(type.span, segments, NameMode::Type);

        resolve_type_arguments(path->generics);
        const bool constant = allow_const && resolution.kind == ResKind::Item &&
            package_.defs[DefId{resolution.id}].kind == DefKind::Const;
        if (!constant) {
            check_type_kind(resolution, type.span);
        }
        out_.types[id.value] = resolution;
    } else if (const auto* ref = std::get_if<front::RefType>(&type.data)) {
        resolve_type(ref->inner);
    } else if (const auto* raw = std::get_if<front::RawType>(&type.data)) {
        resolve_type(raw->inner);
    } else if (const auto* array = std::get_if<front::ArrayType>(&type.data)) {
        resolve_type(array->element);
        resolve_expr(array->length);
    } else if (const auto* fn = std::get_if<front::FnPtrType>(&type.data)) {
        resolve_types(fn->params);
        resolve_type(fn->ret);

        if (fn->is_bound) {
            const DefId interface = package_.builtins.find(
                fn->is_once ? package_.names.fn_once_bound : package_.names.fn_bound
            );
            out_.types[id.value] = Resolution{.kind = ResKind::Builtin, .id = interface.value};
        }
    } else if (const auto* constant = std::get_if<front::ConstType>(&type.data)) {
        resolve_expr(constant->value);
    }
}

}
