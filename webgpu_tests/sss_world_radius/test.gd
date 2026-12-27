extends SceneTree

# Forward+ subsurface scattering with render_mode sss_world_radius (task 1041). A dark 4 mm line on a lit
# plane must be blurred over the same millimetres at every distance, and as much across as down. The plain
# strength mode, a share of the screen, is the control: it must not. Then light through a thin slab, which
# a small radius must not turn off. And the two kinds of radius, skin and not, must not mix. The lines are
# shade (AO), since a metres radius blurs the light and not the base colour, whose detail must stay (task 1085).

const FOV := 30.0
const RADIUS := 0.02

var failures := 0
var cam: Camera3D
var sun: DirectionalLight3D

func check(cond: bool, what: String) -> void:
	print("PASS " if cond else "FAIL ", what)
	if not cond:
		failures += 1

func plane_material(p_mode: String, p_strength: float) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode diffuse_lambert, specular_disabled, ambient_light_disabled%s;
uniform float strength;
varying vec2 at;
void vertex() {
	at = VERTEX.xy;
}
void fragment() {
	ALBEDO = vec3(0.5);
	AO = min(abs(at.x), abs(at.y)) < 0.002 ? 0.0 : 1.0;
	AO_LIGHT_AFFECT = 1.0;
	ROUGHNESS = 1.0;
	SSS_STRENGTH = strength;
}
""" % p_mode
	var mat := ShaderMaterial.new()
	mat.shader = shader
	mat.set_shader_parameter("strength", p_strength)
	return mat

func shoot() -> Image:
	for i in 5:
		await process_frame
	await RenderingServer.frame_post_draw
	return root.get_texture().get_image()

# Standard deviation, in millimetres, of the darkness around the line: along a row for the upright line,
# down a column for the level one.
func spread_mm(p_img: Image, p_distance: float, p_down: bool) -> float:
	var mm_per_px := 2.0 * p_distance * tan(deg_to_rad(FOV * 0.5)) / p_img.get_height() * 1000.0
	var centre := Vector2i(p_img.get_width() / 2, p_img.get_height() / 2)
	var aside := int(50.0 / mm_per_px)
	var reach := int(30.0 / mm_per_px)
	var values := PackedFloat32Array()
	for i in range(-reach, reach + 1):
		var at := Vector2i(centre.x + aside, centre.y + i) if p_down else Vector2i(centre.x + i, centre.y - aside)
		values.push_back(p_img.get_pixelv(at).srgb_to_linear().g)
	var background := (values[0] + values[values.size() - 1]) * 0.5
	var total := 0.0
	var first := 0.0
	var second := 0.0
	for i in values.size():
		var dark := maxf(background - values[i], 0.0)
		# Ignore 8-bit noise far out, which would carry a large lever.
		if dark < background * 0.02:
			continue
		var x := (i - reach) * mm_per_px
		total += dark
		first += dark * x
		second += dark * x * x
	if total <= 0.0:
		return 0.0
	return sqrt(maxf(second / total - pow(first / total, 2.0), 0.0))

func measure(p_plane: MeshInstance3D, p_mode: String, p_strength: float) -> Array:
	p_plane.material_override = plane_material(p_mode, p_strength)
	var spreads := []
	for distance: float in [0.5, 1.0, 2.0]:
		cam.position = Vector3(0, 0, distance)
		var img := await shoot()
		var across := spread_mm(img, distance, false)
		var down := spread_mm(img, distance, true)
		print("  %s strength %.3f at %.1f m: %.2f mm across, %.2f mm down" % [p_mode if p_mode else ", (strength)", p_strength, distance, across, down])
		spreads.append_array([across, down])
	return spreads

# SPECULAR_LOBES (task 1049), seen and lit head-on, where the highlight's height is the mix of the two lobes' GGX
# peaks over the single one's: 0.5 / 0.8^4 + 0.5 / 1.1^4 = 1.562.
func check_lobes(p_plane: MeshInstance3D) -> void:
	p_plane.mesh = QuadMesh.new()
	p_plane.mesh.size = Vector2(4, 4)
	cam.position = Vector3(0, 0, 1)
	sun.rotation = Vector3.ZERO
	sun.shadow_enabled = false
	var peaks := []
	for lines: String in ["", "SPECULAR_LOBES = vec3(1.0, 1.0, 0.5);", "SPECULAR_LOBES = vec3(0.8, 1.1, 0.5);"]:
		var shader := Shader.new()
		shader.code = """shader_type spatial;
render_mode ambient_light_disabled, specular_schlick_ggx;
void fragment() {
	ALBEDO = vec3(0.0);
	ROUGHNESS = 0.5;
	SPECULAR = 0.5;
	%s
}
""" % lines
		var mat := ShaderMaterial.new()
		mat.shader = shader
		p_plane.material_override = mat
		var img := await shoot()
		peaks.append(img.get_pixel(img.get_width() / 2, img.get_height() / 2).srgb_to_linear().g)
	var same: float = peaks[1] / peaks[0]
	var two: float = peaks[2] / peaks[0]
	check(absf(same - 1.0) < 0.03, "two equal lobes look like one (%.3f times)" % same)
	check(absf(two - 1.562) < 0.08, "lobes at 0.8 and 1.1 of the roughness raise the peak 1.56 times (%.3f)" % two)

# Two quads side by side, a dark skin one and a lit one. The light the dark one picks up beside the edge is
# the lit one's, which it takes only when both are skin, or neither: teeth behind a lip must not light it
# (task 1069).
func check_modes(p_plane: MeshInstance3D) -> void:
	cam.position = Vector3(0, 0, 0.5)
	sun.rotation = Vector3.ZERO
	sun.shadow_enabled = false
	var quad := QuadMesh.new()
	quad.size = Vector2(1, 2)
	p_plane.mesh = quad
	p_plane.position = Vector3(-0.5, 0, 0)
	var other := MeshInstance3D.new()
	other.mesh = quad
	other.position = Vector3(0.5, 0, 0)
	p_plane.get_parent().add_child(other)
	var leaks := []
	for mode: String in ["sss_mode_skin, sss_world_radius", "sss_world_radius"]:
		for side: Array in [[p_plane, "sss_mode_skin, sss_world_radius", 0.0], [other, mode, 1.0]]:
			var shader := Shader.new()
			shader.code = """shader_type spatial;
render_mode %s, diffuse_lambert, specular_disabled, ambient_light_disabled;
void fragment() {
	ALBEDO = vec3(0.5);
	AO = %f;
	AO_LIGHT_AFFECT = 1.0;
	ROUGHNESS = 1.0;
	SSS_STRENGTH = 0.02;
}
""" % [side[1], side[2]]
			var mat := ShaderMaterial.new()
			mat.shader = shader
			side[0].material_override = mat
		var img := await shoot()
		# 3 mm into the dark side.
		var px_per_m := img.get_height() / (2.0 * cam.position.z * tan(deg_to_rad(FOV * 0.5)))
		leaks.append(img.get_pixel(img.get_width() / 2 - int(0.003 * px_per_m), img.get_height() / 2).srgb_to_linear().r)
	check(leaks[0] > 0.02, "control: skin takes light from the skin beside it (%.3f)" % leaks[0])
	check(leaks[1] < leaks[0] * 0.2, "skin takes no light from a radius of the other mode (%.3f, %.3f from skin)" % [leaks[1], leaks[0]])
	other.queue_free()
	p_plane.position = Vector3.ZERO

# Freckles: 2 mm stripes of two base colours under even light, a four to one contrast. A radius in metres
# must leave it as it is, and a plain strength, as in official Godot, blurs it with the light.
func check_freckles(p_plane: MeshInstance3D) -> void:
	p_plane.mesh = QuadMesh.new()
	p_plane.mesh.size = Vector2(4, 4)
	cam.position = Vector3(0, 0, 0.5)
	sun.rotation = Vector3.ZERO
	sun.shadow_enabled = false
	for msaa: Viewport.MSAA in [Viewport.MSAA_DISABLED, Viewport.MSAA_2X]:
		root.msaa_3d = msaa
		var ratios := []
		for setup: Array in [["", 0.0], [", sss_world_radius", 0.02], [", sss_mode_skin, sss_world_radius", 0.02], ["", 0.3]]:
			var shader := Shader.new()
			shader.code = """shader_type spatial;
render_mode diffuse_lambert, specular_disabled, ambient_light_disabled%s;
varying vec2 at;
void vertex() {
	at = VERTEX.xy;
}
void fragment() {
	ALBEDO = vec3(fract(at.x / 0.004) < 0.5 ? 0.15 : 0.6);
	ROUGHNESS = 1.0;
	SSS_STRENGTH = %f;
}
""" % setup
			var mat := ShaderMaterial.new()
			mat.shader = shader
			p_plane.material_override = mat
			var img := await shoot()
			var px_per_m := img.get_height() / (2.0 * cam.position.z * tan(deg_to_rad(FOV * 0.5)))
			var y := img.get_height() / 2
			# The middles of a dark stripe and of the light one beside it.
			var dark := img.get_pixel(img.get_width() / 2 + int(0.001 * px_per_m), y).srgb_to_linear().r
			var light := img.get_pixel(img.get_width() / 2 + int(0.003 * px_per_m), y).srgb_to_linear().r
			ratios.append(dark / maxf(light, 0.001))
		print("  freckle contrast, msaa %d: sharp %.3f, metres %.3f, metres skin %.3f, strength %.3f" % ([msaa] + ratios))
		check(ratios[0] < 0.3, "control: the stripes are four to one without scattering (%.3f)" % ratios[0])
		check(absf(ratios[1] - ratios[0]) < 0.05 and absf(ratios[2] - ratios[0]) < 0.05, "a radius in metres keeps the base colour sharp (%.3f, skin %.3f)" % [ratios[1], ratios[2]])
		check(ratios[3] > ratios[0] + 0.2, "control: a plain strength blurs the base colour, as before (%.3f)" % ratios[3])
	root.msaa_3d = Viewport.MSAA_DISABLED

func _initialize() -> void:
	run.call_deferred()

func run() -> void:
	print("adapter: ", RenderingServer.get_video_adapter_name(), ", ", RenderingServer.get_current_rendering_method())
	var world := Node3D.new()
	root.add_child(world)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	cam = Camera3D.new()
	cam.fov = FOV
	cam.near = 0.05
	world.add_child(cam)
	cam.make_current()
	sun = DirectionalLight3D.new()
	world.add_child(sun)
	var plane := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(4, 4)
	plane.mesh = quad
	world.add_child(plane)
	RenderingServer.sub_surface_scattering_set_scale(0.05, 0.01)

	var sharp: Array = await measure(plane, "", 0.0)
	var metres: Array = await measure(plane, ", sss_world_radius", RADIUS)
	var low: float = metres.min()
	var high: float = metres.max()
	check(metres[0] > sharp[0] + 0.5, "a radius in metres blurs (%.2f mm against %.2f mm sharp)" % [metres[0], sharp[0]])
	check(high < low * 1.25, "the same millimetres at 0.5, 1 and 2 m, across and down (%.2f to %.2f mm)" % [low, high])
	var share: Array = await measure(plane, "", 0.3)
	check(share[4] > share[0] * 1.5, "control: a plain strength spreads further in millimetres further away (%.2f, %.2f mm)" % [share[0], share[4]])
	check(absf(share[0] - share[1]) < share[0] * 0.25, "a plain strength blurs as far down as across (%.2f, %.2f mm)" % [share[0], share[1]])

	# Light through a thin slab, seen from the side away from the sun.
	cam.position = Vector3(0, 0, 1)
	plane.mesh = BoxMesh.new()
	plane.mesh.size = Vector3(0.3, 0.3, 0.004)
	sun.rotation = Vector3(0, PI, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 3.0
	var levels := []
	for amount: float in [0.0, 1.0]:
		var shader := Shader.new()
		shader.code = """shader_type spatial;
render_mode sss_mode_skin, sss_world_radius, ambient_light_disabled;
uniform float amount;
void fragment() {
	ALBEDO = vec3(0.5);
	SSS_STRENGTH = 0.01;
	SSS_TRANSMITTANCE_COLOR = vec4(1.0, 0.3, 0.2, amount);
	SSS_TRANSMITTANCE_DEPTH = 0.05;
}
"""
		var mat := ShaderMaterial.new()
		mat.shader = shader
		mat.set_shader_parameter("amount", amount)
		plane.material_override = mat
		var img := await shoot()
		levels.append(img.get_pixel(img.get_width() / 2, img.get_height() / 2).r)
	check(levels[1] > levels[0] + 0.1, "light comes through a thin slab with a 1 cm radius (%.3f, %.3f without)" % [levels[1], levels[0]])

	await check_modes(plane)
	await check_lobes(plane)
	await check_freckles(plane)

	print("DONE failures=", failures)
	quit(failures)
