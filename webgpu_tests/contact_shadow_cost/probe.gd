extends CompositorEffect
# Records whether Forward+ allocated its normal-roughness buffer, the one a depth pre-pass in normal-roughness mode
# writes. The effect asks for nothing itself (no needs_normal_roughness), so it does not cause what it looks for.

var saw_normal_roughness := false
var frames := 0


func _init() -> void:
	effect_callback_type = EFFECT_CALLBACK_TYPE_POST_OPAQUE


func _render_callback(_type: int, render_data: RenderData) -> void:
	var sb: RenderSceneBuffersRD = render_data.get_render_scene_buffers()
	if sb == null:
		return
	frames += 1
	if sb.has_texture(&"forward_clustered", &"normal_roughness"):
		saw_normal_roughness = true
