#ifndef MOSAIC_IMPORT_H
#define MOSAIC_IMPORT_H

#include <stdarg.h>

#define DEMO_LIMIT 16
#define DEMO_SHIFT (1 << 3)
#define DEMO_MASK (DEMO_LIMIT - 1)
#define DEMO_NEGATIVE (-7)
#define DEMO_PI 3.14159265358979323846
#define DEMO_CAST ((double)2.25)
#define DEMO_NAME "mosaic"

typedef struct Point {
    int x;
    int y;
} Point;

typedef struct {
    unsigned char bytes[4];
    Point origin;
} Blob;

typedef enum {
    DEMO_IDLE = 0,
    DEMO_BUSY = 1,
    DEMO_FAILED = -2,
} DemoState;

static int demo_counter = 5;
static Point demo_origin = {7, 8};

static inline int demo_add(int a, int b) {
    return a + b;
}

static inline int demo_blob_sum(const Blob* blob) {
    return (int)blob->bytes[0] + blob->origin.x + blob->origin.y;
}

static inline Point* demo_identity(Point* point) {
    return point;
}

static inline int demo_apply(int (*callback)(int), int value) {
    return callback(value);
}

static inline int demo_pointer_bits(const void* pointer) {
    return pointer != 0;
}

static inline DemoState demo_state(void) {
    return DEMO_BUSY;
}

static inline int demo_vararg_int(int count, ...) {
    va_list args;
    va_start(args, count);

    int total = 0;
    for (int i = 0; i < count; ++i) {
        total += va_arg(args, int);
    }

    va_end(args);
    return total;
}

static inline double demo_vararg_double(int count, ...) {
    va_list args;
    va_start(args, count);

    double total = 0.0;
    for (int i = 0; i < count; ++i) {
        total += va_arg(args, double);
    }

    va_end(args);
    return total;
}

#endif
