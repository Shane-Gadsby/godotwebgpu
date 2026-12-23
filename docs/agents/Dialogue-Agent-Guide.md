# Dialogue: agent guide

For an AI coding agent writing a game on this fork. Read it before you write or change a `.talk` file, play a conversation
from code, show one in an `HtmlView`, or build an editor or tool that edits dialogue.

- **Scope:** the dialogue module (`modules/dialogue/`): `.talk` and `.cast` files, `DialogueResource`, `DialogueRunner`, the script
  editor support and the kit's `talk` screen (`modules/html_ui/kits/game_ui/ui_kit/screens/talk.*`). Phases 1 to 3: the format and the
  runner, the graph editor and checker, and translations, voice-over and their exports (section 9), and importers for Dialogic, Yarn,
  Ink and articy:draft files (section 10). Barks driven by the game are not built yet (section 11).
- **Human docs:** the class reference (`DialogueResource`, `DialogueRunner`, `DialogueVoiceBank`, `DialogueLocalisation`, `DialogueImporter`). Design:
  `webgpu_notes/pending/757.md`, `758.md`, `759.md` and `766.md` until they are folded in.
- **Tests:** `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Dialogue]*"`, the kit's `talk` test
  (`modules/html_ui/kits/game_ui/tests/run.sh --only=talk`), and this guide's checker
  (`docs/agents/tests/check_engine_guides.sh` with `GUIDES=Dialogue-Agent-Guide.md`).

## 1. The rules

1. **The text file is the truth.** Write `.talk` files as text. Anything made without text (a graph, a tool, code) goes through
   the `DialogueResource` edit methods and is written back as text; reading that text gives the same tree.
2. **Braces only.** A block is `{ ... }`. There is no indentation form. Indentation is four spaces, and the writer sets it.
3. **Every line and choice gets an id**, `#id:abc-0001`. Translations and voice-over are keyed by it, and by it alone, so an ID is
   unique in the whole project, not only the file. `assign_line_ids()` makes the missing ones and never reuses a number (the file's
   `//@next-id` footer remembers the highest). Editing a line's text, moving it or renaming the file never changes its ID.
4. **A conversation reads the game through names.** `Quest.met_keeper` is the object `Quest` in the `context` you pass to `start()`
   (an Object, a Dictionary, or an Array of them), or an autoload. Unknown names are `null`, so an optional thing is falsy.
5. **`cue` is the way a file talks to the game.** `cue camera close_up marra` emits `DialogueRunner.cue("camera", ["close_up", "marra"])`.
   Do not put game code in `do` for things a cue can say.
6. **Do not edit `.talk` files by regex when you can use the edit API.** The writer keeps comments, notes, blank lines, ids and node
   positions; a regex does not know a `{` in a line of text from a block.
7. **Never leave a runner without a node.** `start()` returns an `Error`; check it. A file with syntax errors does not play.

## 2. The syntax at a glance

```text
// res://dialogue/marra.talk
use cast "res://dialogue/lighthouse.cast"          // speakers declared in another file
speaker marra "Marra" portrait:res://art/marra.png color:#e6b450 voice:marra_low

node start {
    cue camera close_up marra
    marra (tired): The lantern is failing.  #id:mar-0001
    //: She means the lamp, not a person.        (a note for the translator, kept with the next line)
    marra (hopeful): Will you carry it?  #id:mar-0002
    - I will.  #id:mar-0003 {
        set Quest.lantern = "carried"
        do Lighthouse.dim_lamp()
        marra: Then take it, [b]and mind the wick[/b].  #id:mar-0004
        -> END
    }
    - Not today.  [once]  #id:mar-0005 {
        -> start
    }
    - I can buy oil.  [if Player.coins >= 3] [locked "Costs 3 coins"]  #id:mar-0006 {
        set Player.coins -= 3
    }
    - [fallback]  #id:mar-0007 {
        marra: Go on up.
    }
}

node keeper  when Quest.met_keeper {                    // a guard: the first node of this name whose `when` passes starts
    if seen("keeper") {
        marra: I told you.
    } else if Player.coins > 10 {
        marra: You look rich.
    } else {
        marra: Welcome.
    }
    call shared:crew_groan                              // runs another node and comes back
}

pool marra_greeting {                                   // barks: one line is picked, not played in order
    marra: Evening.  [once]
    marra: Cold, isn't it?  [if Player.coins == 0]
    marra: Mind the stairs.  [cooldown 20s]
}
```

- **Top level:** `use cast "path"`, `speaker id "Name" key:value...`, `node name [when expr] {`, `pool name {`.
- **Lines:** `speaker (mood): text  [modifiers]  #id:xx-0001 #tag #key:value`. Text may hold BBCode; `{expression}` is replaced
  by its value. The kit's box turns BBCode into HTML for you.
- **Choices:** `- text [modifiers] #id {` with a body. `[if expr]` hides it, `[locked "reason"]` after it shows it greyed with the reason
  instead, `[once]` removes it after it is taken, `[fallback]` shows only when nothing else can be chosen.
- **Commands:** `set path = expr` (also `+= -= *= /=`), `do expr` (awaited when it returns a `Signal` or a coroutine), `cue name args...`,
  `if / else if / else`, `-> node`, `-> file:node`, `-> END`, `call node` (runs it and returns).
- **Comments:** `//` is a comment; `//:` is a note for the translator, attached to the next line or choice. Two footer lines are kept
  by the tools: `//@layout name x y` (a graph's node positions) and `//@next-id N`. A writer can leave them alone.
- **Files:** `file:node` names `file.talk` beside this file or in `res://dialogue/`. `use cast` loads speakers from a `.cast` file,
  which holds only `speaker` lines.
- **Memory:** `seen("node")` is how many times a node was entered. `[once]` lines and choices, and a pool's last line and cooldowns,
  are remembered by the runner and saved with it.

## 3. A complete example

```gdscript res://run/dialogue_basics.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	var talk := DialogueResource.new()
	talk.source = "\n".join([
		"speaker marra \"Marra\" color:#e6b450",
		"node start {",
		"    cue camera close_up",
		"    marra (tired): The lantern is failing.  #id:mar-0001",
		"    - I will.  #id:mar-0002 {",
		"        set Quest.lantern = \"carried\"",
		"        marra: Then take it.  #id:mar-0003",
		"    }",
		"    - I can buy oil.  [if false] [locked \"Costs 3 coins\"]  #id:mar-0004 {",
		"        -> END",
		"    }",
		"}",
	])
	check(talk.is_valid(), "the file reads with no errors")
	var quest := {"lantern": ""}
	var cues: Array = []
	var runner := DialogueRunner.new()
	root.add_child(runner)
	runner.cue.connect(func(n, a): cues.append([n, a]))
	check(runner.start(talk, "start", {"Quest": quest}) == OK, "start")
	check(cues == [["camera", ["close_up"]]], "the cue reached the game")
	check(runner.speaker == "Marra" and runner.plain == "The lantern is failing.", "the first line")
	check(runner.can_advance, "a line waits for advance()")
	runner.advance()
	check(runner.has_choices and runner.choices.size() == 2, "two choices")
	check(runner.choices[1]["locked"] and runner.choices[1]["reason"] == "Costs 3 coins", "the locked one says why")
	check(not runner.choose(1), "a locked choice cannot be taken")
	check(runner.choose(0) and quest["lantern"] == "carried", "choose runs the body and set reached the game")
	runner.advance()
	check(not runner.active and runner.finish_reason == "end", "the conversation ended")

	# Edit without text: build a file, write it, read it back.
	var built := DialogueResource.new()
	built.add_speaker("sven", "Sven")
	var n := built.add_node("start")
	built.add_line(n, "sven", "Hello.")
	var yes := built.add_choice(n, "Hi.")
	built.add_jump(yes, "END")
	built.set_node_position("start", Vector2(40, 20))
	built.assign_line_ids("sve")
	var again := DialogueResource.new()
	again.source = built.source
	check(again.is_valid() and again.write() == built.write(), "a built file survives the text")
	check(again.get_node_position("start") == Vector2(40, 20), "the graph position survived too")
	quit(1 if failures > 0 else 0)
```

## 4. Showing a conversation in an `HtmlView`

`DialogueRunner` is a model for `HtmlView`: its properties are read-only and it emits `changed`. Set `view.model = runner` and
write the page with bindings only: `bind:html="html"`, `bind:text="speaker"`, `bind:show="active"`, `bind:for="c in choices"`
(`c.text`, `c.html`, `c.enabled`, `c.locked`, `c.reason`, `c.index`), `on:click="advance()"` and `on:click="pick(c.index)"`
(`pick` is the screen script's, because the runner's method is `choose`; give the page's script that one method).

The kit has this ready: `res://ui_kit/screens/talk.gd` (the page is `talk.html`):

```text
var box := preload("res://ui_kit/screens/talk.gd").new()
add_child(box)
box.play(preload("res://dialogue/marra.talk"), "start", {"Quest": quest})
box.finished.connect(func(reason): ...)
box.cue.connect(func(name, args): ...)
```

It types the line out with `-godot-typewriter` at the player's text speed (`gameplay/text_speed`), shows the whole line when
reduced motion is on, finishes the line on accept or a click and goes on at the second one, and picks a choice by click or by its number.
**To make your own box:** copy `talk.html` and `talk.gd`, keep the names it binds, change the markup and the CSS. To restyle the kit's
box, set the `--dlg-*` variables (section 7 of the HTML UI guide lists the kit's tokens): `--dlg-portrait-size`, `--dlg-portrait-shape`,
`--dlg-text-size`, `--dlg-gap`, `--dlg-max-width`, `--dlg-speaker-color`, `--dlg-choice-gap`, `--dlg-locked-opacity`, `--dlg-cps`.
The page root carries `data-mood` and `data-speaker`, so a style can follow them (`[data-mood="afraid"] .dlg-text { color: #ff9a9a }`).

## 5. The exact API

<!-- check:api -->
`DialogueImporter` `get_formats` `get_format_for_path` `convert` `convert_file` `format_report`
`DialogueLocalisation` `get_lines` `fill_line_ids` `get_id_clashes` `translate_line` `has_translation` `get_translation_locales` `pseudo_localise` `make_pot` `make_csv` `make_recording_script` `save_recording_scripts` `make_snapshot` `get_missing_translations` `get_missing_voice` `PSEUDO_OFF` `PSEUDO_ACCENTS` `PSEUDO_LONG` `PSEUDO_BOTH`
`DialogueVoiceBank` `get_stream` `get_stream_path` `has_stream` `set_stream` `get_locales` `get_locale_chain` `clear_cache` `folder` `fallback_locale` `extensions` `streams`
`DialogueRunner` `stop_voice` `get_voice_stream` `is_voice_playing` `voice_started` `voice_missing` `voice_finished` `use_translations` `pseudo_localisation` `voice_bank` `voice_locale` `voice_auto_play` `voice_cut_on_advance` `voice_bus`
`DialogueRunner` `start` `stop` `advance` `choose` `is_active` `get_choices` `get_line` `set_variable` `get_variable` `set_variables` `set_context` `set_resources` `reset_memory` `get_visit_count` `set_seed` `tick` `get_clock` `get_save_state` `set_save_state` `started` `line_started` `choices_presented` `choice_made` `cue` `finished` `error_raised` `changed` `STATE_IDLE` `STATE_LINE` `STATE_CHOICES` `STATE_WAITING` `STATE_RUNNING`
`DialogueRunner` `active` `state` `speaker` `speaker_id` `text` `html` `plain` `mood` `portrait` `color` `voice` `line_id` `tags` `choices` `has_choices` `can_advance` `node_name` `finish_reason` `variables` `memory` `resources` `context`
`DialogueResource` `source` `is_valid` `get_problems` `write` `format` `get_node_names` `get_pool_names` `has_node` `get_speakers` `get_line_ids` `get_cast_files`
`DialogueResource` `get_children_ids` `get_statement` `add_statement` `update_statement` `remove_statement` `move_statement` `find_node_id` `add_node` `add_pool` `add_speaker` `add_line` `add_choice` `add_jump` `rename_node` `assign_line_ids`
`DialogueResource` `set_node_position` `get_node_position` `has_node_position` `get_node_positions` `remove_node_position`

- `DialogueRunner.start(resource, node = "start", context = null) -> Error`. `OK`; `ERR_INVALID_PARAMETER` (null resource);
  `ERR_PARSE_ERROR` (the file has errors); `ERR_FILE_NOT_FOUND` (`file:node` with no such file); `ERR_DOES_NOT_EXIST` (no such node);
  `ERR_UNAVAILABLE` (every `when` of it failed).
- `advance()` at a line; `choose(index)` at choices (returns `false` for a locked or missing one). Neither does anything in the other state.
- `finish_reason`: `end`, `stopped`, `error`, `unavailable`, `no_line`.
- `get_problems(check_other_files = true) -> Array` of `{file, line, column, severity, code, message}`; severity is `error`, `warning`
  or `info`. Codes: `parse.*` (syntax), `line.no_id` and `speaker.undeclared` and `node.empty` (warnings), `line.id_duplicate` (error), `node.unreachable`
  and `choice.dead_end` (info), `target.unknown`, `target.file`, `cast.file`, `expr.syntax`, `node.shadowed`. `speaker.undeclared` is silent while a
  `use cast` file cannot be read (the speaker might be in it).
- Edit methods take statement numbers (`int`; `0` is the top level). `get_statement(id)` returns a `Dictionary`; `add_statement(parent, block, index, spec)`
  takes the same keys with a `"type"`: `comment`, `use_cast`, `speaker`, `node`, `pool`, `line`, `choices`, `choice`, `if`, `set`, `do`, `cue`,
  `jump`, `call`. `index = -1` is the end. An `if` has its "then" in block 0 and its "else" in block 1.
- Save: `get_save_state()` returns only numbers, strings, arrays and dictionaries (`var_to_str` and JSON are safe).
  `set_save_state(state, resource, context)` replays the line or choices the player was at without counting them twice.

## 6. What does not work, and traps

- **A save is only good for the file it was made from.** If the file changed, `set_save_state()` returns `ERR_INVALID_DATA` when the saved
  place is gone. Store the file's `.talk` path with the save, and fall back to `start()`.
- **A node name is not unique on purpose** (several nodes may share a name with different `when`), so `node.shadowed` is a warning only
  when an earlier node of the same name has no `when` (it would always start first).
- **`seen("x")` inside node `x` counts the visit in progress as 0**, so `if seen("keeper")` at the top of `keeper` means "I was here before".
- **`do` waits for a `Signal` or a coroutine and nothing else.** A `do` that returns a number or an object does not wait.
- **A name that nothing has is `null`**, not an error: `Quest.met_keeper` with no `Quest` in the context is falsy, and `set` on it reports an error
  through `error_raised` (or prints it) and the conversation goes on.
- **`RichTextLabel` BBCode:** `[b] [i] [u] [s] [color] [font_size]` and the like become HTML; `[pause=500]` becomes a typewriter pause, `[wait]` a pause until accept; `[speed=..]` is dropped. Use `plain` for a log or a screen reader.
- **The box is a screen, not a node you place.** It needs the kit's tokens and `kit.css`; a project that does not use the kit copies `talk.html`
  and styles it itself.

## 7. Costs

A runner does no work while idle. A line costs one `Expression` parse per `{}` and condition, cached by the runner; a whole file parses at
load in about the time of its length (the corpus of six files in `modules/dialogue/examples/` parses in under a millisecond each in the
tests). `changed` is emitted once per stop, not per statement, so a bound page updates once a line.

## 8. The editor

A `.talk` file opens on its own main screen, **Dialogue**, as text and as a node graph side by side. Both are the same file: an edit on
either side reaches the other (a typed edit after 0.3 s of rest; a graph edit at once, written into the text by patch, so the cursor and
the scroll stay). Undo and redo are the editor's, by whole text, so a graph edit and a typed edit undo in one order. `.cast` files open there too (the speakers node and the text). **Node > Open in the script editor** opens the file as plain text there.

- **Every kind of statement can be made, wired, edited and deleted from the graph alone**: node, pool, speaker, `use cast`, line (speaker,
  mood, text), choice (`once`, `if`, `locked` with its reason, `fallback`, cooldown, notes, tags), `if` and `else`, `set`, `do`, `cue`, `jump`,
  `call`, comment, a node's `when` guard. A wire from a jump or call to a node sets its target. The graph's operations (`DialogueGraphView::op_*`)
  mutate the tree in place, so they return statement numbers and can be chained in a test. Positions are saved in the `//@layout` footer; a
  file with none is laid out in columns from `start` and the layout is saved only once a node is moved or **Node > Tidy the graph** runs.
- **Problems** (tab at the bottom, and a count in the toolbar) are the checker's, with a **Fix** button for an unknown target (makes the
  node), an undeclared speaker, a missing line ID and a duplicate one. Clicking one moves the text and the graph there.
- **Play** runs a `DialogueRunner` from the node under the cursor (or the node's own button), with a variables panel (type a value, see the
  visits). Every `Name.member` the file uses is a mock until the game sets it. The kit's talk box is not drawn in the preview.
- **Find** searches every `.talk` file in the project, the open one as it is in the editor.
- **Command line:** `godot --headless --dialogue-check <file or folder>...` checks `.talk` and `.cast` files and prints
  `file:line:column: severity: message [code]`. Exit code 1 on an error (on a warning too with `--strict`); `--all` shows info, `--json` prints
  JSON. The same problems as `get_problems()`, with `use cast` and `file:node` resolved from disk.

## 9. Line IDs, translations, voice-over and pseudo-localisation

**Line IDs.** `#id:mar-0001` on every line and choice. **Node > Add line IDs** (one file), **Translate > Add line IDs to every conversation**
(the project) and `godot --headless --dialogue-check --fill-ids` (any files, from a script or CI) all call the same code: a file keeps the
prefix its IDs already have, a file with none gets three letters of its name made different from every other file's, and a number is
never given twice. The checker says `line.no_id` (warning) for a missing one and `line.id_duplicate` / `line.id_duplicate_file` (error)
for one used twice in the file / in another file. The graph shows each line's ID at the end of its row (or "no ID").

**Translation at run time.** The runner asks the project's translations for a line by its ID (a CSV key), then by the text with the ID
as context (a PO `msgctxt`), in the game's locale and then the fallback locale; with neither, the text in the file shows, so a gap is
never an empty box. The same goes for a choice, for a locked choice's reason (key `<choice id>.locked`) and for a speaker's name (key
`speaker.<id>`). `{expression}` markers in a translation are replaced as in the file. `line["translated"]` says whether one was found;
`runner.use_translations = false` shows the file. Nothing here changes `TranslationServer`'s own pseudolocalization setting.

**Translation files.** `DialogueLocalisation.make_pot(files)` is a PO template (`msgctxt` is the ID, `msgid` the text, `#.` comments say who
speaks, in which node, what came before, the translator's `//:` note and the `#dir:`). `make_csv(files, locales, {"existing": csv})` is
what the CSV importer reads (`keys`, a column per locale, `_kind _speaker _node _context _notes _source _status` columns it ignores): it
keeps what is translated, and `_status` says `new` or `changed` so a translator sees what to redo. Backslashes and line breaks are escaped
the way the importer unescapes them. The editor writes both to `res://dialogue/translations/` from the **Translate** menu.

**Voice-over.** A recording is a file named after the line ID in a folder per locale, `res://dialogue/voice/de/mar-0001.ogg` (`.wav`,
`.mp3` too; the folder is the project setting `dialogue/voice/folder`). `DialogueVoiceBank` finds it: the locale, then its language
(`de_AT` to `de`), then `fallback_locale` (`en`), then a file straight in the folder. `runner.voice_bank = DialogueVoiceBank.new()` is all
the runner needs: it plays the recording on its own `AudioStreamPlayer` (bus `voice_bus`, only while it is in the tree), cuts it when the line is
advanced (`voice_cut_on_advance`), and emits `voice_started(line_id, stream)`, `voice_missing(line_id)` (no recording: the line shows as text,
nothing is an error) and `voice_finished(line_id)`. `voice_auto_play = false` leaves playing to the game (a positional player, say).
`voice_locale` is separate from the text locale: the original voice under translated text. Choices are not voiced by the runner.

```gdscript res://run/dialogue_loc.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	var talk := DialogueResource.new()
	talk.source = "\n".join([
		"speaker marra \"Marra\"",
		"node start {",
		"    marra: The lantern is failing.  #id:mar-0001",
		"    marra: Will you carry it?  #id:mar-0002",
		"}",
	])
	var de := Translation.new()
	de.locale = "de"
	de.add_message("mar-0001", "Die Laterne erlischt.")
	TranslationServer.add_translation(de)
	TranslationServer.set_locale("de")
	var bank := DialogueVoiceBank.new()
	bank.folder = ""
	bank.set_stream("de", "mar-0001", AudioStreamWAV.new())
	var runner := DialogueRunner.new()
	runner.voice_bank = bank
	var voiced: Array = []
	var silent: Array = []
	runner.voice_started.connect(func(id: String, _stream: AudioStream) -> void: voiced.append(id))
	runner.voice_missing.connect(func(id: String) -> void: silent.append(id))
	check(runner.start(talk) == OK, "start")
	check(runner.plain == "Die Laterne erlischt." and runner.get_line()["translated"], "a translated line, found by its ID")
	check(voiced == ["mar-0001"], "its recording was found")
	runner.advance()
	check(runner.plain == "Will you carry it?" and not runner.get_line()["translated"], "no German for this one: the file's text")
	check(silent == ["mar-0002"], "and no recording: said so, not an error")

	# Pseudo-localisation: accents and extra length that leave tags and {expressions} alone.
	var pseudo := DialogueLocalisation.pseudo_localise("Hello [b]you[/b], {Player.name}", DialogueLocalisation.PSEUDO_ACCENTS)
	check(pseudo.contains("[b]") and pseudo.contains("{Player.name}") and pseudo != "Hello [b]you[/b], {Player.name}", "accents, tags kept")
	check(DialogueLocalisation.pseudo_localise("Hello", DialogueLocalisation.PSEUDO_LONG).length() > 7, "longer")

	# A recording script for an actor, and the lines with no German.
	var dir := OS.get_user_data_dir()
	DirAccess.make_dir_recursive_absolute(dir)
	var file := dir.path_join("loc_demo.talk")
	FileAccess.open(file, FileAccess.WRITE).store_string(talk.source)
	var script := DialogueLocalisation.make_recording_script(PackedStringArray([file]), {"actor": "marra"})
	check(script.contains("mar-0002,mar-0002.wav,Marra"), "a recording script row")
	check(DialogueLocalisation.get_missing_translations(PackedStringArray([file]), PackedStringArray(["de"])).size() == 2, "the German gaps: line 2 and the speaker's name")
	quit(1 if failures > 0 else 0)
```

**Exports and reports** (all in `DialogueLocalisation`, all taking the paths of `.talk` files or folders; none means the project):

- `make_recording_script(files, options)` and `save_recording_scripts(files, folder, options)`: one CSV or HTML sheet per actor (the speaker's
  `actor:` property, else the speaker) with the ID, the file name the recording should have, speaker, listener (`#to:`), line, context,
  direction (`#dir:`), mood, node and status (`none`, `placeholder`, `recorded`, `final`, `needs_pickup`; a `#vo:` tag sets it).
  Options: `actor`, `format` (`csv` or `html`), `locale`, `extension`, `choices`, `voice_bank`, `since`.
- **Pickups:** `make_snapshot(files, label)` is JSON of what every line says today. Hand a script to the studio, keep the snapshot, and later
  `make_recording_script(files, {"since": snapshot})` lists only the lines that are new or whose text changed, with the old text. The editor does
  both from the **Translate** menu, into `res://dialogue/recordings/`.
- `get_missing_translations(files, locales)` and `get_missing_voice(files, locales, bank, include_choices)`: one row per line and locale. A
  fallback recording does not hide a gap: German is missing when only English exists. `#vo:none` marks a line that has no voice on purpose.
- `godot --headless --path <project> --dialogue-check --missing-translations --missing-audio [--locales de,fr] [--voice-folder <dir>] [--include-choices]`
  prints the same as warnings (`translation.missing`, `voice.missing`, one per line naming the locales); `--strict` fails on them. The editor's
  Problems list shows them as information only when the project has translations or a voice folder.
- **Pseudo-localisation:** `runner.pseudo_localisation = DialogueLocalisation.PSEUDO_BOTH` (or the kit box's `pseudo_localisation`, or the
  Preview's text menu in the editor) shows every line accented and about 40% longer, wrapped in `«` `»`, with BBCode and `{expressions}`
  intact. If the closing mark is missing on screen, the box clips a long translation.

## 10. Importing from Dialogic, Yarn Spinner, Ink and articy:draft

`DialogueImporter` reads another tool's files and writes `.talk` through the edit API, so what it writes is what the writer writes. The formats:
`dialogic` (`.dtl` timelines, Dialogic 2), `yarn` (`.yarn`), `ink` (Ink **source**, `.ink`; the compiled `.json` is not read) and `articy` (articy:draft's
JSON export). Three ways in: the Dialogue screen's **Node > Import dialogue...** (or the button on its start page; each chosen file becomes
`res://dialogue/<name>.talk`, nothing is overwritten, and the report opens in a window), `godot --headless --dialogue-import <format> <in> [out]`, and
`DialogueImporter.convert()` / `convert_file()` from code.

**The report is the point.** Each importer returns a list of items `{file, line, severity, code, what, todo}`: the line is the source's (0 when the source
has none, as in articy's JSON), `what` says what it was and what became of it, `todo` what a person should do. `error` means the result is not a valid file
(nothing is written), `warning` means the meaning may differ or the game must provide something, `info` is a note. Nothing is dropped without an item: what has
no equivalent is kept as a comment or a `cue` where that keeps the information. The importer also writes the result, reads it back and runs the checker over it:
an expression that does not parse or a jump to a node that is not there is an item at the source line it came from, and so is a line whose last words the
reader would take for a tag (`#word`) or a modifier. **Read the warnings before you play the result.**

```text
godot --headless --dialogue-import yarn story.yarn res://dialogue/story.talk --all
story.yarn:6: info: `<<declare $coins = 3>>` has no equivalent: ... What to do: Set the variable's starting value in the game ... [yarn.declare]
story.yarn:27: warning: There is no node or pool called `Shared` in this file. (line 30 of the converted file) What to do: ... [check.target.unknown]
0 error(s), 1 warning(s), 5 note(s).
```

`--all` adds the notes, `--json` prints JSON, `--strict` fails the run on a warning, `--no-ids` leaves lines without an ID, `--id-prefix abc` sets the prefix of new IDs,
`--option key=value` sets an option (`variable_scope=Vars`). A folder as `<in>` converts every file of the format in it, into the folder `<out>`.

**What is kept, and how.**

- **Line IDs.** Yarn `#line:abc` and a Dialogic `#id:abc` are `#id:abc`; an articy object's ID is its line's ID (`#id:0x0100000000000A6E`; a choice's menu text is
  `<id>_menu`). Lines without one get IDs as `assign_line_ids()` makes them, unless `assign_ids` is `false`. An ID the source uses twice is kept once and reported.
- **Variables and conditions** are Godot Expressions. Dialogic `{coins} > 2` is `coins > 2`; Yarn `$coins` is `coins`, `visited("N")` is `(seen("N") > 0)`,
  `random()` is `randf()`, `dice(6)` is `randi_range(1, 6)`; an Ink knot's name in an expression is `seen("knot")` and `RANDOM(a, b)` is `randi_range(a, b)`;
  articy's script `Quest.coins -= 3;` is `set Quest.coins -= 3`. A name is a conversation local first, then the context or an autoload: **declare the starting values in
  the game** (the report lists them: Yarn `<<declare>>`, Ink `VAR`, articy's `GlobalVariables`). The option `variable_scope=Vars` puts every variable in an object, `Vars.coins`.
- **Speakers** are `speaker` lines: a Dialogic character's `.dch` file beside the timeline gives the name and colour; text with no speaker is the narrator
  (`speaker narrator`, option `narrator`).

**Per format.**

- **Dialogic.** A `label` is a node (the events before the first are `start`); `jump label` is `-> label`, `jump timeline/label` is `-> timeline:label`; `if`/`elif`/`else`,
  `- choices` with `| [if cond] [else="disable" alt_text="..."]` (shown locked with the reason), `set`, `[end_timeline]` is `-> END`. Everything else (`[signal]`, `[wait]`,
  `[background]`, `[music]`, `join`, `leave`, `[voice]`...) is a `cue` for the game's handler, reported (`[call_node]` and `[voice]` as warnings: write `do Autoload.f()`, and
  name recordings after line IDs). `[pause=1.5]` (seconds) becomes `[pause=1500]`. A label falls into the next in Dialogic, so a node that does not end in a jump ends with one
  to the next (option `fall_through`). The Unleashed jam's game writes more than Dialogic does: `if {grade}==great speaker: text` (a condition and an event on one line) and labels of
  several words, `label use shovel great, fine if {mood}==full` (an action, an item, the grades it works for, a condition for one of them), which become `node use_shovel  when
  grade == "great" or (grade == "fine" and mood == "full")`; `set {mood} = "a|b"` becomes `["a", "b"].pick_random()`; a bare word after a comparison is a string. They apply when the file has
  such a label (option `label_words`), and a bare word is reported once.
- **Yarn.** Nodes by `title:` (a `.` becomes `_`), `position:` is the node's graph position, `when:` is the node's `when`, other headers are comments. `-> option` is a choice with the
  indented lines as its body, `<<if $x>>` at the end of a line or option is `[if x]`, `<<once>>` on an option is `[once]`. `<<jump>>`, `<<detour>>` (`call`), `<<stop>>`, `<<set $x to ...>>`.
  Any other `<<command args>>` is `cue command args`. Not converted (reported): `<<once>>` blocks, `<<enum>>`, `<<jump {$x}>>`, `[select]`/`[plural]` markup, `<<declare>>`.
- **Ink.** Top-level text is `start` (with `VAR` and `CONST` as `set` lines at its top); a knot is a node, a stitch `knot_stitch`; a labelled gather at the top of a knot is a node
  `knot_label`. `*` is `[once]`, `+` is sticky; `* text [only the choice] after` is a choice whose body starts with `player: text after` (option `player`); `{cond}` before a choice
  is `[if]`; `* ->` is `[fallback]`; `**` is a choice inside the body. `-> k ->` is `call`, `-> END` and `-> DONE` are `-> END`. `{c: a | b}` as a line is an `if`; `{ c: ... - else: ... }`
  and the `{ - c1: ... - c2: ... }` forms are `if`/`else if`/`else`. `Name: text` is spoken by `name` (option `speaker_lines`). Not converted (reported): functions, `LIST`, threads
  `<-`, knot parameters, `INCLUDE` (convert each file), sequences `{a|b|c}` and conditions inside a line (read as the first text), labels on choices.
- **articy:draft.** From `Packages[].Models[]`: entities are speakers, a dialogue or flow fragment is a node, a dialogue fragment is a line (its `MenuText` makes it a choice whose
  body is its `Text`), a hub is a way out with several branches, a condition is an `if` (or the `[if]` of an option), an instruction is `set`/`do`, a jump is `-> node`. A merge (an
  object more than one connection leads to) or an object a jump names is a node of its own, so the graph is cut at the places it cannot be written as a tree. Stage directions are
  comments. **This follows articy's documented export; try it on a real export of your project and read the report.**

**Traps.** The importers convert *syntax*; they do not know your game. `cue` names are the source's (`background`, `join`...), so the game needs handlers. `seen("node")` counts
visits to a node, as Yarn's `visited` and Ink's read counts do, but only inside one runner. A converted file is a starting point: run `--dialogue-check` over it.

```gdscript res://run/dialogue_import.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	var yarn := "\n".join([
		"title: Start",
		"---",
		"Marra: The lantern is failing. #line:mar-0001",
		"-> I will. <<if $coins >= 3>>",
		"    <<set $coins -= 3>>",
		"    <<jump Done>>",
		"<<detour Elsewhere>>",
		"===",
		"title: Done",
		"---",
		"Marra: Thank you.",
		"===",
	])
	var result := DialogueImporter.convert("yarn", yarn)
	check(result.ok, "it converted")
	check(result.source.contains("#id:mar-0001"), "the line ID was kept")
	check(result.source.contains("[if coins >= 3]") and result.source.contains("set coins -= 3"), "variables are names")
	check(result.resource.has_node("Start") and result.resource.has_node("Done"), "a node for each title")
	var unknown: Array = result.report.filter(func(i): return i.code == "check.target.unknown")
	check(unknown.size() == 1 and unknown[0].line == 7, "the detour to a node the file lacks is reported, at the Yarn line")
	print(DialogueImporter.format_report(result.report, false))
	quit(1 if failures > 0 else 0)
```

## 11. Not built yet

Barks and actors driven by the game; `[speed]` and multi-line BBCode ranges; other pre-built boxes (visual novel, speech bubbles, a wheel);
the kit's talk box inside the preview; lip sync; voice for choices played by the runner; per-locale recording status stored in the editor.
