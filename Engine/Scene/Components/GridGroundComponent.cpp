#include "GridGroundComponent.h"

#include "Assets/DMeshLoader.h"

#include <cmath>
#include <limits>
#include <sstream>
#include <utility>

bool GridGroundComponent::Serialize(XmlNode& node) const
{
    std::ostringstream rows;
    for (const auto& row : cells)
        rows << row << '\n';
    node.SetAttribute("tileSize", ComponentXml::FormatFloat(tileSize));
    node.SetAttribute("wallHeight", ComponentXml::FormatFloat(wallHeight));
    node.SetAttribute("seed", std::to_string(seed));
    node.SetAttribute("floorColor", ComponentXml::FormatVec3(floorColor));
    node.SetAttribute("ceilingColor", ComponentXml::FormatVec3(ceilingColor));
    node.SetAttribute("wallColor", ComponentXml::FormatVec3(wallColor));
    node.text = rows.str();
    return true;
}

bool GridGroundComponent::Deserialize(const XmlNode& node, std::string* outError)
{
    if (!ComponentXml::ParseFloat(node, "tileSize", tileSize, outError) ||
        !ComponentXml::ParseFloat(node, "wallHeight", wallHeight, outError) ||
        !ComponentXml::ParseVec3(node, "floorColor", floorColor, outError) ||
        !ComponentXml::ParseVec3(node, "ceilingColor", ceilingColor, outError) ||
        !ComponentXml::ParseVec3(node, "wallColor", wallColor, outError))
        return false;

    if (!ComponentXml::ParseUint32(node, "seed", seed, outError))
        return false;

    cells.clear();
    std::istringstream rowStream(node.text);
    std::string row;
    while (std::getline(rowStream, row))
    {
        if (!row.empty() && row.back() == '\r')
            row.pop_back();
        if (!row.empty())
            cells.push_back(std::move(row));
    }
    if (cells.empty())
    {
        if (outError) *outError = "GridGround requires at least one row.";
        return false;
    }
    return true;
}

namespace
{
    constexpr float PI = 3.14159265359f;

    float HashFloat(uint32_t value)
    {
        value ^= value >> 16;
        value *= 0x7feb352du;
        value ^= value >> 15;
        value *= 0x846ca68bu;
        value ^= value >> 16;
        return static_cast<float>(value & 0xFFFFu) / 65535.0f;
    }

    void PushQuad(DMesh::CPUAsset& asset, uint32_t& seed,
                  const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                  const glm::vec3& baseColor, float jitter)
    {
        auto pushTriangle = [&](const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2) {
            glm::vec3 normal = glm::cross(p1 - p0, p2 - p0);
            float length = glm::length(normal);
            if (length < 1e-6f)
                return;
            normal /= length;

            float colorJitter = (HashFloat(seed++) - 0.5f) * 2.0f * jitter;
            glm::vec3 color = glm::clamp(baseColor + glm::vec3(colorJitter),
                                         glm::vec3(0.0f), glm::vec3(1.0f));
            uint32_t base = static_cast<uint32_t>(asset.vertices.size());
            asset.vertices.push_back({ p0.x, p0.y, p0.z, normal.x, normal.y, normal.z,
                                       0.0f, 0.0f, color.r, color.g, color.b });
            asset.vertices.push_back({ p1.x, p1.y, p1.z, normal.x, normal.y, normal.z,
                                       1.0f, 0.0f, color.r, color.g, color.b });
            asset.vertices.push_back({ p2.x, p2.y, p2.z, normal.x, normal.y, normal.z,
                                       1.0f, 1.0f, color.r, color.g, color.b });
            asset.indices.push_back(base);
            asset.indices.push_back(base + 1);
            asset.indices.push_back(base + 2);
        };

        pushTriangle(a, b, c);
        pushTriangle(a, c, d);
    }
}

bool GridGroundComponent::GenerateMesh(DMesh::CPUAsset& outAsset, std::string* outError,
                                       const std::function<bool()>& cancelled) const
{
    auto isFiniteColor = [](const glm::vec3& color) {
        return std::isfinite(color.x) && std::isfinite(color.y) && std::isfinite(color.z);
    };
    if (cells.empty() || cells.front().empty() ||
        cells.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        cells.front().size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        !std::isfinite(tileSize) || !std::isfinite(wallHeight) ||
        !isFiniteColor(floorColor) || !isFiniteColor(ceilingColor) || !isFiniteColor(wallColor) ||
        tileSize <= 0.0f || wallHeight <= 0.0f)
    {
        if (outError) *outError = "Grid ground requires non-empty cells and positive tile and wall dimensions.";
        return false;
    }

    const size_t width = cells.front().size();
    for (const auto& row : cells)
    {
        if (cancelled && cancelled())
            return false;
        if (row.size() != width)
        {
            if (outError) *outError = "Grid ground rows must all have the same width.";
            return false;
        }
    }

    DMesh::CPUAsset asset;
    asset.flags = DMesh::FLAG_HAS_NORMALS | DMesh::FLAG_HAS_COLORS | DMesh::FLAG_FLAT_SHADED;
    asset.meta.name = "grid_ground";
    asset.meta.category = "environment";
    asset.meta.author = "AmberEngine";

    uint32_t meshSeed = seed;
    const float half = tileSize * 0.5f;
    const float originX = -(static_cast<float>(width) * tileSize) * 0.5f + half;
    const float originZ = -(static_cast<float>(cells.size()) * tileSize) * 0.5f + half;
    auto isSolid = [&](int x, int z) {
        return z < 0 || z >= static_cast<int>(cells.size()) ||
               x < 0 || x >= static_cast<int>(width) ||
               cells[static_cast<size_t>(z)][static_cast<size_t>(x)] == '#';
    };

    auto jitterCorner = [](int x, int z, int y) {
        uint32_t hash = static_cast<uint32_t>(x * 73856093u ^ z * 19349663u ^ y * 83492791u);
        return glm::vec3((HashFloat(hash) - 0.5f) * 0.34f,
                         0.0f,
                         (HashFloat(hash + 17) - 0.5f) * 0.34f);
    };

    for (int z = 0; z < static_cast<int>(cells.size()); ++z)
    {
        for (int x = 0; x < static_cast<int>(width); ++x)
        {
            if ((x % 64 == 0) && cancelled && cancelled())
                return false;
            if (isSolid(x, z))
                continue;

            const glm::vec3 center(originX + x * tileSize, 0.0f, originZ + z * tileSize);
            const float subTile = tileSize * 0.5f;
            for (int subZ = 0; subZ < 2; ++subZ)
            {
                for (int subX = 0; subX < 2; ++subX)
                {
                    float x0 = center.x - half + subX * subTile;
                    float x1 = x0 + subTile;
                    float z0 = center.z - half + subZ * subTile;
                    float z1 = z0 + subTile;
                    float midHeight = (subX == 0 && subZ == 0)
                        ? 0.0f
                        : (HashFloat(meshSeed + subX * 13 + subZ * 29) - 0.5f) * 0.04f;

                    PushQuad(asset, meshSeed,
                             { x0, 0.0f, z1 }, { x1, midHeight, z1 },
                             { x1, 0.0f, z0 }, { x0, midHeight, z0 },
                             floorColor, 0.032f);
                    PushQuad(asset, meshSeed,
                             { x0, wallHeight, z0 }, { x1, wallHeight, z0 },
                             { x1, wallHeight, z1 }, { x0, wallHeight, z1 },
                             ceilingColor, 0.028f);
                }
            }

            auto addWall = [&](int deltaX, int deltaZ) {
                if (!isSolid(x + deltaX, z + deltaZ))
                    return;

                const float middleY = wallHeight * 0.52f;
                glm::vec3 noise = jitterCorner(x * 2 + deltaX, z * 2 + deltaZ, 1) * 0.55f;
                if (deltaX == -1)
                {
                    float edgeX = center.x - half;
                    PushQuad(asset, meshSeed, { edgeX, 0, center.z - half }, { edgeX, 0, center.z + half },
                             { edgeX + noise.x, middleY, center.z + half }, { edgeX + noise.x, middleY, center.z - half }, wallColor, 0.045f);
                    PushQuad(asset, meshSeed, { edgeX + noise.x, middleY, center.z - half }, { edgeX + noise.x, middleY, center.z + half },
                             { edgeX + 0.18f, wallHeight, center.z + half }, { edgeX + 0.18f, wallHeight, center.z - half }, wallColor * 0.86f, 0.045f);
                }
                else if (deltaX == 1)
                {
                    float edgeX = center.x + half;
                    PushQuad(asset, meshSeed, { edgeX, 0, center.z + half }, { edgeX, 0, center.z - half },
                             { edgeX + noise.x, middleY, center.z - half }, { edgeX + noise.x, middleY, center.z + half }, wallColor, 0.045f);
                    PushQuad(asset, meshSeed, { edgeX + noise.x, middleY, center.z + half }, { edgeX + noise.x, middleY, center.z - half },
                             { edgeX - 0.18f, wallHeight, center.z - half }, { edgeX - 0.18f, wallHeight, center.z + half }, wallColor * 0.86f, 0.045f);
                }
                else if (deltaZ == -1)
                {
                    float edgeZ = center.z - half;
                    PushQuad(asset, meshSeed, { center.x + half, 0, edgeZ }, { center.x - half, 0, edgeZ },
                             { center.x - half, middleY, edgeZ + noise.z }, { center.x + half, middleY, edgeZ + noise.z }, wallColor, 0.045f);
                    PushQuad(asset, meshSeed, { center.x + half, middleY, edgeZ + noise.z }, { center.x - half, middleY, edgeZ + noise.z },
                             { center.x - half, wallHeight, edgeZ + 0.18f }, { center.x + half, wallHeight, edgeZ + 0.18f }, wallColor * 0.86f, 0.045f);
                }
                else
                {
                    float edgeZ = center.z + half;
                    PushQuad(asset, meshSeed, { center.x - half, 0, edgeZ }, { center.x + half, 0, edgeZ },
                             { center.x + half, middleY, edgeZ + noise.z }, { center.x - half, middleY, edgeZ + noise.z }, wallColor, 0.045f);
                    PushQuad(asset, meshSeed, { center.x - half, middleY, edgeZ + noise.z }, { center.x + half, middleY, edgeZ + noise.z },
                             { center.x + half, wallHeight, edgeZ - 0.18f }, { center.x - half, wallHeight, edgeZ - 0.18f }, wallColor * 0.86f, 0.045f);
                }
            };

            addWall(-1, 0);
            addWall(1, 0);
            addWall(0, -1);
            addWall(0, 1);
        }
    }

    DMesh::SubmeshData submesh;
    submesh.name = "cave_rock";
    submesh.materialName = "rock";
    submesh.indexCount = static_cast<uint32_t>(asset.indices.size());
    asset.submeshes.push_back(submesh);
    if (asset.indices.empty())
    {
        if (outError) *outError = "Grid ground contains no walkable cells.";
        return false;
    }
    DMeshIO::RecomputeBounds(asset);
    outAsset = std::move(asset);
    return true;
}
