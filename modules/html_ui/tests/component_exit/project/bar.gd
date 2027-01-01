extends HtmlComponent

var ready_calls := 0

func _ready(host: HtmlElement) -> void:
	ready_calls += 1
