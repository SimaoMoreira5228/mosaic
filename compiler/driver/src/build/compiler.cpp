#include "build/compiler.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>

#include "project/package/digest.hpp"
#include "toolchain.hpp"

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

const std::string& embedded_toolchain_identity() {
    static const std::string identity = [] {
        const mosaic::toolchain::ToolchainInfo& toolchain = mosaic::toolchain::info();
        std::string value = toolchain.id;
        std::string error;
        const std::filesystem::path headers =
            std::filesystem::path(toolchain.resource_dir) / "include";
        if (const auto hash = hash_directory(headers, error)) {
            value += ":headers=" + *hash;
        } else {
            value += ":headers=unavailable";
        }
        return value;
    }();
    return identity;
}

std::vector<std::string> embedded_compiler_identity() {
    return {"embedded-clang", embedded_toolchain_identity()};
}

bool has_lld() {
    return search_path("ld.lld").has_value() || search_path("lld").has_value();
}

std::optional<std::vector<std::string>> find_c_compiler(std::string_view explicit_cc) {
    if (!explicit_cc.empty()) {
        return split_words(explicit_cc);
    }

    for (const char* variable : {"MOSAIC_CC", "CC"}) {
        const char* environment = std::getenv(variable);
        if (environment != nullptr && !split_words(environment).empty()) {
            return split_words(environment);
        }
    }

    for (const std::string_view name : {"cc", "clang", "gcc"}) {
        if (const auto found = search_path(name)) {
            return std::vector<std::string>{*found};
        }
    }
    return std::nullopt;
}

std::optional<std::string> capture_process(const std::vector<std::string>& argv) {
    if (argv.empty()) {
        return std::nullopt;
    }

#ifdef _WIN32
    std::string command;
    for (const std::string& argument : argv) {
        if (!command.empty()) {
            command.push_back(' ');
        }

        command.push_back('"');
        for (const char character : argument) {
            if (character == '"') {
                command.push_back('\\');
            }
            command.push_back(character);
        }
        command.push_back('"');
    }

    FILE* stream = _popen(command.c_str(), "rb");
    if (stream == nullptr) {
        return std::nullopt;
    }

    std::string output;
    char buffer[4096];
    while (const std::size_t count = std::fread(buffer, 1, sizeof buffer, stream)) {
        output.append(buffer, count);
    }

    const int status = _pclose(stream);
    if (status != 0) {
        return std::nullopt;
    }
    return output;
#else
    int fds[2];
    if (pipe(fds) != 0) {
        return std::nullopt;
    }

    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) {
        close(fds[0]);
        close(fds[1]);
        return std::nullopt;
    }

    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, fds[0]);
    posix_spawn_file_actions_addclose(&actions, fds[1]);

    std::vector<char*> pointers;
    pointers.reserve(argv.size() + 1);
    for (const std::string& argument : argv) {
        pointers.push_back(const_cast<char*>(argument.c_str()));
    }
    pointers.push_back(nullptr);

    pid_t child = 0;
    const int spawned =
        posix_spawnp(&child, pointers[0], &actions, nullptr, pointers.data(), environ);
    posix_spawn_file_actions_destroy(&actions);

    close(fds[1]);
    if (spawned != 0) {
        close(fds[0]);
        return std::nullopt;
    }

    std::string output;
    char buffer[4096];
    while (const ssize_t count = read(fds[0], buffer, sizeof buffer)) {
        if (count < 0) {
            close(fds[0]);
            return std::nullopt;
        }
        if (count == 0) {
            break;
        }
        output.append(buffer, static_cast<std::size_t>(count));
    }
    close(fds[0]);

    int status = 0;
    if (waitpid(child, &status, 0) < 0) {
        return std::nullopt;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return std::nullopt;
    }
    return output;
#endif
}

std::vector<std::string> compile_command(
    const std::vector<std::string>& compiler,
    const std::string& source,
    const std::string& output,
    const std::string& standard,
    const std::vector<std::string>& flags,
    bool debug
) {
    std::vector<std::string> argv = compiler;
    argv.push_back("-std=" + standard);
    if (debug) {
        argv.emplace_back("-O0");
        argv.emplace_back("-g");
    } else {
        argv.emplace_back("-O2");
    }
    argv.insert(argv.end(), flags.begin(), flags.end());
    argv.emplace_back("-o");
    argv.push_back(output);
    argv.push_back(source);
    argv.emplace_back("-lm");
    return argv;
}

std::vector<std::string> object_command(
    const std::vector<std::string>& compiler,
    const std::string& source,
    const std::string& object,
    const std::string& standard,
    const std::vector<std::string>& flags,
    bool debug
) {
    std::vector<std::string> argv = compiler;
    argv.push_back("-std=" + standard);
    if (debug) {
        argv.emplace_back("-O0");
        argv.emplace_back("-g");
    } else {
        argv.emplace_back("-O2");
    }
    argv.insert(argv.end(), flags.begin(), flags.end());
    argv.emplace_back("-c");
    argv.push_back(source);
    argv.emplace_back("-o");
    argv.push_back(object);
    return argv;
}

std::vector<std::string> dependency_command(
    const std::vector<std::string>& compiler,
    const std::string& source,
    const std::string& standard,
    const std::vector<std::string>& flags,
    bool debug
) {
    std::vector<std::string> argv = compiler;
    argv.push_back("-std=" + standard);
    if (debug) {
        argv.emplace_back("-O0");
    } else {
        argv.emplace_back("-O2");
    }
    argv.insert(argv.end(), flags.begin(), flags.end());
    argv.emplace_back("-MM");
    argv.push_back(source);
    return argv;
}

std::vector<std::string> link_command(
    const std::vector<std::string>& compiler,
    const std::vector<std::string>& objects,
    const std::string& output,
    const std::vector<std::string>& flags
) {
    std::vector<std::string> argv = compiler;
    argv.emplace_back("-o");
    argv.push_back(output);
    argv.insert(argv.end(), objects.begin(), objects.end());
    argv.insert(argv.end(), flags.begin(), flags.end());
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
