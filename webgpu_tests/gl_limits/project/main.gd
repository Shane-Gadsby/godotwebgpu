extends Node2D

# What WebGL 2 refuses, or a weak device lacks (board task 906). Each case draws into a SubViewport, reads a few pixels back and
# prints "LIM <case> <r,g,b> ..." and, when a pixel is not what a correct renderer gives, "LIMFAIL <case> <detail>". The last
# line is "LIM done". run.mjs loads the export once unrestricted and once per restriction, and also compares the samples.

var failed := 0


func _ready() -> void:
	var cases := ["shadow2d_none", "shadow2d_pcf5", "shadow2d_pcf13", "hdr2d_canvas", "hdr2d_3d", "skin_notangent", "blend_notangent",
			"heightfield", "freed_linking", "float_rf", "float_rgf", "float_rgbf", "float_rgbaf", "textures3d_4", "textures3d_6", "textures3d_8", "textures3d_10", "textures3d_12", "after3d_6", "after3d_12", "textures2d_8", "textures2d_12",
			"decal_12", "projector_12", "arealight_12", "probe_12", "probes_12", "lightmap_12", "shadows_13", "shadows_15",
			"screendepth_12", "screen2d_12", "sky_12", "maps2d_9"]
	# The second export (run.sh) draws canvas items from the prototype's instance data texture: only they are of interest.
	if ProjectSettings.get_setting("rendering/gl_compatibility/prototype_canvas_instance_texture", false):
		cases = Array(cases).filter(func(c: String) -> bool: return c.contains("2d_"))
	for case in cases:
		var holder := Node2D.new()
		add_child(holder)
		var parts: PackedStringArray = case.rsplit("_", true, 1)
		var problem: String
		if case.begins_with("float"):
			problem = await case_float(holder, case)
		elif parts[0] in ["textures3d", "textures2d", "after3d", "decal", "projector", "arealight", "probe", "probes", "lightmap", "shadows", "screendepth", "screen2d", "sky", "maps2d"]:
			problem = await call("case_" + parts[0], holder, case, int(parts[1]))
		elif case.begins_with("shadow2d"):
			problem = await case_shadow2d(holder, case, ["none", "pcf5", "pcf13"].find(parts[1]))
		else:
			problem = await call("case_" + case, holder, case)
		holder.queue_free()
		await get_tree().process_frame
		if not problem.is_empty():
			failed += 1
			print("LIMFAIL %s %s" % [case, problem])
	print("LIM done, %d failed" % failed)
	if not OS.has_feature("web"):
		get_tree().quit(1 if failed else 0)


func frames(count := 6) -> void:
	for i in count:
		await RenderingServer.frame_post_draw
	# A browser drawing on the CPU compiles for seconds, and one that links programs in parallel (run.mjs's parallel-compile)
	# goes on drawing while it does: a surface may not be drawn yet.
	var parallel: bool = OS.has_feature("web") and JavaScriptBridge.eval("!!window.__parallelCompile", true)
	if parallel or OS.has_feature("web_software_gl"):
		await get_tree().create_timer(1.5 if parallel else 3.0).timeout
		for i in count:
			await RenderingServer.frame_post_draw


# Prints the samples of a case (run.mjs compares them between restrictions) and returns them.
func sample(case: String, viewport: Viewport, points: Array) -> Array[Color]:
	var image := viewport.get_texture().get_image()
	var out: Array[Color] = []
	var text := PackedStringArray()
	for p: Vector2i in points:
		var c := image.get_pixelv(p)
		out.append(c)
		text.append("%.3f,%.3f,%.3f" % [c.r, c.g, c.b])
	print("LIM %s %s" % [case, " ".join(text)])
	return out


func sub_viewport(holder: Node, size := Vector2i(200, 100), world_3d := false) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = size
	viewport.own_world_3d = world_3d
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	holder.add_child(viewport)
	return viewport


func rect(parent: Node, r: Rect2, color := Color.WHITE) -> ColorRect:
	var node := ColorRect.new()
	node.position = r.position
	node.size = r.size
	node.color = color
	parent.add_child(node)
	return node


func case_shadow2d(holder: Node, case: String, filter: int) -> String:
	var viewport := sub_viewport(holder)
	rect(viewport, Rect2(0, 0, 200, 100), Color(0.6, 0.6, 0.6))
	var dim := CanvasModulate.new()
	dim.color = Color(0.25, 0.25, 0.25)
	viewport.add_child(dim)
	var light := PointLight2D.new()
	var texture := GradientTexture2D.new()
	texture.width = 512
	texture.height = 512
	texture.gradient = Gradient.new()
	texture.gradient.colors = PackedColorArray([Color.WHITE, Color.WHITE])
	light.texture = texture
	light.position = Vector2(20, 50)
	light.shadow_enabled = true
	light.shadow_filter = filter as Light2D.ShadowFilter
	viewport.add_child(light)
	var occluder := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(60, 35), Vector2(70, 35), Vector2(70, 65), Vector2(60, 65)])
	occluder.occluder = polygon
	viewport.add_child(occluder)
	await frames()
	var c := sample(case, viewport, [Vector2i(40, 50), Vector2i(120, 10), Vector2i(150, 50)])
	if c[0].r < 0.5 or c[1].r < 0.5:
		return "the lit area is not lit: %s %s" % [c[0], c[1]]
	if c[2].r > 0.3:
		return "no shadow behind the occluder: %s" % c[2]
	return ""


func case_hdr2d_canvas(holder: Node, case: String) -> String:
	var viewport := sub_viewport(holder)
	viewport.use_hdr_2d = true
	rect(viewport, Rect2(0, 0, 200, 100), Color(0.8, 0.4, 0.2))
	await frames()
	# A float viewport with 2D in it holds linear light, the fallback sRGB encoded color: both are encoded on screen.
	var image := viewport.get_texture().get_image()
	var color := image.get_pixel(100, 50)
	if image.get_format() in [Image.FORMAT_RGBAF, Image.FORMAT_RGBAH]:
		color = color.linear_to_srgb()
	print("LIM %s %.3f,%.3f,%.3f" % [case, color.r, color.g, color.b])
	return "" if color.r > 0.5 else "black HDR 2D viewport: %s" % color


func camera(viewport: Node, position: Vector3) -> Camera3D:
	var node := Camera3D.new()
	node.projection = Camera3D.PROJECTION_ORTHOGONAL
	node.size = 4.0
	node.position = position
	viewport.add_child(node)
	return node


func environment(viewport: Node) -> void:
	var node := WorldEnvironment.new()
	node.environment = Environment.new()
	node.environment.background_mode = Environment.BG_COLOR
	node.environment.background_color = Color(0, 0, 0.2)
	node.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	node.environment.ambient_light_color = Color.WHITE
	node.environment.ambient_light_energy = 0.3
	viewport.add_child(node)


func unshaded(color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = color
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	return material


func mesh_instance(parent: Node, mesh: Mesh, material: Material, position := Vector3.ZERO) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.material_override = material
	node.position = position
	parent.add_child(node)
	return node


func case_hdr2d_3d(holder: Node, case: String) -> String:
	var viewport := sub_viewport(holder, Vector2i(200, 100), true)
	viewport.use_hdr_2d = true
	environment(viewport)
	camera(viewport, Vector3(0, 0, 5))
	var box := BoxMesh.new()
	mesh_instance(viewport, box, unshaded(Color(0.8, 0.4, 0.2)))
	var shown := sub_viewport(holder)
	var view := TextureRect.new()
	view.texture = viewport.get_texture()
	shown.add_child(view)
	await frames()
	var c := sample(case, shown, [Vector2i(100, 50), Vector2i(10, 10)])
	return "" if c[0].r > 0.5 else "black HDR 3D viewport: %s" % c[0]


# A quad with normals and no tangents, weighted to one bone or with one blend shape.
func quad(blend: bool) -> ArrayMesh:
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	var positions := PackedVector3Array([Vector3(-1, -1, 0), Vector3(-1, 1, 0), Vector3(1, 1, 0), Vector3(1, -1, 0)])
	var normals := PackedVector3Array([Vector3.BACK, Vector3.BACK, Vector3.BACK, Vector3.BACK])
	arrays[Mesh.ARRAY_VERTEX] = positions
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 1, 2, 0, 2, 3])
	var mesh := ArrayMesh.new()
	if blend:
		mesh.add_blend_shape("same")
		var shape := []
		shape.resize(Mesh.ARRAY_MAX)
		shape[Mesh.ARRAY_VERTEX] = positions
		shape[Mesh.ARRAY_NORMAL] = normals
		mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_NORMALIZED
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [shape])
	else:
		var bones := PackedInt32Array()
		var weights := PackedFloat32Array()
		for i in 4:
			bones.append_array([0, 0, 0, 0])
			weights.append_array([1, 0, 0, 0])
		arrays[Mesh.ARRAY_BONES] = bones
		arrays[Mesh.ARRAY_WEIGHTS] = weights
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh


func deformed(holder: Node, case: String, blend: bool) -> String:
	var viewport := sub_viewport(holder, Vector2i(200, 100), true)
	environment(viewport)
	camera(viewport, Vector3(0, 0, 5))
	var sun := DirectionalLight3D.new()
	viewport.add_child(sun)
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.6, 0.4)
	var parent: Node = viewport
	if not blend:
		var skeleton := Skeleton3D.new()
		skeleton.add_bone("root")
		viewport.add_child(skeleton)
		parent = skeleton
	var node := mesh_instance(parent, quad(blend), material)
	if blend:
		node.set_blend_shape_value(0, 0.5)
	else:
		node.skin = (parent as Skeleton3D).create_skin_from_rest_transforms()
		node.skeleton = NodePath("..")
	await frames()
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(115, 40), Vector2i(85, 60)])
	for i in 3:
		if c[i].r < 0.4:
			return "the mesh is not drawn: %s" % c[i]
	return ""


func case_skin_notangent(holder: Node, case: String) -> String:
	return await deformed(holder, case, false)


func case_blend_notangent(holder: Node, case: String) -> String:
	return await deformed(holder, case, true)


func case_heightfield(holder: Node, case: String) -> String:
	var viewport := sub_viewport(holder, Vector2i(200, 100), true)
	environment(viewport)
	var cam := camera(viewport, Vector3(0, 0, 8))
	cam.cull_mask = 1
	# Only the heightfield sees the floor, so that it hides nothing from the camera.
	var floor_mesh := BoxMesh.new()
	floor_mesh.size = Vector3(10, 0.2, 10)
	var floor_node := mesh_instance(viewport, floor_mesh, unshaded(Color(0, 1, 0)), Vector3(0, -0.1, 0))
	floor_node.layers = 2
	var field := GPUParticlesCollisionHeightField3D.new()
	field.size = Vector3(8, 4, 8)
	field.update_mode = GPUParticlesCollisionHeightField3D.UPDATE_MODE_ALWAYS
	viewport.add_child(field)
	var particles := GPUParticles3D.new()
	particles.amount = 64
	particles.lifetime = 60.0
	particles.one_shot = true
	particles.explosiveness = 1.0
	particles.collision_base_size = 0.1
	particles.position = Vector3(0, 1.5, 0)
	particles.visibility_aabb = AABB(Vector3(-20, -40, -20), Vector3(40, 80, 40))
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = Vector3(1.5, 0.1, 0.1)
	process.gravity = Vector3(0, -9.8, 0)
	process.collision_mode = ParticleProcessMaterial.COLLISION_RIGID
	process.collision_bounce = 0.0
	particles.process_material = process
	var quad_mesh := QuadMesh.new()
	quad_mesh.size = Vector2(0.3, 0.3)
	quad_mesh.material = unshaded(Color(1, 0, 0))
	particles.draw_pass_1 = quad_mesh
	viewport.add_child(particles)
	# Time and frames: a browser drawing on the CPU spends seconds compiling in one frame, which moves the particles one step.
	var start := Time.get_ticks_msec()
	var drawn := 0
	while Time.get_ticks_msec() - start < 2500 or drawn < 90:
		await RenderingServer.frame_post_draw
		drawn += 1
	var image := viewport.get_texture().get_image()
	var resting := 0
	for y in range(35, 65):
		for x in range(40, 160):
			var c := image.get_pixel(x, y)
			if c.r > 0.6 and c.g < 0.3:
				resting += 1
	print("LIM %s %d" % [case, 1 if resting > 100 else 0])
	return "" if resting > 100 else "the particles fell through the heightfield (%d red pixels on the floor)" % resting


# Materials freed while the browser is still linking their programs (run.mjs counts programs deleted unfinished, which
# Chrome answers with "glGetProgramiv: Program object expected").
func case_freed_linking(holder: Node, case: String) -> String:
	var viewport := sub_viewport(holder, Vector2i(64, 64), true)
	environment(viewport)
	camera(viewport, Vector3(0, 0, 3))
	var mesh := mesh_instance(viewport, QuadMesh.new(), unshaded(Color.BLACK), Vector3.ZERO)
	await frames(2)
	for i in 6:
		# A new source each time (and each load), long enough to link that one frame does not finish it.
		var code := "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() {\n\tfloat v = UV.x * %f;\n" % (randf() + 1.0)
		for j in 200:
			code += "\tv = sin(v * 1.01 + %d.0);\n" % j
		var shader := Shader.new()
		shader.code = code + "\tALBEDO = vec3(v);\n}\n"
		var material := ShaderMaterial.new()
		material.shader = shader
		mesh.material_override = material
		await RenderingServer.frame_post_draw
		mesh.material_override = null
	await frames(4)
	print("LIM %s 1" % case)
	return ""


func flat_texture(value: float) -> ImageTexture:
	var image := Image.create_empty(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(Color(value, value, value, 1))
	return ImageTexture.create_from_image(image)


# The shader reads `count` textures and uses all of them; their mean is 0.8, so every one has to be the right one.
func texture_code(shader_type: String, count: int) -> String:
	var code := "shader_type %s;\n" % shader_type
	if shader_type == "spatial":
		# Lights add nothing to what it writes, so dropping one of them on 16 units does not change the picture.
		code += "render_mode specular_disabled;\n"
	for i in count:
		code += "uniform sampler2D t%d : filter_nearest;\n" % i
	code += "void fragment() {\n\tfloat v = 0.0;\n"
	for i in count:
		code += "\tv += texture(t%d, UV).r;\n" % i
	code += "\tv /= %d.0;\n" % count
	code += "\tCOLOR = vec4(v, v * 0.75, v * 0.5, 1.0);\n}\n" if shader_type == "canvas_item" else "\tALBEDO = vec3(0.0);\n\tEMISSION = vec3(v, v * 0.75, v * 0.5);\n\tSPECULAR = 0.0;\n\tROUGHNESS = 1.0;\n}\n"
	return code


func flat_color(color: Color) -> ImageTexture:
	var image := Image.create_empty(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(color)
	return ImageTexture.create_from_image(image)


func texture_material(shader_type: String, count: int) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = texture_code(shader_type, count)
	for i in count:
		# 0.7 and 0.9 by turns (the mean is 0.8 for an even count).
		material.set_shader_parameter("t%d" % i, flat_texture(0.7 if i % 2 == 0 else 0.9))
	return material


# Everything that takes one of the renderer's own texture units: the sky's radiance, a shadowed sun and omni light, two
# reflection probes, a decal and an area light.
func lit_world(holder: Node) -> SubViewport:
	var viewport := sub_viewport(holder, Vector2i(200, 100), true)
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_SKY
	world.environment.sky = Sky.new()
	var sky := ProceduralSkyMaterial.new()
	world.environment.sky.sky_material = sky
	viewport.add_child(world)
	var cam := camera(viewport, Vector3(0, 0, 5))
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation = Vector3(-0.6, 0.4, 0)
	viewport.add_child(sun)
	var omni := OmniLight3D.new()
	omni.shadow_enabled = true
	omni.position = Vector3(1, 1, 2)
	omni.light_energy = 0.3
	viewport.add_child(omni)
	for x in [-1.0, 1.0]:
		var probe := ReflectionProbe.new()
		probe.position = Vector3(x, 0, 0)
		probe.size = Vector3(4, 4, 4)
		viewport.add_child(probe)
	var decal := Decal.new()
	decal.texture_albedo = flat_texture(0.2)
	decal.size = Vector3(0.6, 0.6, 0.6)
	decal.position = Vector3(0.8, 0, 0)
	decal.rotation = Vector3(PI / 2, 0, 0)
	viewport.add_child(decal)
	var area := AreaLight3D.new()
	area.position = Vector3(0.8, 0, 1)
	area.light_energy = 1.0
	viewport.add_child(area)
	cam.make_current()
	return viewport


# A surface with many textures under all of that. It reads its textures into its emission, which nothing else adds to.
func case_textures3d(holder: Node, case: String, count: int) -> String:
	var viewport := lit_world(holder)
	var box := BoxMesh.new()
	box.size = Vector3(3, 3, 0.5)
	mesh_instance(viewport, box, texture_material("spatial", count))
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(70, 40), Vector2i(120, 50)])
	for i in 3:
		if c[i].r < 0.3 or c[i].g < 0.2:
			return "the surface is not drawn: %s" % c[i]
	return ""


# A surface with many textures drawn first, then an ordinary one, which must still get the decal, the lights and the probes.
func case_after3d(holder: Node, case: String, count: int) -> String:
	var viewport := lit_world(holder)
	var box := BoxMesh.new()
	box.size = Vector3(1.5, 3, 0.5)
	var many := texture_material("spatial", count)
	many.render_priority = -1
	mesh_instance(viewport, box, many, Vector3(-0.8, 0, 0))
	var plain := StandardMaterial3D.new()
	plain.albedo_color = Color(0.8, 0.8, 0.8)
	plain.roughness = 0.3
	mesh_instance(viewport, box, plain, Vector3(0.8, 0, 0))
	await frames(12)
	var c := sample(case, viewport, [Vector2i(80, 50), Vector2i(120, 50), Vector2i(130, 30)])
	for i in 3:
		if c[i].r < 0.2:
			return "a surface is not drawn: %s" % c[i]
	return ""


func case_textures2d(holder: Node, case: String, count: int) -> String:
	var viewport := sub_viewport(holder)
	var background := rect(viewport, Rect2(0, 0, 200, 100), Color.WHITE)
	background.material = texture_material("canvas_item", count)
	var copy := BackBufferCopy.new()
	copy.copy_mode = BackBufferCopy.COPY_MODE_VIEWPORT
	viewport.add_child(copy)
	var light := PointLight2D.new()
	var texture := GradientTexture2D.new()
	texture.width = 512
	texture.height = 512
	texture.gradient = Gradient.new()
	texture.gradient.colors = PackedColorArray([Color(0.2, 0.2, 0.2), Color(0.2, 0.2, 0.2)])
	light.texture = texture
	light.position = Vector2(20, 50)
	light.shadow_enabled = true
	viewport.add_child(light)
	await frames()
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(40, 30)])
	for i in 2:
		if c[i].r < 0.6:
			return "the item is not drawn as it should be: %s" % c[i]
	return ""


# The cases below give one of the renderer's features alone to a lit surface with many textures, which 16 units used to
# take away (tasks 906 and 1009). Each checks that the feature shows.
func feature_world(holder: Node, count: int, box_position := Vector3.ZERO) -> SubViewport:
	var viewport := sub_viewport(holder, Vector2i(200, 100), true)
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_COLOR
	world.environment.background_color = Color.BLACK
	world.environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	viewport.add_child(world)
	camera(viewport, Vector3(0, 0, 5))
	var box := BoxMesh.new()
	box.size = Vector3(3, 3, 0.5)
	box.add_uv2 = true
	var material := texture_material("spatial", count)
	material.shader.code = material.shader.code.replace("ALBEDO = vec3(0.0);\n\tEMISSION = vec3(v, v * 0.75, v * 0.5);", "ALBEDO = vec3(v);")
	mesh_instance(viewport, box, material, box_position).name = "Surface"
	return viewport


func dim_sun(viewport: Node, energy := 0.3) -> void:
	var sun := DirectionalLight3D.new()
	sun.light_energy = energy
	viewport.add_child(sun)


func case_decal(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	dim_sun(viewport, 1.0)
	var decal := Decal.new()
	decal.texture_albedo = flat_color(Color(1, 0, 0))
	decal.size = Vector3(1, 1, 1)
	decal.position = Vector3(0, 0, 0.25)
	decal.rotation = Vector3(PI / 2, 0, 0)
	viewport.add_child(decal)
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(125, 50)])
	return "" if c[1].g > 0.3 and c[0].g < c[1].g - 0.2 else "no decal: %s beside %s" % [c[0], c[1]]


func case_projector(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	var omni := OmniLight3D.new()
	omni.position = Vector3(0, 0, 2)
	omni.omni_range = 8.0
	omni.light_energy = 2.0
	omni.light_projector = flat_color(Color(1, 0, 0))
	viewport.add_child(omni)
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(120, 40)])
	return "" if c[0].r > 0.2 and c[0].g < c[0].r * 0.5 else "no projector: %s" % c[0]


func case_arealight(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	var area := AreaLight3D.new()
	area.position = Vector3(0, 0, 1.5)
	area.light_color = Color(0, 1, 0)
	area.light_energy = 4.0
	viewport.add_child(area)
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(120, 40)])
	return "" if c[0].g > 0.2 else "no area light: %s" % c[0]


func interior_probe(viewport: Node, position: Vector3, color: Color) -> ReflectionProbe:
	var probe := ReflectionProbe.new()
	probe.position = position
	probe.size = Vector3(4, 4, 4)
	probe.interior = true
	probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
	probe.ambient_color = color
	probe.ambient_color_energy = 1.0
	viewport.add_child(probe)
	return probe


func case_probe(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	interior_probe(viewport, Vector3.ZERO, Color(0, 1, 0))
	await frames(20)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(120, 40)])
	return "" if c[0].g > 0.2 else "no reflection probe: %s" % c[0]


func case_probes(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	# Blending over more than the surface's distance to their walls, so that neither takes it all.
	interior_probe(viewport, Vector3(-0.2, 0, 0), Color(0, 1, 0)).blend_distance = 4.0
	interior_probe(viewport, Vector3(0.2, 0, 0), Color(1, 0, 0)).blend_distance = 4.0
	await frames(30)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(120, 40)])
	return "" if c[0].g > 0.15 and c[0].r > 0.08 else "not both reflection probes: %s" % c[0]


func case_lightmap(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	var image := Image.create_empty(4, 4, false, Image.FORMAT_RGBAH)
	image.fill(Color(0, 0, 1))
	var layers := Texture2DArray.new()
	layers.create_from_images([image])
	var data := LightmapGIData.new()
	data.lightmap_textures = [layers]
	data.add_user(NodePath("../Surface"), Rect2(0, 0, 1, 1), 0, -1)
	var lightmap := LightmapGI.new()
	lightmap.light_data = data
	viewport.add_child(lightmap)
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(120, 40)])
	return "" if c[0].b > 0.3 and c[0].r < 0.2 else "no lightmap: %s" % c[0]


# 13 and 15 textures: the sun's and an omni light's shadow maps still have units.
func case_shadows(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, count)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 0.5
	viewport.add_child(sun)
	var omni := OmniLight3D.new()
	omni.shadow_enabled = true
	omni.position = Vector3(1.2, 0, 2)
	omni.light_energy = 0.5
	viewport.add_child(omni)
	var blocker := BoxMesh.new()
	blocker.size = Vector3(0.6, 0.6, 0.1)
	mesh_instance(viewport, blocker, unshaded(Color.BLACK), Vector3(0, 0, 1.0))
	await frames(20)
	var c := sample(case, viewport, [Vector2i(68, 50), Vector2i(125, 20), Vector2i(85, 50)])
	return "" if c[0].r > 0.2 and c[1].r > 0.2 else "the surface is not lit: %s %s" % [c[0], c[1]]


# A surface reading what is behind it and its depth, with many textures of its own.
func case_screendepth(holder: Node, case: String, count: int) -> String:
	var viewport := feature_world(holder, 1, Vector3(0, 0, -1))
	dim_sun(viewport, 1.0)
	var code := texture_code("spatial", count)
	code = code.replace("shader_type spatial;", "shader_type spatial;\nrender_mode unshaded;\nuniform sampler2D screen : hint_screen_texture, filter_nearest;\nuniform sampler2D depth : hint_depth_texture, filter_nearest;")
	code = code.replace("ALBEDO = vec3(0.0);\n\tEMISSION = vec3(v, v * 0.75, v * 0.5);\n\tSPECULAR = 0.0;\n\tROUGHNESS = 1.0;", "ALBEDO = vec3(v * 0.5, texture(screen, SCREEN_UV).r, step(0.0001, texture(depth, SCREEN_UV).r) * 0.5);\n\tALPHA = 1.0;")
	var material := texture_material("spatial", count)
	material.shader.code = code
	var box := BoxMesh.new()
	box.size = Vector3(1, 1, 0.1)
	mesh_instance(viewport, box, material, Vector3(0, 0, 1))
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(125, 50)])
	return "" if c[0].r > 0.2 and c[0].g > 0.2 and c[0].b > 0.3 else "the screen or depth texture is not read: %s" % c[0]


func case_screen2d(holder: Node, case: String, count: int) -> String:
	var viewport := sub_viewport(holder)
	rect(viewport, Rect2(0, 0, 200, 100), Color(0.2, 0.9, 0.4))
	var copy := BackBufferCopy.new()
	copy.copy_mode = BackBufferCopy.COPY_MODE_VIEWPORT
	viewport.add_child(copy)
	var material := texture_material("canvas_item", count)
	material.shader.code = material.shader.code.replace("shader_type canvas_item;", "shader_type canvas_item;\nuniform sampler2D screen : hint_screen_texture, filter_nearest;").replace("COLOR = vec4(v, v * 0.75, v * 0.5, 1.0);", "COLOR = vec4(v, texture(screen, SCREEN_UV).g, 0.0, 1.0);")
	rect(viewport, Rect2(50, 0, 100, 100)).material = material
	await frames()
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(20, 50)])
	return "" if c[0].r > 0.6 and c[0].g > 0.6 else "the screen texture is not read: %s" % c[0]


func case_sky(holder: Node, case: String, count: int) -> String:
	var viewport := sub_viewport(holder, Vector2i(200, 100), true)
	# Read in both the half resolution pass and the full one, which also reads the former's result.
	var code := "shader_type sky;\nrender_mode use_half_res_pass;\n"
	var sum := ""
	for i in count:
		code += "uniform sampler2D t%d : filter_nearest;\n" % i
		sum += "\tv += texture(t%d, vec2(0.5)).r;\n" % i
	code += "void sky() {\n\tfloat v = 0.0;\n" + sum + "\tv /= %d.0;\n" % count
	code += "\tif (AT_HALF_RES_PASS) {\n\t\tCOLOR = vec3(v);\n\t} else {\n\t\tCOLOR = vec3(v, v * 0.75, HALF_RES_COLOR.b * 0.5);\n\t}\n}\n"
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_SKY
	world.environment.sky = Sky.new()
	var material := texture_material("canvas_item", count)
	material.shader = Shader.new()
	material.shader.code = code
	world.environment.sky.sky_material = material
	viewport.add_child(world)
	camera(viewport, Vector3(0, 0, 5)).projection = Camera3D.PROJECTION_PERSPECTIVE
	await frames(12)
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(30, 20)])
	return "" if c[0].r > 0.5 and c[0].b > 0.2 and c[0].b < c[0].r else "the sky is not drawn: %s" % c[0]


# A canvas item with a normal and an emission map, lit, and a material with textures of its own.
func case_maps2d(holder: Node, case: String, count: int) -> String:
	var viewport := sub_viewport(holder)
	var texture := CanvasTexture.new()
	texture.diffuse_texture = flat_color(Color.WHITE)
	texture.normal_texture = flat_color(Color(0.5, 0.5, 1.0))
	texture.specular_texture = flat_color(Color.BLACK)
	texture.emission_texture = flat_color(Color(0, 0, 0.6))
	var item := TextureRect.new()
	item.texture = texture
	item.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	item.size = Vector2(200, 100)
	var material := texture_material("canvas_item", count)
	material.shader.code = material.shader.code.replace("COLOR = vec4(v, v * 0.75, v * 0.5, 1.0);", "COLOR *= vec4(v * 0.5, v * 0.5, 0.0, 1.0);")
	item.material = material
	viewport.add_child(item)
	var light := PointLight2D.new()
	var gradient := GradientTexture2D.new()
	gradient.width = 512
	gradient.height = 512
	gradient.gradient = Gradient.new()
	gradient.gradient.colors = PackedColorArray([Color(0.2, 0.2, 0.2), Color(0.2, 0.2, 0.2)])
	light.texture = gradient
	light.position = Vector2(20, 50)
	viewport.add_child(light)
	await frames()
	var c := sample(case, viewport, [Vector2i(100, 50), Vector2i(40, 30)])
	return "" if c[0].b > 0.4 else "no emission map: %s" % c[0]


const FLOAT_FORMATS := {"rf": Image.FORMAT_RF, "rgf": Image.FORMAT_RGF, "rgbf": Image.FORMAT_RGBF, "rgbaf": Image.FORMAT_RGBAF}


# Two texels, 0.2 and 0.8, so that linear filtering gives 0.5 halfway and a texture that cannot be filtered gives black.
func float_image(format: Image.Format, left: float, right: float) -> Image:
	var image := Image.create_empty(2, 1, false, format)
	image.set_pixel(0, 0, Color(left, left, left, 1))
	image.set_pixel(1, 0, Color(right, right, right, 1))
	return image


func float_material(sampler: String, texture: Texture, spatial := false) -> ShaderMaterial:
	var coords: String = {"sampler2D": "UV", "sampler2DArray": "vec3(UV, 0.0)", "sampler3D": "vec3(UV, 0.5)"}[sampler]
	var code := "shader_type %s;\n" % ("spatial" if spatial else "canvas_item")
	if spatial:
		code += "render_mode unshaded;\n"
	code += "uniform %s t : filter_linear, repeat_disable;\nvoid fragment() {\n\tfloat v = texture(t, %s).r;\n" % [sampler, coords]
	code += "\tALBEDO = vec3(v);\n}\n" if spatial else "\tCOLOR = vec4(v, v, v, 1.0);\n}\n"
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = code
	material.set_shader_parameter("t", texture)
	return material


# A user's 32-bit float textures sampled with linear filtering (task 1010): 2D, array and 3D textures in a canvas item and a 2D
# one on a 3D surface, then the same Image objects changed and uploaded again, which needs them left in their own format.
func case_float(holder: Node, case: String) -> String:
	var format: Image.Format = FLOAT_FORMATS[case.trim_prefix("float_")]
	var plain := float_image(format, 0.2, 0.8)
	var layer := float_image(format, 0.2, 0.8)
	var slice := float_image(format, 0.2, 0.8)
	var texture := ImageTexture.create_from_image(plain)
	var array := Texture2DArray.new()
	array.create_from_images([layer])
	var volume := ImageTexture3D.new()
	volume.create(format, 2, 1, 1, false, [slice])

	var viewport := sub_viewport(holder)
	var materials := [float_material("sampler2D", texture), float_material("sampler2DArray", array), float_material("sampler3D", volume)]
	for i in 3:
		rect(viewport, Rect2(0, i * 30, 200, 30)).material = materials[i]
	var world := sub_viewport(holder, Vector2i(200, 100), true)
	environment(world)
	var cam := camera(world, Vector3(0, 0, 5))
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 2.0
	var quad_mesh := QuadMesh.new()
	quad_mesh.size = Vector2(4, 2)
	mesh_instance(world, quad_mesh, float_material("sampler2D", texture, true))

	await frames()
	var points := [Vector2i(10, 15), Vector2i(100, 15), Vector2i(190, 15), Vector2i(100, 45), Vector2i(100, 75)]
	var c := sample(case, viewport, points)
	var d := sample(case + "_3d", world, [Vector2i(10, 50), Vector2i(100, 50), Vector2i(190, 50)])
	if absf(c[0].r - 0.2) > 0.05 or absf(c[2].r - 0.8) > 0.05:
		return "the 2D texture does not show its texels: %s %s" % [c[0], c[2]]
	for i in [1, 3, 4]:
		if absf(c[i].r - 0.5) > 0.05:
			return "not linearly filtered at point %d: %s" % [i, c[i]]
	if d[0].r < 0.1 or d[1].r < d[0].r + 0.1 or d[2].r < d[1].r + 0.1:
		return "not linearly filtered on the 3D surface: %s %s %s" % [d[0], d[1], d[2]]

	for image in [plain, layer, slice]:
		if image.get_format() != format:
			return "uploading changed the caller's Image from format %d to %d" % [format, image.get_format()]
		image.fill(Color(0.8, 0.8, 0.8, 1))
	texture.update(plain)
	array.update_layer(layer, 0)
	volume.update([slice])
	await frames()
	c = sample(case + "_updated", viewport, points)
	for i in c.size():
		if absf(c[i].r - 0.8) > 0.05:
			return "the update did not arrive at point %d: %s" % [i, c[i]]
	return ""
