extends HtmlView
## The base of every screen of the kit: an HtmlView that takes the kit's sheets (and follows a style change) and that finds the
## kit. A screen script extends this file, sets `document` in `_init()` and names its handlers in the page with on:click.

const UiKit := preload("../kit.gd")

var kit: RefCounted


func _init() -> void:
	kit = UiKit.get_instance()
	kit.prepare_view(self)  # the document is not set yet: a screen without links to the sheets gets them here, one with them is told again in _enter_tree
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	size_flags_vertical = Control.SIZE_EXPAND_FILL


func _enter_tree() -> void:
	kit.prepare_view(self)


## The element with this id, or null.
func el(id: String) -> HtmlElement:
	return get_element_by_id(id)


## True when the player asked for less motion (Settings > Accessibility > Reduce motion: Always). The kit's style sheet answers the same
## setting for CSS; this is for motion a script makes (a credits roll, tips that change by themselves).
func wants_reduced_motion() -> bool:
	return int(kit.settings.get_value("access/reduced_motion")) == 2
