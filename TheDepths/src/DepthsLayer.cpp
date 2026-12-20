#include "DepthsLayer.h"
#include "Assets/DMeshLoader.h"
#include "Core/Application.h"
#include "Core/Input.h"
#include "Core/Time.h"
#include "Platform/Window.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>

#ifndef DEPTHS_ASSETS_DIR
#define DEPTHS_ASSETS_DIR "TheDepths/assets"
#endif

namespace
{
    float Rand01()
    {
        return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
    }

    float RandSigned()
    {
        return Rand01() * 2.0f - 1.0f;
    }
}

DepthsLayer::DepthsLayer(Application* app, const std::string& assetsDir)
    : m_App(app), m_AssetsDir(assetsDir)
{
}

DepthsLayer::~DepthsLayer() = default;

void DepthsLayer::OnAttach()
{
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    m_WorldShader = std::make_unique<Shader>(Shader::FromSource(BuiltinShaders::LIT_VERTEX, BuiltinShaders::LIT_FRAGMENT, "Lit"));
    m_LineShader = std::make_unique<Shader>(Shader::FromSource(BuiltinShaders::UNLIT_VERTEX, BuiltinShaders::UNLIT_FRAGMENT, "Unlit"));

    // Dynamic line VAO for debug bounds, sockets, and crosshair helpers
    glGenVertexArrays(1, &m_LineVAO);
    glGenBuffers(1, &m_LineVBO);
    glBindVertexArray(m_LineVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_LineVBO);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glBindVertexArray(0);

    // Simple cube geometry for spark particles
    const float s = 0.045f;
    const float cubeVerts[] = {
        -s,-s,-s,  s,-s,-s,  s, s,-s,  -s,-s,-s,  s, s,-s, -s, s,-s,
        -s,-s, s,  s, s, s,  s,-s, s,  -s,-s, s, -s, s, s,  s, s, s,
        -s,-s,-s, -s, s, s, -s,-s, s,  -s,-s,-s, -s, s,-s, -s, s, s,
         s,-s,-s,  s,-s, s,  s, s, s,   s,-s,-s,  s, s, s,  s, s,-s,
        -s, s,-s,  s, s,-s,  s, s, s,  -s, s,-s,  s, s, s, -s, s, s,
        -s,-s,-s, -s,-s, s,  s,-s, s,  -s,-s,-s,  s,-s, s,  s,-s,-s
    };
    glGenVertexArrays(1, &m_ParticleVAO);
    glGenBuffers(1, &m_ParticleVBO);
    glBindVertexArray(m_ParticleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_ParticleVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVerts), cubeVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glBindVertexArray(0);

    std::string err;
    if (!m_Level.Build(m_AssetsDir, &err))
    {
        m_LoadFailed = true;
        m_LoadError = err;
        std::cerr << "[THE DEPTHS] " << err << "\n";
        return;
    }

    m_InspectorModels = m_Level.GetAllLoadedModels();
    RestartGame();
    m_Phase = GamePhase::TITLE;
    Window::ToggleCursor(true);
}

void DepthsLayer::OnDetach()
{
    if (m_LineVBO) glDeleteBuffers(1, &m_LineVBO);
    if (m_LineVAO) glDeleteVertexArrays(1, &m_LineVAO);
    if (m_ParticleVBO) glDeleteBuffers(1, &m_ParticleVBO);
    if (m_ParticleVAO) glDeleteVertexArrays(1, &m_ParticleVAO);
}

void DepthsLayer::RestartGame()
{
    m_Level.ResetOres();
    m_PlayerPos = m_Level.GetPlayerSpawn();
    m_Yaw = 90.0f; // Face south (+Z) into the mine haulage gallery
    m_Pitch = -2.0f;
    m_CurrentEyeHeight = m_EyeHeight;
    m_Stamina = 1.0f;
    m_IsCrouching = false;
    m_IsSprinting = false;
    m_FlashlightOn = true;
    m_ScreenShake = 0.0f;
    m_SwingTimer = 0.0f;
    m_SwingHitDone = false;

    m_OreCollected = 0;
    m_OreQuota = std::min(6, m_Level.GetTotalOreValueAvailable());
    m_ElevatorPhase = ElevatorPhase::LOCKED;
    m_ElevatorTimer = 0.0f;
    m_ElevatorY = 0.0f;
    m_ElevatorDoorOpen = 0.0f;
    m_RunTime = 0.0f;
    m_EndDelay = 0.0f;
    m_NoiseLevel = 0.0f;
    m_LastNoiseTimer = 0.0f;
    m_HeartbeatTimer = 0.0f;
    m_Particles.clear();

    m_Creature.Reset(m_Level.GetCreatureSpawn());
    m_Phase = GamePhase::PLAYING;
    Window::ToggleCursor(false);
    Window::ResetMouseTracking();
}

void DepthsLayer::EmitNoise(const glm::vec3& pos, float radius, float loudness, const char* label)
{
    m_NoiseLevel = std::max(m_NoiseLevel, std::clamp(loudness, 0.0f, 1.0f));
    m_LastNoiseLabel = label;
    m_LastNoiseTimer = 1.4f;
    m_Creature.NotifySound({ pos, radius, loudness, label }, m_Level, m_Audio);
}

glm::vec3 DepthsLayer::GetCameraPos() const
{
    float bobY = std::sin(m_HeadBobPhase) * (m_IsSprinting ? 0.085f : (m_IsCrouching ? 0.025f : 0.045f));
    glm::vec3 shake{ 0.0f };
    if (m_ScreenShake > 0.001f)
    {
        shake.x = RandSigned() * m_ScreenShake * 0.12f;
        shake.y = RandSigned() * m_ScreenShake * 0.12f;
    }
    return { m_PlayerPos.x + shake.x, m_PlayerPos.y + m_CurrentEyeHeight + bobY + shake.y + m_ElevatorY, m_PlayerPos.z };
}

glm::vec3 DepthsLayer::GetCameraForward() const
{
    float yr = glm::radians(m_Yaw);
    float pr = glm::radians(m_Pitch);
    return glm::normalize(glm::vec3(std::cos(yr) * std::cos(pr), std::sin(pr), std::sin(yr) * std::cos(pr)));
}

glm::vec3 DepthsLayer::GetCameraRight() const
{
    return glm::normalize(glm::cross(GetCameraForward(), glm::vec3(0.0f, 1.0f, 0.0f)));
}

glm::mat4 DepthsLayer::GetViewMatrix() const
{
    glm::vec3 eye = GetCameraPos();
    return glm::lookAt(eye, eye + GetCameraForward(), glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 DepthsLayer::GetProjectionMatrix() const
{
    float aspect = m_App ? m_App->GetWindow().GetAspectRatio() : 16.0f / 9.0f;
    return glm::perspective(glm::radians(72.0f), aspect, 0.08f, 120.0f);
}

void DepthsLayer::OnUpdate(float dt)
{
    if (m_LoadFailed)
    {
        glClearColor(0.08f, 0.02f, 0.02f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return;
    }

    // Toggle F2 Asset Pipeline Inspector Mode anytime
    if (Input::IsKeyJustPressed(GLFW_KEY_F2))
    {
        m_InspectorMode = !m_InspectorMode;
        if (m_InspectorMode)
            Window::ToggleCursor(true);
        else if (m_Phase == GamePhase::PLAYING)
            Window::ToggleCursor(false);
    }

    if (m_InspectorMode)
    {
        UpdateInspector(dt);
        RenderInspector();
        return;
    }

    // Audio mute toggle
    if (Input::IsKeyJustPressed(GLFW_KEY_M))
        m_Audio.SetMuted(!m_Audio.IsMuted());

    if (m_Phase == GamePhase::TITLE)
    {
        // Slowly drift idle preview in the dark mine shaft
        m_Yaw = 90.0f + std::sin(Time::ElapsedTime * 0.25f) * 18.0f;
        m_Pitch = -4.0f + std::sin(Time::ElapsedTime * 0.4f) * 2.5f;
        if (Input::IsKeyJustPressed(GLFW_KEY_ENTER) || Input::IsKeyJustPressed(GLFW_KEY_SPACE))
            RestartGame();
        RenderWorld();
        return;
    }

    if (m_Phase == GamePhase::CAUGHT || m_Phase == GamePhase::EXTRACTED)
    {
        m_EndDelay += dt;
        m_ScreenShake = std::max(0.0f, m_ScreenShake - dt * 1.2f);
        if (Input::IsKeyJustPressed(GLFW_KEY_R) || (m_EndDelay > 1.0f && Input::IsKeyJustPressed(GLFW_KEY_ENTER)))
            RestartGame();
        RenderWorld();
        return;
    }

    if (Input::IsKeyJustPressed(GLFW_KEY_ESCAPE))
    {
        if (m_Phase == GamePhase::PLAYING)
        {
            m_Phase = GamePhase::PAUSED;
            Window::ToggleCursor(true);
        }
        else if (m_Phase == GamePhase::PAUSED)
        {
            m_Phase = GamePhase::PLAYING;
            Window::ToggleCursor(false);
            Window::ResetMouseTracking();
        }
    }

    if (m_Phase == GamePhase::PAUSED)
    {
        RenderWorld();
        return;
    }

    // Active gameplay update
    m_RunTime += dt;
    m_NoiseLevel = std::max(0.0f, m_NoiseLevel - dt * 0.55f);
    if (m_LastNoiseTimer > 0.0f) m_LastNoiseTimer -= dt;
    m_ScreenShake = std::max(0.0f, m_ScreenShake - dt * 2.2f);

    // Subtle horror headlamp flicker
    float cDist = glm::length(m_Creature.GetPosition() - m_PlayerPos);
    float fearFlicker = (cDist < 12.0f) ? (1.0f - cDist / 12.0f) * 0.55f : 0.0f;
    float baseWave = 0.94f + 0.06f * std::sin(m_RunTime * 19.0f) * std::sin(m_RunTime * 7.3f);
    m_FlashlightFlicker = baseWave;
    if (fearFlicker > 0.05f && std::sin(m_RunTime * 41.0f) > 0.65f)
        m_FlashlightFlicker *= (1.0f - fearFlicker);

    UpdatePlayer(dt);
    UpdateMining(dt);
    UpdateElevator(dt);
    UpdateParticles(dt);

    // Heartbeat based on proximity & chase state
    float threat = std::clamp(1.0f - (cDist / 22.0f), 0.0f, 1.0f);
    if (m_Creature.GetState() == CreatureState::CHASE) threat = std::max(threat, 0.78f);
    if (threat > 0.15f && m_ElevatorPhase != ElevatorPhase::ASCENDING)
    {
        m_HeartbeatTimer -= dt;
        if (m_HeartbeatTimer <= 0.0f)
        {
            m_Audio.PlayHeartbeat(0.35f + threat * 0.65f);
            m_HeartbeatTimer = glm::mix(1.15f, 0.44f, threat);
        }
    }

    // Update creature AI (unless player already ascending to safety!)
    if (m_ElevatorPhase != ElevatorPhase::ASCENDING)
    {
        bool caught = false;
        m_Creature.Update(dt, m_PlayerPos, m_IsCrouching, m_FlashlightOn, m_Level, m_Audio, caught);
        if (caught)
        {
            m_Phase = GamePhase::CAUGHT;
            m_EndDelay = 0.0f;
            m_ScreenShake = 1.25f;
            m_Audio.PlayCreatureScream();
            Window::ToggleCursor(true);
        }
    }

    RenderWorld();
}

void DepthsLayer::UpdatePlayer(float dt)
{
    if (m_ElevatorPhase == ElevatorPhase::ASCENDING)
        return;

    // Mouse look
    const float sensitivity = 0.12f;
    m_Yaw += Input::GetMouseDX() * sensitivity;
    m_Pitch += Input::GetMouseDY() * sensitivity;
    m_Pitch = glm::clamp(m_Pitch, -82.0f, 82.0f);

    // Headlamp toggle
    if (Input::IsKeyJustPressed(GLFW_KEY_F))
    {
        m_FlashlightOn = !m_FlashlightOn;
        m_Audio.PlayFlashlightClick(m_FlashlightOn);
    }

    // Crouch / Sprint
    m_IsCrouching = Input::IsKeyPressed(GLFW_KEY_C) || Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL);
    bool wantSprint = Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT) && !m_IsCrouching;

    glm::vec3 fwd = GetCameraForward();
    fwd.y = 0.0f;
    if (glm::length(fwd) > 0.001f) fwd = glm::normalize(fwd);
    glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0.0f, 1.0f, 0.0f)));

    glm::vec3 moveDir{ 0.0f };
    if (Input::IsKeyPressed(GLFW_KEY_W)) moveDir += fwd;
    if (Input::IsKeyPressed(GLFW_KEY_S)) moveDir -= fwd;
    if (Input::IsKeyPressed(GLFW_KEY_D)) moveDir += right;
    if (Input::IsKeyPressed(GLFW_KEY_A)) moveDir -= right;

    bool moving = glm::length(moveDir) > 0.01f;
    if (moving) moveDir = glm::normalize(moveDir);

    if (wantSprint && moving && m_Stamina > 0.08f)
    {
        m_IsSprinting = true;
        m_Stamina = std::max(0.0f, m_Stamina - dt * 0.28f);
    }
    else
    {
        m_IsSprinting = false;
        m_Stamina = std::min(1.0f, m_Stamina + dt * 0.18f);
    }

    float targetEye = m_IsCrouching ? 1.08f : 1.68f;
    m_CurrentEyeHeight += (targetEye - m_CurrentEyeHeight) * std::min(1.0f, dt * 10.0f);

    float speed = m_IsCrouching ? 2.35f : (m_IsSprinting ? 6.2f : 3.95f);
    glm::vec3 desired = m_PlayerPos + moveDir * (speed * dt);
    bool doorClosed = (m_ElevatorPhase != ElevatorPhase::OPEN);
    m_PlayerPos = m_Level.ResolveCircleCollision(m_PlayerPos, desired, 0.45f, doorClosed);

    if (moving)
    {
        float bobFreq = m_IsSprinting ? 13.5f : (m_IsCrouching ? 6.0f : 9.0f);
        m_HeadBobPhase += dt * bobFreq;
        m_FootstepAccum += dt * speed;
        float stepStride = m_IsSprinting ? 2.35f : (m_IsCrouching ? 1.65f : 1.95f);
        if (m_FootstepAccum >= stepStride)
        {
            m_FootstepAccum = 0.0f;
            m_Audio.PlayFootstep(m_IsCrouching, m_IsSprinting);
            if (m_IsSprinting)
                EmitNoise(m_PlayerPos, 20.0f, 0.58f, "Sprint Footsteps");
            else if (!m_IsCrouching)
                EmitNoise(m_PlayerPos, 9.0f, 0.20f, "Footsteps");
        }
    }
}

void DepthsLayer::UpdateMining(float dt)
{
    // Decay ore hit flashes
    for (auto& ore : m_Level.GetOres())
    {
        ore.hitFlash = std::max(0.0f, ore.hitFlash - dt * 4.5f);
        ore.shakeTimer = std::max(0.0f, ore.shakeTimer - dt * 5.0f);
    }

    // Raycast targeted ore vein
    float hitDist = 0.0f;
    m_Level.RaycastOre(GetCameraPos(), GetCameraForward(), 3.35f, m_TargetOreIdx, hitDist);

    // Trigger pickaxe swing
    if (m_SwingTimer <= 0.0f && Input::IsMouseButtonJustPressed(GLFW_MOUSE_BUTTON_LEFT))
    {
        m_SwingTimer = m_SwingDuration;
        m_SwingHitDone = false;
        m_Audio.PlayPickaxeSwing();
    }

    if (m_SwingTimer > 0.0f)
    {
        m_SwingTimer -= dt;
        float progress = 1.0f - (m_SwingTimer / m_SwingDuration);
        if (!m_SwingHitDone && progress >= 0.46f)
        {
            m_SwingHitDone = true;
            if (m_TargetOreIdx >= 0)
            {
                auto& ore = m_Level.GetOres()[m_TargetOreIdx];
                if (!ore.depleted)
                {
                    ore.hitsRemaining -= 1;
                    ore.hitFlash = 1.0f;
                    ore.shakeTimer = 1.0f;
                    m_ScreenShake = 0.35f;

                    // Spawn sparks
                    glm::vec3 sparkOrigin = ore.position + glm::vec3(0.0f, 0.85f, 0.0f);
                    glm::vec3 sparkCol = ore.isCrystal ? glm::vec3(0.28f, 0.96f, 1.0f) : glm::vec3(1.0f, 0.78f, 0.22f);
                    int count = (ore.hitsRemaining <= 0) ? 26 : 12;
                    for (int i = 0; i < count; ++i)
                    {
                        SparkParticle p;
                        p.pos = sparkOrigin + glm::vec3(RandSigned() * 0.25f, RandSigned() * 0.2f, RandSigned() * 0.25f);
                        p.vel = glm::vec3(RandSigned() * 3.8f, 1.5f + Rand01() * 3.2f, RandSigned() * 3.8f);
                        p.color = sparkCol;
                        p.maxLife = 0.35f + Rand01() * 0.4f;
                        p.life = p.maxLife;
                        m_Particles.push_back(p);
                    }

                    if (ore.hitsRemaining <= 0)
                    {
                        ore.depleted = true;
                        m_OreCollected += ore.oreValue;
                        m_Audio.PlayOreBreak();
                        EmitNoise(ore.position, ore.noiseRadius * 1.25f, 1.0f, ore.isCrystal ? "CRYSTAL SHATTER!" : "ORE SHATTER!");
                        if (m_OreCollected >= m_OreQuota && m_ElevatorPhase == ElevatorPhase::LOCKED)
                        {
                            m_ElevatorPhase = ElevatorPhase::READY;
                        }
                    }
                    else
                    {
                        m_Audio.PlayPickaxeHit();
                        EmitNoise(ore.position, ore.noiseRadius, 0.82f, ore.isCrystal ? "Crystal Strike" : "Pickaxe Strike");
                    }
                }
            }
        }
    }
}

void DepthsLayer::UpdateElevator(float dt)
{
    glm::vec3 elevC = m_Level.GetElevatorCenter();
    float distToShaft = glm::length(glm::vec2(m_PlayerPos.x - elevC.x, m_PlayerPos.z - elevC.z));
    bool insideCage = (std::fabs(m_PlayerPos.x - elevC.x) < 1.55f && std::fabs(m_PlayerPos.z - elevC.z) < 1.55f);

    m_NearElevatorLever = (distToShaft < 4.5f);

    if (m_ElevatorPhase == ElevatorPhase::READY && m_NearElevatorLever && Input::IsKeyJustPressed(GLFW_KEY_E))
    {
        m_ElevatorPhase = ElevatorPhase::ARRIVING;
        m_ElevatorTimer = 10.0f;
        m_Audio.PlayElevatorBell();
        m_ScreenShake = 0.45f;
        EmitNoise(elevC, 65.0f, 1.0f, "ELEVATOR ALARM!");
    }
    else if (m_ElevatorPhase == ElevatorPhase::ARRIVING)
    {
        m_ElevatorTimer -= dt;
        if (static_cast<int>((m_ElevatorTimer + dt) * 0.5f) != static_cast<int>(m_ElevatorTimer * 0.5f))
        {
            EmitNoise(elevC, 48.0f, 0.75f, "Elevator Machinery");
        }
        if (m_ElevatorTimer <= 0.0f)
        {
            m_ElevatorPhase = ElevatorPhase::OPEN;
            m_Audio.PlayElevatorBell();
        }
    }
    else if (m_ElevatorPhase == ElevatorPhase::OPEN)
    {
        m_ElevatorDoorOpen = std::min(1.0f, m_ElevatorDoorOpen + dt * 1.8f);
        if (insideCage && Input::IsKeyJustPressed(GLFW_KEY_E))
        {
            m_ElevatorPhase = ElevatorPhase::ASCENDING;
            m_ElevatorTimer = 0.0f;
            m_Audio.PlayElevatorAscend();
        }
    }
    else if (m_ElevatorPhase == ElevatorPhase::ASCENDING)
    {
        m_ElevatorDoorOpen = std::max(0.0f, m_ElevatorDoorOpen - dt * 2.5f);
        m_ElevatorTimer += dt;
        m_ScreenShake = 0.22f;
        if (m_ElevatorTimer > 0.45f)
            m_ElevatorY += (m_ElevatorTimer - 0.45f) * 3.8f * dt;
        if (m_ElevatorTimer > 3.6f)
        {
            m_Phase = GamePhase::EXTRACTED;
            Window::ToggleCursor(true);
        }
    }
}

void DepthsLayer::UpdateParticles(float dt)
{
    for (auto& p : m_Particles)
    {
        p.life -= dt;
        p.vel.y -= 9.8f * dt;
        p.pos += p.vel * dt;
        if (p.pos.y < 0.03f)
        {
            p.pos.y = 0.03f;
            p.vel.y *= -0.35f;
            p.vel.x *= 0.6f;
            p.vel.z *= 0.6f;
        }
    }
    m_Particles.erase(std::remove_if(m_Particles.begin(), m_Particles.end(),
                                     [](const SparkParticle& p) { return p.life <= 0.0f; }),
                       m_Particles.end());
}

void DepthsLayer::UpdateInspector(float dt)
{
    if (m_InspectorAutoSpin && !Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT))
        m_InspectorYaw += dt * 0.45f;

    if (Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT) && !ImGui::GetIO().WantCaptureMouse)
    {
        m_InspectorYaw += Input::GetMouseDX() * 0.01f;
        m_InspectorPitch = glm::clamp(m_InspectorPitch - Input::GetMouseDY() * 0.01f, -1.2f, 1.2f);
    }

    if (!ImGui::GetIO().WantCaptureMouse)
        m_InspectorDist = glm::clamp(m_InspectorDist - Input::GetScrollY() * 0.45f, 1.2f, 14.0f);

    if (Input::IsKeyJustPressed(GLFW_KEY_RIGHT) && !m_InspectorModels.empty())
        m_InspectorIndex = (m_InspectorIndex + 1) % static_cast<int>(m_InspectorModels.size());
    if (Input::IsKeyJustPressed(GLFW_KEY_LEFT) && !m_InspectorModels.empty())
        m_InspectorIndex = (m_InspectorIndex - 1 + static_cast<int>(m_InspectorModels.size())) % static_cast<int>(m_InspectorModels.size());
}

void DepthsLayer::UploadPointLights(float timeSec)
{
    const auto& lights = m_Level.GetLights();
    int count = 0;

    // Reserve slot 0 for the creature's glowing eyes!
    glm::vec3 eyePos = m_Creature.GetPosition() + glm::vec3(0.0f, 2.2f, 0.0f);
    m_WorldShader->SetVector3("uLights[0].position", eyePos);
    m_WorldShader->SetVector3("uLights[0].color", glm::vec3(1.0f, 0.16f, 0.10f) * m_Creature.GetEyeIntensity());
    m_WorldShader->SetFloat("uLights[0].radius", 7.5f);
    ++count;

    // Sort/pick nearest mine lights
    glm::vec3 camPos = GetCameraPos();
    std::vector<std::pair<float, int>> ranked;
    ranked.reserve(lights.size());
    for (size_t i = 0; i < lights.size(); ++i)
    {
        float d = glm::length(lights[i].position - camPos);
        ranked.emplace_back(d, static_cast<int>(i));
    }
    std::sort(ranked.begin(), ranked.end());

    for (const auto& pair : ranked)
    {
        if (count >= 16) break;
        const auto& l = lights[pair.second];
        float intensity = l.baseIntensity;
        if (l.flickers)
        {
            float w = std::sin(timeSec * 8.5f + l.phase) * std::sin(timeSec * 23.0f + l.phase * 0.7f);
            intensity *= (w > 0.72f) ? 0.32f : 1.0f;
        }
        // Elevator alarm pulse!
        glm::vec3 col = l.color;
        if (m_ElevatorPhase == ElevatorPhase::ARRIVING && pair.second == 0)
        {
            float pulse = 0.5f + 0.5f * std::sin(timeSec * 8.0f);
            col = glm::mix(glm::vec3(1.0f, 0.18f, 0.12f), glm::vec3(1.0f, 0.72f, 0.18f), pulse);
        }
        std::string prefix = "uLights[" + std::to_string(count) + "].";
        m_WorldShader->SetVector3(prefix + "position", l.position);
        m_WorldShader->SetVector3(prefix + "color", col * intensity);
        m_WorldShader->SetFloat(prefix + "radius", l.radius);
        ++count;
    }

    m_WorldShader->SetInt("uNumLights", count);
}

void DepthsLayer::RenderWorld()
{
    glClearColor(0.014f, 0.017f, 0.024f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glm::mat4 view = GetViewMatrix();
    glm::mat4 proj = GetProjectionMatrix();
    glm::vec3 camPos = GetCameraPos();
    glm::vec3 camFwd = GetCameraForward();

    m_WorldShader->use();
    m_WorldShader->SetMatrix("uView", view);
    m_WorldShader->SetMatrix("uProjection", proj);
    m_WorldShader->SetVector3("uViewPos", camPos);
    m_WorldShader->SetInt("uInspectorMode", 0);
    m_WorldShader->SetFloat("uAmbient", 0.055f);
    m_WorldShader->SetVector3("uFogColor", { 0.014f, 0.017f, 0.024f });
    m_WorldShader->SetFloat("uFogDensity", 0.052f);
    m_WorldShader->SetVector3("uDiffuse", { 1.0f, 1.0f, 1.0f });
    m_WorldShader->SetFloat("uDamageFlash", 0.0f);
    m_WorldShader->SetVector3("uEmissive", { 0.0f, 0.0f, 0.0f });
    m_WorldShader->SetFloat("uRoughness", 0.90f);

    m_WorldShader->SetInt("uFlashlightOn", m_FlashlightOn ? 1 : 0);
    m_WorldShader->SetVector3("uFlashPos", camPos);
    m_WorldShader->SetVector3("uFlashDir", camFwd);
    m_WorldShader->SetFloat("uFlashIntensity", 2.85f * m_FlashlightFlicker);

    UploadPointLights(Time::ElapsedTime);

    // 1. Cave shell
    if (auto* cave = m_Level.GetCaveShell())
    {
        m_WorldShader->SetMatrix("uModel", glm::mat4(1.0f));
        cave->Draw(*m_WorldShader, false);
    }

    // 2. Elevator cage & animated gate
    glm::vec3 elevC = m_Level.GetElevatorCenter();
    if (auto* cage = m_Level.GetModel("elevator_cage"))
    {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), elevC + glm::vec3(0.0f, m_ElevatorY, 0.0f));
        m_WorldShader->SetMatrix("uModel", m);
        cage->Draw(*m_WorldShader, true);
    }
    if (auto* door = m_Level.GetModel("elevator_door"))
    {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), elevC + glm::vec3(0.0f, m_ElevatorY + m_ElevatorDoorOpen * 2.95f, 1.76f));
        m_WorldShader->SetMatrix("uModel", m);
        door->Draw(*m_WorldShader, true);
    }

    // 3. Static props loaded from .dmesh
    for (const auto& prop : m_Level.GetProps())
    {
        auto* model = m_Level.GetModel(prop.modelKey);
        if (!model) continue;
        glm::mat4 m(1.0f);
        m = glm::translate(m, prop.position);
        m = glm::rotate(m, prop.rotationY, { 0.0f, 1.0f, 0.0f });
        m = glm::scale(m, prop.scale);
        m_WorldShader->SetMatrix("uModel", m);
        model->Draw(*m_WorldShader, true);
    }

    // 4. Mineable ore veins
    for (size_t i = 0; i < m_Level.GetOres().size(); ++i)
    {
        const auto& ore = m_Level.GetOres()[i];
        if (ore.depleted) continue;
        auto* model = m_Level.GetModel(ore.isCrystal ? "ore_vein_crystal" : "ore_vein_gold");
        if (!model) continue;

        glm::vec3 shake{ 0.0f };
        if (ore.shakeTimer > 0.0f)
            shake = { RandSigned() * 0.05f * ore.shakeTimer, 0.0f, RandSigned() * 0.05f * ore.shakeTimer };

        float dmgScale = 0.78f + 0.22f * (static_cast<float>(ore.hitsRemaining) / static_cast<float>(ore.maxHits));
        glm::mat4 m(1.0f);
        m = glm::translate(m, ore.position + shake);
        m = glm::rotate(m, ore.rotationY, { 0.0f, 1.0f, 0.0f });
        m = glm::scale(m, glm::vec3(ore.scale * dmgScale));
        m_WorldShader->SetMatrix("uModel", m);
        bool aimed = (static_cast<int>(i) == m_TargetOreIdx && m_Phase == GamePhase::PLAYING);
        m_WorldShader->SetVector3("uDiffuse", aimed ? glm::vec3(1.22f, 1.18f, 1.10f) : glm::vec3(1.0f));
        m_WorldShader->SetFloat("uDamageFlash", ore.hitFlash * 0.65f);
        model->Draw(*m_WorldShader, true);
    }
    m_WorldShader->SetVector3("uDiffuse", { 1.0f, 1.0f, 1.0f });
    m_WorldShader->SetFloat("uDamageFlash", 0.0f);

    // 5. Sound-based Creature
    if (auto* creature = m_Level.GetModel("creature"))
    {
        float gait = m_Creature.GetGaitPhase();
        float lurch = std::sin(gait) * 0.09f;
        float sway = std::sin(gait * 0.5f) * 0.06f;
        glm::mat4 m(1.0f);
        m = glm::translate(m, m_Creature.GetPosition() + glm::vec3(0.0f, std::fabs(lurch) * 0.55f, 0.0f));
        m = glm::rotate(m, m_Creature.GetYaw(), { 0.0f, 1.0f, 0.0f });
        m = glm::rotate(m, sway, { 0.0f, 0.0f, 1.0f });
        m_WorldShader->SetMatrix("uModel", m);
        creature->Draw(*m_WorldShader, true);
    }

    // 6. Spark particles
    if (!m_Particles.empty())
    {
        m_LineShader->use();
        glBindVertexArray(m_ParticleVAO);
        for (const auto& p : m_Particles)
        {
            glm::mat4 m = glm::translate(glm::mat4(1.0f), p.pos);
            m = glm::scale(m, glm::vec3(p.life / p.maxLife));
            m_LineShader->SetMatrix("uMVP", proj * view * m);
            m_LineShader->SetVector4("uColor", { p.color.r, p.color.g, p.color.b, p.life / p.maxLife });
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }
        glBindVertexArray(0);
    }

    // 7. First-person Pickaxe viewmodel (depth cleared so it never clips into walls!)
    if (m_Phase == GamePhase::PLAYING || m_Phase == GamePhase::PAUSED)
    {
        if (auto* pick = m_Level.GetModel("pickaxe"))
        {
            glClear(GL_DEPTH_BUFFER_BIT);
            m_WorldShader->use();
            m_WorldShader->SetMatrix("uView", glm::mat4(1.0f));
            m_WorldShader->SetMatrix("uProjection", proj);
            m_WorldShader->SetVector3("uViewPos", { 0.0f, 0.0f, 0.0f });
            m_WorldShader->SetVector3("uFlashPos", { 0.0f, 0.0f, 0.0f });
            m_WorldShader->SetVector3("uFlashDir", { 0.0f, 0.0f, -1.0f });
            m_WorldShader->SetFloat("uAmbient", 0.30f);

            float swingAngle = 0.0f;
            float swingZ = 0.0f;
            if (m_SwingTimer > 0.0f)
            {
                float u = 1.0f - (m_SwingTimer / m_SwingDuration);
                if (u < 0.30f)
                    swingAngle = (u / 0.30f) * 0.65f; // wind up
                else if (u < 0.52f)
                {
                    float s = (u - 0.30f) / 0.22f;
                    swingAngle = glm::mix(0.65f, -1.35f, s); // slam down
                    swingZ = -0.18f * s;
                }
                else
                {
                    float r = (u - 0.52f) / 0.48f;
                    swingAngle = glm::mix(-1.35f, 0.0f, r);
                    swingZ = -0.18f * (1.0f - r);
                }
            }

            float idleBob = std::sin(m_HeadBobPhase) * 0.015f;
            glm::mat4 vm(1.0f);
            vm = glm::translate(vm, { 0.38f, -0.52f + idleBob, -0.68f + swingZ });
            vm = glm::rotate(vm, glm::radians(-12.0f), { 0.0f, 1.0f, 0.0f });
            vm = glm::rotate(vm, swingAngle, { 1.0f, 0.0f, 0.15f });
            vm = glm::scale(vm, glm::vec3(0.68f));
            m_WorldShader->SetMatrix("uModel", vm);
            pick->Draw(*m_WorldShader, true);
        }
    }
}

void DepthsLayer::PushAABBWire(std::vector<glm::vec3>& lines, const glm::vec3& mn, const glm::vec3& mx) const
{
    glm::vec3 c[8] = {
        { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z }, { mx.x, mx.y, mn.z }, { mn.x, mx.y, mn.z },
        { mn.x, mn.y, mx.z }, { mx.x, mn.y, mx.z }, { mx.x, mx.y, mx.z }, { mn.x, mx.y, mx.z }
    };
    const int e[12][2] = {
        {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
    };
    for (const auto& pair : e)
    {
        lines.push_back(c[pair[0]]);
        lines.push_back(c[pair[1]]);
    }
}

void DepthsLayer::PushCrossMarker(std::vector<glm::vec3>& lines, const glm::vec3& p, float s) const
{
    lines.push_back(p + glm::vec3(-s, 0, 0)); lines.push_back(p + glm::vec3(s, 0, 0));
    lines.push_back(p + glm::vec3(0, -s, 0)); lines.push_back(p + glm::vec3(0, s, 0));
    lines.push_back(p + glm::vec3(0, 0, -s)); lines.push_back(p + glm::vec3(0, 0, s));
}

void DepthsLayer::RenderDebugLines(const glm::mat4& vp, const std::vector<glm::vec3>& lines, const glm::vec4& color)
{
    if (lines.empty()) return;
    m_LineShader->use();
    m_LineShader->SetMatrix("uMVP", vp);
    m_LineShader->SetVector4("uColor", color);
    glBindVertexArray(m_LineVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_LineVBO);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(lines.size() * sizeof(glm::vec3)), lines.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size()));
    glBindVertexArray(0);
}

void DepthsLayer::RenderInspector()
{
    glClearColor(0.06f, 0.07f, 0.09f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (m_InspectorModels.empty()) return;
    DMeshModel* model = m_InspectorModels[m_InspectorIndex].second;
    if (!model) return;

    glm::vec3 bMin = model->GetBoundsMin();
    glm::vec3 bMax = model->GetBoundsMax();
    glm::vec3 center = (bMin + bMax) * 0.5f;

    glm::vec3 camPos = center + glm::vec3(
        std::cos(m_InspectorPitch) * std::sin(m_InspectorYaw) * m_InspectorDist,
        std::sin(m_InspectorPitch) * m_InspectorDist,
        std::cos(m_InspectorPitch) * std::cos(m_InspectorYaw) * m_InspectorDist
    );

    glm::mat4 view = glm::lookAt(camPos, center, { 0.0f, 1.0f, 0.0f });
    glm::mat4 proj = GetProjectionMatrix();
    glm::mat4 vp = proj * view;

    // Ground grid
    std::vector<glm::vec3> grid;
    for (int i = -6; i <= 6; ++i)
    {
        float f = static_cast<float>(i);
        grid.push_back({ f, 0.0f, -6.0f }); grid.push_back({ f, 0.0f, 6.0f });
        grid.push_back({ -6.0f, 0.0f, f }); grid.push_back({ 6.0f, 0.0f, f });
    }
    RenderDebugLines(vp, grid, { 0.22f, 0.26f, 0.30f, 1.0f });

    glPolygonMode(GL_FRONT_AND_BACK, m_InspectorWireframe ? GL_LINE : GL_FILL);
    m_WorldShader->use();
    m_WorldShader->SetInt("uInspectorMode", 1);
    m_WorldShader->SetMatrix("uModel", glm::mat4(1.0f));
    m_WorldShader->SetMatrix("uView", view);
    m_WorldShader->SetMatrix("uProjection", proj);
    m_WorldShader->SetVector3("uViewPos", camPos);
    m_WorldShader->SetVector3("uDiffuse", { 1.0f, 1.0f, 1.0f });
    m_WorldShader->SetFloat("uDamageFlash", 0.0f);
    model->Draw(*m_WorldShader, true);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    if (m_InspectorShowBounds)
    {
        std::vector<glm::vec3> bounds;
        PushAABBWire(bounds, bMin, bMax);
        RenderDebugLines(vp, bounds, { 0.20f, 0.90f, 0.55f, 1.0f });
    }

    if (m_InspectorShowSockets)
    {
        std::vector<glm::vec3> socks;
        for (const auto& s : model->GetSockets())
            PushCrossMarker(socks, s.position, 0.18f);
        glDisable(GL_DEPTH_TEST);
        RenderDebugLines(vp, socks, { 1.0f, 0.72f, 0.18f, 1.0f });
        glEnable(GL_DEPTH_TEST);
    }
}

void DepthsLayer::OnImGuiRender()
{
    ImGuiIO& io = ImGui::GetIO();
    float w = io.DisplaySize.x;
    float h = io.DisplaySize.y;

    if (m_LoadFailed)
    {
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.5f }, ImGuiCond_Always, { 0.5f, 0.5f });
        ImGui::Begin("Asset Error", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
        ImGui::TextColored({ 1, 0.3f, 0.3f, 1 }, "Failed to load THE DEPTHS .dmesh assets:");
        ImGui::TextWrapped("%s", m_LoadError.c_str());
        ImGui::Text("Run: dmesh_compiler --generate-depths TheDepths/assets");
        ImGui::End();
        return;
    }

    if (m_InspectorMode)
    {
        ImGui::SetNextWindowPos({ 16, 16 }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ 360, h - 32 }, ImGuiCond_Always);
        ImGui::Begin(".dmesh / XML Pipeline Inspector [F2]", &m_InspectorMode);
        ImGui::TextDisabled("Round-trip: Blender -> .dmesh -> C++ -> OpenGL");
        ImGui::Separator();

        if (!m_InspectorModels.empty())
        {
            if (ImGui::Button("< Prev")) m_InspectorIndex = (m_InspectorIndex - 1 + static_cast<int>(m_InspectorModels.size())) % static_cast<int>(m_InspectorModels.size());
            ImGui::SameLine();
            if (ImGui::Button("Next >")) m_InspectorIndex = (m_InspectorIndex + 1) % static_cast<int>(m_InspectorModels.size());
            ImGui::SameLine();
            ImGui::Text("%d / %d", m_InspectorIndex + 1, static_cast<int>(m_InspectorModels.size()));

            if (ImGui::BeginCombo("Asset", m_InspectorModels[m_InspectorIndex].first.c_str()))
            {
                for (int i = 0; i < static_cast<int>(m_InspectorModels.size()); ++i)
                {
                    bool sel = (i == m_InspectorIndex);
                    if (ImGui::Selectable(m_InspectorModels[i].first.c_str(), sel))
                        m_InspectorIndex = i;
                }
                ImGui::EndCombo();
            }

            ImGui::Checkbox("Wireframe", &m_InspectorWireframe); ImGui::SameLine();
            ImGui::Checkbox("AABB", &m_InspectorShowBounds); ImGui::SameLine();
            ImGui::Checkbox("Sockets", &m_InspectorShowSockets);
            ImGui::Checkbox("Auto-Orbit", &m_InspectorAutoSpin);
            ImGui::Separator();

            const auto* m = m_InspectorModels[m_InspectorIndex].second;
            const auto& meta = m->GetMeta();
            ImGui::TextColored({ 0.95f, 0.78f, 0.35f, 1.0f }, "Binary Header (.dmesh v1)");
            ImGui::BulletText("File: %s", meta.meshFile.c_str());
            ImGui::BulletText("Vertices: %u | Triangles: %u", m->GetVertexCount(), m->GetIndexCount() / 3);
            ImGui::BulletText("Flags: 0x%X (Stride: 44 B)", m->GetFlags());
            ImGui::BulletText("Bounds Min: (%.2f, %.2f, %.2f)", m->GetBoundsMin().x, m->GetBoundsMin().y, m->GetBoundsMin().z);
            ImGui::BulletText("Bounds Max: (%.2f, %.2f, %.2f)", m->GetBoundsMax().x, m->GetBoundsMax().y, m->GetBoundsMax().z);

            ImGui::Separator();
            ImGui::TextColored({ 0.35f, 0.85f, 0.95f, 1.0f }, "XML Metadata (.dmeta.xml)");
            ImGui::BulletText("Category: %s | Author: %s", meta.category.c_str(), meta.author.c_str());
            ImGui::BulletText("Solid: %s | Tag: %s", meta.solid ? "true" : "false", meta.tag.c_str());
            if (meta.mineable)
                ImGui::BulletText("Mineable: hits=%d value=%d noise=%.1fm", meta.maxHits, meta.oreValue, meta.noiseRadius);

            ImGui::Separator();
            ImGui::Text("Submeshes (%zu):", m->GetSubmeshes().size());
            for (const auto& sm : m->GetSubmeshes())
            {
                ImGui::ColorButton(sm.materialName.c_str(), { sm.color.r, sm.color.g, sm.color.b, 1.0f }, 0, { 14, 14 });
                ImGui::SameLine();
                ImGui::Text("%s (%u tris, em=%.1f)", sm.name.c_str(), sm.indexCount / 3, sm.emissiveStrength);
            }

            ImGui::Separator();
            ImGui::Text("Sockets (%zu):", m->GetSockets().size());
            for (const auto& s : m->GetSockets())
                ImGui::BulletText("%s [%s] (%.2f, %.2f, %.2f)", s.name.c_str(), DMesh::SocketTagToString(s.tag), s.position.x, s.position.y, s.position.z);
        }
        ImGui::End();
        return;
    }

    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // Subtle crimson horror vignette when creature is near
    if (m_Phase == GamePhase::PLAYING || m_Phase == GamePhase::CAUGHT)
    {
        float dist = glm::length(m_Creature.GetPosition() - m_PlayerPos);
        float danger = std::clamp(1.0f - dist / 18.0f, 0.0f, 1.0f);
        if (m_Creature.GetState() == CreatureState::CHASE) danger = std::max(danger, 0.65f);
        if (m_Phase == GamePhase::CAUGHT) danger = 1.0f;
        if (danger > 0.05f)
        {
            float pulse = 0.72f + 0.28f * std::sin(Time::ElapsedTime * (4.0f + danger * 8.0f));
            ImU32 vig = IM_COL32(180, 18, 14, static_cast<int>(danger * pulse * 105.0f));
            float border = 55.0f + danger * 65.0f;
            dl->AddRectFilledMultiColor({ 0, 0 }, { w, border }, vig, vig, IM_COL32(180, 18, 14, 0), IM_COL32(180, 18, 14, 0));
            dl->AddRectFilledMultiColor({ 0, h - border }, { w, h }, IM_COL32(180, 18, 14, 0), IM_COL32(180, 18, 14, 0), vig, vig);
            dl->AddRectFilledMultiColor({ 0, 0 }, { border, h }, vig, IM_COL32(180, 18, 14, 0), IM_COL32(180, 18, 14, 0), vig);
            dl->AddRectFilledMultiColor({ w - border, 0 }, { w, h }, IM_COL32(180, 18, 14, 0), vig, vig, IM_COL32(180, 18, 14, 0));
        }
    }

    if (m_Phase == GamePhase::TITLE)
    {
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.45f }, ImGuiCond_Always, { 0.5f, 0.5f });
        ImGui::Begin("##Title", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        ImGui::SetWindowFontScale(2.6f);
        ImGui::TextColored({ 0.94f, 0.78f, 0.36f, 1.0f }, "THE DEPTHS");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::Spacing();
        ImGui::TextColored({ 0.78f, 0.80f, 0.84f, 1.0f }, "Low-Poly First-Person Mining Horror");
        ImGui::Spacing();
        ImGui::Text("Mine %d ore veins. Don't let the sound lure it. Extract via the elevator.", m_OreQuota);
        ImGui::Spacing();
        if (ImGui::Button("ENTER THE MINE  [SPACE]", { 240, 42 }))
            RestartGame();
        ImGui::SameLine();
        if (ImGui::Button("INSPECT .DMESH  [F2]", { 200, 42 }))
        {
            m_InspectorMode = true;
            Window::ToggleCursor(true);
        }
        ImGui::Spacing();
        ImGui::TextDisabled("WASD Move | Shift Sprint | C Crouch | F Headlamp | LMB Mine | E Elevator | M Mute");
        ImGui::End();
        return;
    }

    if (m_Phase == GamePhase::PAUSED)
    {
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.5f }, ImGuiCond_Always, { 0.5f, 0.5f });
        ImGui::Begin("Paused", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
        if (ImGui::Button("Resume  [ESC]", { 180, 32 }))
        {
            m_Phase = GamePhase::PLAYING;
            Window::ToggleCursor(false);
            Window::ResetMouseTracking();
        }
        if (ImGui::Button("Restart", { 180, 32 })) RestartGame();
        if (ImGui::Button(".dmesh Inspector [F2]", { 180, 32 })) m_InspectorMode = true;
        if (ImGui::Button("Quit", { 180, 32 }) && m_App) m_App->Stop();
        ImGui::End();
        return;
    }

    if (m_Phase == GamePhase::CAUGHT || m_Phase == GamePhase::EXTRACTED)
    {
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.48f }, ImGuiCond_Always, { 0.5f, 0.5f });
        ImGui::Begin("##End", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        ImGui::SetWindowFontScale(2.2f);
        if (m_Phase == GamePhase::EXTRACTED)
            ImGui::TextColored({ 0.30f, 0.95f, 0.52f, 1.0f }, "EXTRACTED");
        else
            ImGui::TextColored({ 0.95f, 0.20f, 0.16f, 1.0f }, "TAKEN BY THE DEPTHS");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::Spacing();
        ImGui::Text("Ore Collected: %d / %d   |   Time: %.1fs", m_OreCollected, m_OreQuota, m_RunTime);
        ImGui::Spacing();
        if (ImGui::Button("Descend Again  [R]", { 210, 38 }))
            RestartGame();
        ImGui::End();
        return;
    }

    // Active HUD — crosshair
    ImU32 crossCol = IM_COL32(230, 230, 230, 180);
    if (m_TargetOreIdx >= 0) crossCol = IM_COL32(255, 195, 65, 240);
    else if (m_NearElevatorLever && (m_ElevatorPhase == ElevatorPhase::READY || m_ElevatorPhase == ElevatorPhase::OPEN))
        crossCol = IM_COL32(75, 245, 130, 240);
    dl->AddLine({ w * 0.5f - 7, h * 0.5f }, { w * 0.5f + 7, h * 0.5f }, crossCol, 1.6f);
    dl->AddLine({ w * 0.5f, h * 0.5f - 7 }, { w * 0.5f, h * 0.5f + 7 }, crossCol, 1.6f);

    // Top-center objective banner
    ImGui::SetNextWindowPos({ w * 0.5f, 22 }, ImGuiCond_Always, { 0.5f, 0.0f });
    ImGui::Begin("##Objective", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
    switch (m_ElevatorPhase)
    {
    case ElevatorPhase::LOCKED:
        ImGui::TextColored({ 0.95f, 0.80f, 0.42f, 1.0f }, "OBJECTIVE: MINE %d MORE ORE  (%d / %d)", std::max(0, m_OreQuota - m_OreCollected), m_OreCollected, m_OreQuota);
        break;
    case ElevatorPhase::READY:
        ImGui::TextColored({ 0.35f, 0.95f, 0.55f, 1.0f }, "QUOTA MET! RETURN TO ELEVATOR SHAFT & PRESS [E]");
        break;
    case ElevatorPhase::ARRIVING:
        ImGui::TextColored({ 1.0f, 0.38f, 0.25f, 1.0f }, "ALARM ACTIVE — ELEVATOR ARRIVING IN %.1fs!", std::max(0.0f, m_ElevatorTimer));
        break;
    case ElevatorPhase::OPEN:
        ImGui::TextColored({ 0.30f, 1.0f, 0.52f, 1.0f }, "ELEVATOR OPEN! STEP INSIDE & PRESS [E] TO ASCEND");
        break;
    case ElevatorPhase::ASCENDING:
        ImGui::TextColored({ 0.85f, 0.95f, 1.0f, 1.0f }, "ASCENDING TO SURFACE...");
        break;
    }
    ImGui::End();

    // Context prompt
    if (m_TargetOreIdx >= 0)
    {
        const auto& ore = m_Level.GetOres()[m_TargetOreIdx];
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.56f }, ImGuiCond_Always, { 0.5f, 0.0f });
        ImGui::Begin("##Prompt", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        ImGui::TextColored(ore.isCrystal ? ImVec4(0.35f, 0.95f, 1.0f, 1.0f) : ImVec4(1.0f, 0.82f, 0.30f, 1.0f),
                           "[LMB] Mine %s (%d/%d)  +%d Ore  |  Noise: %.0fm",
                           ore.isCrystal ? "Crystal Vein" : "Gold Vein",
                           ore.hitsRemaining, ore.maxHits, ore.oreValue, ore.noiseRadius);
        ImGui::End();
    }
    else if (m_NearElevatorLever && m_ElevatorPhase == ElevatorPhase::READY)
    {
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.56f }, ImGuiCond_Always, { 0.5f, 0.0f });
        ImGui::Begin("##PromptElev", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        ImGui::TextColored({ 0.35f, 1.0f, 0.55f, 1.0f }, "[E] Call Extraction Elevator (VERY LOUD!)");
        ImGui::End();
    }
    else if (m_NearElevatorLever && m_ElevatorPhase == ElevatorPhase::OPEN)
    {
        ImGui::SetNextWindowPos({ w * 0.5f, h * 0.56f }, ImGuiCond_Always, { 0.5f, 0.0f });
        ImGui::Begin("##PromptAscend", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
        ImGui::TextColored({ 0.35f, 1.0f, 0.55f, 1.0f }, "[E] Close Gate & Ascend");
        ImGui::End();
    }

    // Bottom-left compact diegetic status
    ImGui::SetNextWindowPos({ 18, h - 122 }, ImGuiCond_Always);
    ImGui::Begin("##Status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
    ImGui::TextColored({ 0.96f, 0.78f, 0.28f, 1.0f }, "ORE  %d / %d", m_OreCollected, m_OreQuota);
    ImVec4 noiseCol = m_NoiseLevel > 0.65f ? ImVec4(1.0f, 0.28f, 0.22f, 1.0f) : ImVec4(0.95f, 0.72f, 0.25f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, noiseCol);
    ImGui::ProgressBar(m_NoiseLevel, { 190, 14 }, m_LastNoiseTimer > 0.0f ? m_LastNoiseLabel.c_str() : "QUIET");
    ImGui::PopStyleColor();
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.42f, 0.78f, 0.92f, 1.0f));
    ImGui::ProgressBar(m_Stamina, { 190, 10 }, m_IsSprinting ? "SPRINT" : (m_IsCrouching ? "STEALTH" : "STAMINA"));
    ImGui::PopStyleColor();
    ImGui::TextDisabled("LAMP: %s [F]  |  INSPECTOR [F2]", m_FlashlightOn ? "ON" : "OFF");
    ImGui::End();

    // Bottom-right threat pulse indicator (sound-focused, no exact coordinates!)
    float cDist = glm::length(m_Creature.GetPosition() - m_PlayerPos);
    ImGui::SetNextWindowPos({ w - 210, h - 68 }, ImGuiCond_Always);
    ImGui::Begin("##Threat", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground);
    ImVec4 stateCol = { 0.45f, 0.70f, 0.55f, 0.85f };
    if (m_Creature.GetState() == CreatureState::CHASE) stateCol = { 1.0f, 0.20f, 0.16f, 1.0f };
    else if (m_Creature.GetState() == CreatureState::ALERT || m_Creature.GetState() == CreatureState::INVESTIGATE)
        stateCol = { 1.0f, 0.62f, 0.18f, 1.0f };
    ImGui::TextColored(stateCol, "STALKER: %s", m_Creature.GetStateName());
    ImGui::TextDisabled("PROXIMITY: %s", cDist < 10.0f ? "DANGER" : (cDist < 22.0f ? "NEAR" : "DISTANT"));
    ImGui::End();
}
