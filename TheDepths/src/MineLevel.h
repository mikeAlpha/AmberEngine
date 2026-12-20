#pragma once

#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

class DMeshModel;

struct AABB
{
    glm::vec3 min{ 0.0f };
    glm::vec3 max{ 0.0f };

    bool ContainsXZ(const glm::vec3& p, float radius = 0.0f) const
    {
        return p.x + radius > min.x && p.x - radius < max.x &&
               p.z + radius > min.z && p.z - radius < max.z;
    }

    bool IntersectsCircleXZ(const glm::vec3& p, float radius) const
    {
        float cx = glm::clamp(p.x, min.x, max.x);
        float cz = glm::clamp(p.z, min.z, max.z);
        float dx = p.x - cx;
        float dz = p.z - cz;
        return (dx * dx + dz * dz) < (radius * radius);
    }
};

struct MineOreNode
{
    int id = 0;
    glm::vec3 position{ 0.0f };
    float rotationY = 0.0f;
    float scale = 1.0f;
    bool isCrystal = false;
    int hitsRemaining = 3;
    int maxHits = 3;
    int oreValue = 1;
    float noiseRadius = 24.0f;
    bool depleted = false;
    float hitFlash = 0.0f;
    float shakeTimer = 0.0f;
    AABB collider;
};

struct MinePropInstance
{
    std::string modelKey;
    glm::vec3 position{ 0.0f };
    float rotationY = 0.0f;
    glm::vec3 scale{ 1.0f };
};

struct MineLight
{
    glm::vec3 position{ 0.0f };
    glm::vec3 color{ 1.0f, 0.72f, 0.35f };
    float radius = 14.0f;
    float baseIntensity = 1.0f;
    bool flickers = false;
    float phase = 0.0f;
};

class MineLevel
{
public:
    static constexpr float TILE_SIZE = 6.0f;
    static constexpr float WALL_HEIGHT = 4.2f;

    bool Build(const std::string& assetsDir, std::string* outError = nullptr);
    void ResetOres();

    bool IsSolidAt(int gx, int gz) const;
    bool IsInsideGrid(int gx, int gz) const;
    glm::vec3 GridToWorld(int gx, int gz, float y = 0.0f) const;
    glm::ivec2 WorldToGrid(const glm::vec3& pos) const;

    glm::vec3 ResolveCircleCollision(const glm::vec3& currentPos, const glm::vec3& desiredPos, float radius, bool doorClosed) const;
    bool HasLineOfSight(const glm::vec3& from, const glm::vec3& to) const;
    bool RaycastOre(const glm::vec3& origin, const glm::vec3& dir, float maxDist, int& outOreIndex, float& outHitDist) const;

    std::vector<glm::vec3> FindPath(const glm::vec3& start, const glm::vec3& goal) const;
    glm::vec3 GetRandomPatrolPoint(int avoidGx = -1, int avoidGz = -1) const;

    int GetGridWidth() const { return m_Width; }
    int GetGridHeight() const { return m_Height; }
    glm::vec3 GetPlayerSpawn() const { return m_PlayerSpawn; }
    glm::vec3 GetCreatureSpawn() const { return m_CreatureSpawn; }
    glm::vec3 GetElevatorCenter() const { return m_ElevatorCenter; }
    glm::vec3 GetElevatorLeverPos() const { return m_ElevatorLeverPos; }

    DMeshModel* GetCaveShell() const { return m_CaveShell.get(); }
    DMeshModel* GetModel(const std::string& key) const;
    const std::vector<MinePropInstance>& GetProps() const { return m_Props; }
    std::vector<MineOreNode>& GetOres() { return m_Ores; }
    const std::vector<MineOreNode>& GetOres() const { return m_Ores; }
    const std::vector<MineLight>& GetLights() const { return m_Lights; }
    const std::vector<AABB>& GetWallColliders() const { return m_WallColliders; }
    const AABB& GetElevatorDoorCollider() const { return m_ElevatorDoorCollider; }
    int GetTotalOreValueAvailable() const { return m_TotalOreValue; }
    std::vector<std::pair<std::string, DMeshModel*>> GetAllLoadedModels() const;

private:
    void BuildCaveMesh();

    int m_Width = 0;
    int m_Height = 0;
    std::vector<std::string> m_Grid;

    glm::vec3 m_PlayerSpawn{ 0.0f };
    glm::vec3 m_CreatureSpawn{ 0.0f };
    glm::vec3 m_ElevatorCenter{ 0.0f };
    glm::vec3 m_ElevatorLeverPos{ 0.0f };
    int m_TotalOreValue = 0;

    std::unique_ptr<DMeshModel> m_CaveShell;
    std::unique_ptr<DMeshModel> m_OreGold;
    std::unique_ptr<DMeshModel> m_OreCrystal;
    std::unique_ptr<DMeshModel> m_SupportPillar;
    std::unique_ptr<DMeshModel> m_CeilingLamp;
    std::unique_ptr<DMeshModel> m_Pickaxe;
    std::unique_ptr<DMeshModel> m_ElevatorCage;
    std::unique_ptr<DMeshModel> m_ElevatorDoor;
    std::unique_ptr<DMeshModel> m_Crate;
    std::unique_ptr<DMeshModel> m_Stalagmite;
    std::unique_ptr<DMeshModel> m_Creature;
    std::unique_ptr<DMeshModel> m_MineRail;
    std::unique_ptr<DMeshModel> m_TunnelTile;

    std::vector<AABB> m_WallColliders;
    std::vector<AABB> m_PropColliders;
    AABB m_ElevatorDoorCollider;

    std::vector<MinePropInstance> m_Props;
    std::vector<MineOreNode> m_Ores;
    std::vector<MineLight> m_Lights;
    std::vector<glm::ivec2> m_WalkableCells;
};
