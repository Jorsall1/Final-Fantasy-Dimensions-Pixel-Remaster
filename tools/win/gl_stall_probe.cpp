// gl_stall_probe.cpp -- T62 (d) (Milestone 175): is the PC's one-time GL stall at ~29.5 s the game's or the machine's?
// A bare SDL2 + OpenGL (compat) window -- borderless over the main monitor, vsync on -- that draws a few hundred quads and calls
// glGetError each frame, as the game does, for N seconds. Every frame whose GL work (the draw calls + glGetError, not the swap) takes over
// 10 ms is printed with its time since start; the end prints the frame count and the longest. No game code.
// build: x86_64-w64-mingw32-g++ -O2 -std=c++17 tools/win/gl_stall_probe.cpp -I<SDL2>/include/SDL2 -L<SDL2>/lib -lmingw32 -lSDL2main -lSDL2
//        -lopengl32 -o build/win/gl_stall_probe.exe   (tools/win/t62_measure.sh's "probe" leg runs it)
// usage: gl_stall_probe.exe <seconds> [borderless | windowed | fullscreen]
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_opengl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char **argv) {
    const double secs = argc > 1 ? std::atof(argv[1]) : 40.0;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Rect b{0, 0, 1280, 720};
    SDL_GetDisplayBounds(0, &b);
    const char *mode = argc > 2 ? argv[2] : "borderless";
    SDL_Window *w = nullptr;
    if (!std::strcmp(mode, "windowed")) b.w = 1280, b.h = 720, w = SDL_CreateWindow("gl_stall_probe", 100, 100, b.w, b.h, SDL_WINDOW_OPENGL);
    else if (!std::strcmp(mode, "fullscreen")) w = SDL_CreateWindow("gl_stall_probe", b.x, b.y, b.w, b.h, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
    else w = SDL_CreateWindow("gl_stall_probe", b.x, b.y, b.w, b.h + 1, SDL_WINDOW_OPENGL | SDL_WINDOW_BORDERLESS);
    std::printf("probe: %s\n", mode);
    if (!w) return 1;
    SDL_GLContext c = SDL_GL_CreateContext(w);
    if (!c) return 1;
    SDL_GL_SetSwapInterval(1);
    std::printf("probe: %s / %s\n", reinterpret_cast<const char *>(glGetString(GL_VENDOR)), reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
    const double f = static_cast<double>(SDL_GetPerformanceFrequency());
    const Uint64 t0 = SDL_GetPerformanceCounter();
    double worst = 0.0, worst_at = 0.0;
    long frames = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {}
        const Uint64 a = SDL_GetPerformanceCounter();
        const double now = static_cast<double>(a - t0) / f;
        if (now >= secs) break;
        glViewport(0, 0, b.w, b.h);
        glClearColor(0.1f, 0.1f, 0.3f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, 640, 384, 0, -1, 1);
        glBegin(GL_QUADS);
        for (int i = 0; i < 400; ++i) {
            const float x = static_cast<float>((i * 37 + frames) % 620), y = static_cast<float>((i * 53) % 370);
            glColor3f((i % 7) / 7.f, (i % 5) / 5.f, 0.5f);
            glVertex2f(x, y), glVertex2f(x + 16, y), glVertex2f(x + 16, y + 12), glVertex2f(x, y + 12);
        }
        glEnd();
        (void)glGetError();
        const double work = static_cast<double>(SDL_GetPerformanceCounter() - a) / f * 1e3;
        if (work > 10.0) std::printf("probe: stall %.1f ms at %.3f s (frame %ld)\n", work, now, frames);
        if (work > worst) worst = work, worst_at = now;
        SDL_GL_SwapWindow(w);
        ++frames;
    }
    std::printf("probe: %ld frames in %.0f s, longest GL work %.1f ms at %.3f s\n", frames, secs, worst, worst_at);
    SDL_GL_DeleteContext(c);
    SDL_DestroyWindow(w);
    SDL_Quit();
    return 0;
}
