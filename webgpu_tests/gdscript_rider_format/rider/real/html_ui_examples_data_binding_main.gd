extends HtmlView

## A screen driven by a model. Compare with examples/jam_ui, where the script builds the DOM by hand: here the page
## says what it shows (ui.html) and this script only changes data and says what it changed.

const GameModel := preload("res://game_model.gd")

var game := GameModel.new()


func _ready() -> void:
	model = game


func _on_heal() -> void:
	game.player.health = mini(game.player.health + 10, game.player.max_health)
	notify_changed("player.health")  # only the bindings that read it run


func _on_hurt() -> void:
	game.player.health = maxi(game.player.health - 15, 0)
	notify_changed("player.health")


func _on_add_item() -> void:
	game.add_item("Mystery box %d" % game.inventory.size(), "rare")
	notify_changed("inventory")  # a list changed shape: the list's path, not a row's


func _on_sort() -> void:
	game.inventory.sort_custom(func(a: GameModel.Item, b: GameModel.Item) -> bool: return a.name < b.name)
	notify_changed("inventory")  # the rows move, they are not rebuilt (focus and hover stay)


func _on_slot_clicked(event: HtmlEvent) -> void:
	# The row variable of the clicked slot: the item it was made from.
	var item: GameModel.Item = event.current_target.get_binding_variable("item")
	game.selected_id = item.id
	notify_changed("selected_id")


func _on_consume_selected() -> void:
	var item := game.selected_item()
	if item == null:
		return
	item.count -= 1
	if item.count <= 0:
		game.inventory.erase(item)
		game.selected_id = -1
		notify_changed("selected_id")
		notify_changed("inventory")
	else:
		notify_changed("inventory")  # the count shown in the row (a narrower path would do: "inventory[2].count")
