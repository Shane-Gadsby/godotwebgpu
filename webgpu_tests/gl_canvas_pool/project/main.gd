extends Node2D
# Prints one "POOL <phase> bytes=<buffer bytes>" line for each phase, and a hash of the picture where it must not change while
# the instance data pool grows. Every rect is one instance (128 bytes) of the pool.

const BUSY_FRAMES := 30
const IDLE_FRAMES := 1500


class Rects extends Node2D:
	var count := 100
	var origin := Vector2()

	func _draw() -> void:
		for i in count:
			var cell := Vector2(i % 300, i / 300)
			draw_rect(Rect2(origin + cell * 2.0, Vector2(2, 2)), Color.from_hsv(fmod(i * 0.0137, 1.0), 0.8, 0.9))


func _rects(parent: Node, count: int, origin: Vector2) -> Rects:
	var node := Rects.new()
	node.count = count
	node.origin = origin
	parent.add_child(node)
	return node


func _layers(count: int, rects: int) -> Array[Node]:
	var made: Array[Node] = []
	for i in count:
		var layer := CanvasLayer.new()
		layer.layer = i + 1
		add_child(layer)
		_rects(layer, rects, Vector2(10, 20 + i * 55))
		made.append(layer)
	return made


# Lights that reach one layer each: their uniforms differ between the canvases of one frame.
func _lights() -> void:
	var texture := GradientTexture2D.new()
	texture.width = 640
	texture.height = 360
	texture.gradient = Gradient.new()
	texture.gradient.colors = PackedColorArray([Color.WHITE, Color.WHITE])
	var colors := [Color(1, 0, 0), Color(0, 1, 0), Color(0, 0, 1)]
	for i in colors.size():
		var light := PointLight2D.new()
		light.texture = texture
		light.position = Vector2(320, 180)
		light.color = colors[i]
		light.range_layer_min = i + 1
		light.range_layer_max = i + 1
		add_child(light)


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame


func _bytes() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED)


func _hash() -> int:
	await RenderingServer.frame_post_draw
	return hash(get_viewport().get_texture().get_image().get_data())


func _report(phase: String) -> void:
	await _frames(BUSY_FRAMES)
	print("POOL %s bytes=%d" % [phase, _bytes()])


# The picture of the first frame with `nodes` added (the pool grows in the middle of it) and of a later one.
func _growth(phase: String, add: Callable) -> Array:
	var nodes: Array = add.call()
	# The first frame drawn with them: no frame may pass before this one's picture is taken.
	var first: int = await _hash()
	await _report(phase)
	var settled: int = await _hash()
	print("POOL %s_picture first=%d settled=%d" % [phase, first, settled])
	return nodes


func _ready() -> void:
	_lights()
	_rects(self, 100, Vector2(10, 340))
	await _report("start")
	var layers := _layers(6, 100)
	await _report("layers")
	var viewports: Array[Node] = []
	for i in 8:
		var viewport := SubViewport.new()
		viewport.size = Vector2i(64, 64)
		viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		add_child(viewport)
		_rects(viewport, 100, Vector2())
		viewports.append(viewport)
	await _report("viewports")
	for node in layers + viewports:
		node.queue_free()
	await _frames(2)
	# Across canvases: six of 3000 rects, more than one buffer of the default item_buffer_size holds.
	var busy_layers: Array = await _growth("busy_layers", func() -> Array: return _layers(6, 3000))
	for node in busy_layers:
		node.queue_free()
	await _frames(2)
	# In one canvas: 40000 rects.
	var busy: Array = await _growth("busy", func() -> Array: return [_rects(self, 40000, Vector2(10, 10))])
	for node in busy:
		node.queue_free()
	await _frames(IDLE_FRAMES)
	print("POOL idle bytes=%d" % _bytes())
	print("POOL done")
	get_tree().quit()
