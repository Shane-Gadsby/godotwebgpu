extends Node3D
# usage: godot --path reverb_clips --audio-driver Dummy -- --room=small|hall|outdoor|next --mode=on|off [--quality=0..2]
#        [--per_room=1|0] --out=<file.wav> [--ir=<file.f32>] [--ir_zone=<file.f32>] [--source=<file.f32>] [--stats=<file.json>]
# room=next: the listener is in a small room and the sound plays in a hall on the other side of a wall (occlusion on), heard with
# the reverb off, with the listener's room's reverb for every sound (per_room=0) or with the hall's own (per_room=1).
# A clap and three plucked notes, four metres (fifteen in the hall) in front of the listener, in a small room, a hall or open ground, recorded
# from the Master bus with the path-traced reverb off or on. With --ir the impulse response the engine's tracer made (left
# then right, 32 bit floats) goes to a file, and with --source the dry sound (mono), which reverb_clips.mjs replays
# through the web driver's ConvolverNode.
var room := "small"
var mode := "off"
var quality := 1
var out_path := ""
var ir_path := ""
var ir_zone_path := ""
var per_room := true
var source_path := ""
var stats_path := ""
var player: AudioStreamPlayer3D
var cap: AudioEffectCapture
var frames := PackedVector2Array()
var t := 0.0
var recording := false
var occlusion_gain := 1.0
var occlusion_cutoff := 20000.0
var record_start := 0.0
var preroll_done_at := -1.0
const PERFORMANCE := 8.0
const RING_OUT := 2.5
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
	var listener_pos := Vector3(0.3, 1.6, 0.0)
	var source_pos := Vector3(0.0, 1.4, -4.0)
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
		"next":
			# A bare small room, and next to it through one wall a concert hall with the sound in it.
			material.absorption = 0.12
			material.high_frequency_absorption = 0.22
			_build_next_rooms()
			listener_pos = Vector3(0.3, 1.6, 0.0)
			source_pos = Vector3(8.5, 1.4, 0.0)
		"outdoor":
			# Open ground: a floor and nothing else.
			material.absorption = 0.15
			material.high_frequency_absorption = 0.25
			_build_box(Vector3(0, -0.5, 0), Vector3(200, 1, 200))
	material.transmission = 0.2
	AudioServer.occlusion_default_material = material
	AudioServer.reverb_quality = quality
	AudioServer.reverb_per_room = per_room
	AudioServer.occlusion_enabled = (room == "next")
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

func _build_box(center: Vector3, size: Vector3):
	var body := StaticBody3D.new()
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
func _build_next_rooms():
	var hall := Vector3(12, 6, 16)
	_build_box(Vector3(0, -WALL / 2, 0), Vector3(4 + 2 * WALL, WALL, 5 + 2 * WALL))
	_build_box(Vector3(0, 2.6 + WALL / 2, 0), Vector3(4 + 2 * WALL, WALL, 5 + 2 * WALL))
	_build_box(Vector3(-2 - WALL / 2, 1.3, 0), Vector3(WALL, 2.6, 5 + 2 * WALL))
	_build_box(Vector3(0, 1.3, -2.5 - WALL / 2), Vector3(4, 2.6, WALL))
	_build_box(Vector3(0, 1.3, 2.5 + WALL / 2), Vector3(4, 2.6, WALL))
	# The hall begins where the small room ends: its near wall is the wall between the two.
	var x0 := 2.0 + WALL
	_build_box(Vector3(x0 - WALL / 2, hall.y / 2, 0), Vector3(WALL, hall.y, hall.z + 2 * WALL))
	_build_box(Vector3(x0 + hall.x / 2, -WALL / 2, 0), Vector3(hall.x + WALL, WALL, hall.z + 2 * WALL))
	_build_box(Vector3(x0 + hall.x / 2, hall.y + WALL / 2, 0), Vector3(hall.x + WALL, WALL, hall.z + 2 * WALL))
	_build_box(Vector3(x0 + hall.x + WALL / 2, hall.y / 2, 0), Vector3(WALL, hall.y, hall.z + 2 * WALL))
	_build_box(Vector3(x0 + hall.x / 2, hall.y / 2, -hall.z / 2 - WALL / 2), Vector3(hall.x, hall.y, WALL))
	_build_box(Vector3(x0 + hall.x / 2, hall.y / 2, hall.z / 2 + WALL / 2), Vector3(hall.x, hall.y, WALL))

# A clap, then three plucked notes, then another clap: PERFORMANCE seconds, mono.
func _make_performance(rate: int) -> AudioStreamWAV:
	var n := int(rate * PERFORMANCE)
	var mono := PackedFloat32Array()
	mono.resize(n)
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	_clap(mono, int(rate * 0.3), rate, rng)
	_pluck(mono, int(rate * 2.0), rate, 220.0, 1.0, rng)
	_pluck(mono, int(rate * 3.2), rate, 277.18, 1.0, rng)
	_pluck(mono, int(rate * 4.4), rate, 329.63, 1.0, rng)
	_clap(mono, int(rate * 6.2), rate, rng)
	if source_path != "":
		var f := FileAccess.open(source_path, FileAccess.WRITE)
		f.store_buffer(mono.to_byte_array())
		f.close()
	var data := PackedByteArray()
	data.resize(n * 2)
	for i in n:
		data.encode_s16(i * 2, int(clampf(mono[i], -1, 1) * 32767))
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = rate
	wav.data = data
	return wav

func _clap(mono: PackedFloat32Array, start: int, rate: int, rng: RandomNumberGenerator):
	# Band-limited noise with a fast decay, and a second smaller burst a few milliseconds later, like two hands.
	var low := 0.0
	for burst in [[0, 1.0, 0.012], [int(rate * 0.011), 0.6, 0.02]]:
		for i in int(rate * 0.12):
			var env: float = burst[1] * exp(-float(i) / (rate * burst[2]))
			var x := rng.randf_range(-1, 1)
			low += (x - low) * 0.35
			var j: int = start + burst[0] + i
			if j < mono.size():
				mono[j] += 0.8 * env * (low * 0.7 + (x - low) * 0.5)

func _pluck(mono: PackedFloat32Array, start: int, rate: int, hz: float, amp: float, rng: RandomNumberGenerator):
	# Karplus-Strong: a burst of noise round a delay line that is averaged as it goes.
	var period := int(round(rate / hz))
	var line := PackedFloat32Array()
	line.resize(period)
	for i in period:
		line[i] = rng.randf_range(-1, 1)
	var length := int(rate * 1.1)
	var index := 0
	for i in length:
		var j := start + i
		if j >= mono.size():
			break
		var next := (index + 1) % period
		var v := line[index]
		line[index] = 0.5 * (v + line[next]) * 0.9985
		index = next
		var fade := 1.0 if i < length - rate * 0.1 else float(length - i) / (rate * 0.1)
		mono[j] += 0.35 * amp * v * fade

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
		if room == "next" and mode == "on":
			# The sound is in its zone, and that zone has its impulse response.
			ready = ready and t > 8.0 and player.get_reverb_zone() == (1 if per_room else 0)
		if ready:
			if preroll_done_at < 0.0:
				preroll_done_at = t
			if t >= preroll_done_at + 0.8:
				recording = true
				record_start = t
				player.play()
	elif t >= record_start + PERFORMANCE + RING_OUT:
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
	# The same gain for every clip of a set, so that off and on keep their loudness relative to each other.
	var g := 1.0
	for i in frames.size():
		data.encode_s16(i * 4, int(clampf(frames[i].x * g, -1, 1) * 32767))
		data.encode_s16(i * 4 + 2, int(clampf(frames[i].y * g, -1, 1) * 32767))
	wav.data = data
	wav.save_to_wav(out_path)
	print("saved ", out_path, " frames ", frames.size())
	var ir := AudioServer.get_reverb_impulse()
	var zone := player.get_reverb_zone()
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
		f.store_string(JSON.stringify({"room": room, "mode": mode, "quality": quality, "per_room": per_room, "zone": zone, "occlusion_gain": occlusion_gain, "occlusion_cutoff_hz": occlusion_cutoff, "rate": rate, "ir_frames": (ir["left"] as PackedFloat32Array).size() if not ir.is_empty() else 0, "stats": AudioServer.get_reverb_stats()}))
		f.close()
