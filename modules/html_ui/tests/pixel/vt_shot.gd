# View transition frames, Godot half: the same page and the same change as vt_chrome.mjs, with the view's clock driven by hand, a picture of
# the window at each time (results/godot/<page>_t<ms>.png). A real window on Xvfb, Vulkan Forward+.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x300 -s res://vt_shot.gd -- <page> [--out dir]
extends SceneTree

var SIZE := Vector2i(400, 300)
var fps := 0 # > 0: every frame of the transition at this rate (<page>_f<number>.png), not the page's own times

var view: Control
var changes: Array = []

func _initialize() -> void:
	_run()

func _meta(html: String, name: String) -> Array:
	var out := []
	var rx := RegEx.create_from_string("<meta\\s+name=\"%s\"\\s+content=\"([^\"]*)\"" % name)
	for m in rx.search_all(html):
		out.append(m.get_string(1))
	return out

func _apply() -> void:
	for c in changes:
		var parts: PackedStringArray = c.split("|")
		view.call("query_selector", parts[0]).call("set_attribute", parts[1], parts[2])

func _run() -> void:
	var out_dir := ProjectSettings.globalize_path("res://results/godot")
	var args := OS.get_cmdline_user_args()
	var pages: PackedStringArray = []
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			i += 1
			out_dir = args[i]
		elif args[i] == "--size" and i + 1 < args.size():
			i += 1
			SIZE = Vector2i(int(args[i].split("x")[0]), int(args[i].split("x")[1]))
		elif args[i] == "--fps" and i + 1 < args.size():
			i += 1
			fps = int(args[i])
		else:
			pages.append(args[i].trim_suffix(".html"))
		i += 1
	DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	root.size = SIZE
	for page in pages:
		for k in 8:
			await process_frame
		var path := "res://vt/%s.html" % page
		var html := FileAccess.get_file_as_string(path)
		changes = _meta(html, "vt-change")
		var times: Array = []
		var t_meta := _meta(html, "vt-times")
		for t in (t_meta[0] if t_meta.size() > 0 else "0,150,300").split(","):
			times.append(int(t))
		if fps > 0:
			var duration := int(_meta(html, "vt-duration")[0]) if _meta(html, "vt-duration").size() > 0 else 1000
			times = []
			var n := 0
			while n * 1000.0 / fps <= duration:
				times.append(n * 1000.0 / fps)
				n += 1
		view = ClassDB.instantiate("HtmlView")
		view.set("fit_content", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		view.call("load_html_string", html, path)
		view.call("update_now")
		view.call("_set_manual_clock", true)
		for k in 6:
			await process_frame
		var transition: Object
		var navigate := _meta(html, "vt-navigate")
		if navigate.size() > 0:
			# A navigation: the view loads the other page, and both pages opt in with @view-transition.
			var other := "res://vt/%s.html" % navigate[0]
			view.call("load_html_string", FileAccess.get_file_as_string(other), other)
			view.call("update_now")
		else:
			transition = view.call("start_view_transition", Callable(self, "_apply"))
		view.call("_process_frame_for_test", 0.0)
		var now := 0.0
		var frame_number := -1
		for t in times:
			if t > now:
				var step := float(t - now) / 1000.0
				view.call("_process_frame_for_test", step * 1000.0)
				now = t
			frame_number += 1
			for k in 3:
				await process_frame
			await RenderingServer.frame_post_draw
			var img := root.get_texture().get_image()
			img.convert(Image.FORMAT_RGBA8)
			if fps > 0:
				img.save_png("%s/%s_f%04d.png" % [out_dir, page, frame_number])
			else:
				img.save_png("%s/%s_t%d.png" % [out_dir, page, int(t)])
				print("  %s_t%d" % [page, int(t)])
		root.remove_child(view)
		view.free()
		transition = null
	quit()
