int mosaic_fs_canonicalize(const char* path, char* out, size_t capacity, size_t* out_length) {
    if (path == NULL || out == NULL) {
        return -1;
    }
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    HANDLE handle = CreateFileW(
        wide,
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,
        NULL
    );
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    DWORD flags = FILE_NAME_NORMALIZED | VOLUME_NAME_DOS;
    DWORD needed = GetFinalPathNameByHandleW(handle, NULL, 0, flags);
    if (needed == 0) {
        CloseHandle(handle);
        return -1;
    }
    wchar_t* resolved = (wchar_t*)malloc((size_t)needed * sizeof(wchar_t));
    if (resolved == NULL) {
        CloseHandle(handle);
        return -1;
    }
    DWORD written = GetFinalPathNameByHandleW(handle, resolved, needed, flags);
    CloseHandle(handle);
    if (written == 0 || written >= needed) {
        free(resolved);
        return -1;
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
