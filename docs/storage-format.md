# MiniGit storage format

Paths are relative to `.minigit/`, which `init` creates.

## What `init` creates
`init` creates `.minigit/` and these four entries, all empty. It creates no snapshot.
- `stage/` (empty folder)
- `commits/` (empty folder)
- `index.txt` (empty file)
- `HEAD` (empty file)

Running `init` in a valid repository prints a message and changes nothing.

## Every file and folder

| Path | Contents | Changed by |
|---|---|---|
| `stage/` | Selected bytes under relative paths | `add` writes; `commit` clears after successful publication |
| `commits/` | Saved snapshots | `commit` adds; `status` and `log` read |
| `index.txt` | Selected paths: one project-relative path per line, each ending in `\n`, sorted, no duplicates, `/` separators. Empty means nothing is staged. | `add` updates; `commit` clears |
| `HEAD` | Latest snapshot ID; empty means no commits | `commit` updates; `status` and `log` read |
| `commits/<id>/` | Record metadata and complete snapshot; absent until the first commit | `commit` creates; `status` and `log` read through SnapshotStore |
| `commits/<id>/files/<relativePath>` | Exact recorded bytes (existing `committedFile()` location) | `commit` writes; snapshot readers read |
| `commits/<id>/parent.txt` | Previous ID, or empty for the first commit | `commit` writes; `log` reads |
| `commits/<id>/message.txt` | Exact message bytes | `commit` writes; `log` reads |
| `commits/<id>/time.txt` | UTC time in `YYYY-MM-DDTHH:MM:SSZ` form | `commit` writes; `log` reads |
| `commits/<id>/index.txt` | Copy of the selected paths at commit time | `commit` writes; record readers read |

## index.txt format
- One project-relative path per line, each line ending in `\n`.
- Sorted, with no duplicates.
- Always uses `/` between folders, on every platform (for example `docs/notes.txt`).
- An empty file means nothing is staged.

## Rules
- An empty `HEAD` means there are no commits yet.
- Record metadata is kept separate from user file paths, so their names cannot collide.
- Commit IDs are positive decimal numbers without leading zeroes. The first is `1`; later IDs advance from the number in `HEAD`. A non-empty `HEAD` contains only the current ID, with no newline.
- A saved index uses the same format as the live index. A complete record includes every tracked file, including unchanged files. Saving a record leaves the live HEAD, index, Stage, and Working files alone.
