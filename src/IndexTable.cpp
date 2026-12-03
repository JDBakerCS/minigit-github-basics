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

void IndexTable::savePaths(const std::vector<std::string>& entries) {
    std::vector<std::string> paths;
    for (const std::string& entry : entries) {
        if (entry.empty() || entry.find('\n') != std::string::npos ||
            entry.find('\r') != std::string::npos) {
            throw std::runtime_error("Invalid index entry: " + entry);
        }
        paths.push_back(std::filesystem::path(entry).generic_string());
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