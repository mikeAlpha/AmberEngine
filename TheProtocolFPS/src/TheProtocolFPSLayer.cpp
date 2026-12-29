#include "TheProtocolFPSLayer.h"

#include "Core/Application.h"
#include "Core/Math.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"
#include "Scene/Components/NavigationComponent.h"
#include "Scene/Serialization/ComponentXml.h"
#include "Scene/TerrainChunkStreamer.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace
{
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
                   bool flash, const DMeshAnimator* animator = nullptr,
                   const glm::vec3& muzzleOffset = glm::vec3(0, 0, -0.58f))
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
            DrawBox(box, shader, transform, muzzleOffset, {0.18f, 0.06f, 0.18f}, color, glow);
            DrawBox(box, shader, transform, muzzleOffset, {0.06f, 0.18f, 0.18f}, color, glow);
        }
    }
}

TheProtocolFPSLayer::TheProtocolFPSLayer(Application* app, std::filesystem::path dataRoot,
                                         std::string sceneName, std::vector<WeaponDefinition> loadout)
    : m_App(app), m_DataRoot(std::move(dataRoot)), m_SceneName(std::move(sceneName)),
      m_Controller(std::move(loadout)), m_UI(m_Controller)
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
        m_EnemyWeaponModel = LoadWeaponModel("AK-74M.dmesh", error);
        if (m_EnemyWeaponModel)
        {
            m_BoxModel = DMeshIO::LoadModel((m_DataRoot / "assets" / "greybox_cube.dmesh").string(), "", &error);
            if ((!m_BoxModel || !m_BoxModel->IsValid()) && error.empty())
                error = "Could not load the placeholder geometry.";
        }
    }
    if (!m_Shader->IsValid() || !m_EnemyWeaponModel ||
        !m_BoxModel || !m_BoxModel->IsValid() || !LoadEncounter(error) || !ResetEncounter(error))
    {
        std::cerr << "[TheProtocolFPS] "
                  << (error.empty() ? "Could not create the scene shader." : error) << '\n';
        m_App->Stop();
        return;
    }
    Window::ToggleCursor(false);
    m_Ready = true;
}

void TheProtocolFPSLayer::OnDetach()
{
    Window::ToggleCursor(true);
    m_Controller.UnbindWeapons();
    m_Sectors.reset();
    m_TerrainStreamer.reset();
    m_Terrain = {};
    m_Scene.Clear();
    m_Navigation.Clear();
    m_EnemyWeaponModel = nullptr;
    m_WeaponModels.clear();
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
    const glm::vec3 local(glm::inverse(matrix) * glm::vec4(m_Controller.m_Player, 1));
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

DMeshModel* TheProtocolFPSLayer::LoadWeaponModel(const std::string& assetPath, std::string& error)
{
    std::string resolvedPath;
    if (!Scene::ResolveAssetPath((m_DataRoot / "assets").string(), assetPath, resolvedPath, &error))
        return nullptr;
    const auto existing = m_WeaponModels.find(resolvedPath);
    if (existing != m_WeaponModels.end())
        return existing->second.get();
    auto model = DMeshIO::LoadModel(resolvedPath, "", &error);
    if (!model || !model->IsValid())
    {
        if (error.empty())
            error = "Could not load weapon model: " + resolvedPath;
        return nullptr;
    }
    DMeshModel* result = model.get();
    m_WeaponModels.emplace(resolvedPath, std::move(model));
    return result;
}

bool TheProtocolFPSLayer::ResetEncounter(std::string& error)
{
    m_Controller.Reset(m_Spawn);
    for (size_t i = 0; i < m_Controller.GetInventory().WeaponCount(); ++i)
    {
        WeaponItem* weapon = m_Controller.WeaponAt(i);
        DMeshModel* model = LoadWeaponModel(weapon->Definition().assetPath, error);
        if (!model)
            return false;
        m_Controller.BindWeapon(i, *model, *m_Shader);
    }
    if (m_Sectors) m_Sectors->Reset();
    m_Soldiers = m_InitialSoldiers;
    m_Won = false;
    m_UI.SetModal(UIHandler::Modal::None);
    Window::ToggleCursor(false);
    return true;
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
        DrawRifle(*m_EnemyWeaponModel, *m_BoxModel, *m_Shader, transform, soldier.muzzleFlash > 0);
    }
    for (const PlayerController::Impact& impact : m_Controller.m_Impacts)
    {
        const float size = 0.06f + (1.0f - impact.time / kImpactDuration) * 0.14f;
        const glm::vec3 color = impact.soldier ? glm::vec3(1.0f, 0.08f, 0.04f)
                                               : glm::vec3(1.0f, 0.65f, 0.2f);
        const glm::mat4 transform = glm::translate(glm::mat4(1), impact.position);
        DrawBox(*m_BoxModel, *m_Shader, transform, {0,0,0}, {size * 2, size * 0.4f, size * 0.4f}, color, color * 0.4f);
        DrawBox(*m_BoxModel, *m_Shader, transform, {0,0,0}, {size * 0.4f, size * 2, size * 0.4f}, color, color * 0.4f);
    }

    if (m_Controller.m_Health <= 0)
        return;
    glClear(GL_DEPTH_BUFFER_BIT);
    m_Shader->SetMatrix("uView", glm::mat4(1));
    m_Shader->SetVector3("uViewPos", glm::vec3(0));
    WeaponItem* weapon = m_Controller.WeaponAt(m_Controller.GetInventory().SelectedWeaponIndex());
    if (!weapon || !weapon->Object().Visible)
        throw std::logic_error("The equipped weapon scene object is missing or hidden.");
    auto* transform = weapon->Object().GetComponent<TransformComponent>();
    auto* render = weapon->Object().GetComponent<RenderComponent>();
    if (!transform || !render || !render->DMeshPtr || !render->ShaderPtr || !render->AnimatorPtr)
        throw std::logic_error("The equipped weapon scene object is not bound to a model.");
    const auto& definition = weapon->Definition();
    transform->Position = Math::Lerp(definition.hipOffset, definition.aimOffset, m_Controller.m_AimBlend);
    DrawRifle(*render->DMeshPtr, *m_BoxModel, *render->ShaderPtr, transform->GetTransform(),
              m_Controller.m_PlayerMuzzleFlash > 0, render->AnimatorPtr, definition.muzzleOffset);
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
    const InputManager::Frame input = InputManager::Read();
    if (m_Controller.m_Health > 0 && !m_Won)
        m_UI.HandleInput(input);
    if (m_Controller.m_Health > 0 && !m_Won && !m_UI.HasModal())
        m_Controller.CycleWeapons(input.player.scrollY);
#if defined(AMBER_DEBUG_TOOLS)
    if (input.debug)
        m_Debug = !m_Debug;
#endif
    if ((m_Controller.m_Health <= 0 || m_Won) && input.restart)
    {
        std::string error;
        if (!ResetEncounter(error))
        {
            std::cerr << "[TheProtocolFPS] Could not restart encounter: " << error << '\n';
            m_App->Stop();
            m_Ready = false;
            return;
        }
    }

    if (!m_UI.Paused())
        m_Controller.UpdateEffects(dt, m_Controller.m_Health > 0 && !m_Won,
                                   !m_UI.HasModal() && input.player.aim);

    if (!m_UI.Paused() && m_Controller.m_Health > 0 && !m_Won && StreamedTerrainLoadedAt(m_Controller.m_Player))
    {
        Protocol::Noise noise;
        InputManager::PlayerInput playerInput = m_UI.HasModal()
            ? InputManager::PlayerInput{} : input.player;
        if (m_UI.HasModal())
            playerInput.crouch = m_Controller.m_Crouched;
        m_Controller.Update(dt, noise, playerInput, m_Terrain, m_Obstacles, m_Soldiers,
                            [this](const glm::vec3& position) { return StreamedTerrainLoadedAt(position); });
        const int damage = m_TerrainNavigationPending ? 0 : Protocol::UpdateSoldiers(
            m_Soldiers, m_Controller.m_Player, m_Controller.m_Crouched, dt, noise, m_Obstacles, m_Navigation,
            m_Terrain.terrain ? &m_Terrain : nullptr);
        m_Controller.ApplyDamage(damage);
        if (damage > 0)
        {
            if (m_Controller.m_Health <= 0)
                m_UI.SetModal(UIHandler::Modal::Death);
        }
        if (m_Controller.m_Health > 0 &&
            glm::length(glm::vec2(m_Controller.m_Player.x - m_Exit.x, m_Controller.m_Player.z - m_Exit.z)) < 2.0f)
        {
            m_Won = true;
            m_UI.SetModal(UIHandler::Modal::Victory);
        }
        m_Scene.Update(dt);
    }
    m_PlayerObject->GetComponent<TransformComponent>()->Position = m_Controller.m_Player;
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
    const float fall = m_Controller.m_Feedback.FallProgress();
    const float eyeHeight = m_Controller.m_Feedback.dying
        ? Math::Lerp(m_Controller.m_Feedback.fallStartHeight, 0.25f, fall)
        : m_Controller.m_EyeHeight;
    const glm::vec3 eye = m_Controller.m_Player + glm::vec3(0, eyeHeight, 0);
    const glm::vec3 forward = m_Controller.Forward();
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0, 1, 0)));
    const glm::vec3 upright = glm::normalize(glm::cross(right, forward));
    const float roll = glm::radians(65.0f) * fall;
    const glm::vec3 up = upright * std::cos(roll) + right * std::sin(roll);
    const glm::mat4 view = glm::lookAt(eye, eye + forward, up);
    const float fov = Math::Lerp(65.0f, 42.0f, m_Controller.m_AimBlend);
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
    const auto action = m_UI.Render(m_Performance, m_Soldiers,
        m_TerrainStreamer && !StreamedTerrainLoadedAt(m_Controller.m_Player), m_Sectors.get(), m_Debug);
    if (action == UIHandler::Action::Restart)
    {
        std::string error;
        if (!ResetEncounter(error))
        {
            std::cerr << "[TheProtocolFPS] Could not restart encounter: " << error << '\n';
            m_App->Stop();
            m_Ready = false;
        }
    }
    else if (action == UIHandler::Action::Quit)
        m_App->GetWindow().Close();
}
