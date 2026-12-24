extends SceneTree
## Task 620: the layout rows a restructuring of layout/inline_layout.cpp and layout/layout_engine.cpp must not slow down: text-heavy pages laid out
## again at another width (every paragraph is broken into lines again), a page with the inline features (ellipsis, justify, bidi, floats, ruby,
## inline-blocks, first-line) the same way, and one edit of a text or a span (the incremental path), as one BENCH_RESULT line of medians in microseconds
## of the layout stage.
##   godot --headless --path <project> -s res://probe620.gd -- [--steps=41]

var steps := 41
var warm := 6


func _initialize() -> void:
	_run.call_deferred()


func _arg(name: String, fallback: String = "") -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--%s=" % name):
			return a.get_slice("=", 1)
	return fallback


func _median(p_values: Array) -> float:
	var v := p_values.duplicate()
	v.sort()
	return float(v[v.size() / 2])


var _seed := 12345


func _rand(p_n: int) -> int:
	_seed = (_seed * 1103515245 + 12345) & 0x7fffffff
	return (_seed >> 8) % p_n


func _words(p_count: int) -> String:
	var lex := ["layout", "inline", "paragraph", "the", "of", "a", "line", "break", "text", "width", "float", "box", "and", "to", "in", "is", "that", "it", "for", "with", "as", "on", "be", "at", "by", "this", "from", "or", "an", "but", "not", "what", "all", "were", "we", "when", "your", "can", "said", "there", "use", "each", "which", "she", "do", "how", "their", "if", "will", "up", "other", "about", "out", "many", "then", "them", "these", "so", "some", "her", "would", "make", "like", "him", "into", "time", "has", "look", "two", "more", "write", "go", "see", "number", "no", "way", "could", "people", "my", "than", "first", "water", "been", "call", "who", "oil", "its", "now", "find", "long", "down", "day", "did", "get", "come", "made", "may", "part", "extraordinarily", "internationalisation"]
	var out := PackedStringArray()
	for i in p_count:
		out.append(lex[_rand(lex.size())])
	return " ".join(out)


func _text_page(p_paragraphs: int) -> String:
	_seed = 12345
	var html := "<style>body{margin:0;font:15px sans-serif} p{margin:0 0 8px 0}</style><div id=l>"
	for i in p_paragraphs:
		html += "<p id=p%d>%s</p>" % [i, _words(40 + _rand(60))]
	return html + "</div>"


func _rich_page(p_blocks: int) -> String:
	_seed = 777
	var html := "<style>body{margin:0;font:15px sans-serif} .j{text-align:justify} .e{width:200px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis} .f{float:left;width:60px;height:40px;background:#9ab;margin:2px} .ib{display:inline-block;width:40px;height:20px;background:#cde;vertical-align:middle} .fl::first-line{color:#a30;font-weight:bold} .rtl{direction:rtl} .tw{text-wrap:balance} .c{-webkit-line-clamp:3;display:-webkit-box;-webkit-box-orient:vertical;overflow:hidden} .v{writing-mode:vertical-rl;height:200px} p{margin:0 0 6px 0}</style><div id=l>"
	for i in p_blocks:
		html += "<p class=j id=r%d>%s <b>bold %s</b> <i>italic</i> %s <span class=ib></span> %s</p>" % [i, _words(12), _words(3), _words(8), _words(10)]
		html += "<p class=e>%s</p>" % _words(12)
		html += "<div><span class=f></span><p>%s</p></div>" % _words(30)
		html += "<p class=fl>%s</p>" % _words(35)
		html += "<p class='rtl'>مرحبا بالعالم هذا نص عربي طويل يلتف على عدة أسطر %s שלום עולם זהו טקסט בעברית %s</p>" % [_words(6), _words(6)]
		html += "<p class=tw>%s</p>" % _words(30)
		html += "<p class=c>%s</p>" % _words(60)
		html += "<p><ruby>漢字<rt>kanji</rt></ruby> %s <ruby>base<rt>annotation</rt></ruby> %s</p>" % [_words(10), _words(10)]
		if i % 4 == 0:
			html += "<div class=v>日本語の縦書きテキスト%s</div>" % _words(2)
	return html + "</div>"


func _make_view(p_html: String, p_size: Vector2) -> HtmlView:
	var view := HtmlView.new()
	view.size = p_size
	view.load_html_string(p_html)
	root.add_child(view)
	view.update_now()
	return view


func _layout_us(p_view: HtmlView) -> float:
	p_view.update_now()
	var t: Dictionary = p_view.get_update_timings()
	return float(t.layout)


func _widths(p_view: HtmlView, p_a: float, p_b: float) -> float:
	var col: Array = []
	for i in warm + steps:
		p_view.size = Vector2(p_a if i % 2 == 0 else p_b, 720)
		var us := _layout_us(p_view)
		if i >= warm:
			col.append(us)
	return _median(col)


func _edits(p_view: HtmlView, p_id: String) -> float:
	var col: Array = []
	var el := p_view.get_element_by_id(p_id)
	for i in warm + steps:
		el.set_text_content("an edited line of text number %d with a few more words in it so that it wraps" % (i % 7) if i % 2 == 0 else "short")
		var us := _layout_us(p_view)
		if i >= warm:
			col.append(us)
	return _median(col)


func _run() -> void:
	steps = int(_arg("steps", "41"))
	root.size = Vector2i(1280, 720)
	await process_frame
	var res := {}
	var text_view := _make_view(_text_page(500), Vector2(900, 720))
	res["text_width_us"] = _widths(text_view, 420, 900)
	res["text_narrow_us"] = _widths(text_view, 300, 360)
	res["text_edit_us"] = _edits(text_view, "p250")
	text_view.queue_free()
	await process_frame
	var rich_view := _make_view(_rich_page(40), Vector2(900, 720))
	res["rich_width_us"] = _widths(rich_view, 420, 900)
	res["rich_narrow_us"] = _widths(rich_view, 300, 360)
	res["rich_edit_us"] = _edits(rich_view, "r20")
	rich_view.queue_free()
	await process_frame
	print("BENCH_RESULT ", JSON.stringify({"l620": res}))
	quit()
