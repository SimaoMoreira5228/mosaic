#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace mosaic::base {

enum class TargetArch : std::uint8_t {
    X86_64,
    X86,
    AArch64,
    Arm,
    Riscv64,
    Riscv32,
    Wasm32,
};

enum class TargetOs : std::uint8_t {
    Linux,
    Windows,
    Darwin,
    FreeBsd,
    Unknown,
};

enum class TargetLibc : std::uint8_t {
    Musl,
    Glibc,
    Mingw,
    Msvc,
    None,
};

struct TargetVersion {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;

    [[nodiscard]] bool valid() const {
        return major != 0;
    }

    [[nodiscard]] std::string text() const;
};

struct Target {
    std::string triple;
    TargetArch arch = TargetArch::X86_64;
    TargetOs os = TargetOs::Linux;
    TargetLibc libc = TargetLibc::Glibc;
    std::string environment;
    std::optional<TargetVersion> min_version;

    [[nodiscard]] std::string_view arch_name() const;
    [[nodiscard]] std::string_view os_name() const;
    [[nodiscard]] std::string_view libc_name() const;
    [[nodiscard]] std::string clang_triple() const;
    [[nodiscard]] std::string name() const;
    [[nodiscard]] bool is_host() const;

    [[nodiscard]] static std::optional<Target> parse(std::string_view text);
    [[nodiscard]] static Target host();
};

}
