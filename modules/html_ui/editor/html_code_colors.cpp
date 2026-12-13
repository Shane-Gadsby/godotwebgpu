/**************************************************************************/
/*  html_code_colors.cpp                                                  */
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

#include "html_code_colors.h"

#include "../theme/theme_stylesheet.h"
#include "editor_html_language.h"
#include "html_code_completion.h"
#include "html_code_editor.h"
#include "style_files.h"
#include "stylesheet_colors.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/popup.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/theme/theme_db.h"

using namespace HtmlUI;

HtmlCodeColors::HtmlCodeColors() {
}

int HtmlCodeColors::_get_color_count() const {
	return spans.size();
}

String HtmlCodeColors::_get_color_text(int p_span) const {
	ERR_FAIL_INDEX_V(p_span, spans.size(), String());
	return spans[p_span].text;
}

bool HtmlCodeColors::_open_picker_bind(int p_span) {
	return open_picker(p_span, get_swatch_rect(p_span));
}

void HtmlCodeColors::_bind_methods() {
	// For scripts that drive the editor (tests and the looks of the task): the swatches and the picker.
	ClassDB::bind_method(D_METHOD("get_color_count"), &HtmlCodeColors::_get_color_count);
	ClassDB::bind_method(D_METHOD("get_color_text", "index"), &HtmlCodeColors::_get_color_text);
	ClassDB::bind_method(D_METHOD("get_swatch_rect", "index"), &HtmlCodeColors::get_swatch_rect);
	ClassDB::bind_method(D_METHOD("get_gutter_swatch_rect", "line"), &HtmlCodeColors::get_gutter_swatch_rect);
	ClassDB::bind_method(D_METHOD("open_picker", "index"), &HtmlCodeColors::_open_picker_bind);
	ClassDB::bind_method(D_METHOD("is_picking"), &HtmlCodeColors::is_picking);
	ClassDB::bind_method(D_METHOD("close_picker"), &HtmlCodeColors::close_picker);
	ClassDB::bind_method(D_METHOD("get_picker"), &HtmlCodeColors::get_picker);
	ADD_SIGNAL(MethodInfo("colors_changed"));
}

void HtmlCodeColors::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_EXIT_TREE: {
			if (picking) {
				close_picker();
			}
		} break;
	}
}

HtmlCodeColors *HtmlCodeColors::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	if (HtmlCodeColors *existing = get_for(p_edit)) {
		return existing;
	}
	HtmlCodeColors *colors = memnew(HtmlCodeColors);
	p_edit->add_child(colors, false, Node::INTERNAL_MODE_FRONT);
	colors->_attach(p_owner, p_edit);
	return colors;
}

HtmlCodeColors *HtmlCodeColors::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlCodeColors *colors = Object::cast_to<HtmlCodeColors>(p_edit->get_child(i, true));
		if (colors) {
			return colors;
		}
	}
	return nullptr;
}

void HtmlCodeColors::_attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	owner = p_owner;
	edit = p_edit;
	owner->connect(SNAME("document_changed"), callable_mp(this, &HtmlCodeColors::_document_changed));
	edit->connect(SceneStringName(draw), callable_mp(this, &HtmlCodeColors::_draw_overlay));
	edit->connect(SceneStringName(gui_input), callable_mp(this, &HtmlCodeColors::_gui_input));
	edit->connect(SNAME("gutter_clicked"), callable_mp(this, &HtmlCodeColors::_gutter_clicked));
	if (EditorStylesheetColors *project = EditorStylesheetColors::get_singleton()) {
		project->connect(SNAME("changed"), callable_mp(this, &HtmlCodeColors::_project_variables_changed));
	}
	if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
		language->connect(SNAME("index_changed"), callable_mp(this, &HtmlCodeColors::_index_changed));
	}
	if (owner->get_document().is_valid()) {
		_rebuild();
	}
}

// ---- What the document has ----

void HtmlCodeColors::_document_changed() {
	// A page whose colours take a while to find (a few milliseconds on the main thread) is not searched again for each result of the
	// analysis while it is being typed in: the swatches follow a moment after the typing pauses, and until then they stay on the
	// text they were found in (_span_is_shown()).
	SceneTree *tree = SceneTree::get_singleton();
	if (rebuild_usec > 1500 && tree) {
		if (!rebuild_pending) {
			rebuild_pending = true;
			tree->create_timer(0.15)->connect("timeout", callable_mp(this, &HtmlCodeColors::_rebuild_later), CONNECT_ONE_SHOT);
		}
		return;
	}
	_rebuild();
}

void HtmlCodeColors::_rebuild_later() {
	rebuild_pending = false;
	_rebuild();
}

void HtmlCodeColors::_index_changed() {
	// The contrast of a page reads the style sheets it links: when one of them is analysed anew, the warnings are made again.
	if (linked_paths.is_empty() || !document.is_valid()) {
		return;
	}
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	const Ref<ProjectIndexSnapshot> snapshot = language ? language->get_snapshot() : Ref<ProjectIndexSnapshot>();
	if (snapshot.is_null()) {
		return;
	}
	for (int i = 0; i < linked_paths.size(); i++) {
		if (snapshot->get_document(linked_paths[i]) != linked_documents[i]) {
			_document_changed();
			return;
		}
	}
}

void HtmlCodeColors::_project_variables_changed() {
	project_generation++;
	_rebuild();
}

// The theme items a document names as var(--theme-<Type>-<item>), as a style sheet of the colours (HtmlView makes the same names as
// a UA level sheet; here only the colours matter, and the project's theme answers before the default one).
static String theme_variables_text(const String &p_text) {
	static const String prefix = "--theme-";
	HashSet<String> names;
	int pos = 0;
	while ((pos = p_text.find(prefix, pos)) >= 0) {
		int end = pos + prefix.length();
		while (end < p_text.length() && (is_ascii_alphanumeric_char(p_text[end]) || p_text[end] == '_' || p_text[end] == '-')) {
			end++;
		}
		if (end > pos + prefix.length()) {
			names.insert(p_text.substr(pos, end - pos));
		}
		pos = end;
	}
	if (names.is_empty() || !ThemeDB::get_singleton()) {
		return String();
	}
	Vector<String> sorted;
	for (const String &n : names) {
		sorted.push_back(n);
	}
	sorted.sort();
	const Ref<Theme> project_theme = ThemeDB::get_singleton()->get_project_theme();
	const Ref<Theme> default_theme = ThemeDB::get_singleton()->get_default_theme();
	String out = ":root {\n";
	for (const String &name : sorted) {
		const String rest = name.substr(prefix.length());
		const int dash = rest.find_char('-');
		if (dash <= 0 || dash + 1 >= rest.length()) {
			continue;
		}
		const StringName type = rest.substr(0, dash);
		const StringName item = rest.substr(dash + 1).replace("-", "_");
		Theme::DataType kind = Theme::DATA_TYPE_COLOR;
		if (ThemeStylesheet::get_item_kind(type, item, kind) && kind != Theme::DATA_TYPE_COLOR) {
			continue;
		}
		Color c;
		if (project_theme.is_valid() && project_theme->has_color(item, type)) {
			c = project_theme->get_color(item, type);
		} else if (default_theme.is_valid() && default_theme->has_color(item, type)) {
			c = default_theme->get_color(item, type);
		} else {
			continue;
		}
		out += "\t" + name + ": #" + c.to_html(true) + ";\n";
	}
	return out + "}\n";
}

void HtmlCodeColors::_rebuild_index(const Ref<LangDocument> &p_document) {
	const StylesheetFileScan &own = p_document->get_variables();
	const String theme = theme_variables_text(p_document->get_text());
	// Resolving costs the whole project's variables, so it is done again only when something it reads changed.
	String signature = itos(project_generation) + "|" + p_document->get_path() + "|" + theme + "|";
	for (const StylesheetVariable &v : own.variables) {
		signature += v.name + ":" + itos(v.rule) + ":" + itos(v.root_scope) + ":" + v.value_text + ";";
	}
	if (signature == index_signature) {
		return;
	}
	index_signature = signature;
	if (EditorStylesheetColors *project = EditorStylesheetColors::get_singleton()) {
		index = project->get_index();
	} else {
		index.clear();
	}
	index.set_file(own);
	if (!theme.is_empty()) {
		// A name the page spells out is a variable of the root, below every author rule: "!" sorts before every path, so the files win.
		index.set_file(StylesheetVariables::scan_text(theme, "!theme.css"));
	}
	index.resolve();
}

void HtmlCodeColors::_rebuild() {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	document = owner ? owner->get_document() : Ref<LangDocument>();
	spans.clear();
	span_lines.clear();
	span_columns.clear();
	problems.clear();
	problem_lines.clear();
	problem_columns.clear();
	if (document.is_valid() && owner->is_active()) {
		_rebuild_index(document);
		spans = lang_find_colors(**document, &index);
		problems = lang_find_contrast_problems(**document, spans);
		// The style sheets the page links, as the project index has them.
		Vector<LangLinkedSheet> linked;
		linked_documents.clear();
		linked_paths.clear();
		EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
		const Ref<ProjectIndexSnapshot> snapshot = language ? language->get_snapshot() : Ref<ProjectIndexSnapshot>();
		if (snapshot.is_valid()) {
			for (const LangSheetLink &link : lang_find_sheet_links(**document)) {
				LangLinkedSheet sheet;
				sheet.link = link;
				sheet.document = snapshot->get_document(link.path);
				linked_paths.push_back(link.path);
				linked_documents.push_back(sheet.document);
				if (sheet.document.is_valid()) {
					sheet.colors = lang_find_colors(**sheet.document, &index);
					linked.push_back(sheet);
				}
			}
		}
		problems.append_array(lang_find_cascade_contrast_problems(**document, spans, problems, linked));
		const LineIndex &lines = document->get_lines();
		for (const LangColorSpan &s : spans) {
			const LangPosition p = lines.position_at(s.range.begin);
			span_lines.push_back(p.line);
			span_columns.push_back(p.column);
		}
		for (const LangDiagnostic &d : problems) {
			const LangPosition p = lines.position_at(d.range.begin);
			problem_lines.push_back(p.line);
			problem_columns.push_back(p.column);
		}
	}
	hits.clear();
	_update_gutter();
	if (edit) {
		edit->queue_redraw();
	}
	emit_signal(SNAME("colors_changed"));
	rebuild_usec = OS::get_singleton()->get_ticks_usec() - start;
}

void HtmlCodeColors::_update_gutter() {
	if (!edit) {
		return;
	}
	const bool wanted = !spans.is_empty() && owner && owner->is_active();
	if (gutter < 0) {
		if (!wanted) {
			return;
		}
		edit->add_gutter();
		gutter = edit->get_gutter_count() - 1;
		edit->set_gutter_name(gutter, "html_colors");
		edit->set_gutter_type(gutter, TextEdit::GUTTER_TYPE_CUSTOM);
		edit->set_gutter_clickable(gutter, true);
		edit->set_gutter_custom_draw(gutter, callable_mp(this, &HtmlCodeColors::_draw_gutter));
	}
	edit->set_gutter_draw(gutter, wanted);
	edit->set_gutter_width(gutter, wanted ? MAX(14, edit->get_line_height()) : 0);
}

bool HtmlCodeColors::_span_is_shown(int p_span) const {
	if (p_span < 0 || p_span >= spans.size()) {
		return false;
	}
	const int line = span_lines[p_span];
	if (line >= edit->get_line_count()) {
		return false;
	}
	if (owner->is_document_current() && owner->get_document() == document) {
		return true;
	}
	// The text moved on since the document: a swatch stays while its text is where it was.
	const LangColorSpan &s = spans[p_span];
	return edit->get_line(line).substr(span_columns[p_span], s.text.length()) == s.text;
}

int HtmlCodeColors::_first_span_of_line(int p_line) const {
	int lo = 0;
	int hi = span_lines.size();
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (span_lines[mid] < p_line) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo < span_lines.size() && span_lines[lo] == p_line ? lo : -1;
}

int HtmlCodeColors::find_color_at(int p_line, int p_column) const {
	int i = _first_span_of_line(p_line);
	if (i < 0) {
		return -1;
	}
	int best = -1;
	for (; i < spans.size() && span_lines[i] == p_line; i++) {
		if (p_column >= span_columns[i] && p_column <= span_columns[i] + spans[i].text.length()) {
			best = i;
			if (p_column < span_columns[i] + spans[i].text.length()) {
				break;
			}
		}
	}
	return best;
}

int HtmlCodeColors::_problem_for_span(int p_span) const {
	for (int i = 0; i < problems.size(); i++) {
		if (problems[i].range == spans[p_span].range) {
			return i;
		}
	}
	return -1;
}

String HtmlCodeColors::_tooltip_for_span(int p_span) const {
	const LangColorSpan &s = spans[p_span];
	String tip = s.notation == COLOR_NOTATION_VAR ? vformat("var(%s) is #%s", s.variable, s.color.to_html(s.color.a < 1.0f)) : "#" + s.color.to_html(s.color.a < 1.0f);
	const int problem = _problem_for_span(p_span);
	if (problem >= 0) {
		tip += "\n" + problems[problem].message;
	}
	const String declaration = _declaration_for_span(p_span);
	if (!declaration.is_empty()) {
		return tip + "\n" + vformat(TTR("Click to pick a colour for %s. Shift+click replaces this var() only."), declaration);
	}
	return tip + "\n" + TTR("Click to pick a colour.");
}

String HtmlCodeColors::_declaration_for_span(int p_span) const {
	const LangColorSpan &s = spans[p_span];
	PickTarget target;
	if (s.notation != COLOR_NOTATION_VAR || !_find_pick_target(s, target)) {
		return String();
	}
	const StylesheetVariable *v = index.find_variable(target.name, document->get_path());
	if (!v) {
		return target.name;
	}
	return vformat(TTR("%s (%s, line %d)"), target.name, v->file.get_file(), v->line);
}

// ---- Drawing ----

// The rectangle of a character: TextEdit::get_rect_at_line_column() answers the glyph before it once the column is past the first (see
// HtmlCodeEditor::_draw_overlay()), so the rectangle of column c is that of c + 1 until the engine is fixed.
Rect2 HtmlCodeColors::_char_rect(int p_line, int p_column) const {
	const int line_length = edit->get_line(p_line).length();
	if (p_column < 0 || p_column >= line_length) {
		return Rect2(-1, -1, 0, 0);
	}
	const bool shifted = line_length < 2 || edit->get_rect_at_line_column(p_line, 0).position.x == edit->get_rect_at_line_column(p_line, 1).position.x;
	const Rect2i r = edit->get_rect_at_line_column(p_line, p_column + (shifted ? 1 : 0));
	return Rect2(r);
}

void HtmlCodeColors::_layout_swatches() {
	hits.clear();
	if (!owner || !owner->is_active() || spans.is_empty()) {
		return;
	}
	const int first = edit->get_first_visible_line();
	const int last = MIN(edit->get_line_count() - 1, edit->get_last_full_visible_line() + 1);
	const int size = MAX(8, edit->get_line_height() - 6);
	for (int line = first; line <= last; line++) {
		int i = _first_span_of_line(line);
		if (i < 0) {
			continue;
		}
		const int length = edit->get_line(line).length();
		const Rect2 end = _char_rect(line, length - 1);
		if (end.position.x < 0) {
			continue;
		}
		float x = end.position.x + end.size.x + 10;
		const float y = end.position.y + (end.size.y - size) / 2;
		for (; i < spans.size() && span_lines[i] == line; i++) {
			if (!_span_is_shown(i) || spans[i].text.contains_char('\n')) {
				continue;
			}
			Hit h;
			h.rect = Rect2(x, y, size, size);
			h.span = i;
			hits.push_back(h);
			x += size + 4;
		}
	}
}

void HtmlCodeColors::_draw_swatch(const Rect2 &p_rect, const Color &p_color, bool p_warning) {
	if (p_color.a < 0.999f) {
		// A chequerboard under a colour that lets the page through.
		const float half = p_rect.size.x / 2;
		for (int y = 0; y < 2; y++) {
			for (int x = 0; x < 2; x++) {
				edit->draw_rect(Rect2(p_rect.position + Vector2(x * half, y * half), Size2(half, half)), (x + y) % 2 ? Color(0.45, 0.45, 0.45) : Color(0.8, 0.8, 0.8));
			}
		}
	}
	edit->draw_rect(p_rect, p_color);
	const Color font = edit->get_theme_color(SNAME("font_color"), SNAME("CodeEdit"));
	edit->draw_rect(p_rect, Color(font.r, font.g, font.b, 0.55), false, 1.0);
	if (p_warning) {
		edit->draw_rect(p_rect.grow(1.5), Color(1.0, 0.72, 0.2), false, 1.5);
	}
}

void HtmlCodeColors::_draw_overlay() {
	if (!owner || !owner->is_active() || spans.is_empty()) {
		return;
	}
	_layout_swatches();
	HtmlCodeCompletion *completion = owner->get_completion(); // HTML UI completion (275): the list and its card stay on top.
	for (const Hit &h : hits) {
		if (completion && completion->covers(h.rect)) {
			continue;
		}
		_draw_swatch(h.rect, spans[h.span].color, _problem_for_span(h.span) >= 0);
	}
	// Under a text colour that is too close to its background.
	const Color warning = Color(1.0, 0.72, 0.2);
	for (int i = 0; i < problems.size(); i++) {
		const int line = problem_lines[i];
		const int length = problems[i].range.length();
		if (line >= edit->get_line_count() || length <= 0) {
			continue;
		}
		const int column = problem_columns[i];
		if (edit->get_line(line).substr(column, length) != problems[i].value) {
			continue;
		}
		const Rect2 a = _char_rect(line, column);
		const Rect2 b = _char_rect(line, column + length - 1);
		if (a.position.x < 0 || b.position.x < 0) {
			continue;
		}
		const float y = a.position.y + a.size.y - 2;
		edit->draw_line(Vector2(a.position.x, y), Vector2(b.position.x + b.size.x, y), warning, 2.0);
	}
}

void HtmlCodeColors::_draw_gutter(int p_line, int p_gutter, const Rect2 &p_region) {
	if (!owner || !owner->is_active()) {
		return;
	}
	const int i = _first_span_of_line(p_line);
	if (i < 0 || !_span_is_shown(i)) {
		return;
	}
	const float size = MAX(8.0f, MIN(p_region.size.y - 6, p_region.size.x - 4));
	const Rect2 rect(p_region.position + (p_region.size - Size2(size, size)) / 2, Size2(size, size));
	_draw_swatch(rect, spans[i].color, _problem_for_span(i) >= 0);
}

Rect2 HtmlCodeColors::get_swatch_rect(int p_span) const {
	for (const Hit &h : hits) {
		if (h.span == p_span) {
			return h.rect;
		}
	}
	return Rect2(-1, -1, 0, 0);
}

Rect2 HtmlCodeColors::get_gutter_swatch_rect(int p_line) const {
	if (gutter < 0 || _first_span_of_line(p_line) < 0) {
		return Rect2(-1, -1, 0, 0);
	}
	int x = 0;
	for (int g = 0; g < gutter; g++) {
		x += edit->get_gutter_width(g);
	}
	const Rect2i r = edit->get_rect_at_line_column(p_line, 0);
	if (r.position.x < 0) {
		return Rect2(-1, -1, 0, 0);
	}
	return Rect2(x, r.position.y, edit->get_gutter_width(gutter), r.size.y);
}

// ---- Clicks and the tooltip ----

void HtmlCodeColors::_gui_input(const Ref<InputEvent> &p_event) {
	if (!owner || !owner->is_active() || (hits.is_empty() && problems.is_empty())) {
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed() && button->get_button_index() == MouseButton::LEFT) {
		for (const Hit &h : hits) {
			if (h.rect.grow(2).has_point(button->get_position())) {
				edit->accept_event();
				open_picker(h.span, h.rect, button->is_shift_pressed());
				return;
			}
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		String tip;
		for (const Hit &h : hits) {
			if (h.rect.grow(2).has_point(motion->get_position())) {
				tip = _tooltip_for_span(h.span);
				break;
			}
		}
		if (tip.is_empty() && !problems.is_empty()) {
			// Over the text of a colour that has a problem.
			const Point2i at = edit->get_line_column_at_pos(Point2i(motion->get_position()), false, false);
			const int span = at.x >= 0 && at.y >= 0 ? find_color_at(at.y, at.x) : -1;
			if (span >= 0 && _problem_for_span(span) >= 0 && at.x < span_columns[span] + spans[span].text.length()) {
				tip = problems[_problem_for_span(span)].message;
			}
			// A warning that sits on a link to a style sheet (the text colour is in that sheet).
			for (int i = 0; tip.is_empty() && i < problems.size(); i++) {
				if (problem_lines[i] == at.y && at.x >= problem_columns[i] && at.x < problem_columns[i] + problems[i].range.length()) {
					tip = problems[i].message;
				}
			}
		}
		if (tip != hover_tooltip) {
			if (!tip.is_empty() || edit->get_tooltip_text() == hover_tooltip) {
				edit->set_tooltip_text(tip);
			}
			hover_tooltip = tip;
		}
	}
}

void HtmlCodeColors::_gutter_clicked(int p_line, int p_gutter) {
	if (p_gutter != gutter || !owner || !owner->is_active()) {
		return;
	}
	// The colour under the caret when it is on this line, else the first.
	int span = edit->get_caret_line() == p_line ? find_color_at(p_line, edit->get_caret_column()) : -1;
	if (span < 0) {
		span = _first_span_of_line(p_line);
	}
	if (span < 0 || !_span_is_shown(span)) {
		return;
	}
	open_picker(span, get_gutter_swatch_rect(p_line));
}

// ---- The picker ----

void HtmlCodeColors::_ensure_popup() {
	if (popup) {
		return;
	}
	popup = memnew(PopupPanel);
	add_child(popup, false, Node::INTERNAL_MODE_FRONT);
	picker = memnew(ColorPicker);
	picker->set_edit_alpha(true);
	popup->add_child(picker);
	if (EditorNode::get_singleton() && EditorSettings::get_singleton()) {
		EditorNode::get_singleton()->setup_color_picker(picker);
	}
	// A named pick comes first and says which variable, the colour change after it says "write it".
	picker->connect("named_color_picked", callable_mp(this, &HtmlCodeColors::_color_named_picked));
	picker->connect("color_changed", callable_mp(this, &HtmlCodeColors::_color_changed));
	popup->connect("popup_hide", callable_mp(this, &HtmlCodeColors::_popup_hidden));
}

bool HtmlCodeColors::open_picker(int p_span, const Rect2 &p_anchor, bool p_replace_use) {
	if (!owner || !edit || !edit->is_editable() || !_span_is_shown(p_span) || spans[p_span].text.contains_char('\n')) {
		return false;
	}
	if (picking) {
		close_picker();
	}
	_ensure_popup();
	const LangColorSpan &s = spans[p_span];
	pick_line = span_lines[p_span];
	pick_column = span_columns[p_span];
	pick_original = s.text;
	pick_current = s.text;
	pick_variable = String();
	pick_target = PickTarget();
	if (!p_replace_use && s.notation == COLOR_NOTATION_VAR) {
		_find_pick_target(s, pick_target);
	}
	pick_setting_up = true;
	picker->set_pick_color(s.color);
	pick_setting_up = false;
	picking = true;
	// One undo step for everything picked until the popup closes.
	edit->begin_complex_operation();
	if (p_anchor.size.x > 0 && edit->is_inside_tree() && popup->is_inside_tree()) {
		popup->set_position(Point2i(edit->get_screen_position()) + Point2i(p_anchor.position) + Point2i(0, p_anchor.size.y));
		popup->popup();
	}
	return true;
}

void HtmlCodeColors::close_picker() {
	if (!picking) {
		return;
	}
	picking = false;
	edit->end_complex_operation();
	if (popup && popup->is_visible()) {
		popup->hide();
	}
}

void HtmlCodeColors::_popup_hidden() {
	if (picking) {
		picking = false;
		edit->end_complex_operation();
	}
}

void HtmlCodeColors::_color_named_picked(const String &p_name, const Ref<NamedColorSource> &p_source, const Dictionary &p_entry) {
	if (!pick_setting_up) {
		pick_variable = p_name;
	}
}

void HtmlCodeColors::_color_changed(const Color &p_color) {
	if (!picking || pick_setting_up) {
		return;
	}
	const String variable = pick_variable;
	pick_variable = String();
	apply_picked_color(p_color, variable);
}

void HtmlCodeColors::apply_picked_color(const Color &p_color, const String &p_variable) {
	if (!picking) {
		return;
	}
	if (pick_target.valid) {
		if (p_variable.is_empty()) {
			_write_variable(p_color);
			return;
		}
		// A variable of the list: this use points at it instead. The declaration is left as it is, and later picks replace the use.
		pick_target = PickTarget();
	}
	const String text = p_variable.is_empty() ? lang_format_color(p_color, pick_original) : vformat("var(%s)", p_variable);
	if (text == pick_current) {
		return;
	}
	if (pick_line >= edit->get_line_count() || edit->get_line(pick_line).substr(pick_column, pick_current.length()) != pick_current) {
		// The text under the picker is not what it opened on (an undo, a reload): stop rather than write over something else.
		close_picker();
		return;
	}
	edit->remove_text(pick_line, pick_column, pick_line, pick_column + pick_current.length());
	edit->insert_text(text, pick_line, pick_column);
	pick_current = text;
}

// The declaration a pick on a var() writes into: the variable the cascade gives this file (a var() of another variable is followed to the
// one that holds a value of its own).
bool HtmlCodeColors::_find_pick_target(const LangColorSpan &p_span, PickTarget &r_target) const {
	if (document.is_null() || p_span.variable.is_empty()) {
		return false;
	}
	const String own_path = document->get_path();
	HtmlUIStyleFiles::TextSource source;
	source.set_own(own_path, document->get_text());
	String name = p_span.variable;
	String from = own_path;
	for (int hops = 0; hops < 8; hops++) {
		const StylesheetVariable *v = index.find_variable(name, from);
		if (!v || v->file.begins_with("!")) {
			return false; // None, or one the page does not spell out (a --theme-* name).
		}
		const String text = source.get_text(v->file);
		const int declaration_end = MIN(v->end_offset, text.length());
		if (v->offset < 0 || v->offset >= declaration_end) {
			return false;
		}
		const String declaration = text.substr(v->offset, declaration_end - v->offset);
		if (!declaration.begins_with(v->initial_value ? String("initial-value") : v->name)) {
			return false; // The file is not what the index read: a scan is on its way.
		}
		const int colon = declaration.find_char(':');
		if (colon < 0) {
			return false;
		}
		int begin = colon + 1;
		int end = declaration.length();
		while (begin < end && lang_is_space(declaration[begin])) {
			begin++;
		}
		while (end > begin && (lang_is_space(declaration[end - 1]) || declaration[end - 1] == ';')) {
			end--;
		}
		String value = declaration.substr(begin, end - begin);
		if (value.ends_with("!important")) {
			value = value.substr(0, value.length() - 10).strip_edges(false, true);
		}
		if (value.is_empty()) {
			return false;
		}
		// `--a: var(--b)`: the colour is --b's.
		if (value.begins_with("var(") && value.ends_with(")") && value.find_char(',') < 0 && value.count("(") == 1) {
			const String next = value.substr(4, value.length() - 5).strip_edges();
			if (next.begins_with("--")) {
				name = next;
				from = v->file;
				continue;
			}
		}
		r_target.valid = true;
		r_target.file = v->file;
		r_target.name = v->name;
		r_target.offset = v->offset + begin;
		r_target.original = value;
		r_target.current = value;
		r_target.own = v->file == own_path;
		if (r_target.own) {
			const LangPosition position = document->get_lines().position_at(r_target.offset);
			r_target.line = position.line;
			r_target.column = position.column;
		}
		return true;
	}
	return false;
}

void HtmlCodeColors::_write_variable(const Color &p_color) {
	const String text = lang_format_color(p_color, pick_target.original);
	if (text == pick_target.current) {
		return;
	}
	if (pick_target.own) {
		if (pick_target.line >= edit->get_line_count() || edit->get_line(pick_target.line).substr(pick_target.column, pick_target.current.length()) != pick_target.current) {
			close_picker(); // The text under the picker is not what it opened on (an undo, a reload): stop rather than write over something else.
			return;
		}
		edit->remove_text(pick_target.line, pick_target.column, pick_target.line, pick_target.column + pick_target.current.length());
		edit->insert_text(text, pick_target.line, pick_target.column);
		pick_target.current = text;
		return;
	}
	HtmlUIStyleFiles::TextSource source;
	const String file_text = source.get_text(pick_target.file);
	if (file_text.substr(pick_target.offset, pick_target.current.length()) != pick_target.current) {
		close_picker();
		return;
	}
	const String result = file_text.substr(0, pick_target.offset) + text + file_text.substr(pick_target.offset + pick_target.current.length());
	bool buffer_only = false;
	String error;
	if (!HtmlUIStyleFiles::write_text(pick_target.file, result, buffer_only, error)) {
		WARN_PRINT(error);
		close_picker();
		return;
	}
	if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
		language->update_buffer(pick_target.file, result);
	}
	pick_target.current = text;
}
