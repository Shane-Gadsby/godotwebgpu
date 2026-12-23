extends "ui_screen.gd"
## Save slots, for saving and for loading: a list of slots with a picture, a name, where and how long, and when.
##
##   slots.open("load", [
##       {"id": "auto", "name": "Autosave", "location": "Hollow Gate", "playtime": 8040, "saved_at": 1797100800, "thumbnail": "user://saves/auto.png", "auto": true},
##       {"id": "slot1", "name": "Before the bridge", "location": "Hollow Gate", "playtime": 3725, "saved_at": 1797000000},
##   ], 6)                                     # mode "save" or "load", the saves there are, how many slots to show (empty ones fill up to it)
##
## An empty slot the game wants to name itself is `{"id": "slot3", "empty": true}`; the ones that fill up to `capacity` are `slot<number>`.
##   slots.save_requested.connect(func(id): ...)    # "save" mode: a slot was chosen (an occupied one after the player agreed to overwrite)
##   slots.load_requested.connect(func(id): ...)    # "load" mode
##   slots.delete_requested.connect(func(id): ...)  # after the player agreed; the slot is already gone from the list
##   slots.closed.connect(func(): ...)
##
## `playtime` is seconds and `saved_at` a Unix time. `thumbnail` is any image path: a picture the game writes to user:// is read again when its
## file changes (`reload_image()` if it was rewritten in the same second). The autosave (`"auto": true`) can be loaded and deleted
## but never saved over by the player. An empty slot cannot be loaded.

signal save_requested(id: String)
signal load_requested(id: String)
signal delete_requested(id: String)
signal closed

var mode := "load"
var saves: Array[Dictionary] = []
var capacity := 6
# What the page shows (its bindings read these).
var heading := ""
var hint := ""
var rows: Array[Dictionary] = []
var confirm_title := ""
var confirm_text := ""
var confirm_verb := ""
var _pending := {}  # {"action": "overwrite" | "delete", "id": ...}


func _init() -> void:
	super()
	document = preload("save_slots.html")
	model = self
	_rebuild()


func _ready() -> void:
	_focus_first()


func open(p_mode: String, list: Array, p_capacity: int = 6) -> void:
	mode = p_mode
	capacity = p_capacity
	saves.clear()
	for entry in list:
		saves.append(entry)
	_rebuild()
	_focus_first()


func get_slot_count() -> int:
	return rows.size()


func _rebuild() -> void:
	heading = tr("Save game") if mode == "save" else tr("Load game")
	hint = tr("Choose a slot to save to.") if mode == "save" else tr("Choose a save to continue from.")
	rows = []
	for entry in saves:
		var id := String(entry.id)
		if entry.get("empty", false):
			rows.append(_empty_row(id, rows.size() + 1))
			continue
		var auto: bool = entry.get("auto", false)
		var name := String(entry.get("name", tr("Save")))
		var thumbnail := String(entry.get("thumbnail", ""))
		var detail := String(entry.get("location", ""))
		if entry.has("playtime"):
			var minutes := int(entry.playtime) / 60
			var time_text := tr("%d h %02d min") % [minutes / 60, minutes % 60] if minutes >= 60 else tr("%d min") % minutes
			detail = time_text if detail.is_empty() else "%s, %s" % [detail, time_text]
		var when := HtmlView.format_date(float(entry.saved_at), "datetime") if entry.has("saved_at") else ""
		rows.append({
			"id": id, "number": rows.size() + 1, "name": name, "detail": detail, "when": when, "empty": false,
			"locked": mode == "save" and auto, "can_delete": true, "has_thumbnail": not thumbnail.is_empty(), "thumbnail": thumbnail,
			"label": ", ".join(_non_empty([name, detail, when])),
		})
	while rows.size() < capacity:
		rows.append(_empty_row("slot%d" % (rows.size() + 1), rows.size() + 1))
	notify_changed("heading")
	notify_changed("hint")
	notify_list_changed("rows")


func _non_empty(parts: Array) -> PackedStringArray:
	var out := PackedStringArray()
	for part in parts:
		if not String(part).is_empty():
			out.append(part)
	return out


func _empty_row(id: String, number: int) -> Dictionary:
	return {
		"id": id, "number": number, "name": tr("Empty slot"), "detail": "", "when": "", "empty": true,
		"locked": mode == "load", "can_delete": false, "has_thumbnail": false, "thumbnail": "",
		"label": "%s %d" % [tr("Empty slot"), number],
	}


func _focus_first() -> void:
	if not is_inside_tree() or el("slots") == null:
		return
	update_now()
	for button in query_selector_all(".ui-save-main"):
		if not button.has_attribute("disabled"):
			button.focus()
			return


func _find(id: String) -> Dictionary:
	for entry in saves:
		if String(entry.id) == id:
			return entry
	return {}


func _choose(id: String) -> void:
	var entry := _find(id)
	var empty: bool = entry.is_empty() or entry.get("empty", false)
	if mode == "load":
		if not empty:
			load_requested.emit(id)
		return
	if empty:
		save_requested.emit(id)
		return
	_pending = {"action": "overwrite", "id": id}
	confirm_title = tr("Overwrite this save?")
	confirm_text = tr("%s will be replaced.") % entry.get("name", tr("Save"))
	confirm_verb = tr("Overwrite")
	_show_confirm()


func _ask_delete(id: String) -> void:
	var entry := _find(id)
	if entry.is_empty() or entry.get("empty", false):
		return
	_pending = {"action": "delete", "id": id}
	confirm_title = tr("Delete this save?")
	confirm_text = tr("%s cannot be brought back.") % entry.get("name", tr("Save"))
	confirm_verb = tr("Delete")
	_show_confirm()


func _show_confirm() -> void:
	notify_changed("confirm_title")
	notify_changed("confirm_text")
	notify_changed("confirm_verb")
	el("confirm").show_modal()


func _cancel_confirm() -> void:
	_pending = {}
	el("confirm").close("cancel")


func _confirm() -> void:
	var pending := _pending
	_pending = {}
	el("confirm").close("done")
	if pending.is_empty():
		return
	if pending.action == "overwrite":
		save_requested.emit(pending.id)
	else:
		for i in saves.size():
			if String(saves[i].id) == pending.id:
				saves.remove_at(i)
				break
		_rebuild()
		delete_requested.emit(pending.id)
		_focus_first()


func _on_back() -> void:
	closed.emit()
