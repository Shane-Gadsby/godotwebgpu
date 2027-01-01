extends Node3D
# Task 1220: an area light's soft shadow drew a regular dot grid in its penumbra. A figure of capsules under camera-sim's
# three studio lights; three patches in soft shadow must be smooth at every soft quality.
# -- --out=<dir> [--q=2,3,4,5] [--view=neck,arm] [--tag=<name>] [--kind=area|omni|spot]

const MAX_GRAIN := 2.0 # The old filter: 3.6 to 5.5 in the worst patch of every quality. Now 0.7 to 1.3.
const PATCHES := { "neck": [Vector2i(530, 330), Vector2i(330, 585)], "arm": [Vector2i(620, 340)], "wide": [] }

var failures := 0


func mat() -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.75, 0.55, 0.45)
	m.roughness = 0.5
	return m


func part(mesh: PrimitiveMesh, at: Vector3, rot := Vector3.ZERO, sc := Vector3.ONE) -> void:
	var i := MeshInstance3D.new()
	mesh.material = mat()
	i.mesh = mesh
	i.position = at
	i.rotation_degrees = rot
	i.scale = sc
	add_child(i)


func capsule(r: float, h: float) -> CapsuleMesh:
	var c := CapsuleMesh.new()
	c.radius = r
	c.height = h
	c.radial_segments = 96
	c.rings = 32
	return c


func ball(r: float) -> SphereMesh:
	var s := SphereMesh.new()
	s.radius = r
	s.height = r * 2.0
	s.radial_segments = 96
	s.rings = 48
	return s


func light(kind: String, at: Vector3, to: Vector3, energy: float) -> void:
	var l: Light3D
	if kind == "omni":
		l = OmniLight3D.new()
		l.omni_range = 25.0
	elif kind == "spot":
		l = SpotLight3D.new()
		l.spot_range = 25.0
	else:
		l = AreaLight3D.new()
		l.area_size = Vector2(0.42, 0.42)
		l.area_range = 25.0
		l.area_attenuation = 2.0
	l.light_size = 0.42
	l.light_energy = energy
	l.shadow_enabled = true
	l.shadow_bias = 0.01
	l.shadow_normal_bias = 0.5
	l.shadow_blur = 3.0
	add_child(l)
	l.look_at_from_position(at, to)


func _ready() -> void:
	var a := {"q": "2,3,4,5", "view": "neck,arm", "out": ".", "tag": "x", "kind": "area"}
	for s in OS.get_cmdline_user_args():
		var kv := s.trim_prefix("--").split("=")
		a[kv[0]] = kv[1]
	print("adapter: ", RenderingServer.get_video_adapter_name())
	var e := WorldEnvironment.new()
	e.environment = Environment.new()
	e.environment.background_mode = Environment.BG_COLOR
	e.environment.background_color = Color(0.02, 0.02, 0.02)
	e.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	e.environment.ambient_light_color = Color(0.05, 0.05, 0.05)
	add_child(e)
	part(ball(0.11), Vector3(0, 1.62, 0), Vector3.ZERO, Vector3(0.85, 1.2, 1.0)) # head
	part(ball(0.02), Vector3(0, 1.61, 0.11)) # nose
	part(capsule(0.055, 0.3), Vector3(0, 1.45, -0.02)) # neck
	part(capsule(0.1, 0.5), Vector3(0, 1.27, -0.03), Vector3(0, 0, 90)) # shoulders
	part(capsule(0.15, 0.7), Vector3(0, 1.05, -0.02)) # torso
	part(capsule(0.045, 0.5), Vector3(0.24, 1.08, 0.0), Vector3(0, 0, 8)) # arms
	part(capsule(0.045, 0.5), Vector3(-0.24, 1.08, 0.0), Vector3(0, 0, -8))
	light(a.kind, Vector3(1.0, 2.2, 1.4), Vector3(0, 1.5, 0), 1.8)
	light(a.kind, Vector3(-1.4, 1.8, 1.3), Vector3(0, 1.5, 0), 0.6)
	light(a.kind, Vector3(-0.8, 2.2, -1.4), Vector3(0, 1.5, 0), 1.5)
	var c := Camera3D.new()
	add_child(c)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	for v in a.view.split(","):
		var at: Vector3 = {"neck": Vector3(0, 1.48, 0), "arm": Vector3(0.2, 1.15, 0), "wide": Vector3(0, 1.35, 0)}[v]
		c.fov = {"neck": 5.0, "arm": 6.0, "wide": 16.0}[v]
		c.look_at_from_position(Vector3(0.1, 1.55, 4.0), at)
		for q in a.q.split(","):
			RenderingServer.positional_soft_shadow_filter_set_quality(int(q))
			for i in 12:
				await get_tree().process_frame
			await RenderingServer.frame_post_draw
			var picture: Image = await get_viewport().get_texture().get_image_awaitable()
			if not OS.has_feature("web"):
				picture.save_png("%s/%s_%s_q%s.png" % [a.out, a.tag, v, q])
			for at_pixel: Vector2i in PATCHES[v]:
				var grain := roughness(picture, at_pixel)
				var ok := grain < MAX_GRAIN
				failures += int(not ok)
				print("%s quality %s, %s at %s: grain %.2f of 255 (at most %.1f)" % ["PASS" if ok else "FAIL", q, v, at_pixel, grain, MAX_GRAIN])
	print("DONE failures=%d" % failures)
	get_tree().quit(int(failures > 0))


# How far the pixels stray from the mean of the 9x9 around them: a dot grid shows, a smooth penumbra does not.


func roughness(p_picture: Image, p_at: Vector2i) -> float:
	var sum := 0.0
	var count := 0
	for y in range(p_at.y + 4, p_at.y + 86):
		for x in range(p_at.x + 4, p_at.x + 86):
			var mean := 0.0
			for dy in range(-4, 5):
				for dx in range(-4, 5):
					mean += grey(p_picture, x + dx, y + dy)
			sum += pow(grey(p_picture, x, y) - mean / 81.0, 2.0)
			count += 1
	return sqrt(sum / count)


func grey(p_picture: Image, p_x: int, p_y: int) -> float:
	var c := p_picture.get_pixel(p_x, p_y)
	return (c.r + c.g + c.b) * 85.0
