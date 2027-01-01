extends Node
# A GDScript component registered with register_component_source and never unregistered (task 751): the process must still
# quit with exit code 0, because the registry lets go of its script when the module shuts down.

func _ready() -> void:
	HtmlView.register_component_source("ui-bar", "<div id=\"fill\"></div>", load("res://bar.gd"))
	var view := HtmlView.new()
	view.size = Vector2(200, 100)
	add_child(view)
	view.load_html_string("<ui-bar id=\"bar\"></ui-bar>")
	view._process_frame_for_test((0.016) * 1000.0)
	var ok: bool = view.get_element_by_id("fill") != null and "ui-bar" in HtmlView.get_registered_components()
	print("HTML_UI_COMPONENT_EXIT_OK=", ok)
	get_tree().quit(0 if ok else 1)
