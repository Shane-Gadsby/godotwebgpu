extends Node3D
# Draws a lit, shadowed box with glow and a label for a while, then says it is done, with the renderer it ran on.
var frames := 0

func _process(_delta: float) -> void:
	frames += 1
	if frames == 60:
		print("MAIN done %s %s" % [RenderingServer.get_current_rendering_driver_name(), RenderingServer.get_current_rendering_method()])
