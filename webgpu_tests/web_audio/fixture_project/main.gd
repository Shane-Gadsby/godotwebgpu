# Audio checks that run the same natively and on web, where AudioStreamPlayers default to Sample playback
# (Web Audio) while native always mixes through AudioServer (Stream).
#
# Each measurement prints "AUDIOTEST <name> <value>" (run_e2e.mjs compares those with a native run), and the
# suite ends with "[AUDIO-CHECK] PASS" or "[AUDIO-CHECK] FAIL: <checks>", which the scene smoketest requires.
# Numbers are checked against what native playback does by definition. They are only reported under the
# dummy audio driver (headless native), whose positions wander by ~100 ms between runs.
extends Node3D

const RATE := 22050 # Not the mix rate: exercises resampling and the loop-point rescale.
# Seconds. Finished is signaled on the main loop after the end; positions are read there too.
const FINISH_TOLERANCE := 0.05
const POSITION_TOLERANCE := 0.03
# Position checks hold however late a timer fires. A timer fires on a frame, and GitHub's runners render in software
# at a few frames per second: their timers fire up to ~1.2 s late. So the expected position is computed from the loop
# model at the time that actually passed -- a loop absorbs any lateness, a non-looping sound plays LONG_SOUND so that a
# late read still lands before its end -- and that time is read off the audio clock, not the wall clock: a starved
# browser's audio clock falls behind the wall clock (Chrome's fake output lost ~50 ms in 0.8 s on two cores).
const LONG_SOUND := 8.0
# The clock: a silent sound started with each measured one, at another rate than RATE, so that a sample rate the
# driver gets wrong for one of them shows instead of canceling out.
const CLOCK_RATE := 44100

var failures := PackedStringArray()
# The longest frame of the last _finished() wait: finished is only seen on a frame, so a finish time can be late
# by one. GitHub's runners render in software at a few frames per second, which failed mp3_finish by 12 ms.
var finish_frame_slack := 0.0
var timing_checks := AudioServer.get_driver_name() != "Dummy"
var clock_stream := _wav(LONG_SOUND, AudioStreamWAV.LOOP_DISABLED, 0.0, 0.0, CLOCK_RATE)


func _log(name: String, value) -> void:
	print("AUDIOTEST %s %s" % [name, str(value)])


func _check(name: String, ok: bool) -> void:
	_log(name, ok)
	if not ok:
		failures.push_back(name)


# A finish time from _finish_time(), allowed one frame of lateness on top of `tolerance`.
func _check_finish(name: String, got: float, expected: float, tolerance := FINISH_TOLERANCE) -> void:
	_check_near(name, got, expected, tolerance + finish_frame_slack)


func _check_near(name: String, got: float, expected: float, tolerance: float) -> void:
	_log(name, got)
	if timing_checks and absf(got - expected) > tolerance:
		failures.push_back("%s (%.3f, expected %.3f)" % [name, got, expected])


func _wav(seconds: float, loop_mode := AudioStreamWAV.LOOP_DISABLED, loop_begin := 0.0, loop_end := 0.0, rate := RATE) -> AudioStreamWAV:
	var frames := int(seconds * rate)
	var data := PackedByteArray()
	data.resize(frames * 2)
	for i in frames:
		data.encode_s16(i * 2, int(sin(i * 0.05) * 8000.0))
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = rate
	wav.stereo = false
	wav.data = data
	wav.loop_mode = loop_mode
	wav.loop_begin = int(loop_begin * rate)
	wav.loop_end = int(loop_end * rate)
	return wav


func _player(stream: AudioStream, pitch := 1.0, bus := &"Master", type := AudioServer.PLAYBACK_TYPE_DEFAULT) -> AudioStreamPlayer:
	var p := AudioStreamPlayer.new()
	p.stream = stream
	p.pitch_scale = pitch
	p.bus = bus
	p.playback_type = type
	add_child(p)
	return p


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


# A silent clock_stream player of the same playback type as the sound it times: play() it right before that sound,
# after _prepare() on both.
func _clock(type := AudioServer.PLAYBACK_TYPE_DEFAULT) -> AudioStreamPlayer:
	var clock := _player(clock_stream, 1.0, &"Master", type)
	clock.volume_db = -80.0
	return clock


# Renders a sound's sample ahead of play(), where the web player would otherwise do it: a play() that renders 8 s of
# audio first starts tens of milliseconds after the clock started just before it.
func _prepare(stream: AudioStream, type := AudioServer.PLAYBACK_TYPE_DEFAULT) -> void:
	if OS.has_feature("web") and type != AudioServer.PLAYBACK_TYPE_STREAM and stream.can_be_sampled() and not AudioServer.is_stream_registered_as_sample(stream):
		AudioServer.register_stream_as_sample(stream)


# Seconds of audio clock since `clock` started; -1.0 once it ran out, which fails `name`.
func _clock_time(clock: AudioStreamPlayer, name: String) -> float:
	if not clock.playing:
		_log(name, "clock ended")
		failures.push_back("%s (timers so late the %.0f s clock had ended)" % [name, LONG_SOUND])
		return -1.0
	return clock.get_playback_position()


# Waits for `p` to emit `finished`, for `limit` seconds at most, and returns when it did (Time.get_ticks_usec()).
# A sound that never finishes fails `<name>_finished` and returns 0, rather than hanging the suite until the
# smoketest gives up on it without saying where it stopped.
func _finished(p: Node, name: String, limit := 5.0) -> int:
	var state := {"at": 0}
	var on_finished := func() -> void: state.at = Time.get_ticks_usec()
	p.finished.connect(on_finished, CONNECT_ONE_SHOT)
	var deadline := Time.get_ticks_msec() + int(limit * 1000.0)
	finish_frame_slack = 0.0
	var frame_start := Time.get_ticks_usec()
	while state.at == 0 and Time.get_ticks_msec() < deadline:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		finish_frame_slack = maxf(finish_frame_slack, (now - frame_start) / 1000000.0)
		frame_start = now
	if state.at == 0:
		p.finished.disconnect(on_finished)
		_check("%s_finished" % name, false)
	return state.at


# Where AudioServer's playback of `stream` is `played` seconds of stream time (wall time x pitch) after starting at
# `from`: AudioStreamPlaybackWAV's loop modes (forward, ping-pong, backward between loop_begin and loop_end) and the
# Ogg/MP3 loop back to loop_offset at the end. -1.0 once a non-looping stream has ended.
func _model_position(stream: AudioStream, from: float, played: float) -> float:
	var length := stream.get_length()
	var wav := stream as AudioStreamWAV
	if wav:
		var begin := wav.loop_begin / float(wav.mix_rate)
		var end := wav.loop_end / float(wav.mix_rate)
		var span := end - begin
		match wav.loop_mode:
			AudioStreamWAV.LOOP_FORWARD:
				var pos := from + played
				return pos if pos < end else begin + fmod(pos - begin, span)
			AudioStreamWAV.LOOP_PINGPONG:
				var pos := from + played
				if pos < end:
					return pos
				var into := fmod(pos - end, 2.0 * span) # Forward to the end, back to the beginning, forward again.
				return end - into if into < span else begin + (into - span)
			AudioStreamWAV.LOOP_BACKWARD:
				var pos := from - played # Plays backward from the start; below loop_begin it wraps to loop_end.
				return pos if pos >= begin else end - fmod(begin - pos, span)
	elif stream.get("loop"):
		var offset: float = stream.get("loop_offset")
		var pos := from + played
		return pos if pos < length else offset + fmod(pos - length, length - offset)
	var pos := from + played
	return pos if pos < length else -1.0


# Checks a measured position against _model_position() after `played` seconds of stream time (audio clock x pitch),
# so a late timer, however late, moves the expectation instead of invalidating it. A wrap of a forward or backward
# loop is a jump, so near one the distance is taken around the loop. A non-looping stream that has already ended says
# nothing about its position: that fails rather than passing unmeasured. `late` (wall seconds past the nominal wait)
# is only logged, as AUDIOTEST <name>_late, to show what a runner's timers did.
func _check_position(name: String, stream: AudioStream, got: float, from: float, played: float, late: float, tolerance := POSITION_TOLERANCE) -> void:
	_log("%s_late" % name, snappedf(late, 0.001))
	if played < 0.0:
		return # The clock ran out: _clock_time() failed it.
	var expected := _model_position(stream, from, played)
	if expected < 0.0:
		_log(name, got)
		if timing_checks:
			failures.push_back("%s (timer %.3f s late: the %.1f s stream had ended)" % [name, late, stream.get_length()])
		return
	var distance := absf(got - expected)
	var wav := stream as AudioStreamWAV
	var span := 0.0
	if wav and (wav.loop_mode == AudioStreamWAV.LOOP_FORWARD or wav.loop_mode == AudioStreamWAV.LOOP_BACKWARD):
		span = (wav.loop_end - wav.loop_begin) / float(wav.mix_rate)
	elif not wav and stream.get("loop"):
		span = stream.get_length() - float(stream.get("loop_offset"))
	if span > 0.0:
		distance = minf(distance, absf(span - distance))
	_log(name, snappedf(got, 0.001))
	_log("%s_error" % name, snappedf(distance, 0.001)) # Against the model; the check allows `tolerance`.
	if timing_checks and distance > tolerance:
		failures.push_back("%s (%.3f, expected %.3f after %.3f s of stream time)" % [name, got, expected, played])


# Plays `stream` once from each of `starts` at the same time, waits `seconds`, and checks every position against the
# loop model at the time that actually passed on the audio clock. Clock and positions are read together, after the
# wait. The first start is checked as `name`, the others as `<name>_from_<from>`.
#
# A late timer picks the phase of the loop it reads, and one read can land where a broken mapping looks right (a
# ping-pong read on its way forward cannot see a broken return; a clamp instead of a wrap looks right just before the
# loop end). So the loops start several copies spread across the loop's period: whatever the lateness, one of them
# reads deep in each phase.
func _position_after(name: String, stream: AudioStream, seconds: float, pitch := 1.0, starts := [0.0], type := AudioServer.PLAYBACK_TYPE_DEFAULT, tolerance := POSITION_TOLERANCE) -> void:
	_prepare(clock_stream, type)
	_prepare(stream, type)
	var clock := _clock(type)
	var players: Array[AudioStreamPlayer] = []
	for _start: float in starts:
		players.push_back(_player(stream, pitch, &"Master", type))
	clock.play()
	for i in starts.size():
		players[i].play(starts[i])
	# Each play() does its own work before its sound starts (an Ogg or MP3 playback sets up a decoder), so a sound can
	# start some milliseconds of audio clock after the clock did: tens of them on a starved runner. Read right away,
	# the clock says how long ago it started and each sound how far it moved since it started; the difference is that
	# sound's head start to take off. It is bounded by the clock's own reading, so it never absorbs a wrong start.
	var started_at := clock.get_playback_position()
	var behind: Array[float] = []
	for i in starts.size():
		var moved := absf(players[i].get_playback_position() - starts[i]) / pitch
		behind.push_back(started_at - clampf(moved, 0.0, started_at))
	var start := Time.get_ticks_usec()
	await _wait(seconds)
	var elapsed := _clock_time(clock, name)
	var positions: Array[float] = []
	for p in players:
		positions.push_back(p.get_playback_position())
	var late := (Time.get_ticks_usec() - start) / 1000000.0 - seconds
	clock.queue_free()
	for p in players:
		p.queue_free()
	for i in starts.size():
		var check := name if i == 0 else "%s_from_%.2f" % [name, starts[i]]
		_check_position(check, stream, positions[i], starts[i], (elapsed - behind[i]) * pitch if elapsed >= 0.0 else -1.0, late, tolerance)


func _finish_time(stream: AudioStream, pitch := 1.0, type := AudioServer.PLAYBACK_TYPE_DEFAULT) -> float:
	var p := _player(stream, pitch, &"Master", type)
	var start := Time.get_ticks_usec()
	p.play()
	var at := await _finished(p, "finish_time")
	var elapsed := (at - start) / 1000000.0 if at else -1.0
	p.queue_free()
	return snappedf(elapsed, 0.001)


# A browser keeps audio suspended until the page gets a user gesture; nothing below means anything before.
func _wait_for_audio_clock() -> bool:
	var probe := _player(_wav(1.0, AudioStreamWAV.LOOP_FORWARD, 0.0, 1.0))
	probe.volume_db = -80.0
	probe.play()
	var deadline := Time.get_ticks_msec() + 30000
	while probe.get_playback_position() < 0.05 and Time.get_ticks_msec() < deadline:
		await _wait(0.1)
	var running := probe.get_playback_position() >= 0.05
	probe.queue_free()
	return running


func _bus_layout() -> void:
	# A layout whose bus 1 sends to bus 2, which only exists further down the list.
	var layout := AudioBusLayout.new()
	layout.set("bus/0/name", "Master")
	layout.set("bus/0/volume_db", 0.0)
	layout.set("bus/1/name", "Sfx")
	layout.set("bus/1/send", "Group")
	layout.set("bus/1/volume_db", -3.0)
	layout.set("bus/2/name", "Group")
	layout.set("bus/2/send", "Master")
	layout.set("bus/2/volume_db", -3.0)
	layout.set("bus/3/name", "Capture")
	layout.set("bus/3/send", "Master")
	var capture_effect := AudioEffectCapture.new()
	capture_effect.buffer_length = 0.5
	layout.set("bus/3/effect/0/effect", capture_effect)
	layout.set("bus/3/effect/0/enabled", true)
	layout.set("bus/4/name", "Fx")
	layout.set("bus/4/send", "Master")
	layout.set("bus/4/effect/0/effect", AudioEffectReverb.new())
	layout.set("bus/4/effect/0/enabled", true)
	# Where a reverb test's sound plays, so that the Capture bus hears only the reverb sent to it (_reverb_send_and_bus()).
	layout.set("bus/5/name", "Dry")
	layout.set("bus/5/send", "Master")
	layout.set("bus/5/volume_db", 0.0)
	AudioServer.set_bus_layout(layout)
	_check("bus_count", AudioServer.bus_count == 6)
	_check("sfx_keeps_its_send_to_a_later_bus", AudioServer.get_bus_send(AudioServer.get_bus_index(&"Sfx")) == &"Group")


func _sample_playback() -> void:
	var plain := _wav(0.4)
	var looped := _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.1, 0.3)
	var pingpong := _wav(0.4, AudioStreamWAV.LOOP_PINGPONG, 0.1, 0.3)
	var backward := _wav(0.4, AudioStreamWAV.LOOP_BACKWARD, 0.1, 0.3)

	_check_finish("finish_pitch_1", await _finish_time(plain), 0.4)
	_check_finish("finish_pitch_2", await _finish_time(plain, 2.0), 0.2)
	# Non-looping positions play LONG_SOUND, so that a late timer still reads them before the end.
	var long := _wav(LONG_SOUND)
	await _position_after("position_plain_0.25", long, 0.25)
	await _position_after("position_seek_0.2_plus_0.1", long, 0.1, 1.0, [0.2])
	# Loops between 0.1 and 0.3 s. The nominal waits cross the loop end (ping-pong: and turn back); a late timer only
	# adds turns, which the model follows. Starts half a loop apart (forward, backward) and a quarter of a ping-pong
	# cycle apart: one copy is always at least 0.05 s from a wrap, and one 0.05-0.15 s into the return.
	await _position_after("position_forward_0.45", looped, 0.45, 1.0, [0.0, 0.1])
	await _position_after("position_forward_pitch_2_0.3", looped, 0.3, 2.0, [0.0, 0.1])
	await _position_after("position_pingpong_0.45", pingpong, 0.45, 1.0, [0.0, 0.1, 0.2, 0.3])
	await _position_after("position_backward_seek_0.25_plus_0.1", backward, 0.1, 1.0, [0.25, 0.15])

	# seek() while playing: from the seek, the position runs on with the clock.
	_prepare(clock_stream)
	_prepare(long)
	var clock := _clock()
	var p := _player(long)
	clock.play()
	p.play()
	await _wait(0.05)
	p.seek(0.3)
	var at_seek := _clock_time(clock, "seek_0.3_plus_0.05")
	var t0 := Time.get_ticks_usec()
	await _wait(0.05)
	var now := _clock_time(clock, "seek_0.3_plus_0.05")
	var pos := p.get_playback_position()
	var late := (Time.get_ticks_usec() - t0) / 1000000.0 - 0.05
	_check_position("seek_0.3_plus_0.05", long, pos, 0.3, now - at_seek if at_seek >= 0.0 and now >= 0.0 else -1.0, late)
	clock.queue_free()
	p.queue_free()

	# A pitch change mid-play: stream time is the clock up to the change at pitch 1, plus the clock after it at pitch 2.
	clock = _clock()
	p = _player(long)
	clock.play()
	p.play()
	t0 = Time.get_ticks_usec()
	await _wait(0.1)
	late = (Time.get_ticks_usec() - t0) / 1000000.0 - 0.1
	p.pitch_scale = 2.0
	var at_change := _clock_time(clock, "pitch_change_mid_play")
	t0 = Time.get_ticks_usec()
	await _wait(0.05)
	now = _clock_time(clock, "pitch_change_mid_play")
	pos = p.get_playback_position()
	late += (Time.get_ticks_usec() - t0) / 1000000.0 - 0.05
	_check_position("pitch_change_mid_play", long, pos, 0.0, at_change + (now - at_change) * 2.0 if at_change >= 0.0 and now >= 0.0 else -1.0, late)
	clock.queue_free()
	p.queue_free()

	# Pause holds the position. Not on a loop: a runner's late timers carried the resumed position past the loop
	# end and back below where it was paused, which failed resumes_playing on audio that had resumed.
	p = _player(long)
	p.play()
	await _wait(0.15)
	p.stream_paused = true
	var held := p.get_playback_position()
	await _wait(0.2)
	_check("pause_holds", absf(p.get_playback_position() - held) < 0.03)
	p.stream_paused = false
	await _wait(0.1)
	_check("resumes_playing", p.playing and p.get_playback_position() > held)
	p.stop()
	_check("stopped", not p.playing)
	p.queue_free()

	# Several voices of one player.
	p = _player(plain)
	p.max_polyphony = 3
	p.play()
	await _wait(0.05)
	p.play()
	await _wait(0.05)
	p.play()
	_check("polyphony_playing", p.playing)
	await _finished(p, "polyphony")
	# The last voice started 0.1 s after the first and ends up to one mix block later still: the Dummy driver mixes
	# 4096 frames (93 ms) at a time on its own clock, so a fixed 0.15 s wait passed or failed on where the plays fell
	# in that block, which moved with startup timing (the 4.8 rc sync flipped it, task 163).
	var deadline := Time.get_ticks_msec() + 500
	while p.playing and Time.get_ticks_msec() < deadline:
		await get_tree().process_frame
	_check("polyphony_all_finished", not p.playing)
	p.queue_free()


func _compressed_samples() -> void:
	# Ogg Vorbis and MP3 at 44.1 kHz, looping back to loop_offset at their end.
	for path: String in ["res://tone.ogg", "res://tone.mp3"]:
		var stream: AudioStream = load(path)
		var kind := path.get_extension()
		stream.set("loop", true)
		stream.set("loop_offset", 0.1)
		var length := stream.get_length()
		_check("%s_length" % kind, absf(length - 0.5) < 0.002)
		# Loops from the end back to 0.1 s: starts half that loop apart.
		await _position_after("%s_loop_position" % kind, stream, length + 0.1, 1.0, [0.0, 0.1 + (length - 0.1) / 2.0])
		stream.set("loop", false)
		_check_finish("%s_finish" % kind, await _finish_time(stream), length)
		_check_decoded_seeks(kind, stream)
		_check_decoded_loop_end(kind, stream)
		await _leave_loop(kind, stream)


# loop_end: 0.1 s to 0.3005 s loops and the rest is an ending. The loop is not a whole number of the tone's periods, so
# decoding from the wrong place shows, and the join clicks unless it is faded.
func _check_decoded_loop_end(kind: String, stream: AudioStream) -> void:
	var rate := AudioServer.get_mix_rate()
	var straight := _decode(stream, 0.0, stream.get_length())
	stream.set("loop_end", 0.3005)
	_check("%s_loop_end_off" % kind, _matches(_decode(stream, 0.25, 0.2), straight, roundi(0.25 * rate), "%s_loop_end_off" % kind))
	stream.set("loop", true)
	var looped := _decode(stream, 0.0, 0.65)
	var second := looped.slice(roundi(0.32 * rate), roundi(0.49 * rate))
	_check("%s_loop_end_pass_2" % kind, _matches(second, straight, roundi(0.1195 * rate), "%s_loop_end_pass_2" % kind))
	var third := looped.slice(roundi(0.52 * rate), roundi(0.64 * rate))
	_check("%s_loop_end_pass_3" % kind, _matches(third, straight, roundi(0.119 * rate), "%s_loop_end_pass_3" % kind))
	_check("%s_loop_end_ending" % kind, _matches(_decode(stream, 0.35, 0.1), straight, roundi(0.35 * rate), "%s_loop_end_ending" % kind))
	var own := _roughness(straight, roundi(0.25 * rate), roundi(0.29 * rate))
	var join := _roughness(looped, roundi(0.295 * rate), roundi(0.31 * rate))
	# The control: the same join cut hard. A linear fade has a corner at each end, worth about the tone's own curvature.
	var cut := straight.slice(0, roundi(0.3005 * rate))
	cut.append_array(straight.slice(roundi(0.1 * rate), roundi(0.12 * rate)))
	var hard := _roughness(cut, roundi(0.295 * rate), roundi(0.31 * rate))
	_log("%s_loop_end_join" % kind, snappedf(join / own, 0.01))
	_log("%s_loop_end_join_hard" % kind, snappedf(hard / own, 0.01))
	_check("%s_loop_end_no_click" % kind, hard > own * 20.0 and join < own * 3.0)
	stream.set("loop", false)


# The largest jump of the slope in a stretch: a click stands far above what the tone itself has.
func _roughness(frames: PackedVector2Array, from: int, to: int) -> float:
	var most := 0.0
	for i in range(from, to):
		most = maxf(most, absf(frames[i + 1].x - 2.0 * frames[i].x + frames[i - 1].x))
	return most


# Turning the player's looping parameter off plays on into the ending and finishes; until then it stays in the loop.
func _leave_loop(kind: String, stream: AudioStream) -> void:
	stream.set("loop", true)
	var p := _player(stream)
	p.play()
	await _wait(0.8)
	_check("%s_loop_end_stays" % kind, p.playing and p.get_playback_position() < 0.33)
	p.set("parameters/looping", false)
	var left := Time.get_ticks_msec()
	while p.playing and Time.get_ticks_msec() < left + 3000:
		await get_tree().process_frame
	_check("%s_loop_end_leaves" % kind, not p.playing and Time.get_ticks_msec() - left > 150)
	p.queue_free()
	stream.set("loop", false)
	stream.set("loop_end", 0.0)


# What a seek decodes, not just where it says it is: get_playback_position() counts frames from the seek target, so a
# seek that lands in the wrong place in the audio reads right until the next end of the stream. A start at 0.3 s and the
# loop back to loop_offset must decode what a straight decode has there. MP3 seeks once landed one encoder delay late
# (49 ms in tone.mp3, task 164). No audio clock involved, so this runs headless too.
func _check_decoded_seeks(kind: String, stream: AudioStream) -> void:
	var rate := AudioServer.get_mix_rate()
	var length := stream.get_length()
	var offset: float = stream.get("loop_offset")
	var straight := _decode(stream, 0.0, length)
	var from_start := _decode(stream, 0.3, 0.1)
	_check("%s_seek_decodes" % kind, _matches(from_start, straight, roundi(0.3 * rate), "%s_seek" % kind))
	stream.set("loop", true)
	var looped := _decode(stream, 0.0, length + 0.15)
	stream.set("loop", false)
	# Past the loop point by 0.05 s, so the stretch compared is all after it whatever the resampler's lead.
	var after_loop := looped.slice(roundi((length + 0.05) * rate), roundi((length + 0.15) * rate))
	_check("%s_loop_decodes" % kind, _matches(after_loop, straight, roundi((offset + 0.05) * rate), "%s_loop" % kind))


func _decode(stream: AudioStream, from: float, seconds: float) -> PackedVector2Array:
	var playback := stream.instantiate_playback()
	playback.start(from)
	return playback.mix_audio(1.0, roundi(seconds * AudioServer.get_mix_rate()))


# Whether `part` is `whole` from frame `at`, give or take 4 frames (the resampler's phase). A 660 Hz tone a few
# milliseconds out of place differs by about its own level.
func _matches(part: PackedVector2Array, whole: PackedVector2Array, at: int, name: String) -> bool:
	var best := INF
	var level := 0.0
	for v in part:
		level += v.x * v.x
	for lag in range(-4, 5):
		var diff := 0.0
		for i in part.size():
			var j := at + lag + i
			if j < 0 or j >= whole.size():
				diff = INF
				break
			diff += (part[i].x - whole[j].x) ** 2
		best = minf(best, diff)
	var relative := sqrt(best / maxf(level, 1e-12))
	_log("%s_decode_error" % name, snappedf(relative, 0.001))
	return relative < 0.1


func _bus_edits() -> void:
	# A bus that sends to a later one, and runtime bus edits while a sample plays on it.
	var looped := _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.1, 0.3)
	var on_bus := _player(looped, 1.0, &"Sfx")
	on_bus.play()
	await _wait(0.1)
	AudioServer.add_bus(1)
	AudioServer.move_bus(1, 3)
	AudioServer.set_bus_solo(AudioServer.get_bus_index(&"Sfx"), true)
	AudioServer.set_bus_mute(AudioServer.get_bus_index(&"Group"), true)
	AudioServer.set_bus_volume_db(AudioServer.get_bus_index(&"Sfx"), -6.0)
	await _wait(0.1)
	AudioServer.set_bus_solo(AudioServer.get_bus_index(&"Sfx"), false)
	AudioServer.set_bus_mute(AudioServer.get_bus_index(&"Group"), false)
	_check("bus_edits_still_playing", on_bus.playing)
	on_bus.queue_free()
	AudioServer.remove_bus(AudioServer.get_bus_index(&"New Bus"))
	_check("bus_removed", AudioServer.get_bus_index(&"New Bus") == -1)


func _spatial_and_polyphonic() -> void:
	var looped := _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.1, 0.3)
	var plain := _wav(0.4)

	# 3D: moving player, attenuation filter, doppler pitch.
	var p3d := AudioStreamPlayer3D.new()
	p3d.stream = looped
	p3d.attenuation_filter_cutoff_hz = 2000.0
	p3d.doppler_tracking = AudioStreamPlayer3D.DOPPLER_TRACKING_PHYSICS_STEP
	add_child(p3d)
	p3d.position = Vector3(0, 0, -5)
	p3d.play()
	for i in 20:
		p3d.position.x = sin(i * 0.3) * 10.0
		await get_tree().physics_frame
	_check("player_3d_playing", p3d.playing)
	p3d.queue_free()

	# 2D, panned across the screen.
	var p2d := AudioStreamPlayer2D.new()
	p2d.stream = plain
	add_child(p2d)
	var start := Time.get_ticks_usec()
	p2d.play()
	_check("player_2d_playing", p2d.playing)
	# How long it played, rather than whether it still plays after a wait: a runner's frame can outlast the sound.
	var at := await _finished(p2d, "player_2d")
	_check_finish("player_2d_finish", snappedf((at - start) / 1000000.0 if at else -1.0, 0.001), 0.4)
	_check("player_2d_finished", not p2d.playing)
	p2d.queue_free()

	# Polyphonic, sample or stream as the platform default decides.
	var poly := AudioStreamPolyphonic.new()
	var pp := _player(poly)
	pp.play()
	var playback := pp.get_stream_playback() as AudioStreamPlaybackPolyphonic
	start = Time.get_ticks_usec()
	var id := playback.play_stream(plain, 0.0, 0.0, 2.0)
	_check("polyphonic_playing", playback.is_stream_playing(id))
	# Pitch 2 ends the 0.4 s sound after 0.2 s: timed per frame, not sampled after a wait a late timer can overrun.
	var deadline := Time.get_ticks_msec() + 5000
	finish_frame_slack = 0.0
	var frame_start := Time.get_ticks_usec()
	while playback.is_stream_playing(id) and Time.get_ticks_msec() < deadline:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		finish_frame_slack = maxf(finish_frame_slack, (now - frame_start) / 1000000.0)
		frame_start = now
	_check("polyphonic_pitch_2_done", not playback.is_stream_playing(id))
	_check_finish("polyphonic_pitch_2_finish", snappedf((Time.get_ticks_usec() - start) / 1000000.0, 0.001), 0.2)
	pp.queue_free()


# HRTF panning of 3D sounds: the switch, the quality levels and the per-player opt-out, with a sound circling the
# listener. What it sounds like is compared natively against the web worklet by run_tests.mjs; here the engine's
# own paths run (AudioServer's voice natively, the AudioWorklet on the web) and must not warn or error.
func _hrtf() -> void:
	_check("hrtf_supported", AudioServer.is_hrtf_supported())
	_check("hrtf_off_by_default", not AudioServer.is_hrtf_enabled())
	var camera := Camera3D.new()
	add_child(camera)
	camera.make_current()
	var player := AudioStreamPlayer3D.new()
	player.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
	add_child(player)
	player.position = Vector3(-3, 0, 0)
	player.play()
	await get_tree().physics_frame
	AudioServer.hrtf_enabled = true
	_check("hrtf_enabled", AudioServer.hrtf_enabled)
	_check("hrtf_active", AudioServer.is_hrtf_active() == (AudioServer.get_speaker_mode() == AudioServer.SPEAKER_MODE_STEREO))
	for quality in [AudioServer.HRTF_QUALITY_HIGH, AudioServer.HRTF_QUALITY_LOW, AudioServer.HRTF_QUALITY_MEDIUM]:
		AudioServer.hrtf_quality = quality
		_check("hrtf_quality_%d" % quality, AudioServer.hrtf_quality == quality)
		for i in 24:
			player.position = Vector3(sin(i * 0.4) * 4.0, sin(i * 0.2), cos(i * 0.4) * 4.0)
			await get_tree().physics_frame
		_check("hrtf_playing_quality_%d" % quality, player.playing)
	player.use_hrtf = false
	_check("hrtf_player_opt_out", not player.use_hrtf)
	await _wait(0.1)
	player.use_hrtf = true
	AudioServer.hrtf_enabled = false
	await _wait(0.1)
	_check("hrtf_player_playing_after_switch_off", player.playing)
	player.queue_free()
	camera.queue_free()


# Dynamic occlusion: a wall between a looping 3D sound and the listener. The tracer is the engine's C++ on both
# platforms, so the measured gain and cutoff are the same numbers natively and on the web; what the web adds is the
# BiquadFilterNode and GainNode that apply them (run_tests.mjs compares those with the native filter sample for sample,
# run_e2e.mjs counts the filter nodes the export makes).
func _physics_frames(count: int) -> void:
	for i in count:
		await get_tree().physics_frame


func _occlusion() -> void:
	_check("occlusion_supported", AudioServer.is_occlusion_supported())
	_check("occlusion_off_by_default", not AudioServer.is_occlusion_enabled())
	var camera := Camera3D.new()
	add_child(camera)
	camera.make_current()
	var player := AudioStreamPlayer3D.new()
	player.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
	player.max_distance = 0.0
	add_child(player)
	player.position = Vector3(0, 0, -8)
	player.play()
	var wall := StaticBody3D.new()
	var wall_shape := CollisionShape3D.new()
	wall_shape.shape = BoxShape3D.new()
	wall_shape.shape.size = Vector3(10, 10, 0.2)
	wall.add_child(wall_shape)
	wall.position = Vector3(0, 0, -4)
	add_child(wall)
	await _physics_frames(5)
	_check("occlusion_off_hears_everything", player.get_occlusion_gain() == 1.0)

	AudioServer.occlusion_enabled = true
	_check("occlusion_enabled", AudioServer.occlusion_enabled)
	# These checks are of what comes through the wall alone; _diffraction() has what gets round it.
	_check("diffraction_on_by_default", AudioServer.diffraction_enabled)
	AudioServer.diffraction_enabled = false
	_check("occlusion_active", AudioServer.is_occlusion_active())
	for quality in [AudioServer.OCCLUSION_QUALITY_HIGH, AudioServer.OCCLUSION_QUALITY_LOW, AudioServer.OCCLUSION_QUALITY_MEDIUM]:
		AudioServer.occlusion_quality = quality
		_check("occlusion_quality_%d" % quality, AudioServer.occlusion_quality == quality)
		await _physics_frames(30)
		_check("occlusion_wall_quieter_quality_%d" % quality, player.get_occlusion_gain() < 0.5)
		_check("occlusion_wall_duller_quality_%d" % quality, player.get_occlusion_cutoff_frequency() < 4000.0)
		_check("occlusion_playing_quality_%d" % quality, player.playing)
	AudioServer.occlusion_quality = AudioServer.OCCLUSION_QUALITY_HIGH
	await _physics_frames(60)
	# The default material is 0.3 and 1500 Hz, in sixteenths of an octave and 128ths.
	_log("occlusion_default_gain", snappedf(player.get_occlusion_gain(), 0.01))
	_log("occlusion_default_cutoff", snappedf(player.get_occlusion_cutoff_frequency(), 1.0))
	_check("occlusion_default_material_gain", absf(player.get_occlusion_gain() - 0.3) < 0.02)
	_check("occlusion_default_material_cutoff", absf(player.get_occlusion_cutoff_frequency() - 1500.0) < 100.0)
	var stats := AudioServer.get_occlusion_stats()
	_check("occlusion_stats_count_rays", stats["rays"] > 0 and stats["sources"] > 0)

	# What the tracer costs with 32 more sounds behind the wall, at each quality (reported, not checked: it depends on
	# the machine). On the web it runs on the main thread of a threadless export.
	var crowd := []
	for i in 32:
		var extra := AudioStreamPlayer3D.new()
		extra.stream = player.stream
		add_child(extra)
		extra.position = Vector3(-8 + i * 0.5, 0, -8 - (i % 4))
		extra.play()
		crowd.push_back(extra)
	for quality in [AudioServer.OCCLUSION_QUALITY_LOW, AudioServer.OCCLUSION_QUALITY_MEDIUM, AudioServer.OCCLUSION_QUALITY_HIGH]:
		AudioServer.occlusion_quality = quality
		await _physics_frames(30)
		var usec := 0
		var rays := 0
		for i in 60:
			await get_tree().physics_frame
			var frame_stats := AudioServer.get_occlusion_stats()
			usec += frame_stats["usec"]
			rays += frame_stats["rays"]
		_log("occlusion_cost_33_sources_quality_%d_usec_a_frame" % quality, snappedf(usec / 60.0, 0.1))
		_log("occlusion_cost_33_sources_quality_%d_rays_a_frame" % quality, snappedf(rays / 60.0, 0.1))
	_check("occlusion_crowd_muffled", crowd[0].get_occlusion_gain() < 0.5)
	for extra in crowd:
		extra.queue_free()
	AudioServer.occlusion_quality = AudioServer.OCCLUSION_QUALITY_HIGH
	await _physics_frames(5)

	# A material on the physics layer the wall is on.
	var glass := AcousticMaterial.new()
	glass.transmission = 0.8
	glass.cutoff_frequency = 6000.0
	AudioServer.set_occlusion_layer_material(1, glass)
	_check("occlusion_layer_material_set", AudioServer.get_occlusion_layer_material(1) == glass)
	await _physics_frames(90)
	_log("occlusion_layer_gain", snappedf(player.get_occlusion_gain(), 0.01))
	_check("occlusion_layer_material_gain", absf(player.get_occlusion_gain() - 0.8) < 0.02)
	_check("occlusion_layer_material_cutoff", absf(player.get_occlusion_cutoff_frequency() - 6000.0) < 400.0)

	# AcousticSurface3D overrides the table for its collider.
	var vault := AcousticMaterial.new()
	vault.transmission = 0.05
	vault.cutoff_frequency = 400.0
	var surface := AcousticSurface3D.new()
	surface.material = vault
	wall.add_child(surface)
	await _physics_frames(90)
	_check("occlusion_surface_override_gain", absf(player.get_occlusion_gain() - 0.05) < 0.02)
	_check("occlusion_surface_override_cutoff", absf(player.get_occlusion_cutoff_frequency() - 400.0) < 40.0)
	AudioServer.set_occlusion_layer_material(1, null)

	# The per-player opt-out.
	player.use_occlusion = false
	_check("occlusion_player_opt_out", not player.use_occlusion)
	await _physics_frames(10)
	_check("occlusion_opt_out_hears_everything", player.get_occlusion_gain() == 1.0)
	player.use_occlusion = true

	# The wall goes: the sound is whole again.
	wall.queue_free()
	await _physics_frames(240)
	_check("occlusion_wall_gone_gain_back", player.get_occlusion_gain() > 0.95)
	_check("occlusion_wall_gone_cutoff_open", player.get_occlusion_cutoff_frequency() > 15000.0)

	AudioServer.occlusion_enabled = false
	await _physics_frames(10)
	_check("occlusion_player_playing_after_switch_off", player.playing)
	_check("occlusion_switched_off_hears_everything", player.get_occlusion_gain() == 1.0)
	player.queue_free()
	camera.queue_free()


# Diffraction: a sound to the left in a hall, heard from a porch through a doorway to the right. The search is the engine's
# C++ on both platforms; what it finds is applied as occlusion's gain and low-pass and as the direction the sound is panned
# from, which must reach the output of a Stream playback and, on the web, of a Sample playback alike.
func _diffraction() -> void:
	var camera := Camera3D.new()
	add_child(camera)
	camera.position = Vector3(0, 1.6, 0)
	camera.make_current()
	var walls := []
	for box: Array in [
			[Vector3(-8, -0.3, -8), Vector3(8, 0, 4)],
			[Vector3(-8, 0, -1.3), Vector3(1.4, 3, -1)],
			[Vector3(2.6, 0, -1.3), Vector3(8, 3, -1)],
			[Vector3(1.4, 2.1, -1.3), Vector3(2.6, 3, -1)],
			[Vector3(-8, 3, -8), Vector3(8, 3.3, 4)],
			[Vector3(-8.3, 0, -8), Vector3(-7.9, 3, 4)],
			[Vector3(7.9, 0, -8), Vector3(8.3, 3, 4)]]:
		var body := StaticBody3D.new()
		var shape := CollisionShape3D.new()
		shape.shape = BoxShape3D.new()
		shape.shape.size = box[1] - box[0]
		body.add_child(shape)
		body.position = (box[0] + box[1]) * 0.5
		add_child(body)
		walls.push_back(body)
	var solid := AcousticMaterial.new()
	solid.transmission = 0.03
	solid.cutoff_frequency = 500.0
	AudioServer.occlusion_default_material = solid
	AudioServer.occlusion_enabled = true

	# A Sample's level is read from the page, by the tap run_e2e.mjs puts there. The scene smoketest has none.
	var types := [AudioServer.PLAYBACK_TYPE_STREAM]
	if OS.has_feature("web") and JavaScriptBridge.eval("typeof window.godotAudioTap") == "object":
		types.push_back(AudioServer.PLAYBACK_TYPE_SAMPLE)
	var gains := []
	for type: int in types:
		var kind := "sample" if type == AudioServer.PLAYBACK_TYPE_SAMPLE else "stream"
		var player := AudioStreamPlayer3D.new()
		player.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
		player.max_distance = 0.0
		player.unit_size = 10.0
		player.attenuation_filter_db = 0.0
		player.playback_type = type
		player.bus = &"Master" if type == AudioServer.PLAYBACK_TYPE_SAMPLE else &"Capture"
		add_child(player)
		player.position = Vector3(-1, 1.2, -4)
		AudioServer.diffraction_enabled = false
		player.play()
		var off := await _ear_levels(type)
		_check("diffraction_off_is_the_wall_alone_" + kind, player.get_diffraction_direction() == Vector3() and absf(player.get_occlusion_gain() - 0.03) < 0.01)
		AudioServer.diffraction_enabled = true
		var on := await _ear_levels(type)
		_log("diffraction_%s_ears" % kind, "off %f %f on %f %f" % [off.x, off.y, on.x, on.y])
		_check("diffraction_louder_" + kind, on.length() > off.length() * 2.0)
		_check("diffraction_from_the_door_" + kind, player.get_diffraction_direction().x > 0.5 and on.y > on.x and off.x > off.y)
		gains.push_back(on.length() / maxf(off.length(), 1e-9))
		player.queue_free()
		await _physics_frames(10)
	if gains.size() > 1:
		_log("diffraction_rise", "stream %f sample %f" % [gains[0], gains[1]])
		_check("diffraction_sample_matches_stream", absf(gains[1] / gains[0] - 1.0) < 0.2)

	for body: Node in walls:
		body.queue_free()
	AudioServer.occlusion_default_material = null
	AudioServer.occlusion_enabled = false
	camera.queue_free()


# The level in the left and the right ear once a change has settled, over three loops of the 0.4 s sound.
func _ear_levels(type: int) -> Vector2:
	await get_tree().create_timer(1.0).timeout
	var sum := Vector2.ZERO
	if type == AudioServer.PLAYBACK_TYPE_SAMPLE:
		for i in 3:
			var both: PackedStringArray = str(JavaScriptBridge.eval("window.godotAudioTap.ears()")).split(" ")
			sum += Vector2(pow(both[0].to_float(), 2), pow(both[1].to_float(), 2))
			await get_tree().create_timer(0.75).timeout
		return Vector2(sqrt(sum.x / 3.0), sqrt(sum.y / 3.0))
	var capture := AudioServer.get_bus_effect(AudioServer.get_bus_index(&"Capture"), 0) as AudioEffectCapture
	capture.clear_buffer()
	var wanted := int(1.2 * AudioServer.get_mix_rate())
	var count := 0
	var deadline := Time.get_ticks_msec() + 20000
	while count < wanted and Time.get_ticks_msec() < deadline:
		await get_tree().physics_frame
		for f in capture.get_buffer(capture.get_frames_available()):
			sum += f * f
			count += 1
	return Vector2(sqrt(sum.x / maxf(count, 1)), sqrt(sum.y / maxf(count, 1)))


# Path-traced reverb: a looping 3D sound in a closed room, then in the open. The tracer and the estimate are the engine's C++
# on both platforms, so the impulse response is the same numbers natively and on the web; what the web adds is the send
# and the ConvolverNodes (run_tests.mjs compares those with the native convolver sample for sample, run_e2e.mjs counts the
# convolvers the export makes). A native run has Stream playback, which convolves in AudioServer.
func _reverb() -> void:
	_check("reverb_supported", AudioServer.is_reverb_supported())
	_check("reverb_off_by_default", not AudioServer.is_reverb_enabled())
	var camera := Camera3D.new()
	add_child(camera)
	camera.make_current()
	var player := AudioStreamPlayer3D.new()
	player.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
	player.max_distance = 0.0
	add_child(player)
	player.position = Vector3(0, 1.4, -3)
	player.play()
	# A room of 5 x 3 x 8 metres, with thin walls.
	var walls := Node3D.new()
	add_child(walls)
	for slab in [
		[Vector3(0, -0.25, 0), Vector3(6, 0.5, 9)], [Vector3(0, 3.25, 0), Vector3(6, 0.5, 9)],
		[Vector3(-2.75, 1.5, 0), Vector3(0.5, 3, 9)], [Vector3(2.75, 1.5, 0), Vector3(0.5, 3, 9)],
		[Vector3(0, 1.5, -4.25), Vector3(5, 3, 0.5)], [Vector3(0, 1.5, 4.25), Vector3(5, 3, 0.5)]]:
		var body := StaticBody3D.new()
		var shape := CollisionShape3D.new()
		shape.shape = BoxShape3D.new()
		shape.shape.size = slab[1]
		body.add_child(shape)
		body.position = slab[0]
		walls.add_child(body)
	camera.position = Vector3(0, 1.6, 2.5)
	await _physics_frames(5)
	_check("reverb_off_no_impulse", AudioServer.get_reverb_impulse().is_empty())

	AudioServer.reverb_enabled = true
	_check("reverb_enabled", AudioServer.reverb_enabled)
	_check("reverb_active", AudioServer.is_reverb_active())
	for quality in [AudioServer.REVERB_QUALITY_LOW, AudioServer.REVERB_QUALITY_MEDIUM, AudioServer.REVERB_QUALITY_HIGH]:
		AudioServer.reverb_quality = quality
		_check("reverb_quality_%d" % quality, AudioServer.reverb_quality == quality)
		await _physics_frames(240)
		var stats := AudioServer.get_reverb_stats()
		var impulse := AudioServer.get_reverb_impulse()
		_log("reverb_quality_%d_impulse_seconds" % quality, snappedf(stats["impulse_seconds"], 0.01))
		_log("reverb_quality_%d_rays" % quality, stats["rays"])
		_log("reverb_quality_%d_usec_over_the_update" % quality, stats["usec"])
		_check("reverb_found_the_room_quality_%d" % quality, not impulse.is_empty() and stats["impulses"] >= 1 and stats["rays"] > 0)
		_check("reverb_closed_room_rings_quality_%d" % quality, stats["impulse_seconds"] > 0.15 and stats["impulse_seconds"] < 3.6)
		_check("reverb_playing_quality_%d" % quality, player.playing)
	var closed_seconds: float = AudioServer.get_reverb_stats()["impulse_seconds"]
	await _reverb_send_and_bus(player)

	# An opt-out player sends nothing, and still plays.
	player.use_reverb = false
	_check("reverb_player_opt_out", not player.use_reverb)
	await _physics_frames(10)
	_check("reverb_opt_out_playing", player.playing)
	player.use_reverb = true

	# The room goes and the listener stands on open ground: the next impulse response is short.
	walls.queue_free()
	var floor_body := StaticBody3D.new()
	var floor_shape := CollisionShape3D.new()
	floor_shape.shape = BoxShape3D.new()
	floor_shape.shape.size = Vector3(200, 1, 200)
	floor_body.add_child(floor_shape)
	floor_body.position = Vector3(0, -0.5, 0)
	add_child(floor_body)
	await _physics_frames(420)
	var open_seconds: float = AudioServer.get_reverb_stats()["impulse_seconds"]
	_log("reverb_open_ground_seconds", snappedf(open_seconds, 0.01))
	_check("reverb_open_ground_shorter", open_seconds < closed_seconds * 0.6 and open_seconds < 0.5)
	floor_body.queue_free()

	AudioServer.reverb_enabled = false
	await _physics_frames(10)
	_check("reverb_player_playing_after_switch_off", player.playing)
	player.queue_free()
	camera.queue_free()


# Per-room reverb: the listener is in a closet and a sound plays in a hall of its own that cannot be seen from it. The
# tracer puts that sound in a zone of its own with an impulse response traced from the hall (longer than the closet's), a
# sound in the closet stays with the listener, and AudioServer.reverb_per_room = false puts everything in the listener's
# room as before. (The send and the convolvers of each zone are compared with the engine's convolver by run_tests.mjs.)
func _reverb_rooms() -> void:
	_check("reverb_per_room_default_on", AudioServer.reverb_per_room)
	var holder := Node3D.new()
	add_child(holder)
	# A room of this inner size with its floor at y = 0 and its middle at the given x, in thin slabs.
	var build_room := func(x: float, inner: Vector3) -> void:
		for slab in [
			[Vector3(x, -0.25, 0), Vector3(inner.x + 1, 0.5, inner.z + 1)], [Vector3(x, inner.y + 0.25, 0), Vector3(inner.x + 1, 0.5, inner.z + 1)],
			[Vector3(x - inner.x / 2 - 0.25, inner.y / 2, 0), Vector3(0.5, inner.y, inner.z + 1)], [Vector3(x + inner.x / 2 + 0.25, inner.y / 2, 0), Vector3(0.5, inner.y, inner.z + 1)],
			[Vector3(x, inner.y / 2, -inner.z / 2 - 0.25), Vector3(inner.x, inner.y, 0.5)], [Vector3(x, inner.y / 2, inner.z / 2 + 0.25), Vector3(inner.x, inner.y, 0.5)]]:
			var body := StaticBody3D.new()
			var shape := CollisionShape3D.new()
			shape.shape = BoxShape3D.new()
			shape.shape.size = slab[1]
			body.add_child(shape)
			body.position = slab[0]
			holder.add_child(body)
	build_room.call(0.0, Vector3(4, 2.6, 4))
	build_room.call(30.0, Vector3(16, 8, 16))
	var camera := Camera3D.new()
	add_child(camera)
	camera.make_current()
	camera.position = Vector3(0, 1.6, 0)
	var player := AudioStreamPlayer3D.new()
	player.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
	player.max_distance = 0.0
	add_child(player)
	player.position = Vector3(30, 1.4, 0)
	player.play()
	AudioServer.reverb_enabled = true
	AudioServer.reverb_quality = AudioServer.REVERB_QUALITY_HIGH
	AudioServer.reverb_per_room = true
	await _physics_frames(600)
	var stats := AudioServer.get_reverb_stats()
	_log("reverb_rooms_zone_of_the_sound_in_the_hall", player.get_reverb_zone())
	_log("reverb_rooms_zones_in_the_last_update", stats["zones"])
	_check("reverb_rooms_hall_sound_has_its_own_zone", player.get_reverb_zone() >= 1)
	_check("reverb_rooms_two_zones_traced", stats["zones"] >= 2)
	var closet := AudioServer.get_reverb_impulse(0)
	var hall := AudioServer.get_reverb_impulse(player.get_reverb_zone())
	_check("reverb_rooms_both_impulse_responses_exist", not closet.is_empty() and not hall.is_empty())
	if not closet.is_empty() and not hall.is_empty():
		var closet_seconds: float = (closet["left"] as PackedFloat32Array).size() / float(closet["rate"])
		var hall_seconds: float = (hall["left"] as PackedFloat32Array).size() / float(hall["rate"])
		_log("reverb_rooms_closet_seconds", snappedf(closet_seconds, 0.01))
		_log("reverb_rooms_hall_seconds", snappedf(hall_seconds, 0.01))
		_check("reverb_rooms_the_hall_rings_longer_than_the_closet", hall_seconds > closet_seconds * 1.5)
	_check("reverb_rooms_still_playing", player.playing)
	# What came through the wall rings in the closet too, at what reaches it: 30 m away, a third (inverse distance, unit size 10 m).
	_log("reverb_rooms_listener_send_from_the_hall", snappedf(player.get_reverb_listener_send(), 0.0001))
	_check("reverb_rooms_the_closet_hears_the_hall_sound_at_its_distance", player.get_reverb_zone() >= 1 and player.get_reverb_listener_send() > 0.25 and player.get_reverb_listener_send() < 0.4)

	# Off: every sound uses the listener's room, as before.
	AudioServer.reverb_per_room = false
	await _physics_frames(300)
	_check("reverb_rooms_off_means_the_listeners_room", player.get_reverb_zone() == 0)
	_check("reverb_rooms_off_playing", player.playing)
	AudioServer.reverb_per_room = true

	# The sound walks into the listener's room: it can see the listener, so it is in zone 0.
	player.position = Vector3(1.0, 1.4, 1.0)
	await _physics_frames(300)
	_check("reverb_rooms_a_sound_in_the_listeners_room_is_in_zone_0", player.get_reverb_zone() == 0)
	_check("reverb_rooms_no_listener_send_in_the_listeners_room", player.get_reverb_listener_send() == 0.0)
	player.position = Vector3(30, 1.4, 0)
	await _physics_frames(420)
	_check("reverb_rooms_and_back_out_again", player.get_reverb_zone() >= 1)

	# What it costs with 24 sounds in three rooms (8 in each: the listener's closet, the hall and a third room): the main
	# thread's time spent in the tracer a frame, over 6 seconds, with a room for each (per_room) and without.
	build_room.call(70.0, Vector3(10, 4, 10))
	player.position = Vector3(30, 1.4, 0)
	var crowd: Array[AudioStreamPlayer3D] = []
	for i in 24:
		var voice := AudioStreamPlayer3D.new()
		voice.stream = player.stream
		voice.max_distance = 0.0
		voice.volume_db = -12.0
		add_child(voice)
		var room_x: float = [0.0, 30.0, 70.0][i % 3]
		var spread := 1.0 if i % 3 == 0 else 3.0
		voice.position = Vector3(room_x + spread * (float(i % 7) / 3.0 - 1.0), 1.4, spread * (float(i % 5) / 2.0 - 1.0))
		voice.play()
		crowd.append(voice)
	for quality in [AudioServer.REVERB_QUALITY_LOW, AudioServer.REVERB_QUALITY_MEDIUM, AudioServer.REVERB_QUALITY_HIGH]:
		for per_room in [false, true]:
			AudioServer.reverb_quality = quality
			AudioServer.reverb_per_room = per_room
			await _physics_frames(120)
			var before := AudioServer.get_reverb_stats()
			await _physics_frames(360)
			var after := AudioServer.get_reverb_stats()
			var estimates: int = after["estimates"] - before["estimates"]
			var usec: int = after["total_usec"] - before["total_usec"]
			var label := "reverb_rooms_cost_q%d_%s" % [quality, "per_room" if per_room else "one_room"]
			_log(label + "_ms_a_frame", snappedf(usec / 360.0 / 1000.0, 0.001))
			_log(label + "_estimates_a_second", snappedf(estimates / 6.0, 0.1))
			_log(label + "_zones", after["zones"])
			_log(label + "_assign_usec", after["assign_usec"])
			_log(label + "_rays_in_last_update", after["rays"])
	for voice in crowd:
		voice.queue_free()
	AudioServer.reverb_per_room = true
	await _physics_frames(10)

	# More rooms than zones (Low has one besides the listener's): the loud hall gets it, though a quiet sound in a room like the
	# listener's closet was found first, and the quiet one shares the closet's (the old rule: the first room found got the zone
	# and the hall shared it). The hall's own sound leaves the tree so that the quiet one is the first registered.
	AudioServer.reverb_quality = AudioServer.REVERB_QUALITY_LOW
	remove_child(player)
	build_room.call(-20.0, Vector3(4, 2.6, 4))
	var quiet := AudioStreamPlayer3D.new()
	quiet.stream = player.stream
	quiet.max_distance = 0.0
	quiet.volume_db = -30.0
	add_child(quiet)
	quiet.position = Vector3(-20, 1.4, 0)
	quiet.play()
	var loud := AudioStreamPlayer3D.new()
	loud.stream = player.stream
	loud.max_distance = 0.0
	add_child(loud)
	loud.position = Vector3(30, 1.4, 0)
	loud.play()
	await _physics_frames(420)
	_log("reverb_rooms_shared_quiet_zone", quiet.get_reverb_zone())
	_log("reverb_rooms_shared_loud_zone", loud.get_reverb_zone())
	_check("reverb_rooms_more_rooms_than_zones_the_loud_hall_gets_the_zone", loud.get_reverb_zone() >= 1)
	_check("reverb_rooms_more_rooms_than_zones_the_quiet_closet_shares_the_listeners", quiet.get_reverb_zone() == 0)
	quiet.queue_free()
	loud.queue_free()
	add_child(player)
	player.play()
	AudioServer.reverb_quality = AudioServer.REVERB_QUALITY_HIGH

	# A doorway: a closet whose +x wall has a door into a hall, the listener in the closet and a sound in the hall that it can
	# see through the door. Before, a sound the listener could see was in the listener's room; now the probe finds the hall.
	var slab_at := func(center: Vector3, size: Vector3) -> void:
		var body := StaticBody3D.new()
		var shape := CollisionShape3D.new()
		shape.shape = BoxShape3D.new()
		shape.shape.size = size
		body.add_child(shape)
		body.position = center
		holder.add_child(body)
	# The closet: inner x 148..152, z -2..2, 2.6 high, open to +x. The hall: inner x 152.5..168.5, z -8..8, 8 high, open to -x.
	slab_at.call(Vector3(150, -0.25, 0), Vector3(5, 0.5, 5))
	slab_at.call(Vector3(150, 2.85, 0), Vector3(5, 0.5, 5))
	slab_at.call(Vector3(147.75, 1.3, 0), Vector3(0.5, 2.6, 5))
	slab_at.call(Vector3(150, 1.3, -2.25), Vector3(4, 2.6, 0.5))
	slab_at.call(Vector3(150, 1.3, 2.25), Vector3(4, 2.6, 0.5))
	slab_at.call(Vector3(160.5, -0.25, 0), Vector3(17, 0.5, 17))
	slab_at.call(Vector3(160.5, 8.25, 0), Vector3(17, 0.5, 17))
	slab_at.call(Vector3(168.75, 4, 0), Vector3(0.5, 8, 17))
	slab_at.call(Vector3(160.5, 4, -8.25), Vector3(16, 8, 0.5))
	slab_at.call(Vector3(160.5, 4, 8.25), Vector3(16, 8, 0.5))
	# The wall between, x 152..152.5, with a door |z| < 0.6, y < 2.1.
	slab_at.call(Vector3(152.25, 4, -4.55), Vector3(0.5, 8, 7.9))
	slab_at.call(Vector3(152.25, 4, 4.55), Vector3(0.5, 8, 7.9))
	slab_at.call(Vector3(152.25, 5.05, 0), Vector3(0.5, 5.9, 1.2))
	camera.position = Vector3(149, 1.6, 0)
	player.position = Vector3(158, 1.5, 0)
	await _physics_frames(600)
	var doorway_stats := AudioServer.get_reverb_stats()
	_log("reverb_rooms_doorway_zone", player.get_reverb_zone())
	_log("reverb_rooms_doorway_listener_send", snappedf(player.get_reverb_listener_send(), 0.0001))
	_log("reverb_rooms_doorway_assign_rays", doorway_stats["assign_rays"])
	_check("reverb_rooms_a_sound_seen_through_a_door_rings_in_its_own_room", player.get_reverb_zone() >= 1)
	_check("reverb_rooms_a_sound_seen_through_a_door_reaches_the_listeners_room", player.get_reverb_listener_send() >= 0.17 and player.get_reverb_listener_send() < 0.71)
	var doorway_hall := AudioServer.get_reverb_impulse(player.get_reverb_zone())
	var doorway_closet := AudioServer.get_reverb_impulse(0)
	if not doorway_hall.is_empty() and not doorway_closet.is_empty():
		_log("reverb_rooms_doorway_hall_seconds", snappedf((doorway_hall["left"] as PackedFloat32Array).size() / float(doorway_hall["rate"]), 0.01))
		_log("reverb_rooms_doorway_closet_seconds", snappedf((doorway_closet["left"] as PackedFloat32Array).size() / float(doorway_closet["rate"]), 0.01))
	# The same sound across the closet is in the closet.
	player.position = Vector3(151.3, 1.4, 1.5)
	await _physics_frames(420)
	_check("reverb_rooms_a_sound_across_the_closet_is_in_the_closet", player.get_reverb_zone() == 0)

	# What the probes cost: 24 sounds, 8 across the closet and 16 in the hall (most of them seen through the door), the
	# listener walking up and down the closet so that no probe is kept, as the cost above.
	var doorway_crowd: Array[AudioStreamPlayer3D] = []
	for i in 24:
		var voice := AudioStreamPlayer3D.new()
		voice.stream = player.stream
		voice.max_distance = 0.0
		voice.volume_db = -12.0
		add_child(voice)
		if i < 8:
			voice.position = Vector3(148.4 + 0.45 * i, 1.4, -1.6 if i % 2 == 0 else 1.6)
		else:
			voice.position = Vector3(155.0 + float(i % 4) * 3.0, 1.4, float(i % 5) * 2.0 - 4.0)
		voice.play()
		doorway_crowd.append(voice)
	for quality in [AudioServer.REVERB_QUALITY_LOW, AudioServer.REVERB_QUALITY_MEDIUM, AudioServer.REVERB_QUALITY_HIGH]:
		for per_room in [false, true]:
			AudioServer.reverb_quality = quality
			AudioServer.reverb_per_room = per_room
			await _physics_frames(120)
			var before := AudioServer.get_reverb_stats()
			var most_rays := 0
			for step in 6:
				camera.position = Vector3(148.6 + 0.6 * float(step % 4), 1.6, 0.4 * float(step % 3) - 0.4)
				await _physics_frames(60)
				most_rays = maxi(most_rays, AudioServer.get_reverb_stats()["assign_rays"])
			var after := AudioServer.get_reverb_stats()
			var estimates: int = after["estimates"] - before["estimates"]
			var usec: int = after["total_usec"] - before["total_usec"]
			var label := "reverb_rooms_doorway_cost_q%d_%s" % [quality, "per_room" if per_room else "one_room"]
			_log(label + "_ms_a_frame", snappedf(usec / 360.0 / 1000.0, 0.001))
			_log(label + "_estimates_a_second", snappedf(estimates / 6.0, 0.1))
			_log(label + "_zones", after["zones"])
			_log(label + "_assign_usec", after["assign_usec"])
			_log(label + "_most_assign_rays", most_rays)
	for voice in doorway_crowd:
		voice.queue_free()
	AudioServer.reverb_per_room = true
	camera.position = Vector3(0, 1.6, 0)

	AudioServer.reverb_enabled = false
	AudioServer.reverb_quality = AudioServer.REVERB_QUALITY_MEDIUM
	await _physics_frames(10)
	player.queue_free()
	camera.queue_free()
	holder.queue_free()


# The wet signal, heard where it goes: a Stream playback (the engine's mixer and convolver on every platform) plays on a
# nearly silent bus, so that AudioEffectCapture on the "Capture" bus, the reverb bus here, hears only the reverb.
# AudioStreamPlayer3D.reverb_send scales it (amplitude: half the send is half the level), 0 sends nothing, and a reverb
# bus that no bus has means Master. Sample playback has no effects to capture; its send and its bus are
# run_tests.mjs's (the driver's send and bus input against the engine's convolver sample for sample).
func _reverb_send_and_bus(room_player: AudioStreamPlayer3D) -> void:
	# The room's player is a Sample playback on web, whose wet signal the browser routes: it must go to another bus and back
	# without a sound or an error (run_tests.mjs checks the levels).
	AudioServer.reverb_bus = &"Dry"
	await _physics_frames(20)
	_check("reverb_bus_switch_keeps_playing", room_player.playing)
	AudioServer.reverb_bus = &"Master"
	room_player.stop() # Its own send (a Sample playback on web) is not what is measured here.
	await _physics_frames(5)
	_check("reverb_bus_default_master", AudioServer.reverb_bus == &"Master")
	_check("reverb_send_default_one", room_player.reverb_send == 1.0)
	room_player.reverb_send = 3.0
	_check("reverb_send_clamped", room_player.reverb_send == 1.0)
	room_player.reverb_send = -1.0
	_check("reverb_send_clamped_below", room_player.reverb_send == 0.0)
	room_player.reverb_send = 1.0
	AudioServer.reverb_bus = &"Capture"
	_check("reverb_bus_set", AudioServer.reverb_bus == &"Capture")
	var capture := AudioServer.get_bus_effect(AudioServer.get_bus_index(&"Capture"), 0) as AudioEffectCapture
	var sound := AudioStreamPlayer3D.new()
	sound.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
	sound.max_distance = 0.0
	sound.bus = &"Dry"
	sound.playback_type = AudioServer.PLAYBACK_TYPE_STREAM
	sound.reverb_send = 0.0
	add_child(sound)
	sound.position = Vector3(0, 1.4, -3)
	sound.play()
	await _physics_frames(30)
	var none := await _capture_rms(capture)
	sound.reverb_send = 1.0
	await _physics_frames(60)
	var full := await _capture_rms(capture)
	sound.reverb_send = 0.5
	await _physics_frames(60)
	var half := await _capture_rms(capture)
	_log("reverb_capture_rms_send_0", snappedf(none, 0.00001))
	_log("reverb_capture_rms_send_1", snappedf(full, 0.00001))
	_log("reverb_capture_rms_send_half", snappedf(half, 0.00001))
	_check("reverb_bus_hears_the_reverb", full > 0.002)
	_check("reverb_send_zero_is_silent", none < full * 0.02)
	_check("reverb_send_half_is_half_the_level", full > 0.0 and half > full * 0.4 and half < full * 0.6)
	# A name no bus has is Master: the Capture bus hears nothing, and hears it again when the name is back.
	AudioServer.reverb_bus = &"No such bus"
	await _physics_frames(30)
	var lost := await _capture_rms(capture)
	_check("reverb_unknown_bus_is_master", lost < half * 0.02)
	AudioServer.reverb_bus = &"Capture"
	await _physics_frames(30)
	var back := await _capture_rms(capture)
	_check("reverb_bus_back", back > half * 0.5)
	# The send follows the sound's bus (task 1072): its volume and mute take the sound out of the reverb too. This is
	# Stream playback, AudioServer's mixer, natively and in an export.
	sound.reverb_send = 1.0
	var dry := AudioServer.get_bus_index(&"Dry")
	AudioServer.set_bus_volume_db(dry, linear_to_db(0.5))
	await _physics_frames(60)
	var bus_half := await _capture_rms(capture)
	AudioServer.set_bus_volume_db(dry, 0.0)
	AudioServer.set_bus_mute(dry, true)
	await _physics_frames(60)
	var bus_muted := await _capture_rms(capture)
	AudioServer.set_bus_mute(dry, false)
	_log("reverb_capture_rms_bus_half", snappedf(bus_half, 0.00001))
	_log("reverb_capture_rms_bus_muted", snappedf(bus_muted, 0.00001))
	_check("reverb_send_follows_the_bus_volume", bus_half > full * 0.4 and bus_half < full * 0.6)
	_check("reverb_send_follows_the_bus_mute", bus_muted < full * 0.02)
	# Moving the bus keeps the reverb on it (an index moves, the name stays).
	AudioServer.add_bus(1)
	await _physics_frames(30)
	var moved := await _capture_rms(capture)
	_check("reverb_bus_follows_its_name_when_buses_move", moved > half * 0.5)
	AudioServer.remove_bus(1)
	AudioServer.reverb_bus = &"Master"
	sound.queue_free()
	await _physics_frames(10)
	if OS.has_feature("web") and JavaScriptBridge.eval("typeof window.godotAudioTap") == "object":
		await _reverb_sample_follows_bus()
	room_player.play()
	await _physics_frames(5)


# The same for a Sample playback in an export, where the browser plays it and no AudioEffectCapture can hear it:
# run_e2e.mjs taps what reaches the page's output. The sound is far away for its size (unit_size), so nearly all that is
# heard is the reverb, which has no distance attenuation.
func _reverb_sample_follows_bus() -> void:
	var sound := AudioStreamPlayer3D.new()
	sound.stream = _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.0, 0.4)
	sound.max_distance = 0.0
	sound.unit_size = 0.01
	sound.bus = &"Dry"
	sound.playback_type = AudioServer.PLAYBACK_TYPE_SAMPLE
	add_child(sound)
	sound.position = Vector3(0, 1.4, -3)
	sound.play()
	var dry := AudioServer.get_bus_index(&"Dry")
	var full := await _tap_rms()
	AudioServer.set_bus_volume_db(dry, linear_to_db(0.5))
	var half := await _tap_rms()
	AudioServer.set_bus_volume_db(dry, 0.0)
	AudioServer.set_bus_mute(dry, true)
	var muted := await _tap_rms()
	AudioServer.set_bus_mute(dry, false)
	var back := await _tap_rms()
	sound.queue_free()
	_log("reverb_sample_tap_rms", "%f half %f muted %f back %f" % [full, half, muted, back])
	_check("reverb_sample_heard", full > 0.002)
	_check("reverb_sample_follows_the_bus_volume", half > full * 0.4 and half < full * 0.6)
	_check("reverb_sample_follows_the_bus_mute", muted < full * 0.02 and back > full * 0.8)


# The level on the page's output once the reverb's tail has followed the last change: three windows of 0.7 s.
func _tap_rms() -> float:
	await get_tree().create_timer(1.5).timeout
	var sum := 0.0
	for i in 3:
		var rms: float = JavaScriptBridge.eval("window.godotAudioTap.rms()")
		sum += rms * rms
		await get_tree().create_timer(0.75).timeout
	return sqrt(sum / 3.0)


# The level of what AudioEffectCapture hears over three loops of the 0.4 s sound (the loop has a click in it, so a window of
# whole loops), after it has been cleared. The capture holds a fraction of a second, so it is read every frame.
func _capture_rms(capture: AudioEffectCapture) -> float:
	capture.clear_buffer()
	var wanted := int(1.2 * AudioServer.get_mix_rate())
	var count := 0
	var sum := 0.0
	var deadline := Time.get_ticks_msec() + 20000
	while count < wanted and Time.get_ticks_msec() < deadline:
		await get_tree().physics_frame
		for f in capture.get_buffer(capture.get_frames_available()):
			sum += f.x * f.x
			count += 1
	return sqrt(sum / maxf(count, 1))


func _stream_playback() -> void:
	# Stream playback goes through AudioServer's mixer on every platform, web included.
	var plain := _wav(0.4)
	var looped := _wav(0.4, AudioStreamWAV.LOOP_FORWARD, 0.1, 0.3)
	var stream_type := AudioServer.PLAYBACK_TYPE_STREAM
	_check_finish("stream_finish", await _finish_time(plain, 1.0, stream_type), 0.4, FINISH_TOLERANCE + 0.03)
	await _position_after("stream_position_forward_0.45", looped, 0.45, 1.0, [0.0, 0.1], stream_type, POSITION_TOLERANCE + 0.03)

	# A bus effect hears it: AudioEffectCapture fills up and the bus meter moves.
	var capture_bus := AudioServer.get_bus_index(&"Capture")
	var capture := AudioServer.get_bus_effect(capture_bus, 0) as AudioEffectCapture
	capture.clear_buffer()
	var p := _player(looped, 1.0, &"Capture", stream_type)
	p.play()
	await _wait(0.3)
	_check("capture_effect_receives_frames", capture.get_frames_available() > 0)
	var frames := capture.get_buffer(capture.get_frames_available())
	var peak := 0.0
	for f in frames:
		peak = maxf(peak, absf(f.x))
	_check("capture_effect_hears_audio", peak > 0.05)
	_check("bus_peak_meter_moves", AudioServer.get_bus_peak_volume_left_db(capture_bus, 0) > -100.0)
	p.queue_free()

	# A generator: the mixer consumes what the script pushes.
	var generator := AudioStreamGenerator.new()
	generator.mix_rate = 44100
	generator.buffer_length = 0.5
	var gp := _player(generator)
	gp.play()
	var gen := gp.get_stream_playback() as AudioStreamGeneratorPlayback
	var pushed := 0
	for i in 8:
		while gen.can_push_buffer(512):
			var chunk := PackedVector2Array()
			chunk.resize(512)
			chunk.fill(Vector2(0.1, 0.1))
			gen.push_buffer(chunk)
			pushed += 512
		await _wait(0.05)
	_check("generator_consumed", pushed > int(generator.buffer_length * generator.mix_rate) + 2048)
	_check("generator_no_skips", gen.get_skips() == 0)
	gp.queue_free()

	# A randomizer (a meta stream: always mixed by AudioServer) finishes like its pick.
	var randomizer := AudioStreamRandomizer.new()
	randomizer.add_stream(-1, plain)
	randomizer.add_stream(-1, _wav(0.4))
	_check_finish("randomizer_finish", await _finish_time(randomizer), 0.4, FINISH_TOLERANCE + 0.03)


# What Sample playback cannot do is warned about, once: run_e2e.mjs expects each of these warnings exactly once
# on web (where these players use Sample playback) and none natively (where they use Stream).
func _limitation_warnings() -> void:
	var fx := _player(_wav(0.1), 1.0, &"Fx") # A reverb on the bus: bypassed by Sample playback.
	fx.play()
	await _finished(fx, "fx_bus")
	fx.play()
	await _finished(fx, "fx_bus_again")
	fx.queue_free()
	var long := _player(_wav(31.0)) # Decoded whole as a Sample.
	long.volume_db = -80.0
	long.play()
	await _wait(0.1)
	long.stop()
	long.queue_free()
	_check("limitation_warnings_exercised", true)


func _ready() -> void:
	_check("audio_clock_running", await _wait_for_audio_clock())
	if failures.is_empty():
		_bus_layout()
	if "--only-compressed" in OS.get_cmdline_user_args():
		await _compressed_samples() # For work on these alone; a full native run takes minutes.
	elif failures.is_empty():
		await _sample_playback()
		await _compressed_samples()
		await _bus_edits()
		await _spatial_and_polyphonic()
		await _hrtf()
		await _occlusion()
		await _diffraction()
		await _reverb()
		await _reverb_rooms()
		await _stream_playback()
		await _limitation_warnings()

	if failures.is_empty():
		print("[AUDIO-CHECK] PASS")
	else:
		print("[AUDIO-CHECK] FAIL: %s" % ", ".join(failures))
	_log("done", true)
	if OS.has_feature("web"):
		return # Stay on the page; the runner closes it.
	await get_tree().process_frame # Let the queue_free()s above happen before quitting.
	get_tree().quit()
