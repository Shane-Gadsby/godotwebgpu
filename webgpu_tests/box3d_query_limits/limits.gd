extends SceneTree

# Shape and point queries that ask for fewer results than there are (board task 1173). A static, a kinematic and a
# rigid body lie over each other: Box3D keeps them in three trees, and went on writing results from the next tree after
# the last one asked for. Prints one RESULT line per query on whichever engine project.godot selects, then DONE.

var engine := ""


func _initialize() -> void:
	engine = str(ProjectSettings.get_setting("physics/3d/physics_engine"))
	_run.call_deferred()


func _add(p_body: PhysicsBody3D) -> void:
	var cs := CollisionShape3D.new()
	cs.shape = BoxShape3D.new()
	p_body.add_child(cs)
	root.add_child(p_body)


func _run() -> void:
	for i in 2:
		_add(StaticBody3D.new())
		_add(AnimatableBody3D.new())
		var rigid := RigidBody3D.new()
		rigid.freeze = false
		rigid.gravity_scale = 0.0
		rigid.collision_mask = 0
		_add(rigid)
	await physics_frame
	await physics_frame

	var space := root.get_world_3d().direct_space_state
	var shape_query := PhysicsShapeQueryParameters3D.new()
	var capsule := CapsuleShape3D.new()
	capsule.radius = 0.2
	capsule.height = 0.6
	shape_query.shape = capsule
	var point_query := PhysicsPointQueryParameters3D.new()
	for most in [1, 2, 3, 5, 32]:
		print("RESULT %s intersect_shape max=%d got=%d" % [engine, most, space.intersect_shape(shape_query, most).size()])
		print("RESULT %s intersect_point max=%d got=%d" % [engine, most, space.intersect_point(point_query, most).size()])

	var ray := PhysicsRayQueryParameters3D.create(Vector3.ZERO, Vector3(0, 0, 5))
	ray.hit_from_inside = true
	var hits := 0
	for i in 1000:
		var hit := space.intersect_ray(ray)
		if hit and hit.position == Vector3.ZERO and is_instance_valid(hit.collider):
			hits += 1
	print("RESULT %s ray_from_inside hits=%d" % [engine, hits])
	print("RESULT %s DONE" % engine)
	quit()
