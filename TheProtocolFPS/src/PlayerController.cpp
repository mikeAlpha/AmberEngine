#include "PlayerController.h"
#include "Core/Math.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
    constexpr float kMuzzleDuration = 0.12f;
    constexpr float kImpactDuration = 0.3f;
}

PlayerController::PlayerController(std::vector<WeaponDefinition> loadout)
    : m_Loadout(std::move(loadout))
{
    if (m_Loadout.empty())
        throw std::invalid_argument("Player loadout must contain at least one weapon.");
    Reset(glm::vec3(0));
}

void PlayerController::Reset(const glm::vec3& spawn)
{
    m_Player = spawn;
    m_PlayerVerticalVelocity = 0;
    m_Yaw = -90;
    m_Pitch = 0;
    m_Health = 100;
    m_WeaponsBound = false;
    m_Inventory.Clear();
    for (const auto& definition : m_Loadout)
        AddItem(std::make_unique<WeaponItem>(definition));
    for (size_t i = 0; i < m_Inventory.WeaponCount(); ++i)
        m_Inventory.WeaponAt(i)->Object().Visible = i == 0;
    m_Reserve = 36;
    m_ScrollRemainder = 0;
    m_NoiseTimer = m_FireCooldown = m_ReloadTimer = 0;
    m_NoiseNotice = 0;
    m_PlayerMuzzleFlash = 0;
    m_Feedback = {};
    m_Impacts.clear();
    m_NoiseLabel.clear();
    m_Crouched = false;
    m_AimBlend = 0.0f;
    m_EyeHeight = 1.6f;
    m_BlockFireUntilReleased = true;
    PlayIdle(0.0f);
}

const WeaponItem& PlayerController::EquippedWeapon() const
{
    const auto* weapon = m_Inventory.WeaponAt(m_Inventory.SelectedWeaponIndex());
    if (!weapon)
        throw std::logic_error("Player has no equipped weapon.");
    return *weapon;
}

void PlayerController::AddItem(std::unique_ptr<InventoryItem> item)
{
    if (auto* weapon = dynamic_cast<WeaponItem*>(item.get()))
    {
        if (m_WeaponsBound && !weapon->Animator().GetModel())
            throw std::invalid_argument("Bind the weapon model before adding it to a running player.");
        weapon->Object().Visible = m_Inventory.WeaponCount() == 0;
    }
    m_Inventory.Add(std::move(item));
}

void PlayerController::BindWeapon(size_t index, DMeshModel& model, Shader& shader)
{
    auto* weapon = m_Inventory.WeaponAt(index);
    if (!weapon)
        throw std::out_of_range("Cannot bind a model to a missing weapon.");
    weapon->BindModel(model, shader);
    m_WeaponsBound = true;
    if (index == m_Inventory.SelectedWeaponIndex())
        PlayIdle(0.0f);
}

void PlayerController::UnbindWeapons()
{
    for (size_t i = 0; i < m_Inventory.WeaponCount(); ++i)
        m_Inventory.WeaponAt(i)->ClearModel();
    m_WeaponsBound = false;
}

WeaponItem& PlayerController::MutableEquippedWeapon()
{
    auto* weapon = m_Inventory.WeaponAt(m_Inventory.SelectedWeaponIndex());
    if (!weapon)
        throw std::logic_error("Player has no equipped weapon.");
    return *weapon;
}

bool PlayerController::SelectWeapon(size_t index)
{
    const size_t previous = m_Inventory.SelectedWeaponIndex();
    if (!m_Inventory.SelectWeapon(index))
        return false;
    if (previous != index)
    {
        m_Inventory.WeaponAt(previous)->Object().Visible = false;
        m_Inventory.WeaponAt(index)->Object().Visible = true;
        m_ReloadTimer = 0;
        m_PlayerMuzzleFlash = 0;
        PlayIdle(0.03f);
    }
    return true;
}

void PlayerController::CycleWeapons(float scroll)
{
    const size_t count = m_Inventory.WeaponCount();
    if (count < 2)
        return;
    m_ScrollRemainder += scroll;
    const float steps = std::trunc(m_ScrollRemainder);
    m_ScrollRemainder -= steps;
    if (steps == 0)
        return;
    const size_t offset = static_cast<size_t>(std::fmod(std::abs(steps), static_cast<float>(count)));
    if (offset == 0)
    {
        // A complete wheel cycle still switches away and cancels a reload.
        SelectWeapon((m_Inventory.SelectedWeaponIndex() + 1) % count);
        SelectWeapon((m_Inventory.SelectedWeaponIndex() + count - 1) % count);
        return;
    }
    const size_t current = m_Inventory.SelectedWeaponIndex();
    SelectWeapon(steps > 0 ? (current + count - offset) % count : (current + offset) % count);
}

void PlayerController::PlayIdle(float fade)
{
    auto& animator = MutableEquippedWeapon().Animator();
    if (animator.HasClip("Weapon_Idle"))
        animator.Play("Weapon_Idle", true, fade);
    else if (animator.HasClip("Idle"))
        animator.Play("Idle", true, fade);
}

void PlayerController::UpdateEffects(float dt, bool active, bool aiming)
{
    m_Feedback.Update(dt);
    m_PlayerMuzzleFlash = std::max(0.0f, m_PlayerMuzzleFlash - dt);
    auto& animator = MutableEquippedWeapon().Animator();
    animator.Update(dt);
    const auto* model = animator.GetModel();
    if (model && model->IsAnimated() && !animator.IsPlaying())
        PlayIdle(0.08f);
    for (auto& impact : m_Impacts)
        impact.time -= dt;
    m_Impacts.erase(std::remove_if(m_Impacts.begin(), m_Impacts.end(),
        [](const Impact& impact) { return impact.time <= 0; }), m_Impacts.end());
    if (active)
    {
        m_AimBlend = Math::SmoothLerp(m_AimBlend, aiming ? 1.0f : 0.0f, 12.0f, dt);
        m_EyeHeight = Math::SmoothLerp(m_EyeHeight, m_Crouched ? 0.95f : 1.6f, 10.0f, dt);
    }
}

void PlayerController::ApplyDamage(int damage)
{
    if (damage > 0)
    {
        m_Health = std::max(0, m_Health - damage);
        m_Feedback.Hit(m_Health <= 0, m_EyeHeight);
    }
}

glm::vec3 PlayerController::Forward() const
{
    const float yaw = glm::radians(m_Yaw);
    const float pitch = glm::radians(m_Pitch);
    return glm::normalize(glm::vec3(std::cos(yaw) * std::cos(pitch),
                                    std::sin(pitch),
                                    std::sin(yaw) * std::cos(pitch)));
}

void PlayerController::Fire(Protocol::Noise& noise, const Protocol::TerrainSurface& terrain,
                            const std::vector<Protocol::Obstacle>& obstacles,
                            std::vector<Protocol::Soldier>& soldiers)
{
    if (m_FireCooldown > 0 || m_ReloadTimer > 0 || !MutableEquippedWeapon().Fire())
        return;
    m_FireCooldown = 0.25f;
    m_PlayerMuzzleFlash = kMuzzleDuration;
    auto& animator = MutableEquippedWeapon().Animator();
    if (animator.HasClip("Weapon_Fire"))
        animator.Play("Weapon_Fire", false, 0.03f);
    else if (animator.HasClip("Fire"))
        animator.Play("Fire", false, 0.03f);
    else if (animator.HasClip("Shoot"))
        animator.Play("Shoot", false, 0.03f);
    noise = {true, m_Player, 25.0f, "gunfire"};
    const glm::vec3 eye = m_Player + glm::vec3(0, m_EyeHeight, 0);
    const glm::vec3 direction = Forward();
    float nearest = 100.0f;
    float blockerDistance;
    const bool hitWall = Protocol::RaycastSight(eye, direction, nearest, obstacles,
                                                terrain.collider, blockerDistance);
    if (hitWall)
        nearest = blockerDistance;
    Protocol::Soldier* hitSoldier = nullptr;
    for (auto& soldier : soldiers)
    {
        if (soldier.health <= 0)
            continue;
        AABB bounds;
        bounds.min = soldier.position + glm::vec3(-0.4f, 0, -0.4f);
        bounds.max = soldier.position + glm::vec3(0.4f, 1.8f, 0.4f);
        float distance = 0;
        if (bounds.IntersectsRay(eye, direction, nearest, distance) && distance < nearest)
        {
            nearest = distance;
            hitSoldier = &soldier;
        }
    }
    if (hitSoldier || hitWall)
    {
        if (m_Impacts.size() >= 16)
            m_Impacts.erase(m_Impacts.begin());
        m_Impacts.push_back({eye + direction * std::max(0.0f, nearest - 0.06f),
                            hitSoldier != nullptr, kImpactDuration});
    }
    if (hitSoldier)
    {
        hitSoldier->health -= 50;
        hitSoldier->hitFlash = 0.3f;
        if (hitSoldier->health > 0 && hitSoldier->state != Protocol::State::Combat)
        {
            hitSoldier->clue = m_Player + glm::vec3(1.5f, 0, -1.5f);
            hitSoldier->source = "damage";
            hitSoldier->state = Protocol::State::Investigate;
            hitSoldier->stateTime = 0;
            hitSoldier->repath = 0;
            hitSoldier->path.clear();
        }
    }
}

void PlayerController::Update(float dt, Protocol::Noise& noise, const InputManager::PlayerInput& input,
                              const Protocol::TerrainSurface& terrain,
                              const std::vector<Protocol::Obstacle>& obstacles,
                              std::vector<Protocol::Soldier>& soldiers,
                              const std::function<bool(const glm::vec3&)>& terrainLoadedAt)
{
    auto& animator = MutableEquippedWeapon().Animator();
    const auto* weaponModel = animator.GetModel();
    m_Yaw += input.mouseDX * 0.10f;
    m_Pitch = std::clamp(m_Pitch + input.mouseDY * 0.10f, -85.0f, 85.0f);
    m_Crouched = input.crouch;
    const bool sprint = !m_Crouched && input.sprint;
    const glm::vec3 forward = glm::normalize(glm::vec3(Forward().x, 0, Forward().z));
    const glm::vec3 right(-forward.z, 0, forward.x);
    glm::vec3 movement(0);
    if (input.forward) movement += forward;
    if (input.backward) movement -= forward;
    if (input.right) movement += right;
    if (input.left) movement -= right;
    if (glm::length(movement) > 0.001f)
    {
        movement = glm::normalize(movement) * (sprint ? 6.0f : m_Crouched ? 1.8f : 3.5f) * dt;
        glm::vec3 next = m_Player + glm::vec3(movement.x, 0, 0);
        if (terrain.terrain && terrainLoadedAt(next))
            Protocol::MoveOnTerrain(m_Player, next, obstacles, terrain);
        else if (!terrain.terrain && Protocol::CanOccupy(next, 0.35f, obstacles)) m_Player.x = next.x;
        next = m_Player + glm::vec3(0, 0, movement.z);
        if (terrain.terrain && terrainLoadedAt(next))
            Protocol::MoveOnTerrain(m_Player, next, obstacles, terrain);
        else if (!terrain.terrain && Protocol::CanOccupy(next, 0.35f, obstacles)) m_Player.z = next.z;
        m_NoiseTimer -= dt;
        if (sprint && m_NoiseTimer <= 0)
        {
            noise = {true, m_Player, 12.0f, "sprinting"};
            m_NoiseTimer = 0.8f;
        }
    }
    Protocol::ApplyGravity(m_Player, m_PlayerVerticalVelocity, dt, terrain);
    m_FireCooldown = std::max(0.0f, m_FireCooldown - dt);
    if (m_ReloadTimer > 0)
    {
        m_ReloadTimer -= dt;
        if (m_ReloadTimer <= 0)
        {
            MutableEquippedWeapon().Reload(m_Reserve);
        }
    }
    if (input.reload && m_ReloadTimer <= 0 &&
        EquippedWeapon().Ammo() < EquippedWeapon().MagazineCapacity() && m_Reserve > 0)
    {
        m_ReloadTimer = 1.5f;
        if (animator.HasClip("Weapon_Reload"))
            animator.Play("Weapon_Reload", false, 0.06f);
        else if (animator.HasClip("Reload"))
            animator.Play("Reload", false, 0.06f);
    }
    if (!input.fire)
        m_BlockFireUntilReleased = false;
    if (!m_BlockFireUntilReleased && input.fire)
        Fire(noise, terrain, obstacles, soldiers);

    if (weaponModel && weaponModel->IsAnimated())
    {
        const std::string& curr = animator.GetCurrentClipName();
        const bool playingAction = animator.IsPlaying() &&
            (curr == "Weapon_Fire" || curr == "Weapon_Reload" || curr == "Fire" || curr == "Reload");
        if (!playingAction)
        {
            const bool moving = glm::length(movement) > 0.001f;
            const char* targetClip = (moving && sprint && animator.HasClip("Weapon_Sprint"))
                ? "Weapon_Sprint"
                : (moving && animator.HasClip("Weapon_Walk"))
                    ? "Weapon_Walk"
                    : (animator.HasClip("Weapon_Idle") ? "Weapon_Idle" : "Idle");
            if (animator.HasClip(targetClip) &&
                (curr != targetClip || !animator.IsPlaying()))
            {
                animator.Play(targetClip, true, 0.08f);
            }
        }
    }
    m_NoiseNotice = std::max(0.0f, m_NoiseNotice - dt);
    if (noise.active)
    {
        m_NoiseNotice = 1.0f;
        m_NoiseLabel = noise.source;
    }
}

