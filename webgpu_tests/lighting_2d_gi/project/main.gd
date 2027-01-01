extends Node
# 2D lighting phase 8, the GI passes (board task 545, webgpu_site/LIGHTING_2D_DESIGN.md section 6.5): pass-level checks of the
# capture, the jump flood and the cascades. Builds each run's scene in code (canvas items with a gi_mode through the
# RenderingServer), lets the engine's passes run, reads cascade 0 and the capture back from the GPU, and writes the numbers the
# checks need (check.py) to <out>/result.json; on the web it hands the same JSON to the page. Arguments after "--": --out <dir>
# [--only run,run].
#
# What it reads: cascade 0's four direction bins at the probes where each run asks, as their mean (the mean radiance arriving
# from every direction, in the units of the emission), a few texels of the capture, the passes' info
# (RenderingServer.viewport_get_canvas_gi_info), and a hash of the picture the player sees. Phase 9 (consumption): the "consume_*"
# runs also read the pixels of small receiver boxes from the picture, and the four direction bins the shader fetches for them from
# cascade 0 (the same bilinear fetch in GDScript), so check.py can hold the lit pixel to the shader's formula and to the physics.

const FRAMES := 8
const EMIT := Vector3(6.0, 4.0, 2.0)
const MODES_EMIT := Vector3(2.0, 1.0, 0.5)

var is_web := OS.has_feature("web")
var out_dir := ""
var only: PackedStringArray = []
var results := {}
var stage: Node2D
var items: Array[RID] = []
var shaders: Array[RID] = []
var rd: Object  # RenderingDevice, untyped: a WebGL 2 template has no such class.
var view := Vector2(640, 360)
var readbacks := {}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			out_dir = args[i + 1]
			i += 1
		elif args[i] == "--only" and i + 1 < args.size():
			only = args[i + 1].split(",")
			i += 1
		i += 1
	if is_web:
		JavaScriptBridge.eval("window.__gi_done = false; window.__gi_result = '';")
	else:
		DirAccess.make_dir_recursive_absolute(out_dir)
	rd = RenderingServer.call("get_rendering_device") if RenderingServer.has_method("get_rendering_device") else null
	view = get_viewport().get_visible_rect().size
	stage = Node2D.new()
	add_child(stage)
	await get_tree().process_frame
	await _all()


func _all() -> void:
	results["_env"] = {"method": RenderingServer.get_current_rendering_method(), "view": [view.x, view.y], "rd": rd != null, "web": is_web}
	var c := view / 2.0
	# One emitter in an empty scene: the mean radiance around it against the formula, at several distances and directions.
	await _run("single", {"gi": true}, func(): _emitter(c, 1.0), _rings(c, [20, 32, 48, 72, 96, 128]))
	await _run("single_surface", {"gi": true}, func(): _emitter(c, 1.0, true), _rings(c, [20, 32, 48, 72, 96, 128]))
	await _run("single_dim", {"gi": true}, func(): _emitter(c, 0.5), _rings(c, [20, 32, 48, 72, 96, 128]))
	await _run("single_quarter", {"gi": true, "resolution": 2, "cascades": 4}, func(): _emitter(c, 1.0), _rings(c, [24, 40, 64, 96, 128]))
	# A thin wall between an emitter and the probes behind it: the light must not leak. The same scene without the wall is the
	# control, and with a gap in the wall the light must come through (a run the leak check has to fail on).
	await _run("wall", {"gi": true}, func(): _wall(false, true), _wall_samples())
	await _run("wall_open", {"gi": true}, func(): _wall(false, false), _wall_samples())
	await _run("wall_gap", {"gi": true}, func(): _wall(true, true), _wall_samples())
	await _run("wall_fix", {"gi": true, "quality": 2}, func(): _wall(false, true), _wall_samples())
	await _run("wall_open_fix", {"gi": true, "quality": 2}, func(): _wall(false, false), _wall_samples())
	# What each gi_mode puts in the capture.
	await _run("modes", {"gi": true}, func(): _modes(), [], _mode_texels())
	# GI on and nothing marked: no picture.
	await _run("empty", {"gi": true}, func(): _look(false))
	# GI off: nothing runs and the picture is the one of the same scene with nothing marked, and so is it with GI on (no item reads it yet).
	await _run("off_unmarked", {"gi": false}, func(): _look(false))
	await _run("off_marked", {"gi": false}, func(): _look(true))
	await _run("on_marked", {"gi": true}, func(): _look(true), [], [], true)
	# A run that must differ from the one above by one visible box, for the check to be shown to see a changed pixel.
	await _run("off_changed", {"gi": false}, func(): _look(true); _rect(Rect2(40, 300, 10, 10), RenderingServer.CANVAS_ITEM_GI_MODE_NONE, Color(1, 1, 0, 1)))
	await _consume_runs(c)
	await _color_runs(c)
	await _light_runs(c)
	await _occluder_runs(c)
	await _leak_runs()
	var json := JSON.stringify(results)
	if is_web:
		JavaScriptBridge.eval("window.__gi_result = %s; window.__gi_done = true;" % JSON.stringify(json))
	else:
		var file := FileAccess.open(out_dir.path_join("result.json"), FileAccess.WRITE)
		file.store_string(json)
		file.close()
		get_tree().quit()


# ---------------------------------------------------------------- one run

func _apply(cfg: Dictionary) -> void:
	ProjectSettings.set_setting("rendering/2d/gi/enabled", cfg.get("gi", false))
	ProjectSettings.set_setting("rendering/2d/gi/quality", cfg.get("quality", 1))
	ProjectSettings.set_setting("rendering/2d/gi/resolution", cfg.get("resolution", 1))
	ProjectSettings.set_setting("rendering/2d/gi/cascades", cfg.get("cascades", 5))
	ProjectSettings.set_setting("rendering/2d/gi/occluder_bounce", cfg.get("bounce", 0.1))
	# LightingEnvironment2D's keys (gi_bounce_strength, gi_item_mask): what the node sends.
	RenderingServer.viewport_set_canvas_lighting(get_viewport().get_viewport_rid(), cfg.get("env", {}))
	get_viewport().use_hdr_2d = cfg.get("hdr", false)


func _clear() -> void:
	for n in stage.get_children():
		stage.remove_child(n)
		n.free()
	for ci in items:
		RenderingServer.free_rid(ci)
	items.clear()
	for sh in shaders:
		RenderingServer.free_rid(sh)
	shaders.clear()
	get_viewport().canvas_transform = Transform2D()


# samples: [[x, y]] in screen pixels, read from cascade 0. texels: [[x, y]] in screen pixels, read from the capture.
func _run(run_name: String, cfg: Dictionary, build: Callable, samples: Array = [], texels: Array = [], shot_png := false, pixels: Array = []) -> void:
	if only.size() > 0 and not only.has(run_name):
		return
	_clear()
	_apply(cfg)
	# The occluder uploads count for the life of the viewport's GI targets: a run's own are those past this.
	var uploads: int = RenderingServer.viewport_get_canvas_gi_info(get_viewport().get_viewport_rid()).get("occluder_uploads", 0)
	build.call()
	for f in FRAMES:
		await get_tree().process_frame
	var vp := get_viewport().get_viewport_rid()
	var info: Dictionary = RenderingServer.viewport_get_canvas_gi_info(vp)
	var res := {"gi_off": not cfg.get("gi", false), "info": {}, "uploads": info.get("occluder_uploads", 0) - uploads}
	for key in info:
		var v = info[key]
		if v is RID:
			res["info"][key + "_valid"] = (v as RID).is_valid()
		elif v is Vector2i:
			res["info"][key] = [v.x, v.y]
		else:
			res["info"][key] = v
	var data := {}
	if info.get("ran", false):
		var want: Array = []
		if samples.size() > 0 or pixels.size() > 0:
			want.append(["texture", info["texture"]])
		if texels.size() > 0:
			want.append(["capture_texture", info["capture_texture"]])
		if out_dir != "" and not is_web:
			want.append(["texture", info["texture"]])
		data = await _read(want)
	var size := Vector2i(res["info"].get("size", [0, 0])[0], res["info"].get("size", [0, 0])[1])
	var divisor := float(res["info"].get("resolution_divisor", 1))
	res["samples"] = []
	if data.has("texture") and data["texture"].size() > 0:
		for s in samples:
			var gx := int(floor(float(s[0]) / divisor))
			var gy := int(floor(float(s[1]) / divisor))
			var px := gx / 2
			var py := gy / 2
			var m := _probe_mean(data["texture"], size, px, py)
			# The probe's position in GI pixels (its center) and in screen pixels.
			res["samples"].append([(px + 0.5) * 2.0 * divisor, (py + 0.5) * 2.0 * divisor, m.x, m.y, m.z])
		if out_dir != "" and not is_web:
			_save_gi_look(run_name, data["texture"], size)
	res["texels"] = []
	if data.has("capture_texture") and data["capture_texture"].size() > 0:
		for t in texels:
			var tx := int(floor(float(t[0]) / divisor))
			var ty := int(floor(float(t[1]) / divisor))
			var off := (ty * size.x + tx) * 8
			var cb: PackedByteArray = data["capture_texture"]
			res["texels"].append([t[0], t[1], cb.decode_half(off), cb.decode_half(off + 2), cb.decode_half(off + 4), cb.decode_half(off + 6)])
	await RenderingServer.frame_post_draw
	var image: Image = await get_viewport().get_texture().get_image_awaitable()
	if image != null:
		image.convert(Image.FORMAT_RGBA8)
		res["hash"] = hash(image.get_data())
		res["pixels"] = []
		for q in pixels:
			var col := image.get_pixel(int(q[0]), int(q[1]))
			var entry := [q[0], q[1], col.r, col.g, col.b]
			var bins := []
			if data.has("texture") and data["texture"].size() > 0:
				bins = _bins_at(data["texture"], Vector2i(res["info"]["size"][0], res["info"]["size"][1]), Vector2(float(q[0]) + 0.5, float(q[1]) + 0.5), float(res["info"].get("resolution_divisor", 1)))
			res["pixels"].append([entry, bins])
		if out_dir != "" and not is_web:
			image.save_png(out_dir.path_join(run_name + ".png"))
	results[run_name] = res


# Reads textures of the renderer's device back, waiting for the asynchronous readbacks (the web returns them some frames late).
func _read(want: Array) -> Dictionary:
	var out := {}
	if rd == null:
		# The Compatibility renderer: its textures are read through the rendering server, as half floats like Forward+'s.
		for w in want:
			var img := RenderingServer.texture_2d_get(w[1])
			if img != null:
				img.convert(Image.FORMAT_RGBAH)
			out[w[0]] = img.get_data() if img != null else PackedByteArray()
		return out
	readbacks.clear()
	var done := func(bytes: PackedByteArray, key: String) -> void:
		readbacks[key] = bytes
	RenderingServer.call_on_render_thread(func():
		for w in want:
			if not readbacks.has(w[0]) and rd.texture_is_valid(w[1]):
				rd.texture_get_data_async(w[1], 0, done.bind(w[0])))
	for f in 240:
		await get_tree().process_frame
		var all := true
		for w in want:
			all = all and readbacks.has(w[0])
		if all:
			break
	for w in want:
		out[w[0]] = readbacks.get(w[0], PackedByteArray())
	return out


# The mean of cascade 0's four direction bins at a probe: the mean radiance arriving from all directions. The texture is two by
# two tiles, one per quarter turn of directions, each holding every probe.
func _probe_mean(bytes: PackedByteArray, size: Vector2i, px: int, py: int) -> Vector3:
	var probes := Vector2i(size.x / 2, size.y / 2)
	px = clampi(px, 0, probes.x - 1)
	py = clampi(py, 0, probes.y - 1)
	var sum := Vector3.ZERO
	for j in 4:
		var tx := (j & 1) * probes.x + px
		var ty := (j >> 1) * probes.y + py
		var off := (ty * size.x + tx) * 8
		sum += Vector3(bytes.decode_half(off), bytes.decode_half(off + 2), bytes.decode_half(off + 4))
	return sum / 4.0


# A tone mapped picture of cascade 0 for the eye (native only): the mean of the bins per probe, 2 by 2 pixels each.
func _save_gi_look(run_name: String, bytes: PackedByteArray, size: Vector2i) -> void:
	var probes := Vector2i(size.x / 2, size.y / 2)
	var img := Image.create(probes.x, probes.y, false, Image.FORMAT_RGB8)
	for py in probes.y:
		for px in probes.x:
			var m := _probe_mean(bytes, size, px, py)
			img.set_pixel(px, py, Color(1.0 - exp(-m.x * 0.9), 1.0 - exp(-m.y * 0.9), 1.0 - exp(-m.z * 0.9)))
	img.resize(probes.x * 2, probes.y * 2, Image.INTERPOLATE_NEAREST)
	img.save_png(out_dir.path_join(run_name + "_gi.png"))


# ---------------------------------------------------------------- scenes

func _shader(emission: Vector3) -> RID:
	var sh := RenderingServer.shader_create()
	RenderingServer.shader_set_code(sh, "shader_type canvas_item;\nvoid fragment() { EMISSION = vec3(%f, %f, %f); }\n" % [emission.x, emission.y, emission.z])
	var mat := RenderingServer.material_create()
	RenderingServer.material_set_shader(mat, sh)
	shaders.append(mat)
	shaders.append(sh)
	return mat


func _item() -> RID:
	var ci := RenderingServer.canvas_item_create()
	RenderingServer.canvas_item_set_parent(ci, stage.get_canvas_item())
	items.append(ci)
	# The phase 8 checks read the capture of an item's EMISSION alone (an emitter sends out its color too by default).
	RenderingServer.canvas_item_set_gi_emission(ci, 1.0, false)
	return ci


func _rect(rect: Rect2, mode: int, color: Color, material: RID = RID()) -> RID:
	var ci := _item()
	RenderingServer.canvas_item_add_rect(ci, rect, color)
	if material.is_valid():
		RenderingServer.canvas_item_set_material(ci, material)
	RenderingServer.canvas_item_set_gi_mode(ci, mode)
	return ci


# An emitter that does not block light, or (surface) one that blocks too, black so that it sends back nothing of its own.
func _emitter(center: Vector2, scale: float, surface := false) -> RID:
	var ci := _item()
	RenderingServer.canvas_item_add_circle(ci, center, 8.0, Color.BLACK if surface else Color.WHITE)
	RenderingServer.canvas_item_set_material(ci, _shader(EMIT * scale))
	RenderingServer.canvas_item_set_gi_mode(ci, RenderingServer.CANVAS_ITEM_GI_MODE_BOTH if surface else RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER)
	return ci


func _rings(c: Vector2, radii: Array) -> Array:
	var s := []
	for r in radii:
		for a in 8:
			var ang := (float(a) + 0.5) / 8.0 * TAU
			s.append([c.x + cos(ang) * r, c.y + sin(ang) * r])
	return s


# An emitter on the left, a wall 2 screen pixels thick at x = 200 from y = 40 to y = 320 (a gap of 20 pixels at y = 180 when
# with_gap), and the probes at x = 150 to 185 in front of it and x = 240 to 440 behind it.
func _wall(with_gap: bool, with_wall: bool) -> void:
	var c := view / 2.0
	_emitter(Vector2(120, c.y), 1.0)
	if with_wall:
		var black := Color(0, 0, 0, 1)
		var occ := RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER
		if with_gap:
			_rect(Rect2(199, 40, 2, c.y - 10 - 40), occ, black)
			_rect(Rect2(199, c.y + 10, 2, 320 - (c.y + 10)), occ, black)
		else:
			_rect(Rect2(199, 40, 2, 280), occ, black)


func _wall_samples() -> Array:
	var c := view / 2.0
	var s := []
	for x in [152, 168, 184]:
		for y in [-60, 0, 60]:
			s.append([x, c.y + y])
	for x in [240, 280, 320, 360, 400, 440]:
		for y in [-40, 0, 40]:
			s.append([x, c.y + y])
	return s


# One item per gi_mode (emitter, occluder, both, none), all with the same color and emission.
func _modes() -> void:
	var mat := _shader(MODES_EMIT)
	var col := Color(0.5, 0.25, 1.0, 1.0)
	var modes := [RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER, RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER, RenderingServer.CANVAS_ITEM_GI_MODE_BOTH, RenderingServer.CANVAS_ITEM_GI_MODE_NONE]
	for i in 4:
		_rect(Rect2(140 + i * 120, 160, 40, 40), modes[i], col, mat)


func _mode_texels() -> Array:
	var t := []
	for i in 4:
		t.append([160 + i * 120, 180])
	t.append([40, 40]) # empty space
	return t


# A scene to look at: an emitter, a wall and a few boxes, with or without gi modes on them.
func _look(marked: bool) -> void:
	var c := view / 2.0
	var m := func(mode: int) -> int: return mode if marked else RenderingServer.CANVAS_ITEM_GI_MODE_NONE
	var ci := _item()
	RenderingServer.canvas_item_add_circle(ci, Vector2(120, c.y), 8.0, Color.WHITE)
	RenderingServer.canvas_item_set_material(ci, _shader(EMIT))
	RenderingServer.canvas_item_set_gi_mode(ci, m.call(RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER))
	_rect(Rect2(299, 40, 3, 280), m.call(RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER), Color(0.2, 0.2, 0.25, 1))
	_rect(Rect2(400, 100, 60, 40), m.call(RenderingServer.CANVAS_ITEM_GI_MODE_BOTH), Color(0.8, 0.3, 0.2, 1), _shader(MODES_EMIT))
	_rect(Rect2(480, 220, 40, 60), m.call(RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER), Color(0.2, 0.6, 0.3, 1))


# ---------------------------------------------------------------- consumption (phase 9)

# The four direction bins of cascade 0 at a screen position, fetched as canvas.glsl's gi_irradiance() does: bilinear between the
# probes of each tile, clamped half a probe inside the tile. Returns the bins in order, rgb each (12 floats).
func _bins_at(bytes: PackedByteArray, size: Vector2i, pos: Vector2, divisor: float) -> Array:
	var probes := Vector2(size.x / 2.0, size.y / 2.0)
	var pp := (pos / divisor * 0.5).clamp(Vector2(0.5, 0.5), probes - Vector2(0.5, 0.5))
	var out := []
	for j in 4:
		var origin := Vector2((j & 1) * probes.x, (j >> 1) * probes.y)
		var t := pp - Vector2(0.5, 0.5)
		var x0 := int(floor(t.x))
		var y0 := int(floor(t.y))
		var fx := t.x - x0
		var fy := t.y - y0
		var acc := Vector3.ZERO
		for k in 4:
			var ox := k & 1
			var oy := k >> 1
			var w := (fx if ox == 1 else 1.0 - fx) * (fy if oy == 1 else 1.0 - fy)
			var tx := clampi(x0 + ox, 0, int(probes.x) - 1) + int(origin.x)
			var ty := clampi(y0 + oy, 0, int(probes.y) - 1) + int(origin.y)
			var off := (ty * size.x + tx) * 8
			acc += w * Vector3(bytes.decode_half(off), bytes.decode_half(off + 2), bytes.decode_half(off + 4))
		out.append_array([acc.x, acc.y, acc.z])
	return out


const ALBEDO := 0.3
var normal_textures: Array = []


# A small box that takes GI (a light mask of 1 unless said), not part of the capture, drawn in the gray ALBEDO.
# A column of 16 by 16 black opaque tiles, x pixels from the left, from y = 32 down, with a gi_mode on the layer itself.
func _tile_wall(x: float, mode: int) -> void:
	var img := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	img.fill(Color(0, 0, 0, 1))
	var source := TileSetAtlasSource.new()
	source.texture = ImageTexture.create_from_image(img)
	source.texture_region_size = Vector2i(16, 16)
	source.create_tile(Vector2i(0, 0))
	var tile_set := TileSet.new()
	tile_set.tile_size = Vector2i(16, 16)
	tile_set.add_source(source)
	var layer := TileMapLayer.new()
	layer.tile_set = tile_set
	layer.position = Vector2(x, 32)
	for row in 18:
		layer.set_cell(Vector2i(0, row), 0, Vector2i(0, 0))
	layer.gi_mode = mode as CanvasItem.GIMode
	stage.add_child(layer)


func _receiver(center: Vector2, mask := 1, albedo := ALBEDO, half := 4.0) -> RID:
	var ci := _item()
	RenderingServer.canvas_item_add_rect(ci, Rect2(center - Vector2(half, half), Vector2(half, half) * 2.0), Color(albedo, albedo, albedo, 1.0))
	RenderingServer.canvas_item_set_light_mask(ci, mask)
	return ci


func _ring_points(c: Vector2, radii: Array, angles: Array) -> Array:
	var pts := []
	for r in radii:
		for a in angles:
			pts.append(c + Vector2(cos(deg_to_rad(a)), sin(deg_to_rad(a))) * r)
	return pts


# Emitters of a colour that is neither black nor white, with and without HDR 2D (the canvas blends in linear light there, board
# task 920): one takes its colour from the item, one from its texture, and both send the same light whatever the viewport. A
# colour decoded twice, or not at all, shows against Forward+ (parity.py): 0.6 decodes to 0.32, twice to 0.08.
func _color_runs(c: Vector2) -> void:
	var color := Color(0.6, 0.35, 0.15)
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	image.fill(color)
	var texture := ImageTexture.create_from_image(image)
	var ring := _ring_points(c, [40, 64, 96], [20, 110, 200, 290])
	var build := func(receivers: bool):
		var tinted := _rect(Rect2(c + Vector2(-24, -8), Vector2(16, 16)), RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER, color)
		RenderingServer.canvas_item_set_gi_emission(tinted, 1.0, true)  # _item() turns the item's own colour off
		var ci := _item()
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(c + Vector2(8, -8), Vector2(16, 16)), texture.get_rid())
		RenderingServer.canvas_item_set_gi_mode(ci, RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER)
		RenderingServer.canvas_item_set_gi_emission(ci, 1.0, true)
		if receivers:
			for p in ring:
				_receiver(p)
	for hdr in [false, true]:
		var suffix := "hdr_color" if hdr else "color"
		await _run(suffix, {"gi": true, "hdr": hdr}, build.bind(false), _rings(c, [32, 48, 72, 96]))
		await _run("consume_" + suffix, {"gi": true, "hdr": hdr}, build.bind(true), [], [], false, ring)


func _consume_runs(c: Vector2) -> void:
	var emit_scale := 0.25
	var ring := _ring_points(c, [40, 64, 96], [20, 110, 200, 290])
	var single := func():
		_emitter(c, emit_scale)
		for p in ring:
			_receiver(p)
	await _run("consume_single", {"gi": true}, single, [], [], false, ring)
	await _run("consume_half", {"gi": true, "env": {"gi_bounce_strength": 0.5}}, single, [], [], false, ring)
	await _run("consume_zero", {"gi": true, "env": {"gi_bounce_strength": 0.0}}, single, [], [], false, ring)
	await _run("consume_off", {"gi": false}, single, [], [], false, ring)
	# Masks: receivers on layer 2 beside those on layer 1, the environment lets layer 1 in; then layers 1 and 2.
	var mask_pts := _ring_points(c, [64], [0, 90, 180, 270])
	var mask_pts2 := _ring_points(c, [64], [45, 135, 225, 315])
	var masks := func():
		_emitter(c, emit_scale)
		for p in mask_pts:
			_receiver(p, 1)
		for p in mask_pts2:
			_receiver(p, 2)
	await _run("consume_mask1", {"gi": true, "env": {"gi_item_mask": 1}}, masks, [], [], false, mask_pts + mask_pts2)
	await _run("consume_mask3", {"gi": true, "env": {"gi_item_mask": 3}}, masks, [], [], false, mask_pts + mask_pts2)
	# A wall between an emitter and receivers on both sides of it, and the same without the wall.
	var wall_pts := []
	for x in [160, 184, 230, 270, 330]:
		for y in [-40, 0, 40]:
			wall_pts.append(Vector2(x, c.y + y))
	for with_wall in [true, false]:
		var build_wall := func():
			_emitter(Vector2(120, c.y), emit_scale)
			if with_wall:
				_rect(Rect2(199, 40, 2, 280), RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER, Color(0, 0, 0, 1))
			for p in wall_pts:
				_receiver(p)
		await _run("consume_wall" if with_wall else "consume_wall_open", {"gi": true}, build_wall, [], [], false, wall_pts)
	# The same wall made of tiles (a TileMapLayer, whose quadrants are canvas items of their own): marked as an occluder it blocks the
	# light like the thin wall, and left at None it lets it through.
	for tile_mode in [RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER, RenderingServer.CANVAS_ITEM_GI_MODE_NONE]:
		var build_tiles := func():
			_emitter(Vector2(120, c.y), emit_scale)
			_tile_wall(192.0, tile_mode)
			for p in wall_pts:
				_receiver(p)
		await _run("consume_wall_tiles" if tile_mode == RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER else "consume_wall_tiles_none", {"gi": true}, build_tiles, [], [], false, wall_pts)
	# z order in the capture: an emitting box and an occluding box on top of each other, either one in front.
	var z_pts := []
	for x in [190, 230, 280]:
		z_pts.append(Vector2(x, c.y))
	for front_emitter in [true, false]:
		var build_z := func():
			_rect(Rect2(100, c.y - 20, 40, 40), RenderingServer.CANVAS_ITEM_GI_MODE_OCCLUDER, Color(0, 0, 0, 1))
			var e := _rect(Rect2(100, c.y - 20, 40, 40), RenderingServer.CANVAS_ITEM_GI_MODE_EMITTER, Color(1, 1, 1, 1), _shader(EMIT * emit_scale))
			RenderingServer.canvas_item_set_z_index(e, 1 if front_emitter else -1)
			for p in z_pts:
				_receiver(p)
		await _run("consume_z_emitter_front" if front_emitter else "consume_z_occluder_front", {"gi": true}, build_z, [], [], false, z_pts)
	# A normal map facing +x: lit by an emitter on its right, not by one on its left; the flat receiver is the control.
	var nrm := func(emitter_x: float, with_normal: bool):
		_emitter(Vector2(emitter_x, c.y), emit_scale * 2.0)
		var ci := _item()
		RenderingServer.canvas_item_set_light_mask(ci, 1)
		var img := Image.create_empty(4, 4, false, Image.FORMAT_RGBA8)
		img.fill(Color(1, 1, 1, 1))
		var diffuse := ImageTexture.create_from_image(img)
		normal_textures.append(diffuse)
		var ct := RenderingServer.canvas_texture_create()
		shaders.append(ct)
		RenderingServer.canvas_texture_set_channel(ct, RenderingServer.CANVAS_TEXTURE_CHANNEL_DIFFUSE, diffuse.get_rid())
		if with_normal:
			var nimg := Image.create_empty(4, 4, false, Image.FORMAT_RGBA8)
			nimg.fill(Color(1.0, 0.5, 0.5, 1.0))
			var ntex := ImageTexture.create_from_image(nimg)
			normal_textures.append(ntex)
			RenderingServer.canvas_texture_set_channel(ct, RenderingServer.CANVAS_TEXTURE_CHANNEL_NORMAL, ntex.get_rid())
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(c - Vector2(8, 8), Vector2(16, 16)), ct, false, Color(ALBEDO, ALBEDO, ALBEDO, 1.0))
	var npts := [c]
	await _run("consume_normal_right", {"gi": true}, nrm.bind(c.x + 110.0, true), [], [], false, npts)
	await _run("consume_normal_left", {"gi": true}, nrm.bind(c.x - 110.0, true), [], [], false, npts)
	await _run("consume_flat_right", {"gi": true}, nrm.bind(c.x + 110.0, false), [], [], false, npts)
	# The same scene with nothing marked for GI and GI off: the picture the "off" runs must equal.
	var build_plain := func():
		var e := _emitter(c, emit_scale)
		RenderingServer.canvas_item_set_gi_mode(e, RenderingServer.CANVAS_ITEM_GI_MODE_NONE)
		for p in ring:
			_receiver(p)
	await _run("consume_plain", {"gi": false}, build_plain, [], [], false, ring)


# ---------------------------------------------------------------- lights that bounce (Light2D.gi_contribute, board task 592)

const LIGHT_COLOR := Color(1.0, 0.6, 0.3)


# A radial light made from code (its texture is the shape's), with nothing marked for GI under it.
func _light(at: Vector2, radius: float, contribute: bool, energy := 1.0, shadow := false) -> PointLight2D:
	var l := PointLight2D.new()
	l.shape = PointLight2D.SHAPE_RADIAL
	l.radius = radius
	l.color = LIGHT_COLOR
	l.energy = energy
	l.shadow_enabled = shadow
	l.position = at
	l.set("gi_contribute", contribute)
	stage.add_child(l)
	return l


# A floor that takes the lights (not part of the capture), so the pictures show them.
func _floor() -> void:
	var ci := _item()
	RenderingServer.canvas_item_add_rect(ci, Rect2(Vector2.ZERO, view), Color(0.3, 0.3, 0.3, 1.0))


# A LightOccluder2D: a closed polygon (a thin wall) or an open polyline along x = 200.
func _occluder(closed: bool, gi_color := Color(0.25, 0.25, 0.25, 1.0), mask := 1, sdf := true) -> LightOccluder2D:
	var poly := OccluderPolygon2D.new()
	poly.closed = closed
	if closed:
		poly.polygon = PackedVector2Array([Vector2(199, 40), Vector2(201, 40), Vector2(201, 320), Vector2(199, 320)])
	else:
		poly.polygon = PackedVector2Array([Vector2(200, 40), Vector2(200, 180), Vector2(200, 320)])
	var o := LightOccluder2D.new()
	o.occluder = poly
	o.occluder_light_mask = mask
	o.sdf_collision = sdf
	o.set("gi_color", gi_color)
	stage.add_child(o)
	return o


func _light_runs(c: Vector2) -> void:
	var cases := {"light_gi": [40.0, true, 1.0], "light_gi_half": [40.0, true, 0.5], "light_gi_big": [80.0, true, 1.0], "light_plain": [40.0, false, 1.0]}
	for run_name in cases:
		var p: Array = cases[run_name]
		# Probes on both sides at twice the radius, outside the light's own texture.
		var r: float = p[0]
		var probes := []
		for side in [-1.0, 1.0]:
			for dy in [-6.0, 6.0]:
				probes.append([c.x + side * r * 2.0, c.y + dy])
		await _run(run_name, {"gi": true}, func(): _floor(); _light(c, p[0], p[1], p[2]), probes, [[c.x, c.y]], true)
	await _run("light_sub", {"gi": true}, func(): _floor(); _light(c, 40.0, true).blend_mode = Light2D.BLEND_MODE_SUB, [], [], true)
	await _run("light_gi_off", {"gi": false}, func(): _floor(); _light(c, 40.0, true), [], [], true)
	await _run("light_plain_off", {"gi": false}, func(): _floor(); _light(c, 40.0, false), [], [], true)
	# A light whose source is inside a wall's footprint: the light's own shadow keeps the far side of the source dark, without
	# shadows it is lit. The capture is read at points of the source on both sides of the occluder.
	var far_side := [[203.0, c.y], [205.0, c.y - 4.0]]
	for shadow in [true, false]:
		await _run("light_shadow" if shadow else "light_noshadow", {"gi": true}, func(): _light(Vector2(190, c.y), 100.0, true, 1.0, shadow); _occluder(true, Color(0, 0, 0, 0.001)), [], far_side)


func _occluder_runs(c: Vector2) -> void:
	var texel := [[199.0, c.y]] # the GI pixel inside the wall (199 to 201 covers its centre at 199)
	var walls := {
		"occ_open": func(): _emitter(Vector2(120, c.y), 1.0),
		"occ_wall": func(): _emitter(Vector2(120, c.y), 1.0); _occluder(true),
		"occ_line": func(): _emitter(Vector2(120, c.y), 1.0); _occluder(false),
		"occ_alpha0": func(): _emitter(Vector2(120, c.y), 1.0); _occluder(true, Color(1, 1, 1, 0)),
		"occ_mask0": func(): _emitter(Vector2(120, c.y), 1.0); _occluder(true, Color(1, 1, 1, 1), 0),
		"occ_white": func(): _emitter(Vector2(120, c.y), 1.0); _occluder(true, Color(1, 1, 1, 1), 1, false),
	}
	for run_name in walls:
		await _run(run_name, {"gi": true}, walls[run_name], _wall_samples(), texel)
	await _occluder_batch_runs(c, texel)
	# A light that bounces, blocked by an occluder with nothing else in the capture.
	var light_probes := [[240.0, c.y], [280.0, c.y], [320.0, c.y]]
	await _run("light_wall", {"gi": true}, func(): _light(Vector2(150, c.y), 30.0, true); _occluder(true), light_probes)
	await _run("light_wall_open", {"gi": true}, func(): _light(Vector2(150, c.y), 30.0, true), light_probes)


# The occluders are merged into one buffer drawn with one call, uploaded again only when one changes (board task 928): the counts,
# and that each kind of change mid run reaches the capture and the light.
func _occluder_batch_runs(c: Vector2, texel: Array) -> void:
	var runs := {
		# Twenty boxes and a line out of the way of the samples: one draw, one upload.
		"occ_many": func():
			_emitter(Vector2(120, c.y), 1.0)
			_occluder(true)
			_occluder(false).position.x = 250.0
			for k in 20:
				_occluder(true).position = Vector2(-150.0 + 4.0 * k, 0.0),
		"occ_moved": func():
			_emitter(Vector2(120, c.y), 1.0)
			var o := _occluder(true)
			o.position.x = 300.0
			_later(func(): o.position.x = 0.0),
		"occ_reshaped": func():
			_emitter(Vector2(120, c.y), 1.0)
			var o := _occluder(true)
			var wall := o.occluder.polygon
			o.occluder.polygon = PackedVector2Array([Vector2(199, 0), Vector2(201, 0), Vector2(201, 8), Vector2(199, 8)])
			_later(func(): o.occluder.polygon = wall),
		# The later of two overlapping occluders covers the earlier one, and takes its color when that changes.
		"occ_recolor": func():
			_emitter(Vector2(120, c.y), 1.0)
			_occluder(true)
			var o := _occluder(true)
			_later(func(): o.set("gi_color", Color.WHITE)),
		# The camera moves through the push constant: the occluders follow it without an upload.
		"occ_camera": func():
			get_viewport().canvas_transform = Transform2D(0.0, Vector2(100, 0))
			_emitter(Vector2(120, c.y), 1.0)
			_occluder(true)
			_later(func(): get_viewport().canvas_transform = Transform2D()),
	}
	for run_name in runs:
		await _run(run_name, {"gi": true}, runs[run_name], _wall_samples(), texel)


func _later(change: Callable) -> void:
	for f in 4:
		await get_tree().process_frame
	change.call()


# The targets of a viewport that is freed while it has GI go with it: the texture memory the viewport's GI took comes back. The same
# with the viewport kept is the control that shows the memory is seen.
func _tex_mem() -> int:
	return int(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED))


func _leak_runs() -> void:
	if only.size() > 0 and not only.has("leak"):
		return
	_clear()
	_apply({"gi": true})
	for free_it in [true, false]:
		for f in 6:
			await get_tree().process_frame
		var before := _tex_mem()
		var sv := SubViewport.new()
		sv.size = Vector2i(640, 360)
		sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		var holder := Node2D.new()
		sv.add_child(holder)
		add_child(sv)
		var ci := RenderingServer.canvas_item_create()
		RenderingServer.canvas_item_set_parent(ci, holder.get_canvas_item())
		RenderingServer.canvas_item_add_circle(ci, Vector2(320, 180), 20.0, Color.WHITE)
		RenderingServer.canvas_item_set_gi_mode(ci, RenderingServer.CANVAS_ITEM_GI_MODE_BOTH)
		for f in 8:
			await get_tree().process_frame
		var with_gi := _tex_mem()
		var vp_info: Dictionary = RenderingServer.viewport_get_canvas_gi_info(sv.get_viewport_rid())
		if free_it:
			RenderingServer.free_rid(ci)
			sv.queue_free()
		for f in 8:
			await get_tree().process_frame
		var after := _tex_mem()
		results["leak" if free_it else "leak_kept"] = {"before": before, "with_gi": with_gi, "after": after, "ran": vp_info.get("ran", false)}
		if not free_it:
			RenderingServer.free_rid(ci)
			sv.queue_free()
			for f in 8:
				await get_tree().process_frame
