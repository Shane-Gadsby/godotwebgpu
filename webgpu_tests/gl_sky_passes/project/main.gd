## Half and quarter resolution sky passes (task 893). See run.sh.
## Natively it saves a picture of each case to the folder after "--"; with a second folder (Forward+'s pictures) it
## compares them.
## On the web the page's query picks the sky: sky=half (clouds computed in the quarter and half resolution passes),
## sky=full (the same clouds in the full resolution pass), sky=plain (no clouds), still=1 stops the clouds and drops
## TIME, spheres=0 hides the spheres, width=N height=N sets the window. window.__ready is set once the sky has been drawn.
extends Node3D

const ROUGHNESS: Array[float] = [0.1, 0.4, 0.85]

# COLOR is linear light in Forward+ and sRGB encoded in Compatibility. The sky below computes linear light, and
# encodes what it stores in a pass and decodes what it reads back, so that both renderers composite the same numbers.
const COMMON := """
vec3 encode(vec3 color) {
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	return mix(color * 12.92, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), color));
#else
	return color;
#endif
}

vec3 decode(vec3 color) {
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), color));
#else
	return color;
#endif
}
"""

const CLOUDS := """
float hash(vec3 p) {
	p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3));
	p *= 17.0;
	return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x), f.y),
			mix(mix(hash(i + vec3(0, 0, 1)), hash(i + vec3(1, 0, 1)), f.x), mix(hash(i + vec3(0, 1, 1)), hash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

float fbm(vec3 p, int octaves) {
	float value = 0.0;
	float amplitude = 0.5;
	for (int i = 0; i < octaves; i++) {
		value += amplitude * noise(p);
		p *= 2.03;
		amplitude *= 0.5;
	}
	return value;
}

vec3 gradient(vec3 d) {
	return mix(vec3(0.35, 0.3, 0.25), mix(vec3(0.6, 0.7, 0.85), vec3(0.08, 0.18, 0.5), clamp(d.y * 2.0, 0.0, 1.0)), smoothstep(-0.05, 0.05, d.y));
}

// How much cloud there is about here: broad shapes, cheap enough to leave blurred.
float coverage(vec3 d, float t) {
	return fbm(d * 3.0 + vec3(t, 0.0, t * 0.5), 3);
}

// The cloud over the sky: its colour, and how much of it in the alpha.
vec4 cloud(vec3 d, float t, float broad) {
	float detail = fbm(d * 11.0 + vec3(t * 2.0, 0.0, 0.0), 6);
	float amount = smoothstep(0.38, 0.62, broad * 0.75 + detail * 0.35) * smoothstep(0.0, 0.15, d.y);
	float shade = fbm(d * 7.0 + vec3(0.0, 4.0, t), 4);
	return vec4(mix(vec3(0.45, 0.5, 0.62), vec3(1.0, 0.97, 0.92), shade), amount);
}
"""

const HALF_SKY := """shader_type sky;
render_mode use_half_res_pass, use_quarter_res_pass;
uniform float speed = 1.0;
%s
void sky() {
	float t = %s * speed;
	if (AT_QUARTER_RES_PASS) {
		COLOR = vec3(coverage(EYEDIR, t));
	} else if (AT_HALF_RES_PASS) {
		vec4 c = cloud(EYEDIR, t, QUARTER_RES_COLOR.r);
		COLOR = encode(c.rgb);
		ALPHA = c.a;
	} else {
		vec4 c = HALF_RES_COLOR;
		COLOR = encode(mix(gradient(EYEDIR), decode(c.rgb), c.a));
	}
}
"""

const FULL_SKY := """shader_type sky;
uniform float speed = 1.0;
%s
void sky() {
	float t = %s * speed;
	vec4 c = cloud(EYEDIR, t, coverage(EYEDIR, t));
	COLOR = encode(mix(gradient(EYEDIR), c.rgb, c.a));
}
"""

const PLAIN_SKY := """shader_type sky;
%s
void sky() {
	COLOR = encode(gradient(EYEDIR));
}
"""

# Four columns, from the left: the half pass's colour, its alpha, a quarter of the quarter pass's colour (which is
# brighter than 1), and its alpha. The half pass's red is a stripe two half resolution pixels wide, its green the
# quarter pass's green as it reads it, its blue the screen height.
const PASSES_SKY := """shader_type sky;
render_mode use_half_res_pass, use_quarter_res_pass;
%s
void sky() {
	if (AT_QUARTER_RES_PASS) {
		COLOR = vec3(3.0, 0.5, 0.25);
		ALPHA = 0.6;
	} else if (AT_HALF_RES_PASS) {
		COLOR = vec3(step(2.0, mod(FRAGCOORD.x, 4.0)), QUARTER_RES_COLOR.g, SCREEN_UV.y);
		ALPHA = 0.3;
	} else {
		vec4 h = HALF_RES_COLOR;
		vec4 q = QUARTER_RES_COLOR;
		float column = floor(SCREEN_UV.x * 4.0);
		vec3 color = h.rgb;
		if (column == 1.0) {
			color = vec3(h.a);
		} else if (column == 2.0) {
			color = q.rgb * 0.25;
		} else if (column == 3.0) {
			color = vec3(q.a);
		}
		COLOR = encode(color);
	}
}
"""

# Reads both without asking for either pass: white, as in the other renderers.
const UNASKED_SKY := """shader_type sky;
%s
void sky() {
	COLOR = encode(HALF_RES_COLOR.rgb * 0.25 + QUARTER_RES_COLOR.rgb * 0.25);
}
"""

# Largest mean difference from Forward+ outside the spheres, in 8-bit steps. Rough metal under a bright sky is darker
# in Compatibility whatever the sky does, so over the spheres a case is held to the same clouds without passes ("full"):
# no further from Forward+ than that one (give or take), and, with its energy and fog, close to it.
const SKY_TOLERANCE := 2.0
const SPHERE_MARGIN := 1.0
const SAME_CLOUDS_TOLERANCE := 3.0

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
	get_window().size = Vector2i(int(query.get("width", "1920")), int(query.get("height", "1080")))
	var still: bool = query.get("still", "0") == "1"
	_show_spheres(query.get("spheres", "1") == "1")
	var sources := {"half": HALF_SKY, "full": FULL_SKY, "plain": PLAIN_SKY}
	_set_sky(sources[query.get("sky", "half")], still)
	for i in 30:
		await RenderingServer.frame_post_draw
	JavaScriptBridge.eval("window.__ready = true", true)


func _build() -> void:
	_camera.position = Vector3(0, 0, 8)
	_camera.rotation_degrees.x = 14
	_camera.fov = 65
	add_child(_camera)
	for i in ROUGHNESS.size():
		var sphere := MeshInstance3D.new()
		var mesh := SphereMesh.new()
		mesh.radius = 0.8
		mesh.height = 1.6
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.9, 0.9, 0.9)
		material.metallic = 1.0
		material.roughness = ROUGHNESS[i]
		mesh.material = material
		sphere.mesh = mesh
		sphere.position = Vector3((i - 1) * 2.4, 0, 0)
		add_child(sphere)
		_spheres.append(sphere)
	_environment.background_mode = Environment.BG_SKY
	var world := WorldEnvironment.new()
	world.environment = _environment
	add_child(world)


func _show_spheres(show: bool) -> void:
	for sphere in _spheres:
		sphere.visible = show


func _set_sky(source: String, still: bool) -> void:
	var shader := Shader.new()
	var parts: Array = [COMMON + CLOUDS]
	if source.count("%s") == 2:
		parts.append("1.7" if still else "TIME")
	shader.code = source % parts
	var material := ShaderMaterial.new()
	material.shader = shader
	var sky := Sky.new()
	sky.sky_material = material
	sky.radiance_size = Sky.RADIANCE_SIZE_256
	_environment.sky = sky


func _pictures() -> void:
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	var reference: String = args[1] if args.size() > 1 else ""
	var gl := RenderingServer.get_current_rendering_method() == "gl_compatibility"
	# name -> [sky, spheres, energy, fog]
	# "unasked" first: the other renderers keep a viewport's pass textures once a sky has made them.
	var cases := {
		"unasked": [UNASKED_SKY, false, 1.0, false],
		"full": [FULL_SKY, true, 1.0, false],
		"clouds": [HALF_SKY, true, 1.0, false],
		"clouds_energy": [HALF_SKY, true, 1.8, false],
		"clouds_fog": [HALF_SKY, true, 1.0, true],
		"passes": [PASSES_SKY, false, 1.0, false],
	}
	var failures := 0
	var images := {}
	var control := 0.0 # The "full" case's difference over the spheres.
	for name: String in cases:
		var setup: Array = cases[name]
		_show_spheres(setup[1])
		_environment.background_energy_multiplier = setup[2]
		_environment.fog_enabled = setup[3]
		_environment.fog_density = 0.0
		_environment.fog_sky_affect = 0.4
		_environment.fog_light_color = Color(0.9, 0.5, 0.2)
		_set_sky(setup[0], true)
		for i in 30:
			await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(name + ".png"))
		images[name] = image
		if not gl or reference == "":
			continue
		var forward := Image.load_from_file(reference.path_join(name + ".png"))
		forward.convert(Image.FORMAT_RGB8)
		var difference := _difference(image, forward, setup[1])
		if name == "full":
			control = difference.y
		var ok: bool = difference.x <= SKY_TOLERANCE and difference.y <= control + SPHERE_MARGIN
		var line := "%s: from Forward+, sky %.2f, spheres %.2f" % [name, difference.x, difference.y]
		if name == "clouds":
			# The radiance map's passes: the reflections of the clouds computed in them and without them.
			var same := _difference(image, images["full"], true).y
			ok = ok and same <= SAME_CLOUDS_TOLERANCE
			line += "; spheres %.2f from the clouds without passes" % same
		failures += 0 if ok else 1
		print(("PASS " if ok else "FAIL ") + line)
	if gl:
		print("gl_sky_passes pictures: %s" % ("passed" if failures == 0 else "%d FAILED" % failures))
	get_tree().quit(1 if failures else 0)


## Mean absolute difference outside the spheres and over them, in 8-bit steps.
func _difference(a: Image, b: Image, spheres: bool) -> Vector2:
	var centres: Array[Vector2] = []
	var radii: Array[float] = []
	if spheres:
		for sphere in _spheres:
			var centre := _camera.unproject_position(sphere.position)
			centres.append(centre)
			radii.append(centre.distance_to(_camera.unproject_position(sphere.position + _camera.global_basis.x * 0.8)))
	var sum := Vector2.ZERO
	var count := Vector2.ZERO
	for y in a.get_height():
		for x in a.get_width():
			var where := 0
			for i in centres.size():
				var distance := Vector2(x, y).distance_to(centres[i])
				if distance <= radii[i] * 0.9:
					where = 1
				elif distance <= radii[i] * 1.15:
					where = -1
			if where < 0:
				continue
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			sum[where] += absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b)
			count[where] += 3
	return Vector2(sum.x / maxf(count.x, 1), sum.y / maxf(count.y, 1)) * 255.0
