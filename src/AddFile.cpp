#include "MiniGitRepository.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace minigit {

int MiniGitRepository::addFile(const std::string& argument) {
    try {
        if (!paths_.isInitialized()) {
            throw std::runtime_error("Not a MiniGit repository.");
        }

        // check the path before changing the stage or index
        const std::string relativePath = paths_.safeRelativeFile(argument);
        // the index stores one path per line
        if (relativePath.find('\n') != std::string::npos ||
            relativePath.find('\r') != std::string::npos) {
            throw std::runtime_error("File path contains a line break.");
        }

        const auto source = paths_.projectRoot() / relativePath;
        if (!fileSystem_.isRegularFile(source)) {
            throw std::runtime_error("File does not exist or is not a regular file.");
        }

        auto selectedPaths = index_.loadPaths();
        const auto stagedFile = paths_.stageFile(relativePath);
        const bool alreadyStaged = std::filesystem::exists(stagedFile);
        if (alreadyStaged && !fileSystem_.isRegularFile(stagedFile)) {
            throw std::runtime_error("Stage path is not a regular file.");
        }
        // keep the old staged bytes in case saving the index fails
        FileBytes previousBytes;
        if (alreadyStaged) {
            previousBytes = fileSystem_.readBytes(stagedFile);
        }

        // remember new folders so a failed add can remove them
        std::vector<std::filesystem::path> newFolders;
        const auto stageRoot = paths_.metadataRoot() / "stage";
        for (auto folder = stagedFile.parent_path(); folder != stageRoot;
             folder = folder.parent_path()) {
            if (!std::filesystem::exists(folder)) {
                newFolders.push_back(folder);
            }
        }

        bool copied = false;
        try {
            fileSystem_.createDirectories(stagedFile.parent_path());
            // stage the current bytes then record the path in the index
            fileSystem_.copy(source, stagedFile);
            copied = true;
            selectedPaths.push_back(relativePath);
            index_.savePaths(selectedPaths);
        } catch (...) {
            try {
                // put the stage back the way it was before this add
                if (copied) {
                    if (alreadyStaged) {
                        fileSystem_.writeBytesSafely(stagedFile, previousBytes);
                    } else {
                        fileSystem_.remove(stagedFile);
                    }
                }
                for (const auto& folder : newFolders) {
                    std::filesystem::remove(folder); // remove only an empty folder
                }
            } catch (const std::exception& rollbackError) {
                throw std::runtime_error(std::string("Add failed and Stage could not be restored: ") +
                                         rollbackError.what());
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
