#include "TerrainColliderComponent.h"

#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/SceneObject.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace
{
    bool Finite(const glm::vec3& v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

    bool IntersectTriangle(const glm::vec3& origin, const glm::vec3& direction,
                           const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                           float maxDistance, float& distance)
    {
        const glm::vec3 e1 = b - a, e2 = c - a;
        const glm::vec3 p = glm::cross(direction, e2);
        const float determinant = glm::dot(e1, p);
        const float tolerance = 1e-7f * glm::length(e1) * glm::length(e2) * glm::length(direction);
        if (std::abs(determinant) <= tolerance)
            return false;
        const float inverse = 1.0f / determinant;
        const glm::vec3 offset = origin - a;
        const float u = glm::dot(offset, p) * inverse;
        const glm::vec3 q = glm::cross(offset, e1);
        const float v = glm::dot(direction, q) * inverse;
        const float t = glm::dot(e2, q) * inverse;
        constexpr float edgeTolerance = 1e-6f;
        if (u < -edgeTolerance || v < -edgeTolerance || u + v > 1.0f + edgeTolerance ||
            t < 0 || t > maxDistance)
            return false;
        distance = t;
        return true;
    }
}

bool TerrainColliderComponent::Serialize(XmlNode& node) const
{
    node.SetAttribute("blocksPlayer", blocksPlayer ? "true" : "false");
    node.SetAttribute("blocksLineOfSight", blocksLineOfSight ? "true" : "false");
    return true;
}

bool TerrainColliderComponent::Deserialize(const XmlNode& node, std::string* outError)
{
    return ComponentXml::ParseBool(node, "blocksPlayer", blocksPlayer, outError) &&
           ComponentXml::ParseBool(node, "blocksLineOfSight", blocksLineOfSight, outError);
}

bool TerrainColliderComponent::Validate(std::string* outError) const
{
    const SceneObject* object = GetOwner();
    const auto* terrain = object ? object->GetComponent<TerrainComponent>() : nullptr;
    const auto* transform = object ? object->GetComponent<TransformComponent>() : nullptr;
    std::array<glm::vec3, 4> cell;
    if (!terrain || !transform || !terrain->GetCellVertices(0, 0, cell))
    {
        if (outError) *outError = "TerrainCollider requires a valid Terrain and Transform on the same object.";
        return false;
    }
    if (!Finite(transform->Position) || !Finite(transform->Rotation) || !Finite(transform->Scale) ||
        std::abs(transform->Scale.x) < 1e-6f || std::abs(transform->Scale.y) < 1e-6f ||
        std::abs(transform->Scale.z) < 1e-6f)
    {
        if (outError) *outError = "TerrainCollider requires a finite, nonzero transform scale.";
        return false;
    }
    return true;
}

bool TerrainColliderComponent::IntersectsRay(const glm::vec3& origin, const glm::vec3& direction,
                                             float maxDistance, float& outDistance) const
{
    if (!Validate() || !Finite(origin) || !Finite(direction) ||
        !std::isfinite(maxDistance) || maxDistance < 0 || glm::dot(direction, direction) <= 1e-20f)
        return false;
    const auto* terrain = GetOwner()->GetComponent<TerrainComponent>();
    const auto* transform = GetOwner()->GetComponent<TransformComponent>();
    const glm::mat4 inverse = glm::inverse(transform->GetTransform());
    const glm::vec3 localOrigin(inverse * glm::vec4(origin, 1));
    const glm::vec3 localDirection(inverse * glm::vec4(direction, 0));
    if (!Finite(localOrigin) || !Finite(localDirection))
        return false;

    const float half = terrain->size * 0.5f;
    float enter = 0, exit = maxDistance;
    for (int axis : {0, 2})
    {
        if (localDirection[axis] == 0)
        {
            if (localOrigin[axis] < -half || localOrigin[axis] > half)
                return false;
            continue;
        }
        float a = (-half - localOrigin[axis]) / localDirection[axis];
        float b = (half - localOrigin[axis]) / localDirection[axis];
        if (a > b) std::swap(a, b);
        enter = std::max(enter, a);
        exit = std::min(exit, b);
        if (enter > exit)
            return false;
    }

    const glm::vec3 entry = localOrigin + localDirection * enter;
    float height;
    glm::vec3 normal;
    if (terrain->Sample(glm::clamp(entry.x, -half, half), glm::clamp(entry.z, -half, half), height, normal) &&
        entry.y <= height)
    {
        outDistance = enter;
        return true;
    }

    // Visit terrain cells in ray order instead of sampling, so narrow ridges are not skipped.
    const int count = terrain->GridResolution();
    const float cellSize = terrain->size / count;
    auto cellIndex = [count, half, cellSize](float position, float direction) {
        const float grid = (position + half) / cellSize;
        int index = std::clamp(static_cast<int>(std::floor(grid)), 0, count - 1);
        if (direction < 0 && index > 0 && grid == static_cast<float>(index))
            --index;
        return index;
    };
    int x = cellIndex(entry.x, localDirection.x), z = cellIndex(entry.z, localDirection.z);
    const int xStep = localDirection.x > 0 ? 1 : localDirection.x < 0 ? -1 : 0;
    const int zStep = localDirection.z > 0 ? 1 : localDirection.z < 0 ? -1 : 0;
    const float infinity = std::numeric_limits<float>::infinity();
    const float xDelta = xStep ? cellSize / std::abs(localDirection.x) : infinity;
    const float zDelta = zStep ? cellSize / std::abs(localDirection.z) : infinity;
    float nextX = xStep ? (-half + (x + (xStep > 0 ? 1 : 0)) * cellSize - localOrigin.x) /
                          localDirection.x : infinity;
    float nextZ = zStep ? (-half + (z + (zStep > 0 ? 1 : 0)) * cellSize - localOrigin.z) /
                          localDirection.z : infinity;
    float nearest = infinity;
    while (x >= 0 && x < count && z >= 0 && z < count)
    {
        std::array<glm::vec3, 4> v;
        if (!terrain->GetCellVertices(x, z, v))
            return false;
        float hit;
        if (IntersectTriangle(localOrigin, localDirection, v[0], v[2], v[1], maxDistance, hit) &&
            hit >= enter - 1e-5f && hit <= exit + 1e-5f)
            nearest = std::min(nearest, hit);
        if (IntersectTriangle(localOrigin, localDirection, v[0], v[3], v[2], maxDistance, hit) &&
            hit >= enter - 1e-5f && hit <= exit + 1e-5f)
            nearest = std::min(nearest, hit);

        const float boundary = std::min(nextX, nextZ);
        if (std::isfinite(nearest) && nearest <= boundary + 1e-5f)
        {
            outDistance = nearest;
            return true;
        }
        if (boundary > exit || !std::isfinite(boundary))
            break;
        if (nextX <= boundary) { x += xStep; nextX += xDelta; }
        if (nextZ <= boundary) { z += zStep; nextZ += zDelta; }
    }
    return false;
}
