extends "ui_screen.gd"
## A dialogue box that plays a `.talk` file. The page (talk.html) is bound to a DialogueRunner, so the script only starts it and
## carries accept and the number keys:
##
##   var box := preload("res://ui_kit/screens/talk.gd").new()
##   add_child(box)
##   box.play(preload("res://dialogue/marra.talk"), "start", [self])   # `start`, a node, and what the conversation may read
##   box.finished.connect(func(reason): ...)
##   box.cue.connect(func(name, args): ...)                           # `cue camera close_up marra`
##
## Accept (or a click on the text) finishes the line being typed, then goes to the next. Choices are buttons: click one, or press its
## number. The typing speed is the player's `gameplay/text_speed` setting; reduced motion shows the whole line at once. To change how
## it looks set the --dlg-* variables in your own sheet; to change what it holds copy talk.html and keep the names it binds.

signal finished(reason: String)
signal line_started(line: Dictionary)
signal choice_made(choice: Dictionary)
signal cue(name: String, args: Array)

const SPEEDS := ["22cps", "45cps", "90cps", "none"] # the player's text speed setting, in the order of the setting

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


func _init() -> void:
	super()
	document = preload("talk.html")
	model = dialogue
	add_child(dialogue)
	dialogue.finished.connect(func(reason: String) -> void: finished.emit(reason))
	dialogue.choice_made.connect(func(choice: Dictionary) -> void: choice_made.emit(choice))
	dialogue.cue.connect(func(cue_name: String, args: Array) -> void: cue.emit(cue_name, args))
	dialogue.line_started.connect(_on_line_started)
	dialogue.choices_presented.connect(_on_choices_presented)


## Plays `node` of a dialogue file. `context` is what the conversation may read and set: an Object, a Dictionary or an Array of them.
func play(resource: DialogueResource, node := "start", context: Variant = null) -> Error:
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
	if text != null and text.typewriter_advance():
		return
	dialogue.advance()


func pick(index: int) -> void:
	dialogue.choose(index)


func _on_line_started(line: Dictionary) -> void:
	_apply_speed()
	line_started.emit(line)


func _on_choices_presented(_choices: Array) -> void:
	_focus_first_choice.call_deferred()


func _focus_first_choice() -> void:
	update_now()
	var first := query_selector(".dlg-choice:not([disabled])")
	if first != null:
		first.focus()


func _apply_speed() -> void:
	var speed: String = SPEEDS[clampi(int(kit.settings.get_value("gameplay/text_speed")), 0, SPEEDS.size() - 1)]
	var root := get_document_element()
	if root != null:
		root.set_style("--dlg-cps", speed)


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
		advance()
		get_viewport().set_input_as_handled()
