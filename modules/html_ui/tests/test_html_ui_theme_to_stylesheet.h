/**************************************************************************/
/*  test_html_ui_theme_to_stylesheet.h                                    */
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

// Editor tooling (modules/html_ui/editor, language/): not in an export template, whose tests (dev_mode) would not link.
#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/font.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/style_box_texture.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/theme_to_stylesheet.h"
#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_format.h"
#include "modules/html_ui/theme/theme_stylesheet.h"
#include "modules/html_ui/view/css_style_sheet.h"

// A Theme written out as a style sheet (task 267) and read back by Theme.stylesheet: item for item the same, on a fixture with every
// kind of item and every StyleBoxFlat field, on each field alone, and on Godot's default theme. What cannot come back is listed with its reason.

namespace TestHtmlUIThemeToStylesheet {

using namespace HtmlUI;

static String out_dir(const String &p_name) {
	const String dir = OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export").path_join(p_name);
	// A fresh folder each time, so a file left by an earlier run cannot stand in for one the exporter did not write.
	Ref<DirAccess> da = DirAccess::create_for_path(dir);
	if (da->dir_exists(dir)) {
		da->change_dir(dir);
		da->erase_contents_recursive();
	}
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

static String read_text(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

static bool names_item(const ThemeToStylesheet::Result &p_result, const String &p_type, const String &p_item) {
	for (const ThemeToStylesheet::Note &n : p_result.unsupported) {
		if (n.theme_type == p_type && n.item == p_item) {
			return true;
		}
	}
	return false;
}

// Every difference between the theme and its sheet read back, as a list of "Type/item" strings.
static Vector<String> round_trip_diffs(const Ref<Theme> &p_theme, const String &p_name, ThemeToStylesheet::Result &r_result) {
	const String css = out_dir(p_name).path_join(p_name + ".css");
	r_result = ThemeToStylesheet::convert(p_theme, css);
	REQUIRE(r_result.error == OK);
	Ref<Theme> back = ThemeToStylesheet::import_sheet(css);
	return ThemeToStylesheet::compare_themes(p_theme, back);
}

static Ref<Texture2D> make_icon(const Color &p_color, int p_size = 4) {
	Ref<Image> image = Image::create_empty(p_size, p_size, false, Image::FORMAT_RGBA8);
	image->fill(p_color);
	return ImageTexture::create_from_image(image);
}

static Ref<StyleBoxFlat> every_field_flat() {
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color::html("#203040cc"));
	box->set_draw_center(false);
	box->set_skew(Vector2(3, -2));
	box->set_border_width(SIDE_LEFT, 1);
	box->set_border_width(SIDE_TOP, 2);
	box->set_border_width(SIDE_RIGHT, 3);
	box->set_border_width(SIDE_BOTTOM, 4);
	box->set_border_color(Color::html("#aabbcc"));
	box->set_border_blend(true);
	box->set_corner_radius(CORNER_TOP_LEFT, 1);
	box->set_corner_radius(CORNER_TOP_RIGHT, 2);
	box->set_corner_radius(CORNER_BOTTOM_RIGHT, 3);
	box->set_corner_radius(CORNER_BOTTOM_LEFT, 4);
	box->set_corner_detail(12);
	box->set_expand_margin(SIDE_LEFT, 1);
	box->set_expand_margin(SIDE_TOP, 2);
	box->set_expand_margin(SIDE_RIGHT, 3);
	box->set_expand_margin(SIDE_BOTTOM, 4);
	box->set_shadow_color(Color::html("#11223380"));
	box->set_shadow_size(5);
	box->set_shadow_offset(Vector2(2, 3));
	box->set_anti_aliased(false);
	box->set_aa_size(2.5);
	box->set_content_margin(SIDE_LEFT, 11);
	box->set_content_margin(SIDE_TOP, 12);
	box->set_content_margin(SIDE_RIGHT, 13);
	box->set_content_margin(SIDE_BOTTOM, 14);
	return box;
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] a theme with every kind of item comes back item for item") {
	const String dir = out_dir("fixture");
	// A file of its own, which the sheet names by path rather than saving a copy.
	Ref<ImageTexture> on_disk = make_icon(Color::html("#ff8800"), 6);
	REQUIRE(ResourceSaver::save(on_disk, dir.path_join("on_disk_icon.tres")) == OK);
	Ref<Texture2D> file_icon = ResourceLoader::load(dir.path_join("on_disk_icon.tres"));
	Ref<StyleBoxFlat> file_box;
	file_box.instantiate();
	file_box->set_bg_color(Color::html("#445566"));
	REQUIRE(ResourceSaver::save(file_box, dir.path_join("on_disk_box.tres")) == OK);
	Ref<StyleBox> file_style = ResourceLoader::load(dir.path_join("on_disk_box.tres"));

	Ref<Theme> theme;
	theme.instantiate();
	theme->set_default_font_size(15);
	theme->set_default_base_scale(1.25);

	// Colours: the text colour of every state, and one that only an [item] reaches. The same colours several times over, so they become variables.
	const Color text = Color::html("#e0e0e0");
	const Color muted = Color::html("#8a8f98");
	for (const char *type : { "Button", "CheckBox", "Label", "LineEdit", "OptionButton" }) {
		theme->set_color("font_color", type, text);
		theme->set_color("font_disabled_color", type, muted);
	}
	theme->set_color("font_hover_color", "Button", Color::html("#ffffff"));
	theme->set_color("font_pressed_color", "Button", Color::html("#4f8cff"));
	theme->set_color("font_hover_pressed_color", "Button", Color::html("#6fa0ff"));
	theme->set_color("font_focus_color", "Button", Color::html("#ffeeaa"));
	theme->set_color("font_outline_color", "Label", Color(0.123456f, 0.654321f, 0.5f, 0.333f));
	theme->set_color("caret_color", "LineEdit", Color::html("#00ff88"));
	theme->set_color("icon_normal_color", "Button", Color::html("#cccccc88"));

	// Constants.
	theme->set_constant("h_separation", "Button", 6);
	theme->set_constant("outline_size", "Label", 2);
	theme->set_constant("separation", "VBoxContainer", 9);
	theme->set_constant("margin_left", "MarginContainer", 5);

	// Fonts: plain, slanted, wide, one that needs a file of its own, and one with a file of its own.
	Ref<SystemFont> plain;
	plain.instantiate();
	PackedStringArray names;
	names.push_back("Noto Sans");
	names.push_back("sans-serif");
	plain->set_font_names(names);
	plain->set_font_weight(700);
	theme->set_font("font", "Button", plain);
	Ref<SystemFont> slanted;
	slanted.instantiate();
	PackedStringArray mono;
	mono.push_back("monospace");
	slanted->set_font_names(mono);
	slanted->set_font_italic(true);
	slanted->set_font_stretch(125);
	theme->set_font("font", "LineEdit", slanted);
	Ref<SystemFont> odd;
	odd.instantiate();
	odd->set_font_names(mono);
	odd->set_antialiasing(TextServer::FONT_ANTIALIASING_NONE);
	theme->set_font("font", "Label", odd);
	Ref<FontVariation> variation;
	variation.instantiate();
	variation->set_base_font(plain);
	variation->set_spacing(TextServer::SPACING_GLYPH, 2);
	theme->set_font("bold_font", "RichTextLabel", variation);

	// Font sizes.
	theme->set_font_size("font_size", "Button", 18);
	theme->set_font_size("title_font_size", "Window", 22);

	// Icons and sounds.
	theme->set_icon("icon", "Button", make_icon(Color::html("#336699")));
	theme->set_icon("checked", "CheckBox", file_icon);
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_mix_rate(22050);
	wav->set_stereo(true);
	theme->set_sound("click", "Button", wav);

	// StyleBoxes: every field of a flat, a plain one with margins taken from its border, an empty one with margins, a line, a box
	// of another class, a file of its own, and three that have to be saved as files.
	theme->set_stylebox("normal", "Button", every_field_flat());
	Ref<StyleBoxFlat> borderless;
	borderless.instantiate();
	borderless->set_bg_color(Color::html("#222831"));
	borderless->set_corner_radius_all(6);
	theme->set_stylebox("hover", "Button", borderless);
	Ref<StyleBoxFlat> bordered;
	bordered.instantiate();
	bordered->set_bg_color(Color::html("#222831"));
	bordered->set_border_width_all(2);
	bordered->set_border_color(Color::html("#4f8cff"));
	theme->set_stylebox("pressed", "Button", bordered);
	Ref<StyleBoxEmpty> empty;
	empty.instantiate();
	empty->set_content_margin_individual(1, 2, 3, 4);
	theme->set_stylebox("disabled", "Button", empty);
	Ref<StyleBoxLine> line;
	line.instantiate();
	line->set_thickness(3);
	line->set_color(Color::html("#778899"));
	theme->set_stylebox("separator", "HSeparator", line);
	Ref<StyleBoxTexture> textured;
	textured.instantiate();
	textured->set_texture(make_icon(Color::html("#ffffff"), 8));
	textured->set_texture_margin_all(2);
	theme->set_stylebox("panel", "PanelContainer", textured);
	theme->set_stylebox("panel", "Panel", file_style);
	Ref<StyleBoxFlat> invisible;
	invisible.instantiate();
	invisible->set_bg_color(Color(0, 0, 0, 0));
	invisible->set_corner_radius_all(5);
	theme->set_stylebox("focus", "Button", invisible);
	Ref<StyleBoxFlat> tight;
	tight.instantiate();
	tight->set_border_width_all(6);
	tight->set_content_margin_all(2);
	theme->set_stylebox("normal", "LineEdit", tight);
	Ref<StyleBoxFlat> named;
	named.instantiate();
	named->set_bg_color(Color::html("#101010"));
	named->set_name("Reading room");
	theme->set_stylebox("read_only", "LineEdit", named);

	// A variation, with only what it changes, and a type and an item the default theme does not have.
	theme->set_type_variation("DangerButton", "Button");
	Ref<StyleBoxFlat> danger;
	danger.instantiate();
	danger->set_bg_color(Color::html("#e5484d"));
	danger->set_border_width_all(1);
	theme->set_stylebox("normal", "DangerButton", danger);
	theme->set_color("font_color", "DangerButton", Color::html("#ffffff"));
	theme->set_constant("h_separation", "DangerButton", 12);
	theme->set_color("accent", "MyHud", Color::html("#ff3366"));
	theme->set_constant("gap", "MyHud", 14);
	theme->set_icon("badge", "MyHud", make_icon(Color::html("#00aa55")));
	Ref<StyleBoxFlat> hud;
	hud.instantiate();
	hud->set_bg_color(Color::html("#000000aa"));
	theme->set_stylebox("card", "MyHud", hud);
	theme->set_color("my_colour", "Button", Color::html("#123456"));

	// What cannot come back: an empty item, and a colour with a negative channel (one above 1 comes back: HDR).
	theme->set_font("font", "ProgressBar", Ref<Font>());
	theme->set_color("font_color", "ProgressBar", Color(-0.5f, 0.5f, 0.5f));

	ThemeToStylesheet::Result result;
	const Vector<String> diffs = round_trip_diffs(theme, "fixture", result);
	const String css = read_text(dir.path_join("fixture.css"));
	MESSAGE(result.summary());

	// Exactly what was reported as lost is what differs.
	CHECK(names_item(result, "ProgressBar", "font_color"));
	// An empty item is no item, said in the notes and in the sheet.
	CHECK_FALSE(names_item(result, "ProgressBar", "font"));
	CHECK(read_text(dir.path_join("fixture.css")).contains("font: an empty (null) font item"));
	for (const String &d : diffs) {
		const String type = d.get_slicec('/', 0);
		const String item = d.get_slicec('/', 1).get_slicec(' ', 0);
		INFO(d);
		CHECK(names_item(result, type, item));
	}
	CHECK(result.unsupported.size() == 1);
	CHECK(diffs.size() == 1); // The colour with a negative channel.
	CHECK(result.exact_count == result.item_count - 1);

	// Written for a person to read.
	CHECK(css.contains("/* ---- Button ---- */"));
	CHECK(css.contains("Button[item=\"font_hover_color\"] {"));
	CHECK(css.contains(":root {"));
	CHECK(css.contains("var(--"));
	CHECK(css.contains("Button.DangerButton"));
	CHECK(css.contains("--MyHud-accent: #ff3366;"));
	CHECK(css.contains("--godot-default-base-scale: 1.25;"));
	CHECK(css.contains("@font-face"));
	// The file that was already a file is named by its path, not saved again.
	CHECK(css.contains("on_disk_icon.tres"));
	CHECK_FALSE(FileAccess::exists(dir.path_join("fixture_assets/on_disk_icon.tres")));
	CHECK(result.files.size() >= 6);
}

// Each field of a StyleBoxFlat alone, so a field the exporter forgets cannot hide behind the others being right.
TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] every StyleBoxFlat field survives alone") {
	struct Field {
		const char *name;
		void (*apply)(StyleBoxFlat &);
	};
	static const Field fields[] = {
		{ "bg_color", [](StyleBoxFlat &b) { b.set_bg_color(Color::html("#31415980")); } },
		{ "draw_center", [](StyleBoxFlat &b) { b.set_draw_center(false); } },
		{ "skew", [](StyleBoxFlat &b) { b.set_skew(Vector2(4, 1.5)); } },
		{ "border_width_left", [](StyleBoxFlat &b) { b.set_border_width(SIDE_LEFT, 3); } },
		{ "border_width_top", [](StyleBoxFlat &b) { b.set_border_width(SIDE_TOP, 3); } },
		{ "border_width_right", [](StyleBoxFlat &b) { b.set_border_width(SIDE_RIGHT, 3); } },
		{ "border_width_bottom", [](StyleBoxFlat &b) { b.set_border_width(SIDE_BOTTOM, 3); } },
		{ "border_color", [](StyleBoxFlat &b) { b.set_border_color(Color::html("#12ab9c")); } },
		{ "border_color_with_border", [](StyleBoxFlat &b) { b.set_border_width_all(2); b.set_border_color(Color::html("#12ab9c")); } },
		{ "border_blend", [](StyleBoxFlat &b) { b.set_border_blend(true); } },
		{ "corner_radius_top_left", [](StyleBoxFlat &b) { b.set_corner_radius(CORNER_TOP_LEFT, 7); } },
		{ "corner_radius_top_right", [](StyleBoxFlat &b) { b.set_corner_radius(CORNER_TOP_RIGHT, 7); } },
		{ "corner_radius_bottom_right", [](StyleBoxFlat &b) { b.set_corner_radius(CORNER_BOTTOM_RIGHT, 7); } },
		{ "corner_radius_bottom_left", [](StyleBoxFlat &b) { b.set_corner_radius(CORNER_BOTTOM_LEFT, 7); } },
		{ "corner_detail", [](StyleBoxFlat &b) { b.set_corner_detail(3); } },
		{ "expand_margin_left", [](StyleBoxFlat &b) { b.set_expand_margin(SIDE_LEFT, 5); } },
		{ "expand_margin_top", [](StyleBoxFlat &b) { b.set_expand_margin(SIDE_TOP, 5); } },
		{ "expand_margin_right", [](StyleBoxFlat &b) { b.set_expand_margin(SIDE_RIGHT, 5); } },
		{ "expand_margin_bottom", [](StyleBoxFlat &b) { b.set_expand_margin(SIDE_BOTTOM, 5); } },
		{ "shadow_color", [](StyleBoxFlat &b) { b.set_shadow_color(Color::html("#ff000040")); } },
		{ "shadow_size", [](StyleBoxFlat &b) { b.set_shadow_size(8); } },
		{ "shadow_offset", [](StyleBoxFlat &b) { b.set_shadow_offset(Vector2(-3, 4)); } },
		{ "anti_aliasing", [](StyleBoxFlat &b) { b.set_anti_aliased(false); } },
		{ "anti_aliasing_size", [](StyleBoxFlat &b) { b.set_aa_size(3.25); } },
		{ "content_margin_left", [](StyleBoxFlat &b) { b.set_content_margin(SIDE_LEFT, 9); } },
		{ "content_margin_top", [](StyleBoxFlat &b) { b.set_content_margin(SIDE_TOP, 9); } },
		{ "content_margin_right", [](StyleBoxFlat &b) { b.set_content_margin(SIDE_RIGHT, 9); } },
		{ "content_margin_bottom", [](StyleBoxFlat &b) { b.set_content_margin(SIDE_BOTTOM, 9); } },
	};
	for (const Field &field : fields) {
		Ref<StyleBoxFlat> box;
		box.instantiate();
		// Visible, so it is not the invisible box a sheet reads as StyleBoxEmpty.
		box->set_bg_color(Color::html("#778899"));
		field.apply(*box.ptr());
		Ref<Theme> theme;
		theme.instantiate();
		theme->set_stylebox("normal", "Button", box);
		ThemeToStylesheet::Result result;
		const Vector<String> diffs = round_trip_diffs(theme, "field", result);
		INFO(field.name);
		CHECK(diffs.is_empty());
		CHECK(result.unsupported.is_empty());
		CHECK(result.exact_count == 1);
		// Plain CSS, not a resource beside the sheet.
		CHECK(result.files.is_empty());
	}
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] a state a theme does not have is not made up by the sheet") {
	// The cascade would give pressed and hover the normal colour; the theme has none of them, so the sheet must not either.
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Button", Color::html("#445566"));
	theme->set_color("font_disabled_color", "Button", Color::html("#778899"));
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color::html("#223344"));
	theme->set_stylebox("normal", "Button", box);
	ThemeToStylesheet::Result result;
	const Vector<String> diffs = round_trip_diffs(theme, "no_invented_states", result);
	CHECK(diffs.is_empty());
	CHECK(result.unsupported.is_empty());
	const String css = read_text(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export/no_invented_states/no_invented_states.css"));
	// Written one item at a time, because the plain form would make font_hover_color, font_pressed_color and the others.
	CHECK(css.contains("Button[item=\"font_color\"]"));
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] colours above 1 (HDR) come back as they went in") {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Label", Color(2.5f, 1.25f, 0.5f, 1.0f));
	theme->set_color("font_color", "Button", Color(1.0f, 4.0f, 0.0f, 0.5f));
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color(3.0f, 1.5f, 1.0f, 1.0f));
	box->set_border_width_all(1);
	box->set_border_color(Color(1.5f, 1.5f, 1.5f, 1.0f));
	box->set_content_margin_all(4);
	theme->set_stylebox("panel", "PanelContainer", box);
	ThemeToStylesheet::Result result;
	const Vector<String> diffs = round_trip_diffs(theme, "hdr", result);
	CHECK(diffs.is_empty());
	CHECK(result.unsupported.is_empty());
	const String css = read_text(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export/hdr/hdr.css"));
	CHECK(css.contains("color(srgb 2.5 1.25 0.5)"));
	// An ordinary page still clamps: the HDR value is the Theme sheet's own.
	Ref<Theme> back = ThemeToStylesheet::import_sheet(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export/hdr/hdr.css"));
	CHECK(back->get_color("font_color", "Label").r > 2.4f);
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] the sheet is laid out by the formatter, and stays one") {
	Ref<Theme> theme;
	theme.instantiate();
	Ref<StyleBoxFlat> normal;
	normal.instantiate();
	normal->set_bg_color(Color::html("#223344"));
	normal->set_border_width_all(2);
	normal->set_border_color(Color::html("#556677"));
	normal->set_content_margin_all(8);
	theme->set_stylebox("normal", "Button", normal);
	theme->set_color("font_color", "Button", Color::html("#eeeeee"));
	theme->set_color("font_hover_color", "Button", Color::html("#ffffff"));
	const String dir = out_dir("formatted");
	// The project's .editorconfig decides the layout, as it does for Reformat Code: two spaces here, where the exporter itself writes tabs.
	Ref<FileAccess> config = FileAccess::open(dir.path_join(".editorconfig"), FileAccess::WRITE);
	REQUIRE(config.is_valid());
	config->store_string("root = true\n[*.css]\nindent_style = space\nindent_size = 2\n");
	config.unref();
	ThemeToStylesheet::Options options;
	const ThemeToStylesheet::Result result = ThemeToStylesheet::convert(theme, dir.path_join("formatted.css"), options);
	REQUIRE(result.error == OK);
	const String css = read_text(dir.path_join("formatted.css"));
	CHECK(css.contains("\n  background"));
	CHECK_FALSE(css.contains("\n\tbackground"));
	const Ref<LangDocument> doc = LangDocument::analyse("res://formatted.css", css);
	LangFormatOptions spaces;
	spaces.indent = "  ";
	// Formatting it again changes nothing: it was formatted when it was written.
	const LangFormatResult again = lang_format(**doc, spaces);
	CHECK(again.error == OK);
	CHECK_FALSE(again.changed);
	// And it still reads back.
	Ref<Theme> back = ThemeToStylesheet::import_sheet(dir.path_join("formatted.css"));
	CHECK(ThemeToStylesheet::compare_themes(theme, back).is_empty());
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] variations of one font file save the file once, and the variations refer to it") {
	Ref<Font> base = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
	// The default theme's font is a variation of the engine's font file: the file itself is what the variations below share.
	while (Object::cast_to<FontVariation>(base.ptr())) {
		base = Object::cast_to<FontVariation>(base.ptr())->get_base_font();
	}
	REQUIRE(Object::cast_to<FontFile>(base.ptr()));
	Ref<Theme> theme;
	theme.instantiate();
	const char *types[3] = { "Button", "Label", "LineEdit" };
	for (int i = 0; i < 3; i++) {
		Ref<FontVariation> variation;
		variation.instantiate();
		variation->set_base_font(base);
		variation->set_spacing(TextServer::SPACING_GLYPH, i + 1);
		theme->set_font("font", types[i], variation);
	}
	const String dir = out_dir("font_variations");
	const ThemeToStylesheet::Result result = ThemeToStylesheet::convert(theme, dir.path_join("fonts.css"));
	REQUIRE(result.error == OK);
	int bases = 0;
	int variations = 0;
	for (const String &file : result.files) {
		const int64_t size = FileAccess::get_file_as_bytes(file).size();
		if (file.ends_with("-base.res")) {
			bases++;
			CHECK(size > 10000); // The font file.
		} else {
			variations++;
			CHECK(size < 4000); // A variation that refers to it, not one that holds a copy.
		}
	}
	CHECK(bases == 1);
	CHECK(variations == 3);
	Ref<Theme> back = ThemeToStylesheet::import_sheet(dir.path_join("fonts.css"));
	for (int i = 0; i < 3; i++) {
		Ref<FontVariation> read = back->get_font("font", types[i]);
		REQUIRE(read.is_valid());
		CHECK(read->get_spacing(TextServer::SPACING_GLYPH) == i + 1);
		CHECK(read->get_base_font().is_valid());
	}
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] a complete type is written as plain state rules, with what the cascade gives left out") {
	Ref<Theme> theme;
	theme.instantiate();
	Ref<StyleBoxFlat> normal;
	normal.instantiate();
	normal->set_bg_color(Color::html("#223344"));
	normal->set_border_width_all(2);
	normal->set_border_color(Color::html("#556677"));
	normal->set_corner_radius_all(5);
	normal->set_content_margin_all(8);
	Ref<StyleBoxFlat> hover = normal->duplicate();
	hover->set_bg_color(Color::html("#334455"));
	theme->set_stylebox("normal", "Button", normal);
	theme->set_stylebox("hover", "Button", hover);
	theme->set_color("font_color", "Button", Color::html("#eeeeee"));
	theme->set_color("font_hover_color", "Button", Color::html("#ffffff"));
	ThemeToStylesheet::Result result;
	// Every state of colour and box the importer would make for this type is here, or it falls back to the plain form: see which.
	const Vector<String> diffs = round_trip_diffs(theme, "complete_type", result);
	CHECK(diffs.is_empty());
	CHECK(result.unsupported.is_empty());
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] a variation inherits nothing it must not and keeps its base") {
	Ref<Theme> theme;
	theme.instantiate();
	Ref<StyleBoxFlat> normal;
	normal.instantiate();
	normal->set_bg_color(Color::html("#223344"));
	normal->set_corner_radius_all(5);
	normal->set_content_margin_all(8);
	theme->set_stylebox("normal", "Button", normal);
	theme->set_type_variation("Flat", "Button");
	Ref<StyleBoxFlat> flat_box;
	flat_box.instantiate();
	flat_box->set_bg_color(Color::html("#223344"));
	flat_box->set_content_margin_all(8);
	theme->set_stylebox("normal", "Flat", flat_box);
	ThemeToStylesheet::Result result;
	const Vector<String> diffs = round_trip_diffs(theme, "variation", result);
	// The variation has no radius, though Button has: the sheet has to say 0.
	CHECK(diffs.is_empty());
	CHECK(result.unsupported.is_empty());
	Ref<Theme> back = ThemeToStylesheet::import_sheet(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export/variation/variation.css"));
	CHECK(back->get_type_variation_base("Flat") == StringName("Button"));
	Ref<StyleBoxFlat> read = back->get_stylebox("normal", "Flat");
	REQUIRE(read.is_valid());
	CHECK(read->get_corner_radius(CORNER_TOP_LEFT) == 0);
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] a theme made of nothing the sheet can say is reported, not dropped silently") {
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Label", Color(0, -3, 0));
	theme->set_color("lower_case", "lowercase_type", Color(1, 0, 0));
	ThemeToStylesheet::Result result;
	const Vector<String> diffs = round_trip_diffs(theme, "lost", result);
	CHECK(result.unsupported.size() == 2);
	CHECK(names_item(result, "Label", "font_color"));
	CHECK(names_item(result, "lowercase_type", "lower_case"));
	CHECK(result.exact_count == 0);
	CHECK(diffs.size() == 2);
	// And the sheet says so, where the item would have been.
	CHECK(FileAccess::get_file_as_string(OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export/lost/lost.css")).contains("Not kept"));
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] the comparison fails on a changed item") {
	// The round trip test is only worth something if it can fail: a sheet edited after the export must show.
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Button", Color::html("#445566"));
	theme->set_constant("h_separation", "Button", 6);
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color::html("#223344"));
	box->set_content_margin_all(8);
	theme->set_stylebox("normal", "Button", box);
	ThemeToStylesheet::Result result;
	CHECK(round_trip_diffs(theme, "mutate", result).is_empty());
	const String path = OS::get_singleton()->get_user_data_dir().path_join("html_ui_theme_export/mutate/mutate.css");
	const String css = read_text(path);
	CHECK(css.contains("#445566"));
	CHECK(css.contains("6"));
	const char *edits[][2] = { { "#445566", "#445567" }, { "#223344", "#223355" }, { "--h-separation: 6", "--h-separation: 7" }, { "padding: 8px", "padding: 9px" } };
	for (const auto &edit : edits) {
		INFO(edit[0]);
		REQUIRE(css.contains(edit[0]));
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		f->store_string(css.replace(edit[0], edit[1]));
		f.unref();
		Ref<Theme> back = ThemeToStylesheet::import_sheet(path);
		CHECK_FALSE(ThemeToStylesheet::compare_themes(theme, back).is_empty());
	}
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] --theme-to-css writes the sheet of a theme file, and of the default theme") {
	const String dir = out_dir("cli");
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_color("font_color", "Label", Color::html("#a1b2c3"));
	theme->set_icon("icon", "Button", make_icon(Color::html("#336699")));
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color::html("#223344"));
	box->set_content_margin_all(5);
	theme->set_stylebox("normal", "Button", box);
	REQUIRE(ResourceSaver::save(theme, dir.path_join("in.tres")) == OK);

	List<String> args;
	args.push_back("--theme-to-css");
	args.push_back(dir.path_join("in.tres"));
	args.push_back(dir.path_join("out.css"));
	CHECK(ThemeToStylesheet::run_cli(args) == 0);
	CHECK(FileAccess::exists(dir.path_join("out.css")));
	CHECK(FileAccess::exists(dir.path_join("out_assets/Button-icon.res")));
	Ref<Theme> back = ThemeToStylesheet::import_sheet(dir.path_join("out.css"));
	CHECK(ThemeToStylesheet::compare_themes(theme, back).is_empty());

	// The default theme as a starter.
	List<String> starter;
	starter.push_back("--theme-to-css");
	starter.push_back("default");
	starter.push_back(dir.path_join("starter.css"));
	CHECK(ThemeToStylesheet::run_cli(starter) == 0);
	CHECK(read_text(dir.path_join("starter.css")).contains("/* ---- Button ---- */"));
	Ref<Theme> starter_back = ThemeToStylesheet::import_sheet(dir.path_join("starter.css"));
	CHECK(ThemeToStylesheet::compare_themes(ThemeDB::get_singleton()->get_default_theme(), starter_back).is_empty());

	// Nothing to read, nothing to write, not a sheet: each says so and fails.
	List<String> none;
	none.push_back("--theme-to-css");
	CHECK(ThemeToStylesheet::run_cli(none) == 2);
	List<String> missing;
	missing.push_back("--theme-to-css");
	missing.push_back(dir.path_join("absent.tres"));
	missing.push_back(dir.path_join("x.css"));
	CHECK(ThemeToStylesheet::run_cli(missing) == 1);
	List<String> wrong;
	wrong.push_back("--theme-to-css");
	wrong.push_back(dir.path_join("in.tres"));
	wrong.push_back(dir.path_join("x.txt"));
	CHECK(ThemeToStylesheet::run_cli(wrong) == 2);
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] items that differ are told apart, whatever the kind") {
	String why;
	CHECK(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_COLOR, Color::html("#102030"), Color::html("#102030"), why));
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_COLOR, Color::html("#102030"), Color::html("#102031"), why));
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_CONSTANT, 3, 4, why));
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_FONT_SIZE, 14, 15, why));
	// Pixels, not just size.
	Ref<Texture2D> red = make_icon(Color(1, 0, 0));
	CHECK(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_ICON, red, make_icon(Color(1, 0, 0)), why));
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_ICON, red, make_icon(Color(1, 0, 0.5f)), why));
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_ICON, red, make_icon(Color(1, 0, 0), 5), why));
	// A StyleBox by what it measures and holds.
	Ref<StyleBoxFlat> a;
	a.instantiate();
	a->set_border_width_all(2);
	Ref<StyleBoxFlat> b = a->duplicate();
	CHECK(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_STYLEBOX, a, b, why));
	// An unset content margin is the border width, so it is the same as setting that.
	b->set_content_margin_all(2);
	CHECK(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_STYLEBOX, a, b, why));
	b->set_content_margin_all(3);
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_STYLEBOX, a, b, why));
	b = a->duplicate();
	b->set_shadow_offset(Vector2(1, 0));
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_STYLEBOX, a, b, why));
	Ref<StyleBoxEmpty> empty;
	empty.instantiate();
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_STYLEBOX, a, empty, why));
	Ref<SystemFont> f1;
	f1.instantiate();
	Ref<SystemFont> f2;
	f2.instantiate();
	CHECK(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_FONT, f1, f2, why));
	f2->set_font_weight(700);
	CHECK_FALSE(ThemeToStylesheet::items_equal(Theme::DATA_TYPE_FONT, f1, f2, why));
}

TEST_CASE("[HtmlUI][ThemeToStylesheet][SceneTree] Godot's default theme comes back as a starter sheet") {
	Ref<Theme> theme = ThemeDB::get_singleton()->get_default_theme();
	REQUIRE(theme.is_valid());
	ThemeToStylesheet::Result result;
	const Vector<String> diffs = round_trip_diffs(theme, "default_theme", result);
	MESSAGE(result.summary());
	// What differs is exactly what the result says could not come back, and little of the theme is that.
	for (const String &d : diffs) {
		INFO(d);
		const String type = d.get_slicec('/', 0);
		const String item = d.get_slicec('/', 1).get_slicec(' ', 0);
		CHECK(names_item(result, type, item));
	}
	CHECK(result.item_count > 500);
	CHECK(result.exact_count >= result.item_count - result.unsupported.size());
	CHECK(result.unsupported.size() < result.item_count / 20);
}

} // namespace TestHtmlUIThemeToStylesheet

#endif // TOOLS_ENABLED
