/* Hand-written config.h for building libmp3lame with CMake (OHMPACKS).
   Portable C only: no assembly, no SSE (the macOS build is universal). */
#ifndef OHM_LAME_CONFIG_H
#define OHM_LAME_CONFIG_H

#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PROTOTYPES 1
#define USE_FAST_LOG 1
#define PACKAGE "lame"
#define LAME_LIBRARY_BUILD 1

#include <stdint.h>
typedef double ieee754_float64_t;
typedef float ieee754_float32_t;

#if defined(_MSC_VER)
#pragma warning(disable: 4244 4305 4267 4018 4996 4146)
#endif

#endif
