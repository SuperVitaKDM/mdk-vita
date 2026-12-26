#pragma once

#include <array>
#include <string>

struct SDL_Window;

// OpenGL ES 2 as vitaGL (the Vita) and Mesa (the tests on a PC) both have it.
#if defined(__vita__)
#include <vitaGL.h>
#else
#include <GLES2/gl2.h>
#endif

namespace Mdk::Engine::Render
{
    // The GL context of the window: vitaGL's, or an SDL one on a PC.
    class GlDevice
    {
    public:
        // Makes the context; throws when there is none.
        static void Open(SDL_Window* window, int width, int height);

        // Shows the frame.
        static void Swap(bool wait);

        static std::string Name();

        // The shaders of a program: Cg on the Vita, GLSL elsewhere.
        static unsigned int Compile(unsigned int stage, const char* source, const std::string& name);

        // Free memory (KB) of the kinds vitaGL knows, for the log; empty on a PC.
        static std::string Memory();

        // Where the game is, for the log's speed lines.
        static std::string Place;

        // The profiler's sections, summed since the last line: scene, render, physics, scripts, audio (ms).
        static std::array<float, 5> Parts;

        // Every 5 seconds that were slow, or in another place (writing the line takes a while itself): the frames a second, the slowest frame, the game's own time (the rest is the
        // picture's chip and the screen) and the draws.
        static void LogSpeed(long long busyTicks, int draws, int triangles);

    private:
        static SDL_Window* _window;
    };
}
