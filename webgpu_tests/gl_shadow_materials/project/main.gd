extends Node3D
# Compatibility renderer, task 968: shadows as Forward+ casts them. A material that writes POSITION or POINT_SIZE casts
# with its own program, so the shadow is the shape the camera sees; one that writes DEPTH casts the plain mesh.
# Task 971: the shadow is culled as the material's cull mode says (cull_disabled, cull_front, cull_back), or not at all
# for a double sided caster, also between casters that share one mesh and so may share a draw.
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
# DEPTH 0 is the far end of the reversed depth buffer: those parts are not drawn. Forward+ casts them all the same.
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

const CULL := HEAD + """
render_mode cull_%s;
void fragment() {
	ALBEDO = vec3(0.8, 0.3, 0.7);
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
	var cases := "plain,position,depth,point_size,cull_back,cull_disabled,cull_front,double_sided,shared_mesh,own_meshes,depth_two_sided"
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
# How far a pixel differs from the mean of the ones above and below it, at most, over a square's middle: a smoothly lit face
# gives about nothing, shadow acne's stripes give its contrast.
func roughness(at: Vector3) -> float:
	var from := Vector2i(camera.unproject_position(at + Vector3(-0.5, 0, -0.5)))
	var to := Vector2i(camera.unproject_position(at + Vector3(0.5, 0, 0.5)))
	var worst := 0.0
	for x in range(from.x, to.x):
		for y in range(from.y + 1, to.y - 1):
			var mid := image.get_pixel(x, y).get_luminance()
			var mean := (image.get_pixel(x, y - 1).get_luminance() + image.get_pixel(x, y + 1).get_luminance()) * 0.5
			worst = maxf(worst, absf(mid - mean))
	return worst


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
	# Stripes 0.5 wide from x = -1, every other one left out of the picture but not out of the shadow.
	var hit := [shadowed(-0.75), shadowed(-0.25), shadowed(0.25), shadowed(0.75)]
	expect("DEPTH %s shadow is the plain mesh, as Forward+" % light, not hit.has(false), "stripes %s" % [hit])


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


func cull_shader(mode: String) -> String:
	return CULL % mode


# A square at x = -0.8 turned away from both lights and one at x = 0.8 facing them.
func cull_pair(light: String, mode: String, casts_away: bool, casts_facing: bool) -> void:
	var away := square()
	away.flip_faces = true
	caster(away, cull_shader(mode), Vector3(-0.8, 1.5, 0))
	caster(square(), cull_shader(mode), Vector3(0.8, 1.5, 0))
	await grab("cull_%s_%s" % [mode, light])
	var got := [shadowed(-0.8), shadowed(0.8)]
	expect("cull_%s %s" % [mode, light], got == [casts_away, casts_facing], "shadow of the face turned away %s, facing %s" % got)
	# The square facing the light is lit and nothing is above it: its own shadow may not stripe it (tasks 955, 976).
	var stripes := roughness(Vector3(0.8, 1.5, 0))
	expect("cull_%s %s lit face is not striped" % [mode, light], stripes <= 2.5 / 255.0, "rows jump by %.1f of 255" % (stripes * 255.0))
	# The camera sees the back of the square turned away, on the side the light falls on. It casts, and may not shade itself:
	# the normal bias has to push towards that side.
	if casts_away:
		var darkest := 1.0
		for ix in range(-10, 11):
			for iz in range(-10, 11):
				var at := camera.unproject_position(Vector3(-0.8 + ix * 0.045, 1.5, iz * 0.045))
				darkest = minf(darkest, image.get_pixelv(Vector2i(at)).get_luminance())
		expect("cull_%s %s back face stays lit" % [mode, light], darkest > 0.3, "darkest %.2f" % darkest)


func case_cull_back(light: String) -> void:
	await cull_pair(light, "back", false, true)


func case_cull_disabled(light: String) -> void:
	await cull_pair(light, "disabled", true, true)


func case_cull_front(light: String) -> void:
	await cull_pair(light, "front", true, false)


func case_double_sided(light: String) -> void:
	var away := square()
	away.flip_faces = true
	caster(away, cull_shader("back"), Vector3(-0.8, 1.5, 0)).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
	caster(square(), cull_shader("front"), Vector3(0.8, 1.5, 0)).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
	await grab("double_sided_" + light)
	var got := [shadowed(-0.8), shadowed(0.8)]
	expect("double sided %s casts from either face" % light, got == [true, true], "cull_back turned away %s, cull_front facing %s" % got)


# One mesh, two cull modes: the casters may not be drawn as one, whichever of them comes first.
func case_shared_mesh(light: String) -> void:
	var away := square(0.7)
	away.flip_faces = true
	await cull_row("shared_mesh", "one mesh", light, [away, away, away, away])


# A mesh each, which the web draws with one multi-draw call a cull mode.
func case_own_meshes(light: String) -> void:
	var meshes := []
	for i in 4:
		meshes.append(square(0.7))
		meshes[i].flip_faces = true
	await cull_row("own_meshes", "a mesh each", light, meshes)


# Casters turned away from the light, cull_back and cull_disabled in turn, each pair with one material.
func cull_row(name: String, what: String, light: String, meshes: Array) -> void:
	var modes := ["back", "disabled", "back", "disabled"]
	var materials := {}
	for i in modes.size():
		var m := caster(meshes[i], cull_shader(modes[i]), Vector3(-1.5 + i, 1.5, 0))
		m.material_override = materials.get_or_add(modes[i], m.material_override)
	await grab(name + "_" + light)
	var got := []
	for i in modes.size():
		got.append(shadowed(-1.5 + i))
	expect("%s %s, each shadow culled by its own material" % [what, light], got == [false, true, false, true], "%s for %s" % [got, modes])


# Forward+ keeps the material's program for a shadow that is not back face culled, so DEPTH shapes that one.
func case_depth_two_sided(light: String) -> void:
	caster(square(2.0), STRIPES.replace(HEAD, HEAD + "render_mode cull_disabled;\n"))
	await grab("depth_two_sided_" + light)
	var hit := [shadowed(-0.75), shadowed(-0.25), shadowed(0.25), shadowed(0.75)]
	expect("DEPTH cull_disabled %s shadow has the stripes, as Forward+" % light, hit == [false, true, false, true], "stripes %s" % [hit])
