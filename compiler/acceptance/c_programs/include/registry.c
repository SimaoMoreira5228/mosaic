#include "registry.h"

static registry_callback stored_callback = 0;
static void* stored_context = 0;

void registry_set(registry_callback callback, void* context) {
    stored_callback = callback;
    stored_context = context;
}

void registry_clear(void) {
    stored_callback = 0;
    stored_context = 0;
}

int registry_active(void) {
    return stored_callback != 0;
}

void registry_fire(int value) {
    if (stored_callback != 0) {
        stored_callback(stored_context, value);
    }
}
