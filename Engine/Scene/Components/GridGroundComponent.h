#pragma once

#include "Assets/DMeshFormat.h"
#include "Scene/Component.h"
#include "Scene/Serialization/ComponentXml.h"

#include <glm/glm.hpp>
#include <cstdint>
#include <functional>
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
    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override
    {
        properties.push_back({ "Tile size", ComponentEditorPropertyType::Float,
                               &tileSize, 0.05f, 0.01f, 1000.0f, true });
        properties.push_back({ "Wall height", ComponentEditorPropertyType::Float,
                               &wallHeight, 0.05f, 0.01f, 1000.0f, true });
        properties.push_back({ "Seed", ComponentEditorPropertyType::UnsignedInteger, &seed });
        properties.push_back({ "Floor", ComponentEditorPropertyType::Color3, &floorColor });
        properties.push_back({ "Ceiling", ComponentEditorPropertyType::Color3, &ceilingColor });
        properties.push_back({ "Walls", ComponentEditorPropertyType::Color3, &wallColor });
    }

    bool GenerateMesh(DMesh::CPUAsset& outAsset, std::string* outError = nullptr,
                      const std::function<bool()>& cancelled = {}) const;
};
