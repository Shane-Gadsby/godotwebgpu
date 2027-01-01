extends Node2D

# GPUParticles2D colliding with the 2D SDF (board task 1036), run by ../run_native.sh with --fixed-fps 60: a sheet of
# particles falls onto a flat occluder. Every one must still be falling with the others shortly before it lands (a wrong
# distance from the SDF catches some in mid air), and every one must still rest on it long after (a particle exactly
# touching must not be lost). The occluder's top is at y = 290. Prints PASS or FAIL lines and exits 1 on a failure.

const COUNT := 62

var failed := false

func _ready() -> void:
	var occluder := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(-200, -10), Vector2(200, -10), Vector2(200, 10), Vector2(-200, 10)])
	occluder.occluder = polygon
	occluder.position = Vector2(320, 300)
	add_child(occluder)

	var material := ParticleProcessMaterial.new()
	material.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_POINTS
	# A column each, at sixteen heights: whether a particle meets a wrong distance depends on where its steps land.
	var points := Image.create(COUNT, 1, false, Image.FORMAT_RGBF)
	for i in COUNT:
		points.set_pixel(i, 0, Color(-183.0 + 6.0 * i, -(i * 7 % 16), 0.0))
	material.emission_point_texture = ImageTexture.create_from_image(points)
	material.emission_point_count = COUNT
	material.gravity = Vector3(0, 200, 0)
	material.spread = 0.0
	material.initial_velocity_min = 0.0
	material.initial_velocity_max = 0.0
	material.collision_mode = ParticleProcessMaterial.COLLISION_RIGID
	material.collision_friction = 1.0
	material.collision_bounce = 0.0

	var particles := GPUParticles2D.new()
	particles.process_material = material
	particles.amount = 620
	particles.lifetime = 20.0
	particles.explosiveness = 1.0
	particles.use_fixed_seed = true
	particles.seed = 5
	particles.fixed_fps = 60
	particles.collision_base_size = 4.0
	particles.visibility_rect = Rect2(-400, -400, 800, 800)
	var dot := Image.create(3, 3, false, Image.FORMAT_RGBA8)
	dot.fill(Color.WHITE)
	particles.texture = ImageTexture.create_from_image(dot)
	particles.position = Vector2(320, 80)
	add_child(particles)

	await check(84, 250, 290, "falling together before landing")
	await check(66, 280, 290, "all at rest on the occluder")
	get_tree().quit(1 if failed else 0)

# After p_frames more frames, every column with a particle has it between y p_top and p_bottom, and there are as many as
# were seen in the first check.
var columns_expected := 0

func check(p_frames: int, p_top: int, p_bottom: int, p_what: String) -> void:
	for i in p_frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	var columns := 0
	var outside := 0
	var was_lit := false
	for x in image.get_width():
		var lit := false
		for y in image.get_height():
			if image.get_pixel(x, y).r > 0.9:
				lit = true
				if y < p_top or y > p_bottom:
					outside += 1
		if lit and not was_lit:
			columns += 1
		was_lit = lit
	if columns_expected == 0:
		columns_expected = columns
	var ok := columns >= 48 and columns == columns_expected and outside == 0
	failed = failed or not ok
	print("%s particles %s: %d columns (want %d), %d pixels outside y %d..%d" % ["PASS" if ok else "FAIL", p_what, columns, columns_expected, outside, p_top, p_bottom])
