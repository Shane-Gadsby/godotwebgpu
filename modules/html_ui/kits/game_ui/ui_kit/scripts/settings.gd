extends RefCounted
## The player's settings: a table of keys with defaults, applied to the engine as they change and saved to user://.
##
## Keys are "section/name". Everything the Settings screen shows is one of these, and a game reads them the same way:
##
##   var invert := UiKit.get_instance().settings.get_value("gameplay/invert_y")
##   UiKit.get_instance().settings.changed.connect(func(key, value): ...)
##
## `set_value()` applies the change at once (a window mode, a bus volume, a locale) and `save()` writes the file. Nothing here
## needs a scene: the tests drive it headless. Video settings go through DisplayServer and the root Window, so they only show on a
## window; on a headless run they are stored, and `applied` still fires.

signal changed(key: String, value: Variant)
signal applied(key: String)

const PATH := "user://ui_kit_settings.cfg"

## Audio buses the kit controls: setting name, bus name. A missing bus is created and sent to Master.
const BUSES := {
	"audio/master": "Master",
	"audio/music": "Music",
	"audio/sfx": "SFX",
	"audio/ui": "UI",
	"audio/voice": "Voice",
}

const WINDOW_MODES := [Window.MODE_WINDOWED, Window.MODE_FULLSCREEN, Window.MODE_EXCLUSIVE_FULLSCREEN]
const RESOLUTIONS := ["1280x720", "1600x900", "1920x1080", "2560x1440", "3840x2160"]
const FRAME_LIMITS := [0, 30, 60, 90, 120, 144, 240]
const VSYNC_MODES := [DisplayServer.VSYNC_DISABLED, DisplayServer.VSYNC_ENABLED, DisplayServer.VSYNC_ADAPTIVE, DisplayServer.VSYNC_MAILBOX]

var _defaults := {
	# Video
	"video/mode": 0,            # index into WINDOW_MODES
	"video/resolution": "",     # "" leaves the window as the project made it; else "1920x1080"
	"video/vsync": 1,           # index into VSYNC_MODES
	"video/max_fps": 0,         # index into FRAME_LIMITS
	"video/render_scale": 1.0,
	"video/antialiasing": 2,    # 0 off, 1 FXAA, 2 MSAA 2x, 3 MSAA 4x, 4 MSAA 8x, 5 TAA
	"video/ui_scale": 1.0,
	# Audio
	"audio/master": 0.8,
	"audio/music": 0.7,
	"audio/sfx": 0.85,
	"audio/ui": 0.8,
	"audio/voice": 0.9,
	"audio/mute": false,
	# Gameplay
	"gameplay/difficulty": 1,
	"gameplay/subtitles": true,
	"gameplay/screen_shake": 1.0,
	"gameplay/text_speed": 1,   # 0 slow, 1 normal, 2 fast, 3 instant
	"gameplay/camera_sensitivity": 1.0,
	"gameplay/invert_y": false,
	"gameplay/rumble": true,
	# Accessibility (these drive html_ui/accessibility/* too)
	"access/text_scale": 1.0,
	"access/reduced_motion": 0, # 0 follow the system, 1 never reduce, 2 reduce
	"access/contrast": 0,       # 0 follow the system, 2 more contrast
	"access/color_vision": 0,   # 0 none, 1 protanopia, 2 deuteranopia, 3 tritanopia, 4 achromatopsia
	"access/reduced_sound": 0,  # 0 follow the system, 2 reduced
	# Language
	"language/locale": "",      # "" is the system's
}
var _values := {}
var _loaded := false


func _init() -> void:
	_values = _defaults.duplicate()


## Every key the table knows, in table order.
func get_keys() -> PackedStringArray:
	return PackedStringArray(_defaults.keys())


func get_default(key: String) -> Variant:
	return _defaults.get(key)


func get_value(key: String) -> Variant:
	assert(_defaults.has(key), "UiKit settings: unknown key '%s'" % key)
	return _values.get(key, _defaults.get(key))


## Sets, applies and announces a value. A value of the wrong type is converted to the default's type; an unknown key is an error.
func set_value(key: String, value: Variant, apply: bool = true) -> void:
	if not _defaults.has(key):
		push_error("UiKit settings: unknown key '%s'" % key)
		return
	value = _coerce(key, value)
	if _values.get(key) == value and typeof(_values.get(key)) == typeof(value):
		return
	_values[key] = value
	if apply:
		apply_key(key)
	changed.emit(key, value)


func is_default(key: String) -> bool:
	return _values.get(key) == _defaults.get(key)


## Puts the keys of one section ("video", "audio", ...) back to their defaults, or every key with section "".
func reset(section: String = "") -> void:
	for key in _defaults:
		if section.is_empty() or String(key).begins_with(section + "/"):
			set_value(key, _defaults[key])


func save() -> Error:
	var file := ConfigFile.new()
	for key in _values:
		if _values[key] != _defaults[key]:
			var parts := String(key).split("/")
			file.set_value(parts[0], parts[1], _values[key])
	return file.save(PATH)


## Reads the file (when there is one) over the defaults. Does not apply: `apply_all()` does.
func load_file() -> Error:
	_values = _defaults.duplicate()
	_loaded = true
	var file := ConfigFile.new()
	var err := file.load(PATH)
	if err != OK:
		return err
	for section in file.get_sections():
		for name in file.get_section_keys(section):
			var key := "%s/%s" % [section, name]
			if _defaults.has(key):
				_values[key] = _coerce(key, file.get_value(section, name))
	return OK


func delete_file() -> void:
	if FileAccess.file_exists(PATH):
		DirAccess.remove_absolute(ProjectSettings.globalize_path(PATH))


## Applies every setting. The window mode and size are left alone while they are the defaults, so a project that starts fullscreen, or
## in a window of its own size, is not changed until the player chooses.
func apply_all() -> void:
	for key in _defaults:
		if key in ["video/mode", "video/resolution"] and is_default(key):
			continue
		apply_key(key)


# ---------------------------------------------------------------------------------------------------------------------
# Applying


func apply_key(key: String) -> void:
	var tree := Engine.get_main_loop() as SceneTree
	var root: Window = tree.root if tree else null
	var value: Variant = get_value(key)
	match key:
		"video/mode":
			_apply_window_mode(root, value)
		"video/resolution":
			_apply_resolution(root)
		"video/vsync":
			if has_window():
				DisplayServer.window_set_vsync_mode(VSYNC_MODES[clampi(value, 0, VSYNC_MODES.size() - 1)])
		"video/max_fps":
			Engine.max_fps = FRAME_LIMITS[clampi(value, 0, FRAME_LIMITS.size() - 1)]
		"video/render_scale":
			if root:
				root.scaling_3d_scale = clampf(value, 0.25, 1.0)
				root.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
		"video/antialiasing":
			_apply_antialiasing(root, value)
		"video/ui_scale":
			if root:
				root.content_scale_factor = clampf(value, 0.5, 3.0)
		"audio/master", "audio/music", "audio/sfx", "audio/ui", "audio/voice":
			_apply_bus(key, value)
		"audio/mute":
			AudioServer.set_bus_mute(AudioServer.get_bus_index("Master"), value)
		"access/text_scale":
			_set_project_setting("html_ui/accessibility/text_scale", clampf(value, 0.5, 3.0))
		"access/reduced_motion":
			_set_project_setting("html_ui/accessibility/reduced_motion", value)
		"access/contrast":
			_set_project_setting("html_ui/accessibility/contrast", value)
		"access/color_vision":
			_set_project_setting("html_ui/accessibility/color_vision", value)
			_set_project_setting("html_ui/accessibility/color_vision_correction", false)
		"access/reduced_sound":
			_set_project_setting("html_ui/accessibility/reduced_sound", value)
		"language/locale":
			TranslationServer.set_locale(value if not String(value).is_empty() else OS.get_locale())
	applied.emit(key)


## False on a headless run (and a dedicated server): there is no window to change, so the window settings are stored and announced only.
func has_window() -> bool:
	return DisplayServer.get_name() != "headless"


func _apply_window_mode(root: Window, index: int) -> void:
	var mode: int = WINDOW_MODES[clampi(index, 0, WINDOW_MODES.size() - 1)]
	if root and has_window():
		root.mode = mode
	if mode == Window.MODE_WINDOWED:
		_apply_resolution(root)


func _apply_resolution(root: Window) -> void:
	if root == null or not has_window() or root.mode != Window.MODE_WINDOWED:
		return
	var parts := String(get_value("video/resolution")).split("x")
	if parts.size() != 2:
		return
	var size := Vector2i(int(parts[0]), int(parts[1]))
	# Never ask for more than the screen has: a window bigger than the display is a window the player cannot reach.
	size = size.min(DisplayServer.screen_get_size(root.current_screen))
	root.size = size
	root.move_to_center()


func _apply_antialiasing(root: Window, index: int) -> void:
	if root == null:
		return
	root.screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if index == 1 else Viewport.SCREEN_SPACE_AA_DISABLED
	root.use_taa = index == 5
	match index:
		2: root.msaa_3d = Viewport.MSAA_2X
		3: root.msaa_3d = Viewport.MSAA_4X
		4: root.msaa_3d = Viewport.MSAA_8X
		_: root.msaa_3d = Viewport.MSAA_DISABLED


func _apply_bus(key: String, linear: float) -> void:
	var idx := ensure_bus(BUSES[key])
	AudioServer.set_bus_volume_db(idx, linear_to_db(clampf(linear, 0.0, 1.0)))
	AudioServer.set_bus_mute(idx, linear <= 0.001)


## The index of a bus by name; a missing one is added at the end and sent to Master.
func ensure_bus(bus_name: String) -> int:
	var idx := AudioServer.get_bus_index(bus_name)
	if idx >= 0:
		return idx
	AudioServer.add_bus()
	idx = AudioServer.bus_count - 1
	AudioServer.set_bus_name(idx, bus_name)
	AudioServer.set_bus_send(idx, "Master")
	return idx


func _set_project_setting(name: String, value: Variant) -> void:
	if ProjectSettings.has_setting(name) and ProjectSettings.get_setting(name) == value:
		return
	ProjectSettings.set_setting(name, value)
	# HtmlView listens for this and restyles every page.
	ProjectSettings.settings_changed.emit()


func _coerce(key: String, value: Variant) -> Variant:
	var default: Variant = _defaults[key]
	match typeof(default):
		TYPE_BOOL:
			return bool(value) if typeof(value) != TYPE_STRING else String(value) == "true"
		TYPE_INT:
			return int(value)
		TYPE_FLOAT:
			return float(value)
		TYPE_STRING:
			return str(value)
	return value
