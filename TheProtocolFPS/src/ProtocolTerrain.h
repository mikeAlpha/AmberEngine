#pragma once

#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Physics/TerrainColliderComponent.h"

namespace Protocol
{
    struct TerrainSurface
    {
        const TerrainComponent* terrain = nullptr;
        const TransformComponent* transform = nullptr;
        const TerrainColliderComponent* collider = nullptr;

        bool Sample(float x, float z, float& height, glm::vec3& normal) const;
    };

    void ApplyGravity(glm::vec3& position, float& velocity, float dt,
                      const TerrainSurface& terrain);
}
