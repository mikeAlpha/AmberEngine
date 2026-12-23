#pragma once

#include "Core/Layer.h"
#include "Scene/Scene.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class Application;
class SceneObject;
class Shader;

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
    void OnUpdate(float dt) override;
    void OnImGuiRender() override;

private:
    bool ResolveProject(std::string* outError);
    bool RefreshMeshAssets(std::string* outError);
    bool LoadScene(const std::filesystem::path& scenePath, std::string* outError);
    bool SaveScene();
    void ImportMeshFile();
    bool AddMeshToScene(const std::filesystem::path& assetPath);
    void RemoveSelectedObject();
    void FrameScene();
    void HandleViewportMouse();
    void DrawTransformGizmo();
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
    SceneObject* m_SelectedObject = nullptr;
    std::unique_ptr<Shader> m_WorldShader;
    std::string m_Status;
    bool m_SceneLoaded = false;
    bool m_Dirty = false;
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
