/**************************************************************************/
/*  test_html_ui_layout_model.h                                           */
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

#include "../editor/layout_model.h"

#include "tests/test_macros.h"

// The Layout pane's pure half (task 282): the grid and flex overlays' geometry, read from what the page reports, and what a typed value
// in the box model diagram becomes as a declaration.

namespace TestHtmlUILayoutModel {

using namespace HtmlUI;

static String joined(const Vector<String> &p_names) {
	String s;
	for (const String &n : p_names) {
		s += (s.is_empty() ? "" : ",") + n;
	}
	return s;
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] used track lists give sizes and line names") {
	const LayoutTracks t = LayoutModel::parse_tracks("[full-start] 120px [main-start sidebar] 312.5px [main-end] 80px [full-end]");
	REQUIRE(t.valid);
	REQUIRE(t.sizes.size() == 3);
	CHECK(t.sizes[0] == doctest::Approx(120));
	CHECK(t.sizes[1] == doctest::Approx(312.5));
	REQUIRE(t.names.size() == 4);
	CHECK(joined(t.names[0]) == "full-start");
	CHECK(joined(t.names[1]) == "main-start,sidebar");
	CHECK(joined(t.names[2]) == "main-end");
	CHECK(joined(t.names[3]) == "full-end");

	const LayoutTracks plain = LayoutModel::parse_tracks("50px 30.2031px 40px");
	REQUIRE(plain.sizes.size() == 3);
	CHECK(plain.names.size() == 4);
	CHECK(joined(plain.names[2]).is_empty());

	CHECK_FALSE(LayoutModel::parse_tracks("none").valid);
	CHECK_FALSE(LayoutModel::parse_tracks("").valid);
	CHECK_FALSE(LayoutModel::parse_tracks("[broken 10px").valid);
	const LayoutTracks sub = LayoutModel::parse_tracks("subgrid [a] [b]");
	CHECK(sub.valid);
	CHECK(sub.subgrid);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] grid-template-areas gives each name its lines") {
	const Vector<LayoutGridArea> areas = LayoutModel::parse_areas("\"head head head\" \"nav main side\" \"nav . side\" \"foot foot foot\"");
	REQUIRE(areas.size() == 5);
	CHECK(areas[0].name == "head");
	CHECK(areas[0].column_start == 1);
	CHECK(areas[0].column_end == 4);
	CHECK(areas[0].row_start == 1);
	CHECK(areas[0].row_end == 2);
	CHECK(areas[1].name == "nav");
	CHECK(areas[1].row_start == 2);
	CHECK(areas[1].row_end == 4); // Two rows tall.
	CHECK(areas[2].name == "main");
	CHECK(areas[2].column_start == 2);
	CHECK(areas[2].column_end == 3);
	CHECK(LayoutModel::parse_areas("none").is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a grid's lines sit at the track edges, with a gap between two") {
	// The page of the harness: 120px 312px 80px columns with a 14px gap, 50px 30px 40px rows with a 10px gap, content box at (35, 35).
	const LayoutGridGeometry g = LayoutModel::grid_geometry(Rect2(35, 35, 540, 140), "[full-start] 120px [main-start] 312px [main-end] 80px [full-end]", "50px 30px 40px", "\"head head head\" \"nav main side\" \"foot foot foot\"", 14, 10);
	REQUIRE(g.valid);
	REQUIRE(g.columns.size() == 3);
	CHECK(g.columns[0].start == doctest::Approx(35));
	CHECK(g.columns[0].end == doctest::Approx(155));
	CHECK(g.columns[1].start == doctest::Approx(169)); // 155 + the 14px gap.
	CHECK(g.columns[2].end == doctest::Approx(35 + 120 + 14 + 312 + 14 + 80));
	CHECK(g.rows[1].start == doctest::Approx(95));
	REQUIRE(g.column_lines.size() == 4);
	CHECK(g.column_lines[1].before == doctest::Approx(155));
	CHECK(g.column_lines[1].after == doctest::Approx(169));
	CHECK(g.column_lines[0].number == 1);
	CHECK(g.column_lines[0].negative == -4);
	CHECK(g.column_lines[3].number == 4);
	CHECK(g.column_lines[3].negative == -1);
	// The names of the template, and those the areas imply.
	CHECK(g.column_lines[1].names.has("main-start"));
	CHECK(g.column_lines[1].names.has("nav-end"));
	CHECK(g.column_lines[0].names.has("full-start"));
	CHECK(g.column_lines[0].names.has("head-start"));
	CHECK(g.row_lines[3].names.has("foot-end"));
	// Two gutters between the columns, two between the rows.
	CHECK(g.gaps.size() == 4);
	REQUIRE(g.areas.size() == 5);
	for (const LayoutGridAreaRect &a : g.areas) {
		if (a.name == "main") {
			CHECK(a.rect.position.x == doctest::Approx(169));
			CHECK(a.rect.size.x == doctest::Approx(312));
			CHECK(a.rect.position.y == doctest::Approx(95));
			CHECK(a.rect.size.y == doctest::Approx(30));
		}
	}
	// Labels: numbers, names (a line with none shows its number), or nothing.
	CHECK(LayoutModel::line_label(g.column_lines[1], 1, false) == "2");
	CHECK(LayoutModel::line_label(g.column_lines[1], 1, true) == "-3");
	CHECK(LayoutModel::line_label(g.column_lines[1], 2, false).contains("main-start"));
	CHECK(LayoutModel::line_label(g.row_lines[1], 0, false).is_empty());
	CHECK(LayoutModel::line_label(g.row_lines[2], 2, false).contains("foot-start"));
	// A line with no name shows its number in the names mode, so it can be told apart.
	const LayoutGridGeometry plain = LayoutModel::grid_geometry(Rect2(0, 0, 100, 100), "50px 50px", "40px 40px", "none", 0, 0);
	CHECK(LayoutModel::line_label(plain.row_lines[1], 2, false) == "2");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a grid whose tracks are centred starts them past the content edge") {
	const LayoutGridGeometry g = LayoutModel::grid_geometry(Rect2(0, 0, 400, 100), "100px 100px", "50px", "none", 0, 0, "center", "end");
	REQUIRE(g.valid);
	CHECK(g.columns[0].start == doctest::Approx(100)); // (400 - 200) / 2.
	CHECK(g.rows[0].start == doctest::Approx(50)); // 100 - 50.
	CHECK(g.gaps.is_empty());
	CHECK(g.areas.is_empty());
	CHECK_FALSE(LayoutModel::grid_geometry(Rect2(0, 0, 10, 10), "none", "none", "none", 0, 0).valid);
}

static LayoutFlexItem item(float p_x, float p_y, float p_w, float p_h) {
	LayoutFlexItem i;
	i.border = Rect2(p_x, p_y, p_w, p_h);
	return i;
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a flex row marks the gaps between items, and the free space around centred ones") {
	Vector<LayoutFlexItem> items;
	items.push_back(item(10, 10, 40, 30));
	items.push_back(item(62, 10, 100, 30)); // 12px gap.
	items.push_back(item(174, 10, 50, 30));
	const LayoutFlexGeometry start = LayoutModel::flex_geometry(Rect2(0, 0, 300, 60), "row", "nowrap", "flex-start", items);
	REQUIRE(start.valid);
	CHECK_FALSE(start.column);
	CHECK(start.items.size() == 3);
	REQUIRE(start.lines.size() == 1);
	CHECK(start.lines[0].size.y == doctest::Approx(60)); // A single line is as tall as the container.
	// Between the items only: 10px free at the start is not shared out by flex-start.
	REQUIRE(start.spaces.size() == 2);
	CHECK(start.spaces[0].position.x == doctest::Approx(50));
	CHECK(start.spaces[0].size.x == doctest::Approx(12));
	CHECK(start.separators.is_empty());

	const LayoutFlexGeometry centred = LayoutModel::flex_geometry(Rect2(0, 0, 300, 60), "row", "nowrap", "center", items);
	CHECK(centred.spaces.size() == 4); // And before and after.
	const LayoutFlexGeometry end = LayoutModel::flex_geometry(Rect2(0, 0, 300, 60), "row", "nowrap", "flex-end", items);
	CHECK(end.spaces.size() == 3); // Before only.
	// Reversed, flex-end puts the items at the start of the box, so the free space is after them.
	const LayoutFlexGeometry reversed = LayoutModel::flex_geometry(Rect2(0, 0, 300, 60), "row-reverse", "nowrap", "flex-end", items);
	REQUIRE(reversed.spaces.size() == 3);
	CHECK(reversed.spaces[2].position.x == doctest::Approx(224));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a wrapping flex container has a line per row, the space between them marked") {
	Vector<LayoutFlexItem> items;
	items.push_back(item(0, 0, 90, 30));
	items.push_back(item(98, 0, 90, 30));
	items.push_back(item(0, 38, 90, 30)); // Wrapped, with an 8px gap.
	items.push_back(item(98, 38, 90, 30));
	const LayoutFlexGeometry g = LayoutModel::flex_geometry(Rect2(0, 0, 300, 68), "row", "wrap", "normal", items);
	REQUIRE(g.lines.size() == 2);
	CHECK(g.lines[1].position.y == doctest::Approx(38));
	CHECK(g.lines[0].size.y == doctest::Approx(30));
	REQUIRE(g.separators.size() == 1);
	CHECK(g.separators[0].position.y == doctest::Approx(34)); // Middle of the gap.
	bool row_gap = false;
	for (const Rect2 &r : g.spaces) {
		row_gap = row_gap || (Math::abs(r.position.y - 30) < 0.01 && Math::abs(r.size.y - 8) < 0.01 && Math::abs(r.size.x - 300) < 0.01);
	}
	CHECK(row_gap);

	// A column: the axes swap.
	Vector<LayoutFlexItem> column;
	column.push_back(item(0, 0, 50, 20));
	column.push_back(item(0, 30, 50, 20));
	const LayoutFlexGeometry c = LayoutModel::flex_geometry(Rect2(0, 0, 80, 100), "column", "nowrap", "normal", column);
	CHECK(c.column);
	REQUIRE(c.spaces.size() == 1);
	CHECK(c.spaces[0].position.y == doctest::Approx(20));
	CHECK(c.spaces[0].size.y == doctest::Approx(10));
	CHECK(c.spaces[0].size.x == doctest::Approx(80));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] box model fields become declarations") {
	LayoutBoxContext ctx;
	LayoutBoxEdit e = LayoutModel::box_edit("margin-top", "12", ctx);
	REQUIRE(e.ok);
	REQUIRE(e.properties.size() == 1);
	CHECK(e.properties[0].name == "margin-top");
	CHECK(e.properties[0].value == "12px");
	CHECK(LayoutModel::box_edit("padding-left", "0", ctx).properties[0].value == "0");
	CHECK(LayoutModel::box_edit("margin-left", "-4.5", ctx).properties[0].value == "-4.5px");
	CHECK(LayoutModel::box_edit("margin-left", "auto", ctx).properties[0].value == "auto");
	CHECK(LayoutModel::box_edit("padding-top", "2em", ctx).properties[0].value == "2em");
	CHECK(LayoutModel::box_edit("width", "50%", ctx).properties[0].value == "50%");
	CHECK(LayoutModel::box_edit("width", "calc(100% - 20px)", ctx).properties[0].value == "calc(100% - 20px)");
	// A dash, or nothing, takes the declaration away.
	e = LayoutModel::box_edit("margin-top", "-", ctx);
	REQUIRE(e.ok);
	CHECK(e.properties[0].value.is_empty());
	CHECK(LayoutModel::box_edit("margin-top", "  ", ctx).properties[0].value.is_empty());
	// What cannot be a value is an error, and writes nothing.
	CHECK_FALSE(LayoutModel::box_edit("padding-top", "-3", ctx).ok);
	CHECK_FALSE(LayoutModel::box_edit("padding-top", "auto", ctx).ok);
	CHECK_FALSE(LayoutModel::box_edit("margin-top", "banana", ctx).ok);
	CHECK_FALSE(LayoutModel::box_edit("margin-top", "10qq", ctx).ok);
	CHECK_FALSE(LayoutModel::box_edit("margin-top", "calc(1px", ctx).ok);
	CHECK_FALSE(LayoutModel::box_edit("color", "1", ctx).ok);
	CHECK(LayoutModel::box_edit("margin-top", "banana", ctx).properties.is_empty());
	CHECK_FALSE(LayoutModel::box_edit("margin-top", "banana", ctx).error.is_empty());

	// Content size of a border-box element: the padding and border come in.
	ctx.border_box_sizing = true;
	ctx.padding[1] = 10;
	ctx.padding[3] = 10;
	ctx.border[1] = 2;
	ctx.border[3] = 2;
	ctx.padding[0] = 5;
	CHECK(LayoutModel::box_edit("width", "100", ctx).properties[0].value == "124px");
	CHECK(LayoutModel::box_edit("height", "40", ctx).properties[0].value == "45px");
	ctx.border_box_sizing = false;
	CHECK(LayoutModel::box_edit("width", "100", ctx).properties[0].value == "100px");

	// A border width on an element with no border style gets one, or it would not show.
	e = LayoutModel::box_edit("border-top-width", "3", ctx);
	REQUIRE(e.properties.size() == 2);
	CHECK(e.properties[1].name == "border-top-style");
	CHECK(e.properties[1].value == "solid");
	ctx.border_style[0] = "dashed";
	CHECK(LayoutModel::box_edit("border-top-width", "3", ctx).properties.size() == 1);
	ctx.border_style[0] = "none";
	CHECK(LayoutModel::box_edit("border-top-width", "0", ctx).properties.size() == 1);
	CHECK(LayoutModel::box_edit("border-top-width", "thick", ctx).properties[0].value == "thick");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a grid shares its free space out for space-between, space-around and space-evenly") {
	// Three 60px columns in 300px: 120px free.
	const LayoutGridGeometry between = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "60px 60px 60px", "50px", "none", 0, 0, "space-between");
	REQUIRE(between.columns.size() == 3);
	CHECK(between.columns[0].start == doctest::Approx(0));
	CHECK(between.columns[1].start == doctest::Approx(120)); // 60 + 60 of free space.
	CHECK(between.columns[2].end == doctest::Approx(300));
	CHECK(between.gaps.size() == 2);
	CHECK(between.gaps[0].size.x == doctest::Approx(60));
	const LayoutGridGeometry around = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "60px 60px 60px", "50px", "none", 0, 0, "space-around");
	CHECK(around.columns[0].start == doctest::Approx(20)); // 40 per track, half either side.
	CHECK(around.columns[1].start == doctest::Approx(120));
	const LayoutGridGeometry evenly = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "60px 60px 60px", "50px", "none", 0, 0, "space-evenly");
	CHECK(evenly.columns[0].start == doctest::Approx(30)); // 120 / 4.
	CHECK(evenly.columns[1].start == doctest::Approx(120));
	// A gap adds to the shared space; one track has nothing to share between; no free space leaves it alone.
	const LayoutGridGeometry gap = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "60px 60px", "50px", "none", 20, 0, "space-between");
	CHECK(gap.columns[1].start == doctest::Approx(240));
	CHECK(LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "60px", "50px", "none", 0, 0, "space-between").columns[0].start == doctest::Approx(0));
	CHECK(LayoutModel::grid_geometry(Rect2(0, 0, 100, 50), "60px 60px", "50px", "none", 0, 0, "space-between").columns[1].start == doctest::Approx(60));
	// align-content does the same down the rows.
	const LayoutGridGeometry rows = LayoutModel::grid_geometry(Rect2(0, 0, 100, 300), "50px", "60px 60px 60px", "none", 0, 0, "normal", "space-between");
	CHECK(rows.rows[1].start == doctest::Approx(120));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a right-to-left grid runs its columns from the right, with line 1 and the areas mirrored") {
	const LayoutGridGeometry g = LayoutModel::grid_geometry(Rect2(100, 0, 300, 100), "[a] 50px [b] 100px [c]", "40px", "\"x y\"", 20, 0, "normal", "normal", true);
	REQUIRE(g.columns.size() == 2);
	CHECK(g.columns[0].start == doctest::Approx(350)); // The first track is the rightmost: 400 - 50.
	CHECK(g.columns[0].end == doctest::Approx(400));
	CHECK(g.columns[1].start == doctest::Approx(230)); // 350 - 20 gap - 100.
	CHECK(g.columns[1].end == doctest::Approx(330));
	CHECK(g.tracks.position.x == doctest::Approx(230));
	CHECK(g.tracks.get_end().x == doctest::Approx(400));
	REQUIRE(g.gaps.size() == 1);
	CHECK(g.gaps[0].position.x == doctest::Approx(330));
	CHECK(g.gaps[0].size.x == doctest::Approx(20));
	CHECK(g.column_lines[0].number == 1);
	CHECK(g.column_lines[0].before == doctest::Approx(400)); // Line 1 is at the right edge.
	CHECK(g.column_lines[1].names.has("a") == false);
	CHECK(g.column_lines[0].names.has("a"));
	for (const LayoutGridAreaRect &a : g.areas) {
		if (a.name == "x") {
			CHECK(a.rect.position.x == doctest::Approx(350));
		}
		if (a.name == "y") {
			CHECK(a.rect.position.x == doctest::Approx(230));
			CHECK(a.rect.size.x == doctest::Approx(100));
		}
	}
	// start is the right edge, end the left, and left and right are physical.
	const LayoutGridGeometry end = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "100px", "50px", "none", 0, 0, "end", "normal", true);
	CHECK(end.columns[0].start == doctest::Approx(0));
	const LayoutGridGeometry left = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "100px", "50px", "none", 0, 0, "left", "normal", true);
	CHECK(left.columns[0].start == doctest::Approx(0));
	const LayoutGridGeometry right = LayoutModel::grid_geometry(Rect2(0, 0, 300, 50), "100px", "50px", "none", 0, 0, "right", "normal", false);
	CHECK(right.columns[0].start == doctest::Approx(200));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] a track's label says what the template wrote when that is not the size it came to") {
	const Vector<float> used = { 120, 312, 80 };
	const Vector<String> plain = LayoutModel::track_labels("[a] 120px 312px [b] 80px", used);
	REQUIRE(plain.size() == 3);
	CHECK(plain[0] == "120px");
	CHECK(plain[1] == "312px");
	const Vector<String> fr = LayoutModel::track_labels("120px 1fr minmax(50px, 100px)", used);
	CHECK(fr[0] == "120px");
	CHECK(fr[1] == String::utf8("1fr·312px"));
	CHECK(fr[2] == String::utf8("minmax(50px, 100px)·80px"));
	const Vector<String> repeated = LayoutModel::track_labels("repeat(2, 60px 2fr) auto", { 60, 100, 60, 100, 30 });
	CHECK(repeated[1] == String::utf8("2fr·100px"));
	CHECK(repeated[3] == String::utf8("2fr·100px"));
	CHECK(repeated[4] == String::utf8("auto·30px"));
	// Auto repeats and a count that does not match give plain sizes.
	CHECK(LayoutModel::track_labels("repeat(auto-fill, 1fr)", used)[0] == "120px");
	CHECK(LayoutModel::track_labels("1fr 1fr", used)[1] == "312px");
	// The grid carries them, in template order whichever way it runs.
	const LayoutGridGeometry g = LayoutModel::grid_geometry(Rect2(0, 0, 600, 50), "120px 312px 80px", "50px", "none", 0, 0, "normal", "normal", true, "120px 1fr auto", "50px");
	CHECK(g.columns[1].label == String::utf8("1fr·312px"));
	CHECK(g.rows[0].label == "50px");
	CHECK(LayoutModel::grid_geometry(Rect2(0, 0, 600, 50), "120px", "50px", "none", 0, 0).columns[0].label.is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] flex items are found in `order`, and a right-to-left row keeps its free space on the right of its items") {
	// Document order A B C, with A and C on the second line and B on the first: only the order puts B first, so that A and C make
	// one line and B another. In document order A starts the line, B's top is inside it, and all three are one line.
	Vector<LayoutFlexItem> items;
	items.push_back(item(0, 38, 90, 30)); // A: order 1.
	items.push_back(item(0, 0, 90, 30)); // B: order 0.
	items.push_back(item(98, 38, 90, 30)); // C: order 2.
	items.write[0].order = 1;
	items.write[1].order = 0;
	items.write[2].order = 2;
	const LayoutFlexGeometry g = LayoutModel::flex_geometry(Rect2(0, 0, 300, 68), "row", "wrap", "normal", items);
	CHECK(g.lines.size() == 2);
	// RTL: flex-end is the left edge, so the free space of an end-justified row is on the right, after the items.
	Vector<LayoutFlexItem> at_left;
	at_left.push_back(item(110, 0, 100, 30));
	at_left.push_back(item(0, 0, 100, 30));
	const LayoutFlexGeometry rtl_end = LayoutModel::flex_geometry(Rect2(0, 0, 300, 30), "row", "nowrap", "flex-end", at_left, true);
	REQUIRE(rtl_end.spaces.size() == 2);
	CHECK(rtl_end.spaces[1].position.x == doctest::Approx(210));
	CHECK(rtl_end.spaces[1].size.x == doctest::Approx(90));
	// Start-justified in RTL: nothing is shared out.
	Vector<LayoutFlexItem> at_right;
	at_right.push_back(item(200, 0, 100, 30));
	at_right.push_back(item(90, 0, 100, 30));
	CHECK(LayoutModel::flex_geometry(Rect2(0, 0, 300, 30), "row", "nowrap", "flex-start", at_right, true).spaces.size() == 1);
	// left and right are physical in either direction: right leaves its free space on the left of the items.
	CHECK(LayoutModel::flex_geometry(Rect2(0, 0, 300, 30), "row", "nowrap", "right", at_right, true).spaces.size() == 2);
	CHECK(LayoutModel::flex_geometry(Rect2(0, 0, 300, 30), "row", "nowrap", "left", at_left, false).spaces.size() == 2);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][LayoutPane] an item that flexed away from its base size has an arrow from the base size to the used one") {
	Vector<LayoutFlexItem> items;
	items.push_back(item(0, 0, 150, 30)); // Base 100, grew to 150.
	items.push_back(item(150, 0, 50, 30)); // Base 80, shrank to 50.
	items.push_back(item(200, 0, 100, 30)); // Base 100, still 100: no arrow.
	items.push_back(item(300, 0, 40, 30)); // Content-sized: no arrow.
	items.write[0].base_main = 100;
	items.write[1].base_main = 80;
	items.write[2].base_main = 100;
	const LayoutFlexGeometry g = LayoutModel::flex_geometry(Rect2(0, 0, 400, 30), "row", "nowrap", "normal", items);
	REQUIRE(g.arrows.size() == 2);
	CHECK(g.arrows[0].grow);
	CHECK(g.arrows[0].from.x == doctest::Approx(100));
	CHECK(g.arrows[0].to.x == doctest::Approx(150));
	CHECK(g.arrows[0].from.y == doctest::Approx(15)); // Middle of the item across the main axis.
	CHECK_FALSE(g.arrows[1].grow);
	CHECK(g.arrows[1].from.x == doctest::Approx(230));
	CHECK(g.arrows[1].to.x == doctest::Approx(200));
	// Reversed, a row flexes from the right: the base size is measured from the item's right edge.
	Vector<LayoutFlexItem> reversed;
	reversed.push_back(item(250, 0, 150, 30));
	reversed.write[0].base_main = 100;
	const LayoutFlexGeometry r = LayoutModel::flex_geometry(Rect2(0, 0, 400, 30), "row-reverse", "nowrap", "normal", reversed);
	REQUIRE(r.arrows.size() == 1);
	CHECK(r.arrows[0].from.x == doctest::Approx(300));
	CHECK(r.arrows[0].to.x == doctest::Approx(250));
	// A column measures down.
	Vector<LayoutFlexItem> column;
	column.push_back(item(0, 0, 50, 90));
	column.write[0].base_main = 40;
	const LayoutFlexGeometry c = LayoutModel::flex_geometry(Rect2(0, 0, 50, 200), "column", "nowrap", "normal", column);
	REQUIRE(c.arrows.size() == 1);
	CHECK(c.arrows[0].from.y == doctest::Approx(40));
	CHECK(c.arrows[0].to.y == doctest::Approx(90));
	CHECK(c.arrows[0].from.x == doctest::Approx(25));
}

} // namespace TestHtmlUILayoutModel

#endif // TOOLS_ENABLED
