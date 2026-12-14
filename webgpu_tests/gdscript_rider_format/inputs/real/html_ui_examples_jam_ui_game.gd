extends Node
## Shared game state for the demo screens. Registered as the autoload "Game".
## Screens read from here and write to the DOM; the DOM never owns the game's data.

signal health_changed(hp: int, max_hp: int)
signal score_changed(score: int)

const INVENTORY_SIZE := 24

var max_hp := 100
var hp := 100:
	set(value):
		hp = clampi(value, 0, max_hp)
		health_changed.emit(hp, max_hp)
var score := 0:
	set(value):
		score = value
		score_changed.emit(score)

## Options the options screen edits. Keys match the data-option attributes in options.html.
var options := {
	"fullscreen": false,
	"screen_shake": true,
	"subtitles": true,
	"music": "med",
	"difficulty": "normal",
}

## One entry per slot: {} for an empty slot, else name, desc, rarity, color and count.
var inventory: Array[Dictionary] = []

## Fake leaderboard, built once. The player is the row with "me": true.
var leaderboard: Array[Dictionary] = []


func _ready() -> void:
	_fill_inventory()
	_fill_leaderboard()


func _fill_inventory() -> void:
	inventory.clear()
	for i in INVENTORY_SIZE:
		inventory.append({})
	inventory[0] = _item("Lantern", "Lights the way. Never runs out.", "rare", "#ffb02e", 1)
	inventory[1] = _item("Health potion", "Restores 25 health.", "common", "#f4476b", 3)
	inventory[2] = _item("Rusty key", "Opens something, somewhere.", "common", "#a3a3a3", 1)
	inventory[4] = _item("Moth wing", "Soft and dusty. Crafting material.", "common", "#c4b5fd", 7)
	inventory[7] = _item("Glass eye", "It follows you around the room.", "epic", "#38bdf8", 1)
	inventory[9] = _item("Ember seed", "Warm to the touch.", "rare", "#fb923c", 4)
	inventory[13] = _item("Map scrap", "A quarter of a map. The wrong quarter.", "common", "#d6c7a1", 2)


func _item(item_name: String, desc: String, rarity: String, color: String, count: int) -> Dictionary:
	return { "name": item_name, "desc": desc, "rarity": rarity, "color": color, "count": count }


func _fill_leaderboard() -> void:
	var names := ["Mothra", "Bolt", "Quill", "Nimbus", "Fern", "Tallow", "Juniper", "Kestrel", "Sorrel", "Pip", "Marlow", "Wren", "Ash", "Brindle", "Cobalt", "Dunk", "Ember", "Finch", "Gable", "Hazel"]
	var rng := RandomNumberGenerator.new()
	rng.seed = 2026
	var s := 98000
	leaderboard.clear()
	for i in 40:
		s -= rng.randi_range(400, 2600)
		var entry_name: String = names[i % names.size()]
		if i >= names.size():
			entry_name += str(floori(float(i) / names.size()) + 1)
		leaderboard.append({ "name": entry_name, "score": s, "me": i == 17 })
	leaderboard[17]["name"] = "You"


func use_item(slot: int) -> void:
	if slot < 0 or slot >= inventory.size() or inventory[slot].is_empty():
		return
	var item := inventory[slot]
	if item["name"] == "Health potion":
		hp += 25
	item["count"] -= 1
	if item["count"] <= 0:
		inventory[slot] = {}


func drop_item(slot: int) -> void:
	if slot >= 0 and slot < inventory.size():
		inventory[slot] = {}


func apply_options() -> void:
	var mode := DisplayServer.WINDOW_MODE_FULLSCREEN if options["fullscreen"] else DisplayServer.WINDOW_MODE_WINDOWED
	DisplayServer.window_set_mode(mode)
	var volume := { "off": -80.0, "low": -18.0, "med": -8.0, "high": 0.0 }
	AudioServer.set_bus_volume_db(0, volume[options["music"]])
