#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} String;

typedef struct {
    String* data;
    size_t length;
    size_t capacity;
} Words;

static String string_from(const char* text) {
    size_t length = strlen(text);
    String string = {malloc(length), length, length};
    if (!string.data) {
        abort();
    }
    memcpy(string.data, text, length);
    return string;
}

static void words_push(Words* words, String value) {
    if (words->length == words->capacity) {
        size_t capacity = words->capacity == 0 ? 4 : words->capacity * 2;
        words->data = realloc(words->data, capacity * sizeof(String));
        if (!words->data) {
            abort();
        }
        words->capacity = capacity;
    }
    words->data[words->length++] = value;
}

int main(void) {
    uint64_t checksum = 0;
    for (uint64_t round = 0; round < 20; ++round) {
        Words words = {0, 0, 0};
        for (uint64_t index = 0; index < 200000; ++index) {
            words_push(&words, string_from("the quick brown fox"));
        }
        for (size_t position = 0; position < words.length; ++position) {
            checksum += words.data[position].length;
        }
        for (size_t position = 0; position < words.length; ++position) {
            free(words.data[position].data);
        }
        free(words.data);
    }
    printf("%llu\n", (unsigned long long)checksum);
    return 0;
}
