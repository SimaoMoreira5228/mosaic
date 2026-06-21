#include "project/package/lock.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <string_view>
#include <utility>

namespace mosaic::driver {

namespace {

std::string trim(std::string_view text) {
    std::size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }

    std::size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

bool read_string(std::string_view text, std::string& out) {
    std::size_t cursor = 0;
    if (cursor >= text.size() || text[cursor] != '"') {
        return false;
    }
    ++cursor;

    while (cursor < text.size()) {
        const char character = text[cursor++];
        if (character == '"') {
            return true;
        }
        if (character != '\\') {
            out.push_back(character);
            continue;
        }
        if (cursor >= text.size()) {
            return false;
        }

        const char escaped = text[cursor++];
        if (escaped == '"' || escaped == '\\') {
            out.push_back(escaped);
        } else if (escaped == 'n') {
            out.push_back('\n');
        } else if (escaped == 't') {
            out.push_back('\t');
        } else {
            return false;
        }
    }
    return false;
}

std::string quote(std::string_view text) {
    std::string out;
    out.push_back('"');
    for (const char character : text) {
        if (character == '"' || character == '\\') {
            out.push_back('\\');
        }
        out.push_back(character);
    }
    out.push_back('"');
    return out;
}

bool assign(LockEntry& entry, std::string_view key, std::string_view value, std::string& error) {
    std::string parsed;
    if (!read_string(value, parsed)) {
        error = std::format("`{}` must be a string", key);
        return false;
    }

    if (key == "name") {
        entry.name = std::move(parsed);
    } else if (key == "source") {
        entry.source = std::move(parsed);
    } else if (key == "url") {
        entry.url = std::move(parsed);
    } else if (key == "request") {
        entry.request = std::move(parsed);
    } else if (key == "commit") {
        entry.commit = std::move(parsed);
    } else if (key == "dir") {
        entry.dir = std::move(parsed);
    } else if (key == "hash") {
        entry.hash = std::move(parsed);
    } else {
        error = std::format("unknown lockfile key `{}`", key);
        return false;
    }
    return true;
}

}

std::optional<Lock> load_lock(const std::filesystem::path& path, std::string& error) {
    Lock lock;
    if (!std::filesystem::exists(path)) {
        return lock;
    }

    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = std::format("cannot read {}", path.string());
        return std::nullopt;
    }

    std::size_t line_number = 0;
    std::string line;
    LockEntry* current = nullptr;

    while (std::getline(stream, line)) {
        ++line_number;

        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) {
            line.erase(comment);
        }

        const std::string stripped = trim(line);
        if (stripped.empty()) {
            continue;
        }

        if (stripped == "[[package]]") {
            lock.entries.push_back(LockEntry{});
            current = &lock.entries.back();
            continue;
        }

        const std::size_t equals = stripped.find('=');
        if (equals == std::string::npos) {
            error = std::format("line {}: expected `key = value`", line_number);
            return std::nullopt;
        }

        const std::string key = trim(std::string_view(stripped).substr(0, equals));
        const std::string value = trim(std::string_view(stripped).substr(equals + 1));

        if (current == nullptr) {
            if (key == "version" && value == "1") {
                continue;
            }
            error = std::format("line {}: key outside a package entry", line_number);
            return std::nullopt;
        }

        if (!assign(*current, key, value, error)) {
            error = std::format("line {}: {}", line_number, error);
            return std::nullopt;
        }
    }

    for (const LockEntry& entry : lock.entries) {
        if (entry.name.empty() || entry.source.empty()) {
            error = "a lockfile entry is missing `name` or `source`";
            return std::nullopt;
        }
    }
    return lock;
}

bool save_lock(const std::filesystem::path& path, const Lock& lock, std::string& error) {
    std::vector<const LockEntry*> entries;
    entries.reserve(lock.entries.size());
    for (const LockEntry& entry : lock.entries) {
        entries.push_back(&entry);
    }
    std::ranges::sort(entries, {}, [](const LockEntry* entry) {
        return entry->name;
    });

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = std::format("cannot write {}", path.string());
        return false;
    }

    stream << "# mosaic.lock v1\nversion = 1\n";
    for (const LockEntry* entry : entries) {
        stream << "\n[[package]]\n";
        stream << "name = " << quote(entry->name) << '\n';
        stream << "source = " << quote(entry->source) << '\n';
        stream << "url = " << quote(entry->url) << '\n';
        stream << "request = " << quote(entry->request) << '\n';
        stream << "commit = " << quote(entry->commit) << '\n';
        stream << "dir = " << quote(entry->dir) << '\n';
        stream << "hash = " << quote(entry->hash) << '\n';
    }

    if (!stream) {
        error = std::format("cannot write {}", path.string());
        return false;
    }
    return true;
}

const LockEntry* find_lock_entry(const Lock& lock, const std::string& name) {
    for (const LockEntry& entry : lock.entries) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

void remove_lock_entry(Lock& lock, const std::string& name) {
    std::erase_if(lock.entries, [&](const LockEntry& entry) {
        return entry.name == name;
    });
}

}
