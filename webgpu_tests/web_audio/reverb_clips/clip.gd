extends Node3D
# usage: godot --path reverb_clips --audio-driver Dummy -- --room=small|hall|outdoor|next|door --mode=on|off [--quality=0..2]
#        [--per_room=1|0] --source=<file.f32> --out=<file.wav> [--ir=<file.f32>] [--ir_zone=<file.f32>] [--stats=<file.json>]
# room=next: the listener is in a small room and the sound plays in a hall on the other side of a wall (occlusion on), heard with
# the reverb off, with the listener's room's reverb for every sound (per_room=0) or with the hall's own (per_room=1).
# room=door: the same two rooms with a door in the wall between, the listener in the small room seeing the sound in the hall through
# the door: per_room=0 is how a sound the listener can see was always heard (the listener's room's reverb), per_room=1 the hall's
# own tail at the share of the hall the listener sees, and the small room at what reaches it.
# The sound is made by make_source.py (a clap, a plucked phrase, a damped chord and a clap, mono 32 bit floats at the mix rate, 48 kHz:
# project.godot) and played from a point four metres (fifteen in the hall) in front of the listener, in a small room, a hall or open
# ground, recorded from the Master bus with the path-traced reverb off or on. With --ir the impulse response the engine's tracer made
# (left then right, 32 bit floats) goes to a file, which reverb_clips.mjs replays with the same source through the web driver's ConvolverNode.
var room := "small"
var mode := "off"
var quality := 1
var out_path := ""
var ir_path := ""
var ir_zone_path := ""
var per_room := true
var source_path := ""
var stats_path := ""
var source_pos := Vector3.ZERO
var listener_pos := Vector3.ZERO
var player: AudioStreamPlayer3D
var cap: AudioEffectCapture
var frames := PackedVector2Array()
var t := 0.0
var recording := false
var occlusion_gain := 1.0
var occlusion_cutoff := 20000.0
var record_start := 0.0
var preroll_done_at := -1.0
var performance_seconds := 0.0
const OUTPUT_GAIN := 0.4
const RING_OUT := 3.5 # reverb_clips.mjs renders the same tail
const WALL := 0.5

func _ready():
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--room="): room = a.substr(7)
		if a.begins_with("--mode="): mode = a.substr(7)
		if a.begins_with("--quality="): quality = int(a.substr(10))
		if a.begins_with("--out="): out_path = a.substr(6)
		if a.begins_with("--ir="): ir_path = a.substr(5)
		if a.begins_with("--source="): source_path = a.substr(9)
		if a.begins_with("--ir_zone="): ir_zone_path = a.substr(10)
		if a.begins_with("--per_room="): per_room = a.substr(11) == "1"
		if a.begins_with("--stats="): stats_path = a.substr(8)
	var rate := int(AudioServer.get_mix_rate())
	var wav := _make_performance(rate)
	cap = AudioEffectCapture.new()
	cap.buffer_length = 1.0
	AudioServer.add_bus_effect(AudioServer.get_bus_index("Master"), cap)

	var material := AcousticMaterial.new()
	listener_pos = Vector3(0.3, 1.6, 0.0)
	source_pos = Vector3(0.0, 1.4, -4.0)
	match room:
		"small":
			# A bare living room: painted walls, a few furnishings.
			material.absorption = 0.12
			material.high_frequency_absorption = 0.22
			_build_room(Vector3(4.0, 2.6, 7.0))
			listener_pos.z = 2.5
			source_pos.z = -1.5
		"hall":
			# A concert hall with an audience: concrete and plaster, seats and curtains.
			material.absorption = 0.12
			material.high_frequency_absorption = 0.22
			_build_room(Vector3(22.0, 12.0, 40.0))
			# Fifteen metres away, as the back of a hall hears the stage: a diffuse field is the same everywhere in a room,
			# so the farther the sound the more of it is the room.
			listener_pos.z = 17.5
			source_pos.z = 2.5
		"door":
			# The next room's two rooms with a door (1.2 m wide, 2.1 m high) in the wall between; the listener stands back from it in
			# the small room and sees the sound through it.
			material.absorption = 0.35
			material.high_frequency_absorption = 0.5
			_build_next_rooms(true)
			listener_pos = Vector3(-0.8, 1.6, 0.3)
			source_pos = Vector3(6.0, 1.4, -0.4)
		"next":
			# A carpeted small room, and next to it through one thin partition a bare, hard hall with the sound in it. The listener
			# stands by the partition and the sound is three and a half metres into the hall. Each room's surfaces are its own acoustic
			# material (the small room's absorb, the hall's do not: about 0.3 s against 3 s of reverb time), so what the listener hears
			# differs by the rooms and nothing else.
			material.absorption = 0.35
			material.high_frequency_absorption = 0.5
			_build_next_rooms()
			listener_pos = Vector3(1.2, 1.6, 0.0)
			source_pos = Vector3(6.0, 1.4, 0.0)
		"outdoor":
			# Open ground: a floor and nothing else.
			material.absorption = 0.15
			material.high_frequency_absorption = 0.25
			_build_box(Vector3(0, -0.5, 0), Vector3(200, 1, 200))
	material.transmission = 0.2
	AudioServer.occlusion_default_material = material
	AudioServer.reverb_quality = quality
	AudioServer.reverb_per_room = per_room
	AudioServer.occlusion_enabled = (room == "next" or room == "door")
	AudioServer.reverb_enabled = (mode == "on")

	var cam := Camera3D.new()
	add_child(cam)
	cam.position = listener_pos
	cam.make_current()
	player = AudioStreamPlayer3D.new()
	player.stream = wav
	player.unit_size = 10.0
	add_child(player)
	player.position = source_pos
	# The sound starts after the reverb has had time to find the room and fade in: the same wait whether it is on or not.

func _build_box(center: Vector3, size: Vector3, surface: AcousticMaterial = null):
	var body := StaticBody3D.new()
	if surface != null:
		var holder := AcousticSurface3D.new()
		holder.material = surface
		body.add_child(holder)
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	shape.shape.size = size
	body.add_child(shape)
	body.position = center
	add_child(body)

# Six slabs round an interior of this size, the floor of which is at y = 0 and which is centred on x and z.
func _build_room(inner: Vector3):
	var w := inner.x
	var h := inner.y
	var d := inner.z
	_build_box(Vector3(0, -WALL / 2, 0), Vector3(w + 2 * WALL, WALL, d + 2 * WALL))
	_build_box(Vector3(0, h + WALL / 2, 0), Vector3(w + 2 * WALL, WALL, d + 2 * WALL))
	_build_box(Vector3(-w / 2 - WALL / 2, h / 2, 0), Vector3(WALL, h, d + 2 * WALL))
	_build_box(Vector3(w / 2 + WALL / 2, h / 2, 0), Vector3(WALL, h, d + 2 * WALL))
	_build_box(Vector3(0, h / 2, -d / 2 - WALL / 2), Vector3(w, h, WALL))
	_build_box(Vector3(0, h / 2, d / 2 + WALL / 2), Vector3(w, h, WALL))

# The small room (4 x 2.6 x 5 m, inner) with a hall (12 x 6 x 16 m) against its +x side: one wall between them, the hall's.
func _build_next_rooms(door := false):
	var hall := Vector3(12, 6, 16)
	var soft := AcousticMaterial.new() # Carpet, curtains, a sofa.
	soft.absorption = 0.35
	soft.high_frequency_absorption = 0.5
	soft.transmission = 0.2
	var hard := AcousticMaterial.new() # Bare plaster and concrete.
	hard.absorption = 0.08
	hard.high_frequency_absorption = 0.15
	hard.transmission = 0.2
	var partition := AcousticMaterial.new() # The wall between: hard on the hall's side, thin enough to pass some of the sound.
	partition.absorption = 0.08
	partition.high_frequency_absorption = 0.15
	partition.transmission = 0.35
	partition.cutoff_frequency = 2500.0
	_build_box(Vector3(0, -WALL / 2, 0), Vector3(4 + 2 * WALL, WALL, 5 + 2 * WALL), soft)
	_build_box(Vector3(0, 2.6 + WALL / 2, 0), Vector3(4 + 2 * WALL, WALL, 5 + 2 * WALL), soft)
	_build_box(Vector3(-2 - WALL / 2, 1.3, 0), Vector3(WALL, 2.6, 5 + 2 * WALL), soft)
	_build_box(Vector3(0, 1.3, -2.5 - WALL / 2), Vector3(4, 2.6, WALL), soft)
	_build_box(Vector3(0, 1.3, 2.5 + WALL / 2), Vector3(4, 2.6, WALL), soft)
	# The hall begins where the small room ends: its near wall is the wall between the two.
	var x0 := 2.0 + WALL
	if door:
		# The wall in three pieces round a door |z| < 0.6, y < 2.1.
		var side := (hall.z + 2 * WALL - 1.2) / 2
		_build_box(Vector3(x0 - WALL / 2, hall.y / 2, -0.6 - side / 2), Vector3(WALL, hall.y, side), partition)
		_build_box(Vector3(x0 - WALL / 2, hall.y / 2, 0.6 + side / 2), Vector3(WALL, hall.y, side), partition)
		_build_box(Vector3(x0 - WALL / 2, 2.1 + (hall.y - 2.1) / 2, 0), Vector3(WALL, hall.y - 2.1, 1.2), partition)
	else:
		_build_box(Vector3(x0 - WALL / 2, hall.y / 2, 0), Vector3(WALL, hall.y, hall.z + 2 * WALL), partition)
	_build_box(Vector3(x0 + hall.x / 2, -WALL / 2, 0), Vector3(hall.x + WALL, WALL, hall.z + 2 * WALL), hard)
	_build_box(Vector3(x0 + hall.x / 2, hall.y + WALL / 2, 0), Vector3(hall.x + WALL, WALL, hall.z + 2 * WALL), hard)
	_build_box(Vector3(x0 + hall.x + WALL / 2, hall.y / 2, 0), Vector3(WALL, hall.y, hall.z + 2 * WALL), hard)
	_build_box(Vector3(x0 + hall.x / 2, hall.y / 2, -hall.z / 2 - WALL / 2), Vector3(hall.x, hall.y, WALL), hard)
	_build_box(Vector3(x0 + hall.x / 2, hall.y / 2, hall.z / 2 + WALL / 2), Vector3(hall.x, hall.y, WALL), hard)

# The sound make_source.py made, as a 16 bit mono stream at the mix rate.
func _make_performance(rate: int) -> AudioStreamWAV:
	var f := FileAccess.open(source_path, FileAccess.READ)
	assert(f != null, "--source=<file.f32> (make_source.py <rate> <file>)")
	var mono := f.get_buffer(f.get_length()).to_float32_array()
	f.close()
	var n := mono.size()
	performance_seconds = float(n) / rate
	var data := PackedByteArray()
	data.resize(n * 2)
	for i in n:
		data.encode_s16(i * 2, int(clampf(mono[i], -1, 1) * 32767))
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = rate
	wav.data = data
	return wav

func _physics_process(delta):
	t += delta
	var avail := cap.get_frames_available()
	if avail > 0:
		var got := cap.get_buffer(avail)
		if recording:
			frames.append_array(got)
			if player.playing and t > record_start + 1.0:
				# What occlusion made of the sound behind the wall (it goes back to open when the sound ends).
				occlusion_gain = player.get_occlusion_gain()
				occlusion_cutoff = player.get_occlusion_cutoff_frequency()
	if not recording:
		# Wait for the first impulse response and the half second it takes to fade in, or the same time when off.
		var ready := t > 2.6 and (mode == "off" or int(AudioServer.get_reverb_stats().get("impulses", 0)) >= 1)
		if (room == "next" or room == "door") and mode == "on":
			# The sound is in its zone, and that zone has its impulse response.
			ready = ready and t > 8.0 and player.get_reverb_zone() == (1 if per_room else 0)
		if ready:
			if preroll_done_at < 0.0:
				preroll_done_at = t
			if t >= preroll_done_at + 0.8:
				recording = true
				record_start = t
				player.play()
	elif t >= record_start + performance_seconds + RING_OUT:
		_save()
		get_tree().quit()

func _save():
	var rate := int(AudioServer.get_mix_rate())
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.stereo = true
	wav.mix_rate = rate
	var data := PackedByteArray()
	data.resize(frames.size() * 4)
	# The same gain for every clip, so that off and on keep their loudness relative to each other (reverb_clips.mjs writes the same
	# one). A reverb on a pluck that is steady for a second adds up to twice the dry peak in a small room, which clipped at 1.0.
	var g := OUTPUT_GAIN
	for i in frames.size():
		data.encode_s16(i * 4, int(clampf(frames[i].x * g, -1, 1) * 32767))
		data.encode_s16(i * 4 + 2, int(clampf(frames[i].y * g, -1, 1) * 32767))
	wav.data = data
	wav.save_to_wav(out_path)
	print("saved ", out_path, " frames ", frames.size())
	var ir := AudioServer.get_reverb_impulse()
	var zone := player.get_reverb_zone()
	# What the sound sent to its zone and to the listener's room (the old engine had neither: 1 to the zone, 0 to the listener's).
	var zone_send: float = player.get_reverb_zone_send() if player.has_method("get_reverb_zone_send") else 1.0
	var listener_send: float = player.get_reverb_listener_send() if player.has_method("get_reverb_listener_send") else 0.0
	if ir_zone_path != "" and zone > 0:
		var zir := AudioServer.get_reverb_impulse(zone)
		var zf := FileAccess.open(ir_zone_path, FileAccess.WRITE)
		zf.store_buffer((zir["left"] as PackedFloat32Array).to_byte_array())
		zf.store_buffer((zir["right"] as PackedFloat32Array).to_byte_array())
		zf.close()
	if ir_path != "" and not ir.is_empty():
		var f := FileAccess.open(ir_path, FileAccess.WRITE)
		f.store_buffer((ir["left"] as PackedFloat32Array).to_byte_array())
		f.store_buffer((ir["right"] as PackedFloat32Array).to_byte_array())
		f.close()
	if stats_path != "":
		var f := FileAccess.open(stats_path, FileAccess.WRITE)
		f.store_string(JSON.stringify({"room": room, "mode": mode, "quality": quality, "per_room": per_room, "zone": zone, "offset": [source_pos.x - listener_pos.x, source_pos.z - listener_pos.z], "occlusion_gain": occlusion_gain, "zone_send": zone_send, "listener_send": listener_send, "occlusion_cutoff_hz": occlusion_cutoff, "rate": rate, "ir_frames": (ir["left"] as PackedFloat32Array).size() if not ir.is_empty() else 0, "stats": AudioServer.get_reverb_stats()}))
		f.close()
