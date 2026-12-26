#if defined(MDK_GL)

#include "engine/render/GlDevice.h"

#include "core/Console.h"
#include "core/DotNet.h"

#include <algorithm>
#include <format>

#if defined(MDK_VITA_TEST)
#include <EGL/egl.h>
#include <cstdio>
#include <cstdlib>
#elif !defined(__vita__)
#include <SDL3/SDL.h>
#endif

namespace Mdk::Engine::Render
{
    SDL_Window* GlDevice::_window = nullptr;
    std::string GlDevice::Place;
    std::array<float, 5> GlDevice::Parts{};

    void GlDevice::LogSpeed(long long busyTicks, int draws, int triangles)
    {
        constexpr double LogTime = 5.0;
        constexpr double SlowFrame = 0.020;
        static long long start = 0, last = 0;
        static double busy = 0, worst = 0, worstBusy = 0;
        static int frames = 0, slow = 0, mostDraws = 0, mostTriangles = 0;
        const auto second = static_cast<double>(StopwatchFrequency);
        const auto now = StopwatchTicks();
        if (start == 0)
        {
            start = last = now;
            return;
        }

        const auto frame = static_cast<double>(now - last) / second;
        last = now;
        const auto own = static_cast<double>(busyTicks) / second;
        frames++;
        busy += own;
        worst = std::max(worst, frame);
        worstBusy = std::max(worstBusy, own);
        slow += frame > SlowFrame ? 1 : 0;
        mostDraws = std::max(mostDraws, draws);
        mostTriangles = std::max(mostTriangles, triangles);
        const auto time = static_cast<double>(now - start) / second;
        if (time < LogTime)
        {
            return;
        }

        constexpr double GoodSpeed = 58.0;
        static std::string place;
        if (frames / time < GoodSpeed || place != Place)
        {
        place = Place;
        const auto n = static_cast<float>(frames);
        Console::WriteLine(std::format("speed: {:.1f} fps, {} of {} frames slow, slowest {:.0f} ms; game {:.1f} ms (most {:.0f}); draws {}, triangles {}; scene {:.1f} render {:.1f} physics {:.1f} scripts {:.1f} audio {:.1f} | {} | {}",
            frames / time, slow, frames, worst * 1000.0, busy * 1000.0 / frames, worstBusy * 1000.0, mostDraws, mostTriangles,
            Parts[0] / n, Parts[1] / n, Parts[2] / n, Parts[3] / n, Parts[4] / n, Place, Memory()));
        }

        Parts = {};
        start = now;
        busy = worst = worstBusy = 0;
        frames = slow = mostDraws = mostTriangles = 0;
    }

#if defined(__vita__)
    void GlDevice::Open(SDL_Window* window, int, int)
    {
        _window = window;
        // 4 MB of vertices and uniforms a frame beside vitaGL's own pools.
        vglInitExtended(0x100000, 960, 544, 0x1000000, SCE_GXM_MULTISAMPLE_NONE);
    }

    void GlDevice::Swap(bool wait)
    {
        vglWaitVblankStart(wait ? GL_TRUE : GL_FALSE);
        vglSwapBuffers(GL_FALSE);
    }

    std::string GlDevice::Name() { return "vitaGL"; }

    std::string GlDevice::Memory()
    {
        return std::format("video {} KB, main {} KB free", vglMemFree(VGL_MEM_VRAM) / 1024, vglMemFree(VGL_MEM_RAM) / 1024);
    }
#elif defined(MDK_VITA_TEST)
    // The Vita's own code on a PC, drawing into a buffer.
    void GlDevice::Open(SDL_Window*, int width, int height)
    {
        auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        eglInitialize(display, nullptr, nullptr);
        const EGLint wanted[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
        EGLConfig config = nullptr;
        EGLint count = 0;
        eglChooseConfig(display, wanted, &config, 1, &count);
        const EGLint size[] = {EGL_WIDTH, width, EGL_HEIGHT, height, EGL_NONE};
        auto surface = eglCreatePbufferSurface(display, config, size);
        const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        eglMakeCurrent(display, surface, surface, eglCreateContext(display, config, EGL_NO_CONTEXT, version));
    }

    void GlDevice::Swap(bool)
    {
        // MDK_SHOTS=n: every nth frame as /tmp/shots/number.ppm.
        static int frame = 0;
        static const int every = std::getenv("MDK_SHOTS") != nullptr ? std::atoi(std::getenv("MDK_SHOTS")) : 0;
        if (every > 0 && ++frame % every == 0)
        {
            static unsigned char pixels[960 * 544 * 4];
            glReadPixels(0, 0, 960, 544, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            if (auto* f = std::fopen(std::format("/tmp/shots/{:05}.ppm", frame).c_str(), "wb"))
            {
                std::fputs("P6 960 544 255\n", f);
                for (int y = 543; y >= 0; y--)
                {
                    for (int x = 0; x < 960; x++)
                    {
                        std::fwrite(&pixels[(y * 960 + x) * 4], 1, 3, f);
                    }
                }

                std::fclose(f);
            }
        }

        glFinish();
    }

    std::string GlDevice::Name() { return reinterpret_cast<const char*>(glGetString(GL_RENDERER)); }

    std::string GlDevice::Memory() { return ""; }
#else
    void GlDevice::Open(SDL_Window* window, int, int)
    {
        _window = window;
        auto context = SDL_GL_CreateContext(window);
        if (context == nullptr || !SDL_GL_MakeCurrent(window, context))
        {
            throw InvalidOperationException(std::format("SDL_GL_CreateContext: {}", SDL_GetError()));
        }
    }

    void GlDevice::Swap(bool) { SDL_GL_SwapWindow(_window); }

    std::string GlDevice::Name() { return reinterpret_cast<const char*>(glGetString(GL_RENDERER)); }

    std::string GlDevice::Memory() { return ""; }
#endif

    unsigned int GlDevice::Compile(unsigned int stage, const char* source, const std::string& name)
    {
#if defined(__vita__) && defined(GL_CG_VERTEX_SHADER_EXT)
        // vitaGL takes plain shaders for GLSL.
        stage = stage == GL_VERTEX_SHADER ? GL_CG_VERTEX_SHADER_EXT : GL_CG_FRAGMENT_SHADER_EXT;
#endif
        auto shader = glCreateShader(stage);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (ok == 0)
        {
            char log[2048] = {};
            GLsizei length = 0;
            glGetShaderInfoLog(shader, sizeof log - 1, &length, log);
            throw InvalidOperationException(std::format("Shader {}: {}", name, log));
        }

        return shader;
    }
}

#endif
