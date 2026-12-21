#ifndef MOSAIC_C_REFLECTION_H
#define MOSAIC_C_REFLECTION_H

struct c_point {
    const int x;
    volatile int y;
};

struct c_bits {
    unsigned flags : 3;
    int delta : 5;
};

static inline int c_point_sum(const struct c_point* point) {
    return point->x + point->y;
}

static inline unsigned c_bits_flags(const struct c_bits* bits) {
    return bits->flags;
}

enum c_mode {
    C_MODE_OFF = 0,
    C_MODE_ON = 4,
};

typedef enum {
    C_COLOR_RED = 1,
    C_COLOR_BLUE = 2,
} c_color;

static inline int c_point_read(const struct c_point* point, int* restrict out) {
    *out = point->x + point->y;
    return point->x;
}

#endif
