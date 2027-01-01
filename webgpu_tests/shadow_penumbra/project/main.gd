extends Node3D
# Soft sun shadows (PCSS) at a short shadow distance, against what they should be. Args after --: <metahuman_shaders.h>
# 1. The penumbra of a caster 1 m, 15 m and (past the pancake, flattened) 30 m up, against its height times the sun's size.
# 2. The importer's shadows-only hair shell 4 cm above the surface must not shade it (8-bit steps off the same view without
#    the shell), while one 15 cm up still must.

const SUN_SIZE := 0.5 # Degrees, the real sun's.
const VIEW_HEIGHT := 1.6 # Meters of floor the camera covers, top to bottom.

var sun: DirectionalLight3D
var failures := 0
var shot := 0

func check(ok: bool, what: String) -> void:
	print("%s %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		failures += 1

func capture() -> Image:
	for i in 8:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	var shots := OS.get_environment("SHOTS")
	if shots != "":
		shot += 1
		image.save_png(shots.path_join("%02d.png" % shot))
	return image

# Linear light in each column, averaged over the middle rows (which evens out the kernel's per-pixel rotation).
func columns(image: Image) -> PackedFloat32Array:
	var result := PackedFloat32Array()
	for x in image.get_width():
		var sum := 0.0
		for y in range(60, 300):
			sum += image.get_pixel(x, y).srgb_to_linear().g
		result.push_back(sum / 240.0)
	return result

func steps(image: Image, x_meters: float) -> float:
	var sum := 0.0
	var cx := int(image.get_width() * 0.5 + x_meters / VIEW_HEIGHT * image.get_height())
	for x in range(cx - 20, cx + 20):
		for y in range(160, 200):
			sum += image.get_pixel(x, y).g
	return sum / 1600.0 * 255.0

# A square that only casts a shadow, its right edge at x = p_edge, p_height above the floor.
func caster(p_edge: float, p_width: float, p_height: float, p_material: Material = null) -> MeshInstance3D:
	var mesh := PlaneMesh.new()
	mesh.size = Vector2(p_width, 4.0)
	mesh.material = p_material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	instance.position = Vector3(p_edge - p_width * 0.5, p_height, 0.0)
	add_child(instance)
	return instance

# 10% to 90% width in meters of the edge between the columns' dark and lit levels.
func penumbra_width(c: PackedFloat32Array, lit: float) -> float:
	var dark := c[c.size() / 8]
	var lo := -1
	var hi := -1
	for x in range(c.size() / 8, c.size()):
		var f := (c[x] - dark) / maxf(lit - dark, 0.001)
		if lo < 0 and f > 0.1:
			lo = x
		if f > 0.9:
			hi = x
			break
	if lo < 0 or hi < 0:
		return INF
	return (hi - lo) * VIEW_HEIGHT / 360.0

# The text of one of the header's raw string literals.
func literal(text: String, name: String) -> String:
	var begin := text.find(name + " = R\"(")
	if begin < 0:
		return ""
	begin += (name + " = R\"(").length()
	return text.substr(begin, text.find(")\";", begin) - begin)

# The shell's shader, put together as the importer does it.
func shell_material(header: String) -> ShaderMaterial:
	var text := FileAccess.get_file_as_string(header)
	var model := FileAccess.get_file_as_string(header.get_base_dir().path_join("../shaders/metahuman_hair_model_inc.glsl"))
	check(not model.is_empty(), "the hair model is where the importer's build takes it from")
	var shader := Shader.new()
	var bsdf := literal(text, "HAIR_BSDF").replace("//HAIR_MODEL\n", model)
	shader.code = "shader_type spatial;\n" + literal(text, "HAIR_SHELL").replace("//HAIR_BSDF", bsdf)
	# A shader that does not compile casts its shadow with the default material: say so rather than measure that.
	check(not shader.get_shader_uniform_list().is_empty(), "the hair shell shader compiles")
	var material := ShaderMaterial.new()
	material.shader = shader
	var regex := RegEx.create_from_string("HAIR_SHADOW_OFFSET = ([0-9.]+)f")
	var found := regex.search(text)
	material.set_shader_parameter("shadow_offset", found.get_string(1).to_float() if found else 0.0)
	return material

func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var camera := Camera3D.new()
	camera.fov = rad_to_deg(2.0 * atan(VIEW_HEIGHT * 0.5 / 2.0))
	camera.position = Vector3(0, 2, 0)
	camera.rotation_degrees = Vector3(-90, 0, 0)
	add_child(camera)
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(8, 8)
	var floor_material := StandardMaterial3D.new()
	floor_material.albedo_color = Color(0.7, 0.7, 0.7)
	floor_material.roughness = 1.0
	floor_material.metallic_specular = 0.0
	floor_mesh.material = floor_material
	var floor_instance := MeshInstance3D.new()
	floor_instance.mesh = floor_mesh
	add_child(floor_instance)
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-90, 0, 0) # Straight down: heights are distances along the light.
	sun.shadow_enabled = true
	sun.light_angular_distance = SUN_SIZE
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	add_child(sun)

	var lit := columns(await capture())[320]
	check(lit > 0.1, "the floor is lit (%.3f)" % lit)

	for distance: float in [5.0, 100.0]:
		sun.directional_shadow_max_distance = distance
		for height: float in [1.0, 15.0, 30.0]:
			var edge := caster(0.0, 6.0, height)
			var row := columns(await capture())
			var width := penumbra_width(row, lit)
			edge.free()
			# A round light's disc of radius r blurs an edge over 1.37 r between 10% and 90%. A caster past the pancake
			# size (20 m) is flattened onto the near plane, so its penumbra may only be narrower than the true one.
			var expected := 1.37 * height * tan(deg_to_rad(SUN_SIZE))
			var low := 0.25 if height > 20.0 else 0.7
			# The 1 m caster's penumbra is a few pixels, below what a 100 m shadow map resolves.
			if height < 2.0 and distance > 50.0:
				continue
			check(row[row.size() / 8] < lit * 0.05, "distance %d m, caster %d m up: dark under the caster (%.3f)" % [distance, height, row[row.size() / 8]])
			check(width >= expected * low - 0.01 and width <= expected * 1.35 + 0.01,
					"distance %d m, caster %d m up: penumbra %.3f m, should be %.3f m" % [distance, height, width, expected])

	# The shell, at the short distance.
	sun.directional_shadow_max_distance = 3.5 # The floor is 2 m away; the fade starts at 2.8 m.
	var header := OS.get_cmdline_user_args()[0]
	var reference := await capture()
	var near := caster(-0.3, 0.6, 0.04, shell_material(header))
	var far := caster(0.9, 0.6, 0.15, shell_material(header))
	var image := await capture()
	var near_off := absf(steps(image, -0.6) - steps(reference, -0.6))
	var far_off := absf(steps(image, 0.6) - steps(reference, 0.6))
	check(near_off <= 2.0, "hair shell 4 cm up: %.1f steps off the reference (allowed 2)" % near_off)
	check(far_off >= 40.0, "hair shell 15 cm up still casts: %.1f steps darker" % far_off)
	near.free()
	far.free()

	print("shadow_penumbra: %d failures" % failures)
	get_tree().quit(1 if failures else 0)
