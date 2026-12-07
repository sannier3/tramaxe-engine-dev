#include <tramaxe/Tramaxe.hpp>
#include <windows.h>
#include <exception>

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    try {
        tramaxe::Window window;
        window.create({L"Tramaxe Engine - application externe",1024,720});
        tramaxe::Renderer renderer;
        renderer.initialize(window.nativeHandle());
        tramaxe::Scene scene;
        tramaxe::EntityDef box;
        box.transform.position={0,1,6};
        box.material={{0.3f,0.9f,0.7f},0.25f};
        scene.create(box);
        tramaxe::Camera camera;
        camera.eye={0,2,-6}; camera.target={0,1,6};
        tramaxe::RenderOptions options;
        options.hudLines={L"Application externe liee au SDK",L"Echap : fermer"};
        while(window.running()) {
            window.poll();
            if(window.keyPressed(VK_ESCAPE))window.close();
            if(!window.running())break;
            if(window.width()<1 || window.height()<1){Sleep(12);continue;}
            renderer.resize(window.width(),window.height());
            renderer.render(scene,camera,options);
        }
        return 0;
    } catch (const std::exception& e) {
        MessageBoxA(nullptr,e.what(),"Tramaxe Engine",MB_OK|MB_ICONERROR);
        return 1;
    }
}
