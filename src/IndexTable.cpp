#include "IndexTable.hpp"

#include <algorithm>
#include <stdexcept>

namespace minigit {

IndexTable::IndexTable(const RepositoryPaths& paths, FileSystem& fileSystem)
    : indexFile_(paths.indexFile()),
      stageRoot_(paths.metadataRoot() / "stage"),
      fileSystem_(fileSystem) {}

std::vector<std::string> IndexTable::loadPaths() const {
    const FileBytes bytes = fileSystem_.readBytes(indexFile_);

    std::vector<std::string> paths;
    std::string line;
    for (unsigned char byte : bytes) {
        if (byte == '\n') {
            if (!line.empty()) {
                paths.push_back(line);
            }
            line.clear();
        } else {
            line += static_cast<char>(byte);
        }
    }
    if (!line.empty()) {
        paths.push_back(line);
    }
    return paths;
}

Snapshot IndexTable::loadSelections() const {
    Snapshot selected;
    // load exact stage bytes for each indexed path
    for (const auto& path : loadPaths()) {
        if (!selected.emplace(path, fileSystem_.readBytes(stageRoot_ / path)).second) {
            throw std::runtime_error("Duplicate selected path: " + path);
        }
    }
    return selected;
}

void IndexTable::clearSelections() {
    const auto paths = loadPaths();
    // empty the live index before removing stage copies
    savePaths({});
    for (const auto& path : paths) {
        const auto staged = stageRoot_ / path;
        fileSystem_.remove(staged);
        // remove empty folders created for nested paths
        for (auto folder = staged.parent_path(); folder != stageRoot_;
             folder = folder.parent_path()) {
            if (!std::filesystem::is_empty(folder)) break;
            std::filesystem::remove(folder);
        }
    }
}

void IndexTable::savePaths(const std::vector<std::string>& entries) {
    std::vector<std::string> paths = entries;
    for (auto& path : paths) {
        if (path.empty() || path.find('\n') != std::string::npos ||
            path.find('\r') != std::string::npos) {
            throw std::runtime_error("Invalid index entry: " + path);
        }
        path = std::filesystem::path(path).generic_string();
    }

    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

    FileBytes bytes;
    for (const std::string& path : paths) {
        bytes.insert(bytes.end(), path.begin(), path.end());
        bytes.push_back('\n');
    }
    fileSystem_.writeBytesSafely(indexFile_, bytes);
}

} // namespace minigit
