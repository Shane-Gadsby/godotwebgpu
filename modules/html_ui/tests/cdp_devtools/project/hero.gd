class_name Hero
extends RefCounted
# The model of the HUD in game_test.mjs: what the console reads and opens (board task 669).

var gold := 120
var items := [{"name": "Lantern", "price": 40}]
var position := Vector2(3, 4)
var label := "Hero"


func add_gold(n: int) -> int:
	gold += n
	return gold
