#include "Core/Application.h"
#include "TheProtocolFPSLayer.h"

#include <filesystem>
#include <memory>
#include <iostream>
#include <utility>

class TheProtocolFPSApp : public Application
{
public:
    TheProtocolFPSApp(const std::filesystem::path& dataRoot, const std::string& scene)
        : Application(1280, 720, "TheProtocolFPS", true,
#if defined(AMBER_RELEASE_GAME)
                      true
#else
                      false
#endif
          )
    {
        auto layer = std::make_unique<TheProtocolFPSLayer>(this, dataRoot, scene);
        auto* layerPtr = layer.get();
        PushLayer(std::move(layer));
        m_Ready = layerPtr->IsReady();
    }

    bool IsReady() const { return m_Ready; }

private:
    bool m_Ready = false;
};

int main(int argc, char** argv)
{
    if (argc < 1 || !argv[0])
        return 1;
    std::string scene = "World4000.dscene";
    if (argc == 3 && std::string(argv[1]) == "--scene")
    {
        scene = argv[2];
        const std::filesystem::path path(scene);
        if (path.filename() != path || path.extension() != ".dscene")
        {
            std::cerr << "Scene must be a .dscene filename in the project scenes directory.\n";
            return 1;
        }
    }
    else if (argc != 1)
    {
        std::cerr << "Usage: TheProtocolFPS.exe [--scene <scene.dscene>]\n";
        return 1;
    }
#if defined(AMBER_RELEASE_GAME)
    const std::filesystem::path dataRoot = std::filesystem::absolute(argv[0]).parent_path() / "Engine";
#else
    const std::filesystem::path packaged = std::filesystem::absolute(argv[0]).parent_path() / "Engine";
    const std::filesystem::path dataRoot =
        std::filesystem::is_directory(packaged / "assets") &&
        std::filesystem::is_directory(packaged / "scenes")
            ? packaged : std::filesystem::path(AMBER_PROJECT_SOURCE_DIR);
#endif
    TheProtocolFPSApp app(dataRoot, scene);
    if (!app.IsReady())
        return 1;
    app.Run();
    return 0;
}
