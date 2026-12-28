extends Node3D
## The silhouette of an object in focus, against a blurred background, with depth of field on and off (board task
## 1179). The background is one flat colour, so blurring it changes nothing: every pixel depth of field changes is a
## fault. Before the fix the anti-aliased edge pixels were blurred by their averaged depth, the Circle shape (and the
## other half-size gathers) upsampled the object's own colour into the background in half-size blocks, and Forward
## Mobile read half a pixel off and blurred the object itself.
##
## Two things are counted. The object's own pixels, edges included, must not change. The background may carry a faint
## fringe from the gathers, which read between pixels: it must stay under MAX_HALO.
##
##   godot --path . [--rendering-method mobile] --resolution 640x360 -- --out=<dir>
##
## Prints "DOFEDGE <PASS|FAIL> <case> changed=<n> halo=<levels>" per case and "DOFEDGE DONE failures=<n>". Needs a real
## renderer (not --headless).

# A channel of an object pixel counts as changed past this many 8-bit levels.
const LEVELS := 6
const MAX_CHANGED := 8
const MAX_HALO := 32

var cam: Camera3D
var attrs: CameraAttributesPhysical
var out_dir := ""
var failures := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
	if not out_dir.is_empty():
		DirAccess.make_dir_recursive_absolute(out_dir)
	_build()
	_run()


func _flat(color: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.albedo_color = color
	return m


func _build() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	attrs = CameraAttributesPhysical.new()
	attrs.frustum_focal_length = 50.0
	attrs.frustum_focus_distance = 2.0
	attrs.frustum_near = 0.05
	attrs.frustum_far = 100.0
	attrs.exposure_aperture = 1.4
	cam = Camera3D.new()
	cam.attributes = attrs
	cam.current = true
	add_child(cam)

	# The background, 10 m away: far out of focus, and flat.
	var back := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(40, 30)
	back.mesh = quad
	back.material_override = _flat(Color(0.3, 0.32, 0.36))
	back.position = Vector3(0, 0, -10)
	add_child(back)

	# A flat 32-sided disc facing the camera, exactly in focus: every part of it has no blur.
	var disc := MeshInstance3D.new()
	var mesh := CylinderMesh.new()
	mesh.top_radius = 0.3
	mesh.bottom_radius = 0.3
	mesh.height = 0.001
	mesh.radial_segments = 64
	disc.mesh = mesh
	disc.material_override = _flat(Color(0.9, 0.6, 0.1))
	disc.rotation_degrees = Vector3(90, 0, 0)
	disc.position = Vector3(0, 0, -2)
	add_child(disc)


func _frames(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw


func _capture() -> Image:
	await _frames(4)
	return get_viewport().get_texture().get_image()


func _measure(mode: String) -> void:
	attrs.dof_physical_blur_size = true
	cam.attributes = null
	var off := await _capture()
	cam.attributes = attrs
	var on := await _capture()
	var back := off.get_pixel(0, 0)
	var changed := 0
	var halo := 0
	for y in off.get_height():
		for x in off.get_width():
			var a := off.get_pixel(x, y)
			var d := _levels(a, on.get_pixel(x, y))
			if _levels(a, back) <= 2:
				halo = maxi(halo, d)
			elif d > LEVELS:
				changed += 1
	var ok := changed <= MAX_CHANGED and halo <= MAX_HALO
	if not ok:
		failures += 1
	print("DOFEDGE %s %s changed=%d (max %d) halo=%d (max %d)" % ["PASS" if ok else "FAIL", mode, changed, MAX_CHANGED, halo, MAX_HALO])
	if not out_dir.is_empty():
		off.save_png("%s/%s_off.png" % [out_dir, mode])
		on.save_png("%s/%s.png" % [out_dir, mode])


func _levels(a: Color, b: Color) -> int:
	return roundi(255.0 * maxf(absf(a.r - b.r), maxf(absf(a.g - b.g), absf(a.b - b.b))))


func _run() -> void:
	await _frames(8)
	var shapes := {"box": RenderingServer.DOF_BOKEH_BOX, "hexagon": RenderingServer.DOF_BOKEH_HEXAGON, "circle": RenderingServer.DOF_BOKEH_CIRCLE}
	var qualities := {"low": RenderingServer.DOF_BLUR_QUALITY_LOW, "medium": RenderingServer.DOF_BLUR_QUALITY_MEDIUM, "high": RenderingServer.DOF_BLUR_QUALITY_HIGH}
	for msaa in [Viewport.MSAA_4X, Viewport.MSAA_DISABLED]:
		get_viewport().msaa_3d = msaa
		for shape: String in shapes:
			for quality: String in qualities:
				RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(shapes[shape])
				RenderingServer.camera_attributes_set_dof_blur_quality(qualities[quality], false)
				await _measure("%s_%s_%s" % [shape, quality, "msaa4" if msaa == Viewport.MSAA_4X else "noaa"])
	print("DOFEDGE DONE failures=%d" % failures)
	get_tree().quit(1 if failures > 0 else 0)
