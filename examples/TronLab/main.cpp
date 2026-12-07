#include <tramaxe/Tramaxe.hpp>
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace tramaxe;
using Clock=std::chrono::steady_clock;

namespace {
struct VisualBody {BodyId body;EntityId entity;};
struct Part {
    EntityId id=invalidEntity;
    Vec3 offset{};
    float sway=0.0f;
    bool leg=false;
};
struct Laboratory {
    Window window;
    Renderer renderer;
    Scene scene;
    PhysicsWorld world;
    CharacterController player;
    FixedStepper stepper{1.0/120.0,10};
    std::vector<VisualBody> dynamicObjects;
    std::vector<Part> avatar;
    bool thirdPerson=false;
    bool showInset=true;
    bool showLegs=true;
    bool showHud=true;
    bool vsync=true;
    float yaw=0.0f;
    float pitch=-0.16f;
    float seconds=0.0f;
    float stepsPhase=0.0f;
    float fps=0.0f;
    bool jumpQueued=false;

    EntityId createPart(Vec3 offset,Vec3 scale,Material material,float sway,bool leg) {
        EntityDef def;
        def.transform.position=offset;
        def.transform.scale=scale;
        def.material=material;
        def.visibility=leg?ViewMask::Both:ViewMask::Inset;
        const EntityId id=scene.create(def);
        avatar.push_back({id,offset,sway,leg});
        return id;
    }
    void createCharacter() {
        const Material armor{{0.10f,0.20f,0.27f},0.06f};
        const Material deep{{0.045f,0.070f,0.12f},0.03f};
        const Material luminous{{0.035f,0.73f,0.92f},1.20f};
        const Material dim{{0.06f,0.35f,0.43f},0.26f};
        createPart({0,1.30f,0},{.48f,.58f,.27f},armor,0,false);
        createPart({0,1.47f,.139f},{.35f,.042f,.025f},luminous,0,false);
        createPart({0,.955f,0},{.44f,.22f,.29f},deep,0,false);
        createPart({-.15f,.44f,0},{.19f,.86f,.23f},armor,+1,true);
        createPart({+.15f,.44f,0},{.19f,.86f,.23f},armor,-1,true);
        createPart({-.15f,.16f,.115f},{.21f,.19f,.35f},deep,+1,true);
        createPart({+.15f,.16f,.115f},{.21f,.19f,.35f},deep,-1,true);
        createPart({-.15f,.19f,.299f},{.17f,.035f,.018f},luminous,+1,true);
        createPart({+.15f,.19f,.299f},{.17f,.035f,.018f},luminous,-1,true);
        createPart({-.36f,1.19f,0},{.16f,.58f,.17f},armor,-1,false);
        createPart({+.36f,1.19f,0},{.16f,.58f,.17f},armor,+1,false);
        createPart({-.36f,.91f,.08f},{.18f,.18f,.18f},dim,-1,false);
        createPart({+.36f,.91f,.08f},{.18f,.18f,.18f},dim,+1,false);
        createPart({0,1.74f,0},{.30f,.29f,.30f},armor,0,false);
        createPart({0,1.74f,.154f},{.23f,.08f,.026f},luminous,0,false);
    }
    void addPhysicsObject(Primitive shape,Vec3 position,Vec3 velocity,float size=0.65f) {
        BodyDef def;
        def.shape=shape==Primitive::Sphere?ColliderShape::Sphere:ColliderShape::Box;
        def.position=position;
        def.mass=shape==Primitive::Sphere?1.5f:3.0f;
        def.radius=size*0.5f;
        def.halfExtents={size*0.5f,size*0.5f,size*0.5f};
        def.restitution=shape==Primitive::Sphere?0.65f:0.14f;
        const BodyId id=world.createBody(def);
        world.get(id)->velocity=velocity;
        EntityDef graphics;
        graphics.primitive=shape;
        graphics.transform.position=position;
        graphics.transform.scale={size,size,size};
        graphics.material=shape==Primitive::Sphere?Material{{0.85f,0.25f,0.72f},0.28f}:
                Material{{0.18f,0.62f,0.84f},0.23f};
        dynamicObjects.push_back({id,scene.create(graphics)});
    }
    void clearObjects() {
        for(const auto& item:dynamicObjects){world.destroyBody(item.body);scene.destroy(item.entity);}
        dynamicObjects.clear();
    }
    Vec3 facing() const {
        const float c=std::cos(pitch);
        return {std::sin(yaw)*c,std::sin(pitch),std::cos(yaw)*c};
    }
    void createScene() {
        createCharacter();
        for(int i=0;i<5;++i) {
            addPhysicsObject(Primitive::Box,{-2.0f,0.35f+float(i)*0.71f,7.0f},{},0.70f);
        }
        for(int i=0;i<4;++i) {
            addPhysicsObject(Primitive::Sphere,{2.5f+float(i)*0.72f,2.0f+float(i)*1.0f,8.0f},{},0.62f);
        }
    }
    void spawn(Primitive shape) {
        if(dynamicObjects.size()>=70)return;
        const Vec3 direction=facing();
        const Vec3 position=player.eyePosition()+direction*1.6f;
        const Vec3 velocity=direction*8.0f+Vec3{0,1.0f,0};
        addPhysicsObject(shape,position,velocity,shape==Primitive::Sphere?0.55f:0.65f);
    }
    void updateAvatar() {
        const float speed=horizontalLength(player.state.velocity);
        const float amount=player.state.grounded?std::min(speed/5.0f,1.0f)*0.52f:0.15f;
        const Quat heading=Quat::axisAngle({0,1,0},yaw);
        for(const auto& item:avatar) {
            auto* entity=scene.get(item.id);
            if(!entity)continue;
            Vec3 offset=item.offset;
            float swing=std::sin(stepsPhase)*amount*item.sway;
            if(item.sway!=0.0f){
                // An inexpensive kinematic walk cycle; no ragdoll simulation.
                offset.z+=std::sin(swing)*0.11f;
                offset.y+=std::max(0.0f,std::sin(swing))*0.09f;
            }
            auto& def=entity->definition;
            def.transform.position=player.state.position+heading.rotate(offset);
            def.transform.rotation=item.sway!=0.0f?heading*Quat::axisAngle({1,0,0},swing):heading;
            def.visibility=item.leg?(thirdPerson||showLegs?ViewMask::Both:ViewMask::Inset):
                            (thirdPerson?ViewMask::Both:ViewMask::Inset);
        }
    }
    Camera makeMainCamera() const {
        Camera c;
        const Vec3 f=facing();
        if(!thirdPerson) {
            c.eye=player.eyePosition();
            c.target=c.eye+f;
            c.fovYRadians=76.0f*pi/180.0f;
        } else {
            c.eye=player.state.position+Vec3{0,2.6f,0}-f*4.3f;
            c.target=player.state.position+Vec3{0,1.24f,0};
            c.fovYRadians=62.0f*pi/180.0f;
        }
        return c;
    }
    Camera makeInsetCamera() const {
        Camera c;
        const Vec3 f{std::sin(yaw),0,std::cos(yaw)};
        c.eye=player.state.position+f*3.7f+Vec3{0,1.70f,0};
        c.target=player.state.position+Vec3{0,0.95f,0};
        c.fovYRadians=61*pi/180.0f;
        return c;
    }
    void updateInputs() {
        if(window.keyPressed(VK_ESCAPE)) {
            if(window.mouseCaptured()) window.captureMouse(false);
            else window.close();
        }
        if(window.keyPressed('E'))window.captureMouse(!window.mouseCaptured());
        if(window.keyPressed(VK_F1))showHud=!showHud;
        if(window.keyPressed(VK_F2))showLegs=!showLegs;
        if(window.keyPressed(VK_F3))thirdPerson=!thirdPerson;
        if(window.keyPressed(VK_F4))showInset=!showInset;
        if(window.keyPressed(VK_F5))vsync=!vsync;
        if(window.keyPressed('R')){player.teleport({});yaw=0;pitch=-0.16f;}
        if(window.keyPressed('B'))spawn(Primitive::Box);
        if(window.keyPressed('N'))spawn(Primitive::Sphere);
        if(window.keyPressed('C'))clearObjects();
        if(window.keyPressed(VK_SPACE))jumpQueued=true;
        if(window.mouseCaptured()) {
            yaw+=float(window.mouseDeltaX())*0.0022f;
            pitch=std::clamp(pitch-float(window.mouseDeltaY())*0.0022f,-1.47f,1.40f);
        }
    }
    CharacterInput playerInput(bool jump) const {
        CharacterInput i;
        i.forward=float(window.keyDown('Z') || window.keyDown('W'))-float(window.keyDown('S'));
        i.strafe=float(window.keyDown('D'))-float(window.keyDown('A') || window.keyDown('Q'));
        i.sprint=window.keyDown(VK_SHIFT);
        i.jumpPressed=jump;
        return i;
    }
    void syncPhysicsObjects() {
        for(const auto& object:dynamicObjects) {
            const RigidBody* body=world.get(object.body);
            Entity* entity=scene.get(object.entity);
            if(body && entity)entity->definition.transform.position=body->position;
        }
    }
    int run() {
        window.create({L"Tramaxe Engine | TronLab",1440,850});
        renderer.initialize(window.nativeHandle());
        createScene();
        const auto start=Clock::now();
        auto previous=start;
        auto fpsWindow=start;
        std::uint32_t frames=0;
        while(window.running()) {
            window.poll();
            if(!window.running())break;
            updateInputs();
            if(!window.running())break;
            if(window.width()<1 || window.height()<1){Sleep(15);previous=Clock::now();continue;}
            if(window.resized())renderer.resize(window.width(),window.height());
            const auto now=Clock::now();
            const float frameDt=float(std::chrono::duration<double>(now-previous).count());
            previous=now;
            seconds=float(std::chrono::duration<double>(now-start).count());
            stepper.tick(frameDt,[&](float dt){
                const bool jump=jumpQueued;
                jumpQueued=false;
                player.step(playerInput(jump),yaw,dt);
                world.step(dt);
                const float speed=horizontalLength(player.state.velocity);
                if(player.state.grounded && speed>0.1f)stepsPhase+=speed*dt*2.2f;
            });
            updateAvatar();
            syncPhysicsObjects();
            const auto elapsed=std::chrono::duration<double>(now-fpsWindow).count();
            ++frames;
            if(elapsed>=0.5) {
                fps=float(double(frames)/elapsed);
                fpsWindow=now;
                frames=0;
                std::wostringstream title;
                title<<std::fixed<<std::setprecision(1)<<L"Tramaxe Engine | "<<fps<<L" FPS"
                     <<L" | XYZ "<<player.state.position.x<<L", "<<player.state.position.y
                     <<L", "<<player.state.position.z;
                window.setTitle(title.str());
            }
            RenderOptions opts;
            opts.timeSeconds=seconds;
            opts.gridFocus=player.state.position;
            opts.vsync=vsync;
            opts.showHud=showHud;
            {
                std::wostringstream xyz,speed;
                xyz<<std::fixed<<std::setprecision(2)<<L"XYZ (metres) : "
                   <<player.state.position.x<<L" / "<<player.state.position.y
                   <<L" / "<<player.state.position.z;
                speed<<std::fixed<<std::setprecision(1)<<L"FPS "<<fps
                     <<L"   Vitesse "<<horizontalLength(player.state.velocity)<<L" m/s"
                     <<L"  Contact "<<(player.state.grounded?L"sol":L"air");
                opts.hudLines={L"Tramaxe Engine 0.1 | Laboratoire Tron",xyz.str(),speed.str(),
                    L"ZQSD/WASD deplacement | Souris vue | E capture",
                    L"Espace saut | Maj sprint | B cube | N sphere | C vider",
                    L"F2 jambes | F3 3e personne | F4 camera frontale | F5 VSync"};
            }
            const Camera main=makeMainCamera();
            const Camera inset=makeInsetCamera();
            renderer.render(scene,main,opts,showInset?&inset:nullptr);
        }
        return 0;
    }
};
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    try {Laboratory app;return app.run();}
    catch(const std::exception& e) {
        MessageBoxA(nullptr,e.what(),"Tramaxe Engine | Error",MB_OK|MB_ICONERROR);
        return 1;
    }
}
