# Generated (fixed seed): 68 conditions built from and/or/not over four traced calls, each evaluated in an `if`,
# an `elif` and an `if not (...)` (jump codegen, PR #120660) and assigned to a variable (value codegen). The branch
# taken and the order of calls (short-circuiting) must agree, for all 16 bool inputs and 200 mixed truthy values.
var trace := []
var vals := []

func t(i):
	trace.push_back(i)
	return vals[i]

# Returns the raw value (not bool), so truthiness of every type goes through the jumps.
func T(i):
	trace.push_back(i + 10)
	return vals[i]

func test():
	var kinds = [false, true, 0, 1, "", "x", [], [1], null, RefCounted.new(), 0.0, Vector2.ZERO]
	var failures := 0
	var checks := 0
	var rng := RandomNumberGenerator.new()
	rng.seed = 120660
	for combo in 16 + 200:
		vals = []
		for j in 4:
			if combo < 16:
				vals.push_back(bool(combo & (1 << j)))
			else:
				vals.push_back(kinds[rng.randi_range(0, kinds.size() - 1)])
		# 0
		trace = []
		var v0 = (((not (not t(1) and t(3)) and (not t(0) or t(3))) or ((t(0) and t(3)) or (T(1) and t(0)))))
		var tr0 = trace.duplicate()
		trace = []
		var b0 := -1
		if ((not (not t(1) and t(3)) and (not t(0) or t(3))) or ((t(0) and t(3)) or (T(1) and t(0)))):
			b0 = 1
		else:
			b0 = 0
		checks += 1
		if trace != tr0 or b0 != (1 if v0 else 0):
			failures += 1
			print("FAIL if 0 ", vals, " ", trace, " ", tr0, " ", b0, " ", v0)
		trace = []
		var e0 := 0
		if vals.size() == 0:
			e0 = 9
		elif ((not (not t(1) and t(3)) and (not t(0) or t(3))) or ((t(0) and t(3)) or (T(1) and t(0)))):
			e0 = 1
		if not (((not (not t(1) and t(3)) and (not t(0) or t(3))) or ((t(0) and t(3)) or (T(1) and t(0))))):
			e0 += 2
		var want0 = 1 if v0 else 2
		if e0 != want0 or trace != tr0 + tr0:
			failures += 1
			print("FAIL elif 0 ", vals, " ", trace, " ", e0)
		# 1
		trace = []
		var v1 = ((t(3) or not t(2)))
		var tr1 = trace.duplicate()
		trace = []
		var b1 := -1
		if (t(3) or not t(2)):
			b1 = 1
		else:
			b1 = 0
		checks += 1
		if trace != tr1 or b1 != (1 if v1 else 0):
			failures += 1
			print("FAIL if 1 ", vals, " ", trace, " ", tr1, " ", b1, " ", v1)
		trace = []
		var e1 := 0
		if vals.size() == 0:
			e1 = 9
		elif (t(3) or not t(2)):
			e1 = 1
		if not ((t(3) or not t(2))):
			e1 += 2
		var want1 = 1 if v1 else 2
		if e1 != want1 or trace != tr1 + tr1:
			failures += 1
			print("FAIL elif 1 ", vals, " ", trace, " ", e1)
		# 2
		trace = []
		var v2 = (((t(2) or t(1)) or not t(0)))
		var tr2 = trace.duplicate()
		trace = []
		var b2 := -1
		if ((t(2) or t(1)) or not t(0)):
			b2 = 1
		else:
			b2 = 0
		checks += 1
		if trace != tr2 or b2 != (1 if v2 else 0):
			failures += 1
			print("FAIL if 2 ", vals, " ", trace, " ", tr2, " ", b2, " ", v2)
		trace = []
		var e2 := 0
		if vals.size() == 0:
			e2 = 9
		elif ((t(2) or t(1)) or not t(0)):
			e2 = 1
		if not (((t(2) or t(1)) or not t(0))):
			e2 += 2
		var want2 = 1 if v2 else 2
		if e2 != want2 or trace != tr2 + tr2:
			failures += 1
			print("FAIL elif 2 ", vals, " ", trace, " ", e2)
		# 3
		trace = []
		var v3 = (((t(1) or T(3)) and (T(3) and not t(1))))
		var tr3 = trace.duplicate()
		trace = []
		var b3 := -1
		if ((t(1) or T(3)) and (T(3) and not t(1))):
			b3 = 1
		else:
			b3 = 0
		checks += 1
		if trace != tr3 or b3 != (1 if v3 else 0):
			failures += 1
			print("FAIL if 3 ", vals, " ", trace, " ", tr3, " ", b3, " ", v3)
		trace = []
		var e3 := 0
		if vals.size() == 0:
			e3 = 9
		elif ((t(1) or T(3)) and (T(3) and not t(1))):
			e3 = 1
		if not (((t(1) or T(3)) and (T(3) and not t(1)))):
			e3 += 2
		var want3 = 1 if v3 else 2
		if e3 != want3 or trace != tr3 + tr3:
			failures += 1
			print("FAIL elif 3 ", vals, " ", trace, " ", e3)
		# 4
		trace = []
		var v4 = ((t(3) and T(0)))
		var tr4 = trace.duplicate()
		trace = []
		var b4 := -1
		if (t(3) and T(0)):
			b4 = 1
		else:
			b4 = 0
		checks += 1
		if trace != tr4 or b4 != (1 if v4 else 0):
			failures += 1
			print("FAIL if 4 ", vals, " ", trace, " ", tr4, " ", b4, " ", v4)
		trace = []
		var e4 := 0
		if vals.size() == 0:
			e4 = 9
		elif (t(3) and T(0)):
			e4 = 1
		if not ((t(3) and T(0))):
			e4 += 2
		var want4 = 1 if v4 else 2
		if e4 != want4 or trace != tr4 + tr4:
			failures += 1
			print("FAIL elif 4 ", vals, " ", trace, " ", e4)
		# 5
		trace = []
		var v5 = (((((T(0) and t(0)) and (t(1) or T(3))) and t(3)) and (((t(3) and t(2)) and (t(1) or t(3))) and ((t(2) or not t(3)) or (t(0) or t(1))))))
		var tr5 = trace.duplicate()
		trace = []
		var b5 := -1
		if ((((T(0) and t(0)) and (t(1) or T(3))) and t(3)) and (((t(3) and t(2)) and (t(1) or t(3))) and ((t(2) or not t(3)) or (t(0) or t(1))))):
			b5 = 1
		else:
			b5 = 0
		checks += 1
		if trace != tr5 or b5 != (1 if v5 else 0):
			failures += 1
			print("FAIL if 5 ", vals, " ", trace, " ", tr5, " ", b5, " ", v5)
		trace = []
		var e5 := 0
		if vals.size() == 0:
			e5 = 9
		elif ((((T(0) and t(0)) and (t(1) or T(3))) and t(3)) and (((t(3) and t(2)) and (t(1) or t(3))) and ((t(2) or not t(3)) or (t(0) or t(1))))):
			e5 = 1
		if not (((((T(0) and t(0)) and (t(1) or T(3))) and t(3)) and (((t(3) and t(2)) and (t(1) or t(3))) and ((t(2) or not t(3)) or (t(0) or t(1)))))):
			e5 += 2
		var want5 = 1 if v5 else 2
		if e5 != want5 or trace != tr5 + tr5:
			failures += 1
			print("FAIL elif 5 ", vals, " ", trace, " ", e5)
		# 6
		trace = []
		var v6 = (not (((T(3) and T(0)) or (t(1) and not t(3))) or ((not t(0) or t(3)) or not (t(2) or not t(0)))))
		var tr6 = trace.duplicate()
		trace = []
		var b6 := -1
		if not (((T(3) and T(0)) or (t(1) and not t(3))) or ((not t(0) or t(3)) or not (t(2) or not t(0)))):
			b6 = 1
		else:
			b6 = 0
		checks += 1
		if trace != tr6 or b6 != (1 if v6 else 0):
			failures += 1
			print("FAIL if 6 ", vals, " ", trace, " ", tr6, " ", b6, " ", v6)
		trace = []
		var e6 := 0
		if vals.size() == 0:
			e6 = 9
		elif not (((T(3) and T(0)) or (t(1) and not t(3))) or ((not t(0) or t(3)) or not (t(2) or not t(0)))):
			e6 = 1
		if not (not (((T(3) and T(0)) or (t(1) and not t(3))) or ((not t(0) or t(3)) or not (t(2) or not t(0))))):
			e6 += 2
		var want6 = 1 if v6 else 2
		if e6 != want6 or trace != tr6 + tr6:
			failures += 1
			print("FAIL elif 6 ", vals, " ", trace, " ", e6)
		# 7
		trace = []
		var v7 = ((t(3) or T(3)))
		var tr7 = trace.duplicate()
		trace = []
		var b7 := -1
		if (t(3) or T(3)):
			b7 = 1
		else:
			b7 = 0
		checks += 1
		if trace != tr7 or b7 != (1 if v7 else 0):
			failures += 1
			print("FAIL if 7 ", vals, " ", trace, " ", tr7, " ", b7, " ", v7)
		trace = []
		var e7 := 0
		if vals.size() == 0:
			e7 = 9
		elif (t(3) or T(3)):
			e7 = 1
		if not ((t(3) or T(3))):
			e7 += 2
		var want7 = 1 if v7 else 2
		if e7 != want7 or trace != tr7 + tr7:
			failures += 1
			print("FAIL elif 7 ", vals, " ", trace, " ", e7)
		# 8
		trace = []
		var v8 = ((((not t(0) and t(0)) and (t(1) or not t(0))) or ((T(1) or T(3)) or (T(3) or t(1)))))
		var tr8 = trace.duplicate()
		trace = []
		var b8 := -1
		if (((not t(0) and t(0)) and (t(1) or not t(0))) or ((T(1) or T(3)) or (T(3) or t(1)))):
			b8 = 1
		else:
			b8 = 0
		checks += 1
		if trace != tr8 or b8 != (1 if v8 else 0):
			failures += 1
			print("FAIL if 8 ", vals, " ", trace, " ", tr8, " ", b8, " ", v8)
		trace = []
		var e8 := 0
		if vals.size() == 0:
			e8 = 9
		elif (((not t(0) and t(0)) and (t(1) or not t(0))) or ((T(1) or T(3)) or (T(3) or t(1)))):
			e8 = 1
		if not ((((not t(0) and t(0)) and (t(1) or not t(0))) or ((T(1) or T(3)) or (T(3) or t(1))))):
			e8 += 2
		var want8 = 1 if v8 else 2
		if e8 != want8 or trace != tr8 + tr8:
			failures += 1
			print("FAIL elif 8 ", vals, " ", trace, " ", e8)
		# 9
		trace = []
		var v9 = (((t(2) and t(3)) or (T(1) and t(3))))
		var tr9 = trace.duplicate()
		trace = []
		var b9 := -1
		if ((t(2) and t(3)) or (T(1) and t(3))):
			b9 = 1
		else:
			b9 = 0
		checks += 1
		if trace != tr9 or b9 != (1 if v9 else 0):
			failures += 1
			print("FAIL if 9 ", vals, " ", trace, " ", tr9, " ", b9, " ", v9)
		trace = []
		var e9 := 0
		if vals.size() == 0:
			e9 = 9
		elif ((t(2) and t(3)) or (T(1) and t(3))):
			e9 = 1
		if not (((t(2) and t(3)) or (T(1) and t(3)))):
			e9 += 2
		var want9 = 1 if v9 else 2
		if e9 != want9 or trace != tr9 + tr9:
			failures += 1
			print("FAIL elif 9 ", vals, " ", trace, " ", e9)
		# 10
		trace = []
		var v10 = ((((not t(2) and not t(0)) and not (t(2) or t(1))) or (not (t(1) or T(2)) or (t(0) and not t(0)))))
		var tr10 = trace.duplicate()
		trace = []
		var b10 := -1
		if (((not t(2) and not t(0)) and not (t(2) or t(1))) or (not (t(1) or T(2)) or (t(0) and not t(0)))):
			b10 = 1
		else:
			b10 = 0
		checks += 1
		if trace != tr10 or b10 != (1 if v10 else 0):
			failures += 1
			print("FAIL if 10 ", vals, " ", trace, " ", tr10, " ", b10, " ", v10)
		trace = []
		var e10 := 0
		if vals.size() == 0:
			e10 = 9
		elif (((not t(2) and not t(0)) and not (t(2) or t(1))) or (not (t(1) or T(2)) or (t(0) and not t(0)))):
			e10 = 1
		if not ((((not t(2) and not t(0)) and not (t(2) or t(1))) or (not (t(1) or T(2)) or (t(0) and not t(0))))):
			e10 += 2
		var want10 = 1 if v10 else 2
		if e10 != want10 or trace != tr10 + tr10:
			failures += 1
			print("FAIL elif 10 ", vals, " ", trace, " ", e10)
		# 11
		trace = []
		var v11 = ((T(0) or t(3)))
		var tr11 = trace.duplicate()
		trace = []
		var b11 := -1
		if (T(0) or t(3)):
			b11 = 1
		else:
			b11 = 0
		checks += 1
		if trace != tr11 or b11 != (1 if v11 else 0):
			failures += 1
			print("FAIL if 11 ", vals, " ", trace, " ", tr11, " ", b11, " ", v11)
		trace = []
		var e11 := 0
		if vals.size() == 0:
			e11 = 9
		elif (T(0) or t(3)):
			e11 = 1
		if not ((T(0) or t(3))):
			e11 += 2
		var want11 = 1 if v11 else 2
		if e11 != want11 or trace != tr11 + tr11:
			failures += 1
			print("FAIL elif 11 ", vals, " ", trace, " ", e11)
		# 12
		trace = []
		var v12 = ((not ((t(3) or not t(2)) or (t(2) or T(2))) or ((T(3) or not t(3)) and not t(0))))
		var tr12 = trace.duplicate()
		trace = []
		var b12 := -1
		if (not ((t(3) or not t(2)) or (t(2) or T(2))) or ((T(3) or not t(3)) and not t(0))):
			b12 = 1
		else:
			b12 = 0
		checks += 1
		if trace != tr12 or b12 != (1 if v12 else 0):
			failures += 1
			print("FAIL if 12 ", vals, " ", trace, " ", tr12, " ", b12, " ", v12)
		trace = []
		var e12 := 0
		if vals.size() == 0:
			e12 = 9
		elif (not ((t(3) or not t(2)) or (t(2) or T(2))) or ((T(3) or not t(3)) and not t(0))):
			e12 = 1
		if not ((not ((t(3) or not t(2)) or (t(2) or T(2))) or ((T(3) or not t(3)) and not t(0)))):
			e12 += 2
		var want12 = 1 if v12 else 2
		if e12 != want12 or trace != tr12 + tr12:
			failures += 1
			print("FAIL elif 12 ", vals, " ", trace, " ", e12)
		# 13
		trace = []
		var v13 = ((T(3) or not t(0)))
		var tr13 = trace.duplicate()
		trace = []
		var b13 := -1
		if (T(3) or not t(0)):
			b13 = 1
		else:
			b13 = 0
		checks += 1
		if trace != tr13 or b13 != (1 if v13 else 0):
			failures += 1
			print("FAIL if 13 ", vals, " ", trace, " ", tr13, " ", b13, " ", v13)
		trace = []
		var e13 := 0
		if vals.size() == 0:
			e13 = 9
		elif (T(3) or not t(0)):
			e13 = 1
		if not ((T(3) or not t(0))):
			e13 += 2
		var want13 = 1 if v13 else 2
		if e13 != want13 or trace != tr13 + tr13:
			failures += 1
			print("FAIL elif 13 ", vals, " ", trace, " ", e13)
		# 14
		trace = []
		var v14 = (((t(2) or not t(1)) or (T(3) and not t(2))))
		var tr14 = trace.duplicate()
		trace = []
		var b14 := -1
		if ((t(2) or not t(1)) or (T(3) and not t(2))):
			b14 = 1
		else:
			b14 = 0
		checks += 1
		if trace != tr14 or b14 != (1 if v14 else 0):
			failures += 1
			print("FAIL if 14 ", vals, " ", trace, " ", tr14, " ", b14, " ", v14)
		trace = []
		var e14 := 0
		if vals.size() == 0:
			e14 = 9
		elif ((t(2) or not t(1)) or (T(3) and not t(2))):
			e14 = 1
		if not (((t(2) or not t(1)) or (T(3) and not t(2)))):
			e14 += 2
		var want14 = 1 if v14 else 2
		if e14 != want14 or trace != tr14 + tr14:
			failures += 1
			print("FAIL elif 14 ", vals, " ", trace, " ", e14)
		# 15
		trace = []
		var v15 = (((not t(2) or not t(3)) and (t(0) and t(1))))
		var tr15 = trace.duplicate()
		trace = []
		var b15 := -1
		if ((not t(2) or not t(3)) and (t(0) and t(1))):
			b15 = 1
		else:
			b15 = 0
		checks += 1
		if trace != tr15 or b15 != (1 if v15 else 0):
			failures += 1
			print("FAIL if 15 ", vals, " ", trace, " ", tr15, " ", b15, " ", v15)
		trace = []
		var e15 := 0
		if vals.size() == 0:
			e15 = 9
		elif ((not t(2) or not t(3)) and (t(0) and t(1))):
			e15 = 1
		if not (((not t(2) or not t(3)) and (t(0) and t(1)))):
			e15 += 2
		var want15 = 1 if v15 else 2
		if e15 != want15 or trace != tr15 + tr15:
			failures += 1
			print("FAIL elif 15 ", vals, " ", trace, " ", e15)
		# 16
		trace = []
		var v16 = ((t(1) and not (((t(3) or T(1)) and (not t(1) and not t(3))) and (not (t(3) and not t(1)) and (t(3) or t(2))))))
		var tr16 = trace.duplicate()
		trace = []
		var b16 := -1
		if (t(1) and not (((t(3) or T(1)) and (not t(1) and not t(3))) and (not (t(3) and not t(1)) and (t(3) or t(2))))):
			b16 = 1
		else:
			b16 = 0
		checks += 1
		if trace != tr16 or b16 != (1 if v16 else 0):
			failures += 1
			print("FAIL if 16 ", vals, " ", trace, " ", tr16, " ", b16, " ", v16)
		trace = []
		var e16 := 0
		if vals.size() == 0:
			e16 = 9
		elif (t(1) and not (((t(3) or T(1)) and (not t(1) and not t(3))) and (not (t(3) and not t(1)) and (t(3) or t(2))))):
			e16 = 1
		if not ((t(1) and not (((t(3) or T(1)) and (not t(1) and not t(3))) and (not (t(3) and not t(1)) and (t(3) or t(2)))))):
			e16 += 2
		var want16 = 1 if v16 else 2
		if e16 != want16 or trace != tr16 + tr16:
			failures += 1
			print("FAIL elif 16 ", vals, " ", trace, " ", e16)
		# 17
		trace = []
		var v17 = (((((t(0) and t(2)) and t(1)) or not (t(2) or (T(2) or not t(3)))) and (T(2) or not ((not t(0) and not t(3)) and (t(2) or t(0))))))
		var tr17 = trace.duplicate()
		trace = []
		var b17 := -1
		if ((((t(0) and t(2)) and t(1)) or not (t(2) or (T(2) or not t(3)))) and (T(2) or not ((not t(0) and not t(3)) and (t(2) or t(0))))):
			b17 = 1
		else:
			b17 = 0
		checks += 1
		if trace != tr17 or b17 != (1 if v17 else 0):
			failures += 1
			print("FAIL if 17 ", vals, " ", trace, " ", tr17, " ", b17, " ", v17)
		trace = []
		var e17 := 0
		if vals.size() == 0:
			e17 = 9
		elif ((((t(0) and t(2)) and t(1)) or not (t(2) or (T(2) or not t(3)))) and (T(2) or not ((not t(0) and not t(3)) and (t(2) or t(0))))):
			e17 = 1
		if not (((((t(0) and t(2)) and t(1)) or not (t(2) or (T(2) or not t(3)))) and (T(2) or not ((not t(0) and not t(3)) and (t(2) or t(0)))))):
			e17 += 2
		var want17 = 1 if v17 else 2
		if e17 != want17 or trace != tr17 + tr17:
			failures += 1
			print("FAIL elif 17 ", vals, " ", trace, " ", e17)
		# 18
		trace = []
		var v18 = (not ((not t(3) or t(0)) or not (t(0) or t(2))))
		var tr18 = trace.duplicate()
		trace = []
		var b18 := -1
		if not ((not t(3) or t(0)) or not (t(0) or t(2))):
			b18 = 1
		else:
			b18 = 0
		checks += 1
		if trace != tr18 or b18 != (1 if v18 else 0):
			failures += 1
			print("FAIL if 18 ", vals, " ", trace, " ", tr18, " ", b18, " ", v18)
		trace = []
		var e18 := 0
		if vals.size() == 0:
			e18 = 9
		elif not ((not t(3) or t(0)) or not (t(0) or t(2))):
			e18 = 1
		if not (not ((not t(3) or t(0)) or not (t(0) or t(2)))):
			e18 += 2
		var want18 = 1 if v18 else 2
		if e18 != want18 or trace != tr18 + tr18:
			failures += 1
			print("FAIL elif 18 ", vals, " ", trace, " ", e18)
		# 19
		trace = []
		var v19 = (((T(3) or (T(3) and t(3))) and ((t(1) and not t(3)) and not (t(3) or T(0)))))
		var tr19 = trace.duplicate()
		trace = []
		var b19 := -1
		if ((T(3) or (T(3) and t(3))) and ((t(1) and not t(3)) and not (t(3) or T(0)))):
			b19 = 1
		else:
			b19 = 0
		checks += 1
		if trace != tr19 or b19 != (1 if v19 else 0):
			failures += 1
			print("FAIL if 19 ", vals, " ", trace, " ", tr19, " ", b19, " ", v19)
		trace = []
		var e19 := 0
		if vals.size() == 0:
			e19 = 9
		elif ((T(3) or (T(3) and t(3))) and ((t(1) and not t(3)) and not (t(3) or T(0)))):
			e19 = 1
		if not (((T(3) or (T(3) and t(3))) and ((t(1) and not t(3)) and not (t(3) or T(0))))):
			e19 += 2
		var want19 = 1 if v19 else 2
		if e19 != want19 or trace != tr19 + tr19:
			failures += 1
			print("FAIL elif 19 ", vals, " ", trace, " ", e19)
		# 20
		trace = []
		var v20 = (((not t(0) and not (t(1) or T(3))) or ((t(1) and t(2)) and (t(1) and t(1)))))
		var tr20 = trace.duplicate()
		trace = []
		var b20 := -1
		if ((not t(0) and not (t(1) or T(3))) or ((t(1) and t(2)) and (t(1) and t(1)))):
			b20 = 1
		else:
			b20 = 0
		checks += 1
		if trace != tr20 or b20 != (1 if v20 else 0):
			failures += 1
			print("FAIL if 20 ", vals, " ", trace, " ", tr20, " ", b20, " ", v20)
		trace = []
		var e20 := 0
		if vals.size() == 0:
			e20 = 9
		elif ((not t(0) and not (t(1) or T(3))) or ((t(1) and t(2)) and (t(1) and t(1)))):
			e20 = 1
		if not (((not t(0) and not (t(1) or T(3))) or ((t(1) and t(2)) and (t(1) and t(1))))):
			e20 += 2
		var want20 = 1 if v20 else 2
		if e20 != want20 or trace != tr20 + tr20:
			failures += 1
			print("FAIL elif 20 ", vals, " ", trace, " ", e20)
		# 21
		trace = []
		var v21 = (((T(3) and not t(1)) and (t(2) and not t(3))))
		var tr21 = trace.duplicate()
		trace = []
		var b21 := -1
		if ((T(3) and not t(1)) and (t(2) and not t(3))):
			b21 = 1
		else:
			b21 = 0
		checks += 1
		if trace != tr21 or b21 != (1 if v21 else 0):
			failures += 1
			print("FAIL if 21 ", vals, " ", trace, " ", tr21, " ", b21, " ", v21)
		trace = []
		var e21 := 0
		if vals.size() == 0:
			e21 = 9
		elif ((T(3) and not t(1)) and (t(2) and not t(3))):
			e21 = 1
		if not (((T(3) and not t(1)) and (t(2) and not t(3)))):
			e21 += 2
		var want21 = 1 if v21 else 2
		if e21 != want21 or trace != tr21 + tr21:
			failures += 1
			print("FAIL elif 21 ", vals, " ", trace, " ", e21)
		# 22
		trace = []
		var v22 = (((not (t(1) or not t(0)) or not t(1)) and t(1)))
		var tr22 = trace.duplicate()
		trace = []
		var b22 := -1
		if ((not (t(1) or not t(0)) or not t(1)) and t(1)):
			b22 = 1
		else:
			b22 = 0
		checks += 1
		if trace != tr22 or b22 != (1 if v22 else 0):
			failures += 1
			print("FAIL if 22 ", vals, " ", trace, " ", tr22, " ", b22, " ", v22)
		trace = []
		var e22 := 0
		if vals.size() == 0:
			e22 = 9
		elif ((not (t(1) or not t(0)) or not t(1)) and t(1)):
			e22 = 1
		if not (((not (t(1) or not t(0)) or not t(1)) and t(1))):
			e22 += 2
		var want22 = 1 if v22 else 2
		if e22 != want22 or trace != tr22 + tr22:
			failures += 1
			print("FAIL elif 22 ", vals, " ", trace, " ", e22)
		# 23
		trace = []
		var v23 = (((not t(3) and t(1)) or not ((t(1) and not t(2)) and not (T(2) and T(1)))))
		var tr23 = trace.duplicate()
		trace = []
		var b23 := -1
		if ((not t(3) and t(1)) or not ((t(1) and not t(2)) and not (T(2) and T(1)))):
			b23 = 1
		else:
			b23 = 0
		checks += 1
		if trace != tr23 or b23 != (1 if v23 else 0):
			failures += 1
			print("FAIL if 23 ", vals, " ", trace, " ", tr23, " ", b23, " ", v23)
		trace = []
		var e23 := 0
		if vals.size() == 0:
			e23 = 9
		elif ((not t(3) and t(1)) or not ((t(1) and not t(2)) and not (T(2) and T(1)))):
			e23 = 1
		if not (((not t(3) and t(1)) or not ((t(1) and not t(2)) and not (T(2) and T(1))))):
			e23 += 2
		var want23 = 1 if v23 else 2
		if e23 != want23 or trace != tr23 + tr23:
			failures += 1
			print("FAIL elif 23 ", vals, " ", trace, " ", e23)
		# 24
		trace = []
		var v24 = ((t(0) and (not (not t(2) or not t(1)) or (t(0) and not t(2)))))
		var tr24 = trace.duplicate()
		trace = []
		var b24 := -1
		if (t(0) and (not (not t(2) or not t(1)) or (t(0) and not t(2)))):
			b24 = 1
		else:
			b24 = 0
		checks += 1
		if trace != tr24 or b24 != (1 if v24 else 0):
			failures += 1
			print("FAIL if 24 ", vals, " ", trace, " ", tr24, " ", b24, " ", v24)
		trace = []
		var e24 := 0
		if vals.size() == 0:
			e24 = 9
		elif (t(0) and (not (not t(2) or not t(1)) or (t(0) and not t(2)))):
			e24 = 1
		if not ((t(0) and (not (not t(2) or not t(1)) or (t(0) and not t(2))))):
			e24 += 2
		var want24 = 1 if v24 else 2
		if e24 != want24 or trace != tr24 + tr24:
			failures += 1
			print("FAIL elif 24 ", vals, " ", trace, " ", e24)
		# 25
		trace = []
		var v25 = (((T(1) or ((T(0) or t(3)) or (not t(0) and t(3)))) and not t(2)))
		var tr25 = trace.duplicate()
		trace = []
		var b25 := -1
		if ((T(1) or ((T(0) or t(3)) or (not t(0) and t(3)))) and not t(2)):
			b25 = 1
		else:
			b25 = 0
		checks += 1
		if trace != tr25 or b25 != (1 if v25 else 0):
			failures += 1
			print("FAIL if 25 ", vals, " ", trace, " ", tr25, " ", b25, " ", v25)
		trace = []
		var e25 := 0
		if vals.size() == 0:
			e25 = 9
		elif ((T(1) or ((T(0) or t(3)) or (not t(0) and t(3)))) and not t(2)):
			e25 = 1
		if not (((T(1) or ((T(0) or t(3)) or (not t(0) and t(3)))) and not t(2))):
			e25 += 2
		var want25 = 1 if v25 else 2
		if e25 != want25 or trace != tr25 + tr25:
			failures += 1
			print("FAIL elif 25 ", vals, " ", trace, " ", e25)
		# 26
		trace = []
		var v26 = (not (t(3) and t(1)))
		var tr26 = trace.duplicate()
		trace = []
		var b26 := -1
		if not (t(3) and t(1)):
			b26 = 1
		else:
			b26 = 0
		checks += 1
		if trace != tr26 or b26 != (1 if v26 else 0):
			failures += 1
			print("FAIL if 26 ", vals, " ", trace, " ", tr26, " ", b26, " ", v26)
		trace = []
		var e26 := 0
		if vals.size() == 0:
			e26 = 9
		elif not (t(3) and t(1)):
			e26 = 1
		if not (not (t(3) and t(1))):
			e26 += 2
		var want26 = 1 if v26 else 2
		if e26 != want26 or trace != tr26 + tr26:
			failures += 1
			print("FAIL elif 26 ", vals, " ", trace, " ", e26)
		# 27
		trace = []
		var v27 = ((T(0) or T(3)))
		var tr27 = trace.duplicate()
		trace = []
		var b27 := -1
		if (T(0) or T(3)):
			b27 = 1
		else:
			b27 = 0
		checks += 1
		if trace != tr27 or b27 != (1 if v27 else 0):
			failures += 1
			print("FAIL if 27 ", vals, " ", trace, " ", tr27, " ", b27, " ", v27)
		trace = []
		var e27 := 0
		if vals.size() == 0:
			e27 = 9
		elif (T(0) or T(3)):
			e27 = 1
		if not ((T(0) or T(3))):
			e27 += 2
		var want27 = 1 if v27 else 2
		if e27 != want27 or trace != tr27 + tr27:
			failures += 1
			print("FAIL elif 27 ", vals, " ", trace, " ", e27)
		# 28
		trace = []
		var v28 = (((T(0) or T(3)) or (t(0) or t(1))))
		var tr28 = trace.duplicate()
		trace = []
		var b28 := -1
		if ((T(0) or T(3)) or (t(0) or t(1))):
			b28 = 1
		else:
			b28 = 0
		checks += 1
		if trace != tr28 or b28 != (1 if v28 else 0):
			failures += 1
			print("FAIL if 28 ", vals, " ", trace, " ", tr28, " ", b28, " ", v28)
		trace = []
		var e28 := 0
		if vals.size() == 0:
			e28 = 9
		elif ((T(0) or T(3)) or (t(0) or t(1))):
			e28 = 1
		if not (((T(0) or T(3)) or (t(0) or t(1)))):
			e28 += 2
		var want28 = 1 if v28 else 2
		if e28 != want28 or trace != tr28 + tr28:
			failures += 1
			print("FAIL elif 28 ", vals, " ", trace, " ", e28)
		# 29
		trace = []
		var v29 = ((t(1) and not t(2)))
		var tr29 = trace.duplicate()
		trace = []
		var b29 := -1
		if (t(1) and not t(2)):
			b29 = 1
		else:
			b29 = 0
		checks += 1
		if trace != tr29 or b29 != (1 if v29 else 0):
			failures += 1
			print("FAIL if 29 ", vals, " ", trace, " ", tr29, " ", b29, " ", v29)
		trace = []
		var e29 := 0
		if vals.size() == 0:
			e29 = 9
		elif (t(1) and not t(2)):
			e29 = 1
		if not ((t(1) and not t(2))):
			e29 += 2
		var want29 = 1 if v29 else 2
		if e29 != want29 or trace != tr29 + tr29:
			failures += 1
			print("FAIL elif 29 ", vals, " ", trace, " ", e29)
		# 30
		trace = []
		var v30 = (((T(0) and T(3)) and not (t(2) or t(2))))
		var tr30 = trace.duplicate()
		trace = []
		var b30 := -1
		if ((T(0) and T(3)) and not (t(2) or t(2))):
			b30 = 1
		else:
			b30 = 0
		checks += 1
		if trace != tr30 or b30 != (1 if v30 else 0):
			failures += 1
			print("FAIL if 30 ", vals, " ", trace, " ", tr30, " ", b30, " ", v30)
		trace = []
		var e30 := 0
		if vals.size() == 0:
			e30 = 9
		elif ((T(0) and T(3)) and not (t(2) or t(2))):
			e30 = 1
		if not (((T(0) and T(3)) and not (t(2) or t(2)))):
			e30 += 2
		var want30 = 1 if v30 else 2
		if e30 != want30 or trace != tr30 + tr30:
			failures += 1
			print("FAIL elif 30 ", vals, " ", trace, " ", e30)
		# 31
		trace = []
		var v31 = ((t(3) and t(0)))
		var tr31 = trace.duplicate()
		trace = []
		var b31 := -1
		if (t(3) and t(0)):
			b31 = 1
		else:
			b31 = 0
		checks += 1
		if trace != tr31 or b31 != (1 if v31 else 0):
			failures += 1
			print("FAIL if 31 ", vals, " ", trace, " ", tr31, " ", b31, " ", v31)
		trace = []
		var e31 := 0
		if vals.size() == 0:
			e31 = 9
		elif (t(3) and t(0)):
			e31 = 1
		if not ((t(3) and t(0))):
			e31 += 2
		var want31 = 1 if v31 else 2
		if e31 != want31 or trace != tr31 + tr31:
			failures += 1
			print("FAIL elif 31 ", vals, " ", trace, " ", e31)
		# 32
		trace = []
		var v32 = ((not (t(2) and T(3)) or not (T(2) and t(0))))
		var tr32 = trace.duplicate()
		trace = []
		var b32 := -1
		if (not (t(2) and T(3)) or not (T(2) and t(0))):
			b32 = 1
		else:
			b32 = 0
		checks += 1
		if trace != tr32 or b32 != (1 if v32 else 0):
			failures += 1
			print("FAIL if 32 ", vals, " ", trace, " ", tr32, " ", b32, " ", v32)
		trace = []
		var e32 := 0
		if vals.size() == 0:
			e32 = 9
		elif (not (t(2) and T(3)) or not (T(2) and t(0))):
			e32 = 1
		if not ((not (t(2) and T(3)) or not (T(2) and t(0)))):
			e32 += 2
		var want32 = 1 if v32 else 2
		if e32 != want32 or trace != tr32 + tr32:
			failures += 1
			print("FAIL elif 32 ", vals, " ", trace, " ", e32)
		# 33
		trace = []
		var v33 = ((t(2) and t(1)))
		var tr33 = trace.duplicate()
		trace = []
		var b33 := -1
		if (t(2) and t(1)):
			b33 = 1
		else:
			b33 = 0
		checks += 1
		if trace != tr33 or b33 != (1 if v33 else 0):
			failures += 1
			print("FAIL if 33 ", vals, " ", trace, " ", tr33, " ", b33, " ", v33)
		trace = []
		var e33 := 0
		if vals.size() == 0:
			e33 = 9
		elif (t(2) and t(1)):
			e33 = 1
		if not ((t(2) and t(1))):
			e33 += 2
		var want33 = 1 if v33 else 2
		if e33 != want33 or trace != tr33 + tr33:
			failures += 1
			print("FAIL elif 33 ", vals, " ", trace, " ", e33)
		# 34
		trace = []
		var v34 = (not (((t(2) and T(0)) or not (T(2) or t(3))) or ((t(1) and not t(2)) and T(3))))
		var tr34 = trace.duplicate()
		trace = []
		var b34 := -1
		if not (((t(2) and T(0)) or not (T(2) or t(3))) or ((t(1) and not t(2)) and T(3))):
			b34 = 1
		else:
			b34 = 0
		checks += 1
		if trace != tr34 or b34 != (1 if v34 else 0):
			failures += 1
			print("FAIL if 34 ", vals, " ", trace, " ", tr34, " ", b34, " ", v34)
		trace = []
		var e34 := 0
		if vals.size() == 0:
			e34 = 9
		elif not (((t(2) and T(0)) or not (T(2) or t(3))) or ((t(1) and not t(2)) and T(3))):
			e34 = 1
		if not (not (((t(2) and T(0)) or not (T(2) or t(3))) or ((t(1) and not t(2)) and T(3)))):
			e34 += 2
		var want34 = 1 if v34 else 2
		if e34 != want34 or trace != tr34 + tr34:
			failures += 1
			print("FAIL elif 34 ", vals, " ", trace, " ", e34)
		# 35
		trace = []
		var v35 = ((T(3) and T(3)))
		var tr35 = trace.duplicate()
		trace = []
		var b35 := -1
		if (T(3) and T(3)):
			b35 = 1
		else:
			b35 = 0
		checks += 1
		if trace != tr35 or b35 != (1 if v35 else 0):
			failures += 1
			print("FAIL if 35 ", vals, " ", trace, " ", tr35, " ", b35, " ", v35)
		trace = []
		var e35 := 0
		if vals.size() == 0:
			e35 = 9
		elif (T(3) and T(3)):
			e35 = 1
		if not ((T(3) and T(3))):
			e35 += 2
		var want35 = 1 if v35 else 2
		if e35 != want35 or trace != tr35 + tr35:
			failures += 1
			print("FAIL elif 35 ", vals, " ", trace, " ", e35)
		# 36
		trace = []
		var v36 = ((((t(2) or t(0)) and (t(3) and not t(1))) and ((t(1) or (T(1) or t(0))) and (not t(0) and (T(2) and T(2))))))
		var tr36 = trace.duplicate()
		trace = []
		var b36 := -1
		if (((t(2) or t(0)) and (t(3) and not t(1))) and ((t(1) or (T(1) or t(0))) and (not t(0) and (T(2) and T(2))))):
			b36 = 1
		else:
			b36 = 0
		checks += 1
		if trace != tr36 or b36 != (1 if v36 else 0):
			failures += 1
			print("FAIL if 36 ", vals, " ", trace, " ", tr36, " ", b36, " ", v36)
		trace = []
		var e36 := 0
		if vals.size() == 0:
			e36 = 9
		elif (((t(2) or t(0)) and (t(3) and not t(1))) and ((t(1) or (T(1) or t(0))) and (not t(0) and (T(2) and T(2))))):
			e36 = 1
		if not ((((t(2) or t(0)) and (t(3) and not t(1))) and ((t(1) or (T(1) or t(0))) and (not t(0) and (T(2) and T(2)))))):
			e36 += 2
		var want36 = 1 if v36 else 2
		if e36 != want36 or trace != tr36 + tr36:
			failures += 1
			print("FAIL elif 36 ", vals, " ", trace, " ", e36)
		# 37
		trace = []
		var v37 = (((t(1) and T(0)) and not (not (T(1) and not (not t(0) and not t(0))) or not ((T(2) or T(3)) and not (t(0) and T(3))))))
		var tr37 = trace.duplicate()
		trace = []
		var b37 := -1
		if ((t(1) and T(0)) and not (not (T(1) and not (not t(0) and not t(0))) or not ((T(2) or T(3)) and not (t(0) and T(3))))):
			b37 = 1
		else:
			b37 = 0
		checks += 1
		if trace != tr37 or b37 != (1 if v37 else 0):
			failures += 1
			print("FAIL if 37 ", vals, " ", trace, " ", tr37, " ", b37, " ", v37)
		trace = []
		var e37 := 0
		if vals.size() == 0:
			e37 = 9
		elif ((t(1) and T(0)) and not (not (T(1) and not (not t(0) and not t(0))) or not ((T(2) or T(3)) and not (t(0) and T(3))))):
			e37 = 1
		if not (((t(1) and T(0)) and not (not (T(1) and not (not t(0) and not t(0))) or not ((T(2) or T(3)) and not (t(0) and T(3)))))):
			e37 += 2
		var want37 = 1 if v37 else 2
		if e37 != want37 or trace != tr37 + tr37:
			failures += 1
			print("FAIL elif 37 ", vals, " ", trace, " ", e37)
		# 38
		trace = []
		var v38 = (not (not t(3) or t(0)))
		var tr38 = trace.duplicate()
		trace = []
		var b38 := -1
		if not (not t(3) or t(0)):
			b38 = 1
		else:
			b38 = 0
		checks += 1
		if trace != tr38 or b38 != (1 if v38 else 0):
			failures += 1
			print("FAIL if 38 ", vals, " ", trace, " ", tr38, " ", b38, " ", v38)
		trace = []
		var e38 := 0
		if vals.size() == 0:
			e38 = 9
		elif not (not t(3) or t(0)):
			e38 = 1
		if not (not (not t(3) or t(0))):
			e38 += 2
		var want38 = 1 if v38 else 2
		if e38 != want38 or trace != tr38 + tr38:
			failures += 1
			print("FAIL elif 38 ", vals, " ", trace, " ", e38)
		# 39
		trace = []
		var v39 = ((((T(3) and not t(2)) and (t(2) and T(1))) and (not (t(2) or t(2)) and (T(2) or t(3)))))
		var tr39 = trace.duplicate()
		trace = []
		var b39 := -1
		if (((T(3) and not t(2)) and (t(2) and T(1))) and (not (t(2) or t(2)) and (T(2) or t(3)))):
			b39 = 1
		else:
			b39 = 0
		checks += 1
		if trace != tr39 or b39 != (1 if v39 else 0):
			failures += 1
			print("FAIL if 39 ", vals, " ", trace, " ", tr39, " ", b39, " ", v39)
		trace = []
		var e39 := 0
		if vals.size() == 0:
			e39 = 9
		elif (((T(3) and not t(2)) and (t(2) and T(1))) and (not (t(2) or t(2)) and (T(2) or t(3)))):
			e39 = 1
		if not ((((T(3) and not t(2)) and (t(2) and T(1))) and (not (t(2) or t(2)) and (T(2) or t(3))))):
			e39 += 2
		var want39 = 1 if v39 else 2
		if e39 != want39 or trace != tr39 + tr39:
			failures += 1
			print("FAIL elif 39 ", vals, " ", trace, " ", e39)
		# 40
		trace = []
		var v40 = ((t(0) and (T(3) and (t(2) or t(0)))))
		var tr40 = trace.duplicate()
		trace = []
		var b40 := -1
		if (t(0) and (T(3) and (t(2) or t(0)))):
			b40 = 1
		else:
			b40 = 0
		checks += 1
		if trace != tr40 or b40 != (1 if v40 else 0):
			failures += 1
			print("FAIL if 40 ", vals, " ", trace, " ", tr40, " ", b40, " ", v40)
		trace = []
		var e40 := 0
		if vals.size() == 0:
			e40 = 9
		elif (t(0) and (T(3) and (t(2) or t(0)))):
			e40 = 1
		if not ((t(0) and (T(3) and (t(2) or t(0))))):
			e40 += 2
		var want40 = 1 if v40 else 2
		if e40 != want40 or trace != tr40 + tr40:
			failures += 1
			print("FAIL elif 40 ", vals, " ", trace, " ", e40)
		# 41
		trace = []
		var v41 = (not ((((T(0) or t(0)) and not (t(2) or t(3))) and not (t(3) or (T(3) and not t(0)))) or (((not t(3) or t(3)) or not (T(1) or T(0))) or t(3))))
		var tr41 = trace.duplicate()
		trace = []
		var b41 := -1
		if not ((((T(0) or t(0)) and not (t(2) or t(3))) and not (t(3) or (T(3) and not t(0)))) or (((not t(3) or t(3)) or not (T(1) or T(0))) or t(3))):
			b41 = 1
		else:
			b41 = 0
		checks += 1
		if trace != tr41 or b41 != (1 if v41 else 0):
			failures += 1
			print("FAIL if 41 ", vals, " ", trace, " ", tr41, " ", b41, " ", v41)
		trace = []
		var e41 := 0
		if vals.size() == 0:
			e41 = 9
		elif not ((((T(0) or t(0)) and not (t(2) or t(3))) and not (t(3) or (T(3) and not t(0)))) or (((not t(3) or t(3)) or not (T(1) or T(0))) or t(3))):
			e41 = 1
		if not (not ((((T(0) or t(0)) and not (t(2) or t(3))) and not (t(3) or (T(3) and not t(0)))) or (((not t(3) or t(3)) or not (T(1) or T(0))) or t(3)))):
			e41 += 2
		var want41 = 1 if v41 else 2
		if e41 != want41 or trace != tr41 + tr41:
			failures += 1
			print("FAIL elif 41 ", vals, " ", trace, " ", e41)
		# 42
		trace = []
		var v42 = ((((T(3) and T(0)) or (T(3) or (t(2) or t(2)))) and ((not (not t(2) and not t(3)) or (t(2) and T(1))) and ((not t(3) and T(2)) and (not t(1) and T(2))))))
		var tr42 = trace.duplicate()
		trace = []
		var b42 := -1
		if (((T(3) and T(0)) or (T(3) or (t(2) or t(2)))) and ((not (not t(2) and not t(3)) or (t(2) and T(1))) and ((not t(3) and T(2)) and (not t(1) and T(2))))):
			b42 = 1
		else:
			b42 = 0
		checks += 1
		if trace != tr42 or b42 != (1 if v42 else 0):
			failures += 1
			print("FAIL if 42 ", vals, " ", trace, " ", tr42, " ", b42, " ", v42)
		trace = []
		var e42 := 0
		if vals.size() == 0:
			e42 = 9
		elif (((T(3) and T(0)) or (T(3) or (t(2) or t(2)))) and ((not (not t(2) and not t(3)) or (t(2) and T(1))) and ((not t(3) and T(2)) and (not t(1) and T(2))))):
			e42 = 1
		if not ((((T(3) and T(0)) or (T(3) or (t(2) or t(2)))) and ((not (not t(2) and not t(3)) or (t(2) and T(1))) and ((not t(3) and T(2)) and (not t(1) and T(2)))))):
			e42 += 2
		var want42 = 1 if v42 else 2
		if e42 != want42 or trace != tr42 + tr42:
			failures += 1
			print("FAIL elif 42 ", vals, " ", trace, " ", e42)
		# 43
		trace = []
		var v43 = ((t(2) and t(0)))
		var tr43 = trace.duplicate()
		trace = []
		var b43 := -1
		if (t(2) and t(0)):
			b43 = 1
		else:
			b43 = 0
		checks += 1
		if trace != tr43 or b43 != (1 if v43 else 0):
			failures += 1
			print("FAIL if 43 ", vals, " ", trace, " ", tr43, " ", b43, " ", v43)
		trace = []
		var e43 := 0
		if vals.size() == 0:
			e43 = 9
		elif (t(2) and t(0)):
			e43 = 1
		if not ((t(2) and t(0))):
			e43 += 2
		var want43 = 1 if v43 else 2
		if e43 != want43 or trace != tr43 + tr43:
			failures += 1
			print("FAIL elif 43 ", vals, " ", trace, " ", e43)
		# 44
		trace = []
		var v44 = ((t(3) and (t(0) or T(3))))
		var tr44 = trace.duplicate()
		trace = []
		var b44 := -1
		if (t(3) and (t(0) or T(3))):
			b44 = 1
		else:
			b44 = 0
		checks += 1
		if trace != tr44 or b44 != (1 if v44 else 0):
			failures += 1
			print("FAIL if 44 ", vals, " ", trace, " ", tr44, " ", b44, " ", v44)
		trace = []
		var e44 := 0
		if vals.size() == 0:
			e44 = 9
		elif (t(3) and (t(0) or T(3))):
			e44 = 1
		if not ((t(3) and (t(0) or T(3)))):
			e44 += 2
		var want44 = 1 if v44 else 2
		if e44 != want44 or trace != tr44 + tr44:
			failures += 1
			print("FAIL elif 44 ", vals, " ", trace, " ", e44)
		# 45
		trace = []
		var v45 = ((not (t(1) or t(2)) and (not t(1) and T(1))))
		var tr45 = trace.duplicate()
		trace = []
		var b45 := -1
		if (not (t(1) or t(2)) and (not t(1) and T(1))):
			b45 = 1
		else:
			b45 = 0
		checks += 1
		if trace != tr45 or b45 != (1 if v45 else 0):
			failures += 1
			print("FAIL if 45 ", vals, " ", trace, " ", tr45, " ", b45, " ", v45)
		trace = []
		var e45 := 0
		if vals.size() == 0:
			e45 = 9
		elif (not (t(1) or t(2)) and (not t(1) and T(1))):
			e45 = 1
		if not ((not (t(1) or t(2)) and (not t(1) and T(1)))):
			e45 += 2
		var want45 = 1 if v45 else 2
		if e45 != want45 or trace != tr45 + tr45:
			failures += 1
			print("FAIL elif 45 ", vals, " ", trace, " ", e45)
		# 46
		trace = []
		var v46 = (not (t(2) or t(2)))
		var tr46 = trace.duplicate()
		trace = []
		var b46 := -1
		if not (t(2) or t(2)):
			b46 = 1
		else:
			b46 = 0
		checks += 1
		if trace != tr46 or b46 != (1 if v46 else 0):
			failures += 1
			print("FAIL if 46 ", vals, " ", trace, " ", tr46, " ", b46, " ", v46)
		trace = []
		var e46 := 0
		if vals.size() == 0:
			e46 = 9
		elif not (t(2) or t(2)):
			e46 = 1
		if not (not (t(2) or t(2))):
			e46 += 2
		var want46 = 1 if v46 else 2
		if e46 != want46 or trace != tr46 + tr46:
			failures += 1
			print("FAIL elif 46 ", vals, " ", trace, " ", e46)
		# 47
		trace = []
		var v47 = (not ((T(0) or t(3)) and (T(1) and t(2))))
		var tr47 = trace.duplicate()
		trace = []
		var b47 := -1
		if not ((T(0) or t(3)) and (T(1) and t(2))):
			b47 = 1
		else:
			b47 = 0
		checks += 1
		if trace != tr47 or b47 != (1 if v47 else 0):
			failures += 1
			print("FAIL if 47 ", vals, " ", trace, " ", tr47, " ", b47, " ", v47)
		trace = []
		var e47 := 0
		if vals.size() == 0:
			e47 = 9
		elif not ((T(0) or t(3)) and (T(1) and t(2))):
			e47 = 1
		if not (not ((T(0) or t(3)) and (T(1) and t(2)))):
			e47 += 2
		var want47 = 1 if v47 else 2
		if e47 != want47 or trace != tr47 + tr47:
			failures += 1
			print("FAIL elif 47 ", vals, " ", trace, " ", e47)
		# 48
		trace = []
		var v48 = (((not t(3) and T(2)) and ((not t(1) and not t(0)) and (not t(0) or T(0)))))
		var tr48 = trace.duplicate()
		trace = []
		var b48 := -1
		if ((not t(3) and T(2)) and ((not t(1) and not t(0)) and (not t(0) or T(0)))):
			b48 = 1
		else:
			b48 = 0
		checks += 1
		if trace != tr48 or b48 != (1 if v48 else 0):
			failures += 1
			print("FAIL if 48 ", vals, " ", trace, " ", tr48, " ", b48, " ", v48)
		trace = []
		var e48 := 0
		if vals.size() == 0:
			e48 = 9
		elif ((not t(3) and T(2)) and ((not t(1) and not t(0)) and (not t(0) or T(0)))):
			e48 = 1
		if not (((not t(3) and T(2)) and ((not t(1) and not t(0)) and (not t(0) or T(0))))):
			e48 += 2
		var want48 = 1 if v48 else 2
		if e48 != want48 or trace != tr48 + tr48:
			failures += 1
			print("FAIL elif 48 ", vals, " ", trace, " ", e48)
		# 49
		trace = []
		var v49 = ((T(1) and not t(0)))
		var tr49 = trace.duplicate()
		trace = []
		var b49 := -1
		if (T(1) and not t(0)):
			b49 = 1
		else:
			b49 = 0
		checks += 1
		if trace != tr49 or b49 != (1 if v49 else 0):
			failures += 1
			print("FAIL if 49 ", vals, " ", trace, " ", tr49, " ", b49, " ", v49)
		trace = []
		var e49 := 0
		if vals.size() == 0:
			e49 = 9
		elif (T(1) and not t(0)):
			e49 = 1
		if not ((T(1) and not t(0))):
			e49 += 2
		var want49 = 1 if v49 else 2
		if e49 != want49 or trace != tr49 + tr49:
			failures += 1
			print("FAIL elif 49 ", vals, " ", trace, " ", e49)
		# 50
		trace = []
		var v50 = (((t(3) and not t(1)) and t(1)))
		var tr50 = trace.duplicate()
		trace = []
		var b50 := -1
		if ((t(3) and not t(1)) and t(1)):
			b50 = 1
		else:
			b50 = 0
		checks += 1
		if trace != tr50 or b50 != (1 if v50 else 0):
			failures += 1
			print("FAIL if 50 ", vals, " ", trace, " ", tr50, " ", b50, " ", v50)
		trace = []
		var e50 := 0
		if vals.size() == 0:
			e50 = 9
		elif ((t(3) and not t(1)) and t(1)):
			e50 = 1
		if not (((t(3) and not t(1)) and t(1))):
			e50 += 2
		var want50 = 1 if v50 else 2
		if e50 != want50 or trace != tr50 + tr50:
			failures += 1
			print("FAIL elif 50 ", vals, " ", trace, " ", e50)
		# 51
		trace = []
		var v51 = (not (((t(3) and not t(0)) and not t(1)) and ((not t(3) or t(1)) and (not t(2) and T(0)))))
		var tr51 = trace.duplicate()
		trace = []
		var b51 := -1
		if not (((t(3) and not t(0)) and not t(1)) and ((not t(3) or t(1)) and (not t(2) and T(0)))):
			b51 = 1
		else:
			b51 = 0
		checks += 1
		if trace != tr51 or b51 != (1 if v51 else 0):
			failures += 1
			print("FAIL if 51 ", vals, " ", trace, " ", tr51, " ", b51, " ", v51)
		trace = []
		var e51 := 0
		if vals.size() == 0:
			e51 = 9
		elif not (((t(3) and not t(0)) and not t(1)) and ((not t(3) or t(1)) and (not t(2) and T(0)))):
			e51 = 1
		if not (not (((t(3) and not t(0)) and not t(1)) and ((not t(3) or t(1)) and (not t(2) and T(0))))):
			e51 += 2
		var want51 = 1 if v51 else 2
		if e51 != want51 or trace != tr51 + tr51:
			failures += 1
			print("FAIL elif 51 ", vals, " ", trace, " ", e51)
		# 52
		trace = []
		var v52 = ((t(0) or t(1)))
		var tr52 = trace.duplicate()
		trace = []
		var b52 := -1
		if (t(0) or t(1)):
			b52 = 1
		else:
			b52 = 0
		checks += 1
		if trace != tr52 or b52 != (1 if v52 else 0):
			failures += 1
			print("FAIL if 52 ", vals, " ", trace, " ", tr52, " ", b52, " ", v52)
		trace = []
		var e52 := 0
		if vals.size() == 0:
			e52 = 9
		elif (t(0) or t(1)):
			e52 = 1
		if not ((t(0) or t(1))):
			e52 += 2
		var want52 = 1 if v52 else 2
		if e52 != want52 or trace != tr52 + tr52:
			failures += 1
			print("FAIL elif 52 ", vals, " ", trace, " ", e52)
		# 53
		trace = []
		var v53 = ((not t(2) or (((t(1) and t(0)) and (not t(1) or t(3))) or T(0))))
		var tr53 = trace.duplicate()
		trace = []
		var b53 := -1
		if (not t(2) or (((t(1) and t(0)) and (not t(1) or t(3))) or T(0))):
			b53 = 1
		else:
			b53 = 0
		checks += 1
		if trace != tr53 or b53 != (1 if v53 else 0):
			failures += 1
			print("FAIL if 53 ", vals, " ", trace, " ", tr53, " ", b53, " ", v53)
		trace = []
		var e53 := 0
		if vals.size() == 0:
			e53 = 9
		elif (not t(2) or (((t(1) and t(0)) and (not t(1) or t(3))) or T(0))):
			e53 = 1
		if not ((not t(2) or (((t(1) and t(0)) and (not t(1) or t(3))) or T(0)))):
			e53 += 2
		var want53 = 1 if v53 else 2
		if e53 != want53 or trace != tr53 + tr53:
			failures += 1
			print("FAIL elif 53 ", vals, " ", trace, " ", e53)
		# 54
		trace = []
		var v54 = (((T(0) and ((not t(2) or t(0)) or (t(2) or t(0)))) or (((not t(1) and t(1)) or (T(2) or t(2))) and ((t(0) or not t(1)) and (t(0) or T(0))))))
		var tr54 = trace.duplicate()
		trace = []
		var b54 := -1
		if ((T(0) and ((not t(2) or t(0)) or (t(2) or t(0)))) or (((not t(1) and t(1)) or (T(2) or t(2))) and ((t(0) or not t(1)) and (t(0) or T(0))))):
			b54 = 1
		else:
			b54 = 0
		checks += 1
		if trace != tr54 or b54 != (1 if v54 else 0):
			failures += 1
			print("FAIL if 54 ", vals, " ", trace, " ", tr54, " ", b54, " ", v54)
		trace = []
		var e54 := 0
		if vals.size() == 0:
			e54 = 9
		elif ((T(0) and ((not t(2) or t(0)) or (t(2) or t(0)))) or (((not t(1) and t(1)) or (T(2) or t(2))) and ((t(0) or not t(1)) and (t(0) or T(0))))):
			e54 = 1
		if not (((T(0) and ((not t(2) or t(0)) or (t(2) or t(0)))) or (((not t(1) and t(1)) or (T(2) or t(2))) and ((t(0) or not t(1)) and (t(0) or T(0)))))):
			e54 += 2
		var want54 = 1 if v54 else 2
		if e54 != want54 or trace != tr54 + tr54:
			failures += 1
			print("FAIL elif 54 ", vals, " ", trace, " ", e54)
		# 55
		trace = []
		var v55 = ((T(2) and t(2)))
		var tr55 = trace.duplicate()
		trace = []
		var b55 := -1
		if (T(2) and t(2)):
			b55 = 1
		else:
			b55 = 0
		checks += 1
		if trace != tr55 or b55 != (1 if v55 else 0):
			failures += 1
			print("FAIL if 55 ", vals, " ", trace, " ", tr55, " ", b55, " ", v55)
		trace = []
		var e55 := 0
		if vals.size() == 0:
			e55 = 9
		elif (T(2) and t(2)):
			e55 = 1
		if not ((T(2) and t(2))):
			e55 += 2
		var want55 = 1 if v55 else 2
		if e55 != want55 or trace != tr55 + tr55:
			failures += 1
			print("FAIL elif 55 ", vals, " ", trace, " ", e55)
		# 56
		trace = []
		var v56 = (((t(2) or not t(1)) or t(2)))
		var tr56 = trace.duplicate()
		trace = []
		var b56 := -1
		if ((t(2) or not t(1)) or t(2)):
			b56 = 1
		else:
			b56 = 0
		checks += 1
		if trace != tr56 or b56 != (1 if v56 else 0):
			failures += 1
			print("FAIL if 56 ", vals, " ", trace, " ", tr56, " ", b56, " ", v56)
		trace = []
		var e56 := 0
		if vals.size() == 0:
			e56 = 9
		elif ((t(2) or not t(1)) or t(2)):
			e56 = 1
		if not (((t(2) or not t(1)) or t(2))):
			e56 += 2
		var want56 = 1 if v56 else 2
		if e56 != want56 or trace != tr56 + tr56:
			failures += 1
			print("FAIL elif 56 ", vals, " ", trace, " ", e56)
		# 57
		trace = []
		var v57 = ((not t(1) and t(3)))
		var tr57 = trace.duplicate()
		trace = []
		var b57 := -1
		if (not t(1) and t(3)):
			b57 = 1
		else:
			b57 = 0
		checks += 1
		if trace != tr57 or b57 != (1 if v57 else 0):
			failures += 1
			print("FAIL if 57 ", vals, " ", trace, " ", tr57, " ", b57, " ", v57)
		trace = []
		var e57 := 0
		if vals.size() == 0:
			e57 = 9
		elif (not t(1) and t(3)):
			e57 = 1
		if not ((not t(1) and t(3))):
			e57 += 2
		var want57 = 1 if v57 else 2
		if e57 != want57 or trace != tr57 + tr57:
			failures += 1
			print("FAIL elif 57 ", vals, " ", trace, " ", e57)
		# 58
		trace = []
		var v58 = ((not (((t(2) or not t(2)) and (T(0) and t(2))) and ((not t(1) and t(3)) and t(0))) or (((t(1) or T(1)) and (t(1) or t(1))) or (not t(3) or T(2)))))
		var tr58 = trace.duplicate()
		trace = []
		var b58 := -1
		if (not (((t(2) or not t(2)) and (T(0) and t(2))) and ((not t(1) and t(3)) and t(0))) or (((t(1) or T(1)) and (t(1) or t(1))) or (not t(3) or T(2)))):
			b58 = 1
		else:
			b58 = 0
		checks += 1
		if trace != tr58 or b58 != (1 if v58 else 0):
			failures += 1
			print("FAIL if 58 ", vals, " ", trace, " ", tr58, " ", b58, " ", v58)
		trace = []
		var e58 := 0
		if vals.size() == 0:
			e58 = 9
		elif (not (((t(2) or not t(2)) and (T(0) and t(2))) and ((not t(1) and t(3)) and t(0))) or (((t(1) or T(1)) and (t(1) or t(1))) or (not t(3) or T(2)))):
			e58 = 1
		if not ((not (((t(2) or not t(2)) and (T(0) and t(2))) and ((not t(1) and t(3)) and t(0))) or (((t(1) or T(1)) and (t(1) or t(1))) or (not t(3) or T(2))))):
			e58 += 2
		var want58 = 1 if v58 else 2
		if e58 != want58 or trace != tr58 + tr58:
			failures += 1
			print("FAIL elif 58 ", vals, " ", trace, " ", e58)
		# 59
		trace = []
		var v59 = ((t(3) or not t(3)))
		var tr59 = trace.duplicate()
		trace = []
		var b59 := -1
		if (t(3) or not t(3)):
			b59 = 1
		else:
			b59 = 0
		checks += 1
		if trace != tr59 or b59 != (1 if v59 else 0):
			failures += 1
			print("FAIL if 59 ", vals, " ", trace, " ", tr59, " ", b59, " ", v59)
		trace = []
		var e59 := 0
		if vals.size() == 0:
			e59 = 9
		elif (t(3) or not t(3)):
			e59 = 1
		if not ((t(3) or not t(3))):
			e59 += 2
		var want59 = 1 if v59 else 2
		if e59 != want59 or trace != tr59 + tr59:
			failures += 1
			print("FAIL elif 59 ", vals, " ", trace, " ", e59)
		# 60
		trace = []
		var v60 = (t(0) and t(1))
		var tr60 = trace.duplicate()
		trace = []
		var b60 := -1
		if t(0) and t(1):
			b60 = 1
		else:
			b60 = 0
		checks += 1
		if trace != tr60 or b60 != (1 if v60 else 0):
			failures += 1
			print("FAIL if 60 ", vals, " ", trace, " ", tr60, " ", b60, " ", v60)
		trace = []
		var e60 := 0
		if vals.size() == 0:
			e60 = 9
		elif t(0) and t(1):
			e60 = 1
		if not (t(0) and t(1)):
			e60 += 2
		var want60 = 1 if v60 else 2
		if e60 != want60 or trace != tr60 + tr60:
			failures += 1
			print("FAIL elif 60 ", vals, " ", trace, " ", e60)
		# 61
		trace = []
		var v61 = (t(0) or t(1))
		var tr61 = trace.duplicate()
		trace = []
		var b61 := -1
		if t(0) or t(1):
			b61 = 1
		else:
			b61 = 0
		checks += 1
		if trace != tr61 or b61 != (1 if v61 else 0):
			failures += 1
			print("FAIL if 61 ", vals, " ", trace, " ", tr61, " ", b61, " ", v61)
		trace = []
		var e61 := 0
		if vals.size() == 0:
			e61 = 9
		elif t(0) or t(1):
			e61 = 1
		if not (t(0) or t(1)):
			e61 += 2
		var want61 = 1 if v61 else 2
		if e61 != want61 or trace != tr61 + tr61:
			failures += 1
			print("FAIL elif 61 ", vals, " ", trace, " ", e61)
		# 62
		trace = []
		var v62 = (true and t(0))
		var tr62 = trace.duplicate()
		trace = []
		var b62 := -1
		if true and t(0):
			b62 = 1
		else:
			b62 = 0
		checks += 1
		if trace != tr62 or b62 != (1 if v62 else 0):
			failures += 1
			print("FAIL if 62 ", vals, " ", trace, " ", tr62, " ", b62, " ", v62)
		trace = []
		var e62 := 0
		if vals.size() == 0:
			e62 = 9
		elif true and t(0):
			e62 = 1
		if not (true and t(0)):
			e62 += 2
		var want62 = 1 if v62 else 2
		if e62 != want62 or trace != tr62 + tr62:
			failures += 1
			print("FAIL elif 62 ", vals, " ", trace, " ", e62)
		# 63
		trace = []
		var v63 = (t(0) and false)
		var tr63 = trace.duplicate()
		trace = []
		var b63 := -1
		if t(0) and false:
			b63 = 1
		else:
			b63 = 0
		checks += 1
		if trace != tr63 or b63 != (1 if v63 else 0):
			failures += 1
			print("FAIL if 63 ", vals, " ", trace, " ", tr63, " ", b63, " ", v63)
		trace = []
		var e63 := 0
		if vals.size() == 0:
			e63 = 9
		elif t(0) and false:
			e63 = 1
		if not (t(0) and false):
			e63 += 2
		var want63 = 1 if v63 else 2
		if e63 != want63 or trace != tr63 + tr63:
			failures += 1
			print("FAIL elif 63 ", vals, " ", trace, " ", e63)
		# 64
		trace = []
		var v64 = (false or t(1))
		var tr64 = trace.duplicate()
		trace = []
		var b64 := -1
		if false or t(1):
			b64 = 1
		else:
			b64 = 0
		checks += 1
		if trace != tr64 or b64 != (1 if v64 else 0):
			failures += 1
			print("FAIL if 64 ", vals, " ", trace, " ", tr64, " ", b64, " ", v64)
		trace = []
		var e64 := 0
		if vals.size() == 0:
			e64 = 9
		elif false or t(1):
			e64 = 1
		if not (false or t(1)):
			e64 += 2
		var want64 = 1 if v64 else 2
		if e64 != want64 or trace != tr64 + tr64:
			failures += 1
			print("FAIL elif 64 ", vals, " ", trace, " ", e64)
		# 65
		trace = []
		var v65 = (t(0) or true)
		var tr65 = trace.duplicate()
		trace = []
		var b65 := -1
		if t(0) or true:
			b65 = 1
		else:
			b65 = 0
		checks += 1
		if trace != tr65 or b65 != (1 if v65 else 0):
			failures += 1
			print("FAIL if 65 ", vals, " ", trace, " ", tr65, " ", b65, " ", v65)
		trace = []
		var e65 := 0
		if vals.size() == 0:
			e65 = 9
		elif t(0) or true:
			e65 = 1
		if not (t(0) or true):
			e65 += 2
		var want65 = 1 if v65 else 2
		if e65 != want65 or trace != tr65 + tr65:
			failures += 1
			print("FAIL elif 65 ", vals, " ", trace, " ", e65)
		# 66
		trace = []
		var v66 = (null and t(0))
		var tr66 = trace.duplicate()
		trace = []
		var b66 := -1
		if null and t(0):
			b66 = 1
		else:
			b66 = 0
		checks += 1
		if trace != tr66 or b66 != (1 if v66 else 0):
			failures += 1
			print("FAIL if 66 ", vals, " ", trace, " ", tr66, " ", b66, " ", v66)
		trace = []
		var e66 := 0
		if vals.size() == 0:
			e66 = 9
		elif null and t(0):
			e66 = 1
		if not (null and t(0)):
			e66 += 2
		var want66 = 1 if v66 else 2
		if e66 != want66 or trace != tr66 + tr66:
			failures += 1
			print("FAIL elif 66 ", vals, " ", trace, " ", e66)
		# 67
		trace = []
		var v67 = (T(0) and T(1) or T(2) and T(3))
		var tr67 = trace.duplicate()
		trace = []
		var b67 := -1
		if T(0) and T(1) or T(2) and T(3):
			b67 = 1
		else:
			b67 = 0
		checks += 1
		if trace != tr67 or b67 != (1 if v67 else 0):
			failures += 1
			print("FAIL if 67 ", vals, " ", trace, " ", tr67, " ", b67, " ", v67)
		trace = []
		var e67 := 0
		if vals.size() == 0:
			e67 = 9
		elif T(0) and T(1) or T(2) and T(3):
			e67 = 1
		if not (T(0) and T(1) or T(2) and T(3)):
			e67 += 2
		var want67 = 1 if v67 else 2
		if e67 != want67 or trace != tr67 + tr67:
			failures += 1
			print("FAIL elif 67 ", vals, " ", trace, " ", e67)
	print("checks: ", checks)
	print("failures: ", failures)
