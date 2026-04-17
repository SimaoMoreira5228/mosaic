#ifndef MOSAIC_IMPORT_CALLBACKS_H
#define MOSAIC_IMPORT_CALLBACKS_H

#include <stddef.h>

typedef struct callback_point {
    int x;
    int y;
} callback_point;

typedef struct callback_value {
    int value;
} callback_value;

typedef int (*callback_point_fn)(const callback_point* point);
typedef int (*callback_point_ptr_fn)(const callback_point** point);
typedef const callback_point* (*callback_identity_fn)(const callback_point* point);
typedef void (*callback_bytes_fn)(void* data, size_t length);
typedef void* (*callback_same_fn)(void* data);
typedef int (*callback_value_fn)(callback_value value);

struct callback_handle;

typedef void (*callback_handle_fn)(struct callback_handle* handle);

struct callback_shadow {
    int value;
};

typedef int (*callback_shadow)(int value);

static inline int callback_apply_point(callback_point_fn callback, const callback_point* point) {
    return callback(point);
}

static inline int
callback_apply_point_ptr(callback_point_ptr_fn callback, const callback_point** point) {
    return callback(point);
}

static inline const callback_point*
callback_apply_identity(callback_identity_fn callback, const callback_point* point) {
    return callback(point);
}

static inline void callback_apply_bytes(callback_bytes_fn callback, void* data, size_t length) {
    callback(data, length);
}

static inline void* callback_apply_same(callback_same_fn callback, void* data) {
    return callback(data);
}

static inline void callback_write_byte(void* data, size_t index, unsigned char value) {
    ((unsigned char*)data)[index] = value;
}

static inline int callback_apply_value(callback_value_fn callback, callback_value* value) {
    return callback(*value);
}

static inline void
callback_apply_handle(callback_handle_fn callback, struct callback_handle* handle) {
    callback(handle);
}

static inline int callback_apply_shadow(callback_shadow callback, int value) {
    return callback(value);
}

#endif
