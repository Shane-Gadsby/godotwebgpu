extends Node
# Tasks 1023 and 1030: NVIDIA's GLSL compiler can lose a write to one component of a matrix that is then stored whole. Each
# case is a user shader that moves a matrix by (20, 16) in two such steps and draws where it ended up, so the right colour is
# known without a reference renderer. Spatial and canvas item shaders lost the writes before 1030; sky and fog shaders, which
# have no varyings, did not.

const HELPERS := "uniform bool enabled;\n"

# The first step: each form leaves `m`, or `m2`, moved by 20 along X.
const FORMS := {
	"assign": ["mat4 copy = m;\n\tcopy[3].x += 20.0;\n\tm = copy;", "m"],
	"decl": ["mat4 copy = m;\n\tcopy[3].x += 20.0;\n\tmat4 m2 = copy;", "m2"],
	"ctor": ["mat4 copy = m;\n\tcopy[3].x += 20.0;\n\tm = mat4(copy[0], copy[1], copy[2], copy[3]);", "m"],
	"direct": ["m[3].x += 20.0;", "m"],
}

# The centre pixel of the right answer, per kind.
const EXPECTED := {
	"spatial_vertex": Vector2i(60, 74),
	"spatial_fragment": Vector2i(60, 74),
	"canvas_vertex": Vector2i(61, 74),
	"canvas_fragment": Vector2i(61, 74),
	"sky": Vector2i(134, 147),
	"fog": Vector2i(134, 147),
}

const ENCODE := "vec3((r.x + 300.0) / 400.0, (r.y + 200.0) / 400.0, marker)"

# A browser compiles shaders in the background and draws nothing, or the previous material, until one is ready. So blue says
# whose picture it is: full for every other case, half for the rest.
var full_marker := false


func _code(kind: String, form: String) -> String:
	var marker := "const float marker = %s;\n" % ("1.0" if full_marker else "0.5")
	# The second step moves a copy by 16 along Y and stores it whole inside an `if`: in a varying where the kind has one (a
	# matrix that lives outside the function, which is what lost the writes), in a local matrix otherwise.
	var has_varying := not (kind == "sky" or kind == "fog")
	var body := "mat4 m = mat4(1.0);\n\tm[3].xy = vec2(-225.0, -100.0);\n\t%s\n\t" % FORMS[form][0]
	if not has_varying:
		body += "mat4 g = mat4(0.0);\n\t"
	var target := "v_g" if has_varying else "g"
	body += "if (enabled) {\n\t\tmat4 below = %s;\n\t\tbelow[3].y += 16.0;\n\t\t%s = below;\n\t}\n\tvec2 r = %s[3].xy;" % [FORMS[form][1], target, target]
	var head := HELPERS + marker + ("varying mat4 v_g;\n" if has_varying else "")
	match kind:
		"spatial_vertex":
			return "shader_type spatial;\nrender_mode unshaded, cull_disabled, skip_vertex_transform;\n" + head + "varying vec3 v_out;\nvoid vertex() {\n\t" + body + "\n\tv_out = " + ENCODE + ";\n\tPOSITION = vec4(VERTEX.xy, 0.5, 1.0);\n}\nvoid fragment() {\n\tALBEDO = v_out;\n}\n"
		"spatial_fragment":
			return "shader_type spatial;\nrender_mode unshaded, cull_disabled;\n" + head + "void fragment() {\n\t" + body + "\n\tALBEDO = " + ENCODE + ";\n}\n"
		"canvas_vertex":
			return "shader_type canvas_item;\nrender_mode unshaded;\n" + head + "varying vec3 v_out;\nvoid vertex() {\n\t" + body + "\n\tv_out = " + ENCODE + ";\n}\nvoid fragment() {\n\tCOLOR = vec4(v_out, 1.0);\n}\n"
		"canvas_fragment":
			return "shader_type canvas_item;\nrender_mode unshaded;\n" + head + "void fragment() {\n\t" + body + "\n\tCOLOR = vec4(" + ENCODE + ", 1.0);\n}\n"
		"sky":
			return "shader_type sky;\n" + head + "void sky() {\n\t" + body + "\n\tCOLOR = " + ENCODE + ";\n}\n"
		"fog":
			return "shader_type fog;\n" + head + "void fog() {\n\t" + body + "\n\tDENSITY = 1.0;\n\tALBEDO = vec3(0.0);\n\tEMISSION = " + ENCODE + ";\n}\n"
	return ""


func _ready() -> void:
	var view := SubViewport.new()
	view.size = Vector2i(64, 64)
	view.own_world_3d = true
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(view)
	var camera := Camera3D.new()
	camera.position.z = 2.0
	view.add_child(camera)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	var holder := WorldEnvironment.new()
	holder.environment = environment
	view.add_child(holder)
	var rect := ColorRect.new()
	rect.size = Vector2(64, 64)
	view.add_child(rect)
	var quad := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2(2, 2)
	quad.mesh = mesh
	quad.custom_aabb = AABB(Vector3(-100, -100, -100), Vector3(200, 200, 200))
	view.add_child(quad)
	var fog := FogVolume.new()
	fog.shape = RenderingServer.FOG_VOLUME_SHAPE_WORLD
	view.add_child(fog)

	var failed := 0
	for kind: String in EXPECTED:
		rect.visible = kind.begins_with("canvas")
		quad.visible = kind.begins_with("spatial")
		fog.visible = kind == "fog"
		environment.background_mode = Environment.BG_SKY if kind == "sky" else Environment.BG_COLOR
		environment.volumetric_fog_enabled = kind == "fog"
		environment.volumetric_fog_temporal_reprojection_enabled = false
		environment.volumetric_fog_density = 0.0
		environment.volumetric_fog_length = 8.0
		for form: String in FORMS:
			full_marker = not full_marker
			var shader := Shader.new()
			shader.code = _code(kind, form)
			var material := ShaderMaterial.new()
			material.shader = shader
			material.set_shader_parameter("enabled", true)
			if kind == "sky":
				var sky := Sky.new()
				sky.sky_material = material
				sky.radiance_size = Sky.RADIANCE_SIZE_32
				environment.sky = sky
			elif kind == "fog":
				fog.material = material
			elif kind.begins_with("canvas"):
				rect.material = material
			else:
				quad.material_override = material
			var pixel := Color.BLACK
			for i in 600:
				await RenderingServer.frame_post_draw
				if i < 2:
					continue
				pixel = view.get_texture().get_image().get_pixel(32, 32)
				# Fog dims the last step of a byte; half blue is 128, or 188 where the output is converted to sRGB.
				if pixel.b8 >= 250 if full_marker else (pixel.b8 >= 100 and pixel.b8 <= 200):
					break
			var got := Vector3i(pixel.r8, pixel.g8, pixel.b8)
			var off: Vector2i = (Vector2i(got.x, got.y) - EXPECTED[kind]).abs()
			var shown := pixel.b8 >= 250 if full_marker else (pixel.b8 >= 100 and pixel.b8 <= 200)
			var ok := shown and maxi(off.x, off.y) <= 3
			failed += 0 if ok else 1
			print("MATRIX %s %s %s: %s, expected %s" % ["PASS" if ok else "FAIL", kind, form, got, EXPECTED[kind]])
	print("MATRIX done, %d failed" % failed)
	get_tree().quit(1 if failed else 0)
