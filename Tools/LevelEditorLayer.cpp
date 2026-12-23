#include "LevelEditorLayer.h"

#include "Assets/DMeshLoader.h"
#include "Core/Application.h"
#include "Core/Input.h"
#include "Platform/Window.h"
#include "Renderer/BuiltinShaders.h"
#include "Renderer/Shader.h"
#include "Scene/Components/RenderComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <GLFW/glfw3.h>
#include <glad/glad.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <limits>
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

    std::string error;
    if (!ResolveProject(&error))
    {
        m_Status = error;
        return;
    }

    if (m_SceneFiles.empty())
    {
        m_Status = "No .dscene files found in " + (m_ProjectRoot / "scenes").string();
        return;
    }

    if (!LoadScene(m_SceneFiles.front(), &error))
        m_Status = error;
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
    return RefreshMeshAssets(outError);
}

bool LevelEditorLayer::RefreshMeshAssets(std::string* outError)
{
    m_MeshAssets.clear();
    std::error_code error;
    const std::filesystem::recursive_directory_iterator end;
    std::filesystem::recursive_directory_iterator it(
        m_AssetDirectory, std::filesystem::directory_options::skip_permission_denied, error);
    if (error)
    {
        if (outError) *outError = "Could not enumerate asset directory: " + error.message();
        return false;
    }

    while (it != end)
    {
        if (it->is_regular_file(error) && !error && it->path().extension() == ".dmesh")
            m_MeshAssets.push_back(it->path().lexically_relative(m_AssetDirectory));
        if (error)
        {
            if (outError) *outError = "Could not inspect asset directory: " + error.message();
            return false;
        }

        it.increment(error);
        if (error)
        {
            if (outError) *outError = "Could not enumerate asset directory: " + error.message();
            return false;
        }
    }

    std::sort(m_MeshAssets.begin(), m_MeshAssets.end());
    m_SelectedMeshAssetIndex = std::min(m_SelectedMeshAssetIndex,
                                        m_MeshAssets.empty() ? size_t(0) : m_MeshAssets.size() - 1);
    return true;
}

bool LevelEditorLayer::LoadScene(const std::filesystem::path& scenePath, std::string* outError)
{
    Scene loaded;
    if (!loaded.LoadFromFile(scenePath.string(), outError))
        return false;
    if (!loaded.LoadAssets(m_AssetDirectory.string(), m_WorldShader.get(), outError))
        return false;

    m_Scene = std::move(loaded);
    m_CurrentScenePath = scenePath;
    m_SelectedObject = nullptr;
    m_SceneLoaded = true;
    m_Dirty = false;
    FrameScene();
    m_Status = "Loaded " + scenePath.filename().string();
    return true;
}

bool LevelEditorLayer::SaveScene()
{
    if (!m_SceneLoaded || m_CurrentScenePath.empty())
    {
        m_Status = "No scene is loaded.";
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

    std::error_code error;
    const std::filesystem::path canonicalSource = std::filesystem::canonical(source, error);
    if (error || !std::filesystem::is_regular_file(canonicalSource, error) || error)
    {
        m_Status = "Could not read the selected .dmesh file.";
        return;
    }

    const std::filesystem::path canonicalAssetDirectory =
        std::filesystem::canonical(m_AssetDirectory, error);
    if (error)
    {
        m_Status = "Could not resolve the project assets directory: " + error.message();
        return;
    }

    std::filesystem::path assetPath = canonicalSource.lexically_relative(canonicalAssetDirectory);
    const bool alreadyInProjectAssets =
        !assetPath.empty() && !assetPath.is_absolute() &&
        *assetPath.begin() != "..";
    std::filesystem::path importedMeshPath;
    std::filesystem::path importedMetadataPath;
    if (!alreadyInProjectAssets)
    {
        std::filesystem::path destination = m_AssetDirectory / source.filename();
        const std::filesystem::path originalDestination = destination;
        for (size_t suffix = 2; std::filesystem::exists(destination, error) && !error; ++suffix)
        {
            destination = originalDestination.parent_path() /
                          (originalDestination.stem().string() + " (" +
                           std::to_string(suffix) + ")" + originalDestination.extension().string());
        }
        if (error)
        {
            m_Status = "Could not inspect the project assets directory: " + error.message();
            return;
        }

        if (!std::filesystem::copy_file(source, destination, error))
        {
            m_Status = "Could not copy the selected mesh into assets/: " + error.message();
            return;
        }
        importedMeshPath = destination;

        const std::filesystem::path sourceMetadata =
            source.parent_path() / (source.stem().string() + ".dmeta.xml");
        if (std::filesystem::exists(sourceMetadata, error) && !error)
        {
            importedMetadataPath =
                destination.parent_path() / (destination.stem().string() + ".dmeta.xml");
            if (!std::filesystem::copy_file(sourceMetadata, importedMetadataPath, error))
            {
                std::error_code cleanupError;
                std::filesystem::remove(destination, cleanupError);
                m_Status = "Could not copy the mesh metadata sidecar: " + error.message();
                return;
            }
        }
        if (error)
        {
            std::error_code cleanupError;
            std::filesystem::remove(destination, cleanupError);
            m_Status = "Could not inspect the mesh metadata sidecar: " + error.message();
            return;
        }

        assetPath = destination.lexically_relative(m_AssetDirectory);
    }

    std::string refreshError;
    if (!RefreshMeshAssets(&refreshError))
    {
        m_Status = "Mesh was copied, but asset refresh failed: " + refreshError;
        return;
    }
    if (!AddMeshToScene(assetPath) && !importedMeshPath.empty())
    {
        const std::string addError = m_Status;
        std::error_code cleanupError;
        std::filesystem::remove(importedMeshPath, cleanupError);
        if (!importedMetadataPath.empty())
        {
            std::error_code metadataCleanupError;
            std::filesystem::remove(importedMetadataPath, metadataCleanupError);
            if (!cleanupError)
                cleanupError = metadataCleanupError;
        }
        if (cleanupError)
            m_Status = addError + " Imported asset cleanup failed: " + cleanupError.message();
        else
        {
            RefreshMeshAssets(&refreshError);
            m_Status = addError;
        }
    }
}

bool LevelEditorLayer::AddMeshToScene(const std::filesystem::path& assetPath)
{
    if (!m_SceneLoaded || assetPath.empty())
    {
        m_Status = "Select a .dmesh asset and load a scene before adding it.";
        return false;
    }

    const std::filesystem::path fullPath = m_AssetDirectory / assetPath;
    std::error_code error;
    if (assetPath.is_absolute() || assetPath.has_root_name() ||
        assetPath.extension() != ".dmesh" ||
        !std::filesystem::is_regular_file(fullPath, error) || error)
    {
        m_Status = "The selected .dmesh asset is no longer available.";
        return false;
    }

    const std::string baseName = assetPath.stem().string();
    std::string objectName = baseName.empty() ? "Mesh" : baseName;
    for (size_t suffix = 2; m_Scene.FindObject(objectName); ++suffix)
        objectName = (baseName.empty() ? "Mesh" : baseName) + " (" + std::to_string(suffix) + ")";

    SceneObject& object = m_Scene.CreateObject(objectName);
    auto& render = object.AddComponent<RenderComponent>();
    render.AssetPath = assetPath.generic_string();

    std::string errorMessage;
    if (!m_Scene.LoadAssets(m_AssetDirectory.string(), m_WorldShader.get(), &errorMessage))
    {
        m_Scene.DestroyObject(&object);
        m_Status = "Could not add mesh: " + errorMessage;
        return false;
    }

    m_SelectedObject = &object;
    m_Dirty = true;
    FrameScene();
    m_Status = "Added " + assetPath.filename().string() + " to the scene.";
    return true;
}

void LevelEditorLayer::RemoveSelectedObject()
{
    if (!m_SelectedObject)
        return;

    const std::string removedName = m_SelectedObject->Name;
    if (!m_Scene.DestroyObject(m_SelectedObject))
    {
        m_Status = "Could not remove the selected object.";
        return;
    }

    m_SelectedObject = nullptr;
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
        if (object->Visible && render && render->RenderInScene && render->DMeshPtr &&
            glm::all(glm::greaterThan(glm::abs(transform->Scale), glm::vec3(0.00001f))))
        {
            const glm::mat4 inverseModel = glm::inverse(transform->GetTransform());
            const glm::vec3 localOrigin =
                glm::vec3(inverseModel * glm::vec4(rayOrigin, 1.0f));
            const glm::vec3 localDirection =
                glm::vec3(inverseModel * glm::vec4(rayDirection, 0.0f));
            const glm::vec3 boundsMin = render->DMeshPtr->GetBoundsMin();
            const glm::vec3 boundsMax = render->DMeshPtr->GetBoundsMax();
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
    if (!m_SceneLoaded || !m_SelectedObject)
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

void LevelEditorLayer::OnUpdate(float)
{
    RenderScene();

    GLFWwindow* window = m_App->GetWindow().GetNativeWindow();
    if (!window)
        return;

    HandleViewportMouse();
    if (ImGui::GetIO().WantCaptureMouse)
        return;

    if (!ImGui::GetIO().WantCaptureKeyboard)
    {
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
            m_TransformMode = TransformMode::Translate;
        else if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS)
            m_TransformMode = TransformMode::Rotate;
        else if (glfwGetKey(window, GLFW_KEY_R) == GLFW_PRESS)
            m_TransformMode = TransformMode::Scale;
    }

    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS)
    {
        m_CameraYaw -= Input::GetMouseDX() * 0.005f;
        m_CameraPitch = std::clamp(m_CameraPitch + Input::GetMouseDY() * 0.005f, -1.45f, 1.45f);
    }

    if (std::abs(Input::GetScrollY()) > 0.001f)
        m_CameraDistance = std::clamp(m_CameraDistance * std::pow(0.88f, Input::GetScrollY()), 5.0f, 1000.0f);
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

    if (!m_SelectedObject)
        return;

    auto* render = m_SelectedObject->GetComponent<RenderComponent>();
    auto* transform = m_SelectedObject->GetComponent<TransformComponent>();
    if (!render || !render->DMeshPtr || !transform || !render->RenderInScene)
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
    render->DMeshPtr->Draw(*m_WorldShader, render->UseDMeshEmissive);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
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
        ImGui::TextUnformatted("Project Meshes");
        if (m_MeshAssets.empty())
        {
            ImGui::TextDisabled("No .dmesh files found in assets/");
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
                m_Status = "Refreshed project mesh assets.";
        }

        ImGui::Separator();
        for (size_t i = 0; i < m_Scene.GetObjects().size(); ++i)
        {
            SceneObject* object = m_Scene.GetObjects()[i].get();
            ImGui::PushID(static_cast<int>(i));
            const bool selected = object == m_SelectedObject;
            if (ImGui::Selectable(object->Name.c_str(), selected))
                m_SelectedObject = object;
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

        if (ImGui::Button("Save Scene"))
            SaveScene();
    }
    else
    {
        ImGui::TextUnformatted("Select an object in the hierarchy.");
    }

    ImGui::Separator();
    ImGui::TextWrapped("%s", m_Status.c_str());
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
