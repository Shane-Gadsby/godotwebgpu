extends Node3D

# A fixed scene: one directional and two omni shadow casters over a grid of boxes. "?anim" in the page's address keeps
# one box turning, so the omni shadows are drawn every frame too.
var spinner: MeshInstance3D
var animate := false
var frames := 0

func _ready() -> void:
	animate = OS.has_feature("web") and JavaScriptBridge.eval("location.search.indexOf('anim') >= 0")
	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 9, 14), Vector3.ZERO)

	var floor_inst := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	floor_inst.mesh = plane
	add_child(floor_inst)

	var box := BoxMesh.new()
	box.size = Vector3(0.8, 2.0, 0.8)
	for x in range(-3, 4):
		for z in range(-3, 4):
			var m := MeshInstance3D.new()
			m.mesh = box
			m.position = Vector3(x * 2.5, 1.0, z * 2.5)
			m.rotation.y = 0.3 * (x + z)
			add_child(m)
			if x == 0 and z == 0:
				spinner = m

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 35, 0)
	sun.shadow_enabled = true
	add_child(sun)

	for side in [-1, 1]:
		var omni := OmniLight3D.new()
		omni.position = Vector3(side * 4.0, 4.0, 3.0)
		omni.omni_range = 14.0
		omni.light_color = Color(1.0, 0.7, 0.4) if side < 0 else Color(0.4, 0.6, 1.0)
		omni.shadow_enabled = true
		add_child(omni)

func _process(delta: float) -> void:
	if animate:
		spinner.rotate_y(delta)
	frames += 1
	if frames == 30:
		print("SHADOWS renderer=%s positional_atlas=%d mobile=%s" % [RenderingServer.get_current_rendering_method(),
				get_viewport().positional_shadow_atlas_size, OS.has_feature("mobile")])
