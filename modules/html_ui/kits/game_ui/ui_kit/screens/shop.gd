extends "ui_screen.gd"
## A shop: what is for sale, what the player can sell, and a quantity step before the deal.
##
##   shop.open({"keeper": "Orrin's Goods", "stock": [{"id": "potion", "name": "Potion", "price": 25, "stock": 5}],
##              "inventory": [{"id": "pelt", "name": "Wolf pelt", "price": 8, "count": 3}], "gold": 120})
##   shop.bought.connect(func(id, qty, cost): ...)     # the shop updates its own gold and stock; the game gives the item
##   shop.sold.connect(func(id, qty, earned): ...)
##
## `price` in `inventory` is what the shopkeeper pays. A ware the player cannot afford is dimmed and says why when it is chosen.

signal bought(id: String, quantity: int, cost: int)
signal sold(id: String, quantity: int, earned: int)
signal closed

var stock: Array[Dictionary] = []
var inventory: Array[Dictionary] = []
var gold := 0
# What the page shows, all of it read by the page's bindings (keeper, gold, message, the two lists, the open deal).
var keeper := ""
var message := ""
var shown_tab := "buy"
var buy_rows: Array[Dictionary] = []
var sell_rows: Array[Dictionary] = []
var deal_title := ""
var deal_text := ""
var deal_quantity := 1
var _deal := {}   # {mode, id, quantity}


func _init() -> void:
	super()
	document = preload("shop.html")
	model = self


func _ready() -> void:
	_rebuild()


func open(data: Dictionary) -> void:
	stock = []
	for s in data.get("stock", []):
		stock.append(s)
	inventory = []
	for i in data.get("inventory", []):
		inventory.append(i)
	gold = int(data.get("gold", 0))
	keeper = String(data.get("keeper", ""))
	notify_changed("keeper")
	_rebuild()


func get_gold() -> int:
	return gold


## Starts a deal as a click on a ware would. mode is "buy" or "sell".
func begin_deal(mode: String, id: String) -> void:
	var ware := _find(stock if mode == "buy" else inventory, id)
	if ware.is_empty():
		return
	if mode == "buy" and int(ware.get("stock", 99)) <= 0:
		_say(tr("Sold out."))
		return
	if mode == "buy" and gold < int(ware.price):
		_say(tr("You cannot afford that."))
		return
	_deal = {"mode": mode, "id": id, "quantity": 1}
	deal_title = tr("Buy") if mode == "buy" else tr("Sell")
	_refresh_deal()
	el("confirm").show_modal()


# The tab list is the engine's; the page shows the list of the tab that opens (a wide screen shows both and draws no tabs).
func _on_tab_changed(event: HtmlEvent) -> void:
	shown_tab = "sell" if event.related_target.get_id() == "tab-sell" else "buy"
	notify_changed("shown_tab")


# What the two lists show, as plain rows: the page's templates read these, nothing here builds markup.
func _rebuild() -> void:
	buy_rows = []
	for s in stock:
		buy_rows.append({
			"id": String(s.id), "name": String(s.name), "price": int(s.price),
			"qty": ("x%d" % s.stock) if s.has("stock") else "",
			"unaffordable": gold < int(s.price) or int(s.get("stock", 99)) <= 0,
		})
	sell_rows = []
	for i in inventory:
		sell_rows.append({"id": String(i.id), "name": String(i.name), "price": int(i.price), "qty": "x%d" % int(i.get("count", 1))})
	notify_changed("gold")
	notify_changed("buy_rows")
	notify_changed("sell_rows")


func _find(list: Array[Dictionary], id: String) -> Dictionary:
	for item in list:
		if item.id == id:
			return item
	return {}


func _max_quantity() -> int:
	if _deal.is_empty():
		return 1
	if _deal.mode == "buy":
		var ware := _find(stock, _deal.id)
		var affordable := gold / maxi(int(ware.price), 1)
		return maxi(1, mini(affordable, int(ware.get("stock", 99))))
	return maxi(1, int(_find(inventory, _deal.id).get("count", 1)))


func _step(delta: int) -> void:
	if _deal.is_empty():
		return
	_deal.quantity = clampi(_deal.quantity + delta, 1, _max_quantity())
	_refresh_deal()


func _refresh_deal() -> void:
	var ware := _find(stock if _deal.mode == "buy" else inventory, _deal.id)
	var total := int(ware.price) * int(_deal.quantity)
	deal_quantity = _deal.quantity
	var verb := tr("Buy %d x %s for %d gold?") if _deal.mode == "buy" else tr("Sell %d x %s for %d gold?")
	deal_text = verb % [_deal.quantity, ware.name, total]
	notify_changed("deal_title")
	notify_changed("deal_quantity")
	notify_changed("deal_text")


func _cancel_deal() -> void:
	_deal = {}
	el("confirm").close("cancel")


func _confirm() -> void:
	if _deal.is_empty():
		return
	var ware := _find(stock if _deal.mode == "buy" else inventory, _deal.id)
	var quantity: int = _deal.quantity
	var total := int(ware.price) * quantity
	if _deal.mode == "buy":
		if gold < total:
			_say(tr("You cannot afford that."))
		else:
			gold -= total
			if ware.has("stock"):
				ware.stock -= quantity
			_add_to_inventory(ware, quantity)
			bought.emit(ware.id, quantity, total)
			_say(tr("Bought %d x %s.") % [quantity, ware.name])
	else:
		gold += total
		ware.count = int(ware.get("count", 1)) - quantity
		if ware.count <= 0:
			inventory.erase(ware)
		sold.emit(ware.id, quantity, total)
		_say(tr("Sold %d x %s.") % [quantity, ware.name])
	_deal = {}
	el("confirm").close("done")
	_rebuild()


## What was bought joins the player's list, at the shop's price less a third, so the Sell side shows it at once.
func _add_to_inventory(ware: Dictionary, quantity: int) -> void:
	var mine := _find(inventory, ware.id)
	if mine.is_empty():
		inventory.append({"id": ware.id, "name": ware.name, "price": maxi(1, int(ware.price) * 2 / 3), "count": quantity})
	else:
		mine.count = int(mine.get("count", 1)) + quantity


func _say(text: String) -> void:
	message = text
	notify_changed("message")
