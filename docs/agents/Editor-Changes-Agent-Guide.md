# Editor changes: agent guide

For an AI coding agent that drives the fork's editor (windowed or headless) or edits the files it manages: `project.godot`,
`.html` and `.css` pages, scripts, export presets.

- **Scope:** only what differs from official Godot 4.8 and what an agent trips over. The editor's ordinary behaviour is official
  Godot's. How the HTML UI editor works inside is in the HTML UI guide (`modules/html_ui/docs/HTML-UI-Agent-Guide.md`).
- **Last checked against:** commit `283b19100ab` (editor build `661bade8a`), 2026-12-22. The checker greps the source for every
  setting, option, and string named in a `check:source` list and checks the `check:api` and `check:settings` lists against the
  running editor.
- **Human docs:** wiki [Editor Default Folders](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Engine-Additions-Editor-Default-Folders),
  [Drag and Drop onto Lists](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Engine-Additions-Drag-and-Drop-onto-Lists),
  [Script Editor Input](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Engine-Additions-Script-Editor-Input),
  [HTML + CSS UI Editor](https://github.com/Shane-Gadsby/godotwebgpu/wiki/HTML-CSS-UI-Editor); docs site
  <https://shane-gadsby.github.io/estragon-docs/> ("Differences from official Godot", "Default folders", "Exporting projects").
- **Tests in the repo:** `tests/editor_drop/run.sh`, `tests/default_folders/run.sh`, `tests/html_ui_designer/run.sh` (all windowed,
  under Xvfb), `tests/braced_gdscript/script_dialog/run.sh`, `webgpu_tests/CATALOGUE.md` for the rest.

## Rules

1. **Never drive a `--headless` editor through its UI.** Its viewport is 2x2 and nothing lays out. Scripts (`-s`), `--import`,
   `--export-release`, `--check-only`, `--gdscript-format`, `--gdscript-convert`, and `--test` are fine headless. Anything that
   opens a window runs on a hidden display: `xvfb-run -a -s "-screen 0 1920x1080x24" <command>`.
2. **Isolate the editor's config in every test.** Point `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, and `XDG_CACHE_HOME` at a temp folder, or
   a harness will overwrite the user's editor settings and game window settings.
3. **Edit `.html` and `.css` with minimal text patches, never by parsing and re-serialising.** The editor's **UI** screen does
   this, and so should your tools: change only the bytes that change, keep comments, blank lines, indentation, quote style,
   attribute order, and line endings. A diff of a UI edit should show only what you meant to change.
4. **Do not hand-edit what the editor owns:** `.uid` files, `.import` files, and `.godot/`. Rename and move files through the
   editor (or its FileSystem dock) so UIDs, scenes, and autoloads follow.
5. **A new project is not a stock one.** See "New projects".
6. **A `.gdb` script is a script.** Everything that lists, formats, exports, or opens GDScript files handles `.gdb` too. See the
   braced GDScript guide.
7. **After an engine update, rebuild export templates** (MetaHuman scenes are imported again by themselves) from the same tree as the editor; a
   template from another commit's shader toolchain loads no baked shaders (see the web guide).

## New projects

A project made by the project manager, or an empty `project.godot` opened by the editor, is written with these settings (they do not
change an existing project): `physics/3d/physics_engine = "Box3D Physics"` (official 4.8 writes Jolt), `gui/common/input_follows_z_index = true`
(the engine default for a project from official Godot is `false`: clicks follow the tree, not `z_index`), `gui/common/auto_focus_strategy`
balloon, `display/window/stretch/mode = "canvas_items"` and `aspect = "expand"`. Writing `project.godot` by hand with none of these
gets the engine defaults, not the new-project ones: set `physics/3d/physics_engine` and `gui/common/input_follows_z_index` yourself if you want them.

## Default folders

**Project Settings > Editor > Default Folders**, one project setting each: `editor/default_folders/scripts`, `shaders`, `materials`,
`scenes`, `settings` (`Environment`, `CameraAttributes`, `Compositor`, `Theme`, `AudioBusLayout`, `Shortcut`, `InputEvent`,
`PhysicsMaterial`) and `resources` (every other resource type). All are empty strings by default. Create Script, Create Shader, Save
Scene As, and Save Resource As propose the folder of the file's category, and each dialog has a **Make this the default folder** check box
that writes the setting and saves `project.godot`. A default is ignored when empty, when the folder does not exist, and when the
file is created from a FileSystem dock folder. The old `editor/script/default_script_folder` is moved to
`editor/default_folders/scripts` on open. Models and audio have none (they are imported).

When you create files by script, put them where the project's setting says if it is set; read it with
`ProjectSettings.get_setting("editor/default_folders/scripts")`.

## Drag and drop onto lists

Every list-like editor UI uses one resolver (`editor/inspector/editor_collection_drop.cpp`), so an agent that drives the editor can
drop many files, folders, resources, or nodes at once and each becomes one entry in one undo step. Slots by type: a resource slot gets
the loaded resource if its class fits the hint; a node slot gets the node; `String` with `@export_file` gets a `uid://` path
(extension filters honoured); a directory hint gets `res://`; a plain `String` gets the `res://` path; `NodePath` gets the path
relative to the edited node; untyped slots get the resource or a `NodePath`. Lists that take drops: arrays and dictionaries
(`EditorPropertyArray`, `EditorPropertyDictionary`), property arrays (`EditorInspectorArray`: `AudioStreamRandomizer` streams,
`MultiplayerSpawner` scenes, `ItemList`, `OptionButton` and `TabBar` items), Project Settings Autoload and Localization, audio bus
effects, and the Animation Library dialog. A new list-like UI must use the resolver too. Test with `tests/editor_drop/run.sh`
(real drags in a windowed editor under Xvfb). In a script, build the value for the slot yourself: the resolver is editor UI.

## The UI main screen (`.html` and `.css`)

A **UI** main screen next to 2D, 3D, and Script shows an `.html` file: preview, DOM tree, Styles, Attributes and Events panels, and the
source. Every edit is a text patch of the file, saved at once, and one undo step; if you change the file elsewhere the screen
reloads it. A style value retyped to what it already is leaves the file byte-identical. A rule the editor cannot patch safely is
listed but not editable. **Connect** on an event writes `on:<type>="_on_<id>_<type>"` on the element and adds a stub
`func _on_<id>_<type>(event: HtmlEvent) -> void:` to the script of the `HtmlView`'s document (or its scene's owner).
Open an `.html` by double-clicking it in the FileSystem dock. The page is drawn by the same code as in the game, with the device
menu setting the viewport (1920x1080, 1280x720, 390x844). `.html` and `.css` open in the script editor with highlighting,
completion, an outline panel (`DocumentOutlineProvider`), hover, go to definition, and problems; **Reformat Code** (Ctrl+Alt+L) and
`text_editor/behavior/files/reformat_code_on_save` format them as well as GDScript. Verify a UI change by rendering it:
`modules/html_ui/tests/agent_guide/run.sh` and `tests/html_ui_designer/run.sh`.

## Script editor

- Editor shortcuts can be bound to **mouse buttons** (Editor Settings > Shortcuts); the `ui_*` built-in actions stay on the keyboard.
- `text_editor/behavior/navigation/multiple_carets_modifier`: `Alt` (default) or `Cmd or Ctrl` (which turns off Ctrl-click symbol
  lookup). Any `TextEdit` has `caret_multiple_modifier` (`MULTIPLE_CARETS_MODIFIER_ALT` or `MULTIPLE_CARETS_MODIFIER_CMD_OR_CTRL`).
- `text_editor/behavior/files/reformat_code_on_save` (default false) formats GDScript, braced GDScript, HTML and CSS on save.
- `editor/script/braced_gdscript_by_default` (project setting, advanced, default false): new GDScript files are `.gdb`.

## The 2D and Scene editors

- A **Node2D** has a layout size (**Layout > Width and Height**), toolbar buttons to **align** selected 2D nodes and Controls (nine
  positions plus horizontal-only and vertical-only, with a margin) and to **anchor** a `Node2D` with the `Control` presets; each click
  is one undo step. A scene that uses them opens in official Godot but the new properties are ignored there.
- **Scene dock:** press a visibility, lock, or group icon and drag up or down to give every row you cross the same state in one undo
  step. Unlocked 2D and 3D nodes keep an empty lock slot beside the visibility icon; click it to lock the node.
- **Animation timeline:** a **Milliseconds** unit next to Seconds and FPS.

## Update check

The project manager's "Update available" link (`EngineUpdateLabel`) asks **this fork's GitHub releases** (`Shane-Gadsby/godotwebgpu`),
not godotengine.org, and opens the release page. A release is newer when its commit, named by a `main-<sha>` tag, differs from the
build's, and was committed later. **Keep the release workflow's `main-<sha>` tags and the `godot-webgpu-*-<version>` asset names, or the
check finds no release.** **Editor Settings > Network > Connection > Check for Updates**: Preview includes prereleases, Stable skips
them, Patch stays on the engine's minor version; Offline mode disables it.

## Export

- **Script errors fail the export.** Before packing, every GDScript file in the preset (braced files and scripts built into
  scenes too) is checked: a script that does not parse or preloads something missing fails the export, listed with file and line in
  the dialog and on the command line (exit code not 0). Turn off **Script Errors Fail the Export** in the preset's **Scripts** tab (key
  `script_errors_fail_export` in `export_presets.cfg`, default true) to get warnings instead. A script that needs a file the preset
  leaves out is always only a warning. So an export that "worked" in official Godot can fail here: fix the script.
- **GDScript Export Mode** (Text, Binary tokens, Compressed binary tokens, the default) applies to `.gdb` too: `.gdbc`.
- Web preset options, shader baking, and the shader pack are in the web guide. Exporting needs templates built from the same tree
  as the editor.

<!-- check:source -->
`editor/editor_node.cpp` `settings["physics/3d/physics_engine"] = "Box3D Physics"` `settings["gui/common/input_follows_z_index"] = true`
`editor/file_system/editor_default_folders.cpp` `editor/default_folders/scripts` `editor/default_folders/shaders` `editor/default_folders/materials` `editor/default_folders/scenes` `editor/default_folders/settings` `editor/default_folders/resources`
`editor/settings/editor_settings.cpp` `text_editor/behavior/navigation/multiple_carets_modifier` `text_editor/behavior/files/reformat_code_on_save`
`editor/project_manager/engine_update_label.h` `FORK_RELEASES_REPO = "Shane-Gadsby/godotwebgpu"`
`editor/project_manager/engine_update_label.cpp` `main-`
`editor/export/editor_export.cpp` `script_errors_fail_export`
`editor/inspector/editor_collection_drop.cpp` `EditorCollectionDrop`

<!-- check:api -->
`EditorExportPreset` `get_script_export_mode` `get_script_errors_fail_export`
`TextEdit` `caret_multiple_modifier` `MULTIPLE_CARETS_MODIFIER_ALT` `MULTIPLE_CARETS_MODIFIER_CMD_OR_CTRL`
`Node2D` `layout_width` `layout_height` `align_in_parent` `set_layout_anchors_and_offsets_preset`
`DocumentOutlineProvider`
`EditorHtmlLanguage`

<!-- check:settings -->
`editor/script/braced_gdscript_by_default` = `false`
`gui/common/input_follows_z_index` = `false`
