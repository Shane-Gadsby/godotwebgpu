/**************************************************************************/
/*  html_ui_live_preview.cpp                                              */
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

// The UI screen's live preview and picking (task 279, DESIGN.md "Live preview and picking"): the page follows the text as it is
// typed, a click in the page shows its element and rule in the code, and the code's caret shows its element or the elements of its
// rule in the page. Everything is read from the code editor's own LangDocument, which the language service made on a worker
// thread: the preview never analyses the text again.

#include "cdp/html_ui_cdp.h"
#include "editor_html_language.h"
#include "html_code_editor.h"
#include "html_preview_map.h"
#include "html_ui_editor_plugin.h"
#include "html_ui_elements_dock.h"
#include "html_ui_styles_pane.h"
#include "style_files.h"
#include "text_merge.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/main/timer.h"

using HtmlUI::LangDocument;
using HtmlUI::PreviewLayout;
using HtmlUI::PreviewMap;
using HtmlUI::PreviewPoint;
using HtmlUI::PreviewRule;
using HtmlUI::PreviewRuleHit;

// The page shown for a style sheet, remembered for the session.
static HashMap<String, String> remembered_pages;

// ---- Following the text ----

void HtmlUIEditor::_code_text_changed() {
	if (updating_ui) {
		return;
	}
	code_dirty = true;
	_update_unsaved_marker();
	_clear_rule_tint(); // The line would drift from its rule as lines are typed.
	source_timer->start();
}

void HtmlUIEditor::_update_unsaved_marker() {
	if (unsaved_label) {
		unsaved_label->set_visible(code_dirty);
	}
}

void HtmlUIEditor::_code_document_changed() {
	if (updating_ui || code_path.is_empty() || !html_code_editor->is_document_current()) {
		return;
	}
	const Ref<LangDocument> doc = html_code_editor->get_document();
	if (doc.is_null() || doc->get_text() == code_text) {
		caret_timer->start();
		return;
	}
	code_text = doc->get_text();
	if (code_role == CODE_PAGE) {
		if (doc->get_file_kind() == HtmlUI::FILE_HTML) {
			_adopt_page_text(code_text, doc->get_tree());
		} else {
			source = code_text;
			_rescan();
		}
	}
	preview_pending = true;
	_schedule_preview();
	caret_timer->start();
}

// The page is the text the code editor analysed: its tree is the document's, not another scan.
void HtmlUIEditor::_adopt_page_text(const String &p_text, const HtmlUI::HtmlSourceTree &p_tree) {
	Vector<int> before;
	tree.get_elements(before);
	const int ordinal = before.find(selected_node);
	source = p_text;
	tree = p_tree;
	Vector<int> after;
	tree.get_elements(after);
	selected_node = ordinal >= 0 && before.size() == after.size() ? after[ordinal] : -1;
}

void HtmlUIEditor::_schedule_preview() {
	// What typing costs is what a reload costs: a page that takes 200 ms to load waits 300 ms after the last key.
	preview_timer->start(CLAMP(reload_ms * 1.5 / 1000.0, 0.08, 1.2));
}

void HtmlUIEditor::_preview_timeout() {
	if (!preview_pending) {
		return;
	}
	preview_pending = false;
	if (code_role == CODE_STYLESHEET && !code_path.is_empty()) {
		// The page reads the sheet from its file.
		if (code_edit->get_text() != (synced_text.has(code_path) ? synced_text[code_path] : String())) {
			code_dirty = true;
			_save_timeout();
		}
	}
	_reload_preview();
	_refresh_dom_tree();
	_fill_files();
	_refresh_selection_panels();
	_sync_from_caret();
}

void HtmlUIEditor::_save_timeout() {
	if (!code_dirty || code_path.is_empty() || !external_file.is_empty()) {
		return; // Nothing typed, or the user is yet to say which of two texts of the file to keep.
	}
	String text = code_edit->get_text();
	// The file may have changed since it was read: what is typed is merged with that, not written over it.
	const String external = _read_text(code_path);
	const String known = synced_text.has(code_path) ? synced_text[code_path] : external;
	if (external != known && external != text) {
		String merged;
		if (!HtmlUI::TextMerge::merge3(known, text, external, merged)) {
			_ask_external_clash(code_path, external);
			return;
		}
		text = merged;
		_set_code_text(text);
	}
	code_dirty = false;
	_update_unsaved_marker();
	_write_keeping_focus(code_path, text);
	stats.writes++;
}

// Writing a file the script editor has open makes it reload and take the keyboard: the one typing here keeps it.
void HtmlUIEditor::_write_keeping_focus(const String &p_file, const String &p_text) {
	const bool had_focus = code_edit->has_focus();
	_write_file(p_file, p_text);
	if (had_focus) {
		code_edit->grab_focus();
		callable_mp((Control *)code_edit, &Control::grab_focus).call_deferred(false);
	}
}

void HtmlUIEditor::_set_code_text(const String &p_text) {
	code_text = p_text;
	if (code_edit->get_text() == p_text) {
		return;
	}
	updating_ui = true;
	const int line = code_edit->get_caret_line();
	const int column = code_edit->get_caret_column();
	const double scroll = code_edit->get_v_scroll();
	code_edit->set_text(p_text);
	code_edit->set_caret_line(MIN(line, code_edit->get_line_count() - 1), false);
	code_edit->set_caret_column(column, false);
	code_edit->set_v_scroll(scroll);
	updating_ui = false;
}

// The selection in the middle of the Source view, and the lines' beginnings in sight: centring on the caret would scroll sideways to
// the end of a long start tag and leave the left of the file out.
void HtmlUIEditor::_show_in_code() {
	code_edit->set_line_as_center_visible(code_edit->get_selection_from_line());
	code_edit->set_h_scroll(0);
	if (code_edit->get_caret_column() > 40) {
		code_edit->adjust_viewport_to_caret();
	}
}

// ---- The caret shows its place in the page ----

void HtmlUIEditor::_caret_moved() {
	if (updating_ui) {
		return;
	}
	caret_timer->start();
}

void HtmlUIEditor::_sync_from_caret() {
	if (!view || code_path.is_empty() || preview_pending || !html_code_editor->is_document_current() || code_edit->get_caret_count() != 1) {
		return;
	}
	const Ref<LangDocument> doc = html_code_editor->get_document();
	if (doc.is_null()) {
		return;
	}
	// A selection (the start tag a click selected) is where its first character is.
	const int offset = code_edit->has_selection() ? doc->get_lines().offset_at(code_edit->get_selection_from_line(), code_edit->get_selection_from_column(), doc->get_text()) : doc->get_lines().offset_at(code_edit->get_caret_line(), code_edit->get_caret_column(), doc->get_text());
	const PreviewPoint point = PreviewMap::at_offset(**doc, offset);
	if (point.kind == PreviewPoint::RULE) {
		_show_matches(point.rule);
		return;
	}
	overlay->clear_matches();
	if (code_role == CODE_PAGE && point.kind == PreviewPoint::ELEMENT && point.node != selected_node && tree.is_valid_node(point.node)) {
		_clear_rule_tint();
		_select_node(point.node, true, false);
	}
}

void HtmlUIEditor::_show_matches(const PreviewRule &p_rule) {
	overlay->clear_matches();
	if (!view || !p_rule.valid || p_rule.query.is_empty()) {
		return;
	}
	// A selector the engine cannot parse would print an error each time the caret moves through it.
	HtmlUI::SelectorList parsed;
	if (!HtmlUI::css_parse_selector_list(p_rule.query, parsed)) {
		_show_status(vformat(TTR("%s: the engine cannot match this selector."), p_rule.own_selector));
		return;
	}
	const Array found = view->call("query_selector_all", p_rule.query);
	Vector<Rect2> rects;
	for (int i = 0; i < found.size() && i < 400; i++) {
		Object *el = found[i];
		if (!el) {
			continue;
		}
		const Variant rect = el->call("get_bounding_rect");
		if (rect.get_type() == Variant::RECT2 && Rect2(rect).size.x > 0 && Rect2(rect).size.y > 0) {
			rects.push_back(rect);
		}
	}
	overlay->set_matches(rects, vformat(TTR("%s: %d"), p_rule.own_selector, found.size()));
	_show_status(found.is_empty() ? vformat(TTR("%s matches nothing on this page."), p_rule.own_selector) : vformat(TTR("%s matches %d elements."), p_rule.own_selector, found.size()));
}

// ---- A click shows its rule ----

void HtmlUIEditor::_clear_rule_tint() {
	if (tinted_line >= 0 && tinted_line < code_edit->get_line_count()) {
		code_edit->set_line_background_color(tinted_line, Color(0, 0, 0, 0));
	}
	tinted_line = -1;
}

// The rule that styles the selected element, in the code: the line of its selector is tinted when it is in this file's text, the
// Styles pane opens the file when it is in another, and a style sheet in the Source view has the rule selected.
void HtmlUIEditor::_reveal_rule() {
	if (selected_node < 0 || matched_entries.is_empty() || !html_code_editor->is_document_current()) {
		return;
	}
	const PreviewRuleHit hit = PreviewMap::pick_rule(matched_entries);
	if (!hit.found) {
		return;
	}
	const Ref<LangDocument> doc = html_code_editor->get_document();
	if (doc.is_null()) {
		return;
	}
	if (code_role == CODE_PAGE) {
		if (hit.kind == "style") {
			const PreviewRule rule = PreviewMap::find_rule(**doc, hit.selector, hit.line - 1);
			if (rule.valid) {
				tinted_line = doc->get_lines().position_at(rule.selector_range.begin).line;
				code_edit->set_line_background_color(tinted_line, Color(1.0, 0.62, 0.15, 0.22));
				_show_status(vformat(TTR("<%s> at %s:%d, styled by %s on line %d."), tree.get(selected_node).tag, path.get_file(), code_edit->get_caret_line() + 1, hit.selector, tinted_line + 1));
			}
		} else if (hit.kind == "link" && !hit.file.is_empty()) {
			_source_requested(hit.file, hit.line);
			_show_status(vformat(TTR("<%s> is styled by %s in %s:%d (shown in the Styles pane)."), tree.get(selected_node).tag, hit.selector, hit.file.get_file(), hit.line));
		}
		return;
	}
	if (hit.kind == "link" && hit.file == code_path) {
		const PreviewRule rule = PreviewMap::find_rule(**doc, hit.selector, hit.line - 1);
		if (rule.valid) {
			const HtmlUI::LineIndex &lines = doc->get_lines();
			const HtmlUI::LangPosition a = lines.position_at(rule.selector_range.begin);
			const HtmlUI::LangPosition b = lines.position_at(rule.selector_range.end);
			updating_ui = true;
			code_edit->select(a.line, a.column, b.line, b.column);
			_show_in_code();
			updating_ui = false;
			_show_status(vformat(TTR("<%s> is styled by %s at %s:%d."), tree.get(selected_node).tag, hit.selector, code_path.get_file(), a.line + 1));
			caret_timer->start();
			return;
		}
	}
	_show_status(vformat(TTR("No rule of %s styles <%s>."), code_path.get_file(), tree.get(selected_node).tag));
}

// ---- Layout ----

void HtmlUIEditor::_beside_toggled(bool p_on) {
	prefer_beside = p_on;
	_update_layout();
}

// The preview keeps a usable size with the Styles pane open: the source goes under it, then the element list goes, before
// the preview shrinks below PreviewLayout::MIN_PREVIEW.
// The minimum sizes written here stay small and below what the layout needs (the proportions are the stretch ratios and the
// panel's splitter): a minimum equal to the need would keep a window from ever getting smaller than the width it was last given,
// and this would never run again to take the layout back (the screen grew wider than its window and stayed so).
void HtmlUIEditor::_update_layout() {
	if (!main_split || !centre) {
		return;
	}
	const float width = main_split->get_size().x / EDSCALE;
	if (width <= 0) {
		return;
	}
	const float min_source = get_source_min_width() / EDSCALE;
	// The element tree is a dock beside Scene now (html_ui_elements_dock.h): the screen no longer counts room for it.
	const PreviewLayout layout = PreviewLayout::compute(width, prefer_beside, source_toggle->is_pressed(), true, false, min_source, panels_width_pref);
	layout_beside = layout.source_beside;
	layout_panels_beside = layout.panels_beside;
	if (panels_split->is_vertical() == layout_panels_beside) {
		panels_split->set_vertical(!layout_panels_beside);
		panels_split->set_split_offset(0);
	}
	tabs->set_custom_minimum_size(Size2(layout_panels_beside ? PreviewLayout::MIN_PANELS_NARROW : 0, layout_panels_beside ? 0 : 140) * EDSCALE);
	if (layout_panels_beside) {
		// The panel is as wide as the layout says (the user's width, or the narrow one when the window is short of room). Its splitter lies
		// after every child that expands, so its offset counts from the right edge: the panel is as wide as the offset is negative.
		panels_split->set_split_offset(-(int)Math::round(layout.panels_width * EDSCALE));
	}
	preview_scroll->set_custom_minimum_size(Size2(PreviewLayout::MIN_PREVIEW, 160) * EDSCALE);
	code_edit->set_custom_minimum_size(Size2(160, 100) * EDSCALE);
	// What the layout counted on, as shares: the source its columns beside the preview (or a third of the two when there is room), the
	// preview the rest; under the preview they share the height as they always did.
	if (layout_beside) {
		const float both = layout.preview_width + layout.source_width;
		const float source_share = MAX(layout.source_width, both / 2.7f);
		preview_scroll->set_stretch_ratio(MAX(both - source_share, 1.0f));
		code_edit->set_stretch_ratio(MAX(source_share, 1.0f));
	} else {
		preview_scroll->set_stretch_ratio(1.7);
		code_edit->set_stretch_ratio(1.0);
	}
	code_edit->set_visible(source_toggle->is_pressed());
	if (centre->is_vertical() == layout_beside) {
		centre->set_vertical(!layout_beside);
	}
}

// The right panel was dragged: its width is the user's from now on, and the project's. The layout is worked out again when the
// button comes up, never under the pointer.
void HtmlUIEditor::_panels_drag_ended() {
	if (!layout_panels_beside) {
		return;
	}
	const float width = -panels_split->get_split_offset() / (float)EDSCALE;
	panels_width_pref = CLAMP(Math::round(width), PreviewLayout::MIN_PANELS_NARROW, PreviewLayout::MAX_PANELS);
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata("html_ui", "panels_width", panels_width_pref);
	}
	_update_layout();
}

// Every page of the right panel sits in a scroll container, so what a page needs (a wide rule in the Styles pane, a table) scrolls
// there and never widens the panel, the screen or the editor.
void HtmlUIEditor::_wrap_tab_pages() {
	Vector<Control *> pages;
	for (int i = 0; i < tabs->get_child_count(false); i++) {
		Control *page = Object::cast_to<Control>(tabs->get_child(i, false));
		if (page) {
			pages.push_back(page);
		}
	}
	for (Control *page : pages) {
		const int index = page->get_index(false);
		const StringName name = page->get_name();
		tabs->remove_child(page);
		ScrollContainer *scroll = memnew(ScrollContainer);
		scroll->set_name(name);
		scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO);
		scroll->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_AUTO);
		tabs->add_child(scroll);
		tabs->move_child(scroll, index);
		page->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		page->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		scroll->add_child(page);
		page->show(); // The tab container hid the page when it was not the current tab; the container around it is what it hides now.
	}
	tabs->set_current_tab(0);
}

void HtmlUIEditor::show_tab_of(Control *p_pane) {
	Node *node = p_pane;
	while (node && node->get_parent() != tabs) {
		node = node->get_parent();
	}
	Control *page = Object::cast_to<Control>(node);
	if (page) {
		tabs->set_current_tab(tabs->get_tab_idx_from_control(page));
	}
}

// The least width the Source view is given beside the preview: SOURCE_COLUMNS characters of its font, its gutters and a scroll bar.
float HtmlUIEditor::get_source_min_width() const {
	const Ref<Font> font = code_edit->get_theme_font(SNAME("font"));
	const int font_size = code_edit->get_theme_font_size(SNAME("font_size"));
	const float character = font.is_valid() ? font->get_char_size('0', font_size).x : 8.0f * EDSCALE;
	return SOURCE_COLUMNS * character + code_edit->get_total_gutter_width() + 16 * EDSCALE;
}

// ---- Which page a style sheet is shown on ----

Vector<Ref<LangDocument>> HtmlUIEditor::_project_documents() const {
	Vector<Ref<LangDocument>> out;
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	if (!language) {
		return out;
	}
	const Ref<HtmlUI::ProjectIndexSnapshot> snapshot = language->get_snapshot();
	for (const String &p : snapshot->get_paths()) {
		const Ref<LangDocument> doc = snapshot->get_document(p);
		if (doc.is_valid() && doc->get_file_kind() == HtmlUI::FILE_HTML) {
			out.push_back(doc);
		}
	}
	return out;
}

void HtmlUIEditor::test_set_page_candidates(const Vector<String> &p_paths) {
	page_candidates_override = p_paths;
	page_candidates_overridden = true;
}

void HtmlUIEditor::_fill_pages() {
	page_paths.clear();
	page_option->clear();
	path = String();
	source = String();
	if (code_role != CODE_STYLESHEET || code_path.is_empty()) {
		return;
	}
	Vector<String> using_it;
	Vector<String> others;
	if (page_candidates_overridden) {
		using_it = page_candidates_override;
	} else {
		const Vector<Ref<LangDocument>> docs = _project_documents();
		using_it = inline_css_path.is_empty() ? PreviewMap::pages_using_stylesheet(docs, code_path) : _inline_sheet_users();
		for (const Ref<LangDocument> &d : docs) {
			// A made-up path (an inline document's) is in the index while its editor is open, but is no page to show a sheet on.
			if (!using_it.has(d->get_path()) && (inline_files.has(d->get_path()) || FileAccess::exists(d->get_path()))) {
				others.push_back(d->get_path());
			}
		}
		others.sort();
	}
	for (const String &p : using_it) {
		page_option->add_item(p.trim_prefix("res://"));
		page_paths.push_back(p);
	}
	if (!others.is_empty()) {
		page_option->add_separator(using_it.is_empty() ? TTR("Pages that do not link it") : TTR("Other pages"));
		page_paths.push_back(String());
		for (const String &p : others) {
			page_option->add_item(p.trim_prefix("res://"));
			page_paths.push_back(p);
		}
	}
	if (page_paths.is_empty()) {
		page_option->add_item(TTR("(no page)"));
		page_option->set_item_disabled(0, true);
		_show_status(TTR("No page of the project links this style sheet. Link it from a page to see it here."), true);
		return;
	}
	int pick = -1;
	const String *remembered = remembered_pages.getptr(code_path);
	for (int i = 0; i < page_paths.size() && pick < 0; i++) {
		if (remembered && !page_paths[i].is_empty() && page_paths[i] == *remembered) {
			pick = i;
		}
	}
	for (int i = 0; i < page_paths.size() && pick < 0; i++) {
		if (!page_paths[i].is_empty()) {
			pick = i;
		}
	}
	page_option->select(pick);
	path = page_paths[pick];
	source = _read_text(path);
}

void HtmlUIEditor::_load_page(const String &p_page_path) {
	path = p_page_path;
	source = _read_text(path);
	selected_node = -1;
	_clear_rule_tint();
	overlay->clear_matches();
	file_label->set_text(vformat(TTR("%s on %s"), code_path, path));
	_rescan();
	loaded_path = String();
	_refresh_all();
	_sync_from_caret();
}

void HtmlUIEditor::_page_selected(int p_index) {
	if (p_index < 0 || p_index >= page_paths.size() || page_paths[p_index].is_empty()) {
		return;
	}
	remembered_pages[code_path] = page_paths[p_index];
	_load_page(page_paths[p_index]);
}

// ---- Which file of a page the source holds ----

void HtmlUIEditor::_fill_files() {
	Vector<String> files;
	if (document.is_valid() && !document->is_class("CssStyleSheet") && !path.is_empty()) {
		files.push_back(path);
		Vector<int> elements;
		tree.get_elements(elements);
		for (int n : elements) {
			const HtmlUI::HtmlSourceNode &node = tree.get(n);
			const HtmlUI::HtmlSourceNode::Attr *rel = node.find_attribute("rel");
			const HtmlUI::HtmlSourceNode::Attr *href = node.find_attribute("href");
			if (node.tag != "link" || !rel || !href || !rel->value.to_lower().contains("stylesheet") || href->value.begins_with("http") || href->value.begins_with("data:")) {
				continue;
			}
			const String file = PreviewMap::resolve_path(path, href->value);
			if (!files.has(file) && FileAccess::exists(file)) {
				files.push_back(file);
			}
		}
	}
	bool same = files.size() == file_paths.size() && file_option->get_item_count() == files.size();
	for (int i = 0; same && i < files.size(); i++) {
		same = files[i] == file_paths[i];
	}
	if (same) {
		return;
	}
	file_paths = files;
	file_option->clear();
	for (const String &f : files) {
		file_option->add_item(f == path ? vformat(TTR("%s (page)"), f.get_file()) : f.get_file());
	}
	file_option->set_visible(files.size() > 1);
	const int at = file_paths.find(code_path);
	if (!files.is_empty()) {
		file_option->select(at >= 0 ? at : 0);
	}
}

void HtmlUIEditor::_file_selected(int p_index) {
	if (p_index >= 0 && p_index < file_paths.size()) {
		_open_code_file(file_paths[p_index]);
	}
}

// The Source view shows another file of the page: the page itself, or a style sheet it links. The preview stays on the page.
void HtmlUIEditor::_open_code_file(const String &p_file) {
	if (p_file.is_empty() || p_file == code_path || path.is_empty()) {
		return;
	}
	if (_clash_blocks_leaving()) {
		file_option->select(MAX(0, file_paths.find(code_path)));
		return;
	}
	_save_timeout(); // What was typed into the file being left.
	if (preview_pending) {
		_preview_timeout();
	}
	code_path = p_file;
	code_role = p_file == path ? CODE_PAGE : CODE_STYLESHEET;
	code_text = p_file == path ? source : _read_text(p_file);
	synced_text[p_file] = _read_text(p_file);
	code_dirty = false;
	_update_unsaved_marker();
	_clear_rule_tint();
	overlay->clear_matches();
	updating_ui = true;
	html_code_editor->set_path(code_path);
	code_edit->set_text(code_text);
	updating_ui = false;
	const int at = file_paths.find(code_path);
	if (at >= 0) {
		file_option->select(at);
	}
	_sync_from_caret();
}

// ---- For the tests ----

static Array _pair(const Size2 &p_size) {
	Array a;
	a.push_back(p_size.x);
	a.push_back(p_size.y);
	return a;
}

static Array _rgba(const Color &p_color) {
	Array a;
	a.push_back(p_color.r);
	a.push_back(p_color.g);
	a.push_back(p_color.b);
	a.push_back(p_color.a);
	return a;
}

Dictionary HtmlUIEditor::get_preview_state() const {
	Dictionary d;
	d["role"] = code_role == CODE_PAGE ? "page" : "stylesheet";
	d["code_path"] = code_path;
	d["files"] = file_paths;
	d["page_path"] = path;
	d["selected_node"] = selected_node;
	d["selected_tag"] = tree.is_valid_node(selected_node) ? tree.get(selected_node).tag : String();
	const HtmlUI::HtmlSourceNode::Attr *id = tree.is_valid_node(selected_node) ? tree.get(selected_node).find_attribute("id") : nullptr;
	d["selected_id"] = id ? id->value : String();
	d["caret_line"] = code_edit->get_caret_line();
	d["caret_column"] = code_edit->get_caret_column();
	d["selected_text"] = code_edit->get_selected_text();
	d["code_has_focus"] = code_edit->has_focus();
	d["code_text"] = code_edit->get_text();
	d["tinted_line"] = tinted_line;
	Array rects;
	for (const Rect2 &r : overlay->get_matches()) {
		rects.push_back(r);
	}
	d["match_rects"] = rects;
	d["match_count"] = rects.size();
	d["source_beside"] = layout_beside;
	d["dom_shown"] = is_dom_shown();
	d["panels_beside"] = layout_panels_beside;
	d["preview_rect"] = preview_scroll->get_global_rect();
	d["screen_rect"] = main_split->get_global_rect();
	d["source_min_width"] = get_source_min_width();
	d["source_h_overflow"] = code_edit->get_h_scroll_bar()->get_max() > code_edit->get_h_scroll_bar()->get_page() + 1;
	d["source_h_scroll"] = code_edit->get_h_scroll();
	d["source_rect"] = code_edit->is_visible_in_tree() ? code_edit->get_global_rect() : Rect2();
	d["panels_rect"] = tabs->get_global_rect();
	d["dom_rect"] = elements_dock && elements_dock->is_visible_in_tree() ? elements_dock->get_global_rect() : Rect2();
	d["reloads"] = stats.reloads;
	d["scans"] = stats.scans;
	d["writes"] = stats.writes;
	d["last_reload_ms"] = stats.last_reload_ms;
	d["preview_pending"] = preview_pending;
	d["document_current"] = html_code_editor->is_document_current();
	d["status"] = status_label->get_text();
	d["picking"] = pick_active;
	d["has_hover"] = overlay->has_hover_box();
	d["hover_label"] = overlay->get_hover_label();
	d["devtools"] = cdp->get_state();
	// What the preview pretends, for the tests: the size, the preferences and the toolbar's boxes (the layout overlays are get_layout_state()).
	Dictionary emulation;
	// Numbers in arrays: the tests read this as JSON, which writes a Vector2 as text.
	emulation["view_size"] = _pair(view ? view->get_size() : Size2());
	emulation["stage_size"] = _pair(stage->get_size());
	emulation["spin_size"] = _pair(Size2(width_spin->get_value(), height_spin->get_value()));
	emulation["spin_editable"] = width_spin->is_editable() && height_spin->is_editable();
	emulation["device_disabled"] = device_option->is_disabled();
	emulation["device_selected"] = device_option->get_selected();
	emulation["size_emulated"] = size_emulated;
	if (view) {
		emulation["color_scheme"] = view->call("get_color_scheme");
		emulation["reduced_motion"] = view->call("get_reduced_motion");
		emulation["contrast"] = view->call("get_contrast");
		emulation["forced_colors"] = view->call("get_forced_colors");
		emulation["color_vision"] = view->call("get_color_vision");
		emulation["raster_scale"] = view->call("get_raster_scale");
	}
	d["emulation"] = emulation;
	d["hover_info"] = overlay->get_hover_style().show_info;
	Array hover_colors;
	for (int i = 0; i < 4; i++) {
		hover_colors.push_back(overlay->get_hover_style().has_colors[i] ? Variant(_rgba(overlay->get_hover_style().colors[i])) : Variant());
	}
	d["hover_colors"] = hover_colors;
	return d;
}
