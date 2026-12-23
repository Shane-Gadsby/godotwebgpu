/**************************************************************************/
/*  stylesheet_links.cpp                                                  */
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

#include "stylesheet_links.h"

#include "../style/css_values.h"
#include "../view/css_style_sheet.h"
#include "../view/html_view.h"
#include "theme_stylesheet.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/mutex.h"
#include "core/templates/hash_set.h"
#include "core/templates/safe_refcount.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"
#include "scene/main/window.h"
#include "scene/theme/theme_db.h"

namespace HtmlUI {

const char *StylesheetLinks::META_NAME = "_stylesheet_links";

static StylesheetLinks::Fallback &_fallback() {
	static StylesheetLinks::Fallback fallback;
	return fallback;
}

static Mutex &_registry_mutex() {
	static Mutex mutex;
	return mutex;
}

static HashSet<ObjectID> &_registry() {
	static HashSet<ObjectID> registry;
	return registry;
}

static bool _reapply_pending = false;

// ---- What fits ----

static CssTokenList _trim(const CssTokenList &p_tokens) {
	CssTokenList out;
	for (const CssToken &t : p_tokens) {
		if (t.type == CSS_TOKEN_EOF) {
			continue;
		}
		if (t.type == CSS_TOKEN_WHITESPACE && out.is_empty()) {
			continue;
		}
		out.push_back(t);
	}
	while (!out.is_empty() && out[out.size() - 1].type == CSS_TOKEN_WHITESPACE) {
		out.resize(out.size() - 1);
	}
	return out;
}

LinkKind StylesheetLinks::kind_for_property(Variant::Type p_type, PropertyHint p_hint, const String &p_hint_string, const String &p_name) {
	if (p_name.begins_with("theme_override_colors/")) {
		return p_type == Variant::COLOR ? LINK_COLOR : LINK_NONE;
	}
	if (p_name.begins_with("theme_override_constants/") || p_name.begins_with("theme_override_font_sizes/")) {
		return p_type == Variant::INT ? LINK_LENGTH_OR_NUMBER : LINK_NONE;
	}
	if (p_type == Variant::COLOR) {
		return p_hint == PROPERTY_HINT_NONE || p_hint == PROPERTY_HINT_COLOR_NO_ALPHA ? LINK_COLOR : LINK_NONE;
	}
	if (p_type == Variant::OBJECT) {
		return p_hint == PROPERTY_HINT_RESOURCE_TYPE && p_hint_string == "Font" ? LINK_FONT : LINK_NONE;
	}
	if (p_type != Variant::INT && p_type != Variant::FLOAT) {
		return LINK_NONE;
	}
	if (p_hint != PROPERTY_HINT_NONE && p_hint != PROPERTY_HINT_RANGE) {
		return LINK_NONE;
	}
	String suffix;
	bool radians_as_degrees = false;
	bool degrees = false;
	if (p_hint == PROPERTY_HINT_RANGE) {
		for (const String &part : p_hint_string.split(",")) {
			const String s = part.strip_edges();
			if (s.begins_with("suffix:")) {
				suffix = s.substr(7);
			} else if (s == "radians_as_degrees") {
				radians_as_degrees = true;
			} else if (s == "degrees") {
				degrees = true;
			}
		}
	}
	if (radians_as_degrees) {
		return LINK_ANGLE_RADIANS;
	}
	if (degrees || suffix == "°" || suffix == "deg") {
		return LINK_ANGLE_DEGREES;
	}
	if (suffix.is_empty()) {
		return LINK_NUMBER;
	}
	if (suffix == "px") {
		return LINK_LENGTH;
	}
	if (suffix == "%") {
		return LINK_PERCENT;
	}
	if (suffix == "s") {
		return LINK_TIME_SECONDS;
	}
	if (suffix == "ms") {
		return LINK_TIME_MILLISECONDS;
	}
	return LINK_NONE; // metres, kilograms, frames: nothing in CSS to take it from.
}

const char *StylesheetLinks::kind_name(LinkKind p_kind) {
	switch (p_kind) {
		case LINK_LENGTH:
			return "length";
		case LINK_LENGTH_OR_NUMBER:
			return "length or number";
		case LINK_NUMBER:
			return "number";
		case LINK_PERCENT:
			return "percentage";
		case LINK_ANGLE_DEGREES:
		case LINK_ANGLE_RADIANS:
			return "angle";
		case LINK_TIME_SECONDS:
		case LINK_TIME_MILLISECONDS:
			return "duration";
		case LINK_COLOR:
			return "colour";
		case LINK_FONT:
			return "font family";
		default:
			return "";
	}
}

static bool _is_em_unit(const String &p_unit) {
	return p_unit == "em" || p_unit == "rem" || p_unit == "pt";
}

static bool _has_converted_unit(const CssTokenList &p_tokens) {
	for (const CssToken &t : p_tokens) {
		if (t.type == CSS_TOKEN_DIMENSION && _is_em_unit(t.value)) {
			return true;
		}
	}
	return false;
}

static bool _has_dimension(const CssTokenList &p_tokens) {
	for (const CssToken &t : p_tokens) {
		if (t.type == CSS_TOKEN_DIMENSION || t.type == CSS_TOKEN_PERCENTAGE) {
			return true;
		}
	}
	return false;
}

static bool _is_calc(const CssTokenList &p_t) {
	return p_t.size() > 2 && p_t[0].type == CSS_TOKEN_FUNCTION && p_t[0].value == "calc";
}

Vector<String> StylesheetLinks::parse_families(const CssTokenList &p_tokens, const String &p_variable_name) {
	static const char *const generics[] = { "serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui", "ui-serif", "ui-sans-serif", "ui-monospace", "ui-rounded", "emoji", "math", "fangsong" };
	const CssTokenList t = _trim(p_tokens);
	Vector<String> families;
	String current;
	bool has_string = false;
	bool has_comma = false;
	for (const CssToken &tok : t) {
		switch (tok.type) {
			case CSS_TOKEN_STRING:
				has_string = true;
				current += (current.is_empty() ? "" : " ") + tok.value;
				break;
			case CSS_TOKEN_IDENT:
				current += (current.is_empty() ? "" : " ") + tok.value;
				break;
			case CSS_TOKEN_WHITESPACE:
				break;
			case CSS_TOKEN_COMMA:
				has_comma = true;
				if (current.is_empty()) {
					return Vector<String>();
				}
				families.push_back(current);
				current = String();
				break;
			default:
				return Vector<String>();
		}
	}
	if (!current.is_empty()) {
		families.push_back(current);
	} else if (has_comma) {
		return Vector<String>(); // A trailing comma.
	}
	if (families.is_empty()) {
		return families;
	}
	// `red` and `center` are identifiers too: a value is a font when it says so.
	bool generic = false;
	for (const String &f : families) {
		for (const char *g : generics) {
			if (f == g) {
				generic = true;
			}
		}
		if (f == "inherit" || f == "initial" || f == "unset" || f == "revert" || f == "revert-layer") {
			return Vector<String>();
		}
	}
	const String lname = p_variable_name.to_lower();
	const bool named = lname.contains("font") || lname.contains("family");
	if (!(has_string || has_comma || generic || named)) {
		return Vector<String>();
	}
	return families;
}

bool StylesheetLinks::fit_tokens(LinkKind p_kind, const CssTokenList &p_tokens, LinkFit &r_fit, const String &p_variable_name) {
	r_fit = LinkFit();
	const CssTokenList t = _trim(p_tokens);
	if (t.is_empty()) {
		r_fit.why = "has no value";
		return false;
	}
	switch (p_kind) {
		case LINK_LENGTH: {
			float px = 0.0f;
			if (t.size() == 1 && t[0].type == CSS_TOKEN_NUMBER) {
				if (t[0].number != 0.0) {
					r_fit.why = "is a number, not a length";
					return false;
				}
				r_fit.number = 0.0;
				return true;
			}
			if (t.size() == 1 && t[0].type == CSS_TOKEN_DIMENSION && !_is_em_unit(t[0].value) && t[0].value != "px") {
				r_fit.why = vformat("is in %s, which is not a length a px field can take", t[0].value);
				return false;
			}
			if (t.size() == 1 && t[0].type != CSS_TOKEN_DIMENSION && !_is_calc(t)) {
				r_fit.why = "is not a length";
				return false;
			}
			if ((t.size() > 1 && !_is_calc(t)) || !ThemeStylesheet::length_to_px(t, px)) {
				r_fit.why = "is not a length in px, pt, em or rem";
				return false;
			}
			r_fit.number = px;
			r_fit.converted = _has_converted_unit(t);
			return true;
		}
		case LINK_LENGTH_OR_NUMBER: {
			float px = 0.0f;
			if (!ThemeStylesheet::length_to_px(t, px)) {
				r_fit.why = "is not a length or a number";
				return false;
			}
			r_fit.number = px;
			r_fit.converted = _has_converted_unit(t);
			return true;
		}
		case LINK_NUMBER: {
			float n = 0.0f;
			if (t.size() == 1 && t[0].type == CSS_TOKEN_NUMBER) {
				r_fit.number = t[0].number;
				return true;
			}
			if (_is_calc(t) && !_has_dimension(t) && ThemeStylesheet::length_to_px(t, n)) {
				r_fit.number = n;
				return true;
			}
			r_fit.why = "is not a unitless number";
			return false;
		}
		case LINK_PERCENT: {
			if (t.size() == 1 && t[0].type == CSS_TOKEN_PERCENTAGE) {
				r_fit.number = t[0].number;
				return true;
			}
			r_fit.why = "is not a percentage";
			return false;
		}
		case LINK_ANGLE_DEGREES:
		case LINK_ANGLE_RADIANS: {
			if (t.size() != 1 || t[0].type != CSS_TOKEN_DIMENSION) {
				r_fit.why = "is not an angle";
				return false;
			}
			double deg = 0.0;
			const String &unit = t[0].value;
			if (unit == "deg") {
				deg = t[0].number;
			} else if (unit == "grad") {
				deg = t[0].number * 0.9;
				r_fit.converted = true;
			} else if (unit == "rad") {
				deg = t[0].number * 180.0 / Math::PI;
				r_fit.converted = true;
			} else if (unit == "turn") {
				deg = t[0].number * 360.0;
				r_fit.converted = true;
			} else {
				r_fit.why = vformat("is in %s, which is not an angle unit", unit);
				return false;
			}
			r_fit.number = p_kind == LINK_ANGLE_DEGREES ? deg : deg * Math::PI / 180.0;
			return true;
		}
		case LINK_TIME_SECONDS:
		case LINK_TIME_MILLISECONDS: {
			if (t.size() != 1 || t[0].type != CSS_TOKEN_DIMENSION || (t[0].value != "s" && t[0].value != "ms")) {
				r_fit.why = "is not a duration in s or ms";
				return false;
			}
			const double seconds = t[0].value == "s" ? t[0].number : t[0].number / 1000.0;
			r_fit.number = p_kind == LINK_TIME_SECONDS ? seconds : seconds * 1000.0;
			r_fit.converted = (t[0].value == "s") != (p_kind == LINK_TIME_SECONDS);
			return true;
		}
		case LINK_COLOR: {
			if (!StylesheetVariables::parse_color(t, r_fit.color)) {
				r_fit.why = "is not a colour";
				return false;
			}
			return true;
		}
		case LINK_FONT: {
			r_fit.families = parse_families(t, p_variable_name);
			if (r_fit.families.is_empty()) {
				r_fit.why = "is not a list of font families";
				return false;
			}
			return true;
		}
		default:
			break;
	}
	r_fit.why = "is not a kind of value a field can follow";
	return false;
}

bool StylesheetLinks::fit_text(LinkKind p_kind, const String &p_text, LinkFit &r_fit, const String &p_variable_name) {
	CssTokenList tokens;
	css_tokenize(p_text, tokens);
	return fit_tokens(p_kind, tokens, r_fit, p_variable_name);
}

static String _num(double p_value, int p_decimals = 3) {
	String s = String::num(p_value, p_decimals);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s;
}

String StylesheetLinks::describe_fit(LinkKind p_kind, const LinkFit &p_fit) {
	switch (p_kind) {
		case LINK_LENGTH:
		case LINK_LENGTH_OR_NUMBER:
			return _num(p_fit.number, 3) + " px";
		case LINK_NUMBER:
			return _num(p_fit.number, 3);
		case LINK_PERCENT:
			return _num(p_fit.number, 3) + "%";
		case LINK_ANGLE_DEGREES:
			return _num(p_fit.number, 3) + "°";
		case LINK_ANGLE_RADIANS:
			return _num(p_fit.number, 4) + " rad";
		case LINK_TIME_SECONDS:
			return _num(p_fit.number, 3) + " s";
		case LINK_TIME_MILLISECONDS:
			return _num(p_fit.number, 3) + " ms";
		case LINK_COLOR:
			return StylesheetVariables::color_to_css(p_fit.color);
		case LINK_FONT:
			return String(", ").join(p_fit.families);
		default:
			return String();
	}
}

Vector<LinkCandidate> StylesheetLinks::list_candidates(const StylesheetVariableIndex &p_index, LinkKind p_kind) {
	Vector<LinkCandidate> out;
	if (p_kind == LINK_NONE) {
		return out;
	}
	for (const StylesheetFileScan &file : p_index.get_files()) {
		HashMap<String, int> name_count;
		for (const StylesheetVariable &v : file.variables) {
			name_count[v.name]++;
		}
		for (const StylesheetVariable &v : file.variables) {
			CssTokenList value;
			if (!p_index.substitute(v.tokens, file.path, value, v.rule)) {
				continue;
			}
			LinkCandidate c;
			if (!fit_tokens(p_kind, value, c.fit, v.name)) {
				continue;
			}
			c.expression = var_expression(v.name);
			c.name = v.name;
			c.label = name_count[v.name] > 1 && !v.selector.is_empty() ? vformat("%s  (%s)", v.name, v.selector) : v.name;
			c.file = file.path;
			c.line = v.line;
			c.column = v.column;
			c.selector = v.selector;
			c.value_text = v.value_text;
			c.converted = c.fit.converted;
			c.detail = describe_fit(p_kind, c.fit);
			const CssTokenList trimmed = _trim(value);
			if (p_kind == LINK_LENGTH_OR_NUMBER && trimmed.size() == 1 && trimmed[0].type == CSS_TOKEN_NUMBER) {
				c.detail = _num(c.fit.number); // A bare number is not px.
			}
			out.push_back(c);
		}
		if (p_kind == LINK_FONT) {
			HashSet<String> seen;
			for (const StylesheetFontFace &face : file.font_faces) {
				if (seen.has(face.family.to_lower())) {
					continue;
				}
				seen.insert(face.family.to_lower());
				LinkCandidate c;
				c.expression = font_face_expression(face.family);
				c.name = face.family;
				c.label = face.family;
				c.file = file.path;
				c.line = face.line;
				c.column = face.column;
				c.value_text = face.url.is_empty() ? String("@font-face") : "@font-face  " + face.url.get_file();
				c.detail = face.family;
				c.is_face = true;
				c.fit.families.push_back(face.family);
				out.push_back(c);
			}
		}
	}
	return out;
}

// ---- Fonts ----

Ref<Font> StylesheetLinks::make_font(const Vector<String> &p_families, const Vector<StylesheetFontFace> &p_faces) {
	if (p_families.is_empty()) {
		return Ref<Font>();
	}
	for (const String &family : p_families) {
		const StylesheetFontFace *best = nullptr;
		for (const StylesheetFontFace &face : p_faces) {
			if (face.family.to_lower() != family.to_lower() || face.url.is_empty() || face.italic) {
				continue;
			}
			if (!best || Math::abs(face.weight - 400) < Math::abs(best->weight - 400)) {
				best = &face;
			}
		}
		if (best && ResourceLoader::exists(best->url)) {
			Ref<Font> font = ResourceLoader::load(best->url);
			if (font.is_valid()) {
				return font;
			}
		}
	}
	PackedStringArray names;
	for (const String &family : p_families) {
		names.push_back(family == "system-ui" || family == "ui-sans-serif" ? String("sans-serif") : family);
	}
	Ref<SystemFont> system_font;
	system_font.instantiate();
	system_font->set_font_names(names);
	return system_font;
}

bool StylesheetLinks::fonts_equivalent(const Ref<Font> &p_a, const Ref<Font> &p_b) {
	if (p_a == p_b) {
		return true;
	}
	if (p_a.is_null() || p_b.is_null()) {
		return false;
	}
	const SystemFont *sa = Object::cast_to<SystemFont>(p_a.ptr());
	const SystemFont *sb = Object::cast_to<SystemFont>(p_b.ptr());
	if (sa && sb) {
		return sa->get_font_names() == sb->get_font_names() && sa->get_font_weight() == sb->get_font_weight() && sa->get_font_italic() == sb->get_font_italic();
	}
	return !p_a->get_path().is_empty() && p_a->get_path() == p_b->get_path();
}

// ---- Expressions ----

String StylesheetLinks::font_face_expression(const String &p_family) {
	return "font-face(\"" + p_family.replace("\"", "") + "\")";
}

LinkTarget StylesheetLinks::parse_expression(const String &p_expression) {
	LinkTarget target;
	String e = p_expression.strip_edges();
	if (e.begins_with("font-face(") && e.ends_with(")")) {
		String family = e.substr(10, e.length() - 11).strip_edges();
		if (family.length() >= 2 && (family[0] == '"' || family[0] == '\'') && family[family.length() - 1] == family[0]) {
			family = family.substr(1, family.length() - 2);
		}
		if (!family.is_empty()) {
			target.font_face = family;
			target.expression = font_face_expression(family);
		}
		return target;
	}
	if (e.begins_with("var(") && e.ends_with(")")) {
		e = e.substr(4, e.length() - 5).strip_edges();
		const int comma = e.find_char(',');
		if (comma >= 0) {
			e = e.substr(0, comma).strip_edges();
		}
	}
	if (e.begins_with("--") && e.length() > 2 && !e.contains(" ") && !e.contains("(")) {
		target.variable = e;
		target.expression = var_expression(e);
	}
	return target;
}

// ---- Scope ----

static Vector<Ref<Theme>> _themes_in_scope(const Object *p_object) {
	return ThemeDB::get_themes_in_scope(p_object);
}

// A value set through ThemeDB: every link reads it at once (the signal comes after the themes took it).
static void _style_variable_changed(const String &p_name, const Ref<Theme> &p_theme) {
	StylesheetLinks::apply_all(StylesheetLinks::read_only_moved_variable ? p_name : String());
}

void StylesheetLinks::_watch_style_variables() {
	ThemeDB *db = ThemeDB::get_singleton();
	if (!db) {
		return;
	}
	const Callable callable = callable_mp_static(&_style_variable_changed);
	if (!db->is_connected(SNAME("style_variable_changed"), callable)) {
		db->connect(SNAME("style_variable_changed"), callable);
	}
}

void StylesheetLinks::_watch_theme(const Ref<Theme> &p_theme) {
	const Callable callable = callable_mp_static(&StylesheetLinks::_theme_changed);
	if (!p_theme->is_connected(CoreStringName(changed), callable)) {
		p_theme->connect(CoreStringName(changed), callable);
	}
}

bool StylesheetLinks::find_variable(const Object *p_object, const String &p_name, Variable &r_variable) {
	r_variable = Variable();
	_watch_style_variables();
	for (const Ref<Theme> &theme : _themes_in_scope(p_object)) {
		// Every theme in scope is watched, the ones without the variable too: a sheet edit can add it.
		_watch_theme(theme);
	}
	// The nearest theme in scope that has it (a value set at runtime counts, the theme's own or the project-wide one), then the
	// project-wide values no theme holds.
	ThemeDB *db = ThemeDB::get_singleton();
	ThemeDB::StyleVariable found;
	if (db && db->find_style_variable(p_object, p_name, found)) {
		r_variable.text = found.text;
		r_variable.source = SOURCE_THEME;
		r_variable.theme = found.theme;
		return true;
	}
	const Fallback &fallback = _fallback();
	if (fallback.find_variable && fallback.find_variable(p_name, r_variable.text)) {
		r_variable.source = SOURCE_EDITOR;
		return true;
	}
	return false;
}

void StylesheetLinks::get_font_faces(const Object *p_object, Vector<StylesheetFontFace> &r_faces) {
	for (const Ref<Theme> &theme : _themes_in_scope(p_object)) {
		_watch_theme(theme);
		const CssStyleSheet *sheet = Object::cast_to<CssStyleSheet>(theme->get_stylesheet().ptr());
		if (sheet) {
			StylesheetVariables::scan_font_faces(sheet->get_data(), sheet->get_path(), r_faces);
		}
	}
	// A running game has no editor index: the pages on screen say what their own <style> and linked sheets declare, so a link to a
	// face an .html file declares follows it there too.
	for (const HtmlView *view : HtmlView::get_live_views()) {
		view->collect_font_faces(r_faces);
	}
	const Fallback &fallback = _fallback();
	if (fallback.get_font_faces) {
		fallback.get_font_faces(r_faces);
	}
}

// ---- Links ----

// "theme_override_colors/font_color" and the two others a Control keeps links for itself (Control::set_theme_override_link).
static bool _override_route(const String &p_property, Theme::DataType &r_type, StringName &r_name) {
	if (p_property.begins_with("theme_override_colors/")) {
		r_type = Theme::DATA_TYPE_COLOR;
	} else if (p_property.begins_with("theme_override_constants/")) {
		r_type = Theme::DATA_TYPE_CONSTANT;
	} else if (p_property.begins_with("theme_override_font_sizes/")) {
		r_type = Theme::DATA_TYPE_FONT_SIZE;
	} else {
		return false;
	}
	r_name = p_property.get_slicec('/', 1);
	return true;
}

static Dictionary _meta_links(const Object *p_object) {
	if (!p_object->has_meta(StylesheetLinks::META_NAME)) {
		return Dictionary();
	}
	return p_object->get_meta(StylesheetLinks::META_NAME, Dictionary());
}

Dictionary StylesheetLinks::get_links(const Object *p_object) {
	Dictionary links = _meta_links(p_object).duplicate();
	if (const Control *control = Object::cast_to<Control>(p_object)) {
		const Dictionary own = control->get("theme_override_links");
		for (const KeyValue<Variant, Variant> &kv : own) {
			const String key = kv.key;
			const String kind = key.get_slicec('/', 0);
			const String property = "theme_override_" + kind + "/" + key.get_slicec('/', 1);
			if (!links.has(property)) {
				links[property] = kv.value;
			}
		}
	}
	return links;
}

String StylesheetLinks::get_link(const Object *p_object, const String &p_property) {
	const Dictionary meta = _meta_links(p_object);
	if (meta.has(p_property)) {
		return meta[p_property];
	}
	Theme::DataType type;
	StringName name;
	if (const Control *control = Object::cast_to<Control>(p_object)) {
		if (_override_route(p_property, type, name)) {
			return control->get_theme_override_link(type, name);
		}
	}
	return String();
}

bool StylesheetLinks::set_link(Object *p_object, const String &p_property, const String &p_expression) {
	ERR_FAIL_NULL_V(p_object, false);
	Theme::DataType type = Theme::DATA_TYPE_COLOR;
	StringName name;
	Control *control = Object::cast_to<Control>(p_object);
	const bool route = control && _override_route(p_property, type, name);

	Dictionary links = _meta_links(p_object).duplicate();
	if (p_expression.strip_edges().is_empty()) {
		// Unlinking keeps the property's value: from now on it is the property's own.
		links.erase(p_property);
		if (route) {
			control->set_theme_override_link(type, name, String());
		}
	} else {
		const LinkTarget target = parse_expression(p_expression);
		ERR_FAIL_COND_V_MSG(!target.valid(), false, vformat("'%s' is neither var(--name) nor font-face(\"Family\").", p_expression));
		links[p_property] = target.expression;
		if (route && !target.variable.is_empty()) {
			control->set_theme_override_link(type, name, target.expression);
		}
	}
	if (links.is_empty()) {
		p_object->remove_meta(META_NAME);
	} else {
		p_object->set_meta(META_NAME, links);
	}
	apply_links(p_object);
	if (Engine::get_singleton()->is_editor_hint()) {
		p_object->notify_property_list_changed();
	}
	return true;
}

// A property path: `modulate`, `material_override:albedo_color` (a property of a sub-resource), `modulate:a` (a component of a vector
// or colour). The object that owns the last property is the target; the links of a node name properties of its own and of the
// resources it holds.
struct PathTarget {
	Object *object = nullptr;
	StringName property;
	StringName component; // "" unless the path ends in a component of a vector or colour.
	PropertyInfo info;

	Variant get() const {
		if (component == StringName()) {
			return object->get(property);
		}
		Vector<StringName> names;
		names.push_back(property);
		names.push_back(component);
		bool valid = false;
		return object->get_indexed(names, &valid);
	}
	void set(const Variant &p_value) const {
		if (component == StringName()) {
			object->set(property, p_value);
			return;
		}
		Vector<StringName> names;
		names.push_back(property);
		names.push_back(component);
		bool valid = false;
		object->set_indexed(names, p_value, &valid);
	}
};

static bool _find_info_of(const Object *p_object, const StringName &p_property, PropertyInfo &r_info) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &pi : list) {
		if (pi.name == String(p_property)) {
			r_info = pi;
			return true;
		}
	}
	return false;
}

static bool _resolve_path(Object *p_object, const String &p_path, PathTarget &r_target, String *r_why = nullptr) {
	String why;
	String &reason = r_why ? *r_why : why;
	const Vector<String> parts = p_path.split(":");
	if (!p_object || parts.is_empty() || p_path.is_empty()) {
		reason = "no property named";
		return false;
	}
	Object *current = p_object;
	for (int i = 0; i < parts.size() - 1; i++) {
		bool valid = false;
		const Variant value = current->get(parts[i], &valid);
		if (!valid) {
			reason = vformat("'%s' has no property '%s'", current->get_class(), parts[i]);
			return false;
		}
		if (value.get_type() == Variant::OBJECT) {
			Object *next = value;
			if (!next) {
				reason = vformat("'%s' holds nothing yet", parts[i]);
				return false;
			}
			current = next;
			continue;
		}
		const Variant::Type type = value.get_type();
		const bool int_vector = type == Variant::VECTOR2I || type == Variant::VECTOR3I || type == Variant::VECTOR4I;
		const bool vector_like = int_vector || type == Variant::COLOR || type == Variant::VECTOR2 || type == Variant::VECTOR3 || type == Variant::VECTOR4 || type == Variant::QUATERNION;
		if (vector_like && i == parts.size() - 2) {
			r_target.object = current;
			r_target.property = parts[i];
			r_target.component = parts[i + 1];
			// A component is a number of the vector's own kind with the vector's own hint (`suffix:px` makes it a length).
			PropertyInfo parent;
			r_target.info = PropertyInfo(int_vector ? Variant::INT : Variant::FLOAT, p_path);
			if (_find_info_of(current, parts[i], parent)) {
				r_target.info.hint = parent.hint;
				r_target.info.hint_string = parent.hint_string;
			}
			bool ok = false;
			current->get_indexed(Vector<StringName>({ r_target.property, r_target.component }), &ok);
			if (!ok) {
				reason = vformat("'%s' has no component '%s'", parts[i], parts[i + 1]);
			}
			return ok;
		}
		reason = vformat("'%s' is not a resource", parts[i]);
		return false;
	}
	r_target.object = current;
	r_target.property = parts[parts.size() - 1];
	r_target.component = StringName();
	if (!_find_info_of(current, r_target.property, r_target.info)) {
		reason = vformat("'%s' has no property '%s'", current->get_class(), parts[parts.size() - 1]);
		return false;
	}
	return true;
}

String StylesheetLinks::get_link_through(const Object *p_owner, const Object *p_target, const String &p_property, String *r_key) {
	if (!p_owner || !p_target || p_owner == p_target) {
		return String();
	}
	const Dictionary meta = _meta_links(p_owner);
	for (const KeyValue<Variant, Variant> &kv : meta) {
		const String key = kv.key;
		// A link of the owner's own property is the owner's row; a path ends in the property of a resource it holds.
		if (!key.contains_char(':') || key.get_slicec(':', key.get_slice_count(":") - 1) != p_property) {
			continue;
		}
		PathTarget target;
		if (_resolve_path(const_cast<Object *>(p_owner), key, target) && target.object == p_target && target.component == StringName() && String(target.property) == p_property) {
			if (r_key) {
				*r_key = key;
			}
			return kv.value;
		}
	}
	return String();
}

// What a script asks for: the property must exist and take a value a style sheet can give.
static bool _hook_set_link(Object *p_object, const String &p_property, const String &p_expression) {
	if (!p_expression.strip_edges().is_empty()) {
		PathTarget target;
		String why;
		ERR_FAIL_COND_V_MSG(!_resolve_path(p_object, p_property, target, &why), false, vformat("Cannot link '%s': %s.", p_property, why));
		const LinkKind kind = StylesheetLinks::kind_for_property(target.info.type, target.info.hint, target.info.hint_string, target.info.name);
		ERR_FAIL_COND_V_MSG(kind == LINK_NONE, false, vformat("Cannot link '%s': it takes no value a style sheet can give (a colour, a number, a length, a font).", p_property));
	}
	return StylesheetLinks::set_link(p_object, p_property, p_expression);
}

static String _expression_name(const String &p_expression) {
	const LinkTarget target = StylesheetLinks::parse_expression(p_expression);
	return target.variable.is_empty() ? p_expression : target.variable;
}

static String _hook_get_link(const Object *p_object, const String &p_property) {
	return _expression_name(StylesheetLinks::get_link(p_object, p_property));
}

static Dictionary _hook_get_links(const Object *p_object) {
	Dictionary out;
	const Dictionary links = StylesheetLinks::get_links(p_object);
	for (const KeyValue<Variant, Variant> &kv : links) {
		out[kv.key] = _expression_name(kv.value);
	}
	return out;
}

bool StylesheetLinks::resolve_value(const Object *p_object, const PropertyInfo &p_info, const String &p_expression, Variant &r_value, Source *r_source, String *r_why) {
	String why;
	String &reason = r_why ? *r_why : why;
	if (r_source) {
		*r_source = SOURCE_NONE;
	}
	const LinkKind kind = kind_for_property(p_info.type, p_info.hint, p_info.hint_string, p_info.name);
	if (kind == LINK_NONE) {
		reason = "the property takes no value a style sheet can give";
		return false;
	}
	const LinkTarget target = parse_expression(p_expression);
	if (!target.valid()) {
		reason = "not a link";
		return false;
	}
	if (!target.font_face.is_empty()) {
		if (kind != LINK_FONT) {
			reason = "an @font-face is a font";
			return false;
		}
		Vector<StylesheetFontFace> faces;
		get_font_faces(p_object, faces);
		bool known = false;
		for (const StylesheetFontFace &f : faces) {
			known = known || f.family.to_lower() == target.font_face.to_lower();
		}
		if (!known) {
			reason = vformat("no @font-face names '%s'", target.font_face);
			return false;
		}
		Vector<String> families;
		families.push_back(target.font_face);
		r_value = make_font(families, faces);
		if (r_source) {
			*r_source = SOURCE_THEME;
		}
		return true;
	}
	Variable variable;
	if (!find_variable(p_object, target.variable, variable)) {
		reason = vformat("no style sheet in scope has %s", target.variable);
		return false;
	}
	LinkFit fit;
	if (!fit_text(kind, variable.text, fit, target.variable)) {
		reason = vformat("%s %s", target.variable, fit.why);
		return false;
	}
	if (r_source) {
		*r_source = variable.source;
	}
	switch (kind) {
		case LINK_COLOR:
			r_value = fit.color;
			return true;
		case LINK_FONT: {
			Vector<StylesheetFontFace> faces;
			get_font_faces(p_object, faces);
			r_value = make_font(fit.families, faces);
			return true;
		}
		default:
			break;
	}
	if (p_info.type == Variant::INT) {
		r_value = (int64_t)Math::round(fit.number);
	} else {
		r_value = fit.number;
	}
	return true;
}

static bool _same_value(const Variant &p_a, const Variant &p_b) {
	if (p_a.get_type() == Variant::OBJECT || p_b.get_type() == Variant::OBJECT) {
		Ref<Font> a = p_a;
		Ref<Font> b = p_b;
		return StylesheetLinks::fonts_equivalent(a, b);
	}
	if ((p_a.get_type() == Variant::INT || p_a.get_type() == Variant::FLOAT) && (p_b.get_type() == Variant::INT || p_b.get_type() == Variant::FLOAT)) {
		return Math::is_equal_approx((double)p_a, (double)p_b);
	}
	return p_a == p_b;
}

static SafeNumeric<uint64_t> links_read;
bool StylesheetLinks::read_only_moved_variable = true;

uint64_t StylesheetLinks::get_links_read_for_test() {
	return links_read.get();
}

bool StylesheetLinks::apply_links(Object *p_object, const String &p_only_variable) {
	ERR_FAIL_NULL_V(p_object, false);
	const Dictionary links = _meta_links(p_object);
	if (links.is_empty()) {
		return false;
	}
	bool changed = false;
	for (const KeyValue<Variant, Variant> &kv : links) {
		if (!p_only_variable.is_empty()) {
			// A link to a variable that did not move reads what it read last time (a font face is not a variable).
			const LinkTarget target = parse_expression(kv.value);
			if (target.variable != p_only_variable) {
				continue;
			}
		}
		links_read.increment();
		const String property = kv.key;
		PathTarget target;
		if (!_resolve_path(p_object, property, target)) {
			continue; // A resource that is not there yet, a property the class no longer has.
		}
		Variant value;
		if (!resolve_value(p_object, target.info, kv.value, value)) {
			continue; // The property keeps the value it has.
		}
		const Variant current = target.get();
		if (current.get_type() != Variant::NIL && _same_value(current, value)) {
			continue;
		}
		target.set(value);
		changed = true;
	}
	if (changed && Engine::get_singleton()->is_editor_hint()) {
		p_object->notify_property_list_changed();
	}
	return changed;
}

void StylesheetLinks::apply_all(const String &p_only_variable) {
	_reapply_pending = false;
	Vector<ObjectID> ids;
	{
		MutexLock lock(_registry_mutex());
		for (const ObjectID &id : _registry()) {
			ids.push_back(id);
		}
	}
	Vector<ObjectID> dead;
	for (const ObjectID &id : ids) {
		Object *object = ObjectDB::get_instance(id);
		if (!object) {
			dead.push_back(id);
			continue;
		}
		apply_links(object, p_only_variable);
	}
	if (!dead.is_empty()) {
		MutexLock lock(_registry_mutex());
		for (const ObjectID &id : dead) {
			_registry().erase(id);
		}
	}
}

void StylesheetLinks::_meta_changed(Object *p_object, const StringName &p_name) {
	static const StringName meta_name(META_NAME);
	if (p_name != meta_name) {
		return;
	}
	const ObjectID id = p_object->get_instance_id();
	const bool linked = p_object->has_meta(meta_name);
	{
		MutexLock lock(_registry_mutex());
		if (linked) {
			_registry().insert(id);
		} else {
			_registry().erase(id);
		}
	}
	if (linked && MessageQueue::get_singleton()) {
		// Not now: a scene being loaded still has properties to set, and they hold the value the file saved.
		callable_mp_static(&StylesheetLinks::_apply_deferred).bind((uint64_t)id).call_deferred();
	}
}

void StylesheetLinks::_apply_deferred(uint64_t p_id) {
	Object *object = ObjectDB::get_instance(ObjectID(p_id));
	if (!object) {
		MutexLock lock(_registry_mutex());
		_registry().erase(ObjectID(p_id));
		return;
	}
	apply_links(object);
}

void StylesheetLinks::_apply_all_deferred() {
	apply_all();
}

void StylesheetLinks::_theme_changed() {
	notify_variables_changed();
}

void StylesheetLinks::notify_variables_changed() {
	if (_reapply_pending || !MessageQueue::get_singleton()) {
		return;
	}
	_reapply_pending = true;
	callable_mp_static(&StylesheetLinks::_apply_all_deferred).call_deferred();
}

void StylesheetLinks::set_fallback(const Fallback &p_fallback) {
	_fallback() = p_fallback;
}

void StylesheetLinks::install() {
	Object::meta_changed_hook = &StylesheetLinks::_meta_changed;
	ThemeDB::style_link_hooks.set_link = &_hook_set_link;
	ThemeDB::style_link_hooks.get_link = &_hook_get_link;
	ThemeDB::style_link_hooks.get_links = &_hook_get_links;
}

void StylesheetLinks::uninstall() {
	if (Object::meta_changed_hook == &StylesheetLinks::_meta_changed) {
		Object::meta_changed_hook = nullptr;
	}
	if (ThemeDB::style_link_hooks.set_link == &_hook_set_link) {
		ThemeDB::style_link_hooks = ThemeDB::StyleLinkHooks();
	}
	set_fallback(Fallback());
	MutexLock lock(_registry_mutex());
	_registry().clear();
}

} // namespace HtmlUI
