#include "MiniGitRepository.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        return false;
    }
    return true;
}

void writeText(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string readText(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),
                       std::istreambuf_iterator<char>());
}

// writes one commit folder by hand
void writeCommit(const fs::path& commits, const std::string& id, const std::string& parent,
                 const std::string& time, const std::string& message) {
    const fs::path folder = commits / id;
    writeText(folder / "parent.txt", parent);
    writeText(folder / "message.txt", message);
    writeText(folder / "time.txt", time);
    writeText(folder / "index.txt", "a.txt\n");
    writeText(folder / "files" / "a.txt", "A");
}

struct LogResult {
    int code;
    std::string out;
    std::string err;
};

LogResult runLog(const minigit::MiniGitRepository& repository) {
    std::ostringstream out;
    std::ostringstream err;
    auto* oldOut = std::cout.rdbuf(out.rdbuf());
    auto* oldErr = std::cerr.rdbuf(err.rdbuf());
    const int code = repository.log();
    std::cout.rdbuf(oldOut);
    std::cerr.rdbuf(oldErr);
    return {code, out.str(), err.str()};
}

// M4-3
bool testLog() {
    const auto temp = fs::temp_directory_path() / "m4-3-tests";
    fs::remove_all(temp);
    fs::create_directories(temp);

    minigit::RepositoryPaths paths(temp);
    minigit::FileSystem fileSystem;
    minigit::IndexTable index(paths, fileSystem);
    minigit::SnapshotStore snapshots(paths, fileSystem);
    minigit::MiniGitRepository repository(paths, fileSystem, index, snapshots);
    const fs::path commits = paths.metadataRoot() / "commits";

    bool passed = true;

    // Error case: not a repository.
    LogResult result = runLog(repository);
    passed = check(result.code == 1 && result.err.find("Error:") != std::string::npos,
                   "log outside a repository fails") && passed;

    repository.init();

    // No commits yet.
    result = runLog(repository);
    passed = check(result.code == 0 && result.out == "No commits yet\n",
                   "empty HEAD prints No commits yet") && passed;

    // One commit prints just that entry.
    writeCommit(commits, "1", "", "2026-11-30T18:30:00Z", "first");
    writeText(paths.headFile(), "1");
    result = runLog(repository);
    passed = check(result.code == 0 && result.out == "1  2026-11-30T18:30:00Z  first\n",
                   "one commit prints one entry") && passed;

    // Two commits print newest first.
    writeCommit(commits, "2", "1", "2026-11-30T18:45:00Z", "second");
    writeText(paths.headFile(), "2");
    result = runLog(repository);
    passed = check(result.code == 0 &&
                   result.out == "2  2026-11-30T18:45:00Z  second\n"
                                 "1  2026-11-30T18:30:00Z  first\n",
                   "two commits print newest first") && passed;
    passed = check(readText(paths.headFile()) == "2", "log does not change HEAD") && passed;

    // A message with a newline still prints on one line.
    writeText(commits / "2" / "message.txt", "second\nline");
    result = runLog(repository);
    passed = check(result.code == 0 &&
                   result.out == "2  2026-11-30T18:45:00Z  second line\n"
                                 "1  2026-11-30T18:30:00Z  first\n",
                   "multi-line message prints on one line") && passed;

    // Error case: HEAD points to a missing commit.
    writeText(paths.headFile(), "3");
    result = runLog(repository);
    passed = check(result.code == 1 && result.err.find("Error:") != std::string::npos &&
                   result.out.empty(), "missing commit fails with no output") && passed;

    // Error case: a commit's parent is its own ID.
    writeText(commits / "1" / "parent.txt", "1");
    writeText(paths.headFile(), "1");
    result = runLog(repository);
    passed = check(result.code == 1 && result.err.find("Error:") != std::string::npos &&
                   result.out.empty(), "repeated ID fails with no output") && passed;

    fs::remove_all(temp);
    return passed;
}

int main() {
    if (!testLog()) return 1;
    std::cout << "Log tests passed\n";
    return 0;
}