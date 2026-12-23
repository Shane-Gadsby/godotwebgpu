extends "ui_screen.gd"
## The credits: sections of names that roll by themselves, and that the player can scroll, pause or leave.
##
##   credits.game_name = "Lantern Run"
##   credits.set_sections([
##       {"title": "Design", "people": [{"role": "Director", "name": "Ada Marsh"}, {"role": "Level design", "name": "Joss Reed"}]},
##       {"title": "Thanks", "people": [{"role": "Fonts", "name": "Inter", "url": "https://rsms.me/inter/"}]},
##   ])
##   credits.link_requested.connect(func(url): OS.shell_open(url))   # the kit opens nothing: the game decides what a link does
##   credits.closed.connect(func(): ...)                              # Back, or the cancel action
##   credits.finished.connect(func(): ...)                            # the roll reached its end and waited a moment
##
## The roll stops when the player scrolls or clicks (it goes on after a few seconds), when they press accept (again to go on) and for good under
## reduced motion (Settings > Accessibility): then the list is just a page to read, with the arrow keys or the wheel. A person without a
## `url` is plain text; one with it is a link, and only an http or https one is passed on.

signal closed
signal finished
signal link_requested(url: String)

const SPEED := 48.0       # pixels a second
const RESUME_SECONDS := 3.0
const END_SECONDS := 2.5

var game_name := ""
var speed := SPEED
# What the page shows (its bindings read these).
var sections: Array[Dictionary] = []
var _paused := false
var _hold := 0.0
var _offset := 0.0
var _end_left := END_SECONDS
var _ended := false


func _init() -> void:
	super()
	document = preload("credits.html")
	model = self


func _ready() -> void:
	link_clicked.connect(_on_link)
	set_process(true)
	_focus_roll()


## The roll has the focus, so the arrow keys scroll it and accept pauses it.
func _focus_roll() -> void:
	update_now()
	var scroller := el("scroller")
	if scroller != null:
		scroller.focus()


func set_sections(list: Array) -> void:
	sections = []
	for entry in list:
		var people: Array[Dictionary] = []
		for person in entry.get("people", []):
			var data: Dictionary = person if person is Dictionary else {"name": String(person)}
			var url := String(data.get("url", ""))
			people.append({
				"key": "%s|%s" % [data.get("role", ""), data.get("name", "")], "role": String(data.get("role", "")), "name": String(data.get("name", "")),
				"url": url, "has_url": _is_web_address(url),
			})
		sections.append({"key": String(entry.get("title", "")), "title": String(entry.get("title", "")), "people": people})
	_offset = 0.0
	_ended = false
	_end_left = END_SECONDS
	notify_changed("sections")
	notify_changed("game_name")
	_focus_roll()


func is_paused() -> bool:
	return _paused


func _is_web_address(url: String) -> bool:
	return url.begins_with("https://") or url.begins_with("http://")


func _on_link(href: String, _element: HtmlElement) -> void:
	if _is_web_address(href):
		link_requested.emit(href)


func _toggle_pause() -> void:
	_paused = not _paused


# A wheel turn or a press on the page: the player has the scroll bar for now.
func _on_user_scroll() -> void:
	_hold = RESUME_SECONDS


func _process(delta: float) -> void:
	var scroller := el("scroller")
	if scroller == null or _paused or sections.is_empty() or wants_reduced_motion():
		return
	if _hold > 0.0:
		_hold -= delta
		if _hold <= 0.0:
			_offset = scroller.get_scroll_position().y  # go on from where the player left it
		return
	var room := scroller.get_scroll_size().y - scroller.get_client_size().y
	if room <= 0.0:
		return
	if _offset >= room:
		if not _ended:
			_end_left -= delta
			if _end_left <= 0.0:
				_ended = true
				finished.emit()
		return
	_offset = minf(_offset + speed * delta, room)
	scroller.scroll_to(Vector2(0.0, _offset))


func _on_back() -> void:
	closed.emit()
