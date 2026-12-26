#include "SceneCommands.h"

#include "Assets/DMeshLoader.h"
#include "Assets/ScenePackage.h"
#include "Scene/AbstractScene.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <filesystem>
#include <iostream>
#include <unordered_set>
#include <string>

namespace
{
    namespace fs = std::filesystem;

    bool ExportScene(const std::string& sceneType, const std::string& assetDirectory,
                     const std::string& scenePath)
    {
        const fs::path outputPath(scenePath);
        if (outputPath.extension() != ".dscene")
        {
            std::cerr << "[Error] Scene output must use the .dscene extension.\n";
            return false;
        }

        std::string error;
        auto scene = AbstractScene::Create(sceneType, &error);
        if (!scene)
        {
            std::cerr << "[Error] " << error << "\n";
            return false;
        }

        std::error_code ec;
        if (!outputPath.parent_path().empty())
        {
            fs::create_directories(outputPath.parent_path(), ec);
            if (ec)
            {
                std::cerr << "[Error] Could not create scene output directory: " << ec.message() << "\n";
                return false;
            }
        }

        if (!glfwInit())
        {
            std::cerr << "[Error] Could not initialize GLFW for scene export.\n";
            return false;
        }

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        GLFWwindow* window = glfwCreateWindow(1, 1, "AmberEngine Scene Export", nullptr, nullptr);
        if (!window)
        {
            std::cerr << "[Error] Could not create the OpenGL context required for scene export.\n";
            glfwTerminate();
            return false;
        }

        glfwMakeContextCurrent(window);
        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
        {
            std::cerr << "[Error] Could not initialize GLAD for scene export.\n";
            glfwDestroyWindow(window);
            glfwTerminate();
            return false;
        }

        bool success = false;
        size_t expectedObjectCount = 0;
        bool saved = false;
        {
            if (!scene->Build(assetDirectory, &error))
            {
                std::cerr << "[Error] " << error << "\n";
            }
            else if (!scene->SaveScene(scenePath, &error))
            {
                std::cerr << "[Error] " << error << "\n";
            }
            else
            {
                expectedObjectCount = scene->GetScene().GetObjects().size();
                saved = true;
            }
        }

        if (saved)
        {
            scene.reset();
            auto verification = AbstractScene::Create(sceneType, &error);
            if (!verification)
            {
                std::cerr << "[Error] " << error << "\n";
            }
            else if (!verification->LoadScene(scenePath, assetDirectory, nullptr, &error))
            {
                std::cerr << "[Error] Exported scene could not be loaded: " << error << "\n";
            }
            else if (verification->GetScene().GetObjects().size() != expectedObjectCount)
            {
                std::cerr << "[Error] Exported scene did not preserve its object count.\n";
            }
            else
            {
                std::cout << "[Exported and verified] Scene type '" << sceneType << "' ("
                          << expectedObjectCount << " objects) -> " << scenePath << "\n";
                success = true;
            }
        }

        glfwDestroyWindow(window);
        glfwTerminate();
        return success;
    }

    bool ExportAssets(const std::string& sceneType, const std::string& outputDirectory)
    {
        std::string error;
        auto scene = AbstractScene::Create(sceneType, &error);
        if (!scene)
        {
            std::cerr << "[Error] " << error << "\n";
            return false;
        }

        std::vector<SceneAssetData> assets;
        if (!scene->BuildAssets(assets, &error))
        {
            std::cerr << "[Error] Could not build assets for scene type '" << sceneType
                      << "': " << error << "\n";
            return false;
        }

        std::error_code ec;
        fs::create_directories(outputDirectory, ec);
        if (ec)
        {
            std::cerr << "[Error] Could not create asset output directory: " << ec.message() << "\n";
            return false;
        }

        std::unordered_set<std::string> assetPaths;
        for (const auto& asset : assets)
        {
            const fs::path relativePath(asset.relativePath);
            if (relativePath.empty() || relativePath.is_absolute() ||
                relativePath.has_root_name() || relativePath.extension() != ".dmesh")
            {
                std::cerr << "[Error] Generated asset path must be a relative .dmesh path: "
                          << asset.relativePath << "\n";
                return false;
            }
            for (const auto& component : relativePath)
            {
                if (component == "." || component == "..")
                {
                    std::cerr << "[Error] Generated asset path contains an unsafe component: "
                              << asset.relativePath << "\n";
                    return false;
                }
            }

            const std::string normalizedPath = relativePath.lexically_normal().generic_string();
            if (!assetPaths.insert(normalizedPath).second)
            {
                std::cerr << "[Error] Duplicate generated asset path: " << normalizedPath << "\n";
                return false;
            }

            const fs::path outputPath = fs::path(outputDirectory) / relativePath;
            fs::create_directories(outputPath.parent_path(), ec);
            if (ec)
            {
                std::cerr << "[Error] Could not create asset directory for '" << normalizedPath
                          << "': " << ec.message() << "\n";
                return false;
            }

            if (!DMeshIO::SaveCPU(asset.asset, outputPath.string(), "", &error))
            {
                std::cerr << "[Error] Could not save generated asset '" << normalizedPath
                          << "': " << error << "\n";
                return false;
            }
            std::cout << "[Saved] " << outputPath.string() << "\n";
        }

        std::cout << "[Exported assets] Scene type '" << sceneType << "' ("
                  << assets.size() << " assets) -> " << outputDirectory << "\n";
        return true;
    }

    int RunPackageCommand(char** argv)
    {
        std::string error;
        if (!ScenePackage::Create(argv[2], argv[3], argv[4], &error))
        {
            std::cerr << "[Error] " << error << "\n";
            return 2;
        }
        std::cout << "[Packaged] " << argv[2] << " and assets from " << argv[3]
                  << " -> " << argv[4] << "\n";
        return 0;
    }
}

void PrintSceneCommandUsage(std::ostream& output)
{
    output << "  dmesh_compiler --export-assets <scene_type> <out_dir>\n"
           << "  dmesh_compiler --export-scene <scene_type> <asset_dir> <out.dscene>\n"
           << "  dmesh_compiler --validate-scene <file.dscene>\n"
           << "  dmesh_compiler --roundtrip-scene <file.dscene> <out.dscene>\n"
           << "  dmesh_compiler --package-scene <file.dscene> <asset_dir> <out.dscenepack>\n"
           << "  dmesh_compiler --extract-scene <file.dscenepack> <out_dir>\n";
}

bool TryRunSceneCommand(int argc, char** argv, int& outExitCode)
{
    if (argc < 2)
        return false;

    const std::string command = argv[1];
    if (command == "--export-assets")
    {
        if (argc < 4)
        {
            std::cerr << "[Error] Usage: dmesh_compiler --export-assets <scene_type> <out_dir>\n";
            outExitCode = 2;
            return true;
        }
        outExitCode = ExportAssets(argv[2], argv[3]) ? 0 : 2;
        return true;
    }
    if (command == "--export-scene")
    {
        if (argc < 5)
        {
            std::cerr << "[Error] Usage: dmesh_compiler --export-scene <scene_type> <asset_dir> <out.dscene>\n";
            outExitCode = 2;
            return true;
        }
        outExitCode = ExportScene(argv[2], argv[3], argv[4]) ? 0 : 2;
        return true;
    }
    if (command == "--package-scene")
    {
        if (argc < 5)
        {
            std::cerr << "[Error] Usage: dmesh_compiler --package-scene <file.dscene> <asset_dir> <out.dscenepack>\n";
            outExitCode = 2;
            return true;
        }
        outExitCode = RunPackageCommand(argv);
        return true;
    }
    if (command == "--extract-scene")
    {
        if (argc < 4)
        {
            std::cerr << "[Error] Usage: dmesh_compiler --extract-scene <file.dscenepack> <out_dir>\n";
            outExitCode = 2;
            return true;
        }
        std::string error;
        if (!ScenePackage::ExtractAll(argv[2], argv[3], &error))
        {
            std::cerr << "[Error] " << error << "\n";
            outExitCode = 2;
            return true;
        }
        std::cout << "[Extracted] " << argv[2] << " -> " << argv[3] << "\n";
        outExitCode = 0;
        return true;
    }
    if (command == "--validate-scene")
    {
        if (argc < 3)
        {
            std::cerr << "[Error] Usage: dmesh_compiler --validate-scene <file.dscene>\n";
            outExitCode = 2;
            return true;
        }
        Scene scene;
        std::string error;
        if (!SceneSerializer::Load(scene, argv[2], &error))
        {
            std::cerr << "[Error] " << error << "\n";
            outExitCode = 2;
            return true;
        }
        std::cout << "[Valid] " << scene.Name << " (" << scene.GetObjects().size()
                  << " objects): " << argv[2] << "\n";
        outExitCode = 0;
        return true;
    }
    if (command == "--roundtrip-scene")
    {
        if (argc < 4)
        {
            std::cerr << "[Error] Usage: dmesh_compiler --roundtrip-scene <file.dscene> <out.dscene>\n";
            outExitCode = 2;
            return true;
        }
        Scene scene;
        std::string error;
        if (!scene.LoadFromFile(argv[2], &error))
        {
            std::cerr << "[Error] " << error << "\n";
            outExitCode = 2;
            return true;
        }
        if (!scene.SaveToFile(argv[3], &error))
        {
            std::cerr << "[Error] " << error << "\n";
            outExitCode = 2;
            return true;
        }
        Scene verification;
        if (!verification.LoadFromFile(argv[3], &error))
        {
            std::cerr << "[Error] Round-trip output is invalid: " << error << "\n";
            outExitCode = 2;
            return true;
        }
        std::cout << "[Round-trip] " << argv[2] << " -> " << argv[3]
                  << " (" << verification.GetObjects().size() << " objects)\n";
        outExitCode = 0;
        return true;
    }

    return false;
}
