extends Node3D
# A low sun over a thin roof (task 1188): a pitched roof of two 12 cm slabs with rafters touching it from below, and a
# camera under it looking up. Nothing under the roof can see the sun, so every lit pixel has leaked through. The trace of
# a sized sun lit dashed stripes along the rafters, where the roof's depth changes more across one texel of the shadow
# map than a tenth of the way up to it.
# Args after --: --variant=cascade|clipmap --filter=1 [--shots=dir]

const PITCH := 0.35877 # atan2(1.8, 4.8)
const THICK := 0.12
const SIZE := 0.4 # The sun's angular distance in degrees.

var args := {}
var sun: DirectionalLight3D

func box(size: Vector3, at: Vector3, slope: float) -> void:
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.8, 0.8)
	material.roughness = 1.0
	material.metallic_specular = 0.0
	var mesh := BoxMesh.new()
	mesh.size = size
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = at
	instance.rotation.z = slope
	add_child(instance)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--") and "=" in a:
			args[a.substr(2, a.find("=") - 2)] = a.substr(a.find("=") + 1)
	var variant: String = args.get("variant", "cascade")
	get_window().size = Vector2i(960, 540)
	RenderingServer.directional_soft_shadow_filter_set_quality(int(args.get("filter", "1")))
	RenderingServer.directional_shadow_atlas_set_size(2048, false)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var camera := Camera3D.new()
	camera.fov = 80.0
	add_child(camera)
	camera.look_at_from_position(Vector3(5.5, 1.7, 11.0), Vector3(3.0, 5.0, 6.5))

	for side: float in [-1.0, 1.0]:
		var slope := -side * PITCH
		var up := Vector3(-sin(slope), cos(slope), 0.0)
		# The middle of this half's rafters, 10 cm deep, their tops against the roof.
		var mid := Vector3(4.5 + side * 2.4, 5.01, 7.5)
		# The roof reaches a meter past the rafters' eaves and two past the gable ends, so that no rafter sees out.
		var down := Vector3(side * cos(PITCH), -sin(PITCH), 0.0) * 0.5
		box(Vector3(6.2, THICK, 19.3), mid + down + up * (0.05 + THICK * 0.5), slope)
		for i in 16:
			box(Vector3(5.1, 0.1, 0.08), Vector3(mid.x, mid.y, 0.02 + i * 0.998), slope)

	sun = DirectionalLight3D.new()
	sun.light_energy = 6.0
	sun.light_angular_distance = SIZE
	sun.shadow_enabled = true
	sun.shadow_bias = 0.03
	sun.shadow_normal_bias = 1.0
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS
	sun.directional_shadow_split_1 = 0.12
	sun.directional_shadow_max_distance = 26.0
	add_child(sun)
	if variant == "clipmap":
		if not RenderingServer.is_shadow_clipmap_supported():
			print("RESULT unsupported")
			get_tree().quit(2)
			return
		get_viewport().shadow_clipmap_quality = Viewport.SHADOW_CLIPMAP_QUALITY_HIGH

	var failures := 0
	# Heights of the sun in degrees; it stands a little south of west.
	for height: float in [5.0, 11.0, 35.0]:
		var h := deg_to_rad(height)
		var b := deg_to_rad(-104.0)
		sun.basis = Basis.looking_at(-Vector3(sin(b) * cos(h), sin(h), -cos(b) * cos(h)))
		for i in 30:
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		var lit := 0
		for y in image.get_height():
			for x in image.get_width():
				if image.get_pixel(x, y).g > 0.03:
					lit += 1
		if args.has("shots"):
			image.save_png(String(args["shots"]).path_join("roof_%s_%d.png" % [variant, int(height)]))
		var ok := lit < 100
		print("%s %s, sun %d deg over a %.2f m roof: %d pixels under it are lit (under 100)" % ["PASS" if ok else "FAIL", variant, int(height), THICK, lit])
		failures += 0 if ok else 1
	get_tree().quit(1 if failures else 0)
