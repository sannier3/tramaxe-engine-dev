#pragma once
#include <tramaxe/core/Math.hpp>
namespace tramaxe {
struct Camera {
    Vec3 eye{0.0f,2.0f,-5.0f};
    Vec3 target{0.0f,1.0f,0.0f};
    float fovYRadians = pi/3.0f;
    float nearPlane = 0.05f;
    float farPlane = 2000.0f;
};
}
