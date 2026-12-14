extends Node3D
# usage: godot --path hrtf_clips --audio-driver Dummy -- --mode=on|off --motion=circle|elevation|left_right --quality=0..2 --out=<file.wav>
# Records a noise-burst source moving round the head, with HRTF off or on, from the Master bus.
var mode := "off"
var motion := "circle"
var quality := 1
var seconds := 6.0
var out_path := ""
var player: AudioStreamPlayer3D
var cap: AudioEffectCapture
var frames := PackedVector2Array()
var t := 0.0

func _ready():
	var args := OS.get_cmdline_user_args()
	for a in args:
		if a.begins_with("--mode="): mode = a.substr(7)
		if a.begins_with("--motion="): motion = a.substr(9)
		if a.begins_with("--quality="): quality = int(a.substr(10))
		if a.begins_with("--out="): out_path = a.substr(6)
	var rate := int(AudioServer.get_mix_rate())
	# 100 ms noise burst every 250 ms, a little band-limited so both highs and lows are present.
	var n := int(rate * 0.25)
	var data := PackedByteArray()
	data.resize(n * 2)
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	for i in n:
		var v := 0.0
		if i < rate * 0.1:
			v = rng.randf_range(-1, 1) * 0.5 * (1.0 - float(i) / (rate * 0.1))
		data.encode_s16(i * 2, int(v * 32767))
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = rate
	wav.data = data
	wav.loop_mode = AudioStreamWAV.LOOP_FORWARD
	wav.loop_end = n
	var bus := AudioServer.get_bus_index("Master")
	cap = AudioEffectCapture.new()
	cap.buffer_length = 1.0
	AudioServer.add_bus_effect(bus, cap)
	AudioServer.hrtf_enabled = (mode == "on")
	AudioServer.hrtf_quality = quality
	var cam := Camera3D.new()
	add_child(cam)
	cam.make_current()
	player = AudioStreamPlayer3D.new()
	player.stream = wav
	player.unit_size = 10.0
	add_child(player)
	player.play()
	_place(0.0)

func _place(u: float):
	var a := u * TAU
	if motion == "circle":
		player.position = Vector3(sin(a), 0, -cos(a)) * 2.0
	elif motion == "elevation":
		# front, up over the head, behind, and back down the other way.
		player.position = Vector3(0, sin(a), -cos(a)) * 2.0
	elif motion == "left_right":
		player.position = Vector3(sin(a) * 3.0, 0, -1.0)

func _physics_process(delta):
	t += delta
	_place(fmod(t / seconds, 1.0))
	var avail := cap.get_frames_available()
	if avail > 0:
		frames.append_array(cap.get_buffer(avail))
	if t >= seconds + 0.3:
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
	var peak := 0.0
	for f in frames:
		peak = maxf(peak, maxf(absf(f.x), absf(f.y)))
	var g := 0.8 / maxf(peak, 0.0001)
	if g > 1.0: g = 1.0
	for i in frames.size():
		data.encode_s16(i * 4, int(clampf(frames[i].x * g, -1, 1) * 32767))
		data.encode_s16(i * 4 + 2, int(clampf(frames[i].y * g, -1, 1) * 32767))
	wav.data = data
	wav.save_to_wav(out_path)
	print("saved ", out_path, " frames ", frames.size(), " peak ", peak)
