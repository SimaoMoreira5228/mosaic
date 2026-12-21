#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct WatchEntry {
    int descriptor;
    char* path;
};

struct mosaic_watch {
    int queue;
    int recursive;
    int single_file;
    char* root;
    struct WatchEntry* entries;
    size_t count;
    size_t capacity;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

static char* duplicate_text(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (copy == NULL) {
        return NULL;
    }
    if (length != 0) {
        memcpy(copy, text, length);
    }
    copy[length] = '\0';
    return copy;
}

static char* join_text(const char* first, const char* second) {
    size_t first_length = strlen(first);
    size_t second_length = strlen(second);
    int separator = first_length > 0 && first[first_length - 1] != '/';
    size_t total = first_length + (size_t)separator + second_length;
    char* joined = (char*)malloc(total + 1);
    if (joined == NULL) {
        return NULL;
    }
    memcpy(joined, first, first_length);
    size_t offset = first_length;
    if (separator) {
        joined[offset] = '/';
        offset += 1;
    }
    memcpy(joined + offset, second, second_length + 1);
    return joined;
}

static int find_descriptor(const struct mosaic_watch* watcher, int descriptor) {
    size_t index = 0;
    while (index < watcher->count) {
        if (watcher->entries[index].descriptor == descriptor) {
            return (int)index;
        }
        index += 1;
    }
    return -1;
}

static int find_path(const struct mosaic_watch* watcher, const char* path) {
    size_t index = 0;
    while (index < watcher->count) {
        if (strcmp(watcher->entries[index].path, path) == 0) {
            return (int)index;
        }
        index += 1;
    }
    return -1;
}

static int append_entry(struct mosaic_watch* watcher, int descriptor, const char* path) {
    if (watcher->count == watcher->capacity) {
        size_t next = watcher->capacity == 0 ? 8 : watcher->capacity * 2;
        struct WatchEntry* grown =
            (struct WatchEntry*)realloc(watcher->entries, next * sizeof(struct WatchEntry));
        if (grown == NULL) {
            return -1;
        }
        watcher->entries = grown;
        watcher->capacity = next;
    }
    char* copy = duplicate_text(path, strlen(path));
    if (copy == NULL) {
        return -1;
    }
    watcher->entries[watcher->count].descriptor = descriptor;
    watcher->entries[watcher->count].path = copy;
    watcher->count += 1;
    return 0;
}

static void free_watcher(struct mosaic_watch* watcher) {
    size_t index = 0;
    while (index < watcher->count) {
        close(watcher->entries[index].descriptor);
        free(watcher->entries[index].path);
        index += 1;
    }
    free(watcher->entries);
    free(watcher->root);
    free(watcher);
}

static int register_entry(struct mosaic_watch* watcher, int descriptor, const char* relative_path) {
    if (find_path(watcher, relative_path) >= 0) {
        close(descriptor);
        return 0;
    }
    struct kevent change;
    EV_SET(
        &change,
        (uintptr_t)descriptor,
        EVFILT_VNODE,
        EV_ADD | EV_CLEAR,
        NOTE_WRITE | NOTE_DELETE | NOTE_RENAME | NOTE_ATTRIB | NOTE_EXTEND,
        0,
        NULL
    );
    if (kevent(watcher->queue, &change, 1, NULL, 0, NULL) != 0) {
        close(descriptor);
        return -1;
    }
    if (append_entry(watcher, descriptor, relative_path) != 0) {
        close(descriptor);
        return -1;
    }
    return 0;
}

static int add_tree(
    struct mosaic_watch* watcher,
    const char* full_path,
    const char* relative_path,
    int depth
) {
    if (depth > 64) {
        return -1;
    }
    if (find_path(watcher, relative_path) < 0) {
        int descriptor = open(full_path, O_RDONLY | O_CLOEXEC);
        if (descriptor < 0) {
            return -1;
        }
        if (register_entry(watcher, descriptor, relative_path) != 0) {
            return -1;
        }
    }
    if (!watcher->recursive) {
        return 0;
    }
    DIR* directory = opendir(full_path);
    if (directory == NULL) {
        return 0;
    }
    struct dirent* entry = NULL;
    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        char* child_full = join_text(full_path, entry->d_name);
        if (child_full == NULL) {
            continue;
        }
        struct stat info;
        if (lstat(child_full, &info) == 0 && S_ISDIR(info.st_mode)) {
            char* child_relative = join_text(relative_path, entry->d_name);
            if (child_relative != NULL) {
                add_tree(watcher, child_full, child_relative, depth + 1);
                free(child_relative);
            }
        }
        free(child_full);
    }
    closedir(directory);
    return 0;
}

mosaic_watch_handle mosaic_watch_open(const char* path, int recursive) {
    struct stat info;
    if (path == NULL || stat(path, &info) != 0 || !S_ISDIR(info.st_mode)) {
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        return -1;
    }
    watcher->queue = kqueue();
    if (watcher->queue < 0) {
        free(watcher);
        return -1;
    }
    watcher->recursive = recursive;
    watcher->root = duplicate_text(path, strlen(path));
    if (watcher->root == NULL || add_tree(watcher, path, "", 0) != 0) {
        free_watcher(watcher);
        return -1;
    }
    return handle_of(watcher);
}

mosaic_watch_handle mosaic_watch_open_file(const char* path) {
    struct stat info;
    if (path == NULL || stat(path, &info) != 0 || S_ISDIR(info.st_mode)) {
        return -1;
    }
    const char* basename = strrchr(path, '/');
    basename = basename == NULL ? path : basename + 1;
    if (*basename == '\0') {
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        return -1;
    }
    watcher->queue = kqueue();
    if (watcher->queue < 0) {
        free(watcher);
        return -1;
    }
    watcher->single_file = 1;
    int descriptor = open(path, O_RDONLY | O_CLOEXEC);
    if (descriptor < 0 || register_entry(watcher, descriptor, basename) != 0) {
        free_watcher(watcher);
        return -1;
    }
    return handle_of(watcher);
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
    if (watcher == NULL || name == NULL || capacity == 0) {
        return -1;
    }
    struct timespec timeout;
    struct timespec* pointer = NULL;
    if (timeout_ms >= 0) {
        timeout.tv_sec = (time_t)(timeout_ms / 1000);
        timeout.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
        pointer = &timeout;
    }
    struct kevent event;
    int ready = 0;
    do {
        ready = kevent(watcher->queue, NULL, 0, &event, 1, pointer);
    } while (ready < 0 && errno == EINTR);
    if (ready < 0) {
        return -1;
    }
    if (ready == 0) {
        return 0;
    }
    int index = find_descriptor(watcher, (int)event.ident);
    const char* path = index >= 0 ? watcher->entries[index].path : "";
    size_t length = strlen(path);
    if (name_length != NULL) {
        *name_length = length;
    }
    if (capacity <= length) {
        return -2;
    }
    if (length != 0) {
        memcpy(name, path, length);
    }
    name[length] = '\0';
    if (kind != NULL) {
        if ((event.fflags & NOTE_DELETE) != 0) {
            *kind = MOSAIC_WATCH_KIND_REMOVED;
        } else if ((event.fflags & NOTE_RENAME) != 0) {
            *kind = MOSAIC_WATCH_KIND_RENAMED;
        } else if ((event.fflags & (NOTE_WRITE | NOTE_ATTRIB | NOTE_EXTEND)) != 0) {
            *kind = MOSAIC_WATCH_KIND_MODIFIED;
        } else {
            *kind = MOSAIC_WATCH_KIND_OTHER;
        }
    }
    if (watcher->recursive && (event.fflags & NOTE_WRITE) != 0) {
        add_tree(watcher, watcher->root, "", 0);
    }
    return 1;
}

int mosaic_watch_close(mosaic_watch_handle handle) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)pointer_of(handle);
    if (watcher == NULL) {
        return -1;
    }
    close(watcher->queue);
    free_watcher(watcher);
    return 0;
}
