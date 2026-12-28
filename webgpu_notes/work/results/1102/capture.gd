extends SceneTree
# Godot side of the depth of field and motion blur captures, from the same JSON the Unreal maps are built from.
# args: <data dir> <outdir> <dof|mb>
var data_dir := ""
var outdir := ""
var cam: Camera3D
var fan: Node3D
var shots: Dictionary

func _initialize() -> void:
	run.call_deferred()

func settle(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw

func save(name: String) -> void:
	root.get_texture().get_image().save_png(outdir.path_join(name + ".png"))

# Linear light, three half floats a pixel, for the accumulated references.
func save_raw(name: String) -> void:
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBH)
	var f := FileAccess.open(outdir.path_join(name + ".half"), FileAccess.WRITE)
	f.store_buffer(img.get_data())
	f.close()

func build(scene: String) -> void:
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(data_dir.path_join(scene + ".json")))
	var cube := BoxMesh.new()
	var sphere := SphereMesh.new()
	sphere.radius = 0.5
	sphere.height = 1.0
	var meshes := {cube = cube, sphere = sphere}
	var mats := {}
	for k: String in data.mats:
		var c: Array = data.mats[k]
		var m := StandardMaterial3D.new()
		m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		# Colours in the file are linear; albedo_color is read as sRGB. Above 1 goes through emission-free overbright.
		var hi: float = max(c[0], c[1], c[2], 1.0)
		m.albedo_color = Color(c[0] / hi, c[1] / hi, c[2] / hi).linear_to_srgb()
		if hi > 1.0:
			var sh := Shader.new()
			sh.code = "shader_type spatial;\nrender_mode unshaded;\nuniform vec3 c;\nvoid fragment() { ALBEDO = c; }\n"
			var sm := ShaderMaterial.new()
			sm.shader = sh
			sm.set_shader_parameter("c", Vector3(c[0], c[1], c[2]))
			mats[k] = sm
		else:
			mats[k] = m
	var world := Node3D.new()
	root.add_child(world)
	fan = Node3D.new()
	var centre: Array = shots.fan_centre
	fan.position = Vector3(centre[0], centre[1], centre[2])
	world.add_child(fan)
	for o: Dictionary in data.objects:
		var mi := MeshInstance3D.new()
		mi.mesh = meshes[o.mesh]
		mi.material_override = mats[o.mat]
		var b: Array = o.basis
		var basis := Basis(Vector3(b[0][0], b[0][1], b[0][2]), Vector3(b[1][0], b[1][1], b[1][2]), Vector3(b[2][0], b[2][1], b[2][2]))
		var t := Transform3D(basis, Vector3(o.pos[0], o.pos[1], o.pos[2]))
		if o.group == "fan":
			t.origin -= fan.position
			fan.add_child(mi)
		else:
			world.add_child(mi)
		mi.transform = t
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	cam = Camera3D.new()
	cam.fov = rad_to_deg(2.0 * atan(12.0 / 50.0))
	cam.near = 0.05
	cam.far = 100.0
	world.add_child(cam)
	cam.make_current()

func dof() -> void:
	root.msaa_3d = Viewport.MSAA_4X
	var attr := CameraAttributesPhysical.new()
	attr.frustum_focal_length = 50.0
	attr.frustum_focus_distance = 2.0
	attr.frustum_near = 0.05
	attr.frustum_far = 100.0
	cam.attributes = attr
	print("FOV ", cam.fov, " ", cam.get_camera_projection().get_fov())
	var rid := cam.attributes.get_rid()
	for n: float in [1.4, 4.0]:
		attr.exposure_aperture = n
		var tag := "f%d" % int(n * 10)
		for v: Array in [["default", RenderingServer.DOF_BOKEH_HEXAGON, RenderingServer.DOF_BLUR_QUALITY_MEDIUM], ["circle_high", RenderingServer.DOF_BOKEH_CIRCLE, RenderingServer.DOF_BLUR_QUALITY_HIGH]]:
			RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(v[1])
			RenderingServer.camera_attributes_set_dof_blur_quality(v[2], false)
			attr.dof_physical_blur_size = true
			await settle(8)
			save("%s_%s" % [tag, v[0]])
			print("DONE ", tag, " ", v[0], " phys=", attr.dof_physical_blur_size)
	# The reference: what a thin lens sees, as the mean of pinhole views taken across the aperture.
	cam.attributes = null
	root.msaa_3d = Viewport.MSAA_DISABLED
	root.use_hdr_2d = true
	var near := 0.05
	var size := 2.0 * near * 12.0 / 50.0
	cam.projection = Camera3D.PROJECTION_FRUSTUM
	cam.size = size
	cam.near = near
	var SAMPLES := 4 if OS.has_environment("DRY") else 128
	for n: float in [1.4, 4.0]:
		var radius := 0.050 / (2.0 * n)
		for i in SAMPLES:
			var r := radius * sqrt((i + 0.5) / SAMPLES)
			var a := i * 2.399963229728653
			var l := Vector2(cos(a), sin(a)) * r
			var jit := Vector2(halton(i + 1, 2) - 0.5, halton(i + 1, 3) - 0.5) * (size / 1080.0)
			cam.position = Vector3(l.x, l.y, 0)
			# Keep the plane 2 m away fixed in the frame.
			cam.frustum_offset = -l * near / 2.0 + jit
			await settle(2)
			save_raw("ref_f%d_%03d" % [int(n * 10), i])
		print("DONE ref ", n)

func halton(i: int, b: int) -> float:
	var f := 1.0
	var r := 0.0
	while i > 0:
		f /= b
		r += f * (i % b)
		i /= b
	return r

func pose(s: Dictionary, f: float) -> void:
	var c: Array = s.cam[0]
	var yaw: float = c[4]
	var spin: float = s.spin[0]
	var n: int = s.cam.size()
	var i := clampi(floori(f), 0, n - 2)
	var w := f - i
	yaw = lerpf(s.cam[i][4], s.cam[i + 1][4], w)
	spin = lerpf(s.spin[i], s.spin[i + 1], w)
	cam.rotation_degrees = Vector3(c[3], yaw, 0)
	fan.rotation_degrees = Vector3(0, 0, spin)

func mb() -> void:
	root.msaa_3d = Viewport.MSAA_4X
	var attr := CameraAttributesPhysical.new()
	attr.frustum_focal_length = 50.0
	attr.frustum_focus_distance = 4.0
	attr.auto_exposure_enabled = false
	attr.exposure_shutter_speed = 60.0
	attr.motion_blur_enabled = true
	cam.attributes = attr
	RenderingServer.camera_attributes_set_dof_blur_quality(RenderingServer.DOF_BLUR_QUALITY_MEDIUM, false)
	for quality: String in ["default", "high"]:
		RenderingServer.camera_attributes_set_motion_blur_quality(RenderingServer.CAMERA_ATTRIBUTES_MOTION_BLUR_QUALITY_MEDIUM if quality == "default" else RenderingServer.CAMERA_ATTRIBUTES_MOTION_BLUR_QUALITY_HIGH)
		for name: String in ["fan", "pan"]:
			var s: Dictionary = shots[name]
			pose(s, 0)
			await settle(10)
			for f in (31 if OS.has_environment("DRY") else s.cam.size()):
				pose(s, f)
				await RenderingServer.frame_post_draw
				if quality == "default" or f == 30:
					save("%s_%s_%02d" % [name, quality, f])
			print("DONE ", name, " ", quality)
	# The reference: the mean of 64 sharp frames spread over the 1/60 s the shutter is open, centred on the frame.
	cam.attributes = null
	root.msaa_3d = Viewport.MSAA_4X
	root.use_hdr_2d = true
	for name: String in ["fan", "pan"]:
		for j in (2 if OS.has_environment("DRY") else 64):
			pose(shots[name], 30.0 + (j + 0.5) / 64.0 - 0.5)
			await settle(2)
			save_raw("ref_%s_%03d" % [name, j])
		print("DONE ref ", name)

func run() -> void:
	var args := OS.get_cmdline_user_args()
	data_dir = args[0]
	outdir = args[1]
	DirAccess.make_dir_recursive_absolute(outdir)
	shots = JSON.parse_string(FileAccess.get_file_as_string(data_dir.path_join("shots.json")))
	build("dof" if args[2] == "dof" else "mb")
	await settle(20)
	print("ADAPTER ", RenderingServer.get_video_adapter_name(), " size ", root.size)
	if args[2] == "dof":
		await dof()
	else:
		await mb()
	quit()
