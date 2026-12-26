/**************************************************************************/
/*  theme_stylesheet.cpp                                                  */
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

#include "theme_stylesheet.h"

#include "../dom/html_dom.h"
#include "../dom/html_parser.h"
#include "../style/computed_style.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"
#include "../view/css_style_sheet.h"
#include "style_box_css.h"

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/resources/font.h"
#include "scene/resources/gradient.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/style_box_texture.h"
#include "scene/resources/texture.h"
#include "scene/theme/theme_db.h"

namespace HtmlUI {

// The scene resource, where `Gradient` is the CSS one (style/computed_style.h).
using GradientResource = ::Gradient;

// ---- Item names ----

// The words of an item name that say when it applies.
static bool _state_word(const String &p_word, uint32_t &r_states, bool &r_consumed) {
	r_consumed = true;
	if (p_word == "hover" || p_word == "hovered" || p_word == "highlight" || p_word == "highlighted") {
		r_states |= THEME_STATE_HOVER;
	} else if (p_word == "pressed" || p_word == "down") {
		r_states |= THEME_STATE_PRESSED;
	} else if (p_word == "disabled") {
		r_states |= THEME_STATE_DISABLED;
	} else if (p_word == "focus" || p_word == "focused") {
		r_states |= THEME_STATE_FOCUS;
	} else if (p_word == "selected") {
		r_states |= THEME_STATE_SELECTED;
	} else if (p_word == "readonly" || p_word == "uneditable") {
		r_states |= THEME_STATE_READONLY;
	} else if (p_word == "mirrored") {
		r_states |= THEME_STATE_MIRRORED;
	} else if (p_word == "normal" || p_word == "unselected" || p_word == "unfocused" || p_word == "up") {
		// A state with no bit: the plain look.
	} else {
		r_consumed = false;
	}
	return r_consumed;
}

ThemeItemInfo ThemeStylesheet::describe_item(Theme::DataType p_data_type, const String &p_name) {
	ThemeItemInfo info;
	info.data_type = p_data_type;
	info.name = p_name;

	Vector<String> words = p_name.split("_");
	// "read_only" is two words.
	for (int i = 0; i + 1 < words.size(); i++) {
		if (words[i] == "read" && words[i + 1] == "only") {
			words.write[i] = "readonly";
			words.remove_at(i + 1);
			break;
		}
	}

	if (p_data_type == Theme::DATA_TYPE_FONT) {
		info.primary = p_name == "font";
		info.part = info.primary ? String() : p_name;
		return info;
	}
	if (p_data_type == Theme::DATA_TYPE_FONT_SIZE) {
		info.primary = p_name == "font_size";
		info.part = info.primary ? String() : p_name;
		return info;
	}
	if (p_data_type != Theme::DATA_TYPE_COLOR && p_data_type != Theme::DATA_TYPE_STYLEBOX) {
		info.part = p_name;
		return info;
	}

	const bool is_color = p_data_type == Theme::DATA_TYPE_COLOR;
	// A colour is primary only when it is a text colour: font_color, font_hover_color, ...
	bool starts_with_font = false;
	if (is_color) {
		if (!words.is_empty() && words[0] == "font") {
			starts_with_font = true;
			words.remove_at(0);
		}
		if (!words.is_empty() && words[words.size() - 1] == "color") {
			words.remove_at(words.size() - 1);
		}
	}
	Vector<String> part_words;
	for (const String &w : words) {
		bool consumed = false;
		if (!_state_word(w, info.states, consumed)) {
			part_words.push_back(w);
		}
	}
	info.part = String("_").join(part_words);
	if (is_color) {
		info.primary = starts_with_font && part_words.is_empty();
	} else {
		static const char *const body_words[] = { "panel", "background", "slider", "scroll", "bg", "separator" };
		bool body = part_words.is_empty();
		for (const char *b : body_words) {
			if (info.part == b) {
				body = true;
			}
		}
		info.primary = body;
		if (body && !part_words.is_empty()) {
			info.part = String();
		}
	}
	return info;
}

// What a type is known by: the default theme's types (with their items) and every Control class.
struct TypeUniverse {
	HashMap<String, String> lower_to_type;
	HashMap<String, Vector<ThemeItemInfo>> items;
	HashMap<String, HashMap<String, Theme::DataType>> kinds;
};

static const TypeUniverse &_universe() {
	static Mutex build_lock;
	MutexLock lock(build_lock);
	static TypeUniverse universe;
	static bool built = false;
	static bool built_with_default = false;
	static ThemeDB *built_for = nullptr;
	ThemeDB *db = ThemeDB::get_singleton();
	Ref<Theme> theme = db ? db->get_default_theme() : Ref<Theme>();
	// The default theme is made after the project's theme is loaded, and the project's theme may be the one asking: what the
	// classes bind (BIND_THEME_ITEM) is there from the start, the default theme adds its own types (FlatButton, HeaderLarge...).
	if (built && built_for == db && built_with_default == theme.is_valid() && !universe.items.is_empty()) {
		return universe;
	}
	universe = TypeUniverse();
	built = true;
	built_for = db;
	built_with_default = theme.is_valid();

	LocalVector<StringName> classes;
	ClassDB::get_inheriters_from_class("Control", classes);
	classes.push_back("Control");
	for (const StringName &c : classes) {
		universe.lower_to_type[String(c).to_lower()] = c;
		if (!db) {
			continue;
		}
		List<ThemeDB::ThemeItemBind> binds;
		db->get_class_items(c, &binds, false);
		for (const ThemeDB::ThemeItemBind &bind : binds) {
			HashMap<String, Theme::DataType> &kinds = universe.kinds[c];
			if (kinds.has(bind.item_name)) {
				continue;
			}
			universe.items[c].push_back(ThemeStylesheet::describe_item(bind.data_type, bind.item_name));
			kinds[bind.item_name] = bind.data_type;
		}
	}
	if (theme.is_null()) {
		return universe;
	}
	List<StringName> types;
	theme->get_type_list(&types);
	for (const StringName &type : types) {
		universe.lower_to_type[String(type).to_lower()] = type;
		Vector<ThemeItemInfo> &items = universe.items[type];
		HashMap<String, Theme::DataType> &kinds = universe.kinds[type];
		for (int dt = 0; dt < Theme::DATA_TYPE_MAX; dt++) {
			List<StringName> names;
			theme->get_theme_item_list((Theme::DataType)dt, type, &names);
			for (const StringName &n : names) {
				if (kinds.has(n)) {
					continue;
				}
				items.push_back(ThemeStylesheet::describe_item((Theme::DataType)dt, n));
				kinds[n] = (Theme::DataType)dt;
			}
		}
	}
	return universe;
}

bool ThemeStylesheet::is_known_type(const String &p_type) {
	return !canonical_type(p_type).is_empty();
}

String ThemeStylesheet::canonical_type(const String &p_type) {
	const String *t = _universe().lower_to_type.getptr(p_type.to_lower());
	return t ? *t : String();
}

Vector<ThemeItemInfo> ThemeStylesheet::get_items(const String &p_type) {
	const Vector<ThemeItemInfo> *found = _universe().items.getptr(p_type);
	Vector<ThemeItemInfo> items = found ? *found : Vector<ThemeItemInfo>();
	// What a list or a tree draws for its rows (hovered, selected) is not a state of the control: Tree:hover is not a row.
	if (p_type == "Tree" || p_type == "ItemList" || p_type == "PopupMenu") {
		ThemeItemInfo *w = items.ptrw();
		for (int i = 0; i < items.size(); i++) {
			if (w[i].states & (THEME_STATE_HOVER | THEME_STATE_SELECTED)) {
				w[i].primary = false;
				if (w[i].part.is_empty()) {
					w[i].part = "row";
				}
			}
		}
	}
	return items;
}

bool ThemeStylesheet::get_item_kind(const String &p_type, const String &p_item, Theme::DataType &r_kind) {
	const TypeUniverse &uni = _universe();
	const HashMap<String, Theme::DataType> *kinds = uni.kinds.getptr(p_type);
	const Theme::DataType *kind = kinds ? kinds->getptr(p_item) : nullptr;
	if (!kind) {
		return false;
	}
	r_kind = *kind;
	return true;
}

String ThemeStylesheet::variation_name(const String &p_class, const String &p_type, bool p_ambiguous) {
	String name = Theme::validate_type_name(p_class.replace("-", "_"));
	if (p_ambiguous) {
		name = p_type + "_" + name;
	}
	return name;
}

// ---- Values ----

// What 1rem (and 1em, there being no font to ask) is in px: 16, times the root font scale. A resolve says which scale it is run with;
// anything else reads the project-wide one.
static thread_local float g_resolve_root_font_scale = 0.0f;

static float _rem_px() {
	if (g_resolve_root_font_scale > 0.0f) {
		return 16.0f * g_resolve_root_font_scale;
	}
	return 16.0f * (ThemeDB::get_singleton() ? ThemeDB::get_singleton()->get_root_font_scale() : 1.0f);
}

static bool _length_px(const CssToken &p_token, float &r_px) {
	if (p_token.type == CSS_TOKEN_NUMBER) {
		r_px = (float)p_token.number;
		return true;
	}
	if (p_token.type == CSS_TOKEN_DIMENSION) {
		if (p_token.value == "px") {
			r_px = (float)p_token.number;
			return true;
		}
		if (p_token.value == "rem" || p_token.value == "em") {
			r_px = (float)p_token.number * _rem_px();
			return true;
		}
		if (p_token.value == "pt") {
			r_px = (float)p_token.number * 96.0f / 72.0f;
			return true;
		}
	}
	return false;
}

static CssTokenList _trimmed(const CssTokenList &p_tokens) {
	CssTokenList out;
	for (const CssToken &t : p_tokens) {
		if (t.type == CSS_TOKEN_EOF) {
			continue;
		}
		if (t.type == CSS_TOKEN_WHITESPACE && (out.is_empty() || out[out.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
			continue;
		}
		out.push_back(t);
	}
	while (!out.is_empty() && out[out.size() - 1].type == CSS_TOKEN_WHITESPACE) {
		out.remove_at(out.size() - 1);
	}
	return out;
}

// calc() of numbers and lengths in px, em, rem or pt, which is all a constant or a font size needs.
static bool _calc_expr(const CssTokenList &p_t, int &r_i, float &r_out);

static void _skip_space(const CssTokenList &p_t, int &r_i) {
	while (r_i < p_t.size() && p_t[r_i].type == CSS_TOKEN_WHITESPACE) {
		r_i++;
	}
}

static bool _calc_factor(const CssTokenList &p_t, int &r_i, float &r_out) {
	_skip_space(p_t, r_i);
	if (r_i >= p_t.size()) {
		return false;
	}
	const CssToken &t = p_t[r_i];
	if (t.type == CSS_TOKEN_OPEN_PAREN || (t.type == CSS_TOKEN_FUNCTION && t.value == "calc")) {
		r_i++;
		if (!_calc_expr(p_t, r_i, r_out)) {
			return false;
		}
		_skip_space(p_t, r_i);
		if (r_i >= p_t.size() || p_t[r_i].type != CSS_TOKEN_CLOSE_PAREN) {
			return false;
		}
		r_i++;
		return true;
	}
	if (_length_px(t, r_out)) {
		r_i++;
		return true;
	}
	return false;
}

static bool _calc_term(const CssTokenList &p_t, int &r_i, float &r_out) {
	if (!_calc_factor(p_t, r_i, r_out)) {
		return false;
	}
	while (true) {
		_skip_space(p_t, r_i);
		if (r_i >= p_t.size() || p_t[r_i].type != CSS_TOKEN_DELIM || (p_t[r_i].value != "*" && p_t[r_i].value != "/")) {
			return true;
		}
		const bool mul = p_t[r_i].value == "*";
		r_i++;
		float rhs = 0.0f;
		if (!_calc_factor(p_t, r_i, rhs)) {
			return false;
		}
		if (mul) {
			r_out *= rhs;
		} else {
			if (rhs == 0.0f) {
				return false;
			}
			r_out /= rhs;
		}
	}
}

static bool _calc_expr(const CssTokenList &p_t, int &r_i, float &r_out) {
	if (!_calc_term(p_t, r_i, r_out)) {
		return false;
	}
	while (true) {
		_skip_space(p_t, r_i);
		if (r_i >= p_t.size() || p_t[r_i].type != CSS_TOKEN_DELIM || (p_t[r_i].value != "+" && p_t[r_i].value != "-")) {
			return true;
		}
		const bool add = p_t[r_i].value == "+";
		r_i++;
		float rhs = 0.0f;
		if (!_calc_term(p_t, r_i, rhs)) {
			return false;
		}
		r_out += add ? rhs : -rhs;
	}
}

static bool _single_length(const CssTokenList &p_tokens, float &r_px) {
	CssTokenList t = _trimmed(p_tokens);
	if (t.size() == 1) {
		return _length_px(t[0], r_px);
	}
	if (t.size() > 2 && t[0].type == CSS_TOKEN_FUNCTION && t[0].value == "calc") {
		int i = 0;
		return _calc_factor(t, i, r_px) && i == t.size();
	}
	return false;
}

bool ThemeStylesheet::length_to_px(const CssTokenList &p_tokens, float &r_px) {
	return _single_length(p_tokens, r_px);
}

Variant ThemeStylesheet::tokens_to_variant(const CssTokenList &p_tokens) {
	Color c;
	if (StylesheetVariables::parse_color(p_tokens, c)) {
		return c;
	}
	float px = 0.0f;
	if (_single_length(p_tokens, px)) {
		return px;
	}
	return css_serialize_tokens(_trimmed(p_tokens));
}

// A value for an item of a known kind, from the tokens of a custom property. False with p_why filled in when it cannot be one.
class ItemValueBuilder {
public:
	String base_path; // Relative urls resolve from here.
	HashMap<String, Ref<Font>> font_cache;
	const CssStyleSheetData *data = nullptr;

	static Vector<String> families(const CssTokenList &p_tokens) {
		Vector<String> out;
		String current;
		for (const CssToken &t : p_tokens) {
			if (t.type == CSS_TOKEN_COMMA) {
				if (!current.is_empty()) {
					out.push_back(current);
				}
				current = String();
			} else if (t.type == CSS_TOKEN_STRING || t.type == CSS_TOKEN_IDENT) {
				current += (current.is_empty() ? "" : " ") + t.value;
			}
		}
		if (!current.is_empty()) {
			out.push_back(current);
		}
		return out;
	}

	// The first url() of an @font-face rule for this family (and weight when it names one).
	String font_face_url(const String &p_family, int p_weight) const {
		if (!data) {
			return String();
		}
		String found;
		for (const CssRule &rule : data->rules) {
			if (rule.type != CSS_RULE_FONT_FACE) {
				continue;
			}
			bool family_ok = false;
			String url;
			int weight = -1;
			for (const CssDeclaration &d : rule.declarations) {
				if (d.name == "font-family") {
					Vector<String> f = families(d.value);
					family_ok = !f.is_empty() && f[0].to_lower() == p_family.to_lower();
				} else if (d.name == "src") {
					for (const CssToken &t : d.value) {
						if (t.type == CSS_TOKEN_URL && url.is_empty()) {
							url = t.value;
						} else if (t.type == CSS_TOKEN_FUNCTION && t.value == "url") {
							// url("x") with a quoted argument: the string follows.
						} else if (t.type == CSS_TOKEN_STRING && url.is_empty()) {
							url = t.value;
						}
					}
				} else if (d.name == "font-weight") {
					for (const CssToken &t : d.value) {
						if (t.type == CSS_TOKEN_NUMBER) {
							weight = (int)t.number;
							break;
						}
					}
				}
			}
			if (!family_ok || url.is_empty()) {
				continue;
			}
			if (found.is_empty() || weight == p_weight) {
				found = css_resolve_url(url, base_path);
				if (weight == p_weight) {
					break;
				}
			}
		}
		return found;
	}

	Ref<Font> make_font(const Vector<String> &p_families, int p_weight, bool p_italic, int p_stretch) {
		if (p_families.is_empty()) {
			return Ref<Font>();
		}
		const String key = String(",").join(p_families) + "|" + itos(p_weight) + "|" + itos(p_italic) + "|" + itos(p_stretch);
		if (const Ref<Font> *cached = font_cache.getptr(key)) {
			return *cached;
		}
		Ref<Font> font;
		for (const String &family : p_families) {
			const String url = font_face_url(family, p_weight);
			if (!url.is_empty() && ResourceLoader::exists(url)) {
				font = ResourceLoader::load(url);
				if (font.is_valid()) {
					break;
				}
			}
		}
		if (font.is_null()) {
			PackedStringArray names;
			for (const String &family : p_families) {
				names.push_back(family == "system-ui" || family == "ui-sans-serif" ? String("sans-serif") : family);
			}
			Ref<SystemFont> system_font;
			system_font.instantiate();
			system_font->set_font_names(names);
			system_font->set_font_weight(p_weight);
			system_font->set_font_italic(p_italic);
			system_font->set_font_stretch(p_stretch);
			font = system_font;
		}
		font_cache[key] = font;
		return font;
	}

	Ref<Resource> load_url(const CssTokenList &p_tokens) const {
		String url;
		for (const CssToken &t : p_tokens) {
			if ((t.type == CSS_TOKEN_URL || t.type == CSS_TOKEN_STRING) && url.is_empty()) {
				url = t.value;
			}
		}
		if (url.is_empty()) {
			return Ref<Resource>();
		}
		url = css_resolve_url(url, base_path);
		if (!ResourceLoader::exists(url)) {
			return Ref<Resource>();
		}
		return ResourceLoader::load(url);
	}

	bool build(Theme::DataType p_kind, const CssTokenList &p_tokens, Variant &r_value, String &r_why) {
		switch (p_kind) {
			case Theme::DATA_TYPE_COLOR: {
				Color c;
				if (!StylesheetVariables::parse_color(p_tokens, c)) {
					r_why = "is not a colour";
					return false;
				}
				r_value = c;
				return true;
			}
			case Theme::DATA_TYPE_CONSTANT:
			case Theme::DATA_TYPE_FONT_SIZE: {
				CssTokenList t = _trimmed(p_tokens);
				float px = 0.0f;
				if (t.size() == 1 && t[0].type == CSS_TOKEN_IDENT && (t[0].value == "true" || t[0].value == "false")) {
					r_value = t[0].value == "true" ? 1 : 0;
					return true;
				}
				if (!_single_length(t, px)) {
					r_why = p_kind == Theme::DATA_TYPE_CONSTANT ? "is not a number or a length" : "is not a length";
					return false;
				}
				r_value = (int)Math::round(px);
				return true;
			}
			case Theme::DATA_TYPE_FONT: {
				Vector<String> f = families(p_tokens);
				Ref<Font> font = make_font(f, 400, false, 100);
				if (font.is_null()) {
					r_why = "is not a list of font families";
					return false;
				}
				r_value = font;
				return true;
			}
			case Theme::DATA_TYPE_ICON: {
				Ref<Texture2D> tex = load_url(p_tokens);
				if (tex.is_null()) {
					r_why = "is not a url() of a texture that loads";
					return false;
				}
				r_value = tex;
				return true;
			}
			case Theme::DATA_TYPE_SOUND: {
				Ref<AudioStream> sound = load_url(p_tokens);
				if (sound.is_null()) {
					r_why = "is not a url() of a sound that loads";
					return false;
				}
				r_value = sound;
				return true;
			}
			case Theme::DATA_TYPE_STYLEBOX: {
				Ref<StyleBox> box = load_url(p_tokens);
				if (box.is_null()) {
					r_why = "is not a url() of a StyleBox resource that loads (write a rule such as Button:hover { ... } for a flat box)";
					return false;
				}
				r_value = box;
				return true;
			}
			default:
				break;
		}
		r_why = "has no value type";
		return false;
	}
};

// ---- The rules ----

struct RuleInfo {
	bool style = false;
	bool has_type = false; // A selector's subject names a theme type.
	bool explicit_item = false; // ... with an [item] attribute.
	bool root = false; // :root, html or body.
	bool plain = false; // Some selector's subject has no class.
	bool names_focus = false; // :focus or :focus-visible in a subject
	bool names_state = false; // any pseudo-class but :root in a subject
	bool selection = false; // a subject ends in ::selection (it styles the selected text, not the box)
	bool other_pseudo_element = false; // ::before and the rest: no theme item
	HashSet<String> classes;
	HashSet<String> types; // canonical
	HashSet<String> unknown_types; // type selectors that are not theme types and not html/body
};

static bool _is_item_attribute(const SimpleSelector &p_s) {
	return p_s.type == SEL_ATTRIBUTE && String(p_s.name).to_lower() == "item";
}

// A selector for the stand-in elements: its subject alone, or after the root element and nothing else (`[data-theme="dark"] Button`,
// `:root.dark > Button`: the stand-in has the variant's data-theme on its html). Any other context (`.page button`, `a > b`) is a
// page's: the stand-ins have no such ancestors.
static bool _is_theme_selector(const Selector &p_sel) {
	if (p_sel.compounds.is_empty()) {
		return false;
	}
	for (int i = 1; i < p_sel.compounds.size(); i++) {
		const Combinator comb = p_sel.compounds[i].combinator;
		if (comb != COMBINATOR_DESCENDANT && comb != COMBINATOR_CHILD) {
			return false;
		}
	}
	for (int i = 0; i < p_sel.compounds.size() - 1; i++) {
		const CompoundSelector &c = p_sel.compounds[i];
		if (c.simple.is_empty()) {
			return false;
		}
		bool rooted = false;
		for (const SimpleSelector &s : c.simple) {
			const bool root_type = s.type == SEL_TYPE && (String(s.name).to_lower() == "html" || String(s.name).to_lower() == "body");
			const bool root_pseudo = s.type == SEL_PSEUDO_CLASS && s.pseudo == PSEUDO_ROOT;
			const bool theme_attribute = s.type == SEL_ATTRIBUTE && String(s.name).to_lower() == "data-theme";
			if (!root_type && !root_pseudo && !theme_attribute && s.type != SEL_CLASS) {
				return false;
			}
			rooted = rooted || root_type || root_pseudo || theme_attribute;
		}
		if (!rooted) {
			return false;
		}
	}
	return true;
}

static RuleInfo _analyse_rule(const CssRule &p_rule) {
	RuleInfo info;
	if (p_rule.type != CSS_RULE_STYLE) {
		return info;
	}
	info.style = true;
	for (const Selector &sel : p_rule.selectors.selectors) {
		if (!_is_theme_selector(sel)) {
			continue;
		}
		const CompoundSelector &subject = sel.compounds.back();
		String type;
		bool has_class = false;
		bool is_root = false;
		bool explicit_item = false;
		for (const SimpleSelector &s : subject.simple) {
			if (s.type == SEL_TYPE) {
				type = String(s.name).to_lower();
			} else if (s.type == SEL_CLASS) {
				info.classes.insert(String(s.name));
				has_class = true;
			} else if (s.type == SEL_PSEUDO_CLASS && s.pseudo == PSEUDO_ROOT) {
				is_root = true;
			} else if (s.type == SEL_PSEUDO_CLASS && (s.pseudo == PSEUDO_FOCUS || s.pseudo == PSEUDO_FOCUS_VISIBLE)) {
				info.names_focus = true;
				info.names_state = true;
			} else if (s.type == SEL_PSEUDO_CLASS) {
				info.names_state = true;
			} else if (_is_item_attribute(s)) {
				explicit_item = true;
			}
		}
		if (type == "html" || type == "body" || is_root) {
			info.root = true;
			continue;
		}
		if (type.is_empty()) {
			continue;
		}
		if (sel.pseudo_element == PSEUDO_ELEMENT_SELECTION) {
			info.selection = true;
		} else if (sel.pseudo_element != PSEUDO_ELEMENT_NONE) {
			info.other_pseudo_element = true;
		}
		const String canonical = ThemeStylesheet::canonical_type(type);
		if (canonical.is_empty()) {
			info.unknown_types.insert(type);
			continue;
		}
		info.has_type = true;
		info.types.insert(canonical);
		info.explicit_item = info.explicit_item || explicit_item;
		if (!has_class) {
			info.plain = true;
		}
	}
	return info;
}

// Which of a rule's declarations the Theme can use, for the warning about the others.
static bool _is_mapped_property(const String &p_name) {
	static const char *const exact[] = {
		"color", "font", "font-family", "font-size", "font-weight", "font-style", "font-stretch", "box-shadow", "gap", "row-gap", "column-gap",
		"-godot-stylebox", "padding", "-webkit-text-stroke", "-webkit-text-stroke-width", "-webkit-text-stroke-color", "caret-color"
	};
	for (const char *e : exact) {
		if (p_name == e) {
			return true;
		}
	}
	return p_name.begins_with("background") || p_name.begins_with("border") || p_name.begins_with("padding") || p_name.begins_with("--");
}

enum Category {
	CAT_BOX,
	CAT_COLOR,
	CAT_FAMILY,
	CAT_SIZE,
	CAT_GAP,
	CAT_STROKE_COLOR,
	CAT_STROKE_WIDTH,
	CAT_CARET,
	CAT_SELECTION_BACKGROUND, // background-color or background inside ::selection
	CAT_OTHER,
};

static Category _category(const String &p_name) {
	if (p_name == "color") {
		return CAT_COLOR;
	}
	if (p_name == "font") {
		return CAT_FAMILY; // Also CAT_SIZE: see _matches_category().
	}
	if (p_name == "font-family" || p_name == "font-weight" || p_name == "font-style" || p_name == "font-stretch") {
		return CAT_FAMILY;
	}
	if (p_name == "font-size") {
		return CAT_SIZE;
	}
	if (p_name == "gap" || p_name == "row-gap" || p_name == "column-gap") {
		return CAT_GAP;
	}
	if (p_name == "-webkit-text-stroke-color" || p_name == "-webkit-text-stroke") {
		return CAT_STROKE_COLOR;
	}
	if (p_name == "-webkit-text-stroke-width") {
		return CAT_STROKE_WIDTH;
	}
	if (p_name == "caret-color") {
		return CAT_CARET;
	}
	if (p_name.begins_with("background") || p_name.begins_with("border") || p_name.begins_with("padding") || p_name == "box-shadow" || p_name == "-godot-stylebox") {
		return CAT_BOX;
	}
	return CAT_OTHER;
}

static bool _matches_category(const String &p_name, Category p_wanted) {
	if (p_wanted == CAT_SELECTION_BACKGROUND) {
		return p_name == "background" || p_name == "background-color";
	}
	const Category c = _category(p_name);
	if (p_name == "font") {
		return p_wanted == CAT_FAMILY || p_wanted == CAT_SIZE;
	}
	if (p_name == "-webkit-text-stroke") {
		return p_wanted == CAT_STROKE_COLOR || p_wanted == CAT_STROKE_WIDTH;
	}
	return c == p_wanted;
}

// ---- The stand-in elements ----

struct Probe {
	NodeId node = INVALID_NODE;
	uint32_t states = 0;
	String item; // Set on the probes of Type[item="name"]
};

struct Target {
	String type; // The theme type the selector names.
	String klass; // The class of a variation, "" for the type itself.
	String theme_type; // What the items are stored under: the type, or the variation's name.
	Vector<Probe> probes;
	bool reused = false; // Not evaluated this time: the result of the last resolve stands (ResolveReuse).
};

// What one target (a theme type or a variation) made of the sheet: its items, its variation, and the warnings that were its own.
struct TargetResult {
	Vector<Theme::StylesheetItem> items;
	bool has_variation = false;
	Theme::StylesheetVariation variation;
	Vector<String> warnings;
};

// A resolve of a sheet, kept for the next (task 326). A runtime variable that moves (ThemeDB::set_style_variable, once a frame for an
// animated one) changes only the items of the types whose rules use it, so the others keep what they made, and only the types that
// changed are evaluated again: the stand-ins of the others are not even made.
struct SheetResolve {
	uint64_t fingerprint = 0; // the sheet's text and everything but the variable overrides that shapes the result
	HashMap<String, String> overrides; // the overrides that resolve was run with
	HashMap<String, TargetResult> targets; // by the target's theme type
	int evaluated = 0;
	int reused = 0;
};

struct ResolveReuse {
	const SheetResolve *previous = nullptr; // set when this resolve builds on the last one
	HashSet<String> changed; // the custom properties whose override differs from it
	SheetResolve previous_copy; // `previous` points here
	SheetResolve captured; // what this resolve made
};

// A custom property the resolver reads by its name rather than through a var(): `--godot-*` extras of a box, and `--Type-item`, the
// item of a type.
static bool _custom_read_by_name(const String &p_name) {
	if (p_name.begins_with("--godot-")) {
		return true;
	}
	const String rest = p_name.substr(2);
	const int dash = rest.find_char('-');
	return dash > 0 && !ThemeStylesheet::canonical_type(rest.substr(0, dash)).is_empty();
}

static void _collect_var_refs(const CssTokenList &p_tokens, HashSet<String> &r_names) {
	for (int i = 0; i + 1 < p_tokens.size(); i++) {
		if (p_tokens[i].type != CSS_TOKEN_FUNCTION || String(p_tokens[i].value).to_lower() != "var") {
			continue;
		}
		int j = i + 1;
		while (j < p_tokens.size() && p_tokens[j].type == CSS_TOKEN_WHITESPACE) {
			j++;
		}
		if (j < p_tokens.size() && p_tokens[j].type == CSS_TOKEN_IDENT) {
			r_names.insert(String(p_tokens[j].value));
		}
	}
}

struct Match {
	bool found = false;
	int rule = -1;
	int declaration = -1;
	uint32_t specificity = 0;
};

class Resolver {
public:
	const CssStyleSheetData &data;
	String path;
	Theme::StylesheetResult &out;

	Dom dom;
	StyleEngine engine;
	StyleResult style;
	Vector<RuleInfo> rules;
	Vector<int> line_starts;
	// Where each part of `data.source` came from when the sheet pulled others in with @import (empty: all of it is `path`).
	struct Segment {
		int begin = 0;
		String path;
		int line_base = 0; // offset of the segment's first character in the merged source
	};
	Vector<Segment> segments;
	ItemValueBuilder values;
	HashMap<String, HashSet<String>> class_types; // class -> the types it is used with
	Vector<Target> targets;
	HashSet<String> warned;
	HashSet<String> variation_names;
	HashMap<String, String> variation_base; // variation name -> type
	bool uses_item_attribute = false;
	bool has_root_font = false;
	// The variants the sheet answers to, and the custom properties that only some variant gives.
	HashSet<String> variant_names;
	HashSet<String> conditional_vars;

	Resolver(const CssStyleSheetData &p_data, const String &p_path, Theme::StylesheetResult &p_out, const Vector<Segment> &p_segments = Vector<Segment>()) :
			data(p_data), path(p_path), out(p_out), segments(p_segments) {
		values.base_path = p_path;
		values.data = &p_data;
	}

	// A line of the merged source (1-based) as the file it came from and the line within that file.
	int segment_of_line(int p_line) const {
		if (segments.is_empty() || p_line < 1 || p_line > line_starts.size()) {
			return -1;
		}
		const int offset = line_starts[p_line - 1];
		int found = 0;
		for (int i = 0; i < segments.size(); i++) {
			if (segments[i].begin <= offset) {
				found = i;
			} else {
				break;
			}
		}
		return found;
	}

	String path_of_line(int p_line) const {
		const int s = segment_of_line(p_line);
		return s < 0 ? path : segments[s].path;
	}

	int local_line(int p_line) const {
		const int s = segment_of_line(p_line);
		if (s < 0) {
			return p_line;
		}
		return p_line - line_of(segments[s].begin) + 1;
	}

	int line_of(int p_offset) const {
		int lo = 0, hi = line_starts.size();
		while (lo + 1 < hi) {
			const int mid = (lo + hi) / 2;
			if (line_starts[mid] <= p_offset) {
				lo = mid;
			} else {
				hi = mid;
			}
		}
		return lo + 1;
	}

	String text_of(const SourceSpan &p_span) const {
		if (!p_span.is_valid() || p_span.end > data.source.length() || p_span.end < p_span.begin) {
			return String();
		}
		return data.source.substr(p_span.begin, p_span.end - p_span.begin).strip_edges();
	}

	void warn(int p_line, const String &p_message) {
		warn_file(path_of_line(p_line), local_line(p_line), p_message);
	}

	void warn_file(const String &p_path, int p_line, const String &p_message) {
		const String text = vformat("%s:%d: %s", p_path, p_line, p_message);
		if (warned.has(text)) {
			return;
		}
		warned.insert(text);
		out.warnings.push_back(text);
	}

	Theme::ItemLink link_of(const Match &p_match) const {
		Theme::ItemLink link;
		link.path = path;
		if (!p_match.found) {
			return link;
		}
		const CssRule &rule = data.rules[p_match.rule];
		const CssDeclaration &decl = rule.declarations[p_match.declaration];
		link.line = line_of(decl.span.begin);
		link.path = path_of_line(link.line);
		link.line = local_line(link.line);
		link.selector = text_of(rule.prelude_span);
		link.declaration = text_of(decl.span);
		if (link.declaration.ends_with(";")) {
			link.declaration = link.declaration.substr(0, link.declaration.length() - 1).strip_edges();
		}
		return link;
	}

	// ---- Variants ----

	// The words a media query names that are variants: (prefers-color-scheme: dark|light), (prefers-contrast: more|less).
	static bool media_variants(const CssTokenList &p_prelude, HashSet<String> &r_names) {
		bool found = false;
		for (int i = 0; i < p_prelude.size(); i++) {
			const CssToken &t = p_prelude[i];
			if (t.type != CSS_TOKEN_IDENT) {
				continue;
			}
			const String feature = t.value.to_lower();
			if (feature != "prefers-color-scheme" && feature != "prefers-contrast") {
				continue;
			}
			int j = i + 1;
			while (j < p_prelude.size() && (p_prelude[j].type == CSS_TOKEN_WHITESPACE || p_prelude[j].type == CSS_TOKEN_COLON)) {
				j++;
			}
			if (j >= p_prelude.size() || p_prelude[j].type != CSS_TOKEN_IDENT) {
				continue;
			}
			const String value = p_prelude[j].value.to_lower();
			if (feature == "prefers-color-scheme" && (value == "dark" || value == "light")) {
				r_names.insert(value);
				found = true;
			} else if (feature == "prefers-contrast" && value == "more") {
				r_names.insert("high-contrast");
				found = true;
			} else if (feature == "prefers-contrast" && value == "less") {
				r_names.insert("low-contrast");
				found = true;
			}
		}
		return found;
	}

	static bool selector_variants(const SelectorList &p_list, HashSet<String> &r_names) {
		bool found = false;
		for (const Selector &sel : p_list.selectors) {
			for (const CompoundSelector &c : sel.compounds) {
				for (const SimpleSelector &s : c.simple) {
					if (s.type == SEL_ATTRIBUTE && String(s.name).to_lower() == "data-theme" && (s.attr_op == ATTR_EQUALS || s.attr_op == ATTR_INCLUDES || s.attr_op == ATTR_DASH_MATCH) && !s.value().strip_edges().is_empty()) {
						r_names.insert(s.value().strip_edges());
						found = true;
					}
				}
			}
		}
		return found;
	}

	// The variant names the rules under p_rule answer to; r_vars (when given) gets the custom properties those rules declare.
	static void collect_variants_in(const CssStyleSheetData &p_data, int p_rule, bool p_conditional, HashSet<String> &r_names, HashSet<String> *r_vars) {
		const CssRule &rule = p_data.rules[p_rule];
		bool conditional = p_conditional;
		if (rule.type == CSS_RULE_MEDIA) {
			conditional = media_variants(rule.at().prelude, r_names) || conditional;
		} else if (rule.type == CSS_RULE_STYLE) {
			conditional = selector_variants(rule.selectors, r_names) || conditional;
			if (conditional && r_vars) {
				for (const CssDeclaration &d : rule.declarations) {
					if (String(d.name).begins_with("--")) {
						r_vars->insert(String(d.name));
					}
				}
			}
		}
		for (int child : rule.at().child_rules) {
			if (child >= 0 && child < p_data.rules.size() && child != p_rule) {
				collect_variants_in(p_data, child, conditional, r_names, r_vars);
			}
		}
		for (int child : rule.nested_rules) {
			if (child >= 0 && child < p_data.rules.size() && child != p_rule) {
				collect_variants_in(p_data, child, conditional, r_names, r_vars);
			}
		}
	}

	void collect_variants_of(int p_rule, bool p_conditional) {
		collect_variants_in(data, p_rule, p_conditional, variant_names, &conditional_vars);
	}

	void collect_variants() {
		for (int top : data.top_level) {
			if (top >= 0 && top < data.rules.size()) {
				collect_variants_of(top, false);
			}
		}
		for (const String &name : variant_names) {
			out.variants.push_back(name);
		}
		out.variants.sort();
	}

	// ---- Set-up ----

	void collect_targets() {
		const TypeUniverse &uni = _universe();
		// First the classes, to know which are ambiguous.
		for (int i = 0; i < rules.size(); i++) {
			const RuleInfo &ri = rules[i];
			if (!ri.style || !ri.has_type) {
				continue;
			}
			for (const String &k : ri.classes) {
				for (const String &t : ri.types) {
					class_types[k].insert(t);
				}
			}
		}
		HashSet<String> seen;
		for (int i = 0; i < rules.size(); i++) {
			const RuleInfo &ri = rules[i];
			if (!ri.style || !ri.has_type) {
				continue;
			}
			const CssRule &rule = data.rules[i];
			for (const Selector &sel : rule.selectors.selectors) {
				if (!_is_theme_selector(sel)) {
					continue;
				}
				const CompoundSelector &subject = sel.compounds.back();
				String type;
				Vector<String> classes;
				for (const SimpleSelector &s : subject.simple) {
					if (s.type == SEL_TYPE) {
						type = ThemeStylesheet::canonical_type(String(s.name));
					} else if (s.type == SEL_CLASS) {
						classes.push_back(String(s.name));
					}
				}
				if (type.is_empty()) {
					continue;
				}
				if (classes.size() > 1) {
					warn(line_of(rule.prelude_span.begin), "more than one class in a theme type selector: only a single class names a type variation, so this rule is skipped");
					continue;
				}
				const String klass = classes.is_empty() ? String() : classes[0];
				const String key = type + "." + klass;
				if (seen.has(key)) {
					continue;
				}
				seen.insert(key);
				Target t;
				t.type = type;
				t.klass = klass;
				if (klass.is_empty()) {
					t.theme_type = type;
				} else {
					const bool ambiguous = class_types[klass].size() > 1;
					t.theme_type = ThemeStylesheet::variation_name(klass, type, ambiguous);
					variation_names.insert(t.theme_type);
					variation_base[t.theme_type] = type;
				}
				targets.push_back(t);
			}
		}
		(void)uni;
	}

	static uint32_t dom_states(uint32_t p_states) {
		uint32_t s = 0;
		if (p_states & THEME_STATE_HOVER) {
			s |= STATE_HOVER;
		}
		if (p_states & THEME_STATE_PRESSED) {
			s |= STATE_ACTIVE | STATE_CHECKED;
		}
		if (p_states & THEME_STATE_DISABLED) {
			s |= STATE_DISABLED;
		}
		if (p_states & THEME_STATE_FOCUS) {
			s |= STATE_FOCUS | STATE_FOCUS_VISIBLE | STATE_FOCUS_WITHIN;
		}
		if (p_states & THEME_STATE_SELECTED) {
			s |= STATE_SELECTED | STATE_CHECKED;
		}
		return s;
	}

	NodeId make_probe(const Target &p_target, uint32_t p_states, const String &p_item) {
		NodeId body = dom.get_body();
		NodeId node = dom.create_element(StringName(p_target.type.to_lower()));
		if (!p_target.klass.is_empty()) {
			dom.set_attribute(node, "class", p_target.klass);
		}
		if (!(p_states & THEME_STATE_READONLY)) {
			dom.set_attribute(node, "contenteditable", "true");
		}
		if (p_states & THEME_STATE_MIRRORED) {
			dom.set_attribute(node, "dir", "rtl");
		}
		if (!p_item.is_empty()) {
			dom.set_attribute(node, "item", p_item);
		}
		dom.append_child(body, node);
		const uint32_t bits = dom_states(p_states);
		if (bits) {
			dom.set_state(node, bits, true);
		}
		return node;
	}

	ResolveReuse *reuse = nullptr;
	HashMap<String, int> item_index; // key of an item (kind, type, name) -> its place in out.items

	// Which targets can come out different when the custom properties in p_changed do: those a rule that uses one of them (or a custom
	// property made from one) can reach, by the type or the class its selector names. A rule that can reach any element (`:root`, `*`,
	// html, body, a nested rule, a :is() or :not() in the subject) makes every target affected.
	void affected_targets(const HashSet<String> &p_changed, HashSet<String> &r_types, HashSet<String> &r_classes, bool &r_all) const {
		HashMap<String, HashSet<String>> property_refs; // a custom property -> the variables its declarations use
		HashSet<int> nested;
		for (int i = 0; i < data.rules.size(); i++) {
			const CssRule &rule = data.rules[i];
			if (rule.type != CSS_RULE_STYLE) {
				continue;
			}
			for (const int n : rule.nested_rules) {
				nested.insert(n);
			}
			for (const CssDeclaration &d : rule.declarations) {
				if (String(d.name).begins_with("--")) {
					_collect_var_refs(d.value, property_refs[String(d.name)]);
				}
			}
		}
		HashSet<String> affected;
		for (const String &n : p_changed) {
			affected.insert(n);
		}
		for (bool grew = true; grew;) {
			grew = false;
			for (const KeyValue<String, HashSet<String>> &E : property_refs) {
				if (affected.has(E.key)) {
					continue;
				}
				for (const String &n : E.value) {
					if (affected.has(n)) {
						affected.insert(E.key);
						grew = true;
						break;
					}
				}
			}
		}
		for (int i = 0; i < data.rules.size(); i++) {
			const CssRule &rule = data.rules[i];
			if (rule.type != CSS_RULE_STYLE) {
				continue;
			}
			// A declaration that uses an affected variable reaches what the rule's selectors reach. A custom property that only other
			// rules read through var() is not a use by itself (its readers are: the closure above), except in a rule for a type, where
			// it can be an item (`--h_separation`).
			bool uses = false;
			bool uses_plain = false;
			for (const CssDeclaration &d : rule.declarations) {
				HashSet<String> names;
				_collect_var_refs(d.value, names);
				bool hit = false;
				for (const String &n : names) {
					if (affected.has(n)) {
						hit = true;
						break;
					}
				}
				if (!hit) {
					continue;
				}
				uses = true;
				if (!String(d.name).begins_with("--") || _custom_read_by_name(String(d.name))) {
					uses_plain = true;
				}
			}
			if (!uses) {
				continue;
			}
			if (!rule.nested_rules.is_empty() || nested.has(i)) {
				r_all = true;
				return;
			}
			for (const Selector &sel : rule.selectors.selectors) {
				if (sel.compounds.is_empty()) {
					continue;
				}
				String type;
				Vector<String> classes;
				bool unbounded = false;
				for (const SimpleSelector &s : sel.compounds.back().simple) {
					if (s.argument()) {
						unbounded = true;
					}
					if (s.type == SEL_TYPE) {
						type = String(s.name).to_lower();
					} else if (s.type == SEL_CLASS) {
						classes.push_back(String(s.name));
					}
				}
				if (unbounded || type == "html" || type == "body" || (type.is_empty() && classes.is_empty())) {
					if (uses_plain) {
						r_all = true;
						return;
					}
					continue;
				}
				if (!type.is_empty()) {
					// A type that is not a theme type (div, h1) is never a stand-in: the selector reaches nothing here.
					const String canonical = ThemeStylesheet::canonical_type(type);
					if (!canonical.is_empty()) {
						r_types.insert(canonical);
					}
					continue;
				}
				for (const String &c : classes) {
					r_classes.insert(c);
				}
			}
		}
	}

	void build_probes() {
		for (Target &t : targets) {
			if (t.reused) {
				continue;
			}
			const Vector<ThemeItemInfo> items = ThemeStylesheet::get_items(t.type);
			HashSet<uint32_t> state_sets;
			state_sets.insert(0);
			for (const ThemeItemInfo &info : items) {
				if (info.primary) {
					state_sets.insert(info.states);
				}
			}
			for (uint32_t s : state_sets) {
				Probe p;
				p.states = s;
				p.node = make_probe(t, s, String());
				t.probes.push_back(p);
			}
			if (uses_item_attribute) {
				for (const ThemeItemInfo &info : items) {
					Probe p;
					p.states = info.states;
					p.item = info.name;
					p.node = make_probe(t, info.states, info.name);
					t.probes.push_back(p);
				}
			}
		}
	}

	const Probe *find_probe(const Target &p_target, uint32_t p_states, const String &p_item) const {
		for (const Probe &p : p_target.probes) {
			if (p.item == p_item && (p_item.is_empty() ? p.states == p_states : true)) {
				return &p;
			}
		}
		return nullptr;
	}

	// ---- Reading a probe ----

	// The winning declaration of a category among those the target's rules made on the stand-in.
	Match find_match(const Target &p_target, const Probe &p_probe, Category p_category, bool p_need_focus = false, PseudoElement p_pseudo = PSEUDO_ELEMENT_NONE) const {
		Match best;
		const bool explicit_probe = !p_probe.item.is_empty();
		Vector<MatchedDeclaration> matched = engine.get_matched_declarations(dom, p_probe.node, p_pseudo);
		for (const MatchedDeclaration &md : matched) {
			if (!md.sheet || md.sheet != &data || md.rule_index < 0 || md.declaration_index < 0 || md.rule_index >= rules.size()) {
				continue;
			}
			const RuleInfo &ri = rules[md.rule_index];
			if (!ri.style || !ri.has_type || ri.explicit_item != explicit_probe) {
				continue;
			}
			if (p_pseudo == PSEUDO_ELEMENT_SELECTION && !ri.selection) {
				continue;
			}
			if (!ri.types.has(p_target.type) || (p_need_focus && !ri.names_focus)) {
				continue;
			}
			if (p_target.klass.is_empty() ? !ri.plain : !ri.classes.has(p_target.klass)) {
				continue;
			}
			const CssRule &rule = data.rules[md.rule_index];
			if (md.declaration_index >= rule.declarations.size()) {
				continue;
			}
			const String name = String(rule.declarations[md.declaration_index].name);
			if (!_matches_category(name, p_category)) {
				continue;
			}
			if (!best.found || (!md.overridden && (md.specificity > best.specificity || (md.specificity == best.specificity && (md.rule_index > best.rule || (md.rule_index == best.rule && md.declaration_index > best.declaration)))))) {
				best.found = true;
				best.rule = md.rule_index;
				best.declaration = md.declaration_index;
				best.specificity = md.specificity;
			}
		}
		return best;
	}

	// ---- StyleBox ----

	// ---- Gradients, images and nine-patches a StyleBoxTexture can show ----

	// A StyleBoxFlat clamps a corner radius to the box, so a radius this large is the half-height of any box: a pill, and with 50% of a
	// square a circle.
	static constexpr int PILL_RADIUS = 9999;

	int corner_radius_px(const BorderRadius &p_radius, int p_line) {
		const Length &h = p_radius.horizontal;
		int result = 0;
		if (h.has_percent()) {
			if (h.calc.is_null() && h.px == 0.0f && h.percent >= 50.0f) {
				result = PILL_RADIUS;
			} else {
				warn(p_line, "a percentage border-radius below 50% (or mixed with a length) has no StyleBoxFlat equivalent, which has no size to take a percentage of: used as 0 (50% and over is a pill, or a circle on a square box)");
			}
		} else {
			result = (int)Math::round(h.is_fixed() ? h.px : 0.0f);
		}
		const Length &v = p_radius.vertical;
		if (v.is_fixed() && !v.has_percent() && h.is_fixed() && !h.has_percent() && Math::abs(v.px - h.px) > 0.5f) {
			warn(p_line, "an elliptical corner (different horizontal and vertical radii) has no StyleBoxFlat equivalent: the horizontal radius is used");
		}
		return result;
	}

	Ref<Texture2D> load_texture(const String &p_url) const {
		if (p_url.is_empty() || !ResourceLoader::exists(p_url)) {
			return Ref<Texture2D>();
		}
		return ResourceLoader::load(p_url);
	}

	// A linear or radial gradient as a texture a StyleBoxTexture stretches over the box. `r_middle` is its colour halfway, for the box
	// that cannot show it. Null (with a warning) for the ones it cannot make.
	Ref<Texture2D> make_gradient_texture(const Gradient &p_gradient, int p_line, Color &r_middle, bool &r_translucent) {
		if (p_gradient.kind == Gradient::CONIC) {
			warn(p_line, "a conic-gradient() has no StyleBox equivalent and is skipped");
			return Ref<Texture2D>();
		}
		if (p_gradient.repeating) {
			warn(p_line, "a repeating gradient has no StyleBox equivalent: drawn once, not repeated");
		}
		Vector<float> offsets;
		Vector<Color> colors;
		bool warned_hint = false;
		bool warned_length = false;
		for (const ColorStop &stop : p_gradient.stops) {
			if (stop.is_hint) {
				if (!warned_hint) {
					warn(p_line, "a colour hint in a gradient has no StyleBox equivalent and is skipped");
					warned_hint = true;
				}
				continue;
			}
			float offset = -1.0f; // Not set.
			if (stop.position.kind == Length::FIXED && stop.position.calc.is_null()) {
				if (stop.position.px != 0.0f) {
					if (!warned_length) {
						warn(p_line, "a gradient stop at a length has no StyleBox equivalent (the box has no size yet): it is placed like a stop with no position");
						warned_length = true;
					}
				} else {
					offset = stop.position.percent / 100.0f;
				}
			}
			offsets.push_back(offset);
			colors.push_back(stop.color);
		}
		if (colors.size() < 2) {
			warn(p_line, "a gradient needs two colour stops to be drawn by a StyleBox: skipped");
			return Ref<Texture2D>();
		}
		// CSS spreads stops with no position evenly between the ones around them, and never lets one go back.
		if (offsets[0] < 0.0f) {
			offsets.write[0] = 0.0f;
		}
		if (offsets[offsets.size() - 1] < 0.0f) {
			offsets.write[offsets.size() - 1] = 1.0f;
		}
		float highest = 0.0f;
		for (int i = 0; i < offsets.size(); i++) {
			if (offsets[i] >= 0.0f) {
				offsets.write[i] = MAX(offsets[i], highest);
				highest = offsets[i];
			}
		}
		for (int i = 1; i < offsets.size() - 1; i++) {
			if (offsets[i] >= 0.0f) {
				continue;
			}
			int next = i;
			while (offsets[next] < 0.0f) {
				next++;
			}
			const float from = offsets[i - 1];
			const float to = offsets[next];
			for (int k = i; k < next; k++) {
				offsets.write[k] = from + (to - from) * float(k - i + 1) / float(next - i + 1);
			}
			i = next;
		}
		// Equal offsets (a hard stop) stay in order.
		for (int i = 1; i < offsets.size(); i++) {
			if (offsets[i] <= offsets[i - 1]) {
				offsets.write[i] = offsets[i - 1] + 0.0001f;
			}
		}
		Ref<GradientResource> resource;
		resource.instantiate();
		resource->set_offsets(offsets);
		resource->set_colors(colors);
		r_middle = resource->get_color_at_offset(0.5f);
		r_translucent = false;
		for (const Color &c : colors) {
			r_translucent = r_translucent || c.a < 1.0f;
		}

		Ref<GradientTexture2D> texture;
		texture.instantiate();
		texture->set_gradient(resource);
		texture->set_width(128);
		texture->set_height(128);
		if (p_gradient.kind == Gradient::LINEAR) {
			// The gradient line of the unit square the box is stretched from. Exact for the four sides and the corners, and a slant
			// on a box that is not square is drawn as in a square (the texture is stretched).
			Vector2 direction;
			float length = 1.0f;
			if (p_gradient.to_corner != 0) {
				direction.x = (p_gradient.to_corner & 2 ? 1.0f : 0.0f) - (p_gradient.to_corner & 8 ? 1.0f : 0.0f);
				direction.y = (p_gradient.to_corner & 4 ? 1.0f : 0.0f) - (p_gradient.to_corner & 1 ? 1.0f : 0.0f);
			} else {
				const float angle = Math::deg_to_rad(p_gradient.angle_deg);
				direction = Vector2(Math::sin(angle), -Math::cos(angle));
				length = Math::abs(direction.x) + Math::abs(direction.y);
				direction *= length;
			}
			const Vector2 centre(0.5f, 0.5f);
			texture->set_fill(GradientTexture2D::FILL_LINEAR);
			texture->set_fill_from(centre - direction * 0.5f);
			texture->set_fill_to(centre + direction * 0.5f);
		} else {
			Vector2 centre(0.5f, 0.5f);
			bool length_position = false;
			for (int i = 0; i < 2; i++) {
				const Length &c = p_gradient.center[i];
				if (c.kind == Length::FIXED && c.calc.is_null() && c.px == 0.0f) {
					centre[i] = c.percent / 100.0f;
				} else {
					length_position = true;
				}
			}
			if (length_position) {
				warn(p_line, "a radial-gradient() centre at a length has no StyleBox equivalent: centred");
			}
			if (p_gradient.radial_size[0].kind != Length::AUTO || p_gradient.radial_size[1].kind != Length::AUTO) {
				warn(p_line, "a radial-gradient() with a size has no StyleBox equivalent: it reaches the farthest corner (or the side the keyword says)");
			}
			if (p_gradient.radial_circle) {
				warn(p_line, "a circular radial-gradient() is drawn as an ellipse the shape of the box by a StyleBox");
			}
			const float near_x = MIN(centre.x, 1.0f - centre.x);
			const float near_y = MIN(centre.y, 1.0f - centre.y);
			const float far_x = MAX(centre.x, 1.0f - centre.x);
			const float far_y = MAX(centre.y, 1.0f - centre.y);
			float radius = 0.0f;
			switch (p_gradient.radial_extent) {
				case 0:
					radius = MIN(near_x, near_y);
					break;
				case 1:
					radius = Math::sqrt(near_x * near_x + near_y * near_y);
					break;
				case 2:
					radius = MAX(far_x, far_y);
					break;
				default:
					radius = Math::sqrt(far_x * far_x + far_y * far_y);
					break;
			}
			texture->set_fill(GradientTexture2D::FILL_RADIAL);
			texture->set_fill_from(centre);
			texture->set_fill_to(centre + Vector2(MAX(radius, 0.001f), 0));
		}
		return texture;
	}

	Ref<StyleBoxTexture> make_texture_box(const Ref<Texture2D> &p_texture, const float p_content[4]) {
		Ref<StyleBoxTexture> box;
		box.instantiate();
		box->set_texture(p_texture);
		box->set_content_margin(SIDE_TOP, p_content[0]);
		box->set_content_margin(SIDE_RIGHT, p_content[1]);
		box->set_content_margin(SIDE_BOTTOM, p_content[2]);
		box->set_content_margin(SIDE_LEFT, p_content[3]);
		return box;
	}

	// border-image: a nine-patch. The slice is the texture margin, the repeat keywords the axis modes, `fill` the centre, the outset the
	// expand margin. What a StyleBoxTexture cannot do (the edges at the border width, a radius, a shadow, a colour behind) is a warning.
	Ref<StyleBox> make_border_image_box(const ComputedStyle &p_style, const float p_border[4], const float p_content[4], bool p_has_shadow, bool p_any_radius, int p_line) {
		const BackgroundLayer &source = p_style.effects().border_image_source;
		if (source.image_kind != BackgroundLayer::IMAGE_URL) {
			warn(p_line, "a border-image-source that is not a url() has no StyleBox equivalent and is skipped");
			return Ref<StyleBox>();
		}
		Ref<Texture2D> texture = load_texture(source.url);
		if (texture.is_null()) {
			warn(p_line, vformat("border-image: '%s' is not a texture that loads: skipped", source.url));
			return Ref<StyleBox>();
		}
		const Size2 size = texture->get_size();
		float slice[4]; // top right bottom left, in pixels of the image
		for (int i = 0; i < 4; i++) {
			const Length &l = p_style.effects().border_image_slice.value[i];
			const float dimension = (i % 2 == 0) ? size.y : size.x;
			slice[i] = CLAMP(l.has_percent() ? dimension * l.percent / 100.0f : l.px, 0.0f, dimension);
		}
		Ref<StyleBoxTexture> box = make_texture_box(texture, p_content);
		box->set_texture_margin(SIDE_TOP, slice[0]);
		box->set_texture_margin(SIDE_RIGHT, slice[1]);
		box->set_texture_margin(SIDE_BOTTOM, slice[2]);
		box->set_texture_margin(SIDE_LEFT, slice[3]);
		box->set_draw_center(p_style.effects().border_image_slice.fill);
		auto axis = [&](uint8_t p_repeat) {
			switch (p_repeat) {
				case 1:
					return StyleBoxTexture::AXIS_STRETCH_MODE_TILE;
				case 2:
					return StyleBoxTexture::AXIS_STRETCH_MODE_TILE_FIT;
				case 3:
					warn(p_line, "border-image-repeat: space has no StyleBox equivalent: tiled (repeat)");
					return StyleBoxTexture::AXIS_STRETCH_MODE_TILE;
				default:
					return StyleBoxTexture::AXIS_STRETCH_MODE_STRETCH;
			}
		};
		box->set_h_axis_stretch_mode(axis(p_style.effects().border_image_repeat_x));
		box->set_v_axis_stretch_mode(axis(p_style.effects().border_image_repeat_y));

		bool edges_differ = false;
		for (int i = 0; i < 4; i++) {
			edges_differ = edges_differ || Math::abs(slice[i] - p_border[i]) > 0.5f;
		}
		if (edges_differ) {
			warn(p_line, "a StyleBoxTexture draws the edges of a border-image at the size of the slice, not the border width: the box is laid out with the border and padding, and the edges are drawn at the slice");
		}
		if (!(p_style.effects().border_image_width == default_border_image_width())) {
			warn(p_line, "border-image-width has no StyleBox equivalent: the edges are drawn at the size of the slice");
		}
		static const Side sides[4] = { SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM, SIDE_LEFT };
		for (int i = 0; i < 4; i++) {
			const BorderImageEdge &outset = p_style.effects().border_image_outset.side[i];
			const float px = outset.kind == BorderImageEdge::NUMBER ? outset.number * p_border[i] : outset.length.px;
			if (px > 0.0f) {
				box->set_expand_margin(sides[i], px);
			}
		}
		if (p_has_shadow || p_any_radius || p_style.background_color.a > 0.0f) {
			warn(p_line, "a border-image is drawn by a StyleBoxTexture, which has no background colour, border-radius or box-shadow: they are not drawn");
		}
		return box;
	}

	Ref<StyleBox> make_stylebox(const Target &p_target, const ThemeItemInfo &p_info, const ComputedStyle &p_style, const Match &p_match) {
		if (!p_style.game().godot_stylebox.is_empty()) {
			if (ResourceLoader::exists(p_style.game().godot_stylebox)) {
				Ref<StyleBox> loaded = ResourceLoader::load(p_style.game().godot_stylebox);
				if (loaded.is_valid()) {
					return loaded;
				}
			}
			warn(p_match.found ? line_of(data.rules[p_match.rule].declarations[p_match.declaration].span.begin) : 1, vformat("-godot-stylebox: '%s' is not a StyleBox resource that loads", p_style.game().godot_stylebox));
		}

		const int line = p_match.found ? line_of(data.rules[p_match.rule].declarations[p_match.declaration].span.begin) : 1;

		float border[4]; // top right bottom left
		float padding[4] = {};
		for (int i = 0; i < 4; i++) {
			border[i] = p_style.border_width[i];
			padding[i] = p_style.padding[i].is_fixed() ? p_style.padding[i].px : 0.0f;
			if (p_style.padding[i].has_percent()) {
				warn(line, "a percentage padding has no Godot equivalent (content margins are pixels): used as 0");
			}
		}
		// The first side with a border gives the border colour: a StyleBoxFlat has one.
		Color border_color = p_style.border_color[0];
		bool border_colors_differ = false;
		bool have_color = false;
		for (int i = 0; i < 4; i++) {
			if (border[i] > 0) {
				if (!have_color) {
					border_color = p_style.border_color[i];
					have_color = true;
				} else if (!(p_style.border_color[i] == border_color)) {
					border_colors_differ = true;
				}
			}
		}
		if (border_colors_differ) {
			warn(line, "the border sides have different colours: a StyleBoxFlat has one border colour, the first side's is used");
		}

		// Separators are a line.
		if (p_target.type == "HSeparator" || p_target.type == "VSeparator") {
			if (p_info.name == "separator") {
				Ref<StyleBoxLine> line_box;
				line_box.instantiate();
				const bool vertical = p_target.type == "VSeparator";
				line_box->set_vertical(vertical);
				Color color = have_color ? border_color : p_style.background_color;
				float thickness = 0.0f;
				for (int i = 0; i < 4; i++) {
					thickness = MAX(thickness, border[i]);
				}
				if (thickness <= 0.0f) {
					thickness = vertical ? p_style.width.px : p_style.height.px;
				}
				line_box->set_color(color);
				line_box->set_thickness(MAX(1, (int)Math::round(thickness)));
				return line_box;
			}
		}

		// One outer shadow is a StyleBoxFlat's own; an inner one, or a second, is what a StyleBoxCss is for.
		const bool has_shadow = !p_style.box_shadow.is_empty();
		bool css_box = false;
		for (const Shadow &sh : p_style.box_shadow) {
			css_box = css_box || sh.inset;
		}
		css_box = css_box || p_style.box_shadow.size() > 1;
		Shadow shadow;
		if (has_shadow) {
			shadow = p_style.box_shadow[0];
		}
		Vector<StyleBoxCss::ShadowSpec> shadow_specs;
		for (const Shadow &sh : p_style.box_shadow) {
			StyleBoxCss::ShadowSpec spec;
			spec.color = sh.color;
			spec.offset = Vector2(sh.offset_x, sh.offset_y);
			spec.blur = MAX(0.0f, sh.blur);
			spec.spread = sh.spread;
			spec.inset = sh.inset;
			shadow_specs.push_back(spec);
		}

		int radius[4]; // top left, top right, bottom right, bottom left
		bool any_radius = false;
		for (int i = 0; i < 4; i++) {
			radius[i] = corner_radius_px(p_style.border_radius[i], line);
			any_radius = any_radius || radius[i] > 0;
		}
		bool any_border = false;
		for (int i = 0; i < 4; i++) {
			any_border = any_border || border[i] > 0;
		}
		const float content[4] = { border[0] + padding[0], border[1] + padding[1], border[2] + padding[2], border[3] + padding[3] };

		if (p_style.effects().border_image_source.image_kind != BackgroundLayer::IMAGE_NONE) {
			Ref<StyleBox> nine_patch = make_border_image_box(p_style, border, content, has_shadow, any_radius, line);
			if (nine_patch.is_valid()) {
				return nine_patch;
			}
		}

		// A gradient or an image is a StyleBoxTexture stretched over a box that has no border, corners or shadow of its own; with them
		// it cannot be drawn, and the box keeps its shape and the colour behind it.
		Color background = p_style.background_color;
		const BackgroundLayer *image_layer = nullptr;
		int image_layers = 0;
		for (const BackgroundLayer &layer : p_style.background_layers) {
			if (layer.image_kind != BackgroundLayer::IMAGE_NONE) {
				image_layer = image_layer ? image_layer : &layer;
				image_layers++;
			}
		}
		// A box with a border, rounded corners or a shadow cannot be a StyleBoxTexture: its gradients and images are drawn by a
		// StyleBoxCss over the colour, every layer of them, bottom first.
		Vector<Ref<Texture2D>> layer_textures;
		const bool shaped = any_border || any_radius || has_shadow;
		if (image_layers > 0 && (css_box || shaped)) {
			for (const BackgroundLayer &layer : p_style.background_layers) {
				Ref<Texture2D> texture;
				Color middle;
				bool translucent = false;
				if (layer.image_kind == BackgroundLayer::IMAGE_NONE) {
					continue;
				} else if (layer.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
					texture = make_gradient_texture(layer.gradient, line, middle, translucent);
				} else if (layer.image_kind == BackgroundLayer::IMAGE_URL) {
					texture = load_texture(layer.url);
					if (texture.is_null()) {
						warn(line, vformat("background image: '%s' is not a texture that loads: skipped", layer.url));
					} else if (!(layer.size_keyword == 0 && layer.size[0].kind == Length::FIXED && layer.size[1].kind == Length::FIXED && layer.size[0].px == 0.0f && layer.size[1].px == 0.0f && layer.size[0].percent == 100.0f && layer.size[1].percent == 100.0f)) {
						warn(line, "a StyleBox cannot place, size or tile a background image (only background-size: 100% 100%): it is stretched over the whole padding box");
					}
				} else {
					warn(line, "a shader() background has no StyleBox equivalent and is skipped");
				}
				if (texture.is_valid()) {
					layer_textures.push_back(texture);
				}
			}
			css_box = css_box || !layer_textures.is_empty();
		} else {
			if (image_layers > 1) {
				warn(line, "more than one background image or gradient: a StyleBox shows one, only the top one is used");
			}
			if (image_layer) {
				Ref<Texture2D> texture;
				Color middle;
				bool translucent = false;
				if (image_layer->image_kind == BackgroundLayer::IMAGE_GRADIENT) {
					texture = make_gradient_texture(image_layer->gradient, line, middle, translucent);
				} else if (image_layer->image_kind == BackgroundLayer::IMAGE_URL) {
					texture = load_texture(image_layer->url);
					if (texture.is_null()) {
						warn(line, vformat("background image: '%s' is not a texture that loads: skipped", image_layer->url));
					}
				} else {
					warn(line, "a shader() background has no StyleBox equivalent and is skipped");
				}
				if (texture.is_valid()) {
					// A box with no border, corners or shadow: the texture is the box.
					const bool full = image_layer->size_keyword == 0 && image_layer->size[0].kind == Length::FIXED && image_layer->size[1].kind == Length::FIXED && image_layer->size[0].px == 0.0f && image_layer->size[1].px == 0.0f && image_layer->size[0].percent == 100.0f && image_layer->size[1].percent == 100.0f;
					if (image_layer->image_kind == BackgroundLayer::IMAGE_URL) {
						if (!full) {
							warn(line, "a StyleBox cannot place, size or tile a background image (only background-size: 100% 100%): it is stretched over the whole box");
						}
						if (background.a > 0.0f) {
							warn(line, "the background colour behind a background image is not drawn by a StyleBoxTexture");
						}
					} else if (background.a > 0.0f && translucent) {
						warn(line, "the background colour behind a translucent gradient is not drawn by a StyleBoxTexture");
					}
					return make_texture_box(texture, content);
				}
			}
		}

		if (background.a <= 0.0f && !any_border && !has_shadow && !css_box) {
			Ref<StyleBoxEmpty> empty;
			empty.instantiate();
			empty->set_content_margin(SIDE_TOP, content[0]);
			empty->set_content_margin(SIDE_RIGHT, content[1]);
			empty->set_content_margin(SIDE_BOTTOM, content[2]);
			empty->set_content_margin(SIDE_LEFT, content[3]);
			return empty;
		}

		Ref<StyleBoxFlat> flat;
		flat.instantiate();
		flat->set_bg_color(background);
		flat->set_border_width(SIDE_TOP, (int)Math::round(border[0]));
		flat->set_border_width(SIDE_RIGHT, (int)Math::round(border[1]));
		flat->set_border_width(SIDE_BOTTOM, (int)Math::round(border[2]));
		flat->set_border_width(SIDE_LEFT, (int)Math::round(border[3]));
		flat->set_border_color(border_color);
		static const Corner corners[4] = { CORNER_TOP_LEFT, CORNER_TOP_RIGHT, CORNER_BOTTOM_RIGHT, CORNER_BOTTOM_LEFT };
		for (int i = 0; i < 4; i++) {
			flat->set_corner_radius(corners[i], radius[i]);
		}
		flat->set_content_margin(SIDE_TOP, content[0]);
		flat->set_content_margin(SIDE_RIGHT, content[1]);
		flat->set_content_margin(SIDE_BOTTOM, content[2]);
		flat->set_content_margin(SIDE_LEFT, content[3]);
		if (has_shadow && !css_box) {
			flat->set_shadow_color(shadow.color);
			flat->set_shadow_size((int)Math::round(MAX(0.0f, shadow.blur + MAX(0.0f, shadow.spread))));
			flat->set_shadow_offset(Vector2(shadow.offset_x, shadow.offset_y));
		}
		apply_flat_extras(flat, p_style);
		if (css_box) {
			Ref<StyleBoxCss> box;
			box.instantiate();
			box->set_base(flat);
			box->set_shadows(shadow_specs);
			box->set_layers(layer_textures);
			return box;
		}
		return flat;
	}

	static const CssTokenList *custom(const ComputedStyle &p_style, const char *p_name) {
		if (p_style.custom_properties.is_null()) {
			return nullptr;
		}
		return p_style.custom_properties->get(StringName(p_name));
	}

	// The StyleBoxFlat properties CSS has no word for, as custom properties: --godot-corner-detail, --godot-anti-aliasing,
	// --godot-anti-aliasing-size, --godot-skew (x y), --godot-draw-center, --godot-border-blend, --godot-expand-margin (1 to 4 lengths).
	void apply_flat_extras(const Ref<StyleBoxFlat> &p_flat, const ComputedStyle &p_style) {
		float v = 0.0f;
		if (const CssTokenList *t = custom(p_style, "--godot-corner-detail")) {
			if (_single_length(*t, v)) {
				p_flat->set_corner_detail(CLAMP((int)v, 1, 20));
			}
		}
		if (const CssTokenList *t = custom(p_style, "--godot-anti-aliasing")) {
			CssTokenList tt = _trimmed(*t);
			if (tt.size() == 1 && tt[0].type == CSS_TOKEN_IDENT) {
				p_flat->set_anti_aliased(tt[0].value != "false" && tt[0].value != "off" && tt[0].value != "none");
			}
		}
		if (const CssTokenList *t = custom(p_style, "--godot-anti-aliasing-size")) {
			if (_single_length(*t, v)) {
				p_flat->set_aa_size(v);
			}
		}
		if (const CssTokenList *t = custom(p_style, "--godot-draw-center")) {
			CssTokenList tt = _trimmed(*t);
			if (tt.size() == 1 && tt[0].type == CSS_TOKEN_IDENT) {
				p_flat->set_draw_center(tt[0].value != "false" && tt[0].value != "off" && tt[0].value != "none");
			}
		}
		if (const CssTokenList *t = custom(p_style, "--godot-border-blend")) {
			CssTokenList tt = _trimmed(*t);
			if (tt.size() == 1 && tt[0].type == CSS_TOKEN_IDENT) {
				p_flat->set_border_blend(tt[0].value == "true" || tt[0].value == "on");
			}
		}
		if (const CssTokenList *t = custom(p_style, "--godot-skew")) {
			Vector<float> n;
			for (const CssToken &tok : *t) {
				float px = 0.0f;
				if (tok.type != CSS_TOKEN_WHITESPACE && _length_px(tok, px)) {
					n.push_back(px);
				}
			}
			if (n.size() == 1) {
				p_flat->set_skew(Vector2(n[0], 0));
			} else if (n.size() >= 2) {
				p_flat->set_skew(Vector2(n[0], n[1]));
			}
		}
		if (const CssTokenList *t = custom(p_style, "--godot-expand-margin")) {
			Vector<float> n;
			for (const CssToken &tok : *t) {
				float px = 0.0f;
				if (tok.type != CSS_TOKEN_WHITESPACE && _length_px(tok, px)) {
					n.push_back(px);
				}
			}
			if (!n.is_empty()) {
				// CSS order: top right bottom left.
				const float top = n[0];
				const float right = n.size() > 1 ? n[1] : top;
				const float bottom = n.size() > 2 ? n[2] : top;
				const float left = n.size() > 3 ? n[3] : right;
				p_flat->set_expand_margin_individual(left, top, right, bottom);
			}
		}
	}

	// ---- Items ----

	void add_item(Theme::DataType p_kind, const String &p_type, const String &p_name, const Variant &p_value, const Theme::ItemLink &p_link) {
		// The cascade has already decided: a later write for the same item is the same answer or a more specific one.
		// A later writer of the same item replaces the earlier one (the cascade's order of strength).
		const String key = itos((int)p_kind) + "|" + p_type + "|" + p_name;
		if (const int *at = item_index.getptr(key)) {
			Theme::StylesheetItem &item = out.items.write[*at];
			item.value = p_value;
			item.link = p_link;
			return;
		}
		Theme::StylesheetItem item;
		item.data_type = p_kind;
		item.theme_type = p_type;
		item.name = p_name;
		item.value = p_value;
		item.link = p_link;
		item_index[key] = out.items.size();
		out.items.push_back(item);
	}

	void evaluate_target(const Target &p_target) {
		const Vector<ThemeItemInfo> items = ThemeStylesheet::get_items(p_target.type);
		const Probe *plain = find_probe(p_target, 0, String());

		if (!p_target.klass.is_empty()) {
			Theme::StylesheetVariation v;
			v.name = p_target.theme_type;
			v.base = p_target.type;
			// The first rule that names the class.
			for (int i = 0; i < rules.size(); i++) {
				if (rules[i].style && rules[i].classes.has(p_target.klass) && rules[i].types.has(p_target.type)) {
					v.link.line = line_of(data.rules[i].prelude_span.begin);
					v.link.path = path_of_line(v.link.line);
					v.link.line = local_line(v.link.line);
					v.link.selector = text_of(data.rules[i].prelude_span);
					break;
				}
			}
			out.variations.push_back(v);
		}

		// Weakest first, the last writer wins: --Type-item (apply_variables, before this), --item in a rule, a declaration,
		// then Type[item="name"].
		if (plain) {
			if (const ComputedStyle *plain_style = style.get(dom, plain->node)) {
				apply_custom_items(p_target, items, *plain, *plain_style);
				apply_gap_constants(p_target, items, *plain, *plain_style);
			}
		}
		for (const ThemeItemInfo &info : items) {
			const bool explicit_item = uses_item_attribute;
			// The friendly way (Type:state) for the primary items, then the exact one (Type[item="name"]); the exact one wins.
			for (int pass = 0; pass < 2; pass++) {
				if (pass == 0 && !info.primary) {
					continue;
				}
				if (pass == 1 && !explicit_item) {
					continue;
				}
				const Probe *probe = pass == 0 ? find_probe(p_target, info.states, String()) : find_probe(p_target, 0, info.name);
				if (!probe) {
					continue;
				}
				const ComputedStyle *cs = style.get(dom, probe->node);
				if (!cs) {
					continue;
				}
				switch (info.data_type) {
					case Theme::DATA_TYPE_STYLEBOX: {
						// The focus box is drawn over the others: only a rule that names :focus makes one.
						const Match m = find_match(p_target, *probe, CAT_BOX, pass == 0 && info.name == "focus");
						if (m.found) {
							add_item(Theme::DATA_TYPE_STYLEBOX, p_target.theme_type, info.name, make_stylebox(p_target, info, *cs, m), link_of(m));
						}
					} break;
					case Theme::DATA_TYPE_COLOR: {
						const Match m = find_match(p_target, *probe, CAT_COLOR);
						if (m.found) {
							add_item(Theme::DATA_TYPE_COLOR, p_target.theme_type, info.name, cs->color, link_of(m));
							break;
						}
						// The text outline.
						if (pass == 0 && info.name == "font_outline_color") {
							// Reached by [item] or the custom property; the text-stroke colour is not read here.
						}
					} break;
					case Theme::DATA_TYPE_FONT: {
						const Match m = find_match(p_target, *probe, CAT_FAMILY);
						if (m.found && !cs->font_family.is_empty()) {
							Ref<Font> font = values.make_font(cs->font_family, cs->font_weight, cs->font_style != FONT_STYLE_NORMAL, (int)Math::round(cs->font_stretch));
							if (font.is_valid()) {
								add_item(Theme::DATA_TYPE_FONT, p_target.theme_type, info.name, font, link_of(m));
							}
						}
					} break;
					case Theme::DATA_TYPE_FONT_SIZE: {
						const Match m = find_match(p_target, *probe, CAT_SIZE);
						if (m.found) {
							add_item(Theme::DATA_TYPE_FONT_SIZE, p_target.theme_type, info.name, (int)Math::round(cs->font_size), link_of(m));
						}
					} break;
					default:
						break;
				}
			}
		}
		// After the items above, which would give the selected text the plain text colour; the exact item name still wins.
		apply_text_extras(p_target, items, plain);
	}

	// The text outline (-webkit-text-stroke: outline_size and font_outline_color), the caret (caret-color: caret_color) and the selected
	// text (::selection: selection_color from its background, font_selected_color from its colour), for the types that have those
	// items. The outline is read from the rule with no state (an item per type, not per state); the caret from :focus when a rule
	// names it, else from the plain rule.
	void apply_text_extras(const Target &p_target, const Vector<ThemeItemInfo> &p_items, const Probe *p_plain) {
		if (!p_plain) {
			return;
		}
		const ComputedStyle *plain_style = style.get(dom, p_plain->node);
		if (!plain_style) {
			return;
		}
		HashSet<String> names;
		for (const ThemeItemInfo &i : p_items) {
			names.insert(i.name);
		}
		// Type[item="name"] is the exact way and wins over the friendly one.
		auto exact = [&](const String &p_item, Category p_category) {
			if (!uses_item_attribute) {
				return false;
			}
			const Probe *probe = find_probe(p_target, 0, p_item);
			return probe && find_match(p_target, *probe, p_category).found;
		};

		const Match width = find_match(p_target, *p_plain, CAT_STROKE_WIDTH);
		const Match stroke_color = find_match(p_target, *p_plain, CAT_STROKE_COLOR);
		if (width.found || stroke_color.found) {
			if (names.has("outline_size")) {
				add_item(Theme::DATA_TYPE_CONSTANT, p_target.theme_type, "outline_size", (int)Math::round(plain_style->text_stroke_width), link_of(width.found ? width : stroke_color));
			}
			if (names.has("font_outline_color") && !exact("font_outline_color", CAT_COLOR)) {
				add_item(Theme::DATA_TYPE_COLOR, p_target.theme_type, "font_outline_color", plain_style->stroke_color(), link_of(stroke_color.found ? stroke_color : width));
			}
			if (!names.has("outline_size") && !names.has("font_outline_color")) {
				const Match &m = width.found ? width : stroke_color;
				warn(line_of(data.rules[m.rule].declarations[m.declaration].span.begin), vformat("%s has no text outline items: -webkit-text-stroke is ignored", p_target.type));
			}
		}

		if (names.has("caret_color")) {
			const Probe *focus = find_probe(p_target, THEME_STATE_FOCUS, String());
			Match m;
			const ComputedStyle *cs = nullptr;
			if (focus) {
				m = find_match(p_target, *focus, CAT_CARET);
				cs = m.found ? style.get(dom, focus->node) : nullptr;
			}
			if (!m.found) {
				m = find_match(p_target, *p_plain, CAT_CARET);
				cs = plain_style;
			}
			if (m.found && cs && !cs->inherited_ui().caret_auto) {
				add_item(Theme::DATA_TYPE_COLOR, p_target.theme_type, "caret_color", cs->inherited_ui().caret_color, link_of(m));
			}
		}

		if (names.has("selection_color") || names.has("font_selected_color")) {
			const ComputedStyle *selected = style.get_pseudo(p_plain->node, PSEUDO_ELEMENT_SELECTION);
			if (selected) {
				const Match background = find_match(p_target, *p_plain, CAT_SELECTION_BACKGROUND, false, PSEUDO_ELEMENT_SELECTION);
				const Match text = find_match(p_target, *p_plain, CAT_COLOR, false, PSEUDO_ELEMENT_SELECTION);
				if (background.found && names.has("selection_color")) {
					add_item(Theme::DATA_TYPE_COLOR, p_target.theme_type, "selection_color", selected->background_color, link_of(background));
				}
				if (text.found && names.has("font_selected_color") && !exact("font_selected_color", CAT_COLOR)) {
					add_item(Theme::DATA_TYPE_COLOR, p_target.theme_type, "font_selected_color", selected->color, link_of(text));
				}
			}
		}
	}

	// gap and padding as the constants a container reads, so one rule sizes a native container and a page's.
	void apply_gap_constants(const Target &p_target, const Vector<ThemeItemInfo> &p_items, const Probe &p_probe, const ComputedStyle &p_style) {
		HashSet<String> names;
		for (const ThemeItemInfo &i : p_items) {
			if (i.data_type == Theme::DATA_TYPE_CONSTANT) {
				names.insert(i.name);
			}
		}
		const Match gap = find_match(p_target, p_probe, CAT_GAP);
		if (gap.found) {
			auto px = [](const Length &l) { return (int)Math::round(l.is_fixed() ? l.px : 0.0f); };
			const Theme::ItemLink link = link_of(gap);
			if (names.has("separation")) {
				add_item(Theme::DATA_TYPE_CONSTANT, p_target.theme_type, "separation", px(p_style.column_gap.kind == Length::NORMAL ? p_style.row_gap : p_style.column_gap), link);
			}
			if (names.has("h_separation")) {
				add_item(Theme::DATA_TYPE_CONSTANT, p_target.theme_type, "h_separation", px(p_style.column_gap), link);
			}
			if (names.has("v_separation")) {
				add_item(Theme::DATA_TYPE_CONSTANT, p_target.theme_type, "v_separation", px(p_style.row_gap), link);
			}
		}
		if (p_target.type == "MarginContainer" && names.has("margin_left")) {
			const Match pad = find_match(p_target, p_probe, CAT_BOX);
			if (pad.found) {
				const Theme::ItemLink link = link_of(pad);
				static const char *const sides[4] = { "margin_top", "margin_right", "margin_bottom", "margin_left" };
				for (int i = 0; i < 4; i++) {
					add_item(Theme::DATA_TYPE_CONSTANT, p_target.theme_type, sides[i], (int)Math::round(p_style.padding[i].is_fixed() ? p_style.padding[i].px : 0.0f), link);
				}
			}
		}
	}

	// `--name: value` inside a rule for the type.
	void apply_custom_items(const Target &p_target, const Vector<ThemeItemInfo> &p_items, const Probe &p_probe, const ComputedStyle &p_style) {
		if (p_style.custom_properties.is_null()) {
			return;
		}
		HashMap<String, Theme::DataType> kinds;
		for (const ThemeItemInfo &i : p_items) {
			kinds[i.name] = i.data_type;
		}
		Vector<MatchedDeclaration> matched = engine.get_matched_declarations(dom, p_probe.node);
		for (const MatchedDeclaration &md : matched) {
			if (!md.sheet || md.sheet != &data || md.rule_index < 0 || md.rule_index >= rules.size() || md.declaration_index < 0 || md.overridden) {
				continue;
			}
			const RuleInfo &ri = rules[md.rule_index];
			if (!ri.style || !ri.has_type || ri.explicit_item || !ri.types.has(p_target.type)) {
				continue;
			}
			if (p_target.klass.is_empty() ? !ri.plain : !ri.classes.has(p_target.klass)) {
				continue;
			}
			const CssRule &rule = data.rules[md.rule_index];
			if (md.declaration_index >= rule.declarations.size()) {
				continue;
			}
			const String name = String(rule.declarations[md.declaration_index].name);
			if (!name.begins_with("--")) {
				continue;
			}
			const String item = name.substr(2).replace("-", "_");
			const Theme::DataType *kind = kinds.getptr(item);
			if (!kind) {
				continue; // A variable of its own, not an item.
			}
			const CssTokenList *tokens = p_style.custom_properties->get(StringName(name));
			if (!tokens) {
				continue;
			}
			Match m;
			m.found = true;
			m.rule = md.rule_index;
			m.declaration = md.declaration_index;
			set_from_tokens(*kind, p_target.theme_type, item, *tokens, link_of(m));
		}
	}

	void set_from_tokens(Theme::DataType p_kind, const String &p_type, const String &p_item, const CssTokenList &p_tokens, const Theme::ItemLink &p_link) {
		Variant value;
		String why;
		if (!values.build(p_kind, p_tokens, value, why)) {
			warn_file(p_link.path, p_link.line, vformat("%s: '%s' %s", p_link.declaration.is_empty() ? p_item : p_link.declaration.get_slicec(':', 0).strip_edges(), css_serialize_tokens(_trimmed(p_tokens)), why));
			return;
		}
		add_item(p_kind, p_type, p_item, value, p_link);
	}

	// `--Type-item: value` in any rule (usually :root), through the variable index.
	void apply_variables(const StylesheetVariableIndex &p_index, const StylesheetFileScan &p_scan, const String &p_index_path) {
		const ComputedStyle *root_style = style.get(dom, dom.get_document_element());
		HashSet<String> done;
		const TypeUniverse &uni = _universe();
		for (const StylesheetVariable &v : p_scan.variables) {
			// An @property's initial-value is the variable's default for the index, not a declaration of the theme's.
			if (v.initial_value || done.has(v.name)) {
				continue;
			}
			done.insert(v.name);

			// What the root element computes is the answer where a condition of the sheet (a variant, a media query) decides it; a
			// variable only a variant that is not in force gives is not there; any other is the index's (a class's, say).
			CssTokenList tokens;
			bool from_root = false;
			if (root_style && root_style->custom_properties.is_valid()) {
				if (const CssTokenList *computed = root_style->custom_properties->get(StringName(v.name))) {
					tokens = *computed;
					from_root = true;
				}
			}
			if (!from_root) {
				if (conditional_vars.has(v.name) || !p_index.resolve_tokens(v.name, p_index_path, tokens)) {
					continue;
				}
			}
			out.variables[v.name] = ThemeStylesheet::tokens_to_variant(tokens);
			out.variable_texts[v.name] = css_serialize_tokens(_trimmed(tokens));

			const String rest = v.name.substr(2);
			const int dash = rest.find_char('-');
			if (dash <= 0) {
				continue;
			}
			const String type = rest.substr(0, dash);
			const String item = rest.substr(dash + 1).replace("-", "_");
			if (item.is_empty()) {
				continue;
			}
			String base_type;
			bool known = false;
			if (const String *canonical = uni.lower_to_type.getptr(type.to_lower())) {
				if (*canonical == type) {
					known = true;
					base_type = type;
				}
			}
			if (variation_names.has(type)) {
				known = true;
				base_type = variation_base[type];
			}
			const bool custom_type = !known && type.length() > 0 && is_ascii_upper_case(type[0]);
			if (!known && !custom_type) {
				continue;
			}
			Theme::DataType kind;
			const HashMap<String, Theme::DataType> *kinds = uni.kinds.getptr(base_type.is_empty() ? type : base_type);
			const Theme::DataType *found = kinds ? kinds->getptr(item) : nullptr;
			Theme::ItemLink link;
			link.path = path_of_line(v.line);
			link.line = local_line(v.line);
			link.selector = v.selector;
			link.declaration = v.name + ": " + v.value_text;
			if (found) {
				kind = *found;
			} else {
				// An item the default theme does not have: the value says what it is.
				Color c;
				float px = 0.0f;
				if (StylesheetVariables::parse_color(tokens, c)) {
					kind = Theme::DATA_TYPE_COLOR;
				} else if (_single_length(tokens, px)) {
					kind = item.ends_with("_size") ? Theme::DATA_TYPE_FONT_SIZE : Theme::DATA_TYPE_CONSTANT;
				} else {
					Ref<Resource> res = values.load_url(tokens);
					if (Object::cast_to<Texture2D>(res.ptr())) {
						kind = Theme::DATA_TYPE_ICON;
					} else if (Object::cast_to<AudioStream>(res.ptr())) {
						kind = Theme::DATA_TYPE_SOUND;
					} else if (Object::cast_to<StyleBox>(res.ptr())) {
						kind = Theme::DATA_TYPE_STYLEBOX;
					} else if (Object::cast_to<Font>(res.ptr())) {
						kind = Theme::DATA_TYPE_FONT;
					} else {
						warn(v.line, vformat("%s: cannot tell which kind of theme item '%s' of %s is from this value", v.name, item, type));
						continue;
					}
				}
			}
			set_from_tokens(kind, type, item, tokens, link);
		}
	}

	// ---- Unmapped declarations ----

	void warn_unmapped() {
		for (int i = 0; i < rules.size(); i++) {
			const RuleInfo &ri = rules[i];
			if (!ri.style || !ri.has_type) {
				continue;
			}
			const CssRule &rule = data.rules[i];
			if (ri.other_pseudo_element && !ri.selection) {
				warn(line_of(rule.prelude_span.begin), vformat("a pseudo-element other than ::selection has no theme item: the rule '%s' is ignored by the Theme", text_of(rule.prelude_span)));
				continue;
			}
			if (ri.selection) {
				for (const String &type : ri.types) {
					bool has_items = false;
					for (const ThemeItemInfo &info : ThemeStylesheet::get_items(type)) {
						has_items = has_items || info.name == "selection_color" || info.name == "font_selected_color";
					}
					if (!has_items) {
						warn(line_of(rule.prelude_span.begin), vformat("%s has no selection items (selection_color, font_selected_color): '%s' is ignored", type, text_of(rule.prelude_span)));
					}
				}
			}
			for (const CssDeclaration &d : rule.declarations) {
				const String name = String(d.name);
				if (ri.selection) {
					if (name != "color" && name != "background" && name != "background-color" && !name.begins_with("--")) {
						warn(line_of(d.span.begin), vformat("only color and background-color are read inside ::selection: '%s' is ignored (rule '%s')", name, text_of(rule.prelude_span)));
					}
					continue;
				}
				if (ri.names_state && (name == "-webkit-text-stroke" || name == "-webkit-text-stroke-width" || name == "-webkit-text-stroke-color")) {
					warn(line_of(d.span.begin), vformat("the text outline is one item per type, not per state: '%s' is ignored in the rule '%s'", name, text_of(rule.prelude_span)));
					continue;
				}
				if (ri.names_state && !ri.names_focus && name == "caret-color") {
					warn(line_of(d.span.begin), vformat("caret-color is read from a rule with no state or one that names :focus: it is ignored in the rule '%s'", text_of(rule.prelude_span)));
					continue;
				}
				if (_is_mapped_property(name)) {
					continue;
				}
				warn(line_of(d.span.begin), vformat("'%s' has no theme item equivalent and is ignored by the Theme (rule '%s')", name, text_of(rule.prelude_span)));
			}
		}
	}

	// ---- The whole thing ----

	void run() {
		struct ScaleScope {
			float previous;
			explicit ScaleScope(float p_scale) :
					previous(g_resolve_root_font_scale) {
				g_resolve_root_font_scale = CLAMP(p_scale, 0.25f, 4.0f);
			}
			~ScaleScope() { g_resolve_root_font_scale = previous; }
		} scale_scope(out.root_font_scale);

		// Parse errors are the sheet's own.
		for (const String &e : data.errors) {
			out.warnings.push_back(path + ":" + e);
		}

		line_starts.push_back(0);
		for (int i = 0; i < data.source.length(); i++) {
			if (data.source[i] == '\n') {
				line_starts.push_back(i + 1);
			}
		}

		// Variables first: they are the same answer for any rule.
		const String index_path = path.is_empty() ? String("<theme stylesheet>") : path;
		// (scan_text() parses the text a third time; the rules of the parse that is held are what it would find)
		StylesheetFileScan scan;
		if (ThemeStylesheet::merge_overrides_without_parse && !StylesheetVariables::is_html_path(index_path)) {
			Vector<StylesheetVariables::ParsedSheet> parsed;
			parsed.push_back({ &data, 0 });
			scan = StylesheetVariables::scan_parsed(data.source, index_path, parsed);
		} else {
			scan = StylesheetVariables::scan_text(data.source, index_path);
		}
		if (!out.variable_overrides.is_empty()) {
			// A value set at runtime is the only declaration of its name the index sees: the rule the sheet appended wins over a
			// declaration in the rule that uses it, which the index would otherwise prefer.
			Vector<StylesheetVariable> kept;
			for (int i = 0; i < scan.variables.size(); i++) {
				bool later = false;
				if (out.variable_overrides.has(scan.variables[i].name)) {
					for (int j = i + 1; j < scan.variables.size(); j++) {
						later = later || scan.variables[j].name == scan.variables[i].name;
					}
				}
				if (!later) {
					kept.push_back(scan.variables[i]);
				}
			}
			scan.variables = kept;
		}
		StylesheetVariableIndex index;
		index.set_file(scan);
		index.resolve();

		rules.resize(data.rules.size());
		for (int i = 0; i < data.rules.size(); i++) {
			rules.write[i] = _analyse_rule(data.rules[i]);
			if (rules[i].style) {
				for (const Selector &sel : data.rules[i].selectors.selectors) {
					for (const CompoundSelector &c : sel.compounds) {
						for (const SimpleSelector &s : c.simple) {
							if (_is_item_attribute(s)) {
								uses_item_attribute = true;
							}
						}
					}
				}
			}
			if (rules[i].root) {
				has_root_font = true;
			}
		}

		collect_targets();
		collect_variants();
		// A runtime variable moved and the sheet is the one the last resolve was made of: only the targets it can reach are made again.
		if (reuse && reuse->previous && !reuse->changed.is_empty()) {
			HashSet<String> types;
			HashSet<String> classes;
			bool all = false;
			affected_targets(reuse->changed, types, classes, all);
			if (!all) {
				for (Target &t : targets) {
					t.reused = reuse->previous->targets.has(t.theme_type) && !types.has(t.type) && !(!t.klass.is_empty() && classes.has(t.klass));
				}
			}
		}

		// The stand-in document.
		html_parse_document("<!DOCTYPE html><html><head></head><body></body></html>", dom);
		if (!out.variant.is_empty()) {
			dom.set_attribute(dom.get_document_element(), "data-theme", out.variant);
		}
		build_probes();
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry entry;
		entry.sheet = &data;
		sheets.push_back(entry);
		engine.set_sheets(sheets);
		engine.set_user_agent_sheet_enabled(false);
		engine.set_document_base_path(path);
		MediaEnvironment env;
		if (out.color_scheme >= 0) {
			env.prefers_dark = out.color_scheme == 1;
		}
		if (out.contrast >= 0) {
			env.prefers_contrast = out.contrast;
		}
		env.text_scale = CLAMP(out.root_font_scale, 0.25f, 4.0f);
		env.allow_hdr_colors = true;
		engine.set_environment(env);
		engine.update(dom, style, true);
		apply_variables(index, scan, index_path);
		HashMap<String, Vector<String>> own_warnings;
		for (const Target &t : targets) {
			if (t.reused) {
				const TargetResult &kept = reuse->previous->targets[t.theme_type];
				for (const Theme::StylesheetItem &item : kept.items) {
					add_item(item.data_type, String(item.theme_type), String(item.name), item.value, item.link);
				}
				if (kept.has_variation) {
					out.variations.push_back(kept.variation);
				}
				for (const String &w : kept.warnings) {
					if (!warned.has(w)) {
						warned.insert(w);
						out.warnings.push_back(w);
					}
				}
				own_warnings[t.theme_type] = kept.warnings;
				continue;
			}
			const int before = out.warnings.size();
			evaluate_target(t);
			Vector<String> mine;
			for (int i = before; i < out.warnings.size(); i++) {
				mine.push_back(out.warnings[i]);
			}
			own_warnings[t.theme_type] = mine;
		}
		if (reuse) {
			// What every target made, for the next resolve.
			HashMap<String, TargetResult> &kept = reuse->captured.targets;
			for (const Target &t : targets) {
				TargetResult &r = kept[t.theme_type];
				r.warnings = own_warnings[t.theme_type];
				reuse->captured.evaluated += t.reused ? 0 : 1;
				reuse->captured.reused += t.reused ? 1 : 0;
			}
			for (const Theme::StylesheetItem &item : out.items) {
				TargetResult *r = kept.getptr(String(item.theme_type));
				if (r) {
					r->items.push_back(item);
				}
			}
			for (const Theme::StylesheetVariation &v : out.variations) {
				TargetResult *r = kept.getptr(String(v.name));
				if (r) {
					r->has_variation = true;
					r->variation = v;
				}
			}
		}

		apply_root_font();
		warn_unmapped();
	}

	void apply_root_font() {
		if (!has_root_font) {
			return;
		}
		NodeId html = dom.get_document_element();
		NodeId body = dom.get_body();
		const ComputedStyle *cs = style.get(dom, body);
		if (!cs) {
			return;
		}
		// Which of the two rules decided: look at html and body.
		for (NodeId n : { body, html }) {
			Vector<MatchedDeclaration> matched = engine.get_matched_declarations(dom, n);
			Match family, size;
			for (const MatchedDeclaration &md : matched) {
				if (!md.sheet || md.sheet != &data || md.rule_index < 0 || md.declaration_index < 0 || md.rule_index >= rules.size() || md.overridden) {
					continue;
				}
				const CssRule &rule = data.rules[md.rule_index];
				if (md.declaration_index >= rule.declarations.size() || !rules[md.rule_index].root) {
					continue;
				}
				const String name = String(rule.declarations[md.declaration_index].name);
				Match m;
				m.found = true;
				m.rule = md.rule_index;
				m.declaration = md.declaration_index;
				if (_matches_category(name, CAT_FAMILY)) {
					family = m;
				}
				if (_matches_category(name, CAT_SIZE)) {
					size = m;
				}
			}
			if (family.found && out.default_font.is_null() && !cs->font_family.is_empty()) {
				out.default_font = values.make_font(cs->font_family, cs->font_weight, cs->font_style != FONT_STYLE_NORMAL, (int)Math::round(cs->font_stretch));
				out.default_font_link = link_of(family);
			}
			if (size.found && out.default_font_size < 0) {
				out.default_font_size = (int)Math::round(cs->font_size);
				out.default_font_size_link = link_of(size);
			}
		}
	}
};

void ThemeStylesheet::resolve_data(const CssStyleSheetData &p_data, const String &p_path, Theme::StylesheetResult &r_result) {
	Resolver resolver(p_data, p_path, r_result);
	resolver.run();
}

namespace {

constexpr int MAX_THEME_IMPORT_DEPTH = 8;

String resolve_import_path(const String &p_href, const String &p_base_path) {
	String href = p_href.strip_edges();
	if (href.contains("://")) {
		return href;
	}
	if (href.begins_with("/") || p_base_path.is_empty()) {
		return href;
	}
	return p_base_path.get_base_dir().path_join(href).simplify_path();
}

// The text of a sheet with the sheets it @imports in front of it, each one's own imports first (the order the cascade gives them),
// and where every piece came from. Every piece ends with a line break, so a piece always starts a line.
// The conditions after the url of an @import (`layer(a) supports(display: grid) screen and (min-width: 600px)`) as the opening of the
// blocks that hold the imported text, `@layer a {@supports (display: grid) {@media screen and (min-width: 600px) {`, and as many
// closing braces. A Theme reads its sheets as one text, so an import that names a condition is made one by wrapping what it brings in
// the rule that says the same thing; the one cascade then treats it as it treats a page's @import, and the media queries are asked
// of the variant in force each time the sheet resolves. Nothing is wrapped for an import with no condition.
void import_wrapper(const CssRule &p_import, const String &p_source, String &r_open, int &r_closes) {
	const CssTokenList &t = p_import.at().prelude;
	const int n = t.size();
	auto skip_args = [&](int p_open) {
		int depth = 0;
		for (int k = p_open; k < n; k++) {
			if (t[k].type == CSS_TOKEN_FUNCTION || t[k].type == CSS_TOKEN_OPEN_PAREN) {
				depth++;
			} else if (t[k].type == CSS_TOKEN_CLOSE_PAREN && --depth == 0) {
				return k + 1;
			}
		}
		return n;
	};
	auto skip_space = [&](int k) {
		while (k < n && t[k].type == CSS_TOKEN_WHITESPACE) {
			k++;
		}
		return k;
	};
	// The source text of tokens [p_begin, p_end), trimmed of white space.
	auto text_of_tokens = [&](int p_begin, int p_end) {
		p_begin = skip_space(p_begin);
		while (p_end > p_begin && t[p_end - 1].type == CSS_TOKEN_WHITESPACE) {
			p_end--;
		}
		if (p_begin >= p_end) {
			return String();
		}
		const int from = t[p_begin].span.begin;
		const int to = t[p_end - 1].span.end;
		if (from < 0 || to > p_source.length() || to <= from) {
			return String();
		}
		return p_source.substr(from, to - from);
	};
	int k = skip_space(n > 0 && t[0].type == CSS_TOKEN_FUNCTION ? skip_args(0) : 1);
	if (p_import.at().import_has_layer) {
		r_open += p_import.at().import_layer.is_empty() ? String("@layer {") : "@layer " + p_import.at().import_layer + " {";
		r_closes++;
		if (k < n && t[k].type == CSS_TOKEN_IDENT && t[k].value.to_lower() == "layer") {
			k = skip_space(k + 1);
		} else if (k < n && t[k].type == CSS_TOKEN_FUNCTION && t[k].value.to_lower() == "layer") {
			k = skip_space(skip_args(k));
		}
	}
	if (k < n && t[k].type == CSS_TOKEN_FUNCTION && t[k].value.to_lower() == "supports") {
		const int end = skip_args(k);
		String condition = text_of_tokens(k + 1, MAX(k + 1, end - 1));
		int first = skip_space(k + 1);
		// A condition starts with `not`, a parenthesis or a function (selector()); anything else is one declaration: `supports(display: grid)`.
		const bool is_condition = first < n && (t[first].type == CSS_TOKEN_OPEN_PAREN || t[first].type == CSS_TOKEN_FUNCTION || (t[first].type == CSS_TOKEN_IDENT && t[first].value.to_lower() == "not"));
		if (!condition.is_empty()) {
			r_open += "@supports " + (is_condition ? condition : "(" + condition + ")") + " {";
			r_closes++;
		}
		k = skip_space(end);
	}
	const String media = text_of_tokens(k, n);
	if (!media.is_empty()) {
		r_open += "@media " + media + " {";
		r_closes++;
	}
}

// `p_open` and `p_closes` are the wrapper the sheet is being taken in with (its own @import's conditions, and those of every sheet
// above it); they go round every piece of text the sheet brings, on the piece's own first and last lines, so no line moves.
void expand_imports(const Ref<CssStyleSheet> &p_sheet, int p_depth, Vector<String> &r_stack, String &r_text, Vector<Resolver::Segment> &r_segments, Vector<Ref<Resource>> &r_dependencies, Vector<String> &r_warnings, bool p_root, const String &p_open = String(), int p_closes = 0) {
	const CssStyleSheetData &data = p_sheet->get_data();
	for (const int top : data.top_level) {
		const CssRule &rule = data.rules[top];
		if (rule.type != CSS_RULE_IMPORT || rule.at().name.strip_edges().is_empty()) {
			continue;
		}
		const String path = resolve_import_path(rule.at().name, p_sheet->get_path());
		if (p_depth >= MAX_THEME_IMPORT_DEPTH) {
			r_warnings.push_back(vformat("%s: @import '%s' goes more than %d levels deep and is skipped", p_sheet->get_path(), rule.at().name, MAX_THEME_IMPORT_DEPTH));
			continue;
		}
		if (r_stack.has(path)) {
			r_warnings.push_back(vformat("%s: @import '%s' imports itself, directly or through another sheet", p_sheet->get_path(), path));
			continue;
		}
		Ref<CssStyleSheet> imported = ResourceLoader::load(path, "CssStyleSheet");
		if (imported.is_null()) {
			r_warnings.push_back(vformat("%s: @import '%s' could not be loaded", p_sheet->get_path(), path));
			continue;
		}
		r_dependencies.push_back(imported);
		r_stack.push_back(path);
		String open = p_open;
		int closes = p_closes;
		import_wrapper(rule, data.source, open, closes);
		expand_imports(imported, p_depth + 1, r_stack, r_text, r_segments, r_dependencies, r_warnings, false, open, closes);
		r_stack.resize(r_stack.size() - 1);
	}
	Resolver::Segment seg;
	seg.begin = r_text.length();
	seg.path = p_sheet->get_path();
	r_segments.push_back(seg);
	// Each file was parsed on its own, so an @import that came after a rule is already a warning of that file's parse and was dropped
	// (as in Chrome); what the file imported is already in front of its text. The @import rules are blanked out of the text taken
	// in, keeping every offset and line, so the one parse of the merged text never meets an @import after the rules in front of it.
	for (const String &error : data.errors) {
		r_warnings.push_back(p_sheet->get_path() + ":" + error);
	}
	String own = data.source;
	auto blank = [&own](const SourceSpan &p_span) {
		if (p_span.begin < 0 || p_span.end > own.length() || p_span.end <= p_span.begin) {
			return;
		}
		for (int i = p_span.begin; i < p_span.end; i++) {
			if (own[i] != '\n') {
				own[i] = ' ';
			}
		}
	};
	for (const int top : data.top_level) {
		if (data.rules[top].type == CSS_RULE_IMPORT) {
			blank(data.rules[top].span);
		}
	}
	for (const CssDroppedRule &dropped : data.dropped_rules) {
		if (dropped.at_rule && dropped.at_name == StringName("import")) {
			blank(dropped.span);
		}
	}
	r_text += p_open + own;
	if (!own.ends_with("\n")) {
		r_text += "\n";
	}
	if (p_closes > 0) {
		r_text += String("}").repeat(p_closes) + "\n";
	}
	(void)p_root;
}

} // namespace

void ThemeStylesheet::resolve_text(const String &p_css, const String &p_path, Theme::StylesheetResult &r_result) {
	CssStyleSheetData data;
	data.source = p_css;
	data.source_path = p_path;
	css_parse_stylesheet(p_css, data);
	resolve_data(data, p_path, r_result);
}

// What each sheet's last resolve said was wrong with it, for the editor's problem list. Keyed by the sheet's object, and read only for
// sheets that are still there: a Theme that is freed leaves its warnings with the sheet until the sheet goes too.
struct SheetWarnings {
	Mutex mutex;
	HashMap<ObjectID, Vector<String>> by_sheet;
};

static SheetWarnings &sheet_warnings() {
	static SheetWarnings warnings;
	return warnings;
}

void ThemeStylesheet::resolve(const Ref<Resource> &p_sheet, Theme::StylesheetResult &r_result) {
	_resolve(p_sheet, r_result);
	if (p_sheet.is_valid()) {
		SheetWarnings &warnings = sheet_warnings();
		MutexLock lock(warnings.mutex);
		if (r_result.warnings.is_empty()) {
			warnings.by_sheet.erase(p_sheet->get_instance_id());
		} else {
			warnings.by_sheet[p_sheet->get_instance_id()] = r_result.warnings;
		}
	}
}

void ThemeStylesheet::collect_warnings(HashSet<String> &r_warnings) {
	SheetWarnings &warnings = sheet_warnings();
	MutexLock lock(warnings.mutex);
	Vector<ObjectID> gone;
	for (const KeyValue<ObjectID, Vector<String>> &E : warnings.by_sheet) {
		if (!ObjectDB::get_instance(E.key)) {
			gone.push_back(E.key);
			continue;
		}
		for (const String &warning : E.value) {
			r_warnings.insert(warning);
		}
	}
	for (const ObjectID &id : gone) {
		warnings.by_sheet.erase(id);
	}
}

// The last resolve of a sheet, kept on the sheet itself so it goes when the sheet does (a Theme's items hold resources, which must not
// outlive the engine in a static).
class ResolveHolder : public RefCounted {
public:
	SheetResolve resolve;
};

static const SheetResolve *_kept_resolve(const Ref<CssStyleSheet> &p_sheet) {
	const Ref<RefCounted> holder = p_sheet->get_theme_cache();
	return holder.is_valid() ? &static_cast<const ResolveHolder *>(holder.ptr())->resolve : nullptr;
}

static uint64_t _resolve_fingerprint(const String &p_text, const String &p_path, const Theme::StylesheetResult &p_result) {
	const String key = itos((int64_t)p_text.hash64()) + "|" + itos(p_text.length()) + "|" + p_path + "|" + p_result.variant + "|" + itos(p_result.color_scheme) + "|" + itos(p_result.contrast) + "|" + rtos(p_result.root_font_scale);
	return key.hash64();
}

// Before a resolve: when the sheet is the one the last resolve was made of and only runtime variables differ, the resolve builds on it.
static void _prepare_reuse(const Ref<CssStyleSheet> &p_sheet, const String &p_text, const Theme::StylesheetResult &p_result, ResolveReuse &r_reuse) {
	r_reuse.captured.fingerprint = _resolve_fingerprint(p_text, p_sheet->get_path(), p_result);
	r_reuse.captured.overrides = p_result.variable_overrides;
	const SheetResolve *previous = _kept_resolve(p_sheet);
	if (!previous || previous->fingerprint != r_reuse.captured.fingerprint) {
		return;
	}
	for (const KeyValue<String, String> &E : p_result.variable_overrides) {
		const String *before = previous->overrides.getptr(E.key);
		if (!before || *before != E.value) {
			r_reuse.changed.insert(E.key);
		}
	}
	for (const KeyValue<String, String> &E : previous->overrides) {
		if (!p_result.variable_overrides.has(E.key)) {
			r_reuse.changed.insert(E.key);
		}
	}
	// Nothing moved: this is a reload of the same sheet (its resources may have changed), which reads everything again.
	if (!r_reuse.changed.is_empty()) {
		r_reuse.previous_copy = *previous;
		r_reuse.previous = &r_reuse.previous_copy;
	}
}

static void _keep_reuse(const Ref<CssStyleSheet> &p_sheet, const Theme::StylesheetResult &p_result, ResolveReuse &r_reuse) {
	(void)p_result;
	Ref<ResolveHolder> holder;
	holder.instantiate();
	holder->resolve = r_reuse.captured;
	p_sheet->set_theme_cache(holder);
}

ThemeStylesheet::ResolveStats ThemeStylesheet::get_last_resolve_stats(const Ref<Resource> &p_sheet) {
	ResolveStats stats;
	Ref<CssStyleSheet> sheet = p_sheet;
	if (sheet.is_null()) {
		return stats;
	}
	if (const SheetResolve *r = _kept_resolve(sheet)) {
		stats.known = true;
		stats.evaluated = r->evaluated;
		stats.reused = r->reused;
	}
	return stats;
}

bool ThemeStylesheet::merge_overrides_without_parse = true;

// The sheet followed by the rules the variables set at runtime make, without reading the sheet's text again: its own parse is the one
// the CssStyleSheet keeps, and only the few rules of the overrides are parsed and put after it (their places in the text shifted, so a
// warning names the line it did). False: this cannot be told from the text parsed whole (a sheet with errors, where an unclosed block
// would take the overrides in), and the caller parses the text whole.
static bool _merge_overrides(const CssStyleSheetData &p_sheet, const String &p_overrides, CssStyleSheetData &r_merged) {
	if (!ThemeStylesheet::merge_overrides_without_parse || !p_sheet.errors.is_empty()) {
		return false;
	}
	CssStyleSheetData extra;
	css_parse_stylesheet(p_overrides, extra);
	if (extra.rules.size() != 1 || extra.top_level.size() != 1 || !extra.errors.is_empty() || !extra.rules[0].nested_rules.is_empty() || extra.rules[0].type != CSS_RULE_STYLE) {
		return false;
	}
	const int shift = p_sheet.source.length();
	const auto move_span = [shift](SourceSpan &r_span) {
		if (r_span.is_valid()) {
			r_span.begin += shift;
			r_span.end += shift;
		}
	};
	CssRule rule = extra.rules[0];
	move_span(rule.span);
	move_span(rule.prelude_span);
	move_span(rule.block_span);
	for (int i = 0; i < rule.declarations.size(); i++) {
		move_span(rule.declarations.write[i].span);
		move_span(rule.declarations.write[i].value_span);
	}
	r_merged = p_sheet; // (the vectors are shared, not copied)
	r_merged.previous.unref();
	r_merged.revision = 0;
	r_merged.source = p_sheet.source + p_overrides;
	r_merged.top_level.push_back(r_merged.rules.size());
	r_merged.rules.push_back(rule);
	return true;
}

void ThemeStylesheet::_resolve(const Ref<Resource> &p_sheet, Theme::StylesheetResult &r_result) {
	Ref<CssStyleSheet> sheet = p_sheet;
	if (sheet.is_null()) {
		r_result.warnings.push_back(vformat("%s: Theme.stylesheet must be a CssStyleSheet", p_sheet.is_valid() ? p_sheet->get_path() : String()));
		return;
	}
	bool has_imports = false;
	for (const int top : sheet->get_data().top_level) {
		if (sheet->get_data().rules[top].type == CSS_RULE_IMPORT) {
			has_imports = true;
			break;
		}
	}
	// The variables set at runtime read as a last rule of the sheet, `:root { --name: value !important }`, so the sheet's own
	// declarations, the items and the variables derived from them all see the new value. It comes after the text, so the
	// lines of everything the sheet says stay as they are.
	String overrides;
	if (!r_result.variable_overrides.is_empty()) {
		Vector<String> names;
		for (const KeyValue<String, String> &E : r_result.variable_overrides) {
			names.push_back(E.key);
		}
		names.sort();
		overrides = "\n:root {";
		for (const String &name : names) {
			overrides += " " + name + ": " + r_result.variable_overrides[name] + " !important;";
		}
		overrides += " }\n";
	}
	ResolveReuse reuse;
	if (!has_imports) {
		_prepare_reuse(sheet, sheet->get_data().source, r_result, reuse);
		if (overrides.is_empty()) {
			Resolver resolver(sheet->get_data(), sheet->get_path(), r_result);
			resolver.reuse = &reuse;
			resolver.run();
			_keep_reuse(sheet, r_result, reuse);
			return;
		}
		CssStyleSheetData merged;
		if (_merge_overrides(sheet->get_data(), overrides, merged)) {
			merged.source_path = sheet->get_path();
		} else {
			merged = CssStyleSheetData();
			merged.source = sheet->get_data().source + overrides;
			merged.source_path = sheet->get_path();
			css_parse_stylesheet(merged.source, merged);
		}
		Resolver resolver(merged, sheet->get_path(), r_result);
		resolver.reuse = &reuse;
		resolver.run();
		_keep_reuse(sheet, r_result, reuse);
		return;
	}
	// A sheet that @imports others is read as one: the imported rules in front, so the sheet's own win on a tie, as in a page.
	// Warnings and links still name the file and the line a declaration is in.
	Vector<String> stack;
	stack.push_back(sheet->get_path());
	String text;
	Vector<Resolver::Segment> segments;
	Vector<Ref<Resource>> dependencies;
	expand_imports(sheet, 0, stack, text, segments, dependencies, r_result.warnings, true);
	// An edit of an imported sheet is an edit of this one as far as the Theme is concerned: it listens to `changed` of its own.
	// The sheet keeps them alive: a resource nobody holds leaves the cache, and the next load of its file would be another object.
	Array held;
	for (const Ref<Resource> &dependency : dependencies) {
		held.push_back(dependency);
	}
	sheet->set_meta(SNAME("_theme_imports"), held);
	for (const Ref<Resource> &dependency : dependencies) {
		const Callable touch = Callable(sheet.ptr(), SNAME("emit_changed"));
		if (!dependency->is_connected(SNAME("changed"), touch)) {
			dependency->connect(SNAME("changed"), touch);
		}
	}
	_prepare_reuse(sheet, text, r_result, reuse);
	CssStyleSheetData merged;
	merged.source = text + overrides;
	text = merged.source;
	merged.source_path = sheet->get_path();
	css_parse_stylesheet(text, merged);
	Resolver resolver(merged, sheet->get_path(), r_result, segments);
	resolver.reuse = &reuse;
	resolver.run();
	_keep_reuse(sheet, r_result, reuse);
}

void ThemeStylesheet::collect_variants(const CssStyleSheetData &p_data, HashSet<String> &r_names) {
	for (const int top : p_data.top_level) {
		if (top >= 0 && top < p_data.rules.size()) {
			Resolver::collect_variants_in(p_data, top, false, r_names, nullptr);
		}
	}
}

void ThemeStylesheet::install() {
	Theme::stylesheet_resolver = &ThemeStylesheet::resolve;
}

void ThemeStylesheet::uninstall() {
	if (Theme::stylesheet_resolver == &ThemeStylesheet::resolve) {
		Theme::stylesheet_resolver = nullptr;
	}
}

} // namespace HtmlUI
