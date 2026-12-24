# `@observable` makes a setter that stores the value and calls `notify_property(&"name")`.
class Model:
	var calls: Array = []

	func notify_property(p_name: StringName) -> void:
		calls.append(p_name)


@observable
class All extends Model:
	var gold := 0
	var items: Array[int] = []
	var _own := 0
	static var shared := 0
	var derived: int:
		get:
			return gold * 2

	func earn(amount: int) -> void:
		gold += amount


class Some extends Model:
	@observable var seen := 1
	var unseen := 1
	@observable var typed: float = 1.5


func test():
	var all := All.new()
	all.gold = 3
	all.earn(4)
	all._own = 9
	All.shared = 1
	all.items = [1, 2]
	all.items.append(3) # in place: no setter
	print(all.calls)
	print(all.gold, " ", all.derived, " ", all.items)

	var some := Some.new()
	some.seen = 2
	some.unseen = 2
	some.typed = 2.5
	print(some.calls)
	print(some.seen, " ", some.unseen, " ", some.typed)
