/**************************************************************************/
/*  test_html_ui_value_editors.h                                          */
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

#ifdef TOOLS_ENABLED

#include "../editor/value_editors.h"

#include "tests/test_macros.h"

// The Styles pane's value editors' text half (task 341): which parts of a value get an editor, what each reads into and writes back.

namespace TestHtmlUIValueEditors {

using namespace HtmlUI;

static String span_text(const String &p_value, const ValueEditors::Span &p_span) {
	return p_value.substr(p_span.begin, p_span.end - p_span.begin);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][ValueEditors] angles are found in rotate, transform and filter, and read in every unit") {
	String value = "translate(10px, 0) rotate(45deg) skewX(-0.25turn) scale(2)";
	Vector<ValueEditors::Span> spans = ValueEditors::find("transform", value);
	REQUIRE(spans.size() == 2);
	CHECK(spans[0].kind == ValueEditors::KIND_ANGLE);
	CHECK(span_text(value, spans[0]) == "45deg");
	CHECK(span_text(value, spans[1]) == "-0.25turn");
	CHECK(ValueEditors::find("rotate", "1 1 1 90deg").size() == 1);
	value = "blur(2px) hue-rotate(120deg)";
	spans = ValueEditors::find("filter", value);
	REQUIRE(spans.size() == 1);
	CHECK(span_text(value, spans[0]) == "120deg");
	// Not a property with angles, nor an angle: no editor.
	CHECK(ValueEditors::find("margin", "10deg").is_empty());
	CHECK(ValueEditors::find("transform", "rotate(var(--a))").is_empty());
	CHECK(ValueEditors::find("transform", "translate(45px)").is_empty());

	ValueEditors::Angle a;
	REQUIRE(ValueEditors::parse_angle("0.5turn", a));
	CHECK(ValueEditors::angle_to_degrees(a) == doctest::Approx(180));
	REQUIRE(ValueEditors::parse_angle("100grad", a));
	CHECK(ValueEditors::angle_to_degrees(a) == doctest::Approx(90));
	REQUIRE(ValueEditors::parse_angle("3.14159265rad", a));
	CHECK(ValueEditors::angle_to_degrees(a) == doctest::Approx(180).epsilon(0.001));
	CHECK_FALSE(ValueEditors::parse_angle("45px", a));
	CHECK_FALSE(ValueEditors::parse_angle("45", a));
	// The same direction in the unit the text had.
	CHECK(ValueEditors::format_angle(ValueEditors::angle_from_degrees(90, "turn")) == "0.25turn");
	CHECK(ValueEditors::format_angle(ValueEditors::angle_from_degrees(90, "grad")) == "100grad");
	CHECK(ValueEditors::format_angle(ValueEditors::angle_from_degrees(33.3333, "deg")) == "33.33deg");
	CHECK(ValueEditors::format_angle(ValueEditors::angle_from_degrees(180, "rad")) == "3.1416rad");
	// replace() puts it back in the value.
	value = "translate(10px, 0) rotate(45deg)";
	spans = ValueEditors::find("transform", value);
	CHECK(ValueEditors::replace(value, spans[0], "90deg") == "translate(10px, 0) rotate(90deg)");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][ValueEditors] each shadow of a list has an editor, and writes back what it read") {
	const String value = "0 2px 4px rgba(0, 0, 0, 0.3), inset 1px 1px 0 -1px #fff, none";
	const Vector<ValueEditors::Span> spans = ValueEditors::find("box-shadow", value);
	REQUIRE(spans.size() == 2);
	CHECK(span_text(value, spans[0]) == "0 2px 4px rgba(0, 0, 0, 0.3)");
	ValueEditors::Shadow s;
	REQUIRE(ValueEditors::parse_shadow(span_text(value, spans[0]), s));
	CHECK_FALSE(s.inset);
	CHECK(s.y.value == doctest::Approx(2));
	CHECK(s.x.unit.is_empty()); // The bare 0.
	CHECK(s.blur.value == doctest::Approx(4));
	CHECK(s.color == "rgba(0, 0, 0, 0.3)");
	CHECK(ValueEditors::format_shadow(s) == "0 2px 4px rgba(0, 0, 0, 0.3)");
	REQUIRE(ValueEditors::parse_shadow(span_text(value, spans[1]), s));
	CHECK(s.inset);
	CHECK(s.spread.value == doctest::Approx(-1));
	CHECK(ValueEditors::format_shadow(s) == "inset 1px 1px 0 -1px #fff");
	// A text-shadow has no spread or inset; a drop-shadow() inside a filter is found too.
	CHECK(ValueEditors::format_shadow(s, false) == "1px 1px 0 #fff");
	const String filter = "blur(1px) drop-shadow(2px 3px 4px red)";
	const Vector<ValueEditors::Span> drop = ValueEditors::find("filter", filter);
	REQUIRE(drop.size() == 1);
	CHECK(span_text(filter, drop[0]) == "2px 3px 4px red");
	CHECK(ValueEditors::find("text-shadow", "1px 1px red").size() == 1);
	// Edits: changing a number keeps its unit; a blur that was not written stays out while it is 0.
	REQUIRE(ValueEditors::parse_shadow("3px 4px #000", s));
	s.x.value = 8;
	CHECK(ValueEditors::format_shadow(s) == "8px 4px #000");
	s.blur.value = 6;
	CHECK(ValueEditors::format_shadow(s) == "8px 4px 6px #000");
	// What it cannot read has no editor.
	CHECK_FALSE(ValueEditors::parse_shadow("var(--s)", s));
	CHECK_FALSE(ValueEditors::parse_shadow("calc(1px + 2px) 2px red", s));
	CHECK_FALSE(ValueEditors::parse_shadow("1px red blue", s));
	CHECK(ValueEditors::find("box-shadow", "var(--elevation)").is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][ValueEditors] easing functions are read as a curve and written as the keyword when they are one") {
	const String value = "opacity 1s ease-in-out, transform 0.3s cubic-bezier(0.1, 0.7, 1, 0.1) 0.1s, color 2s steps(4, jump-start)";
	const Vector<ValueEditors::Span> spans = ValueEditors::find("transition", value);
	REQUIRE(spans.size() == 3);
	CHECK(span_text(value, spans[0]) == "ease-in-out");
	CHECK(span_text(value, spans[1]) == "cubic-bezier(0.1, 0.7, 1, 0.1)");
	CHECK(span_text(value, spans[2]) == "steps(4, jump-start)");
	CHECK(ValueEditors::find("animation-timing-function", "ease, linear").size() == 2);
	CHECK(ValueEditors::find("transition", "opacity 1s linear(0, 0.5, 1)").is_empty());
	CHECK(ValueEditors::find("transition", "opacity 1s").is_empty());

	ValueEditors::Easing e;
	REQUIRE(ValueEditors::parse_easing("ease-in-out", e));
	CHECK(e.p[0] == doctest::Approx(0.42));
	CHECK(e.p[3] == doctest::Approx(1));
	CHECK(ValueEditors::format_easing(e) == "ease-in-out");
	e.p[1] = 0.5; // Dragging a handle off the keyword.
	CHECK(ValueEditors::format_easing(e) == "cubic-bezier(0.42, 0.5, 0.58, 1)");
	e.p[1] = 0;
	CHECK(ValueEditors::format_easing(e) == "ease-in-out"); // Back on it.
	REQUIRE(ValueEditors::parse_easing("cubic-bezier(0, 0, 1, 1)", e));
	CHECK(ValueEditors::format_easing(e) == "linear");
	CHECK_FALSE(ValueEditors::parse_easing("cubic-bezier(2, 0, 1, 1)", e)); // x outside 0..1 is not a valid function.
	CHECK_FALSE(ValueEditors::parse_easing("cubic-bezier(0, 0, 1)", e));
	CHECK_FALSE(ValueEditors::parse_easing("steps(0)", e));
	REQUIRE(ValueEditors::parse_easing("step-start", e));
	CHECK(e.type == ValueEditors::Easing::STEPS);
	CHECK(ValueEditors::format_easing(e) == "steps(1, start)");
	REQUIRE(ValueEditors::parse_easing("steps(5, end)", e));
	CHECK(ValueEditors::format_easing(e) == "steps(5)");

	// The curve the editor draws.
	REQUIRE(ValueEditors::parse_easing("linear", e));
	CHECK(ValueEditors::easing_value(e, 0.3f) == doctest::Approx(0.3).epsilon(0.001));
	REQUIRE(ValueEditors::parse_easing("ease-in", e));
	CHECK(ValueEditors::easing_value(e, 0.5f) < 0.5f);
	CHECK(ValueEditors::easing_value(e, 0) == doctest::Approx(0));
	CHECK(ValueEditors::easing_value(e, 1) == doctest::Approx(1).epsilon(0.001));
	REQUIRE(ValueEditors::parse_easing("steps(4)", e));
	CHECK(ValueEditors::easing_value(e, 0.3f) == doctest::Approx(0.25));
	CHECK(ValueEditors::easing_value(e, 1.0f) == doctest::Approx(1));
	REQUIRE(ValueEditors::parse_easing("steps(4, jump-start)", e));
	CHECK(ValueEditors::easing_value(e, 0.0f) == doctest::Approx(0.25));
	CHECK(ValueEditors::easing_keywords().size() == 5);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][ValueEditors] gradients read into stops and write back with their prelude") {
	const String value = "url(a.png), linear-gradient(to right, #f00 0%, rgb(0 0 255 / 50%) 40%, blue) no-repeat";
	const Vector<ValueEditors::Span> spans = ValueEditors::find("background", value);
	REQUIRE(spans.size() == 1);
	ValueEditors::Gradient g;
	REQUIRE(ValueEditors::parse_gradient(span_text(value, spans[0]), g));
	CHECK(g.function == "linear-gradient");
	CHECK(g.prelude == "to right");
	REQUIRE(g.stops.size() == 3);
	CHECK(g.stops[1].color == "rgb(0 0 255 / 50%)");
	CHECK(g.stops[1].position == doctest::Approx(40));
	CHECK_FALSE(g.stops[2].has_position);
	float degrees = 0;
	REQUIRE(ValueEditors::gradient_angle(g, degrees));
	CHECK(degrees == doctest::Approx(90));
	// Positions as the page fills them in: the last stop goes to 100%.
	const Vector<float> positions = ValueEditors::resolved_positions(g);
	CHECK(positions[0] == doctest::Approx(0));
	CHECK(positions[2] == doctest::Approx(100));
	CHECK(ValueEditors::format_gradient(g) == "linear-gradient(to right, #f00 0%, rgb(0 0 255 / 50%) 40%, blue)");
	// Moving a stop and turning the angle.
	g.stops.write[1].position = 55;
	g.prelude = "45deg";
	CHECK(ValueEditors::format_gradient(g) == "linear-gradient(45deg, #f00 0%, rgb(0 0 255 / 50%) 55%, blue)");
	CHECK(ValueEditors::replace(value, spans[0], ValueEditors::format_gradient(g)) == "url(a.png), linear-gradient(45deg, #f00 0%, rgb(0 0 255 / 50%) 55%, blue) no-repeat");

	// No prelude is 180deg; an even spread between the stops that have a position; hints and two-position stops survive.
	REQUIRE(ValueEditors::parse_gradient("linear-gradient(red, yellow, green 60%, blue)", g));
	CHECK(g.prelude.is_empty());
	REQUIRE(ValueEditors::gradient_angle(g, degrees));
	CHECK(degrees == doctest::Approx(180));
	const Vector<float> spread = ValueEditors::resolved_positions(g);
	CHECK(spread[1] == doctest::Approx(30));
	CHECK(spread[2] == doctest::Approx(60));
	CHECK(spread[3] == doctest::Approx(100));
	REQUIRE(ValueEditors::parse_gradient("repeating-linear-gradient(90deg, red 0 10%, 30%, blue 20% 40%)", g));
	CHECK(g.repeating());
	CHECK(g.shape() == "linear");
	CHECK(g.stops[1].hint);
	CHECK(g.stops[2].tail == "40%");
	CHECK(ValueEditors::format_gradient(g) == "repeating-linear-gradient(90deg, red 0% 10%, 30%, blue 20% 40%)");
	// A radial one has its shape as the prelude; conic has `from`.
	REQUIRE(ValueEditors::parse_gradient("radial-gradient(circle at 20% 30%, red, blue)", g));
	CHECK(g.prelude == "circle at 20% 30%");
	CHECK_FALSE(ValueEditors::gradient_angle(g, degrees));
	REQUIRE(ValueEditors::parse_gradient("conic-gradient(from 90deg at 50% 50%, red, blue)", g));
	REQUIRE(ValueEditors::conic_from(g, degrees));
	CHECK(degrees == doctest::Approx(90));
	// Colours that are functions with commas stay one stop.
	REQUIRE(ValueEditors::parse_gradient("linear-gradient(rgba(0, 0, 0, .5) 10%, color-mix(in srgb, red, blue))", g));
	CHECK(g.stops.size() == 2);
	// What it cannot read (px stops, a single colour, a var in place of stops) gets no editor.
	CHECK(ValueEditors::find("background", "linear-gradient(red 10px, blue)").is_empty());
	CHECK(ValueEditors::find("background", "linear-gradient(red)").is_empty());
	CHECK(ValueEditors::find("background-image", "var(--g)").is_empty());
	CHECK(ValueEditors::find("color", "linear-gradient(red, blue)").is_empty());
}

} // namespace TestHtmlUIValueEditors

#endif // TOOLS_ENABLED
