#include "../src/TheProtocolFPSLayer.h"
#include "Core/Application.h"
#include "Core/Input.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <filesystem>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

static void Require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

static std::vector<unsigned char> Pixels()
{
    std::vector<unsigned char> pixels(320 * 180 * 4);
    glReadPixels(0, 0, 320, 180, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    Require(glGetError() == GL_NO_ERROR, "Could not read the game frame");
    return pixels;
}

struct WeaponCoverage
{
    size_t count = 0;
    int minX = 320;
    int maxX = -1;
    int minY = 180;
    int maxY = -1;
};

static WeaponCoverage ViewmodelCoverage()
{
    std::vector<float> depth(320 * 180);
    glReadPixels(0, 0, 320, 180, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    Require(glGetError() == GL_NO_ERROR, "Could not read the viewmodel depth");
    WeaponCoverage coverage;
    for (int y = 0; y < 180; ++y)
        for (int x = 0; x < 320; ++x)
            if (depth[y * 320 + x] < 1.0f)
            {
                ++coverage.count;
                coverage.minX = std::min(coverage.minX, x);
                coverage.maxX = std::max(coverage.maxX, x);
                coverage.minY = std::min(coverage.minY, y);
                coverage.maxY = std::max(coverage.maxY, y);
            }
    return coverage;
}

static bool RenderMenu(TheProtocolFPSLayer& layer)
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    layer.OnImGuiRender();
    const ImGuiWindow* menu = ImGui::FindWindowByName("Encounter");
    const bool active = menu && menu->Active;
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    return active;
}

static bool HasRedOverlay(const std::vector<unsigned char>& before,
                          const std::vector<unsigned char>& after)
{
    size_t tinted = 0;
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 100; ++x)
        {
            const size_t i = static_cast<size_t>(y * 320 + x) * 4;
            if (after[i] > before[i] + 10 && after[i + 1] + 5 < before[i + 1])
                ++tinted;
        }
    return tinted > 100;
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: ProtocolGameTests <project data directory>\n";
        return 2;
    }
    if (!glfwInit())
    {
        std::cerr << "Could not initialize GLFW.\n";
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    try
    {
        Application app(320, 180, "Protocol game test", true);
        TheProtocolFPSLayer layer(&app, std::filesystem::path(argv[1]));
        layer.OnAttach();
        Require(layer.IsReady(), "Could not initialize the game layer");
        Input::ResetAll();
        layer.OnUpdate(0);
        std::this_thread::sleep_for(std::chrono::milliseconds(550));
        layer.OnUpdate(0);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGui::LogToBuffer();
        layer.OnImGuiRender();
        const std::string hudText = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        Require(hudText.find("FPS: ") != std::string::npos &&
                hudText.find("CPU (game): ") != std::string::npos &&
                hudText.find("FPS: --") == std::string::npos &&
                hudText.find("CPU (game): --") == std::string::npos &&
                hudText.find("CPU (game): unavailable") == std::string::npos &&
                hudText.find('%', hudText.find("CPU (game): ")) != std::string::npos,
                "Game HUD did not display live FPS and CPU readings");
        layer.OnUpdate(0);
        const auto initial = Pixels();
        const auto hip = ViewmodelCoverage();
        Require(hip.count > 700 && hip.minX > 160 && hip.maxX - hip.minX > 40 &&
                hip.maxY - hip.minY > 30, "Hip-fire weapon is too small, flat, or misplaced");
        Input::SetMouseButton(GLFW_MOUSE_BUTTON_RIGHT, true);
        layer.OnUpdate(0);
        const auto aimed = ViewmodelCoverage();
        Require(aimed.count > 500 && aimed.minX < 160 && aimed.maxX > 160 &&
                aimed.maxY - aimed.minY > 30, "Aimed weapon is too small or not centered");
        Input::SetMouseButton(GLFW_MOUSE_BUTTON_RIGHT, false);
        layer.OnUpdate(0);
        Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, true);
        layer.OnUpdate(0);
        const auto fired = Pixels();
        size_t changed = 0;
        for (size_t i = 0; i < initial.size(); ++i)
            changed += initial[i] != fired[i];
        Require(changed > 100, "Firing did not render visible feedback");
        size_t muzzlePixels = 0;
        for (int y = 0; y < 90; ++y)
            for (int x = 160; x < 280; ++x)
            {
                const size_t i = static_cast<size_t>(y * 320 + x) * 4;
                if (fired[i] > 100 && fired[i] > fired[i + 1] * 1.3f &&
                    fired[i + 1] > fired[i + 2] * 1.2f &&
                    fired[i] > initial[i] + 30)
                    ++muzzlePixels;
            }
        Require(muzzlePixels > 10, "Firing did not render the weapon muzzle flash");
        size_t redHitPixels = 0;
        for (int y = 75; y < 105; ++y)
            for (int x = 145; x < 175; ++x)
            {
                const size_t i = static_cast<size_t>(y * 320 + x) * 4;
                if (fired[i] > 120 && fired[i] > fired[i + 1] * 1.5f &&
                    fired[i] > initial[i] + 30)
                    ++redHitPixels;
            }
        Require(redHitPixels > 0, "A hit on a soldier did not render red feedback");

        Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, false);
        Input::SetKey(GLFW_KEY_ESCAPE, true);
        layer.OnUpdate(0);
        Require(RenderMenu(layer), "Pause menu did not open");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_ESCAPE, false);
        Input::SetKey(GLFW_KEY_ESCAPE, true);
        layer.OnUpdate(0);
        Require(!RenderMenu(layer), "Pause menu did not close");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_ESCAPE, false);

        Input::SetKey(GLFW_KEY_W, true);
        layer.OnUpdate(1.5f);
        Input::SetKey(GLFW_KEY_W, false);
        auto beforeOverlay = Pixels();
        bool menu = RenderMenu(layer);
        bool sawDamageOverlay = !menu && HasRedOverlay(beforeOverlay, Pixels());
        bool died = false;
        for (int i = 0; i < 30 && !died; ++i)
        {
            layer.OnUpdate(2.1f);
            beforeOverlay = Pixels();
            died = RenderMenu(layer);
            if (!died && HasRedOverlay(beforeOverlay, Pixels()))
                sawDamageOverlay = true;
        }
        Require(sawDamageOverlay, "Enemy damage did not render a red screen overlay");
        Require(died, "Enemy fire did not open the death menu");
        layer.OnUpdate(0);
        const auto deathStart = Pixels();
        layer.OnUpdate(0.55f);
        Require(Pixels() != deathStart, "Death camera did not fall");
        Input::SetKey(GLFW_KEY_ENTER, true);
        layer.OnUpdate(0);
        Require(!RenderMenu(layer), "Enter did not restart the encounter");
        layer.OnUpdate(0);
        Require(Pixels() == initial, "Restart did not restore the initial game frame");

        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_ENTER, false);
        Input::SetKey(GLFW_KEY_W, true);
        layer.OnUpdate(0.5f);
        Input::SetKey(GLFW_KEY_W, false);
        Input::SetKey(GLFW_KEY_ESCAPE, true);
        layer.OnUpdate(0);
        Require(RenderMenu(layer), "Pause menu did not reopen");
        RenderMenu(layer);
        const ImGuiWindow* pause = ImGui::FindWindowByName("Encounter");
        const ImGuiStyle& style = ImGui::GetStyle();
        const float buttonHeight = ImGui::GetFontSize() + style.FramePadding.y * 2;
        const ImVec2 restartPoint(
            pause->Pos.x + style.WindowPadding.x + 10,
            pause->Pos.y + style.WindowPadding.y + ImGui::GetFontSize() +
                style.ItemSpacing.y + buttonHeight + style.ItemSpacing.y + buttonHeight * 0.5f);
        ImGui::GetIO().AddMousePosEvent(restartPoint.x, restartPoint.y);
        RenderMenu(layer);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        RenderMenu(layer);
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        RenderMenu(layer);
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_ESCAPE, false);
        layer.OnUpdate(0);
        Require(!RenderMenu(layer), "Pause-menu restart button did not restart the encounter");
        layer.OnUpdate(0);
        Require(Pixels() == initial, "Pause-menu restart did not restore the initial game frame");
        layer.OnDetach();
        TheProtocolFPSLayer terrainLayer(&app, std::filesystem::path(argv[1]), "TerrainTest.dscene");
        terrainLayer.OnAttach();
        Require(terrainLayer.IsReady(), "Could not initialize the terrain test scene");
        for (int i = 0; i < 20; ++i)
            terrainLayer.OnUpdate(0.1f);
        Require(glGetError() == GL_NO_ERROR, "Terrain scene rendering failed");
        const auto terrainPixels = Pixels();
        size_t greenPixels = 0;
        for (size_t i = 0; i < terrainPixels.size(); i += 4)
            if (terrainPixels[i + 1] > terrainPixels[i] * 1.1f &&
                terrainPixels[i + 1] > terrainPixels[i + 2] * 1.1f)
                ++greenPixels;
        Require(greenPixels > 100, "Terrain and vegetation were not visible in the rendered scene");
        terrainLayer.OnDetach();
        TheProtocolFPSLayer mountainLayer(&app, std::filesystem::path(argv[1]), "MountainTest.dscene");
        mountainLayer.OnAttach();
        Require(mountainLayer.IsReady(), "Could not initialize the mountain scene");
        for (int i = 0; i < 20; ++i)
            mountainLayer.OnUpdate(0.1f);
        Require(glGetError() == GL_NO_ERROR && Pixels() != terrainPixels,
                "Mountain scene did not render");
        mountainLayer.OnDetach();
        TheProtocolFPSLayer largeLayer(&app, std::filesystem::path(argv[1]), "World4000.dscene");
        largeLayer.OnAttach();
        Require(largeLayer.IsReady(), "Could not initialize the large terrain scene");
        largeLayer.OnUpdate(0);
        const auto loadingFrame = Pixels();
        bool terrainVisible = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!terrainVisible && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            largeLayer.OnUpdate(0);
            Require(largeLayer.IsReady(), "Large terrain streaming failed");
            const auto frame = Pixels();
            size_t changedPixels = 0;
            for (size_t i = 0; i < frame.size(); i += 4)
                if (frame[i] != loadingFrame[i] || frame[i + 1] != loadingFrame[i + 1] ||
                    frame[i + 2] != loadingFrame[i + 2])
                    ++changedPixels;
            terrainVisible = changedPixels > 500;
        }
        Require(terrainVisible && glGetError() == GL_NO_ERROR, "Large terrain did not render");
        const auto navigationDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (!largeLayer.IsNavigationReady() && std::chrono::steady_clock::now() < navigationDeadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            largeLayer.OnUpdate(0);
            Require(largeLayer.IsReady(), "Large terrain navigation failed");
        }
        Require(largeLayer.IsNavigationReady(), "Large terrain navigation did not load");
        const auto enemiesDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while ((largeLayer.ActiveSectorEnemyCount() == 0 || largeLayer.ReadySectorCount() < 4) &&
               std::chrono::steady_clock::now() < enemiesDeadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            largeLayer.OnUpdate(0);
            Require(largeLayer.IsReady(), "Large terrain sector population failed");
        }
        Require(largeLayer.ActiveSectorEnemyCount() > 0, "Streamed sector enemies did not load");
        Require(largeLayer.ReadySectorCount() >= 4, "Nearby sector navigation did not load");
        for (int i = 0; i < 20; ++i)
            largeLayer.OnUpdate(0.1f);
        Require(largeLayer.IsReady() && glGetError() == GL_NO_ERROR,
                "Large terrain gameplay failed after navigation loaded");
        largeLayer.OnDetach();
        Input::ResetAll();
        std::cout << "Protocol game feedback and restart tests passed.\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "Protocol game tests failed: " << error.what() << '\n';
        return 1;
    }
}
