# Web half of the pixel run: the page calls window.pixelShow("<fixture>"), this shows that fixture in an HtmlView of 400x300 (as
# tests/pixel/shot.gd does natively) and sets window.pixelReady to the name once it has been on screen for a few frames; the
# page's script (run.mjs) then takes the screenshot.
extends Node

const SIZE := Vector2(400, 300)

var _callback: JavaScriptObject
var _view: Control

func _ready() -> void:
	_callback = JavaScriptBridge.create_callback(_show)
	JavaScriptBridge.get_interface("window").pixelShow = _callback
	JavaScriptBridge.eval("window.pixelBooted = true", true)
	print("PIXELWEB booted ", RenderingServer.get_current_rendering_method())

func _show(args: Array) -> void:
	var fixture := str(args[0])
	if _view != null:
		_view.queue_free()
		_view = null
		await get_tree().process_frame
	var path := "res://fixtures/%s.html" % fixture
	if not FileAccess.file_exists(path):
		printerr("PIXELWEB no such fixture ", fixture)
		return
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	add_child(view)
	view.position = Vector2.ZERO
	view.size = SIZE
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	_view = view
	for k in 8:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	JavaScriptBridge.eval("window.pixelReady = '%s'" % fixture, true)
