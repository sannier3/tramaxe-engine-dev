#pragma once

#include <algorithm>
#include <cmath>

namespace tramaxe {

inline constexpr float pi = 3.14159265358979323846f;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    constexpr Vec3() = default;
    constexpr Vec3(float px, float py, float pz) : x(px), y(py), z(pz) {}
    [[nodiscard]] constexpr Vec3 operator-() const { return {-x,-y,-z}; }
    [[nodiscard]] constexpr Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
    [[nodiscard]] constexpr Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
    [[nodiscard]] constexpr Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
    [[nodiscard]] constexpr Vec3 operator/(float s) const { return {x/s,y/s,z/s}; }
    constexpr Vec3& operator+=(Vec3 b) { x+=b.x;y+=b.y;z+=b.z;return *this; }
    constexpr Vec3& operator-=(Vec3 b) { x-=b.x;y-=b.y;z-=b.z;return *this; }
    constexpr Vec3& operator*=(float s) { x*=s;y*=s;z*=s;return *this; }
};

inline constexpr Vec3 operator*(float s, Vec3 v) { return v*s; }
inline constexpr float dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
inline float length(Vec3 v) { return std::sqrt(dot(v,v)); }
inline float horizontalLength(Vec3 v) { return std::sqrt(v.x*v.x+v.z*v.z); }
inline Vec3 normalized(Vec3 v, Vec3 fallback = {0,1,0}) {
    const float l = length(v);
    return l > 1e-8f ? v/l : fallback;
}
inline constexpr Vec3 clamp(Vec3 v, Vec3 a, Vec3 b) {
    return {std::clamp(v.x,a.x,b.x),std::clamp(v.y,a.y,b.y),std::clamp(v.z,a.z,b.z)};
}
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b-a)*t; }

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    static Quat axisAngle(Vec3 axis, float angleRadians) {
        axis=normalized(axis);
        const float h=angleRadians*0.5f;
        const float s=std::sin(h);
        return {axis.x*s,axis.y*s,axis.z*s,std::cos(h)};
    }
    [[nodiscard]] Quat unit() const {
        const float norm=std::sqrt(x*x+y*y+z*z+w*w);
        if(norm<1e-8f) return {};
        return {x/norm,y/norm,z/norm,w/norm};
    }
    [[nodiscard]] Quat operator*(Quat b) const {
        return {w*b.x + x*b.w + y*b.z - z*b.y,
                w*b.y - x*b.z + y*b.w + z*b.x,
                w*b.z + x*b.y - y*b.x + z*b.w,
                w*b.w - x*b.x - y*b.y - z*b.z};
    }
    [[nodiscard]] Vec3 rotate(Vec3 v) const {
        const Quat q=unit();
        const Vec3 axis{q.x,q.y,q.z};
        const Vec3 t=2.0f*cross(axis,v);
        return v+q.w*t+cross(axis,t);
    }
};

struct Transform {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0f,1.0f,1.0f};
};

} // namespace tramaxe
