extends Control
# The game of game_test.mjs: two pages, a score that can be made to change every frame, and the commands of gcmd.json (answered in gout.json).
# Run as one of several instances (debugger_multi_test.mjs, `-- --slot=2`), it reads gcmd2.json and answers in gout2.json, and its hero is "Hero2".

static var scenes := 0
var dir := OS.get_environment("CDP_TEST_DIR")
var counting := false
var score := 0
var clicks := 0
var last_seq := -1
var hits := {} # the clicks each element made with the id of `paint` has had
var keys: Array = [] # the keydown events the button #use has had
var hero: Hero # the model of the HUD: what the console reads (board task 669)
var slot := "" # "2" for the instance started with `--slot=2`: its own command and answer files


func _ready() -> void:
	process_mode = PROCESS_MODE_ALWAYS
	scenes += 1
	$Hud.document = load("res://game.html")
	$Menu.load_html_string(FileAccess.get_file_as_string("res://menu.html"), "res://menu.html")
	$Hud.query_selector("#use").add_event_listener("click", func(_e): clicks += 1)
	$Hud.query_selector("#use").add_event_listener("keydown", func(e): keys.append(e.get_key()))
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--slot="):
			slot = arg.substr(7)
	hero = Hero.new()
	if not slot.is_empty():
		hero.label = "Hero" + slot
	$Hud.model = hero
	print("game ready ", scenes)


# A view of the page of menu.html made now, in the scene tree wherever `parent` is (the picture pane's tests make one in a CanvasLayer and one in a
# SubViewport).
func _make_view(parent: Node, view_name: String, rect: Rect2) -> HtmlView:
	var v := HtmlView.new()
	v.name = view_name
	v.position = rect.position
	v.size = rect.size
	parent.add_child(v)
	v.load_html_string(FileAccess.get_file_as_string("res://menu.html"), "res://menu.html")
	return v


func _boom() -> void:
	var nothing = null
	nothing.explode()


func _vec(a) -> Variant:
	return Vector2(a[0], a[1]) if a is Array else a


func _process(_delta: float) -> void:
	if counting:
		score += 1
		$Hud.query_selector("#score").text_content = str(score)
	var path := dir.path_join("gcmd%s.json" % slot)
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
				out.merge({"color": e.get_computed_style("color"), "text": e.text_content, "html": e.outer_html, "x": at.x, "y": at.y, "lx": r.get_center().x, "ly": r.get_center().y})
		"count":
			counting = cmd.on
		"boom":
			call_deferred("_boom") # A script error in a call of its own: it ends that call, not this command.
			out["boomed"] = true
		"gold":
			out["gold"] = hero.add_gold(int(cmd.get("n", 5))) # A call a breakpoint in hero.gd can stop (board task 671).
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
		"paint":
			# An absolutely placed box of one colour in a view, which counts the clicks it gets under hits[id].
			var view = get_node(cmd.get("view", "Hud"))
			var box = view.create_element("div")
			box.set_attribute("id", cmd.id)
			box.set_attribute("style", "position:absolute;%s" % cmd.style)
			var id: String = cmd.id
			box.add_event_listener("click", func(_e): hits[id] = hits.get(id, 0) + 1)
			view.query_selector("body").append_child(box)
		"set":
			get_node(cmd.get("view", "Hud")).set(cmd.prop, _vec(cmd.value))
		"say":
			match cmd.get("kind", "print"):
				"warn":
					push_warning(cmd.text)
				"error":
					push_error(cmd.text)
				"printerr":
					printerr(cmd.text)
				_:
					print(cmd.text)
		"flood":
			for i in int(cmd.n):
				print("flood ", i)
		"hero":
			out["gold"] = hero.gold
		"temp":
			var n := Node.new()
			n.name = "Temp"
			add_child(n)
		"temp_free":
			$Temp.free()
		"layer":
			var layer := CanvasLayer.new()
			layer.name = "Layer"
			layer.offset = Vector2(40, 30)
			add_child(layer)
			_make_view(layer, "Layered", Rect2(0, 0, 300, 160))
		"subview":
			var box := SubViewportContainer.new()
			box.name = "Box"
			box.position = Vector2(620, 10)
			add_child(box)
			var port := SubViewport.new()
			port.name = "Port"
			port.size = Vector2i(300, 200)
			box.add_child(port)
			_make_view(port, "Sub", Rect2(0, 0, 300, 200))
		"shot":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(cmd.path)
	out["clicks"] = clicks
	out["hits"] = hits
	out["keys"] = keys
	out["score"] = score
	out["nodes"] = get_tree().root.get_child_count()
	var f := FileAccess.open(dir.path_join("gout%s.tmp" % slot), FileAccess.WRITE)
	f.store_string(JSON.stringify(out))
	f.close()
	DirAccess.rename_absolute(dir.path_join("gout%s.tmp" % slot), dir.path_join("gout%s.json" % slot))
	if cmd.cmd == "break":
		breakpoint
