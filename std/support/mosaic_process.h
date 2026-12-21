#ifndef MOSAIC_PROCESS_H
#define MOSAIC_PROCESS_H

#include <stddef.h>

typedef long long mosaic_process_handle;

mosaic_process_handle mosaic_process_command_new(const char* program, size_t program_length);
int mosaic_process_command_arg(mosaic_process_handle command, const char* argument, size_t length);
int mosaic_process_command_cwd(mosaic_process_handle command, const char* path, size_t length);
int mosaic_process_command_env(
    mosaic_process_handle command,
    const char* key,
    size_t key_length,
    const char* value,
    size_t value_length
);
mosaic_process_handle mosaic_process_command_spawn(mosaic_process_handle command);
void mosaic_process_command_free(mosaic_process_handle command);
int mosaic_process_command_process_group(mosaic_process_handle command);

long long
mosaic_process_write(mosaic_process_handle child, const unsigned char* data, size_t length);
long long mosaic_process_write_timeout(
    mosaic_process_handle child,
    const unsigned char* data,
    size_t length,
    int timeout_ms
);
int mosaic_process_close_stdin(mosaic_process_handle child);
long long
mosaic_process_read_stdout(mosaic_process_handle child, unsigned char* data, size_t length);
long long
mosaic_process_read_stderr(mosaic_process_handle child, unsigned char* data, size_t length);
long long mosaic_process_read_stdout_timeout(
    mosaic_process_handle child,
    unsigned char* data,
    size_t length,
    int timeout_ms
);
long long mosaic_process_read_stderr_timeout(
    mosaic_process_handle child,
    unsigned char* data,
    size_t length,
    int timeout_ms
);
int mosaic_process_kill(mosaic_process_handle child);
int mosaic_process_terminate(mosaic_process_handle child);
int mosaic_process_signal(mosaic_process_handle child, int signal_number);
int mosaic_process_kill_group(mosaic_process_handle child);
int mosaic_process_terminate_group(mosaic_process_handle child);
int mosaic_process_signal_group(mosaic_process_handle child, int signal_number);
int mosaic_process_wait_timeout(
    mosaic_process_handle child,
    int timeout_ms,
    int* code,
    int* signal
);
int mosaic_process_wait(mosaic_process_handle child, int* code, int* signal);

#endif
