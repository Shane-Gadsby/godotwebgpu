# Box3D physics: agent guide

For an AI coding agent writing a game on this fork. Read it before you write 3D physics code, pick or switch the 3D
physics engine, or debug a body that falls through, jitters, or never collides.

- **Scope:** the Box3D 3D physics server (`modules/box3d_physics/`) and what an author sees through the ordinary physics
  nodes. 2D physics is stock Godot. Water buoyancy is in the water guide, not here.
- **Last checked against:** commit `283b19100ab` (editor build `661bade8a`), 2026-12-22. `docs/agents/tests/check_engine_guides.sh`
  runs every example below and checks every name and default in the lists marked `check:`.
- **Human docs:** wiki [Box3D Physics](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Box3D-Physics),
  [Feature Support](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Box3D-Feature-Support),
  [Differences from Jolt](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Box3D-Differences-from-Jolt),
  [Project Settings](https://github.com/Shane-Gadsby/godotwebgpu/wiki/Box3D-Project-Settings);
  docs site <https://shane-gadsby.github.io/estragon-docs/> (search "Using Box3D physics").
- **Tests in the repo:** `webgpu_tests/box3d_backface/run.sh` (two-sided trimeshes, rays from inside),
  `webgpu_tests/box3d_concurrent_queries/run.sh`, `webgpu_tests/buoyancy/run.sh`, and this guide's checker.

## Rules

1. **Box3D is the default.** `physics/3d/physics_engine = DEFAULT` resolves to it, and a project the editor creates is
   written with `"Box3D Physics"`. Nothing in a scene or script changes: it is a `PhysicsServer3D`, not a new node set.
   Use `RigidBody3D`, `CharacterBody3D`, `Area3D`, `PhysicsDirectSpaceState3D`, and the joint nodes as in official Godot.
2. **Tell which engine runs with `--verbose`.** It prints `Box3D Physics 0.2.0 initialized (single precision, 4 simulation sub-steps).`
   Never guess the engine from behaviour.
3. **Switch the engine in the project setting, not in code:** `DEFAULT`, `Jolt Physics`, `GodotPhysics3D`, `Box3D Physics`,
   or `Dummy` in `[physics] 3d/physics_engine=`. It needs a restart. A `project.godot` that already names an engine keeps it.
4. **Use convex shapes on anything that moves.** Boxes, spheres, capsules, cylinders, `ConvexPolygonShape3D`. A
   `ConcavePolygonShape3D` or `HeightMapShape3D` belongs on a `StaticBody3D`.
5. **Do not need soft bodies, a generic 6DOF joint or an infinite plane.** If the game needs `SoftBody3D`, 6DOF motors or
   springs, or a true cylinder, select Jolt for that project and say so in your answer to the user.
6. **Scale spheres and capsules uniformly.** A non-uniform scale is averaged (`(1, 2, 1)` on a radius 0.5 sphere gives
   radius 0.667) with a one-time warning. Stretch a box or a convex hull instead.
7. **A one-time `WARNING: Box3D Physics: '...' is not fully supported.` is the engine telling you something is
   approximated.** Read its `Attempted`, `Reason`, `Details`, and `Workaround` lines and fix the scene. Do not silence it with
   `diagnostics/report_unsupported_features` unless the user accepted the approximation.
8. **Compare with another engine before calling something a bug.** Switch the setting and rerun the same headless script.
   A result that differs from Jolt by the amounts in "Differences" is not a bug.

## A complete example (runs headless)

This script builds a world in code, steps it 120 physics frames and checks what Box3D does with bodies, layers, ray
queries, and an area. The checker runs it, so every claim in its `check()` lines is measured.

```gdscript res://run/box3d_basics.gd
extends SceneTree

var failures := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func body(kind: PhysicsBody3D, shape: Shape3D, pos: Vector3) -> PhysicsBody3D:
	var cs := CollisionShape3D.new()
	cs.shape = shape
	kind.add_child(cs)
	kind.position = pos
	root.add_child(kind)
	return kind


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var floor_shape := BoxShape3D.new()
	floor_shape.size = Vector3(20, 1, 20)
	var ground: StaticBody3D = body(StaticBody3D.new(), floor_shape, Vector3(0, -0.5, 0))
	var ball_shape := SphereShape3D.new()
	ball_shape.radius = 0.5
	var ball: RigidBody3D = body(RigidBody3D.new(), ball_shape, Vector3(0, 2, 0))
	# Layers: layer 2 with no mask misses a floor whose mask is layer 1 only, so it falls through.
	var ghost: RigidBody3D = body(RigidBody3D.new(), ball_shape, Vector3(4, 2, 0))
	ghost.collision_layer = 2
	ghost.collision_mask = 0
	# One side's mask is enough: this ball masks nothing, the net below masks layer 2, and they collide.
	var caught: RigidBody3D = body(RigidBody3D.new(), ball_shape, Vector3(-4, 2, 0))
	caught.collision_layer = 2
	caught.collision_mask = 0
	var net_shape := BoxShape3D.new()
	net_shape.size = Vector3(4, 1, 4)
	var net: StaticBody3D = body(StaticBody3D.new(), net_shape, Vector3(-4, 0.5, 0))
	net.collision_layer = 1 << 3
	net.collision_mask = 2
	for i in 120:
		await physics_frame
	check(absf(ball.position.y - 0.5) < 0.01, "a ball rests at y=0.5, almost exactly touching (%.4f)" % ball.position.y)
	check(ghost.position.y < -1.0, "layer 2 / mask 0 falls through a floor on layer 1 / mask 1 (y=%.2f)" % ghost.position.y)
	check(caught.position.y > 0.5, "either side's mask makes a collision (y=%.2f)" % caught.position.y)

	var space := root.world_3d.direct_space_state
	var hit := space.intersect_ray(PhysicsRayQueryParameters3D.create(Vector3(0, 5, 0), Vector3(0, -5, 0)))
	check(not hit.is_empty() and hit.collider == ball, "a ray from above hits the ball first")
	var inside := PhysicsRayQueryParameters3D.create(ball.position, ball.position + Vector3(0, -5, 0))
	check(space.intersect_ray(inside).collider == ground, "a ray starting inside a shape skips it by default")
	inside.hit_from_inside = true
	check(space.intersect_ray(inside).collider == ball, "with hit_from_inside that shape is reported")

	var zone := Area3D.new()
	var zone_shape := CollisionShape3D.new()
	var zone_box := BoxShape3D.new()
	zone_box.size = Vector3(2, 2, 2)
	zone_shape.shape = zone_box
	zone.add_child(zone_shape)
	zone.position = Vector3(10, 1, 0)
	root.add_child(zone)
	var entered := []
	zone.body_entered.connect(func(b): entered.append(b))
	var dropper: RigidBody3D = body(RigidBody3D.new(), ball_shape, Vector3(10, 4, 0))
	for i in 90:
		await physics_frame
	check(entered.has(dropper), "Area3D.body_entered fires for a falling body")
	quit(1 if failures else 0)
```

A second script covers a character and two approximations:

```gdscript res://run/box3d_approximations.gd
extends SceneTree

var failures := 0
var warnings_seen := 0


func check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func add(node: Node3D, shape: Shape3D, pos: Vector3) -> Node3D:
	var cs := CollisionShape3D.new()
	cs.shape = shape
	node.add_child(cs)
	node.position = pos
	root.add_child(node)
	return node


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var floor_shape := BoxShape3D.new()
	floor_shape.size = Vector3(400, 1, 400)
	add(StaticBody3D.new(), floor_shape, Vector3(0, -0.5, 0))

	# CharacterBody3D works as in Godot: gravity by hand, then move_and_slide().
	var character: CharacterBody3D = add(CharacterBody3D.new(), CapsuleShape3D.new(), Vector3(0, 1.2, 0))
	for i in 90:
		character.velocity += Vector3(0, -9.8, 0) / 60.0
		character.move_and_slide()
		await physics_frame
	check(character.is_on_floor(), "CharacterBody3D lands and is_on_floor() is true (y=%.3f)" % character.position.y)

	# A WorldBoundaryShape3D is a 2000 m box under the plane: a ball still rests on it.
	var boundary := StaticBody3D.new()
	var boundary_shape := CollisionShape3D.new()
	boundary_shape.shape = WorldBoundaryShape3D.new()
	boundary.add_child(boundary_shape)
	boundary.position = Vector3(50, 0, 0)
	root.add_child(boundary)
	var on_boundary: RigidBody3D = add(RigidBody3D.new(), SphereShape3D.new(), Vector3(50, 3, 0))

	# A sphere scaled (1, 2, 1) behaves as a sphere of radius 0.667 (the average scale), with a warning.
	var stretched: RigidBody3D = add(RigidBody3D.new(), SphereShape3D.new(), Vector3(80, 3, 0))
	stretched.get_child(0).scale = Vector3(1, 2, 1)

	for i in 180:
		await physics_frame
	check(absf(on_boundary.position.y - 0.5) < 0.02, "a ball rests on a WorldBoundaryShape3D (y=%.4f)" % on_boundary.position.y)
	check(absf(stretched.position.y - 0.6667) < 0.02, "a sphere scaled (1, 2, 1) rests like radius 0.667 (y=%.4f)" % stretched.position.y)
	quit(1 if failures else 0)
```

## Settings (all under `physics/box3d_physics_3d/`)

They apply only while the engine is Box3D, show in **Project Settings > Physics** with Advanced Settings on, and are not
read from the Jolt settings of the same name. "Needs restart" means the value is read when a space or shape is created, and
the default 3D space is created at startup.

<!-- check:settings -->
`physics/box3d_physics_3d/simulation/sub_steps` = `4`
`physics/box3d_physics_3d/simulation/worker_threads` = `0`
`physics/box3d_physics_3d/simulation/allow_sleep` = `true`
`physics/box3d_physics_3d/simulation/continuous_collision` = `true`
`physics/box3d_physics_3d/simulation/contact_hertz` = `30.0`
`physics/box3d_physics_3d/simulation/contact_damping_ratio` = `10.0`
`physics/box3d_physics_3d/simulation/contact_speed` = `3.0`
`physics/box3d_physics_3d/simulation/bounce_velocity_threshold` = `1.0`
`physics/box3d_physics_3d/motion_queries/recovery_iterations` = `4`
`physics/box3d_physics_3d/motion_queries/recovery_amount` = `0.4`
`physics/box3d_physics_3d/collisions/cylinder_hull_sides` = `32`
`physics/box3d_physics_3d/limits/world_boundary_shape_size` = `2000.0`
`physics/box3d_physics_3d/limits/max_linear_velocity` = `400.0`
`physics/box3d_physics_3d/diagnostics/report_unsupported_features` = `true`
`physics/3d/physics_engine` = `DEFAULT`

| Setting | What it does | Changes apply |
|---|---|---|
| `simulation/sub_steps` | Sub-steps per physics tick (1 to 16 and up). More is steadier and costs CPU. This is the solver quality knob; Jolt's velocity and position steps do not exist here. | At once |
| `simulation/worker_threads` | Threads that step one space. `0` is half the processors, clamped to 1-8. Ignored in web exports (always 1). | Restart |
| `simulation/allow_sleep` | Resting bodies sleep. `RigidBody3D.can_sleep` still keeps one awake. | Restart |
| `simulation/continuous_collision` | Sweeps moving bodies against static geometry. A fast body against other moving bodies needs `RigidBody3D.continuous_cd`. | Restart |
| `simulation/contact_hertz`, `contact_damping_ratio`, `contact_speed` | Contact softness and the speed overlapping bodies are pushed apart at (m/s). Raise hertz for stiffer contacts (more jitter risk). | Restart |
| `simulation/bounce_velocity_threshold` | Approach speed below which nothing bounces, whatever `physics_material_override.bounce` says. | Restart |
| `motion_queries/recovery_iterations`, `recovery_amount` | Depenetration of `move_and_collide`, `move_and_slide`, and `body_test_motion`. | At once |
| `collisions/cylinder_hull_sides` | Sides (8 to 32) of the prism that stands in for a `CylinderShape3D`. | Restart |
| `limits/world_boundary_shape_size` | Size of the box that stands in for a `WorldBoundaryShape3D`. | Restart |
| `limits/max_linear_velocity` | Speed cap of any body, m/s. Jolt's default is 500; there is no angular cap setting. | Restart |
| `diagnostics/report_unsupported_features` | The one-time warnings. | At once |

`physics/3d/run_on_separate_thread` is honoured (the class reference text that says it affects GodotPhysics3D only is out of
date). The `space_set_param()` values (contact recycle radius, sleep thresholds, solver iterations, and so on) have no Box3D
equivalent: a non-default value prints the unsupported warning.

## What differs from GodotPhysics3D and Jolt

| Topic | Box3D | What to do |
|---|---|---|
| Resting contact | Bodies rest almost exactly in contact: a radius 0.5 sphere rests at y=0.4999 (Jolt 0.4839, GodotPhysics3D 0.4900). | Do not carry over visual offsets tuned for Jolt. |
| Damping | `v *= 1 / (1 + h * damp)` per sub-step, not Godot's `v *= 1 - damp * delta`. Equal for small values, different when heavily damped. | Retune heavy `linear_damp` and `angular_damp`. |
| `CylinderShape3D` | A prism with `cylinder_hull_sides` sides (32), inscribed. | Fine for gameplay. Not a true cylinder for wheels. |
| `WorldBoundaryShape3D` | A 2000 m box up to 200 m thick under the plane. | Things beyond 1000 m from the origin fall off. |
| `HeightMapShape3D` | A triangle mesh, holes (NaN) supported. Static only. | Use it on a `StaticBody3D`. |
| `ConcavePolygonShape3D` | Triangle mesh. Static only to be reliable. `backface_collision = true` builds a second mesh so both sides collide (as in Jolt). | See the trap below. |
| Non-uniform scale on spheres and capsules | Averaged, with a warning. | Scale uniformly. |
| `SoftBody3D` | Inert node, one warning. | Jolt, or fake it. |
| `Generic6DOFJoint3D` | Mapped to weld, ball, or prismatic by which axes are locked (locked = limit enabled with `lower == upper`). Two or three free linear axes: the joint is not created. Motors and springs are ignored. | Prefer `PinJoint3D`, `HingeJoint3D`, `SliderJoint3D`, `ConeTwistJoint3D`. |
| Hinge and slider limits | `lower == upper` becomes a weld. Hinge limits clamp to plus or minus 0.99 pi. Slider keeps only its linear limits. | |
| Joint bias, softness, relaxation, damping | Ignored at non-default values. | |
| `StaticBody3D.constant_angular_velocity` | Not supported (a turntable). `constant_linear_velocity` works (a conveyor belt). | Rotate an `AnimatableBody3D` instead. |
| Debug contact points | Not drawn (shapes are). | |
| Number of spaces | At most 128 (`World3D`, `SubViewport` with `own_world_3d`). | |
| Query shapes | `intersect_shape`, `cast_motion`, `collide_shape`, `get_rest_info`, and `ShapeCast3D` take convex shapes only. A concave, height map, or world boundary query shape returns nothing, with a warning. | |
| `PhysicsServer3D.custom_shape_create()` | Returns an invalid RID with an error. | |
| `hit_back_faces` on ray queries | Not read. | |

Everything else in the wiki's Feature Support table (rigid, kinematic and static bodies, `AnimatableBody3D`, areas with
gravity and damping overrides, contact monitoring, custom integrators, constant forces, collision exceptions, axis locks,
`CharacterBody3D` floors and moving platforms, `RayCast3D`, `ShapeCast3D`) works as in Godot.

## Traps

- **A concave shape on a body that moves is unreliable.** Box3D only makes contacts for triangle meshes and height maps
  on static bodies, and warns `Triangle mesh collision on a moving body`. Measured here: a dynamic trimesh box dropped
  from 3 m onto a box floor stopped on it, the same body started 0.5 m above the floor fell for ever (y=-67), and a ball
  rested on an `AnimatableBody3D` trimesh. The wiki says a moving body's trimesh "collides with nothing"; that is stricter than
  what was measured, but do not depend on either. Decompose to convex shapes (`MeshInstance3D.create_multiple_convex_collisions()`, or the
  editor's **Mesh > Create Collision Shape** with **Multiple Convex Shapes**).
- **`ConvexPolygonShape3D` limits:** at most 128 vertices, faces, and edges. Flat or collinear point sets get 0.01 m of
  thickness on each side (warning `Flat convex polygon shape`).
- **Layers and masks are Godot's rule**, enforced in a custom filter: two bodies collide when either one's mask contains
  the other's layer. Do not "fix" a missing collision by setting both masks without checking the layers first.
- **Changing shapes is deferred.** A change to a shape's transform, a body's scale, or a shape being added or disabled is
  applied at the next physics step or space query. Changing a shape resource's data rebuilds every owner at once. Query
  right after a change and you still get the right answer: queries flush first.
- **Do not call physics queries from several threads while the scene changes, without the flush.** Every Box3D query entry
  point starts with `flush_pending_shapes()` under a mutex (`webgpu_tests/box3d_concurrent_queries/run.sh`). A new query
  entry point that changes state must take the same lock.
- **Rays that start inside a convex shape** skip that shape unless `hit_from_inside` is set, then they report it with a zero
  normal. This is Godot's rule and matches Jolt (it was wrong before December 2026; an old editor build differs).
- **Spatial audio** (`AudioServer.occlusion_enabled`, `reverb_enabled`) casts rays through whichever 3D engine is active,
  between physics steps, so an `AudioStreamPlayer3D` is occluded by Box3D colliders. It needs a 3D physics server in the build.
- **Buoyancy** (the water module) behaves a little differently here: a light body bobbing in water rings on Box3D where
  Jolt and GodotPhysics3D settle, because the sub-steps feed energy into the spring. Keep `linear_drag` at its default of 3.
- **Web:** Box3D always runs single threaded in a web export (`worker_threads` is ignored) and no automated test runs a 3D
  scene in a browser yet. Measure before promising a body count on the web.
- **`precision=double` builds** compile and run (`BOX3D_DOUBLE_PRECISION`); results match single precision.

## Costs

- `sub_steps` multiplies solver work: 4 is the default, 8 roughly doubles the solver cost of a busy scene.
- Worker threads help large scenes only. Each space owns its background threads (`box2d_worker_NN` in profilers).
- A ray costs about 1 microsecond (measured: 1.0 us on Box3D, 0.6 on Jolt, in a wasm export too).
- Build size: `module_box3d_physics_enabled=no` saves 0.25 MB gzipped in a web template (38.33 MB against 38.91 MB raw); then
  `DEFAULT` resolves to GodotPhysics3D.

## The names this guide relies on

<!-- check:api -->
`PhysicsRayQueryParameters3D` `hit_from_inside` `hit_back_faces` `collision_mask`
`RigidBody3D` `continuous_cd` `can_sleep` `contact_monitor` `max_contacts_reported` `custom_integrator` `linear_damp` `angular_damp`
`StaticBody3D` `constant_linear_velocity` `constant_angular_velocity`
`ConcavePolygonShape3D` `backface_collision`
`CylinderShape3D` `radius` `height`
`PhysicsServer3D` `body_test_motion` `space_set_param` `custom_shape_create` `soft_body_create`
`CharacterBody3D` `move_and_slide` `is_on_floor`
`Area3D` `body_entered` `area_entered` `monitoring` `monitorable`
`HingeJoint3D` `node_a` `node_b`
`Generic6DOFJoint3D` `node_a` `node_b`
`MeshInstance3D` `create_multiple_convex_collisions` `create_trimesh_collision`

## Report a gap

When you hit something Box3D cannot do and no warning says so, that is a bug in the module: report it through
`Box3DDiagnostics::report_unsupported()` (`modules/box3d_physics/misc/box3d_diagnostics.h`) rather than working around it
silently, and add a board task. Read `modules/box3d_physics/CLAUDE.md` before changing the module.
