extends SceneTree
# The 3D screen texture read by level and by filter (task 884); see run.sh. A black, white and coloured pattern with a
# full screen quad in front that shows the screen texture: vertical strips read levels 0 to 6 and, last, 8.

const SIZE := Vector2i(960, 540)

const BACKGROUND := """
shader_type spatial;
render_mode unshaded, cull_disabled;
void fragment() {
	ivec2 p = ivec2(FRAGCOORD.xy);
	int size = p.y < 270 ? 4 : 37;
	ivec2 c = p / size;
	vec3 color = vec3(float((c.x + c.y) & 1));
	if (p.y >= 405) {
		// Pure colours only: between 0 and 1 the renderers do not read ALBEDO alike.
		color *= vec3(1.0, 1.0, 0.0);
	}
	ALBEDO = color;
}
"""

# Each strip reads at the texel centres of its level, so no filter blends two texels: Compatibility filters the sRGB
# encoded colours it holds and Forward+ linear ones, which differ between a black and a white texel.
const GLASS := """
shader_type spatial;
render_mode unshaded, cull_disabled;
uniform sampler2D screen_texture : hint_screen_texture%s;
void fragment() {
	float strip = floor(SCREEN_UV.x * 8.0);
	float level = strip > 6.5 ? 8.0 : strip;
	vec2 size = max(floor(vec2(960.0, 540.0) / exp2(level)), vec2(1.0));
	// The offset is in level 0 pixels; only the modes that test the filter or the repeat have one.
	vec2 uv = (floor(SCREEN_UV * size) + 0.5) / size + vec2(%s, 0.0) / vec2(960.0, 540.0);
	ALBEDO = textureLod(screen_texture, uv, level).rgb;
}
"""

# Order matters for the memory checks: the readers without levels come before the first one with them.
const MODES := [
	["none", null],
	["nearest", ", filter_nearest, repeat_disable"],
	["linear", ", filter_linear, repeat_disable"],
	["linear_mipmap", ", filter_linear_mipmap, repeat_disable"],
	["nearest_mipmap", ", filter_nearest_mipmap, repeat_disable"],
	["default", ""],
	["mixed", ""],
	["linear_between", ", filter_linear, repeat_disable", "0.5"],
	["nearest_between", ", filter_nearest, repeat_disable", "0.5"],
	["repeat", ", filter_nearest, repeat_enable", "960.0"],
	["glow", ", filter_linear_mipmap, repeat_disable"],
	["msaa", ", filter_linear_mipmap, repeat_disable"],
]

var viewport: SubViewport
var environment: Environment


func _initialize() -> void:
	_run()


func _run() -> void:
	var out: String = OS.get_cmdline_user_args()[0]
	viewport = SubViewport.new()
	viewport.size = SIZE
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	environment = Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	var world := WorldEnvironment.new()
	world.environment = environment
	viewport.add_child(world)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 2.0
	camera.position = Vector3(0, 0, 2)
	viewport.add_child(camera)
	camera.make_current()
	_quad(BACKGROUND, Vector2(4, 2), Vector3.ZERO)

	var memory := {}
	for mode: Array in MODES:
		var glass: Array[Node] = []
		environment.glow_enabled = mode[0] == "glow"
		environment.glow_intensity = 0.0
		environment.glow_bloom = 0.0
		viewport.msaa_3d = Viewport.MSAA_4X if mode[0] == "msaa" else Viewport.MSAA_DISABLED
		var width := 2.0 * SIZE.x / SIZE.y
		if mode[0] == "mixed":
			# Two readers of one copy that sample it differently, the top one without levels.
			glass.append(_quad(GLASS % [", filter_nearest, repeat_disable", "0.0"], Vector2(width, 1), Vector3(0, 0.5, 0.5)))
			glass.append(_quad(GLASS % [", filter_linear_mipmap, repeat_disable", "0.0"], Vector2(width, 1), Vector3(0, -0.5, 0.5)))
		elif mode[1] != null:
			glass.append(_quad(GLASS % [mode[1], mode[2] if mode.size() > 2 else "0.0"], Vector2(width, 2), Vector3(0, 0, 0.5)))
		for i in 10:
			await process_frame
		await RenderingServer.frame_post_draw
		memory[mode[0]] = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
		viewport.get_texture().get_image().save_png(out.path_join(mode[0] + ".png"))
		for node in glass:
			node.free()
	print("texture memory: ", memory)
	var file := FileAccess.open(out.path_join("memory.json"), FileAccess.WRITE)
	file.store_string(JSON.stringify(memory))
	file.close()
	print("done ", RenderingServer.get_current_rendering_method())
	quit()


func _quad(code: String, size: Vector2, position: Vector3) -> MeshInstance3D:
	var shader := Shader.new()
	shader.code = code
	var material := ShaderMaterial.new()
	material.shader = shader
	var quad := QuadMesh.new()
	quad.size = size
	quad.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = quad
	instance.position = position
	viewport.add_child(instance)
	return instance
