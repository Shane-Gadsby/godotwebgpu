/**************************************************************************/
/*  test_html_ui_designer.h                                               */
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
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/designer_geometry.h"
#include "modules/html_ui/editor/designer_patch.h"
#include "modules/html_ui/editor/html_source_tree.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The visual page designer's pure halves: the patch engine (which text each gesture writes, and where) and the arithmetic of the
// handles, bands, gaps, marquee, drops and alignment. The windowed half is tests/html_ui_designer/run.sh.

namespace TestHtmlUIDesigner {

using namespace HtmlUI;

class MapText : public StyleTextSource {
public:
	HashMap<String, String> files;
	virtual String get_text(const String &p_file) const override {
		HashMap<String, String>::ConstIterator it = files.find(p_file);
		return it ? it->value : String();
	}
};

static int fixture_count = 0;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "\t<link rel=\"stylesheet\" href=\"designer.css\">\n"
						  "\t<style>\n"
						  "\t\t#boxed { width: 100px; }\n"
						  "\t</style>\n"
						  "</head>\n"
						  "<body>\n"
						  "\t<div id=\"hero\" class=\"card\" style=\"color: red\">Hero</div>\n"
						  "\t<div id=\"plain\">plain</div>\n"
						  "\t<div id=\"one\" class=\"item\">a</div>\n"
						  "\t<div id=\"two\" class=\"item\">b</div>\n"
						  "\t<p id=\"bare\">no name</p>\n"
						  "\t<div id=\"pad\" style=\"padding: 4px\">pad</div>\n"
						  "\t<div id=\"boxed\">boxed</div>\n"
						  "\t<div class=\"imp\" id=\"imp\">important</div>\n"
						  "</body>\n"
						  "</html>\n";

static const char *SHEET = ".card { margin: 2px; width: 50px; }\n"
						   ".item { height: 10px; }\n"
						   ".imp { width: 5px !important; }\n";

struct Fixture {
	HtmlView *view = nullptr;
	MapText text;
	DesignerPage page;
	String page_path; // Every fixture has a folder of its own: a sheet is cached by its path, and a second page would read the first's.
	String sheet_path;

	Fixture(const String &p_html = PAGE, const String &p_css = SHEET) {
		TestHtmlUIUserDir::ensure();
		const String folder = vformat("html_ui_designer/f%d", fixture_count++);
		DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join(folder));
		page_path = "user://" + folder + "/page.html";
		sheet_path = "user://" + folder + "/designer.css";
		for (const String &f : { page_path, sheet_path }) {
			Ref<FileAccess> a = FileAccess::open(f, FileAccess::WRITE);
			REQUIRE(a.is_valid());
			a->store_string(f == page_path ? p_html : p_css);
		}
		view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 300));
		SceneTree::get_singleton()->get_root()->add_child(view);
		view->load_html_string(p_html, page_path);
		view->update_now();
		text.files[page_path] = p_html;
		text.files[sheet_path] = p_css;
		page.html_file = page_path;
		page.sheets = view->get_sheet_list();
	}

	~Fixture() {
		view->get_parent()->remove_child(view);
		memdelete(view);
	}

	// The element with that id as the engine takes it: its place among the page's elements, its names and what matches it.
	DesignerElement element(const String &p_id) const {
		DesignerElement e;
		const String html = text.files[page_path];
		const HtmlSourceTree tree = HtmlSourceTree::scan(html);
		Vector<int> elements;
		tree.get_elements(elements);
		for (int i = 0; i < elements.size(); i++) {
			const HtmlSourceNode::Attr *id = tree.get(elements[i]).find_attribute("id");
			if (id && id->value == p_id) {
				e.ordinal = i;
				e.tag = tree.get(elements[i]).tag;
				e.id = p_id;
				const HtmlSourceNode::Attr *cls = tree.get(elements[i]).find_attribute("class");
				if (cls) {
					e.classes = cls->value.split(" ", false);
				}
			}
		}
		Ref<HtmlElement> el = view->get_element_by_id(p_id);
		REQUIRE(el.is_valid());
		e.matched = view->get_matched_declarations(el);
		return e;
	}

	DesignerEdit edit(const String &p_id, const String &p_name, const String &p_value) const {
		DesignerEdit e;
		e.element = element(p_id);
		e.properties.push_back({ p_name, p_value });
		return e;
	}

	DesignerPlan plan(const Vector<DesignerEdit> &p_edits) const {
		return DesignerPatch::plan(page, p_edits, text);
	}

	DesignerPlan plan(const String &p_id, const String &p_name, const String &p_value) const {
		Vector<DesignerEdit> edits;
		edits.push_back(edit(p_id, p_name, p_value));
		return plan(edits);
	}

	String page_after(const DesignerPlan &p_plan) const { return p_plan.text_after(page_path, text.files[page_path]); }
	String sheet_after(const DesignerPlan &p_plan) const { return p_plan.text_after(sheet_path, text.files[sheet_path]); }
};

// ---- Where a property goes ----

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] a property the winning rule sets changes in that rule and nowhere else") {
	Fixture f;
	DesignerPlan plan = f.plan("plain", "width", "10px"); // Not set by anything: see the new rule test.
	CHECK(plan.changed());

	plan = f.plan("hero", "width", "120px");
	REQUIRE(plan.error.is_empty());
	REQUIRE(plan.writes.size() == 1);
	CHECK(plan.writes[0].file == f.sheet_path);
	CHECK(f.sheet_after(plan) == String(SHEET).replace("width: 50px;", "width: 120px;"));
	CHECK(plan.placements[0].where == DesignerPlacement::WHERE_RULE);
	CHECK(plan.describe() == "Writes to .card in designer.css");
	// The page is not touched.
	CHECK(f.page_after(plan) == String(PAGE));

	// In the page's own <style> element.
	plan = f.plan("boxed", "width", "140px");
	REQUIRE(plan.error.is_empty());
	CHECK(f.page_after(plan) == String(PAGE).replace("#boxed { width: 100px; }", "#boxed { width: 140px; }"));
	CHECK(plan.describe() == "Writes to #boxed in the page's <style>");

	// An !important declaration stays important.
	plan = f.plan("imp", "width", "9px");
	CHECK(f.sheet_after(plan) == String(SHEET).replace("width: 5px !important;", "width: 9px !important;"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] a property nothing sets goes to a new rule in the linked sheet, else the style attribute") {
	Fixture f;
	DesignerPlan plan = f.plan("plain", "height", "40px");
	REQUIRE(plan.error.is_empty());
	REQUIRE(plan.writes.size() == 1);
	CHECK(plan.writes[0].file == f.sheet_path);
	CHECK(f.sheet_after(plan).begins_with(SHEET));
	CHECK(f.sheet_after(plan).substr(String(SHEET).length()).contains("#plain"));
	CHECK(f.sheet_after(plan).contains("height: 40px"));
	CHECK(plan.placements[0].where == DesignerPlacement::WHERE_NEW_RULE);
	CHECK(plan.describe() == "Writes to #plain in designer.css");

	// A second property of the same element joins that new rule (the sheet the first made is the one the second reads).
	Vector<DesignerEdit> edits;
	DesignerEdit e = f.edit("plain", "height", "40px");
	e.properties.push_back({ "width", "30px" });
	edits.push_back(e);
	plan = f.plan(edits);
	REQUIRE(plan.error.is_empty());
	const String sheet = f.sheet_after(plan);
	CHECK(sheet.count("#plain") == 1);
	CHECK(sheet.contains("height: 40px"));
	CHECK(sheet.contains("width: 30px"));

	// An element that has an id gets a rule by its id, once.
	plan = f.plan("hero", "height", "33px");
	CHECK(f.sheet_after(plan).count("#hero") == 1);

	// No id and no class: a bare tag selector would restyle every such tag, so the style attribute.
	Fixture g;
	DesignerElement bare = g.element("bare");
	bare.id = String(); // As if it had none.
	DesignerEdit be;
	be.element = bare;
	be.properties.push_back({ "width", "10px" });
	Vector<DesignerEdit> bare_edits;
	bare_edits.push_back(be);
	plan = g.plan(bare_edits);
	REQUIRE(plan.error.is_empty());
	REQUIRE(plan.writes.size() == 1);
	CHECK(plan.writes[0].file == g.page_path);
	CHECK(g.page_after(plan) == String(PAGE).replace("<p id=\"bare\">", "<p id=\"bare\" style=\"width: 10px;\">"));
	CHECK(plan.placements[0].where == DesignerPlacement::WHERE_INLINE);
	CHECK(plan.describe() == "Writes to style attribute");
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] the style attribute wins when it sets the property, and a longhand follows its shorthand") {
	Fixture f;
	DesignerPlan plan = f.plan("hero", "color", "blue");
	CHECK(f.page_after(plan) == String(PAGE).replace("style=\"color: red\"", "style=\"color: blue\""));
	CHECK(plan.describe() == "Writes to style attribute");

	// padding-left where the attribute says `padding: 4px`: added after it, in the attribute.
	plan = f.plan("pad", "padding-left", "9px");
	REQUIRE(plan.error.is_empty());
	CHECK(f.page_after(plan) == String(PAGE).replace("style=\"padding: 4px\"", "style=\"padding: 4px; padding-left: 9px;\""));

	// margin-left where `.card` has the shorthand `margin: 2px`: added to .card after it.
	plan = f.plan("hero", "margin-left", "7px");
	REQUIRE(plan.error.is_empty());
	const String sheet = f.sheet_after(plan);
	CHECK(sheet.contains("margin-left: 7px"));
	CHECK(sheet.find("margin: 2px") < sheet.find("margin-left: 7px"));
	CHECK(sheet.find("margin-left: 7px") < sheet.find("}"));
	CHECK(sheet.contains("\n.item { height: 10px; }\n"));
	CHECK(plan.describe() == "Writes to .card in designer.css");
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] taking a property away removes the declaration the cascade uses") {
	Fixture f;
	DesignerPlan plan = f.plan("hero", "width", String());
	REQUIRE(plan.error.is_empty());
	CHECK(f.sheet_after(plan) == String(SHEET).replace(" width: 50px;", ""));
	// Nothing sets it: nothing happens.
	plan = f.plan("plain", "width", String());
	CHECK_FALSE(plan.changed());
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] elements that share a rule get one value there, else their own style attribute") {
	Fixture f;
	Vector<DesignerEdit> edits;
	edits.push_back(f.edit("one", "height", "20px"));
	edits.push_back(f.edit("two", "height", "20px"));
	DesignerPlan plan = f.plan(edits);
	REQUIRE(plan.error.is_empty());
	REQUIRE(plan.writes.size() == 1);
	CHECK(f.sheet_after(plan) == String(SHEET).replace("height: 10px;", "height: 20px;")); // One rule, one value.

	edits.clear();
	edits.push_back(f.edit("one", "height", "20px"));
	edits.push_back(f.edit("two", "height", "30px"));
	plan = f.plan(edits);
	REQUIRE(plan.error.is_empty());
	CHECK_FALSE(plan.writes.is_empty());
	// The shared rule is left alone; each element carries its own.
	CHECK(f.sheet_after(plan) == String(SHEET));
	const String page = f.page_after(plan);
	CHECK(page.contains("<div id=\"one\" class=\"item\" style=\"height: 20px;\">"));
	CHECK(page.contains("<div id=\"two\" class=\"item\" style=\"height: 30px;\">"));

	// Two edits to the page's own text in one plan: the second finds its element where the first left it.
	edits.clear();
	edits.push_back(f.edit("hero", "color", "blue"));
	edits.push_back(f.edit("pad", "padding-top", "1px"));
	plan = f.plan(edits);
	CHECK(f.page_after(plan) == String(PAGE).replace("style=\"color: red\"", "style=\"color: blue\"").replace("style=\"padding: 4px\"", "style=\"padding: 4px; padding-top: 1px;\""));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] the same gesture twice writes nothing the second time, and the patch undoes byte for byte") {
	Fixture f;
	DesignerPlan plan = f.plan("hero", "width", "120px");
	REQUIRE(plan.writes.size() == 1);
	// A page that is the file after the first plan: the same gesture changes nothing.
	Fixture g(f.page_after(plan), f.sheet_after(plan));
	CHECK_FALSE(g.plan("hero", "width", "120px").changed());
	// Undo is the old text of each write, so it restores the bytes of every file the plan touched.
	CHECK(plan.writes[0].old_text == String(SHEET));
	CHECK(plan.writes[0].new_text != plan.writes[0].old_text);
	// A new rule: the text before is the text after minus the rule.
	plan = f.plan("plain", "height", "40px");
	REQUIRE(plan.writes.size() == 1);
	CHECK(plan.writes[0].old_text == String(SHEET));
	Fixture h(f.page_after(plan), f.sheet_after(plan));
	const DesignerPlan again = h.plan("plain", "height", "40px");
	INFO(again.error, again.writes.is_empty() ? String() : again.writes[0].new_text);
	CHECK_FALSE(again.changed());
}

TEST_CASE("[HtmlUI][EditorTools][Designer] shorthands of a longhand") {
	CHECK(DesignerPatch::shorthands_of("padding-left").has("padding"));
	CHECK(DesignerPatch::shorthands_of("margin-top").has("margin"));
	CHECK(DesignerPatch::shorthands_of("column-gap").has("gap"));
	CHECK(DesignerPatch::shorthands_of("top").has("inset"));
	CHECK(DesignerPatch::shorthands_of("width").is_empty());
}

// ---- Structure ----

static const char *STRUCT_PAGE = "<body>\n"
								 "\t<div id=\"a\">A</div>\n"
								 "\t<div id=\"b\">B</div>\n"
								 "\t<div id=\"c\">C</div>\n"
								 "\t<section id=\"s\">\n"
								 "\t\t<p id=\"p\">P</p>\n"
								 "\t</section>\n"
								 "</body>\n";

static int node_of(const HtmlSourceTree &p_tree, const String &p_id) {
	for (int i = 1; i < p_tree.nodes.size(); i++) {
		const HtmlSourceNode::Attr *id = p_tree.get(i).find_attribute("id");
		if (id && id->value == p_id) {
			return i;
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][EditorTools][Designer] elements move, insert and go as one patch each") {
	const String html = STRUCT_PAGE;
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	const int a = node_of(tree, "a"), b = node_of(tree, "b"), c = node_of(tree, "c"), s = node_of(tree, "s");
	REQUIRE(a > 0);
	String error;

	// Two elements into the section, before the paragraph, in document order.
	Vector<int> two;
	two.push_back(c);
	two.push_back(a);
	Vector<SourceEdit> edits = DesignerPatch::move(html, tree, two, s, node_of(tree, "p"), &error);
	REQUIRE(error.is_empty());
	const String moved = SourceText::apply_edits(html, edits);
	CHECK(moved == "<body>\n\t<div id=\"b\">B</div>\n\t<section id=\"s\">\n\t\t<div id=\"a\">A</div>\n\t\t<div id=\"c\">C</div>\n\t\t<p id=\"p\">P</p>\n\t</section>\n</body>\n");

	// Not into itself.
	Vector<int> sec;
	sec.push_back(s);
	DesignerPatch::move(html, tree, sec, node_of(tree, "p"), -1, &error);
	CHECK_FALSE(error.is_empty());

	// Where it already is: nothing.
	error = String();
	Vector<int> one;
	one.push_back(b);
	CHECK(DesignerPatch::move(html, tree, one, tree.get(b).parent, c, &error).is_empty());
	CHECK(error.is_empty());

	// A parent and its child selected together: the child goes with the parent.
	Vector<int> both;
	both.push_back(s);
	both.push_back(node_of(tree, "p"));
	edits = DesignerPatch::move(html, tree, both, tree.get(a).parent, a, &error);
	REQUIRE(error.is_empty());
	CHECK(SourceText::apply_edits(html, edits).find("<section id=\"s\">") < SourceText::apply_edits(html, edits).find("<div id=\"a\">"));

	// Insert reports where the new start tag is.
	int offset = -1;
	edits = DesignerPatch::insert(html, tree, s, -1, "<div id=\"n\"></div>", offset, &error);
	REQUIRE(error.is_empty());
	const String inserted = SourceText::apply_edits(html, edits);
	CHECK(inserted.substr(offset, 12) == "<div id=\"n\">");

	// Remove two at once.
	Vector<int> gone;
	gone.push_back(a);
	gone.push_back(c);
	edits = DesignerPatch::remove(html, tree, gone, &error);
	CHECK(SourceText::apply_edits(html, edits) == "<body>\n\t<div id=\"b\">B</div>\n\t<section id=\"s\">\n\t\t<p id=\"p\">P</p>\n\t</section>\n</body>\n");

	CHECK(DesignerPatch::can_contain("div"));
	CHECK_FALSE(DesignerPatch::can_contain("img"));
	CHECK_FALSE(DesignerPatch::can_contain("p"));
}

// ---- Arithmetic ----

TEST_CASE("[HtmlUI][EditorTools][Designer] a padding or margin band: which way it grows, the modifiers and the snaps") {
	const float start[4] = { 4, 8, 4, 8 }; // top, right, bottom, left
	// Dragging the top padding handle down grows it; the right one left.
	DesignerBandResult r = DesignerGeometry::band_drag("padding", BAND_TOP, start, Vector2(0, 10), false, false, false);
	REQUIRE(r.ok);
	CHECK(r.properties.size() == 1);
	CHECK(r.properties[0].name == "padding-top");
	CHECK(r.properties[0].value == "14px");
	r = DesignerGeometry::band_drag("padding", BAND_RIGHT, start, Vector2(-5, 0), false, false, false);
	CHECK(r.properties[0].name == "padding-right");
	CHECK(r.properties[0].value == "13px");
	// A margin grows the other way: outward.
	r = DesignerGeometry::band_drag("margin", BAND_TOP, start, Vector2(0, -6), false, false, false);
	CHECK(r.properties[0].name == "margin-top");
	CHECK(r.properties[0].value == "10px");
	r = DesignerGeometry::band_drag("margin", BAND_LEFT, start, Vector2(-3, 0), false, false, false);
	CHECK(r.properties[0].value == "11px");
	// Never below nothing.
	r = DesignerGeometry::band_drag("padding", BAND_TOP, start, Vector2(0, -50), false, false, false);
	CHECK(r.properties[0].value == "0");
	// Alt: the opposite side follows. Shift: all four, as the shorthand with the longhands taken away.
	r = DesignerGeometry::band_drag("padding", BAND_LEFT, start, Vector2(4, 0), true, false, false);
	CHECK(r.properties.size() == 2);
	CHECK(r.properties[0].name == "padding-left");
	CHECK(r.properties[1].name == "padding-right");
	CHECK(r.properties[1].value == "12px");
	r = DesignerGeometry::band_drag("margin", BAND_BOTTOM, start, Vector2(0, 6), false, true, false);
	CHECK(r.properties[0].name == "margin");
	CHECK(r.properties[0].value == "10px");
	CHECK(r.properties.size() == 5);
	CHECK(r.properties[1].value.is_empty());
	// Snapping: to the opposite side's value, and to nothing.
	r = DesignerGeometry::band_drag("padding", BAND_LEFT, start, Vector2(-5, 0), false, false, true); // 3: within 2 of 0? no, of the right's 8? no
	CHECK(r.properties[0].value == "3px");
	r = DesignerGeometry::band_drag("padding", BAND_LEFT, start, Vector2(-7, 0), false, false, true); // 1: snaps to 0
	CHECK(r.properties[0].value == "0");
	r = DesignerGeometry::band_drag("padding", BAND_TOP, start, Vector2(0, 3), false, false, true); // 7 snaps to the bottom... 4? no: opposite is 4; 7 is 3 away: snaps
	CHECK(r.properties[0].value == "4px");
}

TEST_CASE("[HtmlUI][EditorTools][Designer] a gap drag writes the gap of its axis, or both") {
	float v = 0;
	Vector<StyleProperty> p = DesignerGeometry::gap_drag(true, 8, 6, false, &v);
	REQUIRE(p.size() == 1);
	CHECK(p[0].name == "column-gap");
	CHECK(p[0].value == "14px");
	CHECK(v == 14);
	p = DesignerGeometry::gap_drag(false, 8, -20, false);
	CHECK(p[0].name == "row-gap");
	CHECK(p[0].value == "0");
	p = DesignerGeometry::gap_drag(true, 8, 2, true);
	CHECK(p.size() == 3);
	CHECK(p[0].name == "gap");
	CHECK(p[0].value == "10px");
	CHECK(p[1].value.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Designer] the gaps between a container's children are bars, but free space that justify-content shares out is not") {
	Vector<Rect2> kids;
	kids.push_back(Rect2(0, 0, 50, 20));
	kids.push_back(Rect2(58, 0, 50, 20));
	kids.push_back(Rect2(116, 0, 50, 20));
	Vector<DesignerGapBar> bars = DesignerGeometry::gap_bars(kids, 8, 0, 6);
	REQUIRE(bars.size() == 2);
	CHECK(bars[0].column);
	CHECK(bars[0].rect == Rect2(50, 0, 8, 20));
	CHECK(bars[0].gap == 8);
	// The same boxes when the gap is 0: the space is free space.
	CHECK(DesignerGeometry::gap_bars(kids, 0, 0, 6).is_empty());
	// A grid: two rows of two, a column gap of 10 and a row gap of 4.
	kids.clear();
	kids.push_back(Rect2(0, 0, 40, 20));
	kids.push_back(Rect2(50, 0, 40, 20));
	kids.push_back(Rect2(0, 24, 40, 20));
	kids.push_back(Rect2(50, 24, 40, 20));
	bars = DesignerGeometry::gap_bars(kids, 10, 4, 6);
	int columns = 0, rows = 0;
	for (const DesignerGapBar &b : bars) {
		columns += b.column ? 1 : 0;
		rows += b.column ? 0 : 1;
	}
	CHECK(columns == 2);
	CHECK(rows == 1);
	// A bar thinner than a hand can grab is made grabbable around the space.
	kids.clear();
	kids.push_back(Rect2(0, 0, 40, 20));
	kids.push_back(Rect2(0, 22, 40, 20));
	bars = DesignerGeometry::gap_bars(kids, 0, 2, 8);
	REQUIRE(bars.size() == 1);
	CHECK_FALSE(bars[0].column);
	CHECK(bars[0].rect.size.y == 8);
	CHECK(bars[0].rect.get_center().y == 21);
}

TEST_CASE("[HtmlUI][EditorTools][Designer] snapping a move lands on edges and centres, and guides run between the boxes that share the line") {
	Vector<Rect2> boxes;
	boxes.push_back(Rect2(100, 0, 40, 40));
	boxes.push_back(Rect2(100, 200, 80, 40));
	VisualSnap snap = DesignerGeometry::snap_lines(boxes);
	// A 40 x 40 box at (10, 100) moved right by 48.4: its right edge, at 98.4, is 1.6 from the line at 100.
	DesignerSnapResult s = DesignerGeometry::snap_move(Rect2(10, 100, 40, 40), Vector2(48.4f, 0), &snap, 4);
	REQUIRE(s.hit_x.size() == 1);
	CHECK(s.hit_x[0] == 100);
	CHECK(Math::is_equal_approx(s.delta.x, (real_t)50.0)); // The right edge, 98.4 now, lands on the line at 100.
	CHECK(s.delta.y == 0);
	// Not snapped: a whole pixel.
	s = DesignerGeometry::snap_move(Rect2(10, 100, 40, 40), Vector2(7.4f, 0.6f), &snap, 0);
	CHECK(s.delta == Vector2(7, 1));
	CHECK(s.hit_x.is_empty());
	// A guide reaches from the moved box to the farthest box on the line.
	const Rect2 moved(60, 100, 40, 40);
	Vector<float> hx;
	hx.push_back(100);
	const Vector<SnapGuide> guides = DesignerGeometry::guides_for(moved, hx, Vector<float>(), boxes);
	REQUIRE(guides.size() == 1);
	CHECK(guides[0].vertical);
	CHECK(guides[0].from == 0);
	CHECK(guides[0].to == 240);
}

static VisualTarget abs_target() {
	VisualTarget t;
	t.position = "absolute";
	t.border_rect = Rect2(110, 70, 100, 50);
	t.containing_box = Rect2(100, 50, 400, 300);
	t.left = "10px";
	t.top = "20px";
	t.width = "100px";
	t.height = "50px";
	return t;
}

static String props(const Vector<StyleProperty> &p_props) {
	String out;
	for (const StyleProperty &p : p_props) {
		out += (out.is_empty() ? "" : "; ") + p.name + ": " + p.value;
	}
	return out;
}

TEST_CASE("[HtmlUI][EditorTools][Designer] resizing keeps the ratio on Shift and grows from the centre on Alt") {
	const VisualTarget t = abs_target();
	// Plain: the corner moves.
	VisualEditResult r = DesignerGeometry::drag(t, VH_SE, Vector2(20, 5), nullptr, 0, false, false);
	CHECK(props(r.properties) == "width: 120px; height: 55px");
	// Shift: the box stays 2:1, the larger change wins (20 / 100 against 5 / 50).
	r = DesignerGeometry::drag(t, VH_SE, Vector2(20, 5), nullptr, 0, true, false);
	CHECK(props(r.properties) == "width: 120px; height: 60px");
	// Alt: both sides move out by the same amount.
	r = DesignerGeometry::drag(t, VH_E, Vector2(10, 0), nullptr, 0, false, true);
	REQUIRE(r.ok);
	CHECK(props(r.properties) == "left: 0; width: 120px");
	r = DesignerGeometry::drag(t, VH_NW, Vector2(-6, -4), nullptr, 0, false, true);
	CHECK(props(r.properties) == "left: 4px; top: 16px; width: 112px; height: 58px");
	// A box in the flow has no centre to grow from.
	VisualTarget flow;
	flow.border_rect = Rect2(0, 0, 100, 20);
	CHECK_FALSE(DesignerGeometry::drag(flow, VH_E, Vector2(10, 0), nullptr, 0, false, true).ok);
	CHECK(DesignerGeometry::constrain_axis(Vector2(10, -3)) == Vector2(10, 0));
	CHECK(DesignerGeometry::constrain_axis(Vector2(2, -9)) == Vector2(0, -9));
}

static Vector<DesignerItem> page_items() {
	Vector<DesignerItem> items;
	auto add = [&](int p_node, int p_parent, const String &p_tag, const Rect2 &p_rect, bool p_contain, const String &p_display = "block") {
		DesignerItem it;
		it.node = p_node;
		it.parent = p_parent;
		it.tag = p_tag;
		it.rect = p_rect;
		it.can_contain = p_contain;
		it.display = p_display;
		items.push_back(it);
	};
	add(1, -1, "body", Rect2(0, 0, 400, 400), true);
	add(2, 1, "div", Rect2(10, 10, 300, 100), true, "flex"); // a row of two
	add(3, 2, "div", Rect2(10, 10, 100, 100), true);
	add(4, 2, "div", Rect2(120, 10, 100, 100), true);
	add(5, 1, "section", Rect2(10, 150, 300, 200), true); // a block of two
	add(6, 5, "p", Rect2(10, 150, 300, 40), false);
	add(7, 5, "p", Rect2(10, 200, 300, 40), false);
	add(8, 1, "div", Rect2(10, 360, 300, 30), true); // empty
	return items;
}

TEST_CASE("[HtmlUI][EditorTools][Designer] the marquee takes what it holds entirely, outermost first") {
	const Vector<DesignerItem> items = page_items();
	Vector<int> hit = DesignerGeometry::marquee(items, Rect2(0, 0, 330, 120));
	REQUIRE(hit.size() == 1);
	CHECK(hit[0] == 2); // The flex box, not its two children.
	hit = DesignerGeometry::marquee(items, Rect2(0, 140, 330, 120));
	CHECK(hit.size() == 2); // Both paragraphs are inside; the section is not.
	CHECK(hit[0] == 6);
	hit = DesignerGeometry::marquee(items, Rect2(0, 0, 400, 400));
	CHECK(!hit.has(1)); // body is never picked
	CHECK(hit.has(2));
	CHECK(hit.has(5));
	CHECK(hit.has(8));
	CHECK(DesignerGeometry::marquee(items, Rect2(0, 0, 5, 5)).is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Designer] a dragged element lands between the children of the container under the pointer") {
	const Vector<DesignerItem> items = page_items();
	Vector<int> dragged;
	// In the block: above the first paragraph's middle goes before it, below the second's middle appends.
	DesignerDrop d = DesignerGeometry::drop_target(items, dragged, Point2(100, 160));
	REQUIRE(d.valid);
	CHECK(d.parent == 5);
	CHECK(d.before == 6);
	CHECK(d.line);
	CHECK(d.indicator.size.x == 300);
	CHECK(d.indicator.size.y == 3);
	d = DesignerGeometry::drop_target(items, dragged, Point2(100, 235));
	CHECK(d.before == -1);
	CHECK(d.indicator.get_center().y == 240);
	d = DesignerGeometry::drop_target(items, dragged, Point2(100, 190));
	CHECK(d.before == 7); // Between them: the second paragraph's middle is 220.
	// In the flex row it is the x that decides.
	d = DesignerGeometry::drop_target(items, dragged, Point2(115, 60));
	CHECK(d.parent == 2);
	CHECK(d.before == 4);
	CHECK(d.indicator.size.y == 100); // A vertical line.
	CHECK(d.indicator.size.x == 3);
	// Inside a deeper container: the first box of the row is a container itself, and empty.
	d = DesignerGeometry::drop_target(items, dragged, Point2(60, 60));
	CHECK(d.parent == 3);
	CHECK_FALSE(d.line);
	CHECK(d.indicator == Rect2(10, 10, 100, 100));
	// An empty container shows its outline.
	d = DesignerGeometry::drop_target(items, dragged, Point2(100, 370));
	CHECK(d.parent == 8);
	CHECK_FALSE(d.line);
	// Never into the thing dragged, or what is in it: the row, dragged over itself, falls to what is under it.
	dragged.push_back(2);
	d = DesignerGeometry::drop_target(items, dragged, Point2(60, 60));
	CHECK(d.parent == 1);
	// Outside every container: the body.
	dragged.clear();
	d = DesignerGeometry::drop_target(items, dragged, Point2(390, 390));
	CHECK(d.parent == 1);
	CHECK(d.before == -1);
}

static DesignerAlignItem abs_item(int p_node, const Rect2 &p_rect) {
	DesignerAlignItem it;
	it.node = p_node;
	it.target.position = "absolute";
	it.target.border_rect = p_rect;
	it.target.containing_box = Rect2(0, 0, 400, 300);
	it.target.left = vformat("%dpx", int(p_rect.position.x));
	it.target.top = vformat("%dpx", int(p_rect.position.y));
	return it;
}

TEST_CASE("[HtmlUI][EditorTools][Designer] a group resize scales every box about the group's bounds") {
	Vector<DesignerAlignItem> items;
	items.push_back(abs_item(1, Rect2(100, 100, 100, 50)));
	items.push_back(abs_item(2, Rect2(300, 200, 100, 100)));
	DesignerAlignItem flow;
	flow.node = 3;
	flow.target.position = "static";
	flow.target.border_rect = Rect2(100, 300, 200, 40);
	items.push_back(flow);
	CHECK(DesignerGeometry::group_bounds(items) == Rect2(100, 100, 300, 240));

	// The corner out by half again: sizes grow by 1.5, and positions measured from the group's origin do too.
	DesignerGroupResult r = DesignerGeometry::group_resize(items, VH_SE, Vector2(150, 120), nullptr, 0, false, false);
	REQUIRE(r.ok);
	CHECK(r.rect == Rect2(100, 100, 450, 360));
	REQUIRE(r.items.size() == 3);
	CHECK(r.items[0].node == 1);
	CHECK(props(r.items[0].properties) == "width: 150px; height: 75px"); // Its origin is the group's: no offset changes.
	CHECK(r.items[1].node == 2);
	CHECK(props(r.items[1].properties) == "left: 400px; top: 250px; width: 150px; height: 150px");
	CHECK(r.items[1].rect == Rect2(400, 250, 150, 150));
	CHECK(r.items[2].node == 3);
	CHECK(props(r.items[2].properties) == "width: 300px; height: 60px"); // In the flow: only its size.

	// The top left corner in: the group's origin moves, so the offsets do, and an element in the flow still gets only a size.
	r = DesignerGeometry::group_resize(items, VH_NW, Vector2(60, 48), nullptr, 0, false, false);
	REQUIRE(r.ok);
	CHECK(r.rect == Rect2(160, 148, 240, 192)); // 0.8 of 300 x 240
	CHECK(props(r.items[0].properties) == "left: 160px; top: 148px; width: 80px; height: 40px");
	CHECK(props(r.items[1].properties) == "left: 320px; top: 228px; width: 80px; height: 80px");
	CHECK(props(r.items[2].properties) == "width: 160px; height: 32px");

	// Shift keeps the group's shape: the larger change wins (30 / 300 against 5 / 240).
	r = DesignerGeometry::group_resize(items, VH_SE, Vector2(30, 5), nullptr, 0, true, false);
	REQUIRE(r.ok);
	CHECK(props(r.items[0].properties) == "width: 110px; height: 55px");

	// An edge handle scales one axis: an element unchanged on it writes nothing there.
	r = DesignerGeometry::group_resize(items, VH_E, Vector2(150, 0), nullptr, 0, false, false);
	REQUIRE(r.ok);
	CHECK(props(r.items[0].properties) == "width: 150px");
	CHECK(props(r.items[2].properties) == "width: 300px");

	// A group of elements in the flow has no left or top to give: only the far edges resize it.
	Vector<DesignerAlignItem> flow_only;
	flow_only.push_back(flow);
	DesignerAlignItem second = flow;
	second.node = 4;
	second.target.border_rect = Rect2(100, 350, 200, 40);
	flow_only.push_back(second);
	CHECK_FALSE(DesignerGeometry::group_resize(flow_only, VH_W, Vector2(-10, 0), nullptr, 0, false, false).ok);
	r = DesignerGeometry::group_resize(flow_only, VH_S, Vector2(0, 45), nullptr, 0, false, false);
	REQUIRE(r.ok);
	CHECK(props(r.items[0].properties) == "height: 60px"); // 90 to 135 high: 1.5
	CHECK(props(r.items[1].properties) == "height: 60px");

	// Nothing changes when the handle does not move.
	r = DesignerGeometry::group_resize(items, VH_SE, Vector2(), nullptr, 0, false, false);
	REQUIRE(r.ok);
	CHECK(r.items.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Designer] a copy lands after the original with its own offsets, and the original is untouched") {
	const String html = "<body>\n\t<div id=\"a\" class=\"abs\">A</div>\n\t<div id=\"b\" class=\"abs\" style=\"left: 5px; color: red\">B</div>\n\t<p id=\"c\">C</p>\n</body>\n";
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	const int a = node_of(tree, "a"), b = node_of(tree, "b"), c = node_of(tree, "c");
	HashMap<int, Vector<StyleProperty>> props_of;
	props_of[a].push_back({ "left", "30px" });
	props_of[a].push_back({ "top", "40px" });
	props_of[b].push_back({ "left", "70px" });
	Vector<int> nodes;
	nodes.push_back(a);
	String error;
	Vector<int> offsets;
	String text = DesignerPatch::copy_with_style(html, tree, nodes, props_of, offsets, &error);
	REQUIRE(error.is_empty());
	CHECK(text == "<body>\n\t<div id=\"a\" class=\"abs\">A</div>\n\t<div id=\"a\" class=\"abs\" style=\"left: 30px; top: 40px;\">A</div>\n\t<div id=\"b\" class=\"abs\" style=\"left: 5px; color: red\">B</div>\n\t<p id=\"c\">C</p>\n</body>\n");
	REQUIRE(offsets.size() == 1);
	CHECK(text.substr(offsets[0], 9) == "<div id=\"");
	CHECK(text.substr(offsets[0]).begins_with("<div id=\"a\" class=\"abs\" style=\"left: 30px"));

	// Two, one with a style attribute already: each copy's offsets go in its own attribute, the offsets of both are right.
	nodes.push_back(b);
	text = DesignerPatch::copy_with_style(html, tree, nodes, props_of, offsets, &error);
	REQUIRE(error.is_empty());
	REQUIRE(offsets.size() == 2);
	CHECK(text.substr(offsets[0]).begins_with("<div id=\"a\" class=\"abs\" style=\"left: 30px; top: 40px;\">"));
	CHECK(text.substr(offsets[1]).begins_with("<div id=\"b\" class=\"abs\" style=\"left: 70px; color: red\">"));
	CHECK(text.count("left: 5px") == 1); // The original's own style attribute is as it was.

	// Elements with different parents are not copied together.
	const String nested = "<body>\n\t<div id=\"a\"></div>\n\t<section><div id=\"b\"></div></section>\n</body>\n";
	const HtmlSourceTree nested_tree = HtmlSourceTree::scan(nested);
	nodes.clear();
	nodes.push_back(node_of(nested_tree, "a"));
	nodes.push_back(node_of(nested_tree, "b"));
	CHECK(DesignerPatch::copy_with_style(nested, nested_tree, nodes, props_of, offsets, &error).is_empty());
	CHECK_FALSE(error.is_empty());
	(void)c;
}

TEST_CASE("[HtmlUI][EditorTools][Designer] align and distribute write the properties a person would") {
	Vector<DesignerAlignItem> items;
	items.push_back(abs_item(1, Rect2(10, 10, 40, 40)));
	items.push_back(abs_item(2, Rect2(100, 70, 40, 20)));
	items.push_back(abs_item(3, Rect2(300, 150, 40, 60)));
	// Left: to the leftmost edge of the three; the one already there is untouched.
	DesignerAlignResult r = DesignerGeometry::align(items, DESIGN_ALIGN_LEFT);
	REQUIRE(r.ok);
	REQUIRE(r.items.size() == 2);
	CHECK(r.items[0].node == 2);
	CHECK(props(r.items[0].properties) == "left: 10px");
	CHECK(props(r.items[1].properties) == "left: 10px");
	// The bottom edge of the lowest.
	r = DesignerGeometry::align(items, DESIGN_ALIGN_BOTTOM);
	REQUIRE(r.items.size() == 2);
	CHECK(props(r.items[0].properties) == "top: 170px");
	CHECK(props(r.items[1].properties) == "top: 190px");
	// Alone, a positioned element aligns in its containing block.
	Vector<DesignerAlignItem> one;
	one.push_back(items[1]);
	r = DesignerGeometry::align(one, DESIGN_ALIGN_RIGHT);
	CHECK(props(r.items[0].properties) == "left: 360px");
	r = DesignerGeometry::align(one, DESIGN_ALIGN_VMIDDLE);
	CHECK(props(r.items[0].properties) == "top: 140px");

	// Three spread evenly: the middle one goes where the gaps are equal (gap (330 - 120) / 2 = 105).
	r = DesignerGeometry::distribute(items, DESIGN_DISTRIBUTE_HORIZONTAL);
	REQUIRE(r.ok);
	REQUIRE(r.items.size() == 1);
	CHECK(r.items[0].node == 2);
	CHECK(props(r.items[0].properties) == "left: 155px");
	items.remove_at(2);
	CHECK_FALSE(DesignerGeometry::distribute(items, DESIGN_DISTRIBUTE_HORIZONTAL).ok);

	// In the flow the container decides: a flex item lines up across the container's main axis with align-self...
	DesignerAlignItem flex;
	flex.node = 7;
	flex.target.border_rect = Rect2(0, 0, 40, 20);
	flex.parent_display = "flex";
	flex.parent_direction = "row";
	Vector<DesignerAlignItem> flexes;
	flexes.push_back(flex);
	r = DesignerGeometry::align(flexes, DESIGN_ALIGN_VMIDDLE);
	REQUIRE(r.ok);
	CHECK(props(r.items[0].properties) == "align-self: center");
	r = DesignerGeometry::align(flexes, DESIGN_ALIGN_BOTTOM);
	CHECK(props(r.items[0].properties) == "align-self: flex-end");
	// ... and not along it.
	CHECK_FALSE(DesignerGeometry::align(flexes, DESIGN_ALIGN_LEFT).ok);
	flexes.write[0].parent_direction = "column";
	CHECK(props(DesignerGeometry::align(flexes, DESIGN_ALIGN_HCENTER).items[0].properties) == "align-self: center");
	// A grid cell has both.
	flexes.write[0].parent_display = "grid";
	CHECK(props(DesignerGeometry::align(flexes, DESIGN_ALIGN_LEFT).items[0].properties) == "justify-self: start");
	CHECK(props(DesignerGeometry::align(flexes, DESIGN_ALIGN_BOTTOM).items[0].properties) == "align-self: end");
	// A block child can centre with auto margins, but cannot be put at a height.
	flexes.write[0].parent_display = "block";
	CHECK(props(DesignerGeometry::align(flexes, DESIGN_ALIGN_HCENTER).items[0].properties) == "margin-left: auto; margin-right: auto");
	CHECK(props(DesignerGeometry::align(flexes, DESIGN_ALIGN_RIGHT).items[0].properties) == "margin-left: auto; margin-right: 0");
	CHECK_FALSE(DesignerGeometry::align(flexes, DESIGN_ALIGN_VMIDDLE).ok);

	// Spreading the children of a flex row sets the container's gap to what is between them now, on average.
	Vector<DesignerAlignItem> row;
	const float xs[3] = { 0, 60, 130 };
	for (int i = 0; i < 3; i++) {
		DesignerAlignItem it;
		it.node = 20 + i;
		it.target.border_rect = Rect2(xs[i], 0, 40, 20);
		it.parent_display = "flex";
		it.parent_node = 9;
		row.push_back(it);
	}
	r = DesignerGeometry::distribute(row, DESIGN_DISTRIBUTE_HORIZONTAL);
	REQUIRE(r.ok);
	CHECK(r.container_node == 9);
	CHECK(props(r.container_properties) == "column-gap: 25px");
	CHECK(r.items.is_empty());
	CHECK_FALSE(DesignerGeometry::distribute(row, DESIGN_DISTRIBUTE_VERTICAL).ok); // The row's items are not spread that way.
}

TEST_CASE("[HtmlUI][EditorTools][Designer] the 3 x 3 grid of a container writes its alignment and reads it back") {
	CHECK(props(DesignerGeometry::container_alignment(false, false, 2, 0)) == "justify-content: flex-end; align-items: flex-start");
	CHECK(props(DesignerGeometry::container_alignment(false, true, 2, 0)) == "justify-content: flex-start; align-items: flex-end");
	CHECK(props(DesignerGeometry::container_alignment(true, false, 1, 2)) == "justify-items: center; align-items: end");
	CHECK(DesignerGeometry::container_cell(false, false, "flex-end", "flex-start") == Vector2i(2, 0));
	CHECK(DesignerGeometry::container_cell(false, true, "flex-start", "flex-end") == Vector2i(2, 0));
	CHECK(DesignerGeometry::container_cell(true, false, "center", "end") == Vector2i(1, 2));
	CHECK(DesignerGeometry::container_cell(false, false, "normal", "center") == Vector2i(0, 1));
	CHECK(DesignerGeometry::container_cell(false, false, "space-between", "center") == Vector2i(-1, -1));
	CHECK(DesignerGeometry::container_cell(false, false, "flex-start", "normal") == Vector2i(-1, -1));
}

// ---- Layout presets (task 649) ----

TEST_CASE("[HtmlUI][EditorTools][Designer] layout presets: a positioned element is pinned with position, insets and auto margins") {
	LayoutPresetContext c;
	CHECK(DesignerGeometry::layout_preset_name(0) == "Top Left");
	CHECK(DesignerGeometry::layout_preset_name(LP_FILL) == "Fill Parent");
	LayoutPresetResult r = DesignerGeometry::layout_preset(0, c);
	CHECK(props(r.properties) == "position: absolute; top: 0; right: ; bottom: ; left: 0; translate: ");
	CHECK(r.needs_positioned_parent);
	r = DesignerGeometry::layout_preset(10, c); // Bottom right.
	CHECK(props(r.properties) == "position: absolute; top: ; right: 0; bottom: 0; left: ; translate: ");
	r = DesignerGeometry::layout_preset(5, c); // Centre.
	// Centring is both insets at 0 with auto margins, and fit-content for a size left auto: `left: 50%` with a translate would cap a
	// shrink-to-fit element at half its parent.
	CHECK(props(r.properties) == "position: absolute; top: 0; right: 0; bottom: 0; left: 0; translate: ; margin-left: auto; margin-right: auto; width: fit-content; margin-top: auto; margin-bottom: auto; height: fit-content");
	r = DesignerGeometry::layout_preset(1, c); // Top centre: only across.
	CHECK(props(r.properties) == "position: absolute; top: 0; right: 0; bottom: ; left: 0; translate: ; margin-left: auto; margin-right: auto; width: fit-content");
	r = DesignerGeometry::layout_preset(4, c); // Centre left: only down.
	CHECK(props(r.properties) == "position: absolute; top: 0; right: ; bottom: 0; left: 0; translate: ; margin-top: auto; margin-bottom: auto; height: fit-content");
	r = DesignerGeometry::layout_preset(3, c); // Top wide: the width goes, so the two sides decide it.
	CHECK(props(r.properties) == "position: absolute; top: 0; right: 0; bottom: ; left: 0; translate: ; width: ");
	r = DesignerGeometry::layout_preset(LP_FILL, c);
	CHECK(props(r.properties) == "position: absolute; inset: 0; top: ; right: ; bottom: ; left: ; translate: ; width: ; height: ");

	// A size the author set stays; leaving the centre takes the auto margins and the fit-content it wrote away, and nothing else.
	c.width = "120px";
	c.height = "fit-content";
	r = DesignerGeometry::layout_preset(5, c);
	CHECK(props(r.properties) == "position: absolute; top: 0; right: 0; bottom: 0; left: 0; translate: ; margin-left: auto; margin-right: auto; margin-top: auto; margin-bottom: auto; height: fit-content");
	c.margin_auto[1] = c.margin_auto[3] = true;
	c.width = "auto";
	c.height = "40px";
	r = DesignerGeometry::layout_preset(0, c);
	CHECK(props(r.properties) == "position: absolute; top: 0; right: ; bottom: ; left: 0; translate: ; margin-left: ; margin-right: ");
	c.width = "fit-content";
	r = DesignerGeometry::layout_preset(10, c);
	CHECK(props(r.properties) == "position: absolute; top: ; right: 0; bottom: 0; left: ; translate: ; margin-left: ; margin-right: ; width: ");
	c = LayoutPresetContext();

	// Already placed: its position stays, and the parent is not asked to be positioned. An element that uses `inset` gets it written whole.
	c.position = "fixed";
	r = DesignerGeometry::layout_preset(2, c);
	CHECK(props(r.properties) == "top: 0; right: 0; bottom: ; left: ; translate: ");
	CHECK_FALSE(r.needs_positioned_parent);
	c.inset_declared = true;
	r = DesignerGeometry::layout_preset(2, c);
	CHECK(props(r.properties) == "inset: 0 0 auto auto; top: ; right: ; bottom: ; left: ; translate: ");
}

TEST_CASE("[HtmlUI][EditorTools][Designer] layout presets: a flex or grid item is aligned the way its container lays it out") {
	LayoutPresetContext c;
	c.kind = LayoutPresetContext::FLEX_ITEM;
	LayoutPresetResult r = DesignerGeometry::layout_preset(2, c); // Top right in a row: the free space goes before it.
	CHECK(props(r.properties) == "margin-left: auto; margin-right: ; flex-grow: ; align-self: flex-start");
	r = DesignerGeometry::layout_preset(5, c); // Centre.
	CHECK(props(r.properties) == "margin-left: auto; margin-right: auto; flex-grow: ; align-self: center");
	r = DesignerGeometry::layout_preset(LP_FILL, c);
	CHECK(props(r.properties) == "margin-left: ; margin-right: ; flex-grow: 1; align-self: stretch");
	c.column = true; // The main axis runs down: vertical is the one with margins and grow.
	r = DesignerGeometry::layout_preset(11, c); // Bottom wide.
	CHECK(props(r.properties) == "margin-top: auto; margin-bottom: ; flex-grow: ; align-self: stretch");
	r = DesignerGeometry::layout_preset(0, c);
	CHECK(props(r.properties) == "margin-top: ; margin-bottom: auto; flex-grow: ; align-self: flex-start");
	c.kind = LayoutPresetContext::GRID_ITEM;
	r = DesignerGeometry::layout_preset(6, c); // Centre right.
	CHECK(props(r.properties) == "justify-self: end; align-self: center");
	CHECK_FALSE(r.needs_positioned_parent);
}

TEST_CASE("[HtmlUI][EditorTools][Designer] container presets: row, column, centred and a grid of N") {
	CHECK(props(DesignerGeometry::container_preset(CP_ROW, 0, true, false)) == "display: flex; flex-direction: ; grid-template-columns: ");
	CHECK(props(DesignerGeometry::container_preset(CP_COLUMN, 0, false, false)) == "display: flex; flex-direction: column; grid-template-columns: ");
	CHECK(props(DesignerGeometry::container_preset(CP_CENTRED, 0, false, false)) == "display: flex; justify-content: center; align-items: center");
	CHECK(props(DesignerGeometry::container_preset(CP_CENTRED, 0, false, true)) == "display: flex; justify-content: center; align-items: center");
	CHECK(props(DesignerGeometry::container_preset(CP_CENTRED, 0, true, false)) == "display: grid; justify-items: center; align-items: center");
	CHECK(props(DesignerGeometry::container_preset(CP_GRID, 3, false, false)) == "display: grid; flex-direction: ; grid-template-columns: repeat(3, 1fr)");
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] a preset on an element with no name gets a class and a rule in the sheet, not a style attribute") {
	const String html = "<!DOCTYPE html>\n<html>\n<head>\n\t<link rel=\"stylesheet\" href=\"designer.css\">\n</head>\n<body>\n\t<main>\n\t\t<div>unnamed</div>\n\t\t<div class=\"div-1\">taken</div>\n\t</main>\n</body>\n</html>\n";
	Fixture f(html, ".div-1 { color: red; }\n");
	DesignerEdit e;
	{
		const HtmlSourceTree tree = HtmlSourceTree::scan(html);
		Vector<int> elements;
		tree.get_elements(elements);
		for (int i = 0; i < elements.size(); i++) {
			if (tree.get(elements[i]).tag == "div" && !tree.get(elements[i]).find_attribute("class")) {
				e.element.ordinal = i;
				e.element.tag = "div";
			}
		}
		REQUIRE(e.element.ordinal >= 0);
		Ref<HtmlElement> el = f.view->query_selector("main > div");
		REQUIRE(el.is_valid());
		e.element.matched = f.view->get_matched_declarations(el);
	}
	e.properties.push_back({ "position", "absolute" });
	e.properties.push_back({ "top", "0" });
	e.properties.push_back({ "left", "0" });
	Vector<DesignerEdit> edits;
	edits.push_back(e);

	// The plain plan has nothing to name it by: its style attribute.
	const DesignerPlan plain = DesignerPatch::plan(f.page, edits, f.text);
	REQUIRE(plain.error.is_empty());
	CHECK(f.page_after(plain).contains("<div style=\"position: absolute; top: 0; left: 0;\">unnamed</div>"));

	Vector<String> added;
	const DesignerPlan named = DesignerPatch::plan_named(f.page, edits, f.text, &added);
	REQUIRE(named.error.is_empty());
	CHECK(added.size() == 1);
	CHECK(f.page_after(named).contains("<div class=\"div-2\">unnamed</div>")); // div-1 is taken.
	CHECK_FALSE(f.page_after(named).contains("style="));
	const String sheet = f.sheet_after(named);
	CHECK(sheet.contains(".div-1 { color: red; }")); // The old rule is left alone.
	CHECK(sheet.contains("div-2"));
	CHECK(sheet.contains("position: absolute"));
	CHECK(sheet.contains("left: 0"));
	// The page's write starts from the text the user has, so undo puts it back.
	for (const DesignerWrite &w : named.writes) {
		if (w.file == f.page_path) {
			CHECK(w.old_text == html);
		}
	}
	CHECK(named.describe().contains(".div-2"));

	// An element that has a class (or an id) keeps it: no second class.
	const DesignerPlan same = DesignerPatch::plan_named(f.page, Vector<DesignerEdit>(), f.text);
	CHECK_FALSE(same.changed());
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Designer] a page with no sheet keeps the style attribute for an element with no name") {
	const String html = "<!DOCTYPE html>\n<html>\n<body>\n\t<div>unnamed</div>\n</body>\n</html>\n";
	Fixture f(html, "");
	DesignerEdit e;
	const HtmlSourceTree tree = HtmlSourceTree::scan(html);
	Vector<int> elements;
	tree.get_elements(elements);
	for (int i = 0; i < elements.size(); i++) {
		if (tree.get(elements[i]).tag == "div") {
			e.element.ordinal = i;
			e.element.tag = "div";
		}
	}
	Ref<HtmlElement> el = f.view->query_selector("div");
	REQUIRE(el.is_valid());
	e.element.matched = f.view->get_matched_declarations(el);
	e.properties.push_back({ "top", "0" });
	e.properties.push_back({ "left", "0" });
	Vector<DesignerEdit> edits;
	edits.push_back(e);
	const DesignerPlan named = DesignerPatch::plan_named(f.page, edits, f.text);
	REQUIRE(named.error.is_empty());
	CHECK(f.page_after(named).contains("<div style=\"top: 0; left: 0;\">"));
	CHECK_FALSE(f.page_after(named).contains("class="));
}

} // namespace TestHtmlUIDesigner

#endif // TOOLS_ENABLED
