#include "utf8.hpp"

#include <cstdint>

namespace mosaic::base {

namespace {

bool is_continuation(unsigned char byte) {
    return (byte & 0xC0U) == 0x80U;
}

}

std::size_t utf8_sequence_length(unsigned char lead) {
    if (lead < 0x80U) {
        return 1;
    }
    if (lead >= 0xC2U && lead <= 0xDFU) {
        return 2;
    }
    if (lead >= 0xE0U && lead <= 0xEFU) {
        return 3;
    }
    if (lead >= 0xF0U && lead <= 0xF4U) {
        return 4;
    }
    return 0;
}

bool is_valid_utf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = utf8_sequence_length(lead);
        if (length == 0 || i + length > text.size()) {
            return false;
        }

        for (std::size_t k = 1; k < length; ++k) {
            if (!is_continuation(static_cast<unsigned char>(text[i + k]))) {
                return false;
            }
        }

        if (length >= 3) {
            const auto second = static_cast<unsigned char>(text[i + 1]);
            const bool overlong = lead == 0xE0U && second < 0xA0U;
            const bool surrogate = lead == 0xEDU && second >= 0xA0U;
            const bool too_large_start = lead == 0xF0U && second < 0x90U;
            const bool too_large_end = lead == 0xF4U && second >= 0x90U;
            if (overlong || surrogate || too_large_start || too_large_end) {
                return false;
            }
        }

        i += length;
    }
    return true;
}

}
