#include "UIHandler.h"

#include "PlayerController.h"
#include "ProtocolPerformance.h"
#include "ProtocolSectors.h"
#include "Platform/Window.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace
{
    void DrawSlots(const char* title, int count)
    {
        ImGui::TextUnformatted(title);
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float width = std::max(20.0f, (ImGui::GetContentRegionAvail().x - gap * (count - 1)) / count);
        const float height = std::max(40.0f, std::min(width * 0.6f, 64.0f));
        ImDrawList* draw = ImGui::GetWindowDrawList();
        for (int i = 0; i < count; ++i)
        {
            if (i) ImGui::SameLine();
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const ImVec2 end(pos.x + width, pos.y + height);
            ImGui::Dummy(ImVec2(width, height));
            draw->AddRectFilled(pos, end, IM_COL32(19, 21, 20, 220));
            draw->AddRect(pos, end, IM_COL32(165, 170, 165, 255));
        }
        ImGui::Spacing();
    }

    void DrawWeapons(PlayerController& player)
    {
        ImGui::TextUnformatted("WEAPONS");
        const Inventory& inventory = player.GetInventory();
        const size_t count = std::max<size_t>(3, inventory.WeaponCount());
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float width = std::max(20.0f, (ImGui::GetContentRegionAvail().x - gap * 2) / 3);
        const float height = std::max(40.0f, std::min(width * 0.6f, 64.0f));
        for (size_t i = 0; i < count; ++i)
        {
            if (i % 3 != 0) ImGui::SameLine();
            const WeaponItem* weapon = inventory.WeaponAt(i);
            if (!weapon)
            {
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                ImGui::Dummy(ImVec2(width, height));
                ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height),
                                                         IM_COL32(19, 21, 20, 220));
                ImGui::GetWindowDrawList()->AddRect(pos, ImVec2(pos.x + width, pos.y + height),
                                                   IM_COL32(165, 170, 165, 255));
                continue;
            }
            const bool equipped = i == inventory.SelectedWeaponIndex();
            ImGui::PushID(static_cast<int>(i));
            ImGui::PushStyleColor(ImGuiCol_Button, equipped
                ? ImVec4(0.25f, 0.37f, 0.24f, 1.0f) : ImVec4(0.08f, 0.09f, 0.08f, 1.0f));
            const std::string label = std::to_string(i + 1) + ". " + weapon->Name() + "\n" +
                std::to_string(weapon->Ammo()) + " / " + std::to_string(weapon->MagazineCapacity()) +
                (equipped ? " *" : "") + "###weapon";
            if (ImGui::Button(label.c_str(), ImVec2(width, height)))
                player.SelectWeapon(i);
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::Spacing();
    }
}

void UIHandler::SetModal(Modal modal)
{
    if (m_Modal == modal)
        return;
    m_Modal = modal;
    if (modal == Modal::None)
        m_Player.m_BlockFireUntilReleased = true;
    Window::ToggleCursor(modal != Modal::None);
}

void UIHandler::HandleInput(const InputManager::Frame& input)
{
    if (m_Modal == Modal::Death || m_Modal == Modal::Victory)
        return;
    if (input.escape)
    {
        SetModal(m_Modal == Modal::None ? Modal::Pause : Modal::None);
    }
    else if (input.inventory && (m_Modal == Modal::None || m_Modal == Modal::Inventory))
    {
        SetModal(m_Modal == Modal::Inventory ? Modal::None : Modal::Inventory);
    }
}

void UIHandler::RenderInventory()
{
    const PlayerController& player = m_Player;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(display, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.94f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.10f, 0.09f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24, 16));
    ImGui::Begin("Inventory", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextUnformatted("THE PROTOCOL");
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), display.x * 0.48f));
    ImGui::TextUnformatted("INVENTORY");
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), display.x - 120.0f));
    if (ImGui::Button("Close [I]"))
        SetModal(Modal::None);
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::Spacing();

    const bool wide = ImGui::GetContentRegionAvail().x >= 600.0f;
    if (wide)
        ImGui::BeginChild("InventoryInfo", ImVec2(ImGui::GetContentRegionAvail().x * 0.56f, 0), false);
    ImGui::SetWindowFontScale(wide ? 3.2f : 2.0f);
    ImGui::TextUnformatted("INVENTORY");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextDisabled("The world remains active while inventory is open.");
    ImGui::Spacing();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.04f, 0.05f, 0.04f, 0.70f));
    ImGui::BeginChild("InfoCard", ImVec2(std::min(370.0f, ImGui::GetContentRegionAvail().x), 105),
                      ImGuiChildFlags_Borders);
    ImGui::TextColored(ImVec4(0.70f, 0.75f, 0.52f, 1.0f), "INFO");
    ImGui::TextWrapped("Select a weapon to equip it. Pickups and item management are not available yet.");
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Spacing();
    if (wide)
        ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - 90.0f));
    ImGui::Text("Health  %d / 100", player.m_Health);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.27f, 0.49f, 0.28f, 1.0f));
    ImGui::ProgressBar(std::clamp(player.m_Health / 100.0f, 0.0f, 1.0f),
                       ImVec2(std::min(250.0f, ImGui::GetContentRegionAvail().x), 0), "");
    ImGui::PopStyleColor();
    ImGui::Text("Rifle ammunition  %d / %d", player.EquippedWeapon().Ammo(), player.m_Reserve);
    if (wide)
    {
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("InventorySlots", ImVec2(0, 0), false);
    }
    else
    {
        ImGui::Spacing();
        ImGui::Separator();
    }
    ImGui::SetWindowFontScale(1.25f);
    DrawWeapons(m_Player);
    DrawSlots("COLLECTABLES", 4);
    DrawSlots("THROWABLES", 3);
    DrawSlots("CONSUMABLES", 5);
    DrawSlots("PICK UP ITEMS", 7);
    ImGui::SetWindowFontScale(1.0f);
    if (wide)
        ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

UIHandler::Action UIHandler::Render(const Protocol::PerformanceMonitor& performance,
                                    const std::vector<Protocol::Soldier>& soldiers,
                                    bool terrainLoading, const Protocol::SectorPopulation* sectors,
                                    bool debug)
{
    const PlayerController& player = m_Player;
    if (player.m_Feedback.hitTime > 0)
    {
        const float strength = player.m_Feedback.hitTime / Protocol::PlayerFeedback::HitDuration;
        const int alpha = static_cast<int>(110.0f * strength);
        ImGui::GetBackgroundDrawList()->AddRectFilled(
            ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(190, 0, 0, alpha));
    }
    if (m_Modal != Modal::Inventory)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.6f);
        ImGui::Begin("HUD", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs);
        ImGui::TextUnformatted("Reach the northern exit.");
        if (terrainLoading)
            ImGui::TextUnformatted("Loading terrain...");
        ImGui::Text("Health %d   Rifle %zu: %d / %d%s", player.m_Health,
                    player.GetInventory().SelectedWeaponIndex() + 1,
                    player.EquippedWeapon().Ammo(), player.m_Reserve,
                    player.m_ReloadTimer > 0 ? "  RELOADING" : "");
        char fpsText[32] = "--";
        char cpuText[32] = "--";
        if (const auto fps = performance.Metrics().Fps())
            std::snprintf(fpsText, sizeof(fpsText), "%.1f", *fps);
        if (const auto cpu = performance.Metrics().CpuPercent())
            std::snprintf(cpuText, sizeof(cpuText), "%.1f%%", *cpu);
        else if (performance.CpuError())
            std::snprintf(cpuText, sizeof(cpuText), "unavailable");
        ImGui::Text("FPS: %s   CPU (game): %s", fpsText, cpuText);
        if (player.m_NoiseNotice > 0)
            ImGui::Text("Noise: %s", player.m_NoiseLabel.c_str());
        for (const auto& soldier : soldiers)
        {
            if (soldier.health > 0 && glm::length(soldier.position - player.m_Player) < 14.0f &&
                (soldier.state == Protocol::State::Investigate ||
                 soldier.state == Protocol::State::Search))
            {
                ImGui::TextUnformatted("Nearby voices: soldiers are searching.");
                break;
            }
        }
        ImGui::TextUnformatted("WASD move | Shift sprint | Ctrl crouch | Mouse aim");
        ImGui::TextUnformatted("LMB fire | RMB aim | R reload | Wheel switch | I inventory | Esc pause");
        ImGui::End();
    }

    const ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    if (!HasModal())
    {
        ImGui::GetForegroundDrawList()->AddLine(ImVec2(center.x - 5, center.y),
            ImVec2(center.x + 5, center.y), IM_COL32_WHITE);
        ImGui::GetForegroundDrawList()->AddLine(ImVec2(center.x, center.y - 5),
            ImVec2(center.x, center.y + 5), IM_COL32_WHITE);
    }
    Action action = Action::None;
    if (m_Modal == Modal::Inventory)
        RenderInventory();
    else if (HasModal())
    {
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.9f);
        ImGui::Begin("Encounter", nullptr, ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        if (m_Modal == Modal::Death)
            ImGui::TextUnformatted("You were eliminated.");
        else if (m_Modal == Modal::Victory)
            ImGui::TextUnformatted("Route reached.");
        else
            ImGui::TextUnformatted("Paused");
        if (m_Modal == Modal::Pause && ImGui::Button("Resume"))
            SetModal(Modal::None);
        if (ImGui::Button("Restart encounter"))
            action = Action::Restart;
        if (m_Modal == Modal::Death || m_Modal == Modal::Victory)
            ImGui::TextUnformatted("Enter also restarts");
        if (ImGui::Button("Quit"))
            action = Action::Quit;
        ImGui::End();
    }
#if defined(AMBER_DEBUG_TOOLS)
    if (debug && !HasModal())
    {
        ImGui::SetNextWindowPos(ImVec2(12, 145), ImGuiCond_FirstUseEver);
        ImGui::Begin("AI debug (F2)", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        if (sectors)
        {
            const auto coordinate = sectors->CoordinateAt(player.m_Player);
            if (coordinate.first >= 0)
            {
                const auto plan = sectors->Plan(coordinate);
                ImGui::Text("Sector %d, %d: %s (%d planned)",
                            coordinate.first, coordinate.second,
                            Protocol::SectorDensityName(plan.density), plan.count);
            }
        }
        for (size_t i = 0; i < soldiers.size(); ++i)
        {
            const auto& s = soldiers[i];
            ImGui::Text("Soldier %zu: %s (%s)", i, Protocol::StateName(s.state), s.source.c_str());
            ImGui::Text("  clue %.1f, %.1f | destination %.1f, %.1f | timer %.1f",
                        s.clue.x, s.clue.z, s.destination.x, s.destination.z, s.stateTime);
        }
        ImGui::End();
    }
#else
    (void)sectors;
    (void)debug;
#endif
    return action;
}
