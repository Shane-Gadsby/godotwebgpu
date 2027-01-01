extends "ui_screen.gd"
## What the six dialogue templates share: a DialogueRunner as the page's model, and everything around it that a page cannot do alone.
## A template's script is `extends "talk_base.gd"`, sets `document` in `_init()`, and adds what is its own.
##
##   var box := preload("res://ui_kit/screens/talk.gd").new()   # or talk_bubbles, talk_novel, talk_wheel, talk_subtitles, talk_chat
##   add_child(box)
##   box.dialogue_theme = "parchment"                           # light, dark, parchment, scifi; or the path of your own sheet
##   box.play(preload("res://dialogue/marra.talk"), "start", {"Quest": quest})
##   box.finished.connect(func(reason): ...)
##   box.cue.connect(func(name, args): ...)                     # `cue camera close_up marra`
##
## The page needs no script to show a conversation (`view.model = runner` is enough: the pages bind `speaker`, `html`, `choices`, call
## `advance()` and `choose()` on the runner). This script adds what a page cannot do: the typewriter's accept, the number keys, focus on the
## first reply, Auto and Skip, a timed reply, the history that the backlog and the chat log show, and the theme.

signal finished(reason: String)
signal line_started(line: Dictionary)
signal choice_made(choice: Dictionary)
signal cue(name: String, args: Array)
## The history changed (a line or a reply was added).
signal history_changed

const SPEEDS := ["22cps", "45cps", "90cps", "none"] # the player's text speed setting, in the order of the setting
const THEMES := ["light", "dark", "parchment", "scifi"]
const HISTORY_LIMIT := 200

var dialogue := DialogueRunner.new()

## Pseudo-localisation for testing how the box copes with other languages: 0 is the text as written, 1 accents it, 2 lengthens it
## (and marks the end with a closing mark), 3 does both. It applies from the next line. See DialogueLocalisation.PseudoMode.
var pseudo_localisation: int:
	get:
		return dialogue.pseudo_localisation
	set(value):
		dialogue.pseudo_localisation = value

## Where recordings of the lines are found by line ID and locale (a DialogueVoiceBank). With none, the box is silent.
var voice_bank: DialogueVoiceBank:
	get:
		return dialogue.voice_bank
	set(value):
		dialogue.voice_bank = value

## Lines and replies so far, oldest first: {n, kind ("line" or "reply"), speaker, speaker_id, plain, html, color, mood, portrait, side}.
var history: Array = []

## The look: one of THEMES, or the path of your own sheet (a style sheet of --dlg-* variables). "" is the kit's own style.
var dialogue_theme := "":
	set(value):
		dialogue_theme = value
		_apply_theme()

## Goes to the next line by itself once the line has been read (barks, cutscenes, a visual novel's Auto button).
var auto := false:
	set(value):
		auto = value
		_rearm_reading()
		_sync_toggle("auto-button", auto)
## Goes on at once at every line, and stops at the first set of replies (the Skip button).
var skip := false:
	set(value):
		skip = value
		_rearm_reading()
		_sync_toggle("skip-button", skip)
## Seconds the player has to answer; 0 is as long as they like. When it runs out, `timeout_choice` is taken.
var choice_timeout := 0.0
## The reply taken when the time runs out: an index, or -1 for the `[fallback]` reply, else the first one that can be taken.
var timeout_choice := -1
## Reading time of an automatic line: this much, plus `auto_per_character` for every character, after the line has been typed.
var auto_base := 1.0
var auto_per_character := 0.03
## False for a template that does not type its text out (subtitles, chat).
var types_text := true
## Keeps the history (a template with no log can turn it off).
var records_history := true

var _auto_left := -1.0
var _timeout_left := -1.0
var _history_n := 0
var _theme_sheet: CssStyleSheet
var _resource: DialogueResource


func _init() -> void:
	super()
	model = dialogue
	add_child(dialogue)
	dialogue.finished.connect(_on_finished)
	dialogue.choice_made.connect(_on_choice_made)
	dialogue.cue.connect(func(cue_name: String, args: Array) -> void: cue.emit(cue_name, args))
	dialogue.line_started.connect(_on_line_started)
	dialogue.choices_presented.connect(_on_choices_presented)
	kit.style_changed.connect(func(_s: String) -> void: _apply_theme())
	set_process(false)


## Plays `node` (or a pool) of a dialogue file. `context` is what the conversation may read and set: an Object, a Dictionary or an Array of them.
func play(resource: DialogueResource, node := "start", context: Variant = null) -> Error:
	_resource = resource
	history.clear()
	_history_n = 0
	_notify_history()
	_apply_speed()
	return dialogue.start(resource, node, context)


## The same, from a path.
func play_file(path: String, node := "start", context: Variant = null) -> Error:
	var resource := load(path) as DialogueResource
	if resource == null:
		push_error("The dialogue file '%s' could not be loaded." % path)
		return ERR_FILE_NOT_FOUND
	return play(resource, node, context)


func is_playing() -> bool:
	return dialogue.is_active()


func stop() -> void:
	dialogue.stop()


## Accept: shows the rest of the line being typed (or goes on at a wait for input), and when the line is whole goes to the next.
func advance() -> void:
	if dialogue.get_state_id() != DialogueRunner.STATE_LINE:
		return
	var text := el("text")
	if text != null and types_text and text.typewriter_advance():
		return
	dialogue.advance()


## Takes reply `index` (what the page's buttons and the number keys call).
func pick(index: int) -> void:
	dialogue.choose(index)


## Seconds a line of this many characters takes to type at the player's text speed (0 when it does not type, or the speed is "none").
func type_time(characters: int) -> float:
	if not types_text:
		return 0.0
	var speed: String = SPEEDS[clampi(int(kit.settings.get_value("gameplay/text_speed")), 0, SPEEDS.size() - 1)]
	if speed == "none" or int(ProjectSettings.get_setting("html_ui/accessibility/reduced_motion", 0)) == 2:
		return 0.0
	return characters / float(speed.trim_suffix("cps"))


# ---------------------------------------------------------------------------------------------------------------------
# Runner events


func _on_line_started(line: Dictionary) -> void:
	_apply_speed()
	_timeout_left = -1.0
	_set_timed(false)
	if records_history:
		_record_line(line)
	_on_line(line)
	line_started.emit(line)
	_auto_left = _read_time(String(line.get("plain", "")))
	_arm_timers()


func _on_choices_presented(choices: Array) -> void:
	skip = false
	_auto_left = -1.0
	_focus_first_choice.call_deferred()
	if choice_timeout > 0.0 and not choices.is_empty():
		_timeout_left = choice_timeout
		_set_timed(true)
	_arm_timers()


func _on_choice_made(choice: Dictionary) -> void:
	_timeout_left = -1.0
	_set_timed(false)
	if records_history:
		_record_reply(choice)
	choice_made.emit(choice)
	_arm_timers()


func _on_finished(reason: String) -> void:
	_auto_left = -1.0
	_timeout_left = -1.0
	_set_timed(false)
	_arm_timers()
	finished.emit(reason)


## A template reacts to a line here (its stage, its anchor).
func _on_line(_line: Dictionary) -> void:
	pass


func _read_time(plain: String) -> float:
	if not (auto or skip):
		return -1.0
	if skip:
		return 0.05
	return type_time(plain.length()) + auto_base + auto_per_character * plain.length()


# ---------------------------------------------------------------------------------------------------------------------
# Auto, Skip and the timed reply: one _process, on only while one of them waits


## Auto or Skip was switched: the line on screen is waited for again (or no longer).
func _rearm_reading() -> void:
	if dialogue.get_state_id() == DialogueRunner.STATE_LINE:
		_auto_left = _read_time(dialogue.plain)
	elif not (auto or skip):
		_auto_left = -1.0
	_arm_timers()


func _arm_timers() -> void:
	set_process(_auto_left >= 0.0 or _timeout_left >= 0.0)


func _process(delta: float) -> void:
	if _auto_left >= 0.0 and dialogue.get_state_id() == DialogueRunner.STATE_LINE:
		_auto_left -= delta
		if _auto_left < 0.0:
			_auto_left = -1.0
			dialogue.advance()
	if _timeout_left >= 0.0 and dialogue.has_choices:
		_timeout_left -= delta
		if _timeout_left < 0.0:
			_timeout_left = -1.0
			_take_timeout_choice()
	_arm_timers()


func _take_timeout_choice() -> void:
	var choices := dialogue.get_choices()
	var pick_index := timeout_choice
	if pick_index < 0:
		for c in choices:
			if c.get("fallback", false) and c.get("enabled", true):
				pick_index = int(c["index"])
				break
	if pick_index < 0:
		for c in choices:
			if c.get("enabled", true):
				pick_index = int(c["index"])
				break
	if pick_index >= 0:
		dialogue.choose(pick_index)


func _set_timed(on: bool) -> void:
	var root := query_selector(".dlg")
	var fill := el("timer")
	if root == null:
		return
	if on:
		root.set_attribute("data-timed", "")
		if fill != null:
			fill.animate([{"transform": "scaleX(1)"}, {"transform": "scaleX(0)"}], {"duration": int(choice_timeout * 1000.0), "easing": "linear", "fill": "forwards"})
	else:
		root.remove_attribute("data-timed")


# ---------------------------------------------------------------------------------------------------------------------
# History


func _record_line(line: Dictionary) -> void:
	_add_history({
		"kind": "line",
		"speaker": String(line.get("speaker_name", line.get("speaker", ""))),
		"speaker_id": String(line.get("speaker", "")),
		"plain": String(line.get("plain", "")),
		"html": String(line.get("html", "")),
		"color": String(line.get("color", "")),
		"mood": String(line.get("mood", "")),
		"portrait": String(line.get("portrait", "")),
		"side": String(line.get("side", "left")),
	})


func _record_reply(choice: Dictionary) -> void:
	_add_history({
		"kind": "reply", "speaker": "", "speaker_id": "", "plain": String(choice.get("plain", "")), "html": String(choice.get("html", "")),
		"color": "", "mood": "", "portrait": "", "side": "right",
	})


func _add_history(entry: Dictionary) -> void:
	_history_n += 1
	entry["n"] = _history_n
	history.append(entry)
	if history.size() > HISTORY_LIMIT:
		history.pop_front()
		_notify_history()
	else:
		var log := el("log")
		if log != null:
			log.notify_list_changed("entries")
	history_changed.emit()


## A template calls this in `_init()` for its page: the page is loaded and the parts that have a model of their own (the log) get it.
func _use_page(page: HtmlDocument) -> void:
	document = page
	_bind_models()


## The parts of the page that read something other than the runner: the log reads the history. A template adds its own.
func _bind_models() -> void:
	var log := el("log")
	if log != null:
		log.model = {"entries": history}


func _notify_history() -> void:
	var log := el("log")
	if log != null:
		log.notify_changed("")


# ---------------------------------------------------------------------------------------------------------------------
# Typewriter, keys, focus, theme


func _ready() -> void:
	_apply_theme()
	_sync_toggle("auto-button", auto)
	_sync_toggle("skip-button", skip)


func _sync_toggle(id: String, on: bool) -> void:
	var button := el(id)
	if button != null:
		button.set_attribute("aria-pressed", "true" if on else "false")


func _apply_speed() -> void:
	var speed: String = SPEEDS[clampi(int(kit.settings.get_value("gameplay/text_speed")), 0, SPEEDS.size() - 1)]
	var root := get_document_element()
	if root != null:
		root.set_style("--dlg-cps", speed)


func _focus_first_choice() -> void:
	if not dialogue.has_choices:
		return
	update_now()
	var first := query_selector(".dlg-choice:not(.locked)")
	if first == null:
		first = query_selector(".dlg-choice")
	if first != null:
		first.focus()


func _apply_theme() -> void:
	var sheets: Array[CssStyleSheet] = kit.get_sheets()
	_theme_sheet = null
	if not dialogue_theme.is_empty():
		var path := dialogue_theme
		if THEMES.has(dialogue_theme):
			path = (get_script() as Script).resource_path.get_base_dir().path_join("../dialogue/themes/%s.css" % dialogue_theme).simplify_path()
		_theme_sheet = load(path) as CssStyleSheet
		if _theme_sheet == null:
			push_warning("The dialogue theme '%s' is not a style sheet." % dialogue_theme)
		else:
			sheets.append(_theme_sheet)
	stylesheets = sheets


func _input(event: InputEvent) -> void:
	if not is_visible_in_tree() or not dialogue.is_active():
		return
	if event is InputEventKey and event.pressed and not event.echo and dialogue.has_choices:
		var n: int = event.keycode - KEY_1
		if n >= 0 and n < mini(dialogue.get_choices().size(), 9):
			if dialogue.choose(n):
				get_viewport().set_input_as_handled()
			return
	if event.is_action_pressed("ui_accept") and dialogue.get_state_id() == DialogueRunner.STATE_LINE:
		if _accept_pressed():
			get_viewport().set_input_as_handled()


## Accept at a line. A template that wants it for something else overrides this and returns false.
func _accept_pressed() -> bool:
	advance()
	return true
