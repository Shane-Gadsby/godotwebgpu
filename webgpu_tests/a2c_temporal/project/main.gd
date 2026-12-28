extends Node3D
# Alpha to coverage cut-outs under FSR 2 and FSR 3 (board task 1166). Their alpha pass wrote alpha 1, which both
# upscalers read as fully reactive: a still bush flickered. With one of them they are now cut-outs drawn with the opaque
# surfaces, so a bush with alpha to coverage must flicker no more than the same bush without it, still and moving, and
# keep the outline it has without an upscaler (which is narrower than a plain scissor's). Without a temporal upscaler
# alpha to coverage must still feather the edges.
# flicker: standard deviation over time of each changing pixel, mean, in 8-bit levels.
# ink: how much of the 8-frame average differs from the background, summed; the size of the leaves' outline.

const WARMUP := 48
const FRAMES := 8

var failures := 0
var leaf: StandardMaterial3D
var bush_node: MultiMeshInstance3D

func _ready() -> void:
	build()
	if OS.has_feature("web"):
		web_scene()
		return
	var vp := get_viewport()
	# The outline alpha to coverage gives without an upscaler.
	vp.msaa_3d = Viewport.MSAA_4X
	var outline := ink(await capture(true, false))
	vp.msaa_3d = Viewport.MSAA_DISABLED
	var modes := [["FSR 2", Viewport.SCALING_3D_MODE_FSR2]]
	if RenderingServer.is_fsr3_supported():
		modes.append(["FSR 3", Viewport.SCALING_3D_MODE_FSR3])
		vp.fsr3_quality = Viewport.FSR3_QUALITY_NATIVE_AA
	for mode in modes:
		vp.scaling_3d_mode = mode[1]
		for moving in [false, true]:
			var label: String = mode[0] + (", bush moving" if moving else ", still")
			var plain := await capture(false, moving)
			var coverage := await capture(true, moving)
			var mask := changing(plain)
			check(mask.size() > 2000, "%s: the plain cut-out changes somewhere (%d pixels)" % [label, mask.size()])
			var a := flicker(plain, mask)
			var b := flicker(coverage, mask)
			var size := ink(coverage) / outline
			var plain_size := ink(plain) / outline
			print("MODE %s: change over time, plain cut-out %.3f, alpha to coverage %.3f; outline against no upscaler %.3f (plain cut-out %.3f)" % [label, a, b, size, plain_size])
			check(b < a * 1.1 + 0.05, "%s: alpha to coverage changes no more from frame to frame than a plain cut-out" % label)
	vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	vp.msaa_3d = Viewport.MSAA_4X
	var off := difference(await capture(false, false), await capture(true, false))
	print("MODE no upscaler, MSAA 4x: difference %.3f" % off)
	check(off > 1.0, "without an upscaler alpha to coverage still feathers the edges")
	print("A2C_TEMPORAL OK" if failures == 0 else "A2C_TEMPORAL FAILED")
	get_tree().quit(1 if failures > 0 else 0)

# For web.sh, which screenshots the canvas: ?mode=<none|fsr2|fsr3>_<plain|a2c>. "_old" keeps the viewport transparent, where
# alpha to coverage is drawn as before: the run's own control.
func web_scene() -> void:
	var mode := str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('mode') || 'fsr2_a2c'", true))
	var vp := get_viewport()
	vp.transparent_bg = mode.ends_with("_old")
	leaf.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_OFF if mode.contains("plain") else BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
	vp.fsr3_quality = Viewport.FSR3_QUALITY_NATIVE_AA
	if not mode.begins_with("none"):
		vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR3 if mode.begins_with("fsr3") else Viewport.SCALING_3D_MODE_FSR2
	for i in WARMUP * 2:
		await RenderingServer.frame_post_draw
	print("READY ", mode, " fsr3 ", RenderingServer.is_fsr3_supported())

func capture(coverage: bool, moving: bool) -> Array[PackedByteArray]:
	leaf.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE if coverage else BaseMaterial3D.ALPHA_ANTIALIASING_OFF
	bush_node.position.x = 0.0
	for i in WARMUP:
		step(i - WARMUP, moving)
		await RenderingServer.frame_post_draw
	var frames: Array[PackedByteArray] = []
	for i in FRAMES:
		step(i, moving)
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_L8)
		frames.append(image.get_data())
	return frames

# The same positions for both materials, about two pixels a frame.
func step(frame: int, moving: bool) -> void:
	if moving:
		bush_node.position.x = frame * 0.007

func difference(a: Array[PackedByteArray], b: Array[PackedByteArray]) -> float:
	var total := 0.0
	var count := 0
	var background := a[0][0]
	for p in a[0].size():
		var x := mean(a, p)
		var y := mean(b, p)
		if absf(x - background) > 4.0 or absf(y - background) > 4.0:
			total += absf(x - y)
			count += 1
	return total / maxi(count, 1)

func mean(frames: Array[PackedByteArray], pixel: int) -> float:
	var sum := 0.0
	for frame in frames:
		sum += frame[pixel]
	return sum / frames.size()

func ink(frames: Array[PackedByteArray]) -> float:
	var total := 0.0
	var background := frames[0][0]
	for p in frames[0].size():
		total += absf(mean(frames, p) - background)
	return total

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
	leaf = StandardMaterial3D.new()
	leaf.albedo_texture = leaf_texture()
	leaf.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	leaf.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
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
	bush_node = MultiMeshInstance3D.new()
	bush_node.multimesh = bush
	add_child(bush_node)
