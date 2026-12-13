extends Node

# Prints EMOJIWEB lines for run.mjs: the page of emoji, and whether the engine has a built-in emoji face.

func _ready() -> void:
	var view := HtmlView.new()
	view.size = Vector2(480, 200)
	add_child(view)
	view.load_html_string("<body style='margin:0;background:#fff;font:64px sans-serif'><div style='position:absolute;left:440px;top:10px;width:30px;height:30px;background:#000'></div><p style='margin:20px'>&#x1F600;&#x1F389;&#x2764;&#xFE0F;&#x1F680;</p></body>")
	await get_tree().create_timer(1.5).timeout
	print("EMOJIWEB shown")
