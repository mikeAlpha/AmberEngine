#pragma once

#include "Assets/DMeshFormat.h"
#include "Scene/Component.h"
#include "Scene/Serialization/ComponentXml.h"

#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

class GridGroundComponent : public Component
{
public:
    std::vector<std::string> cells;
    float tileSize = 6.0f;
    float wallHeight = 4.2f;
    uint32_t seed = 9001;
    glm::vec3 floorColor{ 0.14f, 0.135f, 0.155f };
    glm::vec3 ceilingColor{ 0.11f, 0.105f, 0.125f };
    glm::vec3 wallColor{ 0.21f, 0.19f, 0.205f };

    const char* SerializationType() const override { return "GridGround"; }
    bool Serialize(XmlNode& node) const override;
    bool Deserialize(const XmlNode& node, std::string* outError) override;

    bool GenerateMesh(DMesh::CPUAsset& outAsset, std::string* outError = nullptr) const;
};
