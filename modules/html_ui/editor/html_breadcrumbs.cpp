/**************************************************************************/
/*  html_breadcrumbs.cpp                                                  */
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

#include "html_breadcrumbs.h"

#include "../language/lang_structure.h"
#include "html_code_editor.h"
#include "html_outline.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/code_edit.h"
#include "scene/resources/font.h"

using namespace HtmlUI;

static const char32_t SEPARATOR = 0x203A; // ›
static const char32_t ELLIPSIS = 0x2026; // …

// ---- The bar ----

HtmlBreadcrumbBar::HtmlBreadcrumbBar(HtmlBreadcrumbs *p_owner) {
	owner = p_owner;
	set_name("HtmlBreadcrumbBar");
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_clip_contents(true);
	set_mouse_filter(MOUSE_FILTER_STOP);
}

void HtmlBreadcrumbBar::_bind_methods() {
	// For scripted drives (the looks and the windowed tests).
	ClassDB::bind_method(D_METHOD("get_crumb_count"), &HtmlBreadcrumbBar::get_crumb_count);
	ClassDB::bind_method(D_METHOD("get_crumb_text", "index"), &HtmlBreadcrumbBar::get_crumb_text);
	ClassDB::bind_method(D_METHOD("get_crumb_rect", "index"), &HtmlBreadcrumbBar::get_crumb_rect);
}

void HtmlBreadcrumbs::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_bar"), &HtmlBreadcrumbs::get_bar);
	ClassDB::bind_method(D_METHOD("get_trail_text"), &HtmlBreadcrumbs::get_trail_text);
	ClassDB::bind_method(D_METHOD("get_trail_size"), &HtmlBreadcrumbs::get_trail_size);
	ClassDB::bind_method(D_METHOD("select_crumb", "trail_index"), &HtmlBreadcrumbs::select_crumb);
}

Ref<Font> HtmlBreadcrumbBar::_get_font() const {
	Ref<Font> font = get_theme_font(SNAME("status_source"), EditorStringName(EditorFonts));
	return font.is_valid() ? font : get_theme_default_font();
}

int HtmlBreadcrumbBar::_get_font_size() const {
	const int size = get_theme_font_size(SNAME("status_source_size"), EditorStringName(EditorFonts));
	return size > 0 ? size : get_theme_default_font_size();
}

Size2 HtmlBreadcrumbBar::get_minimum_size() const {
	const Ref<Font> font = _get_font();
	return Size2(0, font->get_height(_get_font_size()) + 8 * EDSCALE);
}

void HtmlBreadcrumbBar::set_trail(const Vector<int> &p_items, const Vector<String> &p_texts, const Vector<String> &p_tooltips) {
	items = p_items;
	texts = p_texts;
	tooltips = p_tooltips;
	hover = -1;
	_fit();
	queue_redraw();
}

// The crumbs that fit: the end of the trail is what matters, so it is the start that goes, as one ellipsis.
void HtmlBreadcrumbBar::_fit() {
	crumbs.clear();
	const Ref<Font> font = _get_font();
	const int font_size = _get_font_size();
	const float gap = font->get_string_size(String(" ") + String::chr(SEPARATOR) + " ", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
	const float margin = 10 * EDSCALE;
	const float available = MAX(0.0f, get_size().x - margin * 2);
	const float height = get_size().y;

	Vector<float> widths;
	for (const String &text : texts) {
		widths.push_back(font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x);
	}
	const float ellipsis_width = font->get_string_size(String::chr(ELLIPSIS), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
	int first = texts.size();
	float used = 0;
	while (first > 0) {
		const float need = widths[first - 1] + (first < texts.size() ? gap : 0);
		const float reserve = first - 1 > 0 ? ellipsis_width + gap : 0;
		if (used + need + reserve > available && first < texts.size()) {
			break;
		}
		used += need;
		first--;
	}
	float x = margin;
	if (first > 0) {
		Crumb crumb;
		crumb.text = String::chr(ELLIPSIS);
		crumb.rect = Rect2(x, 0, ellipsis_width, height);
		crumbs.push_back(crumb);
		x += ellipsis_width + gap;
	}
	for (int i = first; i < texts.size(); i++) {
		Crumb crumb;
		crumb.text = texts[i];
		crumb.tooltip = i < tooltips.size() ? tooltips[i] : String();
		crumb.item = items[i];
		crumb.rect = Rect2(x, 0, widths[i], height);
		crumbs.push_back(crumb);
		x += widths[i] + gap;
	}
	fitted_once = true;
}

int HtmlBreadcrumbBar::_crumb_at(const Point2 &p_position) const {
	for (int i = 0; i < crumbs.size(); i++) {
		if (crumbs[i].item >= 0 && crumbs[i].rect.has_point(p_position)) {
			return i;
		}
	}
	return -1;
}

String HtmlBreadcrumbBar::get_tooltip(const Point2 &p_pos) const {
	const int index = _crumb_at(p_pos);
	return index >= 0 ? crumbs[index].tooltip : String();
}

void HtmlBreadcrumbBar::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		const int now = _crumb_at(motion->get_position());
		if (now != hover) {
			hover = now;
			set_default_cursor_shape(hover >= 0 ? CURSOR_POINTING_HAND : CURSOR_ARROW);
			queue_redraw();
		}
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT && button->is_pressed()) {
		const int index = _crumb_at(button->get_position());
		if (index >= 0 && owner) {
			accept_event();
			owner->_crumb_pressed(crumbs[index].item);
		}
	}
}

void HtmlBreadcrumbBar::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED: {
			if (fitted_once) {
				_fit();
				queue_redraw();
			}
		} break;
		case NOTIFICATION_MOUSE_EXIT: {
			if (hover != -1) {
				hover = -1;
				set_default_cursor_shape(CURSOR_ARROW);
				queue_redraw();
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			update_minimum_size();
			if (fitted_once) {
				_fit();
			}
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			const Ref<Font> font = _get_font();
			const int font_size = _get_font_size();
			Color background = get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor));
			if (background == Color()) {
				background = Color(0.1, 0.1, 0.12);
			}
			draw_rect(Rect2(Point2(), get_size()), background);
			Color text_color = get_theme_color(SNAME("font_color"), EditorStringName(Editor));
			if (text_color == Color()) {
				text_color = Color(0.8, 0.8, 0.8);
			}
			const Color dim = Color(text_color, 0.6);
			Color accent = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
			if (accent == Color()) {
				accent = Color(0.4, 0.6, 1.0);
			}
			const float baseline = (get_size().y - font->get_height(font_size)) * 0.5f + font->get_ascent(font_size);
			for (int i = 0; i < crumbs.size(); i++) {
				const Crumb &crumb = crumbs[i];
				const bool last = i == crumbs.size() - 1;
				Color color = crumb.item < 0 ? dim : (last ? text_color : Color(text_color, 0.8));
				if (i == hover) {
					color = accent;
					draw_line(Point2(crumb.rect.position.x, baseline + 2 * EDSCALE), Point2(crumb.rect.position.x + crumb.rect.size.x, baseline + 2 * EDSCALE), accent, MAX(1.0f, EDSCALE));
				}
				draw_string(font, Point2(crumb.rect.position.x, baseline), crumb.text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, color);
				if (!last) {
					draw_string(font, Point2(crumb.rect.position.x + crumb.rect.size.x, baseline), String(" ") + String::chr(SEPARATOR) + " ", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, dim);
				}
			}
		} break;
	}
}

// ---- The trail ----

HtmlBreadcrumbs::HtmlBreadcrumbs() {
	set_name("HtmlBreadcrumbs");
}

HtmlBreadcrumbs::~HtmlBreadcrumbs() {}

HtmlBreadcrumbs *HtmlBreadcrumbs::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlBreadcrumbs *breadcrumbs = Object::cast_to<HtmlBreadcrumbs>(p_edit->get_child(i, true));
		if (breadcrumbs) {
			return breadcrumbs;
		}
	}
	return nullptr;
}

HtmlBreadcrumbs *HtmlBreadcrumbs::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	if (HtmlBreadcrumbs *existing = get_for(p_edit)) {
		return existing;
	}
	HtmlBreadcrumbs *breadcrumbs = memnew(HtmlBreadcrumbs);
	p_edit->add_child(breadcrumbs, false, Node::INTERNAL_MODE_FRONT);
	breadcrumbs->_attach(p_owner, p_edit);
	return breadcrumbs;
}

HtmlBreadcrumbBar *HtmlBreadcrumbs::get_bar() const {
	return Object::cast_to<HtmlBreadcrumbBar>(ObjectDB::get_instance(bar_id));
}

void HtmlBreadcrumbs::_attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	owner = p_owner;
	edit = p_edit;
	owner->connect(SNAME("document_changed"), callable_mp(this, &HtmlBreadcrumbs::_document_changed));
	edit->connect(SNAME("caret_changed"), callable_mp(this, &HtmlBreadcrumbs::_caret_changed));
	edit->connect(SceneStringName(visibility_changed), callable_mp(this, &HtmlBreadcrumbs::_visibility_changed));
	edit->connect(SceneStringName(tree_entered), callable_mp(this, &HtmlBreadcrumbs::_place), CONNECT_DEFERRED);
	if (edit->is_inside_tree()) {
		callable_mp(this, &HtmlBreadcrumbs::_place).call_deferred();
	}
	if (owner->get_document().is_valid()) {
		_update();
	}
}

void HtmlBreadcrumbs::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PREDELETE: {
			if (Node *bar = Object::cast_to<Node>(ObjectDB::get_instance(bar_id))) {
				bar->queue_free();
			}
		} break;
	}
}

// The bar goes under the editor, in the vertical box that holds it. An editor in any other parent has its trail but no bar.
void HtmlBreadcrumbs::_place() {
	if (placed || !edit || !edit->is_inside_tree()) {
		return;
	}
	BoxContainer *box = Object::cast_to<BoxContainer>(edit->get_parent());
	if (!box || !box->is_vertical()) {
		return;
	}
	HtmlBreadcrumbBar *bar = memnew(HtmlBreadcrumbBar(this));
	bar_id = bar->get_instance_id();
	box->add_child(bar);
	box->move_child(bar, edit->get_index() + 1);
	placed = true;
	trail.clear(); // Make the first trail after the bar exists.
	_update();
}

void HtmlBreadcrumbs::_document_changed() {
	_update();
}

void HtmlBreadcrumbs::_caret_changed() {
	_update();
}

void HtmlBreadcrumbs::_visibility_changed() {
	HtmlBreadcrumbBar *bar = get_bar();
	if (bar) {
		bar->set_visible(edit->is_visible());
	}
}

String HtmlBreadcrumbs::get_trail_text() const {
	String out;
	if (trail_document.is_null()) {
		return out;
	}
	for (int i = 0; i < trail.size(); i++) {
		out += (i ? " > " : "") + lang_crumb_text(trail_document->get_outline()[trail[i]], 28);
	}
	return out;
}

void HtmlBreadcrumbs::_update() {
	if (!owner || !edit || !owner->is_document_current()) {
		return; // The trail of a document one change behind could be somewhere else: the next document_changed fixes it.
	}
	const Ref<LangDocument> doc = owner->get_document();
	const bool ours = doc.is_valid() && (doc->get_file_kind() == FILE_HTML || doc->get_file_kind() == FILE_CSS);
	HtmlBreadcrumbBar *bar = get_bar();
	if (bar) {
		bar->set_visible(ours && edit->is_visible());
	}
	if (!ours) {
		trail.clear();
		trail_document.unref();
		return;
	}
	const int offset = doc->get_lines().offset_at(edit->get_caret_line(), edit->get_caret_column(), doc->get_text());
	const Vector<int> now = lang_breadcrumb_items(doc->get_outline(), offset);
	if (doc == trail_document && now == trail) {
		return;
	}
	trail = now;
	trail_document = doc;
	if (bar) {
		Vector<String> texts;
		Vector<String> tooltips;
		for (int item_index : trail) {
			const LangOutlineItem &item = doc->get_outline()[item_index];
			texts.push_back(lang_crumb_text(item, 28));
			tooltips.push_back(HtmlOutlineProvider::get_kind_name(item.kind) + ": " + lang_crumb_text(item, 400));
		}
		bar->set_trail(trail, texts, tooltips);
	}
}

void HtmlBreadcrumbs::_crumb_pressed(int p_item) {
	const int index = trail.find(p_item);
	if (index >= 0) {
		select_crumb(index);
	}
}

void HtmlBreadcrumbs::select_crumb(int p_trail_index) {
	if (!owner || !edit || p_trail_index < 0 || p_trail_index >= trail.size() || trail_document.is_null() || !owner->is_document_current() || owner->get_document() != trail_document) {
		return;
	}
	const LangOutlineItem &item = trail_document->get_outline()[trail[p_trail_index]];
	if (!item.range.is_valid()) {
		return;
	}
	const LineIndex &lines = trail_document->get_lines();
	const LangPosition from = lines.position_at(item.range.begin);
	const LangPosition to = lines.position_at(item.range.end);
	edit->remove_secondary_carets();
	edit->unfold_line(from.line);
	// The whole element or rule, the caret at its start: the trail then ends at the item that was picked.
	edit->select(to.line, to.column, from.line, from.column);
	edit->center_viewport_to_caret();
	edit->grab_focus();
}
