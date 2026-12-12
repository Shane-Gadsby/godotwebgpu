extends HtmlView
## The base of every screen of the kit: an HtmlView that takes the kit's sheets (and follows a style change) and that finds the
## kit. A screen script extends this file, sets `document` in `_init()` and names its handlers in the page with on:click.

const UiKit := preload("../kit.gd")

var kit: RefCounted


func _init() -> void:
	kit = UiKit.get_instance()
	kit.prepare_view(self)
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	size_flags_vertical = Control.SIZE_EXPAND_FILL


## The element with this id, or null.
func el(id: String) -> HtmlElement:
	return get_element_by_id(id)
