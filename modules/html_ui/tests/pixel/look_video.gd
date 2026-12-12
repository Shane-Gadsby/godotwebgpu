# Look hand-off video of the form parts (task 221): spin buttons, a datalist, resize and the switch, in use. 30 fps with the movie writer:
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 640x520 --fixed-fps 30 --write-movie /tmp/x.avi -s res://look_video.gd
extends SceneTree

const SIZE := Vector2i(640, 520)
var view: Control
var cursor: Control
var pos := Vector2(20, 20)

class Cursor extends Control:
	func _draw() -> void:
		draw_colored_polygon(PackedVector2Array([Vector2(0, 0), Vector2(0, 17), Vector2(5, 13), Vector2(9, 21), Vector2(12, 20), Vector2(8, 12), Vector2(14, 12)]), Color(0.1, 0.1, 0.1))
		draw_polyline(PackedVector2Array([Vector2(0, 0), Vector2(0, 17), Vector2(5, 13), Vector2(9, 21), Vector2(12, 20), Vector2(8, 12), Vector2(14, 12), Vector2(0, 0)]), Color.WHITE, 1.2)

func _initialize() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var path := "res://look/form_parts_video.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	cursor = Cursor.new()
	cursor.mouse_filter = Control.MOUSE_FILTER_IGNORE
	cursor.size = Vector2(16, 24)
	root.add_child(cursor)
	_run()

func _center(sel: String, dx := 0.0, dy := 0.0) -> Vector2:
	var e = view.call("query_selector", sel)
	var r: Rect2 = e.get_bounding_rect()
	return r.position + r.size / 2.0 + Vector2(dx, dy)

func _ev_motion(p: Vector2, held := false) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = p
	ev.global_position = p
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if held else 0
	Input.parse_input_event(ev)

func _ev_button(p: Vector2, down: bool) -> void:
	var ev := InputEventMouseButton.new()
	ev.position = p
	ev.global_position = p
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.pressed = down
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
	Input.parse_input_event(ev)

func _wait(frames: int) -> void:
	for i in frames:
		await process_frame

# Moves the pointer in a smooth line over `frames` frames.
func _move(to: Vector2, frames := 18, held := false) -> void:
	var from := pos
	for i in range(1, frames + 1):
		var t := float(i) / frames
		t = t * t * (3.0 - 2.0 * t)
		pos = from.lerp(to, t)
		cursor.position = pos
		_ev_motion(pos, held)
		await process_frame

func _click(p: Vector2) -> void:
	_ev_button(p, true)
	await _wait(4)
	_ev_button(p, false)
	await _wait(6)

func _key(k: Key, unicode := 0) -> void:
	for down in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = k
		ev.physical_keycode = k
		ev.unicode = unicode if down else 0
		ev.pressed = down
		Input.parse_input_event(ev)
	await _wait(8)

func _type(text: String) -> void:
	for c in text:
		await _key(OS.find_keycode_from_string(c.to_upper()) as Key, c.unicode_at(0))

func _run() -> void:
	await _wait(30)
	# -- spin buttons: hover, click up three times, hold the lower half.
	await _move(_center("#num", 20, 0))
	await _wait(20)
	var up := _center("#num", 50, 0)
	var spin_up := Vector2(_center("#num").x + 55.0 - 6.0, _center("#num").y - 5.0)
	var spin_dn := Vector2(spin_up.x, spin_up.y + 11.0)
	await _move(spin_up, 20)
	await _wait(10)
	for i in 3:
		await _click(spin_up)
		await _wait(8)
	await _move(spin_dn, 10)
	_ev_button(spin_dn, true)
	await _wait(55)
	_ev_button(spin_dn, false)
	await _wait(25)
	# -- datalist: type, arrows, Enter.
	var field := _center("#dl")
	await _move(field, 22)
	await _click(field)
	await _wait(10)
	await _type("ap")
	await _wait(25)
	await _key(KEY_DOWN)
	await _wait(10)
	await _key(KEY_DOWN)
	await _wait(14)
	await _key(KEY_ENTER)
	await _wait(25)
	# -- the arrow: all of the list; a click on a row.
	var field_r: Rect2 = view.call("query_selector", "#dl").get_bounding_rect()
	var arrow := Vector2(field_r.end.x - 12.0, field_r.get_center().y)
	view.call("query_selector", "#dl").set_value("")
	await _wait(6)
	await _move(arrow, 16)
	await _wait(8)
	await _click(arrow)
	await _wait(22)
	await _move(arrow + Vector2(-60, 62), 22)
	await _wait(14)
	await _click(arrow + Vector2(-60, 62))
	await _wait(25)
	# -- resize.
	var box: Rect2 = view.call("query_selector", "#box").get_bounding_rect()
	var corner := box.end - Vector2(8, 8)
	await _move(corner, 22)
	await _wait(8)
	_ev_button(corner, true)
	await _wait(4)
	await _move(corner + Vector2(110, 40), 30, true)
	await _wait(6)
	_ev_button(corner + Vector2(110, 40), false)
	await _wait(20)
	await _move(corner + Vector2(110, 40) + Vector2(-70, -10), 18)
	await _wait(6)
	# -- the switch: click on, click off, restyle, drag.
	var sw := _center("#sw")
	await _move(sw, 24)
	await _wait(8)
	await _click(sw)
	await _wait(20)
	await _click(sw)
	await _wait(20)
	view.call("query_selector", "#sw").set_style("accent-color", "#e91e63")
	view.call("query_selector", "#sw").set_style("font-size", "22px")
	await _wait(10)
	await _click(sw)
	await _wait(25)
	var sw2 := _center("#sw2")
	await _move(sw2, 20)
	await _wait(8)
	_ev_button(sw2, true)
	await _wait(3)
	await _move(sw2 + Vector2(-18, 0), 18, true)
	await _wait(8)
	_ev_button(sw2 + Vector2(-18, 0), false)
	await _wait(40)
	quit()
