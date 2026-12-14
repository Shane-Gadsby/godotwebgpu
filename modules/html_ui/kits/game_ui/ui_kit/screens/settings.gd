extends "ui_screen.gd"
## The Settings screen. Every row with `data-setting="section/name"` is bound to that key of the kit's settings: its control shows the
## stored value, and changing the control stores, applies and saves it. The Controls tab lists the kit's input actions as
## <ui-rebind> rows and shows the "press a key" and conflict dialogs.
##
## Signals: `closed` when Back is pressed (the stack's back does the same through `request_cancel`).

signal closed

const TABS := ["video", "audio", "gameplay", "controls", "access", "language"]
const KEEP_SECONDS := 10.0
const LOCALE_NAMES := {
	"en": "English", "fr": "Français", "de": "Deutsch", "es": "Español", "en_XA": "[!! Éñglìsh !!]",
}

var _tab := "video"
var _keep_left := 0.0
var _keep_before := {}
var _built_bindings := false


func _init() -> void:
	super()
	document = preload("settings.html")


func _ready() -> void:
	var settings: RefCounted = kit.settings
	_fill_resolutions()
	_fill_locales()
	for element in query_selector_all("[data-setting]"):
		_bind_setting(element)
		var key := element.get_attribute("data-setting")
		element.add_event_listener(_event_of(element), _on_control_changed.bind(element))
	var style_select := el("style")
	if style_select:
		style_select.value = kit.style
		style_select.add_event_listener("change", _on_style_changed)
	if not kit.allow_style_choice and el("style-row"):
		el("style-row").remove()
	for tab in query_selector_all("[role=tab]"):
		tab.add_event_listener("click", _on_tab_clicked.bind(tab.get_attribute("data-panel")))
	el("reset").add_event_listener("click", _on_reset)
	el("back").add_event_listener("click", _on_back)
	el("capture-cancel").add_event_listener("click", func(_e): kit.input.cancel_capture())
	el("conflict-swap").add_event_listener("click", func(_e): _resolve("swap"))
	el("conflict-replace").add_event_listener("click", func(_e): _resolve("replace"))
	el("conflict-cancel").add_event_listener("click", func(_e): _resolve("cancel"))
	el("keep-yes").add_event_listener("click", func(_e): _end_keep(true))
	el("keep-no").add_event_listener("click", func(_e): _end_keep(false))
	# Up and Down move between rows even from a <select> (which would step its options): Left and Right change a row, Enter opens a list.
	get_document_element().add_event_listener("keydown", _on_keydown, true)
	kit.input.capture_started.connect(_on_capture_started)
	kit.input.capture_ended.connect(_on_capture_ended)
	settings.changed.connect(_on_setting_changed)
	_build_bindings()
	_show_tab(_tab)
	set_process(true)


func _exit_tree() -> void:
	if kit == null:
		return
	if kit.input.capture_started.is_connected(_on_capture_started):
		kit.input.capture_started.disconnect(_on_capture_started)
		kit.input.capture_ended.disconnect(_on_capture_ended)
		kit.settings.changed.disconnect(_on_setting_changed)
	if kit.input.is_capturing():
		kit.input.cancel_capture()


## Opens a tab by name ("video", "audio", "gameplay", "controls", "access", "language").
func show_tab(tab: String) -> void:
	if TABS.has(tab):
		_show_tab(tab)


func get_tab() -> String:
	return _tab


func _show_tab(tab: String) -> void:
	_tab = tab
	for t in TABS:
		var panel := el("panel-" + t)
		var button := el("tab-" + t)
		if panel:
			if t == tab:
				panel.remove_attribute("hidden")
			else:
				panel.set_attribute("hidden", "")
		if button:
			button.set_attribute("aria-selected", "true" if t == tab else "false")


func _on_tab_clicked(_event: HtmlEvent, tab: String) -> void:
	_show_tab(tab)


func _on_keydown(event: HtmlEvent) -> void:
	var target: HtmlElement = event.target
	if target == null or target.get_tag_name() != "select" or event.alt_key:
		return
	if event.keycode == KEY_DOWN or event.keycode == KEY_UP:
		event.prevent_default()
		event.stop_propagation()
		move_focus(1 if event.keycode == KEY_DOWN else 0)


func _step_tab(delta: int) -> void:
	_show_tab(TABS[wrapi(TABS.find(_tab) + delta, 0, TABS.size())])
	el("tab-" + _tab).focus()


func _input(event: InputEvent) -> void:
	if not is_visible_in_tree():
		return
	if kit.input.is_capturing():
		if kit.input.feed_event(event):
			get_viewport().set_input_as_handled()
		return
	if event.is_action_pressed("ui_kit_tab_next"):
		_step_tab(1)
		get_viewport().set_input_as_handled()
	elif event.is_action_pressed("ui_kit_tab_prev"):
		_step_tab(-1)
		get_viewport().set_input_as_handled()


func _process(delta: float) -> void:
	if _keep_left > 0.0:
		_keep_left -= delta
		var count := el("keep-text")
		if count:
			count.text_content = tr("Going back in %d seconds.") % maxi(ceili(_keep_left), 0)
		if _keep_left <= 0.0:
			_end_keep(false)
	if kit.input.is_capturing() and kit.input.get_capture_age() > kit.input.CAPTURE_TIMEOUT:
		kit.input.cancel_capture()


# ---------------------------------------------------------------------------------------------------------------------
# Settings rows


func _fill_resolutions() -> void:
	var select := el("resolution")
	if select == null:
		return
	var screen := DisplayServer.screen_get_size()
	var html := "<option value=\"\">%s</option>" % tr("Project default")
	for res: String in kit.settings.RESOLUTIONS:
		var parts := res.split("x")
		if DisplayServer.get_name() != "headless" and (int(parts[0]) > screen.x or int(parts[1]) > screen.y):
			continue
		html += "<option value=\"%s\">%s</option>" % [res, res.replace("x", " × ")]
	select.inner_html = html


func _fill_locales() -> void:
	var select := el("locale")
	if select == null:
		return
	var html := "<option value=\"\">%s</option>" % tr("System language")
	for code in kit.get_locales():
		html += "<option value=\"%s\">%s</option>" % [code, LOCALE_NAMES.get(code, code)]
	select.inner_html = html


## The kind of control a row has: "switch" (a button), "range" or "select".
func _kind_of(element: HtmlElement) -> String:
	if element.get_attribute("role") == "switch":
		return "switch"
	return "range" if element.get_attribute("type") == "range" else "select"


func _event_of(element: HtmlElement) -> String:
	match _kind_of(element):
		"switch": return "click"
		"range": return "input"
	return "change"


func _bind_setting(element: HtmlElement) -> void:
	var key := element.get_attribute("data-setting")
	var value: Variant = kit.settings.get_value(key)
	match _kind_of(element):
		"switch":
			element.set_attribute("aria-checked", "true" if value else "false")
			element.text_content = tr("On") if value else tr("Off")
		"range":
			var scale := float(element.get_attribute("data-scale")) if element.has_attribute("data-scale") else 1.0
			element.value = str(roundi(float(value) * scale))
			_update_output(element)
		_:
			element.value = _option_value(element, value)


## The text a <select> holds for a stored value: the stored value itself for a string setting, else the index as text.
func _option_value(element: HtmlElement, value: Variant) -> String:
	return str(value)


func _update_output(element: HtmlElement) -> void:
	var out := element.get_parent().query_selector("output")
	if out:
		out.text_content = "%s%s" % [element.value, out.get_attribute("data-unit")]


func _on_control_changed(_event: HtmlEvent, element: HtmlElement) -> void:
	var key := element.get_attribute("data-setting")
	var value: Variant
	match _kind_of(element):
		"switch":
			value = not bool(kit.settings.get_value(key))
		"range":
			var scale := float(element.get_attribute("data-scale")) if element.has_attribute("data-scale") else 1.0
			value = float(element.value) / scale
			_update_output(element)
		_:
			value = element.value
	var keep := element.get_attribute("data-keep") == "true"
	if keep and _keep_left <= 0.0:
		_keep_before = {"video/mode": kit.settings.get_value("video/mode"), "video/resolution": kit.settings.get_value("video/resolution")}
	kit.settings.set_value(key, value)
	kit.settings.save()
	if keep and DisplayServer.get_name() != "headless":
		_begin_keep()


## A setting changed somewhere else (a reset, the game): the control follows.
func _on_setting_changed(key: String, _value: Variant) -> void:
	for element in query_selector_all("[data-setting]"):
		if element.get_attribute("data-setting") == key:
			_bind_setting(element)


func _on_reset(_event: HtmlEvent = null) -> void:
	match _tab:
		"controls":
			kit.input.reset_all()
		_:
			kit.settings.reset(_tab)
			kit.settings.save()


func _on_back(_event: HtmlEvent = null) -> void:
	closed.emit()


func _on_style_changed(_event: HtmlEvent) -> void:
	kit.set_style(el("style").value)


# ---------------------------------------------------------------------------------------------------------------------
# Keep these display settings


func _begin_keep() -> void:
	_keep_left = KEEP_SECONDS
	el("keep-text").text_content = tr("Going back in %d seconds.") % int(KEEP_SECONDS)
	el("keep").show_modal()


func _end_keep(keep: bool) -> void:
	_keep_left = 0.0
	if el("keep").has_attribute("open"):
		el("keep").close("keep" if keep else "revert")
	if not keep and not _keep_before.is_empty():
		for key in _keep_before:
			kit.settings.set_value(key, _keep_before[key])
		kit.settings.save()
	_keep_before = {}


# ---------------------------------------------------------------------------------------------------------------------
# Controls


func _build_bindings() -> void:
	if _built_bindings:
		return
	_built_bindings = true
	var host := el("bindings")
	var head := create_element("div")
	head.add_class("ui-rebind")
	head.add_class("-head")
	head.set_attribute("aria-hidden", "true")
	head.inner_html = "<span>%s</span><span>%s</span><span>%s</span><span></span>" % [tr("Action"), tr("Keyboard and mouse"), tr("Gamepad")]
	host.append_child(head)
	var group := ""
	for a in kit.input.get_actions():
		if a.group != group:
			group = a.group
			var title := create_element("h3")
			title.add_class("ui-group-title")
			title.text_content = group
			host.append_child(title)
		var row := create_element("ui-rebind")
		row.add_class("ui-rebind")
		row.set_attribute("action", a.action)
		host.append_child(row)


func _on_capture_started(action: String, slot: String) -> void:
	var slot_name := tr("Keyboard and mouse") if slot == "keyboard" else tr("Gamepad")
	el("capture-title").text_content = "%s: %s" % [tr(kit.input.get_label(action)), slot_name]
	el("capture-text").text_content = tr("Press a key or click a mouse button. Escape cancels.") if slot == "keyboard" else tr("Press a button or move a stick. Back cancels.")
	el("capture").show_modal()


func _on_capture_ended(status: String) -> void:
	if el("capture").has_attribute("open"):
		el("capture").close(status)
	if status == "conflict":
		var p: Dictionary = kit.input.get_pending_conflict()
		el("conflict-text").text_content = tr("%s is already used by %s.") % [kit.input.describe(p.event), tr(p.other_label)]
		el("conflict").show_modal()


func _resolve(choice: String) -> void:
	el("conflict").close(choice)
	kit.input.resolve_conflict(choice)
