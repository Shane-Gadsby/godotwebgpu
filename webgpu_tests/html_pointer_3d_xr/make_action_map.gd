@tool
extends SceneTree
## Writes project/openxr_action_map.tres: the three actions HtmlPointer3D needs, bound for the Valve Index controller profile,
## which is the one Monado's remote driver reports (src/xrt/drivers/remote/r_device.c).
##   godot --headless --path project -s ../make_action_map.gd
## HtmlPointer3D reads "trigger_click" (a bool) and "primary" (a Vector2) from its XRController3D; "aim_pose" is the ray.
## The names are the ones Godot's own default action map uses, so a project that kept the default map works the same way.

const PROFILE := "/interaction_profiles/valve/index_controller"


func _init() -> void:
	var map := OpenXRActionMap.new()
	var set := OpenXRActionSet.new()
	set.resource_name = "godot"
	set.localized_name = "Godot action set"
	var hands := PackedStringArray(["/user/hand/left", "/user/hand/right"])
	var pose := _action("aim_pose", "Aim pose", OpenXRAction.OPENXR_ACTION_POSE, hands)
	var click := _action("trigger_click", "Trigger click", OpenXRAction.OPENXR_ACTION_BOOL, hands)
	var stick := _action("primary", "Primary stick", OpenXRAction.OPENXR_ACTION_VECTOR2, hands)
	for a in [pose, click, stick]:
		set.add_action(a)
	map.add_action_set(set)
	var profile := OpenXRInteractionProfile.new()
	profile.interaction_profile_path = PROFILE
	var bindings: Array[OpenXRIPBinding] = []
	for hand in ["left", "right"]:
		bindings.append(_binding(pose, "/user/hand/%s/input/aim/pose" % hand))
		bindings.append(_binding(click, "/user/hand/%s/input/trigger/click" % hand))
		bindings.append(_binding(stick, "/user/hand/%s/input/thumbstick" % hand))
	profile.bindings = bindings
	map.add_interaction_profile(profile)
	print("save: ", error_string(ResourceSaver.save(map, "res://openxr_action_map.tres")))
	quit()


func _action(p_name: String, p_label: String, p_type: int, p_hands: PackedStringArray) -> OpenXRAction:
	var a := OpenXRAction.new()
	a.resource_name = p_name
	a.localized_name = p_label
	a.action_type = p_type as OpenXRAction.ActionType
	a.toplevel_paths = p_hands
	return a


func _binding(p_action: OpenXRAction, p_path: String) -> OpenXRIPBinding:
	var b := OpenXRIPBinding.new()
	b.action = p_action
	b.binding_path = p_path
	return b
