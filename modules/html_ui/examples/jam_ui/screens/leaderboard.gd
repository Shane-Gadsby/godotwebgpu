extends "res://screens/screen_base.gd"
## A scrolling list. The mouse wheel, touch drag, Up/Down and Page Up/Down all scroll the .rows element.
## The page binds to `rows` (model = self); bind:virtual builds only the rows that are in view.

var rows: Array[Dictionary] = []
var _me_index := -1


func _init() -> void:
	model = self


func _ready() -> void:
	back_to = &"menu"
	for i in Game.leaderboard.size():
		var entry := Game.leaderboard[i]
		var score := HtmlView.format_number(float(entry["score"]))
		rows.append({
			"rank": i + 1, "name": entry["name"], "score": score, "me": entry["me"],
			"label": "Rank %d, %s, %s" % [i + 1, entry["name"], score],
		})
		if entry["me"]:
			_me_index = i
	notify_list_changed("rows")
	focus_element(".btn")
	_on_find_me()


func _on_find_me() -> void:
	if _me_index >= 0:
		query_selector("#rows").scroll_to_index(_me_index, "center")
