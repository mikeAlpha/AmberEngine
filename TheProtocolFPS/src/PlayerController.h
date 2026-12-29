#pragma once

#include "InputManager.h"
#include "Inventory.h"
#include "ProtocolAI.h"
#include "ProtocolFeedback.h"

#include <functional>
#include <string>
#include <vector>

class PlayerController
{
public:
    explicit PlayerController(std::vector<WeaponDefinition> loadout = DefaultWeaponLoadout());
    struct Impact
    {
        glm::vec3 position{0};
        bool soldier = false;
        float time = 0;
    };

    void Reset(const glm::vec3& spawn);
    glm::vec3 Forward() const;
    void UpdateEffects(float dt, bool active, bool aiming);
    void ApplyDamage(int damage);
    const Inventory& GetInventory() const { return m_Inventory; }
    const WeaponItem& EquippedWeapon() const;
    WeaponItem* WeaponAt(size_t index) { return m_Inventory.WeaponAt(index); }
    void BindWeapon(size_t index, DMeshModel& model, Shader& shader);
    void UnbindWeapons();
    void AddItem(std::unique_ptr<InventoryItem> item);
    bool SelectWeapon(size_t index);
    void CycleWeapons(float scroll);
    void Update(float dt, Protocol::Noise& noise, const InputManager::PlayerInput& input,
                const Protocol::TerrainSurface& terrain, const std::vector<Protocol::Obstacle>& obstacles,
                std::vector<Protocol::Soldier>& soldiers,
                const std::function<bool(const glm::vec3&)>& terrainLoadedAt);

    glm::vec3 m_Player{0};
    float m_ReloadTimer = 0;
    float m_NoiseNotice = 0;
    float m_PlayerMuzzleFlash = 0;
    float m_AimBlend = 0.0f;
    float m_EyeHeight = 1.6f;
    Protocol::PlayerFeedback m_Feedback;
    std::string m_NoiseLabel;
    int m_Health = 100;
    int m_Reserve = 36;
    bool m_Crouched = false;
    bool m_BlockFireUntilReleased = false;
    std::vector<Impact> m_Impacts;

private:
    float m_PlayerVerticalVelocity = 0;
    float m_Yaw = -90.0f;
    float m_Pitch = 0;
    float m_NoiseTimer = 0;
    float m_FireCooldown = 0;
    float m_ScrollRemainder = 0;
    bool m_WeaponsBound = false;
    std::vector<WeaponDefinition> m_Loadout;
    Inventory m_Inventory;
    WeaponItem& MutableEquippedWeapon();
    void PlayIdle(float fade);
    void Fire(Protocol::Noise& noise, const Protocol::TerrainSurface& terrain,
              const std::vector<Protocol::Obstacle>& obstacles, std::vector<Protocol::Soldier>& soldiers);
};
