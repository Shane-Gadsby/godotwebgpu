# A member or an inner class named like a class the fork added is no error; the script's own name wins.
const Spotlight = preload("project_name_shadows_engine_class.notest.gd")

class FloatingText:
	var shown := "inner"

var Walk2D := "member"

func test():
	var s := Spotlight.new()
	prints(s.id)
	prints(FloatingText.new().shown)
	prints(Walk2D)
