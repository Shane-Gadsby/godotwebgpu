# Dialogue: agent guide

For an AI coding agent writing a game on this fork. Read it before you write or change a `.talk` file, play a conversation
from code, show one in an `HtmlView`, or build an editor or tool that edits dialogue.

- **Scope:** the dialogue module (`modules/dialogue/`): `.talk` and `.cast` files, `DialogueResource`, `DialogueRunner`, the script
  editor support, the graph editor, the checker, barks (`DialogueBarks`, `DialogueActor`, section 9), translations, and voice-over
  (section 10), default staging (`DialogueStaging`, section 11), lip sync (`DialogueLipSync`, section 12), the review tools (the
  fuzzer and coverage, the choice analytics signal and the story diff, section 13), importers for Dialogic, Yarn, Ink, and articy:draft
  files (section 14) and the kit's six dialogue templates (`modules/html_ui/kits/game_ui/ui_kit/screens/talk*.*`, section 4).
- **Human docs:** the class reference (`DialogueResource`, `DialogueRunner`, `DialogueBarks`, `DialogueActor`, `DialogueVoiceBank`,
  `DialogueLocalisation`, `DialogueStaging`, `DialogueLipSync`, `DialogueLipSyncTrack`, `DialogueFuzzer`, `DialogueDiff`, `DialogueImporter`). Design:
  `webgpu_notes/pending/757.md`, `758.md`, `759.md`, `760.md`, `762.md`, `763.md`, `764.md`, `765.md`, `766.md`, and `767.md` until they are folded in.
- **Tests:** `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Dialogue]*"`, the kit's `talk` tests
  (`modules/html_ui/kits/game_ui/tests/run.sh --only=talk`), and this guide's checker
  (`docs/agents/tests/check_engine_guides.sh` with `GUIDES=Dialogue-Agent-Guide.md`).

## 1. The rules

1. **The text file is the truth.** Write `.talk` files as text. Anything made without text (a graph, a tool, code) goes through
   the `DialogueResource` edit methods and is written back as text; reading that text gives the same tree.
2. **Braces only.** A block is `{ ... }`. There is no indentation form. Indentation is four spaces, and the writer sets it.
3. **Every line and choice gets an id**, `#id:abc-0001`. Translations and voice-over are keyed by it, and by it alone, so an ID is
   unique in the whole project, not only the file. `assign_line_ids()` makes the missing ones and never reuses a number (the file's
   `//@next-id` footer remembers the highest). Editing a line's text, moving it, or renaming the file never changes its ID.
4. **A conversation reads the game through names.** `Quest.met_keeper` is the object `Quest` in the `context` you pass to `start()`
   (an Object, a Dictionary, or an Array of them), or an autoload. Unknown names are `null`, so an optional thing is falsy.
5. **`cue` is the way a file talks to the game.** `cue camera close_up marra` emits `DialogueRunner.cue("camera", ["close_up", "marra"])`.
   Do not put game code in `do` for things a cue can say.
6. **Do not edit `.talk` files by regex when you can use the edit API.** The writer keeps comments, notes, blank lines, ids, and node
   positions; a regex does not know a `{` in a line of text from a block.
7. **Never leave a runner without a node.** `start()` returns an `Error`; check it. A file with syntax errors does not play.

## 2. The syntax at a glance

```text
// res://dialogue/marra.talk
// A comment is a line of its own, or follows code on a line: `call open_door // the north door`.
// Speakers declared in another file:
use cast "res://dialogue/lighthouse.cast"
speaker marra "Marra" portrait:res://art/marra.png color:#e6b450 voice:marra_low

node start {
    cue camera close_up marra
    marra (tired): The lantern is failing.  #id:mar-0001
    //: She means the lamp, not a person. A note for the translator, kept with the next line.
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
        marra: Go on up.  #id:mar-0008
    }
}

// A guard: the first node of this name whose `when` passes is the one that starts.
node keeper  when Quest.met_keeper {
    if seen("keeper") {
        marra: I told you.  #id:mar-0009
    } else if Player.coins > 10 {
        marra: You look rich.  #id:mar-0010
    } else {
        marra: Welcome.  #id:mar-0011
    }
    // Runs another node and comes back.
    call shared:crew_groan
}

// Barks: one line is picked, not played in order (section 9).
pool marra_greeting  [cooldown 20s] {
    marra: Evening.  [once]  #id:mar-0012
    marra: Cold, isn't it?  [if Player.coins == 0 and Weather.raining]  [priority 1]  #id:mar-0013
    marra: Mind the stairs.  [cooldown 60s] [weight 3]  #id:mar-0014
}
```

- **Top level:** `use cast "path"`, `speaker id "Name" key:value...`, `node name [when expr] {`, `pool name {`.
- **Lines:** `speaker (mood): text  [modifiers]  #id:xx-0001 #tag #key:value`. Text may hold BBCode; `{expression}` is replaced
  by its value. The kit's box turns BBCode into HTML for you.
- **Choices:** `- text [modifiers] #id {` with a body. `[if expr]` hides it, `[locked "reason"]` after it shows it greyed with the reason
  instead, `[once]` removes it after it is taken, `[fallback]` shows only when nothing else can be chosen.
- **Commands:** `set path = expr` (also `+= -= *= /=`), `do expr` (awaited when it returns a `Signal` or a coroutine), `cue name args...`,
  `if / else if / else`, `-> node`, `-> file:node`, `-> END`, `call node` (runs it and returns).
- **Comments:** `//` on a line of its own is a comment, and a `//` after code is a comment too: `set x = 1 // note`, `-> start // again`, `if a { // why`, `speaker ... // who`. It needs white space before it and sits outside quotes (`res://a.png` and `"http://x"` hold none). Speech keeps its `//` (a web address, a pause mark): after a line or choice a comment starts only after a modifier, a tag or the `{` of a choice, as in `marra: Hi  #id:mar-0001 // check`; write `\//` for a `//` in speech that would otherwise start one. A `}` line cannot take a comment. `//:` is a note for the translator, attached to the next line or choice. Two footer lines are kept
  by the tools: `//@layout name x y` (a graph's node positions) and `//@next-id N`. A writer can leave them alone.
- **Files:** `file:node` names `file.talk` beside this file or in `res://dialogue/`. `use cast` loads speakers from a `.cast` file,
  which holds only `speaker` lines.
- **Bark rules** (on a pool, or on a line in one): `[cooldown 20s]`, `[actor_cooldown 8s]`, `[priority 2]`, `[weight 3]`, `[interrupt]`, `[hold]`.
  Section 9 says what each does. They mean nothing on a node, a choice, or a line outside a pool (the checker warns: `bark.misplaced`).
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

### The six templates

The kit has six ready pages for it, all bound to the runner, all styled by the same `--dlg-*` variables, each with a script that adds what a page cannot do. Pick by
the kind of game; a conversation does not care which one is on screen.

| Template | Script (`res://ui_kit/screens/`) | Use it for | What it adds |
| --- | --- | --- | --- |
| Classic box with a portrait | `talk.gd` | RPGs and adventures | typewriter, portrait follows the mood |
| Speech bubbles | `talk_bubbles.gd` | chatter in the world, 2D and 3D | `anchor_speaker(id, node)`, `reply_anchor`: the bubble follows the speaker (`follow()`) |
| Visual novel | `talk_novel.gd` | sprites, a name plate | stage from the speaker's `side`, `sprite`, `sprite_<mood>`; cues `stage enter|exit|clear`; Auto, Skip, a backlog |
| Choice wheel | `talk_wheel.gd` | radial replies, pad, or mouse | 1 to 8 replies on a ring; the stick points at one (`point_toward()`) |
| Subtitles and cinematic bar | `talk_subtitles.gd` | barks, cutscenes, a timed choice | `auto` on, letterbox bars, a row of replies |
| Chat log | `talk_chat.gd` | a messenger | typing dots, a scrolling history that follows the newest message |

```text
var box := preload("res://ui_kit/screens/talk_novel.gd").new()     # or talk.gd, talk_bubbles.gd, talk_wheel.gd, talk_subtitles.gd, talk_chat.gd
add_child(box)
box.dialogue_theme = "parchment"                                   # light, dark, parchment, scifi, or the path of your own sheet
box.play(preload("res://dialogue/marra.talk"), "start", {"Quest": quest})
box.finished.connect(func(reason): ...)
box.cue.connect(func(name, args): ...)
```

All six extend `screens/talk_base.gd`: `play()`, `play_file()`, `stop()`, `is_playing()`, `advance()`, `pick(index)`, the signals `finished`, `line_started`, `choice_made`,
`cue` and `history_changed`, `dialogue` (the `DialogueRunner`), `history`, `dialogue_theme`, `auto` and `skip`, `choice_timeout` with `timeout_choice` (the time to answer; the
`[fallback]` reply, or the first that can be taken, when it runs out). A page needs no script to show a conversation: `view.model = runner` and the page's own `advance()` and
`choose(c.index)` handlers do it (the visual novel needs its script for the stage, Auto, Skip, and the backlog; the chat for its typing and history).

Text speed is the player's `gameplay/text_speed` (`--dlg-cps`); reduced motion shows the whole line at once and stops every slide and fade; a line is read to a screen reader whole,
once, from a `.dlg-sr` element, while the visible copy types itself out. A locked reply stays focusable with `aria-disabled="true"` and its reason in the button, so a pad and a screen
reader reach it; the runner refuses it. Input: click or tap the line or a reply, accept, the number keys `1` to `9`, the D-pad (the wheel also the stick).

**To restyle** set `--dlg-*` variables (a theme file, or `.dlg { --dlg-accent: gold }`); the root carries `data-speaker` and `data-mood`, so a style can follow them
(`.dlg[data-mood="afraid"] .dlg-text { color: #ff9a9a }`). **To replace a part,** copy the page and its script, keep the names it binds (`speaker`, `html`, `plain`, `portrait`,
`color`, `choices`, `has_choices`, `can_advance`, `active`) and the handlers `advance()` and `choose(c.index)`, and change the markup. **To start from nothing,**
copy `ui_kit/dialogue/starter/` (the least page that works, every part commented). The parts, every variable, the themes, and the rest are on `ui_kit/dialogue/CUSTOMISING.md`;
its variable list is checked against the CSS by the kit's tests, so it cannot drift.

A speaker's own properties reach the page: `speaker marra "Marra" side:left sprite:res://a.png sprite_afraid:res://b.png` puts `side`, `sprite`, and `sprite_afraid` in
`line_started`'s dictionary and `get_line()` (the visual novel reads them), and `portrait_<mood>` replaces `portrait` while a line has that mood.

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
`DialogueBarks` `trigger` `bark` `stop_all` `stop_actor` `add_resource` `remove_resource` `clear_resources` `get_resources` `has_pool` `get_concepts` `why_not` `get_trace` `get_history` `clear_history` `get_actors` `tick` `get_clock` `set_seed` `reset` `get_save_state` `set_save_state` `bark_started` `bark_finished` `bark_blocked`
`DialogueBarks` `enabled` `context` `trace_limit`
`DialogueActor` `bark` `stop_bark` `is_barking` `is_quiet` `get_current_bark` `get_bubble_position` `get_voice_position` `face_toward` `get_bark_duration` `get_actor_key` `bark_started` `bark_ended` `facing_changed` `changed` `BUBBLE_NONE` `BUBBLE_FLOATING_TEXT` `BUBBLE_HTML`
`DialogueActor` `play_voice` `stop_voice` `is_voice_playing` `get_voice_line_id` `get_voice_stream` `get_effective_voice_bank` `get_actor_node` `set_mouth_state` `voice_started` `voice_finished` `voice_bank` `voice_locale` `voice_bus` `voice_enabled` `voice_auto_play` `mouth_shape` `mouth_open` `mouth_class`
`DialogueBarks` `voice_bank`
`DialogueRunner` `voice_from_actors` `set_mouth_state` `mouth_shape` `mouth_open` `mouth_class`
`DialogueVoiceBank` `get_lipsync` `get_lipsync_path` `has_lipsync` `set_lipsync` `lipsync_extensions` `lipsync_tracks`
`DialogueStaging` `handle_builtin_cue` `face_each_other` `look_at` `move_camera` `get_framing_transform` `play_shot` `stop_shot` `is_shot_playing` `get_current_shot` `reset_camera` `is_camera_moving` `advance` `attach` `set_cue_handler` `clear_cue_handler` `has_cue_handler` `get_builtin_cues` `get_framing_names` `get_speaker` `get_listener` `get_participants` `reset_conversation` `cue_handled` `camera_moved` `camera_arrived` `shot_started` `shot_finished` `runner` `builtin_cues` `auto_face` `auto_camera` `auto_framing` `camera_3d` `camera_2d` `camera_time` `restore_camera` `framings` `shots`
`DialogueLipSyncTrack` `parse` `load_file` `from_stream` `get_shape_at` `get_open_at` `get_length` `get_cue_count` `is_loudness_based` `get_error_message` `get_source_path` `add_cue` `clear` `get_shape_names` `get_shape_open` `cues` `loudness_based`
`DialogueLipSync` `play` `play_track` `stop` `is_playing` `advance` `get_track` `get_line_id` `get_time` `attach_actor` `attach_runner` `shape_changed` `line_started` `line_finished` `actor` `runner` `enabled` `loudness_fallback` `smoothing` `mesh` `blend_shapes` `open_blend_shape` `sprite` `frames` `shape` `open` `mouth_class`
`DialogueActor` `speaker_id` `display_name` `mood` `barks` `bark_cooldown` `bubble_mode` `bubble_anchor` `bubble_offset` `bubble_offset_2d` `bubble_time` `bubble_style` `bubble_page` `bubble_size` `bubble_resolution` `bubble_billboard` `voice_anchor` `face_listener` `face_node` `face_speed` `barking` `speaker_name` `bubble_text` `bubble_html` `bubble_plain` `bubble_mood` `bubble_color`
`DialogueRunner` `choice_analytics` `analytics_variables`
`DialogueFuzzer` `fuzz` `fuzz_files` `get_findings` `get_coverage` `get_report` `get_text` `runs` `seed` `max_steps` `entries`
`DialogueDiff` `compare` `compare_files` `compare_with_git` `to_text` `to_html` `change_title`

`DialogueFuzzer`, `DialogueDiff`, and `DialogueImporter` (and their command line options) are in the editor build only: an exported game does not have them.

- `DialogueRunner.start(resource, node = "start", context = null) -> Error`. `OK`; `ERR_INVALID_PARAMETER` (null resource);
  `ERR_PARSE_ERROR` (the file has errors); `ERR_FILE_NOT_FOUND` (`file:node` with no such file); `ERR_DOES_NOT_EXIST` (no such node);
  `ERR_UNAVAILABLE` (every `when` of it failed).
- `advance()` at a line; `choose(index)` at choices (returns `false` for a locked or missing one). Neither does anything in the other state.
- `finish_reason`: `end`, `stopped`, `error`, `unavailable`, `no_line`.
- `get_problems(check_other_files = true) -> Array` of `{file, line, column, severity, code, message}`; severity is `error`, `warning`,
  or `info`. Codes: `parse.*` (syntax), `line.no_id` and `speaker.undeclared` and `node.empty` (warnings), `line.id_duplicate` (error), `node.unreachable`
  and `choice.dead_end` (info), `target.unknown`, `target.file`, `cast.file`, `expr.syntax`, `node.shadowed`. `speaker.undeclared` is silent while a
  `use cast` file cannot be read (the speaker might be in it).
- Edit methods take statement numbers (`int`; `0` is the top level). `get_statement(id)` returns a `Dictionary`; `add_statement(parent, block, index, spec)`
  takes the same keys with a `"type"`: `comment`, `use_cast`, `speaker`, `node`, `pool`, `line`, `choices`, `choice`, `if`, `set`, `do`, `cue`,
  `jump`, `call`. `index = -1` is the end. An `if` has its "then" in block 0 and its "else" in block 1. The keys each type uses: `comment` `text`; every type also takes `comment`, the `//` comment after it on its line (without the `//`);
  `use_cast` `name` (the path); `speaker` `name` (the id), `display` (the name shown), `props`; `node` and `pool` `name`, `expr` (the `when` guard); `line` `speaker`,
  `mood`, `text`, `cond`, `once`, `tags`; `choice` `text`, `cond`, `once`, `fallback`, `locked`, `locked_reason`; `if` `expr` (the condition), `elif`; `set` `name`
  (what is set), `op` (`=`, `+=`, `-=`, `*=`, `/=`), `expr` (the value); `do` `expr`; `cue` `name`, `args`; `jump` and `call` `target`. **`if` takes its condition from
  `expr`; `cond` is the `[if ...]` modifier of a line or choice**, so an `if` given only `cond` is written as `if  {` with no condition.
- `get_line()` (and `line_started`'s dictionary) has `id`, `speaker` (the id), `speaker_name`, `text`, `plain`, `html`, `translated`, `mood`, `portrait`, `color`, `voice`, `tags`
  (a dictionary), `notes`, `file`, `line`, `node`, then the speaker's other properties under their own names. A choice (`choices`, `get_choices()`) has `index`, `id`, `text`, `plain`,
  `html`, `enabled`, `available` (the same as `enabled`), `locked` (its opposite), `reason`, `translated`, `fallback`, `tags`, and `line`. `speaker_name` (and the `speaker` property)
  is the declared name, or the id through `String.capitalize()` when there is none (`old_man` gives `Old Man`), or `""` for a line with no speaker.
- **A tag is one word.** `#key` or `#key:value`, with no space inside, and only at the end of the line. `#dir:soft and slow` is not read as a tag: it stays in the line's text,
  and so does every tag before it, `#id` included (the line then has no ID: `line.no_id`). Write `#dir:soft`, and put a longer direction in a `//:` note.
- `DialogueImporter.convert(format, source, options)` returns `{ok, error, resource, source, report, errors, warnings}` (an unknown format gives a null `resource`, an empty `source`, and
  `ERR_INVALID_PARAMETER`); `convert_file(format, path, out_path, options)` returns `{ok, error, written, report, errors, warnings}`, and has no `resource` or `source`.
- Save: `get_save_state()` returns only numbers, strings, arrays, and dictionaries (`var_to_str` and JSON are safe).
  `set_save_state(state, resource, context)` replays the line or choices the player was at without counting them twice.

## 6. What does not work, and traps

- **A save is only good for the file it was made from.** `set_save_state(state, resource)` returns `ERR_INVALID_DATA` (and restores nothing) when `resource`'s path is not the one the
  state was made from, even if the saved place would fit, and also when the file changed after the save and the saved place is gone. Store the file's `.talk` path with the save,
  pass `load(path)` as `resource`, and fall back to `start()` on an error.
- **A node does nothing until it is in the tree.** `DialogueActor` registers with `DialogueBarks` and adds its `barks` when it enters the tree, `DialogueStaging` connects its
  `runner` then, and `DialogueBarks`'s clock runs from a host node in the scene root. A `DialogueActor.new()` that is not yet added is not found by `trigger()`, shows no bubble, and turns
  nothing. Call `add_child()` first, then play.
- **A node name is not unique on purpose** (several nodes may share a name with different `when`), so `node.shadowed` is a warning only
  when an earlier node of the same name has no `when` (it would always start first).
- **`seen("x")` inside node `x` counts the visit in progress as 0**, so `if seen("keeper")` at the top of `keeper` means "I was here before".
- **`do` waits for a `Signal` or a coroutine and nothing else.** A `do` that returns a number or an object does not wait.
- **A name that nothing has is `null`**, not an error: `Quest.met_keeper` with no `Quest` in the context is falsy, and `set` on it reports an error
  through `error_raised` (or prints it) and the conversation goes on.
- **A `Dictionary` context must hold every key the file reads.** `Quest` missing from the context is `null` and falsy, but `Quest` present as a Dictionary with no `met_keeper` key is
  an error (`Invalid named index`, sent to `error_raised`): give every key a value, `false` and `0` included.
- **A `//` after speech is text, not a comment.** `marra: Hi // note` says "Hi // note". A comment follows code (`set x = 1 // note`) or a line's modifier, tag, or ID (`marra: Hi  #id:mar-0001 // note`), and a `}` line cannot take one. The edit API's `comment` key holds it; the writer puts the comment of a line it cannot place after a tail on a line above.
- **`RichTextLabel` BBCode:** `[b] [i] [u] [s] [color] [font_size]` and the like become HTML; `[pause=500]` becomes a typewriter pause, `[wait]` a pause until accept; `[speed=..]` is dropped. Use `plain` for a log or a screen reader.
- **A template is a screen, not a node you place.** It needs the kit's tokens and `kit.css` (its own sheets are linked by the page); a project that does not use the kit
  copies a page and `ui_kit/dialogue/base.css` and styles them itself.
- **A script that extends `talk_base.gd` must not name a member after a `Control` one**: `set_anchor()` is `Control`'s, which is why the bubbles' method is `anchor_speaker()`.
- **The part classes are `dlg-*`** (`dlg-name`, `dlg-text`, `dlg-choice`); phase 1's `dlg-speaker` and `ui-talk` styles moved into `base.css` and `box.css`, and the older
  scripted `dialogue` screen's classes are now `ui-line-*`.
- **`talk.stylesheets.append(sheet)` does nothing,** because the getter returns a copy: take the array, append, and assign it back (`var sheets := talk.stylesheets; sheets.append(sheet); talk.stylesheets = sheets`).
  A template also rebuilds the array when it enters the tree, when `dialogue_theme` is set and when `kit.style_changed` fires, and that drops a sheet you added: add yours after those, and again from `kit.style_changed`
  (`ui_kit/dialogue/CUSTOMISING.md` has the snippet).
- **A sheet a page links beats the view's stylesheets,** so a `--dlg-*` set on `:root` in such a sheet hides a theme: themes and variables go in `dialogue_theme` sheets, or in a rule for `.dlg`.

## 7. Costs

A runner does no work while idle. A line costs one `Expression` parse per `{}` and condition, cached by the runner; a whole file parses at
load in about the time of its length (the corpus of six files in `modules/dialogue/examples/` parses in under a millisecond each in the
tests). `changed` is emitted once per stop, not per statement, so a bound page updates once a line.

## 8. The editor

A `.talk` file opens on its own main screen, **Dialogue**, as text and as a node graph side by side. Both are the same file: an edit on
either side reaches the other (a typed edit after 0.3 s of rest; a graph edit at once, written into the text by patch, so the cursor and
the scroll stay). Undo and redo are the editor's, by whole text, so a graph edit and a typed edit undo in one order. `.cast` files open there too (the speakers node and the text). **Node > Open in the script editor** opens the file as plain text there.

- **Every kind of statement can be made, wired, edited, and deleted from the graph alone**: node, pool, speaker, `use cast`, line (speaker,
  mood, text), choice (`once`, `if`, `locked` with its reason, `fallback`, cooldown, notes, tags), `if` and `else`, `set`, `do`, `cue`, `jump`,
  `call`, comment, a node's `when` guard. A wire from a jump or call to a node sets its target. The graph's operations (`DialogueGraphView::op_*`)
  mutate the tree in place, so they return statement numbers and can be chained in a test. Positions are saved in the `//@layout` footer; a
  file with none is laid out in columns from `start` and the layout is saved only once a node is moved or **Node > Tidy the graph** runs.
- **Problems** (tab at the bottom, and a count in the toolbar) are the checker's, with a **Fix** button for an unknown target (makes the
  node), an undeclared speaker, a missing line ID, and a duplicate one. Clicking one moves the text and the graph there.
- **Play** runs a `DialogueRunner` from the node under the cursor (or the node's own button), with a variables panel (type a value, see the
  visits). Every `Name.member` the file uses is a mock until the game sets it. The kit's talk box is not drawn in the preview.
- **Find** searches every `.talk` file in the project, the open one as it is in the editor.
- **Command line:** `godot --headless --dialogue-check <file or folder>...` checks `.talk` and `.cast` files and prints
  `file:line:column: severity: message [code]`. Exit code 1 on an error (on a warning too with `--strict`); `--all` shows info, `--json` prints
  JSON. The same problems as `get_problems()`, with `use cast` and `file:node` resolved from disk.

## 9. Barks and actors

A bark is one line a character says because something happened (you walked past, an alarm, the rain), not a conversation. In the file it is a
`pool`; in the game it is a trigger by the pool's name, the **concept**.

```text
speaker dockhand "Dockhand" color:#7fb3d5

pool dockhand_passing  [cooldown 20s] {
    dockhand: Morning.  [if Clock.hour < 12]  #id:dok-0001
    dockhand: Fine morning for the cranes.  [if Clock.hour < 12 and Weather.raining == false]  #id:dok-0002
    dockhand (annoyed): You again.  [if seen("dockhand_passing") > 5]  [priority 1]  #id:dok-0003
    dockhand: Mind the rope.  #id:dok-0004
}
```

```text
# In the game. Once: add the file. An actor's `barks` does it too when the actor enters the tree.
DialogueBarks.add_resource(preload("res://dialogue/harbour_barks.talk"))
DialogueBarks.context = [Clock, Weather]                      # what every condition can read, besides what a trigger passes
# Every time:
DialogueBarks.trigger("dockhand_passing", {"listener": player})    # the speaker and the actor are found for you
$Dockhand/DialogueActor.bark("dockhand_passing")                    # this actor only
print(DialogueBarks.why_not("dockhand_passing"))                    # when nothing happened
```

**Which line wins** (the order, for the lines that are still in): highest `[priority]`, then the most specific (the parts of its `[if]` joined
by `and` or `&&`, plus one for `[once]`: `[if a and b]` beats `[if a]` beats no condition), then the one said longest ago, then a roll
weighted by `[weight]` (default 1). The line said last is skipped when another could be said. A line is **out** when: its `[if]` is false;
it is `[once]` and was said; its `[cooldown]` has not run out; its `[actor_cooldown]` has not for this actor; its pool's `when`, `[cooldown]`,
or `[actor_cooldown]` closes the pool; or it is another speaker's (with `bark(actor, ...)`).

**What a condition can read:** what the trigger passed (a `Dictionary`, an object or an array of them), then `DialogueBarks.context`, then autoloads;
plus `concept`, `speaker`, `actor` (the `DialogueActor` or `null`), `mood` (the actor's), `time`, and `distance` from the actor to the trigger's
`"listener"` (a `Node3D`, `Node2D`, `Vector3`, or `Vector2`). `trigger()` weighs each speaker the pool has lines for with the actor of that id
nearest the listener (or the first), so `distance` and `mood` are that actor's.

**Cooldowns:** `[cooldown 20s]` on a line (that line, for everyone) or on a pool (the whole pool, for everyone); `[actor_cooldown 8s]` on a line or
a pool (each actor on its own); `DialogueActor.bark_cooldown` (an actor stays quiet that long after a bark, to anything of the same or lower
priority). All of them run on `DialogueBarks`'s clock, which the scene tree advances (a paused tree stops it) and `DialogueBarks.tick(delta)` moves in a test.

**Interruption:** a bark shows for `DialogueActor.get_bark_duration()` milliseconds (`bubble_time`, or 1200 plus 45 a character, at most 12000). An actor that is showing one
is cut off by a bark of a higher priority, or an equal one from a pool or line with `[interrupt]`; nothing cuts off a `[hold]` bark. A bark that cannot
interrupt says nothing (`reason` `busy`, `hold` or `quiet`), and `trigger()` tries the next best line first when it could go to another actor. `stop_bark()`
and `DialogueBarks.stop_all()` end one as an interruption.

**The trace** is what every trigger returns and `get_trace(concept)` keeps: `played`, `reason` (`""`, `disabled`, `no_pool`, `pool_blocked`, `no_match`,
`busy`, `hold`, `quiet`), `message`, `actor`, `line` (the line dictionary: `id`, `speaker`, `speaker_name`, `text`, `html`, `plain`, `mood`, `color`, `tags`,
`concept`, `pool`, `priority`), `pools` (each with `verdict` and `detail`), `candidates` (each line with `verdict`: `ok`, `condition`, `once`, `cooldown`,
`actor_cooldown`, `speaker`, `just_said`, `pool`, `actor_busy`, `actor_hold`, `actor_quiet`; `failed`: the parts of its condition that were false; `wait`) and `errors`
(expressions that failed). `why_not(concept)` writes it as text. Look at it before guessing why a bark is silent.

**`DialogueActor`** (a `Node` under the character): `speaker_id` (matches the file's `speaker`), `mood`, `barks` (files to add), `bark_cooldown`, and:

| Part | Properties |
|---|---|
| Bubble | `bubble_mode` (`BUBBLE_NONE`, `BUBBLE_FLOATING_TEXT` the default, `BUBBLE_HTML`), `bubble_anchor` (a `Node3D`, `Node2D`, or `Control`; the parent when empty), `bubble_offset` (3D, metres above the anchor), `bubble_offset_2d` (pixels), `bubble_time`, `bubble_style` (a `FloatingText.set_style` name), `bubble_page` (your own `.html`), `bubble_size`, `bubble_resolution`, `bubble_billboard` |
| Voice | `voice_anchor`, `voice_bank` (else `DialogueBarks.voice_bank`), `voice_locale`, `voice_bus`, `voice_enabled`, `voice_auto_play`; `get_voice_position()`, `play_voice()`, `stop_voice()`; `voice_started`, `voice_finished`. A bark whose line has an id and a recording in the bank plays it from the anchor (section 10) |
| Facing | `face_listener`, `face_node` (the `Node3D` that turns; the parent when empty), `face_speed` (degrees a second, 0 is at once); `facing_changed(direction)` for a 2D game that flips a sprite |

`BUBBLE_FLOATING_TEXT` is `FloatingText.pop()` of the plain line: one line, no wrap, and it cannot be taken back, so an interrupted bark's words still
fade out. `BUBBLE_HTML` is a built-in page in an `HtmlView3D` child of the anchor (bottom edge on the offset, tail down, facing the camera), over a 3D
anchor only; the actor is the page's model, so your own `bubble_page` binds `bubble_html`, `speaker_name`, `bubble_color`, `bubble_mood`, and `barking` (`<span bind:html="bubble_html">`).
`BUBBLE_NONE` draws nothing: listen to `bark_started(line)` and show it your way (a kit bubble, a subtitle). The kit's `talk_bubbles` template plays conversations, not barks.

**Making them without text:** the graph editor's pool node has **Bark rules...** in its menu, and every line's **[ ]** button opens the same fields (cooldown,
actor cooldown, priority with a **Set** box, weight, interrupt, hold). `DialogueResource.update_statement(id, {"priority": 2, "weight": 3.0, "hold": true})`
does the same from code; `has_priority` is set by giving `priority`.

Traps: a bark cooldown is kept per **file path and line id**, so an unsaved resource (no path) shares keys with another unsaved one: give it a path or ids that differ. The
conversation `call pool` uses the same ranking (priority, specificity, cooldowns) but has no actor. `[cooldown]` on a pool is for everyone, not per actor. `trigger()` without
an actor and with no actors in the scene still plays and fires `bark_started` with a `null` actor; nothing is shown. Added files stay added until `remove_resource()`.

## 10. Line IDs, translations, voice-over, and pseudo-localisation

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
speaks, in which node, what came before, the translator's `//:` note, and the `#dir:`). `make_csv(files, locales, {"existing": csv})` is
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
**From the actor.** With `voice_from_actors` on (the default) the runner hands a line's recording to the `DialogueActor` whose `speaker_id` is the line's
speaker, and the actor plays it from its `voice_anchor`: an `AudioStreamPlayer3D` under a `Node3D` anchor, an `AudioStreamPlayer2D` under a `Node2D`, a
plain `AudioStreamPlayer` with no anchor (the actor's parent is the anchor when `voice_anchor` is empty). A speaker with no actor in the scene is played by the runner's
own player as before. A **bark** does the same by itself: give the actor a `voice_bank` (or set `DialogueBarks.voice_bank` once) and a line with an
`#id` and a recording plays from the actor; the bubble stays up as long as the recording. `voice_auto_play = false` on the actor hands it over without
playing (it still emits `voice_started`).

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

## 11. Default staging: cues for facing and the camera

Cues are how a file talks to the game (rule 5). A `DialogueStaging` node is a game's opt-in set of answers to the ones nearly every game wants:
two characters facing each other, the camera on whoever talks. **Nothing happens until the node is in the scene**, and each part can be replaced.
There is **no new syntax**: these are ordinary `cue` lines, so the text, the graph editor's cue row, and the writer already handle them.

```text
node meeting {
    // Both turn to the other (3 or more names: everyone turns to the first).
    cue face_each_other marra hero
    // `cut`, or a number of seconds, ends the arguments.
    cue camera two_shot marra hero cut
    marra: You came.
    // The camera goes to hero, with marra as the other party.
    cue camera close_up hero marra 0.6
    hero: I said I would.
    // An actor turns to another actor, or to the camera.
    cue look_at hero camera
    // Plays shots["goodbye"].
    cue shot goodbye
    // Follow the speaker again.
    cue camera auto
}
```

```text
# In the scene: a DialogueStaging, pointed at the runner, with the camera it may move (or the viewport's current one).
$Staging.runner = $DialogueRunner.get_path()
$Staging.camera_3d = $Camera3D.get_path()
$Staging.auto_face = true         # everyone who has spoken turns toward whoever speaks
$Staging.auto_camera = true       # and the camera goes to the speaker, in framing auto_framing ("medium")
$Staging.shots = {"goodbye": [
    {"preset": "wide", "actor": "marra", "other": "hero", "time": 0.8, "hold": 2.5},
    {"preset": "close_up", "actor": "hero", "other": "marra", "cut": true, "hold": 1.5}]}
```

- **Names** are `DialogueActor.speaker_id`s (the actor must be in the tree; a name with no actor is a warning and the cue does nothing). `speaker` and `listener`
  stand for the person talking now and the one who spoke before. A `cue` that comes before a line sees the speaker of the line *before*, so name the actor.
- **Framings:** `wide`, `medium`, `close_up`, `over_shoulder` (behind the other party, looking past them), `two_shot` (beside both). The camera stands on the line from the speaker to the other party. `framings`
  changes one by name or adds one (`{"close_up": {"distance": 0.8}, "tower": {"distance": 20, "height": 30}}`; keys: `mode`, `distance`, `height`, `side`, `look_height`, `fov`; 2D: `zoom`, `offset`).
  `get_framing_transform(framing, actor, other)` says where the camera would stand without moving it.
- **The camera** moves with an ease over `camera_time` (a cut is `0`), remembers where it was, and goes back when the conversation ends (`restore_camera`).
  A 2D game uses a `Camera2D` (centred on the actor, zoomed by the framing). An explicit `cue camera` or `cue shot` stops `auto_camera` until `cue camera auto`.
- **Facing** is `DialogueActor.face_toward`: a 3D actor turns about Y at `face_speed` (ticked by `DialogueBarks`'s host node; `0` is at once), a 2D game hears `facing_changed(direction)`.
- **Taking over:** `set_cue_handler("camera", callable)` replaces one cue (the callable gets the arguments as an `Array` of `String`s; `handle_builtin_cue(name, args)` still runs the
  built-in one from inside it), `_handle_cue(name, args) -> bool` in a script on the node is asked first, and `builtin_cues = false` turns every built-in cue and the automatic staging off.
  `cue_handled(name, args, builtin)` says what ran. A cue nobody handles is silent, as before.
- **Traps:** the node reads who stands where when the cue runs, so it does nothing for an actor that has not entered the tree. `auto_face` needs `DialogueBarks`' host node to tick
  the actors (it exists whenever an actor is in the scene). The camera is moved with `set_global_transform`: a camera under a rig that moves itself every frame will fight it.

## 12. Lip sync

`DialogueLipSync` moves a mouth to what a line says, from a track made by **Rhubarb Lip Sync** (https://github.com/DanielSWolf/rhubarb-lip-sync; the engine does not bundle or run it)
or, when there is none, from the loudness of the recording. Shapes are Rhubarb's: `A` closed (P B M), `B` slightly open, `C` open, `D` wide open, `E` rounded, `F` puckered, `G` teeth on the lip, `H` tongue up, `X` rest.

```text
# 1. Run Rhubarb on each recording once, outside the engine, and keep its output next to the audio, named after the line ID:
#      res://dialogue/voice/en/mar-0001.ogg     res://dialogue/voice/en/mar-0001.tsv   (or .json, .xml)
# 2. Put a DialogueLipSync under the actor (or point it at a runner) and say what moves:
$Marra/DialogueActor/DialogueLipSync.mesh = $Marra/Face.get_path()                    # a MeshInstance3D
$Marra/DialogueActor/DialogueLipSync.blend_shapes = {"D": "viseme_aa", "C": {"viseme_E": 0.8}, "A": "viseme_PP"}
$Marra/DialogueActor/DialogueLipSync.open_blend_shape = "jaw_open"                    # or one jaw shape that follows `open`
```

- **Where a track comes from:** `DialogueVoiceBank.get_lipsync(line_id, locale)`: a track set with `set_lipsync(locale, id, track)`, else `<folder>/<locale>/<id>.tsv|json|xml` found the way the audio is (locale,
  language, fallback locale, the folder). A line with no track and a recording follows the **loudness** (`DialogueLipSyncTrack.from_stream`: 40 ms windows, quiet is `X`, then `B`, `C`, `D` against the loudest
  part of the line; `loudness_fallback = false` turns it off); a line with no recording keeps the mouth shut.
- **What moves:** blend shapes (`mesh`, `blend_shapes`: letter to a name or to `{name: weight}`, and `open_blend_shape` for one jaw shape), a sprite's `frame` (`sprite`, `frames`; the default is a sheet laid out `A B C D E F G H X`),
  and a class for HTML: `mouth_class` is `mouth-a` to `mouth-x` on the lip sync node, **on the `DialogueActor`** it serves (a bubble page binds `bind:class="mouth_class"`) and **on the `DialogueRunner`** it serves (`runner` path: a box's portrait
  binds `dialogue.mouth_class`). Also `mouth_shape` and `mouth_open` (0 to 1).
- **Sources:** a lip sync under a `DialogueActor` follows its voice (`voice_started`, so barks and conversation lines the actor plays), one with `runner` set follows that runner's lines (`voice_started`, `voice_missing`, `choices_presented`, `finished`). It ends when
  the voice does, when a bark is interrupted, or when the conversation ends. By hand: `play(line_id, stream, track)`, `play_track(track, from)`, `stop()`, `advance(delta)`.
- **Tracks by text:** `DialogueLipSyncTrack.parse(text)` reads TSV (`0.37<TAB>C`), JSON (`mouthCues`) and XML, and returns `ERR_PARSE_ERROR` with `get_error_message()` (the line) rather than a half track; `add_cue(start, shape)` makes one by hand;
  save one as `.tres` to avoid export filters (`*.tsv`, `*.xml` are not imported: add them to the export's non-resource files; `.json` is a resource of its own).
- **Traps:** the mouth keeps its own clock from the moment the audio is handed over, a few frames off the sound at worst; it never reads the playing sound, so it behaves the same where audio is a web sample. The loudness of an `ogg` or `mp3` is
  measured by playing it into a buffer, which needs the audio server (a running game; not a headless test), and costs a few milliseconds a second of audio when the line starts; WAV data is read directly. Smoothing (`smoothing`, default 24 a second)
  eases blend shapes only: the shape letter, the class, and the sprite frame step.

## 13. Review: the fuzzer, choice analytics, and the story diff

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
  others; compared with a string, those strings; any other name is true, false, or nothing. A name used in arithmetic or an ordering is always
  a number. So `[if Player.coins == 7]` is reached, and a path that needs two different values at once is reported.
- **Not run:** `do` commands are skipped, and an expression that calls a method or indexes something (`Lighthouse.has_oil()`) is answered
  at random, because a tool has no game to call. A condition like that is never reported as never true. The fuzzer cannot tell you the game
  sets a variable the file reads: it says the condition is never true, and the message says what to check.
- **Findings** (`severity`, `code`): `line.unreached`, `choice.never_shown`, `choice.always_locked`, `node.unreached`, `condition.never_true`
  (all warnings), `dead_end` (a jump to a node whose guards all fail, or a pool with nothing to say), `choices.none_available` (nothing could be
  picked in a group), `loop.no_exit` (a run still going after `max_steps`, or a loop of jumps that shows nothing for 200,000 steps),
  `runtime.error` (an error, with the file, line, and column of the statement; the conversation went on), and the information messages
  `condition.never_false`, `choice.never_taken`, `fuzz.skipped` (a file with syntax errors). What hangs under an unreached condition, choice,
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
  or a choice is `added` or `removed`, and a changed condition, `set` value, `cue` argument, jump target, speaker name, or node guard says what
  it was and is. A line with no ID is matched by place, so an edit in place is still a change. Comments, blank lines, and `//@layout` are
  not changes. Put IDs on every line first: without them a moved line is a removal and an addition.
- `diff` is `{old_name, new_name, empty, summary, changes}`; each change is `{kind, what, node, id, old_line, new_line, old_text, new_text,
  context, from_node, details}`. `compare(old_text, new_text)`, `compare_files(a, b)`, `compare_with_git(path, revision = "HEAD", current_text)`
  (a file git has not seen is compared with an empty one; with no git or no repository the result has an `error`).
- **Command line:** `godot --headless --dialogue-diff old.talk new.talk [--html] [--json] [--out file]`, or
  `godot --headless --path <project> --dialogue-diff --git [files] [--rev <revision>]`, which with no files takes every changed or new
  `.talk` file against the last commit. Exit code 1 only when a file cannot be read.
- **Editor:** **Review > Compare with the git version (HEAD)** or **Compare with another file...** fills the Changes tab (double-click a
  change to go to its line); **Save the changes as an HTML page** writes `res://dialogue/diffs/<name>.changes.html`.

## 14. Importing from Dialogic, Yarn Spinner, Ink, and articy:draft

`DialogueImporter` reads another tool's files and writes `.talk` through the edit API, so what it writes is what the writer writes. The formats:
`dialogic` (`.dtl` timelines, Dialogic 2), `yarn` (`.yarn`), `ink` (Ink **source**, `.ink`; the compiled `.json` is not read) and `articy` (articy:draft's
JSON export). Three ways in: the Dialogue screen's **Node > Import dialogue...** (or the button on its start page; each chosen file becomes
`res://dialogue/<name>.talk`, nothing is overwritten, and the report opens in a window), `godot --headless --dialogue-import <format> <in> [out]`, and
`DialogueImporter.convert()` / `convert_file()` from code.

**The report is the point.** Each importer returns a list of items `{file, line, severity, code, what, todo}`: the line is the source's (0 when the source
has none, as in articy's JSON), `what` says what it was and what became of it, `todo` what a person should do. `error` means the result is not a valid file
(nothing is written), `warning` means the meaning may differ or the game must provide something, `info` is a note. Nothing is dropped without an item: what has
no equivalent is kept as a comment or a `cue` where that keeps the information. The importer also writes the result, reads it back, and runs the checker over it:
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
  `<-`, knot parameters, `INCLUDE` (convert each file), sequences `{a|b|c}`, and conditions inside a line (read as the first text), labels on choices.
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

## 15. Not built yet

`[speed]` and multi-line BBCode ranges;
the kit's talk boxes inside the preview; voice for choices played by the runner; per-locale recording status stored in the editor.
