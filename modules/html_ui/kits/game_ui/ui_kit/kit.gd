extends RefCounted
## The UI kit's one entry point. Every screen and service of the kit is reached from here:
##
##   const UiKit := preload("res://ui_kit/kit.gd")
##   var kit := UiKit.get_instance()      # first call starts it: translations, saved settings, saved key bindings
##   kit.settings.get_value("audio/master")
##   kit.input.configure([...])           # the actions the Controls tab lists
##   kit.set_style("fantasy")             # restyles every open screen and the project Theme
##
## The look is a sheet of tokens (styles/*.css, copied to tokens.css as the project's own) under one set of rules (kit.css). A screen is
## an HtmlView that loads both through `prepare_view()`; `set_style()` swaps the token sheet under every one of them.

signal style_changed(style_name: String)

const Settings := preload("scripts/settings.gd")
const InputBindings := preload("scripts/input_bindings.gd")
const Strings := preload("strings.gd")

const STYLES := ["clean", "scifi", "fantasy", "neutral"]

static var _instance: RefCounted

var settings: RefCounted
var input: RefCounted
## "" is the project's own token sheet (tokens.css, the file to edit); a name is one of the presets in styles/.
var style := ""
## False hides the "Interface style" row on the Language tab: a shipped game has one look.
var allow_style_choice := true

var _dir := ""
var _tokens: CssStyleSheet
var _rules: CssStyleSheet
var _started := false
var _views: Array[WeakRef] = []


static func get_instance() -> RefCounted:
	if _instance == null:
		_instance = new()
		_instance.start()
	return _instance


## Drops the instance (tests, and a game that reloads everything).
static func release_instance() -> void:
	_instance = null


func _init() -> void:
	_dir = (get_script() as Script).resource_path.get_base_dir()
	settings = Settings.new()
	input = InputBindings.new()


func get_dir() -> String:
	return _dir


## Registers components, translations and the saved settings. Safe to call twice.
func start() -> void:
	if _started:
		return
	_started = true
	Strings.install()
	_ensure_actions()
	register_components()
	settings.load_file()
	settings.apply_all()
	input.load_file()
	_load_sheets()


## The language codes the Language tab offers: the kit's own, plus the pseudo-locale when it is installed.
func get_locales() -> PackedStringArray:
	var out := Strings.get_locales()
	if TranslationServer.get_loaded_locales().has("en_XA"):
		out.append("en_XA")
	return out


func register_components() -> void:
	for tag in ["ui-meter", "ui-rebind", "ui-tree"]:
		var base: String = _dir.path_join("components").path_join(tag)
		HtmlView.register_component(tag, base + ".html", base + ".gd")


# ---------------------------------------------------------------------------------------------------------------------
# Style


## The token sheet of a style: the project's tokens.css for "", styles/<name>.css for a preset.
## The two actions the kit's screens use to change section (settings tabs, inventory categories), added to the InputMap when the
## project has no action of the name: Ctrl+Page Up and Ctrl+Page Down, and the shoulder buttons. The tab lists themselves are the engine's (role=tablist);
## the actions are here for the footer's button hints and for a game that wants to show them.
func _ensure_actions() -> void:
	for spec in [["ui_kit_tab_prev", KEY_PAGEUP, JOY_BUTTON_LEFT_SHOULDER], ["ui_kit_tab_next", KEY_PAGEDOWN, JOY_BUTTON_RIGHT_SHOULDER]]:
		if InputMap.has_action(spec[0]):
			continue
		InputMap.add_action(spec[0])
		var key := InputEventKey.new()
		key.keycode = spec[1]
		key.ctrl_pressed = true
		InputMap.action_add_event(spec[0], key)
		var button := InputEventJoypadButton.new()
		button.button_index = spec[2]
		InputMap.action_add_event(spec[0], button)


func get_style_path(style_name: String = style) -> String:
	if style_name.is_empty():
		return _dir.path_join("tokens.css")
	return _dir.path_join("styles").path_join(style_name + ".css")


func _load_sheets() -> void:
	_tokens = load(get_style_path()) as CssStyleSheet
	_rules = load(_dir.path_join("kit.css")) as CssStyleSheet


## The sheets of a view of your own that is not one of the kit's pages (a page of the kit links them itself): tokens, then rules.
func get_sheets() -> Array[CssStyleSheet]:
	if _rules == null:
		_load_sheets()
	return [_tokens, _rules] as Array[CssStyleSheet]


## Gives an HtmlView the look of the current style and keeps it current when the style changes (the kit only holds a weak reference).
## A page of the kit links tokens.css and kit.css itself, so `godot --html-check` and the editor's preview see its real look, and a preset
## is one more style sheet on top of them (`add_stylesheet_string()` wins over a `<link>`). A page that links neither is given the two sheets
## as the view's own `stylesheets`, and a preset replaces the tokens there. Call this when the view's document is known.
func prepare_view(view: HtmlView) -> void:
	_views = _views.filter(func(r: WeakRef): return r.get_ref() != null)
	if not _views.any(func(r: WeakRef): return r.get_ref() == view):
		_views.append(weakref(view))
	_apply_style(view)


func _links_sheets(view: HtmlView) -> bool:
	return view.document != null and view.document.source.contains("kit.css")


func _apply_style(view: HtmlView) -> void:
	view.clear_stylesheet_strings()
	if _links_sheets(view):
		view.stylesheets = [] as Array[CssStyleSheet]
		if not style.is_empty():
			view.add_stylesheet_string((_tokens as CssStyleSheet).source)
	else:
		view.stylesheets = get_sheets()


func _restyle_views() -> void:
	for r in _views:
		var view := r.get_ref() as HtmlView
		if view:
			_apply_style(view)


## Switches to a preset ("clean", "scifi", "fantasy", "neutral") or back to the project's own tokens ("").
func set_style(style_name: String) -> void:
	if style_name == style or (not style_name.is_empty() and not STYLES.has(style_name)):
		return
	style = style_name
	_tokens = load(get_style_path()) as CssStyleSheet
	var theme := ThemeDB.get_project_theme()
	if theme != null and theme.stylesheet != null:
		theme.stylesheet = _theme_entry()
	_restyle_views()
	style_changed.emit(style_name)


## The sheet the Theme reads for the current style: the style's tokens, then the rules.
func _theme_entry() -> CssStyleSheet:
	var entry := CssStyleSheet.new()
	entry.source = "@import \"%s\";\n@import \"%s\";\n" % [get_style_path(), _dir.path_join("kit.css")]
	return entry


## A Theme that reads the kit's rules, for a game that does not keep one in a project file.
func make_theme() -> Theme:
	var theme := Theme.new()
	theme.stylesheet = _theme_entry()
	return theme
