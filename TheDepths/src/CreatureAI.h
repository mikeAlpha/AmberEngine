#pragma once

#include <glm/glm.hpp>
#include <string>
#include <vector>

class MineLevel;
class SoundEngine;

struct AcousticEvent
{
    glm::vec3 position{ 0.0f };
    float radius = 10.0f;
    float loudness = 1.0f;
    std::string label;
};

enum class CreatureState
{
    PATROL,
    INVESTIGATE,
    ALERT,
    CHASE,
    SEARCH
};

class CreatureAI
{
public:
    void Reset(const glm::vec3& spawnPos);
    void NotifySound(const AcousticEvent& ev, const MineLevel& level, SoundEngine& audio);
    void Update(float dt, const glm::vec3& playerPos, bool playerCrouching, bool flashlightOn,
                const MineLevel& level, SoundEngine& audio, bool& outCaughtPlayer);

    glm::vec3 GetPosition() const { return m_Position; }
    float GetYaw() const { return m_Yaw; }
    float GetGaitPhase() const { return m_GaitPhase; }
    CreatureState GetState() const { return m_State; }
    const char* GetStateName() const;
    float GetAlertness() const { return m_Alertness; }
    const glm::vec3& GetLastHeardPos() const { return m_TargetPos; }
    const std::vector<glm::vec3>& GetCurrentPath() const { return m_Path; }
    float GetEyeIntensity() const;

private:
    void SetState(CreatureState next, SoundEngine& audio);
    void RepathTo(const glm::vec3& target, const MineLevel& level);
    void MoveAlongPath(float dt, float speed);

    glm::vec3 m_Position{ 0.0f };
    float m_Yaw = 0.0f;
    float m_GaitPhase = 0.0f;

    CreatureState m_State = CreatureState::PATROL;
    glm::vec3 m_TargetPos{ 0.0f };
    std::vector<glm::vec3> m_Path;

    float m_StateTimer = 0.0f;
    float m_RepathTimer = 0.0f;
    float m_GrowlTimer = 2.0f;
    float m_Alertness = 0.0f; // 0..1
    float m_LostSightTimer = 0.0f;
};
