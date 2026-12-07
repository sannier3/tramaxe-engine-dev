#include <tramaxe/app/Application.hpp>

#include <windows.h>

#include <chrono>
#include <exception>
#include <string>
#include <utility>

namespace tramaxe {

using Clock = std::chrono::steady_clock;

Application::Application(AppConfig config)
    : config_(std::move(config)),
      stepper_(config_.fixedStepSeconds, config_.maxFixedStepsPerFrame) {
    renderOptions.vsync = config_.vsync;
}

Application::~Application() = default;

void Application::quit(int exitCode) {
    exitCode_ = exitCode;
    quitRequested_ = true;
}

void Application::requestRedraw() { redrawRequested_ = true; }

void Application::onRender() {
    renderer_.render(scene_, mainCamera, renderOptions, insetCamera ? &*insetCamera : nullptr);
}

int Application::run() {
    window_.create(config_.window);
    renderer_.initialize(window_.nativeHandle());
    onStart();

    const auto start = Clock::now();
    auto previous = start;
    auto fpsWindow = start;
    std::uint32_t framesInWindow = 0;
    const bool onDemand = config_.mode == LoopMode::OnDemand;

    while(!quitRequested_ && window_.running()) {
        // Tools sleep here until something happens: no busy loop, no GPU work.
        if(onDemand && !redrawRequested_) window_.waitEvents();
        if(window_.poll() && onDemand) redrawRequested_ = true;
        if(quitRequested_ || !window_.running()) break;

        if(window_.width() < 1 || window_.height() < 1) {
            // Minimized: keep the message pump alive without spinning or rendering.
            window_.waitEvents(50);
            previous = Clock::now();
            continue;
        }
        if(window_.resized()) {
            renderer_.resize(window_.width(), window_.height());
            onResize(window_.width(), window_.height());
            redrawRequested_ = true;
        }

        const auto now = Clock::now();
        const double frameSeconds = std::chrono::duration<double>(now - previous).count();
        previous = now;
        time_ = std::chrono::duration<double>(now - start).count();
        stats_.frameSeconds = float(frameSeconds);
        renderOptions.timeSeconds = float(time_);

        stats_.fixedStepsLastFrame = stepper_.tick(frameSeconds, [this](float dt) { onFixedUpdate(dt); });
        onUpdate(float(frameSeconds));
        if(quitRequested_ || !window_.running()) break;

        if(!onDemand || redrawRequested_) {
            // Cleared before rendering: a hook asking for another frame keeps the loop awake.
            redrawRequested_ = false;
            onRender();
            ++stats_.frameIndex;
            ++framesInWindow;
        }

        const double fpsElapsed = std::chrono::duration<double>(now - fpsWindow).count();
        if(fpsElapsed >= 0.5) {
            stats_.fps = float(double(framesInWindow) / fpsElapsed);
            framesInWindow = 0;
            fpsWindow = now;
        }
    }
    onShutdown();
    return exitCode_;
}

int runGuarded(Application& application) {
    try {
        return application.run();
    } catch(const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "Tramaxe Engine | Error", MB_OK | MB_ICONERROR);
    } catch(...) {
        MessageBoxA(nullptr, "Unknown exception", "Tramaxe Engine | Error", MB_OK | MB_ICONERROR);
    }
    return 1;
}

} // namespace tramaxe
