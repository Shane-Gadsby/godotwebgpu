# Dialogue merge: w763, w762, w766 and w761 on webgpu-4.8

Branch `wdialogue` (tree wt-1), from webgpu-4.8 at 1cf0c02c030. Four `--no-ff` merges in the order the brief gave, then three fixes.

## Conflicts and how they were resolved

- **w763** merged clean.
- **w762** (fuzzer, analytics, story diff):
  - `dialogue_runner.cpp` `_report()`: w763 added `quiet_depth` (the "why not" trace asks a pool question without reporting), w762 added the observer. Both stay: quiet first (a
    quiet check reports nothing to anyone), then the observer, then the signal.
  - `config.py`, `register_types.cpp`: both sides' classes and includes, in alphabetical order.
  - `Dialogue-Agent-Guide.md`: w762's "9a Review" became section 13; the scope paragraph and the API table keep every class.
- **w766** (importers):
  - `main/main.cpp`: includes, help lines and the `cmdline_tool` argument test all keep `--dialogue-check`, `--dialogue-diff` and `--dialogue-import` (the importer's start() branch merged by itself).
  - `dialogue_editor_dock.cpp`: the Review menu's compare dialog and the import dialog and report both stay; `config.py`, `register_types.cpp`, `modules/dialogue/CLAUDE.md` keep both.
  - Guide: the importer section is now 14, "Not built yet" is 15 (so: 9 barks, 10 localisation, 11 staging, 12 lip sync, 13 review, 14 importers, 15 not built yet).
- **w761** (kit templates):
  - `talk.gd` is now a thin script on `talk_base.gd`. w759's `pseudo_localisation` and `voice_bank` properties moved into `talk_base.gd` so all six templates have them.
  - `test_kit.gd`: w759's pseudo-localisation test and w761's template tests interleaved in one hunk; both kept, each whole.
  - Guide: scope and tests lines combined; "Not built yet" loses the pre-built boxes (they are built).
- `--fill-ids` is an option of `--dialogue-check` (`dialogue_check.cpp`); it merged without a conflict and is still there.
- No build break from webgpu-4.8's changes (the first build after the merges was clean under werror and dev_mode).

## Changes after the merges

1. **Chat log (`talk_chat`)**: `#log` is no longer `bind:for`. `chat.css` gives it `-godot-scroll-follow: end`, and `talk_chat.gd` adds each row with
   `insert_adjacent_html("beforeend", ...)` (only the row is parsed; text is escaped, the runner's own HTML is not). A history past the 200 limit removes the first row. The
   hand-written `scroll_to_newest()` on every message and the stick-to-bottom bookkeeping are gone; the "New messages" button still shows when the reader scrolled up. The
   existing kit test `test_talk_chat_types_then_delivers_follows_the_newest_and_waits_when_read_back` passes unchanged.
2. **Importer example files** lost the executable bit (pre-commit's shebang check).
3. **Recording scripts (759) crashed a windowed editor.** `Translate > Export recording scripts per actor (CSV)` writes `res://dialogue/recordings/*.csv`. Godot imports every CSV under
   `res://` as a translation, so the scan that follows the export made a junk `.translation` file per column ("Actor", "File name", "Line"...) and, in a windowed editor, aborted with
   `FATAL: Index p_index = -1 is out of bounds` (no backtrace: no gdb here; the headless `--import` of the same files does not crash). Fix: `save_recording_scripts` writes
   `<name>.csv.import` with `importer="keep"` next to each CSV that has none. A check was added to the existing recording-scripts test, the class XML says so. The crash itself, a
   windowed editor importing a CSV whose header cells are not locales, is probably an engine bug worth a look on its own (not chased).

## Tests (CHI, dev_mode build, bq)

- `*[Dialogue]*`: 128 cases, 1941 assertions, 0 failed (after the fix; 1940 before it).
- `*[HtmlUI]*,*[EditorTools]*,*[World]*`: 2916 cases, 411971 assertions, 0 failed.
- `modules/html_ui/tests/agent_guide/run.sh`: all ok. `docs/agents/tests/check_engine_guides.sh`: all ok (including the dialogue basics, loc and import runs).
- Kit suite (`kits/game_ui/tests/run.sh`): 52 run, 0 failed, 3 skipped (they need `--pictures`).
- `ua_snapshot` regenerated: unchanged, no rebuild.
- `editor_commands`: 120 passed, 0 failed. `editor_fit`: 19 passed, 0 failed (PULSE_SINK=claude_silent).
- Kit `--pictures`: **55 run, 1 failed, 0 skipped. The failure is not from this merge.** 53 goldens differ by 0.4 to 1.0 percent, all on the antialiasing of rounded corners and circles
  (text is identical), on screens that have nothing to do with dialogue (main_menu, hud, settings_*, inventory, shop). The same run with webgpu-4.8's own kit (`git archive webgpu-4.8`, no
  dialogue templates) and this editor fails with identical pixel counts, so 761's `ui-line-*` rename did not move one pixel of the old `dialogue` golden (9574 pixels either way). No golden was
  regenerated. The goldens were last refreshed on 13 December; something on webgpu-4.8 since moved the corner antialiasing. Board task: refresh all the kit goldens once someone has looked at
  the diffs on webgpu-4.8 itself.

## Dialogue screen in a windowed editor

A driver plugin (scratch only) on a copy of `modules/dialogue/examples` as `res://dialogue`, hidden Xvfb, temporary XDG folders, `git init` so the compare menu has a HEAD. All checks pass:
the Translate menu (line IDs, POT, recording scripts), Review > Play it many times (the Coverage tab fills: 200 runs, 11 of 13 lines, 4 of 5 choices), Review > Compare with the git
version (the Changes tab fills), Review > Compare with another file (file dialog), Node > Import dialogue... (file dialog, then the four formats imported to `lantern.talk`, `lantern_2.talk`...,
and the report dialog opens). Screenshots: `/tmp/claude-1000/s/261321234883/scratchpad/wdialogue/shots/`.

## Docs

- Docs site and wiki: nothing new beyond what 759, 762, 766 and 767 notes say; the recording-scripts page should mention the `.csv.import` file.
- Agent guide: the section numbers are new (13 review, 14 importers, 15 not built yet); anything that links "section 9a" or "section 10 (importers)" from outside this file needs the new number (none found).
- HTML UI agent guide: no change needed; its Known cliffs list was not touched.
