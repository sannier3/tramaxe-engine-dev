// Built outside the engine tree: find_package(Tramaxe) + Tramaxe::Engine.
#include <tramaxe/Tramaxe.hpp>
#include <windows.h>

class ExternalApp : public tramaxe::Application {
public:
    ExternalApp() : Application({.window = {L"Tramaxe Engine - application externe", 1024, 720},
                                 .mode = tramaxe::LoopMode::OnDemand}) {}
private:
    void onStart() override {
        tramaxe::EntityDef box;
        box.transform.position = {0, 1, 6};
        box.material = {{0.3f, 0.9f, 0.7f}, 0.25f};
        scene().create(box);
        mainCamera.eye = {0, 2, -6};
        mainCamera.target = {0, 1, 6};
        renderOptions.hudLines = {L"Application externe liee au moteur",
                                  L"Mode OnDemand : rendu seulement sur evenement",
                                  L"Echap : fermer"};
    }
    void onUpdate(float) override {
        if(window().keyPressed(VK_ESCAPE)) quit();
    }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    ExternalApp app;
    return tramaxe::runGuarded(app);
}
