extends Node3D
# Compatibility renderer, task 968: the shadow of a material that writes POSITION, DEPTH or POINT_SIZE is drawn with that
# material, so it is the shape the camera sees, and materials without them still share one shadow program.
# `-- --shots=<dir>` saves a picture of every case. `-- --cases=a,b` chooses them.

const HEAD := "shader_type spatial;\n"
const WOBBLE := HEAD + """
void vertex() {
	vec3 v = VERTEX + vec3(2.5 + sin(VERTEX.z * 9.0) * 0.25, 0.0, 0.0);
	POSITION = PROJECTION_MATRIX * MODELVIEW_MATRIX * vec4(v, 1.0);
}
void fragment() {
	ALBEDO = vec3(0.9, 0.5, 0.1);
}
"""
# DEPTH 0 is the far end of the reversed depth buffer: those parts are not drawn, so they must cast nothing either.
const STRIPES := HEAD + """
void fragment() {
	ALBEDO = vec3(0.2, 0.6, 0.9);
	DEPTH = fract(UV.x * 2.0) < 0.5 ? 0.0 : FRAGCOORD.z;
}
"""
const POINT := HEAD + """
render_mode unshaded;
void vertex() {
	POINT_SIZE = 90.0;
}
"""

var failed := false
var shots := ""
var camera: Camera3D
var stage: Node3D


func _ready() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color.BLACK
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.15, 0.15, 0.15)
	add_child(env)
	camera = Camera3D.new()
	camera.fov = 30.0
	camera.position = Vector3(0.0, 12.0, -0.4)
	camera.rotation = Vector3(-PI / 2, 0, 0)
	add_child(camera)
	var cases := "plain,position,depth,point_size"
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--cases="):
			cases = arg.trim_prefix("--cases=")
		elif arg.begins_with("--shots="):
			shots = arg.trim_prefix("--shots=")
	for case in cases.split(",", false):
		for light in ["sun", "spot"]:
			# Where a point 1.5 above the floor at (x, z = 0) lands on it: the spot is at (0, 5, 5).
			spread = 1.0 if light == "sun" else 5.0 / 3.5
			row = -1.5 if light == "sun" else 5.0 - 5.0 * 5.0 / 3.5
			stage = Node3D.new()
			add_child(stage)
			floor_plane()
			add_light(light)
			await call("case_" + case, light)
			stage.queue_free()
			await frames(2)
	print("RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
		await RenderingServer.frame_post_draw


func expect(what: String, ok: bool, detail: String) -> void:
	print("check %s: %s (%s)" % [what, "ok" if ok else "BAD", detail])
	failed = failed or not ok


func floor_plane() -> void:
	var m := MeshInstance3D.new()
	m.mesh = PlaneMesh.new()
	m.mesh.size = Vector2(20, 20)
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.6, 0.6, 0.6)
	m.material_override = mat
	m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	stage.add_child(m)


# Both lights come down at 45 degrees, so a caster 1.5 up at z = 0 shadows the floor around z = -1.5.
func add_light(kind: String) -> void:
	var l: Light3D
	if kind == "sun":
		l = DirectionalLight3D.new()
		l.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
		l.directional_shadow_max_distance = 20.0
		l.light_energy = 0.8
	else:
		l = SpotLight3D.new()
		l.position = Vector3(0, 5, 5)
		l.spot_range = 14.0
		l.spot_angle = 55.0
		l.spot_attenuation = 0.2
		l.light_energy = 1.5
	l.rotation = Vector3(-PI / 4, 0, 0)
	l.shadow_enabled = true
	stage.add_child(l)


func caster(mesh: Mesh, code := "", at := Vector3(0, 1.5, 0)) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = mesh
	m.position = at
	if code.is_empty():
		var standard := StandardMaterial3D.new()
		standard.albedo_color = Color(0.3, 0.8, 0.3)
		m.material_override = standard
	else:
		var shader := Shader.new()
		shader.code = code
		var mat := ShaderMaterial.new()
		mat.shader = shader
		m.material_override = mat
	stage.add_child(m)
	return m


func square(size := 1.2) -> PlaneMesh:
	var mesh := PlaneMesh.new()
	mesh.size = Vector2(size, size)
	mesh.subdivide_depth = 24
	return mesh


var image: Image
var spread := 1.0
var row := -1.5


func grab(name: String) -> void:
	await frames(12)
	image = get_viewport().get_texture().get_image()
	if not shots.is_empty():
		image.save_png(shots.path_join(name + ".png"))


# Whether the floor is dark under the shadow of the point (x, 1.5, dz).
func shadowed(x: float, dz := 0.0) -> bool:
	var at := Vector3(x * spread, 0, row + dz)
	# The floor beside everything, at the same depth into the picture, is the lit reference.
	var lit := image.get_pixelv(Vector2i(camera.unproject_position(Vector3(-2.2, 0, at.z)))).get_luminance()
	return image.get_pixelv(Vector2i(camera.unproject_position(at))).get_luminance() < lit * 0.7


# Materials with none of the built-ins still cast.
func case_plain(light: String) -> void:
	caster(square(), "", Vector3(-0.8, 1.5, 0))
	caster(square(), HEAD + "void fragment() { ALBEDO = vec3(1.0, 0.0, 0.0); }", Vector3(0.8, 1.5, 0))
	await grab("plain_" + light)
	expect("plain %s casts" % light, shadowed(0.8) and shadowed(-0.8), "both squares")


func case_position(light: String) -> void:
	caster(square(), WOBBLE)
	await grab("position_" + light)
	var moved := shadowed(2.5)
	var stayed := shadowed(0.0)
	expect("POSITION %s shadow follows the vertices" % light, moved and not stayed, "under what is drawn %s, at the mesh %s" % [moved, stayed])


func case_depth(light: String) -> void:
	caster(square(2.0), STRIPES)
	await grab("depth_" + light)
	# Stripes 0.5 wide from x = -1: the first is left out, the second drawn.
	var cut := [shadowed(-0.75), shadowed(0.25)]
	var drawn := [shadowed(-0.25), shadowed(0.75)]
	expect("DEPTH %s shadow is striped" % light, not cut[0] and not cut[1] and drawn[0] and drawn[1], "cut %s, drawn %s" % [cut, drawn])


func case_point_size(light: String) -> void:
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3.ZERO])
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_POINTS, arrays)
	caster(mesh, POINT)
	await grab("point_size_" + light)
	# 90 texels of either shadow map are far wider than the 0.12 sampled here; a point of one texel is not.
	var hits := 0
	for x in [-0.06, 0.06]:
		for dz in [-0.06, 0.06]:
			hits += int(shadowed(x, dz))
	expect("POINT_SIZE %s shadow has the point's size" % light, hits == 4, "%d of 4" % hits)
