/**************************************************************************/
/*  html_ui_editor_component.cpp                                          */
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

// The UI screen's "Extract Component" (task 649): the selected element becomes a component, the way a branch of nodes becomes a scene.
// The text work is component_extract.h; this is the screen's side: the question, the files, the one undo step.

#include "../view/html_component.h"
#include "../view/html_view.h"
#include "component_extract.h"
#include "design_tokens.h"
#include "html_ui_editor_plugin.h"
#include "html_ui_tokens_pane.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"

using namespace HtmlUI;

namespace {

String components_folder() {
	String folder = "res://components/";
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/components/folder")) {
		folder = ProjectSettings::get_singleton()->get_setting("html_ui/components/folder");
	}
	if (folder.is_empty()) {
		folder = "res://components/";
	}
	return folder.ends_with("/") ? folder : folder + "/";
}

} // namespace

void HtmlUIEditor::create_files(const Dictionary &p_files) {
	for (const KeyValue<Variant, Variant> &kv : p_files) {
		const String file = kv.key;
		DirAccess::make_dir_recursive_absolute(file.get_base_dir());
		Ref<FileAccess> f = FileAccess::open(file, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_string(kv.value);
		}
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(file);
		}
	}
	HtmlView::rescan_components(); // The new tag is a component from now on.
}

void HtmlUIEditor::delete_files(const PackedStringArray &p_paths) {
	for (const String &file : p_paths) {
		if (FileAccess::exists(file)) {
			DirAccess::remove_absolute(file);
		}
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->update_file(file);
		}
	}
	HtmlView::rescan_components();
}

// Whether a page other than this one links the sheet: the rules of a shared sheet are copied into a component, not taken from it.
static bool sheet_linked_elsewhere(const String &p_sheet, const String &p_page, const String &p_folder, int &r_budget) {
	Ref<DirAccess> dir = DirAccess::open(p_folder);
	if (dir.is_null()) {
		return false;
	}
	for (const String &sub : dir->get_directories()) {
		if (!sub.begins_with(".") && r_budget > 0 && sheet_linked_elsewhere(p_sheet, p_page, p_folder.path_join(sub), r_budget)) {
			return true;
		}
	}
	for (const String &f : dir->get_files()) {
		const String file = p_folder.path_join(f);
		if (!f.has_extension("html") || file == p_page || r_budget-- <= 0) {
			continue;
		}
		const String text = FileAccess::get_file_as_string(file);
		if (!text.contains(p_sheet.get_file())) {
			continue;
		}
		const HtmlSourceTree other = HtmlSourceTree::scan(text);
		Vector<int> elements;
		other.get_elements(elements);
		for (int e : elements) {
			const HtmlSourceNode &n = other.get(e);
			const HtmlSourceNode::Attr *href = n.find_attribute("href");
			if (n.tag == "link" && href && !href->value.contains("://") && (href->value.begins_with("res://") ? href->value : p_folder.path_join(href->value)).simplify_path() == p_sheet) {
				return true;
			}
		}
	}
	return false;
}

String HtmlUIEditor::get_extract_suggestion() const {
	return selected_node >= 0 ? ComponentExtract::suggest_tag(tree, selected_node) : String();
}

String HtmlUIEditor::_extract_problem(const String &p_tag) const {
	const String why = ComponentExtract::check_tag(p_tag);
	if (!why.is_empty()) {
		return TTR(why);
	}
	const String folder = components_folder();
	for (const char *ext : { ".html", ".css", ".gd" }) {
		const String file = folder.path_join(p_tag + ext);
		if (FileAccess::exists(file)) {
			return vformat(TTR("%s is already there. Choose another name."), file);
		}
	}
	if (HtmlView::get_registered_components().has(p_tag)) {
		return vformat(TTR("A component called %s is already registered."), p_tag);
	}
	return String();
}

Error HtmlUIEditor::extract_component(const String &p_tag) {
	if (selection.size() != 1 || selected_node < 0 || !tree.is_valid_node(selected_node)) {
		_show_status(TTR("Select one element to make a component of. To take several, wrap them in a box first."), true);
		return ERR_UNAVAILABLE;
	}
	const String problem = _extract_problem(p_tag);
	if (!problem.is_empty()) {
		_show_status(problem, true);
		return ERR_INVALID_PARAMETER;
	}
	// The sheets the page links, as the editor has them (an open unsaved buffer, else the file).
	Vector<ComponentSheet> sheets;
	HtmlView *hv = Object::cast_to<HtmlView>(view);
	if (hv) {
		const Array list = hv->get_sheet_list();
		for (int i = 0; i < list.size(); i++) {
			const Dictionary d = list[i];
			const String file = d.get("file", String());
			if (String(d.get("kind", String())) != "link" || !file.begins_with("res://") || file == path) {
				continue;
			}
			bool seen = false;
			for (const ComponentSheet &s : sheets) {
				seen = seen || s.file == file;
			}
			if (!seen && FileAccess::exists(file)) {
				String text;
				if (_current_text(file, text)) {
					ComponentSheet s;
					s.file = file;
					s.text = text;
					int budget = 3000;
					s.shared = sheet_linked_elsewhere(file, path, "res://", budget);
					sheets.push_back(s);
				}
			}
		}
	}
	const ComponentExtractResult r = ComponentExtract::make(source, tree, selected_node, p_tag, components_folder(), path, sheets);
	if (!r.error.is_empty()) {
		_show_status(r.error, true);
		return ERR_INVALID_DATA;
	}
	Dictionary now, old, files;
	now[path] = r.page_text;
	old[path] = source;
	for (const DesignerWrite &w : r.sheet_writes) {
		now[w.file] = w.new_text;
		old[w.file] = w.old_text;
		if (!change_originals.has(w.file)) {
			change_originals[w.file] = w.old_text;
		}
	}
	if (!change_originals.has(path)) {
		change_originals[path] = source;
	}
	files[r.html_file] = r.html_text;
	files[r.css_file] = r.css_text;
	files[r.script_file] = r.script_text;
	pending_select_offset = r.page_offset;
	_commit_step(TTR("Extract Component"), now, old, files);
	pending_select_offset = -1;
	String note = vformat(TTR("Made <%s> from the element: %s, %s and %s in %s."), p_tag, r.html_file.get_file(), r.css_file.get_file(), r.script_file.get_file(), components_folder());
	if (r.moved_rules > 0) {
		note += " " + vformat(TTR("%d rules went into the component's sheet (%d of them copied: other pages link the sheet they came from)."), r.moved_rules, r.copied_rules);
	}
	if (r.bindings > 0) {
		note += " " + vformat(TTR("%d bindings in it still read the page's model: give the component @export variables and pass them with bind:attr."), r.bindings);
	}
	_show_status(note);
	return OK;
}

void HtmlUIEditor::_cmd_extract_component() {
	if (selected_node < 0) {
		return;
	}
	if (selection.size() != 1) {
		_show_status(TTR("Select one element to make a component of. To take several, wrap them in a box first (Wrap in a Box)."), true);
		return;
	}
	if (!extract_dialog) {
		extract_dialog = memnew(ConfirmationDialog);
		extract_dialog->set_title(TTR("Extract Component"));
		extract_dialog->set_ok_button_text(TTR("Extract"));
		VBoxContainer *box = memnew(VBoxContainer);
		extract_dialog->add_child(box);
		Label *prompt = memnew(Label);
		prompt->set_text(TTR("Name of the component (lower case, with a hyphen):"));
		box->add_child(prompt);
		extract_name = memnew(LineEdit);
		extract_name->set_custom_minimum_size(Size2(320, 0) * EDSCALE);
		extract_name->connect("text_changed", callable_mp(this, &HtmlUIEditor::_extract_name_changed));
		extract_name->connect("text_submitted", callable_mp(this, &HtmlUIEditor::_extract_name_changed));
		box->add_child(extract_name);
		extract_info = memnew(Label);
		extract_info->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		extract_info->set_custom_minimum_size(Size2(320, 0) * EDSCALE);
		box->add_child(extract_info);
		extract_dialog->connect("confirmed", callable_mp(this, &HtmlUIEditor::_extract_confirmed));
		add_child(extract_dialog);
	}
	extract_name->set_text(ComponentExtract::suggest_tag(tree, selected_node));
	_extract_name_changed(extract_name->get_text());
	extract_dialog->popup_centered();
	extract_name->grab_focus();
	extract_name->select_all();
}

void HtmlUIEditor::_extract_name_changed(const String &p_text) {
	const String problem = _extract_problem(p_text);
	extract_info->set_text(problem.is_empty() ? vformat(TTR("Writes %s, %s and %s, and puts <%s></%s> where the element is."), p_text + ".html", p_text + ".css", p_text + ".gd", p_text, p_text) : problem);
	extract_dialog->get_ok_button()->set_disabled(!problem.is_empty());
}

void HtmlUIEditor::_extract_confirmed() {
	extract_component(extract_name->get_text().strip_edges());
}

// ---- The Tokens tab ----

void HtmlUIEditor::_refresh_tokens() {
	if (!tokens_pane) {
		return;
	}
	Vector<HtmlUITokensPane::Sheet> sheets;
	HtmlView *hv = Object::cast_to<HtmlView>(view);
	if (hv) {
		const Array list = hv->get_sheet_list();
		for (int i = 0; i < list.size(); i++) {
			const Dictionary d = list[i];
			const String file = d.get("file", String());
			if (String(d.get("kind", String())) != "link" || !file.begins_with("res://")) {
				continue;
			}
			bool seen = false;
			for (const HtmlUITokensPane::Sheet &s : sheets) {
				seen = seen || s.file == file;
			}
			String text;
			if (!seen && FileAccess::exists(file) && _current_text(file, text)) {
				HtmlUITokensPane::Sheet s;
				s.file = file;
				s.text = text;
				sheets.push_back(s);
			}
		}
	}
	tokens_pane->set_sheets(sheets);
}

void HtmlUIEditor::_token_edited(const String &p_file, const String &p_selector, const String &p_name, const String &p_value) {
	String text;
	if (!_current_text(p_file, text)) {
		_show_status(vformat(TTR("%s changed in the same place since the editor read it. Reload it and try again."), p_file.get_file()), true);
		return;
	}
	String error;
	const Vector<SourceEdit> edits = DesignTokens::set_value(text, p_selector, p_name, p_value, &error);
	if (!error.is_empty()) {
		_show_status(error, true);
		return;
	}
	const String after = SourceText::apply_edits(text, edits);
	if (after == text) {
		return;
	}
	Vector<DesignerWrite> writes;
	DesignerWrite w;
	w.file = p_file;
	w.old_text = text;
	w.new_text = after;
	writes.push_back(w);
	_commit_files_text(vformat(TTR("Set %s"), p_name), writes);
	_show_status(vformat(TTR("%s is %s in %s (%s)."), p_name, p_value, p_selector, p_file.get_file()));
}

#endif // TOOLS_ENABLED
