extends Node
# Logs every touch, drag and mouse event the page delivers (with the device of a mouse event) for run.mjs, and lets the page
# switch Input.emulate_mouse_from_touch on and off. DEVICE_ID_EMULATION is -1: it marks the engine's own mouse events.

var _set_emulation: JavaScriptObject


func _ready() -> void:
	_set_emulation = JavaScriptBridge.create_callback(func(args: Array) -> void: Input.emulate_mouse_from_touch = args[0])
	JavaScriptBridge.get_interface("window").setEmulation = _set_emulation
	print("TOUCH ready")


func _input(event: InputEvent) -> void:
	if event is InputEventScreenTouch:
		print("TOUCH touch_%s %d" % ["down" if event.pressed else "up", event.index])
	elif event is InputEventScreenDrag:
		print("TOUCH drag %d" % event.index)
	elif event is InputEventMouseMotion:
		print("TOUCH mouse_motion dev=%d" % event.device)
	elif event is InputEventMouseButton:
		print("TOUCH mouse_%s dev=%d" % ["down" if event.pressed else "up", event.device])
