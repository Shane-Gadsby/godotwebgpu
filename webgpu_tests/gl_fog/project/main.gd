## Draws one scene with fog under each setting in VARIANTS into a 960x540 viewport and saves the pictures to the folder
## after "--". With a second folder (the same pictures drawn by Forward+), it checks that in every one of a set of
## patches each setting changes the Compatibility picture as it changes the Forward+ one.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 8 # Half size of a sampled square, in pixels.
# Allowed difference from Forward+, in 8-bit steps. Aerial perspective reads a cubemap here and an octahedral map
# there, blurred by different filters, so it gets more room (Mobile differs from Forward+ by up to 30).
const TOLERANCE := 4.0
const TOLERANCE_AERIAL := 16.0

# Sky background: name -> Environment properties on top of the base (exponential fog). "base" names the variant a
# change is measured from.
const VARIANTS := {
	"off": {"fog_enabled": false},
	"exp": {},
	"dense": {"fog_density": 0.08},
	"color": {"fog_light_color": Color(0.1, 0.2, 0.9)},
	"energy": {"fog_light_energy": 2.0},
	"aerial_half": {"fog_aerial_perspective": 0.5},
	"aerial": {"fog_aerial_perspective": 1.0},
	# The radiance cubemap is otherwise unused here: fog alone has to keep it drawn.
	"aerial_only_reader": {"fog_aerial_perspective": 1.0, "ambient_light_source": Environment.AMBIENT_SOURCE_COLOR,
			"reflected_light_source": Environment.REFLECTION_SOURCE_DISABLED},
	# Below 1: the Compatibility renderer's radiance cubemap clips above it.
	"aerial_energy": {"fog_aerial_perspective": 1.0, "background_energy_multiplier": 0.6},
	"aerial_turned": {"fog_aerial_perspective": 1.0, "sky_rotation": Vector3(0, PI, 0)},
	"sky_affect": {"fog_sky_affect": 0.3},
	# Lit posts under a shadowed sun, which the Compatibility renderer adds in a pass of its own that fades with the fog.
	"lit_off": {"fog_enabled": false, "posts": "lit"},
	"lit": {"posts": "lit"},
	# A material that writes FOG itself replaces the environment's, in the base and the added pass.
	"own_fog": {"posts": "own_fog"},
	"own_fog_dense": {"posts": "own_fog", "fog_density": 0.08},
	"sun_scatter": {"fog_sun_scatter": 1.0},
	"aerial_scatter": {"fog_sun_scatter": 1.0, "fog_aerial_perspective": 0.7},
	"height": {"fog_density": 0.0, "fog_height": 1.0, "fog_height_density": 0.3},
	"height_down": {"fog_density": 0.01, "fog_height": 0.0, "fog_height_density": 0.1},
	"depth": {"fog_mode": Environment.FOG_MODE_DEPTH, "fog_density": 1.0, "fog_depth_begin": 10.0, "fog_depth_end": 60.0},
	"depth_curve": {"fog_mode": Environment.FOG_MODE_DEPTH, "fog_density": 0.7, "fog_depth_begin": 0.0, "fog_depth_end": 60.0,
			"fog_depth_curve": 3.0},
	"depth_aerial": {"fog_mode": Environment.FOG_MODE_DEPTH, "fog_density": 1.0, "fog_depth_begin": 10.0, "fog_depth_end": 60.0,
			"fog_aerial_perspective": 1.0},
	# A plain color behind fog. The "_pass" ones keep the sky pass, with a sun scatter too small to see and no sun.
	"plain": {"background_mode": Environment.BG_COLOR, "fog_sky_affect": 0.6},
	"plain_pass": {"background_mode": Environment.BG_COLOR, "fog_sky_affect": 0.6, "fog_sun_scatter": 0.0011, "sun": false},
	"plain_bright": {"background_mode": Environment.BG_COLOR, "fog_sky_affect": 0.8, "background_energy_multiplier": 1.7,
			"tonemap_exposure": 1.3},
	"plain_bright_pass": {"background_mode": Environment.BG_COLOR, "fog_sky_affect": 0.8, "background_energy_multiplier": 1.7,
			"tonemap_exposure": 1.3, "fog_sun_scatter": 0.0011, "sun": false},
	# Aerial perspective mixes the fog on the background towards the background color.
	"plain_aerial": {"background_mode": Environment.BG_COLOR, "fog_aerial_perspective": 0.4},
	"plain_aerial_pass": {"background_mode": Environment.BG_COLOR, "fog_aerial_perspective": 0.4, "fog_sun_scatter": 0.0011,
			"sun": false},
}

# Not compared with Forward+: it reads the radiance cubemap without the sky's transform when nothing else needs the
# sky ("aerial_only_reader", "plain_aerial"), so they are compared with themselves below.
const NO_REFERENCE := ["aerial_only_reader", "plain_aerial"]

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _sun: DirectionalLight3D
var _points := {}
var _posts: Array[MeshInstance3D] = []
var _materials := {}
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	for variant in VARIANTS:
		_sun.visible = VARIANTS[variant].get("sun", true)
		var posts: String = VARIANTS[variant].get("posts", "unshaded")
		_sun.shadow_enabled = posts != "unshaded"
		for post in _posts:
			post.material_override = _materials[posts]
		_world_environment.environment = _environment(VARIANTS[variant])
		# The radiance cubemap may take a frame for each mipmap.
		for i in 12:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
	if args.size() > 1:
		_check(args[1])
		print("gl_fog: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _environment(p_settings: Dictionary) -> Environment:
	var sky_shader := Shader.new()
	# Green to the left, orange to the right, so that the fog's color tells which way the cubemap was read.
	# source_color uniforms, so that the colors mean the same in every renderer.
	sky_shader.code = """shader_type sky;
uniform vec3 left : source_color;
uniform vec3 right : source_color;
void sky() { COLOR = mix(left, right, smoothstep(-0.05, 0.05, EYEDIR.x)); }"""
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky_material.set_shader_parameter("left", Color(0.2, 0.8, 0.45))
	sky_material.set_shader_parameter("right", Color(0.9, 0.65, 0.2))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.background_color = Color(0.3, 0.5, 0.7)
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.fog_enabled = true
	environment.fog_light_color = Color(0.7, 0.1, 0.1)
	environment.fog_density = 0.025
	for property in p_settings:
		if property not in ["sun", "posts"]:
			environment.set(property, p_settings[property])
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 4, 0)
	_camera.fov = 60
	_camera.far = 80
	_viewport.add_child(_camera)
	_camera.make_current()
	# Low and ahead to the right, so the scatter is in view.
	_sun = DirectionalLight3D.new()
	_sun.rotation = Vector3(-0.15, PI - 0.3, 0)
	_sun.light_color = Color(1.0, 0.9, 0.7)
	_viewport.add_child(_sun)

	for posts in ["unshaded", "lit", "own_fog"]:
		var material: Material = StandardMaterial3D.new()
		material.albedo_color = Color(0.5, 0.5, 0.5)
		if posts == "unshaded":
			material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		elif posts == "own_fog":
			var shader := Shader.new()
			shader.code = "shader_type spatial;\nvoid fragment() { ALBEDO = vec3(0.2); FOG = vec4(0.0, 0.05, 0.4, 0.6); }"
			material = ShaderMaterial.new()
			material.shader = shader
		_materials[posts] = material

	# Unshaded posts, left and right, at three distances, so that only the fog differs between the renderers.
	for side in [-1, 1]:
		for i in 3:
			var distance: float = [10.0, 28.0, 55.0][i]
			var center := Vector3(side * distance * [0.9, 0.68, 0.45][i], 2.0, -distance)
			var post := MeshInstance3D.new()
			post.mesh = BoxMesh.new()
			post.mesh.size = Vector3(distance * 0.14, 4.0, 0.2)
			post.position = center
			_viewport.add_child(post)
			_posts.append(post)
			_points["post_%s_%d" % ["l" if side < 0 else "r", distance]] = center + Vector3(0, 0, 0.1)
			# Lower on the same post, for the height fog.
			_points["foot_%s_%d" % ["l" if side < 0 else "r", distance]] = center + Vector3(0, -1.6, 0.1)


func _patches() -> Dictionary:
	# The sky's middle band is left out: the two renderers blend its two colors in different color spaces.
	var patches := {"sky_l": Vector2i(120, 60), "sky_r": Vector2i(840, 60)}
	for point in _points:
		patches[point] = Vector2i(_camera.unproject_position(_points[point]))
	return patches


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _largest(p_vector: Vector3) -> float:
	return maxf(absf(p_vector.x), maxf(absf(p_vector.y), absf(p_vector.z)))


func _expect(p_ok: bool, p_what: String, p_value: float) -> void:
	print("%s %s (%.1f)" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	if not p_ok:
		_failures += 1


func _check(p_reference: String) -> void:
	var patches := _patches()
	var references := {}
	for variant in VARIANTS:
		references[variant] = Image.load_from_file(p_reference.path_join(variant + ".png"))
	# What each setting changes, against the change it makes in Forward+. "off" and "exp" are the anchors.
	for variant in VARIANTS:
		if variant == "off" or variant.ends_with("_pass") or variant in NO_REFERENCE:
			continue
		if variant == "lit_off" or variant.begins_with("own_fog"):
			continue
		var base := "off" if variant == "exp" or variant.begins_with("plain") else "lit_off" if variant == "lit" else "exp"
		# Added light passes blend in sRGB here, so a lit surface is a little further off.
		var tolerance := TOLERANCE_AERIAL if "aerial" in variant else 6.0 if variant == "lit" else TOLERANCE
		var worst := 0.0
		var worst_patch := ""
		var changed := 0.0
		for patch in patches:
			var ours := _mean(_images[variant], patches[patch]) - _mean(_images[base], patches[patch])
			var theirs := _mean(references[variant], patches[patch]) - _mean(references[base], patches[patch])
			changed = maxf(changed, _largest(theirs))
			if _largest(ours - theirs) > worst:
				worst = _largest(ours - theirs)
				worst_patch = patch
		_expect(changed > tolerance, "%s: Forward+ changes from %s" % [variant, base], changed)
		_expect(worst <= tolerance, "%s: changes from %s as in Forward+, worst at %s" % [variant, base, worst_patch], worst)
	# The clear that stands in for the sky pass writes what the pass would, and fog alone keeps the cubemap drawn.
	for pair in [["plain", "plain_pass"], ["plain_bright", "plain_bright_pass"], ["plain_aerial", "plain_aerial_pass"],
			["aerial_only_reader", "aerial"]]:
		var worst := 0.0
		for patch in patches:
			worst = maxf(worst, _largest(_mean(_images[pair[0]], patches[patch]) - _mean(_images[pair[1]], patches[patch])))
		_expect(worst <= 1.0, "%s matches %s" % pair, worst)
	var own := 0.0
	for patch in patches:
		if not patch.begins_with("sky"):
			own = maxf(own, _largest(_mean(_images["own_fog"], patches[patch]) - _mean(_images["own_fog_dense"], patches[patch])))
	_expect(own <= 1.0, "own_fog stays when the environment's fog changes", own)
