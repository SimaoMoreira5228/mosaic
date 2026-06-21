#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace mosaic::driver {

class Sha256 {
  public:
    Sha256();

    void update(std::span<const std::byte> data);
    [[nodiscard]] std::string finish();

  private:
    void block(const std::byte* data);

    std::array<std::uint32_t, 8> state_;
    std::array<std::byte, 64> buffer_;
    std::uint64_t length_ = 0;
    std::size_t used_ = 0;
};

std::string sha256_hex(std::span<const std::byte> data);

std::optional<std::string>
hash_directory(const std::filesystem::path& directory, std::string& error);

}
