extends SceneTree
# godot --headless --path . -s gen.gd -- sections=6 size=512 dir=sections noshadow   (once; it loads res://sections)
# godot --headless --path . -s test_streamer.gd
var streamer: SectionStreamer
var host: Node3D
var ready_ids: Array = []
var unloaded_ids: Array = []
var failed: Array = []
var fails := 0

func check(cond: bool, msg: String) -> void:
	if not cond:
		fails += 1
		print("FAIL: ", msg)
	else:
		print("ok:   ", msg)

func _initialize() -> void:
	host = Node3D.new()
	root.add_child(host)
	streamer = SectionStreamer.new()
	streamer.attach_budget_ms = 0.2
	root.add_child(streamer)
	streamer.section_ready.connect(func(id, n): ready_ids.append(id))
	streamer.section_unloaded.connect(func(id): unloaded_ids.append(id))
	streamer.section_failed.connect(func(id, p): failed.append(id))
	check(SectionStreamer.is_supported(), "is_supported")

func _process(_dt: float) -> bool:
	frame += 1
	var a := 1
	var b := 2
	if frame == 1:
		_start()
	if frame == 400:
		check(ready_ids.has(a) and ready_ids.has(b), "both ready: %s" % [ready_ids])
		check(failed.size() == 1, "bad path reports section_failed")
		var na := streamer.get_section_node(a)
		check(na != null and na.get_parent() == host, "root parented to host")
		# As many children as the generated section has, whatever gen.gd was run with.
		var reference := (load("res://sections/section_1.scn") as PackedScene).instantiate()
		var expected := reference.get_child_count()
		reference.free()
		check(na.get_child_count() == expected, "all %d children attached: %d" % [expected, na.get_child_count()])
		check(na is Node3D and (na as Node3D).position.is_equal_approx(Vector3(5, 6, 7)), "transform applied")
		var first := na.get_child(0)
		check(first.name == "Ground" and first.owner == na, "order and owner kept (%s)" % first.name)
		check(streamer.get_pending_count() == 0, "nothing pending")
		print("nodes in tree: ", host.get_child_count())
		check(streamer.unload_section(a) == OK, "unload ok")
		check(streamer.unload_section(999) != OK, "unknown id errors")
	if frame == 700:
		check(unloaded_ids.has(a), "section_unloaded for a")
		check(host.get_child_count() == 1, "only b left in host: %d" % host.get_child_count())
		check(not streamer.has_section(a), "a forgotten")
		# Unload while loading.
		var c := streamer.load_section("res://sections/section_2.scn", host)
		streamer.unload_section(c)
		var d := streamer.load_section("res://sections/section_3.scn", host)
		streamer.call_deferred("unload_section", d)
		check(true, "queued load+unload")
	if frame == 1200:
		check(host.get_child_count() == 1, "cancelled sections never appeared: %d" % host.get_child_count())
		check(streamer.get_pending_count() == 0, "nothing pending at end")
		print("RESULT fails=", fails)
		quit(fails)
	return false

var frame := 0

func _start() -> void:
	var xf := Transform3D(Basis(), Vector3(5, 6, 7))
	var a := streamer.load_section("res://sections/section_0.scn", host, xf)
	var b := streamer.load_section("res://sections/section_1.scn", host)
	var bad := streamer.load_section("res://sections/nope.scn", host)
	print("ids ", a, " ", b, " ", bad)
	check(a > 0 and b > a, "ids increase")
	check(streamer.get_pending_count() >= 2, "pending after request")
	check(streamer.get_section_state(a) == SectionStreamer.SECTION_STATE_LOADING, "state loading")
