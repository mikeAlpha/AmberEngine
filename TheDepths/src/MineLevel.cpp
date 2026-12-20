#include "MineLevel.h"
#include "Assets/DMeshLoader.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <queue>

namespace
{
    float HashF(uint32_t x)
    {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return static_cast<float>(x & 0xFFFFu) / 65535.0f;
    }

    bool RayIntersectsAABB(const glm::vec3& origin, const glm::vec3& dir, const AABB& box, float maxDist, float& outT)
    {
        float tMin = 0.0f;
        float tMax = maxDist;

        for (int i = 0; i < 3; ++i)
        {
            if (std::fabs(dir[i]) < 1e-6f)
            {
                if (origin[i] < box.min[i] || origin[i] > box.max[i])
                    return false;
            }
            else
            {
                float inv = 1.0f / dir[i];
                float t1 = (box.min[i] - origin[i]) * inv;
                float t2 = (box.max[i] - origin[i]) * inv;
                if (t1 > t2) std::swap(t1, t2);
                tMin = std::max(tMin, t1);
                tMax = std::min(tMax, t2);
                if (tMin > tMax)
                    return false;
            }
        }
        outT = tMin;
        return true;
    }

    void PushQuad(DMesh::CPUAsset& cpu, uint32_t& seed,
                  const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                  const glm::vec3& baseCol, float jitter)
    {
        auto tri = [&](const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2) {
            glm::vec3 n = glm::cross(p1 - p0, p2 - p0);
            float len = glm::length(n);
            if (len < 1e-6f) return;
            n /= len;
            float j = (HashF(seed++) - 0.5f) * 2.0f * jitter;
            glm::vec3 col = glm::clamp(baseCol + glm::vec3(j), glm::vec3(0.0f), glm::vec3(1.0f));
            uint32_t base = static_cast<uint32_t>(cpu.vertices.size());
            cpu.vertices.push_back({ p0.x, p0.y, p0.z, n.x, n.y, n.z, 0.0f, 0.0f, col.r, col.g, col.b });
            cpu.vertices.push_back({ p1.x, p1.y, p1.z, n.x, n.y, n.z, 1.0f, 0.0f, col.r, col.g, col.b });
            cpu.vertices.push_back({ p2.x, p2.y, p2.z, n.x, n.y, n.z, 1.0f, 1.0f, col.r, col.g, col.b });
            cpu.indices.push_back(base + 0);
            cpu.indices.push_back(base + 1);
            cpu.indices.push_back(base + 2);
        };
        tri(a, b, c);
        tri(a, c, d);
    }
}

bool MineLevel::Build(const std::string& assetsDir, std::string* outError)
{
    auto loadOne = [&](const std::string& filename, std::unique_ptr<DMeshModel>& target) -> bool {
        std::string fullPath = assetsDir + "/" + filename;
        std::string err;
        target = DMeshIO::LoadModel(fullPath, "", &err);
        if (!target || !target->IsValid())
        {
            if (outError) *outError = "Failed to load .dmesh asset '" + fullPath + "': " + err;
            return false;
        }
        return true;
    };

    if (!loadOne("ore_vein_gold.dmesh", m_OreGold)) return false;
    if (!loadOne("ore_vein_crystal.dmesh", m_OreCrystal)) return false;
    if (!loadOne("support_pillar.dmesh", m_SupportPillar)) return false;
    if (!loadOne("ceiling_lamp.dmesh", m_CeilingLamp)) return false;
    if (!loadOne("pickaxe.dmesh", m_Pickaxe)) return false;
    if (!loadOne("elevator_cage.dmesh", m_ElevatorCage)) return false;
    if (!loadOne("elevator_door.dmesh", m_ElevatorDoor)) return false;
    if (!loadOne("mine_crate.dmesh", m_Crate)) return false;
    if (!loadOne("stalagmite.dmesh", m_Stalagmite)) return false;
    if (!loadOne("creature.dmesh", m_Creature)) return false;
    if (!loadOne("mine_rail.dmesh", m_MineRail)) return false;
    if (!loadOne("tunnel_straight.dmesh", m_TunnelTile)) return false;

    // Interconnected 11x11 low-poly horror mine map (6m per tile = 66m x 66m)
    // Legend:
    //  '#' = solid rock wall
    //  '.' = open tunnel
    //  'E' = extraction elevator shaft (facing +Z south into the mine)
    //  'P' = player spawn
    //  'G' = gold ore vein (value 1, noise 24m)
    //  'K' = deep crystal vein (value 2, noise 34m)
    //  'L' = ceiling lamp (warm shaft light)
    //  'C' = creature spawn
    //  'R' = mine rail segment (runs N-S)
    //  'B' = crate props
    //  'S' = stalagmite cluster
    m_Grid = {
        "###########",
        "#K..L..G.K#",
        "#.#.###.#.#",
        "#G#..E..#.#",
        "#.#.#P#.#G#",
        "#.L..R..L.#",
        "#.##.R.##.#",
        "#S#..R..#B#",
        "#G#L...L#C#",
        "#...#G#..K#",
        "###########"
    };

    m_Height = static_cast<int>(m_Grid.size());
    m_Width = static_cast<int>(m_Grid[0].size());

    m_WallColliders.clear();
    m_PropColliders.clear();
    m_Props.clear();
    m_Ores.clear();
    m_Lights.clear();
    m_WalkableCells.clear();
    m_TotalOreValue = 0;

    int oreId = 0;
    for (int gz = 0; gz < m_Height; ++gz)
    {
        for (int gx = 0; gx < m_Width; ++gx)
        {
            char ch = m_Grid[gz][gx];
            glm::vec3 center = GridToWorld(gx, gz, 0.0f);
            float half = TILE_SIZE * 0.5f;

            if (ch == '#')
            {
                AABB box;
                box.min = { center.x - half, 0.0f, center.z - half };
                box.max = { center.x + half, WALL_HEIGHT, center.z + half };
                m_WallColliders.push_back(box);
                continue;
            }

            m_WalkableCells.push_back({ gx, gz });

            if (ch == 'E')
            {
                m_ElevatorCenter = center;
                m_ElevatorLeverPos = center + glm::vec3(1.25f, 1.45f, 1.25f);
                // Gate blocks the front opening (+Z face of elevator) when closed
                m_ElevatorDoorCollider.min = { center.x - 1.75f, 0.0f, center.z + 1.55f };
                m_ElevatorDoorCollider.max = { center.x + 1.75f, 3.3f, center.z + 1.95f };
                // Side & back walls of elevator cage
                m_PropColliders.push_back({ { center.x - 1.92f, 0.0f, center.z - 1.92f }, { center.x - 1.65f, 3.6f, center.z + 1.85f } });
                m_PropColliders.push_back({ { center.x + 1.65f, 0.0f, center.z - 1.92f }, { center.x + 1.92f, 3.6f, center.z + 1.85f } });
                m_PropColliders.push_back({ { center.x - 1.85f, 0.0f, center.z - 1.92f }, { center.x + 1.85f, 3.6f, center.z - 1.65f } });

                // Warm overhead shaft light + green beacon
                m_Lights.push_back({ center + glm::vec3(0.0f, 3.15f, 0.0f), { 0.85f, 0.96f, 0.80f }, 16.0f, 1.15f, false, 0.0f });
            }
            else if (ch == 'P')
            {
                m_PlayerSpawn = center;
                m_Props.push_back({ "mine_rail", center, 0.0f, { 1.0f, 1.0f, 1.0f } });
                m_Props.push_back({ "support_pillar", center + glm::vec3(0.0f, 0.0f, 2.2f), 0.0f, { 1.0f, 1.0f, 1.0f } });
            }
            else if (ch == 'R')
            {
                m_Props.push_back({ "mine_rail", center, 0.0f, { 1.0f, 1.0f, 1.0f } });
                if (gz == 6)
                    m_Props.push_back({ "support_pillar", center, 0.0f, { 1.0f, 1.0f, 1.0f } });
            }
            else if (ch == 'L')
            {
                m_Props.push_back({ "ceiling_lamp", center + glm::vec3(0.0f, WALL_HEIGHT, 0.0f), 0.0f, { 1.0f, 1.0f, 1.0f } });
                m_Props.push_back({ "support_pillar", center + glm::vec3(0.0f, 0.0f, 0.0f), (gx % 2 == 0) ? 1.5708f : 0.0f, { 1.0f, 1.0f, 1.0f } });
                MineLight light;
                light.position = center + glm::vec3(0.0f, WALL_HEIGHT - 0.85f, 0.0f);
                light.color = { 1.0f, 0.68f, 0.30f };
                light.radius = 14.5f;
                light.baseIntensity = 1.05f;
                light.flickers = ((gx + gz) % 2 == 0);
                light.phase = static_cast<float>(gx * 3 + gz * 7);
                m_Lights.push_back(light);
            }
            else if (ch == 'G' || ch == 'K')
            {
                bool isCrystal = (ch == 'K');
                const auto& meta = isCrystal ? m_OreCrystal->GetMeta() : m_OreGold->GetMeta();
                MineOreNode node;
                node.id = oreId++;
                node.position = center;
                node.rotationY = static_cast<float>((gx * 57 + gz * 91) % 360) * 0.0174533f;
                node.scale = isCrystal ? 1.15f : 1.05f;
                node.isCrystal = isCrystal;
                node.maxHits = meta.maxHits > 0 ? meta.maxHits : (isCrystal ? 4 : 3);
                node.hitsRemaining = node.maxHits;
                node.oreValue = meta.oreValue > 0 ? meta.oreValue : (isCrystal ? 2 : 1);
                node.noiseRadius = meta.noiseRadius > 0.0f ? meta.noiseRadius : (isCrystal ? 34.0f : 24.0f);
                node.collider.min = center + glm::vec3(-0.82f, 0.0f, -0.82f);
                node.collider.max = center + glm::vec3( 0.82f, 1.55f,  0.82f);
                m_Ores.push_back(node);
                m_TotalOreValue += node.oreValue;

                m_Lights.push_back({
                    center + glm::vec3(0.0f, 1.1f, 0.0f),
                    isCrystal ? glm::vec3(0.18f, 0.78f, 0.95f) : glm::vec3(0.95f, 0.68f, 0.16f),
                    isCrystal ? 7.5f : 5.5f,
                    isCrystal ? 0.85f : 0.60f,
                    false,
                    0.0f
                });
            }
            else if (ch == 'C')
            {
                m_CreatureSpawn = center;
            }
            else if (ch == 'B')
            {
                glm::vec3 p = center + glm::vec3(1.6f, 0.0f, -1.3f);
                m_Props.push_back({ "mine_crate", p, 0.35f, { 1.0f, 1.0f, 1.0f } });
                m_Props.push_back({ "mine_crate", p + glm::vec3(-0.95f, 0.0f, 0.25f), -0.25f, { 0.88f, 0.88f, 0.88f } });
                m_PropColliders.push_back({ p + glm::vec3(-1.4f, 0.0f, -0.5f), p + glm::vec3(0.55f, 1.0f, 0.65f) });
            }
            else if (ch == 'S')
            {
                glm::vec3 p = center + glm::vec3(-1.7f, 0.0f, 1.5f);
                m_Props.push_back({ "stalagmite", p, 0.8f, { 1.1f, 1.25f, 1.1f } });
                m_PropColliders.push_back({ p + glm::vec3(-0.6f, 0.0f, -0.6f), p + glm::vec3(0.6f, 1.8f, 0.6f) });
            }
        }
    }

    // Add a couple of atmospheric support arches in side tunnels
    m_Props.push_back({ "support_pillar", GridToWorld(1, 4, 0.0f), 0.0f, { 1.0f, 1.0f, 1.0f } });
    m_Props.push_back({ "support_pillar", GridToWorld(9, 4, 0.0f), 0.0f, { 1.0f, 1.0f, 1.0f } });

    BuildCaveMesh();
    std::cout << "[MineLevel] Built " << m_Width << "x" << m_Height << " mine ("
              << m_Ores.size() << " ore nodes, total ore=" << m_TotalOreValue
              << ", " << m_Lights.size() << " lights)\n";
    return true;
}

void MineLevel::ResetOres()
{
    for (auto& o : m_Ores)
    {
        o.depleted = false;
        o.hitsRemaining = o.maxHits;
        o.hitFlash = 0.0f;
        o.shakeTimer = 0.0f;
    }
}

void MineLevel::BuildCaveMesh()
{
    DMesh::CPUAsset cpu;
    cpu.flags = DMesh::FLAG_HAS_NORMALS | DMesh::FLAG_HAS_COLORS | DMesh::FLAG_FLAT_SHADED;
    cpu.meta.name = "mine_cave_shell";
    cpu.meta.category = "environment";

    uint32_t seed = 9001;
    const float half = TILE_SIZE * 0.5f;

    glm::vec3 floorCol{ 0.14f, 0.135f, 0.155f };
    glm::vec3 ceilCol{ 0.11f, 0.105f, 0.125f };
    glm::vec3 wallCol{ 0.21f, 0.19f, 0.205f };

    auto jitterCorner = [&](int gx, int gz, int iy) -> glm::vec3 {
        uint32_t h = static_cast<uint32_t>(gx * 73856093u ^ gz * 19349663u ^ iy * 83492791u);
        return {
            (HashF(h) - 0.5f) * 0.34f,
            0.0f,
            (HashF(h + 17) - 0.5f) * 0.34f
        };
    };

    for (int gz = 0; gz < m_Height; ++gz)
    {
        for (int gx = 0; gx < m_Width; ++gx)
        {
            if (IsSolidAt(gx, gz)) continue;
            glm::vec3 c = GridToWorld(gx, gz, 0.0f);

            // Subdivided low-poly floor & ceiling (2x2 quads per tile)
            const float sub = TILE_SIZE * 0.5f;
            for (int sz = 0; sz < 2; ++sz)
            {
                for (int sx = 0; sx < 2; ++sx)
                {
                    float x0 = c.x - half + sx * sub;
                    float x1 = x0 + sub;
                    float z0 = c.z - half + sz * sub;
                    float z1 = z0 + sub;
                    float hMid = (sx == 0 && sz == 0) ? 0.0f : (HashF(seed + sx * 13 + sz * 29) - 0.5f) * 0.04f;
                    PushQuad(cpu, seed,
                             { x0, 0.0f, z1 }, { x1, hMid, z1 }, { x1, 0.0f, z0 }, { x0, hMid, z0 },
                             floorCol, 0.032f);
                    PushQuad(cpu, seed,
                             { x0, WALL_HEIGHT, z0 }, { x1, WALL_HEIGHT, z0 }, { x1, WALL_HEIGHT, z1 }, { x0, WALL_HEIGHT, z1 },
                             ceilCol, 0.028f);
                }
            }

            // Faceted wall faces against adjacent solid cells
            auto addWall = [&](int dx, int dz) {
                if (!IsSolidAt(gx + dx, gz + dz)) return;
                float midY = WALL_HEIGHT * 0.52f;
                glm::vec3 nJ = jitterCorner(gx * 2 + dx, gz * 2 + dz, 1) * 0.55f;

                if (dx == -1) // West wall (+X normal)
                {
                    float x = c.x - half;
                    PushQuad(cpu, seed, { x, 0, c.z - half }, { x, 0, c.z + half }, { x + nJ.x, midY, c.z + half }, { x + nJ.x, midY, c.z - half }, wallCol, 0.045f);
                    PushQuad(cpu, seed, { x + nJ.x, midY, c.z - half }, { x + nJ.x, midY, c.z + half }, { x + 0.18f, WALL_HEIGHT, c.z + half }, { x + 0.18f, WALL_HEIGHT, c.z - half }, wallCol * 0.86f, 0.045f);
                }
                else if (dx == 1) // East wall (-X normal)
                {
                    float x = c.x + half;
                    PushQuad(cpu, seed, { x, 0, c.z + half }, { x, 0, c.z - half }, { x + nJ.x, midY, c.z - half }, { x + nJ.x, midY, c.z + half }, wallCol, 0.045f);
                    PushQuad(cpu, seed, { x + nJ.x, midY, c.z + half }, { x + nJ.x, midY, c.z - half }, { x - 0.18f, WALL_HEIGHT, c.z - half }, { x - 0.18f, WALL_HEIGHT, c.z + half }, wallCol * 0.86f, 0.045f);
                }
                else if (dz == -1) // North wall (+Z normal)
                {
                    float z = c.z - half;
                    PushQuad(cpu, seed, { c.x + half, 0, z }, { c.x - half, 0, z }, { c.x - half, midY, z + nJ.z }, { c.x + half, midY, z + nJ.z }, wallCol, 0.045f);
                    PushQuad(cpu, seed, { c.x + half, midY, z + nJ.z }, { c.x - half, midY, z + nJ.z }, { c.x - half, WALL_HEIGHT, z + 0.18f }, { c.x + half, WALL_HEIGHT, z + 0.18f }, wallCol * 0.86f, 0.045f);
                }
                else if (dz == 1) // South wall (-Z normal)
                {
                    float z = c.z + half;
                    PushQuad(cpu, seed, { c.x - half, 0, z }, { c.x + half, 0, z }, { c.x + half, midY, z + nJ.z }, { c.x - half, midY, z + nJ.z }, wallCol, 0.045f);
                    PushQuad(cpu, seed, { c.x - half, midY, z + nJ.z }, { c.x + half, midY, z + nJ.z }, { c.x + half, WALL_HEIGHT, z - 0.18f }, { c.x - half, WALL_HEIGHT, z - 0.18f }, wallCol * 0.86f, 0.045f);
                }
            };
            addWall(-1, 0);
            addWall(1, 0);
            addWall(0, -1);
            addWall(0, 1);
        }
    }

    DMesh::SubmeshData sm;
    sm.name = "cave_rock";
    sm.materialName = "rock";
    sm.indexOffset = 0;
    sm.indexCount = static_cast<uint32_t>(cpu.indices.size());
    cpu.submeshes.push_back(sm);
    DMeshIO::RecomputeBounds(cpu);

    m_CaveShell = std::make_unique<DMeshModel>();
    m_CaveShell->Upload(cpu);
}

bool MineLevel::IsInsideGrid(int gx, int gz) const
{
    return gx >= 0 && gx < m_Width && gz >= 0 && gz < m_Height;
}

bool MineLevel::IsSolidAt(int gx, int gz) const
{
    if (!IsInsideGrid(gx, gz)) return true;
    return m_Grid[gz][gx] == '#';
}

glm::vec3 MineLevel::GridToWorld(int gx, int gz, float y) const
{
    float ox = -(m_Width * TILE_SIZE) * 0.5f + TILE_SIZE * 0.5f;
    float oz = -(m_Height * TILE_SIZE) * 0.5f + TILE_SIZE * 0.5f;
    return { ox + gx * TILE_SIZE, y, oz + gz * TILE_SIZE };
}

glm::ivec2 MineLevel::WorldToGrid(const glm::vec3& pos) const
{
    float ox = -(m_Width * TILE_SIZE) * 0.5f;
    float oz = -(m_Height * TILE_SIZE) * 0.5f;
    int gx = static_cast<int>(std::floor((pos.x - ox) / TILE_SIZE));
    int gz = static_cast<int>(std::floor((pos.z - oz) / TILE_SIZE));
    return { gx, gz };
}

glm::vec3 MineLevel::ResolveCircleCollision(const glm::vec3& currentPos, const glm::vec3& desiredPos, float radius, bool doorClosed) const
{
    auto collides = [&](const glm::vec3& p) -> bool {
        for (const auto& box : m_WallColliders)
            if (box.IntersectsCircleXZ(p, radius)) return true;
        for (const auto& box : m_PropColliders)
            if (box.IntersectsCircleXZ(p, radius)) return true;
        for (const auto& ore : m_Ores)
            if (!ore.depleted && ore.collider.IntersectsCircleXZ(p, radius)) return true;
        if (doorClosed && m_ElevatorDoorCollider.IntersectsCircleXZ(p, radius))
            return true;
        return false;
    };

    glm::vec3 result = currentPos;
    glm::vec3 tryX = { desiredPos.x, currentPos.y, currentPos.z };
    if (!collides(tryX))
        result.x = desiredPos.x;

    glm::vec3 tryZ = { result.x, currentPos.y, desiredPos.z };
    if (!collides(tryZ))
        result.z = desiredPos.z;

    return result;
}

bool MineLevel::HasLineOfSight(const glm::vec3& from, const glm::vec3& to) const
{
    glm::vec3 delta = to - from;
    float dist = glm::length(delta);
    if (dist < 0.05f) return true;
    glm::vec3 dir = delta / dist;
    float hitT = 0.0f;
    for (const auto& box : m_WallColliders)
    {
        if (RayIntersectsAABB(from, dir, box, dist, hitT))
            return false;
    }
    return true;
}

bool MineLevel::RaycastOre(const glm::vec3& origin, const glm::vec3& dir, float maxDist, int& outOreIndex, float& outHitDist) const
{
    outOreIndex = -1;
    outHitDist = FLT_MAX;
    for (size_t i = 0; i < m_Ores.size(); ++i)
    {
        if (m_Ores[i].depleted) continue;
        float t = 0.0f;
        if (RayIntersectsAABB(origin, dir, m_Ores[i].collider, maxDist, t) && t < outHitDist)
        {
            outHitDist = t;
            outOreIndex = static_cast<int>(i);
        }
    }
    // Check if a wall blocks the ore closer than hitDist
    if (outOreIndex >= 0)
    {
        float wt = 0.0f;
        for (const auto& box : m_WallColliders)
        {
            if (RayIntersectsAABB(origin, dir, box, outHitDist, wt))
            {
                outOreIndex = -1;
                return false;
            }
        }
        return true;
    }
    return false;
}

std::vector<glm::vec3> MineLevel::FindPath(const glm::vec3& start, const glm::vec3& goal) const
{
    glm::ivec2 s = WorldToGrid(start);
    glm::ivec2 g = WorldToGrid(goal);
    if (!IsInsideGrid(s.x, s.y) || !IsInsideGrid(g.x, g.y) || IsSolidAt(g.x, g.y))
        return {};

    if (s == g)
        return { GridToWorld(g.x, g.y, 0.0f) };

    const int total = m_Width * m_Height;
    auto idx = [&](int x, int z) { return z * m_Width + x; };
    std::vector<int> parent(total, -1);
    std::vector<bool> visited(total, false);
    std::queue<glm::ivec2> q;

    q.push(s);
    visited[idx(s.x, s.y)] = true;

    const int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    bool found = false;
    while (!q.empty())
    {
        glm::ivec2 cur = q.front();
        q.pop();
        if (cur == g)
        {
            found = true;
            break;
        }
        for (const auto& d : dirs)
        {
            int nx = cur.x + d[0];
            int nz = cur.y + d[1];
            if (!IsInsideGrid(nx, nz) || IsSolidAt(nx, nz)) continue;
            int ni = idx(nx, nz);
            if (!visited[ni])
            {
                visited[ni] = true;
                parent[ni] = idx(cur.x, cur.y);
                q.push({ nx, nz });
            }
        }
    }

    if (!found) return {};

    std::vector<glm::vec3> path;
    int curIdx = idx(g.x, g.y);
    int startIdx = idx(s.x, s.y);
    while (curIdx != startIdx && curIdx != -1)
    {
        int x = curIdx % m_Width;
        int z = curIdx / m_Width;
        path.push_back(GridToWorld(x, z, 0.0f));
        curIdx = parent[curIdx];
    }
    std::reverse(path.begin(), path.end());
    return path;
}

glm::vec3 MineLevel::GetRandomPatrolPoint(int avoidGx, int avoidGz) const
{
    if (m_WalkableCells.empty()) return { 0.0f, 0.0f, 0.0f };
    for (int tries = 0; tries < 16; ++tries)
    {
        const auto& cell = m_WalkableCells[std::rand() % m_WalkableCells.size()];
        if (std::abs(cell.x - avoidGx) + std::abs(cell.y - avoidGz) >= 3)
            return GridToWorld(cell.x, cell.y, 0.0f);
    }
    const auto& cell = m_WalkableCells[std::rand() % m_WalkableCells.size()];
    return GridToWorld(cell.x, cell.y, 0.0f);
}

DMeshModel* MineLevel::GetModel(const std::string& key) const
{
    if (key == "ore_vein_gold") return m_OreGold.get();
    if (key == "ore_vein_crystal") return m_OreCrystal.get();
    if (key == "support_pillar") return m_SupportPillar.get();
    if (key == "ceiling_lamp") return m_CeilingLamp.get();
    if (key == "pickaxe") return m_Pickaxe.get();
    if (key == "elevator_cage") return m_ElevatorCage.get();
    if (key == "elevator_door") return m_ElevatorDoor.get();
    if (key == "mine_crate") return m_Crate.get();
    if (key == "stalagmite") return m_Stalagmite.get();
    if (key == "creature") return m_Creature.get();
    if (key == "mine_rail") return m_MineRail.get();
    if (key == "tunnel_straight") return m_TunnelTile.get();
    return nullptr;
}

std::vector<std::pair<std::string, DMeshModel*>> MineLevel::GetAllLoadedModels() const
{
    return {
        { "ore_vein_gold", m_OreGold.get() },
        { "ore_vein_crystal", m_OreCrystal.get() },
        { "support_pillar", m_SupportPillar.get() },
        { "ceiling_lamp", m_CeilingLamp.get() },
        { "pickaxe", m_Pickaxe.get() },
        { "elevator_cage", m_ElevatorCage.get() },
        { "elevator_door", m_ElevatorDoor.get() },
        { "mine_crate", m_Crate.get() },
        { "stalagmite", m_Stalagmite.get() },
        { "creature", m_Creature.get() },
        { "mine_rail", m_MineRail.get() },
        { "tunnel_straight", m_TunnelTile.get() }
    };
}
