#ifndef MOSAIC_IMPORT_UNIONS_H
#define MOSAIC_IMPORT_UNIONS_H

typedef union Sample {
    int word;
    double wide;
    unsigned char bytes[8];
} Sample;

typedef union {
    unsigned int flag : 1;
    int value;
} BitfieldWord;

typedef union {
    int value;
    char bytes[4];
} __attribute__((packed)) PackedWord;

static inline int sample_word(const Sample* sample) {
    return sample->word;
}

static inline int bitfield_value(void) {
    BitfieldWord word;
    word.value = 7;
    return word.value;
}

static inline int packed_value(void) {
    PackedWord word;
    word.value = 9;
    return word.value;
}

#endif
