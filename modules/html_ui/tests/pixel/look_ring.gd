# Focus ring in forced colours, our half: look/forced_ring.html at 400x200 with forced colours on, once with nothing focused and then
# with each focusable in tab order focused (a keyboard focus, so :focus-visible matches). Pictures: <out>/ours_<scheme>_<n>.png, n = 0
# for the page without focus. look_ring_chrome.mjs does the same in Chrome and look_ring_compare.py compares the rings.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x200 -s res://look_ring.gd -- <out dir> [light|dark]
extends SceneTree

const SIZE := Vector2i(400, 200)
const COUNT := 8 # focusables in the page

func _initialize() -> void:
	_run()

func _shot(path: String) -> void:
	for k in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	img.save_png(path)

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	var out := args[0] if args.size() > 0 else "/tmp"
	var scheme := args[1] if args.size() > 1 else "light"
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	view.set("forced_colors", 1 if scheme.begins_with("plain") else 2) # HtmlView.FORCED_COLORS_NONE / _ACTIVE
	view.set("color_scheme", 2 if scheme.ends_with("dark") else 1) # COLOR_SCHEME_DARK / COLOR_SCHEME_LIGHT
	var path := "res://look/forced_ring.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	DirAccess.make_dir_recursive_absolute(out)
	await _shot("%s/ours_%s_0.png" % [out, scheme])
	for n in range(1, COUNT + 1):
		view.call("focus_next_element")
		view.call("update_now")
		await _shot("%s/ours_%s_%d.png" % [out, scheme, n])
	print("  ours: %d shots in %s" % [COUNT + 1, out])
	quit()
