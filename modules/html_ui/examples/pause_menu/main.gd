extends Control
## The game under a pause menu. Escape, the gamepad's right face button (B, Circle) and the Android back button
## all do the same thing: go back one step. On the pause menu itself that closes the menu.

const PauseScreen := preload("res://screens/pause.gd")
const SettingsScreen := preload("res://screens/settings.gd")

@onready var _stack: HtmlScreenStack = $Stack


func _ready() -> void:
	# Every screen links theme.css itself (<link rel="stylesheet" href="../theme.css">), which is what gives them one look and their enter and
	# leave transitions, and what lets `godot --html-check` measure them. A game with many pages can set `stylesheets` on the stack instead.
	_stack.back_requested.connect(_on_back_at_root)
	_open_pause()
	if OS.get_cmdline_user_args().has("--drive"):
		add_child(preload("res://video_driver.gd").new())


func _open_pause() -> void:
	var pause := PauseScreen.new()
	pause.open_settings.connect(_open_settings)
	pause.resume.connect(_on_back_at_root.bind(null))
	_stack.push(pause)


func _open_settings() -> void:
	_stack.push(SettingsScreen.new())


## Resume, or back on the bottom screen: the pause menu closes (here it opens again, so the demo has no dead end).
func _on_back_at_root(_screen: HtmlView) -> void:
	_stack.pop()
	await get_tree().create_timer(0.6).timeout
	_open_pause()
