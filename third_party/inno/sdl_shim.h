#pragma once
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

typedef FILE SDL_IOStream;
typedef int64_t Sint64;
#define SDL_IO_SEEK_SET SEEK_SET
#define SDL_min(a, b) ((a) < (b) ? (a) : (b))
#define SDL_max(a, b) ((a) > (b) ? (a) : (b))
#define SDL_strcasecmp strcasecmp
#define SDL_GetError() strerror(errno)
#define SDL_IOFromFile(p, m) fopen((p), (m))
#define SDL_SeekIO(f, o, w) fseeko((f), (off_t)(o), (w))
#define SDL_ReadIO(f, b, n) fread((b), 1, (n), (f))
#define SDL_WriteIO(f, b, n) fwrite((b), 1, (n), (f))
#define SDL_CloseIO(f) (fclose((f)) == 0)

static inline bool SDL_CreateDirectory(const char *path) {
    char tmp[3072];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            *p = '/';
        }
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST;
}
