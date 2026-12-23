extends Node

# Prints SLIMWEB lines for run.mjs: which classes the template has, and a page that uses every part a slim template can leave out
# (a Lottie, a video with controls, hyphens: auto on a long word). A full template draws all of it; a slim one draws the rest of the
# page and tells the console once for each part that is missing, and does not stop.

func _ready() -> void:
	print("SLIMWEB classes tester=%s view3d=%s pointer3d=%s" % [ClassDB.class_exists("HtmlUITester"), ClassDB.class_exists("HtmlView3D"), ClassDB.class_exists("HtmlPointer3D")])
	var view := HtmlView.new()
	view.size = Vector2(480, 360)
	add_child(view)
	view.load_html_string("<body style='margin:0;background:#fff;font:16px sans-serif'>"
		+ "<div id='box' style='position:absolute;left:440px;top:10px;width:30px;height:30px;background:#000'></div>"
		+ "<lottie id='a' src='res://circle.json' autoplay loop style='width:100px;margin:10px'></lottie>"
		+ "<video id='v' controls style='display:block;width:220px;height:120px;margin:10px;background:#246'></video>"
		+ "<p lang='en' style='width:90px;margin:10px;hyphens:auto'>Incomprehensibilities internationalization</p></body>")
	view.update_now()
	var a: HtmlElement = view.get_element_by_id("a")
	print("SLIMWEB lottie frames=%d" % a.get_frame_count())
	await get_tree().create_timer(1.5).timeout
	print("SLIMWEB video width=%d" % int(view.get_element_by_id("v").get_bounding_rect().size.x))
	print("SLIMWEB done")
