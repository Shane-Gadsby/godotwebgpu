extends Node3D
## HtmlPointer3D with OpenXR input, against Monado's simulated devices (board task 237). The runtime runs inside this process
## (libopenxr_monado.so, its "remote" driver, the null compositor); this script plays the headset's person through the driver's
## socket (xr_remote.gd): it aims each controller at a place on the panel, pulls the trigger, pushes the thumbstick and pinches,
## and reads what the page saw. Prints "XRPTR <check> PASS|FAIL <detail>" for each check and "XRPTR done", then exits non-zero
## if anything failed. MUTATE=button|scroll|pinch breaks one wire on purpose, so its check has to fail (run.sh proves that).

const PAGE := """<!DOCTYPE html><style>
	body { margin: 0; padding: 20px; background: #1b2a41; color: #fff; font: 28px sans-serif }
	button { font-size: 32px; padding: 14px 30px; background: #06d6a0; border: 0 }
	#list { width: 420px; height: 240px; overflow: auto; background: #22344f; margin-top: 16px }
	#list div { height: 44px; line-height: 44px; padding-left: 12px; border-bottom: 1px solid #456 }
	input { font-size: 30px; width: 420px; margin-top: 16px }
	</style><button id=b>Press</button><div id=list>%s</div><input id=t type=text placeholder=type>"""

var remote := XrRemote.new()
var interface: OpenXRInterface
var focused := false
var fails := 0
var clicks := 0
## Where the runtime's tracking space sits in the XROrigin3D's space (the reference space moves it by the floor height).
var space_offset := Vector3.ZERO

@onready var panel: HtmlView3D = $Panel
@onready var left_hand: XRController3D = $XROrigin3D/LeftHand
@onready var right_hand: XRController3D = $XROrigin3D/RightHand
@onready var pinch_ray: Node3D = $XROrigin3D/PinchRay
@onready var left_pointer: HtmlPointer3D = $XROrigin3D/LeftHand/Pointer
@onready var right_pointer: HtmlPointer3D = $XROrigin3D/RightHand/Pointer
@onready var hand_pointer: HtmlPointer3D = $XROrigin3D/PinchRay/Pointer


func _ready() -> void:
	var rows := ""
	for i in 40:
		rows += "<div>Item %d</div>" % i
	panel.load_html_string(PAGE % rows)
	# The whole run has a time limit, so a runtime that never starts is a failure and not a hang.
	get_tree().create_timer(float(OS.get_environment("XRPTR_LIMIT") if OS.has_environment("XRPTR_LIMIT") else "120")).timeout.connect(func() -> void:
		print("XRPTR timeout FAIL the run took too long")
		get_tree().quit(2))
	_run()


func _run() -> void:
	interface = XRServer.find_interface("OpenXR") as OpenXRInterface
	if interface == null or not (interface.is_initialized() or interface.initialize()):
		_check("OpenXR starts", false, "no OpenXR interface (is XR_RUNTIME_JSON set?)")
		return _finish()
	get_viewport().use_xr = true
	interface.session_focussed.connect(func() -> void: focused = true)
	_check("OpenXR starts", true, "%s" % interface.get_system_info())
	var mutate := OS.get_environment("MUTATE")
	if mutate == "button":
		right_pointer.button_action = &"no_such_action"
	elif mutate == "scroll":
		left_pointer.scroll_action = &"no_such_action"
	elif mutate == "pinch":
		pinch_ray.never_pinch = true

	var port := int(OS.get_environment("MONADO_REMOTE_PORT")) if OS.has_environment("MONADO_REMOTE_PORT") else 4242
	var linked: bool = await remote.connect_to(port, 30.0, get_tree())
	_check("the simulated devices connect", linked, "port %d" % port)
	if not linked:
		return _finish()
	# Controllers up in front of the viewer, aimed at nothing yet, and the session has to reach FOCUSED before actions report.
	remote.set_pose("left", Vector3(-0.3, 1.2, -0.3), Quaternion())
	remote.set_pose("right", Vector3(0.3, 1.2, -0.3), Quaternion())
	remote.send()
	_check("the session is focused", await _wait_until(func() -> bool: return focused, 30.0), "")
	for i in 5: # a few frames of fresh data after the focus
		remote.send()
		await get_tree().process_frame
	var tracked := await _wait_until(func() -> bool: return left_hand.get_has_tracking_data() and right_hand.get_has_tracking_data(), 10.0)
	_check("both controllers are tracked", tracked, "left %s right %s" % [left_hand.position, right_hand.position])
	if not tracked:
		return _finish()
	space_offset = right_hand.position - Vector3(0.3, 1.2, -0.3)
	var spin := right_hand.basis.get_rotation_quaternion().angle_to(Quaternion())
	_check("the aim pose is the pose sent", spin < 0.05 and space_offset.distance_to(left_hand.position - Vector3(-0.3, 1.2, -0.3)) < 0.01, "space offset %s, %.3f rad off" % [space_offset, spin])
	await get_tree().process_frame
	panel.get_view().update_now()

	var view := panel.get_view()
	var button: HtmlElement = view.query_selector("#b")
	button.add_event_listener("click", func(_e: Variant) -> void: clicks += 1)
	var list: HtmlElement = view.query_selector("#list")
	var button_at: Vector2 = button.get_bounding_rect().get_center()
	var list_at: Vector2 = list.get_bounding_rect().get_center()
	var field_at: Vector2 = view.query_selector("#t").get_bounding_rect().get_center()

	# Trigger: the right controller on the button, the trigger pulled and let go.
	await _aim_controller("right", button_at)
	_check("the ray lands on the button", await _wait_until(func() -> bool: return _pointer_error(right_pointer, button_at) < 6.0, 5.0), "pointer %s for %s" % [panel.get_pointer_position(right_pointer.pointer_id), button_at])
	_check("nothing is pressed before the trigger", clicks == 0 and not right_hand.is_button_pressed("trigger_click"), "%d clicks" % clicks)
	remote.set_trigger("right", true)
	remote.send()
	var pressed := await _wait_until(func() -> bool: return right_hand.is_button_pressed("trigger_click"), 5.0)
	_check("the controller reports the trigger_click action", pressed, "")
	remote.set_trigger("right", false)
	remote.send()
	var clicked := await _wait_until(func() -> bool: return clicks == 1, 5.0)
	_check("the trigger clicks the button", clicked, "%d clicks" % clicks)

	# Thumbstick: the left controller on the list, the stick pulled back to scroll down and pushed forward to scroll up.
	await _aim_controller("left", list_at)
	_check("the left ray lands on the list", await _wait_until(func() -> bool: return _pointer_error(left_pointer, list_at) < 6.0, 5.0), "pointer %s for %s" % [panel.get_pointer_position(left_pointer.pointer_id), list_at])
	var top := _list_top(list)
	remote.set_thumbstick("left", Vector2(0, -1))
	remote.send()
	await get_tree().create_timer(1.2).timeout
	remote.set_thumbstick("left", Vector2())
	remote.send()
	await get_tree().create_timer(0.3).timeout
	var down := _list_top(list)
	_check("the thumbstick scrolls the list down", down < top - 100.0, "first row at %.0f then %.0f" % [top, down])
	remote.set_thumbstick("left", Vector2(0, 1))
	remote.send()
	await get_tree().create_timer(1.2).timeout
	remote.set_thumbstick("left", Vector2())
	remote.send()
	await get_tree().create_timer(0.3).timeout
	var up := _list_top(list)
	_check("the thumbstick scrolls it back up", up > down + 100.0, "first row at %.0f then %.0f" % [down, up])

	# Focus: a trigger click on the text field puts the caret in it.
	await _aim_controller("right", field_at)
	await _wait_until(func() -> bool: return _pointer_error(right_pointer, field_at) < 6.0, 5.0)
	remote.set_trigger("right", true)
	remote.send()
	await get_tree().create_timer(0.4).timeout
	remote.set_trigger("right", false)
	remote.send()
	var in_field := await _wait_until(func() -> bool: return _focused_id(view) == "t", 5.0)
	_check("a trigger click focuses the text field", in_field, "focus on %s" % _focused_id(view))

	await _hand_phase(button_at, field_at)
	_finish()


# The hand: both controllers' pointers off, the right device's hand tracking on, and a pinch where the controller's trigger was.
func _hand_phase(p_button_at: Vector2, p_field_at: Vector2) -> void:
	left_pointer.enabled = false
	right_pointer.enabled = false
	remote.set_trigger("right", false)
	remote.set_pose("left", Vector3(-0.3, 1.2, 0.5), Quaternion()) # out of the panel's way
	remote.set_curls("right", PackedFloat32Array([0, 0, 0, 0, 0]))
	remote.set_hand_tracking("right", true)
	remote.send()
	var tracked := await _wait_until(func() -> bool: return pinch_ray.tracked, 10.0)
	_check("hand tracking reports the hand", tracked, "")
	if not tracked:
		return
	clicks = 0
	await _aim_hand(p_button_at)
	_check("the hand ray lands on the button", await _wait_until(func() -> bool: return _pointer_error(hand_pointer, p_button_at) < 8.0, 5.0), "pointer %s for %s" % [panel.get_pointer_position(hand_pointer.pointer_id), p_button_at])
	_check("an open hand is not a pinch", not pinch_ray.pinched and clicks == 0, "tips %.3f m apart" % pinch_ray.pinch_distance)
	_pinch(true)
	var pinched := await _wait_until(func() -> bool: return pinch_ray.pinched, 5.0)
	_check("closing thumb and index is a pinch", pinched or OS.get_environment("MUTATE") == "pinch", "tips %.3f m apart" % pinch_ray.pinch_distance)
	await get_tree().create_timer(0.3).timeout
	_pinch(false)
	_check("a pinch clicks the button", await _wait_until(func() -> bool: return clicks == 1, 5.0), "%d clicks" % clicks)
	_check("the pinch let go", await _wait_until(func() -> bool: return not pinch_ray.pinched, 5.0), "tips %.3f m apart" % pinch_ray.pinch_distance)


func _pinch(p_closed: bool) -> void:
	remote.set_curls("right", PackedFloat32Array([0, 0, 0, 0.8, 0.7]) if p_closed else PackedFloat32Array([0, 0, 0, 0, 0]))
	remote.send()


# Aims a controller from where it is at a page position by turning the pose the runtime reports.
func _aim_controller(p_hand: String, p_page_at: Vector2) -> void:
	var node := left_hand if p_hand == "left" else right_hand
	var from := node.position
	var dir := (panel.page_to_world(p_page_at) - from).normalized()
	remote.set_pose(p_hand, from - space_offset, Basis.looking_at(dir, Vector3.UP).get_rotation_quaternion())
	remote.send()
	await get_tree().process_frame


# The hand's ray is the wrist through the knuckle, which moves with the pose, so this turns the hand a few times until it points.
func _aim_hand(p_page_at: Vector2) -> void:
	var rotation := Quaternion()
	var at := Vector3(0.3, 1.2, -0.3) - space_offset
	for i in 4:
		remote.set_pose("right", at, rotation)
		remote.send()
		await get_tree().create_timer(0.25).timeout
		var ray := pinch_ray.global_transform
		var want := (panel.page_to_world(p_page_at) - ray.origin).normalized()
		rotation = Quaternion(-ray.basis.z, want) * rotation


func _pointer_error(p_pointer: HtmlPointer3D, p_page_at: Vector2) -> float:
	if p_pointer.get_target() != panel:
		return 1.0e6
	return panel.get_pointer_position(p_pointer.pointer_id).distance_to(p_page_at)


func _focused_id(p_view: HtmlView) -> String:
	var element := p_view.get_focused_element()
	return element.get_id() if element != null else "nothing"


func _list_top(p_list: HtmlElement) -> float:
	panel.get_view().update_now()
	return p_list.get_first_child().get_bounding_rect().position.y


func _wait_until(p_test: Callable, p_seconds: float) -> bool:
	var until := Time.get_ticks_msec() + int(p_seconds * 1000.0)
	while Time.get_ticks_msec() < until:
		if p_test.call():
			return true
		await get_tree().process_frame
	return p_test.call()


func _check(p_name: String, p_ok: bool, p_detail: String) -> void:
	if not p_ok:
		fails += 1
	print("XRPTR %s %s %s" % [p_name, "PASS" if p_ok else "FAIL", p_detail])


func _finish() -> void:
	print("XRPTR done %d failed" % fails)
	remote.close()
	get_tree().quit(1 if fails > 0 else 0)
