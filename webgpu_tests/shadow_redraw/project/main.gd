extends Node3D
# Compatibility renderer, task 864: which shadow passes are drawn again. Shadow draws are counted from the shadow primitives
# (a sun's far splits are redrawn less often, an omni light only redraws the cube faces something changed in), and every
# picture is compared with one in which every shadow map was drawn again.

const STAGGER := "rendering/gl_compatibility/stagger_far_shadow_splits"

var failed := false
var camera: Camera3D
var stage: Node3D


func _ready() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.2, 0.2, 0.3)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.15, 0.15, 0.15)
	add_child(env)
	camera = Camera3D.new()
	add_child(camera)
	for case in ["split_passes", "split_pictures", "split_moving", "split_saving", "split_own_position", "two_views", "omni_passes", "omni_pictures", "omni_animated"]:
		stage = Node3D.new()
		add_child(stage)
		ProjectSettings.set_setting(STAGGER, true)
		await call("case_" + case)
		stage.queue_free()
		await frames(2)
	print("RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
		await RenderingServer.frame_post_draw


func expect(what: String, ok: bool, detail: String) -> void:
	print("check %s: %s (%s)" % [what, "ok" if ok else "BAD", detail])
	failed = failed or not ok


# Triangles drawn into shadow maps in the last frame.
func shadow_triangles(viewport: Viewport = null) -> int:
	var v := viewport if viewport else get_viewport()
	return RenderingServer.viewport_get_render_info(v.get_viewport_rid(),
			RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)


func counts(n: int, viewport: Viewport = null) -> Array:
	var result := []
	for i in n:
		await frames(1)
		result.append(shadow_triangles(viewport))
	return result


func picture(viewport: Viewport = null) -> Image:
	var v := viewport if viewport else get_viewport()
	return v.get_texture().get_image()


func differing(a: Image, b: Image) -> int:
	var count := 0
	for y in a.get_height():
		for x in a.get_width():
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			if absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b) > 0.02:
				count += 1
	return count


# The picture on screen against one with every shadow map drawn again.
func expect_current(what: String, allowed: int = 0) -> void:
	var seen := picture()
	ProjectSettings.set_setting(STAGGER, false)
	var lights := stage.find_children("*", "Light3D", true, false)
	for light: Light3D in lights:
		light.shadow_bias += 0.001
		light.shadow_bias -= 0.001
	await frames(3)
	var full := picture()
	ProjectSettings.set_setting(STAGGER, true)
	var n := differing(seen, full)
	expect(what, n <= allowed, "%d pixels differ from a full redraw" % n)


func mesh(shape: Mesh, at: Vector3, casts: bool, color: Color = Color.WHITE) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	instance.mesh = shape
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	instance.material_override = material
	instance.position = at
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if casts else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	stage.add_child(instance)
	return instance


func box(at: Vector3, size: float, casts: bool = true) -> MeshInstance3D:
	var shape := BoxMesh.new()
	shape.size = Vector3.ONE * size
	return mesh(shape, at, casts, Color(0.8, 0.6, 0.4))


func plane(at: Vector3, size: float, casts: bool) -> MeshInstance3D:
	var shape := PlaneMesh.new()
	shape.size = Vector2.ONE * size
	return mesh(shape, at, casts)


func sun() -> DirectionalLight3D:
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-55, 35, 0)
	light.shadow_enabled = true
	light.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	light.directional_shadow_max_distance = 80.0
	stage.add_child(light)
	return light


# A roof that every split draws: two shadow triangles for every split pass.
func case_split_passes() -> void:
	camera.position = Vector3(0, 4, 0)
	camera.rotation_degrees = Vector3(-10, 0, 0)
	var light := sun()
	light.rotation_degrees = Vector3(-90, 0, 0)
	plane(Vector3(0, 30, 0), 600.0, true)
	plane(Vector3.ZERO, 300.0, false)
	await frames(8)
	var on: Array = await counts(8)
	expect("splits_staggered", on.all(func(c): return c == 4), "triangles a frame %s, 2 passes of 2 expected" % [on])
	ProjectSettings.set_setting(STAGGER, false)
	await frames(2)
	var off: Array = await counts(4)
	ProjectSettings.set_setting(STAGGER, true)
	await frames(8)
	var turning := []
	for i in 8:
		camera.rotation_degrees.y += 0.5
		turning.append_array(await counts(1))
	expect("splits_kept_while_turning", turning.all(func(c): return c == 4), "triangles a frame %s turning half a degree a frame" % [turning])
	expect("splits_every_frame", off.all(func(c): return c == 8), "triangles a frame %s, 4 passes of 2 expected" % [off])


func split_scene() -> Array:
	camera.position = Vector3(0, 6, 0)
	camera.rotation_degrees = Vector3(-18, 0, 0)
	plane(Vector3.ZERO, 400.0, false)
	var boxes := []
	for i in 30:
		boxes.append(box(Vector3(((i * 7) % 11 - 5) * 2.5, 1.5, -5.0 - i * 2.3), 2.0))
	# In the far splits, just past the left edge of the view: a small turn brings them in.
	for far in [18.0, 24.0, 32.0, 46.0, 60.0]:
		var size: float = far * 0.06
		var depth: float = far * cos(deg_to_rad(18.0)) + (6.0 - size / 2.0) * sin(deg_to_rad(18.0))
		var edge := tan(deg_to_rad(37.5)) * 16.0 / 9.0
		boxes.append(box(Vector3(-depth * edge - size * 2.2, size / 2.0, -far), size))
	return boxes


func case_split_pictures() -> void:
	var light := sun()
	# The sun stands beyond the view's left edge, so casters out there are culled until the camera turns to them.
	light.rotation_degrees.y = 145.0
	var boxes := split_scene()
	await frames(8)
	await expect_current("splits_still")
	# A camera that jumps draws every split again in the same frame. Once in each step of the four frame cycle.
	for i in 4:
		await frames(5 + i)
		camera.position.x = 14.0 if i % 2 == 0 else 0.0
		camera.rotation_degrees.y = 40.0 if i % 2 == 0 else 0.0
		await frames(1)
		await expect_current("camera_jump_%d" % i)
	# A camera that turns or steps a little keeps its far splits, which hold the casters for what comes into view. The kept
	# maps are a few frames old, so a handful of pixels on shadow edges may differ.
	for i in 4:
		camera.position.x = 0.0
		camera.rotation_degrees.y = 0.0
		await frames(5 + i)
		camera.position.x = 0.3
		camera.rotation_degrees.y = 4.0
		await frames(1)
		await expect_current("camera_turn_%d" % i, 12)
	camera.position.x = 0.0
	camera.rotation_degrees.y = 0.0
	# So does a sun that turns.
	await frames(6)
	light.rotation_degrees.y += 25.0
	await frames(1)
	await expect_current("sun_turned")
	# A caster that moved is in its place in every split within four frames.
	await frames(6)
	for b in boxes:
		b.position.x += 1.5
	await frames(4)
	await expect_current("casters_moved")


# A turning camera over casters that move and turn: every frame must match the same frame with every split drawn, or the
# shadows flicker (a kept map holds a caster where it was, which then shadows itself in stripes). Also moving: a multimesh with
# custom bounds, a vertex shader driven by a uniform, and a caster that gets hidden.
func moving_run(staggered: bool) -> Array:
	ProjectSettings.set_setting(STAGGER, staggered)
	stage.queue_free()
	await frames(2)
	stage = Node3D.new()
	add_child(stage)
	sun()
	# An omni lamp among the movers, whose faces are redrawn only when something in them changed.
	var lamp := OmniLight3D.new()
	lamp.omni_range = 12.0
	lamp.position = Vector3(0, 6, -16)
	lamp.shadow_enabled = true
	stage.add_child(lamp)
	camera.position = Vector3(0, 6, 4)
	camera.rotation_degrees = Vector3(-16, 0, 0)
	plane(Vector3(0, 0, -40), 200.0, false)
	for i in 30:
		box(Vector3(9.0 if i % 2 else -9.0, 1.5, -4.0 - i * 2.4), 1.0)
	var movers := []
	for i in 5:
		var z: float = [-6.0, -12.0, -22.0, -32.0, -48.0][i]
		movers.append(box(Vector3(0, 2.0 + i * 0.3, z), 1.2 + i * 0.4))
	var many := MultiMeshInstance3D.new()
	many.multimesh = MultiMesh.new()
	many.multimesh.transform_format = MultiMesh.TRANSFORM_3D
	many.multimesh.mesh = movers[0].mesh
	many.multimesh.instance_count = 3
	many.custom_aabb = AABB(Vector3(-20, -5, -60), Vector3(40, 20, 60))
	many.multimesh.custom_aabb = many.custom_aabb
	stage.add_child(many)
	var swaying := box(Vector3(-5, 2, -26), 2.0)
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nuniform float sway;\nvoid vertex() { VERTEX.x += sway; }"
	var material := ShaderMaterial.new()
	material.shader = shader
	swaying.material_override = material
	await frames(8)
	var pictures := []
	var triangles := 0
	for frame in 40:
		var t := frame / 60.0
		for i in movers.size():
			movers[i].position.x = sin(t * 1.8 + i) * (3.5 + i)
			movers[i].rotation.y = t * 1.5
		for i in 3:
			many.multimesh.set_instance_transform(i, Transform3D(Basis(Vector3.UP, t * 2.0), Vector3(4.0 + sin(t * 3.0 + i), 2.0, -15.0 - i * 14.0)))
		material.set_shader_parameter("sway", sin(t * 4.0))
		movers[3].visible = frame < 21
		camera.rotation_degrees.y = sin(t * 3.0) * 20.0
		await frames(1)
		pictures.append(picture())
		triangles += shadow_triangles()
	return [pictures, triangles]


func case_split_moving() -> void:
	var full: Array = await moving_run(false)
	var kept: Array = await moving_run(true)
	var worst := 0
	var worst_frame := 0
	for i in full[0].size():
		var n := differing(kept[0][i], full[0][i])
		if n > worst:
			worst = n
			worst_frame = i
	expect("moving_no_flicker", worst <= 40, "at most %d pixels differ from a full redraw in one frame, frame %d" % [worst, worst_frame])


# Casters that are still keep their far splits under a turning camera.
func case_split_saving() -> void:
	sun()
	split_scene()
	var drawn := []
	for staggered in [false, true]:
		ProjectSettings.set_setting(STAGGER, staggered)
		camera.rotation_degrees.y = 0.0
		await frames(8)
		var triangles := 0
		for frame in 24:
			camera.rotation_degrees.y = frame * 0.1
			await frames(1)
			triangles += shadow_triangles()
		drawn.append(triangles)
	expect("splits_saved_with_still_casters", drawn[1] < drawn[0] * 0.5, "%d shadow triangles against %d drawing every split" % [drawn[1], drawn[0]])


# A shader that writes POSITION or POINT_SIZE casts with its own program (task 968), so TIME in it moves the shadow
# although VERTEX is never touched: a split with such a caster has to be drawn every frame.
func case_split_own_position() -> void:
	camera.position = Vector3(0, 4, 0)
	camera.rotation_degrees = Vector3(-10, 0, 0)
	var light := sun()
	light.rotation_degrees = Vector3(-90, 0, 0)
	var roof := plane(Vector3(0, 30, 0), 600.0, true)
	plane(Vector3.ZERO, 300.0, false)
	var writes := {
		"position": "vec3 v = vec3(UV.x - 0.5, 0.0, UV.y - 0.5) * 600.0; v.x += sin(TIME); POSITION = PROJECTION_MATRIX * MODELVIEW_MATRIX * vec4(v, 1.0);",
		"point_size": "POINT_SIZE = 2.0 + sin(TIME);",
	}
	for builtin: String in writes:
		var shader := Shader.new()
		shader.code = "shader_type spatial;\nrender_mode cull_disabled;\nvoid vertex() { %s }" % writes[builtin]
		var material := ShaderMaterial.new()
		material.shader = shader
		roof.material_override = material
		await frames(8)
		var drawn: Array = await counts(8)
		expect("splits_redrawn_with_%s_and_time" % builtin, drawn.all(func(c): return c == 8), "triangles a frame %s, 4 passes of 2 expected" % [drawn])


func case_two_views() -> void:
	sun()
	split_scene()
	var view := SubViewport.new()
	view.size = Vector2i(320, 180)
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	stage.add_child(view)
	var other := Camera3D.new()
	other.position = Vector3(20, 10, -20)
	other.rotation_degrees = Vector3(-25, 60, 0)
	view.add_child(other)
	await frames(8)
	# Both views draw into the one directional atlas, so neither may keep a split.
	var seen := picture()
	var seen_other := picture(view)
	ProjectSettings.set_setting(STAGGER, false)
	await frames(3)
	var n := differing(seen, picture())
	var m := differing(seen_other, picture(view))
	expect("two_views", n == 0 and m == 0, "%d and %d pixels differ from a full redraw" % [n, m])


# An omni light with one box in each of its six cube faces.
func omni_scene() -> Array:
	camera.position = Vector3(7, 6, 11)
	camera.look_at(Vector3(0, -1, 0))
	var light := OmniLight3D.new()
	light.omni_range = 14.0
	light.light_energy = 3.0
	light.shadow_enabled = true
	stage.add_child(light)
	plane(Vector3(0, -6, 0), 16.0, false)
	var wall := plane(Vector3(-7, 0, 0), 16.0, false)
	wall.rotation_degrees = Vector3(0, 0, -90)
	wall = plane(Vector3(0, 0, -7), 16.0, false)
	wall.rotation_degrees = Vector3(90, 0, 0)
	var boxes := []
	for axis in [Vector3.RIGHT, Vector3.LEFT, Vector3.DOWN, Vector3.UP, Vector3.BACK, Vector3.FORWARD]:
		boxes.append(box(axis * 3.0, 0.8))
	return boxes


func case_omni_passes() -> void:
	var boxes := omni_scene()
	await frames(8)
	var still: Array = await counts(3)
	expect("omni_still", still.all(func(c): return c == 0), "triangles a frame %s" % [still])
	boxes[0].position.z += 0.5
	var moved: Array = await counts(4)
	# The face the box is in, once culled to what the camera sees and once whole.
	expect("omni_one_face", moved == [12, 12, 0, 0], "triangles a frame %s, [12, 12, 0, 0] expected" % [moved])
	# From the +X face to the +Z one, which now holds two boxes. +X is drawn empty.
	boxes[0].position = Vector3(1.0, 0.0, 3.0)
	var across: Array = await counts(4)
	expect("omni_two_faces", across == [24, 24, 0, 0], "triangles a frame %s, [24, 24, 0, 0] expected" % [across])


func case_omni_pictures() -> void:
	var boxes := omni_scene()
	await frames(8)
	await expect_current("omni_settled")
	boxes[2].position.x += 1.2
	await frames(4)
	await expect_current("omni_box_moved")
	boxes[0].position = Vector3(0.5, -3.0, 0.5) # +X to the floor face.
	await frames(4)
	await expect_current("omni_box_changed_face")
	# The camera turns away while the faces were culled to what it saw.
	boxes[1].position.z += 1.0
	await frames(1)
	camera.look_at(Vector3(-5, -3, -2))
	await frames(3)
	await expect_current("omni_camera_turned")
	boxes[4].visible = false
	await frames(4)
	await expect_current("omni_box_hidden")


# A caster whose vertex shader uses TIME has its own face drawn every frame, and no other.
func case_omni_animated() -> void:
	var boxes := omni_scene()
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nvoid vertex() { VERTEX.y += sin(TIME) * 0.2; }"
	var material := ShaderMaterial.new()
	material.shader = shader
	boxes[0].material_override = material
	await frames(8)
	var animated: Array = await counts(4)
	expect("omni_animated", animated.all(func(c): return c == 12), "triangles a frame %s, 12 expected" % [animated])
