extends Node3D
# Compatibility renderer, task 866: shadow textures are given back when nothing has used them for a while, and a slot can change
# between an omni light's cube and a spot light's map. Shadow textures are counted in the page (run.mjs), and pictures are compared
# with ones taken before anything was given back.

const POSITIONAL := {"omni": "OmniLight3D", "spot": "SpotLight3D"}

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
	camera.look_at_from_position(Vector3(0, 24, 20), Vector3.ZERO)
	ground(self)
	await frames(10)
	for case in ["churn", "counts", "kinds", "hidden", "sun_kept", "out_of_view", "atlas_size", "second_viewport"]:
		stage = Node3D.new()
		add_child(stage)
		await call("case_" + case)
		stage.queue_free()
		await idle()
		expect(case + "_all_given_back", stats().live == 0, describe())
	print("RESULT ", "FAIL" if failed else "PASS")


func ground(parent: Node) -> void:
	var plane := MeshInstance3D.new()
	plane.mesh = PlaneMesh.new()
	plane.mesh.size = Vector2(40, 40)
	parent.add_child(plane)
	for x in 6:
		for z in 6:
			var box := MeshInstance3D.new()
			box.mesh = BoxMesh.new()
			parent.add_child(box)
			box.position = Vector3(x * 5.0 - 12.5, 0.5, z * 5.0 - 12.5)


func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
		await RenderingServer.frame_post_draw


# Long enough for anything unused to be given back.
func idle() -> void:
	var until := Time.get_ticks_msec() + 6500
	await frames(70)
	while Time.get_ticks_msec() < until:
		await frames(1)


func stats() -> Dictionary:
	return JSON.parse_string(JavaScriptBridge.eval("JSON.stringify(window.__shadowTextures())", true))


func describe() -> String:
	var s := stats()
	return "%d textures, %.2f MB, %d made" % [s.live, s.bytes / 1048576.0, s.made]


func expect(what: String, ok: bool, detail: String) -> void:
	print("check %s: %s (%s)" % [what, "ok" if ok else "BAD", detail])
	failed = failed or not ok


func picture(viewport: Viewport = null) -> Image:
	return (viewport if viewport else get_viewport()).get_texture().get_image()


func expect_same(what: String, a: Image, b: Image) -> void:
	var count := differing(a, b)
	expect(what, count == 0, "%d pixels differ" % count)


func differing(a: Image, b: Image) -> int:
	var count := 0
	for y in a.get_height():
		for x in a.get_width():
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			if absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b) > 0.02:
				count += 1
	return count


# The pictures are only worth comparing if the lights cast shadows in them.
func expect_shadows(what: String, casting: Array, with: Image) -> void:
	for l in casting:
		l.shadow_enabled = false
	await frames(10)
	var count := differing(with, picture())
	expect(what, count > 500, "%d pixels in shadow" % count)
	for l in casting:
		l.shadow_enabled = true
	await frames(10)


func light(kind: String, i: int, parent: Node = null) -> Light3D:
	var l: Light3D = ClassDB.instantiate(POSITIONAL[kind])
	l.shadow_enabled = true
	l.light_color = Color.from_hsv(i / 16.0, 0.6, 1.0)
	l.light_energy = 2.0
	(parent if parent else stage).add_child(l)
	l.position = Vector3((i % 4) * 7.0 - 10.5, 4.0, (i / 4) * 7.0 - 10.5)
	if l is OmniLight3D:
		l.omni_range = 8.0
	else:
		l.spot_range = 10.0
		l.spot_angle = 50.0
		l.rotation.x = -PI / 2
	return l


func lights(kind: String, n: int, parent: Node = null) -> Array:
	var result := []
	for i in n:
		result.append(light(kind, i, parent))
	return result


func sun() -> DirectionalLight3D:
	var l := DirectionalLight3D.new()
	l.shadow_enabled = true
	l.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	l.directional_shadow_max_distance = 80.0
	l.light_energy = 0.5
	stage.add_child(l)
	l.rotation = Vector3(-0.8, 0.5, 0)
	return l


func free_all(nodes: Array) -> void:
	for n in nodes:
		n.queue_free()


# What 1, 4 and 16 shadowed lights of each kind take, and what is left a while after they are freed.
func case_counts() -> void:
	for kind in ["omni", "spot"]:
		for n in [1, 4, 16]:
			var made := lights(kind, n)
			await frames(10)
			var lit := stats()
			print("MEASURE %s x%d: %s" % [kind, n, describe()])
			free_all(made)
			await idle()
			print("MEASURE %s x%d freed: %s" % [kind, n, describe()])
			expect("%s_x%d_memory" % [kind, n], lit.live == n and stats().live == 0, "%d lit, %d left" % [lit.live, stats().live])
	var s := sun()
	await frames(10)
	var with_sun := stats()
	print("MEASURE sun: %s" % describe())
	s.queue_free()
	await idle()
	print("MEASURE sun freed: %s" % describe())
	expect("sun_memory", with_sun.live == 1 and stats().live == 0, "%d lit, %d left" % [with_sun.live, stats().live])


# 100 short-lived lights one at a time, as muzzle flashes or explosions make them.
func case_churn() -> void:
	var before: int = stats().made
	var peak := 0
	for i in 100:
		var l := light("omni", 5)
		await frames(2)
		peak = maxi(peak, stats().live)
		l.queue_free()
		await frames(1)
	print("MEASURE churn of 100 omni lights: peak %d, %s" % [peak, describe()])
	expect("churn_reuses_one", peak <= 2 and stats().made - before <= 2, "peak %d textures, %d made" % [peak, stats().made - before])


# A slot an omni light left can hold a spot light's shadow: four slots, filled by one kind and then the other.
func case_kinds() -> void:
	var vp := get_viewport()
	var old := []
	for q in 4:
		old.append(vp.get_positional_shadow_atlas_quadrant_subdiv(q))
		vp.set_positional_shadow_atlas_quadrant_subdiv(q, Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_4 if q == 0 else Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_DISABLED)
	var spots := lights("spot", 4)
	await frames(10)
	var fresh := picture()
	await expect_shadows("spots_cast", spots, fresh)
	free_all(spots)
	await idle()
	var omnis := lights("omni", 4)
	await frames(10)
	var omni_fresh := picture()
	await expect_shadows("omnis_cast", omnis, omni_fresh)
	free_all(omnis)
	await frames(40) # Past the half second a slot is held for its light, well short of the time it is given back.
	spots = lights("spot", 4)
	await frames(10)
	expect("spots_take_omni_slots", stats().live == 4, describe())
	expect_same("spots_in_omni_slots_picture", fresh, picture())
	free_all(spots)
	await frames(40)
	lights("omni", 4)
	await frames(10)
	expect("omnis_take_spot_slots", stats().live == 4, describe())
	expect_same("omnis_in_spot_slots_picture", omni_fresh, picture())
	for q in 4:
		vp.set_positional_shadow_atlas_quadrant_subdiv(q, old[q])


# Hidden lights and lights with their shadow turned off give their textures back, and look the same when they return.
func case_hidden() -> void:
	var all := lights("omni", 4)
	for i in range(4, 8):
		all.append(light("spot", i))
	var s := sun()
	await frames(20)
	var seen := picture()
	var lit := describe()
	for l in all + [s]:
		l.visible = false
	await idle()
	expect("hidden_given_back", stats().live == 0, "%s lit, %s hidden" % [lit, describe()])
	for l in all + [s]:
		l.visible = true
	await frames(20)
	expect("hidden_return", stats().live == 9, describe())
	expect_same("hidden_return_picture", seen, picture())
	for l in all + [s]:
		l.shadow_enabled = false
	await idle()
	expect("shadows_off_given_back", stats().live == 0, describe())
	for l in all + [s]:
		l.shadow_enabled = true
	await frames(20)
	expect_same("shadows_on_picture", seen, picture())


# The sun's atlas, with its kept far splits, is not touched by positional textures coming and going.
func case_sun_kept() -> void:
	sun()
	await frames(20)
	var sun_only := picture()
	var made: int = stats().made
	var others := lights("omni", 4)
	await frames(10)
	free_all(others)
	await idle()
	expect("sun_kept", stats().live == 1 and stats().made == made + 4, describe())
	expect_same("sun_kept_picture", sun_only, picture())


# Looking away for a moment gives nothing back.
func case_out_of_view() -> void:
	lights("omni", 4)
	sun()
	await frames(20)
	var seen := picture()
	var made: int = stats().made
	var at := camera.transform
	camera.look_at_from_position(Vector3(0, 24, 20), Vector3(0, 60, 80))
	await frames(60)
	camera.transform = at
	await frames(20)
	expect("look_away_keeps", stats().made == made, "%d textures made again" % (stats().made - made))
	expect_same("look_away_picture", seen, picture())


func case_atlas_size() -> void:
	var vp := get_viewport()
	var old := vp.positional_shadow_atlas_size
	lights("omni", 4)
	await frames(10)
	var seen := picture()
	var small := describe()
	vp.positional_shadow_atlas_size = old * 2
	await frames(10)
	print("MEASURE atlas %d: %s; atlas %d: %s" % [old, small, old * 2, describe()])
	expect("atlas_grown", stats().live == 4, describe())
	vp.positional_shadow_atlas_size = old
	await frames(10)
	expect_same("atlas_back_picture", seen, picture())


# A viewport that has stopped drawing gives its textures back too.
func case_second_viewport() -> void:
	var view := SubViewport.new()
	view.size = Vector2i(320, 180)
	view.own_world_3d = true
	view.positional_shadow_atlas_size = 1024
	view.positional_shadow_atlas_quad_0 = Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_4
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	stage.add_child(view)
	var other := Camera3D.new()
	view.add_child(other)
	other.look_at_from_position(Vector3(0, 24, 20), Vector3.ZERO)
	ground(view)
	lights("omni", 4, view)
	await frames(10)
	var seen := picture(view)
	view.render_target_update_mode = SubViewport.UPDATE_DISABLED
	await idle()
	expect("stopped_viewport_given_back", stats().live == 0, describe())
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	await frames(10)
	expect_same("stopped_viewport_picture", seen, picture(view))
