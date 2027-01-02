/**************************************************************************/
/*  lang_hover.cpp                                                        */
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

#include "lang_hover.h"

#include "../css/css_types.h"
#include "../style/css_values.h"
#include "../style/stylesheet_variables.h"
#include "lang_catalog.h"
#include "lang_media.h"

namespace HtmlUI {

// ---- The card as text ----

String LangHoverCard::get_fact(const String &p_label) const {
	for (const LangHoverFact &f : facts) {
		if (f.label == p_label) {
			return f.value;
		}
	}
	return String();
}

static String escape_bbcode(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		out += c == '[' ? String("[lb]") : (c == ']' ? String("[rb]") : String::chr(c));
	}
	return out;
}

// `code` spans of a description become [code] in the markup and stay as written in plain text.
static String describe_bbcode(const String &p_text) {
	String out;
	bool in_code = false;
	String run;
	for (int i = 0; i < p_text.length(); i++) {
		if (p_text[i] == '`') {
			out += escape_bbcode(run) + (in_code ? "[/code]" : "[code]");
			run = String();
			in_code = !in_code;
		} else {
			run += String::chr(p_text[i]);
		}
	}
	out += escape_bbcode(run);
	if (in_code) {
		out += "[/code]";
	}
	return out;
}

static const char *support_color(LangSupport p_support) {
	switch (p_support) {
		case LANG_SUPPORT_SUPPORTED:
			return "#6dbf67";
		case LANG_SUPPORT_PARTIAL:
			return "#e0b44c";
		case LANG_SUPPORT_UNSUPPORTED:
			return "#e0605a";
		case LANG_SUPPORT_EXTENSION:
			return "#6aa7f0";
	}
	return "#ffffff";
}

String LangHoverCard::to_bbcode() const {
	if (is_empty()) {
		return String();
	}
	String out = "[b]" + escape_bbcode(title) + "[/b]  [color=#8f8f8f]" + escape_bbcode(kind_label) + "[/color]";
	if (has_support) {
		out += String("  [color=") + support_color(support) + "][b]" + LangDocs::support_label(support) + "[/b][/color]";
	}
	if (!syntax.is_empty()) {
		out += "\n[code]" + escape_bbcode(syntax) + "[/code]";
	}
	if (!description.is_empty()) {
		out += "\n" + describe_bbcode(description);
	}
	if (!problem.is_empty()) {
		out += "\n[color=#e0605a]" + describe_bbcode(problem) + "[/color]";
	}
	if (has_support && !support_note.is_empty()) {
		out += String("\n[color=") + support_color(support) + "]" + describe_bbcode(support_note) + "[/color]";
	}
	for (const LangHoverFact &f : facts) {
		out += "\n[color=#8f8f8f]" + escape_bbcode(f.label) + ":[/color] " + describe_bbcode(f.value);
	}
	for (const String &p : places) {
		out += "\n    [color=#8f8f8f]" + escape_bbcode(p) + "[/color]";
	}
	if (!doc_url.is_empty()) {
		out += "\n[url=" + doc_url + "]Documentation[/url]";
	}
	return out;
}

String LangHoverCard::to_plain() const {
	if (is_empty()) {
		return String();
	}
	String out = title + "  (" + kind_label + ")";
	if (has_support) {
		out += "  " + LangDocs::support_label(support);
	}
	if (!syntax.is_empty()) {
		out += "\n" + syntax;
	}
	if (!description.is_empty()) {
		out += "\n" + description;
	}
	if (!problem.is_empty()) {
		out += "\n" + problem;
	}
	if (has_support && !support_note.is_empty()) {
		out += "\n" + support_note;
	}
	for (const LangHoverFact &f : facts) {
		out += "\n" + f.label + ": " + f.value;
	}
	for (const String &p : places) {
		out += "\n    " + p;
	}
	if (!doc_url.is_empty()) {
		out += "\n" + doc_url;
	}
	return out;
}

String LangHover::get_docs_url() {
	return LangCatalog::get_docs_url("tutorials/ui/html_ui/supported_css.html");
}

// ---- Specificity ----

static void split_selector_list(const String &p_text, Vector<LangRange> &r_parts) {
	int depth = 0;
	int begin = 0;
	char32_t quote = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (quote) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(' || c == '[') {
			depth++;
		} else if (c == ')' || c == ']') {
			depth--;
		} else if (c == ',' && depth <= 0) {
			r_parts.push_back(LangRange(begin, i));
			begin = i + 1;
		}
	}
	r_parts.push_back(LangRange(begin, p_text.length()));
}

bool LangHover::get_specificity(const String &p_selector, int r_parts[3]) {
	SelectorList list;
	if (!css_parse_selector_list(p_selector.strip_edges(), list) || list.selectors.is_empty()) {
		return false;
	}
	const uint32_t s = list.selectors[0].specificity;
	r_parts[0] = (s >> 20) & 1023;
	r_parts[1] = (s >> 10) & 1023;
	r_parts[2] = s & 1023;
	return true;
}

String LangHover::format_specificity(const int p_parts[3]) {
	return vformat("(%d, %d, %d)", p_parts[0], p_parts[1], p_parts[2]);
}

// ---- Helpers ----

static void set_support(LangHoverCard &r_card, const LangDocEntry &p_entry) {
	r_card.has_support = true;
	r_card.support = p_entry.support;
	r_card.support_note = p_entry.support_note;
}

static String place_text(const LangSymbolLocation &p_location) {
	return vformat("%s:%d", p_location.file, p_location.line);
}

// Where a name is, in the project's index with the open document in place of its older copy in the index.
static Vector<LangSymbolLocation> locations_of(const Ref<LangDocument> &p_doc, const LangHoverContext &p_context, LangSymbolKind p_kind, const String &p_name, LangSymbolRole p_role) {
	Vector<LangSymbolLocation> out;
	const String path = p_doc->get_path();
	if (p_context.snapshot.is_valid()) {
		const Vector<LangSymbolLocation> all = p_context.snapshot->find_all(p_kind, p_name);
		for (const LangSymbolLocation &l : all) {
			if (l.symbol.role == p_role && l.file != path) {
				out.push_back(l);
			}
		}
	}
	for (const LangSymbol &s : p_doc->get_symbols()) {
		if (s.kind == p_kind && s.role == p_role && s.name == p_name) {
			LangSymbolLocation l;
			l.file = path;
			l.symbol = s;
			const LangPosition pos = p_doc->get_lines().position_at(s.range.begin);
			l.line = pos.line + 1;
			l.column = pos.column + 1;
			out.push_back(l);
		}
	}
	return out;
}

static int distinct_files(const Vector<LangSymbolLocation> &p_locations) {
	Vector<String> files;
	for (const LangSymbolLocation &l : p_locations) {
		if (!files.has(l.file)) {
			files.push_back(l.file);
		}
	}
	return files.size();
}

static String count_text(int p_count, const char *p_noun) {
	return vformat("%d %s%s", p_count, p_noun, p_count == 1 ? "" : "s");
}

// "Used" and "Declared" facts of a name, and its first places.
static void add_project_facts(LangHoverCard &r_card, const Ref<LangDocument> &p_doc, const LangHoverContext &p_context, LangSymbolKind p_kind, const String &p_name, const char *p_declared_by) {
	const Vector<LangSymbolLocation> declarations = locations_of(p_doc, p_context, p_kind, p_name, ROLE_DECLARATION);
	const Vector<LangSymbolLocation> usages = locations_of(p_doc, p_context, p_kind, p_name, ROLE_USAGE);
	if (declarations.is_empty()) {
		LangHoverFact f;
		f.label = "Declared";
		f.value = String("nowhere in the project") + (p_declared_by ? String(" (") + p_declared_by + ")" : String());
		r_card.facts.push_back(f);
	} else {
		LangHoverFact f;
		f.label = "Declared";
		f.value = place_text(declarations[0]) + (declarations.size() > 1 ? vformat(" and %d more", declarations.size() - 1) : String());
		r_card.facts.push_back(f);
	}
	LangHoverFact used;
	used.label = "Used";
	if (usages.is_empty()) {
		used.value = "nowhere in the project";
	} else {
		used.value = vformat("%s in %s", count_text(usages.size(), "place"), count_text(distinct_files(usages), "file"));
		for (int i = 0; i < usages.size() && i < 5; i++) {
			r_card.places.push_back(place_text(usages[i]));
		}
		if (usages.size() > 5) {
			r_card.places.push_back(vformat("and %d more", usages.size() - 5));
		}
	}
	r_card.facts.push_back(used);
}

static String serialise_tokens(const CssTokenList &p_tokens) {
	return css_serialize_tokens(p_tokens);
}

static String color_text(const Color &p_color) {
	return StylesheetVariables::color_to_css(p_color);
}

static void set_card(LangHoverCard &r_card, LangHoverKind p_kind, const String &p_kind_label, const String &p_title, const LangRange &p_range) {
	r_card.kind = p_kind;
	r_card.kind_label = p_kind_label;
	r_card.title = p_title;
	r_card.range = p_range;
}

static void add_fact(LangHoverCard &r_card, const String &p_label, const String &p_value) {
	LangHoverFact f;
	f.label = p_label;
	f.value = p_value;
	r_card.facts.push_back(f);
}

// What css_lint found at exactly this range, in words.
static String problem_in(const Ref<LangDocument> &p_doc, const LangRange &p_range, const char *p_code) {
	for (const LangDiagnostic &d : p_doc->get_diagnostics_in(p_range)) {
		if (d.code == p_code && d.range.begin < p_range.end && d.range.end > p_range.begin) {
			return d.message;
		}
	}
	return String();
}

// ---- Cards by kind ----

static LangHoverCard property_card(const Ref<LangDocument> &p_doc, const String &p_name, const LangRange &p_range) {
	LangHoverCard card;
	const LangDocEntry e = LangDocs::get_property(p_name);
	if (!e.found) {
		set_card(card, LANG_HOVER_PROPERTY, "CSS property", p_name, p_range);
		card.has_support = true;
		card.support = LANG_SUPPORT_UNSUPPORTED;
		card.description = "This is not a property the engine knows, so the declaration is ignored.";
		const String problem = problem_in(p_doc, p_range, "css.unknown-property");
		if (!problem.is_empty()) {
			card.problem = problem;
		}
		return card;
	}
	String label = e.is_shorthand ? "CSS shorthand property" : "CSS property";
	if (e.support == LANG_SUPPORT_EXTENSION) {
		label = "Godot property";
	}
	set_card(card, LANG_HOVER_PROPERTY, label, p_name.to_lower() == e.name ? e.name : p_name.to_lower(), p_range);
	card.syntax = e.syntax;
	card.description = e.description;
	set_support(card, e);
	card.doc_url = e.doc_url;
	if (!e.alias_of.is_empty()) {
		add_fact(card, "Alias of", "`" + e.alias_of + "`");
	}
	if (e.is_shorthand) {
		Vector<String> unique;
		for (const String &l : e.longhands) {
			if (!unique.has(l)) {
				unique.push_back(l);
			}
		}
		String sets;
		for (int i = 0; i < unique.size() && i < 10; i++) {
			sets += (i ? ", " : "") + String("`") + unique[i] + "`";
		}
		if (unique.size() > 10) {
			sets += vformat(", and %d more", unique.size() - 10);
		}
		add_fact(card, "Sets", sets);
	}
	if (!e.initial.is_empty() || e.support != LANG_SUPPORT_UNSUPPORTED) {
		if (!e.is_shorthand) {
			add_fact(card, "Initial value", "`" + e.initial + "`");
			add_fact(card, "Inherited", e.inherited ? "yes" : "no");
			add_fact(card, "Animation", e.animation);
		}
	}
	return card;
}

static LangHoverCard keyword_card(const String &p_property, const String &p_keyword, const LangRange &p_range, const Ref<LangDocument> &p_doc) {
	LangHoverCard card;
	const LangDocEntry e = LangDocs::get_keyword(p_property, p_keyword);
	const String lower_word = p_keyword.to_lower();
	if (!e.found) {
		Color color;
		if (StylesheetVariables::parse_color_text(lower_word, color)) {
			set_card(card, LANG_HOVER_COLOR, "Colour", p_keyword, p_range);
			card.description = "A named colour.";
			add_fact(card, "Value", "`" + color_text(color) + "`");
			return card;
		}
		set_card(card, LANG_HOVER_VALUE, p_property.is_empty() ? "Value" : "Value of " + p_property, p_keyword, p_range);
		const LangDocEntry property = p_property.is_empty() ? LangDocEntry() : LangDocs::get_property(p_property);
		const String problem = problem_in(p_doc, p_range, "css.invalid-value");
		if (property.found) {
			card.syntax = property.syntax;
			card.description = vformat("A value of `%s`: see its syntax for what it accepts.", property.name);
			// A value that is not valid is not supported, whatever the property is.
			if (problem.is_empty()) {
				set_support(card, property);
			}
		}
		if (!problem.is_empty()) {
			card.problem = problem;
		}
		return card;
	}
	String label = LangDocs::is_global_keyword(lower_word) ? "Keyword of every property" : (p_property.is_empty() ? "Keyword" : "Value of " + p_property);
	set_card(card, LANG_HOVER_VALUE, label, lower_word, p_range);
	card.description = e.description;
	const LangDocEntry property = p_property.is_empty() ? LangDocEntry() : LangDocs::get_property(p_property);
	if (property.found && !LangDocs::is_global_keyword(lower_word)) {
		card.syntax = property.syntax;
		card.doc_url = property.doc_url;
		set_support(card, property);
	}
	return card;
}

static LangHoverCard unit_card(const String &p_text, const LangRange &p_range) {
	LangHoverCard card;
	int i = 0;
	while (i < p_text.length() && ((p_text[i] >= '0' && p_text[i] <= '9') || p_text[i] == '.' || p_text[i] == '-' || p_text[i] == '+' || p_text[i] == 'e' || p_text[i] == 'E')) {
		// An exponent is only an exponent when digits follow it.
		if ((p_text[i] == 'e' || p_text[i] == 'E') && !(i + 1 < p_text.length() && ((p_text[i + 1] >= '0' && p_text[i + 1] <= '9') || p_text[i + 1] == '-' || p_text[i + 1] == '+'))) {
			break;
		}
		i++;
	}
	const String number = p_text.substr(0, i);
	const String unit = p_text.substr(i);
	if (unit.is_empty()) {
		return card;
	}
	const LangDocEntry e = LangDocs::get_unit(unit);
	if (!e.found) {
		return card;
	}
	set_card(card, LANG_HOVER_UNIT, unit == "%" ? "Percentage" : "Unit", p_text, p_range);
	card.syntax = e.syntax;
	card.description = e.description;
	set_support(card, e);
	card.doc_url = e.doc_url;
	(void)number;
	return card;
}

static LangHoverCard function_card(const String &p_name, const LangRange &p_range) {
	LangHoverCard card;
	const LangDocEntry e = LangDocs::get_function(p_name);
	if (!e.found) {
		return card;
	}
	set_card(card, LANG_HOVER_FUNCTION, "CSS function", p_name + "()", p_range);
	card.syntax = e.syntax;
	card.description = e.description;
	set_support(card, e);
	card.doc_url = e.doc_url;
	return card;
}

static const StylesheetVariable *find_declaration_at(const Ref<LangDocument> &p_doc, const String &p_name, int p_offset) {
	for (const StylesheetVariable &v : p_doc->get_variables().variables) {
		if (v.name == p_name && p_offset >= v.offset && p_offset <= v.end_offset) {
			return &v;
		}
	}
	return nullptr;
}

static LangHoverCard custom_property_card(const Ref<LangDocument> &p_doc, const String &p_name, const LangRange &p_range, bool p_declaration, const LangHoverContext &p_context) {
	LangHoverCard card;
	set_card(card, LANG_HOVER_CUSTOM_PROPERTY, "Custom property", p_name, p_range);
	for (const LangNameDoc &family : LangCatalog::get_custom_property_families()) {
		if (p_name.begins_with(family.name)) {
			card.description = family.description;
			card.doc_url = family.doc_url;
			card.kind_label = "Theme variable";
			card.has_support = true;
			card.support = LANG_SUPPORT_EXTENSION;
			return card;
		}
	}
	card.description = p_declaration ? "A custom property declared here: any element below this rule can read it with `var()`, and it inherits." : "A custom property read with `var()`. It inherits, so a rule on an ancestor can set it.";
	const StylesheetVariableIndex *variables = p_context.variables ? p_context.variables : (p_context.snapshot.is_valid() ? &p_context.snapshot->get_variable_index() : nullptr);
	const StylesheetVariable *declared = p_declaration ? find_declaration_at(p_doc, p_name, p_range.begin) : nullptr;
	if (!declared && variables) {
		declared = variables->find_variable(p_name, p_doc->get_path());
	}
	if (declared) {
		add_fact(card, "Value", "`" + declared->value_text.strip_edges() + "`" + (declared->selector.is_empty() ? String() : "  in `" + declared->selector + "`"));
	}
	if (variables) {
		CssTokenList tokens;
		Color color;
		if (variables->resolve_color(p_name, p_doc->get_path(), color)) {
			add_fact(card, "Colour", "`" + color_text(color) + "`");
		} else if (variables->resolve_tokens(p_name, p_doc->get_path(), tokens)) {
			const String resolved = serialise_tokens(tokens);
			if (!declared || resolved != declared->value_text.strip_edges()) {
				add_fact(card, "Resolved value", "`" + resolved + "`");
			}
		} else if (declared && !declared->problem.is_empty() && declared->problem != "not a colour") {
			card.problem = "The value is not usable: " + declared->problem + ".";
		}
	}
	add_project_facts(card, p_doc, p_context, SYMBOL_CUSTOM_PROPERTY, p_name, "no `--name:` declaration");
	return card;
}

// The selector of the rule around p_offset that holds it, as the part between commas, and its specificity.
static void add_specificity(LangHoverCard &r_card, const Ref<LangDocument> &p_doc, const LangPositionInfo &p_info, int p_offset) {
	if (!p_info.selector_range.is_valid() || p_info.selector.is_empty()) {
		return;
	}
	const String raw = p_doc->get_text_in(p_info.selector_range);
	Vector<LangRange> parts;
	split_selector_list(raw, parts);
	const int relative = p_offset - p_info.selector_range.begin;
	for (const LangRange &part : parts) {
		if (relative >= part.begin && relative <= part.end) {
			const String text = raw.substr(part.begin, part.end - part.begin).strip_edges();
			int s[3] = {};
			if (LangHover::get_specificity(text, s)) {
				add_fact(r_card, "Selector", "`" + text + "`");
				add_fact(r_card, "Specificity", LangHover::format_specificity(s) + "  (ids, classes and attributes, types)");
			}
			return;
		}
	}
}

static LangHoverCard symbol_card(const Ref<LangDocument> &p_doc, const LangSymbol &p_symbol, const LangRange &p_range, const LangHoverContext &p_context, const LangPositionInfo &p_info) {
	LangHoverCard card;
	switch (p_symbol.kind) {
		case SYMBOL_CLASS: {
			set_card(card, LANG_HOVER_CLASS, "Class", "." + p_symbol.name, p_range);
			card.description = "A class: an element gets it from its `class` attribute, a `bind:class` binding or script, and a rule with the selector `." + p_symbol.name + "` styles it.";
			add_project_facts(card, p_doc, p_context, SYMBOL_CLASS, p_symbol.name, "no rule has this selector");
		} break;
		case SYMBOL_ID: {
			set_card(card, LANG_HOVER_ID, "Id", "#" + p_symbol.name, p_range);
			card.description = "An id names one element of the page: `#" + p_symbol.name + "` selects it, and `for=`, `href=\"#...\"` and `aria-labelledby` point at it.";
			add_project_facts(card, p_doc, p_context, SYMBOL_ID, p_symbol.name, "no element has this id");
		} break;
		case SYMBOL_CUSTOM_PROPERTY:
			return custom_property_card(p_doc, p_symbol.name, p_range, p_symbol.role == ROLE_DECLARATION, p_context);
		case SYMBOL_KEYFRAMES: {
			set_card(card, LANG_HOVER_KEYFRAMES, "Keyframes", p_symbol.name, p_range);
			card.description = "The name of a `@keyframes` rule: the steps of an animation, played by `animation-name` or the `animation` shorthand.";
			card.doc_url = LangCatalog::get_docs_url("tutorials/ui/html_ui/supported_css.html#properties");
			add_project_facts(card, p_doc, p_context, SYMBOL_KEYFRAMES, p_symbol.name, "no `@keyframes` rule");
		} break;
		case SYMBOL_FONT_FAMILY: {
			set_card(card, LANG_HOVER_FONT_FAMILY, "Font family", p_symbol.name, p_range);
			card.description = "A font family: a font of the system, or one that an `@font-face` rule of the project declares.";
			add_project_facts(card, p_doc, p_context, SYMBOL_FONT_FAMILY, p_symbol.name.to_lower(), "a system font, or no `@font-face`");
		} break;
		case SYMBOL_COMPONENT: {
			set_card(card, LANG_HOVER_COMPONENT, "Component", "<" + p_symbol.name + ">", p_range);
			card.description = "A component of this project: the template `components/" + p_symbol.name + ".html` stands in for the element.";
			card.doc_url = LangCatalog::get_component_docs_url();
			if (p_context.snapshot.is_valid()) {
				if (const LangComponentInfo *info = p_context.snapshot->find_component(p_symbol.name)) {
					add_fact(card, "Template", info->html_path);
					if (!info->script_path.is_empty()) {
						add_fact(card, "Script", info->script_path);
					}
					String attributes;
					for (const String &p : info->props) {
						const LangComponentExport *ex = info->find_export(p);
						attributes += (attributes.is_empty() ? "" : ", ") + String("`") + p + (ex && !ex->type.is_empty() ? ": " + ex->type : String()) + "`";
					}
					if (!attributes.is_empty()) {
						add_fact(card, "Attributes", attributes);
					}
					String slots;
					for (const String &s : info->slots) {
						slots += (slots.is_empty() ? "" : ", ") + String("`") + (s.is_empty() ? String("(default)") : s) + "`";
					}
					if (!slots.is_empty()) {
						add_fact(card, "Slots", slots);
					}
				}
			}
		} break;
		case SYMBOL_HANDLER: {
			set_card(card, LANG_HOVER_HANDLER, "Handler", p_symbol.name, p_range);
			card.description = "The method of the script that an `on:` attribute calls.";
			card.doc_url = LangCatalog::get_event_docs_url();
			add_project_facts(card, p_doc, p_context, SYMBOL_HANDLER, p_symbol.name, "no `func` of this name in a script");
		} break;
		case SYMBOL_MODEL:
		case SYMBOL_MEMBER: {
			set_card(card, LANG_HOVER_MODEL, "Model", p_symbol.name, p_range);
			card.description = "A name of the script's model: `bind:` and `{{ }}` read it.";
			card.doc_url = LangCatalog::get_binding_docs_url();
			add_project_facts(card, p_doc, p_context, SYMBOL_MEMBER, p_symbol.name, "no variable, constant or signal of this name in a script");
		} break;
		case SYMBOL_SLOT: {
			set_card(card, LANG_HOVER_SLOT, "Slot", p_symbol.name.is_empty() ? String("(default)") : p_symbol.name, p_range);
			card.description = "A named place in a component's template where children of the host element go.";
			card.doc_url = LangCatalog::get_component_docs_url();
		} break;
		case SYMBOL_PATH: {
			set_card(card, LANG_HOVER_PATH, "File", p_symbol.name, p_range);
			card.description = "A file the text names; `res://` paths load from the project.";
		} break;
		default:
			break;
	}
	if (p_symbol.kind == SYMBOL_CLASS || p_symbol.kind == SYMBOL_ID) {
		add_specificity(card, p_doc, p_info, p_range.begin);
	}
	return card;
}

// The class, id or tag token of a selector as a card.
static LangHoverCard selector_token_card(const Ref<LangDocument> &p_doc, const LangPositionInfo &p_info, const LangToken &p_token, const String &p_text, const LangHoverContext &p_context) {
	LangHoverCard card;
	const LangRange range = p_token.range();
	switch (p_token.kind) {
		case TOKEN_CSS_SELECTOR_CLASS: {
			LangSymbol symbol;
			symbol.kind = SYMBOL_CLASS;
			symbol.name = p_text.substr(1);
			card = symbol_card(p_doc, symbol, range, p_context, p_info);
		} break;
		case TOKEN_CSS_SELECTOR_ID: {
			LangSymbol symbol;
			symbol.kind = SYMBOL_ID;
			symbol.name = p_text.substr(1);
			card = symbol_card(p_doc, symbol, range, p_context, p_info);
		} break;
		case TOKEN_CSS_SELECTOR_TAG: {
			if (p_text == "*") {
				set_card(card, LANG_HOVER_TYPE_SELECTOR, "Selector", "*", range);
				card.description = "The universal selector: every element. It adds nothing to the specificity.";
			} else if (p_context.snapshot.is_valid() && p_context.snapshot->find_component(p_text.to_lower())) {
				LangSymbol symbol;
				symbol.kind = SYMBOL_COMPONENT;
				symbol.name = p_text.to_lower();
				card = symbol_card(p_doc, symbol, range, p_context, p_info);
			} else {
				const LangDocEntry e = LangDocs::get_element(p_text);
				set_card(card, LANG_HOVER_TYPE_SELECTOR, "Type selector", p_text, range);
				card.description = e.found ? vformat("Selects every `<%s>` element. %s", p_text.to_lower(), e.description) : String("Selects every element of this tag name.");
				if (e.found) {
					set_support(card, e);
					card.doc_url = e.doc_url;
				}
			}
			add_specificity(card, p_doc, p_info, p_token.begin);
		} break;
		case TOKEN_CSS_SELECTOR_PSEUDO: {
			String name = p_text;
			const bool element = name.begins_with("::");
			while (name.begins_with(":")) {
				name = name.substr(1);
			}
			if (name.ends_with("(")) {
				name = name.substr(0, name.length() - 1);
			}
			const LangDocEntry e = element ? LangDocs::get_pseudo_element(name) : LangDocs::get_pseudo_class(name);
			// A single colon also writes the four old pseudo-elements.
			const LangDocEntry as_element = (!element && !e.found) ? LangDocs::get_pseudo_element(name) : LangDocEntry();
			const LangDocEntry &use = e.found ? e : as_element;
			const bool is_element = element || (!e.found && as_element.found);
			set_card(card, is_element ? LANG_HOVER_PSEUDO_ELEMENT : LANG_HOVER_PSEUDO_CLASS, is_element ? "Pseudo-element" : "Pseudo-class", (is_element ? "::" : ":") + name, range);
			if (use.found) {
				card.syntax = use.syntax;
				card.description = use.description;
				set_support(card, use);
				card.doc_url = use.doc_url;
			} else {
				card.has_support = true;
				card.support = LANG_SUPPORT_UNSUPPORTED;
				card.description = is_element ? "This is not a pseudo-element the engine knows, so a rule using it is dropped." : "This is not a pseudo-class the engine knows, so a rule using it is dropped.";
				card.problem = problem_in(p_doc, p_info.selector_range, "css.invalid-selector");
			}
			add_specificity(card, p_doc, p_info, p_token.begin);
		} break;
		case TOKEN_CSS_SELECTOR_ATTRIBUTE: {
			set_card(card, LANG_HOVER_ATTRIBUTE_SELECTOR, "Attribute selector", "[" + p_text + "]", range);
			card.description = "Selects elements by an attribute: `[a]` has it, `[a=v]` is exactly v, `[a~=v]` has v among words, `[a|=v]` is v or starts v-, `[a^=v]` starts with v, `[a$=v]` ends with v, `[a*=v]` contains v; an `i` flag ignores case.";
			add_specificity(card, p_doc, p_info, p_token.begin);
			card.has_support = true;
			card.support = LANG_SUPPORT_SUPPORTED;
		} break;
		case TOKEN_CSS_SELECTOR_COMBINATOR: {
			const LangDocEntry e = LangDocs::get_combinator(p_text);
			if (e.found) {
				set_card(card, LANG_HOVER_COMBINATOR, "Combinator", e.name, range);
				card.syntax = e.syntax;
				card.description = e.description;
				set_support(card, e);
			}
		} break;
		case TOKEN_CSS_SELECTOR_NESTING: {
			set_card(card, LANG_HOVER_NESTING, "Nesting selector", "&", range);
			card.description = "The selector of the parent rule, so a rule can be written inside the one it extends: `.btn { &:hover { ... } }`. It counts for the specificity of the parent's selector.";
			card.has_support = true;
			card.support = LANG_SUPPORT_SUPPORTED;
			add_specificity(card, p_doc, p_info, p_token.begin);
		} break;
		default:
			break;
	}
	return card;
}

static LangHoverCard at_rule_card(const String &p_text, const LangRange &p_range) {
	LangHoverCard card;
	const String name = p_text.begins_with("@") ? p_text.substr(1) : p_text;
	const LangDocEntry e = LangDocs::get_at_rule(name);
	set_card(card, LANG_HOVER_AT_RULE, "At-rule", "@" + name.to_lower(), p_range);
	if (e.found) {
		card.syntax = e.syntax;
		card.description = e.description;
		set_support(card, e);
		card.doc_url = e.doc_url;
	} else {
		card.has_support = true;
		card.support = LANG_SUPPORT_UNSUPPORTED;
		card.description = "This is not an at-rule the engine knows, so the rule is ignored.";
	}
	return card;
}

static bool is_ident_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '-' || p_c == '_';
}

// The name before the colon that ends the text before p_begin: `min-width` of `(min-width: 600px)`. Empty when no colon is there.
static String feature_before(const String &p_text, int p_begin) {
	int i = p_begin - 1;
	while (i >= 0 && (p_text[i] == ' ' || p_text[i] == '\t' || p_text[i] == '\n' || p_text[i] == '\r')) {
		i--;
	}
	if (i < 0 || p_text[i] != ':') {
		return String();
	}
	i--;
	while (i >= 0 && (p_text[i] == ' ' || p_text[i] == '\t')) {
		i--;
	}
	const int end = i + 1;
	while (i >= 0 && is_ident_char(p_text[i])) {
		i--;
	}
	return p_text.substr(i + 1, end - i - 1);
}

// A word or a number in the condition of a @media query, other than the feature's name: its value, a media type, an operator.
static LangHoverCard media_prelude_card(const Ref<LangDocument> &p_doc, const LangToken &p_token, const String &p_text) {
	LangHoverCard none;
	if (p_text.is_empty()) {
		return none;
	}
	const LangRange range = p_token.range();
	const char32_t first = p_text[0];
	if ((first >= '0' && first <= '9') || first == '.' || first == '-' || first == '+') {
		return unit_card(p_text, range);
	}
	if (!is_ident_char(first)) {
		return none;
	}
	const String feature = feature_before(p_doc->get_text(), p_token.begin);
	if (!feature.is_empty()) {
		const LangDocEntry e = LangDocs::get_media_value(feature, p_text);
		if (e.found) {
			LangHoverCard card;
			set_card(card, LANG_HOVER_MEDIA_VALUE, "Media feature value", p_text.to_lower(), range);
			card.description = e.description;
			add_fact(card, "Feature", "`" + feature.to_lower() + "`");
			card.has_support = true;
			card.support = LANG_SUPPORT_SUPPORTED;
			card.doc_url = e.doc_url;
			return card;
		}
		return none;
	}
	const LangDocEntry word = LangDocs::get_media_word(p_text);
	if (!word.found) {
		return none;
	}
	LangHoverCard card;
	set_card(card, LANG_HOVER_MEDIA_WORD, word.name == "and" || word.name == "or" || word.name == "not" || word.name == "only" ? "Media query operator" : "Media type", p_text.to_lower(), range);
	card.syntax = word.syntax;
	card.description = word.description;
	set_support(card, word);
	card.doc_url = word.doc_url;
	return card;
}

// The text of a <script> element: the engine runs none of it, and says so.
static LangHoverCard script_text_card(const LangRange &p_range) {
	LangHoverCard card;
	const LangDocEntry e = LangDocs::get_element("script");
	set_card(card, LANG_HOVER_SCRIPT_TEXT, "Script text", "<script>", p_range);
	card.description = "This text is not run: the engine reads no script that sits in a page. Put the code in a GDScript and name its methods in `on:click`, its members in `bind:text`.";
	card.has_support = true;
	card.support = LANG_SUPPORT_UNSUPPORTED;
	card.support_note = e.found ? e.support_note : String();
	card.doc_url = e.doc_url;
	return card;
}

static LangHoverCard html_token_card(const Ref<LangDocument> &p_doc, const LangPositionInfo &p_info, const LangToken &p_token, const String &p_text, const LangHoverContext &p_context) {
	LangHoverCard card;
	const LangRange range = p_token.range();
	switch (p_token.kind) {
		case TOKEN_HTML_TAG_NAME: {
			const String tag = p_text.to_lower();
			if (p_context.snapshot.is_valid() && p_context.snapshot->find_component(tag)) {
				LangSymbol symbol;
				symbol.kind = SYMBOL_COMPONENT;
				symbol.name = tag;
				card = symbol_card(p_doc, symbol, range, p_context, p_info);
				break;
			}
			const LangDocEntry e = LangDocs::get_element(tag);
			set_card(card, LANG_HOVER_ELEMENT, e.support == LANG_SUPPORT_EXTENSION ? "Godot element" : "HTML element", "<" + tag + ">", range);
			if (e.found) {
				card.description = e.description;
				set_support(card, e);
				card.doc_url = e.doc_url;
			} else {
				card.description = "Not a standard element: it is treated as an inline element with no meaning of its own. Name it like `inventory-slot` and add `components/inventory-slot.html` to make it a component.";
			}
			for (const LangElementInfo &info : LangCatalog::get_elements()) {
				if (info.name == tag && !info.attributes.is_empty()) {
					String attributes;
					for (const LangNameDoc &a : info.attributes) {
						attributes += (attributes.is_empty() ? "" : ", ") + String("`") + a.name + "`";
					}
					add_fact(card, "Attributes", attributes);
				}
			}
		} break;
		case TOKEN_HTML_ATTRIBUTE_NAME: {
			const String name = p_text.to_lower();
			const LangDocEntry e = LangDocs::get_attribute(p_info.tag, name);
			const LangComponentInfo *component = p_context.snapshot.is_valid() ? p_context.snapshot->find_component(p_info.tag) : nullptr;
			const LangComponentExport *exported = component ? component->find_export(name) : nullptr;
			if (exported) {
				// An exported variable of the component's script (task 636): the type and the default come with the name.
				set_card(card, LANG_HOVER_ATTRIBUTE, "Component property", name, range);
				card.syntax = vformat("%s=\"...\" (%s)", name, exported->type.is_empty() ? String("Variant") : exported->type);
				card.description = vformat("Sets the exported variable `%s` of the component's script%s, in the variable's own type: a number, a bool, a color, an enum's name, a vector as `x y`. `bind:attr.%s` passes a real value.", exported->variable, exported->default_text.is_empty() ? String() : vformat(" (default `%s`)", exported->default_text), name);
				card.has_support = true;
				card.support = LANG_SUPPORT_EXTENSION;
				card.doc_url = LangCatalog::get_component_docs_url();
				add_fact(card, "Type", exported->type.is_empty() ? String("Variant") : exported->type);
				if (!exported->default_text.is_empty()) {
					add_fact(card, "Default", exported->default_text);
				}
				add_fact(card, "Script", component->script_path);
				break;
			}
			set_card(card, LANG_HOVER_ATTRIBUTE, e.support == LANG_SUPPORT_EXTENSION ? "Godot attribute" : "HTML attribute", name, range);
			if (e.found) {
				card.description = e.description;
				set_support(card, e);
				card.doc_url = e.doc_url;
			} else {
				card.description = "Not an attribute the engine reads. It stays on the element, so `[" + name + "]` selectors and script can still see it.";
			}
		} break;
		case TOKEN_HTML_BIND_NAME: {
			const String rest = p_text.begins_with("bind:") ? p_text.substr(5) : p_text;
			const int dot = rest.find_char('.');
			const String head = dot < 0 ? rest : rest.substr(0, dot);
			bool found = false;
			for (const LangBindingKind &k : LangCatalog::get_binding_kinds()) {
				if (k.name == head) {
					set_card(card, LANG_HOVER_BINDING, "Binding", "bind:" + rest, range);
					card.syntax = k.syntax == card.title ? String() : k.syntax;
					card.description = k.description;
					card.has_support = true;
					card.support = LANG_SUPPORT_EXTENSION;
					card.doc_url = LangCatalog::get_binding_docs_url();
					found = true;
					break;
				}
			}
			if (!found) {
				set_card(card, LANG_HOVER_BINDING, "Binding", p_text, range);
				card.description = "Not a binding the engine knows.";
				card.has_support = true;
				card.support = LANG_SUPPORT_UNSUPPORTED;
				card.doc_url = LangCatalog::get_binding_docs_url();
			}
		} break;
		case TOKEN_HTML_ON_NAME: {
			const String event = p_text.begins_with("on:") ? p_text.substr(3) : p_text;
			set_card(card, LANG_HOVER_EVENT, "Event handler", "on:" + event, range);
			card.syntax = "on:<event>=\"method_name\"";
			card.description = LangCatalog::get_event_description(event);
			card.has_support = true;
			card.support = LANG_SUPPORT_EXTENSION;
			card.doc_url = LangCatalog::get_event_docs_url();
		} break;
		case TOKEN_HTML_CLASS_NAME: {
			LangSymbol symbol;
			symbol.kind = SYMBOL_CLASS;
			symbol.name = p_text;
			card = symbol_card(p_doc, symbol, range, p_context, p_info);
		} break;
		default:
			break;
	}
	return card;
}

// ---- The query ----

LangHoverCard LangHover::at_character(const Ref<LangDocument> &p_document, int p_offset, const LangHoverContext &p_context) {
	return _build(p_document, p_offset, false, p_context);
}

LangHoverCard LangHover::at_caret(const Ref<LangDocument> &p_document, int p_offset, const LangHoverContext &p_context) {
	return _build(p_document, p_offset, true, p_context);
}

LangHoverCard LangHover::_build(const Ref<LangDocument> &p_document, int p_offset, bool p_caret, const LangHoverContext &p_context) {
	LangHoverCard none;
	if (p_document.is_null() || p_document->get_file_kind() == FILE_UNKNOWN || p_document->get_file_kind() == FILE_SCRIPT) {
		return none;
	}
	const int length = p_document->get_text().length();
	if (p_offset < 0 || p_offset > length || (!p_caret && p_offset >= length)) {
		return none;
	}
	// A caret asks about the position, the mouse about the character: the position just after it.
	const LangPositionInfo info = p_document->query_position(p_caret ? p_offset : p_offset + 1);
	if (!info.has_token) {
		return none;
	}
	const LangToken token = info.token;
	if (p_caret ? !token.range().touches(p_offset) : !token.range().contains(p_offset)) {
		return none;
	}
	const String text = info.token_text;
	const LangRange range = token.range();

	switch (token.kind) {
		// ---- CSS ----
		case TOKEN_CSS_PROPERTY: {
			if (info.context == CONTEXT_CSS_AT_RULE_PRELUDE && info.at_rule != "supports") {
				LangDocEntry e = LangDocs::get_media_feature(text);
				if (!e.found) {
					// The features the engine evaluates that the documentation has no row of its own for: the probe's words.
					const LangMediaFeature *feature = LangMedia::find_feature(text.to_lower());
					if (!feature) {
						return none;
					}
					e.found = true;
					e.name = feature->name;
					e.syntax = feature->syntax;
					e.description = feature->description;
					e.support = feature->name.begins_with("-godot-") || feature->name == "input" ? LANG_SUPPORT_EXTENSION : LANG_SUPPORT_SUPPORTED;
					e.doc_url = LangCatalog::get_docs_url("tutorials/ui/html_ui/supported_css.html#at-rules");
				}
				LangHoverCard card;
				set_card(card, LANG_HOVER_MEDIA_FEATURE, "Media feature", text.to_lower(), range);
				card.syntax = e.syntax;
				card.description = e.description + (text.to_lower().begins_with("min-") ? " With `min-` the query is true from this value up." : (text.to_lower().begins_with("max-") ? " With `max-` the query is true up to this value." : String()));
				set_support(card, e);
				card.doc_url = e.doc_url;
				return card;
			}
			return property_card(p_document, text.to_lower(), range);
		}
		case TOKEN_CSS_CUSTOM_PROPERTY:
			return custom_property_card(p_document, text, range, true, p_context);
		case TOKEN_CSS_VAR_NAME:
			return custom_property_card(p_document, text, range, false, p_context);
		case TOKEN_CSS_VALUE_KEYWORD: {
			if (info.context == CONTEXT_CSS_AT_RULE_PRELUDE && (info.at_rule == "media" || info.at_rule == "container" || info.at_rule == "import")) {
				return media_prelude_card(p_document, token, text);
			}
			if (info.has_symbol && info.symbol.range.contains(range.begin) && info.symbol.range.end >= range.end && info.symbol.kind != SYMBOL_CUSTOM_PROPERTY) {
				return symbol_card(p_document, info.symbol, range, p_context, info);
			}
			return keyword_card(info.property.begins_with("--") ? String() : info.property, text, range, p_document);
		}
		case TOKEN_CSS_VALUE_NUMBER: {
			LangHoverCard card = unit_card(text, range);
			return card;
		}
		case TOKEN_CSS_VALUE_COLOR: {
			Color color;
			if (!StylesheetVariables::parse_color_text(text, color)) {
				return none;
			}
			LangHoverCard card;
			set_card(card, LANG_HOVER_COLOR, "Colour", text, range);
			card.description = "A colour written in hexadecimal: red, green and blue (and alpha, with four or eight digits).";
			add_fact(card, "Value", "`" + color_text(color) + "`");
			return card;
		}
		case TOKEN_CSS_VALUE_FUNCTION: {
			String name = text;
			if (name.ends_with("(")) {
				name = name.substr(0, name.length() - 1);
			}
			return function_card(name, range);
		}
		case TOKEN_CSS_IMPORTANT: {
			LangHoverCard card;
			set_card(card, LANG_HOVER_IMPORTANT, "Declaration flag", "!important", range);
			card.description = "Makes the declaration win over normal ones, whatever their specificity or order. Between two important declarations the usual rules decide. Use it sparingly: it is hard to override.";
			card.has_support = true;
			card.support = LANG_SUPPORT_SUPPORTED;
			return card;
		}
		case TOKEN_CSS_SELECTOR_CLASS:
		case TOKEN_CSS_SELECTOR_ID:
		case TOKEN_CSS_SELECTOR_TAG:
		case TOKEN_CSS_SELECTOR_PSEUDO:
		case TOKEN_CSS_SELECTOR_ATTRIBUTE:
		case TOKEN_CSS_SELECTOR_COMBINATOR:
		case TOKEN_CSS_SELECTOR_NESTING:
			return selector_token_card(p_document, info, token, text, p_context);
		case TOKEN_CSS_AT_KEYWORD:
			return at_rule_card(text, range);
		case TOKEN_CSS_AT_NAME: {
			if (info.has_symbol) {
				return symbol_card(p_document, info.symbol, range, p_context, info);
			}
			return none;
		}
		case TOKEN_CSS_KEYFRAME_SELECTOR: {
			LangHoverCard card;
			set_card(card, LANG_HOVER_KEYFRAME_SELECTOR, "Keyframe selector", text, range);
			const String lowered = text.to_lower();
			if (lowered == "from") {
				card.description = "The start of the animation: the same as `0%`.";
			} else if (lowered == "to") {
				card.description = "The end of the animation: the same as `100%`.";
			} else {
				card.description = "A moment of the animation, as a share of its duration. The declarations of the block are the values at that moment.";
			}
			card.has_support = true;
			card.support = LANG_SUPPORT_SUPPORTED;
			return card;
		}
		// ---- HTML ----
		case TOKEN_HTML_TAG_NAME:
		case TOKEN_HTML_ATTRIBUTE_NAME:
		case TOKEN_HTML_BIND_NAME:
		case TOKEN_HTML_ON_NAME:
		case TOKEN_HTML_CLASS_NAME:
			return html_token_card(p_document, info, token, text, p_context);
		case TOKEN_SCRIPT_TEXT:
		case TOKEN_SCRIPT_KEYWORD:
		case TOKEN_SCRIPT_STRING:
		case TOKEN_SCRIPT_NUMBER:
		case TOKEN_SCRIPT_PUNCT:
			if (info.has_symbol && (p_caret ? info.symbol.range.touches(p_offset) : info.symbol.range.contains(p_offset))) {
				return symbol_card(p_document, info.symbol, info.symbol.range, p_context, info);
			}
			return script_text_card(range);
		case TOKEN_HTML_ATTRIBUTE_VALUE:
		case TOKEN_EXPR_IDENT: {
			if (info.has_symbol && (p_caret ? info.symbol.range.touches(p_offset) : info.symbol.range.contains(p_offset))) {
				return symbol_card(p_document, info.symbol, info.symbol.range, p_context, info);
			}
			return none;
		}
		default:
			break;
	}
	// The values of a media query have no token kind of their own.
	if (info.context == CONTEXT_CSS_AT_RULE_PRELUDE && (info.at_rule == "media" || info.at_rule == "container" || info.at_rule == "import")) {
		return media_prelude_card(p_document, token, text);
	}
	return none;
}

} // namespace HtmlUI
