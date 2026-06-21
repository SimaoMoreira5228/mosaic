#include "build/type_hash.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "project/package/digest.hpp"
#include "run/pipeline.hpp"
#include "types/core/typed.hpp"

namespace mosaic::driver {

namespace {

void append_field(std::string& out, std::string_view label, std::string_view value) {
    out += label;
    out += ':';
    out += std::to_string(value.size());
    out += ':';
    out += value;
    out += '\n';
}

std::string canonical_layout(
    const sema::Typed& typed,
    const sema::Package& package,
    const base::Interner& interner,
    const sema::AdtInfo& info
) {
    std::string text;
    append_field(text, "kind", info.is_union ? "union" : (info.is_enum ? "enum" : "struct"));
    append_field(text, "repr", info.repr_c ? "C" : "");
    append_field(text, "packed", info.packed ? "1" : "");
    append_field(text, "align", std::to_string(info.align));

    if (info.is_enum) {
        append_field(text, "tag", std::to_string(static_cast<unsigned>(info.tag)));
        for (const sema::VariantInfo& variant : typed.adts.variants_of(info)) {
            append_field(text, "variant", interner.resolve(variant.name));
            for (const sema::Payload& payload : typed.adts.payload(variant)) {
                append_field(
                    text,
                    "payload",
                    sema::type_name(typed, package, interner, payload.type)
                );
            }
        }
        return text;
    }

    for (const sema::Payload& field : typed.adts.fields(info)) {
        append_field(text, "field", interner.resolve(field.name));
        append_field(text, "type", sema::type_name(typed, package, interner, field.type));
    }
    return text;
}

std::string hash_text(std::string_view text) {
    return sha256_hex(std::as_bytes(std::span(text)));
}

std::string key_of(const TypeLayoutHash& entry) {
    return entry.module + '\x1f' + entry.type;
}

}

std::vector<TypeLayoutHash> layout_hashes(const Compilation& compilation) {
    const sema::Package& package = compilation.resolved.package;
    const sema::Typed& typed = compilation.typed;

    std::vector<TypeLayoutHash> layouts;
    for (const sema::AdtInfo& info : typed.adts.all()) {
        if (info.unit == sema::builtin_unit || !info.def.valid()) {
            continue;
        }

        const sema::Def& def = package.defs[info.def];
        if (def.module.value >= package.modules.size()) {
            continue;
        }

        const sema::ModuleInfo& module = package.modules[def.module];
        layouts.push_back(
            TypeLayoutHash{
                .module = std::string(compilation.interner.resolve(module.path)),
                .type = std::string(compilation.interner.resolve(def.name)),
                .hash = hash_text(canonical_layout(typed, package, compilation.interner, info)),
                .reloadable = module.reloadable,
            }
        );
    }

    std::ranges::sort(layouts, [](const TypeLayoutHash& left, const TypeLayoutHash& right) {
        return std::pair(left.module, left.type) < std::pair(right.module, right.type);
    });
    return layouts;
}

std::vector<std::string>
changed_layouts(std::span<const TypeLayoutHash> before, std::span<const TypeLayoutHash> after) {
    std::map<std::string, const TypeLayoutHash*> previous;
    for (const TypeLayoutHash& entry : before) {
        previous.emplace(key_of(entry), &entry);
    }

    std::vector<std::string> messages;
    std::map<std::string, const TypeLayoutHash*> current;
    for (const TypeLayoutHash& entry : after) {
        current.emplace(key_of(entry), &entry);

        const auto found = previous.find(key_of(entry));
        if (found == previous.end()) {
            continue;
        }
        if (found->second->hash != entry.hash) {
            messages.push_back(
                std::format("type `{}` in module `{}` changed layout", entry.type, entry.module)
            );
        }
    }

    for (const auto& [key, entry] : previous) {
        if (current.contains(key)) {
            continue;
        }
        messages.push_back(
            std::format("type `{}` in module `{}` was removed", entry->type, entry->module)
        );
    }

    std::ranges::sort(messages);
    return messages;
}

}
