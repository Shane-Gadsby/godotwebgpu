extends Node3D
# usage: godot --path occlusion_clips --audio-driver Dummy -- --mode=on|off --quality=0..2 --out=<file.wav> [--trace=<file.json>]
# A noise-burst source walks past a wall in front of the listener: heard whole, then through the wall, then whole
# again, recorded from the Master bus. With --trace the occlusion the engine's tracer measured at every physics tick
# (time, gain, cutoff, source position) goes to a JSON file, which occlusion_clips.mjs replays through the web driver.
var mode := "off"
var quality := 1
var seconds := 8.0
var out_path := ""
var trace_path := ""
var player: AudioStreamPlayer3D
var cap: AudioEffectCapture
var frames := PackedVector2Array()
var trace := []
var t := 0.0

func _ready():
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--mode="): mode = a.substr(7)
		if a.begins_with("--quality="): quality = int(a.substr(10))
		if a.begins_with("--out="): out_path = a.substr(6)
		if a.begins_with("--trace="): trace_path = a.substr(8)
	var rate := int(AudioServer.get_mix_rate())
	# 100 ms noise burst every 250 ms, so that both the highs and the lows are there to be cut.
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
	AudioServer.occlusion_enabled = (mode == "on")
	AudioServer.occlusion_quality = quality
	var cam := Camera3D.new()
	add_child(cam)
	cam.make_current()
	# The wall: 4 m wide, 3 m in front of the listener (the project's default acoustic material: 0.3, 1500 Hz).
	var wall := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	shape.shape.size = Vector3(4, 4, 0.2)
	wall.add_child(shape)
	wall.position = Vector3(0, 0, -3)
	add_child(wall)
	player = AudioStreamPlayer3D.new()
	player.stream = wav
	player.unit_size = 10.0
	add_child(player)
	player.play()
	_place(0.0)

# Walks along z = -6, from 7 m to the left to 7 m to the right: behind the wall between about 2 s and 6 s.
func _place(u: float):
	player.position = Vector3(lerpf(-7.0, 7.0, u), 0, -6.0)

func _physics_process(delta):
	t += delta
	_place(clampf(t / seconds, 0.0, 1.0))
	var avail := cap.get_frames_available()
	if avail > 0:
		frames.append_array(cap.get_buffer(avail))
	trace.append([t, player.get_occlusion_gain(), player.get_occlusion_cutoff_frequency(), player.position.x])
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
	# The same gain for every clip of a set (a fixed peak), so that off and on keep their loudness relative to each other.
	var g := 1.6
	for i in frames.size():
		data.encode_s16(i * 4, int(clampf(frames[i].x * g, -1, 1) * 32767))
		data.encode_s16(i * 4 + 2, int(clampf(frames[i].y * g, -1, 1) * 32767))
	wav.data = data
	wav.save_to_wav(out_path)
	print("saved ", out_path, " frames ", frames.size())
	if trace_path != "":
		var f := FileAccess.open(trace_path, FileAccess.WRITE)
		f.store_string(JSON.stringify({"trace": trace, "stats": AudioServer.get_occlusion_stats()}))
		f.close()
