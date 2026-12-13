/**************************************************************************/
/*  test_html_ui_tooling.h                                                */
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

#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/paint/paint_debug.h"
#include "modules/html_ui/style/css_lint.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_inspector.h"
#include "modules/html_ui/view/html_view.h"

// The tooling: the CSS lint, the live inspector's messages (what the editor's "HTML UI" debugger tab asks the game), the profiler's
// counters, the overdraw map and paint flashing. The editor side (panels, write-back of visual edits and keyframe edits) is in
// test_html_ui_tooling_editor.h.

namespace TestHtmlUITooling {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, const String &p_path = "res://tooling.html", Size2 p_size = Size2(400, 300), bool p_in_tree = false) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->load_html_string(p_html, p_path);
	view->update_now();
	if (p_in_tree) {
		SceneTree::get_singleton()->get_root()->add_child(view);
		view->update_now();
	}
	return view;
}

static void free_view(HtmlView *p_view) {
	if (p_view->is_inside_tree()) {
		p_view->get_parent()->remove_child(p_view);
	}
	memdelete(p_view);
}

static Array first_reply_args(const Vector<Inspector::Reply> &p_replies, const String &p_message) {
	for (const Inspector::Reply &r : p_replies) {
		if (r.message == p_message) {
			return r.args;
		}
	}
	return Array();
}

static Array message(const String &p_message, const Array &p_args, Vector<Inspector::Reply> &r_replies, const String &p_reply) {
	r_replies.clear();
	Inspector::handle_message(p_message, p_args, r_replies);
	return first_reply_args(r_replies, p_reply);
}

// ---- Lint ----

static const CssWarning *find_warning(const Vector<CssWarning> &p_warnings, CssWarning::Kind p_kind, int p_line) {
	for (const CssWarning &w : p_warnings) {
		if (w.kind == p_kind && w.line == p_line) {
			return &w;
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][Tooling][Lint] a sheet's ignored properties, values, selectors and at-rules are listed with their lines") {
	const String css = "a { color: red; }\n" // 1: fine
					   "b { colour: red; }\n" // 2: unknown property
					   "c { width: banana; }\n" // 3: invalid value
					   "d:nonsense { color: red; }\n" // 4: invalid selector
					   "@font-palette-values --x { font-family: Foo; }\n" // 5: unsupported at-rule
					   "e {\n  margin: 1px 2px 3px 4px 5px;\n  color: blue;\n}\n" // 6..9: invalid value on line 7
					   "@keyframes k { from { opacity: 0 } to { opacty: 1 } }\n"; // 10: unknown property inside @keyframes
	CssStyleSheetData sheet;
	css_parse_stylesheet(css, sheet);
	Vector<CssWarning> warnings;
	css_lint_sheet(sheet, warnings);

	const CssWarning *unknown = find_warning(warnings, CssWarning::UNKNOWN_PROPERTY, 2);
	REQUIRE(unknown != nullptr);
	CHECK(unknown->property == "colour");
	CHECK(unknown->selector == "b");
	CHECK(unknown->column == 5);

	const CssWarning *invalid = find_warning(warnings, CssWarning::INVALID_VALUE, 3);
	REQUIRE(invalid != nullptr);
	CHECK(invalid->property == "width");
	CHECK(invalid->value == "banana");

	CHECK(find_warning(warnings, CssWarning::INVALID_SELECTOR, 4) != nullptr);

	const CssWarning *at_rule = find_warning(warnings, CssWarning::UNSUPPORTED_AT_RULE, 5);
	REQUIRE(at_rule != nullptr);
	CHECK(at_rule->message.contains("@font-palette-values"));

	const CssWarning *margin = find_warning(warnings, CssWarning::INVALID_VALUE, 7);
	REQUIRE(margin != nullptr);
	CHECK(margin->property == "margin");

	const CssWarning *keyframe = find_warning(warnings, CssWarning::UNKNOWN_PROPERTY, 10);
	REQUIRE(keyframe != nullptr);
	CHECK(keyframe->property == "opacty");

	// Nothing else: `a`, `color: blue` and `from { opacity: 0 }` are fine.
	CHECK(warnings.size() == 6);
}

TEST_CASE("[HtmlUI][Tooling][Lint] a clean sheet has no warnings, and what the lint flags is what the cascade ignores") {
	const String css = "p { color: red; margin: 4px 8px; background: linear-gradient(red, blue); display: flex; --x: 1; width: var(--w); }";
	CssStyleSheetData sheet;
	css_parse_stylesheet(css, sheet);
	Vector<CssWarning> warnings;
	css_lint_sheet(sheet, warnings);
	CHECK(warnings.is_empty());

	// The same decision as the cascade's: a declaration flagged as invalid has no effect on the computed style.
	HtmlView *view = make_view("<style>p { width: 120px; width: banana; colour: red; }</style><p id=p>x</p>");
	CHECK(view->get_element_by_id("p")->get_computed_style("width") == "120px");
	Array found = view->get_css_warnings();
	CHECK(found.size() == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tooling][Lint] a @media condition the engine cannot evaluate is listed, one it can is not") {
	const String css = "@media (min-width: 600px) { a { color: red; } }\n" // 1: fine
					   "@media (prefers-color-scheme: dark) and (hover: hover) { a { color: red; } }\n" // 2: fine
					   "@media (video-dynamic-range: high) { a { color: red; } }\n" // 3: not a feature the engine knows
					   "@media screen and (min-hover: hover) { a { color: red; } }\n" // 4: min- on a keyword feature
					   "@media (width: banana) { a { color: red; } }\n" // 5: a value the feature does not take
					   "@media (400px < width < 900px), print and (nav-controls: back) { a { color: red; } }\n"; // 6: fine, then unknown
	CssStyleSheetData sheet;
	css_parse_stylesheet(css, sheet);
	Vector<CssWarning> warnings;
	css_lint_sheet(sheet, warnings);
	int count = 0;
	for (const CssWarning &w : warnings) {
		if (w.kind == CssWarning::UNKNOWN_MEDIA_FEATURE) {
			count++;
		}
	}
	CHECK(count == 4);
	const CssWarning *unknown = find_warning(warnings, CssWarning::UNKNOWN_MEDIA_FEATURE, 3);
	REQUIRE(unknown != nullptr);
	CHECK(unknown->property == "video-dynamic-range");
	CHECK(unknown->message.contains("not a media feature"));
	CHECK(unknown->value == "video-dynamic-range: high");
	CHECK(unknown->selector == "@media (video-dynamic-range: high)");
	CHECK(unknown->column == 9); // the condition inside the parentheses, not the whole rule
	const CssWarning *prefixed = find_warning(warnings, CssWarning::UNKNOWN_MEDIA_FEATURE, 4);
	REQUIRE(prefixed != nullptr);
	CHECK(prefixed->message.contains("min- and max-"));
	const CssWarning *bad_value = find_warning(warnings, CssWarning::UNKNOWN_MEDIA_FEATURE, 5);
	REQUIRE(bad_value != nullptr);
	CHECK(bad_value->message.contains("What is written"));
	const CssWarning *later = find_warning(warnings, CssWarning::UNKNOWN_MEDIA_FEATURE, 6);
	REQUIRE(later != nullptr);
	CHECK(later->property == "nav-controls"); // the first part of the list is true, the lint still reads the rest
	CHECK(find_warning(warnings, CssWarning::UNKNOWN_MEDIA_FEATURE, 1) == nullptr);
	CHECK(find_warning(warnings, CssWarning::UNKNOWN_MEDIA_FEATURE, 2) == nullptr);

	// The cascade agrees: a rule under an unknown feature never applies.
	HtmlView *view = make_view("<style>@media (video-dynamic-range: high) { p { width: 50px; } }</style><p id=p>x</p>");
	CHECK(view->get_element_by_id("p")->get_computed_style("width") != "50px");
	Array found = view->get_css_warnings();
	REQUIRE(found.size() == 1);
	CHECK(String(Dictionary(found[0])["kind"]) == "unknown_media_feature");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tooling][Lint] HtmlView.get_css_warnings gives file and line in a <style> element and in a style attribute") {
	const String html = "<!doctype html>\n" // 1
						"<html><head>\n" // 2
						"<style>\n" // 3
						"body { color: red; }\n" // 4
						"p { colour: blue; }\n" // 5
						"</style></head>\n" // 6
						"<body><div id=d style=\"width: 10px; bogus: 1\">x</div></body></html>"; // 7
	HtmlView *view = make_view(html, "res://lint_page.html");
	const Array warnings = view->get_css_warnings();
	REQUIRE(warnings.size() == 2);
	Dictionary in_style = warnings[0];
	CHECK(String(in_style["file"]) == "res://lint_page.html");
	CHECK(int(in_style["line"]) == 5);
	CHECK(int(in_style["column"]) == 5);
	CHECK(String(in_style["kind"]) == "unknown_property");
	CHECK(String(in_style["property"]) == "colour");
	Dictionary in_attribute = warnings[1];
	CHECK(String(in_attribute["file"]) == "res://lint_page.html");
	CHECK(int(in_attribute["line"]) == 7);
	CHECK(String(in_attribute["property"]) == "bogus");

	// A stylesheet given to the view as a string reports against its own text.
	view->add_stylesheet_string("a { color: red; }\n\nb { width: nope; }");
	const Array more = view->get_css_warnings();
	REQUIRE(more.size() == 3);
	bool found_value = false;
	for (int i = 0; i < more.size(); i++) {
		Dictionary w = more[i];
		if (String(w["kind"]) == "invalid_value") {
			found_value = true;
			CHECK(int(w["line"]) == 3);
		}
	}
	CHECK(found_value);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tooling][Lint] matched declarations say where they are") {
	const String html = "<style>\n#t { color: red;\n  margin: 3px; }\n</style>\n<p id=t style=\"padding: 2px\">x</p>";
	HtmlView *view = make_view(html, "res://where.html");
	Array matched = view->get_matched_declarations(view->get_element_by_id("t"));
	bool saw_color = false, saw_inline = false;
	for (int i = 0; i < matched.size(); i++) {
		Dictionary m = matched[i];
		if (String(m["property"]) == "color") {
			saw_color = true;
			CHECK(String(m["file"]) == "res://where.html");
			CHECK(int(m["line"]) == 2);
			CHECK(int(m["sheet_index"]) >= 0);
		}
		if (String(m["selector"]) == "#t" && (String(m["property"]) == "margin-top" || String(m["property"]) == "margin")) {
			CHECK(int(m["line"]) == 3);
		}
		if (String(m["selector"]) == "element.style") {
			saw_inline = true;
			CHECK(int(m["line"]) == 5);
			CHECK(int(m["sheet_index"]) == -1);
		}
	}
	CHECK(saw_color);
	CHECK(saw_inline);
	memdelete(view);
}

// ---- The inspector's messages ----

static const char *PAGE = "<style>\n.card { width: 120px; height: 40px; margin: 6px; padding: 4px; border: 2px solid #333; background: #cde; }\n"
						  "#title { color: #112233; }\n</style>\n"
						  "<body style='margin:0'><div class=card id=a><span id=title>Hello</span></div><div class=card id=b>Two</div></body>";

TEST_CASE("[HtmlUI][Tooling][SceneTree][Inspector] list_views and get_tree describe the views in the scene tree") {
	HtmlView *view = make_view(PAGE, "res://inspect.html", Size2(400, 300), true);
	Vector<Inspector::Reply> replies;
	Array views_args = message("list_views", Array(), replies, "views");
	REQUIRE(views_args.size() == 1);
	Array views = views_args[0];
	bool found = false;
	for (int i = 0; i < views.size(); i++) {
		Dictionary v = views[i];
		if (uint64_t((int64_t)v["id"]) == Inspector::view_id(view)) {
			found = true;
			CHECK(String(v["document"]) == "res://inspect.html");
			CHECK(int(v["elements"]) >= 6); // html, head, style, body, two divs and a span
			CHECK(Size2(v["size"]) == Size2(400, 300));
		}
	}
	CHECK(found);

	Array args;
	args.push_back((int64_t)Inspector::view_id(view));
	Array tree_args = message("get_tree", args, replies, "tree");
	REQUIRE(tree_args.size() == 2);
	Array entries = tree_args[1];
	int title_depth = -1, a_depth = -1;
	String title_text, title_tag;
	for (int i = 0; i < entries.size(); i++) {
		Array e = entries[i];
		if (String(e[4]) == "title") {
			title_depth = e[2];
			title_text = e[6];
			title_tag = e[3];
		}
		if (String(e[4]) == "a") {
			a_depth = e[2];
			CHECK(String(e[5]) == "card");
			CHECK(int(e[7]) == 1); // one element child
		}
	}
	CHECK(title_tag == "span");
	CHECK(title_text == "Hello");
	CHECK(a_depth >= 0);
	CHECK(title_depth == a_depth + 1);
	const uint64_t id = Inspector::view_id(view);
	CHECK(Inspector::find_view(id) == view);
	free_view(view);
	CHECK(Inspector::find_view(id) == nullptr);
}

TEST_CASE("[HtmlUI][Tooling][SceneTree][Inspector] get_element serialises the computed style, the box model and the matched rules") {
	HtmlView *view = make_view(PAGE, "res://inspect.html", Size2(400, 300), true);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Dictionary d = Inspector::serialize_element(view, a->get_node());
	CHECK(String(d["tag"]) == "div");
	CHECK(String(d["id"]) == "a");
	Array classes = d["classes"];
	REQUIRE(classes.size() == 1);
	CHECK(String(classes[0]) == "card");

	Dictionary computed = d["computed"];
	CHECK(String(computed["width"]) == "120px");
	CHECK(String(computed["padding-left"]) == "4px");

	// The box model: a 120px wide content box with 4px padding and 2px borders is 132px across, with a 6px margin round it.
	REQUIRE(bool(d["has_box"]));
	Dictionary box = d["box"];
	const Rect2 border_box = box["border_box"];
	CHECK(border_box == a->get_bounding_rect());
	CHECK(border_box.size.x == doctest::Approx(132));
	const Rect2 margin_box = box["margin_box"], padding_box = box["padding_box"], content_box = box["content_box"];
	CHECK(margin_box.size.x == doctest::Approx(144));
	CHECK(padding_box.size.x == doctest::Approx(128));
	CHECK(content_box.size.x == doctest::Approx(120));
	CHECK(content_box.position.x == doctest::Approx(border_box.position.x + 6));
	Array margin = box["margin"], border = box["border"], padding = box["padding"];
	CHECK(float(margin[0]) == doctest::Approx(6)); // top, right, bottom, left
	CHECK(float(border[3]) == doctest::Approx(2));
	CHECK(float(padding[1]) == doctest::Approx(4));

	// The matched declarations name the rule and where it is.
	Array matched = d["matched"];
	bool saw_width = false;
	for (int i = 0; i < matched.size(); i++) {
		Dictionary m = matched[i];
		if (String(m["property"]) == "width") {
			saw_width = true;
			CHECK(String(m["selector"]) == ".card");
			CHECK(String(m["file"]) == "res://inspect.html");
			CHECK(int(m["line"]) == 2);
			CHECK(String(m["value"]) == "120px");
		}
	}
	CHECK(saw_width);
	Dictionary source = d["source"];
	CHECK(int(source["line"]) == 5);
	free_view(view);
}

TEST_CASE("[HtmlUI][Tooling][SceneTree][Inspector] edits apply to the running page") {
	HtmlView *view = make_view(PAGE, "res://inspect.html", Size2(400, 300), true);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> title = view->get_element_by_id("title");
	const uint64_t id = Inspector::view_id(view);

	// An inline style.
	Dictionary edit;
	edit["kind"] = "style";
	edit["property"] = "color";
	edit["value"] = "rgb(255, 0, 0)";
	Dictionary result = Inspector::apply_edit(view, title->get_node(), edit);
	CHECK(bool(result["ok"]));
	CHECK(title->get_computed_style("color") == "rgb(255, 0, 0)");

	// A property the engine does not have is refused and changes nothing.
	edit["property"] = "colour";
	result = Inspector::apply_edit(view, title->get_node(), edit);
	CHECK_FALSE(bool(result["ok"]));
	CHECK(String(result["error"]).contains("colour"));

	// A class toggle, an attribute and the text.
	Dictionary cls;
	cls["kind"] = "class";
	cls["name"] = "hot";
	cls["on"] = true;
	CHECK(bool(Inspector::apply_edit(view, a->get_node(), cls)["ok"]));
	CHECK(a->has_class("hot"));
	cls["on"] = false;
	CHECK(bool(Inspector::apply_edit(view, a->get_node(), cls)["ok"]));
	CHECK_FALSE(a->has_class("hot"));
	Dictionary attr;
	attr["kind"] = "attribute";
	attr["name"] = "title";
	attr["value"] = "tip";
	CHECK(bool(Inspector::apply_edit(view, a->get_node(), attr)["ok"]));
	CHECK(a->get_attribute("title") == "tip");
	Dictionary text;
	text["kind"] = "text";
	text["value"] = "Changed";
	CHECK(bool(Inspector::apply_edit(view, title->get_node(), text)["ok"]));
	CHECK(title->get_text_content() == "Changed");

	// A declaration of a matched rule, through the message: the sheet's text is edited in place.
	Array matched = Inspector::serialize_element(view, a->get_node())["matched"];
	Dictionary width_entry;
	for (int i = 0; i < matched.size(); i++) {
		Dictionary m = matched[i];
		if (String(m["property"]) == "width") {
			width_entry = m;
		}
	}
	REQUIRE(!width_entry.is_empty());
	Dictionary rule_edit;
	rule_edit["kind"] = "rule";
	rule_edit["sheet_index"] = width_entry["sheet_index"];
	rule_edit["rule_index"] = width_entry["rule_index"];
	rule_edit["declaration_index"] = width_entry["declaration_index"];
	rule_edit["value"] = "200px";
	Array edit_args;
	edit_args.push_back((int64_t)id);
	edit_args.push_back((int64_t)a->get_node());
	edit_args.push_back(rule_edit);
	Vector<Inspector::Reply> replies;
	Inspector::handle_message("edit", edit_args, replies);
	Array ok_args = first_reply_args(replies, "edit_result");
	REQUIRE(ok_args.size() == 4);
	CHECK(bool(ok_args[2]));
	CHECK(a->get_computed_style("width") == "200px");
	CHECK(view->get_element_by_id("b")->get_computed_style("width") == "200px"); // the rule is shared by both cards
	// And the element is sent back for the panes to refresh.
	CHECK(!first_reply_args(replies, "element").is_empty());
	free_view(view);
}

TEST_CASE("[HtmlUI][Tooling][SceneTree][Inspector] picking the element under a point") {
	HtmlView *view = make_view(PAGE, "res://inspect.html", Size2(400, 300), true);
	view->set_position(Point2(50, 20));
	view->update_now();
	Ref<HtmlElement> title = view->get_element_by_id("title");
	Ref<HtmlElement> b = view->get_element_by_id("b");

	const Rect2 title_rect = title->get_bounding_rect();
	CHECK(Inspector::pick(view, title_rect.get_center()) == title->get_node());
	CHECK(Inspector::pick(view, b->get_bounding_rect().get_center()) == b->get_node());

	// Through the window: the view sits at (50, 20) there.
	HtmlView *picked_view = nullptr;
	NodeId picked = INVALID_NODE;
	CHECK(Inspector::pick_global(title_rect.get_center() + Point2(50, 20), picked_view, picked));
	CHECK(picked_view == view);
	CHECK(picked == title->get_node());
	CHECK_FALSE(Inspector::pick_global(Point2(10, 10), picked_view, picked)); // outside every view

	// The same as a message.
	Vector<Inspector::Reply> replies;
	Array at;
	at.push_back(Point2(title_rect.get_center() + Point2(50, 20)));
	Inspector::handle_message("pick_at", at, replies);
	Array picked_args = first_reply_args(replies, "picked");
	REQUIRE(picked_args.size() == 2);
	CHECK(int64_t(picked_args[0]) == (int64_t)Inspector::view_id(view));
	CHECK(int64_t(picked_args[1]) == (int64_t)title->get_node());
	free_view(view);
}

TEST_CASE("[HtmlUI][Tooling][SceneTree][Inspector] the highlight is drawn by the view and follows the element") {
	HtmlView *view = make_view(PAGE, "res://inspect.html", Size2(400, 300), true);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Dictionary box;
	REQUIRE(view->get_box_model(a->get_node(), box));
	view->highlight_element(a);
	Vector<Inspector::Reply> replies;
	Array select;
	select.push_back((int64_t)Inspector::view_id(view));
	select.push_back((int64_t)a->get_node());
	Inspector::handle_message("select", select, replies);
	view->clear_highlight();
	// An element without a box (display: none) has no box model.
	a->set_style("display", "none");
	view->update_now();
	CHECK_FALSE(view->get_box_model(a->get_node(), box));
	free_view(view);
}

// ---- The profiler's counters ----

TEST_CASE("[HtmlUI][Tooling][Profiler] the update stats count what an update restyled and laid out again") {
	String html = "<body style='margin:0'>";
	for (int i = 0; i < 30; i++) {
		html += "<div class=row id=r" + itos(i) + " style='height:10px'><span>" + itos(i) + "</span></div>";
	}
	html += "</body>";
	HtmlView *view = make_view(html);
	Dictionary first = view->get_update_stats();
	CHECK(int(first["elements"]) == view->query_selector_all("*").size());
	CHECK(int(first["boxes"]) > 60);
	CHECK(int(first["restyled_elements"]) >= 60); // the first update styles everything
	CHECK(bool(first["laid_out"]));
	CHECK(int(first["canvas_items"]) >= 1);
	CHECK(int(first["display_ops"]) > 0);
	CHECK(int64_t(first["total"]) >= 0);

	// A colour change on one element restyles one element and lays nothing out.
	view->get_element_by_id("r7")->set_style("color", "red");
	view->update_now();
	Dictionary colour = view->get_update_stats();
	CHECK(int(colour["restyled_elements"]) <= 3);
	CHECK(int(colour["relaid_boxes"]) == 0);
	CHECK(int64_t(colour["update_serial"]) > int64_t(first["update_serial"]));

	// A height change lays out again, but not the 30 rows: the incremental path keeps the boxes that did not change.
	view->get_element_by_id("r7")->set_style("height", "20px");
	view->update_now();
	Dictionary height = view->get_update_stats();
	CHECK(bool(height["laid_out"]));
	CHECK_FALSE(bool(height["full_layout"]));
	CHECK(int(height["relaid_boxes"]) > 0);
	CHECK(int(height["relaid_boxes"]) < int(height["boxes"]) / 2);

	// A resize lays out again from the root (the boxes that are asked what they were asked before answer from the cache, task 379).
	view->set_size(Size2(300, 300));
	view->update_now();
	Dictionary resized = view->get_update_stats();
	CHECK(bool(resized["laid_out"]));
	CHECK(int(resized["relaid_boxes"]) > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tooling][SceneTree][Profiler] stats go out for every view while profiling") {
	HtmlView *one = make_view("<p>one</p>", "res://one.html", Size2(100, 100), true);
	HtmlView *two = make_view("<p>two</p>", "res://two.html", Size2(100, 100), true);
	Array stats = Inspector::collect_stats();
	int found = 0;
	for (int i = 0; i < stats.size(); i++) {
		Dictionary s = stats[i];
		uint64_t id = (int64_t)s["view"];
		if (id == Inspector::view_id(one) || id == Inspector::view_id(two)) {
			found++;
			CHECK(s.has("style"));
			CHECK(s.has("layout"));
			CHECK(s.has("paint"));
			CHECK(s.has("restyled_elements"));
			CHECK(s.has("dom_version"));
		}
	}
	CHECK(found == 2);
	free_view(one);
	free_view(two);
}

// ---- Overdraw ----

TEST_CASE("[HtmlUI][Tooling][ForcedState] set_forced_state holds :hover, :active and :focus on an element and lets go") {
	HtmlView *view = make_view("<style>#a:hover { color: red; } #a:hover #b { width: 50px; } #b:active { height: 30px; } #b:focus { margin-left: 7px; } #a:focus-within { margin-top: 9px; }</style>"
							   "<div id=a><p id=b>x</p></div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	CHECK(a->get_computed_style("color") != "rgb(255, 0, 0)");
	// :hover on b is held on its ancestor a too, as a real pointer does.
	view->set_forced_state(b, true, false, false);
	view->update_now();
	CHECK(a->get_computed_style("color") == "rgb(255, 0, 0)");
	CHECK(b->get_computed_style("width") == "50px");
	CHECK(b->get_computed_style("height") != "30px");
	Dictionary forced = view->get_forced_state();
	CHECK(bool(forced["hover"]));
	CHECK_FALSE(bool(forced["active"]));
	// :active and :focus: focus-within on the ancestor too.
	view->set_forced_state(b, false, true, true);
	view->update_now();
	CHECK(a->get_computed_style("color") != "rgb(255, 0, 0)"); // hover let go
	CHECK(b->get_computed_style("height") == "30px");
	CHECK(b->get_computed_style("margin-left") == "7px");
	CHECK(a->get_computed_style("margin-top") == "9px");
	// Another element: the first is let go.
	view->set_forced_state(a, true, false, false);
	view->update_now();
	CHECK(b->get_computed_style("height") != "30px");
	CHECK(b->get_computed_style("margin-left") != "7px");
	CHECK(a->get_computed_style("color") == "rgb(255, 0, 0)");
	// Nothing held.
	view->set_forced_state(Ref<HtmlElement>(), false, false, false);
	view->update_now();
	CHECK(a->get_computed_style("color") != "rgb(255, 0, 0)");
	CHECK(int64_t(view->get_forced_state()["node"]) == -1);
	// The held state survives the page restyling for other reasons.
	view->set_forced_state(b, true, false, false);
	a->set_style("padding", "2px");
	view->update_now();
	CHECK(b->get_computed_style("width") == "50px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tooling][Overdraw] layers are counted per cell, clips and transparent boxes honoured") {
	// B sits inside A: A's area is one layer, B's two.
	HtmlView *view = make_view("<body style='margin:0'><div style='position:absolute;left:0;top:0;width:100px;height:100px;background:red'><div style='position:absolute;left:50px;top:50px;width:50px;height:50px;background:blue'></div></div>"
							   "<div style='position:absolute;left:200px;top:0;width:100px;height:100px'></div></body>");
	OverdrawResult result;
	compute_overdraw(view->get_layout_tree(), view->get_display_list(), Size2(400, 300), 5, result);
	CHECK(result.max_layers == 2);
	CHECK(result.covered_area == 10000); // the transparent box at x=200 paints nothing
	CHECK(result.layer_area == 12500);
	CHECK(result.overdrawn_area == 2500);
	CHECK(result.average_layers() == doctest::Approx(1.25));
	bool single = false, doubled = false;
	for (const OverdrawRect &r : result.rects) {
		if (r.rect.has_point(Point2(10, 10))) {
			single = r.layers == 1;
		}
		if (r.rect.has_point(Point2(75, 75))) {
			doubled = r.layers == 2;
		}
		CHECK(r.rect.position.x < 100);
	}
	CHECK(single);
	CHECK(doubled);
	memdelete(view);

	// A child that overflows a clipping parent only counts inside it.
	view = make_view("<body style='margin:0'><div style='overflow:hidden;width:100px;height:100px;background:red'><div style='width:300px;height:300px;background:blue'></div></div></body>");
	compute_overdraw(view->get_layout_tree(), view->get_display_list(), Size2(400, 300), 5, result);
	CHECK(result.covered_area == 10000);
	CHECK(result.max_layers == 2);
	memdelete(view);

	// The colours go from blue through green and yellow to red.
	CHECK(overdraw_color(0).a == 0.0f);
	CHECK(overdraw_color(1) != overdraw_color(2));
	CHECK(overdraw_color(5) == overdraw_color(9));
}

TEST_CASE("[HtmlUI][Tooling][Overdraw] the view keeps the map while the mode is on") {
	HtmlView *view = make_view("<body style='margin:0'><div style='width:100px;height:100px;background:red'><div style='width:50px;height:50px;background:blue'></div></div></body>");
	CHECK(view->get_overdraw().max_layers == 0);
	view->set_debug_draw(HtmlView::DEBUG_DRAW_OVERDRAW);
	CHECK(view->get_overdraw().max_layers == 2);
	Dictionary stats = view->get_update_stats();
	CHECK(int(stats["overdraw_max_layers"]) == 2);
	// An edit that stacks a third layer shows up on the next update.
	Ref<HtmlElement> inner = view->query_selector("div div");
	inner->set_style("box-shadow", "0 0 0 4px black");
	view->update_now();
	CHECK(view->get_overdraw().max_layers == 3);
	view->set_debug_draw(HtmlView::DEBUG_DRAW_NONE);
	CHECK(view->get_overdraw().max_layers == 0);
	memdelete(view);
}

// ---- Paint flashing ----

TEST_CASE("[HtmlUI][Tooling][PaintFlash] only the regions an update drew again flash, and they fade") {
	// The second block is in its own layer (opacity), so a change to the first leaves its canvas item alone.
	HtmlView *view = make_view("<body style='margin:0'><div id=a style='width:100px;height:40px;background:red'></div>"
							   "<div style='opacity:0.5;position:absolute;left:0;top:200px'><div id=b style='width:100px;height:40px;background:blue'></div></div></body>");
	view->set_debug_draw(HtmlView::DEBUG_DRAW_PAINT_FLASH);
	view->update_now();
	CHECK(!view->get_paint_flashes().is_empty()); // the first paint is a whole repaint
	view->process_frame_for_test(1.0); // longer than a flash lasts
	CHECK(view->get_paint_flashes().is_empty());

	view->get_element_by_id("a")->set_style("background", "green");
	view->update_now();
	const Vector<Rect2> flashes = view->get_paint_flashes();
	REQUIRE(!flashes.is_empty());
	bool over_a = false, over_b = false;
	for (const Rect2 &r : flashes) {
		over_a = over_a || r.has_point(Point2(50, 20));
		over_b = over_b || r.has_point(Point2(50, 220));
	}
	CHECK(over_a);
	CHECK_FALSE(over_b);

	// Nothing changed: nothing flashes after the fade.
	view->process_frame_for_test(1.0);
	view->update_now();
	CHECK(view->get_paint_flashes().is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tooling][Overdraw][PaintFlash] rects follow the layers around an op: a CSS transform, an offscreen picture, a clip") {
	// A 100x100 box scaled by 2 about its top left corner, with a 10x10 child at its corner: it covers 20x20 on screen.
	HtmlView *view = make_view("<body style='margin:0'><div id=t style='position:absolute;left:100px;top:100px;width:100px;height:100px;transform-origin:0 0;transform:scale(2);background:red'>"
							   "<div id=c style='width:10px;height:10px;background:blue'></div></div></body>");
	OverdrawResult result;
	compute_overdraw(view->get_layout_tree(), view->get_display_list(), Size2(400, 400), 5, result);
	CHECK(result.covered_area == 40000); // 200 x 200 on screen
	CHECK(result.overdrawn_area == 400); // the child, 20 x 20 on screen
	memdelete(view);

	// The same box in an offscreen picture (mix-blend-mode): the viewport layer's transform used to be left out.
	view = make_view("<body style='margin:0'><div id=t style='position:absolute;left:100px;top:100px;width:100px;height:100px;transform-origin:0 0;transform:scale(2);mix-blend-mode:multiply;background:red'>"
					 "<div id=c style='width:10px;height:10px;background:blue'></div></div></body>");
	compute_overdraw(view->get_layout_tree(), view->get_display_list(), Size2(400, 400), 5, result);
	CHECK(result.covered_area == 40000);
	CHECK(result.overdrawn_area == 400);
	memdelete(view);

	// Paint flashing: what an update draws again is where it is on screen, not where the transform's input is.
	view = make_view("<body style='margin:0'><div id=t style='position:absolute;left:100px;top:100px;width:100px;height:100px;transform-origin:0 0;transform:scale(2);background:red'>"
					 "<div id=c style='width:10px;height:10px;background:blue'></div></div></body>");
	view->set_debug_draw(HtmlView::DEBUG_DRAW_PAINT_FLASH);
	view->update_now();
	view->process_frame_for_test(1.0);
	view->get_element_by_id("c")->set_style("background", "green");
	view->update_now();
	bool on_screen = false;
	for (const Rect2 &r : view->get_paint_flashes()) {
		on_screen = on_screen || (r.has_point(Point2(115, 115)) && r.size.x < 30.0f);
	}
	CHECK(on_screen); // the child, 10 px scaled to 20 (100..120): not its unscaled 10 px
	for (const Rect2 &r : view->get_paint_flashes()) {
		CHECK_FALSE(r.has_point(Point2(5, 5)));
	}
	memdelete(view);

	// The same through a viewport layer (mix-blend-mode) and a clip.
	view = make_view("<body style='margin:0'><div id=t style='position:absolute;left:100px;top:100px;width:100px;height:100px;transform-origin:0 0;transform:scale(2);mix-blend-mode:multiply;overflow:hidden;background:red'>"
					 "<div id=c style='width:10px;height:10px;background:blue'></div></div></body>");
	view->set_debug_draw(HtmlView::DEBUG_DRAW_PAINT_FLASH);
	view->update_now();
	view->process_frame_for_test(1.0);
	view->get_element_by_id("c")->set_style("background", "green");
	view->update_now();
	bool scaled = false;
	for (const Rect2 &r : view->get_paint_flashes()) {
		scaled = scaled || (r.has_point(Point2(115, 115)) && r.size.x < 30.0f);
		CHECK_FALSE(r.has_point(Point2(5, 5)));
	}
	CHECK(scaled);
	memdelete(view);
}

} // namespace TestHtmlUITooling
