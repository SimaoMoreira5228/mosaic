#if !defined(_WIN32)
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "mosaic_process.h"

#ifdef _WIN32
#include "mosaic_process_windows.inc"
#else
#include "mosaic_process_posix.inc"
#endif
