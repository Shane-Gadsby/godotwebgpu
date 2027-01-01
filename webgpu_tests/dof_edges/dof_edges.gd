extends Node3D
## The silhouette of an object in focus, against a blurred background, with depth of field on and off (board task
## 1179). The background is one flat colour, so blurring it changes nothing: every pixel depth of field changes is a
## fault. Before the fix the anti-aliased edge pixels were blurred by their averaged depth, the Circle shape (and the
## other half-size gathers) upsampled the object's own colour into the background in half-size blocks, and Forward
## Mobile read half a pixel off and blurred the object itself. Compatibility had the same kind of faults (1183).
##
## Two things are counted. The object's own pixels, edges included, must not change. The background may carry a faint
## fringe from the gathers, which read between pixels: it must stay under MAX_HALO.
##
##   godot --path . [--rendering-method mobile] --resolution 640x360 -- --out=<dir>
##
## Also, on Forward+, the bokeh of a physically-sized blur at the project's default shape and quality is round and
## solid (board task 1180): a bright point's blur is measured for holes and for corners, with the setting on (must pass)
## and off (the hexagon, which must not: the control).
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
	# Awaited, so the test reads real pixels on the web too, where get_image() cannot wait for the GPU.
	return await get_viewport().get_texture().get_image_awaitable()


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


# The blurred image of a bright point: the share of the disc that is lit, and how far its rim strays from a circle
# (the standard deviation of the way from its centroid to its rim over 72 directions, as a share of the mean). A lens
# gives 1 and 0; a hexagon's corners give about 0.06; gaps between samples leave holes.
func _bokeh_shape(img: Image) -> Vector2:
	var middle := Vector2i(img.get_width(), img.get_height()) / 2
	var peak := 0.0
	for y in range(middle.y - 40, middle.y + 40):
		for x in range(middle.x - 40, middle.x + 40):
			peak = maxf(peak, img.get_pixel(x, y).r)
	var threshold := peak * 0.5
	var lit: Array[Vector2] = []
	var center := Vector2.ZERO
	for y in range(middle.y - 60, middle.y + 60):
		for x in range(middle.x - 60, middle.x + 60):
			if img.get_pixel(x, y).r > threshold:
				lit.append(Vector2(x + 0.5, y + 0.5))
				center += lit[-1]
	center /= maxi(lit.size(), 1)
	var reaches: Array[float] = []
	var mean := 0.0
	for i in 72:
		var direction := Vector2.from_angle(TAU * i / 72.0)
		var last := 0.0
		for step in 120:
			if img.get_pixelv(Vector2i(center + direction * (step * 0.5))).r > threshold:
				last = step * 0.5
		reaches.append(last)
		mean += last / 72.0
	var variance := 0.0
	for r in reaches:
		variance += (r - mean) * (r - mean) / 72.0
	var inside := 0
	var filled := 0
	for y in range(middle.y - 60, middle.y + 60):
		for x in range(middle.x - 60, middle.x + 60):
			if Vector2(x + 0.5, y + 0.5).distance_to(center) < mean * 0.8:
				inside += 1
				filled += 1 if img.get_pixel(x, y).r > threshold else 0
	return Vector2(float(filled) / maxi(inside, 1), sqrt(variance) / maxf(mean, 1.0))


func _measure_round() -> void:
	for child in get_children():
		if child is MeshInstance3D:
			child.visible = false
	var point := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(0.08, 0.08)
	point.mesh = quad
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() { ALBEDO = vec3(12.0); }\n"
	var material := ShaderMaterial.new()
	material.shader = shader
	point.material_override = material
	point.position = Vector3(0, 0, -10)
	add_child(point)
	attrs.frustum_focal_length = 85.0
	cam.attributes = attrs
	get_viewport().msaa_3d = Viewport.MSAA_4X
	# The project's defaults, which this project does not override.
	RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(RenderingServer.DOF_BOKEH_HEXAGON)
	RenderingServer.camera_attributes_set_dof_blur_quality(RenderingServer.DOF_BLUR_QUALITY_LOW, false)
	for on in [true, false]:
		ProjectSettings.set_setting("rendering/camera/depth_of_field/depth_of_field_physical_round_bokeh", on)
		var img := await _capture()
		var shape := _bokeh_shape(img)
		var round_and_solid := shape.x >= 0.97 and shape.y <= 0.04
		var ok: bool = round_and_solid == on
		if not ok:
			failures += 1
		print("DOFEDGE %s bokeh_%s solid=%.2f off_circle=%.3f" % ["PASS" if ok else "FAIL", "round" if on else "off_control", shape.x, shape.y])
		if not out_dir.is_empty():
			img.save_png("%s/bokeh_%s.png" % [out_dir, "round" if on else "off"])


# A small bright object in front of the focus, its blur spreading over a background in focus: the gather must reach as far
# into the sharp pixels as into the object's own surroundings. The circle gather only goes as far as the blur sizes in
# the tiles (16 pixels square) around a pixel need (board task 1184), so the object sits just inside one tile's corner,
# and the blur has to show in the tiles next to it.
func _measure_spread() -> void:
	for child in get_children():
		if child is MeshInstance3D:
			child.visible = false
	var size := get_viewport().get_visible_rect().size
	# 2 pixels into the tile that starts right of and below the middle.
	var at := Vector2((int(size.x) / 32) * 16 + 2, (int(size.y) / 32) * 16 + 2)
	var wall := MeshInstance3D.new()
	var back := QuadMesh.new()
	back.size = Vector2(4, 3)
	wall.mesh = back
	wall.material_override = _flat(Color(0.05, 0.05, 0.05))
	wall.position = Vector3(0, 0, -2)
	add_child(wall)
	var point := MeshInstance3D.new()
	var quad := QuadMesh.new()
	attrs.frustum_focal_length = 85.0
	cam.attributes = attrs
	await _frames(2)
	# The size of a pixel 0.7 m away.
	var pixel := 2.0 * 0.7 / (size.y * cam.get_camera_projection().y.y)
	quad.size = Vector2.ONE * pixel * 4.0
	point.mesh = quad
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() { ALBEDO = vec3(40.0); }\n"
	var material := ShaderMaterial.new()
	material.shader = shader
	point.material_override = material
	point.position = Vector3((at.x - size.x * 0.5) * pixel, -(at.y - size.y * 0.5) * pixel, -0.7)
	add_child(point)
	RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(RenderingServer.DOF_BOKEH_CIRCLE)
	RenderingServer.camera_attributes_set_dof_blur_quality(RenderingServer.DOF_BLUR_QUALITY_MEDIUM, false)
	var img := await _capture()
	var base := img.get_pixel(8, 8).r
	# How far the light reaches from the object's middle: left, right, up and down.
	var reach: Array[int] = []
	for direction: Vector2i in [Vector2i.LEFT, Vector2i.RIGHT, Vector2i.UP, Vector2i.DOWN]:
		var last := 0
		for step in 60:
			if img.get_pixelv(Vector2i(at) + direction * step).r > base + 0.04:
				last = step
		reach.append(last)
	var ok: bool = reach.min() >= 7 and reach.min() >= reach.max() * 0.7
	if not ok:
		failures += 1
	print("DOFEDGE %s near_spread left=%d right=%d up=%d down=%d" % ["PASS" if ok else "FAIL", reach[0], reach[1], reach[2], reach[3]])
	if not out_dir.is_empty():
		img.save_png("%s/near_spread.png" % out_dir)
	wall.queue_free()
	point.queue_free()


# The light of a small bright point blurred less than what is behind it: a lens spreads it over its own disc and loses
# none. The gather averaged it over the background's larger disc, and most of it went missing (board task 1185). The
# control: a flat gray floor running away from the camera, blurred more the farther it goes, keeps its color.
func _measure_energy() -> void:
	for child in get_children():
		if child is MeshInstance3D:
			child.visible = false
	var view := get_viewport()
	view.use_hdr_2d = true
	attrs.frustum_focal_length = 50.0
	RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(RenderingServer.DOF_BOKEH_CIRCLE)
	RenderingServer.camera_attributes_set_dof_blur_quality(RenderingServer.DOF_BLUR_QUALITY_MEDIUM, false)
	var point := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(0.03, 0.03)
	point.mesh = quad
	var shader := Shader.new()
	# Compatibility decodes the frame's light with an approximation of sRGB that reads values above 1 too high, a bright
	# sharp point more than the faint light spread from it, so it is measured with a point within range.
	var level := 0.9 if RenderingServer.get_current_rendering_method() == "gl_compatibility" else 40.0
	shader.code = "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() { ALBEDO = vec3(%f); }\n" % level
	var material := ShaderMaterial.new()
	material.shader = shader
	point.material_override = material
	# 5 m away, before the sky, which blurs twice as far.
	point.position = Vector3(0, 0, -5)
	add_child(point)
	cam.attributes = null
	var sharp := _light(await _capture())
	cam.attributes = attrs
	var kept := _light(await _capture()) / maxf(sharp, 1e-6)
	var ok := kept >= 0.85 and kept <= 1.1
	if not ok:
		failures += 1
	print("DOFEDGE %s point_light kept=%.3f (0.85 to 1.1)" % ["PASS" if ok else "FAIL", kept])
	point.queue_free()

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(80, 80)
	ground.mesh = plane
	ground.material_override = _flat(Color(0.5, 0.5, 0.5))
	ground.position = Vector3(0, -0.5, -40)
	add_child(ground)
	cam.attributes = null
	var off := await _capture()
	cam.attributes = attrs
	var on := await _capture()
	# The rows of the floor well below the horizon: flat gray, sharp or blurred.
	var worst := 0.0
	for y in range(off.get_height() * 3 / 4, off.get_height()):
		for x in off.get_width():
			worst = maxf(worst, absf(on.get_pixel(x, y).r - off.get_pixel(x, y).r))
	ok = worst < 0.002
	if not ok:
		failures += 1
	print("DOFEDGE %s flat_floor worst=%.4f (max 0.002)" % ["PASS" if ok else "FAIL", worst])
	ground.queue_free()
	view.use_hdr_2d = false


# The linear light above the background in the middle of the picture.
func _light(img: Image) -> float:
	var middle := Vector2i(img.get_width(), img.get_height()) / 2
	var background := img.get_pixel(8, 8).r
	var sum := 0.0
	for y in range(middle.y - 30, middle.y + 30):
		for x in range(middle.x - 30, middle.x + 30):
			sum += img.get_pixel(x, y).r - background
	return sum


func _run() -> void:
	await _frames(8)
	var shapes := {"box": RenderingServer.DOF_BOKEH_BOX, "hexagon": RenderingServer.DOF_BOKEH_HEXAGON, "circle": RenderingServer.DOF_BOKEH_CIRCLE}
	var qualities := {"low": RenderingServer.DOF_BLUR_QUALITY_LOW, "medium": RenderingServer.DOF_BLUR_QUALITY_MEDIUM, "high": RenderingServer.DOF_BLUR_QUALITY_HIGH}
	# Compatibility gathers Very Low with its own sample count (box and hexagon at half size, as Low and Medium).
	if RenderingServer.get_current_rendering_method() == "gl_compatibility":
		qualities["very_low"] = RenderingServer.DOF_BLUR_QUALITY_VERY_LOW
	print("DOFEDGE adapter=%s" % RenderingServer.get_video_adapter_name())
	for msaa in [Viewport.MSAA_4X, Viewport.MSAA_DISABLED]:
		get_viewport().msaa_3d = msaa
		for shape: String in shapes:
			for quality: String in qualities:
				RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(shapes[shape])
				RenderingServer.camera_attributes_set_dof_blur_quality(qualities[quality], false)
				await _measure("%s_%s_%s" % [shape, quality, "msaa4" if msaa == Viewport.MSAA_4X else "noaa"])
	get_viewport().msaa_3d = Viewport.MSAA_DISABLED
	await _measure_spread()
	await _measure_energy()
	if RenderingServer.get_current_rendering_method() == "forward_plus":
		await _measure_round()
	print("DOFEDGE DONE failures=%d" % failures)
	get_tree().quit(1 if failures > 0 else 0)
