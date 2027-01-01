extends Node2D
## `items` sprites spread over the screen under `lights` PointLight2D, each a 128 px radial light (arguments after `--`, or the
## query string on the web: items=2000 lights=256 shot=<png> tiled sweep).
## Without `shot` it prints "BENCH {json}" with the median render CPU time of FRAMES frames (and sets window.BENCH_RESULT).
## `sweep` measures every pair of SWEEP_ITEMS and SWEEP_LIGHTS in one run, as "cpu_<items>_<lights>".

const WARMUP := 60
const FRAMES := 300
const SWEEP_ITEMS := [100, 500, 2000]
const SWEEP_LIGHTS := [16, 64, 256]

var _items := 500
var _lights := 64
var _shot := ""
var _frames := 0
var _cpu := PackedFloat64Array()
var _sweep: Array = [] # [items, lights] still to measure
var _result := {}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		if a.begins_with("items="):
			_items = int(a.trim_prefix("items="))
		elif a.begins_with("lights="):
			_lights = int(a.trim_prefix("lights="))
		elif a.begins_with("shot="):
			_shot = a.trim_prefix("shot=")
		elif a == "tiled":
			ProjectSettings.set_setting("rendering/2d/lighting/tiled_lights", true)
		elif a == "sweep":
			for items in SWEEP_ITEMS:
				for lights in SWEEP_LIGHTS:
					_sweep.append([items, lights])
	if not _sweep.is_empty():
		_next()
	_build()
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)


func _next() -> void:
	var config: Array = _sweep.pop_front()
	_items = config[0]
	_lights = config[1]
	_frames = 0
	_cpu.clear()


func _build() -> void:
	var img := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	img.fill(Color(0.25, 0.25, 0.25))
	var tex := ImageTexture.create_from_image(img)
	var columns := int(ceil(sqrt(_items * 16.0 / 9.0)))
	var rows := int(ceil(_items / float(columns)))
	for i in _items:
		var s := Sprite2D.new()
		s.texture = tex
		s.position = Vector2((i % columns + 0.5) * 1280.0 / columns, (i / columns + 0.5) * 720.0 / rows)
		add_child(s)
	var g := GradientTexture2D.new()
	g.fill = GradientTexture2D.FILL_RADIAL
	g.fill_from = Vector2(0.5, 0.5)
	g.fill_to = Vector2(1.0, 0.5)
	g.gradient = Gradient.new()
	g.gradient.colors = PackedColorArray([Color.WHITE, Color.BLACK])
	g.width = 128
	g.height = 128
	var light_columns := int(ceil(sqrt(_lights * 16.0 / 9.0)))
	var light_rows := int(ceil(_lights / float(light_columns)))
	for i in _lights:
		var l := PointLight2D.new()
		l.texture = g
		l.color = Color.from_hsv(fmod(i * 0.13, 1.0), 0.6, 1.0)
		l.position = Vector2((i % light_columns + 0.5) * 1280.0 / light_columns, (i / light_columns + 0.5) * 720.0 / light_rows)
		add_child(l)


func _process(_delta: float) -> void:
	_frames += 1
	var viewport := get_viewport().get_viewport_rid()
	if _shot != "":
		if _frames == 20:
			get_viewport().get_texture().get_image().save_png(_shot)
			get_tree().quit()
		return
	if _frames > WARMUP:
		_cpu.append(RenderingServer.viewport_get_measured_render_time_cpu(viewport) + RenderingServer.get_frame_setup_time_cpu())
	if _frames == WARMUP + FRAMES:
		_cpu.sort()
		var median := _cpu[_cpu.size() / 2]
		_result["cpu_%d_%d" % [_items, _lights]] = median
		if not _sweep.is_empty():
			for child in get_children():
				remove_child(child)
				child.free()
			_next()
			_build()
			return
		_result.merge({"cpu_ms": median, "adapter": RenderingServer.get_video_adapter_name(), "method": RenderingServer.get_current_rendering_method()})
		print("BENCH ", JSON.stringify(_result))
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.BENCH_RESULT = JSON.stringify(%s); window.BENCH_DONE = true;" % JSON.stringify(_result))
		else:
			get_tree().quit()
		set_process(false)
