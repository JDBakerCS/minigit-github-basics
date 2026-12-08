#include "MiniGitRepository.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace minigit {
namespace {

std::string currentUtcTime() {
    const std::time_t now = std::chrono::system_clock::to_time_t(
        std::chrono::system_clock::now());
    std::tm utc{};
#ifdef _WIN32
    if (gmtime_s(&utc, &now) != 0) throw std::runtime_error("Cannot get UTC time");
#else
    if (gmtime_r(&now, &utc) == nullptr) throw std::runtime_error("Cannot get UTC time");
#endif
    std::ostringstream text;
    text << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return text.str();
}

void restoreFileIfChanged(const FileSystem& files,
                          const std::filesystem::path& path,
                          const FileBytes& original) {
    if (files.readBytes(path) != original) {
        files.writeBytesSafely(path, original);
    }
}

void restoreStage(const RepositoryPaths& paths, const FileSystem& files,
                  const Snapshot& selected) {
    for (const auto& entry : selected) {
        const auto staged = paths.stageFile(entry.first);
        files.createDirectories(staged.parent_path());
        if (!files.isRegularFile(staged) || files.readBytes(staged) != entry.second) {
            files.writeBytesSafely(staged, entry.second);
        }
    }
}

} // namespace

bool MiniGitRepository::hasSelectedChanges(
    const Snapshot& selected,
    const std::optional<SnapshotRecord>& head) const {
    for (const auto& entry : selected) {
        if (!head) return true;
        const auto previous = head->files.find(entry.first);
        if (previous == head->files.end() || previous->second != entry.second) return true;
    }
    return false;
}

SnapshotRecord MiniGitRepository::buildSnapshot(
    const std::string& message,
    const Snapshot& selected,
    const std::optional<SnapshotRecord>& head) const {
    SnapshotRecord record;
    record.message = message;
    if (head) {
        record.previousId = head->id;
        record.files = head->files;
    }
    for (const auto& entry : selected) {
        record.selectedPaths.push_back(entry.first);
        record.files[entry.first] = entry.second;
    }
    return record;
}

int MiniGitRepository::commit(const std::string& message) {
    try {
        if (!paths_.isInitialized()) {
            throw std::runtime_error("Not a MiniGit repository.");
        }
        if (message.empty()) {
            throw std::runtime_error("Commit message must not be empty.");
        }

        // read only the bytes saved by add
        const auto selected = index_.loadSelections();
        const auto head = snapshots_.loadHead();
        if (!hasSelectedChanges(selected, head)) {
            throw std::runtime_error("No selected changes to commit.");
        }

        SnapshotRecord record = buildSnapshot(message, selected, head);
        record.id = snapshots_.createId();
        record.utcTime = currentUtcTime();

        // keep the old control files for rollback
        const auto oldHead = fileSystem_.readBytes(paths_.headFile());
        const auto oldIndex = fileSystem_.readBytes(paths_.indexFile());
        const auto newDirectory = paths_.commitDirectory(record.id);

        bool saved = false;
        try {
            // publish the record before clearing selections
            snapshots_.saveSnapshot(record);
            saved = true;
            snapshots_.updateHead(record.id);
            index_.clearSelections();
        } catch (...) {
            // restore changed files only
            std::string rollbackError;
            try {
                restoreFileIfChanged(fileSystem_, paths_.headFile(), oldHead);
                restoreFileIfChanged(fileSystem_, paths_.indexFile(), oldIndex);
                restoreStage(paths_, fileSystem_, selected);
            } catch (const std::exception& error) {
                rollbackError = error.what();
            }
            if (saved) {
                // remove only the record saved by this command
                std::error_code removeError;
                std::filesystem::remove_all(newDirectory, removeError);
                if (removeError) {
                    rollbackError += " Cannot remove incomplete commit: " + removeError.message();
                }
            }
            if (!rollbackError.empty()) {
                throw std::runtime_error("Commit failed and rollback failed: " + rollbackError);
            }
            throw;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}

} // namespace minigit
