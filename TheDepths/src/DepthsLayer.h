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

enum class ElevatorPhase
{
    LOCKED,      // Player needs more ore
    READY,       // Quota met, press E at shaft to call
    ARRIVING,    // Warning bell rung, 10s holdout timer
    OPEN,        // Door open, step inside and press E to ascend
    ASCENDING    // Gate closed, rising out of the shaft
};

struct SparkParticle
{
    glm::vec3 pos{ 0.0f };
    glm::vec3 vel{ 0.0f };
    glm::vec3 color{ 1.0f, 0.8f, 0.25f };
    float life = 0.0f;
    float maxLife = 0.5f;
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
    void UpdateInspector(float dt);

    void RenderWorld();
    void RenderInspector();
    void RenderDebugLines(const glm::mat4& vp, const std::vector<glm::vec3>& lines, const glm::vec4& color);
    void PushAABBWire(std::vector<glm::vec3>& lines, const glm::vec3& mn, const glm::vec3& mx) const;
    void PushCrossMarker(std::vector<glm::vec3>& lines, const glm::vec3& p, float size) const;
    void UploadPointLights(float timeSec);

    glm::vec3 GetCameraPos() const;
    glm::vec3 GetCameraForward() const;
    glm::vec3 GetCameraRight() const;
    glm::mat4 GetViewMatrix() const;
    glm::mat4 GetProjectionMatrix() const;

    Application* m_App = nullptr;
    std::string m_AssetsDir;
    std::unique_ptr<Shader> m_WorldShader;
    std::unique_ptr<Shader> m_LineShader;
    unsigned int m_LineVAO = 0;
    unsigned int m_LineVBO = 0;
    unsigned int m_ParticleVAO = 0;
    unsigned int m_ParticleVBO = 0;

    MineLevel m_Level;
    CreatureAI m_Creature;
    SoundEngine m_Audio;
    bool m_LoadFailed = false;
    std::string m_LoadError;

    // Game state
    GamePhase m_Phase = GamePhase::TITLE;
    ElevatorPhase m_ElevatorPhase = ElevatorPhase::LOCKED;
    int m_OreCollected = 0;
    int m_OreQuota = 6;
    float m_ElevatorTimer = 0.0f;
    float m_ElevatorY = 0.0f;
    float m_ElevatorDoorOpen = 0.0f; // 0 = closed, 1 = open
    float m_RunTime = 0.0f;
    float m_EndDelay = 0.0f;

    // Player state
    glm::vec3 m_PlayerPos{ 0.0f };
    float m_Yaw = -90.0f;
    float m_Pitch = 0.0f;
    float m_EyeHeight = 1.68f;
    float m_CurrentEyeHeight = 1.68f;
    float m_HeadBobPhase = 0.0f;
    float m_FootstepAccum = 0.0f;
    float m_Stamina = 1.0f;
    bool m_IsCrouching = false;
    bool m_IsSprinting = false;
    bool m_FlashlightOn = true;
    float m_FlashlightFlicker = 1.0f;
    float m_ScreenShake = 0.0f;

    // Pickaxe & Mining
    float m_SwingTimer = 0.0f;
    float m_SwingDuration = 0.42f;
    bool m_SwingHitDone = false;
    int m_TargetOreIdx = -1;
    bool m_NearElevatorLever = false;
    float m_NoiseLevel = 0.0f;
    std::string m_LastNoiseLabel;
    float m_LastNoiseTimer = 0.0f;
    float m_HeartbeatTimer = 0.0f;

    // Particles
    std::vector<SparkParticle> m_Particles;

    // F2 Asset Pipeline Inspector Mode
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
};
