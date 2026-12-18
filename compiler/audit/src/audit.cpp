#include "audit.hpp"

#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "parsers.hpp"

namespace mosaic::audit {

namespace {

void append_json_string(std::string& out, std::string_view value) {
    out += '"';
    for (const char character : value) {
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(character) < 0x20) {
                out += "\\u00";
                constexpr char digits[] = "0123456789abcdef";
                out += digits[(static_cast<unsigned char>(character) >> 4) & 0xf];
                out += digits[static_cast<unsigned char>(character) & 0xf];
            } else {
                out += character;
            }
        }
    }
    out += '"';
}

void append_string_array(std::string& out, const std::vector<std::string>& values) {
    out += '[';
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            out += ", ";
        }
        append_json_string(out, values[i]);
    }
    out += ']';
}

void append_optional(std::string& out, const std::optional<std::string>& value) {
    if (value) {
        append_json_string(out, *value);
    } else {
        out += "null";
    }
}

}

std::optional<BinaryInfo> inspect_file(const std::string& path, std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "cannot read " + path;
        return std::nullopt;
    }

    stream.seekg(0, std::ios::end);
    const std::streamoff length = stream.tellg();
    stream.seekg(0, std::ios::beg);
    if (length <= 0) {
        error = path + " is empty";
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    stream.read(reinterpret_cast<char*>(bytes.data()), length);
    if (!stream) {
        error = "cannot read " + path;
        return std::nullopt;
    }
    if (bytes.empty()) {
        error = path + " is empty";
        return std::nullopt;
    }

    BinaryInfo info;
    info.path = path;
    if (parse_elf_file(bytes, info) || parse_pe_file(bytes, info) ||
        parse_macho_file(bytes, info)) {
        return info;
    }

    error = path + " is not a supported ELF, PE or Mach-O binary";
    return std::nullopt;
}

std::string render_json(const std::vector<BinaryInfo>& binaries) {
    std::string out = "[";
    if (!binaries.empty()) {
        out += '\n';
    }
    for (std::size_t i = 0; i < binaries.size(); ++i) {
        const BinaryInfo& binary = binaries[i];
        out += "  {\n";
        out += "    \"path\": ";
        append_json_string(out, binary.path);
        out += ",\n    \"format\": ";
        append_json_string(out, binary.format);
        out += ",\n    \"arch\": ";
        append_json_string(out, binary.arch);
        out += ",\n    \"interpreter\": ";
        append_optional(out, binary.interpreter);
        out += ",\n    \"subsystem\": ";
        append_optional(out, binary.subsystem);
        out += ",\n    \"min_os\": ";
        append_optional(out, binary.min_os);
        out += ",\n    \"needed\": ";
        append_string_array(out, binary.needed);
        out += ",\n    \"rpaths\": ";
        append_string_array(out, binary.rpaths);
        out += ",\n    \"runpaths\": ";
        append_string_array(out, binary.runpaths);
        out += ",\n    \"glibc_versions\": ";
        append_string_array(out, binary.glibc_versions);
        out += ",\n    \"dylibs\": ";
        append_string_array(out, binary.dylibs);
        out += ",\n    \"imports\": ";
        append_string_array(out, binary.imports);
        out += "\n  }";
        out += i + 1 == binaries.size() ? "\n" : ",\n";
    }
    out += "]";
    return out;
}

std::string render_human(const std::vector<BinaryInfo>& binaries) {
    std::ostringstream out;
    for (const BinaryInfo& binary : binaries) {
        out << binary.path << '\n';
        out << "  format: " << binary.format << '\n';
        out << "  arch: " << binary.arch << '\n';
        if (binary.interpreter) {
            out << "  interpreter: " << *binary.interpreter << '\n';
        }
        if (binary.subsystem) {
            out << "  subsystem: " << *binary.subsystem << '\n';
        }
        if (binary.min_os) {
            out << "  minimum os: " << *binary.min_os << '\n';
        }
        for (const std::string& value : binary.needed) {
            out << "  needed: " << value << '\n';
        }
        for (const std::string& value : binary.rpaths) {
            out << "  rpath: " << value << '\n';
        }
        for (const std::string& value : binary.runpaths) {
            out << "  runpath: " << value << '\n';
        }
        for (const std::string& value : binary.glibc_versions) {
            out << "  glibc: " << value << '\n';
        }
        for (const std::string& value : binary.dylibs) {
            out << "  dylib: " << value << '\n';
        }
        for (const std::string& value : binary.imports) {
            out << "  import: " << value << '\n';
        }
    }
    return out.str();
}

}
