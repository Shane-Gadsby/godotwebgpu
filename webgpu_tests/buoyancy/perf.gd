extends SceneTree
# The CPU cost of one Buoyancy3D per physics tick (its own timer, around the whole tick), hulls of growing triangle
# counts and volume grids of growing point counts, floating half in and half out of a choppy sea. Nothing is asserted;
# the numbers go to TASKS.md.
const C = preload("res://common.gd")

var buoys: Array = []
var labels: Array = []
var ticks := 0


func _initialize() -> void:
	var sea := WaterSurface3D.new()
	sea.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
	root.add_child(sea)
	var x := 0.0
	for rings in [[4, 3], [8, 6], [12, 8], [16, 12], [24, 16]]:
		var sphere := SphereMesh.new()
		sphere.radial_segments = rings[0]
		sphere.rings = rings[1]
		sphere.radius = 1.0
		sphere.height = 2.0
		var body := RigidBody3D.new()
		body.mass = 2000.0
		body.can_sleep = false
		var cs := CollisionShape3D.new()
		var sh := SphereShape3D.new()
		sh.radius = 1.0
		cs.shape = sh
		body.add_child(cs)
		var b := Buoyancy3D.new()
		b.mode = Buoyancy3D.MODE_HULL
		b.hull_mesh = sphere
		if OS.has_environment("SPACING"):
			b.height_sample_spacing = float(OS.get_environment("SPACING"))
		body.add_child(b)
		body.position = Vector3(x, 0, 0)
		root.add_child(body)
		buoys.append(b)
		labels.append("hull_%dx%d" % [rings[0], rings[1]])
		x += 5.0
	for res in [Vector3i(2, 2, 2), Vector3i(3, 3, 3), Vector3i(5, 5, 5), Vector3i(8, 8, 8)]:
		var body2 := RigidBody3D.new()
		body2.mass = 400.0
		body2.can_sleep = false
		var cs2 := CollisionShape3D.new()
		var sh2 := BoxShape3D.new()
		cs2.shape = sh2
		body2.add_child(cs2)
		var b2 := Buoyancy3D.new()
		b2.mode = Buoyancy3D.MODE_VOLUME
		b2.volume_resolution = res
		if OS.has_environment("SPACING"):
			b2.height_sample_spacing = float(OS.get_environment("SPACING"))
		body2.add_child(b2)
		body2.position = Vector3(x, 0, 0)
		root.add_child(body2)
		buoys.append(b2)
		labels.append("volume_%dx%dx%d" % [res.x, res.y, res.z])
		x += 5.0
	# Ship sized hulls: a 12 m box hull (12 triangles) and a 40 m one cut into 300 triangles.
	for ship in [[Vector3(3, 1.5, 12), 0], [Vector3(8, 3, 40), 5]]:
		var box_mesh := BoxMesh.new()
		box_mesh.size = ship[0]
		box_mesh.subdivide_width = ship[1]
		box_mesh.subdivide_height = ship[1]
		box_mesh.subdivide_depth = ship[1] * 2
		var ship_body := RigidBody3D.new()
		ship_body.mass = 1000.0
		ship_body.can_sleep = false
		var ship_cs := CollisionShape3D.new()
		var ship_sh := BoxShape3D.new()
		ship_sh.size = ship[0]
		ship_cs.shape = ship_sh
		ship_body.add_child(ship_cs)
		var sb := Buoyancy3D.new()
		sb.mode = Buoyancy3D.MODE_HULL
		sb.hull_mesh = box_mesh
		if OS.has_environment("SPACING"):
			sb.height_sample_spacing = float(OS.get_environment("SPACING"))
		ship_body.add_child(sb)
		ship_body.position = Vector3(x, 0, 0)
		root.add_child(ship_body)
		buoys.append(sb)
		labels.append("ship_%dm" % int(ship[0].z))
		x += 50.0

func _physics_process(_delta: float) -> bool:
	ticks += 1
	if ticks < 1200:
		return false
	var worst_hull := 0.0
	for i in buoys.size():
		var b: Buoyancy3D = buoys[i]
		var us: float = b.get_average_update_time_usec()
		var count: int = b.get_hull_triangle_count() if b.mode == Buoyancy3D.MODE_HULL else (b.volume_resolution.x * b.volume_resolution.y * b.volume_resolution.z)
		C.result("perf_" + labels[i], "units=%d avg_us=%.1f" % [count, us])
		if b.mode == Buoyancy3D.MODE_HULL:
			worst_hull = maxf(worst_hull, us)
	var is_debug := OS.is_debug_build()
	C.result("perf_build", "debug_build=%s spacing=%s worst_hull_us=%.1f" % [str(is_debug), OS.get_environment("SPACING") if OS.has_environment("SPACING") else "default", worst_hull])
	quit(0)
	return true
