#include "project/package/digest.hpp"

#include <algorithm>
#include <bit>
#include <format>
#include <fstream>
#include <vector>

namespace mosaic::driver {

namespace {

constexpr std::array<std::uint32_t, 64> round_constants = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U,
};

}

Sha256::Sha256() :
    state_{
        0x6a09e667U,
        0xbb67ae85U,
        0x3c6ef372U,
        0xa54ff53aU,
        0x510e527fU,
        0x9b05688cU,
        0x1f83d9abU,
        0x5be0cd19U,
    } {
}

void Sha256::block(const std::byte* data) {
    std::array<std::uint32_t, 64> words{};

    for (std::size_t i = 0; i < 16; ++i) {
        words[i] = (static_cast<std::uint32_t>(data[i * 4]) << 24U) |
            (static_cast<std::uint32_t>(data[i * 4 + 1]) << 16U) |
            (static_cast<std::uint32_t>(data[i * 4 + 2]) << 8U) |
            static_cast<std::uint32_t>(data[i * 4 + 3]);
    }

    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 =
            std::rotr(words[i - 15], 7) ^ std::rotr(words[i - 15], 18) ^ (words[i - 15] >> 3U);
        const std::uint32_t s1 =
            std::rotr(words[i - 2], 17) ^ std::rotr(words[i - 2], 19) ^ (words[i - 2] >> 10U);
        words[i] = words[i - 16] + s0 + words[i - 7] + s1;
    }

    std::uint32_t a = state_[0];
    std::uint32_t b = state_[1];
    std::uint32_t c = state_[2];
    std::uint32_t d = state_[3];
    std::uint32_t e = state_[4];
    std::uint32_t f = state_[5];
    std::uint32_t g = state_[6];
    std::uint32_t h = state_[7];

    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t choice = (e & f) ^ (~e & g);
        const std::uint32_t temp1 = h + s1 + choice + round_constants[i] + words[i];
        const std::uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = s0 + majority;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
}

void Sha256::update(std::span<const std::byte> data) {
    length_ += data.size();

    if (used_ != 0) {
        const std::size_t take = std::min(buffer_.size() - used_, data.size());
        std::copy_n(data.begin(), take, buffer_.begin() + static_cast<std::ptrdiff_t>(used_));
        used_ += take;
        data = data.subspan(take);

        if (used_ < buffer_.size()) {
            return;
        }
        block(buffer_.data());
        used_ = 0;
    }

    while (data.size() >= buffer_.size()) {
        block(data.data());
        data = data.subspan(buffer_.size());
    }

    std::copy(data.begin(), data.end(), buffer_.begin());
    used_ = data.size();
}

std::string Sha256::finish() {
    const std::uint64_t bits = length_ * 8;
    const std::byte marker{0x80};
    update(std::span<const std::byte>(&marker, 1));

    const std::byte zero{0};
    while (used_ != 56) {
        update(std::span<const std::byte>(&zero, 1));
    }

    std::array<std::byte, 8> size{};
    for (std::size_t i = 0; i < 8; ++i) {
        size[7 - i] = static_cast<std::byte>((bits >> (i * 8U)) & 0xffU);
    }
    update(size);

    std::string text;
    text.reserve(64);
    for (const std::uint32_t word : state_) {
        text += std::format("{:08x}", word);
    }
    return text;
}

std::string sha256_hex(std::span<const std::byte> data) {
    Sha256 hash;
    hash.update(data);
    return hash.finish();
}

std::optional<std::string>
hash_directory(const std::filesystem::path& directory, std::string& error) {
    std::error_code fs_error;
    std::vector<std::filesystem::path> files;

    for (auto iterator = std::filesystem::recursive_directory_iterator(
             directory,
             std::filesystem::directory_options::skip_permission_denied,
             fs_error
         );
         iterator != std::filesystem::recursive_directory_iterator();
         ++iterator) {
        if (iterator->is_directory(fs_error)) {
            const std::string name = iterator->path().filename().string();
            if (name == ".git" || name == "build" || name == "target") {
                iterator.disable_recursion_pending();
            }
            continue;
        }
        if (iterator->is_regular_file(fs_error) && !iterator->is_symlink(fs_error)) {
            files.push_back(iterator->path());
        }
    }

    std::ranges::sort(files);

    Sha256 hash;
    std::vector<std::byte> buffer(std::size_t{64} * 1024);

    for (const std::filesystem::path& file : files) {
        const std::string relative = file.lexically_relative(directory).generic_string();
        hash.update(std::as_bytes(std::span(relative)));
        const std::byte separator{0};
        hash.update(std::span<const std::byte>(&separator, 1));

        const std::uint64_t size = std::filesystem::file_size(file, fs_error);
        if (fs_error) {
            error = std::format("cannot read {}", file.string());
            return std::nullopt;
        }

        std::array<std::byte, 8> size_bytes{};
        for (std::size_t i = 0; i < 8; ++i) {
            size_bytes[7 - i] = static_cast<std::byte>((size >> (i * 8U)) & 0xffU);
        }
        hash.update(size_bytes);

        std::ifstream stream(file, std::ios::binary);
        if (!stream) {
            error = std::format("cannot read {}", file.string());
            return std::nullopt;
        }

        while (stream) {
            stream.read(
                reinterpret_cast<char*>(buffer.data()),
                static_cast<std::streamsize>(buffer.size())
            );
            const std::streamsize count = stream.gcount();
            if (count > 0) {
                hash.update(
                    std::span<const std::byte>(buffer.data(), static_cast<std::size_t>(count))
                );
            }
        }

        if (stream.bad()) {
            error = std::format("cannot read {}", file.string());
            return std::nullopt;
        }
    }

    return hash.finish();
}

}
