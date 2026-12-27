#pragma once

#include "ColliderComponent.h"

class TerrainColliderComponent : public ColliderComponent
{
public:
    TerrainColliderComponent() { blocksLineOfSight = true; }

    const char* SerializationType() const override { return "TerrainCollider"; }
    bool Serialize(XmlNode& node) const override;
    bool Deserialize(const XmlNode& node, std::string* outError) override;

    bool Validate(std::string* outError = nullptr) const;
    bool IntersectsRay(const glm::vec3& origin, const glm::vec3& direction,
                       float maxDistance, float& outDistance) const override;
};
