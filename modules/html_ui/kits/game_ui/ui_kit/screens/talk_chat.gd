extends "talk_base.gd"
## Template 6, a chat log (a messenger). Each line of the other side shows three dots for a moment, then arrives as a message; the replies
## are buttons under the list, and the one taken becomes a message on the right. The list follows the newest message, unless the player
## scrolled up to read: then a "New messages" button waits.
##
##   var chat := preload("res://ui_kit/screens/talk_chat.gd").new()
##   add_child(chat)
##   chat.play(preload("res://dialogue/marra.talk"), "start", [self])
##   chat.typing_per_character = 0.02        # seconds of dots per character of the next message
##
## `get_log_text()` is the whole conversation as plain text (a save file, a copy button).

## Seconds of dots for each character of the message about to arrive, and the least and most.
var typing_per_character := 0.03
var typing_min := 0.5
var typing_max := 2.2

var _typing_left := -1.0
var _pending: Dictionary = {}


func _init() -> void:
	super()
	_use_page(preload("talk_chat.html"))
	types_text = false


func _ready() -> void:
	super()
	var log := el("log")
	if log != null:
		log.add_event_listener("scroll", func(_e: HtmlEvent) -> void: _update_more())


## The conversation so far as plain text, one message a line.
func get_log_text() -> String:
	var lines := PackedStringArray()
	for entry in history:
		lines.append(("%s: " % entry["speaker"] if entry["kind"] == "line" else "> ") + String(entry["plain"]))
	return "\n".join(lines)


func scroll_to_newest() -> void:
	var log := el("log")
	if log == null:
		return
	update_now()
	var smooth := int(ProjectSettings.get_setting("html_ui/accessibility/reduced_motion", 0)) != 2
	log.scroll_to(Vector2(0, log.get_scroll_size().y), 1 if smooth else 0)
	var more := el("more")
	if more != null:
		more.set_attribute("hidden", "")


# A line does not show at once: the dots first, then the message, then the next line (or the replies).
func _record_line(line: Dictionary) -> void:
	_pending = line.duplicate()
	var plain := String(line.get("plain", ""))
	_typing_left = clampf(plain.length() * typing_per_character, typing_min, typing_max)
	if int(ProjectSettings.get_setting("html_ui/accessibility/reduced_motion", 0)) == 2:
		_typing_left = 0.05
	_show_typing(true)
	_arm_timers()


func _arm_timers() -> void:
	super()
	if _typing_left >= 0.0:
		set_process(true)


func _process(delta: float) -> void:
	if _typing_left >= 0.0:
		_typing_left -= delta
		if _typing_left < 0.0:
			_typing_left = -1.0
			_deliver()
	super(delta)


func _deliver() -> void:
	_show_typing(false)
	if _pending.is_empty():
		return
	var line := _pending
	_pending = {}
	super._record_line(line)
	if dialogue.get_state_id() == DialogueRunner.STATE_LINE:
		dialogue.advance()


func _on_finished(reason: String) -> void:
	if not _pending.is_empty():
		_typing_left = -1.0
		_deliver()
	_show_typing(false)
	super(reason)


func _show_typing(on: bool) -> void:
	var typing := el("typing")
	if typing != null:
		if on:
			typing.remove_attribute("hidden")
		else:
			typing.set_attribute("hidden", "")
		if on:
			typing.set_attribute("aria-label", tr("%s is typing") % dialogue.speaker)
	if on:
		_scroll_after_update.call_deferred(true)


func _add_history(entry: Dictionary) -> void:
	var log := el("log")
	var stick := true
	if log != null:
		stick = _near_bottom(log)
	super(entry)
	_scroll_after_update.call_deferred(stick)


func _near_bottom(log: HtmlElement) -> bool:
	var size := log.get_scroll_size().y
	return log.get_scroll_position().y + log.get_bounding_rect().size.y >= size - 12.0


func _scroll_after_update(stick: bool) -> void:
	if stick:
		scroll_to_newest()
	else:
		var more := el("more")
		if more != null:
			more.remove_attribute("hidden")


func _update_more() -> void:
	var log := el("log")
	var more := el("more")
	if log != null and more != null and _near_bottom(log):
		more.set_attribute("hidden", "")
