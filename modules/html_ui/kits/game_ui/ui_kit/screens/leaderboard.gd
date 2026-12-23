extends "ui_screen.gd"
## A leaderboard: tabs for which scores (world, friends, today), and a list that stays quick however long it is (a `bind:virtual` list builds only
## the rows in view, so 100,000 entries cost what 20 do).
##
##   board.set_scopes([{"id": "world", "label": "World"}, {"id": "friends", "label": "Friends"}])   # labels are the game's, translated by it
##   board.scope_changed.connect(func(id): board.set_loading(); fetch_scores(id))
##   board.set_entries([{"name": "Ada Marsh", "score": 12400}, {"name": "You", "score": 9800, "me": true}])   # best first; "rank" if it is not the position
##   board.set_error("The score server did not answer.")
##   board.closed.connect(func(): ...)
##
## "Find me" scrolls to the entry marked `"me": true` and is dimmed when there is none. Rows are 48 px tall (a virtual list needs one fixed height);
## a player name that does not fit is cut with an ellipsis. Scores are written with the player's number format.

signal closed
signal scope_changed(id: String)

# What the page shows (its bindings read these).
var heading := ""
var scopes: Array[Dictionary] = []
var rows: Array[Dictionary] = []
var state := "empty"   # "loading", "ready", "empty" or "error"
var note := ""
var can_jump := false
var active_scope := ""
var _me := -1


func _init() -> void:
	super()
	document = preload("leaderboard.html")
	model = self
	heading = tr("Leaderboard")
	note = tr("No scores yet.")


func set_scopes(list: Array) -> void:
	scopes = []
	for entry in list:
		scopes.append({"id": String(entry.id), "label": String(entry.get("label", entry.id))})
	if active_scope.is_empty() and not scopes.is_empty():
		active_scope = scopes[0].id
	notify_list_changed("scopes")
	notify_changed("active_scope")


func set_entries(list: Array) -> void:
	rows = []
	_me = -1
	for i in list.size():
		var entry: Dictionary = list[i]
		var rank := int(entry.get("rank", i + 1))
		var score := HtmlView.format_number(float(entry.get("score", 0)))
		var me: bool = entry.get("me", false)
		if me and _me < 0:
			_me = i
		rows.append({
			"key": str(i), "rank": rank, "name": String(entry.get("name", "")), "score": score, "me": me,
			"label": (tr("Rank %d, you, %s") if me else tr("Rank %d, %s, %s")) % ([rank, score] if me else [rank, String(entry.get("name", "")), score]),
		})
	can_jump = _me >= 0
	_set_state("ready" if not rows.is_empty() else "empty", tr("No scores yet."))
	notify_list_changed("rows")
	notify_changed("can_jump")


func set_loading() -> void:
	rows = []
	_me = -1
	can_jump = false
	_set_state("loading", tr("Loading scores..."))
	notify_list_changed("rows")
	notify_changed("can_jump")


func set_error(text: String) -> void:
	rows = []
	_me = -1
	can_jump = false
	_set_state("error", text)
	notify_list_changed("rows")
	notify_changed("can_jump")


func get_state() -> String:
	return state


## Scrolls to the player's own entry and returns whether there was one.
func jump_to_me() -> bool:
	if _me < 0:
		return false
	update_now()
	return el("board").scroll_to_index(_me, "center")


func _set_state(new_state: String, text: String) -> void:
	state = new_state
	note = text
	notify_changed("state")
	notify_changed("note")


func _on_scope_changed(event: HtmlEvent) -> void:
	active_scope = event.related_target.get_attribute("data-scope")
	notify_changed("active_scope")
	scope_changed.emit(active_scope)


func _on_back() -> void:
	closed.emit()
