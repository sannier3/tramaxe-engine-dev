#pragma once
// Umbrella header. Prefer the module headers (<tramaxe/core/Math.hpp>, ...) in libraries
// that only need part of the engine.
#include <tramaxe/core/Math.hpp>
#include <tramaxe/core/Time.hpp>
#include <tramaxe/scene/Camera.hpp>
#include <tramaxe/scene/Scene.hpp>
#include <tramaxe/physics/Physics.hpp>
#if defined(_WIN32)
#include <tramaxe/platform/Window.hpp>
#include <tramaxe/render/Renderer.hpp>
#include <tramaxe/app/Application.hpp>
#endif
