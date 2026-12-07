#include <tramaxe/Tramaxe.hpp>
#include <windows.h>
#include <chrono>
#include <stdexcept>

using namespace tramaxe;
using Clock=std::chrono::steady_clock;

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    try {
        Window window;
        window.create({L"Tramaxe Engine | Minimal",1000,650});
        Renderer renderer;
        renderer.initialize(window.nativeHandle());
        Scene scene;
        EntityDef object;
        object.transform.position={0,1.5f,6};
        object.transform.scale={1.5f,1.5f,1.5f};
        object.material={{0.10f,0.65f,0.92f},0.35f};
        const EntityId boxId=scene.create(object);
        PhysicsWorld physics;
        BodyDef body;
        body.position=object.transform.position;
        body.halfExtents=object.transform.scale*0.5f;
        body.restitution=0.45f;
        const BodyId bodyId=physics.createBody(body);
        FixedStepper fixed;
        auto previous=Clock::now();
        float seconds=0;
        while(window.running()) {
            window.poll();
            if(!window.running()) break;
            if(window.keyPressed(VK_ESCAPE))window.close();
            if(window.width()<=0 || window.height()<=0){Sleep(12);previous=Clock::now();continue;}
            renderer.resize(window.width(),window.height());
            const auto now=Clock::now();
            const float dt=float(std::chrono::duration<double>(now-previous).count());
            previous=now;
            seconds+=dt;
            fixed.tick(dt,[&](float step){physics.step(step);});
            if(auto* entity=scene.get(boxId)) {
                entity->definition.transform.position=physics.get(bodyId)->position;
                entity->definition.transform.rotation=Quat::axisAngle({0,1,0},seconds*0.4f);
            }
            Camera camera;
            camera.eye={0,3,-10};
            camera.target={0,1,6};
            RenderOptions render;
            render.timeSeconds=seconds;
            render.hudLines={L"Tramaxe Engine - exemple minimal",
                             L"Cube dynamique sous gravite (9.81 m/s2)",
                             L"Echap : quitter"};
            renderer.render(scene,camera,render);
        }
        return 0;
    } catch(const std::exception& e){
        MessageBoxA(nullptr,e.what(),"Tramaxe Engine Error",MB_OK|MB_ICONERROR);
        return 1;
    }
}
