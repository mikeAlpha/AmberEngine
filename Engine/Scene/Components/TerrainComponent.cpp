#include "TerrainComponent.h"

#include "Assets/DMeshLoader.h"
#include "Scene/Serialization/ComponentXml.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace
{
    void Triangle(DMesh::CPUAsset& asset, glm::vec3 a, glm::vec3 b, glm::vec3 c, const glm::vec3& color)
    {
        const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
        for (const glm::vec3& p : {a, b, c})
        {
            asset.indices.push_back(static_cast<uint32_t>(asset.vertices.size()));
            asset.vertices.push_back({p.x, p.y, p.z, normal.x, normal.y, normal.z,
                                      0, 0, color.r, color.g, color.b});
        }
    }

    void Box(DMesh::CPUAsset& asset, glm::vec3 lo, glm::vec3 hi, glm::vec3 color)
    {
        const glm::vec3 a(lo.x,lo.y,lo.z), b(hi.x,lo.y,lo.z), c(hi.x,lo.y,hi.z), d(lo.x,lo.y,hi.z);
        const glm::vec3 e(lo.x,hi.y,lo.z), f(hi.x,hi.y,lo.z), g(hi.x,hi.y,hi.z), h(lo.x,hi.y,hi.z);
        for (const auto& q : {std::array<glm::vec3,4>{a,b,f,e}, {b,c,g,f}, {c,d,h,g},
                              {d,a,e,h}, {e,f,g,h}, {d,c,b,a}})
        {
            Triangle(asset, q[0], q[2], q[1], color);
            Triangle(asset, q[0], q[3], q[2], color);
        }
    }

    void Crown(DMesh::CPUAsset& asset, glm::vec2 center, float y, float radius, float top)
    {
        const glm::vec3 a(center.x - radius, y, center.y - radius);
        const glm::vec3 b(center.x + radius, y, center.y - radius);
        const glm::vec3 c(center.x + radius, y, center.y + radius);
        const glm::vec3 d(center.x - radius, y, center.y + radius), tip(center.x, top, center.y);
        const glm::vec3 color(0.12f, 0.31f, 0.14f);
        Triangle(asset, a, tip, b, color);
        Triangle(asset, b, tip, c, color);
        Triangle(asset, c, tip, d, color);
        Triangle(asset, d, tip, a, color);
    }

    void FinalizeMesh(DMesh::CPUAsset& asset, const char* name)
    {
        asset.flags = DMesh::FLAG_HAS_NORMALS | DMesh::FLAG_HAS_COLORS | DMesh::FLAG_FLAT_SHADED;
        asset.meta.name = name;
        asset.meta.category = "environment";
        DMesh::SubmeshData submesh;
        submesh.name = name;
        submesh.indexCount = static_cast<uint32_t>(asset.indices.size());
        asset.submeshes.push_back(submesh);
        DMeshIO::RecomputeBounds(asset);
    }

    float Smooth(float value)
    {
        value = std::clamp(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    }

    float Noise(float x, float z, uint32_t seed)
    {
        const int ix = static_cast<int>(std::floor(x));
        const int iz = static_cast<int>(std::floor(z));
        const float u = Smooth(x - ix), v = Smooth(z - iz);
        auto value = [seed](int px, int pz) {
            uint32_t n = static_cast<uint32_t>(px) * 0x8da6b343u ^
                         static_cast<uint32_t>(pz) * 0xd8163841u ^ seed;
            n ^= n >> 16;
            n *= 0x7feb352du;
            n ^= n >> 15;
            n *= 0x846ca68bu;
            n ^= n >> 16;
            return static_cast<float>(n >> 8) / 16777215.0f;
        };
        const float a = glm::mix(value(ix, iz), value(ix + 1, iz), u);
        const float b = glm::mix(value(ix, iz + 1), value(ix + 1, iz + 1), u);
        return glm::mix(a, b, v);
    }
}

bool TerrainComponent::Serialize(XmlNode& node) const
{
    node.SetAttribute("size", ComponentXml::FormatFloat(size));
    node.SetAttribute("subdivisions", std::to_string(subdivisions));
    node.SetAttribute("chunks", std::to_string(chunks));
    node.SetAttribute("viewDistance", ComponentXml::FormatFloat(viewDistance));
    node.SetAttribute("height", ComponentXml::FormatFloat(height));
    node.SetAttribute("frequency", ComponentXml::FormatFloat(frequency));
    node.SetAttribute("climb", ComponentXml::FormatFloat(climb));
    node.SetAttribute("mountains", mountains ? "true" : "false");
    node.SetAttribute("roadWidth", ComponentXml::FormatFloat(roadWidth));
    node.SetAttribute("snowLine", ComponentXml::FormatFloat(snowLine));
    node.SetAttribute("erosion", ComponentXml::FormatFloat(erosion));
    node.SetAttribute("seed", std::to_string(seed));
    node.SetAttribute("trees", std::to_string(trees));
    node.SetAttribute("vegetation", std::to_string(vegetation));
    return true;
}

bool TerrainComponent::Deserialize(const XmlNode& node, std::string* error)
{
    climb = 0.0f;
    chunks = 1;
    viewDistance = 192.0f;
    mountains = false;
    roadWidth = 6.0f;
    snowLine = 0.65f;
    erosion = 0.25f;
    return ComponentXml::ParseFloat(node, "size", size, error) &&
           ComponentXml::ParseInt(node, "subdivisions", subdivisions, error) &&
           (!node.HasAttribute("chunks") || ComponentXml::ParseInt(node, "chunks", chunks, error)) &&
           (!node.HasAttribute("viewDistance") || ComponentXml::ParseFloat(node, "viewDistance", viewDistance, error)) &&
           ComponentXml::ParseFloat(node, "height", height, error) &&
           ComponentXml::ParseFloat(node, "frequency", frequency, error) &&
           (!node.HasAttribute("climb") || ComponentXml::ParseFloat(node, "climb", climb, error)) &&
           (!node.HasAttribute("mountains") || ComponentXml::ParseBool(node, "mountains", mountains, error)) &&
           (!node.HasAttribute("roadWidth") || ComponentXml::ParseFloat(node, "roadWidth", roadWidth, error)) &&
           (!node.HasAttribute("snowLine") || ComponentXml::ParseFloat(node, "snowLine", snowLine, error)) &&
           (!node.HasAttribute("erosion") || ComponentXml::ParseFloat(node, "erosion", erosion, error)) &&
           ComponentXml::ParseUint32(node, "seed", seed, error) &&
           ComponentXml::ParseInt(node, "trees", trees, error) &&
           ComponentXml::ParseInt(node, "vegetation", vegetation, error) && Valid(error);
}

void TerrainComponent::GetEditorProperties(std::vector<ComponentEditorProperty>& properties)
{
    properties.push_back({ "Size", ComponentEditorPropertyType::Float, &size, 0.5f, 1, 6400, true });
    properties.push_back({ "Chunks Per Side", ComponentEditorPropertyType::Integer, &chunks, 1, 1, 32, true });
    properties.push_back({ "Subdivisions Per Chunk", ComponentEditorPropertyType::Integer, &subdivisions, 1, 2, 128, true });
    properties.push_back({ "View Distance", ComponentEditorPropertyType::Float, &viewDistance, 1, 1, 2000, true });
    properties.push_back({ "Height", ComponentEditorPropertyType::Float, &height, 0.1f, 0, 100, true });
    properties.push_back({ "Frequency", ComponentEditorPropertyType::Float, &frequency, 0.005f, 0, 2, true });
    properties.push_back({ "Climb", ComponentEditorPropertyType::Float, &climb, 0.1f, -100, 100, true });
    properties.push_back({ "Mountains", ComponentEditorPropertyType::Boolean, &mountains });
    properties.push_back({ "Road Width", ComponentEditorPropertyType::Float, &roadWidth, 0.1f, 0, 40, true });
    properties.push_back({ "Snow Line", ComponentEditorPropertyType::Float, &snowLine, 0.01f, 0, 1, true });
    properties.push_back({ "Erosion", ComponentEditorPropertyType::Float, &erosion, 0.01f, 0, 1, true });
    properties.push_back({ "Seed", ComponentEditorPropertyType::UnsignedInteger, &seed });
    properties.push_back({ "Trees", ComponentEditorPropertyType::Integer, &trees, 1, 0, 500, true });
    properties.push_back({ "Vegetation", ComponentEditorPropertyType::Integer, &vegetation, 1, 0, 2000, true });
}

bool TerrainComponent::Valid(std::string* error) const
{
    if (!std::isfinite(size) || size < 1 || size > 6400 ||
        chunks < 1 || chunks > 32 || size / chunks > 200 ||
        !std::isfinite(viewDistance) || viewDistance < 1 || viewDistance > 2000 ||
        subdivisions < 2 || subdivisions > 128 ||
        !std::isfinite(height) || height < 0 || height > 100 ||
        !std::isfinite(frequency) || frequency < 0 || frequency > 2 ||
        !std::isfinite(climb) || climb < -100 || climb > 100 ||
        !std::isfinite(roadWidth) || roadWidth < 0 || roadWidth > 40 ||
        !std::isfinite(snowLine) || snowLine < 0 || snowLine > 1 ||
        !std::isfinite(erosion) || erosion < 0 || erosion > 1 ||
        trees < 0 || trees > 500 || vegetation < 0 || vegetation > 2000)
    {
        if (error) *error = "Terrain parameters are outside their supported ranges.";
        return false;
    }
    return true;
}

float TerrainComponent::VertexHeight(float x, float z) const
{
    if (mountains)
    {
        float elevation = MountainHeight(x, z);
        if (roadWidth > 0)
        {
            const float distance = RoadDistance(x, z);
            const float shoulder = std::max(3.0f, roadWidth * 0.75f);
            const float blend = 1.0f - Smooth((distance - roadWidth * 0.5f) / shoulder);
            const float center = size / chunks * 0.08f * std::sin(z * 0.025f + (seed % 1000) * 0.013f);
            elevation = glm::mix(elevation, MountainHeight(center, z), blend);
        }
        return elevation - climb * z / size;
    }
    const float phase = static_cast<float>(seed % 10000) * 0.037f;
    return -climb * z / size +
           height * (0.55f * std::sin(x * frequency + phase) * std::cos(z * frequency * 0.8f - phase) +
                     0.25f * std::sin((x + z) * frequency * 1.7f + phase * 0.6f));
}

float TerrainComponent::MountainHeight(float x, float z) const
{
    const float px = x * frequency, pz = z * frequency;
    const float broad = Noise(px, pz, seed);
    const float ridge = 1.0f - std::abs(2.0f * Noise(px * 0.6f, pz * 0.6f, seed + 17u) - 1.0f);
    const float detail = Noise(px * 2.0f, pz * 2.0f, seed + 83u);
    const float channel = 1.0f - std::abs(2.0f * Noise(px * 3.0f, pz * 3.0f, seed + 151u) - 1.0f);
    const float gullies = channel * channel * channel * channel;
    return height * std::clamp(0.35f * broad + 0.55f * ridge * ridge + 0.10f * detail -
                               0.18f * erosion * gullies * ridge, 0.0f, 1.0f);
}

float TerrainComponent::RoadDistance(float x, float z) const
{
    const float center = size / chunks * 0.08f * std::sin(z * 0.025f + (seed % 1000) * 0.013f);
    return std::abs(x - center);
}

bool TerrainComponent::SuitableDecoration(float x, float z, float y, const glm::vec3& normal) const
{
    return !mountains ||
           ((roadWidth <= 0 || RoadDistance(x, z) > roadWidth * 0.5f + 1.6f) &&
            normal.y >= 0.8f &&
            (height <= 0 || (y + climb * z / size) / height < snowLine));
}

glm::vec3 TerrainComponent::GroundColor(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) const
{
    if (!mountains)
        return {0.30f, 0.46f, 0.20f};
    const glm::vec3 center = (a + b + c) / 3.0f;
    if (roadWidth > 0 && RoadDistance(center.x, center.z) < roadWidth * 0.5f)
        return {0.40f, 0.34f, 0.25f};
    const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
    const float elevation = height > 0 ? (center.y + climb * center.z / size) / height : 0;
    if (height > 0 && elevation >= snowLine && normal.y > 0.65f)
        return {0.88f, 0.91f, 0.91f};
    if (normal.y < 0.83f || (height > 0 && elevation > snowLine * 0.85f))
        return {0.43f, 0.42f, 0.37f};
    return {0.30f, 0.46f, 0.20f};
}

bool TerrainComponent::GetCellVertices(int x, int z, std::array<glm::vec3, 4>& vertices) const
{
    if (!Valid(nullptr) || x < 0 || z < 0 || x >= GridResolution() || z >= GridResolution())
        return false;
    const float step = size / GridResolution();
    const float x0 = -size * 0.5f + x * step, z0 = -size * 0.5f + z * step;
    const float x1 = chunks == 1 ? x0 + step : -size * 0.5f + (x + 1) * step;
    const float z1 = chunks == 1 ? z0 + step : -size * 0.5f + (z + 1) * step;
    vertices = { glm::vec3(x0, VertexHeight(x0, z0), z0),
                 glm::vec3(x1, VertexHeight(x1, z0), z0),
                 glm::vec3(x1, VertexHeight(x1, z1), z1),
                 glm::vec3(x0, VertexHeight(x0, z1), z1) };
    return true;
}

bool TerrainComponent::Sample(float x, float z, float& outHeight, glm::vec3& outNormal) const
{
    if (!Valid(nullptr) || !std::isfinite(x) || !std::isfinite(z))
        return false;
    const int count = GridResolution();
    const float step = size / count;
    const float gx = (x + size * 0.5f) / step;
    const float gz = (z + size * 0.5f) / step;
    if (gx < 0 || gz < 0 || gx > count || gz > count)
        return false;
    const int ix = std::min(static_cast<int>(gx), count - 1);
    const int iz = std::min(static_cast<int>(gz), count - 1);
    const float u = gx - ix, v = gz - iz;
    std::array<glm::vec3, 4> vertices;
    if (!GetCellVertices(ix, iz, vertices))
        return false;
    const auto& a = vertices[0];
    const auto& b = vertices[1];
    const auto& c = vertices[2];
    const auto& d = vertices[3];
    if (v <= u)
    {
        outHeight = a.y + (b.y - a.y) * u + (c.y - b.y) * v;
        outNormal = glm::normalize(glm::cross(c - a, b - a));
    }
    else
    {
        outHeight = a.y + (c.y - d.y) * u + (d.y - a.y) * v;
        outNormal = glm::normalize(glm::cross(d - a, c - a));
    }
    return true;
}

glm::vec2 TerrainComponent::DecorationPosition(int index, uint32_t salt, int chunkX, int chunkZ) const
{
    auto random = [](uint32_t value) {
        value ^= value >> 16;
        value *= 0x7feb352du;
        value ^= value >> 15;
        value *= 0x846ca68bu;
        value ^= value >> 16;
        return static_cast<float>(value & 0xffffu) / 65535.0f;
    };
    uint32_t key = seed + static_cast<uint32_t>(index) * 7919u + salt;
    if (chunks > 1)
        key ^= static_cast<uint32_t>(chunkX) * 0x8da6b343u ^
               static_cast<uint32_t>(chunkZ) * 0xd8163841u;
    if (chunks == 1)
        return (glm::vec2(random(key), random(key + 31337u)) - 0.5f) * (size - 2.0f);
    const float chunkSize = size / chunks;
    const glm::vec2 center = glm::vec2(-size * 0.5f) +
                             glm::vec2(chunkX + 0.5f, chunkZ + 0.5f) * chunkSize;
    return center + (glm::vec2(random(key), random(key + 31337u)) - 0.5f) *
                    std::max(0.0f, chunkSize - 2.0f);
}

std::vector<AABB> TerrainComponent::TreeBounds() const
{
    std::vector<AABB> result;
    if (!Valid(nullptr))
        return result;
    for (int z = 0; z < chunks; ++z)
        for (int x = 0; x < chunks; ++x)
        {
            auto bounds = ChunkTreeBounds(x, z);
            result.insert(result.end(), bounds.begin(), bounds.end());
        }
    return result;
}

std::vector<AABB> TerrainComponent::ChunkTreeBounds(int chunkX, int chunkZ) const
{
    std::vector<AABB> result;
    if (!Valid(nullptr) || chunkX < 0 || chunkZ < 0 || chunkX >= chunks || chunkZ >= chunks)
        return result;
    for (int i = 0; i < trees; ++i)
    {
        const glm::vec2 p = DecorationPosition(i, 17, chunkX, chunkZ);
        float y;
        glm::vec3 normal;
        if (Sample(p.x, p.y, y, normal) && SuitableDecoration(p.x, p.y, y, normal))
            result.push_back({ {p.x - 0.3f, y, p.y - 0.3f}, {p.x + 0.3f, y + 3.0f, p.y + 0.3f} });
    }
    return result;
}

bool TerrainComponent::GenerateChunkVegetation(int chunkX, int chunkZ, VegetationInstances& out,
                                               std::string* error,
                                               const std::function<bool()>& cancelled) const
{
    if (!Valid(error)) return false;
    if (chunkX < 0 || chunkZ < 0 || chunkX >= chunks || chunkZ >= chunks)
    {
        if (error) *error = "Terrain chunk coordinates are outside the map.";
        return false;
    }
    VegetationInstances instances;
    instances.treeBounds = ChunkTreeBounds(chunkX, chunkZ);
    for (const AABB& tree : instances.treeBounds)
    {
        if (cancelled && cancelled()) return false;
        instances.trees.emplace_back((tree.min.x + tree.max.x) * 0.5f, tree.min.y,
                                     (tree.min.z + tree.max.z) * 0.5f);
    }
    for (int i = 0; i < vegetation; ++i)
    {
        if ((i % 64) == 0 && cancelled && cancelled()) return false;
        const glm::vec2 p = DecorationPosition(i, 513, chunkX, chunkZ);
        float y;
        glm::vec3 normal;
        if (Sample(p.x, p.y, y, normal) && SuitableDecoration(p.x, p.y, y, normal))
            instances.grass.emplace_back(p.x, y, p.y);
    }
    out = std::move(instances);
    return true;
}

void TerrainComponent::GenerateVegetationMeshes(bool mountains, DMesh::CPUAsset& tree,
                                                DMesh::CPUAsset& grass)
{
    DMesh::CPUAsset treeMesh, grassMesh;
    Box(treeMesh, {-0.3f, 0, -0.3f}, {0.3f, 3, 0.3f}, {0.30f, 0.20f, 0.10f});
    if (mountains)
    {
        Crown(treeMesh, {0, 0}, 2.0f, 1.3f, 4.4f);
        Crown(treeMesh, {0, 0}, 3.0f, 0.9f, 5.4f);
    }
    else
        Box(treeMesh, {-1.3f, 2.2f, -1.3f}, {1.3f, 4.8f, 1.3f}, {0.12f, 0.34f, 0.13f});
    Box(grassMesh, {-0.16f, 0, -0.16f}, {0.16f, 0.55f, 0.16f}, {0.24f, 0.48f, 0.12f});
    FinalizeMesh(treeMesh, "terrain tree");
    FinalizeMesh(grassMesh, "terrain grass");
    tree = std::move(treeMesh);
    grass = std::move(grassMesh);
}

bool TerrainComponent::GenerateMesh(DMesh::CPUAsset& out, bool decorations,
                                    std::string* error, const std::function<bool()>& cancelled) const
{
    if (chunks != 1)
    {
        if (error) *error = "Chunked terrain must be generated one chunk at a time.";
        return false;
    }
    return GenerateChunk(0, 0, out, decorations, error, cancelled);
}

bool TerrainComponent::GenerateChunk(int chunkX, int chunkZ, DMesh::CPUAsset& out, bool decorations,
                                     std::string* error, const std::function<bool()>& cancelled) const
{
    if (!Valid(error))
        return false;
    if (chunkX < 0 || chunkZ < 0 || chunkX >= chunks || chunkZ >= chunks)
    {
        if (error) *error = "Terrain chunk coordinates are outside the map.";
        return false;
    }
    DMesh::CPUAsset asset;
    asset.flags = DMesh::FLAG_HAS_NORMALS | DMesh::FLAG_HAS_COLORS;
    asset.meta.name = "terrain";
    asset.meta.category = "environment";
    auto box = [&](glm::vec3 lo, glm::vec3 hi, glm::vec3 color) { Box(asset, lo, hi, color); };

    const int resolution = GridResolution();
    const float step = size / resolution;
    const int firstX = chunkX * subdivisions;
    const int firstZ = chunkZ * subdivisions;
    const int vertexSide = subdivisions + 1;
    std::vector<uint32_t> grid(static_cast<size_t>(vertexSide) * vertexSide);

    for (int localZ = 0; localZ <= subdivisions; ++localZ)
    {
        if (cancelled && cancelled())
            return false;
        const int gridZ = firstZ + localZ;
        const float z = -size * 0.5f + gridZ * step;
        for (int localX = 0; localX <= subdivisions; ++localX)
        {
            const int gridX = firstX + localX;
            const float x = -size * 0.5f + gridX * step;
            const float y = VertexHeight(x, z);

            const int leftGridX = std::max(0, gridX - 1);
            const int rightGridX = std::min(resolution, gridX + 1);
            const int frontGridZ = std::max(0, gridZ - 1);
            const int backGridZ = std::min(resolution, gridZ + 1);
            const float leftX = -size * 0.5f + leftGridX * step;
            const float rightX = -size * 0.5f + rightGridX * step;
            const float frontZ = -size * 0.5f + frontGridZ * step;
            const float backZ = -size * 0.5f + backGridZ * step;
            const float dhdx = (VertexHeight(rightX, z) - VertexHeight(leftX, z)) /
                               (rightX - leftX);
            const float dhdz = (VertexHeight(x, backZ) - VertexHeight(x, frontZ)) /
                               (backZ - frontZ);
            const glm::vec3 normal = glm::normalize(glm::vec3(-dhdx, 1.0f, -dhdz));

            const float nextX = std::min(x + step, size * 0.5f);
            const float nextZ = std::min(z + step, size * 0.5f);
            const glm::vec3 a(x, y, z);
            const glm::vec3 b(nextX, VertexHeight(nextX, z), z);
            const glm::vec3 c(x, VertexHeight(x, nextZ), nextZ);
            const glm::vec3 color = GroundColor(a, b, c);

            const uint32_t vertexIndex = static_cast<uint32_t>(asset.vertices.size());
            grid[static_cast<size_t>(localZ) * vertexSide + localX] = vertexIndex;
            asset.vertices.push_back({x, y, z, normal.x, normal.y, normal.z,
                                      0, 0, color.r, color.g, color.b});
        }
    }

    for (int localZ = 0; localZ < subdivisions; ++localZ)
    {
        for (int localX = 0; localX < subdivisions; ++localX)
        {
            const uint32_t a = grid[static_cast<size_t>(localZ) * vertexSide + localX];
            const uint32_t b = grid[static_cast<size_t>(localZ) * vertexSide + localX + 1];
            const uint32_t c = grid[static_cast<size_t>(localZ + 1) * vertexSide + localX + 1];
            const uint32_t d = grid[static_cast<size_t>(localZ + 1) * vertexSide + localX];
            asset.indices.push_back(a);
            asset.indices.push_back(c);
            asset.indices.push_back(b);
            asset.indices.push_back(a);
            asset.indices.push_back(d);
            asset.indices.push_back(c);
        }
    }

    if (decorations)
    {
        size_t treeIndex = 0;
        for (const AABB& tree : ChunkTreeBounds(chunkX, chunkZ))
        {
            if ((treeIndex++ % 64) == 0 && cancelled && cancelled()) return false;
            box(tree.min, tree.max, {0.30f,0.20f,0.10f});
            const glm::vec3 center = (tree.min + tree.max) * 0.5f;
            if (mountains)
            {
                Crown(asset, {center.x, center.z}, tree.max.y - 1.0f, 1.3f, tree.max.y + 1.4f);
                Crown(asset, {center.x, center.z}, tree.max.y, 0.9f, tree.max.y + 2.4f);
            }
            else
                box({center.x-1.3f, tree.max.y-0.8f, center.z-1.3f},
                    {center.x+1.3f, tree.max.y+1.8f, center.z+1.3f}, {0.12f,0.34f,0.13f});
        }
        for (int i = 0; i < vegetation; ++i)
        {
            if ((i % 64) == 0 && cancelled && cancelled()) return false;
            const glm::vec2 p = DecorationPosition(i, 513, chunkX, chunkZ);
            float y;
            glm::vec3 normal;
            if (Sample(p.x, p.y, y, normal) && SuitableDecoration(p.x, p.y, y, normal))
                box({p.x-0.16f,y,p.y-0.16f}, {p.x+0.16f,y+0.55f,p.y+0.16f}, {0.24f,0.48f,0.12f});
        }
    }
    DMesh::SubmeshData submesh;
    submesh.name = "terrain";
    submesh.indexCount = static_cast<uint32_t>(asset.indices.size());
    asset.submeshes.push_back(submesh);
    DMeshIO::RecomputeBounds(asset);
    out = std::move(asset);
    return true;
}
