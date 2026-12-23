# Dialogue: agent guide

For an AI coding agent writing a game on this fork. Read it before you write or change a `.talk` file, play a conversation
from code, show one in an `HtmlView`, or build an editor or tool that edits dialogue.

- **Scope:** the dialogue module (`modules/dialogue/`): `.talk` and `.cast` files, `DialogueResource`, `DialogueRunner`, the script
  editor support and the kit's six dialogue templates (`modules/html_ui/kits/game_ui/ui_kit/screens/talk*.*`, section 4). The graph
  editor, translations, voice-over, barks driven by the game and a command line checker are not built yet (section 9).
- **Human docs:** the class reference (`DialogueResource`, `DialogueRunner`). Design: `webgpu_notes/pending/757.md` until it is folded in.
- **Tests:** `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[Dialogue]*"`, the kit's `talk` tests
  (`modules/html_ui/kits/game_ui/tests/run.sh --only=talk`), and this guide's checker
  (`docs/agents/tests/check_engine_guides.sh` with `GUIDES=Dialogue-Agent-Guide.md`).

## 1. The rules

1. **The text file is the truth.** Write `.talk` files as text. Anything made without text (a graph, a tool, code) goes through
   the `DialogueResource` edit methods and is written back as text; reading that text gives the same tree.
2. **Braces only.** A block is `{ ... }`. There is no indentation form. Indentation is four spaces, and the writer sets it.
3. **Every line and choice gets an id**, `#id:abc-0001`. Translations and voice-over are keyed by it. `assign_line_ids()` makes the
   missing ones and never reuses a number (the file's `//@next-id` footer remembers the highest).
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

### The six templates

The kit has six ready pages for it, all bound to the runner, all styled by the same `--dlg-*` variables, each with a script that adds what a page cannot do. Pick by
the kind of game; a conversation does not care which one is on screen.

| Template | Script (`res://ui_kit/screens/`) | Use it for | What it adds |
| --- | --- | --- | --- |
| Classic box with a portrait | `talk.gd` | RPGs and adventures | typewriter, portrait follows the mood |
| Speech bubbles | `talk_bubbles.gd` | chatter in the world, 2D and 3D | `anchor_speaker(id, node)`, `reply_anchor`: the bubble follows the speaker (`follow()`) |
| Visual novel | `talk_novel.gd` | sprites, a name plate | stage from the speaker's `side`, `sprite`, `sprite_<mood>`; cues `stage enter|exit|clear`; Auto, Skip, a backlog |
| Choice wheel | `talk_wheel.gd` | radial replies, pad or mouse | 1 to 8 replies on a ring; the stick points at one (`point_toward()`) |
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
`choose(c.index)` handlers do it (the visual novel needs its script for the stage, Auto, Skip and the backlog; the chat for its typing and history).

Text speed is the player's `gameplay/text_speed` (`--dlg-cps`); reduced motion shows the whole line at once and stops every slide and fade; a line is read to a screen reader whole,
once, from a `.dlg-sr` element, while the visible copy types itself out. A locked reply stays focusable with `aria-disabled="true"` and its reason in the button, so a pad and a screen
reader reach it; the runner refuses it. Input: click or tap the line or a reply, accept, the number keys `1` to `9`, the D-pad (the wheel also the stick).

**To restyle** set `--dlg-*` variables (a theme file, or `.dlg { --dlg-accent: gold }`); the root carries `data-speaker` and `data-mood`, so a style can follow them
(`.dlg[data-mood="afraid"] .dlg-text { color: #ff9a9a }`). **To replace a part,** copy the page and its script, keep the names it binds (`speaker`, `html`, `plain`, `portrait`,
`color`, `choices`, `has_choices`, `can_advance`, `active`) and the handlers `advance()` and `choose(c.index)`, and change the markup. **To start from nothing,**
copy `ui_kit/dialogue/starter/` (the least page that works, every part commented). The parts, every variable, the themes and the rest are on `ui_kit/dialogue/CUSTOMISING.md`;
its variable list is checked against the CSS by the kit's tests, so it cannot drift.

A speaker's own properties reach the page: `speaker marra "Marra" side:left sprite:res://a.png sprite_afraid:res://b.png` puts `side`, `sprite` and `sprite_afraid` in
`line_started`'s dictionary and `get_line()` (the visual novel reads them), and `portrait_<mood>` replaces `portrait` while a line has that mood.

## 5. The exact API

<!-- check:api -->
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
  or `info`. Codes: `parse.*` (syntax), `line.no_id`, `target.unknown`, `target.file`, `cast.file`, `expr.syntax`, `node.shadowed`.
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
- **A template is a screen, not a node you place.** It needs the kit's tokens and `kit.css` (its own sheets are linked by the page); a project that does not use the kit
  copies a page and `ui_kit/dialogue/base.css` and styles them itself.
- **A script that extends `talk_base.gd` must not name a member after a `Control` one**: `set_anchor()` is `Control`'s, which is why the bubbles' method is `anchor_speaker()`.
- **The part classes are `dlg-*`** (`dlg-name`, `dlg-text`, `dlg-choice`); phase 1's `dlg-speaker` and `ui-talk` styles moved into `base.css` and `box.css`, and the older
  scripted `dialogue` screen's classes are now `ui-line-*`.
- **A sheet a page links beats the view's stylesheets,** so a `--dlg-*` set on `:root` in such a sheet hides a theme: themes and variables go in `dialogue_theme` sheets, or in a rule for `.dlg`.

## 7. Costs

A runner does no work while idle. A line costs one `Expression` parse per `{}` and condition, cached by the runner; a whole file parses at
load in about the time of its length (the corpus of six files in `modules/dialogue/examples/` parses in under a millisecond each in the
tests). `changed` is emitted once per stop, not per statement, so a bound page updates once a line.

## 8. The script editor

`.talk` and `.cast` files open in the script editor as text, with highlighting, and the editor lists the problems of the open file (an icon
in the gutter, and the error and warning counts in the status bar). The problems are the same as `DialogueResource.get_problems()`.

## 9. Not built yet (phase 2 and later)

The node graph editor; translations and voice-over keyed by line id; barks and actors driven by the game; a `--dialogue-check` command
line tool for continuous integration; checks that a speaker is declared; `[speed]` and multi-line BBCode ranges. (The six pre-built boxes of section 4 are built.) The graph editor will use exactly the edit API of section 5, so a file made from nodes and a file
made from text are the same file.
