#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

class Scene;

class NavigationMesh
{
public:
    bool Build(const Scene& scene, std::string* outError = nullptr);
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
    void BuildAdjacency();

    std::vector<Triangle> m_Triangles;
};