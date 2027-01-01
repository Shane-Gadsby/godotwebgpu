class WithSetter:
	@observable var has_setter := 0:
		set(value):
			has_setter = value

	@observable static var is_static := 0

	func notify_property(_name: StringName) -> void:
		pass

func test():
	pass
