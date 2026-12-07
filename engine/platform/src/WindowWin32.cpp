#include <tramaxe/platform/Window.hpp>
#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

namespace tramaxe {

struct Window::Impl {
    HWND handle = nullptr;
    WindowConfig config{};
    int clientWidth = 0;
    int clientHeight = 0;
    bool active = false;
    bool running = false;
    bool captured = false;
    bool resized = false;
    int deltaX = 0;
    int deltaY = 0;
    int cursorX = 0;
    int cursorY = 0;
    float wheel = 0.0f;
    std::array<bool,256> down{};
    std::array<bool,256> pressed{};
    std::array<bool,3> buttons{};
    std::array<bool,3> buttonsPressed{};
    std::vector<BYTE> rawBuffer;

    static LRESULT CALLBACK proc(HWND window,UINT message,WPARAM wp,LPARAM lp) {
        if(message==WM_NCCREATE) {
            auto* create=reinterpret_cast<CREATESTRUCTW*>(lp);
            auto* self=static_cast<Impl*>(create->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
            self->handle=window;
        }
        auto* self=reinterpret_cast<Impl*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(self) return self->onMessage(window,message,wp,lp);
        return DefWindowProcW(window,message,wp,lp);
    }

    void buttonEvent(MouseButton button,bool isDown) {
        const auto index=static_cast<std::size_t>(button);
        if(isDown && !buttons[index]) buttonsPressed[index]=true;
        buttons[index]=isDown;
        // Keep receiving mouse-up events when the cursor leaves the window during a drag.
        if(isDown) SetCapture(handle);
        else if(!buttons[0] && !buttons[1] && !buttons[2]) ReleaseCapture();
    }

    void onRawInput(LPARAM lp) {
        UINT size=0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,nullptr,&size,sizeof(RAWINPUTHEADER));
        if(size==0) return;
        rawBuffer.resize(size);
        if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,rawBuffer.data(),&size,
                           sizeof(RAWINPUTHEADER))!=size) return;
        const auto* input=reinterpret_cast<const RAWINPUT*>(rawBuffer.data());
        if(input->header.dwType!=RIM_TYPEMOUSE) return;
        const RAWMOUSE& mouse=input->data.mouse;
        // Absolute devices (tablets, remote desktop) are ignored for look deltas.
        if((mouse.usFlags & MOUSE_MOVE_ABSOLUTE)==0 && captured && active) {
            deltaX+=mouse.lLastX;
            deltaY+=mouse.lLastY;
        }
    }

    LRESULT onMessage(HWND window,UINT message,WPARAM wp,LPARAM lp) {
        switch(message) {
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            if(captured) setCaptureState(false);
            running=false;
            handle=nullptr;
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            clientWidth=LOWORD(lp);
            clientHeight=HIWORD(lp);
            resized=true;
            if(captured) clipMouse();
            return 0;
        case WM_SETFOCUS:
            active=true;
            return 0;
        case WM_KILLFOCUS:
            active=false;
            down.fill(false);
            pressed.fill(false);
            buttons.fill(false);
            buttonsPressed.fill(false);
            if(captured) setCaptureState(false);
            return 0;
        case WM_INPUT:
            onRawInput(lp);
            return DefWindowProcW(window,message,wp,lp); // required for WM_INPUT cleanup
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if(wp<down.size()) {
                if(!down[wp]) pressed[wp]=true;
                down[wp]=true;
            }
            // System keys (Alt+F4, Alt+Space, F10) still need default handling.
            if(message==WM_SYSKEYDOWN) return DefWindowProcW(window,message,wp,lp);
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if(wp<down.size()) down[wp]=false;
            if(message==WM_SYSKEYUP) return DefWindowProcW(window,message,wp,lp);
            return 0;
        case WM_SYSCOMMAND:
            // Alt or F10 alone would open the (absent) window menu and swallow the next keys.
            if((wp & 0xFFF0)==SC_KEYMENU) return 0;
            return DefWindowProcW(window,message,wp,lp);
        case WM_MOUSEMOVE:
            cursorX=GET_X_LPARAM(lp);
            cursorY=GET_Y_LPARAM(lp);
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(window);
            buttonEvent(MouseButton::Left,true);
            if(config.captureMouseOnClick && !captured) setCaptureState(true);
            return 0;
        case WM_LBUTTONUP: buttonEvent(MouseButton::Left,false); return 0;
        case WM_RBUTTONDOWN: buttonEvent(MouseButton::Right,true); return 0;
        case WM_RBUTTONUP: buttonEvent(MouseButton::Right,false); return 0;
        case WM_MBUTTONDOWN: buttonEvent(MouseButton::Middle,true); return 0;
        case WM_MBUTTONUP: buttonEvent(MouseButton::Middle,false); return 0;
        case WM_MOUSEWHEEL:
            wheel+=float(GET_WHEEL_DELTA_WPARAM(wp))/float(WHEEL_DELTA);
            return 0;
        default:
            return DefWindowProcW(window,message,wp,lp);
        }
    }
    void clipMouse() {
        if(!handle) return;
        RECT client{};GetClientRect(handle,&client);
        POINT tl{client.left,client.top};POINT br{client.right,client.bottom};
        ClientToScreen(handle,&tl);ClientToScreen(handle,&br);
        RECT rect{tl.x,tl.y,br.x,br.y};
        ClipCursor(&rect);
    }
    void centerCursor() {
        if(!handle) return;
        RECT client{};GetClientRect(handle,&client);
        POINT point{(client.left+client.right)/2,(client.top+client.bottom)/2};
        ClientToScreen(handle,&point);
        SetCursorPos(point.x,point.y);
    }
    void setCaptureState(bool value) {
        if(value==captured) return;
        if(value && !handle) return;
        captured=value;
        if(value) {
            centerCursor();
            clipMouse();
            ShowCursor(FALSE);
        } else {
            ClipCursor(nullptr);
            ShowCursor(TRUE);
        }
    }
};

Window::Window():impl_(std::make_unique<Impl>()){}
Window::~Window(){
    if(impl_->captured) impl_->setCaptureState(false);
    if(impl_->handle) DestroyWindow(impl_->handle);
}
void Window::create(const WindowConfig& config) {
    if(impl_->handle) throw std::runtime_error("Window::create called twice");
    impl_->config=config;
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=&Impl::proc;
    wc.lpszClassName=L"Tramaxe_Window";
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassExW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
        throw std::runtime_error("RegisterClassExW failed");
    RECT rect{0,0,std::max(320,config.width),std::max(240,config.height)};
    AdjustWindowRect(&rect,WS_OVERLAPPEDWINDOW,FALSE);
    impl_->running=true;
    impl_->handle=CreateWindowExW(0,wc.lpszClassName,config.title.c_str(),
        WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
        rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,wc.hInstance,impl_.get());
    if(!impl_->handle){impl_->running=false;throw std::runtime_error("CreateWindowExW failed");}

    RAWINPUTDEVICE mouse{};
    mouse.usUsagePage=0x01; // generic desktop controls
    mouse.usUsage=0x02;     // mouse
    mouse.hwndTarget=impl_->handle;
    if(!RegisterRawInputDevices(&mouse,1,sizeof(mouse)))
        throw std::runtime_error("RegisterRawInputDevices failed");

    ShowWindow(impl_->handle,SW_SHOWDEFAULT);
    UpdateWindow(impl_->handle);
}
bool Window::poll() {
    impl_->pressed.fill(false);
    impl_->buttonsPressed.fill(false);
    impl_->resized=false;
    impl_->deltaX=impl_->deltaY=0;
    impl_->wheel=0.0f;
    bool handled=false;
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        handled=true;
        if(msg.message==WM_QUIT){impl_->running=false;continue;}
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return handled;
}
void Window::waitEvents(int timeoutMs) {
    if(!impl_->running) return;
    const DWORD timeout=timeoutMs<0?INFINITE:DWORD(timeoutMs);
    MsgWaitForMultipleObjectsEx(0,nullptr,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
}
bool Window::running() const{return impl_->running;}
void Window::close(){if(impl_->handle)DestroyWindow(impl_->handle);impl_->running=false;}
void Window::setTitle(const std::wstring& title){if(impl_->handle)SetWindowTextW(impl_->handle,title.c_str());}
bool Window::keyDown(std::uint32_t key) const{return key<256 && impl_->down[key];}
bool Window::keyPressed(std::uint32_t key) const{return key<256 && impl_->pressed[key];}
int Window::mouseDeltaX() const{return impl_->deltaX;}
int Window::mouseDeltaY() const{return impl_->deltaY;}
int Window::mouseX() const{return impl_->cursorX;}
int Window::mouseY() const{return impl_->cursorY;}
float Window::mouseWheel() const{return impl_->wheel;}
bool Window::mouseDown(MouseButton b) const{return impl_->buttons[static_cast<std::size_t>(b)];}
bool Window::mousePressed(MouseButton b) const{return impl_->buttonsPressed[static_cast<std::size_t>(b)];}
void Window::captureMouse(bool captured){impl_->setCaptureState(captured);}
bool Window::mouseCaptured() const{return impl_->captured;}
int Window::width() const{return impl_->clientWidth;}
int Window::height() const{return impl_->clientHeight;}
bool Window::resized() const{return impl_->resized;}
bool Window::focused() const{return impl_->active;}
void* Window::nativeHandle() const{return impl_->handle;}

} // namespace tramaxe
