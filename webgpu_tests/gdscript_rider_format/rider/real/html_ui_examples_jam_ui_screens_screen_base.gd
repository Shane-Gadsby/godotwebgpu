extends HtmlView

## Shared by every screen. A screen is an HtmlView: this script is its controller, and the `on:click="_method"`
## attributes in its .html file call methods on it.

## Ask the owner (main.gd) to show another screen.
signal navigate(screen: StringName)

## Where Escape and the gamepad's Back button go. Empty means nowhere.
var back_to: StringName = &"menu"


func _unhandled_input(event: InputEvent) -> void:
	if back_to != &"" and (event.is_action_pressed("ui_cancel") or _is_pad_back(event)):
		get_viewport().set_input_as_handled()
		navigate.emit(back_to)


## The right face button (B, Circle) goes back too: Godot's default ui_cancel has no gamepad button.
func _is_pad_back(event: InputEvent) -> bool:
	return event is InputEventJoypadButton and event.pressed and event.button_index == JOY_BUTTON_B


## Wire to any "Back" button with on:click="_on_back".
func _on_back() -> void:
	navigate.emit(back_to)


## Focus an element so the keyboard and gamepad have a starting point. update_now() makes sure it has been laid out.
func focus_element(selector: String) -> void:
	update_now()
	var el := query_selector(selector)
	if el:
		el.focus()


## Run `action` after a delay. The timer is a child of this screen, so leaving the screen cancels it
## (a bare get_tree().create_timer() would call into a destroyed view).
func after(seconds: float, action: Callable) -> void:
	var timer := Timer.new()
	timer.one_shot = true
	timer.wait_time = seconds
	timer.timeout.connect(action)
	timer.timeout.connect(timer.queue_free)
	add_child(timer)
	timer.start()
