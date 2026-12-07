#pragma once

#include <tramaxe/scene/Camera.hpp>
#include <tramaxe/scene/Scene.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tramaxe {

// Colors are given in sRGB (as picked in a paint program); lighting is computed in linear HDR
// and tone-mapped to the screen.
struct Lighting {
    Vec3 sunDirection{0.45f,-0.93f,-0.20f}; // direction the light travels (towards the ground)
    Vec3 sunColor{1.0f,0.96f,0.90f};
    float sunIntensity = 1.1f;
    Vec3 skyAmbient{0.11f,0.14f,0.19f};     // ambient light from above, linear
    Vec3 groundAmbient{0.035f,0.035f,0.045f}; // ambient light from below, linear
    float exposure = 1.0f;
};

struct ShadowSettings {
    bool enabled = true;
    float distance = 45.0f;   // meters covered around the camera (2048x2048 shadow map)
};

// How spheres are drawn. Impostors are camera-facing quads ray-traced per pixel:
// exact silhouette at any distance for 2 triangles. Non-uniformly scaled spheres
// always fall back to the mesh.
enum class SphereTechnique : std::uint8_t { Impostor, Mesh };

struct RenderOptions {
    bool drawGrid = true;
    bool vsync = true;
    bool showHud = true;
    float timeSeconds = 0.0f;
    Vec3 gridFocus{};
    Lighting lighting{};
    ShadowSettings shadows{};
    SphereTechnique spheres = SphereTechnique::Impostor;
    std::vector<std::wstring> hudLines;
};

struct RenderStats {
    std::uint32_t drawCalls = 0;
    std::uint32_t instances = 0;        // objects drawn in the main view
    std::uint32_t impostors = 0;        // of which ray-traced sphere impostors
    std::uint32_t culled = 0;           // objects skipped in the main view (outside the frustum)
    std::uint32_t shadowCasters = 0;
    std::uint64_t triangles = 0;        // submitted triangles, all passes
    float cpuPrepareMs = 0.0f;          // culling + instance building + upload
    float cpuSubmitMs = 0.0f;           // recording the passes and the HUD
    float cpuPresentMs = 0.0f;          // Present(): includes VSync waits and GPU back-pressure
};

class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    void initialize(void* hwnd); // HWND on Windows
    void resize(int width, int height);
    void render(const Scene& scene, const Camera& mainCamera,
                const RenderOptions& options, const Camera* insetCamera = nullptr);
    [[nodiscard]] const RenderStats& stats() const; // last rendered frame
    [[nodiscard]] std::wstring adapterName() const;
    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tramaxe
