#pragma once

#include "Assets/DMeshAnimator.h"
#include "Core/Layer.h"
#include "ProtocolAI.h"
#include "ProtocolFeedback.h"
#include "ProtocolPerformance.h"
#include "ProtocolSectors.h"
#include "Scene/Scene.h"

#include <filesystem>
#include <memory>
#include <vector>

class Application;
class Shader;
class TerrainChunkStreamer;

class TheProtocolFPSLayer : public Layer
{
public:
    TheProtocolFPSLayer(Application* app, std::filesystem::path dataRoot,
                        std::string sceneName = "TheProtocolFPS.dscene");
    ~TheProtocolFPSLayer() override;

    void OnAttach() override;
    void OnDetach() override;
    void OnUpdate(float dt) override;
    void OnImGuiRender() override;
    bool IsReady() const { return m_Ready; }
    bool IsNavigationReady() const { return !m_TerrainNavigationPending && !m_Navigation.Empty(); }
    size_t ActiveSectorEnemyCount() const { return m_Sectors ? m_Soldiers.size() : 0; }
    size_t ReadySectorCount() const { return m_Sectors ? m_Sectors->ReadySectorCount() : 0; }

private:
    bool LoadEncounter(std::string& error);
    void ResetEncounter();
    void UpdatePlayer(float dt, Protocol::Noise& noise);
    void Fire(Protocol::Noise& noise);
    void RenderWeapons(const glm::mat4& view, const glm::mat4& projection);
    bool UpdateTerrainStreaming(std::string& error);
    bool StreamedTerrainLoadedAt(const glm::vec3& position) const;
    glm::vec3 Forward() const;

    struct Impact
    {
        glm::vec3 position{0};
        bool soldier = false;
        float time = 0;
    };

    Application* m_App;
    std::filesystem::path m_DataRoot;
    std::string m_SceneName;
    Scene m_Scene;
    NavigationMesh m_Navigation;
    Protocol::TerrainSurface m_Terrain;
    std::unique_ptr<TerrainChunkStreamer> m_TerrainStreamer;
    std::unique_ptr<Protocol::SectorPopulation> m_Sectors;
    uint64_t m_TerrainNavigationRevision = 0;
    bool m_TerrainNavigationPending = false;
    std::vector<Protocol::Obstacle> m_StaticObstacles;
    bool m_TerrainSpawnChecked = false;
    std::vector<bool> m_TerrainSoldierSpawnChecked;
    std::unique_ptr<Shader> m_Shader;
    std::unique_ptr<DMeshModel> m_WeaponModel;
    std::unique_ptr<DMeshModel> m_BoxModel;
    DMeshAnimator m_WeaponAnimator;
    std::vector<Protocol::Obstacle> m_Obstacles;
    std::vector<Protocol::Soldier> m_Soldiers;
    std::vector<Protocol::Soldier> m_InitialSoldiers;
    std::vector<SceneObject*> m_SoldierObjects;
    std::vector<glm::vec3> m_SoldierColors;
    std::vector<Impact> m_Impacts;
    SceneObject* m_PlayerObject = nullptr;
    glm::vec3 m_Spawn{0};
    glm::vec3 m_Exit{0};
    glm::vec3 m_Player{0};
    float m_PlayerVerticalVelocity = 0;
    float m_Yaw = -90.0f;
    float m_Pitch = 0;
    float m_NoiseTimer = 0;
    float m_FireCooldown = 0;
    float m_ReloadTimer = 0;
    float m_NoiseNotice = 0;
    float m_PlayerMuzzleFlash = 0;
    float m_AimBlend = 0.0f;
    float m_EyeHeight = 1.6f;
    Protocol::PlayerFeedback m_Feedback;
    std::string m_NoiseLabel;
    int m_Health = 100;
    int m_Ammo = 12;
    int m_Reserve = 36;
    bool m_Crouched = false;
    bool m_Paused = false;
    bool m_Won = false;
    bool m_Ready = false;
    bool m_Debug = false;
    Protocol::PerformanceMonitor m_Performance;
    bool m_BlockFireUntilReleased = false;
};
