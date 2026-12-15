/**************************************************************************/
/*  test_html_ui_theme_variants.h                                         */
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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_view.h"

// Theme variants (task 266): ThemeDB::set_theme_variant and the root font scale, what the sheet of a Theme makes of its @media
// (prefers-color-scheme, prefers-contrast) and [data-theme] blocks, and the pages that follow.

namespace TestHtmlUIThemeVariants {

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

// The project theme for the length of a test, and the project-wide state put back after it.
struct Scope {
	Ref<Theme> previous;
	Scope(const Ref<Theme> &p_theme) {
		previous = ThemeDB::get_singleton()->get_project_theme();
		ThemeDB::get_singleton()->set_project_theme(p_theme);
	}
	~Scope() {
		ThemeDB::get_singleton()->set_follow_os_color_scheme(false);
		ThemeDB::get_singleton()->set_theme_variant(String());
		ThemeDB::get_singleton()->set_root_font_scale(1.0f);
		ThemeDB::get_singleton()->set_project_theme(previous);
		ThemeDB::os_dark_mode_reader = nullptr;
	}
};

static bool near_color(const Color &p_a, const Color &p_b) {
	return Math::abs(p_a.r - p_b.r) < 0.01 && Math::abs(p_a.g - p_b.g) < 0.01 && Math::abs(p_a.b - p_b.b) < 0.01;
}

class Listener : public Object {
public:
	Vector<String> variants;
	Vector<float> scales;
	Vector<String> variables;
	void on_variant(const String &p_variant) { variants.push_back(p_variant); }
	void on_scale(float p_scale) { scales.push_back(p_scale); }
	void on_variable(const String &p_name, const Ref<Theme> &) { variables.push_back(p_name); }
};

static const char *SHEET = R"(
:root { --bg: #ffffff; --fg: #111111; --accent: #2255cc; }
@media (prefers-color-scheme: dark) {
	:root { --bg: #101010; --fg: #eeeeee; --accent: #88aaff; }
}
:root[data-theme="high-contrast"] { --bg: #000000; --fg: #ffffff; --accent: #ffff00; --only-hc: #123456; }
[data-theme="colour-blind"] { --accent: #e69f00; }
@media (prefers-contrast: more) { Button { border: 3px solid #ffffff; } }
Button { color: var(--fg); background: var(--bg); }
Label { color: var(--accent); }
[data-theme="colour-blind"] Label { font-size: 30px; }
)";

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a theme's sheet answers to @media and [data-theme] blocks, one call switches them") {
	Ref<Theme> theme = make_theme(SHEET);
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();

	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#111111")));
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#2255cc")));
	CHECK_FALSE(theme->has_stylesheet_variable("--only-hc"));

	const PackedStringArray variants = theme->get_stylesheet_variants();
	CHECK(variants.has("dark"));
	CHECK(variants.has("high-contrast"));
	CHECK(variants.has("colour-blind"));
	CHECK(db->get_theme_variants().has("colour-blind"));

	Listener listener;
	db->connect("theme_variant_changed", callable_mp(&listener, &Listener::on_variant));
	db->connect("style_variable_changed", callable_mp(&listener, &Listener::on_variable));

	db->set_theme_variant("dark");
	CHECK(db->get_theme_variant() == "dark");
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#eeeeee")));
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#88aaff")));
	CHECK(near_color(theme->get_stylesheet_variable("--bg"), Color::html("#101010")));
	CHECK(listener.variants == Vector<String>({ "dark" }));
	CHECK(listener.variables.has("--bg")); // the variables that moved are announced the way a runtime value is
	CHECK(listener.variables.has("--accent"));

	// A variant that is a [data-theme] block, with a variable only it gives.
	db->set_theme_variant("high-contrast");
	CHECK(near_color(theme->get_color("font_color", "Button"), Color(1, 1, 1)));
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#ffff00")));
	CHECK(theme->has_stylesheet_variable("--only-hc"));
	db->set_theme_variant("colour-blind");
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#e69f00")));
	CHECK(theme->get_font_size("font_size", "Label") == 30); // a [data-theme] rule with a context (`[data-theme] Label`)
	CHECK_FALSE(theme->has_stylesheet_variable("--only-hc"));

	// Several words do each of them.
	db->set_theme_variant("dark high-contrast");
	CHECK(db->get_effective_theme_variant() == "dark high-contrast");
	CHECK(near_color(theme->get_stylesheet_variable("--bg"), Color::html("#101010"))); // the dark block, high-contrast has no [data-theme="dark high-contrast"]
	CHECK(theme->has_stylesheet_variable("--accent"));

	db->set_theme_variant(String());
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#111111")));
	CHECK(theme->get_font_size("font_size", "Label") == 16);
	CHECK(listener.variants == Vector<String>({ "dark", "high-contrast", "colour-blind", "dark high-contrast", "" }));

	// Setting the same variant again says nothing.
	listener.variants.clear();
	db->set_theme_variant("");
	CHECK(listener.variants.is_empty());
	db->disconnect("theme_variant_changed", callable_mp(&listener, &Listener::on_variant));
	db->disconnect("style_variable_changed", callable_mp(&listener, &Listener::on_variable));
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a runtime value still wins over a variant's, and the Controls follow") {
	Ref<Theme> theme = make_theme(SHEET);
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	Control *holder = memnew(Control);
	holder->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	Label *label = memnew(Label);
	holder->add_child(label);
	CHECK(near_color(label->get_theme_color("font_color"), Color::html("#2255cc")));
	db->set_theme_variant("dark");
	MessageQueue::get_singleton()->flush();
	CHECK(near_color(label->get_theme_color("font_color"), Color::html("#88aaff")));
	db->set_style_variable("--accent", Color::html("#ff0000"));
	MessageQueue::get_singleton()->flush();
	CHECK(near_color(label->get_theme_color("font_color"), Color(1, 0, 0)));
	db->set_theme_variant("high-contrast");
	MessageQueue::get_singleton()->flush();
	CHECK(near_color(label->get_theme_color("font_color"), Color(1, 0, 0)));
	db->clear_style_variable("--accent");
	MessageQueue::get_singleton()->flush();
	CHECK(near_color(label->get_theme_color("font_color"), Color::html("#ffff00")));
	memdelete(holder);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] the root font scale scales rem and the default font size of a sheet's theme") {
	Ref<Theme> theme = make_theme("html { font-size: 16px; }\nButton { font-size: 1rem; }\nLabel { font-size: 14px; }\nLineEdit { font-size: 0.875rem; }\n:root { --gap: 1rem; --edge: 4px; }\n");
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	Listener listener;
	db->connect("root_font_scale_changed", callable_mp(&listener, &Listener::on_scale));
	db->connect("style_variable_changed", callable_mp(&listener, &Listener::on_variable));

	CHECK(theme->get_font_size("font_size", "Button") == 16);
	CHECK(theme->get_default_font_size() == 16);
	CHECK((double)theme->get_stylesheet_variable("--gap") == 16.0);

	db->set_root_font_scale(1.5f);
	CHECK(db->get_root_font_scale() == 1.5f);
	CHECK(theme->get_font_size("font_size", "Button") == 24); // 1rem
	CHECK(theme->get_font_size("font_size", "LineEdit") == 21); // 0.875rem
	CHECK(theme->get_font_size("font_size", "Label") == 21); // 14px, text size scales
	CHECK(theme->get_default_font_size() == 24);
	CHECK((double)theme->get_stylesheet_variable("--gap") == 24.0); // the same text, another value
	CHECK((double)theme->get_stylesheet_variable("--edge") == 4.0);
	CHECK(listener.scales == Vector<float>({ 1.5f }));
	CHECK(listener.variables.has("--gap")); // linked properties follow through the variable signal
	CHECK_FALSE(listener.variables.has("--edge"));

	ERR_PRINT_OFF;
	db->set_root_font_scale(-1.0f);
	ERR_PRINT_ON;
	CHECK(db->get_root_font_scale() == 1.5f);
	db->set_root_font_scale(10.0f);
	CHECK(db->get_root_font_scale() == 4.0f);

	db->set_root_font_scale(1.0f);
	CHECK(theme->get_font_size("font_size", "Button") == 16);
	CHECK(theme->get_default_font_size() == 16);
	db->disconnect("root_font_scale_changed", callable_mp(&listener, &Listener::on_scale));
	db->disconnect("style_variable_changed", callable_mp(&listener, &Listener::on_variable));
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a sheet with no root font size gets the project's default size, scaled") {
	Ref<Theme> theme = make_theme("Button { color: red; }\n");
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	const int base = db->get_fallback_font_size();
	CHECK(theme->get_default_font_size() <= 0);
	db->set_root_font_scale(2.0f);
	CHECK(theme->get_default_font_size() == base * 2);
	db->set_root_font_scale(1.0f);
	CHECK(theme->get_default_font_size() <= 0);
	// A default size the theme was given by hand is its own.
	theme->set_default_font_size(20);
	db->set_root_font_scale(2.0f);
	CHECK(theme->get_default_font_size() == 20);
}

static bool g_os_dark = false;
static bool read_os_dark() {
	return g_os_dark;
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] following the operating system picks light or dark until a variant is set") {
	Ref<Theme> theme = make_theme(SHEET);
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	ThemeDB::os_dark_mode_reader = &read_os_dark;
	g_os_dark = false;
	Listener listener;
	db->connect("theme_variant_changed", callable_mp(&listener, &Listener::on_variant));

	CHECK(db->get_effective_theme_variant() == "");
	db->set_follow_os_color_scheme(true);
	CHECK(db->is_following_os_color_scheme());
	CHECK(db->get_effective_theme_variant() == "light");
	CHECK(near_color(theme->get_stylesheet_variable("--bg"), Color(1, 1, 1)));

	g_os_dark = true;
	db->os_color_scheme_changed();
	CHECK(db->get_effective_theme_variant() == "dark");
	CHECK(db->get_theme_variant() == ""); // what was set is still nothing
	CHECK(near_color(theme->get_stylesheet_variable("--bg"), Color::html("#101010")));

	// A variant that was set wins, and the system's change then says nothing.
	db->set_theme_variant("high-contrast");
	CHECK(db->get_effective_theme_variant() == "high-contrast");
	listener.variants.clear();
	g_os_dark = false;
	db->os_color_scheme_changed();
	CHECK(listener.variants.is_empty());
	db->set_theme_variant("");
	CHECK(db->get_effective_theme_variant() == "light");

	db->set_follow_os_color_scheme(false);
	CHECK(db->get_effective_theme_variant() == "");
	CHECK(near_color(theme->get_stylesheet_variable("--bg"), Color(1, 1, 1)));
	g_os_dark = true;
	db->os_color_scheme_changed(); // not followed: nothing happens
	CHECK(db->get_effective_theme_variant() == "");
	db->disconnect("theme_variant_changed", callable_mp(&listener, &Listener::on_variant));
}

static String computed(const Ref<HtmlElement> &p_element, const String &p_property) {
	return p_element->get_computed_style(p_property);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a page gets the variant as data-theme, the colour scheme and contrast, and the rem scale") {
	Ref<Theme> theme = make_theme(SHEET);
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	Control *holder = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	holder->add_child(view);
	view->load_html_string(
			"<style>#a { color: #111111; } @media (prefers-color-scheme: dark) { #a { color: #eeeeee; } }"
			" [data-theme=\"colour-blind\"] #a { color: #e69f00; }"
			" @media (prefers-contrast: more) { #a { border: 2px solid red; } }"
			" #f { color: #111111; } @media (prefers-color-scheme: dark) { #f { color: #eeeeee; } }"
			" #b { font-size: 1rem; } #c { font-size: 20px; } #d { width: 10rem; } #e { color: var(--accent); }</style>"
			"<p id='a'>a</p><p id='b'>b</p><p id='c'>c</p><div id='d'>d</div><p id='e'>e</p><p id='f'>f</p>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	CHECK(computed(a, "color") == "rgb(17, 17, 17)");
	CHECK(computed(a, "border-top-width") == "0px");
	CHECK(computed(view->get_element_by_id("e"), "color") == "rgb(34, 85, 204)"); // the theme's --accent

	db->set_theme_variant("dark");
	view->update_now();
	CHECK(computed(a, "color") == "rgb(238, 238, 238)");
	CHECK(computed(view->get_element_by_id("e"), "color") == "rgb(136, 170, 255)"); // the Theme's variable in the variant

	CHECK(computed(view->get_element_by_id("f"), "color") == "rgb(238, 238, 238)");
	db->set_theme_variant("colour-blind");
	view->update_now();
	CHECK(computed(a, "color") == "rgb(230, 159, 0)");
	CHECK(computed(view->get_element_by_id("f"), "color") == "rgb(17, 17, 17)"); // no longer dark: only the media query decides it

	db->set_theme_variant("high-contrast");
	view->update_now();
	CHECK(computed(a, "border-top-width") == "2px");
	CHECK(computed(a, "color") == "rgb(17, 17, 17)");

	db->set_theme_variant(String());
	view->update_now();
	CHECK(computed(a, "border-top-width") == "0px");

	// A variant that says no colour scheme is light, also for a page whose project setting says dark: the Controls are light too.
	ProjectSettings::get_singleton()->set_setting("html_ui/accessibility/color_scheme", 2);
	ProjectSettings::get_singleton()->emit_signal("settings_changed");
	view->update_now();
	CHECK(computed(view->get_element_by_id("f"), "color") == "rgb(238, 238, 238)"); // no variant: the page's own settings
	db->set_theme_variant("high-contrast");
	view->update_now();
	CHECK(computed(view->get_element_by_id("f"), "color") == "rgb(17, 17, 17)");
	db->set_theme_variant("dark high-contrast");
	view->update_now();
	CHECK(computed(view->get_element_by_id("f"), "color") == "rgb(238, 238, 238)");
	db->set_theme_variant(String());
	ProjectSettings::get_singleton()->set_setting("html_ui/accessibility/color_scheme", 0);
	ProjectSettings::get_singleton()->emit_signal("settings_changed");
	view->update_now();

	// A view's own colour scheme is its own.
	view->set_color_scheme(HtmlView::COLOR_SCHEME_LIGHT);
	db->set_theme_variant("dark");
	view->update_now();
	CHECK(computed(a, "color") == "rgb(17, 17, 17)");
	view->set_color_scheme(HtmlView::COLOR_SCHEME_AUTO);
	db->set_theme_variant(String());

	// rem is the root font size, scaled; a px size scales with the text.
	CHECK(computed(view->get_element_by_id("b"), "font-size") == "16px");
	db->set_root_font_scale(1.5f);
	view->update_now();
	CHECK(computed(view->get_element_by_id("b"), "font-size") == "24px");
	CHECK(computed(view->get_element_by_id("c"), "font-size") == "30px");
	CHECK(computed(view->get_element_by_id("d"), "width") == "240px");
	db->set_root_font_scale(1.0f);
	view->update_now();
	CHECK(computed(view->get_element_by_id("b"), "font-size") == "16px");
	CHECK(computed(view->get_element_by_id("d"), "width") == "160px");

	// A view that is out of the tree reads the variant when it comes back.
	holder->remove_child(view);
	db->set_theme_variant("dark");
	holder->add_child(view);
	view->update_now();
	CHECK(computed(a, "color") == "rgb(238, 238, 238)");
	memdelete(holder);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a page's own data-theme comes back when no variant is set") {
	Ref<Theme> theme = make_theme(":root { --x: 1; }");
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	Control *holder = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	holder->add_child(view);
	view->load_html_string(
			"<html data-theme=\"sepia\"><head><style>[data-theme=sepia] #a { color: #704214; } [data-theme=dark] #a { color: #eeeeee; }</style></head>"
			"<body><p id='a'>a</p></body></html>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	CHECK(computed(a, "color") == "rgb(112, 66, 20)");
	db->set_theme_variant("dark");
	view->update_now();
	CHECK(computed(a, "color") == "rgb(238, 238, 238)");
	db->set_theme_variant(String());
	view->update_now();
	CHECK(computed(a, "color") == "rgb(112, 66, 20)");
	memdelete(holder);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a rule in a Theme sheet that reads a variant's own context still reaches the Theme") {
	// `.page Button` is a page's rule, `[data-theme="dark"] Button` and `:root.x Button` are the Theme's.
	Ref<Theme> theme = make_theme("Button { color: #111111; }\n.page Button { color: #ff0000; }\n[data-theme=\"dark\"] Button { color: #eeeeee; }\n");
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#111111")));
	db->set_theme_variant("dark");
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#eeeeee")));
	CHECK(theme->get_stylesheet_warnings().is_empty());
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] a Theme's own variant wins over the project's, and the pages under it follow") {
	Ref<Theme> project = make_theme(SHEET);
	Scope scope(project);
	ThemeDB *db = ThemeDB::get_singleton();
	Ref<Theme> panel = make_theme(SHEET);
	CHECK(near_color(panel->get_stylesheet_variable("--bg"), Color(1, 1, 1)));
	panel->set_stylesheet_variant("dark");
	CHECK(panel->get_stylesheet_variant() == "dark");
	CHECK(near_color(panel->get_stylesheet_variable("--bg"), Color::html("#101010")));
	CHECK(near_color(panel->get_color("font_color", "Button"), Color::html("#eeeeee")));
	CHECK(near_color(project->get_stylesheet_variable("--bg"), Color(1, 1, 1)));

	// The project's variant moves the other themes and leaves this one where it is.
	db->set_theme_variant("high-contrast");
	CHECK(near_color(project->get_stylesheet_variable("--bg"), Color(0, 0, 0)));
	CHECK(near_color(panel->get_stylesheet_variable("--bg"), Color::html("#101010")));
	db->set_theme_variant(String());

	// A [data-theme] variant of its own; a name that says no colour scheme is light.
	panel->set_stylesheet_variant("colour-blind");
	CHECK(near_color(panel->get_color("font_color", "Label"), Color::html("#e69f00")));
	CHECK(near_color(panel->get_stylesheet_variable("--bg"), Color(1, 1, 1)));
	panel->set_stylesheet_variant("");
	CHECK(near_color(panel->get_color("font_color", "Label"), Color::html("#2255cc")));
	db->set_theme_variant("dark");
	CHECK(near_color(panel->get_stylesheet_variable("--bg"), Color::html("#101010"))); // no variant of its own: the project's
	db->set_theme_variant(String());

	// A page in the subtree of a Control with that Theme is in the Theme's variant; its own variant is over the Theme's.
	panel->set_stylesheet_variant("dark");
	Control *holder = memnew(Control);
	holder->set_theme(panel);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	holder->add_child(view);
	HtmlView *outside = memnew(HtmlView);
	outside->set_size(Size2(300, 200));
	SceneTree::get_singleton()->get_root()->add_child(outside);
	const char *page = "<style>#a { color: #111111; } @media (prefers-color-scheme: dark) { #a { color: #eeeeee; } } [data-theme=\"colour-blind\"] #a { color: #e69f00; }</style><p id='a'>a</p>";
	view->load_html_string(page);
	outside->load_html_string(page);
	view->update_now();
	outside->update_now();
	CHECK(computed(view->get_element_by_id("a"), "color") == "rgb(238, 238, 238)");
	CHECK(computed(outside->get_element_by_id("a"), "color") == "rgb(17, 17, 17)");
	CHECK(view->get_theme_variant() == "");

	panel->set_stylesheet_variant("colour-blind");
	view->update_now();
	CHECK(computed(view->get_element_by_id("a"), "color") == "rgb(230, 159, 0)");
	view->set_theme_variant("dark");
	view->update_now();
	CHECK(computed(view->get_element_by_id("a"), "color") == "rgb(238, 238, 238)");
	view->set_theme_variant("");
	panel->set_stylesheet_variant("");
	view->update_now();
	CHECK(computed(view->get_element_by_id("a"), "color") == "rgb(17, 17, 17)");

	// A Theme with no style sheet carries a variant too.
	Ref<Theme> bare;
	bare.instantiate();
	bare->set_stylesheet_variant("dark");
	holder->set_theme(bare);
	view->update_now();
	CHECK(computed(view->get_element_by_id("a"), "color") == "rgb(238, 238, 238)");
	memdelete(outside);
	memdelete(holder);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] the variants of the pages on screen are listed with the themes'") {
	Ref<Theme> theme = make_theme(":root { --x: 1; }");
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	CHECK_FALSE(db->get_theme_variants().has("sepia"));
	Control *holder = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	holder->add_child(view);
	view->load_html_string("<style>[data-theme=sepia] #a { color: red; } @media (prefers-color-scheme: dark) { #a { color: blue; } } @media (prefers-contrast: less) { #a { color: gray; } }</style><p id='a'>a</p>");
	view->update_now();
	const PackedStringArray own = view->get_theme_variants();
	CHECK(own.has("sepia"));
	CHECK(own.has("dark"));
	CHECK(own.has("low-contrast"));
	CHECK_FALSE(own.has("light"));
	const PackedStringArray all = db->get_theme_variants();
	CHECK(all.has("sepia"));
	CHECK(all.has("dark"));
	memdelete(holder);
	CHECK_FALSE(db->get_theme_variants().has("sepia")); // a page that is gone lists nothing
}

// One frame of the main loop after p_seconds of real time. The poll counts the clock, not the step the scene tree is given (a game at
// Engine.time_scale = 0 steps it by 0), so the test steps by 0 and waits.
static void poll_frame(double p_seconds) {
	OS::get_singleton()->delay_usec((uint32_t)(p_seconds * 1000000.0));
	SceneTree::get_singleton()->process(0.0);
}

// Whether less real time than the poll interval has passed since p_start_usec (taken before following began). The sleeps
// are real, and a busy CI machine (macOS runners) can oversleep past the interval, when a poll is then due.
static bool before_first_poll(uint64_t p_start_usec) {
	return (double)(OS::get_singleton()->get_ticks_usec() - p_start_usec) * 1e-6 < ThemeDB::os_poll_interval;
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] following the system reads it on a timer where the display server does not call back") {
	Ref<Theme> theme = make_theme(SHEET);
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	const bool editor_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(false); // the editor never follows, so never polls
	const double interval = ThemeDB::os_poll_interval;
	ThemeDB::os_poll_interval = 0.2;
	ThemeDB::os_dark_mode_reader = &read_os_dark;
	g_os_dark = false;
	Listener listener;
	db->connect("theme_variant_changed", callable_mp(&listener, &Listener::on_variant));

	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	db->set_follow_os_color_scheme(true);
	CHECK(db->get_effective_theme_variant() == "light");
	// The system changes with no call to os_color_scheme_changed(): only time passes.
	g_os_dark = true;
	poll_frame(0.08);
	if (before_first_poll(start)) {
		CHECK(db->get_effective_theme_variant() == "light");
	}
	poll_frame(0.15);
	CHECK(db->get_effective_theme_variant() == "dark");
	CHECK(near_color(theme->get_stylesheet_variable("--bg"), Color::html("#101010")));
	CHECK(listener.variants == Vector<String>({ "light", "dark" }));

	// It keeps reading, and a set variant is left alone.
	g_os_dark = false;
	poll_frame(0.25);
	CHECK(db->get_effective_theme_variant() == "light");
	db->set_theme_variant("high-contrast");
	g_os_dark = true;
	poll_frame(0.25);
	CHECK(db->get_effective_theme_variant() == "high-contrast");
	db->set_theme_variant("");
	CHECK(db->get_effective_theme_variant() == "dark");

	// Not followed any more: the timer does nothing and stops.
	db->set_follow_os_color_scheme(false);
	g_os_dark = false;
	poll_frame(0.25);
	poll_frame(0.25);
	CHECK(db->get_effective_theme_variant() == "");
	db->disconnect("theme_variant_changed", callable_mp(&listener, &Listener::on_variant));
	ThemeDB::os_poll_interval = interval;
	Engine::get_singleton()->set_editor_hint(editor_hint);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] the system poll keeps reading while the time scale is 0") {
	Ref<Theme> theme = make_theme(SHEET);
	Scope scope(theme);
	ThemeDB *db = ThemeDB::get_singleton();
	const bool editor_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(false);
	const double interval = ThemeDB::os_poll_interval;
	const double scale = Engine::get_singleton()->get_time_scale();
	ThemeDB::os_poll_interval = 0.2;
	ThemeDB::os_dark_mode_reader = &read_os_dark;
	g_os_dark = false;

	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	db->set_follow_os_color_scheme(true);
	CHECK(db->get_effective_theme_variant() == "light");
	// Engine.time_scale = 0: the scene tree is stepped by 0 s a frame while real time passes.
	Engine::get_singleton()->set_time_scale(0.0);
	g_os_dark = true;
	poll_frame(0.08);
	if (before_first_poll(start)) {
		CHECK(db->get_effective_theme_variant() == "light");
	}
	poll_frame(0.15);
	CHECK(db->get_effective_theme_variant() == "dark");
	g_os_dark = false;
	poll_frame(0.25);
	CHECK(db->get_effective_theme_variant() == "light");

	db->set_follow_os_color_scheme(false);
	poll_frame(0.25);
	Engine::get_singleton()->set_time_scale(scale);
	ThemeDB::os_poll_interval = interval;
	Engine::get_singleton()->set_editor_hint(editor_hint);
}

static String variants_test_dir() {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_variants"));
	return "user://html_ui_theme_variants";
}

static void write_file(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

TEST_CASE("[HtmlUI][ThemeVariants][SceneTree] an @import with a media query, supports() or a layer is taken in under it") {
	const String dir = variants_test_dir();
	write_file(dir.path_join("imp_base.css"), "Button { color: #111111; }\nLabel { color: #222222; }\nCheckBox { color: #0000ff; }\n");
	write_file(dir.path_join("imp_dark.css"), "Button {\n  color: #eeeeee;\n}\n");
	write_file(dir.path_join("imp_hc.css"), "Label { color: #ffff00; }\n");
	write_file(dir.path_join("imp_never.css"), "Label { color: #ff0000; }\n");
	write_file(dir.path_join("imp_layer.css"), "CheckBox { color: #00ff00; }\n");
	write_file(dir.path_join("imp_entry.css"),
			"@import \"imp_base.css\";\n"
			"@import \"imp_dark.css\" (prefers-color-scheme: dark);\n"
			"@import url(\"imp_hc.css\") supports(display: grid) (prefers-contrast: more);\n"
			"@import \"imp_never.css\" supports(not (display: grid));\n"
			"@import \"imp_layer.css\" layer(skin);\n"
			"LineEdit { color: #333333; }\n");
	Ref<CssStyleSheet> entry = ResourceLoader::load(dir.path_join("imp_entry.css"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(entry.is_valid());
	Ref<Theme> theme;
	theme.instantiate();
	Scope scope(theme);
	theme->set_stylesheet(entry);
	ThemeDB *db = ThemeDB::get_singleton();
	CHECK(theme->get_stylesheet_warnings().is_empty());

	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#111111"))); // the dark import is not taken in
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#222222"))); // neither is the high contrast one, nor the unsupported one
	CHECK(near_color(theme->get_color("font_color", "LineEdit"), Color::html("#333333")));
	// The layered rules lose to the unlayered one before them, which a plain import after it would not.
	CHECK(near_color(theme->get_color("font_color", "CheckBox"), Color::html("#0000ff")));
	// The media queries of the imports are variants of the sheet.
	CHECK(theme->get_stylesheet_variants().has("dark"));
	CHECK(theme->get_stylesheet_variants().has("high-contrast"));

	db->set_theme_variant("dark");
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#eeeeee")));
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#222222")));
	db->set_theme_variant("high-contrast");
	CHECK(near_color(theme->get_color("font_color", "Button"), Color::html("#111111")));
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#ffff00")));
	db->set_theme_variant(String());
	CHECK(near_color(theme->get_color("font_color", "Label"), Color::html("#222222")));

	// What an import brings keeps its own file and line in a link.
	db->set_theme_variant("dark");
	Dictionary link = theme->get_theme_item_link(Theme::DATA_TYPE_COLOR, "font_color", "Button");
	CHECK(String(link["path"]).ends_with("imp_dark.css"));
	CHECK((int)link["line"] == 2);
	db->set_theme_variant(String());
}

} // namespace TestHtmlUIThemeVariants
