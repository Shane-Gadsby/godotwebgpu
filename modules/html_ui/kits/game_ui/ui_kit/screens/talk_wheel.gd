extends "talk_base.gd"
## Template 4, the choice wheel (radial). The mouse hovers and clicks, the number keys pick, the D-pad moves the focus, and the left stick
## (or the right one: `stick_axes`) points at a reply the way a wheel in a shooter does: push towards it and it is focused, accept takes it.
##
##   var wheel := preload("res://ui_kit/screens/talk_wheel.gd").new()
##   add_child(wheel)
##   wheel.play(preload("res://dialogue/marra.talk"), "start", [self])

## The stick that points: JOY_AXIS_LEFT_X and JOY_AXIS_LEFT_Y by default.
var stick_axes := Vector2i(JOY_AXIS_LEFT_X, JOY_AXIS_LEFT_Y)
## How far the stick must be pushed (0 to 1) before it points at anything.
var stick_deadzone := 0.6

var _stick := Vector2.ZERO


func _init() -> void:
	super()
	_use_page(preload("talk_wheel.html"))


## Which of these places lies most in the direction `direction` (from the middle of the wheel): an index, or -1 for no places.
## Pure, so a game can use it for its own pointer.
static func best_toward(direction: Vector2, places: Array) -> int:
	var best := -1
	var best_distance := INF
	for i in places.size():
		var d := absf(wrapf(direction.angle() - places[i].angle(), -PI, PI))
		if d < best_distance:
			best_distance = d
			best = i
	return best


func _input(event: InputEvent) -> void:
	super(event)
	if not dialogue.has_choices or not is_visible_in_tree():
		return
	if event is InputEventJoypadMotion and (event.axis == stick_axes.x or event.axis == stick_axes.y):
		if event.axis == stick_axes.x:
			_stick.x = event.axis_value
		else:
			_stick.y = event.axis_value
		if _stick.length() >= stick_deadzone:
			point_toward(_stick)


## Focuses the reply that lies in this direction from the middle of the wheel (what the stick does; a game may call it for another pointer).
func point_toward(direction: Vector2) -> void:
	var hub := query_selector(".dlg-hub")
	var buttons := query_selector_all(".dlg-choice")
	if hub == null or buttons.is_empty():
		return
	var centre := hub.get_transformed_bounding_rect().get_center()
	var places: Array = []
	for b in buttons:
		places.append(b.get_transformed_bounding_rect().get_center() - centre)
	var index := best_toward(direction, places)
	if index >= 0:
		buttons[index].focus()
