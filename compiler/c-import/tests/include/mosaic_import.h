#ifndef MOSAIC_IMPORT_H
#define MOSAIC_IMPORT_H

#define DEMO_LIMIT 16
#define DEMO_SHIFT (1 << 3)
#define DEMO_MASK (DEMO_LIMIT - 1)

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

static inline DemoState demo_state(void) {
    return DEMO_BUSY;
}

#endif
