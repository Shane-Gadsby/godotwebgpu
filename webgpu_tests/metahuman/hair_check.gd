extends SceneTree

# The scalp hair is lit by a hair model, not as flat cards: under one directional light at 45 degrees
# a black groom stays black apart from its highlight, and a light behind the head lights the hair's
# outline (light through the strands). Only the strand hair is drawn, with no ambient light, so the
# numbers are the model's own.
# The eyebrows are then drawn alone from 3 m, where their sub-pixel strands must not add up to
# solid bars.
#
#   godot --path <project> --rendering-driver vulkan -s hair_check.gd

const SIZE := Vector2i(640, 800)

var failures := 0


func _report(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _luminance(c: Color) -> float:
	return c.srgb_to_linear().get_luminance()


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var vp := SubViewport.new()
	vp.size = SIZE
	vp.own_world_3d = true
	vp.transparent_bg = true
	vp.msaa_3d = Viewport.MSAA_4X
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(vp)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	vp.add_child(we)
	var key := DirectionalLight3D.new()
	key.light_energy = 2.2
	vp.add_child(key)

	var ava: Node3D = (load("res://Ava/head.dna") as PackedScene).instantiate()
	vp.add_child(ava)
	var found := 0
	var brows: MeshInstance3D
	for mi: MeshInstance3D in ava.find_children("*", "MeshInstance3D", true, false):
		if mi.name == &"hair_strands":
			found += 1
			mi.visibility_range_end = 0.0
		else:
			mi.visible = false
			if mi.name == &"eyebrows_strands":
				brows = mi
	_report(found == 1, "found the scalp strands")
	var cam := Camera3D.new()
	cam.fov = 24
	vp.add_child(cam)
	cam.look_at_from_position(Vector3(0.0, 1.63, 1.1), Vector3(0, 1.6, 0.0))

	var images: Array[Image] = []
	# From the front and above, then from behind.
	for direction: Vector3 in [Vector3(0, -1, -1), Vector3(0, -0.35, 1)]:
		key.look_at_from_position(Vector3.ZERO, direction.normalized())
		for i in 30:
			await process_frame
		await RenderingServer.frame_post_draw
		images.append(vp.get_texture().get_image())

	var hair := 0
	var levels := PackedFloat32Array()
	var edge := 0
	var lit_edge := 0
	var front := images[0]
	for y in range(8, SIZE.y - 8, 2):
		for x in range(8, SIZE.x - 8, 2):
			if front.get_pixel(x, y).a < 0.5:
				continue
			hair += 1
			levels.append(_luminance(front.get_pixel(x, y)))
			# The outline: hair with no hair 6 pixels to one side or above.
			if front.get_pixel(x - 6, y).a < 0.1 or front.get_pixel(x + 6, y).a < 0.1 or front.get_pixel(x, y - 6).a < 0.1:
				edge += 1
				if _luminance(images[1].get_pixel(x, y)) > 0.02:
					lit_edge += 1
	_report(hair > 2000, "the hair covers %d sampled pixels" % hair)
	levels.sort()
	var middle := levels[levels.size() / 2] if hair else 1.0
	var highlight := levels[levels.size() * 99 / 100] if hair else 0.0
	_report(middle < 0.01 and highlight > 0.03, "lit from 45 degrees, the median is %.4f linear (under 0.01) and the highlight %.4f (over 0.03)" % [middle, highlight])
	var rim := 100.0 * lit_edge / maxf(edge, 1.0)
	_report(rim > 10.0, "lit from behind, %.1f%% of the outline is above 0.02 linear (over 10%%)" % rim)

	for mi: MeshInstance3D in ava.find_children("hair_strands*", "MeshInstance3D", true, false):
		mi.visible = false
	brows.visible = true
	cam.look_at_from_position(Vector3(0.0, 1.62, 3.0), Vector3(0, 1.62, 0.0))
	cam.fov = 8
	for i in 30:
		await process_frame
	await RenderingServer.frame_post_draw
	var far := vp.get_texture().get_image()
	var covered := 0
	var solid := 0
	for y in SIZE.y:
		for x in SIZE.x:
			var alpha := far.get_pixel(x, y).a
			if alpha > 0.1:
				covered += 1
				if alpha > 0.85:
					solid += 1
	var bars := 100.0 * solid / maxf(covered, 1.0)
	_report(covered > 200, "the eyebrows cover %d pixels from 3 m" % covered)
	_report(bars < 20.0, "from 3 m, %.1f%% of the eyebrows' pixels are all but opaque (under 20%%)" % bars)
	if OS.get_cmdline_user_args().size() > 0:
		front.save_png(OS.get_cmdline_user_args()[0] + "_front.png")
		images[1].save_png(OS.get_cmdline_user_args()[0] + "_back.png")
	print("DONE failures=%d" % failures)
	quit(1 if failures > 0 else 0)
