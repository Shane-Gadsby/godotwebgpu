class_name XrRemote
extends RefCounted
## Monado's "remote" driver from the other side of its socket: sets the pose, buttons, thumbstick and finger curls of the two
## simulated controllers, and turns their hand tracking on. The packet is struct r_remote_data (src/xrt/drivers/remote/
## r_interface.h): an 8 byte header, the head (128 bytes), then the left and right controller (120 bytes each), little endian.
## The hub sends two packets (reset and latest) when we connect, then keeps the last one we send.

const PACKET := 376
const CONTROLLER_AT := {"left": 136, "right": 256}

var _tcp := StreamPeerTCP.new()
var _packet := PackedByteArray()


## Tries to connect until the runtime has opened the port (it does so when the OpenXR instance is created).
func connect_to(p_port: int, p_timeout_s: float, p_tree: SceneTree) -> bool:
	var until := Time.get_ticks_msec() + int(p_timeout_s * 1000.0)
	while Time.get_ticks_msec() < until:
		_tcp = StreamPeerTCP.new()
		if _tcp.connect_to_host("127.0.0.1", p_port) == OK:
			_tcp.set_no_delay(true)
			while _tcp.get_status() == StreamPeerTCP.STATUS_CONNECTING and Time.get_ticks_msec() < until:
				_tcp.poll()
				await p_tree.process_frame
			if _tcp.get_status() == StreamPeerTCP.STATUS_CONNECTED:
				break
		await p_tree.create_timer(0.25).timeout
	if _tcp.get_status() != StreamPeerTCP.STATUS_CONNECTED:
		return false
	# The two packets the hub sends first: the second is what it holds now, which becomes our starting point.
	for i in 2:
		while _tcp.get_available_bytes() < PACKET and Time.get_ticks_msec() < until:
			_tcp.poll()
			await p_tree.process_frame
		var got := _tcp.get_data(PACKET)
		if got[0] != OK:
			return false
		_packet = got[1]
	return true


func is_connected_to_runtime() -> bool:
	_tcp.poll()
	return _tcp.get_status() == StreamPeerTCP.STATUS_CONNECTED


## Pose in the runtime's tracking space. Orientation is a Quaternion; the controller is active, so the runtime reports it tracked.
func set_pose(p_hand: String, p_origin: Vector3, p_orientation: Quaternion) -> void:
	var at: int = CONTROLLER_AT[p_hand]
	for i in 4:
		_packet.encode_float(at + i * 4, [p_orientation.x, p_orientation.y, p_orientation.z, p_orientation.w][i])
	for i in 3:
		_packet.encode_float(at + 16 + i * 4, p_origin[i])
	_packet.encode_u8(at + 105, 1) # active


func set_trigger(p_hand: String, p_pressed: bool) -> void:
	var at: int = CONTROLLER_AT[p_hand]
	_packet.encode_float(at + 72, 1.0 if p_pressed else 0.0) # trigger_value
	_packet.encode_u8(at + 112, 1 if p_pressed else 0) # trigger_click
	_packet.encode_u8(at + 113, 1 if p_pressed else 0) # trigger_touch


func set_thumbstick(p_hand: String, p_stick: Vector2) -> void:
	var at: int = CONTROLLER_AT[p_hand]
	_packet.encode_float(at + 84, p_stick.x)
	_packet.encode_float(at + 88, p_stick.y)


## Curl 0 is an open finger, 1 a closed one, in the order little, ring, middle, index, thumb.
func set_curls(p_hand: String, p_curls: PackedFloat32Array) -> void:
	var at: int = CONTROLLER_AT[p_hand]
	for i in 5:
		_packet.encode_float(at + 52 + i * 4, p_curls[i])


func set_hand_tracking(p_hand: String, p_active: bool) -> void:
	_packet.encode_u8(CONTROLLER_AT[p_hand] + 104, 1 if p_active else 0)


func send() -> void:
	_tcp.poll()
	if _tcp.get_status() == StreamPeerTCP.STATUS_CONNECTED:
		_tcp.put_data(_packet)


func close() -> void:
	_tcp.disconnect_from_host()
