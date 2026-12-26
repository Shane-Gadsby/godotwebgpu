extends SceneTree

# A flickering light changes the picture with nothing else changing: rendering/gl_compatibility/skip_unchanged_frames
# (on in web exports) must still draw. See run.sh.

func _initialize() -> void:
	_run.call_deferred()

func _run() -> void:
	var camera := Camera3D.new()
	root.add_child(camera)
	var light := OmniLight3D.new()
	root.add_child(light)
	for flicker: bool in [false, true]:
		light.flicker_frequency = Light3D.FLICKER_50_HZ if flicker else Light3D.FLICKER_OFF
		for i in 30:
			await process_frame
		var before := Engine.get_frames_drawn()
		for i in 60:
			await process_frame
		print("flicker %s: %d of 60 frames drawn" % [flicker, Engine.get_frames_drawn() - before])
	quit()
