# Look hand-off video of the 3D leftovers (task 236): crossing planes that spin, text on a card that turns, a blended plane. 30 fps with the movie writer:
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 640x360 --fixed-fps 30 --write-movie /tmp/x.avi --quit-after 180 -s res://look_t3d_video.gd
extends SceneTree

func _initialize() -> void:
	root.size = Vector2i(640, 360)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(640, 360)
	var path := "res://look/t3d_motion.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
