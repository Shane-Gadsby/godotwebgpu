extends Node
## Uploads block-compressed textures and checks what arrives. Random bytes are valid BC blocks, so no compressor is
## needed. See run.sh.

const SIZE := 2048
const FORMATS := [["BC1", RenderingDevice.DATA_FORMAT_BC1_RGBA_UNORM_BLOCK, Image.FORMAT_DXT1, 8], ["BC3", RenderingDevice.DATA_FORMAT_BC3_UNORM_BLOCK, Image.FORMAT_DXT5, 16], ["BC7", RenderingDevice.DATA_FORMAT_BC7_UNORM_BLOCK, Image.FORMAT_BPTC_RGBA, 16]]

var rd: RenderingDevice
var fails := 0


func _bytes(p_size: int, p_seed: int) -> PackedByteArray:
	var rng := RandomNumberGenerator.new()
	rng.seed = p_seed
	var words := PackedInt32Array()
	words.resize(mini(p_size / 4, 65536))
	for i in words.size():
		words[i] = rng.randi() - 2147483648
	var chunk := words.to_byte_array()
	var out := PackedByteArray()
	var k := 0
	while out.size() < p_size:
		chunk.encode_u32(0, k * 7919 + p_seed)
		k += 1
		out.append_array(chunk)
	return out.slice(0, p_size)


func _size_with_mipmaps(p_block_bytes: int) -> int:
	var total := 0
	var side := SIZE
	while side >= 1:
		var blocks := maxi(1, side / 4)
		total += blocks * blocks * p_block_bytes
		side /= 2
	return total


func _check(p_what: String, p_ok: bool) -> void:
	if not p_ok:
		fails += 1
	print("CHECK %s %s" % ["ok" if p_ok else "FAIL", p_what])


func _read(p_texture: RID, p_layer: int) -> PackedByteArray:
	var got := [PackedByteArray()]
	rd.texture_get_data_async(p_texture, p_layer, func(p_data: PackedByteArray) -> void: got[0] = p_data)
	for i in 300:
		await get_tree().process_frame
		if not got[0].is_empty():
			break
	return got[0]


## Native only: every byte read back, and the device memory an upload takes.
func _read_back() -> void:
	for f: Array in FORMATS:
		var size := _size_with_mipmaps(f[3])
		var first := _bytes(size, 1)
		var second := _bytes(size, 2)
		var format := RDTextureFormat.new()
		format.format = f[1]
		format.width = SIZE
		format.height = SIZE
		format.mipmaps = 12
		format.usage_bits = RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_CAN_UPDATE_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
		var before := rd.get_memory_usage(RenderingDevice.MEMORY_TOTAL)
		var texture := rd.texture_create(format, RDTextureView.new(), [first])
		var taken := rd.get_memory_usage(RenderingDevice.MEMORY_TOTAL) - before
		# The staging buffer grows to a power of two, so up to twice the texture on top of the texture itself.
		_check("%s memory: %.1f MiB for a %.1f MiB texture" % [f[0], taken / 1048576.0, size / 1048576.0], taken < size * 3)
		_check(f[0] + " create", await _read(texture, 0) == first)
		rd.texture_update(texture, 0, second)
		_check(f[0] + " update", await _read(texture, 0) == second)
		rd.free_rid(texture)


func _picture(p_viewport: SubViewport) -> String:
	for i in 60:
		await get_tree().process_frame
	var seen := 0
	for i in 300:
		await get_tree().process_frame
		var image := p_viewport.get_texture().get_image()
		if image == null or image.is_empty():
			continue
		seen += 1
		if seen < 4: # On the web a readback can be a few frames old.
			continue
		image.convert(Image.FORMAT_RGB8)
		var hash := HashingContext.new()
		hash.start(HashingContext.HASH_MD5)
		hash.update(image.get_data())
		return hash.finish().hex_encode()
	return "none"


## The same pictures on every platform: an array without mipmaps goes up in one piece (_texture_initialize_layered()).
func _draw_arrays() -> void:
	for f: Array in FORMATS:
		var images: Array[Image] = []
		for i in 4:
			images.append(Image.create_from_data(512, 512, false, f[2], _bytes(128 * 128 * f[3], 10 + i)))
		var array := Texture2DArray.new()
		array.create_from_images(images)
		var shader := Shader.new()
		shader.code = "shader_type canvas_item; uniform sampler2DArray layers : filter_nearest; void fragment() { COLOR = vec4(texelFetch(layers, ivec3(ivec2(UV * 512.0), int(UV.x * 2.0) + 2 * int(UV.y * 2.0)), 0).rgb, 1.0); }"
		var material := ShaderMaterial.new()
		material.shader = shader
		material.set_shader_parameter("layers", array)
		var viewport := SubViewport.new()
		viewport.size = Vector2i(512, 512)
		viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		add_child(viewport)
		var rect := ColorRect.new()
		rect.size = Vector2(512, 512)
		rect.material = material
		viewport.add_child(rect)
		print("PICTURE %s array %s" % [f[0], await _picture(viewport)])
		viewport.queue_free()


func _ready() -> void:
	rd = RenderingServer.get_rendering_device()
	print("ADAPTER ", RenderingServer.get_video_adapter_name())
	for i in 10:
		await get_tree().process_frame
	if not OS.has_feature("web"):
		await _read_back()
	await _draw_arrays()
	print("DONE ", fails)
	if not OS.has_feature("web"):
		get_tree().quit(1 if fails else 0)
