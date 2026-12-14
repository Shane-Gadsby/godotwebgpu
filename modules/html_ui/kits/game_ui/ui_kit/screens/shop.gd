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
var _deal := {}   # {mode, id, quantity}
var _tab := "buy"


func _init() -> void:
	super()
	document = preload("shop.html")


func _ready() -> void:
	el("plus").add_event_listener("click", func(_e): _step(1))
	el("minus").add_event_listener("click", func(_e): _step(-1))
	el("confirm-yes").add_event_listener("click", func(_e): _confirm())
	el("confirm-no").add_event_listener("click", func(_e): el("confirm").close("cancel"))
	el("tab-buy").add_event_listener("click", func(_e): _show_tab("buy"))
	el("tab-sell").add_event_listener("click", func(_e): _show_tab("sell"))
	_show_tab("buy")
	_rebuild()


func open(data: Dictionary) -> void:
	stock = []
	for s in data.get("stock", []):
		stock.append(s)
	inventory = []
	for i in data.get("inventory", []):
		inventory.append(i)
	gold = int(data.get("gold", 0))
	el("keeper").text_content = String(data.get("keeper", ""))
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
	el("confirm-title").text_content = tr("Buy") if mode == "buy" else tr("Sell")
	_refresh_deal()
	el("confirm").show_modal()


func _show_tab(tab: String) -> void:
	_tab = tab
	el("tab-buy").set_attribute("aria-selected", "true" if tab == "buy" else "false")
	el("tab-sell").set_attribute("aria-selected", "true" if tab == "sell" else "false")
	# A narrow screen shows one list at a time; a wide one shows both, and the tabs are not drawn.
	if tab == "buy":
		el("buy-panel").remove_attribute("data-hidden")
		el("sell-panel").set_attribute("data-hidden", "")
	else:
		el("sell-panel").remove_attribute("data-hidden")
		el("buy-panel").set_attribute("data-hidden", "")


func _rebuild() -> void:
	if el("stock") == null:
		return
	el("gold").text_content = str(gold)
	var html := ""
	for s in stock:
		var unaffordable := gold < int(s.price) or int(s.get("stock", 99)) <= 0
		html += "<li><button class=\"ui-ware%s\" data-mode=\"buy\" data-id=\"%s\"><span class=\"name\">%s</span><span class=\"qty\">%s</span><span class=\"price\">%d</span></button></li>" % [
			" -unaffordable" if unaffordable else "", String(s.id).xml_escape(true), String(s.name).xml_escape(), ("x%d" % s.stock) if s.has("stock") else "", int(s.price)]
	el("stock").inner_html = html
	html = ""
	for i in inventory:
		html += "<li><button class=\"ui-ware\" data-mode=\"sell\" data-id=\"%s\"><span class=\"name\">%s</span><span class=\"qty\">x%d</span><span class=\"price\">%d</span></button></li>" % [
			String(i.id).xml_escape(true), String(i.name).xml_escape(), int(i.get("count", 1)), int(i.price)]
	el("wares").inner_html = html
	if inventory.is_empty():
		el("sell-empty").remove_attribute("hidden")
	else:
		el("sell-empty").set_attribute("hidden", "")
	for button in query_selector_all(".ui-ware"):
		var mode := button.get_attribute("data-mode")
		var id := button.get_attribute("data-id")
		button.add_event_listener("click", func(_e): begin_deal(mode, id))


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
	el("qty").text_content = str(_deal.quantity)
	var verb := tr("Buy %d x %s for %d gold?") if _deal.mode == "buy" else tr("Sell %d x %s for %d gold?")
	el("confirm-text").text_content = verb % [_deal.quantity, ware.name, total]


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
	el("message").text_content = text
