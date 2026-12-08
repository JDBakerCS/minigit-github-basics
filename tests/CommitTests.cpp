#include "MiniGitRepository.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct TestRepository {
    fs::path root;
    minigit::RepositoryPaths paths;
    minigit::FileSystem files;
    minigit::IndexTable index;
    minigit::SnapshotStore snapshots;
    minigit::MiniGitRepository repository;

    TestRepository()
        : root(fs::temp_directory_path() /
               ("minigit-commit-" + std::to_string(
                   std::chrono::steady_clock::now().time_since_epoch().count()))),
          paths(root), index(paths, files), snapshots(paths, files),
          repository(paths, files, index, snapshots) {
        fs::create_directory(root);
    }

    ~TestRepository() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    void init() { require(repository.init() == 0, "init failed"); }

    void write(const std::string& path, const minigit::FileBytes& bytes) {
        const auto target = root / path;
        files.createDirectories(target.parent_path());
        files.writeBytesSafely(target, bytes);
    }

    std::string text(const fs::path& path) {
        const auto bytes = files.readBytes(path);
        return std::string(bytes.begin(), bytes.end());
    }
};

void testFirstAndLaterCommit() {
    TestRepository test;
    test.init();

    // stage two files including binary bytes
    test.write("a.bin", {0, 255, 1});
    test.write("docs/b.txt", {'B'});
    require(test.repository.addFile("a.bin") == 0, "add a failed");
    require(test.repository.addFile("docs/b.txt") == 0, "add b failed");
    require(test.repository.commit("first message") == 0, "first commit failed");

    // check the first saved record and cleared selections
    const auto first = test.snapshots.loadHead();
    require(first && first->id == "1", "first commit did not update HEAD");
    require(first->message == "first message" && !first->previousId &&
            first->utcTime.size() == 20 && first->utcTime.back() == 'Z',
            "first commit metadata is wrong");
    require(first->files.at("a.bin") == minigit::FileBytes({0, 255, 1}) &&
            first->files.at("docs/b.txt") == minigit::FileBytes({'B'}) &&
            first->selectedPaths == std::vector<std::string>({"a.bin", "docs/b.txt"}),
            "first commit snapshot or saved index is wrong");
    require(test.text(test.paths.indexFile()).empty() &&
            fs::is_empty(test.paths.metadataRoot() / "stage"),
            "first commit did not clear selections");

    // change working after add so commit must use stage bytes
    test.write("a.bin", {'2'});
    require(test.repository.addFile("a.bin") == 0, "second add failed");
    test.write("a.bin", {'3'});
    require(test.repository.commit("second") == 0, "second commit failed");

    // unchanged tracked files remain in the next snapshot
    const auto second = test.snapshots.loadHead();
    require(second && second->id == "2" && second->previousId == "1",
            "second commit metadata is wrong");
    require(second->files.at("a.bin") == minigit::FileBytes({'2'}) &&
            second->files.at("docs/b.txt") == minigit::FileBytes({'B'}) &&
            second->selectedPaths == std::vector<std::string>({"a.bin"}) &&
            test.text(test.root / "a.bin") == "3", "second commit used Working bytes or lost history");
}

void testRejectedCommitPreservesData() {
    TestRepository test;

    // reject commit outside an initialized repository
    std::ostringstream errors;
    auto* previous = std::cerr.rdbuf(errors.rdbuf());
    const int uninitialized = test.repository.commit("first");
    std::cerr.rdbuf(previous);
    require(uninitialized == 1 && errors.str().find("Error:") != std::string::npos,
            "uninitialized commit was accepted");
    test.init();
    test.write("a.txt", {'A'});
    require(test.repository.addFile("a.txt") == 0, "setup add failed");

    // rejected requests keep the index and saved history
    require(test.repository.commit("") == 1 && test.text(test.paths.indexFile()) == "a.txt\n",
            "empty message changed selections");
    require(test.repository.commit("first") == 0, "setup commit failed");
    require(test.repository.commit("again") == 1, "empty index was accepted");
    require(test.repository.addFile("a.txt") == 0, "repeat add failed");
    require(test.repository.commit("again") == 1 &&
            test.text(test.paths.headFile()) == "1" &&
            test.text(test.paths.indexFile()) == "a.txt\n" &&
            test.text(test.paths.stageFile("a.txt")) == "A" &&
            !fs::exists(test.paths.commitDirectory("2")),
            "unchanged selected bytes changed repository data");
}

void testFailedHeadAndCleanupPreserveData() {
    // block the temporary write path for head or index
    for (const bool blockHead : {true, false}) {
        TestRepository test;
        test.init();
        test.write("a.txt", {'A'});
        require(test.repository.addFile("a.txt") == 0, "setup add failed");
        auto obstacle = blockHead ? test.paths.headFile() : test.paths.indexFile();
        obstacle += ".tmp";
        fs::create_directory(obstacle);

        // rollback must leave the same id available for a retry
        require(test.repository.commit("first") == 1 &&
                test.text(test.paths.headFile()).empty() &&
                test.text(test.paths.indexFile()) == "a.txt\n" &&
                test.text(test.paths.stageFile("a.txt")) == "A" &&
                test.text(test.root / "a.txt") == "A" &&
                !fs::exists(test.paths.commitDirectory("1")),
                "failed publish did not restore previous data");
        fs::remove(obstacle);
        require(test.repository.commit("first") == 0, "commit could not retry same ID");
    }
}

void testFailedRecordSavePreservesData() {
    TestRepository test;
    test.init();

    // an invalid saved path makes record writing fail
    const auto staged = test.paths.metadataRoot() / "stage" / ".git" / "a.txt";
    test.files.createDirectories(staged.parent_path());
    test.files.writeBytesSafely(staged, {'A'});
    test.index.savePaths({".git/a.txt"});

    require(test.repository.commit("first") == 1 &&
            test.text(test.paths.headFile()).empty() &&
            test.text(test.paths.indexFile()) == ".git/a.txt\n" &&
            test.text(staged) == "A" &&
            !fs::exists(test.paths.commitDirectory("1")),
            "failed record save changed prior data");
}

} // namespace

int main() {
    try {
        testFirstAndLaterCommit();
        testRejectedCommitPreservesData();
        testFailedHeadAndCleanupPreserveData();
        testFailedRecordSavePreservesData();
        std::cout << "Commit checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Commit test failed: " << error.what() << '\n';
        return 1;
    }
}
