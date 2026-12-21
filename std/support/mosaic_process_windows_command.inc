static wchar_t* wide_copy(const wchar_t* text, size_t length) {
    wchar_t* copy = (wchar_t*)malloc((length + 1) * sizeof(wchar_t));
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, text, (length + 1) * sizeof(wchar_t));
    return copy;
}

static wchar_t* utf8_to_wide(const char* text, size_t length) {
    if (text == NULL && length == 0) {
        wchar_t* empty = (wchar_t*)malloc(sizeof(wchar_t));
        if (empty != NULL) {
            empty[0] = L'\0';
        }
        return empty;
    }
    if (text == NULL || length > (size_t)INT32_MAX ||
        (length != 0 && memchr(text, '\0', length) != NULL)) {
        return NULL;
    }
    int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)length, NULL, 0);
    if (needed < 0) {
        return NULL;
    }
    wchar_t* wide = (wchar_t*)malloc(((size_t)needed + 1) * sizeof(wchar_t));
    if (wide == NULL) {
        return NULL;
    }
    if (needed != 0 &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)length, wide, needed) !=
            needed) {
        free(wide);
        return NULL;
    }
    wide[needed] = L'\0';
    return wide;
}

static wchar_t* text_to_wide(const char* text) {
    return utf8_to_wide(text, strlen(text));
}

static int buffer_reserve(struct WideBuffer* buffer, size_t additional) {
    if (buffer->length + additional <= buffer->capacity) {
        return 0;
    }
    size_t capacity = buffer->capacity == 0 ? 64 : buffer->capacity * 2;
    while (capacity < buffer->length + additional) {
        capacity *= 2;
    }
    wchar_t* grown = (wchar_t*)realloc(buffer->data, capacity * sizeof(wchar_t));
    if (grown == NULL) {
        return -1;
    }
    buffer->data = grown;
    buffer->capacity = capacity;
    return 0;
}

static int buffer_push(struct WideBuffer* buffer, wchar_t value) {
    if (buffer_reserve(buffer, 1) != 0) {
        return -1;
    }
    buffer->data[buffer->length] = value;
    buffer->length += 1;
    return 0;
}

static int buffer_append(struct WideBuffer* buffer, const wchar_t* text, size_t length) {
    if (buffer_reserve(buffer, length) != 0) {
        return -1;
    }
    memcpy(buffer->data + buffer->length, text, length * sizeof(wchar_t));
    buffer->length += length;
    return 0;
}

static void buffer_free(struct WideBuffer* buffer) {
    free(buffer->data);
    buffer->data = NULL;
    buffer->length = 0;
    buffer->capacity = 0;
}

static int find_environment(const struct Command* command, const wchar_t* key, size_t key_length) {
    size_t index = 0;
    while (index < command->environment_count) {
        const struct EnvironmentEntry* entry = &command->environment[index];
        if (wcslen(entry->key) == key_length && _wcsnicmp(entry->key, key, key_length) == 0) {
            return (int)index;
        }
        index += 1;
    }
    return -1;
}

static int append_argument(struct WideBuffer* buffer, const wchar_t* argument) {
    if (buffer->length != 0 && buffer_push(buffer, L' ') != 0) {
        return -1;
    }
    int quoted = argument[0] == L'\0';
    const wchar_t* cursor = argument;
    while (*cursor != L'\0') {
        if (*cursor == L' ' || *cursor == L'\t' || *cursor == L'"') {
            quoted = 1;
            break;
        }
        cursor += 1;
    }
    if (quoted && buffer_push(buffer, L'"') != 0) {
        return -1;
    }
    size_t backslashes = 0;
    cursor = argument;
    while (*cursor != L'\0') {
        if (*cursor == L'\\') {
            backslashes += 1;
            cursor += 1;
            continue;
        }
        if (*cursor == L'"') {
            size_t count = backslashes * 2 + 1;
            size_t index = 0;
            while (index < count) {
                if (buffer_push(buffer, L'\\') != 0) {
                    return -1;
                }
                index += 1;
            }
            backslashes = 0;
            if (buffer_push(buffer, L'"') != 0) {
                return -1;
            }
            cursor += 1;
            continue;
        }
        size_t index = 0;
        while (index < backslashes) {
            if (buffer_push(buffer, L'\\') != 0) {
                return -1;
            }
            index += 1;
        }
        backslashes = 0;
        if (buffer_push(buffer, *cursor) != 0) {
            return -1;
        }
        cursor += 1;
    }
    if (quoted) {
        size_t index = 0;
        while (index < backslashes * 2) {
            if (buffer_push(buffer, L'\\') != 0) {
                return -1;
            }
            index += 1;
        }
        if (buffer_push(buffer, L'"') != 0) {
            return -1;
        }
    } else {
        size_t index = 0;
        while (index < backslashes) {
            if (buffer_push(buffer, L'\\') != 0) {
                return -1;
            }
            index += 1;
        }
    }
    return 0;
}

static int append_wide_argument(mosaic_process_handle handle, wchar_t* argument) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || argument == NULL) {
        free(argument);
        return -1;
    }
    if (command->count + 1 >= command->capacity) {
        size_t next = command->capacity * 2;
        wchar_t** grown = (wchar_t**)realloc(command->arguments, next * sizeof(wchar_t*));
        if (grown == NULL) {
            free(argument);
            return -1;
        }
        command->arguments = grown;
        command->capacity = next;
    }
    command->arguments[command->count] = argument;
    command->count += 1;
    command->arguments[command->count] = NULL;
    return 0;
}

mosaic_process_handle mosaic_process_command_new(const char* program, size_t program_length) {
    if (program == NULL || program_length == 0) {
        return 0;
    }
    wchar_t* wide = utf8_to_wide(program, program_length);
    if (wide == NULL) {
        return 0;
    }
    struct Command* command = (struct Command*)calloc(1, sizeof(struct Command));
    if (command == NULL) {
        free(wide);
        return 0;
    }
    command->capacity = 4;
    command->arguments = (wchar_t**)calloc(command->capacity, sizeof(wchar_t*));
    if (command->arguments == NULL) {
        free(wide);
        free(command);
        return 0;
    }
    command->arguments[0] = wide;
    command->count = 1;
    return handle_of(command);
}

int mosaic_process_command_arg(mosaic_process_handle handle, const char* argument, size_t length) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || (argument == NULL && length != 0)) {
        return -1;
    }
    return append_wide_argument(handle, utf8_to_wide(argument, length));
}

int mosaic_process_command_cwd(mosaic_process_handle handle, const char* path, size_t length) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || path == NULL || length == 0) {
        return -1;
    }
    wchar_t* wide = utf8_to_wide(path, length);
    if (wide == NULL) {
        return -1;
    }
    free(command->cwd);
    command->cwd = wide;
    return 0;
}

int mosaic_process_command_env(
    mosaic_process_handle handle,
    const char* key,
    size_t key_length,
    const char* value,
    size_t value_length
) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || key == NULL || key_length == 0 || memchr(key, '=', key_length) != NULL) {
        return -1;
    }
    wchar_t* wide_key = utf8_to_wide(key, key_length);
    wchar_t* wide_value = utf8_to_wide(value, value_length);
    if (wide_key == NULL || wide_value == NULL) {
        free(wide_key);
        free(wide_value);
        return -1;
    }
    int existing = find_environment(command, wide_key, wcslen(wide_key));
    if (existing >= 0) {
        free(command->environment[existing].value);
        command->environment[existing].value = wide_value;
        free(wide_key);
        return 0;
    }
    if (command->environment_count == command->environment_capacity) {
        size_t next = command->environment_capacity == 0 ? 4 : command->environment_capacity * 2;
        struct EnvironmentEntry* grown = (struct EnvironmentEntry*)
            realloc(command->environment, next * sizeof(struct EnvironmentEntry));
        if (grown == NULL) {
            free(wide_key);
            free(wide_value);
            return -1;
        }
        command->environment = grown;
        command->environment_capacity = next;
    }
    command->environment[command->environment_count].key = wide_key;
    command->environment[command->environment_count].value = wide_value;
    command->environment_count += 1;
    return 0;
}

int mosaic_process_command_process_group(mosaic_process_handle handle) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL) {
        return -1;
    }
    command->process_group = 1;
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

static int create_pipe(HANDLE* read_end, HANDLE* write_end, int parent_reads) {
    SECURITY_ATTRIBUTES attributes;
    memset(&attributes, 0, sizeof(attributes));
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    if (!CreatePipe(read_end, write_end, &attributes, 0)) {
        *read_end = NULL;
        *write_end = NULL;
        return -1;
    }
    HANDLE parent_end = parent_reads ? *read_end : *write_end;
    if (!SetHandleInformation(parent_end, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(*read_end);
        CloseHandle(*write_end);
        *read_end = NULL;
        *write_end = NULL;
        return -1;
    }
    return 0;
}

static int create_input_pipe(HANDLE* read_end, HANDLE* write_end) {
    static volatile LONG counter = 0;
    wchar_t name[96];
    LONG sequence = InterlockedIncrement(&counter);
    _snwprintf(
        name,
        96,
        L"\\\\.\\pipe\\mosaic-stdin-%lu-%ld",
        (unsigned long)GetCurrentProcessId(),
        sequence
    );
    name[95] = L'\0';
    HANDLE server = CreateNamedPipeW(
        name,
        PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1,
        65536,
        65536,
        0,
        NULL
    );
    if (server == INVALID_HANDLE_VALUE) {
        *read_end = NULL;
        *write_end = NULL;
        return -1;
    }
    SECURITY_ATTRIBUTES attributes;
    memset(&attributes, 0, sizeof(attributes));
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    HANDLE client = CreateFileW(name, GENERIC_READ, 0, &attributes, OPEN_EXISTING, 0, NULL);
    if (client == INVALID_HANDLE_VALUE) {
        CloseHandle(server);
        *read_end = NULL;
        *write_end = NULL;
        return -1;
    }
    HANDLE event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (event == NULL) {
        CloseHandle(client);
        CloseHandle(server);
        *read_end = NULL;
        *write_end = NULL;
        return -1;
    }
    OVERLAPPED overlapped;
    memset(&overlapped, 0, sizeof(overlapped));
    overlapped.hEvent = event;
    BOOL connected = ConnectNamedPipe(server, &overlapped);
    if (!connected) {
        DWORD error = GetLastError();
        int failed = 0;
        if (error == ERROR_IO_PENDING) {
            DWORD waited = WaitForSingleObject(event, INFINITE);
            DWORD ignored = 0;
            if (waited != WAIT_OBJECT_0 ||
                !GetOverlappedResult(server, &overlapped, &ignored, FALSE)) {
                failed = 1;
            }
        } else if (error != ERROR_PIPE_CONNECTED) {
            failed = 1;
        }
        if (failed) {
            CloseHandle(event);
            CloseHandle(client);
            CloseHandle(server);
            *read_end = NULL;
            *write_end = NULL;
            return -1;
        }
    }
    CloseHandle(event);
    *read_end = client;
    *write_end = server;
    return 0;
}

static int compare_environment(const void* left, const void* right) {
    const wchar_t* first = *(wchar_t* const*)left;
    const wchar_t* second = *(wchar_t* const*)right;
    return _wcsicmp(first, second);
}

static wchar_t* build_environment(const struct Command* command) {
    if (command->environment_count == 0) {
        return NULL;
    }
    wchar_t* current = GetEnvironmentStringsW();
    if (current == NULL) {
        return NULL;
    }
    struct WideBuffer buffer = {NULL, 0, 0};
    const wchar_t* cursor = current;
    while (*cursor != L'\0') {
        size_t length = wcslen(cursor);
        const wchar_t* equals = wcschr(cursor, L'=');
        size_t key_length = equals == NULL ? length : (size_t)(equals - cursor);
        if (find_environment(command, cursor, key_length) < 0) {
            if (buffer_append(&buffer, cursor, length + 1) != 0) {
                FreeEnvironmentStringsW(current);
                buffer_free(&buffer);
                return NULL;
            }
        }
        cursor += length + 1;
    }
    FreeEnvironmentStringsW(current);
    size_t index = 0;
    while (index < command->environment_count) {
        const struct EnvironmentEntry* entry = &command->environment[index];
        if (buffer_append(&buffer, entry->key, wcslen(entry->key)) != 0 ||
            buffer_push(&buffer, L'=') != 0 ||
            buffer_append(&buffer, entry->value, wcslen(entry->value)) != 0 ||
            buffer_push(&buffer, L'\0') != 0) {
            buffer_free(&buffer);
            return NULL;
        }
        index += 1;
    }
    if (buffer_push(&buffer, L'\0') != 0) {
        buffer_free(&buffer);
        return NULL;
    }
    size_t entry_count = 0;
    cursor = buffer.data;
    while (*cursor != L'\0') {
        entry_count += 1;
        cursor += wcslen(cursor) + 1;
    }
    wchar_t** entries = (wchar_t**)malloc(entry_count * sizeof(wchar_t*));
    if (entries == NULL) {
        buffer_free(&buffer);
        return NULL;
    }
    size_t entry_index = 0;
    cursor = buffer.data;
    while (*cursor != L'\0') {
        entries[entry_index] = (wchar_t*)cursor;
        entry_index += 1;
        cursor += wcslen(cursor) + 1;
    }
    qsort(entries, entry_count, sizeof(wchar_t*), compare_environment);
    struct WideBuffer sorted = {NULL, 0, 0};
    entry_index = 0;
    while (entry_index < entry_count) {
        if (buffer_append(&sorted, entries[entry_index], wcslen(entries[entry_index]) + 1) != 0) {
            free(entries);
            buffer_free(&sorted);
            buffer_free(&buffer);
            return NULL;
        }
        entry_index += 1;
    }
    if (buffer_push(&sorted, L'\0') != 0) {
        free(entries);
        buffer_free(&sorted);
        buffer_free(&buffer);
        return NULL;
    }
    free(entries);
    buffer_free(&buffer);
    return sorted.data;
}

mosaic_process_handle mosaic_process_command_spawn(mosaic_process_handle handle) {
    struct Command* command = (struct Command*)pointer_of(handle);
    if (command == NULL || command->count == 0) {
        return 0;
    }
    struct WideBuffer line = {NULL, 0, 0};
    size_t index = 0;
    while (index < command->count) {
        if (append_argument(&line, command->arguments[index]) != 0) {
            buffer_free(&line);
            return 0;
        }
        index += 1;
    }
    if (buffer_push(&line, L'\0') != 0) {
        buffer_free(&line);
        return 0;
    }
    wchar_t* environment = build_environment(command);
    if (command->environment_count != 0 && environment == NULL) {
        buffer_free(&line);
        return 0;
    }

    HANDLE input_read = NULL;
    HANDLE input_write = NULL;
    HANDLE output_read = NULL;
    HANDLE output_write = NULL;
    HANDLE error_read = NULL;
    HANDLE error_write = NULL;
    HANDLE job = NULL;
    if (command->process_group) {
        job = CreateJobObjectW(NULL, NULL);
        if (job == NULL) {
            free(environment);
            buffer_free(&line);
            return 0;
        }
    }
    if (create_input_pipe(&input_read, &input_write) != 0 ||
        create_pipe(&output_read, &output_write, 1) != 0 ||
        create_pipe(&error_read, &error_write, 1) != 0) {
        close_handle(&input_read);
        close_handle(&input_write);
        close_handle(&output_read);
        close_handle(&output_write);
        close_handle(&error_read);
        close_handle(&error_write);
        close_handle(&job);
        free(environment);
        buffer_free(&line);
        return 0;
    }

    STARTUPINFOW startup;
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input_read;
    startup.hStdOutput = output_write;
    startup.hStdError = error_write;
    PROCESS_INFORMATION process;
    memset(&process, 0, sizeof(process));
    DWORD creation = CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW;
    if (job != NULL) {
        creation |= CREATE_SUSPENDED;
    }
    BOOL created = CreateProcessW(
        NULL,
        line.data,
        NULL,
        NULL,
        TRUE,
        creation,
        environment,
        command->cwd,
        &startup,
        &process
    );
    free(environment);
    buffer_free(&line);
    close_handle(&input_read);
    close_handle(&output_write);
    close_handle(&error_write);
    if (!created) {
        close_handle(&input_write);
        close_handle(&output_read);
        close_handle(&error_read);
        close_handle(&job);
        return 0;
    }
    if (job != NULL) {
        if (!AssignProcessToJobObject(job, process.hProcess) ||
            ResumeThread(process.hThread) == (DWORD)-1) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, INFINITE);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            close_handle(&input_write);
            close_handle(&output_read);
            close_handle(&error_read);
            close_handle(&job);
            return 0;
        }
    }
    CloseHandle(process.hThread);
    struct Child* child = (struct Child*)calloc(1, sizeof(struct Child));
    if (child == NULL) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
        CloseHandle(process.hProcess);
        close_handle(&input_write);
        close_handle(&output_read);
        close_handle(&error_read);
        close_handle(&job);
        return 0;
    }
    child->process = process.hProcess;
    child->input = input_write;
    child->output = output_read;
    child->error = error_read;
    child->job = job;
    return handle_of(child);
}
