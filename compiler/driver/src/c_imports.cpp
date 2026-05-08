#include "c_imports.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "importer.hpp"
#include "parser/parser.hpp"
#include "project/digest.hpp"
#include "project/manifest.hpp"
#include "project/resolve.hpp"

namespace mosaic::driver {

namespace {

struct Request {
    base::FileId file;
    base::Span span;
    std::string header;
    std::string module;
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;
    std::string standard;
};

class ManifestCache {
  public:
    [[nodiscard]] const Manifest* find(const std::filesystem::path& source) {
        const std::optional<std::filesystem::path> path = find_project_manifest(source);
        if (!path) {
            return nullptr;
        }

        const std::string key = path->string();
        const auto [entry, inserted] = entries_.try_emplace(key);
        if (inserted) {
            std::string error;
            entry->second = load_manifest(*path, error);
        }
        return entry->second ? &*entry->second : nullptr;
    }

  private:
    std::unordered_map<std::string, std::optional<Manifest>> entries_;
};

void add_unique(std::vector<std::string>& values, std::set<std::string>& seen, std::string value) {
    if (value.empty() || !seen.insert(value).second) {
        return;
    }
    values.push_back(std::move(value));
}

const CLibrary*
select_library(const Manifest* manifest, std::string_view alias, const std::string& header) {
    if (manifest == nullptr) {
        return nullptr;
    }

    for (const CLibrary& library : manifest->c_libraries) {
        if (library.name == alias) {
            return &library;
        }
    }
    for (const CLibrary& library : manifest->c_libraries) {
        for (const std::string& entry : library.headers) {
            if (entry == header) {
                return &library;
            }
        }
    }
    return nullptr;
}

std::string config_identity(const CLibrary& library) {
    std::string identity = library.standard;
    identity += '\n';

    for (const std::string& define : library.defines) {
        identity += 'D';
        identity += define;
        identity += '\n';
    }
    for (const std::string& directory : library.include_dirs) {
        identity += 'I';
        identity += directory;
        identity += '\n';
    }
    for (const std::string& flag : library.flags) {
        identity += 'F';
        identity += flag;
        identity += '\n';
    }
    for (const std::string& flag : library.link_flags) {
        identity += 'L';
        identity += flag;
        identity += '\n';
    }
    return identity;
}

std::string header_identity(const std::string& resolved) {
    std::ifstream stream(resolved, std::ios::binary);
    if (!stream) {
        return "P" + resolved;
    }

    const std::string contents{
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>(),
    };
    const std::span<const std::byte> bytes(
        reinterpret_cast<const std::byte*>(contents.data()),
        contents.size()
    );
    return "C" + sha256_hex(bytes);
}

std::string config_hash(std::string_view identity) {
    const std::span<const std::byte> bytes(
        reinterpret_cast<const std::byte*>(identity.data()),
        identity.size()
    );
    return sha256_hex(bytes).substr(0, 8);
}

std::string define_name(std::string_view define) {
    const std::size_t equals = define.find('=');
    return std::string(equals == std::string_view::npos ? define : define.substr(0, equals));
}

std::string define_value(std::string_view define) {
    const std::size_t equals = define.find('=');
    return std::string(equals == std::string_view::npos ? "1" : define.substr(equals + 1));
}

}

std::string
resolve_c_header(std::string_view header, const std::vector<std::string>& include_dirs) {
    std::error_code error;
    const std::filesystem::path direct(header);
    if (direct.is_absolute()) {
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(direct, error);
        return (error ? direct : canonical).string();
    }

    for (const std::string& directory : include_dirs) {
        const std::filesystem::path candidate = std::filesystem::path(directory) / direct;
        if (!std::filesystem::is_regular_file(candidate, error)) {
            continue;
        }

        const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, error);
        return (error ? candidate : canonical).string();
    }
    return std::string(header);
}

void load_c_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    std::vector<Request> requests;
    std::map<std::string, std::string> header_configs;
    std::map<std::string, std::string> macro_values;
    std::set<std::string> request_keys;
    std::set<std::string> unit_keys;
    std::set<std::string> seen_dirs(set.include_dirs.begin(), set.include_dirs.end());
    ManifestCache manifests;
    bool standard_set = false;
    bool standard_conflict = false;

    for (std::size_t unit = 0; unit < set.asts.size(); ++unit) {
        front::Ast& ast = set.asts[unit];
        const std::filesystem::path source = sources.file(set.files[unit]).path();
        const Manifest* manifest = manifests.find(source);

        std::vector<std::string> base_dirs;
        std::set<std::string> base_seen;
        add_unique(base_dirs, base_seen, source.parent_path().string());
        if (manifest != nullptr) {
            add_unique(base_dirs, base_seen, manifest->root.string());
        }
        add_unique(base_dirs, base_seen, ".");

        for (front::Import& import : ast.imports.mutable_list(ast.module.imports)) {
            if (!import.is_c || !import.header || !import.alias) {
                continue;
            }

            const std::string header = std::string(interner.resolve(*import.header));
            const std::string alias = std::string(interner.resolve(*import.alias));
            const CLibrary* library = select_library(manifest, alias, header);

            Request request{
                .file = set.files[unit],
                .span = import.span,
                .header = header,
                .module = {},
                .include_dirs = {},
                .defines = library != nullptr ? library->defines : std::vector<std::string>{},
                .standard = library != nullptr ? library->standard : "c11",
            };

            std::set<std::string> dir_seen;
            if (library != nullptr) {
                for (const std::string& directory : library->include_dirs) {
                    add_unique(
                        request.include_dirs,
                        dir_seen,
                        (manifest->root / directory).string()
                    );
                }
            }
            for (const std::string& directory : base_dirs) {
                add_unique(request.include_dirs, dir_seen, directory);
            }

            const std::string resolved = resolve_c_header(header, request.include_dirs);
            std::string identity = library != nullptr ? config_identity(*library) : "default";
            identity += '\n';
            identity += 'P';
            identity += manifest != nullptr ? manifest->name : source.parent_path().string();
            identity += '\n';
            identity += 'T';
            identity += set.target;
            identity += '\n';
            identity += 'S';
            identity += set.sysroot;
            identity += '\n';
            identity += 'H';
            identity += header_identity(resolved);
            const std::string hash = config_hash(identity);
            const std::string module = std::format("c.h{}_{}", import.header->value, hash);
            request.module = module;
            import.module = interner.intern(module);

            const auto [known, inserted] = header_configs.try_emplace(header, identity);
            if (!inserted && known->second != identity) {
                diagnostics.error(
                    "E-C-IMPORT",
                    set.files[unit],
                    import.span,
                    std::format(
                        "header `{}` is imported from more than one C configuration or location",
                        header
                    )
                );
                continue;
            }

            std::string key = header;
            key += '\n';
            key += hash;
            if (!request_keys.insert(key).second) {
                continue;
            }

            for (const std::string& directory : request.include_dirs) {
                add_unique(set.include_dirs, seen_dirs, directory);
            }
            for (const std::string& define : request.defines) {
                const std::string name = define_name(define);
                const std::string value = define_value(define);
                const auto [known_define, added] = macro_values.try_emplace(name, value);
                if (!added && known_define->second != value) {
                    diagnostics.error(
                        "E-C-IMPORT",
                        set.files[unit],
                        import.span,
                        std::format(
                            "C libraries define `{}` with different values (`{}` and `{}`)",
                            name,
                            known_define->second,
                            value
                        )
                    );
                }
                set.defines.push_back(define);
            }

            if (!standard_set) {
                set.standard = request.standard;
                standard_set = true;
            } else if (set.standard != request.standard && !standard_conflict) {
                standard_conflict = true;
                diagnostics.error(
                    "E-C-IMPORT",
                    set.files[unit],
                    import.span,
                    std::format(
                        "C libraries use different standards (`{}` and `{}`)",
                        set.standard,
                        request.standard
                    )
                );
            }

            if (library != nullptr && !library->sources.empty()) {
                std::string unit_key = identity;
                for (const std::string& entry : library->sources) {
                    unit_key += '\n';
                    unit_key += entry;
                }

                if (unit_keys.insert(unit_key).second) {
                    CImportUnit parsed;
                    parsed.name = std::format("{}.{}", manifest->name, library->name);
                    parsed.defines = library->defines;
                    parsed.flags = library->flags;
                    parsed.link_flags = library->link_flags;
                    parsed.standard = library->standard;

                    std::set<std::string> unit_dirs;
                    for (const std::string& directory : library->include_dirs) {
                        add_unique(
                            parsed.include_dirs,
                            unit_dirs,
                            (manifest->root / directory).string()
                        );
                    }
                    add_unique(parsed.include_dirs, unit_dirs, manifest->root.string());

                    for (const std::string& entry : library->sources) {
                        parsed.sources.push_back((manifest->root / entry).string());
                    }
                    set.c_units.push_back(std::move(parsed));
                }
            }

            set.includes.push_back(header);
            requests.push_back(std::move(request));
        }
    }

    for (const Request& request : requests) {
        std::string error;
        const std::optional<c_import::Generated> generated = c_import::generate(
            request.header,
            request.module,
            request.include_dirs,
            request.defines,
            request.standard,
            set.target,
            set.sysroot,
            error
        );
        if (!generated) {
            diagnostics.error("E-C-IMPORT", request.file, request.span, error);
            continue;
        }

        for (const std::string& limitation : generated->limitations) {
            diagnostics.warning("W-C-IMPORT", request.file, request.span, limitation);
        }
        set.c_accessor_decls += generated->accessor_decls;
        set.c_accessors += generated->accessor_defs;

        const std::string path = std::format("c-import/{}", request.module);
        const auto added = sources.add(path, generated->module);
        if (!added) {
            diagnostics.error(
                "E-C-IMPORT",
                request.file,
                request.span,
                std::format("cannot add the generated module for {}", request.header)
            );
            continue;
        }

        set.files.push_back(*added);
        set.asts.push_back(
            front::parse(*added, sources.file(*added).text(), interner, diagnostics)
        );
    }
}

}
