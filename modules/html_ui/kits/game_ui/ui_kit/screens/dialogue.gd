extends "ui_screen.gd"
## A dialogue box: a speaker, text that types itself out, and replies the player picks.
##
##   dialogue.start([
##       {"speaker": "Marra", "text": "The lantern is failing."},
##       {"speaker": "Marra", "text": "Will you carry it?", "choices": [
##           {"id": "yes", "text": "I will."}, {"id": "no", "text": "Not today."}]},
##   ])
##   dialogue.choice_made.connect(func(id, line_index): ...)
##   dialogue.finished.connect(func(): ...)
##
## Accept (or a click) finishes the line being typed, then goes to the next. A line with `choices` waits for one: click it, or press its
## number. The typing speed is the player's `gameplay/text_speed` setting, and reduced motion types nothing: the whole line shows at once.

signal choice_made(id: String, line_index: int)
signal line_shown(index: int)
signal finished

const SPEEDS := [22.0, 45.0, 90.0, 0.0] # characters a second; 0 is instant

var lines: Array = []
var index := -1
var _full := ""
var _shown := 0.0
var _typing := false
var _choices: Array = []


func _init() -> void:
	super()
	document = preload("dialogue.html")


func _ready() -> void:
	el("text").add_event_listener("click", func(_e): advance())
	el("portrait").add_event_listener("click", func(_e): advance())
	get_document_element().add_event_listener("click", _on_page_click)
	set_process(true)


func start(list: Array) -> void:
	lines = list
	index = -1
	advance()


func is_typing() -> bool:
	return _typing


func get_choices() -> Array:
	return _choices


## Finishes the line being typed; when it is whole, moves to the next one (unless it is waiting for a reply).
func advance() -> void:
	if _typing:
		_finish_typing()
		return
	if not _choices.is_empty():
		return
	if index + 1 >= lines.size():
		finished.emit()
		return
	_show_line(index + 1)


func choose(choice_index: int) -> void:
	if choice_index < 0 or choice_index >= _choices.size():
		return
	var id := String(_choices[choice_index].get("id", str(choice_index)))
	var at := index
	_choices = []
	el("choices").inner_html = ""
	choice_made.emit(id, at)
	var next: Variant = lines[at].get("choices", [])[choice_index].get("goto", null)
	if next != null:
		_show_line(int(next))
	else:
		advance()


func _show_line(i: int) -> void:
	index = i
	var line: Dictionary = lines[i]
	var speaker := String(line.get("speaker", ""))
	el("speaker").text_content = speaker
	var portrait := String(line.get("portrait", ""))
	el("portrait").inner_html = "<img src=\"%s\" alt=\"\">" % portrait.xml_escape(true) if portrait.contains("/") else (speaker.left(1).xml_escape() if portrait.is_empty() else portrait.xml_escape())
	_full = String(line.get("text", ""))
	_choices = line.get("choices", [])
	_shown = 0.0
	el("choices").inner_html = ""
	var speed: float = SPEEDS[clampi(int(kit.settings.get_value("gameplay/text_speed")), 0, SPEEDS.size() - 1)]
	if speed <= 0.0 or _wants_reduced_motion():
		_show_chars(_full.length())
		_typing = false
		_after_line()
	else:
		_typing = true
		_show_chars(0)
	line_shown.emit(i)


func _wants_reduced_motion() -> bool:
	return int(kit.settings.get_value("access/reduced_motion")) == 2


func _process(delta: float) -> void:
	if not _typing:
		return
	var speed: float = SPEEDS[clampi(int(kit.settings.get_value("gameplay/text_speed")), 0, SPEEDS.size() - 1)]
	_shown += delta * speed
	if _shown >= _full.length():
		_finish_typing()
	else:
		_show_chars(int(_shown))


func _finish_typing() -> void:
	_typing = false
	_show_chars(_full.length())
	_after_line()


func _show_chars(count: int) -> void:
	# The whole line is the accessible name, so a screen reader does not read it a letter at a time.
	el("text").text_content = _full.left(count)
	el("text").set_attribute("aria-label", _full)


func _after_line() -> void:
	var html := ""
	for i in _choices.size():
		html += "<li><button data-choice=\"%d\"><span class=\"n\">%d</span> %s</button></li>" % [i, i + 1, String(_choices[i].get("text", "")).xml_escape()]
	el("choices").inner_html = html
	for button in query_selector_all("[data-choice]"):
		var n := int(button.get_attribute("data-choice"))
		button.add_event_listener("click", func(_e): choose(n))
	if _choices.is_empty():
		el("advance").remove_attribute("hidden")
		el("advance-text").text_content = tr("Continue") if index + 1 < lines.size() else tr("Close")
	else:
		el("advance").set_attribute("hidden", "")
		var first := query_selector("[data-choice]")
		if first:
			first.focus()


func _on_page_click(event: HtmlEvent) -> void:
	# A click on the box (not a reply) moves the talk on.
	var target: HtmlElement = event.target
	if target != null and target.closest("button") == null:
		advance()


func _input(event: InputEvent) -> void:
	if not is_visible_in_tree():
		return
	if event is InputEventKey and event.pressed and not event.echo and not _choices.is_empty():
		var n: int = event.keycode - KEY_1
		if n >= 0 and n < mini(_choices.size(), 9):
			choose(n)
			get_viewport().set_input_as_handled()
			return
	if event.is_action_pressed("ui_accept") and (_typing or _choices.is_empty()):
		advance()
		get_viewport().set_input_as_handled()
