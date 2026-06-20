#include "macro/macro_literals.hpp"

#include <cerrno>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

#include "clang/Lex/MacroInfo.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Lex/Token.h"

namespace mosaic::c_import {

namespace {

bool append_escaped(std::string_view spelling, std::string& out) {
    if (spelling.size() < 2 || spelling.front() != '"' || spelling.back() != '"') {
        return false;
    }

    const std::string_view body = spelling.substr(1, spelling.size() - 2);
    unsigned index = 0;

    while (index < body.size()) {
        const char character = body[index++];
        if (character != '\\') {
            out.push_back(character);
            continue;
        }

        if (index >= body.size()) {
            return false;
        }

        const char escape = body[index++];
        switch (escape) {
        case 'n':
            out.push_back('\n');
            break;
        case 'r':
            out.push_back('\r');
            break;
        case 't':
            out.push_back('\t');
            break;
        case 'a':
            out.push_back('\a');
            break;
        case 'b':
            out.push_back('\b');
            break;
        case 'f':
            out.push_back('\f');
            break;
        case 'v':
            out.push_back('\v');
            break;
        case '0':
            out.push_back('\0');
            break;
        case '\\':
        case '"':
        case '\'':
        case '?':
            out.push_back(escape);
            break;
        case 'x': {
            if (index + 2 > body.size()) {
                return false;
            }

            const auto digit = [](char value) -> int {
                if (value >= '0' && value <= '9') {
                    return value - '0';
                }
                if (value >= 'a' && value <= 'f') {
                    return value - 'a' + 10;
                }
                if (value >= 'A' && value <= 'F') {
                    return value - 'A' + 10;
                }
                return -1;
            };

            const int high = digit(body[index]);
            const int low = digit(body[index + 1]);
            if (high < 0 || low < 0) {
                return false;
            }
            out.push_back(static_cast<char>(high * 16 + low));
            index += 2;
            break;
        }
        default:
            if (escape >= '0' && escape <= '7') {
                int value = escape - '0';
                int digits = 1;
                while (digits < 3 && index < body.size() && body[index] >= '0' &&
                       body[index] <= '7') {
                    value = value * 8 + (body[index] - '0');
                    ++index;
                    ++digits;
                }
                out.push_back(static_cast<char>(value));
                break;
            }
            return false;
        }
    }
    return true;
}

bool skip_cast(const clang::MacroInfo* info, unsigned& index, bool& single) {
    if (index + 3 > info->getNumTokens()) {
        return false;
    }
    if (info->getReplacementToken(index).getKind() != clang::tok::l_paren ||
        info->getReplacementToken(index + 1).getIdentifierInfo() == nullptr ||
        info->getReplacementToken(index + 2).getKind() != clang::tok::r_paren) {
        return false;
    }

    const std::string name =
        info->getReplacementToken(index + 1).getIdentifierInfo()->getName().str();
    if (name == "double") {
        single = false;
    } else if (name == "float") {
        single = true;
    } else {
        return false;
    }

    index += 3;
    return true;
}

}

bool evaluate_float(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    double& value,
    bool& single
) {
    unsigned index = 0;
    single = false;

    unsigned opens = 0;
    while (index < info->getNumTokens()) {
        if (skip_cast(info, index, single)) {
            continue;
        }
        if (info->getReplacementToken(index).getKind() == clang::tok::l_paren) {
            ++opens;
            ++index;
            continue;
        }
        break;
    }

    bool negative = false;
    if (index < info->getNumTokens()) {
        const clang::tok::TokenKind kind = info->getReplacementToken(index).getKind();
        if (kind == clang::tok::plus || kind == clang::tok::minus) {
            negative = kind == clang::tok::minus;
            ++index;
        }
    }

    if (index >= info->getNumTokens() ||
        info->getReplacementToken(index).getKind() != clang::tok::numeric_constant) {
        return false;
    }

    std::string spelling = preprocessor.getSpelling(info->getReplacementToken(index));
    ++index;

    if (!spelling.empty()) {
        const char last = spelling.back();
        if (last == 'f' || last == 'F') {
            single = true;
            spelling.pop_back();
        } else if (last == 'l' || last == 'L') {
            single = false;
            spelling.pop_back();
        }
    }

    errno = 0;
    char* parsed = nullptr;
    const double number = std::strtod(spelling.c_str(), &parsed);
    if (errno != 0 || parsed == nullptr || *parsed != '\0') {
        return false;
    }

    for (; opens > 0; --opens) {
        if (index >= info->getNumTokens() ||
            info->getReplacementToken(index).getKind() != clang::tok::r_paren) {
            return false;
        }
        ++index;
    }
    if (index != info->getNumTokens()) {
        return false;
    }

    value = negative ? -number : number;
    return true;
}

bool evaluate_text(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    std::string& text
) {
    std::string value;

    for (unsigned index = 0; index < info->getNumTokens(); ++index) {
        const clang::Token& token = info->getReplacementToken(index);
        if (token.getKind() != clang::tok::string_literal) {
            return false;
        }
        if (!append_escaped(preprocessor.getSpelling(token), value)) {
            return false;
        }
    }

    if (value.empty()) {
        return false;
    }

    text = std::move(value);
    return true;
}
}
