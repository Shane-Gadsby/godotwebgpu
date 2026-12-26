extends Node
## Reports the window as the engine sees it in the page's window.canvasState, and the last mouse press in
## window.lastPress (see ../run.mjs). The red box is at the top left, the green one at the bottom right.

var sized := 0
var corner: ColorRect


func _ready() -> void:
	_rect(Vector2(), Color(1, 0, 0))
	corner = _rect(Vector2(), Color(0, 1, 0))
	get_window().size_changed.connect(_report)
	_report()


func _report() -> void:
	sized += 1
	var size := get_window().size
	corner.position = Vector2(size) - corner.size
	if OS.has_feature("web"):
		var state := {"size": [size.x, size.y], "scale": DisplayServer.screen_get_scale(), "changes": sized}
		JavaScriptBridge.eval("window.canvasState = %s" % JSON.stringify(state))


func _input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and OS.has_feature("web"):
		JavaScriptBridge.eval("window.lastPress = [%f, %f]" % [event.position.x, event.position.y])


func _rect(at: Vector2, c: Color) -> ColorRect:
	var cr := ColorRect.new()
	cr.position = at
	cr.size = Vector2(40, 40)
	cr.color = c
	add_child(cr)
	return cr
