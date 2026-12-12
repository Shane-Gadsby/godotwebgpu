extends Node

var table = {"a": 1, "b": [1, 2, 3]}
enum E {A, B}
signal sig(a, b)
func f(a: int=1, b:=2, c=3) -> int:
	var x = a + b * c
	var y = foo(1, 2)[0]
	if (x > 1):
		return (x)
	while (x):
		x -= 1
	assert(x)
	return x
