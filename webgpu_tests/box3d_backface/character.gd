extends SceneTree
func _initialize() -> void:
	_run.call_deferred()
func _run() -> void:
	for backface in [true, false]:
		var body := StaticBody3D.new()
		var cs := CollisionShape3D.new()
		var shape := ConcavePolygonShape3D.new()
		var m := BoxMesh.new(); m.size = Vector3.ONE * 10
		shape.set_faces(m.get_faces()); shape.backface_collision = backface
		cs.shape = shape; body.add_child(cs); root.add_child(body)
		var ch := CharacterBody3D.new()
		var ccs := CollisionShape3D.new(); var cap := CapsuleShape3D.new(); ccs.shape = cap; ch.add_child(ccs)
		root.add_child(ch)
		var on_floor := 0
		for i in 180:
			await physics_frame
			ch.velocity += Vector3(3, -9.8, 0) * (1.0 / 60.0)
			ch.move_and_slide()
			if ch.is_on_floor(): on_floor += 1
		print("RESULT %s backface=%s char pos=%s frames_on_floor=%d" % [ProjectSettings.get_setting("physics/3d/physics_engine"), backface, ch.global_position.snapped(Vector3.ONE * 0.01), on_floor])
		body.queue_free(); ch.queue_free()
		await physics_frame
	quit()
