extends SceneTree
# A row of identical spheres under a uniform sky and one directional light. An orthographic camera sees every one of them
# along the same axis, so all must shade the same, wherever on screen they are (task 1112). Then the same scene under a
# perspective camera, saved for comparing one build against another (--out <dir>).

const SIZE := Vector2i(1000, 200)
const SPHERES := 5
const CROP := 170

var failures := 0
var out_dir := ""


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	for i in args.size():
		if args[i] == "--out" and i + 1 < args.size():
			out_dir = args[i + 1]
	_run.call_deferred()


func _material(kind: String) -> Material:
	if kind == "lit" or kind == "vertex":
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.35, 0.2, 0.15)
		material.roughness = 0.25
		material.rim_enabled = true
		material.rim = 0.6
		if kind == "vertex":
			material.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX
		return material
	var shader := Shader.new()
	if kind == "view":
		shader.code = "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() {\n\tALBEDO = VIEW * 0.5 + 0.5;\n}\n"
	else:
		# Writing LIGHT_VERTEX has the view vector worked out again.
		shader.code = "shader_type spatial;\nrender_mode ambient_light_disabled;\nvoid fragment() {\n\tLIGHT_VERTEX = VERTEX;\n\tALBEDO = vec3(1.0);\n\tSPECULAR = 0.0;\n}\nvoid light() {\n\tDIFFUSE_LIGHT = VIEW * 0.5 + 0.5;\n}\n"
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _scene(kind: String, orthographic: bool) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)

	var sky_shader := Shader.new()
	sky_shader.code = "shader_type sky;\nvoid sky() {\n\tCOLOR = vec3(0.55);\n}\n"
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	viewport.add_child(world_environment)

	var light := DirectionalLight3D.new()
	light.rotation = Vector3(-0.6, 0.5, 0.0)
	viewport.add_child(light)

	var camera := Camera3D.new()
	camera.position = Vector3(0.0, 0.0, 6.0)
	if orthographic:
		camera.projection = Camera3D.PROJECTION_ORTHOGONAL
		camera.size = 2.0 # 100 pixels a unit, so that every sphere falls on the pixels the same way.
	else:
		camera.fov = 20.0
	viewport.add_child(camera)

	var mesh := SphereMesh.new()
	mesh.radius = 0.8
	mesh.height = 1.6
	mesh.radial_segments = 64
	mesh.rings = 32
	var material := _material(kind)
	for i in SPHERES:
		var sphere := MeshInstance3D.new()
		sphere.mesh = mesh
		sphere.material_override = material
		sphere.position = Vector3((i - SPHERES / 2) * 2.0, 0.0, 0.0)
		viewport.add_child(sphere)
	return viewport


func _capture(viewport: SubViewport) -> Image:
	for i in 12:
		await process_frame
	await RenderingServer.frame_post_draw
	return viewport.get_texture().get_image()


func _crop(image: Image, index: int) -> Image:
	return image.get_region(Rect2i(Vector2i(100 + index * 200 - CROP / 2, 100 - CROP / 2), Vector2i(CROP, CROP)))


func _run() -> void:
	print("adapter ", RenderingServer.get_video_adapter_name(), " ", RenderingServer.get_current_rendering_method())
	for kind in ["lit", "vertex", "view", "light_vertex"]:
		var viewport := _scene(kind, true)
		var image := await _capture(viewport)
		if out_dir:
			image.save_png(out_dir.path_join("ortho_%s.png" % kind))
		var centre := _crop(image, SPHERES / 2)
		# The sphere is there: a black picture must not pass.
		var drawn := centre.get_pixel(CROP / 2, CROP / 2).get_luminance() > 0.02
		var worst := 0.0
		for i in SPHERES:
			var other := _crop(image, i)
			for y in CROP:
				for x in CROP:
					var a := centre.get_pixel(x, y)
					var b := other.get_pixel(x, y)
					worst = maxf(worst, maxf(absf(a.r - b.r), maxf(absf(a.g - b.g), absf(a.b - b.b))))
		var passed := drawn and worst * 255.0 <= 3.0
		failures += 0 if passed else 1
		print("%s %s: drawn %s, largest difference between spheres %.1f/255" % ["PASS" if passed else "FAIL", kind, drawn, worst * 255.0])
		viewport.queue_free()

		if out_dir:
			viewport = _scene(kind, false)
			(await _capture(viewport)).save_png(out_dir.path_join("perspective_%s.png" % kind))
			viewport.queue_free()
	print("DONE failures=%d" % failures)
	quit()
