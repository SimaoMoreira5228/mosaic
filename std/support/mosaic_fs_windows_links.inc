int mosaic_fs_canonicalize_with(
    const char* path,
    int follow_links,
    char* out,
    size_t capacity,
    size_t* out_length
) {
    if (path == NULL || out == NULL) {
        return -1;
    }
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    DWORD open_flags = FILE_FLAG_BACKUP_SEMANTICS;
    if (!follow_links) {
        open_flags |= FILE_FLAG_OPEN_REPARSE_POINT;
    }
    HANDLE handle = CreateFileW(
        wide,
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        open_flags,
        NULL
    );
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_CANT_RESOLVE_FILENAME ? -3 : -1;
    }
    DWORD flags = FILE_NAME_NORMALIZED | VOLUME_NAME_DOS;
    DWORD needed = GetFinalPathNameByHandleW(handle, NULL, 0, flags);
    if (needed == 0) {
        DWORD error = GetLastError();
        CloseHandle(handle);
        return error == ERROR_CANT_RESOLVE_FILENAME ? -3 : -1;
    }
    wchar_t* resolved = (wchar_t*)malloc((size_t)needed * sizeof(wchar_t));
    if (resolved == NULL) {
        CloseHandle(handle);
        return -1;
    }
    DWORD written = GetFinalPathNameByHandleW(handle, resolved, needed, flags);
    DWORD error = GetLastError();
    CloseHandle(handle);
    if (written == 0 || written >= needed) {
        free(resolved);
        return error == ERROR_CANT_RESOLVE_FILENAME ? -3 : -1;
    }
    const wchar_t* rest = resolved;
    size_t rest_count = (size_t)written;
    const char* prefix = "";
    size_t prefix_length = 0;
    if (rest_count >= 8 && wcsncmp(rest, L"\\\\?\\UNC\\", 8) == 0) {
        prefix = "\\\\";
        prefix_length = 2;
        rest += 8;
        rest_count -= 8;
    } else if (rest_count >= 4 && wcsncmp(rest, L"\\\\?\\", 4) == 0) {
        rest += 4;
        rest_count -= 4;
    }
    int rest_bytes = WideCharToMultiByte(CP_UTF8, 0, rest, (int)rest_count, NULL, 0, NULL, NULL);
    if (rest_bytes < 0) {
        free(resolved);
        return -1;
    }
    size_t total = prefix_length + (size_t)rest_bytes;
    if (out_length != NULL) {
        *out_length = total;
    }
    if (capacity <= total) {
        free(resolved);
        return -2;
    }
    if (prefix_length != 0) {
        memcpy(out, prefix, prefix_length);
    }
    if (rest_bytes > 0) {
        WideCharToMultiByte(
            CP_UTF8,
            0,
            rest,
            (int)rest_count,
            out + prefix_length,
            rest_bytes,
            NULL,
            NULL
        );
    }
    out[total] = '\0';
    free(resolved);
    return 0;
}

int mosaic_fs_canonicalize(const char* path, char* out, size_t capacity, size_t* out_length) {
    return mosaic_fs_canonicalize_with(path, 1, out, capacity, out_length);
}

static int valid_xattr_name(const char* name, size_t length) {
    if (name == NULL || length == 0) {
        return 0;
    }
    size_t index = 0;
    while (index < length) {
        const unsigned char byte = (unsigned char)name[index];
        if (byte == 0 || byte == ':' || byte == '/' || byte == '\\') {
            return 0;
        }
        index += 1;
    }
    return 1;
}

static wchar_t* xattr_stream_path(const char* path, const char* name, size_t name_length) {
    if (path == NULL || !valid_xattr_name(name, name_length)) {
        return NULL;
    }
    wchar_t* base = utf8_text_to_wide(path);
    if (base == NULL) {
        return NULL;
    }
    wchar_t* suffix = utf8_to_wide(name, name_length);
    if (suffix == NULL) {
        free(base);
        return NULL;
    }
    size_t base_length = wcslen(base);
    size_t suffix_length = wcslen(suffix);
    wchar_t* combined = (wchar_t*)malloc((base_length + suffix_length + 2) * sizeof(wchar_t));
    if (combined == NULL) {
        free(base);
        free(suffix);
        return NULL;
    }
    memcpy(combined, base, base_length * sizeof(wchar_t));
    combined[base_length] = L':';
    memcpy(combined + base_length + 1, suffix, (suffix_length + 1) * sizeof(wchar_t));
    free(base);
    free(suffix);
    return combined;
}

int mosaic_fs_get_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    unsigned char* value,
    size_t capacity,
    size_t* value_length
) {
    if (value_length == NULL || (value == NULL && capacity != 0)) {
        return -1;
    }
    wchar_t* wide = xattr_stream_path(path, name, name_length);
    if (wide == NULL) {
        return -1;
    }
    HANDLE handle = CreateFileW(
        wide,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    DWORD open_error = GetLastError();
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        return open_error == ERROR_FILE_NOT_FOUND || open_error == ERROR_PATH_NOT_FOUND ? 0 : -1;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(handle, &size) || size.QuadPart < 0 ||
        (unsigned long long)size.QuadPart > (unsigned long long)SIZE_MAX) {
        CloseHandle(handle);
        return -1;
    }
    const size_t length = (size_t)size.QuadPart;
    *value_length = length;
    if (capacity < length) {
        CloseHandle(handle);
        return -2;
    }
    size_t offset = 0;
    while (offset < length) {
        const size_t remaining = length - offset;
        const DWORD chunk = remaining > (size_t)UINT32_MAX ? UINT32_MAX : (DWORD)remaining;
        DWORD received = 0;
        if (!ReadFile(handle, value + offset, chunk, &received, NULL) || received == 0) {
            CloseHandle(handle);
            return -1;
        }
        offset += (size_t)received;
    }
    CloseHandle(handle);
    return 1;
}

int mosaic_fs_set_xattr(
    const char* path,
    const char* name,
    size_t name_length,
    const unsigned char* value,
    size_t value_length
) {
    if (path == NULL || (value == NULL && value_length != 0)) {
        return -1;
    }
    wchar_t* base = utf8_text_to_wide(path);
    if (base == NULL) {
        return -1;
    }
    DWORD attributes = GetFileAttributesW(base);
    free(base);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return -1;
    }
    wchar_t* wide = xattr_stream_path(path, name, name_length);
    if (wide == NULL) {
        return -1;
    }
    HANDLE handle = CreateFileW(
        wide,
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    size_t offset = 0;
    while (offset < value_length) {
        const size_t remaining = value_length - offset;
        const DWORD chunk = remaining > (size_t)UINT32_MAX ? UINT32_MAX : (DWORD)remaining;
        DWORD written = 0;
        if (!WriteFile(handle, value + offset, chunk, &written, NULL) || written == 0) {
            CloseHandle(handle);
            return -1;
        }
        offset += (size_t)written;
    }
    CloseHandle(handle);
    return 0;
}

int mosaic_fs_remove_xattr(const char* path, const char* name, size_t name_length) {
    wchar_t* wide = xattr_stream_path(path, name, name_length);
    if (wide == NULL) {
        return -1;
    }
    BOOL removed = DeleteFileW(wide);
    free(wide);
    return removed ? 0 : -1;
}

static int stream_name_parts(const wchar_t* stream, const wchar_t** start, size_t* length) {
    if (stream == NULL || stream[0] != L':') {
        return -1;
    }
    const wchar_t* name = stream + 1;
    const wchar_t* colon = wcschr(name, L':');
    if (colon == NULL) {
        *start = name;
        *length = wcslen(name);
        return 0;
    }
    if (wcscmp(colon, L":$DATA") != 0) {
        return -1;
    }
    *start = name;
    *length = (size_t)(colon - name);
    return 0;
}

static int collect_streams(const wchar_t* base, char* out, size_t capacity, size_t* length) {
    *length = 0;
    WIN32_FIND_STREAM_DATA data;
    HANDLE find = FindFirstStreamW(base, FindStreamInfoStandard, &data, 0);
    if (find == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        if (error == ERROR_HANDLE_EOF || error == ERROR_FILE_NOT_FOUND ||
            error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_FUNCTION) {
            return 0;
        }
        return -1;
    }
    size_t total = 0;
    int status = 0;
    for (;;) {
        const wchar_t* start = NULL;
        size_t wide_length = 0;
        if (stream_name_parts(data.cStreamName, &start, &wide_length) == 0 && wide_length != 0) {
            wchar_t* temp = (wchar_t*)malloc((wide_length + 1) * sizeof(wchar_t));
            if (temp == NULL) {
                status = -1;
                break;
            }
            memcpy(temp, start, wide_length * sizeof(wchar_t));
            temp[wide_length] = L'\0';
            size_t utf8_length = 0;
            char* utf8 = wide_to_utf8(temp, &utf8_length);
            free(temp);
            if (utf8 == NULL) {
                status = -1;
                break;
            }
            if (total + utf8_length + 1 <= capacity) {
                memcpy(out + total, utf8, utf8_length);
                out[total + utf8_length] = '\0';
            }
            total += utf8_length + 1;
            free(utf8);
        }
        if (!FindNextStreamW(find, &data)) {
            DWORD error = GetLastError();
            if (error != ERROR_HANDLE_EOF) {
                status = -1;
            }
            break;
        }
    }
    FindClose(find);
    *length = total;
    if (status != 0) {
        return status;
    }
    if (capacity < total) {
        return -2;
    }
    return 0;
}

int mosaic_fs_list_xattrs(const char* path, char* names, size_t capacity, size_t* names_length) {
    if (path == NULL || names_length == NULL || (names == NULL && capacity != 0)) {
        return -1;
    }
    wchar_t* base = utf8_text_to_wide(path);
    if (base == NULL) {
        return -1;
    }
    const int status = collect_streams(base, names, capacity, names_length);
    free(base);
    return status;
}

static int create_symbolic_link(const char* target, const char* link_path, int directory) {
    if (target == NULL || link_path == NULL) {
        return -1;
    }
    wchar_t* target_wide = utf8_text_to_wide(target);
    wchar_t* link_wide = utf8_text_to_wide(link_path);
    if (target_wide == NULL || link_wide == NULL) {
        free(target_wide);
        free(link_wide);
        return -1;
    }
    DWORD flags = directory ? SYMBOLIC_LINK_FLAG_DIRECTORY : SYMBOLIC_LINK_FLAG_FILE;
#ifdef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
    flags |= SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
#endif
    BOOL created = CreateSymbolicLinkW(link_wide, target_wide, flags);
    free(target_wide);
    free(link_wide);
    return created ? 0 : -1;
}

int mosaic_fs_symlink_file(const char* target, const char* link_path) {
    return create_symbolic_link(target, link_path, 0);
}

int mosaic_fs_symlink_directory(const char* target, const char* link_path) {
    return create_symbolic_link(target, link_path, 1);
}

int mosaic_fs_read_link(const char* path, char* out, size_t capacity, size_t* out_length) {
    if (path == NULL || out == NULL) {
        return -1;
    }
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    HANDLE handle = CreateFileW(
        wide,
        0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        NULL
    );
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    DWORD buffer_size = 16384;
    unsigned char* raw = (unsigned char*)malloc(buffer_size);
    if (raw == NULL) {
        CloseHandle(handle);
        return -1;
    }
    DWORD returned = 0;
    BOOL read = DeviceIoControl(
        handle,
        FSCTL_GET_REPARSE_POINT,
        NULL,
        0,
        raw,
        buffer_size,
        &returned,
        NULL
    );
    CloseHandle(handle);
    if (!read || returned < 16) {
        free(raw);
        return -1;
    }
    DWORD tag = *(const DWORD*)raw;
    size_t path_base = 0;
    unsigned long long offset = 0;
    unsigned long long length = 0;
    if (tag == (DWORD)IO_REPARSE_TAG_SYMLINK) {
        path_base = 20;
        WORD print_offset = *(const WORD*)(raw + 12);
        WORD print_length = *(const WORD*)(raw + 14);
        WORD substitute_offset = *(const WORD*)(raw + 8);
        WORD substitute_length = *(const WORD*)(raw + 10);
        if (print_length != 0) {
            offset = print_offset;
            length = print_length;
        } else {
            offset = substitute_offset;
            length = substitute_length;
        }
    } else if (tag == (DWORD)IO_REPARSE_TAG_MOUNT_POINT) {
        path_base = 16;
        WORD print_offset = *(const WORD*)(raw + 12);
        WORD print_length = *(const WORD*)(raw + 14);
        WORD substitute_offset = *(const WORD*)(raw + 8);
        WORD substitute_length = *(const WORD*)(raw + 10);
        if (print_length != 0) {
            offset = print_offset;
            length = print_length;
        } else {
            offset = substitute_offset;
            length = substitute_length;
        }
    } else {
        free(raw);
        return -1;
    }
    if ((size_t)returned < path_base || (offset + length) % 2 != 0 ||
        offset + length > (unsigned long long)((size_t)returned - path_base)) {
        free(raw);
        return -1;
    }
    const wchar_t* target = (const wchar_t*)(raw + path_base + (size_t)offset);
    int wide_count = (int)(length / 2);
    int utf8_length = WideCharToMultiByte(CP_UTF8, 0, target, wide_count, NULL, 0, NULL, NULL);
    if (utf8_length < 0) {
        free(raw);
        return -1;
    }
    if (out_length != NULL) {
        *out_length = (size_t)utf8_length;
    }
    if (capacity <= (size_t)utf8_length) {
        free(raw);
        return -2;
    }
    if (utf8_length > 0) {
        WideCharToMultiByte(CP_UTF8, 0, target, wide_count, out, utf8_length, NULL, NULL);
    }
    out[utf8_length] = '\0';
    free(raw);
    return 0;
}
