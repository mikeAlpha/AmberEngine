#include "TheProtocolFPSLayer.h"

#include "Core/Application.h"
#include "Core/Input.h"
#include "Core/Math.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"
#include "Scene/Components/NavigationComponent.h"
#include "Scene/Serialization/ComponentXml.h"
#include "Scene/TerrainChunkStreamer.h"

#include <GLFW/glfw3.h>
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace
{
    constexpr float kMuzzleDuration = 0.12f;
    constexpr float kImpactDuration = 0.3f;

    void DrawBox(const DMeshModel& model, Shader& shader, const glm::mat4& parent,
                 const glm::vec3& position, const glm::vec3& scale,
                 const glm::vec3& color, const glm::vec3& emissive = glm::vec3(0))
    {
        glm::mat4 transform = glm::translate(parent, position);
        transform = glm::scale(transform, scale);
        shader.SetMatrix("uModel", transform);
        shader.SetVector3("uDiffuse", color);
        shader.SetVector3("uEmissive", emissive);
        shader.SetFloat("uRoughness", 0.85f);
        shader.SetFloat("uDamageFlash", 0.0f);
        model.Draw(shader, false);
    }

    void DrawRifle(const DMeshModel& model, const DMeshModel& box, Shader& shader, const glm::mat4& transform,
                   bool flash, const DMeshAnimator* animator = nullptr)
    {
        shader.SetVector3("uDiffuse", {1, 1, 1});
        shader.SetVector3("uEmissive", {0, 0, 0});
        shader.SetFloat("uDamageFlash", 0);
        if (model.IsAnimated())
        {
            if (animator && animator->GetModel() == &model)
                model.Draw(shader, animator->GetNodeTransforms(), transform, true);
            else
                model.Draw(shader, model.ComputeRestPoseTransforms(), transform, true);
        }
        else
        {
            shader.SetMatrix("uModel", transform);
            model.Draw(shader, true);
        }
        if (flash)
        {
            const glm::vec3 color(1.0f, 0.55f, 0.10f);
            const glm::vec3 glow(0.7f, 0.25f, 0.02f);
            DrawBox(box, shader, transform, {0, 0, -0.58f}, {0.18f, 0.06f, 0.18f}, color, glow);
            DrawBox(box, shader, transform, {0, 0, -0.58f}, {0.06f, 0.18f, 0.18f}, color, glow);
        }
    }
}

TheProtocolFPSLayer::TheProtocolFPSLayer(Application* app, std::filesystem::path dataRoot,
                                         std::string sceneName)
    : m_App(app), m_DataRoot(std::move(dataRoot)), m_SceneName(std::move(sceneName))
{
}

TheProtocolFPSLayer::~TheProtocolFPSLayer() = default;

void TheProtocolFPSLayer::OnAttach()
{
    if (!m_App->GetWindow().GetNativeWindow())
    {
        std::cerr << "[TheProtocolFPS] Could not create a game window.\n";
        m_App->Stop();
        return;
    }
    glEnable(GL_DEPTH_TEST);
    m_Shader = std::make_unique<Shader>(
        Shader::FromSource(BuiltinShaders::LIT_VERTEX, BuiltinShaders::LIT_FRAGMENT, "TheProtocolFPS"));
    std::string error;
    if (m_Shader->IsValid())
    {
        m_WeaponModel = DMeshIO::LoadModel((m_DataRoot / "assets" / "AK-74M.dmesh").string(), "", &error);
        if ((!m_WeaponModel || !m_WeaponModel->IsValid()) && error.empty())
            error = "Could not load the weapon mesh.";
        if (m_WeaponModel && m_WeaponModel->IsValid())
        {
            m_BoxModel = DMeshIO::LoadModel((m_DataRoot / "assets" / "greybox_cube.dmesh").string(), "", &error);
            if ((!m_BoxModel || !m_BoxModel->IsValid()) && error.empty())
                error = "Could not load the placeholder geometry.";
        }
    }
    if (!m_Shader->IsValid() || !m_WeaponModel || !m_WeaponModel->IsValid() ||
        !m_BoxModel || !m_BoxModel->IsValid() || !LoadEncounter(error))
    {
        std::cerr << "[TheProtocolFPS] "
                  << (error.empty() ? "Could not create the scene shader." : error) << '\n';
        m_App->Stop();
        return;
    }
    m_WeaponAnimator.SetModel(m_WeaponModel.get());
    if (m_WeaponModel && m_WeaponModel->IsAnimated())
    {
        std::cout << "[TheProtocolFPS] Weapon clips (" << m_WeaponModel->GetAnimClips().size() << "):";
        for (const auto& clip : m_WeaponModel->GetAnimClips())
            std::cout << " '" << clip.name << "'";
        std::cout << '\n';
    }
    if (m_WeaponAnimator.HasClip("Weapon_Idle"))
        m_WeaponAnimator.Play("Weapon_Idle", true, 0.0f);
    else if (m_WeaponAnimator.HasClip("Idle"))
        m_WeaponAnimator.Play("Idle", true, 0.0f);
    ResetEncounter();
    Window::ToggleCursor(false);
    m_Ready = true;
}

void TheProtocolFPSLayer::OnDetach()
{
    Window::ToggleCursor(true);
    m_WeaponAnimator.SetModel(nullptr);
    m_Sectors.reset();
    m_TerrainStreamer.reset();
    m_Terrain = {};
    m_Scene.Clear();
    m_Navigation.Clear();
    m_WeaponModel.reset();
    m_BoxModel.reset();
    m_Shader.reset();
}

bool TheProtocolFPSLayer::LoadEncounter(std::string& error)
{
    if (!m_Scene.LoadFromFile((m_DataRoot / "scenes" / m_SceneName).string(), &error) ||
        !m_Scene.LoadAssets((m_DataRoot / "assets").string(), m_Shader.get(), &error, true))
        return false;
    m_PlayerObject = m_Scene.FindObject("player");
    SceneObject* exit = m_Scene.FindObject("exit");
    if (!m_PlayerObject || !exit)
    {
        error = "The prototype scene requires player and exit objects.";
        return false;
    }
    m_Spawn = m_PlayerObject->GetComponent<TransformComponent>()->Position;
    m_Exit = exit->GetComponent<TransformComponent>()->Position;

    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* terrain = object->GetComponent<TerrainComponent>();
        if (terrain)
        {
            const auto* transform = object->GetComponent<TransformComponent>();
            if (m_Terrain.terrain || glm::length(transform->Rotation) > 0.0001f ||
                transform->Scale.x <= 0 || transform->Scale.y <= 0 || transform->Scale.z <= 0)
            {
                error = "The prototype supports one unrotated terrain with positive scale.";
                return false;
            }
            m_Terrain = {terrain, transform};
            const auto trees = terrain->chunks == 1 ? terrain->TreeBounds() : std::vector<AABB>{};
            for (const AABB& tree : trees)
            {
                const glm::vec3 a = transform->Position + tree.min * transform->Scale;
                const glm::vec3 b = transform->Position + tree.max * transform->Scale;
                m_Obstacles.push_back({{glm::min(a, b), glm::max(a, b)}, true, true});
            }
        }
        const auto* collider = object->GetComponent<ColliderComponent>();
        if (!collider)
            continue;
        if (const auto* terrainCollider = dynamic_cast<const TerrainColliderComponent*>(collider))
        {
            if (!terrainCollider->Validate(&error))
                return false;
            m_Terrain.collider = terrainCollider;
            continue;
        }
        const auto* transform = object->GetComponent<TransformComponent>();
        if (collider->shape != ColliderShape::AABB ||
            glm::length(transform->Rotation) > 0.0001f)
        {
            error = "Prototype collision currently requires unrotated AABB colliders: " + object->Name;
            return false;
        }
        const glm::vec3 a = transform->Position + collider->bounds.min * transform->Scale;
        const glm::vec3 b = transform->Position + collider->bounds.max * transform->Scale;
        Protocol::Obstacle obstacle;
        obstacle.bounds.min = glm::min(a, b);
        obstacle.bounds.max = glm::max(a, b);
        obstacle.movement = collider->blocksPlayer;
        obstacle.sight = collider->blocksLineOfSight;
        m_Obstacles.push_back(obstacle);
    }

    if (m_Terrain.terrain && m_Terrain.terrain->chunks > 1)
    {
        const auto* transform = m_Terrain.transform;
        const float chunkSize = m_Terrain.terrain->size / m_Terrain.terrain->chunks;
        const float originX = transform->Position.x - m_Terrain.terrain->size * 0.5f;
        const float originZ = transform->Position.z - m_Terrain.terrain->size * 0.5f;
        const auto aligned = [](float value) {
            return std::abs(value * 0.5f - std::round(value * 0.5f)) < 0.0001f;
        };
        if (glm::length(transform->Scale - glm::vec3(1)) > 0.0001f ||
            !aligned(chunkSize) || !aligned(originX) || !aligned(originZ))
        {
            error = "Streamed terrain requires unit scale and chunk edges aligned to the 2-unit navigation grid.";
            return false;
        }
        const auto* terrainObject = m_Terrain.terrain->GetOwner();
        const auto* navigation = terrainObject->GetComponent<NavigationComponent>();
        const bool walkable = navigation && navigation->walkable;
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* otherNavigation = object->GetComponent<NavigationComponent>();
            if (object.get() != terrainObject && otherNavigation && otherNavigation->walkable)
            {
                error = "Streamed terrain currently supports only the terrain as walkable geometry.";
                return false;
            }
        }
        std::vector<AABB> blockers;
        for (const auto& obstacle : m_Obstacles)
            if (obstacle.movement) blockers.push_back(obstacle.bounds);
        m_StaticObstacles = m_Obstacles;
        try
        {
            m_TerrainStreamer = std::make_unique<TerrainChunkStreamer>(
                *m_Terrain.terrain, m_Terrain.transform->GetTransform(), std::move(blockers), walkable);
        }
        catch (const std::invalid_argument& exception)
        {
            error = exception.what();
            return false;
        }
        catch (const std::system_error& exception)
        {
            error = std::string("Could not start terrain workers: ") + exception.what();
            return false;
        }
        if (!walkable)
            std::cerr << "[TheProtocolFPS] No walkable terrain Navigation component; soldiers cannot navigate.\n";
    }
    else
    {
        if (!Protocol::BuildNavigation(m_Scene, m_Obstacles, m_Navigation, &error))
            return false;
        if (m_Navigation.Empty())
            std::cerr << "[TheProtocolFPS] No walkable Navigation components; soldiers cannot navigate.\n";
    }

    std::filesystem::path sectorFile = m_DataRoot / "scenes" / m_SceneName;
    sectorFile.replace_extension(".sectors.xml");
    std::error_code fileError;
    const bool hasSectors = std::filesystem::exists(sectorFile, fileError);
    if (fileError)
    {
        error = "Could not check sector configuration: " + fileError.message();
        return false;
    }
    if (hasSectors)
    {
        XmlDocument document;
        int seed;
        float size;
        if (!document.LoadFromFile(sectorFile.string(), &error))
            return false;
        if (document.root.tag != "EnemySectors")
        {
            error = "Sector configuration must have an EnemySectors root.";
            return false;
        }
        if (!ComponentXml::ParseInt(document.root, "seed", seed, &error) ||
            !ComponentXml::ParseFloat(document.root, "sectorSize", size, &error))
            return false;
        if (seed < 0 || !m_TerrainStreamer ||
            std::abs(size - m_Terrain.terrain->size / m_Terrain.terrain->chunks) > 0.001f)
        {
            error = "Enemy sectors require a nonnegative seed and a sector size matching streamed terrain chunks.";
            return false;
        }
        const auto* navigation = m_Terrain.terrain->GetOwner()->GetComponent<NavigationComponent>();
        if (!navigation || !navigation->walkable)
        {
            error = "Enemy sectors require walkable streamed terrain.";
            return false;
        }
        const float half = m_Terrain.terrain->size * 0.5f;
        const glm::vec2 origin(m_Terrain.transform->Position.x - half,
                               m_Terrain.transform->Position.z - half);
        m_Sectors = std::make_unique<Protocol::SectorPopulation>(
            static_cast<uint32_t>(seed), size, m_Terrain.terrain->chunks, origin);
        for (int i = 0; i < 3; ++i)
            if (SceneObject* object = m_Scene.FindObject("soldier-" + std::to_string(i)))
                object->Visible = false;
    }

    for (int i = 0; !m_Sectors && i < 3; ++i)
    {
        SceneObject* object = m_Scene.FindObject("soldier-" + std::to_string(i));
        SceneObject* patrol = m_Scene.FindObject("patrol-" + std::to_string(i));
        if (!object || !patrol || !object->GetComponent<RenderComponent>())
        {
            error = "The prototype scene requires soldier-0..2 with Render and patrol-0..2 markers.";
            return false;
        }
        Protocol::Soldier soldier;
        soldier.position = object->GetComponent<TransformComponent>()->Position;
        soldier.patrol[0] = soldier.position;
        soldier.patrol[1] = patrol->GetComponent<TransformComponent>()->Position;
        if (!Protocol::CanOccupy(soldier.position, 0.35f, m_Obstacles))
        {
            error = object->Name + " is inside a blocking collider.";
            return false;
        }
        m_InitialSoldiers.push_back(soldier);
        m_TerrainSoldierSpawnChecked.push_back(false);
        m_SoldierObjects.push_back(object);
        m_SoldierColors.push_back(object->GetComponent<RenderComponent>()->Diffuse);
    }
    if (!Protocol::CanOccupy(m_Spawn, 0.35f, m_Obstacles))
    {
        error = "Player spawn is inside a blocking collider.";
        return false;
    }
    return true;
}

bool TheProtocolFPSLayer::StreamedTerrainLoadedAt(const glm::vec3& position) const
{
    if (!m_TerrainStreamer)
        return true;
    const glm::vec3 local(glm::inverse(m_Terrain.transform->GetTransform()) * glm::vec4(position, 1));
    return m_TerrainStreamer->HasVisualAt(local);
}

bool TheProtocolFPSLayer::UpdateTerrainStreaming(std::string& error)
{
    if (!m_TerrainStreamer)
        return true;
    const glm::mat4 matrix = m_Terrain.transform->GetTransform();
    const glm::vec3 local(glm::inverse(matrix) * glm::vec4(m_Player, 1));
    if (!m_TerrainStreamer->Update(local, &error, 1.0f))
        return false;
    m_Obstacles = m_StaticObstacles;
    for (const auto& entry : m_TerrainStreamer->Chunks())
        if (entry.second.model)
            for (const AABB& tree : entry.second.trees)
            {
                const glm::vec3 a(matrix * glm::vec4(tree.min, 1));
                const glm::vec3 b(matrix * glm::vec4(tree.max, 1));
                m_Obstacles.push_back({{glm::min(a, b), glm::max(a, b)}, true, true});
            }
    if (m_TerrainNavigationRevision != m_TerrainStreamer->NavigationRevision())
    {
        if (!m_TerrainNavigationPending)
        {
            for (auto& soldier : m_Soldiers)
            {
                soldier.path.clear();
                soldier.repath = 0;
            }
        }
        m_TerrainNavigationPending = true;
        if (!m_TerrainStreamer->ApplyNavigation(m_Navigation, m_TerrainNavigationRevision, &error))
            return false;
        m_TerrainNavigationPending = m_TerrainNavigationRevision != m_TerrainStreamer->NavigationRevision();
    }
    if (m_Sectors)
    {
        std::map<Protocol::SectorCoordinate, const NavigationMesh*> ready;
        for (const auto& entry : m_TerrainStreamer->Chunks())
            if (entry.second.model && entry.second.navigation)
                ready.emplace(entry.first, entry.second.navigation.get());
        m_Sectors->Update(ready, m_Soldiers, m_Terrain, m_Obstacles, m_Spawn);
    }
    if (!m_TerrainSpawnChecked && StreamedTerrainLoadedAt(m_Spawn))
    {
        if (!Protocol::CanOccupy(m_Spawn, 0.35f, m_Obstacles))
        {
            error = "Player spawn is inside a streamed tree collider.";
            return false;
        }
        m_TerrainSpawnChecked = true;
    }
    for (size_t i = 0; i < m_InitialSoldiers.size(); ++i)
        if (!m_TerrainSoldierSpawnChecked[i] && StreamedTerrainLoadedAt(m_InitialSoldiers[i].position))
        {
            if (!Protocol::CanOccupy(m_InitialSoldiers[i].position, 0.35f, m_Obstacles))
            {
                error = "Soldier spawn is inside a streamed tree collider.";
                return false;
            }
            m_TerrainSoldierSpawnChecked[i] = true;
        }
    return true;
}

void TheProtocolFPSLayer::ResetEncounter()
{
    m_Player = m_Spawn;
    m_PlayerVerticalVelocity = 0;
    if (m_Sectors) m_Sectors->Reset();
    m_Soldiers = m_InitialSoldiers;
    m_Yaw = -90;
    m_Pitch = 0;
    m_Health = 100;
    m_Ammo = 12;
    m_Reserve = 36;
    m_NoiseTimer = m_FireCooldown = m_ReloadTimer = 0;
    m_NoiseNotice = 0;
    m_PlayerMuzzleFlash = 0;
    m_Feedback = {};
    m_Impacts.clear();
    m_NoiseLabel.clear();
    m_Crouched = m_Paused = m_Won = false;
    m_AimBlend = 0.0f;
    m_EyeHeight = 1.6f;
    m_BlockFireUntilReleased = true;
    Window::ToggleCursor(false);
}

glm::vec3 TheProtocolFPSLayer::Forward() const
{
    const float yaw = glm::radians(m_Yaw);
    const float pitch = glm::radians(m_Pitch);
    return glm::normalize(glm::vec3(std::cos(yaw) * std::cos(pitch),
                                    std::sin(pitch),
                                    std::sin(yaw) * std::cos(pitch)));
}

void TheProtocolFPSLayer::Fire(Protocol::Noise& noise)
{
    if (m_Ammo <= 0 || m_FireCooldown > 0 || m_ReloadTimer > 0)
        return;
    --m_Ammo;
    m_FireCooldown = 0.25f;
    m_PlayerMuzzleFlash = kMuzzleDuration;
    if (m_WeaponAnimator.HasClip("Weapon_Fire"))
        m_WeaponAnimator.Play("Weapon_Fire", false, 0.03f);
    else if (m_WeaponAnimator.HasClip("Fire"))
        m_WeaponAnimator.Play("Fire", false, 0.03f);
    else if (m_WeaponAnimator.HasClip("Shoot"))
        m_WeaponAnimator.Play("Shoot", false, 0.03f);
    noise = {true, m_Player, 25.0f, "gunfire"};
    const glm::vec3 eye = m_Player + glm::vec3(0, m_EyeHeight, 0);
    const glm::vec3 direction = Forward();
    float nearest = 100.0f;
    float blockerDistance;
    const bool hitWall = Protocol::RaycastSight(eye, direction, nearest, m_Obstacles,
                                                m_Terrain.collider, blockerDistance);
    if (hitWall)
        nearest = blockerDistance;
    Protocol::Soldier* hitSoldier = nullptr;
    for (auto& soldier : m_Soldiers)
    {
        if (soldier.health <= 0)
            continue;
        AABB bounds;
        bounds.min = soldier.position + glm::vec3(-0.4f, 0, -0.4f);
        bounds.max = soldier.position + glm::vec3(0.4f, 1.8f, 0.4f);
        float distance = 0;
        if (bounds.IntersectsRay(eye, direction, nearest, distance) && distance < nearest)
        {
            nearest = distance;
            hitSoldier = &soldier;
        }
    }
    if (hitSoldier || hitWall)
    {
        if (m_Impacts.size() >= 16)
            m_Impacts.erase(m_Impacts.begin());
        m_Impacts.push_back({eye + direction * std::max(0.0f, nearest - 0.06f),
                            hitSoldier != nullptr, kImpactDuration});
    }
    if (hitSoldier)
    {
        hitSoldier->health -= 50;
        hitSoldier->hitFlash = 0.3f;
        if (hitSoldier->health > 0 && hitSoldier->state != Protocol::State::Combat)
        {
            hitSoldier->clue = m_Player + glm::vec3(1.5f, 0, -1.5f);
            hitSoldier->source = "damage";
            hitSoldier->state = Protocol::State::Investigate;
            hitSoldier->stateTime = 0;
            hitSoldier->repath = 0;
            hitSoldier->path.clear();
        }
    }
}

void TheProtocolFPSLayer::UpdatePlayer(float dt, Protocol::Noise& noise)
{
    m_Yaw += Input::GetMouseDX() * 0.10f;
    m_Pitch = std::clamp(m_Pitch + Input::GetMouseDY() * 0.10f, -85.0f, 85.0f);
    m_Crouched = Input::IsKeyPressed(GLFW_KEY_LEFT_CONTROL);
    const bool sprint = !m_Crouched && Input::IsKeyPressed(GLFW_KEY_LEFT_SHIFT);
    const glm::vec3 forward = glm::normalize(glm::vec3(Forward().x, 0, Forward().z));
    const glm::vec3 right(-forward.z, 0, forward.x);
    glm::vec3 movement(0);
    if (Input::IsKeyPressed(GLFW_KEY_W)) movement += forward;
    if (Input::IsKeyPressed(GLFW_KEY_S)) movement -= forward;
    if (Input::IsKeyPressed(GLFW_KEY_D)) movement += right;
    if (Input::IsKeyPressed(GLFW_KEY_A)) movement -= right;
    if (glm::length(movement) > 0.001f)
    {
        movement = glm::normalize(movement) * (sprint ? 6.0f : m_Crouched ? 1.8f : 3.5f) * dt;
        glm::vec3 next = m_Player + glm::vec3(movement.x, 0, 0);
        if (m_Terrain.terrain && StreamedTerrainLoadedAt(next))
            Protocol::MoveOnTerrain(m_Player, next, m_Obstacles, m_Terrain);
        else if (!m_Terrain.terrain && Protocol::CanOccupy(next, 0.35f, m_Obstacles)) m_Player.x = next.x;
        next = m_Player + glm::vec3(0, 0, movement.z);
        if (m_Terrain.terrain && StreamedTerrainLoadedAt(next))
            Protocol::MoveOnTerrain(m_Player, next, m_Obstacles, m_Terrain);
        else if (!m_Terrain.terrain && Protocol::CanOccupy(next, 0.35f, m_Obstacles)) m_Player.z = next.z;
        m_NoiseTimer -= dt;
        if (sprint && m_NoiseTimer <= 0)
        {
            noise = {true, m_Player, 12.0f, "sprinting"};
            m_NoiseTimer = 0.8f;
        }
    }
    Protocol::ApplyGravity(m_Player, m_PlayerVerticalVelocity, dt, m_Terrain);
    m_FireCooldown = std::max(0.0f, m_FireCooldown - dt);
    if (m_ReloadTimer > 0)
    {
        m_ReloadTimer -= dt;
        if (m_ReloadTimer <= 0)
        {
            const int amount = std::min(12 - m_Ammo, m_Reserve);
            m_Ammo += amount;
            m_Reserve -= amount;
        }
    }
    if (Input::IsKeyJustPressed(GLFW_KEY_R) && m_ReloadTimer <= 0 &&
        m_Ammo < 12 && m_Reserve > 0)
    {
        m_ReloadTimer = 1.5f;
        if (m_WeaponAnimator.HasClip("Weapon_Reload"))
            m_WeaponAnimator.Play("Weapon_Reload", false, 0.06f);
        else if (m_WeaponAnimator.HasClip("Reload"))
            m_WeaponAnimator.Play("Reload", false, 0.06f);
    }
    if (!Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT))
        m_BlockFireUntilReleased = false;
    if (!m_BlockFireUntilReleased && Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT))
        Fire(noise);

    if (m_WeaponModel && m_WeaponModel->IsAnimated())
    {
        const std::string& curr = m_WeaponAnimator.GetCurrentClipName();
        const bool playingAction = m_WeaponAnimator.IsPlaying() &&
            (curr == "Weapon_Fire" || curr == "Weapon_Reload" || curr == "Fire" || curr == "Reload");
        if (!playingAction)
        {
            const bool moving = glm::length(movement) > 0.001f;
            const char* targetClip = (moving && sprint && m_WeaponAnimator.HasClip("Weapon_Sprint"))
                ? "Weapon_Sprint"
                : (moving && m_WeaponAnimator.HasClip("Weapon_Walk"))
                    ? "Weapon_Walk"
                    : (m_WeaponAnimator.HasClip("Weapon_Idle") ? "Weapon_Idle" : "Idle");
            if (m_WeaponAnimator.HasClip(targetClip) &&
                (curr != targetClip || !m_WeaponAnimator.IsPlaying()))
            {
                m_WeaponAnimator.Play(targetClip, true, 0.08f);
            }
        }
    }
}

void TheProtocolFPSLayer::RenderWeapons(const glm::mat4& view, const glm::mat4& projection)
{
    m_Shader->SetMatrix("uView", view);
    m_Shader->SetMatrix("uProjection", projection);
    for (const auto& soldier : m_Soldiers)
    {
        if (soldier.health <= 0)
            continue;
        if (m_Sectors)
        {
            const float flash = std::clamp(soldier.hitFlash / 0.3f, 0.0f, 1.0f);
            const glm::vec3 color = glm::mix(glm::vec3(0.35f, 0.4f, 0.25f),
                                             glm::vec3(1.0f, 0.04f, 0.03f), flash);
            DrawBox(*m_BoxModel, *m_Shader, glm::mat4(1),
                    soldier.position + glm::vec3(0, 0.9f, 0), {0.7f, 1.8f, 0.5f}, color);
        }
        const float yaw = std::atan2(-soldier.facing.x, -soldier.facing.z);
        glm::mat4 transform = glm::translate(glm::mat4(1), soldier.position + glm::vec3(0, 1.2f, 0));
        transform = glm::rotate(transform, yaw, glm::vec3(0, 1, 0));
        transform = glm::translate(transform, glm::vec3(0.3f, 0, -0.25f));
        DrawRifle(*m_WeaponModel, *m_BoxModel, *m_Shader, transform, soldier.muzzleFlash > 0);
    }
    for (const Impact& impact : m_Impacts)
    {
        const float size = 0.06f + (1.0f - impact.time / kImpactDuration) * 0.14f;
        const glm::vec3 color = impact.soldier ? glm::vec3(1.0f, 0.08f, 0.04f)
                                               : glm::vec3(1.0f, 0.65f, 0.2f);
        const glm::mat4 transform = glm::translate(glm::mat4(1), impact.position);
        DrawBox(*m_BoxModel, *m_Shader, transform, {0,0,0}, {size * 2, size * 0.4f, size * 0.4f}, color, color * 0.4f);
        DrawBox(*m_BoxModel, *m_Shader, transform, {0,0,0}, {size * 0.4f, size * 2, size * 0.4f}, color, color * 0.4f);
    }

    if (m_Health <= 0)
        return;
    glClear(GL_DEPTH_BUFFER_BIT);
    m_Shader->SetMatrix("uView", glm::mat4(1));
    m_Shader->SetVector3("uViewPos", glm::vec3(0));
    const glm::vec3 offset = Math::Lerp(glm::vec3(0.09f, -0.10f, -0.35f),
                                        glm::vec3(0.0f, -0.05f, -0.3f), m_AimBlend);

    DrawRifle(*m_WeaponModel, *m_BoxModel, *m_Shader, glm::translate(glm::mat4(1), offset),
              m_PlayerMuzzleFlash > 0, &m_WeaponAnimator);
}

void TheProtocolFPSLayer::OnUpdate(float dt)
{
    if (!m_Ready)
        return;
    m_Performance.Frame();
    std::string terrainError;
    if (!UpdateTerrainStreaming(terrainError))
    {
        std::cerr << "[TheProtocolFPS] Terrain streaming failed: " << terrainError << '\n';
        m_App->Stop();
        m_Ready = false;
        return;
    }
    if (m_Health > 0 && !m_Won && Input::IsKeyJustPressed(GLFW_KEY_ESCAPE))
    {
        m_Paused = !m_Paused;
        if (!m_Paused)
            m_BlockFireUntilReleased = true;
        Window::ToggleCursor(m_Paused);
    }
#if defined(AMBER_DEBUG_TOOLS)
    if (Input::IsKeyJustPressed(GLFW_KEY_F2))
        m_Debug = !m_Debug;
#endif
    if ((m_Health <= 0 || m_Won) && Input::IsKeyJustPressed(GLFW_KEY_ENTER))
    {
        ResetEncounter();
        if (m_WeaponAnimator.HasClip("Weapon_Idle"))
            m_WeaponAnimator.Play("Weapon_Idle", true, 0.0f);
        else if (m_WeaponAnimator.HasClip("Idle"))
            m_WeaponAnimator.Play("Idle", true, 0.0f);
    }

    if (!m_Paused)
    {
        m_Feedback.Update(dt);
        m_PlayerMuzzleFlash = std::max(0.0f, m_PlayerMuzzleFlash - dt);
        m_WeaponAnimator.Update(dt);
        if (m_WeaponModel && m_WeaponModel->IsAnimated() && !m_WeaponAnimator.IsPlaying())
        {
            if (m_WeaponAnimator.HasClip("Weapon_Idle"))
                m_WeaponAnimator.Play("Weapon_Idle", true, 0.08f);
            else if (m_WeaponAnimator.HasClip("Idle"))
                m_WeaponAnimator.Play("Idle", true, 0.08f);
        }
        for (auto& impact : m_Impacts)
            impact.time -= dt;
        m_Impacts.erase(std::remove_if(m_Impacts.begin(), m_Impacts.end(),
            [](const Impact& impact) { return impact.time <= 0; }), m_Impacts.end());
    }

    if (!m_Paused && m_Health > 0 && !m_Won)
    {
        const bool aiming = Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_RIGHT);
        m_AimBlend = Math::SmoothLerp(m_AimBlend, aiming ? 1.0f : 0.0f, 12.0f, dt);
        m_EyeHeight = Math::SmoothLerp(m_EyeHeight, m_Crouched ? 0.95f : 1.6f, 10.0f, dt);
    }

    if (!m_Paused && m_Health > 0 && !m_Won && StreamedTerrainLoadedAt(m_Player))
    {
        Protocol::Noise noise;
        UpdatePlayer(dt, noise);
        m_NoiseNotice = std::max(0.0f, m_NoiseNotice - dt);
        if (noise.active)
        {
            m_NoiseNotice = 1.0f;
            m_NoiseLabel = noise.source;
        }
        const int damage = m_TerrainNavigationPending ? 0 : Protocol::UpdateSoldiers(
            m_Soldiers, m_Player, m_Crouched, dt, noise, m_Obstacles, m_Navigation,
            m_Terrain.terrain ? &m_Terrain : nullptr);
        m_Health = std::max(0, m_Health - damage);
        if (damage > 0)
        {
            m_Feedback.Hit(m_Health <= 0, m_EyeHeight);
            if (m_Health <= 0)
                Window::ToggleCursor(true);
        }
        if (m_Health > 0 &&
            glm::length(glm::vec2(m_Player.x - m_Exit.x, m_Player.z - m_Exit.z)) < 2.0f)
        {
            m_Won = true;
            Window::ToggleCursor(true);
        }
        m_Scene.Update(dt);
    }
    m_PlayerObject->GetComponent<TransformComponent>()->Position = m_Player;
    for (size_t i = 0; !m_Sectors && i < m_Soldiers.size(); ++i)
    {
        auto* transform = m_SoldierObjects[i]->GetComponent<TransformComponent>();
        transform->Position = m_Soldiers[i].position + glm::vec3(0, 0.9f, 0);
        m_SoldierObjects[i]->Visible = m_Soldiers[i].health > 0;
        auto* render = m_SoldierObjects[i]->GetComponent<RenderComponent>();
        const float flash = std::clamp(m_Soldiers[i].hitFlash / 0.3f, 0.0f, 1.0f);
        render->Diffuse = glm::mix(m_SoldierColors[i], glm::vec3(1.0f, 0.04f, 0.03f), flash);
    }
    glClearColor(0.28f, 0.34f, 0.36f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float fall = m_Feedback.FallProgress();
    const float eyeHeight = m_Feedback.dying
        ? Math::Lerp(m_Feedback.fallStartHeight, 0.25f, fall)
        : m_EyeHeight;
    const glm::vec3 eye = m_Player + glm::vec3(0, eyeHeight, 0);
    const glm::vec3 forward = Forward();
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0, 1, 0)));
    const glm::vec3 upright = glm::normalize(glm::cross(right, forward));
    const float roll = glm::radians(65.0f) * fall;
    const glm::vec3 up = upright * std::cos(roll) + right * std::sin(roll);
    const glm::mat4 view = glm::lookAt(eye, eye + forward, up);
    const float fov = Math::Lerp(65.0f, 42.0f, m_AimBlend);
    const float farPlane = m_TerrainStreamer
        ? std::max(200.0f, m_Terrain.terrain->viewDistance +
                   1.5f * m_Terrain.terrain->size / m_Terrain.terrain->chunks)
        : 200.0f;
    const glm::mat4 projection = glm::perspective(glm::radians(fov),
        m_App->GetWindow().GetAspectRatio(), 0.1f, farPlane);
    m_Shader->use();
    m_Shader->SetVector3("uViewPos", eye);
    m_Shader->SetInt("uInspectorMode", 1);
    m_Scene.Render(projection, view);
    if (m_TerrainStreamer)
    {
        m_Shader->use();
        const glm::mat4 terrainTransform = m_Terrain.transform->GetTransform();
        const glm::mat4 localToClip = projection * view * terrainTransform;
        m_Shader->SetMatrix("uModel", terrainTransform);
        m_Shader->SetMatrix("uView", view);
        m_Shader->SetMatrix("uProjection", projection);
        m_Shader->SetVector3("uDiffuse", {1, 1, 1});
        m_Shader->SetFloat("uDamageFlash", 0);
        for (const auto& entry : m_TerrainStreamer->Chunks())
            if (entry.second.model && TerrainChunkStreamer::IntersectsFrustum(
                    entry.second.model->GetBoundsMin(), entry.second.model->GetBoundsMax(), localToClip))
            {
                entry.second.model->Draw(*m_Shader, false);
                m_TerrainStreamer->DrawVegetation(*m_Shader, entry.second);
            }
    }
    RenderWeapons(view, projection);
}

void TheProtocolFPSLayer::OnImGuiRender()
{
    if (!m_Ready)
        return;
    if (m_Feedback.hitTime > 0)
    {
        const float strength = m_Feedback.hitTime / Protocol::PlayerFeedback::HitDuration;
        const int alpha = static_cast<int>(110.0f * strength);
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(190, 0, 0, alpha));
    }
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("HUD", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs);
    ImGui::TextUnformatted("Reach the northern exit.");
    if (m_TerrainStreamer && !StreamedTerrainLoadedAt(m_Player))
        ImGui::TextUnformatted("Loading terrain...");
    ImGui::Text("Health %d   Rifle %d / %d%s", m_Health, m_Ammo, m_Reserve,
                m_ReloadTimer > 0 ? "  RELOADING" : "");
    char fpsText[32] = "--";
    char cpuText[32] = "--";
    if (const auto fps = m_Performance.Metrics().Fps())
        std::snprintf(fpsText, sizeof(fpsText), "%.1f", *fps);
    if (const auto cpu = m_Performance.Metrics().CpuPercent())
        std::snprintf(cpuText, sizeof(cpuText), "%.1f%%", *cpu);
    else if (m_Performance.CpuError())
        std::snprintf(cpuText, sizeof(cpuText), "unavailable");
    ImGui::Text("FPS: %s   CPU (game): %s", fpsText, cpuText);
    if (m_NoiseNotice > 0)
        ImGui::Text("Noise: %s", m_NoiseLabel.c_str());
    for (const auto& soldier : m_Soldiers)
    {
        if (soldier.health > 0 && glm::length(soldier.position - m_Player) < 14.0f &&
            (soldier.state == Protocol::State::Investigate ||
             soldier.state == Protocol::State::Search))
        {
            ImGui::TextUnformatted("Nearby voices: soldiers are searching.");
            break;
        }
    }
    ImGui::TextUnformatted("WASD move | Shift sprint | Ctrl crouch | Mouse aim");
    ImGui::TextUnformatted("LMB fire | RMB aim | R reload | Esc pause");
    ImGui::End();
    const ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    if (m_Health > 0 && !m_Won && !m_Paused)
    {
        ImGui::GetForegroundDrawList()->AddLine(ImVec2(center.x - 5, center.y),
            ImVec2(center.x + 5, center.y), IM_COL32_WHITE);
        ImGui::GetForegroundDrawList()->AddLine(ImVec2(center.x, center.y - 5),
            ImVec2(center.x, center.y + 5), IM_COL32_WHITE);
    }
    if (m_Paused || m_Health <= 0 || m_Won)
    {
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.9f);
        ImGui::Begin("Encounter", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        if (m_Health <= 0)
            ImGui::TextUnformatted("You were eliminated.");
        else if (m_Won)
            ImGui::TextUnformatted("Route reached.");
        else
            ImGui::TextUnformatted("Paused");
        if (m_Paused && ImGui::Button("Resume"))
        {
            m_Paused = false;
            m_BlockFireUntilReleased = true;
            Window::ToggleCursor(false);
        }
        if (ImGui::Button("Restart encounter"))
        {
            ResetEncounter();
            if (m_WeaponAnimator.HasClip("Weapon_Idle"))
                m_WeaponAnimator.Play("Weapon_Idle", true, 0.0f);
            else if (m_WeaponAnimator.HasClip("Idle"))
                m_WeaponAnimator.Play("Idle", true, 0.0f);
        }
        if (m_Health <= 0 || m_Won)
            ImGui::TextUnformatted("Enter also restarts");
        if (ImGui::Button("Quit"))
            m_App->GetWindow().Close();
        ImGui::End();
    }
#if defined(AMBER_DEBUG_TOOLS)
    if (m_Debug)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 145), ImGuiCond_FirstUseEver);
        ImGui::Begin("AI debug (F2)", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        if (m_Sectors)
        {
            const auto coordinate = m_Sectors->CoordinateAt(m_Player);
            if (coordinate.first >= 0)
            {
                const auto plan = m_Sectors->Plan(coordinate);
                ImGui::Text("Sector %d, %d: %s (%d planned)",
                            coordinate.first, coordinate.second,
                            Protocol::SectorDensityName(plan.density), plan.count);
            }
        }
        for (size_t i = 0; i < m_Soldiers.size(); ++i)
        {
            const auto& s = m_Soldiers[i];
            ImGui::Text("Soldier %zu: %s (%s)", i, Protocol::StateName(s.state), s.source.c_str());
            ImGui::Text("  clue %.1f, %.1f | destination %.1f, %.1f | timer %.1f",
                        s.clue.x, s.clue.z, s.destination.x, s.destination.z, s.stateTime);
        }
        ImGui::End();
    }
#endif
}
