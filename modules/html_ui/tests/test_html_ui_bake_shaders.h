/**************************************************************************/
/*  test_html_ui_bake_shaders.h                                           */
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

#pragma once

#include "tests/test_macros.h"
#include "tests/test_tools.h"

#ifdef TOOLS_ENABLED
#include "modules/html_ui/editor/html_ui_export_plugin.h"
#endif

// Task 203: the shaders HtmlView builds from code are listed for the export's shader bake. The bake itself (the pack of a real WebGPU
// export holds them) is checked by webgpu_tests/html_shader_bake/run.sh.

namespace TestHtmlUIBakeShaders {

#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][EditorTools][BakeShaders] every code shader is listed once, with its text") {
	Vector<Pair<String, String>> canvas, spatial;
	HtmlUIExportPlugin::get_bakeable_shader_codes(canvas, spatial);
	// The painter's thirteen (two of them the ambient variants of task 717, one the page picture of task 643), the transitions' two, the five of -godot-effect (task 661)
	// and the colour vision filter; the four of the 3D quad, the blit that fills its mipmapped texture and the quad of a dragged item (task 1207).
	CHECK(canvas.size() == 21);
	CHECK(spatial.size() == 6);
	HashSet<String> names;
	HashSet<String> texts;
	for (const Pair<String, String> &entry : canvas) {
		CHECK(!entry.first.is_empty());
		CHECK(names.insert(entry.first) != names.end());
		CHECK(entry.second.strip_edges().begins_with("shader_type canvas_item;"));
		// Two kinds with the same text would be one shader at run time, and a table with a kind the painter never builds is a bug.
		CHECK(texts.insert(entry.second) != texts.end());
	}
	for (const Pair<String, String> &entry : spatial) {
		CHECK(names.insert(entry.first) != names.end());
		CHECK((entry.second.contains("shader_type spatial;") || entry.second.contains("shader_type texture_blit;")));
		CHECK(!entry.second.contains("%CULL%"));
		CHECK(!entry.second.contains("%BLEND%"));
		CHECK(!entry.second.contains("%ALPHA%"));
		CHECK(texts.insert(entry.second) != texts.end());
	}
	// The four spatial shaders differ in what the template leaves open: double sided and transparent.
	CHECK(spatial[0].second.contains("cull_back"));
	CHECK(spatial[1].second.contains("cull_disabled"));
	CHECK(spatial[3].second.contains("blend_premul_alpha"));
	CHECK(spatial[4].second.contains("blend_disabled"));
}

// The -godot-effect shaders are baked only for the effects the project's files name (a few tens of KB of download each).
TEST_CASE("[HtmlUI][EditorTools][BakeShaders] the effects a text asks for") {
	HashSet<String> effects;
	HtmlUIExportPlugin::find_effect_references(".sunshine { color: red; } /* crt, glow */", effects);
	CHECK(effects.is_empty()); // no mention of the property: the words alone ask for nothing
	HtmlUIExportPlugin::find_effect_references(".icon { -godot-effect: glow(4px #fc0); }", effects);
	CHECK(effects.size() == 1);
	CHECK(effects.has("glow"));
	HtmlUIExportPlugin::find_effect_references("<div style=\"-godot-material: url(html-effect:dissolve)\">", effects);
	CHECK(effects.has("dissolve"));
	HtmlUIExportPlugin::find_effect_references("element.style.godotEffect = \"crt(1)\"", effects);
	CHECK(effects.has("crt"));
	CHECK(effects.size() == 3);
}

// Every shader HtmlView builds from code compiles. Their text sits in C++ strings, so a C++-only edit to it (an MSVC sweep once gave
// the blur's arrays "= {}") builds, and every other test passes while the page draws nothing where that shader runs.
TEST_CASE("[HtmlUI][EditorTools][BakeShaders] every code shader compiles") {
	Vector<Pair<String, String>> canvas, spatial;
	HtmlUIExportPlugin::get_bakeable_shader_codes(canvas, spatial);
	Vector<Pair<String, String>> all = canvas;
	all.append_array(spatial);
	RenderingServer *rs = RenderingServer::get_singleton();
	for (const Pair<String, String> &entry : all) {
		ErrorDetector errors;
		const RID shader = rs->shader_create_from_code(entry.second, entry.first);
		CHECK_MESSAGE(!errors.has_error, vformat("The shader %s does not compile.", entry.first));
		rs->free_rid(shader);
	}
}
#endif

} // namespace TestHtmlUIBakeShaders
