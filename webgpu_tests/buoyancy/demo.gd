extends SceneTree
# A rendered demo of the buoyancy system for the hand-off videos (native Vulkan Forward+, a window or Xvfb):
#   SHOT=boat    a motor boat running over a choppy sea, orbit camera
#   SHOT=turn    the same boat with full rudder, camera high above
#   SHOT=debris  crates and barrels dropped into the sea, a heavy ball as well
#   SHOT=boat_low, debris_low   the same, from just above the waves so the waterline on each hull is in view
#   DURATION=<s>  shortens a shot
#   MARKERS=1    small yellow beads at the height WaterSurface3D.get_height_at() gives, round the boat and beside each
#                piece of debris: they should sit on the drawn surface, which is how the bodies feel the sea
#   SHOT=under   a camera that dives through the surface, sinks, looks around and comes up to the waterline
# Run with --write-movie <file.avi> --fixed-fps 30 --resolution 1280x720 (see demo.sh). The hull of the boat is its
# own simulation hull: ten triangles.
const C = preload("res://common.gd")

var shot := OS.get_environment("SHOT")
var t := float(OS.get_environment("T0")) if OS.has_environment("T0") else 0.0
var duration := 16.0
var cam: Camera3D
var sea: WaterSurface3D
var boat: RigidBody3D
var ship: ShipPropulsion3D
var smooth_target := Vector3.ZERO
var seed_rng := RandomNumberGenerator.new()
var markers: Array = []
var marker_bodies: Array = []
var markers_on := OS.get_environment("MARKERS") == "1"


func _initialize() -> void:
	seed_rng.seed = 7
	_environment()
	sea = WaterSurface3D.new()
	sea.name = "Sea"
	sea.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
	sea.wave_height = 0.9
	# The ground capture sees layer 1 only, so boats and debris (layer 2) leave no bump in the sea floor that would
	# flatten the waves around them and raise a shore wave next to them.
	sea.shore_capture_mask = 1
	if OS.has_environment("NOSHORE"):
		sea.shore_waves = 0.0
	sea.shallow_color = Color(0.12, 0.55, 0.55)
	root.add_child(sea)
	cam = Camera3D.new()
	cam.fov = 62.0
	cam.far = 4000.0
	root.add_child(cam)
	match shot:
		"boat":
			duration = 20.0
			_boat(false)
		"turn":
			duration = 22.0
			_boat(true)
		"boat_low":
			duration = 20.0
			_boat(false)
		"sea":
			duration = 8.0
		"debris", "debris_low":
			duration = 16.0
			_debris()
		"under":
			duration = 22.0
			_under()
		_:
			duration = 4.0
			_boat(false)


func _make_marker() -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.layers = 2 # Not layer 1, the ground capture's: a floating thing is not the sea floor.
	var sm := SphereMesh.new()
	sm.radius = 0.09
	sm.height = 0.18
	m.mesh = sm
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = Color(1.0, 0.9, 0.0)
	m.material_override = mat
	m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(m)
	return m


func _update_markers() -> void:
	if not markers_on:
		return
	if markers.is_empty():
		if boat:
			for i in 28:
				markers.append(_make_marker())
		else:
			for b in root.get_children():
				if b is RigidBody3D:
					marker_bodies.append(b)
					markers.append(_make_marker())
	if boat:
		var xf := boat.global_transform
		for i in markers.size():
			var a := TAU * float(i) / float(markers.size())
			var p := xf * Vector3(sin(a) * 2.2, 0.0, cos(a) * 5.6)
			markers[i].global_position = Vector3(p.x, sea.get_height_at(p), p.z)
	else:
		for i in markers.size():
			var p: Vector3 = marker_bodies[i].global_position + Vector3(0.9, 0, 0)
			markers[i].global_position = Vector3(p.x, sea.get_height_at(p), p.z)


func _low_orbit(target: Vector3, radius: float, angle: float) -> void:
	smooth_target = smooth_target.lerp(target, 0.08) if t > 0.1 else target
	var xz := Vector2(smooth_target.x, smooth_target.z) + Vector2(cos(angle), sin(angle)) * radius
	cam.global_position = Vector3(xz.x, sea.get_height_at(Vector3(xz.x, 0, xz.y)) + 1.1, xz.y)
	cam.look_at(smooth_target + Vector3(0, 0.3, 0), Vector3.UP)


func _environment() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	var sm := ProceduralSkyMaterial.new()
	sm.sky_top_color = Color(0.25, 0.45, 0.8)
	sm.sky_horizon_color = Color(0.7, 0.8, 0.9)
	sm.ground_horizon_color = Color(0.7, 0.8, 0.9)
	sm.sun_angle_max = 25.0
	sky.sky_material = sm
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.fog_enabled = true
	env.fog_light_color = Color(0.68, 0.78, 0.9)
	env.fog_density = 0.0004
	var we := WorldEnvironment.new()
	we.environment = env
	root.add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-38, -35, 0)
	sun.light_energy = 1.4
	sun.shadow_enabled = true
	root.add_child(sun)


# A closed low polygon boat hull (length 9.4 m, beam 2.9 m) as a mesh: the same ten odd triangles simulate and draw.
func _hull_mesh() -> ArrayMesh:
	var dl := [Vector3(-1.2, 0.6, 4.0), Vector3(-1.45, 0.6, 0.5), Vector3(-1.0, 0.6, -2.5)]
	var dr := []
	var kl := [Vector3(-1.0, -0.6, 4.0), Vector3(-0.95, -0.6, 0.5), Vector3(-0.5, -0.6, -2.5)]
	var kr := []
	for v in dl:
		dr.append(Vector3(-v.x, v.y, v.z))
	for v in kl:
		kr.append(Vector3(-v.x, v.y, v.z))
	var stem_top := Vector3(0, 0.75, -4.6)
	var stem_keel := Vector3(0, -0.55, -3.6)
	var faces: Array = []
	faces.append([dl[0], dr[0], kr[0], kl[0]])
	for i in 2:
		faces.append([dl[i], dr[i], dr[i + 1], dl[i + 1]])
		faces.append([dl[i], dl[i + 1], kl[i + 1], kl[i]])
		faces.append([dr[i], dr[i + 1], kr[i + 1], kr[i]])
		faces.append([kl[i], kr[i], kr[i + 1], kl[i + 1]])
	faces.append([dl[2], dr[2], stem_top])
	faces.append([dl[2], stem_top, stem_keel, kl[2]])
	faces.append([dr[2], stem_top, stem_keel, kr[2]])
	faces.append([kl[2], kr[2], stem_keel])
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for f in faces:
		var c := Vector3.ZERO
		for p in f:
			c += p
		c /= f.size()
		var n: Vector3 = (f[1] - f[0]).cross(f[2] - f[0])
		var order: Array = range(f.size())
		if n.dot(c) < 0.0:
			order.reverse()
		# Godot draws clockwise faces: fan the polygon the other way round.
		var pts: Array = []
		for k in order:
			pts.append(f[k])
		pts.reverse()
		for k in range(1, pts.size() - 1):
			st.add_vertex(pts[0])
			st.add_vertex(pts[k])
			st.add_vertex(pts[k + 1])
	st.generate_normals()
	return st.commit()


func _boat(turning: bool) -> void:
	var hull := _hull_mesh()
	boat = RigidBody3D.new()
	boat.name = "Boat"
	boat.can_sleep = false
	boat.position = Vector3(0, 0.3, 0)
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(2.8, 1.2, 9.0)
	shape.shape = box
	boat.add_child(shape)
	var mi := MeshInstance3D.new()
	mi.layers = 2 # Not layer 1, the ground capture's: a floating thing is not the sea floor.
	mi.mesh = hull
	var hm := StandardMaterial3D.new()
	hm.albedo_color = Color(0.75, 0.12, 0.1)
	hm.roughness = 0.35
	mi.material_override = hm
	boat.add_child(mi)
	# Cabin and windscreen: looks only.
	var cabin := MeshInstance3D.new()
	cabin.layers = 2 # Not layer 1, the ground capture's: a floating thing is not the sea floor.
	var cm := BoxMesh.new()
	cm.size = Vector3(1.9, 0.9, 2.6)
	cabin.mesh = cm
	cabin.position = Vector3(0, 1.05, 0.9)
	var cmat := StandardMaterial3D.new()
	cmat.albedo_color = Color(0.15, 0.35, 0.6)
	cmat.roughness = 0.4
	cabin.material_override = cmat
	boat.add_child(cabin)
	var buoy := Buoyancy3D.new()
	buoy.mode = Buoyancy3D.MODE_HULL
	buoy.hull_mesh = hull
	boat.add_child(buoy)
	root.add_child(boat)
	boat.mass = buoy.get_total_volume() * 1025.0 * 0.5
	ship = ShipPropulsion3D.new()
	ship.position = Vector3(0, -0.7, 3.6)
	ship.rudder_offset = Vector3(0, 0, 0.6)
	ship.rudder_area = 0.5
	ship.max_thrust = boat.mass * 0.9
	ship.free_speed = 16.0
	boat.add_child(ship)
	ship.throttle = 1.0
	_scatter_debris(6, Vector3(0, 0, -60), 30.0)


func _barrel(pos: Vector3, density: float, volume_grid: Vector3i) -> RigidBody3D:
	var body := RigidBody3D.new()
	body.can_sleep = false
	var cs := CollisionShape3D.new()
	var sh := CylinderShape3D.new()
	sh.radius = 0.32
	sh.height = 0.9
	cs.shape = sh
	body.add_child(cs)
	var mi := MeshInstance3D.new()
	mi.layers = 2 # Not layer 1, the ground capture's: a floating thing is not the sea floor.
	var m := CylinderMesh.new()
	m.top_radius = 0.32
	m.bottom_radius = 0.32
	m.height = 0.9
	mi.mesh = m
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.75, 0.2, 0.12) if seed_rng.randf() < 0.5 else Color(0.2, 0.3, 0.7)
	mat.roughness = 0.5
	mi.material_override = mat
	body.add_child(mi)
	var b := Buoyancy3D.new()
	b.mode = Buoyancy3D.MODE_VOLUME
	b.volume_size = Vector3(0.64, 0.9, 0.64)
	b.volume_resolution = volume_grid
	b.linear_drag = 3.0
	body.add_child(b)
	body.mass = PI * 0.32 * 0.32 * 0.9 * density
	body.position = pos
	body.rotation = Vector3(seed_rng.randf() * 3.0, 0, seed_rng.randf() * 3.0)
	root.add_child(body)
	return body


func _crate(pos: Vector3, size: float, density: float) -> RigidBody3D:
	var body := RigidBody3D.new()
	body.can_sleep = false
	var cs := CollisionShape3D.new()
	var sh := BoxShape3D.new()
	sh.size = Vector3.ONE * size
	cs.shape = sh
	body.add_child(cs)
	var mi := MeshInstance3D.new()
	mi.layers = 2 # Not layer 1, the ground capture's: a floating thing is not the sea floor.
	var m := BoxMesh.new()
	m.size = Vector3.ONE * size
	mi.mesh = m
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.55, 0.38, 0.2)
	mat.roughness = 0.8
	mi.material_override = mat
	body.add_child(mi)
	var b := Buoyancy3D.new()
	b.mode = Buoyancy3D.MODE_VOLUME
	b.volume_size = Vector3.ONE * size
	b.volume_resolution = Vector3i(3, 3, 3)
	b.linear_drag = 3.0
	body.add_child(b)
	body.mass = size * size * size * density
	body.position = pos
	body.rotation = Vector3(seed_rng.randf() * 2.0, seed_rng.randf() * 3.0, 0)
	root.add_child(body)
	return body


func _scatter_debris(count: int, centre: Vector3, spread: float) -> void:
	for i in count:
		var p := centre + Vector3(seed_rng.randf_range(-spread, spread), 1.5, seed_rng.randf_range(-spread, spread))
		if i % 2 == 0:
			_barrel(p, seed_rng.randf_range(250.0, 600.0), Vector3i(2, 3, 2))
		else:
			_crate(p, seed_rng.randf_range(0.7, 1.1), seed_rng.randf_range(250.0, 600.0))


func _debris() -> void:
	for i in 14:
		var p := Vector3(seed_rng.randf_range(-6, 6), seed_rng.randf_range(2.0, 7.0), seed_rng.randf_range(-6, 6))
		if i % 2 == 0:
			_barrel(p, seed_rng.randf_range(250.0, 650.0), Vector3i(2, 3, 2))
		else:
			_crate(p, seed_rng.randf_range(0.6, 1.2), seed_rng.randf_range(250.0, 700.0))
	# A heavy ball that goes in deep and comes back up.
	var ball := RigidBody3D.new()
	ball.can_sleep = false
	var cs := CollisionShape3D.new()
	var sh := SphereShape3D.new()
	sh.radius = 0.8
	cs.shape = sh
	ball.add_child(cs)
	var mi := MeshInstance3D.new()
	mi.layers = 2 # Not layer 1, the ground capture's: a floating thing is not the sea floor.
	var m := SphereMesh.new()
	m.radius = 0.8
	m.height = 1.6
	mi.mesh = m
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.9, 0.75, 0.1)
	mi.material_override = mat
	ball.add_child(mi)
	var b := Buoyancy3D.new()
	b.mode = Buoyancy3D.MODE_HULL
	b.hull_mesh = m
	ball.add_child(b)
	ball.mass = 4.0 / 3.0 * PI * 0.512 * 600.0
	ball.position = Vector3(0, 11, 0)
	root.add_child(ball)


func _under() -> void:
	# A sea floor of sand and rocks 14 m down, and a hull floating above it.
	var floor_mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(600, 600)
	floor_mi.mesh = pm
	floor_mi.position = Vector3(0, -14, 0)
	var noise := FastNoiseLite.new()
	noise.frequency = 0.05
	var nt := NoiseTexture2D.new()
	nt.noise = noise
	nt.width = 512
	nt.height = 512
	nt.seamless = true
	var fmat := StandardMaterial3D.new()
	fmat.albedo_color = Color(0.85, 0.78, 0.6)
	fmat.albedo_texture = nt
	fmat.uv1_scale = Vector3(40, 40, 1)
	fmat.roughness = 0.95
	floor_mi.material_override = fmat
	root.add_child(floor_mi)
	for i in 40:
		var rock := MeshInstance3D.new()
		var sm := SphereMesh.new()
		sm.radius = seed_rng.randf_range(0.6, 2.2)
		sm.height = sm.radius * seed_rng.randf_range(1.0, 1.6)
		rock.mesh = sm
		rock.position = Vector3(seed_rng.randf_range(-40, 40), -14 + sm.height * 0.2, seed_rng.randf_range(-45, 15))
		var rmat := StandardMaterial3D.new()
		rmat.albedo_color = Color(0.35, 0.37, 0.4)
		rmat.roughness = 0.9
		rock.material_override = rmat
		root.add_child(rock)
	_boat(false)
	ship.throttle = 0.0
	boat.position = Vector3(0, 0.3, -22)
	# A few barrels near the camera's dive, to give the eye something at the surface.
	for i in 6:
		_barrel(Vector3(seed_rng.randf_range(-4, 4), 1, seed_rng.randf_range(-12, -6)), 400.0, Vector3i(2, 3, 2))


func _process(delta: float) -> bool:
	if OS.has_environment("DURATION"):
		duration = float(OS.get_environment("DURATION"))
	t += delta
	match shot:
		"boat":
			if ship:
				ship.rudder = 0.0
			_orbit(boat.global_position, 15.0 + 2.0 * sin(t * 0.3), 8.5, t * 0.12 + 2.2)
		"turn":
			ship.rudder = 0.4 if fmod(t, 18.0) < 9.0 else -0.4
			var head := boat.global_position
			cam.global_position = cam.global_position.lerp(head + Vector3(8, 24, 10), 0.05) if t > 0.1 else head + Vector3(8, 24, 10)
			cam.look_at(head + Vector3(0, 0, 0), Vector3.UP)
		"debris":
			_orbit(Vector3(0, 0, 0), 15.0, 5.0, t * 0.18)
		"boat_low":
			ship.rudder = 0.0
			_low_orbit(boat.global_position, 14.0, t * 0.1 + 2.0)
		"debris_low":
			_low_orbit(Vector3(0, 0, 0), 11.0, t * 0.12)
		"sea":
			_low_orbit(Vector3(0, 0, 0), 11.0, t * 0.12)
		"under":
			_under_camera()
		_:
			_orbit(boat.global_position, 17.0, 4.5, t * 0.2)
	_update_markers()
	return t >= duration


func _orbit(target: Vector3, radius: float, height: float, angle: float) -> void:
	smooth_target = smooth_target.lerp(target, 0.08) if t > 0.1 else target
	cam.global_position = smooth_target + Vector3(cos(angle) * radius, height, sin(angle) * radius)
	cam.look_at(smooth_target + Vector3(0, 0.5, 0), Vector3.UP)


# 0..4 s above the surface looking down at it, 4..8 s the plunge, 8..14 s drifting under it looking around, 14..22 s
# rising to the waterline and holding there with the surface across the middle of the screen.
func _under_camera() -> void:
	var y := 0.0
	var pitch := 0.0
	var yaw := t * 0.05
	if t < 4.0:
		y = lerpf(5.0, 2.5, t / 4.0)
		pitch = -0.45
	elif t < 8.0:
		var k := smoothstep(0.0, 1.0, (t - 4.0) / 4.0)
		y = lerpf(2.5, -5.5, k)
		pitch = lerpf(-0.45, -0.1, k)
	elif t < 14.0:
		var k2 := (t - 8.0) / 6.0
		y = -5.5 + 1.0 * sin(k2 * 3.0)
		pitch = -0.1 + 0.35 * smoothstep(0.0, 1.0, k2) - 0.2 * smoothstep(0.5, 1.0, k2)
		yaw += k2 * 1.0
	else:
		var k3 := smoothstep(0.0, 1.0, (t - 14.0) / 5.0)
		y = lerpf(-4.5, -0.15, k3)
		pitch = lerpf(0.1, 0.0, k3)
		yaw += 1.0
	# Follow the water's height a little, so the waterline split stays where the camera is.
	var cx := sin(t * 0.1) * 3.0
	var cz := -4.0 + cos(t * 0.08) * 2.0
	if t > 14.0:
		# Ride the waves with the waterline across the lens: a little under, a little over, as the swell passes.
		var k4 := smoothstep(0.0, 1.0, (t - 14.0) / 5.0)
		y = lerpf(y, sea.get_height_at(Vector3(cx, 0, cz)) - 0.03 + 0.07 * sin(t * 1.9), k4)
	if OS.has_environment("CAMY"):
		y = sea.get_height_at(Vector3(cx, 0, cz)) + float(OS.get_environment("CAMY"))
	cam.global_position = Vector3(cx, y, cz)
	cam.rotation = Vector3(pitch, yaw, 0)
