#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint64_t value;
    size_t left;
    size_t right;
} Node;

static uint64_t sum(const Node* nodes, size_t index) {
    const Node* node = &nodes[index];
    uint64_t total = node->value;
    if (node->left != 0) {
        total += sum(nodes, node->left);
    }
    if (node->right != 0) {
        total += sum(nodes, node->right);
    }
    return total;
}

int main(void) {
    size_t count = 1048576;
    Node* nodes = malloc(count * sizeof(Node));
    nodes[0] = (Node){0, 0, 0};
    for (size_t index = 1; index < count; ++index) {
        size_t left = index * 2;
        size_t right = index * 2 + 1;
        nodes[index] = (Node){index, left < count ? left : 0, right < count ? right : 0};
    }
    uint64_t checksum = 0;
    for (uint64_t round = 0; round < 50; ++round) {
        nodes[1].value = round;
        checksum += sum(nodes, 1);
    }
    printf("%llu\n", (unsigned long long)checksum);
    free(nodes);
    return 0;
}
