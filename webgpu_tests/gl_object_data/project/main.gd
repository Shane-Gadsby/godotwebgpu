# What the Compatibility renderer packs into `object_data` for each draw, all in one picture: world transforms (some
# mirrored or non-uniformly scaled), compressed and float positions and UVs, instance uniforms, a render layer a light
# leaves out, two omni, a spot and an area light (read per fragment and, by one material, per vertex) and two reflection probes. "mode=copy" gives each instance its own mesh
# (one draw each); "mode=shared" uses a few meshes, so most are drawn as instanced runs. Both must look the same.
extends Node3D

const COLUMNS := 8
const COUNT := 64


func _ready() -> void:
	var shared := false
	if OS.has_feature("web"):
		shared = String(JavaScriptBridge.eval("location.search")).contains("mode=shared")

	var camera := Camera3D.new()
	camera.position = Vector3(0, 8.5, 8.5)
	add_child(camera)
	camera.look_at(Vector3(0, 0, 0.5))

	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.1, 0.12, 0.2)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.15, 0.15, 0.15)
	add_child(environment)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-60, 20, 0)
	sun.light_energy = 0.5
	sun.light_cull_mask = 1
	add_child(sun)
	for i in 4:
		var light: Light3D
		if i < 2:
			light = OmniLight3D.new()
			light.omni_range = 7.0
		elif i == 2:
			light = SpotLight3D.new()
			light.spot_range = 12.0
			light.spot_angle = 35.0
			light.rotation_degrees.x = -90
		else:
			light = AreaLight3D.new()
			light.area_range = 6.0
			light.rotation_degrees.x = -90
		light.position = [Vector3(-4, 2, 0), Vector3(4, 2, 1), Vector3(0, 5, -1), Vector3(0, 2, 3)][i]
		light.light_color = [Color(1, 0.3, 0.2), Color(0.2, 0.5, 1), Color(0.3, 1, 0.3), Color(1, 0.9, 0.3)][i]
		light.light_energy = 2.0
		add_child(light)
	for i in 2:
		var probe := ReflectionProbe.new()
		probe.position = Vector3((i * 2 - 1) * 0.5, 1, 0)
		probe.size = Vector3(30, 12, 30)
		probe.box_projection = i == 0
		add_child(probe)

	var checker := Image.create(8, 8, false, Image.FORMAT_RGB8)
	for x in 8:
		for y in 8:
			checker.set_pixel(x, y, Color.WHITE if (x + y) % 2 == 0 else Color(0.3, 0.3, 0.3))
	var material := StandardMaterial3D.new()
	material.albedo_texture = ImageTexture.create_from_image(checker)
	material.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	material.metallic = 0.4
	material.roughness = 0.3
	var shader := Shader.new()
	shader.code = "shader_type spatial;\ninstance uniform vec4 tint : source_color = vec4(1.0);\nvoid fragment() {\n\tALBEDO = tint.rgb;\n\tROUGHNESS = 0.5;\n}\n"
	var tinted := ShaderMaterial.new()
	tinted.shader = shader

	var vertex_lit: StandardMaterial3D = material.duplicate()
	vertex_lit.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX

	var meshes := {}
	for i in COUNT:
		var kind := i % 3
		var compressed := i % 4 < 2
		var tint_material := i % 5 == 0
		var vertex_material := i % 7 == 2
		var key := [kind, compressed, tint_material, vertex_material]
		var mesh: ArrayMesh = meshes.get(key) if shared else null
		if mesh == null:
			var primitive: PrimitiveMesh = [BoxMesh.new(), CylinderMesh.new(), SphereMesh.new()][kind]
			if kind == 1:
				primitive.radial_segments = 8
				primitive.rings = 1
				primitive.height = 1.0
				primitive.top_radius = 0.3
			elif kind == 2:
				primitive.radial_segments = 12
				primitive.rings = 6
			else:
				primitive.size = Vector3(0.8, 0.8, 0.8)
			mesh = ArrayMesh.new()
			mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, primitive.get_mesh_arrays(), [], {}, Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES if compressed else 0)
			mesh.surface_set_material(0, tinted if tint_material else (vertex_lit if vertex_material else material))
			meshes[key] = mesh
		var instance := MeshInstance3D.new()
		instance.mesh = mesh
		instance.position = Vector3(i % COLUMNS - 3.5, 0, i / COLUMNS - 3.5) * 1.3
		instance.rotation = Vector3(0.1 * (i % 3), i * 0.37, 0)
		if i % 7 == 3:
			instance.scale = Vector3(1.0, 1.6, 0.6)
		if i % 11 == 4:
			instance.scale = Vector3(-1.0, 1.0, 1.0)
		if i % 6 == 5:
			instance.layers = 2
		if tint_material:
			instance.set_instance_shader_parameter("tint", Color.from_hsv(i / float(COUNT), 0.8, 1.0))
		add_child(instance)


var frame := 0

func _process(_delta: float) -> void:
	frame += 1
	# The probes render over the first frames.
	if frame == 60 and OS.has_feature("web"):
		JavaScriptBridge.eval("window.GL_OBJECT_DATA_DONE = true;")
