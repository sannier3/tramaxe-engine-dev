#pragma once

#include <tramaxe/scene/Camera.hpp>
#include <tramaxe/scene/Scene.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tramaxe {

struct RenderOptions {
    bool drawGrid = true;
    bool vsync = true;
    bool showHud = true;
    float timeSeconds = 0.0f;
    Vec3 gridFocus{};
    std::vector<std::wstring> hudLines;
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
    [[nodiscard]] std::wstring adapterName() const;
    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tramaxe
