// Minimal Tramaxe application: a box falls under gravity and bounces on the ground.
#include <tramaxe/Tramaxe.hpp>
#include <windows.h>

using namespace tramaxe;

class Minimal : public Application {
public:
    Minimal() : Application({.window = {L"Tramaxe Engine | Minimal", 1000, 650}}) {}

private:
    PhysicsWorld physics;
    EntityId box = invalidEntity;
    BodyId body = invalidBody;

    void onStart() override {
        EntityDef def;
        def.transform.position = {0, 1.5f, 6};
        def.transform.scale = {1.5f, 1.5f, 1.5f};
        def.material = {{0.10f, 0.65f, 0.92f}, 0.35f};
        box = scene().create(def);

        BodyDef physicsBody;
        physicsBody.position = def.transform.position;
        physicsBody.halfExtents = def.transform.scale * 0.5f;
        physicsBody.restitution = 0.45f;
        body = physics.createBody(physicsBody);

        mainCamera.eye = {0, 3, -10};
        mainCamera.target = {0, 1, 6};
        renderOptions.hudLines = {L"Tramaxe Engine - exemple minimal",
                                  L"Cube dynamique sous gravite (9.81 m/s2)",
                                  L"Echap : quitter"};
    }

    void onFixedUpdate(float dt) override { physics.step(dt); }

    void onUpdate(float) override {
        if(window().keyPressed(VK_ESCAPE)) quit();
        if(auto* entity = scene().get(box)) {
            entity->definition.transform.position = physics.get(body)->position;
            entity->definition.transform.rotation = Quat::axisAngle({0, 1, 0}, float(time()) * 0.4f);
        }
    }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    Minimal app;
    return runGuarded(app);
}
