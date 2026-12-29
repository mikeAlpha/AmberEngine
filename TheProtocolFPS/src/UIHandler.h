#pragma once

#include "InputManager.h"

#include <vector>

class PlayerController;
namespace Protocol
{
    class PerformanceMonitor;
    class SectorPopulation;
    struct Soldier;
}

class UIHandler
{
public:
    enum class Modal { None, Pause, Inventory, Death, Victory };
    enum class Action { None, Restart, Quit };

    explicit UIHandler(PlayerController& player) : m_Player(player) {}
    void SetModal(Modal modal);
    void HandleInput(const InputManager::Frame& input);
    Action Render(const Protocol::PerformanceMonitor& performance,
                  const std::vector<Protocol::Soldier>& soldiers, bool terrainLoading,
                  const Protocol::SectorPopulation* sectors, bool debug);
    bool Paused() const { return m_Modal == Modal::Pause; }
    bool HasModal() const { return m_Modal != Modal::None; }

private:
    void RenderInventory();
    PlayerController& m_Player;
    Modal m_Modal = Modal::None;
};
