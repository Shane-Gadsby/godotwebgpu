/**************************************************************************/
/*  limits_test.cpp                                                       */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

// What the driver does to a text for a device with small limits: texture arrays back to one binding (collapse_texture_arrays()), and
// the fit of inter-stage variables (plan_interstage_variables(), apply_interstage_plan()), the latter over the
// converter's own output for limits/gaps.vert and .frag: locations up to 21 with gaps, a matrix, an array, one the fragment
// stage never reads, and front_facing.
//
//   limits_test <limits folder> [<out folder>]   the second writes the fitted texts, for a browser to validate

#include "wgsl_text_scan.h"

#include <cstdio>
#include <fstream>
#include <sstream>

using namespace wgsl_text_scan;

static int failures = 0;

static void check(bool p_ok, const char *p_what) {
	if (!p_ok) {
		printf("FAIL limits: %s\n", p_what);
		failures++;
	}
}

static std::string read_file(const std::string &p_path) {
	std::ifstream f(p_path);
	std::stringstream s;
	s << f.rdbuf();
	return s.str();
}

static bool has(const std::string &p_s, const char *p_what) {
	return p_s.find(p_what) != std::string::npos;
}

int main(int argc, char **argv) {
	const std::string dir = argc > 1 ? argv[1] : "limits";
	const std::string vert = read_file(dir + "/gaps.vert.wgsl");
	const std::string frag = read_file(dir + "/gaps.frag.wgsl");
	check(!vert.empty() && !frag.empty(), "the fixtures are there");
	check(interstage_locations_end(vert.data(), vert.size()) == 22, "the highest location is read from the end of the text");
	check(interstage_locations_end("", 0) == 0, "no text has no locations");

	// Room enough: nothing moves. 22 locations and front_facing.
	check(!plan_interstage_variables(vert, frag, 23, true).active, "a shader that fits is left alone");
	check(plan_interstage_variables(vert, frag, 22, true).active, "front_facing counts against the limit");

	const InterstagePlan plan = plan_interstage_variables(vert, frag, 16, true);
	check(plan.active, "one that does not fit gets a plan");
	check(plan.needed == 10, "nine locations are left, and front_facing");
	check(plan.locations.count(21) == 0, "what the fragment stage never reads is dropped");
	std::string v = vert, f = frag;
	check(apply_interstage_plan(v, true, plan) && apply_interstage_plan(f, false, plan), "both stages change");
	for (const std::string *s : { &v, &f }) {
		check(has(*s, "@location(1) uv : vec2f"), "uv moves from 3 to 1");
		check(has(*s, "@location(2) @interpolate(flat) idx : u32"), "idx moves from 10 to 2 and stays flat");
		check(has(*s, "@location(6) m_2 : vec3f") && has(*s, "@location(8) arr_1 : vec2f"), "a matrix and an array keep their order");
		check(!has(*s, "dead :") || !has(*s, "stage_output.dead"), "the unread one is not passed");
	}
	check(!has(v, "stage_output.dead") && !has(f, "stage_input.dead"), "its copies are gone");
	check(has(v, "@location(0) p : vec3f"), "vertex attributes do not move");
	check(has(f, "@location(0) c : vec4f"), "render targets do not move");

	// A text that is converted again with other constants may read more: everything declared stays.
	const InterstagePlan keep = plan_interstage_variables(vert, frag, 16, false);
	check(keep.active && keep.locations.size() == 10 && keep.locations.count(21) == 1, "nothing is dropped when told not to");

	// No fragment stage: nothing to pass.
	const InterstagePlan depth = plan_interstage_variables(vert, "", 16, true);
	std::string d = vert;
	check(depth.active && depth.needed == 0 && apply_interstage_plan(d, true, depth), "without a fragment stage everything goes");
	check(interstage_locations_end(d.data(), d.size()) == 0 && has(d, "@builtin(position)"), "but the position");

	// A fragment stage that reads none of them: WGSL has no empty struct, so the input goes as a whole.
	const std::string blind = "var<private> v : vec3f;\nvar<private> c : vec4f;\n\nfn frag_main()\n{\n    c = vec4f(1.0f);\n}\n\n"
							  "struct SPIRV_Cross_Input\n{\n    @location(21) v : vec3f,\n}\n\nstruct SPIRV_Cross_Output\n{\n    @location(0) c : vec4f,\n}\n\n"
							  "@fragment\nfn main(stage_input : SPIRV_Cross_Input) -> SPIRV_Cross_Output\n{\n    v = stage_input.v;\n    frag_main();\n"
							  "    var stage_output : SPIRV_Cross_Output;\n    stage_output.c = c;\n    return stage_output;\n}\n";
	const InterstagePlan none = plan_interstage_variables(vert, blind, 16, true);
	std::string b = blind, bv = vert;
	check(none.active && none.needed == 0 && apply_interstage_plan(b, false, none) && apply_interstage_plan(bv, true, none), "unread altogether");
	check(!has(b, "stage_input") && !has(b, "SPIRV_Cross_Input") && has(b, "fn main() ->"), "no empty struct is left");

	// Texture arrays split into one binding per element (spirv_binding_layout.h: element k of binding b is at 400 + 16b + k - 1).
	std::string arrays = "@group(1) @binding(12) var maps : texture_2d_array<f32>;\n@group(1) @binding(496) var maps_1 : texture_2d_array<f32>;\n"
						 "@group(1) @binding(497) var maps_2 : texture_2d_array<f32>;\n@group(1) @binding(561) var late_2 : texture_3d<f32>;\n"
						 "@group(1) @binding(562) var late_3 : texture_3d<f32>;\n@group(0) @binding(2) var out_1 : texture_storage_2d<rgba8unorm, write>;\n"
						 "fn f() { a(maps); b(maps_1, maps_2, 2u); c(maps_10, s.maps_1x); d(late_2, late_3); }\n";
	check(count_sampled_textures(scan_resource_vars(arrays)) == 5, "storage textures do not count");
	check(collapse_texture_arrays(arrays) == 3, "three bindings go");
	check(count_sampled_textures(scan_resource_vars(arrays)) == 2, "one texture is left of each array");
	check(has(arrays, "a(maps); b(maps, maps, 2u); c(maps_10, s.maps_1x); d(late_2, late_2);"), "every element reads the one that is left");
	check(has(arrays, "@group(1) @binding(20) var late_2 : texture_3d<f32>;"), "without element 0, the first one left takes its binding");
	check(collapse_texture_arrays(arrays) == 0, "nothing more to do");

	if (argc > 2) {
		const std::string out = argv[2];
		std::ofstream(out + "/fit.vert.wgsl") << v;
		std::ofstream(out + "/fit.frag.wgsl") << f;
		std::ofstream(out + "/none.vert.wgsl") << bv;
		std::ofstream(out + "/none.frag.wgsl") << b;
		std::ofstream(out + "/depth.vert.wgsl") << d;
	}
	printf(failures ? "limits: %d failed\n" : "limits: ok\n", failures);
	return failures ? 1 : 0;
}
