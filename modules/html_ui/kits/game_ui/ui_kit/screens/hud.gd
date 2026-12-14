extends "ui_screen.gd"
## The heads-up display. It takes no input and never gets focus: pointer events pass through to the game.
##
##   hud.set_meter("health", 70, 100)           # "health", "stamina", "mana"
##   hud.set_objective("Reach the lighthouse")
##   hud.notify("Picked up a lantern", "success")   # "", "success", "warning", "danger"
##   hud.show_interact("interact", "Open the door")  # the key glyph follows the device in use
##   hud.hide_interact()
##   hud.set_hotbar([{"icon": "S", "count": 1}, {"icon": "res://icons/sword.png", "name": "Sword"}], selected_index)
##   hud.set_ammo(12, 90)

const NOTIFICATION_SECONDS := 4.0
const MAX_NOTIFICATIONS := 4

var _toasts: Array[Dictionary] = []


func _init() -> void:
	super()
	document = preload("hud.html")
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE


func _ready() -> void:
	set_process(true)


func set_meter(id: String, value: float, maximum: float = 100.0) -> void:
	var meter := el(id)
	if meter == null:
		return
	meter.set_attribute("value", str(value))
	meter.set_attribute("max", str(maximum))


func set_objective(text: String) -> void:
	el("objective").text_content = text
	var box := el("objective").get_parent()
	if text.is_empty():
		box.set_attribute("hidden", "")
	else:
		box.remove_attribute("hidden")


func set_ammo(current: int, reserve: int) -> void:
	el("ammo").text_content = str(current)
	el("reserve").text_content = "/ %d" % reserve


## A line in the corner feed; it leaves by itself after a few seconds, and the oldest goes when there are too many.
func notify(text: String, kind: String = "") -> void:
	var item := create_element("li")
	item.text_content = text
	if not kind.is_empty():
		item.add_class(kind)
	el("feed").append_child(item)
	_toasts.append({"element": item, "left": NOTIFICATION_SECONDS})
	while _toasts.size() > MAX_NOTIFICATIONS:
		var old: Dictionary = _toasts.pop_front()
		old.element.remove()


func get_notification_count() -> int:
	return _toasts.size()


func show_interact(action: String, text: String) -> void:
	el("interact-key").set_attribute("action", action)
	el("interact-text").text_content = text
	el("interact").remove_attribute("hidden")


func hide_interact() -> void:
	el("interact").set_attribute("hidden", "")


## slots: [{"icon": "S", "count": 3}, ...]; the number key's glyph (action "slot_<n>") is shown when the project has the action.
## `icon` is an image path (anything with a "/" in it, `res://`, `uid://` or `user://`), or a short text when the game has no art yet;
## `name` is what a screen reader says (the icon's text when it is a letter).
func set_hotbar(slots: Array, selected: int = 0) -> void:
	var html := ""
	for i in slots.size():
		var slot: Dictionary = slots[i]
		var action := "hotbar_%d" % (i + 1)
		var key := "<span class=\"key\">%d</span>" % (i + 1)
		var count := "<span class=\"qty\">%d</span>" % slot.count if int(slot.get("count", 0)) > 1 else ""
		var icon := String(slot.get("icon", ""))
		var glyph := "<img src=\"%s\" alt=\"\">" % icon.xml_escape(true) if icon.contains("/") else icon.xml_escape()
		var label := String(slot.get("name", "" if icon.contains("/") else icon))
		html += "<li class=\"%s\" aria-label=\"%s\">%s%s%s</li>" % ["-selected" if i == selected else "", label.xml_escape(true), key, glyph, count]
	el("hotbar").inner_html = html


func _process(delta: float) -> void:
	for i in range(_toasts.size() - 1, -1, -1):
		_toasts[i].left -= delta
		if _toasts[i].left <= 0.0:
			_toasts[i].element.remove()
			_toasts.remove_at(i)
