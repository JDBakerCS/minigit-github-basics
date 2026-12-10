cmake_minimum_required(VERSION 3.20)
project(MiniGitWeek1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(minigit_paths
    src/PathLab.cpp
    src/RepositoryPaths.cpp
    src/FileSystem.cpp
    src/IndexTable.cpp
    src/SnapshotStore.cpp
    src/MiniGitRepository.cpp
    src/AddFile.cpp
    src/Commit.cpp
    src/Log.cpp
)

target_include_directories(minigit_paths PUBLIC include)

add_executable(minigit src/main.cpp)
target_link_libraries(minigit PRIVATE minigit_paths)

include(CTest)
if(BUILD_TESTING)
    add_executable(path_lab_tests tests/PathLabTests.cpp)
    target_link_libraries(path_lab_tests PRIVATE minigit_paths)
    add_test(NAME path_lab_tests COMMAND path_lab_tests)

    add_executable(repository_paths_tests tests/RepositoryPathsTests.cpp)
    target_link_libraries(repository_paths_tests PRIVATE minigit_paths)
    add_test(NAME repository_paths_tests COMMAND repository_paths_tests)

    add_executable(file_system_tests tests/FileSystemTests.cpp)
    target_link_libraries(file_system_tests PRIVATE minigit_paths)
    add_test(NAME file_system_tests COMMAND file_system_tests)

    add_executable(interface_headers_tests tests/InterfaceHeadersTests.cpp)
    target_link_libraries(interface_headers_tests PRIVATE minigit_paths)
    add_test(NAME interface_headers_tests COMMAND interface_headers_tests)

    add_executable(initialization_tests tests/InitializationTests.cpp)
    target_link_libraries(initialization_tests PRIVATE minigit_paths)
    add_test(NAME initialization_tests COMMAND initialization_tests)

    add_executable(index_table_tests tests/IndexTableTests.cpp)
    target_link_libraries(index_table_tests PRIVATE minigit_paths)
    add_test(NAME index_table_tests COMMAND index_table_tests)

    add_executable(add_file_tests tests/AddFileTests.cpp)
    target_link_libraries(add_file_tests PRIVATE minigit_paths)
    add_test(NAME add_file_tests COMMAND add_file_tests)

    add_executable(snapshot_store_tests tests/SnapshotStoreTests.cpp)
    target_link_libraries(snapshot_store_tests PRIVATE minigit_paths)
    add_test(NAME snapshot_store_tests COMMAND snapshot_store_tests)

    add_executable(commit_tests tests/CommitTests.cpp)
    target_link_libraries(commit_tests PRIVATE minigit_paths)
    add_test(NAME commit_tests COMMAND commit_tests)

    add_executable(log_tests tests/LogTests.cpp)
    target_link_libraries(log_tests PRIVATE minigit_paths)
    add_test(NAME log_tests COMMAND log_tests)

    add_test(NAME minigit_init_integration
        COMMAND ${CMAKE_COMMAND}
            "-DMINIGIT_EXECUTABLE=$<TARGET_FILE:minigit>"
            "-DTEST_BASE=${CMAKE_CURRENT_BINARY_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/InitCliTest.cmake")
endif()