extends Node3D

# Driven by run.sh: draws a box with each render mode in RENDER_MODES in turn, with a shadowed sun and an omni light so
# the light paths are compiled too, and prints "[MODES] mode <name>" before each, so run.sh can name the mode an error
# belongs to.

func _ready() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1, 3)
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	var omni := OmniLight3D.new()
	omni.position = Vector3(0, 1.5, 1)
	add_child(omni)
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	add_child(box)
	for mode in OS.get_environment("RENDER_MODES").split(" ", false):
		print("[MODES] mode ", mode)
		var shader := Shader.new()
		shader.code = "shader_type spatial;\nrender_mode %s;\nvoid fragment() {\n\tALBEDO = vec3(0.8, 0.5, 0.2);\n}\n" % mode
		var m := ShaderMaterial.new()
		m.shader = shader
		box.material_override = m
		for i in 3:
			await RenderingServer.frame_post_draw
	print("[MODES] done")
	get_tree().quit()
