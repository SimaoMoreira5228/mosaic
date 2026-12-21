#define WIN32_LEAN_AND_MEAN
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

struct mosaic_watch {
    HANDLE directory;
    HANDLE event;
    OVERLAPPED overlapped;
    unsigned char buffer[4096];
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
            FALSE,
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

mosaic_watch_handle mosaic_watch_open(const char* path) {
    wchar_t* wide = utf8_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    HANDLE directory = CreateFileW(
        wide,
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        NULL
    );
    free(wide);
    if (directory == INVALID_HANDLE_VALUE) {
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        CloseHandle(directory);
        return -1;
    }
    watcher->directory = directory;
    watcher->event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (watcher->event == NULL) {
        CloseHandle(directory);
        free(watcher);
        return -1;
    }
    if (start_read(watcher) != 0) {
        CloseHandle(watcher->event);
        CloseHandle(directory);
        free(watcher);
        return -1;
    }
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
    DWORD timeout = timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms;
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
    const FILE_NOTIFY_INFORMATION* information = (const FILE_NOTIFY_INFORMATION*)watcher->buffer;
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
    int status = 1;
    if (capacity <= (size_t)utf8_length) {
        status = -2;
    } else {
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
        if (kind != NULL) {
            *kind = event_kind(information->Action);
        }
    }
    start_read(watcher);
    return status;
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
    free(watcher);
    return 0;
}
