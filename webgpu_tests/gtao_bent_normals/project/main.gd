extends Node3D
# GTAO's bent normals and visibility bitmask (card 1134), on the GPU.
# A floor meets a wall under a sky that is red towards +X (away from the wall) and blue towards -X. A thin rod stands in
# front of a second wall, further along. Prints PASS or FAIL a check and GTAO_TEST_DONE <failures>.
# With "-- <dir> bench <off|bent|bitmask|both>" (and --gpu-profile) it times GTAO at 1920x1080 and the default quality
# instead, and prints BENCH {"gtao_ms": ..., "frame_ms": ...}.
# With "-- <dir>" the pictures are saved there as EXR. In a web export (run.sh --web) the same checks run in the page.

const RED_SKY := """
shader_type sky;
void sky() {
	COLOR = mix(vec3(0.05, 0.05, 1.0), vec3(1.0, 0.05, 0.05), clamp(EYEDIR.x * 1.5 + 0.5, 0.0, 1.0));
}
"""

var env: Environment
var cam: Camera3D
var failures := 0
var outdir := ""

func box(size: Vector3, pos: Vector3) -> void:
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.8, 0.8, 0.8)
	m.roughness = 1.0
	m.metallic_specular = 0.0
	var b := BoxMesh.new()
	b.size = size
	b.material = m
	var mi := MeshInstance3D.new()
	mi.mesh = b
	mi.position = pos
	mi.gi_mode = GeometryInstance3D.GI_MODE_STATIC
	add_child(mi)

func check(name: String, ok: bool, detail: String) -> void:
	print("PASS " if ok else "FAIL ", name, ": ", detail)
	if not ok:
		failures += 1

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		outdir = args[0]
		DirAccess.make_dir_recursive_absolute(outdir)
	box(Vector3(8, 0.2, 6), Vector3(1, -0.1, 0))
	box(Vector3(0.4, 1.6, 6), Vector3(-0.2, 0.8, 0))
	box(Vector3(4, 3, 0.2), Vector3(12, 1.5, -3.1))
	box(Vector3(0.06, 3, 0.06), Vector3(12, 1.5, -2.5))
	env = Environment.new()
	var sky := Sky.new()
	var shader := Shader.new()
	shader.code = RED_SKY
	var sm := ShaderMaterial.new()
	sm.shader = shader
	sky.sky_material = sm
	sky.process_mode = Sky.PROCESS_MODE_QUALITY
	env.sky = sky
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.ssao_enabled = true
	env.ssao_radius = 1.0
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	cam = Camera3D.new()
	cam.fov = 50.0
	add_child(cam)
	cam.make_current()
	get_viewport().use_hdr_2d = true
	if args.size() > 2 and args[1] == "bench":
		bench.call_deferred(args[2])
	else:
		run.call_deferred()

# Rendered at 1080p into a quarter size window, so copying the picture to a hidden display does not let the card clock down.
func bench(arm: String) -> void:
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	var window := get_tree().root
	window.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
	window.content_scale_size = Vector2i(1920, 1080)
	window.size = Vector2i(480, 270)
	RenderingServer.environment_set_ssao_method(RenderingServer.ENV_SSAO_METHOD_GTAO)
	ProjectSettings.set_setting("rendering/environment/ssao/bent_normals", arm == "bent" or arm == "both")
	ProjectSettings.set_setting("rendering/environment/ssao/visibility_bitmask", arm == "bitmask" or arm == "both")
	RenderingServer.viewport_set_measure_render_time(window.get_viewport_rid(), true)
	corner_view()
	for i in 200:
		await get_tree().process_frame
	var rd := RenderingServer.get_rendering_device()
	var gtao_ms := 0.0
	var frame_ms := 0.0
	var frames := 0
	for i in 1200:
		await RenderingServer.frame_post_draw
		for k in rd.get_captured_timestamps_count() - 1:
			if rd.get_captured_timestamp_name(k) == "Process GTAO":
				gtao_ms += (rd.get_captured_timestamp_gpu_time(k + 1) - rd.get_captured_timestamp_gpu_time(k)) / 1000000.0
				frame_ms += RenderingServer.viewport_get_measured_render_time_gpu(window.get_viewport_rid())
				frames += 1
	if frames == 0:
		print("FAILED no GTAO pass was timed (run with --gpu-profile)")
	else:
		print("BENCH ", JSON.stringify({"gtao_ms": gtao_ms / frames, "frame_ms": frame_ms / frames, "frames": frames, "adapter": RenderingServer.get_video_adapter_name()}))
	get_tree().quit(0 if frames else 1)

func setup(bent: bool, bitmask: bool, half: bool) -> void:
	ProjectSettings.set_setting("rendering/environment/ssao/bent_normals", bent)
	ProjectSettings.set_setting("rendering/environment/ssao/visibility_bitmask", bitmask)
	RenderingServer.environment_set_ssao_quality(RenderingServer.ENV_SSAO_QUALITY_HIGH, half, 0.5, 2, 50.0, 300.0)

func shot(name: String, frames := 20) -> Image:
	for i in frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var img: Image
	if OS.has_feature("web"):
		# A synchronous readback has nothing to give on the web.
		img = await RenderingServer.texture_2d_get_awaitable(get_viewport().get_texture().get_rid())
	else:
		img = get_viewport().get_texture().get_image()
	if outdir != "":
		img.save_exr(outdir.path_join(name + ".exr"))
	return img

# The mean of 5x5 pixels around where a world point shows.
func at(img: Image, point: Vector3) -> Color:
	var p := Vector2i(cam.unproject_position(point))
	var sum := Color(0, 0, 0)
	for y in range(-2, 3):
		for x in range(-2, 3):
			sum += img.get_pixel(p.x + x, p.y + y)
	return sum / 25.0

func red_share(c: Color) -> float:
	return c.r / maxf(c.r + c.b, 1e-5)

func max_difference(a: Image, b: Image) -> float:
	var most := 0.0
	for y in range(0, a.get_height(), 2):
		for x in range(0, a.get_width(), 2):
			var d := a.get_pixel(x, y) - b.get_pixel(x, y)
			most = maxf(most, maxf(absf(d.r), maxf(absf(d.g), absf(d.b))))
	return most

func corner_view() -> void:
	cam.look_at_from_position(Vector3(2.6, 2.0, 1.6), Vector3(0.5, 0.0, 0.0))

func rod_view() -> void:
	cam.look_at_from_position(Vector3(12, 1.5, 0.0), Vector3(12, 1.5, -3.0))

func run() -> void:
	RenderingServer.environment_set_ssao_method(RenderingServer.ENV_SSAO_METHOD_GTAO)
	var corner := Vector3(0.08, 0.0, 0.0)
	var open := Vector3(1.6, 0.0, 0.0)
	await shot("warm", 40)
	for half in [false, true]:
		var tag := "half" if half else "full"
		corner_view()
		setup(false, false, half)
		var off := await shot(tag + "_off")
		setup(true, false, half)
		var bent := await shot(tag + "_bent")
		var shift := red_share(at(bent, corner)) - red_share(at(off, corner))
		var open_shift := red_share(at(bent, open)) - red_share(at(off, open))
		check(tag + " bent normal takes the crease's light from the open side", shift > 0.04, "red share %+.3f in the corner" % shift)
		check(tag + " open floor keeps its light", absf(open_shift) < 0.01, "red share %+.3f" % open_shift)
		setup(true, true, half)
		var both := await shot(tag + "_bent_bitmask")
		var both_shift := red_share(at(both, corner)) - red_share(at(off, corner))
		check(tag + " bent normal with the bitmask", both_shift > 0.04, "red share %+.3f in the corner" % both_shift)
		setup(false, false, half)
		var again := await shot(tag + "_off_again")
		check(tag + " switched off again, the picture is as before", max_difference(off, again) < 0.01, "largest difference %.4f" % max_difference(off, again))

		# The occlusion itself, in the SSAO debug view.
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_SSAO
		var ao := await shot(tag + "_ao")
		var ao_corner := at(ao, corner).r
		setup(true, false, half)
		var ao_bent := await shot(tag + "_ao_bent")
		check(tag + " bent normals leave the occlusion unchanged", max_difference(ao, ao_bent) < 0.02, "largest difference %.4f" % max_difference(ao, ao_bent))
		rod_view()
		setup(false, false, half)
		var rod := await shot(tag + "_rod")
		setup(false, true, half)
		var rod_bitmask := await shot(tag + "_rod_bitmask")
		# The rod stands half a metre off the wall, further than the bitmask's quarter metre of thickness.
		var beside := Vector3(12.07, 1.5, -3.0)
		var clear := Vector3(13.0, 1.5, -3.0)
		var h := at(rod, beside).r
		var b := at(rod_bitmask, beside).r
		check(tag + " the rod darkens the wall beside it", h < 0.9 * at(rod, clear).r, "visibility %.3f beside, %.3f clear" % [h, at(rod, clear).r])
		check(tag + " the bitmask lets light behind the rod", b > h + 0.05, "visibility %.3f with the bitmask, %.3f without" % [b, h])
		check(tag + " the bitmask leaves the clear wall alone", absf(at(rod_bitmask, clear).r - at(rod, clear).r) < 0.02, "%.3f and %.3f" % [at(rod_bitmask, clear).r, at(rod, clear).r])
		corner_view()
		var corner_bitmask := await shot(tag + "_corner_ao_bitmask")
		print("INFO ", tag, " corner visibility: horizon search ", snappedf(ao_corner, 0.001), ", bitmask ", snappedf(at(corner_bitmask, corner).r, 0.001))
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_DISABLED

	# SDFGI's ambient light is read along the bent normal too (effects ahead of the GI pass).
	env.sdfgi_enabled = true
	env.sdfgi_min_cell_size = 0.1
	env.sdfgi_use_occlusion = true
	env.sdfgi_read_sky_light = true
	setup(false, false, false)
	var gi_off := await shot("sdfgi_off", 300)
	setup(true, false, false)
	var gi_bent := await shot("sdfgi_bent", 60)
	var gi_shift := red_share(at(gi_bent, corner)) - red_share(at(gi_off, corner))
	check("SDFGI ambient is read along the bent normal", gi_shift > 0.01, "red share %+.3f in the corner (%.3f without)" % [gi_shift, red_share(at(gi_off, corner))])
	setup(false, false, false)
	var gi_again := await shot("sdfgi_off_again", 60)
	check("SDFGI without bent normals again", absf(red_share(at(gi_again, corner)) - red_share(at(gi_off, corner))) < 0.01, "red share %.3f" % red_share(at(gi_again, corner)))
	print("GTAO_TEST_DONE ", failures)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.gtaoTestDone = true")
	else:
		get_tree().quit(1 if failures else 0)
