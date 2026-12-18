#include <variant>

#include "check/body/checker.hpp"
#include "check/check.hpp"
#include "check/expr/conform.hpp"
#include "check/type_paths.hpp"
#include "types/collect/collect.hpp"

namespace mosaic::sema {

namespace {

void check_function(CheckContext& context, std::uint32_t unit, front::ItemId item) {
    const DefId def = context.resolved.package.item_def(unit, item);
    const FnSig* sig = context.typed.sigs.fn(def);
    if (sig == nullptr || !sig->has_body) {
        return;
    }

    BodyChecker checker(context, unit);
    checker.check_fn(item, *sig);
}

void check_methods(CheckContext& context, std::uint32_t unit, front::List<front::ItemId> methods) {
    const front::Ast& ast = context.resolved.package.ast(unit);

    for (const front::ItemId method : ast.item_lists[methods]) {
        check_function(context, unit, method);
    }
}

void check_item(CheckContext& context, std::uint32_t unit, front::ItemId item) {
    const front::Ast& ast = context.resolved.package.ast(unit);
    const front::ItemData& data = ast.items[item].data;

    if (std::holds_alternative<front::FnItem>(data)) {
        check_function(context, unit, item);
    } else if (const auto* decl = std::get_if<front::StructItem>(&data)) {
        check_methods(context, unit, decl->methods);
    } else if (const auto* extend = std::get_if<front::ExtendItem>(&data)) {
        check_methods(context, unit, extend->methods);
    } else if (std::holds_alternative<front::ConstItem>(data)) {
        const DefId def = context.resolved.package.item_def(unit, item);
        if (def.valid()) {
            BodyChecker(context, unit).check_const(item, def);
        }
    } else if (std::holds_alternative<front::TestItem>(data)) {
        BodyChecker(context, unit).check_test(item);
    }
}

}

Typed check_package(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    Typed typed;
    collect_types(resolved, interner, diagnostics, typed);

    const TypeLowerer lowerer(resolved, interner, diagnostics, typed);
    CheckContext context{
        .resolved = resolved,
        .interner = interner,
        .diagnostics = diagnostics,
        .typed = typed,
        .lowerer = lowerer,
    };

    check_conformance(context);
    check_type_path_bounds(resolved, typed, interner, diagnostics, lowerer);

    for (std::uint32_t unit = 0; unit < resolved.package.units.size(); ++unit) {
        const front::Ast& ast = resolved.package.ast(unit);

        for (const front::ItemId item : ast.item_lists[ast.module.items]) {
            check_item(context, unit, item);
        }
    }

    return typed;
}

}
