#pragma once

#include "Assets/DMeshFormat.h"
#include "Physics/ColliderComponent.h"
#include "Scene/Component.h"

#include <cstdint>
#include <functional>
#include <array>

class TerrainComponent : public Component
{
public:
    struct VegetationInstances
    {
        std::vector<glm::vec3> trees;
        std::vector<glm::vec3> grass;
        std::vector<AABB> treeBounds;
    };
    float size = 60.0f;
    int subdivisions = 30;
    int chunks = 1;
    float viewDistance = 192.0f;
    float height = 0.8f;
    float frequency = 0.035f;
    float climb = 12.0f;
    bool mountains = false;
    float roadWidth = 6.0f;
    float snowLine = 0.65f;
    float erosion = 0.25f;
    uint32_t seed = 42;
    int trees = 18;
    int vegetation = 70;

    const char* SerializationType() const override { return "Terrain"; }
    bool Serialize(XmlNode& node) const override;
    bool Deserialize(const XmlNode& node, std::string* error) override;
    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override;

    bool GenerateMesh(DMesh::CPUAsset& asset, bool decorations = true,
                      std::string* error = nullptr,
                      const std::function<bool()>& cancelled = {}) const;
    bool GenerateChunk(int chunkX, int chunkZ, DMesh::CPUAsset& asset, bool decorations = true,
                       std::string* error = nullptr,
                       const std::function<bool()>& cancelled = {}) const;
    bool GenerateChunkVegetation(int chunkX, int chunkZ, VegetationInstances& out,
                                 std::string* error = nullptr,
                                 const std::function<bool()>& cancelled = {}) const;
    static void GenerateVegetationMeshes(bool mountains, DMesh::CPUAsset& tree, DMesh::CPUAsset& grass);
    bool Sample(float x, float z, float& outHeight, glm::vec3& outNormal) const;
    bool GetCellVertices(int x, int z, std::array<glm::vec3, 4>& vertices) const;
    std::vector<AABB> TreeBounds() const;
    std::vector<AABB> ChunkTreeBounds(int chunkX, int chunkZ) const;
    int GridResolution() const { return subdivisions * chunks; }

private:
    bool Valid(std::string* error) const;
    float VertexHeight(float x, float z) const;
    float MountainHeight(float x, float z) const;
    float RoadDistance(float x, float z) const;
    bool SuitableDecoration(float x, float z, float y, const glm::vec3& normal) const;
    glm::vec3 GroundColor(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) const;
    glm::vec2 DecorationPosition(int index, uint32_t salt, int chunkX, int chunkZ) const;
};
