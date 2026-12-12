extends "res://screens/screen_base.gd"

## Heads-up display over the 3D scene. The script writes game state into the DOM; it never reads it back.

@onready var _health_bar: HtmlElement = query_selector("#health-bar")
@onready var _health_fill: HtmlElement = query_selector("#health-fill")
@onready var _health_text: HtmlElement = query_selector("#health-text")
@onready var _score: HtmlElement = query_selector("#score")
@onready var _toast: HtmlElement = query_selector("#toast")

var _score_clock := 0.0


func _ready() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE  # a HUD should not swallow clicks meant for the game
	Game.health_changed.connect(_on_health_changed)
	Game.score_changed.connect(_on_score_changed)
	_on_health_changed(Game.hp, Game.max_hp)
	_on_score_changed(Game.score)


func _process(delta: float) -> void:
	_score_clock += delta
	if _score_clock >= 0.5:
		_score_clock = 0.0
		Game.score += 10


func _unhandled_key_input(event: InputEvent) -> void:
	if not event.is_pressed() or event.is_echo():
		return
	match (event as InputEventKey).keycode:
		KEY_H:
			Game.hp -= 15
			_flash_hit()
			_say("Ouch")
		KEY_J:
			Game.hp += 15
			_say("Patched up")
		KEY_I:
			navigate.emit(&"inventory")


func _on_health_changed(hp: int, max_hp: int) -> void:
	# The width is an inline style, so the CSS transition on .fill animates it for free.
	_health_fill.set_style("width", "%d%%" % (100.0 * hp / max_hp))
	_health_fill.toggle_class("low", hp * 100 <= max_hp * 30)
	_health_text.text_content = "%d / %d" % [hp, max_hp]


func _on_score_changed(score: int) -> void:
	_score.text_content = "%06d" % score


func _flash_hit() -> void:
	_health_bar.add_class("hit")
	after(0.2, _health_bar.remove_class.bind("hit"))


func _say(text: String) -> void:
	_toast.text_content = text
	_toast.add_class("show")
	after(1.2, _toast.remove_class.bind("show"))
