extends Control

# The engine half of the docs playground. One sandboxed HtmlView draws the text the docs page sends with postMessage:
#
#   page -> engine   {playground: true, type: "set", seq: <int>, text: <the page, one string>}
#   engine -> page   {playground: true, type: "ready"}   once, when this script is listening
#   engine -> page   {playground: true, type: "drawn", seq, ms, bytes}   after the text is parsed, laid out and drawn
#
# Only messages from the page's own origin are read. The text is loaded with HtmlView.load_html_string() in a view with
# `sandbox` on, no allowed roots and small limits, so a page cannot read a file, call a method of the game or build a
# page big enough to hang the tab.

const MAX_BYTES := 65536
const SAMPLE := "<h1>Waiting for the page</h1>"

var view: HtmlView
var _listener: JavaScriptObject
var _window: JavaScriptObject
var _origin := ""
var _seq := 0

func _ready() -> void:
	view = HtmlView.new()
	view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	# The page is written by the visitor: nothing outside the view is reachable, and the limits are far below the defaults
	view.sandbox = true
	view.allowed_roots = PackedStringArray()
	view.max_dom_nodes = 5000
	view.max_dom_depth = 64
	view.max_style_rules = 2000
	view.max_stylesheet_bytes = MAX_BYTES
	view.max_images = 16
	view.max_animations = 64
	view.max_iframe_depth = 1
	view.update_budget_ms = 250
	add_child(view)
	view.load_html_string(SAMPLE)
	if not OS.has_feature("web"):
		return
	# Text sizes follow the browser's pixel ratio, so a rem is as big here as in the browser's own pane
	get_window().size_changed.connect(_update_scale)
	_update_scale()
	_window = JavaScriptBridge.get_interface("window")
	_origin = str(JavaScriptBridge.eval("window.location.origin"))
	_listener = JavaScriptBridge.create_callback(_on_message)
	_window.addEventListener("message", _listener)
	_post({"type": "ready"})

func _update_scale() -> void:
	get_window().content_scale_factor = float(JavaScriptBridge.eval("window.devicePixelRatio || 1"))

func _on_message(args: Array) -> void:
	var event: JavaScriptObject = args[0]
	if str(event.origin) != _origin:
		return
	var data: Variant = event.data
	if typeof(data) != TYPE_OBJECT or not bool(data.playground) or str(data.type) != "set":
		return
	_seq = int(data.seq)
	_show(str(data.text), _seq)

func _show(text: String, seq: int) -> void:
	var bytes := text.to_utf8_buffer().size()
	if bytes > MAX_BYTES:
		text = "<p>The text is %d bytes; the playground takes %d.</p>" % [bytes, MAX_BYTES]
	var start := Time.get_ticks_usec()
	view.load_html_string(text)
	view.update_now()
	var ms := (Time.get_ticks_usec() - start) / 1000.0
	# Two frames: the first draws it, the second proves the engine is still answering
	await get_tree().process_frame
	await get_tree().process_frame
	_post({"type": "drawn", "seq": seq, "ms": snappedf(ms, 0.1), "bytes": bytes})

func _post(message: Dictionary) -> void:
	message["playground"] = true
	JavaScriptBridge.eval("window.parent.postMessage(%s, window.location.origin)" % JSON.stringify(message))
