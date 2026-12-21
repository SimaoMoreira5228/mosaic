static long long monotonic_ms(void) {
    struct timespec timestamp;
    clock_gettime(CLOCK_MONOTONIC, &timestamp);
    return (long long)timestamp.tv_sec * 1000LL + timestamp.tv_nsec / 1000000LL;
}

static int wait_writable(int descriptor, int timeout_ms) {
    if (timeout_ms < 0) {
        for (;;) {
            struct pollfd entry;
            entry.fd = descriptor;
            entry.events = POLLOUT;
            entry.revents = 0;
            int ready = poll(&entry, 1, -1);
            if (ready < 0 && errno == EINTR) {
                continue;
            }
            return ready < 0 ? -1 : 1;
        }
    }
    long long deadline = monotonic_ms() + timeout_ms;
    for (;;) {
        long long remaining = deadline - monotonic_ms();
        if (remaining < 0) {
            remaining = 0;
        }
        int wait = remaining > INT_MAX ? INT_MAX : (int)remaining;
        struct pollfd entry;
        entry.fd = descriptor;
        entry.events = POLLOUT;
        entry.revents = 0;
        int ready = poll(&entry, 1, wait);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (ready > 0) {
            return 1;
        }
        if (monotonic_ms() >= deadline) {
            return 0;
        }
    }
}

static long long
child_write_timeout(struct Child* child, const unsigned char* data, size_t length, int timeout_ms) {
    if (child == NULL || child->input < 0 || (data == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    long long deadline = timeout_ms < 0 ? 0 : monotonic_ms() + timeout_ms;
    for (;;) {
        ssize_t written = write(child->input, data, length);
        if (written >= 0) {
            return (long long)written;
        }
        if (errno == EINTR) {
            if (timeout_ms >= 0 && monotonic_ms() >= deadline) {
                return -2;
            }
            continue;
        }
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            return -1;
        }
        int wait = -1;
        if (timeout_ms >= 0) {
            long long remaining = deadline - monotonic_ms();
            if (remaining <= 0) {
                return -2;
            }
            wait = remaining > INT_MAX ? INT_MAX : (int)remaining;
        }
        int ready = wait_writable(child->input, wait);
        if (ready < 0) {
            return -1;
        }
        if (ready == 0) {
            return -2;
        }
    }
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

static int group_signal(const struct Child* child, int signal_number) {
    if (child == NULL) {
        return -1;
    }
    if (child->process_group <= 0) {
        return -2;
    }
    if (signal_number < 0) {
        return -1;
    }
    return kill(-child->process_group, signal_number) == 0 ? 0 : -1;
}

int mosaic_process_signal_group(mosaic_process_handle handle, int signal_number) {
    return group_signal((struct Child*)pointer_of(handle), signal_number);
}

int mosaic_process_terminate_group(mosaic_process_handle handle) {
    return group_signal((struct Child*)pointer_of(handle), SIGTERM);
}

int mosaic_process_kill_group(mosaic_process_handle handle) {
    return group_signal((struct Child*)pointer_of(handle), SIGKILL);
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
