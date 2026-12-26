/**************************************************************************/
/*  test_html_ui_property_table.h                                         */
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

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style.h"

// The per-property code that properties.json generates (style/css_properties_gen.py: copy, compare, serialise, the typed field
// accessors and the plain value parsers) or leaves to a case written by hand ("custom"). Every longhand that a page can set must be seen
// by all of them: a longhand whose row says "custom" and has no hand-written case fails here instead of going unnoticed.

namespace TestHtmlUIPropertyTable {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

// Values that between them set every longhand to something other than its initial value (a longhand takes the first that does).
static const char *const VALUES[] = {
	"2px",
	"0.5",
	"7",
	"red",
	"auto",
	"bold",
	"italic",
	"center",
	"flex",
	"hidden",
	"solid",
	"wrap",
	"underline",
	"absolute",
	"uppercase",
	"rtl",
	"pointer",
	"column",
	"inline-block",
	"pre",
	"1px solid red",
	"translate(10px)",
	"10px 20px",
	"stretch",
	"space-between",
	"contain",
	"round",
	"both",
	"smooth",
	"x",
	"none",
	"10%",
	"1fr",
	"1 / 2",
	"url(a.png)",
	"circle(50%)",
	"dark",
	"paused",
	"1s",
	"all",
	"paint",
	"min-content",
	"balance",
	"manual",
	"normal",
	"break-word",
	"sub",
	"thin",
	"1 2",
	"0 0 4px red",
	"border-box",
	"thick",
	"left",
	"right",
	"nowrap",
	"break-all",
	"bidi-override",
	"vertical-rl",
	"upright",
	"under",
	"filled",
	"inside",
	"collapse",
	"top",
	"fixed",
	"optimizeLegibility",
	"evenodd",
	"small-caps",
	"dashed",
	"ellipsis",
	"no-repeat",
	"fill",
	"preserve-3d",
	"pre-wrap",
	"preserve",
	"lining-nums",
	"ordinal",
	"jis78",
	"under left",
	"dotted",
	"-1",
	"1",
	"3px",
	"stretch",
	"baseline",
	"sticky",
	"grid",
	"inline",
	"table",
	"overlay",
	"scroll",
	"y",
	"block",
	"nearest",
	"forwards",
	"alternate",
	"infinite",
	"ease-in",
	"multiply",
	"luminance",
	"no-clip",
	"text",
	"ideographic",
	"nonzero",
	"crisp-edges",
	"optimizeSpeed",
	"geometricPrecision",
	"bottom",
	"middle",
	"capitalize",
	"full-width",
	"keep-all",
};

static String serialized(CssProp p_prop, const ComputedStyle &p_style) {
	return css_serialize_property(p_prop, p_style);
}

TEST_CASE("[HtmlUI][PropertyTable] every longhand a page can set is copied, compared and serialised") {
	Page base("<div id=a></div>", "", false);
	const ComputedStyle &initial = base.style("a");
	int checked = 0;
	String unset_names;
	int unset = 0;
	for (int i = 0; i < CSS_PROP_LONGHAND_COUNT; i++) {
		const CssProp prop = (CssProp)i;
		if (css_logical_to_physical(prop, false, 0) != prop) {
			continue; // (a logical longhand is made physical before anything reads or copies it)
		}
		const String name = css_property_info(prop).name;
		const String before = serialized(prop, initial);
		bool found = false;
		for (const char *value : VALUES) {
			Page page("<div id=a></div>", vformat("#a { %s: %s }", name, value), false);
			const ComputedStyle &style = page.style("a");
			if (serialized(prop, style) == before) {
				continue;
			}
			found = true;
			checked++;
			// compared: the change is a change for css_diff_styles()
			CHECK_MESSAGE(css_diff_styles(style, initial) != 0, name, ": ", value, " is not a change for css_diff_styles()");
			// copied: another style that is given this one's value shows it
			ComputedStyle copy = initial;
			css_copy_property(prop, style, copy);
			CHECK_MESSAGE(serialized(prop, copy) == serialized(prop, style), name, ": ", value, " is copied as ", serialized(prop, copy), ", not ", serialized(prop, style));
			break;
		}
		unset += found ? 0 : 1;
		unset_names += found ? String() : name + " ";
	}
	// A longhand none of the values changes is not a hole in the code: the list above is short. Many of them would be.
	CHECK_MESSAGE(unset < 60, unset, " longhands were not set by any of the values: ", unset_names);
	CHECK_MESSAGE(checked > 260, checked, " longhands checked");
}

} // namespace TestHtmlUIPropertyTable
