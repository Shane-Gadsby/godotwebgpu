/**************************************************************************/
/*  designer_patch.cpp                                                    */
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

#include "designer_patch.h"

#include "core/io/file_access.h"

namespace HtmlUI {

namespace {

// The files' text as the plan has changed them so far, over the caller's source.
class OverlayText : public StyleTextSource {
	const StyleTextSource &base;

public:
	HashMap<String, String> changed;

	virtual String get_text(const String &p_file) const override {
		HashMap<String, String>::ConstIterator it = changed.find(p_file);
		return it ? it->value : base.get_text(p_file);
	}

	OverlayText(const StyleTextSource &p_base) :
			base(p_base) {}
};

// What the page says now about the element: where its start tag is and what its style attribute holds.
struct ElementSpot {
	bool valid = false;
	int offset = -1;
	String inline_value;
};

ElementSpot spot_of(const String &p_html, int p_ordinal) {
	ElementSpot s;
	if (p_ordinal < 0) {
		return s;
	}
	const HtmlSourceTree tree = HtmlSourceTree::scan(p_html);
	Vector<int> elements;
	tree.get_elements(elements);
	if (p_ordinal >= elements.size()) {
		return s;
	}
	const HtmlSourceNode &n = tree.get(elements[p_ordinal]);
	if (!n.start_tag_span.is_valid()) {
		return s;
	}
	const HtmlSourceNode::Attr *style = n.find_attribute("style");
	s.valid = true;
	s.offset = n.start_tag_span.begin;
	s.inline_value = style ? style->value : String();
	return s;
}

String simplify(const String &p_selector) {
	return StylePatch::simplify_selector(p_selector);
}

struct Decision {
	enum Kind {
		SKIP,
		SET, // The declaration the cascade takes the property from changes.
		ADD, // The property is added to a rule the element has.
		NEW, // Added to the rule of the element's selector in a sheet, which is made when it is not there.
	};
	Kind kind = SKIP;
	String property;
	String value;
	Dictionary rule;
	Dictionary decl;
	String key; // What a rule is called, for telling when two elements write into one.
	DesignerPlacement placement;
	bool inline_rule = false;
};

Vector<String> longhand_shorthands(const String &p_property) {
	Vector<String> out;
	static const char *const SIDES[] = { "top", "right", "bottom", "left" };
	for (const char *side : SIDES) {
		if (p_property == String("padding-") + side) {
			out.push_back("padding");
		} else if (p_property == String("margin-") + side) {
			out.push_back("margin");
		} else if (p_property == side) {
			out.push_back("inset");
		} else if (p_property == String("border-") + side + "-width") {
			out.push_back("border-width");
			out.push_back("border");
		}
	}
	if (p_property.begins_with("animation-")) {
		out.push_back("animation");
	} else if (p_property.begins_with("transition-")) {
		out.push_back("transition");
	}
	if (p_property == "row-gap" || p_property == "column-gap") {
		out.push_back("gap");
	} else if (p_property == "align-self" || p_property == "justify-self") {
		out.push_back("place-self");
	} else if (p_property == "align-items" || p_property == "justify-items") {
		out.push_back("place-items");
	} else if (p_property == "align-content" || p_property == "justify-content") {
		out.push_back("place-content");
	} else if (p_property == "flex-direction" || p_property == "flex-wrap") {
		out.push_back("flex-flow");
	} else if (p_property == "flex-grow" || p_property == "flex-shrink" || p_property == "flex-basis") {
		out.push_back("flex");
	} else if (p_property == "overflow-x" || p_property == "overflow-y") {
		out.push_back("overflow");
	}
	return out;
}

String join_value(const String &p_value, bool p_important) {
	return p_important && !p_value.is_empty() ? p_value + " !important" : p_value;
}

String rule_key(const Dictionary &p_rule) {
	return vformat("%s|%s|%d|%d|%s", String(p_rule.get("kind", String())), String(p_rule.get("file", String())), int(p_rule.get("style_index", -1)), int(p_rule.get("rule_index", -1)), simplify(p_rule.get("selector", String())));
}

String label_of(const Dictionary &p_rule, const String &p_html_file) {
	const String kind = p_rule.get("kind", String());
	if (kind == "inline") {
		return "style attribute";
	}
	const String file = p_rule.get("file", String());
	const String where = kind == "style" && (file.is_empty() || file == p_html_file) ? String("the page's <style>") : file.get_file();
	return String(p_rule.get("selector", String())) + " in " + where;
}

// The sheet a new rule goes to: the one the element's strongest author rule is in when that is a file, else the first sheet file beside
// the page, else the last linked one, else a <style> element of the page. {} when there is none.
Dictionary new_rule_sheet(const DesignerPage &p_page, const Array &p_matched) {
	const Dictionary preferred = StyleModel::pick_new_rule_sheet(p_matched, p_page.sheets, p_page.html_file);
	if (String(preferred.get("kind", String())) == "link" && !String(preferred.get("file", String())).is_empty()) {
		return preferred;
	}
	Dictionary beside, last_link, last_style;
	for (int i = 0; i < p_page.sheets.size(); i++) {
		const Dictionary s = p_page.sheets[i];
		const String file = s.get("file", String());
		if (file.is_empty()) {
			continue;
		}
		Dictionary d;
		d["kind"] = s.get("kind", String());
		d["file"] = file;
		d["style_index"] = s.get("style_index", -1);
		d["sheet_index"] = s.get("sheet_index", -1);
		if (String(s.get("kind", String())) == "link") {
			if (beside.is_empty() && file.get_base_dir() == p_page.html_file.get_base_dir()) {
				beside = d;
			}
			last_link = d;
		} else {
			last_style = d;
		}
	}
	return !beside.is_empty() ? beside : (!last_link.is_empty() ? last_link : last_style);
}

Dictionary element_context(const DesignerPage &p_page, const Dictionary &p_sheet, const ElementSpot &p_spot) {
	Dictionary c;
	c["html_file"] = p_page.html_file;
	c["inline_value"] = p_spot.inline_value;
	c["element_offset"] = p_spot.offset;
	c["new_rule_sheet"] = p_sheet;
	return c;
}

Decision decide(const DesignerPage &p_page, const DesignerElement &p_element, const String &p_property, const String &p_value, const StyleTextSource &p_text, bool p_force_inline) {
	Decision d;
	d.property = p_property;
	d.value = p_value;
	const ElementSpot spot = spot_of(p_text.get_text(p_page.html_file), p_element.ordinal);
	const Dictionary sheet = new_rule_sheet(p_page, p_element.matched);
	const Array sections = StyleModel::build_sections(p_element.matched, Array(), element_context(p_page, sheet, spot), p_text);
	const Array rules = sections.is_empty() ? Array() : Array(Dictionary(sections[0]).get("rules", Array()));
	const Vector<String> shorthands = longhand_shorthands(p_property);

	auto fill = [&](Decision::Kind p_kind, const Dictionary &p_rule) {
		d.kind = p_kind;
		d.rule = p_rule;
		d.inline_rule = String(p_rule.get("kind", String())) == "inline";
		d.key = d.inline_rule ? vformat("inline|%d", p_element.ordinal) : rule_key(p_rule);
		d.placement.where = d.inline_rule ? DesignerPlacement::WHERE_INLINE : DesignerPlacement::WHERE_RULE;
		d.placement.file = p_rule.get("file", String());
		d.placement.selector = d.inline_rule ? String() : String(p_rule.get("selector", String()));
		d.placement.label = label_of(p_rule, p_page.html_file);
	};

	// The strongest rule that takes the property: the declaration itself, else a shorthand that covers it.
	Dictionary shorthand_rule, inline_rule;
	for (int i = 0; i < rules.size(); i++) {
		const Dictionary rule = rules[i];
		const String kind = rule.get("kind", String());
		if (kind == "inline" && bool(rule.get("editable", false)) && inline_rule.is_empty()) {
			inline_rule = rule;
		}
		if (kind == "ua" || !bool(rule.get("editable", false)) || (p_force_inline && kind != "inline")) {
			continue;
		}
		const Array decls = rule.get("decls", Array());
		for (int j = 0; j < decls.size(); j++) {
			const Dictionary decl = decls[j];
			if (bool(decl.get("disabled", false)) || bool(decl.get("invalid", false)) || bool(decl.get("overridden", false))) {
				continue;
			}
			const String name = decl.get("property", String());
			if (name == p_property) {
				fill(Decision::SET, rule);
				d.decl = decl;
				if (bool(decl.get("important", false))) {
					d.value = join_value(p_value, true);
				}
				return d;
			}
			if (shorthand_rule.is_empty() && shorthands.has(name)) {
				shorthand_rule = rule;
			}
		}
	}
	if (p_value.strip_edges().is_empty()) {
		return d; // Nothing sets it: nothing to take away.
	}
	if (!shorthand_rule.is_empty()) {
		fill(Decision::ADD, shorthand_rule);
		return d;
	}

	// Nothing styles it yet: a rule of its own in the page's sheet, if the element has a name to make one for.
	if (!p_force_inline && !sheet.is_empty() && (!p_element.id.is_empty() || !p_element.classes.is_empty())) {
		const String selector = StylePatch::selector_for_element(p_element.tag, p_element.id, p_element.classes);
		Dictionary rule;
		rule["kind"] = sheet.get("kind", String());
		rule["file"] = sheet.get("file", String());
		rule["style_index"] = sheet.get("style_index", -1);
		rule["rule_index"] = -1;
		rule["selector"] = selector;
		rule["editable"] = true;
		d.kind = Decision::NEW;
		d.rule = rule;
		d.key = "new|" + rule_key(rule);
		d.placement.where = DesignerPlacement::WHERE_NEW_RULE;
		d.placement.file = rule["file"];
		d.placement.selector = selector;
		d.placement.label = label_of(rule, p_page.html_file);
		return d;
	}
	if (!inline_rule.is_empty()) {
		fill(Decision::ADD, inline_rule);
	}
	return d;
}

// Applies one decision to the text the overlay holds. Empty when it worked.
String apply(const Decision &p_decision, const DesignerPage &p_page, const DesignerElement &p_element, OverlayText &r_text) {
	if (p_decision.kind == Decision::SKIP) {
		return String();
	}
	const ElementSpot spot = spot_of(r_text.get_text(p_page.html_file), p_element.ordinal);
	if (!spot.valid && p_decision.inline_rule) {
		return "The element is not where it was in the page: the file changed.";
	}
	const Dictionary sheet = new_rule_sheet(p_page, p_element.matched);
	const Dictionary ctx = element_context(p_page, sheet, spot);
	Dictionary rule = p_decision.rule;
	if (p_decision.inline_rule) {
		rule["element_offset"] = spot.offset; // Earlier edits of this plan may have moved the start tag.
	}
	Dictionary edit;
	edit["rule"] = rule;
	edit["name"] = p_decision.property;
	edit["value"] = p_decision.value;
	switch (p_decision.kind) {
		case Decision::SET: {
			edit["kind"] = "set_value";
			edit["decl"] = p_decision.decl;
		} break;
		default: {
			edit["kind"] = "add";
		} break;
	}
	String error;
	StyleSource src;
	StyleTarget target;
	StyleOp op;
	if (!StyleModel::make_request(edit, ctx, src, target, op, error)) {
		return error;
	}
	StylePatchResult r = StylePatch::compute(src, target, op, r_text);
	if (p_decision.kind == Decision::NEW && !r.error.is_empty() && r.error.begins_with("Rule \"")) {
		// The sheet has no rule of that selector yet: this is the first property of a new one.
		Dictionary make;
		make["kind"] = "new_rule";
		make["selector"] = rule.get("selector", String());
		make["name"] = p_decision.property;
		make["value"] = p_decision.value;
		if (!StyleModel::make_request(make, ctx, src, target, op, error)) {
			return error;
		}
		r = StylePatch::compute(src, target, op, r_text);
	}
	if (!r.error.is_empty()) {
		return r.error;
	}
	if (r.changed) {
		r_text.changed[r.file] = r.new_text;
	}
	return String();
}

} // namespace

String DesignerPlan::describe() const {
	String out;
	for (const DesignerPlacement &p : placements) {
		out += (out.is_empty() ? "" : ", ") + p.label;
	}
	return out.is_empty() ? String() : "Writes to " + out;
}

String DesignerPlan::text_after(const String &p_file, const String &p_original) const {
	for (const DesignerWrite &w : writes) {
		if (w.file == p_file) {
			return w.new_text;
		}
	}
	return p_original;
}

Vector<String> DesignerPatch::shorthands_of(const String &p_property) {
	return longhand_shorthands(p_property);
}

DesignerPlacement DesignerPatch::preview_placement(const DesignerPage &p_page, const DesignerElement &p_element, const String &p_property, const StyleTextSource &p_text) {
	const Decision d = decide(p_page, p_element, p_property, "0", p_text, false);
	return d.placement;
}

DesignerPlan DesignerPatch::plan(const DesignerPage &p_page, const Vector<DesignerEdit> &p_edits, const StyleTextSource &p_text) {
	DesignerPlan plan;
	if (p_page.html_file.is_empty()) {
		plan.error = "The page has no file.";
		return plan;
	}
	// 1. Where each property goes, from the text as it is.
	Vector<Vector<Decision>> decisions;
	HashMap<String, String> values; // rule key + property -> the value written there
	HashMap<String, bool> conflicts;
	for (const DesignerEdit &e : p_edits) {
		Vector<Decision> per_element;
		for (const StyleProperty &p : e.properties) {
			Decision d = decide(p_page, e.element, p.name, p.value, p_text, false);
			if (d.kind != Decision::SKIP && !d.inline_rule) {
				const String id = d.key + "|" + p.name;
				HashMap<String, String>::Iterator it = values.find(id);
				if (it && it->value != p.value) {
					conflicts[id] = true;
				} else {
					values[id] = p.value;
				}
			}
			per_element.push_back(d);
		}
		decisions.push_back(per_element);
	}
	// 2. A rule two elements share gets one value of a property, or neither is written there.
	for (int i = 0; i < p_edits.size(); i++) {
		for (int j = 0; j < decisions[i].size(); j++) {
			const Decision &d = decisions[i][j];
			if (d.kind != Decision::SKIP && !d.inline_rule && conflicts.has(d.key + "|" + d.property)) {
				decisions.write[i].write[j] = decide(p_page, p_edits[i].element, d.property, p_edits[i].properties[j].value, p_text, true);
			}
		}
	}
	// 3. Apply them in turn, each on the text the one before left.
	OverlayText text(p_text);
	for (int i = 0; i < p_edits.size(); i++) {
		for (const Decision &d : decisions[i]) {
			const String error = apply(d, p_page, p_edits[i].element, text);
			if (!error.is_empty()) {
				plan = DesignerPlan();
				plan.error = error;
				return plan;
			}
			if (d.kind != Decision::SKIP) {
				bool seen = false;
				for (const DesignerPlacement &p : plan.placements) {
					seen = seen || (p.label == d.placement.label);
				}
				if (!seen) {
					plan.placements.push_back(d.placement);
				}
			}
		}
	}
	for (const KeyValue<String, String> &kv : text.changed) {
		DesignerWrite w;
		w.file = kv.key;
		w.old_text = p_text.get_text(kv.key);
		w.new_text = kv.value;
		if (w.old_text != w.new_text) {
			plan.writes.push_back(w);
		}
	}
	// A stable order: the page first, then the sheets by name.
	struct WriteLess {
		String page;
		bool operator()(const DesignerWrite &p_a, const DesignerWrite &p_b) const {
			if ((p_a.file == page) != (p_b.file == page)) {
				return p_a.file == page;
			}
			return p_a.file < p_b.file;
		}
	};
	SortArray<DesignerWrite, WriteLess> sorter;
	sorter.compare.page = p_page.html_file;
	sorter.sort(plan.writes.ptrw(), plan.writes.size());
	if (plan.writes.is_empty()) {
		plan.placements.clear();
	}
	return plan;
}

namespace {

// The page's text with some edits applied, over the caller's source: the plan reads the page through it.
class PageOverride : public StyleTextSource {
	const StyleTextSource &base;
	String page_file;
	String page_text;

public:
	virtual String get_text(const String &p_file) const override {
		return p_file == page_file ? page_text : base.get_text(p_file);
	}

	PageOverride(const StyleTextSource &p_base, const String &p_file, const String &p_text) :
			base(p_base), page_file(p_file), page_text(p_text) {}
};

} // namespace

DesignerPlan DesignerPatch::plan_named(const DesignerPage &p_page, const Vector<DesignerEdit> &p_edits, const StyleTextSource &p_text, Vector<String> *r_classes) {
	const DesignerPlan first = plan(p_page, p_edits, p_text);
	if (!first.error.is_empty() || p_page.html_file.is_empty()) {
		return first;
	}
	// Which elements have nothing to hang a rule on and would be written inline.
	Vector<int> unnamed;
	for (int i = 0; i < p_edits.size(); i++) {
		const DesignerElement &e = p_edits[i].element;
		if (!e.id.is_empty() || !e.classes.is_empty()) {
			continue;
		}
		for (const StyleProperty &p : p_edits[i].properties) {
			if (!p.value.is_empty() && preview_placement(p_page, e, p.name, p_text).where == DesignerPlacement::WHERE_INLINE) {
				unnamed.push_back(i);
				break;
			}
		}
	}
	if (unnamed.is_empty()) {
		return first;
	}
	const String original = p_text.get_text(p_page.html_file);
	String known = original;
	for (int i = 0; i < p_page.sheets.size(); i++) {
		const String file = Dictionary(p_page.sheets[i]).get("file", String());
		if (!file.is_empty() && file != p_page.html_file) {
			known += "\n" + p_text.get_text(file);
		}
	}
	const HtmlSourceTree tree = HtmlSourceTree::scan(original);
	Vector<int> elements;
	tree.get_elements(elements);
	Vector<SourceEdit> edits;
	Vector<DesignerEdit> named = p_edits;
	Vector<String> added;
	for (int i : unnamed) {
		const int ordinal = p_edits[i].element.ordinal;
		if (ordinal < 0 || ordinal >= elements.size()) {
			return first;
		}
		const String tag = p_edits[i].element.tag.is_empty() ? String("box") : p_edits[i].element.tag;
		int n = 1;
		while (known.contains(vformat("%s-%d", tag, n))) {
			n++;
		}
		const String name = vformat("%s-%d", tag, n);
		known += "\n" + name;
		String error;
		const Vector<SourceEdit> patch = HtmlSourcePatcher::set_attribute(original, tree, elements[ordinal], "class", name, &error);
		if (!error.is_empty() || patch.is_empty()) {
			return first;
		}
		for (const SourceEdit &e : patch) {
			edits.push_back(e);
		}
		named.write[i].element.classes.push_back(name);
		added.push_back(vformat("%d:%s", ordinal, name));
	}
	const String patched = HtmlSourcePatcher::apply_edits(original, edits);
	const PageOverride text(p_text, p_page.html_file, patched);
	DesignerPlan second = plan(p_page, named, text);
	if (!second.error.is_empty()) {
		return first;
	}
	for (const DesignerPlacement &pl : second.placements) {
		if (pl.where == DesignerPlacement::WHERE_INLINE) {
			// Some had no sheet to write into after all: the plain plan is as good.
			bool any_new_rule = false;
			for (const DesignerPlacement &q : second.placements) {
				any_new_rule = any_new_rule || q.where != DesignerPlacement::WHERE_INLINE;
			}
			if (!any_new_rule) {
				return first;
			}
		}
	}
	// The page's write is from the text as the user has it, with the class attributes in it.
	bool page_written = false;
	for (DesignerWrite &w : second.writes) {
		if (w.file == p_page.html_file) {
			w.old_text = original;
			page_written = true;
		}
	}
	if (!page_written) {
		DesignerWrite w;
		w.file = p_page.html_file;
		w.old_text = original;
		w.new_text = patched;
		second.writes.insert(0, w);
	}
	if (r_classes) {
		*r_classes = added;
	}
	return second;
}

// ---- Structure ----

bool DesignerPatch::can_contain(const String &p_tag) {
	static const char *const TAGS[] = { "div", "section", "article", "aside", "main", "header", "footer", "nav", "ul", "ol", "li", "form", "fieldset", "body", "details", "figure", "dl", "dd", "blockquote", "menu", "dialog", "address", "hgroup", "search", nullptr };
	for (int i = 0; TAGS[i]; i++) {
		if (p_tag == TAGS[i]) {
			return true;
		}
	}
	return false;
}

Vector<SourceEdit> DesignerPatch::insert(const String &p_html, const HtmlSourceTree &p_tree, int p_parent, int p_before, const String &p_markup, int &r_new_offset, String *r_error) {
	r_new_offset = -1;
	Vector<SourceEdit> edits = HtmlSourcePatcher::insert_element(p_html, p_tree, p_parent, p_before, p_markup, r_error);
	if (!edits.is_empty()) {
		r_new_offset = edits[0].begin + MAX(0, edits[0].replacement.find("<"));
	}
	return edits;
}

namespace {

// The nodes of p_nodes that no other of them contains, in document order.
Vector<int> outermost(const HtmlSourceTree &p_tree, const Vector<int> &p_nodes) {
	Vector<int> out;
	for (int n : p_nodes) {
		bool inside = false;
		for (int a = p_tree.is_valid_node(n) ? p_tree.get(n).parent : -1; a >= 0 && !inside; a = p_tree.get(a).parent) {
			inside = p_nodes.has(a);
		}
		if (!inside && !out.has(n)) {
			out.push_back(n);
		}
	}
	struct ByStart {
		const HtmlSourceTree *tree;
		bool operator()(int p_a, int p_b) const {
			return tree->get(p_a).span.begin < tree->get(p_b).span.begin;
		}
	};
	SortArray<int, ByStart> sorter;
	sorter.compare.tree = &p_tree;
	sorter.sort(out.ptrw(), out.size());
	return out;
}

bool overlaps(const Vector<SourceEdit> &p_edits) {
	for (int i = 0; i < p_edits.size(); i++) {
		for (int j = i + 1; j < p_edits.size(); j++) {
			const SourceEdit &a = p_edits[i];
			const SourceEdit &b = p_edits[j];
			if (a.begin < b.end && b.begin < a.end) {
				return true; // Two replaced ranges share bytes.
			}
			if (a.begin == a.end && b.begin < a.begin && a.begin < b.end) {
				return true; // An insertion inside a range that goes.
			}
			if (b.begin == b.end && a.begin < b.begin && b.begin < a.end) {
				return true;
			}
		}
	}
	return false;
}

} // namespace

Vector<SourceEdit> DesignerPatch::move(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, int p_parent, int p_before, String *r_error) {
	Vector<SourceEdit> all;
	const Vector<int> nodes = outermost(p_tree, p_nodes);
	for (int n : nodes) {
		if (n == p_before) {
			continue;
		}
		String error;
		const Vector<SourceEdit> edits = HtmlSourcePatcher::move_element(p_html, p_tree, n, p_parent, p_before, &error);
		if (!error.is_empty()) {
			if (r_error) {
				*r_error = error;
			}
			return Vector<SourceEdit>();
		}
		SourceText::append_edits(all, edits);
	}
	if (overlaps(all)) {
		if (r_error) {
			*r_error = "These elements cannot move there together: one of them is in the way of another.";
		}
		return Vector<SourceEdit>();
	}
	return all;
}

Vector<SourceEdit> DesignerPatch::copy(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, int p_parent, int p_before, String *r_error) {
	Vector<SourceEdit> all;
	for (int n : outermost(p_tree, p_nodes)) {
		const HtmlSourceNode &node = p_tree.get(n);
		if (!node.span.is_valid() || node.span.end > p_html.length()) {
			if (r_error) {
				*r_error = "The element has no source to copy.";
			}
			return Vector<SourceEdit>();
		}
		const String old_indent = SourceText::only_space_before_on_line(p_html, node.span.begin) ? SourceText::line_indent(p_html, node.span.begin) : String();
		const String markup = SourceText::reindent_following_lines(p_html.substr(node.span.begin, node.span.end - node.span.begin).replace("\r\n", "\n"), old_indent, String());
		String error;
		const Vector<SourceEdit> edits = HtmlSourcePatcher::insert_element(p_html, p_tree, p_parent, p_before, markup, &error);
		if (!error.is_empty()) {
			if (r_error) {
				*r_error = error;
			}
			return Vector<SourceEdit>();
		}
		SourceText::append_edits(all, edits);
	}
	return all;
}

Vector<String> DesignerPatch::extract(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, String *r_error) {
	Vector<String> out;
	for (int n : outermost(p_tree, p_nodes)) {
		const HtmlSourceNode &node = p_tree.get(n);
		if (node.type != HtmlSourceNode::ELEMENT || !node.span.is_valid() || node.span.end > p_html.length()) {
			if (r_error) {
				*r_error = "The element has no source to copy.";
			}
			return Vector<String>();
		}
		const String old_indent = SourceText::only_space_before_on_line(p_html, node.span.begin) ? SourceText::line_indent(p_html, node.span.begin) : String();
		out.push_back(SourceText::reindent_following_lines(p_html.substr(node.span.begin, node.span.end - node.span.begin).replace("\r\n", "\n"), old_indent, String()));
	}
	return out;
}

Vector<SourceEdit> DesignerPatch::paste(const String &p_html, const HtmlSourceTree &p_tree, const Vector<String> &p_markups, int p_parent, int p_before, String *r_error) {
	Vector<SourceEdit> all;
	for (const String &markup : p_markups) {
		String error;
		const Vector<SourceEdit> edits = HtmlSourcePatcher::insert_element(p_html, p_tree, p_parent, p_before, markup, &error);
		if (!error.is_empty()) {
			if (r_error) {
				*r_error = error;
			}
			return Vector<SourceEdit>();
		}
		SourceText::append_edits(all, edits);
	}
	return all;
}

DesignerFileDrop DesignerPatch::file_drop(const String &p_file, const String &p_page, const String &p_component_tag, const Vector<String> &p_component_props) {
	DesignerFileDrop out;
	if (p_file.is_empty() || p_file.ends_with("/")) {
		return out;
	}
	const String ext = p_file.get_extension().to_lower();
	const String name = p_file.get_file();
	if (!p_component_tag.is_empty()) {
		String attrs;
		for (const String &prop : p_component_props) {
			attrs += vformat(" %s=\"\"", prop);
		}
		out.kind = DesignerFileDrop::COMPONENT;
		out.markup = vformat("<%s%s></%s>", p_component_tag, attrs, p_component_tag);
		out.label = vformat("<%s>", p_component_tag);
		return out;
	}
	if (ext == "css") {
		out.kind = DesignerFileDrop::STYLESHEET;
		out.href = p_file.begins_with("res://") && p_page.begins_with("res://") ? p_page.get_base_dir().path_to_file(p_file) : p_file;
		if (out.href.begins_with("./")) {
			out.href = out.href.substr(2); // The sheet is beside the page.
		}
		out.markup = vformat("<link rel=\"stylesheet\" href=\"%s\">", out.href.replace("\"", "&quot;"));
		out.label = vformat("style sheet %s", name);
		return out;
	}
	static const char *const IMAGES[] = { "png", "jpg", "jpeg", "webp", "svg", "bmp", "tga" };
	for (const char *image : IMAGES) {
		if (ext == image) {
			out.kind = DesignerFileDrop::IMAGE;
			out.markup = vformat("<img src=\"%s\" alt=\"%s\">", p_file.replace("\"", "&quot;"), p_file.get_file().get_basename().replace("\"", "&quot;"));
			out.label = vformat("image %s", name);
			return out;
		}
	}
	return out;
}

String DesignerPatch::copy_with_style(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, const HashMap<int, Vector<StyleProperty>> &p_properties, Vector<int> &r_offsets, String *r_error) {
	r_offsets.clear();
	auto fail = [&](const String &p_message) {
		if (r_error) {
			*r_error = p_message;
		}
		return String();
	};
	const Vector<int> nodes = outermost(p_tree, p_nodes);
	if (nodes.is_empty() || !p_tree.is_valid_node(nodes[0])) {
		return fail("Nothing to copy.");
	}
	const int parent = p_tree.get(nodes[0]).parent;
	for (int n : nodes) {
		if (p_tree.get(n).parent != parent) {
			return fail("Elements with different parents cannot be copied together.");
		}
	}
	if (parent < 0) {
		return fail("The element has no parent to hold a copy.");
	}
	// Right after the last of them: before the sibling that follows it.
	const Vector<int> &siblings = p_tree.get(parent).children;
	const int at = siblings.find(nodes[nodes.size() - 1]);
	const int before = at >= 0 && at + 1 < siblings.size() ? siblings[at + 1] : -1;
	String error;
	const Vector<SourceEdit> edits = copy(p_html, p_tree, nodes, parent, before, &error);
	if (!error.is_empty()) {
		return fail(error);
	}
	const Vector<int> offsets = inserted_offsets(edits);
	if (offsets.size() != nodes.size()) {
		return fail("The copy could not be placed.");
	}
	const String text = SourceText::apply_edits(p_html, edits);
	const HtmlSourceTree tree = HtmlSourceTree::scan(text);
	Vector<SourceEdit> style_edits;
	for (int i = 0; i < nodes.size(); i++) {
		const HashMap<int, Vector<StyleProperty>>::ConstIterator props = p_properties.find(nodes[i]);
		if (!props || props->value.is_empty()) {
			continue;
		}
		int copy_node = -1;
		for (int n = 0; n < tree.nodes.size() && copy_node < 0; n++) {
			if (tree.get(n).type == HtmlSourceNode::ELEMENT && tree.get(n).start_tag_span.begin == offsets[i]) {
				copy_node = n;
			}
		}
		if (copy_node < 0) {
			return fail("The copy could not be found to place it.");
		}
		String style_error;
		SourceText::append_edits(style_edits, StyleWriter::inline_edits(text, tree, copy_node, props->value, &style_error));
		if (!style_error.is_empty()) {
			return fail(style_error);
		}
	}
	// The offsets move by what the style attributes added before each tag.
	r_offsets = offsets;
	for (int i = 0; i < r_offsets.size(); i++) {
		for (const SourceEdit &e : style_edits) {
			if (e.begin <= offsets[i]) {
				r_offsets.write[i] += e.replacement.length() - (e.end - e.begin);
			}
		}
	}
	return SourceText::apply_edits(text, style_edits);
}

Vector<int> DesignerPatch::inserted_offsets(const Vector<SourceEdit> &p_edits) {
	// The edits in the order they land (those at one position keep theirs), each shifting what comes after it.
	struct Item {
		SourceEdit edit;
		int order = 0;
	};
	Vector<Item> items;
	for (int i = 0; i < p_edits.size(); i++) {
		Item it;
		it.edit = p_edits[i];
		it.order = i;
		items.push_back(it);
	}
	struct Less {
		bool operator()(const Item &p_a, const Item &p_b) const {
			return p_a.edit.begin == p_b.edit.begin ? p_a.order < p_b.order : p_a.edit.begin < p_b.edit.begin;
		}
	};
	items.sort_custom<Less>();
	Vector<int> out;
	int shift = 0;
	for (const Item &it : items) {
		const int lt = it.edit.replacement.find("<");
		if (it.edit.begin == it.edit.end && lt >= 0) {
			out.push_back(it.edit.begin + shift + lt);
		}
		shift += it.edit.replacement.length() - (it.edit.end - it.edit.begin);
	}
	return out;
}

Vector<SourceEdit> DesignerPatch::remove(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, String *r_error) {
	Vector<SourceEdit> all;
	for (int n : outermost(p_tree, p_nodes)) {
		String error;
		const Vector<SourceEdit> edits = HtmlSourcePatcher::remove_element(p_html, p_tree, n, &error);
		if (!error.is_empty()) {
			if (r_error) {
				*r_error = error;
			}
			return Vector<SourceEdit>();
		}
		SourceText::append_edits(all, edits);
	}
	return all;
}

} // namespace HtmlUI
