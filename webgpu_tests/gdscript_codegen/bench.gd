extends SceneTree

func med(f: Callable, n: int) -> float:
	var r := []
	for k in 7:
		var t := Time.get_ticks_usec()
		f.call(n)
		r.append(Time.get_ticks_usec() - t)
	r.sort()
	return r[0] / 1000.0

func t_loop(n: int):
	var c := 0
	for i in n:
		c += 1
func t_while_plain(n: int):
	var i := 0
	while i < n:
		i += 1
func t_while_and(n: int):
	var i := 0
	var f := true
	while i < n and f:
		i += 1
func t_while_or(n: int):
	var i := 0
	var f := false
	while f or i < n:
		i += 1
func t_while_and_u(n):
	var i = 0
	var f = true
	while i < n and f:
		i += 1
func t_if_not(n: int):
	var c := 0
	var f := false
	for i in n:
		if not f:
			c += 1
func t_if_not_u(n: int):
	var c = 0
	var f = false
	for i in n:
		if not f:
			c += 1
func t_if_notnot_and(n: int):
	var c := 0
	var f := false
	var g := true
	for i in n:
		if not f and g:
			c += 1
func t_if_not_paren(n: int):
	var c := 0
	var f := false
	var g := true
	for i in n:
		if not (f and g):
			c += 1
func t_if_cmp_int(n: int):
	var c := 0
	for i in n:
		if i < 5000000:
			c += 1
func t_if_cmp_float(n: int):
	var c := 0
	var x := 0.5
	for i in n:
		if x < 0.7:
			c += 1
func t_if_cmp_u(n: int):
	var c = 0
	for i in n:
		if i < 5000000:
			c += 1
func t_if_cmp_eq(n: int):
	var c := 0
	for i in n:
		if i == 3:
			c += 1
func t_if_bool(n: int):
	var c := 0
	var f := true
	for i in n:
		if f:
			c += 1
func t_tern_plain(n: int):
	var c := 0
	var f := true
	for i in n:
		c += 1 if f else 2
func t_tern_and(n: int):
	var c := 0
	var f := true
	var g := true
	for i in n:
		c += 1 if f and g else 2
func t_tern_cmp(n: int):
	var c := 0
	for i in n:
		c += 1 if i < 5000000 else 2
func t_match_int(n: int):
	var c := 0
	for i in n:
		match i & 7:
			0: c += 1
			1: c += 2
			2: c += 3
			5: c += 4
			_: c += 5
func t_match_str(n: int):
	var c := 0
	var keys := ["a", "b", "c", "dd"]
	for i in n:
		match keys[i & 3]:
			"a": c += 1
			"b": c += 2
			"c": c += 3
			_: c += 5
func t_match_enum(n: int):
	var c := 0
	for i in n:
		match i & 3:
			0, 1: c += 1
			2: c += 2
			_: c += 5
func t_unary_minus(n: int):
	var c := 0
	for i in n:
		c += -i

func _init():
	var N := 5000000
	var names = []
	var args = OS.get_cmdline_user_args()
	for pair in [["loop", t_loop], ["while_plain", t_while_plain], ["while_and", t_while_and], ["while_or", t_while_or], ["while_and_u", t_while_and_u], ["if_not", t_if_not], ["if_not_u", t_if_not_u], ["if_not_and", t_if_notnot_and], ["if_not_paren", t_if_not_paren], ["if_cmp_int", t_if_cmp_int], ["if_cmp_float", t_if_cmp_float], ["if_cmp_u", t_if_cmp_u], ["if_cmp_eq", t_if_cmp_eq], ["if_bool", t_if_bool], ["tern_plain", t_tern_plain], ["tern_and", t_tern_and], ["tern_cmp", t_tern_cmp], ["match_int", t_match_int], ["match_str", t_match_str], ["match_enum", t_match_enum], ["unary_minus", t_unary_minus]]:
		print("%s %.1f" % [pair[0], med(pair[1], N)])
	quit()
