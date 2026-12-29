#pragma once

#include "Assets/DMeshAnimator.h"
#include "Scene/SceneObject.h"

#include <glm/glm.hpp>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

class InventoryItem
{
public:
    virtual ~InventoryItem() = default;
    virtual const std::string& Name() const = 0;
};

struct WeaponDefinition
{
    std::string name;
    std::string assetPath;
    int magazineCapacity = 12;
    glm::vec3 hipOffset{0.09f, -0.10f, -0.35f};
    glm::vec3 aimOffset{0.0f, -0.05f, -0.3f};
    glm::vec3 rotation{0.0f};
    glm::vec3 scale{1.0f};
    glm::vec3 muzzleOffset{0.0f, 0.0f, -0.58f};
};

std::vector<WeaponDefinition> DefaultWeaponLoadout();

class WeaponItem : public InventoryItem
{
public:
    explicit WeaponItem(WeaponDefinition definition);
    const std::string& Name() const override { return m_Definition.name; }
    const WeaponDefinition& Definition() const { return m_Definition; }
    int Ammo() const { return m_Ammo; }
    int MagazineCapacity() const { return m_Definition.magazineCapacity; }
    bool Fire();
    void Reload(int& reserve);
    SceneObject& Object() { return m_Object; }
    const SceneObject& Object() const { return m_Object; }
    DMeshAnimator& Animator() { return m_Animator; }
    const DMeshAnimator& Animator() const { return m_Animator; }
    void BindModel(DMeshModel& model, Shader& shader);
    void ClearModel();

private:
    WeaponDefinition m_Definition;
    int m_Ammo;
    DMeshAnimator m_Animator;
    SceneObject m_Object;
};

class Inventory
{
public:
    void Clear();
    void Add(std::unique_ptr<InventoryItem> item);
    size_t ItemCount() const { return m_Items.size(); }
    const InventoryItem* ItemAt(size_t index) const;
    size_t WeaponCount() const;
    const WeaponItem* WeaponAt(size_t index) const;
    WeaponItem* WeaponAt(size_t index);
    size_t SelectedWeaponIndex() const { return m_SelectedWeapon; }
    bool SelectWeapon(size_t index);

private:
    std::vector<std::unique_ptr<InventoryItem>> m_Items;
    size_t m_SelectedWeapon = 0;
};
