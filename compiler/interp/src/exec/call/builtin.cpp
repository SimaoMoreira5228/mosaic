#include <charconv>
#include <string>

#include "exec/arithmetic/numeric.hpp"
#include "exec/machine.hpp"

namespace mosaic::interp {

namespace {

constexpr std::size_t argument_slot = 2;

void append_utf8(std::string& out, std::uint32_t scalar) {
    if (scalar < 0x80) {
        out.push_back(static_cast<char>(scalar));
    } else if (scalar < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (scalar >> 6U)));
        out.push_back(static_cast<char>(0x80 | (scalar & 0x3FU)));
    } else if (scalar < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (scalar >> 12U)));
        out.push_back(static_cast<char>(0x80 | ((scalar >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80 | (scalar & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (scalar >> 18U)));
        out.push_back(static_cast<char>(0x80 | ((scalar >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80 | ((scalar >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80 | (scalar & 0x3FU)));
    }
}

template <typename T> std::string number_text(T value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return std::string(buffer.data(), result.ptr);
}

std::string with_fraction(std::string text) {
    if (text.find("nan") != std::string::npos) {
        return "nan";
    }

    const bool plain = text.find_first_of(".en") == std::string::npos;
    if (plain) {
        text += ".0";
    }
    return text;
}

}

void Machine::exec_print(const mir::Call& call) {
    const std::span<const mir::Operand> args = body_->operands_of(call.args);

    for (std::size_t i = 0; i < args.size() && running(); ++i) {
        if (i != 0) {
            streams_.out << ' ';
        }

        const Loc value = operand_loc(args[i], argument_slot);
        if (!value.ok) {
            return;
        }
        print_value(value);
    }

    if (running()) {
        streams_.out << '\n';
    }
}

void Machine::print_value(const Loc& loc) {
    const sema::TypeKind kind = types_.kind(loc.type);
    std::string text;

    if (kind == sema::TypeKind::Bool) {
        text = load_scalar(loc) != 0 ? "true" : "false";
    } else if (kind == sema::TypeKind::Char) {
        append_utf8(text, static_cast<std::uint32_t>(load_scalar(loc)));
    } else if (sema::is_integer(kind) && sema::is_signed(kind)) {
        text = number_text(static_cast<std::int64_t>(load_signed(loc)));
    } else if (sema::is_integer(kind)) {
        text = number_text(load_scalar(loc));
    } else if (kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat) {
        text = with_fraction(number_text(memory_.load<float>(loc.address)));
    } else if (sema::is_float(kind)) {
        text = with_fraction(number_text(memory_.load<double>(loc.address)));
    } else if (kind == sema::TypeKind::String || kind == sema::TypeKind::StringView) {
        const auto start = memory_.load<std::uint64_t>(loc.address);
        const auto length = memory_.load<std::uint64_t>(loc.address + 8);
        const std::span<const std::byte> bytes = memory_.view(start, length);
        text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    } else {
        fault("E-INTERP-PRINT", "`print` cannot show a value of this type");
        return;
    }

    streams_.out << text;
}

}
