#include "LevelEditorLayer.h"
#include "EditorAssetLoader.h"

#include "Assets/DMeshLoader.h"
#include "Core/Application.h"
#include "Core/Input.h"
#include "Platform/Window.h"
#include "Physics/ColliderComponent.h"
#include "Physics/TerrainColliderComponent.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"
#include "Scene/Components/GridGroundComponent.h"
#include "Scene/Components/RenderComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TerrainChunkStreamer.h"

#include <GLFW/glfw3.h>
#include <glad/glad.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#endif

namespace
{
    constexpr float kGizmoHitRadius = 9.0f;
    constexpr float kGizmoOriginHitRadius = 11.0f;

    bool IsProjectName(const std::string& projectName)
    {
        const std::filesystem::path path(projectName);
        return !projectName.empty() && !path.has_parent_path() &&
               !path.has_root_name() && projectName != "." && projectName != "..";
    }

    bool IsDirectory(const std::filesystem::path& path)
    {
        std::error_code error;
        return std::filesystem::is_directory(path, error) && !error;
    }

    std::filesystem::path SelectDMeshFile()
    {
#ifdef _WIN32
        char selectedPath[MAX_PATH] = {};
        OPENFILENAMEA dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.lpstrFilter = "DMesh files (*.dmesh)\0*.dmesh\0All files (*.*)\0*.*\0";
        dialog.lpstrFile = selectedPath;
        dialog.nMaxFile = MAX_PATH;
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameA(&dialog))
            return std::filesystem::path(selectedPath);
#endif
        return {};
    }

    float DistanceToSegment(const glm::vec2& point, const glm::vec2& start,
                            const glm::vec2& end, float* outAlong = nullptr)
    {
        const glm::vec2 segment = end - start;
        const float lengthSquared = glm::dot(segment, segment);
        const float along = lengthSquared > 0.0f
                                ? std::clamp(glm::dot(point - start, segment) / lengthSquared, 0.0f, 1.0f)
                                : 0.0f;
        if (outAlong)
            *outAlong = along;
        return glm::length(point - (start + segment * along));
    }

    std::string GridCellsToText(const std::vector<std::string>& cells)
    {
        std::string text;
        for (const std::string& row : cells)
        {
            text += row;
            text.push_back('\n');
        }
        return text;
    }

    std::vector<std::string> GridTextToCells(const char* text)
    {
        std::vector<std::string> cells;
        std::istringstream input(text ? text : "");
        std::string row;
        while (std::getline(input, row))
        {
            if (!row.empty() && row.back() == '\r')
                row.pop_back();
            if (!row.empty())
                cells.push_back(std::move(row));
        }
        return cells;
    }

    int ResizeGridTextBuffer(ImGuiInputTextCallbackData* data)
    {
        auto* buffer = static_cast<std::vector<char>*>(data->UserData);
        buffer->resize(static_cast<size_t>(data->BufTextLen) + 1);
        data->Buf = buffer->data();
        return 0;
    }

    glm::vec3 AxisVector(int axis)
    {
        glm::vec3 result(0.0f);
        result[axis] = 1.0f;
        return result;
    }
}

LevelEditorLayer::LevelEditorLayer(Application* app, std::string projectName,
                                   std::filesystem::path executablePath)
    : m_App(app),
      m_ProjectName(std::move(projectName)),
      m_ExecutablePath(std::move(executablePath))
{
}

LevelEditorLayer::~LevelEditorLayer() = default;

void LevelEditorLayer::OnAttach()
{
    try
    {
        m_AssetLoader = std::make_unique<EditorAssetLoader>();
    }
    catch (const std::system_error& error)
    {
        m_Status = "Could not start asset loader: " + std::string(error.what());
        std::cerr << "[LevelEditor] " << m_Status << "\n";
        return;
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    m_WorldShader = std::make_unique<Shader>(
        Shader::FromSource(BuiltinShaders::LIT_VERTEX, BuiltinShaders::LIT_FRAGMENT, "LevelEditor"));
    if (!m_WorldShader->IsValid())
    {
        m_Status = "Failed to create the editor world shader.";
        return;
    }

    m_ColliderShader = std::make_unique<Shader>(
        Shader::FromSource(BuiltinShaders::UNLIT_VERTEX, BuiltinShaders::UNLIT_FRAGMENT,
                           "LevelEditorColliders"));
    if (!m_ColliderShader->IsValid())
    {
        m_Status = "Failed to create the editor collider visualization shader.";
        return;
    }

    glGenVertexArrays(1, &m_ColliderVAO);
    glGenBuffers(1, &m_ColliderVBO);
    glBindVertexArray(m_ColliderVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_ColliderVBO);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glBindVertexArray(0);

    std::string error;
    if (!ResolveProject(&error))
    {
        m_Status = error;
        return;
    }

    if (m_SceneFiles.empty())
    {
        m_Status = "No .dscene files found in " + (m_ProjectRoot / "scenes").string();
        RefreshMeshAssets(&error);
        return;
    }

    if (!LoadScene(m_SceneFiles.front(), &error))
        m_Status = error;
}

void LevelEditorLayer::OnDetach()
{
    m_AssetLoader.reset();
    m_TerrainStreamers.clear();
    m_Scene.Clear();
    m_GridModels.clear();
    m_MeshModels.clear();
    m_SelectedObject = nullptr;
    if (m_ColliderVBO)
    {
        glDeleteBuffers(1, &m_ColliderVBO);
        m_ColliderVBO = 0;
    }
    if (m_ColliderVAO)
    {
        glDeleteVertexArrays(1, &m_ColliderVAO);
        m_ColliderVAO = 0;
    }
}

bool LevelEditorLayer::ResolveProject(std::string* outError)
{
    if (!IsProjectName(m_ProjectName))
    {
        if (outError) *outError = "Project name must be a single folder name: " + m_ProjectName;
        return false;
    }

    std::error_code error;
    const std::filesystem::path currentRoot =
        std::filesystem::current_path(error) / m_ProjectName;
    if (!error && IsDirectory(currentRoot / "assets"))
        m_ProjectRoot = currentRoot;

    std::filesystem::path search = std::filesystem::absolute(m_ExecutablePath, error).parent_path();
    for (int level = 0; m_ProjectRoot.empty() && !error && level < 8; ++level)
    {
        const std::filesystem::path candidate = search / m_ProjectName;
        if (IsDirectory(candidate / "assets"))
        {
            m_ProjectRoot = candidate;
            break;
        }
        const std::filesystem::path parent = search.parent_path();
        if (parent == search)
            break;
        search = parent;
    }

    if (m_ProjectRoot.empty())
    {
        if (outError) *outError = "Could not locate project '" + m_ProjectName +
                                  "' with an assets/ directory.";
        return false;
    }

    m_AssetDirectory = m_ProjectRoot / "assets";
    const std::filesystem::path scenesDirectory = m_ProjectRoot / "scenes";
    if (!IsDirectory(scenesDirectory))
    {
        if (outError) *outError = "Project scene directory does not exist: " + scenesDirectory.string();
        return false;
    }

    for (const auto& entry : std::filesystem::directory_iterator(scenesDirectory, error))
    {
        if (error)
        {
            if (outError) *outError = "Could not enumerate scene directory: " + error.message();
            return false;
        }
        if (entry.is_regular_file(error) && !error && entry.path().extension() == ".dscene")
            m_SceneFiles.push_back(entry.path());
    }
    if (error)
    {
        if (outError) *outError = "Could not enumerate scene directory: " + error.message();
        return false;
    }

    std::sort(m_SceneFiles.begin(), m_SceneFiles.end());
    return true;
}

bool LevelEditorLayer::RefreshMeshAssets(std::string* outError)
{
    if (!m_AssetLoader)
    {
        if (outError) *outError = "Asset loader is not available.";
        return false;
    }

    EditorAssetLoader::Request request;
    request.kind = EditorAssetLoader::Kind::Scan;
    request.id = ++m_NextAssetRequest;
    request.generation = m_SceneGeneration;
    request.assetDirectory = m_AssetDirectory;
    m_ScanRequest = request.id;
    m_PendingRequests.insert(request.id);
    m_AssetLoader->Submit(std::move(request));
    return true;
}

bool LevelEditorLayer::LoadScene(const std::filesystem::path& scenePath, std::string* outError)
{
    Scene loaded;
    if (!loaded.LoadFromFile(scenePath.string(), outError))
        return false;
    for (const auto& object : loaded.GetObjects())
    {
        const auto* render = object->GetComponent<RenderComponent>();
        const auto* grid = object->GetComponent<GridGroundComponent>();
        const auto* terrain = object->GetComponent<TerrainComponent>();
        if ((grid && terrain) || ((grid || terrain) && render && !render->AssetPath.empty()))
        {
            if (outError) *outError = "Object '" + object->Name +
                                      "' cannot combine generated geometry with another mesh.";
            return false;
        }
        const auto* collider = object->GetComponent<ColliderComponent>();
        if (const auto* terrainCollider = dynamic_cast<const TerrainColliderComponent*>(collider))
        {
            if (!terrainCollider->Validate(outError))
                return false;
        }
        if (collider && collider->shape == ColliderShape::MeshFootprint && !grid &&
            (!render || render->AssetPath.empty()))
        {
            if (outError) *outError = "Mesh-footprint collider on '" + object->Name +
                                      "' requires a render mesh.";
            return false;
        }
    }

    const bool importsCancelled = !m_ImportRequests.empty();
    m_AssetLoader->SetGeneration(++m_SceneGeneration);
    m_PendingRequests.clear();
    m_ImportRequests.clear();
    m_MeshRequests.clear();
    m_GridRequests.clear();
    m_GridTargets.clear();
    m_AssetErrors.clear();
    m_ScanRequest = 0;
    m_TerrainStreamers.clear();
    m_Scene = std::move(loaded);
    m_GridModels.clear();
    m_MeshModels.clear();
    m_CurrentScenePath = scenePath;
    m_SelectedObject = nullptr;
    m_GridEditorComponent = nullptr;
    m_GridEditorBuffer.clear();
    m_SceneLoaded = true;
    m_Dirty = false;
    m_FrameWhenLoaded = true;
    ReloadSceneAssets();
    std::string scanError;
    if (!RefreshMeshAssets(&scanError))
        m_AssetErrors.push_back(scanError);
    m_Status = "Loading assets for " + scenePath.filename().string() +
               (importsCancelled ? "; pending imports were canceled." : ".");
    return true;
}

bool LevelEditorLayer::SaveScene()
{
    if (!m_SceneLoaded || m_CurrentScenePath.empty())
    {
        m_Status = "No scene is loaded.";
        return false;
    }
    if (!m_ImportRequests.empty())
    {
        m_Status = "Wait for pending mesh imports before saving.";
        return false;
    }

    std::string error;
    if (!m_Scene.SaveToFile(m_CurrentScenePath.string(), &error))
    {
        m_Status = "Save failed: " + error;
        return false;
    }

    m_Dirty = false;
    m_Status = "Saved " + m_CurrentScenePath.filename().string();
    return true;
}

bool LevelEditorLayer::ReloadSceneAssets()
{
    if (!m_AssetLoader)
    {
        m_Status = "Asset loader is not available.";
        return false;
    }

    m_TerrainStreamers.clear();
    for (const auto& object : m_Scene.GetObjects())
    {
        auto* render = object->GetComponent<RenderComponent>();
        const auto* grid = object->GetComponent<GridGroundComponent>();
        const auto* terrain = object->GetComponent<TerrainComponent>();
        if (terrain)
        {
            if (!render)
                render = &object->AddComponent<RenderComponent>();
            render->ShaderPtr = m_WorldShader.get();
            render->UseDMeshEmissive = false;
            render->DMeshPtr = nullptr;
            m_GridModels.erase(object.get());
            m_GridRequests.erase(object.get());
            try
            {
                m_TerrainStreamers.emplace(object.get(), std::make_unique<TerrainChunkStreamer>(
                    *terrain, object->GetComponent<TransformComponent>()->GetTransform(),
                    std::vector<AABB>{}, false));
            }
            catch (const std::invalid_argument& error)
            {
                m_Status = error.what();
                m_AssetErrors.push_back(m_Status);
                std::cerr << "[LevelEditor] " << m_Status << '\n';
                return false;
            }
            catch (const std::system_error& error)
            {
                m_Status = std::string("Could not start terrain worker: ") + error.what();
                m_AssetErrors.push_back(m_Status);
                std::cerr << "[LevelEditor] " << m_Status << '\n';
                return false;
            }
            continue;
        }
        if (grid)
        {
            if (!render)
                render = &object->AddComponent<RenderComponent>();
            render->ShaderPtr = m_WorldShader.get();
            render->UseDMeshEmissive = false;
            EditorAssetLoader::Request request;
            request.kind = EditorAssetLoader::Kind::Grid;
            request.id = ++m_NextAssetRequest;
            request.generation = m_SceneGeneration;
            request.grid.cells = grid->cells;
            request.grid.tileSize = grid->tileSize;
            request.grid.wallHeight = grid->wallHeight;
            request.grid.seed = grid->seed;
            request.grid.floorColor = grid->floorColor;
            request.grid.ceilingColor = grid->ceilingColor;
            request.grid.wallColor = grid->wallColor;
            m_GridRequests[object.get()] = request.id;
            m_GridTargets[request.id] = object.get();
            m_PendingRequests.insert(request.id);
            m_AssetLoader->Submit(std::move(request));
            continue;
        }
        if (!render)
            continue;

        render->ShaderPtr = m_WorldShader.get();
        if (render->AssetPath.empty())
        {
            render->DMeshPtr = nullptr;
            continue;
        }
        const std::string key = std::filesystem::path(render->AssetPath).generic_string();
        const auto cached = m_MeshModels.find(key);
        if (cached != m_MeshModels.end())
        {
            render->DMeshPtr = cached->second.get();
            continue;
        }
        render->DMeshPtr = nullptr;
        if (m_MeshRequests.find(key) != m_MeshRequests.end())
            continue;

        EditorAssetLoader::Request request;
        request.kind = EditorAssetLoader::Kind::Mesh;
        request.id = ++m_NextAssetRequest;
        request.generation = m_SceneGeneration;
        request.assetDirectory = m_AssetDirectory;
        request.path = render->AssetPath;
        m_MeshRequests[key] = request.id;
        m_PendingRequests.insert(request.id);
        m_AssetLoader->Submit(std::move(request));
    }
    m_Status = "Loading scene assets...";
    return true;
}

void LevelEditorLayer::ProcessAssetResult()
{
    if (!m_AssetLoader)
        return;
    EditorAssetLoader::Result result;
    if (!m_AssetLoader->TryPop(result))
        return;

    if (result.generation != m_SceneGeneration)
    {
        if (result.copied)
        {
            m_Status = result.error.empty()
                ? "Import finished after the scene changed; asset retained at " + result.sourcePath
                : "Import failed after the scene changed: " + result.error +
                  " Asset retained at " + result.sourcePath;
            m_AssetErrors.push_back(m_Status);
            std::string error;
            if (!RefreshMeshAssets(&error))
                m_AssetErrors.push_back(error);
        }
        return;
    }

    m_PendingRequests.erase(result.id);
    if (result.kind == EditorAssetLoader::Kind::Import)
        m_ImportRequests.erase(result.id);

    SceneObject* gridObject = nullptr;
    if (result.kind == EditorAssetLoader::Kind::Grid ||
        result.kind == EditorAssetLoader::Kind::Terrain)
    {
        const auto target = m_GridTargets.find(result.id);
        if (target == m_GridTargets.end())
            return;
        gridObject = target->second;
        m_GridTargets.erase(target);
        const auto latest = m_GridRequests.find(gridObject);
        if (latest == m_GridRequests.end() || latest->second != result.id)
            return;
        m_GridRequests.erase(latest);
        if ((result.kind == EditorAssetLoader::Kind::Grid && !gridObject->GetComponent<GridGroundComponent>()) ||
            (result.kind == EditorAssetLoader::Kind::Terrain && !gridObject->GetComponent<TerrainComponent>()))
            return;
    }
    if (result.kind == EditorAssetLoader::Kind::Mesh)
    {
        const auto pending = m_MeshRequests.find(result.assetPath);
        if (pending == m_MeshRequests.end() || pending->second != result.id)
            return;
        m_MeshRequests.erase(pending);
    }
    if (result.kind == EditorAssetLoader::Kind::Scan && result.id != m_ScanRequest)
        return;
    if (result.kind == EditorAssetLoader::Kind::Scan)
        m_ScanRequest = 0;

    auto report = [this](const std::string& message) {
        m_Status = message;
        m_AssetErrors.push_back(message);
        std::cerr << "[LevelEditor] " << message << "\n";
    };
    if (!result.error.empty())
    {
        const std::string subject = gridObject ? gridObject->Name : result.assetPath;
        report("Asset operation failed" + (subject.empty() ? "" : " (" + subject + ")") +
               ": " + result.error +
               (result.copied ? " Asset retained at " + result.sourcePath : ""));
        if (result.copied)
        {
            std::string error;
            if (!RefreshMeshAssets(&error))
                report("Asset refresh failed: " + error);
        }
        return;
    }
    if (result.kind == EditorAssetLoader::Kind::Scan)
    {
        m_MeshAssets = std::move(result.paths);
        m_SelectedMeshAssetIndex = std::min(m_SelectedMeshAssetIndex,
                                            m_MeshAssets.empty() ? size_t(0) : m_MeshAssets.size() - 1);
        return;
    }

    DMeshModel* model = nullptr;
    if (result.kind != EditorAssetLoader::Kind::Grid && result.kind != EditorAssetLoader::Kind::Terrain)
    {
        const auto cached = m_MeshModels.find(result.assetPath);
        if (cached != m_MeshModels.end())
            model = cached->second.get();
    }
    if (!model)
    {
        auto uploaded = DMeshIO::UploadPreparedModel(
            result.asset, std::move(result.colliderPieces), result.sourcePath);
        if (!uploaded || !uploaded->IsValid())
        {
            report("Could not upload mesh " + result.assetPath +
                   (result.copied ? "; imported asset retained at " + result.sourcePath : ""));
            if (result.copied)
            {
                std::string error;
                if (!RefreshMeshAssets(&error))
                    report("Asset refresh failed: " + error);
            }
            return;
        }
        model = uploaded.get();
        if (gridObject)
            m_GridModels[gridObject] = std::move(uploaded);
        else
            m_MeshModels.emplace(result.assetPath, std::move(uploaded));
    }

    if (gridObject)
    {
        auto* render = gridObject->GetComponent<RenderComponent>();
        if (render)
            render->DMeshPtr = model;
    }
    else if (result.kind == EditorAssetLoader::Kind::Import)
    {
        if (model->GetColliderPieces().empty())
        {
            report("The loaded mesh has no valid collider; reload the scene before importing it again.");
            return;
        }
        const std::filesystem::path assetPath(result.assetPath);
        const std::string baseName = assetPath.stem().string().empty() ? "Mesh" : assetPath.stem().string();
        std::string objectName = baseName;
        for (size_t suffix = 2; m_Scene.FindObject(objectName); ++suffix)
            objectName = baseName + " (" + std::to_string(suffix) + ")";
        SceneObject& object = m_Scene.CreateObject(objectName);
        auto& render = object.AddComponent<RenderComponent>();
        render.AssetPath = result.assetPath;
        render.ShaderPtr = m_WorldShader.get();
        render.DMeshPtr = model;
        auto& collider = object.AddComponent<ColliderComponent>();
        collider.shape = ColliderShape::MeshFootprint;
        collider.blocksPlayer = true;
        collider.blocksLineOfSight = true;
        collider.bounds.min = model->GetBoundsMin();
        collider.bounds.max = model->GetBoundsMax();
        m_SelectedObject = &object;
        m_Dirty = true;
        FrameScene();
        m_Status = "Added " + assetPath.filename().string() + " to the scene.";
        if (result.copied)
        {
            std::string error;
            if (!RefreshMeshAssets(&error))
                report("Imported mesh, but asset refresh failed: " + error);
        }
    }
    else
    {
        for (const auto& object : m_Scene.GetObjects())
        {
            auto* render = object->GetComponent<RenderComponent>();
            if (render && !object->GetComponent<GridGroundComponent>() &&
                !object->GetComponent<TerrainComponent>() &&
                std::filesystem::path(render->AssetPath).generic_string() == result.assetPath)
                render->DMeshPtr = model;
        }
    }
    if (result.kind != EditorAssetLoader::Kind::Import && model->GetColliderPieces().empty())
    {
        for (const auto& object : m_Scene.GetObjects())
        {
            const auto* render = object->GetComponent<RenderComponent>();
            const auto* collider = object->GetComponent<ColliderComponent>();
            if (render && render->DMeshPtr == model && collider &&
                collider->shape == ColliderShape::MeshFootprint)
                report("Mesh-footprint collider on '" + object->Name +
                       "' requires a non-degenerate XZ footprint.");
        }
    }
}

bool LevelEditorLayer::AddSelectedComponent(const std::string& type)
{
    if (!m_SelectedObject)
        return false;

    if (type == "TerrainCollider" && !m_SelectedObject->GetComponent<TerrainComponent>())
    {
        m_Status = "Add a Terrain component before adding a TerrainCollider.";
        return false;
    }

    if (type == "GridGround" || type == "Terrain")
    {
        const auto* render = m_SelectedObject->GetComponent<RenderComponent>();
        if ((render && !render->AssetPath.empty()) ||
            m_SelectedObject->GetComponent<GridGroundComponent>() ||
            m_SelectedObject->GetComponent<TerrainComponent>())
        {
            m_Status = "Remove the existing mesh before adding generated geometry.";
            return false;
        }
    }

    std::string error;
    std::unique_ptr<Component> component = SceneSerializer::CreateComponent(type, &error);
    if (!component)
    {
        m_Status = "Add component failed: " + error;
        return false;
    }

    const char* serializationType = component->SerializationType();
    if (!serializationType)
    {
        m_Status = "Component '" + type + "' cannot be serialized.";
        return false;
    }
    if (dynamic_cast<ColliderComponent*>(component.get()) &&
        m_SelectedObject->GetComponent<ColliderComponent>())
    {
        m_Status = "Object already has a Collider component.";
        return false;
    }
    for (const auto& existing : m_SelectedObject->GetComponents())
    {
        const char* existingType = existing->SerializationType();
        if (existingType && type == existingType)
        {
            m_Status = "Object already has a " + type + " component.";
            return false;
        }
    }

    if (auto* grid = dynamic_cast<GridGroundComponent*>(component.get()))
        grid->cells = { "." };

    m_SelectedObject->AddComponentInstance(std::move(component));
    m_Dirty = true;
    m_Status = "Added " + type + " component.";
    if (type == "GridGround" || type == "Terrain")
    {
        m_GridEditorComponent = nullptr;
        m_GridEditorBuffer.clear();
        ReloadSceneAssets();
    }
    return true;
}

void LevelEditorLayer::ImportMeshFile()
{
    const std::filesystem::path source = SelectDMeshFile();
    if (source.empty())
    {
#ifndef _WIN32
        m_Status = "Mesh file selection is only available on Windows.";
#endif
        return;
    }
    if (source.extension() != ".dmesh")
    {
        m_Status = "Select a .dmesh file.";
        return;
    }
    QueueImport(source);
}

bool LevelEditorLayer::AddMeshToScene(const std::filesystem::path& assetPath)
{
    if (!m_SceneLoaded || assetPath.empty())
    {
        m_Status = "Select a .dmesh asset and load a scene before adding it.";
        return false;
    }

    if (assetPath.is_absolute() || assetPath.has_root_name() ||
        assetPath.extension() != ".dmesh")
    {
        m_Status = "The selected .dmesh asset is no longer available.";
        return false;
    }
    QueueImport(m_AssetDirectory / assetPath);
    return true;
}

void LevelEditorLayer::QueueImport(const std::filesystem::path& source)
{
    if (!m_AssetLoader || !m_SceneLoaded)
    {
        m_Status = "Load a scene before importing a mesh.";
        return;
    }
    EditorAssetLoader::Request request;
    request.kind = EditorAssetLoader::Kind::Import;
    request.id = ++m_NextAssetRequest;
    request.generation = m_SceneGeneration;
    request.assetDirectory = m_AssetDirectory;
    request.path = source;
    m_PendingRequests.insert(request.id);
    m_ImportRequests.insert(request.id);
    m_AssetLoader->Submit(std::move(request));
    m_Status = "Importing " + source.filename().string() + "...";
}

void LevelEditorLayer::RemoveSelectedObject()
{
    if (!m_SelectedObject)
        return;

    const std::string removedName = m_SelectedObject->Name;
    SceneObject* removed = m_SelectedObject;
    if (!m_Scene.DestroyObject(m_SelectedObject))
    {
        m_Status = "Could not remove the selected object.";
        return;
    }
    m_GridRequests.erase(removed);
    m_GridModels.erase(removed);
    m_TerrainStreamers.erase(removed);
    m_SelectedObject = nullptr;
    m_GridEditorComponent = nullptr;
    m_GridEditorBuffer.clear();
    m_Dirty = true;
    FrameScene();
    m_Status = "Removed " + removedName + " from the scene.";
}

void LevelEditorLayer::FrameScene()
{
    const float infinity = std::numeric_limits<float>::infinity();
    glm::vec3 boundsMin(infinity);
    glm::vec3 boundsMax(-infinity);
    bool hasBounds = false;
    auto includePoint = [&](const glm::vec3& point) {
        boundsMin = glm::min(boundsMin, point);
        boundsMax = glm::max(boundsMax, point);
        hasBounds = true;
    };

    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* transform = object->GetComponent<TransformComponent>();
        if (!transform)
            continue;

        const auto* terrain = object->GetComponent<TerrainComponent>();
        if (terrain &&
            glm::all(glm::greaterThan(glm::abs(transform->Scale), glm::vec3(0.00001f))))
        {
            const glm::mat4 model = transform->GetTransform();
            glm::vec3 focus(0);
            const auto* player = m_Scene.FindObject("player");
            if (player && player->GetComponent<TransformComponent>())
                focus = glm::vec3(glm::inverse(model) *
                    glm::vec4(player->GetComponent<TransformComponent>()->Position, 1));
            const float half = terrain->size * 0.5f;
            const float extent = terrain->chunks > 1 ? 25.0f : half;
            for (float dx : {-extent, extent})
                for (float dz : {-extent, extent})
                {
                    const float x = glm::clamp(focus.x + dx, -half, half);
                    const float z = glm::clamp(focus.z + dz, -half, half);
                    float height;
                    glm::vec3 normal;
                    if (terrain->Sample(x, z, height, normal))
                        includePoint(glm::vec3(model * glm::vec4(x, height, z, 1)));
                }
            continue;
        }

        const auto* render = object->GetComponent<RenderComponent>();
        if (!render || !render->DMeshPtr)
        {
            includePoint(transform->Position);
            continue;
        }

        const glm::vec3 localMin = render->DMeshPtr->GetBoundsMin();
        const glm::vec3 localMax = render->DMeshPtr->GetBoundsMax();
        const glm::mat4 model = transform->GetTransform();
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 local(
                (corner & 1) ? localMax.x : localMin.x,
                (corner & 2) ? localMax.y : localMin.y,
                (corner & 4) ? localMax.z : localMin.z);
            const glm::vec4 world = model * glm::vec4(local, 1.0f);
            includePoint(glm::vec3(world) / world.w);
        }
    }

    if (!hasBounds)
    {
        m_CameraTarget = glm::vec3(0.0f);
        m_CameraDistance = 20.0f;
        return;
    }

    m_CameraTarget = (boundsMin + boundsMax) * 0.5f;
    const float radius = glm::length(boundsMax - boundsMin) * 0.5f;
    m_CameraDistance = std::clamp(radius * 2.4f, 10.0f, 1000.0f);
}

bool LevelEditorLayer::ProjectToScreen(const glm::vec3& worldPosition,
                                      glm::vec2& screenPosition) const
{
    if (m_ViewportWidth <= 0 || m_ViewportHeight <= 0)
        return false;

    const glm::vec4 clip = m_ViewProjection * glm::vec4(worldPosition, 1.0f);
    if (clip.w <= 0.0001f)
        return false;

    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    screenPosition.x = (ndc.x + 1.0f) * 0.5f * static_cast<float>(m_ViewportWidth);
    screenPosition.y = (1.0f - ndc.y) * 0.5f * static_cast<float>(m_ViewportHeight);
    return true;
}

bool LevelEditorLayer::ScreenToRay(const glm::vec2& screenPosition,
                                   glm::vec3& rayOrigin, glm::vec3& rayDirection) const
{
    if (m_ViewportWidth <= 0 || m_ViewportHeight <= 0)
        return false;

    const float ndcX = screenPosition.x / static_cast<float>(m_ViewportWidth) * 2.0f - 1.0f;
    const float ndcY = 1.0f - screenPosition.y / static_cast<float>(m_ViewportHeight) * 2.0f;
    const glm::mat4 inverseViewProjection = glm::inverse(m_ViewProjection);
    const glm::vec4 farPoint =
        inverseViewProjection * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
    if (std::abs(farPoint.w) <= 0.0001f)
        return false;

    rayOrigin = m_CameraPosition;
    rayDirection = glm::normalize(glm::vec3(farPoint) / farPoint.w - rayOrigin);
    return true;
}

bool LevelEditorLayer::IntersectPlane(const glm::vec2& screenPosition,
                                      const glm::vec3& planePoint,
                                      const glm::vec3& planeNormal,
                                      glm::vec3& hitPoint) const
{
    glm::vec3 rayOrigin;
    glm::vec3 rayDirection;
    if (!ScreenToRay(screenPosition, rayOrigin, rayDirection))
        return false;

    const float denominator = glm::dot(rayDirection, planeNormal);
    if (std::abs(denominator) < 0.0001f)
        return false;

    const float distance = glm::dot(planePoint - rayOrigin, planeNormal) / denominator;
    if (distance < 0.0f)
        return false;

    hitPoint = rayOrigin + rayDirection * distance;
    return true;
}

bool LevelEditorLayer::TryBeginGizmoDrag(const glm::vec2& mousePosition)
{
    if (!m_SelectedObject)
        return false;

    auto* transform = m_SelectedObject->GetComponent<TransformComponent>();
    if (!transform)
        return false;

    glm::vec2 originScreen;
    if (!ProjectToScreen(transform->Position, originScreen))
        return false;

    GizmoDrag drag;
    drag.startMouse = mousePosition;
    drag.startPosition = transform->Position;
    drag.startRotation = transform->Rotation;
    drag.startScale = transform->Scale;

    if (glm::length(mousePosition - originScreen) <= kGizmoOriginHitRadius)
    {
        drag.center = true;
        if (m_TransformMode == TransformMode::Translate)
        {
            if (!IntersectPlane(mousePosition, transform->Position, m_CameraForward, drag.planeStart))
                return false;
        }
        else if (m_TransformMode == TransformMode::Scale)
        {
            drag.planeStart = glm::vec3(0.0f);
        }
        else
        {
            return false;
        }
        drag.active = true;
        m_GizmoDrag = drag;
        return true;
    }

    float bestDistance = kGizmoHitRadius;
    int hitAxis = -1;
    glm::vec2 hitScreenAxis(0.0f);
    for (int axis = 0; axis < 3; ++axis)
    {
        const glm::vec3 direction = AxisVector(axis);
        if (m_TransformMode == TransformMode::Rotate)
        {
            glm::vec3 firstBasis;
            glm::vec3 secondBasis;
            if (axis == 0)
            {
                firstBasis = { 0.0f, 1.0f, 0.0f };
                secondBasis = { 0.0f, 0.0f, 1.0f };
            }
            else if (axis == 1)
            {
                firstBasis = { 1.0f, 0.0f, 0.0f };
                secondBasis = { 0.0f, 0.0f, 1.0f };
            }
            else
            {
                firstBasis = { 1.0f, 0.0f, 0.0f };
                secondBasis = { 0.0f, 1.0f, 0.0f };
            }

            const float radius = m_GizmoLength * 0.68f;
            glm::vec2 previous;
            bool hasPrevious = false;
            for (int step = 0; step <= 64; ++step)
            {
                const float angle = glm::two_pi<float>() * static_cast<float>(step) / 64.0f;
                const glm::vec3 point = transform->Position +
                    radius * (std::cos(angle) * firstBasis + std::sin(angle) * secondBasis);
                glm::vec2 projected;
                if (!ProjectToScreen(point, projected))
                {
                    hasPrevious = false;
                    continue;
                }

                if (hasPrevious)
                {
                    const float distance = DistanceToSegment(mousePosition, previous, projected);
                    if (distance < bestDistance)
                    {
                        bestDistance = distance;
                        hitAxis = axis;
                    }
                }
                previous = projected;
                hasPrevious = true;
            }
        }
        else
        {
            glm::vec2 endScreen;
            if (!ProjectToScreen(transform->Position + direction * m_GizmoLength, endScreen))
                continue;
            const float projectedLength = glm::length(endScreen - originScreen);
            if (projectedLength <= 0.001f)
                continue;

            float along = 0.0f;
            const float distance = DistanceToSegment(mousePosition, originScreen, endScreen, &along);
            if (along > 0.08f && distance < bestDistance)
            {
                bestDistance = distance;
                hitAxis = axis;
                hitScreenAxis = (endScreen - originScreen) / projectedLength;
            }
        }
    }

    if (hitAxis < 0)
        return false;

    drag.axis = hitAxis;
    drag.axisWorld = AxisVector(hitAxis);
    if (m_TransformMode == TransformMode::Rotate)
    {
        glm::vec3 hitPoint;
        if (!IntersectPlane(mousePosition, transform->Position, drag.axisWorld, hitPoint))
            return false;
        drag.rotationStart = glm::normalize(hitPoint - transform->Position);
        if (glm::length(drag.rotationStart) < 0.5f)
            return false;
    }
    else
    {
        glm::vec2 axisEndScreen;
        if (!ProjectToScreen(transform->Position + drag.axisWorld * m_GizmoLength,
                             axisEndScreen))
            return false;
        const float projectedLength = glm::length(axisEndScreen - originScreen);
        if (projectedLength <= 0.001f)
            return false;
        drag.screenAxis = hitScreenAxis;
        drag.worldUnitsPerPixel = m_GizmoLength / projectedLength;
    }

    drag.active = true;
    m_GizmoDrag = drag;
    return true;
}

bool LevelEditorLayer::UpdateGizmoDrag(const glm::vec2& mousePosition)
{
    if (!m_GizmoDrag.active || !m_SelectedObject)
        return false;

    auto* transform = m_SelectedObject->GetComponent<TransformComponent>();
    if (!transform)
        return false;

    if (m_GizmoDrag.center)
    {
        if (m_TransformMode == TransformMode::Translate)
        {
            glm::vec3 currentPoint;
            if (!IntersectPlane(mousePosition, m_GizmoDrag.startPosition,
                                m_CameraForward, currentPoint))
                return false;
            transform->Position = m_GizmoDrag.startPosition +
                                 (currentPoint - m_GizmoDrag.planeStart);
        }
        else if (m_TransformMode == TransformMode::Scale)
        {
            const float factor = std::exp((m_GizmoDrag.startMouse.y - mousePosition.y) * 0.01f);
            transform->Scale = glm::clamp(m_GizmoDrag.startScale * factor,
                                           glm::vec3(0.001f), glm::vec3(1000.0f));
        }
    }
    else if (m_TransformMode == TransformMode::Translate)
    {
        const float pixels = glm::dot(mousePosition - m_GizmoDrag.startMouse,
                                      m_GizmoDrag.screenAxis);
        transform->Position = m_GizmoDrag.startPosition +
                              m_GizmoDrag.axisWorld * pixels * m_GizmoDrag.worldUnitsPerPixel;
    }
    else if (m_TransformMode == TransformMode::Scale)
    {
        const float pixels = glm::dot(mousePosition - m_GizmoDrag.startMouse,
                                      m_GizmoDrag.screenAxis);
        transform->Scale[m_GizmoDrag.axis] = std::clamp(
            m_GizmoDrag.startScale[m_GizmoDrag.axis] +
                pixels * m_GizmoDrag.worldUnitsPerPixel,
            0.001f, 1000.0f);
    }
    else
    {
        glm::vec3 currentPoint;
        if (!IntersectPlane(mousePosition, m_GizmoDrag.startPosition,
                            m_GizmoDrag.axisWorld, currentPoint))
            return false;
        const glm::vec3 currentVector = glm::normalize(currentPoint - m_GizmoDrag.startPosition);
        const float sine = glm::dot(m_GizmoDrag.axisWorld,
                                    glm::cross(m_GizmoDrag.rotationStart, currentVector));
        const float cosine = glm::dot(m_GizmoDrag.rotationStart, currentVector);
        transform->Rotation = m_GizmoDrag.startRotation;
        transform->Rotation[m_GizmoDrag.axis] += std::atan2(sine, cosine);
    }

    m_Dirty = true;
    return true;
}

SceneObject* LevelEditorLayer::PickSceneObject(const glm::vec2& mousePosition) const
{
    for (const auto& object : m_Scene.GetObjects())
    {
        if (object->Name != "player" || !object->Visible)
            continue;
        const auto* transform = object->GetComponent<TransformComponent>();
        glm::vec2 playerScreen;
        if (transform && ProjectToScreen(transform->Position, playerScreen) &&
            glm::length(mousePosition - playerScreen) <= 12.0f)
            return object.get();
    }

    glm::vec3 rayOrigin;
    glm::vec3 rayDirection;
    if (!ScreenToRay(mousePosition, rayOrigin, rayDirection))
        return nullptr;

    SceneObject* closestObject = nullptr;
    float closestDistance = std::numeric_limits<float>::infinity();
    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* transform = object->GetComponent<TransformComponent>();
        if (!transform)
            continue;

        const auto* render = object->GetComponent<RenderComponent>();
        std::vector<const DMeshModel*> models;
        if (render && render->DMeshPtr)
            models.push_back(render->DMeshPtr);
        const auto streamer = m_TerrainStreamers.find(object.get());
        if (streamer != m_TerrainStreamers.end())
            for (const auto& entry : streamer->second->Chunks())
                if (entry.second.model)
                    models.push_back(entry.second.model.get());
        if (object->Visible && render && render->RenderInScene &&
            glm::all(glm::greaterThan(glm::abs(transform->Scale), glm::vec3(0.00001f))))
        {
            const glm::mat4 inverseModel = glm::inverse(transform->GetTransform());
            const glm::vec3 localOrigin =
                glm::vec3(inverseModel * glm::vec4(rayOrigin, 1.0f));
            const glm::vec3 localDirection =
                glm::vec3(inverseModel * glm::vec4(rayDirection, 0.0f));
            for (const DMeshModel* model : models)
            {
                const glm::vec3 boundsMin = model->GetBoundsMin();
                const glm::vec3 boundsMax = model->GetBoundsMax();
                float nearDistance = 0.0f;
                float farDistance = std::numeric_limits<float>::infinity();
                bool intersects = true;
                for (int axis = 0; axis < 3; ++axis)
                {
                    if (std::abs(localDirection[axis]) < 0.000001f)
                    {
                        if (localOrigin[axis] < boundsMin[axis] ||
                            localOrigin[axis] > boundsMax[axis])
                            intersects = false;
                        continue;
                    }

                    float first = (boundsMin[axis] - localOrigin[axis]) / localDirection[axis];
                    float second = (boundsMax[axis] - localOrigin[axis]) / localDirection[axis];
                    if (first > second)
                        std::swap(first, second);
                    nearDistance = std::max(nearDistance, first);
                    farDistance = std::min(farDistance, second);
                    if (nearDistance > farDistance)
                        intersects = false;
                }

                if (intersects && farDistance >= 0.0f)
                {
                    const float distance = nearDistance >= 0.0f ? nearDistance : farDistance;
                    if (distance < closestDistance)
                    {
                        closestDistance = distance;
                        closestObject = object.get();
                    }
                }
            }
        }

        glm::vec2 objectScreen;
        if (ProjectToScreen(transform->Position, objectScreen) &&
            glm::length(mousePosition - objectScreen) <= 10.0f)
        {
            const float distance = glm::length(transform->Position - rayOrigin);
            if (distance < closestDistance)
            {
                closestDistance = distance;
                closestObject = object.get();
            }
        }
    }
    return closestObject;
}

void LevelEditorLayer::HandleViewportMouse()
{
    GLFWwindow* window = m_App->GetWindow().GetNativeWindow();
    if (!window)
        return;

    const bool leftDown = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    if (!leftDown)
    {
        m_GizmoDrag.active = false;
        m_LeftMouseWasDown = false;
        return;
    }

    const bool mouseCaptured = ImGui::GetIO().WantCaptureMouse;
    double mouseX = 0.0;
    double mouseY = 0.0;
    glfwGetCursorPos(window, &mouseX, &mouseY);
    const glm::vec2 mousePosition(static_cast<float>(mouseX), static_cast<float>(mouseY));

    if (!m_LeftMouseWasDown && !mouseCaptured && m_SceneLoaded)
    {
        if (!TryBeginGizmoDrag(mousePosition))
            m_SelectedObject = PickSceneObject(mousePosition);
    }
    if (m_GizmoDrag.active && !mouseCaptured)
        UpdateGizmoDrag(mousePosition);

    m_LeftMouseWasDown = true;
}

void LevelEditorLayer::DrawTransformGizmo()
{
    if (!m_SceneLoaded)
        return;

    const SceneObject* player = m_Scene.FindObject("player");
    const auto* playerTransform = player ? player->GetComponent<TransformComponent>() : nullptr;
    if (player && player->Visible && playerTransform)
    {
        glm::vec2 playerScreen;
        if (ProjectToScreen(playerTransform->Position, playerScreen))
        {
            ImDrawList* markerDrawList = ImGui::GetBackgroundDrawList();
            const ImVec2 center(playerScreen.x, playerScreen.y);
            const ImU32 markerColor = IM_COL32(80, 220, 255, 255);
            markerDrawList->AddCircle(center, 9.0f, markerColor, 0, 2.0f);
            markerDrawList->AddLine(ImVec2(center.x - 5.0f, center.y),
                                    ImVec2(center.x + 5.0f, center.y), markerColor, 2.0f);
            markerDrawList->AddLine(ImVec2(center.x, center.y - 5.0f),
                                    ImVec2(center.x, center.y + 5.0f), markerColor, 2.0f);
            markerDrawList->AddText(ImVec2(center.x + 12.0f, center.y - 8.0f),
                                    markerColor, "PLAYER");
        }
    }

    if (!m_SelectedObject)
        return;

    const auto* transform = m_SelectedObject->GetComponent<TransformComponent>();
    if (!transform)
        return;

    glm::vec2 origin;
    if (!ProjectToScreen(transform->Position, origin))
        return;

    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const ImU32 axisColors[] = {
        IM_COL32(235, 75, 75, 255),
        IM_COL32(85, 220, 100, 255),
        IM_COL32(85, 145, 255, 255)
    };
    const ImU32 activeColor = IM_COL32(255, 220, 70, 255);

    if (m_TransformMode == TransformMode::Rotate)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            glm::vec3 firstBasis;
            glm::vec3 secondBasis;
            if (axis == 0)
            {
                firstBasis = { 0.0f, 1.0f, 0.0f };
                secondBasis = { 0.0f, 0.0f, 1.0f };
            }
            else if (axis == 1)
            {
                firstBasis = { 1.0f, 0.0f, 0.0f };
                secondBasis = { 0.0f, 0.0f, 1.0f };
            }
            else
            {
                firstBasis = { 1.0f, 0.0f, 0.0f };
                secondBasis = { 0.0f, 1.0f, 0.0f };
            }

            const float radius = m_GizmoLength * 0.68f;
            glm::vec2 previous;
            bool hasPrevious = false;
            for (int step = 0; step <= 64; ++step)
            {
                const float angle = glm::two_pi<float>() * static_cast<float>(step) / 64.0f;
                const glm::vec3 point = transform->Position +
                    radius * (std::cos(angle) * firstBasis + std::sin(angle) * secondBasis);
                glm::vec2 projected;
                if (!ProjectToScreen(point, projected))
                {
                    hasPrevious = false;
                    continue;
                }
                if (hasPrevious)
                {
                    const ImU32 color =
                        m_GizmoDrag.active && m_GizmoDrag.axis == axis
                            ? activeColor : axisColors[axis];
                    drawList->AddLine(ImVec2(previous.x, previous.y),
                                      ImVec2(projected.x, projected.y), color, 2.5f);
                }
                previous = projected;
                hasPrevious = true;
            }
        }
    }
    else
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            glm::vec2 endpoint;
            if (!ProjectToScreen(transform->Position + AxisVector(axis) * m_GizmoLength, endpoint))
                continue;

            const ImU32 color =
                m_GizmoDrag.active && m_GizmoDrag.axis == axis
                    ? activeColor : axisColors[axis];
            drawList->AddLine(ImVec2(origin.x, origin.y),
                              ImVec2(endpoint.x, endpoint.y), color, 3.0f);
            if (m_TransformMode == TransformMode::Scale)
            {
                drawList->AddRectFilled(ImVec2(endpoint.x - 5.0f, endpoint.y - 5.0f),
                                        ImVec2(endpoint.x + 5.0f, endpoint.y + 5.0f),
                                        color);
            }
            else
            {
                const glm::vec2 direction = glm::normalize(endpoint - origin);
                const glm::vec2 perpendicular(-direction.y, direction.x);
                const glm::vec2 base = endpoint - direction * 11.0f;
                drawList->AddTriangleFilled(
                    ImVec2(endpoint.x, endpoint.y),
                    ImVec2(base.x + perpendicular.x * 5.0f,
                           base.y + perpendicular.y * 5.0f),
                    ImVec2(base.x - perpendicular.x * 5.0f,
                           base.y - perpendicular.y * 5.0f),
                    color);
            }
        }
    }

    const ImU32 centerColor = m_GizmoDrag.active && m_GizmoDrag.center
                                  ? activeColor : IM_COL32(245, 245, 245, 255);
    drawList->AddCircleFilled(ImVec2(origin.x, origin.y), 6.0f, centerColor);
    drawList->AddCircle(ImVec2(origin.x, origin.y), 8.0f,
                        IM_COL32(25, 25, 25, 255), 0, 1.5f);
}

void LevelEditorLayer::OnUpdate(float dt)
{
    ProcessAssetResult();
    if (m_FrameWhenLoaded && m_PendingRequests.empty())
    {
        FrameScene();
        m_FrameWhenLoaded = false;
    }
    RenderScene();

    GLFWwindow* window = m_App->GetWindow().GetNativeWindow();
    if (!window)
        return;

    HandleViewportMouse();
    if (ImGui::GetIO().WantCaptureMouse)
        return;

    const bool orbiting = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    if (!ImGui::GetIO().WantCaptureKeyboard && !orbiting)
    {
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
            m_TransformMode = TransformMode::Translate;
        else if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
            m_TransformMode = TransformMode::Rotate;
        else if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS)
            m_TransformMode = TransformMode::Scale;
    }

    if (orbiting)
    {
        m_FrameWhenLoaded = false;
        m_CameraYaw -= Input::GetMouseDX() * 0.005f;
        m_CameraPitch = std::clamp(m_CameraPitch + Input::GetMouseDY() * 0.005f, -1.45f, 1.45f);
        if (!ImGui::GetIO().WantCaptureKeyboard)
        {
            const glm::vec3 forward(-std::sin(m_CameraYaw), 0, -std::cos(m_CameraYaw));
            const glm::vec3 right(std::cos(m_CameraYaw), 0, -std::sin(m_CameraYaw));
            glm::vec3 movement(0);
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) movement += forward;
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) movement -= forward;
            if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) movement += right;
            if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) movement -= right;
            if (glm::length(movement) > 0)
            {
                const float speed = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ? 500.0f : 100.0f;
                m_CameraTarget += glm::normalize(movement) * speed * std::max(0.0f, dt);
            }
        }
    }

    if (std::abs(Input::GetScrollY()) > 0.001f)
    {
        m_FrameWhenLoaded = false;
        m_CameraDistance = std::clamp(m_CameraDistance * std::pow(0.88f, Input::GetScrollY()), 5.0f, 1000.0f);
    }
}

void LevelEditorLayer::RenderScene()
{
    const int width = m_App->GetWindow().GetWidth();
    const int height = m_App->GetWindow().GetHeight();
    if (width <= 0 || height <= 0)
        return;

    glViewport(0, 0, width, height);
    glClearColor(0.075f, 0.085f, 0.105f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!m_SceneLoaded || !m_WorldShader)
        return;

    const glm::vec3 target = m_CameraTarget;
    const glm::vec3 direction(
        std::cos(m_CameraPitch) * std::sin(m_CameraYaw),
        std::sin(m_CameraPitch),
        std::cos(m_CameraPitch) * std::cos(m_CameraYaw));
    const glm::vec3 cameraPosition = target + direction * m_CameraDistance;
    const glm::mat4 view = glm::lookAt(cameraPosition, target, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection = glm::perspective(
        glm::radians(48.0f), static_cast<float>(width) / static_cast<float>(height), 0.1f, 2000.0f);

    m_CameraPosition = cameraPosition;
    m_CameraForward = glm::normalize(target - cameraPosition);
    m_ViewProjection = projection * view;
    m_ViewportWidth = width;
    m_ViewportHeight = height;
    const float worldUnitsPerPixel =
        2.0f * m_CameraDistance * std::tan(glm::radians(48.0f) * 0.5f) /
        static_cast<float>(height);
    m_GizmoLength = std::clamp(worldUnitsPerPixel * 105.0f, 0.1f, 100.0f);

    m_WorldShader->use();
    m_WorldShader->SetVector3("uViewPos", cameraPosition);
    m_WorldShader->SetFloat("uAmbient", 0.9f);
    m_WorldShader->SetInt("uInspectorMode", 1);
    m_WorldShader->SetInt("uNumLights", 0);
    m_WorldShader->SetInt("uFlashlightOn", 0);
    m_WorldShader->SetFloat("uFogDensity", 0.0f);
    m_Scene.Render(projection, view);

    for (auto it = m_TerrainStreamers.begin(); it != m_TerrainStreamers.end();)
    {
        SceneObject* object = it->first;
        const auto* transform = object->GetComponent<TransformComponent>();
        const auto* render = object->GetComponent<RenderComponent>();
        const glm::mat4 matrix = transform->GetTransform();
        const glm::vec3 localCamera(glm::inverse(matrix) * glm::vec4(cameraPosition, 1));
        std::string error;
        const float horizontalScale = std::min(glm::length(glm::vec3(matrix[0])),
                                               glm::length(glm::vec3(matrix[2])));
        if (!it->second->Update(localCamera, &error, horizontalScale))
        {
            m_Status = "Terrain streaming failed (" + object->Name + "): " + error;
            m_AssetErrors.push_back(m_Status);
            std::cerr << "[LevelEditor] " << m_Status << '\n';
            it = m_TerrainStreamers.erase(it);
            continue;
        }
        if (object->Visible && render && render->RenderInScene)
        {
            m_WorldShader->use();
            m_WorldShader->SetMatrix("uModel", matrix);
            m_WorldShader->SetMatrix("uView", view);
            m_WorldShader->SetMatrix("uProjection", projection);
            m_WorldShader->SetVector3("uDiffuse", render->Diffuse);
            m_WorldShader->SetFloat("uDamageFlash", render->DamageFlash);
            for (const auto& entry : it->second->Chunks())
                if (entry.second.model)
                {
                    entry.second.model->Draw(*m_WorldShader, false);
                    it->second->DrawVegetation(*m_WorldShader, entry.second);
                }
        }
        ++it;
    }

    if (m_ShowColliders)
        RenderColliders();

    if (!m_SelectedObject)
        return;

    auto* render = m_SelectedObject->GetComponent<RenderComponent>();
    auto* transform = m_SelectedObject->GetComponent<TransformComponent>();
    if (!render || !transform || !render->RenderInScene)
        return;
    const auto selectedStreamer = m_TerrainStreamers.find(m_SelectedObject);
    if (!render->DMeshPtr && selectedStreamer == m_TerrainStreamers.end())
        return;

    m_WorldShader->use();
    m_WorldShader->SetMatrix("uModel", transform->GetTransform());
    m_WorldShader->SetMatrix("uView", view);
    m_WorldShader->SetMatrix("uProjection", projection);
    m_WorldShader->SetVector3("uViewPos", cameraPosition);
    m_WorldShader->SetVector3("uDiffuse", { 1.0f, 0.42f, 0.12f });
    m_WorldShader->SetFloat("uDamageFlash", 0.0f);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glLineWidth(2.0f);
    if (render->DMeshPtr)
        render->DMeshPtr->Draw(*m_WorldShader, render->UseDMeshEmissive);
    if (selectedStreamer != m_TerrainStreamers.end())
        for (const auto& entry : selectedStreamer->second->Chunks())
            if (entry.second.model)
            {
                entry.second.model->Draw(*m_WorldShader, false);
                selectedStreamer->second->DrawVegetation(*m_WorldShader, entry.second);
            }
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void LevelEditorLayer::RenderColliders()
{
    std::vector<glm::vec3> allLines;
    std::vector<glm::vec3> selectedLines;
    constexpr int boxEdges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}
    };

    for (const auto& object : m_Scene.GetObjects())
    {
        const auto* collider = object->GetComponent<ColliderComponent>();
        if (!collider)
            continue;

        std::vector<glm::vec3>& lines =
            object.get() == m_SelectedObject ? selectedLines : allLines;
        if (dynamic_cast<const TerrainColliderComponent*>(collider))
        {
            const auto* terrain = object->GetComponent<TerrainComponent>();
            const auto* transform = object->GetComponent<TransformComponent>();
            if (!terrain || !transform)
                continue;
            const glm::mat4 matrix = transform->GetTransform();
            auto drawChunk = [&](int chunkX, int chunkZ) {
                for (int z = chunkZ * terrain->subdivisions; z < (chunkZ + 1) * terrain->subdivisions; ++z)
                    for (int x = chunkX * terrain->subdivisions; x < (chunkX + 1) * terrain->subdivisions; ++x)
                    {
                        std::array<glm::vec3, 4> cell;
                        if (!terrain->GetCellVertices(x, z, cell))
                            continue;
                        for (int index : {0, 1, 1, 2, 2, 3, 3, 0, 0, 2})
                            lines.push_back(glm::vec3(matrix * glm::vec4(cell[static_cast<size_t>(index)], 1)));
                    }
            };
            const auto streamer = m_TerrainStreamers.find(object.get());
            if (streamer != m_TerrainStreamers.end())
            {
                for (const auto& entry : streamer->second->Chunks())
                    if (entry.second.model)
                        drawChunk(entry.first.first, entry.first.second);
            }
            else if (terrain->chunks == 1)
                drawChunk(0, 0);
            continue;
        }
        if (collider->shape == ColliderShape::MeshFootprint)
        {
            const auto* render = object->GetComponent<RenderComponent>();
            const auto* transform = object->GetComponent<TransformComponent>();
            if (render && render->DMeshPtr && transform &&
                !render->DMeshPtr->GetColliderPieces().empty())
            {
                const glm::mat4 matrix = transform->GetTransform();
                for (const DMeshColliderPiece& piece : render->DMeshPtr->GetColliderPieces())
                {
                    std::vector<glm::vec3> bottom;
                    std::vector<glm::vec3> top;
                    bottom.reserve(piece.points.size());
                    top.reserve(piece.points.size());
                    for (const glm::vec2& point : piece.points)
                    {
                        bottom.emplace_back(glm::vec3(
                            matrix * glm::vec4(point.x, piece.minY, point.y, 1.0f)));
                        top.emplace_back(glm::vec3(
                            matrix * glm::vec4(point.x, piece.maxY, point.y, 1.0f)));
                    }

                    for (size_t i = 0; i < bottom.size(); ++i)
                    {
                        const size_t next = (i + 1) % bottom.size();
                        lines.push_back(bottom[i]);
                        lines.push_back(bottom[next]);
                        lines.push_back(top[i]);
                        lines.push_back(top[next]);
                        lines.push_back(bottom[i]);
                        lines.push_back(top[i]);
                    }
                }
                continue;
            }
        }

        const glm::vec3& min = collider->bounds.min;
        const glm::vec3& max = collider->bounds.max;
        const glm::vec3 corners[8] = {
            { min.x, min.y, min.z }, { max.x, min.y, min.z },
            { max.x, max.y, min.z }, { min.x, max.y, min.z },
            { min.x, min.y, max.z }, { max.x, min.y, max.z },
            { max.x, max.y, max.z }, { min.x, max.y, max.z }
        };
        for (const auto& edge : boxEdges)
        {
            lines.push_back(corners[edge[0]]);
            lines.push_back(corners[edge[1]]);
        }
    }

    if (allLines.empty() && selectedLines.empty())
        return;

    const GLboolean depthWasEnabled = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_DEPTH_TEST);
    glLineWidth(2.0f);
    m_ColliderShader->use();
    m_ColliderShader->SetMatrix("uMVP", m_ViewProjection);
    glBindVertexArray(m_ColliderVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_ColliderVBO);

    const auto drawLines = [&](const std::vector<glm::vec3>& lines, const glm::vec4& color) {
        if (lines.empty())
            return;
        m_ColliderShader->SetVector4("uColor", color);
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(lines.size() * sizeof(glm::vec3)),
                     lines.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size()));
    };
    drawLines(allLines, { 0.18f, 0.88f, 0.98f, 1.0f });
    drawLines(selectedLines, { 1.0f, 0.68f, 0.18f, 1.0f });

    glBindVertexArray(0);
    glLineWidth(1.0f);
    if (depthWasEnabled)
        glEnable(GL_DEPTH_TEST);
}

void LevelEditorLayer::RenderHierarchy()
{
    ImGui::SetNextWindowPos({ 8.0f, 30.0f }, ImGuiCond_Once);
    ImGui::SetNextWindowSize({ 285.0f, 600.0f }, ImGuiCond_Once);
    if (!ImGui::Begin("Scene Hierarchy"))
    {
        ImGui::End();
        return;
    }

    if (!m_SceneFiles.empty())
    {
        const std::string currentScene = m_SceneFiles[m_SelectedSceneIndex].filename().string();
        if (ImGui::BeginCombo("Scene", currentScene.c_str()))
        {
            for (size_t i = 0; i < m_SceneFiles.size(); ++i)
            {
                const bool selected = i == m_SelectedSceneIndex;
                if (ImGui::Selectable(m_SceneFiles[i].filename().string().c_str(), selected))
                    m_SelectedSceneIndex = i;
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (ImGui::Button("Load Scene"))
        {
            if (m_Dirty)
            {
                m_Status = "Save the current scene before loading another one.";
            }
            else
            {
                std::string error;
                if (!LoadScene(m_SceneFiles[m_SelectedSceneIndex], &error))
                    m_Status = "Load failed: " + error;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Save") || (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)))
            SaveScene();
        ImGui::TextDisabled("Right-drag: orbit | Wheel: zoom");
    }

    ImGui::Separator();
    if (m_SceneLoaded)
    {
        ImGui::Checkbox("Show Colliders", &m_ShowColliders);
        ImGui::TextUnformatted("Project Meshes");
        if (m_MeshAssets.empty())
        {
            ImGui::TextDisabled("%s", m_ScanRequest ? "Scanning assets..." :
                                                     "No .dmesh files found in assets/");
        }
        else
        {
            const std::string selectedAsset =
                m_MeshAssets[m_SelectedMeshAssetIndex].generic_string();
            if (ImGui::BeginCombo("Asset", selectedAsset.c_str()))
            {
                for (size_t i = 0; i < m_MeshAssets.size(); ++i)
                {
                    const std::string assetName = m_MeshAssets[i].generic_string();
                    const bool selected = i == m_SelectedMeshAssetIndex;
                    if (ImGui::Selectable(assetName.c_str(), selected))
                        m_SelectedMeshAssetIndex = i;
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            if (ImGui::Button("Add Mesh to Scene"))
                AddMeshToScene(m_MeshAssets[m_SelectedMeshAssetIndex]);
        }
        ImGui::SameLine();
        if (ImGui::Button("Import .dmesh..."))
            ImportMeshFile();
        ImGui::SameLine();
        if (ImGui::Button("Refresh Assets"))
        {
            std::string error;
            if (!RefreshMeshAssets(&error))
                m_Status = "Asset refresh failed: " + error;
            else
                m_Status = "Refreshing project mesh assets...";
        }

        ImGui::Separator();
        for (size_t i = 0; i < m_Scene.GetObjects().size(); ++i)
        {
            SceneObject* object = m_Scene.GetObjects()[i].get();
            ImGui::PushID(static_cast<int>(i));
            const bool selected = object == m_SelectedObject;
            if (ImGui::Selectable(object->Name.c_str(), selected))
            {
                m_SelectedObject = object;
                m_GridEditorComponent = nullptr;
                m_GridEditorBuffer.clear();
            }
            ImGui::PopID();
        }

        if (m_SelectedObject)
        {
            if (ImGui::Button("Remove Selected Object"))
                ImGui::OpenPopup("Confirm Object Removal");
        }
    }

    if (ImGui::BeginPopupModal("Confirm Object Removal", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextWrapped("Remove '%s' from this scene? The .dmesh asset file will not be deleted.",
                           m_SelectedObject ? m_SelectedObject->Name.c_str() : "");
        if (ImGui::Button("Remove"))
        {
            RemoveSelectedObject();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::End();
}

void LevelEditorLayer::RenderInspector()
{
    ImGui::SetNextWindowPos(
        { static_cast<float>(m_App->GetWindow().GetWidth()) - 340.0f, 30.0f }, ImGuiCond_Once);
    ImGui::SetNextWindowSize({ 330.0f, 600.0f }, ImGuiCond_Once);
    if (!ImGui::Begin("Object Inspector"))
    {
        ImGui::End();
        return;
    }

    if (m_SelectedObject)
    {
        ImGui::Text("%s", m_SelectedObject->Name.c_str());
        ImGui::Separator();
        auto* transform = m_SelectedObject->GetComponent<TransformComponent>();
        bool reloadAssets = false;
        if (transform)
        {
            if (ImGui::DragFloat3("Position", &transform->Position.x, 0.1f))
                m_Dirty = true;

            glm::vec3 rotationDegrees = glm::degrees(transform->Rotation);
            if (ImGui::DragFloat3("Rotation", &rotationDegrees.x, 0.5f))
            {
                transform->Rotation = glm::radians(rotationDegrees);
                m_Dirty = true;
            }

            if (ImGui::DragFloat3("Scale", &transform->Scale.x, 0.01f, 0.001f, 1000.0f))
            {
                transform->Scale = glm::max(transform->Scale, glm::vec3(0.001f));
                m_Dirty = true;
            }
        }

        if (ImGui::Checkbox("Visible", &m_SelectedObject->Visible))
            m_Dirty = true;

        for (const auto& component : m_SelectedObject->GetComponents())
        {
            if (component.get() == transform)
                continue;

            const char* type = component->SerializationType();
            if (!type)
                continue;

            ImGui::PushID(component.get());
            if (ImGui::TreeNode(type))
            {
                if (auto* render = dynamic_cast<RenderComponent*>(component.get()))
                {
                    if (m_SelectedObject->HasComponent<GridGroundComponent>() ||
                        m_SelectedObject->HasComponent<TerrainComponent>())
                    {
                        ImGui::TextDisabled("Mesh is generated by a scene component.");
                    }
                    else
                    {
                        const std::string preview = render->AssetPath.empty()
                            ? "<No mesh>" : render->AssetPath;
                        if (ImGui::BeginCombo("Mesh", preview.c_str()))
                        {
                            if (ImGui::Selectable("<No mesh>", render->AssetPath.empty()))
                            {
                                render->AssetPath.clear();
                                reloadAssets = true;
                                m_Dirty = true;
                            }
                            for (const auto& asset : m_MeshAssets)
                            {
                                const std::string assetPath = asset.generic_string();
                                if (ImGui::Selectable(assetPath.c_str(), assetPath == render->AssetPath))
                                {
                                    render->AssetPath = assetPath;
                                    reloadAssets = true;
                                    m_Dirty = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                    }
                }

                if (auto* collider = dynamic_cast<ColliderComponent*>(component.get()))
                {
                    if (!dynamic_cast<TerrainColliderComponent*>(collider))
                    {
                        int shape = collider->shape == ColliderShape::MeshFootprint ? 1 : 0;
                        const char* shapeNames[] = { "AABB", "Mesh footprint" };
                        if (ImGui::Combo("Shape", &shape, shapeNames, 2))
                        {
                            collider->shape = shape == 1
                                ? ColliderShape::MeshFootprint : ColliderShape::AABB;
                            m_Dirty = true;
                        }
                        if (ImGui::DragFloat3("Bounds min", &collider->bounds.min.x, 0.1f))
                            m_Dirty = true;
                        if (ImGui::DragFloat3("Bounds max", &collider->bounds.max.x, 0.1f))
                            m_Dirty = true;
                    }
                    if (ImGui::Checkbox("Blocks player", &collider->blocksPlayer))
                        m_Dirty = true;
                    if (ImGui::Checkbox("Blocks line of sight", &collider->blocksLineOfSight))
                        m_Dirty = true;

                }

                if (auto* grid = dynamic_cast<GridGroundComponent*>(component.get()))
                {
                    if (m_GridEditorComponent != grid)
                    {
                        const std::string text = GridCellsToText(grid->cells);
                        m_GridEditorBuffer.assign(text.begin(), text.end());
                        m_GridEditorBuffer.resize(std::max<size_t>(8192, m_GridEditorBuffer.size() + 1), '\0');
                        m_GridEditorBuffer[text.size()] = '\0';
                        m_GridEditorComponent = grid;
                    }
                    if (m_GridEditorBuffer.empty())
                        m_GridEditorBuffer.resize(8192, '\0');
                    if (ImGui::InputTextMultiline("Cells", m_GridEditorBuffer.data(),
                                                  m_GridEditorBuffer.size(),
                                                  ImVec2(-1.0f, 150.0f),
                                                  ImGuiInputTextFlags_CallbackResize,
                                                  ResizeGridTextBuffer, &m_GridEditorBuffer))
                    {
                        grid->cells = GridTextToCells(m_GridEditorBuffer.data());
                        m_Dirty = true;
                    }
                    if (ImGui::IsItemDeactivatedAfterEdit())
                        reloadAssets = true;
                }

                std::vector<ComponentEditorProperty> properties;
                component->GetEditorProperties(properties);
                for (const ComponentEditorProperty& property : properties)
                {
                    if (!property.value)
                        continue;
                    bool changed = false;
                    switch (property.type)
                    {
                    case ComponentEditorPropertyType::Boolean:
                        changed = ImGui::Checkbox(property.name.c_str(),
                                                  static_cast<bool*>(property.value));
                        if (changed && dynamic_cast<TerrainComponent*>(component.get()))
                            reloadAssets = true;
                        break;
                    case ComponentEditorPropertyType::Integer:
                        changed = ImGui::DragInt(property.name.c_str(),
                                                 static_cast<int*>(property.value),
                                                 property.speed,
                                                 property.hasLimits ? static_cast<int>(property.minimum) : 0,
                                                 property.hasLimits ? static_cast<int>(property.maximum) : 0);
                        if (ImGui::IsItemDeactivatedAfterEdit() &&
                            dynamic_cast<TerrainComponent*>(component.get()))
                            reloadAssets = true;
                        break;
                    case ComponentEditorPropertyType::UnsignedInteger:
                        changed = ImGui::InputScalar(property.name.c_str(), ImGuiDataType_U32,
                                                     property.value);
                        if (ImGui::IsItemDeactivatedAfterEdit() &&
                            (dynamic_cast<GridGroundComponent*>(component.get()) ||
                             dynamic_cast<TerrainComponent*>(component.get())))
                            reloadAssets = true;
                        break;
                    case ComponentEditorPropertyType::Float:
                        changed = ImGui::DragFloat(property.name.c_str(),
                                                   static_cast<float*>(property.value),
                                                   property.speed,
                                                   property.hasLimits ? property.minimum : 0.0f,
                                                   property.hasLimits ? property.maximum : 0.0f);
                        if (ImGui::IsItemDeactivatedAfterEdit() &&
                            (dynamic_cast<GridGroundComponent*>(component.get()) ||
                             dynamic_cast<TerrainComponent*>(component.get())))
                            reloadAssets = true;
                        break;
                    case ComponentEditorPropertyType::Vector3:
                        changed = ImGui::DragFloat3(property.name.c_str(),
                                                    &static_cast<glm::vec3*>(property.value)->x,
                                                    property.speed);
                        break;
                    case ComponentEditorPropertyType::Color3:
                        changed = ImGui::ColorEdit3(property.name.c_str(),
                                                    &static_cast<glm::vec3*>(property.value)->x);
                        if (ImGui::IsItemDeactivatedAfterEdit() &&
                            dynamic_cast<GridGroundComponent*>(component.get()))
                            reloadAssets = true;
                        break;
                    }
                    if (changed)
                        m_Dirty = true;
                }

                ImGui::TreePop();
            }
            ImGui::PopID();
        }

        const std::vector<std::string> componentTypes = SceneSerializer::GetRegisteredComponentTypes();
        if (ImGui::BeginCombo("Add Component",
                              m_SelectedComponentType.empty()
                                  ? "Select component" : m_SelectedComponentType.c_str()))
        {
            for (const std::string& type : componentTypes)
            {
                if (type == "Transform")
                    continue;
                if ((type == "Collider" || type == "MineCollider" || type == "TerrainCollider") &&
                    m_SelectedObject->GetComponent<ColliderComponent>())
                    continue;
                bool alreadyPresent = false;
                for (const auto& component : m_SelectedObject->GetComponents())
                {
                    const char* existingType = component->SerializationType();
                    if (existingType && type == existingType)
                    {
                        alreadyPresent = true;
                        break;
                    }
                }
                if (alreadyPresent)
                    continue;

                if (ImGui::Selectable(type.c_str(), type == m_SelectedComponentType))
                    m_SelectedComponentType = type;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Add") && !m_SelectedComponentType.empty())
            AddSelectedComponent(m_SelectedComponentType);

        if (reloadAssets)
            ReloadSceneAssets();

        if (ImGui::Button("Save Scene"))
            SaveScene();
    }
    else
    {
        ImGui::TextUnformatted("Select an object in the hierarchy.");
    }

    ImGui::Separator();
    ImGui::TextWrapped("%s", m_Status.c_str());
    if (!m_PendingRequests.empty())
        ImGui::Text("Loading assets: %zu pending", m_PendingRequests.size());
    if (!m_AssetErrors.empty() && ImGui::TreeNode("Asset errors"))
    {
        for (const std::string& error : m_AssetErrors)
            ImGui::TextWrapped("%s", error.c_str());
        if (ImGui::Button("Clear asset errors"))
            m_AssetErrors.clear();
        ImGui::TreePop();
    }
    if (m_Dirty)
        ImGui::TextUnformatted("Unsaved changes");

    ImGui::End();
}

void LevelEditorLayer::OnImGuiRender()
{
    if (ImGui::BeginMainMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, m_SceneLoaded))
                SaveScene();
            if (ImGui::MenuItem("Exit"))
                m_App->GetWindow().Close();
            ImGui::EndMenu();
        }
        ImGui::Text("Project: %s", m_ProjectName.c_str());
        ImGui::SameLine();
        if (ImGui::RadioButton("Move (W)", m_TransformMode == TransformMode::Translate))
            m_TransformMode = TransformMode::Translate;
        ImGui::SameLine();
        if (ImGui::RadioButton("Rotate (E)", m_TransformMode == TransformMode::Rotate))
            m_TransformMode = TransformMode::Rotate;
        ImGui::SameLine();
        if (ImGui::RadioButton("Scale (R)", m_TransformMode == TransformMode::Scale))
            m_TransformMode = TransformMode::Scale;
        ImGui::EndMainMenuBar();
    }

    RenderHierarchy();
    RenderInspector();
    DrawTransformGizmo();
}
