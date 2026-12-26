#include "NavigationMesh.h"

#include "Assets/DMeshLoader.h"
#include "Components/GridGroundComponent.h"
#include "Components/NavigationComponent.h"
#include "Components/RenderComponent.h"
#include "Components/TransformComponent.h"
#include "Renderer/Mesh.h"
#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <limits>
#include <queue>
#include <unordered_map>
#include <utility>

namespace
{
    struct EdgeKey
    {
        std::array<int64_t, 3> first;
        std::array<int64_t, 3> second;

        bool operator==(const EdgeKey& other) const
        {
            return first == other.first && second == other.second;
        }
    };

    struct EdgeKeyHash
    {
        size_t operator()(const EdgeKey& key) const
        {
            size_t hash = 1469598103934665603ull;
            auto combine = [&hash](int64_t value) {
                hash ^= std::hash<int64_t>{}(value);
                hash *= 1099511628211ull;
            };
            for (int64_t value : key.first) combine(value);
            for (int64_t value : key.second) combine(value);
            return hash;
        }
    };

    std::array<int64_t, 3> Quantize(const glm::vec3& point)
    {
        constexpr double precision = 1000.0;
        return {
            static_cast<int64_t>(std::llround(static_cast<double>(point.x) * precision)),
            static_cast<int64_t>(std::llround(static_cast<double>(point.y) * precision)),
            static_cast<int64_t>(std::llround(static_cast<double>(point.z) * precision))
        };
    }

    EdgeKey MakeEdgeKey(const glm::vec3& a, const glm::vec3& b)
    {
        auto first = Quantize(a);
        auto second = Quantize(b);
        if (second < first)
            std::swap(first, second);
        return { first, second };
    }

    bool IsFinite(const glm::vec3& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) &&
               std::isfinite(value.z);
    }

    glm::vec3 ClosestPointOnSegmentXZ(const glm::vec3& point,
                                      const glm::vec3& a, const glm::vec3& b)
    {
        const glm::vec2 edge(b.x - a.x, b.z - a.z);
        const glm::vec2 offset(point.x - a.x, point.z - a.z);
        const float lengthSquared = glm::dot(edge, edge);
        const float t = lengthSquared > 1e-12f
            ? glm::clamp(glm::dot(offset, edge) / lengthSquared, 0.0f, 1.0f)
            : 0.0f;
        return a + (b - a) * t;
    }

    glm::vec3 ClosestPointOnTriangleXZ(const glm::vec3& point,
                                       const std::array<glm::vec3, 3>& triangle)
    {
        const glm::vec2 a(triangle[0].x, triangle[0].z);
        const glm::vec2 b(triangle[1].x, triangle[1].z);
        const glm::vec2 c(triangle[2].x, triangle[2].z);
        const glm::vec2 p(point.x, point.z);
        const float denominator = (b.y - c.y) * (a.x - c.x) +
                                  (c.x - b.x) * (a.y - c.y);
        if (std::fabs(denominator) > 1e-10f)
        {
            const float u = ((b.y - c.y) * (p.x - c.x) +
                             (c.x - b.x) * (p.y - c.y)) / denominator;
            const float v = ((c.y - a.y) * (p.x - c.x) +
                             (a.x - c.x) * (p.y - c.y)) / denominator;
            const float w = 1.0f - u - v;
            if (u >= 0.0f && v >= 0.0f && w >= 0.0f)
                return triangle[0] * u + triangle[1] * v + triangle[2] * w;
        }

        const glm::vec3 candidates[] = {
            ClosestPointOnSegmentXZ(point, triangle[0], triangle[1]),
            ClosestPointOnSegmentXZ(point, triangle[1], triangle[2]),
            ClosestPointOnSegmentXZ(point, triangle[2], triangle[0])
        };
        return *std::min_element(std::begin(candidates), std::end(candidates),
            [&point](const glm::vec3& left, const glm::vec3& right) {
                const glm::vec2 leftDelta(left.x - point.x, left.z - point.z);
                const glm::vec2 rightDelta(right.x - point.x, right.z - point.z);
                return glm::dot(leftDelta, leftDelta) <
                       glm::dot(rightDelta, rightDelta);
            });
    }
}

void NavigationMesh::Clear()
{
    m_Triangles.clear();
}

bool NavigationMesh::AddMeshTriangles(const std::vector<glm::vec3>& vertices,
                                      const std::vector<uint32_t>& indices,
                                      const glm::mat4& transform,
                                      std::vector<Triangle>& outTriangles) const
{
    const size_t initialSize = outTriangles.size();
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        const uint32_t ia = indices[i];
        const uint32_t ib = indices[i + 1];
        const uint32_t ic = indices[i + 2];
        if (ia >= vertices.size() || ib >= vertices.size() || ic >= vertices.size())
            continue;

        Triangle triangle;
        const uint32_t triangleIndices[] = { ia, ib, ic };
        bool finite = true;
        for (size_t vertexIndex = 0; vertexIndex < 3; ++vertexIndex)
        {
            const glm::vec4 world = transform *
                glm::vec4(vertices[triangleIndices[vertexIndex]], 1.0f);
            if (!std::isfinite(world.w) || std::fabs(world.w) <= 1e-8f)
            {
                finite = false;
                break;
            }
            triangle.vertices[vertexIndex] = glm::vec3(world) / world.w;
            finite = finite && IsFinite(triangle.vertices[vertexIndex]);
        }
        if (!finite)
            continue;

        const glm::vec3 cross = glm::cross(
            triangle.vertices[1] - triangle.vertices[0],
            triangle.vertices[2] - triangle.vertices[0]);
        const float areaTwice = glm::length(cross);
        if (!std::isfinite(areaTwice) || areaTwice <= 1e-6f ||
            cross.y / areaTwice < 0.5f)
            continue;

        triangle.center = (triangle.vertices[0] + triangle.vertices[1] +
                           triangle.vertices[2]) / 3.0f;
        outTriangles.push_back(std::move(triangle));
    }
    return outTriangles.size() > initialSize;
}

bool NavigationMesh::Build(const Scene& scene, std::string* outError)
{
    std::vector<Triangle> triangles;
    for (const auto& object : scene.GetObjects())
    {
        const auto* navigation = object->GetComponent<NavigationComponent>();
        if (!navigation || !navigation->walkable)
            continue;

        const auto* transform = object->GetComponent<TransformComponent>();
        if (!transform)
        {
            if (outError) *outError = "Walkable object '" + object->Name +
                                      "' has no Transform component.";
            return false;
        }

        const size_t initialSize = triangles.size();
        if (const auto* grid = object->GetComponent<GridGroundComponent>())
        {
            DMesh::CPUAsset asset;
            if (!grid->GenerateMesh(asset, outError))
                return false;

            std::vector<glm::vec3> vertices;
            vertices.reserve(asset.vertices.size());
            for (const auto& vertex : asset.vertices)
                vertices.emplace_back(vertex.px, vertex.py, vertex.pz);
            AddMeshTriangles(vertices, asset.indices, transform->GetTransform(), triangles);
        }
        else
        {
            const auto* render = object->GetComponent<RenderComponent>();
            if (!render)
            {
                if (outError) *outError = "Walkable object '" + object->Name +
                                          "' needs a Render or GridGround component.";
                return false;
            }

            if (render->DMeshPtr)
            {
                DMesh::CPUAsset asset;
                std::string loadError;
                if (!DMeshIO::LoadCPU(render->DMeshPtr->GetSourcePath(), asset, "", &loadError))
                {
                    if (outError) *outError = "Could not read mesh for walkable object '" +
                                              object->Name + "': " + loadError;
                    return false;
                }

                std::vector<glm::vec3> vertices;
                vertices.reserve(asset.vertices.size());
                for (const auto& vertex : asset.vertices)
                    vertices.emplace_back(vertex.px, vertex.py, vertex.pz);
                AddMeshTriangles(vertices, asset.indices, transform->GetTransform(), triangles);
            }
            else if (render->MeshPtr)
            {
                std::vector<glm::vec3> vertices;
                vertices.reserve(render->MeshPtr->vertices.size());
                for (const Vertex& vertex : render->MeshPtr->vertices)
                    vertices.push_back(vertex.Position);
                AddMeshTriangles(vertices, render->MeshPtr->indices,
                                 transform->GetTransform(), triangles);
            }
            else
            {
                if (outError) *outError = "Walkable object '" + object->Name +
                                          "' has no loaded render mesh.";
                return false;
            }
        }

        if (triangles.size() == initialSize)
        {
            if (outError) *outError = "Walkable object '" + object->Name +
                                      "' has no upward-facing mesh triangles.";
            return false;
        }
    }

    m_Triangles = std::move(triangles);
    BuildAdjacency();
    return true;
}

void NavigationMesh::BuildAdjacency()
{
    std::unordered_map<EdgeKey, std::pair<int, int>, EdgeKeyHash> edges;
    edges.reserve(m_Triangles.size() * 2);

    for (size_t triangleIndex = 0; triangleIndex < m_Triangles.size(); ++triangleIndex)
    {
        Triangle& triangle = m_Triangles[triangleIndex];
        for (int edgeIndex = 0; edgeIndex < 3; ++edgeIndex)
        {
            const EdgeKey key = MakeEdgeKey(
                triangle.vertices[static_cast<size_t>(edgeIndex)],
                triangle.vertices[static_cast<size_t>((edgeIndex + 1) % 3)]);
            const auto inserted = edges.emplace(
                key, std::make_pair(static_cast<int>(triangleIndex), edgeIndex));
            if (!inserted.second)
            {
                const auto [neighborIndex, neighborEdge] = inserted.first->second;
                triangle.neighbors[static_cast<size_t>(edgeIndex)] = neighborIndex;
                m_Triangles[static_cast<size_t>(neighborIndex)]
                    .neighbors[static_cast<size_t>(neighborEdge)] =
                    static_cast<int>(triangleIndex);
            }
        }
    }
}

int NavigationMesh::FindClosestTriangle(const glm::vec3& position,
                                       glm::vec3& outPoint) const
{
    int bestIndex = -1;
    float bestDistanceSquared = std::numeric_limits<float>::max();
    for (size_t i = 0; i < m_Triangles.size(); ++i)
    {
        const glm::vec3 point = ClosestPointOnTriangleXZ(position, m_Triangles[i].vertices);
        const glm::vec3 delta = point - position;
        const float distanceSquared = glm::dot(delta, delta);
        if (distanceSquared < bestDistanceSquared)
        {
            bestDistanceSquared = distanceSquared;
            bestIndex = static_cast<int>(i);
            outPoint = point;
        }
    }

    constexpr float maxSnapDistance = 4.0f;
    return bestDistanceSquared <= maxSnapDistance * maxSnapDistance ? bestIndex : -1;
}

std::vector<glm::vec3> NavigationMesh::FindPath(const glm::vec3& start,
                                               const glm::vec3& goal) const
{
    if (m_Triangles.empty())
        return {};

    glm::vec3 snappedStart(0.0f);
    glm::vec3 snappedGoal(0.0f);
    const int startTriangle = FindClosestTriangle(start, snappedStart);
    const int goalTriangle = FindClosestTriangle(goal, snappedGoal);
    if (startTriangle < 0 || goalTriangle < 0)
        return {};
    if (startTriangle == goalTriangle)
        return { snappedGoal };

    const size_t count = m_Triangles.size();
    std::vector<float> costs(count, std::numeric_limits<float>::max());
    std::vector<int> parents(count, -1);
    std::vector<bool> closed(count, false);
    using QueueEntry = std::pair<float, int>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>,
                        std::greater<QueueEntry>> open;
    costs[static_cast<size_t>(startTriangle)] = 0.0f;
    open.emplace(glm::length(m_Triangles[static_cast<size_t>(startTriangle)].center -
                             m_Triangles[static_cast<size_t>(goalTriangle)].center),
                 startTriangle);

    while (!open.empty())
    {
        const int current = open.top().second;
        open.pop();
        if (closed[static_cast<size_t>(current)])
            continue;
        if (current == goalTriangle)
            break;
        closed[static_cast<size_t>(current)] = true;

        const Triangle& triangle = m_Triangles[static_cast<size_t>(current)];
        for (int neighbor : triangle.neighbors)
        {
            if (neighbor < 0 || closed[static_cast<size_t>(neighbor)])
                continue;
            const float step = glm::length(
                triangle.center - m_Triangles[static_cast<size_t>(neighbor)].center);
            const float candidate = costs[static_cast<size_t>(current)] + step;
            if (candidate >= costs[static_cast<size_t>(neighbor)])
                continue;
            costs[static_cast<size_t>(neighbor)] = candidate;
            parents[static_cast<size_t>(neighbor)] = current;
            const float heuristic = glm::length(
                m_Triangles[static_cast<size_t>(neighbor)].center -
                m_Triangles[static_cast<size_t>(goalTriangle)].center);
            open.emplace(candidate + heuristic, neighbor);
        }
    }

    if (parents[static_cast<size_t>(goalTriangle)] < 0)
        return {};

    std::vector<int> trianglePath;
    for (int current = goalTriangle; current >= 0;
         current = parents[static_cast<size_t>(current)])
    {
        trianglePath.push_back(current);
        if (current == startTriangle)
            break;
    }
    if (trianglePath.back() != startTriangle)
        return {};
    std::reverse(trianglePath.begin(), trianglePath.end());

    std::vector<glm::vec3> path;
    path.reserve(trianglePath.size());
    for (size_t i = 1; i + 1 < trianglePath.size(); ++i)
        path.push_back(m_Triangles[static_cast<size_t>(trianglePath[i])].center);
    path.push_back(snappedGoal);
    return path;
}

bool NavigationMesh::GetHeightAt(float x, float z, float maxHeight,
                                 float& outHeight) const
{
    const glm::vec2 point(x, z);
    bool found = false;
    float bestHeight = std::numeric_limits<float>::lowest();
    for (const Triangle& triangle : m_Triangles)
    {
        const glm::vec2 a(triangle.vertices[0].x, triangle.vertices[0].z);
        const glm::vec2 b(triangle.vertices[1].x, triangle.vertices[1].z);
        const glm::vec2 c(triangle.vertices[2].x, triangle.vertices[2].z);
        const float denominator = (b.y - c.y) * (a.x - c.x) +
                                  (c.x - b.x) * (a.y - c.y);
        if (std::fabs(denominator) <= 1e-10f)
            continue;

        const float u = ((b.y - c.y) * (point.x - c.x) +
                         (c.x - b.x) * (point.y - c.y)) / denominator;
        const float v = ((c.y - a.y) * (point.x - c.x) +
                         (a.x - c.x) * (point.y - c.y)) / denominator;
        const float w = 1.0f - u - v;
        constexpr float edgeTolerance = 1e-4f;
        if (u < -edgeTolerance || v < -edgeTolerance || w < -edgeTolerance)
            continue;

        const float height = u * triangle.vertices[0].y +
                             v * triangle.vertices[1].y +
                             w * triangle.vertices[2].y;
        if (height <= maxHeight + edgeTolerance && height > bestHeight)
        {
            bestHeight = height;
            found = true;
        }
    }

    if (found)
        outHeight = bestHeight;
    return found;
}

glm::vec3 NavigationMesh::GetRandomPoint(const glm::vec3& avoidPosition,
                                        bool avoid) const
{
    if (m_Triangles.empty())
        return avoidPosition;

    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const Triangle& triangle = m_Triangles[
            static_cast<size_t>(std::rand()) % m_Triangles.size()];
        const float r1 = std::sqrt(static_cast<float>(std::rand()) /
                                   static_cast<float>(RAND_MAX));
        const float r2 = static_cast<float>(std::rand()) /
                         static_cast<float>(RAND_MAX);
        const glm::vec3 point =
            triangle.vertices[0] * (1.0f - r1) +
            triangle.vertices[1] * (r1 * (1.0f - r2)) +
            triangle.vertices[2] * (r1 * r2);
        const glm::vec2 delta(point.x - avoidPosition.x, point.z - avoidPosition.z);
        if (!avoid || glm::dot(delta, delta) >= 36.0f)
            return point;
    }

    return m_Triangles.front().center;
}