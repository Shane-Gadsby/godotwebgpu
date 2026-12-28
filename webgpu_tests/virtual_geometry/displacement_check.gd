extends SceneTree
# displacement.sh: draws the displaced and the flat cobbles from a low camera against a plain sky, each with the sun's
# shadows on and off, saves the pictures and prints one line each:
#   silhouette: highest minus lowest, over the middle columns, of the topmost ground pixel of each column
#   shadowed: the share of the ground that turning shadows on darkens

const SKY := Color(0.35, 0.55, 0.9)
var view: SubViewport
var sun: DirectionalLight3D


func _init() -> void:
	_run.call_deferred()


func _picture() -> Image:
	for i in 30:
		await process_frame
	await RenderingServer.frame_post_draw
	return view.get_texture().get_image()


func _is_sky(c: Color) -> bool:
	return absf(c.r - SKY.r) + absf(c.g - SKY.g) + absf(c.b - SKY.b) < 0.08


func _run() -> void:
	view = SubViewport.new()
	view.size = Vector2i(1280, 540)
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	view.own_world_3d = true
	root.add_child(view)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = SKY
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.55, 0.65)
	environment.ambient_light_energy = 0.5
	var world := WorldEnvironment.new()
	world.environment = environment
	view.add_child(world)
	var camera := Camera3D.new()
	camera.fov = 40
	camera.near = 0.01
	view.add_child(camera)
	camera.look_at_from_position(Vector3(0.0, 0.22, 1.55), Vector3(0.0, 0.0, -0.3))
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-16, 70, 0)
	sun.light_energy = 1.6
	sun.directional_shadow_max_distance = 4.0
	sun.shadow_bias = 0.01
	sun.shadow_normal_bias = 0.5
	view.add_child(sun)

	for file in ["cobbles", "flat"]:
		var scene: Node = (load("res://%s.glb" % file) as PackedScene).instantiate()
		view.add_child(scene)
		var mesh: ArrayMesh = scene.find_children("*", "MeshInstance3D", true, false)[0].mesh
		var pictures: Array[Image] = []
		for shadows in [true, false]:
			sun.shadow_enabled = shadows
			var picture: Image = await _picture()
			picture.save_png("res://%s_%s.png" % [file, "shadows" if shadows else "noshadows"])
			pictures.push_back(picture)

		var tops: Array[float] = []
		for x in range(420, 860): # The far edge only: the sides slope down further out.
			for y in pictures[0].get_height():
				if not _is_sky(pictures[0].get_pixel(x, y)):
					tops.push_back(y)
					break
		var ground := 0
		var darker := 0
		for y in range(0, pictures[0].get_height(), 2):
			for x in range(0, pictures[0].get_width(), 2):
				if _is_sky(pictures[1].get_pixel(x, y)):
					continue
				ground += 1
				if pictures[1].get_pixel(x, y).get_luminance() - pictures[0].get_pixel(x, y).get_luminance() > 0.06:
					darker += 1
		print("DISPLACEMENT %s vg=%s triangles=%d silhouette=%d shadowed=%.3f" % [file, mesh.surface_has_virtual_geometry(0), mesh.surface_get_array_index_len(0) / 3, int(tops.max() - tops.min()), float(darker) / maxi(ground, 1)])
		scene.free()
	quit()
