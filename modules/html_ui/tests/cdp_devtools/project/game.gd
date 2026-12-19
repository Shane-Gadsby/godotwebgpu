extends Control
# The game of game_test.mjs: two pages, a score that can be made to change every frame, and the commands of gcmd.json (answered in gout.json).

static var scenes := 0
var dir := OS.get_environment("CDP_TEST_DIR")
var counting := false
var score := 0
var clicks := 0
var last_seq := -1


func _ready() -> void:
	process_mode = PROCESS_MODE_ALWAYS
	scenes += 1
	$Hud.document = load("res://game.html")
	$Menu.load_html_string(FileAccess.get_file_as_string("res://menu.html"), "res://menu.html")
	$Hud.query_selector("#use").add_event_listener("click", func(_e): clicks += 1)


func _process(_delta: float) -> void:
	if counting:
		score += 1
		$Hud.query_selector("#score").text_content = str(score)
	var path := dir.path_join("gcmd.json")
	if not FileAccess.file_exists(path):
		return
	var cmd = JSON.parse_string(FileAccess.get_file_as_string(path))
	if typeof(cmd) != TYPE_DICTIONARY or int(cmd.seq) == last_seq:
		return
	last_seq = int(cmd.seq)
	DirAccess.remove_absolute(path)
	var out := {"seq": cmd.seq, "scenes": scenes}
	match cmd.cmd:
		"read":
			var view = get_node(cmd.get("view", "Hud"))
			var e = view.query_selector(cmd.selector)
			out["found"] = e != null
			if e != null:
				var r: Rect2 = e.get_bounding_rect()
				var at: Vector2 = view.get_global_transform_with_canvas() * r.get_center()
				out.merge({"color": e.get_computed_style("color"), "text": e.text_content, "html": e.outer_html, "x": at.x, "y": at.y})
		"count":
			counting = cmd.on
		"add":
			var row = $Hud.create_element("span")
			row.set_attribute("id", cmd.id)
			row.text_content = "new"
			$Hud.query_selector("#bag").append_child(row)
		"remove":
			$Hud.query_selector(cmd.selector).remove()
		"first":
			var bag = $Hud.query_selector("#bag")
			bag.insert_before($Hud.query_selector(cmd.selector), bag.get_children()[0])
		"pause":
			get_tree().paused = cmd.on
		"scene":
			get_tree().reload_current_scene.call_deferred()
		"click":
			for pressed in [true, false]:
				var b := InputEventMouseButton.new()
				b.button_index = MOUSE_BUTTON_LEFT
				b.pressed = pressed
				b.position = Vector2(cmd.x, cmd.y)
				b.global_position = b.position
				Input.parse_input_event(b)
			Input.flush_buffered_events()
		"shot":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(cmd.path)
	out["clicks"] = clicks
	out["score"] = score
	out["nodes"] = get_tree().root.get_child_count()
	var f := FileAccess.open(dir.path_join("gout.tmp"), FileAccess.WRITE)
	f.store_string(JSON.stringify(out))
	f.close()
	DirAccess.rename_absolute(dir.path_join("gout.tmp"), dir.path_join("gout.json"))
	if cmd.cmd == "break":
		breakpoint
