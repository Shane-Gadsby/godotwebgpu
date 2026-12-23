/**************************************************************************/
/*  html_ui_cdp_dom.cpp                                                   */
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

#include "../../view/html_view.h"
#include "../html_source_patcher.h"
#include "../html_ui_editor_plugin.h"
#include "html_ui_cdp.h"

#include "editor/editor_undo_redo_manager.h"

using namespace HtmlUI;

// The DOM editing half of the UI main screen's end of DevTools (DESIGN.md, "Chrome DevTools", stage 3): what the Elements panel changes on
// the page is written into the page's source as a text patch, by the same HtmlSourcePatcher the screen's own tools use, and goes through
// the screen's edit path as one step of the editor's undo. The preview, the Source view and the panes follow, and so does every client
// (the page is compared with what the clients were told on every reload: html_ui_cdp.cpp).

static const String SOURCE_MARK = "data-hu-n";
static constexpr int MAX_UNDO_ENTRIES = 64;

// ---- What the edit would be an edit of ----

// The preview is the text the screen has, or the marks it carries (the source tree's indices) are of another text.
String HtmlUICdp::_check_editable() {
	HtmlView *view = get_view();
	if (!view || editor->path.is_empty()) {
		return "No page is open on the UI screen.";
	}
	if (editor->source != loaded_source) {
		return "The page changed in the editor and the preview has not caught up: try again.";
	}
	return String();
}

void HtmlUICdp::_rebuild_marks() {
	mark_at.clear();
	mark_length.clear();
	leaf_by_begin.clear();
	const HtmlSourceTree &tree = editor->tree;
	int last = -1;
	for (int i = 1; i < tree.nodes.size(); i++) {
		const HtmlSourceNode &n = tree.get(i);
		if (n.type == HtmlSourceNode::ELEMENT && n.start_tag_span.is_valid()) {
			// Exactly what the screen put in the preview's text (_reload_preview).
			const int at = HtmlSourcePatcher::get_start_tag_name_end(editor->source, n);
			if (at < last) {
				mark_at.clear(); // Not in document order: the offsets cannot be mapped, and nothing is.
				mark_length.clear();
				return;
			}
			last = at;
			mark_at.push_back(at);
			mark_length.push_back(vformat(" data-hu-n=\"%d\"", i).length());
		} else if ((n.type == HtmlSourceNode::TEXT || n.type == HtmlSourceNode::COMMENT) && n.span.is_valid()) {
			leaf_by_begin[n.span.begin] = i;
		}
	}
}

// An offset in the preview's text (with the marks in it) as an offset in the source; -1 when it is inside a mark.
int HtmlUICdp::_source_offset(int p_marked_offset) {
	if (mark_at.is_empty() && leaf_by_begin.is_empty()) {
		_rebuild_marks();
	}
	int shift = 0;
	for (int i = 0; i < mark_at.size(); i++) {
		const int begin = mark_at[i] + shift;
		if (p_marked_offset < begin) {
			break;
		}
		if (p_marked_offset < begin + mark_length[i]) {
			return -1;
		}
		shift += mark_length[i];
	}
	return p_marked_offset - shift;
}

// The text or comment node of the source a text or comment node of the page is: the one that begins and ends where it does.
int HtmlUICdp::_source_leaf_for(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node)) {
		return -1;
	}
	const HtmlUI::Node &n = view->get_dom().get(p_node);
	if ((n.type != NODE_TEXT && n.type != NODE_COMMENT) || !view->get_dom().get_span(p_node).is_valid() || n.internal || n.from_template) {
		return -1;
	}
	if (mark_at.is_empty() && leaf_by_begin.is_empty()) {
		_rebuild_marks();
	}
	const SourceSpan leaf_span = view->get_dom().get_span(p_node);
	const int begin = _source_offset(leaf_span.begin), end = _source_offset(leaf_span.end);
	HashMap<int, int>::ConstIterator it = leaf_by_begin.find(begin);
	if (begin < 0 || end < 0 || !it) {
		return -1;
	}
	const HtmlSourceNode &leaf = editor->tree.get(it->value);
	if (leaf.span.end != end || leaf.type != (n.type == NODE_TEXT ? HtmlSourceNode::TEXT : HtmlSourceNode::COMMENT)) {
		return -1;
	}
	return it->value;
}

NodeId HtmlUICdp::_dom_node_at_start_tag(int p_offset) {
	for (int i = 1; i < editor->tree.nodes.size(); i++) {
		const HtmlSourceNode &n = editor->tree.get(i);
		if (n.type == HtmlSourceNode::ELEMENT && n.start_tag_span.is_valid() && n.start_tag_span.begin == p_offset) {
			return _dom_node_for_source(i);
		}
	}
	return INVALID_NODE;
}

static String _not_in_source(const char *p_what) {
	return vformat("The %s is not in the page's source (the parser, a component or a script made it), so it cannot be changed there.", p_what);
}

// ---- The edits ----

static bool _is_page_root_tag(const String &p_tag) {
	return p_tag == "html" || p_tag == "head" || p_tag == "body";
}

// Tags whose name cannot be given to or taken from an element: they change how the rest of the page is read.
static bool _is_special_tag(const String &p_tag) {
	static const char *tags[] = { "html", "head", "body", "script", "style", "textarea", "title", "xmp", "plaintext", "iframe", "noembed", "noframes", "noscript", "template", "svg", "math", "frameset", "frame", "select", "option", "optgroup", "table", "caption", "colgroup", "col", "thead", "tbody", "tfoot", "tr", "td", "th", "image", "isindex", nullptr };
	for (int i = 0; tags[i]; i++) {
		if (p_tag == tags[i]) {
			return true;
		}
	}
	return HtmlSourceTree::is_void_tag(p_tag);
}

String HtmlUICdp::_edit_attributes(const CdpDomEdit &p_edit, Vector<SourceEdit> &r_edits) {
	const int sn = _own_source_node(p_edit.node);
	if (sn < 0) {
		return _not_in_source("element");
	}
	const HtmlSourceNode &node = editor->tree.get(sn);
	if (!node.start_tag_span.is_valid() || String(get_view()->get_dom().get(p_edit.node).tag) != node.tag) {
		return "The element is not the one the source has at that place: try again.";
	}
	// The last change of a name is the one that counts.
	Vector<CdpAttributeChange> changes;
	for (const CdpAttributeChange &c : p_edit.attributes) {
		bool replaced = false;
		for (int i = 0; i < changes.size() && !replaced; i++) {
			if (changes[i].name == c.name) {
				changes.write[i] = c;
				replaced = true;
			}
		}
		if (!replaced) {
			changes.push_back(c);
		}
	}
	String error;
	const String old_name = p_edit.name.to_lower();
	const HtmlSourceNode::Attr *old_attribute = old_name.is_empty() ? nullptr : node.find_attribute(old_name);
	int renamed_to = -1; // The change that takes the place of the attribute the text replaces.
	if (old_attribute) {
		bool kept = false;
		int first_set = -1;
		for (int i = 0; i < changes.size(); i++) {
			kept = kept || (changes[i].name == old_name && !changes[i].remove);
			if (first_set < 0 && !changes[i].remove) {
				first_set = i;
			}
		}
		if (!kept && first_set >= 0 && !node.find_attribute(changes[first_set].name) && old_attribute->name_span.is_valid()) {
			// The attribute is renamed where it stands, so the order of the attributes in the file is kept.
			r_edits.push_back(SourceEdit(old_attribute->name_span.begin, old_attribute->name_span.end, changes[first_set].name));
			renamed_to = first_set;
			const Vector<SourceEdit> value = HtmlSourcePatcher::set_attribute(editor->source, editor->tree, sn, old_name, changes[first_set].value, &error);
			if (!error.is_empty()) {
				return error;
			}
			SourceText::append_edits(r_edits, value);
		} else if (!kept) {
			const Vector<SourceEdit> removal = HtmlSourcePatcher::remove_attribute(editor->source, editor->tree, sn, old_name, &error);
			if (!error.is_empty()) {
				return error;
			}
			SourceText::append_edits(r_edits, removal);
		}
	}
	for (int i = 0; i < changes.size(); i++) {
		if (i == renamed_to) {
			continue;
		}
		const CdpAttributeChange &c = changes[i];
		if (old_attribute && c.name == old_name && c.remove) {
			continue; // Gone with the attribute that was replaced.
		}
		const Vector<SourceEdit> e = c.remove ? HtmlSourcePatcher::remove_attribute(editor->source, editor->tree, sn, c.name, &error) : HtmlSourcePatcher::set_attribute(editor->source, editor->tree, sn, c.name, c.value, &error);
		if (!error.is_empty()) {
			return error;
		}
		SourceText::append_edits(r_edits, e);
	}
	return String();
}

String HtmlUICdp::_edit_text(const CdpDomEdit &p_edit, Vector<SourceEdit> &r_edits) {
	const int leaf = _source_leaf_for(p_edit.node);
	if (leaf < 0) {
		return _not_in_source("text");
	}
	const HtmlSourceNode &node = editor->tree.get(leaf);
	const String &source = editor->source;
	if (node.span.end > source.length() || node.span.end < node.span.begin) {
		return "The text is not where the source says: try again.";
	}
	String value = p_edit.text.replace("\r\n", "\n");
	if (SourceText::detect_eol(source) == "\r\n") {
		value = value.replace("\n", "\r\n");
	}
	if (node.type == HtmlSourceNode::COMMENT) {
		const String text = source.substr(node.span.begin, node.span.end - node.span.begin);
		if (text.length() < 7 || !text.begins_with("<!--") || !text.ends_with("-->")) {
			return "The comment is not closed in the source, so its text cannot be set.";
		}
		if (value.contains("-->") || value.contains("--!>") || value.begins_with(">") || value.begins_with("->")) {
			return "The text would end the comment.";
		}
		if (text.substr(4, text.length() - 7) != value) {
			r_edits.push_back(SourceEdit(node.span.begin + 4, node.span.end - 3, value));
		}
		return String();
	}
	// Text stays text: what would be markup is escaped, except in a script or a style, which have no markup in them and are ended by their own end tag.
	String written = value;
	const HtmlSourceNode &parent = editor->tree.get(node.parent >= 0 ? node.parent : 0);
	if (parent.type == HtmlSourceNode::ELEMENT && (parent.tag == "script" || parent.tag == "style")) {
		if (value.to_lower().contains("</" + parent.tag)) {
			return vformat("The text cannot be written inside <%s>: it would end the element.", parent.tag);
		}
	} else {
		written = HtmlSourcePatcher::escape_text(value);
	}
	if (source.substr(node.span.begin, node.span.end - node.span.begin) != written) {
		r_edits.push_back(SourceEdit(node.span.begin, node.span.end, written));
	}
	return String();
}

String HtmlUICdp::_edit_rename(const CdpDomEdit &p_edit, Vector<SourceEdit> &r_edits, int &r_select) {
	const int sn = _own_source_node(p_edit.node);
	if (sn < 0) {
		return _not_in_source("element");
	}
	const HtmlSourceNode &node = editor->tree.get(sn);
	const String name = p_edit.name.to_lower();
	if (name.is_empty() || name.length() > 64 || !(name[0] >= 'a' && name[0] <= 'z')) {
		return "The tag name is not valid.";
	}
	for (int i = 0; i < name.length(); i++) {
		const char32_t c = name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
			return "The tag name is not valid.";
		}
	}
	if (name == node.tag) {
		return String();
	}
	if (_is_special_tag(node.tag) || _is_special_tag(name) || !node.name_span.is_valid() || !node.start_tag_span.is_valid() || String(get_view()->get_dom().get(p_edit.node).tag) != node.tag) {
		return vformat("A <%s> cannot be renamed to <%s>: one of them changes how the rest of the page is read, or has no content of its own.", node.tag, name);
	}
	const String &source = editor->source;
	if (node.name_span.end > source.length() || source.substr(node.name_span.begin, node.name_span.end - node.name_span.begin).to_lower() != node.tag) {
		return "The tag is not where the source says: try again.";
	}
	r_edits.push_back(SourceEdit(node.name_span.begin, node.name_span.end, name));
	if (node.end_tag_span.is_valid()) {
		const int begin = node.end_tag_span.begin + 2;
		if (node.end_tag_span.end > source.length() || source.substr(begin, node.tag.length()).to_lower() != node.tag) {
			return "The end tag is not where the source says: try again.";
		}
		r_edits.push_back(SourceEdit(begin, begin + node.tag.length(), name));
	}
	r_select = node.start_tag_span.begin;
	return String();
}

String HtmlUICdp::_edit_outer_html(const CdpDomEdit &p_edit, Vector<SourceEdit> &r_edits, int &r_select) {
	const int sn = _own_source_node(p_edit.node);
	if (sn < 0) {
		return _not_in_source("element");
	}
	const HtmlSourceNode &node = editor->tree.get(sn);
	const String &source = editor->source;
	if (!node.span.is_valid() || node.span.end > source.length() || String(get_view()->get_dom().get(p_edit.node).tag) != node.tag) {
		return "The element is not where the source says: try again.";
	}
	String html = p_edit.text.replace("\r\n", "\n");
	if (SourceText::detect_eol(source) == "\r\n") {
		html = html.replace("\n", "\r\n");
	}
	if (html.strip_edges().is_empty()) {
		if (_is_page_root_tag(node.tag)) {
			return vformat("The <%s> element cannot be removed.", node.tag);
		}
		String error;
		r_edits = HtmlSourcePatcher::remove_element(source, editor->tree, sn, &error);
		return error;
	}
	// The markup is read on its own first: it must be whole (every element closed, no stray end tag), or it would swallow or end the rest of the
	// page, and it must not bring the elements that only a document has.
	const HtmlSourceTree fragment = HtmlSourceTree::scan(html);
	if (!fragment.stray_end_tags.is_empty() || !fragment.directives.is_empty()) {
		return fragment.stray_end_tags.is_empty() ? "The markup cannot hold a doctype." : vformat("The markup has an end tag, </%s>, that closes nothing.", fragment.stray_end_tags[0].tag);
	}
	bool foreign_context = false;
	{
		HtmlView *view = get_view();
		int guard = 0;
		for (NodeId a = p_edit.node; a != INVALID_NODE && guard < 100000; a = view->get_dom().get(a).parent, guard++) {
			const StringName tag = view->get_dom().get(a).tag;
			foreign_context = foreign_context || tag == StringName("svg") || tag == StringName("math");
		}
	}
	Vector<bool> in_foreign;
	in_foreign.resize(fragment.nodes.size());
	in_foreign.fill(foreign_context);
	int root_elements = 0;
	int first_element_offset = -1;
	for (int i = 1; i < fragment.nodes.size(); i++) {
		const HtmlSourceNode &n = fragment.get(i);
		if (n.type == HtmlSourceNode::FREE) {
			continue;
		}
		const bool inside = n.parent > 0 && in_foreign[n.parent];
		if (n.type == HtmlSourceNode::COMMENT && n.unterminated) {
			return "A comment in the markup is not closed.";
		}
		if (n.type != HtmlSourceNode::ELEMENT) {
			continue;
		}
		if (n.start_tag_unterminated) {
			return vformat("The <%s> tag in the markup is not finished.", n.tag);
		}
		for (const HtmlSourceNode::Attr &a : n.attributes) {
			if (a.unterminated || a.name == SOURCE_MARK) {
				return a.unterminated ? String("An attribute value in the markup is not closed.") : String("The markup cannot hold the editor's own mark.");
			}
		}
		const bool own_root = n.parent == 0 && n.tag == node.tag;
		const bool inside_html = node.tag == "html" && (n.tag == "head" || n.tag == "body") && n.parent > 0 && fragment.get(n.parent).tag == "html";
		if (_is_page_root_tag(n.tag) && !own_root && !inside_html) {
			return vformat("The markup cannot hold a <%s> element here.", n.tag);
		}
		if (n.tag == "frameset" || n.tag == "frame") {
			return "The markup cannot hold frames.";
		}
		in_foreign.write[i] = inside || n.tag == "svg" || n.tag == "math";
		if (!HtmlSourceTree::is_void_tag(n.tag) && !n.end_tag_span.is_valid() && !(n.self_closing && in_foreign[i])) {
			return vformat("The <%s> element in the markup has no end tag: close every element.", n.tag);
		}
		if (n.parent == 0) {
			root_elements++;
			if (first_element_offset < 0) {
				first_element_offset = n.start_tag_span.begin;
			}
		}
	}
	if (_is_page_root_tag(node.tag)) {
		// The page's own elements are replaced by one of the same kind, with nothing else beside it.
		bool others = false;
		for (int c : fragment.get(0).children) {
			const HtmlSourceNode &n = fragment.get(c);
			others = others || (n.type == HtmlSourceNode::TEXT && !html.substr(n.span.begin, n.span.end - n.span.begin).strip_edges().is_empty());
		}
		bool same_root = false;
		for (int c : fragment.get(0).children) {
			const HtmlSourceNode &n = fragment.get(c);
			same_root = same_root || (n.type == HtmlSourceNode::ELEMENT && n.tag == node.tag);
		}
		if (root_elements != 1 || others || !same_root) {
			return vformat("The <%s> element is replaced by one <%s> element.", node.tag, node.tag);
		}
	}
	if (source.substr(node.span.begin, node.span.end - node.span.begin) != html) {
		r_edits.push_back(SourceEdit(node.span.begin, node.span.end, html));
	}
	r_select = first_element_offset >= 0 ? node.span.begin + first_element_offset : -1;
	return String();
}

String HtmlUICdp::_edit_remove(const CdpDomEdit &p_edit, Vector<SourceEdit> &r_edits) {
	HtmlView *view = get_view();
	const HtmlUI::Node &n = view->get_dom().get(p_edit.node);
	int sn = -1;
	if (n.type == NODE_ELEMENT) {
		sn = _own_source_node(p_edit.node);
		if (sn >= 0 && (_is_page_root_tag(editor->tree.get(sn).tag) || String(n.tag) != editor->tree.get(sn).tag)) {
			return _is_page_root_tag(editor->tree.get(sn).tag) ? vformat("The <%s> element cannot be removed.", editor->tree.get(sn).tag) : String("The element is not the one the source has at that place: try again.");
		}
		if (sn < 0 && _is_page_root_tag(String(n.tag))) {
			return vformat("The <%s> element cannot be removed.", String(n.tag));
		}
	} else {
		sn = _source_leaf_for(p_edit.node);
	}
	if (sn < 0) {
		return _not_in_source(n.type == NODE_ELEMENT ? "element" : "node");
	}
	String error;
	r_edits = HtmlSourcePatcher::remove_element(editor->source, editor->tree, sn, &error);
	return error;
}

String HtmlUICdp::_edit_move(const CdpDomEdit &p_edit, Vector<SourceEdit> &r_edits, int &r_select) {
	HtmlView *view = get_view();
	const Dom &dom = view->get_dom();
	const HtmlSourceTree &tree = editor->tree;
	const int sn = _own_source_node(p_edit.node);
	if (sn < 0) {
		return _not_in_source("element");
	}
	const HtmlSourceNode &node = tree.get(sn);
	if (_is_page_root_tag(node.tag) || !node.span.is_valid() || String(dom.get(p_edit.node).tag) != node.tag) {
		return _is_page_root_tag(node.tag) ? vformat("The <%s> element cannot be moved or copied.", node.tag) : String("The element is not the one the source has at that place: try again.");
	}
	// Where it goes: an element of the source, or the page's body when the source has none of its own.
	int parent = _own_source_node(p_edit.target);
	if (parent < 0) {
		if (dom.get(p_edit.target).tag == StringName("body")) {
			parent = tree.get_body_container();
		}
		if (parent < 0) {
			return _not_in_source("target element");
		}
	} else if (String(dom.get(p_edit.target).tag) != tree.get(parent).tag) {
		return "The target is not the one the source has at that place: try again.";
	}
	const String &target_tag = tree.get(parent).tag;
	if (HtmlSourceTree::is_void_tag(target_tag) || target_tag == "script" || target_tag == "style" || target_tag == "textarea" || target_tag == "title" || target_tag == "template") {
		return vformat("Nothing can be put inside a <%s>.", target_tag);
	}
	int before = -1;
	if (p_edit.before != INVALID_NODE) {
		before = dom.get(p_edit.before).type == NODE_ELEMENT ? _own_source_node(p_edit.before) : _source_leaf_for(p_edit.before);
		if (before < 0) {
			return _not_in_source("node to insert before");
		}
		if (tree.get(before).parent != parent) {
			return "The node to insert before is not a child of the target in the source (the parser placed it elsewhere).";
		}
	}
	for (int a = parent; a >= 0; a = tree.get(a).parent) {
		if (a == sn) {
			return "The element cannot be moved into itself or into what is inside it.";
		}
	}
	String error;
	if (p_edit.kind == CdpDomEdit::MOVE) {
		r_edits = HtmlSourcePatcher::move_element(editor->source, tree, sn, parent, before, &error);
	} else {
		const String old_indent = SourceText::only_space_before_on_line(editor->source, node.span.begin) ? SourceText::line_indent(editor->source, node.span.begin) : String();
		const String html = SourceText::reindent_following_lines(editor->source.substr(node.span.begin, node.span.end - node.span.begin).replace("\r\n", "\n"), old_indent, String());
		r_edits = HtmlSourcePatcher::insert_element(editor->source, tree, parent, before, html, &error);
	}
	if (!error.is_empty() || r_edits.is_empty()) {
		return error;
	}
	// Where the element's start tag is once the edits are in: the insertion is the last edit, and what is removed before it moves it back.
	const SourceEdit &insertion = r_edits[r_edits.size() - 1];
	int shift = 0;
	for (int i = 0; i + 1 < r_edits.size(); i++) {
		if (r_edits[i].end <= insertion.begin) {
			shift += r_edits[i].replacement.length() - (r_edits[i].end - r_edits[i].begin);
		}
	}
	const int tag_at = insertion.replacement.find("<");
	r_select = tag_at < 0 ? -1 : insertion.begin + shift + tag_at;
	return String();
}

// ---- Applying and undoing ----

String HtmlUICdp::apply_dom_edit(const CdpDomEdit &p_edit, NodeId &r_result) {
	r_result = INVALID_NODE;
	String error = _check_editable();
	if (!error.is_empty()) {
		return error;
	}
	HtmlView *view = get_view();
	if (!view->get_dom().is_alive(p_edit.node)) {
		return "Could not find node with given id";
	}
	Vector<SourceEdit> edits;
	int select = -1;
	String action;
	switch (p_edit.kind) {
		case CdpDomEdit::SET_ATTRIBUTES:
			action = "Edit attributes in DevTools";
			error = _edit_attributes(p_edit, edits);
			break;
		case CdpDomEdit::SET_TEXT:
			action = "Edit text in DevTools";
			error = _edit_text(p_edit, edits);
			break;
		case CdpDomEdit::RENAME:
			action = "Rename element in DevTools";
			error = _edit_rename(p_edit, edits, select);
			break;
		case CdpDomEdit::SET_OUTER_HTML:
			action = "Edit element HTML in DevTools";
			error = _edit_outer_html(p_edit, edits, select);
			break;
		case CdpDomEdit::REMOVE:
			action = "Delete element in DevTools";
			error = _edit_remove(p_edit, edits);
			break;
		case CdpDomEdit::MOVE:
			action = "Move element in DevTools";
			error = _edit_move(p_edit, edits, select);
			break;
		case CdpDomEdit::COPY:
			action = "Copy element in DevTools";
			error = _edit_move(p_edit, edits, select);
			break;
	}
	if (!error.is_empty()) {
		return error;
	}
	if (edits.is_empty()) {
		// Already so (a value that is the one it has, a move to where it is).
		r_result = p_edit.node;
		return String();
	}
	CdpFileEdit file_edit;
	file_edit.file = editor->path;
	file_edit.edits = edits;
	Vector<CdpFileEdit> files;
	files.push_back(file_edit);
	// The edit that makes an element is the one the screen selects afterwards, as its own tools do; the others leave the selection where it is.
	const bool selects = p_edit.kind == CdpDomEdit::SET_OUTER_HTML || p_edit.kind == CdpDomEdit::RENAME || p_edit.kind == CdpDomEdit::MOVE || p_edit.kind == CdpDomEdit::COPY;
	error = _apply_edits(files, action, 0, selects ? select : -1);
	if (!error.is_empty()) {
		return error;
	}
	if (select >= 0 && (p_edit.kind == CdpDomEdit::RENAME || p_edit.kind == CdpDomEdit::MOVE || p_edit.kind == CdpDomEdit::COPY)) {
		r_result = _dom_node_at_start_tag(select);
	}
	return String();
}

// A change to the page's text that did not come from the Source view puts its caret somewhere in the new text, and the screen then selects
// the element the caret is in (_sync_from_caret): DevTools would see its selection jump to a neighbour (to the <body> after a new style
// rule was added to a <style> element). The caret goes to the start tag of the selected element, as it does when that element is picked.
void HtmlUICdp::_keep_caret_on_selection() {
	if (editor->selected_node >= 0) {
		editor->_select_source_location(editor->selected_node);
	}
}

// What the editor's history holds on top now, noted when a client made it: only that can be undone from DevTools.
void HtmlUICdp::_note_commit() {
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	if (!ur) {
		return;
	}
	const int history = ur->get_history_id_for_object(editor);
	if (!ur->has_history(history)) {
		return;
	}
	EditorUndoRedoManager::History &h = ur->get_or_create_history(history);
	if (h.undo_stack.is_empty() || !h.undo_redo) {
		return;
	}
	DoneAction d;
	d.history = history;
	d.timestamp = h.undo_stack.back()->get().timestamp;
	d.name = h.undo_stack.back()->get().action_name;
	d.stack_size = h.undo_stack.size();
	d.version = h.undo_redo->get_version();
	done_actions.push_back(d);
	if (done_actions.size() > MAX_UNDO_ENTRIES) {
		done_actions.remove_at(0);
	}
	undone_actions.clear();
}

String HtmlUICdp::undo_dom_edit(bool p_redo) {
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	Vector<DoneAction> &from = p_redo ? undone_actions : done_actions;
	if (!ur || from.is_empty()) {
		return p_redo ? "Nothing to redo." : "Nothing to undo.";
	}
	const DoneAction d = from[from.size() - 1];
	EditorUndoRedoManager::History &h = ur->get_or_create_history(d.history);
	List<EditorUndoRedoManager::Action> &stack = p_redo ? h.redo_stack : h.undo_stack;
	// Only the change the client made, and only while nothing happened in the editor's history since: otherwise the top of it is someone else's.
	if (!h.undo_redo || stack.size() != d.stack_size || stack.is_empty() || stack.back()->get().timestamp != d.timestamp || stack.back()->get().action_name != d.name || h.undo_redo->get_version() != d.version) {
		done_actions.clear();
		undone_actions.clear();
		return "The editor's undo history has moved on since this change, so it is not undone from here: undo it in the editor.";
	}
	if (!(p_redo ? ur->redo_history(d.history) : ur->undo_history(d.history))) {
		return p_redo ? "Could not redo." : "Could not undo.";
	}
	_keep_caret_on_selection();
	from.resize(from.size() - 1);
	DoneAction moved = d;
	List<EditorUndoRedoManager::Action> &other = p_redo ? h.undo_stack : h.redo_stack;
	moved.stack_size = other.size();
	moved.version = h.undo_redo->get_version();
	if (!other.is_empty()) {
		moved.timestamp = other.back()->get().timestamp;
		moved.name = other.back()->get().action_name;
	}
	(p_redo ? done_actions : undone_actions).push_back(moved);
	return String();
}
