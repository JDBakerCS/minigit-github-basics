#include "MiniGitRepository.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// the index methods are still being built on another branch
// this test version lets the add tests run before the index work is merged
#ifdef MINIGIT_M3_INDEX_TEST_SHIM
namespace {
bool failNextIndexSave = false;
}

namespace minigit {
std::vector<std::string> IndexTable::loadPaths() const {
    const auto bytes = fileSystem_.readBytes(indexFile_);
    std::istringstream input(std::string(bytes.begin(), bytes.end()));
    std::vector<std::string> paths;
    std::string path;
    while (std::getline(input, path)) {
        paths.push_back(path);
    }
    return paths;
}

void IndexTable::savePaths(const std::vector<std::string>& entries) {
    // simulate one failed index write to check the rollback
    if (failNextIndexSave) {
        failNextIndexSave = false;
        throw std::runtime_error("Test index write failure.");
    }
    auto paths = entries;
    for (auto& path : paths) {
        if (path.empty() || path.find_first_of("\r\n") != std::string::npos) {
            throw std::runtime_error("Invalid index path.");
        }
        std::replace(path.begin(), path.end(), '\\', '/');
    }
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    std::string content;
    for (const auto& path : paths) {
        content += path + '\n';
    }
    fileSystem_.writeBytesSafely(indexFile_, FileBytes(content.begin(), content.end()));
}
} // namespace minigit
#endif

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

struct TemporaryProject {
    fs::path root;

    TemporaryProject() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 100; ++attempt) {
            auto candidate = fs::temp_directory_path() /
                ("minigit-add-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (fs::create_directory(candidate)) {
                root = candidate;
                return;
            }
        }
        throw std::runtime_error("Could not create a temporary project.");
    }

    ~TemporaryProject() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};

struct TestRepository {
    minigit::RepositoryPaths paths;
    minigit::FileSystem files;
    minigit::IndexTable index;
    minigit::SnapshotStore snapshots;
    minigit::MiniGitRepository repository;

    explicit TestRepository(const fs::path& root)
        : paths(root), index(paths, files), snapshots(paths, files),
          repository(paths, files, index, snapshots) {}

    void init() {
        require(repository.init() == 0, "Test repository init failed.");
    }
};

std::string readText(const fs::path& path) {
    const auto bytes = minigit::FileSystem{}.readBytes(path);
    return std::string(bytes.begin(), bytes.end());
}

void writeText(const fs::path& path, const std::string& content) {
    minigit::FileSystem{}.writeBytesSafely(
        path, minigit::FileBytes(content.begin(), content.end()));
}

struct AddResult {
    int code;
    std::string error;
};

AddResult runAdd(minigit::MiniGitRepository& repository,
                 const std::string& path) {
    std::ostringstream error;
    auto* previousError = std::cerr.rdbuf(error.rdbuf());
    const int code = repository.addFile(path);
    std::cerr.rdbuf(previousError);
    return {code, error.str()};
}

void testNewAndRepeatedFile() {
    TemporaryProject project;
    TestRepository test(project.root);
    test.init();
    // the zero byte checks that add copies file bytes rather than only text
    writeText(project.root / "notes.txt", std::string("one\0two", 7));

    require(test.repository.addFile("notes.txt") == 0, "New file add failed.");
    require(test.files.readBytes(test.paths.stageFile("notes.txt")) ==
                test.files.readBytes(project.root / "notes.txt"),
            "New file did not preserve exact bytes.");
    require(readText(test.paths.indexFile()) == "notes.txt\n", "Index is wrong after add.");

    require(test.repository.addFile("notes.txt") == 0, "Repeated add failed.");
    require(readText(test.paths.indexFile()) == "notes.txt\n", "Repeated add duplicated index entry.");

    writeText(project.root / "notes.txt", "changed");
    require(test.repository.addFile("notes.txt") == 0, "Changed add failed.");
    require(readText(test.paths.stageFile("notes.txt")) == "changed" &&
                readText(test.paths.indexFile()) == "notes.txt\n",
            "Changed add did not replace Stage without a duplicate.");
    require(fs::is_empty(test.paths.headFile()) &&
                fs::is_empty(test.paths.metadataRoot() / "commits"),
            "Add changed HEAD or commits.");
}

void testSubfolder() {
    TemporaryProject project;
    TestRepository test(project.root);
    test.init();
    fs::create_directory(project.root / "docs");
    writeText(project.root / "docs" / "a.txt", "nested");
    writeText(project.root / "z.txt", "last");

    require(test.repository.addFile("z.txt") == 0 &&
                test.repository.addFile("docs/a.txt") == 0,
            "Subfolder add failed.");
    require(readText(test.paths.stageFile("docs/a.txt")) == "nested" &&
                readText(test.paths.indexFile()) == "docs/a.txt\nz.txt\n",
            "Subfolder Stage or sorted index is wrong.");
}

void testRejectedPaths() {
    TemporaryProject project;
    TestRepository test(project.root);
    writeText(project.root / "notes.txt", "working");
    const auto notInitialized = runAdd(test.repository, "notes.txt");
    require(notInitialized.code == 1 &&
                notInitialized.error.find("Error:") != std::string::npos,
            "Add accepted an uninitialized repository.");
    test.init();
    require(test.repository.addFile("notes.txt") == 0, "Setup add failed.");
    fs::create_directory(project.root / "folder");

    for (const std::string path : {"", "missing.txt", "folder", "../outside.txt",
                                   ".minigit/HEAD", "bad\nname.txt"}) {
        const auto result = runAdd(test.repository, path);
        require(result.code == 1 &&
                    result.error.find("Error:") != std::string::npos,
                "Add accepted an invalid path without Error: output.");
        require(readText(test.paths.indexFile()) == "notes.txt\n" &&
                    readText(test.paths.stageFile("notes.txt")) == "working" &&
                    readText(project.root / "notes.txt") == "working",
                "Rejected path changed existing data.");
    }
}

void testFailedStageCopyPreservesData() {
    TemporaryProject project;
    TestRepository test(project.root);
    test.init();
    writeText(project.root / "notes.txt", "old");
    require(test.repository.addFile("notes.txt") == 0, "Setup add failed.");
    writeText(project.root / "notes.txt", "new");

    auto blockedWorkspace = test.paths.stageFile("notes.txt");
    blockedWorkspace += ".tmp";
    // the file system uses this folder while copying and an existing one causes failure
    fs::create_directory(blockedWorkspace);
    const auto result = runAdd(test.repository, "notes.txt");
    require(result.code == 1 &&
                result.error.find("Error:") != std::string::npos &&
                readText(test.paths.stageFile("notes.txt")) == "old" &&
                readText(test.paths.indexFile()) == "notes.txt\n" &&
                readText(project.root / "notes.txt") == "new",
            "Failed Stage copy changed prior data.");
}

#ifdef MINIGIT_M3_INDEX_TEST_SHIM
void testFailedIndexWriteRestoresStage() {
    TemporaryProject project;
    TestRepository test(project.root);
    test.init();
    writeText(project.root / "notes.txt", "old");
    require(test.repository.addFile("notes.txt") == 0, "Setup add failed.");
    writeText(project.root / "notes.txt", "new");
    failNextIndexSave = true;
    const auto failedExisting = runAdd(test.repository, "notes.txt");
    require(failedExisting.code == 1 &&
                failedExisting.error.find("Error:") != std::string::npos,
            "Failed index update did not return failure.");
    require(readText(test.paths.stageFile("notes.txt")) == "old" &&
                readText(test.paths.indexFile()) == "notes.txt\n" &&
                readText(project.root / "notes.txt") == "new",
            "Failed index update changed prior data.");

    fs::create_directory(project.root / "docs");
    writeText(project.root / "docs/a.txt", "new file");
    failNextIndexSave = true;
    const auto failedNew = runAdd(test.repository, "docs/a.txt");
    require(failedNew.code == 1 &&
                failedNew.error.find("Error:") != std::string::npos,
            "Failed nested index update did not return failure.");
    require(!fs::exists(test.paths.stageFile("docs/a.txt")) &&
                !fs::exists(test.paths.metadataRoot() / "stage/docs") &&
                readText(test.paths.indexFile()) == "notes.txt\n",
            "Failed add left new Stage content or folders.");
}
#endif

} // namespace

int main() {
    try {
        testNewAndRepeatedFile();
        testSubfolder();
        testRejectedPaths();
        testFailedStageCopyPreservesData();
#ifdef MINIGIT_M3_INDEX_TEST_SHIM
        testFailedIndexWriteRestoresStage();
#endif
        std::cout << "Add file checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Add file test failed: " << error.what() << '\n';
        return 1;
    }
}
