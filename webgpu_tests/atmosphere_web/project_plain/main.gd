extends Node3D
# A web project that does not use the physically based sky: its export must keep the scene shader it had before the
# aerial perspective existed (no bindings 39 and 45), with a many-textures material still rendering. The page reads
# window.plainSetting (the injected rendering/webgpu/scene_feature_textures) and counts frames in window.plainDraws.

var draws := 0

func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.6, 0.8)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.6, 0.65, 0.7)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2, 6)
	add_child(cam)
	var mi := MeshInstance3D.new()
	mi.mesh = SphereMesh.new()
	mi.position = Vector3(0, 1, 0)
	mi.material_override = _heavy_material(Color(0.85, 0.8, 0.7))
	add_child(mi)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(100, 100)
	ground.mesh = plane
	add_child(ground)
	if OS.has_feature("web"):
		var window := JavaScriptBridge.get_interface("window")
		window.plainSetting = int(ProjectSettings.get_setting("rendering/webgpu/scene_feature_textures", -1))
		window.plainReady = true

func _process(_delta: float) -> void:
	draws += 1
	if OS.has_feature("web"):
		JavaScriptBridge.get_interface("window").plainDraws = draws

# A material with many textures, as a real asset has: if the scene shader had no room for them (the web's budget, with the
# aerial perspective's two bindings), this is where it would show.
func _texture_img(seed_value: int, grey: bool, size := 64) -> ImageTexture:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var img := Image.create(size, size, true, Image.FORMAT_RGBA8)
	var cells := 8
	for y in size:
		for x in size:
			var c := ((x * cells / size) + (y * cells / size)) % 2
			var n := rng.randf() * 0.12
			var v := 0.35 + 0.3 * c + n
			img.set_pixel(x, y, Color(v, v, v) if grey else Color(v, 0.5 + 0.3 * c - n, 0.4 + n))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func _heavy_material(tint: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = tint
	m.albedo_texture = _texture_img(1, false)
	m.normal_enabled = true
	m.normal_texture = _texture_img(2, false)
	m.roughness_texture = _texture_img(3, true)
	m.metallic_texture = _texture_img(4, true)
	m.metallic = 0.3
	m.ao_enabled = true
	m.ao_texture = _texture_img(5, true)
	m.emission_enabled = true
	m.emission_texture = _texture_img(6, true)
	m.emission_energy_multiplier = 0.15
	m.rim_enabled = true
	m.rim_texture = _texture_img(7, true)
	m.clearcoat_enabled = true
	m.clearcoat_texture = _texture_img(8, true)
	m.detail_enabled = true
	m.detail_mask = _texture_img(9, true)
	m.detail_albedo = _texture_img(10, false)
	m.detail_normal = _texture_img(11, false)
	m.uv1_scale = Vector3(40, 40, 1)
	return m
