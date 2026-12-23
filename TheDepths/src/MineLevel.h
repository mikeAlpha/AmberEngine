#pragma once

#include "MineSceneComponents.h"
#include "Scene/AbstractScene.h"
#include "Scene/Scene.h"

#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

class DMeshModel;
class Shader;

class MineLevel : public AbstractScene
{
public:
    static constexpr float TILE_SIZE = 6.0f;
    static constexpr float WALL_HEIGHT = 4.2f;

    bool Build(const std::string& assetsDir, std::string* outError = nullptr) override;
    bool BuildAssets(std::vector<SceneAssetData>& outAssets,
                     std::string* outError = nullptr) override;
    bool SaveScene(const std::string& scenePath, std::string* outError = nullptr) const override;
    bool LoadScene(const std::string& scenePath, const std::string& assetsDir,
                   Shader* shader, std::string* outError = nullptr) override;
    void ResetOres();
    Scene& GetScene() override { return m_Scene; }
    const Scene& GetScene() const override { return m_Scene; }
    const std::vector<SceneObject*>& GetOreObjects() const { return m_OreObjects; }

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

    DMeshModel* GetCaveShell() const { return m_CaveShell; }
    DMeshModel* GetModel(const std::string& key) const;
    int GetTotalOreValueAvailable() const { return m_TotalOreValue; }
    std::vector<std::pair<std::string, DMeshModel*>> GetAllLoadedModels() const;

private:
    bool LoadModels(const std::string& assetsDir, std::string* outError);
    bool BuildCaveMesh(std::string* outError);

    int m_Width = 0;
    int m_Height = 0;
    std::vector<std::string> m_Grid;

    glm::vec3 m_PlayerSpawn{ 0.0f };
    glm::vec3 m_CreatureSpawn{ 0.0f };
    glm::vec3 m_ElevatorCenter{ 0.0f };
    glm::vec3 m_ElevatorLeverPos{ 0.0f };
    int m_TotalOreValue = 0;

    std::unique_ptr<DMeshModel> m_OwnedCaveShell;
    DMeshModel* m_CaveShell = nullptr;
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

    Scene m_Scene;
    std::vector<SceneObject*> m_OreObjects;
    std::vector<glm::ivec2> m_WalkableCells;
};
