#include "doctor/doctor_command.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "target.hpp"
#include "toolchain.hpp"
#include "toolchain/paths.hpp"

namespace mosaic::driver {

namespace {

struct Check {
    std::string name;
    bool ok = false;
    std::string detail;
    std::string remedy;
};

bool file_exists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

void check_files(
    const std::filesystem::path& root,
    const std::vector<std::string>& files,
    std::string_view name,
    std::vector<Check>& checks
) {
    Check check{
        .name = std::string(name),
        .ok = false,
        .detail = {},
        .remedy = {},
    };

    std::vector<std::string> missing;
    for (const std::string& file : files) {
        if (!file_exists(root / file)) {
            missing.push_back(file);
        }
    }

    check.ok = missing.empty();
    if (check.ok) {
        check.detail = root.string();
        checks.push_back(std::move(check));
        return;
    }

    check.detail = "missing under " + root.string() + ": ";
    for (std::size_t i = 0; i < missing.size(); ++i) {
        if (i != 0) {
            check.detail += ", ";
        }
        check.detail += missing[i];
    }
    check.remedy = "set MOSAIC_SYSROOT_ROOT to an installed sysroot or install the target assets";
    checks.push_back(std::move(check));
}

bool backend_available(base::TargetArch arch) {
    switch (arch) {
    case base::TargetArch::X86_64:
    case base::TargetArch::X86:
    case base::TargetArch::AArch64:
    case base::TargetArch::Arm:
    case base::TargetArch::Riscv64:
    case base::TargetArch::Riscv32:
    case base::TargetArch::Wasm32:
        return true;
    }
    return false;
}

void append_json_string(std::string& out, std::string_view value) {
    out += '"';
    for (const char character : value) {
        if (character == '"' || character == '\\') {
            out += '\\';
        }
        out += character;
    }
    out += '"';
}

}

int doctor_command(const std::vector<std::string>& arguments, std::ostream& output) {
    std::string target_text;
    bool json = false;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];

        if (argument == "--target" && i + 1 < arguments.size()) {
            target_text = arguments[++i];
        } else if (argument.starts_with("--target=")) {
            target_text = argument.substr(9);
        } else if (argument == "--format=json") {
            json = true;
        } else if (argument == "--format=human") {
            json = false;
        } else if (argument.starts_with("--format=")) {
            std::cerr << "error: unsupported doctor format '" << argument.substr(9) << "'\n";
            return 2;
        } else {
            std::cerr << "error: unknown doctor option '" << argument << "'\n";
            return 2;
        }
    }

    base::Target target = base::Target::host();
    if (!target_text.empty()) {
        const auto parsed = base::Target::parse(target_text);
        if (!parsed) {
            std::cerr << "error: unknown target '" << target_text << "'\n";
            return 2;
        }
        target = *parsed;
    }

    std::vector<Check> checks;
    const mosaic::toolchain::ToolchainInfo& toolchain = mosaic::toolchain::info();

    checks.push_back(
        Check{
            .name = "toolchain",
            .ok = !toolchain.resource_dir.empty() &&
                file_exists(std::filesystem::path(toolchain.resource_dir) / "include" / "stddef.h"),
            .detail = "llvm " + toolchain.version + " (" + toolchain.id + "), resource headers " +
                toolchain.resource_dir,
            .remedy = "install or set MOSAIC_LLVM_PREFIX to the pinned static toolchain prefix",
        }
    );

    checks.push_back(
        Check{
            .name = "backend",
            .ok = backend_available(target.arch),
            .detail = std::string(target.arch_name()) + " / " + std::string(target.os_name()),
            .remedy = "use a target whose backend is enabled in the pinned LLVM build",
        }
    );

    const std::filesystem::path root = toolchain_sysroot_root() / target.name();
    if (target.libc == base::TargetLibc::Musl) {
        check_files(
            root,
            {"include/stdio.h",
             "include/stdlib.h",
             "lib/libc.a",
             "lib/crt1.o",
             "lib/crti.o",
             "lib/crtn.o"},
            "sysroot",
            checks
        );
    } else if (target.libc == base::TargetLibc::Mingw) {
        check_files(
            root,
            {"include/stdio.h",
             "lib/libmingw32.a",
             "lib/libmsvcrt.a",
             "lib/libgcc.a",
             "lib/libgcc_eh.a",
             "lib/crt2.o"},
            "sysroot",
            checks
        );
    } else if (target.libc == base::TargetLibc::Glibc) {
        check_files(root, {"include/stdio.h", "lib/libc.so"}, "sysroot", checks);
    } else if (target.os == base::TargetOs::Darwin) {
        check_files(root, {"usr/include/stdio.h", "usr/lib/libSystem.tbd"}, "sysroot", checks);
    } else if (target.libc == base::TargetLibc::Msvc) {
        checks.push_back(
            Check{
                .name = "sysroot",
                .ok = std::getenv("MOSAIC_MSVC_SDK") != nullptr,
                .detail = root.string(),
                .remedy = "run `mosaic fetch-msvc-sdk --target " + target.name() +
                    "` and set MOSAIC_MSVC_SDK",
            }
        );
    } else {
        checks.push_back(
            Check{
                .name = "sysroot",
                .ok = false,
                .detail = "unsupported libc",
                .remedy = {},
            }
        );
    }

    checks.push_back(
        Check{
            .name = "host",
            .ok = target.is_host() || target.os != base::TargetOs::Unknown,
            .detail = target.is_host() ? "target matches host" : "cross target",
            .remedy = {},
        }
    );

    bool all_ok = true;
    for (const Check& check : checks) {
        all_ok = all_ok && check.ok;
    }

    if (json) {
        std::string text = "{\"target\": ";
        append_json_string(text, target.name());
        text += ", \"ok\": ";
        text += all_ok ? "true" : "false";
        text += ", \"checks\": [";

        for (std::size_t i = 0; i < checks.size(); ++i) {
            if (i != 0) {
                text += ", ";
            }
            const Check& check = checks[i];
            text += "{\"name\": ";
            append_json_string(text, check.name);
            text += ", \"ok\": ";
            text += check.ok ? "true" : "false";
            text += ", \"detail\": ";
            append_json_string(text, check.detail);
            text += ", \"remedy\": ";
            append_json_string(text, check.remedy);
            text += '}';
        }
        text += "]}";
        output << text << '\n';
    } else {
        output << "target: " << target.name() << '\n';
        for (const Check& check : checks) {
            output << (check.ok ? "ok   " : "fail ") << check.name << ": " << check.detail << '\n';
            if (!check.ok && !check.remedy.empty()) {
                output << "     remedy: " << check.remedy << '\n';
            }
        }
    }
    return all_ok ? 0 : 1;
}

}
