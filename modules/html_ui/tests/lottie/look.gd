# Look hand-off for the Lottie element: the page of look.html in a real window (Vulkan, Xvfb), as a clip or stills.
#
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan --fixed-fps 30 --write-movie out.avi --quit-after 150 -s res://look.gd
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan -s res://look.gd -- --still out.png
#
# With --write-movie the clip is the page playing (the engine's own clock, 30 frames a second); --still waits two seconds and saves
# the window's picture. See README.md and `pb proc godot-native-window`.
extends SceneTree

func _initialize() -> void:
	root.size = Vector2i(960, 540)
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(960, 540)
	view.call("load_html_string", FileAccess.get_file_as_string("res://look.html"), "res://look.html")
	var args := OS.get_cmdline_user_args()
	var i := args.find("--still")
	if i >= 0 and i + 1 < args.size():
		var out := args[i + 1]
		await create_timer(2.0).timeout
		await RenderingServer.frame_post_draw
		var img := root.get_texture().get_image()
		img.save_png(out)
		print("look: saved ", out)
		quit()
