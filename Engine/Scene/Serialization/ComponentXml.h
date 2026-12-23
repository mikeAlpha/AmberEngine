#pragma once

#include "Assets/XmlParser.h"

#include <glm/glm.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>

namespace ComponentXml
{
    inline std::string FormatFloat(float value)
    {
        std::ostringstream stream;
        stream.precision(std::numeric_limits<float>::max_digits10);
        stream << value;
        return stream.str();
    }

    inline std::string FormatVec3(const glm::vec3& value)
    {
        std::ostringstream stream;
        stream.precision(9);
        stream << value.x << ' ' << value.y << ' ' << value.z;
        return stream.str();
    }

    inline bool ParseVec3(const XmlNode& node, const std::string& attribute,
                          glm::vec3& value, std::string* outError)
    {
        std::istringstream stream(node.GetAttribute(attribute));
        if (!(stream >> value.x >> value.y >> value.z))
        {
            if (outError) *outError = "Invalid or missing '" + attribute + "' vector on <" + node.tag + ">.";
            return false;
        }
        if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
        {
            if (outError) *outError = "Non-finite '" + attribute + "' vector on <" + node.tag + ">.";
            return false;
        }
        return true;
    }

    inline bool ParseFloat(const XmlNode& node, const std::string& attribute,
                           float& value, std::string* outError)
    {
        std::istringstream stream(node.GetAttribute(attribute));
        if (!(stream >> value))
        {
            if (outError) *outError = "Invalid or missing '" + attribute + "' value on <" + node.tag + ">.";
            return false;
        }
        if (!std::isfinite(value))
        {
            if (outError) *outError = "Non-finite '" + attribute + "' value on <" + node.tag + ">.";
            return false;
        }
        return true;
    }

    inline bool ParseBool(const XmlNode& node, const std::string& attribute,
                          bool& value, std::string* outError)
    {
        const std::string text = node.GetAttribute(attribute);
        if (text == "true" || text == "1")
        {
            value = true;
            return true;
        }
        if (text == "false" || text == "0")
        {
            value = false;
            return true;
        }
        if (outError) *outError = "Invalid or missing '" + attribute + "' boolean on <" + node.tag + ">.";
        return false;
    }

    inline bool ParseInt(const XmlNode& node, const std::string& attribute,
                         int& value, std::string* outError)
    {
        std::istringstream stream(node.GetAttribute(attribute));
        if (!(stream >> value))
        {
            if (outError) *outError = "Invalid or missing '" + attribute + "' integer on <" + node.tag + ">.";
            return false;
        }
        return true;
    }

    inline bool ParseUint32(const XmlNode& node, const std::string& attribute,
                            uint32_t& value, std::string* outError)
    {
        std::istringstream stream(node.GetAttribute(attribute));
        if (!(stream >> value))
        {
            if (outError) *outError = "Invalid or missing '" + attribute + "' integer on <" + node.tag + ">.";
            return false;
        }
        return true;
    }
}
