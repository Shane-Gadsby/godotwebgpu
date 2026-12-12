# Shaders in CSS, over time: a movie of the page in video/page.html while a script plays the pointer and the scroll bar.
#
#   xvfb-run -a godot --path modules/html_ui/tests/shader_css --rendering-driver vulkan --fixed-fps 30 --write-movie clip.avi --quit-after 300 \
#       -s res://video/video.gd
#
# 10 seconds at 30 fps: the pointer enters the dissolve card (1 s) and leaves (3.5 s); the pane scrolls to the end and back (4 to 8.5 s);
# the pointer sweeps the spotlight card (6 to 9.5 s). The plasma runs on TIME the whole time.
extends SceneTree

var view: Control
var frame := 0

func _initialize() -> void:
	root.size = Vector2i(800, 450)
	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(800, 450)
	var path := "res://video/page.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")

func _move(p: Vector2) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = p
	ev.global_position = p
	Input.parse_input_event(ev)

func _process(_delta: float) -> bool:
	var t := frame / 30.0
	frame += 1
	if t >= 1.0 and t < 3.5:
		_move(Vector2(130, 115)) # on the dissolve card
	elif t >= 3.5 and t < 6.0:
		_move(Vector2(700, 440)) # nowhere
	var pane = view.call("get_element_by_id", "pane")
	if t >= 4.0 and t < 6.25:
		pane.call("scroll_to", Vector2(0, clampf((t - 4.0) / 2.25, 0.0, 1.0) * 400.0), 1)
	elif t >= 6.25 and t < 8.5:
		pane.call("scroll_to", Vector2(0, clampf(1.0 - (t - 6.25) / 2.25, 0.0, 1.0) * 400.0), 1)
	if t >= 6.0 and t < 9.5:
		var k := (t - 6.0) / 3.5
		_move(Vector2(430 + 330 * k, 335 + sin(k * 9.0) * 60.0))
	elif t >= 9.5:
		_move(Vector2(790, 445))
	return false
