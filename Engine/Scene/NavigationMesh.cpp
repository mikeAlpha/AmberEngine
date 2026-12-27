#include "NavigationMesh.h"

#include "Assets/DMeshLoader.h"
#include "Components/GridGroundComponent.h"
#include "Components/TerrainComponent.h"
#include "Components/NavigationComponent.h"
#include "Components/RenderComponent.h"
#include "Components/TransformComponent.h"
#include "Physics/ColliderComponent.h"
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
    m_UsePortals = false;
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
            cross.y / areaTwice + 1e-6f < 0.5f)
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
        if (const auto* terrain = object->GetComponent<TerrainComponent>())
        {
            DMesh::CPUAsset asset;
            if (!terrain->GenerateMesh(asset, false, outError))
                return false;
            std::vector<glm::vec3> vertices;
            vertices.reserve(asset.vertices.size());
            for (const auto& vertex : asset.vertices)
                vertices.emplace_back(vertex.px, vertex.py, vertex.pz);
            AddMeshTriangles(vertices, asset.indices, transform->GetTransform(), triangles);
        }
        else if (const auto* grid = object->GetComponent<GridGroundComponent>())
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
    m_UsePortals = false;
    BuildAdjacency();
    return true;
}

bool NavigationMesh::BuildTerrainChunk(const TerrainComponent& terrain, const glm::mat4& transform,
                                       int chunkX, int chunkZ, std::string* outError)
{
    DMesh::CPUAsset asset;
    if (!terrain.GenerateChunk(chunkX, chunkZ, asset, false, outError))
        return false;
    std::vector<glm::vec3> vertices;
    vertices.reserve(asset.vertices.size());
    for (const auto& vertex : asset.vertices)
        vertices.emplace_back(vertex.px, vertex.py, vertex.pz);
    std::vector<Triangle> triangles;
    AddMeshTriangles(vertices, asset.indices, transform, triangles);
    m_Triangles = std::move(triangles);
    m_UsePortals = false;
    BuildAdjacency();
    return true;
}

bool NavigationMesh::Combine(const std::vector<const NavigationMesh*>& meshes,
                             const std::function<bool()>& cancelled)
{
    NavigationMesh combined;
    for (const NavigationMesh* mesh : meshes)
        if (mesh)
            for (Triangle triangle : mesh->m_Triangles)
            {
                if (cancelled && combined.m_Triangles.size() % 1024 == 0 && cancelled())
                    return false;
                triangle.neighbors = {-1, -1, -1};
                combined.m_Triangles.push_back(std::move(triangle));
            }
    combined.m_UsePortals = true;
    if ((cancelled && cancelled()) || !combined.BuildAdjacency(cancelled))
        return false;
    *this = std::move(combined);
    return true;
}

bool NavigationMesh::CarveObstacles(const std::vector<AABB>& obstacles, float agentRadius,
                                    float agentHeight, float cellSize, std::string* outError,
                                    bool forceSampling)
{
    if (!std::isfinite(agentRadius) || agentRadius < 0 ||
        !std::isfinite(agentHeight) || agentHeight <= 0 ||
        !std::isfinite(cellSize) || cellSize <= 0)
    {
        if (outError) *outError = "Invalid navigation carving dimensions.";
        return false;
    }
    if (m_Triangles.empty() || (obstacles.empty() && !forceSampling))
    {
        m_UsePortals = true;
        return true;
    }

    glm::vec3 boundsMin(std::numeric_limits<float>::max());
    glm::vec3 boundsMax(std::numeric_limits<float>::lowest());
    for (const Triangle& triangle : m_Triangles)
        for (const glm::vec3& vertex : triangle.vertices)
        {
            boundsMin = glm::min(boundsMin, vertex);
            boundsMax = glm::max(boundsMax, vertex);
        }
    const double minX = std::floor(static_cast<double>(boundsMin.x) / cellSize);
    const double minZ = std::floor(static_cast<double>(boundsMin.z) / cellSize);
    const double maxX = std::ceil(static_cast<double>(boundsMax.x) / cellSize);
    const double maxZ = std::ceil(static_cast<double>(boundsMax.z) / cellSize);
    const double width = maxX - minX;
    const double depth = maxZ - minZ;
    constexpr double maxCells = 500000.0;
    if (!std::isfinite(width) || !std::isfinite(depth) || width <= 0 || depth <= 0 ||
        width * depth > maxCells ||
        minX < std::numeric_limits<int>::min() || maxX > std::numeric_limits<int>::max() ||
        minZ < std::numeric_limits<int>::min() || maxZ > std::numeric_limits<int>::max())
    {
        if (outError) *outError = "Walkable area is too large to carve at the requested cell size.";
        return false;
    }

    const int firstX = static_cast<int>(minX), firstZ = static_cast<int>(minZ);
    const size_t widthCells = static_cast<size_t>(width);
    std::vector<std::vector<size_t>> cellTriangles(static_cast<size_t>(width * depth));
    for (size_t i = 0; i < m_Triangles.size(); ++i)
    {
        const auto& vertices = m_Triangles[i].vertices;
        const double left = std::min({vertices[0].x, vertices[1].x, vertices[2].x}) / cellSize;
        const double right = std::max({vertices[0].x, vertices[1].x, vertices[2].x}) / cellSize;
        const double near = std::min({vertices[0].z, vertices[1].z, vertices[2].z}) / cellSize;
        const double far = std::max({vertices[0].z, vertices[1].z, vertices[2].z}) / cellSize;
        const int xBegin = static_cast<int>(std::max(minX, std::floor(left)));
        const int xEnd = static_cast<int>(std::min(maxX, std::ceil(right)));
        const int zBegin = static_cast<int>(std::max(minZ, std::floor(near)));
        const int zEnd = static_cast<int>(std::min(maxZ, std::ceil(far)));
        for (int z = zBegin; z < zEnd; ++z)
            for (int x = xBegin; x < xEnd; ++x)
                cellTriangles[static_cast<size_t>(z - firstZ) * widthCells +
                              static_cast<size_t>(x - firstX)].push_back(i);
    }

    std::vector<Triangle> carved;
    auto coveredByWalkableTriangles = [this](float x0, float z0, float x1, float z1,
                                             const std::vector<size_t>& candidates) {
        float covered = 0.0f;
        const float cellArea = (x1 - x0) * (z1 - z0);
        for (size_t index : candidates)
        {
            const Triangle& triangle = m_Triangles[index];
            std::array<glm::vec2, 16> polygon{};
            size_t count = 3;
            for (size_t i = 0; i < 3; ++i)
                polygon[i] = {triangle.vertices[i].x, triangle.vertices[i].z};
            const float minX = std::min({polygon[0].x, polygon[1].x, polygon[2].x});
            const float maxX = std::max({polygon[0].x, polygon[1].x, polygon[2].x});
            const float minZ = std::min({polygon[0].y, polygon[1].y, polygon[2].y});
            const float maxZ = std::max({polygon[0].y, polygon[1].y, polygon[2].y});
            if (maxX <= x0 || minX >= x1 || maxZ <= z0 || minZ >= z1)
                continue;
            for (int boundary = 0; boundary < 4 && count; ++boundary)
            {
                std::array<glm::vec2, 16> clipped{};
                size_t nextCount = 0;
                const int axis = boundary / 2;
                const float limit = boundary == 0 ? x0 : boundary == 1 ? x1 : boundary == 2 ? z0 : z1;
                auto inside = [axis, boundary, limit](const glm::vec2& point) {
                    return boundary % 2 == 0 ? point[axis] >= limit : point[axis] <= limit;
                };
                for (size_t i = 0; i < count; ++i)
                {
                    const glm::vec2 a = polygon[i], b = polygon[(i + 1) % count];
                    const bool aInside = inside(a), bInside = inside(b);
                    if (aInside)
                        clipped[nextCount++] = a;
                    if (aInside != bInside)
                    {
                        const glm::vec2 intersection = a + (b - a) * ((limit - a[axis]) / (b[axis] - a[axis]));
                        if ((intersection.x != a.x || intersection.y != a.y) &&
                            (intersection.x != b.x || intersection.y != b.y))
                            clipped[nextCount++] = intersection;
                    }
                }
                std::copy_n(clipped.begin(), nextCount, polygon.begin());
                count = nextCount;
            }
            float twiceArea = 0;
            for (size_t i = 1; i + 1 < count; ++i)
            {
                const glm::vec2 a = polygon[i] - polygon[0];
                const glm::vec2 b = polygon[i + 1] - polygon[0];
                twiceArea += a.x * b.y - a.y * b.x;
            }
            covered += std::abs(twiceArea) * 0.5f;
            if (covered >= cellArea * 0.9999f)
                return true;
        }
        return false;
    };
    auto sampleHeight = [this](float x, float z, const std::vector<size_t>& candidates, float& height) {
        bool found = false;
        float best = std::numeric_limits<float>::lowest();
        for (size_t index : candidates)
        {
            const auto& v = m_Triangles[index].vertices;
            const float denominator = (v[1].z - v[2].z) * (v[0].x - v[2].x) +
                                      (v[2].x - v[1].x) * (v[0].z - v[2].z);
            if (std::abs(denominator) <= 1e-10f)
                continue;
            const float u = ((v[1].z - v[2].z) * (x - v[2].x) +
                             (v[2].x - v[1].x) * (z - v[2].z)) / denominator;
            const float w = ((v[2].z - v[0].z) * (x - v[2].x) +
                             (v[0].x - v[2].x) * (z - v[2].z)) / denominator;
            const float t = 1.0f - u - w;
            if (u < -1e-4f || w < -1e-4f || t < -1e-4f)
                continue;
            best = std::max(best, u * v[0].y + w * v[1].y + t * v[2].y);
            found = true;
        }
        if (found) height = best;
        return found;
    };
    for (int z = static_cast<int>(minZ); z < static_cast<int>(maxZ); ++z)
    {
        for (int x = static_cast<int>(minX); x < static_cast<int>(maxX); ++x)
        {
            const float x0 = x * cellSize, z0 = z * cellSize;
            const float x1 = x0 + cellSize, z1 = z0 + cellSize;
            const auto& candidates = cellTriangles[static_cast<size_t>(z - firstZ) * widthCells +
                                                    static_cast<size_t>(x - firstX)];
            if (!coveredByWalkableTriangles(x0, z0, x1, z1, candidates))
                continue;
            float heights[4];
            if (!sampleHeight(x0, z0, candidates, heights[0]) ||
                !sampleHeight(x1, z0, candidates, heights[1]) ||
                !sampleHeight(x1, z1, candidates, heights[2]) ||
                !sampleHeight(x0, z1, candidates, heights[3]))
                continue;
            float centerHeight = 0;
            if (!sampleHeight((x0 + x1) * 0.5f, (z0 + z1) * 0.5f, candidates, centerHeight))
                continue;
            const auto heightRange = std::minmax_element(std::begin(heights), std::end(heights));
            if (std::abs(centerHeight - (heights[0] + heights[1] + heights[2] + heights[3]) * 0.25f) > cellSize)
                continue;

            bool blocked = false;
            for (const AABB& obstacle : obstacles)
            {
                if (obstacle.max.y <= *heightRange.first + 0.15f ||
                    obstacle.min.y >= *heightRange.second + agentHeight)
                    continue;
                if (x1 > obstacle.min.x - agentRadius && x0 < obstacle.max.x + agentRadius &&
                    z1 > obstacle.min.z - agentRadius && z0 < obstacle.max.z + agentRadius)
                {
                    blocked = true;
                    break;
                }
            }
            if (blocked)
                continue;

            const glm::vec3 a(x0, heights[0], z0), b(x1, heights[1], z0);
            const glm::vec3 c(x1, heights[2], z1), d(x0, heights[3], z1);
            Triangle first, second;
            first.vertices = { a, c, b };
            second.vertices = { a, d, c };
            const glm::vec3 firstNormal = glm::normalize(glm::cross(c - a, b - a));
            const glm::vec3 secondNormal = glm::normalize(glm::cross(d - a, c - a));
            if (firstNormal.y + 1e-6f < 0.5f || secondNormal.y + 1e-6f < 0.5f)
                continue;
            first.center = (a + b + c) / 3.0f;
            second.center = (a + c + d) / 3.0f;
            carved.push_back(first);
            carved.push_back(second);
        }
    }
    if (carved.empty())
    {
        if (forceSampling)
        {
            m_Triangles.clear();
            m_UsePortals = true;
            return true;
        }
        if (outError) *outError = "No walkable space remains after carving navigation obstacles.";
        return false;
    }
    m_Triangles = std::move(carved);
    m_UsePortals = true;
    BuildAdjacency();
    return true;
}

bool NavigationMesh::BuildAdjacency(const std::function<bool()>& cancelled)
{
    if (cancelled && cancelled())
        return false;
    std::unordered_map<EdgeKey, std::pair<int, int>, EdgeKeyHash> edges;
    edges.reserve(m_Triangles.size() * 2);

    for (size_t triangleIndex = 0; triangleIndex < m_Triangles.size(); ++triangleIndex)
    {
        if (cancelled && triangleIndex % 1024 == 0 && cancelled())
            return false;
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
    return true;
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
    if (m_UsePortals)
    {
        for (size_t i = 0; i + 1 < trianglePath.size(); ++i)
        {
            const Triangle& triangle = m_Triangles[static_cast<size_t>(trianglePath[i])];
            for (size_t edge = 0; edge < 3; ++edge)
                if (triangle.neighbors[edge] == trianglePath[i + 1])
                {
                    path.push_back((triangle.vertices[edge] + triangle.vertices[(edge + 1) % 3]) * 0.5f);
                    break;
                }
        }
    }
    else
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