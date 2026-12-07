#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace tramaxe {

struct WindowConfig {
    std::wstring title = L"Tramaxe Engine";
    int width = 1440;
    int height = 850;
};

// Win32 implementation is available only when linking Tramaxe::D3D11.
// Native handle is HWND on Windows and is intentionally typed as void*.
class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    void create(const WindowConfig& config);
    void poll();
    [[nodiscard]] bool running() const;
    [[nodiscard]] bool keyDown(std::uint32_t virtualKey) const;
    [[nodiscard]] bool keyPressed(std::uint32_t virtualKey) const;
    [[nodiscard]] int mouseDeltaX() const;
    [[nodiscard]] int mouseDeltaY() const;
    void captureMouse(bool capture);
    [[nodiscard]] bool mouseCaptured() const;
    void close();
    void setTitle(const std::wstring& title);
    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] bool resized() const;
    [[nodiscard]] void* nativeHandle() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tramaxe
