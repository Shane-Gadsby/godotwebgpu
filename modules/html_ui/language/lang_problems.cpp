/**************************************************************************/
/*  lang_problems.cpp                                                     */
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

#include "lang_problems.h"

#include "../layout/image_source.h"
#include "../style/style_engine.h"
#include "../view/html_component.h"
#include "lang_catalog.h"
#include "lang_navigation.h"
#include "lang_text.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

// `quit` in `get_tree().quit()` or `gm.go()`: the handler name follows a `.`.
bool called_on_something(const String &p_text, int p_begin) {
	int i = p_begin - 1;
	while (i >= 0 && lang_is_space(p_text[i])) {
		i--;
	}
	return i >= 0 && p_text[i] == '.';
}

// Whether any engine class or built-in type has a method of this name; read once.
bool is_engine_method_name(const String &p_name) {
	static const HashSet<StringName> names = []() {
		HashSet<StringName> r;
		LocalVector<StringName> classes;
		ClassDB::get_class_list(classes);
		for (const StringName &c : classes) {
			List<MethodInfo> methods;
			ClassDB::get_method_list(c, &methods, true);
			for (const MethodInfo &m : methods) {
				r.insert(m.name);
			}
		}
		for (int t = 0; t < Variant::VARIANT_MAX; t++) {
			List<StringName> methods;
			Variant::get_builtin_method_list((Variant::Type)t, &methods);
			for (const StringName &m : methods) {
				r.insert(m);
			}
		}
		return r;
	}();
	return names.has(StringName(p_name));
}

// ---- Names and spelling ----

const Vector<String> &supported_properties() {
	static Vector<String> names;
	if (names.is_empty()) {
		for (const StringName &n : css_get_supported_properties()) {
			names.push_back(String(n));
		}
	}
	return names;
}

// Properties CSS has (the specifications' indexes) in the list of ones this engine ignores, so "not supported yet" is told from a
// misspelling. Only read for a name css_is_supported_property() has already refused.
bool is_standard_property(const String &p_name) {
	static HashSet<String> standard;
	if (standard.is_empty()) {
		const String list = "align-content align-items align-self all anchor-name anchor-scope animation-composition animation-delay "
							"animation-direction animation-duration animation-fill-mode animation-iteration-count animation-name animation-play-state "
							"animation-range animation-range-end animation-range-start animation-timeline animation-timing-function appearance "
							"aspect-ratio backdrop-filter backface-visibility background-attachment background-blend-mode background-clip "
							"background-color background-image background-origin background-position background-position-x background-position-y "
							"background-repeat background-size baseline-shift block-size border-block border-block-color border-block-end "
							"border-block-end-color border-block-end-style border-block-end-width border-block-start border-block-start-color "
							"border-block-start-style border-block-start-width border-block-style border-block-width border-bottom-left-radius "
							"border-bottom-right-radius border-collapse border-end-end-radius border-end-start-radius border-image border-image-outset "
							"border-image-repeat border-image-slice border-image-source border-image-width border-inline border-inline-color "
							"border-inline-end border-inline-end-color border-inline-end-style border-inline-end-width border-inline-start "
							"border-inline-start-color border-inline-start-style border-inline-start-width border-inline-style border-inline-width "
							"border-spacing border-start-end-radius border-start-start-radius border-top-left-radius border-top-right-radius bottom "
							"box-decoration-break box-reflect box-shadow box-sizing break-after break-before break-inside caption-side caret caret-color "
							"clear clip clip-path clip-rule color color-interpolation color-interpolation-filters color-scheme column-count column-fill "
							"column-gap column-rule column-rule-color column-rule-style column-rule-width column-span column-width columns contain "
							"contain-intrinsic-block-size contain-intrinsic-height contain-intrinsic-inline-size contain-intrinsic-size "
							"contain-intrinsic-width container container-name container-type content content-visibility counter-increment counter-reset "
							"counter-set cursor cx cy d direction display dominant-baseline empty-cells fill fill-opacity fill-rule filter flex "
							"flex-basis flex-direction flex-flow flex-grow flex-shrink flex-wrap float flood-color flood-opacity font font-family "
							"font-feature-settings font-kerning font-language-override font-optical-sizing font-palette font-size font-size-adjust "
							"font-stretch font-style font-synthesis font-variant font-variant-alternates font-variant-caps font-variant-east-asian "
							"font-variant-emoji font-variant-ligatures font-variant-numeric font-variant-position font-variation-settings font-weight "
							"forced-color-adjust gap grid grid-area grid-auto-columns grid-auto-flow grid-auto-rows grid-column grid-column-end "
							"grid-column-start grid-row grid-row-end grid-row-start grid-template grid-template-areas grid-template-columns "
							"grid-template-rows hanging-punctuation height hyphenate-character hyphenate-limit-chars hyphens image-orientation "
							"image-rendering image-resolution initial-letter inline-size inset inset-block inset-block-end inset-block-start inset-inline "
							"inset-inline-end inset-inline-start isolation justify-content justify-items justify-self left letter-spacing lighting-color "
							"line-break line-clamp line-height list-style list-style-image list-style-position list-style-type margin margin-block "
							"margin-block-end margin-block-start margin-bottom margin-inline margin-inline-end margin-inline-start margin-left "
							"margin-right margin-top marker marker-end marker-mid marker-start mask mask-border mask-clip mask-composite mask-image "
							"mask-mode mask-origin mask-position mask-repeat mask-size mask-type masonry-auto-flow math-depth math-style max-block-size "
							"max-height max-inline-size max-width min-block-size min-height min-inline-size min-width mix-blend-mode object-fit "
							"object-position object-view-box offset offset-anchor offset-distance offset-path offset-position offset-rotate opacity "
							"order orphans outline outline-color outline-offset outline-style outline-width overflow overflow-anchor overflow-block "
							"overflow-clip-margin overflow-inline overflow-wrap overflow-x overflow-y overlay overscroll-behavior overscroll-behavior-block "
							"overscroll-behavior-inline overscroll-behavior-x overscroll-behavior-y padding padding-block padding-block-end "
							"padding-block-start padding-bottom padding-inline padding-inline-end padding-inline-start padding-left padding-right "
							"padding-top page page-break-after page-break-before page-break-inside paint-order perspective perspective-origin "
							"place-content place-items place-self pointer-events position position-anchor position-area position-try "
							"position-try-fallbacks position-try-order position-visibility print-color-adjust quotes r resize right rotate row-gap "
							"ruby-align ruby-overhang ruby-position rx ry scale scroll-behavior scroll-margin scroll-margin-block scroll-margin-bottom "
							"scroll-margin-inline scroll-margin-left scroll-margin-right scroll-margin-top scroll-padding scroll-padding-block "
							"scroll-padding-bottom scroll-padding-inline scroll-padding-left scroll-padding-right scroll-padding-top scroll-snap-align "
							"scroll-snap-stop scroll-snap-type scroll-timeline scroll-timeline-axis scroll-timeline-name scrollbar-color scrollbar-gutter "
							"scrollbar-width shape-image-threshold shape-margin shape-outside shape-rendering stop-color stop-opacity stroke "
							"stroke-dasharray stroke-dashoffset stroke-linecap stroke-linejoin stroke-miterlimit stroke-opacity stroke-width tab-size "
							"table-layout text-align text-align-last text-anchor text-combine-upright text-decoration text-decoration-color "
							"text-decoration-line text-decoration-skip-ink text-decoration-style text-decoration-thickness text-emphasis "
							"text-emphasis-color text-emphasis-position text-emphasis-style text-indent text-justify text-orientation text-overflow "
							"text-rendering text-shadow text-size-adjust text-transform text-underline-offset text-underline-position text-wrap "
							"text-wrap-mode text-wrap-style timeline-scope top touch-action transform transform-box transform-origin transform-style "
							"transition transition-behavior transition-delay transition-duration transition-property transition-timing-function "
							"translate unicode-bidi user-select vector-effect vertical-align view-timeline view-timeline-axis view-timeline-inset "
							"view-timeline-name view-transition-name visibility white-space white-space-collapse widows width will-change word-break "
							"word-spacing word-wrap writing-mode x y z-index zoom";
		for (const String &n : list.split(" ", false)) {
			standard.insert(n);
		}
	}
	return standard.has(p_name);
}

// "-webkit-box-shadow" gives "box-shadow"; the same name for one with no vendor prefix.
String strip_vendor_prefix(const String &p_name) {
	for (const char *prefix : { "-webkit-", "-moz-", "-ms-", "-o-", "-khtml-" }) {
		if (p_name.begins_with(prefix)) {
			return p_name.substr(String(prefix).length());
		}
	}
	return p_name;
}

bool property_is_supported(const String &p_name) {
	return css_is_supported_property(StringName(p_name));
}

// ---- Text helpers ----

String slice(const String &p_text, const LangRange &p_range) {
	return p_range.is_valid() && p_range.end <= p_text.length() ? p_text.substr(p_range.begin, p_range.length()) : String();
}

bool is_name_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c > 127;
}

// ---- The ignore comments ----

void read_ignored(const LangDocument &p_doc, Vector<String> &r_codes) {
	const String &text = p_doc.get_text();
	for (const LangToken &t : p_doc.get_tokens()) {
		if (t.kind != TOKEN_HTML_COMMENT && t.kind != TOKEN_CSS_COMMENT) {
			continue;
		}
		const String comment = text.substr(t.begin, t.end - t.begin);
		const int marker = comment.find("html-ui-ignore");
		if (marker < 0) {
			continue;
		}
		int i = marker + 14;
		while (i < comment.length()) {
			if (is_name_char(comment[i]) || comment[i] == '.') {
				int j = i;
				while (j < comment.length() && (is_name_char(comment[j]) || comment[j] == '.')) {
					j++;
				}
				String code = comment.substr(i, j - i);
				while (code.ends_with("-") || code.ends_with(".")) {
					code = code.substr(0, code.length() - 1); // The "-->" of an HTML comment.
				}
				if (!code.is_empty() && !r_codes.has(code)) {
					r_codes.push_back(code);
				}
				i = j;
			} else {
				i++;
			}
		}
	}
}

// ---- Finding ----

struct Finder {
	const LangDocument &doc;
	const ProjectIndexSnapshot *snap;
	const LangProblemOptions &options;
	const String &text;
	Vector<LangDiagnostic> out;
	HashSet<String> declared[SYMBOL_KIND_COUNT];
	HashSet<String> used[SYMBOL_KIND_COUNT];
	HashMap<int, LangRange> declaration_scopes; // Declaration start (file offset) -> through its ';'.
	Vector<String> handler_names; // the methods of the scripts the page can reach, made when the first unknown handler needs them
	bool handler_names_made = false;

	Finder(const LangDocument &p_doc, const ProjectIndexSnapshot *p_snapshot, const LangProblemOptions &p_options) :
			doc(p_doc), snap(p_snapshot), options(p_options), text(p_doc.get_text()) {}

	void add(LangSeverity p_severity, const LangRange &p_range, const String &p_code, const String &p_message, const LangRange &p_scope = LangRange()) {
		LangDiagnostic d;
		d.severity = p_severity;
		d.range = p_range;
		d.code = p_code;
		d.message = p_message;
		d.scope = p_scope;
		out.push_back(d);
	}

	void collect();
	void refine_document_diagnostics();
	void check_names();
	void check_files();
	void check_web_addresses();
	void check_unused_rules();
	void check_duplicates();

	bool known(LangSymbolKind p_kind, const String &p_name) const {
		return declared[p_kind].has(p_name) || snap->is_declared_outside(p_kind, p_name, doc.get_path()) || snap->is_named_by_script(p_name);
	}
	bool class_or_id_has_users(LangSymbolKind p_kind, const String &p_name) const;
};

void Finder::collect() {
	for (const LangSymbol &s : doc.get_symbols()) {
		(s.role == ROLE_DECLARATION ? declared : used)[s.kind].insert(s.name);
	}
	for (const LangSheet &sheet : doc.get_sheets()) {
		for (const CssRule &rule : sheet.data.rules) {
			for (const CssDeclaration &d : rule.declarations) {
				if (d.span.is_valid()) {
					declaration_scopes[d.span.begin + sheet.base] = LangRange(d.span.begin + sheet.base, d.span.end + sheet.base);
				}
			}
			for (const CssKeyframe &k : rule.at().keyframes) {
				for (const CssDeclaration &d : k.declarations) {
					if (d.span.is_valid()) {
						declaration_scopes[d.span.begin + sheet.base] = LangRange(d.span.begin + sheet.base, d.span.end + sheet.base);
					}
				}
			}
		}
	}
}

String nearest_property_hint(const String &p_name, String *r_best = nullptr) {
	const Vector<String> nearest = lang_nearest_names(p_name, supported_properties(), 1);
	if (nearest.is_empty()) {
		return String();
	}
	if (r_best) {
		*r_best = nearest[0];
	}
	return nearest[0];
}

void Finder::refine_document_diagnostics() {
	for (const LangDiagnostic &found : doc.get_diagnostics()) {
		LangDiagnostic d = found;
		if (d.code == "css.unknown-property" || d.code == "css.invalid-value") {
			HashMap<int, LangRange>::ConstIterator it = declaration_scopes.find(d.range.begin);
			if (it && d.code == "css.unknown-property") {
				d.scope = it->value;
			} else if (d.code == "css.invalid-value") {
				// The value's range is what is reported: its declaration is the one that ends at or after it, starting before it.
				for (const KeyValue<int, LangRange> &kv : declaration_scopes) {
					if (kv.value.begin <= d.range.begin && kv.value.end >= d.range.end && (!d.scope.is_valid() || kv.value.begin > d.scope.begin)) {
						d.scope = kv.value;
					}
				}
			}
		}
		if (d.code == "css.unknown-property") {
			const String name = d.property.to_lower();
			const String unprefixed = strip_vendor_prefix(name);
			if (is_standard_property(name) || (unprefixed != name && is_standard_property(unprefixed) && !property_is_supported(unprefixed))) {
				d.code = "css.unsupported-property";
				d.severity = SEVERITY_WARNING;
				d.message = vformat("'%s' is not supported yet, so this declaration is ignored.", d.property);
			} else if (unprefixed != name && property_is_supported(unprefixed)) {
				d.message = vformat("'%s' is a vendor prefix this engine does not read; the property is '%s'.", d.property, unprefixed);
			} else if (!name.begins_with("-") && property_is_supported("-godot-" + name)) {
				d.message = vformat("Unknown property '%s'. The engine's own is '-godot-%s'.", d.property, name);
			} else {
				const String best = nearest_property_hint(name);
				d.message = best.is_empty() ? vformat("Unknown property '%s', the declaration is ignored.", d.property) : vformat("Unknown property '%s', the declaration is ignored. Did you mean '%s'?", d.property, best);
			}
		} else if (d.code == "html.duplicate-attribute" || d.code == "html.empty-handler" || d.code == "html.empty-binding" || d.code == "html.unexpected-end-tag") {
			if (d.code == "html.unexpected-end-tag") {
				d.scope = d.range;
			} else {
				for (const HtmlSourceNode &n : doc.get_tree().nodes) {
					for (const HtmlSourceNode::Attr &a : n.attributes) {
						if ((d.code == "html.duplicate-attribute" ? a.name_span.begin == d.range.begin : a.span.begin == d.range.begin && a.span.end == d.range.end) && a.span.is_valid()) {
							d.scope = LangRange(a.span.begin, a.span.end);
						}
					}
				}
			}
		}
		out.push_back(d);
	}
}

bool Finder::class_or_id_has_users(LangSymbolKind p_kind, const String &p_name) const {
	if (p_kind == SYMBOL_CLASS) {
		return used[SYMBOL_CLASS].has(p_name) || snap->is_used_outside(SYMBOL_CLASS, p_name, doc.get_path()) || snap->is_named_by_script(p_name);
	}
	return declared[SYMBOL_ID].has(p_name) || snap->is_declared_outside(SYMBOL_ID, p_name, doc.get_path()) || snap->is_named_by_script(p_name);
}

void Finder::check_names() {
	const bool any_class_rules = !declared[SYMBOL_CLASS].is_empty() || snap->has_any_declaration(SYMBOL_CLASS);
	for (const LangSymbol &s : doc.get_symbols()) {
		if (s.role != ROLE_USAGE || s.name.is_empty() || !s.range.is_valid()) {
			continue;
		}
		switch (s.kind) {
			case SYMBOL_CLASS: {
				if (s.site != SITE_HTML_ATTRIBUTE_VALUE && s.site != SITE_HTML_ATTRIBUTE_NAME) {
					break;
				}
				if (!any_class_rules || s.name.contains_char('{') || s.name.contains_char('$') || s.name.contains_char('}') || known(SYMBOL_CLASS, s.name)) {
					break;
				}
				add(SEVERITY_INFORMATION, s.range, "html.unknown-class", vformat("No rule styles the class '%s', and no script names it.", s.name));
			} break;
			case SYMBOL_ID: {
				if (s.site != SITE_HTML_ATTRIBUTE_VALUE || s.name.contains_char('{') || known(SYMBOL_ID, s.name)) {
					break;
				}
				add(SEVERITY_WARNING, s.range, "html.unknown-id", vformat("No element has the id '%s'.", s.name));
			} break;
			case SYMBOL_CUSTOM_PROPERTY: {
				if (s.site != SITE_CSS_VALUE || s.name.begins_with("--theme-") || known(SYMBOL_CUSTOM_PROPERTY, s.name)) {
					break;
				}
				// var(--x, 10px): the author gave it a value for when it is missing.
				int i = s.range.end;
				while (i < text.length() && lang_is_space(text[i])) {
					i++;
				}
				if (i < text.length() && text[i] == ',') {
					break;
				}
				add(SEVERITY_WARNING, s.range, "css.unknown-variable", vformat("No style sheet declares the custom property '%s', so var() has no value here.", s.name));
			} break;
			case SYMBOL_KEYFRAMES: {
				if (s.site != SITE_CSS_VALUE || known(SYMBOL_KEYFRAMES, s.name)) {
					break;
				}
				add(SEVERITY_WARNING, s.range, "css.unknown-keyframes", vformat("There is no @keyframes named '%s'.", s.name));
			} break;
			case SYMBOL_HANDLER: {
				if (s.name.is_empty() || snap->is_declared_outside(SYMBOL_HANDLER, s.name, doc.get_path()) || ClassDB::has_method("Control", s.name)) {
					break;
				}
				if (called_on_something(text, s.range.begin) && is_engine_method_name(s.name)) {
					break; // `get_tree().quit()`, `items.clear()`: what it is called on is not known here, and the engine has such a method
				}
				// The nearest method of the scripts this page can reach (its component's, its screen's, then every other), told as the engine does (task 637).
				if (!handler_names_made) {
					handler_names_made = true;
					for (const LangSymbolLocation &m : snap->get_handler_candidates(doc.get_path())) {
						handler_names.push_back(m.symbol.name);
					}
				}
				const Vector<String> nearest = lang_nearest_names(s.name, handler_names, 1);
				add(SEVERITY_WARNING, s.range, "html.unknown-handler", vformat("No script of the project has a method '%s'.%s", s.name, nearest.is_empty() ? String() : vformat(" Did you mean '%s'?", nearest[0])));
			} break;
			case SYMBOL_COMPONENT: {
				if (s.site != SITE_HTML_TAG || s.detail != "start tag" || known(SYMBOL_COMPONENT, s.name)) {
					break;
				}
				bool ours = false;
				for (const LangElementInfo &e : LangCatalog::get_elements()) {
					ours = ours || e.name == s.name;
				}
				if (ours) {
					break;
				}
				add(SEVERITY_WARNING, s.range, "html.unknown-component", vformat("No component '%s': there is no components/%s.html, and no script registers it.", s.name, s.name));
			} break;
			case SYMBOL_SLOT: {
				if (known(SYMBOL_SLOT, s.name)) {
					break;
				}
				add(SEVERITY_INFORMATION, s.range, "html.unknown-slot", vformat("No component has a slot named '%s'.", s.name));
			} break;
			default:
				break;
		}
	}
}

// A picture, video, font or style sheet on a web address: HtmlView fetches none, so the page is drawn without it.
void Finder::check_web_addresses() {
	HashSet<String> seen;
	const auto report = [&](const String &p_url, const LangRange &p_range, bool p_css) {
		if (!seen.has(p_url)) {
			seen.insert(p_url);
			add(SEVERITY_WARNING, p_range, p_css ? "css.remote-file" : "html.remote-file", vformat("'%s' is not fetched: HtmlView loads files from the project only. Save the file into the project and point to it there.", p_url));
		}
	};
	for (const LangSymbol &s : doc.get_symbols()) {
		if (s.kind == SYMBOL_PATH && s.role == ROLE_USAGE && s.range.is_valid() && s.site != SITE_STRING && is_web_address(s.name)) {
			report(s.name, s.range, doc.get_file_kind() == FILE_CSS || s.site == SITE_CSS_VALUE || s.site == SITE_CSS_AT_RULE);
		}
	}
	// The HTML attributes: a web address is no path, so the document makes no symbol for it.
	for (const HtmlSourceNode &n : doc.get_tree().nodes) {
		if (n.type != HtmlSourceNode::ELEMENT) {
			continue;
		}
		const HtmlSourceNode::Attr *type = n.find_attribute("type");
		const HtmlSourceNode::Attr *rel = n.find_attribute("rel");
		for (const HtmlSourceNode::Attr &a : n.attributes) {
			if (!a.value_span.is_valid() || a.value.contains("{{")) {
				continue;
			}
			Vector<String> urls;
			get_web_resource_urls(n.tag, a.name, a.value, type ? type->value : String(), urls);
			if (n.tag == "link" && a.name == "href" && rel && (" " + rel->value.to_lower() + " ").contains(" stylesheet ") && is_web_address(a.value)) {
				urls.push_back(a.value.strip_edges());
			}
			for (const String &url : urls) {
				const int at = doc.get_text().find(url, a.value_span.begin);
				const bool written = at >= 0 && at + url.length() <= a.value_span.end; // (not when it holds a character reference)
				report(url, written ? LangRange(at, at + url.length()) : LangRange::from_span(a.value_span), false);
			}
		}
	}
}

// A path in the text that names a file of the project and no such file is there: a font, a picture, a style sheet, a page.
void Finder::check_files() {
	for (const LangSymbol &s : doc.get_symbols()) {
		if (s.kind != SYMBOL_PATH || s.role != ROLE_USAGE || !s.range.is_valid() || s.range.length() == 0 || s.name.contains_char('{') || s.name.contains_char('$')) {
			continue;
		}
		if (s.site == SITE_STRING) {
			continue; // A script's string may name a file for another reason.
		}
		const String resolved = lang_resolve_path(doc.get_path(), s.name);
		if (resolved.is_empty() || snap->has_document(resolved) || FileAccess::exists(resolved)) {
			continue;
		}
		const bool css = doc.get_file_kind() == FILE_CSS || s.site == SITE_CSS_VALUE || s.site == SITE_CSS_AT_RULE;
		add(SEVERITY_WARNING, s.range, css ? "css.missing-file" : "html.missing-file", vformat("There is no file '%s'.", resolved));
	}
}

// The class and id names a selector entry needs (outside :not(), :is(), brackets), "?" for one it cannot read.
void required_names(const String &p_selector, int p_begin, int p_end, Vector<Pair<LangSymbolKind, String>> &r_names, bool &r_unreadable) {
	int depth = 0;
	int bracket = 0;
	for (int i = p_begin; i < p_end; i++) {
		const char32_t c = p_selector[i];
		if (c == '\\') {
			r_unreadable = true;
			i++;
		} else if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < p_end && p_selector[j] != c) {
				j += p_selector[j] == '\\' ? 2 : 1;
			}
			i = j;
		} else if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth = MAX(0, depth - 1);
		} else if (c == '[') {
			bracket++;
		} else if (c == ']') {
			bracket = MAX(0, bracket - 1);
		} else if ((c == '.' || c == '#') && depth == 0 && bracket == 0 && i + 1 < p_end && is_name_char(p_selector[i + 1]) && !(p_selector[i + 1] >= '0' && p_selector[i + 1] <= '9' && c == '.')) {
			int j = i + 1;
			while (j < p_end && is_name_char(p_selector[j])) {
				j++;
			}
			r_names.push_back(Pair<LangSymbolKind, String>(c == '.' ? SYMBOL_CLASS : SYMBOL_ID, p_selector.substr(i + 1, j - i - 1)));
			i = j - 1;
		}
	}
}

void Finder::check_unused_rules() {
	for (const LangSheet &sheet : doc.get_sheets()) {
		if (sheet.declarations_only) {
			continue;
		}
		const String &src = sheet.data.source;
		for (const CssRule &rule : sheet.data.rules) {
			if (rule.type != CSS_RULE_STYLE || !rule.prelude_span.is_valid() || rule.prelude_span.end > src.length()) {
				continue;
			}
			// Entries of the comma list: the rule is unused when every entry needs a class or id nothing uses.
			Vector<Pair<LangSymbolKind, String>> dead_names;
			bool all_dead = true;
			bool unreadable = false;
			int entry_begin = rule.prelude_span.begin;
			int depth = 0;
			for (int i = rule.prelude_span.begin; i <= rule.prelude_span.end && all_dead; i++) {
				const bool at_end = i == rule.prelude_span.end;
				if (!at_end) {
					if (src[i] == '(' || src[i] == '[') {
						depth++;
					} else if (src[i] == ')' || src[i] == ']') {
						depth = MAX(0, depth - 1);
					}
				}
				if (at_end || (src[i] == ',' && depth == 0)) {
					Vector<Pair<LangSymbolKind, String>> names;
					required_names(src, entry_begin, i, names, unreadable);
					bool entry_dead = false;
					for (const Pair<LangSymbolKind, String> &n : names) {
						if (!class_or_id_has_users(n.first, n.second)) {
							entry_dead = true;
							dead_names.push_back(n);
							break;
						}
					}
					all_dead = entry_dead && !unreadable;
					entry_begin = i + 1;
				}
			}
			if (!all_dead || dead_names.is_empty()) {
				continue;
			}
			String list;
			HashSet<String> seen;
			for (const Pair<LangSymbolKind, String> &n : dead_names) {
				const String shown = String(n.first == SYMBOL_CLASS ? "." : "#") + n.second;
				if (!seen.has(shown)) {
					seen.insert(shown);
					list += (list.is_empty() ? "" : ", ") + shown;
				}
			}
			const LangRange selector(rule.prelude_span.begin + sheet.base, rule.prelude_span.end + sheet.base);
			const LangRange whole(rule.span.begin + sheet.base, rule.span.end + sheet.base);
			LangDiagnostic d;
			d.severity = SEVERITY_HINT;
			d.range = lang_trim_range(text, selector.begin, selector.end);
			d.code = "css.unused-rule";
			d.message = vformat("Unused rule: nothing in the project uses %s, so it matches no element.", list);
			d.selector = slice(text, d.range);
			d.scope = whole;
			out.push_back(d);
		}
	}
}

void Finder::check_duplicates() {
	for (const LangSheet &sheet : doc.get_sheets()) {
		const String &src = sheet.data.source;
		for (const CssRule &rule : sheet.data.rules) {
			if (rule.type != CSS_RULE_STYLE) {
				continue;
			}
			for (int i = 0; i < rule.declarations.size(); i++) {
				const CssDeclaration &a = rule.declarations[i];
				if (!a.span.is_valid() || !a.value_span.is_valid()) {
					continue;
				}
				for (int j = i + 1; j < rule.declarations.size(); j++) {
					const CssDeclaration &b = rule.declarations[j];
					if (b.name != a.name || !b.value_span.is_valid()) {
						continue;
					}
					const String av = src.substr(a.value_span.begin, a.value_span.end - a.value_span.begin).strip_edges();
					const String bv = src.substr(b.value_span.begin, b.value_span.end - b.value_span.begin).strip_edges();
					const LangRange name_range(a.span.begin + sheet.base, a.span.begin + sheet.base + String(a.name).length());
					const LangRange scope(a.span.begin + sheet.base, a.span.end + sheet.base);
					LangDiagnostic d;
					d.range = name_range;
					d.code = "css.duplicate-property";
					d.property = a.name;
					d.value = av;
					d.scope = scope;
					if (av == bv) {
						d.severity = SEVERITY_WARNING;
						d.message = vformat("'%s' is declared twice with the same value.", String(a.name));
					} else {
						d.severity = SEVERITY_HINT;
						d.message = vformat("'%s' is declared again below, and that one wins.", String(a.name));
					}
					out.push_back(d);
					break; // Once per declaration: the next repeat is reported against this one.
				}
			}
		}
	}
}

struct ProblemLess {
	bool operator()(const LangDiagnostic &a, const LangDiagnostic &b) const {
		if (a.range.begin != b.range.begin) {
			return a.range.begin < b.range.begin;
		}
		return a.severity < b.severity;
	}
};

} // namespace

const char *lang_severity_name(LangSeverity p_severity) {
	switch (p_severity) {
		case SEVERITY_ERROR:
			return "error";
		case SEVERITY_WARNING:
			return "warning";
		case SEVERITY_INFORMATION:
			return "information";
		case SEVERITY_HINT:
			return "hint";
	}
	return "warning";
}

Vector<String> lang_get_ignored_codes(const LangDocument &p_doc) {
	Vector<String> codes;
	read_ignored(p_doc, codes);
	return codes;
}

Vector<LangDiagnostic> lang_find_problems(const LangDocument &p_doc, const ProjectIndexSnapshot *p_snapshot, const LangProblemOptions &p_options) {
	Finder f(p_doc, p_snapshot, p_options);
	f.collect();
	f.refine_document_diagnostics();
	if (p_snapshot && p_doc.get_file_kind() != FILE_SCRIPT && p_doc.get_file_kind() != FILE_UNKNOWN) {
		if (p_options.unknown_names) {
			f.check_names();
		}
		if (p_options.unused_rules) {
			f.check_unused_rules();
		}
		if (p_options.missing_files) {
			f.check_files();
		}
	}
	if (p_options.missing_files && p_doc.get_file_kind() != FILE_SCRIPT && p_doc.get_file_kind() != FILE_UNKNOWN) {
		f.check_web_addresses();
	}
	if (p_options.duplicate_properties) {
		f.check_duplicates();
	}
	Vector<String> ignored;
	read_ignored(p_doc, ignored);
	Vector<LangDiagnostic> result;
	for (const LangDiagnostic &d : f.out) {
		if (d.severity != SEVERITY_ERROR && (ignored.has(d.code) || ignored.has("all"))) {
			continue;
		}
		result.push_back(d);
	}
	result.sort_custom<ProblemLess>();
	return result;
}

} // namespace HtmlUI
