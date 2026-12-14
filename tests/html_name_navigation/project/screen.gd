extends Control
var score = 0
func _on_pick(event):
	score += 1
	print("score is a word")
	_on_pick(null)
func _ready():
	var v = $View
	v.query_selector(".panel")
