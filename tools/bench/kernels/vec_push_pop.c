#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint64_t* data;
    size_t length;
    size_t capacity;
} Vec;

static void vec_push(Vec* vec, uint64_t value) {
    if (vec->length == vec->capacity) {
        size_t capacity = vec->capacity == 0 ? 4 : vec->capacity * 2;
        vec->data = realloc(vec->data, capacity * sizeof(uint64_t));
        if (!vec->data) {
            abort();
        }
        vec->capacity = capacity;
    }
    vec->data[vec->length++] = value;
}

int main(void) {
    uint64_t checksum = 0;
    for (uint64_t round = 0; round < 40; ++round) {
        Vec numbers = {0, 0, 0};
        for (uint64_t index = 0; index < 1000000; ++index) {
            vec_push(&numbers, index * 3 + round);
        }
        for (size_t position = 0; position < numbers.length; ++position) {
            checksum += numbers.data[position];
        }
        while (numbers.length > 0) {
            checksum += numbers.data[--numbers.length];
        }
        free(numbers.data);
    }
    printf("%llu\n", (unsigned long long)checksum);
    return 0;
}
