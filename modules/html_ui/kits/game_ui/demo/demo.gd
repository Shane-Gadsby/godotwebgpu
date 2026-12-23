extends Control
## The kit's demo: a main menu, a fake game with a HUD, and every other screen reachable from it.
##
##   Main menu: New game / Continue start the game. In the game:
##     Escape or gamepad Start: pause menu     I: inventory     T: talk to Marra     B: shop     H: take some damage (at 0: game over)
##     F5: save slots     L: leaderboard     C: credits.   Continue picks a save, then shows the loading screen.
##
## Run with `-- --style=scifi` (or fantasy) for another look, `-- --menu` to start in the main menu without the game behind it.
## This file is the glue a game writes: it creates screens, listens for their signals and hands them the game's data.

const UiKit := preload("res://ui_kit/kit.gd")
const MainMenu := preload("res://ui_kit/screens/main_menu.gd")
const PauseMenu := preload("res://ui_kit/screens/pause_menu.gd")
const Settings := preload("res://ui_kit/screens/settings.gd")
const Hud := preload("res://ui_kit/screens/hud.gd")
const Inventory := preload("res://ui_kit/screens/inventory.gd")
const Dialogue := preload("res://ui_kit/screens/dialogue.gd")
const Shop := preload("res://ui_kit/screens/shop.gd")
const Loading := preload("res://ui_kit/screens/loading.gd")
const SaveSlots := preload("res://ui_kit/screens/save_slots.gd")
const Credits := preload("res://ui_kit/screens/credits.gd")
const GameOver := preload("res://ui_kit/screens/game_over.gd")
const Leaderboard := preload("res://ui_kit/screens/leaderboard.gd")

@onready var stack: HtmlScreenStack = $Stack
@onready var hud_layer: Control = $Hud

var kit: RefCounted
var hud: HtmlView
var playing := false
var health := 100.0
var gold := 120
var items: Array[Dictionary] = [
	{"id": "sword", "name": "Iron sword", "description": "A plain blade. It has seen better days and worse enemies.", "category": "weapon", "rarity": "common", "count": 1, "stats": {"Damage": 12, "Weight": "3 kg"}, "equippable": true},
	{"id": "bow", "name": "Hollow bow", "description": "Strung with something that hums when the wind is right.", "category": "weapon", "rarity": "rare", "count": 1, "stats": {"Damage": 18, "Range": "40 m"}, "equippable": true},
	{"id": "potion", "name": "Healing draught", "description": "Warm, sweet, and not entirely honest about what is in it.", "category": "consumable", "rarity": "common", "count": 3, "usable": true, "stats": {"Heals": 40}},
	{"id": "lantern", "name": "Last lantern", "description": "The light that is carried. It must not go out.", "category": "consumable", "rarity": "epic", "count": 1, "usable": true, "droppable": false, "stats": {"Burns for": "9 hours"}},
	{"id": "pelt", "name": "Wolf pelt", "description": "Thick, grey and still faintly angry.", "category": "material", "rarity": "common", "count": 4, "stats": {"Value": 8}},
	{"id": "ember", "name": "Ember stone", "description": "It stays warm in the cold.", "category": "material", "rarity": "rare", "count": 2, "stats": {"Value": 30}},
]


func _ready() -> void:
	kit = UiKit.get_instance()
	_define_actions()
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--style="):
			kit.set_style(arg.get_slice("=", 1))
		elif arg == "--pseudo":
			kit.Strings.install_pseudo()
	hud = Hud.new()
	hud_layer.add_child(hud)
	hud.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	hud.hide()
	stack.allow_pop_root = true
	stack.screen_pushed.connect(func(_s): _sync_hud.call_deferred())
	stack.screen_popped.connect(func(_s, _r): _sync_hud.call_deferred())
	_show_main_menu()


func _define_actions() -> void:
	var defaults := {
		"move_forward": [KEY_W, JOY_AXIS_LEFT_Y, -1.0], "move_back": [KEY_S, JOY_AXIS_LEFT_Y, 1.0],
		"move_left": [KEY_A, JOY_AXIS_LEFT_X, -1.0], "move_right": [KEY_D, JOY_AXIS_LEFT_X, 1.0],
		"jump": [KEY_SPACE, JOY_BUTTON_A], "sprint": [KEY_SHIFT, JOY_BUTTON_LEFT_STICK],
		"interact": [KEY_E, JOY_BUTTON_X], "attack": [MOUSE_BUTTON_LEFT, JOY_BUTTON_RIGHT_SHOULDER],
		"inventory": [KEY_I, JOY_BUTTON_Y], "pause": [KEY_ESCAPE, JOY_BUTTON_START],
	}
	for action in defaults:
		if InputMap.has_action(action):
			continue
		InputMap.add_action(action)
		var spec: Array = defaults[action]
		var primary: Variant = spec[0]
		if primary is int and primary == MOUSE_BUTTON_LEFT:
			var mouse := InputEventMouseButton.new()
			mouse.button_index = MOUSE_BUTTON_LEFT
			InputMap.action_add_event(action, mouse)
		else:
			var key := InputEventKey.new()
			key.physical_keycode = primary
			InputMap.action_add_event(action, key)
		if spec.size() == 3:
			var axis := InputEventJoypadMotion.new()
			axis.axis = spec[1]
			axis.axis_value = spec[2]
			InputMap.action_add_event(action, axis)
		else:
			var button := InputEventJoypadButton.new()
			button.button_index = spec[1]
			InputMap.action_add_event(action, button)
	kit.input.configure([
		{"action": "move_forward", "label": "Move forward", "group": "Movement"},
		{"action": "move_back", "label": "Move back", "group": "Movement"},
		{"action": "move_left", "label": "Move left", "group": "Movement"},
		{"action": "move_right", "label": "Move right", "group": "Movement"},
		{"action": "jump", "label": "Jump", "group": "Movement"},
		{"action": "sprint", "label": "Sprint", "group": "Movement"},
		{"action": "interact", "label": "Interact", "group": "Actions"},
		{"action": "attack", "label": "Attack", "group": "Actions"},
		{"action": "inventory", "label": "Open inventory", "group": "Menus"},
	])
	kit.input.load_file()


# ---------------------------------------------------------------------------------------------------------------------
# Screens


func _show_main_menu() -> void:
	playing = false
	hud.hide()
	stack.clear()
	var menu := MainMenu.new()
	menu.has_save = true
	menu.set_version("demo")
	menu.continue_requested.connect(_open_load_slots)
	menu.new_game_requested.connect(_start_game)
	menu.settings_requested.connect(func(): _open_settings())
	menu.quit_requested.connect(get_tree().quit)
	stack.push(menu)


func _start_game() -> void:
	stack.clear()
	playing = true
	health = 100.0
	hud.show()
	hud.set_meter("health", health, 100)
	hud.set_meter("stamina", 80, 100)
	hud.set_meter("mana", 55, 100)
	hud.set_objective("Reach the lighthouse")
	hud.set_ammo(12, 90)
	hud.set_hotbar([{"icon": "S", "name": "Iron sword"}, {"icon": "B", "name": "Hollow bow"}, {"icon": "P", "count": 3, "name": "Healing draught"}, {"icon": "", "name": "Empty"}, {"icon": "", "name": "Empty"}], 0)
	hud.notify("Picked up the last lantern", "success")
	hud.show_interact("interact", "Talk to Marra")


func _unhandled_input(event: InputEvent) -> void:
	if not playing or stack.get_depth() > 0:
		return
	if event.is_action_pressed("pause"):
		_open_pause()
	elif event.is_action_pressed("inventory") or _is_key(event, KEY_I):
		_open_inventory()
	elif _is_key(event, KEY_T):
		_open_dialogue()
	elif _is_key(event, KEY_B):
		_open_shop()
	elif _is_key(event, KEY_F5):
		_open_save_slots("save")
	elif _is_key(event, KEY_L):
		_open_leaderboard()
	elif _is_key(event, KEY_C):
		_open_credits()
	elif _is_key(event, KEY_H):
		health = maxf(health - 30.0, 0.0)
		hud.set_meter("health", health, 100)
		hud.notify("You took a hit", "danger")
		if health <= 0.0:
			_open_game_over()


func _is_key(event: InputEvent, key: Key) -> bool:
	return event is InputEventKey and event.pressed and not event.echo and event.keycode == key


func _open_pause() -> void:
	var pause := PauseMenu.new()
	pause.set_location("Lantern Run, level 3")
	pause.resume.connect(func(): stack.pop())
	pause.settings_requested.connect(_open_settings)
	pause.quit_to_menu.connect(_show_main_menu)
	stack.push(pause)


func _open_settings(tab: String = "video") -> void:
	var settings := Settings.new()
	settings.closed.connect(func(): stack.pop())
	stack.push(settings)
	settings.show_tab(tab)


func _open_inventory() -> void:
	var inventory := Inventory.new()
	inventory.set_items(items)
	inventory.set_gold(gold)
	inventory.item_used.connect(func(id: String): _use_item(inventory, id))
	inventory.item_dropped.connect(func(id: String): _drop_item(inventory, id))
	inventory.item_equipped.connect(func(id: String): hud.notify("Equipped " + id.capitalize()))
	stack.push(inventory)


func _use_item(inventory: Inventory, id: String) -> void:
	for item in items:
		if item.id == id:
			item.count -= 1
			if id == "potion":
				health = minf(health + 40.0, 100.0)
				hud.set_meter("health", health, 100)
			if item.count <= 0:
				items.erase(item)
			break
	inventory.set_items(items)


func _drop_item(inventory: Inventory, id: String) -> void:
	for item in items:
		if item.id == id:
			items.erase(item)
			break
	inventory.set_items(items)


func _open_dialogue() -> void:
	var talk := Dialogue.new()
	stack.push(talk)
	talk.start([
		{"speaker": "Marra", "text": "The lantern is failing, and the Hollow is wider than it looks from here."},
		{"speaker": "Marra", "text": "Will you carry it to the lighthouse?", "choices": [
			{"id": "yes", "text": "I will."},
			{"id": "later", "text": "Not today."},
			{"id": "who", "text": "Who are you, exactly?", "goto": 3},
		]},
		{"speaker": "Marra", "text": "Then go now, while the light holds."},
		{"speaker": "Marra", "text": "Someone who kept this lantern before you did. Go on."},
	])
	talk.choice_made.connect(func(id: String, _i: int): hud.notify("Replied: " + id))
	talk.finished.connect(func(): stack.pop())


func _open_shop() -> void:
	var shop := Shop.new()
	stack.push(shop)
	shop.open({
		"keeper": "Orrin's Goods",
		"gold": gold,
		"stock": [
			{"id": "potion", "name": "Healing draught", "price": 25, "stock": 5},
			{"id": "arrow", "name": "Arrow bundle", "price": 12, "stock": 10},
			{"id": "map", "name": "Hollow map", "price": 90, "stock": 1},
			{"id": "charm", "name": "Warding charm", "price": 140, "stock": 2},
		],
		"inventory": [
			{"id": "pelt", "name": "Wolf pelt", "price": 8, "count": 4},
			{"id": "ember", "name": "Ember stone", "price": 30, "count": 2},
		],
	})
	shop.bought.connect(func(id: String, qty: int, cost: int): gold -= cost; hud.notify("Bought %d x %s" % [qty, id]))
	shop.sold.connect(func(id: String, qty: int, earned: int): gold += earned; hud.notify("Sold %d x %s" % [qty, id]))


## The HUD shows while nothing is open over the game.
func _sync_hud() -> void:
	hud.visible = playing and stack.get_depth() == 0


# ---------------------------------------------------------------------------------------------------------------------
# Loading, save slots, game over, leaderboard, credits


## What a game would read from its save folder. `saved_at` is a Unix time and `playtime` is seconds.
func _demo_saves() -> Array:
	return [
		{"id": "auto", "name": "Autosave", "location": "Hollow Gate", "playtime": 8040, "saved_at": 1797100800, "auto": true},
		{"id": "slot1", "name": "Before the bridge", "location": "The Fen", "playtime": 3725, "saved_at": 1797000000},
	]


func _open_load_slots() -> void:
	_open_save_slots("load")


func _open_save_slots(mode: String) -> void:
	var slots := SaveSlots.new()
	stack.push(slots)
	slots.open(mode, _demo_saves(), 6)
	slots.closed.connect(func(): stack.pop())
	slots.load_requested.connect(func(_id: String): _show_loading())
	slots.save_requested.connect(func(id: String): hud.notify("Saved to " + id, "success"); stack.pop())


## A fake load: the bar fills over a couple of seconds, and the game starts when the player says so.
func _show_loading() -> void:
	var loading := Loading.new()
	loading.game_name = "Lantern Run"
	loading.wait_for_input = true
	loading.set_tips([tr("A lantern burns longer when you walk slowly."), tr("Marra sells maps. Orrin buys pelts.")])
	stack.clear()
	stack.push(loading)
	loading.set_progress(0.0, tr("Lighting the lanterns"))
	loading.finished.connect(_start_game)
	var tween := create_tween()
	tween.tween_method(func(value: float): loading.set_progress(value, tr("Building the forest") if value > 0.5 else ""), 0.0, 1.0, 2.0)


func _open_game_over() -> void:
	var over := GameOver.new()
	stack.push(over)
	over.show_result({"heading": tr("You fell"), "reason": tr("The light went out in the Hollow."), "stats": {tr("Gold"): str(gold)}, "can_load": true})
	over.retry_requested.connect(_start_game)
	over.load_requested.connect(func(): _open_save_slots("load"))
	over.menu_requested.connect(_show_main_menu)


func _open_leaderboard() -> void:
	var board := Leaderboard.new()
	stack.push(board)
	board.set_scopes([{"id": "world", "label": tr("World")}, {"id": "friends", "label": tr("Friends")}])
	board.closed.connect(func(): stack.pop())
	board.scope_changed.connect(func(id: String): _fill_leaderboard(board, id))
	_fill_leaderboard(board, "world")


func _fill_leaderboard(board: Leaderboard, scope: String) -> void:
	var list: Array = []
	var count := 5000 if scope == "world" else 6
	for i in count:
		list.append({"name": "Player %d" % (i + 1), "score": 120000 - i * 11, "me": i == count / 3})
	board.set_entries(list)


func _open_credits() -> void:
	var credits := Credits.new()
	credits.game_name = "Lantern Run"
	stack.push(credits)
	credits.set_sections([
		{"title": tr("Design"), "people": [{"role": tr("Director"), "name": "Ada Marsh"}, {"role": tr("Level design"), "name": "Joss Reed"}]},
		{"title": tr("Thanks"), "people": [{"role": tr("Fonts"), "name": "Inter", "url": "https://rsms.me/inter/"}]},
	])
	credits.closed.connect(func(): stack.pop())
	credits.finished.connect(func(): stack.pop())
	credits.link_requested.connect(func(url: String): hud.notify(url))
