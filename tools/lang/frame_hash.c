/* frame_hash.c -- an LD_PRELOAD shim for the tests: SDL_GL_SwapWindow writes a 64-bit hash of every frame's pixels before the swap.
 * It sits outside the game, so tools/lang/english_lock.py can use it on this build and on the read-only export of the locked commit alike.
 *   FRAME_HASH=<file>          one line a frame: "<frame> <hash>"
 *   FRAME_DUMP=<n>:<file.raw>  frame n as "<w> <h>\n" + RGBA, bottom row first
 * This software may be modified and distributed under the terms of the MIT license. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*ReadFn)(int, int, int, int, unsigned, unsigned, void *);

void SDL_GL_SwapWindow(void *win) {
    static void (*real)(void *);
    static void (*size)(void *, int *, int *);
    static void *(*proc)(const char *);
    static ReadFn read_px;
    static FILE *out;
    static uint8_t *px;
    static size_t cap;
    static long frame, want = -1;
    static const char *dump;
    if (!real) {
        real = (void (*)(void *))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
        size = (void (*)(void *, int *, int *))dlsym(RTLD_NEXT, "SDL_GL_GetDrawableSize");
        proc = (void *(*)(const char *))dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress");
        read_px = (ReadFn)proc("glReadPixels");
        const char *f = getenv("FRAME_HASH"), *d = getenv("FRAME_DUMP");
        if (f) out = fopen(f, "w");
        if (d && strchr(d, ':')) want = atol(d), dump = strchr(d, ':') + 1;
    }
    if (out || frame == want) {
        int w = 0, h = 0;
        size(win, &w, &h);
        size_t n = (size_t)w * (size_t)h * 4;
        if (n > cap) px = realloc(px, n), cap = n;
        read_px(0, 0, w, h, 0x1908, 0x1401, px); /* GL_RGBA, GL_UNSIGNED_BYTE */
        uint64_t x = 0x9e3779b97f4a7c15ull ^ n;
        for (size_t i = 0; i + 8 <= n; i += 8) {
            uint64_t v;
            memcpy(&v, px + i, 8);
            x = (x ^ v) * 0x100000001b3ull;
            x ^= x >> 29;
        }
        if (out) fprintf(out, "%ld %016llx\n", frame, (unsigned long long)x), fflush(out);
        if (frame == want) {
            FILE *f = fopen(dump, "wb");
            if (f) fprintf(f, "%d %d\n", w, h), fwrite(px, 1, n, f), fclose(f);
        }
    }
    ++frame;
    real(win);
}
