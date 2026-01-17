#pragma once

#include <cstdint>
#include <string_view>

#include "diagnostics.hpp"

namespace mosaic::bench {

class Digest {
  public:
    void mix(std::uint64_t value) {
        for (std::uint32_t shift = 0; shift < 64; shift += 8) {
            mix_byte(static_cast<unsigned char>((value >> shift) & 0xFFU));
        }
    }

    void mix_text(std::string_view text) {
        for (const char c : text) {
            mix_byte(static_cast<unsigned char>(c));
        }
        mix_byte(0);
    }

    void mix_diagnostics(const base::Diagnostics& diagnostics) {
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            mix(static_cast<std::uint64_t>(diagnostic.severity));
            mix_text(diagnostic.code);
            mix(diagnostic.file.value);
            mix(diagnostic.span.start);
            mix(diagnostic.span.end);
            mix_text(diagnostic.message);
        }
    }

    [[nodiscard]] std::uint64_t value() const {
        return state_;
    }

  private:
    void mix_byte(unsigned char byte) {
        state_ ^= byte;
        state_ *= 0x100000001B3ULL;
    }

    std::uint64_t state_ = 0xCBF29CE484222325ULL;
};

}
