# Look hand-off video of Chrome's scrollbar: plays look/sb_buttons.timeline.json (pointer moves, presses, holds) over look/sb_buttons.html in a
# 400x300 window, for a movie written by the engine (the Chrome half, look_scrollbar_chrome.mjs, plays the same timeline).
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x300 --fixed-fps 30 --write-movie out.avi -s res://look_scrollbar.gd
extends SceneTree

const SIZE := Vector2i(400, 300)
const FPS := 30.0

# LOOK=<name> plays look/<name>.timeline.json over look/<name>.html (default sb_buttons).
func _look() -> String:
	var l := OS.get_environment("LOOK")
	return l if l != "" else "sb_buttons"

func _initialize() -> void:
	_run()

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var timeline: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://look/%s.timeline.json" % _look()))
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	view.set("scrollbar_style", 2)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var path := "res://look/%s.html" % _look()
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	var steps: Array = timeline["steps"]
	var pos := Vector2(380, 280)
	var down := false
	var move_from := pos
	var move_to := pos
	var move_start := 0.0
	var move_dur := 0.0
	var next := 0
	var frame := 0
	var total := int(float(timeline["seconds"]) * FPS)
	await process_frame
	while frame < total:
		var t := frame / FPS
		while next < steps.size() and float(steps[next][0]) <= t:
			var s: Array = steps[next]
			match s[1]:
				"moveto":
					move_from = pos
					move_to = Vector2(float(s[2]), float(s[3]))
					move_start = float(s[0])
					move_dur = float(s[4])
				"down", "up":
					down = s[1] == "down"
					var ev := InputEventMouseButton.new()
					ev.position = pos
					ev.global_position = pos
					ev.button_index = MOUSE_BUTTON_LEFT
					ev.pressed = down
					ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
					root.push_input(ev)
			next += 1
		if move_dur > 0.0:
			var k := clampf((t - move_start) / move_dur, 0.0, 1.0)
			var np := move_from.lerp(move_to, k)
			if np != pos:
				pos = np
				var mv := InputEventMouseMotion.new()
				mv.position = pos
				mv.global_position = pos
				mv.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
				root.push_input(mv)
			if k >= 1.0:
				move_dur = 0.0
		frame += 1
		await process_frame
	quit()
