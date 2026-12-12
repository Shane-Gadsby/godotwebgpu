extends SceneTree
## Stills of every screen in every style, from the demo, in a window (Vulkan, a display or xvfb):
##
##   xvfb-run -a -s "-screen 0 3840x2160x24" godot --path . --resolution 1280x720 -s res://tests/shots.gd -- --out=/some/dir
##       [--styles=clean,scifi,fantasy,neutral] [--screens=main_menu,pause,settings_video,...] [--suffix=_720p] [--locale=fr]
##
## Files are <out>/<style>/<screen><suffix>.png. `res://tests/golden/<style>/<screen>.png` are these at 1280x720: `--out=res://tests/golden`
## writes them there.

const SCREENS := ["main_menu", "pause", "settings_video", "settings_audio", "settings_gameplay", "settings_controls", "settings_access", "settings_language",
		"capture", "conflict", "hud", "inventory", "dialogue", "shop", "shop_buy"]

var demo: Control
var out_dir := ""
var suffix := ""


func _initialize() -> void:
	_run.call_deferred()


func _arg(name: String, fallback: String = "") -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--%s=" % name):
			return a.get_slice("=", 1)
	return fallback


func _run() -> void:
	out_dir = _arg("out", "user://shots")
	suffix = _arg("suffix", "")
	var styles := _arg("styles", "clean,scifi,fantasy,neutral").split(",")
	var screens := _arg("screens", ",".join(SCREENS)).split(",")
	var locale := _arg("locale", "")
	var size := _arg("size", "")  # the window: "3840x2160"
	if not size.is_empty():
		root.size = Vector2i(int(size.get_slice("x", 0)), int(size.get_slice("x", 1)))
		await process_frame
	var base := _arg("base", "")  # "720x1280": the stretch base size, for a phone in portrait
	if not base.is_empty():
		root.content_scale_size = Vector2i(int(base.get_slice("x", 0)), int(base.get_slice("x", 1)))
	var Kit := load("res://ui_kit/kit.gd")
	Kit.get_instance().settings.delete_file()
	Kit.get_instance().input.delete_file()
	Kit.get_instance().settings.set_value("gameplay/text_speed", 3)  # instant: a still never catches a letter half typed
	if not locale.is_empty():
		Kit.get_instance().settings.set_value("language/locale", locale)
	for style in styles:
		Kit.get_instance().set_style(style)
		for screen in screens:
			await _shot(style, screen)
	Kit.get_instance().settings.delete_file()
	Kit.get_instance().input.delete_file()
	quit()


func _frames(n: int = 6) -> void:
	for i in n:
		await process_frame


func _fresh_demo() -> void:
	if demo:
		demo.queue_free()
		await process_frame
	demo = load("res://demo/demo.tscn").instantiate()
	root.add_child(demo)
	await _frames(3)


func _settle(seconds: float = 0.5) -> void:
	await create_timer(seconds).timeout
	await _frames(4)


func _shot(style: String, screen: String) -> void:
	await _fresh_demo()
	match screen:
		"main_menu":
			pass
		"pause":
			demo._start_game()
			await _frames(2)
			demo._open_pause()
		"hud":
			demo._start_game()
			demo.hud.notify("Found a rusted key", "warning")
			demo.hud.set_meter("health", 62, 100)
		"inventory":
			demo._start_game()
			demo._open_inventory()
		"dialogue":
			demo._start_game()
			demo._open_dialogue()
			await _frames(3)
			demo.stack.get_top().advance()
			await _frames(3)
		"shop":
			demo._start_game()
			demo._open_shop()
		"shop_buy":
			demo._start_game()
			demo._open_shop()
			await _settle(0.3)
			demo.stack.get_top().begin_deal("buy", "potion")
		"capture", "conflict":
			demo._start_game()
			demo._open_settings("controls")
			await _settle(0.3)
			var kit = demo.kit
			if screen == "capture":
				kit.input.begin_capture("jump", "keyboard")
			else:
				kit.input.begin_capture("jump", "keyboard")
				var e := InputEventKey.new()
				e.pressed = true
				e.keycode = KEY_E
				e.physical_keycode = KEY_E
				kit.input.feed_event(e)
		_:
			demo._start_game()
			demo._open_settings(screen.trim_prefix("settings_"))
	await _settle()
	var path := "%s/%s/%s%s.png" % [out_dir, style, screen, suffix]
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(path.get_base_dir()) if path.begins_with("res://") or path.begins_with("user://") else path.get_base_dir())
	var image := root.get_texture().get_image()
	# The root's texture is the window times the stretch scale: bring it back to the window's own pixels.
	if image.get_size() != root.size:
		image.resize(root.size.x, root.size.y, Image.INTERPOLATE_LANCZOS)
	image.save_png(path)
	print("SHOT ", path, " ", image.get_size(), " window ", root.size, " scale ", root.get_final_transform().get_scale())
