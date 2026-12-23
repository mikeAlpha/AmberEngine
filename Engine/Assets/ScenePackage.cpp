#include "ScenePackage.h"
#include "XmlParser.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>
#include <filesystem>

namespace fs = std::filesystem;

namespace
{
    constexpr char PACKAGE_MAGIC[] = { 'A', 'D', 'P', 'K' };
    constexpr uint32_t PACKAGE_VERSION = 1;
    constexpr size_t HASH_TABLE_SIZE = 1u << 16;
    constexpr uint64_t MAX_UNCOMPRESSED_PACKAGE_SIZE = 4ull * 1024ull * 1024ull * 1024ull;

    struct Entry
    {
        std::string path;
        std::vector<uint8_t> bytes;
    };

    void SetError(std::string* outError, const std::string& message)
    {
        if (outError)
            *outError = message;
    }

    void AppendU32(std::vector<uint8_t>& output, uint32_t value)
    {
        for (unsigned int i = 0; i < 4; ++i)
            output.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFFu));
    }

    void AppendU64(std::vector<uint8_t>& output, uint64_t value)
    {
        for (unsigned int i = 0; i < 8; ++i)
            output.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFFu));
    }

    bool ReadU32(const std::vector<uint8_t>& input, size_t& position, uint32_t& value)
    {
        if (position > input.size() || input.size() - position < 4)
            return false;
        value = 0;
        for (unsigned int i = 0; i < 4; ++i)
            value |= static_cast<uint32_t>(input[position++]) << (i * 8);
        return true;
    }

    bool ReadU64(const std::vector<uint8_t>& input, size_t& position, uint64_t& value)
    {
        if (position > input.size() || input.size() - position < 8)
            return false;
        value = 0;
        for (unsigned int i = 0; i < 8; ++i)
            value |= static_cast<uint64_t>(input[position++]) << (i * 8);
        return true;
    }

    uint32_t ReadWord(const std::vector<uint8_t>& input, size_t position)
    {
        return static_cast<uint32_t>(input[position]) |
               (static_cast<uint32_t>(input[position + 1]) << 8) |
               (static_cast<uint32_t>(input[position + 2]) << 16) |
               (static_cast<uint32_t>(input[position + 3]) << 24);
    }

    void AppendLength(std::vector<uint8_t>& output, size_t length)
    {
        while (length >= 255)
        {
            output.push_back(255);
            length -= 255;
        }
        output.push_back(static_cast<uint8_t>(length));
    }

    std::vector<uint8_t> CompressLZ4(const std::vector<uint8_t>& input)
    {
        std::vector<uint8_t> output;
        output.reserve(input.size());
        std::vector<int64_t> table(HASH_TABLE_SIZE, -1);

        size_t anchor = 0;
        size_t position = 0;
        while (position + 12 <= input.size())
        {
            uint32_t word = ReadWord(input, position);
            size_t hash = (word * 2654435761u) >> 16;
            int64_t previous = table[hash];
            table[hash] = static_cast<int64_t>(position);
            if (previous < 0 ||
                position - static_cast<size_t>(previous) > 65535 ||
                ReadWord(input, static_cast<size_t>(previous)) != word)
            {
                ++position;
                continue;
            }

            size_t matchStart = position;
            size_t reference = static_cast<size_t>(previous);
            while (matchStart > anchor && reference > 0 &&
                   input[matchStart - 1] == input[reference - 1])
            {
                --matchStart;
                --reference;
            }

            size_t matchEnd = position + 4;
            size_t referenceEnd = static_cast<size_t>(previous) + 4;
            while (matchEnd < input.size() - 5 && input[matchEnd] == input[referenceEnd])
            {
                ++matchEnd;
                ++referenceEnd;
            }

            const size_t literalLength = matchStart - anchor;
            const size_t matchLength = matchEnd - matchStart;
            const size_t tokenPosition = output.size();
            output.push_back(0);
            output[tokenPosition] = static_cast<uint8_t>(
                (std::min<size_t>(literalLength, 15) << 4) |
                std::min<size_t>(matchLength - 4, 15));
            if (literalLength >= 15)
                AppendLength(output, literalLength - 15);
            output.insert(output.end(), input.begin() + anchor, input.begin() + matchStart);

            const uint16_t offset = static_cast<uint16_t>(matchStart - reference);
            output.push_back(static_cast<uint8_t>(offset & 0xFFu));
            output.push_back(static_cast<uint8_t>(offset >> 8));
            if (matchLength - 4 >= 15)
                AppendLength(output, matchLength - 4 - 15);

            position = matchEnd;
            anchor = position;
            for (size_t update = matchStart + 1; update + 4 <= matchEnd; ++update)
            {
                uint32_t updateWord = ReadWord(input, update);
                table[(updateWord * 2654435761u) >> 16] = static_cast<int64_t>(update);
            }
        }

        const size_t literalLength = input.size() - anchor;
        output.push_back(static_cast<uint8_t>(std::min<size_t>(literalLength, 15) << 4));
        if (literalLength >= 15)
            AppendLength(output, literalLength - 15);
        output.insert(output.end(), input.begin() + anchor, input.end());
        return output;
    }

    bool ReadExtendedLength(const std::vector<uint8_t>& input, size_t& position,
                            size_t& length, std::string* outError)
    {
        uint8_t extension = 255;
        while (extension == 255)
        {
            if (position >= input.size())
            {
                SetError(outError, "Truncated LZ4 length in scene package.");
                return false;
            }
            extension = input[position++];
            if (length > std::numeric_limits<size_t>::max() - extension)
            {
                SetError(outError, "LZ4 length overflows this platform.");
                return false;
            }
            length += extension;
        }
        return true;
    }

    bool DecompressLZ4(const std::vector<uint8_t>& input, size_t expectedSize,
                       std::vector<uint8_t>& output, std::string* outError)
    {
        output.clear();
        output.reserve(expectedSize);
        size_t position = 0;
        while (position < input.size())
        {
            uint8_t token = input[position++];
            size_t literalLength = token >> 4;
            if (literalLength == 15 &&
                !ReadExtendedLength(input, position, literalLength, outError))
                return false;
            if (position > input.size() || literalLength > input.size() - position ||
                literalLength > expectedSize - output.size())
            {
                SetError(outError, "Invalid literal sequence in scene package.");
                return false;
            }
            output.insert(output.end(), input.begin() + position,
                          input.begin() + position + literalLength);
            position += literalLength;

            if (position == input.size())
                break;
            if (input.size() - position < 2)
            {
                SetError(outError, "Truncated match offset in scene package.");
                return false;
            }

            const size_t offset = static_cast<size_t>(input[position]) |
                                  (static_cast<size_t>(input[position + 1]) << 8);
            position += 2;
            if (offset == 0 || offset > output.size())
            {
                SetError(outError, "Invalid match offset in scene package.");
                return false;
            }

            size_t matchLength = token & 0x0Fu;
            if (matchLength == 15 &&
                !ReadExtendedLength(input, position, matchLength, outError))
                return false;
            if (matchLength > std::numeric_limits<size_t>::max() - 4)
            {
                SetError(outError, "Match length overflows this platform.");
                return false;
            }
            matchLength += 4;
            if (matchLength > expectedSize - output.size())
            {
                SetError(outError, "Scene package expands beyond its declared size.");
                return false;
            }
            for (size_t i = 0; i < matchLength; ++i)
                output.push_back(output[output.size() - offset]);
        }

        if (output.size() != expectedSize)
        {
            SetError(outError, "Scene package has an unexpected decompressed size.");
            return false;
        }
        return true;
    }

    bool ReadFile(const fs::path& path, std::vector<uint8_t>& bytes, std::string* outError)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            SetError(outError, "Could not open scene asset: " + path.string());
            return false;
        }
        input.seekg(0, std::ios::end);
        const std::streamoff length = input.tellg();
        if (length < 0 || static_cast<uint64_t>(length) > std::numeric_limits<size_t>::max())
        {
            SetError(outError, "Scene asset is too large to package: " + path.string());
            return false;
        }
        input.seekg(0, std::ios::beg);
        bytes.resize(static_cast<size_t>(length));
        if (!bytes.empty())
            input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!input)
        {
            SetError(outError, "Failed while reading scene asset: " + path.string());
            return false;
        }
        return true;
    }

    bool ReadPackage(const std::string& path, std::vector<Entry>& entries, std::string* outError)
    {
        std::vector<uint8_t> file;
        if (!ReadFile(path, file, outError))
            return false;
        constexpr size_t headerSize = 24;
        if (file.size() < headerSize ||
            !std::equal(std::begin(PACKAGE_MAGIC), std::end(PACKAGE_MAGIC), file.begin()))
        {
            SetError(outError, "Invalid scene package header: " + path);
            return false;
        }

        size_t headerPosition = 4;
        uint32_t version = 0;
        uint64_t rawSize = 0;
        uint64_t compressedSize = 0;
        if (!ReadU32(file, headerPosition, version) ||
            !ReadU64(file, headerPosition, rawSize) ||
            !ReadU64(file, headerPosition, compressedSize) ||
            version != PACKAGE_VERSION ||
            rawSize > std::numeric_limits<size_t>::max() ||
            rawSize > MAX_UNCOMPRESSED_PACKAGE_SIZE ||
            compressedSize != file.size() - headerPosition)
        {
            SetError(outError, "Unsupported or malformed scene package: " + path);
            return false;
        }

        std::vector<uint8_t> compressed(file.begin() + headerPosition, file.end());
        std::vector<uint8_t> payload;
        if (!DecompressLZ4(compressed, static_cast<size_t>(rawSize), payload, outError))
            return false;

        size_t position = 0;
        uint32_t entryCount = 0;
        if (!ReadU32(payload, position, entryCount))
        {
            SetError(outError, "Scene package manifest is missing its entry count.");
            return false;
        }
        if (entryCount > (payload.size() - position) / 12)
        {
            SetError(outError, "Scene package manifest declares too many entries.");
            return false;
        }
        entries.clear();
        entries.reserve(entryCount);
        for (uint32_t i = 0; i < entryCount; ++i)
        {
            uint32_t pathLength = 0;
            uint64_t dataLength = 0;
            if (!ReadU32(payload, position, pathLength) ||
                !ReadU64(payload, position, dataLength) ||
                pathLength > payload.size() - position ||
                dataLength > payload.size() - position - pathLength ||
                dataLength > std::numeric_limits<size_t>::max())
            {
                SetError(outError, "Invalid entry in scene package manifest.");
                return false;
            }
            Entry entry;
            entry.path.assign(reinterpret_cast<const char*>(payload.data() + position), pathLength);
            position += pathLength;
            entry.bytes.assign(payload.begin() + position,
                               payload.begin() + position + static_cast<size_t>(dataLength));
            position += static_cast<size_t>(dataLength);
            entries.push_back(std::move(entry));
        }
        if (position != payload.size())
        {
            SetError(outError, "Unexpected trailing bytes in scene package manifest.");
            return false;
        }
        return true;
    }

    bool IsSafeEntryPath(const fs::path& entryPath)
    {
        if (entryPath.empty() || entryPath.is_absolute() || entryPath.has_root_name())
            return false;
        if (entryPath.generic_string().find('\\') != std::string::npos)
            return false;
        for (const auto& part : entryPath)
        {
            if (part == ".." || part == "." || part.string().find(':') != std::string::npos)
                return false;
        }
        return true;
    }
}

bool ScenePackage::Create(const std::string& scenePath, const std::string& assetDirectory,
                          const std::string& outputPath, std::string* outError)
{
    const fs::path sceneFile = fs::absolute(scenePath).lexically_normal();
    const fs::path assetRoot = fs::absolute(assetDirectory).lexically_normal();
    const fs::path outputFile = fs::absolute(outputPath).lexically_normal();
    std::error_code ec;
    if (!fs::is_regular_file(sceneFile, ec) || ec)
    {
        SetError(outError, "Scene definition does not exist: " + sceneFile.string());
        return false;
    }
    if (sceneFile.extension() != ".dscene")
    {
        SetError(outError, "Scene definition must use the .dscene extension: " + sceneFile.string());
        return false;
    }
    if (!fs::is_directory(assetRoot, ec) || ec)
    {
        SetError(outError, "Scene asset directory does not exist: " + assetRoot.string());
        return false;
    }

    XmlDocument sceneDocument;
    if (!sceneDocument.LoadFromFile(sceneFile.string(), outError))
        return false;
    if (sceneDocument.root.tag != "Scene" || sceneDocument.root.GetAttribute("version") != "1" ||
        !sceneDocument.root.FindChild("Objects"))
    {
        SetError(outError, "Scene definition must be a version 1 <Scene> document with an <Objects> element.");
        return false;
    }

    const XmlNode* sceneObjects = sceneDocument.root.FindChild("Objects");
    for (const XmlNode* object : sceneObjects->FindChildren("Object"))
    {
        for (const XmlNode* component : object->FindChildren("Component"))
        {
            if (component->GetAttribute("type") != "Render")
                continue;
            const std::string assetPath = component->GetAttribute("asset");
            if (assetPath.empty())
                continue;

            const fs::path relativeAsset(assetPath);
            if (!IsSafeEntryPath(relativeAsset))
            {
                SetError(outError, "Unsafe render asset path in scene: " + assetPath);
                return false;
            }
            const fs::path resolvedAsset = (assetRoot / relativeAsset).lexically_normal();
            const fs::file_status assetStatus = fs::symlink_status(resolvedAsset, ec);
            if (ec || !fs::is_regular_file(assetStatus))
            {
                SetError(outError, "Render asset referenced by scene was not found: " + assetPath);
                return false;
            }
        }
    }

    std::vector<Entry> entries;
    Entry sceneEntry;
    sceneEntry.path = "scene/" + sceneFile.filename().generic_string();
    if (!ReadFile(sceneFile, sceneEntry.bytes, outError))
        return false;
    entries.push_back(std::move(sceneEntry));

    fs::recursive_directory_iterator iterator(assetRoot, ec);
    const fs::recursive_directory_iterator end;
    if (ec)
    {
        SetError(outError, "Could not enumerate scene assets: " + ec.message());
        return false;
    }
    while (iterator != end)
    {
        const fs::directory_entry& file = *iterator;
        const fs::file_status status = file.symlink_status(ec);
        if (ec)
        {
            SetError(outError, "Could not inspect a scene asset: " + ec.message());
            return false;
        }
        if (fs::is_regular_file(status))
        {
            const fs::path absoluteFile = fs::absolute(file.path()).lexically_normal();
            if (absoluteFile != outputFile)
            {
                fs::path relative = file.path().lexically_relative(assetRoot);
                if (!IsSafeEntryPath(relative))
                {
                    SetError(outError, "Invalid path encountered in asset directory: " + file.path().string());
                    return false;
                }
                Entry entry;
                entry.path = "assets/" + relative.generic_string();
                if (!ReadFile(file.path(), entry.bytes, outError))
                    return false;
                entries.push_back(std::move(entry));
            }
        }
        if (ec)
        {
            SetError(outError, "Could not inspect a scene asset: " + ec.message());
            return false;
        }
        iterator.increment(ec);
        if (ec)
        {
            SetError(outError, "Could not enumerate scene assets: " + ec.message());
            return false;
        }
    }

    std::sort(entries.begin(), entries.end(), [](const Entry& left, const Entry& right) {
        return left.path < right.path;
    });

    std::vector<uint8_t> payload;
    if (entries.size() > std::numeric_limits<uint32_t>::max())
    {
        SetError(outError, "Too many files in scene package.");
        return false;
    }
    AppendU32(payload, static_cast<uint32_t>(entries.size()));
    for (const auto& entry : entries)
    {
        if (entry.path.size() > std::numeric_limits<uint32_t>::max())
        {
            SetError(outError, "Asset path is too long to package: " + entry.path);
            return false;
        }
        AppendU32(payload, static_cast<uint32_t>(entry.path.size()));
        AppendU64(payload, static_cast<uint64_t>(entry.bytes.size()));
        payload.insert(payload.end(), entry.path.begin(), entry.path.end());
        payload.insert(payload.end(), entry.bytes.begin(), entry.bytes.end());
    }
    if (payload.size() > MAX_UNCOMPRESSED_PACKAGE_SIZE)
    {
        SetError(outError, "Scene package exceeds the 4 GiB uncompressed size limit.");
        return false;
    }

    std::vector<uint8_t> compressed = CompressLZ4(payload);
    std::vector<uint8_t> package;
    package.insert(package.end(), std::begin(PACKAGE_MAGIC), std::end(PACKAGE_MAGIC));
    AppendU32(package, PACKAGE_VERSION);
    AppendU64(package, static_cast<uint64_t>(payload.size()));
    AppendU64(package, static_cast<uint64_t>(compressed.size()));
    package.insert(package.end(), compressed.begin(), compressed.end());

    if (!outputFile.parent_path().empty())
    {
        fs::create_directories(outputFile.parent_path(), ec);
        if (ec)
        {
            SetError(outError, "Could not create package output directory: " + ec.message());
            return false;
        }
    }
    std::ofstream output(outputFile, std::ios::binary | std::ios::trunc);
    if (!output)
    {
        SetError(outError, "Could not create scene package: " + outputFile.string());
        return false;
    }
    if (!package.empty())
        output.write(reinterpret_cast<const char*>(package.data()), static_cast<std::streamsize>(package.size()));
    if (!output)
    {
        SetError(outError, "Failed while writing scene package: " + outputFile.string());
        return false;
    }
    return true;
}

bool ScenePackage::ExtractAll(const std::string& packagePath, const std::string& outputDirectory,
                              std::string* outError)
{
    std::vector<Entry> entries;
    if (!ReadPackage(packagePath, entries, outError))
        return false;

    const fs::path outputRoot = fs::absolute(outputDirectory).lexically_normal();
    std::error_code ec;
    fs::create_directories(outputRoot, ec);
    if (ec)
    {
        SetError(outError, "Could not create package extraction directory: " + ec.message());
        return false;
    }

    for (const auto& entry : entries)
    {
        const fs::path relative(entry.path);
        if (!IsSafeEntryPath(relative))
        {
            SetError(outError, "Unsafe path in scene package: " + entry.path);
            return false;
        }
        const fs::path outputFile = (outputRoot / relative).lexically_normal();
        const fs::path relativeCheck = outputFile.lexically_relative(outputRoot);
        if (!IsSafeEntryPath(relativeCheck))
        {
            SetError(outError, "Scene package entry escapes its extraction directory: " + entry.path);
            return false;
        }
        fs::create_directories(outputFile.parent_path(), ec);
        if (ec)
        {
            SetError(outError, "Could not create package subdirectory: " + ec.message());
            return false;
        }
        std::ofstream output(outputFile, std::ios::binary | std::ios::trunc);
        if (!output)
        {
            SetError(outError, "Could not extract scene package entry: " + outputFile.string());
            return false;
        }
        if (!entry.bytes.empty())
            output.write(reinterpret_cast<const char*>(entry.bytes.data()),
                         static_cast<std::streamsize>(entry.bytes.size()));
        if (!output)
        {
            SetError(outError, "Failed while extracting scene package entry: " + outputFile.string());
            return false;
        }
    }
    return true;
}
