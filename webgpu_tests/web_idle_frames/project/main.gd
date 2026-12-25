extends Node
## Page query: ?mode=<name> (see ../run.mjs). window.idleState is "ready" after READY_FRAMES frames; window.idleEvents
## lists what the scene saw happen. The keys: A moves the box, G shows the clock, W awaits a drawn frame.

const READY_FRAMES := 20

var mode := "static"
var frame := 0
var box: ColorRect
var clock: CanvasItem


func _ready() -> void:
	mode = str(JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode') || 'static'"))
	_event("boot")
	_rect(Rect2(40, 40, 160, 120), Color(1, 0, 0))
	box = _rect(Rect2(440, 40, 160, 120), Color(0, 1, 0))
	match mode:
		"static":
			_static_extras()
		"busy":
			# A still scene with some work in it (a board game's table), for timing an idle frame.
			_board()
		"time2d":
			_shaded(Rect2(240, 200, 160, 120), "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(fract(TIME * 0.45), 0.0, 1.0, 1.0); }")
		"time3d":
			_scene_3d(_shader_material("shader_type spatial;\nrender_mode unshaded;\nvoid fragment() { ALBEDO = vec3(fract(TIME * 0.45), 0.0, 1.0); }"))
		"clock":
			# Hidden until G: reads the engine's TIME, which must have counted the frames that were not drawn.
			clock = _shaded(Rect2(240, 200, 160, 120), "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(clamp(TIME / 10.0, 0.0, 1.0), 0.0, 0.0, 1.0); }")
			clock.visible = false
		"particles2d":
			var p := GPUParticles2D.new()
			var m := ParticleProcessMaterial.new()
			m.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_SPHERE
			m.emission_sphere_radius = 40.0
			m.scale_min = 8.0
			m.scale_max = 8.0
			m.gravity = Vector3(0, 40, 0)
			p.process_material = m
			p.amount = 64
			p.position = Vector2(320, 240)
			add_child(p)
		"cpuparticles":
			var p := CPUParticles2D.new()
			p.amount = 64
			p.emission_shape = CPUParticles2D.EMISSION_SHAPE_SPHERE
			p.emission_sphere_radius = 40.0
			p.scale_amount_min = 8.0
			p.scale_amount_max = 8.0
			p.position = Vector2(320, 240)
			add_child(p)
		"particles3d":
			var p := GPUParticles3D.new()
			var m := ParticleProcessMaterial.new()
			m.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_SPHERE
			p.process_material = m
			var quad := QuadMesh.new()
			quad.size = Vector2(0.3, 0.3)
			var white := StandardMaterial3D.new()
			white.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			quad.material = white
			p.draw_pass_1 = quad
			p.amount = 64
			_scene_3d(null)
			add_child(p)
		"animated_texture":
			var t := AnimatedTexture.new()
			t.frames = 2
			for i in 2:
				var image := Image.create(8, 8, false, Image.FORMAT_RGBA8)
				image.fill(Color(0, 0, 1) if i == 0 else Color(1, 1, 0))
				t.set_frame_texture(i, ImageTexture.create_from_image(image))
				t.set_frame_duration(i, 0.7)
			var r := TextureRect.new()
			r.texture = t
			r.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
			r.position = Vector2(240, 200)
			r.size = Vector2(160, 120)
			add_child(r)
		"accumulate":
			# A viewport which is cleared only once: each draw then adds to the last.
			var viewport := SubViewport.new()
			viewport.size = Vector2i(64, 64)
			viewport.render_target_clear_mode = SubViewport.CLEAR_MODE_ONCE
			viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
			add_child(viewport)
			var fill := ColorRect.new()
			# One step of an 8-bit channel a draw.
			fill.color = Color(1, 1, 1, 1.0 / 255.0)
			var add := CanvasItemMaterial.new()
			add.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
			fill.material = add
			fill.size = Vector2(64, 64)
			viewport.add_child(fill)
			var shown := TextureRect.new()
			shown.texture = viewport.get_texture()
			shown.position = Vector2(240, 200)
			shown.size = Vector2(160, 120)
			shown.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
			add_child(shown)
		"notifier":
			var n := VisibleOnScreenNotifier2D.new()
			n.rect = Rect2(0, 0, 10, 10)
			n.position = Vector2(300, 300)
			n.screen_entered.connect(func() -> void: _event("entered"))
			n.screen_exited.connect(func() -> void: _event("exited"))
			add_child(n)


func _static_extras() -> void:
	# Things which are there but do nothing: none of them may keep the picture being drawn.
	var label := Label.new()
	label.text = "Idle"
	label.position = Vector2(240, 40)
	add_child(label)
	var viewport := SubViewport.new()
	viewport.size = Vector2i(64, 64)
	add_child(viewport)
	var inside := ColorRect.new()
	inside.color = Color(0, 0, 1)
	inside.size = Vector2(64, 64)
	viewport.add_child(inside)
	var shown := TextureRect.new()
	shown.texture = viewport.get_texture()
	shown.position = Vector2(240, 200)
	shown.size = Vector2(64, 64)
	add_child(shown)
	var particles := GPUParticles2D.new()
	particles.process_material = ParticleProcessMaterial.new()
	particles.emitting = false
	add_child(particles)


func _board() -> void:
	_scene_3d(null)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50, 30, 0)
	light.shadow_enabled = true
	add_child(light)
	var piece := SphereMesh.new()
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.6, 0.5, 0.3)
	piece.material = material
	for x in 20:
		for y in 10:
			var mesh := MeshInstance3D.new()
			mesh.mesh = piece
			mesh.position = Vector3(x - 9.5, y - 4.5, -8)
			add_child(mesh)
	for i in 100:
		var label := Label.new()
		label.text = "Square %d: empty" % i
		label.position = Vector2(20 + (i % 5) * 120, 10 + (i / 5) * 17)
		add_child(label)


func _scene_3d(p_material: Material) -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 4)
	add_child(camera)
	if p_material:
		var mesh := MeshInstance3D.new()
		var quad := QuadMesh.new()
		quad.size = Vector2(1.5, 1.0)
		mesh.mesh = quad
		mesh.position = Vector3(0, -0.9, 0)
		mesh.material_override = p_material
		add_child(mesh)


func _rect(r: Rect2, color: Color) -> ColorRect:
	var c := ColorRect.new()
	c.color = color
	c.position = r.position
	c.size = r.size
	add_child(c)
	return c


func _shader_material(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _shaded(r: Rect2, code: String) -> ColorRect:
	var c := _rect(r, Color.WHITE)
	c.material = _shader_material(code)
	return c


func _event(what: String) -> void:
	JavaScriptBridge.eval("(window.idleEvents = window.idleEvents || []).push('%s')" % what)


func _unhandled_key_input(event: InputEvent) -> void:
	if not event.is_pressed() or event.is_echo():
		return
	match (event as InputEventKey).keycode:
		KEY_A:
			box.position.y = 220
			if mode == "notifier":
				get_child(get_child_count() - 1).position = Vector2(-500, -500)
		KEY_G:
			clock.visible = true
		KEY_W:
			await RenderingServer.frame_post_draw
			_event("drawn")


func _process(_delta: float) -> void:
	frame += 1
	if frame == READY_FRAMES:
		JavaScriptBridge.eval("window.idleState = 'ready'")
