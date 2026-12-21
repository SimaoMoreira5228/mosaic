#include <errno.h>
#include <fcntl.h>
#include <limits.h>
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
    int process_group;
};

struct Child {
    pid_t pid;
    pid_t process_group;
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

static void close_descriptor(int* descriptor) {
    if (*descriptor >= 0) {
        close(*descriptor);
        *descriptor = -1;
    }
}

#include "mosaic_process_posix_child.inc"
#include "mosaic_process_posix_command.inc"
