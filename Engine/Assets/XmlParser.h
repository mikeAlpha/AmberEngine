#pragma once

#include <string>
#include <vector>
#include <utility>

struct XmlNode
{
    std::string tag;
    std::string text;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<XmlNode> children;

    std::string GetAttribute(const std::string& key, const std::string& defaultValue = "") const;
    bool HasAttribute(const std::string& key) const;
    const XmlNode* FindChild(const std::string& childTag) const;
    std::vector<const XmlNode*> FindChildren(const std::string& childTag) const;

    void SetAttribute(const std::string& key, const std::string& value);
    XmlNode& AddChild(const std::string& childTag);
};

class XmlDocument
{
public:
    XmlNode root;

    bool LoadFromFile(const std::string& path, std::string* outError = nullptr);
    bool Parse(const std::string& xmlText, std::string* outError = nullptr);
    bool SaveToFile(const std::string& path, std::string* outError = nullptr) const;
    std::string ToString() const;

    static std::string Escape(const std::string& s);
    static std::string Unescape(const std::string& s);
};
