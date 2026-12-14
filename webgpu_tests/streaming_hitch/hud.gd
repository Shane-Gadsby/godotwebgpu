extends Control
var fly
func _ready() -> void:
	position = Vector2(20, 20)
	size = Vector2(640, 200)
func _draw() -> void:
	var f := ThemeDB.fallback_font
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.65))
	var ymax := 12.0
	var h := 120.0
	var base := Vector2(10, 150)
	for v: float in [4.0, 8.3]:
		var y := base.y - v / ymax * h
		draw_line(Vector2(10, y), Vector2(630, y), Color(1, 0.6, 0.1, 0.8) if v > 8 else Color(1, 1, 1, 0.25), 1.0)
	var n: int = fly.bars.size()
	var w := 620.0 / 300.0
	var mx := 0.0
	var over := 0
	for i in n:
		var ms: float = fly.bars[i]
		mx = maxf(mx, ms)
		if ms > 8.3:
			over += 1
		var c := Color(0.3, 0.85, 0.4) if ms < 4.0 else (Color(1, 0.8, 0.2) if ms < 8.3 else Color(1, 0.2, 0.2))
		var bh := minf(ms, ymax) / ymax * h
		draw_rect(Rect2(10 + i * w, base.y - bh, maxf(w - 0.5, 1.0), bh), c)
	draw_string(f, Vector2(10, 22), fly.label_text, HORIZONTAL_ALIGNMENT_LEFT, -1, 20, Color.WHITE)
	draw_string(f, Vector2(10, 44), "frame time above typical (ms), last %d frames: max %.1f, over 8.3 ms: %d" % [n, mx, over], HORIZONTAL_ALIGNMENT_LEFT, -1, 14, Color(0.9, 0.9, 0.9))
	draw_string(f, Vector2(500, 150 - 8.3 / ymax * h - 4), "8.3 ms", HORIZONTAL_ALIGNMENT_LEFT, -1, 12, Color(1, 0.6, 0.1))
