## Metal spheres of several roughnesses under a sky whose shader reads TIME (task 888).
## On the web the page's query picks the case: still=1 stops the sky's clouds and sun (the shader still reads TIME),
## plain=1 uses a sky that does not read TIME, mode=0..3 is Sky.process_mode, hq=1 sets fast_filter_high_quality,
## size=N the radiance size, views=N that many views of the one world (split screen), worlds=1 a second world in a
## SubViewport with a sky and a sun of its own (both skies read the sun). window.__ready is set once the sky has been drawn.
## Natively it saves pictures of a stopped sky to the folder after "--"; with a second folder (Forward+'s pictures) it
## checks that the real-time radiance map reflects about as the fully sampled one does, and as brightly as in Forward+.
extends Node3D

const SIZE := Vector2i(960, 540)
const ROUGHNESS: Array[float] = [0.1, 0.25, 0.4, 0.6, 0.85]
const HQ := "rendering/reflections/sky_reflections/fast_filter_high_quality"
const RADIANCE := {128: Sky.RADIANCE_SIZE_128, 256: Sky.RADIANCE_SIZE_256, 512: Sky.RADIANCE_SIZE_512}
# Largest mean difference of a sphere from the fully sampled picture, in 8-bit steps.
const TOLERANCE := 3.0
# Largest amount a sphere's mean brightness may differ from Forward+'s, in 8-bit steps.
const BRIGHTNESS_TOLERANCE := 6.0

const SKY_CODE := """shader_type sky;
uniform float speed = 1.0;
void sky() {
	float t = TIME * speed;
	vec3 d = EYEDIR;
	vec3 color = mix(vec3(0.35, 0.3, 0.25), mix(vec3(0.6, 0.7, 0.85), vec3(0.08, 0.18, 0.5), clamp(d.y, 0.0, 1.0)), smoothstep(-0.05, 0.05, d.y));
	float cloud = sin(d.x * 7.0 + t) * sin(d.z * 6.0 - t * 0.7) * sin(d.y * 9.0 + t * 0.3);
	color = mix(color, vec3(0.95), smoothstep(0.05, 0.35, cloud) * step(0.0, d.y));
	vec3 sun = normalize(vec3(cos(t * 0.8) * 0.6, 0.45, sin(t * 0.8) * 0.3 + 0.55));
	color += vec3(12.0, 9.0, 5.0) * smoothstep(0.985, 0.992, dot(d, sun));
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	// The Compatibility sky shader's COLOR is sRGB encoded.
	color = mix(color * 12.92, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), color));
#endif
	COLOR = color;
}"""

# Reads the sun, and nothing that changes by itself: baked again only when the sun moves.
const LIT_CODE := """shader_type sky;
void sky() {
	COLOR = mix(vec3(0.35, 0.3, 0.25), vec3(0.3, 0.45, 0.8), step(0.0, EYEDIR.y));
	COLOR += vec3(1.0) * pow(max(dot(EYEDIR, LIGHT0_DIRECTION), 0.0), 32.0);
}"""

const PLAIN_CODE := """shader_type sky;
void sky() {
	COLOR = mix(vec3(0.35, 0.3, 0.25), vec3(0.3, 0.45, 0.8), step(0.0, EYEDIR.y));
}"""

var _environment := Environment.new()
var _camera := Camera3D.new()
var _spheres: Array[MeshInstance3D] = []


func _ready() -> void:
	var web := OS.has_feature("web")
	var query := {}
	if web:
		for pair: String in str(JavaScriptBridge.eval("location.search.substr(1)", true)).split("&", false):
			query[pair.get_slice("=", 0)] = pair.get_slice("=", 1)
	_build()
	if not web:
		await _pictures()
		return
	ProjectSettings.set_setting(HQ, query.get("hq", "0") == "1")
	_set_sky(int(query.get("mode", "0")), int(query.get("size", "256")), query.get("plain", "0") == "1",
			0.0 if query.get("still", "0") == "1" else 1.0)
	_add_views(int(query.get("views", "1")) - 1)
	if query.get("worlds", "0") == "1":
		_add_world()
	for i in 30:
		await RenderingServer.frame_post_draw
	JavaScriptBridge.eval("window.__ready = true", true)


func _build() -> void:
	_camera.position = Vector3(0, 0, 8)
	_camera.fov = 45
	add_child(_camera)
	for i in ROUGHNESS.size():
		var sphere := MeshInstance3D.new()
		var mesh := SphereMesh.new()
		mesh.radius = 0.6
		mesh.height = 1.2
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.9, 0.9, 0.9)
		material.metallic = 1.0
		material.roughness = ROUGHNESS[i]
		mesh.material = material
		sphere.mesh = mesh
		sphere.position = Vector3((i - 2) * 1.35, 0, 0)
		add_child(sphere)
		_spheres.append(sphere)
	_environment.background_mode = Environment.BG_SKY
	var world := WorldEnvironment.new()
	world.environment = _environment
	add_child(world)


## Views of the main world, as split screen has them.
func _add_views(count: int) -> void:
	for i in count:
		var viewport := _add_viewport(false)
		var camera := Camera3D.new()
		camera.position = _camera.position
		camera.fov = _camera.fov
		viewport.add_child(camera)


## A second world with a sky and a sun of its own, beside the main one with its own. Both suns stand still.
func _add_world() -> void:
	_environment.sky = _lit_sky()
	add_child(_sun(Vector3(-40, 30, 0)))
	var viewport := _add_viewport(true)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = _lit_sky()
	var world := WorldEnvironment.new()
	world.environment = environment
	viewport.add_child(world)
	viewport.add_child(_sun(Vector3(-60, -50, 0)))
	var camera := Camera3D.new()
	camera.position = _camera.position
	viewport.add_child(camera)


func _add_viewport(own_world: bool) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = SIZE / 2
	viewport.own_world_3d = own_world
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(viewport)
	return viewport


func _sun(degrees: Vector3) -> DirectionalLight3D:
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = degrees
	return sun


func _lit_sky() -> Sky:
	var shader := Shader.new()
	shader.code = LIT_CODE
	var material := ShaderMaterial.new()
	material.shader = shader
	var sky := Sky.new()
	sky.sky_material = material
	sky.radiance_size = Sky.RADIANCE_SIZE_256
	return sky


func _set_sky(mode: int, size: int, plain: bool, speed: float) -> void:
	var shader := Shader.new()
	shader.code = PLAIN_CODE if plain else SKY_CODE
	var material := ShaderMaterial.new()
	material.shader = shader
	if not plain:
		material.set_shader_parameter("speed", speed)
	var sky := Sky.new()
	sky.sky_material = material
	sky.radiance_size = RADIANCE[size]
	sky.process_mode = mode
	_environment.sky = sky


func _pictures() -> void:
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	var reference: String = args[1] if args.size() > 1 else ""
	var gl := RenderingServer.get_current_rendering_method() == "gl_compatibility"
	# name -> [process mode, fast_filter_high_quality]
	var variants := {"realtime": [Sky.PROCESS_MODE_AUTOMATIC, false]}
	if gl:
		variants["realtime_hq"] = [Sky.PROCESS_MODE_AUTOMATIC, true]
		variants["quality"] = [Sky.PROCESS_MODE_QUALITY, false]
	var images := {}
	for variant: String in variants:
		ProjectSettings.set_setting(HQ, variants[variant][1])
		_set_sky(variants[variant][0], 256, false, 0.0)
		for i in 30:
			await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		images[variant] = image
	var failures := 0
	if gl:
		var forward: Image = null
		if reference != "":
			forward = Image.load_from_file(reference.path_join("realtime.png"))
			forward.convert(Image.FORMAT_RGB8)
		for i in _spheres.size():
			var fast := _difference(images["realtime"], images["realtime_hq"], _spheres[i])
			var line := "roughness %.2f: fast %.2f from fully sampled" % [ROUGHNESS[i], fast]
			if forward:
				line += ", Forward+ %.2f from fast, %.2f from fully sampled" % [
						_difference(images["realtime"], forward, _spheres[i]), _difference(images["realtime_hq"], forward, _spheres[i])]
			var ok := fast <= TOLERANCE
			if forward:
				var darker := _brightness(forward, _spheres[i]) - _brightness(images["realtime"], _spheres[i])
				line += ", %.2f darker than Forward+" % darker
				ok = ok and absf(darker) <= BRIGHTNESS_TOLERANCE
			failures += 0 if ok else 1
			print(("PASS " if ok else "FAIL ") + line)
		print("gl_sky_realtime pictures: %s" % ("passed" if failures == 0 else "%d FAILED" % failures))
	get_tree().quit(1 if failures else 0)


## Mean of the three channels over the inner disk of a sphere, in 8-bit steps.
func _brightness(image: Image, sphere: MeshInstance3D) -> float:
	var black := Image.create_empty(image.get_width(), image.get_height(), false, image.get_format())
	return _difference(image, black, sphere)


## Mean absolute difference over the inner disk of a sphere, in 8-bit steps.
func _difference(a: Image, b: Image, sphere: MeshInstance3D) -> float:
	var centre := _camera.unproject_position(sphere.position)
	var radius := (_camera.unproject_position(sphere.position + Vector3(0.6, 0, 0)) - centre).x * 0.9
	var sum := 0.0
	var count := 0
	for y in range(int(centre.y - radius), int(centre.y + radius) + 1):
		for x in range(int(centre.x - radius), int(centre.x + radius) + 1):
			if Vector2(x, y).distance_to(centre) <= radius:
				var p := a.get_pixel(x, y)
				var q := b.get_pixel(x, y)
				sum += absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b)
				count += 3
	return sum / count * 255.0
