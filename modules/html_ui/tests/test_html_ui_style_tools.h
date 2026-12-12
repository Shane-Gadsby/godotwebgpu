/**************************************************************************/
/*  test_html_ui_style_tools.h                                            */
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

#include "test_html_ui_styles_pane.h"

#include "core/object/callable_mp.h"

#include "modules/html_ui/editor/style_tools.h"

// What the Styles pane took over from the browsers' dev tools in task 282: stepping a number with the arrow keys, why a declaration
// lost and what its selector weighs, Copy, "used by N elements", and the line diff of the Changes tab.

namespace TestHtmlUIStyleTools {

using namespace HtmlUI;
using namespace TestHtmlUIStylesPane;

TEST_CASE("[HtmlUI][Tooling][EditorTools][StyleTools] stepping changes the number nearest the caret and keeps its unit") {
	int caret = 0;
	CHECK(StyleTools::step_value("10px", 4, 1, &caret) == "11px");
	CHECK(caret == 2);
	CHECK(StyleTools::step_value("10px", 0, -10) == "0px");
	CHECK(StyleTools::step_value("0.5", 3, 0.1) == "0.6");
	CHECK(StyleTools::step_value("0.3", 3, 0.1) == "0.4"); // No 0.30000000000000004.
	CHECK(StyleTools::step_value("-3px", 0, 1) == "-2px");
	CHECK(StyleTools::step_value("1.5em", 2, 1) == "2.5em");
	CHECK(StyleTools::step_value("50%", 1, 100) == "150%");
	CHECK(StyleTools::step_value("12", 0, 1) == "13");
	// Several numbers: the one the caret touches.
	CHECK(StyleTools::step_value("4px 8px", 1, 1) == "5px 8px");
	CHECK(StyleTools::step_value("4px 8px", 6, 1) == "4px 9px");
	CHECK(StyleTools::step_value("4px 8px", 7, 1) == "4px 9px");
	CHECK(StyleTools::step_value("calc(100% - 20px)", 17, 1) == "calc(100% - 21px)");
	CHECK(StyleTools::step_value("rgb(1, 2, 3)", 7, 5) == "rgb(1, 7, 3)");
	CHECK(StyleTools::step_value("0 0 6px rgba(0, 0, 0, 0.4)", 0, 1) == "1 0 6px rgba(0, 0, 0, 0.4)");
	// What has no number, or only the digits of a name or a colour, stays as it is.
	CHECK(StyleTools::step_value("auto", 2, 1) == "auto");
	CHECK(StyleTools::step_value("#e3a", 2, 1) == "#e3a");
	CHECK(StyleTools::step_value("h1", 1, 1) == "h1");
	CHECK(StyleTools::step_value("var(--space-2)", 10, 1) == "var(--space-2)");
	CHECK(StyleTools::step_value("", 0, 1) == "");
}

class Edits : public Object {
	GDCLASS(Edits, Object);

public:
	Vector<String> values;
	void got(const Dictionary &p_edit) { values.push_back(String(p_edit["kind"]) + ":" + String(p_edit["value"])); }
	static void _bind_methods() {}
};

static Dictionary decl(const String &p_property, const String &p_value, bool p_overridden = false, bool p_disabled = false, bool p_important = false) {
	Dictionary d;
	d["property"] = p_property;
	d["value"] = p_value;
	d["overridden"] = p_overridden;
	d["disabled"] = p_disabled;
	d["important"] = p_important;
	return d;
}

static Dictionary rule(const String &p_kind, const String &p_selector, int p_a, int p_b, int p_c, const Array &p_decls, bool p_inherited = false) {
	Dictionary r;
	r["kind"] = p_kind;
	r["selector"] = p_selector;
	r["specificity"] = int64_t((p_a << 20) | (p_b << 10) | p_c);
	r["decls"] = p_decls;
	r["inherited"] = p_inherited;
	return r;
}

static Array section(const Array &p_rules) {
	Dictionary s;
	s["rules"] = p_rules;
	Array out;
	out.push_back(s);
	return out;
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][StyleTools] a struck declaration says what beat it, and a winner what its selector weighs") {
	CHECK(StyleTools::specificity_text((1 << 20) | (2 << 10) | 3) == "1, 2, 3");
	Array lost_decls;
	lost_decls.push_back(decl("color", "red", true));
	Array win_decls;
	win_decls.push_back(decl("color", "blue"));
	Array sections = section(Array({ rule("style", "#id", 1, 0, 0, win_decls), rule("style", ".card", 0, 1, 0, lost_decls) }));
	const Dictionary loser = Dictionary(Array(Dictionary(sections[0])["rules"])[1]);
	const Dictionary winner = Dictionary(Array(Dictionary(sections[0])["rules"])[0]);
	const String lost = StyleTools::declaration_tooltip(loser, Dictionary(Array(loser["decls"])[0]), sections);
	CHECK(lost.contains(".card, specificity (0, 1, 0)"));
	CHECK(lost.contains("Overridden by #id: its specificity (1, 0, 0) is higher."));
	const String won = StyleTools::declaration_tooltip(winner, Dictionary(Array(winner["decls"])[0]), sections);
	CHECK(won == "#id, specificity (1, 0, 0).");

	// The same specificity: the later rule wins. !important and a style attribute say so.
	Array same = section(Array({ rule("style", ".b", 0, 1, 0, win_decls), rule("style", ".a", 0, 1, 0, lost_decls) }));
	const Dictionary same_loser = Dictionary(Array(Dictionary(same[0])["rules"])[1]);
	CHECK(StyleTools::declaration_tooltip(same_loser, Dictionary(Array(same_loser["decls"])[0]), same).contains("the same specificity, and it comes later"));
	Array important_decls;
	important_decls.push_back(decl("color", "blue", false, false, true));
	Array imp = section(Array({ rule("style", ".b", 0, 0, 1, important_decls), rule("style", "#a", 1, 0, 0, lost_decls) }));
	const Dictionary imp_loser = Dictionary(Array(Dictionary(imp[0])["rules"])[1]);
	CHECK(StyleTools::declaration_tooltip(imp_loser, Dictionary(Array(imp_loser["decls"])[0]), imp).contains("Overridden by !important in .b."));
	Array inl = section(Array({ rule("inline", "element.style", 0, 0, 0, win_decls), rule("style", ".a", 0, 1, 0, lost_decls) }));
	const Dictionary inl_loser = Dictionary(Array(Dictionary(inl[0])["rules"])[1]);
	CHECK(StyleTools::declaration_tooltip(inl_loser, Dictionary(Array(inl_loser["decls"])[0]), inl).contains("style attribute"));
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][StyleTools] Copy writes a rule, or the element's winning declarations, as CSS") {
	Array decls;
	decls.push_back(decl("color", "red"));
	decls.push_back(decl("margin", "1px", false, true));
	decls.push_back(decl("width", "5px", false, false, true));
	const Dictionary r = rule("style", ".card", 0, 1, 0, decls);
	CHECK(StyleTools::rule_text(r) == ".card {\n\tcolor: red;\n\t/* margin: 1px; */\n\twidth: 5px !important;\n}\n");

	Array lost;
	lost.push_back(decl("color", "green", true));
	Array ua;
	ua.push_back(decl("display", "block"));
	const Array sections = section(Array({ r, rule("style", ".other", 0, 1, 0, lost), rule("ua", "div", 0, 0, 1, ua) }));
	CHECK(StyleTools::own_declarations_text(sections) == "color: red;\nwidth: 5px !important;\n");
	CHECK(StyleTools::own_declarations_text(Array()).is_empty());
}

TEST_CASE("[HtmlUI][Tooling][EditorTools][StyleTools] the diff lists the changed lines with their neighbours") {
	CHECK(StyleTools::diff_lines("a\nb", "a\nb").is_empty());
	const Vector<StyleDiffLine> d = StyleTools::diff_lines("l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8", "l1\nl2\nl3\nCHANGED\nl5\nl6\nl7\nl8", 1);
	String text;
	for (const StyleDiffLine &l : d) {
		text += String::chr(l.kind) + l.text + "|";
	}
	CHECK(text == " l3|-l4|+CHANGED| l5|");
	CHECK(d[1].old_line == 4);
	CHECK(d[2].new_line == 4);
	// An added line in the middle of a long file, and a removed one at the end.
	const Vector<StyleDiffLine> added = StyleTools::diff_lines("a\nb\nc", "a\nX\nb\nc", 0);
	REQUIRE(added.size() == 1);
	CHECK(added[0].kind == '+');
	CHECK(added[0].new_line == 2);
	CHECK(added[0].old_line == 0);
	const Vector<StyleDiffLine> removed = StyleTools::diff_lines("a\nb\nc", "a\nb", 0);
	REQUIRE(removed.size() == 1);
	CHECK(removed[0].kind == '-');
	CHECK(removed[0].text == "c");
	// Two separate changes.
	const Vector<StyleDiffLine> two = StyleTools::diff_lines("1\n2\n3\n4\n5", "1\nB\n3\nD\n5", 0);
	CHECK(two.size() == 4);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools][StyleTools] the pane steps a number with the arrow keys, says why a declaration lost, and copies") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	HtmlUIStylesPane *pane = memnew(HtmlUIStylesPane);
	SceneTree::get_singleton()->get_root()->add_child(pane);
	Dictionary win = decl("color", "blue");
	win["editable"] = true;
	Dictionary lost = decl("color", "red", true);
	lost["editable"] = true;
	Dictionary width = decl("width", "10px");
	width["editable"] = true;
	Array win_decls;
	win_decls.push_back(win);
	win_decls.push_back(width);
	Array lost_decls;
	lost_decls.push_back(lost);
	Dictionary strong = rule("style", "#a", 1, 0, 0, win_decls);
	Dictionary weak = rule("style", ".a", 0, 1, 0, lost_decls);
	for (Dictionary *r : { &strong, &weak }) {
		(*r)["editable"] = true;
		(*r)["key"] = String((*r)["selector"]);
		(*r)["location"] = "x.css:1";
		(*r)["file"] = "res://x.css";
		(*r)["line"] = 1;
	}
	strong["used_by"] = 3;
	Dictionary own;
	own["title"] = String();
	own["inherited"] = false;
	own["rules"] = Array({ strong, weak });
	pane->set_sections(Array({ own }));

	CHECK(pane->test_get_tooltip(".a", "color").contains("Overridden by #a: its specificity (1, 0, 0) is higher."));
	CHECK(pane->test_get_tooltip("#a", "color") == "#a, specificity (1, 0, 0).");
	CHECK(pane->test_copy_rule("#a").contains("#a {\n\tcolor: blue;\n\twidth: 10px;\n}"));
	CHECK(pane->test_copy_all() == "color: blue;\nwidth: 10px;\n");

	// A step is an edit of the value, as if typed and entered.
	Edits *edits = memnew(Edits);
	pane->connect("style_op", callable_mp(edits, &Edits::got));
	REQUIRE(pane->test_step("#a", "width", 1));
	REQUIRE(pane->test_step("#a", "width", -10));
	REQUIRE(edits->values.size() == 2);
	CHECK(edits->values[0] == "set_value:11px");
	CHECK(edits->values[1] == "set_value:1px");
	CHECK_FALSE(pane->test_step("#a", "color", 1)); // A word with no number.
	memdelete(edits);
	pane->get_parent()->remove_child(pane);
	memdelete(pane);
}

} // namespace TestHtmlUIStyleTools

#endif // TOOLS_ENABLED
