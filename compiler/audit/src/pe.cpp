#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "audit.hpp"
#include "parsers.hpp"

namespace mosaic::audit {

namespace {

std::uint16_t u16(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 2 > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

std::uint32_t u32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 4 > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint32_t>(bytes[offset]) |
        (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
        (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
        (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

std::string cstring(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset >= bytes.size()) {
        return {};
    }

    std::size_t end = offset;
    while (end < bytes.size() && bytes[end] != 0) {
        ++end;
    }
    return std::string(reinterpret_cast<const char*>(bytes.data() + offset), end - offset);
}

struct Section {
    std::uint32_t virtual_size = 0;
    std::uint32_t virtual_address = 0;
    std::uint32_t raw_size = 0;
    std::uint32_t raw_offset = 0;
};

std::string arch_name(std::uint16_t machine) {
    switch (machine) {
    case 0x14c:
        return "x86";
    case 0x8664:
        return "x86_64";
    case 0xaa64:
        return "aarch64";
    default:
        return "unknown";
    }
}

std::string subsystem_name(std::uint16_t subsystem) {
    switch (subsystem) {
    case 1:
        return "native";
    case 2:
        return "windows-gui";
    case 3:
        return "console";
    case 9:
        return "windows-ce";
    case 10:
        return "efi-application";
    default:
        return "unknown";
    }
}

}

bool parse_pe_file(const std::vector<std::uint8_t>& bytes, BinaryInfo& info) {
    if (bytes.size() < 0x40 || bytes[0] != 'M' || bytes[1] != 'Z') {
        return false;
    }

    const std::size_t pe = u32(bytes, 0x3c);
    if (pe + 24 > bytes.size() || bytes[pe] != 'P' || bytes[pe + 1] != 'E' || bytes[pe + 2] != 0 ||
        bytes[pe + 3] != 0) {
        return false;
    }

    const std::uint16_t machine = u16(bytes, pe + 4);
    const std::uint16_t section_count = u16(bytes, pe + 6);
    const std::uint16_t optional_size = u16(bytes, pe + 20);
    const std::size_t optional = pe + 24;
    if (optional + 2 > bytes.size()) {
        return false;
    }

    const std::uint16_t magic = u16(bytes, optional);
    const bool pe32plus = magic == 0x20b;
    if (!pe32plus && magic != 0x10b) {
        return false;
    }

    info.format = "pe";
    info.arch = arch_name(machine);
    if (optional + 70 <= bytes.size()) {
        info.subsystem = subsystem_name(u16(bytes, optional + 68));
    }

    const std::size_t data_directories = optional + (pe32plus ? 112 : 96);
    const std::uint32_t import_rva = u32(bytes, data_directories + 8);
    const std::size_t section_table = optional + optional_size;

    std::vector<Section> sections;
    sections.reserve(section_count);
    for (std::uint16_t i = 0; i < section_count; ++i) {
        const std::size_t at = section_table + static_cast<std::size_t>(i) * 40;
        if (at + 40 > bytes.size()) {
            break;
        }

        sections.push_back(
            Section{
                .virtual_size = u32(bytes, at + 8),
                .virtual_address = u32(bytes, at + 12),
                .raw_size = u32(bytes, at + 16),
                .raw_offset = u32(bytes, at + 20),
            }
        );
    }

    const auto rva_to_file = [&](std::uint32_t rva) -> std::optional<std::size_t> {
        for (const Section& section : sections) {
            const std::uint32_t span = std::max(section.virtual_size, section.raw_size);
            if (rva >= section.virtual_address && rva - section.virtual_address < span) {
                return static_cast<std::size_t>(section.raw_offset) +
                    (rva - section.virtual_address);
            }
        }
        return std::nullopt;
    };

    const std::optional<std::size_t> import_offset = rva_to_file(import_rva);
    if (import_offset) {
        std::size_t at = *import_offset;
        for (std::size_t i = 0; i < 1024 && at + 20 <= bytes.size(); ++i) {
            const std::uint32_t original_thunk = u32(bytes, at);
            const std::uint32_t name_rva = u32(bytes, at + 12);
            const std::uint32_t first_thunk = u32(bytes, at + 16);
            if (original_thunk == 0 && name_rva == 0 && first_thunk == 0) {
                break;
            }

            if (const auto name_file = rva_to_file(name_rva)) {
                info.imports.push_back(cstring(bytes, *name_file));
            }
            at += 20;
        }
    }

    std::sort(info.imports.begin(), info.imports.end());
    info.imports.erase(std::unique(info.imports.begin(), info.imports.end()), info.imports.end());
    return true;
}

}
