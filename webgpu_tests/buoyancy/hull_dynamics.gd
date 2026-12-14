extends SceneTree
# A ship hull in hull mode: it settles at its draft, rolls back upright from a 30 degree heel, and pitches, rolls and
# heaves on waves where it stays still on a flat sea. Three hulls in one scene, a flat sea for two and a rough one for
# the third (two WaterSurface3D nodes, each hull names its own).
const C = preload("res://common.gd")

var heel_body: RigidBody3D
var calm_body: RigidBody3D
var wave_body: RigidBody3D
var wave_buoy: Buoyancy3D
var wave_sea: WaterSurface3D
var ticks := 0
var heel_roll: Array = []
var calm_pitch: Array = []
var calm_heave: Array = []
var wave_pitch: Array = []
var wave_roll: Array = []
var wave_heave: Array = []
const TOTAL := 2400  # 40 s
var ok := true


func _make_ship(name: String, size: Vector3, density: float, pos: Vector3, water_path: NodePath) -> Array:
	var made := C.make_box(root, size, density, pos, Buoyancy3D.MODE_HULL, water_path)
	made[0].name = name
	return made


func _initialize() -> void:
	var flat := C.make_water(root, true)
	flat.name = "Flat"
	wave_sea = WaterSurface3D.new()
	wave_sea.name = "Rough"
	wave_sea.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
	wave_sea.position = Vector3(0, 0, 0)
	root.add_child(wave_sea)

	# A 6 m hull, heeled 30 degrees about its length on a flat sea.
	var heel := _make_ship("Heel", Vector3(2.4, 1.2, 6.0), 300.0, Vector3(0, 0.15, 0), ^"/root/Flat")
	heel_body = heel[0]
	heel_body.rotation_degrees = Vector3(0, 0, 30)
	# The same hull level on the same flat sea: the control that must not pitch or heave.
	var calm := _make_ship("Calm", Vector3(2.4, 1.2, 6.0), 300.0, Vector3(30, 0.15, 0), ^"/root/Flat")
	calm_body = calm[0]
	# A 12 m hull on a choppy sea.
	var rough := _make_ship("Rough", Vector3(3.0, 1.6, 12.0), 350.0, Vector3(60, 0.2, 0), ^"/root/Rough")
	wave_body = rough[0]
	wave_buoy = rough[1]


func _physics_process(_delta: float) -> bool:
	ticks += 1
	heel_roll.append(C.roll_deg(heel_body))
	if ticks > 600:
		calm_pitch.append(C.pitch_deg(calm_body))
		calm_heave.append(calm_body.global_position.y)
		wave_pitch.append(C.pitch_deg(wave_body))
		wave_roll.append(C.roll_deg(wave_body))
		wave_heave.append(wave_body.global_position.y)
	if ticks < TOTAL:
		return false

	# Heel: starts at 30, must pass through upright and end small.
	var crossed := false
	var min_roll := 999.0
	for i in range(0, heel_roll.size()):
		if heel_roll[i] < 0.0:
			crossed = true
		min_roll = minf(min_roll, absf(heel_roll[i]))
	var late: Array = heel_roll.slice(heel_roll.size() - 600)
	var late_max := 0.0
	for r in late:
		late_max = maxf(late_max, absf(r))
	var at_3s: float = heel_roll[180]
	C.result("heel", "start=%.1f at3s=%.1f crossed_upright=%s late_max=%.2f" % [heel_roll[0], at_3s, str(crossed), late_max])
	ok = C.check("hull_rolls_back_from_heel", heel_roll[0] > 20.0 and (crossed or min_roll < 3.0) and late_max < 2.0, "30 deg heel: upright at some point %s, last 10 s within %.2f deg" % [str(crossed or min_roll < 3.0), late_max]) and ok

	# Calm control.
	var calm_std: float = C.stddev(calm_pitch)
	var calm_heave_std: float = C.stddev(calm_heave)
	C.result("calm", "pitch_std=%.4f heave_std=%.4f" % [calm_std, calm_heave_std])
	ok = C.check("hull_still_on_flat_sea", calm_std < 0.3 and calm_heave_std < 0.01, "pitch std %.3f deg, heave std %.4f m" % [calm_std, calm_heave_std]) and ok

	# Waves.
	var pitch_std: float = C.stddev(wave_pitch)
	var roll_std: float = C.stddev(wave_roll)
	var heave_std: float = C.stddev(wave_heave)
	C.result("waves", "pitch_std=%.3f roll_std=%.3f heave_std=%.3f hull_tris=%d" % [pitch_std, roll_std, heave_std, wave_buoy.get_hull_triangle_count()])
	ok = C.check("hull_pitches_and_heaves_on_waves", pitch_std > 0.5 and heave_std > 0.1 and pitch_std > 5.0 * calm_std, "pitch std %.2f deg, roll std %.2f deg, heave std %.2f m (calm pitch std %.3f)" % [pitch_std, roll_std, heave_std, calm_std]) and ok

	quit(0 if ok else 1)
	return true
