extends "res://screens/screen_base.gd"
## Heads-up display over the 3D scene. The script sets plain variables and says what changed (notify_changed); the page's bindings draw them.

var hp := 100
var max_hp := 100
var health_percent := 100.0
var health_text := "100 / 100"
var low := false
var hit := false
var score_text := "000000"
var toast := ""
var toast_shown := false
var _score_clock := 0.0


func _init() -> void:
	model = self  # the page's {{ }} and bind: attributes read these variables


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


func _on_health_changed(new_hp: int, new_max_hp: int) -> void:
	# The width is bound, so the CSS transition on .fill animates it for free.
	hp = new_hp
	max_hp = new_max_hp
	health_percent = 100.0 * hp / max_hp
	low = hp * 100 <= max_hp * 30
	health_text = "%d / %d" % [hp, max_hp]
	notify_changed("")


func _on_score_changed(score: int) -> void:
	score_text = "%06d" % score
	notify_changed("score_text")


func _flash_hit() -> void:
	hit = true
	notify_changed("hit")
	after(0.2, func():
		hit = false
		notify_changed("hit"))


func _say(text: String) -> void:
	toast = text
	toast_shown = true
	notify_changed("toast")
	notify_changed("toast_shown")
	after(1.2, func():
		toast_shown = false
		notify_changed("toast_shown"))
