#define WIN32_LEAN_AND_MEAN
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <windows.h>

struct mosaic_directory {
    HANDLE handle;
    int first;
    int finished;
    WIN32_FIND_DATAW entry;
};

struct mosaic_mapping {
    HANDLE file;
    HANDLE mapping;
    unsigned char* data;
    size_t length;
    int writable;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

static wchar_t* utf8_to_wide(const char* text, size_t length) {
    if (text == NULL && length == 0) {
        wchar_t* empty = (wchar_t*)malloc(sizeof(wchar_t));
        if (empty != NULL) {
            empty[0] = L'\0';
        }
        return empty;
    }
    if (text == NULL || length > (size_t)INT_MAX) {
        return NULL;
    }
    int wide_length =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)length, NULL, 0);
    if (wide_length <= 0) {
        return NULL;
    }
    wchar_t* wide = (wchar_t*)malloc(((size_t)wide_length + 1) * sizeof(wchar_t));
    if (wide == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)length, wide, wide_length) !=
        wide_length) {
        free(wide);
        return NULL;
    }
    wide[wide_length] = L'\0';
    return wide;
}

static wchar_t* utf8_text_to_wide(const char* text) {
    return utf8_to_wide(text, strlen(text));
}

static char* wide_to_utf8(const wchar_t* wide, size_t* out_length) {
    int length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (length <= 0) {
        return NULL;
    }
    char* text = (char*)malloc((size_t)length);
    if (text == NULL) {
        return NULL;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, length, NULL, NULL) != length) {
        free(text);
        return NULL;
    }
    if (out_length != NULL) {
        *out_length = (size_t)length - 1;
    }
    return text;
}

static wchar_t* wide_path_join(const wchar_t* base, const wchar_t* name) {
    size_t base_length = wcslen(base);
    size_t name_length = wcslen(name);
    int separator =
        base_length > 0 && base[base_length - 1] != L'\\' && base[base_length - 1] != L'/';
    size_t total = base_length + (size_t)separator + name_length;
    wchar_t* joined = (wchar_t*)malloc((total + 1) * sizeof(wchar_t));
    if (joined == NULL) {
        return NULL;
    }
    memcpy(joined, base, base_length * sizeof(wchar_t));
    size_t offset = base_length;
    if (separator) {
        joined[offset] = L'\\';
        offset += 1;
    }
    memcpy(joined + offset, name, (name_length + 1) * sizeof(wchar_t));
    return joined;
}

int mosaic_fs_metadata(
    const char* path,
    int follow_links,
    unsigned long long* size,
    long long* modified_ns,
    unsigned long long* inode,
    unsigned int* mode,
    int* kind
) {
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    DWORD flags = FILE_FLAG_BACKUP_SEMANTICS;
    if (!follow_links) {
        flags |= FILE_FLAG_OPEN_REPARSE_POINT;
    }
    HANDLE handle = CreateFileW(
        wide,
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        flags,
        NULL
    );
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(handle, &info)) {
        CloseHandle(handle);
        return -1;
    }
    CloseHandle(handle);

    ULARGE_INTEGER file_size;
    file_size.LowPart = info.nFileSizeLow;
    file_size.HighPart = info.nFileSizeHigh;
    ULARGE_INTEGER file_index;
    file_index.LowPart = info.nFileIndexLow;
    file_index.HighPart = info.nFileIndexHigh;
    ULARGE_INTEGER timestamp;
    timestamp.LowPart = info.ftLastWriteTime.dwLowDateTime;
    timestamp.HighPart = info.ftLastWriteTime.dwHighDateTime;

    if (size != NULL) {
        *size = file_size.QuadPart;
    }
    if (modified_ns != NULL) {
        const unsigned long long epoch = 116444736000000000ULL;
        if (timestamp.QuadPart >= epoch) {
            *modified_ns = (long long)((timestamp.QuadPart - epoch) * 100ULL);
        } else {
            *modified_ns = -(long long)((epoch - timestamp.QuadPart) * 100ULL);
        }
    }
    if (inode != NULL) {
        *inode = file_index.QuadPart;
    }
    int file_kind = MOSAIC_FS_KIND_FILE;
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        file_kind = MOSAIC_FS_KIND_SYMLINK;
    } else if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        file_kind = MOSAIC_FS_KIND_DIRECTORY;
    }
    if (kind != NULL) {
        *kind = file_kind;
    }
    if (mode != NULL) {
        unsigned int bits = (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0 ? 0444U : 0666U;
        if (file_kind == MOSAIC_FS_KIND_DIRECTORY) {
            bits |= 0111U;
        }
        *mode = bits;
    }
    return 0;
}

void* mosaic_fs_file_open(const char* path, int create) {
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return NULL;
    }
    FILE* stream = _wfopen(wide, create ? L"wb" : L"rb");
    free(wide);
    return stream;
}

void* mosaic_fs_file_temporary(void) {
    return tmpfile();
}

long long mosaic_fs_file_read(void* stream, unsigned char* buffer, size_t length) {
    if (stream == NULL || (buffer == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    size_t count = fread(buffer, 1, length, (FILE*)stream);
    if (count == 0 && ferror((FILE*)stream) != 0) {
        return -1;
    }
    return (long long)count;
}

long long mosaic_fs_file_write(void* stream, const unsigned char* data, size_t length) {
    if (stream == NULL || (data == NULL && length != 0)) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    size_t count = fwrite(data, 1, length, (FILE*)stream);
    if (count == 0 && ferror((FILE*)stream) != 0) {
        return -1;
    }
    return (long long)count;
}

int mosaic_fs_file_seek_start(void* stream, long long offset) {
    if (stream == NULL) {
        return -1;
    }
    return _fseeki64((FILE*)stream, offset, SEEK_SET) == 0 ? 0 : -1;
}

long long mosaic_fs_file_tell(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    __int64 position = _ftelli64((FILE*)stream);
    return position < 0 ? -1 : (long long)position;
}

int mosaic_fs_file_flush(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    return fflush((FILE*)stream) == 0 ? 0 : -1;
}

int mosaic_fs_file_close(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    int flushed = fflush((FILE*)stream);
    int closed = fclose((FILE*)stream);
    return flushed == 0 && closed == 0 ? 0 : -1;
}

void mosaic_fs_file_abandon(void* stream) {
    if (stream != NULL) {
        fclose(stream);
    }
}

int mosaic_fs_create_directory(const char* path) {
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    BOOL created = CreateDirectoryW(wide, NULL);
    free(wide);
    return created ? 0 : -1;
}

int mosaic_fs_remove(const char* path) {
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    DWORD attributes = GetFileAttributesW(wide);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        free(wide);
        return -1;
    }
    BOOL removed =
        (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? RemoveDirectoryW(wide) : DeleteFileW(wide);
    free(wide);
    return removed ? 0 : -1;
}

int mosaic_fs_rename(const char* old_path, const char* new_path) {
    wchar_t* old_wide = utf8_text_to_wide(old_path);
    wchar_t* new_wide = utf8_text_to_wide(new_path);
    if (old_wide == NULL || new_wide == NULL) {
        free(old_wide);
        free(new_wide);
        return -1;
    }
    BOOL moved = MoveFileExW(old_wide, new_wide, MOVEFILE_REPLACE_EXISTING);
    free(old_wide);
    free(new_wide);
    return moved ? 0 : -1;
}

int mosaic_fs_file_sync(void* stream) {
    if (stream == NULL) {
        return -1;
    }
    FILE* file = (FILE*)stream;
    if (fflush(file) != 0) {
        return -1;
    }
    int descriptor = _fileno(file);
    if (descriptor < 0) {
        return -1;
    }
    return _commit(descriptor) == 0 ? 0 : -1;
}

mosaic_fs_handle mosaic_fs_directory_open(const char* path) {
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    struct mosaic_directory* directory =
        (struct mosaic_directory*)malloc(sizeof(struct mosaic_directory));
    if (directory == NULL) {
        free(wide);
        return -1;
    }
    wchar_t* pattern = wide_path_join(wide, L"*");
    free(wide);
    if (pattern == NULL) {
        free(directory);
        return -1;
    }
    directory->handle = FindFirstFileW(pattern, &directory->entry);
    free(pattern);
    directory->first = 1;
    directory->finished = 0;
    if (directory->handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) {
            directory->finished = 1;
            return handle_of(directory);
        }
        free(directory);
        return -1;
    }
    return handle_of(directory);
}

static int is_dot_entry(const wchar_t* name) {
    return name[0] == L'.' && (name[1] == L'\0' || (name[1] == L'.' && name[2] == L'\0'));
}

int mosaic_fs_directory_next(
    mosaic_fs_handle handle,
    char* name,
    size_t capacity,
    size_t* name_length,
    int* kind
) {
    struct mosaic_directory* directory = (struct mosaic_directory*)pointer_of(handle);
    if (directory == NULL) {
        return -1;
    }
    while (!directory->finished) {
        if (!directory->first) {
            if (!FindNextFileW(directory->handle, &directory->entry)) {
                DWORD error = GetLastError();
                directory->finished = 1;
                if (error != ERROR_NO_MORE_FILES) {
                    return -1;
                }
                break;
            }
        }
        directory->first = 0;
        if (is_dot_entry(directory->entry.cFileName)) {
            continue;
        }
        size_t length = 0;
        char* utf8 = wide_to_utf8(directory->entry.cFileName, &length);
        if (utf8 == NULL) {
            return -1;
        }
        if (name_length != NULL) {
            *name_length = length;
        }
        if (capacity <= length) {
            free(utf8);
            return -2;
        }
        memcpy(name, utf8, length);
        name[length] = '\0';
        free(utf8);
        if (kind != NULL) {
            DWORD attributes = directory->entry.dwFileAttributes;
            if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                *kind = MOSAIC_FS_KIND_SYMLINK;
            } else if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                *kind = MOSAIC_FS_KIND_DIRECTORY;
            } else {
                *kind = MOSAIC_FS_KIND_FILE;
            }
        }
        return 1;
    }
    return 0;
}

int mosaic_fs_directory_close(mosaic_fs_handle handle) {
    struct mosaic_directory* directory = (struct mosaic_directory*)pointer_of(handle);
    if (directory == NULL) {
        return -1;
    }
    int status = 0;
    if (directory->handle != INVALID_HANDLE_VALUE && directory->handle != NULL) {
        if (!FindClose(directory->handle)) {
            status = -1;
        }
    }
    free(directory);
    return status;
}

mosaic_fs_handle mosaic_fs_map(const char* path, int writable) {
    wchar_t* wide = utf8_text_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    HANDLE file = CreateFileW(
        wide,
        GENERIC_READ | (writable ? GENERIC_WRITE : 0),
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    free(wide);
    if (file == INVALID_HANDLE_VALUE) {
        return -1;
    }
    LARGE_INTEGER file_size;
    if (!GetFileSizeEx(file, &file_size) || file_size.QuadPart < 0 ||
        (unsigned long long)file_size.QuadPart > (unsigned long long)SIZE_MAX) {
        CloseHandle(file);
        return -1;
    }
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)malloc(sizeof(struct mosaic_mapping));
    if (mapping == NULL) {
        CloseHandle(file);
        return -1;
    }
    mapping->file = file;
    mapping->mapping = NULL;
    mapping->data = NULL;
    mapping->length = (size_t)file_size.QuadPart;
    mapping->writable = writable;
    if (mapping->length != 0) {
        DWORD protection = writable ? PAGE_READWRITE : PAGE_READONLY;
        mapping->mapping = CreateFileMappingW(file, NULL, protection, 0, 0, NULL);
        if (mapping->mapping == NULL) {
            CloseHandle(file);
            free(mapping);
            return -1;
        }
        DWORD access = writable ? FILE_MAP_WRITE : FILE_MAP_READ;
        mapping->data = (unsigned char*)MapViewOfFile(mapping->mapping, access, 0, 0, 0);
        if (mapping->data == NULL) {
            CloseHandle(mapping->mapping);
            CloseHandle(file);
            free(mapping);
            return -1;
        }
    }
    return handle_of(mapping);
}

unsigned char* mosaic_fs_mapping_data(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    return mapping == NULL ? NULL : mapping->data;
}

size_t mosaic_fs_mapping_length(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    return mapping == NULL ? 0 : mapping->length;
}

int mosaic_fs_mapping_flush(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    if (mapping == NULL) {
        return -1;
    }
    if (!mapping->writable || mapping->data == NULL || mapping->length == 0) {
        return 0;
    }
    return FlushViewOfFile(mapping->data, mapping->length) ? 0 : -1;
}

int mosaic_fs_mapping_close(mosaic_fs_handle handle) {
    struct mosaic_mapping* mapping = (struct mosaic_mapping*)pointer_of(handle);
    if (mapping == NULL) {
        return -1;
    }
    int status = 0;
    if (mapping->data != NULL && !UnmapViewOfFile(mapping->data)) {
        status = -1;
    }
    if (mapping->mapping != NULL) {
        CloseHandle(mapping->mapping);
    }
    if (mapping->file != INVALID_HANDLE_VALUE) {
        CloseHandle(mapping->file);
    }
    free(mapping);
    return status;
}

int mosaic_fs_temporary_directory(
    const char* prefix,
    size_t prefix_length,
    char* path,
    size_t capacity,
    size_t* path_length
) {
    wchar_t* temporary = (wchar_t*)malloc((MAX_PATH + 1) * sizeof(wchar_t));
    if (temporary == NULL) {
        return -1;
    }
    DWORD base_length = GetTempPathW(MAX_PATH, temporary);
    if (base_length == 0 || base_length > MAX_PATH) {
        free(temporary);
        return -1;
    }
    wchar_t* wide_prefix = utf8_to_wide(prefix, prefix_length);
    if (wide_prefix == NULL) {
        free(temporary);
        return -1;
    }
    size_t suffix_capacity = wcslen(wide_prefix) + 64;
    wchar_t* suffix = (wchar_t*)malloc(suffix_capacity * sizeof(wchar_t));
    if (suffix == NULL) {
        free(wide_prefix);
        free(temporary);
        return -1;
    }
    for (unsigned int attempt = 0; attempt < 1024; attempt += 1) {
        int written = swprintf(
            suffix,
            suffix_capacity,
            L"%ls-%lu-%u",
            wide_prefix,
            (unsigned long)GetCurrentProcessId(),
            attempt
        );
        if (written < 0) {
            free(suffix);
            free(wide_prefix);
            free(temporary);
            return -1;
        }
        wchar_t* candidate = wide_path_join(temporary, suffix);
        if (candidate == NULL) {
            free(suffix);
            free(wide_prefix);
            free(temporary);
            return -1;
        }
        if (CreateDirectoryW(candidate, NULL)) {
            size_t utf8_length = 0;
            char* utf8 = wide_to_utf8(candidate, &utf8_length);
            free(candidate);
            free(suffix);
            free(wide_prefix);
            free(temporary);
            if (utf8 == NULL) {
                return -1;
            }
            if (path_length != NULL) {
                *path_length = utf8_length;
            }
            if (capacity <= utf8_length) {
                free(utf8);
                return -2;
            }
            memcpy(path, utf8, utf8_length);
            path[utf8_length] = '\0';
            free(utf8);
            return 0;
        }
        free(candidate);
    }
    free(suffix);
    free(wide_prefix);
    free(temporary);
    return -1;
}
