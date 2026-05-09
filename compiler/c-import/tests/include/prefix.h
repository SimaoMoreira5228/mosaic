#ifndef MOSAIC_PREFIX_H
#define MOSAIC_PREFIX_H

#define PFX_VALUE 7

static int PFX_GLOBAL = 2;

typedef struct PFX_Point {
    int x;
    int y;
} PFX_Point;

static inline int PFX_ANSWER(void) {
    return PFX_VALUE;
}

#endif
