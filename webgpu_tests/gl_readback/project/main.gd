# Texture read-back on the web with the Compatibility renderer (board task 881). run_web.mjs exports this and loads it with
# ?mode=check (the default) or ?mode=bench&kind=none|viewport|viewport_async|texture, each also with "_full".
#
# check: a synchronous get_image() of each case, then get_image_async() of the same ones on a screen where nothing changes
# (skip_unchanged_frames is on by default on the web), and the reads that must call back with null.
extends Node

const PATTERN := """
shader_type canvas_item;
void fragment() {
	COLOR = vec4(UV.x, UV.y, UV.x * UV.y, 1.0 - 0.5 * UV.x);
}
"""

# Some milliseconds of GPU work at 1920x1080, so a blocking read has something to wait for.
const LOAD := """
shader_type canvas_item;
void fragment() {
	vec2 p = UV * 8.0 + vec2(TIME);
	float v = 0.0;
	for (int i = 0; i < 96; i++) {
		p = vec2(sin(p.y * 1.1 + v), cos(p.x * 1.2 - v)) * 1.7 + UV;
		v += 0.01 * length(p);
	}
	COLOR = vec4(fract(v), UV, 1.0);
}
"""

const BENCH_WARMUP := 60
const BENCH_FRAMES := 240

var query := {}
var failed := 0
var viewports := {}
var textures := {}

var bench_kind := ""
var bench_texture: Texture2D
var bench_frame := 0
var bench_call_usec := 0
var bench_start_usec := 0
var bench_arrived := 0


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else ""
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	set_process(false)
	if query.get("mode", "check") == "bench":
		_bench_setup(query.get("kind", "none"))
	else:
		_check()


func _rect(p_code: String, p_size: Vector2) -> ColorRect:
	var shader := Shader.new()
	shader.code = p_code
	var material := ShaderMaterial.new()
	material.shader = shader
	var rect := ColorRect.new()
	rect.size = p_size
	rect.material = material
	return rect


func _viewport(p_name: String, p_size: Vector2i, p_transparent: bool, p_hdr: bool) -> void:
	var viewport := SubViewport.new()
	viewport.size = p_size
	viewport.transparent_bg = p_transparent
	viewport.use_hdr_2d = p_hdr
	viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
	viewport.add_child(_rect(PATTERN, Vector2(p_size) * Vector2(1.0, 0.75)))
	add_child(viewport)
	viewports[p_name] = viewport
	textures[p_name] = viewport.get_texture()


func _say(p_text: String) -> void:
	print("GLREAD " + p_text)


func _expect(p_name: String, p_ok: bool, p_detail := "") -> void:
	if not p_ok:
		failed += 1
	_say("%s %s %s" % ["PASS" if p_ok else "FAIL", p_name, p_detail])


func _digest(p_image: Image) -> String:
	if p_image == null:
		return "null"
	var context := HashingContext.new()
	context.start(HashingContext.HASH_MD5)
	context.update(p_image.get_data())
	return "%dx%d f%d m%d %s" % [p_image.get_width(), p_image.get_height(), p_image.get_format(), int(p_image.has_mipmaps()), context.finish().hex_encode()]


# The page counts the GL calls (run_web.mjs); this reads and clears the counts.
func _calls() -> Dictionary:
	var text := str(JavaScriptBridge.eval("window.glTake ? JSON.stringify(window.glTake()) : '{}'"))
	return JSON.parse_string(text)


func _frames(p_count: int) -> void:
	for i in p_count:
		await get_tree().process_frame


func _check() -> void:
	_viewport("opaque", Vector2i(317, 129), false, false)
	_viewport("transparent", Vector2i(128, 64), true, false)
	_viewport("hdr", Vector2i(64, 32), false, true)
	_viewport("large", Vector2i(1920, 1080), false, false)
	var source := Image.create_empty(97, 33, false, Image.FORMAT_RGB8)
	for y in source.get_height():
		for x in source.get_width():
			source.set_pixel(x, y, Color8(x * 2, y * 7, (x + y) % 256))
	textures["image"] = ImageTexture.create_from_image(source)
	source.generate_mipmaps()
	textures["mipmapped"] = ImageTexture.create_from_image(source)
	await _frames(20)

	var sync := {}
	for key: String in textures:
		_calls()
		var image: Image = textures[key].get_image()
		var calls := _calls()
		sync[key] = _digest(image)
		_say("sync %s %s calls %s" % [key, sync[key], JSON.stringify(calls)])
	var seen: Image = textures["opaque"].get_image()
	var sample := seen.get_pixel(158, 48)
	_expect("sync_content", absf(sample.r - 0.4) < 0.02 and absf(sample.g - 0.425) < 0.02, str(sample))

	# Nothing changes from here: no frame is drawn unless the reads themselves ask for what they need.
	await _frames(20)
	var drawn_before := Engine.get_frames_drawn()
	_calls()
	var results := []
	var order: Array[String] = []
	for key: String in textures:
		textures[key].get_image_async(func(image: Image):
			results.push_back([key, _digest(image), Engine.get_process_frames()])
			order.push_back(key))
	var asked := Engine.get_process_frames()
	RenderingServer.texture_2d_get_async(RID(), func(image: Image):
		order.push_back("invalid")
		results.push_back(["invalid", _digest(image), Engine.get_process_frames()]))
	_expect("async_never_inline", results.is_empty())
	await _frames(60)
	var calls := _calls()
	_say("async calls %s drawn %d" % [JSON.stringify(calls), Engine.get_frames_drawn() - drawn_before])
	_expect("async_all_arrive", results.size() == textures.size() + 1, "%d of %d" % [results.size(), textures.size() + 1])
	var wanted: Array[String] = []
	wanted.assign(textures.keys())
	wanted.push_back("invalid")
	_expect("async_order", order == wanted, str(order))
	for result: Array in results:
		var expected: String = sync.get(result[0], "null")
		_expect("async_equals_sync_" + result[0], result[1] == expected, "%s, %d frames" % [result[1], result[2] - asked])

	# A texture freed before its pixels are back calls back with null, whether the copy was issued or not.
	for wait in [0, 1]:
		var doomed := ImageTexture.create_from_image(source)
		var got := []
		doomed.get_image_async(func(image: Image): got.push_back(_digest(image)))
		if wait:
			await get_tree().process_frame
		var early := got.size()
		doomed = null
		await _frames(30)
		_expect("freed_after_%d_frames" % wait, got.size() == 1 and (got[0] == "null" or early == 1), str(got))

	# A viewport resized after its read was asked for gives the frame that was drawn when it was copied.
	var sizes := []
	viewports["transparent"].get_texture().get_image_async(func(image: Image): sizes.push_back(image.get_size() if image else Vector2i()))
	await get_tree().process_frame
	viewports["transparent"].size = Vector2i(200, 100)
	await _frames(30)
	_expect("resized_after_request", sizes.size() == 1 and sizes[0] == Vector2i(128, 64), str(sizes))

	# The viewport's own texture follows its new size, whichever way it is read.
	viewports["transparent"].render_target_update_mode = SubViewport.UPDATE_ONCE
	await _frames(20)
	var now: Image = textures["transparent"].get_image()
	_expect("resized_sync", now != null and now.get_size() == Vector2i(200, 100), _digest(now))
	var later := []
	textures["transparent"].get_image_async(func(image: Image): later.push_back(_digest(image)))
	await _frames(30)
	_expect("resized_async", later.size() == 1 and later[0] == _digest(now), str(later))
	_say("done, %d failed" % failed)


func _bench_setup(p_kind: String) -> void:
	bench_kind = p_kind.trim_suffix("_full")
	# "_full": the window itself is 1920x1080 and its viewport is read, presented every frame. Otherwise a SubViewport of that
	# size behind a small window: under Xvfb presenting a large canvas alone takes tens of milliseconds and hides the read.
	var viewport: Viewport = get_viewport()
	if p_kind.ends_with("_full"):
		add_child(_rect(LOAD, Vector2(1920, 1080)))
	else:
		var sub_viewport := SubViewport.new()
		sub_viewport.size = Vector2i(1920, 1080)
		sub_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		sub_viewport.add_child(_rect(LOAD, Vector2(1920, 1080)))
		add_child(sub_viewport)
		viewport = sub_viewport
	if bench_kind == "texture":
		var source := Image.create_empty(1920, 1080, false, Image.FORMAT_RGBA8)
		source.fill(Color(0.25, 0.5, 0.75))
		bench_texture = ImageTexture.create_from_image(source)
	else:
		bench_texture = viewport.get_texture()
	set_process(true)


func _process(_delta: float) -> void:
	bench_frame += 1
	if bench_frame == BENCH_WARMUP:
		bench_start_usec = Time.get_ticks_usec()
		bench_call_usec = 0
		bench_arrived = 0
		JavaScriptBridge.eval("window.glFrameStart && window.glFrameStart()")
	var before := Time.get_ticks_usec()
	match bench_kind:
		"viewport", "texture":
			var image := bench_texture.get_image()
			if image != null:
				bench_arrived += 1
		"viewport_async":
			bench_texture.get_image_async(func(image: Image):
				if image != null:
					bench_arrived += 1)
	bench_call_usec += Time.get_ticks_usec() - before
	if bench_frame == BENCH_WARMUP + BENCH_FRAMES:
		set_process(false)
		var main_ms := float(JavaScriptBridge.eval("window.glFrameTake ? window.glFrameTake() : -1"))
		print("GLBENCH " + JSON.stringify({
			"kind": bench_kind,
			"size": str(bench_texture.get_size()),
			"call_ms": bench_call_usec / 1000.0 / BENCH_FRAMES,
			"frame_ms": (Time.get_ticks_usec() - bench_start_usec) / 1000.0 / BENCH_FRAMES,
			"main_ms": main_ms,
			"arrived": bench_arrived,
		}))
