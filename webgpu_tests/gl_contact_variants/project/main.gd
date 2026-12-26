# Which canvas programs a contact-hardening 2D light adds in the Compatibility renderer (board task 905).
# The top half is lit by a shadowed PCF13 light or not at all; the floor in the bottom half is where the contact light goes.
extends Node2D

const FIXED_EDGE := "rendering/gl_compatibility/fixed_2d_contact_shadow_edge"

var failed := 0
var light_texture: GradientTexture2D


func _ready() -> void:
	var dark := CanvasModulate.new()
	dark.color = Color(0.2, 0.2, 0.2)
	add_child(dark)
	light_texture = _light_texture()

	# Unlit, one of each kind of canvas program.
	_rect(self, Vector2(420, 10), Vector2(40, 40))
	var patch := NinePatchRect.new()
	patch.texture = light_texture
	patch.position = Vector2(470, 10)
	patch.size = Vector2(40, 40)
	add_child(patch)
	_polygon(Vector2(520, 10))
	var line := Line2D.new()
	line.points = PackedVector2Array([Vector2(570, 10), Vector2(610, 50)])
	add_child(line)
	var multimesh := MultiMesh.new()
	multimesh.mesh = QuadMesh.new()
	multimesh.instance_count = 1
	multimesh.set_instance_transform_2d(0, Transform2D(0.0, Vector2(20, 20), 0.0, Vector2.ZERO))
	var instances := MultiMeshInstance2D.new()
	instances.multimesh = multimesh
	instances.position = Vector2(440, 90)
	add_child(instances)
	_rect(self, Vector2(470, 70), Vector2(40, 40), "shader_type canvas_item; void fragment() { COLOR = vec4(UV, 0.5, 1.0); }")

	# Lit, but never by the contact light.
	_polygon(Vector2(60, 40))
	_rect(self, Vector2(120, 40), Vector2(40, 40), "shader_type canvas_item; void fragment() { COLOR = vec4(UV, 1.0, 1.0); }")
	_rect(self, Vector2(40, 90), Vector2(20, 20))
	_occluder(Vector2(100, 80))
	_light(Vector2(100, 60))

	# Under the contact light: a floor, and an unshaded item, which no light touches.
	_rect(self, Vector2(260, 220), Vector2(120, 120))
	var unshaded := Shader.new()
	unshaded.code = "shader_type canvas_item; render_mode unshaded; void fragment() { COLOR = vec4(1.0, 0.0, 1.0, 1.0); }"
	for at in [Vector2(150, 80), Vector2(290, 250)]:
		_rect(self, at, Vector2(10, 10))
		var item: ColorRect = get_child(-1)
		item.material = ShaderMaterial.new()
		item.material.shader = unshaded
	_occluder(Vector2(320, 280))

	var settled := await _count()
	var contact := _light(Vector2(320, 240))
	contact.shadow_filter = Light2D.SHADOW_FILTER_CONTACT
	contact.shadow_source_size = 8.0
	contact.shadow_enabled = false
	var unshadowed := await _count()
	_check(unshadowed == settled, "a contact light without shadows compiles nothing (%d)" % (unshadowed - settled))
	# With the fixed edge setting (board task 1003) the contact light is drawn as a PCF13 one: nothing more to compile.
	ProjectSettings.set_setting(FIXED_EDGE, true)
	contact.shadow_enabled = true
	var fixed := await _count()
	_check(fixed == unshadowed, "with the fixed edge setting a contact shadow compiles no canvas program (%d)" % (fixed - unshadowed))
	var fixed_image := get_viewport().get_texture().get_image()
	contact.shadow_filter = Light2D.SHADOW_FILTER_PCF13
	await _count()
	var pcf13_image := get_viewport().get_texture().get_image()
	_check(fixed_image.get_data() == pcf13_image.get_data(), "and draws the same picture as a PCF13 light")
	contact.shadow_filter = Light2D.SHADOW_FILTER_CONTACT
	ProjectSettings.set_setting(FIXED_EDGE, false)
	var shadowed := await _count()
	_check(shadowed - unshadowed == 1, "a contact light over one rect compiles one canvas program (%d)" % (shadowed - unshadowed))
	var image := get_viewport().get_texture().get_image()
	_check(image.get_data() != fixed_image.get_data(), "and without the setting its edge is not the PCF13 one")
	_check(image.get_pixel(320, 320).r < image.get_pixel(350, 250).r - 0.2, "and the floor behind the occluder is in shadow")
	# It moves over a polygon which the other light lights already: that one program more.
	contact.position = Vector2(80, 60)
	var moved := await _count()
	print("GLCONTACT programs: without it %d, first contact shadow +%d, moved over a polygon and a material +%d" % [unshadowed, shadowed - unshadowed, moved - shadowed])
	_check(moved - shadowed == 2, "moved, it compiles only what it lights (%d)" % (moved - shadowed))

	print("GLCONTACT done, %d failed" % failed)
	get_tree().quit()


func _count() -> int:
	for i in 12:
		await RenderingServer.frame_post_draw
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_CANVAS)


func _check(ok: bool, what: String) -> void:
	print("GLCONTACT %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		failed += 1


func _rect(parent: Node, at: Vector2, size: Vector2, code := "") -> void:
	var rect := ColorRect.new()
	rect.position = at
	rect.size = size
	rect.color = Color(0.8, 0.8, 0.8)
	if code:
		var shader := Shader.new()
		shader.code = code
		rect.material = ShaderMaterial.new()
		rect.material.shader = shader
	parent.add_child(rect)


func _occluder(at: Vector2) -> void:
	var occluder := LightOccluder2D.new()
	var shape := OccluderPolygon2D.new()
	shape.polygon = PackedVector2Array([Vector2(-20, -4), Vector2(20, -4), Vector2(20, 4), Vector2(-20, 4)])
	occluder.occluder = shape
	occluder.position = at
	add_child(occluder)


func _polygon(at: Vector2) -> void:
	var polygon := Polygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(0, 0), Vector2(40, 0), Vector2(20, 40)])
	polygon.position = at
	add_child(polygon)


func _light_texture() -> GradientTexture2D:
	var gradient := Gradient.new()
	gradient.set_color(0, Color.WHITE)
	gradient.set_color(1, Color.WHITE)
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.width = 128
	texture.height = 128
	return texture


func _light(at: Vector2) -> PointLight2D:
	var light := PointLight2D.new()
	light.texture = light_texture
	light.position = at
	light.shadow_enabled = true
	light.shadow_filter = Light2D.SHADOW_FILTER_PCF13
	add_child(light)
	return light
