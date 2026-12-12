/**************************************************************************/
/*  test_html_ui_media311.h                                               */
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

#include "modules/html_ui/tests/test_html_ui_media298.h"

// Task 311: the overflow menu of <video controls> opens as Chrome 159's does. Chrome's numbers were read from its Animation domain: the
// menu scales from 0 to 1 over 0.3 s (ease-out, from its bottom right corner) and fades in over 0.2 s (linear); the entries then fade in
// over 0.4 s and rise 15 px over 0.2 s, the one nearest the bottom (animated-0) fading in alone from 100 ms with ease-in, the others from
// 150 ms (animated-1), 200 ms, ... a further 50 ms for every entry above it. Closing hides the menu at once.

namespace TestHtmlUIMedia311 {

using namespace HtmlUI;
using namespace TestHtmlUIMedia298;

static float style_number(HtmlView *p_view, const char *p_part, int p_index, const char *p_property, int p_which = 0) {
	const Vector<NodeId> nodes = part_nodes(p_view, p_part);
	REQUIRE(p_index < nodes.size());
	const String v = p_view->get_computed_style(p_view->get_element_handle(nodes[p_index]), p_property);
	if (p_which < 0) {
		return v.to_float();
	}
	// "matrix(a, b, c, d, tx, ty)" or "none" (the identity).
	if (!v.begins_with("matrix(")) {
		return p_which == 0 || p_which == 3 ? 1.0f : 0.0f;
	}
	const Vector<String> parts = v.substr(7, v.length() - 8).split(",");
	return p_which < parts.size() ? parts[p_which].strip_edges().to_float() : 0.0f;
}

static float opacity(HtmlView *p_view, const char *p_part) {
	return style_number(p_view, p_part, 0, "opacity", -1);
}

static float scale(HtmlView *p_view, const char *p_part) {
	return style_number(p_view, p_part, 0, "transform", 0);
}

static float rise(HtmlView *p_view, const char *p_part) {
	return style_number(p_view, p_part, 0, "transform", 5);
}

TEST_CASE("[SceneTree][HtmlUI][Media311][Audio] the overflow menu scales and fades in, then its entries come in one after another") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	// 110 px wide with Download: play, full screen, download, mute and speed, so play is animated-4 and speed animated-0.
	HtmlView *view = video_view("controlslist=\"download\"", 190, 110);
	CHECK(opacity(view, "media-overflow-menu") == 1.0f); // closed, nothing to animate
	open_menu(view, 0.0);
	REQUIRE(shown(view, "media-overflow-menu"));
	// As it opens: scale 0, transparent, every entry transparent and 15 px low (the one at the bottom is not).
	CHECK(opacity(view, "media-overflow-menu") == 0.0f);
	CHECK(scale(view, "media-overflow-menu") == 0.0f);
	CHECK(opacity(view, "media-menu-play") == 0.0f);
	CHECK(rise(view, "media-menu-play") == doctest::Approx(15.0f));
	CHECK(rise(view, "media-menu-speed") == 0.0f);
	// 100 ms (Chrome: opacity 0.50, scale 0.49 at 101 ms); no entry has started.
	advance(view, 0.1);
	CHECK(opacity(view, "media-overflow-menu") == doctest::Approx(0.5f).epsilon(0.1));
	CHECK(scale(view, "media-overflow-menu") == doctest::Approx(0.49f).epsilon(0.08));
	CHECK(opacity(view, "media-menu-speed") == 0.0f);
	CHECK(opacity(view, "media-menu-mute") == 0.0f);
	// 250 ms (Chrome at 245 to 260 ms: the menu 0.92 to 0.96 of its size and opaque; the entry at the bottom 0.19 to 0.23 opaque; the next
	// one up 0.41 to 0.50 opaque and 3.0 to 1.9 px from its place).
	advance(view, 0.15);
	CHECK(scale(view, "media-overflow-menu") == doctest::Approx(0.95f).epsilon(0.03));
	CHECK(opacity(view, "media-overflow-menu") == 1.0f);
	CHECK(opacity(view, "media-menu-speed") == doctest::Approx(0.2f).epsilon(0.15));
	CHECK(rise(view, "media-menu-speed") == 0.0f);
	CHECK(rise(view, "media-menu-mute") == doctest::Approx(2.5f).epsilon(0.4));
	CHECK(opacity(view, "media-menu-mute") == doctest::Approx(0.45f).epsilon(0.15));
	CHECK(opacity(view, "media-menu-play") == 0.0f); // the first entry waits 350 ms
	CHECK(rise(view, "media-menu-play") == doctest::Approx(15.0f));
	// Done by 350 + 400 ms.
	advance(view, 0.9);
	for (const char *part : { "media-menu-play", "media-menu-fullscreen", "media-menu-download", "media-menu-mute", "media-menu-speed" }) {
		CHECK(opacity(view, part) == 1.0f);
		CHECK(rise(view, part) == 0.0f);
	}
	// Closing hides it at once, and the entries are ready to come in again.
	click(view, Vector2(5, 5));
	advance(view, 0.05);
	CHECK_FALSE(shown(view, "media-overflow-menu"));
	CHECK(opacity(view, "media-menu-play") == 0.0f);
	open_menu(view, 0.0);
	REQUIRE(shown(view, "media-overflow-menu"));
	CHECK(opacity(view, "media-overflow-menu") == 0.0f);
	advance(view, 0.1);
	CHECK(opacity(view, "media-overflow-menu") > 0.3f);
	CHECK(opacity(view, "media-menu-download") == 0.0f);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Media311][Audio] the entries are counted from the last one shown, and the speed list does not animate") {
	AudioScope audio;
	REQUIRE(FileAccess::exists(CLIP));
	// A wide video has everything on the bar: the speed entry is the whole menu, animated-0, so it does not rise.
	HtmlView *view = video_view("", 40, 320);
	open_menu(view, 0.0);
	advance(view, 0.15);
	CHECK(rise(view, "media-menu-speed") == 0.0f);
	CHECK(opacity(view, "media-menu-speed") < 0.05f); // 100 ms delay, then a 0.4 s fade
	advance(view, 0.2);
	CHECK(opacity(view, "media-menu-speed") > 0.1f);
	advance(view, 0.5);
	click(view, part_rect(view, "media-menu-speed").get_center()); // opens the list
	REQUIRE(shown(view, "media-speed-list"));
	CHECK(opacity(view, "media-speed-list") == 1.0f);
	CHECK(scale(view, "media-speed-list") == 1.0f);
	memdelete(view);
}

} // namespace TestHtmlUIMedia311
