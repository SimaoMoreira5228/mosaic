#include "toolchain.hpp"

#include <cstdlib>
#include <filesystem>
#include <sstream>

#ifdef _WIN32
#include <process.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#ifndef _WIN32
extern char** environ;
#endif

namespace mosaic::driver {

namespace {

#ifdef _WIN32
constexpr char path_separator = ';';
#else
constexpr char path_separator = ':';
#endif

std::vector<std::string> split_words(std::string_view text) {
    std::vector<std::string> words;
    std::istringstream stream{std::string(text)};
    std::string word;

    while (stream >> word) {
        words.push_back(word);
    }
    return words;
}

std::optional<std::string> search_path(std::string_view name) {
    const char* path = std::getenv("PATH");
    if (path == nullptr) {
        return std::nullopt;
    }

    const std::string_view all(path);
    std::size_t start = 0;

    while (start <= all.size()) {
        std::size_t end = all.find(path_separator, start);
        end = end == std::string_view::npos ? all.size() : end;

        const std::filesystem::path candidate =
            std::filesystem::path(all.substr(start, end - start)) / std::string(name);
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error)) {
            return candidate.string();
        }
        start = end + 1;
    }
    return std::nullopt;
}

}

std::optional<std::vector<std::string>> find_c_compiler(std::string_view explicit_cc) {
    if (!explicit_cc.empty()) {
        return split_words(explicit_cc);
    }

    const char* environment = std::getenv("CC");
    if (environment != nullptr && !split_words(environment).empty()) {
        return split_words(environment);
    }

    for (const std::string_view name : {"cc", "clang", "gcc"}) {
        if (const auto found = search_path(name)) {
            return std::vector<std::string>{*found};
        }
    }
    return std::nullopt;
}

std::vector<std::string> compile_command(
    const std::vector<std::string>& compiler,
    const std::string& source,
    const std::string& output,
    const std::vector<std::string>& flags
) {
    std::vector<std::string> argv = compiler;
    argv.emplace_back("-std=c11");
    argv.emplace_back("-O2");
    argv.insert(argv.end(), flags.begin(), flags.end());
    argv.emplace_back("-o");
    argv.push_back(output);
    argv.push_back(source);
    argv.emplace_back("-lm");
    return argv;
}

int run_process(const std::vector<std::string>& argv) {
    std::vector<char*> pointers;
    pointers.reserve(argv.size() + 1);
    for (const std::string& argument : argv) {
        pointers.push_back(const_cast<char*>(argument.c_str()));
    }
    pointers.push_back(nullptr);

#ifdef _WIN32
    return static_cast<int>(_spawnvp(_P_WAIT, pointers[0], pointers.data()));
#else
    pid_t child = 0;
    if (posix_spawnp(&child, pointers[0], nullptr, nullptr, pointers.data(), environ) != 0) {
        return -1;
    }

    int status = 0;
    if (waitpid(child, &status, 0) < 0) {
        return -1;
    }

    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
#endif
}

}
