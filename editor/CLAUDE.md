# Editor: this fork's additions

## Editor: drag-and-drop onto lists goes through one resolver

`editor/inspector/editor_collection_drop.{h,cpp}` turns dragged files/folders, a resource, or nodes into values for a
slot type (resources by class, nodes, relative NodePaths, paths honouring file hints, and `uid://` for
`@export_file`). `EditorPropertyArray`, `EditorPropertyDictionary`, `EditorInspectorArray` (property arrays) and the
Autoload, Localization, audio bus effect, and Animation Library lists all use it; a new list-like UI should too, so
every list accepts the same drops. Test with `tests/editor_drop/run.sh` (real drags in a windowed editor under Xvfb;
a `--headless` editor has a 2x2 viewport and cannot be driven through its UI: §3 trap 33). Details: §4.31.

## Update check

- **Editor update check**: `EngineUpdateLabel` asks this fork's GitHub releases (`FORK_RELEASES_REPO`), not
  godotengine.org; a release is newer when its `main-<sha>` commit is not the build's and was committed later
  (`webgpu_notes/TASKS.md` §4.45). Keep the release workflow's `main-<sha>` tags and `godot-webgpu-*-<version>` asset
  names, or the check finds no release. `.github/workflows/release_tag.yml` puts the tag back if GitHub publishes a draft as
  `untagged-...`, as happened twice; a commit in the release's name is the editor's fallback.
- **Templates from another build**: `ExportTemplateUpdater` (`editor/export/export_template_updater.h`) finds installed templates
  without this editor's commit and replaces them from the editor's own release: at editor start
  (`network/connection/update_export_templates`), before an export whose baked shaders would not load, and with
  `--update-export-templates`. A local build has no release, so it only says so. To try it live, replace the 40-digit commit in a
  copy of the editor binary with a release's.
- **The fork's name** is Estragon since January 2027: `GODOT_FORK_NAME` (`core/version.h`) in window titles, `misc/logo/estragon_*`.
  `GODOT_VERSION_NAME`, the repository, the release file names, and the `.webgpu` version suffix stay: baked shader keys, driver
  profiles, and the update check of editors people already have depend on them.
