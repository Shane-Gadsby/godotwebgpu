# The fork's own SceneTransition (an engine class) yields to a project's global script class of the same name.
class_name SceneTransition
extends RefCounted

var marker := "project"

static func make() -> SceneTransition:
	return SceneTransition.new()

func test():
	var a := SceneTransition.new()
	var b: SceneTransition = make()
	var c = SceneTransition.make()
	prints(a.marker, b.marker, c.marker)
	prints(a is SceneTransition, a.get_script() != null)
	# The engine's class is still reachable by name.
	prints(ClassDB.class_exists("SceneTransition"), ClassDB.get_parent_class("SceneTransition"))
