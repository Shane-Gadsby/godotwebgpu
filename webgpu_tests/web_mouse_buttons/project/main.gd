extends Node
# Logs every mouse button event with the mask after it, and the clicks a Control gets. run.mjs reads the lines.


func _ready() -> void:
	var button := Button.new()
	button.position = Vector2(300, 300)
	button.size = Vector2(200, 100)
	button.pressed.connect(func() -> void: print("MOUSE clicked"))
	add_child(button)
	print("MOUSE ready")


func _input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		print("MOUSE %s%d mask=%d" % ["+" if event.pressed else "-", event.button_index, Input.get_mouse_button_mask()])
