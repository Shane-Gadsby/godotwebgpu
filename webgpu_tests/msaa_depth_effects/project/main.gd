# Every screen space effect that reads the depth buffer, off and on, without MSAA and at 2x, 4x and 8x (board task 1159).
# Prints "M <effect> <msaa> <change>": the mean change, of 255, that switching the effect makes to the pixels it covers.
extends Node3D

const FRAMES := 24

var env := Environment.new()
var attributes := CameraAttributesPractical.new()
var light := DirectionalLight3D.new()
var camera := Camera3D.new()
var depth_quad: MeshInstance3D
# effect name -> [the rectangle measured, the switch]
var effects := {}


func _mesh(p_mesh: Mesh, p_material: Material, p_at: Vector3) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = p_mesh
	node.material_override = p_material
	node.position = p_at
	add_child(node)
	return node


func _material(p_color: Color, p_roughness := 1.0, p_metallic := 0.0) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	material.roughness = p_roughness
	material.metallic = p_metallic
	return material


func _rect(p_at: Vector3, p_half: int) -> Rect2i:
	return Rect2i(Vector2i(camera.unproject_position(p_at)) - Vector2i(p_half, p_half), Vector2i(p_half, p_half) * 2)


func _ready() -> void:
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.3, 0.33, 0.4)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.5, 0.5)
	env.ssao_radius = 0.5
	env.ssao_intensity = 4.0
	env.ssil_intensity = 4.0
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	light.rotation_degrees = Vector3(-35, 75, 0)
	light.light_energy = 2.0
	light.shadow_enabled = true
	light.shadow_contact_shadows_allow = false
	add_child(light)
	attributes.dof_blur_far_distance = 3.2
	attributes.dof_blur_far_transition = 0.5
	attributes.dof_blur_amount = 0.2
	camera.attributes = attributes
	camera.fov = 45
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 0.9, 2.4), Vector3(0, 0.25, 0))
	camera.make_current()

	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(6, 6)
	_mesh(floor_mesh, _material(Color(0.6, 0.6, 0.6), 0.05, 0.8), Vector3.ZERO)
	var wall := BoxMesh.new()
	wall.size = Vector3(6, 2, 0.1)
	_mesh(wall, _material(Color(0.8, 0.3, 0.2)), Vector3(0, 1, -1.6))
	var box := BoxMesh.new()
	box.size = Vector3(0.4, 0.4, 0.4)
	_mesh(box, _material(Color(0.2, 0.7, 0.3)), Vector3(0.0, 0.2, -0.1))
	# Thin bars behind the spheres, for the depth of field to blur.
	for i in 24:
		var bar := BoxMesh.new()
		bar.size = Vector3(0.04, 0.5, 0.04)
		_mesh(bar, _material(Color.WHITE), Vector3(-1.4 + i * 0.12, 1.0, -1.5))

	var sphere := SphereMesh.new()
	sphere.radius = 0.28
	sphere.height = 0.56
	sphere.radial_segments = 64
	sphere.rings = 32
	var skin := Shader.new()
	skin.code = """shader_type spatial;
render_mode sss_mode_skin, sss_world_radius;
void fragment() {
	ALBEDO = vec3(0.75, 0.55, 0.45);
	ROUGHNESS = 0.7;
	SSS_STRENGTH = 0.05;
}
"""
	var radius_material := ShaderMaterial.new()
	radius_material.shader = skin
	_mesh(sphere, radius_material, Vector3(-0.65, 0.29, 0.1))
	var strength_material := _material(Color(0.75, 0.55, 0.45), 0.7)
	strength_material.subsurf_scatter_enabled = true
	strength_material.subsurf_scatter_strength = 1.0
	strength_material.subsurf_scatter_skin_mode = true
	_mesh(sphere, strength_material, Vector3(0.65, 0.29, 0.1))

	# A square of the screen showing the distance the depth texture gives.
	var depth_shader := Shader.new()
	depth_shader.code = """shader_type spatial;
render_mode unshaded, depth_test_disabled, cull_disabled;
uniform sampler2D depth : hint_depth_texture, filter_nearest;
void fragment() {
	float d = texture(depth, SCREEN_UV).r;
	vec4 view = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, d, 1.0);
	ALBEDO = vec3(clamp(-view.z / view.w / 6.0, 0.0, 1.0));
}
"""
	var depth_material := ShaderMaterial.new()
	depth_material.shader = depth_shader
	depth_material.render_priority = 10
	var quad := QuadMesh.new()
	quad.size = Vector2(0.22, 0.22)
	depth_quad = _mesh(quad, depth_material, Vector3.ZERO)
	depth_quad.global_transform = camera.global_transform.translated_local(Vector3(0.6, 0.3, -1.0))
	depth_quad.visible = false

	# A web page's canvas starts at 300x150 and takes the project's size a few frames in; the rectangles need that.
	var size := Vector2i(ProjectSettings.get_setting("display/window/size/viewport_width"), ProjectSettings.get_setting("display/window/size/viewport_height"))
	for i in 120:
		await get_tree().process_frame
		if get_viewport().size == size:
			break
	print("VIEWPORT ", get_viewport().size)
	effects = {
		"scatter_radius": [_rect(Vector3(-0.65, 0.29, 0.1), 44), func(on: bool) -> void:
			RenderingServer.sub_surface_scattering_set_quality(RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_HIGH if on else RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_DISABLED)],
		"scatter_strength": [_rect(Vector3(0.65, 0.29, 0.1), 44), func(on: bool) -> void:
			RenderingServer.sub_surface_scattering_set_quality(RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_HIGH if on else RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_DISABLED)],
		"ssao": [_rect(Vector3(0, 0.05, 0.1), 80), func(on: bool) -> void: env.ssao_enabled = on],
		"ssil": [_rect(Vector3(0, 0.05, 0.1), 80), func(on: bool) -> void: env.ssil_enabled = on],
		"ssr": [_rect(Vector3(0, 0.0, 0.6), 90), func(on: bool) -> void: env.ssr_enabled = on],
		"sdfgi": [Rect2i(0, 120, 640, 240), func(on: bool) -> void: env.sdfgi_enabled = on],
		"contact_shadows": [Rect2i(0, 100, 640, 260), func(on: bool) -> void: light.shadow_contact_shadows_allow = on],
		"dof": [_rect(Vector3(0, 1.0, -1.5), 60), func(on: bool) -> void: attributes.dof_blur_far_enabled = on],
		"depth_texture": [_rect(depth_quad.global_position, 14), func(on: bool) -> void: depth_quad.visible = on],
	}
	for msaa: int in [Viewport.MSAA_DISABLED, Viewport.MSAA_2X, Viewport.MSAA_4X, Viewport.MSAA_8X]:
		get_viewport().msaa_3d = msaa as Viewport.MSAA
		for effect: String in effects:
			var region: Rect2i = effects[effect][0]
			var switch: Callable = effects[effect][1]
			RenderingServer.sub_surface_scattering_set_quality(RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_DISABLED)
			var off := await _grab(switch, false, effect)
			var on := await _grab(switch, true, effect)
			var change := 0.0
			if effect == "depth_texture":
				# What the square reads, not what it changes: the square covers something either way.
				change = _mean(on, region)
			else:
				change = _difference(off, on, region)
			switch.call(false)
			if msaa <= Viewport.MSAA_2X:
				print("IMG %s_%d %s" % [effect, msaa, Marshalls.raw_to_base64(on.save_png_to_buffer())])
			print("M %s %d %.3f" % [effect, msaa, change])
	# The rest of what can read the MSAA depth resolve, all at once: only the console's blank texture message is looked at.
	get_viewport().msaa_3d = Viewport.MSAA_4X
	get_viewport().use_taa = true
	env.ssao_enabled = true
	env.ssr_enabled = true
	env.sdfgi_enabled = true
	env.volumetric_fog_enabled = true
	attributes.dof_blur_far_enabled = true
	depth_quad.visible = true
	RenderingServer.sub_surface_scattering_set_quality(RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_HIGH)
	for i in FRAMES:
		await get_tree().process_frame
	print("MSAA_DEPTH_DONE")
	if not OS.has_feature("web"):
		get_tree().quit()


func _grab(p_switch: Callable, p_on: bool, _effect: String) -> Image:
	p_switch.call(p_on)
	for i in FRAMES:
		await get_tree().process_frame
	var image: Image = await get_viewport().get_texture().get_image_awaitable()
	image.convert(Image.FORMAT_RGB8)
	return image


func _difference(p_a: Image, p_b: Image, p_region: Rect2i) -> float:
	var a := p_a.get_region(p_region).get_data()
	var b := p_b.get_region(p_region).get_data()
	var sum := 0
	for i in a.size():
		sum += absi(a[i] - b[i])
	return float(sum) / a.size()


func _mean(p_image: Image, p_region: Rect2i) -> float:
	var data := p_image.get_region(p_region).get_data()
	var sum := 0
	for byte in data:
		sum += byte
	return float(sum) / data.size()
