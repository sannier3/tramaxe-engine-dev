# Tramaxe Engine 0.3

**Moteur 3D C++20 léger et natif Windows : physique, rendu Direct3D 11, boucle d'application, et à terme VR, interface 2D/3D et éditeur.**

Objectifs : peu de ressources, aucune dépendance tierce (seulement les bibliothèques système de Windows), une technique de rendu adaptée à chaque forme, et des modules indépendants pour n'embarquer que ce qu'on utilise.

Prérequis : Visual Studio 2022 (« Développement Desktop en C++ »), Windows 10/11 SDK, CMake 3.21+.

## Démarrage rapide

```powershell
.\build-windows.bat
.\build\Release\TronLab.exe
```

Le script configure, compile et lance les tests.

## Écrire une application

```cpp
#include <tramaxe/Tramaxe.hpp>
#include <windows.h>

class MonJeu : public tramaxe::Application {
    tramaxe::PhysicsWorld physics;

    void onStart() override {
        scene().create({});                 // un cube
        mainCamera.eye = {0, 2, -5};
    }
    void onFixedUpdate(float dt) override { physics.step(dt); }   // pas fixe, 120 Hz par défaut
    void onUpdate(float dt) override {                            // une fois par image
        if(window().keyPressed(VK_ESCAPE)) quit();
    }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    MonJeu jeu;
    return tramaxe::runGuarded(jeu);
}
```

`Application` possède la fenêtre, le rendu, la scène principale et la boucle :

| Point d'entrée | Appel |
|---|---|
| `onStart()` | une fois, fenêtre et GPU prêts |
| `onFixedUpdate(dt)` | 0..N fois par image, `dt` exactement égal au pas fixe |
| `onUpdate(dt)` | une fois par image, `dt` variable |
| `onRender()` | par défaut : `scene()` avec `mainCamera`, `insetCamera`, `renderOptions` |
| `onResize(w, h)`, `onShutdown()` | redimensionnement, fermeture |

Deux modes de boucle via `AppConfig::mode` :

- **`LoopMode::Continuous`** (jeux, simulations) : mise à jour et rendu à chaque image.
- **`LoopMode::OnDemand`** (outils, logiciels simples) : le programme dort jusqu'à un événement ou `requestRedraw()`. Mesuré à **~0,3 % d'un cœur** au repos.

Les entrées souris passent par **Raw Input** : les mouvements ne dépendent ni de l'accélération Windows ni du nombre d'images par seconde. La capture de la souris au clic est optionnelle (`WindowConfig::captureMouseOnClick`).

## Modules

| Cible CMake | Contenu | Plateforme |
|---|---|---|
| `Tramaxe::Core` | maths (`Vec3`, `Quat`, `Transform`), temps (`FixedStepper`) | portable |
| `Tramaxe::Scene` | entités, matériaux, caméras | portable |
| `Tramaxe::Physics` | corps rigides, contacts, contrôleur de personnage | portable |
| `Tramaxe::Platform` | fenêtre Win32, clavier, souris Raw Input | Windows |
| `Tramaxe::Render` | Direct3D 11 : HDR, ombres, instancing, imposteurs, grille procédurale, caméra incrustée, HUD | Windows |
| `Tramaxe::App` | `Application`, boucle, modes, statistiques d'image | Windows |
| `Tramaxe::Engine` | tout ce qui est disponible + `<tramaxe/Tramaxe.hpp>` | — |

Un outil de simulation ou de benchmark sans fenêtre peut se limiter à `Tramaxe::Physics`, qui compile aussi sous Linux.

## Rendu

- **Instancing** : tous les cubes en un appel de rendu, toutes les sphères en un autre, quel que soit leur nombre.
- **Technique adaptée à la forme** : les sphères sont des **imposteurs** par défaut. Chacune est un quad de 2 triangles lancé en rayon dans le pixel shader, avec une silhouette et une profondeur exactes à toute distance (contre 576 triangles pour un maillage). `RenderOptions::spheres = SphereTechnique::Mesh` force le maillage ; les sphères déformées (échelle non uniforme) l'utilisent toujours.
- **Élimination hors champ** (frustum culling) par vue, y compris pour les ombres.
- **HDR linéaire** (R16G16B16A16) puis tonemapping *Khronos PBR Neutral* vers un tampon sRGB. Les couleurs des matériaux sont saisies en sRGB.
- **Soleil + ambiance ciel/sol + ombres** : shadow map 2048² stabilisée au texel, filtrage PCF 3×3. Réglages dans `RenderOptions::lighting` et `RenderOptions::shadows`.
- **Swap chain flip model**, avec rendu sans VSync et sans blocage (*tearing*) quand le système le permet.
- **Statistiques** par image via `Renderer::stats()` : appels de rendu, instances, imposteurs, objets éliminés, triangles, temps CPU de préparation, d'envoi et de `Present`.
- Couche de debug D3D11 activable avec `-DTRAMAXE_D3D_DEBUG=ON`.

## Performances mesurées

`RenderStress.exe --bench 5 --count N` (1 280 × 720, sans VSync, 1 s de chauffe puis 5 s de mesure). Ryzen 7 3800X + RTX 3060 Ti, Windows 11, 7 décembre 2026 :

| Objets | Sphères | Ombres | FPS moyen | ms/image | Préparation CPU | Appels |
|---:|---|---|---:|---:|---:|---:|
| 10 000 | imposteurs | oui | 822 | 1,22 | 0,60 ms | 6 |
| 100 000 | imposteurs | oui | 116 | 8,65 | 5,52 ms | 6 |
| 100 000 | maillages | oui | 117 | 8,56 | 5,46 ms | 6 |
| 100 000 | imposteurs | non | 125 | 8,02 | 4,90 ms | 4 |

Au-delà de quelques dizaines de milliers d'objets, le goulot est le **CPU** (préparation des instances sur un seul cœur) et non le GPU : `Present` attend moins de 0,4 ms. La prochaine étape de performance est de répartir cette préparation sur plusieurs cœurs.

Lancer `RenderStress.exe --bench 5 --count 10000 --csv resultats.csv` pour comparer une autre machine. Options : `--mesh-spheres`, `--no-shadows`, `--vsync`.

## Utiliser le moteur depuis un autre projet

```powershell
cmake --install .\build --config Release --prefix "C:\Tramaxe"
```

```cmake
find_package(Tramaxe 0.3 CONFIG REQUIRED)
add_executable(MonJeu WIN32 main.cpp)
target_link_libraries(MonJeu PRIVATE Tramaxe::Engine)
```

Configurer avec `-DCMAKE_PREFIX_PATH="C:\Tramaxe"`, ou utiliser `add_subdirectory(tramaxe-engine-dev)` sans installation. Voir `samples/ExternalConsumer`.

## Exemples

| Exemple | Ce qu'il montre |
|---|---|
| `samples/Minimal` | la plus petite application : un cube qui tombe |
| `samples/TronLab` | personnage, saut, sprint, 1re/3e personne, objets physiques, caméra incrustée |
| `samples/RenderStress` | des milliers d'objets animés et un mode benchmark CSV |
| `samples/ExternalConsumer` | projet externe via `find_package`, en mode `OnDemand` |

Contrôles de RenderStress : clic + souris pour la vue, `ZQSD`/`WASD` pour voler, `Maj` rapide, `Espace`/`Ctrl` monter/descendre, `+`/`-` doubler ou diviser le nombre d'objets, `F5` VSync, `F6` imposteurs/maillages, `F7` ombres, `P` pause.

Contrôles de TronLab : `ZQSD`/`WASD` déplacement, souris pour la vue (clic ou `E` pour la capturer), `Espace` saut, `Maj` sprint, `B` cube, `N` sphère, `C` vider, `F1` HUD, `F2` jambes, `F3` 1re/3e personne, `F4` caméra frontale, `F5` VSync, `R` réinitialiser, `Échap` libérer la souris puis quitter.

## Structure

```text
engine/
  core/      include/tramaxe/core/       Math, Time
  scene/     include/tramaxe/scene/      Scene, Camera
  physics/   include/tramaxe/physics/    Physics
  platform/  include/tramaxe/platform/   Window (Win32)
  render/    include/tramaxe/render/     Renderer (D3D11), shaders HLSL
  app/       include/tramaxe/app/        Application
  include/tramaxe/Tramaxe.hpp            en-tête global
samples/     Minimal, TronLab, RenderStress, ExternalConsumer
tests/       tests C++ et compilation HLSL
```

## État et limites

Compilation validée avec MSVC 2022 (x64, Release, zéro avertissement en `/W4`), tests C++ et HLSL réussis, exemples lancés sous Windows 11. Le noyau portable compile aussi sous Linux.

- **Physique** : sphères et boîtes alignées sur les axes, impulsions linéaires, solveur en O(n²), adapté à quelques dizaines d'objets. Pas encore de rotation des collisions, de manifolds de contact ni de broadphase.
- **Rendu** : boîtes et sphères uniquement (pas encore de maillages importés ni de textures), un seul soleil, pas d'anticrénelage ni de PBR complet. Le HUD utilise Direct2D et sera remplacé par une interface rendue par le moteur, compatible VR.
- **Pas encore** : audio, VR/OpenXR, interface 2D/3D, sérialisation, éditeur.

## Feuille de route

| Étape | Contenu |
|---|---|
| **M1** ✔ | Modules, `Application`, modes Continuous/OnDemand, Raw Input |
| **M2** ✔ | Rendu : flip model, HDR + tonemapping, soleil et ombres, instancing, imposteurs, culling, statistiques |
| M3 UI | rendu 2D, polices, widgets, panneaux 3D, profileur intégré |
| M4 Physique | contacts convexes, manifolds, sommeil, raycast, collisions du personnage |
| M5 Audio | XAudio2, son spatialisé |
| M6 VR | OpenXR sur D3D11, deux yeux, contrôleurs, UI pointée |
| M7 Éditeur | sérialisation de scènes, éditeur construit avec le moteur |
| M8 Mondes | terrain, végétation, eau |

## Licence

MIT. Voir `LICENSE`.
