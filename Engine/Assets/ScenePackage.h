#pragma once

#include <string>

class ScenePackage
{
public:
    static bool Create(const std::string& scenePath, const std::string& assetDirectory,
                       const std::string& outputPath, std::string* outError = nullptr);
    static bool ExtractAll(const std::string& packagePath, const std::string& outputDirectory,
                           std::string* outError = nullptr);
};
