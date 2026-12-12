/**************************************************************************/
/*  test_html_ui_color_mix_text.h                                         */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// color-mix() written as Chrome 159 writes it: the computed value of a registered <color> that reads currentcolor, and what a colour
// property's style reads back. The expected strings are what Chrome gave for the same inputs.

namespace TestHtmlUIColorMixText {

using namespace HtmlUI;

// The computed value of a registered <color> custom property set to p_value on a child of a #369 element.
static String computed_of(const String &p_value) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(100, 100));
	CHECK(view->register_property("--c", "<color>", true, "black") == "");
	view->load_html_string("<div style='color:#369'><span id=s style=\"--c:" + p_value + "\"></span></div>");
	view->update_now();
	const String text = view->get_element_by_id("s")->get_computed_style("--c");
	memdelete(view);
	return text;
}

// What get_style() reads back from a style attribute.
static String specified_of(const String &p_property, const String &p_value) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(100, 100));
	view->load_html_string("<span id=s style=\"" + p_property + ":" + p_value + "\"></span>");
	view->update_now();
	const String text = view->get_element_by_id("s")->get_style(p_property);
	memdelete(view);
	return text;
}

TEST_CASE("[HtmlUI][ColorMix] a registered colour that reads currentcolor is computed as Chrome writes it") {
	CHECK(computed_of("color-mix(in srgb, currentcolor, red)") == "color-mix(in srgb, currentcolor, rgb(255, 0, 0))");
	CHECK(computed_of("color-mix(in srgb, currentcolor 30%, red)") == "color-mix(in srgb, currentcolor 30%, rgb(255, 0, 0) 70%)");
	CHECK(computed_of("color-mix(in srgb, red, currentcolor 30%)") == "color-mix(in srgb, rgb(255, 0, 0) 70%, currentcolor 30%)");
	CHECK(computed_of("color-mix(in srgb, currentcolor, red 30%)") == "color-mix(in srgb, currentcolor 70%, rgb(255, 0, 0) 30%)");
	CHECK(computed_of("color-mix(in srgb, currentColor 40%, red 20%)") == "color-mix(in srgb, currentcolor 40%, rgb(255, 0, 0) 20%)"); // under 100%: kept (the mix is translucent)
	CHECK(computed_of("color-mix(in srgb, currentcolor 100%, red 0%)") == "color-mix(in srgb, currentcolor 100%, rgb(255, 0, 0) 0%)");
	CHECK(computed_of("color-mix(in srgb, currentcolor 50%, red 50%)") == "color-mix(in srgb, currentcolor, rgb(255, 0, 0))"); // the even split is not written
	CHECK(computed_of("color-mix(in srgb, currentcolor 70%, red 70%)") == "color-mix(in srgb, currentcolor, rgb(255, 0, 0))"); // over 100%: scaled to it, here to 50/50
	CHECK(computed_of("color-mix(in srgb, currentcolor, transparent)") == "color-mix(in srgb, currentcolor, rgba(0, 0, 0, 0))");
	CHECK(computed_of("color-mix(in srgb, #fff, currentcolor)") == "color-mix(in srgb, rgb(255, 255, 255), currentcolor)");
	CHECK(computed_of("color-mix(in srgb, rgb(1 2 3 / 50%), currentcolor)") == "color-mix(in srgb, rgba(1, 2, 3, 0.5), currentcolor)");
	CHECK(computed_of("color-mix(in srgb, color-mix(in srgb, currentcolor, red), blue)") == "color-mix(in srgb, color-mix(in srgb, currentcolor, rgb(255, 0, 0)), rgb(0, 0, 255))");
}

TEST_CASE("[HtmlUI][ColorMix] the space: oklab and a shorter hue are the defaults and are not written") {
	CHECK(computed_of("color-mix(in oklab, currentcolor, red)") == "color-mix(currentcolor, rgb(255, 0, 0))");
	CHECK(computed_of("color-mix(in oklch, currentcolor, red)") == "color-mix(in oklch, currentcolor, rgb(255, 0, 0))");
	CHECK(computed_of("color-mix(in hsl shorter hue, currentcolor, red)") == "color-mix(in hsl, currentcolor, rgb(255, 0, 0))");
	CHECK(computed_of("color-mix(in hsl longer hue, currentcolor, red)") == "color-mix(in hsl longer hue, currentcolor, rgb(255, 0, 0))");
	CHECK(computed_of("COLOR-MIX(IN SRGB, red, currentcolor)") == "color-mix(in srgb, rgb(255, 0, 0), currentcolor)");
}

TEST_CASE("[HtmlUI][ColorMix] a colour property's style reads back normalised, a custom property's as written") {
	CHECK(specified_of("background-color", "color-mix(in srgb, currentcolor 30%, red)") == "color-mix(in srgb, currentcolor 30%, red 70%)");
	CHECK(specified_of("background-color", "color-mix(in srgb, red, currentcolor 30%)") == "color-mix(in srgb, red 70%, currentcolor 30%)");
	CHECK(specified_of("background-color", "color-mix(in srgb, currentcolor 50%, red 50%)") == "color-mix(in srgb, currentcolor, red)");
	CHECK(specified_of("background-color", "color-mix(in srgb, currentcolor 70%, red 70%)") == "color-mix(in srgb, currentcolor 70%, red 70%)"); // (only a computed value is scaled)
	CHECK(specified_of("background-color", "color-mix(in oklab, red, blue)") == "color-mix(red, blue)");
	CHECK(specified_of("color", "color-mix(in srgb, #fff, currentcolor)") == "color-mix(in srgb, rgb(255, 255, 255), currentcolor)"); // named colours stay named, the others are rgb()
	CHECK(specified_of("color", "COLOR-MIX(IN SRGB, Red, CurrentColor)") == "color-mix(in srgb, red, currentcolor)");
	CHECK(specified_of("color", "color-mix(in hsl shorter hue, currentcolor, red)") == "color-mix(in hsl, currentcolor, red)");
	CHECK(specified_of("--d", "color-mix(in srgb, currentColor 40%, red 20%)") == "color-mix(in srgb, currentColor 40%, red 20%)");
	// A value that is not a single color-mix() is read back as before.
	CHECK(specified_of("color", "red") == "red");
	CHECK(specified_of("color", "color-mix(in srgb, red)") == "color-mix(in srgb, red)");
}

} // namespace TestHtmlUIColorMixText
