#pragma once

#include "Assets/DMeshFormat.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class Scene;
class Shader;

struct SceneAssetData
{
    std::string relativePath;
    DMesh::CPUAsset asset;
};

class AbstractScene
{
public:
    using Factory = std::function<std::unique_ptr<AbstractScene>()>;

    virtual ~AbstractScene() = default;

    static bool RegisterType(const std::string& type, Factory factory,
                             std::string* outError = nullptr);
    static std::unique_ptr<AbstractScene> Create(const std::string& type,
                                                 std::string* outError = nullptr);

    virtual bool Build(const std::string& assetDirectory,
                       std::string* outError = nullptr) = 0;
    virtual bool BuildAssets(std::vector<SceneAssetData>& outAssets,
                             std::string* outError = nullptr)
    {
        outAssets.clear();
        (void)outError;
        return true;
    }
    virtual bool SaveScene(const std::string& scenePath,
                           std::string* outError = nullptr) const = 0;
    virtual bool LoadScene(const std::string& scenePath,
                           const std::string& assetDirectory,
                           Shader* shader,
                           std::string* outError = nullptr) = 0;
    virtual Scene& GetScene() = 0;
    virtual const Scene& GetScene() const = 0;
};
