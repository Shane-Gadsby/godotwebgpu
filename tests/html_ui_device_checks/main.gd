extends Control
## The device-check kit: a page that lists every hands-on check of the phone and gamepad hand-off cards, each with Pass / Fail
## buttons and a notes field. A result is saved to user://device_checks.json and printed as one `DEVICE_CHECK {json}` console line
## (read over USB by CDP on a phone); things that happen on the board and the widgets print `DEVICE_EVENT {json}` lines.
## Run with `-- --selfcheck` to let the kit drive its own pad path with injected joypad events (selfcheck.gd).

const Checks := preload("res://checks.gd")
const RESULTS_PATH := "user://device_checks.json"
const SWIPE_IDLE := 0.3 ## seconds the scroll position must stand still after the finger left, for a swipe to be over
const TAP_WINDOW := 0.25

@onready var page: HtmlView = $Column/Page
@onready var drop_slot: Button = $Column/DropSlot

var results := {} ## check id -> {result, note, at}
var ratings := {"swipe": 0, "tap": 0}
var swipes: Array[Dictionary] = []
var counters := {"taps": 0, "drags": 0, "long_press": 0, "swipe_events": 0, "board_drops": 0}
var pinch_scale := 1.0
var _selfcheck: Node

# One scroll measurement at a time: the carousel or the list under a finger, then its momentum.
var _track := {}


func _ready() -> void:
	_load_results()
	page.load_html_string(_build_html())
	page.update_now()
	_bind()
	_apply_results()
	_update_pads()
	_update_emulate_button()
	Input.joy_connection_changed.connect(func(_device: int, _connected: bool) -> void: _update_pads())
	drop_slot.dropped.connect(func(card_name: String) -> void:
		_emit("drop", {"target": "godot_button", "card": card_name}))
	print("DEVICE_KIT ready ", JSON.stringify(_device_info()))
	page.grab_focus()
	if "--dump-layout" in OS.get_cmdline_user_args():
		await get_tree().create_timer(1.0).timeout
		print(page.dump_layout())
		get_tree().quit()
		return
	if "--selfcheck" in OS.get_cmdline_user_args():
		_selfcheck = load("res://selfcheck.gd").new()
		add_child(_selfcheck)
		_selfcheck.run(self)


# ---- The page ----

func _build_html() -> String:
	var template := FileAccess.get_file_as_string("res://page.html")
	var html := ""
	var last_card := -1
	for check in Checks.CHECKS:
		if check.card != last_card:
			last_card = check.card
			html += "<h2>%s</h2>" % Checks.CARD_TITLES.get(check.card, "Card %d" % check.card).xml_escape()
		html += _check_html(check)
	return template.replace("{{CHECKS}}", html)


func _check_html(check: Dictionary) -> String:
	var h := "<div class='check' data-id='%s'>" % check.id
	h += "<h3><span class='tag'>card %d, step %d</span>%s</h3>" % [check.card, check.step, str(check.title).xml_escape()]
	h += "<p class='do'>%s</p>" % str(check.do).xml_escape()
	h += "<p class='expect'>Expect: %s</p>" % str(check.expect).xml_escape()
	h += _widget_html(check.widget)
	h += "<div class='row'><button class='passb'>Pass</button><button class='failb'>Fail</button>"
	h += "<input class='note' type='text' placeholder='notes'><span class='state'>pending</span></div>"
	return h + "</div>"


func _widget_html(widget: String) -> String:
	match widget:
		"board":
			return "<div class='widget'>Use the drag board pinned at the top of the page.</div>"
		"pinch":
			return "<div class='widget'><div class='pinch' id='pinchframe'><div id='pinchpanel'>Pinch me<span id='pinchinfo'>scale 1.00</span></div></div>" \
					+ "<div class='row'><button id='pinchreset'>Reset the panel</button></div></div>"
		"hold":
			return "<div class='widget'><div id='hold' draggable='true'>Hold me</div><div id='holdinfo'>long press: 0 | lifted: 0 | released: 0</div></div>"
		"plain":
			return "<div class='widget'><p id='plain'>A plain paragraph: long-press a word here. Android's own selection handles must not appear " \
					+ "(the page is a canvas, and HtmlView selects page text by touch only with its option on: step 10).</p></div>"
		"select":
			return "<div class='widget'><button id='seltoggle'>Text selection by touch: OFF</button>" \
					+ "<p id='selectable'>The sentence you long-press: Wednesday carried an unusually heavy parcel across the harbour, and nobody noticed " \
					+ "until the lanterns were lit. Keep going past the edge of the screen to try the scrolling of the end handle.</p>" \
					+ "<p id='noselect'>This grey line has user-select: none, so a long press leaves it alone.</p>" \
					+ "<div id='selinfo'>long presses: 0</div></div>"
		"swipe":
			var cells := ""
			for i in range(1, 13):
				cells += "<div class='cell' draggable='true' data-n='%d'>Item %d</div>" % [i, i]
			var rows := ""
			for i in range(1, 41):
				rows += "<div class='rowitem' draggable='true' data-n='%d'>Row %d</div>" % [i, i]
			var h := "<div class='widget'><div id='carousel'>%s</div><div id='list'>%s</div>" % [cells, rows]
			h += "<div id='swipeinfo'>no swipe yet</div><div id='taps'>taps: 0 | drags started: 0 | swipe events: 0</div>"
			h += _rating_html("swipe", "Swipe feel") + _rating_html("tap", "Tap feel") + "</div>"
			return h
	return ""


func _rating_html(kind: String, label: String) -> String:
	var h := "<div class='rate'><span class='ratelabel'>%s</span>" % label
	for v in range(1, 6):
		h += "<button class='ratebtn' data-rate='%s' data-value='%d'>%d</button>" % [kind, v, v]
	return h + "</div>"


# ---- Listeners ----

func _bind() -> void:
	for check_el in page.query_selector_all(".check"):
		var id: String = check_el.get_attribute("data-id")
		check_el.query_selector(".passb").add_event_listener("click", _on_verdict.bind(id, "pass"))
		check_el.query_selector(".failb").add_event_listener("click", _on_verdict.bind(id, "fail"))
		check_el.query_selector(".note").add_event_listener("input", _on_note.bind(id))
	page.get_element_by_id("emu").add_event_listener("click", _on_emulate_toggle)
	page.get_element_by_id("reset").add_event_listener("click", _on_reset_board)
	page.get_element_by_id("clear").add_event_listener("click", _on_clear)

	for card in page.query_selector_all(".card"):
		card.add_event_listener("dragstart", _on_card_dragstart)
		card.add_event_listener("dragend", _on_card_dragend)
	for slot in page.query_selector_all(".slot"):
		slot.add_event_listener("dragover", _on_slot_dragover)
		slot.add_event_listener("drop", _on_slot_drop)

	var frame := page.get_element_by_id("pinchframe")
	if frame:
		frame.add_event_listener("-godot-pinch", _on_pinch)
		frame.add_event_listener("-godot-gestureend", _on_gesture_end)
		page.get_element_by_id("pinchreset").add_event_listener("click", func(_e: HtmlEvent) -> void: _set_pinch(1.0))
	var seltoggle := page.get_element_by_id("seltoggle")
	if seltoggle:
		seltoggle.add_event_listener("click", _on_selection_toggle)
		page.get_element_by_id("selectable").add_event_listener("-godot-long-press", func(_e: HtmlEvent) -> void: _count("long_press"))
		page.get_element_by_id("noselect").add_event_listener("-godot-long-press", func(_e: HtmlEvent) -> void: _count("long_press"))
	var hold := page.get_element_by_id("hold")
	if hold:
		hold.add_event_listener("-godot-long-press", func(_e: HtmlEvent) -> void: _count("long_press"))
		hold.add_event_listener("dragstart", func(_e: HtmlEvent) -> void: _hold_event("lifted"))
		hold.add_event_listener("dragend", func(_e: HtmlEvent) -> void: _hold_event("released"))
	var carousel := page.get_element_by_id("carousel")
	if carousel:
		_bind_scroller(carousel, "carousel")
		_bind_scroller(page.get_element_by_id("list"), "list")
	for b in page.query_selector_all(".ratebtn"):
		b.add_event_listener("click", _on_rate)


func _bind_scroller(el: HtmlElement, kind: String) -> void:
	el.add_event_listener("pointerdown", _on_scroller_down.bind(el, kind))
	el.add_event_listener("pointerup", _on_scroller_up)
	el.add_event_listener("pointercancel", _on_scroller_up)
	el.add_event_listener("-godot-swipe", _on_swipe_event.bind(kind))
	el.add_event_listener("click", _on_tap.bind(kind))
	el.add_event_listener("dragstart", func(_e: HtmlEvent) -> void: _count("drags"))


# ---- Verdicts and saving ----

func _on_verdict(_event: HtmlEvent, id: String, verdict: String) -> void:
	var rec: Dictionary = results.get(id, {"note": ""})
	rec["result"] = verdict
	rec["at"] = Time.get_datetime_string_from_system(true)
	results[id] = rec
	_apply_result(id)
	_save_and_print(id)


func _on_note(event: HtmlEvent, id: String) -> void:
	var rec: Dictionary = results.get(id, {"result": "pending"})
	rec["note"] = str(event.current_target.value)
	rec["at"] = Time.get_datetime_string_from_system(true)
	results[id] = rec
	_save_and_print(id)


func _save_and_print(id: String) -> void:
	var check := _check_by_id(id)
	var line := {"id": id, "card": check.get("card", 0), "step": check.get("step", 0),
			"result": results[id].get("result", "pending"), "note": results[id].get("note", ""), "at": results[id].get("at", "")}
	if id == "touch.swipe_feel":
		line["ratings"] = ratings
		line["swipes"] = swipes.slice(-12)
		line["taps"] = counters.taps
		line["drags_started"] = counters.drags
	if id == "touch.pinch":
		line["scale"] = snappedf(pinch_scale, 0.01)
	print("DEVICE_CHECK ", JSON.stringify(line))
	_save()


func _save() -> void:
	var f := FileAccess.open(RESULTS_PATH, FileAccess.WRITE)
	if f == null:
		push_warning("device checks: cannot write %s" % RESULTS_PATH)
		return
	f.store_string(JSON.stringify({"device": _device_info(), "results": results, "ratings": ratings, "swipes": swipes.slice(-40),
			"counters": counters}, "\t"))


func _load_results() -> void:
	if not FileAccess.file_exists(RESULTS_PATH):
		return
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(RESULTS_PATH))
	if data is Dictionary:
		results = data.get("results", {})
		ratings = data.get("ratings", ratings)


func _apply_results() -> void:
	for id in results:
		_apply_result(id)
	for kind in ratings:
		_show_rating(kind)


func _apply_result(id: String) -> void:
	for check_el in page.query_selector_all(".check"):
		if check_el.get_attribute("data-id") != id:
			continue
		var verdict: String = results[id].get("result", "pending")
		for c in ["pass", "fail"]:
			check_el.remove_class(c)
		if verdict != "pending":
			check_el.add_class(verdict)
		check_el.query_selector(".passb").toggle_class("on", verdict == "pass")
		check_el.query_selector(".failb").toggle_class("on", verdict == "fail")
		check_el.query_selector(".state").text_content = verdict
		check_el.query_selector(".note").value = str(results[id].get("note", ""))


func _check_by_id(id: String) -> Dictionary:
	for c in Checks.CHECKS:
		if c.id == id:
			return c
	return {}


func _on_clear(_event: HtmlEvent) -> void:
	results.clear()
	ratings = {"swipe": 0, "tap": 0}
	swipes.clear()
	for c in counters:
		counters[c] = 0
	if FileAccess.file_exists(RESULTS_PATH):
		DirAccess.remove_absolute(ProjectSettings.globalize_path(RESULTS_PATH))
	for check_el in page.query_selector_all(".check"):
		for c in ["pass", "fail"]:
			check_el.remove_class(c)
		check_el.query_selector(".passb").remove_class("on")
		check_el.query_selector(".failb").remove_class("on")
		check_el.query_selector(".state").text_content = "pending"
		check_el.query_selector(".note").value = ""
	for kind in ratings:
		_show_rating(kind)
	_update_counters()
	print("DEVICE_EVENT ", JSON.stringify({"type": "cleared"}))


# ---- The environment bar ----

func _device_info() -> Dictionary:
	var pads: Array = []
	for id in Input.get_connected_joypads():
		pads.append({"id": id, "name": Input.get_joy_name(id), "guid": Input.get_joy_guid(id)})
	return {"os": OS.get_name(), "model": OS.get_model_name(), "version": Engine.get_version_info().get("string", ""),
			"screen": DisplayServer.screen_get_size(), "emulate_mouse_from_touch": Input.emulate_mouse_from_touch,
			"touchscreen": DisplayServer.is_touchscreen_available(), "pads": pads}


func _update_pads() -> void:
	var names: Array[String] = []
	for id in Input.get_connected_joypads():
		names.append("%d: %s" % [id, Input.get_joy_name(id)])
	page.get_element_by_id("pads").text_content = "Gamepads: " + (", ".join(names) if not names.is_empty() else "none connected")
	_emit("pads", {"pads": names})


func _on_selection_toggle(_event: HtmlEvent) -> void:
	page.touch_text_selection = not page.touch_text_selection
	var btn := page.get_element_by_id("seltoggle")
	btn.text_content = "Text selection by touch: " + ("ON" if page.touch_text_selection else "OFF")
	btn.toggle_class("on", page.touch_text_selection)
	_emit("touch_text_selection", {"value": page.touch_text_selection})


func _on_emulate_toggle(_event: HtmlEvent) -> void:
	Input.emulate_mouse_from_touch = not Input.emulate_mouse_from_touch
	_update_emulate_button()
	_emit("emulate_mouse_from_touch", {"value": Input.emulate_mouse_from_touch})


func _update_emulate_button() -> void:
	var on := Input.emulate_mouse_from_touch
	var btn := page.get_element_by_id("emu")
	btn.text_content = "emulate mouse from touch: " + ("ON" if on else "OFF")
	btn.toggle_class("on", on)
	btn.toggle_class("off", not on)
	page.get_element_by_id("touchinfo").text_content = "touch screen: %s" % ("yes" if DisplayServer.is_touchscreen_available() else "no")


# ---- The drag board ----

func _on_card_dragstart(event: HtmlEvent) -> void:
	var card: HtmlElement = event.current_target
	event.data_transfer.set_data("application/x-card", {"name": card.get_attribute("data-name")})
	event.data_transfer.effect_allowed = "move"
	_board_info("dragging %s" % card.get_attribute("data-name"))
	_emit("dragstart", {"card": card.get_attribute("data-name")})


func _on_card_dragend(event: HtmlEvent) -> void:
	var card: HtmlElement = event.current_target
	var effect: String = event.data_transfer.drop_effect
	_emit("dragend", {"card": card.get_attribute("data-name"), "effect": effect})
	if effect == "none":
		_board_info("%s: no drop" % card.get_attribute("data-name"))


func _on_slot_dragover(event: HtmlEvent) -> void:
	var slot: HtmlElement = event.current_target
	if event.data_transfer.has_data("application/x-card") and slot.query_selector(".card") == null:
		event.prevent_default()


func _on_slot_drop(event: HtmlEvent) -> void:
	var slot: HtmlElement = event.current_target
	var card: HtmlElement = event.data_transfer.source
	if card == null or slot.query_selector(".card") != null:
		return
	var old_slot := card.closest(".slot")
	if old_slot:
		old_slot.remove_class("full")
	slot.append_child(card)
	slot.add_class("full")
	counters.board_drops += 1
	_board_info("%s landed in slot %s" % [card.get_attribute("data-name"), slot.get_attribute("data-slot")])
	_emit("drop", {"target": "slot %s" % slot.get_attribute("data-slot"), "card": card.get_attribute("data-name")})


func _on_reset_board(_event: HtmlEvent) -> void:
	var cards := page.get_element_by_id("cards")
	for n in range(1, 5):
		var card := page.query_selector(".card[data-name='Card %d']" % n)
		var slot := card.closest(".slot")
		if slot:
			slot.remove_class("full")
		cards.append_child(card)
	drop_slot.reset()
	_board_info("cards back in the list")


func _board_info(text: String) -> void:
	page.get_element_by_id("boardinfo").text_content = text


## Where each card is: {"Card 1": "slot 3", "Card 2": "list", ...}. The pad self-check reads it.
func board_state() -> Dictionary:
	var state := {}
	for card in page.query_selector_all(".card"):
		var slot := card.closest(".slot")
		state[card.get_attribute("data-name")] = ("slot %s" % slot.get_attribute("data-slot")) if slot else "list"
	return state


# ---- Pinch, hold, swipe ----

func _on_pinch(event: HtmlEvent) -> void:
	_set_pinch(clampf(pinch_scale * event.scale_delta, 0.3, 4.0))
	event.prevent_default()


func _set_pinch(value: float) -> void:
	pinch_scale = value
	page.get_element_by_id("pinchpanel").set_style("transform", "scale(%s)" % value)
	page.get_element_by_id("pinchinfo").text_content = "scale %.2f" % value


func _on_gesture_end(_event: HtmlEvent) -> void:
	_emit("pinch", {"scale": snappedf(pinch_scale, 0.01)})


func _hold_event(kind: String) -> void:
	counters["hold_" + kind] = counters.get("hold_" + kind, 0) + 1
	_update_hold()
	_emit("hold_" + kind, {})


func _update_hold() -> void:
	page.get_element_by_id("holdinfo").text_content = "long press: %d | lifted: %d | released: %d" % [
			counters.long_press, counters.get("hold_lifted", 0), counters.get("hold_released", 0)]
	var selinfo := page.get_element_by_id("selinfo")
	if selinfo:
		selinfo.text_content = "long presses: %d" % counters.long_press


func _count(what: String) -> void:
	counters[what] += 1
	_update_hold()
	_update_counters()
	_emit(what, {"n": counters[what]})


func _update_counters() -> void:
	var el := page.get_element_by_id("taps")
	if el:
		el.text_content = "taps: %d | drags started: %d | swipe events: %d" % [counters.taps, counters.drags, counters.swipe_events]


func _on_tap(event: HtmlEvent, kind: String) -> void:
	var item: HtmlElement = event.target
	counters.taps += 1
	_update_counters()
	_emit("tap", {"kind": kind, "item": item.text_content})


func _on_swipe_event(event: HtmlEvent, kind: String) -> void:
	counters.swipe_events += 1
	_update_counters()
	_emit("swipe_event", {"kind": kind, "direction": event.direction, "velocity": event.velocity, "delta": event.delta})


func _on_scroller_down(event: HtmlEvent, el: HtmlElement, kind: String) -> void:
	_track = {"kind": kind, "el": el, "t0": Time.get_ticks_msec() / 1000.0, "finger0": event.position,
			"finger1": event.position, "scroll0": el.get_scroll_position(), "last": el.get_scroll_position(),
			"last_t": Time.get_ticks_msec() / 1000.0, "peak": 0.0, "up": false, "still": 0.0, "moved": 0.0}


func _on_scroller_up(event: HtmlEvent) -> void:
	if _track.is_empty():
		return
	_track.up = true
	_track.finger1 = event.position
	_track.up_t = Time.get_ticks_msec() / 1000.0


func _process(delta: float) -> void:
	if _track.is_empty():
		return
	var el: HtmlElement = _track.el
	var now := Time.get_ticks_msec() / 1000.0
	var s := el.get_scroll_position()
	var dt := maxf(now - _track.last_t, 0.001)
	var speed: float = (s - _track.last).length() / dt
	_track.peak = maxf(_track.peak, speed)
	if s != _track.last:
		_track.still = 0.0
		_track.moved = (s - _track.scroll0).length()
	else:
		_track.still += delta
	_track.last = s
	_track.last_t = now
	if _track.up and _track.still >= SWIPE_IDLE:
		_finish_swipe(now)
	elif _track.up and _track.moved == 0.0 and now - _track.up_t >= TAP_WINDOW:
		_track = {} # a tap, counted by click


func _finish_swipe(now: float) -> void:
	var rec := {"kind": _track.kind, "finger_px": snappedf((_track.finger1 - _track.finger0).length(), 0.1),
			"scrolled_px": snappedf(_track.moved, 0.1), "ms": int((_track.up_t - _track.t0) * 1000.0),
			"total_ms": int((now - _track.t0 - SWIPE_IDLE) * 1000.0), "peak_px_s": int(_track.peak)}
	rec["avg_px_s"] = int(rec.finger_px / maxf(rec.ms / 1000.0, 0.001))
	swipes.append(rec)
	page.get_element_by_id("swipeinfo").text_content = "%s: finger %s px in %d ms (%d px/s), scrolled %s px, peak %d px/s" % [
			rec.kind, rec.finger_px, rec.ms, rec.avg_px_s, rec.scrolled_px, rec.peak_px_s]
	_emit("swipe", rec)
	_track = {}
	_save()


func _on_rate(event: HtmlEvent) -> void:
	var b: HtmlElement = event.current_target
	var kind: String = b.get_attribute("data-rate")
	ratings[kind] = int(b.get_attribute("data-value"))
	_show_rating(kind)
	print("DEVICE_CHECK ", JSON.stringify({"id": "rating." + kind, "result": str(ratings[kind]), "note": "", "at": Time.get_datetime_string_from_system(true)}))
	_save()


func _show_rating(kind: String) -> void:
	for b in page.query_selector_all(".ratebtn"):
		if b.get_attribute("data-rate") == kind:
			b.toggle_class("on", int(b.get_attribute("data-value")) == ratings[kind])


func _emit(type: String, data: Dictionary) -> void:
	var line := data.duplicate()
	line["type"] = type
	line["t"] = Time.get_ticks_msec()
	print("DEVICE_EVENT ", JSON.stringify(line))
