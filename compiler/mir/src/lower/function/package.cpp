#include "lower/lower.hpp"

#include <variant>
#include <vector>

#include "lower/lowerer.hpp"
#include "types/adt/linear.hpp"

namespace mosaic::mir {

namespace {

class PackageLowering {
  public:
    PackageLowering(const LowerContext& context, Mir& out) : context_(context), out_(out) {
    }

    void run() {
        const sema::Package& package = context_.resolved.package;

        for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
            const front::Ast& ast = package.ast(unit);
            for (const front::ItemId item : ast.item_lists[ast.module.items]) {
                lower_item(unit, item);
            }
        }
    }

  private:
    Body& add_body() {
        out_.bodies.emplace_back(sema::TypeTable::overlay(context_.typed.types));
        return out_.bodies.back();
    }

    template <typename Lower> void lower_body(std::uint32_t unit, Lower&& lower) {
        std::vector<PendingClosure> pending;

        {
            FunctionLowerer lowerer(context_, unit, add_body());
            lower(lowerer);
            pending = lowerer.take_pending();
        }

        for (std::size_t i = 0; i < pending.size(); ++i) {
            const PendingClosure entry = pending[i];
            FunctionLowerer lowerer(context_, unit, add_body());
            lowerer.lower_closure(entry);

            for (const PendingClosure& nested : lowerer.take_pending()) {
                pending.push_back(nested);
            }
        }
    }

    void lower_function(std::uint32_t unit, front::ItemId item) {
        const sema::Package& package = context_.resolved.package;
        const sema::DefId def = package.item_def(unit, item);
        const sema::FnSig* sig = context_.typed.sigs.fn(def);
        if (sig == nullptr || !sig->has_body) {
            return;
        }

        lower_body(unit, [&](FunctionLowerer& lowerer) {
            lowerer.lower_fn(item, *sig);
        });
    }

    void lower_methods(std::uint32_t unit, front::List<front::ItemId> methods) {
        const front::Ast& ast = context_.resolved.package.ast(unit);
        for (const front::ItemId method : ast.item_lists[methods]) {
            lower_function(unit, method);
        }
    }

    void lower_item(std::uint32_t unit, front::ItemId item) {
        const front::Ast& ast = context_.resolved.package.ast(unit);
        const front::ItemData& data = ast.items[item].data;

        if (const auto* fn = std::get_if<front::FnItem>(&data)) {
            if (!fn->is_generator) {
                lower_function(unit, item);
            }
        } else if (const auto* decl = std::get_if<front::StructItem>(&data)) {
            lower_methods(unit, decl->methods);
        } else if (const auto* extend = std::get_if<front::ExtendItem>(&data)) {
            lower_methods(unit, extend->methods);
        } else if (const auto* constant = std::get_if<front::ConstItem>(&data)) {
            const sema::DefId def = context_.resolved.package.item_def(unit, item);
            if (def.valid() && constant->value.valid()) {
                lower_body(unit, [&](FunctionLowerer& lowerer) {
                    lowerer.lower_const(item, def);
                });
            }
        } else if (const auto* test = std::get_if<front::TestItem>(&data)) {
            if (test->body.valid()) {
                lower_body(unit, [&](FunctionLowerer& lowerer) {
                    lowerer.lower_test(item);
                });
            }
        }
    }

    const LowerContext& context_;
    Mir& out_;
};

bool has_drop_methods(const sema::Package& package, base::Symbol drop) {
    for (std::uint32_t i = 0; i < package.defs.size(); ++i) {
        const sema::Def& def = package.defs[sema::DefId{i}];
        if (def.kind == sema::DefKind::Method && def.name == drop) {
            return true;
        }
    }
    return false;
}

}

Mir lower_package(
    const sema::Resolved& resolved,
    const sema::Typed& typed,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    const base::SourceMap& sources,
    std::string_view target
) {
    base::Target parsed_target = base::Target::host();
    if (!target.empty()) {
        if (const auto parsed = base::Target::parse(target)) {
            parsed_target = *parsed;
        }
    }
    const base::Symbol drop = interner.intern("drop");
    bool early_returns = false;
    for (std::size_t id = 0; id < typed.closures.size(); ++id) {
        early_returns =
            early_returns || typed.closures.info(static_cast<std::uint32_t>(id)).early_return;
    }

    const bool drops = has_drop_methods(resolved.package, drop);
    const bool linears = sema::has_linear_types(typed);

    const LowerContext context{
        .resolved = resolved,
        .typed = typed,
        .interner = interner,
        .diagnostics = diagnostics,
        .sources = sources,
        .target = parsed_target,
        .drop_name = drop,
        .has_drop_types = drops,
        .has_linear_types = linears,
        .has_release_types = drops || linears,
        .early_returns = early_returns,
    };

    Mir mir;
    PackageLowering(context, mir).run();
    return mir;
}

}
