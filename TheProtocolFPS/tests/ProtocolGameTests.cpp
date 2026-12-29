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
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

static void Require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class TestInventoryItem : public InventoryItem
{
public:
    const std::string& Name() const override { return m_Name; }
private:
    std::string m_Name = "Test item";
};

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

static bool RenderMenu(TheProtocolFPSLayer& layer, bool* inventory = nullptr, std::string* text = nullptr)
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    if (text)
        ImGui::LogToBuffer();
    layer.OnImGuiRender();
    const ImGuiWindow* menu = ImGui::FindWindowByName("Encounter");
    const bool active = menu && menu->Active;
    if (inventory)
    {
        const ImGuiWindow* window = ImGui::FindWindowByName("Inventory");
        *inventory = window && window->Active;
    }
    if (text)
    {
        *text = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
    }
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

static void TestDifferentWeaponModels(Application& app, const std::filesystem::path& dataRoot)
{
    auto loadout = DefaultWeaponLoadout();
    loadout[1].name = "Test weapon";
    loadout[1].assetPath = "greybox_cube.dmesh";
    loadout[1].hipOffset = {0.25f, -0.2f, -2.0f};
    loadout[1].aimOffset = loadout[1].hipOffset;
    loadout[1].scale = {0.5f, 0.5f, 0.5f};
    TheProtocolFPSLayer layer(&app, dataRoot, "TheProtocolFPS.dscene", loadout);
    layer.OnAttach();
    Require(layer.IsReady(), "Could not load a second weapon model");
    const auto& inventory = layer.GetPlayer().GetInventory();
    const WeaponItem* first = inventory.WeaponAt(0);
    const WeaponItem* second = inventory.WeaponAt(1);
    Require(first && second && &first->Object() != &second->Object(),
            "Weapons do not have separate scene objects");
    const auto* firstRender = first->Object().GetComponent<RenderComponent>();
    const auto* secondRender = second->Object().GetComponent<RenderComponent>();
    Require(firstRender && secondRender && firstRender->DMeshPtr && secondRender->DMeshPtr &&
            firstRender->DMeshPtr != secondRender->DMeshPtr &&
            firstRender->AnimatorPtr == &first->Animator() &&
            secondRender->AnimatorPtr == &second->Animator() &&
            first->Animator().GetModel() == firstRender->DMeshPtr &&
            second->Animator().GetModel() == secondRender->DMeshPtr,
            "Distinct weapon models were not bound to their own scene objects and animators");
    Require(first->Object().Visible && !second->Object().Visible, "Initial weapon visibility is incorrect");

    Input::ResetAll();
    layer.OnUpdate(0);
    const auto firstFrame = Pixels();
    Input::BeginFrame();
    Input::AddScroll(-1);
    layer.OnUpdate(0);
    Require(!first->Object().Visible && second->Object().Visible &&
            &layer.GetPlayer().EquippedWeapon() == second,
            "Switching did not select the second scene object");
    const auto secondFrame = Pixels();
    size_t changed = 0;
    for (size_t i = 0; i < firstFrame.size(); ++i)
        changed += firstFrame[i] != secondFrame[i];
    Require(changed > 100, "Switching to a different weapon model did not change the rendered frame");
    Input::BeginFrame();
    Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, true);
    layer.OnUpdate(0);
    Require(second->Ammo() == 11 && layer.GetPlayer().m_NoiseLabel == "gunfire",
            "The selected non-animated weapon did not fire");
    Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, false);
    Input::BeginFrame();
    Input::AddScroll(1);
    layer.OnUpdate(0);
    Require(first->Object().Visible && !second->Object().Visible &&
            &layer.GetPlayer().EquippedWeapon() == first && first->Ammo() == 12,
            "Switching back did not restore the first weapon scene object");

    const DMeshModel* firstModel = firstRender->DMeshPtr;
    const DMeshModel* secondModel = secondRender->DMeshPtr;
    Input::BeginFrame();
    Input::SetKey(GLFW_KEY_ESCAPE, true);
    layer.OnUpdate(0);
    Require(RenderMenu(layer), "Could not pause the different-model encounter");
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
    first = inventory.WeaponAt(0);
    second = inventory.WeaponAt(1);
    firstRender = first->Object().GetComponent<RenderComponent>();
    secondRender = second->Object().GetComponent<RenderComponent>();
    Require(firstRender && secondRender && firstRender->DMeshPtr == firstModel &&
            secondRender->DMeshPtr == secondModel && first->Object().Visible &&
            !second->Object().Visible && first->Ammo() == 12 && second->Ammo() == 12,
            "Restart did not restore the different weapon models and state");
    layer.OnDetach();
    Require(!first->Animator().GetModel() && !second->Animator().GetModel() &&
            !firstRender->DMeshPtr && !secondRender->DMeshPtr,
            "Weapon objects retained model pointers after detach");
    Input::ResetAll();
}

static void TestMissingWeaponModel(Application& app, const std::filesystem::path& dataRoot)
{
    auto loadout = DefaultWeaponLoadout();
    loadout[1].assetPath = "missing-weapon-model.dmesh";
    TheProtocolFPSLayer layer(&app, dataRoot, "TheProtocolFPS.dscene", loadout);
    layer.OnAttach();
    Require(!layer.IsReady(), "Missing weapon model did not fail initialization");
    layer.OnDetach();
}

int main(int argc, char** argv)
{
    if (argc != 2 && !(argc == 3 && std::string(argv[2]) == "--inventory-only"))
    {
        std::cerr << "Usage: ProtocolGameTests <project data directory> [--inventory-only]\n";
        return 2;
    }
    const bool inventoryOnly = argc == 3;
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
        if (inventoryOnly)
        {
            const auto& inventory = layer.GetPlayer().GetInventory();
            const WeaponItem* first = inventory.WeaponAt(0);
            const WeaponItem* second = inventory.WeaponAt(1);
            Require(first && second && &first->Object() != &second->Object() &&
                    first->Animator().GetModel() && first->Animator().GetModel() == second->Animator().GetModel() &&
                    &first->Animator() != &second->Animator(),
                    "Identical weapons should have distinct scene objects and animators with a shared model");
            const auto* render = first->Object().GetComponent<RenderComponent>();
            Require(render && render->DMeshPtr && render->ShaderPtr, "First weapon model is not bound");
            PlayerController animatedPlayer;
            animatedPlayer.BindWeapon(0, *render->DMeshPtr, *render->ShaderPtr);
            animatedPlayer.BindWeapon(1, *render->DMeshPtr, *render->ShaderPtr);
            animatedPlayer.UpdateEffects(0.1f, true, false);
            const float firstTime = animatedPlayer.GetInventory().WeaponAt(0)->Animator().GetCurrentTime();
            Require(firstTime > 0 && animatedPlayer.SelectWeapon(1), "First weapon animation did not advance");
            animatedPlayer.UpdateEffects(0.1f, true, false);
            Require(animatedPlayer.GetInventory().WeaponAt(0)->Animator().GetCurrentTime() == firstTime &&
                    animatedPlayer.GetInventory().WeaponAt(1)->Animator().GetCurrentTime() > 0,
                    "Weapon animators did not update independently");
            animatedPlayer.UnbindWeapons();
            PlayerController player;
            player.Reset(glm::vec3(0));
            player.UpdateEffects(0.2f, true, true);
            Require(player.m_AimBlend > 0.8f, "Player aiming did not interpolate");
            Protocol::Noise noise;
            Protocol::TerrainSurface terrain;
            std::vector<Protocol::Obstacle> obstacles;
            std::vector<Protocol::Soldier> soldiers;
            InputManager::PlayerInput input;
            const auto loaded = [](const glm::vec3&) { return true; };
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            input.fire = true;
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            input.fire = false;
            input.reload = true;
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            input.reload = false;
            player.Update(1.5f, noise, input, terrain, obstacles, soldiers, loaded);
            Require(player.EquippedWeapon().Ammo() == 12 && player.m_Reserve == 35, "Player reload did not complete");
            player.AddItem(std::make_unique<TestInventoryItem>());
            Require(player.GetInventory().ItemCount() == 3 && player.GetInventory().WeaponCount() == 2,
                    "Inventory did not retain a non-weapon item separately");
            Inventory mixed;
            mixed.Add(std::make_unique<TestInventoryItem>());
            mixed.Add(std::make_unique<WeaponItem>(WeaponDefinition{"Rifle", "greybox_cube.dmesh", 12}));
            Require(mixed.WeaponCount() == 1 && mixed.WeaponAt(0) &&
                    mixed.SelectWeapon(0) && !mixed.SelectWeapon(1),
                    "Weapon slots included a non-weapon item");
            input.fire = true;
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            input.fire = false;
            input.reload = true;
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            Require(player.SelectWeapon(0) && player.m_ReloadTimer > 0,
                    "Selecting the equipped weapon cancelled its reload");
            Require(player.m_ReloadTimer > 0 && player.SelectWeapon(1),
                    "Could not switch weapons during reload");
            Require(player.m_ReloadTimer == 0 && player.EquippedWeapon().Ammo() == 12 &&
                    player.m_Reserve == 35, "Switching did not cancel reload and preserve the shared reserve");
            input.reload = false;
            player.Update(2, noise, input, terrain, obstacles, soldiers, loaded);
            input.fire = true;
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            input.fire = false;
            input.reload = true;
            player.Update(0, noise, input, terrain, obstacles, soldiers, loaded);
            input.reload = false;
            player.Update(1.5f, noise, input, terrain, obstacles, soldiers, loaded);
            Require(player.EquippedWeapon().Ammo() == 12 && player.m_Reserve == 34,
                    "Second weapon did not reload from the shared reserve");
            Require(player.SelectWeapon(0) && player.EquippedWeapon().Ammo() == 11 &&
                    player.m_Reserve == 34, "Weapon magazines were not preserved independently");
            Require(!player.SelectWeapon(2) && player.GetInventory().SelectedWeaponIndex() == 0,
                    "Invalid selection changed the equipped weapon");
            player.CycleWeapons(0.5f);
            Require(player.GetInventory().SelectedWeaponIndex() == 0, "Partial scroll switched too early");
            player.CycleWeapons(0.5f);
            Require(player.GetInventory().SelectedWeaponIndex() == 1, "Scroll did not switch weapons");
            player.CycleWeapons(-1.0f);
            Require(player.GetInventory().SelectedWeaponIndex() == 0, "Reverse scroll did not switch back");
            player.Reset(glm::vec3(0));
            Require(player.GetInventory().WeaponCount() == 2 &&
                    player.GetInventory().SelectedWeaponIndex() == 0 &&
                    player.EquippedWeapon().Ammo() == 12 && player.m_Reserve == 36,
                    "Restart did not restore the starting weapons");
        }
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
        if (inventoryOnly)
        {
            glfwSetWindowSize(app.GetWindow().GetNativeWindow(), 1280, 720);
            glfwPollEvents();
        }
        if (!inventoryOnly)
        {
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
        }

        Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, false);
        Input::SetKey(GLFW_KEY_ESCAPE, true);
        layer.OnUpdate(0);
        Require(RenderMenu(layer), "Pause menu did not open");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_I, true);
        Input::AddScroll(1);
        layer.OnUpdate(0);
        bool inventory = false;
        Require(RenderMenu(layer, &inventory) && !inventory,
                "Inventory should not replace the pause menu");
        Require(layer.GetPlayer().GetInventory().SelectedWeaponIndex() == 0,
                "Scroll changed weapons while paused");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_I, false);
        Input::SetKey(GLFW_KEY_ESCAPE, false);
        Input::SetKey(GLFW_KEY_ESCAPE, true);
        layer.OnUpdate(0);
        Require(!RenderMenu(layer), "Pause menu did not close");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_ESCAPE, false);

        if (inventoryOnly)
        {
            layer.OnUpdate(0);
            const int ammoBeforeFire = layer.GetPlayer().EquippedWeapon().Ammo();
            Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, true);
            layer.OnUpdate(0);
            Require(layer.GetPlayer().EquippedWeapon().Ammo() == ammoBeforeFire - 1,
                    "Player did not fire after leaving pause");
            Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, false);
            layer.OnUpdate(0);
        }
        Input::SetKey(GLFW_KEY_I, true);
        layer.OnUpdate(0);
        const auto beforeInventory = Pixels();
        std::string inventoryText;
        Require(!RenderMenu(layer, &inventory, &inventoryText) && inventory,
                "Inventory did not open");
        Require(Pixels() != beforeInventory, "Inventory did not render over the game");
        Require(glfwGetInputMode(app.GetWindow().GetNativeWindow(), GLFW_CURSOR) == GLFW_CURSOR_NORMAL,
                "Opening inventory did not release the cursor");
        Require(inventoryText.find("INVENTORY") != std::string::npos &&
                inventoryText.find("Rifle ammunition  " + std::to_string(layer.GetPlayer().EquippedWeapon().Ammo()) + " / 36") != std::string::npos &&
                inventoryText.find("WEAPONS") != std::string::npos &&
                inventoryText.find("COLLECTABLES") != std::string::npos &&
                inventoryText.find("THROWABLES") != std::string::npos &&
                inventoryText.find("CONSUMABLES") != std::string::npos &&
                inventoryText.find("PICK UP ITEMS") != std::string::npos,
                "Inventory did not display current player information");

        if (inventoryOnly)
        {
            ImGuiWindow* slots = nullptr;
            for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
                if (std::strstr(window->Name, "InventorySlots"))
                    slots = window;
            Require(slots && slots->Active, "Weapon slots window was not found");
            const float gap = ImGui::GetStyle().ItemSpacing.x;
            const float width = (slots->WorkRect.GetWidth() - gap * 2) / 3;
            const float y = slots->WorkRect.Min.y + ImGui::GetFontSize() * 1.25f +
                            ImGui::GetStyle().ItemSpacing.y + 25;
            const auto clickWeapon = [&](float x) {
                ImGui::GetIO().AddMousePosEvent(x, y);
                RenderMenu(layer);
                ImGui::GetIO().AddMouseButtonEvent(0, true);
                RenderMenu(layer);
                ImGui::GetIO().AddMouseButtonEvent(0, false);
                RenderMenu(layer);
            };
            clickWeapon(slots->WorkRect.Min.x + width * 1.5f + gap);
            Require(layer.GetPlayer().GetInventory().SelectedWeaponIndex() == 1 &&
                    layer.GetPlayer().EquippedWeapon().Ammo() == 12,
                    "Clicking the second weapon did not equip it");
            Input::BeginFrame();
            Input::AddScroll(1);
            layer.OnUpdate(0);
            Require(layer.GetPlayer().GetInventory().SelectedWeaponIndex() == 1,
                    "Scrolling the inventory changed the weapon");
            clickWeapon(slots->WorkRect.Min.x + width * 0.5f);
            Require(layer.GetPlayer().GetInventory().SelectedWeaponIndex() == 0 &&
                    layer.GetPlayer().EquippedWeapon().Ammo() == 11,
                    "Clicking the first weapon did not restore its magazine");
            Input::BeginFrame();
        }

        const glm::vec3 inventoryPosition = layer.GetPlayer().m_Player;
        const glm::vec3 inventoryForward = layer.GetPlayer().Forward();
        const int inventoryAmmo = layer.GetPlayer().EquippedWeapon().Ammo();
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_I, false);
        Input::SetKey(GLFW_KEY_W, true);
        Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, true);
        Input::AddMouseDelta(100, 30);
        layer.OnUpdate(0.25f);
        Require(layer.GetPlayer().m_Player == inventoryPosition &&
                layer.GetPlayer().Forward() == inventoryForward &&
                layer.GetPlayer().EquippedWeapon().Ammo() == inventoryAmmo,
                "Inventory did not block player movement, look, or fire");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_W, false);
        Input::SetKey(GLFW_KEY_I, true);
        layer.OnUpdate(0.3f);
        Require(!RenderMenu(layer, &inventory) && !inventory &&
                layer.GetPlayer().EquippedWeapon().Ammo() == inventoryAmmo,
                "Closing inventory fired a held mouse button");
        Require(glfwGetInputMode(app.GetWindow().GetNativeWindow(), GLFW_CURSOR) == GLFW_CURSOR_DISABLED,
                "Closing inventory did not recapture the cursor");
        if (inventoryOnly)
        {
            Input::BeginFrame();
            Input::AddScroll(-1);
            layer.OnUpdate(0);
            Require(layer.GetPlayer().GetInventory().SelectedWeaponIndex() == 1 &&
                    layer.GetPlayer().EquippedWeapon().Ammo() == 12, "Mouse wheel did not select second weapon");
            std::string hud;
            RenderMenu(layer, nullptr, &hud);
            Require(hud.find("Rifle 2: 12 / 36") != std::string::npos,
                    "HUD did not identify the selected weapon");
            Input::BeginFrame();
            Input::AddScroll(1);
            layer.OnUpdate(0);
            Require(layer.GetPlayer().GetInventory().SelectedWeaponIndex() == 0 &&
                    layer.GetPlayer().EquippedWeapon().Ammo() == inventoryAmmo, "Mouse wheel did not select first weapon");
        }
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_I, false);
        Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, false);
        Input::SetKey(GLFW_KEY_I, true);
        layer.OnUpdate(0);
        Require(!RenderMenu(layer, &inventory) && inventory, "Inventory did not reopen");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_I, false);
        Input::SetKey(GLFW_KEY_ESCAPE, true);
        layer.OnUpdate(0);
        Require(!RenderMenu(layer, &inventory) && !inventory,
                "Escape did not close inventory without opening pause");
        Input::BeginFrame();
        Input::SetKey(GLFW_KEY_ESCAPE, false);

        if (inventoryOnly)
        {
            Input::SetKey(GLFW_KEY_I, true);
            layer.OnUpdate(0);
            Require(!RenderMenu(layer, &inventory) && inventory, "Inventory did not reopen for mouse input");
            Input::BeginFrame();
            Input::SetKey(GLFW_KEY_I, false);
            Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, true);
            ImGui::GetIO().AddMousePosEvent(1170, 22);
            RenderMenu(layer);
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            RenderMenu(layer);
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            RenderMenu(layer);
            layer.OnUpdate(0.3f);
            Require(!RenderMenu(layer, &inventory) && !inventory &&
                    layer.GetPlayer().EquippedWeapon().Ammo() == inventoryAmmo,
                    "Close button did not close inventory safely");
            Input::SetMouseButton(GLFW_MOUSE_BUTTON_LEFT, false);
        }

        const glm::vec3 positionBeforeMoving = layer.GetPlayer().m_Player;
        Input::SetKey(GLFW_KEY_W, true);
        layer.OnUpdate(1.5f);
        Input::SetKey(GLFW_KEY_W, false);
        Require(layer.GetPlayer().m_Player != positionBeforeMoving, "Player did not move after closing inventory");
        auto beforeOverlay = Pixels();
        bool menu = RenderMenu(layer);
        bool sawDamageOverlay = !menu && HasRedOverlay(beforeOverlay, Pixels());
        bool died = false;
        bool inventoryDuringCombat = false;
        for (int i = 0; i < 30 && !died; ++i)
        {
            layer.OnUpdate(2.1f);
            beforeOverlay = Pixels();
            died = RenderMenu(layer);
            if (!died && HasRedOverlay(beforeOverlay, Pixels()))
                sawDamageOverlay = true;
            if (!died && sawDamageOverlay && !inventoryDuringCombat)
            {
                Input::BeginFrame();
                Input::SetKey(GLFW_KEY_I, true);
                layer.OnUpdate(0);
                Require(!RenderMenu(layer, &inventory) && inventory,
                        "Could not open inventory during combat");
                Input::BeginFrame();
                Input::SetKey(GLFW_KEY_I, false);
                inventoryDuringCombat = true;
            }
        }
        Require(sawDamageOverlay, "Enemy damage did not render a red screen overlay");
        Require(inventoryDuringCombat && died,
                "Enemies stopped attacking or death did not replace the inventory");
        if (inventoryOnly)
        {
            Input::BeginFrame();
            Input::SetKey(GLFW_KEY_ENTER, true);
            layer.OnUpdate(0);
            Require(!RenderMenu(layer, &inventory) && !inventory,
                    "Restart did not close the death menu");
            layer.OnDetach();
            Input::ResetAll();
            glfwSetWindowSize(app.GetWindow().GetNativeWindow(), 320, 180);
            glfwPollEvents();
            TestDifferentWeaponModels(app, std::filesystem::path(argv[1]));
            TestMissingWeaponModel(app, std::filesystem::path(argv[1]));
            std::cout << "Protocol inventory tests passed.\n";
            return 0;
        }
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
