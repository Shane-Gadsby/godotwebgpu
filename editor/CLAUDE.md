# Editor: this fork's additions

## Editor: drag-and-drop onto lists goes through one resolver

`editor/inspector/editor_collection_drop.{h,cpp}` turns dragged files/folders, a resource or nodes into values for a
slot type (resources by class, nodes, relative NodePaths, paths honouring file hints and `uid://` for
`@export_file`). `EditorPropertyArray`, `EditorPropertyDictionary`, `EditorInspectorArray` (property arrays) and the
Autoload, Localization, audio bus effect and Animation Library lists all use it; a new list-like UI should too, so
every list accepts the same drops. Test with `tests/editor_drop/run.sh` (real drags in a windowed editor under Xvfb;
a `--headless` editor has a 2x2 viewport and cannot be driven through its UI: §3 trap 33). Details: §4.31.

## Update check

- **Editor update check**: `EngineUpdateLabel` asks this fork's GitHub releases (`FORK_RELEASES_REPO`), not
  godotengine.org; a release is newer when its `main-<sha>` commit is not the build's and was committed later
  (`webgpu_notes/TASKS.md` §4.45). Keep the release workflow's `main-<sha>` tags and `godot-webgpu-*-<version>` asset
  names, or the check finds no release.
