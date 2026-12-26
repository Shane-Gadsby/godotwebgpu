# Pixel harness, Godot half: renders each fixture in an HtmlView in a real window (Vulkan, Forward+, under Xvfb) and saves the
# window's picture.
#
#   xvfb-run -a godot --path modules/html_ui/tests/pixel -s res://shot.gd -- [fixture ...] [--out <dir>] [--text-rendering auto|bitmap|msdf]
#
# Without fixture names every res://fixtures/*.html is rendered. Results go to <dir> (default <project>/results/godot) as <fixture>.png at
# 400x300, the size the Chrome shots are taken at. Exit code 0 when every fixture was saved.
extends SceneTree

const SIZE := Vector2i(400, 300)
const FIXTURES_DIR := "res://fixtures"

func _initialize() -> void:
	_run()

# <meta name="pixel-actions" content="scroll #a 0 50; move 10 20; down; wait 200">: what to do to the page before its picture (the Chrome half,
# chrome_shot.mjs, reads the same steps; make_scrollbar_fixtures.py describes them). `tick <ms>` is a `wait` on the animation clock: the
# page's animations are held at exactly <ms> after they started (Godot steps the view's own clock, Chrome pauses its animations and seeks them),
# so a shot in the middle of an animation does not depend on how busy the machine is.
func _run_actions(view: Control, source: String) -> void:
	var re := RegEx.create_from_string("name=\"pixel-actions\" content=\"([^\"]*)\"")
	var m := re.search(source)
	if m == null:
		return
	var pos := Vector2(-1, -1)
	var down := false
	# A page with a `tick` step is shot at a pinned point of its animations (task 344): from here on the view's clock is ours, so a `wait` or a
	# `tick` advances it by exactly that many milliseconds in 60 Hz steps, however long the machine takes over each frame.
	var manual: bool = m.get_string(1).contains("tick ")
	if manual:
		view.call("update_now")
		view.call("_set_manual_clock", true)
	for step in m.get_string(1).split(";"):
		var a := step.strip_edges().split(" ", false)
		if a.is_empty():
			continue
		match a[0]:
			"scroll":
				view.call("update_now")
				var el: Object = view.call("query_selector", a[1])
				el.call("scroll_to", Vector2(float(a[2]), float(a[3])), 1)
			"move":
				pos = Vector2(float(a[1]), float(a[2]))
				var ev := InputEventMouseMotion.new()
				ev.position = pos
				ev.global_position = pos
				ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
				root.push_input(ev)
			"down", "up":
				down = a[0] == "down"
				var ev := InputEventMouseButton.new()
				ev.position = pos
				ev.global_position = pos
				ev.button_index = MOUSE_BUTTON_LEFT
				ev.pressed = down
				ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
				root.push_input(ev)
			"wait", "tick":
				if manual:
					var left := float(a[1]) / 1000.0
					while left > 0.0001:
						var dt := minf(left, 1.0 / 60.0)
						view.call("_process_frame_for_test", dt * 1000.0)
						left -= dt
					view.call("update_now")
				else:
					await create_timer(float(a[1]) / 1000.0).timeout
			_:
				printerr("shot: unknown pixel action: ", step)
		await process_frame
	for k in 6:
		await process_frame

func _run() -> void:
	var names: PackedStringArray = []
	var out_dir := ProjectSettings.globalize_path("res://results/godot")
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			i += 1
			out_dir = args[i]
		else:
			names.append(args[i].trim_suffix(".html"))
		i += 1
	if not ClassDB.class_exists("HtmlView"):
		printerr("shot: this build has no HtmlView class")
		quit(2)
		return
	if names.is_empty():
		for f in DirAccess.get_files_at(FIXTURES_DIR):
			if f.ends_with(".html"):
				names.append(f.get_basename())
		names.sort()
	DirAccess.make_dir_recursive_absolute(out_dir)
	var failed := 0
	for n in names:
		# A fixture named *_2x is the same page at twice the density: an 800x600 window whose canvas is scaled 2x, as Chrome's
		# deviceScaleFactor 2 shot is (the view still lays out in 400x300 CSS px, and SVG is rasterised at 2x).
		if n.ends_with("_2x"):
			root.size = SIZE * 2
			root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
			root.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_KEEP
			root.content_scale_size = SIZE
		else:
			root.size = SIZE
			root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
		for k in 12: # the window takes a few frames to change size
			await process_frame
		var path := "%s/%s.html" % [FIXTURES_DIR, n]
		if not FileAccess.file_exists(path):
			printerr("shot: %s: no such fixture" % n)
			failed += 1
			continue
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("fit_content", false)
		if n.begins_with("sb_"):
			view.set("scrollbar_style", 2) # classic: bars that take room, as Chrome draws them without --hide-scrollbars
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		var source := FileAccess.get_file_as_string(path)
		# <meta name="pixel-view" content="picture_in_picture_enabled=true">: properties of the HtmlView itself (the engine's own, so no Chrome twin sets them).
		var vm := RegEx.create_from_string("name=\"pixel-view\" content=\"([^\"]*)\"").search(source)
		if vm != null:
			for kv in vm.get_string(1).split(";", false):
				var pair := kv.split("=")
				view.set(pair[0].strip_edges(), str_to_var(pair[1].strip_edges()))
		view.call("load_html_string", source, path)
		view.call("update_now")
		await _run_actions(view, source)
		await _apply_states(view)
		# Let the canvas items reach the screen: a few frames, then read the window back.
		for k in 4:
			await process_frame
		await RenderingServer.frame_post_draw
		var img := root.get_texture().get_image()
		if img == null or img.is_empty():
			printerr("shot: %s: no picture" % n)
			failed += 1
		else:
			img.convert(Image.FORMAT_RGBA8)
			img.save_png("%s/%s.png" % [out_dir, n])
			print("  %s: %dx%d draws=%d" % [n, img.get_width(), img.get_height(), int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))])
		root.remove_child(view)
		view.free()
	print("shot: %d fixtures, %d failed -> %s" % [names.size(), failed, out_dir])
	quit(1 if failed else 0)

# A fixture can put a control in a state before the shot: <meta name="godot-state" content="hover:#a"> (hover, active = held down, focus,
# focusvisible = focused after a key press, so a button shows its ring). Several are separated by ";"; one pointer state at a time.
func _apply_states(view: Control) -> void:
	var meta = view.call("query_selector", 'meta[name="godot-state"]')
	if meta == null:
		return
	for item in String(meta.get_attribute("content")).split(";", false):
		var p: PackedStringArray = item.strip_edges().split(":")
		# `#a@dx,dy`: the point dx, dy from the element's centre, else its centre.
		var sel_at: PackedStringArray = p[1].split("@")
		var e = view.call("query_selector", sel_at[0])
		if e == null:
			printerr("shot: godot-state: no element ", sel_at[0])
			continue
		var r: Rect2 = e.get_bounding_rect()
		var c := r.position + r.size / 2.0
		if sel_at.size() > 1:
			var d: PackedStringArray = sel_at[1].split(",")
			c += Vector2(float(d[0]), float(d[1]))
		match p[0]:
			"hover":
				# A part that shows on hover (a spin button) is under the pointer only once the control is restyled: the pointer comes by way of
				# the control, and is hit-tested again afterwards, as a hand and Chrome's fake mouse move do.
				_mouse_move(r.position + r.size / 2.0)
				for k in 3:
					await process_frame
				_mouse_move(c)
			"active":
				_mouse_move(r.position + r.size / 2.0)
				for k in 3:
					await process_frame
				_mouse_move(c)
				await process_frame
				_mouse_button(c, true)
			"click":
				_mouse_move(r.position + r.size / 2.0)
				for k in 3:
					await process_frame
				_mouse_move(c)
				_mouse_button(c, true)
				await process_frame
				_mouse_button(c, false)
				await process_frame
			"modal":
				e.call("show_modal")
			"focus":
				e.focus()
			"selectall":
				# Focus and select the whole value (Chrome: focus, then select()).
				e.focus()
				e.set_selection_range(0, 100000)
			"focusvisible":
				# Focus with the keyboard in use: Shift on the focused element, which shows its ring (chrome_shot.mjs presses Shift, then focuses;
				# here the view hears keys only once focus() has given it Godot's focus). A step of Tab has nowhere to go on a page of one element.
				e.focus()
				for pressed in [true, false]:
					var shift := InputEventKey.new()
					shift.keycode = KEY_SHIFT
					shift.pressed = pressed
					Input.parse_input_event(shift)
	# Transitions the state starts (a switch's thumb slides in 150 ms) are over before the shot: the Chrome shot is of the settled page.
	await create_timer(0.4).timeout
	for k in 4:
		await process_frame

func _mouse_move(p: Vector2) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = p
	ev.global_position = p
	Input.parse_input_event(ev)

func _mouse_button(p: Vector2, down: bool) -> void:
	var ev := InputEventMouseButton.new()
	ev.position = p
	ev.global_position = p
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.pressed = down
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
	Input.parse_input_event(ev)
