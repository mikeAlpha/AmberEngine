#include "Core/Application.h"
#include "DepthsLayer.h"

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>

class DepthsApp : public Application
{
public:
    explicit DepthsApp(const std::string& assetsDir)
        : Application(1280, 720, "THE DEPTHS", true,
#if defined(AMBER_RELEASE_GAME)
                      true
#else
                      false
#endif
          )
    {
        PushLayer(std::make_unique<DepthsLayer>(this, assetsDir));
    }
};

int main(int argc, char** argv)
{
    if (argc < 1 || argv[0] == nullptr)
        return 1;

    std::srand(static_cast<unsigned int>(std::time(nullptr)));
    const std::filesystem::path executablePath = std::filesystem::absolute(argv[0]);
    const std::filesystem::path packagedAssets = executablePath.parent_path() / "Engine" / "assets";
    const std::string assetsDir = std::filesystem::exists(packagedAssets / "ore_vein_gold.dmesh")
        ? packagedAssets.string()
        : DEPTHS_ASSETS_DIR;
    DepthsApp app(assetsDir);
    app.Run();
    return 0;
}
