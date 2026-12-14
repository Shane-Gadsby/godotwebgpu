extends HtmlView
## Inventory rows: what the page can do with a list that is a plain Dictionary and Array model.
##
##  - on:click="select(item.id)", on:click="remove_at($index)": the arguments are expressions over the row, read when the
##    click happens, so the methods below get an id and a position and never look at the DOM.
##  - {{ item.name }} in text and in attributes (title="Select {{ item.name }}").
##  - bind:value="item.name" writes into the row's Dictionary; bind:value="tag" inside `tag in tags` writes the Array element.
##  - bind:html="desc" shows markup from the model after removing anything that could act.
##
## Run with `-- --demo` to watch it drive itself.

var data := {
	"inventory": [
		{"id": 1, "name": "Iron sword", "count": 1, "rarity": "common"},
		{"id": 2, "name": "Health potion", "count": 3, "rarity": "uncommon"},
		{"id": 3, "name": "Ruby ring", "count": 1, "rarity": "rare"},
		{"id": 4, "name": "Arrow", "count": 24, "rarity": "common"},
	],
	"tags": ["weapon", "loot", "quest"],
	"selected": -1,
	"units": 0,
	"caption": "",
	"desc": "<p>Click a row to select it. Edit its name or a tag and the page follows.</p>",
}
var _next_id := 5


func _ready() -> void:
	model = data
	_changed_all()
	if "--demo" in OS.get_cmdline_user_args():
		_demo.call_deferred()


func select(id: int) -> void:
	data.selected = id
	_changed_all()


func more(id: int, event: HtmlEvent) -> void:
	event.stop_propagation()  # the +1 button is inside the row: do not also select it
	var item := _find(id)
	if item:
		item.count += 1
		_changed_all()


func remove_at(index: int) -> void:
	data.inventory.remove_at(index)
	_changed_all()


func add_item() -> void:
	data.inventory.append({"id": _next_id, "name": "Mystery box %d" % _next_id, "count": 1, "rarity": "rare"})
	_next_id += 1
	_changed_all()


func _find(id: int) -> Dictionary:
	for item in data.inventory:
		if item.id == id:
			return item
	return {}


func _changed_all() -> void:
	data.units = 0
	for item in data.inventory:
		data.units += item.count
	var item := _find(data.selected)
	if item.is_empty():
		data.selected = -1
		data.desc = "<p>Click a row to select it. Edit its name or a tag and the page follows.</p>"
	else:
		# Markup from the model: bind:html removes anything that could act (a script, an on:click, a style, a javascript: link).
		# Text a player typed would go through str(...).xml_escape() first.
		data.desc = "<p><i>%s</i> item, <a href=\"#\">details</a></p><ul><li>%d in the stack</li><li>id %d</li></ul>" % [
				item.rarity, item.count, item.id]
	notify_changed("")  # everything: the page is small. A narrower path ("inventory[2].count") does less work.


# ---- the movie ----

func _say(text: String) -> void:
	data.caption = text
	notify_changed("caption")


func _demo() -> void:
	await _wait(1.0)
	_say("on:click=\"select(item.id)\": the row's id goes to the method")
	_slots()[1].click()
	await _wait(2.2)
	_say("bind:value=\"item.name\": typing writes the row's Dictionary; {{ item.name }} follows")
	await _type(_slots()[1].query_selector(".name"), "Elixir of speed")
	await _wait(1.8)
	_say("on:click=\"more(item.id)\": +1 three times; {{ item.count }} and {{ units }} update, nothing else")
	for i in 3:
		_slots()[0].query_selector("button").click()
		await _wait(0.6)
	await _wait(1.0)
	_say("Add item: a keyed row is made, the others stay")
	query_selector_all("button")[query_selector_all("button").size() - 1].click()
	await _wait(2.0)
	_say("on:click=\"remove_at($index)\": the third row goes, {{ $index + 1 }} renumbers")
	_slots()[2].query_selector(".rm").click()
	await _wait(2.4)
	_say("bind:value=\"tag\" on a bare row variable: writes the Array element")
	await _type(query_selector_all(".chip input")[1], "treasure")
	await _wait(2.5)
	_say("")
	await _wait(0.5)


func _slots() -> Array:
	return query_selector_all(".slot")


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _type(input: HtmlElement, text: String) -> void:
	input.focus()
	for i in range(1, text.length() + 1):
		input.set_value(text.substr(0, i))
		input.dispatch_event(HtmlEvent.create("input", true))
		await _wait(0.07)
