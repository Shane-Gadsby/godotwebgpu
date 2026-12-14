# What the harness does to the page, one step at a time. check.py reads the log the AT-SPI side wrote, not the times.
extends Node

var view: HtmlView
var t0 := 0
var steps := [
	[3.0, "focus", "f"],
	[4.0, "select", "f 2 5"],
	[6.0, "select", "f 3 3"],
	[8.0, "focus", "t"],
	[9.0, "select", "t 4 4"],
	[11.0, "select", "t 1 1"],
	[13.0, "select", "t 0 7"],
	[15.0, "value", "f hello"],
	[18.0, "status", "Saved one"],
	[21.0, "announce", "Announced one"],
	[24.0, "announce", "Announced one"],
	[27.0, "status", "Saved two"],
	[30.0, "alert", "Alert text"],
	[33.0, "announce_assertive", "Announced two"],
	[37.0, "quit", ""],
]

func _ready() -> void:
	view = HtmlView.new()
	add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(800, 600)
	view.focus_mode = Control.FOCUS_ALL
	view.load_html_string("<body style='margin:8px'><h1>AT-SPI probe</h1>" \
		+ "<input id=f aria-label='Name' value='hello world' style='width:200px'><br>" \
		+ "<textarea id=t aria-label='Notes' cols=30 rows=4>ab\ncd ef</textarea>" \
		+ "<textarea id=w aria-label='Wrapped' cols=8 rows=6>alpha beta gamma delta</textarea>" \
		+ "<div id=st role=status></div><div id=al role=alert></div></body>")
	t0 = Time.get_ticks_msec()
	view.grab_focus()

func _process(_delta: float) -> void:
	if steps.is_empty():
		return
	var t := (Time.get_ticks_msec() - t0) / 1000.0
	if t < steps[0][0]:
		return
	var s: Array = steps.pop_front()
	print("PROBE t=%.2f %s %s" % [t, s[1], s[2]])
	var a: PackedStringArray = str(s[2]).split(" ")
	match s[1]:
		"focus": view.get_element_by_id(a[0]).focus()
		"select": view.get_element_by_id(a[0]).set_selection_range(int(a[1]), int(a[2]))
		"value": view.get_element_by_id(a[0]).set_attribute("value", a[1])
		"status": view.get_element_by_id("st").text_content = s[2]
		"alert": view.get_element_by_id("al").text_content = s[2]
		"announce": view.announce(s[2], false)
		"announce_assertive": view.announce(s[2], true)
		"quit": get_tree().quit()
