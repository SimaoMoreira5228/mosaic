#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t state;
    uint64_t hash;
    uint64_t key;
    uint64_t value;
} Slot;

typedef struct {
    Slot* slots;
    size_t size;
    size_t length;
} Table;

static uint64_t mix(uint64_t state) {
    state = (state ^ (state >> 33)) * 18397679294719823053ULL;
    state = (state ^ (state >> 29)) * 14181476777654086739ULL;
    return state ^ (state >> 32);
}

static void place(Slot* slots, size_t size, uint64_t hash, uint64_t key, uint64_t value) {
    size_t mask = size - 1;
    size_t index = hash & mask;
    while (slots[index].state) {
        index = (index + 1) & mask;
    }
    slots[index] = (Slot){1, hash, key, value};
}

static void grow(Table* table) {
    size_t size = table->size == 0 ? 8 : table->size * 2;
    Slot* slots = calloc(size, sizeof(Slot));
    if (!slots) {
        abort();
    }
    for (size_t index = 0; index < table->size; ++index) {
        Slot* slot = &table->slots[index];
        if (slot->state) {
            place(slots, size, slot->hash, slot->key, slot->value);
        }
    }
    free(table->slots);
    table->slots = slots;
    table->size = size;
}

static void insert(Table* table, uint64_t key, uint64_t value) {
    uint64_t hash = mix(key);
    if (table->size != 0) {
        size_t mask = table->size - 1;
        for (size_t index = hash & mask; table->slots[index].state; index = (index + 1) & mask) {
            if (table->slots[index].hash == hash && table->slots[index].key == key) {
                table->slots[index].value = value;
                return;
            }
        }
    }
    if (table->size == 0 || (table->length + 1) * 4 > table->size * 3) {
        grow(table);
    }
    place(table->slots, table->size, hash, key, value);
    table->length += 1;
}

static const uint64_t* lookup(const Table* table, uint64_t key) {
    uint64_t hash = mix(key);
    size_t mask = table->size - 1;
    for (size_t index = hash & mask; table->slots[index].state; index = (index + 1) & mask) {
        if (table->slots[index].hash == hash && table->slots[index].key == key) {
            return &table->slots[index].value;
        }
    }
    abort();
}

int main(void) {
    uint64_t checksum = 0;
    for (uint64_t round = 0; round < 5; ++round) {
        Table table = {0, 0, 0};
        for (uint64_t key = 0; key < 200000; ++key) {
            insert(&table, key * 2654435761ULL + round, key);
        }
        for (uint64_t key = 0; key < 200000; ++key) {
            checksum += *lookup(&table, key * 2654435761ULL + round);
        }
        free(table.slots);
    }
    printf("%llu\n", (unsigned long long)checksum);
    return 0;
}
