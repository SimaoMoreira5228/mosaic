#include "target.hpp"

#include <array>
#include <charconv>
#include <format>
#include <vector>

namespace mosaic::base {

namespace {

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find(separator, start);
        const std::size_t stop = end == std::string_view::npos ? text.size() : end;
        parts.push_back(text.substr(start, stop - start));
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return parts;
}

std::optional<TargetArch> parse_arch(std::string_view text) {
    if (text == "x86_64" || text == "amd64") {
        return TargetArch::X86_64;
    }
    if (text == "i386" || text == "i586" || text == "i686" || text == "x86") {
        return TargetArch::X86;
    }
    if (text == "aarch64" || text == "arm64") {
        return TargetArch::AArch64;
    }
    if (text == "arm" || text == "armv7" || text == "armv7l" || text == "armhf") {
        return TargetArch::Arm;
    }
    if (text == "riscv64") {
        return TargetArch::Riscv64;
    }
    if (text == "riscv32") {
        return TargetArch::Riscv32;
    }
    if (text == "wasm32") {
        return TargetArch::Wasm32;
    }
    return std::nullopt;
}

std::optional<TargetOs> parse_os(std::string_view text) {
    if (text == "linux") {
        return TargetOs::Linux;
    }
    if (text == "windows") {
        return TargetOs::Windows;
    }
    if (text == "darwin" || text == "macos") {
        return TargetOs::Darwin;
    }
    if (text == "freebsd") {
        return TargetOs::FreeBsd;
    }
    return std::nullopt;
}

bool parse_version_number(std::string_view text, TargetVersion& version) {
    const auto parts = split(text, '.');
    if (parts.empty() || parts.size() > 3) {
        return false;
    }

    std::array<std::uint32_t*, 3> fields{&version.major, &version.minor, &version.patch};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].empty()) {
            return false;
        }
        std::uint32_t value = 0;
        const auto [end, error] =
            std::from_chars(parts[i].data(), parts[i].data() + parts[i].size(), value);
        if (error != std::errc{} || end != parts[i].data() + parts[i].size()) {
            return false;
        }
        *fields[i] = value;
    }
    return version.major != 0;
}

struct VersionedToken {
    std::string_view text;
    std::optional<TargetVersion> version;
};

std::optional<VersionedToken> split_version(std::string_view token) {
    const std::size_t dot = token.find('.');
    if (dot == std::string_view::npos) {
        return VersionedToken{.text = token, .version = std::nullopt};
    }

    TargetVersion version;
    if (!parse_version_number(token.substr(dot + 1), version)) {
        return std::nullopt;
    }
    return VersionedToken{.text = token.substr(0, dot), .version = version};
}

std::optional<TargetLibc> parse_libc(TargetOs os, std::string_view environment) {
    if (os == TargetOs::Linux) {
        if (environment == "musl" || environment == "musleabi" || environment == "musleabihf" ||
            environment == "muslabi64") {
            return TargetLibc::Musl;
        }
        if (environment.empty() || environment == "gnu" || environment == "gnueabi" ||
            environment == "gnueabihf" || environment == "gnuabi64") {
            return TargetLibc::Glibc;
        }
        return std::nullopt;
    }
    if (os == TargetOs::Windows) {
        if (environment == "gnu" || environment == "mingw") {
            return TargetLibc::Mingw;
        }
        if (environment == "msvc" || environment.empty()) {
            return TargetLibc::Msvc;
        }
        return std::nullopt;
    }
    if (os == TargetOs::Darwin || os == TargetOs::FreeBsd) {
        return TargetLibc::None;
    }
    return std::nullopt;
}

std::optional<Target> parse_target(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }

    const auto parts = split(text, '-');
    if (parts.size() < 2 || parts.size() > 4) {
        return std::nullopt;
    }

    const std::optional<TargetArch> arch = parse_arch(parts.front());
    if (!arch) {
        return std::nullopt;
    }

    std::size_t os_index = parts.size();
    std::optional<TargetOs> os;
    for (std::size_t i = 1; i < parts.size(); ++i) {
        const auto token = split_version(parts[i]);
        if (!token) {
            return std::nullopt;
        }
        const auto candidate = parse_os(token->text);
        if (candidate) {
            if (os) {
                return std::nullopt;
            }
            os = candidate;
            os_index = i;
        }
    }
    if (!os || os_index + 1 > parts.size() || os_index + 2 < parts.size()) {
        return std::nullopt;
    }

    std::string environment;
    std::optional<TargetVersion> version;
    if (const auto os_token = split_version(parts[os_index]); os_token->version) {
        version = os_token->version;
    }
    if (os_index + 1 < parts.size()) {
        const auto env_token = split_version(parts[os_index + 1]);
        if (!env_token || (version && env_token->version)) {
            return std::nullopt;
        }
        environment = std::string(env_token->text);
        if (env_token->version) {
            version = env_token->version;
        }
    }

    const std::optional<TargetLibc> libc = parse_libc(*os, environment);
    if (!libc) {
        return std::nullopt;
    }

    return Target{
        .triple = std::string(text),
        .arch = *arch,
        .os = *os,
        .libc = *libc,
        .environment = environment,
        .min_version = version,
    };
}

}

std::string TargetVersion::text() const {
    if (patch != 0) {
        return std::format("{}.{}.{}", major, minor, patch);
    }
    return std::format("{}.{}", major, minor);
}

std::string_view Target::arch_name() const {
    switch (arch) {
    case TargetArch::X86_64:
        return "x86_64";
    case TargetArch::X86:
        return "i686";
    case TargetArch::AArch64:
        return "aarch64";
    case TargetArch::Arm:
        return "arm";
    case TargetArch::Riscv64:
        return "riscv64";
    case TargetArch::Riscv32:
        return "riscv32";
    case TargetArch::Wasm32:
        return "wasm32";
    }
    return "unknown";
}

std::string_view Target::os_name() const {
    switch (os) {
    case TargetOs::Linux:
        return "linux";
    case TargetOs::Windows:
        return "windows";
    case TargetOs::Darwin:
        return "darwin";
    case TargetOs::FreeBsd:
        return "freebsd";
    case TargetOs::Unknown:
        break;
    }
    return "unknown";
}

std::string_view Target::libc_name() const {
    switch (libc) {
    case TargetLibc::Musl:
        return "musl";
    case TargetLibc::Glibc:
        return "glibc";
    case TargetLibc::Mingw:
        return "mingw";
    case TargetLibc::Msvc:
        return "msvc";
    case TargetLibc::None:
        return "none";
    }
    return "none";
}

std::string Target::clang_triple() const {
    switch (os) {
    case TargetOs::Linux: {
        std::string environment_name = environment;
        if (environment_name.empty() || environment_name == "gnu" || environment_name == "musl") {
            if (libc == TargetLibc::Musl) {
                environment_name = arch == TargetArch::Arm ? "musleabihf" : "musl";
            } else {
                environment_name = arch == TargetArch::Arm ? "gnueabihf" : "gnu";
            }
        }
        return std::format("{}-unknown-linux-{}", arch_name(), environment_name);
    }
    case TargetOs::Windows:
        return std::format(
            "{}-{}-windows-{}",
            arch_name(),
            libc == TargetLibc::Mingw ? "w64" : "pc",
            libc == TargetLibc::Mingw ? "gnu" : "msvc"
        );
    case TargetOs::Darwin:
        return std::format("{}-apple-darwin", arch_name());
    case TargetOs::FreeBsd:
        return std::format("{}-unknown-freebsd", arch_name());
    case TargetOs::Unknown:
        break;
    }
    return std::string(triple);
}

std::string Target::name() const {
    if (libc == TargetLibc::Musl) {
        return std::format("{}-linux-musl", arch_name());
    }
    if (libc == TargetLibc::Glibc) {
        std::string result = std::format("{}-linux-gnu", arch_name());
        if (min_version) {
            result += "." + min_version->text();
        }
        return result;
    }
    if (libc == TargetLibc::Mingw) {
        return std::format("{}-windows-gnu", arch_name());
    }
    if (libc == TargetLibc::Msvc) {
        return std::format("{}-windows-msvc", arch_name());
    }
    if (os == TargetOs::Darwin) {
        std::string result = std::format("{}-darwin", arch_name());
        if (min_version) {
            result += "." + min_version->text();
        }
        return result;
    }
    return std::string(triple);
}

bool Target::is_host() const {
    return clang_triple() == host().clang_triple();
}

std::optional<Target> Target::parse(std::string_view text) {
    return parse_target(text);
}

Target Target::host() {
#if defined(_WIN32)
#if defined(_M_ARM64) || defined(__aarch64__)
    static const Target target = *parse_target("aarch64-pc-windows-msvc");
#else
    static const Target target = *parse_target("x86_64-pc-windows-msvc");
#endif
#elif defined(__APPLE__)
#if defined(__aarch64__) || defined(__arm64__)
    static const Target target = *parse_target("aarch64-apple-darwin");
#else
    static const Target target = *parse_target("x86_64-apple-darwin");
#endif
#else
#if defined(__aarch64__) || defined(__arm64__)
    static const Target target = *parse_target("aarch64-unknown-linux-gnu");
#elif defined(__riscv) && __riscv_xlen == 64
    static const Target target = *parse_target("riscv64-unknown-linux-gnu");
#else
    static const Target target = *parse_target("x86_64-unknown-linux-gnu");
#endif
#endif
    return target;
}

}
