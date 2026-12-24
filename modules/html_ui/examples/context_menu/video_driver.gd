extends Node
## Plays a scripted session into the backpack with synthetic input events, for the video of this example: a right click, the menu
## driven by the D-pad, the submenu, a choice, then the same menu from the gamepad's Y button and a right click near the corner,
## where the menu flips. Added by main.gd when the game is started with `-- --drive`. A red dot shows where the "mouse" is.

var _time := 0.0
var _next := 0
var _dot: ColorRect

# [seconds, method, argument...]
var _script := [
	[1.0, "mouse", Vector2(380, 250)],
	[1.5, "right_click", Vector2(380, 250)],
	[2.6, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[3.2, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[3.8, "pad_tap", JOY_BUTTON_DPAD_RIGHT],
	[4.8, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[5.4, "pad_tap", JOY_BUTTON_DPAD_LEFT],
	[6.2, "pad_tap", JOY_BUTTON_DPAD_RIGHT],
	[7.0, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[7.6, "pad_tap", JOY_BUTTON_A],
	[9.0, "pad_tap", JOY_BUTTON_DPAD_RIGHT],
	[9.6, "pad_tap", JOY_BUTTON_Y],
	[10.8, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[11.4, "pad_tap", JOY_BUTTON_B],
	[12.4, "mouse", Vector2(1180, 640)],
	[12.8, "right_click", Vector2(1180, 640)],
	[13.8, "pad_tap", JOY_BUTTON_DPAD_UP],
	[14.3, "pad_tap", JOY_BUTTON_DPAD_UP],
	[14.8, "pad_tap", JOY_BUTTON_DPAD_UP],
	[15.5, "pad_tap", JOY_BUTTON_DPAD_RIGHT],
	[16.9, "pad_tap", JOY_BUTTON_B],
	[17.7, "pad_tap", JOY_BUTTON_B],
]


func _ready() -> void:
	_dot = ColorRect.new()
	_dot.color = Color(1, 0.2, 0.2, 0.9)
	_dot.size = Vector2(14, 14)
	_dot.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_dot.position = Vector2(-50, -50)
	var layer := CanvasLayer.new()
	layer.layer = 100
	layer.add_child(_dot)
	add_child(layer)
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_GAMEPAD, HtmlUI.GAMEPAD_FAMILY_XBOX)


func _process(delta: float) -> void:
	_time += delta
	while _next < _script.size() and _time >= _script[_next][0]:
		var step: Array = _script[_next]
		_next += 1
		callv(step[1], step.slice(2))
	if _next >= _script.size() and _time > 19.0:
		get_tree().quit()


func mouse(pos: Vector2) -> void:
	_dot.position = pos - Vector2(7, 7)
	var e := InputEventMouseMotion.new()
	e.position = pos
	e.global_position = pos
	Input.parse_input_event(e)


func right_click(pos: Vector2) -> void:
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_KEYBOARD)
	for pressed in [true, false]:
		var e := InputEventMouseButton.new()
		e.position = pos
		e.global_position = pos
		e.button_index = MOUSE_BUTTON_RIGHT
		e.pressed = pressed
		Input.parse_input_event(e)
	await get_tree().create_timer(0.3).timeout
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_GAMEPAD, HtmlUI.GAMEPAD_FAMILY_XBOX)


func pad(button: JoyButton, pressed: bool) -> void:
	var e := InputEventJoypadButton.new()
	e.button_index = button
	e.pressed = pressed
	Input.parse_input_event(e)


func pad_tap(button: JoyButton) -> void:
	pad(button, true)
	await get_tree().create_timer(0.08).timeout
	pad(button, false)
