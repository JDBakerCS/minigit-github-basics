# MiniGit — CSC350 Software Development

MiniGit is a C++17 command-line version control system that lets you initialize a local repository, stage files, save snapshots, and view commit history.

## Team Members

- James D. Baker — Team Leader
- Estefany Pena
- Talha Alom Chowdhury

## Requirements

- A C++17 compiler
- CMake 3.20 or later
- On Windows, Visual Studio 2022 with **Desktop development with C++** and the CMake tools

## Build and Test

Run these commands from the project root in Developer PowerShell.

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

GitHub Actions also builds and tests MiniGit on Windows and Ubuntu.

## Supported Commands

| Command | Description |
| --- | --- |
| `minigit init` | Creates a `.minigit` repository in the current directory. |
| `minigit add <file>` | Stages the current contents of a file. Run it again to include later edits. |
| `minigit commit -m "<message>"` | Saves a complete snapshot of tracked files using the staged changes. |
| `minigit log` | Displays commit IDs, UTC timestamps, and messages, newest first. |

## Example Usage

After building with Visual Studio, run this example from the project root in PowerShell. It creates a new demo folder and saves two versions of `notes.txt`.

```powershell
$minigit = (Resolve-Path .\build\Release\minigit.exe).Path
$demo = New-Item -ItemType Directory -Path .\MiniGitDemo -ErrorAction Stop
Push-Location $demo.FullName

& $minigit init

Set-Content notes.txt "First version"
& $minigit add notes.txt
& $minigit commit -m "Initial commit"

Set-Content notes.txt "Second version"
& $minigit add notes.txt
& $minigit commit -m "Updated notes"

& $minigit log
Pop-Location
```

The log should show `Updated notes` first, followed by `Initial commit`. Use a new folder name to repeat the demo.

## Error Handling

Successful commands return exit code `0`. Invalid commands and failed operations print a message beginning with `Error:` and return exit code `1`.

## Project Resources

- [Storage Format](docs/storage-format.md)
- [Project Board](https://github.com/users/JDBakerCS/projects/5/views/1)
- [Milestones](https://github.com/JDBakerCS/minigit-github-basics/milestones)
- [GitHub Actions](https://github.com/JDBakerCS/minigit-github-basics/actions)
