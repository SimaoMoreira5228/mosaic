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
            free(child);
            return -1;
        }
        DWORD exit_code = 0;
        if (!GetExitCodeProcess(child->process, &exit_code)) {
            close_handle(&child->output);
            close_handle(&child->error);
            close_handle(&child->process);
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
    free(child);
    return 0;
}
