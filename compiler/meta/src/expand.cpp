#include "expand.hpp"

#include <algorithm>
#include <format>
#include <span>
#include <string>
#include <variant>

#include "def/builtin.hpp"
#include "types/adt/variant.hpp"

namespace mosaic::meta {

namespace {

constexpr std::string_view meta_attribute_error = "E-META-ATTR";
constexpr std::string_view meta_generator_error = "E-META-GEN";
constexpr std::string_view meta_type_error = "E-META-TYPE";

std::string join_segments(const base::Interner& interner, std::span<const base::Symbol> segments) {
    std::string joined;
    for (const base::Symbol segment : segments) {
        if (!joined.empty()) {
            joined += '.';
        }
        joined += interner.resolve(segment);
    }
    return joined;
}

std::string canonical_meta_name(
    const sema::Package& package,
    const base::Interner& interner,
    sema::DefId declaration
) {
    const sema::Def& def = package.defs[declaration];
    return std::string(interner.resolve(package.modules[def.module].path)) + "." +
        std::string(interner.resolve(def.name));
}

} // namespace

Expander::Expander(
    std::vector<front::Ast>& asts,
    const std::vector<base::FileId>& files,
    const sema::Resolved& resolved,
    sema::Typed& typed,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    std::span<const std::uint8_t> preexpanded
) :
    asts_(asts), files_(files), resolved_(resolved), typed_(typed), sources_(sources),
    interner_(interner), diagnostics_(diagnostics),
    preexpanded_(preexpanded.begin(), preexpanded.end()), modified_units_(asts.size(), false) {
}

bool Expander::unit_preexpanded(std::uint32_t unit) const {
    return unit < preexpanded_.size() && preexpanded_[unit];
}

ExpansionResult Expander::expand() {
    scan_attributes();
    if (diagnostics_.has_errors()) {
        return {};
    }

    for (std::size_t index = 0; index < applications_.size(); ++index) {
        const GeneratorApplication application = applications_[index];
        if (unit_preexpanded(application.unit)) {
            continue;
        }
        if (!execute_generator(application)) {
            return {};
        }
    }
    if (!emitted_.empty() && !materialize_emitted()) {
        return {};
    }
    for (const ShapeHookRequest& hook : shape_hooks_) {
        if (!materialize_shape_hook(hook)) {
            return {};
        }
    }
    return ExpansionResult{
        .changed = changed_,
        .dependencies = dependencies_,
        .declarations = declarations_,
        .modified_units = modified_units_,
    };
}

bool Expander::resolve_meta_declaration(
    std::uint32_t unit,
    const front::Attr& attr,
    sema::DefId& declaration,
    bool& is_generator
) const {
    const sema::Package& package = resolved_.package;
    const front::Ast& ast = asts_[unit];
    const auto segments = ast.symbol_lists[attr.path];
    const sema::ModuleId current_module = package.unit_modules[unit];

    for (std::uint32_t index = 0; index < package.defs.size(); ++index) {
        const sema::Def& def = package.defs[sema::DefId{index}];
        if (!def.item.valid() || def.name != attr.name) {
            continue;
        }

        const front::Item& item = package.ast(def.unit).items[def.item];
        bool generator = false;
        if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
            generator = fn->is_generator;
        }
        bool attribute = false;
        if (const auto* decl = std::get_if<front::StructItem>(&item.data)) {
            attribute = decl->is_attribute;
        }
        if (!attribute && !generator) {
            continue;
        }

        bool matches = false;
        if (segments.size() <= 1) {
            matches = def.module == current_module;
        } else {
            const std::string prefix =
                join_segments(interner_, segments.first(segments.size() - 1));
            const std::string module_path =
                std::string(interner_.resolve(package.modules[def.module].path));
            matches = module_path == prefix || module_path.ends_with("." + prefix);
            if (!matches && segments.size() == 2) {
                const auto found = package.unit_imports[unit].find(segments[0]);
                matches = found != package.unit_imports[unit].end() && !found->second.is_c &&
                    found->second.id == def.module.value;
            }
        }
        if (!matches) {
            continue;
        }

        declaration = sema::DefId{index};
        is_generator = generator;
        return true;
    }
    return false;
}

bool Expander::validate_metadata_arguments(
    const front::Attr& attr,
    sema::DefId declaration,
    std::vector<AttributeValue>& out
) {
    const sema::Def& def = resolved_.package.defs[declaration];
    const front::Item& item = resolved_.package.ast(def.unit).items[def.item];
    const auto* decl = std::get_if<front::StructItem>(&item.data);
    if (decl == nullptr) {
        return false;
    }

    const front::Ast& declaration_ast = resolved_.package.ast(def.unit);
    const auto fields = declaration_ast.fields[decl->fields];
    const auto args = asts_[current_unit_].expr_lists[attr.args];
    if (args.size() != fields.size()) {
        diagnostics_.error(
            meta_attribute_error,
            files_[current_unit_],
            attr.span,
            std::format(
                "metadata attribute `@{}` expects {} argument(s), found {}",
                interner_.resolve(attr.name),
                fields.size(),
                args.size()
            )
        );
        return false;
    }

    const front::Ast& ast = asts_[current_unit_];
    out.clear();
    out.reserve(args.size());
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto* literal = std::get_if<front::LiteralExpr>(&ast.exprs[args[i]].data);
        if (literal == nullptr) {
            diagnostics_.error(
                meta_attribute_error,
                files_[current_unit_],
                ast.exprs[args[i]].span,
                "metadata arguments must be literals"
            );
            return false;
        }

        AttributeValue value;
        value.name = fields[i].name;
        switch (literal->literal.kind) {
        case front::LiteralKind::String:
        case front::LiteralKind::CString:
            value.text = std::string(ast.strings[literal->literal.bytes()]);
            value.has_text = true;
            break;
        case front::LiteralKind::True:
            value.boolean = true;
            value.has_boolean = true;
            break;
        case front::LiteralKind::False:
            value.boolean = false;
            value.has_boolean = true;
            break;
        case front::LiteralKind::Integer:
            value.integer = static_cast<std::int64_t>(literal->literal.integer());
            value.has_integer = true;
            break;
        default:
            diagnostics_.error(
                meta_attribute_error,
                files_[current_unit_],
                ast.exprs[args[i]].span,
                "unsupported metadata argument literal"
            );
            return false;
        }
        const front::TypeId field_type = fields[i].type;
        if (field_type.valid()) {
            const sema::TypeRef lowered = typed_.units[def.unit].ast_types[field_type.value];
            const sema::TypeKind kind =
                lowered.valid() ? typed_.types.kind(lowered) : sema::TypeKind::Error;
            const bool text_field = kind == sema::TypeKind::String ||
                kind == sema::TypeKind::StringView || kind == sema::TypeKind::CStringView;
            const bool bool_field = kind == sema::TypeKind::Bool;
            const bool int_field = sema::is_integer(kind);
            if ((text_field && !value.has_text) || (bool_field && !value.has_boolean) ||
                (int_field && !value.has_integer)) {
                diagnostics_.error(
                    meta_attribute_error,
                    files_[current_unit_],
                    ast.exprs[args[i]].span,
                    std::format(
                        "metadata argument {} has the wrong type for `{}`",
                        i + 1,
                        interner_.resolve(fields[i].name)
                    )
                );
                return false;
            }
        }
        out.push_back(std::move(value));
    }
    return true;
}

bool Expander::validate_metadata(
    const front::Item& item,
    const front::Attr& attr,
    sema::DefId declaration
) {
    static_cast<void>(item);
    (void)attr;
    (void)declaration;
    return true;
}

void Expander::scan_attributes() {
    const sema::Package& package = resolved_.package;
    for (std::uint32_t unit = 0; unit < asts_.size(); ++unit) {
        current_unit_ = unit;
        const front::Ast& ast = asts_[unit];
        const auto item_ids = ast.item_lists[ast.module.items];

        for (const front::ItemId item_id : item_ids) {
            const front::Item& item = ast.items[item_id];
            const sema::DefId target_def = package.item_def(unit, item_id);

            for (const front::Attr& attr : ast.attrs[item.attrs]) {
                const std::string joined = join_segments(interner_, ast.symbol_lists[attr.path]);
                if (joined == "c.param_qualifier") {
                    const auto args = ast.expr_lists[attr.args];
                    if (args.size() == 2) {
                        const auto* index_lit =
                            std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
                        const auto* text_lit =
                            std::get_if<front::LiteralExpr>(&ast.exprs[args[1]].data);
                        if (index_lit != nullptr && text_lit != nullptr &&
                            index_lit->literal.kind == front::LiteralKind::Integer &&
                            text_lit->literal.kind == front::LiteralKind::String) {
                            AttributeValue index_value;
                            index_value.has_integer = true;
                            index_value.integer =
                                static_cast<std::int64_t>(index_lit->literal.integer());
                            AttributeValue text_value;
                            text_value.has_text = true;
                            text_value.text = std::string(ast.strings[text_lit->literal.bytes()]);
                            metadata_[MetadataKey{.def = target_def.value, .field = -1}].push_back(
                                MetadataEntry{
                                    .name = "c.param_qualifier",
                                    .values = {index_value, text_value},
                                }
                            );
                        }
                    }
                    continue;
                }
                if (joined == "c.enumeration") {
                    const auto args = ast.expr_lists[attr.args];
                    std::vector<AttributeValue> values;
                    bool ok = args.size() >= 3 && (args.size() - 3) % 2 == 0;
                    for (std::size_t i = 0; ok && i < args.size(); ++i) {
                        const auto* literal =
                            std::get_if<front::LiteralExpr>(&ast.exprs[args[i]].data);
                        if (literal == nullptr) {
                            ok = false;
                            break;
                        }
                        AttributeValue value;
                        if (i == 0 || (i >= 3 && (i - 3) % 2 == 0)) {
                            if (literal->literal.kind != front::LiteralKind::String) {
                                ok = false;
                                break;
                            }
                            value.has_text = true;
                            value.text = std::string(ast.strings[literal->literal.bytes()]);
                        } else {
                            if (literal->literal.kind != front::LiteralKind::Integer) {
                                ok = false;
                                break;
                            }
                            value.has_integer = true;
                            value.integer = static_cast<std::int64_t>(literal->literal.integer());
                        }
                        values.push_back(std::move(value));
                    }
                    if (ok) {
                        metadata_[MetadataKey{.def = target_def.value, .field = -1}].push_back(
                            MetadataEntry{.name = "c.enumeration", .values = std::move(values)}
                        );
                    }
                    continue;
                }
                if (joined == "c.layout") {
                    const auto args = ast.expr_lists[attr.args];
                    if (args.size() == 2) {
                        const auto* size_lit =
                            std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
                        const auto* align_lit =
                            std::get_if<front::LiteralExpr>(&ast.exprs[args[1]].data);
                        if (size_lit != nullptr && align_lit != nullptr &&
                            size_lit->literal.kind == front::LiteralKind::Integer &&
                            align_lit->literal.kind == front::LiteralKind::Integer) {
                            AttributeValue size_value;
                            size_value.has_integer = true;
                            size_value.integer =
                                static_cast<std::int64_t>(size_lit->literal.integer());
                            AttributeValue align_value;
                            align_value.has_integer = true;
                            align_value.integer =
                                static_cast<std::int64_t>(align_lit->literal.integer());
                            metadata_[MetadataKey{.def = target_def.value, .field = -1}].push_back(
                                MetadataEntry{
                                    .name = "c.layout",
                                    .values = {size_value, align_value},
                                }
                            );
                        }
                    }
                    continue;
                }
                sema::DefId declaration;
                bool generator = false;
                if (!resolve_meta_declaration(unit, attr, declaration, generator)) {
                    continue;
                }
                if (generator) {
                    if (!target_def.valid()) {
                        diagnostics_.error(
                            meta_generator_error,
                            files_[unit],
                            attr.span,
                            "a generator needs a declaration target"
                        );
                        continue;
                    }
                    const bool target_kind = std::holds_alternative<front::StructItem>(item.data) ||
                        std::holds_alternative<front::EnumItem>(item.data);
                    if (!target_kind) {
                        diagnostics_.error(
                            meta_generator_error,
                            files_[unit],
                            attr.span,
                            "generators may only target structs and enums"
                        );
                        continue;
                    }
                    if (!unit_preexpanded(unit)) {
                        applications_.push_back(
                            GeneratorApplication{
                                .generator = declaration,
                                .unit = unit,
                                .target_item = item_id,
                                .span = attr.span,
                            }
                        );
                    }
                } else {
                    std::vector<AttributeValue> values;
                    if (validate_metadata_arguments(attr, declaration, values)) {
                        MetadataEntry entry;
                        entry.name = canonical_meta_name(resolved_.package, interner_, declaration);
                        entry.values = std::move(values);
                        entry.declaration = declaration;
                        if (entry.name == "std.meta.grant_inspect") {
                            grants_[target_def.value] |= 1U;
                        } else if (entry.name == "std.meta.grant_construct") {
                            grants_[target_def.value] |= 2U;
                        } else if (entry.name == "std.meta.grant_mutate") {
                            grants_[target_def.value] |= 4U;
                        }
                        metadata_[MetadataKey{.def = target_def.value, .field = -1}].push_back(
                            std::move(entry)
                        );
                    }
                    validate_metadata(item, attr, declaration);
                }
            }

            if (const auto* decl = std::get_if<front::StructItem>(&item.data)) {
                std::uint32_t field_index = 0;
                for (const front::Field& field : ast.fields[decl->fields]) {
                    for (const front::Attr& attr : ast.attrs[field.attrs]) {
                        const std::string joined =
                            join_segments(interner_, ast.symbol_lists[attr.path]);
                        if (joined == "c.qualifier") {
                            const auto args = ast.expr_lists[attr.args];
                            if (args.size() == 1) {
                                const auto* literal =
                                    std::get_if<front::LiteralExpr>(&ast.exprs[args[0]].data);
                                if (literal != nullptr &&
                                    literal->literal.kind == front::LiteralKind::String) {
                                    AttributeValue value;
                                    value.has_text = true;
                                    value.text = std::string(ast.strings[literal->literal.bytes()]);
                                    metadata_[MetadataKey{
                                                  .def = target_def.value,
                                                  .field = static_cast<std::int32_t>(field_index),
                                              }]
                                        .push_back(
                                            MetadataEntry{
                                                .name = "c.qualifier",
                                                .values = {std::move(value)},
                                            }
                                        );
                                }
                            }
                            continue;
                        }
                        sema::DefId declaration;
                        bool generator = false;
                        if (!resolve_meta_declaration(unit, attr, declaration, generator)) {
                            if (ast.symbol_lists[attr.path].size() > 1) {
                                diagnostics_.error(
                                    meta_attribute_error,
                                    files_[unit],
                                    attr.span,
                                    std::format(
                                        "unknown metadata attribute `@{}`",
                                        join_segments(interner_, ast.symbol_lists[attr.path])
                                    )
                                );
                            }
                            continue;
                        }
                        if (generator) {
                            diagnostics_.error(
                                meta_generator_error,
                                files_[unit],
                                attr.span,
                                "generators cannot target fields"
                            );
                            continue;
                        }
                        std::vector<AttributeValue> values;
                        if (validate_metadata_arguments(attr, declaration, values)) {
                            MetadataEntry entry;
                            entry.name =
                                canonical_meta_name(resolved_.package, interner_, declaration);
                            entry.values = std::move(values);
                            entry.declaration = declaration;
                            metadata_[MetadataKey{
                                          .def = target_def.value,
                                          .field = static_cast<std::int32_t>(field_index),
                                      }]
                                .push_back(std::move(entry));
                        }
                    }
                    ++field_index;
                }
            }
        }
    }
}

bool Expander::execute_generator(const GeneratorApplication& application) {
    const sema::Package& package = resolved_.package;
    const sema::Def& generator_def = package.defs[application.generator];
    if (!generator_def.item.valid()) {
        return false;
    }

    const front::Ast& generator_ast = asts_[generator_def.unit];
    const front::Item& generator_item = generator_ast.items[generator_def.item];
    const auto* generator_fn = std::get_if<front::FnItem>(&generator_item.data);
    if (generator_fn == nullptr || !generator_fn->is_generator || !generator_fn->body.valid()) {
        diagnostics_.error(
            meta_generator_error,
            files_[application.unit],
            application.span,
            "generator declaration has no body"
        );
        return false;
    }

    const auto params = generator_ast.params[generator_fn->params];
    if (params.size() != 1) {
        diagnostics_.error(
            meta_generator_error,
            files_[generator_def.unit],
            generator_item.span,
            "a generator takes exactly one target parameter"
        );
        return false;
    }

    const sema::DefId target_def = package.item_def(application.unit, application.target_item);
    if (!target_def.valid()) {
        return false;
    }
    const sema::Def& target_data = package.defs[target_def];
    const sema::AdtInfo* target_info = typed_.adts.find(target_def);
    if (target_info == nullptr) {
        diagnostics_.error(
            meta_generator_error,
            files_[application.unit],
            application.span,
            "the generator target is not a struct or enum"
        );
        return false;
    }

    const TypeHandlePtr target = type_from_def(target_def);
    if (!target) {
        return false;
    }

    const std::size_t emitted_mark = emitted_.size();
    const std::size_t hook_mark = shape_hooks_.size();
    const std::size_t dependency_mark = dependencies_.size();
    const std::vector<std::string> previous_log = std::move(reflection_log_);
    reflection_log_.clear();
    const sema::DefId previous_generator = current_generator_;
    const std::uint32_t previous_generator_unit = current_generator_unit_;
    const base::Span previous_generator_span = current_generator_span_;
    std::string previous_generator_name = std::move(current_generator_name_);
    std::string previous_target_name = std::move(current_target_name_);
    std::vector<sema::DefId> previous_stack = std::move(generator_stack_);
    generator_stack_ = application.ancestors;
    generator_stack_.push_back(application.generator);
    application_span_ = application.span;
    application_unit_ = application.unit;
    current_target_ = target_def;
    current_generator_ = application.generator;
    current_generator_unit_ = generator_def.unit;
    current_generator_span_ = generator_item.span;
    current_generator_name_ = std::format(
        "{}.{}",
        interner_.resolve(package.modules[generator_def.module].path),
        interner_.resolve(generator_def.name)
    );
    current_target_name_ = std::format(
        "{}.{}",
        interner_.resolve(package.modules[target_data.module].path),
        interner_.resolve(target_data.name)
    );
    steps_ = 0;
    declarations_used_ = 0;
    active_inputs_.clear();
    locals_.clear();
    locals_[0] = Value{.kind = Value::Kind::TypeInfo, .type = target};
    const std::uint32_t previous_unit = current_unit_;
    const front::ItemId previous_item = current_item_;
    current_unit_ = generator_def.unit;
    current_item_ = generator_def.item;
    failed_ = false;

    std::vector<std::string> base_dependencies;
    const std::string generator_module =
        std::string(interner_.resolve(package.modules[generator_def.module].path));
    const std::string target_module =
        std::string(interner_.resolve(package.modules[target_data.module].path));
    base_dependencies.push_back(
        std::format(
            "meta-api 1\ngenerator {}.{}\n{}",
            generator_module,
            interner_.resolve(generator_def.name),
            source_slice(generator_def.unit, generator_item.span)
        )
    );
    for (const sema::DefId ancestor : application.ancestors) {
        if (!ancestor.valid() || ancestor.value >= package.defs.size()) {
            continue;
        }
        const sema::Def& ancestor_def = package.defs[ancestor];
        if (!ancestor_def.item.valid() || ancestor_def.unit >= asts_.size()) {
            continue;
        }
        const std::string ancestor_module = ancestor_def.module.value < package.modules.size()
            ? std::string(interner_.resolve(package.modules[ancestor_def.module].path))
            : std::string("builtin");
        base_dependencies.push_back(
            std::format(
                "ancestor {}.{}\n{}",
                ancestor_module,
                interner_.resolve(ancestor_def.name),
                source_slice(
                    ancestor_def.unit,
                    package.ast(ancestor_def.unit).items[ancestor_def.item].span
                )
            )
        );
    }
    base_dependencies.push_back(
        std::format(
            "target {}.{}\n{}\nmetadata\n{}",
            target_module,
            interner_.resolve(target_data.name),
            source_slice(
                target_data.unit,
                package.ast(target_data.unit).items[target_data.item].span
            ),
            describe_metadata_entries(target_def.value)
        )
    );
    if (const sema::AdtInfo* seeded_info = typed_.adts.find(target_def)) {
        if (seeded_info->is_enum) {
            for (const sema::VariantInfo& variant : typed_.adts.variants_of(*seeded_info)) {
                for (const sema::Payload& payload : typed_.adts.payload(variant)) {
                    if (const TypeHandlePtr field_type = type_from_ref(payload.type)) {
                        base_dependencies.push_back(
                            "reflected " + describe_type_dependency(field_type, 1)
                        );
                    }
                }
            }
        } else {
            for (const sema::Payload& payload : typed_.adts.fields(*seeded_info)) {
                if (const TypeHandlePtr field_type = type_from_ref(payload.type)) {
                    base_dependencies.push_back(
                        "reflected " + describe_type_dependency(field_type, 1)
                    );
                }
            }
        }
    }
    const Flow flow = eval_expr(generator_def.unit, generator_fn->body, 0);
    const bool ok = !failed_ && flow.kind != Flow::Kind::Fail;

    current_unit_ = previous_unit;
    current_item_ = previous_item;
    locals_.clear();

    if (!ok) {
        emitted_.resize(emitted_mark);
        shape_hooks_.resize(hook_mark);
        dependencies_.resize(dependency_mark);
        active_inputs_.clear();
        reflection_log_ = previous_log;
        generator_stack_ = std::move(previous_stack);
        current_generator_ = previous_generator;
        current_generator_unit_ = previous_generator_unit;
        current_generator_span_ = previous_generator_span;
        current_generator_name_ = std::move(previous_generator_name);
        current_target_name_ = std::move(previous_target_name);
        if (!failed_) {
            diagnostics_.error(
                meta_generator_error,
                files_[application.unit],
                application.span,
                "generator evaluation failed"
            );
        }
        return false;
    }
    base_dependencies
        .insert(base_dependencies.end(), reflection_log_.begin(), reflection_log_.end());
    std::ranges::sort(base_dependencies);
    base_dependencies.erase(
        std::unique(base_dependencies.begin(), base_dependencies.end()),
        base_dependencies.end()
    );
    std::string material;
    for (const std::string& entry : base_dependencies) {
        material += entry;
        material += "\n--\n";
    }
    std::ranges::sort(
        active_inputs_,
        [](const DependencyInput& left, const DependencyInput& right) {
            if (left.unit != right.unit) {
                return left.unit < right.unit;
            }
            if (left.span.start != right.span.start) {
                return left.span.start < right.span.start;
            }
            return left.span.end < right.span.end;
        }
    );
    active_inputs_.erase(
        std::unique(
            active_inputs_.begin(),
            active_inputs_.end(),
            [](const DependencyInput& left, const DependencyInput& right) {
                return left.unit == right.unit && left.span.start == right.span.start &&
                    left.span.end == right.span.end;
            }
        ),
        active_inputs_.end()
    );
    dependencies_.push_back(
        MetaDependency{
            .unit = target_data.unit,
            .material = std::move(material),
            .inputs = std::move(active_inputs_),
        }
    );
    active_inputs_.clear();
    reflection_log_ = previous_log;
    generator_stack_ = std::move(previous_stack);
    current_generator_ = previous_generator;
    current_generator_unit_ = previous_generator_unit;
    current_generator_span_ = previous_generator_span;
    current_generator_name_ = std::move(previous_generator_name);
    current_target_name_ = std::move(previous_target_name);
    return true;
}

bool Expander::type_satisfies_interface(sema::TypeRef type, sema::DefId iface) const {
    const sema::TypeNode node = typed_.types.node(type);
    switch (node.kind) {
    case sema::TypeKind::Error:
    case sema::TypeKind::Infer:
    case sema::TypeKind::SelfParam:
        return true;
    case sema::TypeKind::Param: {
        const sema::Package& package = resolved_.package;
        if (node.b >= package.units.size()) {
            return false;
        }
        const front::Ast& ast = package.ast(node.b);
        const front::List<front::GenericParam> one{.start = node.a, .count = 1};
        const front::GenericParam& param = ast.generic_params[one][0];
        for (const front::TypeId bound : ast.type_lists[param.bounds]) {
            const sema::Resolution& resolution = resolved_.units[node.b].of(bound);
            if (resolution.kind != sema::ResKind::Item &&
                resolution.kind != sema::ResKind::Builtin) {
                continue;
            }
            if (resolution.id == iface.value) {
                return true;
            }
        }
        return false;
    }
    case sema::TypeKind::Adt: {
        const sema::DefId def = typed_.types.adt_def(type);
        if (typed_.sigs.conforms(def, iface)) {
            return true;
        }
        return typed_.sigs.conforms(def, iface);
    }
    case sema::TypeKind::Distinct:
        return type_satisfies_interface(sema::TypeRef{node.b}, iface);
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut: {
        const std::string_view iface_name = interner_.resolve(resolved_.package.defs[iface].name);
        if (iface_name == "Copy" || iface_name == "Eq") {
            return type_satisfies_interface(sema::TypeRef{node.a}, iface);
        }
        return true;
    }
    default:
        return primitive_satisfies_interface(node.kind, iface);
    }
}

bool Expander::primitive_satisfies_interface(sema::TypeKind kind, sema::DefId iface) const {
    const std::string_view name = interner_.resolve(resolved_.package.defs[iface].name);
    if (name == "Copy") {
        return kind != sema::TypeKind::String && kind != sema::TypeKind::Never &&
            kind != sema::TypeKind::RefMut && kind != sema::TypeKind::SliceMut &&
            kind != sema::TypeKind::Closure && kind != sema::TypeKind::FnOnce;
    }
    if (name == "Eq") {
        return kind != sema::TypeKind::Void && kind != sema::TypeKind::Never &&
            kind != sema::TypeKind::String;
    }
    return true;
}

TypeHandlePtr Expander::type_from_def(sema::DefId def) {
    const sema::AdtInfo* info = typed_.adts.find(def);
    if (info == nullptr) {
        return nullptr;
    }
    std::vector<sema::TypeRef> args;
    args.reserve(info->param_count);
    for (std::uint32_t i = 0; i < info->param_count; ++i) {
        args.push_back(typed_.types.param(info->unit, info->param_base + i));
    }
    const sema::TypeRef type = typed_.types.adt(def, args);
    return std::make_shared<TypeHandle>(
        TypeHandle{.kind = TypeHandle::Kind::Sema, .type = type, .def = def}
    );
}

TypeHandlePtr Expander::type_from_ast(std::uint32_t unit, front::TypeId id) {
    if (!id.valid() || unit >= typed_.units.size()) {
        return nullptr;
    }
    const sema::TypeRef lowered = typed_.units[unit].ast_types[id.value];
    if (lowered.valid() && typed_.types.kind(lowered) != sema::TypeKind::Error) {
        return type_from_ref(lowered);
    }

    const front::Ast& ast = asts_[unit];
    if (const auto* path = std::get_if<front::PathType>(&ast.types[id].data)) {
        const auto segments = ast.symbol_lists[path->segments];
        if (!segments.empty()) {
            const sema::DefId def = resolved_.package.find_type_def(unit, id);
            if (def.valid()) {
                const sema::Def& data = resolved_.package.defs[def];
                if (data.kind == sema::DefKind::Interface ||
                    typed_.prelude.interface_of(def) != sema::InterfaceClass::None) {
                    return std::make_shared<TypeHandle>(
                        TypeHandle{.kind = TypeHandle::Kind::Interface, .def = def}
                    );
                }
                return type_from_def(def);
            }
        }
    }
    return nullptr;
}

TypeHandlePtr Expander::type_from_ref(sema::TypeRef type) const {
    if (!type.valid()) {
        return nullptr;
    }
    const sema::TypeKind kind = typed_.types.kind(type);
    if (kind == sema::TypeKind::Adt) {
        return std::make_shared<TypeHandle>(TypeHandle{
            .kind = TypeHandle::Kind::Sema,
            .type = type,
            .def = typed_.types.adt_def(type),
        });
    }
    return std::make_shared<TypeHandle>(TypeHandle{.kind = TypeHandle::Kind::Sema, .type = type});
}

std::string Expander::type_name_of(sema::TypeRef type) const {
    const sema::TypeNode node = typed_.types.node(type);
    if (node.kind == sema::TypeKind::Adt) {
        const sema::DefId def = typed_.types.adt_def(type);
        return std::string(interner_.resolve(resolved_.package.defs[def].name));
    }
    return sema::type_name(typed_, resolved_.package, interner_, type);
}

std::string Expander::type_label(const TypeHandlePtr& type) const {
    if (!type) {
        return "<unknown>";
    }
    switch (type->kind) {
    case TypeHandle::Kind::Sema:
        return type_name_of(type->type);
    case TypeHandle::Kind::Interface:
        return std::string(interner_.resolve(resolved_.package.defs[type->def].name));
    case TypeHandle::Kind::Ref:
        return "&" + type_label(type->inner);
    }
    return "<unknown>";
}

bool Expander::require_interface(const TypeHandlePtr& type, sema::DefId iface, base::Span span) {
    if (!type) {
        return true;
    }
    if (type->kind == TypeHandle::Kind::Sema && type_satisfies_interface(type->type, iface)) {
        return true;
    }
    if (type->kind == TypeHandle::Kind::Ref && type->inner) {
        return require_interface(type->inner, iface, span);
    }
    diagnostics_.error(
        meta_type_error,
        files_[application_unit_],
        span,
        std::format(
            "type `{}` does not satisfy `{}`",
            type_label(type),
            interner_.resolve(resolved_.package.defs[iface].name)
        )
    );
    failed_ = true;
    return false;
}

void Expander::budget_error(std::uint32_t unit, base::Span span, std::string message) {
    diagnostics_.error(meta_budget_error, files_[unit], span, std::move(message));
    failed_ = true;
}

bool Expander::reserve_declaration(std::uint32_t unit, base::Span span) {
    if (declarations_used_ >= max_generator_declarations) {
        budget_error(
            unit,
            span,
            std::format(
                "generator declaration budget exceeded (limit {})",
                max_generator_declarations
            )
        );
        return false;
    }
    ++declarations_used_;
    return true;
}

void Expander::record_generated(
    std::uint32_t unit,
    sema::DefId target,
    sema::DefId generator,
    std::uint32_t application_unit,
    base::Span application_span,
    std::uint32_t generator_unit,
    base::Span generator_span,
    std::string text
) {
    const auto qualified = [&](sema::DefId def) -> std::string {
        if (!def.valid() || def.value >= resolved_.package.defs.size()) {
            return {};
        }
        const sema::Def& data = resolved_.package.defs[def];
        const std::string module = data.module.value < resolved_.package.modules.size()
            ? std::string(interner_.resolve(resolved_.package.modules[data.module].path))
            : std::string("builtin");
        return module + "." + std::string(interner_.resolve(data.name));
    };
    declarations_.push_back(
        GeneratedDeclaration{
            .target_unit = unit,
            .target = target,
            .generator = generator,
            .target_name = qualified(target),
            .generator_name = qualified(generator),
            .application_unit = application_unit,
            .application_span = application_span,
            .generator_unit = generator_unit,
            .generator_span = generator_span,
            .text = std::move(text),
        }
    );
}

std::string Expander::source_slice(std::uint32_t unit, base::Span span) {
    const sema::Package& package = resolved_.package;
    if (unit >= package.units.size()) {
        return {};
    }
    const std::string text(sources_.file(package.units[unit].file).slice(span));
    if (!text.empty()) {
        active_inputs_.push_back(DependencyInput{.unit = unit, .span = span});
    }
    return text;
}

std::string Expander::describe_metadata_entries(std::uint32_t def) {
    std::string out;
    for (const auto& [key, entries] : metadata_) {
        if (key.def != def) {
            continue;
        }
        out += "field ";
        out += std::to_string(key.field);
        out += "\n";
        for (const MetadataEntry& entry : entries) {
            out += entry.name;
            for (const AttributeValue& value : entry.values) {
                out += " ";
                if (value.name.value != 0) {
                    out += interner_.resolve(value.name);
                }
                out += "=";
                if (value.has_text) {
                    out += "s:";
                    out += value.text;
                } else if (value.has_boolean) {
                    out += value.boolean ? "b:1" : "b:0";
                } else if (value.has_integer) {
                    out += "i:";
                    out += std::to_string(value.integer);
                }
            }
            out += "\n";
            if (entry.declaration.valid() &&
                entry.declaration.value < resolved_.package.defs.size()) {
                const sema::Def& declaration = resolved_.package.defs[entry.declaration];
                if (declaration.item.valid() && declaration.unit < asts_.size()) {
                    out += "declaration\n";
                    out += source_slice(
                        declaration.unit,
                        resolved_.package.ast(declaration.unit).items[declaration.item].span
                    );
                    out += "\n";
                }
            }
        }
    }
    return out;
}

std::string Expander::describe_type_dependency(const TypeHandlePtr& type, std::size_t depth) {
    if (!type) {
        return "<unknown>";
    }
    if (type->kind == TypeHandle::Kind::Ref) {
        return "&" + describe_type_dependency(type->inner, depth + 1);
    }
    if (type->kind == TypeHandle::Kind::Interface) {
        if (!type->def.valid() || type->def.value >= resolved_.package.defs.size()) {
            return "interface <unknown>";
        }
        const sema::Def& def = resolved_.package.defs[type->def];
        const std::string module = def.module.value < resolved_.package.modules.size()
            ? std::string(interner_.resolve(resolved_.package.modules[def.module].path))
            : std::string("builtin");
        std::string out = "interface " + module + "." + std::string(interner_.resolve(def.name));
        if (depth <= 2 && def.item.valid() && def.unit < resolved_.package.units.size()) {
            out += "\n";
            out += source_slice(def.unit, resolved_.package.ast(def.unit).items[def.item].span);
        }
        return out;
    }
    const std::string label = type_label(type);
    const sema::TypeNode node = typed_.types.node(type->type);
    if (node.kind != sema::TypeKind::Adt) {
        return "type " + label;
    }
    const sema::DefId def = typed_.types.adt_def(type->type);
    if (!def.valid() || def.value >= resolved_.package.defs.size()) {
        return "type " + label;
    }
    const sema::Def& data = resolved_.package.defs[def];
    const std::string module = data.module.value < resolved_.package.modules.size()
        ? std::string(interner_.resolve(resolved_.package.modules[data.module].path))
        : std::string("builtin");
    std::string out = "type " + module + "." + label;
    if (depth <= 2) {
        if (data.item.valid() && data.unit < resolved_.package.units.size()) {
            out += "\n";
            out += source_slice(data.unit, resolved_.package.ast(data.unit).items[data.item].span);
        }
        out += "\nmetadata\n";
        out += describe_metadata_entries(def.value);
    }
    if (depth < 4) {
        for (const sema::TypeRef arg : typed_.types.args(type->type)) {
            if (const TypeHandlePtr inner = type_from_ref(arg)) {
                out += "\narg ";
                out += describe_type_dependency(inner, depth + 1);
            }
        }
    }
    return out;
}

std::string Expander::describe_function_dependency(sema::DefId def) {
    if (!def.valid() || def.value >= resolved_.package.defs.size()) {
        return "function <unknown>";
    }
    const sema::Def& data = resolved_.package.defs[def];
    const std::string module = data.module.value < resolved_.package.modules.size()
        ? std::string(interner_.resolve(resolved_.package.modules[data.module].path))
        : std::string("builtin");
    std::string out = "function " + module + "." + std::string(interner_.resolve(data.name));
    if (data.item.valid() && data.unit < resolved_.package.units.size()) {
        out += "\n";
        out += source_slice(data.unit, resolved_.package.ast(data.unit).items[data.item].span);
    }
    return out;
}

sema::DefId Expander::meta_interface_def(std::string_view name) const {
    const sema::Package& package = resolved_.package;
    const base::Symbol wanted = interner_.intern(name);
    for (std::uint32_t index = 0; index < package.defs.size(); ++index) {
        const sema::DefId def{index};
        const sema::Def& data = package.defs[def];
        if (data.kind != sema::DefKind::Interface || data.name != wanted || !data.item.valid()) {
            continue;
        }
        if (interner_.resolve(package.modules[data.module].path) != "std.meta") {
            continue;
        }
        return def;
    }
    return {};
}

TypeHandlePtr Expander::meta_interface(std::string_view name) const {
    const sema::DefId def = meta_interface_def(name);
    if (!def.valid()) {
        return nullptr;
    }
    return std::make_shared<TypeHandle>(
        TypeHandle{.kind = TypeHandle::Kind::Interface, .def = def}
    );
}

ExpansionResult expand(
    std::vector<front::Ast>& asts,
    const std::vector<base::FileId>& files,
    const sema::Resolved& resolved,
    sema::Typed& typed,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    std::span<const std::uint8_t> preexpanded
) {
    Expander expander(asts, files, resolved, typed, sources, interner, diagnostics, preexpanded);
    return expander.expand();
}

} // namespace mosaic::meta
