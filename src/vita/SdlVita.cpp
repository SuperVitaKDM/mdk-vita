// The few SDL calls the engine makes, on the PS Vita's own libraries: the buttons and sticks as
// SDL's gamepad events, the sound through sceAudioOut, the clock. The picture is vitaGL's (GlDevice).
#if defined(__vita__) || defined(MDK_VITA_TEST)

#include <SDL3/SDL.h>

#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <algorithm>
#include <cstdlib>
#include <atomic>
#include <cstring>
#include <deque>
#include <vector>

namespace
{
    constexpr int ScreenWidth = 960;
    constexpr int ScreenHeight = 544;
    constexpr SDL_JoystickID Pad = 1;

    // ---- Buttons ----

    // The Vita's buttons as an Xbox pad's (GamepadMap): Cross A, Circle B, Square X, Select Y; the
    // triggers: R fires, Triangle is the sniper scope; L runs (B).
    struct Pair
    {
        unsigned int Vita;
        SDL_GamepadButton Pad;
    };

    constexpr Pair Buttons[] = {
        {SCE_CTRL_CROSS, SDL_GAMEPAD_BUTTON_SOUTH}, {SCE_CTRL_CIRCLE, SDL_GAMEPAD_BUTTON_EAST},
        {SCE_CTRL_SQUARE, SDL_GAMEPAD_BUTTON_WEST}, {SCE_CTRL_SELECT, SDL_GAMEPAD_BUTTON_NORTH},
        {SCE_CTRL_START, SDL_GAMEPAD_BUTTON_START}, {SCE_CTRL_UP, SDL_GAMEPAD_BUTTON_DPAD_UP},
        {SCE_CTRL_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN}, {SCE_CTRL_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {SCE_CTRL_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT}, {SCE_CTRL_LTRIGGER, SDL_GAMEPAD_BUTTON_LEFT_STICK}};

    struct Axis
    {
        SDL_GamepadAxis Pad;
        int Last;
    };

    std::deque<SDL_Event> events;
    unsigned int held = 0;
    bool padAdded = false;
    Axis axes[] = {{SDL_GAMEPAD_AXIS_LEFTX, 0}, {SDL_GAMEPAD_AXIS_LEFTY, 0}, {SDL_GAMEPAD_AXIS_RIGHTX, 0}, {SDL_GAMEPAD_AXIS_RIGHTY, 0},
        {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0}, {SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0}};
    Uint64 lastPoll = 0;

    // A stick's byte as SDL's -32768 to 32767; its middle is never quite 128.
    int Stick(unsigned char v)
    {
        constexpr int Slack = 14;
        const int d = static_cast<int>(v) - 128;
        if (d > -Slack && d < Slack)
        {
            return 0;
        }

        const int past = d < 0 ? d + Slack : d - Slack;
        return std::clamp(past * 32767 / (127 - Slack), -32767, 32767);
    }

    void ReadPad()
    {
        if (!padAdded)
        {
            padAdded = true;
            sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
            SDL_Event e{};
            e.type = SDL_EVENT_GAMEPAD_ADDED;
            e.gdevice.which = Pad;
            events.push_back(e);
        }

        SceCtrlData pad;
        std::memset(static_cast<void*>(&pad), 0, sizeof pad);
        sceCtrlPeekBufferPositive(0, &pad, 1);
        for (const auto& pair : Buttons)
        {
            const bool down = (pad.buttons & pair.Vita) != 0;
            if (down == ((held & pair.Vita) != 0))
            {
                continue;
            }

            SDL_Event e{};
            e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
            e.gbutton.which = Pad;
            e.gbutton.button = static_cast<Uint8>(pair.Pad);
            e.gbutton.down = down;
            events.push_back(e);
        }

        held = pad.buttons;
        const int values[] = {Stick(pad.lx), Stick(pad.ly), Stick(pad.rx), Stick(pad.ry),
            (pad.buttons & SCE_CTRL_TRIANGLE) != 0 ? 32767 : 0, (pad.buttons & SCE_CTRL_RTRIGGER) != 0 ? 32767 : 0};
        for (int i = 0; i < 6; i++)
        {
            if (axes[i].Last == values[i])
            {
                continue;
            }

            axes[i].Last = values[i];
            SDL_Event e{};
            e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
            e.gaxis.which = Pad;
            e.gaxis.axis = static_cast<Uint8>(axes[i].Pad);
            e.gaxis.value = static_cast<Sint16>(values[i]);
            events.push_back(e);
        }
    }

    // ---- Sound: a ring of 16-bit stereo frames, one writer (the game) and one reader (the thread) ----

    constexpr int Rate = 44100;
    constexpr int Grain = 1024;
    constexpr unsigned int RingFrames = 1u << 14;
    short ring[RingFrames * 2];
    std::atomic<unsigned int> written{0};
    std::atomic<unsigned int> taken{0};
    std::atomic<bool> playing{false};
    int soundThread = -1;
    int soundPort = -1;

    int SoundMain(SceSize, void*)
    {
        // Three buffers in turn: sceAudioOut still plays the last ones while the next is filled.
        static short out[3][Grain * 2] __attribute__((aligned(64)));
        int turn = 0;
        while (playing.load())
        {
            auto* buffer = out[turn];
            turn = (turn + 1) % 3;
            const auto at = taken.load(std::memory_order_relaxed);
            const auto there = written.load(std::memory_order_acquire) - at;
            const auto take = std::min<unsigned int>(there, Grain);
            for (unsigned int i = 0; i < take; i++)
            {
                const auto from = ((at + i) & (RingFrames - 1)) * 2;
                buffer[i * 2] = ring[from];
                buffer[i * 2 + 1] = ring[from + 1];
            }

            std::memset(buffer + take * 2, 0, (Grain - take) * 2 * sizeof(short));
            taken.store(at + take, std::memory_order_release);
            sceAudioOutOutput(soundPort, buffer);
        }

        return sceKernelExitDeleteThread(0);
    }

    SDL_DisplayMode mode{};
}

// ---- Events ----

extern "C" bool SDL_PollEvent(SDL_Event* event)
{
    if (events.empty())
    {
        // Once a frame: the queue is read until it's empty.
        const auto now = sceKernelGetProcessTimeWide();
        if (lastPoll != 0 && now - lastPoll < 2000)
        {
            return false;
        }

        lastPoll = now;
        ReadPad();
        if (events.empty())
        {
            return false;
        }
    }

    *event = events.front();
    events.pop_front();
    return true;
}

extern "C" SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID) { return reinterpret_cast<SDL_Gamepad*>(&padAdded); }
extern "C" void SDL_CloseGamepad(SDL_Gamepad*) {}
extern "C" SDL_Keymod SDL_GetModState(void) { return SDL_KMOD_NONE; }
extern "C" const char* SDL_GetScancodeName(SDL_Scancode) { return ""; }
extern "C" SDL_Scancode SDL_GetScancodeFromName(const char*) { return SDL_SCANCODE_UNKNOWN; }

// ---- The window: the screen ----

extern "C" bool SDL_Init(SDL_InitFlags) { return true; }
extern "C" bool SDL_InitSubSystem(SDL_InitFlags flags) { return (flags & SDL_INIT_SENSOR) == 0; }
extern "C" void SDL_QuitSubSystem(SDL_InitFlags) {}
extern "C" void SDL_Quit(void) {}
extern "C" const char* SDL_GetError(void) { return ""; }
extern "C" int SDL_GetVersion(void) { return SDL_VERSION; }
extern "C" bool SDL_SetHint(const char*, const char*) { return true; }
extern "C" SDL_Window* SDL_CreateWindow(const char*, int, int, SDL_WindowFlags) { return reinterpret_cast<SDL_Window*>(&mode); }
extern "C" void SDL_DestroyWindow(SDL_Window*) {}

extern "C" bool SDL_GetWindowSize(SDL_Window*, int* w, int* h)
{
    *w = ScreenWidth;
    *h = ScreenHeight;
    return true;
}

extern "C" bool SDL_SetWindowSize(SDL_Window*, int, int) { return true; }
extern "C" bool SDL_SetWindowFullscreen(SDL_Window*, bool) { return true; }
extern "C" bool SDL_SetWindowFullscreenMode(SDL_Window*, const SDL_DisplayMode*) { return true; }
extern "C" bool SDL_SetWindowRelativeMouseMode(SDL_Window*, bool) { return true; }
extern "C" bool SDL_SetWindowIcon(SDL_Window*, SDL_Surface*) { return true; }
extern "C" bool SDL_StartTextInput(SDL_Window*) { return true; }
extern "C" bool SDL_StartTextInputWithProperties(SDL_Window*, SDL_PropertiesID) { return true; }
extern "C" bool SDL_StopTextInput(SDL_Window*) { return true; }
extern "C" bool SDL_TextInputActive(SDL_Window*) { return true; }
extern "C" SDL_DisplayID SDL_GetDisplayForWindow(SDL_Window*) { return 1; }
extern "C" SDL_DisplayOrientation SDL_GetCurrentDisplayOrientation(SDL_DisplayID) { return SDL_ORIENTATION_LANDSCAPE; }
extern "C" float SDL_GetWindowDisplayScale(SDL_Window*) { return 1.0f; }
extern "C" float SDL_GetWindowPixelDensity(SDL_Window*) { return 1.0f; }

extern "C" const SDL_DisplayMode* SDL_GetDesktopDisplayMode(SDL_DisplayID)
{
    mode.displayID = 1;
    mode.w = ScreenWidth;
    mode.h = ScreenHeight;
    mode.pixel_density = 1.0f;
    mode.refresh_rate = 60.0f;
    return &mode;
}

extern "C" SDL_DisplayMode** SDL_GetFullscreenDisplayModes(SDL_DisplayID, int* count)
{
    *count = 0;
    return nullptr;
}

extern "C" bool SDL_GetDisplayUsableBounds(SDL_DisplayID, SDL_Rect* rect)
{
    *rect = {0, 0, ScreenWidth, ScreenHeight};
    return true;
}

extern "C" bool SDL_GetWindowSafeArea(SDL_Window*, SDL_Rect* rect)
{
    *rect = {0, 0, ScreenWidth, ScreenHeight};
    return true;
}

// ---- What only a PC has ----

extern "C" SDL_PropertiesID SDL_CreateProperties(void) { return 0; }
extern "C" void SDL_DestroyProperties(SDL_PropertiesID) {}
extern "C" bool SDL_SetBooleanProperty(SDL_PropertiesID, const char*, bool) { return true; }
extern "C" bool SDL_SetNumberProperty(SDL_PropertiesID, const char*, Sint64) { return true; }
extern "C" SDL_Surface* SDL_CreateSurfaceFrom(int, int, SDL_PixelFormat, void*, int) { return nullptr; }
extern "C" void SDL_DestroySurface(SDL_Surface*) {}
extern "C" SDL_Cursor* SDL_CreateColorCursor(SDL_Surface*, int, int) { return nullptr; }
extern "C" bool SDL_SetCursor(SDL_Cursor*) { return true; }
extern "C" void SDL_DestroyCursor(SDL_Cursor*) {}
extern "C" SDL_SensorID* SDL_GetSensors(int* count)
{
    *count = 0;
    return nullptr;
}

extern "C" SDL_SensorType SDL_GetSensorTypeForID(SDL_SensorID) { return SDL_SENSOR_UNKNOWN; }
extern "C" SDL_Sensor* SDL_OpenSensor(SDL_SensorID) { return nullptr; }
extern "C" void SDL_CloseSensor(SDL_Sensor*) {}
extern "C" void SDL_free(void* memory) { std::free(memory); }
#if defined(MDK_VITA_TEST)
extern "C" SDL_SharedObject* SDL_LoadObject(const char*) { return nullptr; }
extern "C" SDL_FunctionPointer SDL_LoadFunction(SDL_SharedObject*, const char*) { return nullptr; }
#endif
extern "C" SDL_IOStream* SDL_IOFromConstMem(const void*, size_t) { return nullptr; }
extern "C" SDL_Surface* SDL_LoadPNG_IO(SDL_IOStream*, bool) { return nullptr; }

// ---- Time ----

extern "C" Uint64 SDL_GetTicksNS(void) { return static_cast<Uint64>(sceKernelGetProcessTimeWide()) * 1000u; }
extern "C" void SDL_DelayPrecise(Uint64 ns) { sceKernelDelayThread(static_cast<SceUInt>(ns / 1000u)); }

// ---- Sound ----

extern "C" SDL_AudioStream* SDL_OpenAudioDeviceStream(SDL_AudioDeviceID, const SDL_AudioSpec*, SDL_AudioStreamCallback, void*)
{
    // The music port: the main one only takes 48000.
    soundPort = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, Grain, Rate, SCE_AUDIO_OUT_MODE_STEREO);
    if (soundPort < 0)
    {
        return nullptr;
    }

    playing = true;
    // Above the game's own thread (0x10000100): the sound never waits for a busy frame.
    // The fourth core where a plugin has opened it, else any.
    soundThread = sceKernelCreateThread("mdk sound", SoundMain, 0x10000100 - 32, 0x10000, 0, 0x80000, nullptr);
    if (soundThread < 0)
    {
        soundThread = sceKernelCreateThread("mdk sound", SoundMain, 0x10000100 - 32, 0x10000, 0, 0, nullptr);
    }

    if (soundThread < 0)
    {
        sceAudioOutReleasePort(soundPort);
        return nullptr;
    }

    sceKernelStartThread(soundThread, 0, nullptr);
    return reinterpret_cast<SDL_AudioStream*>(ring);
}

extern "C" bool SDL_ResumeAudioStreamDevice(SDL_AudioStream*) { return true; }

// In bytes of 32-bit stereo, as the engine counts.
extern "C" int SDL_GetAudioStreamQueued(SDL_AudioStream*)
{
    return static_cast<int>(written.load(std::memory_order_relaxed) - taken.load(std::memory_order_acquire)) * 2 * static_cast<int>(sizeof(float));
}

extern "C" bool SDL_PutAudioStreamData(SDL_AudioStream*, const void* data, int length)
{
    const auto* samples = static_cast<const float*>(data);
    const auto at = written.load(std::memory_order_relaxed);
    const auto room = RingFrames - (at - taken.load(std::memory_order_acquire));
    const auto frames = std::min<unsigned int>(static_cast<unsigned int>(length) / (2u * sizeof(float)), room);
    for (unsigned int i = 0; i < frames; i++)
    {
        const auto to = ((at + i) & (RingFrames - 1)) * 2;
        for (unsigned int c = 0; c < 2; c++)
        {
            ring[to + c] = static_cast<short>(std::clamp(samples[i * 2 + c], -1.0f, 1.0f) * 32767.0f);
        }
    }

    written.store(at + frames, std::memory_order_release);
    return true;
}

extern "C" void SDL_DestroyAudioStream(SDL_AudioStream*)
{
    playing = false;
    if (soundThread >= 0)
    {
        sceKernelWaitThreadEnd(soundThread, nullptr, nullptr);
    }

    sceAudioOutReleasePort(soundPort);
}

#endif
