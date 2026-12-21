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

#endif
