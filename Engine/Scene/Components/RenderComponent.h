#pragma once
#include "Scene/Component.h"
#include "Scene/Serialization/ComponentXml.h"
#include "Renderer/Mesh.h"
#include "Renderer/Shader.h"
#include <glm/glm.hpp>

class DMeshModel;
class DMeshAnimator;

class RenderComponent : public Component
{
public:
    Mesh* MeshPtr = nullptr;
    DMeshModel* DMeshPtr = nullptr;
    DMeshAnimator* AnimatorPtr = nullptr;
    Shader* ShaderPtr = nullptr;
    std::string AssetPath;
    bool UseDMeshEmissive = true;
    bool RenderInScene = true;
    glm::vec3 Diffuse{ 1.0f };
    float DamageFlash = 0.0f;

    const char* SerializationType() const override { return "Render"; }

    bool Serialize(XmlNode& node) const override
    {
        node.SetAttribute("asset", AssetPath);
        node.SetAttribute("useDMeshEmissive", UseDMeshEmissive ? "true" : "false");
        node.SetAttribute("renderInScene", RenderInScene ? "true" : "false");
        node.SetAttribute("diffuse", ComponentXml::FormatVec3(Diffuse));
        return true;
    }

    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override
    {
        properties.push_back({ "Render in scene", ComponentEditorPropertyType::Boolean,
                               &RenderInScene });
        properties.push_back({ "Use mesh emissive", ComponentEditorPropertyType::Boolean,
                               &UseDMeshEmissive });
        properties.push_back({ "Diffuse", ComponentEditorPropertyType::Color3, &Diffuse });
    }

    bool Deserialize(const XmlNode& node, std::string* outError) override
    {
        AssetPath = node.GetAttribute("asset");
        return ComponentXml::ParseBool(node, "useDMeshEmissive", UseDMeshEmissive, outError) &&
               ComponentXml::ParseBool(node, "renderInScene", RenderInScene, outError) &&
               ComponentXml::ParseVec3(node, "diffuse", Diffuse, outError);
    }
};
