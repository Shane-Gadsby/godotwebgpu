/**************************************************************************/
/*  test_html_ui_godot_effect.h                                           */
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

#include "modules/html_ui/paint/css_shader.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"

// Task 661: -godot-effect, glow, dissolve, shine, colorize and crt as built-in shaders on the material layer, written in CSS.

namespace TestHtmlUIGodotEffect {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, const String &p_css = String(), bool p_sandbox = false) {
	HtmlView *view = memnew(HtmlView);
	view->set_sandbox(p_sandbox);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 200));
	if (!p_css.is_empty()) {
		view->add_stylesheet_string(p_css);
	}
	// (a page with a place: a url() in it is made relative to it, and the effect's must not be)
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>", "res://pages/page.html");
	view->update_now();
	return view;
}

static const ShaderParam *find_param(const MaterialSpec &p_spec, const char *p_name) {
	for (int i = 0; i < p_spec.params.size(); i++) {
		if (p_spec.params[i].name == StringName(p_name)) {
			return &p_spec.params[i];
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][GodotEffect] each effect is a shorthand for the material, its uniforms and the room it needs") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div><div id=c></div><div id=d></div><div id=e></div><div id=f></div>",
			"#a { -godot-effect: glow(6px #f00) } #b { -godot-effect: dissolve(40% #00f) } #c { -godot-effect: shine(0.25) }"
			"#d { -godot-effect: colorize(0) } #e { -godot-effect: crt() } #f { -godot-effect: glow(3px red); -godot-effect: none }");
	CHECK(p.style("a").game().godot_material == "html-effect:glow");
	REQUIRE(p.style("a").game().godot_shader_params.size() == 2);
	CHECK(p.style("a").game().godot_shader_params[0].name == StringName("radius"));
	CHECK(float(p.style("a").game().godot_shader_params[0].value) == doctest::Approx(6.0f));
	CHECK(((Color)p.style("a").game().godot_shader_params[1].value).is_equal_approx(Color(1, 0, 0)));
	CHECK(p.style("a").game().godot_material_margin == doctest::Approx(10.0f)); // the glow reaches 6 px: room for it and a little more
	CHECK(p.style("b").game().godot_material == "html-effect:dissolve");
	CHECK(float(p.style("b").game().godot_shader_params[0].value) == doctest::Approx(0.4f));
	CHECK(p.style("b").game().godot_material_margin == 0.0f);
	CHECK(p.style("c").game().godot_material == "html-effect:shine");
	CHECK(float(p.style("c").game().godot_shader_params[0].value) == doctest::Approx(0.25f));
	CHECK(p.style("d").game().godot_material == "html-effect:colorize");
	CHECK(float(p.style("d").game().godot_shader_params[0].value) == 0.0f);
	CHECK(p.style("e").game().godot_material == "html-effect:crt");
	CHECK(float(p.style("e").game().godot_shader_params[0].value) == 1.0f); // the default is full strength
	CHECK(p.style("f").game().godot_material.is_empty()); // none puts the three longhands back
	CHECK(p.style("f").game().godot_shader_params.is_empty());
	CHECK(p.style("f").game().godot_material_margin == 16.0f);
	// Not a value: an unknown name, a number in a glow, a length in a dissolve, a second colour, currentcolor, a second effect.
	for (const char *bad : { "sparkle(3)", "glow(4)", "dissolve(3px)", "glow(red blue)", "glow(2px currentcolor)", "glow(2px) crt()", "glow", "colorize(red)" }) {
		TestHtmlUIStyle::Page q("<div id=a></div>", String("#a { -godot-effect: ") + bad + " }");
		CHECK_MESSAGE(q.style("a").game().godot_material.is_empty(), bad);
	}
}

TEST_CASE("[HtmlUI][GodotEffect] the built-in shaders compile, and a name that is not one is refused") {
	for (const char *name : { "glow", "dissolve", "shine", "colorize", "crt" }) {
		const CssShader *s = html_ui_load_css_shader(String("html-effect:") + name, String(), nullptr);
		REQUIRE_MESSAGE(s != nullptr, name);
		CHECK(s->shader.is_valid());
		bool has_html_box = false;
		for (const CssShaderUniform &u : s->uniforms) {
			has_html_box = has_html_box || u.name == StringName("html_size");
		}
		CHECK_MESSAGE(has_html_box, name);
	}
	ERR_PRINT_OFF;
	CHECK(html_ui_load_css_shader("html-effect:sparkle", String(), nullptr) == nullptr);
	ERR_PRINT_ON;
}

TEST_CASE("[HtmlUI][GodotEffect] an element with an effect gets the material layer and its uniforms, a sandboxed page too") {
	for (const bool sandbox : { false, true }) {
		HtmlView *view = make_view("<div id=a style='width:40px;height:40px;background:#f80;-godot-effect: glow(4px #fc0)'></div>", String(), sandbox);
		const DisplayList &list = view->get_display_list();
		const String label = sandbox ? "sandboxed" : "open";
		REQUIRE_MESSAGE(list.materials.size() == 1, label);
		const MaterialSpec &m = list.materials[0];
		REQUIRE(find_param(m, "radius"));
		CHECK(float(find_param(m, "radius")->value) == doctest::Approx(4.0f));
		REQUIRE(find_param(m, "glow_color"));
		CHECK(find_param(m, "html_size"));
		// The layer is as big as the box and the room the glow wants round it: 40 + 2 * 7.
		const Vector4 box = find_param(m, "html_box")->value;
		CHECK(box.z == doctest::Approx(40.0f));
		const Vector2 size = find_param(m, "html_size")->value;
		CHECK(size.x == doctest::Approx(54.0f));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][GodotEffect] the uniforms and the margin transition between two values of one effect") {
	TestHtmlUIStyle::Page p("<div id=a></div>",
			"#a { -godot-effect: glow(0px transparent); transition: -godot-effect 1s linear } #a.on { -godot-effect: glow(8px #ff0000) }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.animate(p.dom, p.result, 0.5);
	const ComputedStyle &s = p.style("a");
	CHECK(s.game().godot_material == "html-effect:glow");
	REQUIRE(s.game().godot_shader_params.size() == 2);
	CHECK(float(s.game().godot_shader_params[0].value) == doctest::Approx(4.0f));
	CHECK(((Color)s.game().godot_shader_params[1].value).a == doctest::Approx(0.5f));
	CHECK(s.game().godot_material_margin == doctest::Approx((2.0f + 12.0f) * 0.5f)); // 2 px (glow(0px)) to 12 px (glow(8px)), halfway
	p.engine.animate(p.dom, p.result, 1.5);
	CHECK(float(p.style("a").game().godot_shader_params[0].value) == doctest::Approx(8.0f));
}

} // namespace TestHtmlUIGodotEffect
