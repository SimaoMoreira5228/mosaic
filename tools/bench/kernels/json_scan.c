#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t scan(const unsigned char* bytes, size_t length) {
    uint64_t depth = 0;
    uint64_t strings = 0;
    uint64_t digits = 0;
    int inside = 0;
    for (size_t index = 0; index < length; ++index) {
        unsigned char byte = bytes[index];
        if (inside) {
            if (byte == 34) {
                inside = 0;
            }
        } else if (byte == 34) {
            inside = 1;
            strings += 1;
        } else if (byte == 123 || byte == 91) {
            depth += 1;
        } else if (byte == 125 || byte == 93) {
            depth -= 1;
        } else if (byte >= 48 && byte <= 57) {
            digits += 1;
        }
    }
    return strings * 1000 + digits + depth;
}

int main(void) {
    const char* piece = "{\"id\":12345,\"name\":\"mosaic\",\"tags\":[1,2,3]},";
    size_t piece_length = strlen(piece);
    size_t length = 1 + 100000 * piece_length + 2;
    char* text = malloc(length);
    size_t at = 0;
    text[at++] = '[';
    for (int count = 0; count < 100000; ++count) {
        memcpy(text + at, piece, piece_length);
        at += piece_length;
    }
    text[at++] = '0';
    text[at++] = ']';
    uint64_t checksum = 0;
    for (int round = 0; round < 50; ++round) {
        checksum += scan((const unsigned char*)text, at);
    }
    printf("%llu\n", (unsigned long long)checksum);
    free(text);
    return 0;
}
