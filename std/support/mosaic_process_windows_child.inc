static long long
child_write_timeout(struct Child* child, const unsigned char* data, size_t length, int timeout_ms) {
    if (child == NULL || child->input == NULL || (data == NULL && length != 0) ||
        length > (size_t)UINT32_MAX) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    HANDLE event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (event == NULL) {
        return -1;
    }
    OVERLAPPED overlapped;
    memset(&overlapped, 0, sizeof(overlapped));
    overlapped.hEvent = event;
    DWORD written = 0;
    BOOL started = WriteFile(child->input, data, (DWORD)length, &written, &overlapped);
    if (!started) {
        DWORD error = GetLastError();
        if (error != ERROR_IO_PENDING) {
            CloseHandle(event);
            return -1;
        }
        DWORD waited = WaitForSingleObject(event, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
        if (waited != WAIT_OBJECT_0) {
            if (waited == WAIT_TIMEOUT) {
                CancelIoEx(child->input, &overlapped);
                DWORD transferred = 0;
                BOOL completed = GetOverlappedResult(child->input, &overlapped, &transferred, TRUE);
                CloseHandle(event);
                if (completed) {
                    return (long long)transferred;
                }
                return -2;
            }
            CancelIoEx(child->input, &overlapped);
            DWORD ignored = 0;
            GetOverlappedResult(child->input, &overlapped, &ignored, TRUE);
            CloseHandle(event);
            return -1;
        }
        if (!GetOverlappedResult(child->input, &overlapped, &written, FALSE)) {
            CloseHandle(event);
            return -1;
        }
    }
    CloseHandle(event);
    return (long long)written;
}

long long
mosaic_process_write(mosaic_process_handle handle, const unsigned char* data, size_t length) {
    return child_write_timeout((struct Child*)pointer_of(handle), data, length, -1);
}

long long mosaic_process_write_timeout(
    mosaic_process_handle handle,
    const unsigned char* data,
    size_t length,
    int timeout_ms
) {
    return child_write_timeout((struct Child*)pointer_of(handle), data, length, timeout_ms);
}

int mosaic_process_close_stdin(mosaic_process_handle handle) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    close_handle(&child->input);
    return 0;
}

static long long child_read(HANDLE descriptor, unsigned char* data, size_t length) {
    if (descriptor == NULL || (data == NULL && length != 0) || length > (size_t)UINT32_MAX) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    DWORD received = 0;
    if (!ReadFile(descriptor, data, (DWORD)length, &received, NULL)) {
        DWORD error = GetLastError();
        if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF) {
            return 0;
        }
        return -1;
    }
    return (long long)received;
}

long long
mosaic_process_read_stdout(mosaic_process_handle handle, unsigned char* data, size_t length) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    return child_read(child->output, data, length);
}

long long
mosaic_process_read_stderr(mosaic_process_handle handle, unsigned char* data, size_t length) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL) {
        return -1;
    }
    return child_read(child->error, data, length);
}

static long long child_read_timeout(
    struct Child* child,
    HANDLE descriptor,
    unsigned char* data,
    size_t length,
    int timeout_ms
) {
    if (child == NULL || descriptor == NULL || (data == NULL && length != 0) ||
        length > (size_t)UINT32_MAX) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    if (timeout_ms < 0) {
        return child_read(descriptor, data, length);
    }
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)(DWORD)timeout_ms;
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(descriptor, NULL, 0, NULL, &available, NULL)) {
            DWORD error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF) {
                return 0;
            }
            return -1;
        }
        if (available > 0) {
            return child_read(descriptor, data, length);
        }
        if (timeout_ms == 0 || GetTickCount64() >= deadline) {
            return -2;
        }
        Sleep(2);
    }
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
    if (child == NULL || child->process == NULL) {
        return -1;
    }
    return TerminateProcess(child->process, 1) ? 0 : -1;
}

int mosaic_process_terminate(mosaic_process_handle handle) {
    return mosaic_process_kill(handle);
}

int mosaic_process_signal(mosaic_process_handle handle, int signal_number) {
    (void)handle;
    (void)signal_number;
    return -2;
}

int mosaic_process_signal_group(mosaic_process_handle handle, int signal_number) {
    (void)handle;
    (void)signal_number;
    return -2;
}

static int terminate_group(struct Child* child) {
    if (child == NULL) {
        return -1;
    }
    if (child->job == NULL) {
        return -2;
    }
    return TerminateJobObject(child->job, 1) ? 0 : -1;
}

int mosaic_process_terminate_group(mosaic_process_handle handle) {
    return terminate_group((struct Child*)pointer_of(handle));
}

int mosaic_process_kill_group(mosaic_process_handle handle) {
    return terminate_group((struct Child*)pointer_of(handle));
}

static void fill_status(const struct Child* child, int* code, int* signal_number) {
    if (code != NULL) {
        *code = child->exit_code;
    }
    if (signal_number != NULL) {
        *signal_number = 0;
    }
}

int mosaic_process_wait_timeout(
    mosaic_process_handle handle,
    int timeout_ms,
    int* code,
    int* signal_number
) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL || child->process == NULL) {
        return -1;
    }
    if (child->reaped) {
        fill_status(child, code, signal_number);
        return 1;
    }
    DWORD timeout = timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms;
    DWORD waited = WaitForSingleObject(child->process, timeout);
    if (waited == WAIT_TIMEOUT) {
        return 0;
    }
    if (waited != WAIT_OBJECT_0) {
        return -1;
    }
    DWORD exit_code = 0;
    if (!GetExitCodeProcess(child->process, &exit_code)) {
        return -1;
    }
    child->reaped = 1;
    child->exit_code = (int)exit_code;
    fill_status(child, code, signal_number);
    return 1;
}

int mosaic_process_wait(mosaic_process_handle handle, int* code, int* signal_number) {
    struct Child* child = (struct Child*)pointer_of(handle);
    if (child == NULL || child->process == NULL) {
        return -1;
    }
    close_handle(&child->input);
    if (!child->reaped) {
        DWORD waited = WaitForSingleObject(child->process, INFINITE);
        if (waited == WAIT_FAILED) {
            close_handle(&child->output);
            close_handle(&child->error);
            close_handle(&child->process);
            close_handle(&child->job);
            free(child);
            return -1;
        }
        DWORD exit_code = 0;
        if (!GetExitCodeProcess(child->process, &exit_code)) {
            close_handle(&child->output);
            close_handle(&child->error);
            close_handle(&child->process);
            close_handle(&child->job);
            free(child);
            return -1;
        }
        child->reaped = 1;
        child->exit_code = (int)exit_code;
    }
    fill_status(child, code, signal_number);
    close_handle(&child->output);
    close_handle(&child->error);
    close_handle(&child->process);
    close_handle(&child->job);
    free(child);
    return 0;
}
