#include "lsp/protocol/framing.hpp"

#include <charconv>
#include <cstddef>

namespace mosaic::lsp {

namespace {

constexpr std::size_t max_frame_size = std::size_t{256} * 1024U * 1024U;

std::string_view trim(std::string_view value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.remove_prefix(1);
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) {
        value.remove_suffix(1);
    }
    return value;
}

bool parse_length(std::string_view value, std::size_t& length) {
    value = trim(value);
    if (value.empty()) {
        return false;
    }

    std::size_t parsed = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
        return false;
    }
    if (parsed > max_frame_size) {
        return false;
    }

    length = parsed;
    return true;
}

}

bool read_frame(std::istream& input, std::string& body) {
    body.clear();

    while (input) {
        std::size_t length = 0;
        bool has_length = false;
        bool has_header = false;

        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty()) {
                break;
            }

            has_header = true;
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos) {
                continue;
            }

            const std::string_view name(line.data(), colon);
            if (name == "Content-Length") {
                std::size_t parsed = 0;
                if (parse_length(std::string_view(line).substr(colon + 1), parsed)) {
                    length = parsed;
                    has_length = true;
                }
            }
        }

        if (!has_header && !input) {
            return false;
        }
        if (!has_length) {
            continue;
        }

        body.resize(length);
        input.read(body.data(), static_cast<std::streamsize>(length));
        if (input.gcount() != static_cast<std::streamsize>(length)) {
            body.clear();
            return false;
        }
        return true;
    }

    return false;
}

void write_frame(std::ostream& output, std::string_view body) {
    output << "Content-Length: " << body.size() << "\r\n\r\n";
    output.write(body.data(), static_cast<std::streamsize>(body.size()));
    output.flush();
}

}
