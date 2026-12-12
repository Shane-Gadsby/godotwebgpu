extends HtmlComponent

var label := ""

func _ready(el: HtmlElement) -> void:
	label = el.get_attribute("count")

func _on_pick(event: HtmlEvent) -> void:
	pass
