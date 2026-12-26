extends Node
## Task 822: a page whose MSDF glyphs fill many atlas pages: 400 different CJK characters in an HtmlView. An autoload of
## a scratch project, beside write_hitch.gd; the project holds the font as res://cjk.woff2 (thirdparty/fonts/DroidSansFallback.woff2).

const FIRST := 0x4E00
const COUNT := 400


func _ready() -> void:
	var text := ""
	for i in COUNT:
		text += char(FIRST + i)
	var view := HtmlView.new()
	view.set_anchors_preset(Control.PRESET_FULL_RECT)
	add_child(view)
	view.load_html_string("""<!DOCTYPE html><style>
@font-face { font-family: Cjk; src: url("res://cjk.woff2") }
body { margin: 0; background: #202028; color: white; font: 30px Cjk; -godot-text-rendering: msdf; line-break: anywhere }
p { margin: 16px }
</style><p>%s</p>""" % text)
