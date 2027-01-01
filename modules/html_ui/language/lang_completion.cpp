/**************************************************************************/
/*  lang_completion.cpp                                                   */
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

#include "lang_completion.h"

#include "../css/css_types.h"
#include "../style/css_values.h"
#include "../style/style_engine.h"
#include "lang_catalog.h"
#include "lang_dialect.h"
#include "lang_emmet.h"
#include "lang_expression.h"
#include "lang_media.h"
#include "lang_model.h"
#include "lang_values.h"

#include "core/os/mutex.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

const char *lang_completion_kind_name(LangCompletionKind p_kind) {
	static const char *names[COMPLETION_KIND_COUNT] = {
		"property", "value", "unit", "function", "color", "class", "id", "custom-property", "tag", "dialect-tag", "component", "attribute",
		"binding", "event", "handler", "member", "row-variable", "keyword", "pseudo-class", "pseudo-element", "at-rule", "keyframes", "font",
		"path", "slot", "action", "emmet", "template", "media-feature", "method"
	};
	return p_kind < COMPLETION_KIND_COUNT ? names[p_kind] : "";
}

namespace {

// ---- Standard words ----

struct WordDoc {
	const char *name;
	const char *description;
};

// The elements of the HTML standard that a page of this dialect may use (the engine's HTML parser reads all of them; the dialect's own
// elements and the project's components come from LangCatalog and the index). Words only: nothing here says what the engine renders.
const WordDoc STANDARD_TAGS[] = {
	{ "a", "A link to another page, or to a place in this one." },
	{ "abbr", "An abbreviation." },
	{ "address", "Contact information." },
	{ "article", "A self-contained piece of content." },
	{ "aside", "Content beside the main flow." },
	{ "audio", "A sound." },
	{ "b", "Text in a stronger voice, without extra importance." },
	{ "bdi", "Text isolated from its surroundings for bidirectional layout." },
	{ "bdo", "Text with its direction overridden." },
	{ "blockquote", "A quotation set apart as a block." },
	{ "area", "A clickable region of an image map." },
	{ "base", "The base address of the page's relative links." },
	{ "body", "The content of the page." },
	{ "br", "A line break." },
	{ "button", "A button." },
	{ "canvas", "A drawing surface." },
	{ "caption", "The title of a table." },
	{ "cite", "The title of a work." },
	{ "code", "A fragment of code." },
	{ "col", "A column of a table." },
	{ "colgroup", "A group of table columns." },
	{ "data", "Content with a machine readable value." },
	{ "datalist", "Suggestions for an input." },
	{ "dd", "The description in a description list." },
	{ "del", "Removed text." },
	{ "details", "A disclosure widget." },
	{ "dfn", "The term being defined." },
	{ "dialog", "A dialog box." },
	{ "div", "A generic block container." },
	{ "dl", "A description list." },
	{ "dt", "The term in a description list." },
	{ "em", "Emphasised text." },
	{ "embed", "An external application or content." },
	{ "fieldset", "A group of form controls." },
	{ "figcaption", "The caption of a figure." },
	{ "figure", "Self-contained content with an optional caption." },
	{ "footer", "The footer of a section or page." },
	{ "form", "A form." },
	{ "h1", "A top level heading." },
	{ "h2", "A second level heading." },
	{ "h3", "A third level heading." },
	{ "h4", "A fourth level heading." },
	{ "h5", "A fifth level heading." },
	{ "h6", "A sixth level heading." },
	{ "head", "The page's metadata." },
	{ "header", "Introductory content of a section or page." },
	{ "hgroup", "A heading and its subheading." },
	{ "hr", "A thematic break." },
	{ "html", "The root of the page." },
	{ "i", "Text in an alternate voice." },
	{ "iframe", "A nested page." },
	{ "img", "An image." },
	{ "input", "A form control." },
	{ "ins", "Inserted text." },
	{ "kbd", "Keyboard input." },
	{ "label", "A caption for a form control." },
	{ "legend", "The caption of a fieldset." },
	{ "li", "A list item." },
	{ "link", "A link to an external resource, usually a style sheet." },
	{ "main", "The main content of the page." },
	{ "map", "An image map." },
	{ "mark", "Highlighted text." },
	{ "menu", "A list of commands." },
	{ "meta", "Metadata." },
	{ "meter", "A scalar measurement in a range." },
	{ "nav", "Navigation links." },
	{ "noscript", "Content for when scripting is off." },
	{ "object", "An external resource." },
	{ "ol", "An ordered list." },
	{ "optgroup", "A group of options." },
	{ "option", "An option of a select." },
	{ "param", "A parameter of an object." },
	{ "output", "The result of a calculation." },
	{ "p", "A paragraph." },
	{ "picture", "An image with several sources." },
	{ "pre", "Preformatted text." },
	{ "progress", "A progress bar." },
	{ "q", "An inline quotation." },
	{ "rp", "Ruby fallback parentheses." },
	{ "rt", "Ruby annotation text." },
	{ "ruby", "Ruby annotation." },
	{ "s", "Text that is no longer accurate." },
	{ "samp", "Sample output." },
	{ "script", "A script." },
	{ "search", "A search or filtering region." },
	{ "section", "A section of the page." },
	{ "select", "A drop-down list." },
	{ "selectedcontent", "A copy of the selected option's content, shown in a customisable select." },
	{ "slot", "A placeholder of a web component's shadow tree." },
	{ "small", "Side comments and small print." },
	{ "source", "A media source." },
	{ "span", "A generic inline container." },
	{ "strong", "Text of strong importance." },
	{ "style", "A style sheet." },
	{ "sub", "Subscript." },
	{ "summary", "The visible part of a details element." },
	{ "sup", "Superscript." },
	{ "svg", "An inline SVG image." },
	{ "table", "A table." },
	{ "tbody", "The body rows of a table." },
	{ "td", "A table cell." },
	{ "template", "Content that is not rendered." },
	{ "textarea", "A multi-line text input." },
	{ "tfoot", "The footer rows of a table." },
	{ "th", "A table header cell." },
	{ "thead", "The header rows of a table." },
	{ "time", "A date or time." },
	{ "title", "The title of the page." },
	{ "tr", "A table row." },
	{ "track", "A text track of a media element." },
	{ "u", "Underlined text." },
	{ "ul", "An unordered list." },
	{ "var", "A variable." },
	{ "video", "A video." },
	{ "wbr", "A line break opportunity." },
};

// Attributes of any element.
const WordDoc GLOBAL_ATTRIBUTES[] = {
	{ "class", "The classes of the element, separated by spaces." },
	{ "id", "A unique name for the element." },
	{ "style", "Inline CSS declarations." },
	{ "title", "Text for a tooltip." },
	{ "lang", "The language of the content." },
	{ "dir", "The text direction: ltr, rtl or auto." },
	{ "hidden", "The element is not shown." },
	{ "tabindex", "Where the element is in the focus order." },
	{ "role", "The accessibility role of the element." },
	{ "slot", "The named slot of a component the element goes into." },
	{ "contenteditable", "The content can be edited." },
	{ "draggable", "The element can be dragged." },
	{ "autofocus", "The element takes the focus when the page opens." },
	{ "accesskey", "A key that focuses or presses the element when held with Alt." },
	{ "data-shortcut", "An input action that presses the element." },
	{ "inert", "The element and its content take no input." },
	{ "aria-label", "A label for assistive technology." },
	{ "aria-labelledby", "The id of the element that labels this one." },
	{ "aria-describedby", "The id of the element that describes this one." },
	{ "aria-hidden", "Hides the element from assistive technology." },
	{ "aria-expanded", "Whether the element it controls is expanded." },
	{ "aria-controls", "The id of the element this one controls." },
	{ "aria-live", "How changes to the element are announced." },
};

struct TagAttributes {
	const char *tags; // Space separated.
	const char *attributes; // Space separated; a name ending in ? is written with no value.
};

const TagAttributes TAG_ATTRIBUTES[] = {
	{ "a", "href target rel download" },
	{ "img", "src alt width height loading srcset sizes" },
	{ "input", "type name value placeholder disabled? readonly? required? checked? min max step maxlength minlength pattern autocomplete multiple? accept" },
	{ "button", "type name value disabled?" },
	{ "label", "for" },
	{ "form", "action method" },
	{ "select", "name multiple? disabled? required?" },
	{ "option", "value selected? disabled? label" },
	{ "textarea", "name rows cols placeholder disabled? readonly? required? maxlength" },
	{ "video audio", "src controls? autoplay? loop? muted? preload poster width height" },
	{ "source", "src type media srcset sizes" },
	{ "link", "rel href type media" },
	{ "meta", "name content charset" },
	{ "script", "src type defer? async?" },
	{ "td th", "colspan rowspan headers" },
	{ "progress meter", "value max min low high optimum" },
	{ "details dialog", "open?" },
	{ "iframe", "src width height loading" },
	{ "ol", "start reversed? type" },
	{ "li", "value" },
	{ "time", "datetime" },
	{ "canvas svg", "width height" },
	{ "fieldset", "disabled? name" },
	{ "optgroup", "label disabled?" },
	{ "slot", "name" },
};

struct ValueSet {
	const char *tag; // "" for any
	const char *attribute;
	const char *values;
};

const ValueSet ATTRIBUTE_VALUES[] = {
	{ "input", "type", "text password number email tel url search checkbox radio range color date datetime-local month time week file hidden button submit reset image" },
	{ "button", "type", "button submit reset" },
	{ "a", "target", "_blank _self _parent _top" },
	{ "form", "method", "get post dialog" },
	{ "", "dir", "ltr rtl auto" },
	{ "", "loading", "lazy eager" },
	{ "", "preload", "none metadata auto" },
	{ "", "draggable", "true false" },
	{ "", "contenteditable", "true false plaintext-only" },
	{ "", "aria-hidden", "true false" },
	{ "", "aria-expanded", "true false" },
	{ "", "aria-live", "off polite assertive" },
	{ "", "role", "button checkbox dialog link list listitem menu menuitem navigation progressbar radio slider switch tab tablist tabpanel textbox" },
};

// At-rule names that may be tried against the parser, and what each is for.
const WordDoc AT_RULES[] = {
	{ "media", "Rules that apply while a media query matches." },
	{ "supports", "Rules that apply when the engine supports a declaration." },
	{ "keyframes", "The steps of an animation." },
	{ "font-face", "A font the style sheet brings." },
	{ "layer", "A cascade layer." },
	{ "container", "Rules that apply to a size or style of a container." },
	{ "property", "A typed custom property with an initial value." },
	{ "import", "Another style sheet." },
	{ "scope", "Rules that apply inside a part of the tree." },
	{ "starting-style", "The style an element has when it first appears." },
	{ "counter-style", "A custom counter style." },
	{ "position-try", "A fallback position for anchored elements." },
	{ "view-transition", "Opts a page in to view transitions." },
	{ "namespace", "An XML namespace." },
	{ "page", "Rules for printed pages." },
	{ "font-feature-values", "Named font feature values." },
	{ "charset", "The encoding of the style sheet." },
};

const char *GENERIC_FAMILIES = "serif sans-serif monospace cursive fantasy system-ui ui-serif ui-sans-serif ui-monospace ui-rounded math emoji fangsong";

// ---- Text helpers ----

bool is_ident_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c > 127;
}

bool is_attr_name_char(char32_t c) {
	return is_ident_char(c) || c == ':' || c == '.' || c == '@';
}

int scan_back(const String &p_text, int p_offset, bool (*p_pred)(char32_t)) {
	int i = p_offset;
	while (i > 0 && p_pred(p_text[i - 1])) {
		i--;
	}
	return i;
}

int scan_forward(const String &p_text, int p_offset, bool (*p_pred)(char32_t)) {
	int i = p_offset;
	while (i < p_text.length() && p_pred(p_text[i])) {
		i++;
	}
	return i;
}

bool is_value_char(char32_t c) {
	return is_ident_char(c) || c == '.' || c == '%' || c == '#' || c == '!' || c == '+';
}

bool starts_numeric(const String &p_run) {
	if (p_run.is_empty()) {
		return false;
	}
	int i = 0;
	if (p_run[0] == '+' || p_run[0] == '-') {
		i = 1;
	}
	if (i < p_run.length() && p_run[i] == '.') {
		i++;
	}
	return i < p_run.length() && p_run[i] >= '0' && p_run[i] <= '9';
}

// The end of the number a run starts with: `12.5` in `12.5px`.
int number_end(const String &p_run) {
	int i = 0;
	if (i < p_run.length() && (p_run[i] == '+' || p_run[i] == '-')) {
		i++;
	}
	while (i < p_run.length() && ((p_run[i] >= '0' && p_run[i] <= '9') || p_run[i] == '.')) {
		i++;
	}
	return i;
}

// ---- Items ----

struct Builder {
	Vector<LangCompletionItem> items;
	HashSet<String> seen;

	LangCompletionItem &add(LangCompletionKind p_kind, const String &p_label, const String &p_insert, const String &p_detail, const String &p_doc, int p_rank) {
		LangCompletionItem item;
		item.kind = p_kind;
		item.label = p_label;
		item.insert = p_insert;
		item.detail = p_detail;
		item.documentation = p_doc;
		item.rank = p_rank;
		if (seen.has(p_label)) {
			// The first of a label wins: the contexts list the most specific source first.
			dummy = item;
			return dummy;
		}
		seen.insert(p_label);
		items.push_back(item);
		return items.write[items.size() - 1];
	}

private:
	LangCompletionItem dummy;
};

String join_code(const Vector<String> &p_names, int p_max) {
	String out;
	for (int i = 0; i < p_names.size() && i < p_max; i++) {
		out += (i ? ", `" : "`") + p_names[i] + "`";
	}
	if (p_names.size() > p_max) {
		out += ", ...";
	}
	return out;
}

bool is_vendor_alias(const String &p_name) {
	return p_name.begins_with("-webkit-") || p_name.begins_with("-moz-") || p_name.begins_with("-ms-") || p_name.begins_with("-o-");
}

struct Env {
	const LangDocument &doc;
	const Ref<ProjectIndexSnapshot> &snapshot;
	const LangCompletionEnvironment &env;
	LangPositionInfo info;
	int offset;
	bool forced;
	const String &text;
};

// Counts of the names a document uses, from its tokens: what ranks the properties it already uses higher.
HashMap<String, int> property_use_counts(const LangDocument &p_doc) {
	HashMap<String, int> counts;
	for (const LangToken &t : p_doc.get_tokens()) {
		if (t.kind == TOKEN_CSS_PROPERTY) {
			counts[p_doc.get_text_in(t.range()).to_lower()]++;
		}
	}
	return counts;
}

// ---- Names from the project ----

struct NameSource {
	String name;
	int declarations = 0;
	int usages = 0;
	String detail;
	String file;
};

struct NameSourceLess {
	bool operator()(const NameSource &a, const NameSource &b) const {
		const int ua = a.declarations + a.usages;
		const int ub = b.declarations + b.usages;
		return ua != ub ? ua > ub : a.name < b.name;
	}
};

// The project's names of a kind merged with the document's own (an unsaved edit is not in the index yet), most used first.
Vector<NameSource> names_of(const Env &p_e, LangSymbolKind p_kind) {
	HashMap<String, NameSource> merged;
	if (p_e.snapshot.is_valid()) {
		for (const LangNameInfo &n : p_e.snapshot->get_names(p_kind)) {
			NameSource s;
			s.name = n.name;
			s.declarations = n.declarations;
			s.usages = n.usages;
			s.detail = n.detail;
			s.file = n.file;
			merged[n.name] = s;
		}
		// The index holds the saved text of this file: take the document's own counts instead of adding to it.
		const String path = p_e.doc.get_path();
		if (!path.is_empty() && p_e.snapshot->has_document(path)) {
			const Ref<LangDocument> saved = p_e.snapshot->get_document(path);
			if (saved.is_valid()) {
				for (const LangSymbol &s : saved->get_symbols()) {
					if (s.kind != p_kind) {
						continue;
					}
					HashMap<String, NameSource>::Iterator it = merged.find(s.name);
					if (it) {
						(s.role == ROLE_DECLARATION ? it->value.declarations : it->value.usages)--;
					}
				}
			}
		}
	}
	for (const LangSymbol &s : p_e.doc.get_symbols()) {
		if (s.kind != p_kind) {
			continue;
		}
		NameSource &n = merged[s.name];
		n.name = s.name;
		(s.role == ROLE_DECLARATION ? n.declarations : n.usages)++;
		if (n.detail.is_empty() && s.role == ROLE_DECLARATION) {
			n.detail = s.detail;
		}
		if (n.file.is_empty()) {
			n.file = p_e.doc.get_path();
		}
	}
	Vector<NameSource> out;
	for (const KeyValue<String, NameSource> &kv : merged) {
		if (kv.value.declarations + kv.value.usages > 0) {
			out.push_back(kv.value);
		}
	}
	out.sort_custom<NameSourceLess>();
	return out;
}

String uses_text(const NameSource &p_n) {
	String out;
	if (p_n.declarations > 0) {
		out += vformat("Declared %d", p_n.declarations) + (p_n.declarations == 1 ? " time" : " times");
	}
	if (p_n.usages > 0) {
		out += (out.is_empty() ? "Used " : ", used ") + itos(p_n.usages) + (p_n.usages == 1 ? " time" : " times");
	}
	return out;
}

String file_name_of(const String &p_path) {
	return p_path.get_file();
}

// ---- Each kind of name ----

void add_classes(Builder &b, const Env &e, const String &p_prefix, int p_rank) {
	const Vector<NameSource> names = names_of(e, SYMBOL_CLASS);
	for (int i = 0; i < names.size(); i++) {
		const NameSource &n = names[i];
		const String detail = n.declarations > 0 && !n.file.is_empty() ? file_name_of(n.file) : String("class");
		b.add(COMPLETION_CLASS, p_prefix + n.name, p_prefix + n.name, detail, "Class `" + n.name + "`. " + uses_text(n) + "." + (n.detail.is_empty() ? String() : " Rule: `" + n.detail + "`."), p_rank + i);
	}
}

void add_ids(Builder &b, const Env &e, const String &p_prefix, int p_rank) {
	const Vector<NameSource> names = names_of(e, SYMBOL_ID);
	for (int i = 0; i < names.size(); i++) {
		const NameSource &n = names[i];
		b.add(COMPLETION_ID, p_prefix + n.name, p_prefix + n.name, "id", "Id `" + n.name + "`. " + uses_text(n) + ".", p_rank + i);
	}
}

// A custom property as an item: its value is the detail, and the swatch when it resolves to a colour.
// With p_property, the ones whose value the property takes (the engine says) come first: a colour for color, a length for margin.
void add_custom_properties(Builder &b, const Env &e, const String &p_wrap_open, const String &p_wrap_close, int p_rank, const String &p_property) {
	const Vector<NameSource> names = names_of(e, SYMBOL_CUSTOM_PROPERTY);
	for (int i = 0; i < names.size(); i++) {
		const NameSource &n = names[i];
		Color color;
		bool is_color = false;
		if (e.snapshot.is_valid()) {
			is_color = e.snapshot->get_variable_index().resolve_color(n.name, e.doc.get_path(), color);
		}
		const String insert = p_wrap_open + n.name + p_wrap_close;
		const bool fits = p_property.is_empty() || (!n.detail.is_empty() && LangValues::is_valid_value(p_property, n.detail));
		LangCompletionItem &item = b.add(COMPLETION_CUSTOM_PROPERTY, insert, insert, n.detail.is_empty() ? String("custom property") : n.detail, "Custom property `" + n.name + "`" + (n.detail.is_empty() ? String() : " = `" + n.detail + "`") + ". " + uses_text(n) + ".", p_rank + (fits ? 0 : 500) + i);
		if (is_color) {
			item.has_color = true;
			item.color = color;
		}
	}
	for (const LangNameDoc &family : LangCatalog::get_custom_property_families()) {
		b.add(COMPLETION_CUSTOM_PROPERTY, p_wrap_open + family.name, p_wrap_open + family.name, "custom property family", family.description, p_rank + 900);
	}
}

void add_component_tags(Builder &b, const Env &e, int p_rank) {
	if (!e.snapshot.is_valid()) {
		return;
	}
	for (const LangComponentInfo &c : e.snapshot->get_components()) {
		b.add(COMPLETION_COMPONENT, c.tag, c.tag, "component", vformat("A component of this project, from `%s`.", c.html_path), p_rank);
	}
}

void add_tags(Builder &b, const Env &e, int p_rank) {
	add_component_tags(b, e, p_rank);
	for (const LangElementInfo &el : LangCatalog::get_elements()) {
		b.add(COMPLETION_DIALECT_TAG, el.name, el.name, "HTML UI element", el.description, p_rank + 10);
	}
	int i = 0;
	for (const WordDoc &t : STANDARD_TAGS) {
		b.add(COMPLETION_TAG, t.name, t.name, "element", t.description, p_rank + 100 + i++);
	}
}

// ---- What the selector parser takes ----

struct PseudoLists {
	Vector<String> classes; // Simple, in the parser's table order, sorted.
	Vector<String> functional; // `not(`, `nth-child(`: tried against the parser with sample arguments.
	Vector<String> elements; // `before`, `-godot-...`
};

bool selector_parses(const String &p_selector) {
	SelectorList list;
	return css_parse_selector_list(p_selector, list) && !list.selectors.is_empty();
}

const PseudoLists &pseudo_lists() {
	// Built by whichever thread asks first (the language service runs on workers); the lock is held to the end, so nobody reads half.
	static Mutex build_lock;
	MutexLock lock(build_lock);
	static PseudoLists lists;
	static bool done = false;
	if (done) {
		return lists;
	}
	done = true;
	for (const char *name_text : { "before", "after", "first-line", "first-letter", "marker", "placeholder", "selection", "backdrop", "details-content", "file-selector-button", "cue", "grammar-error", "spelling-error", "target-text", "highlight(x)", "part(x)", "slotted(a)" }) {
		const String n = name_text;
		const String name = n.get_slicec('(', 0);
		if (selector_parses("a::" + n)) {
			lists.elements.push_back(name);
		}
	}
	for (const String &n : css_get_pseudo_class_names()) {
		if (lists.elements.has(n) || n.begins_with("-godot-media")) {
			continue; // The one colon spellings of before, after and the other pseudo-elements.
		}
		lists.classes.push_back(n);
	}
	lists.classes.sort();
	for (const char *name_text : { "not", "is", "where", "has", "nth-child", "nth-last-child", "nth-of-type", "nth-last-of-type", "lang", "dir", "host", "host-context", "state", "current", "past", "future" }) {
		const String n = name_text;
		for (const char *arg : { "a", "2n+1", "ltr", "en", "x" }) {
			if (selector_parses("a:" + n + "(" + String(arg) + ")")) {
				lists.functional.push_back(n);
				break;
			}
		}
	}
	return lists;
}

// ---- At-rules the parser takes ----

Vector<LangCompletionItem> at_rule_items() {
	static Mutex build_lock; // As in pseudo_lists().
	MutexLock lock(build_lock);
	static Vector<LangCompletionItem> items;
	static bool done = false;
	if (done) {
		return items;
	}
	done = true;
	int rank = 0;
	for (const WordDoc &a : AT_RULES) {
		const String name = a.name;
		bool accepted = false;
		for (const String &shape : { "@" + name + " {}", "@" + name + " x {}", "@" + name + " \"x\";", "@" + name + " --x {}", "@" + name + " (a) {}" }) {
			CssStyleSheetData sheet;
			css_parse_stylesheet(shape, sheet);
			for (const CssRule &r : sheet.rules) {
				if (r.type != CSS_RULE_UNKNOWN_AT && r.type != CSS_RULE_STYLE) {
					accepted = true;
				}
			}
			if (accepted) {
				break;
			}
		}
		if (!accepted) {
			continue;
		}
		LangCompletionItem item;
		item.kind = COMPLETION_AT_RULE;
		item.label = "@" + name;
		item.insert = "@" + name;
		item.detail = "at-rule";
		item.documentation = a.description;
		item.rank = rank++;
		items.push_back(item);
	}
	return items;
}

// ---- CSS ----

String property_doc(const String &p_name) {
	String out;
	const LangNameDoc d = LangCatalog::get_css_doc(LANG_CSS_PROPERTY, p_name);
	if (!d.description.is_empty()) {
		out += d.description + "\n\n";
	}
	const LangPropertyValues &values = LangValues::get_property(p_name);
	if (!values.syntax.is_empty()) {
		out += "Value: " + values.syntax + "\n\n";
	}
	const CssProp prop = css_property_from_name(StringName(p_name));
	if (prop != CSS_PROP_INVALID && css_is_shorthand(prop)) {
		const CssPropertyInfo &info = css_property_info(prop);
		Vector<String> longhands;
		for (int i = 0; i < info.longhand_count; i++) {
			longhands.push_back(css_property_info((CssProp)css_shorthand_longhands[info.longhand_start + i]).name);
		}
		out += "A shorthand for " + join_code(longhands, 6) + ".\n\n";
	}
	out += LangDialect::describe_property_facts(p_name);
	return out.strip_edges();
}

void complete_property_names(Builder &b, const Env &e, const String &p_prefix, bool p_after_colon_exists, bool p_for_binding) {
	const HashMap<String, int> counts = property_use_counts(e.doc);
	const Vector<String> common = String("display position width height margin padding color background font-size font-family font-weight border border-radius text-align line-height opacity overflow z-index top left right bottom flex gap justify-content align-items cursor transform transition box-shadow content").split(" ");
	const bool vendor_wanted = p_prefix.begins_with("-w") || p_prefix.begins_with("-m") || p_prefix.begins_with("-o");
	int index = 0;
	for (const StringName &name : css_get_supported_properties()) {
		const String n = name;
		if (is_vendor_alias(n) && !vendor_wanted) {
			continue;
		}
		const bool is_godot = n.begins_with("-godot-");
		const HashMap<String, int>::ConstIterator used = counts.find(n);
		int rank = 100 + index++;
		const int common_at = common.find(n);
		if (used) {
			rank = 10 - MIN(used->value, 9);
		} else if (common_at >= 0) {
			rank = 20 + common_at; // The properties a style sheet is mostly made of come before the rest, as `bac` means background.
		} else if (is_godot) {
			rank += 5000;
		}
		const String insert = p_after_colon_exists || p_for_binding ? n : n + ": ";
		b.add(COMPLETION_PROPERTY, n, insert, is_godot ? "HTML UI property" : "property", property_doc(n), rank);
	}
	if (!p_for_binding && p_prefix.begins_with("-")) {
		// A custom property being declared: the names the project already uses.
		for (const NameSource &n : names_of(e, SYMBOL_CUSTOM_PROPERTY)) {
			b.add(COMPLETION_CUSTOM_PROPERTY, n.name, p_after_colon_exists ? n.name : n.name + ": ", n.detail.is_empty() ? String("custom property") : n.detail, "Custom property `" + n.name + "`. " + uses_text(n) + ".", 50);
		}
	}
}

// The values of one property: keywords and functions the engine takes, units, the project's variables and names.
void complete_property_value(Builder &b, const Env &e, const String &p_property, const String &p_typed) {
	const LangPropertyValues &values = LangValues::get_property(p_property);
	const bool is_color = values.has(VALUE_COLOR);
	int rank = 0;

	// The project's custom properties as var(--x): colours first when the property takes a colour.
	if (!p_property.begins_with("--")) {
		add_custom_properties(b, e, "var(", ")", 10, p_property);
	}
	// The property's own keywords.
	for (const String &k : values.keywords) {
		if (is_vendor_alias(k) && !p_typed.begins_with("-")) {
			continue;
		}
		b.add(COMPLETION_VALUE, k, k, "value", String(), 100 + rank++);
	}
	// What a property that takes any identifier takes.
	if (values.has(VALUE_ANY_IDENT) && e.snapshot.is_valid()) {
		const bool font = p_property == "font-family" || p_property == "font";
		const bool animation = p_property == "animation-name" || p_property == "animation";
		const bool property_list = p_property == "transition-property" || p_property == "transition" || p_property == "will-change";
		if (font) {
			for (const NameSource &n : names_of(e, SYMBOL_FONT_FAMILY)) {
				const String quoted = n.name.contains(" ") ? "\"" + n.name + "\"" : n.name;
				b.add(COMPLETION_FONT, quoted, quoted, "font", "A font this project's style sheets declare with @font-face. " + uses_text(n) + ".", 90 + rank++);
			}
			for (const String &f : String(GENERIC_FAMILIES).split(" ")) {
				b.add(COMPLETION_VALUE, f, f, "generic family", String(), 140 + rank++);
			}
		}
		if (animation) {
			for (const NameSource &n : names_of(e, SYMBOL_KEYFRAMES)) {
				b.add(COMPLETION_KEYFRAMES, n.name, n.name, "keyframes", "@keyframes `" + n.name + "`. " + uses_text(n) + ".", 90 + rank++);
			}
		}
		if (property_list) {
			b.add(COMPLETION_VALUE, "all", "all", "every property", String(), 90);
			for (const StringName &name : css_get_supported_properties()) {
				if (!is_vendor_alias(name) && !String(name).begins_with("-godot-")) {
					b.add(COMPLETION_PROPERTY, name, name, "property", String(), 200 + rank++);
				}
			}
		}
	} else if (values.has(VALUE_ANY_IDENT)) {
		if (p_property == "font-family" || p_property == "font") {
			for (const String &f : String(GENERIC_FAMILIES).split(" ")) {
				b.add(COMPLETION_VALUE, f, f, "generic family", String(), 140 + rank++);
			}
		}
	}
	// The functions.
	for (const LangValueFunction &f : values.functions) {
		if (f.name == "var") {
			continue; // The project's own variables are offered by name.
		}
		b.add(COMPLETION_FUNCTION, f.name + "()", f.name + "()", f.signature, "`" + f.signature + "`", 300 + rank++);
	}
	if (!p_property.begins_with("--")) {
		b.add(COMPLETION_FUNCTION, "var()", "var()", "var(--<name>, <fallback>?)", "The value of a custom property, with a fallback when it is not set.", 350);
	}
	// The colours.
	if (is_color) {
		const Vector<String> names = css_get_named_color_names();
		for (const String &n : names) {
			LangCompletionItem &item = b.add(COMPLETION_COLOR, n, n, "colour", String(), 600 + rank++);
			Color c;
			if (css_named_color(n, c)) {
				item.has_color = true;
				item.color = c;
			}
		}
		LangCompletionItem &transparent = b.add(COMPLETION_COLOR, "transparent", "transparent", "colour", String(), 590);
		transparent.has_color = true;
		transparent.color = Color(0, 0, 0, 0);
		b.add(COMPLETION_COLOR, "currentcolor", "currentcolor", "colour", "The element's own `color`.", 591);
	}
	// The words every property takes.
	int wide = 0;
	for (const String &w : LangValues::get_css_wide_keywords()) {
		b.add(COMPLETION_VALUE, w, w, "value", String(), 400 + wide++);
	}
}

void complete_units(Builder &b, const String &p_property, const String &p_function) {
	// Inside a function the function decides: rotate( takes angles in a property that takes no angle on its own.
	const bool in_function = !p_function.is_empty() && p_function != "var";
	const Vector<String> function_units = in_function ? LangValues::get_function_units(p_property, p_function) : Vector<String>();
	const Vector<String> &units = in_function ? function_units : LangValues::get_property(p_property).units;
	int rank = 0;
	for (const String &u : units) {
		b.add(COMPLETION_UNIT, u, u, "unit", LangValues::get_unit_description(u), rank++);
	}
}

// ---- @media ( ----

// The feature names and values of a media query (task 314): `@media (min-wi|dth: 600px)`, `@media (prefers-color-scheme: |)`. The
// features are the ones the engine evaluates (LangMedia): a name it does not know makes the whole condition false, silently.
// The offset just after `@media` when the caret is in that rule's prelude (an unfinished `@media (` is not a rule yet, so the query
// says top level or selector for it): -1 otherwise.
int media_prelude_begin(const Env &e) {
	const String &text = e.text;
	const int caret = e.offset;
	int at = caret - 1;
	// The nearest `@` before the caret with nothing that ends a prelude between.
	while (at >= 0 && text[at] != '@') {
		if (text[at] == '{' || text[at] == ';' || text[at] == '}') {
			return -1;
		}
		at--;
	}
	if (at < 0 || text.substr(at, 6) != "@media") {
		return -1;
	}
	const int begin = at + 6;
	if (begin > caret || (begin < text.length() && is_ident_char(text[begin]))) {
		return -1;
	}
	return begin;
}

void complete_media_prelude(const Env &e, LangCompletionResult &r, Builder &b, int begin) {
	const String &text = e.text;
	const int caret = e.offset;
	const int word_begin = scan_back(text, caret, is_ident_char);
	r.replace = LangRange(word_begin, caret);
	r.word = LangRange(word_begin, scan_forward(text, caret, is_ident_char));
	// The innermost open parenthesis before the word, and what the condition says since it.
	int open = -1;
	int depth = 0;
	for (int i = begin; i < word_begin; i++) {
		if (text[i] == '(') {
			open = i;
			depth++;
		} else if (text[i] == ')') {
			depth = MAX(0, depth - 1);
			if (depth == 0) {
				open = -1;
			}
		}
	}
	if (open < 0 || depth == 0) {
		// Outside the parentheses: a media type or a keyword, or the word that joins two conditions.
		int before = word_begin - 1;
		while (before >= begin && (text[before] == ' ' || text[before] == '\t' || text[before] == '\n')) {
			before--;
		}
		const bool at_start = before < begin || text[before] == ',';
		const bool after_condition = before >= begin && text[before] == ')';
		int rank = 0;
		if (at_start) {
			for (const char *k : { "all", "screen" }) {
				b.add(COMPLETION_KEYWORD, k, k, "media type", String(), rank++);
			}
			b.add(COMPLETION_KEYWORD, "not", "not", "keyword", "Inverts the query.", rank++);
			b.add(COMPLETION_KEYWORD, "only", "only", "keyword", "Hides the query from engines that do not know media queries.", rank++);
			b.add(COMPLETION_FUNCTION, "(", "(", "condition", "Starts a feature condition.", rank++);
			r.automatic = word_begin < caret;
		} else if (after_condition) {
			b.add(COMPLETION_KEYWORD, "and", "and", "keyword", "Both conditions must hold.", rank++);
			b.add(COMPLETION_KEYWORD, "or", "or", "keyword", "Either condition may hold.", rank++);
			r.automatic = word_begin < caret;
		} else {
			// After a media type, `and`, `or` or `not`: the next condition.
			b.add(COMPLETION_KEYWORD, "and", "and", "keyword", "Both conditions must hold.", rank++);
			b.add(COMPLETION_KEYWORD, "not", "not", "keyword", "Inverts the condition.", rank++);
			r.automatic = word_begin < caret;
		}
		r.items = b.items;
		return;
	}
	// Inside parentheses: a feature name before the colon (or a comparison), its value after it.
	const String inside = text.substr(open + 1, word_begin - open - 1);
	const int colon = inside.find(":");
	if (colon < 0) {
		const bool comparison = inside.contains("<") || inside.contains(">") || inside.contains("=");
		if (comparison) {
			return;
		}
		int rank = 0;
		for (const LangMediaFeature &f : LangMedia::get_features()) {
			const String detail = f.syntax;
			b.add(COMPLETION_MEDIA_FEATURE, f.name, f.name, detail, f.description, rank + (f.legacy ? 500 : 0));
			rank++;
		}
		for (const LangMediaFeature &f : LangMedia::get_features()) {
			if (f.ranged) {
				b.add(COMPLETION_MEDIA_FEATURE, "min-" + f.name, "min-" + f.name, f.syntax, "At least this value. " + f.description, 200 + rank + (f.legacy ? 500 : 0));
				b.add(COMPLETION_MEDIA_FEATURE, "max-" + f.name, "max-" + f.name, f.syntax, "At most this value. " + f.description, 300 + rank + (f.legacy ? 500 : 0));
				rank++;
			}
		}
		r.automatic = word_begin < caret || inside.strip_edges().is_empty();
		r.items = b.items;
		return;
	}
	const String name = inside.substr(0, colon).strip_edges();
	const LangMediaFeature *feature = LangMedia::find_feature(name);
	if (!feature || feature->values.is_empty() || name.begins_with("min-") || name.begins_with("max-")) {
		return;
	}
	int rank = 0;
	for (const String &v : feature->values) {
		b.add(COMPLETION_VALUE, v, v, "value of " + feature->name, String(), rank++);
	}
	r.automatic = true;
	r.items = b.items;
}

void complete_css(const Env &e, LangCompletionResult &r) {
	const String &text = e.text;
	const LangPositionInfo &info = e.info;
	const int caret = e.offset;
	Builder b;

	if (info.context != CONTEXT_CSS_COMMENT && info.context != CONTEXT_CSS_AT_RULE_NAME) {
		// What the query calls the caret's place in a half typed condition varies with the word under it (a selector, a value); the text
		// before the caret says that it is in an @media prelude.
		const int media_begin = media_prelude_begin(e);
		if (media_begin >= 0) {
			complete_media_prelude(e, r, b, media_begin);
			return;
		}
	}

	switch (info.context) {
		case CONTEXT_CSS_COMMENT:
			return;
		case CONTEXT_CSS_AT_RULE_NAME: {
			int begin = scan_back(text, caret, is_ident_char);
			if (begin > 0 && text[begin - 1] == '@') {
				begin--;
			}
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, scan_forward(text, caret, is_ident_char));
			for (const LangCompletionItem &it : at_rule_items()) {
				b.items.push_back(it);
			}
			r.automatic = true;
			break;
		}
		case CONTEXT_CSS_TOP_LEVEL:
		case CONTEXT_CSS_SELECTOR: {
			int begin = scan_back(text, caret, is_ident_char);
			const char32_t before = begin > 0 ? text[begin - 1] : 0;
			if (before == '.') {
				r.replace = LangRange(begin, caret);
				add_classes(b, e, String(), 0);
				r.automatic = true;
			} else if (before == '#') {
				r.replace = LangRange(begin, caret);
				add_ids(b, e, String(), 0);
				r.automatic = true;
			} else if (before == '@') {
				r.replace = LangRange(begin - 1, caret);
				for (const LangCompletionItem &it : at_rule_items()) {
					b.items.push_back(it);
				}
				r.automatic = true;
			} else if (before == ':') {
				const bool element = begin > 1 && text[begin - 2] == ':';
				r.replace = LangRange(begin, caret);
				const LangDialect dialect = LangDialect::build(e.snapshot);
				const PseudoLists &lists = pseudo_lists();
				int rank = 0;
				if (!element) {
					// The ones a style sheet uses all the time come first; the rest in the parser's order of names.
					const Vector<String> common = String("hover focus active focus-visible disabled enabled checked first-child last-child focus-within root empty").split(" ");
					for (const String &n : lists.classes) {
						const LangNameDoc d = LangCatalog::get_css_doc(LANG_CSS_PSEUDO_CLASS, n);
						const int common_at = common.find(n);
						b.add(COMPLETION_PSEUDO_CLASS, n, n, "pseudo-class", d.description, common_at >= 0 ? common_at : (n.begins_with("-godot-") ? 1000 : 100) + rank++);
					}
					for (const String &n : lists.functional) {
						b.add(COMPLETION_PSEUDO_CLASS, n + "()", n + "()", "functional pseudo-class", String(), 500 + rank++);
					}
					for (const LangDialectCssItem &d : dialect.pseudo_classes) {
						if (d.arguments) {
							b.add(COMPLETION_PSEUDO_CLASS, d.name + "()", d.name + "()", "pseudo-class", d.description, 1000 + rank++);
						}
					}
				}
				if (element) {
					for (const String &n : lists.elements) {
						b.add(COMPLETION_PSEUDO_ELEMENT, n, n, "pseudo-element", String(), 1000 + rank++);
					}
					for (const LangDialectCssItem &d : dialect.pseudo_elements) {
						const String n = d.name.begins_with("::") ? d.name.substr(2) : d.name;
						b.add(COMPLETION_PSEUDO_ELEMENT, n, n, "pseudo-element", d.description, 2000 + rank++);
					}
				}
				r.automatic = true;
			} else {
				// The start of a simple selector: a tag, or with nothing typed the other shapes too.
				r.replace = LangRange(begin, caret);
				add_tags(b, e, 100);
				if (e.forced || begin == caret) {
					add_classes(b, e, ".", 0);
					add_ids(b, e, "#", 50);
				}
				b.add(COMPLETION_PSEUDO_CLASS, ":root", ":root", "pseudo-class", "The root element.", 60);
				r.automatic = begin < caret;
			}
			r.word = LangRange(r.replace.begin, scan_forward(text, caret, is_ident_char));
			break;
		}
		case CONTEXT_CSS_KEYFRAME_SELECTOR: {
			const int begin = scan_back(text, caret, [](char32_t c) { return is_ident_char(c) || c == '%' || c == '.'; });
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, scan_forward(text, caret, [](char32_t c) { return is_ident_char(c) || c == '%' || c == '.'; }));
			b.add(COMPLETION_VALUE, "from", "from", "keyframe", "The first step: 0%.", 0);
			b.add(COMPLETION_VALUE, "to", "to", "keyframe", "The last step: 100%.", 1);
			for (const char *step : { "0%", "25%", "50%", "75%", "100%" }) {
				const String p = step;
				b.add(COMPLETION_VALUE, p, p, "keyframe", String(), 10);
			}
			r.automatic = begin < caret;
			break;
		}
		case CONTEXT_CSS_BLOCK:
		case CONTEXT_CSS_PROPERTY_NAME: {
			const int begin = scan_back(text, caret, is_ident_char);
			const int end = scan_forward(text, caret, is_ident_char);
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, end);
			// A property being renamed keeps its colon: `col|: red`.
			int after = end;
			while (after < text.length() && (text[after] == ' ' || text[after] == '\t')) {
				after++;
			}
			const bool colon_follows = after < text.length() && text[after] == ':';
			if (info.at_rule == "font-face") {
				int rank = 0;
				for (const char *descriptor : { "font-family", "src", "font-display", "font-weight", "font-style", "font-stretch", "unicode-range", "size-adjust" }) {
					const String n = descriptor;
					b.add(COMPLETION_PROPERTY, n, colon_follows ? n : n + ": ", "@font-face descriptor", String(), rank++);
				}
			} else if (info.at_rule == "property") {
				int rank = 0;
				for (const char *descriptor : { "syntax", "inherits", "initial-value" }) {
					const String n = descriptor;
					b.add(COMPLETION_PROPERTY, n, colon_follows ? n : n + ": ", "@property descriptor", String(), rank++);
				}
			} else {
				complete_property_names(b, e, text.substr(begin, caret - begin), colon_follows, false);
			}
			r.automatic = begin < caret;
			break;
		}
		case CONTEXT_CSS_IMPORTANT: {
			int begin = scan_back(text, caret, is_ident_char);
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, scan_forward(text, caret, is_ident_char));
			b.add(COMPLETION_VALUE, "important", "important", "priority", "Makes the declaration win over declarations without it.", 0);
			r.automatic = true;
			break;
		}
		case CONTEXT_CSS_VALUE: {
			String property = info.property;
			// The run of characters the caret is at the end of.
			const int begin = scan_back(text, caret, is_value_char);
			const String run = text.substr(begin, caret - begin);
			const int word_end = scan_forward(text, caret, is_value_char);
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, word_end);
			if (run.begins_with("#")) {
				return; // A hex colour: nothing to complete.
			}
			if (run.begins_with("!")) {
				r.replace = LangRange(begin + 1, caret);
				r.word = LangRange(begin + 1, word_end);
				b.add(COMPLETION_VALUE, "important", "important", "priority", "Makes the declaration win over declarations without it.", 0);
				r.automatic = true;
				break;
			}
			if (info.in_var_function || run.begins_with("--")) {
				add_custom_properties(b, e, String(), String(), 0, String());
				r.automatic = true;
				break;
			}
			if (starts_numeric(run)) {
				// A number just typed: its units, when the property takes any.
				const int ne = number_end(run);
				if (ne == 0) {
					return;
				}
				r.replace = LangRange(begin + ne, caret);
				r.word = LangRange(begin + ne, word_end);
				complete_units(b, property.is_empty() ? String("width") : property, info.function);
				r.automatic = ne < run.length();
				break;
			}
			if (property.begins_with("--") || property.is_empty()) {
				// A custom property's value is anything; offer the project's variables and the functions every value may use.
				add_custom_properties(b, e, "var(", ")", 0, String());
				for (const char *f : { "calc", "min", "max", "clamp" }) {
					b.add(COMPLETION_FUNCTION, String(f) + "()", String(f) + "()", "function", String(), 100);
				}
				r.automatic = begin < caret;
				break;
			}
			complete_property_value(b, e, property, run);
			// After the colon (or a comma, or a space after a value) the list opens by itself; elsewhere only for a word typed.
			char32_t prev = 0;
			for (int i = begin - 1; i >= 0; i--) {
				if (text[i] != ' ' && text[i] != '\t') {
					prev = text[i];
					break;
				}
			}
			r.automatic = begin < caret || prev == ':' || prev == ',' || prev == '(';
			break;
		}
		case CONTEXT_CSS_AT_RULE_PRELUDE: {
			return;
		}
		default:
			return;
	}
	r.items = b.items;
	return;
}

// ---- HTML ----

// The elements that are open at the caret, outermost first: those whose start tag is before it and whose end tag is not (an element
// that was never closed counts, which is what a half typed `</` needs).
Vector<int> open_element_nodes_at(const Env &e) {
	const HtmlSourceTree &tree = e.doc.get_tree();
	Vector<int> found;
	for (int i = 1; i < tree.nodes.size(); i++) {
		const HtmlSourceNode &n = tree.nodes[i];
		if (n.type != HtmlSourceNode::ELEMENT || !n.start_tag_span.is_valid() || n.start_tag_span.end > e.offset || HtmlSourceTree::is_void_tag(n.tag)) {
			continue;
		}
		bool open = true;
		if (n.end_tag_span.is_valid()) {
			open = n.end_tag_span.end > e.offset; // Closed once its end tag is behind the caret.
		} else if (n.parent >= 0) {
			// No end tag: a sibling that starts after it and before the caret ended it.
			for (int sibling : tree.nodes[n.parent].children) {
				const HtmlSourceNode &s = tree.nodes[sibling];
				if (sibling != i && s.type == HtmlSourceNode::ELEMENT && s.start_tag_span.is_valid() && s.start_tag_span.begin > n.start_tag_span.begin && s.start_tag_span.begin < e.offset) {
					open = false;
				}
			}
		}
		if (open) {
			found.push_back(i);
		}
	}
	for (int i = 1; i < found.size(); i++) {
		for (int j = i; j > 0 && tree.nodes[found[j - 1]].span.begin > tree.nodes[found[j]].span.begin; j--) {
			SWAP(found.write[j - 1], found.write[j]);
		}
	}
	return found;
}

Vector<String> open_elements_at(const Env &e) {
	Vector<String> out;
	for (int i : open_element_nodes_at(e)) {
		out.push_back(e.doc.get_tree().nodes[i].tag);
	}
	return out;
}

// One enclosing bind:for: `item, i in items` (or `(item, i) in items`).
struct RowScope {
	String item;
	String index;
	String source; // The expression it loops over.
};

// The enclosing bind:for rows of the caret, outermost first.
Vector<RowScope> row_scopes_at(const Env &e) {
	Vector<RowScope> out;
	const HtmlSourceTree &tree = e.doc.get_tree();
	// The elements that hold the caret: the open ones, and the one whose start tag it is in.
	Vector<int> scope = open_element_nodes_at(e);
	for (int i = 1; i < tree.nodes.size(); i++) {
		const HtmlSourceNode &n = tree.nodes[i];
		if (n.type == HtmlSourceNode::ELEMENT && n.start_tag_span.is_valid() && n.start_tag_span.begin < e.offset && e.offset <= n.start_tag_span.end && !scope.has(i)) {
			scope.push_back(i);
		}
	}
	for (int i : scope) {
		const HtmlSourceNode &n = tree.nodes[i];
		const HtmlSourceNode::Attr *a = n.find_attribute("bind:for");
		if (!a || !a->value_span.is_valid() || (a->value_span.begin <= e.offset && e.offset <= a->value_span.end)) {
			continue; // The row's own expression does not see its variables.
		}
		const String value = a->value.replace("\t", " ").replace("\n", " ").replace("\r", " ");
		const int in = value.find(" in ");
		if (in < 0) {
			continue;
		}
		String left = value.substr(0, in).strip_edges();
		if (left.begins_with("(") && left.ends_with(")")) {
			left = left.substr(1, left.length() - 2);
		}
		RowScope row;
		row.source = value.substr(in + 4).strip_edges();
		const Vector<String> names = left.split(",", false);
		if (names.size() >= 1) {
			row.item = names[0].strip_edges();
		}
		if (names.size() >= 2) {
			row.index = names[1].strip_edges();
		}
		if (!row.item.is_empty()) {
			out.push_back(row);
		}
	}
	return out;
}

Vector<String> row_variables_at(const Env &e) {
	Vector<String> out;
	for (const RowScope &row : row_scopes_at(e)) {
		for (const String &name : { row.item, row.index }) {
			if (!name.is_empty() && !out.has(name)) {
				out.push_back(name);
			}
		}
	}
	return out;
}

// The model's types at the caret: the scripts that answer the page, and the row variables (the element type of what each row loops over).
LangModelContext model_context_at(const Env &e) {
	LangModelContext context = LangModelContext::from_snapshot(e.snapshot, e.doc.get_path());
	LangModelType innermost;
	for (const RowScope &row : row_scopes_at(e)) {
		const LangModelType rows = LangModel::resolve(context, row.source);
		innermost = LangModel::element_of(context, rows);
		context.variables[row.item] = innermost;
		if (!row.index.is_empty()) {
			context.variables[row.index] = LangModel::type_from_text("int");
		}
	}
	context.variables["index"] = LangModel::type_from_text("int");
	context.variables["$index"] = LangModel::type_from_text("int");
	context.variables["$item"] = innermost;
	return context;
}

void add_attribute_names(Builder &b, const Env &e, const String &p_tag) {
	// The element's own: a dialect element's attributes, then a component's props.
	for (const LangElementInfo &el : LangCatalog::get_elements()) {
		if (el.name != p_tag) {
			continue;
		}
		int i = 0;
		for (const LangNameDoc &a : el.attributes) {
			b.add(COMPLETION_ATTRIBUTE, a.name, a.flag ? a.name : a.name + "=\"\"", "attribute of <" + p_tag + ">", a.description, i++);
		}
	}
	if (e.snapshot.is_valid()) {
		if (const LangComponentInfo *c = e.snapshot->find_component(p_tag)) {
			int i = 10;
			for (const String &prop : c->props) {
				// An exported variable of the script is typed (`max-hp`: int), and a flag when it is a bool.
				if (const LangComponentExport *ex = c->find_export(prop)) {
					const String type = ex->type.is_empty() ? String("Variant") : ex->type;
					const String detail = vformat("%s of <%s>", type, p_tag);
					const String doc = vformat("Sets the script's exported variable `%s: %s`%s (`%s`).", ex->variable, type, ex->default_text.is_empty() ? String() : vformat(", default `%s`", ex->default_text), c->script_path);
					b.add(COMPLETION_ATTRIBUTE, prop, type == "bool" ? prop : prop + "=\"\"", detail, doc, i++);
					continue;
				}
				b.add(COMPLETION_ATTRIBUTE, prop, prop + "=\"\"", "prop of <" + p_tag + ">", vformat("Read by the component's script (`%s`).", c->script_path), i++);
			}
		}
	}
	// The dialect's: bind:, on: and the global attributes it reads.
	int rank = 100;
	for (const TagAttributes &t : TAG_ATTRIBUTES) {
		bool applies = false;
		for (const String &tag : String(t.tags).split(" ")) {
			applies = applies || tag == p_tag;
		}
		if (!applies) {
			continue;
		}
		for (const String &a : String(t.attributes).split(" ")) {
			const bool flag = a.ends_with("?");
			const String name = flag ? a.left(a.length() - 1) : a;
			b.add(COMPLETION_ATTRIBUTE, name, flag ? name : name + "=\"\"", "attribute", String(), rank++);
		}
	}
	for (const WordDoc &a : GLOBAL_ATTRIBUTES) {
		const String name = a.name;
		const bool flag = name == "hidden" || name == "autofocus" || name == "inert";
		b.add(COMPLETION_ATTRIBUTE, name, flag ? name : name + "=\"\"", "global attribute", a.description, 200 + rank++);
	}
	for (const LangNameDoc &a : LangCatalog::get_global_attributes()) {
		b.add(COMPLETION_ATTRIBUTE, a.name, a.flag ? a.name : a.name + "=\"\"", "HTML UI attribute", a.description, 150);
	}
	for (const LangBindingKind &k : LangCatalog::get_binding_kinds()) {
		const String name = "bind:" + k.name;
		if (k.takes_suffix && !k.suffix_is_optional) {
			b.add(COMPLETION_BINDING, name + ".", name + ".", "binding", k.description + "\n\n`" + k.syntax + "`", 20 + rank++);
		} else if (k.takes_suffix) {
			b.add(COMPLETION_BINDING, name, name + "=\"\"", "binding", k.description + "\n\n`" + k.syntax + "`", 20 + rank++);
			b.add(COMPLETION_BINDING, name + ".", name + ".", "binding", k.description + "\n\n`" + k.syntax + "`", 20 + rank++);
		} else {
			b.add(COMPLETION_BINDING, name, name + "=\"\"", "binding", k.description, 20 + rank++);
		}
	}
	for (const String &event : LangCatalog::get_event_names()) {
		const bool dotted = event == "action";
		b.add(COMPLETION_EVENT, "on:" + event, dotted ? "on:" + event + "." : "on:" + event + "=\"\"", "event handler", LangCatalog::get_event_description(event), 40 + rank++);
	}
}

// The part after `bind:class.`, `bind:style.` and so on.
bool complete_binding_suffix(Builder &b, const Env &e, const String &p_name_so_far, int p_name_begin, LangCompletionResult &r) {
	const String name = p_name_so_far;
	const int last_dot = name.rfind(".");
	if (last_dot < 0) {
		return false;
	}
	const String head = name.left(last_dot);
	const int suffix_begin = p_name_begin + last_dot + 1;
	r.replace = LangRange(suffix_begin, e.offset);
	r.word = LangRange(suffix_begin, scan_forward(e.text, e.offset, [](char32_t c) { return is_ident_char(c); }));
	r.automatic = true;
	if (head == "bind:class") {
		add_classes(b, e, String(), 0);
		return true;
	}
	if (head == "bind:style") {
		int i = 0;
		for (const StringName &p : css_get_supported_properties()) {
			if (!is_vendor_alias(p)) {
				b.add(COMPLETION_PROPERTY, p, p, "property", String(), i++);
			}
		}
		return true;
	}
	if (head.begins_with("bind:style.") && head.count(".") == 1) {
		int i = 0;
		for (const String &u : LangCatalog::get_style_binding_units()) {
			b.add(COMPLETION_UNIT, u, u, "unit", u == "pct" ? String("A percentage.") : LangValues::get_unit_description(u), i++);
		}
		return true;
	}
	if (head == "bind:attr") {
		int i = 0;
		// `bind:attr.max-hp="expr"` on a component hands the exported variable the real value, not its text (task 636).
		if (e.snapshot.is_valid()) {
			if (const LangComponentInfo *c = e.snapshot->find_component(e.info.tag)) {
				for (const LangComponentExport &ex : c->exports) {
					b.add(COMPLETION_ATTRIBUTE, ex.attribute, ex.attribute, ex.type.is_empty() ? String("Variant") : ex.type, vformat("Passes the value of the expression to the exported variable `%s: %s` as it is (an Array, a Resource), not as text.", ex.variable, ex.type.is_empty() ? String("Variant") : ex.type), i++);
				}
			}
		}
		for (const WordDoc &a : GLOBAL_ATTRIBUTES) {
			b.add(COMPLETION_ATTRIBUTE, a.name, a.name, "attribute", a.description, i++);
		}
		return true;
	}
	if (head == "on:action") {
		int i = 0;
		for (const String &a : e.env.input_actions) {
			b.add(COMPLETION_ACTION, a, a, "input action", String(), i++);
		}
		return true;
	}
	return false;
}

void add_value_set(Builder &b, const String &p_tag, const String &p_attribute) {
	for (const ValueSet &v : ATTRIBUTE_VALUES) {
		if (p_attribute != v.attribute || (v.tag[0] != 0 && p_tag != v.tag)) {
			continue;
		}
		int i = 0;
		for (const String &value : String(v.values).split(" ")) {
			b.add(COMPLETION_VALUE, value, value, "value", String(), i++);
		}
	}
}

// The project's autoloads: a handler may call `gm.load_scene('x')` on one, and a binding may read `gm.score` from one.
void add_autoload_names(Builder &b, int p_rank) {
	HashMap<String, String> autoloads = LangExpression::get_autoloads();
	Vector<String> names;
	for (const KeyValue<String, String> &kv : autoloads) {
		names.push_back(kv.key);
	}
	names.sort();
	for (const String &name : names) {
		const String &path = autoloads[name];
		b.add(COMPLETION_MEMBER, name, name, "autoload " + path.get_file(), "The autoload `" + name + "` (`" + path + "`).", p_rank++);
	}
}

void add_expression_names(Builder &b, const Env &e, bool p_handler) {
	if (p_handler) {
		if (e.snapshot.is_valid()) {
			const Vector<LangSymbolLocation> handlers = e.snapshot->get_handler_candidates(e.doc.get_path());
			HashSet<String> seen;
			int i = 0;
			for (const LangSymbolLocation &h : handlers) {
				if (seen.has(h.symbol.name)) {
					continue;
				}
				seen.insert(h.symbol.name);
				// The engine's own callbacks are funcs too, but not what a page means to call: they go last.
				const bool callback = h.symbol.name == "_ready" || h.symbol.name == "_process" || h.symbol.name == "_physics_process" || h.symbol.name == "_input" || h.symbol.name == "_unhandled_input" || h.symbol.name == "_enter_tree" || h.symbol.name == "_exit_tree" || h.symbol.name == "_draw" || h.symbol.name == "_init" || h.symbol.name == "_notification";
				b.add(COMPLETION_HANDLER, h.symbol.name, h.symbol.name, "(" + h.symbol.detail + ") " + h.file.get_file(), "A func of `" + h.file + "`" + (h.symbol.detail.is_empty() ? String(".") : " taking `" + h.symbol.detail + "`."), (callback ? 3000 : 0) + i++);
			}
		}
		b.add(COMPLETION_ROW_VARIABLE, "$event", "$event", "the event", "The event this handler runs for.", 500);
		add_autoload_names(b, 600);
		return;
	}
	int rank = 0;
	for (const String &v : row_variables_at(e)) {
		b.add(COMPLETION_ROW_VARIABLE, v, v, "row of bind:for", "The row variable of an enclosing `bind:for`.", rank++);
	}
	b.add(COMPLETION_ROW_VARIABLE, "$index", "$index", "row index", "The index of the innermost `bind:for` row.", rank++);
	b.add(COMPLETION_ROW_VARIABLE, "$item", "$item", "row item", "The item of the innermost `bind:for` row.", rank++);
	if (e.snapshot.is_valid()) {
		HashSet<String> seen;
		for (const LangSymbolLocation &m : e.snapshot->get_member_candidates(e.doc.get_path())) {
			if (m.symbol.kind != SYMBOL_MEMBER || seen.has(m.symbol.name)) {
				continue;
			}
			seen.insert(m.symbol.name);
			b.add(COMPLETION_MEMBER, m.symbol.name, m.symbol.name, (m.symbol.detail.is_empty() ? String("member") : m.symbol.detail) + " " + m.file.get_file(), "A member of `" + m.file + "`. A binding reads it from the model.", 100 + rank++);
		}
	}
	add_autoload_names(b, 600);
	for (const char *word : { "true", "false", "null", "not", "and", "or", "if", "else" }) {
		const String k = word;
		b.add(COMPLETION_KEYWORD, k, k, "keyword", String(), 1000 + rank++);
	}
}

// The names a bind:, on: or {{ }} expression may start with.
void complete_expression(Builder &b, const Env &e, LangCompletionResult &r, bool p_handler) {
	const String &text = e.text;
	const auto is_name = [](char32_t c) { return is_ident_char(c) || c == '$'; };
	const int begin = scan_back(text, e.offset, is_name);
	r.replace = LangRange(begin, e.offset);
	r.word = LangRange(begin, scan_forward(text, e.offset, is_name));
	const bool after_dot = begin > 0 && text[begin - 1] == '.';
	if (after_dot || !e.info.expression_owner.is_empty()) {
		// `item.|`: the members of what the path before the dot names, as far as the scripts and the engine say its type.
		const LangModelContext context = model_context_at(e);
		const LangModelType type = LangModel::resolve(context, e.info.expression_owner);
		int rank = 0;
		for (const LangModelMember &m : LangModel::members_of(context, type)) {
			const bool method = m.kind == LangModelMember::METHOD;
			const String detail = method ? (m.detail + (m.type.is_empty() ? String() : " -> " + m.type)) : (m.type.is_empty() ? String("member") : m.type);
			const String doc = (m.kind == LangModelMember::KEY ? String("A key of the dictionary literal.") : String("Declared in `") + m.source + "`.");
			b.add(method ? COMPLETION_METHOD : COMPLETION_MEMBER, m.name, method ? m.name + "()" : m.name, detail, doc, (method ? 1000 : 0) + rank++);
		}
		r.automatic = !b.items.is_empty();
		r.items = b.items;
		return;
	}
	add_expression_names(b, e, p_handler);
	// A name being typed opens the list, and so does the start of an empty expression (right after `{{ ` or `bind:text="`).
	r.automatic = begin < e.offset || e.info.expression.strip_edges().is_empty();
	r.items = b.items;
}

// ---- Files an attribute names (task 314) ----

// What kind of file an attribute is for: the extensions to offer first, and what to call them. The engine reads `<img src>` through
// its image loaders, `<video>` as Ogg Theora and `<link rel=stylesheet>` as a style sheet, so a list of every file in the project buries
// the one wanted; the other files follow, since a resource the loaders take under another name (an AtlasTexture's .tres) is still a
// file the attribute may name. tests/test_html_ui_completion_types.h checks the image list against the engine's loaders.
struct FileKind {
	const char *label;
	const char *extensions; // Space separated, lower case.
};

const FileKind IMAGE_FILES = { "image", "png jpg jpeg webp svg bmp tga exr hdr" };
const FileKind STYLE_FILES = { "style sheet", "css" };
const FileKind PAGE_FILES = { "page", "html htm" };
const FileKind VIDEO_FILES = { "video", "ogv" };
const FileKind AUDIO_FILES = { "audio", "ogg wav mp3 opus flac" };
const FileKind LOTTIE_FILES = { "animation", "json" };
const FileKind TRACK_FILES = { "text track", "vtt srt" };

// The value of an attribute of the start tag the caret is in, lower case; empty when there is none.
String start_tag_attribute(const Env &e, const String &p_name) {
	const HtmlSourceTree &tree = e.doc.get_tree();
	for (int i = 1; i < tree.nodes.size(); i++) {
		const HtmlSourceNode &n = tree.nodes[i];
		if (n.type == HtmlSourceNode::ELEMENT && n.start_tag_span.is_valid() && n.start_tag_span.begin < e.offset && e.offset <= n.start_tag_span.end) {
			const HtmlSourceNode::Attr *a = n.find_attribute(p_name);
			return a ? a->value.to_lower() : String();
		}
	}
	return String();
}

// The files the attribute is for, or null when any file is as likely as another.
const FileKind *file_kind_for(const Env &e, const String &p_tag, const String &p_attribute) {
	if (p_attribute == "poster") {
		return &IMAGE_FILES;
	}
	if (p_tag == "img" || p_tag == "image") {
		return &IMAGE_FILES;
	}
	if (p_tag == "input" && p_attribute == "src") {
		return &IMAGE_FILES; // type=image: the only input with a src.
	}
	if (p_tag == "video" || p_tag == "audio" || p_tag == "source") {
		if (p_attribute == "src") {
			String media = p_tag;
			if (p_tag == "source") {
				media = e.info.ancestors.is_empty() ? String() : e.info.ancestors[e.info.ancestors.size() - 1];
			}
			if (media == "video") {
				return &VIDEO_FILES;
			}
			if (media == "audio") {
				return &AUDIO_FILES;
			}
			if (media == "picture") {
				return &IMAGE_FILES;
			}
		}
		return nullptr;
	}
	if (p_tag == "track" && p_attribute == "src") {
		return &TRACK_FILES;
	}
	if (p_tag == "link" && p_attribute == "href") {
		const String rel = start_tag_attribute(e, "rel");
		if (rel.contains("icon") || rel.contains("image")) {
			return &IMAGE_FILES;
		}
		return &STYLE_FILES;
	}
	if ((p_tag == "iframe" || p_tag == "embed") && p_attribute == "src") {
		return &PAGE_FILES;
	}
	if (p_tag == "lottie") {
		return &LOTTIE_FILES;
	}
	if (p_tag == "a" && p_attribute == "href") {
		return &PAGE_FILES;
	}
	return nullptr;
}

void add_files(Builder &b, const Env &e, const String &p_tag, const String &p_attribute) {
	const FileKind *kind = file_kind_for(e, p_tag, p_attribute);
	HashSet<String> wanted;
	if (kind) {
		for (const String &x : String(kind->extensions).split(" ")) {
			wanted.insert(x);
		}
	}
	int near_rank = 0;
	int far_rank = 100000;
	for (const String &f : e.env.files) {
		if (kind && wanted.has(f.get_extension().to_lower())) {
			b.add(COMPLETION_PATH, f, f, kind->label, String(), near_rank++);
		} else {
			b.add(COMPLETION_PATH, f, f, "file", String(), far_rank++);
		}
	}
}

void complete_html(const Env &e, LangCompletionResult &r) {
	const String &text = e.text;
	const LangPositionInfo &info = e.info;
	const int caret = e.offset;
	Builder b;

	switch (info.context) {
		case CONTEXT_HTML_TAG_NAME: {
			const int begin = scan_back(text, caret, is_attr_name_char);
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, scan_forward(text, caret, is_attr_name_char));
			add_tags(b, e, 0);
			r.automatic = true;
			break;
		}
		case CONTEXT_HTML_END_TAG_NAME: {
			const int begin = scan_back(text, caret, is_attr_name_char);
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, scan_forward(text, caret, is_attr_name_char));
			// The open elements, innermost first: what an end tag here can close.
			const Vector<String> open = open_elements_at(e);
			for (int i = open.size() - 1; i >= 0; i--) {
				b.add(COMPLETION_TAG, open[i], open[i], "closes <" + open[i] + ">", String(), open.size() - 1 - i);
			}
			r.automatic = true;
			break;
		}
		case CONTEXT_HTML_TAG_SPACE:
		case CONTEXT_HTML_ATTRIBUTE_NAME: {
			const int begin = scan_back(text, caret, is_attr_name_char);
			const int end = scan_forward(text, caret, is_attr_name_char);
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, end);
			const String typed = text.substr(begin, caret - begin);
			if (complete_binding_suffix(b, e, typed, begin, r)) {
				break;
			}
			add_attribute_names(b, e, info.tag);
			const bool has_value = end < text.length() && text[end] == '=';
			if (has_value) {
				// The value is there already: complete the name alone.
				for (LangCompletionItem &item : b.items) {
					if (item.insert.ends_with("=\"\"")) {
						item.insert = item.insert.left(item.insert.length() - 3);
					}
				}
			}
			r.automatic = begin < caret;
			break;
		}
		case CONTEXT_HTML_ATTRIBUTE_VALUE: {
			const String attr = info.attribute;
			if (attr.begins_with("bind:") || attr.begins_with("on:")) {
				// An empty value has no expression region yet, but it is one.
				complete_expression(b, e, r, attr.begins_with("on:"));
				return;
			}
			const int value_begin = info.attribute_value_range.begin;
			const int value_end = info.attribute_value_range.end;
			const auto is_word = [](char32_t c) { return c != ' ' && c != '\t' && c != '\n' && c != '"' && c != '\''; };
			int begin = caret;
			while (begin > value_begin && is_word(text[begin - 1])) {
				begin--;
			}
			int end = caret;
			while (end < value_end && is_word(text[end])) {
				end++;
			}
			r.replace = LangRange(begin, caret);
			r.word = LangRange(begin, end);
			if (attr == "class") {
				// The classes already on the element are not offered again.
				HashSet<String> present;
				for (const String &c : text.substr(value_begin, value_end - value_begin).split(" ", false)) {
					present.insert(c);
				}
				const String typed = text.substr(begin, caret - begin);
				add_classes(b, e, String(), 0);
				Vector<LangCompletionItem> kept;
				for (const LangCompletionItem &item : b.items) {
					if (!present.has(item.label) || item.label == typed) {
						kept.push_back(item);
					}
				}
				b.items = kept;
				r.automatic = true;
			} else if (attr == "for" || attr == "aria-labelledby" || attr == "aria-describedby" || attr == "aria-controls" || attr == "popovertarget") {
				add_ids(b, e, String(), 0);
				r.automatic = true;
			} else if (attr == "href" && text.substr(begin, caret - begin).begins_with("#")) {
				r.replace = LangRange(begin + 1, caret);
				add_ids(b, e, String(), 0);
				r.automatic = true;
			} else if (attr == "href" || attr == "src" || attr == "poster") {
				add_files(b, e, info.tag, attr);
				r.automatic = begin < caret;
			} else if (attr == "slot") {
				if (e.snapshot.is_valid() && !info.ancestors.is_empty()) {
					// The element's parent is the component the slot belongs to.
					const String parent_tag = info.ancestors[info.ancestors.size() - 1];
					if (const LangComponentInfo *c = e.snapshot->find_component(parent_tag)) {
						for (const String &s : c->slots) {
							if (!s.is_empty()) {
								b.add(COMPLETION_SLOT, s, s, "slot of <" + parent_tag + ">", String(), 0);
							}
						}
					}
				}
				r.automatic = true;
			} else {
				add_value_set(b, info.tag, attr);
				r.automatic = !b.items.is_empty();
			}
			break;
		}
		case CONTEXT_HTML_HANDLER:
		case CONTEXT_HTML_BINDING:
		case CONTEXT_HTML_INTERPOLATION: {
			complete_expression(b, e, r, info.context == CONTEXT_HTML_HANDLER);
			break;
		}
		default:
			return;
	}
	r.items = b.items;
}

// ---- Emmet and live templates (task 284) ----

bool is_template_char(char32_t c) {
	return is_ident_char(c) || c == ':' || c == '.' || c == '!';
}

bool is_css_template_char(char32_t c) {
	return is_ident_char(c);
}

// The expansion of an abbreviation and the live templates of the place, in the same list as everything else.
void add_snippet_items(const Env &e, LangCompletionResult &r) {
	const uint32_t bit = lang_template_context_at(e.doc, e.offset);
	if (bit == 0 || e.info.context == CONTEXT_CSS_COMMENT || (bit == TEMPLATE_HTML && e.info.context != CONTEXT_HTML_TEXT)) {
		return;
	}
	const String &text = e.text;
	const int caret = e.offset;
	if (e.env.templates_only) {
		r.items.clear();
		r.automatic = true;
	}

	LangEmmetMatch emmet;
	if (!e.env.templates_only) {
		emmet = lang_emmet_find(e.doc, caret, e.snapshot);
	}
	const bool css = bit != TEMPLATE_HTML;
	const int word_begin = scan_back(text, caret, css ? is_css_template_char : is_template_char);
	LangRange replace = r.replace;
	if (!replace.is_valid() || (replace.begin == caret && replace.end == caret)) {
		replace = LangRange(word_begin, caret);
	}

	// The abbreviation first: it may reach further back than the word (ul>li, m10-20, bgc#f00), and then it is the only thing offered.
	bool emmet_wins = false;
	// A plain word that names nothing (text being written) is not offered, not even for Ctrl+Space.
	if (emmet.found && (emmet.syntax || emmet.known || emmet.abbreviation == "!")) {
		LangEmmetOptions options;
		options.parent_tag = emmet.parent_tag;
		options.snapshot = e.snapshot;
		const LangEmmetResult expansion = emmet.css ? lang_emmet_expand_css(emmet.abbreviation, options) : lang_emmet_expand_html(emmet.abbreviation, options);
		if (expansion.ok) {
			if (emmet.range.begin < replace.begin) {
				r.items.clear();
				replace = emmet.range;
				emmet_wins = true;
			}
			if (emmet.range.begin == replace.begin) {
				LangCompletionItem item;
				item.kind = COMPLETION_EMMET;
				item.label = emmet.abbreviation;
				item.insert = String("\x01emmet");
				item.detail = "abbreviation";
				item.documentation = "`" + emmet.abbreviation + "` expands to:\n\n" + lang_snippet_preview(expansion.snippet);
				item.rank = -10;
				item.is_snippet = true;
				item.snippet = expansion.snippet;
				r.items.push_back(item);
				if (e.forced || (emmet.at_start && (emmet.syntax || emmet.abbreviation == "!")) || (emmet.css && emmet.syntax)) {
					r.automatic = true;
				}
			}
		}
	}

	const char32_t before = replace.begin > 0 ? text[replace.begin - 1] : 0;
	if (!emmet_wins && replace.begin == word_begin && before != '.' && before != '#' && before != ':' && before != '@') {
		for (const LangTemplate &t : e.env.templates) {
			if (!(t.contexts & bit)) {
				continue;
			}
			LangCompletionItem item;
			item.kind = COMPLETION_TEMPLATE;
			item.label = t.abbreviation;
			item.insert = "\x01template:" + t.abbreviation;
			item.detail = t.description;
			const LangSnippet snippet = lang_template_expand(t);
			item.documentation = lang_snippet_preview(snippet);
			item.rank = 40;
			item.is_snippet = true;
			item.snippet = snippet;
			r.items.push_back(item);
		}
	}
	if (r.replace.begin != replace.begin || r.replace.end != replace.end) {
		r.replace = replace;
		r.word = LangRange(replace.begin, scan_forward(text, caret, css ? is_css_template_char : is_template_char));
	}
}

} // namespace

String LangCompletionResult::describe() const {
	String out = vformat("%d items", items.size());
	for (int i = 0; i < items.size() && i < 8; i++) {
		out += " " + items[i].label;
	}
	return out;
}

Vector<String> lang_get_standard_tags() {
	Vector<String> out;
	for (const WordDoc &t : STANDARD_TAGS) {
		out.push_back(t.name);
	}
	return out;
}

Vector<String> lang_get_standard_attributes() {
	Vector<String> out;
	for (const TagAttributes &t : TAG_ATTRIBUTES) {
		for (const String &tag : String(t.tags).split(" ")) {
			for (const String &a : String(t.attributes).split(" ")) {
				out.push_back(tag + " " + (a.ends_with("?") ? a.left(a.length() - 1) : a));
			}
		}
	}
	for (const WordDoc &a : GLOBAL_ATTRIBUTES) {
		out.push_back(String("* ") + a.name);
	}
	return out;
}

String lang_get_file_extensions(const String &p_kind) {
	for (const FileKind *kind : { &IMAGE_FILES, &STYLE_FILES, &PAGE_FILES, &VIDEO_FILES, &AUDIO_FILES, &LOTTIE_FILES, &TRACK_FILES }) {
		if (p_kind == kind->label) {
			return kind->extensions;
		}
	}
	return String();
}

LangCompletionResult lang_complete(const LangDocument &p_document, int p_offset, const Ref<ProjectIndexSnapshot> &p_snapshot, const LangCompletionEnvironment &p_env, bool p_forced) {
	LangCompletionResult result;
	p_offset = CLAMP(p_offset, 0, p_document.get_text().length());
	Env e{ p_document, p_snapshot, p_env, p_document.query_position(p_offset), p_offset, p_forced, p_document.get_text() };
	// `</` at the end of a half typed document is text to the scanner; the characters before the caret say what it is.
	if (e.info.context == CONTEXT_HTML_TEXT && p_document.get_file_kind() == FILE_HTML) {
		const int name = scan_back(e.text, p_offset, is_attr_name_char);
		if (name > 1 && e.text[name - 1] == '/' && e.text[name - 2] == '<') {
			e.info.context = CONTEXT_HTML_END_TAG_NAME;
		} else if (name > 0 && e.text[name - 1] == '<') {
			e.info.context = CONTEXT_HTML_TAG_NAME;
		}
	}
	// A comment that is not closed holds the caret, though the query says a comment only for a caret inside it.
	if (e.info.has_token && e.info.token.kind == TOKEN_CSS_COMMENT && p_offset > e.info.token.begin && !e.info.token_text.ends_with("*/")) {
		e.info.context = CONTEXT_CSS_COMMENT;
	}
	result.context = e.info.context;
	result.replace = LangRange(p_offset, p_offset);
	result.word = LangRange(p_offset, p_offset);
	switch (e.info.context) {
		case CONTEXT_CSS_COMMENT:
		case CONTEXT_CSS_TOP_LEVEL:
		case CONTEXT_CSS_SELECTOR:
		case CONTEXT_CSS_AT_RULE_NAME:
		case CONTEXT_CSS_AT_RULE_PRELUDE:
		case CONTEXT_CSS_KEYFRAME_SELECTOR:
		case CONTEXT_CSS_BLOCK:
		case CONTEXT_CSS_PROPERTY_NAME:
		case CONTEXT_CSS_VALUE:
		case CONTEXT_CSS_IMPORTANT:
			complete_css(e, result);
			break;
		case CONTEXT_HTML_TAG_NAME:
		case CONTEXT_HTML_END_TAG_NAME:
		case CONTEXT_HTML_TAG_SPACE:
		case CONTEXT_HTML_ATTRIBUTE_NAME:
		case CONTEXT_HTML_ATTRIBUTE_VALUE:
		case CONTEXT_HTML_BINDING:
		case CONTEXT_HTML_HANDLER:
		case CONTEXT_HTML_INTERPOLATION:
			complete_html(e, result);
			break;
		default:
			break;
	}
	add_snippet_items(e, result);
	if (!p_forced && !result.automatic) {
		result.items.clear();
	}
	return result;
}

} // namespace HtmlUI
