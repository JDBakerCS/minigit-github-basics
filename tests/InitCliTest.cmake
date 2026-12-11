cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED MINIGIT_EXECUTABLE OR NOT EXISTS "${MINIGIT_EXECUTABLE}")
    message(FATAL_ERROR "The minigit executable was not provided.")
endif()

if(NOT DEFINED TEST_BASE OR NOT IS_DIRECTORY "${TEST_BASE}")
    message(FATAL_ERROR "The test base directory was not provided.")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef suffix)
set(testRoot "${TEST_BASE}/minigit-init-test-${suffix}")
file(MAKE_DIRECTORY "${testRoot}")

function(runMinigit project expectedCode expectedText)
    execute_process(
        COMMAND "${MINIGIT_EXECUTABLE}" ${ARGN}
        WORKING_DIRECTORY "${project}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
    )
    if(NOT "${result}" STREQUAL "${expectedCode}")
        message(FATAL_ERROR "minigit ${ARGN} exited ${result}, expected ${expectedCode}: ${output}${error}")
    endif()
    if(NOT "${expectedText}" STREQUAL "")
        string(FIND "${output}${error}" "${expectedText}" position)
        if(position EQUAL -1)
            message(FATAL_ERROR "minigit ${ARGN} did not print '${expectedText}': ${output}${error}")
        endif()
    endif()
endfunction()

function(checkText path expected)
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "Missing file: ${path}")
    endif()
    file(READ "${path}" actual)
    if(NOT "${actual}" STREQUAL "${expected}")
        message(FATAL_ERROR "File changed: ${path}")
    endif()
endfunction()

function(checkSameBytes source staged)
    file(SHA256 "${source}" sourceHash)
    file(SHA256 "${staged}" stagedHash)
    if(NOT sourceHash STREQUAL stagedHash)
        message(FATAL_ERROR "Staged bytes differ from ${source}")
    endif()
endfunction()

function(snapshotTree project output)
    file(GLOB_RECURSE entries LIST_DIRECTORIES true RELATIVE "${project}" "${project}/*")
    list(SORT entries)
    set(snapshot "")
    foreach(entry IN LISTS entries)
        set(path "${project}/${entry}")
        if(IS_DIRECTORY "${path}")
            string(APPEND snapshot "directory ${entry}\n")
        else()
            file(SHA256 "${path}" hash)
            string(APPEND snapshot "file ${entry} ${hash}\n")
        endif()
    endforeach()
    set("${output}" "${snapshot}" PARENT_SCOPE)
endfunction()

function(checkMetadataEntries project)
    set(metadata "${project}/.minigit")
    file(GLOB entries RELATIVE "${metadata}" "${metadata}/*")
    list(SORT entries)
    if(NOT "${entries}" STREQUAL "HEAD;commits;index.txt;stage")
        message(FATAL_ERROR "Unexpected metadata entries: ${entries}")
    endif()
endfunction()

function(checkEmptyLayout project)
    set(metadata "${project}/.minigit")
    if(NOT IS_DIRECTORY "${metadata}/stage" OR
       NOT IS_DIRECTORY "${metadata}/commits")
        message(FATAL_ERROR "Missing metadata directory in ${project}")
    endif()
    checkMetadataEntries("${project}")
    checkText("${metadata}/HEAD" "")
    checkText("${metadata}/index.txt" "")
    file(GLOB stageEntries "${metadata}/stage/*")
    file(GLOB commitEntries "${metadata}/commits/*")
    if(stageEntries OR commitEntries)
        message(FATAL_ERROR "New repository contains staged files or commits.")
    endif()
endfunction()

# A new empty project gets exactly the agreed metadata layout.
set(emptyProject "${testRoot}/empty")
file(MAKE_DIRECTORY "${emptyProject}")
runMinigit("${emptyProject}" 0 "Initialized" init)
checkEmptyLayout("${emptyProject}")

# Init must leave ordinary Working files alone.
set(workingProject "${testRoot}/working")
file(MAKE_DIRECTORY "${workingProject}")
file(WRITE "${workingProject}/notes.txt" "Working data\n")
runMinigit("${workingProject}" 0 "Initialized" init)
checkEmptyLayout("${workingProject}")
checkText("${workingProject}/notes.txt" "Working data\n")

# A valid repository with data is a no-op on repeated init.
set(metadata "${workingProject}/.minigit")
file(WRITE "${metadata}/HEAD" "7")
file(WRITE "${metadata}/index.txt" "notes.txt\n")
file(WRITE "${metadata}/stage/notes.txt" "STAGED")
file(MAKE_DIRECTORY "${metadata}/commits/7")
file(WRITE "${metadata}/commits/7/message.txt" "Saved")
runMinigit("${workingProject}" 0 "Already" init)
checkMetadataEntries("${workingProject}")
checkText("${metadata}/HEAD" "7")
checkText("${metadata}/index.txt" "notes.txt\n")
checkText("${metadata}/stage/notes.txt" "STAGED")
checkText("${metadata}/commits/7/message.txt" "Saved")
checkText("${workingProject}/notes.txt" "Working data\n")

# Missing HEAD is an error and must not be repaired.
file(REMOVE "${metadata}/HEAD")
runMinigit("${workingProject}" 1 "Error:" init)
if(EXISTS "${metadata}/HEAD")
    message(FATAL_ERROR "Init repaired a missing HEAD.")
endif()
checkText("${metadata}/index.txt" "notes.txt\n")
checkText("${metadata}/stage/notes.txt" "STAGED")
checkText("${metadata}/commits/7/message.txt" "Saved")
checkText("${workingProject}/notes.txt" "Working data\n")

# Invalid command lines do not create metadata or change Working files.
set(argumentsProject "${testRoot}/arguments")
file(MAKE_DIRECTORY "${argumentsProject}")
file(WRITE "${argumentsProject}/notes.txt" "Keep this file\n")
runMinigit("${argumentsProject}" 1 "Error:")
runMinigit("${argumentsProject}" 1 "Error:" status)
runMinigit("${argumentsProject}" 1 "Error:" init extra)
runMinigit("${argumentsProject}" 1 "Error:" add)
runMinigit("${argumentsProject}" 1 "Error:" add notes.txt extra.txt)
runMinigit("${argumentsProject}" 1 "Error: 'commit' requires -m" commit -m)
runMinigit("${argumentsProject}" 1 "Error: 'commit' requires -m" commit --message "First commit")
runMinigit("${argumentsProject}" 1 "Error: 'commit' requires -m" commit -m "First commit" extra)
runMinigit("${argumentsProject}" 1 "Error: too many arguments for 'log'" log extra)
if(EXISTS "${argumentsProject}/.minigit")
    message(FATAL_ERROR "Invalid command created metadata.")
endif()
checkText("${argumentsProject}/notes.txt" "Keep this file\n")

# Exercise add through the executable with a nested file and a filename with a space.
set(addProject "${testRoot}/add")
set(addMetadata "${addProject}/.minigit")
file(MAKE_DIRECTORY "${addProject}/docs")
file(WRITE "${addProject}/my notes.txt" "Working data\n")
string(ASCII 1 13 10 127 sampleBytes)
file(WRITE "${addProject}/docs/sample.dat" "${sampleBytes}")
snapshotTree("${addProject}" beforeInit)
runMinigit("${addProject}" 1 "Error:" add "my notes.txt")
snapshotTree("${addProject}" afterRejectedAdd)
if(NOT beforeInit STREQUAL afterRejectedAdd)
    message(FATAL_ERROR "Add changed the uninitialized project.")
endif()

runMinigit("${addProject}" 0 "Initialized" init)
runMinigit("${addProject}" 0 "" add "my notes.txt")
checkSameBytes("${addProject}/my notes.txt" "${addMetadata}/stage/my notes.txt")
checkText("${addMetadata}/index.txt" "my notes.txt\n")

# Add a path that sorts before the first entry, then add it again.
runMinigit("${addProject}" 0 "" add "docs/sample.dat")
checkSameBytes("${addProject}/docs/sample.dat" "${addMetadata}/stage/docs/sample.dat")
checkText("${addMetadata}/index.txt" "docs/sample.dat\nmy notes.txt\n")
runMinigit("${addProject}" 0 "" add "docs/sample.dat")
checkText("${addMetadata}/index.txt" "docs/sample.dat\nmy notes.txt\n")

file(APPEND "${addProject}/docs/sample.dat" "Updated")
runMinigit("${addProject}" 0 "" add "docs/sample.dat")
checkSameBytes("${addProject}/docs/sample.dat" "${addMetadata}/stage/docs/sample.dat")
checkText("${addMetadata}/index.txt" "docs/sample.dat\nmy notes.txt\n")

# Check the working files and the entire metadata tree after each rejected command.
file(WRITE "${testRoot}/outside.txt" "Outside the project\n")
snapshotTree("${testRoot}" beforeErrors)
foreach(rejectedPath IN ITEMS missing.txt docs ../outside.txt .minigit/index.txt)
    runMinigit("${addProject}" 1 "Error:" add "${rejectedPath}")
    snapshotTree("${testRoot}" afterError)
    if(NOT beforeErrors STREQUAL afterError)
        message(FATAL_ERROR "Rejected add changed data: ${rejectedPath}")
    endif()
endforeach()

checkText("${addMetadata}/HEAD" "")

# Commit and log require an initialized repository.
set(commitProject "${testRoot}/commit-log")
file(MAKE_DIRECTORY "${commitProject}")
runMinigit("${commitProject}" 1 "Error:" commit -m "Outside repo")
runMinigit("${commitProject}" 1 "Error:" log)
if(EXISTS "${commitProject}/.minigit")
    message(FATAL_ERROR "A command outside a repository created metadata.")
endif()

# An empty stage cannot be committed, and a new repo has no history.
runMinigit("${commitProject}" 0 "Initialized" init)
runMinigit("${commitProject}" 1 "Error:" commit -m "Empty stage")
runMinigit("${commitProject}" 0 "No commits yet" log)
checkEmptyLayout("${commitProject}")

# Save two commits and read their IDs and UTC times from the saved records.
set(commitMetadata "${commitProject}/.minigit")

file(WRITE "${commitProject}/notes.txt" "First version\n")
runMinigit("${commitProject}" 0 "" add notes.txt)

# Pass an explicit empty argument because expanding ARGN drops it.
snapshotTree("${commitProject}" beforeEmptyMessage)
execute_process(
    COMMAND "${MINIGIT_EXECUTABLE}" commit -m ""
    WORKING_DIRECTORY "${commitProject}"
    RESULT_VARIABLE emptyMessageResult
    ERROR_VARIABLE emptyMessageError
)
if(NOT "${emptyMessageResult}" STREQUAL "1" OR
   NOT "${emptyMessageError}" MATCHES "Error: Commit message must not be empty")
    message(FATAL_ERROR "Expected commit -m with an empty message to fail: ${emptyMessageError}")
endif()
snapshotTree("${commitProject}" afterEmptyMessage)
if(NOT beforeEmptyMessage STREQUAL afterEmptyMessage)
    message(FATAL_ERROR "A rejected empty commit message changed repository files.")
endif()

runMinigit("${commitProject}" 0 "" commit -m "First CLI commit")
file(READ "${commitMetadata}/HEAD" firstId)
string(STRIP "${firstId}" firstId)
file(READ "${commitMetadata}/commits/${firstId}/time.txt" firstTime)
string(STRIP "${firstTime}" firstTime)

file(WRITE "${commitProject}/notes.txt" "Second version\n")
runMinigit("${commitProject}" 0 "" add notes.txt)
runMinigit("${commitProject}" 0 "" commit -m "Second CLI commit")
file(READ "${commitMetadata}/HEAD" secondId)
string(STRIP "${secondId}" secondId)
file(READ "${commitMetadata}/commits/${secondId}/time.txt" secondTime)
string(STRIP "${secondTime}" secondTime)

if("${firstId}" STREQUAL "" OR "${secondId}" STREQUAL "" OR
   "${firstId}" STREQUAL "${secondId}" OR
   "${firstTime}" STREQUAL "" OR "${secondTime}" STREQUAL "")
    message(FATAL_ERROR "Expected distinct commit IDs and saved UTC times.")
endif()

# Verify both log entries, newest first.
execute_process(
    COMMAND "${MINIGIT_EXECUTABLE}" log
    WORKING_DIRECTORY "${commitProject}"
    RESULT_VARIABLE logResult
    OUTPUT_VARIABLE logOutput
    ERROR_VARIABLE logError
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT "${logResult}" STREQUAL "0")
    message(FATAL_ERROR "minigit log exited ${logResult}: ${logOutput}${logError}")
endif()

string(REPLACE "\r\n" "\n" logOutput "${logOutput}")
string(REPLACE "\n" ";" logLines "${logOutput}")
list(LENGTH logLines lineCount)
if(NOT lineCount EQUAL 2)
    message(FATAL_ERROR "Expected two log entries: ${logOutput}")
endif()

list(GET logLines 0 newestLine)
list(GET logLines 1 oldestLine)

foreach(expectedText IN ITEMS "${secondId}" "${secondTime}" "Second CLI commit")
    string(FIND "${newestLine}" "${expectedText}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Newest log entry is missing '${expectedText}': ${newestLine}")
    endif()
endforeach()

foreach(expectedText IN ITEMS "${firstId}" "${firstTime}" "First CLI commit")
    string(FIND "${oldestLine}" "${expectedText}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Oldest log entry is missing '${expectedText}': ${oldestLine}")
    endif()
endforeach()

file(REMOVE_RECURSE "${testRoot}")