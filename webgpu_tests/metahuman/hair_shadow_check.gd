extends SceneTree

# The hair's shadows, on itself and on the skin:
# - lit from one side, the strands on the far side are dark (the density grid marched towards the light), and the
#   same with the head turned and the light turned with it (the grid stays on the head);
# - with MetaHumanHairShadow off, the head turned, the picture is that of the shaders without the grid, and on again
#   it is as before;
# - the scene's shadow bias doesn't black the strands out, though they lie inside their own shadow caster;
# - the skin under the hairline is darker for the hair above it, a cheek away from any hair is not;
# - the scalp under the roots is darker than without the mask, the cheek is not;
# - the hair shaders have no more varyings than the web can hold.
#
#   godot --path <project> --rendering-driver vulkan -s hair_shadow_check.gd [-- <picture prefix>]

const SIZE := Vector2i(640, 800)
const FRAME := 0.32 # Meters of the orthogonal camera's height.
const CENTER := Vector3(0, 1.62, 0)
const WEB_VARYINGS := 13 # Chrome's 28 less the 15 the engine's own scene shader uses.

var failures := 0
var vp: SubViewport
var cam: Camera3D
var key: DirectionalLight3D
var env: Environment
var ava: Node3D
var skin_materials: Array[ShaderMaterial] = []


func _report(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	run.call_deferred()


func _shot(name := "") -> Image:
	for i in 12:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := vp.get_texture().get_image()
	var args := OS.get_cmdline_user_args()
	if name and args.size() > 0:
		image.save_png(args[0] + "_" + name + ".png")
	return image


func _lum(c: Color) -> float:
	return c.srgb_to_linear().get_luminance()


func _meshes() -> Array:
	return ava.find_children("*", "MeshInstance3D", true, false)


func _is_hair(mi: MeshInstance3D) -> bool:
	var n := String(mi.name)
	return n.contains("_strands") or n.ends_with("_shell") or n.ends_with("_shadow")


# The pixels that show hair: everything else is drawn flat magenta.
func _hair_mask() -> PackedByteArray:
	var flat := StandardMaterial3D.new()
	flat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	flat.albedo_color = Color(1, 0, 1)
	for mi: MeshInstance3D in _meshes():
		if not _is_hair(mi):
			mi.material_override = flat
	var image := await _shot()
	for mi: MeshInstance3D in _meshes():
		mi.material_override = null
	var mask := PackedByteArray()
	mask.resize(SIZE.x * SIZE.y)
	for y in SIZE.y:
		for x in SIZE.x:
			var c := image.get_pixel(x, y)
			mask[y * SIZE.x + x] = 1 if c.a > 0.5 and not (c.r > 0.3 and c.b > 0.3 and c.g < 0.5 * c.r) else 0
	return mask


# Mean linear luminance of the masked pixels in columns [from, to).
func _mean(image: Image, mask: PackedByteArray, from: int = 0, to: int = SIZE.x) -> float:
	var sum := 0.0
	var count := 0
	for y in range(0, SIZE.y, 2):
		for x in range(from, to, 2):
			if mask[y * SIZE.x + x]:
				sum += _lum(image.get_pixel(x, y))
				count += 1
	return sum / maxi(count, 1)


func _show_hair(visible: bool) -> void:
	for mi: MeshInstance3D in _meshes():
		if _is_hair(mi):
			mi.visible = visible


func _set_skin(parameter: StringName, value: Variant) -> void:
	for m in skin_materials:
		m.set_shader_parameter(parameter, value)


# Mean difference of two pictures' bytes.
func _difference(a: Image, b: Image) -> float:
	var x := a.get_data()
	var y := b.get_data()
	var sum := 0
	for i in x.size():
		sum += absi(x[i] - y[i])
	return float(sum) / x.size()


# The hair as the importer makes it with metahuman/hair/density_shadow off, and the skin with no hair above it.
func _without_grid() -> Image:
	var made := {}
	var overridden: Array = []
	for mi: MeshInstance3D in _meshes():
		for s in mi.mesh.get_surface_count():
			var m := mi.get_active_material(s) as ShaderMaterial
			if m and m.shader.code.contains("#define HAIR_DENSITY_SHADOW"):
				if not made.has(m.shader):
					var plain := Shader.new()
					plain.code = m.shader.code.replace("#define HAIR_DENSITY_SHADOW\n", "")
					made[m.shader] = plain
				var copy := m.duplicate() as ShaderMaterial
				copy.shader = made[m.shader]
				overridden.append([mi, s, mi.get_surface_override_material(s)])
				mi.set_surface_override_material(s, copy)
	_set_skin(&"hair_occlusion_density", 0.0)
	var image := await _shot("without_grid")
	_set_skin(&"hair_occlusion_density", null)
	for entry: Array in overridden:
		entry[0].set_surface_override_material(entry[1], entry[2])
	return image


func run() -> void:
	vp = SubViewport.new()
	vp.size = SIZE
	vp.own_world_3d = true
	vp.transparent_bg = true
	vp.msaa_3d = Viewport.MSAA_4X
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(vp)
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	vp.add_child(we)
	key = DirectionalLight3D.new()
	key.light_energy = 2.2
	vp.add_child(key)
	ava = (load("res://Ava/head.dna") as PackedScene).instantiate()
	vp.add_child(ava)
	for s in ava.find_children("*", "MetaHumanHairSimulator", true, false):
		s.active = false
	for mi: MeshInstance3D in _meshes():
		if _is_hair(mi):
			mi.visibility_range_end = 0.0
			mi.visibility_range_begin = 0.0
			# Only the nearest tier of strands and the shell's shadow.
			if String(mi.name).ends_with("_shell") or String(mi.name).ends_with("_mid") or String(mi.name).ends_with("_far"):
				mi.name = "off_" + mi.name
				mi.visible = false
		for s in mi.mesh.get_surface_count():
			var m := mi.get_active_material(s) as ShaderMaterial
			if m and m.shader.code.contains("uniform float hair_occlusion_density") and not skin_materials.has(m):
				skin_materials.append(m)
	cam = Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = FRAME
	vp.add_child(cam)
	cam.look_at_from_position(CENTER + Vector3(0, 0, 1.5), CENTER)
	await _shot()

	# Itself. No scene shadows: what is measured is the hair's own.
	var mask := await _hair_mask()
	var half := SIZE.x / 2
	key.look_at_from_position(Vector3.ZERO, Vector3(1, -0.2, -0.3).normalized())
	var from_left := await _shot("from_left")
	var left := _mean(from_left, mask, 0, half)
	var right := _mean(from_left, mask, half, SIZE.x)
	_report(right < 0.4 * left, "lit from the left, the hair on the right is %.4f against %.4f on the left (under 40%%)" % [right, left])
	key.look_at_from_position(Vector3.ZERO, Vector3(-1, -0.2, -0.3).normalized())
	var from_right := await _shot("from_right")
	left = _mean(from_right, mask, 0, half)
	right = _mean(from_right, mask, half, SIZE.x)
	_report(left < 0.4 * right, "lit from the right, the hair on the left is %.4f against %.4f on the right (under 40%%)" % [left, right])

	# The head turned, with the camera and the light round it: the same hair, so much the same light.
	var whole := _mean(from_right, mask)
	var skeleton: Skeleton3D = ava.find_child("Skeleton3D", true, false)
	var head := skeleton.find_bone("head")
	var turn := Basis(Vector3.UP, 0.9)
	var rest := skeleton.get_bone_global_rest(head)
	var parent := skeleton.get_bone_global_pose(skeleton.get_bone_parent(head)).basis.get_rotation_quaternion()
	skeleton.set_bone_pose_rotation(head, parent.inverse() * turn.get_rotation_quaternion() * rest.basis.get_rotation_quaternion())
	var pivot := rest.origin
	cam.look_at_from_position(pivot + turn * (CENTER + Vector3(0, 0, 1.5) - pivot), pivot + turn * (CENTER - pivot))
	key.look_at_from_position(Vector3.ZERO, turn * Vector3(-1, -0.2, -0.3).normalized())
	await _shot()
	var turned_mask := await _hair_mask()
	var turned_image := await _shot("turned")
	var turned := _mean(turned_image, turned_mask)
	_report(absf(turned - whole) < 0.05 * whole, "with the head turned 50 degrees and the light with it, the hair is %.4f against %.4f (within 5%%)" % [turned, whole])

	# Switched off, the grid would stay where the head was.
	var shadow: SkeletonModifier3D = ava.find_children("*", "MetaHumanHairShadow", true, false)[0]
	shadow.active = false
	var off := await _shot("turned_off")
	var plain_off := await _without_grid()
	var to_plain := _difference(off, plain_off)
	var to_on := _difference(off, turned_image)
	_report(to_plain < 0.02 and to_on > 0.2, "with the hair shadow node off, the picture is %.3f from the one without the grid (under 0.02) and %.3f from the one with it (over 0.2)" % [to_plain, to_on])
	shadow.active = true
	var back := _difference(await _shot("turned_again"), turned_image)
	_report(back < 0.02, "switched on again, the picture is %.3f from what it was (under 0.02)" % back)
	skeleton.set_bone_pose_rotation(head, skeleton.get_bone_rest(head).basis.get_rotation_quaternion())
	cam.look_at_from_position(CENTER + Vector3(0, 0, 1.5), CENTER)

	# Scene shadows: a tight bias must not black the strands out. A perspective camera for these: directional
	# shadows come out empty under the orthogonal one.
	cam.projection = Camera3D.PROJECTION_PERSPECTIVE
	cam.fov = rad_to_deg(2.0 * atan(FRAME / 2.0 / 1.5))
	var seen := await _hair_mask()
	key.look_at_from_position(Vector3.ZERO, Vector3(0.4, -0.5, -0.75).normalized())
	key.shadow_enabled = true
	key.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	key.directional_shadow_max_distance = 4.0
	var loose := _mean(await _shot("bias_default"), seen)
	key.shadow_bias = 0.02
	key.shadow_normal_bias = 0.0
	var tight := _mean(await _shot("bias_tight"), seen)
	_report(loose > 0.0 and absf(tight - loose) < 0.05 * loose, "the hair is %.5f at shadow bias 0.02 against %.5f at the default (within 5%%)" % [tight, loose])
	key.shadow_bias = 0.1
	key.shadow_normal_bias = 2.0
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL

	# The skin under the hairline, lit from the front with the hair itself hidden (and no scene shadows).
	key.shadow_enabled = false
	key.look_at_from_position(Vector3.ZERO, Vector3(0, -0.3, -1).normalized())
	_show_hair(false)
	_set_skin(&"scalp_darkening", 0.0)
	_set_skin(&"hair_occlusion_density", 0.0)
	var open := await _shot("skin_without")
	_set_skin(&"hair_occlusion_density", null)
	var shaded := await _shot("skin_with")
	var pixels_per_cm := SIZE.y / (FRAME * 100.0)
	var strip := Vector2.ZERO # with, without
	var strip_count := 0
	for x in range(half - 100, half + 100):
		# The hairline: the lowest hair above the brows in this column.
		for y in range(int(SIZE.y / 2 - pixels_per_cm * 6.0), 0, -1):
			if mask[y * SIZE.x + x]:
				for below in range(3, int(pixels_per_cm) + 3):
					var i := (y + below) * SIZE.x + x
					if not mask[i] and open.get_pixel(x, y + below).a > 0.5:
						strip += Vector2(_lum(shaded.get_pixel(x, y + below)), _lum(open.get_pixel(x, y + below)))
						strip_count += 1
				break
	strip /= maxi(strip_count, 1)
	_report(strip_count > 500 and strip.x < 0.75 * strip.y, "a centimeter of forehead under the hairline is %.4f with the hair's shadow and %.4f without (%d pixels; at least 25%% lower)" % [strip.x, strip.y, strip_count])
	# Cheek: skin 4 cm or more from any hair.
	var reach := int(pixels_per_cm * 4.0)
	var cheek := Vector2.ZERO
	var cheek_count := 0
	for y in range(SIZE.y / 2, SIZE.y / 2 + 150, 4):
		for x in range(half - 120, half + 120, 4):
			if open.get_pixel(x, y).a < 0.5:
				continue
			var clear := true
			for dy in range(-reach, reach + 1, 4):
				for dx in range(-reach, reach + 1, 4):
					if dx * dx + dy * dy <= reach * reach and mask[clampi(y + dy, 0, SIZE.y - 1) * SIZE.x + clampi(x + dx, 0, SIZE.x - 1)]:
						clear = false
						break
				if not clear:
					break
			if clear:
				cheek += Vector2(_lum(shaded.get_pixel(x, y)), _lum(open.get_pixel(x, y)))
				cheek_count += 1
	cheek /= maxi(cheek_count, 1)
	_report(cheek_count > 20 and absf(cheek.x - cheek.y) < 0.02 * cheek.y, "a cheek 4 cm from any hair is %.4f with and %.4f without (%d samples; under 2%%)" % [cheek.x, cheek.y, cheek_count])

	# The scalp mask, seen from above.
	cam.look_at_from_position(CENTER + Vector3(0, 1.0, 1.0), CENTER)
	_set_skin(&"hair_occlusion_density", 0.0)
	_set_skin(&"scalp_darkening", 0.0)
	var plain := await _shot("scalp_without")
	_set_skin(&"scalp_darkening", null)
	var masked := await _shot("scalp_with")
	_set_skin(&"hair_occlusion_density", null)
	# Where the mask is dense: drawn by itself.
	var show := Shader.new()
	show.code = "shader_type spatial;\nrender_mode unshaded;\nuniform sampler2D scalp_mask : hint_default_black;\nvoid fragment() { ALBEDO = vec3(0.0, step(0.8, textureLod(scalp_mask, UV, 0.0).r), 0.0); }"
	var overridden: Array = []
	for mi: MeshInstance3D in _meshes():
		if not String(mi.name).begins_with("head_lod"):
			continue
		var m := mi.get_active_material(0) as ShaderMaterial
		if m and m.shader.code.contains("sampler2D scalp_mask") and m.get_shader_parameter("scalp_mask"):
			var shown := ShaderMaterial.new()
			shown.shader = show
			shown.set_shader_parameter("scalp_mask", m.get_shader_parameter("scalp_mask"))
			mi.material_override = shown
			overridden.append(mi)
	var dense := await _shot("scalp_mask")
	for mi: MeshInstance3D in overridden:
		mi.material_override = null
	var inside := PackedByteArray()
	inside.resize(SIZE.x * SIZE.y)
	var inside_count := 0
	for y in SIZE.y:
		for x in SIZE.x:
			var c := dense.get_pixel(x, y)
			if c.a > 0.9 and c.g > 0.9 and c.r < 0.1:
				inside[y * SIZE.x + x] = 1
				inside_count += 1
	var under := _mean(masked, inside)
	var bare := _mean(plain, inside)
	_report(inside_count > 1000 and under < 0.4 * bare, "the scalp under the roots is %.4f against %.4f without the mask (%d pixels; under 40%%)" % [under, bare, inside_count])

	# The web's limit: a shader with more varyings than it has room for doesn't compile there, and only there.
	var most := 0
	var layout := RegEx.create_from_string("(?m)^(?:flat )?varying (\\w+) ")
	for mi: MeshInstance3D in _meshes():
		for s in mi.mesh.get_surface_count():
			var m := mi.get_active_material(s) as ShaderMaterial
			if m and m.shader.code.contains("#define HAIR_DENSITY_SHADOW"):
				var used := 0
				for found in layout.search_all(m.shader.code):
					used += {"mat2": 2, "mat3": 3, "mat4": 4}.get(found.get_string(1), 1)
				most = maxi(most, used)
	_report(most > 0 and most <= WEB_VARYINGS, "the hair shaders declare %d vectors of varyings (the web has room for %d)" % [most, WEB_VARYINGS])

	print("DONE failures=%d" % failures)
	quit(1 if failures > 0 else 0)
