#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mosaic::driver {

struct LockEntry {
    std::string name;
    std::string source;
    std::string url;
    std::string request;
    std::string commit;
    std::string dir;
    std::string hash;
};

struct Lock {
    std::vector<LockEntry> entries;
};

std::optional<Lock> load_lock(const std::filesystem::path& path, std::string& error);
bool save_lock(const std::filesystem::path& path, const Lock& lock, std::string& error);

[[nodiscard]] const LockEntry* find_lock_entry(const Lock& lock, const std::string& name);
void remove_lock_entry(Lock& lock, const std::string& name);

}
