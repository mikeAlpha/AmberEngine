#include "Core/Application.h"
#include "LevelEditorLayer.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

class LevelEditorApplication : public Application
{
public:
    LevelEditorApplication(const std::string& projectName, const std::filesystem::path& executablePath)
        : Application(1440, 900, "AmberEngine Level Editor", true)
    {
        PushLayer(std::make_unique<LevelEditorLayer>(this, projectName, executablePath));
    }
};

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: LevelEditor <project_name>\n";
        return 2;
    }

    LevelEditorApplication app(argv[1], std::filesystem::path(argv[0]));
    app.Run();
    return 0;
}
