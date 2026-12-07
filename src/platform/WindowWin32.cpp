#include <tramaxe/Window.hpp>
#include <windows.h>
#include <array>
#include <algorithm>
#include <stdexcept>

namespace tramaxe {
struct Window::Impl {
    HWND handle = nullptr;
    int clientWidth = 0;
    int clientHeight = 0;
    bool active = false;
    bool running = false;
    bool captured = false;
    bool resized = false;
    int deltaX = 0;
    int deltaY = 0;
    std::array<bool,256> down{};
    std::array<bool,256> pressed{};

    static LRESULT CALLBACK proc(HWND window,UINT message,WPARAM wp,LPARAM lp) {
        if(message == WM_NCCREATE) {
            auto* create=reinterpret_cast<CREATESTRUCTW*>(lp);
            auto* self=static_cast<Impl*>(create->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
            self->handle=window;
        }
        auto* self=reinterpret_cast<Impl*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(self) return self->onMessage(window,message,wp,lp);
        return DefWindowProcW(window,message,wp,lp);
    }
    LRESULT onMessage(HWND window,UINT message,WPARAM wp,LPARAM lp) {
        switch(message) {
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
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
            if(captured) setCapture(false);
            return 0;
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
        case WM_LBUTTONDOWN:
            SetFocus(window);
            if(!captured) setCapture(true);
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
    void mouseCenter() {
        if(!handle)return;
        RECT client{};GetClientRect(handle,&client);
        POINT point{(client.left+client.right)/2,(client.top+client.bottom)/2};
        ClientToScreen(handle,&point);
        SetCursorPos(point.x,point.y);
    }
    void setCapture(bool value) {
        if(value==captured) return;
        if(value && !handle) return;
        captured=value;
        if(value) {
            clipMouse();
            ShowCursor(FALSE);
            mouseCenter();
        } else {
            ClipCursor(nullptr);
            ShowCursor(TRUE);
        }
    }
    void updateMouse() {
        deltaX=deltaY=0;
        if(!captured || !active || !handle) return;
        RECT client{};GetClientRect(handle,&client);
        POINT center{(client.left+client.right)/2,(client.top+client.bottom)/2};
        ClientToScreen(handle,&center);
        POINT cursor{};GetCursorPos(&cursor);
        deltaX=cursor.x-center.x;
        deltaY=cursor.y-center.y;
        if(deltaX || deltaY) SetCursorPos(center.x,center.y);
    }
};

Window::Window():impl_(std::make_unique<Impl>()){}
Window::~Window(){
    if(impl_->captured)impl_->setCapture(false);
    if(impl_->handle)DestroyWindow(impl_->handle);
}
void Window::create(const WindowConfig& config) {
    if(impl_->handle)throw std::runtime_error("Window::create called twice");
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=&Impl::proc;
    wc.lpszClassName=L"Tramaxe_SDK_Window";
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
    ShowWindow(impl_->handle,SW_SHOWDEFAULT);
    UpdateWindow(impl_->handle);
}
void Window::poll() {
    impl_->pressed.fill(false);
    impl_->resized=false;
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        if(msg.message==WM_QUIT){impl_->running=false;continue;}
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    impl_->updateMouse();
}
bool Window::running() const{return impl_->running;}
bool Window::keyDown(std::uint32_t key) const{return key<256 && impl_->down[key];}
bool Window::keyPressed(std::uint32_t key) const{return key<256 && impl_->pressed[key];}
int Window::mouseDeltaX() const{return impl_->deltaX;}
int Window::mouseDeltaY() const{return impl_->deltaY;}
void Window::captureMouse(bool captured){impl_->setCapture(captured);}
bool Window::mouseCaptured() const{return impl_->captured;}
void Window::close(){if(impl_->handle)DestroyWindow(impl_->handle);impl_->running=false;}
void Window::setTitle(const std::wstring& title){if(impl_->handle)SetWindowTextW(impl_->handle,title.c_str());}
int Window::width() const{return impl_->clientWidth;}
int Window::height() const{return impl_->clientHeight;}
bool Window::resized() const{return impl_->resized;}
void* Window::nativeHandle() const{return impl_->handle;}
} // namespace tramaxe
