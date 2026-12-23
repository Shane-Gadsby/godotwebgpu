/**************************************************************************/
/*  test_html_ui_stylesheet_links.h                                       */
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
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/2d/node_2d.h"
#ifndef _3D_DISABLED
#include "scene/3d/mesh_instance_3d.h"
#endif
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/style/stylesheet_variables.h"
#include "modules/html_ui/theme/stylesheet_links.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_view.h"

// Properties that follow a style sheet variable (theme/stylesheet_links.h): the @font-face scan, which kind of value a property
// takes, what fits (and the conversions), what a picker lists, how a link is stored and read back with and without the style
// sheet, and a link following the sheet as it is edited.

namespace TestHtmlUIStylesheetLinks {

using namespace HtmlUI;

static CssTokenList tokens(const String &p_text) {
	CssTokenList out;
	css_tokenize(p_text, out);
	return out;
}

static bool fits(LinkKind p_kind, const String &p_text, double *r_number = nullptr, bool *r_converted = nullptr) {
	LinkFit fit;
	const bool ok = StylesheetLinks::fit_tokens(p_kind, tokens(p_text), fit);
	if (r_number) {
		*r_number = fit.number;
	}
	if (r_converted) {
		*r_converted = fit.converted;
	}
	return ok;
}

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

// Makes a theme the project theme for the length of a test.
struct ProjectTheme {
	Ref<Theme> previous;
	ProjectTheme(const Ref<Theme> &p_theme) {
		previous = ThemeDB::get_singleton()->get_project_theme();
		ThemeDB::get_singleton()->set_project_theme(p_theme);
	}
	~ProjectTheme() {
		ThemeDB::get_singleton()->set_project_theme(previous);
	}
};

static String test_dir() {
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_stylesheet_links"));
	return "user://html_ui_stylesheet_links";
}

TEST_CASE("[HtmlUI][StylesheetLinks] the scan lists the @font-face rules of a file, with their urls and lines") {
	const String css =
			":root { --a: 1px; }\n"
			"@font-face { font-family: \"Inter\"; src: url(fonts/inter.ttf); font-weight: 600; }\n"
			"@font-face {\n\tfont-family: Brand Sans;\n\tsrc: local(\"Brand\"), url('brand.woff2') format('woff2');\n\tfont-style: italic;\n}\n"
			"@font-face { src: url(x.ttf); }\n";
	const StylesheetFileScan scan = StylesheetVariables::scan_text(css, "res://ui/theme.css");
	REQUIRE(scan.font_faces.size() == 2);
	CHECK(scan.font_faces[0].family == "Inter");
	CHECK(scan.font_faces[0].url == "res://ui/fonts/inter.ttf");
	CHECK(scan.font_faces[0].weight == 600);
	CHECK(scan.font_faces[0].line == 2);
	CHECK(scan.font_faces[1].family == "Brand Sans");
	CHECK(scan.font_faces[1].url == "res://ui/brand.woff2");
	CHECK(scan.font_faces[1].italic);
	CHECK(scan.font_faces[1].line == 3);

	// In an html file the faces of every <style> element, on the file's own lines.
	const StylesheetFileScan page = StylesheetVariables::scan_text("<html><head>\n<style>\n@font-face { font-family: Page; src: url(p.ttf); }\n</style></head></html>", "res://page.html");
	REQUIRE(page.font_faces.size() == 1);
	CHECK(page.font_faces[0].family == "Page");
	CHECK(page.font_faces[0].line == 3);
}

TEST_CASE("[HtmlUI][StylesheetLinks] a property's hints say which kind of value it takes") {
	CHECK(StylesheetLinks::kind_for_property(Variant::INT, PROPERTY_HINT_RANGE, "0,100,1,or_greater,suffix:px", "corner_radius_top_left") == LINK_LENGTH);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "0,1,0.001", "visible_ratio") == LINK_NUMBER);
	CHECK(StylesheetLinks::kind_for_property(Variant::INT, PROPERTY_HINT_NONE, "", "max_lines") == LINK_NUMBER);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "0,100,1,suffix:%", "x") == LINK_PERCENT);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "-360,360,0.1,or_less,or_greater,radians_as_degrees", "rotation") == LINK_ANGLE_RADIANS);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "-360,360,0.1,suffix:°", "rotation_degrees") == LINK_ANGLE_DEGREES);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "0,10,0.01,suffix:s", "wait_time") == LINK_TIME_SECONDS);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "0,10,0.01,suffix:ms", "x") == LINK_TIME_MILLISECONDS);
	CHECK(StylesheetLinks::kind_for_property(Variant::COLOR, PROPERTY_HINT_NONE, "", "modulate") == LINK_COLOR);
	CHECK(StylesheetLinks::kind_for_property(Variant::OBJECT, PROPERTY_HINT_RESOURCE_TYPE, "Font", "theme_override_fonts/font") == LINK_FONT);
	// Theme overrides: a constant and a font size are lengths or numbers, as the Theme mapping reads them.
	CHECK(StylesheetLinks::kind_for_property(Variant::INT, PROPERTY_HINT_RANGE, "-16384,16384", "theme_override_constants/margin_left") == LINK_LENGTH_OR_NUMBER);
	CHECK(StylesheetLinks::kind_for_property(Variant::INT, PROPERTY_HINT_RANGE, "1,256,1,or_greater,suffix:px", "theme_override_font_sizes/font_size") == LINK_LENGTH_OR_NUMBER);
	// What a style sheet cannot give: enums, flags, a size in metres, a texture.
	CHECK(StylesheetLinks::kind_for_property(Variant::INT, PROPERTY_HINT_ENUM, "A,B", "mode") == LINK_NONE);
	CHECK(StylesheetLinks::kind_for_property(Variant::INT, PROPERTY_HINT_LAYERS_2D_PHYSICS, "", "collision_layer") == LINK_NONE);
	CHECK(StylesheetLinks::kind_for_property(Variant::FLOAT, PROPERTY_HINT_RANGE, "0,10,0.1,suffix:m", "radius") == LINK_NONE);
	CHECK(StylesheetLinks::kind_for_property(Variant::OBJECT, PROPERTY_HINT_RESOURCE_TYPE, "Texture2D", "texture") == LINK_NONE);
	CHECK(StylesheetLinks::kind_for_property(Variant::STRING, PROPERTY_HINT_NONE, "", "text") == LINK_NONE);
}

TEST_CASE("[HtmlUI][StylesheetLinks] a px field takes lengths and nothing else; em, rem and pt are converted by one rule") {
	double n = 0;
	bool converted = false;
	CHECK(fits(LINK_LENGTH, "8px", &n, &converted));
	CHECK(n == 8.0);
	CHECK_FALSE(converted);
	CHECK(fits(LINK_LENGTH, "1.5rem", &n, &converted));
	CHECK(n == 24.0);
	CHECK(converted);
	CHECK(fits(LINK_LENGTH, "2em", &n, &converted));
	CHECK(n == 32.0);
	CHECK(fits(LINK_LENGTH, "12pt", &n, &converted));
	CHECK(n == 16.0);
	CHECK(converted);
	CHECK(fits(LINK_LENGTH, "0", &n));
	CHECK(n == 0.0);
	CHECK(fits(LINK_LENGTH, "calc(2 * 8px)", &n));
	CHECK(n == 16.0);
	CHECK(fits(LINK_LENGTH, "calc(1rem + 4px)", &n));
	CHECK(n == 20.0);
	// Refused: a bare number (a ratio is not a size), a percentage, units that need a viewport or a font, an angle, a keyword.
	CHECK_FALSE(fits(LINK_LENGTH, "1.5"));
	CHECK_FALSE(fits(LINK_LENGTH, "50%"));
	CHECK_FALSE(fits(LINK_LENGTH, "10vw"));
	CHECK_FALSE(fits(LINK_LENGTH, "2ch"));
	CHECK_FALSE(fits(LINK_LENGTH, "90deg"));
	CHECK_FALSE(fits(LINK_LENGTH, "auto"));
	CHECK_FALSE(fits(LINK_LENGTH, "4px 8px"));
	CHECK_FALSE(fits(LINK_LENGTH, "#fff"));
	// A Theme constant or font size also reads a bare number (the Theme mapping does).
	CHECK(fits(LINK_LENGTH_OR_NUMBER, "6", &n));
	CHECK(n == 6.0);
	CHECK(fits(LINK_LENGTH_OR_NUMBER, "6px", &n));
	CHECK_FALSE(fits(LINK_LENGTH_OR_NUMBER, "6%"));
}

TEST_CASE("[HtmlUI][StylesheetLinks] numbers, percentages, angles, durations and colours") {
	double n = 0;
	bool converted = false;
	CHECK(fits(LINK_NUMBER, "1.5", &n));
	CHECK(n == 1.5);
	CHECK(fits(LINK_NUMBER, "calc(3 / 2)", &n));
	CHECK(n == 1.5);
	CHECK_FALSE(fits(LINK_NUMBER, "8px"));
	CHECK_FALSE(fits(LINK_NUMBER, "50%"));
	CHECK_FALSE(fits(LINK_NUMBER, "calc(1px * 2)"));
	CHECK(fits(LINK_PERCENT, "40%", &n));
	CHECK(n == 40.0);
	CHECK_FALSE(fits(LINK_PERCENT, "0.4"));
	CHECK(fits(LINK_ANGLE_DEGREES, "0.25turn", &n, &converted));
	CHECK(n == 90.0);
	CHECK(converted);
	CHECK(fits(LINK_ANGLE_DEGREES, "100grad", &n));
	CHECK(Math::is_equal_approx(n, 90.0));
	CHECK(fits(LINK_ANGLE_RADIANS, "180deg", &n));
	CHECK(Math::is_equal_approx(n, Math::PI));
	CHECK_FALSE(fits(LINK_ANGLE_DEGREES, "10px"));
	CHECK_FALSE(fits(LINK_ANGLE_DEGREES, "90"));
	CHECK(fits(LINK_TIME_SECONDS, "250ms", &n, &converted));
	CHECK(n == 0.25);
	CHECK(converted);
	CHECK(fits(LINK_TIME_MILLISECONDS, "0.5s", &n));
	CHECK(n == 500.0);
	CHECK_FALSE(fits(LINK_TIME_SECONDS, "2"));

	LinkFit fit;
	CHECK(StylesheetLinks::fit_tokens(LINK_COLOR, tokens("#3366ff"), fit));
	CHECK(fit.color.is_equal_approx(Color::html("#3366ff")));
	CHECK(StylesheetLinks::fit_tokens(LINK_COLOR, tokens("color-mix(in srgb, white, black)"), fit));
	CHECK_FALSE(StylesheetLinks::fit_tokens(LINK_COLOR, tokens("12px"), fit));
}

TEST_CASE("[HtmlUI][StylesheetLinks] a font field takes lists of families, not any identifier") {
	LinkFit fit;
	CHECK(StylesheetLinks::fit_tokens(LINK_FONT, tokens("\"Inter\", system-ui, sans-serif"), fit));
	REQUIRE(fit.families.size() == 3);
	CHECK(fit.families[0] == "Inter");
	CHECK(StylesheetLinks::fit_tokens(LINK_FONT, tokens("Open Sans, serif"), fit));
	CHECK(fit.families[0] == "Open Sans");
	CHECK(StylesheetLinks::fit_tokens(LINK_FONT, tokens("monospace"), fit));
	// A bare identifier is a family only when something says so: its name, or being a generic family.
	CHECK_FALSE(StylesheetLinks::fit_tokens(LINK_FONT, tokens("center"), fit, "--align"));
	CHECK(StylesheetLinks::fit_tokens(LINK_FONT, tokens("Roboto"), fit, "--font-body"));
	CHECK_FALSE(StylesheetLinks::fit_tokens(LINK_FONT, tokens("inherit"), fit, "--font-body"));
	CHECK_FALSE(StylesheetLinks::fit_tokens(LINK_FONT, tokens("12px"), fit, "--font-size"));
	CHECK_FALSE(StylesheetLinks::fit_tokens(LINK_FONT, tokens("Inter,"), fit, "--font"));
}

TEST_CASE("[HtmlUI][StylesheetLinks] a picker lists the variables that fit, by file, with the value each gives") {
	StylesheetVariableIndex index;
	index.set_file(StylesheetVariables::scan_text(
			":root { --radius: 8px; --radius-lg: calc(var(--radius) * 2); --gap: 1rem; --ratio: 1.5; --brand: #3366ff; --font-body: \"Inter\", sans-serif; --pad: var(--gap); --align: center; }\n"
			".dark { --gap: 20px; }\n"
			"@font-face { font-family: \"Brand\"; src: url(brand.ttf); }\n",
			"res://a.css"));
	index.set_file(StylesheetVariables::scan_text("<style>:root { --size: 14px; }\n@font-face { font-family: Brand; src: url(b.ttf); }\n@font-face { font-family: Other; src: url(o.ttf); }</style>", "res://b.html"));
	index.resolve();

	Vector<LinkCandidate> lengths = StylesheetLinks::list_candidates(index, LINK_LENGTH);
	HashMap<String, LinkCandidate> by_label;
	for (const LinkCandidate &c : lengths) {
		by_label[c.label] = c;
	}
	CHECK(by_label.has("--radius"));
	CHECK(by_label["--radius"].detail == "8 px");
	CHECK(by_label.has("--radius-lg"));
	CHECK(by_label["--radius-lg"].detail == "16 px");
	CHECK(by_label.has("--size"));
	CHECK(by_label["--size"].file == "res://b.html");
	// --gap is declared twice in a.css: each is listed with its selector, and 1rem is shown converted.
	CHECK(by_label.has("--gap  (:root)"));
	CHECK(by_label["--gap  (:root)"].detail == "16 px");
	CHECK(by_label["--gap  (:root)"].converted);
	CHECK(by_label.has("--gap  (.dark)"));
	CHECK(by_label["--gap  (.dark)"].detail == "20 px");
	CHECK(by_label.has("--pad"));
	CHECK_FALSE(by_label.has("--ratio"));
	CHECK_FALSE(by_label.has("--brand"));
	CHECK_FALSE(by_label.has("--font-body"));
	CHECK_FALSE(by_label.has("--align"));

	Vector<LinkCandidate> numbers = StylesheetLinks::list_candidates(index, LINK_NUMBER);
	REQUIRE(numbers.size() == 1);
	CHECK(numbers[0].name == "--ratio");

	Vector<LinkCandidate> colours = StylesheetLinks::list_candidates(index, LINK_COLOR);
	REQUIRE(colours.size() == 1);
	CHECK(colours[0].name == "--brand");

	// Fonts: the variables that are lists of families, and each @font-face family once per file.
	Vector<LinkCandidate> fonts = StylesheetLinks::list_candidates(index, LINK_FONT);
	int variables = 0;
	int faces = 0;
	bool inter = false;
	for (const LinkCandidate &c : fonts) {
		if (c.is_face) {
			faces++;
			CHECK(c.expression == "font-face(\"" + c.name + "\")");
		} else {
			variables++;
			inter = inter || c.name == "--font-body";
		}
	}
	CHECK(inter);
	CHECK(variables == 1);
	CHECK(faces == 3); // Brand in each file, Other in one.
}

TEST_CASE("[HtmlUI][StylesheetLinks] expressions are var(--name) or font-face(\"Family\")") {
	CHECK(StylesheetLinks::parse_expression("var(--a)").variable == "--a");
	CHECK(StylesheetLinks::parse_expression("--a").expression == "var(--a)");
	CHECK(StylesheetLinks::parse_expression("var(--a, 4px)").variable == "--a");
	CHECK(StylesheetLinks::parse_expression("font-face(\"Open Sans\")").font_face == "Open Sans");
	CHECK(StylesheetLinks::parse_expression("font-face('X')").expression == "font-face(\"X\")");
	CHECK_FALSE(StylesheetLinks::parse_expression("8px").valid());
	CHECK_FALSE(StylesheetLinks::parse_expression("var(a)").valid());
	CHECK_FALSE(StylesheetLinks::parse_expression("").valid());
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a resource property follows a variable, is stored, and survives a project without the style sheet") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --radius: 12px; --width: 3px; --ratio: 0.5; }\n", &sheet);
	ProjectTheme project(theme);

	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_corner_radius(CORNER_TOP_LEFT, 4);
	REQUIRE(StylesheetLinks::set_link(box.ptr(), "corner_radius_top_left", "var(--radius)"));
	CHECK(box->get_corner_radius(CORNER_TOP_LEFT) == 12);
	CHECK(StylesheetLinks::get_link(box.ptr(), "corner_radius_top_left") == "var(--radius)");
	// Hidden from the inspector's Metadata section, kept in the saved file.
	CHECK(box->has_meta("_stylesheet_links"));

	// It does not fit: a ratio is not a length. The property keeps its value.
	box->set_border_width(SIDE_LEFT, 5);
	REQUIRE(StylesheetLinks::set_link(box.ptr(), "border_width_left", "var(--ratio)"));
	CHECK(box->get_border_width(SIDE_LEFT) == 5);
	REQUIRE(StylesheetLinks::set_link(box.ptr(), "border_width_left", "var(--width)"));
	CHECK(box->get_border_width(SIDE_LEFT) == 3);

	// Saved as text with the last value and the link.
	const String path = test_dir().path_join("link_box.tres");
	REQUIRE(ResourceSaver::save(box, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("corner_radius_top_left = 12"));
	CHECK(text.contains("metadata/_stylesheet_links"));
	CHECK(text.contains("var(--radius)"));

	// Loaded into a project whose theme has the variable with another value: the link brings it up to date (deferred, as a
	// scene's remaining properties are still being set).
	sheet->set_source(":root { --radius: 20px; --width: 1px; }\n");
	Ref<StyleBoxFlat> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(StylesheetLinks::get_link(loaded.ptr(), "corner_radius_top_left") == "var(--radius)");
	MessageQueue::get_singleton()->flush();
	CHECK(loaded->get_corner_radius(CORNER_TOP_LEFT) == 20);
	CHECK(loaded->get_border_width(SIDE_LEFT) == 1);

	// A project without the variable (no style sheet): the property keeps the value the file saved.
	sheet->set_source(":root { --other: 1px; }\n");
	Ref<StyleBoxFlat> orphan = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(orphan.is_valid());
	MessageQueue::get_singleton()->flush();
	CHECK(orphan->get_corner_radius(CORNER_TOP_LEFT) == 12);
	CHECK(orphan->get_border_width(SIDE_LEFT) == 3);

	// A build without the module never installs the hook: the link is plain metadata, the value is the saved one.
	StylesheetLinks::uninstall();
	Ref<StyleBoxFlat> bare = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	StylesheetLinks::install();
	REQUIRE(bare.is_valid());
	sheet->set_source(":root { --radius: 33px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(bare->get_corner_radius(CORNER_TOP_LEFT) == 12);
	CHECK(bare->has_meta("_stylesheet_links"));
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a link follows the style sheet as it is edited, and unlinking keeps the value") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --radius: 12px; --tilt: 90deg; --ratio: 0.25; }\n", &sheet);
	ProjectTheme project(theme);

	Ref<StyleBoxFlat> box;
	box.instantiate();
	StylesheetLinks::set_link(box.ptr(), "corner_radius_top_left", "var(--radius)");
	StylesheetLinks::set_link(box.ptr(), "corner_radius_bottom_right", "var(--radius)");
	CHECK(box->get_corner_radius(CORNER_BOTTOM_RIGHT) == 12);

	Label *label = memnew(Label);
	SceneTree::get_singleton()->get_root()->add_child(label);
	StylesheetLinks::set_link(label, "rotation", "var(--tilt)");
	StylesheetLinks::set_link(label, "visible_ratio", "var(--ratio)");
	CHECK(Math::is_equal_approx((double)label->get_rotation(), Math::PI / 2));
	CHECK(Math::is_equal_approx((double)label->get_visible_ratio(), 0.25));

	sheet->set_source(":root { --radius: 2px; --tilt: 0.5turn; --ratio: 1; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(box->get_corner_radius(CORNER_TOP_LEFT) == 2);
	CHECK(box->get_corner_radius(CORNER_BOTTOM_RIGHT) == 2);
	CHECK(Math::is_equal_approx((double)label->get_rotation(), Math::PI));
	CHECK(Math::is_equal_approx((double)label->get_visible_ratio(), 1.0));

	// Unlink one: it keeps 2, stops following, and the other still follows.
	StylesheetLinks::set_link(box.ptr(), "corner_radius_top_left", "");
	CHECK_FALSE(StylesheetLinks::has_link(box.ptr(), "corner_radius_top_left"));
	CHECK(StylesheetLinks::has_link(box.ptr(), "corner_radius_bottom_right"));
	sheet->set_source(":root { --radius: 30px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(box->get_corner_radius(CORNER_TOP_LEFT) == 2);
	CHECK(box->get_corner_radius(CORNER_BOTTOM_RIGHT) == 30);
	// Unlinking the last link removes the metadata.
	StylesheetLinks::set_link(box.ptr(), "corner_radius_bottom_right", "");
	CHECK_FALSE(box->has_meta("_stylesheet_links"));
	memdelete(label);
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a node takes the variable of the theme nearest to it") {
	Ref<Theme> near_theme = make_theme(":root { --pad: 7px; }\n");
	Ref<CssStyleSheet> far_sheet;
	Ref<Theme> far_theme = make_theme(":root { --pad: 3px; --only-far: 9px; }\n", &far_sheet);
	ProjectTheme project(far_theme);

	Control *parent = memnew(Control);
	parent->set_theme(near_theme);
	Button *button = memnew(Button);
	parent->add_child(button);
	SceneTree::get_singleton()->get_root()->add_child(parent);

	StylesheetLinks::set_link(button, "theme_override_constants/h_separation", "var(--pad)");
	CHECK(button->get_theme_constant("h_separation") == 7);
	// The project's theme has what the nearer one lacks.
	StylesheetLinks::set_link(button, "theme_override_constants/icon_max_width", "var(--only-far)");
	CHECK(button->get_theme_constant("icon_max_width") == 9);

	StylesheetLinks::Variable variable;
	REQUIRE(StylesheetLinks::find_variable(button, "--pad", variable));
	CHECK(variable.source == StylesheetLinks::SOURCE_THEME);
	CHECK(variable.theme == near_theme);
	CHECK_FALSE(StylesheetLinks::find_variable(button, "--nothing", variable));
	memdelete(parent);
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a component of a vector follows a variable of the kind the vector's hint says") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --gap: 12px; --ratio: 0.5; }\n", &sheet);
	ProjectTheme project(theme);

	Node2D *node = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(node);
	node->set_position(Vector2(1, 2));
	REQUIRE(StylesheetLinks::set_link(node, "position:x", "var(--gap)"));
	CHECK(node->get_position() == Vector2(12, 2)); // only x follows
	CHECK(StylesheetLinks::get_link(node, "position:x") == "var(--gap)");
	CHECK(StylesheetLinks::get_link(node, "position:y").is_empty());
	// Position is in px, so the component takes a length and a plain number does not fit it.
	StylesheetLinks::set_link(node, "position:y", "var(--ratio)");
	CHECK(node->get_position() == Vector2(12, 2));

	sheet->set_source(":root { --gap: 30px; --ratio: 0.5; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(node->get_position() == Vector2(30, 2));
	// The script's own call (ThemeDB) says the same through the same path.
	CHECK(ThemeDB::get_singleton()->get_property_links(node).has("position:x"));
	StylesheetLinks::set_link(node, "position:x", "");
	sheet->set_source(":root { --gap: 3px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(node->get_position() == Vector2(30, 2)); // unlinked: it keeps what it had
	memdelete(node);
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a Control override uses 262's link, saved with its value, and unlinking keeps the value") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --size: 22px; --accent: #ff8800; }\n", &sheet);
	Button *button = memnew(Button);
	button->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(button);

	REQUIRE(StylesheetLinks::set_link(button, "theme_override_font_sizes/font_size", "var(--size)"));
	REQUIRE(StylesheetLinks::set_link(button, "theme_override_colors/font_color", "var(--accent)"));
	CHECK(button->get_theme_font_size("font_size") == 22);
	// Both the metadata link and 262's own are set.
	CHECK(button->get_theme_override_link(Theme::DATA_TYPE_FONT_SIZE, "font_size") == "var(--size)");
	CHECK(StylesheetLinks::get_link(button, "theme_override_font_sizes/font_size") == "var(--size)");

	// The override's value is stored beside the link now (it was not in 262's first version).
	bool stored = false;
	List<PropertyInfo> props;
	button->get_property_list(&props);
	for (const PropertyInfo &pi : props) {
		if (pi.name == "theme_override_font_sizes/font_size") {
			stored = pi.usage & PROPERTY_USAGE_STORAGE;
		}
	}
	CHECK(stored);

	// The variable gone: the override keeps its value.
	sheet->set_source(":root { --other: 1px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(button->get_theme_font_size("font_size") == 22);

	// Unlinking keeps it as an ordinary override that no sheet edit moves.
	StylesheetLinks::set_link(button, "theme_override_font_sizes/font_size", "");
	CHECK_FALSE(button->has_theme_override_link(Theme::DATA_TYPE_FONT_SIZE, "font_size"));
	CHECK_FALSE(StylesheetLinks::has_link(button, "theme_override_font_sizes/font_size"));
	sheet->set_source(":root { --size: 40px; }\n");
	MessageQueue::get_singleton()->flush();
	CHECK(button->get_theme_font_size("font_size") == 22);
	CHECK(StylesheetLinks::get_links(button).size() == 1);
	memdelete(button);
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a node scene stores the links and a loaded one follows them") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --size: 22px; }\n", &sheet);
	ProjectTheme project(theme);

	Label *label = memnew(Label);
	label->set_name("Linked");
	label->add_theme_font_size_override("font_size", 5);
	StylesheetLinks::set_link(label, "theme_override_font_sizes/font_size", "var(--size)");
	CHECK(label->get_theme_font_size("font_size") == 22);

	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(label) == OK);
	memdelete(label);
	const String path = test_dir().path_join("linked.tscn");
	REQUIRE(ResourceSaver::save(packed, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("theme_override_font_sizes/font_size = 22"));
	CHECK(text.contains("theme_override_links"));
	CHECK(text.contains("metadata/_stylesheet_links"));

	sheet->set_source(":root { --size: 31px; }\n");
	Ref<PackedScene> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	Label *instance = Object::cast_to<Label>(loaded->instantiate());
	REQUIRE(instance);
	SceneTree::get_singleton()->get_root()->add_child(instance);
	MessageQueue::get_singleton()->flush();
	CHECK(instance->get_theme_font_size("font_size") == 31);
	memdelete(instance);
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a font follows a family variable or an @font-face rule") {
	const String dir = test_dir();
	Ref<FontFile> face_file;
	face_file.instantiate();
	REQUIRE(ResourceSaver::save(face_file, dir.path_join("face.tres")) == OK);

	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(
			":root { --font-body: \"Inter\", sans-serif; --size: 3px; }\n"
			"@font-face { font-family: \"Brand\"; src: url(\"" +
					dir.path_join("face.tres") + "\"); }\n",
			&sheet);
	ProjectTheme project(theme);

	Label *label = memnew(Label);
	SceneTree::get_singleton()->get_root()->add_child(label);
	REQUIRE(StylesheetLinks::set_link(label, "theme_override_fonts/font", "var(--font-body)"));
	Ref<SystemFont> system = label->get_theme_font("font");
	REQUIRE(system.is_valid());
	REQUIRE(system->get_font_names().size() == 2);
	CHECK(system->get_font_names()[0] == "Inter");

	// A variable that is not a list of families leaves the font alone.
	Ref<Font> before = label->get_theme_font("font");
	StylesheetLinks::set_link(label, "theme_override_fonts/font", "var(--size)");
	CHECK(label->get_theme_font("font") == before);

	// An @font-face family: the file its url names.
	REQUIRE(StylesheetLinks::set_link(label, "theme_override_fonts/font", "font-face(\"Brand\")"));
	Ref<FontFile> file = label->get_theme_font("font");
	REQUIRE(file.is_valid());
	CHECK(file->get_path() == dir.path_join("face.tres"));

	// And a family no rule defines is not followed.
	StylesheetLinks::set_link(label, "theme_override_fonts/font", "font-face(\"Missing\")");
	CHECK(label->get_theme_font("font")->get_path() == dir.path_join("face.tres"));

	// A font picker's list names both kinds.
	StylesheetVariableIndex index;
	index.set_file(StylesheetVariables::scan_text(sheet->get_source(), "res://t.css"));
	index.resolve();
	int found = 0;
	for (const LinkCandidate &c : StylesheetLinks::list_candidates(index, LINK_FONT)) {
		found += (c.expression == "var(--font-body)") + (c.expression == "font-face(\"Brand\")");
	}
	CHECK(found == 2);
	memdelete(label);
}

TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a font follows an @font-face rule that a page's own <style> declares, with no editor index") {
	const String dir = test_dir();
	Ref<FontFile> face_file;
	face_file.instantiate();
	REQUIRE(ResourceSaver::save(face_file, dir.path_join("page_face.tres")) == OK);

	Label *label = memnew(Label);
	SceneTree::get_singleton()->get_root()->add_child(label);
	StylesheetLinks::set_link(label, "theme_override_fonts/font", "font-face(\"PageFace\")");
	CHECK(label->get_theme_font("font")->get_path() != dir.path_join("page_face.tres")); // no sheet declares it yet

	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string("<style>@font-face { font-family: \"PageFace\"; src: url(\"" + dir.path_join("page_face.tres") + "\"); }</style><p>x</p>");
	view->update_now();
	MessageQueue::get_singleton()->flush(); // links are read again once per frame
	CHECK(label->get_theme_font("font")->get_path() == dir.path_join("page_face.tres"));
	memdelete(view);
	memdelete(label);
}

#ifndef _3D_DISABLED
TEST_CASE("[HtmlUI][StylesheetLinks][SceneTree] a link a node holds for a property of its sub-resource is found from the sub-resource's own row") {
	Ref<CssStyleSheet> sheet;
	Ref<Theme> theme = make_theme(":root { --paint: #336699; }\n", &sheet);
	ProjectTheme project(theme);

	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	Ref<StandardMaterial3D> other;
	other.instantiate();
	mesh->set_material_override(material);
	REQUIRE(StylesheetLinks::set_link(mesh, "material_override:albedo_color", "var(--paint)"));
	CHECK(material->get_albedo().is_equal_approx(Color::html("#336699")));

	// The node holds the link, so the material itself has none ...
	CHECK(StylesheetLinks::get_link(material.ptr(), "albedo_color").is_empty());
	// ... and the inspector row of the material asks the node that reaches it.
	String key;
	CHECK(StylesheetLinks::get_link_through(mesh, material.ptr(), "albedo_color", &key) == "var(--paint)");
	CHECK(key == "material_override:albedo_color");
	// Another property, another material, the node itself and nothing at all are not linked.
	CHECK(StylesheetLinks::get_link_through(mesh, material.ptr(), "roughness").is_empty());
	CHECK(StylesheetLinks::get_link_through(mesh, other.ptr(), "albedo_color").is_empty());
	CHECK(StylesheetLinks::get_link_through(mesh, mesh, "albedo_color").is_empty());
	CHECK(StylesheetLinks::get_link_through(nullptr, material.ptr(), "albedo_color").is_empty());
	// Unlinked through the key it was found under, it is gone.
	REQUIRE(StylesheetLinks::set_link(mesh, key, String()));
	CHECK(StylesheetLinks::get_link_through(mesh, material.ptr(), "albedo_color").is_empty());
	memdelete(mesh);
}
#endif // _3D_DISABLED

} // namespace TestHtmlUIStylesheetLinks
