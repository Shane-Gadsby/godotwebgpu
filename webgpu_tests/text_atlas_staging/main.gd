extends SceneTree
# A burst of text with new glyphs in one frame must not grow the device's staging memory (board task 536). Every new glyph
# changes a font atlas, and each change used to upload the whole atlas on the spot, each upload taking staging blocks of its own
# (256 KB a block, kept for the life of the process): 5 MB for the cafe of a game, 46 MB for this burst. Now each atlas is
# uploaded once a frame.
# Prints RESULT other_mb=<growth of the video memory that is neither texture nor buffer> pixels=<lit pixels of the text>.
#   godot --path <project> -s main.gd -- shots=<folder>

const LABELS := 60

func _arg(name: String, fallback: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with(name + "="):
			return a.substr(name.length() + 1)
	return fallback


func _other_mb() -> float:
	var v := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED)
	var t := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
	var b := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED)
	return (v - t - b) / 1048576.0


func _frames(n: int) -> void:
	for i in n:
		await process_frame


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var root := Control.new()
	get_root().add_child(root)
	var bg := ColorRect.new()
	bg.color = Color.BLACK
	bg.size = Vector2(1200, 720)
	root.add_child(bg)
	await _frames(30)
	var before := _other_mb()
	# Each label has its own size and its own glyphs, so each one adds glyphs to an atlas of its own.
	var alphabet := "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
	for i in LABELS:
		var l := Label.new()
		var s := ""
		for k in 24:
			s += alphabet[(i * 7 + k * 3) % alphabet.length()]
		l.text = s
		l.add_theme_font_size_override("font_size", 9 + i % 31)
		l.position = Vector2(4 + (i % 3) * 400, 4 + (i / 3) * 34)
		root.add_child(l)
	await _frames(30)
	var after := _other_mb()
	await RenderingServer.frame_post_draw
	var img := get_root().get_viewport().get_texture().get_image()
	var lit := 0
	for y in range(0, img.get_height(), 2):
		for x in range(0, img.get_width(), 2):
			if img.get_pixel(x, y).v > 0.5:
				lit += 1
	var shots := _arg("shots", "")
	if shots != "":
		img.save_png(shots + "/text.png")
	print("RESULT other_mb=%.2f pixels=%d" % [after - before, lit])
	quit()
