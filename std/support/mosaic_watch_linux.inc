#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

struct WatchEntry {
    int descriptor;
    char* path;
};

struct mosaic_watch {
    int descriptor;
    int recursive;
    int single_file;
    char* root;
    struct WatchEntry* entries;
    size_t count;
    size_t capacity;
    size_t offset;
    size_t length;
    unsigned char buffer[4096];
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

static int find_entry(struct mosaic_watch* watcher, int descriptor) {
    size_t index = 0;
    while (index < watcher->count) {
        if (watcher->entries[index].descriptor == descriptor) {
            return (int)index;
        }
        index += 1;
    }
    return -1;
}

static int
append_entry(struct mosaic_watch* watcher, int descriptor, const char* path, size_t length) {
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
    char* copy = duplicate_text(path, length);
    if (copy == NULL) {
        return -1;
    }
    watcher->entries[watcher->count].descriptor = descriptor;
    watcher->entries[watcher->count].path = copy;
    watcher->count += 1;
    return 0;
}

static void remove_entry(struct mosaic_watch* watcher, size_t index) {
    free(watcher->entries[index].path);
    watcher->count -= 1;
    if (index != watcher->count) {
        watcher->entries[index] = watcher->entries[watcher->count];
    }
}

static void free_watcher(struct mosaic_watch* watcher) {
    size_t index = 0;
    while (index < watcher->count) {
        free(watcher->entries[index].path);
        index += 1;
    }
    free(watcher->entries);
    free(watcher->root);
    free(watcher);
}

static int add_directory_watch(
    struct mosaic_watch* watcher,
    const char* full_path,
    const char* relative_path,
    size_t relative_length,
    int depth
) {
    if (depth > 64) {
        return -1;
    }
    uint32_t mask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_FROM |
        IN_MOVED_TO | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR;
    int descriptor = inotify_add_watch(watcher->descriptor, full_path, mask);
    if (descriptor < 0) {
        return -1;
    }
    if (find_entry(watcher, descriptor) < 0 &&
        append_entry(watcher, descriptor, relative_path, relative_length) != 0) {
        return -1;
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
                add_directory_watch(
                    watcher,
                    child_full,
                    child_relative,
                    strlen(child_relative),
                    depth + 1
                );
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
    int descriptor = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (descriptor < 0) {
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        close(descriptor);
        return -1;
    }
    watcher->descriptor = descriptor;
    watcher->recursive = recursive;
    watcher->root = duplicate_text(path, strlen(path));
    if (watcher->root == NULL || add_directory_watch(watcher, path, "", 0, 0) != 0) {
        close(descriptor);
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
    int descriptor = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (descriptor < 0) {
        return -1;
    }
    const char* basename = strrchr(path, '/');
    basename = basename == NULL ? path : basename + 1;
    if (*basename == '\0') {
        close(descriptor);
        return -1;
    }
    uint32_t mask = IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;
    int watch_descriptor = inotify_add_watch(descriptor, path, mask);
    if (watch_descriptor < 0) {
        close(descriptor);
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        close(descriptor);
        return -1;
    }
    watcher->descriptor = descriptor;
    watcher->single_file = 1;
    if (append_entry(watcher, watch_descriptor, basename, strlen(basename)) != 0) {
        close(descriptor);
        free_watcher(watcher);
        return -1;
    }
    return handle_of(watcher);
}

static int event_kind(uint32_t mask) {
    if ((mask & (IN_MOVED_FROM | IN_DELETE | IN_DELETE_SELF)) != 0) {
        return MOSAIC_WATCH_KIND_REMOVED;
    }
    if ((mask & (IN_MOVED_TO | IN_CREATE)) != 0) {
        return MOSAIC_WATCH_KIND_CREATED;
    }
    if ((mask & IN_MOVE_SELF) != 0) {
        return MOSAIC_WATCH_KIND_RENAMED;
    }
    if ((mask & (IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB)) != 0) {
        return MOSAIC_WATCH_KIND_MODIFIED;
    }
    return MOSAIC_WATCH_KIND_OTHER;
}

static int write_event_name(
    const struct mosaic_watch* watcher,
    const struct WatchEntry* entry,
    const struct inotify_event* event,
    char* name,
    size_t capacity,
    size_t* name_length
) {
    size_t event_length = event->len != 0 ? strnlen(event->name, event->len) : 0;
    size_t entry_length = strlen(entry->path);
    int has_separator = 0;
    size_t first_length = 0;
    const char* first = NULL;
    const char* second = NULL;
    size_t second_length = 0;
    if (watcher->single_file) {
        first = entry->path;
        first_length = entry_length;
    } else if (event_length == 0) {
        first = entry->path;
        first_length = entry_length;
    } else if (entry_length == 0) {
        first = event->name;
        first_length = event_length;
    } else {
        first = entry->path;
        first_length = entry_length;
        has_separator = 1;
        second = event->name;
        second_length = event_length;
    }
    size_t total = first_length + (size_t)has_separator + second_length;
    if (name_length != NULL) {
        *name_length = total;
    }
    if (capacity <= total) {
        return -2;
    }
    size_t offset = 0;
    if (first_length != 0) {
        memcpy(name, first, first_length);
        offset += first_length;
    }
    if (has_separator) {
        name[offset] = '/';
        offset += 1;
    }
    if (second_length != 0) {
        memcpy(name + offset, second, second_length);
        offset += second_length;
    }
    name[offset] = '\0';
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
    if (watcher == NULL || name == NULL || capacity == 0) {
        return -1;
    }
    for (;;) {
        if (watcher->offset >= watcher->length) {
            watcher->offset = 0;
            watcher->length = 0;
            struct pollfd descriptor;
            descriptor.fd = watcher->descriptor;
            descriptor.events = POLLIN;
            descriptor.revents = 0;
            int ready = 0;
            do {
                ready = poll(&descriptor, 1, timeout_ms);
            } while (ready < 0 && errno == EINTR);
            if (ready < 0) {
                return -1;
            }
            if (ready == 0) {
                return 0;
            }
            ssize_t received = read(watcher->descriptor, watcher->buffer, sizeof(watcher->buffer));
            if (received < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    return 0;
                }
                return -1;
            }
            if (received == 0) {
                return 0;
            }
            watcher->length = (size_t)received;
        }
        const struct inotify_event* event =
            (const struct inotify_event*)(watcher->buffer + watcher->offset);
        watcher->offset += sizeof(struct inotify_event) + event->len;
        if ((event->mask & IN_Q_OVERFLOW) != 0) {
            if (name_length != NULL) {
                *name_length = 0;
            }
            name[0] = '\0';
            if (kind != NULL) {
                *kind = MOSAIC_WATCH_KIND_OTHER;
            }
            return 1;
        }
        int index = find_entry(watcher, event->wd);
        if (index < 0) {
            continue;
        }
        if ((event->mask & IN_IGNORED) != 0) {
            remove_entry(watcher, (size_t)index);
            continue;
        }
        char* entry_path =
            duplicate_text(watcher->entries[index].path, strlen(watcher->entries[index].path));
        if (entry_path == NULL) {
            return -1;
        }
        int result =
            write_event_name(watcher, &watcher->entries[index], event, name, capacity, name_length);
        if (kind != NULL) {
            *kind = event_kind(event->mask);
        }
        if (watcher->recursive && (event->mask & IN_ISDIR) != 0 &&
            (event->mask & (IN_CREATE | IN_MOVED_TO)) != 0 && event->len != 0) {
            size_t event_length = strnlen(event->name, event->len);
            char* relative = NULL;
            if (entry_path[0] == '\0') {
                relative = duplicate_text(event->name, event_length);
            } else {
                size_t prefix = strlen(entry_path);
                relative = (char*)malloc(prefix + 1 + event_length + 1);
                if (relative != NULL) {
                    memcpy(relative, entry_path, prefix);
                    relative[prefix] = '/';
                    memcpy(relative + prefix + 1, event->name, event_length);
                    relative[prefix + 1 + event_length] = '\0';
                }
            }
            if (relative != NULL) {
                char* full = join_text(watcher->root, relative);
                if (full != NULL) {
                    add_directory_watch(watcher, full, relative, strlen(relative), 1);
                    free(full);
                }
                free(relative);
            }
        }
        free(entry_path);
        return result;
    }
}

int mosaic_watch_close(mosaic_watch_handle handle) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)pointer_of(handle);
    if (watcher == NULL) {
        return -1;
    }
    int status = close(watcher->descriptor) == 0 ? 0 : -1;
    free_watcher(watcher);
    return status;
}
