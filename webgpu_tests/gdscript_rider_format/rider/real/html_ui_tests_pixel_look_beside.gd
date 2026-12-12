# Look hand-off still: a Label next to an HtmlView drawing the same text (look/emoji_beside.html) in one real window (Vulkan, Xvfb).
# The Label keeps Godot's size for a colour bitmap emoji (1 em wide); the HtmlView draws it at Chrome's. Result:
# results/look/emoji_beside_ours.png, 800x330: the Labels on the left, the HtmlView on the right. Chrome's half is
# `node look_chrome.mjs emoji_beside`.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x330 -s res://look_beside.gd
extends SceneTree

const SIZE := Vector2i(800, 330)

func _initialize() -> void:
	_run()

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var back := ColorRect.new()
	back.color = Color("141a2b")
	back.size = Vector2(SIZE)
	root.add_child(back)
	var inter := FontFile.new()
	inter.load_dynamic_font("res://fonts/Inter_Regular.woff2")
	var texts := {16: "Ax\U01F600B \U01F680 \U01F6E1️ \U01F3F9 y", 24: "Ax\U01F600B \U01F680 \U01F6E1️ y",
		32: "Ax\U01F600B \U01F680 y", 48: "Ax\U01F600B y"}
	var y := 0.0
	for size in texts:
		var label := Label.new()
		label.text = texts[size]
		label.add_theme_font_override("font", inter)
		label.add_theme_font_size_override("font_size", size)
		label.add_theme_color_override("font_color", Color("e8e4d8"))
		label.position = Vector2(8, y)
		root.add_child(label)
		y += label.get_minimum_size().y
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2(400, 0)
	view.size = Vector2(400, 330)
	var path := "res://look/emoji_beside.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	img.save_png("res://results/look/emoji_beside_ours.png")
	print("  emoji_beside_ours: %dx%d" % [img.get_width(), img.get_height()])
	quit()
