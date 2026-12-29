#include "Inventory.h"

#include "Scene/Components/RenderComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

std::vector<WeaponDefinition> DefaultWeaponLoadout()
{
    WeaponDefinition wepo1;
    wepo1.name = "AK-74M";
    wepo1.assetPath = "AK-74M.dmesh";
    wepo1.magazineCapacity = 12;
    
    WeaponDefinition wepo2;
    wepo2.name = "Glock17";
    wepo2.assetPath = "Glock17.dmesh";
    wepo2.magazineCapacity = 12;
    wepo2.aimOffset = {0.0f, -0.038f, -0.3f};
    wepo2.muzzleOffset = {0.0f, 0.0f, -0.38f};

    return {wepo1, wepo2};
}

WeaponItem::WeaponItem(WeaponDefinition definition)
    : m_Definition(std::move(definition)), m_Ammo(m_Definition.magazineCapacity),
      m_Object(m_Definition.name)
{
    if (m_Definition.name.empty() || m_Definition.assetPath.empty() || m_Definition.magazineCapacity <= 0)
        throw std::invalid_argument("Weapons require a name, model asset and positive magazine capacity.");
    auto& transform = m_Object.AddComponent<TransformComponent>();
    transform.Position = m_Definition.hipOffset;
    transform.Rotation = m_Definition.rotation;
    transform.Scale = m_Definition.scale;
    auto& render = m_Object.AddComponent<RenderComponent>();
    render.AssetPath = m_Definition.assetPath;
    render.AnimatorPtr = &m_Animator;
    render.RenderInScene = false;
}

void WeaponItem::BindModel(DMeshModel& model, Shader& shader)
{
    if (!model.IsValid())
        throw std::invalid_argument("Cannot bind an invalid weapon model.");
    auto* render = m_Object.GetComponent<RenderComponent>();
    render->DMeshPtr = &model;
    render->ShaderPtr = &shader;
    m_Animator.SetModel(&model);
}

void WeaponItem::ClearModel()
{
    m_Animator.SetModel(nullptr);
    auto* render = m_Object.GetComponent<RenderComponent>();
    render->DMeshPtr = nullptr;
    render->ShaderPtr = nullptr;
}

bool WeaponItem::Fire()
{
    if (m_Ammo == 0)
        return false;
    --m_Ammo;
    return true;
}

void WeaponItem::Reload(int& reserve)
{
    const int amount = std::min(m_Definition.magazineCapacity - m_Ammo, reserve);
    m_Ammo += amount;
    reserve -= amount;
}

void Inventory::Clear()
{
    m_Items.clear();
    m_SelectedWeapon = 0;
}

void Inventory::Add(std::unique_ptr<InventoryItem> item)
{
    if (!item)
        throw std::invalid_argument("Cannot add a null inventory item.");
    m_Items.push_back(std::move(item));
}

const InventoryItem* Inventory::ItemAt(size_t index) const
{
    return index < m_Items.size() ? m_Items[index].get() : nullptr;
}

size_t Inventory::WeaponCount() const
{
    return static_cast<size_t>(std::count_if(m_Items.begin(), m_Items.end(),
        [](const auto& item) { return dynamic_cast<const WeaponItem*>(item.get()) != nullptr; }));
}

const WeaponItem* Inventory::WeaponAt(size_t index) const
{
    for (const auto& item : m_Items)
    {
        const auto* weapon = dynamic_cast<const WeaponItem*>(item.get());
        if (weapon && index-- == 0)
            return weapon;
    }
    return nullptr;
}

WeaponItem* Inventory::WeaponAt(size_t index)
{
    for (const auto& item : m_Items)
    {
        auto* weapon = dynamic_cast<WeaponItem*>(item.get());
        if (weapon && index-- == 0)
            return weapon;
    }
    return nullptr;
}

bool Inventory::SelectWeapon(size_t index)
{
    if (!WeaponAt(index))
        return false;
    m_SelectedWeapon = index;
    return true;
}
