extends Node

# Plays a clip in a VideoStreamPlayer at a speed, with preserve_pitch on or off, records the Master bus with an
# AudioEffectCapture (the Dummy audio driver mixes in real time, no sound device) and writes it to a 16 bit wav. Arguments
# after `--`:  clip=<path.ogv> speed=<float> preserve=<0|1> seconds=<float> out=<path.wav>

var capture: AudioEffectCapture
var samples := PackedVector2Array()
var out_path := ""
var elapsed := 0.0
var seconds := 4.0

func _ready() -> void:
	var opts := {"clip": "", "speed": "1.0", "preserve": "0", "seconds": "4.0", "out": "out.wav"}
	for a in OS.get_cmdline_user_args():
		var kv := a.split("=", true, 1)
		if kv.size() == 2:
			opts[kv[0]] = kv[1]
	out_path = opts["out"]
	seconds = float(opts["seconds"])
	capture = AudioEffectCapture.new()
	capture.buffer_length = 2.0
	AudioServer.add_bus_effect(0, capture)
	var stream := VideoStreamTheora.new()
	stream.file = opts["clip"]
	var player := VideoStreamPlayer.new()
	player.stream = stream
	player.speed_scale = float(opts["speed"])
	player.preserve_pitch = opts["preserve"] == "1"
	player.size = Vector2(160, 120)
	add_child(player)
	player.play()
	print("RESULT started speed=%s preserve=%s property=%s" % [opts["speed"], opts["preserve"], player.preserve_pitch])

func _process(delta: float) -> void:
	var n := capture.get_frames_available()
	if n > 0:
		samples.append_array(capture.get_buffer(n))
	elapsed += delta
	if elapsed >= seconds:
		_write_wav()
		get_tree().quit()

func _write_wav() -> void:
	var rate := int(AudioServer.get_mix_rate())
	var f := FileAccess.open(out_path, FileAccess.WRITE)
	var data := PackedByteArray()
	data.resize(samples.size() * 4)
	for i in samples.size():
		data.encode_s16(i * 4, int(clampf(samples[i].x, -1.0, 1.0) * 32767.0))
		data.encode_s16(i * 4 + 2, int(clampf(samples[i].y, -1.0, 1.0) * 32767.0))
	f.store_buffer("RIFF".to_ascii_buffer())
	f.store_32(36 + data.size())
	f.store_buffer("WAVEfmt ".to_ascii_buffer())
	f.store_32(16)
	f.store_16(1)
	f.store_16(2)
	f.store_32(rate)
	f.store_32(rate * 4)
	f.store_16(4)
	f.store_16(16)
	f.store_buffer("data".to_ascii_buffer())
	f.store_32(data.size())
	f.store_buffer(data)
	f.close()
	print("RESULT wrote %s frames=%d rate=%d" % [out_path, samples.size(), rate])
