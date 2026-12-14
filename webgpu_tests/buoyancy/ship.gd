extends SceneTree
# Thrust gives a steady speed, the rudder turns the ship the way it should, and the same on every physics engine.
# Phases (60 Hz): 0..40 s full throttle straight, 40..55 s rudder to starboard, 55..70 s rudder to port.
const C = preload("res://common.gd")

var body: RigidBody3D
var ship: ShipPropulsion3D
var ticks := 0
var speed_a: Array = []  # 30..35 s
var speed_b: Array = []  # 35..40 s
var straight_yaw: Array = []
var star_yaw: Array = []
var port_yaw: Array = []
var star_speed: Array = []
var start_heading := 0.0
var ok := true


func _initialize() -> void:
	C.make_water(root, true)
	var made := C.make_box(root, Vector3(2.0, 1.0, 6.0), 400.0, Vector3(0, 0.1, 0), Buoyancy3D.MODE_HULL)
	body = made[0]
	# Dense enough that the hull pushes through water the way a displacement boat does.
	ship = ShipPropulsion3D.new()
	ship.position = Vector3(0, -0.4, 2.7)
	ship.max_thrust = 4000.0
	ship.free_speed = 12.0
	ship.rudder_offset = Vector3(0, 0, 0.5)
	ship.rudder_area = 0.5
	if C.mutation() == "rudder":
		ship.rudder_area = 0.0
	body.add_child(ship)
	ship.throttle = 1.0


func _heading() -> float:
	var f := -body.global_transform.basis.z
	return atan2(f.x, -f.z)


func _physics_process(_delta: float) -> bool:
	ticks += 1
	var t := ticks / 60.0
	if t > 30.0 and t <= 35.0:
		speed_a.append(ship.get_forward_speed())
	elif t > 35.0 and t <= 40.0:
		speed_b.append(ship.get_forward_speed())
		straight_yaw.append(ship.get_yaw_rate())
	if t > 40.0 and t <= 55.0:
		ship.rudder = 0.6
		if t > 45.0:
			star_yaw.append(rad_to_deg(ship.get_yaw_rate()))
			star_speed.append(ship.get_forward_speed())
	elif t > 55.0:
		ship.rudder = -0.6
		if t > 60.0:
			port_yaw.append(rad_to_deg(ship.get_yaw_rate()))
	if ticks < 4200:
		return false

	var a := C.mean(speed_a)
	var b := C.mean(speed_b)
	var drift: float = absf(b - a) / maxf(b, 0.01)
	C.result("thrust", "speed_30_35=%.3f speed_35_40=%.3f drift=%.2f%% straight_yaw=%.4f" % [a, b, drift * 100.0, C.mean(straight_yaw)])
	ok = C.check("thrust_gives_steady_speed", b > 2.0 and b < 12.0 and drift < 0.03, "%.2f m/s, change over 5 s %.2f%%" % [b, drift * 100.0]) and ok
	ok = C.check("no_rudder_runs_straight", absf(rad_to_deg(C.mean(straight_yaw))) < 1.0, "yaw rate %.3f deg/s" % rad_to_deg(C.mean(straight_yaw))) and ok

	var sy: float = C.mean(star_yaw)
	var py: float = C.mean(port_yaw)
	C.result("rudder", "starboard_yaw=%.2f port_yaw=%.2f speed_in_turn=%.2f" % [sy, py, C.mean(star_speed)])
	# Rudder to starboard turns right: a clockwise turn seen from above is a negative rotation about Y.
	ok = C.check("rudder_starboard_turns_right", sy < -3.0, "yaw rate %.2f deg/s" % sy) and ok
	ok = C.check("rudder_port_turns_left", py > 3.0, "yaw rate %.2f deg/s" % py) and ok
	ok = C.check("turns_are_mirror_images", absf(absf(sy) - absf(py)) < 0.3 * maxf(absf(sy), absf(py)), "%.2f against %.2f deg/s" % [sy, py]) and ok
	quit(0 if ok else 1)
	return true
