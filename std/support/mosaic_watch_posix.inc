#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

struct mosaic_watch {
    int descriptor;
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

mosaic_watch_handle mosaic_watch_open(const char* path) {
    int descriptor = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (descriptor < 0) {
        return -1;
    }
    int mask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_MOVED_FROM | IN_MOVED_TO |
        IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;
    if (inotify_add_watch(descriptor, path, (uint32_t)mask) < 0) {
        close(descriptor);
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        close(descriptor);
        return -1;
    }
    watcher->descriptor = descriptor;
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
        long long received =
            (long long)read(watcher->descriptor, watcher->buffer, sizeof(watcher->buffer));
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
    size_t length = 0;
    if (event->len != 0) {
        length = strnlen(event->name, event->len);
    }
    if (name_length != NULL) {
        *name_length = length;
    }
    if (capacity <= length) {
        return -2;
    }
    if (length != 0) {
        memcpy(name, event->name, length);
    }
    name[length] = '\0';
    if (kind != NULL) {
        *kind = event_kind(event->mask);
    }
    return 1;
}

int mosaic_watch_close(mosaic_watch_handle handle) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)pointer_of(handle);
    if (watcher == NULL) {
        return -1;
    }
    int status = close(watcher->descriptor) == 0 ? 0 : -1;
    free(watcher);
    return status;
}

#else
#include <fcntl.h>
#include <string.h>
#include <sys/event.h>
#include <time.h>
#include <unistd.h>

struct mosaic_watch {
    int descriptor;
    int queue;
};

static long long handle_of(void* pointer) {
    return (long long)(size_t)pointer;
}

static void* pointer_of(long long handle) {
    return (void*)(size_t)handle;
}

mosaic_watch_handle mosaic_watch_open(const char* path) {
    int descriptor = open(path, O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) {
        return -1;
    }
    int queue = kqueue();
    if (queue < 0) {
        close(descriptor);
        return -1;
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
    if (kevent(queue, &change, 1, NULL, 0, NULL) != 0) {
        close(queue);
        close(descriptor);
        return -1;
    }
    struct mosaic_watch* watcher = (struct mosaic_watch*)calloc(1, sizeof(struct mosaic_watch));
    if (watcher == NULL) {
        close(queue);
        close(descriptor);
        return -1;
    }
    watcher->descriptor = descriptor;
    watcher->queue = queue;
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
    if (name_length != NULL) {
        *name_length = 0;
    }
    name[0] = '\0';
    if (kind != NULL) {
        if ((event.fflags & (NOTE_DELETE | NOTE_RENAME)) != 0) {
            *kind = MOSAIC_WATCH_KIND_REMOVED;
        } else if ((event.fflags & (NOTE_WRITE | NOTE_ATTRIB | NOTE_EXTEND)) != 0) {
            *kind = MOSAIC_WATCH_KIND_MODIFIED;
        } else {
            *kind = MOSAIC_WATCH_KIND_OTHER;
        }
    }
    return 1;
}

int mosaic_watch_close(mosaic_watch_handle handle) {
    struct mosaic_watch* watcher = (struct mosaic_watch*)pointer_of(handle);
    if (watcher == NULL) {
        return -1;
    }
    int status = 0;
    if (close(watcher->queue) != 0) {
        status = -1;
    }
    if (close(watcher->descriptor) != 0) {
        status = -1;
    }
    free(watcher);
    return status;
}

#endif
