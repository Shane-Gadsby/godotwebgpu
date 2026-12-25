extends SceneTree
# Two batches that draw one texture and read it through a uniform with another filter too, as HtmlView's painter does with its data
# texture (board task 825). Both must draw TEXTURE with the item's filter. Before the fix Compatibility set the texture's filter twice a
# batch (the GPU waits for each change), and the second batch drew with the uniform's.

const SHADER := "shader_type canvas_item;\nrender_mode unshaded;\nuniform sampler2D other : %s;\nvoid fragment() { COLOR = texture(TEXTURE, UV) + texture(other, UV) * 0.0; }\n"

var frames := 0
var items: Array[TextureRect] = []


func _initialize() -> void:
	var img := Image.create(2, 1, false, Image.FORMAT_RGBA8)
	img.set_pixel(0, 0, Color.BLACK)
	img.set_pixel(1, 0, Color.WHITE)
	var tex := ImageTexture.create_from_image(img)
	# Rows: two linear items with a nearest uniform, then two nearest items with a linear uniform.
	for i in 4:
		var shader := Shader.new()
		shader.code = SHADER % ("filter_nearest" if i < 2 else "filter_linear")
		var mat := ShaderMaterial.new()
		mat.shader = shader
		mat.set_shader_parameter("other", tex)
		var r := TextureRect.new()
		r.texture = tex
		r.material = mat
		r.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		r.position = Vector2(10 + (i % 2) * 200, 10 + floori(i / 2.0) * 90)
		r.size = Vector2(160, 80)
		r.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR if i < 2 else CanvasItem.TEXTURE_FILTER_NEAREST
		root.add_child(r)
		items.append(r)


func _process(_delta: float) -> bool:
	frames += 1
	if frames < 10:
		return false
	var shot := root.get_texture().get_image()
	var failed := 0
	for i in 4:
		# 0.4 of the way across: a linear filter gives a dark grey (0.3), a nearest one black.
		var at := Vector2i(items[i].position + Vector2(64, 40))
		var v := shot.get_pixelv(at).r
		var ok := (v > 0.2 and v < 0.4) if i < 2 else v < 0.05
		print("gl_batch_texture: item %d read %.3f %s" % [i, v, "ok" if ok else "WRONG"])
		failed += 0 if ok else 1
	print("gl_batch_texture: %s" % ("PASS" if failed == 0 else "FAIL"))
	quit(1 if failed else 0)
	return true
