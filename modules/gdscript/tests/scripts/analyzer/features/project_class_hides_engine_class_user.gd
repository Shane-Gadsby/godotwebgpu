# Another script uses the project's SceneTransition, as a type, a constructor and a static call.
var held: SceneTransition = SceneTransition.make()

func pick(p_transition: SceneTransition) -> String:
	return p_transition.marker

func test():
	prints(held.marker, pick(SceneTransition.new()))
