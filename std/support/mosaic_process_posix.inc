#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

struct EnvironmentEntry {
    char* key;
    char* value;
};

struct Command {
    char** arguments;
    size_t count;
    size_t capacity;
    char* cwd;
    struct EnvironmentEntry* environment;
    size_t environment_count;
    size_t environment_capacity;
};

struct Child {
    pid_t pid;
    int input;
    int output;
    int error;
    int reaped;
    int exit_code;
    int exit_signal;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

static char* copy_range(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

static char* copy_text(const char* text) {
    return copy_range(text, strlen(text));
}

mosaic_process_handle mosaic_process_command_new(const char* program, size_t program_length) {
    if (program == NULL || program_length == 0 || memchr(program, '\0', program_length) != NULL) {
        return 0;
    }
    struct Command* command = (struct Command*)calloc(1, sizeof(struct Command));
    if (command == NULL) {
        return 0;
    }
    command->capacity = 4;
    command->arguments = (char**)calloc(command->capacity, sizeof(char*));
    if (command->arguments == NULL) {
        free(command);
        return 0;
    }
    command->arguments[0] = copy_range(program, program_length);
    if (command->arguments[0] == NULL) {
        free(command->arguments);
        free(command);
        return 0;
    }
    command->count = 1;
    return handle_of(command);
}

int mosaic_process_command_arg(mosaic_process_handle handle, const char* argument, size_t length) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || (argument == NULL && length != 0) ||
        (length != 0 && memchr(argument, '\0', length) != NULL)) {
        return -1;
    }
    if (command->count + 1 >= command->capacity) {
        size_t next = command->capacity * 2;
        char** grown = (char**)realloc(command->arguments, next * sizeof(char*));
        if (grown == NULL) {
            return -1;
        }
        command->arguments = grown;
        command->capacity = next;
    }
    char* copy = length == 0 ? copy_text("") : copy_range(argument, length);
    if (copy == NULL) {
        return -1;
    }
    command->arguments[command->count] = copy;
    command->count += 1;
    command->arguments[command->count] = NULL;
    return 0;
}

int mosaic_process_command_cwd(mosaic_process_handle handle, const char* path, size_t length) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || path == NULL || length == 0 || memchr(path, '\0', length) != NULL) {
        return -1;
    }
    char* copy = copy_range(path, length);
    if (copy == NULL) {
        return -1;
    }
    free(command->cwd);
    command->cwd = copy;
    return 0;
}

static int find_environment(const struct Command* command, const char* key, size_t key_length) {
    size_t index = 0;
    while (index < command->environment_count) {
        const struct EnvironmentEntry* entry = &command->environment[index];
        if (strlen(entry->key) == key_length && memcmp(entry->key, key, key_length) == 0) {
            return (int)index;
        }
        index += 1;
    }
    return -1;
}

int mosaic_process_command_env(
    mosaic_process_handle handle,
    const char* key,
    size_t key_length,
    const char* value,
    size_t value_length
) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || key == NULL || key_length == 0 ||
        memchr(key, '\0', key_length) != NULL || memchr(key, '=', key_length) != NULL ||
        (value == NULL && value_length != 0) ||
        (value_length != 0 && memchr(value, '\0', value_length) != NULL)) {
        return -1;
    }
    char* value_copy = value_length == 0 ? copy_text("") : copy_range(value, value_length);
    if (value_copy == NULL) {
        return -1;
    }
    int existing = find_environment(command, key, key_length);
    if (existing >= 0) {
        free(command->environment[existing].value);
        command->environment[existing].value = value_copy;
        return 0;
    }
    if (command->environment_count == command->environment_capacity) {
        size_t next = command->environment_capacity == 0 ? 4 : command->environment_capacity * 2;
        struct EnvironmentEntry* grown = (struct EnvironmentEntry*)
            realloc(command->environment, next * sizeof(struct EnvironmentEntry));
        if (grown == NULL) {
            free(value_copy);
            return -1;
        }
        command->environment = grown;
        command->environment_capacity = next;
    }
    char* key_copy = copy_range(key, key_length);
    if (key_copy == NULL) {
        free(value_copy);
        return -1;
    }
    command->environment[command->environment_count].key = key_copy;
    command->environment[command->environment_count].value = value_copy;
    command->environment_count += 1;
    return 0;
}

void mosaic_process_command_free(mosaic_process_handle handle) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL) {
        return;
    }
    size_t index = 0;
    while (index < command->count) {
        free(command->arguments[index]);
        index += 1;
    }
    free(command->arguments);
    free(command->cwd);
    index = 0;
    while (index < command->environment_count) {
        free(command->environment[index].key);
        free(command->environment[index].value);
        index += 1;
    }
    free(command->environment);
    free(command);
}

static char* resolved_program(const struct Command* command) {
    const char* program = command->arguments[0];
    if (strchr(program, '/') != NULL) {
        return copy_text(program);
    }
    const char* path = NULL;
    int override = find_environment(command, "PATH", 4);
    if (override >= 0) {
        path = command->environment[override].value;
    } else {
        path = getenv("PATH");
    }
    if (path == NULL) {
        path = "/usr/bin:/bin";
    }
    const char* cursor = path;
    while (1) {
        const char* separator = strchr(cursor, ':');
        size_t directory_length = separator == NULL ? strlen(cursor) : (size_t)(separator - cursor);
        size_t program_length = strlen(program);
        size_t prefix_length = directory_length == 0 ? 2 : directory_length + 1;
        char* candidate = (char*)malloc(prefix_length + program_length + 1);
        if (candidate == NULL) {
            return NULL;
        }
        if (directory_length == 0) {
            candidate[0] = '.';
            candidate[1] = '/';
        } else {
            memcpy(candidate, cursor, directory_length);
            candidate[directory_length] = '/';
        }
        memcpy(candidate + prefix_length, program, program_length);
        candidate[prefix_length + program_length] = '\0';
        if (access(candidate, X_OK) == 0) {
            return candidate;
        }
        free(candidate);
        if (separator == NULL) {
            break;
        }
        cursor = separator + 1;
    }
    return NULL;
}

static int make_pipe(int descriptors[2]) {
    if (pipe(descriptors) != 0) {
        return -1;
    }
    if (fcntl(descriptors[0], F_SETFD, FD_CLOEXEC) != 0 ||
        fcntl(descriptors[1], F_SETFD, FD_CLOEXEC) != 0) {
        close(descriptors[0]);
        close(descriptors[1]);
        return -1;
    }
    return 0;
}

static void close_descriptor(int* descriptor) {
    if (*descriptor >= 0) {
        close(*descriptor);
        *descriptor = -1;
    }
}

mosaic_process_handle mosaic_process_command_spawn(mosaic_process_handle handle) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || command->count == 0) {
        return 0;
    }
    char* executable = resolved_program(command);
    if (executable == NULL) {
        return 0;
    }

    size_t extra_entries = 0;
    size_t cursor = 0;
    while (environ != NULL && environ[cursor] != NULL) {
        const char* equals = strchr(environ[cursor], '=');
        size_t key_length =
            equals == NULL ? strlen(environ[cursor]) : (size_t)(equals - environ[cursor]);
        if (find_environment(command, environ[cursor], key_length) < 0) {
            extra_entries += 1;
        }
        cursor += 1;
    }
    size_t environment_total = extra_entries + command->environment_count;
    char** environment = (char**)calloc(environment_total + 1, sizeof(char*));
    char** owned = (char**)calloc(command->environment_count + 1, sizeof(char*));
    if (environment == NULL || owned == NULL) {
        free(environment);
        free(owned);
        free(executable);
        return 0;
    }
    size_t source = 0;
    size_t base_count = 0;
    while (environ != NULL && environ[source] != NULL) {
        const char* equals = strchr(environ[source], '=');
        size_t key_length =
            equals == NULL ? strlen(environ[source]) : (size_t)(equals - environ[source]);
        if (find_environment(command, environ[source], key_length) < 0) {
            environment[base_count] = environ[source];
            base_count += 1;
        }
        source += 1;
    }
    size_t index = 0;
    while (index < command->environment_count) {
        const struct EnvironmentEntry* entry = &command->environment[index];
        size_t key_length = strlen(entry->key);
        size_t value_length = strlen(entry->value);
        char* combined = (char*)malloc(key_length + value_length + 2);
        if (combined == NULL) {
            size_t cleanup = 0;
            while (cleanup < index) {
                free(owned[cleanup]);
                cleanup += 1;
            }
            free(owned);
            free(environment);
            free(executable);
            return 0;
        }
        memcpy(combined, entry->key, key_length);
        combined[key_length] = '=';
        memcpy(combined + key_length + 1, entry->value, value_length + 1);
        owned[index] = combined;
        environment[base_count + index] = combined;
        index += 1;
    }
    environment[base_count + command->environment_count] = NULL;

    int input_pipe[2] = {-1, -1};
    int output_pipe[2] = {-1, -1};
    int error_pipe[2] = {-1, -1};
    if (make_pipe(input_pipe) != 0 || make_pipe(output_pipe) != 0 || make_pipe(error_pipe) != 0) {
        close_descriptor(&input_pipe[0]);
        close_descriptor(&input_pipe[1]);
        close_descriptor(&output_pipe[0]);
        close_descriptor(&output_pipe[1]);
        close_descriptor(&error_pipe[0]);
        close_descriptor(&error_pipe[1]);
        size_t cleanup = 0;
        while (cleanup < command->environment_count) {
            free(owned[cleanup]);
            cleanup += 1;
        }
        free(owned);
        free(environment);
        free(executable);
        return 0;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close_descriptor(&input_pipe[0]);
        close_descriptor(&input_pipe[1]);
        close_descriptor(&output_pipe[0]);
        close_descriptor(&output_pipe[1]);
        close_descriptor(&error_pipe[0]);
        close_descriptor(&error_pipe[1]);
        size_t cleanup = 0;
        while (cleanup < command->environment_count) {
            free(owned[cleanup]);
            cleanup += 1;
        }
        free(owned);
        free(environment);
        free(executable);
        return 0;
    }
    if (pid == 0) {
        close(input_pipe[1]);
        close(output_pipe[0]);
        close(error_pipe[0]);
        if (command->cwd != NULL && chdir(command->cwd) != 0) {
            _exit(126);
        }
        if (dup2(input_pipe[0], STDIN_FILENO) < 0 || dup2(output_pipe[1], STDOUT_FILENO) < 0 ||
            dup2(error_pipe[1], STDERR_FILENO) < 0) {
            _exit(126);
        }
        close(input_pipe[0]);
        close(output_pipe[1]);
        close(error_pipe[1]);
        execve(executable, command->arguments, environment);
        _exit(127);
    }

    close_descriptor(&input_pipe[0]);
    close_descriptor(&output_pipe[1]);
    close_descriptor(&error_pipe[1]);
    struct Child* child = (struct Child*)calloc(1, sizeof(struct Child));
    if (child == NULL) {
        close_descriptor(&input_pipe[1]);
        close_descriptor(&output_pipe[0]);
        close_descriptor(&error_pipe[0]);
        kill(pid, SIGKILL);
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        size_t cleanup = 0;
        while (cleanup < command->environment_count) {
            free(owned[cleanup]);
            cleanup += 1;
        }
        free(owned);
        free(environment);
        free(executable);
        return 0;
    }
    child->pid = pid;
    child->input = input_pipe[1];
    child->output = output_pipe[0];
    child->error = error_pipe[0];
    size_t cleanup = 0;
    while (cleanup < command->environment_count) {
        free(owned[cleanup]);
        cleanup += 1;
    }
    free(owned);
    free(environment);
    free(executable);
    return handle_of(child);
}

long long
mosaic_process_write(mosaic_process_handle handle, const unsigned char* data, size_t length) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL || child->input < 0 || (data == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    ssize_t written = 0;
    do {
        written = write(child->input, data, length);
    } while (written < 0 && errno == EINTR);
    return written < 0 ? -1 : (long long)written;
}

int mosaic_process_close_stdin(mosaic_process_handle handle) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    close_descriptor(&child->input);
    return 0;
}

static long long
child_read(struct Child* child, int descriptor, unsigned char* data, size_t length) {
    if (child == NULL || descriptor < 0 || (data == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    ssize_t received = 0;
    do {
        received = read(descriptor, data, length);
    } while (received < 0 && errno == EINTR);
    return received < 0 ? -1 : (long long)received;
}

long long
mosaic_process_read_stdout(mosaic_process_handle handle, unsigned char* data, size_t length) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    return child_read(child, child->output, data, length);
}

long long
mosaic_process_read_stderr(mosaic_process_handle handle, unsigned char* data, size_t length) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    return child_read(child, child->error, data, length);
}

static long long monotonic_ms(void) {
    struct timespec timestamp;
    clock_gettime(CLOCK_MONOTONIC, &timestamp);
    return (long long)timestamp.tv_sec * 1000LL + timestamp.tv_nsec / 1000000LL;
}

static long long child_read_timeout(
    struct Child* child,
    int descriptor,
    unsigned char* data,
    size_t length,
    int timeout_ms
) {
    if (child == NULL || descriptor < 0 || (data == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    if (timeout_ms >= 0) {
        struct pollfd entry;
        entry.fd = descriptor;
        entry.events = POLLIN;
        entry.revents = 0;
        int ready = 0;
        do {
            ready = poll(&entry, 1, timeout_ms);
        } while (ready < 0 && errno == EINTR);
        if (ready < 0) {
            return -1;
        }
        if (ready == 0) {
            return -2;
        }
    }
    return child_read(child, descriptor, data, length);
}

long long mosaic_process_read_stdout_timeout(
    mosaic_process_handle handle,
    unsigned char* data,
    size_t length,
    int timeout_ms
) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    return child_read_timeout(child, child->output, data, length, timeout_ms);
}

long long mosaic_process_read_stderr_timeout(
    mosaic_process_handle handle,
    unsigned char* data,
    size_t length,
    int timeout_ms
) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    return child_read_timeout(child, child->error, data, length, timeout_ms);
}

int mosaic_process_kill(mosaic_process_handle handle) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL || child->pid <= 0) {
        return -1;
    }
    return kill(child->pid, SIGKILL) == 0 ? 0 : -1;
}

int mosaic_process_terminate(mosaic_process_handle handle) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL || child->pid <= 0) {
        return -1;
    }
    return kill(child->pid, SIGTERM) == 0 ? 0 : -1;
}

int mosaic_process_signal(mosaic_process_handle handle, int signal_number) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL || child->pid <= 0 || signal_number < 0) {
        return -1;
    }
    return kill(child->pid, signal_number) == 0 ? 0 : -1;
}

static void record_status(struct Child* child, int status) {
    child->reaped = 1;
    child->exit_code = 0;
    child->exit_signal = 0;
    if (WIFEXITED(status)) {
        child->exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        child->exit_signal = WTERMSIG(status);
        child->exit_code = 128 + child->exit_signal;
    }
}

static void fill_status(const struct Child* child, int* code, int* signal_number) {
    if (code != NULL) {
        *code = child->exit_code;
    }
    if (signal_number != NULL) {
        *signal_number = child->exit_signal;
    }
}

int mosaic_process_wait_timeout(
    mosaic_process_handle handle,
    int timeout_ms,
    int* code,
    int* signal_number
) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    if (child->reaped) {
        fill_status(child, code, signal_number);
        return 1;
    }
    int status = 0;
    if (timeout_ms < 0) {
        pid_t waited = 0;
        do {
            waited = waitpid(child->pid, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited < 0) {
            return -1;
        }
        record_status(child, status);
        fill_status(child, code, signal_number);
        return 1;
    }
    long long deadline = monotonic_ms() + timeout_ms;
    for (;;) {
        pid_t waited = waitpid(child->pid, &status, WNOHANG);
        if (waited == child->pid) {
            record_status(child, status);
            fill_status(child, code, signal_number);
            return 1;
        }
        if (waited < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        long long remaining = deadline - monotonic_ms();
        if (remaining <= 0) {
            return 0;
        }
        long long delay = remaining < 5 ? remaining : 5;
        struct timespec sleep_time;
        sleep_time.tv_sec = 0;
        sleep_time.tv_nsec = (long)(delay * 1000000LL);
        nanosleep(&sleep_time, NULL);
    }
}

int mosaic_process_wait(mosaic_process_handle handle, int* code, int* signal_number) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    close_descriptor(&child->input);
    if (!child->reaped) {
        int status = 0;
        pid_t waited = 0;
        do {
            waited = waitpid(child->pid, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited < 0) {
            close_descriptor(&child->output);
            close_descriptor(&child->error);
            free(child);
            return -1;
        }
        record_status(child, status);
    }
    fill_status(child, code, signal_number);
    close_descriptor(&child->output);
    close_descriptor(&child->error);
    free(child);
    return 0;
}
