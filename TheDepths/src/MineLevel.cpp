#include "MineLevel.h"
#include "Assets/DMeshLoader.h"
#include "Scene/Components/GridGroundComponent.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <queue>

namespace
{
}

bool MineLevel::LoadModels(const std::string& assetsDir, std::string* outError)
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
    if (!loadOne("pickaxe_2.dmesh", m_Pickaxe)) return false;
    if (!loadOne("elevator_cage.dmesh", m_ElevatorCage)) return false;
    if (!loadOne("elevator_door.dmesh", m_ElevatorDoor)) return false;
    if (!loadOne("mine_crate.dmesh", m_Crate)) return false;
    if (!loadOne("stalagmite.dmesh", m_Stalagmite)) return false;
    if (!loadOne("creature.dmesh", m_Creature)) return false;
    if (!loadOne("mine_rail.dmesh", m_MineRail)) return false;
    if (!loadOne("tunnel_straight.dmesh", m_TunnelTile)) return false;
    return true;
}

bool MineLevel::Build(const std::string& assetsDir, std::string* outError)
{
    m_Scene.Clear();
    m_OwnedCaveShell.reset();
    m_CaveShell = nullptr;
    if (!LoadModels(assetsDir, outError))
        return false;

    m_Scene.SetName("The Depths");
    m_OreObjects.clear();

    size_t propId = 0;
    size_t lightId = 0;
    auto addModelObject = [&](const std::string& key, const glm::vec3& position,
                              float rotationY, const glm::vec3& scale,
                              const std::string& name = std::string()) -> SceneObject& {
        const std::string objectName = name.empty() ? "prop-" + std::to_string(propId++) : name;
        SceneObject& object = m_Scene.CreateObject(objectName);
        auto* transform = object.GetComponent<TransformComponent>();
        transform->Position = position;
        transform->Rotation.y = rotationY;
        transform->Scale = scale;
        auto& render = object.AddComponent<RenderComponent>();
        render.DMeshPtr = GetModel(key);
        if (render.DMeshPtr)
            render.AssetPath = std::filesystem::path(render.DMeshPtr->GetSourcePath()).filename().string();
        return object;
    };
    auto addLight = [&](const glm::vec3& position, const glm::vec3& color,
                        float radius, float intensity, bool flickers, float phase) {
        SceneObject& object = m_Scene.CreateObject("light-" + std::to_string(lightId++));
        object.GetComponent<TransformComponent>()->Position = position;
        auto& light = object.AddComponent<MineLightComponent>();
        light.color = color;
        light.radius = radius;
        light.baseIntensity = intensity;
        light.flickers = flickers;
        light.phase = phase;
    };
    size_t colliderId = 0;
    auto addCollider = [&](const AABB& bounds, bool blocksLineOfSight, bool onlyWhenDoorClosed = false) -> MineColliderComponent& {
        SceneObject& object = m_Scene.CreateObject("collider-" + std::to_string(colliderId++));
        auto& collider = object.AddComponent<MineColliderComponent>();
        collider.bounds = bounds;
        collider.blocksLineOfSight = blocksLineOfSight;
        collider.onlyWhenElevatorDoorClosed = onlyWhenDoorClosed;
        return collider;
    };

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
                addCollider(box, true);
                continue;
            }

            m_WalkableCells.push_back({ gx, gz });

            if (ch == 'E')
            {
                m_ElevatorCenter = center;
                m_ElevatorLeverPos = center + glm::vec3(1.25f, 1.45f, 1.25f);
                // Gate blocks the front opening (+Z face of elevator) when closed
                AABB doorCollider;
                doorCollider.min = { center.x - 1.75f, 0.0f, center.z + 1.55f };
                doorCollider.max = { center.x + 1.75f, 3.3f, center.z + 1.95f };
                addCollider(doorCollider, false, true);
                // Side & back walls of elevator cage
                addCollider({ { center.x - 1.92f, 0.0f, center.z - 1.92f }, { center.x - 1.65f, 3.6f, center.z + 1.85f } }, false);
                addCollider({ { center.x + 1.65f, 0.0f, center.z - 1.92f }, { center.x + 1.92f, 3.6f, center.z + 1.85f } }, false);
                addCollider({ { center.x - 1.85f, 0.0f, center.z - 1.92f }, { center.x + 1.85f, 3.6f, center.z - 1.65f } }, false);

                // Warm overhead shaft light + green beacon
                addLight(center + glm::vec3(0.0f, 3.15f, 0.0f),
                         { 0.85f, 0.96f, 0.80f }, 16.0f, 1.15f, false, 0.0f);
            }
            else if (ch == 'P')
            {
                m_PlayerSpawn = center;
                addModelObject("mine_rail", center, 0.0f, glm::vec3(1.0f));
                addModelObject("support_pillar", center + glm::vec3(0.0f, 0.0f, 2.2f), 0.0f, glm::vec3(1.0f));
            }
            else if (ch == 'R')
            {
                addModelObject("mine_rail", center, 0.0f, glm::vec3(1.0f));
                if (gz == 6)
                    addModelObject("support_pillar", center, 0.0f, glm::vec3(1.0f));
            }
            else if (ch == 'L')
            {
                addModelObject("ceiling_lamp", center + glm::vec3(0.0f, WALL_HEIGHT, 0.0f), 0.0f, glm::vec3(1.0f));
                addModelObject("support_pillar", center, (gx % 2 == 0) ? 1.5708f : 0.0f, glm::vec3(1.0f));
                addLight(center + glm::vec3(0.0f, WALL_HEIGHT - 0.85f, 0.0f),
                         { 1.0f, 0.68f, 0.30f }, 14.5f, 1.05f,
                         ((gx + gz) % 2 == 0), static_cast<float>(gx * 3 + gz * 7));
            }
            else if (ch == 'G' || ch == 'K')
            {
                bool isCrystal = (ch == 'K');
                const auto& meta = isCrystal ? m_OreCrystal->GetMeta() : m_OreGold->GetMeta();
                const int id = oreId++;
                const float rotationY = static_cast<float>((gx * 57 + gz * 91) % 360) * 0.0174533f;
                const float scale = isCrystal ? 1.15f : 1.05f;
                SceneObject& oreObject = addModelObject(
                    isCrystal ? "ore_vein_crystal" : "ore_vein_gold",
                    center, rotationY, glm::vec3(scale), "ore-" + std::to_string(id));
                auto& ore = oreObject.AddComponent<MineOreComponent>();
                ore.id = id;
                ore.isCrystal = isCrystal;
                ore.maxHits = meta.maxHits > 0 ? meta.maxHits : (isCrystal ? 4 : 3);
                ore.hitsRemaining = ore.maxHits;
                ore.oreValue = meta.oreValue > 0 ? meta.oreValue : (isCrystal ? 2 : 1);
                ore.noiseRadius = meta.noiseRadius > 0.0f ? meta.noiseRadius : (isCrystal ? 34.0f : 24.0f);
                ore.collider.min = center + glm::vec3(-0.82f, 0.0f, -0.82f);
                ore.collider.max = center + glm::vec3(0.82f, 1.55f, 0.82f);
                m_OreObjects.push_back(&oreObject);
                m_TotalOreValue += ore.oreValue;

                addLight(center + glm::vec3(0.0f, 1.1f, 0.0f),
                         isCrystal ? glm::vec3(0.18f, 0.78f, 0.95f) : glm::vec3(0.95f, 0.68f, 0.16f),
                         isCrystal ? 7.5f : 5.5f, isCrystal ? 0.85f : 0.60f, false, 0.0f);
            }
            else if (ch == 'C')
            {
                m_CreatureSpawn = center;
            }
            else if (ch == 'B')
            {
                glm::vec3 p = center + glm::vec3(1.6f, 0.0f, -1.3f);
                SceneObject& crate = addModelObject("mine_crate", p, 0.35f, glm::vec3(1.0f));
                addModelObject("mine_crate", p + glm::vec3(-0.95f, 0.0f, 0.25f), -0.25f, glm::vec3(0.88f));
                AABB crateBounds;
                crateBounds.min = p + glm::vec3(-1.4f, 0.0f, -0.5f);
                crateBounds.max = p + glm::vec3(0.55f, 1.0f, 0.65f);
                auto& crateCollider = crate.AddComponent<MineColliderComponent>();
                crateCollider.bounds = crateBounds;
            }
            else if (ch == 'S')
            {
                glm::vec3 p = center + glm::vec3(-1.7f, 0.0f, 1.5f);
                SceneObject& stalagmite = addModelObject("stalagmite", p, 0.8f, { 1.1f, 1.25f, 1.1f });
                auto& stalagmiteCollider = stalagmite.AddComponent<MineColliderComponent>();
                stalagmiteCollider.bounds.min = p + glm::vec3(-0.6f, 0.0f, -0.6f);
                stalagmiteCollider.bounds.max = p + glm::vec3(0.6f, 1.8f, 0.6f);
            }
        }
    }

    // Add a couple of atmospheric support arches in side tunnels
    addModelObject("support_pillar", GridToWorld(1, 4, 0.0f), 0.0f, glm::vec3(1.0f));
    addModelObject("support_pillar", GridToWorld(9, 4, 0.0f), 0.0f, glm::vec3(1.0f));

    if (!BuildCaveMesh(outError))
        return false;

    addModelObject("elevator_cage", m_ElevatorCenter, 0.0f, glm::vec3(1.0f), "elevator-cage");
    addModelObject("elevator_door", m_ElevatorCenter + glm::vec3(0.0f, 0.0f, 1.76f),
                   0.0f, glm::vec3(1.0f), "elevator-door");
    SceneObject& pickaxe = addModelObject("pickaxe", glm::vec3(0.0f), 0.0f, glm::vec3(0.68f), "pickaxe-viewmodel");
    pickaxe.GetComponent<RenderComponent>()->RenderInScene = false;

    std::cout << "[MineLevel] Built " << m_Width << "x" << m_Height << " mine ("
              << m_OreObjects.size() << " ore nodes, total ore=" << m_TotalOreValue
              << ", " << lightId << " lights)\n";
    return true;
}

bool MineLevel::SaveScene(const std::string& scenePath, std::string* outError) const
{
    if (m_Scene.GetObjects().empty())
    {
        if (outError) *outError = "Cannot save an empty MineLevel scene.";
        return false;
    }
    return m_Scene.SaveToFile(scenePath, outError);
}

bool MineLevel::LoadScene(const std::string& scenePath, const std::string& assetsDir,
                          Shader* shader, std::string* outError)
{
    m_OwnedCaveShell.reset();
    m_CaveShell = nullptr;
    m_OreObjects.clear();
    m_WalkableCells.clear();
    m_Grid.clear();
    m_Width = 0;
    m_Height = 0;
    m_TotalOreValue = 0;

    if (!LoadModels(assetsDir, outError))
        return false;
    if (!m_Scene.LoadFromFile(scenePath, outError))
        return false;

    const GridGroundComponent* grid = nullptr;
    SceneObject* gridObject = nullptr;
    for (const auto& object : m_Scene.GetObjects())
    {
        for (const auto& component : object->GetComponents())
        {
            if (const auto* candidate = dynamic_cast<const GridGroundComponent*>(component.get()))
            {
                if (grid)
                {
                    if (outError) *outError = "The mine .dscene must contain exactly one GridGround component.";
                    return false;
                }
                grid = candidate;
                gridObject = object.get();
            }
        }
    }

    if (!grid || grid->cells.empty() || grid->cells.front().empty() ||
        grid->cells.size() > static_cast<size_t>(std::numeric_limits<int>::max()) ||
        grid->cells.front().size() > static_cast<size_t>(std::numeric_limits<int>::max()))
    {
        if (outError) *outError = "The mine .dscene requires a non-empty, valid GridGround component.";
        return false;
    }

    m_Grid = grid->cells;
    m_Height = static_cast<int>(m_Grid.size());
    m_Width = static_cast<int>(m_Grid.front().size());

    int playerSpawnCount = 0;
    int creatureSpawnCount = 0;
    int elevatorCount = 0;
    for (int gz = 0; gz < m_Height; ++gz)
    {
        const auto& row = m_Grid[static_cast<size_t>(gz)];
        if (row.size() != static_cast<size_t>(m_Width))
        {
            if (outError) *outError = "The mine .dscene GridGround rows must all have the same width.";
            return false;
        }
        for (int gx = 0; gx < m_Width; ++gx)
        {
            const char cell = row[static_cast<size_t>(gx)];
            if (std::string("#.EPGKLCRBS").find(cell) == std::string::npos)
            {
                if (outError) *outError = "Unsupported cell '" + std::string(1, cell) +
                                          "' in the mine .dscene GridGround.";
                return false;
            }
            if (cell == '#')
                continue;

            m_WalkableCells.push_back({ gx, gz });
            const glm::vec3 center = GridToWorld(gx, gz, 0.0f);
            if (cell == 'P')
            {
                m_PlayerSpawn = center;
                ++playerSpawnCount;
            }
            else if (cell == 'C')
            {
                m_CreatureSpawn = center;
                ++creatureSpawnCount;
            }
            else if (cell == 'E')
            {
                m_ElevatorCenter = center;
                ++elevatorCount;
            }
        }
    }

    if (playerSpawnCount != 1 || creatureSpawnCount != 1 || elevatorCount != 1)
    {
        if (outError) *outError = "The mine .dscene GridGround must contain exactly one P, C, and E cell.";
        return false;
    }
    m_ElevatorLeverPos = m_ElevatorCenter + glm::vec3(1.25f, 1.45f, 1.25f);

    if (!m_Scene.FindObject("elevator-cage") ||
        !m_Scene.FindObject("elevator-door") ||
        !m_Scene.FindObject("pickaxe-viewmodel"))
    {
        if (outError) *outError = "The mine .dscene is missing elevator-cage, elevator-door, or pickaxe-viewmodel.";
        return false;
    }

    if (!m_Scene.LoadAssets(assetsDir, shader, outError))
        return false;

    auto* groundRender = gridObject->GetComponent<RenderComponent>();
    if (!groundRender || !groundRender->DMeshPtr)
    {
        if (outError) *outError = "The mine .dscene GridGround did not produce a render mesh.";
        return false;
    }
    m_CaveShell = groundRender->DMeshPtr;

    for (const auto& object : m_Scene.GetObjects())
    {
        if (object->GetComponent<MineOreComponent>())
        {
            auto* ore = object->GetComponent<MineOreComponent>();
            m_OreObjects.push_back(object.get());
            m_TotalOreValue += ore->oreValue;
        }
    }

    return true;
}

void MineLevel::ResetOres()
{
    for (SceneObject* object : m_OreObjects)
    {
        auto* o = object->GetComponent<MineOreComponent>();
        o->depleted = false;
        o->hitsRemaining = o->maxHits;
        o->hitFlash = 0.0f;
        o->shakeTimer = 0.0f;
    }
}

bool MineLevel::BuildCaveMesh(std::string* outError)
{
    SceneObject& ground = m_Scene.CreateObject("cave-shell");
    auto& grid = ground.AddComponent<GridGroundComponent>();
    grid.cells = m_Grid;
    grid.tileSize = TILE_SIZE;
    grid.wallHeight = WALL_HEIGHT;

    DMesh::CPUAsset cpu;
    if (!grid.GenerateMesh(cpu, outError))
        return false;

    m_OwnedCaveShell = std::make_unique<DMeshModel>();
    m_OwnedCaveShell->Upload(cpu);
    m_CaveShell = m_OwnedCaveShell.get();

    auto& render = ground.AddComponent<RenderComponent>();
    render.DMeshPtr = m_CaveShell;
    render.UseDMeshEmissive = false;
    return true;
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
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* collider = object->GetComponent<MineColliderComponent>();
            if (collider && collider->blocksPlayer &&
                (!collider->onlyWhenElevatorDoorClosed || doorClosed) &&
                collider->bounds.IntersectsCircleXZ(p, radius))
                return true;

            const auto* ore = object->GetComponent<MineOreComponent>();
            if (ore && !ore->depleted && ore->collider.IntersectsCircleXZ(p, radius))
                return true;
        }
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
    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* collider = object->GetComponent<MineColliderComponent>();
        if (collider && collider->blocksLineOfSight &&
            collider->bounds.IntersectsRay(from, dir, dist, hitT))
            return false;
    }
    return true;
}

bool MineLevel::RaycastOre(const glm::vec3& origin, const glm::vec3& dir, float maxDist, int& outOreIndex, float& outHitDist) const
{
    outOreIndex = -1;
    outHitDist = FLT_MAX;
    for (size_t i = 0; i < m_OreObjects.size(); ++i)
    {
        const auto* ore = m_OreObjects[i]->GetComponent<MineOreComponent>();
        if (ore->depleted) continue;
        float t = 0.0f;
        if (ore->collider.IntersectsRay(origin, dir, maxDist, t) && t < outHitDist)
        {
            outHitDist = t;
            outOreIndex = static_cast<int>(i);
        }
    }
    // Check if a wall blocks the ore closer than hitDist
    if (outOreIndex >= 0)
    {
        float wt = 0.0f;
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* collider = object->GetComponent<MineColliderComponent>();
            if (collider && collider->blocksLineOfSight &&
                collider->bounds.IntersectsRay(origin, dir, outHitDist, wt))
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
