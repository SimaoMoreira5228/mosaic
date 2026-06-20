#include <cctype>
#include <format>
#include <optional>
#include <string_view>
#include <vector>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

enum class FormatArg : std::uint8_t {
    Int,
    UInt,
    Long,
    ULong,
    LongLong,
    ULongLong,
    Double,
    Char,
    CString,
    Pointer,
    SignedSize,
    UnsignedSize,
};

struct FormatNeed {
    FormatArg arg = FormatArg::Int;
    char specifier = 'd';
};

std::optional<std::size_t> format_index(std::string_view name) {
    if (name == "printf" || name == "asprintf") {
        return 0;
    }
    if (name == "fprintf" || name == "sprintf" || name == "dprintf" || name == "syslog" ||
        name == "err" || name == "warn" || name == "errx" || name == "warnx") {
        return 1;
    }
    if (name == "snprintf") {
        return 2;
    }
    return std::nullopt;
}

bool small_integer(TypeKind kind) {
    switch (kind) {
    case TypeKind::Bool:
    case TypeKind::Byte:
    case TypeKind::I8:
    case TypeKind::U8:
    case TypeKind::I16:
    case TypeKind::U16:
    case TypeKind::CChar:
    case TypeKind::CUChar:
    case TypeKind::CShort:
    case TypeKind::CUShort:
        return true;
    default:
        return false;
    }
}

bool parse_conversions(std::string_view text, std::vector<FormatNeed>& out) {
    std::size_t index = 0;

    while (index < text.size()) {
        if (text[index] != '%') {
            ++index;
            continue;
        }

        ++index;
        if (index >= text.size()) {
            return false;
        }
        if (text[index] == '%') {
            ++index;
            continue;
        }

        while (index < text.size() &&
               (text[index] == '-' || text[index] == '+' || text[index] == ' ' ||
                text[index] == '#' || text[index] == '0' || text[index] == '\'')) {
            ++index;
        }

        if (index < text.size() && text[index] == '*') {
            out.push_back(FormatNeed{.arg = FormatArg::Int, .specifier = '*'});
            ++index;
        } else {
            while (index < text.size() && std::isdigit(static_cast<unsigned char>(text[index]))) {
                ++index;
            }
        }

        if (index < text.size() && text[index] == '.') {
            ++index;
            if (index < text.size() && text[index] == '*') {
                out.push_back(FormatNeed{.arg = FormatArg::Int, .specifier = '*'});
                ++index;
            } else {
                while (index < text.size() &&
                       std::isdigit(static_cast<unsigned char>(text[index]))) {
                    ++index;
                }
            }
        }

        int longs = 0;
        bool sized = false;
        bool pointer_sized = false;
        bool maximum = false;
        bool long_double = false;

        if (index < text.size() && text[index] == 'h') {
            ++index;
            if (index < text.size() && text[index] == 'h') {
                ++index;
            }
        } else if (index < text.size() && text[index] == 'l') {
            ++index;
            ++longs;
            if (index < text.size() && text[index] == 'l') {
                ++index;
                ++longs;
            }
        } else if (index < text.size() && text[index] == 'j') {
            ++index;
            maximum = true;
        } else if (index < text.size() && text[index] == 'z') {
            ++index;
            sized = true;
        } else if (index < text.size() && text[index] == 't') {
            ++index;
            pointer_sized = true;
        } else if (index < text.size() && text[index] == 'L') {
            ++index;
            long_double = true;
        }

        if (index >= text.size()) {
            return false;
        }

        const char specifier = text[index++];
        FormatArg argument = FormatArg::Int;

        switch (specifier) {
        case 'd':
        case 'i':
            argument = maximum           ? FormatArg::LongLong
                : sized || pointer_sized ? FormatArg::SignedSize
                : longs >= 2             ? FormatArg::LongLong
                : longs == 1             ? FormatArg::Long
                                         : FormatArg::Int;
            break;
        case 'u':
        case 'o':
        case 'x':
        case 'X':
            argument = maximum           ? FormatArg::ULongLong
                : sized || pointer_sized ? FormatArg::UnsignedSize
                : longs >= 2             ? FormatArg::ULongLong
                : longs == 1             ? FormatArg::ULong
                                         : FormatArg::UInt;
            break;
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A':
            if (long_double) {
                return false;
            }
            argument = FormatArg::Double;
            break;
        case 'c':
            argument = FormatArg::Char;
            break;
        case 's':
            argument = FormatArg::CString;
            break;
        case 'p':
        case 'n':
            argument = FormatArg::Pointer;
            break;
        case 'm':
            continue;
        default:
            return false;
        }

        out.push_back(FormatNeed{.arg = argument, .specifier = specifier});
    }
    return true;
}

std::string_view expected_name(FormatArg arg) {
    switch (arg) {
    case FormatArg::Int:
        return "int";
    case FormatArg::UInt:
        return "unsigned int";
    case FormatArg::Long:
        return "long";
    case FormatArg::ULong:
        return "unsigned long";
    case FormatArg::LongLong:
        return "long long";
    case FormatArg::ULongLong:
        return "unsigned long long";
    case FormatArg::Double:
        return "double";
    case FormatArg::Char:
        return "int";
    case FormatArg::CString:
        return "char*";
    case FormatArg::Pointer:
        return "pointer";
    case FormatArg::SignedSize:
        return "ssize_t";
    case FormatArg::UnsignedSize:
        return "size_t";
    }
    return "value";
}

}

void BodyChecker::check_c_format(
    std::string_view function_name,
    std::span<const front::ExprId> args,
    std::size_t fixed,
    base::Span span
) {
    const std::optional<std::size_t> index = format_index(function_name);
    if (!index || *index >= fixed || *index >= args.size()) {
        return;
    }

    const front::Expr& expression = ast().exprs[args[*index]];
    const auto* literal = std::get_if<front::LiteralExpr>(&expression.data);
    if (literal == nullptr) {
        return;
    }
    if (literal->literal.kind != front::LiteralKind::CString &&
        literal->literal.kind != front::LiteralKind::String) {
        return;
    }

    const std::string_view text = ast().strings[literal->literal.bytes()];
    std::vector<FormatNeed> needs;
    if (!parse_conversions(text, needs)) {
        return;
    }

    const std::size_t available = args.size() - fixed;
    if (needs.size() > available) {
        error(
            type_error::format,
            span,
            std::format("format string needs {} argument(s), found {}", needs.size(), available)
        );
        return;
    }

    for (std::size_t i = 0; i < needs.size(); ++i) {
        const front::ExprId argument = args[fixed + i];
        const TypeRef actual = out_.of(argument);
        const TypeRef resolved = infer_.resolve(actual);
        const TypeNode node = types_.node(types_.underlying(resolved));
        TypeKind kind = node.kind;
        TypeRef shown = actual;

        if (kind == TypeKind::Infer) {
            const VarKind variable = infer_.kind_of(node.a);
            if (variable == VarKind::Int) {
                kind = TypeKind::I32;
            } else if (variable == VarKind::Float) {
                kind = TypeKind::F64;
            } else {
                continue;
            }
            shown = primitive(kind);
        }
        if (kind == TypeKind::Error || kind == TypeKind::Param) {
            continue;
        }

        bool matches = false;
        switch (needs[i].arg) {
        case FormatArg::Int:
            matches = kind == TypeKind::I32 || kind == TypeKind::CInt || small_integer(kind);
            break;
        case FormatArg::UInt:
            matches = kind == TypeKind::U32 || kind == TypeKind::CUInt || small_integer(kind);
            break;
        case FormatArg::Long:
            matches = kind == TypeKind::CLong;
            break;
        case FormatArg::ULong:
            matches = kind == TypeKind::CULong;
            break;
        case FormatArg::LongLong:
            matches = kind == TypeKind::I64 || kind == TypeKind::CLongLong;
            break;
        case FormatArg::ULongLong:
            matches = kind == TypeKind::U64 || kind == TypeKind::CULongLong;
            break;
        case FormatArg::Double:
            matches = kind == TypeKind::F32 || kind == TypeKind::F64 || kind == TypeKind::CFloat ||
                kind == TypeKind::CDouble;
            break;
        case FormatArg::Char:
            matches = kind == TypeKind::Char || kind == TypeKind::I32 || kind == TypeKind::CInt ||
                kind == TypeKind::U32 || kind == TypeKind::CUInt || small_integer(kind);
            break;
        case FormatArg::CString:
            matches = kind == TypeKind::CStringView ||
                (kind == TypeKind::Raw &&
                 types_.kind(types_.inner(types_.underlying(resolved))) == TypeKind::CChar);
            break;
        case FormatArg::Pointer:
            matches = kind == TypeKind::Raw || kind == TypeKind::Ref || kind == TypeKind::RefMut ||
                kind == TypeKind::Fn;
            break;
        case FormatArg::SignedSize:
            matches = kind == TypeKind::Isize || kind == TypeKind::CLong ||
                kind == TypeKind::CLongLong || kind == TypeKind::I64;
            break;
        case FormatArg::UnsignedSize:
            matches = kind == TypeKind::Usize || kind == TypeKind::CSize ||
                kind == TypeKind::CULong || kind == TypeKind::CULongLong || kind == TypeKind::U64;
            break;
        }

        if (!matches) {
            error(
                type_error::format,
                span_of(argument),
                std::format(
                    "format conversion `%{}` expects {}, found `{}`",
                    needs[i].specifier,
                    expected_name(needs[i].arg),
                    show(shown)
                )
            );
        }
    }
}

}
