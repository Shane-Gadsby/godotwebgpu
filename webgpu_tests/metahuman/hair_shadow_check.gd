extends SceneTree

# The hair's shadow on itself:
# - lit from one side, the strands on the far side are dark (the density grid marched towards the light), and the
#   same with the head turned and the light turned with it (the grid stays on the head);
# - the scene's shadow bias doesn't black the strands out, though they lie inside their own shadow caster.
#
#   godot --path <project> --rendering-driver vulkan -s hair_shadow_check.gd [-- <picture prefix>]

const SIZE := Vector2i(640, 800)
const FRAME := 0.32 # Meters of the orthogonal camera's height.
const CENTER := Vector3(0, 1.62, 0)

var failures := 0
var vp: SubViewport
var cam: Camera3D
var key: DirectionalLight3D
var env: Environment
var ava: Node3D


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
	var turned := _mean(await _shot("turned"), turned_mask)
	_report(absf(turned - whole) < 0.05 * whole, "with the head turned 50 degrees and the light with it, the hair is %.4f against %.4f (within 5%%)" % [turned, whole])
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

	print("DONE failures=%d" % failures)
	quit(1 if failures > 0 else 0)
