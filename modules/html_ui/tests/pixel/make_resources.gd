# Writes the Godot resources the look page uses (res://ui/*.tres): two StyleBoxes and a glow ShaderMaterial. Run once, commit the output:
#   godot --headless --path modules/html_ui/tests/pixel -s res://make_resources.gd
extends SceneTree

func _initialize() -> void:
	var flat := StyleBoxFlat.new()
	flat.bg_color = Color("1c2234")
	flat.border_color = Color("daa520")
	flat.set_border_width_all(3)
	flat.set_corner_radius_all(12)
	flat.shadow_color = Color(0, 0, 0, 0.45)
	flat.shadow_size = 8
	flat.shadow_offset = Vector2(0, 3)
	ResourceSaver.save(flat, "res://ui/panel_flat.tres")

	var frame := Image.load_from_file("res://art/frame48.png")
	var tex := StyleBoxTexture.new()
	tex.texture = ImageTexture.create_from_image(frame)
	tex.set_texture_margin_all(16)
	tex.axis_stretch_horizontal = StyleBoxTexture.AXIS_STRETCH_MODE_STRETCH
	tex.axis_stretch_vertical = StyleBoxTexture.AXIS_STRETCH_MODE_STRETCH
	ResourceSaver.save(tex, "res://ui/panel_texture.tres")

	var line := StyleBoxLine.new()
	line.color = Color("daa520")
	line.thickness = 4
	ResourceSaver.save(line, "res://ui/divider_line.tres")

	var shader := Shader.new()
	shader.code = """shader_type canvas_item;
// A glow round whatever the element draws: the layer is the shader's screen_texture, so a halo of its own alpha can go under it.
uniform sampler2D screen_texture : hint_screen_texture, filter_linear, repeat_disable;
uniform vec4 glow_color : source_color = vec4(1.0, 0.72, 0.2, 1.0);
uniform float strength : hint_range(0.0, 2.0) = 0.0;
uniform float radius = 12.0;

void fragment() {
	vec4 base = texture(screen_texture, SCREEN_UV);
	float halo = 0.0;
	for (int i = 0; i < 16; i++) {
		float a = float(i) * 0.3926991;
		for (int r = 1; r <= 3; r++) {
			halo += texture(screen_texture, SCREEN_UV + vec2(cos(a), sin(a)) * radius * float(r) / 3.0 * SCREEN_PIXEL_SIZE).a;
		}
	}
	halo = clamp(halo / 48.0 * 2.2, 0.0, 1.0);
	float ga = glow_color.a * halo * strength;
	float oa = base.a + ga * (1.0 - base.a);
	vec3 rgb = oa > 0.0 ? (base.rgb * base.a + glow_color.rgb * ga * (1.0 - base.a)) / oa : vec3(0.0);
	COLOR = vec4(rgb, oa);
}
"""
	var mat := ShaderMaterial.new()
	mat.shader = shader
	mat.set_shader_parameter("strength", 0.0)
	ResourceSaver.save(mat, "res://ui/glow.tres")
	quit()
