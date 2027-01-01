extends SceneTree
# A spatial shader's light() writes LIGHT_SPECULAR_ALPHA_WIDENING as the surface's color; one light at a time, the
# middle pixel of a plane is read back. See run.sh.

# Reading LIGHT_IS_AREA is what makes area lights run light() too. Blue is the widening plus 0.25.
const SHADER := "shader_type spatial;
render_mode specular_disabled, ambient_light_disabled;
void fragment() { ALBEDO = vec3(1.0); }
void light() { DIFFUSE_LIGHT = vec3(LIGHT_SPECULAR_ALPHA_WIDENING) + vec3(0.0, 0.0, LIGHT_IS_AREA ? 0.25 : 0.2501); }
"
# [name, light, specular size (m), expected widening]. Lights 1.5 m from the plane, so 0.45 m gives 0.45 / 3.
var cases := [
	["spot 0", SpotLight3D, 0.0, 0.0], ["spot 0.45", SpotLight3D, 0.45, 0.15], ["omni 0.45", OmniLight3D, 0.45, 0.15],
	["omni 0", OmniLight3D, 0.0, 0.0], ["directional 0.45", DirectionalLight3D, 0.45, 0.0], ["area 0.45", AreaLight3D, 0.45, 0.0],
]

func _initialize() -> void:
	_run()

func _run() -> void:
	var shader := Shader.new()
	shader.code = SHADER
	var material := ShaderMaterial.new()
	material.shader = shader
	var plane := MeshInstance3D.new()
	plane.mesh = QuadMesh.new()
	plane.mesh.size = Vector2(4, 4)
	plane.material_override = material
	root.add_child(plane)
	var camera := Camera3D.new()
	camera.position.z = 1.0
	root.add_child(camera)
	var failures := 0
	for c in cases:
		var light: Light3D = c[1].new()
		light.position.z = 1.5
		light.light_specular_size = c[2]
		root.add_child(light)
		for i in 8:
			await process_frame
		await RenderingServer.frame_post_draw
		var image := root.get_texture().get_image()
		var pixel := image.get_pixel(image.get_width() / 2, image.get_height() / 2).srgb_to_linear()
		# Blue says light() ran for this light: without it a widening of 0 would pass on a black frame.
		var widening := pixel.r / maxf(pixel.b - pixel.r, 1e-6) * 0.25
		var ok: bool = pixel.b - pixel.r > 0.01 and absf(widening - c[3]) < 0.01
		failures += 0 if ok else 1
		print("%s %s: widening %.3f, expected %.3f" % ["PASS" if ok else "FAIL", c[0], widening, c[3]])
		light.free()
	print("DONE failures=%d" % failures)
	quit(1 if failures else 0)
