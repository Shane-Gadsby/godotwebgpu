extends Node3D
# Oversized temporal upscaler history (Viewport.scaling_3d_history_scale) and CinematicPreset, on a still scene of
# detail thinner than a pixel. Native: measures and judges, exit code 0 or 1. Web (or -- --mode=<name>): holds one mode
# still and prints "READY", for screenshots.
#
# flicker: how much a pixel changes from frame to frame with nothing moving, mean, in 8-bit levels (0 is steady).
# psnr: against a supersampled reference of the same frame (twice the size, MSAA 8x), higher is better.

const WARMUP := 48
const FRAMES := 8

var env := Environment.new()
var camera := Camera3D.new()
var failures := 0

func _ready() -> void:
	build()
	var mode := argument("mode")
	if mode != "" or OS.has_feature("web"):
		apply(mode if mode != "" else "h2")
		await settle(WARMUP)
		print("READY ", mode)
		return
	await run()
	get_tree().quit(1 if failures > 0 else 0)

func argument(name: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--" + name + "="):
			return a.get_slice("=", 1)
	if OS.has_feature("web"):
		return str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('%s') || ''" % name, true))
	return ""

func settle(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw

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

func box(size: Vector3, at: Vector3, color: Color, roll := 0.0) -> void:
	var mesh := BoxMesh.new()
	mesh.size = size
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = 0.5
	mesh.material = material
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = at
	node.rotation_degrees.z = roll
	add_child(node)

func build() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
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
	camera.position = Vector3(0, 1.2, 4)
	camera.fov = 45
	add_child(camera)
	camera.current = true
	box(Vector3(20, 0.1, 20), Vector3(0, -0.05, -4), Color(0.3, 0.28, 0.25))
	# Wires about a pixel thick.
	for i in 14:
		box(Vector3(2.4, 0.004, 0.004), Vector3(0.7, 1.0 + i * 0.07, 0.3), Color(0.04, 0.04, 0.04), (i - 6) * 1.7)
	# A fence receding into the distance.
	for i in 300:
		box(Vector3(0.006, 0.8, 0.006), Vector3(-2.2 + i * 0.018, 0.4, -1.0 - i * 0.025), Color(0.75, 0.75, 0.72))
	# Alpha scissored leaves.
	var leaf := StandardMaterial3D.new()
	leaf.albedo_texture = leaf_texture()
	leaf.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	leaf.cull_mode = BaseMaterial3D.CULL_DISABLED
	var quad := QuadMesh.new()
	quad.size = Vector2(0.09, 0.09)
	quad.material = leaf
	var bush := MultiMesh.new()
	bush.transform_format = MultiMesh.TRANSFORM_3D
	bush.mesh = quad
	bush.instance_count = 2500
	for i in bush.instance_count:
		var p := Vector3(rng.randfn(), rng.randfn(), rng.randfn()).normalized() * pow(rng.randf(), 0.4) * 0.7
		var b := Basis.from_euler(Vector3(rng.randf() * TAU, rng.randf() * TAU, rng.randf() * TAU))
		bush.set_instance_transform(i, Transform3D(b, Vector3(-1.1, 1.0, 0) + p))
	var instance := MultiMeshInstance3D.new()
	instance.multimesh = bush
	add_child(instance)

func apply(mode: String) -> void:
	var vp := get_viewport()
	vp.msaa_3d = Viewport.MSAA_DISABLED
	vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	vp.scaling_3d_scale = 1.0
	vp.scaling_3d_history_scale = 1.0
	match mode:
		"ref":
			vp.msaa_3d = Viewport.MSAA_8X
			vp.scaling_3d_scale = 2.0
		"h1", "h15", "h2":
			vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
			vp.scaling_3d_history_scale = {"h1": 1.0, "h15": 1.5, "h2": 2.0}[mode]
		"fsr3_h1", "fsr3_h2":
			vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR3
			vp.fsr3_quality = Viewport.FSR3_QUALITY_NATIVE_AA
			vp.scaling_3d_history_scale = 2.0 if mode == "fsr3_h2" else 1.0
		"preset", "preset_top":
			# The post half only: the lighting half is judged by webgpu_tests/lighting_truth.
			CinematicPreset.apply(vp, env, camera, mode == "preset_top", CinematicPreset.LIGHTING_TIER_NONE)

# Returns the frames of the mode once it has settled.
func capture(mode: String) -> Array[Image]:
	apply(mode)
	await settle(WARMUP)
	var images: Array[Image] = []
	for i in FRAMES:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		images.append(image)
	return images

func check(ok: bool, what: String) -> void:
	print(("  ok   " if ok else "  FAIL ") + what)
	if not ok:
		failures += 1

func run() -> void:
	var out := argument("out")
	var vp := get_viewport()
	var stock := (await capture("none"))[0]
	var reference := (await capture("ref"))[0]
	var modes := ["h1", "h15", "h2"]
	if RenderingServer.is_fsr3_supported():
		modes += ["fsr3_h1", "fsr3_h2"]
	var flicker := {}
	var psnr := {}
	for mode: String in modes + ["preset", "preset_top"]:
		var images := await capture(mode)
		var total := 0.0
		for i in FRAMES - 1:
			total += images[i].compute_image_metrics(images[i + 1], true).mean
		flicker[mode] = total / (FRAMES - 1)
		psnr[mode] = images[0].compute_image_metrics(reference, true).peak_snr
		var memory := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / 1048576.0
		var differs: float = images[0].compute_image_metrics(stock, false).mean
		print("MODE %s flicker=%.3f psnr=%.2f textures_mib=%.1f from_stock=%.2f" % [mode, flicker[mode], psnr[mode], memory, differs])
		if out != "":
			images[0].save_png(out.path_join(mode + ".png"))
		if mode == "preset":
			check(differs > 2.0, "the preset changes the frame (mean %.2f levels from stock)" % differs)
			check(vp.scaling_3d_history_scale == 1.0, "standard tier: history 1.0")
	check(vp.scaling_3d_history_scale == 2.0, "top tier: history 2.0")
	if out != "":
		stock.save_png(out.path_join("stock.png"))
		reference.save_png(out.path_join("ref.png"))
	check(flicker.h1 > 0.05, "FSR 2 flickers on this scene at history 1.0 (%.3f), so there is something to measure" % flicker.h1)
	check(flicker.h2 < flicker.h1 * 0.75, "history 2.0 flickers under three quarters of 1.0 (%.3f against %.3f)" % [flicker.h2, flicker.h1])
	check(flicker.h15 < flicker.h1 * 0.85, "history 1.5 flickers under 0.85 of 1.0 (%.3f against %.3f)" % [flicker.h15, flicker.h1])
	# Measured 40.0 against 40.7 dB on this scene: steadier, and slightly softer than the supersampled reference.
	check(psnr.h2 > psnr.h1 - 1.0, "history 2.0 stays within 1 dB of 1.0 against the reference (%.2f against %.2f dB)" % [psnr.h2, psnr.h1])
	# The preset's motion blur once took still geometry's velocity buffer clear value for motion under FSR 2.
	check(flicker.preset_top < flicker.preset * 1.3, "the preset's top tier (FSR 2) is as steady as the standard tier (%.3f against %.3f)" % [flicker.preset_top, flicker.preset])
	print("HISTORY_SCALE " + ("FAILED" if failures > 0 else "OK"))
