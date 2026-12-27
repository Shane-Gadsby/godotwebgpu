## Draws one noisy scene with sharpening and noise reduction at several sizes into a 1920x1080 viewport, then compares a
## crop of each with the kernels worked out here from the picture without them: the sharpening has to match the square
## kernel of camera_finish_inc.glsl, the two-pass noise reduction to come close to it and to match its own two passes.
extends Node

const SIZE := Vector2i(1920, 1080)
# Where the pictures are compared: across the shapes' edges.
const CROP := Rect2i(800, 430, 160, 90)

# Name -> CameraAttributes properties. The sizes are pixels of a 1080-line frame, so of this one.
const VARIANTS := {
	"off": {},
	"sharp_r05": {"sharpening_radius": 0.5},
	"sharp_r1": {"sharpening_radius": 1.0},
	"sharp_r2": {"sharpening_radius": 2.0},
	"sharp_r4": {"sharpening_radius": 4.0},
	"nr_s1": {"noise_reduction_strength": 1.0},
	"nr_s4": {"noise_reduction_strength": 4.0},
	"nr_chroma": {"noise_reduction_strength": 2.0, "noise_reduction_chroma_only": true},
	"both": {"noise_reduction_strength": 1.0, "sharpening_radius": 1.0},
}

var _viewport: SubViewport
var _camera: Camera3D
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out := args[0] if not args.is_empty() else "user://"
	var reference := args[1] if args.size() > 1 else ""
	for variant in VARIANTS:
		_camera.attributes = _attributes(VARIANTS[variant])
		await _shoot(variant, out)
	# All three effects at once, and the clean picture the overlay reads.
	_camera.attributes = _attributes(VARIANTS["both"])
	_camera.monitoring_visible_in_output = true
	_camera.monitoring_zebras_enabled = true
	_camera.monitoring_zebras_level = 45.0
	_camera.monitoring_clean_texture_enabled = true
	await _shoot("both_zebras", out)
	var clean := _camera.get_monitoring_clean_texture().get_image()
	clean.convert(Image.FORMAT_RGB8)
	clean.save_png(out.path_join("clean.png"))
	_images["clean"] = clean
	_camera.monitoring_zebras_enabled = false
	_camera.monitoring_clean_texture_enabled = false
	# The other render target formats: opaque LDR is RGB10_A2, HDR 2D is RGBA16F.
	_viewport.transparent_bg = false
	for variant in ["off", "sharp_r2", "nr_s1", "both"]:
		_camera.attributes = _attributes(VARIANTS[variant])
		await _shoot(variant, out, "_opaque")
	_viewport.use_hdr_2d = true
	for variant in ["off", "sharp_r2", "nr_s1", "both"]:
		_camera.attributes = _attributes(VARIANTS[variant])
		await _shoot(variant, out, "_hdr")

	if not reference.is_empty():
		for name in _images:
			var other := Image.load_from_file(reference.path_join(name + ".png"))
			if other:
				other.convert(Image.FORMAT_RGB8)
				print("ref  %s mean %.3f" % [name, _difference(_images[name], other, Rect2i(Vector2i.ZERO, SIZE)).x])
	_check()
	print("gl_camera_finish: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _shoot(p_variant: String, p_out: String, p_suffix := "") -> void:
	for i in 4:
		await RenderingServer.frame_post_draw
	var image := _viewport.get_texture().get_image()
	# An HDR 2D target holds linear light in every renderer, Compatibility too since it blends in linear (task 920).
	if _viewport.use_hdr_2d:
		image.convert(Image.FORMAT_RGBAH)
		image.linear_to_srgb()
	image.convert(Image.FORMAT_RGB8)
	image.save_png(p_out.path_join(p_variant + p_suffix + ".png"))
	_images[p_variant + p_suffix] = image


func _attributes(p_settings: Dictionary) -> CameraAttributesPractical:
	var attributes := CameraAttributesPractical.new()
	attributes.sharpening_enabled = p_settings.has("sharpening_radius")
	attributes.sharpening_amount = 1.5
	attributes.noise_reduction_enabled = p_settings.has("noise_reduction_strength")
	for property in p_settings:
		attributes.set(property, p_settings[property])
	return attributes


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.transparent_bg = true # RGBA8, which reads back exactly.
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_camera = Camera3D.new()
	_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	_camera.size = 9.0
	_camera.position = Vector3(0, 0, 10)
	_viewport.add_child(_camera)
	_quad(Vector3(0, 0, -1), Vector2(16, 9), _noise(Color(0.35, 0.4, 0.55), 1))
	_quad(Vector3(-0.2, 0.1, 0), Vector2(0.9, 0.5), _noise(Color(0.8, 0.45, 0.25), 2))
	_quad(Vector3(0.45, -0.1, 0.1), Vector2(0.35, 0.7), _noise(Color(0.15, 0.15, 0.17), 3))


# A noisy flat color, one texel a pixel: what noise reduction smooths and sharpening raises.
func _noise(p_color: Color, p_seed: int) -> ImageTexture:
	var random := RandomNumberGenerator.new()
	random.seed = p_seed
	var image := Image.create_empty(SIZE.x, SIZE.y, false, Image.FORMAT_RGB8)
	for y in SIZE.y:
		for x in SIZE.x:
			var n := random.randfn(0.0, 0.025)
			image.set_pixel(x, y, Color(p_color.r + n, p_color.g + n, p_color.b + n + random.randfn(0.0, 0.015)))
	return ImageTexture.create_from_image(image)


func _quad(p_at: Vector3, p_size: Vector2, p_texture: Texture2D) -> void:
	var mesh := QuadMesh.new()
	mesh.size = p_size
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	material.albedo_texture = p_texture
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = p_at
	_viewport.add_child(instance)


# Mean (x) and largest (y) difference per channel over a region, in 8-bit steps.
func _difference(p_a: Image, p_b: Image, p_region: Rect2i) -> Vector2:
	var a: PackedByteArray = p_a.get_region(p_region).get_data()
	var b: PackedByteArray = p_b.get_region(p_region).get_data()
	var sum := 0
	var largest := 0
	for i in a.size():
		var d := absi(a[i] - b[i])
		sum += d
		largest = maxi(largest, d)
	return Vector2(float(sum) / a.size(), largest)


func _expect(p_ok: bool, p_what: String, p_value: Vector2) -> void:
	print("%s %s (mean %.3f, largest %d)" % ["ok  " if p_ok else "FAIL", p_what, p_value.x, int(p_value.y)])
	if not p_ok:
		_failures += 1


# The picture's pixels around the crop, for the CPU kernels.
var _data: PackedByteArray


# A bilinear fetch at a position in pixels (centers at .5), from 0 to 1.
func _fetch(p_x: float, p_y: float) -> Vector3:
	var x := p_x - 0.5
	var y := p_y - 0.5
	var x0 := floori(x)
	var y0 := floori(y)
	var fx := x - x0
	var fy := y - y0
	var i := (y0 * SIZE.x + x0) * 3
	var j := i + SIZE.x * 3
	var top := Vector3(_data[i], _data[i + 1], _data[i + 2]).lerp(Vector3(_data[i + 3], _data[i + 4], _data[i + 5]), fx)
	var bottom := Vector3(_data[j], _data[j + 1], _data[j + 2]).lerp(Vector3(_data[j + 3], _data[j + 4], _data[j + 5]), fx)
	return top.lerp(bottom, fy) / 255.0


static func _taps(p_sigma: float) -> int:
	return clampi(ceili(2.0 * p_sigma), 1, 4)


static func _luma(p_color: Vector3) -> float:
	return p_color.dot(Vector3(0.2126, 0.7152, 0.0722))


static func _ycc(p_color: Vector3) -> Vector3:
	var y := _luma(p_color)
	return Vector3(y, (p_color.z - y) / 1.8556, (p_color.x - y) / 1.5748)


static func _rgb(p_ycc: Vector3) -> Vector3:
	var r := p_ycc.x + 1.5748 * p_ycc.z
	var b := p_ycc.x + 1.8556 * p_ycc.y
	return Vector3(r, (p_ycc.x - 0.2126 * r - 0.0722 * b) / 0.7152, b)


# The two passes noise reduction is drawn as, the first one rounded to the 8 bits its target keeps.
var _first_pass := {}


func _reduced_two_pass(p_x: float, p_y: float, p_strength: float, p_chroma_only: bool) -> Vector3:
	var center := _ycc(_fetch(p_x, p_y))
	var sigma := 1.0 + 0.5 * p_strength
	var taps := _taps(sigma)
	var step := 2.0 * sigma / taps
	var values: Array[Vector3] = []
	for i in range(-taps, taps + 1):
		# The pass reads between two rows of the first one.
		var y := p_y + i * step - 0.5
		var y0 := floori(y)
		values.append(_horizontal(p_x, y0 + 0.5, p_strength, p_chroma_only).lerp(_horizontal(p_x, y0 + 1.5, p_strength, p_chroma_only), y - y0))
	return _rgb(_bilateral(center, values, step, sigma, 0.04 * p_strength * 0.8, p_chroma_only))


func _horizontal(p_x: float, p_y: float, p_strength: float, p_chroma_only: bool) -> Vector3:
	var key := Vector4(p_x, p_y, p_strength, float(p_chroma_only))
	if not _first_pass.has(key):
		var sigma := 1.0 + 0.5 * p_strength
		var taps := _taps(sigma)
		var step := 2.0 * sigma / taps
		var values: Array[Vector3] = []
		for i in range(-taps, taps + 1):
			values.append(_ycc(_fetch(p_x + i * step, p_y)))
		var out := _bilateral(values[taps], values, step, sigma, 0.04 * p_strength, p_chroma_only)
		var bias := Vector3(0.0, 0.5, 0.5)
		_first_pass[key] = ((out + bias).clamp(Vector3.ZERO, Vector3.ONE) * 255.0).round() / 255.0 - bias
	return _first_pass[key]


static func _bilateral(p_center: Vector3, p_taps: Array[Vector3], p_step: float, p_sigma: float, p_range_sigma: float, p_chroma_only: bool) -> Vector3:
	var luma := 0.0
	var luma_weight := 0.0
	var chroma := Vector2.ZERO
	var chroma_weight := 0.0
	var reach := p_taps.size() / 2
	for i in p_taps.size():
		var offset := (i - reach) * p_step
		var d := p_taps[i] - p_center
		var ws := exp(-offset * offset / (2.0 * p_sigma * p_sigma))
		var wl := ws * exp(-d.x * d.x / (2.0 * p_range_sigma * p_range_sigma))
		var wc := ws * exp(-d.length_squared() / (8.0 * p_range_sigma * p_range_sigma))
		luma += p_taps[i].x * wl
		luma_weight += wl
		chroma += Vector2(p_taps[i].y, p_taps[i].z) * wc
		chroma_weight += wc
	chroma /= chroma_weight
	return Vector3(p_center.x if p_chroma_only else luma / luma_weight, chroma.x, chroma.y)


# cf_sharpen() and cf_noise_reduction() on the crop of an image.
func _oracle(p_input: Image, p_kernel: Callable) -> Image:
	_data = p_input.get_data()
	_first_pass.clear()
	var result := p_input.duplicate() as Image
	for y in range(CROP.position.y, CROP.end.y):
		for x in range(CROP.position.x, CROP.end.x):
			var c: Vector3 = p_kernel.call(x + 0.5, y + 0.5)
			result.set_pixel(x, y, Color8(roundi(clampf(c.x, 0.0, 1.0) * 255.0), roundi(clampf(c.y, 0.0, 1.0) * 255.0), roundi(clampf(c.z, 0.0, 1.0) * 255.0)))
	return result


func _sharpened(p_x: float, p_y: float, p_sigma: float) -> Vector3:
	var center := _fetch(p_x, p_y)
	var y := _luma(center)
	var taps := _taps(p_sigma)
	var step := 2.0 * p_sigma / taps
	var blur := 0.0
	var weight := 0.0
	for j in range(-taps, taps + 1):
		for i in range(-taps, taps + 1):
			var w := exp(-(i * i + j * j) * step * step / (2.0 * p_sigma * p_sigma))
			blur += _luma(_fetch(p_x + i * step, p_y + j * step)) * w
			weight += w
	blur /= weight
	var reach := maxf(1.0, p_sigma)
	var low := y
	var high := y
	for j in range(-1, 2):
		for i in range(-1, 2):
			var n := _luma(_fetch(p_x + i * reach, p_y + j * reach))
			low = minf(low, n)
			high = maxf(high, n)
	var halo: float = CameraAttributesPractical.new().sharpening_halo
	var sharpened := clampf(y + 1.5 * (y - blur), low - halo * (high - low), high + halo * (high - low))
	return center + Vector3.ONE * (sharpened - y)


func _reduced(p_x: float, p_y: float, p_strength: float, p_chroma_only: bool) -> Vector3:
	var sigma := 1.0 + 0.5 * p_strength
	var range_sigma := 0.04 * p_strength
	var center := _ycc(_fetch(p_x, p_y))
	var taps := _taps(sigma)
	var step := 2.0 * sigma / taps
	var luma := 0.0
	var luma_weight := 0.0
	var chroma := Vector2.ZERO
	var chroma_weight := 0.0
	for j in range(-taps, taps + 1):
		for i in range(-taps, taps + 1):
			var tap := _ycc(_fetch(p_x + i * step, p_y + j * step))
			var d := tap - center
			var ws := exp(-(i * i + j * j) * step * step / (2.0 * sigma * sigma))
			var wl := ws * exp(-d.x * d.x / (2.0 * range_sigma * range_sigma))
			var wc := ws * exp(-d.length_squared() / (8.0 * range_sigma * range_sigma))
			luma += tap.x * wl
			luma_weight += wl
			chroma += Vector2(tap.y, tap.z) * wc
			chroma_weight += wc
	chroma /= chroma_weight
	return _rgb(Vector3(center.x if p_chroma_only else luma / luma_weight, chroma.x, chroma.y))


func _against(p_name: String, p_input: String, p_kernel: Callable, p_mean: float, p_largest: int) -> void:
	var expected := _oracle(_images[p_input], p_kernel)
	var value := _difference(_images[p_name], expected, CROP)
	_expect(value.x <= p_mean and value.y <= p_largest, "%s is %s of %s" % [p_name, "the two passes" if p_kernel.get_method() == &"_reduced_two_pass" else "the square kernel", p_input], value)


func _check() -> void:
	var whole := Rect2i(Vector2i.ZERO, SIZE)
	for name in ["sharp_r05", "sharp_r1", "sharp_r2", "sharp_r4", "nr_s1", "nr_s4", "nr_chroma", "both"]:
		var changed := _difference(_images[name], _images["off"], whole)
		_expect(changed.x > 0.2, "%s changes the picture" % name, changed)
	for radius: float in [0.5, 1.0, 2.0, 4.0]:
		_against("sharp_r%s" % str(radius).replace(".0", "").replace(".", ""), "off", _sharpened.bind(radius), 0.35, 2)
	_against("nr_s1", "off", _reduced.bind(1.0, false), 0.8, 10)
	_against("nr_s4", "off", _reduced.bind(4.0, false), 1.2, 14)
	_against("nr_chroma", "off", _reduced.bind(2.0, true), 0.8, 10)
	_against("nr_s1", "off", _reduced_two_pass.bind(1.0, false), 0.5, 2)
	_against("nr_s4", "off", _reduced_two_pass.bind(4.0, false), 0.5, 2)
	_against("nr_chroma", "off", _reduced_two_pass.bind(2.0, true), 0.5, 2)
	# Chained: the sharpening of the picture noise reduction made.
	_against("both", "nr_s1", _sharpened.bind(1.0), 0.35, 2)
	var clean := _difference(_images["clean"], _images["both"], whole)
	_expect(clean.x < 0.05, "the clean picture is the one with both effects", clean)
	var zebras := _difference(_images["both_zebras"], _images["both"], whole)
	_expect(zebras.x > 0.2, "zebras are drawn over it", zebras)
	for name in ["sharp_r2", "nr_s1", "both"]:
		var opaque := _difference(_images[name + "_opaque"], _images[name], whole)
		_expect(opaque.x < 0.6, "%s is the same in an RGB10_A2 target" % name, opaque)
		var hdr := _difference(_images[name + "_hdr"], _images[name], whole)
		_expect(hdr.x < 0.6, "%s is the same in an HDR 2D target" % name, hdr)
