extends Node2D

# One case for each of the eight Compatibility bugs of board task 907. Each draws into the window (or a SubViewport), reads pixels back
# and prints "GLBUG <name> PASS|FAIL <detail>"; an engine or shader error while a case runs fails it too. The last line is "GLBUG done".


class ErrorCounter extends Logger:
	var count := 0
	var first := ""

	func _log_error(_function: String, _file: String, _line: int, code: String, rationale: String, _editor_notify: bool, error_type: int, _backtraces: Array[ScriptBacktrace]) -> void:
		if error_type == ERROR_TYPE_WARNING:
			return
		count += 1
		if first.is_empty():
			first = rationale if not rationale.is_empty() else code


var errors := ErrorCounter.new()
var failed := 0


func _ready() -> void:
	OS.add_logger(errors)
	for case in ["premul_alpha", "polygon_bones", "blend_shape_2d", "unshaded_two_probes", "compressed_3d", "rgba16", "compressed_array", "back_buffer_copy"]:
		var before := errors.count
		errors.first = ""
		var holder := Node2D.new()
		add_child(holder)
		var problem: String = await call("case_" + case, holder)
		if problem.is_empty() and errors.count != before:
			problem = "%d errors, first: %s" % [errors.count - before, errors.first]
		holder.queue_free()
		await get_tree().process_frame
		if problem.is_empty():
			print("GLBUG %s PASS" % case)
		else:
			failed += 1
			print("GLBUG %s FAIL %s" % [case, problem])
	print("GLBUG done, %d failed" % failed)
	if not OS.has_feature("web"):
		get_tree().quit(1 if failed else 0)


func frames(count := 4) -> void:
	for i in count:
		await RenderingServer.frame_post_draw


func pixel(at: Vector2i, viewport: Viewport = null) -> Color:
	return (viewport if viewport else get_viewport()).get_texture().get_image().get_pixelv(at)


func expect(got: Color, want: Color, what: String) -> String:
	if absf(got.r - want.r) < 0.08 and absf(got.g - want.g) < 0.08 and absf(got.b - want.b) < 0.08:
		return ""
	return "%s: got %s, want %s" % [what, got, want]


func canvas_rect(parent: Node, rect: Rect2, color := Color.WHITE, code := "") -> ColorRect:
	var node := ColorRect.new()
	node.position = rect.position
	node.size = rect.size
	node.color = color
	if not code.is_empty():
		var material := ShaderMaterial.new()
		material.shader = Shader.new()
		material.shader.code = code
		node.material = material
	parent.add_child(node)
	return node


func world(holder: Node) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(200, 100)
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	holder.add_child(viewport)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 2.0
	camera.position = Vector3(0, 0, 3)
	viewport.add_child(camera)
	return viewport


func quad_3d(viewport: SubViewport, x: float, material: Material) -> void:
	var instance := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2(1, 1)
	instance.mesh = mesh
	instance.material_override = material
	instance.position.x = x
	viewport.add_child(instance)


func premul_material(factor: float) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = "shader_type spatial; render_mode blend_premul_alpha, unshaded; void fragment() { ALBEDO = vec3(1.0); ALPHA = 1.0; PREMUL_ALPHA_FACTOR = %f; }" % factor
	return material


func case_premul_alpha(holder: Node) -> String:
	var viewport := world(holder)
	quad_3d(viewport, -1.0, premul_material(1.0))
	quad_3d(viewport, 1.0, premul_material(0.5))
	await frames()
	var full := pixel(Vector2i(50, 50), viewport)
	var half := pixel(Vector2i(150, 50), viewport)
	if full.r < 0.9:
		return "factor 1 draws %s" % full
	if half.r < 0.3 or half.r > 0.8:
		return "factor 0.5 draws %s" % half
	return ""


func case_polygon_bones(holder: Node2D) -> String:
	var item := RenderingServer.canvas_item_create()
	RenderingServer.canvas_item_set_parent(item, holder.get_canvas_item())
	var points := PackedVector2Array([Vector2(20, 20), Vector2(120, 20), Vector2(120, 120), Vector2(20, 120)])
	var colors := PackedColorArray([Color.GREEN, Color.GREEN, Color.GREEN, Color.GREEN])
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	bones.resize(16)
	weights.resize(16)
	RenderingServer.canvas_item_add_triangle_array(item, PackedInt32Array([0, 1, 2, 0, 2, 3]), points, colors, PackedVector2Array(), bones, weights)
	await frames()
	var problem := expect(pixel(Vector2i(70, 70)), Color.GREEN, "polygon")
	RenderingServer.free_rid(item)
	return problem


func case_blend_shape_2d(holder: Node) -> String:
	var vertices := PackedVector2Array([Vector2(0, 0), Vector2(100, 0), Vector2(100, 100), Vector2(0, 0), Vector2(100, 100), Vector2(0, 100)])
	var still := PackedVector2Array()
	still.resize(6)
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	var shape := []
	shape.resize(Mesh.ARRAY_MAX)
	shape[Mesh.ARRAY_VERTEX] = still
	var mesh := ArrayMesh.new()
	mesh.add_blend_shape("still")
	mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_RELATIVE
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [shape])
	var instance := MeshInstance2D.new()
	instance.mesh = mesh
	instance.position = Vector2(20, 20)
	instance.modulate = Color.GREEN
	holder.add_child(instance)
	# The canvas renderers run a mesh's blend shapes only for an item with a skeleton.
	var skeleton := RenderingServer.skeleton_create()
	RenderingServer.skeleton_allocate_data(skeleton, 1, true)
	RenderingServer.skeleton_bone_set_transform_2d(skeleton, 0, Transform2D())
	RenderingServer.canvas_item_attach_skeleton(instance.get_canvas_item(), skeleton)
	await frames()
	var problem := expect(pixel(Vector2i(100, 80)), Color.GREEN, "mesh")
	instance.free()
	RenderingServer.free_rid(skeleton)
	return problem


func case_unshaded_two_probes(holder: Node) -> String:
	var viewport := world(holder)
	viewport.debug_draw = Viewport.DEBUG_DRAW_UNSHADED
	for i in 2:
		var probe := ReflectionProbe.new()
		probe.size = Vector3(10, 10, 10)
		probe.position.y = 0.1 * i
		viewport.add_child(probe)
	for side in [-1.0, 1.0]:
		var material := StandardMaterial3D.new()
		material.albedo_color = Color.RED if side < 0 else Color.GREEN
		quad_3d(viewport, side, material)
	await frames(30) # The probes are rendered over several frames.
	var problem := expect(pixel(Vector2i(50, 50), viewport), Color.RED, "left quad")
	if problem.is_empty():
		problem = expect(pixel(Vector2i(150, 50), viewport), Color.GREEN, "right quad")
	return problem


# A DXT1 image of one colour, made by hand: a template has no compressor.
func dxt1(size: int, color: Color) -> Image:
	var packed := (int(color.r * 31) << 11) | (int(color.g * 63) << 5) | int(color.b * 31)
	var data := PackedByteArray()
	data.resize(size * size / 2)
	for block in data.size() / 8:
		data.encode_u16(block * 8, packed)
		data.encode_u16(block * 8 + 2, packed)
	return Image.create_from_data(size, size, false, Image.FORMAT_DXT1, data)


func case_compressed_3d(holder: Node) -> String:
	var texture := ImageTexture3D.new()
	var slices: Array[Image] = [dxt1(8, Color.RED), dxt1(8, Color.GREEN), dxt1(8, Color.BLUE), dxt1(8, Color.WHITE)]
	if texture.create(Image.FORMAT_DXT1, 8, 8, 4, false, slices) != OK:
		return "create() failed"
	var rect := canvas_rect(holder, Rect2(0, 0, 100, 100), Color.WHITE,
			"shader_type canvas_item; uniform sampler3D t : filter_nearest; void fragment() { COLOR = texture(t, vec3(UV, 0.375)); }")
	rect.material.set_shader_parameter("t", texture)
	await frames()
	return expect(pixel(Vector2i(50, 50)), Color.GREEN, "second slice")


func case_rgba16(holder: Node) -> String:
	var image := Image.create_empty(64, 64, false, Image.FORMAT_RGBA16)
	image.fill(Color(0.0, 0.0, 1.0, 1.0))
	var rect := canvas_rect(holder, Rect2(0, 0, 100, 100), Color.WHITE,
			"shader_type canvas_item; uniform sampler2D t; void fragment() { COLOR = vec4(texture(t, UV).rgb, 1.0); }")
	rect.material.set_shader_parameter("t", ImageTexture.create_from_image(image))
	await frames()
	return expect(pixel(Vector2i(50, 50)), Color.BLUE, "blue texture")


func case_compressed_array(holder: Node) -> String:
	var texture := Texture2DArray.new()
	var layers: Array[Image] = [dxt1(512, Color.RED), dxt1(512, Color.GREEN), dxt1(512, Color.BLUE), dxt1(512, Color.WHITE)]
	if texture.create_from_images(layers) != OK:
		return "create_from_images() failed"
	var rect := canvas_rect(holder, Rect2(0, 0, 100, 100), Color.WHITE,
			"shader_type canvas_item; uniform sampler2DArray t; void fragment() { COLOR = texture(t, vec3(UV, 2.0)); }")
	rect.material.set_shader_parameter("t", texture)
	await frames()
	return expect(pixel(Vector2i(50, 50)), Color.BLUE, "third layer")


func case_back_buffer_copy(holder: Node) -> String:
	canvas_rect(holder, Rect2(0, 0, 400, 300), Color.GREEN)
	var copy := BackBufferCopy.new()
	copy.copy_mode = BackBufferCopy.COPY_MODE_RECT
	copy.rect = Rect2(0, 0, 100, 100)
	holder.add_child(copy)
	canvas_rect(holder, Rect2(250, 150, 100, 100), Color.WHITE,
			"shader_type canvas_item; uniform sampler2D screen : hint_screen_texture, filter_nearest; void fragment() { COLOR = vec4(textureLod(screen, SCREEN_UV, 0.0).rgb, 1.0); }")
	await frames()
	return expect(pixel(Vector2i(300, 200)), Color.GREEN, "outside the copied rectangle")
