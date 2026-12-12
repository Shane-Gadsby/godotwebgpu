# Look hand-off shots of the filter pages: renders each look/<page>.html at 800x600 in a real window (Vulkan Forward+, Xvfb) and saves
# results/look/<page>_ours.png (the Chrome half is look_chrome.mjs <page>).
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_fx.gd -- fx_frosted_hud fx_dropshadow_icons fx_blend_sampler
#
# With --video <page> --toggle <comma separated ids> [--period <s>] [--seconds <s>] the page plays instead: every period the class `on` is
# toggled on the ids, for a movie written by the engine (add --write-movie out.avi --fixed-fps 30).
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var pages: PackedStringArray = []
	var video := ""
	var toggle: PackedStringArray = []
	var period := 1.4
	var seconds := 6.0
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		match args[i]:
			"--video":
				i += 1
				video = args[i]
			"--toggle":
				i += 1
				toggle = args[i].split(",")
			"--period":
				i += 1
				period = float(args[i])
			"--seconds":
				i += 1
				seconds = float(args[i])
			_:
				pages.append(args[i])
		i += 1
	if not ClassDB.class_exists("HtmlView"):
		printerr("look_fx: this build has no HtmlView class")
		quit(2)
		return
	if video != "":
		pages = [video]
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	for page in pages:
		var path := "res://look/%s.html" % page
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		view.call("load_html_string", FileAccess.get_file_as_string(path), path)
		view.call("update_now")
		for k in 8:
			await process_frame
		if video == "":
			await RenderingServer.frame_post_draw
			var img := root.get_texture().get_image()
			img.convert(Image.FORMAT_RGBA8)
			img.save_png("res://results/look/%s_ours.png" % page)
			print("  %s_ours: %dx%d" % [page, img.get_width(), img.get_height()])
		else:
			# The movie writer runs at a fixed frame rate (--fixed-fps 30), so time is counted in frames.
			var frames := 0
			var elapsed := 0.0
			var next := 0.5
			var on := false
			while elapsed < seconds:
				await process_frame
				frames += 1
				elapsed = frames / 30.0
				if elapsed >= next:
					on = not on
					for id in toggle:
						var el: RefCounted = view.call("get_element_by_id", id)
						if el:
							if on:
								el.call("add_class", "on")
							else:
								el.call("remove_class", "on")
					next += period
		root.remove_child(view)
		view.free()
	quit(0)
