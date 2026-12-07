#pragma once

#include <tramaxe/core/DenseIndex.hpp>
#include <tramaxe/core/Math.hpp>
#include <tramaxe/core/Time.hpp> // FixedStepper (kept for source compatibility)
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tramaxe {

using BodyId = std::uint32_t;
inline constexpr BodyId invalidBody = 0;

enum class ColliderShape : std::uint8_t { Sphere, Box };

// Physics v0.1: spheres and axis-aligned boxes, linear impulses only.
// A physics box is not rotated by its scene Transform.
struct BodyDef {
    ColliderShape shape = ColliderShape::Box;
    Vec3 position{0,2,0};
    Vec3 halfExtents{0.5f,0.5f,0.5f};
    float radius = 0.5f;
    float mass = 1.0f;             // kg; <=0 => static body
    float restitution = 0.18f;     // 0..1
    float friction = 0.65f;        // 0..1
    float linearDamping = 0.02f;   // s^-1
};

struct RigidBody {
    BodyId id = invalidBody;
    BodyDef definition{};
    Vec3 position{};
    Vec3 velocity{};
    Vec3 accumulatedForce{};
    float inverseMass = 0.0f;

    [[nodiscard]] bool isStatic() const { return inverseMass <= 0.0f; }
    [[nodiscard]] float mass() const { return isStatic() ? 0.0f : 1.0f/inverseMass; }
};

struct PhysicsStats {
    std::uint32_t candidatePairs = 0;
    std::uint32_t contactsResolved = 0;
    float maximumPenetration = 0.0f;
};

// Bodies are stored densely; createBody/destroyBody/get are O(1).
// Pointers returned by get() are invalidated by createBody() and destroyBody().
class PhysicsWorld {
public:
    BodyId createBody(const BodyDef& definition);
    bool destroyBody(BodyId id);
    [[nodiscard]] RigidBody* get(BodyId id);
    [[nodiscard]] const RigidBody* get(BodyId id) const;
    void addForce(BodyId id, Vec3 forceNewtons);
    void addImpulse(BodyId id, Vec3 impulseNewtonSeconds);
    void clear();
    void step(float dt);
    [[nodiscard]] const std::vector<RigidBody>& bodies() const { return bodies_; }
    [[nodiscard]] const PhysicsStats& stats() const { return stats_; }
    void setGravity(Vec3 gravity) { gravity_ = gravity; }
    [[nodiscard]] Vec3 gravity() const { return gravity_; }
    void setGroundEnabled(bool enabled) { groundEnabled_ = enabled; }
    void setSolverIterations(int iterations);

private:
    std::vector<RigidBody> bodies_;
    DenseIndex index_;
    BodyId nextId_ = 1;
    Vec3 gravity_{0.0f,-9.81f,0.0f};
    bool groundEnabled_ = true;
    int iterations_ = 8;
    PhysicsStats stats_{};
};

struct CharacterInput {
    float forward = 0.0f;
    float strafe = 0.0f;
    bool sprint = false;
    bool jumpPressed = false; // edge trigger
};

struct CharacterConfig {
    float bodyMass = 80.0f;
    float bodyHeight = 1.80f;
    float capsuleRadius = 0.32f; // reserved for future obstacle collisions
    float eyeHeight = 1.65f;
    float walkSpeed = 4.7f;
    float runSpeed = 7.7f;
    float jumpSpeed = 5.5f;
    float acceleration = 22.0f;
    float brakeAcceleration = 17.0f;
    float airAcceleration = 5.0f;
    float gravity = 9.81f;
    float maxFallSpeed = 55.0f;
};

struct CharacterState {
    Vec3 position{}; // feet position, meters
    Vec3 velocity{};
    bool grounded = true;
};

class CharacterController {
public:
    CharacterConfig config{};
    CharacterState state{};
    void step(const CharacterInput& input, float yawRadians, float dt);
    void teleport(Vec3 feetPosition);
    [[nodiscard]] Vec3 eyePosition() const { return state.position + Vec3{0,config.eyeHeight,0}; }
};

} // namespace tramaxe
