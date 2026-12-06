extends SceneTree

# Two-sided trimesh check (board task 99): ConcavePolygonShape3D backface_collision on and off, on whichever engine
# project.godot selects. Prints one RESULT line per measurement.

const ROOM_SIZE := 10.0
const RAY_COUNT := 20000

var engine := ""
var rooms := []

func _initialize() -> void:
	engine = str(ProjectSettings.get_setting("physics/3d/physics_engine"))
	_run.call_deferred()

func _box_faces() -> PackedVector3Array:
	var mesh := BoxMesh.new()
	mesh.size = Vector3.ONE * ROOM_SIZE
	return mesh.get_faces()

func _make_room(p_backface: bool, p_body_xform: Transform3D, p_shape_xform: Transform3D) -> StaticBody3D:
	var body := StaticBody3D.new()
	body.transform = p_body_xform
	var cs := CollisionShape3D.new()
	var shape := ConcavePolygonShape3D.new()
	shape.set_faces(_box_faces())
	shape.backface_collision = p_backface
	cs.shape = shape
	cs.transform = p_shape_xform
	body.add_child(cs)
	root.add_child(body)
	return body

func _make_floor(p_backface: bool) -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60)
	plane.subdivide_width = 59
	plane.subdivide_depth = 59
	var floor_body := StaticBody3D.new()
	var fcs := CollisionShape3D.new()
	var fshape := ConcavePolygonShape3D.new()
	fshape.set_faces(plane.get_faces())
	fshape.backface_collision = p_backface
	fcs.shape = fshape
	floor_body.add_child(fcs)
	root.add_child(floor_body)

func _ray_hits(p_center: Vector3, p_from_inside: bool, p_rng: RandomNumberGenerator) -> int:
	var space := root.get_world_3d().direct_space_state
	var hits := 0
	for i in RAY_COUNT:
		var inner := p_center + Vector3(p_rng.randf_range(-4, 4), p_rng.randf_range(-4, 4), p_rng.randf_range(-4, 4))
		var dir := Vector3(p_rng.randf_range(-1, 1), p_rng.randf_range(-1, 1), p_rng.randf_range(-1, 1)).normalized()
		if dir == Vector3.ZERO:
			dir = Vector3.UP
		var outer := p_center + dir * ROOM_SIZE * 1.5
		var q := PhysicsRayQueryParameters3D.create(inner if p_from_inside else outer, outer if p_from_inside else inner)
		var r := space.intersect_ray(q)
		if not r.is_empty():
			hits += 1
	return hits

func _clear() -> void:
	for c in root.get_children():
		c.queue_free()
	await physics_frame
	await physics_frame

func _run() -> void:
	await physics_frame
	var cases := {
		"identity": [Transform3D(), Transform3D()],
		"offset_shape": [Transform3D(), Transform3D(Basis(), Vector3(0.5, 0, 0))],
		"mirrored_shape": [Transform3D(), Transform3D(Basis().scaled(Vector3(-1, 1, 1)), Vector3.ZERO)],
	}
	for backface in [true, false]:
		for case_name in cases:
			var x: Array = cases[case_name]
			var center := Vector3(0, 0, 0)
			var room := _make_room(backface, Transform3D(Basis(), Vector3(100, 0, 0)), x[1])
			center = Vector3(100, 0, 0) + x[1].origin
			await physics_frame
			await physics_frame
			var rng := RandomNumberGenerator.new()
			rng.seed = 1234
			var inside := _ray_hits(center, true, rng)
			var outside := _ray_hits(center, false, rng)
			print("RESULT %s backface=%s %s rays_inside=%d/%d rays_outside=%d/%d" % [engine, backface, case_name, inside, RAY_COUNT, outside, RAY_COUNT])
			await _clear()

		# A ball dropped inside a closed room lands on the floor, which it meets from behind.
		_make_room(backface, Transform3D(), Transform3D())
		var ball := RigidBody3D.new()
		var bcs := CollisionShape3D.new()
		var sphere := SphereShape3D.new()
		sphere.radius = 0.5
		bcs.shape = sphere
		ball.add_child(bcs)
		root.add_child(ball)
		for i in 240:
			await physics_frame
		print("RESULT %s backface=%s ball_inside_room y=%.3f (floor rest = %.3f)" % [engine, backface, ball.global_position.y, -ROOM_SIZE / 2 + 0.5])
		await _clear()

		# Ghost-edge check: a ball rolling over a finely tessellated floor (front faces up) should not bounce.
		_make_floor(backface)
		var roller := RigidBody3D.new()
		var rcs := CollisionShape3D.new()
		var rs := SphereShape3D.new()
		rs.radius = 0.5
		rcs.shape = rs
		roller.add_child(rcs)
		roller.position = Vector3(-25, 0.5, -0.37)
		root.add_child(roller)
		for i in 30:
			await physics_frame
		roller.linear_velocity = Vector3(10, 0, 0)
		var max_vy := 0.0
		var min_y := INF
		var max_y := -INF
		for i in 240:
			await physics_frame
			max_vy = maxf(max_vy, absf(roller.linear_velocity.y))
			min_y = minf(min_y, roller.global_position.y)
			max_y = maxf(max_y, roller.global_position.y)
		print("RESULT %s backface=%s roll_floor max_abs_vy=%.4f y_range=[%.4f, %.4f] end_x=%.2f" % [engine, backface, max_vy, min_y, max_y, roller.global_position.x])
		await _clear()

		# A ball dropped onto the tessellated floor from above lands on the front faces.
		_make_floor(backface)
		var drop := RigidBody3D.new()
		var dcs := CollisionShape3D.new()
		dcs.shape = rs
		drop.add_child(dcs)
		drop.position = Vector3(0.3, 3, 0.2)
		root.add_child(drop)
		for i in 180:
			await physics_frame
		print("RESULT %s backface=%s drop_on_floor y=%.3f" % [engine, backface, drop.global_position.y])
		await _clear()

	quit()
