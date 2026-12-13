/**************************************************************************/
/*  test_html_ui_theme_stylesheet.h                                       */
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

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/gradient.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/style_box_texture.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/theme/style_box_css.h"
#include "modules/html_ui/theme/theme_stylesheet.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// A Theme linked to a style sheet (Theme.stylesheet): the mapping of selectors, states, declarations and custom properties to theme
// items of every kind, var() chains, variations, warnings with their lines, what a hand edit does to a linked item, the sheet
// changing under the theme, and what is saved.

namespace TestHtmlUIThemeStylesheet {

using namespace HtmlUI;

class ChangeCounter : public Object {
	GDCLASS(ChangeCounter, Object);

public:
	int changes = 0;
	void on_changed() { changes++; }
};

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

static Ref<StyleBoxFlat> flat(const Ref<Theme> &p_theme, const String &p_name, const String &p_type) {
	REQUIRE(p_theme->has_stylebox(p_name, p_type));
	Ref<StyleBoxFlat> box = p_theme->get_stylebox(p_name, p_type);
	REQUIRE(box.is_valid());
	return box;
}

static bool has_warning(const Ref<Theme> &p_theme, const String &p_part) {
	for (const String &w : p_theme->get_stylesheet_warnings()) {
		if (w.contains(p_part)) {
			return true;
		}
	}
	return false;
}

static bool colors_near(const Color &p_a, const Color &p_b) {
	return Math::abs(p_a.r - p_b.r) < 0.01f && Math::abs(p_a.g - p_b.g) < 0.01f && Math::abs(p_a.b - p_b.b) < 0.01f && Math::abs(p_a.a - p_b.a) < 0.01f;
}

static String test_dir() {
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_stylesheet"));
	return "user://html_ui_theme_stylesheet";
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] item names say their states and whether a type selector reaches them") {
	ThemeItemInfo info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_STYLEBOX, "hover_pressed");
	CHECK(info.primary);
	CHECK(info.states == (THEME_STATE_HOVER | THEME_STATE_PRESSED));
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_STYLEBOX, "normal");
	CHECK(info.primary);
	CHECK(info.states == 0);
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_STYLEBOX, "read_only");
	CHECK(info.primary);
	CHECK(info.states == THEME_STATE_READONLY);
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_STYLEBOX, "panel");
	CHECK(info.primary);
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_STYLEBOX, "title_button_hover");
	CHECK_FALSE(info.primary);
	CHECK(info.part == "title_button");
	CHECK(info.states == THEME_STATE_HOVER);
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_COLOR, "font_hover_pressed_color");
	CHECK(info.primary);
	CHECK(info.states == (THEME_STATE_HOVER | THEME_STATE_PRESSED));
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_COLOR, "font_outline_color");
	CHECK_FALSE(info.primary);
	CHECK(info.part == "outline");
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_COLOR, "caret_color");
	CHECK_FALSE(info.primary);
	info = ThemeStylesheet::describe_item(Theme::DATA_TYPE_COLOR, "font_uneditable_color");
	CHECK(info.primary);
	CHECK(info.states == THEME_STATE_READONLY);
	CHECK(ThemeStylesheet::describe_item(Theme::DATA_TYPE_FONT_SIZE, "font_size").primary);
	CHECK_FALSE(ThemeStylesheet::describe_item(Theme::DATA_TYPE_FONT_SIZE, "title_font_size").primary);

	CHECK(ThemeStylesheet::canonical_type("button") == "Button");
	CHECK(ThemeStylesheet::canonical_type("HBOXCONTAINER") == "HBoxContainer");
	CHECK(ThemeStylesheet::canonical_type("div") == "");
	CHECK(ThemeStylesheet::variation_name("big-red", "Button", false) == "big_red");
	CHECK(ThemeStylesheet::variation_name("danger", "Label", true) == "Label_danger");
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a type selector and its states fill the styleboxes and the text colours") {
	Ref<Theme> theme = make_theme(
			"Button { background: #202830; color: #eeeeee; border: 2px solid #405060; border-radius: 6px; padding: 4px 10px; }\n"
			"Button:hover { background: #304050; color: white; }\n"
			"Button:active { background: #101820; }\n"
			"Button:disabled { color: #808080; }\n");

	Ref<StyleBoxFlat> normal = flat(theme, "normal", "Button");
	CHECK(colors_near(normal->get_bg_color(), Color::html("#202830")));
	CHECK(normal->get_border_width(SIDE_LEFT) == 2);
	CHECK(colors_near(normal->get_border_color(), Color::html("#405060")));
	CHECK(normal->get_corner_radius(CORNER_TOP_LEFT) == 6);
	// A content margin is the border plus the padding, so a native button measures what a page's does.
	CHECK(normal->get_content_margin(SIDE_LEFT) == 12.0f);
	CHECK(normal->get_content_margin(SIDE_TOP) == 6.0f);

	CHECK(colors_near(flat(theme, "hover", "Button")->get_bg_color(), Color::html("#304050")));
	// The hover look inherits the rest of the base rule, as on a page.
	CHECK(flat(theme, "hover", "Button")->get_corner_radius(CORNER_TOP_LEFT) == 6);
	CHECK(colors_near(flat(theme, "pressed", "Button")->get_bg_color(), Color::html("#101820")));

	CHECK(colors_near(theme->get_color("font_color", "Button"), Color::html("#eeeeee")));
	CHECK(colors_near(theme->get_color("font_hover_color", "Button"), Color(1, 1, 1)));
	CHECK(colors_near(theme->get_color("font_disabled_color", "Button"), Color::html("#808080")));
	// :focus has no rule of its own: the base rule's colour still applies to it, as on a page.
	CHECK(colors_near(theme->get_color("font_focus_color", "Button"), Color::html("#eeeeee")));
	// A box rule never touched the focus stylebox: it has no rule that declares a box property for :focus alone... except the base.
	// The focus box is drawn over the others: no rule names :focus, so there is none.
	CHECK_FALSE(theme->has_stylebox("focus", "Button"));

	// hover_pressed is hover and pressed at once: both rules apply, :active last.
	Ref<Theme> check = make_theme("CheckBox:hover { background: #111111; } CheckBox:active { background: #222222; }");
	CHECK(colors_near(flat(check, "hover_pressed", "CheckBox")->get_bg_color(), Color::html("#222222")));
	CHECK(colors_near(flat(check, "hover", "CheckBox")->get_bg_color(), Color::html("#111111")));
	CHECK(colors_near(flat(check, "pressed", "CheckBox")->get_bg_color(), Color::html("#222222")));
	CHECK_FALSE(check->has_stylebox("normal", "CheckBox"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] only what a rule declares is set, and rules for a page alone are left alone") {
	Ref<Theme> theme = make_theme(
			"Label { color: red; }\n"
			".card { background: blue; padding: 10px; }\n"
			"h1 { color: green; }\n"
			"* { padding: 0; }\n"
			"div.big > span { font-size: 40px; }\n");
	CHECK(theme->has_color("font_color", "Label"));
	CHECK_FALSE(theme->has_stylebox("normal", "Label"));
	CHECK_FALSE(theme->has_stylebox("normal", "Button"));
	CHECK_FALSE(theme->has_stylebox("panel", "Panel"));
	CHECK(theme->get_stylesheet_warnings().is_empty());
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a class beside a type is a type variation that holds only what it changes") {
	Ref<Theme> theme = make_theme(
			"Button { background: #222222; color: white; border-radius: 4px; }\n"
			"Button.danger { background: #aa0000; }\n"
			"Button.danger:hover { background: #cc2222; }\n"
			"Label.danger { color: #ff4444; }\n");
	// The class is used with two types, so each variation carries its type.
	CHECK(theme->is_type_variation("Button_danger", "Button"));
	CHECK(theme->is_type_variation("Label_danger", "Label"));
	CHECK(colors_near(flat(theme, "normal", "Button_danger")->get_bg_color(), Color::html("#aa0000")));
	// Inherited from the base rule by the cascade, as the page would see it.
	CHECK(flat(theme, "normal", "Button_danger")->get_corner_radius(CORNER_TOP_LEFT) == 4);
	CHECK(colors_near(flat(theme, "hover", "Button_danger")->get_bg_color(), Color::html("#cc2222")));
	CHECK(colors_near(theme->get_color("font_color", "Label_danger"), Color::html("#ff4444")));
	// A rule for the class applies in every state, as on a page.
	CHECK(colors_near(flat(theme, "pressed", "Button_danger")->get_bg_color(), Color::html("#aa0000")));
	CHECK(theme->has_stylebox("disabled", "Button_danger"));
	CHECK_FALSE(theme->has_stylebox("focus", "Button_danger")); // no :focus rule
	CHECK_FALSE(theme->has_stylebox("normal", "Label_danger"));

	Ref<Theme> single = make_theme("Button.big { padding: 8px; }\n");
	CHECK(single->is_type_variation("big", "Button"));
	CHECK(single->has_stylebox("normal", "big"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] var() chains, calc and units are the style engine's") {
	Ref<Theme> theme = make_theme(
			":root { --base: #336699; --accent: var(--base); --pad: 3px; --gap: calc(var(--pad) * 2); }\n"
			"Button { background: var(--accent); padding: var(--gap); border: 1px solid var(--missing, #ff00ff); }\n"
			"Panel { background: color-mix(in srgb, var(--base) 50%, black); }\n");
	Ref<StyleBoxFlat> normal = flat(theme, "normal", "Button");
	CHECK(colors_near(normal->get_bg_color(), Color::html("#336699")));
	CHECK(normal->get_content_margin(SIDE_LEFT) == 7.0f);
	CHECK(colors_near(normal->get_border_color(), Color::html("#ff00ff")));
	CHECK(colors_near(flat(theme, "panel", "Panel")->get_bg_color(), Color::html("#336699").lerp(Color(0, 0, 0), 0.5)));
	// The sheet's custom properties, resolved, are what other things read.
	REQUIRE(theme->has_stylesheet_variable("--accent"));
	CHECK(colors_near(theme->get_stylesheet_variable("--accent"), Color::html("#336699")));
	CHECK((float)theme->get_stylesheet_variable("--gap") == 6.0f);
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] every kind of item is reachable") {
	// An icon and a sound to name.
	const String dir = test_dir();
	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	image->fill(Color(1, 0, 0));
	ResourceSaver::save(ImageTexture::create_from_image(image), dir.path_join("icon.tres"));
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	ResourceSaver::save(wav, dir.path_join("click.tres"));
	Ref<StyleBoxFlat> custom_box;
	custom_box.instantiate();
	custom_box->set_bg_color(Color(0, 1, 0));
	ResourceSaver::save(custom_box, dir.path_join("box.tres"));

	Ref<Theme> theme = make_theme(
			":root { --Button-h_separation: 11; --Button-icon_normal_color: #123456; --Button-outline-size: 3px;\n"
			"  --Button-click: url(\"" +
			dir + "/click.tres\"); --Button-icon: url(\"" + dir + "/icon.tres\"); }\n"
																  "Button { --icon_max_width: 24px; --font-size: 19px; }\n"
																  "Panel { -godot-stylebox: url(\"" +
			dir + "/box.tres\"); }\n"
				  "Tree:hover { background: #ff00ff; }\n"
				  "Button[item=\"font_outline_color\"] { color: #ab0000; }\n"
				  "Button[item=\"font\"] { font-family: \"Fira Sans\", sans-serif; font-weight: 700; }\n"
				  "Button[item=\"font_size\"] { font-size: 21px; }\n"
				  "Tree[item=\"hovered_selected_focus\"] { background: #0000ff; }\n"
				  "Label { font-size: 17px; }\n"
				  "Label[item=\"font\"] { font-family: monospace; }\n");

	CHECK(theme->get_constant("h_separation", "Button") == 11); // --Type-name in :root
	CHECK(theme->get_constant("icon_max_width", "Button") == 24); // --name in a rule for the type
	CHECK(theme->get_constant("outline_size", "Button") == 3); // dashes are underscores
	CHECK(colors_near(theme->get_color("icon_normal_color", "Button"), Color::html("#123456")));
	CHECK(colors_near(theme->get_color("font_outline_color", "Button"), Color::html("#ab0000"))); // [item=] reads `color`
	CHECK(theme->get_font_size("font_size", "Button") == 21);
	CHECK(theme->get_font_size("font_size", "Label") == 17);
	REQUIRE(theme->has_font("font", "Button"));
	Ref<SystemFont> sys = theme->get_font("font", "Button");
	REQUIRE(sys.is_valid());
	CHECK(sys->get_font_weight() == 700);
	CHECK(sys->get_font_names().size() == 2);
	CHECK(sys->get_font_names()[0] == "Fira Sans");
	CHECK(theme->has_sound("click", "Button"));
	CHECK(theme->has_icon("icon", "Button"));
	CHECK(theme->has_stylebox("panel", "Panel"));
	Ref<StyleBoxFlat> external = theme->get_stylebox("panel", "Panel");
	REQUIRE(external.is_valid());
	CHECK(colors_near(external->get_bg_color(), Color(0, 1, 0)));
	// Any single stylebox by its name.
	CHECK(colors_near(flat(theme, "hovered_selected_focus", "Tree")->get_bg_color(), Color(0, 0, 1)));
	CHECK_FALSE(theme->has_stylebox("selected", "Tree")); // a row look, not a state of the tree
	CHECK_FALSE(theme->has_stylebox("hovered", "Tree"));
	CHECK_FALSE(theme->has_stylebox("focus", "Tree"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] shadows, corner detail, an invisible box and a separator") {
	Ref<Theme> theme = make_theme(
			"PanelContainer { background: #202020; box-shadow: 2px 3px 8px #00000080; --godot-corner-detail: 12; --godot-skew: 5px 0; }\n"
			"Panel { padding: 5px; }\n"
			"HSeparator { border-top: 3px solid #ff8800; }\n");
	Ref<StyleBoxFlat> p = flat(theme, "panel", "PanelContainer");
	CHECK(p->get_shadow_size() == 8);
	CHECK(p->get_shadow_offset() == Vector2(2, 3));
	CHECK(colors_near(p->get_shadow_color(), Color::html("#00000080")));
	CHECK(p->get_corner_detail() == 12);
	CHECK(p->get_skew() == Vector2(5, 0));
	// Nothing visible: an empty box that still has its content margins.
	Ref<StyleBoxEmpty> empty = theme->get_stylebox("panel", "Panel");
	REQUIRE(empty.is_valid());
	CHECK(empty->get_content_margin(SIDE_LEFT) == 5.0f);
	Ref<StyleBoxLine> sep = theme->get_stylebox("separator", "HSeparator");
	REQUIRE(sep.is_valid());
	CHECK(sep->get_thickness() == 3);
	CHECK(colors_near(sep->get_color(), Color::html("#ff8800")));
	CHECK_FALSE(sep->is_vertical());
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] the root rule sets the theme's default font and size, gap and padding set containers") {
	Ref<Theme> theme = make_theme(
			":root { font-family: \"Some Face\"; font-size: 15px; }\n"
			"VBoxContainer { gap: 9px; }\n"
			"MarginContainer { padding: 4px 5px 6px 7px; }\n"
			"GridContainer { column-gap: 3px; row-gap: 12px; }\n");
	CHECK(theme->get_default_font_size() == 15);
	Ref<SystemFont> font = theme->get_default_font();
	REQUIRE(font.is_valid());
	CHECK(font->get_font_names()[0] == "Some Face");
	CHECK(theme->get_constant("separation", "VBoxContainer") == 9);
	CHECK(theme->get_constant("margin_top", "MarginContainer") == 4);
	CHECK(theme->get_constant("margin_right", "MarginContainer") == 5);
	CHECK(theme->get_constant("margin_bottom", "MarginContainer") == 6);
	CHECK(theme->get_constant("margin_left", "MarginContainer") == 7);
	CHECK(theme->get_constant("h_separation", "GridContainer") == 3);
	CHECK(theme->get_constant("v_separation", "GridContainer") == 12);
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] what has no item is a warning with its line") {
	Ref<Theme> theme = make_theme(
			"Button {\n"
			"  color: red;\n"
			"  display: flex;\n"
			"  transition: all 1s;\n"
			"  --h-separation: banana;\n"
			"  background: conic-gradient(red, blue); border-radius: 3px;\n"
			"}\n"
			"Button:hover { box-shadow: inset 0 0 4px red; }\n"
			".x { display: none; }\n"
			"Button.a.b { color: blue; }\n"
			"Tree { -godot-stylebox: url(\"res://does/not/exist.tres\"); }\n");
	CHECK(has_warning(theme, ":3: 'display'"));
	CHECK(has_warning(theme, ":4: 'transition'"));
	CHECK(has_warning(theme, ":5:"));
	CHECK(has_warning(theme, ":6: a conic-gradient() has no StyleBox equivalent"));
	// An inner shadow and a gradient on a rounded box are drawn now (a StyleBoxCss), not warned about.
	CHECK_FALSE(has_warning(theme, "inset box-shadow"));
	CHECK_FALSE(has_warning(theme, "a gradient on a box with a border, rounded corners or a shadow"));
	CHECK(has_warning(theme, "more than one class"));
	CHECK(has_warning(theme, "is not a StyleBox resource"));
	// Not for a rule that names no theme type.
	CHECK_FALSE(has_warning(theme, ":9:"));
	// The good declaration of a bad rule is still used.
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color(1, 0, 0)));
	CHECK_FALSE(theme->has_constant("h_separation", "Button"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] an item knows the rule that made it, and a hand edit unlinks it") {
	Ref<Theme> theme = make_theme(
			"/* first */\n"
			"Button {\n"
			"  color: #112233;\n"
			"  background: #445566;\n"
			"}\n");
	CHECK(theme->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "font_color", "Button"));
	Dictionary link = theme->get_theme_item_link(Theme::DATA_TYPE_COLOR, "font_color", "Button");
	CHECK((int)link["line"] == 3);
	CHECK(String(link["selector"]) == "Button");
	CHECK(String(link["declaration"]) == "color: #112233");
	link = theme->get_theme_item_link(Theme::DATA_TYPE_STYLEBOX, "normal", "Button");
	CHECK((int)link["line"] == 4);

	// A hand edit takes the item out of the sheet's hands.
	theme->set_color("font_color", "Button", Color(0, 1, 0));
	CHECK_FALSE(theme->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "font_color", "Button"));
	CHECK(theme->is_theme_item_linked(Theme::DATA_TYPE_STYLEBOX, "normal", "Button"));
	Ref<CssStyleSheet> sheet = theme->get_stylesheet();
	sheet->set_source("Button { color: #ff0000; background: #000000; }\n");
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color(0, 1, 0)));
	CHECK(colors_near(flat(theme, "normal", "Button")->get_bg_color(), Color(0, 0, 0)));

	// Relinking gives the item back.
	theme->relink_theme_item(Theme::DATA_TYPE_COLOR, "font_color", "Button");
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color(1, 0, 0)));
	CHECK(theme->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "font_color", "Button"));

	// unlink keeps the value.
	theme->unlink_theme_item(Theme::DATA_TYPE_STYLEBOX, "normal", "Button");
	CHECK_FALSE(theme->is_theme_item_linked(Theme::DATA_TYPE_STYLEBOX, "normal", "Button"));
	sheet->set_source("Label { color: #00ff00; }\n");
	CHECK(theme->has_stylebox("normal", "Button"));
	CHECK_FALSE(theme->has_color("font_color", "Button"));
	CHECK(theme->has_color("font_color", "Label"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] an item made by hand wins over the sheet, and the sheet changing updates the theme") {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Button", Color(0, 0, 1));
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source("Button { color: red; } Label { color: red; }");
	theme->set_stylesheet(sheet);
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color(0, 0, 1)));
	CHECK(colors_near(theme->get_color("font_color", "Label"), Color(1, 0, 0)));

	ChangeCounter counter;
	theme->connect_changed(callable_mp(&counter, &ChangeCounter::on_changed));
	sheet->set_source("Label { color: #00ff00; }");
	CHECK(counter.changes > 0);
	CHECK(colors_near(theme->get_color("font_color", "Label"), Color(0, 1, 0)));
	theme->disconnect_changed(callable_mp(&counter, &ChangeCounter::on_changed));

	// Dropping the sheet drops what it made, and only that.
	theme->set_stylesheet(Ref<Resource>());
	CHECK_FALSE(theme->has_color("font_color", "Label"));
	CHECK(theme->has_color("font_color", "Button"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] linked items are not saved, the sheet is a dependency, and a load makes them again") {
	const String dir = test_dir();
	{
		Ref<FileAccess> f = FileAccess::open(dir.path_join("saved.css"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("Button { color: #abcdef; }\nButton:hover { background: #123456; }\n");
	}
	Ref<CssStyleSheet> sheet = ResourceLoader::load(dir.path_join("saved.css"));
	REQUIRE(sheet.is_valid());
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(sheet);
	theme->set_color("font_pressed_color", "Button", Color(1, 0, 1)); // a hand edit is saved
	CHECK(theme->has_color("font_color", "Button"));
	REQUIRE(ResourceSaver::save(theme, dir.path_join("saved.tres")) == OK);

	const String text = FileAccess::get_file_as_string(dir.path_join("saved.tres"));
	CHECK(text.contains("CssStyleSheet"));
	CHECK(text.contains("saved.css"));
	CHECK(text.contains("font_pressed_color"));
	CHECK_FALSE(text.contains("font_color"));
	CHECK_FALSE(text.contains("/styles/hover"));

	Ref<Theme> loaded = ResourceLoader::load(dir.path_join("saved.tres"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(colors_near(loaded->get_color("font_color", "Button"), Color::html("#abcdef")));
	CHECK(colors_near(loaded->get_color("font_pressed_color", "Button"), Color(1, 0, 1)));
	CHECK(loaded->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "font_color", "Button"));
	CHECK_FALSE(loaded->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "font_pressed_color", "Button"));
	CHECK(loaded->has_stylebox("hover", "Button"));

	// The same sheet in memory is shared, so a change to it reaches both themes.
	sheet->set_source("Button { color: #000001; }");
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color::html("#000001")));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] @import brings in another sheet's variables and rules, with their own file and line, and follows its edits") {
	const String dir = test_dir();
	{
		Ref<FileAccess> f = FileAccess::open(dir.path_join("imp_tokens.css"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(":root {\n  --brand: #112233;\n  --edge: #445566;\n}\n");
		Ref<FileAccess> g = FileAccess::open(dir.path_join("imp_rules.css"), FileAccess::WRITE);
		REQUIRE(g.is_valid());
		g->store_string("@import \"imp_tokens.css\";\n\nButton {\n  color: var(--brand);\n  background: var(--edge);\n}\n");
		Ref<FileAccess> h = FileAccess::open(dir.path_join("imp_entry.css"), FileAccess::WRITE);
		REQUIRE(h.is_valid());
		h->store_string("/* the entry sheet */\n@import \"imp_rules.css\";\nLabel {\n  color: var(--brand);\n}\n");
	}
	Ref<CssStyleSheet> entry = ResourceLoader::load(dir.path_join("imp_entry.css"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(entry.is_valid());
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(entry);
	CHECK(theme->get_stylesheet_warnings().is_empty());
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color::html("#112233")));
	CHECK(colors_near(theme->get_color("font_color", "Label"), Color::html("#112233")));
	CHECK(colors_near(flat(theme, "normal", "Button")->get_bg_color(), Color::html("#445566")));
	CHECK(theme->has_stylesheet_variable("--brand"));

	// A link names the file and the line the declaration is in, not the entry sheet's merged text.
	Dictionary link = theme->get_theme_item_link(Theme::DATA_TYPE_COLOR, "font_color", "Button");
	CHECK(String(link["path"]).ends_with("imp_rules.css"));
	CHECK((int)link["line"] == 4);
	link = theme->get_theme_item_link(Theme::DATA_TYPE_COLOR, "font_color", "Label");
	CHECK(String(link["path"]).ends_with("imp_entry.css"));
	CHECK((int)link["line"] == 4);

	// Editing an imported sheet reaches the theme without touching the entry sheet.
	Ref<CssStyleSheet> tokens = ResourceLoader::load(dir.path_join("imp_tokens.css"));
	REQUIRE(tokens.is_valid());
	tokens->set_source(":root { --brand: #aabbcc; --edge: #445566; }");
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color::html("#aabbcc")));
	CHECK(colors_near(theme->get_color("font_color", "Label"), Color::html("#aabbcc")));

	// An @import after a rule is not an import, as in Chrome: the parse of the file that has it warns, with its own file and line, and the
	// sheet it named is not read (so its variables are not there). The same holds in an imported file, and the rest still works.
	{
		Ref<FileAccess> f = FileAccess::open(dir.path_join("imp_late.css"), FileAccess::WRITE);
		f->store_string("Button { color: #010203; }\n@import \"imp_tokens.css\";\nLabel { color: var(--brand); }\n");
		Ref<FileAccess> g = FileAccess::open(dir.path_join("imp_late_entry.css"), FileAccess::WRITE);
		g->store_string("@import \"imp_late.css\";\nCheckBox { color: #040506; }\n");
	}
	Ref<CssStyleSheet> late = ResourceLoader::load(dir.path_join("imp_late.css"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	Ref<Theme> theme_late;
	theme_late.instantiate();
	theme_late->set_stylesheet(late);
	CHECK(has_warning(theme_late, "@import must come before"));
	CHECK(has_warning(theme_late, "imp_late.css:2"));
	CHECK_FALSE(theme_late->has_stylesheet_variable("--brand"));
	CHECK(colors_near(theme_late->get_color("font_color", "Button"), Color::html("#010203")));
	Ref<CssStyleSheet> late_entry = ResourceLoader::load(dir.path_join("imp_late_entry.css"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	Ref<Theme> theme_nested;
	theme_nested.instantiate();
	theme_nested->set_stylesheet(late_entry);
	CHECK(has_warning(theme_nested, "imp_late.css:2"));
	CHECK_MESSAGE(!has_warning(theme_nested, "imp_late_entry.css"), String(" ").join(theme_nested->get_stylesheet_warnings()));
	CHECK_FALSE(theme_nested->has_stylesheet_variable("--brand"));
	CHECK(colors_near(theme_nested->get_color("font_color", "Button"), Color::html("#010203")));
	CHECK(colors_near(theme_nested->get_color("font_color", "CheckBox"), Color::html("#040506")));

	// A missing import and a cycle are warnings, not failures.
	{
		Ref<FileAccess> f = FileAccess::open(dir.path_join("imp_cycle.css"), FileAccess::WRITE);
		f->store_string("@import \"imp_cycle.css\";\n@import \"imp_missing.css\";\nButton { color: #010203; }\n");
	}
	Ref<CssStyleSheet> cycle = ResourceLoader::load(dir.path_join("imp_cycle.css"), "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	Ref<Theme> theme2;
	theme2.instantiate();
	theme2->set_stylesheet(cycle);
	CHECK(has_warning(theme2, "imports itself"));
	CHECK(has_warning(theme2, "imp_missing.css"));
	CHECK(colors_near(theme2->get_color("font_color", "Button"), Color::html("#010203")));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] rules in @media and layers follow the cascade") {
	Ref<Theme> theme = make_theme(
			"@layer base, over;\n"
			"@layer over { Button { color: #00ff00; } }\n"
			"@layer base { Button { color: #ff0000 !important; } }\n"
			"@media (min-width: 100px) { Label { color: #0000ff; } }\n"
			"@media (max-width: 10px) { Label { background: red; } }\n");
	// !important in the earlier layer beats the later layer.
	CHECK(colors_near(theme->get_color("font_color", "Button"), Color(1, 0, 0)));
	CHECK(colors_near(theme->get_color("font_color", "Label"), Color(0, 0, 1)));
	CHECK_FALSE(theme->has_stylebox("normal", "Label"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a page reads the theme's items as --theme-<Type>-<item> custom properties") {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Button", Color::html("#336699"));
	theme->set_constant("h_separation", "Button", 9);
	theme->set_font_size("font_size", "Label", 21);

	HtmlView *view = memnew(HtmlView);
	view->set_theme(theme);
	view->set_size(Size2(300, 200));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string(
			"<style>#a { color: var(--theme-Button-font_color); margin-left: var(--theme-Button-h_separation); font-size: var(--theme-Label-font-size);"
			" background-color: var(--theme-Button-font_color_nothing, #010203); }"
			" #b { --theme-Button-font_color: #ff0000; color: var(--theme-Button-font_color); }</style><p id='a'>a</p><p id='b'>b</p>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	REQUIRE(a.is_valid());
	CHECK(a->get_computed_style("color") == "rgb(51, 102, 153)");
	CHECK(a->get_computed_style("margin-left") == "9px");
	CHECK(a->get_computed_style("font-size") == "21px");
	CHECK(a->get_computed_style("background-color") == "rgb(1, 2, 3)"); // an item the theme does not have: the fallback
	// An author rule is above the theme.
	CHECK(b->get_computed_style("color") == "rgb(255, 0, 0)");

	// The theme changing restyles the page.
	theme->set_color("font_color", "Button", Color::html("#00ff00"));
	MessageQueue::get_singleton()->flush(); // a theme tells its controls at the end of the frame
	view->update_now();
	CHECK(a->get_computed_style("color") == "rgb(0, 255, 0)");

	// A theme that follows a style sheet: its items reach the page, and so does the sheet changing.
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source("Button { color: #0000ff; }");
	theme->set_stylesheet(sheet);
	CHECK(theme->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "font_color", "Button") == false); // the hand-made colour stays
	theme->clear_color("font_color", "Button");
	theme->reload_stylesheet();
	MessageQueue::get_singleton()->flush();
	view->update_now();
	CHECK(a->get_computed_style("color") == "rgb(0, 0, 255)");
	sheet->set_source("Button { color: #123456; }");
	MessageQueue::get_singleton()->flush();
	view->update_now();
	CHECK(a->get_computed_style("color") == "rgb(18, 52, 86)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a Control override can follow a custom property of the style sheet") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --accent: #ff8800; --pad: 7px; --size: 22px; }\nButton { color: red; }\n", &sheet);

	Button *button = memnew(Button);
	button->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(button);
	button->set_theme_override_link(Theme::DATA_TYPE_COLOR, "font_color", "var(--accent)");
	button->set_theme_override_link(Theme::DATA_TYPE_CONSTANT, "h_separation", "--pad");
	button->set_theme_override_link(Theme::DATA_TYPE_FONT_SIZE, "font_size", "var(--size)");
	CHECK(colors_near(button->get_theme_color("font_color"), Color::html("#ff8800")));
	CHECK(button->get_theme_constant("h_separation") == 7);
	CHECK(button->get_theme_font_size("font_size") == 22);
	CHECK(button->get_theme_override_link(Theme::DATA_TYPE_COLOR, "font_color") == "var(--accent)");

	// The sheet changing moves it.
	sheet->set_source(":root { --accent: #00ff00; --pad: 3px; --size: 30px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(colors_near(button->get_theme_color("font_color"), Color(0, 1, 0)));
	CHECK(button->get_theme_constant("h_separation") == 3);
	CHECK(button->get_theme_font_size("font_size") == 30);

	// The link is saved, and the value it made beside it (a project that cannot read the sheet loads that value).
	Dictionary links = button->get("theme_override_links");
	CHECK(links.size() == 3);
	bool stored = false;
	List<PropertyInfo> props;
	button->get_property_list(&props);
	for (const PropertyInfo &pi : props) {
		if (pi.name == "theme_override_colors/font_color") {
			stored = pi.usage & PROPERTY_USAGE_STORAGE;
		}
	}
	CHECK(stored);

	// Removing the link keeps the value it made, as an ordinary override.
	button->set_theme_override_link(Theme::DATA_TYPE_COLOR, "font_color", "");
	CHECK(button->has_theme_color_override("font_color"));
	CHECK_FALSE(button->has_theme_override_link(Theme::DATA_TYPE_COLOR, "font_color"));
	CHECK(colors_near(button->get_theme_color("font_color"), Color(0, 1, 0)));
	sheet->set_source(":root { --accent: #0000ff; --pad: 3px; --size: 30px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(colors_near(button->get_theme_color("font_color"), Color(0, 1, 0)));

	// A variable no theme has leaves the override as it is.
	button->set_theme_override_link(Theme::DATA_TYPE_COLOR, "font_color", "--nothing");
	CHECK(button->has_theme_color_override("font_color"));
	CHECK(colors_near(button->get_theme_color("font_color"), Color(0, 1, 0)));
	memdelete(button);
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] content margins are border plus padding, side by side, so text can be centred optically") {
	// A button whose text must sit a pixel higher than the line box puts: less padding above than below (the example sheet).
	Ref<Theme> theme = make_theme(
			":root { --pt: 5px; --pb: 7px; }\n"
			"Button { background: #202830; border: 1px solid #405060; padding: var(--pt) 14px var(--pb); }\n"
			"Button:hover { border-width: 2px 1px 3px 4px; }\n"
			"Button.big { padding: 1px 2px 3px 4px; border: 0; }\n");
	Ref<StyleBoxFlat> normal = flat(theme, "normal", "Button");
	CHECK(normal->get_content_margin(SIDE_TOP) == 6.0f);
	CHECK(normal->get_content_margin(SIDE_BOTTOM) == 8.0f);
	CHECK(normal->get_content_margin(SIDE_LEFT) == 15.0f);
	CHECK(normal->get_content_margin(SIDE_RIGHT) == 15.0f);
	// Each side has its own border, and the padding is added to that side's.
	Ref<StyleBoxFlat> hover = flat(theme, "hover", "Button");
	CHECK(hover->get_content_margin(SIDE_TOP) == 7.0f);
	CHECK(hover->get_content_margin(SIDE_BOTTOM) == 10.0f);
	CHECK(hover->get_content_margin(SIDE_LEFT) == 18.0f);
	CHECK(hover->get_content_margin(SIDE_RIGHT) == 15.0f);
	Ref<StyleBoxFlat> big = flat(theme, "normal", "big");
	CHECK(big->get_content_margin(SIDE_TOP) == 1.0f);
	CHECK(big->get_content_margin(SIDE_RIGHT) == 2.0f);
	CHECK(big->get_content_margin(SIDE_BOTTOM) == 3.0f);
	CHECK(big->get_content_margin(SIDE_LEFT) == 4.0f);
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] every item of the default theme can be set from a style sheet") {
	const String dir = test_dir();
	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	ResourceSaver::save(ImageTexture::create_from_image(image), dir.path_join("all_icon.tres"));
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	ResourceSaver::save(wav, dir.path_join("all_sound.tres"));
	const String icon_url = "url(\"" + dir + "/all_icon.tres\")";
	const String sound_url = "url(\"" + dir + "/all_sound.tres\")";

	Ref<Theme> reference = ThemeDB::get_singleton()->get_default_theme();
	REQUIRE(reference.is_valid());

	// One rule for each item, by the way a sheet reaches that kind of item.
	String css;
	int expected = 0;
	List<StringName> types;
	reference->get_type_list(&types);
	for (const StringName &type : types) {
		for (int dt = 0; dt < Theme::DATA_TYPE_MAX; dt++) {
			List<StringName> names;
			reference->get_theme_item_list((Theme::DataType)dt, type, &names);
			for (const StringName &name : names) {
				expected++;
				switch (dt) {
					case Theme::DATA_TYPE_STYLEBOX:
						css += String(type) + "[item=\"" + name + "\"] { background: #123456; }\n";
						break;
					case Theme::DATA_TYPE_COLOR:
						css += String(type) + "[item=\"" + name + "\"] { color: #123456; }\n";
						break;
					case Theme::DATA_TYPE_CONSTANT:
						css += ":root { --" + type + "-" + name + ": 3; }\n";
						break;
					case Theme::DATA_TYPE_FONT_SIZE:
						css += ":root { --" + type + "-" + name + ": 13px; }\n";
						break;
					case Theme::DATA_TYPE_FONT:
						css += ":root { --" + type + "-" + name + ": \"Some Face\", sans-serif; }\n";
						break;
					case Theme::DATA_TYPE_ICON:
						css += ":root { --" + type + "-" + name + ": " + icon_url + "; }\n";
						break;
					case Theme::DATA_TYPE_SOUND:
						css += ":root { --" + type + "-" + name + ": " + sound_url + "; }\n";
						break;
				}
			}
		}
	}
	REQUIRE(expected > 500);
	Ref<Theme> theme = make_theme(css);

	int missing = 0;
	String first_missing;
	for (const StringName &type : types) {
		for (int dt = 0; dt < Theme::DATA_TYPE_MAX; dt++) {
			List<StringName> names;
			reference->get_theme_item_list((Theme::DataType)dt, type, &names);
			for (const StringName &name : names) {
				if (!theme->is_theme_item_linked((Theme::DataType)dt, name, type)) {
					if (missing++ == 0) {
						first_missing = vformat("%s/%d/%s", type, dt, name);
					}
				}
			}
		}
	}
	CHECK_MESSAGE(missing == 0, vformat("%d of %d items not reached, first: %s", missing, expected, first_missing));
	CHECK(theme->get_stylesheet_warnings().is_empty());
}

static String make_test_image(const String &p_name, int p_size = 16) {
	const String dir = test_dir();
	Ref<Image> image = Image::create_empty(p_size, p_size, false, Image::FORMAT_RGBA8);
	image->fill(Color(0, 0.5f, 1));
	ResourceSaver::save(ImageTexture::create_from_image(image), dir.path_join(p_name));
	return dir + "/" + p_name;
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] -webkit-text-stroke is the text outline, one value per type") {
	Ref<Theme> theme = make_theme(
			"Label { color: #ffffff; -webkit-text-stroke: 3px #112233; }\n"
			"Button { color: #445566; -webkit-text-stroke-width: 2px; }\n"
			"Button:hover { -webkit-text-stroke: 5px red; }\n"
			"LineEdit { -webkit-text-stroke: 1px #010203; }\n"
			"LineEdit[item=\"font_outline_color\"] { color: #ff0000; }\n"
			"HSeparator { -webkit-text-stroke: 1px red; }\n");
	CHECK(theme->get_constant("outline_size", "Label") == 3);
	CHECK(colors_near(theme->get_color("font_outline_color", "Label"), Color::html("#112233")));
	// A width alone takes the text colour, as CSS does.
	CHECK(theme->get_constant("outline_size", "Button") == 2);
	CHECK(colors_near(theme->get_color("font_outline_color", "Button"), Color::html("#445566")));
	// The exact item name wins over the friendly property.
	CHECK(theme->get_constant("outline_size", "LineEdit") == 1);
	CHECK(colors_near(theme->get_color("font_outline_color", "LineEdit"), Color(1, 0, 0)));
	// A state has no outline item of its own, and a type with none says so.
	CHECK(has_warning(theme, ":3: the text outline is one item per type"));
	CHECK(has_warning(theme, "HSeparator has no text outline items"));
	CHECK_FALSE(has_warning(theme, ":1:"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] caret-color and ::selection are the caret and selection colours") {
	Ref<Theme> theme = make_theme(
			"LineEdit { caret-color: #ff8800; color: #aabbcc; }\n"
			"LineEdit::selection { background-color: #224466; color: #ffeedd; }\n"
			"TextEdit { caret-color: #0000ff; }\n"
			"TextEdit:focus { caret-color: #00ff00; }\n"
			"TextEdit::selection { background: #112233; }\n"
			"CodeEdit { caret-color: auto; }\n"
			"Label::selection { color: red; }\n"
			"Button::before { color: red; }\n"
			"RichTextLabel:hover { caret-color: red; }\n"
			"TextEdit::selection { text-decoration: underline; color: #abcdef; }\n"
			"TextEdit[item=\"font_selected_color\"] { color: #123456; }\n");
	CHECK(colors_near(theme->get_color("caret_color", "LineEdit"), Color::html("#ff8800")));
	CHECK(colors_near(theme->get_color("selection_color", "LineEdit"), Color::html("#224466")));
	CHECK(colors_near(theme->get_color("font_selected_color", "LineEdit"), Color::html("#ffeedd")));
	// :focus is the state a caret is seen in, so a rule that names it wins.
	CHECK(colors_near(theme->get_color("caret_color", "TextEdit"), Color::html("#00ff00")));
	CHECK(colors_near(theme->get_color("selection_color", "TextEdit"), Color::html("#112233")));
	// The selected text keeps the colour of ::selection although the rule for the plain text gives the type a colour too, and the exact
	// item name wins over it.
	CHECK(colors_near(theme->get_color("font_color", "LineEdit"), Color::html("#aabbcc")));
	CHECK(colors_near(theme->get_color("font_selected_color", "TextEdit"), Color::html("#123456")));
	// auto leaves the theme's own caret.
	CHECK_FALSE(theme->is_theme_item_linked(Theme::DATA_TYPE_COLOR, "caret_color", "CodeEdit"));
	// The selection rule does not make the box of the control, and the link names the rule.
	CHECK_FALSE(theme->is_theme_item_linked(Theme::DATA_TYPE_STYLEBOX, "normal", "LineEdit"));
	const Dictionary link = theme->get_theme_item_link(Theme::DATA_TYPE_COLOR, "selection_color", "LineEdit");
	CHECK(int(link["line"]) == 2);
	CHECK(has_warning(theme, "Label has no selection items"));
	CHECK(has_warning(theme, ":8: a pseudo-element other than ::selection has no theme item"));
	CHECK(has_warning(theme, ":9: caret-color is read from a rule with no state"));
	CHECK(has_warning(theme, ":10: only color and background-color are read inside ::selection"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] percentage radii and padding: 50% is a pill, the rest warns") {
	Ref<Theme> theme = make_theme(
			"PanelContainer { background: #202020; border-radius: 50%; }\n"
			"Panel { background: #202020; border-radius: 25%; }\n"
			"Tree { background: #202020; border-radius: 10px / 20px; }\n"
			"Button { background: #202020; padding: 10%; }\n");
	Ref<StyleBoxFlat> pill = flat(theme, "panel", "PanelContainer");
	for (int i = 0; i < 4; i++) {
		CHECK(pill->get_corner_radius((Corner)i) >= 1024);
	}
	CHECK_FALSE(has_warning(theme, ":1:"));
	Ref<StyleBoxFlat> quarter = flat(theme, "panel", "Panel");
	CHECK(quarter->get_corner_radius(CORNER_TOP_LEFT) == 0);
	CHECK(has_warning(theme, ":2: a percentage border-radius below 50%"));
	CHECK(flat(theme, "panel", "Tree")->get_corner_radius(CORNER_TOP_LEFT) == 10);
	CHECK(has_warning(theme, ":3: an elliptical corner"));
	CHECK(flat(theme, "normal", "Button")->get_content_margin(SIDE_LEFT) == 0.0f);
	CHECK(has_warning(theme, ":4: a percentage padding has no Godot equivalent"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a gradient on a plain box is a StyleBoxTexture, on a shaped one its middle colour with a warning") {
	Ref<Theme> theme = make_theme(
			"PanelContainer { background: linear-gradient(to bottom, #ff0000, #0000ff); padding: 4px 6px; }\n"
			"Panel { background: linear-gradient(90deg, #ff0000 0%, #00ff00 30%, #0000ff); }\n"
			"Button { background: linear-gradient(#ff0000, #0000ff); border-radius: 4px; }\n"
			"Tree { background: conic-gradient(red, blue); }\n"
			"ItemList { background: radial-gradient(#ffffff, #000000); }\n"
			"LineEdit { background: linear-gradient(#ff0000, #0000ff 20px); }\n"
			"Label { background: linear-gradient(#ff0000, #0000ff), linear-gradient(#00ff00, #ffff00); }\n");
	Ref<StyleBoxTexture> down = theme->get_stylebox("panel", "PanelContainer");
	REQUIRE(down.is_valid());
	Ref<GradientTexture2D> texture = down->get_texture();
	REQUIRE(texture.is_valid());
	CHECK(texture->get_fill() == GradientTexture2D::FILL_LINEAR);
	CHECK(texture->get_fill_from().is_equal_approx(Vector2(0.5f, 0.0f)));
	CHECK(texture->get_fill_to().is_equal_approx(Vector2(0.5f, 1.0f)));
	CHECK(colors_near(texture->get_gradient()->get_color(0), Color(1, 0, 0)));
	CHECK(colors_near(texture->get_gradient()->get_color(1), Color(0, 0, 1)));
	CHECK(down->get_content_margin(SIDE_TOP) == 4.0f);
	CHECK(down->get_content_margin(SIDE_LEFT) == 6.0f);

	Ref<StyleBoxTexture> across = theme->get_stylebox("panel", "Panel");
	REQUIRE(across.is_valid());
	Ref<GradientTexture2D> across_texture = across->get_texture();
	CHECK(across_texture->get_fill_from().is_equal_approx(Vector2(0.0f, 0.5f)));
	CHECK(across_texture->get_fill_to().is_equal_approx(Vector2(1.0f, 0.5f)));
	Ref<::Gradient> stops = across_texture->get_gradient();
	REQUIRE(stops->get_point_count() == 3);
	CHECK(Math::is_equal_approx(stops->get_offset(1), 0.3f));
	CHECK(Math::is_equal_approx(stops->get_offset(2), 1.0f));

	// With a radius the gradient is drawn over the box's shape by a StyleBoxCss (task 353), with no warning.
	Ref<StyleBoxCss> shaped = theme->get_stylebox("normal", "Button");
	REQUIRE(shaped.is_valid());
	CHECK(shaped->get_layer_count() == 1);
	REQUIRE(shaped->get_base().is_valid());
	CHECK(shaped->get_base()->get_corner_radius(CORNER_TOP_LEFT) == 4);
	CHECK_FALSE(has_warning(theme, ":3:"));
	// Conic has no texture of its own.
	CHECK(has_warning(theme, ":4: a conic-gradient() has no StyleBox equivalent"));
	CHECK(Object::cast_to<StyleBoxEmpty>(theme->get_stylebox("panel", "Tree").ptr()));
	Ref<StyleBoxTexture> radial = theme->get_stylebox("panel", "ItemList");
	REQUIRE(radial.is_valid());
	Ref<GradientTexture2D> radial_texture = radial->get_texture();
	CHECK(radial_texture->get_fill() == GradientTexture2D::FILL_RADIAL);
	CHECK(radial_texture->get_fill_from().is_equal_approx(Vector2(0.5f, 0.5f)));
	CHECK(Math::abs((radial_texture->get_fill_to() - radial_texture->get_fill_from()).length() - 0.7071f) < 0.01f);
	CHECK(has_warning(theme, ":6: a gradient stop at a length"));
	CHECK(has_warning(theme, ":7: more than one background image or gradient"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] a background image is a stretched StyleBoxTexture, and says what it cannot do") {
	const String image = make_test_image("bg.tres");
	const String url = "url(\"" + image + "\")";
	Ref<Theme> theme = make_theme(
			"PanelContainer { background: " + url + "; background-size: 100% 100%; }\n" +
			"Panel { background-image: " + url + "; background-color: #ffffff; }\n" +
			"Button { background: " + url + " #202020; border: 1px solid red; }\n" +
			"Tree { background: url(\"user://html_ui_theme_stylesheet/none.png\"); }\n");
	Ref<StyleBoxTexture> fill = theme->get_stylebox("panel", "PanelContainer");
	REQUIRE(fill.is_valid());
	CHECK(fill->get_texture().is_valid());
	CHECK(fill->get_texture()->get_size() == Size2(16, 16));
	CHECK_FALSE(has_warning(theme, ":1:"));
	CHECK(Object::cast_to<StyleBoxTexture>(theme->get_stylebox("panel", "Panel").ptr()));
	CHECK(has_warning(theme, ":2: a StyleBox cannot place, size or tile a background image"));
	CHECK(has_warning(theme, ":2: the background colour behind a background image is not drawn"));
	// A border means a StyleBoxCss (task 353): the colour and border stay, and the image is drawn over the colour.
	Ref<StyleBoxCss> bordered = theme->get_stylebox("normal", "Button");
	REQUIRE(bordered.is_valid());
	CHECK(colors_near(bordered->get_base()->get_bg_color(), Color::html("#202020")));
	CHECK(bordered->get_layer_count() == 1);
	CHECK(has_warning(theme, ":3: a StyleBox cannot place, size or tile a background image"));
	CHECK_FALSE(has_warning(theme, ":3: a background image on a box with a border"));
	CHECK(has_warning(theme, ":4: background image: 'user://html_ui_theme_stylesheet/none.png' is not a texture that loads"));
}

TEST_CASE("[HtmlUI][ThemeStylesheet][SceneTree] border-image is a nine-patch StyleBoxTexture") {
	const String image = make_test_image("nine.tres");
	const String url = "url(\"" + image + "\")";
	Ref<Theme> theme = make_theme(
			"Button { border: 4px solid transparent; padding: 3px; border-image: " + url + " 4 fill round stretch; }\n" +
			"Button:hover { border: 6px solid transparent; border-image: " + url + " 4 / 6px; border-radius: 3px; box-shadow: 0 0 4px red; }\n" +
			"Panel { border: 2px solid transparent; border-image: " + url + " 25% 4 / 2px / 3px repeat; }\n" +
			"Tree { border: 2px solid red; border-image-source: linear-gradient(red, blue); border-image-slice: 1; }\n");
	Ref<StyleBoxTexture> normal = theme->get_stylebox("normal", "Button");
	REQUIRE(normal.is_valid());
	CHECK(normal->get_texture().is_valid());
	for (int i = 0; i < 4; i++) {
		CHECK(normal->get_texture_margin((Side)i) == 4.0f);
		CHECK(normal->get_content_margin((Side)i) == 7.0f);
	}
	CHECK(normal->is_draw_center_enabled());
	CHECK(normal->get_h_axis_stretch_mode() == StyleBoxTexture::AXIS_STRETCH_MODE_TILE_FIT);
	CHECK(normal->get_v_axis_stretch_mode() == StyleBoxTexture::AXIS_STRETCH_MODE_STRETCH);
	CHECK_FALSE(has_warning(theme, ":1:"));
	// Without fill the middle is not drawn; the edges are the slice, not the border width, and a radius and a shadow have no place.
	Ref<StyleBoxTexture> hover = theme->get_stylebox("hover", "Button");
	REQUIRE(hover.is_valid());
	CHECK_FALSE(hover->is_draw_center_enabled());
	CHECK(has_warning(theme, ":2: a StyleBoxTexture draws the edges of a border-image at the size of the slice"));
	CHECK(has_warning(theme, ":2: border-image-width has no StyleBox equivalent"));
	CHECK(has_warning(theme, ":2: a border-image is drawn by a StyleBoxTexture, which has no background colour, border-radius or box-shadow"));
	// A percentage slice is of the image, and the outset is the expand margin.
	Ref<StyleBoxTexture> panel = theme->get_stylebox("panel", "Panel");
	REQUIRE(panel.is_valid());
	CHECK(panel->get_texture_margin(SIDE_TOP) == 4.0f); // 25% of 16
	CHECK(panel->get_texture_margin(SIDE_RIGHT) == 4.0f);
	CHECK(panel->get_expand_margin(SIDE_LEFT) == 3.0f);
	CHECK(panel->get_h_axis_stretch_mode() == StyleBoxTexture::AXIS_STRETCH_MODE_TILE);
	CHECK(has_warning(theme, ":4: a border-image-source that is not a url()"));
	// The box of the rule is still made, as a flat one, when the image cannot be.
	CHECK(Object::cast_to<StyleBoxFlat>(theme->get_stylebox("panel", "Tree").ptr()));
}

} // namespace TestHtmlUIThemeStylesheet
