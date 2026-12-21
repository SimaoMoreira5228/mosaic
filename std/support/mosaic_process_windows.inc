#define WIN32_LEAN_AND_MEAN
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

struct EnvironmentEntry {
    wchar_t* key;
    wchar_t* value;
};

struct Command {
    wchar_t** arguments;
    size_t count;
    size_t capacity;
    wchar_t* cwd;
    struct EnvironmentEntry* environment;
    size_t environment_count;
    size_t environment_capacity;
    int process_group;
};

struct Child {
    HANDLE process;
    HANDLE input;
    HANDLE output;
    HANDLE error;
    HANDLE job;
    int reaped;
    int exit_code;
};

struct WideBuffer {
    wchar_t* data;
    size_t length;
    size_t capacity;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

static void close_handle(HANDLE* handle) {
    if (*handle != NULL && *handle != INVALID_HANDLE_VALUE) {
        CloseHandle(*handle);
    }
    *handle = NULL;
}

#include "mosaic_process_windows_child.inc"
#include "mosaic_process_windows_command.inc"
