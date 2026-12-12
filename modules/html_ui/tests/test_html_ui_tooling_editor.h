/**************************************************************************/
/*  test_html_ui_tooling_editor.h                                         */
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

#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "scene/gui/tree.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_user_dir.h"

#include "modules/html_ui/editor/css_source_patcher.h"
#include "modules/html_ui/editor/html_source_patcher.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_tools.h"
#include "modules/html_ui/editor/keyframes_source.h"
#include "modules/html_ui/editor/visual_edit.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The editor side of the tooling: what a drag in the preview writes as CSS, the keyframes editor's text patches, and the
// panels driven through an HtmlUIEditor.

namespace TestHtmlUIToolingEditor {

using namespace HtmlUI;

static String props_text(const Vector<StyleProperty> &p_props) {
	String out;
	for (const StyleProperty &p : p_props) {
		out += (out.is_empty() ? "" : "; ") + p.name + ": " + p.value;
	}
	return out;
}

// ---- Move and resize as CSS ----

static VisualTarget absolute_target() {
	VisualTarget t;
	t.position = "absolute";
	t.border_rect = Rect2(110, 70, 100, 50); // the containing block starts at (100, 50)
	t.containing_box = Rect2(100, 50, 400, 300);
	t.left = "10px";
	t.top = "20px";
	return t;
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] moving an absolutely positioned element writes left and top") {
	VisualTarget t = absolute_target();
	VisualEditResult r = VisualEdit::drag(t, VH_MOVE, Vector2(15, -5), nullptr, 0);
	REQUIRE(r.ok);
	CHECK(props_text(r.properties) == "left: 25px; top: 15px");
	CHECK(r.rect == Rect2(125, 65, 100, 50));

	// Only the axis that moved is written.
	r = VisualEdit::drag(t, VH_MOVE, Vector2(0, 8), nullptr, 0);
	CHECK(props_text(r.properties) == "top: 28px");

	// A margin is not part of the offset: the border box sits margin px in from it.
	t.margin.left = 4;
	r = VisualEdit::drag(t, VH_MOVE, Vector2(10, 0), nullptr, 0);
	CHECK(props_text(r.properties) == "left: 16px");

	// An element placed from the right edge is moved by its right offset.
	VisualTarget right = absolute_target();
	right.left = "auto";
	right.right = "290px"; // 400 - 10 - 100
	r = VisualEdit::drag(right, VH_MOVE, Vector2(20, 0), nullptr, 0);
	CHECK(props_text(r.properties) == "right: 270px");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a drag lands on whole pixels unless it snapped") {
	VisualTarget t = absolute_target();
	VisualEditResult r = VisualEdit::drag(t, VH_MOVE, Vector2(7.4f, -2.6f), nullptr, 0);
	CHECK(props_text(r.properties) == "left: 17px; top: 17px");
	VisualSnap snap;
	snap.x.push_back(140.5f);
	r = VisualEdit::drag(t, VH_MOVE, Vector2(28.0f, 0), &snap, 6); // left edge 138 -> the line at 140.5
	CHECK(props_text(r.properties) == "left: 40.5px");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] moving an element in the flow or a relative one") {
	VisualTarget flow;
	flow.border_rect = Rect2(8, 8, 200, 30);
	VisualEditResult r = VisualEdit::drag(flow, VH_MOVE, Vector2(12, 4), nullptr, 0);
	CHECK(props_text(r.properties) == "transform: translate(12px, 4px)");
	// A second move adds to the translation the first made (a computed transform is a matrix).
	flow.transform = "matrix(1, 0, 0, 1, 12, 4)";
	flow.border_rect = Rect2(20, 12, 200, 30);
	r = VisualEdit::drag(flow, VH_MOVE, Vector2(-2, 6), nullptr, 0);
	CHECK(props_text(r.properties) == "transform: translate(10px, 10px)");
	// Another kind of transform is not rewritten.
	flow.transform = "matrix(0.8, 0, 0, 0.8, 0, 0)";
	r = VisualEdit::drag(flow, VH_MOVE, Vector2(5, 5), nullptr, 0);
	CHECK_FALSE(r.ok);
	CHECK(r.error.contains("transform"));

	VisualTarget rel;
	rel.position = "relative";
	rel.border_rect = Rect2(18, 8, 100, 40);
	rel.left = "10px";
	r = VisualEdit::drag(rel, VH_MOVE, Vector2(5, 3), nullptr, 0);
	CHECK(props_text(r.properties) == "left: 15px; top: 3px");
	rel.left = "10%";
	CHECK_FALSE(VisualEdit::drag(rel, VH_MOVE, Vector2(5, 3), nullptr, 0).ok);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] resizing writes width and height, and moves the offsets for a west or north handle") {
	VisualTarget t = absolute_target();
	t.padding = { 4, 4, 4, 4 };
	t.border = { 2, 2, 2, 2 };
	t.width = "88px";
	t.height = "38px";
	// Content-box sizing: the border box grows by 30, the width by 30 as well (the padding and border stay).
	VisualEditResult r = VisualEdit::drag(t, VH_E, Vector2(30, 0), nullptr, 0);
	REQUIRE(r.ok);
	CHECK(props_text(r.properties) == "width: 118px");
	CHECK(r.rect.size == Size2(130, 50));
	r = VisualEdit::drag(t, VH_SE, Vector2(10, 20), nullptr, 0);
	CHECK(props_text(r.properties) == "width: 98px; height: 58px");
	// border-box: the number is the border box's.
	t.border_box_sizing = true;
	r = VisualEdit::drag(t, VH_S, Vector2(0, 10), nullptr, 0);
	CHECK(props_text(r.properties) == "height: 60px");
	// West and north keep the opposite edge where it is: the offset and the size both change.
	r = VisualEdit::drag(t, VH_NW, Vector2(-10, -6), nullptr, 0);
	CHECK(props_text(r.properties) == "left: 0; top: 14px; width: 110px; height: 56px");
	CHECK(r.rect == Rect2(100, 64, 110, 56));
	// An element is never made smaller than a pixel.
	r = VisualEdit::drag(t, VH_E, Vector2(-500, 0), nullptr, 0);
	CHECK(r.rect.size.x == 1.0f);

	// In the flow only the far edges resize.
	VisualTarget flow;
	flow.border_rect = Rect2(8, 8, 200, 30);
	CHECK(VisualEdit::drag(flow, VH_E, Vector2(10, 0), nullptr, 0).ok);
	const VisualEditResult refused = VisualEdit::drag(flow, VH_W, Vector2(10, 0), nullptr, 0);
	CHECK_FALSE(refused.ok);
	CHECK(refused.error.contains("right and bottom"));

	// Insets on both sides and no width: the inset is what resizes.
	VisualTarget both = absolute_target();
	both.right = "290px";
	r = VisualEdit::drag(both, VH_E, Vector2(25, 0), nullptr, 0);
	CHECK(props_text(r.properties) == "right: 265px");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] snapping to siblings and the parent, with guides") {
	VisualTarget t = absolute_target();
	Vector<Rect2> siblings;
	siblings.push_back(Rect2(260, 70, 60, 30)); // left 260, centre 290, right 320; top 70, middle 85, bottom 100
	const VisualSnap snap = VisualEdit::snap_lines(siblings, Rect2(100, 50, 400, 300));

	// The element's left edge would land at 258: within 6px of the sibling's left edge, so it snaps to it.
	VisualEditResult r = VisualEdit::drag(t, VH_MOVE, Vector2(148, 0), &snap, 6);
	REQUIRE(r.ok);
	CHECK(r.rect.position.x == 260);
	CHECK(props_text(r.properties) == "left: 160px");
	REQUIRE(r.guides_x.size() == 1);
	CHECK(r.guides_x[0] == 260);

	// Further away than the threshold it does not.
	r = VisualEdit::drag(t, VH_MOVE, Vector2(60, 0), &snap, 6);
	CHECK(r.rect.position.x == 170);
	CHECK(r.guides_x.is_empty());

	// The centre snaps too: the element's centre (x + 50) to the sibling's centre at 290.
	r = VisualEdit::drag(t, VH_MOVE, Vector2(132, 0), &snap, 6);
	CHECK(r.rect.position.x + 50 == 290);

	// Vertically to the parent's bottom edge (350): the element's bottom would be at 346.
	r = VisualEdit::drag(t, VH_MOVE, Vector2(0, 226), &snap, 6);
	CHECK(r.rect.get_end().y == 350);
	REQUIRE(r.guides_y.size() == 1);
	CHECK(r.guides_y[0] == 350);

	// A resize snaps the edge that moves.
	r = VisualEdit::drag(t, VH_E, Vector2(48, 0), &snap, 6); // right edge 258 -> the sibling's left edge, 260
	CHECK(r.rect.get_end().x == 260);
	// Without snap lines nothing moves by itself.
	CHECK(VisualEdit::drag(t, VH_MOVE, Vector2(148, 0), nullptr, 6).rect.position.x == 258);
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] number formatting for px values") {
	CHECK(VisualEdit::format_px(12) == "12px");
	CHECK(VisualEdit::format_px(12.5f) == "12.5px");
	CHECK(VisualEdit::format_px(0) == "0");
	CHECK(VisualEdit::format_px(-3.25f) == "-3.25px");
	CHECK(VisualEdit::format_px(7.004f) == "7px");
	float v = 0;
	CHECK(VisualEdit::parse_px("12.5px", v));
	CHECK(v == 12.5f);
	CHECK(VisualEdit::parse_px("0", v));
	CHECK_FALSE(VisualEdit::parse_px("auto", v));
	CHECK_FALSE(VisualEdit::parse_px("50%", v));
	CHECK_FALSE(VisualEdit::parse_px("2em", v));
}

// ---- Writing it ----

TEST_CASE("[HtmlUI][Tooling][EditorTools] a style attribute is patched in one edit and the rest of the file is untouched") {
	const String html = "<body>\n\t<div id=\"a\" class=\"x\" style=\"position: absolute; left: 10px; top: 20px\">hi</div>\n\t<p id=\"b\">text</p>\n</body>\n";
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	Vector<int> els;
	tree.get_elements(els);
	int a = -1, b = -1;
	for (int n : els) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == "a") {
			a = n;
		}
		if (id && id->value == "b") {
			b = n;
		}
	}
	REQUIRE(a > 0);
	Vector<StyleProperty> props;
	props.push_back({ "left", "35px" });
	props.push_back({ "top", "30px" });
	String err;
	Vector<SourceEdit> edits = StyleWriter::inline_edits(html, tree, a, props, &err);
	CHECK(err.is_empty());
	CHECK(edits.size() == 1);
	CHECK(SourceText::apply_edits(html, edits) == "<body>\n\t<div id=\"a\" class=\"x\" style=\"position: absolute; left: 35px; top: 30px\">hi</div>\n\t<p id=\"b\">text</p>\n</body>\n");

	// An element with no style attribute gets one; a property that goes back to nothing takes its declaration away.
	props.clear();
	props.push_back({ "width", "120px" });
	edits = StyleWriter::inline_edits(html, tree, b, props, &err);
	CHECK(SourceText::apply_edits(html, edits) == "<body>\n\t<div id=\"a\" class=\"x\" style=\"position: absolute; left: 10px; top: 20px\">hi</div>\n\t<p id=\"b\" style=\"width: 120px;\">text</p>\n</body>\n");
	props.clear();
	props.push_back({ "left", "" });
	props.push_back({ "top", "" });
	edits = StyleWriter::inline_edits(html, tree, a, props, &err);
	const String removed = SourceText::apply_edits(html, edits);
	CHECK(removed.contains("position: absolute"));
	CHECK_FALSE(removed.contains("left"));
	CHECK_FALSE(removed.contains("top: 20px"));
	// Setting what is already there is no edit at all.
	props.clear();
	props.push_back({ "left", "10px" });
	CHECK(StyleWriter::inline_edits(html, tree, a, props, &err).is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a rule is patched where it is, adding what it lacks") {
	const String css = "/* box */\n#box {\n\tposition: absolute;\n\tleft: 10px;\n}\n\n.other { color: red; }\n";
	Vector<StyleProperty> props;
	props.push_back({ "left", "35px" });
	props.push_back({ "top", "30px" });
	String out, err;
	REQUIRE(StyleWriter::rule_text(css, "#box", -1, props, out, &err));
	CHECK(out == "/* box */\n#box {\n\tposition: absolute;\n\tleft: 35px;\n\ttop: 30px;\n}\n\n.other { color: red; }\n");
	CHECK_FALSE(StyleWriter::rule_text(css, "#missing", -1, props, out, &err));
	CHECK(err.contains("#missing"));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a drag read off the preview is written back and the preview agrees") {
	const String html = "<body style=\"margin:0\"><div id=\"p\" style=\"position:relative;left:50px;top:30px;width:300px;height:200px\">"
						"<div id=\"a\" style=\"position:absolute;left:10px;top:20px;width:80px;height:40px;padding:4px;border:2px solid #000\"></div>"
						"<div id=\"b\" style=\"position:absolute;left:150px;top:100px;width:60px;height:30px\"></div></div></body>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(600, 400));
	view->load_html_string(html);
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");

	VisualTarget t;
	REQUIRE(VisualEdit::read_target(view, a, t));
	CHECK(t.position == "absolute");
	CHECK(t.border_rect == Rect2(60, 50, 92, 52)); // 80 + 2 x 4 + 2 x 2 wide: the parent is at (50, 30), the offsets add 10 and 20
	CHECK(t.containing_box.position == Point2(50, 30)); // the parent's padding box
	CHECK(t.left == "10px");
	const VisualSnap snap = VisualEdit::read_snap(view, a);

	// Drag it 138 right and 78 down: b is at 150, 100 (parent space), so its left edge (10 + 138 = 148) and top (20 + 78 = 98)
	// are within reach and snap to b's edges.
	const VisualEditResult r = VisualEdit::drag(t, VH_MOVE, Vector2(138, 78), &snap, 6);
	REQUIRE(r.ok);
	CHECK(props_text(r.properties) == "left: 150px; top: 100px");

	// Written into the source, the page puts a where the drag left it.
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	Vector<int> els;
	tree.get_elements(els);
	int node = -1;
	for (int n : els) {
		const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
		if (id && id->value == "a") {
			node = n;
		}
	}
	REQUIRE(node > 0);
	String err;
	const Vector<SourceEdit> edits = StyleWriter::inline_edits(html, tree, node, r.properties, &err);
	const String patched = SourceText::apply_edits(html, edits);
	CHECK(patched.contains("left:150px"));
	CHECK(patched.contains("top:100px"));
	view->load_html_string(patched);
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect() == Rect2(200, 130, 92, 52));
	memdelete(view);
}

// ---- Keyframes ----

static const char *KEYFRAMES_CSS = "@keyframes pulse {\n\tfrom { opacity: 0; }\n\t50% { opacity: 1; transform: scale(1.1); }\n\tto { opacity: 0; }\n}\n.x { animation: pulse 1s; }\n";

static KeyframesRule scan_one(const String &p_css) {
	Vector<KeyframesRule> rules;
	KeyframesSource::scan(p_css, rules);
	REQUIRE(rules.size() == 1);
	return rules[0];
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] keyframes are listed with their offsets, values and place in the file") {
	Vector<KeyframesRule> rules;
	KeyframesSource::scan(String("a { color: red; }\n") + KEYFRAMES_CSS + "@keyframes other { 0%, 100% { left: 0; } 50% { left: 10px; } }", rules);
	REQUIRE(rules.size() == 2);
	CHECK(rules[0].name == "pulse");
	CHECK(rules[0].line == 2);
	REQUIRE(rules[0].blocks.size() == 3);
	CHECK(rules[0].blocks[0].offsets == Vector<float>({ 0.0f }));
	CHECK(rules[0].blocks[1].offsets == Vector<float>({ 0.5f }));
	CHECK(rules[0].blocks[2].offsets == Vector<float>({ 1.0f }));
	REQUIRE(rules[0].blocks[1].declarations.size() == 2);
	CHECK(rules[0].blocks[1].declarations[1].name == "transform");
	CHECK(rules[0].blocks[1].declarations[1].value == "scale(1.1)");
	CHECK(rules[1].name == "other");
	REQUIRE(rules[1].blocks.size() == 2);
	CHECK(rules[1].blocks[0].offsets.size() == 2);
	CHECK(rules[1].blocks[0].offset_spans.size() == 2);
	CHECK(KeyframesSource::format_percent(0.333f) == "33.3%");
	CHECK(KeyframesSource::format_percent(0.5f) == "50%");
	CHECK(KeyframesSource::format_percent(0) == "0%");
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] moving a keyframe changes only its selector") {
	const String css = KEYFRAMES_CSS;
	KeyframesRule rule = scan_one(css);
	String err;
	Vector<SourceEdit> edits = KeyframesSource::set_offset(css, rule, 1, 0, 0.6f, &err);
	CHECK(err.is_empty());
	CHECK(SourceText::apply_edits(css, edits) == css.replace("50% {", "60% {"));
	// A keyframe that is part of a list moves on its own.
	const String list_css = "@keyframes k { 0%, 100% { left: 0; } 50% { left: 10px; } }";
	rule = scan_one(list_css);
	edits = KeyframesSource::set_offset(list_css, rule, 0, 1, 0.9f, &err);
	CHECK(SourceText::apply_edits(list_css, edits) == "@keyframes k { 0%, 90% { left: 0; } 50% { left: 10px; } }");
	// "from" becomes a number once it moves.
	edits = KeyframesSource::set_offset(css, scan_one(css), 0, 0, 0.1f, &err);
	CHECK(SourceText::apply_edits(css, edits) == css.replace("from {", "10% {"));
	// And the result reads back.
	const KeyframesRule after = scan_one(SourceText::apply_edits(css, KeyframesSource::set_offset(css, scan_one(css), 1, 0, 0.6f)));
	CHECK(after.blocks[1].offsets == Vector<float>({ 0.6f }));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] a keyframe's values are edited, added and removed in place") {
	const String css = KEYFRAMES_CSS;
	KeyframesRule rule = scan_one(css);
	String err;
	Vector<SourceEdit> edits = KeyframesSource::set_declaration(css, rule, 1, "opacity", "0.8", &err);
	CHECK(err.is_empty());
	CHECK(SourceText::apply_edits(css, edits) == css.replace("opacity: 1;", "opacity: 0.8;"));
	// A property the keyframe lacks is added after the last one.
	edits = KeyframesSource::set_declaration(css, rule, 0, "transform", "scale(0.9)", &err);
	const String added = SourceText::apply_edits(css, edits);
	CHECK(added.contains("from { opacity: 0; transform: scale(0.9); }"));
	CHECK(scan_one(added).blocks[0].declarations.size() == 2);
	// An empty value takes it away.
	edits = KeyframesSource::set_declaration(css, rule, 1, "transform", "", &err);
	CHECK(SourceText::apply_edits(css, edits) == css.replace(" transform: scale(1.1);", ""));
	// The rule after the animation is not touched by any of it.
	CHECK(SourceText::apply_edits(css, edits).ends_with(".x { animation: pulse 1s; }\n"));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools] adding and removing keyframes keeps the file's layout") {
	String css = KEYFRAMES_CSS;
	KeyframesRule rule = scan_one(css);
	String err;
	Vector<StyleProperty> decls;
	decls.push_back({ "opacity", "0.5" });
	Vector<SourceEdit> edits = KeyframesSource::add_block(css, rule, 0.25f, decls, &err);
	CHECK(err.is_empty());
	String added = SourceText::apply_edits(css, edits);
	CHECK(added == "@keyframes pulse {\n\tfrom { opacity: 0; }\n\t25% { opacity: 0.5; }\n\t50% { opacity: 1; transform: scale(1.1); }\n\tto { opacity: 0; }\n}\n.x { animation: pulse 1s; }\n");
	// After the last one when it is the latest.
	css = "@keyframes k {\n\t0% {\n\t\tleft: 0;\n\t}\n\t50% {\n\t\tleft: 5px;\n\t}\n}\n";
	rule = scan_one(css);
	edits = KeyframesSource::add_block(css, rule, 1.0f, { { "left", "9px" } }, &err);
	CHECK(SourceText::apply_edits(css, edits) == "@keyframes k {\n\t0% {\n\t\tleft: 0;\n\t}\n\t50% {\n\t\tleft: 5px;\n\t}\n\t100% {\n\t\tleft: 9px;\n\t}\n}\n");

	// Removing one takes its lines; the last keyframe cannot be removed.
	css = KEYFRAMES_CSS;
	edits = KeyframesSource::remove_block(css, scan_one(css), 1, &err);
	CHECK(SourceText::apply_edits(css, edits) == "@keyframes pulse {\n\tfrom { opacity: 0; }\n\tto { opacity: 0; }\n}\n.x { animation: pulse 1s; }\n");
	const String single = "@keyframes one { from { left: 0; } }";
	CHECK(KeyframesSource::remove_block(single, scan_one(single), 0, &err).is_empty());
	CHECK(err.contains("at least one"));
	// A one line animation stays on its line.
	const String inline_css = "@keyframes z { from { a: 1 } to { a: 2 } }";
	edits = KeyframesSource::add_block(inline_css, scan_one(inline_css), 0.5f, { { "left", "3px" } }, &err);
	CHECK(SourceText::apply_edits(inline_css, edits) == "@keyframes z { from { a: 1 } 50% { left: 3px; } to { a: 2 } }");
}

// ---- The panels, through the editor ----

static const char *PAGE_HTML = "<html><head><style>\n#box { position: absolute; left: 10px; top: 20px; width: 100px; height: 50px; background: red; }\n"
							   "#other { position: absolute; left: 300px; top: 200px; width: 40px; height: 40px; colour: blue; }\n"
							   "@keyframes pulse {\n\tfrom { opacity: 0; }\n\tto { opacity: 1; }\n}\n</style></head>\n<body><div id=\"box\"></div><div id=\"other\"></div></body></html>\n";

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] dragging in the preview writes CSS, the animations tab edits keyframes, the warnings tab lists the lint") {
	const String file = "user://html_ui_tooling_test.html";
	TestHtmlUIUserDir::ensure();
	{
		Ref<FileAccess> f = FileAccess::open(file, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(PAGE_HTML);
	}
	if (!ClassDB::class_exists("HtmlView")) {
		return; // No preview in this build: nothing here can be driven.
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(file, true);
	editor->edit_document(doc);
	HtmlUIEditorTools *tools = editor->get_tools();
	REQUIRE(tools != nullptr);

	// Warnings: the unknown property in #other, with its file and line.
	Array warnings = tools->get_warnings();
	REQUIRE(warnings.size() == 1);
	Dictionary w = warnings[0];
	CHECK(String(w["property"]) == "colour");
	CHECK(int(w["line"]) == 3);
	CHECK(String(w["file"]) == file);
	CHECK(tools->get_warnings_tree()->get_root()->get_child_count() == 1);

	// Visual editing: select #box, drag it 25 right and 10 down. The preview is 1280 x 720, scale 1 at this size.
	REQUIRE(tools->select_element_by_id("box"));
	tools->set_visual_editing(true);
	tools->set_snap(false);
	HtmlUIVisualOverlay *overlay = tools->get_visual_overlay();
	CHECK(overlay->is_editing());
	CHECK(overlay->test_handle_at(Point2(60, 45)) == VH_MOVE);
	CHECK(overlay->test_handle_at(Point2(110, 70)) == VH_SE); // the corner handle
	CHECK(overlay->test_handle_at(Point2(600, 600)) == VH_NONE);
	overlay->test_press(Point2(60, 45));
	overlay->test_motion(Point2(70, 50));
	CHECK(overlay->is_dragging());
	overlay->test_motion(Point2(85, 55));
	overlay->test_release(Point2(85, 55));
	CHECK_FALSE(overlay->is_dragging());
	String text = FileAccess::get_file_as_string(file);
	CHECK(text.contains("<div id=\"box\" style=\"left: 35px; top: 30px;\">"));
	// Everything else in the file is as it was.
	CHECK(text.replace(" style=\"left: 35px; top: 30px;\"", "") == String(PAGE_HTML));

	// To the rule that styles the element instead.
	tools->set_write_to_rule(true);
	overlay->test_press(Point2(135, 80)); // the corner of the box, now at 35, 30
	overlay->test_motion(Point2(140, 85));
	overlay->test_motion(Point2(145, 90));
	overlay->test_release(Point2(145, 90));
	text = FileAccess::get_file_as_string(file);
	CHECK(text.contains("#box {"));
	CHECK(text.contains("width: 110px"));
	CHECK(text.contains("height: 60px"));

	// Animations: the one @keyframes is listed; move its last keyframe to 80%, add one, change a value.
	HtmlUIKeyframesPanel *panel = tools->get_keyframes_panel();
	REQUIRE(panel->get_entry_count() == 1);
	CHECK(panel->get_entry_name(0) == "pulse");
	CHECK(panel->get_timeline()->get_marker_count() == 2);
	panel->test_move_offset(1, 0, 0.8f);
	text = FileAccess::get_file_as_string(file);
	CHECK(text.contains("\t80% { opacity: 1; }"));
	panel->select_entry(0);
	panel->test_add_block(0.4f);
	text = FileAccess::get_file_as_string(file);
	CHECK(text.contains("\t40% { opacity: 0; }\n\t80% { opacity: 1; }"));
	panel->test_set_value(1, "opacity", "0.3");
	CHECK(FileAccess::get_file_as_string(file).contains("\t40% { opacity: 0.3; }"));
	CHECK(panel->get_timeline()->get_marker_count() == 3);

	editor->clear_document();
	memdelete(editor);
}

} // namespace TestHtmlUIToolingEditor

#endif // TOOLS_ENABLED
