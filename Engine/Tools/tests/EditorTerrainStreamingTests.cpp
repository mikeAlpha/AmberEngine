#include "../LevelEditorLayer.h"

#include "Core/Application.h"
#include "Physics/TerrainColliderComponent.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

static std::vector<unsigned char> Pixels()
{
    std::vector<unsigned char> pixels(320 * 180 * 4);
    glReadPixels(0, 0, 320, 180, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    Require(glGetError() == GL_NO_ERROR, "Could not read editor frame");
    return pixels;
}

int main(int argc, char** argv)
{
    if (argc != 2 || !glfwInit())
    {
        std::cerr << "Provide a new scratch project path and a working GLFW environment.\n";
        return 2;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    const fs::path previous = fs::current_path();
    const fs::path project = fs::absolute(argv[1]);
    const fs::path executable = fs::absolute(argv[0]);
    bool created = false;
    try
    {
        Require(fs::create_directory(project), "Scratch project must not already exist");
        created = true;
        fs::create_directory(project / "assets");
        fs::create_directory(project / "scenes");
        Scene scene;
        auto& object = scene.CreateObject("terrain");
        auto& terrain = object.AddComponent<TerrainComponent>();
        terrain.size = 4000;
        terrain.chunks = 20;
        terrain.subdivisions = 32;
        terrain.height = 22;
        terrain.climb = 0;
        terrain.mountains = true;
        terrain.trees = 10;
        terrain.vegetation = 10;
        object.AddComponent<TerrainColliderComponent>();
        std::string error;
        fs::current_path(project.parent_path());
        {
            Application app(320, 180, "Editor terrain streaming test", true);
            for (bool single : {false, true})
            {
                terrain.size = single ? 60 : 4000;
                terrain.chunks = single ? 1 : 20;
                terrain.subdivisions = single ? 8 : 32;
                terrain.mountains = !single;
                terrain.height = single ? 0 : 22;
                Require(scene.SaveToFile((project / "scenes" / "World.dscene").string(), &error),
                        "Could not save editor test scene");
                LevelEditorLayer editor(&app, project.filename().string(), executable);
                editor.OnAttach();
                bool visible = false;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
                while (!visible && std::chrono::steady_clock::now() < deadline)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    editor.OnUpdate(0);
                    const auto frame = Pixels();
                    size_t green = 0;
                    for (size_t i = 0; i < frame.size(); i += 4)
                        if (frame[i + 1] > frame[i] * 1.1f &&
                            frame[i + 1] > frame[i + 2] * 1.1f)
                            ++green;
                    visible = green > 100;
                }
                Require(visible, single ? "Editor did not render single-chunk terrain"
                                        : "Editor did not render streamed terrain");
                editor.OnDetach();
            }
        }
        fs::current_path(previous);
        fs::remove(project / "scenes" / "World.dscene");
        fs::remove(project / "scenes");
        fs::remove(project / "assets");
        fs::remove(project);
        std::cout << "Editor terrain streaming tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        fs::current_path(previous);
        if (created)
        {
            fs::remove(project / "scenes" / "World.dscene");
            fs::remove(project / "scenes");
            fs::remove(project / "assets");
            fs::remove(project);
        }
        std::cerr << "Editor terrain streaming tests failed: " << exception.what() << '\n';
        return 1;
    }
}
