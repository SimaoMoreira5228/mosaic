#ifndef ACCEPTANCE_STORE_CALLBACK_H
#define ACCEPTANCE_STORE_CALLBACK_H

typedef void (*store_callback_fn)(void* context, int value);

static inline void store_callback(store_callback_fn callback, void* context) {
}

#endif
