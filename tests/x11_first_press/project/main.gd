extends Control

# Prints what the first press in the window does to a Button and to a draggable element of a page. Driven by run.sh.

func _ready() -> void:
	var view := HtmlView.new()
	view.size = Vector2(300, 300)
	add_child(view)
	view.load_html_string("<div id='d' draggable='true' style='position:absolute;left:100px;top:150px;width:150px;height:60px;background:#369'></div>")
	for type: String in ["dragstart", "dragend"]:
		view.get_element_by_id("d").add_event_listener(type, func(_e: HtmlEvent) -> void: print("[FP] ", type))
	var button := Button.new()
	button.position = Vector2(350, 50)
	button.size = Vector2(100, 60)
	add_child(button)
	button.button_down.connect(func() -> void: print("[FP] down"))
	button.pressed.connect(func() -> void: print("[FP] pressed"))
	print("[FP] ready")
