
# ---- appended by export.sh when RUNVAR=1 (task 365): a runtime variable that moves every frame, in a real export ----
var _rv_frame := 0
var _rv_still := 0.0
var _rv_moving := 0.0

func _process(delta: float) -> void:
	var theme := ThemeDB.get_project_theme()
	if theme == null:
		return
	_rv_frame += 1
	if _rv_frame < 30:
		return # let the page settle
	if _rv_frame < 90:
		_rv_still += delta
	elif _rv_frame < 210:
		_rv_moving += delta
		var t := float(_rv_frame - 90) / 120.0
		theme.set_stylesheet_variable_override("--surface-hi", Color(0.2 + 0.6 * t, 0.2, 0.2 + 0.4 * t))
	elif _rv_frame == 210:
		print("RUNVAR still_ms=%.2f moving_ms=%.2f overrides=%s" % [_rv_still / 60.0 * 1000.0, _rv_moving / 120.0 * 1000.0, theme.get_stylesheet_variable_overrides()])
		print("RUNVAR done")
