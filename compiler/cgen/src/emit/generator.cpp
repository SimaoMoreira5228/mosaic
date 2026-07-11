#include "emit/generator.hpp"

#include <algorithm>
#include <map>
#include <utility>

#include "abi/symbol.hpp"
#include "runtime/runtime.hpp"

namespace mosaic::cgen {

Generator::Generator(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    bool tests
) :
    mir_(mir), env_(env), sources_(sources), options_(options), tests_(tests),
    layouts_(types_, env.typed), ctypes_(types_, layouts_, env),
    abi_(types_, layouts_, ctypes_, env) {
}

void Generator::fail(std::string_view code, std::string message) {
    if (failed_) {
        return;
    }

    failed_ = true;
    error_ = Error{.code = std::string(code), .message = std::move(message)};
}

void Generator::index_bodies() {
    by_def_.assign(env_.package.defs.size(), no_body);
    accessor_of_.assign(mir_.bodies.size(), 0);

    std::uint32_t constants = 0;
    for (std::uint32_t index = 0; index < mir_.bodies.size(); ++index) {
        const mir::Body& body = mir_.bodies[index];

        if (body.kind == mir::BodyKind::Closure) {
            if (body.closure >= by_closure_.size()) {
                by_closure_.resize(body.closure + 1, no_body);
            }
            by_closure_[body.closure] = index;
        } else if (body.kind != mir::BodyKind::Test && body.def.valid()) {
            by_def_[body.def.value] = index;
        }

        first_constant_.push_back(constants);
        constants += static_cast<std::uint32_t>(body.constants.size());
    }

    string_of_.assign(constants, 0);
}

bool Generator::enqueue_roots() {
    if (tests_) {
        for (std::uint32_t index = 0; index < mir_.bodies.size(); ++index) {
            const mir::Body& body = mir_.bodies[index];
            if (body.kind != mir::BodyKind::Test) {
                continue;
            }

            const std::uint32_t id = instance(index, {});
            test_cases_.push_back(
                TestCase{
                    .instance = id,
                    .module = module_path(body.unit),
                    .name = std::string(env_.interner.resolve(body.name)),
                }
            );
        }

        std::ranges::sort(test_cases_, [](const TestCase& left, const TestCase& right) {
            return std::pair(left.module, left.name) < std::pair(right.module, right.name);
        });
        return true;
    }

    for (std::uint32_t index = 0; index < env_.package.defs.size(); ++index) {
        const sema::DefId def{index};
        const sema::FnSig* sig = env_.typed.sigs.fn(def);
        if (sig == nullptr || sig->export_name.empty()) {
            continue;
        }
        if (index >= by_def_.size() || by_def_[index] == no_body) {
            fail(
                "E-CGEN-EXPORT",
                "the exported function `" + sig->export_name + "` has no body to call"
            );
            return false;
        }
        static_cast<void>(instance(by_def_[index], {}));
    }

    for (std::uint32_t index = 0; index < env_.package.defs.size(); ++index) {
        const sema::DefId def{index};
        const sema::FnSig* sig = env_.typed.sigs.fn(def);
        if (sig == nullptr || !sig->used || !sig->has_body || sig->generics.count != 0) {
            continue;
        }

        const sema::Def& data = env_.package.defs[def];
        if (data.kind != sema::DefKind::Fn || data.parent.valid()) {
            continue;
        }
        if (index >= by_def_.size() || by_def_[index] == no_body) {
            continue;
        }
        static_cast<void>(instance(by_def_[index], {}));
    }

    const auto main_name = env_.interner.find("main");
    std::uint32_t main_body = no_body;

    for (std::uint32_t index = 0; main_name && index < mir_.bodies.size(); ++index) {
        const mir::Body& body = mir_.bodies[index];
        const bool top_level = body.kind == mir::BodyKind::Function && body.def.valid() &&
            !env_.package.defs[body.def].parent.valid() &&
            env_.package.defs[body.def].kind == sema::DefKind::Fn;

        if (top_level && body.name == *main_name) {
            main_body = index;
            break;
        }
    }

    if (options_.library) {
        for (std::uint32_t index = 0; index < mir_.bodies.size(); ++index) {
            const mir::Body& body = mir_.bodies[index];
            if (body.kind != mir::BodyKind::Function) {
                continue;
            }

            const bool concrete =
                std::ranges::all_of(body.locals, [&](const mir::LocalDecl& local) {
                    return convert(body, local.type, {}).valid();
                });
            if (concrete) {
                static_cast<void>(instance(index, {}));
            }
        }
        return true;
    }

    if (main_body == no_body) {
        fail("E-CGEN-NO-MAIN", "the package has no `main` function to emit");
        return false;
    }

    if (mir_.bodies[main_body].arg_count != 0) {
        fail("E-CGEN-MAIN-SIGNATURE", "`main` must not take parameters");
        return false;
    }

    static_cast<void>(instance(main_body, {}));
    entry_body_ = main_body;
    return true;
}

bool Generator::prepare() {
    index_bodies();
    used_globals_.assign(env_.package.defs.size(), 0);

    if (!enqueue_roots()) {
        return false;
    }

    for (std::uint32_t id = 0; id < instances_.size() && !failed_; ++id) {
        emit_instance(id);
    }

    if (!failed_) {
        emit_exports();
    }

    if (!failed_ && entry_body_ != no_body) {
        emit_entry(entry_body_);
    }

    for (std::uint32_t index = 0; index < env_.package.defs.size(); ++index) {
        const sema::DefId def{index};
        if (index >= used_globals_.size() || used_globals_[index] == 0) {
            continue;
        }

        const sema::FnSig* sig = env_.typed.sigs.fn(def);
        if (sig != nullptr && sig->is_c_global && is_c_function(def)) {
            write_global(globals_, def);
        }
    }

    const sema::AdtInfo* state = state_adt();
    if (state != nullptr) {
        state_type_ = types_.make(sema::TypeKind::Adt, state->def.value, {});
        static_cast<void>(ctypes_.name(state_type_));
    }

    ctypes_.define_all();
    abi_.define_types();
    if (!failed_ && ctypes_.failed()) {
        fail("E-CGEN-TYPE", "a type has no concrete C representation");
    }
    if (!failed_) {
        emit_state_abi();
    }

    return !failed_;
}

std::expected<void, Error> Generator::run(std::string& out) {
    if (!prepare()) {
        return std::unexpected(error_);
    }

    assemble(out);
    return {};
}

std::expected<void, Error> Generator::run(SplitC& out) {
    if (!prepare()) {
        return std::unexpected(error_);
    }

    assemble_split(out);
    return {};
}

RType Generator::convert(
    const mir::Body& body,
    sema::TypeRef type,
    std::span<const SubstEntry> subst
) {
    return types_.convert(body.types, type, subst);
}

std::string_view Generator::instance_name(std::uint32_t id) const {
    const Instance& inst = instances_[id];
    return std::string_view(names_).substr(inst.name, inst.name_length);
}

std::uint32_t Generator::instance(std::uint32_t body_index, std::span<const SubstEntry> subst) {
    std::uint64_t hash = IdTable::mix(IdTable::seed, body_index);
    for (const SubstEntry& entry : subst) {
        hash = IdTable::mix(hash, entry.unit);
        hash = IdTable::mix(hash, entry.index);
        hash = IdTable::mix(hash, entry.type.value);
    }

    const std::uint32_t known = instance_table_.find(hash, [&](std::uint32_t id) {
        const Instance& inst = instances_[id];
        const std::span<const SubstEntry> have =
            std::span<const SubstEntry>(substs_).subspan(inst.first, inst.count);
        return inst.body == body_index && std::ranges::equal(have, subst);
    });
    if (known != IdTable::none) {
        return known;
    }

    const std::uint32_t id = instance_table_.add(hash);
    const mir::Body& body = mir_.bodies[body_index];

    Instance inst{
        .body = body_index,
        .first = static_cast<std::uint32_t>(substs_.size()),
        .count = static_cast<std::uint32_t>(subst.size()),
        .name = static_cast<std::uint32_t>(names_.size()),
    };
    substs_.insert(substs_.end(), subst.begin(), subst.end());

    std::string module;
    if (body.unit < env_.package.unit_modules.size()) {
        const sema::ModuleId module_id = env_.package.unit_modules[body.unit];
        if (module_id.value < env_.package.modules.size()) {
            module = std::string(env_.interner.resolve(env_.package.modules[module_id].path));
        }
    }
    if (module.empty()) {
        module = "internal";
    }

    std::uint64_t signature_hash = IdTable::seed;
    for (const char character : module) {
        signature_hash = IdTable::mix(
            signature_hash,
            static_cast<std::uint64_t>(static_cast<unsigned char>(character))
        );
    }
    signature_hash = IdTable::mix(signature_hash, static_cast<std::uint64_t>(body.kind));
    signature_hash = IdTable::mix(signature_hash, body.closure);
    const auto mix_signature = [&](sema::TypeRef type) {
        const RType converted = convert(body, type, {});
        if (!converted.valid()) {
            signature_hash = IdTable::mix(signature_hash, body_index);
            return;
        }
        for (const char character : ctypes_.name(converted)) {
            signature_hash = IdTable::mix(
                signature_hash,
                static_cast<std::uint64_t>(static_cast<unsigned char>(character))
            );
        }
        signature_hash = IdTable::mix(signature_hash, 0xffU);
    };

    if (!body.locals.empty()) {
        mix_signature(body.locals[0].type);
    }
    for (std::uint32_t local = 1; local <= body.arg_count; ++local) {
        mix_signature(body.locals[local].type);
    }

    std::uint64_t subst_hash = IdTable::seed;
    for (const SubstEntry& entry : subst) {
        subst_hash = IdTable::mix(subst_hash, entry.unit);
        subst_hash = IdTable::mix(subst_hash, entry.index);
        subst_hash = IdTable::mix(subst_hash, entry.type.value);
    }

    std::string base = mangle_function_symbol(
        module,
        env_.interner.resolve(body.name),
        signature_hash,
        subst_hash
    );

    while (true) {
        const auto [entry, inserted] = symbol_bodies_.try_emplace(base, body_index);
        if (inserted || entry->second == body_index) {
            break;
        }
        base += '_';
        base += std::to_string(body_index);
    }

    names_ += base;
    inst.name_length = static_cast<std::uint32_t>(base.size());
    instances_.push_back(inst);

    write_signature(protos_, id, false);
    protos_ << ";\n";
    return id;
}

void Generator::write_global(Buffer& out, sema::DefId def) {
    const sema::FnSig* sig = env_.typed.sigs.fn(def);
    if (sig == nullptr) {
        return;
    }

    if (!env_.typed.types.args(sig->type).empty()) {
        return;
    }

    const RType result = types_.convert(env_.typed.types, env_.typed.types.ret(sig->type), {});
    if (!result.valid() || types_.kind(result) != sema::TypeKind::Raw) {
        return;
    }

    const RType inner = types_.inner(result);
    const sema::TypeKind kind = types_.kind(inner);
    if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never ||
        kind == sema::TypeKind::Fn) {
        return;
    }

    const std::string type(ctypes_.name(inner));
    const std::string_view name = sig->c_symbol.empty()
        ? env_.interner.resolve(env_.package.defs[def].name)
        : std::string_view(sig->c_symbol);

    accessor_decls_ << type << "* mo_global_" << def.value << "(void);\n";
    out << type << "* mo_global_" << def.value << "(void) {\n    return (" << type << "*)&" << name
        << ";\n}\n";
}

void Generator::write_signature(Buffer& out, std::uint32_t id, bool named) {
    const Instance inst = instances_[id];
    const mir::Body& body = mir_.bodies[inst.body];
    const std::vector<SubstEntry> entries(
        substs_.begin() + inst.first,
        substs_.begin() + inst.first + inst.count
    );

    const RType result = convert(body, body.locals[0].type, entries);
    if (!result.valid()) {
        fail("E-CGEN-TYPE", "the return type of a function has no concrete type");
        return;
    }

    const sema::TypeKind result_kind = types_.kind(result);
    const bool unit = result_kind == sema::TypeKind::Void || result_kind == sema::TypeKind::Never;
    out << (unit ? std::string_view("void") : ctypes_.name(result)) << ' ' << instance_name(id)
        << '(';
    for (std::uint32_t i = 1; i <= body.arg_count; ++i) {
        const RType type = convert(body, body.locals[i].type, entries);
        if (!type.valid()) {
            fail("E-CGEN-TYPE", "a parameter of a function has no concrete type");
            return;
        }

        out << (i == 1 ? "" : ", ") << ctypes_.name(type);
        if (named) {
            out << " l" << i;
        }
    }
    out << (body.arg_count == 0 ? "void)" : ")");
}

std::uint32_t Generator::const_accessor(std::uint32_t body_index) {
    if (accessor_of_[body_index] != 0) {
        return accessor_of_[body_index] - 1;
    }

    const std::uint32_t id = accessors_++;
    accessor_of_[body_index] = id + 1;

    const std::uint32_t producer = instance(body_index, {});
    const mir::Body& body = mir_.bodies[body_index];
    const RType type = convert(body, body.locals[0].type, {});
    const std::string type_name(ctypes_.name(type));

    data_ << "static " << type_name << " mo_cv" << id << ";\nstatic uint8_t mo_cd" << id << ";\n";
    accessor_decls_ << type_name << "* mo_cg" << id << "(void);\n";
    data_ << type_name << "* mo_cg" << id << "(void) {\n    if (!mo_cd" << id
          << ") {\n        mo_cv" << id << " = " << instance_name(producer) << "();\n        mo_cd"
          << id << " = 1;\n    }\n    return &mo_cv" << id << ";\n}\n";
    return id;
}

std::uint32_t Generator::string_static(std::uint32_t body_index, mir::ConstId id) {
    const std::uint32_t index = first_constant_[body_index] + id.value;
    if (string_of_[index] != 0) {
        return string_of_[index] - 1;
    }

    constexpr std::size_t literal_limit = 1500;

    const std::uint32_t number = strings_++;
    string_of_[index] = number + 1;

    const mir::Body& body = mir_.bodies[body_index];
    const std::string_view bytes = body.text_of(body.constant(id).text);

    data_decls_ << "extern uint8_t mo_s" << number << "[];\n";
    data_ << "uint8_t mo_s" << number << "[] = ";
    if (bytes.size() <= literal_limit) {
        data_.quoted(bytes);
    } else {
        data_ << "{ ";
        for (const char byte : bytes) {
            data_ << static_cast<unsigned>(static_cast<unsigned char>(byte)) << ", ";
        }
        data_ << "0 }";
    }
    data_ << ";\n";
    return number;
}

std::uint32_t Generator::location(base::Span span) {
    if (span.empty()) {
        return 0;
    }

    const base::Symbol function = frame_.body->name;
    const std::uint32_t unit = frame_.body->unit;

    std::uint64_t hash = IdTable::mix(IdTable::seed, unit);
    hash = IdTable::mix(hash, span.start);
    hash = IdTable::mix(hash, function.value);

    const std::uint32_t known = location_table_.find(hash, [&](std::uint32_t id) {
        const SourceLoc& have = locations_[id];
        return have.unit == unit && have.offset == span.start && have.function == function;
    });
    if (known != IdTable::none) {
        return known + 1;
    }

    const std::uint32_t id = location_table_.add(hash);
    locations_.push_back(SourceLoc{.unit = unit, .offset = span.start, .function = function});
    return id + 1;
}

void Generator::write_locations(Buffer& out) const {
    out << "static const mo_loc mo_locs[] = {\n    {\"?\", 0, 0, \"?\"},\n";

    for (const SourceLoc& where : locations_) {
        const base::SourceFile& file = sources_.file(env_.package.units[where.unit].file);
        const base::LineColumn position = file.line_column(where.offset);

        out << "    {";
        out.quoted(file.path());
        out << ", " << position.line << ", " << position.byte_column << ", ";
        out.quoted(env_.interner.resolve(where.function));
        out << "},\n";
    }
    out << "};\n";
}

void Generator::assemble_header(std::string& out) {
    Buffer numeric;
    runtime_numeric_decls(numeric, int_mask_);

    out += "#ifndef MOSAIC_SHARED_H\n#define MOSAIC_SHARED_H\n\n";
    if (!options_.includes.empty()) {
        out += "#if defined(__GNUC__) || defined(__clang__)\n"
               "#pragma GCC diagnostic push\n"
               "#pragma GCC diagnostic ignored \"-Wunused-variable\"\n"
               "#endif\n";
    }
    for (const std::string& include : options_.includes) {
        out += "#include \"";
        out += include;
        out += "\"\n";
    }
    if (!options_.includes.empty()) {
        out += "#if defined(__GNUC__) || defined(__clang__)\n"
               "#pragma GCC diagnostic pop\n"
               "#endif\n\n";
    }

    out += runtime_prelude();
    out += ctypes_.forwards().view();
    out += ctypes_.definitions().view();
    out += abi_.definitions().view();
    out += '\n';
    out += runtime_decls();
    out += runtime_print_decls();
    out += numeric.view();
    out += '\n';
    out += options_.accessor_decls;
    out += protos_.view();
    out += export_protos_.view();
    out += state_decls_.view();
    if (!protos_.view().empty() || !export_protos_.view().empty() || !state_decls_.view().empty()) {
        out += '\n';
    }
    out += data_decls_.view();
    out += accessor_decls_.view();
    out += '\n';
    out += "#endif\n";
}

void Generator::append_definitions(std::string& out) {
    Buffer locations;
    write_locations(locations);

    Buffer numeric;
    runtime_numeric(numeric, int_mask_);

    out += locations.view();
    out += runtime_core();
    out += numeric.view();
    out += runtime_print();
    out += '\n';
    out += data_.view();
    out += '\n';
    out += helpers_.view();
    out += globals_.view();
    out += state_defs_.view();

    if (!options_.layouts.empty()) {
        out += "\nconst char* const mo_type_layouts[][4] = {\n";
        for (const TypeLayout& layout : options_.layouts) {
            out += "    {\"";
            out += layout.module;
            out += "\", \"";
            out += layout.type;
            out += "\", \"";
            out += layout.hash;
            out += "\", \"";
            out += layout.reloadable ? "1" : "0";
            out += "\"},\n";
        }
        out += "};\n";
    }

    out += '\n';
    out += options_.accessors;
}

void Generator::assemble(std::string& out) {
    out.clear();
    assemble_header(out);
    out += '\n';
    append_definitions(out);
    if (tests_) {
        emit_test_runner(out);
    }
    out += functions_.view();
    out += exports_.view();
}

std::string Generator::module_path(std::uint32_t unit) const {
    if (unit >= env_.package.unit_modules.size()) {
        return "internal";
    }

    const sema::ModuleId module = env_.package.unit_modules[unit];
    if (module.value >= env_.package.modules.size()) {
        return "internal";
    }
    return std::string(env_.interner.resolve(env_.package.modules[module].path));
}

void Generator::assemble_split(SplitC& out) {
    out.header.clear();
    out.shared.clear();
    out.modules.clear();
    out.functions.clear();
    out.exports.clear();

    assemble_header(out.header);

    out.shared = "#include \"shared.h\"\n\n";
    append_definitions(out.shared);
    if (tests_) {
        emit_test_runner(out.shared);
    }

    if (!exports_.view().empty()) {
        out.exports = "#include \"shared.h\"\n\n";
        out.exports += exports_.view();
    }

    std::map<std::string, std::size_t> indexes;
    const std::string_view all = functions_.view();

    for (const ModuleRange& range : module_ranges_) {
        const std::string path = module_path(range.unit);
        const auto [entry, inserted] = indexes.try_emplace(path, out.modules.size());
        if (inserted) {
            out.modules.push_back(ModuleC{.path = path, .text = "#include \"shared.h\"\n\n"});
        }

        const std::string_view text = all.substr(range.start, range.end - range.start);
        out.modules[entry->second].text.append(text);

        out.functions.push_back(
            ModuleC{.path = range.name, .text = "#include \"shared.h\"\n\n" + std::string(text)}
        );
    }
}

bool Generator::build_subst(mir::List<mir::TypeArg> args) {
    call_subst_.clear();

    for (const mir::TypeArg& arg : frame_.body->type_args[args]) {
        const sema::TypeNode node = frame_.body->types.node(arg.param);
        if (node.kind != sema::TypeKind::Param) {
            continue;
        }

        const RType type = convert(*frame_.body, arg.type, frame_.subst);
        if (!type.valid()) {
            return false;
        }
        call_subst_.push_back(SubstEntry{.unit = node.b, .index = node.a, .type = type});
    }

    std::ranges::sort(call_subst_);
    return true;
}

bool Generator::is_c_function(sema::DefId def) const {
    if (!def.valid() || def.value >= env_.package.defs.size()) {
        return false;
    }

    const sema::Def& data = env_.package.defs[def];
    if (data.kind != sema::DefKind::Fn && data.kind != sema::DefKind::Method) {
        return false;
    }
    if (data.unit >= env_.package.unit_modules.size()) {
        return false;
    }

    const sema::FnSig* sig = env_.typed.sigs.fn(def);
    if (sig == nullptr || sig->has_body) {
        return false;
    }
    if (sig->is_extern_c) {
        return true;
    }

    const sema::ModuleId module = env_.package.unit_modules[data.unit];
    if (module.value >= env_.package.modules.size()) {
        return false;
    }
    return env_.package.modules[module].path.value != 0 &&
        env_.interner.resolve(env_.package.modules[module].path).starts_with("c.h");
}

void Generator::remap_method_subst(sema::DefId declared, sema::DefId found) {
    const sema::FnSig* from = env_.typed.sigs.fn(declared);
    const sema::FnSig* to = env_.typed.sigs.fn(found);
    if (from == nullptr || to == nullptr || from->generics.count == 0 || to->generics.count == 0) {
        return;
    }

    std::vector<SubstEntry> remapped;
    remapped.reserve(call_subst_.size());
    for (const SubstEntry& entry : call_subst_) {
        const bool inside = entry.unit == from->unit && entry.index >= from->generics.start &&
            entry.index < from->generics.start + from->generics.count;
        if (!inside) {
            remapped.push_back(entry);
            continue;
        }

        const std::uint32_t offset = entry.index - from->generics.start;
        if (offset < to->generics.count) {
            remapped.push_back(
                SubstEntry{
                    .unit = to->unit,
                    .index = to->generics.start + offset,
                    .type = entry.type,
                }
            );
        }
    }

    call_subst_ = std::move(remapped);
}

std::uint32_t Generator::resolve_method(sema::DefId def, RType receiver) {
    RType type = receiver;
    while (types_.kind(type) == sema::TypeKind::Ref ||
           types_.kind(type) == sema::TypeKind::RefMut) {
        type = types_.inner(type);
    }

    const sema::TypeKind kind = types_.kind(type);
    const sema::DefId head = kind == sema::TypeKind::Adt ? sema::DefId{types_.node(type).a}
                                                         : env_.typed.prelude.def_of(kind);
    if (!head.valid()) {
        return no_body;
    }

    const sema::Def& method = env_.package.defs[def];
    const sema::DefId found = env_.package.members.find(head, method.name);
    if (!found.valid() || found.value >= by_def_.size()) {
        return no_body;
    }

    remap_method_subst(def, found);
    return by_def_[found.value];
}

std::uint32_t Generator::drop_body(RType type) const {
    const auto name = env_.interner.find("drop");
    if (!name || types_.kind(type) != sema::TypeKind::Adt) {
        return no_body;
    }

    const sema::DefId found = env_.package.members.find(sema::DefId{types_.node(type).a}, *name);
    return found.valid() && found.value < by_def_.size() ? by_def_[found.value] : no_body;
}

std::expected<void, Error> emit_c(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    std::string& out
) {
    Generator generator(mir, env, sources, options);
    return generator.run(out);
}

std::expected<void, Error> emit_c_modules(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    SplitC& out
) {
    Generator generator(mir, env, sources, options);
    return generator.run(out);
}

std::expected<void, Error> emit_test_c_modules(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    SplitC& out
) {
    Generator generator(mir, env, sources, options, true);
    return generator.run(out);
}

}
