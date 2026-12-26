#pragma once

#include "Scene/Component.h"
#include "Scene/Serialization/ComponentXml.h"

class NavigationComponent : public Component
{
public:
    bool walkable = true;

    const char* SerializationType() const override { return "Navigation"; }

    bool Serialize(XmlNode& node) const override
    {
        node.SetAttribute("walkable", walkable ? "true" : "false");
        return true;
    }

    bool Deserialize(const XmlNode& node, std::string* outError) override
    {
        return ComponentXml::ParseBool(node, "walkable", walkable, outError);
    }

    void GetEditorProperties(std::vector<ComponentEditorProperty>& properties) override
    {
        properties.push_back({ "Walkable", ComponentEditorPropertyType::Boolean, &walkable });
    }
};