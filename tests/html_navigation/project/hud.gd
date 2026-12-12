extends Node
# view.query_selector(".card") in a comment
func _ready():
	var v = $View
	var el = v.query_selector(".card .big")
	v.query_selector_all("#hero > .card")
	v.get_element_by_id("hero")
	el.add_class("card")
	el.set_attribute("class", "card big")
	el.set_style("--brand", "red")
	print(".card is just a string")
	v.add_stylesheet_string(".card { color: var(--brand) }")
