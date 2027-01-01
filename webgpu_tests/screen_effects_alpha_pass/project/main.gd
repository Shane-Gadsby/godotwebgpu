extends Node3D

# One box in a niche, where SSAO and SSIL darken it, with its material changed in place: opaque, an alpha to coverage
# cut-out, a blended one and a fading cut-out. The cut-out is in the depth pre-pass, so it must be darkened as the
# opaque box is, though it is drawn in the alpha pass. The other two are not, and must not be.

const TOLERANCE := 3.0

var box := MeshInstance3D.new()
var env := Environment.new()
var camera := Camera3D.new()
var failures := 0

func slab(size: Vector3, at: Vector3) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = size
	m.mesh = b
	m.position = at
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.5, 0.5, 0.5)
	m.material_override = mat
	add_child(m)

func _ready() -> void:
	slab(Vector3(8, 0.2, 6), Vector3(0, -0.1, 0))
	slab(Vector3(8, 4, 0.2), Vector3(0, 2, -0.8))
	slab(Vector3(0.3, 2.4, 1.2), Vector3(-0.72, 1.2, -0.1))
	slab(Vector3(0.3, 2.4, 1.2), Vector3(0.72, 1.2, -0.1))
	slab(Vector3(1.74, 0.3, 1.2), Vector3(0, 2.15, -0.1))
	var mesh := BoxMesh.new()
	mesh.size = Vector3(1.1, 2.0, 0.4)
	box.mesh = mesh
	box.position = Vector3(0, 1.0, -0.5)
	add_child(box)
	camera.position = Vector3(0, 1.0, 3.0)
	add_child(camera)
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.2, 0.2, 0.2)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.ambient_light_energy = 0.8
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.ssao_radius = 1.5
	env.ssao_intensity = 4.0
	env.ssil_radius = 2.0
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	_run.call_deferred()

func material(kind: String) -> StandardMaterial3D:
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.8, 0.8, 0.8)
	var image := Image.create(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(Color.WHITE)
	mat.albedo_texture = ImageTexture.create_from_image(image)
	if kind == "blended":
		mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	elif kind != "opaque":
		mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		mat.alpha_scissor_threshold = 0.5
		mat.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
		mat.alpha_antialiasing_edge = 0.3
	return mat

# The middle of the box's front face.
func measure(out: String, name: String) -> float:
	for i in 30:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var shot := get_viewport().get_texture().get_image()
	if out != "":
		shot.save_png(out.path_join(name + ".png"))
	var p := Vector2i(camera.unproject_position(Vector3(0, 1.0, -0.3)))
	var total := 0.0
	for y in range(-40, 40):
		for x in range(-40, 40):
			total += shot.get_pixelv(p + Vector2i(x, y)).get_luminance()
	return total / 6400.0 * 255.0

func check(what: String, ok: bool) -> void:
	print("  %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		failures += 1

func _run() -> void:
	var out := ""
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			out = arg.trim_prefix("--out=")
	var vp := get_viewport()
	for mode in ["off", "msaa2", "taa"]:
		vp.msaa_3d = Viewport.MSAA_2X if mode == "msaa2" else Viewport.MSAA_DISABLED
		vp.use_taa = mode == "taa"
		for effect in ["ssao", "ssil"]:
			var plain := {}
			var lit := {}
			for kind in ["opaque", "cutout", "blended", "fading"]:
				box.material_override = material(kind)
				box.transparency = 0.02 if kind == "fading" else 0.0
				env.ssao_enabled = false
				env.ssil_enabled = false
				plain[kind] = await measure(out, "%s_%s_%s_off" % [mode, effect, kind])
				env.ssao_enabled = effect == "ssao"
				env.ssil_enabled = effect == "ssil"
				lit[kind] = await measure(out, "%s_%s_%s_on" % [mode, effect, kind])
			print("MODE %s %s" % [mode, effect])
			for kind in plain:
				print("  %-8s off %.1f on %.1f" % [kind, plain[kind], lit[kind]])
			check("%s %s: the effect darkens the opaque box" % [mode, effect], plain.opaque - lit.opaque > 4.0 * TOLERANCE)
			check("%s %s: the cut-out reads as the opaque box does" % [mode, effect], absf(lit.cutout - lit.opaque) < TOLERANCE)
			check("%s %s: a blended box is not darkened" % [mode, effect], absf(plain.blended - lit.blended) < TOLERANCE)
			# The fading box lets 2% of what is behind it through, which the effect does darken.
			check("%s %s: a fading cut-out is not darkened" % [mode, effect], absf(plain.fading - lit.fading) < TOLERANCE)
	print("SCREEN_EFFECTS_ALPHA_PASS %s" % ("OK" if failures == 0 else "FAILED (%d)" % failures))
	get_tree().quit()
