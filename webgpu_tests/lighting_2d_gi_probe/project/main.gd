extends Node
# 2D lighting phase 7 (board task 544): what a radiance cascade GI pass costs, the decision gate of webgpu_site/LIGHTING_2D_DESIGN.md
# section 6.5. A standalone probe on RenderingDevice compute, so the same code runs natively (Vulkan) and in the web export
# (WebGPU). Per configuration (GI resolution, cascade count, bilinear fix, march steps, scene) it times the passes the engine
# would run -- capture (a stand-in), the cascades top down, the output (the consume step) -- with GPU timestamps, and checks
# the result against a brute force reference for leaks and error.
#
# Arguments (native: after "--", "--name value"; web: the page's query string "?name=value"):
#   rounds=N    interleaved rounds over every timing configuration (default 5)
#   warm=N      frames dropped at the start of each configuration visit (default 6)
#   meas=N      frames measured per visit (default 30)
#   reps=N      times the whole pipeline is repeated inside one frame; per pass times divide by it (default 1). Chrome rounds
#               WebGPU timestamps to 100 us unless told not to, so a web run uses reps > 1 as well.
#   only=a,b    only these configuration ids
#   quality=0   skip the leak and error check
#   out=DIR     native: write the output pictures and the result JSON here
#   burn=N      untimed work (N dense half-resolution pipelines, about 3 ms each on an RTX 4080) after the timed work of every frame,
#               to keep the card's clocks up when the frame rate is capped (web: use it; native runs flat out and needs none)
#   show=ID     the configuration left on screen at the end (default half_c5_fix)
# Prints "GIPROBE_RESULT <json>" and then "GIPROBE_DONE".

const SHADERS := ["capture", "jfa", "cascade", "output", "sample", "reference"]
const RES := {"full": Vector2i(1920, 1080), "half": Vector2i(960, 540), "quarter": Vector2i(480, 270)}
const OUT_SIZE := Vector2i(1920, 1080)
const POINTS := Vector2i(60, 34)
const REF_RAYS := 1024

# id, resolution, cascades, bilinear fix, march steps per interval, scene (0 fixture, 1 one emitter in empty space), trace mode
# (0 fixed steps as the design says, 1 sphere tracing on a jump flood field, 2 one pixel steps)
var configs: Array[Dictionary] = [
	_cfg("half_c4", "half", 4, 0, 8, 0, 0),
	_cfg("half_c5", "half", 5, 0, 8, 0, 0),
	_cfg("half_c6", "half", 6, 0, 8, 0, 0),
	_cfg("half_c5_fix", "half", 5, 1, 8, 0, 0),
	_cfg("half_c5_s16", "half", 5, 0, 16, 0, 0),
	_cfg("half_c5_s32", "half", 5, 0, 32, 0, 0),
	_cfg("half_c5_empty", "half", 5, 0, 8, 1, 0),
	_cfg("half_c5_sdf", "half", 5, 0, 24, 0, 1),
	_cfg("half_c5_sdf_fix", "half", 5, 1, 24, 0, 1),
	_cfg("half_c5_sdf_empty", "half", 5, 0, 24, 1, 1),
	_cfg("half_c5_dense", "half", 5, 0, 8, 0, 2),
	_cfg("quarter_c3", "quarter", 3, 0, 8, 0, 0),
	_cfg("quarter_c4", "quarter", 4, 0, 8, 0, 0),
	_cfg("quarter_c5", "quarter", 5, 0, 8, 0, 0),
	_cfg("quarter_c4_fix", "quarter", 4, 1, 8, 0, 0),
	_cfg("quarter_c4_s16", "quarter", 4, 0, 16, 0, 0),
	_cfg("quarter_c4_sdf", "quarter", 4, 0, 24, 0, 1),
	_cfg("quarter_c4_sdf_fix", "quarter", 4, 1, 24, 0, 1),
	_cfg("full_c5", "full", 5, 0, 8, 0, 0),
	_cfg("full_c6", "full", 6, 0, 8, 0, 0),
	_cfg("full_c6_fix", "full", 6, 1, 8, 0, 0),
	_cfg("full_c6_sdf", "full", 6, 0, 24, 0, 1),
	_cfg("full_c6_sdf_fix", "full", 6, 1, 24, 0, 1),
]

var rd: RenderingDevice
var args := {}
var shaders := {}
var pipes := {}
var sampler: RID
var out_tex: RID
var gpu := {} # configuration id -> its GPU resources
var refs := {} # reference key -> RID of its buffer
var ts_mutex := Mutex.new()
var ts := {} # seq -> {stage: gpu ns}
var seq_meta := {} # seq -> {id, round, measured}
var seq := 0
var readbacks := {} # key -> PackedByteArray
var web := false
var burn := 0 # `burn` argument: untimed dense pipelines appended to every frame to hold the clocks
var burn_cfg := 10
var log_lines: PackedStringArray = []


static func _cfg(id: String, res: String, c: int, fix: int, steps: int, scene: int, mode: int) -> Dictionary:
	return {"id": id, "res": res, "C": c, "fix": fix, "steps": steps, "scene": scene, "mode": mode}


func _arg(name: String, default: String) -> String:
	if web:
		var q = JavaScriptBridge.eval("new URLSearchParams(location.search).get('%s')" % name)
		return default if q == null else str(q)
	var a := OS.get_cmdline_user_args()
	for i in a.size() - 1:
		if a[i] == "--" + name:
			return a[i + 1]
	return default


func _log(s: String) -> void:
	print(s)
	log_lines.append(s)


func _ready() -> void:
	web = OS.has_feature("web")
	rd = RenderingServer.get_rendering_device()
	if rd == null:
		_log("GIPROBE_FAIL no RenderingDevice (the compatibility renderer?)")
		print("GIPROBE_DONE")
		return
	var tr := TextureRect.new()
	tr.set_anchors_preset(Control.PRESET_FULL_RECT)
	tr.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	tr.stretch_mode = TextureRect.STRETCH_SCALE
	tr.name = "View"
	add_child(tr)
	await get_tree().process_frame
	RenderingServer.call_on_render_thread(_init_gpu)
	for i in 4:
		await get_tree().process_frame
	if not out_tex.is_valid() or pipes.size() < SHADERS.size():
		_log("GIPROBE_FAIL init: %d of %d pipelines" % [pipes.size(), SHADERS.size()])
		print("GIPROBE_DONE")
		return
	var tex := Texture2DRD.new()
	tex.texture_rd_rid = out_tex
	tr.texture = tex
	_run()


# ---- GPU setup (render thread) ----

func _init_gpu() -> void:
	for n in SHADERS:
		var file: RDShaderFile = load("res://gi_%s.glsl" % n)
		var spirv := file.get_spirv()
		if spirv.compile_error_compute != "":
			_log("GIPROBE_FAIL shader %s: %s" % [n, spirv.compile_error_compute])
			return
		var sh := rd.shader_create_from_spirv(spirv)
		if not sh.is_valid():
			_log("GIPROBE_FAIL shader %s did not create" % n)
			return
		shaders[n] = sh
		pipes[n] = rd.compute_pipeline_create(sh)
	var ss := RDSamplerState.new()
	ss.min_filter = RenderingDevice.SAMPLER_FILTER_LINEAR
	ss.mag_filter = RenderingDevice.SAMPLER_FILTER_LINEAR
	ss.repeat_u = RenderingDevice.SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE
	ss.repeat_v = RenderingDevice.SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE
	sampler = rd.sampler_create(ss)
	out_tex = _tex(OUT_SIZE, RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM)


func _tex(size: Vector2i, format: int) -> RID:
	var f := RDTextureFormat.new()
	f.width = size.x
	f.height = size.y
	f.format = format
	f.usage_bits = RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_STORAGE_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
	return rd.texture_create(f, RDTextureView.new())


func _uni_tex(binding: int, tex: RID) -> RDUniform:
	var u := RDUniform.new()
	u.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
	u.binding = binding
	u.add_id(sampler)
	u.add_id(tex)
	return u


func _uni_img(binding: int, tex: RID) -> RDUniform:
	var u := RDUniform.new()
	u.uniform_type = RenderingDevice.UNIFORM_TYPE_IMAGE
	u.binding = binding
	u.add_id(tex)
	return u


func _uni_buf(binding: int, buf: RID) -> RDUniform:
	var u := RDUniform.new()
	u.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
	u.binding = binding
	u.add_id(buf)
	return u


# Padded so that every cascade's tiles divide the texture exactly (cascade C-1 has 2^C directions per axis).
func _setup_cfg(cfg: Dictionary) -> void:
	var id: String = cfg["id"]
	if gpu.has(id):
		return
	var content: Vector2i = RES[cfg["res"]]
	var unit := 1 << int(cfg["C"])
	var size := Vector2i(ceili(content.x / float(unit)) * unit, ceili(content.y / float(unit)) * unit)
	var r := {"content": content, "size": size}
	r["cap"] = _tex(size, RenderingDevice.DATA_FORMAT_R16G16B16A16_SFLOAT)
	r["buf0"] = _tex(size, RenderingDevice.DATA_FORMAT_R16G16B16A16_SFLOAT)
	r["buf1"] = _tex(size, RenderingDevice.DATA_FORMAT_R16G16B16A16_SFLOAT)
	r["jfa0"] = _tex(size, RenderingDevice.DATA_FORMAT_R16G16B16A16_SFLOAT)
	r["jfa1"] = _tex(size, RenderingDevice.DATA_FORMAT_R16G16B16A16_SFLOAT)
	r["capset"] = rd.uniform_set_create([_uni_img(0, r["cap"])], shaders["capture"], 0)
	r["jfa_init"] = rd.uniform_set_create([_uni_tex(0, r["cap"]), _uni_img(1, r["jfa0"])], shaders["jfa"], 0)
	r["jfa_a"] = rd.uniform_set_create([_uni_tex(0, r["jfa0"]), _uni_img(1, r["jfa1"])], shaders["jfa"], 0)
	r["jfa_b"] = rd.uniform_set_create([_uni_tex(0, r["jfa1"]), _uni_img(1, r["jfa0"])], shaders["jfa"], 0)
	var jumps: Array = []
	var j := 1
	while j * 2 < maxi(content.x, content.y):
		j *= 2
	while j >= 1:
		jumps.append(j)
		j /= 2
	r["jumps"] = jumps
	var jfa_final: RID = r["jfa0"] if jumps.size() % 2 == 0 else r["jfa1"]
	# Cascade c writes buf[c % 2] and reads buf[(c + 1) % 2].
	r["cascset0"] = rd.uniform_set_create([_uni_tex(0, r["cap"]), _uni_tex(1, r["buf1"]), _uni_img(2, r["buf0"]), _uni_tex(3, jfa_final)], shaders["cascade"], 0)
	r["cascset1"] = rd.uniform_set_create([_uni_tex(0, r["cap"]), _uni_tex(1, r["buf0"]), _uni_img(2, r["buf1"]), _uni_tex(3, jfa_final)], shaders["cascade"], 0)
	r["outset"] = rd.uniform_set_create([_uni_tex(0, r["buf0"]), _uni_tex(1, r["cap"]), _uni_img(2, out_tex)], shaders["output"], 0)
	var n := POINTS.x * POINTS.y
	r["sbuf"] = rd.storage_buffer_create(n * 16)
	r["sampleset"] = rd.uniform_set_create([_uni_tex(0, r["buf0"]), _uni_buf(1, r["sbuf"])], shaders["sample"], 0)
	var key := _ref_key(cfg)
	if not refs.has(key):
		var buf := rd.storage_buffer_create(n * 16)
		refs[key] = {"buf": buf, "set": rd.uniform_set_create([_uni_tex(0, r["cap"]), _uni_buf(1, buf)], shaders["reference"], 0), "done": false}
	gpu[id] = r


func _ref_key(cfg: Dictionary) -> String:
	return "%s_c%d_s%d" % [cfg["res"], cfg["C"], cfg["scene"]]


func _push(cfg: Dictionary, cascade: int, aux: Vector2i) -> PackedByteArray:
	var r: Dictionary = gpu[cfg["id"]]
	var b := PackedByteArray()
	b.resize(64)
	var size: Vector2i = r["size"]
	var content: Vector2i = r["content"]
	b.encode_s32(0, size.x)
	b.encode_s32(4, size.y)
	b.encode_s32(8, content.x)
	b.encode_s32(12, content.y)
	b.encode_s32(16, cascade)
	b.encode_s32(20, cfg["C"])
	b.encode_float(24, 2.0)
	b.encode_s32(28, cfg["steps"])
	b.encode_s32(32, cfg["fix"])
	b.encode_s32(36, cfg["scene"])
	b.encode_s32(40, REF_RAYS)
	b.encode_s32(44, cfg["mode"])
	b.encode_s32(48, aux.x)
	b.encode_s32(52, aux.y)
	return b


func _pass(name: String, uset: RID, push: PackedByteArray, gx: int, gy: int) -> void:
	var cl := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(cl, pipes[name])
	rd.compute_list_bind_uniform_set(cl, uset, 0)
	rd.compute_list_set_push_constant(cl, push, push.size())
	rd.compute_list_dispatch(cl, gx, gy, 1)
	rd.compute_list_end()


# ---- One frame of one configuration (render thread) ----

func _collect() -> void:
	var n := rd.get_captured_timestamps_count()
	if n == 0:
		return
	ts_mutex.lock()
	for i in n:
		var parts := rd.get_captured_timestamp_name(i).split("|")
		if parts.size() != 2:
			continue
		var s := int(parts[0])
		if not ts.has(s):
			ts[s] = {}
		ts[s][parts[1]] = rd.get_captured_timestamp_gpu_time(i)
	ts_mutex.unlock()


func _frame(cfg: Dictionary, s: int, reps: int, stages: bool) -> void:
	_collect()
	if cfg.is_empty():
		return
	_setup_cfg(cfg)
	var r: Dictionary = gpu[cfg["id"]]
	var size: Vector2i = r["size"]
	var gx := ceili(size.x / 8.0)
	var gy := ceili(size.y / 8.0)
	rd.capture_timestamp("%d|b" % s)
	for rep in reps:
		_pass("capture", r["capset"], _push(cfg, 0, Vector2i.ZERO), gx, gy)
		if stages:
			rd.capture_timestamp("%d|cap" % s)
		if cfg["mode"] == 1:
			var jp := _push(cfg, 0, Vector2i.ZERO)
			jp.encode_s32(44, 0)
			_pass("jfa", r["jfa_init"], jp, gx, gy)
			var jumps: Array = r["jumps"]
			for k in jumps.size():
				var p2 := _push(cfg, jumps[k], Vector2i.ZERO)
				p2.encode_s32(44, 1)
				_pass("jfa", r["jfa_a"] if k % 2 == 0 else r["jfa_b"], p2, gx, gy)
			if stages:
				rd.capture_timestamp("%d|jfa" % s)
		for c in range(cfg["C"] - 1, -1, -1):
			_pass("cascade", r["cascset0"] if c % 2 == 0 else r["cascset1"], _push(cfg, c, Vector2i.ZERO), gx, gy)
			if stages:
				rd.capture_timestamp("%d|c%d" % [s, c])
		_pass("output", r["outset"], _push(cfg, 0, OUT_SIZE), ceili(OUT_SIZE.x / 8.0), ceili(OUT_SIZE.y / 8.0))
		if stages:
			rd.capture_timestamp("%d|out" % s)
	rd.capture_timestamp("%d|e" % s)
	if burn > 0 and s > 0:
		# Untimed work behind the timed work, so the card stays in its top clocks between frames (a capped web frame leaves it idle).
		var bc: Dictionary = configs[burn_cfg]
		_setup_cfg(bc)
		var br: Dictionary = gpu[bc["id"]]
		var bx := ceili(br["size"].x / 8.0)
		var by := ceili(br["size"].y / 8.0)
		for b in burn:
			_pass("capture", br["capset"], _push(bc, 0, Vector2i.ZERO), bx, by)
			for c in range(bc["C"] - 1, -1, -1):
				_pass("cascade", br["cascset0"] if c % 2 == 0 else br["cascset1"], _push(bc, c, Vector2i.ZERO), bx, by)


# A frame that also fills the validation buffers and asks for their data.
func _quality_frame(cfg: Dictionary, key: String, want_shot: bool) -> void:
	_frame(cfg, -1, 1, false)
	var r: Dictionary = gpu[cfg["id"]]
	var rf: Dictionary = refs[_ref_key(cfg)]
	if not rf["done"]:
		_pass("reference", rf["set"], _push(cfg, 0, POINTS), POINTS.x * POINTS.y, 1)
		rf["done"] = true
		rd.buffer_get_data_async(rf["buf"], _on_bytes.bind("ref_" + _ref_key(cfg)), 0, POINTS.x * POINTS.y * 16)
	_pass("sample", r["sampleset"], _push(cfg, 0, POINTS), ceili(POINTS.x * POINTS.y / 64.0), 1)
	rd.buffer_get_data_async(r["sbuf"], _on_bytes.bind(key), 0, POINTS.x * POINTS.y * 16)
	if want_shot:
		rd.texture_get_data_async(out_tex, 0, _on_bytes.bind(key + "_shot"))


func _on_bytes(data: PackedByteArray, key: String) -> void:
	readbacks[key] = data


# ---- The run (main thread) ----

func _run() -> void:
	var rounds := int(_arg("rounds", "5"))
	var warm := int(_arg("warm", "6"))
	var meas := int(_arg("meas", "30"))
	var reps := int(_arg("reps", "1"))
	burn = int(_arg("burn", "0"))
	for i in configs.size():
		if configs[i]["id"] == "half_c5_dense":
			burn_cfg = i
	var only := _arg("only", "")
	var do_quality := _arg("quality", "1") != "0"
	var out_dir := _arg("out", "")
	var show := _arg("show", "half_c5_fix")
	var sel: Array[Dictionary] = []
	for c in configs:
		if only == "" or c["id"] in only.split(","):
			sel.append(c)
	var info := {
		"device": rd.get_device_name(),
		"vendor": rd.get_device_vendor_name(),
		"driver": RenderingServer.get_current_rendering_driver_name(),
		"web": web,
		"reps": reps,
		"burn": burn,
		"rounds": rounds,
		"meas": meas,
	}
	if web:
		info["user_agent"] = str(JavaScriptBridge.eval("navigator.userAgent"))
	_log("GIPROBE_INFO " + JSON.stringify(info))
	# Timing: rounds of every configuration, interleaved, each visit warm + meas frames.
	var t_start := Time.get_ticks_msec()
	for round in rounds:
		for cfg in sel:
			for f in warm + meas:
				seq += 1
				seq_meta[seq] = {"id": cfg["id"], "round": round, "measured": f >= warm}
				RenderingServer.call_on_render_thread(_frame.bind(cfg, seq, reps, reps == 1))
				await get_tree().process_frame
		_log("GIPROBE_PROGRESS round %d/%d at %.1f s" % [round + 1, rounds, (Time.get_ticks_msec() - t_start) / 1000.0])
	# Timestamps reach the web through buffer maps that take wall time, not frames: keep ticking for a while.
	var t_drain := Time.get_ticks_msec()
	while Time.get_ticks_msec() - t_drain < 2000:
		RenderingServer.call_on_render_thread(_frame.bind({}, 0, 1, false))
		await get_tree().process_frame
	var timing := _aggregate(sel, reps)
	var quality := {}
	if do_quality:
		quality = await _quality(sel, out_dir)
	var result := {"info": info, "timing": timing, "quality": quality}
	if out_dir != "" and not web:
		DirAccess.make_dir_recursive_absolute(out_dir)
		var f := FileAccess.open(out_dir.path_join("result.json"), FileAccess.WRITE)
		f.store_string(JSON.stringify(result, "\t"))
	# Leave the requested configuration on screen for a screenshot.
	for c in sel:
		if c["id"] == show:
			for i in 3:
				RenderingServer.call_on_render_thread(_frame.bind(c, 0, 1, false))
				await get_tree().process_frame
	print("GIPROBE_RESULT " + JSON.stringify(result))
	if web:
		# For a driver that cannot read the console (run_phone.mjs reads it over CDP).
		JavaScriptBridge.eval("window.__giprobe_result = " + JSON.stringify(JSON.stringify(result)) + "; window.__giprobe_done = true;")
	print("GIPROBE_DONE")
	if _arg("quit", "1") != "0" and not web:
		get_tree().quit()


func _median(a: Array) -> float:
	if a.is_empty():
		return NAN
	var s := a.duplicate()
	s.sort()
	return s[s.size() / 2]


func _aggregate(sel: Array[Dictionary], reps: int) -> Dictionary:
	# Per configuration and round: the median over the measured frames of each stage's delta, in ms per pipeline run.
	var per := {} # id -> round -> stage -> [ms]
	ts_mutex.lock()
	var missing := 0
	for s in seq_meta:
		var m: Dictionary = seq_meta[s]
		if not m["measured"]:
			continue
		if not ts.has(s) or not ts[s].has("b") or not ts[s].has("e"):
			missing += 1
			continue
		var t: Dictionary = ts[s]
		var id: String = m["id"]
		if not per.has(id):
			per[id] = {}
		if not per[id].has(m["round"]):
			per[id][m["round"]] = {}
		var d: Dictionary = per[id][m["round"]]
		var total: float = (t["e"] - t["b"]) / 1.0e6 / reps
		d["total"] = d.get("total", []) + [total]
		if reps == 1:
			var prev: int = t["b"]
			for st in ["cap", "jfa", "c5", "c4", "c3", "c2", "c1", "c0", "out"]:
				if t.has(st):
					d[st] = d.get(st, []) + [(t[st] - prev) / 1.0e6]
					prev = t[st]
	ts_mutex.unlock()
	var out := {"missing_frames": missing}
	for cfg in sel:
		var id: String = cfg["id"]
		if not per.has(id):
			continue
		var stages := {}
		var rounds_total: Array = []
		for rd_i in per[id]:
			var d: Dictionary = per[id][rd_i]
			rounds_total.append(_median(d["total"]))
			for st in d:
				if not stages.has(st):
					stages[st] = []
				stages[st].append(_median(d[st]))
		var entry := {
			"res": cfg["res"], "C": cfg["C"], "fix": cfg["fix"], "steps": cfg["steps"], "scene": cfg["scene"], "mode": cfg["mode"],
			"size": "%dx%d" % [gpu[id]["size"].x, gpu[id]["size"].y],
			"total_ms": _median(rounds_total),
			"min_ms": rounds_total.min(),
			"max_ms": rounds_total.max(),
			"rounds_ms": rounds_total,
		}
		var st_med := {}
		for st in stages:
			if st != "total":
				st_med[st] = _median(stages[st])
		entry["stages_ms"] = st_med
		out[id] = entry
	return out


# ---- Leaks and error against the brute force reference ----

func _floats(bytes: PackedByteArray) -> PackedFloat32Array:
	return bytes.to_float32_array()


func _quality(sel: Array[Dictionary], out_dir: String) -> Dictionary:
	var out := {}
	for cfg in sel:
		var id: String = cfg["id"]
		var key := "q_" + id
		RenderingServer.call_on_render_thread(_quality_frame.bind(cfg, key, out_dir != "" and not web))
		var t_wait := Time.get_ticks_msec()
		while Time.get_ticks_msec() - t_wait < 20000:
			await get_tree().process_frame
			if readbacks.has(key) and readbacks.has("ref_" + _ref_key(cfg)) and (out_dir == "" or web or readbacks.has(key + "_shot")):
				break
		if not readbacks.has(key) or not readbacks.has("ref_" + _ref_key(cfg)):
			out[id] = {"error": "readback never arrived"}
			continue
		out[id] = _compare(cfg, _floats(readbacks[key]), _floats(readbacks["ref_" + _ref_key(cfg)]))
		if readbacks.has(key + "_shot"):
			DirAccess.make_dir_recursive_absolute(out_dir)
			var img := Image.create_from_data(OUT_SIZE.x, OUT_SIZE.y, false, Image.FORMAT_RGBA8, readbacks[key + "_shot"])
			img.save_png(out_dir.path_join("%s.png" % id))
	return out


func _lum(a: PackedFloat32Array, i: int) -> float:
	return (a[i * 4] + a[i * 4 + 1] + a[i * 4 + 2]) / 3.0


func _compare(cfg: Dictionary, cas: PackedFloat32Array, ref: PackedFloat32Array) -> Dictionary:
	var n := POINTS.x * POINTS.y
	var ref_mean := 0.0
	var cas_mean := 0.0
	var se := 0.0
	for i in n:
		ref_mean += _lum(ref, i)
		cas_mean += _lum(cas, i)
		var d := _lum(cas, i) - _lum(ref, i)
		se += d * d
	ref_mean /= n
	cas_mean /= n
	var res := {"ref_mean": ref_mean, "cascade_mean": cas_mean, "bias": cas_mean / maxf(ref_mean, 1e-9), "nrmse": sqrt(se / n) / maxf(ref_mean, 1e-9)}
	var mid_row := int(270.0 / 540.0 * POINTS.y)
	var rc: Array = []
	var rr: Array = []
	for ix in POINTS.x:
		rc.append(snappedf(_lum(cas, mid_row * POINTS.x + ix), 0.0001))
		rr.append(snappedf(_lum(ref, mid_row * POINTS.x + ix), 0.0001))
	res["row_cascade"] = rc
	res["row_ref"] = rr
	var over: Array = []
	for i in n:
		over.append((_lum(cas, i) - _lum(ref, i)) / maxf(ref_mean, 1e-9))
	over.sort()
	res["p99_over"] = over[int(n * 0.99)]
	res["p01_under"] = over[int(n * 0.01)]
	if cfg["scene"] == 0:
		# The shadow of the thin wall (x = 480, y 60..400) from the warm emitter at x = 240: points right of it, 8 to 80 pixels.
		var rl := 0.0
		var cl := 0.0
		var cnt := 0
		for i in n:
			var q := Vector2((i % POINTS.x + 0.5) / POINTS.x * 960.0, (i / POINTS.x + 0.5) / POINTS.y * 540.0)
			if q.x > 488.0 and q.x < 560.0 and q.y > 140.0 and q.y < 330.0:
				rl += _lum(ref, i)
				cl += _lum(cas, i)
				cnt += 1
		res["wall_shadow_points"] = cnt
		res["wall_shadow_ref"] = rl / maxf(cnt, 1)
		res["wall_shadow_cascade"] = cl / maxf(cnt, 1)
		res["wall_leak"] = (cl - rl) / maxf(cnt, 1) / maxf(ref_mean, 1e-9)
	else:
		# One emitter: the log-log slope of the mean radiance against distance along the row of points through it.
		var row := int(270.0 / 540.0 * POINTS.y)
		var xs: Array = []
		var yc: Array = []
		var yr: Array = []
		for ix in POINTS.x:
			var qx := (ix + 0.5) / POINTS.x * 960.0
			var r := absf(qx - 480.0)
			if r > 60.0 and r < 380.0:
				xs.append(log(r))
				yc.append(log(maxf(_lum(cas, row * POINTS.x + ix), 1e-9)))
				yr.append(log(maxf(_lum(ref, row * POINTS.x + ix), 1e-9)))
		res["slope_cascade"] = _slope(xs, yc)
		res["slope_ref"] = _slope(xs, yr)
	return res


func _slope(x: Array, y: Array) -> float:
	var n := x.size()
	var mx := 0.0
	var my := 0.0
	for i in n:
		mx += x[i]
		my += y[i]
	mx /= n
	my /= n
	var sxy := 0.0
	var sxx := 0.0
	for i in n:
		sxy += (x[i] - mx) * (y[i] - my)
		sxx += (x[i] - mx) * (x[i] - mx)
	return sxy / maxf(sxx, 1e-12)
