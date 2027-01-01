/**************************************************************************/
/*  html_ui_editor_inspector.cpp                                          */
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

#ifdef TOOLS_ENABLED

// The UI screen's side of the Inspector rows for the selected element (html_ui_element_inspector.h): what the screen tells the Inspector
// about the element, and the edits it makes when the Inspector sets a row. Every edit is one step of the screen's own undo history.

#include "../view/html_component.h"
#include "../view/html_element.h"
#include "css_source_patcher.h"
#include "html_source_patcher.h"
#include "html_ui_editor_plugin.h"
#include "style_files.h"
#include "style_patch.h"

#include "editor/docks/inspector_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"

using namespace HtmlUI;

bool HtmlUIEditor::_selected_text(String &r_text) const {
	r_text = String();
	if (selected_node < 0) {
		return false;
	}
	const HtmlSourceNode &n = tree.get(selected_node);
	if (HtmlSourceTree::is_void_tag(n.tag) || !n.span.is_valid()) {
		return false;
	}
	String text;
	for (int i = 0; i < n.children.size(); i++) {
		const HtmlSourceNode &c = tree.get(n.children[i]);
		if (c.type == HtmlSourceNode::ELEMENT) {
			return false;
		}
		if (c.type == HtmlSourceNode::TEXT) {
			text += source.substr(c.span.begin, c.span.end - c.span.begin);
		}
	}
	r_text = text.strip_edges().xml_unescape();
	return true;
}

String HtmlUIEditor::element_label() const {
	return selected_node >= 0 ? _node_label(selected_node) : String();
}

PackedStringArray HtmlUIEditor::element_attribute_names() const {
	PackedStringArray names;
	if (selected_node >= 0) {
		const HtmlSourceNode &n = tree.get(selected_node);
		for (int i = 0; i < n.attributes.size(); i++) {
			names.push_back(n.attributes[i].name);
		}
	}
	return names;
}

// A component's script is read for the variables it exports, never run: the same list the page's attributes set when the game runs.
Vector<ComponentExport> HtmlUIEditor::element_component_exports() const {
	Vector<ComponentExport> exports;
	if (selected_node >= 0) {
		const Ref<Script> script = ComponentRegistry::load_script(StringName(tree.get(selected_node).tag));
		ComponentProps::collect(script, exports, true);
	}
	return exports;
}

String HtmlUIEditor::element_attribute(const String &p_name) const {
	if (selected_node < 0) {
		return String();
	}
	const HtmlSourceNode::Attr *a = tree.get(selected_node).find_attribute(p_name);
	return a ? a->value : String();
}

String HtmlUIEditor::element_style_inline(const String &p_property, bool &r_set) const {
	r_set = false;
	const HtmlSourceNode::Attr *style = selected_node >= 0 ? tree.get(selected_node).find_attribute("style") : nullptr;
	if (!style) {
		return String();
	}
	Vector<CssDeclaration> decls;
	CssSourceScanner::scan_declaration_list(style->value, decls);
	const String want = p_property.begins_with("--") ? p_property : p_property.to_lower();
	for (int i = decls.size() - 1; i >= 0; i--) {
		if (String(decls[i].name) == want) {
			r_set = true;
			const String value = style->value.substr(decls[i].value_span.begin, decls[i].value_span.end - decls[i].value_span.begin).strip_edges();
			return decls[i].important ? value + " !important" : value;
		}
	}
	return String();
}

Dictionary HtmlUIEditor::element_computed_styles() const {
	if (selected_node < 0 || !view) {
		return Dictionary();
	}
	const Variant el = _element_for_node(selected_node);
	if (el.get_type() != Variant::OBJECT) {
		return Dictionary();
	}
	return Ref<HtmlElement>(el)->get_computed_styles();
}

void HtmlUIEditor::element_set_attribute(const String &p_name, const String &p_value, const String &p_action) {
	if (selected_node < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::set_attribute(source, tree, selected_node, p_name, p_value, &err);
	_apply_html_edits(p_action, edits, err);
}

void HtmlUIEditor::element_remove_attribute(const String &p_name, const String &p_action) {
	if (selected_node < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::remove_attribute(source, tree, selected_node, p_name, &err);
	_apply_html_edits(p_action, edits, err);
}

void HtmlUIEditor::element_set_text(const String &p_text, const String &p_action) {
	if (selected_node < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::set_element_text(source, tree, selected_node, p_text, &err);
	_apply_html_edits(p_action, edits, err);
}

// The style attribute of the element, by the same patch the Styles pane makes for a declaration of an inline rule.
void HtmlUIEditor::element_set_style(const String &p_property, const String &p_value, const String &p_action) {
	if (selected_node < 0) {
		return;
	}
	bool has = false;
	(void)element_style_inline(p_property, has);
	if (p_value.is_empty() && !has) {
		return;
	}
	const HtmlSourceNode &n = tree.get(selected_node);
	if (!n.start_tag_span.is_valid()) {
		_show_status(TTR("Where the element starts in the file is not known."), true);
		return;
	}
	StyleSource src;
	src.kind = StyleSource::SOURCE_ATTRIBUTE;
	src.file = path;
	src.element_offset = n.start_tag_span.begin;
	StyleTarget target;
	target.where = StyleTarget::WHERE_INLINE;
	target.property = p_property;
	StyleOp op;
	if (p_value.is_empty()) {
		op = StyleOp::remove();
	} else if (has) {
		op = StyleOp::set_value(p_value);
	} else {
		op = StyleOp::add(p_property, p_value);
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(path, source);
	const StylePatchResult r = StylePatch::compute(src, target, op, text);
	if (!r.error.is_empty()) {
		_show_status(r.error, true);
		return;
	}
	if (!r.changed) {
		return;
	}
	_commit_file_text(p_action, r.file, r.old_text, r.new_text);
	_show_status(p_action);
}

void HtmlUIEditor::_refresh_element_inspector() {
	if (!element_properties) {
		return;
	}
	element_properties->refresh();
	// The name above the rows follows the id and classes the element has now.
	const String label = element_label();
	if (label != inspector_label) {
		inspector_label = label;
		if (InspectorDock::get_singleton() && InspectorDock::get_inspector_singleton()->get_edited_object() == element_properties) {
			InspectorDock::get_singleton()->update(element_properties);
		}
	}
}

// Selecting an element shows it in the Inspector, as selecting a node does. Only when the Inspector shows something else: the rows keep
// their place and what the user has open while they edit.
void HtmlUIEditor::_show_element_in_inspector(bool p_focus_dock) {
	if (selected_node < 0 || !element_properties || !EditorNode::get_singleton() || !EditorInterface::get_singleton() || !InspectorDock::get_singleton()) {
		return;
	}
	if (InspectorDock::get_inspector_singleton()->get_edited_object() != element_properties) {
		EditorInterface::get_singleton()->inspect_object(element_properties, String(), true);
	}
	if (p_focus_dock) {
		InspectorDock::get_singleton()->make_visible();
	}
}

#endif // TOOLS_ENABLED
