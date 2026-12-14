extends HtmlView

## A backpack whose items have a context menu. The page (menu.html) does the layout: the menu is a popover anchored to a
## point, and flips when it would leave the view. This script does the three things a page cannot:
##   - move the anchor point to where the `contextmenu` event happened, and open the menu there;
##   - open the submenu from the keyboard and the gamepad (the right arrow), and close it again (the left arrow);
##   - act on a choice;
##   - show a tooltip against the item under the pointer or holding the focus (the tooltip itself, its flips and its tail are CSS).
##
## `contextmenu` arrives from a right click, a long press on a touch screen, the keyboard's Menu key (Shift+F10) and the
## gamepad's Y button (the html_ui_context_menu action: rebind it in the InputMap). `event.pointer_type` says which
## ("mouse", "touch", "keyboard", "gamepad"); for the last two `event.position` is the middle of the focused element.

var _slot: HtmlElement
var _tip_slot: HtmlElement


func _init() -> void:
	document = preload("res://menu.html")
	stylesheets = [preload("res://theme.css")] as Array[CssStyleSheet]


func _on_context(event: HtmlEvent) -> void:
	if event.target.closest(".menu") != null:
		return  # a press on the menu itself: no menu of its own
	event.prevent_default()
	_slot = event.target.closest(".slot")  # null: the page itself
	_show_tip(null)  # the menu is what the item is about now
	var menu := get_element_by_id("menu")
	# A menu that is open elsewhere closes first: showing it again at the new place starts over (focus on the first item).
	menu.hide_popover()
	var point := get_element_by_id("pt")
	point.set_style("left", "%dpx" % event.position.x)
	point.set_style("top", "%dpx" % event.position.y)
	get_element_by_id("menu-title").text_content = _slot.get_attribute("data-name") if _slot else "Backpack"
	menu.show_popover()


func _on_choose(what: String) -> void:
	var item := _slot.get_attribute("data-name") if _slot else "Backpack"
	get_element_by_id("status").text_content = "%s: %s" % [item, what]
	get_element_by_id("menu").hide_popover()  # closes the submenu above it first
	if _slot:
		_slot.focus()


## The right arrow (or the D-pad) on "Move to": the same as clicking it, with the keyboard's focus following into the submenu.
func _open_submenu(event: HtmlEvent) -> void:
	event.stop_propagation()
	get_element_by_id("submenu").show_popover(get_element_by_id("move"))


## The left arrow inside the submenu: back to the item that opened it.
func _close_submenu(event: HtmlEvent) -> void:
	event.stop_propagation()
	get_element_by_id("submenu").hide_popover()


## The pointer moved onto something: a tooltip for the item it is over, none over the rest of the page.
func _on_over(event: HtmlEvent) -> void:
	_show_tip(event.target.closest(".slot"))


## The focus (keyboard, gamepad) moved: a tooltip for the focused item.
func _on_focus(event: HtmlEvent) -> void:
	_show_tip(event.target.closest(".slot"))


## Shows the tooltip against `slot` (its anchor), or hides it. Showing it again for another item starts over there.
func _show_tip(slot: HtmlElement) -> void:
	if slot == _tip_slot:
		return
	_tip_slot = slot
	var tip := get_element_by_id("tip")
	tip.hide_popover()
	if slot:
		tip.text_content = slot.get_attribute("data-tip")
		tip.show_popover(slot)
