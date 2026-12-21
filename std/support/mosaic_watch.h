#ifndef MOSAIC_WATCH_H
#define MOSAIC_WATCH_H

#include <stddef.h>

typedef long long mosaic_watch_handle;

enum {
    MOSAIC_WATCH_KIND_CREATED = 0,
    MOSAIC_WATCH_KIND_MODIFIED = 1,
    MOSAIC_WATCH_KIND_REMOVED = 2,
    MOSAIC_WATCH_KIND_RENAMED = 3,
    MOSAIC_WATCH_KIND_OTHER = 4,
};

mosaic_watch_handle mosaic_watch_open(const char* path, int recursive);
mosaic_watch_handle mosaic_watch_open_file(const char* path);
int mosaic_watch_poll(
    mosaic_watch_handle watcher,
    int timeout_ms,
    char* name,
    size_t capacity,
    size_t* name_length,
    int* kind
);
int mosaic_watch_close(mosaic_watch_handle watcher);

#endif
