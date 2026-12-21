#define WIN32_LEAN_AND_MEAN
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

struct mosaic_watch {
    HANDLE directory;
    HANDLE event;
    OVERLAPPED overlapped;
    unsigned char buffer[4096];
    wchar_t* target;
    int recursive;
    int pending;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

static wchar_t* utf8_to_wide(const char* text) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (length <= 0) {
        return NULL;
    }
    wchar_t* wide = (wchar_t*)malloc((size_t)length * sizeof(wchar_t));
    if (wide == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length) != length) {
        free(wide);
        return NULL;
    }
    return wide;
}

static wchar_t* duplicate_wide(const wchar_t* text, size_t length) {
    wchar_t* copy = (wchar_t*)malloc((length + 1) * sizeof(wchar_t));
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, text, length * sizeof(wchar_t));
    copy[length] = L'\0';
    return copy;
}

static int start_read(struct mosaic_watch* watcher) {
    ResetEvent(watcher->event);
    memset(&watcher->overlapped, 0, sizeof(watcher->overlapped));
    watcher->overlapped.hEvent = watcher->event;
    DWORD flags = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
        FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_ATTRIBUTES;
    if (!ReadDirectoryChangesW(
            watcher->directory,
            watcher->buffer,
            (DWORD)sizeof(watcher->buffer),
            watcher->recursive ? TRUE : FALSE,
            flags,
            NULL,
            &watcher->overlapped,
            NULL
        )) {
        return -1;
    }
    watcher->pending = 1;
    return 0;
}

static struct mosaic_watch* create_watcher(HANDLE directory, int recursive) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        CloseHandle(directory);
        return NULL;
    }
    watcher->directory = directory;
    watcher->recursive = recursive;
    watcher->event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (watcher->event == NULL || start_read(watcher) != 0) {
        if (watcher->event != NULL) {
            CloseHandle(watcher->event);
        }
        CloseHandle(directory);
        free(watcher);
        return NULL;
    }
    return watcher;
}

static HANDLE open_directory_handle(const wchar_t* path) {
    return CreateFileW(
        path,
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        NULL
    );
}

mosaic_watch_handle mosaic_watch_open(const char* path, int recursive) {
    if (path == NULL) {
        return -1;
    }
    wchar_t* wide = utf8_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    DWORD attributes = GetFileAttributesW(wide);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        free(wide);
        return -1;
    }
    HANDLE directory = open_directory_handle(wide);
    free(wide);
    if (directory == INVALID_HANDLE_VALUE) {
        return -1;
    }
    struct mosaic_watch* watcher = create_watcher(directory, recursive);
    return watcher == NULL ? -1 : handle_of(watcher);
}

mosaic_watch_handle mosaic_watch_open_file(const char* path) {
    if (path == NULL) {
        return -1;
    }
    wchar_t* wide = utf8_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    DWORD attributes = GetFileAttributesW(wide);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        free(wide);
        return -1;
    }
    size_t length = wcslen(wide);
    size_t last = length;
    size_t index = 0;
    while (index < length) {
        if (wide[index] == L'\\' || wide[index] == L'/') {
            last = index;
        }
        index += 1;
    }
    const wchar_t* basename = last < length ? wide + last + 1 : wide;
    if (*basename == L'\0') {
        free(wide);
        return -1;
    }
    wchar_t* target = duplicate_wide(basename, wcslen(basename));
    wchar_t* parent = NULL;
    if (last < length) {
        parent = duplicate_wide(wide, last + 1);
    } else {
        parent = duplicate_wide(L".", 1);
    }
    free(wide);
    if (target == NULL || parent == NULL) {
        free(target);
        free(parent);
        return -1;
    }
    HANDLE directory = open_directory_handle(parent);
    free(parent);
    if (directory == INVALID_HANDLE_VALUE) {
        free(target);
        return -1;
    }
    struct mosaic_watch* watcher = create_watcher(directory, 0);
    if (watcher == NULL) {
        free(target);
        return -1;
    }
    watcher->target = target;
    return handle_of(watcher);
}

static int event_kind(DWORD action) {
    if (action == FILE_ACTION_ADDED || action == FILE_ACTION_RENAMED_NEW_NAME) {
        return MOSAIC_WATCH_KIND_CREATED;
    }
    if (action == FILE_ACTION_REMOVED || action == FILE_ACTION_RENAMED_OLD_NAME) {
        return MOSAIC_WATCH_KIND_REMOVED;
    }
    if (action == FILE_ACTION_MODIFIED) {
        return MOSAIC_WATCH_KIND_MODIFIED;
    }
    return MOSAIC_WATCH_KIND_OTHER;
}

static int convert_event(
    const FILE_NOTIFY_INFORMATION* information,
    char* name,
    size_t capacity,
    size_t* name_length,
    int* kind
) {
    size_t wide_length = information->FileNameLength / sizeof(wchar_t);
    int utf8_length = WideCharToMultiByte(
        CP_UTF8,
        0,
        information->FileName,
        (int)wide_length,
        NULL,
        0,
        NULL,
        NULL
    );
    if (utf8_length < 0) {
        return -1;
    }
    if (name_length != NULL) {
        *name_length = (size_t)utf8_length;
    }
    if (capacity <= (size_t)utf8_length) {
        return -2;
    }
    WideCharToMultiByte(
        CP_UTF8,
        0,
        information->FileName,
        (int)wide_length,
        name,
        utf8_length,
        NULL,
        NULL
    );
    name[utf8_length] = '\0';
    for (int index = 0; index < utf8_length; index += 1) {
        if (name[index] == '\\') {
            name[index] = '/';
        }
    }
    if (kind != NULL) {
        *kind = event_kind(information->Action);
    }
    return 1;
}

int mosaic_watch_poll(
    mosaic_watch_handle handle,
    int timeout_ms,
    char* name,
    size_t capacity,
    size_t* name_length,
    int* kind
) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)pointer_of(handle);
    if (watcher == NULL || name == NULL || capacity == 0 || !watcher->pending) {
        return -1;
    }
    ULONGLONG deadline = 0;
    if (timeout_ms >= 0) {
        deadline = GetTickCount64() + (ULONGLONG)(DWORD)timeout_ms;
    }
    for (;;) {
        DWORD timeout = INFINITE;
        if (timeout_ms >= 0) {
            ULONGLONG now = GetTickCount64();
            timeout = deadline > now ? (DWORD)(deadline - now) : 0;
        }
        DWORD waited = WaitForSingleObject(watcher->event, timeout);
        if (waited == WAIT_TIMEOUT) {
            return 0;
        }
        if (waited != WAIT_OBJECT_0) {
            return -1;
        }
        DWORD bytes = 0;
        if (!GetOverlappedResult(watcher->directory, &watcher->overlapped, &bytes, FALSE)) {
            watcher->pending = 0;
            return -1;
        }
        watcher->pending = 0;
        if (bytes == 0) {
            start_read(watcher);
            return 0;
        }
        const FILE_NOTIFY_INFORMATION* information =
            (const FILE_NOTIFY_INFORMATION*)watcher->buffer;
        if (watcher->target != NULL) {
            size_t wide_length = information->FileNameLength / sizeof(wchar_t);
            size_t target_length = wcslen(watcher->target);
            if (wide_length != target_length ||
                _wcsnicmp(information->FileName, watcher->target, wide_length) != 0) {
                start_read(watcher);
                if (timeout_ms >= 0 && GetTickCount64() >= deadline) {
                    return 0;
                }
                continue;
            }
        }
        int status = convert_event(information, name, capacity, name_length, kind);
        start_read(watcher);
        return status;
    }
}

int mosaic_watch_close(mosaic_watch_handle handle) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)pointer_of(handle);
    if (watcher == NULL) {
        return -1;
    }
    if (watcher->pending) {
        CancelIoEx(watcher->directory, &watcher->overlapped);
    }
    CloseHandle(watcher->event);
    CloseHandle(watcher->directory);
    free(watcher->target);
    free(watcher);
    return 0;
}
