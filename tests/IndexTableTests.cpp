#include "IndexTable.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        return false;
    }
    return true;
}

std::string readIndex(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),
                       std::istreambuf_iterator<char>());
}

// M3-1: loadPaths() and savePaths()
bool testIndexReadWrite() {
    const auto temp = fs::temp_directory_path() / "m3-1-tests";
    fs::remove_all(temp);
    fs::create_directories(temp / ".minigit");
    std::ofstream(temp / ".minigit" / "index.txt").close();   // empty, like after init

    const minigit::RepositoryPaths paths(temp);
    minigit::FileSystem fileSystem;
    minigit::IndexTable index(paths, fileSystem);
    const auto indexFile = paths.indexFile();

    bool passed = true;

    // An empty index gives an empty list.
    passed = check(index.loadPaths().empty(), "empty index loads as empty list") && passed;

    // Unsorted, with a subfolder: saved sorted with '/' separators.
    index.savePaths({"notes.txt", "docs/a.txt"});
    passed = check(readIndex(indexFile) == "docs/a.txt\nnotes.txt\n", "paths saved sorted, one per line") && passed;
    passed = check(index.loadPaths() == std::vector<std::string>{"docs/a.txt", "notes.txt"},
                   "load returns the saved paths") && passed;

    // Repeated entries are saved once.
    index.savePaths({"b.txt", "a.txt", "b.txt"});
    passed = check(readIndex(indexFile) == "a.txt\nb.txt\n", "duplicates removed") && passed;

    // Saving an empty list empties the index.
    index.savePaths({});
    passed = check(readIndex(indexFile).empty(), "empty list gives empty index") && passed;

    // Error case: an empty path is rejected and the index is unchanged.
    index.savePaths({"keep.txt"});
    bool threw = false;
    try {
        index.savePaths({"ok.txt", ""});
    } catch (const std::runtime_error&) {
        threw = true;
    }
    passed = check(threw, "empty path throws") && passed;
    passed = check(readIndex(indexFile) == "keep.txt\n", "index unchanged after rejected save") && passed;

    // Error case: a path with \r is rejected and the index is unchanged.
    threw = false;
    try {
        index.savePaths({"ok.txt", "bad\rname.txt"});
    } catch (const std::runtime_error&) {
        threw = true;
    }
    passed = check(threw, "path with \\r throws") && passed;
    passed = check(readIndex(indexFile) == "keep.txt\n", "index unchanged after \\r path") && passed;

    // Error case: a missing index.txt throws.
    fs::remove(indexFile);
    threw = false;
    try {
        index.loadPaths();
    } catch (const std::runtime_error&) {
        threw = true;
    }
    passed = check(threw, "missing index throws") && passed;

    fs::remove_all(temp);
    return passed;
}

int main() {
    if (!testIndexReadWrite()) return 1;
    std::cout << "IndexTable tests passed\n";
    return 0;
}