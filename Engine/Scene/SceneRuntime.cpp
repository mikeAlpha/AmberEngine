#include "Scene.h"

#include "Assets/DMeshLoader.h"
#include "Renderer/Shader.h"

#include <filesystem>
#include <iterator>
#include <unordered_map>
#include <utility>

namespace fs = std::filesystem;

namespace
{
    struct RenderBinding
    {
        RenderComponent* render = nullptr;
        DMeshModel* model = nullptr;
    };

    struct GeneratedBinding
    {
        SceneObject* object = nullptr;
        DMeshModel* model = nullptr;
    };

    bool ResolveAssetPathInternal(const fs::path& assetRoot, const std::string& assetName,
                                  fs::path& outPath, std::string* outError)
    {
        const fs::path relativePath(assetName);
        if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_name())
        {
            if (outError) *outError = "Render asset path must be relative to the scene asset directory: " + assetName;
            return false;
        }
        for (const auto& part : relativePath)
        {
            if (part == "." || part == "..")
            {
                if (outError) *outError = "Render asset path contains an unsafe path component: " + assetName;
                return false;
            }
        }

        std::error_code ec;
        const fs::path resolved = fs::canonical(assetRoot / relativePath, ec);
        if (ec || !fs::is_regular_file(resolved, ec) || ec)
        {
            if (outError) *outError = "Could not resolve render asset '" + assetName + "' under '" +
                                      assetRoot.string() + "'.";
            return false;
        }

        const fs::path relativeToRoot = resolved.lexically_relative(assetRoot);
        if (relativeToRoot.empty() || relativeToRoot.is_absolute() ||
            *relativeToRoot.begin() == "..")
        {
            if (outError) *outError = "Render asset resolves outside the scene asset directory: " + assetName;
            return false;
        }

        outPath = resolved;
        return true;
    }
}

bool Scene::ResolveAssetPath(const std::string& assetDirectory, const std::string& assetName,
                             std::string& outPath, std::string* outError)
{
    std::error_code ec;
    const fs::path root = fs::canonical(assetDirectory, ec);
    if (ec || !fs::is_directory(root, ec) || ec)
    {
        if (outError) *outError = "Scene asset directory does not exist: " + assetDirectory;
        return false;
    }

    fs::path resolved;
    if (!ResolveAssetPathInternal(root, assetName, resolved, outError))
        return false;
    outPath = resolved.string();
    return true;
}

bool Scene::LoadAssets(const std::string& assetDirectory, Shader* shader, std::string* outError,
                       bool streamedTerrain)
{
    std::error_code ec;
    const fs::path assetRoot = fs::canonical(assetDirectory, ec);
    if (ec || !fs::is_directory(assetRoot, ec) || ec)
    {
        if (outError) *outError = "Scene asset directory does not exist: " + assetDirectory;
        return false;
    }

    std::unordered_map<std::string, DMeshModel*> loadedByPath;
    std::vector<std::unique_ptr<DMeshModel>> loadedModels;
    std::vector<RenderBinding> renderBindings;
    std::vector<GeneratedBinding> generatedBindings;
    std::unordered_map<const SceneObject*, std::unique_ptr<TerrainVisual>> terrainVisuals;

    for (const auto& object : m_Objects)
    {
        auto* render = object->GetComponent<RenderComponent>();
        auto* grid = object->GetComponent<GridGroundComponent>();
        auto* terrain = object->GetComponent<TerrainComponent>();

        if ((grid && terrain) || (render && !render->AssetPath.empty() && (grid || terrain)))
        {
            if (outError) *outError = "Object '" + object->Name +
                                      "' cannot combine generated geometry with another mesh.";
            return false;
        }

        if (render && !render->AssetPath.empty())
        {
            fs::path resolvedPath;
            if (!ResolveAssetPathInternal(assetRoot, render->AssetPath, resolvedPath, outError))
                return false;

            const std::string cacheKey = resolvedPath.string();
            auto cached = loadedByPath.find(cacheKey);
            if (cached != loadedByPath.end())
            {
                renderBindings.push_back({ render, cached->second });
                continue;
            }

            std::string loadError;
            auto model = DMeshIO::LoadModel(cacheKey, "", &loadError);
            if (!model || !model->IsValid())
            {
                if (outError) *outError = "Failed to load scene render asset '" + cacheKey + "': " + loadError;
                return false;
            }

            DMeshModel* modelPointer = model.get();
            loadedByPath.emplace(cacheKey, modelPointer);
            loadedModels.push_back(std::move(model));
            renderBindings.push_back({ render, modelPointer });
        }
        else if (render)
        {
            renderBindings.push_back({ render, render->DMeshPtr });
        }

        if (grid)
        {
            DMesh::CPUAsset cpuAsset;
            if (!grid->GenerateMesh(cpuAsset, outError))
                return false;

            auto model = std::make_unique<DMeshModel>();
            model->Upload(cpuAsset);
            if (!model->IsValid())
            {
                if (outError) *outError = "Could not upload generated GridGround mesh for object '" +
                                          object->Name + "'.";
                return false;
            }
            generatedBindings.push_back({ object.get(), model.get() });
            loadedModels.push_back(std::move(model));
        }
        if (terrain)
        {
            if (terrain->chunks > 1)
            {
                if (!streamedTerrain)
                {
                    if (outError) *outError = "Chunked terrain requires a terrain streaming renderer.";
                    return false;
                }
                continue;
            }
            DMesh::CPUAsset cpuAsset;
            const bool instanced = shader && shader->IsValid() &&
                                   glGetUniformLocation(shader->ID, "uInstanced") >= 0;
            if (!terrain->GenerateMesh(cpuAsset, !instanced, outError))
                return false;
            if (instanced)
            {
                TerrainComponent::VegetationInstances instances;
                if (!terrain->GenerateChunkVegetation(0, 0, instances, outError))
                    return false;
                auto visual = std::make_unique<TerrainVisual>();
                if (!visual->renderer.Initialize(terrain->mountains, outError) ||
                    !visual->batch.Upload(instances, outError))
                    return false;
                terrainVisuals.emplace(object.get(), std::move(visual));
            }
            auto model = std::make_unique<DMeshModel>();
            model->Upload(cpuAsset, {});
            if (!model->IsValid())
            {
                if (outError) *outError = "Could not upload generated Terrain mesh for object '" +
                                          object->Name + "'.";
                return false;
            }
            generatedBindings.push_back({ object.get(), model.get() });
            loadedModels.push_back(std::move(model));
        }
    }

    for (const auto& binding : renderBindings)
    {
        binding.render->DMeshPtr = binding.model;
        binding.render->ShaderPtr = shader;
    }
    for (const auto& binding : generatedBindings)
    {
        auto* render = binding.object->GetComponent<RenderComponent>();
        if (!render)
            render = &binding.object->AddComponent<RenderComponent>();
        render->DMeshPtr = binding.model;
        render->ShaderPtr = shader;
        render->UseDMeshEmissive = false;
    }

    m_RuntimeModels = std::move(loadedModels);
    m_TerrainVisuals = std::move(terrainVisuals);
    return true;
}
