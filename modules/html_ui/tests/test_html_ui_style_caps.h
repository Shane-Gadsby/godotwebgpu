/**************************************************************************/
/*  test_html_ui_style_caps.h                                             */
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

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// Style sharing without cliffs (task 689): the fingerprint of an element holds the leaves it matches whatever their number (it was a
// 256-bit set, and a sheet with more leaves switched element sharing off), the two sharing tables let go of their oldest entries when they
// are full (they were emptied whole, live entries with the dead), and a full restyle frees the styles of before as the walk is done with
// them (the old pool lived beside the new one to the end). Counts, never times: the engine's own counters of what it shared, evicted and held.

namespace TestHtmlUIStyleCaps {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

TEST_CASE("[HtmlUI][StyleCaps] a sheet with more than 256 attribute selectors keeps element sharing on, and the values are right") {
	String css = ".row { color: #123456; }";
	for (int k = 0; k < 300; k++) {
		css += vformat(" .row[data-k%d] { margin-left: %dpx; }", k, k + 1);
	}
	String html = "<ul>";
	for (int i = 0; i < 600; i++) {
		html += vformat("<li class='row' id='r%d' data-k%d>x</li>", i, i % 300);
	}
	html += "</ul>";
	Rig on(html, css, true);
	Rig off(html, css, false);
	on.engine.reset_sharing_stats();
	on.update(true);
	off.update(true);
	const StyleEngine::SharingStats s = on.engine.get_sharing_stats();
	CHECK_MESSAGE(on.engine.get_fingerprint_leaf_count() >= 300, "leaves ", on.engine.get_fingerprint_leaf_count());
	CHECK(on.engine.is_fingerprint_sharing_on());
	// Every attribute makes a fingerprint of its own: the second row of each takes the style of the first.
	CHECK_MESSAGE(s.shared >= 290, "shared ", s.shared, " cascaded ", s.cascaded);
	for (const int i : { 0, 5, 255, 256, 280, 299, 300, 555, 599 }) {
		const String id = vformat("r%d", i);
		CHECK_MESSAGE(prop(on, id, "margin-left") == vformat("%dpx", (i % 300) + 1), id, " ", prop(on, id, "margin-left"));
		CHECK_MESSAGE(prop(on, id, "margin-left") == prop(off, id, "margin-left"), id);
	}
	CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off).is_empty());
	// A change of one row's attribute moves it to another fingerprint.
	on.dom.set_attribute(on.dom.get_element_by_id("r10"), "data-k280", "");
	off.dom.set_attribute(off.dom.get_element_by_id("r10"), "data-k280", "");
	on.update();
	off.update();
	CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off).is_empty());
}

// A page whose root changes style again and again: every change gives the root a style of its own, so what its children are keyed by
// (their parent's style class) is new each time and the old entries are dead. A second subtree is never touched but for one row that
// changes class: its entries must live through all of it.
TEST_CASE("[HtmlUI][StyleCaps] the sharing tables evict the oldest entries and never empty whole") {
	const int kinds = 30;
	String css = "";
	for (int k = 0; k < kinds; k++) {
		css += vformat(" .k%d { width: %dpx; } .s%d { height: %dpx; }", k, k + 1, k, k + 1);
	}
	String html = "<div id='root'>";
	for (int k = 0; k < kinds; k++) {
		for (int j = 0; j < 3; j++) {
			html += vformat("<div class='k%d'>x</div>", k);
		}
	}
	html += "</div><div id='stable'>";
	for (int k = 0; k < kinds; k++) {
		for (int j = 0; j < 2; j++) {
			html += vformat("<div class='s%d' id='s%d_%d'>x</div>", k, k, j);
		}
	}
	html += "</div>";
	Rig on(html, css, true);
	Rig off(html, css, false);
	on.update(true);
	off.update(true);
	on.engine.reset_sharing_stats();
	uint32_t drops = 0;
	uint32_t evicted = 0;
	uint32_t stable_cascaded = 0;
	const int iterations = 300;
	for (int i = 0; i < iterations; i++) {
		const String style = vformat("color: rgb(0, 0, %d); font-size: %dpx", i % 256, 10 + (i % 40));
		on.dom.set_attribute(on.dom.get_element_by_id("root"), "style", style);
		off.dom.set_attribute(off.dom.get_element_by_id("root"), "style", style);
		on.update();
		on.result.end_frame(); // (what the view does once the boxes are done with the styles that went)
		off.update();
		// One stable row changes class and back, in an update of its own.
		const String cls = vformat("s%d", i % 2 == 0 ? 3 : 4);
		on.dom.set_attribute(on.dom.get_element_by_id("s7_0"), "class", cls);
		off.dom.set_attribute(off.dom.get_element_by_id("s7_0"), "class", cls);
		const StyleEngine::SharingStats before = on.engine.get_sharing_stats();
		on.update();
		on.result.end_frame();
		off.update();
		const StyleEngine::SharingStats after = on.engine.get_sharing_stats();
		if (i >= 4) {
			stable_cascaded += after.cascaded - before.cascaded;
		}
		if (i % 100 == 99) {
			const String diff = TestHtmlUIStyleSharing::compare_rigs(on, off);
			CHECK_MESSAGE(diff.is_empty(), "iteration ", i, ": ", diff);
		}
	}
	const StyleEngine::SharingStats s = on.engine.get_sharing_stats();
	drops = s.table_drops;
	evicted = s.evicted;
	print_line(vformat("STYLECAPS churn: table_drops %d, evicted %d, stable-row cascades %d, share table %d, element table %d, styles alive %d (%d elements)", (int)drops, (int)evicted, (int)stable_cascaded, on.engine.get_share_table_size(), on.engine.get_element_share_table_size(), (int)on.result.styles.live_count(), (int)on.dom.size()));
	CHECK_MESSAGE(drops == 0, "a whole table was emptied ", drops, " times");
	CHECK_MESSAGE(stable_cascaded == 0, "the stable row ran the cascade ", stable_cascaded, " times");
	const int nodes = (int)on.dom.size();
	CHECK_MESSAGE(on.engine.get_share_table_size() <= nodes + 64, "share table ", on.engine.get_share_table_size());
	CHECK_MESSAGE(on.engine.get_element_share_table_size() <= 2 * nodes + 128, "element table ", on.engine.get_element_share_table_size());
	CHECK_MESSAGE(on.result.styles.live_count() <= 2 * nodes, "styles alive ", on.result.styles.live_count());
	CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off).is_empty());
}

TEST_CASE("[HtmlUI][StyleCaps] a full restyle frees the styles of before as it goes: the peak is about one pool") {
	const int count = 600;
	String css = "";
	String html = "<div id='root'>";
	for (int i = 0; i < count; i++) {
		css += vformat(" .u%d { width: %dpx; }", i, i + 1);
		html += vformat("<div class='u%d' id='e%d'>x</div>", i, i);
	}
	html += "</div>";
	Rig on(html, css, true);
	Rig off(html, css, false);
	on.update(true);
	off.update(true);
	const int unique = (int)on.engine.count_styles(on.dom, on.result).unique_styles;
	CHECK_MESSAGE(unique >= count, "distinct styles ", unique);
	on.engine.reset_sharing_stats();
	on.update(true); // a full restyle keeps the styles of before for the walk
	on.result.end_frame();
	off.update(true);
	const StyleEngine::SharingStats s = on.engine.get_sharing_stats();
	print_line(vformat("STYLECAPS full restyle: %d distinct styles, peak %d alive", unique, (int)s.peak_styles));
	CHECK_MESSAGE(s.peak_styles <= (uint32_t)(unique + unique / 8 + 32), "peak ", s.peak_styles, " for ", unique, " styles");
	CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off).is_empty());
	CHECK(prop(on, "e17", "width") == "18px");
	// And it can go again, and an edit after it still reaches the right slot.
	on.dom.set_attribute(on.dom.get_element_by_id("e17"), "class", "u20");
	on.update();
	on.result.end_frame();
	CHECK(prop(on, "e17", "width") == "21px");
}

} // namespace TestHtmlUIStyleCaps
