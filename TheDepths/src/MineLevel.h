#pragma once

#include "MineSceneComponents.h"
#include "Scene/AbstractScene.h"
#include "Scene/NavigationMesh.h"
#include "Scene/Scene.h"

#include <glm/glm.hpp>
#include <string>
#include <vector>

class Shader;

class MineLevel : public AbstractScene
{
public:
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

    glm::vec3 ResolveCircleCollision(const glm::vec3& currentPos, const glm::vec3& desiredPos,
                                     float radius, float height, bool doorClosed) const;
    bool GetGroundHeight(float x, float z, float maxHeight, float& outHeight) const;
    bool HasLineOfSight(const glm::vec3& from, const glm::vec3& to) const;
    bool RaycastOre(const glm::vec3& origin, const glm::vec3& dir, float maxDist, int& outOreIndex, float& outHitDist) const;

    std::vector<glm::vec3> FindPath(const glm::vec3& start, const glm::vec3& goal) const;
    glm::vec3 GetRandomPatrolPoint(const glm::vec3& avoidPosition) const;

    glm::vec3 GetPlayerSpawn() const { return m_PlayerSpawn; }
    glm::vec3 GetCreatureSpawn() const { return m_CreatureSpawn; }
    glm::vec3 GetElevatorCenter() const { return m_ElevatorCenter; }
    glm::vec3 GetElevatorLeverPos() const { return m_ElevatorLeverPos; }

    int GetTotalOreValueAvailable() const { return m_TotalOreValue; }

private:
    bool ValidateMeshColliders(std::string* outError) const;

    glm::vec3 m_PlayerSpawn{ 0.0f };
    glm::vec3 m_CreatureSpawn{ 0.0f };
    glm::vec3 m_ElevatorCenter{ 0.0f };
    glm::vec3 m_ElevatorLeverPos{ 0.0f };
    int m_TotalOreValue = 0;

    Scene m_Scene;
    NavigationMesh m_NavigationMesh;
    std::vector<SceneObject*> m_OreObjects;
};
