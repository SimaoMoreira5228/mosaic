#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "audit.hpp"
#include "parsers.hpp"

namespace mosaic::audit {

namespace {

struct Reader {
    const std::vector<std::uint8_t>& bytes;
    bool little = true;

    bool has(std::size_t offset, std::size_t size) const {
        return offset <= bytes.size() && size <= bytes.size() - offset;
    }

    std::uint32_t u32(std::size_t offset) const {
        if (!has(offset, 4)) {
            return 0;
        }

        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const int shift = little ? i * 8 : (3 - i) * 8;
            value |= static_cast<std::uint32_t>(bytes[offset + static_cast<std::size_t>(i)])
                << shift;
        }
        return value;
    }

    std::string cstring(std::size_t offset) const {
        if (offset >= bytes.size()) {
            return {};
        }

        std::size_t end = offset;
        while (end < bytes.size() && bytes[end] != 0) {
            ++end;
        }
        return std::string(reinterpret_cast<const char*>(bytes.data() + offset), end - offset);
    }
};

std::string arch_name(std::uint32_t cpu_type) {
    switch (cpu_type) {
    case 7:
        return "x86";
    case 0x01000007U:
        return "x86_64";
    case 12:
        return "arm";
    case 0x0100000cU:
        return "aarch64";
    case 0x0200000cU:
        return "riscv64";
    default:
        return "unknown";
    }
}

std::string version_text(std::uint32_t packed) {
    return std::format("{}.{}.{}", packed >> 16, (packed >> 8) & 0xffU, packed & 0xffU);
}

std::uint32_t read_be32(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    return (static_cast<std::uint32_t>(bytes[at]) << 24) |
        (static_cast<std::uint32_t>(bytes[at + 1]) << 16) |
        (static_cast<std::uint32_t>(bytes[at + 2]) << 8) |
        static_cast<std::uint32_t>(bytes[at + 3]);
}

}

bool parse_macho_file(const std::vector<std::uint8_t>& bytes, BinaryInfo& info) {
    if (bytes.size() < 28) {
        return false;
    }

    const std::uint32_t magic = static_cast<std::uint32_t>(bytes[0]) |
        (static_cast<std::uint32_t>(bytes[1]) << 8) | (static_cast<std::uint32_t>(bytes[2]) << 16) |
        (static_cast<std::uint32_t>(bytes[3]) << 24);

    if (magic == 0xcafebabeU) {
        if (bytes.size() < 8) {
            return false;
        }

        const std::uint32_t count = read_be32(bytes, 4);
        if (count == 0 || bytes.size() < 8 + 20) {
            return false;
        }

        const std::uint32_t offset = read_be32(bytes, 16);
        if (offset >= bytes.size()) {
            return false;
        }

        const std::vector<std::uint8_t> slice(bytes.begin() + offset, bytes.end());
        return parse_macho_file(slice, info);
    }

    const bool is64 = magic == 0xfeedfacfU || magic == 0xcffaedfeU;
    const bool reverse = magic == 0xcefaedfeU || magic == 0xcffaedfeU;
    if (!is64 && magic != 0xfeedfaceU && magic != 0xcefaedfeU) {
        return false;
    }

    Reader reader{bytes, !reverse};
    const std::size_t header_size = is64 ? 32 : 28;
    if (!reader.has(0, header_size)) {
        return false;
    }

    info.format = "macho";
    info.arch = arch_name(reader.u32(4));

    const std::uint32_t ncmds = reader.u32(16);
    std::size_t offset = header_size;
    for (std::uint32_t i = 0; i < ncmds; ++i) {
        if (!reader.has(offset, 8)) {
            return false;
        }

        const std::uint32_t cmd = reader.u32(offset);
        const std::uint32_t cmdsize = reader.u32(offset + 4);
        if (cmdsize < 8 || !reader.has(offset, cmdsize)) {
            break;
        }

        if (cmd == 0x32 && cmdsize >= 24) {
            info.min_os = version_text(reader.u32(offset + 12));
        } else if (cmd == 0x24 && cmdsize >= 16) {
            info.min_os = version_text(reader.u32(offset + 8));
        } else if (cmd == 0xcU || cmd == 0x80000018U || cmd == 0x8000001fU || cmd == 0xdU) {
            if (cmdsize >= 12) {
                const std::uint32_t name_offset = reader.u32(offset + 8);
                if (name_offset < cmdsize) {
                    std::string name = reader.cstring(offset + name_offset);
                    if (cmd != 0xdU) {
                        info.dylibs.push_back(std::move(name));
                    }
                }
            }
        } else if (cmd == 0x8000001cU && cmdsize >= 12) {
            const std::uint32_t path_offset = reader.u32(offset + 8);
            if (path_offset < cmdsize) {
                info.rpaths.push_back(reader.cstring(offset + path_offset));
            }
        }

        offset += cmdsize;
    }

    return true;
}

}
