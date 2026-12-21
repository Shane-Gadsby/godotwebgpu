func f(a, b, c):
	var x1 = ! a
	var x2 = ! (a and b)
	var x3 = ! a.foo()
	var x4 = ! ! a
	var x5 = ~ a & b
	var x6 = a < ~ b
	var x7 = [! a, -b, ~ c]
	var x8 = -a
	if a and ! b:
		pass
	return ! a
