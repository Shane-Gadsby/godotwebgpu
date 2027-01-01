/**************************************************************************/
/*  tokens_import.cpp                                                     */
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

#include "tokens_import.h"

#include "css_source_patcher.h"
#include "design_tokens.h"

#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/pair.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

namespace HtmlUI {

namespace {

struct Token {
	String path; // "color.accent", as aliases name it.
	String type; // Its $type, or the one it inherits from a group.
	String name; // The custom property.
	Variant value;
	Dictionary extensions;
};

struct Tokens {
	Vector<Token> list;
	HashMap<String, int> by_path;
	Vector<String> skipped;
	int legacy = 0; // Tokens Studio's own format: "value" without "$".
};

struct Part {
	String suffix; // "" for the token itself, "-font-size" for a part of a typography token.
	String value;
};

// A property name from a token's path: letters, digits, "-" and "_" stay, anything else is a "-".
String sanitize_name(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80;
		if (keep) {
			out += c;
		} else if (!out.is_empty() && !out.ends_with("-")) {
			out += "-";
		}
	}
	return out.trim_suffix("-");
}

// The name Figma's Dev Mode writes for the variable when it has a web code syntax: "var(--brand)" or "--brand".
String code_syntax_name(const Dictionary &p_extensions) {
	const Variant syntax = p_extensions.get("com.figma.codeSyntax", Variant());
	if (syntax.get_type() != Variant::DICTIONARY) {
		return String();
	}
	String web = String(Dictionary(syntax).get("WEB", String())).strip_edges();
	if (web.begins_with("var(") && web.ends_with(")")) {
		web = web.substr(4, web.length() - 5).get_slice(",", 0).strip_edges();
	}
	if (!web.begins_with("--")) {
		return String();
	}
	const String rest = sanitize_name(web.substr(2));
	return rest.is_empty() ? String() : "--" + rest;
}

void deep_merge(Dictionary &r_into, const Dictionary &p_from) {
	for (const KeyValue<Variant, Variant> &kv : p_from) {
		if (kv.value.get_type() == Variant::DICTIONARY && r_into.has(kv.key) && r_into[kv.key].get_type() == Variant::DICTIONARY) {
			Dictionary child = Dictionary(r_into[kv.key]).duplicate(true);
			// A token replaces a token whole: its value is not a group to merge into.
			const Dictionary from = kv.value;
			if (!from.has("$value")) {
				deep_merge(child, from);
				r_into[kv.key] = child;
				continue;
			}
		}
		r_into[kv.key] = kv.value;
	}
}

// "{color.blue.500}" -> "color.blue.500"; empty when p_value is not an alias.
String alias_target(const Variant &p_value) {
	if (p_value.get_type() != Variant::STRING) {
		return String();
	}
	const String s = String(p_value).strip_edges();
	if (s.length() < 3 || !s.begins_with("{") || !s.ends_with("}")) {
		return String();
	}
	const String inner = s.substr(1, s.length() - 2);
	return inner.contains("{") ? String() : inner.trim_suffix(".$value").trim_suffix(".$root");
}

// The group a `$extends` or an alias names, by its dot path.
Variant lookup(const Dictionary &p_root, const String &p_path) {
	Variant at = p_root;
	for (const String &key : p_path.split(".")) {
		if (at.get_type() != Variant::DICTIONARY || !Dictionary(at).has(key)) {
			return Variant();
		}
		at = Dictionary(at)[key];
	}
	return at;
}

void walk(const Dictionary &p_root, const Dictionary &p_group, const String &p_path, const String &p_type, HashSet<String> &r_extending, int p_depth, Tokens &r_tokens) {
	if (p_depth > 32) {
		r_tokens.skipped.push_back(p_path + ": groups nested too deeply");
		return;
	}
	Dictionary group = p_group;
	if (group.has("$extends")) {
		const String target = alias_target(group["$extends"]);
		const Variant base = target.is_empty() ? Variant() : lookup(p_root, target);
		if (base.get_type() != Variant::DICTIONARY || r_extending.has(target)) {
			r_tokens.skipped.push_back(vformat("%s: $extends %s %s", p_path, String(group["$extends"]), r_extending.has(target) ? "goes in a circle" : "names no group in these files"));
		} else {
			Dictionary merged = Dictionary(base).duplicate(true);
			Dictionary own = group.duplicate(true);
			own.erase("$extends");
			deep_merge(merged, own);
			r_extending.insert(target);
			walk(p_root, merged, p_path, p_type, r_extending, p_depth + 1, r_tokens);
			r_extending.erase(target);
			return;
		}
	}
	const String type = group.has("$type") ? String(group["$type"]) : p_type;
	for (const KeyValue<Variant, Variant> &kv : group) {
		const String key = kv.key;
		if (key.begins_with("$") && key != "$root") {
			continue;
		}
		if (kv.value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary child = kv.value;
		const String path = key == "$root" ? p_path : (p_path.is_empty() ? key : p_path + "." + key);
		if (child.has("$value")) {
			Token t;
			t.path = path;
			t.type = child.has("$type") ? String(child["$type"]) : type;
			t.value = child["$value"];
			const Variant ext = child.get("$extensions", Variant());
			if (ext.get_type() == Variant::DICTIONARY) {
				t.extensions = ext;
			}
			t.name = code_syntax_name(t.extensions);
			if (t.name.is_empty()) {
				const String joined = sanitize_name(path);
				if (joined.is_empty()) {
					r_tokens.skipped.push_back(path + ": the name has no letters or digits");
					continue;
				}
				t.name = "--" + joined;
			}
			if (r_tokens.by_path.has(path)) {
				r_tokens.list.write[r_tokens.by_path[path]] = t; // Reached twice through $extends.
			} else {
				r_tokens.by_path[path] = r_tokens.list.size();
				r_tokens.list.push_back(t);
			}
		} else if (child.has("value") && child.has("type")) {
			r_tokens.legacy++;
		} else {
			walk(p_root, child, path, type, r_extending, p_depth + 1, r_tokens);
		}
	}
}

String number_text(double p_number) {
	return DesignTokens::format_number(p_number);
}

bool is_number(const Variant &p_value) {
	return (p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT) && Math::is_finite(double(p_value));
}

// Text that can stand as a declaration's value without ending it or the rule. Token files are somebody else's data.
bool is_safe_value(const String &p_value) {
	int depth = 0;
	char32_t quote = 0;
	for (int i = 0; i < p_value.length(); i++) {
		const char32_t c = p_value[i];
		if (c < 0x20 && c != '\t') {
			return false;
		}
		if (quote) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth--;
		} else if (c == ';' || c == '{' || c == '}' || c == '\\' || c == '!' || (c == '/' && i + 1 < p_value.length() && p_value[i + 1] == '*')) {
			return false;
		}
		if (depth < 0) {
			return false;
		}
	}
	return depth == 0 && quote == 0 && !p_value.strip_edges().is_empty();
}

String quoted(const String &p_text) {
	return "\"" + p_text.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
}

String family_name(const String &p_family) {
	const String f = p_family.strip_edges();
	for (const char *generic : { "serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui", "ui-serif", "ui-sans-serif", "ui-monospace", "ui-rounded", "math", "emoji" }) {
		if (f == generic) {
			return f;
		}
	}
	// Already a list, or already quoted.
	return f.contains(",") || f.begins_with("\"") || f.begins_with("'") ? f : quoted(f);
}

class Converter {
	const Tokens &tokens;
	const TokenImportOptions &options;

public:
	String why;

	Converter(const Tokens &p_tokens, const TokenImportOptions &p_options) :
			tokens(p_tokens), options(p_options) {}

	bool fail(const String &p_why) {
		if (why.is_empty()) {
			why = p_why;
		}
		return false;
	}

	// An alias becomes var(), so the sheet keeps the link and the Tokens tab shows it.
	bool alias(const String &p_target, String &r_out) {
		HashSet<String> seen;
		String at = p_target;
		while (tokens.by_path.has(at)) {
			if (seen.has(at)) {
				return fail("the alias goes in a circle");
			}
			seen.insert(at);
			const String next = alias_target(tokens.list[tokens.by_path[at]].value);
			if (next.is_empty()) {
				break;
			}
			at = next;
		}
		// A token of another collection is not in these files: its usual name, so it works once that file is imported too.
		const String name = tokens.by_path.has(p_target) ? tokens.list[tokens.by_path[p_target]].name : "--" + sanitize_name(p_target);
		r_out = "var(" + name + ")";
		return true;
	}

	bool color(const Variant &p_value, String &r_out) {
		const String target = alias_target(p_value);
		if (!target.is_empty()) {
			return alias(target, r_out);
		}
		if (p_value.get_type() == Variant::STRING) {
			r_out = p_value;
			return true;
		}
		if (p_value.get_type() != Variant::DICTIONARY) {
			return fail("not a colour");
		}
		const Dictionary d = p_value;
		const String space = String(d.get("colorSpace", "srgb")).to_lower();
		const Variant components = d.get("components", Variant());
		const Variant alpha_value = d.get("alpha", 1.0);
		const double alpha = is_number(alpha_value) ? CLAMP(double(alpha_value), 0.0, 1.0) : 1.0;
		if (components.get_type() != Variant::ARRAY || Array(components).size() != 3) {
			if (d.has("hex")) {
				r_out = d["hex"];
				return true;
			}
			return fail("a colour with no components");
		}
		const Array c = components;
		String part[3];
		double number[3] = { 0, 0, 0 };
		bool all_numbers = true;
		for (int i = 0; i < 3; i++) {
			if (is_number(c[i])) {
				number[i] = c[i];
				part[i] = number_text(number[i]);
			} else if (String(c[i]) == "none") {
				part[i] = "none";
				all_numbers = false;
			} else {
				return fail("a colour component is not a number");
			}
		}
		const String slash_alpha = alpha < 1.0 ? " / " + number_text(alpha) : String();
		if (space == "srgb" && all_numbers) {
			int rgb[3];
			for (int i = 0; i < 3; i++) {
				rgb[i] = CLAMP(int(Math::round(number[i] * 255.0)), 0, 255);
			}
			r_out = alpha < 1.0 ? vformat("rgba(%d, %d, %d, %s)", rgb[0], rgb[1], rgb[2], number_text(alpha)) : "#" + String::num_int64(rgb[0], 16).lpad(2, "0") + String::num_int64(rgb[1], 16).lpad(2, "0") + String::num_int64(rgb[2], 16).lpad(2, "0");
		} else if (space == "hsl" || space == "hwb") {
			r_out = space + "(" + part[0] + " " + part[1] + (part[1] == "none" ? "" : "%") + " " + part[2] + (part[2] == "none" ? "" : "%") + slash_alpha + ")";
		} else if (space == "lab" || space == "lch" || space == "oklab" || space == "oklch") {
			r_out = space + "(" + part[0] + " " + part[1] + " " + part[2] + slash_alpha + ")";
		} else if (space == "srgb" || space == "srgb-linear" || space == "display-p3" || space == "a98-rgb" || space == "prophoto-rgb" || space == "rec2020" || space == "xyz-d65" || space == "xyz-d50") {
			r_out = "color(" + space + " " + part[0] + " " + part[1] + " " + part[2] + slash_alpha + ")";
		} else {
			return fail("unknown colour space " + space);
		}
		return true;
	}

	// A length or a time: {value, unit}, a string with its unit, or a bare number (which gets p_unit).
	bool measure(const Variant &p_value, const String &p_unit, String &r_out) {
		const String target = alias_target(p_value);
		if (!target.is_empty()) {
			return alias(target, r_out);
		}
		if (p_value.get_type() == Variant::DICTIONARY) {
			const Dictionary d = p_value;
			if (!is_number(d.get("value", Variant()))) {
				return fail("no number in its value");
			}
			const String unit = d.get("unit", p_unit);
			if (unit != "px" && unit != "rem" && unit != "em" && unit != "%" && unit != "ms" && unit != "s") {
				return fail("unknown unit " + unit);
			}
			r_out = number_text(d["value"]) + unit;
			return true;
		}
		if (is_number(p_value)) {
			r_out = number_text(p_value) + (double(p_value) == 0 && p_unit == "px" ? String() : p_unit);
			return true;
		}
		if (p_value.get_type() == Variant::STRING) {
			const String s = String(p_value).strip_edges();
			r_out = s.is_valid_float() && s.to_float() != 0 ? s + p_unit : s;
			return true;
		}
		return fail("not a length or a time");
	}

	bool family(const Variant &p_value, String &r_out) {
		const String target = alias_target(p_value);
		if (!target.is_empty()) {
			return alias(target, r_out);
		}
		if (p_value.get_type() == Variant::STRING) {
			r_out = family_name(p_value);
			return true;
		}
		if (p_value.get_type() != Variant::ARRAY || Array(p_value).is_empty()) {
			return fail("not a font family");
		}
		PackedStringArray names;
		for (const Variant &v : Array(p_value)) {
			names.push_back(family_name(v));
		}
		r_out = String(", ").join(names);
		return true;
	}

	bool weight(const Variant &p_value, String &r_out) {
		const String target = alias_target(p_value);
		if (!target.is_empty()) {
			return alias(target, r_out);
		}
		if (is_number(p_value)) {
			r_out = number_text(p_value);
			return true;
		}
		const String s = String(p_value).to_lower().replace(" ", "-");
		static const struct {
			const char *name;
			int weight;
		} WEIGHTS[] = { { "thin", 100 }, { "hairline", 100 }, { "extra-light", 200 }, { "ultra-light", 200 }, { "light", 300 }, { "normal", 400 }, { "regular", 400 }, { "book", 400 }, { "medium", 500 }, { "semi-bold", 600 }, { "semibold", 600 }, { "demi-bold", 600 }, { "bold", 700 }, { "extra-bold", 800 }, { "ultra-bold", 800 }, { "black", 900 }, { "heavy", 900 }, { "extra-black", 950 }, { "ultra-black", 950 } };
		for (const auto &w : WEIGHTS) {
			if (s == w.name) {
				r_out = itos(w.weight);
				return true;
			}
		}
		return s.is_valid_float() ? (r_out = s, true) : fail("unknown font weight " + s);
	}

	bool bezier(const Variant &p_value, String &r_out) {
		const String target = alias_target(p_value);
		if (!target.is_empty()) {
			return alias(target, r_out);
		}
		if (p_value.get_type() != Variant::ARRAY || Array(p_value).size() != 4) {
			return fail("a timing curve needs four numbers");
		}
		PackedStringArray n;
		for (const Variant &v : Array(p_value)) {
			if (!is_number(v)) {
				return fail("a timing curve needs four numbers");
			}
			n.push_back(number_text(v));
		}
		r_out = "cubic-bezier(" + String(", ").join(n) + ")";
		return true;
	}

	bool shadow(const Variant &p_value, String &r_out) {
		const String target = alias_target(p_value);
		if (!target.is_empty()) {
			return alias(target, r_out);
		}
		const Array layers = p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array{ p_value };
		PackedStringArray out;
		for (const Variant &layer : layers) {
			if (layer.get_type() != Variant::DICTIONARY) {
				return fail("a shadow is not an object");
			}
			const Dictionary d = layer;
			String x, y, blur, spread, paint;
			// Tokens Studio writes x, y and type "innerShadow" where the format has offsetX, offsetY and inset.
			if (!measure(d.get("offsetX", d.get("x", 0)), "px", x) || !measure(d.get("offsetY", d.get("y", 0)), "px", y) || !measure(d.get("blur", 0), "px", blur) || !measure(d.get("spread", 0), "px", spread) || !color(d.get("color", "#000000"), paint)) {
				return false;
			}
			const bool inset = bool(d.get("inset", false)) || String(d.get("type", String())) == "innerShadow";
			out.push_back((inset ? "inset " : "") + x + " " + y + " " + blur + " " + spread + " " + paint);
		}
		r_out = String(", ").join(out);
		return !out.is_empty() || fail("an empty shadow");
	}

	// Figma writes every number as "number": the ones that are lengths get px.
	String number_unit(const Token &p_token) const {
		if (!options.figma_numbers_are_px) {
			return String();
		}
		bool figma = false;
		for (const KeyValue<Variant, Variant> &kv : p_token.extensions) {
			figma = figma || String(kv.key).begins_with("com.figma.");
		}
		if (!figma) {
			return String(); // The format has "dimension" for lengths, so a plain number there means a number.
		}
		const Variant scopes = p_token.extensions.get("com.figma.scopes", Variant());
		if (scopes.get_type() == Variant::ARRAY) {
			const Array a = scopes;
			if (a.has("OPACITY") || a.has("FONT_WEIGHT")) {
				return String();
			}
		}
		const String path = p_token.path.to_lower();
		for (const char *unitless : { "opacity", "weight", "ratio", "scale", "count", "column", "z-index", "zindex" }) {
			if (path.contains(unitless)) {
				return String();
			}
		}
		// A line height of 1.5 is a multiple, one of 24 is in pixels.
		if ((path.contains("line-height") || path.contains("lineheight") || path.contains("leading")) && is_number(p_token.value) && double(p_token.value) <= 4) {
			return String();
		}
		return "px";
	}

	bool convert(const Token &p_token, Vector<Part> &r_parts) {
		why = String();
		const String target = alias_target(p_token.value);
		String out;
		if (!target.is_empty()) {
			if (!alias(target, out)) {
				return false;
			}
			r_parts.push_back({ "", out });
			return true;
		}
		const String type = p_token.type;
		const Variant &value = p_token.value;
		if (type == "color") {
			if (!color(value, out)) {
				return false;
			}
			const Variant studio = p_token.extensions.get("studio.tokens", Variant());
			if (studio.get_type() == Variant::DICTIONARY && Dictionary(studio).has("modify")) {
				return fail("Tokens Studio colour modifiers are not applied: resolve them in the export");
			}
		} else if (type == "dimension" || type == "spacing" || type == "sizing" || type == "borderRadius" || type == "borderWidth" || type == "fontSizes") {
			if (!measure(value, "px", out)) {
				return false;
			}
		} else if (type == "duration") {
			if (!measure(value, "ms", out)) {
				return false;
			}
		} else if (type == "number") {
			if (!measure(value, number_unit(p_token), out)) {
				return false;
			}
		} else if (type == "fontFamily" || type == "fontFamilies") {
			if (!family(value, out)) {
				return false;
			}
		} else if (type == "fontWeight" || type == "fontWeights") {
			if (!weight(value, out)) {
				return false;
			}
		} else if (type == "cubicBezier") {
			if (!bezier(value, out)) {
				return false;
			}
		} else if (type == "shadow" || type == "boxShadow") {
			if (!shadow(value, out)) {
				return false;
			}
		} else if (type == "strokeStyle") {
			if (value.get_type() != Variant::STRING) {
				return fail("a custom dash pattern has no CSS border style");
			}
			out = value;
		} else if (type == "border" && value.get_type() == Variant::DICTIONARY) {
			const Dictionary d = value;
			String width, paint;
			const Variant style = d.get("style", "solid");
			if (!measure(d.get("width", 1), "px", width) || !color(d.get("color", "currentColor"), paint)) {
				return false;
			}
			out = width + " " + (style.get_type() == Variant::STRING ? String(style) : String("dashed")) + " " + paint;
		} else if (type == "transition" && value.get_type() == Variant::DICTIONARY) {
			const Dictionary d = value;
			String duration, delay, curve;
			if (!measure(d.get("duration", 0), "ms", duration) || !measure(d.get("delay", 0), "ms", delay) || !bezier(d.get("timingFunction", Array{ 0.25, 0.1, 0.25, 1.0 }), curve)) {
				return false;
			}
			out = duration + " " + curve + " " + delay;
		} else if (type == "gradient" && value.get_type() == Variant::ARRAY) {
			PackedStringArray stops;
			for (const Variant &v : Array(value)) {
				if (v.get_type() != Variant::DICTIONARY) {
					return fail("a gradient stop is not an object");
				}
				const Dictionary d = v;
				String paint;
				if (!color(d.get("color", Variant()), paint)) {
					return false;
				}
				const Variant position = d.get("position", Variant());
				stops.push_back(is_number(position) ? paint + " " + number_text(double(position) * 100.0) + "%" : paint);
			}
			if (stops.size() < 2) {
				return fail("a gradient needs two stops");
			}
			out = "linear-gradient(" + String(", ").join(stops) + ")";
		} else if (type == "typography" && value.get_type() == Variant::DICTIONARY) {
			const Dictionary d = value;
			String font_family, size, font_weight, line_height, spacing;
			if (d.has("fontFamily") && !family(d["fontFamily"], font_family)) {
				return false;
			}
			if (d.has("fontSize") && !measure(d["fontSize"], "px", size)) {
				return false;
			}
			if (d.has("fontWeight") && !weight(d["fontWeight"], font_weight)) {
				return false;
			}
			// A number is a multiple of the size; Tokens Studio writes "150%" or "24px".
			if (d.has("lineHeight") && !measure(d["lineHeight"], "", line_height)) {
				return false;
			}
			if (d.has("letterSpacing") && !measure(d["letterSpacing"], "px", spacing)) {
				return false;
			}
			const String shorthand = (font_weight.is_empty() ? String() : font_weight + " ") + size + (line_height.is_empty() ? String() : "/" + line_height) + " " + font_family;
			if (!size.is_empty() && !font_family.is_empty()) {
				r_parts.push_back({ "", shorthand });
			}
			const struct {
				const char *suffix;
				const String &value;
			} parts[] = { { "-font-family", font_family }, { "-font-size", size }, { "-font-weight", font_weight }, { "-line-height", line_height }, { "-letter-spacing", spacing } };
			for (const auto &p : parts) {
				if (!p.value.is_empty()) {
					r_parts.push_back({ p.suffix, p.value });
				}
			}
			return !r_parts.is_empty() || fail("an empty text style");
		} else if (type == "boolean") {
			return fail("CSS has no true or false");
		} else if (value.get_type() == Variant::STRING) {
			// "string" (Figma's text variables) and types of other tools.
			const String path = p_token.path.to_lower();
			out = type == "string" ? (path.contains("font") || path.contains("family") ? family_name(value) : quoted(value)) : String(value);
		} else {
			return fail(type.is_empty() ? String("no $type") : "no CSS form for $type " + type);
		}
		r_parts.push_back({ "", out });
		return true;
	}
};

bool parse(const Vector<TokenImportSource> &p_sources, Vector<Dictionary> &r_roots, String &r_error) {
	for (const TokenImportSource &source : p_sources) {
		JSON json;
		if (json.parse(source.json.trim_prefix(String::chr(0xFEFF))) != OK) {
			r_error = vformat("%s is not JSON: line %d: %s", source.name, json.get_error_line() + 1, json.get_error_message());
			return false;
		}
		if (json.get_data().get_type() != Variant::DICTIONARY) {
			r_error = source.name + " is not a token file: it holds no object of tokens.";
			return false;
		}
		r_roots.push_back(json.get_data());
	}
	return true;
}

// The last top-level style rule of p_selector, or -1.
int find_rule(const String &p_text, const CssStyleSheetData &p_sheet, const String &p_selector) {
	int found = -1;
	for (int index : p_sheet.top_level) {
		const CssRule &rule = p_sheet.rules[index];
		if (rule.type == CSS_RULE_STYLE && rule.prelude_span.is_valid() && CssSourceScanner::get_prelude_text(p_text, rule).strip_edges() == p_selector) {
			found = index;
		}
	}
	return found;
}

} // namespace

String TokensImport::suggest_selector(const Vector<TokenImportSource> &p_sources) {
	Vector<Dictionary> roots;
	String error;
	if (p_sources.size() > 0 && parse(p_sources, roots, error)) {
		int dark = 0;
		for (int i = 0; i < roots.size(); i++) {
			const Variant ext = roots[i].get("$extensions", Variant());
			const String mode = ext.get_type() == Variant::DICTIONARY ? String(Dictionary(ext).get("com.figma.modeName", String())) : String();
			dark += mode.to_lower().contains("dark") || (mode.is_empty() && p_sources[i].name.to_lower().contains("dark"));
		}
		if (dark == roots.size()) {
			return "[data-theme=\"dark\"]";
		}
	}
	return ":root";
}

TokenImportResult TokensImport::apply(const String &p_sheet_text, const Vector<TokenImportSource> &p_sources, const TokenImportOptions &p_options) {
	TokenImportResult result;
	const String selector = p_options.selector.strip_edges();
	if (selector.is_empty() || selector.contains("{") || selector.contains("}") || selector.contains(";") || selector.contains("/*")) {
		result.error = "Give the selector the tokens go under, such as :root or [data-theme=\"dark\"].";
		return result;
	}
	Vector<Dictionary> roots;
	if (p_sources.is_empty()) {
		result.error = "Choose one or more token files (.tokens.json).";
		return result;
	}
	if (!parse(p_sources, roots, result.error)) {
		return result;
	}
	Dictionary merged;
	for (const Dictionary &root : roots) {
		deep_merge(merged, root);
	}
	Tokens tokens;
	HashSet<String> extending;
	walk(merged, merged, String(), String(), extending, 0, tokens);
	result.skipped = tokens.skipped;
	if (tokens.list.is_empty()) {
		result.error = tokens.legacy ? String("These are Tokens Studio's own format (\"value\" and \"type\"). Turn on the W3C DTCG format in Tokens Studio and export again.") : String("No design tokens found: a token is an object with a \"$value\".");
		return result;
	}

	// The names the sheet has already, under any selector: a theme overrides what :root declares.
	HashMap<String, String> known; // Name to the value it is declared with first.
	for (const DesignToken &t : DesignTokens::read(p_sheet_text)) {
		if (!known.has(t.name)) {
			known[t.name] = t.value;
		}
	}

	Converter converter(tokens, p_options);
	Vector<String> names; // In the order of the files.
	HashMap<String, String> values;
	const auto put = [&](const String &p_name, const String &p_value) {
		if (!values.has(p_name)) {
			names.push_back(p_name);
		}
		values[p_name] = p_value;
	};
	for (const Token &t : tokens.list) {
		Vector<Part> parts;
		if (!converter.convert(t, parts)) {
			result.skipped.push_back(t.path + ": " + converter.why);
			continue;
		}
		for (const Part &part : parts) {
			if (!is_safe_value(part.value)) {
				result.skipped.push_back(t.path + part.suffix + ": the value cannot be written as CSS");
				continue;
			}
			const String name = t.name + part.suffix;
			// The UI kit's names: color.accent is the kit's --ui-accent. The token keeps its own name too, as an alias, because that is
			// what the CSS copied out of Figma says.
			String kit;
			const String rest = name.substr(2);
			for (const String &candidate : { "--ui-" + rest, "--ui-" + rest.trim_prefix("color-").trim_prefix("colour-") }) {
				// A name of its own in the sheet stays one, unless it is the alias an earlier import left.
				if (known.has(candidate) && (!known.has(name) || known[name] == "var(" + candidate + ")")) {
					kit = candidate;
					break;
				}
			}
			if (kit.is_empty()) {
				put(name, part.value);
			} else {
				if (part.value != "var(" + kit + ")") {
					put(kit, part.value);
				}
				put(name, "var(" + kit + ")");
			}
		}
	}

	// What the chosen selector declares already is set where it is, all from one scan.
	String text = p_sheet_text;
	Vector<String> new_names;
	Vector<String> new_values;
	{
		CssStyleSheetData sheet;
		CssSourceScanner::scan(text, sheet);
		HashMap<String, Pair<int, int>> declared; // Name to rule and declaration: the last one wins, as in the cascade.
		for (int index : sheet.top_level) {
			const CssRule &rule = sheet.rules[index];
			if (rule.type != CSS_RULE_STYLE || !rule.prelude_span.is_valid() || CssSourceScanner::get_prelude_text(text, rule).strip_edges() != selector) {
				continue;
			}
			for (int i = 0; i < rule.declarations.size(); i++) {
				declared[String(rule.declarations[i].name)] = Pair<int, int>(index, i);
			}
		}
		Vector<SourceEdit> edits;
		for (const String &name : names) {
			const String value = values[name];
			if (!declared.has(name)) {
				new_names.push_back(name);
				new_values.push_back(value);
				result.added.push_back(name + ": " + value);
				continue;
			}
			const Pair<int, int> at = declared[name];
			const CssDeclaration &d = sheet.rules[at.first].declarations[at.second];
			const String old = d.value_span.is_valid() ? text.substr(d.value_span.begin, d.value_span.end - d.value_span.begin).strip_edges().trim_suffix("!important").strip_edges() : String();
			if (old == value) {
				result.unchanged++;
				continue;
			}
			const Vector<SourceEdit> edit = CssSourcePatcher::set_declaration_at(text, sheet, at.first, at.second, value);
			if (!edit.is_empty()) {
				edits.append_array(edit);
				result.changed.push_back(vformat("%s: %s -> %s", name, old, value));
			}
		}
		text = CssSourcePatcher::apply_edits(text, edits);
	}
	if (!new_names.is_empty()) {
		CssStyleSheetData sheet;
		CssSourceScanner::scan(text, sheet);
		if (find_rule(text, sheet, selector) < 0) {
			text = CssSourcePatcher::apply_edits(text, CssSourcePatcher::add_rule(text, selector, new_names, new_values));
		} else {
			for (int i = 0; i < new_names.size(); i++) {
				CssStyleSheetData now;
				CssSourceScanner::scan(text, now);
				const int rule = find_rule(text, now, selector);
				String error;
				const Vector<SourceEdit> edits = CssSourcePatcher::add_declaration(text, now, rule, new_names[i], new_values[i], false, &error);
				if (!error.is_empty()) {
					result.error = error;
					return result;
				}
				text = CssSourcePatcher::apply_edits(text, edits);
			}
		}
	}
	result.text = text;
	return result;
}

} // namespace HtmlUI
