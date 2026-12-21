func f():
	var x1 = outer_function(
			inner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value,
					sixth_argument_value_that_is_long))
	var x2 = outer_function(short_arg,
			inner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value,
					sixth_argument_value_that_is_long))
	var x3 = outer_function(middle_function(
			deep_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value,
					sixth_argument_value_that_is_long)))
	var x4 = [inner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value,
			sixth_argument_value_that_is_long)]
	var x5 = outer_function(inner_function(second_argument_value_long, third_argument_value_long_names), another_arg,
			final_argument_here)
	var x6 = object.method_name(other.inner_function(second_argument_value, third_argument_value, fourth_argument_value,
			fifth_argument_value, sixth_argument_value_that_is_long))
	var x7 = {key_one: inner_function(second_argument_value, third_argument_value, fourth_argument_value,
			fifth_argument_value, sixth_argument_value_that_is_long)}
	outer_function(
			inner_function_with_a_rather_long_name_to_force_overflow(a_single_long_argument_name_goes_here_ok, x))
	var x9 = outer_function(
			inner_function(single_argument_that_is_very_long_indeed_and_more_and_more_and_more_and_more_long_ident))
	var x10 = outer_function(first_function(a_long_argument_value_one, a_long_argument_value_two),
			second_function(a_long_argument_value_one, a_long_argument_value_two))
