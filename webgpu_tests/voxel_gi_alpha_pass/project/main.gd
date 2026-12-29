extends Node3D

# A dim room filled by a VoxelGI that stops at z = 0, and boxes of it: opaque, alpha to coverage cut-out and alpha
# blended, still and moving. The "out" boxes reach into the volume but show a face in front of it, the "in" boxes are
# wholly inside. The environment's flat ambient is bright, so a face the VoxelGI does not reach is bright when drawn
# right. The opaque pass reads the VoxelGI from the GI buffers, the alpha pass samples it itself: they must agree.

const KINDS := ["opaque", "cutout", "blend", "moving_opaque", "moving_cutout", "moving_blend"]
const MODES := ["off", "msaa2", "taa", "fsr2", "fsr3_native", "fsr3_quality"]

var boxes := {}
var camera: Camera3D
var frame := 0
var failed := false

func slab(size: Vector3, at: Vector3, emission := 0.0) -> void:
	var mesh := BoxMesh.new()
	mesh.size = size
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.5, 0.5, 0.5)
	if emission > 0.0:
		material.emission_enabled = true
		material.emission = Color.WHITE
		material.emission_energy_multiplier = emission
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = material
	instance.position = at
	instance.gi_mode = GeometryInstance3D.GI_MODE_STATIC
	add_child(instance)

func subject(kind: String, at: Vector3, white: Texture2D) -> MeshInstance3D:
	var mesh := BoxMesh.new()
	mesh.size = Vector3(0.6, 0.8, 1.0)
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.8, 0.8)
	if kind.ends_with("cutout"):
		material.albedo_texture = white
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		material.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
		material.alpha_antialiasing_edge = 0.3
	elif kind.ends_with("blend"):
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = material
	instance.position = at
	instance.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
	add_child(instance)
	return instance

func _ready() -> void:
	# The room, z from -4 to 2.
	slab(Vector3(10, 0.2, 6), Vector3(0, -0.1, -1))
	slab(Vector3(10, 0.2, 6), Vector3(0, 4.1, -1))
	slab(Vector3(10, 4, 0.2), Vector3(0, 2, -4.1))
	slab(Vector3(0.2, 4, 6), Vector3(-5.1, 2, -1))
	slab(Vector3(0.2, 4, 6), Vector3(5.1, 2, -1))
	slab(Vector3(8, 0.6, 0.2), Vector3(0, 3.6, -3.9), 4.0)
	camera = Camera3D.new()
	camera.position = Vector3(0, 1.6, 3.6)
	add_child(camera)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.2, 0.2, 0.2)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color.WHITE
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)

	var gi := VoxelGI.new()
	gi.size = Vector3(11, 5, 4.5)
	gi.position = Vector3(0, 2, -2.25)
	gi.subdiv = VoxelGI.SUBDIV_64
	add_child(gi)
	gi.bake(self)
	gi.data.interior = true

	var image := Image.create(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(Color.WHITE)
	var white := ImageTexture.create_from_image(image)
	for i in KINDS.size():
		boxes["out_" + KINDS[i]] = subject(KINDS[i], Vector3(-2.5 + i, 2.1, 0.2), white)
		boxes["in_" + KINDS[i]] = subject(KINDS[i], Vector3(-2.5 + i, 0.6, -1.6), white)
	_run.call_deferred()

func _process(_delta: float) -> void:
	frame += 1
	for name: String in boxes:
		if "moving" in name:
			var base := 2.1 if name.begins_with("out") else 0.6
			boxes[name].position.y = base + 0.02 * sin(frame * 0.3)

func luminance(shot: Image, at: Vector3) -> float:
	var centre := Vector2i(camera.unproject_position(at))
	var total := 0.0
	for y in range(-8, 8):
		for x in range(-8, 8):
			total += shot.get_pixelv(centre + Vector2i(x, y)).get_luminance()
	return total / 256.0 * 255.0

func check(ok: bool, what: String) -> void:
	print("  %s %s" % ["ok  " if ok else "FAIL", what])
	failed = failed or not ok

func _run() -> void:
	var out := ""
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			out = arg.trim_prefix("--out=")
	var viewport := get_viewport()
	# Once with a fixed exposure, then with auto exposure.
	for pass_name: String in MODES + MODES.map(func(m: String) -> String: return m + "+auto"):
		var mode := pass_name.trim_suffix("+auto")
		if pass_name != mode and camera.attributes == null:
			var attributes := CameraAttributesPractical.new()
			attributes.auto_exposure_enabled = true
			attributes.auto_exposure_speed = 8.0
			camera.attributes = attributes
		viewport.msaa_3d = Viewport.MSAA_2X if mode == "msaa2" else Viewport.MSAA_DISABLED
		viewport.use_taa = mode == "taa"
		viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
		viewport.scaling_3d_scale = 1.0
		if mode == "fsr2":
			viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
			viewport.scaling_3d_scale = 0.667
		elif mode.begins_with("fsr3"):
			viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR3
			viewport.fsr3_quality = Viewport.FSR3_QUALITY_NATIVE_AA if mode == "fsr3_native" else Viewport.FSR3_QUALITY_QUALITY
		for i in 60:
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var shot := viewport.get_texture().get_image()
		if out != "":
			shot.save_png(out.path_join(pass_name + ".png"))
		var values := {}
		var line := "MODE %-18s" % pass_name
		for name: String in boxes:
			values[name] = luminance(shot, boxes[name].position)
			line += " %s=%.1f" % [name, values[name]]
		print(line)
		check(values["out_opaque"] > values["in_opaque"] * 2.0 + 30.0, "%s: the face outside the VoxelGI takes the flat ambient (%.1f, inside %.1f)" % [pass_name, values["out_opaque"], values["in_opaque"]])
		for side: String in ["out", "in"]:
			for kind: String in KINDS.slice(1):
				var reference: float = values[side + "_opaque"]
				var value: float = values[side + "_" + kind]
				check(absf(value - reference) <= maxf(6.0, reference * 0.1), "%s: %s_%s as the opaque box (%.1f, %.1f)" % [pass_name, side, kind, value, reference])
	print("VOXEL_GI_ALPHA_PASS " + ("FAILED" if failed else "OK"))
	get_tree().quit(1 if failed else 0)
