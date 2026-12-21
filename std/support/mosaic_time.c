#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#if !defined(_WIN32)
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "mosaic_time.h"

#include <stddef.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int mosaic_time_monotonic_ns(long long* out) {
    if (out == NULL) {
        return -1;
    }
    LARGE_INTEGER counter;
    LARGE_INTEGER frequency;
    if (!QueryPerformanceCounter(&counter) || !QueryPerformanceFrequency(&frequency) ||
        frequency.QuadPart <= 0) {
        return -1;
    }
    long long seconds = (long long)(counter.QuadPart / frequency.QuadPart);
    long long remainder = (long long)(counter.QuadPart % frequency.QuadPart);
    if (seconds > 9223372036LL) {
        return -1;
    }
    *out = seconds * 1000000000LL + (remainder * 1000000000LL) / (long long)frequency.QuadPart;
    return 0;
}
#else
#include <time.h>

#if defined(CLOCK_MONOTONIC)
int mosaic_time_monotonic_ns(long long* out) {
    if (out == NULL) {
        return -1;
    }
    struct timespec timestamp;
    if (clock_gettime(CLOCK_MONOTONIC, &timestamp) != 0) {
        return -1;
    }
    *out = (long long)timestamp.tv_sec * 1000000000LL + (long long)timestamp.tv_nsec;
    return 0;
}
#else
int mosaic_time_monotonic_ns(long long* out) {
    (void)out;
    return -1;
}
#endif
#endif
