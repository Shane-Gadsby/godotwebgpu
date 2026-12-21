func f(a, b, c):
	var r1 = a < b
	var r2 = a < b
	var r3 = a < b
	var r4 = a <= b
	var r5 = a > b
	var r6 = a >= b
	var r7 = a < b < c
	var r8 = a << b
	var r9 = a >> b
	var r10 = a < b and b > c
	var r11 = a < -b
	var r12 = a < 1
	var r13 = a < foo(b)
	var r14 = a < (b)
	var r15 = a < $Node
	var r16 = a < %Node
	var m1 = a % b
	var m2 = a % b
	var m3 = a % (b)
	var m4 = a % -b
	var m5 = foo(a % b)
	var u1 = -a
	var u2 = +a
	var u3 = a - -b
	var u4 = a * -b
	var u5 = - 1
	var u6 = a if not b else c
	a %= b
	a <<= 1
	a >>= 1
	a *= b
	return a < b
