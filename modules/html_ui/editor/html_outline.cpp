/**************************************************************************/
/*  html_outline.cpp                                                      */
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

#include "html_outline.h"

#include "../language/lang_structure.h"
#include "html_code_editor.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/code_edit.h"

using namespace HtmlUI;

HtmlOutlineProvider::HtmlOutlineProvider() {
	set_name("HtmlOutlineProvider");
}

HtmlOutlineProvider *HtmlOutlineProvider::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlOutlineProvider *provider = Object::cast_to<HtmlOutlineProvider>(p_edit->get_child(i, true));
		if (provider) {
			return provider;
		}
	}
	return nullptr;
}

HtmlOutlineProvider *HtmlOutlineProvider::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	if (HtmlOutlineProvider *existing = get_for(p_edit)) {
		return existing;
	}
	HtmlOutlineProvider *provider = memnew(HtmlOutlineProvider);
	p_edit->add_child(provider, false, Node::INTERNAL_MODE_FRONT);
	provider->_attach(p_owner, p_edit);
	return provider;
}

void HtmlOutlineProvider::_attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	owner = p_owner;
	edit = p_edit;
	owner->connect(SNAME("document_changed"), callable_mp(this, &HtmlOutlineProvider::_document_changed));
	edit->connect(SNAME("caret_changed"), callable_mp(this, &HtmlOutlineProvider::_caret_changed));
	if (owner->get_document().is_valid()) {
		_document_changed();
	}
}

StringName HtmlOutlineProvider::get_icon_name(LangOutlineKind p_kind) {
	switch (p_kind) {
		case OUTLINE_ELEMENT:
			return SNAME("Control");
		case OUTLINE_COMPONENT:
			return SNAME("PackedScene");
		case OUTLINE_STYLE_RULE:
			return SNAME("StyleBoxFlat");
		case OUTLINE_AT_RULE:
			return SNAME("Object");
		case OUTLINE_KEYFRAMES:
			return SNAME("Animation");
		case OUTLINE_FONT_FACE:
			return SNAME("Font");
		case OUTLINE_PROPERTY:
			return SNAME("MemberProperty");
		case OUTLINE_CUSTOM_PROPERTY:
			return SNAME("Variant");
		case OUTLINE_SCRIPT_FUNCTION:
			return SNAME("MemberMethod");
		case OUTLINE_SCRIPT_MEMBER:
			return SNAME("MemberProperty");
	}
	return StringName();
}

String HtmlOutlineProvider::get_kind_name(LangOutlineKind p_kind) {
	switch (p_kind) {
		case OUTLINE_ELEMENT:
			return TTR("Element");
		case OUTLINE_COMPONENT:
			return TTR("Component");
		case OUTLINE_STYLE_RULE:
			return TTR("Style rule");
		case OUTLINE_AT_RULE:
			return TTR("At-rule");
		case OUTLINE_KEYFRAMES:
			return TTR("Keyframes");
		case OUTLINE_FONT_FACE:
			return TTR("Font face");
		case OUTLINE_PROPERTY:
			return TTR("Registered property");
		case OUTLINE_CUSTOM_PROPERTY:
			return TTR("Custom property");
		case OUTLINE_SCRIPT_FUNCTION:
			return TTR("Function");
		case OUTLINE_SCRIPT_MEMBER:
			return TTR("Member");
	}
	return String();
}

bool HtmlOutlineProvider::is_outline_active() const {
	if (!owner) {
		return false;
	}
	const Ref<LangDocument> doc = owner->get_document();
	return doc.is_valid() && (doc->get_file_kind() == FILE_HTML || doc->get_file_kind() == FILE_CSS);
}

uint32_t HtmlOutlineProvider::get_outline_signature() const {
	const Ref<LangDocument> doc = owner ? owner->get_document() : Ref<LangDocument>();
	if (doc.is_null()) {
		return 0;
	}
	if (signature_document != doc->get_instance_id()) {
		signature = lang_outline_signature(doc->get_outline());
		signature_document = doc->get_instance_id();
	}
	return signature;
}

void HtmlOutlineProvider::get_outline_rows(const String &p_filter, Vector<Row> &r_rows) const {
	r_rows.clear();
	const Ref<LangDocument> doc = owner ? owner->get_document() : Ref<LangDocument>();
	if (doc.is_null()) {
		return;
	}
	const Vector<LangOutlineItem> &outline = doc->get_outline();
	const Vector<LangOutlineRow> rows = lang_outline_rows(outline, p_filter);
	r_rows.resize(rows.size());
	for (int i = 0; i < rows.size(); i++) {
		const LangOutlineItem &item = outline[rows[i].item];
		Row &row = r_rows.write[i];
		row.label = lang_crumb_text(item, 120);
		row.icon = get_icon_name(item.kind);
		row.depth = rows[i].depth;
		row.entry = rows[i].item;
		row.dimmed = !rows[i].matched;
		// A tooltip only where it says more than the row: a long name, a value.
		if (!item.detail.is_empty() || item.name.length() > 40) {
			row.tooltip = get_kind_name(item.kind) + ": " + lang_crumb_text(item, 400);
			if (!item.detail.is_empty()) {
				row.tooltip += "\n" + item.detail;
			}
		}
	}
}

void HtmlOutlineProvider::go_to_outline_entry(int p_entry) {
	if (!owner || !edit) {
		return;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc.is_null() || p_entry < 0 || p_entry >= doc->get_outline().size()) {
		return;
	}
	const LangOutlineItem &item = doc->get_outline()[p_entry];
	const LangRange where = item.selection.is_valid() ? item.selection : item.range;
	if (!where.is_valid()) {
		return;
	}
	const LangPosition position = doc->get_lines().position_at(where.begin);
	edit->remove_secondary_carets();
	edit->unfold_line(position.line);
	edit->set_caret_line(position.line, false);
	edit->set_caret_column(position.column, false);
	edit->center_viewport_to_caret();
	edit->grab_focus();
}

void HtmlOutlineProvider::_document_changed() {
	notify_outline(EVENT_CHANGED);
	_update_caret();
}

void HtmlOutlineProvider::_caret_changed() {
	_update_caret();
}

void HtmlOutlineProvider::_update_caret() {
	if (!owner || !edit || !owner->is_document_current()) {
		return; // A document one change behind would name the wrong entry; the next document_changed follows the caret.
	}
	const Ref<LangDocument> doc = owner->get_document();
	if (doc.is_null()) {
		return;
	}
	const int offset = doc->get_lines().offset_at(edit->get_caret_line(), edit->get_caret_column(), doc->get_text());
	const int entry = lang_outline_innermost(doc->get_outline(), offset, false);
	if (entry != caret_entry) {
		caret_entry = entry;
		notify_outline(EVENT_CARET);
	}
}
