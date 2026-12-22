extends Node
# A repeating texture repeats (board task 574). Needs a window: native Forward+ (Xvfb is fine) or a web export.
# A node: native.gd (a SceneTree script) and web/main.tscn (the export) both add it.
#
# A full-screen quad, seen by an orthographic camera, carries a random 16x16 texture at uv scale 4, so the picture is the
# same tile four times across. For every texture filter the material offers, with texture repeat on (the default), a
# pixel and the pixel one tile (a quarter of the width) further right must be the same colour. A sampler that clamps
# instead shows the first tile once and its edge pixels stretched after it.
#
# This is the web bug of task 574: on the web a NEAREST (no mipmaps) texture did not repeat in any Forward+ scene, because
# the driver gave the NonFiltering binding of that sampler a fixed clamp-to-edge sampler instead of its own.
const WARMUP := 20
const WAIT := 6
const FILTERS := {
	"nearest": BaseMaterial3D.TEXTURE_FILTER_NEAREST,
	"linear": BaseMaterial3D.TEXTURE_FILTER_LINEAR,
	"nearest_mipmaps": BaseMaterial3D.TEXTURE_FILTER_NEAREST_WITH_MIPMAPS,
	"linear_mipmaps": BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS,
}
# The largest share of probed pixels that may differ from the one a tile away (tile edges and filtering move a few).
const MAX_MISMATCH := 0.03

var mat := StandardMaterial3D.new()
var names: Array = FILTERS.keys()
var frame := 0
var step := 0
var wait := 0
var failed := false
var out_dir := OS.get_environment("OUT_DIR")
var web_images: bool = OS.has_feature("web") and bool(JavaScriptBridge.eval("new URLSearchParams(location.search).has('images') ? 1 : 0"))


func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var img := Image.create(16, 16, true, Image.FORMAT_RGB8)
	var rng := RandomNumberGenerator.new()
	rng.seed = 574
	for y in 16:
		for x in 16:
			img.set_pixel(x, y, Color(rng.randf(), rng.randf(), rng.randf()))
	img.generate_mipmaps()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_texture = ImageTexture.create_from_image(img)
	mat.uv1_scale = Vector3(4.0, 4.0, 1.0)
	var size := get_viewport().get_visible_rect().size
	var quad := QuadMesh.new()
	quad.size = Vector2(4.0 * size.x / size.y, 4.0)
	var mi := MeshInstance3D.new()
	mi.mesh = quad
	mi.material_override = mat
	add_child(mi)
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 4.0
	cam.position = Vector3(0.0, 0.0, 5.0)
	add_child(cam)


func _process(_delta: float) -> void:
	frame += 1
	if frame < WARMUP:
		return
	if wait == 0:
		mat.texture_filter = FILTERS[names[step]]
		wait = WAIT
		return
	wait -= 1
	if wait > 0:
		return
	var img := get_tree().root.get_texture().get_image()
	if img == null or img.is_empty():
		wait = 2 # A web readback arrives a frame or two late.
		return
	img.convert(Image.FORMAT_RGB8)
	_check(names[step], img)
	step += 1
	if step >= names.size():
		print("RESULT sampler_repeat cases=%d" % names.size())
		if OS.has_feature("web"):
			set_process(false)
		else:
			get_tree().quit(1 if failed else 0)


func _check(p_name: String, p_img: Image) -> void:
	var w := p_img.get_width()
	var h := p_img.get_height()
	var tile := w / 4
	var probed := 0
	var differing := 0
	for y in range(2, h - 2, 3):
		for x in range(2, w - tile - 2, 3):
			var a := p_img.get_pixel(x, y)
			var b := p_img.get_pixel(x + tile, y)
			probed += 1
			if absf(a.r - b.r) + absf(a.g - b.g) + absf(a.b - b.b) > 0.12:
				differing += 1
	var share := float(differing) / float(maxi(probed, 1))
	var ok := share <= MAX_MISMATCH
	print("CHECK %s sampler_repeat %s: a texture repeats (%.4f of %d probed pixels differ from the one a tile away, at most %.2f)" % ["PASS" if ok else "FAIL", p_name, share, probed, MAX_MISMATCH])
	failed = failed or not ok
	if OS.has_feature("web") and web_images:
		print("IMG %s %s" % [p_name, Marshalls.raw_to_base64(p_img.save_png_to_buffer())])
	if out_dir != "":
		p_img.save_png("%s/%s.png" % [out_dir, p_name])
