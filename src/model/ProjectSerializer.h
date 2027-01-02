#pragma once

#include "model/UndoStack.h"

#include <optional>
#include <string>
#include <vector>

namespace leeos
{

struct SerializeResult
{
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
};

struct DeserializeResult
{
    std::optional<ProjectSnapshot> snapshot;
    std::string error;
    std::vector<std::string> warnings;

    bool ok() const noexcept { return snapshot.has_value(); }
};

class ProjectSerializer
{
public:
    static constexpr int kCurrentSchemaVersion = 3;

    static std::string toJsonString(const ProjectSnapshot& snapshot);
    static DeserializeResult fromJsonString(const std::string& jsonText);

    static std::string resolveProjectFilePath(const std::string& path, bool forSave);
    static std::string resolveSamplePath(const std::string& projectFolder, const std::string& storedPath);

    static SerializeResult saveToFile(const ProjectSnapshot& snapshot, const std::string& path);
    static SerializeResult writeRawSnapshotFile(const ProjectSnapshot& snapshot, const std::string& path);
    static DeserializeResult loadFromFile(const std::string& path);
};

} // namespace leeos
