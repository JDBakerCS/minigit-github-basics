#include "FileSystem.hpp"
#include "MiniGitRepository.hpp"
#include "RepositoryPaths.hpp"
#include "SnapshotStore.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Action>
void requireError(Action action, const char* message) {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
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
               ("minigit-snapshot-" + std::to_string(
                   std::chrono::steady_clock::now().time_since_epoch().count()))),
          paths(root), index(paths, files), snapshots(paths, files),
          repository(paths, files, index, snapshots) {
        fs::create_directory(root);
        require(repository.init() == 0, "init failed");
    }

    ~TestRepository() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};

minigit::SnapshotRecord firstRecord() {
    minigit::SnapshotRecord record;
    record.id = "1";
    record.message = "first\nmessage";
    record.utcTime = "2026-12-06T18:30:00Z";
    record.selectedPaths = {"docs/a.bin", "empty.txt"};
    record.files = {{"docs/a.bin", {0, 1, 255, '\n'}}, {"empty.txt", {}}};
    return record;
}

void testRoundTripAndHead() {
    TestRepository test;
    require(!test.snapshots.loadHeadId(), "new HEAD should be empty");
    require(!test.snapshots.loadHead(), "new repository should have no head record");
    require(test.snapshots.createId() == "1", "first ID should be 1");

    const auto first = firstRecord();
    test.snapshots.saveSnapshot(first);
    const auto saved = test.snapshots.loadSnapshot("1");
    require(saved.id == first.id && saved.message == first.message &&
            !saved.previousId && saved.utcTime == first.utcTime &&
            saved.selectedPaths == first.selectedPaths && saved.files == first.files,
            "first record did not round trip");
    require(!test.snapshots.loadHeadId(), "saving must not update HEAD");
    require(test.files.readBytes(test.paths.commitDirectory("1") / "parent.txt").empty(),
            "first parent should be empty");
    require(test.files.readBytes(test.paths.commitDirectory("1") / "message.txt") ==
                minigit::FileBytes(first.message.begin(), first.message.end()),
            "message file changed the message");
    require(test.files.readBytes(test.paths.commitDirectory("1") / "time.txt") ==
                minigit::FileBytes(first.utcTime.begin(), first.utcTime.end()),
            "time file changed the UTC time");
    require(test.files.readBytes(test.paths.commitDirectory("1") / "index.txt") ==
                minigit::FileBytes({'d','o','c','s','/','a','.','b','i','n','\n',
                                    'e','m','p','t','y','.','t','x','t','\n'}),
            "saved index format is wrong");

    test.snapshots.updateHead("1");
    require(test.snapshots.loadHeadId() == "1", "HEAD should be 1");
    require(test.snapshots.createId() == "2", "second ID should be 2");

    minigit::SnapshotRecord second = first;
    second.id = "2";
    second.previousId = "1";
    second.message = "second";
    second.utcTime = "2026-12-06T18:45:00Z";
    second.selectedPaths = {"docs/a.bin"};
    second.files["docs/a.bin"] = {0, 2, 255};
    test.snapshots.saveSnapshot(second);
    test.snapshots.updateHead("2");
    const auto head = test.snapshots.loadHead();
    require(head && head->id == "2" && head->previousId == "1" &&
            head->files == second.files && head->selectedPaths == second.selectedPaths,
            "second record or HEAD is wrong");
    require(test.snapshots.loadSnapshot("1").files == first.files,
            "second save changed first record");
}

void testRejectedRecords() {
    TestRepository test;
    const auto first = firstRecord();
    test.snapshots.saveSnapshot(first);
    test.snapshots.updateHead("1");

    requireError([&] { test.snapshots.saveSnapshot(first); }, "collision was accepted");
    requireError([&] { test.snapshots.loadSnapshot("2"); }, "missing record was accepted");
    requireError([&] { test.snapshots.loadSnapshot("../1"); }, "invalid ID was accepted");
    requireError([&] { test.snapshots.updateHead("2"); }, "HEAD pointed to missing record");
    require(test.snapshots.loadHeadId() == "1", "rejected update changed HEAD");

    test.files.writeBytesSafely(test.paths.headFile(), {'0','1'});
    requireError([&] { test.snapshots.loadHeadId(); }, "malformed HEAD was accepted");
    test.files.writeBytesSafely(test.paths.headFile(), {'1'});

    auto bad = first;
    bad.id = "2";
    bad.selectedPaths = {"../escape"};
    requireError([&] { test.snapshots.saveSnapshot(bad); }, "unsafe saved path accepted");
    require(!fs::exists(test.paths.commitDirectory("2")), "invalid save left a folder");

    fs::remove(test.paths.commitDirectory("1") / "time.txt");
    requireError([&] { test.snapshots.loadHead(); }, "damaged record was accepted");
    require(test.snapshots.loadHeadId() == "1", "damaged record changed HEAD");
}

void testFailedSaveCleanup() {
    TestRepository test;
    const auto first = firstRecord();
    test.snapshots.saveSnapshot(first);
    test.snapshots.updateHead("1");
    test.files.writeBytesSafely(test.paths.indexFile(), {'k','e','e','p','\n'});
    test.files.writeBytesSafely(test.paths.stageFile("keep"), {7});
    test.files.writeBytesSafely(test.paths.projectRoot() / "working.txt", {8});

    auto bad = first;
    bad.id = "2";
    bad.previousId = "1";
    bad.selectedPaths = {"a"};
    bad.files = {{"a", {1}}, {"a/b", {2}}};
    requireError([&] { test.snapshots.saveSnapshot(bad); }, "failed write was accepted");
    require(!fs::exists(test.paths.commitDirectory("2")), "failed save left partial record");
    require(test.snapshots.loadHeadId() == "1", "failed save changed HEAD");
    require(test.files.readBytes(test.paths.indexFile()) ==
                minigit::FileBytes({'k','e','e','p','\n'}), "failed save changed index");
    require(test.files.readBytes(test.paths.stageFile("keep")) ==
                minigit::FileBytes({7}), "failed save changed Stage");
    require(test.files.readBytes(test.paths.projectRoot() / "working.txt") ==
                minigit::FileBytes({8}), "failed save changed Working file");
    require(test.snapshots.loadSnapshot("1").files == first.files,
            "failed save changed existing record");
    require(test.snapshots.createId() == "2", "failed ID cannot be retried");
}

} // namespace

int main() {
    try {
        testRoundTripAndHead();
        testRejectedRecords();
        testFailedSaveCleanup();
        std::cout << "SnapshotStore tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
}
