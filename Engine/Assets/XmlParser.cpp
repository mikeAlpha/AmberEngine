#include "XmlParser.h"

#include <cctype>
#include <fstream>
#include <sstream>

std::string XmlNode::GetAttribute(const std::string& key, const std::string& defaultValue) const
{
    for (const auto& kv : attributes)
    {
        if (kv.first == key)
            return kv.second;
    }
    return defaultValue;
}

bool XmlNode::HasAttribute(const std::string& key) const
{
    for (const auto& kv : attributes)
    {
        if (kv.first == key)
            return true;
    }
    return false;
}

const XmlNode* XmlNode::FindChild(const std::string& childTag) const
{
    for (const auto& c : children)
    {
        if (c.tag == childTag)
            return &c;
    }
    return nullptr;
}

std::vector<const XmlNode*> XmlNode::FindChildren(const std::string& childTag) const
{
    std::vector<const XmlNode*> result;
    for (const auto& c : children)
    {
        if (c.tag == childTag)
            result.push_back(&c);
    }
    return result;
}

void XmlNode::SetAttribute(const std::string& key, const std::string& value)
{
    for (auto& kv : attributes)
    {
        if (kv.first == key)
        {
            kv.second = value;
            return;
        }
    }
    attributes.emplace_back(key, value);
}

XmlNode& XmlNode::AddChild(const std::string& childTag)
{
    XmlNode child;
    child.tag = childTag;
    children.push_back(std::move(child));
    return children.back();
}

std::string XmlDocument::Escape(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '&':  out += "&amp;";  break;
        case '<':  out += "&lt;";   break;
        case '>':  out += "&gt;";   break;
        case '"':  out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default:   out += c;        break;
        }
    }
    return out;
}

std::string XmlDocument::Unescape(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '&')
        {
            size_t semi = s.find(';', i);
            if (semi != std::string::npos)
            {
                std::string ent = s.substr(i + 1, semi - i - 1);
                if (ent == "amp")       { out += '&';  i = semi; continue; }
                if (ent == "lt")        { out += '<';  i = semi; continue; }
                if (ent == "gt")        { out += '>';  i = semi; continue; }
                if (ent == "quot")      { out += '"';  i = semi; continue; }
                if (ent == "apos")      { out += '\''; i = semi; continue; }
            }
        }
        out += s[i];
    }
    return out;
}

namespace
{
    struct Parser
    {
        const std::string& src;
        size_t pos = 0;
        std::string error;

        void SkipWhitespace()
        {
            while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos])))
                ++pos;
        }

        bool StartsWith(const char* prefix) const
        {
            size_t i = 0;
            while (prefix[i] != '\0')
            {
                if (pos + i >= src.size() || src[pos + i] != prefix[i])
                    return false;
                ++i;
            }
            return true;
        }

        void SkipPrologAndComments()
        {
            while (pos < src.size())
            {
                SkipWhitespace();
                if (StartsWith("<?"))
                {
                    size_t end = src.find("?>", pos + 2);
                    if (end == std::string::npos) { error = "Unterminated XML declaration"; return; }
                    pos = end + 2;
                }
                else if (StartsWith("<!--"))
                {
                    size_t end = src.find("-->", pos + 4);
                    if (end == std::string::npos) { error = "Unterminated XML comment"; return; }
                    pos = end + 3;
                }
                else
                {
                    break;
                }
            }
        }

        std::string ReadName()
        {
            size_t start = pos;
            while (pos < src.size())
            {
                unsigned char c = static_cast<unsigned char>(src[pos]);
                if (std::isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.')
                    ++pos;
                else
                    break;
            }
            return src.substr(start, pos - start);
        }

        bool ParseNode(XmlNode& node)
        {
            SkipPrologAndComments();
            if (!error.empty()) return false;
            if (pos >= src.size() || src[pos] != '<')
            {
                error = "Expected '<'";
                return false;
            }
            ++pos; // consume '<'

            node.tag = ReadName();
            if (node.tag.empty())
            {
                error = "Empty XML tag name";
                return false;
            }

            while (pos < src.size())
            {
                SkipWhitespace();
                if (StartsWith("/>"))
                {
                    pos += 2;
                    return true;
                }
                if (src[pos] == '>')
                {
                    ++pos;
                    break;
                }

                std::string attrName = ReadName();
                if (attrName.empty())
                {
                    error = "Invalid attribute name in <" + node.tag + ">";
                    return false;
                }
                SkipWhitespace();
                if (pos >= src.size() || src[pos] != '=')
                {
                    error = "Expected '=' after attribute " + attrName;
                    return false;
                }
                ++pos;
                SkipWhitespace();
                if (pos >= src.size() || (src[pos] != '"' && src[pos] != '\''))
                {
                    error = "Expected quote for attribute " + attrName;
                    return false;
                }
                char quote = src[pos++];
                size_t valStart = pos;
                while (pos < src.size() && src[pos] != quote)
                    ++pos;
                if (pos >= src.size())
                {
                    error = "Unterminated attribute value for " + attrName;
                    return false;
                }
                std::string attrVal = XmlDocument::Unescape(src.substr(valStart, pos - valStart));
                ++pos; // consume quote
                node.attributes.emplace_back(std::move(attrName), std::move(attrVal));
            }

            // Children and text content
            std::string accumulatedText;
            while (pos < src.size())
            {
                size_t lt = src.find('<', pos);
                if (lt == std::string::npos)
                {
                    error = "Unclosed tag <" + node.tag + ">";
                    return false;
                }
                if (lt > pos)
                {
                    accumulatedText += src.substr(pos, lt - pos);
                    pos = lt;
                }

                if (StartsWith("<!--"))
                {
                    size_t end = src.find("-->", pos + 4);
                    if (end == std::string::npos) { error = "Unterminated comment"; return false; }
                    pos = end + 3;
                }
                else if (StartsWith("</"))
                {
                    pos += 2;
                    std::string closeName = ReadName();
                    SkipWhitespace();
                    if (closeName != node.tag)
                    {
                        error = "Mismatched closing tag </" + closeName + ">, expected </" + node.tag + ">";
                        return false;
                    }
                    if (pos >= src.size() || src[pos] != '>')
                    {
                        error = "Expected '>' in closing tag </" + closeName + ">";
                        return false;
                    }
                    ++pos;
                    break;
                }
                else
                {
                    XmlNode child;
                    if (!ParseNode(child))
                        return false;
                    node.children.push_back(std::move(child));
                }
            }

            // Trim whitespace-only text
            size_t first = accumulatedText.find_first_not_of(" \t\r\n");
            if (first != std::string::npos)
            {
                size_t last = accumulatedText.find_last_not_of(" \t\r\n");
                node.text = XmlDocument::Unescape(accumulatedText.substr(first, last - first + 1));
            }
            return true;
        }
    };

    void WriteNode(std::ostringstream& oss, const XmlNode& node, int indent)
    {
        for (int i = 0; i < indent; ++i) oss << "  ";
        oss << '<' << node.tag;
        for (const auto& kv : node.attributes)
        {
            oss << ' ' << kv.first << "=\"" << XmlDocument::Escape(kv.second) << '"';
        }
        if (node.children.empty() && node.text.empty())
        {
            oss << " />\n";
            return;
        }
        oss << '>';
        if (node.children.empty())
        {
            oss << XmlDocument::Escape(node.text) << "</" << node.tag << ">\n";
            return;
        }
        oss << '\n';
        for (const auto& child : node.children)
            WriteNode(oss, child, indent + 1);
        for (int i = 0; i < indent; ++i) oss << "  ";
        oss << "</" << node.tag << ">\n";
    }
}

bool XmlDocument::Parse(const std::string& xmlText, std::string* outError)
{
    root = XmlNode{};
    Parser p{ xmlText };
    if (!p.ParseNode(root))
    {
        if (outError) *outError = p.error;
        return false;
    }
    return true;
}

bool XmlDocument::LoadFromFile(const std::string& path, std::string* outError)
{
    std::ifstream ifs(path);
    if (!ifs.is_open())
    {
        if (outError) *outError = "Failed to open XML file: " + path;
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return Parse(oss.str(), outError);
}

std::string XmlDocument::ToString() const
{
    std::ostringstream oss;
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    if (!root.tag.empty())
        WriteNode(oss, root, 0);
    return oss.str();
}

bool XmlDocument::SaveToFile(const std::string& path, std::string* outError) const
{
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open())
    {
        if (outError) *outError = "Failed to write XML file: " + path;
        return false;
    }
    ofs << ToString();
    return ofs.good();
}
