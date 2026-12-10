#include "MiniGitRepository.hpp"

#include <iostream>
#include <set>
#include <stdexcept>

namespace minigit {

std::vector<SnapshotRecord> SnapshotStore::collectHistory() const {
    std::vector<SnapshotRecord> history;
    std::set<std::string> seen;

    // start at HEAD and follow each parent back to the first commit
    std::optional<std::string> id = loadHeadId();
    while (id) {
        // a repeated ID would loop forever
        if (seen.count(*id) > 0) {
            throw std::runtime_error("Commit history repeats ID " + *id);
        }
        seen.insert(*id);

        const SnapshotRecord record = loadSnapshot(*id);
        history.push_back(record);
        id = record.previousId;
    }
    return history;
}

int MiniGitRepository::log() const {
    try {
        if (!paths_.isInitialized()) {
            throw std::runtime_error("Not a MiniGit repository.");
        }

        // read the whole history first so an error never prints part of it
        const std::vector<SnapshotRecord> history = snapshots_.collectHistory();
        if (history.empty()) {
            std::cout << "No commits yet\n";
            return 0;
        }

        for (const SnapshotRecord& record : history) {
            // keep each commit on one line
            std::string message = record.message;
            for (char& c : message) {
                if (c == '\n' || c == '\r') {
                    c = ' ';
                }
            }
            std::cout << record.id << "  " << record.utcTime << "  " << message << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}

} // namespace minigit