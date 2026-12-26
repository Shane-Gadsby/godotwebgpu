# Two things whose material compiles but cannot link (a uniform block of 80 KB, over WebGL's and most drivers' 64 KB):
# a CanvasGroup with a red square in it, and a plain green square. Both must still be drawn, without the material.
extends Node2D

const BROKEN := """shader_type canvas_item;
uniform vec4 big[5000];
void fragment() {
	COLOR = big[int(UV.x * 4999.0)];
}
"""

func _ready() -> void:
	var shader := Shader.new()
	shader.code = BROKEN
	var material := ShaderMaterial.new()
	material.shader = shader
	var group := CanvasGroup.new()
	group.material = material
	add_child(group)
	group.add_child(_square(Vector2(20, 20), Color.RED))
	var square := _square(Vector2(120, 20), Color.GREEN)
	square.material = material
	add_child(square)
	for i in 30:
		await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	var red := image.get_pixel(50, 50)
	var green := image.get_pixel(150, 50)
	print("FAILED-MATERIAL group=%s item=%s" % [red.to_html(false), green.to_html(false)])
	get_tree().quit(0 if red.is_equal_approx(Color.RED) and green.is_equal_approx(Color.GREEN) else 1)

func _square(at: Vector2, color: Color) -> ColorRect:
	var rect := ColorRect.new()
	rect.position = at
	rect.size = Vector2(60, 60)
	rect.color = color
	return rect
