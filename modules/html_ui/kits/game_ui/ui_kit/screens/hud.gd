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

# What the page shows. The page reads these; the calls below change them and say which one changed.
var meters := {
	"health": {"value": 100.0, "max": 100.0}, "stamina": {"value": 100.0, "max": 100.0}, "mana": {"value": 100.0, "max": 100.0},
}
var objective := ""
var ammo := 0
var ammo_reserve := 0
var interact_action := "interact"
var interact_text := ""
var interact_shown := false
var hotbar: Array[Dictionary] = []
var feed: Array[Dictionary] = []   # {id, text, kind, left}
var _next_toast := 0


func _init() -> void:
	super()
	document = preload("hud.html")
	model = self
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE


func _ready() -> void:
	set_process(true)


func set_meter(id: String, value: float, maximum: float = 100.0) -> void:
	if not meters.has(id):
		return
	meters[id] = {"value": value, "max": maximum}
	notify_changed("meters.%s" % id)


func set_objective(text: String) -> void:
	objective = text
	notify_changed("objective")


func set_ammo(current: int, reserve: int) -> void:
	ammo = current
	ammo_reserve = reserve
	notify_changed("ammo")
	notify_changed("ammo_reserve")


## A line in the corner feed; it leaves by itself after a few seconds, and the oldest goes when there are too many.
func notify(text: String, kind: String = "") -> void:
	feed.append({"id": _next_toast, "text": text, "kind": kind, "left": NOTIFICATION_SECONDS})
	_next_toast += 1
	while feed.size() > MAX_NOTIFICATIONS:
		feed.pop_front()
	notify_list_changed("feed")


func get_notification_count() -> int:
	return feed.size()


func show_interact(action: String, text: String) -> void:
	interact_action = action
	interact_text = text
	interact_shown = true
	notify_changed("interact_action")
	notify_changed("interact_text")
	notify_changed("interact_shown")


func hide_interact() -> void:
	interact_shown = false
	notify_changed("interact_shown")


## slots: [{"icon": "S", "count": 3}, ...]; the number key's glyph (action "slot_<n>") is shown when the project has the action.
## `icon` is an image path (anything with a "/" in it, `res://`, `uid://` or `user://`), or a short text when the game has no art yet;
## `name` is what a screen reader says (the icon's text when it is a letter).
func set_hotbar(slots: Array, selected: int = 0) -> void:
	hotbar = []
	for i in slots.size():
		var slot: Dictionary = slots[i]
		var icon := String(slot.get("icon", ""))
		var is_image := icon.contains("/")
		hotbar.append({
			"number": i + 1, "selected": i == selected, "count": int(slot.get("count", 0)), "is_image": is_image,
			"icon": icon if is_image else "", "glyph": "" if is_image else icon,
			"label": String(slot.get("name", "" if is_image else icon)),
		})
	notify_changed("hotbar")


func _process(delta: float) -> void:
	var expired := false
	for i in range(feed.size() - 1, -1, -1):
		feed[i].left -= delta
		if feed[i].left <= 0.0:
			feed.remove_at(i)
			expired = true
	if expired:
		notify_list_changed("feed")
