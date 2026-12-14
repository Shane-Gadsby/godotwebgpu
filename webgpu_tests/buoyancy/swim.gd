extends SceneTree
# Swimmer3D: the state queries, and a CharacterBody3D swimming with compute_swim_velocity() (the same loop as the
# docs' example): it rises from the deep to float with the waterline at float_height, swims at swim_speed, dives on
# command and comes back up. Run on every physics engine; wading and dry states are checked on the way.
const C = preload("res://common.gd")

var water: WaterSurface3D
var rough: WaterSurface3D
var char: CharacterBody3D
var swimmer: Swimmer3D
var ticks := 0
var states_seen := {}
var phase_marks := {}
var ok := true
var wish := Vector3.ZERO


func _initialize() -> void:
	water = C.make_water(root, true)
	water.name = "Sea"
	char = CharacterBody3D.new()
	char.motion_mode = CharacterBody3D.MOTION_MODE_FLOATING
	var shape := CollisionShape3D.new()
	var cap := CapsuleShape3D.new()
	cap.height = 1.8
	cap.radius = 0.35
	shape.shape = cap
	shape.position = Vector3(0, 0.9, 0)
	char.add_child(shape)
	swimmer = Swimmer3D.new()
	swimmer.water_path = ^"/root/Sea"
	if C.mutation() == "swim":
		swimmer.surface_stiffness = 0.0
	char.add_child(swimmer)
	char.position = Vector3(0, -4.0, 0)
	root.add_child(char)
	swimmer.state_changed.connect(func(_o, n): states_seen[n] = true)


func _physics_process(delta: float) -> bool:
	ticks += 1
	var t := ticks / 60.0
	if t < 12.0:
		wish = Vector3.ZERO
	elif t < 16.0:
		wish = Vector3(0, 0, -1)
	elif t < 20.0:
		wish = Vector3(0, -1, 0)
	else:
		wish = Vector3.ZERO
	char.velocity = swimmer.compute_swim_velocity(char.velocity, wish, delta)
	char.move_and_slide()

	if ticks == 12 * 60:
		phase_marks["rest_y"] = char.global_position.y
		phase_marks["rest_state"] = swimmer.get_state()
		phase_marks["rest_vy"] = char.velocity.y
	if ticks == 16 * 60 - 30:
		phase_marks["swim_speed"] = Vector2(char.velocity.x, char.velocity.z).length()
		phase_marks["swim_y"] = char.global_position.y
	if ticks == 20 * 60 - 5:
		phase_marks["dive_y"] = char.global_position.y
		phase_marks["dive_head_under"] = swimmer.is_head_underwater()
	if ticks == 30 * 60:
		phase_marks["back_y"] = char.global_position.y
		phase_marks["back_state"] = swimmer.get_state()
	if ticks < 30 * 60:
		return false

	var float_y: float = 0.0 - swimmer.float_height
	C.result("swim", "rest_y=%.3f rest_state=%d swim_speed=%.3f swim_y=%.3f dive_y=%.3f head_under=%s back_y=%.3f back_state=%d" % [phase_marks["rest_y"], phase_marks["rest_state"], phase_marks["swim_speed"], phase_marks["swim_y"], phase_marks["dive_y"], str(phase_marks["dive_head_under"]), phase_marks["back_y"], phase_marks["back_state"]])
	ok = C.check("swimmer_rises_and_floats", absf(phase_marks["rest_y"] - float_y) < 0.1 and phase_marks["rest_state"] == Swimmer3D.STATE_SWIMMING, "feet %.3f m, floating height %.3f m, state %d" % [phase_marks["rest_y"], float_y, phase_marks["rest_state"]]) and ok
	ok = C.check("swimmer_passed_submerged_then_swimming", states_seen.has(Swimmer3D.STATE_SUBMERGED) and states_seen.has(Swimmer3D.STATE_SWIMMING), "states seen %s" % str(states_seen.keys())) and ok
	ok = C.check("swimmer_moves_at_swim_speed", absf(phase_marks["swim_speed"] - swimmer.swim_speed) < 0.3 and absf(phase_marks["swim_y"] - float_y) < 0.15, "%.2f m/s, feet %.3f m" % [phase_marks["swim_speed"], phase_marks["swim_y"]]) and ok
	ok = C.check("swimmer_dives_on_command", phase_marks["dive_head_under"] and phase_marks["dive_y"] < float_y - 1.5, "feet %.2f m, head under %s" % [phase_marks["dive_y"], str(phase_marks["dive_head_under"])]) and ok
	ok = C.check("swimmer_surfaces_again", absf(phase_marks["back_y"] - float_y) < 0.1 and phase_marks["back_state"] == Swimmer3D.STATE_SWIMMING, "feet %.3f m" % phase_marks["back_y"]) and ok

	# The state queries at fixed heights.
	char.velocity = Vector3.ZERO
	var expect := {2.0: Swimmer3D.STATE_DRY, 0.1: Swimmer3D.STATE_DRY, -0.6: Swimmer3D.STATE_WADING, -1.4: Swimmer3D.STATE_SWIMMING, -3.0: Swimmer3D.STATE_SUBMERGED}
	var states_ok := true
	var detail := ""
	for y in expect:
		char.global_position = Vector3(0, y, 0)
		swimmer.update_state()
		var s: int = swimmer.get_state()
		detail += " y=%.1f:%d" % [y, s]
		states_ok = states_ok and s == expect[y]
	ok = C.check("swimmer_states_by_depth", states_ok, detail) and ok
	char.global_position = Vector3(0, -0.9, 0)
	var ratio: float = swimmer.get_submersion_ratio()
	ok = C.check("swimmer_submersion_ratio", absf(ratio - 0.5) < 0.01 and absf(swimmer.get_submerged_depth() - 0.9) < 0.01, "ratio %.3f, depth %.3f m" % [ratio, swimmer.get_submerged_depth()]) and ok

	# A real sea: the surface height and normal come from the waves.
	rough = WaterSurface3D.new()
	rough.name = "Rough"
	root.add_child(rough)
	swimmer.water_path = ^"/root/Rough"
	char.global_position = Vector3(13.0, -1.0, 7.0)
	rough.wave_time = 10.0
	var h_node: float = rough.get_height_at(char.global_position)
	var h_swim: float = swimmer.get_surface_height()
	var n: Vector3 = swimmer.get_surface_normal()
	C.result("swim_waves", "height_node=%.4f height_swimmer=%.4f normal=%s" % [h_node, h_swim, str(n)])
	ok = C.check("swimmer_reads_the_waves", absf(h_node - h_swim) < 1e-4 and n.y > 0.5 and n.y < 0.9999 and absf(n.length() - 1.0) < 1e-3, "surface %.3f m, normal %s" % [h_swim, str(n)]) and ok
	quit(0 if ok else 1)
	return true
