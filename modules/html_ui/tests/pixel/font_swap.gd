# @font-face and font-display over time (task 298): three lines in the same font, each with its own font-display, while the font takes
# 1.2 s to arrive (the debug delay: a font off a local disk comes in a frame or two, which shows nothing). Block hides the line until
# the font is there, swap shows the fallback and swaps, optional keeps the fallback for good. The line below them is set in the font
# of another family that arrives at once, and does not move.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x300 --write-movie out.avi --fixed-fps 30 -s res://font_swap.gd
extends SceneTree

func _initialize() -> void:
	_run()

func _run() -> void:
	root.size = Vector2i(400, 300)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	view.set("font_load_delay", 1.2)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(400, 300)
	var path := "res://fixtures/font_swap_video.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for i in 120:
		await process_frame
	quit()
