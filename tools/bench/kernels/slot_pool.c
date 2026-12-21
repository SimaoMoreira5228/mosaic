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
    size_t free_head;
    size_t free_count;
    uint32_t generation_counter;
    size_t used;
} Pool;

static void pool_initialize(Pool* pool, Slot* slots, uint32_t* generations, size_t capacity) {
    for (size_t index = 0; index < capacity; ++index) {
        slots[index] = (Slot){0, 0};
        generations[index] = index + 1 < capacity ? (uint32_t)(index + 1) : 0;
    }
    *pool = (Pool){slots, generations, capacity, 0, capacity, 0, 0};
}

static int pool_insert(Pool* pool, uint64_t value, Handle* out) {
    if (pool->free_count == 0) {
        return 0;
    }
    size_t index = pool->free_head;
    pool->free_head = pool->generations[index];
    pool->free_count -= 1;
    pool->generation_counter += 1;
    pool->generations[index] = pool->generation_counter;
    pool->slots[index] = (Slot){1, value};
    pool->used += 1;
    *out = (Handle){index, pool->generation_counter};
    return 1;
}

static int pool_remove(Pool* pool, Handle handle, uint64_t* out) {
    if (handle.index >= pool->capacity) {
        return 0;
    }
    if (pool->generations[handle.index] != handle.generation) {
        return 0;
    }
    if (!pool->slots[handle.index].present) {
        return 0;
    }
    *out = pool->slots[handle.index].value;
    pool->slots[handle.index].present = 0;
    pool->generations[handle.index] = (uint32_t)pool->free_head;
    pool->free_head = handle.index;
    pool->free_count += 1;
    pool->used -= 1;
    return 1;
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
    Pool pool;
    pool_initialize(&pool, calloc(4096, sizeof(Slot)), calloc(4096, sizeof(uint32_t)), 4096);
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
    size_t replace_index = 4095;
    for (uint64_t churn = 0; churn < 100000; ++churn) {
        uint64_t removed = 0;
        if (!pool_remove(&pool, handles[replace_index], &removed)) {
            abort();
        }
        if (!pool_insert(&pool, churn, &handles[replace_index])) {
            abort();
        }
        const uint64_t* value = pool_get(&pool, handles[replace_index]);
        if (!value) {
            abort();
        }
        checksum += *value;
    }
    printf("%llu\n", (unsigned long long)checksum);
    return 0;
}
