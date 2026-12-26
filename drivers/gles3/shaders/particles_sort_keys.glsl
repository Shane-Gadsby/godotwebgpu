/* clang-format off */
#[modes]

mode_default =

#[specializations]

#[vertex]

// Where each particle of the process buffer is, read back to sort them by view depth.
layout(location = 3) in highp vec4 xform_1;
layout(location = 4) in highp vec4 xform_2;
layout(location = 5) in highp vec4 xform_3;

/* clang-format on */
out highp vec3 out_position; //tfb:

void main() {
	out_position = vec3(xform_1.w, xform_2.w, xform_3.w);
}

/* clang-format off */
#[fragment]

void main() {

}
/* clang-format on */
