#pragma once

#include "Core/Layer.h"
#include "CreatureAI.h"
#include "MineLevel.h"
#include "SoundEngine.h"

#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

class Shader;
class Application;

enum class GamePhase
{
    TITLE,
    PLAYING,
    PAUSED,
    CAUGHT,
    EXTRACTED
};

class DepthsLayer : public Layer
{
public:
    DepthsLayer(Application* app, const std::string& assetsDir);
    ~DepthsLayer() override;

    void OnAttach() override;
    void OnDetach() override;
    void OnUpdate(float dt) override;
    void OnImGuiRender() override;

private:
    void RestartGame();
    void EmitNoise(const glm::vec3& pos, float radius, float loudness, const char* label);
    void UpdatePlayer(float dt);
    void UpdateMining(float dt);
    void UpdateElevator(float dt);
    void UpdateParticles(float dt);
#if defined(AMBER_DEBUG_TOOLS)
    void UpdateInspector(float dt);
#endif

    void RenderWorld();
#if defined(AMBER_DEBUG_TOOLS)
    void RenderInspector();
    void RenderDebugLines(const glm::mat4& vp, const std::vector<glm::vec3>& lines, const glm::vec4& color);
    void PushAABBWire(std::vector<glm::vec3>& lines, const glm::vec3& mn, const glm::vec3& mx) const;
    void PushCrossMarker(std::vector<glm::vec3>& lines, const glm::vec3& p, float size) const;
#endif
    void UploadPointLights(float timeSec);

    glm::vec3 GetCameraPos() const;
    glm::vec3 GetCameraForward() const;
    glm::vec3 GetCameraRight() const;
    glm::mat4 GetViewMatrix() const;
    glm::mat4 GetProjectionMatrix() const;
    MinePlayerComponent& GetPlayer();
    const MinePlayerComponent& GetPlayer() const;
    TransformComponent& GetPlayerTransform();
    const TransformComponent& GetPlayerTransform() const;

    Application* m_App = nullptr;
    std::string m_AssetsDir;
    std::unique_ptr<Shader> m_WorldShader;
    std::unique_ptr<Shader> m_LineShader;
#if defined(AMBER_DEBUG_TOOLS)
    unsigned int m_LineVAO = 0;
    unsigned int m_LineVBO = 0;
#endif
    unsigned int m_ParticleVAO = 0;
    unsigned int m_ParticleVBO = 0;

    MineLevel m_Level;
    SceneObject* m_PlayerObject = nullptr;
    SceneObject* m_CreatureObject = nullptr;
    SceneObject* m_ElevatorCageObject = nullptr;
    SceneObject* m_ElevatorDoorObject = nullptr;
    SceneObject* m_PickaxeObject = nullptr;
    MinePlayerComponent* m_Player = nullptr;
    CreatureAI* m_Creature = nullptr;
    MineElevatorComponent* m_Elevator = nullptr;
    MinePickaxeComponent* m_Pickaxe = nullptr;
    SoundEngine m_Audio;
    bool m_LoadFailed = false;
    std::string m_LoadError;

    // Game state
    GamePhase m_Phase = GamePhase::TITLE;
    int m_OreCollected = 0;
    int m_OreQuota = 6;
    float m_RunTime = 0.0f;
    float m_EndDelay = 0.0f;

    // Pickaxe & Mining
    float m_NoiseLevel = 0.0f;
    std::string m_LastNoiseLabel;
    float m_LastNoiseTimer = 0.0f;
    float m_HeartbeatTimer = 0.0f;

#if defined(AMBER_DEBUG_TOOLS)
    bool m_InspectorMode = false;
    int m_InspectorIndex = 0;
    float m_InspectorYaw = 0.55f;
    float m_InspectorPitch = 0.28f;
    float m_InspectorDist = 4.6f;
    bool m_InspectorWireframe = false;
    bool m_InspectorShowBounds = true;
    bool m_InspectorShowSockets = true;
    bool m_InspectorAutoSpin = true;
    std::vector<std::pair<std::string, DMeshModel*>> m_InspectorModels;
#endif
};
