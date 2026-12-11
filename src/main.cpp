#include "FileSystem.hpp"
#include "IndexTable.hpp"
#include "MiniGitRepository.hpp"
#include "RepositoryPaths.hpp"
#include "SnapshotStore.hpp"
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    const char* usage =
        "Usage: minigit init | minigit add <file> | "
        "minigit commit -m \"<message>\" | minigit log";

    if (argc < 2) {
        std::cerr << "Error: missing command. " << usage << '\n';
        return 1;
    }

    const std::string command = argv[1];
    if (command != "init" && command != "add" &&
        command != "commit" && command != "log") {
        std::cerr << "Error: unsupported command '" << command
                  << "'. " << usage << '\n';
        return 1;
    }

    if ((command == "init" || command == "log") && argc != 2) {
        std::cerr << "Error: too many arguments for '" << command
                  << "'. Usage: minigit " << command << '\n';
        return 1;
    }

    if (command == "add" && argc != 3) {
        std::cerr << "Error: 'add' requires exactly one file. Usage: minigit add <file>\n";
        return 1;
    }

    if (command == "commit" && (argc != 4 || std::string(argv[2]) != "-m")) {
        std::cerr << "Error: 'commit' requires -m and one message. "
                     "Usage: minigit commit -m \"<message>\"\n";
        return 1;
    }

    try {
        minigit::RepositoryPaths paths(std::filesystem::current_path());
        minigit::FileSystem fileSystem;
        minigit::IndexTable index(paths, fileSystem);
        minigit::SnapshotStore snapshots(paths, fileSystem);
        minigit::MiniGitRepository repository(paths, fileSystem, index, snapshots);

        if (command == "add") {
            return repository.addFile(argv[2]);
        }
        if (command == "commit") {
            return repository.commit(argv[3]);
        }
        if (command == "log") {
            return repository.log();
        }

        return repository.init();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}