#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    size_t index;
    uint32_t generation;
} Handle;

typedef struct {
    int present;
    uint64_t value;
} Slot;

typedef struct {
    Slot* slots;
    uint32_t* generations;
    size_t capacity;
    size_t used;
} Pool;

static int pool_insert(Pool* pool, uint64_t value, Handle* out) {
    for (size_t index = 0; index < pool->capacity; ++index) {
        if (!pool->slots[index].present) {
            pool->slots[index] = (Slot){1, value};
            pool->generations[index] += 1;
            pool->used += 1;
            *out = (Handle){index, pool->generations[index]};
            return 1;
        }
    }
    return 0;
}

static const uint64_t* pool_get(const Pool* pool, Handle handle) {
    if (handle.index >= pool->capacity) {
        return NULL;
    }
    if (pool->generations[handle.index] != handle.generation) {
        return NULL;
    }
    if (!pool->slots[handle.index].present) {
        return NULL;
    }
    return &pool->slots[handle.index].value;
}

int main(void) {
    Pool pool = {calloc(4096, sizeof(Slot)), calloc(4096, sizeof(uint32_t)), 4096, 0};
    Handle* handles = malloc(4096 * sizeof(Handle));
    for (uint64_t index = 0; index < 4096; ++index) {
        if (!pool_insert(&pool, index, &handles[index])) {
            abort();
        }
    }
    uint64_t checksum = 0;
    for (uint64_t round = 0; round < 20000; ++round) {
        for (size_t position = 0; position < 4096; ++position) {
            const uint64_t* value = pool_get(&pool, handles[position]);
            if (!value) {
                abort();
            }
            checksum += *value;
        }
    }
    printf("%llu\n", (unsigned long long)checksum);
    return 0;
}
