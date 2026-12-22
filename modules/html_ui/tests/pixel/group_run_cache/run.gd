# The canvas group run cache (task 549): RendererCanvasRenderRD keeps the plan of a run of filter groups and the hoist before it from
# frame to frame while nothing they read has changed. This changes one thing of a page of filtered icons at a time and prints, for the
# frames after each change, what the verbose log says of the plans ("N plans reused, M plans made"), so that run.sh can check that
# every change the plan reads made a new one and a page left alone reused it, and a picture of each step to compare with a run that
# plans every frame (GODOT_NO_CANVAS_GROUP_RUN_CACHE=1).
#
#   godot --path modules/html_ui/tests/pixel --verbose -s res://group_run_cache/run.gd -- --out <dir>
#
# Lines: "STEP|<name>|<expect>" (rebuild: the first frame makes a plan; reuse: it makes none), "FRAME|<k>" after each frame drawn.
extends SceneTree

const SIZE := Vector2i(400, 300)
const FRAMES := 4

var view: Control
var out_dir := ""

func _initialize() -> void:
	_run()

func el(id: String) -> Object:
	return view.call("query_selector", "#" + id)

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	for i in args.size():
		if args[i] == "--out" and i + 1 < args.size():
			out_dir = args[i + 1]
	if out_dir == "" or not ClassDB.class_exists("HtmlView"):
		printerr("group_run_cache: needs --out <dir> and an HtmlView build")
		quit(2)
		return
	DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	for k in 12:
		await process_frame
	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var path := "res://group_run_cache/page.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 8:
		await RenderingServer.frame_post_draw
	# (the icons are decoded on another thread: on a busy machine the page is not a run of groups yet after a few frames)
	await create_timer(4.0).timeout
	for k in 4:
		await RenderingServer.frame_post_draw
	# name, what the log must show for the first frame after it, and what it changes
	var steps := [
		["static", "reuse", func(): pass],
		["recolor a box", "reuse", func(): el("b0").call("set_style", "background", "#a2a")], # commands, not what the plan reads
		["move an icon", "rebuild", func(): el("i1").call("set_style", "left", "45px")],
		["move a box", "rebuild", func(): el("b1").call("set_style", "left", "173px")],
		["resize an icon", "rebuild", func(): el("i3").call("set_style", "width", "27px")],
		["turn an icon", "rebuild", func(): el("i2").call("set_style", "transform", "rotate(90deg)")],
		["take a filter off", "rebuild", func(): el("i4").call("remove_class", "o")],
		["put it back", "rebuild", func(): el("i4").call("add_class", "o")],
		["another filter", "rebuild", func(): el("i5").call("set_style", "filter", "brightness(1.6)")],
		["hide an icon", "rebuild", func(): el("i6").call("set_style", "display", "none")],
		["show it", "rebuild", func(): el("i6").call("set_style", "display", "block")],
		["z of boxes", "rebuild", func(): el("s1").call("set_style", "z-index", "3")], # the boxes have the same rectangle: only the order differs
		["z back", "rebuild", func(): el("s1").call("set_style", "z-index", "0")],
		["swap in the tree", "any", func(): el("s1").get_parent().call("insert_before", el("s2"), el("s1"))],
		["clip off", "any", func(): el("clipbox").call("set_style", "overflow", "visible")],
		["clip on", "any", func(): el("clipbox").call("set_style", "overflow", "hidden")],
		["opacity", "any", func(): el("i11").call("set_style", "opacity", ".5")],
		# Task 559: a plan that changed from one item on is resumed from there, not made again from the first item. "resume": the first frame
		# made a plan that went on from an item past the first (the log says "of them resumed"); the verification run compares it with a new one.
		["move the first icon", "rebuild", func(): el("i0").call("set_style", "left", "11px")],
		["move a middle icon", "resume", func(): el("i9").call("set_style", "left", "86px")],
		["move the last icon", "resume", func(): el("i17").call("set_style", "left", "303px")],
		["resize the last icon", "resume", func(): el("i17").call("set_style", "width", "27px")],
		["move the first one back", "rebuild", func(): el("i0").call("set_style", "left", "8px")],
		["move the middle one back", "resume", func(): el("i9").call("set_style", "left", "83px")],
		["add an icon", "rebuild", _add_icon],
		["remove it", "rebuild", func(): el("added").call("remove")],
		["static again", "reuse", func(): pass],
	]
	for s in steps:
		print("STEP|%s|%s" % [s[0], s[1]])
		s[2].call()
		view.call("update_now")
		for k in FRAMES:
			await RenderingServer.frame_post_draw
			print("FRAME|%d" % (k + 1))
		var img := root.get_texture().get_image()
		img.convert(Image.FORMAT_RGBA8)
		img.save_png("%s/%s.png" % [out_dir, str(s[0]).replace(" ", "_")])
	print("group_run_cache: %d steps" % steps.size())
	quit(0)

func _add_icon() -> void:
	var n: Object = view.call("create_element", "img")
	n.call("set_attribute", "id", "added")
	n.call("set_attribute", "class", "i o")
	n.call("set_attribute", "src", "../art/icon8.png")
	n.call("set_style", "left", "300px")
	n.call("set_style", "top", "200px")
	view.call("get_body").call("append_child", n)
