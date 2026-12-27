#pragma once

#include "Scene/Component.h"
#include "Scene/Serialization/ComponentXml.h"

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <string>

enum class ColliderShape
{
    AABB,
    MeshFootprint
};

struct AABB
{
    glm::vec3 min{ 0.0f };
    glm::vec3 max{ 0.0f };

    bool ContainsXZ(const glm::vec3& p, float radius = 0.0f) const
    {
        return p.x + radius > min.x && p.x - radius < max.x &&
               p.z + radius > min.z && p.z - radius < max.z;
    }

    bool IntersectsCircleXZ(const glm::vec3& p, float radius) const
    {
        float cx = glm::clamp(p.x, min.x, max.x);
        float cz = glm::clamp(p.z, min.z, max.z);
        float dx = p.x - cx;
        float dz = p.z - cz;
        return (dx * dx + dz * dz) < (radius * radius);
    }

    bool IntersectsRay(const glm::vec3& origin, const glm::vec3& direction,
                       float maxDistance, float& outDistance) const
    {
        float tMin = 0.0f;
        float tMax = maxDistance;

        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::fabs(direction[axis]) < 1e-6f)
            {
                if (origin[axis] < min[axis] || origin[axis] > max[axis])
                    return false;
                continue;
            }

            float inverseDirection = 1.0f / direction[axis];
            float nearDistance = (min[axis] - origin[axis]) * inverseDirection;
            float farDistance = (max[axis] - origin[axis]) * inverseDirection;
            if (nearDistance > farDistance)
                std::swap(nearDistance, farDistance);

            tMin = glm::max(tMin, nearDistance);
            tMax = glm::min(tMax, farDistance);
            if (tMin > tMax)
                return false;
        }

        outDistance = tMin;
        return true;
    }
};

class ColliderComponent : public Component
{
public:
    AABB bounds;
    ColliderShape shape = ColliderShape::AABB;
    bool blocksPlayer = true;
    bool blocksLineOfSight = false;

    // The base implementation tests bounds; mesh-footprint callers must test their mesh.
    virtual bool IntersectsRay(const glm::vec3& origin, const glm::vec3& direction,
                               float maxDistance, float& outDistance) const
    {
        return bounds.IntersectsRay(origin, direction, maxDistance, outDistance);
    }

    const char* SerializationType() const override { return "Collider"; }

    bool Serialize(XmlNode& node) const override
    {
        node.SetAttribute("min", ComponentXml::FormatVec3(bounds.min));
        node.SetAttribute("max", ComponentXml::FormatVec3(bounds.max));
        node.SetAttribute("shape", shape == ColliderShape::MeshFootprint ? "meshFootprint" : "aabb");
        node.SetAttribute("blocksPlayer", blocksPlayer ? "true" : "false");
        node.SetAttribute("blocksLineOfSight", blocksLineOfSight ? "true" : "false");
        return true;
    }

    bool Deserialize(const XmlNode& node, std::string* outError) override
    {
        const std::string shapeName = node.GetAttribute("shape", "aabb");
        if (shapeName == "aabb")
            shape = ColliderShape::AABB;
        else if (shapeName == "meshFootprint")
            shape = ColliderShape::MeshFootprint;
        else
        {
            if (outError) *outError = "Unknown collider shape '" + shapeName + "'.";
            return false;
        }

        return ComponentXml::ParseVec3(node, "min", bounds.min, outError) &&
               ComponentXml::ParseVec3(node, "max", bounds.max, outError) &&
               ComponentXml::ParseBool(node, "blocksPlayer", blocksPlayer, outError) &&
               ComponentXml::ParseBool(node, "blocksLineOfSight", blocksLineOfSight, outError);
    }
};
