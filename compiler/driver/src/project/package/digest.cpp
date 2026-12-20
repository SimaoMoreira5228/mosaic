#include "project/package/digest.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <vector>

namespace mosaic::driver {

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
