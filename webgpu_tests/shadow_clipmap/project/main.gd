extends Node3D
# Shadow clipmap test scene (webgpu_notes/TASKS.md 2.89). Run through ../run.sh.
#
# A flat white ground and one long thin wall (40 m tall, along z) lit by a sun that travels along -x, so the wall's shadow
# is a strip whose far edge is a straight line along z at a known world x. The camera looks along -z, a few degrees
# down; every row of the picture sees that edge at another distance, and the analytic projection of the edge says
# where it has to be. How far the shadow edge strays from it, per row and over many frames, is what is measured:
#   edge   a camera that sweeps sideways in fractions of a texel (and, with --dz, flies forward at speed):
#          bias and shimmer of the edge per distance range, steps between neighbouring rows (seams), GPU time.
#   bench  the same flight without reading anything back: p10 of the measured GPU time.
#   shots  stills at the heights in --heights.
#   info   prints what the clipmap did (RenderingServer.viewport_get_shadow_clipmap_info()).
#   climb  the edge measurement while the camera climbs (--climb metres a frame): the depth ranges of the levels move.
#   dyn    a box that moves across pages and stops: --role=A moves it, --role=B puts it where A has it from the start;
#          the pictures are saved (--out) and compared by mode=cmp: a cache that is right shows no ghost, none missing.
#   light  the sun turns --degrees: --role=A turns it after a warm up, --role=B starts turned; same comparison.
#   near   how many near levels stay in use (High and Ultra): from 40 m up, where no pixel is near enough to use one, and
#          from 0.6 m looking down, where both are; with --msaa=1 from a multisampled depth buffer.
#   slab   a thin slab with the sun behind it: the light that comes through it (subsurface transmittance), and the
#          thickness read back from that light, for slabs of 2 to 20 mm seen from 0.35, 1 and 3 m, the slab standing
#          still, moving and skinned (both are drawn into the dynamic layer).
#   cmp    compares two pictures (--a, --b): mean absolute luma difference and pixels differing by more than 0.03.

const SUN_ELEVATION := 35.0
const WALL_HEIGHT := 40.0
const WALL_HALF_WIDTH := 0.5
const FOCAL_PX := 640.0 # 90 degrees across a 1280 pixel wide picture.

var args := {}
var cam: Camera3D
var sun: DirectionalLight3D
var edge_x := 0.0
var clipmap_supported := false


func arg(name: String, default: Variant) -> Variant:
	if not args.has(name):
		return default
	return type_convert(args[name], typeof(default))


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--") and "=" in a:
			args[a.substr(2, a.find("=") - 2)] = a.substr(a.find("=") + 1)
	var quality: int = arg("quality", 0)
	clipmap_supported = RenderingServer.has_method("is_shadow_clipmap_supported") and RenderingServer.call("is_shadow_clipmap_supported")
	if quality > 0:
		if not clipmap_supported:
			print("RESULT unsupported")
			get_tree().quit(2)
			return
		get_viewport().set("shadow_clipmap_quality", quality)
	if str(arg("mode", "edge")) == "floor":
		if args.has("light"):
			await _run_floor_positional()
		else:
			await _run_floor()
		get_tree().quit()
		return
	if str(arg("mode", "edge")) == "slab":
		await _run_slab()
		get_tree().quit()
		return
	_build()
	await get_tree().process_frame
	match str(arg("mode", "edge")):
		"edge":
			await _run_edge()
		"bench":
			await _run_bench()
		"shots":
			await _run_shots()
		"climb":
			await _run_climb()
		"dyn":
			await _run_dyn()
		"light":
			await _run_light()
		"cmp":
			_run_cmp()
		"near":
			await _run_near()
		_:
			await _run_info()
	get_tree().quit()


func _build() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.3, 0.45, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(1, 1, 1)
	env.ambient_light_energy = 0.2
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	sun = DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.0
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	sun.directional_shadow_max_distance = arg("maxdist", 4000.0)
	sun.directional_shadow_split_1 = 0.04 # The racing game's cascades.
	sun.directional_shadow_split_2 = 0.14
	sun.directional_shadow_split_3 = 0.4
	sun.shadow_blur = 1.0
	sun.shadow_bias = arg("bias", sun.shadow_bias)
	sun.shadow_normal_bias = arg("normal-bias", sun.shadow_normal_bias)
	add_child(sun)
	var e := deg_to_rad(SUN_ELEVATION)
	sun.look_at_from_position(Vector3.ZERO, Vector3(-cos(e), -sin(e), 0), Vector3.UP)
	edge_x = -(WALL_HALF_WIDTH + WALL_HEIGHT / tan(e))

	var white := StandardMaterial3D.new()
	white.albedo_color = Color(0.8, 0.8, 0.8)
	white.roughness = 1.0
	white.metallic_specular = 0.0
	var ground := MeshInstance3D.new()
	var gm := BoxMesh.new()
	gm.size = Vector3(40000, 1, 40000)
	ground.mesh = gm
	ground.material_override = white
	ground.position = Vector3(0, -0.5, 0)
	ground.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(ground)

	var wall := MeshInstance3D.new()
	var wm := BoxMesh.new()
	wm.size = Vector3(WALL_HALF_WIDTH * 2.0, WALL_HEIGHT, 60000)
	wall.mesh = wm
	wall.material_override = white
	wall.position = Vector3(0, WALL_HEIGHT * 0.5, 0)
	add_child(wall)

	cam = Camera3D.new()
	cam.keep_aspect = Camera3D.KEEP_WIDTH
	cam.fov = 90.0
	cam.near = 0.05
	cam.far = 40000.0
	add_child(cam)
	cam.current = true


# The camera for frame i: height, pitch (degrees down), lateral offset of the edge from the camera.
func _place(i: int, height: float, pitch: float, lateral: float, step: float, dz: float) -> Vector3:
	var pos := Vector3(edge_x + lateral + step * float(i), height, -dz * float(i))
	cam.global_transform = Transform3D(Basis.from_euler(Vector3(deg_to_rad(-pitch), 0, 0)), pos)
	return pos


func _luma(img: Image, x: int, y: int) -> float:
	var c := img.get_pixel(x, y)
	return c.r * 0.3 + c.g * 0.59 + c.b * 0.11


# Row v of the picture sees the ground at this depth (along the camera's axis), for a camera at height h pitched alpha.
func _ground_depth(v: float, h: float, alpha: float) -> float:
	var dv := v - 360.0
	var denom := -(dv * cos(alpha) + FOCAL_PX * sin(alpha))
	if absf(denom) < 1e-6:
		return INF
	var z := h * (FOCAL_PX * cos(alpha) - dv * sin(alpha)) / denom
	return h * sin(alpha) - z * cos(alpha)


func _edge_at_row(img: Image, v: int, expected_u: float) -> float:
	var w := 14
	var x0 := int(floor(expected_u))
	if x0 - w < 0 or x0 + w >= img.get_width() - 1:
		return NAN
	var lit := 0.0
	var dark := 0.0
	for k in range(4):
		lit += _luma(img, x0 - w + k, v)
		dark += _luma(img, x0 + w - 1 - k, v)
	lit /= 4.0
	dark /= 4.0
	if lit - dark < 0.05:
		return NAN # no edge here: lit both sides (beyond the shadows) or dark both sides
	var mid := (lit + dark) * 0.5
	var prev := _luma(img, x0 - w, v)
	for x in range(x0 - w + 1, x0 + w):
		var cur := _luma(img, x, v)
		if prev >= mid and cur < mid:
			return float(x - 1) + 0.5 + (prev - mid) / (prev - cur)
		prev = cur
	return NAN


func _run_edge() -> void:
	var height: float = arg("height", 2.0)
	var pitch: float = arg("pitch", 3.0)
	var lateral: float = arg("lateral", 6.0)
	var frames: int = arg("frames", 300)
	var warmup: int = arg("warmup", 150)
	var step: float = arg("step", 0.0123)
	var dz: float = arg("dz", 0.0)
	var offset: float = arg("expect-offset", 0.0) # A control: pretend the edge belongs this many metres off.
	var alpha := deg_to_rad(pitch)
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)

	# The rows to look at (every 4th of the lower picture), and their depth and ground distance.
	# Rows chosen by distance, 6 to a doubling from 4 m to 3 km, so the far ranges get as many as the near ones.
	var rows: Array[int] = []
	var ground_z := -4.0
	while ground_z > -3200.0:
		var vy := -height * cos(alpha) - ground_z * sin(alpha)
		var dpt := height * sin(alpha) - ground_z * cos(alpha)
		var row := int(round(360.0 - FOCAL_PX * vy / dpt))
		if row >= 0 and row < 720 and (rows.is_empty() or rows[rows.size() - 1] != row):
			rows.append(row)
		ground_z *= pow(2.0, 1.0 / 6.0)
	var residual := {} # row -> PackedFloat32Array of (detected - expected) in pixels
	var depth := {}
	for v in rows:
		residual[v] = PackedFloat32Array()
		depth[v] = _ground_depth(float(v), height, alpha)

	var gpu := PackedFloat32Array()
	for i in range(-warmup, frames):
		var pos := _place(maxi(i, 0), height, pitch, lateral, step, dz)
		await RenderingServer.frame_post_draw
		if i < 0:
			continue
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
		var img := get_viewport().get_texture().get_image()
		for v in rows:
			var d: float = depth[v]
			if d < 0.3 or d > 20000.0 or is_inf(d):
				residual[v].append(NAN)
				continue
			var expected_u := 640.0 + FOCAL_PX * (edge_x + offset - pos.x) / d
			var u := _edge_at_row(img, v, expected_u)
			residual[v].append(NAN if is_nan(u) else u - expected_u)

	# Per row: mean and spread over the frames, in metres on the ground (a pixel is depth / focal long).
	var buckets := [3.0, 10.0, 30.0, 100.0, 300.0, 1000.0, 3000.0, 20000.0]
	var stats: Array = []
	for b in range(buckets.size() - 1):
		stats.append({"n": 0, "std": 0.0, "bias": 0.0, "max": 0.0, "px_std": 0.0, "step": 0.0, "step_n": 0, "miss": 0, "rows": 0})
	var prev_bias := NAN
	var prev_bucket := -1
	for v in rows:
		var d: float = depth[v]
		var bucket := -1
		for b in range(buckets.size() - 1):
			if d >= buckets[b] and d < buckets[b + 1]:
				bucket = b
		if bucket < 0:
			continue
		var series: PackedFloat32Array = residual[v]
		var sum := 0.0
		var n := 0
		for x in series:
			if not is_nan(x):
				sum += x
				n += 1
		stats[bucket]["rows"] += 1
		stats[bucket]["miss"] += series.size() - n
		if n < series.size() / 2:
			continue
		var mean := sum / float(n)
		var ss := 0.0
		var worst := 0.0
		for x in series:
			if not is_nan(x):
				ss += (x - mean) * (x - mean)
				worst = maxf(worst, absf(x - mean))
		var sd := sqrt(ss / float(n))
		var m_per_px := d / FOCAL_PX
		var s: Dictionary = stats[bucket]
		s["n"] += 1
		s["std"] += sd * m_per_px
		s["px_std"] += sd
		s["bias"] += mean * m_per_px
		s["max"] = maxf(s["max"], worst * m_per_px)
		# Seams: how far this row's mean sits from the previous row's, in metres (a smooth edge moves in px by a little).
		if not is_nan(prev_bias) and prev_bucket == bucket:
			s["step"] += absf(mean * m_per_px - prev_bias)
			s["step_n"] += 1
		prev_bias = mean * m_per_px
		prev_bucket = bucket
	# Seams: the second difference of the mean residual (pixels) between neighbouring rows. Rows are 12 percent apart in
	# distance, so the edge's error moves smoothly; a step (one level's bias against the next's) is a seam.
	var means: Array = []
	for v in rows:
		var series2: PackedFloat32Array = residual[v]
		var sum2 := 0.0
		var n2 := 0
		for x in series2:
			if not is_nan(x):
				sum2 += x
				n2 += 1
		if n2 >= series2.size() / 2 and depth[v] >= 8.0 and depth[v] < 3000.0:
			means.append([depth[v], sum2 / float(n2)])
	var seam_px := 0.0
	var seam_at := 0.0
	for k in range(1, means.size() - 1):
		var jump: float = absf(means[k][1] - 0.5 * (means[k - 1][1] + means[k + 1][1]))
		if jump > seam_px:
			seam_px = jump
			seam_at = means[k][0]
	print("EDGE seams: worst second difference %.3f px at depth %.0f m (rows %d)" % [seam_px, seam_at, means.size()])
	gpu.sort()
	var gpu_p10 := gpu[int(gpu.size() * 0.1)] if gpu.size() > 0 else 0.0
	print("EDGE height=%.1f pitch=%.1f lateral=%.1f step=%.4f dz=%.2f quality=%d frames=%d gpu_p10_ms=%.3f" % [height, pitch, lateral, step, dz, int(arg("quality", 0)), frames, gpu_p10])
	for b in range(buckets.size() - 1):
		var s: Dictionary = stats[b]
		if s["n"] == 0:
			continue
		print("EDGE   depth %5.0f-%5.0f m: rows=%d  shimmer_std=%.4f m (%.3f px)  bias=%+.4f m  worst=%.4f m  row_step=%.4f m  missed=%d" % [
			buckets[b], buckets[b + 1], s["n"], s["std"] / s["n"], s["px_std"] / s["n"], s["bias"] / s["n"], s["max"], s["step"] / maxf(s["step_n"], 1), s["miss"]])
	_print_info()
	if args.has("out"):
		var f := FileAccess.open(str(args["out"]), FileAccess.WRITE)
		var dump := {}
		for v in rows:
			dump[str(v)] = {"depth": depth[v], "residual": Array(residual[v])}
		f.store_string(JSON.stringify(dump))


func _print_info() -> void:
	if clipmap_supported and RenderingServer.has_method("viewport_get_shadow_clipmap_info"):
		var info: Dictionary = RenderingServer.call("viewport_get_shadow_clipmap_info", get_viewport().get_viewport_rid())
		if not info.is_empty():
			print("INFO ", JSON.stringify(info))


func _run_bench() -> void:
	var height: float = arg("height", 2.0)
	var pitch: float = arg("pitch", 3.0)
	var lateral: float = arg("lateral", 6.0)
	var frames: int = arg("frames", 600)
	var warmup: int = arg("warmup", 200)
	var dz: float = arg("dz", 2.08) # 250 m/s at 120 fps
	var step: float = arg("step", 0.0)
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var gpu := PackedFloat32Array()
	var cpu := PackedFloat32Array()
	for i in range(-warmup, frames):
		_place(maxi(i, 0) if i >= 0 else 0, height, pitch, lateral, step, dz)
		await RenderingServer.frame_post_draw
		if i >= 0:
			gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
			cpu.append(RenderingServer.viewport_get_measured_render_time_cpu(vp))
	gpu.sort()
	cpu.sort()
	print("RESULT quality=%d dz=%.2f gpu_p10=%.3f gpu_p50=%.3f gpu_p90=%.3f cpu_p50=%.3f" % [int(arg("quality", 0)), dz, gpu[int(gpu.size() * 0.1)], gpu[int(gpu.size() * 0.5)], gpu[int(gpu.size() * 0.9)], cpu[int(cpu.size() * 0.5)]])
	_print_info()


func _run_shots() -> void:
	var out: String = str(arg("out", "/tmp"))
	DirAccess.make_dir_recursive_absolute(out)
	var pitch: float = arg("pitch", 3.0)
	for hs in str(arg("heights", "2,30,300")).split(","):
		var h := float(hs)
		for i in range(int(arg("warmup", 200))):
			_place(0, h, pitch, 6.0, 0.0, 0.0)
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		var path := "%s/shot_q%d_h%d.png" % [out, int(arg("quality", 0)), int(h)]
		img.save_png(path)
		print("saved ", path)


func _run_info() -> void:
	# How long a cold start takes: frames until every page of every level is drawn, and the worst frame on the way.
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var worst := 0.0
	var filled := -1
	for i in range(300):
		_place(i, 2.0, 3.0, 6.0, 0.05, 0.0)
		await RenderingServer.frame_post_draw
		worst = maxf(worst, RenderingServer.viewport_get_measured_render_time_gpu(vp))
		if clipmap_supported and filled < 0 and i > 2:
			var info: Dictionary = RenderingServer.call("viewport_get_shadow_clipmap_info", vp)
			if not info.is_empty() and int(info["pages_invalid"]) == 0:
				filled = i
	print("FILL every page drawn after %d frames, worst GPU frame while filling %.2f ms" % [filled, worst])
	_print_info()


func _run_climb() -> void:
	var pitch: float = arg("pitch", 3.0)
	var lateral: float = arg("lateral", 6.0)
	var frames: int = arg("frames", 400)
	var warmup: int = arg("warmup", 300)
	var climb: float = arg("climb", 1.5) # metres a frame (180 m/s at 120 Hz)
	var height: float = arg("height", 2.0)
	var alpha := deg_to_rad(pitch)
	var buckets := [3.0, 10.0, 30.0, 100.0, 300.0, 1000.0, 3000.0]
	var sums := []
	for b in range(buckets.size() - 1):
		sums.append({"n": 0, "px_abs": 0.0, "px_max": 0.0})
	var rows: Array[int] = []
	for v in range(40, 700, 6):
		rows.append(v)
	for i in range(-warmup, frames):
		var h := height + climb * float(maxi(i, 0))
		var pos := _place(maxi(i, 0), h, pitch, lateral, 0.0, 0.0)
		pos.y = h
		await RenderingServer.frame_post_draw
		if i < 0 or i % 3 != 0:
			continue
		var img := get_viewport().get_texture().get_image()
		for v in rows:
			var d := _ground_depth(float(v), h, alpha)
			if d < 3.0 or d > 3000.0 or is_inf(d):
				continue
			var expected_u := 640.0 + FOCAL_PX * (edge_x - pos.x) / d
			var u := _edge_at_row(img, v, expected_u)
			if is_nan(u):
				continue
			# What matters is that the edge is where it was a frame ago: the bias in pixels of this depth against the
			# one the same depth had at the start (about 2 texels).
			var bucket := -1
			for b in range(buckets.size() - 1):
				if d >= buckets[b] and d < buckets[b + 1]:
					bucket = b
			if bucket >= 0:
				var res := absf(u - expected_u)
				sums[bucket]["n"] += 1
				sums[bucket]["px_abs"] += res
				sums[bucket]["px_max"] = maxf(sums[bucket]["px_max"], res)
	print("CLIMB climb=%.2f m/frame quality=%d" % [climb, int(arg("quality", 0))])
	for b in range(buckets.size() - 1):
		var c: Dictionary = sums[b]
		if c["n"] > 0:
			print("CLIMB   depth %5.0f-%5.0f m: samples=%d mean |edge error| = %.2f px, worst = %.2f px" % [buckets[b], buckets[b + 1], c["n"], c["px_abs"] / c["n"], c["px_max"]])
	_print_info()


# The moving box: starts at (20, 5, -70) on the lit side of the wall, moves +x, 0.5 m a frame for 60 frames, then stands still.
var mover: MeshInstance3D


func _mover_position(frame: int) -> Vector3:
	return Vector3(20.0 + 0.5 * float(mini(frame, 60)), 5.0, -70.0)


func _build_mover() -> void:
	mover = MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(4, 4, 4)
	mover.mesh = bm
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.8, 0.3, 0.2)
	mover.material_override = mat
	add_child(mover)


func _save(name: String) -> void:
	var out: String = str(arg("out", "/tmp"))
	DirAccess.make_dir_recursive_absolute(out)
	var img := get_viewport().get_texture().get_image()
	img.save_png("%s/%s_q%d.png" % [out, name, int(arg("quality", 0))])
	print("saved %s/%s_q%d.png" % [out, name, int(arg("quality", 0))])


func _run_dyn() -> void:
	# Camera over the ground the box crosses.
	var role := str(arg("role", "A"))
	var at: int = arg("at", 40) # frame of the moving picture
	_build_mover()
	cam.global_position = Vector3(35, 40, 0)
	cam.look_at(Vector3(35, 0, -70), Vector3.UP)
	if role == "B":
		# The box where A has it at frame `at`, from the first frame; the clipmap never sees it move.
		mover.position = _mover_position(at)
		for i in range(400):
			await RenderingServer.frame_post_draw
		_save("dyn_fresh_%d" % at)
		return
	var warm: int = arg("warmup", 300)
	for i in range(warm):
		mover.position = _mover_position(0)
		await RenderingServer.frame_post_draw
	for i in range(0, 61 + 210):
		mover.position = _mover_position(i)
		await RenderingServer.frame_post_draw
		if i == at:
			_save("dyn_moving_%d" % at)
		if i == 63:
			_save("dyn_rest_3")
		if i == 60 + 200:
			_save("dyn_rest_200")
	_print_info()


func _run_light() -> void:
	var role := str(arg("role", "A"))
	var degrees: float = arg("degrees", 4.0)
	_build_mover()
	mover.position = _mover_position(60)
	cam.global_position = Vector3(35, 40, 0)
	cam.look_at(Vector3(35, 0, -70), Vector3.UP)
	var e := deg_to_rad(SUN_ELEVATION + degrees)
	var turned := Vector3(-cos(e), -sin(e), 0)
	var e0 := deg_to_rad(SUN_ELEVATION)
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	if role == "B":
		sun.look_at_from_position(Vector3.ZERO, turned, Vector3.UP)
		for i in range(500):
			await RenderingServer.frame_post_draw
		_save("light_fresh")
		return
	for i in range(300):
		await RenderingServer.frame_post_draw
	sun.look_at_from_position(Vector3.ZERO, turned, Vector3.UP)
	var worst_gpu := 0.0
	var worst_frame := 0
	var gpu_before := 0.0
	for i in range(500):
		await RenderingServer.frame_post_draw
		var g := RenderingServer.viewport_get_measured_render_time_gpu(vp)
		if i < 3:
			gpu_before = maxf(gpu_before, g)
		if g > worst_gpu:
			worst_gpu = g
			worst_frame = i
		if i == 2:
			_save("light_turn_3")
	print("LIGHT turned %.1f degrees: worst GPU frame %.2f ms (frame %d after the turn)" % [degrees, worst_gpu, worst_frame])
	_print_info()
	_save("light_settled")


func _run_cmp() -> void:
	var a := Image.load_from_file(str(arg("a", "")))
	var b := Image.load_from_file(str(arg("b", "")))
	if a == null or b == null or a.get_size() != b.get_size():
		print("CMP error: pictures missing or of different sizes")
		return
	var sum := 0.0
	var count := 0
	for y in range(a.get_height()):
		for x in range(a.get_width()):
			var d := absf(_luma(a, x, y) - _luma(b, x, y))
			sum += d
			if d > 0.03:
				count += 1
	print("CMP %s vs %s: mean |luma difference| = %.5f, pixels differing by more than 0.03 = %d" % [str(arg("a", "")).get_file(), str(arg("b", "")).get_file(), sum / float(a.get_width() * a.get_height()), count])


# A plain floor under the sun with nothing to cast on it: whatever the sun's shadow takes away from it is the floor
# shadowing itself. Each case is the picture with the sun's shadow against the same picture without it, at several sun
# heights, with the light's default biases and with the low ones a small room wants (0.03, 1.0).
func _run_floor() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.0, 0.0, 0.0)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.light_energy = 1.0
	sun.directional_shadow_max_distance = arg("maxdist", 30.0)
	sun.light_angular_distance = arg("size", 0.0) # A sized sun traces the map (task 1131).
	add_child(sun)
	var white := StandardMaterial3D.new()
	white.albedo_color = Color(0.8, 0.8, 0.8)
	white.roughness = 1.0
	white.metallic_specular = 0.0
	var slab := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(80, 0.2, 80)
	box.material = white
	slab.mesh = box
	slab.position.y = -0.1
	add_child(slab)
	cam = Camera3D.new()
	cam.fov = 60.0
	add_child(cam)
	cam.make_current()
	var bias_sets := {"default": [0.1, 2.0], "room": [0.03, 1.0]}
	var views := {"near": [Vector3(0.3, 1.6, 0.4), Vector3(-0.8, 0.0, -1.2)], "far": [Vector3(0.3, 1.6, 0.4), Vector3(-5.0, 0.0, -8.0)]}
	for elevation: float in [15.0, 30.0, 44.0, 70.0]:
		var e := deg_to_rad(elevation)
		sun.look_at_from_position(Vector3.ZERO, Vector3(-cos(e) * 0.958, -sin(e), cos(e) * 0.287), Vector3.UP)
		for view: String in views:
			cam.look_at_from_position(views[view][0], views[view][1], Vector3.UP)
			sun.shadow_enabled = false
			for i in 8:
				await get_tree().process_frame
			await RenderingServer.frame_post_draw
			var plain := get_viewport().get_texture().get_image()
			sun.shadow_enabled = true
			for set_name: String in bias_sets:
				sun.shadow_bias = bias_sets[set_name][0]
				sun.shadow_normal_bias = bias_sets[set_name][1]
				for i in int(arg("warmup", 90)):
					await get_tree().process_frame
				await RenderingServer.frame_post_draw
				var img := get_viewport().get_texture().get_image()
				var sum_plain := 0.0
				var sum := 0.0
				var bad := 0
				var total := 0
				for y in range(0, img.get_height(), 2):
					for x in range(0, img.get_width(), 2):
						var a := plain.get_pixel(x, y).srgb_to_linear().get_luminance()
						if a < 0.02:
							continue # Above the horizon.
						var b := img.get_pixel(x, y).srgb_to_linear().get_luminance()
						total += 1
						sum_plain += a
						sum += b
						if b < a * 0.95:
							bad += 1
				print("FLOOR quality=%d elevation=%.0f view=%s bias=%s brightness=%.4f bad=%.3f%% pixels=%d" % [arg("quality", 0), elevation, view, set_name, sum / maxf(sum_plain, 1e-6), 100.0 * bad / maxf(total, 1), total])
				if args.has("out"):
					DirAccess.make_dir_recursive_absolute(args["out"])
					img.save_png(str(args["out"]).path_join("floor_q%d_e%d_%s_%s.png" % [arg("quality", 0), int(elevation), view, set_name]))


# The same for a light that stands just over the floor: "area", "omni_dp" (two paraboloids) or "omni" (a cube, read
# as paraboloids). Soft shadows of a grazing light are where a map's depth and the floor's own slope disagree.
func _run_floor_positional() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.0, 0.0, 0.0)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var white := StandardMaterial3D.new()
	white.albedo_color = Color(0.8, 0.8, 0.8)
	white.roughness = 1.0
	white.metallic_specular = 0.0
	var slab := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(16, 0.2, 16)
	box.material = white
	slab.mesh = box
	slab.position.y = -0.1
	add_child(slab)
	cam = Camera3D.new()
	cam.fov = 45.0
	add_child(cam)
	cam.make_current()
	cam.look_at_from_position(Vector3(1.0, 4.6, 5.2), Vector3(0, 0, -0.6), Vector3.UP)
	var light_kind := str(arg("light", "area"))
	var light: Light3D
	if light_kind == "area":
		light = AreaLight3D.new()
		light.area_size = Vector2(0.4, 0.3)
		light.area_range = 12.0
	else:
		light = OmniLight3D.new()
		light.omni_range = 12.0
		light.omni_shadow_mode = OmniLight3D.SHADOW_DUAL_PARABOLOID if light_kind == "omni_dp" else OmniLight3D.SHADOW_CUBE
	light.light_energy = 3.0
	add_child(light)
	for height: float in [0.1, 0.25, 0.5, 1.2]:
		light.look_at_from_position(Vector3(4.0, height, 2.0), Vector3(-1, 0, -1), Vector3.UP)
		for size: float in [0.0, 0.3, 1.0]:
			light.light_size = size
			light.shadow_enabled = false
			for i in int(arg("warmup", 40)):
				await get_tree().process_frame
			await RenderingServer.frame_post_draw
			var plain := get_viewport().get_texture().get_image()
			light.shadow_enabled = true
			for i in int(arg("warmup", 40)):
				await get_tree().process_frame
			await RenderingServer.frame_post_draw
			var img := get_viewport().get_texture().get_image()
			var sum_plain := 0.0
			var sum := 0.0
			var bad := 0
			var total := 0
			for y in range(0, img.get_height(), 2):
				for x in range(0, img.get_width(), 2):
					var a := plain.get_pixel(x, y).srgb_to_linear().get_luminance()
					if a < 0.02:
						continue # Unlit.
					var b := img.get_pixel(x, y).srgb_to_linear().get_luminance()
					total += 1
					sum_plain += a
					sum += b
					if b < a * 0.95:
						bad += 1
			print("FLOOR light=%s height=%.2f size=%.1f brightness=%.4f bad=%.3f%% pixels=%d" % [light_kind, height, size, sum / maxf(sum_plain, 1e-6), 100.0 * bad / maxf(total, 1), total])


func _run_near() -> void:
	if int(arg("msaa", 0)) == 1:
		get_viewport().msaa_3d = Viewport.MSAA_4X
	var active := []
	for view: Array in [[40.0, -20.0], [0.6, -60.0], [40.0, -20.0]]:
		cam.position = Vector3(20, view[0], 0)
		cam.rotation_degrees = Vector3(view[1], 0, 0)
		# The answer is read back a few frames late, and an unwanted level is held for half a second.
		for i in 90:
			await get_tree().process_frame
		var info: Dictionary = RenderingServer.viewport_get_shadow_clipmap_info(get_viewport().get_viewport_rid())
		active.append(info.get("near_levels_active", -1))
	print("NEAR far=%d close=%d far_again=%d" % active)


# A slab between the sun and the camera: what reaches the camera came through it. The sun is 15 degrees off the slab's
# normal, so the light's way through it is thickness / cos(15). The shader's falloff is exp(-(8.25 * way / depth)^2)
# (scene_forward_lights_inc.glsl, SSS()), turned round here to read the thickness the renderer used.
const SLAB_TILT := 15.0
const SLAB_SHADER := """
shader_type spatial;
render_mode specular_disabled;
uniform float depth = 0.1;
void fragment() {
	ALBEDO = vec3(1.0);
	ROUGHNESS = 1.0;
	SSS_STRENGTH = 1.0;
	SSS_TRANSMITTANCE_COLOR = vec4(1.0);
	SSS_TRANSMITTANCE_DEPTH = depth;
}
"""


func _skinned_box(size: Vector3) -> Array:
	var box := BoxMesh.new()
	box.size = size
	var arrays := box.get_mesh_arrays()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for i in (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size():
		bones.append_array([0, 0, 0, 0])
		weights.append_array([1.0, 0.0, 0.0, 0.0])
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var skeleton := Skeleton3D.new()
	skeleton.add_bone("root")
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	skeleton.add_child(instance)
	instance.skeleton = instance.get_path_to(skeleton)
	var skin := Skin.new()
	skin.add_bind(0, Transform3D())
	instance.skin = skin
	return [skeleton, instance]


# The mean of the middle 3x3 pixels of the next picture.
func _slab_value() -> float:
	await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	# On the web a readback arrives some frames after it is asked for, and is empty until then.
	while img == null or img.is_empty():
		await get_tree().process_frame
		img = get_viewport().get_texture().get_image()
	var value := 0.0
	for y in range(-1, 2):
		for x in range(-1, 2):
			value += img.get_pixel(img.get_width() / 2 + x, img.get_height() / 2 + y).r
	return value / 9.0


func _run_slab() -> void:
	RenderingServer.sub_surface_scattering_set_quality(RenderingServer.SUB_SURFACE_SCATTERING_QUALITY_DISABLED)
	get_viewport().use_hdr_2d = true # The picture read back is linear and not cut to 8 bits.
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	# "sun" (cascades or clipmap), or "omni", "spot" or "area" a metre behind the slab on the same line.
	var light_kind := str(arg("light", "sun"))
	var tilt := deg_to_rad(SLAB_TILT)
	var travel := Vector3(sin(tilt), 0, cos(tilt))
	var light: Light3D
	match light_kind:
		"omni", "omni_dp":
			light = OmniLight3D.new()
			light.omni_range = 5.0
			# Drawn straight into the two paraboloids, as an area light's one map is (the default draws a cube first).
			if light_kind == "omni_dp":
				light.omni_shadow_mode = OmniLight3D.SHADOW_DUAL_PARABOLOID
		"spot":
			light = SpotLight3D.new()
			light.spot_range = 5.0
			light.spot_angle = 30.0
		"area":
			light = AreaLight3D.new()
			light.area_size = Vector2(0.05, 0.05)
			light.area_range = 5.0
		_:
			sun = DirectionalLight3D.new()
			sun.directional_shadow_max_distance = arg("maxdist", 100.0)
			light = sun
	light.shadow_enabled = true
	# The light's own default: the bias moves the lookup, never the thickness (board task 1165).
	light.shadow_transmittance_bias = arg("tbias", light.shadow_transmittance_bias)
	add_child(light)
	if light_kind == "sun":
		light.look_at_from_position(Vector3.ZERO, travel, Vector3.UP)
	else:
		light.look_at_from_position(-travel, Vector3.ZERO, Vector3.UP)
	cam = Camera3D.new()
	cam.near = 0.05
	add_child(cam)
	cam.current = true
	var shader := Shader.new()
	shader.code = SLAB_SHADER
	var mat := ShaderMaterial.new()
	mat.shader = shader

	for kind in str(arg("kinds", "static,moving,skinned")).split(","):
		for thickness_mm: float in [2.0, 5.0, 10.0, 20.0]:
			if kind != "static" and thickness_mm != 5.0:
				continue
			var t := thickness_mm * 0.001
			var side: float = arg("side", 0.08)
			var size := Vector3(side, side, t)
			var holder: Node3D
			var instance: MeshInstance3D
			var skeleton: Skeleton3D = null
			if kind == "skinned":
				var parts := _skinned_box(size)
				skeleton = parts[0]
				holder = parts[0]
				instance = parts[1]
			else:
				var bm := BoxMesh.new()
				bm.size = size
				instance = MeshInstance3D.new()
				instance.mesh = bm
				holder = instance
			instance.material_override = mat
			add_child(holder)
			for dist: float in [0.35, 1.0, 3.0]:
				cam.position = Vector3(0, 0, dist)
				# The fixed depth is the card's comparison of brightness, twelve times the thickness reads it back well.
				for depth: float in [0.1, t * 12.0]:
					# A positional light's brightness depends on its falloff: it is read again with a depth that dims nothing.
					var reference := cos(tilt)
					if light_kind != "sun":
						mat.set_shader_parameter("depth", 1000.0)
						for i in int(arg("warmup", 60)):
							await get_tree().process_frame
						reference = await _slab_value()
					mat.set_shader_parameter("depth", depth)
					for i in int(arg("warmup", 60)):
						var shift := 0.004 * sin(float(i) * 0.7)
						if kind == "moving":
							instance.position.x = shift
						elif kind == "skinned":
							skeleton.set_bone_pose_position(0, Vector3(shift, 0, 0))
						await get_tree().process_frame
					var value: float = await _slab_value()
					var through := value / maxf(reference, 1e-6)
					var read_mm := depth / 8.25 * sqrt(-log(clampf(through, 1e-6, 1.0))) * 1000.0
					print("SLAB light=%s quality=%d kind=%s thickness=%.0f distance=%.2f depth=%.3f value=%.4f read_mm=%.2f true_mm=%.2f" % [light_kind, int(arg("quality", 0)), kind, thickness_mm, dist, depth, value, read_mm, thickness_mm / cos(tilt)])
			holder.queue_free()
	_print_info()
