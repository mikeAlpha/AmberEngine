#pragma once

#include <vector>
#include <memory>
#include <string>
#include <utility>

#include "SceneObject.h"
#include "Components/TransformComponent.h"
#include "Components/RenderComponent.h"
#include "Components/GridGroundComponent.h"
#include "Renderer/Renderer.h"
#include "Assets/DMeshLoader.h"

class SceneSerializer;
class Shader;

class Scene
{
public:
    std::string Name = "Untitled";

    SceneObject& CreateObject(const std::string& name = {})
    {
        m_Objects.push_back(std::make_unique<SceneObject>(name));
        auto& obj = *m_Objects.back();

        obj.AddComponent<TransformComponent>();

        return obj;
    }

    SceneObject* FindObject(const std::string& name)
    {
        for (auto& obj : m_Objects)
            if (obj->Name == name)
                return obj.get();
        return nullptr;
    }

    const SceneObject* FindObject(const std::string& name) const
    {
        for (const auto& obj : m_Objects)
            if (obj->Name == name)
                return obj.get();
        return nullptr;
    }

    void Clear()
    {
        m_Objects.clear();
        m_RuntimeModels.clear();
    }
    void SetName(std::string name) { Name = std::move(name); }
    bool SaveToFile(const std::string& path, std::string* outError = nullptr) const;
    bool LoadFromFile(const std::string& path, std::string* outError = nullptr);
    bool LoadAssets(const std::string& assetDirectory, Shader* shader,
                    std::string* outError = nullptr);
    static bool ResolveAssetPath(const std::string& assetDirectory, const std::string& assetName,
                                 std::string& outPath, std::string* outError = nullptr);

    bool DestroyObject(const SceneObject* object)
    {
        for (auto it = m_Objects.begin(); it != m_Objects.end(); ++it)
        {
            if (it->get() == object)
            {
                m_Objects.erase(it);
                return true;
            }
        }
        return false;
    }

    void Update(float dt)
    {
        for (auto& obj : m_Objects)
        {
            for (auto& component : obj->GetComponents())
            {
                component->OnUpdate(dt);
                component->OnUpdate(*this, dt);
            }
        }
    }

    void Render(const glm::mat4& proj, const glm::mat4& view)
    {
        Renderer::BeginFrame(proj, view);

        for (auto& obj : m_Objects)
        {
            if (!obj->Visible) continue;

            auto* transform = obj->GetComponent<TransformComponent>();
            auto* render    = obj->GetComponent<RenderComponent>();

            if (!render || !render->RenderInScene || !transform || !render->ShaderPtr)
                continue;

            if (render->DMeshPtr)
            {
                render->ShaderPtr->use();
                render->ShaderPtr->SetMatrix("uModel", transform->GetTransform());
                render->ShaderPtr->SetMatrix("uView", view);
                render->ShaderPtr->SetMatrix("uProjection", proj);
                render->ShaderPtr->SetVector3("uDiffuse", render->Diffuse);
                render->ShaderPtr->SetFloat("uDamageFlash", render->DamageFlash);
                render->DMeshPtr->Draw(*render->ShaderPtr, render->UseDMeshEmissive);
            }
            else if (render->MeshPtr)
            {
                Renderer::DrawMesh(
                    *render->MeshPtr,
                    *render->ShaderPtr,
                    transform->GetTransform()
                );
            }
        }

        Renderer::EndFrame();
    }

    std::vector<std::unique_ptr<SceneObject>>& GetObjects()
    {
        return m_Objects;
    }

    const std::vector<std::unique_ptr<SceneObject>>& GetObjects() const
    {
        return m_Objects;
    }

private:
    std::vector<std::unique_ptr<DMeshModel>> m_RuntimeModels;
    std::vector<std::unique_ptr<SceneObject>> m_Objects;
};
