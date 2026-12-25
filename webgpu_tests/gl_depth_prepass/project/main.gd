# The scenes of webgpu_tests/gl_depth_prepass (task 843), picked by the page's query:
#   ?plain      plain opaque materials, many of them, spread in depth and made far to near: the pre-pass needs none of them.
#   ?mixed      materials whose depth is their own (moved vertices, POSITION, DEPTH, cutouts, points, ...) beside plain
#               ones, a MultiMesh, runs of one mesh and compressed meshes: the pre-pass may not stand in for those.
#   ?depthtex   a surface that shows the screen depth texture, over plain ones and a depth_prepass_alpha one.
#   ?lit        plain ones, some of them reached by a small omni light and some not, so their color programs differ.
#   ?ssao       plain ones with screen space ambient occlusion, which is computed from the pre-pass.
extends Node3D

const DONE_FRAME := 90

var frame := 0
var mode := "plain"


func _ready() -> void:
	if OS.has_feature("web"):
		mode = String(JavaScriptBridge.eval("location.search")).trim_prefix("?")
	else:
		for a in OS.get_cmdline_user_args():
			mode = a
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 10)
	camera.far = 40.0
	camera.current = true
	add_child(camera)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.1, 0.1, 0.15)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.5, 0.5)
	env.ssao_enabled = mode == "ssao"
	env.ssao_intensity = 4.0
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-30, 25, 0)
	sun.light_energy = 0.7
	add_child(sun)
	_add_plain()
	if mode == "mixed":
		_add_mixed()
	elif mode == "depthtex":
		_add_depth_readers()
	elif mode == "lit":
		for x in [-2.0, 2.0]:
			var lamp := OmniLight3D.new()
			lamp.position = Vector3(x, 0.5, 3.0)
			lamp.omni_range = 3.0
			add_child(lamp)


func _texture(i: int) -> Texture2D:
	var image := Image.create(16, 16, false, Image.FORMAT_RGB8)
	for y in 16:
		for x in 16:
			var c := Color.from_hsv(fposmod(i * 0.137, 1.0), 0.7, 0.9)
			image.set_pixel(x, y, c if (x / 4 + y / 4) % 2 == 0 else c.darkened(0.4))
	return ImageTexture.create_from_image(image)


func _place(mesh: Mesh, position: Vector3, material: Material = null) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = material
	instance.position = position
	add_child(instance)
	return instance


# Forty boxes, each a mesh of its own so that nothing merges, under ten materials of four kinds of shader. Made farthest
# first, and at depths spread from 3 to 25 from the camera, with the near ones covering parts of the far ones.
func _add_plain() -> void:
	var materials: Array[StandardMaterial3D] = []
	for i in 10:
		var material := StandardMaterial3D.new()
		material.albedo_texture = _texture(i)
		match i % 4:
			1:
				material.uv1_triplanar = true
			2:
				material.roughness = 0.3
				material.emission_enabled = true
				material.emission = Color(0.05, 0.02, 0.0)
			3:
				material.cull_mode = BaseMaterial3D.CULL_DISABLED
		materials.push_back(material)
	for i in 40:
		var mesh := BoxMesh.new()
		var distance := 25.0 - 22.0 * i / 39.0
		mesh.size = Vector3.ONE * (0.09 * distance)
		var instance := _place(mesh, Vector3((i % 8 - 3.5) * 0.11 * distance, (i / 8 - 2) * 0.1 * distance, 10.0 - distance), materials[i % 10])
		instance.rotation_degrees = Vector3(20 + i, 35 + i * 7, 0)


func _shader(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type spatial;\n" + code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _compressed(primitive: PrimitiveMesh) -> ArrayMesh:
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, primitive.get_mesh_arrays(), [], {}, Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)
	return mesh


func _add_mixed() -> void:
	var sphere := SphereMesh.new()
	sphere.radius = 0.55
	sphere.height = 1.1
	sphere.radial_segments = 24
	sphere.rings = 12
	var codes := [
		"void vertex() { VERTEX *= 1.0 + 0.25 * sin(VERTEX.y * 20.0); }\nvoid fragment() { ALBEDO = vec3(0.9, 0.3, 0.2); }",
		"void vertex() { POSITION = PROJECTION_MATRIX * MODELVIEW_MATRIX * vec4(VERTEX * 1.3, 1.0); }\nvoid fragment() { ALBEDO = vec3(0.2, 0.8, 0.3); }",
		"void fragment() { ALBEDO = vec3(0.2, 0.4, 0.9); DEPTH = FRAGCOORD.z * 0.98; }",
		"void fragment() { ALBEDO = vec3(0.9, 0.8, 0.2); ALPHA = step(0.5, fract(UV.x * 6.0)); ALPHA_SCISSOR_THRESHOLD = 0.5; }",
		"void fragment() { ALBEDO = vec3(0.8, 0.2, 0.8); ALPHA = UV.y; ALPHA_HASH_SCALE = 1.0; }",
		"void vertex() { Z_CLIP_SCALE = 0.4; }\nvoid fragment() { ALBEDO = vec3(0.3, 0.9, 0.9); }",
		"void fragment() { ALBEDO = vec3(0.9, 0.9, 0.9); if (fract(UV.y * 5.0) > 0.5) { discard; } }",
		"render_mode world_vertex_coords;\nvoid fragment() { ALBEDO = vec3(0.5, 0.3, 0.1); }",
		"render_mode depth_draw_always;\nvoid fragment() { ALBEDO = vec3(0.3, 0.3, 0.6); }",
	]
	for i in codes.size():
		_place(sphere, Vector3((i % 5 - 2) * 1.35, -1.3 + 2.6 * (i / 5), 3.0), _shader(codes[i]))
	var points := ArrayMesh.new()
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3(-0.3, 0, 0), Vector3(0, 0, 0), Vector3(0.3, 0, 0)])
	points.add_surface_from_arrays(Mesh.PRIMITIVE_POINTS, arrays)
	_place(points, Vector3(3.2, 3.6, 3.0), _shader("void vertex() { POINT_SIZE = 14.0; }\nvoid fragment() { ALBEDO = vec3(1.0, 0.1, 0.1); }"))
	var billboard := StandardMaterial3D.new()
	billboard.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
	billboard.albedo_color = Color(0.9, 0.5, 0.1)
	var quad := QuadMesh.new()
	quad.size = Vector2(0.8, 0.8)
	_place(quad, Vector3(-2.7, 2.4, 2.0), billboard).rotation_degrees = Vector3(0, 60, 0)
	# Compressed positions, on one material and on one mesh twice over (a run).
	var torus := TorusMesh.new()
	torus.inner_radius = 0.25
	torus.outer_radius = 0.6
	var shared := _compressed(torus)
	var grey := StandardMaterial3D.new()
	grey.albedo_color = Color(0.7, 0.7, 0.7)
	for i in 6:
		_place(shared, Vector3(-2.5 + i, -2.6, 2.0 + 0.3 * (i % 3)), grey).rotation_degrees = Vector3(60, 30 * i, 0)
	for i in 3:
		_place(_compressed(torus), Vector3(-1.5 + 1.5 * i, 2.6, 1.0), grey).rotation_degrees = Vector3(75, 40 * i, 0)
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.mesh = shared
	multimesh.instance_count = 5
	for i in 5:
		multimesh.set_instance_transform(i, Transform3D(Basis(Vector3(1, 1, 0).normalized(), 0.4 * i).scaled(Vector3.ONE * 0.6), Vector3(-2.0 + i, 0.0, 4.0)))
	var holder := MultiMeshInstance3D.new()
	holder.multimesh = multimesh
	holder.material_override = grey
	add_child(holder)


func _add_depth_readers() -> void:
	var quad := QuadMesh.new()
	quad.size = Vector2(3.0, 2.0)
	var prepass := _shader("render_mode depth_prepass_alpha;\nvoid fragment() { ALBEDO = vec3(0.2, 0.9, 0.4); ALPHA = UV.x < 0.5 ? 1.0 : 0.5; }")
	_place(quad, Vector3(-0.8, 0.3, 4.0), prepass)
	var reader := _shader("""render_mode unshaded;
uniform sampler2D depth_texture : hint_depth_texture, filter_nearest;
void fragment() {
	float depth = texture(depth_texture, SCREEN_UV).r;
	vec4 view = INV_PROJECTION_MATRIX * vec4(vec3(SCREEN_UV, depth) * 2.0 - 1.0, 1.0);
	ALBEDO = vec3(fract(-view.z / view.w * 0.25));
}""")
	_place(quad, Vector3(0.6, -0.2, 6.0), reader)


func _process(_delta: float) -> void:
	frame += 1
	if frame == DONE_FRAME:
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.GL_PREPASS_DONE = true;")
