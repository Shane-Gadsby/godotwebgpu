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

const BURLEY_RADIUS_MM := 10.4 # A MetaHuman face: the 0.016 m radius times a Scatter map of 0.65.
const BURLEY_PROFILE := "rendering/environment/subsurface_scattering/skin_profile"

# The share of Burley's profile (length d) within r: Christensen and Burley 2015.
func burley_cdf(r: float, d: float) -> float:
	return 1.0 - 0.25 * exp(-r / d) - 0.75 * exp(-r / (3.0 * d))

# Points that each stand for the same share of the 2D profile.
func burley_points(d: float) -> PackedVector2Array:
	var points := PackedVector2Array()
	for i in 256:
		var share := (i + 0.5) / 256.0
		var low := 0.0
		var high := 40.0 * d
		for step in 40:
			var mid := (low + high) * 0.5
			if burley_cdf(mid, d) < share:
				low = mid
			else:
				high = mid
		for j in 64:
			points.push_back(Vector2.from_angle((j + 0.5 + (i % 2) * 0.5) / 64.0 * TAU) * low)
	return points

func rows_px_per_mm(p_img: Image) -> float:
	return p_img.get_height() / (2.0 * cam.position.z * tan(deg_to_rad(FOV * 0.5))) / 1000.0

# Linear values of one channel along the middle row, at p_mm right of the centre.
func at_mm(p_img: Image, p_mm: float, p_channel: int, p_up_mm := 0.0) -> float:
	var x := p_img.get_width() * 0.5 + p_mm * rows_px_per_mm(p_img) - 0.5
	var y := int(p_img.get_height() * 0.5 - p_up_mm * rows_px_per_mm(p_img))
	var a: float = p_img.get_pixel(int(floor(x)), y).srgb_to_linear()[p_channel]
	var b: float = p_img.get_pixel(int(floor(x)) + 1, y).srgb_to_linear()[p_channel]
	return lerpf(a, b, x - floor(x))

# Where the row crosses p_share of the way from the shade to the light, around the edge 30 mm left of the centre.
func crossing_mm(p_img: Image, p_share: float, p_channel: int) -> float:
	var shade := at_mm(p_img, -55.0, p_channel)
	var light := at_mm(p_img, -15.0, p_channel)
	var level := lerpf(shade, light, p_share)
	var x := -42.0
	var last := at_mm(p_img, x, p_channel)
	while x < -18.0:
		var next := at_mm(p_img, x + 0.05, p_channel)
		if last < level and next >= level:
			return x + 0.05 * (level - last) / maxf(next - last, 0.00001)
		last = next
		x += 0.05
	return 0.0

# How wide a shadow edge the profile of length d gives, 10 to 90 %: where the share within x of a line is 0.8.
func burley_edge_mm(d: float) -> float:
	var low := 0.0
	var high := 40.0 * d
	for step in 40:
		var mid := (low + high) * 0.5
		var share := 0.0
		for i in 64:
			share += burley_cdf(mid / cos((i + 0.5) / 64.0 * PI * 0.5), d) / 64.0
		if share < 0.8:
			low = mid
		else:
			high = mid
	return low * 2.0

# Burley's profile beside the separable skin kernel (task 1118): a shadow edge, a 1 mm line and a 2 mm square of
# shade on a lit plane, scattered over a face's radius. The edge is as wide as measured skin makes it, the quality
# makes no difference, and the separable form is held against the 2D profile at the square, where separating is not exact.
func check_burley(p_plane: MeshInstance3D) -> void:
	p_plane.mesh = QuadMesh.new()
	p_plane.mesh.size = Vector2(1, 1)
	cam.position = Vector3(0, 0, 0.25)
	sun.rotation = Vector3.ZERO
	sun.shadow_enabled = false
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode sss_mode_skin, sss_world_radius, diffuse_lambert, specular_disabled, ambient_light_disabled;
uniform float strength;
varying vec2 at;
void vertex() {
	at = VERTEX.xy * 1000.0;
}
void fragment() {
	ALBEDO = vec3(0.5);
	bool shade = at.x < -30.0 || abs(at.x) < 0.5 || max(abs(at.x - 30.0), abs(at.y)) < 1.0;
	AO = shade ? 0.0 : 1.0;
	AO_LIGHT_AFFECT = 1.0;
	ROUGHNESS = 1.0;
	SSS_STRENGTH = strength;
}
"""
	var mat := ShaderMaterial.new()
	mat.shader = shader
	p_plane.material_override = mat
	var mfp: Vector3 = ProjectSettings.get_setting("rendering/environment/subsurface_scattering/skin_mean_free_path")
	var albedo_s := [3.515, 3.515, 3.66]
	if not ProjectSettings.has_setting(BURLEY_PROFILE):
		check(false, "the project has the skin profile setting")
		return
	var low_quality: PackedByteArray
	for quality: int in [RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_LOW, RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_HIGH]:
		RenderingServer.sub_surface_scattering_set_quality(quality)
		mat.set_shader_parameter("strength", BURLEY_RADIUS_MM / 1000.0)
		var widths := []
		var contrasts := []
		var images := []
		for profile in 2:
			ProjectSettings.set_setting(BURLEY_PROFILE, profile)
			var img := await shoot()
			images.append(img)
			var width := []
			var contrast := []
			for c in 3:
				width.append(crossing_mm(img, 0.9, c) - crossing_mm(img, 0.1, c))
				contrast.append(1.0 - at_mm(img, 0.0, c) / at_mm(img, 15.0, c))
			widths.append(width)
			contrasts.append(contrast)
		for profile in 2:
			print("  quality %d %s: shadow edge 10-90 %.2f %.2f %.2f mm, 1 mm line contrast %.3f %.3f %.3f (r g b)" % ([quality, "burley" if profile else "kernel"] + widths[profile] + contrasts[profile]))
		var measured := burley_edge_mm(mfp.x / albedo_s[0])
		check(absf(widths[1][0] - measured) < measured * 0.15, "Burley's red shadow edge is as wide as measured skin's (%.2f, %.2f mm)" % [widths[1][0], measured])
		if low_quality.is_empty():
			low_quality = images[1].get_data()
		else:
			check(images[1].get_data() == low_quality, "Burley's profile looks the same at every quality")
		check(images[0].get_data() != images[1].get_data(), "the skin profile setting changes the blur")
		# The line contrast is reported and not checked: at an equal width the kernel keeps as much or more (task 1118).
		# The square against the 2D profile convolved with it.
		var worst := [0.0, 0.0, 0.0]
		var kernel_worst := [0.0, 0.0, 0.0]
		for c in 3:
			var d: float = mfp[c] / albedo_s[c]
			var points := burley_points(d)
			var light := at_mm(images[1], 15.0, c)
			var kernel_light := at_mm(images[0], 15.0, c)
			for offset: Vector2 in [Vector2(0, 0), Vector2(0.5, 0), Vector2(1, 0), Vector2(1.5, 0), Vector2(3, 0), Vector2(1, 1), Vector2(2, 2), Vector2(3, 3)]:
				var inside := 0
				for point in points:
					var from := offset + point
					if maxf(absf(from.x), absf(from.y)) < 1.0:
						inside += 1
				var reference := float(inside) / points.size()
				var rendered := 1.0 - at_mm(images[1], 30.0 + offset.x, c, offset.y) / light
				worst[c] = maxf(worst[c], absf(rendered - reference))
				kernel_worst[c] = maxf(kernel_worst[c], absf(1.0 - at_mm(images[0], 30.0 + offset.x, c, offset.y) / kernel_light - reference))
		print("  quality %d burley, separable against the 2D profile at a 2 mm square: worst difference %.3f %.3f %.3f of the light (r g b)" % ([quality] + worst))
		print("  quality %d skin kernel against the same 2D profile: %.3f %.3f %.3f" % ([quality] + kernel_worst))
		check(worst.max() < 0.2 and worst[0] < kernel_worst[0], "the separable Burley blur is near the 2D profile, in red nearer than the skin kernel (%.3f, %.3f)" % [worst[0], kernel_worst[0]])
		# Materials without a radius in metres take no notice of the setting.
		var share_shader := Shader.new()
		share_shader.code = shader.code.replace("sss_world_radius, ", "")
		mat.shader = share_shader
		mat.set_shader_parameter("strength", 0.3)
		var plain := []
		for profile in 2:
			ProjectSettings.set_setting(BURLEY_PROFILE, profile)
			plain.append((await shoot()).get_data())
		check(plain[0] == plain[1], "a plain strength looks the same with either skin profile")
		mat.shader = shader
	ProjectSettings.set_setting(BURLEY_PROFILE, 0)
	RenderingServer.sub_surface_scattering_set_quality(RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_LOW)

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
	await check_burley(plane)

	print("DONE failures=", failures)
	quit(failures)
