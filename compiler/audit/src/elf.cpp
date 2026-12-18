#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "audit.hpp"
#include "parsers.hpp"

namespace mosaic::audit {

namespace {

struct Reader {
    const std::vector<std::uint8_t>& bytes;
    bool little = true;
    bool valid = true;

    bool has(std::size_t offset, std::size_t size) const {
        return offset <= bytes.size() && size <= bytes.size() - offset;
    }

    std::uint16_t u16(std::size_t offset) {
        if (!has(offset, 2)) {
            valid = false;
            return 0;
        }
        if (little) {
            return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
        }
        return static_cast<std::uint16_t>((bytes[offset] << 8) | bytes[offset + 1]);
    }

    std::uint32_t u32(std::size_t offset) {
        if (!has(offset, 4)) {
            valid = false;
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

    std::uint64_t u64(std::size_t offset) {
        if (!has(offset, 8)) {
            valid = false;
            return 0;
        }

        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) {
            const int shift = little ? i * 8 : (7 - i) * 8;
            value |= static_cast<std::uint64_t>(bytes[offset + static_cast<std::size_t>(i)])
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

struct Section {
    std::uint32_t type = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t link = 0;
};

std::string arch_name(std::uint16_t machine) {
    switch (machine) {
    case 3:
        return "x86";
    case 40:
        return "arm";
    case 62:
        return "x86_64";
    case 183:
        return "aarch64";
    case 243:
        return "riscv";
    default:
        return "unknown";
    }
}

std::optional<std::uint64_t> segment_to_file(
    Reader& reader,
    std::size_t phoff,
    std::uint16_t phentsize,
    std::uint16_t phnum,
    bool is64,
    std::uint64_t address
) {
    for (std::uint16_t i = 0; i < phnum; ++i) {
        const std::size_t at = phoff + static_cast<std::size_t>(i) * phentsize;
        if (!reader.has(at, phentsize)) {
            break;
        }
        if (reader.u32(at) != 1) {
            continue;
        }

        const std::uint64_t vaddr = is64 ? reader.u64(at + 16) : reader.u32(at + 8);
        const std::uint64_t offset = is64 ? reader.u64(at + 8) : reader.u32(at + 4);
        const std::uint64_t filesz = is64 ? reader.u64(at + 32) : reader.u32(at + 16);
        if (address >= vaddr && address - vaddr < filesz) {
            return offset + (address - vaddr);
        }
    }
    return std::nullopt;
}

bool parse_elf(const std::vector<std::uint8_t>& bytes, BinaryInfo& info) {
    if (bytes.size() < 52 || bytes[0] != 0x7f || bytes[1] != 'E' || bytes[2] != 'L' ||
        bytes[3] != 'F') {
        return false;
    }

    Reader reader{bytes, false, true};
    const std::uint8_t elf_class = bytes[4];
    const std::uint8_t data = bytes[5];
    if ((elf_class != 1 && elf_class != 2) || (data != 1 && data != 2)) {
        return false;
    }

    reader.little = data == 1;
    const bool is64 = elf_class == 2;

    info.format = "elf";
    const std::uint16_t type = reader.u16(16);
    const std::uint16_t machine = reader.u16(18);
    info.arch = arch_name(machine);
    if (type == 2) {
        info.format = "elf-exec";
    } else if (type == 3) {
        info.format = "elf-dyn";
    }

    const std::uint64_t phoff = is64 ? reader.u64(32) : reader.u32(28);
    const std::uint64_t shoff = is64 ? reader.u64(40) : reader.u32(32);
    const std::uint16_t phentsize = reader.u16(is64 ? 54 : 42);
    const std::uint16_t phnum = reader.u16(is64 ? 56 : 44);
    const std::uint16_t shentsize = reader.u16(is64 ? 58 : 46);
    const std::uint16_t shnum = reader.u16(is64 ? 60 : 48);
    if (!reader.valid) {
        return false;
    }

    std::vector<Section> sections;
    sections.reserve(shnum);
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const std::size_t at =
            static_cast<std::size_t>(shoff) + static_cast<std::size_t>(i) * shentsize;
        if (!reader.has(at, shentsize)) {
            break;
        }

        sections.push_back(
            Section{
                .type = reader.u32(at + 4),
                .offset = is64 ? reader.u64(at + 24) : reader.u32(at + 16),
                .size = is64 ? reader.u64(at + 32) : reader.u32(at + 20),
                .link = reader.u32(at + (is64 ? 40 : 24)),
            }
        );
    }

    std::optional<std::uint64_t> dynamic_offset;
    for (std::uint16_t i = 0; i < phnum; ++i) {
        const std::size_t at =
            static_cast<std::size_t>(phoff) + static_cast<std::size_t>(i) * phentsize;
        if (!reader.has(at, phentsize)) {
            break;
        }

        const std::uint32_t p_type = reader.u32(at);
        const std::uint64_t offset = is64 ? reader.u64(at + 8) : reader.u32(at + 4);
        if (p_type == 3) {
            info.interpreter = reader.cstring(static_cast<std::size_t>(offset));
        } else if (p_type == 2) {
            dynamic_offset = offset;
        }
    }

    if (dynamic_offset && *dynamic_offset < bytes.size()) {
        std::uint64_t string_table = 0;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> entries;
        const std::size_t entry_size = is64 ? 16 : 8;
        const std::uint64_t max_entries = (bytes.size() - *dynamic_offset) / entry_size;
        for (std::uint64_t i = 0; i < max_entries; ++i) {
            const std::size_t at = static_cast<std::size_t>(*dynamic_offset + i * entry_size);
            const std::uint64_t tag = is64 ? reader.u64(at) : reader.u32(at);
            const std::uint64_t value = is64 ? reader.u64(at + 8) : reader.u32(at + 4);
            if (tag == 0) {
                break;
            }
            if (tag == 5) {
                string_table = value;
            }
            entries.emplace_back(tag, value);
        }

        const std::optional<std::uint64_t> string_table_file = string_table == 0
            ? std::nullopt
            : segment_to_file(reader, phoff, phentsize, phnum, is64, string_table);
        const auto dynamic_string = [&](std::uint64_t offset) -> std::string {
            if (!string_table_file) {
                return {};
            }
            return reader.cstring(static_cast<std::size_t>(*string_table_file + offset));
        };

        for (const auto& [tag, value] : entries) {
            if (tag == 1) {
                info.needed.push_back(dynamic_string(value));
            } else if (tag == 15) {
                info.rpaths.push_back(dynamic_string(value));
            } else if (tag == 29) {
                info.runpaths.push_back(dynamic_string(value));
            }
        }
    }

    for (const Section& section : sections) {
        if (section.type != 0x6ffffffe || section.link >= sections.size()) {
            continue;
        }

        const Section& strings = sections[section.link];
        const auto string_at = [&](std::uint64_t offset) -> std::string {
            if (offset >= strings.size) {
                return {};
            }
            return reader.cstring(static_cast<std::size_t>(strings.offset + offset));
        };

        std::size_t at = static_cast<std::size_t>(section.offset);
        const std::size_t end = at + static_cast<std::size_t>(section.size);
        while (at + 16 <= end && at + 16 <= bytes.size()) {
            const std::uint16_t count = reader.u16(at + 2);
            const std::uint32_t aux_offset = reader.u32(at + 8);
            const std::uint32_t next = reader.u32(at + 12);

            std::size_t aux = at + aux_offset;
            for (std::uint16_t i = 0; i < count && aux + 16 <= end; ++i) {
                const std::uint32_t name_offset = reader.u32(aux + 8);
                const std::uint32_t aux_next = reader.u32(aux + 12);
                info.glibc_versions.push_back(string_at(name_offset));
                if (aux_next == 0) {
                    break;
                }
                aux += aux_next;
            }

            if (next == 0) {
                break;
            }
            at += next;
        }
    }

    info.glibc_versions.erase(
        std::remove_if(
            info.glibc_versions.begin(),
            info.glibc_versions.end(),
            [](const std::string& value) {
                return value.empty();
            }
        ),
        info.glibc_versions.end()
    );
    std::sort(info.glibc_versions.begin(), info.glibc_versions.end());
    info.glibc_versions.erase(
        std::unique(info.glibc_versions.begin(), info.glibc_versions.end()),
        info.glibc_versions.end()
    );

    return reader.valid;
}

}

bool parse_elf_file(const std::vector<std::uint8_t>& bytes, BinaryInfo& info) {
    return parse_elf(bytes, info);
}

}
