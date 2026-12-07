extends RefCounted
# Shared helpers of the buoyancy tests: a sea, boxes that float, one result line format.

static func engine() -> String:
	return str(ProjectSettings.get_setting("physics/3d/physics_engine", "DEFAULT"))


# BUOY_MUTATE breaks the setup on purpose ("scale", "rudder", "swim"), to show the checks can fail.
static func mutation() -> String:
	return OS.get_environment("BUOY_MUTATE")


static func make_water(root: Node, flat: bool, state: int = WaterSurface3D.SEA_STATE_CHOPPY) -> WaterSurface3D:
	var water := WaterSurface3D.new()
	water.name = "Sea"
	root.add_child(water)
	if flat:
		water.sea_state = WaterSurface3D.SEA_STATE_CUSTOM
		water.wave_height = 0.0
	else:
		water.sea_state = state
	return water


# A box body whose collision shape matches its size, so the engine derives the inertia of a solid box.
static func make_box(root: Node, size: Vector3, density: float, pos: Vector3, mode: int, water_path: NodePath = ^"") -> Array:
	var body := RigidBody3D.new()
	body.mass = density * size.x * size.y * size.z
	body.can_sleep = false
	body.position = pos
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	shape.shape = box
	body.add_child(shape)
	var buoy := Buoyancy3D.new()
	buoy.mode = mode
	buoy.water_path = water_path
	if mode == Buoyancy3D.MODE_HULL:
		var mesh := BoxMesh.new()
		mesh.size = size
		buoy.hull_mesh = mesh
	else:
		buoy.volume_size = size
		buoy.volume_resolution = Vector3i(4, 6, 4)
	if mutation() == "scale":
		buoy.buoyancy_scale = 0.85
	body.add_child(buoy)
	root.add_child(body)
	return [body, buoy]


static func roll_deg(body: Node3D) -> float:
	var up := body.global_transform.basis.y
	return rad_to_deg(atan2(-up.x, up.y))


static func pitch_deg(body: Node3D) -> float:
	var up := body.global_transform.basis.y
	return rad_to_deg(atan2(up.z, up.y))


static func stddev(values: Array) -> float:
	if values.is_empty():
		return 0.0
	var m := mean(values)
	var s := 0.0
	for v in values:
		s += (v - m) * (v - m)
	return sqrt(s / values.size())


static func mean(values: Array) -> float:
	if values.is_empty():
		return 0.0
	var m := 0.0
	for v in values:
		m += v
	return m / values.size()


static func result(test: String, fields: String) -> void:
	print("RESULT %s %s %s" % [engine(), test, fields])


static func check(test: String, ok: bool, detail: String) -> bool:
	print("CHECK %s %s %s: %s" % [engine(), "PASS" if ok else "FAIL", test, detail])
	return ok
