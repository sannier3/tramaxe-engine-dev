#pragma once

#include <tramaxe/core/Time.hpp>
#include <tramaxe/platform/Window.hpp>
#include <tramaxe/render/Renderer.hpp>
#include <tramaxe/scene/Camera.hpp>
#include <tramaxe/scene/Scene.hpp>

#include <optional>

namespace tramaxe {

enum class LoopMode : std::uint8_t {
    // Games and simulations: update and render every frame, fixed-step simulation.
    Continuous,
    // Tools and simple software: sleep until an event or requestRedraw(); ~0% CPU when idle.
    OnDemand,
};

struct AppConfig {
    WindowConfig window{};
    LoopMode mode = LoopMode::Continuous;
    double fixedStepSeconds = 1.0/120.0;
    int maxFixedStepsPerFrame = 8;
    bool vsync = true;
};

struct FrameStats {
    float fps = 0.0f;           // averaged over ~0.5 s
    float frameSeconds = 0.0f;  // last frame duration
    int fixedStepsLastFrame = 0;
    std::uint64_t frameIndex = 0;
};

// Owns the window, the renderer, the main scene and the frame loop.
// Derive from it and override the hooks you need:
//
//   class MyGame : public tramaxe::Application {
//       void onStart() override { ... }
//       void onFixedUpdate(float dt) override { ... }   // exactly fixedStepSeconds
//       void onUpdate(float dt) override { ... }        // once per frame, variable
//   };
//   int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
//       MyGame game; return tramaxe::runGuarded(game);
//   }
class Application {
public:
    explicit Application(AppConfig config = {});
    virtual ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    // Creates the window and the renderer, then runs until quit(). Returns the exit code.
    int run();
    void quit(int exitCode = 0);
    // OnDemand mode: render one more frame. Harmless in Continuous mode.
    void requestRedraw();

    [[nodiscard]] Window& window() { return window_; }
    [[nodiscard]] const Window& window() const { return window_; }
    [[nodiscard]] Renderer& renderer() { return renderer_; }
    [[nodiscard]] const Renderer& renderer() const { return renderer_; }
    [[nodiscard]] Scene& scene() { return scene_; }
    [[nodiscard]] const Scene& scene() const { return scene_; }
    [[nodiscard]] const AppConfig& config() const { return config_; }
    [[nodiscard]] const FrameStats& stats() const { return stats_; }
    // Seconds since run() started.
    [[nodiscard]] double time() const { return time_; }
    // Fraction of a fixed step left in the accumulator: blend previous/current simulation states with it.
    [[nodiscard]] float interpolationAlpha() const { return float(stepper_.alpha()); }

protected:
    virtual void onStart() {}
    virtual void onFixedUpdate(float /*fixedDt*/) {}
    virtual void onUpdate(float /*frameDt*/) {}
    // Default: renders scene() with mainCamera, renderOptions and the optional insetCamera.
    virtual void onRender();
    virtual void onResize(int /*width*/, int /*height*/) {}
    virtual void onShutdown() {}

    // Used by the default onRender(); free to change every frame.
    Camera mainCamera{};
    std::optional<Camera> insetCamera{};
    RenderOptions renderOptions{};

private:
    AppConfig config_;
    Window window_;
    Renderer renderer_;
    Scene scene_;
    FixedStepper stepper_;
    FrameStats stats_{};
    double time_ = 0.0;
    int exitCode_ = 0;
    bool quitRequested_ = false;
    bool redrawRequested_ = true;
};

// Runs the application and turns uncaught exceptions into an error dialog and exit code 1.
int runGuarded(Application& application);

} // namespace tramaxe
