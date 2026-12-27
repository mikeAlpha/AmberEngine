#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

class Scene;
class TerrainComponent;
struct AABB;

class NavigationMesh
{
public:
    bool Build(const Scene& scene, std::string* outError = nullptr);
    bool BuildTerrainChunk(const TerrainComponent& terrain, const glm::mat4& transform,
                           int chunkX, int chunkZ, std::string* outError = nullptr);
    bool Combine(const std::vector<const NavigationMesh*>& meshes,
                 const std::function<bool()>& cancelled = {});
    // Samples the highest surface per cell and expands blockers by the agent radius.
    // Obstacles up to 0.15 units above the sampled ground are treated as steps.
    bool CarveObstacles(const std::vector<AABB>& obstacles, float agentRadius,
                        float agentHeight, float cellSize, std::string* outError = nullptr,
                        bool forceSampling = false);
    void Clear();
    bool Empty() const { return m_Triangles.empty(); }

    std::vector<glm::vec3> FindPath(const glm::vec3& start,
                                    const glm::vec3& goal) const;
    bool GetHeightAt(float x, float z, float maxHeight,
                     float& outHeight) const;
    glm::vec3 GetRandomPoint(const glm::vec3& avoidPosition = glm::vec3(0.0f),
                             bool avoid = false) const;

private:
    struct Triangle
    {
        std::array<glm::vec3, 3> vertices;
        std::array<int, 3> neighbors{ -1, -1, -1 };
        glm::vec3 center{ 0.0f };
    };

    bool AddMeshTriangles(const std::vector<glm::vec3>& vertices,
                          const std::vector<uint32_t>& indices,
                          const glm::mat4& transform,
                          std::vector<Triangle>& outTriangles) const;
    int FindClosestTriangle(const glm::vec3& position, glm::vec3& outPoint) const;
    bool BuildAdjacency(const std::function<bool()>& cancelled = {});

    std::vector<Triangle> m_Triangles;
    bool m_UsePortals = false;
};