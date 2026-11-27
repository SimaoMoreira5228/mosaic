#include "fuzz/oracle/process.hpp"

#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>

extern char** environ;

namespace mosaic::fuzz {

namespace {

constexpr std::size_t read_chunk = 65536;
constexpr std::size_t output_cap = 1 << 22;

struct Pipe {
    int read_end = -1;
    int write_end = -1;
};

Pipe make_pipe() {
    std::array<int, 2> ends{-1, -1};
    if (pipe(ends.data()) != 0) {
        return Pipe{};
    }
    return Pipe{.read_end = ends[0], .write_end = ends[1]};
}

void close_if_open(int descriptor) {
    if (descriptor >= 0) {
        close(descriptor);
    }
}

void drain(int descriptor, std::string& sink, bool& open) {
    std::array<char, read_chunk> buffer{};
    const ssize_t count = read(descriptor, buffer.data(), buffer.size());
    if (count <= 0) {
        open = false;
        return;
    }

    if (sink.size() < output_cap) {
        sink.append(buffer.data(), static_cast<std::size_t>(count));
    }
}

[[noreturn]] void exec_child(const ProcessSpec& spec, const Pipe& out, const Pipe& err) {
    dup2(out.write_end, STDOUT_FILENO);
    dup2(err.write_end, STDERR_FILENO);
    close(out.read_end);
    close(err.read_end);
    close(out.write_end);
    close(err.write_end);

    if (spec.address_space_limit != 0) {
        const rlimit limit{
            .rlim_cur = spec.address_space_limit,
            .rlim_max = spec.address_space_limit
        };
        setrlimit(RLIMIT_AS, &limit);
    }

    std::vector<char*> arguments;
    for (const std::string& argument : spec.arguments) {
        arguments.push_back(const_cast<char*>(argument.c_str()));
    }
    arguments.push_back(nullptr);

    std::vector<char*> environment;
    for (char** entry = environ; *entry != nullptr; ++entry) {
        environment.push_back(*entry);
    }
    for (const std::string& entry : spec.environment) {
        environment.push_back(const_cast<char*>(entry.c_str()));
    }
    environment.push_back(nullptr);

    execvpe(arguments[0], arguments.data(), environment.data());
    _exit(127);
}

}

ProcessResult run_process(const ProcessSpec& spec) {
    ProcessResult result;
    Pipe out = make_pipe();
    Pipe err = make_pipe();
    if (out.read_end < 0 || err.read_end < 0) {
        result.spawn_failed = true;
        return result;
    }

    const pid_t child = fork();
    if (child < 0) {
        result.spawn_failed = true;
        return result;
    }

    if (child == 0) {
        exec_child(spec, out, err);
    }

    close(out.write_end);
    close(err.write_end);

    const auto deadline = std::chrono::steady_clock::now() + spec.timeout;
    bool out_open = true;
    bool err_open = true;

    while (out_open || err_open) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()
        );
        if (remaining.count() <= 0) {
            result.timed_out = true;
            kill(child, SIGKILL);
            break;
        }

        std::array<pollfd, 2> watched{};
        watched[0] = pollfd{.fd = out_open ? out.read_end : -1, .events = POLLIN, .revents = 0};
        watched[1] = pollfd{.fd = err_open ? err.read_end : -1, .events = POLLIN, .revents = 0};
        const int ready = poll(watched.data(), watched.size(), static_cast<int>(remaining.count()));
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready <= 0) {
            continue;
        }

        if (out_open && watched[0].revents != 0) {
            drain(out.read_end, result.out, out_open);
        }
        if (err_open && watched[1].revents != 0) {
            drain(err.read_end, result.err, err_open);
        }
    }

    close_if_open(out.read_end);
    close_if_open(err.read_end);

    int status = 0;
    waitpid(child, &status, 0);
    if (WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.signal = WTERMSIG(status);
    }
    return result;
}

}
