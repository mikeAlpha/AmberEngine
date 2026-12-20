#pragma once
#include "Scene/Component.h"
#include "Renderer/Mesh.h"
#include "Renderer/Shader.h"
#include <glm/glm.hpp>

class DMeshModel;

class RenderComponent : public Component
{
public:
    Mesh* MeshPtr = nullptr;
    DMeshModel* DMeshPtr = nullptr;
    Shader* ShaderPtr = nullptr;
    bool UseDMeshEmissive = true;
    bool RenderInScene = true;
    glm::vec3 Diffuse{ 1.0f };
    float DamageFlash = 0.0f;
};
