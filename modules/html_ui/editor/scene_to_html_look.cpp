/**************************************************************************/
/*  scene_to_html_look.cpp                                                */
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

#include "scene_to_html_look.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/gui/button.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/slider.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/style_box_texture.h"
#include "servers/text/text_server.h"

// ---- Numbers and colours ----

String HtmlSceneLooks::num(double p_value) {
	String s = String::num(p_value, 3);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	if (s == "-0" || s.is_empty()) {
		s = "0";
	}
	return s;
}

String HtmlSceneLooks::px(double p_value) {
	return Math::is_zero_approx(p_value) ? String("0") : num(p_value) + "px";
}

String HtmlSceneLooks::color(const Color &p_color) {
	if (p_color.a <= 0.0f && p_color.r == 0.0f && p_color.g == 0.0f && p_color.b == 0.0f) {
		return "transparent";
	}
	return "#" + p_color.to_html(p_color.a < 0.999f);
}

// ---- Folders and files ----

void HtmlSceneLooks::setup(const String &p_folder, const String &p_stem) {
	folder = p_folder;
	stem = p_stem;
	assets_name = p_stem + "_assets";
}

String HtmlSceneLooks::assets_dir() const {
	return folder.path_join(assets_name);
}

String HtmlSceneLooks::unique_asset(const String &p_hint, const String &p_extension) {
	String base;
	for (int i = 0; i < p_hint.length(); i++) {
		const char32_t c = p_hint[i];
		base += ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') ? String::chr(c) : String("_");
	}
	if (base.is_empty()) {
		base = "asset";
	}
	String file = base + "." + p_extension;
	int n = 2;
	while (asset_names.has(file.to_lower())) {
		file = base + "_" + itos(n++) + "." + p_extension;
	}
	asset_names.insert(file.to_lower());
	DirAccess::make_dir_recursive_absolute(assets_dir());
	return file;
}

String HtmlSceneLooks::icon_url(const Ref<Texture2D> &p_icon, const String &p_hint) {
	if (p_icon.is_null()) {
		return String();
	}
	const uint64_t id = p_icon->get_instance_id();
	if (const String *found = resource_url_of.getptr(id)) {
		return *found;
	}
	String url;
	const String path = p_icon->get_path();
	if (!p_icon->is_built_in() && !path.is_empty() && (path.ends_with(".png") || path.ends_with(".svg") || path.ends_with(".webp") || path.ends_with(".jpg"))) {
		url = "url(\"" + path + "\")";
	} else {
		Ref<Image> image = p_icon->get_image();
		if (image.is_null() || image->is_empty()) {
			problems.push_back("an icon (" + p_hint + ") has no picture to save");
			resource_url_of[id] = String();
			return String();
		}
		image = image->duplicate();
		if (image->is_compressed()) {
			image->decompress();
		}
		const String file = unique_asset(p_hint, "png");
		const Error err = image->save_png(assets_dir().path_join(file));
		if (err != OK) {
			problems.push_back("the icon " + p_hint + " could not be saved (error " + itos((int)err) + ")");
			resource_url_of[id] = String();
			return String();
		}
		files.push_back(assets_dir().path_join(file));
		url = "url(\"" + assets_name + "/" + file + "\")";
	}
	resource_url_of[id] = url;
	return url;
}

String HtmlSceneLooks::resource_url(const Ref<Resource> &p_res, const String &p_hint, const String &p_extension) {
	if (p_res.is_null()) {
		return String();
	}
	const uint64_t id = p_res->get_instance_id();
	if (const String *found = resource_url_of.getptr(id)) {
		return *found;
	}
	String url;
	if (!p_res->is_built_in() && !p_res->get_path().is_empty()) {
		url = "url(\"" + p_res->get_path() + "\")";
	} else {
		const String file = unique_asset(p_hint, p_extension);
		const String full = assets_dir().path_join(file);
		const Error err = ResourceSaver::save(p_res, full);
		if (err != OK) {
			problems.push_back("the resource " + p_hint + " could not be saved (error " + itos((int)err) + ")");
			resource_url_of[id] = String();
			return String();
		}
		files.push_back(full);
		url = "url(\"" + assets_name + "/" + file + "\")";
	}
	resource_url_of[id] = url;
	return url;
}

// ---- Reading the theme ----

int HtmlSceneLooks::font_size_of(Control *p_control, const String &p_name, const String &p_type) {
	int size = p_control->get_theme_font_size(p_name, p_type);
	if (size <= 0) {
		size = 16;
	}
	return size;
}

Ref<Font> HtmlSceneLooks::font_of(Control *p_control, const String &p_name, const String &p_type) {
	return p_control->get_theme_font(p_name, p_type);
}

// ---- Fonts ----

bool HtmlSceneLooks::is_slant(const Transform2D &p_transform) {
	return p_transform.columns[0].x == 1 && p_transform.columns[1].y == 1 && p_transform.columns[2] == Vector2() && (p_transform.columns[0].y != 0 || p_transform.columns[1].x != 0);
}

// The weight and style that make the page's synthetic bold and oblique stand in for a FontVariation's. The view emboldens by 0.4 for `bold`; the
// rest of the variation's embolden (in the text server's unit, a sixteenth of the font size) is a stroke in the text's own colour.
void HtmlSceneLooks::variation_decls(const Ref<Font> &p_font, int p_size, Vector<String> &r_decls, bool p_weight, bool p_style) {
	const FontVariation *variation = Object::cast_to<FontVariation>(p_font.ptr());
	const double embolden = variation ? variation->get_variation_embolden() : 0.0;
	if (p_weight) {
		r_decls.push_back(embolden > 0 ? "font-weight: 700" : "font-weight: 400");
		if (embolden > 0.4) {
			r_decls.push_back("-webkit-text-stroke: " + px(Math::snapped((embolden - 0.4) * p_size / 16.0, 0.01)) + " currentColor");
		}
	}
	if (p_style) {
		r_decls.push_back(variation && is_slant(variation->get_variation_transform()) ? "font-style: italic" : "font-style: normal");
	}
}

String HtmlSceneLooks::face_for(const Ref<Font> &p_font) {
	if (p_font.is_null()) {
		return String();
	}
	const uint64_t id = p_font->get_instance_id();
	if (const String *found = font_family_of.getptr(id)) {
		return *found;
	}
	String family;
	Ref<Font> base = p_font;
	if (const FontVariation *variation = Object::cast_to<FontVariation>(p_font.ptr())) {
		base = variation->get_base_font();
		// A positive embolden and a slant are written by variation_decls(); nothing else of a variation has a property.
		const Transform2D transform = variation->get_variation_transform();
		if (variation->get_variation_embolden() < 0 || (transform != Transform2D() && !is_slant(transform))) {
			problems.push_back("a font variation (a negative embolden or a transform other than a slant) is drawn as its base font");
		}
	}
	if (const SystemFont *system = Object::cast_to<SystemFont>(base.ptr())) {
		for (const String &name : system->get_font_names()) {
			const bool generic = name == "serif" || name == "sans-serif" || name == "monospace" || name == "cursive" || name == "fantasy";
			family += String(family.is_empty() ? "" : ", ") + (generic ? name : "\"" + name + "\"");
		}
		font_family_of[id] = family;
		return family;
	}
	const FontFile *file = Object::cast_to<FontFile>(base.ptr());
	if (!file) {
		problems.push_back("a font of the class " + base->get_class() + " is drawn with the page's default font");
		font_family_of[id] = String();
		return String();
	}
	// A variation of a file already saved (the default theme's bold and italics) is that file's family.
	if (const String *found = font_family_of.getptr(base->get_instance_id())) {
		font_family_of[id] = *found;
		return *found;
	}
	String name = file->get_font_name();
	if (name.is_empty()) {
		name = base->get_path().get_file().get_basename();
	}
	if (name.is_empty()) {
		name = "Font";
	}
	// One family per file.
	family = name;
	int n = 2;
	for (const Face &f : faces) {
		if (f.family == "\"" + family + "\"") {
			family = name + "-" + itos(n++);
		}
	}
	Face face;
	face.family = "\"" + family + "\"";
	const String path = base->get_path();
	if (!base->is_built_in() && !path.is_empty() && (path.ends_with(".ttf") || path.ends_with(".otf") || path.ends_with(".woff") || path.ends_with(".woff2"))) {
		face.src = "url(\"" + path + "\")";
	} else {
		const PackedByteArray data = file->get_data();
		if (data.is_empty()) {
			problems.push_back("the font " + name + " has no data to save");
			font_family_of[id] = String();
			return String();
		}
		String extension = "ttf";
		if (data.size() > 4) {
			const char *d = (const char *)data.ptr();
			if (d[0] == 'w' && d[1] == 'O' && d[2] == 'F' && d[3] == '2') {
				extension = "woff2";
			} else if (d[0] == 'w' && d[1] == 'O' && d[2] == 'F' && d[3] == 'F') {
				extension = "woff";
			} else if (d[0] == 'O' && d[1] == 'T' && d[2] == 'T' && d[3] == 'O') {
				extension = "otf";
			}
		}
		const String file_name = unique_asset(name, extension);
		Ref<FileAccess> f = FileAccess::open(assets_dir().path_join(file_name), FileAccess::WRITE);
		if (f.is_null()) {
			problems.push_back("the font " + name + " could not be saved");
			font_family_of[id] = String();
			return String();
		}
		f->store_buffer(data.ptr(), data.size());
		files.push_back(assets_dir().path_join(file_name));
		face.src = "url(\"" + assets_name + "/" + file_name + "\")";
	}
	faces.push_back(face);
	font_family_of[id] = face.family;
	font_family_of[base->get_instance_id()] = face.family;
	return face.family;
}

// The pages round a font's ascent to the nearest pixel and the engine's controls round it up: the text sits this much higher on a page.
double HtmlSceneLooks::baseline_gap(const Ref<Font> &p_font, int p_size) {
	if (p_font.is_null() || p_size <= 0) {
		return 0;
	}
	const TypedArray<RID> rids = p_font->get_rids();
	if (rids.is_empty()) {
		return 0;
	}
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	if (!ts) {
		return 0;
	}
	const double ra = Math::round(ts->font_get_ascent(rids[0], 1000) * p_size / 1000.0);
	const double rd = Math::round(ts->font_get_descent(rids[0], 1000) * p_size / 1000.0);
	// A page puts the floor of the half-leading above the ascent (Blink does).
	const double page = Math::floor((p_font->get_height(p_size) - (ra + rd)) / 2.0) + ra;
	return p_font->get_ascent(p_size) - page;
}

void HtmlSceneLooks::font_decls(const Ref<Font> &p_font, int p_size, Vector<String> &r_decls, double p_extra_line) {
	const String family = face_for(p_font);
	if (!family.is_empty()) {
		r_decls.push_back("font-family: " + family);
	}
	r_decls.push_back("font-size: " + px(p_size));
	variation_decls(p_font, p_size, r_decls, true, true);
	if (p_font.is_valid()) {
		r_decls.push_back("line-height: " + px(p_font->get_height(p_size) + p_extra_line));
	}
}

// ---- StyleBoxes ----

bool HtmlSceneLooks::flat_is_css(const StyleBoxFlat *p_flat) const {
	if (p_flat->get_skew() != Vector2()) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (p_flat->get_expand_margin((Side)i) != 0) {
			return false;
		}
		if (p_flat->get_margin((Side)i) - p_flat->get_border_width((Side)i) < -0.0001f) {
			return false;
		}
	}
	if (!p_flat->is_anti_aliased()) {
		return false;
	}
	return true;
}

void HtmlSceneLooks::box_decls(const Ref<StyleBox> &p_box, Vector<String> &r_decls, bool p_padding) {
	static const Side sides[4] = { SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM, SIDE_LEFT };
	static const Corner corners[4] = { CORNER_TOP_LEFT, CORNER_TOP_RIGHT, CORNER_BOTTOM_RIGHT, CORNER_BOTTOM_LEFT };
	auto four = [](const String &a, const String &b, const String &c, const String &d) {
		if (a == b && b == c && c == d) {
			return a;
		}
		if (a == c && b == d) {
			return a + " " + b;
		}
		if (b == d) {
			return a + " " + b + " " + c;
		}
		return a + " " + b + " " + c + " " + d;
	};
	auto reset = [&]() {
		r_decls.push_back("background: none");
		r_decls.push_back("border: 0");
		r_decls.push_back("border-radius: 0");
		r_decls.push_back("box-shadow: none");
	};
	if (p_box.is_null()) {
		reset();
		r_decls.push_back("-godot-stylebox: none");
		if (p_padding) {
			r_decls.push_back("padding: 0");
		}
		return;
	}
	if (const StyleBoxEmpty *empty = Object::cast_to<StyleBoxEmpty>(p_box.ptr())) {
		reset();
		r_decls.push_back("-godot-stylebox: none");
		if (p_padding) {
			r_decls.push_back("padding: " + four(px(MAX(0.0f, empty->get_margin(SIDE_TOP))), px(MAX(0.0f, empty->get_margin(SIDE_RIGHT))), px(MAX(0.0f, empty->get_margin(SIDE_BOTTOM))), px(MAX(0.0f, empty->get_margin(SIDE_LEFT)))));
		}
		return;
	}
	if (const StyleBoxFlat *flat = Object::cast_to<StyleBoxFlat>(p_box.ptr())) {
		if (flat_is_css(flat)) {
			String border[4];
			String padding[4];
			String radius[4];
			bool any_border = false;
			for (int i = 0; i < 4; i++) {
				const int w = flat->get_border_width(sides[i]);
				any_border = any_border || w > 0;
				border[i] = px(w);
				padding[i] = px(MAX(0.0f, flat->get_margin(sides[i]) - w));
				radius[i] = px(flat->get_corner_radius(corners[i]));
			}
			r_decls.push_back("-godot-stylebox: none");
			r_decls.push_back("background: " + (flat->is_draw_center_enabled() ? color(flat->get_bg_color()) : String("transparent")));
			r_decls.push_back(String("border-style: ") + (any_border ? "solid" : "none"));
			r_decls.push_back("border-width: " + four(border[0], border[1], border[2], border[3]));
			r_decls.push_back("border-color: " + color(flat->get_border_color()));
			r_decls.push_back("border-radius: " + four(radius[0], radius[1], radius[2], radius[3]));
			if (p_padding) {
				r_decls.push_back("padding: " + four(padding[0], padding[1], padding[2], padding[3]));
			}
			if (flat->get_shadow_size() > 0 && flat->get_shadow_color().a > 0) {
				const Vector2 offset = flat->get_shadow_offset();
				// Godot's shadow is solid at the edge of the box and fades to nothing a shadow size beyond it; a blur of 0.8 times the size over a spread
				// of half of it is the same curve to within a few levels of grey.
				r_decls.push_back("box-shadow: " + px(offset.x) + " " + px(offset.y) + " " + px(flat->get_shadow_size() * 0.8) + " " + px(flat->get_shadow_size() / 2.0) + " " + color(flat->get_shadow_color()));
			} else {
				r_decls.push_back("box-shadow: none");
			}
			return;
		}
	}
	// Anything else is the StyleBox itself.
	const String url = resource_url(p_box, "stylebox", "tres");
	reset();
	if (url.is_empty()) {
		r_decls.push_back("-godot-stylebox: none");
		problems.push_back("a " + p_box->get_class() + " could not be drawn");
	} else {
		r_decls.push_back("-godot-stylebox: " + url);
	}
	if (p_padding) {
		r_decls.push_back("padding: " + four(px(MAX(0.0f, p_box->get_margin(SIDE_TOP))), px(MAX(0.0f, p_box->get_margin(SIDE_RIGHT))), px(MAX(0.0f, p_box->get_margin(SIDE_BOTTOM))), px(MAX(0.0f, p_box->get_margin(SIDE_LEFT)))));
	}
}

void HtmlSceneLooks::focus_decls(const Ref<StyleBox> &p_box, Vector<String> &r_decls) {
	const StyleBoxFlat *flat = Object::cast_to<StyleBoxFlat>(p_box.ptr());
	if (!flat) {
		r_decls.push_back("outline: none");
		return;
	}
	int width = 0;
	for (int i = 0; i < 4; i++) {
		width = MAX(width, flat->get_border_width((Side)i));
	}
	if (width <= 0) {
		r_decls.push_back("outline: none");
		return;
	}
	const double expand = flat->get_expand_margin(SIDE_LEFT);
	r_decls.push_back("outline: " + px(width) + " solid " + color(flat->get_border_color()));
	r_decls.push_back("outline-offset: " + px(expand - width));
}

// ---- Looks ----

namespace {

void add_state(HtmlSceneLooks::Look &r_look, const String &p_suffix, const Vector<String> &p_decls, const Vector<String> &p_base) {
	HtmlSceneLooks::Rule rule;
	rule.suffix = p_suffix;
	for (const String &d : p_decls) {
		bool same = false;
		for (const String &b : p_base) {
			if (b == d) {
				same = true;
				break;
			}
		}
		if (!same) {
			rule.decls.push_back(d);
		}
	}
	if (!rule.decls.is_empty()) {
		r_look.push_back(rule);
	}
}

} // namespace

HtmlSceneLooks::Look HtmlSceneLooks::label_look(Control *p_control) {
	Look look;
	Rule r;
	font_decls(font_of(p_control), font_size_of(p_control), r.decls);
	r.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	const int outline = p_control->get_theme_constant("outline_size");
	if (outline > 0 && p_control->get_theme_color("font_outline_color").a > 0) {
		r.decls.push_back("-webkit-text-stroke: " + px(outline) + " " + color(p_control->get_theme_color("font_outline_color")));
		r.decls.push_back("paint-order: stroke fill");
	}
	const Color shadow = p_control->get_theme_color("font_shadow_color");
	if (shadow.a > 0) {
		r.decls.push_back("text-shadow: " + px(p_control->get_theme_constant("shadow_offset_x")) + " " + px(p_control->get_theme_constant("shadow_offset_y")) + " 0 " + color(shadow));
	}
	r.decls.push_back("margin: 0");
	box_decls(p_control->get_theme_stylebox("normal"), r.decls);
	const double dy = baseline_gap(font_of(p_control), font_size_of(p_control));
	if (dy != 0) {
		r.decls.push_back("transform: translateY(" + px(dy) + ")");
	}
	look.push_back(r);
	return look;
}

// Moves the text of a box down by dy without moving the box: more padding above and less below (the content is centred in what is left).
static void shift_text(HtmlSceneLooks::Look &r_look, double p_dy) {
	for (int i = 0; i < r_look.size(); i++) {
		Vector<String> &decls = r_look.write[i].decls;
		for (int j = 0; j < decls.size(); j++) {
			if (!decls[j].begins_with("padding: ")) {
				continue;
			}
			const Vector<String> parts = decls[j].substr(9).split(" ", false);
			double v[4];
			if (parts.size() == 1) {
				v[0] = v[1] = v[2] = v[3] = parts[0].to_float();
			} else if (parts.size() == 2) {
				v[0] = v[2] = parts[0].to_float();
				v[1] = v[3] = parts[1].to_float();
			} else if (parts.size() == 3) {
				v[0] = parts[0].to_float();
				v[1] = v[3] = parts[1].to_float();
				v[2] = parts[2].to_float();
			} else if (parts.size() == 4) {
				for (int k = 0; k < 4; k++) {
					v[k] = parts[k].to_float();
				}
			} else {
				continue;
			}
			v[0] += p_dy;
			v[2] -= p_dy;
			if (v[2] < 0) {
				v[0] += v[2];
				v[2] = 0;
			}
			decls.write[j] = "padding: " + HtmlSceneLooks::px(v[0]) + " " + HtmlSceneLooks::px(v[1]) + " " + HtmlSceneLooks::px(v[2]) + " " + HtmlSceneLooks::px(v[3]);
		}
	}
}

HtmlSceneLooks::Look HtmlSceneLooks::button_look(Control *p_control, bool p_flat) {
	Look look;
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls);
	base.decls.push_back("appearance: none");
	base.decls.push_back("margin: 0");
	base.decls.push_back("text-align: center");
	base.decls.push_back("white-space: nowrap");
	base.decls.push_back("cursor: pointer");
	const int outline = p_control->get_theme_constant("outline_size");
	if (outline > 0 && p_control->get_theme_color("font_outline_color").a > 0) {
		base.decls.push_back("-webkit-text-stroke: " + px(outline) + " " + color(p_control->get_theme_color("font_outline_color")));
		base.decls.push_back("paint-order: stroke fill");
	}
	Vector<String> normal;
	normal.push_back("color: " + color(p_control->get_theme_color("font_color")));
	box_decls(p_control->get_theme_stylebox("normal"), normal);
	for (const String &d : normal) {
		base.decls.push_back(d);
	}
	look.push_back(base);

	struct State {
		const char *suffix;
		const char *box;
		const char *color;
	};
	static const State states[] = {
		{ ":hover", "hover", "font_hover_color" },
		{ ":active", "pressed", "font_pressed_color" },
		{ "[aria-pressed=\"true\"]", "pressed", "font_pressed_color" },
		{ "[aria-pressed=\"true\"]:hover", "hover_pressed", "font_hover_pressed_color" },
		{ ":hover:active", "hover_pressed", "font_hover_pressed_color" },
		{ ":disabled", "disabled", "font_disabled_color" },
	};
	for (const State &s : states) {
		Vector<String> decls;
		decls.push_back("color: " + color(p_control->get_theme_color(s.color)));
		box_decls(p_control->get_theme_stylebox(s.box), decls);
		add_state(look, s.suffix, decls, normal);
	}
	// The focus box draws over the state's own.
	{
		Rule focus;
		focus.suffix = ":focus-visible";
		focus.decls.push_back("color: " + color(p_control->get_theme_color("font_focus_color")));
		focus_decls(p_control->get_theme_stylebox("focus"), focus.decls);
		look.push_back(focus);
	}
	if (p_flat) {
		// A flat button draws no box in any state.
		Rule flat;
		flat.suffix = "[data-flat]";
		flat.decls.push_back("background: none");
		flat.decls.push_back("border-color: transparent");
		flat.decls.push_back("box-shadow: none");
		flat.decls.push_back("-godot-stylebox: none");
		look.push_back(flat);
		Rule flat_states = flat;
		flat_states.suffix = "[data-flat]:is(:hover, :active, :disabled, [aria-pressed=\"true\"])";
		look.push_back(flat_states);
	}
	const double dy = baseline_gap(font_of(p_control), font_size_of(p_control));
	if (dy != 0) {
		shift_text(look, dy);
	}
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::line_edit_look(Control *p_control) {
	Look look;
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls);
	base.decls.push_back("appearance: none");
	base.decls.push_back("margin: 0");
	base.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	base.decls.push_back("caret-color: " + color(p_control->get_theme_color("caret_color")));
	base.decls.push_back("outline: none");
	Vector<String> normal;
	box_decls(p_control->get_theme_stylebox("normal"), normal);
	for (const String &d : normal) {
		base.decls.push_back(d);
	}
	look.push_back(base);
	{
		Rule r;
		r.suffix = "::placeholder";
		r.decls.push_back("color: " + color(p_control->get_theme_color("font_placeholder_color")));
		look.push_back(r);
	}
	{
		Rule r;
		r.suffix = "::selection";
		r.decls.push_back("background-color: " + color(p_control->get_theme_color("selection_color")));
		r.decls.push_back("color: " + color(p_control->get_theme_color("font_selected_color")));
		look.push_back(r);
	}
	{
		Vector<String> decls;
		decls.push_back("color: " + color(p_control->get_theme_color("font_uneditable_color")));
		box_decls(p_control->get_theme_stylebox("read_only"), decls);
		add_state(look, ":read-only", decls, Vector<String>());
	}
	{
		Rule r;
		r.suffix = ":focus";
		focus_decls(p_control->get_theme_stylebox("focus"), r.decls);
		look.push_back(r);
	}
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::panel_look(Control *p_control, bool p_container) {
	Look look;
	Rule r;
	r.decls.push_back("margin: 0");
	if (p_container) {
		box_decls(p_control->get_theme_stylebox("panel"), r.decls, true);
		look.push_back(r);
		return look;
	}
	// A Panel's children are placed against its whole rectangle (the border is under them), so the box is a layer of its own beneath them.
	r.decls.push_back("position: relative");
	look.push_back(r);
	Rule layer;
	layer.suffix = "::before";
	layer.decls.push_back("content: \"\"");
	layer.decls.push_back("position: absolute");
	layer.decls.push_back("inset: 0");
	layer.decls.push_back("pointer-events: none");
	box_decls(p_control->get_theme_stylebox("panel"), layer.decls, false);
	look.push_back(layer);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::link_look(Control *p_control) {
	Look look;
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls);
	base.decls.push_back("margin: 0");
	base.decls.push_back("padding: 0");
	base.decls.push_back("white-space: nowrap");
	base.decls.push_back("cursor: pointer");
	base.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	base.decls.push_back("text-decoration: underline");
	base.decls.push_back("text-underline-offset: " + px(p_control->get_theme_constant("underline_spacing")));
	const int outline = p_control->get_theme_constant("outline_size");
	if (outline > 0 && p_control->get_theme_color("font_outline_color").a > 0) {
		base.decls.push_back("-webkit-text-stroke: " + px(outline) + " " + color(p_control->get_theme_color("font_outline_color")));
		base.decls.push_back("paint-order: stroke fill");
	}
	look.push_back(base);
	struct State {
		const char *suffix;
		const char *color;
	};
	static const State states[] = {
		{ ":hover", "font_hover_color" },
		{ ":active", "font_pressed_color" },
		{ "[aria-disabled=\"true\"]", "font_disabled_color" },
	};
	for (const State &st : states) {
		Rule r;
		r.suffix = st.suffix;
		r.decls.push_back("color: " + color(p_control->get_theme_color(st.color)));
		look.push_back(r);
	}
	Rule focus;
	focus.suffix = ":focus-visible";
	focus.decls.push_back("color: " + color(p_control->get_theme_color("font_focus_color")));
	focus_decls(p_control->get_theme_stylebox("focus"), focus.decls);
	look.push_back(focus);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::check_look(Control *p_control, bool p_radio) {
	Look look;
	const bool is_switch = p_control->is_class("CheckButton");
	const String h_sep = px(MAX(0, p_control->get_theme_constant("h_separation")));
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls);
	base.decls.push_back("display: flex");
	base.decls.push_back("align-items: center");
	base.decls.push_back("gap: " + h_sep);
	base.decls.push_back("margin: 0");
	base.decls.push_back("white-space: nowrap");
	base.decls.push_back("cursor: pointer");
	if (is_switch) {
		// The switch is at the far end of the box, the text at the near one.
		base.decls.push_back("flex-direction: row-reverse");
		base.decls.push_back("justify-content: space-between");
	}
	Vector<String> normal;
	normal.push_back("color: " + color(p_control->get_theme_color("font_color")));
	box_decls(p_control->get_theme_stylebox("normal"), normal);
	for (const String &d : normal) {
		base.decls.push_back(d);
	}
	look.push_back(base);
	struct State {
		const char *suffix;
		const char *box;
		const char *color;
	};
	static const State states[] = {
		{ ":hover", "hover", "font_hover_color" },
		{ ":active", "pressed", "font_pressed_color" },
		{ ":has(> input:checked)", "pressed", "font_pressed_color" },
		{ ":has(> input:checked):hover", "hover_pressed", "font_hover_pressed_color" },
		{ "[aria-disabled=\"true\"]", "disabled", "font_disabled_color" },
	};
	for (const State &st : states) {
		Vector<String> decls;
		decls.push_back("color: " + color(p_control->get_theme_color(st.color)));
		box_decls(p_control->get_theme_stylebox(st.box), decls);
		add_state(look, st.suffix, decls, normal);
	}
	{
		Rule focus;
		focus.suffix = ":has(> input:focus-visible)";
		focus_decls(p_control->get_theme_stylebox("focus"), focus.decls);
		look.push_back(focus);
	}

	// The mark: the theme's icons, at their size.
	const char *on_name = p_radio ? "radio_checked" : "checked";
	const char *off_name = p_radio ? "radio_unchecked" : "unchecked";
	const Ref<Texture2D> off_icon = p_control->get_theme_icon(off_name);
	const int max_width = p_control->get_theme_constant("icon_max_width");
	Size2 icon_size = off_icon.is_valid() ? off_icon->get_size() : Size2();
	if (max_width > 0 && icon_size.width > max_width) {
		icon_size = icon_size * (max_width / icon_size.width);
	}
	const Color on_color = p_control->get_theme_color(is_switch ? "button_checked_color" : "checkbox_checked_color");
	const Color off_color = p_control->get_theme_color(is_switch ? "button_unchecked_color" : "checkbox_unchecked_color");
	if ((on_color.r < 0.999f || on_color.g < 0.999f || on_color.b < 0.999f) || (off_color.r < 0.999f || off_color.g < 0.999f || off_color.b < 0.999f)) {
		problems.push_back("the colour of the check mark is not applied (only its alpha is)");
	}
	Rule mark;
	mark.suffix = " > input";
	mark.decls.push_back("appearance: none");
	mark.decls.push_back("flex: none");
	mark.decls.push_back("margin: 0");
	mark.decls.push_back("padding: 0");
	mark.decls.push_back("border: 0");
	mark.decls.push_back("outline: none");
	mark.decls.push_back("position: relative");
	mark.decls.push_back("top: " + px(p_control->get_theme_constant("check_v_offset")));
	mark.decls.push_back("width: " + px(icon_size.width));
	mark.decls.push_back("height: " + px(icon_size.height));
	mark.decls.push_back("background-color: transparent");
	mark.decls.push_back("background-repeat: no-repeat");
	mark.decls.push_back("background-position: center");
	mark.decls.push_back("background-size: 100% 100%");
	const String off_url = icon_url(off_icon, String(off_name));
	mark.decls.push_back("background-image: " + (off_url.is_empty() ? String("none") : off_url));
	mark.decls.push_back("opacity: " + num(off_color.a));
	look.push_back(mark);
	Rule checked;
	checked.suffix = " > input:checked";
	const String on_url = icon_url(p_control->get_theme_icon(on_name), String(on_name));
	checked.decls.push_back("background-image: " + (on_url.is_empty() ? String("none") : on_url));
	checked.decls.push_back("opacity: " + num(on_color.a));
	look.push_back(checked);
	Rule none;
	none.suffix = " > input::checkmark";
	none.decls.push_back("display: none");
	look.push_back(none);
	const String off_dis = icon_url(p_control->get_theme_icon(String(off_name) + "_disabled"), String(off_name) + "_disabled");
	const String on_dis = icon_url(p_control->get_theme_icon(String(on_name) + "_disabled"), String(on_name) + "_disabled");
	Rule dis_off;
	dis_off.suffix = "[aria-disabled=\"true\"] > input";
	dis_off.decls.push_back("background-image: " + (off_dis.is_empty() ? String("none") : off_dis));
	look.push_back(dis_off);
	Rule dis_on;
	dis_on.suffix = "[aria-disabled=\"true\"] > input:checked";
	dis_on.decls.push_back("background-image: " + (on_dis.is_empty() ? String("none") : on_dis));
	look.push_back(dis_on);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::text_edit_look(Control *p_control) {
	Look look;
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls, p_control->get_theme_constant("line_spacing"));
	base.decls.push_back("appearance: none");
	base.decls.push_back("margin: 0");
	base.decls.push_back("resize: none");
	base.decls.push_back("outline: none");
	base.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	base.decls.push_back("caret-color: " + color(p_control->get_theme_color("caret_color")));
	Vector<String> normal;
	box_decls(p_control->get_theme_stylebox("normal"), normal);
	for (const String &d : normal) {
		base.decls.push_back(d);
	}
	look.push_back(base);
	{
		Rule r;
		r.suffix = "::placeholder";
		r.decls.push_back("color: " + color(p_control->get_theme_color("font_placeholder_color")));
		look.push_back(r);
	}
	{
		Rule r;
		r.suffix = "::selection";
		r.decls.push_back("background-color: " + color(p_control->get_theme_color("selection_color")));
		r.decls.push_back("color: " + color(p_control->get_theme_color("font_selected_color")));
		look.push_back(r);
	}
	{
		Vector<String> decls;
		decls.push_back("color: " + color(p_control->get_theme_color("font_readonly_color")));
		box_decls(p_control->get_theme_stylebox("read_only"), decls);
		add_state(look, ":read-only", decls, Vector<String>());
	}
	{
		Rule r;
		r.suffix = ":focus";
		focus_decls(p_control->get_theme_stylebox("focus"), r.decls);
		look.push_back(r);
	}
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::progress_look(Control *p_control) {
	Look look;
	Rule base;
	base.decls.push_back("position: relative");
	base.decls.push_back("margin: 0");
	base.decls.push_back("padding: 0");
	base.decls.push_back("border: 0");
	base.decls.push_back("background: none");
	look.push_back(base);
	Rule bg;
	bg.suffix = "::before";
	bg.decls.push_back("content: \"\"");
	bg.decls.push_back("position: absolute");
	bg.decls.push_back("inset: 0");
	box_decls(p_control->get_theme_stylebox("background"), bg.decls, false);
	look.push_back(bg);
	Rule fill;
	fill.suffix = " > .fill";
	fill.decls.push_back("position: absolute");
	box_decls(p_control->get_theme_stylebox("fill"), fill.decls, false);
	look.push_back(fill);
	Rule text;
	text.suffix = " > .percentage";
	text.decls.push_back("position: absolute");
	text.decls.push_back("inset: 0");
	text.decls.push_back("display: flex");
	text.decls.push_back("align-items: center");
	text.decls.push_back("justify-content: center");
	text.decls.push_back("white-space: nowrap");
	font_decls(font_of(p_control), font_size_of(p_control), text.decls);
	text.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	const int outline = p_control->get_theme_constant("outline_size");
	if (outline > 0 && p_control->get_theme_color("font_outline_color").a > 0) {
		text.decls.push_back("-webkit-text-stroke: " + px(outline) + " " + color(p_control->get_theme_color("font_outline_color")));
		text.decls.push_back("paint-order: stroke fill");
	}
	look.push_back(text);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::separator_look(Control *p_control, bool p_vertical) {
	Look look;
	Rule r;
	r.decls.push_back("margin: 0");
	r.decls.push_back("padding: 0");
	r.decls.push_back("background: none");
	r.decls.push_back("-godot-stylebox: none");
	r.decls.push_back("border: 0");
	look.push_back(r);
	const Ref<StyleBox> line = p_control->get_theme_stylebox("separator");
	const int separation = p_control->get_theme_constant("separation");
	Rule layer;
	layer.suffix = "::before";
	layer.decls.push_back("content: \"\"");
	layer.decls.push_back("position: absolute");
	layer.decls.push_back("inset: 0");
	if (const StyleBoxLine *l = Object::cast_to<StyleBoxLine>(line.ptr())) {
		// A StyleBoxLine draws its line across the middle of the box, from end to end less its grow.
		const double thickness = l->get_thickness();
		const double begin = l->get_grow_begin();
		const double end = l->get_grow_end();
		if (p_vertical == l->is_vertical()) {
			if (p_vertical) {
				layer.decls.push_back("left: " + px(Math::floor((separation - thickness) / 2.0)));
				layer.decls.push_back("width: " + px(thickness));
				layer.decls.push_back("top: " + px(-begin));
				layer.decls.push_back("bottom: " + px(-end));
				layer.decls.push_back("right: auto");
			} else {
				layer.decls.push_back("top: " + px(Math::floor((separation - thickness) / 2.0)));
				layer.decls.push_back("height: " + px(thickness));
				layer.decls.push_back("left: " + px(-begin));
				layer.decls.push_back("right: " + px(-end));
				layer.decls.push_back("bottom: auto");
			}
			layer.decls.push_back("background: " + color(l->get_color()));
		}
	} else {
		box_decls(line, layer.decls, false);
	}
	look.push_back(layer);
	look.write[0].decls.push_back("position: relative");
	return look;
}

// ---- Classes ----

String HtmlSceneLooks::rule_text(const String &p_selector, const Vector<String> &p_decls) {
	String out = p_selector + " {\n";
	for (const String &d : p_decls) {
		out += "\t" + d + ";\n";
	}
	return out + "}\n";
}

String HtmlSceneLooks::look_text(const Look &p_look) {
	String out;
	for (const Rule &r : p_look) {
		out += rule_text("X" + r.suffix, r.decls);
	}
	return out;
}

String HtmlSceneLooks::add(const String &p_class, const String &p_preferred, bool p_plain, const Look &p_look) {
	const String text = look_text(p_look);
	const String key = p_class + "\n" + text;
	int index = 0;
	if (const int *found = by_key.getptr(key)) {
		index = *found;
	} else {
		Entry e;
		e.klass = p_class;
		e.preferred = p_preferred;
		e.look = p_look;
		e.text = text;
		entries.push_back(e);
		index = entries.size() - 1;
		by_key[key] = index;
	}
	entries.write[index].uses++;
	if (p_plain) {
		entries.write[index].plain_uses++;
	}
	return "\x01" + itos(index) + "\x02";
}

void HtmlSceneLooks::resolve_names() const {
	if (names.size() == entries.size()) {
		return;
	}
	names.clear();
	names.resize(entries.size());
	HashSet<String> used;
	// The plain look of each class, the one used by the most plain nodes (else the most nodes), is the class itself.
	HashMap<String, int> plain_of;
	for (int i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		const int *best = plain_of.getptr(e.klass);
		if (!best || entries[*best].plain_uses < e.plain_uses || (entries[*best].plain_uses == e.plain_uses && entries[*best].uses < e.uses)) {
			plain_of[e.klass] = i;
		}
	}
	for (const KeyValue<String, int> &kv : plain_of) {
		names.write[kv.value] = kv.key;
		used.insert(kv.key);
	}
	for (int i = 0; i < entries.size(); i++) {
		if (!names[i].is_empty()) {
			continue;
		}
		String name = entries[i].preferred.is_empty() ? entries[i].klass : entries[i].preferred;
		String candidate = name;
		int n = 2;
		while (used.has(candidate)) {
			candidate = name + "_" + itos(n++);
		}
		used.insert(candidate);
		names.write[i] = candidate;
	}
}

String HtmlSceneLooks::finish_html(const String &p_html) const {
	resolve_names();
	String out;
	const int n = p_html.length();
	int i = 0;
	while (i < n) {
		if (p_html[i] == 1) {
			const int e = p_html.find_char(2, i);
			if (e != -1) {
				const int index = p_html.substr(i + 1, e - i - 1).to_int();
				if (index >= 0 && index < entries.size()) {
					// The plain class is the element's own type class, already written.
					if (names[index] == entries[index].klass) {
						if (out.ends_with(" ")) {
							out = out.substr(0, out.length() - 1);
						}
					} else {
						out += names[index];
					}
				}
				i = e + 1;
				continue;
			}
		}
		out += String::chr(p_html[i]);
		i++;
	}
	return out;
}

String HtmlSceneLooks::sheet(const String &p_scene) const {
	resolve_names();
	String out = "/* The look of " + p_scene + ": what each Control draws, read from the theme the engine uses for it (the node's overrides, the themes above it, the project's\n   theme and Godot's default theme), one class for each look. `.Button` is the plain look of a Button; `.Button.Name` a type variation or the overrides of one node.\n   Made by the scene converter. Change a class here and every node that has it follows. */\n";
	for (const Face &f : faces) {
		out += "\n@font-face {\n\tfont-family: " + f.family + ";\n\tsrc: " + f.src + ";\n}\n";
	}
	// Plain looks first, so the variations that follow are read as refinements of them.
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < entries.size(); i++) {
			const Entry &e = entries[i];
			const bool plain = names[i] == e.klass;
			if (plain != (pass == 0)) {
				continue;
			}
			out += "\n/* " + (plain ? e.klass : e.klass + ", " + names[i]) + " */\n";
			const String selector = plain ? "." + e.klass : "." + e.klass + "." + names[i];
			for (const Rule &r : e.look) {
				out += rule_text(selector + r.suffix, r.decls);
			}
		}
	}
	return out;
}

// Puts a layer over the background a box rule wrote (`background: <colour>`), under the layers given.
static void layer_background(Vector<String> &r_decls, const String &p_layers) {
	for (int i = 0; i < r_decls.size(); i++) {
		if (r_decls[i].begins_with("background: ")) {
			const String rest = r_decls[i].substr(String("background: ").length());
			r_decls.write[i] = "background: " + p_layers + (rest == "none" ? String() : ", " + rest);
			return;
		}
	}
	r_decls.push_back("background: " + p_layers);
}

HtmlSceneLooks::Look HtmlSceneLooks::slider_look(Control *p_control, bool p_vertical) {
	Look look;
	const Ref<StyleBox> track = p_control->get_theme_stylebox("slider");
	const Ref<StyleBox> area = p_control->get_theme_stylebox("grabber_area");
	const Ref<Texture2D> grabber = p_control->get_theme_icon("grabber");
	const Ref<Texture2D> grabber_hl = p_control->get_theme_icon("grabber_highlight");
	const Ref<Texture2D> grabber_off = p_control->get_theme_icon("grabber_disabled");
	const Size2 gs = grabber.is_valid() ? grabber->get_size().round() : Size2();
	const int thickness = p_vertical ? track->get_minimum_size().width : track->get_minimum_size().height;
	const int offset = p_control->get_theme_constant("grabber_offset");
	const bool centered = p_control->get_theme_constant("center_grabber") != 0;

	Rule base;
	base.decls.push_back("appearance: none");
	base.decls.push_back("margin: 0");
	base.decls.push_back("padding: 0");
	base.decls.push_back("border: 0");
	base.decls.push_back("background: transparent");
	base.decls.push_back("outline: none");
	look.push_back(base);

	// The fill is what the grabber area box draws left of the grabber: a colour from the start of the track to the grabber's middle.
	String fill_color;
	if (const StyleBoxFlat *flat = Object::cast_to<StyleBoxFlat>(area.ptr())) {
		fill_color = color(flat->get_bg_color());
	} else if (area.is_valid() && !Object::cast_to<StyleBoxEmpty>(area.ptr())) {
		problems.push_back("the filled part of the track is a " + area->get_class() + ", drawn as a flat colour only if it is a StyleBoxFlat: it is left out");
	}
	Rule bar;
	bar.suffix = "::-webkit-slider-runnable-track";
	bar.decls.push_back(String(p_vertical ? "width: " : "height: ") + px(thickness));
	box_decls(track, bar.decls, false);
	if (!fill_color.is_empty()) {
		// --ratio is on the element: 0 to 1. The grabber's middle is ratio * (size - grabber) + grabber / 2 from the start.
		const double g = p_vertical ? gs.height : gs.width;
		const String stop = "calc(var(--ratio) * 100% + (" + String(centered ? "0" : "0.5") + " - var(--ratio) * " + String(centered ? "0" : "1") + ") * " + px(g) + ")";
		const String gradient = "linear-gradient(" + String(p_vertical ? "to top" : "to right") + ", " + fill_color + " 0, " + fill_color + " " + stop + ", transparent " + stop + ")";
		bool stylebox_track = false;
		for (const String &d : bar.decls) {
			stylebox_track = stylebox_track || d.begins_with("-godot-stylebox: url(");
		}
		if (stylebox_track) {
			// A StyleBox is drawn over the background, so the fill goes in the border image, which is drawn over the StyleBox.
			bar.decls.push_back("border-image: " + gradient + " 1 fill / 0 / 0");
		} else {
			layer_background(bar.decls, gradient);
		}
	}
	look.push_back(bar);

	auto thumb = [&](const Ref<Texture2D> &p_icon, const String &p_name) {
		const String url = icon_url(p_icon, p_name);
		Vector<String> d;
		d.push_back("appearance: none");
		d.push_back("width: " + px(gs.width));
		d.push_back("height: " + px(gs.height));
		d.push_back("border: 0");
		d.push_back("background: " + (url.is_empty() ? String("none") : url + " no-repeat center / 100% 100%"));
		if (p_vertical) {
			d.push_back("margin-left: " + px((thickness - gs.width) / 2.0 + offset));
		} else {
			d.push_back("margin-top: " + px((thickness - gs.height) / 2.0 + offset));
		}
		return d;
	};
	Rule t;
	t.suffix = "::-webkit-slider-thumb";
	t.decls = thumb(grabber, "slider_grabber");
	look.push_back(t);
	Rule t_hl;
	t_hl.suffix = ":hover::-webkit-slider-thumb";
	t_hl.decls.push_back("background-image: " + icon_url(grabber_hl, "slider_grabber_hl"));
	look.push_back(t_hl);
	Rule t_off;
	t_off.suffix = ":disabled::-webkit-slider-thumb";
	t_off.decls.push_back("background-image: " + icon_url(grabber_off, "slider_grabber_disabled"));
	look.push_back(t_off);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::option_look(Control *p_control) {
	Look look = button_look(p_control, false);
	const Ref<Texture2D> arrow = p_control->get_theme_icon("arrow");
	const String url = icon_url(arrow, "option_arrow");
	const int margin = p_control->get_theme_constant("arrow_margin");
	const int h_sep = MAX(0, p_control->get_theme_constant("h_separation"));
	const Size2 as = arrow.is_valid() ? arrow->get_size() : Size2();
	// The text is left aligned and the arrow stays at the right edge, outside the text's room: the padding on the right is the box's
	// plus the arrow and the gap before it.
	const double extra = as.width + h_sep;
	for (int i = 0; i < look.size(); i++) {
		Rule &r = look.write[i];
		if (!r.suffix.is_empty() && !r.suffix.begins_with(":") && !r.suffix.begins_with("[")) {
			continue;
		}
		for (int d = 0; d < r.decls.size(); d++) {
			if (!r.decls[d].begins_with("padding: ")) {
				continue;
			}
			const Vector<String> v = r.decls[d].substr(9).split(" ", false);
			String t = v.size() > 0 ? v[0] : "0";
			String rt = v.size() > 1 ? v[1] : t;
			String bt = v.size() > 2 ? v[2] : t;
			String lt = v.size() > 3 ? v[3] : rt;
			r.decls.write[d] = "padding: " + t + " calc(" + (rt == "0" ? String("0px") : rt) + " + " + px(extra) + ") " + bt + " " + lt;
		}
		if (!url.is_empty()) {
			layer_background(r.decls, url + " no-repeat right " + px(margin) + " center / " + px(as.width) + " " + px(as.height) + " border-box");
		}
	}
	look.write[0].decls.push_back("text-align: left");
	look.write[0].decls.push_back("appearance: none");
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::menu_look(Control *p_control) {
	return button_look(p_control, false);
}

HtmlSceneLooks::Look HtmlSceneLooks::scroll_look(Control *p_control, bool p_vertical) {
	Look look;
	Rule bar;
	bar.suffix = p_vertical ? "::-webkit-scrollbar:vertical" : "::-webkit-scrollbar:horizontal";
	Ref<StyleBox> scroll = p_control->get_theme_stylebox("scroll", p_vertical ? "VScrollBar" : "HScrollBar");
	Ref<StyleBox> grabber = p_control->get_theme_stylebox("grabber", p_vertical ? "VScrollBar" : "HScrollBar");
	const Ref<Texture2D> inc = p_control->get_theme_icon("increment", p_vertical ? "VScrollBar" : "HScrollBar");
	const double thickness = scroll.is_valid() ? (p_vertical ? scroll->get_minimum_size().width : scroll->get_minimum_size().height) : 8;
	const double icon = inc.is_valid() ? (p_vertical ? inc->get_width() : inc->get_height()) : 0;
	bar.decls.push_back(String(p_vertical ? "width: " : "height: ") + px(MAX(thickness, icon)));
	look.push_back(bar);
	Rule track;
	track.suffix = "::-webkit-scrollbar-track";
	box_decls(scroll, track.decls, false);
	look.push_back(track);
	Rule thumb;
	thumb.suffix = "::-webkit-scrollbar-thumb";
	box_decls(grabber, thumb.decls, false);
	look.push_back(thumb);
	Rule hover;
	hover.suffix = "::-webkit-scrollbar-thumb:hover";
	box_decls(p_control->get_theme_stylebox("grabber_highlight", p_vertical ? "VScrollBar" : "HScrollBar"), hover.decls, false);
	look.push_back(hover);
	Rule buttons;
	buttons.suffix = "::-webkit-scrollbar-button";
	buttons.decls.push_back("display: none");
	look.push_back(buttons);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::color_button_look(Control *p_control) {
	Look look = button_look(p_control, false);
	Rule swatch;
	swatch.suffix = " > .swatch";
	swatch.decls.push_back("display: block");
	swatch.decls.push_back("width: 100%");
	swatch.decls.push_back("height: 100%");
	look.push_back(swatch);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::rich_text_look(Control *p_control) {
	Look look;
	Rule base;
	const Ref<Font> font = font_of(p_control, "normal_font");
	const int size = font_size_of(p_control, "normal_font_size");
	font_decls(font, size, base.decls, p_control->get_theme_constant("line_separation"));
	base.decls.push_back("margin: 0");
	base.decls.push_back("color: " + color(p_control->get_theme_color("default_color")));
	const Color shadow = p_control->get_theme_color("font_shadow_color");
	if (shadow.a > 0) {
		base.decls.push_back("text-shadow: " + px(p_control->get_theme_constant("shadow_offset_x")) + " " + px(p_control->get_theme_constant("shadow_offset_y")) + " 0 " + color(shadow));
	}
	box_decls(p_control->get_theme_stylebox("normal"), base.decls);
	look.push_back(base);
	struct RichFace {
		const char *selector;
		const char *font;
	};
	static const RichFace rich_faces[] = {
		{ " :is(b, strong)", "bold_font" },
		{ " :is(i, em)", "italics_font" },
		{ " :is(code, kbd)", "mono_font" },
	};
	for (const RichFace &f : rich_faces) {
		const Ref<Font> variant = p_control->get_theme_font(f.font);
		if (variant.is_valid() && variant != font) {
			Rule r;
			r.suffix = f.selector;
			const String family = face_for(variant);
			if (!family.is_empty()) {
				r.decls.push_back("font-family: " + family);
			}
			// Bold inside italics (and the reverse) keeps what the outer tag set.
			variation_decls(variant, size, r.decls, f.selector != rich_faces[1].selector, f.selector != rich_faces[0].selector);
			look.push_back(r);
		}
	}
	Rule selection;
	selection.suffix = "::selection";
	selection.decls.push_back("background-color: " + color(p_control->get_theme_color("selection_color")));
	selection.decls.push_back("color: " + color(p_control->get_theme_color("font_selected_color")));
	look.push_back(selection);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::spin_look(Control *p_control) {
	Look look;
	Rule base;
	base.decls.push_back("display: flex");
	base.decls.push_back("align-items: stretch");
	base.decls.push_back("margin: 0");
	look.push_back(base);
	Rule field;
	field.suffix = " > input";
	field.decls.push_back("flex: 1 1 0");
	field.decls.push_back("min-width: 0");
	look.push_back(field);
	const int width = p_control->get_theme_constant("buttons_width");
	const int gap = p_control->get_theme_constant("field_and_buttons_separation");
	Rule buttons;
	buttons.suffix = " > .buttons";
	buttons.decls.push_back("flex: none");
	buttons.decls.push_back("display: flex");
	buttons.decls.push_back("flex-direction: column");
	buttons.decls.push_back("width: " + px(MAX(width, 0)));
	buttons.decls.push_back("margin-left: " + px(gap));
	buttons.decls.push_back("gap: " + px(p_control->get_theme_constant("buttons_vertical_separation")));
	look.push_back(buttons);
	struct Part {
		const char *name;
		const char *box;
		const char *box_hover;
		const char *box_pressed;
		const char *box_disabled;
		const char *icon;
		const char *icon_color;
		const char *icon_hover_color;
	};
	static const Part parts[] = {
		{ "up", "up_background", "up_background_hovered", "up_background_pressed", "up_background_disabled", "up", "up_icon_modulate", "up_hover_icon_modulate" },
		{ "down", "down_background", "down_background_hovered", "down_background_pressed", "down_background_disabled", "down", "down_icon_modulate", "down_hover_icon_modulate" },
	};
	for (const Part &part : parts) {
		Rule r;
		r.suffix = String(" > .buttons > .") + part.name;
		r.decls.push_back("flex: 1 1 0");
		r.decls.push_back("min-height: 0");
		Vector<String> normal;
		box_decls(p_control->get_theme_stylebox(part.box), normal, false);
		for (const String &d : normal) {
			r.decls.push_back(d);
		}
		const String url = icon_url(p_control->get_theme_icon(part.icon), String("spin_") + part.icon);
		r.decls.push_back("background-image: " + (url.is_empty() ? String("none") : url));
		r.decls.push_back("background-repeat: no-repeat");
		r.decls.push_back("background-position: center");
		look.push_back(r);
		Vector<String> hover;
		box_decls(p_control->get_theme_stylebox(part.box_hover), hover, false);
		add_state(look, String(" > .buttons > .") + part.name + ":hover", hover, normal);
		Vector<String> pressed;
		box_decls(p_control->get_theme_stylebox(part.box_pressed), pressed, false);
		add_state(look, String(" > .buttons > .") + part.name + ":active", pressed, normal);
	}
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::tabs_look(Control *p_control, bool p_container) {
	Look look;
	const String bar = p_container ? " > .tabs" : String();
	if (p_container) {
		Rule base;
		base.decls.push_back("display: flex");
		base.decls.push_back("flex-direction: column");
		base.decls.push_back("margin: 0");
		look.push_back(base);
	}
	Rule tabs;
	tabs.suffix = bar;
	tabs.decls.push_back("display: flex");
	tabs.decls.push_back("flex: none");
	tabs.decls.push_back("align-items: stretch");
	tabs.decls.push_back("gap: " + px(p_control->get_theme_constant("tab_separation", "TabBar")));
	font_decls(font_of(p_control), font_size_of(p_control), tabs.decls);
	if (p_container) {
		tabs.decls.push_back("padding-left: " + px(p_control->get_theme_constant("side_margin")));
		box_decls(p_control->get_theme_stylebox("tabbar_background"), tabs.decls, false);
		const Ref<StyleBox> background = p_control->get_theme_stylebox("tabbar_background");
		if (background.is_valid()) {
			tabs.decls.push_back("padding-left: " + px(p_control->get_theme_constant("side_margin") + background->get_margin(SIDE_LEFT)));
			tabs.decls.push_back("padding-top: " + px(background->get_margin(SIDE_TOP)));
			tabs.decls.push_back("padding-right: " + px(background->get_margin(SIDE_RIGHT)));
			tabs.decls.push_back("padding-bottom: " + px(background->get_margin(SIDE_BOTTOM)));
		}
	}
	look.push_back(tabs);
	Rule tab;
	tab.suffix = bar + " > .tab";
	tab.decls.push_back("display: flex");
	tab.decls.push_back("align-items: center");
	tab.decls.push_back("white-space: nowrap");
	tab.decls.push_back("margin: 0");
	tab.decls.push_back("cursor: pointer");
	tab.decls.push_back("gap: " + px(p_control->get_theme_constant("icon_separation", p_container ? "TabContainer" : "TabBar")));
	Vector<String> unselected;
	unselected.push_back("color: " + color(p_control->get_theme_color("font_unselected_color")));
	box_decls(p_control->get_theme_stylebox("tab_unselected"), unselected);
	for (const String &d : unselected) {
		tab.decls.push_back(d);
	}
	look.push_back(tab);
	struct State {
		const char *suffix;
		const char *box;
		const char *color;
	};
	static const State states[] = {
		{ ":hover", "tab_hovered", "font_hovered_color" },
		{ "[aria-selected=\"true\"]", "tab_selected", "font_selected_color" },
		{ "[aria-disabled=\"true\"]", "tab_disabled", "font_disabled_color" },
	};
	for (const State &st : states) {
		Vector<String> decls;
		decls.push_back("color: " + color(p_control->get_theme_color(st.color)));
		box_decls(p_control->get_theme_stylebox(st.box), decls);
		add_state(look, bar + " > .tab" + st.suffix, decls, unselected);
	}
	if (p_container) {
		Rule panel;
		panel.suffix = " > .tabpanel";
		panel.decls.push_back("flex: 1 1 0");
		panel.decls.push_back("display: grid");
		panel.decls.push_back("position: relative");
		panel.decls.push_back("min-height: 0");
		box_decls(p_control->get_theme_stylebox("panel"), panel.decls);
		look.push_back(panel);
	}
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::item_list_look(Control *p_control) {
	Look look;
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls);
	base.decls.push_back("display: flex");
	base.decls.push_back("flex-direction: column");
	base.decls.push_back("overflow: auto");
	base.decls.push_back("margin: 0");
	base.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	box_decls(p_control->get_theme_stylebox("panel"), base.decls);
	look.push_back(base);
	const int h_sep = MAX(0, p_control->get_theme_constant("h_separation"));
	const int v_sep = MAX(0, p_control->get_theme_constant("v_separation"));
	Rule item;
	item.suffix = " > .item";
	item.decls.push_back("display: flex");
	item.decls.push_back("flex: none");
	item.decls.push_back("align-items: center");
	item.decls.push_back("white-space: pre");
	item.decls.push_back("gap: " + px(p_control->get_theme_constant("icon_margin")));
	item.decls.push_back("padding: " + px(v_sep / 2) + " " + px(h_sep / 2) + " " + px(v_sep - v_sep / 2) + " " + px(h_sep / 2));
	item.decls.push_back("box-shadow: inset 0 -1px 0 " + color(p_control->get_theme_color("guide_color")));
	look.push_back(item);
	Rule hover;
	hover.suffix = " > .item:hover";
	box_decls(p_control->get_theme_stylebox("hovered"), hover.decls, false);
	hover.decls.push_back("color: " + color(p_control->get_theme_color("font_hovered_color")));
	look.push_back(hover);
	Rule selected;
	selected.suffix = " > .item[aria-selected=\"true\"]";
	box_decls(p_control->get_theme_stylebox("selected"), selected.decls, false);
	selected.decls.push_back("color: " + color(p_control->get_theme_color("font_selected_color")));
	look.push_back(selected);
	Rule disabled;
	disabled.suffix = " > .item[aria-disabled=\"true\"]";
	disabled.decls.push_back("opacity: 0.5");
	look.push_back(disabled);
	Rule icon;
	icon.suffix = " > .item > img";
	icon.decls.push_back("flex: none");
	look.push_back(icon);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::tree_look(Control *p_control) {
	Look look;
	Rule base;
	font_decls(font_of(p_control), font_size_of(p_control), base.decls);
	base.decls.push_back("margin: 0");
	base.decls.push_back("overflow: auto");
	base.decls.push_back("color: " + color(p_control->get_theme_color("font_color")));
	box_decls(p_control->get_theme_stylebox("panel"), base.decls);
	look.push_back(base);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::foldable_look(Control *p_control) {
	Look look;
	Rule base;
	base.decls.push_back("display: flex");
	base.decls.push_back("flex-direction: column");
	base.decls.push_back("margin: 0");
	look.push_back(base);
	const int h_sep = MAX(0, p_control->get_theme_constant("h_separation"));
	Rule title;
	title.suffix = " > .title";
	title.decls.push_back("display: flex");
	title.decls.push_back("flex: none");
	title.decls.push_back("align-items: center");
	title.decls.push_back("gap: " + px(h_sep));
	title.decls.push_back("white-space: nowrap");
	title.decls.push_back("cursor: pointer");
	font_decls(font_of(p_control), font_size_of(p_control), title.decls);
	Vector<String> open;
	open.push_back("color: " + color(p_control->get_theme_color("font_color")));
	box_decls(p_control->get_theme_stylebox("title_panel"), open);
	for (const String &d : open) {
		title.decls.push_back(d);
	}
	look.push_back(title);
	Vector<String> hover;
	hover.push_back("color: " + color(p_control->get_theme_color("hover_font_color")));
	box_decls(p_control->get_theme_stylebox("title_hover_panel"), hover);
	add_state(look, " > .title:hover", hover, open);
	Vector<String> folded;
	folded.push_back("color: " + color(p_control->get_theme_color("collapsed_font_color")));
	box_decls(p_control->get_theme_stylebox("title_collapsed_panel"), folded);
	add_state(look, "[data-folded] > .title", folded, open);
	Vector<String> folded_hover;
	folded_hover.push_back("color: " + color(p_control->get_theme_color("hover_font_color")));
	box_decls(p_control->get_theme_stylebox("title_collapsed_hover_panel"), folded_hover);
	add_state(look, "[data-folded] > .title:hover", folded_hover, folded);
	Rule arrow;
	arrow.suffix = " > .title > i";
	arrow.decls.push_back("flex: none");
	arrow.decls.push_back("display: block");
	const Ref<Texture2D> expanded = p_control->get_theme_icon("expanded_arrow");
	const Ref<Texture2D> folded_icon = p_control->get_theme_icon("folded_arrow");
	const Size2 size = expanded.is_valid() ? expanded->get_size() : Size2();
	arrow.decls.push_back("width: " + px(size.width));
	arrow.decls.push_back("height: " + px(size.height));
	arrow.decls.push_back("background: " + icon_url(expanded, "foldable_expanded") + " no-repeat center / 100% 100%");
	look.push_back(arrow);
	Rule arrow_folded;
	arrow_folded.suffix = "[data-folded] > .title > i";
	arrow_folded.decls.push_back("background: " + icon_url(folded_icon, "foldable_folded") + " no-repeat center / 100% 100%");
	look.push_back(arrow_folded);
	Rule panel;
	panel.suffix = " > .content";
	panel.decls.push_back("flex: 1 1 auto");
	panel.decls.push_back("display: grid");
	panel.decls.push_back("position: relative");
	box_decls(p_control->get_theme_stylebox("panel"), panel.decls);
	look.push_back(panel);
	return look;
}

HtmlSceneLooks::Look HtmlSceneLooks::split_look(Control *p_control, bool p_vertical) {
	Look look;
	Rule base;
	base.decls.push_back("display: flex");
	base.decls.push_back(String("flex-direction: ") + (p_vertical ? "column" : "row"));
	base.decls.push_back("margin: 0");
	look.push_back(base);
	Rule grabber;
	grabber.suffix = " > .grabber";
	grabber.decls.push_back("flex: none");
	const int separation = p_control->get_theme_constant("separation");
	grabber.decls.push_back(String(p_vertical ? "height: " : "width: ") + px(MAX(0, separation)));
	box_decls(p_control->get_theme_stylebox("split_bar_background"), grabber.decls, false);
	const Ref<Texture2D> icon = p_control->get_theme_icon("grabber");
	const String url = icon_url(icon, p_vertical ? "vsplitter" : "hsplitter");
	if (!url.is_empty()) {
		layer_background(grabber.decls, url + " no-repeat center / auto");
	}
	look.push_back(grabber);
	return look;
}

// ---- Looks written in later steps ----
