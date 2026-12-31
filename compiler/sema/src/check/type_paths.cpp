#include "check/type_paths.hpp"

#include <cstdint>
#include <format>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "types/adt/detached.hpp"
#include "types/adt/variant.hpp"
#include "types/core/bounds.hpp"
#include "types/core/errors.hpp"
#include "types/print/print.hpp"

namespace mosaic::sema {

void check_type_path_bounds(
    const Resolved& resolved,
    const Typed& typed,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const TypeLowerer& lowerer
) {
    const Package& package = resolved.package;

    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        const front::Ast& ast = package.ast(unit);
        const UnitResolution& resolution = resolved.units[unit];
        const UnitTypes& unit_types = typed.units[unit];
        const base::FileId file = package.units[unit].file;

        std::vector<std::uint8_t> literal_annotations(ast.types.size(), 0);
        for (std::uint32_t statement_id = 0; statement_id < ast.stmts.size(); ++statement_id) {
            const front::Stmt& statement = ast.stmts[front::StmtId{statement_id}];
            const auto* let = std::get_if<front::LetStmt>(&statement.data);
            if (let == nullptr || !let->type.valid() || !let->init.valid()) {
                continue;
            }
            const auto* literal = std::get_if<front::StructLiteralExpr>(&ast.exprs[let->init].data);
            if (literal == nullptr) {
                continue;
            }
            const Resolution& annotated = resolution.of(let->type);
            const Resolution& constructed = resolution.of(literal->path);
            if (annotated.kind != ResKind::Item && annotated.kind != ResKind::Builtin) {
                continue;
            }
            if (constructed.kind != ResKind::Item && constructed.kind != ResKind::Builtin) {
                continue;
            }
            DefId constructed_adt{constructed.id};
            const VariantRef variant = variant_of(package, typed.adts, constructed_adt);
            if (variant.valid()) {
                constructed_adt = variant.adt;
            }
            if (DefId{annotated.id} == constructed_adt) {
                literal_annotations[let->type.value] = 1;
            }
        }

        for (std::uint32_t index = 0; index < ast.types.size(); ++index) {
            if (literal_annotations[index] != 0) {
                continue;
            }
            const front::TypeId type_id{index};
            const front::Type& type = ast.types[type_id];
            const auto* path = std::get_if<front::PathType>(&type.data);
            if (path == nullptr) {
                continue;
            }

            const Resolution& target = resolution.of(type_id);
            if (target.kind != ResKind::Item && target.kind != ResKind::Builtin) {
                continue;
            }

            const DefId def{target.id};
            const AdtInfo* info = typed.adts.find(def);
            if (info == nullptr || info->unit == builtin_unit) {
                continue;
            }

            const auto args_ast = ast.type_lists[path->generics];
            if (args_ast.size() != info->param_count) {
                continue;
            }

            const front::Ast& owner = package.ast(info->unit);
            const auto params = owner.generic_params[front::List<front::GenericParam>{
                .start = info->param_base,
                .count = info->param_count,
            }];

            for (std::uint32_t i = 0; i < params.size(); ++i) {
                if (params[i].is_const) {
                    continue;
                }
                const front::TypeId arg_id = args_ast[i];
                const TypeRef arg = unit_types.ast_types[arg_id.value];
                const base::Span span = ast.types[arg_id].span;

                for (const front::TypeId bound : owner.type_lists[params[i].bounds]) {
                    const DefId interface = lowerer.bound_def(info->unit, bound);
                    if (!interface.valid()) {
                        continue;
                    }
                    if (type_satisfies_bound(
                            package,
                            interner,
                            lowerer,
                            typed,
                            typed.types,
                            arg,
                            interface,
                            0
                        )) {
                        continue;
                    }

                    if (typed.prelude.interface_of(interface) == InterfaceClass::Detached) {
                        const auto issue = not_detached_reason(
                            package,
                            interner,
                            lowerer,
                            typed,
                            typed.types,
                            arg
                        );
                        const std::string shown = type_name(typed, package, interner, arg);
                        if (issue && !issue->path.empty()) {
                            diagnostics.error(
                                type_error::not_detached,
                                file,
                                span,
                                std::format(
                                    "type `{}` is not Detached: {} contains {}",
                                    shown,
                                    issue->path,
                                    issue->reason
                                )
                            );
                        } else {
                            diagnostics.error(
                                type_error::not_detached,
                                file,
                                span,
                                std::format(
                                    "type `{}` is not Detached: {}",
                                    shown,
                                    issue ? issue->reason : "not Detached"
                                )
                            );
                        }
                        continue;
                    }

                    diagnostics.error(
                        type_error::bound,
                        file,
                        span,
                        std::format(
                            "type `{}` does not implement `{}`",
                            type_name(typed, package, interner, arg),
                            interner.resolve(package.defs[interface].name)
                        )
                    );
                }
            }
        }
    }
}

}
