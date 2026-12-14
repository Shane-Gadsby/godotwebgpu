extends Node

## Owns the 3D backdrop and swaps one screen (an HtmlView scene) at a time under the UI layer.
## Screens never load each other: they emit `navigate(screen)` and this script decides.

const SCREENS := {
	&"menu": preload("res://screens/menu.tscn"),
	&"hud": preload("res://screens/hud.tscn"),
	&"inventory": preload("res://screens/inventory.tscn"),
	&"options": preload("res://screens/options.tscn"),
	&"leaderboard": preload("res://screens/leaderboard.tscn"),
}

@onready var _ui: CanvasLayer = $UI
@onready var _cube: MeshInstance3D = $World/Cube

var _current: Control


func _ready() -> void:
	show_screen(&"menu")


func _process(delta: float) -> void:
	_cube.rotate_y(delta * 0.6)
	_cube.rotate_x(delta * 0.2)


func show_screen(screen_name: StringName) -> void:
	if _current:
		_ui.remove_child(_current)
		_current.queue_free()
	_current = SCREENS[screen_name].instantiate()
	_current.navigate.connect(show_screen)
	_ui.add_child(_current)
