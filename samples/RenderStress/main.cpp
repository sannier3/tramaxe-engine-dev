// RenderStress: thousands of animated boxes and spheres to measure the renderer.
//
// Interactive: click to look around, ZQSD/WASD + Shift to fly, Space/Ctrl up/down,
//   +/- double/halve the object count, F5 VSync, F6 sphere impostors/meshes, F7 shadows,
//   P pause animation, F1 HUD, Esc release mouse then quit.
//
// Benchmark: RenderStress.exe --bench 8 --count 10000 [--mesh-spheres] [--no-shadows]
//            [--vsync] [--csv results.csv]
//   Runs 1 s of warm-up then <bench> seconds with a fixed camera, appends one CSV line, exits.
#include <tramaxe/Tramaxe.hpp>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

using namespace tramaxe;

namespace {

struct Options {
    int count = 10000;
    double benchSeconds = 0.0;
    bool meshSpheres = false;
    bool noShadows = false;
    bool vsync = true;
    std::wstring csv = L"renderstress_results.csv";
};

Options parse(const wchar_t* commandLine) {
    Options o;
    std::wistringstream in(commandLine ? commandLine : L"");
    std::wstring arg;
    bool vsyncForced = false;
    while(in >> arg) {
        if(arg == L"--count") in >> o.count;
        else if(arg == L"--bench") in >> o.benchSeconds;
        else if(arg == L"--csv") in >> o.csv;
        else if(arg == L"--mesh-spheres") o.meshSpheres = true;
        else if(arg == L"--no-shadows") o.noShadows = true;
        else if(arg == L"--vsync") vsyncForced = true;
    }
    o.count = std::clamp(o.count, 1, 1'000'000);
    if(o.benchSeconds > 0.0 && !vsyncForced) o.vsync = false; // measure the real cost, not the monitor
    return o;
}

// Small deterministic generator: the same scene on every machine.
struct Random {
    std::uint32_t state;
    float next() {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) / float(1u << 24);
    }
    float range(float a, float b) { return a + (b - a) * next(); }
};

struct Animated {
    EntityId id;
    Vec3 base;
    Vec3 spinAxis;
    float phase;
    float speed;
    float amplitude;
    bool spins;
};

AppConfig appConfig(const Options& o) {
    AppConfig config;
    config.window = {L"Tramaxe Engine | RenderStress", 1280, 720, true};
    config.vsync = o.vsync;
    return config;
}

class RenderStress : public Application {
public:
    explicit RenderStress(Options options) : Application(appConfig(options)), options_(std::move(options)) {}

private:
    Options options_;
    std::vector<Animated> objects_;
    float fieldRadius_ = 0.0f;
    bool paused_ = false;
    double animationTime_ = 0.0;
    Vec3 eye_{};
    float yaw_ = 0.0f;
    float pitch_ = -0.35f;
    // Benchmark
    std::vector<float> frameMs_;
    double benchStart_ = -1.0;
    double sumAnimate_ = 0, sumPrepare_ = 0, sumSubmit_ = 0, sumPresent_ = 0;

    bool benchmarking() const { return options_.benchSeconds > 0.0; }

    void populate(int count) {
        scene().clear();
        objects_.clear();
        objects_.reserve(std::size_t(count));
        fieldRadius_ = std::sqrt(float(count)) * 1.15f + 6.0f;
        Random random{12345u};
        const Vec3 palette[] = {{0.10f, 0.70f, 0.95f}, {0.90f, 0.25f, 0.72f}, {0.98f, 0.62f, 0.12f},
                                {0.30f, 0.92f, 0.55f}, {0.85f, 0.88f, 0.95f}};
        for(int i = 0; i < count; ++i) {
            const float angle = random.range(0.0f, 2.0f * pi);
            const float distance = std::sqrt(random.next()) * fieldRadius_;
            const bool sphere = (i & 1) == 1;
            const float size = random.range(0.35f, 1.1f);
            EntityDef def;
            def.primitive = sphere ? Primitive::Sphere : Primitive::Box;
            def.transform.scale = sphere ? Vec3{size, size, size}
                                         : Vec3{size, size * random.range(0.6f, 1.8f), size};
            def.transform.position = {std::cos(angle) * distance, random.range(0.7f, 4.0f), std::sin(angle) * distance};
            def.material.color = palette[i % 5];
            def.material.emission = random.range(0.05f, 0.45f);
            Animated a{};
            a.id = scene().create(def);
            a.base = def.transform.position;
            a.spinAxis = normalized({random.range(-1, 1), 1.0f, random.range(-1, 1)});
            a.phase = random.range(0.0f, 2.0f * pi);
            a.speed = random.range(0.5f, 1.8f);
            a.amplitude = random.range(0.2f, 0.7f);
            a.spins = !sphere;
            objects_.push_back(a);
        }
        eye_ = {0.0f, fieldRadius_ * 0.35f + 6.0f, -fieldRadius_ * 1.05f};
        yaw_ = 0.0f;
        pitch_ = -std::atan2(eye_.y, -eye_.z);
    }

    void onStart() override {
        renderOptions.spheres = options_.meshSpheres ? SphereTechnique::Mesh : SphereTechnique::Impostor;
        renderOptions.shadows.enabled = !options_.noShadows;
        renderOptions.shadows.distance = 70.0f;
        populate(options_.count);
    }

    float animateMs_ = 0.0f;
    void animate() {
        const auto start = std::chrono::steady_clock::now();
        animateTimed();
        animateMs_ = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    void animateTimed() {
        const float t = float(animationTime_);
        for(const auto& a : objects_) {
            Entity* entity = scene().get(a.id);
            if(!entity) continue;
            Transform& transform = entity->definition.transform;
            transform.position.y = a.base.y + std::sin(t * a.speed + a.phase) * a.amplitude;
            if(a.spins) transform.rotation = Quat::axisAngle(a.spinAxis, t * a.speed + a.phase);
        }
    }

    Vec3 forward() const {
        const float c = std::cos(pitch_);
        return {std::sin(yaw_) * c, std::sin(pitch_), std::cos(yaw_) * c};
    }

    void controls(float dt) {
        Window& w = window();
        if(w.keyPressed(VK_ESCAPE)) {
            if(w.mouseCaptured()) w.captureMouse(false); else quit();
        }
        if(w.keyPressed(VK_F1)) renderOptions.showHud = !renderOptions.showHud;
        if(w.keyPressed(VK_F5)) renderOptions.vsync = !renderOptions.vsync;
        if(w.keyPressed(VK_F6))
            renderOptions.spheres = renderOptions.spheres == SphereTechnique::Impostor ? SphereTechnique::Mesh
                                                                                         : SphereTechnique::Impostor;
        if(w.keyPressed(VK_F7)) renderOptions.shadows.enabled = !renderOptions.shadows.enabled;
        if(w.keyPressed('P')) paused_ = !paused_;
        if(w.keyPressed(VK_ADD) || w.keyPressed(VK_OEM_PLUS)) populate(std::min(int(objects_.size()) * 2, 1'000'000));
        if(w.keyPressed(VK_SUBTRACT) || w.keyPressed(VK_OEM_MINUS)) populate(std::max(int(objects_.size()) / 2, 1000));
        if(w.mouseCaptured()) {
            yaw_ += float(w.mouseDeltaX()) * 0.0022f;
            pitch_ = std::clamp(pitch_ - float(w.mouseDeltaY()) * 0.0022f, -1.5f, 1.5f);
        }
        const Vec3 f = forward();
        const Vec3 right = normalized(cross({0, 1, 0}, f));
        Vec3 move{};
        if(w.keyDown('Z') || w.keyDown('W')) move += f;
        if(w.keyDown('S')) move -= f;
        if(w.keyDown('D')) move += right;
        if(w.keyDown('Q') || w.keyDown('A')) move -= right;
        if(w.keyDown(VK_SPACE)) move += Vec3{0, 1, 0};
        if(w.keyDown(VK_CONTROL)) move -= Vec3{0, 1, 0};
        const float speed = w.keyDown(VK_SHIFT) ? 60.0f : 15.0f;
        if(dot(move, move) > 0.0f) eye_ += normalized(move) * (speed * dt);
    }

    void onUpdate(float dt) override {
        if(!benchmarking()) controls(dt);
        if(!paused_) animationTime_ += dt;
        animate();
        mainCamera.eye = eye_;
        mainCamera.target = eye_ + forward();
        mainCamera.fovYRadians = 70.0f * pi / 180.0f;
        mainCamera.farPlane = 3000.0f;
        renderOptions.gridFocus = {eye_.x, 0, eye_.z};
        if(benchmarking()) measure(dt);
        hud();
    }

    void measure(float dt) {
        if(time() < 1.0) return; // warm-up
        if(benchStart_ < 0.0) { benchStart_ = time(); frameMs_.clear(); return; }
        frameMs_.push_back(dt * 1000.0f);
        const RenderStats& r = renderer().stats();
        sumAnimate_ += animateMs_; sumPrepare_ += r.cpuPrepareMs; sumSubmit_ += r.cpuSubmitMs; sumPresent_ += r.cpuPresentMs;
        if(time() - benchStart_ >= options_.benchSeconds) writeResult();
    }

    void writeResult() {
        std::vector<float> sorted = frameMs_;
        std::sort(sorted.begin(), sorted.end());
        double total = 0.0;
        for(float v : sorted) total += v;
        const auto percentile = [&](double p) {
            return sorted.empty() ? 0.0f : sorted[std::min(sorted.size() - 1, std::size_t(p * double(sorted.size())))];
        };
        const double averageMs = sorted.empty() ? 0.0 : total / double(sorted.size());
        const RenderStats& s = renderer().stats();
        const double n = std::max<double>(1.0, double(frameMs_.size()));
        FILE* file = nullptr;
        if(_wfopen_s(&file, options_.csv.c_str(), L"a+") != 0) file = nullptr;
        if(file) {
            std::fseek(file, 0, SEEK_END);
            if(std::ftell(file) == 0)
                std::fputs("objects,spheres,shadows,vsync,frames,avg_fps,avg_ms,p95_ms,p99_ms,"
                           "instances,impostors,culled,draw_calls,triangles,width,height,"
                           "cpu_animate_ms,cpu_prepare_ms,cpu_submit_ms,cpu_present_ms\n", file);
            std::fprintf(file, "%zu,%s,%d,%d,%zu,%.1f,%.3f,%.3f,%.3f,%u,%u,%u,%u,%llu,%d,%d,%.3f,%.3f,%.3f,%.3f\n",
                objects_.size(), renderOptions.spheres == SphereTechnique::Impostor ? "impostor" : "mesh",
                renderOptions.shadows.enabled ? 1 : 0, renderOptions.vsync ? 1 : 0, sorted.size(),
                averageMs > 0 ? 1000.0 / averageMs : 0.0, averageMs, percentile(0.95), percentile(0.99),
                s.instances, s.impostors, s.culled, s.drawCalls,
                static_cast<unsigned long long>(s.triangles), window().width(), window().height(),
                sumAnimate_ / n, sumPrepare_ / n, sumSubmit_ / n, sumPresent_ / n);
            std::fclose(file);
        }
        quit();
    }

    void hud() {
        const RenderStats& s = renderer().stats();
        std::wostringstream a, b, c;
        a << std::fixed << std::setprecision(1) << stats().fps << L" FPS  (" << std::setprecision(2)
          << stats().frameSeconds * 1000.0f << L" ms)   objets " << objects_.size();
        b << L"dessines " << s.instances << L"  imposteurs " << s.impostors << L"  hors champ " << s.culled
          << L"  appels " << s.drawCalls;
        c << std::setprecision(2) << L"CPU anim " << animateMs_ << L"  prep " << s.cpuPrepareMs << L"  envoi " << s.cpuSubmitMs
          << L"  present " << s.cpuPresentMs << L" ms   tri " << s.triangles << L"  ombres " << (renderOptions.shadows.enabled ? L"oui" : L"non")
          << L"  VSync " << (renderOptions.vsync ? L"oui" : L"non");
        renderOptions.hudLines = {L"Tramaxe Engine | RenderStress", a.str(), b.str(), c.str(),
            L"Clic + souris vue | ZQSD vol | Maj rapide | Espace/Ctrl monter/descendre",
            L"+/- objets x2 | F5 VSync | F6 imposteurs | F7 ombres | P pause"};
        if(benchmarking()) renderOptions.hudLines.push_back(L"Mesure en cours...");
    }
};

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR commandLine, int) {
    RenderStress app(parse(commandLine));
    return runGuarded(app);
}
