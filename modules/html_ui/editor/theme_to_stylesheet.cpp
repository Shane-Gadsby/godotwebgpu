/**************************************************************************/
/*  theme_to_stylesheet.cpp                                               */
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

#include "theme_to_stylesheet.h"

#include "../language/lang_document.h"
#include "../language/lang_format.h"
#include "../theme/theme_stylesheet.h"
#include "../view/css_style_sheet.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/font.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/texture.h"
#include "scene/theme/theme_db.h"

namespace HtmlUI {

// ---- Text ----

namespace {

String _num(double p_value) {
	if (p_value == 0.0) {
		return "0";
	}
	String s = String::num(p_value, 4);
	if (s.contains(".")) {
		while (s.ends_with("0")) {
			s = s.left(s.length() - 1);
		}
		if (s.ends_with(".")) {
			s = s.left(s.length() - 1);
		}
	}
	return s;
}

String _num6(double p_value) {
	String s = String::num(p_value, 6);
	if (s.contains(".")) {
		while (s.ends_with("0")) {
			s = s.left(s.length() - 1);
		}
		if (s.ends_with(".")) {
			s = s.left(s.length() - 1);
		}
	}
	return s;
}

String _px(double p_value) {
	return p_value == 0.0 ? String("0") : _num(p_value) + "px";
}

// The shortest CSS box value (top right bottom left).
String _box4(const String &p_t, const String &p_r, const String &p_b, const String &p_l) {
	if (p_t == p_r && p_r == p_b && p_b == p_l) {
		return p_t;
	}
	if (p_t == p_b && p_r == p_l) {
		return p_t + " " + p_r;
	}
	if (p_r == p_l) {
		return p_t + " " + p_r + " " + p_b;
	}
	return p_t + " " + p_r + " " + p_b + " " + p_l;
}

String _quote(const String &p_text) {
	return "\"" + p_text.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
}

bool _is_ident(const String &p_text) {
	if (p_text.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (!(is_ascii_alphanumeric_char(c) || c == '_' || (c == '-' && i > 0))) {
			return false;
		}
	}
	return !is_digit(p_text[0]);
}

// A colour as the shortest text that reads back as the same colour: #rrggbb(aa) when 8 bits hold it, else color(srgb ...) with Godot's floats.
String _color_literal(const Color &p_color) {
	const String hex = p_color.to_html(p_color.a < 1.0f);
	if (Color::html(hex).is_equal_approx(p_color)) {
		return "#" + hex;
	}
	// Godot's own floats, to six decimals: finer than is_equal_approx asks.
	String s = "color(srgb " + _num6(p_color.r) + " " + _num6(p_color.g) + " " + _num6(p_color.b);
	if (p_color.a < 1.0f) {
		s += " / " + _num6(p_color.a);
	}
	return s + ")";
}

// A colour inside a declaration value before the variables are chosen: \x01 role \x03 literal \x02.
String _color_ref(const Color &p_color, const String &p_role) {
	return String::chr(1) + p_role + String::chr(3) + _color_literal(p_color) + String::chr(2);
}

String _sanitise_file(const String &p_name) {
	String out;
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		out += (is_ascii_alphanumeric_char(c) || c == '_' || c == '-' || c == '.') ? String::chr(c) : String("_");
	}
	return out;
}

} // namespace

// ---- Equality ----

namespace {

bool _resource_equal(const Ref<Resource> &p_a, const Ref<Resource> &p_b, int p_depth, String &r_why);

bool _variant_equal(const Variant &p_a, const Variant &p_b, int p_depth, String &r_why) {
	if (p_a.get_type() == Variant::OBJECT || p_b.get_type() == Variant::OBJECT) {
		const Ref<Resource> ra = p_a;
		const Ref<Resource> rb = p_b;
		return _resource_equal(ra, rb, p_depth + 1, r_why);
	}
	if (p_a.get_type() != p_b.get_type()) {
		return false;
	}
	switch (p_a.get_type()) {
		case Variant::FLOAT:
			return Math::is_equal_approx((double)p_a, (double)p_b);
		case Variant::COLOR:
			return ((Color)p_a).is_equal_approx((Color)p_b);
		case Variant::VECTOR2:
			return ((Vector2)p_a).is_equal_approx((Vector2)p_b);
		default:
			return p_a == p_b;
	}
}

bool _image_equal(const Ref<Resource> &p_a, const Ref<Resource> &p_b, bool &r_known) {
	r_known = false;
	const Ref<Texture2D> ta = p_a;
	const Ref<Texture2D> tb = p_b;
	if (ta.is_null() || tb.is_null()) {
		return false;
	}
	const Ref<Image> ia = ta->get_image();
	const Ref<Image> ib = tb->get_image();
	if (ia.is_null() || ib.is_null() || ia->is_empty() || ib->is_empty()) {
		return false;
	}
	r_known = true;
	return ia->get_size() == ib->get_size() && ia->get_format() == ib->get_format() && ia->get_data() == ib->get_data();
}

// Resources that are files of their own are the same when they are the same file; the others by what they hold.
bool _resource_equal(const Ref<Resource> &p_a, const Ref<Resource> &p_b, int p_depth, String &r_why) {
	if (p_a == p_b) {
		return true;
	}
	if (p_a.is_null() || p_b.is_null()) {
		r_why = "one is empty";
		return false;
	}
	if (p_a->get_class() != p_b->get_class()) {
		r_why = vformat("%s is not a %s", p_a->get_class(), p_b->get_class());
		return false;
	}
	if (!p_a->is_built_in() && !p_b->is_built_in() && p_a->get_path() == p_b->get_path()) {
		return true;
	}
	if (p_depth > 6) {
		return true;
	}
	bool image_known = false;
	if (_image_equal(p_a, p_b, image_known)) {
		return true;
	}
	if (image_known) {
		r_why = "the pixels differ";
		return false;
	}
	const bool is_box = Object::cast_to<StyleBox>(p_a.ptr()) != nullptr;
	if (is_box) {
		const StyleBox *a = Object::cast_to<StyleBox>(p_a.ptr());
		const StyleBox *b = Object::cast_to<StyleBox>(p_b.ptr());
		for (int s = 0; s < 4; s++) {
			if (!Math::is_equal_approx(a->get_margin((Side)s), b->get_margin((Side)s))) {
				r_why = vformat("the content margin of side %d is %s, not %s", s, rtos(a->get_margin((Side)s)), rtos(b->get_margin((Side)s)));
				return false;
			}
		}
	}
	List<PropertyInfo> properties;
	p_a->get_property_list(&properties);
	for (const PropertyInfo &pi : properties) {
		if (!(pi.usage & PROPERTY_USAGE_STORAGE) || pi.name == "resource_local_to_scene" || pi.name == "resource_path" || pi.name == "resource_scene_unique_id" || pi.name == "script" || pi.name.begins_with("metadata/")) {
			continue;
		}
		// A font's glyph cache is what rendering has made of it so far, not what the font is.
		if (pi.name.begins_with("cache/")) {
			continue;
		}
		if (is_box && pi.name.begins_with("content_margin_")) {
			continue;
		}
		const Variant a = p_a->get(pi.name);
		const Variant b = p_b->get(pi.name);
		String why;
		if (!_variant_equal(a, b, p_depth, why)) {
			r_why = vformat("'%s' is %s, not %s", pi.name, why.is_empty() ? String(a.stringify()).left(60) : why, String(b.stringify()).left(60));
			return false;
		}
	}
	return true;
}

// The value of an item that exists and holds something, false for an item that is absent or an empty (null) one.
bool _raw_item(const Ref<Theme> &p_theme, Theme::DataType p_kind, const StringName &p_name, const StringName &p_type, Variant &r_value) {
	if (!p_theme->has_theme_item_nocheck(p_kind, p_name, p_type)) {
		return false;
	}
	switch (p_kind) {
		case Theme::DATA_TYPE_FONT:
			if (!p_theme->has_font_no_default(p_name, p_type)) {
				return false;
			}
			break;
		case Theme::DATA_TYPE_ICON:
			if (!p_theme->has_icon(p_name, p_type)) {
				return false;
			}
			break;
		case Theme::DATA_TYPE_STYLEBOX:
			if (!p_theme->has_stylebox(p_name, p_type)) {
				return false;
			}
			break;
		case Theme::DATA_TYPE_SOUND:
			if (!p_theme->has_sound(p_name, p_type)) {
				return false;
			}
			break;
		default:
			break;
	}
	r_value = p_theme->get_theme_item(p_kind, p_name, p_type);
	return true;
}

const char *_kind_name(Theme::DataType p_kind) {
	switch (p_kind) {
		case Theme::DATA_TYPE_COLOR:
			return "colour";
		case Theme::DATA_TYPE_CONSTANT:
			return "constant";
		case Theme::DATA_TYPE_FONT:
			return "font";
		case Theme::DATA_TYPE_FONT_SIZE:
			return "font size";
		case Theme::DATA_TYPE_ICON:
			return "icon";
		case Theme::DATA_TYPE_STYLEBOX:
			return "stylebox";
		case Theme::DATA_TYPE_SOUND:
			return "sound";
		default:
			return "item";
	}
}

} // namespace

bool ThemeToStylesheet::items_equal(Theme::DataType p_kind, const Variant &p_a, const Variant &p_b, String &r_why) {
	switch (p_kind) {
		case Theme::DATA_TYPE_COLOR: {
			const Color a = p_a;
			const Color b = p_b;
			if (!a.is_equal_approx(b)) {
				r_why = vformat("is %s, not %s", a.to_html(), b.to_html());
				return false;
			}
			return true;
		}
		case Theme::DATA_TYPE_CONSTANT:
		case Theme::DATA_TYPE_FONT_SIZE: {
			if ((int)p_a != (int)p_b) {
				r_why = vformat("is %d, not %d", (int)p_a, (int)p_b);
				return false;
			}
			return true;
		}
		default: {
			const Ref<Resource> a = p_a;
			const Ref<Resource> b = p_b;
			String why;
			if (!_resource_equal(a, b, 0, why)) {
				r_why = why;
				return false;
			}
			return true;
		}
	}
}

Vector<String> ThemeToStylesheet::compare_themes(const Ref<Theme> &p_a, const Ref<Theme> &p_b) {
	Vector<String> out;
	HashSet<String> types;
	for (const Ref<Theme> &theme : { p_a, p_b }) {
		List<StringName> list;
		theme->get_type_list(&list);
		for (const StringName &t : list) {
			types.insert(t);
		}
	}
	LocalVector<String> sorted;
	for (const String &t : types) {
		sorted.push_back(t);
	}
	sorted.sort();
	for (const String &type : sorted) {
		for (int dt = 0; dt < Theme::DATA_TYPE_MAX; dt++) {
			const Theme::DataType kind = (Theme::DataType)dt;
			HashSet<String> names;
			for (const Ref<Theme> &theme : { p_a, p_b }) {
				List<StringName> list;
				theme->get_theme_item_list(kind, type, &list);
				for (const StringName &n : list) {
					names.insert(n);
				}
			}
			LocalVector<String> sorted_names;
			for (const String &n : names) {
				sorted_names.push_back(n);
			}
			sorted_names.sort();
			for (const String &name : sorted_names) {
				Variant a, b;
				const bool has_a = _raw_item(p_a, kind, name, type, a);
				const bool has_b = _raw_item(p_b, kind, name, type, b);
				if (has_a != has_b) {
					out.push_back(vformat("%s/%s (%s): only in the %s theme", type, name, _kind_name(kind), has_a ? "first" : "second"));
				} else if (has_a) {
					String why;
					if (!items_equal(kind, a, b, why)) {
						out.push_back(vformat("%s/%s (%s): %s", type, name, _kind_name(kind), why));
					}
				}
			}
		}
		if (p_a->get_type_variation_base(type) != p_b->get_type_variation_base(type)) {
			out.push_back(vformat("%s: the type variation base is '%s', not '%s'", type, p_a->get_type_variation_base(type), p_b->get_type_variation_base(type)));
		}
	}
	String why;
	if (p_a->has_default_font() != p_b->has_default_font() || (p_a->has_default_font() && !_resource_equal(p_a->get_default_font(), p_b->get_default_font(), 0, why))) {
		out.push_back("default_font differs " + why);
	}
	if (p_a->get_default_font_size() != p_b->get_default_font_size()) {
		out.push_back(vformat("default_font_size is %d, not %d", p_a->get_default_font_size(), p_b->get_default_font_size()));
	}
	if (!Math::is_equal_approx(p_a->get_default_base_scale(), p_b->get_default_base_scale())) {
		out.push_back(vformat("default_base_scale is %s, not %s", rtos(p_a->get_default_base_scale()), rtos(p_b->get_default_base_scale())));
	}
	return out;
}

Ref<Theme> ThemeToStylesheet::import_sheet(const String &p_css_path) {
	Ref<CssStyleSheet> sheet = ResourceLoader::load(p_css_path, "", ResourceLoader::CACHE_MODE_IGNORE);
	Ref<Theme> theme;
	theme.instantiate();
	if (sheet.is_valid()) {
		theme->set_stylesheet(sheet);
	}
	return theme;
}

String ThemeToStylesheet::Result::summary() const {
	String s = vformat("%d of %d theme items written and read back equal, %d rules, %d resource file%s", exact_count, item_count, rule_count, files.size(), files.size() == 1 ? "" : "s");
	if (!unsupported.is_empty()) {
		s += vformat("; %d do not round-trip:", unsupported.size());
		for (const Note &n : unsupported) {
			s += "\n  " + (n.theme_type.is_empty() ? String() : n.theme_type + (n.item.is_empty() ? String() : "/" + n.item) + ": ") + n.text;
		}
	}
	return s;
}

// ---- The exporter ----

namespace {

enum DeclCat {
	CAT_NONE,
	CAT_BOX,
	CAT_COLOR,
	CAT_FAMILY,
	CAT_SIZE,
	CAT_EXTRA,
};

DeclCat _decl_cat(const String &p_name) {
	if (p_name == "color") {
		return CAT_COLOR;
	}
	if (p_name == "font-family" || p_name == "font-weight" || p_name == "font-style" || p_name == "font-stretch") {
		return CAT_FAMILY;
	}
	if (p_name == "font-size") {
		return CAT_SIZE;
	}
	if (p_name == "-godot-stylebox" || p_name == "background-color" || p_name == "border-style" || p_name == "border-width" || p_name == "border-color" || p_name == "border-radius" || p_name == "padding" || p_name == "box-shadow") {
		return CAT_BOX;
	}
	if (p_name.begins_with("--godot-")) {
		return CAT_EXTRA;
	}
	return CAT_NONE;
}

// What the stand-in element has when no rule says: the value a declaration can be left out at. "" when it depends on something else.
String _initial(const String &p_name) {
	static const char *const table[][2] = {
		{ "-godot-stylebox", "none" },
		{ "background-color", "transparent" },
		{ "border-style", "none" },
		{ "border-width", "0" },
		{ "border-radius", "0" },
		{ "padding", "0" },
		{ "box-shadow", "none" },
		{ "font-weight", "400" },
		{ "font-style", "normal" },
		{ "font-stretch", "100%" },
		{ "--godot-corner-detail", "8" },
		{ "--godot-anti-aliasing", "true" },
		{ "--godot-anti-aliasing-size", "1" },
		{ "--godot-draw-center", "true" },
		{ "--godot-border-blend", "false" },
		{ "--godot-skew", "0 0" },
		{ "--godot-expand-margin", "0" },
	};
	for (const auto &row : table) {
		if (p_name == row[0]) {
			return row[1];
		}
	}
	return String();
}

// The order a rule lists its declarations in.
int _decl_order(const String &p_name) {
	static const char *const order[] = {
		"color", "font-family", "font-weight", "font-style", "font-stretch", "font-size",
		"-godot-stylebox", "background-color", "border", "border-style", "border-width", "border-color", "border-radius", "padding", "box-shadow",
		"--godot-corner-detail", "--godot-anti-aliasing", "--godot-anti-aliasing-size", "--godot-draw-center", "--godot-border-blend", "--godot-skew", "--godot-expand-margin"
	};
	for (int i = 0; i < (int)(sizeof(order) / sizeof(order[0])); i++) {
		if (p_name == order[i]) {
			return i;
		}
	}
	return 1000;
}

int _pop(uint32_t p_value) {
	int n = 0;
	while (p_value) {
		n += p_value & 1;
		p_value >>= 1;
	}
	return n;
}

String _state_selector(uint32_t p_states) {
	String s;
	if (p_states & THEME_STATE_HOVER) {
		s += ":hover";
	}
	if (p_states & THEME_STATE_PRESSED) {
		s += ":active";
	}
	if (p_states & THEME_STATE_DISABLED) {
		s += ":disabled";
	}
	if (p_states & THEME_STATE_FOCUS) {
		s += ":focus";
	}
	if (p_states & THEME_STATE_SELECTED) {
		s += ":-godot-selected";
	}
	if (p_states & THEME_STATE_READONLY) {
		s += ":read-only";
	}
	if (p_states & THEME_STATE_MIRRORED) {
		s += ":dir(rtl)";
	}
	return s;
}

struct Decl {
	String name;
	String value;
};

struct RuleOut {
	int target = 0; // Index in the family's targets: 0 is the type, the others its variations.
	String selector;
	uint32_t states = 0; // A state rule's set; an [item] rule's is the item's own (the stand-in element it is read from).
	bool is_explicit = false;
	String item;
	Vector<Decl> decls;
	Vector<String> comments;
	int c = 0; // Specificity above the type selector.
};

bool _rule_less(const RuleOut &p_a, const RuleOut &p_b) {
	if (p_a.target != p_b.target) {
		return p_a.target < p_b.target;
	}
	if (p_a.is_explicit != p_b.is_explicit) {
		return !p_a.is_explicit;
	}
	if (p_a.is_explicit) {
		return p_a.item < p_b.item;
	}
	const int pa = _pop(p_a.states);
	const int pb = _pop(p_b.states);
	if (pa != pb) {
		return pa < pb;
	}
	return p_a.states < p_b.states;
}

struct Item {
	Theme::DataType kind = Theme::DATA_TYPE_COLOR;
	String type; // The theme type the item is stored under.
	String name;
	Variant value;
	enum Route {
		ROUTE_RULE, // In a rule of the type's selector.
		ROUTE_VAR, // As a custom property in :root (--Type-item).
		ROUTE_SKIP, // Nothing to write.
	} route = ROUTE_RULE;
	ThemeItemInfo info;
	String skip_why;
	String note; // Done differently from the plain mapping.
	bool bad = false; // Did not read back equal.
	String bad_why;
	int family = -1;
	int target = -1;
};

struct Target {
	String theme_type;
	String klass; // "" for the type itself.
	bool selectable = true;
	Vector<int> items;
};

struct Family {
	String base; // The theme type the selector names (a Control class or a type of the default theme).
	bool selectable = true;
	Vector<Target> targets;
	int tier = 0;
	Vector<String> comments;
	HashMap<String, ThemeItemInfo> infos;
};

struct BoxPlan {
	bool done = false;
	bool ok = false;
	String why;
	Vector<Decl> decls;
};

struct Face {
	String family;
	String url;
	uint64_t id = 0;
};

// Properties of a resource that the plain mapping does not carry must be at their defaults for it to be used.
bool _only_handled_differ(const Object *p_object, const Object *p_default, const HashSet<String> &p_handled, String &r_why) {
	List<PropertyInfo> properties;
	p_object->get_property_list(&properties);
	for (const PropertyInfo &pi : properties) {
		if (!(pi.usage & PROPERTY_USAGE_STORAGE) || p_handled.has(pi.name) || pi.name == "resource_local_to_scene" || pi.name == "resource_path" || pi.name == "resource_scene_unique_id" || pi.name.begins_with("metadata/")) {
			continue;
		}
		const Variant a = p_object->get(pi.name);
		const Variant b = p_default->get(pi.name);
		String why;
		if (!_variant_equal(a, b, 0, why)) {
			r_why = vformat("'%s' is not at its default", pi.name);
			return false;
		}
	}
	return true;
}

class Exporter {
public:
	Ref<Theme> theme;
	String css_path;
	String css_dir;
	String assets_name;
	String assets_dir;
	ThemeToStylesheet::Options options;
	ThemeToStylesheet::Result result;

	Vector<Item> items;
	Vector<Family> families;
	HashMap<String, int> type_family; // Every theme type (and variation) to its family.
	HashMap<uint64_t, String> resource_urls;
	HashMap<String, uint64_t> asset_names;
	HashMap<uint64_t, Ref<Resource>> saved_assets; // What was saved for a resource, read back from its file and held (see resource_url)
	Vector<Face> faces;
	HashSet<String> face_names;
	HashMap<int, BoxPlan> box_plans;
	HashMap<String, String> colour_vars; // literal -> variable name
	Vector<String> colour_var_order;
	Vector<String> global_comments;
	// The default font, size and scale.
	Vector<Decl> root_decls;
	HashSet<String> variation_names;
	int current_round = 0;

	// ---- Resources ----

	static bool is_file(const Ref<Resource> &p_res) {
		return p_res.is_valid() && !p_res->is_built_in() && !p_res->get_path().is_empty();
	}

	String relative_to_sheet(const String &p_path) const {
		if (p_path.begins_with(css_dir + "/")) {
			return p_path.substr(css_dir.length() + 1);
		}
		return p_path;
	}

	// url("...") of a resource: its own file, or a file saved beside the sheet for it.
	String resource_url(const Ref<Resource> &p_res, const String &p_hint, const String &p_extension_hint, String &r_error) {
		const uint64_t id = p_res->get_instance_id();
		if (const String *found = resource_urls.getptr(id)) {
			return *found;
		}
		String url;
		if (is_file(p_res)) {
			url = relative_to_sheet(p_res->get_path());
		} else {
			String extension = p_extension_hint;
			if (extension.is_empty()) {
				extension = (Object::cast_to<Texture2D>(p_res.ptr()) || Object::cast_to<AudioStream>(p_res.ptr()) || Object::cast_to<FontFile>(p_res.ptr())) ? "res" : "tres";
			}
			String stem = _sanitise_file(p_hint);
			String file = stem + "." + extension;
			int n = 2;
			while (asset_names.has(file.to_lower())) {
				file = stem + "_" + itos(n++) + "." + extension;
			}
			asset_names[file.to_lower()] = id;
			const String full = assets_dir.path_join(file);
			DirAccess::make_dir_recursive_absolute(assets_dir);
			// A font variation of a font file would embed the whole file, once for each variation (a dozen of them in the editor's own
			// theme, two seconds each): the file is saved once and the variation, copied, refers to it.
			Ref<Resource> to_save = p_res;
			if (const FontVariation *variation = Object::cast_to<FontVariation>(p_res.ptr())) {
				Ref<Font> base = variation->get_base_font();
				if (Object::cast_to<FontFile>(base.ptr()) && !is_file(base)) {
					(void)resource_url(base, p_hint + "-base", String(), r_error); // For its side effect: it saves the file and records it in saved_assets.
					if (!r_error.is_empty()) {
						return String();
					}
					if (const Ref<Resource> *saved = saved_assets.getptr(base->get_instance_id())) {
						Ref<FontVariation> copy = p_res->duplicate();
						copy->set_base_font(*saved);
						to_save = copy;
					}
				}
			}
			const Error err = ResourceSaver::save(to_save, full);
			if (err != OK) {
				r_error = vformat("could not save %s (error %d)", full, (int)err);
				return String();
			}
			// A copy loaded earlier from this path must not stand in for the file just written. It is kept for the whole conversion: a
			// resource nobody holds leaves the cache, and the importer would read the file again on each of its rounds (a theme of 1,200
			// icons spent three minutes in that).
			Ref<Resource> loaded = ResourceLoader::load(full, "", ResourceLoader::CACHE_MODE_REPLACE);
			saved_assets[id] = loaded;
			result.files.push_back(full);
			url = assets_name + "/" + file;
		}
		url = "url(" + _quote(url) + ")";
		resource_urls[id] = url;
		return url;
	}

	// ---- Fonts ----

	static bool is_generic_family(const String &p_name) {
		return p_name == "serif" || p_name == "sans-serif" || p_name == "monospace" || p_name == "cursive" || p_name == "fantasy";
	}

	bool plain_system_font(const SystemFont *p_font) const {
		Ref<SystemFont> defaults;
		defaults.instantiate();
		HashSet<String> handled;
		handled.insert("font_names");
		handled.insert("font_italic");
		handled.insert("font_weight");
		handled.insert("font_stretch");
		String why;
		return _only_handled_differ(p_font, defaults.ptr(), handled, why);
	}

	String face_family(const Ref<Font> &p_font, const String &p_hint, String &r_error) {
		for (const Face &f : faces) {
			if (f.id == (uint64_t)p_font->get_instance_id()) {
				return f.family;
			}
		}
		String base = is_file(p_font) ? p_font->get_path().get_file().get_basename() : p_hint;
		base = _sanitise_file(base);
		if (base.is_empty()) {
			base = "Font";
		}
		String family = base;
		int n = 2;
		while (face_names.has(family.to_lower())) {
			family = base + "-" + itos(n++);
		}
		face_names.insert(family.to_lower());
		Face face;
		face.family = family;
		face.id = p_font->get_instance_id();
		face.url = resource_url(p_font, p_hint, String(), r_error);
		faces.push_back(face);
		return family;
	}

	// font-family and the rest, written so the importer builds the font again. A SystemFont with only a name, weight, slant and
	// stretch is plain CSS; anything else is an @font-face for a file.
	bool font_decls(const Ref<Font> &p_font, const String &p_hint, Vector<Decl> &r_decls, String &r_note, String &r_error) {
		const SystemFont *sys = Object::cast_to<SystemFont>(p_font.ptr());
		String family;
		int weight = 400;
		bool italic = false;
		int stretch = 100;
		if (sys && plain_system_font(sys) && sys->get_font_names().size() > 0) {
			for (const String &n : sys->get_font_names()) {
				family += (family.is_empty() ? "" : ", ") + (is_generic_family(n) ? n : _quote(n));
			}
			weight = sys->get_font_weight();
			italic = sys->get_font_italic();
			stretch = sys->get_font_stretch();
		} else {
			String face = face_family(p_font, p_hint, r_error);
			if (!r_error.is_empty()) {
				return false;
			}
			family = _quote(face);
			r_note = "saved as a file and named by an @font-face rule";
		}
		r_decls.push_back({ "font-family", family });
		r_decls.push_back({ "font-weight", itos(weight) });
		r_decls.push_back({ "font-style", italic ? "italic" : "normal" });
		r_decls.push_back({ "font-stretch", itos(stretch) + "%" });
		return true;
	}

	// ---- StyleBoxes ----

	bool plan_flat(const StyleBoxFlat *p_flat, BoxPlan &r_plan) {
		Ref<StyleBoxFlat> defaults;
		defaults.instantiate();
		HashSet<String> handled;
		for (const char *n : { "bg_color", "draw_center", "skew", "border_width_left", "border_width_top", "border_width_right", "border_width_bottom", "border_color", "border_blend", "corner_radius_top_left", "corner_radius_top_right", "corner_radius_bottom_right", "corner_radius_bottom_left", "corner_detail", "expand_margin_left", "expand_margin_top", "expand_margin_right", "expand_margin_bottom", "shadow_color", "shadow_size", "shadow_offset", "anti_aliasing", "anti_aliasing_size", "content_margin_left", "content_margin_top", "content_margin_right", "content_margin_bottom" }) {
			handled.insert(n);
		}
		String why;
		if (!_only_handled_differ(p_flat, defaults.ptr(), handled, why)) {
			r_plan.why = why + ", which no CSS property sets";
			return false;
		}
		static const Side sides[4] = { SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM, SIDE_LEFT };
		static const Corner corners[4] = { CORNER_TOP_LEFT, CORNER_TOP_RIGHT, CORNER_BOTTOM_RIGHT, CORNER_BOTTOM_LEFT };
		int border[4] = {};
		String border_text[4];
		String padding_text[4];
		String radius_text[4];
		String expand_text[4];
		bool any_border = false;
		for (int i = 0; i < 4; i++) {
			border[i] = p_flat->get_border_width(sides[i]);
			any_border = any_border || border[i] > 0;
			border_text[i] = _px(border[i]);
			const float padding = p_flat->get_margin(sides[i]) - border[i];
			if (padding < -0.0001f) {
				r_plan.why = vformat("the content margin of one side (%s) is smaller than its border width (%d), and padding cannot be negative", _num(p_flat->get_margin(sides[i])), border[i]);
				return false;
			}
			padding_text[i] = _px(MAX(0.0f, padding));
			radius_text[i] = _px(p_flat->get_corner_radius(corners[i]));
			expand_text[i] = _num(p_flat->get_expand_margin(sides[i]));
		}
		const bool has_shadow = p_flat->get_shadow_size() != 0 || p_flat->get_shadow_offset() != Vector2() || !p_flat->get_shadow_color().is_equal_approx(Color(0, 0, 0, 0.6));
		if (p_flat->get_bg_color().a <= 0.0f && !any_border && !has_shadow) {
			r_plan.why = "it has no background, border or shadow, which a style sheet reads as a StyleBoxEmpty";
			return false;
		}
		const Color bg = p_flat->get_bg_color();
		r_plan.decls.push_back({ "-godot-stylebox", "none" });
		r_plan.decls.push_back({ "background-color", bg == Color(0, 0, 0, 0) ? String("transparent") : _color_ref(bg, "bg") });
		r_plan.decls.push_back({ "border-style", any_border ? "solid" : "none" });
		r_plan.decls.push_back({ "border-width", _box4(border_text[0], border_text[1], border_text[2], border_text[3]) });
		r_plan.decls.push_back({ "border-color", _color_ref(p_flat->get_border_color(), "border") });
		r_plan.decls.push_back({ "border-radius", _box4(radius_text[0], radius_text[1], radius_text[2], radius_text[3]) });
		r_plan.decls.push_back({ "padding", _box4(padding_text[0], padding_text[1], padding_text[2], padding_text[3]) });
		if (has_shadow) {
			const Vector2 offset = p_flat->get_shadow_offset();
			r_plan.decls.push_back({ "box-shadow", _px(offset.x) + " " + _px(offset.y) + " " + _px(p_flat->get_shadow_size()) + " " + _color_ref(p_flat->get_shadow_color(), "shadow") });
		} else {
			r_plan.decls.push_back({ "box-shadow", "none" });
		}
		r_plan.decls.push_back({ "--godot-corner-detail", itos(p_flat->get_corner_detail()) });
		r_plan.decls.push_back({ "--godot-anti-aliasing", p_flat->is_anti_aliased() ? "true" : "false" });
		r_plan.decls.push_back({ "--godot-anti-aliasing-size", _num(p_flat->get_aa_size()) });
		r_plan.decls.push_back({ "--godot-draw-center", p_flat->is_draw_center_enabled() ? "true" : "false" });
		r_plan.decls.push_back({ "--godot-border-blend", p_flat->get_border_blend() ? "true" : "false" });
		r_plan.decls.push_back({ "--godot-skew", _num(p_flat->get_skew().x) + " " + _num(p_flat->get_skew().y) });
		r_plan.decls.push_back({ "--godot-expand-margin", _box4(expand_text[0], expand_text[1], expand_text[2], expand_text[3]) });
		return true;
	}

	bool plan_empty(const StyleBoxEmpty *p_empty, BoxPlan &r_plan) {
		static const Side sides[4] = { SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM, SIDE_LEFT };
		String padding[4];
		for (int i = 0; i < 4; i++) {
			padding[i] = _px(MAX(0.0f, p_empty->get_margin(sides[i])));
		}
		r_plan.decls.push_back({ "-godot-stylebox", "none" });
		r_plan.decls.push_back({ "background-color", "transparent" });
		r_plan.decls.push_back({ "border-style", "none" });
		r_plan.decls.push_back({ "padding", _box4(padding[0], padding[1], padding[2], padding[3]) });
		r_plan.decls.push_back({ "box-shadow", "none" });
		return true;
	}

	bool plan_line(const StyleBoxLine *p_line, const Item &p_item, BoxPlan &r_plan) {
		Ref<StyleBoxLine> defaults;
		defaults.instantiate();
		const bool vertical_type = p_item.type == "VSeparator";
		if (p_item.name != "separator" || (p_item.type != "HSeparator" && p_item.type != "VSeparator") || p_line->is_vertical() != vertical_type) {
			r_plan.why = "a StyleBoxLine is only read from a separator's own line, with the direction of its type";
			return false;
		}
		HashSet<String> handled;
		for (const char *n : { "color", "thickness", "vertical" }) {
			handled.insert(n);
		}
		String why;
		if (!_only_handled_differ(p_line, defaults.ptr(), handled, why) || p_line->get_thickness() <= 0) {
			r_plan.why = why.is_empty() ? String("its thickness is not positive") : why + ", which no CSS property sets";
			return false;
		}
		r_plan.decls.push_back({ "-godot-stylebox", "none" });
		r_plan.decls.push_back({ "border-style", "solid" });
		r_plan.decls.push_back({ "border-width", _px(p_line->get_thickness()) });
		r_plan.decls.push_back({ "border-color", _color_ref(p_line->get_color(), "border") });
		return true;
	}

	const BoxPlan &box_plan(int p_item) {
		BoxPlan &plan = box_plans[p_item];
		if (plan.done) {
			return plan;
		}
		plan.done = true;
		const Item &it = items[p_item];
		const Ref<StyleBox> box = it.value;
		if (const StyleBoxFlat *flat = Object::cast_to<StyleBoxFlat>(box.ptr())) {
			plan.ok = plan_flat(flat, plan);
		} else if (const StyleBoxEmpty *empty = Object::cast_to<StyleBoxEmpty>(box.ptr())) {
			plan.ok = plan_empty(empty, plan);
		} else if (const StyleBoxLine *line = Object::cast_to<StyleBoxLine>(box.ptr())) {
			plan.ok = plan_line(line, it, plan);
		} else {
			plan.why = vformat("a %s has no CSS properties", box->get_class());
		}
		if (!plan.ok) {
			plan.decls.clear();
		}
		return plan;
	}

	// ---- The declarations of one item ----

	String item_hint(const Item &p_item) const {
		return p_item.type + "-" + p_item.name;
	}

	// The declarations that carry an item in a rule (colour, font, font size, StyleBox). False with r_error when a file could not be written.
	bool item_decls(int p_index, bool p_box_as_resource, Vector<Decl> &r_decls, String &r_error) {
		Item &it = items.write[p_index];
		switch (it.kind) {
			case Theme::DATA_TYPE_COLOR:
				r_decls.push_back({ "color", _color_ref((Color)it.value, role_of_colour_item(it.name)) });
				return true;
			case Theme::DATA_TYPE_FONT_SIZE:
				r_decls.push_back({ "font-size", _px((int)it.value) });
				return true;
			case Theme::DATA_TYPE_FONT: {
				String note;
				if (!font_decls(it.value, item_hint(it), r_decls, note, r_error)) {
					return false;
				}
				if (!note.is_empty()) {
					it.note = note;
				}
				return true;
			}
			case Theme::DATA_TYPE_STYLEBOX: {
				const BoxPlan &plan = box_plan(p_index);
				if (plan.ok && !p_box_as_resource) {
					r_decls = plan.decls;
					return true;
				}
				const Ref<Resource> res = it.value;
				const String url = resource_url(res, item_hint(it), String(), r_error);
				if (url.is_empty()) {
					return false;
				}
				r_decls.push_back({ "-godot-stylebox", url });
				it.note = plan.ok ? String("saved as a resource file to be sure it reads back the same") : "saved as a resource file: " + plan.why;
				return true;
			}
			default:
				return false;
		}
	}

	// ---- Collecting ----

	static String dashed(const String &p_name) {
		return p_name.replace("_", "-");
	}

	bool var_route_ok(const String &p_type, const String &p_name, bool p_variation, String &r_why) const {
		if (!_is_ident(p_type) || p_type.contains("-")) {
			r_why = "the type name is not a plain identifier (letters, digits and underscores), so no custom property can name it";
			return false;
		}
		if (!p_variation && !is_ascii_upper_case(p_type[0])) {
			r_why = "a type the default theme does not have must start with a capital letter for a style sheet to reach it";
			return false;
		}
		if (!_is_ident(p_name) || p_name.contains("-")) {
			r_why = "the item name is not a plain identifier, so no custom property can name it";
			return false;
		}
		return true;
	}

	int family_for(const String &p_base) {
		if (const int *found = type_family.getptr("base:" + p_base)) {
			return *found;
		}
		Family f;
		f.base = p_base;
		const String canonical = ThemeStylesheet::canonical_type(p_base);
		f.selectable = canonical == p_base && theme->get_type_variation_base(p_base) == StringName();
		Target t;
		t.theme_type = p_base;
		t.selectable = f.selectable;
		f.targets.push_back(t);
		if (f.selectable) {
			for (const ThemeItemInfo &info : ThemeStylesheet::get_items(p_base)) {
				f.infos[info.name + "/" + itos(info.data_type)] = info;
			}
		}
		families.push_back(f);
		type_family["base:" + p_base] = families.size() - 1;
		type_family[p_base] = families.size() - 1;
		return families.size() - 1;
	}

	void collect() {
		List<StringName> type_list;
		theme->get_type_list(&type_list);
		LocalVector<String> types;
		for (const StringName &t : type_list) {
			types.push_back(t);
		}
		types.sort();

		// Families first, so a variation finds its base.
		for (const String &t : types) {
			const StringName base = theme->get_type_variation_base(t);
			if (base == StringName()) {
				family_for(t);
			}
		}
		for (const String &t : types) {
			const StringName base = theme->get_type_variation_base(t);
			if (base == StringName()) {
				continue;
			}
			const int fi = family_for(base);
			Family &f = families.write[fi];
			Target target;
			target.theme_type = t;
			target.klass = t;
			target.selectable = f.selectable && _is_ident(t) && !String(t).contains("-");
			f.targets.push_back(target);
			type_family[t] = fi;
			variation_names.insert(t);
			if (theme->get_type_variation_base(base) != StringName()) {
				global_comments.push_back(vformat("%s is a variation of %s, which is itself a variation: a style sheet names one class beside a type, so only items written as variables are kept.", t, base));
			}
		}

		// Items.
		for (const String &t : types) {
			const int fi = type_family[t];
			Family &f = families.write[fi];
			int ti = 0;
			for (int i = 0; i < f.targets.size(); i++) {
				if (f.targets[i].theme_type == t) {
					ti = i;
				}
			}
			for (int dt = 0; dt < Theme::DATA_TYPE_MAX; dt++) {
				const Theme::DataType kind = (Theme::DataType)dt;
				List<StringName> names;
				theme->get_theme_item_list(kind, t, &names);
				LocalVector<String> sorted;
				for (const StringName &n : names) {
					sorted.push_back(n);
				}
				sorted.sort();
				for (const String &name : sorted) {
					Item it;
					it.kind = kind;
					it.type = t;
					it.name = name;
					it.family = fi;
					it.target = ti;
					if (!_raw_item(theme, kind, name, t, it.value)) {
						// An empty item answers as if there were none (the default theme has many empty fonts), so there is nothing to keep.
						const String text = String("an empty (null) ") + _kind_name(kind) + " item, the same as having none, so it is left out";
						result.notes.push_back({ t, name, text });
						f.comments.push_back(name + ": " + text + ".");
						continue;
					}
					result.item_count++;
					if (kind == Theme::DATA_TYPE_FONT_SIZE && (int)it.value < 0) {
						it.route = Item::ROUTE_SKIP;
						it.skip_why = "a negative font size";
					} else if (kind == Theme::DATA_TYPE_COLOR && !_colour_range_ok((Color)it.value)) {
						it.route = Item::ROUTE_SKIP;
						it.skip_why = "a colour with a negative channel, or an alpha outside 0 to 1, which CSS cannot hold";
					}
					Theme::DataType known_kind;
					const bool target_ok = f.selectable && f.targets[ti].selectable;
					const bool known = target_ok && ThemeStylesheet::get_item_kind(f.base, name, known_kind) && known_kind == kind;
					if (known) {
						it.info = ThemeStylesheet::describe_item(kind, name);
						if (const ThemeItemInfo *info = f.infos.getptr(name + "/" + itos(kind))) {
							it.info = *info;
						}
					} else if (it.route != Item::ROUTE_SKIP) {
						String why;
						if (var_route_ok(t, name, ti > 0 && target_ok, why)) {
							it.route = Item::ROUTE_VAR;
						} else {
							it.route = Item::ROUTE_SKIP;
							it.skip_why = why;
						}
					}
					if (it.route == Item::ROUTE_SKIP) {
						result.unsupported.push_back({ t, name, it.skip_why });
					}
					items.push_back(it);
					f.targets.write[ti].items.push_back(items.size() - 1);
				}
			}
		}
	}

	// A channel above 1 (HDR) is written as color(srgb ...) and read back as it is by the Theme sheet; a negative one and an alpha outside
	// 0 to 1 are not colours CSS has.
	static bool _colour_range_ok(const Color &p_c) {
		return p_c.r >= 0 && p_c.g >= 0 && p_c.b >= 0 && p_c.a >= 0 && p_c.a <= 1;
	}

	// ---- Variables ----

	void count_colours(const String &p_text, HashMap<String, int> &r_counts, HashMap<String, HashMap<String, int>> &r_roles) const {
		int from = 0;
		while (true) {
			const int a = p_text.find_char(1, from);
			if (a < 0) {
				break;
			}
			const int b = p_text.find_char(2, a);
			if (b < 0) {
				break;
			}
			const String inner = p_text.substr(a + 1, b - a - 1);
			const int sep = inner.find_char(3);
			const String role = inner.left(sep);
			const String literal = inner.substr(sep + 1);
			r_counts[literal]++;
			r_roles[literal][role]++;
			from = b + 1;
		}
	}

	static String role_of_colour_item(const String &p_name) {
		String role = p_name;
		if (role.ends_with("_color")) {
			role = role.left(role.length() - 6);
		}
		if (role == "font") {
			role = "text";
		} else if (role.begins_with("font_")) {
			role = "text_" + role.substr(5);
		}
		role = dashed(role).to_lower();
		return role.is_empty() ? String("color") : role;
	}

	void choose_variables() {
		HashMap<String, int> counts;
		HashMap<String, HashMap<String, int>> roles;
		for (int i = 0; i < items.size(); i++) {
			const Item &it = items[i];
			if (it.route != Item::ROUTE_RULE) {
				continue;
			}
			String text;
			if (it.kind == Theme::DATA_TYPE_COLOR) {
				text = _color_ref((Color)it.value, role_of_colour_item(it.name));
			} else if (it.kind == Theme::DATA_TYPE_STYLEBOX) {
				const BoxPlan &plan = box_plan(i);
				for (const Decl &d : plan.decls) {
					text += d.value;
				}
			}
			count_colours(text, counts, roles);
		}
		if (!options.pull_variables) {
			return;
		}
		// Most used first; a name from the role the colour mostly plays.
		Vector<String> literals;
		for (const KeyValue<String, int> &E : counts) {
			if (E.value >= 3 && E.key != "transparent") {
				literals.push_back(E.key);
			}
		}
		for (int i = 1; i < literals.size(); i++) {
			const String key = literals[i];
			int j = i - 1;
			while (j >= 0 && (counts[literals[j]] < counts[key] || (counts[literals[j]] == counts[key] && literals[j] > key))) {
				literals.write[j + 1] = literals[j];
				j--;
			}
			literals.write[j + 1] = key;
		}
		HashSet<String> taken;
		for (const String &literal : literals) {
			String best_role = "color";
			int best = -1;
			for (const KeyValue<String, int> &R : roles[literal]) {
				if (R.value > best || (R.value == best && R.key < best_role)) {
					best = R.value;
					best_role = R.key;
				}
			}
			String name = best_role;
			// A variable named like a type variation would be read as an item of it (--danger-bg).
			const String prefix = name.get_slicec('-', 0);
			if (variation_names.has(prefix) || ThemeStylesheet::canonical_type(prefix) == prefix) {
				name = "c-" + name;
			}
			String candidate = name;
			int n = 2;
			while (taken.has(candidate)) {
				candidate = name + "-" + itos(n++);
			}
			taken.insert(candidate);
			colour_vars[literal] = candidate;
			colour_var_order.push_back(literal);
		}
	}

	String finalise(const String &p_text) const {
		if (p_text.find_char(1) < 0) {
			return p_text;
		}
		String out;
		int from = 0;
		while (true) {
			const int a = p_text.find_char(1, from);
			if (a < 0) {
				out += p_text.substr(from);
				break;
			}
			const int b = p_text.find_char(2, a);
			out += p_text.substr(from, a - from);
			const String inner = p_text.substr(a + 1, b - a - 1);
			const String literal = inner.substr(inner.find_char(3) + 1);
			const String *var = colour_vars.getptr(literal);
			out += var ? "var(--" + *var + ")" : literal;
			from = b + 1;
		}
		return out;
	}

	// ---- Rules ----

	String selector_prefix(const Family &p_family, int p_target) const {
		const Target &t = p_family.targets[p_target];
		return t.klass.is_empty() ? p_family.base : p_family.base + "." + t.klass;
	}

	RuleOut &plain_rule(const Family &p_family, Vector<RuleOut> &r_rules, int p_target, uint32_t p_states) const {
		for (int i = 0; i < r_rules.size(); i++) {
			if (r_rules[i].target == p_target && !r_rules[i].is_explicit && r_rules[i].states == p_states) {
				return r_rules.write[i];
			}
		}
		RuleOut rule;
		rule.target = p_target;
		rule.states = p_states;
		rule.selector = selector_prefix(p_family, p_target) + _state_selector(p_states);
		rule.c = (p_target > 0 ? 1 : 0) + _pop(p_states);
		r_rules.push_back(rule);
		return r_rules.write[r_rules.size() - 1];
	}

	RuleOut &item_rule(const Family &p_family, Vector<RuleOut> &r_rules, int p_target, const Item &p_item) const {
		RuleOut rule;
		rule.target = p_target;
		rule.states = p_item.info.states;
		rule.is_explicit = true;
		rule.item = p_item.name;
		rule.selector = selector_prefix(p_family, p_target) + "[item=" + _quote(p_item.name) + "]";
		rule.c = (p_target > 0 ? 1 : 0) + 1;
		r_rules.push_back(rule);
		return r_rules.write[r_rules.size() - 1];
	}

	static bool has_decl(const RuleOut &p_rule, const String &p_name, String *r_value = nullptr) {
		for (const Decl &d : p_rule.decls) {
			if (d.name == p_name) {
				if (r_value) {
					*r_value = d.value;
				}
				return true;
			}
		}
		return false;
	}

	static bool rule_applies(const RuleOut &p_rule, const RuleOut &p_probe) {
		if (p_rule.target != p_probe.target && p_rule.target != 0) {
			return false;
		}
		if (p_rule.is_explicit) {
			return p_probe.is_explicit && p_rule.item == p_probe.item;
		}
		return (p_rule.states & ~p_probe.states) == 0;
	}

	static bool rank_less(const RuleOut &p_a, int p_ia, const RuleOut &p_b, int p_ib) {
		return p_a.c < p_b.c || (p_a.c == p_b.c && p_ia < p_ib);
	}

	// What the stand-in element of rule i has for a property from the rules below it.
	String effective_before(const Vector<RuleOut> &p_rules, int p_i, const String &p_name) const {
		int best = -1;
		for (int j = 0; j < p_rules.size(); j++) {
			if (j == p_i || !rule_applies(p_rules[j], p_rules[p_i]) || !rank_less(p_rules[j], j, p_rules[p_i], p_i) || !has_decl(p_rules[j], p_name)) {
				continue;
			}
			if (best < 0 || rank_less(p_rules[best], best, p_rules[j], j)) {
				best = j;
			}
		}
		if (best < 0) {
			return _initial(p_name);
		}
		String value;
		has_decl(p_rules[best], p_name, &value);
		return value;
	}

	// Would the importer still find a declaration of the property's kind for the item, in a rule of its own type, without this one?
	bool category_remains(const Vector<RuleOut> &p_rules, int p_i, const String &p_name) const {
		const DeclCat cat = _decl_cat(p_name);
		if (cat == CAT_NONE || cat == CAT_EXTRA) {
			return true;
		}
		for (int j = 0; j < p_rules.size(); j++) {
			const RuleOut &r = p_rules[j];
			if (r.target != p_rules[p_i].target || r.is_explicit != p_rules[p_i].is_explicit || !rule_applies(r, p_rules[p_i])) {
				continue;
			}
			for (const Decl &d : r.decls) {
				if (!(j == p_i && d.name == p_name) && _decl_cat(d.name) == cat) {
					return true;
				}
			}
		}
		return false;
	}

	void apply_delta(Vector<RuleOut> &r_rules) const {
		for (int i = 0; i < r_rules.size(); i++) {
			Vector<Decl> decls = r_rules[i].decls;
			for (int k = 0; k < decls.size(); k++) {
				const String name = decls[k].name;
				if (_decl_cat(name) == CAT_NONE) {
					continue;
				}
				const String before = effective_before(r_rules, i, name);
				if (before.is_empty() || before != decls[k].value || !category_remains(r_rules, i, name)) {
					continue;
				}
				// Left out: the stand-in element has this value without it.
				Vector<Decl> &live = r_rules.write[i].decls;
				for (int m = 0; m < live.size(); m++) {
					if (live[m].name == name) {
						live.remove_at(m);
						break;
					}
				}
			}
		}
	}

	// The rules of one family in a tier: 0 the state rules with what the cascade gives left out, 1 the same in full, 2 one
	// Type[item="name"] rule per item, 3 the same with every StyleBox a resource file.
	bool build_family(Family &p_family, int p_tier, Vector<RuleOut> &r_rules, String &r_error) {
		r_rules.clear();
		for (int ti = 0; ti < p_family.targets.size(); ti++) {
			const Target &t = p_family.targets[ti];
			if (!t.selectable) {
				continue;
			}
			HashSet<String> claimed;
			for (int ii : t.items) {
				Item &it = items.write[ii];
				it.note = String();
				if (it.route != Item::ROUTE_RULE) {
					continue;
				}
				switch (it.kind) {
					case Theme::DATA_TYPE_CONSTANT:
						plain_rule(p_family, r_rules, ti, 0).decls.push_back({ "--" + dashed(it.name), itos((int)it.value) });
						break;
					case Theme::DATA_TYPE_ICON:
					case Theme::DATA_TYPE_SOUND: {
						const Ref<Resource> res = it.value;
						const String url = resource_url(res, item_hint(it), String(), r_error);
						if (url.is_empty()) {
							return false;
						}
						plain_rule(p_family, r_rules, ti, 0).decls.push_back({ "--" + dashed(it.name), url });
					} break;
					default: {
						Vector<Decl> decls;
						if (!item_decls(ii, p_tier >= 3, decls, r_error)) {
							return false;
						}
						const String claim = itos(it.kind) + "|" + itos(it.info.states);
						const bool friendly = p_tier <= 1 && it.info.primary && !claimed.has(claim);
						if (friendly) {
							claimed.insert(claim);
							RuleOut &rule = plain_rule(p_family, r_rules, ti, it.info.states);
							for (const Decl &d : decls) {
								rule.decls.push_back(d);
							}
							if (!it.note.is_empty()) {
								rule.comments.push_back(it.name + ": " + it.note + ".");
							}
						} else {
							RuleOut &rule = item_rule(p_family, r_rules, ti, it);
							rule.decls = decls;
							if (!it.note.is_empty()) {
								rule.comments.push_back(it.note + ".");
							}
						}
					} break;
				}
			}
			// A variation is only made by a rule that names its class.
			if (ti > 0) {
				bool any = false;
				for (const RuleOut &r : r_rules) {
					any = any || r.target == ti;
				}
				if (!any) {
					plain_rule(p_family, r_rules, ti, 0);
				}
			}
		}
		// Sort (a small list): the order is the cascade's.
		for (int i = 1; i < r_rules.size(); i++) {
			const RuleOut key = r_rules[i];
			int j = i - 1;
			while (j >= 0 && _rule_less(key, r_rules[j])) {
				r_rules.write[j + 1] = r_rules[j];
				j--;
			}
			r_rules.write[j + 1] = key;
		}
		if (p_tier != 1) {
			apply_delta(r_rules);
		}
		return true;
	}

	// ---- Text ----

	static void sort_decls(Vector<Decl> &r_decls) {
		for (int i = 1; i < r_decls.size(); i++) {
			const Decl key = r_decls[i];
			const int ko = _decl_order(key.name);
			int j = i - 1;
			while (j >= 0 && (_decl_order(r_decls[j].name) > ko || (_decl_order(r_decls[j].name) == ko && r_decls[j].name > key.name))) {
				r_decls.write[j + 1] = r_decls[j];
				j--;
			}
			r_decls.write[j + 1] = key;
		}
	}

	String rule_text(const RuleOut &p_rule) const {
		Vector<Decl> decls = p_rule.decls;
		// border-style, -width and -color kept together are one `border`.
		String style, width, color;
		if (has_decl(p_rule, "border-style", &style) && has_decl(p_rule, "border-width", &width) && has_decl(p_rule, "border-color", &color) && style == "solid" && !width.contains(" ")) {
			Vector<Decl> merged;
			for (const Decl &d : decls) {
				if (d.name != "border-style" && d.name != "border-width" && d.name != "border-color") {
					merged.push_back(d);
				}
			}
			merged.push_back({ "border", width + " solid " + color });
			decls = merged;
		}
		sort_decls(decls);
		String text;
		for (const String &c : p_rule.comments) {
			text += "/* " + c + " */\n";
		}
		if (decls.is_empty()) {
			return text + p_rule.selector + " {\n}\n";
		}
		text += p_rule.selector + " {\n";
		for (const Decl &d : decls) {
			text += "\t" + d.name + ": " + finalise(d.value) + ";\n";
		}
		return text + "}\n";
	}

	// The :root block's custom properties for items outside a rule.
	String var_item_value(const Item &p_item, String &r_error) {
		switch (p_item.kind) {
			case Theme::DATA_TYPE_COLOR:
				return _color_literal((Color)p_item.value);
			case Theme::DATA_TYPE_CONSTANT:
				return itos((int)p_item.value);
			case Theme::DATA_TYPE_FONT_SIZE:
				return _px((int)p_item.value);
			default: {
				const Ref<Resource> res = p_item.value;
				return resource_url(res, item_hint(p_item), String(), r_error);
			}
		}
	}

	String generate(const Vector<Vector<RuleOut>> &p_rules, String &r_error) {
		String css;
		css += "/*\n";
		if (!options.title.is_empty()) {
			css += " * " + options.title.replace("\n", "\n * ") + "\n";
		} else {
			css += " * A Godot Theme as a style sheet" + (theme->get_path().is_empty() ? String() : " (" + theme->get_path().get_file() + ")") + ".\n";
			css += " *\n";
			css += " * Set it as the theme's `stylesheet` (Theme.stylesheet) and it makes the same items back: a type selector is a theme\n";
			css += " * type, a class beside it a type variation, :hover :active :disabled :focus the states, [item=\"name\"] any single item,\n";
			css += " * and custom properties (--item inside a rule, --Type-item anywhere) the constants, icons and sounds. HtmlView reads\n";
			css += " * the same rules, so one file styles native Controls and an HTML page.\n";
		}
		css += " */\n";
		for (const String &c : global_comments) {
			css += "/* " + c + " */\n";
		}

		for (const Face &face : faces) {
			css += "\n@font-face {\n\tfont-family: " + _quote(face.family) + ";\n\tsrc: " + face.url + ";\n}\n";
		}

		// :root
		Vector<String> var_lines;
		for (const String &literal : colour_var_order) {
			var_lines.push_back("\t--" + colour_vars[literal] + ": " + literal + ";");
		}
		Vector<String> item_vars;
		for (const Item &it : items) {
			if (it.route != Item::ROUTE_VAR) {
				continue;
			}
			const String value = var_item_value(it, r_error);
			if (!r_error.is_empty()) {
				return String();
			}
			item_vars.push_back("\t--" + it.type + "-" + dashed(it.name) + ": " + value + ";");
		}
		Vector<String> root_lines;
		for (const Decl &d : root_decls) {
			root_lines.push_back("\t" + d.name + ": " + d.value + ";");
		}
		if (!var_lines.is_empty() || !item_vars.is_empty() || !root_lines.is_empty()) {
			css += "\n:root {\n";
			if (!var_lines.is_empty()) {
				css += "\t/* Colours the theme repeats. */\n";
				for (const String &l : var_lines) {
					css += l + "\n";
				}
			}
			if (!root_lines.is_empty()) {
				if (!var_lines.is_empty()) {
					css += "\n";
				}
				css += "\t/* The theme's default font, size and scale. */\n";
				for (const String &l : root_lines) {
					css += l + "\n";
				}
			}
			if (!item_vars.is_empty()) {
				if (!var_lines.is_empty() || !root_lines.is_empty()) {
					css += "\n";
				}
				css += "\t/* Items of types and names the default theme does not have: a custom property names them. */\n";
				for (const String &l : item_vars) {
					css += l + "\n";
				}
			}
			css += "}\n";
		}

		// The types, in name order (the families were made in it), each with its variations.
		for (int fi = 0; fi < families.size(); fi++) {
			const Family &f = families[fi];
			const Vector<RuleOut> &rules = p_rules[fi];
			if (rules.is_empty() && f.comments.is_empty()) {
				continue;
			}
			css += "\n/* ---- " + f.base + " ---- */\n";
			for (const String &c : f.comments) {
				css += "/* " + c + " */\n";
			}
			int last_target = -1;
			for (const RuleOut &r : rules) {
				if (r.target != last_target && r.target > 0) {
					css += "\n/* ---- " + f.base + "." + f.targets[r.target].klass + " ---- */\n";
				}
				last_target = r.target;
				css += rule_text(r);
			}
		}
		return css;
	}

	// ---- Reading back ----

	static String key_of(Theme::DataType p_kind, const String &p_type, const String &p_name) {
		return itos(p_kind) + "|" + p_type + "|" + p_name;
	}

	// Returns the families whose items did not come back, and fills each item's `bad`.
	void verify(const Theme::StylesheetResult &p_read, HashSet<int> &r_bad_families, Vector<ThemeToStylesheet::Note> &r_extra_notes) {
		HashMap<String, const Theme::StylesheetItem *> got;
		for (const Theme::StylesheetItem &s : p_read.items) {
			got[key_of(s.data_type, s.theme_type, s.name)] = &s;
		}
		HashSet<String> expected;
		for (Item &it : items) {
			it.bad = false;
			it.bad_why = String();
			if (it.route == Item::ROUTE_SKIP) {
				continue;
			}
			const String key = key_of(it.kind, it.type, it.name);
			expected.insert(key);
			const Theme::StylesheetItem *const *found = got.getptr(key);
			if (!found) {
				it.bad = true;
				it.bad_why = "it was not read back from the sheet";
			} else {
				String why;
				if (!ThemeToStylesheet::items_equal(it.kind, it.value, (*found)->value, why)) {
					it.bad = true;
					it.bad_why = "it reads back different: " + why;
				}
			}
			if (it.bad) {
				r_bad_families.insert(it.family);
				result.log.push_back(vformat("round %d tier %d: %s/%s %s", current_round, families[it.family].tier, it.type, it.name, it.bad_why));
			}
		}
		for (const Theme::StylesheetItem &s : p_read.items) {
			if (expected.has(key_of(s.data_type, s.theme_type, s.name))) {
				continue;
			}
			// An item the theme does not have, made by a cascade.
			const int *fi = type_family.getptr(String(s.theme_type));
			r_extra_notes.push_back({ s.theme_type, s.name, String("the sheet makes a ") + _kind_name(s.data_type) + " item the theme does not have (a state it inherits from a rule written for another)" });
			result.log.push_back(vformat("round %d: extra %s/%s", current_round, s.theme_type, s.name));
			if (fi) {
				r_bad_families.insert(*fi);
			}
		}
		// Variations.
		for (int fi = 0; fi < families.size(); fi++) {
			const Family &f = families[fi];
			for (int ti = 1; ti < f.targets.size(); ti++) {
				if (!f.targets[ti].selectable) {
					continue;
				}
				bool found = false;
				for (const Theme::StylesheetVariation &v : p_read.variations) {
					found = found || (v.name == StringName(f.targets[ti].theme_type) && v.base == StringName(f.base));
				}
				if (!found) {
					r_bad_families.insert(fi);
					r_extra_notes.push_back({ f.targets[ti].theme_type, String(), "the type variation was not read back from the sheet" });
				}
			}
		}
	}

	// ---- The whole thing ----

	void write_default_font() {
		if (theme->has_default_font()) {
			Vector<Decl> decls;
			String note, error;
			if (font_decls(theme->get_default_font(), "default_font", decls, note, error)) {
				for (const Decl &d : decls) {
					if (d.name == "font-family" || d.value != _initial(d.name)) {
						root_decls.push_back(d);
					}
				}
			} else {
				result.unsupported.push_back({ String(), "default_font", error });
			}
		}
		if (theme->has_default_font_size()) {
			root_decls.push_back({ "font-size", _px(theme->get_default_font_size()) });
		}
		if (theme->has_default_base_scale()) {
			root_decls.push_back({ "--godot-default-base-scale", _num(theme->get_default_base_scale()) });
		}
	}

	void run() {
		collect();
		write_default_font();
		choose_variables();

		Vector<Vector<RuleOut>> rules;
		rules.resize(families.size());
		String error;
		Vector<ThemeToStylesheet::Note> extras;
		String css;
		// Each round writes every family in its tier, reads the sheet back with the importer and moves the families that differ one
		// tier plainer.
		for (int round = 0; round < 6; round++) {
			current_round = round;
			for (int fi = 0; fi < families.size(); fi++) {
				if (!families[fi].selectable && families[fi].targets.size() <= 1 && families[fi].targets[0].items.is_empty()) {
					continue;
				}
				if (!build_family(families.write[fi], families[fi].tier, rules.write[fi], error)) {
					result.error = ERR_FILE_CANT_WRITE;
					result.unsupported.push_back({ families[fi].base, String(), error });
					return;
				}
			}
			css = generate(rules, error);
			if (!error.is_empty()) {
				result.error = ERR_FILE_CANT_WRITE;
				result.unsupported.push_back({ String(), String(), error });
				return;
			}
			Theme::StylesheetResult read;
			ThemeStylesheet::resolve_text(css, css_path, read);
			HashSet<int> bad;
			extras.clear();
			verify(read, bad, extras);
			check_defaults(read, extras);
			bool escalated = false;
			for (int fi : bad) {
				if (families[fi].tier < 3) {
					families.write[fi].tier++;
					escalated = true;
				}
			}
			if (!escalated) {
				break;
			}
		}

		// What is left is reported.
		for (Item &it : items) {
			if (it.route == Item::ROUTE_SKIP) {
				continue;
			}
			if (it.bad) {
				result.unsupported.push_back({ it.type, it.name, it.bad_why });
			} else {
				result.exact_count++;
				if (!it.note.is_empty()) {
					result.notes.push_back({ it.type, it.name, it.note });
				}
			}
		}
		for (const ThemeToStylesheet::Note &n : extras) {
			result.unsupported.push_back(n);
		}
		// The unsupported items as comments in the sheet, under their type.
		for (const ThemeToStylesheet::Note &n : result.unsupported) {
			const int *fi = type_family.getptr(n.theme_type);
			const String line = (n.item.is_empty() ? String() : n.item + ": ") + n.text + ".";
			if (fi) {
				families.write[*fi].comments.push_back("Not kept: " + line);
			} else {
				global_comments.push_back("Not kept: " + (n.theme_type.is_empty() ? String() : n.theme_type + " ") + line);
			}
		}
		css = generate(rules, error);
		result.css = css;
		for (const Vector<RuleOut> &fr : rules) {
			result.rule_count += fr.size();
		}
	}

	void check_defaults(const Theme::StylesheetResult &p_read, Vector<ThemeToStylesheet::Note> &r_notes) {
		if (theme->has_default_font()) {
			String why;
			if (p_read.default_font.is_null() || !_resource_equal(theme->get_default_font(), p_read.default_font, 0, why)) {
				r_notes.push_back({ String(), "default_font", "the default font does not read back" + (why.is_empty() ? String() : ": " + why) });
			}
		}
		if (theme->has_default_font_size() && p_read.default_font_size != theme->get_default_font_size()) {
			r_notes.push_back({ String(), "default_font_size", vformat("the default font size reads back as %d, not %d", p_read.default_font_size, theme->get_default_font_size()) });
		}
		if (theme->has_default_base_scale()) {
			const Variant *v = p_read.variables.getptr("--godot-default-base-scale");
			if (!v || !Math::is_equal_approx((double)*v, (double)theme->get_default_base_scale())) {
				r_notes.push_back({ String(), "default_base_scale", "the default base scale does not read back" });
			}
		}
	}
};

} // namespace

ThemeToStylesheet::Result ThemeToStylesheet::convert(const Ref<Theme> &p_theme, const String &p_css_path, const Options &p_options) {
	Exporter exporter;
	exporter.theme = p_theme;
	exporter.options = p_options;
	exporter.css_path = p_css_path;
	exporter.css_dir = p_css_path.get_base_dir();
	exporter.assets_name = p_css_path.get_file().get_basename() + "_assets";
	exporter.assets_dir = exporter.css_dir.path_join(exporter.assets_name);
	if (p_theme.is_null()) {
		exporter.result.error = ERR_INVALID_PARAMETER;
		return exporter.result;
	}
	DirAccess::make_dir_recursive_absolute(exporter.css_dir);
	exporter.run();
	if (exporter.result.error == OK && p_options.format) {
		// The formatter the editor's Reformat Code uses, under the project's .editorconfig, so the sheet is laid out as every other
		// sheet of the project is. It only changes white space and refuses a text that would read differently.
		LangFormatOptions defaults;
		defaults.indent = "\t";
		const LangFormatOptions options = lang_format_options_for_path(p_css_path, defaults);
		const Ref<LangDocument> doc = LangDocument::analyse(p_css_path, exporter.result.css);
		const LangFormatResult formatted = lang_format(**doc, options);
		if (formatted.error == OK && !formatted.text.is_empty()) {
			exporter.result.css = formatted.text;
		}
	}
	if (exporter.result.error == OK) {
		Ref<FileAccess> file = FileAccess::open(p_css_path, FileAccess::WRITE);
		if (file.is_null()) {
			exporter.result.error = FileAccess::get_open_error();
		} else {
			file->store_string(exporter.result.css);
		}
	}
	return exporter.result;
}

int ThemeToStylesheet::run_cli(const List<String> &p_args) {
	String in;
	String out;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		if (E->get() == "--theme-to-css") {
			if (!E->next() || !E->next()->next()) {
				break;
			}
			in = E->next()->get();
			out = E->next()->next()->get();
		}
	}
	if (in.is_empty() || out.is_empty() || in.begins_with("-") || out.begins_with("-")) {
		OS::get_singleton()->print("--theme-to-css needs the Theme resource to read (or the word default) and the .css file to write.\n");
		return 2;
	}
	Ref<Theme> theme;
	if (in == "default") {
		theme = ThemeDB::get_singleton()->get_default_theme();
	} else {
		const String path = (in.is_absolute_path() || in.begins_with("res://") || in.begins_with("user://")) ? in : OS::get_singleton()->get_cwd().path_join(in);
		theme = ResourceLoader::load(path);
		if (theme.is_null()) {
			OS::get_singleton()->print("%s is not a Theme resource that loads.\n", in.utf8().get_data());
			return 1;
		}
	}
	if (theme.is_null()) {
		OS::get_singleton()->print("There is no default theme in this run.\n");
		return 1;
	}
	if (!out.has_extension("css")) {
		OS::get_singleton()->print("%s is not a .css file.\n", out.utf8().get_data());
		return 2;
	}
	const String out_path = (out.is_absolute_path() || out.begins_with("res://") || out.begins_with("user://")) ? out : OS::get_singleton()->get_cwd().path_join(out);
	const Result result = convert(theme, out_path);
	if (result.error != OK) {
		OS::get_singleton()->print("Could not write %s (error %d).\n", out_path.utf8().get_data(), (int)result.error);
		return 1;
	}
	OS::get_singleton()->print("wrote %s\n", out_path.utf8().get_data());
	if (!result.files.is_empty()) {
		OS::get_singleton()->print("wrote %d resource file%s in %s_assets/\n", (int)result.files.size(), result.files.size() == 1 ? "" : "s", out_path.get_basename().utf8().get_data());
	}
	OS::get_singleton()->print("%s\n", result.summary().utf8().get_data());
	return 0;
}

const char *ThemeToStylesheet::get_cli_help() {
	return "Write a Theme resource as a style sheet that Theme.stylesheet reads back into the same items: <theme.tres> <out.css>, or the word default for Godot's own default theme as a starter. Resources the sheet needs (icons, fonts, StyleBoxes that are not plain CSS) are saved in <out>_assets/ beside it. Prints what could not round-trip. Add --path <project> to read res:// paths.\n";
}

ThemeToStylesheet::Result ThemeToStylesheet::convert(const Ref<Theme> &p_theme, const String &p_css_path) {
	return convert(p_theme, p_css_path, Options());
}

} // namespace HtmlUI
