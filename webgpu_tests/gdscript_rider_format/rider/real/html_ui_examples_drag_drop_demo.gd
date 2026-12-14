extends Node

## Plays the example by itself with synthetic input (run with `-- --demo`): a mouse drag between slots, a mouse drag onto the
## Equip Control, then a gamepad pick-up and put-down. The events go through the engine's input pipeline like real ones.

var _page: HtmlView
var _mouse := Vector2.ZERO


func run(page: HtmlView) -> void:
	_page = page
	await get_tree().create_timer(1.0).timeout
	var slots := _page.query_selector_all(".slot")
	# 1. Sword (slot 0) to the empty slot 2: the target lights up while the pointer is over it.
	await _drag(_center(slots[0]), [_center(slots[1]), _center(slots[2])], 0.5)
	await get_tree().create_timer(0.6).timeout
	# 2. Shield (slot 1) out of the page onto the Equip Control, a normal Godot node.
	await _drag(_center(slots[1]), [_center(slots[1]) + Vector2(60, -30), Vector2(900, 200), Vector2(1100, 360)], 0.6)
	await get_tree().create_timer(0.8).timeout
	# 3. Gamepad: focus the Gem's slot, A picks it up, the D-pad moves it (only slots that accept it can be reached), A puts it down.
	_page.grab_focus()
	slots[3].focus()
	await get_tree().create_timer(0.5).timeout
	_button(JOY_BUTTON_A)
	await get_tree().create_timer(0.6).timeout
	_button(JOY_BUTTON_DPAD_DOWN)
	await get_tree().create_timer(0.6).timeout
	_button(JOY_BUTTON_DPAD_LEFT)
	await get_tree().create_timer(0.6).timeout
	_button(JOY_BUTTON_A)
	await get_tree().create_timer(1.0).timeout
	get_tree().quit()


func _center(el: HtmlElement) -> Vector2:
	return el.get_bounding_rect().get_center()


func _drag(from: Vector2, via: Array, hold: float) -> void:
	_move(from, false)
	await get_tree().create_timer(0.3).timeout
	_press(from, true)
	await get_tree().create_timer(0.1).timeout
	var here := from
	for stop: Vector2 in via:
		var steps := 24
		for s in range(1, steps + 1):
			_move(here.lerp(stop, float(s) / steps), true)
			await get_tree().process_frame
		here = stop
		await get_tree().create_timer(hold).timeout
	_press(here, false)


func _move(pos: Vector2, down: bool) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = pos
	ev.global_position = pos
	ev.relative = pos - _mouse
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
	_mouse = pos
	Input.parse_input_event(ev)


func _press(pos: Vector2, down: bool) -> void:
	var ev := InputEventMouseButton.new()
	ev.position = pos
	ev.global_position = pos
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.pressed = down
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if down else 0
	Input.parse_input_event(ev)


func _button(index: JoyButton) -> void:
	var ev := InputEventJoypadButton.new()
	ev.button_index = index
	ev.pressed = true
	Input.parse_input_event(ev)
	ev = InputEventJoypadButton.new()
	ev.button_index = index
	ev.pressed = false
	Input.parse_input_event(ev)
