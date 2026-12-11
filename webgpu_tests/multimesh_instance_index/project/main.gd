extends Node3D
# A fragment-heavy scene for timing the scene shader's instance_index read (upstream godotengine/godot#126326):
# ?mode=multimesh draws COUNT lit spheres through one MultiMesh, ?mode=meshes the same number through MeshInstance3Ds
# (the control: no MultiMesh pipeline, so the PR's draw_call read is dead there), and both light the spheres with a
# shadowed sun and a few omni lights so the fragment stage has real work. The overlap is deliberate: every pixel is
# shaded several times.

const COUNT := 4000


func _ready() -> void:
	var mode := str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('mode')"))
	var sphere := SphereMesh.new()
	sphere.radius = 1.0
	sphere.height = 2.0
	sphere.radial_segments = 48
	sphere.rings = 24
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.8, 0.5, 0.3)
	mat.roughness = 0.4
	mat.metallic = 0.3
	sphere.material = mat
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	if mode == "meshes":
		for i in COUNT:
			var mi := MeshInstance3D.new()
			mi.mesh = sphere
			mi.transform = _place(rng)
			add_child(mi)
	else:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_colors = true
		mm.mesh = sphere
		mm.instance_count = COUNT
		for i in COUNT:
			mm.set_instance_transform(i, _place(rng))
			mm.set_instance_color(i, Color.from_hsv(rng.randf(), 0.4, 1.0))
		var node := MultiMeshInstance3D.new()
		node.multimesh = mm
		add_child(node)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	for i in 6:
		var o := OmniLight3D.new()
		o.omni_range = 20.0
		o.position = Vector3(rng.randf_range(-12, 12), rng.randf_range(-6, 6), rng.randf_range(-4, 8))
		o.light_color = Color.from_hsv(rng.randf(), 0.6, 1.0)
		add_child(o)
	# The fragment stage reads each instance's probe indices through instance_index: a probe over half the spheres
	# (and a lightmap-free scene otherwise) shows a wrong index as a wrong reflection.
	var probe := ReflectionProbe.new()
	probe.size = Vector3(16, 20, 16)
	probe.position = Vector3(-6, 0, 0)
	probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
	probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
	probe.ambient_color = Color(0.2, 0.6, 1.0)
	probe.intensity = 2.0
	add_child(probe)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 18)
	add_child(cam)


func _place(rng: RandomNumberGenerator) -> Transform3D:
	var s := rng.randf_range(0.6, 1.4)
	var b := Basis.from_euler(Vector3(rng.randf() * TAU, rng.randf() * TAU, 0)).scaled(Vector3(s, s, s))
	return Transform3D(b, Vector3(rng.randf_range(-14, 14), rng.randf_range(-8, 8), rng.randf_range(-6, 6)))
