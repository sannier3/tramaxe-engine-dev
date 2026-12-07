# Tramaxe Engine 0.1.0

**SDK 3D C++20 avec moteur physique expérimental, rendu Direct3D 11 et environnement Tron procédural.**

Projet complet avec sources, aucun asset externe, aucune dépendance tierce à télécharger. Visual Studio 2022 (Desktop development with C++) et Windows 10/11 SDK requis pour le backend graphique.

## Livrable

- Bibliothèque `Tramaxe::Core` : mathématiques, scènes, corps physiques, contrôleur joueur, pas fixe. **Portable** Windows/Linux.
- Bibliothèque `Tramaxe::D3D11` : fenêtre Win32, clavier/souris, rendu 3D de boîtes/sphères, grille procédurale lumineuse, caméra principale et caméra secondaire, HUD Direct2D. **Windows uniquement**.
- Cible `Tramaxe::SDK` : dépendance unique pour une application Windows qui utilise les deux bibliothèques.
- Exemple `MinimalSDK` : quelques dizaines de lignes pour créer une scène, simuler un cube et l'afficher.
- Exemple `TronLab` : personnage procédural, mouvements, sauts, deux caméras, objets physiques à créer, coordonnées X/Y/Z.
- Exemple `ExternalConsumer` : un projet **externe** utilisant `find_package(Tramaxe CONFIG REQUIRED)`.
- Tests C++ pour mathématiques et physique; test de compilation HLSL sous Windows.

## Compilation et utilisation immédiate (Windows)

1. Décompresser le dossier `tramaxe-engine-dev`.
2. Ouvrir PowerShell dans ce dossier.
3. Lancer `./build-windows.bat`.
4. Lancer `./build/Release/TronLab.exe` ou `./build/Release/MinimalSDK.exe`.

En commandes PowerShell :

```powershell
cd C:\Users\JBSAN\source\repos\tramaxe-engine-dev
.\build-windows.bat
.\build\Release\TronLab.exe
```

Le script configure, compile et exécute les tests. Si Visual Studio se trouve à une autre version, adapter le générateur CMake dans `build-windows.bat`.

## Contrôles de TronLab

| Touche | Action |
|---|---|
| `ZQSD` ou `WASD` | Se déplacer |
| Souris / clic gauche | Regarder / capturer la souris |
| `E` | Capturer ou libérer la souris |
| `Espace` | Sauter |
| `Maj` | Sprinter |
| `B` | Lancer un cube physique |
| `N` | Lancer une sphère physique |
| `C` | Supprimer les cubes et sphères |
| `F1` | Afficher/masquer le HUD |
| `F2` | Masquer les jambes en vue subjective |
| `F3` | Première/troisième personne |
| `F4` | Afficher/masquer la caméra frontale |
| `F5` | Activer/désactiver la VSync |
| `R` | Réinitialiser le joueur |
| `Échap` | Libérer la souris ou fermer |

## Installer comme SDK et l'importer dans un autre projet

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --install build --config Release --prefix "C:\TramaxeSDK"
```

Puis dans le **CMakeLists.txt d'un autre projet** :

```cmake
cmake_minimum_required(VERSION 3.21)
project(My3DApp LANGUAGES CXX)
find_package(Tramaxe 0.1 CONFIG REQUIRED)
add_executable(My3DApp WIN32 main.cpp)
target_link_libraries(My3DApp PRIVATE Tramaxe::SDK)
```

Configurer avec `-DCMAKE_PREFIX_PATH="C:\TramaxeSDK"` ou avec `-DTramaxe_DIR="C:\TramaxeSDK\lib\cmake\Tramaxe"`.

Autre possibilité pour un projet parent, sans installer :

```cmake
add_subdirectory(external/tramaxe-engine-dev)
target_link_libraries(My3DApp PRIVATE Tramaxe::SDK)
```

### Exemple d'utilisation de l'API physique

```cpp
#include <tramaxe/Tramaxe.hpp>

tramaxe::PhysicsWorld world;
tramaxe::BodyDef ball;
ball.shape = tramaxe::ColliderShape::Sphere;
ball.radius = 0.4f;
ball.mass = 2.0f;
ball.position = {0.0f, 4.0f, 0.0f};

const auto id = world.createBody(ball);
tramaxe::FixedStepper clock(1.0 / 120.0);
clock.tick(1.0 / 60.0, [&](float step) { world.step(step); });
const tramaxe::Vec3 p = world.get(id)->position;
```

`Vec3` exprime les positions en **mètres**, les masses en **kg**, les forces en **newtons** et les durées en **secondes**. L'axe `Y` est vertical.

## Structure du projet

```text
tramaxe-engine-dev/
  include/tramaxe/       En-têtes publics de l'API
  src/core/              Physique et scène
  src/platform/          Fenêtre et entrées Windows
  src/graphics/          Rendu D3D11 et HLSL
  examples/Minimal/      Démonstration minimale
  examples/TronLab/      Démonstration complète
  examples/ExternalConsumer/  Projet externe find_package
  tests/                 Tests unitaires + compilation HLSL
  cmake/                 Configuration exportée du package
  CMakeLists.txt
  build-windows.bat
  LICENSE
```

## Portée actuelle et limites techniques

Il s'agit d'un **SDK de démarrage fonctionnel**, pas d'un moteur de production équivalent à Unreal Engine.

- La physique inclut gravité, impulsions linéaires, frottement, restitution, collisions sphère-sphère, boîte-boîte **alignée sur les axes**, sphère-boîte et sol horizontal. Elle utilise un solveur simple en `O(n²)`; adaptée à des dizaines d'objets, **pas** à des milliers de contacts complexes.
- Les boîtes physiques ne tournent **pas**. Les rotations utilisées par le rendu n'affectent pas leur volume de collision. Pas encore de tenseur d'inertie, de contact manifold, de CCD, de véhicules ou de ragdoll.
- Le contrôleur joueur gère gravité, marche et saut sur un **plan horizontal**. Il ne résout pas encore les collisions du personnage avec les boîtes de la scène; le rayon de capsule est réservé pour cette extension.
- Le corps du mannequin est **animé**, pas articulé par un simulateur de corps rigides.
- Le backend supporte Windows + Direct3D 11. Vulkan, Direct3D 12, Linux graphique et **OpenXR / VR** ne sont **pas** encore intégrés.
- Le rendu repose sur des formes procédurales, avec éclairage simple, émission colorée et grille Tron. Pas de PBR, d'ombres temps réel, de textures importées, d'ECS, de chargement GLTF ou de terrain.
- Compilation validée avec Visual Studio 2022 (MSVC, x64, Release, zéro avertissement en /W4) : tests C++ et HLSL réussis, TronLab et MinimalSDK démarrent sur Windows 11. Le Core reste compilable sous Linux.

## Évolutions structurantes recommandées

1. AABB dynamic broadphase, orientation des boîtes / contacts multi-points, pas fixe et contact persistence.
2. Interactions et couches de collision du joueur, raycasting et sérialisation des scènes.
3. Backend abstrait RHI, outils GPU et rendu PBR.
4. Runtime OpenXR avec deux vues, motion controllers et simulation adaptée à 90 Hz.
5. Audio, éditeur et gestion du contenu.

## Licence

MIT. Voir `LICENSE`.
