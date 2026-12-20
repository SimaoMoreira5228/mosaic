#ifndef ACCEPTANCE_STATIC_REGISTRY_H
#define ACCEPTANCE_STATIC_REGISTRY_H

static int stored_total = 0;

static inline void add_to_total(int value) {
    stored_total += value;
}

static inline int read_total(void) {
    return stored_total;
}

#endif
