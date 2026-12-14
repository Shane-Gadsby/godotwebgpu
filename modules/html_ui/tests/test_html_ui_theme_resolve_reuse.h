/**************************************************************************/
/*  test_html_ui_theme_resolve_reuse.h                                    */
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

#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/theme/theme_stylesheet.h"
#include "modules/html_ui/view/css_style_sheet.h"

// A runtime variable that moves makes the Theme evaluate again only the types whose rules use it (task 326): the others keep the items
// of the last resolve. The result must be what a full resolve of the same sheet and overrides gives, whatever the rules look like.

namespace TestHtmlUIThemeResolveReuse {

using namespace HtmlUI;

static Ref<Theme> make_theme(const String &p_css, Ref<CssStyleSheet> *r_sheet = nullptr) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(p_css);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(sheet);
	if (r_sheet) {
		*r_sheet = sheet;
	}
	return theme;
}

static const char *SHEET =
		":root { --a: #ff0000; --b: #00ff00; --derived: var(--b); --pad: 4px; }\n"
		"Button { background: var(--a); border-radius: 3px; padding: var(--pad); }\n"
		"Button:hover { background: #ffffff; }\n"
		"Button.danger { background: var(--a); color: yellow; }\n"
		"Label { color: var(--derived); }\n"
		"LineEdit { color: #123456; background: #202020; }\n"
		"Panel { background: #303030; padding: 6px; }\n"
		".card { background: var(--a); }\n"
		"div { color: var(--a); }\n";

static Color flat_bg(const Ref<Theme> &p_theme, const String &p_name, const String &p_type) {
	Ref<StyleBoxFlat> box = p_theme->get_stylebox(p_name, p_type);
	REQUIRE(box.is_valid());
	return box->get_bg_color();
}

// Every item of both themes, as text: a colour, a number, a box's colour, border and margins.
static String describe(const Ref<Theme> &p_theme) {
	String out;
	List<StringName> types;
	p_theme->get_type_list(&types);
	Vector<String> lines;
	for (const StringName &type : types) {
		List<StringName> names;
		p_theme->get_color_list(type, &names);
		for (const StringName &n : names) {
			lines.push_back(vformat("color %s/%s %s", type, n, p_theme->get_color(n, type).to_html()));
		}
		names.clear();
		p_theme->get_constant_list(type, &names);
		for (const StringName &n : names) {
			lines.push_back(vformat("constant %s/%s %d", type, n, p_theme->get_constant(n, type)));
		}
		names.clear();
		p_theme->get_stylebox_list(type, &names);
		for (const StringName &n : names) {
			Ref<StyleBoxFlat> flat = p_theme->get_stylebox(n, type);
			if (flat.is_valid()) {
				lines.push_back(vformat("box %s/%s %s r%d m%f", type, n, flat->get_bg_color().to_html(), flat->get_corner_radius(CORNER_TOP_LEFT), flat->get_content_margin(SIDE_LEFT)));
			} else {
				lines.push_back(vformat("box %s/%s other", type, n));
			}
		}
	}
	lines.sort();
	for (const String &l : lines) {
		out += l + "\n";
	}
	return out;
}

// What a theme made in one go gives for the same sheet and overrides.
static String fresh_with(const String &p_css, const HashMap<String, Variant> &p_overrides) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(p_css);
	Ref<Theme> theme;
	theme.instantiate();
	for (const KeyValue<String, Variant> &E : p_overrides) {
		theme->set_stylesheet_variable_override(E.key, E.value);
	}
	theme->set_stylesheet(sheet);
	return describe(theme);
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a runtime variable evaluates again only the types whose rules use it") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(SHEET, &sheet);
	const ThemeStylesheet::ResolveStats first = ThemeStylesheet::get_last_resolve_stats(sheet);
	REQUIRE(first.known);
	CHECK(first.reused == 0);
	CHECK(first.evaluated >= 5); // Button, Button.danger, Label, LineEdit, Panel

	HashMap<String, Variant> overrides;
	// --a is used by Button and Button.danger (and by rules no stand-in can match: .card, div).
	overrides["--a"] = Color::html("#0000ff");
	theme->set_stylesheet_variable_override("--a", Color::html("#0000ff"));
	ThemeStylesheet::ResolveStats stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == 2);
	CHECK(stats.reused == first.evaluated - 2);
	CHECK(flat_bg(theme, "normal", "Button").is_equal_approx(Color::html("#0000ff")));
	CHECK(flat_bg(theme, "normal", "danger").is_equal_approx(Color::html("#0000ff")));
	CHECK(theme->get_color("font_color", "Label").is_equal_approx(Color::html("#00ff00")));
	CHECK(theme->get_color("font_color", "LineEdit").is_equal_approx(Color::html("#123456")));
	CHECK(describe(theme) == fresh_with(SHEET, overrides));

	// --b reaches Label through --derived, a custom property made from it.
	overrides["--b"] = Color::html("#ffff00");
	theme->set_stylesheet_variable_override("--b", Color::html("#ffff00"));
	stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == 1);
	CHECK(theme->get_color("font_color", "Label").is_equal_approx(Color::html("#ffff00")));
	CHECK(describe(theme) == fresh_with(SHEET, overrides));

	// --pad is a length in Button's padding: its content margins follow.
	overrides["--pad"] = String("9px");
	theme->set_stylesheet_variable_override("--pad", "9px");
	stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == 2); // Button and its variation: a Button rule reaches both stand-ins
	CHECK(describe(theme) == fresh_with(SHEET, overrides));

	// Clearing an override is a change too.
	theme->clear_stylesheet_variable_override("--a");
	overrides.erase("--a");
	stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == 2);
	CHECK(flat_bg(theme, "normal", "Button").is_equal_approx(Color::html("#ff0000")));
	CHECK(describe(theme) == fresh_with(SHEET, overrides));

	// The same value again moves nothing, and a reload of the sheet reads everything again.
	theme->reload_stylesheet();
	stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.reused == 0);
	CHECK(describe(theme) == fresh_with(SHEET, overrides));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a variable a rule that reaches any element uses makes every type evaluate again") {
	const String css =
			":root { --a: #ff0000; color: var(--a); }\n"
			"Button { background: #202020; }\n"
			"Label { background: #303030; }\n";
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(css, &sheet);
	const int count = ThemeStylesheet::get_last_resolve_stats(sheet).evaluated;
	theme->set_stylesheet_variable_override("--a", Color::html("#00ff00"));
	const ThemeStylesheet::ResolveStats stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == count);
	CHECK(stats.reused == 0);

	// A selector with :is() or :not() in the subject, a nested rule and a bare class that a variation names are as wide.
	const String wide =
			":root { --a: #ff0000; }\n"
			":is(Button, Label) { color: var(--a); }\n"
			"Panel { background: #303030; }\n"
			"Tree { background: #202020; }\n";
	Ref<CssStyleSheet> wide_sheet;
	Ref<Theme> wide_theme = make_theme(wide, &wide_sheet);
	wide_theme->set_stylesheet_variable_override("--a", Color::html("#00ff00"));
	CHECK(ThemeStylesheet::get_last_resolve_stats(wide_sheet).reused == 0);
	HashMap<String, Variant> overrides;
	overrides["--a"] = Color::html("#00ff00");
	CHECK(describe(wide_theme) == fresh_with(wide, overrides));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a variable nothing the stand-ins match uses leaves every type as it was") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(SHEET, &sheet);
	const int count = ThemeStylesheet::get_last_resolve_stats(sheet).evaluated;
	// Only .card and div use it: no stand-in has that class, and none is a div.
	const String css = String(SHEET).replace("--a: #ff0000;", "--only: #ff0000;").replace("Button { background: var(--a);", "Button { background: #ff0000;").replace("Button.danger { background: var(--a);", "Button.danger { background: #ff0000;").replace(".card { background: var(--a)", ".card { background: var(--only)").replace("div { color: var(--a)", "div { color: var(--only)");
	sheet->set_source(css);
	theme->set_stylesheet_variable_override("--only", Color::html("#0000ff"));
	const ThemeStylesheet::ResolveStats stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == 0);
	CHECK(stats.reused == count);
	HashMap<String, Variant> overrides;
	overrides["--only"] = Color::html("#0000ff");
	CHECK(describe(theme) == fresh_with(css, overrides));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] warnings of a type that is not evaluated again are kept, and a project-wide variable reuses too") {
	const String css =
			":root { --a: #ff0000; }\n"
			"Button { background: var(--a); }\n"
			"Label { color: red; display: flex; }\n";
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(css, &sheet);
	bool had = false;
	for (const String &w : theme->get_stylesheet_warnings()) {
		had = had || w.contains(":3: 'display'");
	}
	REQUIRE(had);
	ThemeDB *db = ThemeDB::get_singleton();
	db->set_style_variable("--a", Color::html("#0000ff"));
	const ThemeStylesheet::ResolveStats stats = ThemeStylesheet::get_last_resolve_stats(sheet);
	CHECK(stats.evaluated == 1);
	CHECK(stats.reused >= 1);
	CHECK(theme->get_color("font_color", "Label").is_equal_approx(Color(1, 0, 0)));
	had = false;
	for (const String &w : theme->get_stylesheet_warnings()) {
		had = had || w.contains(":3: 'display'");
	}
	CHECK(had);
	db->clear_style_variable("--a");
	CHECK(flat_bg(theme, "normal", "Button").is_equal_approx(Color::html("#ff0000")));
}

} // namespace TestHtmlUIThemeResolveReuse
