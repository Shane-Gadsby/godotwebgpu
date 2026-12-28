extends Node3D
# rendering/scaling_3d/fsr3_reactiveness_scale and fsr3_accumulation_added_per_frame, on a still bush of see-through
# leaves. They draw in the alpha pass, so FSR 3 reads them as reactive and they flicker; both settings act on that. The
# accumulation default (1.0) is not AMD's (1/3, set here explicitly for the old behaviour).
# flicker: how much a pixel changes from frame to frame with nothing moving, mean over the changing pixels of the default
# run, in 8-bit levels.

const WARMUP := 48
const FRAMES := 8
const REACTIVENESS := "rendering/scaling_3d/fsr3_reactiveness_scale"
const ACCUMULATION := "rendering/scaling_3d/fsr3_accumulation_added_per_frame"
const AMD_ACCUMULATION := 1.0 / 3.0

var failures := 0

func _ready() -> void:
	if not RenderingServer.is_fsr3_supported():
		print("FSR3_KEYS SKIP -- no FSR 3 here")
		get_tree().quit(2)
		return
	build()
	var vp := get_viewport()
	vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR3
	vp.fsr3_quality = Viewport.FSR3_QUALITY_NATIVE_AA
	check(is_equal_approx(ProjectSettings.get_setting(REACTIVENESS, -1.0), 1.0), "reactiveness scale defaults to the SDK's 1.0")
	var default_accumulation: float = ProjectSettings.get_setting(ACCUMULATION, -1.0)
	check(is_equal_approx(default_accumulation, 1.0), "accumulation per frame defaults to 1.0")
	var stock := await capture(1.0, AMD_ACCUMULATION)
	var mask := changing(stock)
	check(mask.size() > 2000, "the default flickers somewhere (%d pixels)" % mask.size())
	var base := flicker(stock, mask)
	var unreactive := flicker(await capture(0.0, AMD_ACCUMULATION), mask)
	var accumulating := flicker(await capture(1.0, default_accumulation), mask)
	var again := flicker(await capture(1.0, AMD_ACCUMULATION), mask)
	print("MODE flicker AMD's values %.3f, reactiveness 0 %.3f, default accumulation %.3f, AMD's again %.3f" % [base, unreactive, accumulating, again])
	check(unreactive < base * 0.75, "reactiveness scale 0 cuts the flicker by a quarter or more")
	check(accumulating < base * 0.9, "the default accumulation cuts the flicker by a tenth or more")
	check(absf(again - base) < base * 0.1, "putting AMD's values back brings the flicker back")
	print("FSR3_KEYS OK" if failures == 0 else "FSR3_KEYS FAILED")
	get_tree().quit(1 if failures > 0 else 0)

func settle(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw

func capture(reactiveness: float, accumulation: float) -> Array[PackedByteArray]:
	ProjectSettings.set_setting(REACTIVENESS, reactiveness)
	ProjectSettings.set_setting(ACCUMULATION, accumulation)
	await settle(WARMUP)
	var frames: Array[PackedByteArray] = []
	for i in FRAMES:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_L8)
		frames.append(image.get_data())
	return frames

func changing(frames: Array[PackedByteArray]) -> PackedInt32Array:
	var pixels := PackedInt32Array()
	for p in frames[0].size():
		for f in range(1, frames.size()):
			if frames[f][p] != frames[0][p]:
				pixels.append(p)
				break
	return pixels

# Mean standard deviation over time of the given pixels.
func flicker(frames: Array[PackedByteArray], pixels: PackedInt32Array) -> float:
	var total := 0.0
	for p in pixels:
		var sum := 0.0
		var squares := 0.0
		for frame in frames:
			sum += frame[p]
			squares += float(frame[p]) * frame[p]
		var mean := sum / frames.size()
		total += sqrt(maxf(squares / frames.size() - mean * mean, 0.0))
	return total / maxi(pixels.size(), 1)

func check(ok: bool, what: String) -> void:
	print(("  ok   " if ok else "  FAIL ") + what)
	if not ok:
		failures += 1

func leaf_texture() -> ImageTexture:
	var img := Image.create(128, 128, false, Image.FORMAT_RGBA8)
	for y in 128:
		for x in 128:
			var u := (x + 0.5) / 64.0 - 1.0
			var v := (y + 0.5) / 64.0 - 1.0
			var a := 1.0 if absf(v) < 0.42 * (1.0 - pow(absf(u), 1.6)) + 0.03 * sin(u * 48.0) else 0.0
			img.set_pixel(x, y, Color(0.18 + 0.05 * u, 0.45, 0.08, a))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func build() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.45, 0.55, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.4, 0.45, 0.5)
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 30, 0)
	sun.light_energy = 1.4
	add_child(sun)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1.0, 3)
	camera.fov = 45
	add_child(camera)
	camera.current = true
	var leaf := StandardMaterial3D.new()
	leaf.albedo_texture = leaf_texture()
	leaf.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	leaf.albedo_color = Color(1, 1, 1, 0.7)
	leaf.cull_mode = BaseMaterial3D.CULL_DISABLED
	var quad := QuadMesh.new()
	quad.size = Vector2(0.09, 0.09)
	quad.material = leaf
	var bush := MultiMesh.new()
	bush.transform_format = MultiMesh.TRANSFORM_3D
	bush.mesh = quad
	bush.instance_count = 2500
	for i in bush.instance_count:
		var p := Vector3(rng.randfn(), rng.randfn(), rng.randfn()).normalized() * pow(rng.randf(), 0.4) * 0.8
		var b := Basis.from_euler(Vector3(rng.randf() * TAU, rng.randf() * TAU, rng.randf() * TAU))
		bush.set_instance_transform(i, Transform3D(b, Vector3(0, 1.0, 0) + p))
	var instance := MultiMeshInstance3D.new()
	instance.multimesh = bush
	add_child(instance)
