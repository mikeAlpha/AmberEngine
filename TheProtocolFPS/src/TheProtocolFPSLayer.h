#pragma once

#include "Core/Layer.h"
#include "PlayerController.h"
#include "ProtocolAI.h"
#include "ProtocolPerformance.h"
#include "ProtocolSectors.h"
#include "Scene/Scene.h"
#include "UIHandler.h"

#include <filesystem>
#include <memory>
#include <unordered_map>
#include <vector>

class Application;
class Shader;
class TerrainChunkStreamer;

class TheProtocolFPSLayer : public Layer
{
public:
    TheProtocolFPSLayer(Application* app, std::filesystem::path dataRoot,
                        std::string sceneName = "TheProtocolFPS.dscene",
                        std::vector<WeaponDefinition> loadout = DefaultWeaponLoadout());
    ~TheProtocolFPSLayer() override;

    void OnAttach() override;
    void OnDetach() override;
    void OnUpdate(float dt) override;
    void OnImGuiRender() override;
    bool IsReady() const { return m_Ready; }
    bool IsNavigationReady() const { return !m_TerrainNavigationPending && !m_Navigation.Empty(); }
    size_t ActiveSectorEnemyCount() const { return m_Sectors ? m_Soldiers.size() : 0; }
    size_t ReadySectorCount() const { return m_Sectors ? m_Sectors->ReadySectorCount() : 0; }
    const PlayerController& GetPlayer() const { return m_Controller; }

private:
    bool LoadEncounter(std::string& error);
    bool ResetEncounter(std::string& error);
    DMeshModel* LoadWeaponModel(const std::string& assetPath, std::string& error);
    void RenderWeapons(const glm::mat4& view, const glm::mat4& projection);
    bool UpdateTerrainStreaming(std::string& error);
    bool StreamedTerrainLoadedAt(const glm::vec3& position) const;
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
    std::unordered_map<std::string, std::unique_ptr<DMeshModel>> m_WeaponModels;
    DMeshModel* m_EnemyWeaponModel = nullptr;
    std::unique_ptr<DMeshModel> m_BoxModel;
    PlayerController m_Controller;
    std::vector<Protocol::Obstacle> m_Obstacles;
    std::vector<Protocol::Soldier> m_Soldiers;
    std::vector<Protocol::Soldier> m_InitialSoldiers;
    std::vector<SceneObject*> m_SoldierObjects;
    std::vector<glm::vec3> m_SoldierColors;
    SceneObject* m_PlayerObject = nullptr;
    glm::vec3 m_Spawn{0};
    glm::vec3 m_Exit{0};
    bool m_Won = false;
    bool m_Ready = false;
    bool m_Debug = false;
    Protocol::PerformanceMonitor m_Performance;
    UIHandler m_UI;
};
