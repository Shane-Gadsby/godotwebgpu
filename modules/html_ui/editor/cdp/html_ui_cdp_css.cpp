/**************************************************************************/
/*  html_ui_cdp_css.cpp                                                   */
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

#include "../../style/style_engine.h"
#include "../../view/html_view.h"
#include "../designer_patch.h"
#include "../html_source_patcher.h"
#include "../html_ui_editor_plugin.h"
#include "../style_files.h"
#include "../style_model.h"
#include "cdp_css_model.h"
#include "html_ui_cdp.h"

#include "editor/editor_undo_redo_manager.h"

using namespace HtmlUI;

// The CSS domain's end of the UI main screen: the sheets as the screen has their text, the Styles pane's sections for any element, and the
// write path (the screen's own edit, one undo step) that every DevTools edit goes through.

static const String SOURCE_MARK = "data-hu-n";

static String _sheet_key(CdpSheet::Kind p_kind, const String &p_file, int p_style_index) {
	switch (p_kind) {
		case CdpSheet::SHEET_FILE:
			return "file:" + p_file;
		case CdpSheet::SHEET_STYLE:
			return vformat("style:%s:%d", p_file, p_style_index);
		default:
			return "ua";
	}
}

// The text the screen's panes show for a file: the page itself, a built-in resource, an unsaved script editor buffer, else the disk.
String HtmlUICdp::_file_text(const String &p_file) {
	if (p_file == editor->path) {
		return editor->source;
	}
	if (editor->inline_files.has(p_file)) {
		return editor->_read_text(p_file);
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(editor->path, editor->source);
	return text.get_text(p_file);
}

int HtmlUICdp::_own_source_node(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node) || view->get_dom().get(p_node).type != NODE_ELEMENT) {
		return -1;
	}
	const String *value = view->get_dom().get_attribute(p_node, SOURCE_MARK);
	if (!value || !value->is_valid_int()) {
		return -1;
	}
	const int n = value->to_int();
	return editor->tree.is_valid_node(n) && editor->tree.get(n).type == HtmlSourceNode::ELEMENT ? n : -1;
}

void HtmlUICdp::get_sheets(Vector<CdpSheet> &r_sheets) {
	HtmlView *view = get_view();
	if (!view) {
		return;
	}
	const CdpTextIndex page_index(editor->source);
	HashSet<String> seen;
	// The <style> elements of the preview, in document order, for the sheet's owner.
	Vector<NodeId> style_elements;
	const Dom &dom = view->get_dom();
	for (NodeId i = 0; i < dom.size(); i++) {
		if (dom.is_alive(i) && dom.get(i).type == NODE_ELEMENT && dom.get(i).tag == StringName("style") && !dom.get(i).internal) {
			style_elements.push_back(i);
		}
	}
	Vector<int> source_styles;
	{
		Vector<int> elements;
		editor->tree.get_elements(elements);
		for (int e : elements) {
			if (editor->tree.get(e).tag == "style") {
				source_styles.push_back(e);
			}
		}
	}
	for (const Variant &v : view->get_sheet_list()) {
		const Dictionary d = v;
		const String kind = d.get("kind", String());
		CdpSheet s;
		if (kind == "link") {
			s.kind = CdpSheet::SHEET_FILE;
			s.file = d.get("file", String());
			if (s.file.is_empty()) {
				continue;
			}
			s.text = _file_text(s.file);
			if (s.text.is_empty() && d.has("text")) {
				s.text = d["text"];
			}
		} else if (kind == "style") {
			s.kind = CdpSheet::SHEET_STYLE;
			s.file = editor->path;
			s.style_index = d.get("style_index", -1);
			if (s.style_index < 0 || s.style_index >= source_styles.size()) {
				continue;
			}
			const HtmlSourceNode &node = editor->tree.get(source_styles[s.style_index]);
			if (!node.start_tag_span.is_valid()) {
				continue;
			}
			if (!node.children.is_empty() && editor->tree.get(node.children[0]).span.is_valid()) {
				const SourceSpan span = editor->tree.get(node.children[0]).span;
				s.base = span.begin;
				s.text = editor->source.substr(span.begin, span.end - span.begin);
			} else {
				s.base = node.start_tag_span.end;
			}
			page_index.position(s.base, s.start_line, s.start_column);
			if (s.style_index < style_elements.size()) {
				s.owner = style_elements[s.style_index];
			}
		} else {
			continue;
		}
		s.key = _sheet_key(s.kind, s.file, s.style_index);
		if (seen.has(s.key)) {
			continue;
		}
		seen.insert(s.key);
		r_sheets.push_back(s);
	}
	CdpSheet ua;
	ua.kind = CdpSheet::SHEET_USER_AGENT;
	ua.key = "ua";
	ua.text = css_get_ua_stylesheet_text();
	ua.editable = false;
	r_sheets.push_back(ua);
}

Array HtmlUICdp::get_style_sections(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node) || view->get_dom().get(p_node).type != NODE_ELEMENT) {
		return Array();
	}
	const Ref<HtmlElement> element = view->get_element_handle(p_node);
	if (element.is_null() || !element->is_valid()) {
		return Array();
	}
	Dictionary context;
	context["html_file"] = editor->path;
	const int source_node = _own_source_node(p_node);
	if (source_node >= 0) {
		const HtmlSourceNode &n = editor->tree.get(source_node);
		const HtmlSourceNode::Attr *style = n.find_attribute("style");
		context["inline_value"] = style ? style->value : String();
		context["element_offset"] = n.start_tag_span.is_valid() ? n.start_tag_span.begin : -1;
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(editor->path, editor->source);
	return StyleModel::build_sections(view->get_matched_declarations(element), view->get_inherited_declarations(element), context, text);
}

bool HtmlUICdp::get_inline_style(NodeId p_node, String &r_value, bool &r_has) {
	r_value = String();
	r_has = false;
	const int source_node = _own_source_node(p_node);
	if (source_node < 0) {
		return false;
	}
	const HtmlSourceNode::Attr *style = editor->tree.get(source_node).find_attribute("style");
	r_has = style != nullptr;
	if (style) {
		r_value = style->value;
	}
	return true;
}

bool HtmlUICdp::make_inline_style_edit(NodeId p_node, const String &p_value, CdpFileEdit &r_edit, String &r_error) {
	const int source_node = _own_source_node(p_node);
	if (source_node < 0) {
		r_error = "The element is not in the page's source, so its style attribute cannot be written.";
		return false;
	}
	r_edit.file = editor->path;
	r_edit.edits.clear();
	const bool has = editor->tree.get(source_node).find_attribute("style") != nullptr;
	String error;
	if (p_value.strip_edges().is_empty()) {
		// No declaration left: the attribute goes, as the Styles pane does it.
		if (has) {
			r_edit.edits = HtmlSourcePatcher::remove_attribute(editor->source, editor->tree, source_node, "style", &error);
		}
	} else {
		r_edit.edits = HtmlSourcePatcher::set_attribute(editor->source, editor->tree, source_node, "style", p_value, &error);
	}
	if (!error.is_empty()) {
		r_error = error;
		return false;
	}
	return true;
}

String HtmlUICdp::apply_file_edits(const Vector<CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin) {
	return _apply_edits(p_edits, p_action, p_origin, -1);
}

String HtmlUICdp::_apply_edits(const Vector<CdpFileEdit> &p_edits, const String &p_action, uint32_t p_origin, int p_select_offset) {
	Vector<DesignerWrite> writes;
	for (const CdpFileEdit &fe : p_edits) {
		const String old_text = _file_text(fe.file);
		Vector<SourceEdit> sorted = fe.edits;
		struct EditLess {
			bool operator()(const SourceEdit &p_a, const SourceEdit &p_b) const { return p_a.begin < p_b.begin; }
		};
		sorted.sort_custom<EditLess>();
		int cursor = 0;
		for (const SourceEdit &e : sorted) {
			if (e.begin < cursor || e.end < e.begin || e.end > old_text.length()) {
				return "The edit does not fit the file as it is now.";
			}
			cursor = e.end;
		}
		DesignerWrite w;
		w.file = fe.file;
		w.old_text = old_text;
		w.new_text = SourceText::apply_edits(old_text, fe.edits);
		if (w.new_text != w.old_text) {
			writes.push_back(w);
		}
	}
	if (writes.is_empty()) {
		return String();
	}
	return _commit_writes(writes, p_action, p_origin, p_select_offset);
}

String HtmlUICdp::_commit_writes(const Vector<DesignerWrite> &p_writes, const String &p_action, uint32_t p_origin, int p_select_offset) {
	const Vector<DesignerWrite> &writes = p_writes;
	edit_origin = p_origin;
	// The element the edit makes is the one the screen selects once the page is read again.
	editor->pending_select_offset = p_select_offset;
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	const int history = ur ? ur->get_history_id_for_object(editor) : EditorUndoRedoManager::INVALID_HISTORY;
	const int before = ur && ur->has_history(history) ? ur->get_or_create_history(history).undo_stack.size() : -1;
	editor->_commit_files_text(p_action, writes);
	editor->pending_select_offset = -1;
	edit_origin = 0;
	_keep_caret_on_selection();
	if (ur && ur->has_history(history) && ur->get_or_create_history(history).undo_stack.size() > before) {
		_note_commit();
	}
	// The file must say what was written: a file that could not be written (read only, a script editor refusing) is an error, not a silent no-op.
	for (const DesignerWrite &w : writes) {
		if (_file_text(w.file) != w.new_text) {
			return vformat("%s could not be written.", w.file.get_file());
		}
	}
	return String();
}

String HtmlUICdp::edit_node_properties(NodeId p_node, const Vector<Pair<String, String>> &p_properties, const String &p_action, uint32_t p_origin) {
	HtmlView *view = get_view();
	const int source_node = _own_source_node(p_node);
	if (!view || source_node < 0) {
		return "The element is not in the page's source, so its style cannot be written.";
	}
	const Ref<HtmlElement> element = view->get_element_handle(p_node);
	if (element.is_null() || !element->is_valid()) {
		return "The element is gone.";
	}
	DesignerEdit edit;
	{
		Vector<int> elements;
		editor->tree.get_elements(elements);
		edit.element.ordinal = elements.find(source_node);
		const HtmlSourceNode &n = editor->tree.get(source_node);
		edit.element.tag = n.tag;
		const HtmlSourceNode::Attr *id = n.find_attribute("id");
		edit.element.id = id ? id->value : String();
		const HtmlSourceNode::Attr *cls = n.find_attribute("class");
		if (cls) {
			edit.element.classes = cls->value.split(" ", false);
		}
		edit.element.matched = view->get_matched_declarations(element);
	}
	for (const Pair<String, String> &p : p_properties) {
		StyleProperty property;
		property.name = p.first;
		property.value = p.second;
		edit.properties.push_back(property);
	}
	DesignerPage page;
	page.html_file = editor->path;
	page.sheets = view->get_sheet_list();
	HtmlUIStyleFiles::TextSource text;
	text.set_own(editor->path, editor->source);
	Vector<DesignerEdit> edits;
	edits.push_back(edit);
	const DesignerPlan plan = DesignerPatch::plan(page, edits, text);
	if (!plan.error.is_empty()) {
		return plan.error;
	}
	if (!plan.changed()) {
		return String();
	}
	return _commit_writes(plan.writes, p_action, p_origin, -1);
}

bool HtmlUICdp::get_new_rule_sheet(String &r_key) {
	const Dictionary sheet = Dictionary(editor->_style_context()).get("new_rule_sheet", Dictionary());
	const String file = sheet.get("file", String());
	if (file.is_empty()) {
		return false;
	}
	r_key = _sheet_key(String(sheet.get("kind", String())) == "style" ? CdpSheet::SHEET_STYLE : CdpSheet::SHEET_FILE, file, sheet.get("style_index", -1));
	return true;
}

void HtmlUICdp::force_pseudo_state(NodeId p_node, bool p_hover, bool p_active, bool p_focus) {
	HtmlView *view = get_view();
	if (view && view->get_dom().is_alive(p_node)) {
		view->set_forced_state(view->get_element_handle(p_node), p_hover, p_active, p_focus);
	}
}
