#include "CreatureAI.h"
#include "MineLevel.h"
#include "SoundEngine.h"

#include <algorithm>
#include <cmath>

void CreatureAI::Reset(const glm::vec3& spawnPos)
{
    m_Position = spawnPos;
    m_Yaw = 0.0f;
    m_GaitPhase = 0.0f;
    m_State = CreatureState::PATROL;
    m_TargetPos = spawnPos;
    m_Path.clear();
    m_StateTimer = 0.0f;
    m_RepathTimer = 0.0f;
    m_GrowlTimer = 2.5f;
    m_Alertness = 0.0f;
    m_LostSightTimer = 0.0f;
}

const char* CreatureAI::GetStateName() const
{
    switch (m_State)
    {
    case CreatureState::PATROL:      return "PATROL";
    case CreatureState::INVESTIGATE: return "INVESTIGATE";
    case CreatureState::ALERT:       return "ALERT";
    case CreatureState::CHASE:       return "CHASE";
    case CreatureState::SEARCH:      return "SEARCH";
    }
    return "UNKNOWN";
}

float CreatureAI::GetEyeIntensity() const
{
    switch (m_State)
    {
    case CreatureState::CHASE:       return 2.4f;
    case CreatureState::ALERT:       return 1.8f;
    case CreatureState::INVESTIGATE: return 1.3f;
    case CreatureState::SEARCH:      return 1.1f;
    default:                         return 0.7f;
    }
}

void CreatureAI::SetState(CreatureState next, SoundEngine& audio)
{
    if (m_State == next) return;
    CreatureState prev = m_State;
    m_State = next;
    m_StateTimer = 0.0f;

    if (next == CreatureState::CHASE && prev != CreatureState::CHASE)
        audio.PlayCreatureScream();
    else if (next == CreatureState::ALERT)
        audio.PlayCreatureGrowl(0.75f);
    else if (next == CreatureState::INVESTIGATE && prev == CreatureState::PATROL)
        audio.PlayCreatureGrowl(0.45f);
}

void CreatureAI::NotifySound(const AcousticEvent& ev, const MineLevel& level, SoundEngine& audio)
{
    float dist = glm::length(glm::vec2(ev.position.x - m_Position.x, ev.position.z - m_Position.z));
    if (dist > ev.radius) return;

    float proximity = 1.0f - (dist / std::max(ev.radius, 0.1f));
    m_Alertness = std::clamp(m_Alertness + (0.28f + 0.55f * proximity) * ev.loudness, 0.0f, 1.0f);

    if (m_State == CreatureState::CHASE && dist > 12.0f)
        return; // Keep chasing live target if closer

    m_TargetPos = ev.position;
    RepathTo(ev.position, level);

    if (ev.loudness >= 0.9f && dist < 24.0f)
        SetState(CreatureState::ALERT, audio);
    else if (m_State == CreatureState::PATROL || m_State == CreatureState::SEARCH || m_State == CreatureState::INVESTIGATE)
        SetState(CreatureState::INVESTIGATE, audio);
}

void CreatureAI::RepathTo(const glm::vec3& target, const MineLevel& level)
{
    m_Path = level.FindPath(m_Position, target);
    m_RepathTimer = 0.45f;
}

void CreatureAI::MoveAlongPath(float dt, float speed)
{
    if (m_Path.empty()) return;

    glm::vec3 next = m_Path.front();
    glm::vec3 delta = { next.x - m_Position.x, 0.0f, next.z - m_Position.z };
    float dist = glm::length(delta);
    if (dist < 0.65f)
    {
        m_Path.erase(m_Path.begin());
        return;
    }

    glm::vec3 dir = delta / dist;
    float step = std::min(dist, speed * dt);
    m_Position.x += dir.x * step;
    m_Position.z += dir.z * step;
    m_GaitPhase += speed * dt * 2.2f;

    float targetYaw = std::atan2(dir.x, dir.z);
    float diff = targetYaw - m_Yaw;
    while (diff > 3.14159265f) diff -= 6.2831853f;
    while (diff < -3.14159265f) diff += 6.2831853f;
    m_Yaw += diff * std::min(1.0f, dt * 6.5f);
}

void CreatureAI::Update(float dt, const glm::vec3& playerPos, bool playerCrouching, bool flashlightOn,
                        const MineLevel& level, SoundEngine& audio, bool& outCaughtPlayer)
{
    outCaughtPlayer = false;
    m_StateTimer += dt;
    m_RepathTimer -= dt;
    m_GrowlTimer -= dt;

    glm::vec3 toPlayer = { playerPos.x - m_Position.x, 0.0f, playerPos.z - m_Position.z };
    float playerDist = glm::length(toPlayer);

    // Detection distance depends on crouch and headlamp
    float sightRange = flashlightOn ? 18.0f : 9.0f;
    if (playerCrouching) sightRange *= 0.68f;

    bool hasLOS = false;
    if (playerDist < sightRange)
    {
        hasLOS = level.HasLineOfSight(m_Position + glm::vec3(0.0f, 1.85f, 0.0f),
                                      playerPos + glm::vec3(0.0f, 1.35f, 0.0f));
    }

    if (hasLOS && playerDist < sightRange)
    {
        m_LostSightTimer = 0.0f;
        m_TargetPos = playerPos;
        m_Alertness = std::min(1.0f, m_Alertness + dt * 1.4f);
        if (m_State != CreatureState::CHASE)
            SetState(CreatureState::CHASE, audio);
    }
    else
    {
        m_LostSightTimer += dt;
        m_Alertness = std::max(0.0f, m_Alertness - dt * 0.08f);
    }

    // Distance-attenuated periodic growl for tense sound telegraphing
    if (m_GrowlTimer <= 0.0f)
    {
        float vol = std::clamp(1.0f - (playerDist / 42.0f), 0.12f, 0.85f);
        if (m_State == CreatureState::CHASE)
        {
            audio.PlayCreatureGrowl(vol * 0.95f);
            m_GrowlTimer = 2.6f;
        }
        else if (playerDist < 32.0f)
        {
            audio.PlayCreatureGrowl(vol * 0.65f);
            m_GrowlTimer = 5.5f + static_cast<float>(std::rand() % 4);
        }
        else
        {
            m_GrowlTimer = 6.0f;
        }
    }

    // Catch condition
    if (playerDist < 1.55f)
    {
        outCaughtPlayer = true;
        return;
    }

    switch (m_State)
    {
    case CreatureState::PATROL:
        if (m_Path.empty())
        {
            glm::ivec2 pg = level.WorldToGrid(playerPos);
            glm::vec3 nextPt = level.GetRandomPatrolPoint(pg.x, pg.y);
            RepathTo(nextPt, level);
        }
        MoveAlongPath(dt, 2.55f);
        break;

    case CreatureState::INVESTIGATE:
        if (m_Path.empty())
            SetState(CreatureState::SEARCH, audio);
        else
            MoveAlongPath(dt, 3.45f);
        break;

    case CreatureState::ALERT:
        // Briefly snap toward noise origin before surging into chase/investigate
        if (glm::length(glm::vec2(m_TargetPos.x - m_Position.x, m_TargetPos.z - m_Position.z)) > 0.2f)
        {
            float targetYaw = std::atan2(m_TargetPos.x - m_Position.x, m_TargetPos.z - m_Position.z);
            float diff = targetYaw - m_Yaw;
            while (diff > 3.14159265f) diff -= 6.2831853f;
            while (diff < -3.14159265f) diff += 6.2831853f;
            m_Yaw += diff * std::min(1.0f, dt * 8.0f);
        }
        if (m_StateTimer > 0.75f)
        {
            RepathTo(m_TargetPos, level);
            SetState(CreatureState::INVESTIGATE, audio);
        }
        break;

    case CreatureState::CHASE:
        if (m_RepathTimer <= 0.0f)
            RepathTo(m_TargetPos, level);
        if (hasLOS && playerDist < 9.0f)
        {
            // Direct lunge when unobstructed and close
            glm::vec3 dir = glm::normalize(toPlayer);
            m_Position.x += dir.x * 5.05f * dt;
            m_Position.z += dir.z * 5.05f * dt;
            m_Yaw = std::atan2(dir.x, dir.z);
            m_GaitPhase += 5.05f * dt * 2.5f;
        }
        else
        {
            MoveAlongPath(dt, 4.95f);
        }
        if (m_LostSightTimer > 5.0f && m_Path.empty())
            SetState(CreatureState::SEARCH, audio);
        break;

    case CreatureState::SEARCH:
        m_Yaw += std::sin(m_StateTimer * 1.9f) * dt * 1.5f;
        if (m_StateTimer > 4.2f)
        {
            SetState(CreatureState::PATROL, audio);
            m_Path.clear();
        }
        break;
    }
}
