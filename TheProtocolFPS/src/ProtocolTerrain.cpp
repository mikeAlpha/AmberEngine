#include "ProtocolTerrain.h"

#include <algorithm>

namespace Protocol
{
    bool TerrainSurface::Sample(float x, float z, float& height, glm::vec3& normal) const
    {
        if (!terrain || !transform || (collider && !collider->blocksPlayer))
            return false;
        const glm::vec3& scale = transform->Scale;
        const glm::vec3& origin = transform->Position;
        float localHeight;
        glm::vec3 localNormal;
        if (!terrain->Sample((x - origin.x) / scale.x, (z - origin.z) / scale.z,
                             localHeight, localNormal))
            return false;
        height = origin.y + localHeight * scale.y;
        normal = glm::normalize(localNormal / scale);
        return true;
    }

    void ApplyGravity(glm::vec3& position, float& velocity, float dt,
                      const TerrainSurface& terrain)
    {
        if (!terrain.terrain || dt <= 0)
            return;
        float ground;
        glm::vec3 normal;
        const bool hasGround = terrain.Sample(position.x, position.z, ground, normal);
        const float elapsed = std::max(0.0f, dt);
        const float nextY = position.y + velocity * elapsed - 4.905f * elapsed * elapsed;
        velocity -= 9.81f * elapsed;
        if (hasGround && nextY <= ground)
        {
            position.y = ground;
            velocity = 0;
        }
        else
            position.y = nextY;
    }
}
