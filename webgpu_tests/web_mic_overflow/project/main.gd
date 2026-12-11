extends Node
# Starts the microphone, reads what the capture path delivers and prints the extremes. The page (run.mjs) feeds the
# microphone a full-scale signal; a sample at +1.0 must come back as +1.0, not wrap to -1.0.

const WANT_FRAMES := 24000

var _frames := 0
var _max := -2.0
var _min := 2.0
var _wrapped := 0 # Frames below -0.5 while the source never goes there.
var _done := false
var _attempts := 0
var _since_start := 0.0


func _ready() -> void:
	_start_input()


# The web audio worklet loads asynchronously: an input started before it exists fails to connect, so a start that
# delivers nothing for a few seconds is repeated.
func _start_input() -> void:
	_attempts += 1
	_since_start = 0.0
	AudioServer.set_input_device_active(false)
	AudioServer.set_input_device_active(true)


func _process(delta: float) -> void:
	if _done:
		return
	_since_start += delta
	if _frames == 0 and _since_start > 4.0 and _attempts < 5:
		_start_input()
	var avail := AudioServer.get_input_frames_available()
	if avail <= 0:
		return
	var data := AudioServer.get_input_frames(avail)
	for frame in data:
		_frames += 1
		for v in [frame.x, frame.y]:
			_max = maxf(_max, v)
			_min = minf(_min, v)
			if v < -0.5:
				_wrapped += 1
	if _frames >= WANT_FRAMES:
		_done = true
		AudioServer.set_input_device_active(false)
		print("MICTEST frames=%d max=%.5f min=%.5f wrapped=%d" % [_frames, _max, _min, _wrapped])
