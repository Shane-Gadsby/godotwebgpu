extends Node3D

# Ray cost for spatial audio (board task 98, TASKS §2.70): what one physics ray costs from GDScript, natively and in a
# web export, on whichever 3D physics engine project.godot selects. The scene is a closed two-sided trimesh room
# (~6.3k triangles) with 200 rotated boxes in it, the kind of indoor level occlusion and reverb rays would trace.
#
# Two ray sets: "reverb" rays start anywhere in the room and go 60 m in a random direction (they always hit, as a
# listener's reverb rays would); "occlusion" rays are segments between two random points (source to listener, often
# unobstructed). Three ways to cast each: "loop" sets the parameters and calls nothing (the GDScript cost alone),
# "dict" is intersect_ray() (a Dictionary per ray), "into" is intersect_ray_into() with one reused result object,
# "into_mt" is "into" spread over WorkerThreadPool (one chunk a worker, between physics steps; skipped without threads).
# Prints one "AUDIO_RAYS {json}" line per (set, method), the fastest of REPEATS runs, then "AUDIO_RAYS_DONE".

const SEED := 98
const ROOM := Vector3(20, 6, 20)
const ROOM_SUBDIVIDE := 22 # 23 x 23 quads a wall: 6 * 23 * 23 * 2 = 6348 triangles.
const BOXES := 200
const RAYS := 200000
const REPEATS := 3
const REVERB_LENGTH := 60.0
const WEB_POOL_SIZE := 4 # The Web-Threads preset's threads/godot_pool_size (the default).

var _started := false


func _ready() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = SEED

	var mesh := BoxMesh.new()
	mesh.size = ROOM
	mesh.subdivide_width = ROOM_SUBDIVIDE
	mesh.subdivide_height = ROOM_SUBDIVIDE
	mesh.subdivide_depth = ROOM_SUBDIVIDE
	var room_shape := ConcavePolygonShape3D.new()
	room_shape.set_faces(mesh.get_faces())
	room_shape.backface_collision = true
	_add_static(room_shape, Transform3D.IDENTITY)

	for i in BOXES:
		var box := BoxShape3D.new()
		box.size = Vector3(rng.randf_range(0.3, 1.5), rng.randf_range(0.3, 2.5), rng.randf_range(0.3, 1.5))
		var basis := Basis.from_euler(Vector3(rng.randf_range(-PI, PI), rng.randf_range(-PI, PI), rng.randf_range(-PI, PI)))
		_add_static(box, Transform3D(basis, _random_point(rng)))


func _add_static(p_shape: Shape3D, p_xform: Transform3D) -> void:
	var body := StaticBody3D.new()
	body.transform = p_xform
	var cs := CollisionShape3D.new()
	cs.shape = p_shape
	body.add_child(cs)
	add_child(body)


func _random_point(p_rng: RandomNumberGenerator) -> Vector3:
	var h := ROOM * 0.5 - Vector3.ONE * 0.05
	return Vector3(p_rng.randf_range(-h.x, h.x), p_rng.randf_range(-h.y, h.y), p_rng.randf_range(-h.z, h.z))


func _ray_set(p_name: String) -> Array[PackedVector3Array]:
	var rng := RandomNumberGenerator.new()
	rng.seed = SEED + p_name.length()
	var from := PackedVector3Array()
	var to := PackedVector3Array()
	from.resize(RAYS)
	to.resize(RAYS)
	for i in RAYS:
		var a := _random_point(rng)
		from[i] = a
		if p_name == "reverb":
			var dir := Vector3(rng.randfn(), rng.randfn(), rng.randfn()).normalized()
			to[i] = a + dir * REVERB_LENGTH
		else:
			to[i] = _random_point(rng)
	return [from, to]


# AUDIO_RAYS_THREADS=<n> sets the native thread count (the scaling sweep in SPATIAL_AUDIO_DESIGN.md §2).
func _thread_count() -> int:
	if OS.has_feature("web"):
		return WEB_POOL_SIZE
	var forced := OS.get_environment("AUDIO_RAYS_THREADS")
	return int(forced) if not forced.is_empty() else OS.get_processor_count()


# Returns [usec, hits].
func _cast(p_method: String, p_from: PackedVector3Array, p_to: PackedVector3Array) -> Array:
	var space := get_world_3d().direct_space_state
	var params := PhysicsRayQueryParameters3D.new()
	var result := PhysicsIntersectRayResult3D.new()
	var hits := 0
	var t0 := Time.get_ticks_usec()
	match p_method:
		"loop":
			for i in RAYS:
				params.from = p_from[i]
				params.to = p_to[i]
		"dict":
			for i in RAYS:
				params.from = p_from[i]
				params.to = p_to[i]
				if not space.intersect_ray(params).is_empty():
					hits += 1
		"into":
			for i in RAYS:
				params.from = p_from[i]
				params.to = p_to[i]
				if space.intersect_ray_into(params, result):
					hits += 1
		"into_mt":
			# The web reports 2 processors whatever the machine has; its pool is the export's threads/godot_pool_size.
			var chunks := _thread_count()
			var chunk_hits := PackedInt32Array()
			chunk_hits.resize(chunks)
			# High priority: low-priority tasks share low_priority_thread_ratio of the pool, 1 of the web's 4 threads.
			var task := WorkerThreadPool.add_group_task(func(c: int) -> void:
				var p := PhysicsRayQueryParameters3D.new()
				var r := PhysicsIntersectRayResult3D.new()
				var n := 0
				for i in range(RAYS * c / chunks, RAYS * (c + 1) / chunks):
					p.from = p_from[i]
					p.to = p_to[i]
					if space.intersect_ray_into(p, r):
						n += 1
				chunk_hits[c] = n, chunks, chunks, true)
			WorkerThreadPool.wait_for_group_task_completion(task)
			for n in chunk_hits:
				hits += n
	return [Time.get_ticks_usec() - t0, hits]


func _physics_process(_delta: float) -> void:
	# A few frames first, so every body is in the broadphase.
	if _started or Engine.get_physics_frames() < 4:
		return
	_started = true
	var engine := str(ProjectSettings.get_setting("physics/3d/physics_engine"))
	var platform := "web" if OS.has_feature("web") else OS.get_name().to_lower()
	for set_name in ["reverb", "occlusion"]:
		var rays := _ray_set(set_name)
		var methods := ["loop", "dict", "into"]
		if OS.has_feature("threads"):
			methods.append("into_mt")
		for method in methods:
			var best := -1
			var hits := 0
			for r in REPEATS:
				var res := _cast(method, rays[0], rays[1])
				if best < 0 or res[0] < best:
					best = res[0]
				hits = res[1]
			print("AUDIO_RAYS ", JSON.stringify({
				"engine": engine, "platform": platform, "set": set_name, "method": method,
				"rays": RAYS, "hits": hits, "us_per_ray": snappedf(float(best) / RAYS, 0.0001),
				"threads": _thread_count() if method == "into_mt" else 1,
				"web_threads": OS.has_feature("web") and OS.has_feature("threads"),
			}))
	print("AUDIO_RAYS_DONE")
	if not OS.has_feature("web"):
		get_tree().quit()
