#include "types/collect/collect.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "types/abi/export.hpp"
#include "types/adt/arena.hpp"
#include "types/adt/bitfield.hpp"
#include "types/adt/borrow_signature.hpp"
#include "types/adt/copy.hpp"
#include "types/adt/detached.hpp"
#include "types/adt/linear.hpp"
#include "types/adt/member_attrs.hpp"
#include "types/adt/repr.hpp"
#include "types/adt/state.hpp"
#include "types/adt/view_shape.hpp"
#include "types/collect/collect_builtins.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

constexpr TypeRef void_type = TypeTable::primitive(TypeKind::Void);

class Collector {
  public:
    Collector(
        const Resolved& resolved,
        const base::Interner& interner,
        base::Diagnostics& diagnostics,
        Typed& typed,
        bool aggregate_abi_conformant
    ) :
        resolved_(resolved), interner_(interner), diagnostics_(diagnostics), typed_(typed),
        aggregate_abi_conformant_(aggregate_abi_conformant),
        lowerer_(resolved, interner, diagnostics, typed) {
    }

    void run() {
        const Package& package = resolved_.package;

        typed_.prelude.build(package, interner_);
        typed_.adts.prepare(package.defs.size());
        typed_.sigs.prepare(package.defs.size());

        typed_.units.resize(package.units.size());
        for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
            typed_.units[unit].prepare(package.ast(unit), resolved_.units[unit].locals.size());
        }

        mark_linear_params(resolved_, lowerer_, diagnostics_, typed_);

        typed_.deprecations.assign(package.defs.size(), {});
        collect_deprecations();
        register_adts();
        collect_builtin_variants(typed_, resolved_.package, interner_);
        lowerer_.lower_all();

        for (std::uint32_t i = 0; i < package.defs.size(); ++i) {
            collect_def(DefId{i});
        }
        collect_builtin_adts(typed_, resolved_.package, interner_);
        validate_exports(
            resolved_.package,
            typed_,
            interner_,
            diagnostics_,
            export_sites_,
            aggregate_abi_conformant_
        );
        validate_state_structs(resolved_.package, diagnostics_, typed_.adts);
        mark_generic_view_bounds(resolved_.package, lowerer_, typed_);
        validate_linear_types(resolved_.package, interner_, diagnostics_, typed_);
        validate_copy_types(resolved_, interner_, diagnostics_, typed_);
        validate_borrow_signatures(resolved_.package, interner_, diagnostics_, typed_);
    }

  private:
    [[nodiscard]] const front::Item& item_of(const Def& def) const {
        return resolved_.package.ast(def.unit).items[def.item];
    }

    [[nodiscard]] TypeRef lowered(const Def& def, front::TypeId type) const {
        return typed_.units[def.unit].ast_types[type.value];
    }

    void register_adts() {
        const Package& package = resolved_.package;

        for (std::uint32_t i = 0; i < package.defs.size(); ++i) {
            const DefId id{i};
            const Def& def = package.defs[id];

            if (def.kind == DefKind::Struct) {
                const auto& decl = std::get<front::StructItem>(item_of(def).data);
                typed_.adts.add(
                    AdtInfo{
                        .def = id,
                        .is_enum = false,
                        .unit = def.unit,
                        .param_base = decl.generics.start,
                        .param_count = decl.generics.count,
                        .field_base = decl.fields.start,
                        .repr_c = false,
                    }
                );
            } else if (def.kind == DefKind::Enum) {
                const auto& decl = std::get<front::EnumItem>(item_of(def).data);
                typed_.adts.add(
                    AdtInfo{
                        .def = id,
                        .is_enum = true,
                        .unit = def.unit,
                        .param_base = decl.generics.start,
                        .param_count = decl.generics.count,
                        .repr_c = false,
                    }
                );
            }
        }

        const Prelude& prelude = typed_.prelude;
        if (prelude.option.valid()) {
            typed_.adts.add(
                AdtInfo{
                    .def = prelude.option,
                    .is_enum = true,
                    .unit = builtin_unit,
                    .param_count = 1,
                    .repr_c = false,
                }
            );
        }
        if (prelude.result.valid()) {
            typed_.adts.add(
                AdtInfo{
                    .def = prelude.result,
                    .is_enum = true,
                    .unit = builtin_unit,
                    .param_count = 2,
                    .repr_c = false,
                }
            );
        }
        for (const DefId tuple : prelude.tuples) {
            if (!tuple.valid()) {
                continue;
            }

            typed_.adts.add(
                AdtInfo{
                    .def = tuple,
                    .is_enum = false,
                    .unit = builtin_unit,
                    .param_count = static_cast<std::uint32_t>(prelude.tuple_arity(tuple)),
                    .repr_c = false,
                }
            );
        }
    }

    void collect_deprecations() {
        const Package& package = resolved_.package;
        for (std::uint32_t index = 0; index < package.defs.size(); ++index) {
            const Def& def = package.defs[DefId{index}];
            if (!def.item.valid() || def.unit >= package.units.size()) {
                continue;
            }

            const front::Ast& ast = package.ast(def.unit);
            for (const front::Attr& attr : ast.attrs[package.ast(def.unit).items[def.item].attrs]) {
                if (!front::unqualified_attr(ast, attr) ||
                    interner_.resolve(attr.name) != "deprecated") {
                    continue;
                }

                const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
                if (args.size() != 1) {
                    continue;
                }
                const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
                if (literal == nullptr || literal->literal.kind != front::LiteralKind::String) {
                    continue;
                }

                typed_.deprecations[index] = ast.strings[literal->literal.bytes()];
            }
        }
    }

    void validate_attributes(const Def& def) {
        if (!def.item.valid() || def.unit >= resolved_.package.units.size()) {
            return;
        }

        const front::Item& item = item_of(def);
        const front::ItemData& data = item.data;
        const base::FileId file = resolved_.package.units[def.unit].file;

        const auto allowed = [&](std::string_view name) {
            if (std::holds_alternative<front::FnItem>(data)) {
                return name == "export" || name == "must_use" || name == "deprecated" ||
                    name == "c_global" || name == "c_variadic" || name == "c_symbol" ||
                    name == "bitfield" || name == "inline" || name == "noinline" ||
                    name == "checkfree" || name == "used";
            }
            if (std::holds_alternative<front::StructItem>(data)) {
                return name == "repr" || name == "state" || name == "linear" ||
                    name == "confined" || name == "arena" || name == "deprecated";
            }
            if (std::holds_alternative<front::EnumItem>(data)) {
                return name == "repr" || name == "state" || name == "linear" ||
                    name == "confined" || name == "deprecated";
            }
            if (std::holds_alternative<front::ConstItem>(data) ||
                std::holds_alternative<front::TypeAliasItem>(data)) {
                return name == "deprecated";
            }
            return false;
        };

        const auto library_attribute = [&](const front::Ast& ast, const front::Attr& attr) {
            const auto segments = ast.symbol_lists[attr.path];
            std::string full_path;
            for (const base::Symbol segment : segments) {
                if (!full_path.empty()) {
                    full_path += '.';
                }
                full_path += interner_.resolve(segment);
            }
            if (full_path == "c.layout" || full_path == "c.qualifier" ||
                full_path == "c.enumeration" || full_path == "c.param_qualifier") {
                return true;
            }
            const std::string prefix = segments.size() > 1 ? [&] {
                std::string joined;
                for (std::size_t i = 0; i + 1 < segments.size(); ++i) {
                    if (!joined.empty()) {
                        joined += '.';
                    }
                    joined += interner_.resolve(segments[i]);
                }
                return joined;
            }()
                                                           : std::string{};
            for (std::uint32_t index = 0; index < resolved_.package.defs.size(); ++index) {
                const Def& target = resolved_.package.defs[DefId{index}];
                if (!target.item.valid() || target.name != attr.name) {
                    continue;
                }
                const front::Item& target_item = item_of(target);
                const bool attribute = [&] {
                    const auto* decl = std::get_if<front::StructItem>(&target_item.data);
                    return decl != nullptr && decl->is_attribute;
                }();
                const bool generator = [&] {
                    const auto* fn = std::get_if<front::FnItem>(&target_item.data);
                    return fn != nullptr && fn->is_generator;
                }();
                if (!attribute && !generator) {
                    continue;
                }
                if (segments.size() <= 1) {
                    return true;
                }
                const front::Ast& target_ast = resolved_.package.ast(target.unit);
                const std::string_view module_path =
                    interner_.resolve(resolved_.package.modules[target.module].path);
                if (module_path == prefix || module_path.ends_with("." + prefix)) {
                    return true;
                }
                if (const auto found = resolved_.package.unit_imports[def.unit].find(segments[0]);
                    found != resolved_.package.unit_imports[def.unit].end() &&
                    !found->second.is_c &&
                    ModuleId{found->second.id}.value == target.module.value) {
                    return true;
                }
                static_cast<void>(target_ast);
            }
            return false;
        };

        const front::Ast& def_ast = resolved_.package.ast(def.unit);
        for (const front::Attr& attr : def_ast.attrs[item.attrs]) {
            const bool intrinsic = front::unqualified_attr(def_ast, attr);
            const std::string_view name = interner_.resolve(attr.name);
            if (intrinsic && allowed(name)) {
                continue;
            }
            if (library_attribute(def_ast, attr)) {
                continue;
            }
            diagnostics_.error(
                type_error::attribute,
                file,
                attr.span,
                std::format("unknown attribute `@{}`", name)
            );
        }
    }

    void collect_def(DefId id) {
        const Def& def = resolved_.package.defs[id];
        validate_attributes(def);

        switch (def.kind) {
        case DefKind::Struct:
            collect_struct(id, def);
            break;
        case DefKind::Enum:
            collect_enum(id, def);
            break;
        case DefKind::Fn:
        case DefKind::Method:
            collect_fn(id, def);
            break;
        case DefKind::Const:
            collect_const(id, def);
            break;
        case DefKind::Extend:
            collect_extend(def);
            break;
        default:
            break;
        }
    }

    void collect_struct(DefId id, const Def& def) {
        const auto& decl = std::get<front::StructItem>(item_of(def).data);
        const front::Ast& ast = resolved_.package.ast(def.unit);
        AdtInfo* info = typed_.adts.find(id);

        repr::apply(info, resolved_.package, interner_, diagnostics_, def, false);
        apply_state_attributes(resolved_.package, interner_, diagnostics_, def, info, false);
        apply_linear_attribute(resolved_.package, interner_, diagnostics_, def, info);
        apply_confined_attribute(resolved_.package, interner_, diagnostics_, def, info);
        apply_arena_attribute(resolved_.package, interner_, diagnostics_, def, info);
        if (info != nullptr && info->is_state && !info->repr_c) {
            diagnostics_.error(
                type_error::state,
                resolved_.package.units[def.unit].file,
                item_of(def).span,
                "`@state` requires `@repr(C)`"
            );
            info->is_state = false;
        }
        info->first = static_cast<std::uint32_t>(typed_.adts.payloads.size());
        info->count = decl.fields.count;

        const base::FileId file = resolved_.package.units[def.unit].file;

        for (const front::Field& field : ast.fields[decl.fields]) {
            const std::string_view deprecated =
                deprecated_member_reason(ast, interner_, diagnostics_, file, field.attrs, "field");
            typed_.adts.payloads.push_back(
                Payload{
                    .name = field.name,
                    .type = lowered(def, field.type),
                    .span = field.span,
                    .name_span = field.name_span,
                    .deprecated = deprecated,
                }
            );
        }

        for (const front::TypeId conform : ast.type_lists[decl.conforms]) {
            record_conformance(def, id, conform);
        }

        if (info->is_union) {
            for (const DefId eq : typed_.prelude.defs_of(InterfaceClass::Eq)) {
                if (!typed_.sigs.conforms(id, eq)) {
                    continue;
                }
                diagnostics_.error(
                    type_error::interface_mismatch,
                    resolved_.package.units[def.unit].file,
                    item_of(def).span,
                    "a union cannot implement `Eq`: the active field is not tracked"
                );
                break;
            }
        }

        record_from(def, id, decl.conforms, decl.methods);
    }

    void collect_enum(DefId id, const Def& def) {
        const auto& decl = std::get<front::EnumItem>(item_of(def).data);
        const front::Ast& ast = resolved_.package.ast(def.unit);
        AdtInfo* info = typed_.adts.find(id);

        repr::apply(info, resolved_.package, interner_, diagnostics_, def, true);
        apply_state_attributes(resolved_.package, interner_, diagnostics_, def, info, true);
        apply_linear_attribute(resolved_.package, interner_, diagnostics_, def, info);
        apply_confined_attribute(resolved_.package, interner_, diagnostics_, def, info);
        info->first = static_cast<std::uint32_t>(typed_.adts.variants.size());
        info->count = decl.variants.count;

        for (const front::TypeId conform : ast.type_lists[decl.conforms]) {
            record_conformance(def, id, conform);
        }

        const base::FileId file = resolved_.package.units[def.unit].file;

        for (const front::Variant& variant : ast.variants[decl.variants]) {
            const auto first = static_cast<std::uint32_t>(typed_.adts.payloads.size());
            const std::string_view deprecated = deprecated_member_reason(
                ast,
                interner_,
                diagnostics_,
                file,
                variant.attrs,
                "variant"
            );

            for (const front::TypeId element : ast.type_lists[variant.elements]) {
                typed_.adts.payloads.push_back(
                    Payload{.name = {}, .type = lowered(def, element), .span = {}}
                );
            }
            for (const front::Field& field : ast.fields[variant.fields]) {
                typed_.adts.payloads.push_back(
                    Payload{
                        .name = field.name,
                        .type = lowered(def, field.type),
                        .span = field.span,
                        .name_span = field.name_span,
                    }
                );
            }

            typed_.adts.variants.push_back(
                VariantInfo{
                    .name = variant.name,
                    .kind = variant.kind,
                    .first = first,
                    .count = static_cast<std::uint32_t>(typed_.adts.payloads.size()) - first,
                    .deprecated = deprecated,
                }
            );
        }

        repr::validate_tag_range(info, resolved_.package, diagnostics_, def);
    }

    void collect_builtin_method(DefId id, const Def& def) {
        if (!def.parent.valid()) {
            return;
        }

        const InterfaceClass cls = typed_.prelude.interface_of(def.parent);
        const TypeRef self = typed_.types.self_param(def.parent);

        TypeRef type;
        front::Receiver receiver = front::Receiver::None;

        if (cls == InterfaceClass::Arithmetic) {
            const TypeRef params[] = {self, self};
            type = typed_.types.fn(params, self);
            receiver = front::Receiver::Value;
        } else if (cls == InterfaceClass::Ordered) {
            const TypeRef shared = typed_.types.ref(self, false);
            const TypeRef params[] = {shared};
            type = typed_.types.fn(params, typed_.types.primitive(TypeKind::Bool));
            receiver = front::Receiver::Ref;
        } else {
            return;
        }

        typed_.sigs.add_fn(
            id,
            FnSig{
                .type = type,
                .self_type = self,
                .receiver = receiver,
                .unit = def.unit,
                .generics = {},
                .owner = def.parent,
                .item = {},
                .export_name = {},
                .c_symbol = {},
                .deprecated = {},
                .must_use = false,
                .checkfree = false,
                .is_extern_c = false,
                .noinline = false,
                .used = false,
                .bitfield = std::nullopt,
            }
        );
    }

    void collect_fn(DefId id, const Def& def) {
        if (!def.item.valid()) {
            collect_builtin_method(id, def);
            return;
        }

        const auto* fn = std::get_if<front::FnItem>(&item_of(def).data);
        if (fn == nullptr) {
            return;
        }

        const front::Ast& ast = resolved_.package.ast(def.unit);
        const std::size_t mark = scratch_.size();

        for (const front::Param& param : ast.params[fn->params]) {
            scratch_.push_back(lowered(def, param.type));
        }

        const TypeRef ret = fn->ret.valid() ? lowered(def, fn->ret) : void_type;
        const TypeRef type = typed_.types.fn(std::span<const TypeRef>(scratch_).subspan(mark), ret);
        scratch_.resize(mark);

        bool is_c_global = false;
        bool is_c_variadic = false;
        bool has_export = false;
        bool has_bitfield = false;
        std::string export_name;
        std::string c_symbol;
        std::string_view deprecated;
        bool must_use = false;
        bool checkfree = false;
        bool noinline = false;
        bool used = false;
        const bool is_extern_c = fn->is_extern_c;
        std::optional<BitfieldAccess> bitfield;

        const base::FileId file = resolved_.package.units[def.unit].file;
        const bool is_method = def.kind == DefKind::Method;

        for (const front::Attr& attr : ast.attrs[item_of(def).attrs]) {
            if (!front::unqualified_attr(ast, attr)) {
                continue;
            }
            const std::string_view attr_name = interner_.resolve(attr.name);
            if (attr_name == "c_global") {
                is_c_global = true;
            } else if (attr_name == "c_variadic") {
                is_c_variadic = true;
            } else if (attr_name == "must_use") {
                must_use = true;
            } else if (attr_name == "checkfree") {
                checkfree = true;
            } else if (attr_name == "noinline") {
                noinline = true;
                if (!fn->body.valid()) {
                    diagnostics_.error(
                        type_error::attribute,
                        file,
                        attr.span,
                        "`@noinline` needs a function body; an extern declaration has no "
                        "generated C definition to annotate"
                    );
                }
            } else if (attr_name == "used") {
                used = true;
                if (!fn->body.valid()) {
                    diagnostics_.error(
                        type_error::attribute,
                        file,
                        attr.span,
                        "`@used` needs a function body; an extern declaration has no generated "
                        "C definition to keep"
                    );
                }
            } else if (attr_name == "inline") {
                diagnostics_.error(
                    type_error::attribute,
                    file,
                    attr.span,
                    "`@inline` is not supported: Mosaic emits one C unit per function, so "
                    "cross-unit inlining is unavailable"
                );
            } else if (attr_name == "deprecated") {
                const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
                if (args.size() == 1) {
                    const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
                    if (literal != nullptr && literal->literal.kind == front::LiteralKind::String) {
                        deprecated = ast.strings[literal->literal.bytes()];
                    }
                }
            } else if (attr_name == "c_symbol") {
                const std::span<const front::ExprId> args = ast.expr_lists[attr.args];
                if (args.size() == 1) {
                    const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
                    if (literal != nullptr && literal->literal.kind == front::LiteralKind::String) {
                        c_symbol = std::string(ast.strings[literal->literal.bytes()]);
                    }
                }
            } else if (attr_name == "bitfield") {
                if (has_bitfield) {
                    diagnostics_.error(
                        type_error::bitfield,
                        file,
                        attr.span,
                        "a function has more than one `@bitfield` attribute"
                    );
                    continue;
                }
                has_bitfield = true;
                bitfield = decode_bitfield(ast, diagnostics_, file, attr, fn->body.valid());
            } else if (attr_name == "export") {
                if (has_export) {
                    diagnostics_.error(
                        type_error::export_abi,
                        file,
                        attr.span,
                        "a function has more than one `@export` attribute"
                    );
                    continue;
                }
                has_export = true;

                const std::optional<std::string> symbol =
                    export_symbol(resolved_.package, diagnostics_, ast, attr, def);
                if (!symbol) {
                    continue;
                }

                if (is_method || fn->receiver != front::Receiver::None) {
                    diagnostics_.error(
                        type_error::export_abi,
                        file,
                        attr.span,
                        "only free functions can be exported; a method needs an explicit "
                        "receiver argument"
                    );
                    continue;
                }
                if (fn->generics.count != 0) {
                    diagnostics_.error(
                        type_error::export_abi,
                        file,
                        attr.span,
                        "an exported function cannot be generic"
                    );
                    continue;
                }
                if (!fn->body.valid()) {
                    diagnostics_.error(
                        type_error::export_abi,
                        file,
                        attr.span,
                        "an exported function needs a body to call from C"
                    );
                    continue;
                }

                export_name = *symbol;
                export_sites_.push_back(ExportSite{.def = id, .span = attr.span});
            }
        }

        const bool has_body = fn->body.valid();
        const bool c_variadic = is_c_variadic && !has_body;

        bool seen_default = false;
        for (const front::Param& param : ast.params[fn->params]) {
            if (param.default_value.valid()) {
                seen_default = true;
            } else if (seen_default) {
                diagnostics_.error(
                    type_error::default_arg,
                    file,
                    param.span,
                    "a parameter without a default cannot follow one with a default"
                );
            }
        }
        if (c_variadic && seen_default) {
            diagnostics_.error(
                type_error::default_arg,
                file,
                item_of(def).span,
                "a C variadic function cannot declare default arguments"
            );
        }

        const ModuleId owner_module = resolved_.package.unit_modules[def.unit];
        const bool imported_from_c =
            interner_.resolve(resolved_.package.modules[owner_module].path).starts_with("c.h");
        const bool raw_c = !has_body && (is_extern_c || imported_from_c);

        typed_.sigs.add_fn(
            id,
            FnSig{
                .type = type,
                .self_type = is_method ? lowerer_.self_type(def.parent) : TypeRef{},
                .receiver = fn->receiver,
                .is_static = fn->is_static,
                .is_unsafe = fn->is_unsafe || c_variadic || raw_c,
                .has_body = has_body,
                .is_c_global = is_c_global,
                .is_c_variadic = c_variadic,
                .unit = def.unit,
                .generics = fn->generics,
                .owner = is_method ? def.parent : DefId{},
                .item = def.item,
                .export_name = std::move(export_name),
                .c_symbol = std::move(c_symbol),
                .deprecated = deprecated,
                .must_use = must_use,
                .checkfree = checkfree,
                .is_extern_c = is_extern_c,
                .noinline = noinline,
                .used = used,
                .bitfield = bitfield,
            }
        );
    }

    void collect_const(DefId id, const Def& def) {
        const auto& decl = std::get<front::ConstItem>(item_of(def).data);
        typed_.sigs.set_value(id, decl.type.valid() ? lowered(def, decl.type) : TypeRef{});
    }

    void collect_extend(const Def& def) {
        const auto& decl = std::get<front::ExtendItem>(item_of(def).data);
        if (!def.parent.valid()) {
            return;
        }

        const front::Ast& ast = resolved_.package.ast(def.unit);
        for (const front::TypeId conform : ast.type_lists[decl.conforms]) {
            record_conformance(def, def.parent, conform);
        }

        record_from(def, def.parent, decl.conforms, decl.methods);
    }

    void record_conformance(const Def& site, DefId target, front::TypeId conform) {
        const DefId interface = lowerer_.bound_def(site.unit, conform);
        if (!interface.valid()) {
            return;
        }

        typed_.sigs.add_conformance(target, interface);

        const front::Ast& ast = resolved_.package.ast(site.unit);
        const auto* path = std::get_if<front::PathType>(&ast.types[conform].data);
        if (path == nullptr || path->generics.count == 0) {
            return;
        }

        std::vector<TypeRef> args;
        for (const front::TypeId arg : ast.type_lists[path->generics]) {
            args.push_back(lowered(site, arg));
        }
        typed_.sigs.add_conformance_args(target, interface, std::move(args));
    }

    void record_from(
        const Def& site,
        DefId target,
        front::List<front::TypeId> conforms,
        front::List<front::ItemId> methods
    ) {
        const front::Ast& ast = resolved_.package.ast(site.unit);

        for (const front::TypeId conform : ast.type_lists[conforms]) {
            if (lowerer_.bound_def(site.unit, conform) != typed_.prelude.from_interface) {
                continue;
            }

            const auto* path = std::get_if<front::PathType>(&ast.types[conform].data);
            const auto args =
                path != nullptr ? ast.type_lists[path->generics] : std::span<const front::TypeId>();
            if (args.size() != 1) {
                continue;
            }

            DefId method;
            for (const front::ItemId item : ast.item_lists[methods]) {
                const auto* fn = std::get_if<front::FnItem>(&ast.items[item].data);
                if (fn != nullptr && interner_.resolve(fn->name) == "from") {
                    method = resolved_.package.item_def(site.unit, item);
                }
            }

            typed_.sigs.add_from(
                FromImpl{
                    .target = target,
                    .source = lowered(site, args[0]),
                    .method = method,
                    .unit = site.unit,
                    .span = ast.types[conform].span,
                }
            );
        }
    }

    const Resolved& resolved_;
    const base::Interner& interner_;
    base::Diagnostics& diagnostics_;
    Typed& typed_;
    bool aggregate_abi_conformant_ = true;
    TypeLowerer lowerer_;
    std::vector<TypeRef> scratch_;
    std::vector<ExportSite> export_sites_;
};

}

void UnitTypes::prepare(const front::Ast& ast, std::size_t local_count) {
    constexpr TypeRef error = TypeTable::primitive(TypeKind::Error);

    exprs.assign(ast.exprs.size(), error);
    patterns.assign(ast.patterns.size(), error);
    locals.assign(local_count, error);
    ast_types.assign(ast.types.size(), TypeRef{});
    members.assign(ast.exprs.size(), std::numeric_limits<std::uint32_t>::max());
    methods.assign(ast.exprs.size(), DefId{});
    linear_params.assign(ast.generic_params.size(), 0);
    view_bounds.assign(ast.generic_params.size(), 0);
}

void collect_types(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    Typed& typed,
    bool aggregate_abi_conformant
) {
    Collector collector(resolved, interner, diagnostics, typed, aggregate_abi_conformant);
    collector.run();
}

}
