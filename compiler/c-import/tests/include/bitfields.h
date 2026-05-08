#ifndef MOSAIC_BITFIELDS_H
#define MOSAIC_BITFIELDS_H

#include <stdbool.h>

struct bits {
    unsigned flags : 3;
    signed delta : 5;
    bool ready : 1;
    unsigned wide : 17;
};

struct packed_bits {
    unsigned flags : 3;
} __attribute__((packed));

typedef struct {
    unsigned code : 4;
} Tagged;

struct wide_bits {
    unsigned long long full : 64;
    long long whole : 64;
};

struct mixed {
    int prefix;
    unsigned low : 4;
    unsigned high : 12;
};

static struct bits bits_value;
static Tagged tagged_value;
static struct wide_bits wide_value;
static struct mixed mixed_value;

static inline struct bits* bits_state(void) {
    return &bits_value;
}

static inline unsigned bits_flags(struct bits* b) {
    return b->flags;
}

static inline int bits_delta(struct bits* b) {
    return b->delta;
}

static inline bool bits_ready(struct bits* b) {
    return b->ready;
}

static inline unsigned bits_wide(struct bits* b) {
    return b->wide;
}

static inline struct packed_bits* packed_bits_state(void) {
    static struct packed_bits value;
    return &value;
}

static inline Tagged* tagged_state(void) {
    return &tagged_value;
}

static inline unsigned tagged_code(Tagged* t) {
    return t->code;
}

static inline struct wide_bits* wide_state(void) {
    return &wide_value;
}

static inline unsigned long long wide_full(struct wide_bits* b) {
    return b->full;
}

static inline long long wide_whole(struct wide_bits* b) {
    return b->whole;
}

static inline struct mixed* mixed_state(void) {
    return &mixed_value;
}

static inline void mixed_reset(struct mixed* m) {
    m->prefix = 0x12345678;
    m->low = 0;
    m->high = 0;
}

static inline int mixed_prefix(struct mixed* m) {
    return m->prefix;
}

static inline unsigned mixed_low(struct mixed* m) {
    return m->low;
}

static inline unsigned mixed_high(struct mixed* m) {
    return m->high;
}

#endif
