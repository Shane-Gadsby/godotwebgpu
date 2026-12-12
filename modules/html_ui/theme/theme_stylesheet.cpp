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

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/style_box_line.h"
#include "scene/resources/texture.h"
#include "scene/theme/theme_db.h"

namespace HtmlUI {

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
		const CompoundSelector &subject = sel.compounds[sel.compounds.size() - 1];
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
		"-godot-stylebox", "padding", "-webkit-text-stroke", "-webkit-text-stroke-width", "-webkit-text-stroke-color"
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
	if (p_name.begins_with("background") || p_name.begins_with("border") || p_name.begins_with("padding") || p_name == "box-shadow" || p_name == "-godot-stylebox") {
		return CAT_BOX;
	}
	return CAT_OTHER;
}

static bool _matches_category(const String &p_name, Category p_wanted) {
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
};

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
					if (s.type == SEL_ATTRIBUTE && String(s.name).to_lower() == "data-theme" && (s.attr_op == ATTR_EQUALS || s.attr_op == ATTR_INCLUDES || s.attr_op == ATTR_DASH_MATCH) && !s.value.strip_edges().is_empty()) {
						r_names.insert(s.value.strip_edges());
						found = true;
					}
				}
			}
		}
		return found;
	}

	void collect_variants_of(int p_rule, bool p_conditional) {
		const CssRule &rule = data.rules[p_rule];
		bool conditional = p_conditional;
		if (rule.type == CSS_RULE_MEDIA) {
			conditional = media_variants(rule.prelude, variant_names) || conditional;
		} else if (rule.type == CSS_RULE_STYLE) {
			conditional = selector_variants(rule.selectors, variant_names) || conditional;
			if (conditional) {
				for (const CssDeclaration &d : rule.declarations) {
					if (String(d.name).begins_with("--")) {
						conditional_vars.insert(String(d.name));
					}
				}
			}
		}
		for (int child : rule.child_rules) {
			if (child >= 0 && child < data.rules.size() && child != p_rule) {
				collect_variants_of(child, conditional);
			}
		}
		for (int child : rule.nested_rules) {
			if (child >= 0 && child < data.rules.size() && child != p_rule) {
				collect_variants_of(child, conditional);
			}
		}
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
				const CompoundSelector &subject = sel.compounds[sel.compounds.size() - 1];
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

	void build_probes() {
		for (Target &t : targets) {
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
	Match find_match(const Target &p_target, const Probe &p_probe, Category p_category, bool p_need_focus = false) const {
		Match best;
		const bool explicit_probe = !p_probe.item.is_empty();
		Vector<MatchedDeclaration> matched = engine.get_matched_declarations(dom, p_probe.node);
		for (const MatchedDeclaration &md : matched) {
			if (!md.sheet || md.sheet != &data || md.rule_index < 0 || md.declaration_index < 0 || md.rule_index >= rules.size()) {
				continue;
			}
			const RuleInfo &ri = rules[md.rule_index];
			if (!ri.style || !ri.has_type || ri.explicit_item != explicit_probe) {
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

	Ref<StyleBox> make_stylebox(const Target &p_target, const ThemeItemInfo &p_info, const ComputedStyle &p_style, const Match &p_match) {
		if (!p_style.godot_stylebox.is_empty()) {
			if (ResourceLoader::exists(p_style.godot_stylebox)) {
				Ref<StyleBox> loaded = ResourceLoader::load(p_style.godot_stylebox);
				if (loaded.is_valid()) {
					return loaded;
				}
			}
			warn(p_match.found ? line_of(data.rules[p_match.rule].declarations[p_match.declaration].span.begin) : 1, vformat("-godot-stylebox: '%s' is not a StyleBox resource that loads", p_style.godot_stylebox));
		}

		const int line = p_match.found ? line_of(data.rules[p_match.rule].declarations[p_match.declaration].span.begin) : 1;

		float border[4]; // top right bottom left
		float padding[4];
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

		bool has_shadow = false;
		Shadow shadow;
		for (const Shadow &s : p_style.box_shadow) {
			if (s.inset) {
				warn(line, "an inset box-shadow has no StyleBoxFlat equivalent and is skipped");
				continue;
			}
			if (has_shadow) {
				warn(line, "more than one box-shadow: only the first is used");
				break;
			}
			shadow = s;
			has_shadow = true;
		}
		if (!p_style.background_layers.is_empty()) {
			bool image = false;
			for (const BackgroundLayer &layer : p_style.background_layers) {
				image = image || layer.image_kind != BackgroundLayer::IMAGE_NONE;
			}
			if (image) {
				warn(line, "a background image or gradient has no StyleBoxFlat equivalent and is skipped (use -godot-stylebox: url(...) for a StyleBox resource)");
			}
		}

		bool any_border = false;
		for (int i = 0; i < 4; i++) {
			any_border = any_border || border[i] > 0;
		}
		const float content[4] = { border[0] + padding[0], border[1] + padding[1], border[2] + padding[2], border[3] + padding[3] };

		if (p_style.background_color.a <= 0.0f && !any_border && !has_shadow) {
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
		flat->set_bg_color(p_style.background_color);
		flat->set_border_width(SIDE_TOP, (int)Math::round(border[0]));
		flat->set_border_width(SIDE_RIGHT, (int)Math::round(border[1]));
		flat->set_border_width(SIDE_BOTTOM, (int)Math::round(border[2]));
		flat->set_border_width(SIDE_LEFT, (int)Math::round(border[3]));
		flat->set_border_color(border_color);
		static const Corner corners[4] = { CORNER_TOP_LEFT, CORNER_TOP_RIGHT, CORNER_BOTTOM_RIGHT, CORNER_BOTTOM_LEFT };
		for (int i = 0; i < 4; i++) {
			const BorderRadius &r = p_style.border_radius[i];
			if (r.horizontal.has_percent()) {
				warn(line, "a percentage border-radius has no StyleBoxFlat equivalent: used as 0");
			}
			flat->set_corner_radius(corners[i], (int)Math::round(r.horizontal.is_fixed() ? r.horizontal.px : 0.0f));
		}
		flat->set_content_margin(SIDE_TOP, content[0]);
		flat->set_content_margin(SIDE_RIGHT, content[1]);
		flat->set_content_margin(SIDE_BOTTOM, content[2]);
		flat->set_content_margin(SIDE_LEFT, content[3]);
		if (has_shadow) {
			flat->set_shadow_color(shadow.color);
			flat->set_shadow_size((int)Math::round(MAX(0.0f, shadow.blur + MAX(0.0f, shadow.spread))));
			flat->set_shadow_offset(Vector2(shadow.offset_x, shadow.offset_y));
		}
		apply_flat_extras(flat, p_style);
		return flat;
	}

	static const CssTokenList *custom(const ComputedStyle &p_style, const char *p_name) {
		if (p_style.custom_properties.is_null()) {
			return nullptr;
		}
		return p_style.custom_properties->values.getptr(StringName(p_name));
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
				float px;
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
				float px;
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
		for (Theme::StylesheetItem &item : out.items) {
			if (item.data_type == p_kind && item.theme_type == StringName(p_type) && item.name == StringName(p_name)) {
				item.value = p_value;
				item.link = p_link;
				return;
			}
		}
		Theme::StylesheetItem item;
		item.data_type = p_kind;
		item.theme_type = p_type;
		item.name = p_name;
		item.value = p_value;
		item.link = p_link;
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
			const CssTokenList *tokens = p_style.custom_properties->values.getptr(StringName(name));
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
				if (const CssTokenList *computed = root_style->custom_properties->values.getptr(StringName(v.name))) {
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
				float px;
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
			for (const CssDeclaration &d : rule.declarations) {
				const String name = String(d.name);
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
		StylesheetFileScan scan = StylesheetVariables::scan_text(data.source, index_path);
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
		engine.set_environment(env);
		engine.update(dom, style, true);

		apply_variables(index, scan, index_path);
		for (const Target &t : targets) {
			evaluate_target(t);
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
void expand_imports(const Ref<CssStyleSheet> &p_sheet, int p_depth, Vector<String> &r_stack, String &r_text, Vector<Resolver::Segment> &r_segments, Vector<Ref<Resource>> &r_dependencies, Vector<String> &r_warnings, bool p_root) {
	const CssStyleSheetData &data = p_sheet->get_data();
	for (const int top : data.top_level) {
		const CssRule &rule = data.rules[top];
		if (rule.type != CSS_RULE_IMPORT || rule.name.strip_edges().is_empty()) {
			continue;
		}
		const String path = resolve_import_path(rule.name, p_sheet->get_path());
		if (p_depth >= MAX_THEME_IMPORT_DEPTH) {
			r_warnings.push_back(vformat("%s: @import '%s' goes more than %d levels deep and is skipped", p_sheet->get_path(), rule.name, MAX_THEME_IMPORT_DEPTH));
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
		expand_imports(imported, p_depth + 1, r_stack, r_text, r_segments, r_dependencies, r_warnings, false);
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
	r_text += own;
	if (!own.ends_with("\n")) {
		r_text += "\n";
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

void ThemeStylesheet::resolve(const Ref<Resource> &p_sheet, Theme::StylesheetResult &r_result) {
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
	if (!has_imports) {
		if (overrides.is_empty()) {
			resolve_data(sheet->get_data(), sheet->get_path(), r_result);
			return;
		}
		CssStyleSheetData merged;
		merged.source = sheet->get_data().source + overrides;
		merged.source_path = sheet->get_path();
		css_parse_stylesheet(merged.source, merged);
		resolve_data(merged, sheet->get_path(), r_result);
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
	CssStyleSheetData merged;
	merged.source = text + overrides;
	text = merged.source;
	merged.source_path = sheet->get_path();
	css_parse_stylesheet(text, merged);
	Resolver resolver(merged, sheet->get_path(), r_result, segments);
	resolver.run();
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
