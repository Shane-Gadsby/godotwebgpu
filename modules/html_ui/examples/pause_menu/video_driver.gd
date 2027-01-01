extends Node
## Plays a scripted session into the pause menu with synthetic input events (the same events a keyboard and a gamepad make),
## so the prompts can be seen switching between the keyboard and gamepad glyphs and a hold-to-confirm filling up. Added by
## main.gd when the game is started with `-- --drive`. There is no gamepad connected, so the gamepad's family is set by hand
## to show the glyph sets (a real pad is told apart by its name and GUID).

var _time := 0.0
var _next := 0

# [seconds, method, argument...]
var _script := [
	[0.8, "key_tap", KEY_DOWN],
	[1.6, "key_tap", KEY_UP],
	[2.4, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[3.7, "family", "playstation"],
	[4.9, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[5.5, "pad", JOY_BUTTON_A, true],
	[6.4, "pad", JOY_BUTTON_A, false],
	[7.0, "pad", JOY_BUTTON_A, true],
	[8.9, "pad", JOY_BUTTON_A, false],
	[9.6, "pad_tap", JOY_BUTTON_DPAD_UP],
	[10.2, "pad_tap", JOY_BUTTON_A],
	[11.3, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[11.8, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[12.3, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[12.8, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[13.3, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[13.8, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[14.3, "pad_tap", JOY_BUTTON_B],
	[15.4, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[15.9, "pad_tap", JOY_BUTTON_DPAD_DOWN],
	[16.6, "pad_tap", JOY_BUTTON_A],
	[17.7, "pad_tap", JOY_BUTTON_DPAD_RIGHT],
	[18.4, "pad_tap", JOY_BUTTON_DPAD_LEFT],
	[19.1, "pad_tap", JOY_BUTTON_B],
	[20.0, "key_tap", KEY_DOWN],
]


func _process(delta: float) -> void:
	_time += delta
	while _next < _script.size() and _time >= _script[_next][0]:
		var step: Array = _script[_next]
		_next += 1
		callv(step[1], step.slice(2))
	if _next >= _script.size() and _time > 21.5:
		get_tree().quit()


func key_tap(keycode: Key) -> void:
	for pressed in [true, false]:
		var e := InputEventKey.new()
		e.keycode = keycode
		e.physical_keycode = keycode
		e.pressed = pressed
		Input.parse_input_event(e)


func pad(button: JoyButton, pressed: bool) -> void:
	var e := InputEventJoypadButton.new()
	e.button_index = button
	e.pressed = pressed
	Input.parse_input_event(e)


func pad_tap(button: JoyButton) -> void:
	pad(button, true)
	await get_tree().create_timer(0.08).timeout
	pad(button, false)


func family(name: String) -> void:
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_GAMEPAD, {"xbox": HtmlUI.GAMEPAD_FAMILY_XBOX, "playstation": HtmlUI.GAMEPAD_FAMILY_PLAYSTATION, "switch": HtmlUI.GAMEPAD_FAMILY_SWITCH}.get(name, HtmlUI.GAMEPAD_FAMILY_GENERIC))
