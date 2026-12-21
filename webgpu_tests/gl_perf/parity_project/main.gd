extends Node3D
## One still frame with most of what the Compatibility renderer draws: PBR materials with textures, a transparent and an
## unshaded material, sun, omni and spot lights with shadows, a sky, fog and glow, a reflection probe, a MultiMesh, 2D
## controls with clipping and a nine patch, a canvas shader, a viewport texture and a screen-texture shader. Deterministic:
## a fixed camera, no animation. Prints "[PARITY] ready" when it has drawn for a while.

const SETTLE_FRAMES := 30


func _checker(size: int, a: Color, b: Color, cell: int) -> ImageTexture:
	var img := Image.create(size, size, true, Image.FORMAT_RGBA8)
	for y in size:
		for x in size:
			img.set_pixel(x, y, a if ((x / cell) + (y / cell)) % 2 == 0 else b)
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _normal_bumps(size: int) -> ImageTexture:
	var img := Image.create(size, size, true, Image.FORMAT_RGBA8)
	for y in size:
		for x in size:
			var nx := sin(float(x) * 0.5) * 0.35
			var ny := cos(float(y) * 0.5) * 0.35
			var n := Vector3(nx, ny, 1.0).normalized()
			img.set_pixel(x, y, Color(n.x * 0.5 + 0.5, n.y * 0.5 + 0.5, n.z * 0.5 + 0.5, 1.0))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _mat(color: Color, metallic := 0.0, rough := 0.5) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.metallic = metallic
	m.roughness = rough
	return m


func _add(mesh: Mesh, mat: Material, pos: Vector3) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.material_override = mat
	mi.position = pos
	add_child(mi)
	return mi


func _ready() -> void:
	var cam := Camera3D.new()
	cam.position = Vector3(0, 3.2, 8.5)
	cam.rotation_degrees = Vector3(-18, 0, 0)
	cam.fov = 60
	add_child(cam)

	# Environment: procedural sky, fog, glow.
	var sky_mat := ProceduralSkyMaterial.new()
	var sky := Sky.new()
	sky.sky_material = sky_mat
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.fog_enabled = true
	env.fog_density = 0.01
	env.glow_enabled = true
	env.glow_intensity = 0.6
	env.adjustment_enabled = true
	env.adjustment_contrast = 1.1
	env.adjustment_saturation = 1.15
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	# Lights.
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 35, 0)
	sun.shadow_enabled = true
	sun.light_energy = 1.0
	add_child(sun)
	var omni := OmniLight3D.new()
	omni.position = Vector3(-3, 2.5, 1)
	omni.omni_range = 7
	omni.light_color = Color(1.0, 0.55, 0.3)
	omni.shadow_enabled = true
	add_child(omni)
	var spot := SpotLight3D.new()
	spot.position = Vector3(3.5, 4.5, 2)
	spot.rotation_degrees = Vector3(-60, 20, 0)
	spot.spot_range = 10
	spot.spot_angle = 35
	spot.light_color = Color(0.4, 0.6, 1.0)
	spot.shadow_enabled = true
	add_child(spot)

	# Floor with a checker albedo and a normal map.
	var plane := PlaneMesh.new()
	plane.size = Vector2(16, 12)
	var floor_mat := StandardMaterial3D.new()
	floor_mat.albedo_texture = _checker(256, Color(0.8, 0.8, 0.75), Color(0.25, 0.3, 0.35), 32)
	floor_mat.normal_enabled = true
	floor_mat.normal_texture = _normal_bumps(128)
	floor_mat.uv1_scale = Vector3(4, 4, 1)
	_add(plane, floor_mat, Vector3(0, 0, 0))

	# Objects.
	var sphere := SphereMesh.new()
	_add(sphere, _mat(Color(0.9, 0.2, 0.2), 0.0, 0.3), Vector3(-3.2, 1.0, 0))
	_add(sphere, _mat(Color(0.95, 0.8, 0.3), 1.0, 0.25), Vector3(-1.0, 1.0, 0.5))
	var box := BoxMesh.new()
	box.size = Vector3(1.4, 1.4, 1.4)
	var box_mat := _mat(Color(0.3, 0.8, 0.4), 0.0, 0.7)
	box_mat.emission_enabled = true
	box_mat.emission = Color(0.1, 0.5, 0.2)
	box_mat.emission_energy_multiplier = 0.8
	var b := _add(box, box_mat, Vector3(1.2, 0.8, -0.5))
	b.rotation_degrees = Vector3(0, 30, 0)
	var glass := _mat(Color(0.4, 0.7, 1.0, 0.45), 0.0, 0.1)
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_add(sphere, glass, Vector3(3.4, 1.0, 0.5))
	var unshaded := _mat(Color(1, 0.3, 0.9))
	unshaded.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	var torus := TorusMesh.new()
	_add(torus, unshaded, Vector3(0.2, 3.0, -2.5)).rotation_degrees = Vector3(70, 0, 0)
	var cyl := CylinderMesh.new()
	var dbl := _mat(Color(0.9, 0.9, 0.2), 0.0, 0.5)
	dbl.cull_mode = BaseMaterial3D.CULL_DISABLED
	_add(cyl, dbl, Vector3(-5.5, 1.0, -1.5))

	# A reflection probe.
	var probe := ReflectionProbe.new()
	probe.position = Vector3(0, 2, 0)
	probe.size = Vector3(14, 6, 10)
	add_child(probe)

	# A decal and a billboard sprite.
	var decal := Decal.new()
	decal.position = Vector3(-1.0, 1.0, 1.6)
	decal.size = Vector3(2.5, 2, 2.5)
	decal.texture_albedo = _checker(64, Color(1, 0.1, 0.1), Color(1, 1, 1), 8)
	add_child(decal)
	var sprite := Sprite3D.new()
	sprite.texture = _checker(32, Color.CYAN, Color.BLACK, 4)
	sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	sprite.pixel_size = 0.05
	sprite.position = Vector3(4.8, 1.2, -1.5)
	add_child(sprite)

	# A MultiMesh.
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = true
	mm.mesh = SphereMesh.new()
	(mm.mesh as SphereMesh).radius = 0.15
	(mm.mesh as SphereMesh).height = 0.3
	mm.instance_count = 40
	for i in 40:
		var t := Transform3D(Basis(), Vector3(-6.0 + float(i % 20) * 0.62, 0.2 + float(i / 20) * 0.4, 3.4))
		mm.set_instance_transform(i, t)
		mm.set_instance_color(i, Color.from_hsv(float(i) / 40.0, 0.8, 0.9))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	var mm_mat := StandardMaterial3D.new()
	mm_mat.vertex_color_use_as_albedo = true
	mmi.material_override = mm_mat
	add_child(mmi)

	_build_2d()
	for i in SETTLE_FRAMES:
		await get_tree().process_frame
	print("[BENCHMARK] fixed ramp=parity n=1")
	# Natively: `-- --shot=<file.png>` saves the frame and quits.
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--shot="):
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(arg.substr(7))
			get_tree().quit()


func _build_2d() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	var root := Control.new()
	root.set_anchors_preset(Control.PRESET_FULL_RECT)
	layer.add_child(root)

	var panel := ColorRect.new()
	panel.color = Color(0.1, 0.1, 0.15, 0.8)
	panel.position = Vector2(20, 520)
	panel.size = Vector2(420, 180)
	root.add_child(panel)

	var label := Label.new()
	label.text = "Compatibility parity\nSecond line 0123456789"
	label.position = Vector2(30, 528)
	root.add_child(label)

	# Clipped child: scissor.
	var clip := Control.new()
	clip.position = Vector2(30, 590)
	clip.size = Vector2(200, 60)
	clip.clip_contents = true
	root.add_child(clip)
	var wide := ColorRect.new()
	wide.color = Color(0.9, 0.5, 0.1)
	wide.position = Vector2(-40, -10)
	wide.size = Vector2(300, 40)
	clip.add_child(wide)
	var inner := Label.new()
	inner.text = "clipped text that is too long to fit"
	inner.position = Vector2(-20, 20)
	clip.add_child(inner)

	var tex := TextureRect.new()
	tex.texture = _checker(64, Color.WHITE, Color(0.2, 0.2, 0.8), 8)
	tex.position = Vector2(250, 540)
	tex.size = Vector2(80, 80)
	tex.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	root.add_child(tex)

	var poly := Polygon2D.new()
	poly.polygon = PackedVector2Array([Vector2(350, 560), Vector2(420, 580), Vector2(400, 640), Vector2(340, 620)])
	poly.color = Color(0.2, 0.9, 0.6)
	root.add_child(poly)
	var line := Line2D.new()
	line.points = PackedVector2Array([Vector2(250, 660), Vector2(300, 640), Vector2(350, 680), Vector2(420, 650)])
	line.width = 6
	line.default_color = Color(1, 1, 0)
	root.add_child(line)

	# A canvas shader.
	var sh := Shader.new()
	sh.code = "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(UV.x, UV.y, 0.5 + 0.5 * sin(UV.x * 20.0), 1.0); }"
	var shm := ShaderMaterial.new()
	shm.shader = sh
	var shr := ColorRect.new()
	shr.material = shm
	shr.position = Vector2(470, 520)
	shr.size = Vector2(160, 100)
	root.add_child(shr)

	# A viewport texture.
	var svc := SubViewportContainer.new()
	svc.position = Vector2(650, 520)
	svc.size = Vector2(160, 100)
	svc.stretch = true
	root.add_child(svc)
	var sv := SubViewport.new()
	sv.size = Vector2i(160, 100)
	sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	svc.add_child(sv)
	var bg := ColorRect.new()
	bg.color = Color(0.2, 0.2, 0.3)
	bg.size = Vector2(160, 100)
	sv.add_child(bg)
	var spr := Sprite2D.new()
	spr.texture = _checker(32, Color.RED, Color.YELLOW, 4)
	spr.position = Vector2(80, 50)
	spr.rotation = 0.5
	spr.scale = Vector2(2, 2)
	sv.add_child(spr)

	# A screen texture shader (back buffer copy).
	var bbc := BackBufferCopy.new()
	bbc.copy_mode = BackBufferCopy.COPY_MODE_VIEWPORT
	root.add_child(bbc)
	var sh2 := Shader.new()
	sh2.code = "shader_type canvas_item;\nuniform sampler2D screen_tex : hint_screen_texture, filter_linear;\nvoid fragment() { vec3 c = textureLod(screen_tex, SCREEN_UV, 0.0).rgb; COLOR = vec4(vec3(1.0) - c, 1.0); }"
	var shm2 := ShaderMaterial.new()
	shm2.shader = sh2
	var inv := ColorRect.new()
	inv.material = shm2
	inv.position = Vector2(830, 520)
	inv.size = Vector2(160, 100)
	root.add_child(inv)

	# A nine patch.
	var np := NinePatchRect.new()
	np.texture = _checker(48, Color(0.9, 0.9, 0.9), Color(0.4, 0.4, 0.5), 6)
	np.patch_margin_left = 12
	np.patch_margin_right = 12
	np.patch_margin_top = 12
	np.patch_margin_bottom = 12
	np.position = Vector2(1010, 520)
	np.size = Vector2(220, 120)
	root.add_child(np)
