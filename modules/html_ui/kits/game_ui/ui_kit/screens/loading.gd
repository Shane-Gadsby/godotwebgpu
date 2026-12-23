extends "ui_screen.gd"
## A loading screen: the game's name, a bar, what is being done, and a tip that changes now and then.
##
##   loading.game_name = "Lantern Run"
##   loading.set_tips(["A lantern burns longer when you walk slowly.", "Marra sells maps."])   # the game's own, translated by it
##   loading.set_progress(0.4, "Building the forest")           # 0 to 1, and what is happening (the game's words, translated by it)
##   loading.finished.connect(func(): ...)                      # at 1 (see wait_for_input)
##
## With `wait_for_input` the bar stops at 1 and a Continue button (accept, a click, a tap) ends the screen: a game that loads faster than
## a player reads a tip, or has to wait for a first click to start its sound, wants that. Tips stay on the first one under reduced motion.

signal finished

const TIP_SECONDS := 6.0

## Shown over the title; leave empty for none.
var game_name := "":
	set(value):
		game_name = value
		notify_changed("game_name")
## Stop at 1 and wait for Continue instead of finishing.
var wait_for_input := false
# What the page shows (its bindings read these).
var status := ""
var percent := 0
var tip := ""
var done := false
var busy := "true"
var can_continue := false
var _progress := 0.0
var _tips: Array[String] = []
var _tip_index := 0
var _tip_left := TIP_SECONDS
var _finished := false


func _init() -> void:
	super()
	document = preload("loading.html")
	model = self


func _ready() -> void:
	set_process(true)
	notify_changed("busy")


## fraction runs from 0 to 1; `text` replaces what the line under the title says (leave it empty to keep it).
func set_progress(fraction: float, text: String = "") -> void:
	_progress = clampf(fraction, 0.0, 1.0)
	percent = roundi(_progress * 100.0)
	if not text.is_empty():
		status = text
		notify_changed("status")
	notify_changed("percent")
	if _progress >= 1.0 and not done:
		done = true
		busy = "false"
		notify_changed("busy")
		if wait_for_input:
			can_continue = true
			notify_changed("can_continue")
			update_now()
			el("continue").focus()
		else:
			_finish()


func get_progress() -> float:
	return _progress


func set_tips(list: Array) -> void:
	_tips.clear()
	for entry in list:
		_tips.append(String(entry))
	_tip_index = 0
	_tip_left = TIP_SECONDS
	tip = _tips[0] if not _tips.is_empty() else ""
	notify_changed("tip")


func get_tip() -> String:
	return tip


func _process(delta: float) -> void:
	if _tips.size() < 2 or wants_reduced_motion():
		return
	_tip_left -= delta
	if _tip_left <= 0.0:
		_tip_left = TIP_SECONDS
		_tip_index = (_tip_index + 1) % _tips.size()
		tip = _tips[_tip_index]
		notify_changed("tip")


func _continue() -> void:
	_finish()


func _finish() -> void:
	if _finished:
		return
	_finished = true
	finished.emit()
