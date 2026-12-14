extends SceneTree
# Rays from WorkerThreadPool threads while shape changes are pending (the path-traced reverb's pattern, TASKS §2.69):
# every frame moves the shapes of 200 hull bodies (Box3D rebuilds them at the next query or step), then 8 group tasks
# cast rays at once. Before the fix every query thread flushed the pending rebuilds itself, destroying shapes other
# threads were still casting against (SIGSEGV in b3RayCastHull, or a wrong hit count).

const BODIES := 200
const FRAMES := 120
const TASKS := 8
const RAYS := 400

var bodies: Array[StaticBody3D] = []
var shapes: Array[CollisionShape3D] = []
var frame := 0
var space: PhysicsDirectSpaceState3D
var hits := []
var mutex := Mutex.new()

func _initialize() -> void:
	var hull := ConvexPolygonShape3D.new()
	hull.points = PackedVector3Array([Vector3(-1, -1, -1), Vector3(1, -1, -1), Vector3(-1, 1, -1), Vector3(1, 1, -1), Vector3(-1, -1, 1), Vector3(1, -1, 1), Vector3(-1, 1, 1), Vector3(1, 1, 1)])
	for i in BODIES:
		var body := StaticBody3D.new()
		var cs := CollisionShape3D.new()
		cs.shape = hull
		body.add_child(cs)
		body.position = Vector3((i % 20) * 3.0 - 30.0, 0, (i / 20) * 3.0 - 15.0)
		root.add_child(body)
		bodies.append(body)
		shapes.append(cs)

func _physics_process(_delta: float) -> bool:
	frame += 1
	if frame < 3:
		return false
	# Pending shape rebuilds: a CollisionShape3D's local transform changes the Box3D shape's baked geometry.
	for i in shapes.size():
		shapes[i].position = Vector3(0, 0.001 * ((frame + i) % 7), 0)
	space = root.get_world_3d().direct_space_state
	hits.clear()
	var group := WorkerThreadPool.add_group_task(_cast, TASKS, TASKS, true)
	WorkerThreadPool.wait_for_group_task_completion(group)
	var total := 0
	for h in hits:
		total += h
	# Every ray goes straight down onto a body's top face.
	if total != TASKS * RAYS:
		print("RESULT frame=%d hits=%d/%d" % [frame, total, TASKS * RAYS])
	if frame >= FRAMES:
		print("RESULT done frames=%d" % FRAMES)
		quit()
	return false

func _cast(task: int) -> void:
	var n := 0
	var q := PhysicsRayQueryParameters3D.new()
	for r in RAYS:
		var b := bodies[(task * RAYS + r) % BODIES]
		q.from = b.position + Vector3(0.3, 10, 0.3)
		q.to = b.position + Vector3(0.3, -0.5, 0.3)
		if not space.intersect_ray(q).is_empty():
			n += 1
	mutex.lock()
	hits.append(n)
	mutex.unlock()
