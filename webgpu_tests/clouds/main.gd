extends Node3D
# Volumetric clouds (webgpu_notes/TASKS.md section 2.80), native Vulkan Forward+: checks, stills, a clip and the frame time.
# Run with run.sh (checks and stills), bench.sh (frame time) or clip.sh (the video). Arguments after "--":
#   --out=<dir>         where PNGs and frames go (default user://shots)
#   --bench             frame time per sky and quality instead of the checks
#   --bench-quality=N   with --bench: only this quality (1 Low .. 4 Ultra)
#   --shots=<quality>   the overcast and cumulus stills at one quality (1..4)
#   --clip              a pan under a drifting overcast, one PNG a frame (with --shots=<quality>, default Ultra)

var out_dir := "user://shots"
var bench := false
var bench_quality := 0
var shots_quality := 0
var clip := false
var failures := 0
var env: Environment
var sun: DirectionalLight3D
var cam: Camera3D
var ground: MeshInstance3D
var props: Node3D

const LOW := 1
const MEDIUM := 2
const HIGH := 3
const ULTRA := 4

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a == "--bench":
			bench = true
		elif a.begins_with("--bench-quality="):
			bench_quality = int(a.substr(16))
		elif a.begins_with("--shots="):
			shots_quality = int(a.substr(8))
		elif a == "--clip":
			clip = true
	DirAccess.make_dir_recursive_absolute(out_dir)
	_build()
	if bench:
		await _run_bench()
	elif clip:
		await _run_clip()
	elif shots_quality > 0:
		await _run_shots()
	else:
		await _run_checks()
	get_tree().quit(1 if failures > 0 else 0)

func _build() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_SKY # No Sky: the atmosphere draws it.
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.atmosphere_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 3000.0
	sun.light_angular_distance = 0.0
	add_child(sun)
	cam = Camera3D.new()
	cam.position = Vector3(0, 2, 0)
	cam.far = 200000.0
	add_child(cam)
	ground = MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60000, 60000)
	ground.mesh = pm
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.25, 0.3, 0.2)
	gm.roughness = 1.0
	ground.material_override = gm
	add_child(ground)
	props = Node3D.new()
	add_child(props)
	for i in 40:
		var b := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(60, 150 + 40 * (i % 5), 60)
		b.mesh = bm
		var m := StandardMaterial3D.new()
		m.albedo_color = Color(0.55, 0.55, 0.6)
		b.material_override = m
		var a := TAU * float(i) / 40.0
		var dist := 600.0 + 700.0 * i
		b.position = Vector3(sin(a) * dist, bm.size.y * 0.5, -cos(a) * dist)
		props.add_child(b)

func _dir(elevation: float, azimuth := 0.0) -> Vector3:
	var el := deg_to_rad(elevation)
	var az := deg_to_rad(azimuth)
	return Vector3(sin(az) * cos(el), sin(el), -cos(az) * cos(el))

func _aim_light(l: Light3D, elevation: float, azimuth := 0.0) -> void:
	var d := _dir(elevation, azimuth)
	l.basis = Basis.looking_at(-d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _look(elevation: float, azimuth := 0.0, fov := 75.0) -> void:
	cam.fov = fov
	cam.rotation = Vector3.ZERO
	var d := _dir(elevation, azimuth)
	cam.look_at(cam.position + d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

# The two skies the numbers and the looks are taken on: an overcast deck (TASKS 2.80, the overcast: 92 % coverage, a low
# type, 1800 m thick from 1400 m) and the default cumulus. kind "none" is no clouds.
func _sky(kind: String, quality: int, wind := 0.0) -> void:
	env.volumetric_clouds_wind_speed = wind
	env.volumetric_clouds_enabled = kind != "none"
	if kind == "overcast":
		env.volumetric_clouds_coverage = 0.92
		env.volumetric_clouds_type = 0.35
		env.volumetric_clouds_altitude = 1400.0
		env.volumetric_clouds_thickness = 1800.0
	elif kind == "cumulus":
		env.volumetric_clouds_coverage = 0.5
		env.volumetric_clouds_type = 0.6
		env.volumetric_clouds_altitude = 2000.0
		env.volumetric_clouds_thickness = 2500.0
	RenderingServer.environment_set_volumetric_clouds_quality(quality)
	_aim_light(sun, 28.0, 40.0)
	ground.visible = true
	props.visible = true
	cam.position = Vector3(0, 2, 0)

func _settle(frames := 40) -> void:
	for i in frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw

func _shot(name: String) -> Image:
	await _settle()
	var img := get_viewport().get_texture().get_image()
	img.save_png(out_dir.path_join(name + ".png"))
	return img

func _lum(c: Color) -> float:
	return c.r * 0.2126 + c.g * 0.7152 + c.b * 0.0722

func _mean(img: Image, r: Rect2i) -> float:
	var s := 0.0
	var n := 0
	for y in range(r.position.y, r.end.y, 2):
		for x in range(r.position.x, r.end.x, 2):
			s += _lum(img.get_pixel(x, y))
			n += 1
	return s / float(max(n, 1))

func _check(name: String, ok: bool, info := "") -> void:
	if not ok:
		failures += 1
	print("CHECK ", "pass " if ok else "fail ", name, " ", info)

# --- Checks and stills ---

func _run_checks() -> void:
	_check("supported", RenderingServer.is_volumetric_clouds_supported())
	get_viewport().size = Vector2i(1280, 720)
	var sky_rect := Rect2i(0, 0, 1280, 300)
	for kind in ["overcast", "cumulus"]:
		_sky("none", MEDIUM)
		_look(35.0, 0.0)
		var bare := await _shot("%s_none" % kind)
		var bare_lum := _mean(bare, sky_rect)
		var by_quality := {}
		for q in [LOW, MEDIUM, HIGH, ULTRA]:
			_sky(kind, q)
			_look(35.0, 0.0)
			var img := await _shot("%s_q%d" % [kind, q])
			var lum := _mean(img, sky_rect)
			by_quality[q] = lum
			_check("%s q%d draws clouds" % [kind, q], absf(lum - bare_lum) > 0.01 * maxf(bare_lum, 0.01) and lum > 0.0 and is_finite(lum), "sky mean %.4f, without clouds %.4f" % [lum, bare_lum])
		# The levels are the same sky at different costs: its mean brightness must not wander between them.
		_check("%s qualities agree" % kind, absf(by_quality[ULTRA] - by_quality[MEDIUM]) < 0.15 * by_quality[MEDIUM], "ultra %.4f medium %.4f" % [by_quality[ULTRA], by_quality[MEDIUM]])
	print("CLOUDS_DONE failures=", failures)

func _run_shots() -> void:
	get_viewport().size = Vector2i(1280, 720)
	for kind in ["overcast", "cumulus"]:
		_sky(kind, shots_quality)
		for view in [[35.0, 0.0], [12.0, 120.0]]:
			_look(view[0], view[1])
			await _shot("%s_el%d" % [kind, int(view[0])])
	print("CLOUDS_SHOTS_DONE")

func _run_clip() -> void:
	# A slow pan under a drifting deck, one PNG a frame (run with --fixed-fps 30), assembled by clip.sh.
	get_viewport().size = Vector2i(1280, 720)
	_sky("overcast", shots_quality if shots_quality > 0 else ULTRA, 60.0)
	for i in 60:
		_look(30.0, -30.0)
		await get_tree().process_frame
	var frames := 240
	for i in frames:
		_look(30.0, -30.0 + 60.0 * float(i) / frames)
		await get_tree().process_frame
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(out_dir.path_join("f%04d.png" % i))
	print("CLOUDS_CLIP_DONE")

# --- Frame time ---
# 1920 x 1080 shown in a quarter size window (TASKS.md trap 126: a full size window on Xvfb measures the copy), the mean of the
# GPU time over 150 frames after 30 of warm-up (no readback in between, so none to skip). The camera turns every frame so
# nothing is cached. A real frame's worth of other work in every arm keeps the GPU at its boost clock (trap 128).
# bench.sh interleaves processes (binaries) round by round; the arms run in a fixed order inside one.

func _bench_base() -> void:
	env.ssao_enabled = true
	env.ssil_enabled = true
	env.ssr_enabled = true
	env.glow_enabled = true
	env.sdfgi_enabled = true
	env.atmosphere_aerial_distance_scale = 4.0

func _measure(vp: RID, frames: int) -> float:
	var yaw := 0.0
	for i in 30:
		yaw += 0.01
		cam.rotation = Vector3(0.45, yaw, 0)
		await get_tree().process_frame
	var total := 0.0
	for i in frames:
		yaw += 0.01
		cam.rotation = Vector3(0.45, yaw, 0)
		await get_tree().process_frame
		total += RenderingServer.viewport_get_measured_render_time_gpu(vp)
	return total / frames

func _run_bench() -> void:
	var win := get_window()
	win.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
	win.content_scale_size = Vector2i(1920, 1080)
	win.size = Vector2i(480, 270)
	await get_tree().process_frame
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	_bench_base()
	var qualities := [LOW, MEDIUM, HIGH, ULTRA] if bench_quality == 0 else [bench_quality]
	_sky("none", MEDIUM, 10.0)
	print("CLOUDBENCH none %.4f" % await _measure(vp, 150))
	for kind in ["cumulus", "overcast"]:
		for q in qualities:
			_sky(kind, q, 10.0)
			print("CLOUDBENCH %s q%d %.4f" % [kind, q, await _measure(vp, 150)])
	# Where the time goes, from the renderer's own timestamps (the overcast at the last quality asked for).
	var rd := RenderingServer.get_rendering_device()
	_sky("overcast", qualities[qualities.size() - 1], 10.0)
	var yaw := 0.0
	var spans := {}
	var counted := 0
	for i in 150:
		yaw += 0.01
		cam.rotation = Vector3(0.45, yaw, 0)
		await get_tree().process_frame
		if i < 30:
			continue
		var n := rd.get_captured_timestamps_count()
		for k in range(1, n):
			var key: String = rd.get_captured_timestamp_name(k - 1) + " -> " + rd.get_captured_timestamp_name(k)
			if key.contains("Volumetric Clouds"):
				spans[key] = spans.get(key, 0.0) + (rd.get_captured_timestamp_gpu_time(k) - rd.get_captured_timestamp_gpu_time(k - 1)) / 1000.0
		counted += 1
	var line := "CLOUDPASSES:"
	for key in spans:
		line += " [%s %.3f ms]" % [key, spans[key] / counted]
	print(line)
	print("CLOUDBENCH_DONE")
