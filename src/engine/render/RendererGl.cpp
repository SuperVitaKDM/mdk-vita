#if defined(MDK_GL)

// The original look with OpenGL ES 2: what Renderer.cpp does with SDL_GPU, for the PS Vita.
//   game ─► Draw, DrawImage… (queued) ─► Present: sky, passes, insets, canvas ─► the screen
// The enhanced look, stereo and HD textures are left out.

#include "engine/render/Renderer.h"

#include "core/Console.h"
#include "engine/platform/Window.h"
#include "engine/render/Bmp.h"
#include "engine/render/DepthPull.h"
#include "engine/render/GlDevice.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>

namespace Mdk::Engine::Render
{
    namespace
    {
        constexpr float Tau = 6.28318530718f;

        // The most vertices of one draw call (vitaGL's MAX_IDX_NUMBER): a multiple of 2, 3 and 6.
        constexpr int MostVertices = 0xC000;

        // The sky's grid.
        constexpr int GridAcross = 24;
        constexpr int GridDown = 14;

        enum Attribute : GLuint { Position = 0, Uv = 1, Colour = 2 };

        // GL's clip space goes from -w to w in depth, the game's matrices from 0 to w.
        Matrix4x4 ToGl(const Matrix4x4& m)
        {
            auto r = m;
            r.M13 = 2.0f * m.M13 - m.M14;
            r.M23 = 2.0f * m.M23 - m.M24;
            r.M33 = 2.0f * m.M33 - m.M34;
            r.M43 = 2.0f * m.M43 - m.M44;
            return r;
        }

#if defined(__vita__)
        const char* const VertexSource = R"(
void main(float3 aPosition, float2 aUv, float4 aColour, uniform float4x4 uTransform,
    float2 out vUv : TEXCOORD0, float4 out vColour : COLOR0, float4 out gl_Position : POSITION)
{
    gl_Position = mul(float4(aPosition, 1.0f), uTransform);
    vUv = aUv;
    vColour = aColour;
}
)";
        const char* const MirrorVertexSource = R"(
void main(float3 aPosition, float2 aUv, float4 aColour, uniform float4x4 uTransform,
    float3 out vWorld : TEXCOORD0, float4 out gl_Position : POSITION)
{
    gl_Position = mul(float4(aPosition, 1.0f), uTransform);
    vWorld = aPosition;
}
)";
        const char* const FlatSource = R"(
float4 main(float2 vUv : TEXCOORD0, float4 vColour : COLOR0, uniform float4 uColour) : COLOR
{
    return uColour * vColour;
}
)";
        const char* const SolidSource = R"(
float4 main(float2 vUv : TEXCOORD0, float4 vColour : COLOR0, uniform float4 uColour,
    uniform sampler2D uIndices : TEXUNIT0, uniform sampler2D uPalette : TEXUNIT1) : COLOR
{
    float i = tex2D(uIndices, vUv).r;
    return float4(tex2D(uPalette, float2(i * 0.99609375f + 0.001953125f, 0.5f)).rgb, 1.0f) * uColour * vColour;
}
)";
        const char* const HolesSource = R"(
float4 main(float2 vUv : TEXCOORD0, float4 vColour : COLOR0, uniform float4 uColour,
    uniform sampler2D uIndices : TEXUNIT0, uniform sampler2D uPalette : TEXUNIT1) : COLOR
{
    float i = tex2D(uIndices, vUv).r;
    if (i < 0.002f) discard;
    return float4(tex2D(uPalette, float2(i * 0.99609375f + 0.001953125f, 0.5f)).rgb, 1.0f) * uColour * vColour;
}
)";
        const char* const AnimatedSource = R"(
float4 main(float2 vUv : TEXCOORD0, float4 vColour : COLOR0, uniform float4 uColour, uniform float2 uFrame,
    uniform sampler2D uIndices : TEXUNIT0, uniform sampler2D uPalette : TEXUNIT1) : COLOR
{
    float i = tex2D(uIndices, float2(vUv.x, (frac(vUv.y) + uFrame.x) * uFrame.y)).r;
    if (i < 0.002f) discard;
    return float4(tex2D(uPalette, float2(i * 0.99609375f + 0.001953125f, 0.5f)).rgb, 1.0f) * uColour * vColour;
}
)";
        // vUv: turns of the panorama and rows of its height. uPanorama: x the texture's share a turn
        // takes. uFill: the palette places of the top and the bottom colours.
        const char* const SkySource = R"(
float4 main(float2 vUv : TEXCOORD0, float4 vColour : COLOR0, uniform float4 uPanorama, uniform float4 uFill,
    uniform sampler2D uIndices : TEXUNIT0, uniform sampler2D uPalette : TEXUNIT1) : COLOR
{
    float i = tex2D(uIndices, float2(frac(vUv.x) * uPanorama.x, vUv.y)).r * 0.99609375f + 0.001953125f;
    i = vUv.y < 0.0f ? uFill.x : (vUv.y >= 1.0f ? uFill.y : i);
    return float4(tex2D(uPalette, float2(i, 0.5f)).rgb, 1.0f);
}
)";
        // uPanorama: x the texture's share a turn takes, y turns' offset, z the rows a radian takes over
        // the height, w the horizon and the shift over the height.
        const char* const MirrorSource = R"(
float4 main(float3 vWorld : TEXCOORD0, uniform float4 uPanorama, uniform float4 uCamera,
    uniform sampler2D uIndices : TEXUNIT0, uniform sampler2D uPalette : TEXUNIT1) : COLOR
{
    float3 d = normalize(vWorld - uCamera.xyz);
    float u = frac(atan2(d.x, d.y) * 0.15915494f + uPanorama.y) * uPanorama.x;
    float v = frac(uPanorama.w - asin(clamp(d.z, -1.0f, 1.0f)) * uPanorama.z);
    float i = tex2D(uIndices, float2(u, v)).r;
    return float4(tex2D(uPalette, float2(i * 0.99609375f + 0.001953125f, 0.5f)).rgb, 1.0f);
}
)";
        const char* const CopySource = R"(
float4 main(float2 vUv : TEXCOORD0, float4 vColour : COLOR0, uniform sampler2D uIndices : TEXUNIT0) : COLOR
{
    return float4(tex2D(uIndices, vUv).rgb, 1.0f);
}
)";
#else
        const char* const VertexSource = R"(
attribute vec3 aPosition; attribute vec2 aUv; attribute vec4 aColour; uniform mat4 uTransform;
varying highp vec2 vUv; varying vec4 vColour;
void main() { gl_Position = uTransform * vec4(aPosition, 1.0); vUv = aUv; vColour = aColour; }
)";
        const char* const MirrorVertexSource = R"(
attribute vec3 aPosition; attribute vec2 aUv; attribute vec4 aColour; uniform mat4 uTransform;
varying highp vec3 vWorld;
void main() { gl_Position = uTransform * vec4(aPosition, 1.0); vWorld = aPosition; }
)";
        const char* const FlatSource = R"(precision highp float;
varying highp vec2 vUv; varying vec4 vColour; uniform vec4 uColour;
void main() { gl_FragColor = uColour * vColour; }
)";
        const char* const SolidSource = R"(precision highp float;
varying highp vec2 vUv; varying vec4 vColour; uniform vec4 uColour; uniform sampler2D uIndices; uniform sampler2D uPalette;
void main() { float i = texture2D(uIndices, vUv).r;
gl_FragColor = vec4(texture2D(uPalette, vec2(i * 0.99609375 + 0.001953125, 0.5)).rgb, 1.0) * uColour * vColour; }
)";
        const char* const HolesSource = R"(precision highp float;
varying highp vec2 vUv; varying vec4 vColour; uniform vec4 uColour; uniform sampler2D uIndices; uniform sampler2D uPalette;
void main() { float i = texture2D(uIndices, vUv).r; if (i < 0.002) discard;
gl_FragColor = vec4(texture2D(uPalette, vec2(i * 0.99609375 + 0.001953125, 0.5)).rgb, 1.0) * uColour * vColour; }
)";
        const char* const AnimatedSource = R"(precision highp float;
varying highp vec2 vUv; varying vec4 vColour; uniform vec4 uColour; uniform vec2 uFrame; uniform sampler2D uIndices; uniform sampler2D uPalette;
void main() { float i = texture2D(uIndices, vec2(vUv.x, (fract(vUv.y) + uFrame.x) * uFrame.y)).r; if (i < 0.002) discard;
gl_FragColor = vec4(texture2D(uPalette, vec2(i * 0.99609375 + 0.001953125, 0.5)).rgb, 1.0) * uColour * vColour; }
)";
        const char* const SkySource = R"(precision highp float;
varying highp vec2 vUv; varying vec4 vColour; uniform vec4 uPanorama; uniform vec4 uFill; uniform sampler2D uIndices; uniform sampler2D uPalette;
void main() { float i = texture2D(uIndices, vec2(fract(vUv.x) * uPanorama.x, vUv.y)).r * 0.99609375 + 0.001953125;
i = vUv.y < 0.0 ? uFill.x : (vUv.y >= 1.0 ? uFill.y : i);
gl_FragColor = vec4(texture2D(uPalette, vec2(i, 0.5)).rgb, 1.0); }
)";
        const char* const MirrorSource = R"(precision highp float;
varying highp vec3 vWorld; uniform vec4 uPanorama; uniform vec4 uCamera; uniform sampler2D uIndices; uniform sampler2D uPalette;
void main() { vec3 d = normalize(vWorld - uCamera.xyz);
float u = fract(atan(d.x, d.y) * 0.15915494 + uPanorama.y) * uPanorama.x;
float v = fract(uPanorama.w - asin(clamp(d.z, -1.0, 1.0)) * uPanorama.z);
float i = texture2D(uIndices, vec2(u, v)).r;
gl_FragColor = vec4(texture2D(uPalette, vec2(i * 0.99609375 + 0.001953125, 0.5)).rgb, 1.0); }
)";
        const char* const CopySource = R"(precision highp float;
varying highp vec2 vUv; varying vec4 vColour; uniform sampler2D uIndices;
void main() { gl_FragColor = vec4(texture2D(uIndices, vUv).rgb, 1.0); }
)";
#endif
    }

    // ---- Views (Renderer.cpp) ----

    Matrix4x4 ViewCamera::SkyDirections() const
    {
        const auto forward = Vector3::Normalize(Forward);
        const auto right = Vector3::Normalize(Vector3::Cross(forward, Up));
        const auto up = Vector3::Cross(right, forward);
        const auto across = right / Projection.M11;
        const auto upwards = up / Projection.M22;
        const auto centre = forward + right * (Projection.M31 / Projection.M11) + up * (Projection.M32 / Projection.M22);
        return Matrix4x4(
            across.X, across.Y, across.Z, 0.0f,
            upwards.X, upwards.Y, upwards.Z, 0.0f,
            centre.X, centre.Y, centre.Z, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
    }

    View View::Eye(float, float, float) const { return *this; }

    // No stereo on the Vita: only "off" is a mode.
    bool StereoModes::TryParse(const std::string& name, Stereo& stereo)
    {
        stereo = Stereo::Off;
        return Str::ToLower(Str::Trim(name)) == "off";
    }

    // ---- The renderer ----

    Renderer::Renderer(Platform::Window& window, GpuBackend backend) : _window(window), _requested(backend)
    {
        const auto size = window.Size();
        GlDevice::Open(window.Handle(), size.Width, size.Height);
        _gpu = GpuInfo{GpuBackend::Auto, GlDevice::Name(), ""};
        _targetWidth = static_cast<uint>(size.Width);
        _targetHeight = static_cast<uint>(size.Height);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        MakePrograms();

        // The stream's room is kept whole: spans Stream gave out stay valid through the frame.
        _stream.reserve(StreamVertices);
        _canvasMesh = CreateDynamicMesh(CanvasQuads * QuadVertices);
        _streamMesh = CreateDynamicMesh(StreamVertices);
        _gridMesh = CreateDynamicMesh(GridAcross * GridDown * QuadVertices);

        const std::array<byte, BytesPerPixel> blank{};
        CreateRgbaTexture(1, 1, blank);
    }

    Renderer::~Renderer() = default;

    void Renderer::MakePrograms()
    {
        const std::array<std::pair<const char*, const char*>, static_cast<size_t>(Program::Count)> sources{{
            {VertexSource, FlatSource}, {VertexSource, SolidSource}, {VertexSource, HolesSource}, {VertexSource, AnimatedSource},
            {VertexSource, SkySource}, {MirrorVertexSource, MirrorSource}, {VertexSource, CopySource}}};
        for (size_t i = 0; i < sources.size(); i++)
        {
            auto& program = _programs[i];
            program.Id = glCreateProgram();
            const auto vertex = GlDevice::Compile(GL_VERTEX_SHADER, sources[i].first, std::format("vertex {}", i));
            const auto fragment = GlDevice::Compile(GL_FRAGMENT_SHADER, sources[i].second, std::format("fragment {}", i));
            glAttachShader(program.Id, vertex);
            glAttachShader(program.Id, fragment);
            glBindAttribLocation(program.Id, Position, "aPosition");
            glBindAttribLocation(program.Id, Uv, "aUv");
            glBindAttribLocation(program.Id, Colour, "aColour");
            glLinkProgram(program.Id);
            GLint ok = 0;
            glGetProgramiv(program.Id, GL_LINK_STATUS, &ok);
            if (ok == 0)
            {
                throw InvalidOperationException(std::format("Program {} not linked", i));
            }

            program.Transform = glGetUniformLocation(program.Id, "uTransform");
            program.Colour = glGetUniformLocation(program.Id, "uColour");
            program.Frame = glGetUniformLocation(program.Id, "uFrame");
            program.Panorama = glGetUniformLocation(program.Id, "uPanorama");
            program.Fill = glGetUniformLocation(program.Id, "uFill");
            program.Camera = glGetUniformLocation(program.Id, "uCamera");
            // vitaGL takes the units from here too, whatever the Cg says.
            glUseProgram(program.Id);
            glUniform1i(glGetUniformLocation(program.Id, "uIndices"), 0);
            glUniform1i(glGetUniformLocation(program.Id, "uPalette"), 1);
        }
    }

    // ---- Sizes ----

    Vector2 Renderer::CanvasPoint(float x, float y) const
    {
        const auto size = _window.Size();
        return size.Height <= 0 ? Vector2::Zero() : Vector2(x, y) * (CanvasHeight / static_cast<float>(size.Height));
    }

    RectangleF Renderer::CanvasSafeArea() const { return RectangleF{0.0f, 0.0f, CanvasWidth(), CanvasHeight}; }

    float Renderer::AspectRatio() const
    {
        return _targetHeight == 0 ? 16.0f / 9.0f : static_cast<float>(_targetWidth) / static_cast<float>(_targetHeight);
    }

    int Renderer::AutoPercent(uint, uint) { return FullScale; }

    void Renderer::SetVSync(Render::VSync value) { _vsync = value; }

    void Renderer::SetQuality(EffectQuality value) { _quality = value; }

    std::vector<GpuBackend> Renderer::Backends() { return {GpuBackend::Auto}; }

    // The enhanced look's textures: none here.
    void Renderer::Prepare(const Material&) {}
    void Renderer::Replace(const Material&, int, int, std::vector<byte>) {}
    void Renderer::ReplaceImage(int, int, int, int, std::vector<byte>) {}
    long long Renderer::ColourBytes() const { return 0; }

    // ---- Textures and meshes ----

    Vector4 Renderer::Graded(Vector4 colour) const
    {
        if (_paletteGamma == DefaultGamma)
        {
            return colour;
        }

        const auto power = 1.0f / _paletteGamma;
        return Vector4(std::pow(std::max(colour.X, 0.0f), power), std::pow(std::max(colour.Y, 0.0f), power), std::pow(std::max(colour.Z, 0.0f), power), colour.W);
    }

    void Renderer::SendTexture(GlTexture& texture, std::span<const byte> pixels, bool make)
    {
        std::vector<byte> graded;
        if (texture.Colours)
        {
            texture.Source.assign(pixels.begin(), pixels.end());
            if (_paletteGamma != DefaultGamma)
            {
                graded = texture.Source;
                for (size_t i = 0; i < graded.size(); i++)
                {
                    if (i % BytesPerPixel != 3)
                    {
                        graded[i] = static_cast<byte>(std::lround(255.0f * std::pow(static_cast<float>(graded[i]) / 255.0f, 1.0f / _paletteGamma)));
                    }
                }

                pixels = graded;
            }
        }
        else
        {
            texture.Holes = std::memchr(pixels.data(), 0, pixels.size()) != nullptr;
        }

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture.Id);
        _boundTexture = -1;
        const GLenum format = texture.Colours ? GL_RGBA : GL_LUMINANCE;
        if (make)
        {
            glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), texture.Width, texture.Height, 0, format, GL_UNSIGNED_BYTE, pixels.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, texture.Colours ? GL_CLAMP_TO_EDGE : GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, texture.Colours ? GL_CLAMP_TO_EDGE : GL_REPEAT);
            return;
        }

        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, texture.Width, texture.Height, format, GL_UNSIGNED_BYTE, pixels.data());
    }

    int Renderer::AddTexture(int width, int height, std::span<const byte> pixels, bool colours)
    {
        GlTexture texture;
        glGenTextures(1, &texture.Id);
        texture.Width = width;
        texture.Height = height;
        texture.Colours = colours;
        const auto size = static_cast<size_t>(width) * static_cast<size_t>(height) * (colours ? BytesPerPixel : 1);
        std::vector<byte> padded;
        if (pixels.size() < size)
        {
            padded.assign(pixels.begin(), pixels.end());
            padded.resize(size);
            pixels = padded;
        }

        SendTexture(texture, pixels.first(size), true);
        _textures.push_back(std::move(texture));
        return static_cast<int>(_textures.size()) - 1;
    }

    int Renderer::CreateIndexTexture(int width, int height, std::span<const byte> indices) { return AddTexture(width, height, indices, false); }

    int Renderer::CreatePalette(std::span<const byte> rgba) { return AddTexture(PaletteSize, 1, rgba, true); }

    int Renderer::CreateRgbaTexture(int width, int height, std::span<const byte> rgba) { return AddTexture(width, height, rgba, true); }

    void Renderer::UpdateTexture(int texture, int, int, std::span<const byte> pixels) { SendTexture(_textures[texture], pixels, false); }

    void Renderer::SendPalettes()
    {
        if (_paletteGamma == Gamma)
        {
            return;
        }

        _paletteGamma = Gamma;
        for (auto& texture : _textures)
        {
            if (texture.Colours)
            {
                const auto source = texture.Source;
                SendTexture(texture, source, false);
            }
        }
    }

    int Renderer::CreateMesh(std::span<const Vertex> vertices)
    {
        GlMesh mesh;
        glGenBuffers(1, &mesh.Id);
        mesh.Count = static_cast<int>(vertices.size());
        glBindBuffer(GL_ARRAY_BUFFER, mesh.Id);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size_bytes()), vertices.data(), GL_STATIC_DRAW);
        _boundMesh = -1;
        _meshes.push_back(mesh);
        return static_cast<int>(_meshes.size()) - 1;
    }

    int Renderer::CreateDynamicMesh(int)
    {
        GlMesh mesh;
        glGenBuffers(1, &mesh.Id);
        mesh.Dynamic = true;
        _meshes.push_back(mesh);
        return static_cast<int>(_meshes.size()) - 1;
    }

    void Renderer::UpdateMesh(int mesh, std::span<const Vertex> vertices)
    {
        auto& target = _meshes[mesh];
        target.Count = static_cast<int>(vertices.size());
        if (vertices.empty())
        {
            return;
        }

        glBindBuffer(GL_ARRAY_BUFFER, target.Id);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size_bytes()), vertices.data(), GL_DYNAMIC_DRAW);
        _boundMesh = -1;
    }

    std::span<Vertex> Renderer::Stream(int count, int& mesh, int& first)
    {
        mesh = _streamMesh;
        first = static_cast<int>(_stream.size());
        if (first + count > StreamVertices)
        {
            return {};
        }

        _stream.resize(first + count);
        return std::span<Vertex>(_stream).subspan(first, count);
    }

    void Renderer::Release(Scope scope)
    {
        glFinish();
        for (int i = static_cast<int>(_textures.size()) - 1; i >= scope.Textures; i--)
        {
            glDeleteTextures(1, &_textures[i].Id);
            _textures.pop_back();
        }

        for (int i = static_cast<int>(_meshes.size()) - 1; i >= scope.Buffers; i--)
        {
            glDeleteBuffers(1, &_meshes[i].Id);
            _meshes.pop_back();
        }

        Forget();
        Panorama.reset();
        Backdrop = Render::Backdrop::Sky;
        Lighting.reset();
        _lights.Clear();
    }

    // ---- The canvas ----

    void Renderer::DrawImage(int texture, int palette, Vector2 textureSize, RectangleF source, RectangleF target, Vector4 tint)
    {
        const auto uv0 = Vector2(source.Left(), source.Top()) / textureSize;
        const auto uv1 = Vector2(source.Right(), source.Bottom()) / textureSize;
        AddQuad(target, uv0, uv1, Material(texture, palette, tint, 1, Render::Pass::Overlay));
    }

    void Renderer::FillRect(RectangleF target, Vector4 colour) { AddQuad(target, Vector2::Zero(), Vector2::Zero(), Material::Flat(colour, Render::Pass::Overlay)); }

    void Renderer::AddRect(RectangleF target, Vector4 colour)
    {
        auto material = Material::Flat(colour, Render::Pass::Overlay);
        material.Blend = Render::Blend::Add;
        AddQuad(target, Vector2::Zero(), Vector2::Zero(), material);
    }

    void Renderer::FrameRect(RectangleF target, float width, Vector4 colour)
    {
        FillRect(RectangleF{target.Left(), target.Top(), target.Width, width}, colour);
        FillRect(RectangleF{target.Left(), target.Bottom() - width, target.Width, width}, colour);
        FillRect(RectangleF{target.Left(), target.Top() + width, width, target.Height - 2 * width}, colour);
        FillRect(RectangleF{target.Right() - width, target.Top() + width, width, target.Height - 2 * width}, colour);
    }

    void Renderer::AddQuad(RectangleF target, Vector2 uv0, Vector2 uv1, const Render::Material& material)
    {
        if (static_cast<int>(_canvasVertices.size()) >= CanvasQuads * QuadVertices)
        {
            return;
        }

        const auto first = static_cast<int>(_canvasVertices.size());
        const auto corner = [](float x, float y, float u, float v) { return Vertex(Vector3(x, y, 0.0f), Vector2(u, v)); };
        _canvasVertices.push_back(corner(target.Left(), target.Top(), uv0.X, uv0.Y));
        _canvasVertices.push_back(corner(target.Right(), target.Top(), uv1.X, uv0.Y));
        _canvasVertices.push_back(corner(target.Right(), target.Bottom(), uv1.X, uv1.Y));
        _canvasVertices.push_back(corner(target.Left(), target.Top(), uv0.X, uv0.Y));
        _canvasVertices.push_back(corner(target.Right(), target.Bottom(), uv1.X, uv1.Y));
        _canvasVertices.push_back(corner(target.Left(), target.Bottom(), uv0.X, uv1.Y));

        // Neighbouring quads of one material draw together.
        if (!_canvasCommands.empty() && _canvasCommands.back().Material == material)
        {
            _canvasCommands.back().Count += QuadVertices;
            return;
        }

        _canvasCommands.push_back({first, QuadVertices, material});
    }

    // ---- Queueing ----

    void Renderer::Draw(int mesh, int firstVertex, int vertexCount, const Material& material, int frame)
    {
        Queue().push_back(DrawCommand{mesh, firstVertex, vertexCount, material, frame, Matrix4x4::Identity(), Render::Primitive::Triangles, Band});
    }

    void Renderer::Draw(int mesh, int firstVertex, int vertexCount, const Material& material, int frame, const Matrix4x4& world)
    {
        Queue().push_back(DrawCommand{mesh, firstVertex, vertexCount, material, frame, world, Render::Primitive::Triangles, Band});
    }

    void Renderer::DrawLines(int mesh, int firstVertex, int vertexCount, const Material& material)
    {
        Queue().push_back(DrawCommand{mesh, firstVertex, vertexCount, material, 0, Matrix4x4::Identity(), Render::Primitive::Lines, Band});
    }

    void Renderer::BeginInset(const View& view, RectangleF area, InsetContent content, InsetLayer layer)
    {
        if (!_spareInsets.empty())
        {
            _open = _spareInsets.top();
            _spareInsets.pop();
        }
        else
        {
            _open = _insetStore.emplace_back(std::make_unique<Inset>()).get();
        }

        _open->View = view;
        _open->Area = area;
        _open->Content = content;
        _open->Layer = layer;
        _open->Commands.clear();
        _insets.push_back(_open);
    }

    void Renderer::ClearInsets()
    {
        for (auto* inset : _insets)
        {
            _spareInsets.push(inset);
        }

        _insets.clear();
        _open = nullptr;
    }

    // ---- State ----

    void Renderer::Forget()
    {
        _program = Program::Count;
        _boundMesh = -1;
        _boundTexture = -1;
        _boundPalette = -1;
        _band.reset();
        _sent.reset();
        _state = -1;
    }

    void Renderer::Use(Program program)
    {
        if (program == _program)
        {
            return;
        }

        _program = program;
        _sent.reset();
        glUseProgram(_programs[static_cast<size_t>(program)].Id);
    }

    void Renderer::UseMesh(int mesh)
    {
        if (mesh == _boundMesh)
        {
            return;
        }

        _boundMesh = mesh;
        glBindBuffer(GL_ARRAY_BUFFER, _meshes[mesh].Id);
        const auto at = [](size_t offset) { return reinterpret_cast<const void*>(offset); };
        glEnableVertexAttribArray(Position);
        glEnableVertexAttribArray(Uv);
        glEnableVertexAttribArray(Colour);
        glVertexAttribPointer(Position, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), at(0));
        glVertexAttribPointer(Uv, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), at(sizeof(Vector3)));
        glVertexAttribPointer(Colour, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), at(sizeof(Vector3) + sizeof(Vector2)));
    }

    void Renderer::UseTextures(int indices, int palette)
    {
        if (palette != _boundPalette)
        {
            _boundPalette = palette;
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, _textures[palette].Id);
        }

        if (indices != _boundTexture)
        {
            _boundTexture = indices;
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, _textures[indices].Id);
        }
    }

    void Renderer::UseState(const DrawCommand& command)
    {
        const auto pass = command.Material.Pass;
        const auto add = command.Material.Blend == Render::Blend::Add;
        const auto state = static_cast<int>(pass) * 2 + (add ? 1 : 0);
        if (state == _state)
        {
            return;
        }

        _state = state;
        const auto blended = pass == Render::Pass::Blended || pass == Render::Pass::Overlay;
        const auto set = [](GLenum what, bool on) { on ? glEnable(what) : glDisable(what); };
        set(GL_BLEND, blended);
        if (blended)
        {
            glBlendFunc(GL_SRC_ALPHA, add ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        }

        set(GL_CULL_FACE, pass == Render::Pass::Solid);
        glCullFace(GL_BACK);
        // MDK's front faces wind clockwise on screen.
        glFrontFace(GL_CW);
        set(GL_DEPTH_TEST, pass != Render::Pass::Overlay && pass != Render::Pass::OnTop);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(!blended && pass != Render::Pass::OnTop ? GL_TRUE : GL_FALSE);
    }

    void Renderer::UseBand(DepthBand band)
    {
        if (_band == band)
        {
            return;
        }

        _band = band;
        const auto range = DepthBands::Of(band);
        glDepthRangef(range.Min, range.Max);
    }

    // An area of the screen, its corner at the top left.
    void Renderer::UseArea(Area area)
    {
        _area = area;
        glViewport(area.X, static_cast<int>(_targetHeight) - area.Y - area.Height, area.Width, area.Height);
    }

    void Renderer::SendTransform(const Matrix4x4& transform)
    {
        if (_sent == transform)
        {
            return;
        }

        _sent = transform;
        const auto gl = ToGl(transform);
        glUniformMatrix4fv(_programs[static_cast<size_t>(_program)].Transform, 1, GL_FALSE, &gl.M11);
    }

    void Renderer::DrawVertices(int first, int count, Render::Primitive primitive)
    {
        const auto triangles = primitive == Render::Primitive::Triangles;
        while (count > 0)
        {
            const auto now = std::min(count, MostVertices);
            glDrawArrays(triangles ? GL_TRIANGLES : GL_LINES, first, now);
            _stats.DrawCalls++;
            _stats.Triangles += triangles ? now / 3 : 0;
            first += now;
            count -= now;
        }
    }

    // ---- Drawing ----

    // The panorama behind everything. A grid over the view: each corner's place in the panorama is
    // worked out here, not in every pixel.
    void Renderer::DrawSky(const View& view, const Render::Panorama& panorama)
    {
        if (panorama.WrapWidth <= 0.0f || panorama.Height <= 0.0f)
        {
            return;
        }

        const auto directions = view.Camera.has_value() ? view.Camera->SkyDirections() : view.ClipToDirection;
        const auto perRadian = panorama.WrapWidth / Tau;
        struct Place
        {
            float Turn;
            float Row;
        };

        const auto placeAt = [&](float x, float y)
        {
            // As the original's blit (MDK3DFX.EXE 0x471e80): no zoom, no perspective.
            if (view.Flat.has_value())
            {
                const auto across = x * view.Flat->Size.X / 2.0f;
                const auto down = (1.0f - y) / 2.0f * view.Flat->Size.Y - view.Flat->CentreRow;
                return Place{(view.Flat->Azimuth / 360.0f * panorama.WrapWidth + panorama.Offset + across) / panorama.WrapWidth,
                    (panorama.HorizonRow + down) / panorama.Height + view.Flat->Down};
            }

            const auto dx = x * directions.M11 + y * directions.M21 + directions.M31 + directions.M41;
            const auto dy = x * directions.M12 + y * directions.M22 + directions.M32 + directions.M42;
            const auto dz = x * directions.M13 + y * directions.M23 + directions.M33 + directions.M43;
            const auto w = x * directions.M14 + y * directions.M24 + directions.M34 + directions.M44;
            const auto s = w < 0.0f ? -1.0f : 1.0f;
            return Place{(std::atan2(dx * s, dy * s) * perRadian + panorama.Offset) / panorama.WrapWidth,
                (panorama.HorizonRow - std::atan2(dz * s, std::hypot(dx, dy)) * perRadian) / panorama.Height};
        };

        std::array<Place, (GridAcross + 1) * (GridDown + 1)> places;
        const auto column = [](int i) { return -1.0f + 2.0f * static_cast<float>(i) / GridAcross; };
        const auto row = [](int i) { return -1.0f + 2.0f * static_cast<float>(i) / GridDown; };
        for (int j = 0; j <= GridDown; j++)
        {
            for (int i = 0; i <= GridAcross; i++)
            {
                places[static_cast<size_t>(j * (GridAcross + 1) + i)] = placeAt(column(i), row(j));
            }
        }

        _grid.clear();
        for (int j = 0; j < GridDown; j++)
        {
            for (int i = 0; i < GridAcross; i++)
            {
                const auto start = places[static_cast<size_t>(j * (GridAcross + 1) + i)].Turn;
                const auto corner = [&](int a, int b)
                {
                    const auto place = places[static_cast<size_t>((j + b) * (GridAcross + 1) + i + a)];
                    // The same way round as the cell's first corner.
                    const auto turn = place.Turn - std::round(place.Turn - start);
                    return Vertex(Vector3(column(i + a), row(j + b), 0.0f), Vector2(turn, place.Row));
                };

                for (const auto& [a, b] : {std::pair{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}})
                {
                    _grid.push_back(corner(a, b));
                }
            }
        }

        UpdateMesh(_gridMesh, _grid);
        DrawCommand background;
        background.Material.Pass = Render::Pass::OnTop;
        UseState(background);
        Use(Program::Sky);
        UseMesh(_gridMesh);
        UseTextures(panorama.Sky, panorama.Palette);
        SendTransform(Matrix4x4::Identity());
        const auto& program = _programs[static_cast<size_t>(Program::Sky)];
        const auto place = [](int index) { return (static_cast<float>(index) + 0.5f) / static_cast<float>(PaletteSize); };
        glUniform4f(program.Panorama, panorama.WrapWidth / static_cast<float>(_textures[panorama.Sky].Width), 0.0f, 0.0f, 0.0f);
        glUniform4f(program.Fill, place(panorama.TopColour), place(panorama.BottomColour), 0.0f, 0.0f);
        DrawVertices(0, static_cast<int>(_grid.size()), Render::Primitive::Triangles);
    }

    void Renderer::DrawPass(const std::vector<DrawCommand>& source, Render::Pass order, const View& view)
    {
        for (const auto& command : source)
        {
            if (command.Material.Pass == order && command.Count > 0)
            {
                UseBand(command.Band);
                DrawOne(command, view);
            }
        }
    }

    void Renderer::DrawOne(const DrawCommand& command, const View& view)
    {
        const auto& material = command.Material;
        const auto mirror = material.Pass == Render::Pass::Mirror;
        if (mirror && !Panorama.has_value())
        {
            return;
        }

        const auto textured = material.Texture != Material::None;
        const auto program = mirror ? Program::Mirror
            : !textured ? Program::Flat
            : material.FrameCount > 1 ? Program::Animated
            : _textures[material.Texture].Holes ? Program::Holes
            : Program::Solid;
        UseState(command);
        Use(program);
        UseMesh(command.Mesh);

        // The canvas is already in clip space; the rest goes through the camera.
        // Layers and lines are drawn nearer than the surfaces they lie on.
        if (material.Pass == Render::Pass::Overlay)
        {
            SendTransform(command.World);
        }
        else if (material.DepthLayer == 0 && command.Primitive == Render::Primitive::Triangles)
        {
            SendTransform(command.World.IsIdentity() ? view.ViewProjection : command.World * view.ViewProjection);
        }
        else
        {
            SendTransform(command.World * DepthPull::Of(view.Position, command.Primitive, material.DepthLayer) * view.ViewProjection);
        }

        const auto& uniforms = _programs[static_cast<size_t>(program)];
        if (mirror)
        {
            const auto& panorama = *Panorama;
            UseTextures(panorama.MirrorSky, panorama.Palette);
            glUniform4f(uniforms.Panorama, panorama.WrapWidth / static_cast<float>(_textures[panorama.MirrorSky].Width),
                panorama.Offset / panorama.WrapWidth, panorama.WrapWidth / Tau / panorama.Height, (panorama.HorizonRow + material.RowShift) / panorama.Height);
            glUniform4f(uniforms.Camera, view.Position.X, view.Position.Y, view.Position.Z, 1.0f);
        }
        else
        {
            const auto colour = Graded(material.Colour);
            glUniform4f(uniforms.Colour, colour.X, colour.Y, colour.Z, colour.W);
            if (textured)
            {
                UseTextures(material.Texture, material.Palette);
            }

            if (program == Program::Animated)
            {
                glUniform2f(uniforms.Frame, static_cast<float>(command.Frame), 1.0f / static_cast<float>(material.FrameCount));
            }
        }

        DrawVertices(command.First, command.Count, command.Primitive);
    }

    void Renderer::DrawInset(const Inset& inset)
    {
        const auto scale = static_cast<float>(_targetHeight) / CanvasHeight;
        const Area area{ToInt(inset.Area.X * scale), ToInt(inset.Area.Y * scale), ToInt(std::ceil(inset.Area.Width * scale)), ToInt(std::ceil(inset.Area.Height * scale))};
        glEnable(GL_SCISSOR_TEST);
        glScissor(area.X, static_cast<int>(_targetHeight) - area.Y - area.Height, area.Width, area.Height);
        glDepthMask(GL_TRUE);
        glDepthRangef(0.0f, 1.0f);
        _state = -1;
        _band.reset();
        glClear(GL_DEPTH_BUFFER_BIT);
        const auto whole = _area;
        UseArea(area);
        const auto scene = inset.Content == InsetContent::Scene;
        if (scene && Panorama.has_value())
        {
            DrawSky(inset.View, *Panorama);
        }

        for (const auto order : {Render::Pass::Solid, Render::Pass::DoubleSided, Render::Pass::Mirror, Render::Pass::Blended, Render::Pass::OnTop})
        {
            DrawPass(scene ? _commands : inset.Commands, order, inset.View);
        }

        glDisable(GL_SCISSOR_TEST);
        UseArea(whole);
    }

    void Renderer::DrawInsets(InsetLayer layer)
    {
        for (const auto* inset : _insets)
        {
            if (inset->Layer == layer)
            {
                DrawInset(*inset);
            }
        }
    }

    // Draws into the kept picture from here on; false when this GL can't.
    bool Renderer::OpenKept()
    {
        if (_keptFailed)
        {
            return false;
        }

        if (_kept == 0)
        {
            const auto width = static_cast<GLsizei>(_targetWidth);
            const auto height = static_cast<GLsizei>(_targetHeight);
            glActiveTexture(GL_TEXTURE0);
            glGenTextures(1, &_kept);
            glBindTexture(GL_TEXTURE_2D, _kept);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            _boundTexture = -1;
            glGenRenderbuffers(1, &_keptDepth);
            glBindRenderbuffer(GL_RENDERBUFFER, _keptDepth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);
            glGenFramebuffers(1, &_keptTarget);
            glBindFramebuffer(GL_FRAMEBUFFER, _keptTarget);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _kept, 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _keptDepth);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                Console::WriteLine("Renderer: no kept picture, the background is cleared instead");
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                _keptFailed = true;
                return false;
            }
        }

        glBindFramebuffer(GL_FRAMEBUFFER, _keptTarget);
        return true;
    }

    void Renderer::DrawKept()
    {
        _grid.clear();
        for (const auto& [a, b] : {std::pair{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}})
        {
            const auto x = static_cast<float>(a);
            const auto y = static_cast<float>(b);
            _grid.push_back(Vertex(Vector3(x * 2.0f - 1.0f, y * 2.0f - 1.0f, 0.0f), Vector2(x, y)));
        }

        UpdateMesh(_gridMesh, _grid);
        DrawCommand background;
        background.Material.Pass = Render::Pass::OnTop;
        UseState(background);
        Use(Program::Copy);
        UseMesh(_gridMesh);
        SendTransform(Matrix4x4::Identity());
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, _kept);
        _boundTexture = -1;
        DrawVertices(0, static_cast<int>(_grid.size()), Render::Primitive::Triangles);
    }

    void Renderer::Present(const View& view, Vector4 clearColour, const std::optional<std::string>& screenshot)
    {
        if (Overlay)
        {
            Overlay();
        }

        SendPalettes();
        if (_window.Visibility() == Platform::Visibility::Shown)
        {
            const auto size = _window.Size();
            _targetWidth = static_cast<uint>(size.Width);
            _targetHeight = static_cast<uint>(size.Height);
        }
        else
        {
            _targetWidth = static_cast<uint>(HiddenSize.Width);
            _targetHeight = static_cast<uint>(HiddenSize.Height);
        }

        // The canvas and the stream go to their buffers.
        if (!_canvasVertices.empty())
        {
            UpdateMesh(_canvasMesh, _canvasVertices);
        }

        const auto screen = Matrix4x4::CreateOrthographicOffCenter(0.0f, CanvasWidth(), CanvasHeight, 0.0f, 0.0f, 1.0f);
        for (const auto& [first, count, material] : _canvasCommands)
        {
            _commands.push_back(DrawCommand{_canvasMesh, first, count, material, 0, screen});
        }

        _canvasVertices.clear();
        _canvasCommands.clear();
        if (!_stream.empty())
        {
            UpdateMesh(_streamMesh, _stream);
        }

        _stream.clear();

        _stats = {};
        Forget();
        glDisable(GL_SCISSOR_TEST);
        glDepthMask(GL_TRUE);
        glDepthRangef(0.0f, 1.0f);
        const auto clear = Graded(clearColour);
        glClearColor(clear.X, clear.Y, clear.Z, 1.0f);
#if !defined(__vita__)
        glClearDepthf(1.0f);
#endif
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        UseArea(Area{0, 0, static_cast<int>(_targetWidth), static_cast<int>(_targetHeight)});
        const auto screenArea = _area;
        const auto keep = Backdrop == Render::Backdrop::Keep && OpenKept();
        if (keep)
        {
            // Only the first of these frames starts from an empty picture.
            glClear(_keptValid ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            UseArea(screenArea);
        }
        else if (Panorama.has_value() && Backdrop == Render::Backdrop::Sky)
        {
            DrawSky(view, *Panorama);
        }

        for (const auto order : {Render::Pass::Solid, Render::Pass::DoubleSided, Render::Pass::Mirror, Render::Pass::Blended, Render::Pass::OnTop})
        {
            DrawPass(_commands, order, view);
        }

        // The kept picture goes to the screen, and the canvas' text over it, not into it.
        if (keep)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            Forget();
            UseArea(screenArea);
            DrawKept();
        }

        _keptValid = keep;

        DrawInsets(InsetLayer::UnderCanvas);
        DrawPass(_commands, Render::Pass::Overlay, view);
        DrawInsets(InsetLayer::OverCanvas);
        ClearInsets();
        if (screenshot.has_value())
        {
            Save(*screenshot);
        }

        // The game's own time: from the last frame's end to here.
        static long long ended = 0;
        const auto drawn = StopwatchTicks();
        const auto own = ended != 0 ? drawn - ended : 0;
        GlDevice::Swap(_vsync != Render::VSync::Off);
        ended = StopwatchTicks();
        GlDevice::LogSpeed(own, _stats.DrawCalls, _stats.Triangles);
        _stats.GpuWait = static_cast<float>(static_cast<double>(StopwatchTicks() - drawn) * 1000.0 / static_cast<double>(StopwatchFrequency));
        _commands.clear();
        Band = DepthBand::Front;
    }

    void Renderer::Save(const std::string& path)
    {
        const auto width = static_cast<int>(_targetWidth);
        const auto height = static_cast<int>(_targetHeight);
        const auto stride = static_cast<size_t>(width * BytesPerPixel);
        std::vector<byte> pixels(stride * static_cast<size_t>(height));
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        std::vector<byte> flipped(pixels.size());
        for (int y = 0; y < height; y++)
        {
            std::memcpy(&flipped[static_cast<size_t>(height - 1 - y) * stride], &pixels[static_cast<size_t>(y) * stride], stride);
        }

        for (size_t i = 3; i < flipped.size(); i += BytesPerPixel)
        {
            flipped[i] = 255;
        }

        Bmp::Write(path, width, height, flipped);
    }
}

#endif
