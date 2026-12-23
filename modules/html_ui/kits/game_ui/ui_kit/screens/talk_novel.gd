extends "talk_base.gd"
## Template 3, a visual novel: sprites on a stage, a band at the foot, Auto, Skip and a backlog.
##
##   var novel := preload("res://ui_kit/screens/talk_novel.gd").new()
##   add_child(novel)
##   novel.play(preload("res://dialogue/marra.talk"), "start", [self])
##
## In the dialogue file a speaker says what to draw and where:
##
##   speaker marra "Marra" side:left sprite:res://art/marra.png sprite_afraid:res://art/marra_afraid.png color:#e6b450
##
## `sprite` is the default picture, `sprite_<mood>` the picture while the line's mood is that one (else `sprite`, else `portrait`), `side`
## is left, right or center (a speaker with none takes the first free side). The speaker on a line is on the stage and bright, the others
## dim. The file can also move people with `cue stage enter marra left`, `cue stage exit marra` and `cue stage clear`.

## Who is on the stage: {slots: [{side, id, name, image, mood, speaking}]}. The page's #stage reads it.
var stage := {"slots": []}

var _sides := {}


func _init() -> void:
	super()
	_use_page(preload("talk_novel.html"))
	cue.connect(_on_cue)


func _bind_models() -> void:
	super()
	var stage_el := el("stage")
	if stage_el != null:
		stage_el.model = stage


func toggle_auto() -> void:
	auto = not auto


func toggle_skip() -> void:
	skip = not skip


func open_backlog() -> void:
	var dialog := el("backlog")
	if dialog != null:
		dialog.show_modal()


func close_backlog() -> void:
	var dialog := el("backlog")
	if dialog != null:
		dialog.close()


func _on_line(line: Dictionary) -> void:
	var id := String(line.get("speaker", ""))
	if id.is_empty():
		return
	var mood := String(line.get("mood", ""))
	var side := String(line.get("side", ""))
	if side.is_empty():
		side = String(_sides.get(id, ""))
	if side.is_empty():
		side = _free_side()
	_sides[id] = side
	var image := String(line.get("sprite_" + mood, line.get("sprite", line.get("portrait", ""))))
	_set_slot(side, {"side": side, "id": id, "name": String(line.get("speaker_name", id)), "image": image, "mood": mood, "speaking": true})
	for slot in stage["slots"]:
		slot["speaking"] = slot["id"] == id
	_changed_stage()


func _free_side() -> String:
	var taken: Array = stage["slots"].map(func(s: Dictionary) -> String: return s["side"])
	for side in ["left", "right", "center"]:
		if not taken.has(side):
			return side
	return "left"


func _set_slot(side: String, slot: Dictionary) -> void:
	for i in stage["slots"].size():
		if stage["slots"][i]["side"] == side:
			stage["slots"][i] = slot
			return
	stage["slots"].append(slot)


func _changed_stage() -> void:
	var stage_el := el("stage")
	if stage_el != null:
		stage_el.notify_list_changed("slots")
		stage_el.notify_changed("slots")


func _on_cue(cue_name: String, args: Array) -> void:
	if cue_name != "stage" or args.is_empty():
		return
	match String(args[0]):
		"clear":
			stage["slots"].clear()
			_sides.clear()
		"exit":
			var id := String(args[1]) if args.size() > 1 else ""
			stage["slots"] = stage["slots"].filter(func(s: Dictionary) -> bool: return s["id"] != id)
			_sides.erase(id)
		"enter":
			var id := String(args[1]) if args.size() > 1 else ""
			if not id.is_empty():
				var side := String(args[2]) if args.size() > 2 else String(_sides.get(id, _free_side()))
				_sides[id] = side
				var declared: Dictionary = _resource.get_speakers().get(id, {}) if _resource != null else {}
				var image := String(declared.get("sprite", declared.get("portrait", "")))
				_set_slot(side, {"side": side, "id": id, "name": String(declared.get("name", id)), "image": image, "mood": "", "speaking": false})
	_changed_stage()
