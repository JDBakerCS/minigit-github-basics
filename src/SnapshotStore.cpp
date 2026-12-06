#include "SnapshotStore.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <limits>
#include <stdexcept>

namespace minigit {
namespace {

FileBytes bytesOf(const std::string& text) {
    return FileBytes(text.begin(), text.end());
}

std::string textOf(const FileBytes& bytes) {
    return std::string(bytes.begin(), bytes.end());
}

void checkId(const std::string& id) {
    if (id.empty() || id.front() == '0' ||
        !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isdigit(c); })) {
        throw std::runtime_error("Invalid commit ID: " + id);
    }
    try {
        static_cast<void>(std::stoull(id));
    } catch (const std::exception&) {
        throw std::runtime_error("Invalid commit ID: " + id);
    }
}

void checkPath(const std::string& path) {
    if (path.empty() || path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos ||
        path.find('\r') != std::string::npos || path.find('\n') != std::string::npos ||
        path.find('\0') != std::string::npos ||
        std::filesystem::path(path).has_root_path() || path.front() == '/' ||
        path.back() == '/' || path.find("//") != std::string::npos) {
        throw std::runtime_error("Invalid saved path: " + path);
    }
    const auto parsed = std::filesystem::path(path);
    for (const auto& part : parsed) {
        if (part == "." || part == ".." || part == ".git" ||
            part == ".minigit" || part.empty()) {
            throw std::runtime_error("Invalid saved path: " + path);
        }
    }
}

void checkTime(const std::string& time) {
    if (time.size() != 20 || time[4] != '-' || time[7] != '-' ||
        time[10] != 'T' || time[13] != ':' || time[16] != ':' || time[19] != 'Z') {
        throw std::runtime_error("Invalid UTC time");
    }
    for (size_t i = 0; i < time.size(); ++i) {
        if (i != 4 && i != 7 && i != 10 && i != 13 && i != 16 && i != 19 &&
            !std::isdigit(static_cast<unsigned char>(time[i]))) {
            throw std::runtime_error("Invalid UTC time");
        }
    }
    const int month = std::stoi(time.substr(5, 2));
    const int day = std::stoi(time.substr(8, 2));
    const int hour = std::stoi(time.substr(11, 2));
    const int minute = std::stoi(time.substr(14, 2));
    const int second = std::stoi(time.substr(17, 2));
    if (month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 59) {
        throw std::runtime_error("Invalid UTC time");
    }
}

std::string indexText(const std::vector<std::string>& paths) {
    std::string text;
    std::string last;
    for (const auto& path : paths) {
        checkPath(path);
        if (!last.empty() && path <= last) {
            throw std::runtime_error("Saved index must be sorted without duplicates");
        }
        text += path + '\n';
        last = path;
    }
    return text;
}

std::vector<std::string> parseIndex(const std::string& text) {
    if (!text.empty() && text.back() != '\n') {
        throw std::runtime_error("Invalid saved index");
    }
    std::vector<std::string> paths;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        paths.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    indexText(paths);
    return paths;
}

} // namespace

SnapshotStore::SnapshotStore(const RepositoryPaths& paths, FileSystem& fileSystem)
    : paths_(paths),
      headFile_(paths.headFile()),
      fileSystem_(fileSystem) {}

std::optional<std::string> SnapshotStore::loadHeadId() const {
    const std::string id = textOf(fileSystem_.readBytes(headFile_));
    if (id.empty()) return std::nullopt;
    checkId(id);
    return id;
}

std::optional<SnapshotRecord> SnapshotStore::loadHead() const {
    const auto id = loadHeadId();
    if (!id) return std::nullopt;
    return loadSnapshot(*id);
}

std::string SnapshotStore::createId() const {
    const auto head = loadHeadId();
    unsigned long long next = 1;
    if (head) {
        const auto current = std::stoull(*head);
        if (current == std::numeric_limits<unsigned long long>::max()) {
            throw std::runtime_error("No commit IDs remain");
        }
        next = current + 1;
    }
    const std::string id = std::to_string(next);
    if (std::filesystem::exists(paths_.commitDirectory(id))) {
        throw std::runtime_error("Commit ID already exists: " + id);
    }
    return id;
}

void SnapshotStore::saveSnapshot(const SnapshotRecord& record) {
    checkId(record.id);
    if (record.previousId) checkId(*record.previousId);
    checkTime(record.utcTime);
    const std::string savedIndex = indexText(record.selectedPaths);
    if (record.selectedPaths.empty()) {
        throw std::runtime_error("Commit needs a saved index");
    }
    for (const auto& entry : record.files) checkPath(entry.first);
    for (const auto& path : record.selectedPaths) {
        if (record.files.find(path) == record.files.end()) {
            throw std::runtime_error("Saved index refers to a missing file");
        }
    }

    const auto directory = paths_.commitDirectory(record.id);
    if (!std::filesystem::create_directory(directory)) {
        throw std::runtime_error("Commit ID already exists: " + record.id);
    }
    try {
        fileSystem_.writeBytesSafely(directory / "parent.txt",
                                     bytesOf(record.previousId.value_or("")));
        fileSystem_.writeBytesSafely(directory / "message.txt", bytesOf(record.message));
        fileSystem_.writeBytesSafely(directory / "time.txt", bytesOf(record.utcTime));
        fileSystem_.writeBytesSafely(directory / "index.txt", bytesOf(savedIndex));
        fileSystem_.createDirectories(directory / "files");
        for (const auto& entry : record.files) {
            const auto target = paths_.committedFile(record.id, entry.first);
            fileSystem_.createDirectories(target.parent_path());
            fileSystem_.writeBytesSafely(target, entry.second);
        }
    } catch (...) {
        const auto writeError = std::current_exception();
        std::error_code cleanupError;
        std::filesystem::remove_all(directory, cleanupError);
        if (cleanupError) {
            throw std::runtime_error("Cannot remove incomplete commit: " +
                                     cleanupError.message());
        }
        std::rethrow_exception(writeError);
    }
}

SnapshotRecord SnapshotStore::loadSnapshot(const std::string& snapshotId) const {
    checkId(snapshotId);
    const auto directory = paths_.commitDirectory(snapshotId);
    if (!std::filesystem::is_directory(directory) || std::filesystem::is_symlink(directory)) {
        throw std::runtime_error("Missing commit record: " + snapshotId);
    }

    SnapshotRecord record;
    record.id = snapshotId;
    for (const auto* name : {"parent.txt", "message.txt", "time.txt", "index.txt"}) {
        if (std::filesystem::is_symlink(directory / name)) {
            throw std::runtime_error("Invalid commit metadata link");
        }
    }
    const std::string parent = textOf(fileSystem_.readBytes(directory / "parent.txt"));
    if (!parent.empty()) {
        checkId(parent);
        record.previousId = parent;
    }
    record.message = textOf(fileSystem_.readBytes(directory / "message.txt"));
    record.utcTime = textOf(fileSystem_.readBytes(directory / "time.txt"));
    checkTime(record.utcTime);
    record.selectedPaths = parseIndex(textOf(fileSystem_.readBytes(directory / "index.txt")));
    if (record.selectedPaths.empty()) throw std::runtime_error("Invalid saved index");

    const auto filesRoot = directory / "files";
    if (!std::filesystem::is_directory(filesRoot) || std::filesystem::is_symlink(filesRoot)) {
        throw std::runtime_error("Missing commit files: " + snapshotId);
    }
    for (const auto& entry : std::filesystem::recursive_directory_iterator(filesRoot)) {
        if (entry.is_symlink()) throw std::runtime_error("Invalid commit file link");
        if (entry.is_directory()) continue;
        if (!entry.is_regular_file()) throw std::runtime_error("Invalid commit file");
        const std::string path = entry.path().lexically_relative(filesRoot).generic_string();
        checkPath(path);
        record.files.emplace(path, fileSystem_.readBytes(entry.path()));
    }
    for (const auto& path : record.selectedPaths) {
        if (record.files.find(path) == record.files.end()) {
            throw std::runtime_error("Saved index refers to a missing file");
        }
    }
    return record;
}

void SnapshotStore::updateHead(const std::string& snapshotId) {
    loadSnapshot(snapshotId);
    fileSystem_.writeBytesSafely(headFile_, bytesOf(snapshotId));
}

} // namespace minigit
