extends SceneTree

# Rays that start inside a convex shape (board task 98): without hit_from_inside the shape is ignored and the ray
# finds what lies beyond it; with it, the ray hits at its origin with a zero normal. Found by webgpu_tests/audio_rays,
# where Box3D reported every occlusion ray starting inside a box as blocked at distance 0.
# Prints one RESULT line per (shape, hit_from_inside) on whichever engine project.godot selects.

var engine := ""


func _initialize() -> void:
	engine = str(ProjectSettings.get_setting("physics/3d/physics_engine"))
	_run.call_deferred()


func _add_static(p_shape: Shape3D, p_origin: Vector3) -> void:
	var body := StaticBody3D.new()
	body.position = p_origin
	var cs := CollisionShape3D.new()
	cs.shape = p_shape
	body.add_child(cs)
	root.add_child(body)


func _run() -> void:
	var shapes := {}
	var box := BoxShape3D.new()
	box.size = Vector3(2, 2, 2)
	shapes["box"] = box
	var sphere := SphereShape3D.new()
	sphere.radius = 1.0
	shapes["sphere"] = sphere
	var capsule := CapsuleShape3D.new()
	capsule.radius = 0.8
	capsule.height = 3.0
	shapes["capsule"] = capsule
	var cylinder := CylinderShape3D.new()
	cylinder.radius = 1.0
	cylinder.height = 2.0
	shapes["cylinder"] = cylinder
	var convex := ConvexPolygonShape3D.new()
	convex.points = BoxMesh.new().get_faces() # A unit cube as a hull.
	shapes["convex"] = convex

	# Each shape sits on its own lane (x) with a wall at z = 5 behind it; every ray starts at the shape's centre.
	var x := 0.0
	var lanes := {}
	for name in shapes:
		_add_static(shapes[name], Vector3(x, 0, 0))
		var wall := BoxShape3D.new()
		wall.size = Vector3(2, 2, 1)
		_add_static(wall, Vector3(x, 0, 5.5))
		lanes[name] = x
		x += 10.0

	for i in 3:
		await physics_frame

	var space := root.get_world_3d().direct_space_state
	var params := PhysicsRayQueryParameters3D.new()
	for name in shapes:
		for from_inside in [false, true]:
			params.from = Vector3(lanes[name], 0, 0)
			params.to = Vector3(lanes[name], 0, 10)
			params.hit_from_inside = from_inside
			var hit := space.intersect_ray(params)
			var text := "none"
			if not hit.is_empty():
				text = "z=%.2f normal=%s" % [hit.position.z, hit.normal.snappedf(0.01)]
			print("RESULT %s ray_inside %s hit_from_inside=%s %s" % [engine, name, from_inside, text])
	quit()
