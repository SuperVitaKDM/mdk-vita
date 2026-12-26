#pragma once

#include "core/Drawing.h"
#include "core/DotNet.h"
#include "core/Numerics.h"
#include "core/TimeSpan.h"
#include "engine/platform/Display.h"
#include "engine/render/DepthBands.h"
#include "engine/render/GpuBackend.h"
#include "engine/render/PointLights.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stack>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Mdk::Engine::Platform
{
    class Window;
}

namespace Mdk::Engine::Render
{
    // A corner of a triangle: position (MDK coordinates, Z up), texture coordinates (0-1
    // over one frame) and a colour (RGBA8, R in the low byte; white unless given) multiplying the
    // material's, interpolated across the triangle (Gouraud).
    struct Vertex
    {
        static constexpr uint White = 0xFFFFFFFFu;

        Vector3 Position;
        Vector2 Uv;
        // C#'s default(Vertex) is all zero; the constructors give White.
        uint Colour = 0;

        constexpr Vertex() = default;
        constexpr Vertex(Vector3 position, Vector2 uv) : Position(position), Uv(uv), Colour(White) {}
        constexpr Vertex(Vector3 position, Vector2 uv, uint colour) : Position(position), Uv(uv), Colour(colour) {}

        // A colour packed for Colour.
        static constexpr uint Rgba(byte r, byte g, byte b, byte a)
        {
            return r | static_cast<uint>(g) << GreenShift | static_cast<uint>(b) << BlueShift | static_cast<uint>(a) << AlphaShift;
        }

    private:
        static constexpr int GreenShift = 8;
        static constexpr int BlueShift = 16;
        static constexpr int AlphaShift = 24;
    };

    // How a batch is drawn.
    enum class Pass
    {
        // Opaque, back faces culled (arenas).
        Solid,
        // Opaque, both faces (models).
        DoubleSided,
        // The panorama where the sky behind would be, both faces (mirrors).
        Mirror,
        // Blended by alpha, both faces, after the opaque ones (glass).
        Blended,
        // Opaque, both faces, over the scene without depth (the fall's explosions).
        OnTop,
        // The 2D canvas over the scene (HUD, menus): blended, no depth.
        Overlay,
    };

    // How a blended pass meets what's behind: mixed by alpha, or added (scaled by alpha).
    enum class Blend { Alpha, Add };

    // What a mesh's vertices make: triangles (three each) or lines (two each, one pixel wide).
    enum class Primitive { Triangles, Lines };

    // How a surface is shaded.
    enum class Shading
    {
        // The original: nearest texels, unlit.
        Original,
        // The enhanced look: filtered texels, lit by the sun and the light all around, shadowed,
        // hazy; casts shadows.
        Lit,
        // The enhanced look's sprites: filtered texels, edges cut where half covered, hazy; no
        // light and no shadow.
        Sprite,
    };

    // How images are sampled: nearest pixels or filtered.
    enum class Sampling { Nearest, Linear };

    // Multisample anti-aliasing of the frame.
    enum class AntiAliasing { Off, X2, X4 };

    // Whether the sun casts shadows.
    enum class Shadows { Off, On };

    // How much the enhanced look's passes cost: Full (desktops), or Mobile (Android: a
    // 1024² shadow map, the ambient occlusion at half the frame's sides; the post pass blurs it up).
    enum class EffectQuality { Full, Mobile };

    // The enhanced look's light: the sun (the way its light goes, its linear colour), the
    // light from the sky above and from the ground below (linear colours, blended by a face's
    // up component), the exposure scaling it all, the sun's shadows and how far they reach, the glow,
    // and the haze (its colour, its density per unit).
    struct Lighting
    {
        Vector3 SunDirection;
        Vector3 Sun;
        Vector3 Sky;
        Vector3 Ground;
        float Exposure = 0;
        Render::Shadows Shadows = Render::Shadows::Off;
        float ShadowDistance = 0;
        float Glow = 0;
        Vector4 HazeColour;
        float HazeDensity = 0;

        bool operator==(const Lighting&) const = default;
    };

    // A surface: an index texture through a palette, a flat colour, or a mirror showing the
    // panorama RowShift rows lower or higher; Shading picks the
    // original look or the enhanced one; Blend applies to the blended passes;
    // DepthLayer draws it that many steps nearer in depth (a poster over its wall).
    struct Material
    {
        static constexpr int None = -1;

        int Texture = 0;
        int Palette = 0;
        Vector4 Colour;
        int FrameCount = 0;
        Render::Pass Pass = Render::Pass::Solid;
        float RowShift = 0.0f;
        Render::Shading Shading = Render::Shading::Original;
        Render::Blend Blend = Render::Blend::Alpha;
        int DepthLayer = 0;

        constexpr Material() = default;
        constexpr Material(int texture, int palette, Vector4 colour, int frameCount, Render::Pass pass, float rowShift = 0.0f,
            Render::Shading shading = Render::Shading::Original, Render::Blend blend = Render::Blend::Alpha, int depthLayer = 0)
            : Texture(texture), Palette(palette), Colour(colour), FrameCount(frameCount), Pass(pass), RowShift(rowShift),
              Shading(shading), Blend(blend), DepthLayer(depthLayer) {}

        bool operator==(const Material&) const = default;

        static constexpr Material Flat(Vector4 colour, Render::Pass pass) { return {None, None, colour, 1, pass}; }

        static constexpr Material Mirror(float rowShift) { return {None, None, Vector4::One(), 1, Render::Pass::Mirror, rowShift}; }
    };

    // The level's panorama (index texture and palette ids): WrapWidth
    // columns cover 360 degrees, HorizonRow at eye level; the screen above and below
    // it takes palette colours TopColour and BottomColour.
    struct Panorama
    {
        int Sky = 0;
        int MirrorSky = 0;
        int Palette = 0;
        float WrapWidth = 0;
        float HorizonRow = 0;
        float Offset = 0;
        float Height = 0;
        int TopColour = 0;
        int BottomColour = 0;
        Render::Sampling Sampling = Render::Sampling::Nearest;

        bool operator==(const Panorama&) const = default;
    };

    // What is behind the scene (the scripts' sky modes, 0x574304): the panorama, the clear
    // colour, or the last frame kept.
    enum class Backdrop { Sky, Clear, Keep };

    // A view's camera: what a stereo eye is built from (the projection is shifted off-centre
    // for convergence).
    struct ViewCamera
    {
        Vector3 Forward;
        Vector3 Up;
        Matrix4x4 Projection;
        float Near = 0;

        bool operator==(const ViewCamera&) const = default;

        // Clip space to world directions for the sky, built from the camera's axes and its
        // projection: (x, y, 1, 1) goes to forward + right·x′ + up·y′, on one plane. sky.hlsl
        // blends its screen triangle's corners across the pixels, which is right only for corners in one
        // plane: inverting rotation × projection in float32 (near 0.5, far 20000) put them off it at clip
        // depth 1, by an error that changed with the camera's angle, and the sky shook by several pixels
        // when turning while the world stayed still.
        Matrix4x4 SkyDirections() const;
    };

    // The camera: its view-projection, the inverse of its rotation and projection (clip space
    // to world directions, for the sky), and its position.
    struct View
    {
        Matrix4x4 ViewProjection;
        Matrix4x4 ClipToDirection;
        Vector3 Position;
        std::optional<ViewCamera> Camera;

        // The scope's and its rounds' cameras' sky: the panorama at its own size, a pixel each on a picture of Size,
        // however far the scope zooms. The azimuth (degrees from +Y towards +X) is at the picture's centre
        // column; at CentreRow is eye level, moved by the panorama's height times Down (the sine of
        // looking down).
        struct FlatSky
        {
            float Azimuth = 0.0f;
            float Down = 0.0f;
            float CentreRow = 0.0f;
            Vector2 Size{};

            bool operator==(const FlatSky&) const = default;
        };

        std::optional<FlatSky> Flat = std::nullopt;

        bool operator==(const View&) const = default;

        // The view from an eye side (−1 the left, +1 the right; 0 the view
        // itself): the eyes are separation apart, parallel, and their images converge
        // at convergence (0 or less: at infinity). A view without a camera (the 2D
        // screens) stays as it is.
        View Eye(float side, float separation, float convergence) const;
    };

    // What the last frame drew: its GPU draw calls and triangles (lines count none), and the
    // milliseconds it waited for the GPU (the swapchain: earlier frames, the display's refresh; with
    // GpuSync::Wait, this frame's GPU work).
    struct RenderStats
    {
        int DrawCalls = 0;
        int Triangles = 0;
        float GpuWait = 0.0f;

        bool operator==(const RenderStats&) const = default;
    };

    // Whether a frame returns once submitted, or waits until the GPU has drawn it (measures).
    enum class GpuSync { Async, Wait };

    // Where a hidden window's frames go: off screen only, or also through its swapchain as a
    // shown window's do (tests).
    enum class HiddenFrames { Offscreen, Swapchain };

    // What an inset shows: the frame's scene again through its own camera, or only what was
    // drawn between Renderer::BeginInset and Renderer::EndInset.
    enum class InsetContent { Scene, Own };

    // Whether an inset is drawn under the 2D canvas or over it.
    enum class InsetLayer { UnderCanvas, OverCanvas };

    // How a frame holds the two eyes of a stereo view; Renderer::StereoMode.
    enum class Stereo
    {
        // One view: no stereo.
        Off,
        // Side by side: the left eye's image in the left half of the frame (3D TVs).
        Sbs,
        // Full side by side: each eye's half with its own aspect, seen as it is (VR viewers,
        // PC glasses).
        SbsFull,
        // Full side by side with the halves exchanged, for crossed free viewing (the left eye's
        // image in the right half).
        CrossView,
        // Row-interleaved: even rows the left eye (row-interleaved displays, shutter glasses).
        Interlaced,
        // Row-interleaved the other way: even rows the right eye.
        InterlacedReversed,
        // Top and bottom (over-under): the left eye's image in the top half.
        Tab,
        // Top and bottom with the halves exchanged: the right eye's image in the top half.
        TabReversed,
        // A phone in a VR viewer: full side by side, each half bent against the lens
        // (barrel), the HUD and the menus kept to the middle (StereoModes::CanvasZoom).
        Vr,
    };

    // The stereo modes and their names (the options page, the console, --stereo).
    class StereoModes
    {
    public:
        // The modes' names, by value (the options page's).
        static constexpr std::array<std::string_view, 9> Names{
            "Off", "Side by side (half)", "Side by side (full)", "Cross view", "Interlaced", "Interlaced reverse", "Top and bottom", "Top and bottom rev.", "VR viewer (phone)"};

        // The most the eyes go apart and the farthest their images converge (the sliders).
        static constexpr float MaxSeparation = 2.0f;
        static constexpr float MinConvergence = 1.0f;
        static constexpr float MaxConvergence = 4000.0f;

        // The mode of a name: the page's, or a short one (off, sbs, sbsfull, crossview, int, intr).
        static bool TryParse(const std::string& name, Stereo& stereo);

        // An eye's camera aspect in a frame of aspect: full side by side
        // halves it (16:9 → 8:9 an eye); the others keep it (the TV stretches half side by side back).
        static float EyeAspect(Stereo stereo, float aspect)
        {
            return stereo == Stereo::SbsFull || stereo == Stereo::CrossView || stereo == Stereo::Vr ? aspect / 2.0f : aspect;
        }

        // The canvas' size in an eye's view: smaller in the VR viewer, whose lenses blur the edges.
        static float CanvasZoom(Stereo stereo) { return stereo == Stereo::Vr ? VrCanvas : 1.0f; }

    private:
        // The VR viewer's canvas: the share of an eye's view the HUD and the menus take.
        static constexpr float VrCanvas = 0.7f;
    };

    // Draws paletted triangle meshes with SDL_GPU.
    //  game ──► Renderer ──► offscreen colour + depth ──blit──► swapchain
    //              │                    └─download──► screenshot (BMP)
    //              └ meshes, index textures, palettes (GPU resources by id)
    class Renderer
    {
    public:
        // ---- Renderer.cs ----

        // The 2D canvas: CanvasHeight units high like the original's view, as
        // wide as the window's aspect makes it; quads collected each frame into one dynamic mesh.
        static constexpr float CanvasHeight = 360.0f;

        static constexpr int FullScale = 100;
        static constexpr int AutoScale = 0;
        // The render scales (%): the frame is drawn at this share of the window's size, then
        // stretched to it (below 100: faster, blurrier; above: supersampled); Auto picks one by the
        // window's pixels (AutoPercent).
        static constexpr std::array<int, 5> Scales{AutoScale, 50, 100, 150, 200};

        // The offscreen frame of a hidden window (the shown one's default size).
        static constexpr Platform::Resolution DefaultHiddenSize{1280, 960};

        // The textures and meshes created so far; Release frees those created after.
        struct Scope
        {
            int Textures = 0;
            int Buffers = 0;

            bool operator==(const Scope&) const = default;
        };

        explicit Renderer(Platform::Window& window, GpuBackend backend = GpuBackend::Auto);
        // C#'s Dispose.
        ~Renderer();
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        // A point of the window (in its coordinates) on the canvas.
        Vector2 CanvasPoint(float x, float y) const;

        // The canvas clear of the window's cut-outs and rounded corners (its safe area's
        // insets taken off the whole canvas); all of it on a desktop.
        RectangleF CanvasSafeArea() const;

        Scope Mark() const { return {static_cast<int>(_textures.size()), static_cast<int>(_meshes.size())}; }

        // Frees the textures and meshes created after scope (a screen of
        // the game ends): their ids are reused.
        void Release(Scope scope);

        // The canvas's width for the window's aspect.
        float CanvasWidth() const { return CanvasHeight * AspectRatio(); }

        // Draws part of an index texture (source in its pixels) on the canvas,
        // tinted (alpha fades it); palette index 0 stays transparent.
        void DrawImage(int texture, int palette, Vector2 textureSize, RectangleF source, RectangleF target, Vector4 tint);

        // Fills a rectangle of the canvas with a colour (alpha blends it).
        void FillRect(RectangleF target, Vector4 colour);

        // Adds a colour, scaled by its alpha, to a rectangle of the canvas (clamped at white).
        void AddRect(RectangleF target, Vector4 colour);

        // A rectangle's outline, width units thick, inside it.
        void FrameRect(RectangleF target, float width, Vector4 colour);

        // The sky and mirrors' panorama; without one the screen is cleared to a colour.
        std::optional<Render::Panorama> Panorama;

        // What the scene is drawn over; the sky needs a Panorama.
        Render::Backdrop Backdrop = Render::Backdrop::Sky;

        // The backend asked for at start (Options, Display: a change applies after a restart).
        GpuBackend Requested() const { return _requested; }

        // The device's backend, name and driver.
        const GpuInfo& Gpu() const { return _gpu; }

        // The backends of this OS whose shaders are embedded and whose driver SDL has.
        static std::vector<GpuBackend> Backends();

        // An 8-bit index texture; frames of animated ones stacked vertically.
        int CreateIndexTexture(int width, int height, std::span<const byte> indices);

        // New pixels for a texture of the same size (a video's frame, a fading palette).
        void UpdateTexture(int texture, int width, int height, std::span<const byte> pixels);

        // A 256-colour palette, RGBA8.
        int CreatePalette(std::span<const byte> rgba);

        int CreateRgbaTexture(int width, int height, std::span<const byte> rgba);

        // A vertex buffer of triangles (three vertices each).
        int CreateMesh(std::span<const Vertex> vertices);

        // A vertex buffer of up to capacity vertices, rewritten with
        // UpdateMesh (sprites).
        int CreateDynamicMesh(int capacity);

        // New vertices for a dynamic mesh, uploaded before the next frame is drawn.
        void UpdateMesh(int mesh, std::span<const Vertex> vertices);

        // Room for count vertices of this frame only (posed models), drawn
        // from mesh at first; empty when the frame's stream is full.
        // No buffer is made or filled per draw: the stream is uploaded once, before the frame.
        std::span<Vertex> Stream(int count, int& mesh, int& first);

        // The depth band of the draws queued from now on (front again after each frame).
        DepthBand Band = DepthBand::Front;

        // Queues triangles of a mesh for the next frame; frame picks an animated texture's frame.
        void Draw(int mesh, int firstVertex, int vertexCount, const Material& material, int frame = 0);

        // Queues triangles of a mesh placed in the world by world (models).
        void Draw(int mesh, int firstVertex, int vertexCount, const Material& material, int frame, const Matrix4x4& world);

        // Queues lines of a mesh (two vertices each) in a material's colour (not a mirror).
        void DrawLines(int mesh, int firstVertex, int vertexCount, const Material& material);

        // Draws the queued batches (opaque first, then blended) and shows them. With
        // screenshot, also saves the frame as a BMP.
        void Present(const View& view, Vector4 clearColour, const std::optional<std::string>& screenshot = std::nullopt);

        // How Present meets the GPU.
        GpuSync Sync = GpuSync::Async;

        // Draws on the canvas over every frame, whoever presents it, just before (the
        // developer tools).
        std::function<void()> Overlay;

        // The last presented frame's draws (the debug overlay).
        RenderStats Stats() const { return _stats; }

        // The render scale (%) of a shown window; a hidden one draws HiddenSize.
        int RenderScale = FullScale;

        // The render scale (%) Auto picks for a window: its frame about 1080p's pixels, never
        // above the window's own nor below half its sides.
        //   2880 x 1800 tablet: √(2.07 MP / 5.18 MP) = 63 %   2400 x 1080 phone: 89 %   1920 x 1080: 100 %
        static int AutoPercent(uint width, uint height);

        // VSync as asked for; the mode used falls back to one the window supports.
        Render::VSync VSync() const { return _vsync; }
        void SetVSync(Render::VSync value);

        // The frame's size (the last drawn).
        Platform::Resolution Target() const { return {static_cast<int>(_targetWidth), static_cast<int>(_targetHeight)}; }

        // The swapchain's and the depth buffer's formats, e.g. B8G8R8A8_UNORM, D32_FLOAT.
        const std::string& SwapchainFormat() const { return _swapchainFormat; }
        const std::string& DepthFormat() const { return _depthFormatName; }

        // The samples per pixel (MSAA; 1: off).
        int Samples() const { return static_cast<int>(_samples); }

        // The frame size of a hidden window (--size; tests, videos).
        Platform::Resolution HiddenSize = DefaultHiddenSize;

        // A hidden window's frames through its swapchain too (--swapchain; tests).
        Render::HiddenFrames HiddenFrames = Render::HiddenFrames::Offscreen;

        // The cameras' and the canvas' aspect: the frame's, or an eye's half in full side by side.
        float AspectRatio() const;

        // ---- Renderer.Stereo.cs ----

        // How the frame holds the two eyes; Stereo::Off without stereo.
        Stereo StereoMode = Stereo::Off;

        // The eyes' distance apart (MDK units) and the distance their images converge at
        // (the same point on the screen in both; 0 or less: parallel rays, converging at infinity).
        float StereoSeparation = 0.25f;
        float StereoConvergence = 10.0f;

        // ---- Renderer.Enhanced.cs ----

        // The enhanced look's cost (Android's default: Mobile); a change makes the shadow map
        // and the occlusion's target again.
        EffectQuality Quality() const { return _quality; }
        void SetQuality(EffectQuality value);

        // The occlusion target's side for a frame's: whole texels of step
        // pixels, the last one partly off the frame (1801 / 2 ─► 901).
        static uint OcclusionSide(uint side, uint step) { return (side + step - 1) / step; }

        // The enhanced look's light for the scene; null: the original look.
        std::optional<Render::Lighting> Lighting;

        // The frame's point lights (the enhanced look's): the game fills them each frame.
        PointLights& Lights() { return _lights; }

        // How the canvas samples its images.
        Sampling CanvasSampling = Sampling::Nearest;

        Render::AntiAliasing AntiAliasing = Render::AntiAliasing::Off;

        // ---- Renderer.Gamma.cs ----

        static constexpr float MinGamma = 0.5f;
        static constexpr float MaxGamma = 2.0f;
        static constexpr float DefaultGamma = 1.0f;

        // Above 1 brighter (the darks lifted), below 1 darker.
        float Gamma = DefaultGamma;

        // ---- Renderer.Insets.cs ----

        // Starts an inset in area (canvas units) seen through
        // view; with InsetContent::Own, draws until
        // EndInset go into it.
        void BeginInset(const View& view, RectangleF area, InsetContent content, InsetLayer layer);

        void EndInset() { _open = nullptr; }

        // ---- Renderer.Colours.cs ----

        // Asks for a material's colour texture (the enhanced look's surfaces and sprites; nothing
        // for the others): those of a level's load are all made in one copy pass before its first frame.
        void Prepare(const Material& material);

        // Gives a material's colour texture instead of its index texture through its palette
        // (an HD texture: width x height a frame, any size,
        // premultiplied RGBA8, the material's frames stacked downwards). Kept until its index texture or
        // palette change (then expanded again) or its scope is released.
        void Replace(const Material& material, int width, int height, std::vector<byte> rgba);

        // Gives a canvas image (DrawImage's index texture through a palette) an
        // RGBA image of any size, premultiplied, drawn instead in the enhanced look's canvas (filtered,
        // with mips: sharp at the window's size). Kept through palette changes (fades don't reach it).
        void ReplaceImage(int texture, int palette, int width, int height, std::vector<byte> rgba);

        // Bytes of the colour textures made and asked for, with their mips (GPU memory).
        long long ColourBytes() const;

    private:
        // ---- The Vita's renderer (RendererGl.cpp): OpenGL ES 2 (vitaGL; Mesa for the tests) ----

        static constexpr int BytesPerPixel = 4;
        static constexpr int PaletteSize = 256;
        static constexpr int CanvasQuads = 4096;
        static constexpr int QuadVertices = 6;
        static constexpr int StreamVertices = 1 << 17;

        struct DrawCommand
        {
            int Mesh = 0;
            int First = 0;
            int Count = 0;
            Render::Material Material;
            int Frame = 0;
            Matrix4x4 World;
            Render::Primitive Primitive = Render::Primitive::Triangles;
            DepthBand Band = DepthBand::Front;
        };

        struct CanvasCommand
        {
            int First = 0;
            int Count = 0;
            Render::Material Material;
        };

        // A texture: indices (one byte a pixel) or colours; Holes: some index is 0 (transparent).
        struct GlTexture
        {
            uint Id = 0;
            int Width = 0;
            int Height = 0;
            bool Colours = false;
            bool Holes = false;
            // A palette's own colours, before the gamma.
            std::vector<byte> Source;
        };

        struct GlMesh
        {
            uint Id = 0;
            int Count = 0;
            bool Dynamic = false;
        };

        // The programs: a flat colour; indices through a palette (Solid: without holes; Animated: a frame
        // of a stack); the sky's grid; the mirrors.
        enum class Program { Flat, Solid, Holes, Animated, Sky, Mirror, Copy, Count };

        struct GlProgram
        {
            uint Id = 0;
            int Transform = -1;
            int Colour = -1;
            int Frame = -1;
            int Panorama = -1;
            int Fill = -1;
            int Camera = -1;
        };

        struct Inset
        {
            Render::View View;
            RectangleF Area;
            InsetContent Content = InsetContent::Scene;
            InsetLayer Layer = InsetLayer::UnderCanvas;
            std::vector<DrawCommand> Commands;
        };

        struct Area
        {
            int X = 0;
            int Y = 0;
            int Width = 0;
            int Height = 0;
        };

        Platform::Window& _window;
        GpuBackend _requested = GpuBackend::Auto;
        GpuInfo _gpu;
        std::string _swapchainFormat = "R8G8B8A8_UNORM";
        std::string _depthFormatName = "D32_FLOAT";
        Render::VSync _vsync = Render::VSync::On;
        EffectQuality _quality = EffectQuality::Mobile;
        PointLights _lights;
        RenderStats _stats;
        uint _targetWidth = 0;
        uint _targetHeight = 0;
        uint _samples = 1;

        std::array<GlProgram, static_cast<size_t>(Program::Count)> _programs{};
        std::vector<GlTexture> _textures;
        std::vector<GlMesh> _meshes;
        std::vector<DrawCommand> _commands;
        std::vector<Vertex> _stream;
        std::vector<Vertex> _canvasVertices;
        std::vector<CanvasCommand> _canvasCommands;
        std::vector<Vertex> _grid;
        int _canvasMesh = 0;
        int _streamMesh = 0;
        int _gridMesh = 0;
        // The picture Backdrop::Keep draws on, frame after frame, without a clear: a texture of its own.
        uint _kept = 0;
        uint _keptTarget = 0;
        uint _keptDepth = 0;
        bool _keptFailed = false;
        bool _keptValid = false;
        float _paletteGamma = DefaultGamma;

        std::vector<std::unique_ptr<Inset>> _insetStore;
        std::vector<Inset*> _insets;
        std::stack<Inset*> _spareInsets;
        Inset* _open = nullptr;

        // What is set now, so that nothing is set twice.
        Program _program = Program::Count;
        int _boundMesh = -1;
        int _boundTexture = -1;
        int _boundPalette = -1;
        std::optional<DepthBand> _band;
        std::optional<Matrix4x4> _sent;
        int _state = -1;
        Area _area;

        std::vector<DrawCommand>& Queue() { return _open != nullptr ? _open->Commands : _commands; }
        void ClearInsets();
        void AddQuad(RectangleF target, Vector2 uv0, Vector2 uv1, const Render::Material& material);
        int AddTexture(int width, int height, std::span<const byte> pixels, bool colours);
        void SendTexture(GlTexture& texture, std::span<const byte> pixels, bool make);
        void SendPalettes();
        Vector4 Graded(Vector4 colour) const;
        void MakePrograms();
        void Use(Program program);
        void UseMesh(int mesh);
        void UseTextures(int indices, int palette);
        void UseState(const DrawCommand& command);
        void UseBand(DepthBand band);
        void UseArea(Area area);
        void SendTransform(const Matrix4x4& transform);
        void Forget();
        void DrawVertices(int first, int count, Render::Primitive primitive);
        void DrawSky(const View& view, const Render::Panorama& panorama);
        void DrawPass(const std::vector<DrawCommand>& source, Render::Pass order, const View& view);
        void DrawOne(const DrawCommand& command, const View& view);
        void DrawInset(const Inset& inset);
        void DrawInsets(InsetLayer layer);
        bool OpenKept();
        void DrawKept();
        void Save(const std::string& path);
    };
}
