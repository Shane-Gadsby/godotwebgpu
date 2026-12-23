extends "ui_screen.gd"
## The screen after a defeat or a win: what happened, the numbers, and what to do next.
##
##   over.show_result({"heading": "You fell", "reason": "The light went out in the Hollow.",
##                     "stats": {"Distance": "4.2 km", "Time": "12 min"}, "can_load": true})      # "kind": "victory" for a win
##   over.retry_requested.connect(func(): ...)     # Try again (the first button, and the one that has the focus)
##   over.load_requested.connect(func(): ...)      # Load a save (shown only with can_load)
##   over.menu_requested.connect(func(): ...)      # Main menu
##
## `heading`, `reason` and the stats are the game's own words, which the game translates. `stats` is a Dictionary of name to value, or a list of
## `{"name": ..., "value": ...}`. The title is red for a defeat and green for a victory (`--ui-danger`, `--ui-success`).

signal retry_requested
signal load_requested
signal menu_requested

# What the page shows (its bindings read these).
var heading := ""
var reason := ""
var kind := "defeat"
var stats: Array[Dictionary] = []
var can_retry := true
var can_load := false


func _init() -> void:
	super()
	document = preload("game_over.html")
	model = self
	heading = tr("Game over")


func _ready() -> void:
	_focus_first()


func show_result(data: Dictionary) -> void:
	kind = String(data.get("kind", "defeat"))
	heading = String(data.get("heading", tr("Victory") if kind == "victory" else tr("Game over")))
	reason = String(data.get("reason", ""))
	can_retry = bool(data.get("can_retry", true))
	can_load = bool(data.get("can_load", false))
	stats = []
	var source: Variant = data.get("stats", [])
	if source is Dictionary:
		for key in source:
			stats.append({"name": String(key), "value": String(source[key])})
	else:
		for entry in source:
			stats.append({"name": String(entry.get("name", "")), "value": String(entry.get("value", ""))})
	notify_changed("")
	_focus_first()


func _focus_first() -> void:
	if not is_inside_tree() or el("retry") == null:
		return
	update_now()
	for id in ["retry", "load", "menu"]:
		if not el(id).has_attribute("hidden"):
			el(id).focus()
			return


func _on_retry() -> void:
	retry_requested.emit()


func _on_load() -> void:
	load_requested.emit()


func _on_menu() -> void:
	menu_requested.emit()
