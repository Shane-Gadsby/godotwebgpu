extends Node3D
# Prints what the page runs on, then keeps rendering so the test can look at frames.

var frames := 0

func _ready() -> void:
	print("RENDERER-REPORT driver=%s method=%s" % [RenderingServer.get_current_rendering_driver_name(), RenderingServer.get_current_rendering_method()])
	var texture: Texture2D = load("res://tex.png")
	print("TEXTURE-REPORT size=%s" % texture.get_size())

func _process(delta: float) -> void:
	frames += 1
	$Sphere.rotate_y(delta)
	if frames == 90:
		print("FRAMES-REPORT 90")
