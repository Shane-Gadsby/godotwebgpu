## Two quads in the same place, one fading out and one fading in over the same distances (8 to 12), seen at distances
## inside the band. Red fades out, green fades in. Each is also drawn alone, so overlap and gaps can be counted.
##
## Prints one `VDITHER PASS|FAIL <what>` per check and `VDITHER done, N failed`.
extends Node3D

const RED := 1
const GREEN := 2

var failed := 0
var camera: Camera3D
var out: MeshInstance3D # Fades out: visible up to 10.
var in_: MeshInstance3D # Fades in: visible from 10.
var screen_reader: MeshInstance3D
var normal_reader: MeshInstance3D
var web := OS.has_feature("web")


func _ready() -> void:
	_run.call_deferred()


func _quad(size: float, material: Material, z := 0.0) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2.ONE * size
	mesh.material = material
	node.mesh = mesh
	node.position.z = z
	add_child(node)
	return node


func _colour(colour: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = colour
	return material


# Covers the view and shows one of the renderer's buffers, which hold what the opaque passes drew and nothing else.
func _reader(uniform: String, code: String) -> MeshInstance3D:
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nrender_mode unshaded, fog_disabled;\n" \
			+ "uniform sampler2D buffer : %s, filter_nearest;\nvoid fragment() {\n\t%s\n}\n" % [uniform, code]
	var material := ShaderMaterial.new()
	material.shader = shader
	var node := _quad(10.0, material, 1.0)
	node.visible = false
	return node


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


func _image() -> Image:
	await _frames(4)
	var image := get_viewport().get_texture().get_image()
	# On the web a read back arrives a few frames after it is asked for.
	if web:
		await _frames(6)
		image = get_viewport().get_texture().get_image()
		while image == null or image.is_empty():
			await _frames(1)
			image = get_viewport().get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	return image


# One byte a pixel of the middle of the quads: RED, GREEN or 0.
func _mask(image: Image) -> PackedByteArray:
	var side := 256
	var from := (image.get_width() - side) / 2
	var data := image.get_region(Rect2i(from, from, side, side)).get_data()
	var mask := PackedByteArray()
	mask.resize(side * side)
	for i in mask.size():
		if data[i * 3] > 128 and data[i * 3 + 1] < 128:
			mask[i] = RED
		elif data[i * 3 + 1] > 128 and data[i * 3] < 128:
			mask[i] = GREEN
	return mask


func _check(what: String, ok: bool, detail := "") -> void:
	if not ok:
		failed += 1
	print("VDITHER %s %s %s" % ["PASS" if ok else "FAIL", what, detail])


func _share(mask: PackedByteArray, value: int) -> float:
	return float(mask.count(value)) / mask.size()


func _show(a: bool, b: bool) -> void:
	out.visible = a
	in_.visible = b


func _setup(mode: int) -> void:
	for node: MeshInstance3D in [out, in_]:
		node.visibility_range_fade_mode = mode


func _pair(distance: float, moving: bool) -> void:
	var label := "at %.1f%s" % [distance, " moving" if moving else ""]
	camera.position.z = distance
	var expected := smoothstep(0.0, 1.0, 1.0 - (distance - 8.0) / 4.0)
	var masks: Array[PackedByteArray] = []
	for pass_: Array in [[true, false], [false, true], [true, true]]:
		_show(pass_[0], pass_[1])
		if moving:
			# Sideways, a little every frame and well inside the quad's margin, so they go through the motion vector pass.
			for i in 4:
				out.position.x += 0.01
				in_.position.x = out.position.x
				await _frames(1)
			get_viewport().get_texture().get_image()
			out.position.x += 0.01
			in_.position.x = out.position.x
		var image := await _image()
		out.position.x = 0.0
		in_.position.x = 0.0
		masks.append(_mask(image))
	var overlap := 0
	var holes := 0
	for i in masks[0].size():
		var a := masks[0][i] == RED
		var b := masks[1][i] == GREEN
		overlap += int(a and b)
		holes += int(not a and not b)
	_check("fade out covers its share " + label, absf(_share(masks[0], RED) - expected) < 0.02, "%.3f for %.3f" % [_share(masks[0], RED), expected])
	_check("fade in covers the rest " + label, absf(_share(masks[1], GREEN) - (1.0 - expected)) < 0.02, "%.3f for %.3f" % [_share(masks[1], GREEN), 1.0 - expected])
	_check("no pixel drawn by both " + label, overlap == 0, str(overlap))
	_check("no pixel left empty " + label, holes == 0, str(holes))
	_check("both together have no hole " + label, masks[2].count(0) == 0, str(masks[2].count(0)))


func _run() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 3.0
	camera.position.z = 10.0
	add_child(camera)
	out = _quad(2.0, _colour(Color.RED))
	out.visibility_range_end = 10.0
	out.visibility_range_end_margin = 2.0
	in_ = _quad(2.0, _colour(Color.GREEN))
	in_.visibility_range_begin = 10.0
	in_.visibility_range_begin_margin = 2.0
	screen_reader = _reader("hint_screen_texture", "ALBEDO = texture(buffer, SCREEN_UV).rgb;")
	# Green where the normal buffer has a normal facing the camera: the dithered quads and nothing else.
	normal_reader = _reader("hint_normal_roughness_texture", "vec3 n = texture(buffer, SCREEN_UV).xyz * 2.0 - 1.0;\n\tALBEDO = n.z > 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(0.0);")
	await _frames(5)
	print("VDITHER renderer=%s adapter=%s" % [RenderingServer.get_current_rendering_method(), RenderingServer.get_video_adapter_name()])

	_setup(GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF_DITHERED)
	for distance: float in [8.5, 9.3, 10.0, 10.7, 11.5]:
		await _pair(distance, false)
	await _pair(9.3, true)

	# The faded quad stays in the opaque passes: it is in the screen texture and in the normal buffer, with its holes.
	camera.position.z = 9.3
	_show(true, false)
	var drawn := _mask(await _image())
	screen_reader.visible = true
	var copied := _mask(await _image())
	screen_reader.visible = false
	_check("dithered is drawn by the opaque pass", copied == drawn and drawn.count(RED) > 0, "%.3f of %.3f" % [_share(copied, RED), _share(drawn, RED)])
	# Only the depth pre-pass writes the normal buffer.
	if ProjectSettings.get_setting("rendering/driver/depth_prepass/enable"):
		normal_reader.visible = true
		var normals := _mask(await _image())
		normal_reader.visible = false
		var same := 0
		for i in drawn.size():
			same += int((drawn[i] == RED) == (normals[i] == GREEN))
		_check("the normal buffer has the same holes", same == drawn.size(), "%d of %d pixels" % [same, drawn.size()])

	# The alpha fade is as it was: blended, and so missing from the copy of the opaque passes.
	_setup(GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF)
	var blended := await _image()
	var centre := blended.get_pixel(256, 256)
	screen_reader.visible = true
	var opaque_only := _mask(await _image())
	screen_reader.visible = false
	_check("alpha fade still blends", centre.r > 0.3 and centre.r < 0.97 and opaque_only.count(RED) == 0, centre.to_html(false))

	# A child of a dithering parent is dithered as it fades in.
	_setup(GeometryInstance3D.VISIBILITY_RANGE_FADE_DISABLED)
	out.visibility_range_end = 0.0
	out.visibility_range_end_margin = 0.0
	out.visibility_parent = out.get_path_to(in_)
	in_.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_DEPENDENCIES_DITHERED
	camera.position.z = 10.5
	_show(true, true)
	in_.position.z = -0.01
	screen_reader.visible = true
	var child := _mask(await _image())
	screen_reader.visible = false
	_check("a dependency fades dithered", _share(child, RED) > 0.05 and _share(child, GREEN) > 0.05 and child.count(0) == 0, "%.3f child, %.3f parent" % [_share(child, RED), _share(child, GREEN)])

	# A shadow is whole while its caster is dithered.
	await _shadows()
	print("VDITHER done, %d failed" % failed)
	get_tree().quit(1 if failed else 0)


func _shadows() -> void:
	out.visible = false
	in_.visible = false
	var floor_ := MeshInstance3D.new()
	floor_.mesh = PlaneMesh.new()
	floor_.mesh.size = Vector2(20, 20)
	add_child(floor_)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-PI / 4, 0, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var caster := MeshInstance3D.new()
	caster.mesh = BoxMesh.new()
	caster.position = Vector3(0, 2, 0)
	add_child(caster)
	camera.size = 10.0
	camera.position = Vector3(0, 9.3, -1)
	camera.rotation = Vector3(-PI / 2, 0, 0)
	var whole := await _image()
	caster.visibility_range_end = 7.3
	caster.visibility_range_end_margin = 2.0
	caster.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF_DITHERED
	var faded := await _image()
	caster.visible = false
	var none := await _image()
	# The shadow is 2 units towards -z of the box, and clear of it.
	var at := Vector2i(camera.unproject_position(Vector3(0, 0, -2)))
	_check("a dithered caster keeps its whole shadow", faded.get_pixelv(at) == whole.get_pixelv(at) and whole.get_pixelv(at) != none.get_pixelv(at), "%s, unfaded %s, lit %s" % [faded.get_pixelv(at).to_html(false), whole.get_pixelv(at).to_html(false), none.get_pixelv(at).to_html(false)])
	var box := Vector2i(camera.unproject_position(Vector3(0, 2.5, 0)))
	var rect := Rect2i(box - Vector2i(15, 15), Vector2i(30, 30))
	_check("the caster itself is dithered", faded.get_region(rect).get_data() != whole.get_region(rect).get_data() and faded.get_region(rect).get_data() != none.get_region(rect).get_data())
