#include "MineLevel.h"
#include "Assets/DMeshLoader.h"

#include <filesystem>

bool MineLevel::Build(const std::string& assetsDir, std::string* outError)
{
    const std::filesystem::path projectRoot = std::filesystem::path(assetsDir).parent_path();
    const std::filesystem::path candidates[] = {
        projectRoot / "scenes" / "the_depths.dscene",
        projectRoot / "scene" / "the_depths.dscene"
    };
    std::error_code error;
    for (const auto& candidate : candidates)
    {
        const bool isFile = std::filesystem::is_regular_file(candidate, error);
        if (error)
        {
            if (outError) *outError = "Could not inspect source scene '" + candidate.string() +
                                      "': " + error.message();
            return false;
        }
        if (isFile)
            return LoadScene(candidate.string(), assetsDir, nullptr, outError);
    }
    if (outError) *outError = "No source .dscene found under '" + projectRoot.string() +
                              "'. Create a scene in the Level Editor before building the game.";
    return false;
}

bool MineLevel::SaveScene(const std::string& scenePath, std::string* outError) const
{
    if (m_Scene.GetObjects().empty())
    {
        if (outError) *outError = "Cannot save an empty MineLevel scene.";
        return false;
    }
    return m_Scene.SaveToFile(scenePath, outError);
}

bool MineLevel::LoadScene(const std::string& scenePath, const std::string& assetsDir,
                          Shader* shader, std::string* outError)
{
    m_OreObjects.clear();
    m_NavigationMesh.Clear();
    m_TotalOreValue = 0;
    m_PlayerSpawn = glm::vec3(0.0f);
    m_CreatureSpawn = glm::vec3(0.0f);
    m_ElevatorCenter = glm::vec3(0.0f);
    m_ElevatorLeverPos = glm::vec3(0.0f);

    if (!m_Scene.LoadFromFile(scenePath, outError))
        return false;

    SceneObject* elevatorCage = m_Scene.FindObject("elevator-cage");
    SceneObject* elevatorDoor = m_Scene.FindObject("elevator-door");
    SceneObject* pickaxe = m_Scene.FindObject("pickaxe-viewmodel");
    SceneObject* creature = m_Scene.FindObject("creature");
    if (!elevatorCage || !elevatorDoor || !pickaxe || !creature)
    {
        if (outError) *outError = "The mine .dscene is missing creature, elevator-cage, elevator-door, or pickaxe-viewmodel.";
        return false;
    }

    const auto* cageTransform = elevatorCage->GetComponent<TransformComponent>();
    const auto* creatureTransform = creature->GetComponent<TransformComponent>();
    if (!cageTransform || !creatureTransform)
    {
        if (outError) *outError = "The mine .dscene requires Transform components on elevator-cage and creature.";
        return false;
    }

    m_ElevatorCenter = cageTransform->Position;
    m_CreatureSpawn = creatureTransform->Position;
    m_ElevatorLeverPos = m_ElevatorCenter + glm::vec3(1.25f, 1.45f, 1.25f);
    if (const SceneObject* player = m_Scene.FindObject("player"))
    {
        const auto* playerTransform = player->GetComponent<TransformComponent>();
        if (!playerTransform)
        {
            if (outError) *outError = "The mine .dscene player object requires a Transform component.";
            return false;
        }
        m_PlayerSpawn = playerTransform->Position;
    }

    if (!m_Scene.LoadAssets(assetsDir, shader, outError))
        return false;
    if (!ValidateMeshColliders(outError))
        return false;
    if (!m_NavigationMesh.Build(m_Scene, outError))
        return false;

    for (const auto& object : m_Scene.GetObjects())
    {
        if (object->GetComponent<MineOreComponent>())
        {
            auto* ore = object->GetComponent<MineOreComponent>();
            m_OreObjects.push_back(object.get());
            m_TotalOreValue += ore->oreValue;
        }
    }

    return true;
}

bool MineLevel::ValidateMeshColliders(std::string* outError) const
{
    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* collider = object->GetComponent<ColliderComponent>();
        if (!collider || collider->shape != ColliderShape::MeshFootprint)
            continue;

        const auto* render = object->GetComponent<RenderComponent>();
        if (!render || !render->DMeshPtr ||
            render->DMeshPtr->GetColliderPieces().empty())
        {
            if (outError) *outError = "Mesh-footprint collider on object '" + object->Name +
                                      "' requires a render mesh with a non-degenerate XZ footprint.";
            return false;
        }
    }
    return true;
}

void MineLevel::ResetOres()
{
    for (SceneObject* object : m_OreObjects)
    {
        auto* o = object->GetComponent<MineOreComponent>();
        o->depleted = false;
        o->hitsRemaining = o->maxHits;
        o->hitFlash = 0.0f;
        o->shakeTimer = 0.0f;
    }
}

