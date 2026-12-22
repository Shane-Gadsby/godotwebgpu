extends Node
# What the 2D GI passes cost (board task 545, phase 8): one fixed scene, 12 emitters and 40 occluders over 1280x720, with the
# passes off or on at a resolution and quality. Run through the build queue (bench_job.json). Arguments after "--":
# --gi off|full|half|quarter [--quality low|medium|high]. Prints one line, BENCH {json}: the median of the viewport's GPU and CPU
# render time over 300 frames (RenderingServer.viewport_get_measured_render_time_*, which hold the compute passes too) and the
# median frame time.

var gi := "off"
var quality := 1
var consume := true
var gpu: Array = []
var cpu: Array = []
var frames := 0
var t_last := 0
var dts: Array = []


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--gi" and i + 1 < args.size():
			gi = args[i + 1]
			i += 1
		elif args[i] == "--consume" and i + 1 < args.size():
			consume = args[i + 1] != "0"
			i += 1
		elif args[i] == "--quality" and i + 1 < args.size():
			quality = ["low", "medium", "high"].find(args[i + 1])
			i += 1
		i += 1
	ProjectSettings.set_setting("rendering/2d/gi/enabled", gi != "off")
	ProjectSettings.set_setting("rendering/2d/gi/resolution", {"full": 0, "half": 1, "quarter": 2}.get(gi, 1))
	ProjectSettings.set_setting("rendering/2d/gi/quality", quality)
	if not consume:
		# The passes run but no item takes their light (phase 9): a LightingEnvironment2D mask no item's light mask meets.
		RenderingServer.viewport_set_canvas_lighting(get_viewport().get_viewport_rid(), {"gi_item_mask": 0})
	var stage := Node2D.new()
	add_child(stage)
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for k in 40:
		var ci := _item(stage)
		RenderingServer.canvas_item_add_rect(ci, Rect2(rng.randf_range(0, 1200), rng.randf_range(0, 650), rng.randf_range(20, 90), rng.randf_range(6, 40)), Color(0.3, 0.3, 0.35))
		RenderingServer.canvas_item_set_gi_mode(ci, RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER)
	var sh := RenderingServer.shader_create()
	RenderingServer.shader_set_code(sh, "shader_type canvas_item;\nvoid fragment() { EMISSION = vec3(6.0, 4.0, 2.0); }\n")
	var mat := RenderingServer.material_create()
	RenderingServer.material_set_shader(mat, sh)
	for k in 12:
		var ci := _item(stage)
		RenderingServer.canvas_item_add_circle(ci, Vector2(rng.randf_range(40, 1240), rng.randf_range(40, 680)), 10.0, Color.WHITE)
		RenderingServer.canvas_item_set_material(ci, mat)
		RenderingServer.canvas_item_set_gi_mode(ci, RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)


func _item(stage: Node2D) -> RID:
	var ci := RenderingServer.canvas_item_create()
	RenderingServer.canvas_item_set_parent(ci, stage.get_canvas_item())
	return ci


func _process(_delta: float) -> void:
	frames += 1
	var now := Time.get_ticks_usec()
	if frames > 60:
		var vp := get_viewport().get_viewport_rid()
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
		cpu.append(RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu())
		dts.append((now - t_last) / 1000.0)
	t_last = now
	if frames == 360:
		gpu.sort()
		cpu.sort()
		dts.sort()
		var info := RenderingServer.viewport_get_canvas_gi_info(get_viewport().get_viewport_rid())
		print("BENCH ", JSON.stringify({"gi": gi, "consume": consume, "ran": info.get("ran", false), "passes": info.get("passes", 0), "gpu_ms": gpu[gpu.size() / 2], "cpu_ms": cpu[cpu.size() / 2], "frame_ms": dts[dts.size() / 2]}))
		get_tree().quit()
