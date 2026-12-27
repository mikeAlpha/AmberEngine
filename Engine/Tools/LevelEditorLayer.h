#pragma once

#include "Core/Layer.h"
#include "Scene/Scene.h"

#include <filesystem>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Application;
class EditorAssetLoader;
class SceneObject;
class Shader;
class TerrainChunkStreamer;

class LevelEditorLayer : public Layer
{
    enum class TransformMode
    {
        Translate,
        Rotate,
        Scale
    };

    struct GizmoDrag
    {
        bool active = false;
        int axis = -1;
        bool center = false;
        glm::vec2 startMouse{ 0.0f };
        glm::vec3 startPosition{ 0.0f };
        glm::vec3 startRotation{ 0.0f };
        glm::vec3 startScale{ 1.0f };
        glm::vec3 axisWorld{ 0.0f };
        glm::vec3 planeStart{ 0.0f };
        glm::vec3 rotationStart{ 0.0f };
        glm::vec2 screenAxis{ 0.0f };
        float worldUnitsPerPixel = 0.0f;
    };

public:
    LevelEditorLayer(Application* app, std::string projectName,
                     std::filesystem::path executablePath);
    ~LevelEditorLayer() override;

    void OnAttach() override;
    void OnDetach() override;
    void OnUpdate(float dt) override;
    void OnImGuiRender() override;

private:
    bool ResolveProject(std::string* outError);
    bool RefreshMeshAssets(std::string* outError);
    bool LoadScene(const std::filesystem::path& scenePath, std::string* outError);
    bool SaveScene();
    bool AddSelectedComponent(const std::string& type);
    bool ReloadSceneAssets();
    void ProcessAssetResult();
    void QueueImport(const std::filesystem::path& source);
    void ImportMeshFile();
    bool AddMeshToScene(const std::filesystem::path& assetPath);
    void RemoveSelectedObject();
    void FrameScene();
    void HandleViewportMouse();
    void DrawTransformGizmo();
    void RenderColliders();
    bool TryBeginGizmoDrag(const glm::vec2& mousePosition);
    bool UpdateGizmoDrag(const glm::vec2& mousePosition);
    SceneObject* PickSceneObject(const glm::vec2& mousePosition) const;
    bool ProjectToScreen(const glm::vec3& worldPosition, glm::vec2& screenPosition) const;
    bool ScreenToRay(const glm::vec2& screenPosition,
                     glm::vec3& rayOrigin, glm::vec3& rayDirection) const;
    bool IntersectPlane(const glm::vec2& screenPosition, const glm::vec3& planePoint,
                        const glm::vec3& planeNormal, glm::vec3& hitPoint) const;
    void RenderScene();
    void RenderHierarchy();
    void RenderInspector();

    Application* m_App = nullptr;
    std::string m_ProjectName;
    std::filesystem::path m_ExecutablePath;
    std::filesystem::path m_ProjectRoot;
    std::filesystem::path m_AssetDirectory;
    std::filesystem::path m_CurrentScenePath;
    std::vector<std::filesystem::path> m_SceneFiles;
    std::vector<std::filesystem::path> m_MeshAssets;
    size_t m_SelectedSceneIndex = 0;
    size_t m_SelectedMeshAssetIndex = 0;
    Scene m_Scene;
    std::unique_ptr<EditorAssetLoader> m_AssetLoader;
    std::unordered_map<std::string, std::unique_ptr<DMeshModel>> m_MeshModels;
    std::unordered_map<SceneObject*, std::unique_ptr<DMeshModel>> m_GridModels;
    std::unordered_map<SceneObject*, std::unique_ptr<TerrainChunkStreamer>> m_TerrainStreamers;
    std::unordered_map<std::string, uint64_t> m_MeshRequests;
    std::unordered_map<SceneObject*, uint64_t> m_GridRequests;
    std::unordered_map<uint64_t, SceneObject*> m_GridTargets;
    std::unordered_set<uint64_t> m_PendingRequests;
    std::unordered_set<uint64_t> m_ImportRequests;
    std::vector<std::string> m_AssetErrors;
    uint64_t m_SceneGeneration = 0;
    uint64_t m_NextAssetRequest = 0;
    uint64_t m_ScanRequest = 0;
    bool m_FrameWhenLoaded = false;
    SceneObject* m_SelectedObject = nullptr;
    std::string m_SelectedComponentType;
    Component* m_GridEditorComponent = nullptr;
    std::vector<char> m_GridEditorBuffer;
    std::unique_ptr<Shader> m_WorldShader;
    std::unique_ptr<Shader> m_ColliderShader;
    std::string m_Status;
    bool m_SceneLoaded = false;
    bool m_Dirty = false;
    bool m_ShowColliders = true;
    unsigned int m_ColliderVAO = 0;
    unsigned int m_ColliderVBO = 0;
    float m_CameraYaw = 0.72f;
    float m_CameraPitch = 0.48f;
    float m_CameraDistance = 95.0f;
    glm::vec3 m_CameraTarget{ 0.0f };
    glm::vec3 m_CameraPosition{ 0.0f };
    glm::vec3 m_CameraForward{ 0.0f, 0.0f, -1.0f };
    glm::mat4 m_ViewProjection{ 1.0f };
    float m_GizmoLength = 1.0f;
    int m_ViewportWidth = 0;
    int m_ViewportHeight = 0;
    bool m_LeftMouseWasDown = false;
    TransformMode m_TransformMode = TransformMode::Translate;
    GizmoDrag m_GizmoDrag;
};
