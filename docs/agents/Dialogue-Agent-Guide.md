# Dialogue: agent guide

For an AI coding agent writing a game on this fork. Read it before you write or change a `.talk` file, play a conversation
from code, show one in an `HtmlView`, or build an editor or tool that edits dialogue.

- **Scope:** the dialogue module (`modules/dialogue/`): `.talk` and `.cast` files, `DialogueResource`, `DialogueRunner`, the script
  editor support and the kit's `talk` screen (`modules/html_ui/kits/game_ui/ui_kit/screens/talk.*`). Phases 1 to 3: the format and the
  runner, the graph editor and checker, and translations, voice-over and their exports (section 9). Barks driven by the game are
  not built yet (section 10). The review tools (the fuzzer and coverage, the choice analytics signal and the story diff) are section 9a.
- **Human docs:** the class reference (`DialogueResource`, `DialogueRunner`, `DialogueVoiceBank`, `DialogueLocalisation`, `DialogueFuzzer`,
  `DialogueDiff`). Design: `webgpu_notes/pending/757.md`, `758.md`, `759.md`, `762.md`, `765.md` and `767.md` until they are folded in.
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
`DialogueLocalisation` `get_lines` `fill_line_ids` `get_id_clashes` `translate_line` `has_translation` `get_translation_locales` `pseudo_localise` `make_pot` `make_csv` `make_recording_script` `save_recording_scripts` `make_snapshot` `get_missing_translations` `get_missing_voice` `PSEUDO_OFF` `PSEUDO_ACCENTS` `PSEUDO_LONG` `PSEUDO_BOTH`
`DialogueVoiceBank` `get_stream` `get_stream_path` `has_stream` `set_stream` `get_locales` `get_locale_chain` `clear_cache` `folder` `fallback_locale` `extensions` `streams`
`DialogueRunner` `stop_voice` `get_voice_stream` `is_voice_playing` `voice_started` `voice_missing` `voice_finished` `use_translations` `pseudo_localisation` `voice_bank` `voice_locale` `voice_auto_play` `voice_cut_on_advance` `voice_bus`
`DialogueRunner` `start` `stop` `advance` `choose` `is_active` `get_choices` `get_line` `set_variable` `get_variable` `set_variables` `set_context` `set_resources` `reset_memory` `get_visit_count` `set_seed` `tick` `get_clock` `get_save_state` `set_save_state` `started` `line_started` `choices_presented` `choice_made` `cue` `finished` `error_raised` `changed` `STATE_IDLE` `STATE_LINE` `STATE_CHOICES` `STATE_WAITING` `STATE_RUNNING`
`DialogueRunner` `active` `state` `speaker` `speaker_id` `text` `html` `plain` `mood` `portrait` `color` `voice` `line_id` `tags` `choices` `has_choices` `can_advance` `node_name` `finish_reason` `variables` `memory` `resources` `context`
`DialogueResource` `source` `is_valid` `get_problems` `write` `format` `get_node_names` `get_pool_names` `has_node` `get_speakers` `get_line_ids` `get_cast_files`
`DialogueResource` `get_children_ids` `get_statement` `add_statement` `update_statement` `remove_statement` `move_statement` `find_node_id` `add_node` `add_pool` `add_speaker` `add_line` `add_choice` `add_jump` `rename_node` `assign_line_ids`
`DialogueResource` `set_node_position` `get_node_position` `has_node_position` `get_node_positions` `remove_node_position`
`DialogueRunner` `choice_analytics` `analytics_variables`
`DialogueFuzzer` `fuzz` `fuzz_files` `get_findings` `get_coverage` `get_report` `get_text` `runs` `seed` `max_steps` `entries`
`DialogueDiff` `compare` `compare_files` `compare_with_git` `to_text` `to_html` `change_title`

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

## 9a. Review: the fuzzer, choice analytics and the story diff

**The fuzzer** plays conversations headless, many times, and says what a player could never reach or get stuck in. It runs the real
`DialogueRunner`, so there is no second model of the language to drift from it.

```gdscript
var fuzzer := DialogueFuzzer.new()
fuzzer.runs = 300                       # runs from each entry point (default 200)
fuzzer.seed = 7                         # the same seed on the same files gives the same report
fuzzer.max_steps = 400                  # lines and choices in one run before it counts as a loop with no way out
var report := fuzzer.fuzz([load("res://dialogue/marra.talk"), load("res://dialogue/keeper_hall.talk")])
print(fuzzer.get_text())                # file:line:column: severity: message [code]
```

- **Entry points** are `start` (or the first node when there is none) and every pool, in each file; `entries` names others. A node only
  another file jumps into is "unreached" when its file is fuzzed alone: pass both files.
- **Made-up state:** the fuzzer reads the file's expressions. A name compared with a number gets that number, one more and one less, and
  others; compared with a string, those strings; any other name is true, false or nothing. A name used in arithmetic or an ordering is always
  a number. So `[if Player.coins == 7]` is reached, and a path that needs two different values at once is reported.
- **Not run:** `do` commands are skipped, and an expression that calls a method or indexes something (`Lighthouse.has_oil()`) is answered
  at random, because a tool has no game to call. A condition like that is never reported as never true. The fuzzer cannot tell you the game
  sets a variable the file reads: it says the condition is never true, and the message says what to check.
- **Findings** (`severity`, `code`): `line.unreached`, `choice.never_shown`, `choice.always_locked`, `node.unreached`, `condition.never_true`
  (all warnings), `dead_end` (a jump to a node whose guards all fail, or a pool with nothing to say), `choices.none_available` (nothing could be
  picked in a group), `loop.no_exit` (a run still going after `max_steps`, or a loop of jumps that shows nothing for 200,000 steps),
  `runtime.error` (an error, with the file, line and column of the statement; the conversation went on), and the information messages
  `condition.never_false`, `choice.never_taken`, `fuzz.skipped` (a file with syntax errors). What hangs under an unreached condition, choice
  or node is not reported again. A condition is judged only when it was read 8 times or more.
- **Coverage:** `get_coverage()[path]` has `lines` (source line to times said), `choices` (`{shown, enabled, taken}`), `conditions`
  (`{true, false, external}`), `nodes` (`{line, entered, lines_total, lines_reached}`). The lines are those of `DialogueResource.write()`.
- **Command line:** `godot --headless --path <project> --dialogue-check --fuzz 300 [--fuzz-seed 7] [--fuzz-steps 400] [--fuzz-entries start,bark] [--all] [--json]`
  adds the findings to the checker's output and a summary line per file; a runtime error is an error (exit code 1), the rest warnings
  (`--strict` fails on them). `--json` adds a `fuzz` object with the coverage.
- **Editor:** **Review > Play it many times** (or the Coverage tab's button) fuzzes the open file as it is now, unsaved edits included. The
  tab lists the findings (double-click goes to the line); the graph shows each node's percentage of lines said, rows never reached in red,
  choices shown and never picked in amber. Any edit clears the tint (the lines would be stale): play it again.

**Choice analytics.** `DialogueRunner.choice_analytics(event)` is emitted right after `choice_made`, only when something is connected, and
the runner does no network work: the game sends the event where it wants. `event` is a Dictionary: `conversation` (the file it was
started in), `start_node`, `file`, `node`, `line` (of the choice), `line_id` (the line said just before the choices), `choice_index`,
`choice_id`, `choice_text` (plain), `sequence` (choices made before in this conversation), `options` (`[{index, id, locked}]` for every
option shown), `options_shown`, `options_locked`, `time_to_choose` (seconds, real time), `variables`.

```gdscript
runner.analytics_variables = PackedStringArray(["Quest.met_keeper", "coins"])    # or Project Settings: dialogue/analytics/variables
runner.choice_analytics.connect(func(e): MyAnalytics.send("dialogue_choice", e))
```

- **Opt in:** `variables` holds only the names in `analytics_variables` (a new runner starts with the project setting
  `dialogue/analytics/variables`, empty by default), each as the expression a conversation would write, with its value as plain data
  (Objects are left out). A name nobody has is `null`. Nothing about the game's state leaves it unless a project names it.
- A locked choice cannot be chosen, so it is in `options` with `locked: true` and never the choice made.

**The story diff** reads two versions of a file as conversations and says what changed in the story, not in the text lines.

```gdscript
var diff := DialogueDiff.compare_with_git("res://dialogue/marra.talk")     # HEAD against the file now (or a String of unsaved text as the third argument)
print(DialogueDiff.to_text(diff))                                            # or DialogueDiff.to_html(diff, "Marra, week 12")
```

- **How it matches:** nodes by name (a node renamed is found by the line IDs inside it); lines and choices by `#id`; the rest by what they
  say. So an edited line is one `changed` (`text: "old" -> "new"`), a line that went to another node is one `moved` (`from_node`), a node
  or a choice is `added` or `removed`, and a changed condition, `set` value, `cue` argument, jump target, speaker name or node guard says what
  it was and is. A line with no ID is matched by place, so an edit in place is still a change. Comments, blank lines and `//@layout` are
  not changes. Put IDs on every line first: without them a moved line is a removal and an addition.
- `diff` is `{old_name, new_name, empty, summary, changes}`; each change is `{kind, what, node, id, old_line, new_line, old_text, new_text,
  context, from_node, details}`. `compare(old_text, new_text)`, `compare_files(a, b)`, `compare_with_git(path, revision = "HEAD", current_text)`
  (a file git has not seen is compared with an empty one; with no git or no repository the result has an `error`).
- **Command line:** `godot --headless --dialogue-diff old.talk new.talk [--html] [--json] [--out file]`, or
  `godot --headless --path <project> --dialogue-diff --git [files] [--rev <revision>]`, which with no files takes every changed or new
  `.talk` file against the last commit. Exit code 1 only when a file cannot be read.
- **Editor:** **Review > Compare with the git version (HEAD)** or **Compare with another file...** fills the Changes tab (double-click a
  change to go to its line); **Save the changes as an HTML page** writes `res://dialogue/diffs/<name>.changes.html`.

## 10. Not built yet

Barks and actors driven by the game; `[speed]` and multi-line BBCode ranges; other pre-built boxes (visual novel, speech bubbles, a wheel);
the kit's talk box inside the preview; lip sync; voice for choices played by the runner; per-locale recording status stored in the editor.
