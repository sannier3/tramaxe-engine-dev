#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace tramaxe {

struct WindowConfig {
    std::wstring title = L"Tramaxe Engine";
    int width = 1440;
    int height = 850;
    // Games usually want the mouse captured on click; tools and UI apps do not.
    bool captureMouseOnClick = false;
};

enum class MouseButton : std::uint8_t { Left = 0, Right = 1, Middle = 2 };

// Win32 implementation, available when linking Tramaxe::Platform.
// The native handle is an HWND on Windows, typed as void* to keep <windows.h> out of headers.
class Window {
public:
    Window();
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void create(const WindowConfig& config);
    // Processes every pending message without blocking.
    // Returns true when at least one message was handled (input, resize, ...).
    bool poll();
    // Blocks until a message arrives or timeoutMs elapses (negative = no timeout).
    void waitEvents(int timeoutMs = -1);
    [[nodiscard]] bool running() const;
    void close();
    void setTitle(const std::wstring& title);

    // Keyboard: Windows virtual-key codes (VK_*, 'A'..'Z', '0'..'9').
    [[nodiscard]] bool keyDown(std::uint32_t virtualKey) const;
    [[nodiscard]] bool keyPressed(std::uint32_t virtualKey) const; // since last poll()

    // Mouse. Deltas come from Raw Input: unaffected by acceleration, cursor clipping or frame rate.
    [[nodiscard]] int mouseDeltaX() const;
    [[nodiscard]] int mouseDeltaY() const;
    [[nodiscard]] int mouseX() const; // client coordinates, pixels
    [[nodiscard]] int mouseY() const;
    [[nodiscard]] float mouseWheel() const; // notches since last poll(), positive = away from user
    [[nodiscard]] bool mouseDown(MouseButton button) const;
    [[nodiscard]] bool mousePressed(MouseButton button) const; // since last poll()
    void captureMouse(bool capture);
    [[nodiscard]] bool mouseCaptured() const;

    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] bool resized() const; // since last poll()
    [[nodiscard]] bool focused() const;
    [[nodiscard]] void* nativeHandle() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tramaxe
