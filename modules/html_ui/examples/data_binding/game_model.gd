extends RefCounted
## The data the screen shows. The HTML never touches the DOM: it reads this object through bind:* attributes
## (`bind:text="player.name"`), and this script announces what it changed with HtmlView.notify_changed(path).


class Player:
	extends RefCounted
	var name := "Ada"
	var health := 72
	var max_health := 100

	func health_percent() -> float:
		return 100.0 * health / max_health


class Item:
	extends RefCounted
	var id := 0
	var name := ""
	var count := 1
	var rarity := "common"

	func _init(p_id: int, p_name: String, p_count: int, p_rarity: String) -> void:
		id = p_id
		name = p_name
		count = p_count
		rarity = p_rarity


var player := Player.new()
var inventory: Array[Item] = [
	Item.new(1, "Iron sword", 1, "common"),
	Item.new(2, "Health potion", 3, "uncommon"),
	Item.new(3, "Ruby ring", 1, "rare"),
	Item.new(4, "Arrow", 24, "common"),
]
## The id of the inventory entry the player clicked, -1 for none, and its name (a variable the page can read; the check
## of a page reads variables, a method call needs the real model).
var selected_id := -1
var selected_name := "Nothing selected"
## Two-way: the slider in the page writes here.
var volume := 0.6
## Two-way: the checkbox in the page writes here.
var show_help := true
var _next_id := 5


func selected_item() -> Item:
	for item in inventory:
		if item.id == selected_id:
			return item
	return null


## Chooses an entry (-1 for none) and keeps selected_name in step.
func select(id: int) -> void:
	selected_id = id
	var item := selected_item()
	selected_name = item.name if item else "Nothing selected"


func add_item(p_name: String, p_rarity: String) -> void:
	inventory.append(Item.new(_next_id, p_name, 1, p_rarity))
	_next_id += 1
