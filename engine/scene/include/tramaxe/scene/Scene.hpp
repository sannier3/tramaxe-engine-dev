#pragma once

#include <tramaxe/core/Math.hpp>
#include <cstdint>
#include <vector>

namespace tramaxe {

using EntityId = std::uint32_t;
inline constexpr EntityId invalidEntity = 0;

enum class Primitive : std::uint8_t { Box, Sphere };

enum class ViewMask : std::uint8_t { Main = 1, Inset = 2, Both = 3 };

struct Material {
    Vec3 color{0.12f,0.70f,0.90f};
    float emission = 0.15f;
};

struct EntityDef {
    Primitive primitive = Primitive::Box;
    Transform transform{};
    Material material{};
    ViewMask visibility = ViewMask::Both;
};

struct Entity {
    EntityId id = invalidEntity;
    EntityDef definition{};
};

class Scene {
public:
    EntityId create(const EntityDef& definition);
    bool destroy(EntityId id);
    Entity* get(EntityId id);
    const Entity* get(EntityId id) const;
    void clear();
    [[nodiscard]] const std::vector<Entity>& entities() const { return entities_; }
private:
    std::vector<Entity> entities_;
    EntityId nextId_ = 1;
};

} // namespace tramaxe
