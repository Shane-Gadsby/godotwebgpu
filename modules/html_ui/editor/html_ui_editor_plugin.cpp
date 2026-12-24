/**************************************************************************/
/*  html_ui_editor_plugin.cpp                                             */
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

#include "html_ui_editor_plugin.h"

#include "../style/css_lint.h"
#include "../view/html_element.h"
#include "cdp/html_ui_cdp.h"
#include "css_source_patcher.h"
#include "designer_patch.h"
#include "editor_html_language.h"
#include "html_code_editor.h"
#include "html_preview_map.h"
#include "html_source_editor.h"
#include "html_source_patcher.h"
#include "html_ui_bottom_docks.h"
#include "html_ui_changes_pane.h"
#include "html_ui_computed_pane.h"
#include "html_ui_designer.h"
#include "html_ui_elements_dock.h"
#include "html_ui_layout_pane.h"
#include "html_ui_matrix.h"
#include "html_ui_styles_pane.h"
#include "html_ui_tokens_pane.h"
#include "html_ui_tools.h"
#include "html_view_3d_gizmo_plugin.h"
#include "layout_model.h"
#include "style_files.h"
#include "style_model.h"
#include "style_patch.h"
#include "stylesheet_colors.h"
#include "stylesheet_link_editor.h"
#include "text_merge.h"
#include "theme_variant_preview.h"
#include "tokens_import_dialog.h"
#include "ui_kit_installer.h"

#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/code_editor.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/script_editor_base.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

using HtmlUI::CssDeclaration;
using HtmlUI::CssSourcePatcher;
using HtmlUI::CssSourceScanner;
using HtmlUI::CssStyleSheetData;
using HtmlUI::HtmlSourceNode;
using HtmlUI::HtmlSourcePatcher;
using HtmlUI::HtmlSourceTree;
using HtmlUI::LayoutModel;
using HtmlUI::SourceEdit;
using HtmlUI::StyleModel;
using HtmlUI::StylePatch;
namespace SourceText = HtmlUI::SourceText;

// ---- Overlay ----

static void _draw_ring(CanvasItem *p_item, const Rect2 &p_outer, const Rect2 &p_inner, const Color &p_color) {
	if (p_outer.size.x <= 0 && p_outer.size.y <= 0) {
		return;
	}
	Rect2 inner = p_inner.intersection(p_outer);
	if (inner.size.x < 0 || inner.size.y < 0) {
		inner = Rect2(p_outer.get_center(), Size2());
	}
	p_item->draw_rect(Rect2(p_outer.position, Size2(p_outer.size.x, inner.position.y - p_outer.position.y)), p_color);
	p_item->draw_rect(Rect2(Point2(p_outer.position.x, inner.get_end().y), Size2(p_outer.size.x, p_outer.get_end().y - inner.get_end().y)), p_color);
	p_item->draw_rect(Rect2(Point2(p_outer.position.x, inner.position.y), Size2(inner.position.x - p_outer.position.x, inner.size.y)), p_color);
	p_item->draw_rect(Rect2(Point2(inner.get_end().x, inner.position.y), Size2(p_outer.get_end().x - inner.get_end().x, inner.size.y)), p_color);
}

static void _box_rects(const HtmlUIOverlay::Box &p_box, Rect2 &r_margin, Rect2 &r_border, Rect2 &r_padding, Rect2 &r_content) {
	r_border = p_box.border_box;
	r_margin = r_border.grow_individual(p_box.margin[3], p_box.margin[0], p_box.margin[1], p_box.margin[2]);
	r_padding = r_border.grow_individual(-p_box.border[3], -p_box.border[0], -p_box.border[1], -p_box.border[2]);
	r_content = r_padding.grow_individual(-p_box.padding[3], -p_box.padding[0], -p_box.padding[1], -p_box.padding[2]);
	if (r_content.size.x < 0) {
		r_content.size.x = 0;
	}
	if (r_content.size.y < 0) {
		r_content.size.y = 0;
	}
}

// The colours browsers' devtools use for the layers of the box model.
static const Color BOX_MARGIN = Color(0.976, 0.8, 0.616, 0.55);
static const Color BOX_BORDER = Color(1.0, 0.898, 0.6, 0.55);
static const Color BOX_PADDING = Color(0.576, 0.769, 0.49, 0.55);
static const Color BOX_CONTENT = Color(0.435, 0.659, 0.863, 0.55);

void HtmlUIOverlay::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	float px = 1.0 / zoom;
	auto draw_box = [&](const Box &p_box, const String &p_label, float p_alpha, bool p_selected, const HoverStyle *p_style = nullptr) {
		Rect2 margin, border, padding, content;
		_box_rects(p_box, margin, border, padding, content);
		Color c_margin = BOX_MARGIN, c_border = BOX_BORDER, c_padding = BOX_PADDING, c_content = BOX_CONTENT;
		c_margin.a *= p_alpha;
		c_border.a *= p_alpha;
		c_padding.a *= p_alpha;
		c_content.a *= p_alpha;
		if (p_style) {
			// A client's own colours (DevTools' highlightConfig), as it gave them.
			Color *layer_colors[4] = { &c_margin, &c_border, &c_padding, &c_content };
			for (int i = 0; i < 4; i++) {
				if (p_style->has_colors[i]) {
					*layer_colors[i] = p_style->colors[i];
				}
			}
		}
		if (p_selected && highlight_layer >= 0) {
			// The layer the box model's pointer is on at full strength, the rest nearly gone.
			Color *layer_colors[4] = { &c_margin, &c_border, &c_padding, &c_content };
			for (int i = 0; i < 4; i++) {
				layer_colors[i]->a = i == highlight_layer ? 0.9f : 0.08f;
			}
		}
		_draw_ring(this, margin, border, c_margin);
		_draw_ring(this, border, padding, c_border);
		_draw_ring(this, padding, content, c_padding);
		draw_rect(content, c_content);
		draw_rect(border, p_selected ? Color(0.2, 0.55, 1.0, 1.0) : Color(0.435, 0.659, 0.863, 0.9), false, px);

		Ref<Font> font = get_theme_font(SNAME("main"), EditorStringName(EditorFonts));
		int font_size = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
		if (font.is_valid() && !p_label.is_empty()) {
			float size = font_size * px;
			Size2 text_size = font->get_string_size(p_label, HORIZONTAL_ALIGNMENT_LEFT, -1, size);
			Point2 at = Point2(border.position.x, border.position.y - text_size.y - 2 * px);
			if (at.y < 0) {
				at.y = border.get_end().y + 2 * px;
			}
			draw_rect(Rect2(at, text_size + Size2(6 * px, 2 * px)), Color(0.12, 0.12, 0.16, 0.92));
			draw_string(font, at + Point2(3 * px, font->get_ascent(size) + px), p_label, HORIZONTAL_ALIGNMENT_LEFT, -1, size, Color(1, 1, 1));
		}
	};
	// The elements of the style rule the code's caret is in.
	if (!matches.is_empty()) {
		const Color fill = Color(1.0, 0.62, 0.15, 0.16);
		const Color line = Color(1.0, 0.62, 0.15, 0.95);
		for (int i = 0; i < matches.size(); i++) {
			draw_rect(matches[i], fill);
			draw_rect(matches[i], line, false, 2.0 * px);
		}
		Ref<Font> font = get_theme_font(SNAME("main"), EditorStringName(EditorFonts));
		int font_size = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
		if (font.is_valid() && !matches_label.is_empty()) {
			const float size = font_size * px;
			const Size2 text_size = font->get_string_size(matches_label, HORIZONTAL_ALIGNMENT_LEFT, -1, size);
			Point2 at = Point2(matches[0].position.x, matches[0].position.y - text_size.y - 2 * px);
			if (at.y < 0) {
				at.y = matches[0].get_end().y + 2 * px;
			}
			draw_rect(Rect2(at, text_size + Size2(6 * px, 2 * px)), Color(0.35, 0.2, 0.05, 0.95));
			draw_string(font, at + Point2(3 * px, font->get_ascent(size) + px), matches_label, HORIZONTAL_ALIGNMENT_LEFT, -1, size, Color(1, 0.95, 0.85));
		}
	}
	if (has_hover) {
		draw_box(hover_box, hover_style.show_info ? hover_label : String(), 0.8f, false, &hover_style);
	}
	if (has_selection) {
		draw_box(selection, label, 1.0f, true);
	}
}

void HtmlUIOverlay::set_highlight_layer(int p_layer) {
	if (p_layer != highlight_layer) {
		highlight_layer = p_layer;
		queue_redraw();
	}
}

void HtmlUIOverlay::set_matches(const Vector<Rect2> &p_rects, const String &p_label) {
	matches = p_rects;
	matches_label = p_label;
	queue_redraw();
}

void HtmlUIOverlay::clear_matches() {
	if (!matches.is_empty()) {
		matches.clear();
		matches_label = String();
		queue_redraw();
	}
}

void HtmlUIOverlay::set_hover_box(const Box &p_box, const String &p_label) {
	hover_box = p_box;
	hover_label = p_label;
	hover_style = HoverStyle();
	has_hover = true;
	queue_redraw();
}

void HtmlUIOverlay::set_hover_style(const HoverStyle &p_style) {
	hover_style = p_style;
	queue_redraw();
}

void HtmlUIOverlay::set_selection(const Box &p_box, const String &p_label) {
	selection = p_box;
	label = p_label;
	has_selection = true;
	queue_redraw();
}

void HtmlUIOverlay::clear_selection() {
	has_selection = false;
	queue_redraw();
}

void HtmlUIOverlay::set_hover(const Rect2 &p_rect) {
	Box box;
	box.border_box = p_rect;
	set_hover_box(box, String());
}

void HtmlUIOverlay::clear_hover() {
	if (has_hover) {
		has_hover = false;
		queue_redraw();
	}
}

void HtmlUIOverlay::set_zoom(float p_zoom) {
	zoom = MAX(p_zoom, 0.01f);
	queue_redraw();
}

HtmlUIOverlay::HtmlUIOverlay() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
}

// ---- Box model diagram ----

void HtmlUIBoxModel::_layout(Rect2 *r_layers, Vector<Field> &r_fields) const {
	Ref<Font> font = get_theme_font(SNAME("main"), EditorStringName(EditorFonts));
	const int fs = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	const Size2 size = get_size();
	// Four nested layers, equally spaced.
	const float inset = 22 * EDSCALE;
	r_layers[0] = Rect2(Point2(2, 2), size - Size2(4, 4));
	for (int i = 1; i < 4; i++) {
		r_layers[i] = r_layers[i - 1].grow(-inset);
	}
	if (font.is_null() || !valid) {
		return;
	}
	const float *sets[3] = { box.margin, box.border, box.padding };
	const char *names[3] = { "margin-%s", "border-%s-width", "padding-%s" };
	const char *sides[4] = { "top", "right", "bottom", "left" };
	auto make = [&](const String &p_property, const String &p_text, const Point2 &p_center) {
		const Size2 ts = font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
		Field f;
		f.property = p_property;
		f.text = p_text;
		const Size2 box_size = Size2(MAX(ts.x, 14 * EDSCALE) + 8 * EDSCALE, fs + 4 * EDSCALE);
		f.rect = Rect2(p_center - box_size / 2, box_size);
		r_fields.push_back(f);
	};
	for (int i = 0; i < 3; i++) {
		const Rect2 r = r_layers[i];
		const float mid = inset / 2;
		const Point2 centers[4] = { Point2(r.get_center().x, r.position.y + mid), Point2(r.get_end().x - mid, r.get_center().y), Point2(r.get_center().x, r.get_end().y - mid), Point2(r.position.x + mid, r.get_center().y) };
		for (int side = 0; side < 4; side++) {
			make(vformat(names[i], sides[side]), LayoutModel::format_number(sets[i][side]), centers[side]);
		}
	}
	Rect2 m, bo, pa, co;
	_box_rects(box, m, bo, pa, co);
	const String w = LayoutModel::format_number(co.size.x), h = LayoutModel::format_number(co.size.y);
	const float sep = font->get_string_size(" x ", HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x;
	const float w_width = font->get_string_size(w, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x;
	const float h_width = font->get_string_size(h, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x;
	const Point2 c = r_layers[3].get_center();
	make("width", w, Point2(c.x - sep / 2 - w_width / 2, c.y));
	make("height", h, Point2(c.x + sep / 2 + h_width / 2, c.y));
}

int HtmlUIBoxModel::_field_at(const Point2 &p_point) const {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	for (int i = 0; i < fields.size(); i++) {
		if (fields[i].rect.has_point(p_point)) {
			return i;
		}
	}
	return -1;
}

void HtmlUIBoxModel::_notification(int p_what) {
	if (p_what == NOTIFICATION_MOUSE_EXIT) {
		hover_field = -1;
		_set_hover_layer(-1);
		queue_redraw();
		return;
	}
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	Ref<Font> font = get_theme_font(SNAME("main"), EditorStringName(EditorFonts));
	int fs = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	if (font.is_null()) {
		return;
	}
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	Color colors[4] = { BOX_MARGIN, BOX_BORDER, BOX_PADDING, BOX_CONTENT };
	for (int i = 0; i < 4; i++) {
		colors[i].a = 0.8;
		draw_rect(layers[i], colors[i]);
	}
	Color text = Color(0.1, 0.1, 0.1);
	const char *names[3] = { "margin", "border", "padding" };
	for (int i = 0; i < 3; i++) {
		draw_string(font, layers[i].position + Point2(4, fs + 1), names[i], HORIZONTAL_ALIGNMENT_LEFT, -1, fs - 2, text);
	}
	if (!valid) {
		return;
	}
	for (int i = 0; i < fields.size(); i++) {
		const Field &f = fields[i];
		if (editable && (i == hover_field || i == edit_field)) {
			draw_rect(f.rect, Color(1, 1, 1, 0.45));
			draw_rect(f.rect, Color(0.1, 0.1, 0.1, 0.6), false, 1);
		}
		if (i == edit_field) {
			continue; // The line edit is over it.
		}
		const Size2 ts = font->get_string_size(f.text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
		draw_string(font, Point2(f.rect.get_center().x - ts.x / 2, f.rect.get_center().y + fs / 2 - 1), f.text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, text);
		if (editable && i != hover_field) {
			draw_line(Point2(f.rect.get_center().x - ts.x / 2, f.rect.get_center().y + fs / 2 + 1), Point2(f.rect.get_center().x + ts.x / 2, f.rect.get_center().y + fs / 2 + 1), Color(0.1, 0.1, 0.1, 0.25), 1);
		}
	}
	const Point2 c = layers[3].get_center();
	const Size2 sep = font->get_string_size("x", HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
	draw_string(font, Point2(c.x - sep.x / 2, c.y + fs / 2 - 1), "x", HORIZONTAL_ALIGNMENT_LEFT, -1, fs, text);
}

void HtmlUIBoxModel::_bind_methods() {
	ADD_SIGNAL(MethodInfo("field_edited", PropertyInfo(Variant::STRING, "property"), PropertyInfo(Variant::STRING, "text")));
	ADD_SIGNAL(MethodInfo("layer_hovered", PropertyInfo(Variant::INT, "layer")));
}

void HtmlUIBoxModel::set_box(const HtmlUIOverlay::Box &p_box) {
	box = p_box;
	valid = true;
	if (edit_field >= 0) {
		_end_edit(false); // A new element, or a new page: what was typed was for the old one.
	}
	queue_redraw();
}

void HtmlUIBoxModel::clear() {
	valid = false;
	hover_field = -1;
	_set_hover_layer(-1);
	if (edit_field >= 0) {
		_end_edit(false);
	}
	queue_redraw();
}

void HtmlUIBoxModel::set_editable(bool p_editable) {
	editable = p_editable;
	queue_redraw();
}

Size2 HtmlUIBoxModel::get_minimum_size() const {
	return Size2(220, 150) * EDSCALE;
}

Control::CursorShape HtmlUIBoxModel::get_cursor_shape(const Point2 &p_pos) const {
	return editable && _field_at(p_pos) >= 0 ? CURSOR_IBEAM : CURSOR_ARROW;
}

int HtmlUIBoxModel::_layer_at(const Point2 &p_point) const {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	for (int i = 3; i >= 0; i--) {
		if (layers[i].has_point(p_point)) {
			return i;
		}
	}
	return -1;
}

void HtmlUIBoxModel::_set_hover_layer(int p_layer) {
	if (p_layer != hover_layer) {
		hover_layer = p_layer;
		emit_signal("layer_hovered", p_layer);
	}
}

void HtmlUIBoxModel::test_hover_layer(const Point2 &p_point) {
	_set_hover_layer(valid ? _layer_at(p_point) : -1);
}

void HtmlUIBoxModel::gui_input(const Ref<InputEvent> &p_event) {
	if (!valid) {
		return;
	}
	Ref<InputEventMouseMotion> hover_motion = p_event;
	if (hover_motion.is_valid()) {
		_set_hover_layer(_layer_at(hover_motion->get_position()));
	}
	if (!editable) {
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		const int f = _field_at(mm->get_position());
		if (f != hover_field) {
			hover_field = f;
			queue_redraw();
		}
		return;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT) {
		const int f = _field_at(mb->get_position());
		if (f >= 0) {
			_begin_edit(f);
			accept_event();
		}
	}
}

void HtmlUIBoxModel::_begin_edit(int p_field) {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	if (p_field < 0 || p_field >= fields.size()) {
		return;
	}
	if (edit_field >= 0) {
		_end_edit(true);
	}
	if (!field_editor) {
		field_editor = memnew(LineEdit);
		field_editor->set_select_all_on_focus(true);
		field_editor->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		field_editor->connect("text_submitted", callable_mp(this, &HtmlUIBoxModel::_editor_submitted));
		field_editor->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIBoxModel::_editor_focus_exited));
		field_editor->connect(SceneStringName(gui_input), callable_mp(this, &HtmlUIBoxModel::_editor_gui_input));
		add_child(field_editor);
	}
	edit_field = p_field;
	edit_original = fields[p_field].text;
	const Rect2 r = fields[p_field].rect.grow(2);
	field_editor->set_position(r.position);
	field_editor->set_size(Size2(MAX(r.size.x, 56 * EDSCALE), r.size.y));
	field_editor->set_text(edit_original);
	field_editor->show();
	if (is_inside_tree()) {
		field_editor->grab_focus();
	}
	field_editor->select_all();
	queue_redraw();
}

void HtmlUIBoxModel::_end_edit(bool p_commit) {
	if (edit_field < 0) {
		return;
	}
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	const int index = edit_field;
	edit_field = -1; // Before anything that can lose focus: the blur must not commit twice.
	const String text = field_editor ? field_editor->get_text() : String();
	if (field_editor) {
		field_editor->hide();
	}
	queue_redraw();
	if (p_commit && index < fields.size() && text != edit_original) {
		emit_signal("field_edited", fields[index].property, text);
	}
}

void HtmlUIBoxModel::_editor_submitted(const String &p_text) {
	_end_edit(true);
}

void HtmlUIBoxModel::_editor_focus_exited() {
	_end_edit(true);
}

void HtmlUIBoxModel::_editor_gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> k = p_event;
	if (k.is_valid() && k->is_pressed() && k->get_keycode() == Key::ESCAPE) {
		_end_edit(false);
		accept_event();
		return;
	}
	if (k.is_valid() && k->is_pressed() && k->get_keycode() == Key::TAB && edit_field >= 0) {
		// Tab commits this field and opens the next one (Shift+Tab the one before), round the box as the fields are drawn, as the
		// dev tools' box model does.
		Rect2 layers[4];
		Vector<Field> fields;
		_layout(layers, fields);
		const int count = fields.size();
		if (count > 1) {
			const int next = (edit_field + (k->is_shift_pressed() ? count - 1 : 1)) % count;
			accept_event();
			_end_edit(true);
			// After the edit has been applied: the page's refresh of the box closes an edit that is open.
			callable_mp(this, &HtmlUIBoxModel::_begin_edit).call_deferred(next);
		}
	}
}

Vector<String> HtmlUIBoxModel::describe_fields() const {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	Vector<String> out;
	for (const Field &f : fields) {
		out.push_back(f.property + "=" + f.text);
	}
	return out;
}

bool HtmlUIBoxModel::get_field_center(const String &p_property, Point2 &r_center) const {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	for (const Field &f : fields) {
		if (f.property == p_property) {
			r_center = f.rect.get_center();
			return true;
		}
	}
	return false;
}

bool HtmlUIBoxModel::test_begin_edit(const String &p_property) {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	for (int i = 0; i < fields.size(); i++) {
		if (fields[i].property == p_property && editable) {
			_begin_edit(i);
			return true;
		}
	}
	return false;
}

void HtmlUIBoxModel::test_type(const String &p_text) {
	if (field_editor && edit_field >= 0) {
		field_editor->set_text(p_text);
	}
}

void HtmlUIBoxModel::test_press_tab(bool p_shift) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_pressed(true);
	k->set_keycode(Key::TAB);
	k->set_shift_pressed(p_shift);
	_editor_gui_input(k);
}

String HtmlUIBoxModel::get_editing_property() const {
	if (edit_field < 0) {
		return String();
	}
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	return edit_field < fields.size() ? fields[edit_field].property : String();
}

bool HtmlUIBoxModel::test_edit(const String &p_property, const String &p_text) {
	Rect2 layers[4];
	Vector<Field> fields;
	_layout(layers, fields);
	for (const Field &f : fields) {
		if (f.property == p_property && editable) {
			emit_signal("field_edited", p_property, p_text);
			return true;
		}
	}
	return false;
}

HtmlUIBoxModel::HtmlUIBoxModel() {
	set_focus_mode(FOCUS_NONE);
}

// ---- Editor ----

namespace {

struct DevicePreset {
	const char *name;
	int w = 0;
	int h = 0;
};
const DevicePreset DEVICES[] = {
	{ "1920 x 1080", 1920, 1080 },
	{ "1280 x 720", 1280, 720 },
	{ "390 x 844 (phone)", 390, 844 },
	{ "Custom", 0, 0 },
};
const int DEVICE_COUNT = 4;

const char *ZOOM_LABELS[] = { "Fit", "25%", "50%", "75%", "100%", "150%", "200%" };
const float ZOOM_VALUES[] = { 0, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
const int ZOOM_COUNT = 7;

const char *EVENT_TYPES[] = { "click", "dblclick", "contextmenu", "mousedown", "mouseup", "mousemove", "mouseover", "mouseout", "mouseenter", "mouseleave", "pointerdown", "pointerup", "pointermove", "wheel", "keydown", "keyup", "focus", "blur", "focusin", "focusout", "input", "change", "submit", "scroll", "transitionend", "animationend", nullptr };

struct PaletteEntry {
	const char *label;
	const char *html;
};
const PaletteEntry PALETTE[] = {
	{ "div", "<div></div>" },
	{ "span", "<span>Text</span>" },
	{ "p", "<p>Text</p>" },
	{ "button", "<button>Button</button>" },
	{ "img", "<img src=\"res://icon.svg\" alt=\"\">" },
	{ "input", "<input type=\"text\">" },
	{ "h1", "<h1>Heading</h1>" },
	{ "h2", "<h2>Heading</h2>" },
	{ "h3", "<h3>Heading</h3>" },
	{ "ul > li", "<ul>\n\t<li>Item</li>\n</ul>" },
	{ "li", "<li>Item</li>" },
	// The form controls and the rest of what a settings screen or a confirm box is made of (task 648). The dialog comes open, so it can be
	// designed: take `open` off for one a script shows with show_modal(). The template repeats once per row of the list its bind:for names.
	{ "check box", "<label><input type=\"checkbox\"> Check box</label>" },
	{ "slider", "<input type=\"range\" min=\"0\" max=\"100\" value=\"50\">" },
	{ "select", "<select>\n\t<option>One</option>\n\t<option>Two</option>\n</select>" },
	{ "textarea", "<textarea rows=\"3\"></textarea>" },
	{ "label", "<label>Label</label>" },
	{ "link", "<a href=\"#\">Link</a>" },
	{ "dialog", "<dialog open aria-label=\"Dialog\">\n\t<p>Message</p>\n\t<button>OK</button>\n</dialog>" },
	{ "template", "<template bind:for=\"item in items\" bind:key=\"item.id\">\n\t<div>{{ item.name }}</div>\n</template>" },
	{ "godot-slot", "<godot-slot name=\"slot\"></godot-slot>" },
};
const int PALETTE_COUNT = sizeof(PALETTE) / sizeof(PALETTE[0]);

// The pieces of the UI kit (kits/game_ui/ui_kit) the designer's palette adds once the project has the kit. They sit here with the elements
// so every snippet the palettes drag into a page is in one table (task 743); the designer reads them through get_kit_palette_*().
const PaletteEntry KIT_PALETTE[] = {
	{ "Panel", "<div class=\"ui-panel\">\n\t<h2 class=\"ui-title\">Panel</h2>\n\t<p>Text</p>\n</div>" },
	{ "Menu", "<nav class=\"ui-menu\">\n\t<button class=\"primary\">Play</button>\n\t<button>Options</button>\n\t<button class=\"danger\">Quit</button>\n</nav>" },
	{ "Button", "<button class=\"primary\">Button</button>" },
	{ "Danger button", "<button class=\"danger\">Delete</button>" },
	{ "Setting row", "<label class=\"ui-row\"><span class=\"ui-row-label\">Setting</span><span class=\"ui-row-control\"><input type=\"checkbox\"></span></label>" },
	{ "Badge", "<span class=\"ui-badge\">New</span>" },
	{ "Title", "<h1 class=\"ui-title\">Title</h1>" },
	{ "Subtitle", "<p class=\"ui-subtitle\">Subtitle</p>" },
	{ "Meter", "<ui-meter label=\"Health\" kind=\"health\" value=\"80\" max=\"100\"></ui-meter>" },
};
const int KIT_PALETTE_COUNT = sizeof(KIT_PALETTE) / sizeof(KIT_PALETTE[0]);

String _identifier_part(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		char32_t c = p_text[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		out += ok ? String::chr(c) : String("_");
	}
	return out;
}

String _simplify_whitespace(const String &p_text) {
	String out;
	bool space = false;
	for (int i = 0; i < p_text.length(); i++) {
		if (HtmlUI::SourceText::is_space(p_text[i])) {
			space = !out.is_empty();
		} else {
			if (space) {
				out += " ";
				space = false;
			}
			out += String::chr(p_text[i]);
		}
	}
	return out;
}

} // namespace

void HtmlUIEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_file_text", "path", "text"), &HtmlUIEditor::set_file_text);
	ClassDB::bind_method(D_METHOD("set_files_text", "texts"), &HtmlUIEditor::set_files_text);
	ClassDB::bind_method(D_METHOD("set_matrix_active", "active"), &HtmlUIEditor::set_matrix_active);
	ClassDB::bind_method(D_METHOD("is_matrix_active"), &HtmlUIEditor::is_matrix_active);
	ClassDB::bind_method(D_METHOD("get_matrix_report"), &HtmlUIEditor::get_matrix_report);
	ClassDB::bind_method(D_METHOD("reload_matrix"), &HtmlUIEditor::reload_matrix);
	ClassDB::bind_method(D_METHOD("apply_matrix_preset", "name"), &HtmlUIEditor::apply_matrix_preset);
	ClassDB::bind_method(D_METHOD("apply_step", "targets", "bases"), &HtmlUIEditor::apply_step);
	ClassDB::bind_method(D_METHOD("create_files", "files"), &HtmlUIEditor::create_files);
	ClassDB::bind_method(D_METHOD("delete_files", "paths"), &HtmlUIEditor::delete_files);
	ClassDB::bind_method(D_METHOD("extract_component", "tag"), &HtmlUIEditor::extract_component);
	ClassDB::bind_method(D_METHOD("get_extract_suggestion"), &HtmlUIEditor::get_extract_suggestion);
	ClassDB::bind_method(D_METHOD("get_tokens_pane"), &HtmlUIEditor::get_tokens_pane);
	ClassDB::bind_method(D_METHOD("has_unsaved_source"), &HtmlUIEditor::has_unsaved_source);
	ClassDB::bind_method(D_METHOD("has_external_clash"), &HtmlUIEditor::has_external_clash);
	ClassDB::bind_method(D_METHOD("resolve_external_clash", "keep_mine"), &HtmlUIEditor::resolve_external_clash);
	ClassDB::bind_method(D_METHOD("show_external_differences", "show"), &HtmlUIEditor::show_external_differences);
	ClassDB::bind_method(D_METHOD("ask_external_clash_again"), &HtmlUIEditor::ask_external_clash_again);
	ClassDB::bind_method(D_METHOD("get_external_differences"), &HtmlUIEditor::get_external_differences);
	ClassDB::bind_method(D_METHOD("get_preview_state"), &HtmlUIEditor::get_preview_state);
	ClassDB::bind_method(D_METHOD("test_style_edit", "op", "selector", "property", "value"), &HtmlUIEditor::test_style_edit);
	ClassDB::bind_method(D_METHOD("test_describe_styles"), &HtmlUIEditor::test_describe_styles);
	ClassDB::bind_method(D_METHOD("get_designer_state"), &HtmlUIEditor::get_designer_state);
	ClassDB::bind_method(D_METHOD("get_command_report"), &HtmlUIEditor::get_command_report);
	ClassDB::bind_method(D_METHOD("run_command", "id"), &HtmlUIEditor::run_command);
	ClassDB::bind_method(D_METHOD("get_command_unavailable", "id"), &HtmlUIEditor::get_command_unavailable);
	ClassDB::bind_method(D_METHOD("get_context_menu"), &HtmlUIEditor::get_context_menu);
	ClassDB::bind_method(D_METHOD("get_elements_dock"), &HtmlUIEditor::get_elements_dock);
	ClassDB::bind_method(D_METHOD("get_element_properties"), &HtmlUIEditor::get_element_properties);
	ClassDB::bind_method(D_METHOD("get_source_dock"), &HtmlUIEditor::get_source_dock);
	ClassDB::bind_method(D_METHOD("get_styles_dock"), &HtmlUIEditor::get_styles_dock);
	ClassDB::bind_method(D_METHOD("get_tabs"), &HtmlUIEditor::get_tabs);
	ClassDB::bind_method(D_METHOD("is_source_shown"), &HtmlUIEditor::is_source_shown);
	ClassDB::bind_method(D_METHOD("is_styles_shown"), &HtmlUIEditor::is_styles_shown);
	ClassDB::bind_method(D_METHOD("show_source", "show"), &HtmlUIEditor::show_source, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("show_styles", "show"), &HtmlUIEditor::show_styles, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("is_source_floating"), &HtmlUIEditor::is_source_floating);
	ClassDB::bind_method(D_METHOD("get_source_position"), &HtmlUIEditor::get_source_position);
	ClassDB::bind_method(D_METHOD("get_dom_tree"), &HtmlUIEditor::get_dom_tree);
	ClassDB::bind_method(D_METHOD("get_dom_filter"), &HtmlUIEditor::get_dom_filter);
	ClassDB::bind_method(D_METHOD("get_layout_state"), &HtmlUIEditor::get_layout_state);
	ClassDB::bind_method(D_METHOD("test_layout_toggle", "node", "on"), &HtmlUIEditor::test_layout_toggle);
	ClassDB::bind_method(D_METHOD("test_refresh_layout"), &HtmlUIEditor::test_refresh_layout);
}

HtmlUIEditor::HtmlUIEditor() {
	set_name(TTRC("UI"));
	set_icon_name("Control");
	set_available_layouts(EditorDock::DOCK_LAYOUT_MAIN_SCREEN | EditorDock::DOCK_LAYOUT_FLOATING);
	set_default_slot(EditorDock::DOCK_SLOT_MAIN_SCREEN);
	cdp = memnew(HtmlUICdp(this));
	elements_dock = memnew(HtmlUIElementsDock);
	source_dock = memnew(HtmlUISourceDock);
	styles_dock = memnew(HtmlUIStylesDock);
	elements_dock_id = elements_dock->get_instance_id();
	source_dock_id = source_dock->get_instance_id();
	styles_dock_id = styles_dock->get_instance_id();
	element_properties = memnew(HtmlUIElementProperties);
	element_properties->set_host(this);
	_build_ui();
	set_process_shortcut_input(true);
	if (!active_editor) {
		active_editor = this;
	}
}

HtmlUIEditor::~HtmlUIEditor() {
	if (element_properties) {
		// The Inspector must not be left holding what is about to go.
		if (InspectorDock::get_singleton() && InspectorDock::get_inspector_singleton()->get_edited_object() == element_properties) {
			InspectorDock::get_inspector_singleton()->edit(nullptr);
		}
		memdelete(element_properties);
		element_properties = nullptr;
	}
}

void HtmlUIEditor::_build_ui() {
	VBoxContainer *root = memnew(VBoxContainer);
	root->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	add_child(root);

	// Toolbar.
	// A flow, so a narrow window wraps the toolbar instead of making the whole screen wider than the window.
	HFlowContainer *bar = memnew(HFlowContainer);
	root->add_child(bar);
	file_label = memnew(Label);
	file_label->set_text(TTR("No HTML document open. Open an .html file to edit it here."));
	file_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	file_label->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	file_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	bar->add_child(file_label);
	create_button = memnew(Button);
	create_button->set_text(TTR("Create HTML Page..."));
	create_button->set_tooltip_text(TTR("Make a new .html page and its style sheet for the HtmlView selected in the Scene dock (or a page of its own when none is selected), and open it here."));
	create_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_create_pressed));
	bar->add_child(create_button);
	unsaved_label = memnew(Label);
	unsaved_label->set_text(TTR("Unsaved"));
	unsaved_label->set_tooltip_text(TTR("The Source view holds typing that is not saved yet. It saves a moment after you stop typing, and at once when you save the project, run it or open another file."));
	unsaved_label->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	unsaved_label->add_theme_color_override(SceneStringName(font_color), Color(1, 0.8, 0.4));
	unsaved_label->hide();
	bar->add_child(unsaved_label);
	clash_button = memnew(Button);
	clash_button->set_text(TTR("Choose which text to keep..."));
	clash_button->set_tooltip_text(TTR("The file changed on disk in the same lines you typed. Nothing is written until you choose."));
	clash_button->hide();
	clash_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_reopen_external_clash));
	bar->add_child(clash_button);

	// The tools come first, as icons with their keys in the tooltips (the 2D screen's way): pick an element, design on the canvas, move and resize,
	// snap. Source and the cascade are not here: they are tabs of the bottom panel (task 733), one key or one click away.
	pick_button = memnew(Button);
	pick_button->set_name("PickTool");
	pick_button->set_toggle_mode(true);
	pick_button->set_theme_type_variation("FlatButton");
	pick_button->set_accessibility_name(TTRC("Pick Element"));
	pick_button->set_tooltip_text(TTR("Pick Element: point at an element of the preview to see its box model and name, click it to select it here and in the source. Esc cancels."));
	pick_button->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIEditor::_pick_toggled));
	bar->add_child(pick_button);
	tools = memnew(HtmlUIEditorTools(this));
	designer = memnew(HtmlUIDesigner(this));
	designer->build_toolbar(bar);
	tools->build_toolbar(bar);
	bar->add_child(memnew(VSeparator));

	device_option = memnew(OptionButton);
	for (int i = 0; i < DEVICE_COUNT; i++) {
		device_option->add_item(DEVICES[i].name, i);
	}
	device_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIEditor::_device_selected));
	bar->add_child(device_option);

	width_spin = memnew(SpinBox);
	width_spin->set_min(64);
	width_spin->set_max(8192);
	width_spin->set_value(1280);
	width_spin->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIEditor::_size_changed));
	bar->add_child(width_spin);
	Label *times = memnew(Label);
	times->set_text("x");
	bar->add_child(times);
	height_spin = memnew(SpinBox);
	height_spin->set_min(64);
	height_spin->set_max(8192);
	height_spin->set_value(720);
	height_spin->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIEditor::_size_changed));
	bar->add_child(height_spin);

	zoom_option = memnew(OptionButton);
	for (int i = 0; i < ZOOM_COUNT; i++) {
		zoom_option->add_item(ZOOM_LABELS[i], i);
	}
	zoom_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIEditor::_zoom_selected));
	bar->add_child(zoom_option);
	device_option->select(1);

	matrix_button = memnew(Button);
	matrix_button->set_name("MatrixTool");
	matrix_button->set_text(TTR("Matrix"));
	matrix_button->set_toggle_mode(true);
	matrix_button->set_tooltip_text(TTR("Preview Matrix: the page at several sizes, themes, languages, text sizes and states at once. Click in any cell to select the element in all of them."));
	matrix_button->set_theme_type_variation("FlatButton");
	matrix_button->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIEditor::set_matrix_active));
	bar->add_child(matrix_button);

	page_option = memnew(OptionButton);
	page_option->set_tooltip_text(TTR("The page the preview shows while a style sheet is edited. Pages that link the sheet come first."));
	page_option->set_fit_to_longest_item(false);
	page_option->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	page_option->hide();
	page_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIEditor::_page_selected));
	bar->add_child(page_option);

	// The page is the whole screen under the bar. The element tree is the HTML dock below Scene (html_ui_elements_dock.h), the properties are in
	// the Inspector, Source and the cascade are the bottom panel's tabs (html_ui_bottom_docks.h).
	// The element tree and the Elements list are not on this screen: they are in the HTML dock below Scene (html_ui_elements_dock.h), so the
	// page gets the whole width. Built here because the tree is the screen's: its selection, drops and menus.
	VSplitContainer *left = memnew(VSplitContainer);
	left->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	elements_dock->add_child(left);

	VBoxContainer *dom_box = memnew(VBoxContainer);
	dom_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	dom_box->set_stretch_ratio(3); // The tree is what the dock is for; the Elements list under it takes the smaller part.
	left->add_child(dom_box);
	HBoxContainer *dom_top = memnew(HBoxContainer);
	dom_box->add_child(dom_top);
	dom_add_button = memnew(Button);
	dom_add_button->set_theme_type_variation("FlatButton");
	dom_add_button->set_accessibility_name(TTRC("Add Element"));
	dom_add_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_cmd_ask_element));
	dom_top->add_child(dom_add_button);
	dom_filter = memnew(LineEdit);
	dom_filter->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	dom_filter->set_placeholder(TTR("Filter Elements"));
	dom_filter->set_accessibility_name(TTRC("Filter Elements"));
	dom_filter->set_tooltip_text(TTR("Shows the elements whose tag, id or class contains this text, and the elements around them."));
	dom_filter->set_clear_button_enabled(true);
	dom_filter->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUIEditor::_dom_filter_changed));
	dom_top->add_child(dom_filter);
	dom_empty = memnew(Label);
	dom_empty->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	dom_empty->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	dom_empty->set_text(TTR("Open an HTML page, or select an HtmlView in the Scene dock, to see its elements here."));
	dom_box->add_child(dom_empty);
	dom_tree = memnew(Tree);
	dom_tree->set_hide_root(true);
	dom_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	dom_tree->set_drop_mode_flags(Tree::DROP_MODE_ON_ITEM | Tree::DROP_MODE_INBETWEEN);
	dom_tree->set_drag_forwarding(callable_mp(this, &HtmlUIEditor::_dom_get_drag_data).bind(dom_tree), callable_mp(this, &HtmlUIEditor::_dom_can_drop_data).bind(dom_tree), callable_mp(this, &HtmlUIEditor::_dom_drop_data).bind(dom_tree));
	dom_tree->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIEditor::_dom_item_selected));
	dom_tree->connect(SceneStringName(gui_input), callable_mp(this, &HtmlUIEditor::_dom_tree_gui_input));
	dom_tree->connect(SceneStringName(mouse_exited), callable_mp(this, &HtmlUIEditor::_show_hover).bind(-1));
	dom_box->add_child(dom_tree);
	HBoxContainer *dom_buttons = memnew(HBoxContainer);
	dom_box->add_child(dom_buttons);
	const String dom_actions[4] = { TTR("Delete"), TTR("Duplicate"), TTR("Up"), TTR("Down") };
	for (int i = 0; i < 4; i++) {
		Button *b = memnew(Button);
		b->set_text(dom_actions[i]);
		b->set_flat(true);
		dom_buttons->add_child(b);
		if (i == 0) {
			b->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_delete_selected));
		} else if (i == 1) {
			b->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_duplicate_selected));
		} else {
			b->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_move_selected).bind(i == 2 ? -1 : 1));
		}
	}

	VBoxContainer *palette_box = memnew(VBoxContainer);
	palette_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	palette_box->set_stretch_ratio(1);
	left->add_child(palette_box);
	Label *palette_title = memnew(Label);
	palette_title->set_text(TTR("Elements"));
	palette_box->add_child(palette_title);
	palette = memnew(ItemList);
	palette->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	for (int i = 0; i < PALETTE_COUNT; i++) {
		palette->add_item(PALETTE[i].label);
	}
	palette->connect("item_activated", callable_mp(this, &HtmlUIEditor::_palette_activated));
	palette->set_drag_forwarding(callable_mp(this, &HtmlUIEditor::_palette_get_drag_data).bind(palette), Callable(), Callable());
	palette_box->add_child(palette);
	HBoxContainer *palette_buttons = memnew(HBoxContainer);
	palette_box->add_child(palette_buttons);
	Button *inside = memnew(Button);
	inside->set_text(TTR("Insert inside"));
	inside->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_palette_insert).bind(true));
	palette_buttons->add_child(inside);
	Button *after = memnew(Button);
	after->set_text(TTR("Insert after"));
	after->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_palette_insert).bind(false));
	palette_buttons->add_child(after);

	// The page: the whole of the screen under the bar. The scroll bars only show when the page at its zoom is bigger than the room.
	preview_scroll = memnew(ScrollContainer);
	preview_scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	preview_scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	preview_scroll->set_custom_minimum_size(Size2(200, 160) * EDSCALE);
	preview_scroll->connect(SceneStringName(resized), callable_mp(this, &HtmlUIEditor::_preview_resized));
	root->add_child(preview_scroll);
	matrix = memnew(HtmlUIMatrix(this));
	matrix->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	matrix->hide();
	root->add_child(matrix);

	holder = memnew(Control);
	holder->set_clip_contents(true);
	preview_scroll->add_child(holder);
	stage = memnew(Control);
	stage->set_clip_contents(true);
	holder->add_child(stage);

	Object *view_object = ClassDB::class_exists("HtmlView") ? ClassDB::instantiate("HtmlView") : nullptr;
	view = Object::cast_to<Control>(view_object);
	if (view) {
		// Top-left anchors, sized by _update_stage_size(): with full-rect anchors the scaled stage makes Godot resolve the size
		// as stage size / scale, so the page was laid out far wider than the device size and cut off at the right.
		view->set_anchors_and_offsets_preset(Control::PRESET_TOP_LEFT);
		// A click in the preview selects an element: the page's own on:<type> handlers must not run (and warn that the
		// editor has no such method).
		view->set("script_handlers_enabled", false);
		// Data bindings have no model here: with an `html-sample-model` script block they show that, without one the page
		// keeps its static content, and a binding that cannot be read is no warning (see "Data binding" in DESIGN.md).
		view->set("bind_preview", true);
		stage->add_child(view);
		view->connect("html_event", callable_mp(this, &HtmlUIEditor::_on_html_event));
		view->connect(SceneStringName(gui_input), callable_mp(this, &HtmlUIEditor::_page_gui_input));
	} else {
		if (view_object) {
			memdelete(view_object);
		}
		preview_message = memnew(Label);
		preview_message->set_text(TTR("The HtmlView class is not available in this build, so there is no live preview."));
		stage->add_child(preview_message);
	}
	overlay = memnew(HtmlUIOverlay);
	overlay->set_anchors_and_offsets_preset(Control::PRESET_TOP_LEFT);
	stage->add_child(overlay);
	// The grid and flex overlays of the Layout pane lie over the selected element's box, so their labels stay legible.
	layout_overlay = memnew(HtmlUILayoutOverlay);
	layout_overlay->set_anchors_and_offsets_preset(Control::PRESET_TOP_LEFT);
	stage->add_child(layout_overlay);
	tools->build_overlay(stage);
	designer->build_overlay(stage);

	// The Source dock: a header (which file the view holds and the editor's menus) over the code editor and its find bar. The file menu is
	// hidden until the page links a style sheet.
	VBoxContainer *source_box = memnew(VBoxContainer);
	source_dock->add_child(source_box);
	source_header = memnew(HBoxContainer);
	source_box->add_child(source_header);
	file_option = memnew(OptionButton);
	file_option->set_tooltip_text(TTR("The file the source shows: this page, or a style sheet it links. The preview stays on the page."));
	file_option->set_fit_to_longest_item(false);
	file_option->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	file_option->hide();
	file_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIEditor::_file_selected));
	source_header->add_child(file_option);
	source_position = memnew(Label);
	source_position->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	source_position->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	source_position->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
	source_header->add_child(source_position);
	source_pages = memnew(VBoxContainer);
	source_pages->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	source_pages->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	source_box->add_child(source_pages);
	if (HtmlSourceEditor::is_available()) {
		// The code editor's status bar says where the caret is: one place for it.
		source_position->set_modulate(Color(1, 1, 1, 0));
		find_bar = memnew(FindReplaceBar);
		find_bar->hide();
		source_box->add_child(find_bar);
	}
	_show_code_buffer("res://source.html", "res://source.html", String());

	source_timer = memnew(Timer);
	source_timer->set_one_shot(true);
	source_timer->set_wait_time(1.0);
	source_timer->connect("timeout", callable_mp(this, &HtmlUIEditor::_save_timeout));
	add_child(source_timer);
	preview_timer = memnew(Timer);
	preview_timer->set_one_shot(true);
	preview_timer->set_wait_time(0.1);
	preview_timer->connect("timeout", callable_mp(this, &HtmlUIEditor::_preview_timeout));
	add_child(preview_timer);
	caret_timer = memnew(Timer);
	caret_timer->set_one_shot(true);
	caret_timer->set_wait_time(0.06);
	caret_timer->connect("timeout", callable_mp(this, &HtmlUIEditor::_sync_from_caret));
	add_child(caret_timer);

	// The cascade: the Styles dock of the bottom panel holds these tabs. What a page of them needs scrolls (every page sits in a scroll
	// container, _wrap_tab_pages), so a tab never makes the dock, the bottom panel or the editor taller or wider than its room.
	tabs = memnew(TabContainer);
	tabs->set_custom_minimum_size(Size2(0, 0));
	styles_dock->add_child(tabs);

	// Styles: the rules on the left (they are wide and short, the shape of the bottom panel), the box model on the right.
	HSplitContainer *styles_box = memnew(HSplitContainer);
	styles_box->set_name(TTR("Styles"));
	tabs->add_child(styles_box);
	styles_pane = memnew(HtmlUIStylesPane);
	styles_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	styles_pane->connect("style_op", callable_mp(this, &HtmlUIEditor::_style_op));
	styles_pane->connect("source_requested", callable_mp(this, &HtmlUIEditor::_source_requested));
	styles_pane->connect("forced_state_changed", callable_mp(this, &HtmlUIEditor::_forced_state_changed));
	styles_pane->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	styles_box->add_child(styles_pane);
	box_model = memnew(HtmlUIBoxModel);
	box_model->set_editable(true);
	box_model->connect("field_edited", callable_mp(this, &HtmlUIEditor::_box_edit));
	box_model->connect("layer_hovered", callable_mp(overlay, &HtmlUIOverlay::set_highlight_layer));
	styles_box->add_child(box_model);

	VBoxContainer *computed_box = memnew(VBoxContainer);
	computed_box->set_name(TTR("Computed"));
	tabs->add_child(computed_box);
	computed_pane = memnew(HtmlUIComputedPane);
	computed_pane->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	computed_pane->connect("rule_requested", callable_mp(this, &HtmlUIEditor::_computed_rule_requested));
	computed_box->add_child(computed_pane);

	layout_pane = memnew(HtmlUILayoutPane);
	layout_pane->set_name(TTR("Layout"));
	layout_pane->connect("overlays_changed", callable_mp(this, &HtmlUIEditor::_layout_overlays_changed));
	layout_pane->connect("reveal_requested", callable_mp(this, &HtmlUIEditor::_layout_reveal));
	layout_pane->get_box_model()->connect("field_edited", callable_mp(this, &HtmlUIEditor::_box_edit));
	layout_pane->get_box_model()->connect("layer_hovered", callable_mp(overlay, &HtmlUIOverlay::set_highlight_layer));
	layout_pane->connect(SceneStringName(visibility_changed), callable_mp(this, &HtmlUIEditor::_refresh_layout).bind(false));
	tabs->add_child(layout_pane);

	changes_pane = memnew(HtmlUIChangesPane);
	changes_pane->set_name(TTR("Changes"));
	changes_pane->connect("revert_requested", callable_mp(this, &HtmlUIEditor::_revert_changes));
	tabs->add_child(changes_pane);

	VBoxContainer *attr_box = memnew(VBoxContainer);
	attr_box->set_name(TTR("Attributes"));
	tabs->add_child(attr_box);
	element_text = memnew(LineEdit);
	element_text->set_placeholder(TTR("Text content"));
	element_text->connect("text_submitted", callable_mp(this, &HtmlUIEditor::_element_text_submitted));
	attr_box->add_child(element_text);
	attributes_tree = memnew(Tree);
	attributes_tree->set_columns(2);
	attributes_tree->set_hide_root(true);
	attributes_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	attributes_tree->connect("item_edited", callable_mp(this, &HtmlUIEditor::_attributes_item_edited));
	attributes_tree->connect("button_clicked", callable_mp(this, &HtmlUIEditor::_attributes_button));
	attr_box->add_child(attributes_tree);
	HBoxContainer *new_attr = memnew(HBoxContainer);
	attr_box->add_child(new_attr);
	new_attribute_name = memnew(LineEdit);
	new_attribute_name->set_placeholder(TTR("attribute"));
	new_attribute_name->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	new_attr->add_child(new_attribute_name);
	new_attribute_value = memnew(LineEdit);
	new_attribute_value->set_placeholder(TTR("value"));
	new_attribute_value->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	new_attribute_value->connect("text_submitted", callable_mp(this, &HtmlUIEditor::_attribute_add).unbind(1));
	new_attr->add_child(new_attribute_value);
	Button *add_attr = memnew(Button);
	add_attr->set_text(TTR("Add"));
	add_attr->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_attribute_add));
	new_attr->add_child(add_attr);

	VBoxContainer *events_box = memnew(VBoxContainer);
	events_box->set_name(TTR("Events"));
	tabs->add_child(events_box);
	events_tree = memnew(Tree);
	events_tree->set_columns(3);
	events_tree->set_hide_root(true);
	events_tree->set_column_expand(2, false);
	events_tree->set_column_expand_ratio(0, 2);
	events_tree->set_column_expand_ratio(1, 3);
	events_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	events_tree->connect("button_clicked", callable_mp(this, &HtmlUIEditor::_events_button));
	events_tree->connect("item_edited", callable_mp(this, &HtmlUIEditor::_events_item_edited));
	events_box->add_child(events_tree);
	Label *events_hint = memnew(Label);
	events_hint->set_text(TTR("Connect writes on:<type>=\"_on_<id>_<type>\" and adds the method to the script of the scene's HtmlView."));
	events_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	events_box->add_child(events_hint);

	tools->build_tabs(tabs);
	designer->build_tabs(tabs);
	VBoxContainer *audit_box = memnew(VBoxContainer);
	audit_box->set_name(TTR("Accessibility"));
	tabs->add_child(audit_box);
	Button *audit_button = memnew(Button);
	audit_button->set_text(TTR("Audit"));
	audit_button->set_tooltip_text(TTR("Lists targets under 24 px, low contrast text, images and controls without a name and elements a gamepad cannot reach. Select an entry to select its element."));
	audit_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIEditor::_audit_run));
	audit_box->add_child(audit_button);
	audit_list = memnew(ItemList);
	audit_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	audit_list->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	audit_list->connect("item_selected", callable_mp(this, &HtmlUIEditor::_audit_selected));
	audit_box->add_child(audit_list);

	tokens_pane = memnew(HtmlUITokensPane);
	tokens_pane->connect("token_edited", callable_mp(this, &HtmlUIEditor::_token_edited));
	tokens_pane->connect("import_requested", callable_mp_static(&HtmlUITokensImportDialog::show_dialog));
	tabs->add_child(tokens_pane);

	_wrap_tab_pages();
	// The Attributes tab is what the Inspector shows now (task 731: the selected element's id, classes, text, styles and every raw
	// attribute, with the same undo steps). The controls stay, hidden, so nothing that reaches them is lost, but the tab is not offered.
	{
		const int attributes_tab = tabs->get_tab_idx_from_control(Object::cast_to<Control>(attributes_tree->get_parent()->get_parent()));
		if (attributes_tab >= 0) {
			tabs->set_tab_hidden(attributes_tab, true);
		}
	}

	status_label = memnew(Label);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	root->add_child(status_label);

	_update_stage_size();
}

void HtmlUIEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PREDELETE: {
			if (active_editor == this) {
				active_editor = nullptr;
			}
			if (cdp) {
				memdelete(cdp);
				cdp = nullptr;
			}
			if (designer) {
				memdelete(designer);
				designer = nullptr;
			}
			if (tools) {
				memdelete(tools);
				tools = nullptr;
			}
			// A dock belongs to the dock manager once it has one (open or closed, it has a parent); one it never had (a screen made
			// without an editor, in the tests) is ours to free. The editor can have freed them already.
			const auto free_unowned = [](ObjectID p_id) {
				Node *dock = Object::cast_to<Node>(ObjectDB::get_instance(p_id));
				if (dock && !dock->get_parent()) {
					memdelete(dock);
				}
			};
			free_unowned(elements_dock_id);
			free_unowned(source_dock_id);
			free_unowned(styles_dock_id);
			elements_dock = nullptr;
			source_dock = nullptr;
			styles_dock = nullptr;
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			if (dom_add_button) {
				dom_add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			}
			// The tools of the bar are icons (the 2D screen's way), each with its key in the tooltip.
			const auto icon = [this](Control *p_tool, const StringName &p_icon) {
				Button *b = Object::cast_to<Button>(p_tool);
				if (b) {
					b->set_button_icon(get_editor_theme_icon(p_icon));
				}
			};
			icon(pick_button, SNAME("ColorPick"));
			if (designer) {
				icon(designer->get_toggle(), SNAME("ToolSelect"));
			}
			if (tools) {
				icon(tools->get_edit_toggle(), SNAME("ToolMove"));
				icon(tools->get_snap_check(), SNAME("Snap"));
			}
		} break;
		case NOTIFICATION_READY: {
			if (EditorFileSystem::get_singleton()) {
				EditorFileSystem::get_singleton()->connect("resources_reload", callable_mp(this, &HtmlUIEditor::_file_changed_on_disk));
			}
			// A script's set_setting() does not send NOTIFICATION_EDITOR_SETTINGS_CHANGED (only the settings dialog does): the signal is on every change.
			if (EditorSettings::get_singleton()) {
				EditorSettings::get_singleton()->connect("settings_changed", callable_mp(this, &HtmlUIEditor::_devtools_settings_changed));
				EditorSettings::get_singleton()->connect("settings_changed", callable_mp(this, &HtmlUIEditor::_source_settings_changed));
			}
			cdp->settings_changed();
		} break;
		case NOTIFICATION_PROCESS: {
			// Only while the DevTools listener is on: the setting off means no process at all.
			cdp->poll();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				_update_command_tooltips();
				// The tree is a tab with FileSystem, which is the tab that is showing: when this screen comes up, bring the tree's tab up
				// with it (an open dock only; one the user closed or floated stays as it is).
				if (elements_dock && elements_dock->is_dock_open() && EditorDockManager::get_singleton()) {
					elements_dock->make_visible();
				}
			}
		} break;
	}
}

// ---- The Source view's editors (task 404) ----

String HtmlUIEditor::_code_key(const String &p_path) const {
	// Text of a resource has a made up path that two resources can share: each keeps its own editor and undo history.
	HashMap<String, Ref<Resource>>::ConstIterator it = inline_files.find(p_path);
	return it && it->value.is_valid() ? vformat("%s#%d", p_path, it->value->get_instance_id()) : p_path;
}

void HtmlUIEditor::_connect_code_edit() {
	code_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	code_edit->set_custom_minimum_size(Size2(160, 100) * EDSCALE);
	code_edit->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUIEditor::_code_text_changed));
	code_edit->connect("caret_changed", callable_mp(this, &HtmlUIEditor::_caret_moved));
	code_edit->connect(SceneStringName(focus_entered), callable_mp(this, &HtmlUIEditor::_source_focused));
	// The preview follows the code editor's own analysis: it never analyses the text again.
	html_code_editor->connect("document_changed", callable_mp(this, &HtmlUIEditor::_code_document_changed));
}

void HtmlUIEditor::_show_code_buffer(const String &p_key, const String &p_path, const String &p_text) {
	bool fresh = false;
	if (HtmlSourceEditor::is_available()) {
		HtmlSourceEditor **found = source_editors.getptr(p_key);
		HtmlSourceEditor *page = found ? *found : nullptr;
		if (!page) {
			fresh = true;
			page = memnew(HtmlSourceEditor);
			page->set_v_size_flags(Control::SIZE_EXPAND_FILL);
			source_pages->add_child(page);
			page->setup(p_path);
			source_editors[p_key] = page;
			code_edit = page->get_code_edit();
			html_code_editor = page->get_html_code_editor();
			_connect_code_edit();
			// After the HTML and CSS editor's own key handling, which was connected first.
			code_edit->connect(SceneStringName(gui_input), callable_mp(this, &HtmlUIEditor::_source_gui_input));
			page->get_code_editor()->connect("zoomed", callable_mp(this, &HtmlUIEditor::_source_zoomed));
		}
		if (source_editor && source_editor != page) {
			source_editor->hide();
			source_editor->get_html_code_editor()->release_buffer();
		}
		source_editor = page;
		page->show();
		code_edit = page->get_code_edit();
		html_code_editor = page->get_html_code_editor();
		page->set_find_replace_bar(find_bar);
		// The menus are made with the first file: the HTML commands' shortcuts are not registered yet while the screen is built.
		if (!source_menus && p_key != "res://source.html") {
			source_menus = page->create_edit_menu(nullptr);
			source_header->add_child(source_menus);
			source_header->move_child(source_menus, file_option->get_index() + 1);
			for (int i = 0; i < source_menus->get_child_count(); i++) {
				MenuButton *button = Object::cast_to<MenuButton>(source_menus->get_child(i));
				if (button) {
					button->get_popup()->connect("about_to_popup", callable_mp(this, &HtmlUIEditor::_source_menu_popup).bind(button));
				}
			}
		}
		if (source_menus) {
			page->take_menus(Object::cast_to<ScriptEditorBase::EditMenusBase>(source_menus));
		}
		page->get_code_editor()->set_zoom_factor(source_zoom);
	} else if (!code_edit) {
		fresh = true;
		code_edit = memnew(CodeEdit);
		code_edit->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		code_edit->set_draw_line_numbers(true);
		code_edit->set_indent_size(4);
		code_edit->set_auto_indent_enabled(true);
		source_pages->add_child(code_edit);
		html_code_editor = HtmlCodeEditor::attach(code_edit, p_path);
		// A bare CodeEdit has no menus: its context menu gets the comment, match, folding and reformat commands.
		html_code_editor->add_context_menu_entries();
		_connect_code_edit();
	}
	const bool other_file = p_key != source_key;
	source_key = p_key;
	html_code_editor->set_path(p_path);
	if (code_edit->get_text() != p_text) {
		code_edit->set_text(p_text);
	}
	// Undo must not reach back to nothing, or (with the one plain CodeEdit) into another file's text.
	if (fresh || (other_file && !source_editor)) {
		code_edit->clear_undo_history();
	}
}

void HtmlUIEditor::_source_gui_input(const Ref<InputEvent> &p_event) {
	if (!source_editor || code_edit->get_viewport()->is_input_handled()) {
		return;
	}
	if (source_editor->handle_shortcut(p_event, Object::cast_to<ScriptEditorBase::EditMenusBase>(source_menus))) {
		code_edit->accept_event();
	}
}

void HtmlUIEditor::_source_focused() {
	// Deferred: writing a file can hand the focus back while the write is still under way.
	callable_mp(this, &HtmlUIEditor::_refresh_from_outside).call_deferred();
}

// The script editor's tab of the same file holds the one unsaved copy: what was typed there is here when the Source view is used again.
void HtmlUIEditor::_refresh_from_outside() {
	if (updating_ui || code_path.is_empty() || !external_file.is_empty() || !(inline_files.has(code_path) || FileAccess::exists(code_path))) {
		return;
	}
	PackedStringArray files;
	files.push_back(code_path);
	_file_changed_on_disk(files);
}

// The dock is at the foot of the window: a menu opened under its button would be a short strip that scrolls. It opens upwards there.
void HtmlUIEditor::_source_menu_popup(MenuButton *p_button) {
	PopupMenu *popup = p_button->get_popup();
	const Rect2 button = p_button->get_screen_rect();
	const Rect2i screen = DisplayServer::get_singleton()->screen_get_usable_rect(p_button->get_window()->get_current_screen());
	const int height = popup->get_contents_minimum_size().y;
	const int below = screen.get_end().y - button.get_end().y;
	const int above = button.position.y - screen.position.y;
	if (!screen.has_area() || height <= below || above <= below) {
		return;
	}
	const int fits = MIN(height, above);
	popup->set_max_size(Size2i(RS::get_singleton()->get_maximum_viewport_size().width, fits));
	popup->set_position(Point2i(popup->get_position().x, button.position.y - fits));
	popup->set_size(Size2i(popup->get_size().x, fits));
}

void HtmlUIEditor::_source_zoomed(float p_zoom) {
	source_zoom = p_zoom;
}

void HtmlUIEditor::_source_settings_changed() {
	const EditorSettings *settings = EditorSettings::get_singleton();
	if (!settings->check_changed_settings_in_group("text_editor") && !settings->check_changed_settings_in_group("interface/editor/fonts")) {
		return;
	}
	for (const KeyValue<String, HtmlSourceEditor *> &kv : source_editors) {
		kv.value->update_settings();
	}
}

void HtmlUIEditor::_devtools_settings_changed() {
	if (cdp) {
		cdp->settings_changed();
	}
}

void HtmlUIEditor::_show_status(const String &p_message, bool p_error) {
	status_label->set_text(p_message);
	status_label->add_theme_color_override(SceneStringName(font_color), p_error ? Color(1, 0.45, 0.4) : Color(0.7, 0.7, 0.7));
	if (p_error && EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(p_message, EditorToaster::SEVERITY_WARNING);
	}
}

// ---- Document ----

bool HtmlUIEditor::is_editing(const Object *p_object) const {
	return p_object && document.ptr() == p_object;
}

void HtmlUIEditor::edit_document(const Ref<Resource> &p_document) {
	if (p_document.is_valid() && !external_file.is_empty()) {
		// A question about the typing is open: it comes first, and the document stays.
		if (p_document != document) {
			_clash_blocks_leaving();
		}
		return;
	}
	_save_timeout(); // What was typed into the file being left.
	if (document.is_valid() && document != p_document) {
		document->disconnect_changed(callable_mp(this, &HtmlUIEditor::_inline_document_changed));
	}
	inline_path = String();
	inline_css_path = String();
	inline_files.clear();
	if (dom_filter && document != p_document && !dom_filter->get_text().is_empty()) {
		dom_filter->clear(); // A filter is about the page it was typed for.
	}
	document = p_document;
	if (document.is_null()) {
		clear_document();
		return;
	}
	selected_node = -1;
	_clear_rule_tint();
	overlay->clear_matches();
	const String file = document->get_path();
	const bool valid_file = !file.is_empty() && !file.contains("::");
	code_role = document->is_class("CssStyleSheet") ? CODE_STYLESHEET : CODE_PAGE;
	code_path = valid_file ? file : String();
	page_option->set_visible(code_role == CODE_STYLESHEET);
	const String scene_dir = (file.contains("::") ? file.get_slice("::", 0).get_base_dir().path_join("") : String("res://"));
	if (!valid_file && code_role == CODE_STYLESHEET) {
		// Inline sheet: shown as `inline.css` beside the scene; the page for the preview is picked by _fill_pages().
		inline_css_path = scene_dir + "inline.css";
		code_path = inline_css_path;
		inline_files[inline_css_path] = document;
		code_text = String(document->call("get_source"));
		if (!change_originals.has(code_path)) {
			change_originals[code_path] = code_text;
		}
		document->connect_changed(callable_mp(this, &HtmlUIEditor::_inline_document_changed));
		_fill_pages(); // Sets `path` to the page the preview shows, and its text.
	} else if (!valid_file && document->is_class("HtmlDocument")) {
		// Inline source: shown as a page named `inline.html` beside the scene (or in res:// for a resource of no scene).
		const String scene = file.contains("::") ? file.get_slice("::", 0) : String();
		inline_path = (scene.is_empty() ? String("res://") : scene.get_base_dir().path_join("")) + "inline.html";
		if (path != inline_path) {
			change_originals.clear();
		}
		path = inline_path;
		code_path = inline_path;
		inline_files[inline_path] = document;
		source = String(document->call("get_source"));
		code_text = source;
		if (!change_originals.has(path)) {
			change_originals[path] = source;
		}
		document->connect_changed(callable_mp(this, &HtmlUIEditor::_inline_document_changed));
	} else if (!valid_file) {
		path = String();
		source = String();
		code_text = String();
		_show_status(TTR("Only a file of the project can be edited here, not a built-in resource."), true);
	} else if (code_role == CODE_PAGE) {
		if (path != file) {
			change_originals.clear(); // Another page: the changes of this session are of the one before.
		}
		path = file;
		source = _read_text(path); // An unsaved buffer of the script editor, else the file.
		synced_text[path] = source;
		code_text = source;
		if (!change_originals.has(path)) {
			change_originals[path] = source;
		}
	} else {
		code_text = _read_text(code_path);
		synced_text[code_path] = code_text;
		if (!change_originals.has(code_path)) {
			change_originals[code_path] = code_text; // What typing in this sheet changes is measured from here.
		}
		_fill_pages(); // Sets `path` to the page the preview shows, and its text.
	}
	if (code_role == CODE_PAGE || path.is_empty()) {
		source = code_role == CODE_PAGE ? source : String();
	}
	const bool has_text = valid_file || !inline_path.is_empty() || !inline_css_path.is_empty();
	const String owner_name = file.contains("::") ? file.get_slice("::", 0).get_file() : TTR("a resource");
	file_label->set_text(!inline_css_path.is_empty() ? vformat(TTR("Inline CSS of %s on %s"), owner_name, path.is_empty() ? TTR("(no page)") : path) : !inline_path.is_empty() ? vformat(TTR("Inline HTML of %s"), owner_name)
																																											   : (valid_file ? (code_role == CODE_PAGE ? path : vformat(TTR("%s on %s"), code_path, path.is_empty() ? TTR("(no page)") : path)) : String()));
	_rescan();
	updating_ui = true;
	const String shown_path = has_text ? code_path : String("res://source.html");
	_show_code_buffer(_code_key(shown_path), shown_path, code_text);
	updating_ui = false;
	loaded_path = String();
	_set_preview_sheets();
	_fill_files();
	_refresh_all();
	if (html_code_editor->is_document_current()) {
		_sync_from_caret();
	}
}

void HtmlUIEditor::clear_document() {
	_save_timeout();
	if (!external_file.is_empty()) {
		// Nothing to show it on any more.
		external_file = String();
		external_text = String();
		_update_clash_button();
		if (external_dialog && external_dialog->is_visible()) {
			external_dialog->hide();
		}
	}
	if (document.is_valid()) {
		document->disconnect_changed(callable_mp(this, &HtmlUIEditor::_inline_document_changed));
	}
	inline_path = String();
	inline_css_path = String();
	inline_files.clear();
	_set_preview_sheets();
	document.unref();
	path = String();
	source = String();
	code_path = String();
	code_text = String();
	code_role = CODE_PAGE;
	page_option->hide();
	file_option->hide();
	selected_node = -1;
	_clear_rule_tint();
	overlay->clear_matches();
	tree = HtmlSourceTree();
	file_label->set_text(TTR("No HTML document open. Open an .html file to edit it here."));
	_refresh_all();
}

void HtmlUIEditor::_rescan() {
	stats.scans++;
	tree = HtmlSourceTree::scan(source);
}

void HtmlUIEditor::_file_changed_on_disk(const PackedStringArray &p_resources) {
	if (code_role == CODE_STYLESHEET && !code_path.is_empty() && p_resources.has(code_path)) {
		String css;
		if (_adopt_external(code_path, _read_text(code_path), css) && css != code_text) {
			_set_code_text(css);
			_reload_preview();
			_refresh_selection_panels();
		}
	}
	if (path.is_empty() || !p_resources.has(path)) {
		return;
	}
	String text;
	if (!_adopt_external(path, _read_text(path), text) || text == source) {
		return;
	}
	source = text;
	_rescan();
	if (code_role == CODE_PAGE) {
		_set_code_text(source);
	}
	_refresh_all();
}

// A file changed outside the editor (another program, or the script editor typing in a buffer it has not saved): the Source view's
// typing is merged with it, as the script editor's reload does not drop what is typed. Only a change of the same lines asks.
bool HtmlUIEditor::_adopt_external(const String &p_file, const String &p_external, String &r_text) {
	if (p_file != code_path || code_path.is_empty() || !code_edit) {
		synced_text[p_file] = p_external;
		r_text = p_external;
		return true;
	}
	const String mine = code_edit->get_text();
	const String known = synced_text.has(p_file) ? synced_text[p_file] : p_external;
	if (mine == known || mine == p_external) {
		synced_text[p_file] = p_external;
		r_text = p_external;
		if (external_file == p_file) {
			// The question went away by itself (the typing was undone, or matches the file now).
			external_file = String();
			external_text = String();
			_update_clash_button();
			if (external_dialog && external_dialog->is_visible()) {
				external_dialog->hide();
			}
		}
		return true;
	}
	if (!external_file.is_empty()) {
		if (external_file == p_file && external_text != p_external) {
			external_text = p_external; // Changed again while the question is open: the choice is about the file as it is now.
			if (external_diff_box && external_diff_box->is_visible()) {
				_fill_external_differences();
			}
		}
		r_text = mine; // Asked already, and not answered.
		return false;
	}
	String merged;
	if (!HtmlUI::TextMerge::merge3(known, mine, p_external, merged)) {
		_ask_external_clash(p_file, p_external);
		r_text = mine;
		return false;
	}
	synced_text[p_file] = p_external;
	r_text = merged;
	code_dirty = true; // The merged text is not in the file yet.
	_update_unsaved_marker();
	source_timer->start();
	return true;
}

void HtmlUIEditor::_ask_external_clash(const String &p_file, const String &p_external) {
	external_file = p_file;
	external_text = p_external;
	if (!external_dialog) {
		external_dialog = memnew(ConfirmationDialog);
		external_dialog->set_title(TTR("File changed outside the editor"));
		external_dialog->get_ok_button()->set_text(TTR("Keep my text"));
		external_dialog->get_cancel_button()->set_text(TTR("Decide later"));
		external_dialog->get_cancel_button()->set_tooltip_text(TTR("Esc does the same: nothing is written or loaded, and your typing stays in the Source view."));
		Button *load = external_dialog->add_button(TTR("Load from disk"), false, "load");
		load->set_tooltip_text(TTR("Drop what was typed here and show the file as it is on disk."));
		external_diff_button = external_dialog->add_button(TTR("Show differences"), false, "differences");
		external_dialog->connect("confirmed", callable_mp(this, &HtmlUIEditor::_external_clash_keep));
		external_dialog->connect("canceled", callable_mp(this, &HtmlUIEditor::_external_clash_later));
		external_dialog->connect("custom_action", callable_mp(this, &HtmlUIEditor::_external_clash_action));
		// The dialog lays every child out over its whole content: one box holds the question and the differences under it.
		VBoxContainer *content = memnew(VBoxContainer);
		external_message = memnew(Label);
		external_message->set_custom_minimum_size(Size2(520, 0) * EDSCALE);
		external_message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		content->add_child(external_message);
		external_diff_box = memnew(VBoxContainer);
		external_diff_box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		external_diff_box->hide();
		content->add_child(external_diff_box);
		HBoxContainer *heads = memnew(HBoxContainer);
		Label *mine_head = memnew(Label);
		mine_head->set_text(TTR("Your text (the Source view)"));
		mine_head->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		heads->add_child(mine_head);
		Label *disk_head = memnew(Label);
		disk_head->set_text(TTR("The file on disk"));
		disk_head->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		heads->add_child(disk_head);
		external_diff_box->add_child(heads);
		HBoxContainer *columns = memnew(HBoxContainer);
		columns->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		for (int side = 0; side < 2; side++) {
			TextEdit *edit = memnew(TextEdit);
			edit->set_name(side == 0 ? "ClashMine" : "ClashDisk");
			edit->set_editable(false);
			edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
			edit->set_v_size_flags(Control::SIZE_EXPAND_FILL);
			edit->set_custom_minimum_size(Size2(300, 260) * EDSCALE);
			edit->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_NONE);
			edit->set_draw_tabs(true);
			edit->set_context_menu_enabled(true);
			columns->add_child(edit);
			(side == 0 ? external_mine_edit : external_disk_edit) = edit;
		}
		// The two columns are level rows, so they scroll together.
		external_mine_edit->get_v_scroll_bar()->connect("value_changed", callable_mp(this, &HtmlUIEditor::_external_diff_scrolled).bind(false));
		external_disk_edit->get_v_scroll_bar()->connect("value_changed", callable_mp(this, &HtmlUIEditor::_external_diff_scrolled).bind(true));
		external_diff_box->add_child(columns);
		Label *legend = memnew(Label);
		legend->set_text(TTR("Changed lines are orange, lines only one side has are green (yours) or red (the file's)."));
		legend->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.7, 0.7));
		external_diff_box->add_child(legend);
		external_dialog->add_child(content);
		add_child(external_dialog);
	}
	external_message->set_text(vformat(TTR("%s was changed outside the editor, and the Source view changed the same lines.\n\nKeep my text saves it over the file. Load from disk drops what was typed here. Decide later (or Esc) writes nothing and keeps your typing."), p_file.get_file()));
	show_external_differences(false);
	_update_clash_button();
	if (is_inside_tree()) {
		external_dialog->popup_centered();
	}
	_show_status(vformat(TTR("%s changed on disk and in the Source view in the same place: nothing is saved until you choose which to keep."), p_file.get_file()), true);
}

// Both texts side by side, lines level, so what differs stands out.
void HtmlUIEditor::_fill_external_differences() {
	if (!external_mine_edit || external_file.is_empty()) {
		return;
	}
	const String mine = code_edit ? code_edit->get_text() : String();
	const Vector<HtmlUI::TextMerge::DiffRow> rows = HtmlUI::TextMerge::diff_rows(mine, external_text);
	String left;
	String right;
	for (int i = 0; i < rows.size(); i++) {
		left += (i ? "\n" : "") + rows[i].left;
		right += (i ? "\n" : "") + rows[i].right;
	}
	external_mine_edit->set_text(left);
	external_disk_edit->set_text(right);
	const Color changed = Color(0.85, 0.55, 0.15, 0.28);
	const Color only_mine = Color(0.25, 0.7, 0.3, 0.28);
	const Color only_disk = Color(0.85, 0.3, 0.3, 0.28);
	const Color gap = Color(0.5, 0.5, 0.5, 0.12);
	for (int i = 0; i < rows.size(); i++) {
		switch (rows[i].kind) {
			case HtmlUI::TextMerge::DiffRow::SAME: {
			} break;
			case HtmlUI::TextMerge::DiffRow::CHANGED: {
				external_mine_edit->set_line_background_color(i, changed);
				external_disk_edit->set_line_background_color(i, changed);
			} break;
			case HtmlUI::TextMerge::DiffRow::LEFT_ONLY: {
				external_mine_edit->set_line_background_color(i, only_mine);
				external_disk_edit->set_line_background_color(i, gap);
			} break;
			case HtmlUI::TextMerge::DiffRow::RIGHT_ONLY: {
				external_mine_edit->set_line_background_color(i, gap);
				external_disk_edit->set_line_background_color(i, only_disk);
			} break;
		}
	}
	external_mine_edit->set_v_scroll(0);
	external_disk_edit->set_v_scroll(0);
}

void HtmlUIEditor::_external_diff_scrolled(double p_value, bool p_from_disk) {
	TextEdit *other = p_from_disk ? external_mine_edit : external_disk_edit;
	if (other && other->get_v_scroll() != p_value) {
		other->set_v_scroll(p_value);
	}
}

void HtmlUIEditor::show_external_differences(bool p_show) {
	if (!external_dialog || !external_diff_box) {
		return;
	}
	const bool show = p_show && !external_file.is_empty();
	if (show) {
		_fill_external_differences();
	}
	external_diff_box->set_visible(show);
	external_diff_button->set_text(show ? TTR("Hide differences") : TTR("Show differences"));
	if (external_dialog->is_visible()) {
		if (show) {
			external_dialog->popup_centered(Size2i(920, 620) * EDSCALE);
		} else {
			external_dialog->reset_size();
			external_dialog->popup_centered();
		}
	}
}

Dictionary HtmlUIEditor::get_external_differences() const {
	Dictionary d;
	d["asked"] = !external_file.is_empty();
	d["visible"] = external_diff_box && external_diff_box->is_visible();
	d["mine"] = external_mine_edit ? external_mine_edit->get_text() : String();
	d["disk"] = external_disk_edit ? external_disk_edit->get_text() : String();
	d["dialog_visible"] = external_dialog && external_dialog->is_visible();
	return d;
}

void HtmlUIEditor::_update_clash_button() {
	if (clash_button) {
		clash_button->set_visible(!external_file.is_empty());
	}
}

void HtmlUIEditor::_reopen_external_clash() {
	if (external_file.is_empty() || !external_dialog) {
		return;
	}
	external_dialog->popup_centered();
}

void HtmlUIEditor::_external_clash_keep() {
	resolve_external_clash(true);
}

// Esc and the close button: nothing is decided. The typing stays, and so does the question (the bar offers it again).
void HtmlUIEditor::_external_clash_later() {
	if (external_file.is_empty()) {
		return;
	}
	_show_status(vformat(TTR("%s is not saved: it changed on disk in the same lines you typed. Choose which text to keep when you are ready."), external_file.get_file()), true);
}

void HtmlUIEditor::_external_clash_action(const String &p_action) {
	if (p_action == "load") {
		resolve_external_clash(false);
	} else if (p_action == "differences") {
		show_external_differences(!(external_diff_box && external_diff_box->is_visible()));
	}
}

// The question is open and the user goes somewhere else: it is asked again first, as leaving would drop the typing.
bool HtmlUIEditor::_clash_blocks_leaving() {
	if (external_file.is_empty()) {
		return false;
	}
	_reopen_external_clash();
	_show_status(vformat(TTR("Choose which text of %s to keep first."), external_file.get_file()), true);
	return true;
}

void HtmlUIEditor::resolve_external_clash(bool p_keep_mine) {
	if (external_file.is_empty()) {
		return;
	}
	const String file = external_file;
	const String external = external_text;
	external_file = String();
	external_text = String();
	_update_clash_button();
	if (external_dialog && external_dialog->is_visible()) {
		external_dialog->hide();
	}
	synced_text[file] = external;
	if (p_keep_mine) {
		code_dirty = true;
		_update_unsaved_marker();
		_save_timeout(); // The file gets the Source view's text.
		return;
	}
	code_dirty = false;
	_update_unsaved_marker();
	_set_code_text(external);
	if (file == path) {
		source = external;
		_rescan();
		_refresh_all();
	} else {
		_reload_preview();
		_refresh_selection_panels();
	}
}

// The resource's text changed under us (the inspector, an undo, a script): the editor shows it.
void HtmlUIEditor::_inline_document_changed() {
	if (document.is_null()) {
		return;
	}
	if (!inline_css_path.is_empty()) {
		// An inline sheet: the page applies it by itself, the code shows the new text.
		const String css = String(document->call("get_source"));
		if (css == code_text || css == code_edit->get_text()) {
			return; // Our own write.
		}
		_set_code_text(css);
		_reload_preview();
		_refresh_selection_panels();
		return;
	}
	if (inline_path.is_empty()) {
		return;
	}
	const String text = String(document->call("get_source"));
	if (text == source || text == code_edit->get_text()) {
		return; // Our own write: what was typed, or an edit of the Styles pane.
	}
	source = text;
	selected_node = -1; // The nodes of the old text are not the new one's.
	_clear_rule_tint();
	overlay->clear_matches();
	_rescan();
	_set_code_text(source);
	_reload_preview();
	_refresh_all();
}

void HtmlUIEditor::_write_inline(const Ref<Resource> &p_resource, const String &p_text) {
	if (p_resource.is_null()) {
		return;
	}
	p_resource->call("set_source", p_text);
	// A change made here does not go through an undo action of its own (the callers' are the history), so the scene is told it is unsaved.
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	if (ur && ur->get_history_id_for_object(p_resource.ptr()) != EditorUndoRedoManager::INVALID_HISTORY) {
		ur->set_history_as_unsaved(ur->get_history_id_for_object(p_resource.ptr()));
	}
}

String HtmlUIEditor::_read_text(const String &p_file) const {
	HashMap<String, Ref<Resource>>::ConstIterator it = inline_files.find(p_file);
	if (it && it->value.is_valid()) {
		return String(it->value->call("get_source"));
	}
	if (p_file.contains("::")) {
		return HtmlUIStyleFiles::TextSource().get_text(p_file); // A built-in sheet of a scene: its source.
	}
	return HtmlUIStyleFiles::TextSource().get_text(p_file); // An unsaved buffer of the script editor, else the file.
}

// The HtmlViews of the scene being edited that use the sheet being edited, as the pages the preview can show it on.
Vector<String> HtmlUIEditor::_inline_sheet_users() {
	Vector<String> out;
	::Node *root = test_scene_root ? test_scene_root : (EditorNode::get_singleton() ? EditorNode::get_singleton()->get_edited_scene() : nullptr);
	if (!root || document.is_null()) {
		return out;
	}
	const String scene_dir = root->get_scene_file_path().is_empty() ? String("res://") : root->get_scene_file_path().get_base_dir().path_join("");
	Vector<::Node *> stack;
	stack.push_back(root);
	while (!stack.is_empty()) {
		::Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		for (int i = 0; i < n->get_child_count(); i++) {
			stack.push_back(n->get_child(i));
		}
		if (!n->is_class("HtmlView")) {
			continue;
		}
		const Array sheets = n->get("stylesheets");
		if (!sheets.has(document)) {
			continue;
		}
		const Ref<Resource> page = n->get("document");
		if (page.is_null()) {
			continue;
		}
		const String page_file = page->get_path();
		if (!page_file.is_empty() && !page_file.contains("::")) {
			if (!out.has(page_file)) {
				out.push_back(page_file);
			}
		} else if (page->is_class("HtmlDocument")) {
			const String name = scene_dir + "inline-" + String(n->get_name()) + ".html";
			inline_files[name] = page;
			out.push_back(name);
		}
	}
	return out;
}

// The preview's own HtmlView applies the inline sheet (it is linked from no page), live: the sheet's `changed` re-applies it.
void HtmlUIEditor::_set_preview_sheets() {
	if (!view) {
		return;
	}
	Array sheets = node_sheets.duplicate();
	if (!inline_css_path.is_empty() && document.is_valid() && !sheets.has(document)) {
		sheets.push_back(document);
	}
	view->set("stylesheets", sheets);
}

void HtmlUIEditor::set_node_sheets(const Array &p_sheets) {
	if (node_sheets == p_sheets) {
		return;
	}
	node_sheets = p_sheets.duplicate();
	_set_preview_sheets();
}

void HtmlUIEditor::_write_file(const String &p_file, const String &p_text) {
	HashMap<String, Ref<Resource>>::ConstIterator inline_it = inline_files.find(p_file);
	if (inline_it) {
		_write_inline(inline_it->value, p_text);
		return;
	}
	bool buffer_only = false;
	String error;
	if (!HtmlUIStyleFiles::write_text(p_file, p_text, buffer_only, error)) {
		_show_status(error, true);
		return;
	}
	synced_text[p_file] = p_text;
	if (buffer_only) {
		_show_status(vformat(TTR("%s has unsaved changes in the script editor: they were patched there. Save it to keep them."), p_file.get_file()));
	}
}

// What a file other than the page needs when its text changes: the original kept for the Changes tab, the Styles pane shown the new
// text, the file written, the Source view told when it holds that file.
void HtmlUIEditor::_write_other_file(const String &p_path, const String &p_text) {
	if (!change_originals.has(p_path)) {
		change_originals[p_path] = _read_text(p_path);
	}
	if (styles_pane) {
		styles_pane->show_source(p_path, p_text, p_path == last_style_file ? last_style_from : 0, p_path == last_style_file ? last_style_to : 0);
	}
	_write_file(p_path, p_text);
	if (code_role == CODE_STYLESHEET && p_path == code_path) {
		_set_code_text(p_text);
	}
}

void HtmlUIEditor::set_file_text(const String &p_path, const String &p_text) {
	Dictionary one;
	one[p_path] = p_text;
	set_files_text(one);
}

void HtmlUIEditor::set_files_text(const Dictionary &p_texts) {
	bool page_changed = false;
	String page_text;
	for (const KeyValue<Variant, Variant> &kv : p_texts) {
		const String file = kv.key;
		const String text = kv.value;
		if (file.is_empty()) {
			continue;
		}
		if (file == path) {
			if (!change_originals.has(file)) {
				change_originals[file] = source;
			}
			if (styles_pane) {
				styles_pane->show_source(file, text, file == last_style_file ? last_style_from : 0, file == last_style_file ? last_style_to : 0);
			}
			page_changed = true;
			page_text = text;
		} else {
			_write_other_file(file, text);
		}
	}
	if (!page_changed) {
		_reload_preview();
		_refresh_selection_panels();
		_refresh_changes();
		return;
	}
	// Keep the selection by its place in the tree, unless an insert asks for the new elements.
	Vector<int> before;
	tree.get_elements(before);
	Vector<int> ordinals;
	for (int n : selection) {
		ordinals.push_back(before.find(n));
	}
	const int ordinal = before.find(selected_node);
	source = page_text;
	_write_file(path, source);
	_rescan();
	if (code_role == CODE_PAGE) {
		_set_code_text(source);
	}
	Vector<int> after;
	tree.get_elements(after);
	selected_node = -1;
	selection.clear();
	if (!pending_select_offsets.is_empty()) {
		for (int i = 0; i < after.size(); i++) {
			if (pending_select_offsets.has(tree.get(after[i]).start_tag_span.begin)) {
				selection.push_back(after[i]);
			}
		}
		pending_select_offsets.clear();
		selected_node = selection.is_empty() ? -1 : selection[selection.size() - 1];
	} else if (pending_select_offset >= 0) {
		for (int i = 0; i < after.size(); i++) {
			if (tree.get(after[i]).start_tag_span.begin == pending_select_offset) {
				selected_node = after[i];
			}
		}
		pending_select_offset = -1;
		if (selected_node >= 0) {
			selection.push_back(selected_node);
		}
	} else {
		if (ordinal >= 0 && ordinal < after.size()) {
			selected_node = after[ordinal];
		}
		for (int o : ordinals) {
			if (o >= 0 && o < after.size() && before.size() == after.size()) {
				selection.push_back(after[o]);
			}
		}
		if (selected_node >= 0 && !selection.has(selected_node)) {
			selection.clear();
			selection.push_back(selected_node);
		}
	}
	_refresh_all();
	_refresh_changes();
}

void HtmlUIEditor::_commit_file_text(const String &p_action, const String &p_file, const String &p_old_text, const String &p_new_text) {
	if (p_old_text == p_new_text) {
		return;
	}
	if (!change_originals.has(p_file)) {
		change_originals[p_file] = p_old_text;
	}
	Dictionary now, old;
	now[p_file] = p_new_text;
	old[p_file] = p_old_text;
	_commit_step(p_action, now, old);
}

String HtmlUIEditor::get_sheet_text(const String &p_file) const {
	String text;
	return FileAccess::exists(p_file) && _current_text(p_file, text) ? text : String();
}

void HtmlUIEditor::write_sheet_text(const String &p_action, const String &p_file, const String &p_text) {
	if (FileAccess::exists(p_file)) {
		_commit_file_text(p_action, p_file, get_sheet_text(p_file), p_text);
		return;
	}
	Dictionary created;
	created[p_file] = p_text;
	_commit_step(p_action, Dictionary(), Dictionary(), created);
}

void HtmlUIEditor::_commit_files_text(const String &p_action, const Vector<HtmlUI::DesignerWrite> &p_writes) {
	Dictionary now, old;
	for (const HtmlUI::DesignerWrite &w : p_writes) {
		if (w.old_text == w.new_text) {
			continue;
		}
		if (!change_originals.has(w.file)) {
			change_originals[w.file] = w.old_text;
		}
		now[w.file] = w.new_text;
		old[w.file] = w.old_text;
	}
	if (now.is_empty()) {
		return;
	}
	_commit_step(p_action, now, old);
}

void HtmlUIEditor::_commit_step(const String &p_action, const Dictionary &p_now, const Dictionary &p_old, const Dictionary &p_new_files) {
	Dictionary merged;
	String clash;
	if (!_merge_step(p_now, p_old, merged, clash)) {
		_show_status(vformat(TTR("%s was not done: %s changed in the same place since the editor read it. Reload it, or save the Source view, and try again."), p_action, clash.get_file()), true);
		return;
	}
	PackedStringArray new_paths;
	for (const KeyValue<Variant, Variant> &kv : p_new_files) {
		new_paths.push_back(kv.key);
	}
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	if (!ur) {
		create_files(p_new_files);
		apply_step(p_now, p_old); // No undo history (unit tests): the text is written.
		return;
	}
	// The history keeps the step's own texts, not whole files as they are now: undo and redo merge them into what the file holds then.
	ur->create_action(p_action, UndoRedo::MERGE_DISABLE, this, false, false);
	if (!p_new_files.is_empty()) {
		ur->add_do_method(this, "create_files", p_new_files);
	}
	ur->add_do_method(this, "apply_step", p_now, p_old);
	ur->add_undo_method(this, "apply_step", p_old, p_now);
	if (!p_new_files.is_empty()) {
		ur->add_undo_method(this, "delete_files", new_paths);
	}
	ur->commit_action();
}

bool HtmlUIEditor::_current_text(const String &p_file, String &r_text) const {
	const String external = _read_text(p_file);
	if (p_file != code_path || code_path.is_empty() || !code_edit) {
		r_text = external;
		return true;
	}
	const String mine = code_edit->get_text();
	const String known = synced_text.has(p_file) ? synced_text[p_file] : external;
	if (external == known || external == mine) {
		r_text = mine; // Nobody else changed it: the Source view is the freshest.
		return true;
	}
	if (mine == known) {
		r_text = external;
		return true;
	}
	return HtmlUI::TextMerge::merge3(known, mine, external, r_text);
}

bool HtmlUIEditor::_merge_into_current(const String &p_file, const String &p_base, const String &p_target, String &r_text) const {
	String current;
	if (!_current_text(p_file, current)) {
		return false;
	}
	if (current == p_base) {
		r_text = p_target;
		return true;
	}
	return HtmlUI::TextMerge::merge3(p_base, p_target, current, r_text);
}

bool HtmlUIEditor::_merge_step(const Dictionary &p_targets, const Dictionary &p_bases, Dictionary &r_merged, String &r_clash) const {
	for (const KeyValue<Variant, Variant> &kv : p_targets) {
		const String file = kv.key;
		String text;
		if (!_merge_into_current(file, p_bases.get(file, String()), kv.value, text)) {
			r_clash = file;
			return false;
		}
		r_merged[file] = text;
	}
	return true;
}

bool HtmlUIEditor::apply_step(const Dictionary &p_targets, const Dictionary &p_bases) {
	Dictionary merged;
	String clash;
	if (!_merge_step(p_targets, p_bases, merged, clash)) {
		_show_status(vformat(TTR("Undo or redo skipped: %s changed in the same place since this step. Nothing was overwritten."), clash.get_file()), true);
		return false;
	}
	set_files_text(merged);
	return true;
}

void HtmlUIEditor::_commit_source(const String &p_action, const String &p_new_source) {
	_commit_file_text(p_action, path, source, p_new_source);
}

void HtmlUIEditor::_apply_html_edits(const String &p_action, const Vector<SourceEdit> &p_edits, const String &p_error) {
	if (!p_error.is_empty()) {
		pending_select_offset = -1;
		pending_select_offsets.clear();
		_show_status(p_error, true);
		return;
	}
	if (p_edits.is_empty()) {
		pending_select_offset = -1;
		pending_select_offsets.clear();
		return;
	}
	_commit_source(p_action, SourceText::apply_edits(source, p_edits));
	pending_select_offset = -1;
	pending_select_offsets.clear();
	_show_status(p_action);
}

// ---- Refresh ----

void HtmlUIEditor::_refresh_all() {
	_update_create_button();
	_refresh_dom_tree();
	_reload_preview();
	_refresh_selection_panels();
}

String HtmlUIEditor::_node_label(int p_node) const {
	const HtmlSourceNode &n = tree.get(p_node);
	String label = n.tag;
	const HtmlSourceNode::Attr *id = n.find_attribute("id");
	if (id && !id->value.is_empty()) {
		label += "#" + id->value;
	}
	const HtmlSourceNode::Attr *cls = n.find_attribute("class");
	if (cls && !cls->value.strip_edges().is_empty()) {
		Vector<String> parts = _simplify_whitespace(cls->value).split(" ");
		for (int i = 0; i < parts.size(); i++) {
			label += "." + parts[i];
		}
	}
	return label;
}

void HtmlUIEditor::_refresh_dom_tree() {
	// Typing changes the text of a page far more often than its structure: the tree is built again only when an element, its label,
	// its place or its index in the source tree changed (the items carry the index).
	uint32_t signature = 0x811c9dc5;
	Vector<int> elements;
	tree.get_elements(elements);
	for (int node : elements) {
		signature = (signature ^ (uint32_t)node) * 16777619u;
		signature = (signature ^ (uint32_t)tree.get(node).parent) * 16777619u;
		signature = (signature ^ _node_label(node).hash()) * 16777619u;
	}
	if (signature == dom_signature && !dom_items.is_empty() && dom_items.size() == elements.size()) {
		updating_ui = true;
		if (dom_items.has(selected_node)) {
			dom_items[selected_node]->select(0);
		} else {
			dom_tree->deselect_all();
		}
		updating_ui = false;
		_update_dom_empty();
		return;
	}
	dom_signature = signature;
	updating_ui = true;
	dom_tree->clear();
	dom_items.clear();
	TreeItem *root = dom_tree->create_item();
	// Elements only, depth first.
	struct Frame {
		int node = 0;
		TreeItem *item;
	};
	Vector<Frame> stack;
	stack.push_back({ 0, root });
	while (!stack.is_empty()) {
		Frame f = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const HtmlSourceNode &n = tree.get(f.node);
		Vector<Frame> kids;
		for (int i = 0; i < n.children.size(); i++) {
			const HtmlSourceNode &c = tree.get(n.children[i]);
			if (c.type != HtmlSourceNode::ELEMENT) {
				continue;
			}
			TreeItem *item = dom_tree->create_item(f.item);
			item->set_text(0, _node_label(n.children[i]));
			item->set_metadata(0, n.children[i]);
			dom_items[n.children[i]] = item;
			kids.push_back({ n.children[i], item });
		}
		for (int i = kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	if (dom_items.has(selected_node)) {
		dom_items[selected_node]->select(0);
	}
	updating_ui = false;
	_apply_dom_filter();
}

// The filter box of the element tree: an element stays when its tag, id or class has the text, and so do the elements around it.
void HtmlUIEditor::_dom_filter_changed(const String &p_text) {
	_apply_dom_filter();
}

void HtmlUIEditor::_apply_dom_filter() {
	const String needle = dom_filter ? dom_filter->get_text().strip_edges().to_lower() : String();
	Vector<int> elements;
	tree.get_elements(elements);
	HashSet<int> keep; // The elements that match, and every element above one that does.
	if (!needle.is_empty()) {
		// Children come after their parents: backwards, a parent is decided once its children are.
		for (int i = elements.size() - 1; i >= 0; i--) {
			const int node = elements[i];
			if (keep.has(node) || _node_label(node).to_lower().contains(needle)) {
				keep.insert(node);
				if (tree.is_valid_node(tree.get(node).parent)) {
					keep.insert(tree.get(node).parent);
				}
			}
		}
	}
	for (const KeyValue<int, TreeItem *> &E : dom_items) {
		const bool shown = needle.is_empty() || keep.has(E.key);
		E.value->set_visible(shown);
		if (!needle.is_empty() && shown) {
			E.value->set_collapsed(false); // A match is not left inside a closed branch.
		}
	}
	if (!needle.is_empty()) {
		// The first match, so the result is not left scrolled out of sight.
		for (int node : elements) {
			if (keep.has(node) && dom_items.has(node)) {
				dom_tree->scroll_to_item(dom_items[node]);
				break;
			}
		}
	} else if (dom_items.has(selected_node)) {
		dom_tree->scroll_to_item(dom_items[selected_node]); // The filter was cleared: back to the element being edited.
	}
	_update_dom_empty();
}

void HtmlUIEditor::_update_dom_empty() {
	if (!dom_empty || !dom_tree) {
		return;
	}
	const bool has_elements = !dom_items.is_empty();
	bool any_visible = false;
	for (const KeyValue<int, TreeItem *> &E : dom_items) {
		if (E.value->is_visible()) {
			any_visible = true;
			break;
		}
	}
	if (!has_elements) {
		dom_empty->set_text(document.is_null() ? TTR("Open an HTML page, or select an HtmlView in the Scene dock, to see its elements here.") : TTR("This page has no elements yet. Add one with the + button."));
	} else if (!any_visible) {
		dom_empty->set_text(TTR("No element matches the filter."));
	}
	dom_empty->set_visible(!any_visible);
}

bool HtmlUIEditor::is_dom_shown() const {
	return elements_dock && elements_dock->is_visible_in_tree();
}

TreeItem *HtmlUIEditor::get_dom_item(int p_node) const {
	HashMap<int, TreeItem *>::ConstIterator found = dom_items.find(p_node);
	return found ? found->value : nullptr;
}

void HtmlUIEditor::_reload_preview() {
	if (!view) {
		return;
	}
	if (path.is_empty()) {
		view->call("load_html_string", String(), String());
		marked_source = String();
		matrix->mark_stale();
		cdp->document_reloaded();
		return;
	}
	// Mark every element with its index in the source tree, so the preview and the DOM tree can find each other.
	Vector<SourceEdit> marks;
	for (int i = 1; i < tree.nodes.size(); i++) {
		const HtmlSourceNode &n = tree.get(i);
		if (n.type != HtmlSourceNode::ELEMENT || !n.start_tag_span.is_valid()) {
			continue;
		}
		int at = HtmlSourcePatcher::get_start_tag_name_end(source, n);
		marks.push_back(SourceEdit(at, at, vformat(" data-hu-n=\"%d\"", i)));
	}
	String marked = SourceText::apply_edits(source, marks);
	// The same page again keeps its scroll position: typing must not throw the preview back to the top.
	const bool same_page = loaded_path == path;
	const Variant scroll = same_page ? view->call("get_scroll_offset") : Variant();
	const uint64_t started = OS::get_singleton()->get_ticks_usec();
	view->call("load_html_string", marked, path);
	view->call("update_now");
	if (same_page && scroll.get_type() == Variant::VECTOR2) {
		view->call("set_scroll_offset", scroll);
	}
	loaded_path = path;
	marked_source = marked;
	matrix->mark_stale();
	stats.reloads++;
	stats.last_reload_ms = (OS::get_singleton()->get_ticks_usec() - started) / 1000.0;
	stats.worst_reload_ms = MAX(stats.worst_reload_ms, stats.last_reload_ms);
	reload_ms = reload_ms <= 0 ? stats.last_reload_ms : reload_ms * 0.5 + stats.last_reload_ms * 0.5;
	_refresh_overlay();
	tools->document_reloaded();
	designer->document_reloaded();
	_refresh_changes();
	_refresh_tokens();
	cdp->document_reloaded();
}

void HtmlUIEditor::_update_stage_size() {
	Size2 size(width_spin->get_value(), height_spin->get_value());
	stage->set_size(size);
	if (view) {
		view->set_size(size);
	}
	overlay->set_size(size);
	layout_overlay->set_size(size);
	_apply_zoom();
}

void HtmlUIEditor::_apply_zoom() {
	Size2 size = stage->get_size();
	if (zoom_fit) {
		Size2 avail = preview_scroll->get_size() - Size2(8, 8) * EDSCALE;
		float z = 1.0;
		if (size.x > 0 && size.y > 0 && avail.x > 0 && avail.y > 0) {
			z = MIN(1.0f, MIN(avail.x / size.x, avail.y / size.y));
		}
		// Fit never goes below what stays legible: a narrow preview scrolls instead of shrinking the page to a postage stamp.
		zoom = CLAMP(z, 0.4f, 1.0f);
	}
	stage->set_scale(Vector2(zoom, zoom));
	holder->set_custom_minimum_size(size * zoom);
	overlay->set_zoom(zoom);
	layout_overlay->set_zoom(zoom);
}

void HtmlUIEditor::_set_emulated_size(bool p_on, int p_width, int p_height) {
	if (p_on == size_emulated && !p_on) {
		return;
	}
	if (p_on && !size_emulated) {
		saved_width = (int)width_spin->get_value();
		saved_height = (int)height_spin->get_value();
		saved_device = device_option->get_selected();
	}
	size_emulated = p_on;
	updating_ui = true;
	width_spin->set_value(p_on ? p_width : saved_width);
	height_spin->set_value(p_on ? p_height : saved_height);
	device_option->select(p_on ? DEVICE_COUNT - 1 : saved_device);
	updating_ui = false;
	// The boxes and the menu show the size and cannot change it while a client has it.
	width_spin->set_editable(!p_on);
	height_spin->set_editable(!p_on);
	device_option->set_disabled(p_on);
	_update_stage_size();
	_refresh_overlay();
}

void HtmlUIEditor::_device_selected(int p_index) {
	if (p_index < 0 || p_index >= DEVICE_COUNT || DEVICES[p_index].w == 0) {
		return;
	}
	updating_ui = true;
	width_spin->set_value(DEVICES[p_index].w);
	height_spin->set_value(DEVICES[p_index].h);
	updating_ui = false;
	_update_stage_size();
	_refresh_overlay();
}

void HtmlUIEditor::_size_changed(double p_value) {
	if (updating_ui) {
		return;
	}
	int match = DEVICE_COUNT - 1;
	for (int i = 0; i < DEVICE_COUNT - 1; i++) {
		if (DEVICES[i].w == (int)width_spin->get_value() && DEVICES[i].h == (int)height_spin->get_value()) {
			match = i;
		}
	}
	device_option->select(match);
	_update_stage_size();
	_refresh_overlay();
}

// ---- The preview matrix ----

void HtmlUIEditor::set_matrix_active(bool p_active) {
	if (!matrix || !view || p_active == matrix->is_visible()) {
		if (matrix_button) {
			matrix_button->set_pressed_no_signal(matrix && matrix->is_visible());
		}
		return;
	}
	if (p_active) {
		// Design and Pick work on the single preview.
		designer->set_active(false);
		pick_button->set_pressed(false);
	}
	matrix_button->set_pressed_no_signal(p_active);
	preview_scroll->set_visible(!p_active);
	matrix->set_visible(p_active);
	matrix->set_active(p_active);
	// The size and zoom of the toolbar are the single preview's; they stay, greyed, so that nothing jumps about.
	const String why = p_active ? TTR("The single preview's size and zoom. Each cell of the matrix has its own, in its menu.") : String();
	device_option->set_disabled(p_active || size_emulated);
	width_spin->set_editable(!p_active && !size_emulated);
	height_spin->set_editable(!p_active && !size_emulated);
	zoom_option->set_disabled(p_active);
	device_option->set_tooltip_text(why);
	zoom_option->set_tooltip_text(why);
	if (!p_active) {
		_apply_zoom();
		_refresh_overlay();
	}
}

bool HtmlUIEditor::is_matrix_active() const {
	return matrix && matrix->is_visible();
}

Array HtmlUIEditor::get_matrix_report() const {
	return matrix ? matrix->get_report() : Array();
}

void HtmlUIEditor::reload_matrix() {
	if (matrix) {
		matrix->reload_all();
	}
}

bool HtmlUIEditor::apply_matrix_preset(const String &p_name) {
	return matrix && matrix->apply_preset(p_name);
}

void HtmlUIEditor::_zoom_selected(int p_index) {
	zoom_fit = p_index == 0;
	if (!zoom_fit) {
		zoom = ZOOM_VALUES[CLAMP(p_index, 0, ZOOM_COUNT - 1)];
	}
	_apply_zoom();
}

void HtmlUIEditor::_preview_resized() {
	if (zoom_fit) {
		_apply_zoom();
	}
}

// ---- Selection ----

String HtmlUIEditor::_computed(const Variant &p_element, const String &p_property) const {
	const Ref<HtmlElement> element = p_element;
	if (!view || element.is_null()) {
		return String();
	}
	return element->get_computed_style(p_property);
}

bool HtmlUIEditor::_read_box(const Variant &p_element, HtmlUIOverlay::Box &r_box) const {
	Object *el = p_element;
	if (!el || !view) {
		return false;
	}
	Variant rect = el->call("get_bounding_rect");
	if (rect.get_type() != Variant::RECT2) {
		return false;
	}
	r_box.border_box = rect;
	const char *sides[4] = { "top", "right", "bottom", "left" };
	for (int i = 0; i < 4; i++) {
		r_box.margin[i] = _computed(p_element, vformat("margin-%s", sides[i])).to_float();
		r_box.border[i] = _computed(p_element, vformat("border-%s-width", sides[i])).to_float();
		r_box.padding[i] = _computed(p_element, vformat("padding-%s", sides[i])).to_float();
	}
	return true;
}

Variant HtmlUIEditor::_element_for_node(int p_node) const {
	if (!view || p_node < 0) {
		return Variant();
	}
	return view->call("query_selector", vformat("[data-hu-n=\"%d\"]", p_node));
}

int HtmlUIEditor::_node_for_element(const Variant &p_element) const {
	Variant current = p_element;
	for (int depth = 0; depth < 256; depth++) {
		Object *o = current;
		if (!o) {
			return -1;
		}
		String value = o->call("get_attribute", "data-hu-n");
		if (!value.is_empty()) {
			int n = value.to_int();
			return tree.is_valid_node(n) ? n : -1;
		}
		current = o->call("get_parent");
	}
	return -1;
}

void HtmlUIEditor::_on_html_event(const Variant &p_event) {
	Object *ev = p_event;
	if (!ev) {
		return;
	}
	String type = ev->get("type");
	if (type != "click" && type != "mouseover" && type != "mouseleave") {
		return;
	}
	if (type == "mouseleave") {
		overlay->clear_hover();
		return;
	}
	Variant target = ev->get("target");
	int node = _node_for_element(target);
	if (type == "click") {
		test_click_node(node);
	} else {
		_show_hover(node);
	}
}

void HtmlUIEditor::test_set_picking(bool p_on) {
	pick_button->set_pressed(p_on);
}

int HtmlUIEditor::test_node_at(const Point2 &p_point) {
	if (!view) {
		return -1;
	}
	return _node_for_element(view->call("get_element_at_point", p_point));
}

void HtmlUIEditor::test_click_node(int p_node) {
	// A click in the preview selects the element and shows it in the source: its start tag in the page, its rule in the style
	// sheet (_select_node does both). With the source hidden, picking a point at the page opens it.
	const bool was_picking = pick_active;
	_select_node(p_node);
	if (was_picking) {
		pick_button->set_pressed(false);
		if (p_node >= 0 && !is_source_shown()) {
			show_source(true);
		}
	}
}

// The dev tools' hover: margin, border, padding and content of the element under the pointer, with its name and size.
void HtmlUIEditor::_show_hover(int p_node) {
	if (!overlay) {
		return;
	}
	if (p_node < 0 || !view) {
		overlay->clear_hover();
		return;
	}
	HtmlUIOverlay::Box box;
	Variant el = _element_for_node(p_node);
	if (!_read_box(el, box)) {
		overlay->clear_hover();
		return;
	}
	overlay->set_hover_box(box, _node_label(p_node) + vformat("  %d x %d", (int)Math::round(box.border_box.size.x), (int)Math::round(box.border_box.size.y)));
}

void HtmlUIEditor::_dom_tree_gui_input(const Ref<InputEvent> &p_event) {
	// The command list's keys of the element tree (Delete, Duplicate, Move) and its right-click menu.
	if (HtmlUI::HtmlUICommands::dispatch(this, p_event, HtmlUI::EditorCommand::TREE)) {
		dom_tree->accept_event();
		return;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::RIGHT) {
		TreeItem *clicked = dom_tree->get_item_at_position(mb->get_position());
		if (clicked && !document.is_null()) {
			const int node = clicked->get_metadata(0);
			if (!selection.has(node)) {
				_select_node(node);
			}
		}
		if (!document.is_null()) {
			open_context_menu(HtmlUI::EditorCommand::TREE_MENU, dom_tree->get_screen_transform().xform(mb->get_position()));
			dom_tree->accept_event();
		}
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_null()) {
		return;
	}
	TreeItem *item = dom_tree->get_item_at_position(mm->get_position());
	_show_hover(item ? (int)item->get_metadata(0) : -1);
}

void HtmlUIEditor::_pick_toggled(bool p_on) {
	pick_active = p_on;
	cdp->pick_toggled(p_on);
	set_process_input(p_on);
	if (view) {
		view->set_default_cursor_shape(p_on ? Control::CURSOR_CROSS : Control::CURSOR_ARROW);
	}
	if (!p_on) {
		overlay->clear_hover();
	}
	_show_status(p_on ? TTR("Point at an element of the preview and click it. Esc cancels.") : TTR("Ready."));
}

void HtmlUIEditor::input(const Ref<InputEvent> &p_event) {
	if (!pick_active) {
		return;
	}
	Ref<InputEventKey> k = p_event;
	if (k.is_valid() && k->is_pressed() && k->get_keycode() == Key::ESCAPE) {
		pick_button->set_pressed(false);
		if (get_viewport()) {
			get_viewport()->set_input_as_handled();
		}
	}
}

// Selects the start tag of the element in the source view, so its place in the file is the selection.
void HtmlUIEditor::_select_source_location(int p_node) {
	if (!code_edit || code_role != CODE_PAGE || !tree.is_valid_node(p_node) || !tree.get(p_node).start_tag_span.is_valid()) {
		return;
	}
	const HtmlUI::SourceSpan span = tree.get(p_node).start_tag_span;
	int l1 = 0, c1 = 0, l2 = 0, c2 = 0;
	HtmlUI::css_offset_to_line_column(source, span.begin, l1, c1);
	HtmlUI::css_offset_to_line_column(source, span.end, l2, c2);
	updating_ui = true;
	code_edit->select(l1 - 1, c1 - 1, l2 - 1, c2 - 1);
	_show_in_code();
	updating_ui = false;
	_show_status(vformat(TTR("<%s> at %s:%d"), tree.get(p_node).tag, path.get_file(), l1));
}

// The :hov menu of the Styles pane: the page holds the state on the selected element.
void HtmlUIEditor::_forced_state_changed(bool p_hover, bool p_active, bool p_focus) {
	if (view && selected_node >= 0) {
		view->call("set_forced_state", _element_for_node(selected_node), p_hover, p_active, p_focus);
		if (matrix->is_visible()) {
			matrix->selection_changed();
		}
	}
}

void HtmlUIEditor::_select_node(int p_node, bool p_update_tree, bool p_reveal) {
	const int previous = selected_node;
	if (previous != p_node && styles_pane) {
		// What was forced was on the element that is no longer selected.
		styles_pane->clear_forced_state();
		if (view) {
			view->call("set_forced_state", Variant(), false, false, false);
		}
	}
	selected_node = tree.is_valid_node(p_node) && tree.get(p_node).type == HtmlSourceNode::ELEMENT ? p_node : -1;
	selection.clear();
	if (selected_node >= 0) {
		selection.push_back(selected_node);
	}
	if (p_update_tree) {
		updating_ui = true;
		if (selected_node >= 0 && dom_items.has(selected_node)) {
			dom_items[selected_node]->select(0);
			dom_tree->scroll_to_item(dom_items[selected_node]);
		} else {
			dom_tree->deselect_all();
		}
		updating_ui = false;
	}
	_refresh_selection_panels();
	if (selected_node >= 0) {
		_show_element_in_inspector(false);
	}
	if (p_reveal) {
		_clear_rule_tint();
		if (selected_node >= 0) {
			_select_source_location(selected_node);
			_reveal_rule();
		}
	}
	cdp->selection_changed();
}

void HtmlUIEditor::_set_selection(const Vector<int> &p_nodes, int p_primary, bool p_reveal) {
	Vector<int> nodes;
	for (int n : p_nodes) {
		if (tree.is_valid_node(n) && tree.get(n).type == HtmlSourceNode::ELEMENT && !nodes.has(n)) {
			nodes.push_back(n);
		}
	}
	int primary = nodes.has(p_primary) ? p_primary : (nodes.is_empty() ? -1 : nodes[nodes.size() - 1]);
	if (primary >= 0 && primary != selected_node) {
		_select_node(primary, true, p_reveal);
	} else if (primary < 0) {
		_select_node(-1, true, p_reveal);
	}
	selection = nodes;
	if (primary >= 0) {
		designer->selection_changed();
	}
}

void HtmlUIEditor::_dom_item_selected() {
	if (updating_ui) {
		return;
	}
	TreeItem *item = dom_tree->get_selected();
	_select_node(item ? (int)item->get_metadata(0) : -1, false);
	// Choosing an element in the dock is about the page: show the screen that has it, unless it is already there.
	if (item && !is_visible_in_tree() && EditorNode::get_singleton() && EditorInterface::get_singleton()) {
		EditorInterface::get_singleton()->set_main_screen_editor("UI");
	}
}

void HtmlUIEditor::_refresh_selection_panels() {
	_refresh_overlay();
	_refresh_styles(); // And the Computed pane, which lists the declarations the Styles pane has.
	_refresh_attributes();
	_refresh_events();
	_refresh_element_inspector();
	tools->selection_changed();
	designer->selection_changed();
}

void HtmlUIEditor::_refresh_overlay() {
	_refresh_selection_overlay();
	_refresh_layout();
}

void HtmlUIEditor::_refresh_selection_overlay() {
	if (matrix && matrix->is_visible()) {
		matrix->selection_changed();
	}
	overlay->clear_hover();
	overlay->clear_selection();
	box_model->clear();
	layout_pane->get_box_model()->clear();
	if (!view || selected_node < 0) {
		return;
	}
	Variant el = _element_for_node(selected_node);
	HtmlUIOverlay::Box box;
	if (!_read_box(el, box)) {
		return;
	}
	String label = _node_label(selected_node) + vformat("  %d x %d", (int)Math::round(box.border_box.size.x), (int)Math::round(box.border_box.size.y));
	overlay->set_selection(box, label);
	box_model->set_box(box);
	layout_pane->get_box_model()->set_box(box);
}

// ---- Styles ----

void HtmlUIEditor::_refresh_styles() {
	matched_entries = Array();
	style_sections = Array();
	if (selected_node < 0 || !view) {
		styles_pane->set_sections(Array());
		_refresh_computed();
		return;
	}
	Variant el = _element_for_node(selected_node);
	Array inherited;
	if (el.get_type() == Variant::OBJECT) {
		matched_entries = Ref<HtmlElement>(el)->get_matched_declarations();
		inherited = Ref<HtmlElement>(el)->get_inherited_declarations();
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(path, source);
	style_sections = StyleModel::build_sections(matched_entries, inherited, _style_context(), text);
	// How many elements of the page each of the element's own rules applies to.
	if (!style_sections.is_empty()) {
		const Array own_rules = Dictionary(style_sections[0]).get("rules", Array());
		for (int i = 0; i < own_rules.size(); i++) {
			Dictionary rule = own_rules[i];
			const String kind = rule.get("kind", String());
			if (kind != "style" && kind != "link") {
				continue;
			}
			const String query = HtmlUI::PreviewMap::matching_query(rule.get("selector", String()));
			if (!query.is_empty() && query != "*") {
				const Variant found = view->call("query_selector_all", query);
				rule["used_by"] = found.get_type() == Variant::ARRAY ? Array(found).size() : 0;
			}
		}
	}
	styles_pane->set_sections(style_sections);
	_refresh_computed();
	const HtmlSourceNode &n = tree.get(selected_node);
	Vector<String> classes;
	const HtmlSourceNode::Attr *cls = n.find_attribute("class");
	if (cls) {
		classes = cls->value.split(" ", false);
	}
	const HtmlSourceNode::Attr *id = n.find_attribute("id");
	styles_pane->set_new_rule_selector(StylePatch::selector_for_element(n.tag, id ? id->value : String(), classes));
}

int HtmlUIEditor::_find_style_element(int p_nth) const {
	Vector<int> els;
	tree.get_elements(els);
	int n = 0;
	for (int i = 0; i < els.size(); i++) {
		if (tree.get(els[i]).tag == "style" && n++ == p_nth) {
			return els[i];
		}
	}
	return -1;
}

// What the Styles pane's edits need to know about the selected element and the page.
Dictionary HtmlUIEditor::_style_context() const {
	Dictionary c;
	c["html_file"] = path;
	if (selected_node >= 0 && tree.is_valid_node(selected_node)) {
		const HtmlSourceNode &n = tree.get(selected_node);
		const HtmlSourceNode::Attr *style = n.find_attribute("style");
		c["inline_value"] = style ? style->value : String();
		c["element_offset"] = n.start_tag_span.is_valid() ? n.start_tag_span.begin : -1;
	}
	Array sheets = view ? Array(view->call("get_sheet_list")) : Array();
	c["new_rule_sheet"] = StyleModel::pick_new_rule_sheet(matched_entries, sheets, path);
	return c;
}

void HtmlUIEditor::_style_op(const Dictionary &p_edit) {
	if (selected_node < 0) {
		return;
	}
	HtmlUI::StyleSource src;
	HtmlUI::StyleTarget target;
	HtmlUI::StyleOp op;
	String error;
	if (!StyleModel::make_request(p_edit, _style_context(), src, target, op, error)) {
		_show_status(error, true);
		styles_pane->set_status(error, true);
		_refresh_styles();
		return;
	}
	HtmlUIStyleFiles::TextSource text;
	text.set_own(path, source);
	const HtmlUI::StylePatchResult r = StylePatch::compute(src, target, op, text);
	if (!r.error.is_empty()) {
		_show_status(r.error, true);
		styles_pane->set_status(r.error, true);
		_refresh_styles(); // The fields show what the page has.
		return;
	}
	if (!r.changed) {
		_refresh_styles();
		return;
	}
	last_style_file = r.file;
	StylePatch::changed_lines(r, last_style_from, last_style_to);
	_commit_file_text(vformat(TTR("Set style %s"), String(p_edit.get("kind", String())).replace("_", " ")), r.file, r.old_text, r.new_text);
	const String saved = vformat(TTR("Saved to %s:%d"), r.file.get_file(), last_style_from);
	styles_pane->set_status(saved);
	_show_status(saved);
}

bool HtmlUIEditor::test_style_edit(const String &p_op, const String &p_selector, const String &p_property, const String &p_value) {
	if (p_op == "set_value") {
		return styles_pane->test_set_value(p_selector, p_property, p_value);
	} else if (p_op == "set_name") {
		return styles_pane->test_set_name(p_selector, p_property, p_value);
	} else if (p_op == "toggle") {
		return styles_pane->test_toggle(p_selector, p_property);
	} else if (p_op == "remove") {
		return styles_pane->test_remove(p_selector, p_property);
	} else if (p_op == "add") {
		return styles_pane->test_add(p_selector, p_property, p_value);
	}
	return false;
}

PackedStringArray HtmlUIEditor::test_describe_styles() const {
	return styles_pane->describe_rows();
}

void HtmlUIEditor::_source_requested(const String &p_file, int p_line) {
	HtmlUIStyleFiles::TextSource text;
	text.set_own(path, source);
	styles_pane->show_source_at(p_file, text.get_text(p_file), p_line);
}

// ---- Computed ----

void HtmlUIEditor::_refresh_computed() {
	Dictionary computed;
	Array defaults;
	if (selected_node >= 0 && view) {
		Variant el = _element_for_node(selected_node);
		if (el.get_type() == Variant::OBJECT) {
			computed = Ref<HtmlElement>(el)->get_computed_styles();
			const PackedStringArray names = Ref<HtmlElement>(el)->get_default_computed_properties();
			for (const String &n : names) {
				defaults.push_back(n);
			}
		}
	}
	computed_pane->set_data(computed, defaults, style_sections);
}

// A declaration under a computed property was chosen: the Styles pane shows its rule, and the file view where it is.
void HtmlUIEditor::_computed_rule_requested(const String &p_rule_key, const String &p_file, int p_line) {
	show_styles();
	tabs->set_current_tab(0);
	styles_pane->reveal_rule(p_rule_key);
	_source_requested(p_file, p_line);
}

// ---- Attributes ----

void HtmlUIEditor::_refresh_attributes() {
	updating_ui = true;
	attributes_tree->clear();
	TreeItem *root = attributes_tree->create_item();
	element_text->set_editable(false);
	element_text->set_text(String());
	if (selected_node >= 0) {
		const HtmlSourceNode &n = tree.get(selected_node);
		for (int i = 0; i < n.attributes.size(); i++) {
			TreeItem *item = attributes_tree->create_item(root);
			item->set_text(0, n.attributes[i].name);
			item->set_text(1, n.attributes[i].value);
			item->set_editable(1, true);
			item->set_metadata(0, n.attributes[i].name);
			item->add_button(1, get_editor_theme_icon(SNAME("Remove")), 0, false, TTR("Remove attribute"));
		}
		String text;
		const bool only_text = _selected_text(text);
		element_text->set_editable(only_text);
		element_text->set_text(only_text ? text : String());
	}
	updating_ui = false;
}

void HtmlUIEditor::_attributes_item_edited() {
	if (updating_ui || selected_node < 0) {
		return;
	}
	TreeItem *item = attributes_tree->get_edited();
	if (!item) {
		return;
	}
	String name = item->get_metadata(0);
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::set_attribute(source, tree, selected_node, name, item->get_text(1), &err);
	_apply_html_edits(vformat(TTR("Set attribute %s"), name), edits, err);
}

void HtmlUIEditor::_attributes_button(Object *p_item, int p_column, int p_id, int p_mouse_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || selected_node < 0) {
		return;
	}
	String name = item->get_metadata(0);
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::remove_attribute(source, tree, selected_node, name, &err);
	_apply_html_edits(vformat(TTR("Remove attribute %s"), name), edits, err);
}

void HtmlUIEditor::_attribute_add() {
	String name = new_attribute_name->get_text().strip_edges();
	if (selected_node < 0 || name.is_empty()) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::set_attribute(source, tree, selected_node, name, new_attribute_value->get_text(), &err);
	_apply_html_edits(vformat(TTR("Add attribute %s"), name), edits, err);
	new_attribute_name->clear();
	new_attribute_value->clear();
}

void HtmlUIEditor::_element_text_submitted(const String &p_text) {
	if (selected_node < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::set_element_text(source, tree, selected_node, p_text, &err);
	_apply_html_edits(TTR("Set element text"), edits, err);
}

// ---- Events ----

void HtmlUIEditor::_refresh_events() {
	updating_ui = true;
	events_tree->clear();
	TreeItem *root = events_tree->create_item();
	if (selected_node >= 0) {
		const HtmlSourceNode &n = tree.get(selected_node);
		// Handlers written on the element first, then every other event type.
		Vector<String> types;
		for (int i = 0; i < n.attributes.size(); i++) {
			if (n.attributes[i].name.begins_with("on:")) {
				types.push_back(n.attributes[i].name.substr(3));
			}
		}
		for (int i = 0; EVENT_TYPES[i]; i++) {
			if (!types.has(EVENT_TYPES[i])) {
				types.push_back(EVENT_TYPES[i]);
			}
		}
		for (int i = 0; i < types.size(); i++) {
			const HtmlSourceNode::Attr *a = n.find_attribute("on:" + types[i]);
			TreeItem *item = events_tree->create_item(root);
			item->set_text(0, types[i]);
			item->set_metadata(0, types[i]);
			item->set_text(1, a ? a->value : String());
			item->set_editable(1, true);
			if (a) {
				item->add_button(2, get_editor_theme_icon(SNAME("Remove")), 1, false, TTR("Remove handler"));
			} else {
				item->add_button(2, get_editor_theme_icon(SNAME("Add")), 0, false, TTR("Connect: write on:<type> and add a method stub"));
			}
		}
	}
	updating_ui = false;
}

void HtmlUIEditor::_events_item_edited() {
	if (updating_ui || selected_node < 0) {
		return;
	}
	TreeItem *item = events_tree->get_edited();
	if (!item) {
		return;
	}
	String type = item->get_metadata(0);
	String method = item->get_text(1).strip_edges();
	String err;
	Vector<SourceEdit> edits;
	if (method.is_empty()) {
		edits = HtmlSourcePatcher::remove_attribute(source, tree, selected_node, "on:" + type, &err);
	} else {
		edits = HtmlSourcePatcher::set_attribute(source, tree, selected_node, "on:" + type, method, &err);
	}
	_apply_html_edits(vformat(TTR("Set on:%s"), type), edits, err);
	if (!method.is_empty()) {
		_request_script_stub(method);
	}
}

void HtmlUIEditor::_events_button(Object *p_item, int p_column, int p_id, int p_mouse_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item) {
		return;
	}
	String type = item->get_metadata(0);
	if (p_id == 0) {
		_connect_event(type);
	} else {
		_disconnect_event(type);
	}
}

void HtmlUIEditor::_connect_event(const String &p_type) {
	if (selected_node < 0) {
		return;
	}
	const HtmlSourceNode &n = tree.get(selected_node);
	const HtmlSourceNode::Attr *id = n.find_attribute("id");
	String who = id && !id->value.is_empty() ? id->value : n.tag;
	String method = "_on_" + _identifier_part(who) + "_" + _identifier_part(p_type);
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::set_attribute(source, tree, selected_node, "on:" + p_type, method, &err);
	_apply_html_edits(vformat(TTR("Connect on:%s"), p_type), edits, err);
	if (err.is_empty()) {
		_request_script_stub(method);
	}
}

void HtmlUIEditor::_disconnect_event(const String &p_type) {
	if (selected_node < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::remove_attribute(source, tree, selected_node, "on:" + p_type, &err);
	_apply_html_edits(vformat(TTR("Disconnect on:%s"), p_type), edits, err);
}

static void _collect_html_views(Node *p_node, const String &p_path, Vector<Node *> &r_views) {
	if (p_node->is_class("HtmlView")) {
		Ref<Resource> doc = p_node->get("document");
		if (doc.is_valid() && doc->get_path() == p_path) {
			r_views.push_back(p_node);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_html_views(p_node->get_child(i), p_path, r_views);
	}
}

// Adds `func _on_x(event: HtmlEvent)` to the script that handles this document's events: the HtmlView's own script,
// else the script of the scene root it belongs to, the same way the Signals dock adds a stub.
void HtmlUIEditor::_request_script_stub(const String &p_method) {
	Node *scene = EditorNode::get_singleton()->get_edited_scene();
	Vector<Node *> views;
	if (scene) {
		_collect_html_views(scene, path, views);
	}
	for (int i = 0; i < views.size(); i++) {
		Node *candidates[2] = { views[i], views[i]->get_owner() ? views[i]->get_owner() : scene };
		for (int c = 0; c < 2; c++) {
			Node *target = candidates[c];
			if (!target) {
				continue;
			}
			Ref<Script> script = target->get_script();
			if (script.is_null() || !script->get_language()->can_make_function()) {
				continue;
			}
			if (script->has_method(p_method)) {
				return;
			}
			PackedStringArray args;
			args.push_back("event: HtmlEvent");
			EditorNode::get_singleton()->emit_signal("script_add_function_request", target, p_method, args);
			return;
		}
	}
	_show_status(vformat(TTR("Wrote the handler, but no open scene has an HtmlView using %s with a script: add \"func %s(event)\" yourself."), path.get_file(), p_method), true);
}

// ---- Structure: tree drag and drop, delete, duplicate, move, palette ----

Variant HtmlUIEditor::_dom_get_drag_data(const Point2 &p_point, Control *p_from) {
	TreeItem *item = dom_tree->get_item_at_position(p_point);
	if (!item) {
		return Variant();
	}
	int node = item->get_metadata(0);
	Label *preview = memnew(Label);
	preview->set_text(_node_label(node));
	dom_tree->set_drag_preview(preview);
	Dictionary d;
	d["type"] = "html_ui_node";
	d["node"] = node;
	return d;
}

bool HtmlUIEditor::_dom_can_drop_data(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	Dictionary d = p_data;
	const String type = d.get("type", "");
	if (type == "files" || type == "files_and_dirs") {
		// A file from the FileSystem dock: an image, a component or a style sheet the page can use (task 648).
		return designer && designer->has_file_drops(p_data) && dom_tree->get_item_at_position(p_point);
	}
	if (type != "html_ui_node" && type != "html_ui_insert") {
		return false;
	}
	TreeItem *target = dom_tree->get_item_at_position(p_point);
	if (!target) {
		return false;
	}
	int over = target->get_metadata(0);
	if (type == "html_ui_insert") {
		return true;
	}
	int node = d["node"];
	for (int a = over; a >= 0; a = tree.get(a).parent) {
		if (a == node) {
			return false;
		}
	}
	return true;
}

void HtmlUIEditor::_dom_drop_data(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	Dictionary d = p_data;
	TreeItem *target = dom_tree->get_item_at_position(p_point);
	if (!target) {
		return;
	}
	int over = target->get_metadata(0);
	int section = dom_tree->get_drop_section_at_position(p_point);
	// Dropped on an element that cannot hold it (an image, a paragraph): after it instead.
	if (section == 0 && !HtmlUI::DesignerPatch::can_contain(tree.get(over).tag) && tree.get(over).parent >= 0) {
		section = 1;
	}
	int parent = over, before = -1;
	if (section != 0) {
		parent = tree.get(over).parent;
		before = over;
		if (section > 0) {
			const Vector<int> &siblings = tree.get(parent).children;
			int idx = siblings.find(over);
			before = idx >= 0 && idx + 1 < siblings.size() ? siblings[idx + 1] : -1;
		}
	}
	String err;
	const String drop_type = d.get("type", "");
	if (drop_type == "files" || drop_type == "files_and_dirs") {
		if (designer) {
			designer->drop_files_at(parent, before, p_data);
		}
		return;
	}
	if (String(d.get("type", "")) == "html_ui_insert") {
		const String markup = String(d.get("html", String())).replace("\t", SourceText::detect_indent_unit(source));
		int offset = -1;
		Vector<SourceEdit> edits = HtmlUI::DesignerPatch::insert(source, tree, parent, before, markup, offset, &err);
		pending_select_offset = offset;
		_apply_html_edits(vformat(TTR("Insert %s"), String(d.get("label", "element"))), edits, err);
		return;
	}
	int node = d["node"];
	// A node dropped before itself or after the one before it is where it is.
	Vector<int> nodes;
	nodes.push_back(node);
	if (selection.has(node) && selection.size() > 1) {
		nodes = selection; // Dragging one of several selected elements takes them all.
	}
	Vector<SourceEdit> edits = HtmlUI::DesignerPatch::move(source, tree, nodes, parent, before, &err);
	if (edits.is_empty() && err.is_empty()) {
		return;
	}
	_apply_html_edits(TTR("Move element"), edits, err);
}

Variant HtmlUIEditor::_palette_get_drag_data(const Point2 &p_point, Control *p_from) {
	const int index = palette->get_item_at_position(p_point, true);
	if (index < 0 || index >= PALETTE_COUNT) {
		return Variant();
	}
	Label *preview = memnew(Label);
	preview->set_text(String("<") + PALETTE[index].label + ">");
	palette->set_drag_preview(preview);
	Dictionary d;
	d["type"] = "html_ui_insert";
	d["html"] = String(PALETTE[index].html);
	d["label"] = String("<") + PALETTE[index].label + ">";
	if (designer) {
		designer->set_active(true);
	}
	return d;
}

int HtmlUIEditor::get_palette_size() {
	return PALETTE_COUNT;
}

String HtmlUIEditor::get_palette_label(int p_index) {
	return p_index >= 0 && p_index < PALETTE_COUNT ? String(PALETTE[p_index].label) : String();
}

String HtmlUIEditor::get_palette_html(int p_index) {
	return p_index >= 0 && p_index < PALETTE_COUNT ? String(PALETTE[p_index].html) : String();
}

int HtmlUIEditor::get_kit_palette_size() {
	return KIT_PALETTE_COUNT;
}

String HtmlUIEditor::get_kit_palette_label(int p_index) {
	return p_index >= 0 && p_index < KIT_PALETTE_COUNT ? String(KIT_PALETTE[p_index].label) : String();
}

String HtmlUIEditor::get_kit_palette_html(int p_index) {
	return p_index >= 0 && p_index < KIT_PALETTE_COUNT ? String(KIT_PALETTE[p_index].html) : String();
}

void HtmlUIEditor::_delete_selected() {
	if (selected_node < 0) {
		return;
	}
	String err;
	Vector<int> nodes = selection;
	if (!nodes.has(selected_node)) {
		nodes.push_back(selected_node);
	}
	Vector<SourceEdit> edits = HtmlUI::DesignerPatch::remove(source, tree, nodes, &err);
	_apply_html_edits(nodes.size() > 1 ? vformat(TTR("Delete %d elements"), nodes.size()) : TTR("Delete element"), edits, err);
}

void HtmlUIEditor::_duplicate_selected() {
	if (selected_node < 0) {
		return;
	}
	const HtmlSourceNode &n = tree.get(selected_node);
	if (!n.span.is_valid() || n.parent < 0) {
		return;
	}
	String old_indent = SourceText::only_space_before_on_line(source, n.span.begin) ? SourceText::line_indent(source, n.span.begin) : String();
	String html = SourceText::reindent_following_lines(source.substr(n.span.begin, n.span.end - n.span.begin).replace("\r\n", "\n"), old_indent, String());
	const Vector<int> &siblings = tree.get(n.parent).children;
	int idx = siblings.find(selected_node);
	int before = idx >= 0 && idx + 1 < siblings.size() ? siblings[idx + 1] : -1;
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::insert_element(source, tree, n.parent, before, html, &err);
	if (!edits.is_empty()) {
		pending_select_offset = edits[0].begin + MAX(0, edits[0].replacement.find("<"));
	}
	_apply_html_edits(TTR("Duplicate element"), edits, err);
}

void HtmlUIEditor::_move_selected(int p_direction) {
	if (selected_node < 0) {
		return;
	}
	const HtmlSourceNode &n = tree.get(selected_node);
	if (n.parent < 0) {
		return;
	}
	Vector<int> siblings;
	for (int i = 0; i < tree.get(n.parent).children.size(); i++) {
		int c = tree.get(n.parent).children[i];
		if (tree.get(c).type == HtmlSourceNode::ELEMENT) {
			siblings.push_back(c);
		}
	}
	int idx = siblings.find(selected_node);
	int before = 0;
	if (p_direction < 0) {
		if (idx <= 0) {
			return;
		}
		before = siblings[idx - 1];
	} else {
		if (idx < 0 || idx + 1 >= siblings.size()) {
			return;
		}
		before = idx + 2 < siblings.size() ? siblings[idx + 2] : -1;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::move_element(source, tree, selected_node, n.parent, before, &err);
	_apply_html_edits(TTR("Move element"), edits, err);
}

void HtmlUIEditor::_palette_insert(bool p_inside) {
	Vector<int> selected = palette->get_selected_items();
	if (selected.is_empty()) {
		_show_status(TTR("Pick an element in the list first."), true);
		return;
	}
	if (path.is_empty()) {
		return;
	}
	String html = String(PALETTE[selected[0]].html).replace("\t", SourceText::detect_indent_unit(source));
	int parent, before = -1;
	if (selected_node < 0) {
		parent = tree.get_body_container();
	} else if (p_inside && !HtmlSourceTree::is_void_tag(tree.get(selected_node).tag)) {
		parent = selected_node;
	} else {
		parent = tree.get(selected_node).parent;
		const Vector<int> &siblings = tree.get(parent).children;
		int idx = siblings.find(selected_node);
		before = idx >= 0 && idx + 1 < siblings.size() ? siblings[idx + 1] : -1;
	}
	String err;
	Vector<SourceEdit> edits = HtmlSourcePatcher::insert_element(source, tree, parent, before, html, &err);
	if (!edits.is_empty()) {
		pending_select_offset = edits[0].begin + MAX(0, edits[0].replacement.find("<"));
	}
	_apply_html_edits(vformat(TTR("Insert <%s>"), PALETTE[selected[0]].label), edits, err);
}

void HtmlUIEditor::_palette_activated(int p_index) {
	palette->select(p_index);
	_palette_insert(true);
}

// ---- The Create button of the empty screen (task 648) ----

bool HtmlUIEditor::is_create_button_visible() const {
	return create_button && create_button->is_visible();
}

void HtmlUIEditor::_update_create_button() {
	if (create_button) {
		create_button->set_visible(document.is_null());
	}
}

::Node *HtmlUIEditor::_selected_html_view() const {
	if (test_scene_root) {
		return test_scene_root->is_class("HtmlView") ? test_scene_root : nullptr;
	}
	if (!EditorNode::get_singleton() || !EditorNode::get_singleton()->get_editor_selection()) {
		return nullptr;
	}
	const TypedArray<Node> nodes = EditorNode::get_singleton()->get_editor_selection()->get_selected_nodes();
	if (nodes.size() != 1) {
		return nullptr;
	}
	::Node *node = Object::cast_to<::Node>(nodes[0]);
	return node && node->is_class("HtmlView") ? node : nullptr;
}

String HtmlUIEditor::_default_page_path(const ::Node *p_view) const {
	::Node *root = test_scene_root ? nullptr : (EditorNode::get_singleton() ? EditorNode::get_singleton()->get_edited_scene() : nullptr);
	String dir = "res://";
	if (root && !root->get_scene_file_path().is_empty()) {
		dir = root->get_scene_file_path().get_base_dir().path_join("");
	}
	String base_name = p_view ? String(p_view->get_name()).to_snake_case() : String("page");
	if (base_name.is_empty()) {
		base_name = "page";
	}
	String candidate = dir + base_name + ".html";
	for (int i = 2; FileAccess::exists(candidate) || FileAccess::exists(candidate.get_basename() + ".css"); i++) {
		candidate = dir + vformat("%s_%d.html", base_name, i);
	}
	return candidate;
}

void HtmlUIEditor::_create_pressed() {
	::Node *html_view = _selected_html_view();
	create_view_id = html_view ? html_view->get_instance_id() : ObjectID();
	if (create_dialog) {
		create_dialog->queue_free();
		create_dialog = nullptr;
	}
	{
		// One for each press, gone when it closes: the screen holds no file dialog of its own between presses.
		create_dialog = memnew(EditorFileDialog);
		create_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
		create_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
		create_dialog->set_title(TTR("Create HTML Page"));
		create_dialog->clear_filters();
		create_dialog->add_filter("*.html", TTR("HTML page"));
		create_dialog->connect("file_selected", callable_mp(this, &HtmlUIEditor::_create_path_chosen));
		create_dialog->connect(SceneStringName(visibility_changed), callable_mp(this, &HtmlUIEditor::_create_dialog_visibility));
		add_child(create_dialog);
	}
	create_dialog->set_current_path(_default_page_path(html_view));
	create_dialog->popup_file_dialog();
}

void HtmlUIEditor::_create_dialog_visibility() {
	if (create_dialog && !create_dialog->is_visible()) {
		create_dialog->queue_free();
		create_dialog = nullptr;
	}
}

void HtmlUIEditor::_create_path_chosen(const String &p_path) {
	::Node *html_view = create_view_id.is_valid() ? Object::cast_to<::Node>(ObjectDB::get_instance(create_view_id)) : nullptr;
	String file = p_path;
	if (!file.has_extension("html")) {
		file += ".html";
	}
	create_page(html_view, file);
}

Error HtmlUIEditor::create_page(::Node *p_view, const String &p_path) {
	if (!p_path.begins_with("res://") && !p_path.begins_with("user://")) {
		_show_status(TTR("A page can only be made inside the project."), true);
		return ERR_INVALID_PARAMETER;
	}
	if (!p_path.has_extension("html")) {
		_show_status(TTR("The page's name must end in .html."), true);
		return ERR_INVALID_PARAMETER;
	}
	if (FileAccess::exists(p_path)) {
		_show_status(vformat(TTR("%s is already there. Choose another name, or open it."), p_path.get_file()), true);
		return ERR_ALREADY_EXISTS;
	}
	const String css_path = p_path.get_basename() + ".css";
	const String page_title = p_view ? String(p_view->get_name()) : p_path.get_file().get_basename().capitalize();
	const String page = vformat("<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n\t<meta charset=\"utf-8\">\n\t<title>%s</title>\n\t<link rel=\"stylesheet\" href=\"%s\">\n</head>\n<body>\n\t<h1>%s</h1>\n\t<p>Drag elements here from the Design tab, or type in the Source view.</p>\n</body>\n</html>\n", page_title.xml_escape(), css_path.get_file(), page_title.xml_escape());
	const String sheet = "body {\n\tmargin: 0;\n\tpadding: 16px;\n\tfont: 16px/1.4 sans-serif;\n\tcolor: #eaf0ff;\n}\n";
	Error err = OK;
	{
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
		if (f.is_null()) {
			_show_status(vformat(TTR("%s could not be written."), p_path), true);
			return err == OK ? ERR_CANT_CREATE : err;
		}
		f->store_string(page);
	}
	if (!FileAccess::exists(css_path)) {
		Ref<FileAccess> f = FileAccess::open(css_path, FileAccess::WRITE, &err);
		if (f.is_valid()) {
			f->store_string(sheet);
		}
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
		EditorFileSystem::get_singleton()->update_file(css_path);
	}
	Ref<Resource> doc = ResourceLoader::load(p_path, "", ResourceLoader::CACHE_MODE_REPLACE);
	if (doc.is_null()) {
		_show_status(vformat(TTR("%s was written but could not be opened."), p_path), true);
		return ERR_CANT_OPEN;
	}
	if (p_view) {
		const Ref<Resource> before = p_view->get("document");
		EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
		if (ur) {
			ur->create_action(TTR("Create HTML Page"), UndoRedo::MERGE_DISABLE, p_view);
			ur->add_do_property(p_view, "document", doc);
			ur->add_undo_property(p_view, "document", before);
			ur->commit_action();
		} else {
			p_view->set("document", doc);
		}
		set_node_sheets(p_view->get("stylesheets"));
	}
	edit_document(doc);
	_show_status(vformat(TTR("Created %s and %s."), p_path.get_file(), css_path.get_file()));
	return OK;
}

// ---- Copy, Cut and Paste of elements (task 648) ----

// The headless display server has no clipboard (it prints an error when asked); the others do.
static bool _has_system_clipboard() {
	return DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() != "headless";
}

void HtmlUIEditor::_copy_selected(bool p_cut) {
	if (selected_node < 0) {
		return;
	}
	Vector<int> nodes = selection;
	if (!nodes.has(selected_node)) {
		nodes.push_back(selected_node);
	}
	String err;
	const Vector<String> markups = HtmlUI::DesignerPatch::extract(source, tree, nodes, &err);
	if (markups.is_empty()) {
		_show_status(err.is_empty() ? TTR("Nothing was copied.") : err, true);
		return;
	}
	element_clipboard = markups;
	if (_has_system_clipboard()) {
		DisplayServer::get_singleton()->clipboard_set(String("\n").join(markups));
	}
	if (!p_cut) {
		_show_status(markups.size() > 1 ? vformat(TTR("Copied %d elements."), markups.size()) : TTR("Copied the element."));
		return;
	}
	const Vector<SourceEdit> edits = HtmlUI::DesignerPatch::remove(source, tree, nodes, &err);
	_apply_html_edits(markups.size() > 1 ? vformat(TTR("Cut %d elements"), markups.size()) : TTR("Cut element"), edits, err);
}

// What a paste would put in: the elements Copy kept, unless the system clipboard has been changed since (then its text, when it is HTML).
String HtmlUIEditor::_why_nothing_to_paste(const HtmlUIEditor *p_editor) {
	const String page = _why_no_page(p_editor);
	if (!page.is_empty()) {
		return page;
	}
	String clip;
	if (_has_system_clipboard()) {
		clip = DisplayServer::get_singleton()->clipboard_get().strip_edges();
	}
	if (!clip.is_empty()) {
		return clip.begins_with("<") ? String() : TTR("The clipboard holds text that is not HTML. Copy an element first.");
	}
	return p_editor->element_clipboard.is_empty() ? TTR("Nothing to paste. Copy or cut an element first.") : String();
}

void HtmlUIEditor::_paste_elements() {
	const String why = _why_nothing_to_paste(this);
	if (!why.is_empty()) {
		_show_status(why, true);
		return;
	}
	Vector<String> markups = element_clipboard;
	if (_has_system_clipboard()) {
		const String clip = DisplayServer::get_singleton()->clipboard_get().strip_edges();
		if (!clip.is_empty() && clip != String("\n").join(element_clipboard).strip_edges()) {
			markups.clear();
			markups.push_back(clip.replace("\r\n", "\n"));
		}
	}
	if (designer) {
		designer->paste_near_selection(markups, markups.size() > 1 ? vformat(TTR("Paste %d elements"), markups.size()) : TTR("Paste element"));
	}
}

// ---- Plugin ----

bool HtmlUIEditorPlugin::handles(Object *p_object) const {
	return p_object && (p_object->is_class("HtmlDocument") || p_object->is_class("CssStyleSheet"));
}

void HtmlUIEditorPlugin::edit(Object *p_object) {
	if (!p_object) {
		return;
	}
	Resource *res = Object::cast_to<Resource>(p_object);
	if (res && !editor->is_editing(res)) {
		// Opened as a file, not through a node: the sheets of an HtmlView of the edited scene that shows this page apply, as in the
		// game (none when no view shows it).
		Array sheets;
		Node *root = EditorNode::get_singleton()->get_edited_scene();
		if (root && !res->get_path().is_empty()) {
			Vector<Node *> views;
			_collect_html_views(root, res->get_path(), views);
			if (!views.is_empty()) {
				sheets = views[0]->get("stylesheets");
			}
		}
		editor->set_node_sheets(sheets);
		editor->edit_document(Ref<Resource>(res));
	}
}

void HtmlUIEditorPlugin::_connect_selection() {
	EditorSelection *selection = EditorNode::get_singleton()->get_editor_selection();
	if (selection && !selection->is_connected("selection_changed", callable_mp(this, &HtmlUIEditorPlugin::_selection_changed))) {
		selection->connect("selection_changed", callable_mp(this, &HtmlUIEditorPlugin::_selection_changed));
	}
}

// Selecting one HtmlView in the Scene dock opens its document in the UI screen (without switching to it), with that view's
// stylesheets applied in the preview, as the running game shows it.
void HtmlUIEditorPlugin::_selection_changed() {
	EditorSelection *selection = EditorNode::get_singleton()->get_editor_selection();
	if (!selection) {
		return;
	}
	const TypedArray<Node> nodes = selection->get_selected_nodes();
	if (nodes.size() != 1) {
		return;
	}
	Node *node = Object::cast_to<Node>(nodes[0]);
	if (!node || !node->is_class("HtmlView")) {
		return;
	}
	const Ref<Resource> doc = node->get("document");
	if (doc.is_null()) {
		return;
	}
	editor->set_node_sheets(node->get("stylesheets"));
	if (!editor->is_editing(doc.ptr())) {
		editor->edit_document(doc);
	}
}

void HtmlUIEditorPlugin::make_visible(bool p_visible) {
	if (p_visible) {
		editor->open();
	}
}

void HtmlUIEditorPlugin::set_current() {
	editor->make_visible();
}

void HtmlUIEditorPlugin::clear() {
	editor->clear_document();
}

// The Source view saves itself a moment after typing stops. Save, Run and quit do not wait for that moment (apply_changes is called
// before a scene is saved or run, save_external_data when the quit dialog's Save is chosen), and quit lists the file when it holds
// typing that is not saved: what the script editor does for its own unsaved files.
String HtmlUIEditorPlugin::get_unsaved_status(const String &p_for_scene) const {
	if (!editor->has_unsaved_source()) {
		return String();
	}
	const String file = editor->get_unsaved_source_file();
	if (!p_for_scene.is_empty() && !editor->get_document_path().contains(p_for_scene.get_file())) {
		return String(); // Closing a scene: only what is built into it.
	}
	PackedStringArray message;
	message.push_back(p_for_scene.is_empty() ? TTR("Save changes to the following file(s) before quitting?") : TTR("There are unsaved changes in the following built-in resource(s)"));
	message.push_back(file);
	return String("\n").join(message);
}

void HtmlUIEditorPlugin::save_external_data() {
	if (editor->has_external_clash()) {
		editor->ask_external_clash_again(); // Saving cannot write either text: the question is asked again.
	}
	editor->flush_save();
}

void HtmlUIEditorPlugin::apply_changes() {
	editor->flush_save();
}

void HtmlUIEditor::_audit_run() {
	audit_list->clear();
	audit_issues = Array();
	if (!view) {
		return;
	}
	view->call("update_now");
	audit_issues = view->call("audit_accessibility");
	for (int i = 0; i < audit_issues.size(); i++) {
		const Dictionary d = audit_issues[i];
		const String severity = d["severity"];
		audit_list->add_item(vformat("%s  %s: %s", severity == "error" ? String("[!]") : String("[?]"), String(d["selector"]), String(d["message"])));
		audit_list->set_item_tooltip(i, String(d["type"]) + ": " + String(d["message"]));
	}
	_show_status(audit_issues.is_empty() ? TTR("Accessibility audit: nothing found.") : vformat(TTR("Accessibility audit: %d findings."), audit_issues.size()), !audit_issues.is_empty());
}

void HtmlUIEditor::_audit_selected(int p_index) {
	if (p_index < 0 || p_index >= audit_issues.size()) {
		return;
	}
	const Dictionary d = audit_issues[p_index];
	const int node = _node_for_element(d["element"]);
	if (node >= 0) {
		_select_node(node);
	}
}

HtmlUIEditorPlugin::HtmlUIEditorPlugin() {
	editor = memnew(HtmlUIEditor);
	// The selected element's rows in the Inspector (html_ui_element_inspector.h).
	element_inspector_plugin.instantiate();
	add_inspector_plugin(element_inspector_plugin);
	EditorDockManager::get_singleton()->add_dock(editor);
	// The element tree: a dock below Scene, with FileSystem (Editor > Editor Layout keeps where the user put it).
	EditorDockManager::get_singleton()->add_dock(editor->get_elements_dock());
	// Source and the cascade: two tabs of the bottom panel, beside Output and Debugger, closed until chosen so the page has the screen.
	EditorDockManager::get_singleton()->add_dock(editor->get_source_dock());
	EditorDockManager::get_singleton()->add_dock(editor->get_styles_dock());
	// The colour variables of the project's style sheets in every colour picker (stylesheet_colors.h); after the editor has finished
	// starting, since it reads EditorFileSystem.
	callable_mp_static(&EditorStylesheetColors::create).call_deferred();
	// A property can follow one of those variables (stylesheet_link_editor.h): the link button in the inspector's rows.
	StylesheetLinkEditor::install();
	// The HTML/CSS language service's project index (editor_html_language.h), the same way.
	callable_mp_static(&EditorHtmlLanguage::create).call_deferred();
	// Project > Tools > Add UI Kit...
	EditorNode::get_singleton()->add_tool_menu_item(TTR("Add UI Kit..."), callable_mp_static(&HtmlUI::UiKitInstaller::show_dialog));
	EditorNode::get_singleton()->add_tool_menu_item(TTR("Import Design Tokens..."), callable_mp_static(&HtmlUITokensImportDialog::show_dialog));
	// Project > Tools > Preview Theme Variant: the project as dark, high-contrast or at a larger rem, in the editor only.
	HtmlUI::ThemeVariantPreview::install();
	// The outline, size handles and pointer reach of an HtmlView3D panel in the 3D viewport.
	callable_mp(this, &HtmlUIEditorPlugin::_add_panel_gizmo).call_deferred();
	// Follow the Scene dock: selecting an HtmlView opens its document here.
	callable_mp(this, &HtmlUIEditorPlugin::_connect_selection).call_deferred();
}

void HtmlUIEditorPlugin::_add_panel_gizmo() {
	Ref<HtmlView3DGizmoPlugin> g;
	g.instantiate();
	panel_gizmo = g;
	add_node_3d_gizmo_plugin(panel_gizmo);
}

HtmlUIEditorPlugin::~HtmlUIEditorPlugin() {
	if (element_inspector_plugin.is_valid()) {
		remove_inspector_plugin(element_inspector_plugin);
	}
	if (panel_gizmo.is_valid()) {
		remove_node_3d_gizmo_plugin(panel_gizmo);
	}
	StylesheetLinkEditor::uninstall();
	HtmlUI::ThemeVariantPreview::uninstall();
	EditorNode::get_singleton()->remove_tool_menu_item(TTR("Add UI Kit..."));
	EditorNode::get_singleton()->remove_tool_menu_item(TTR("Import Design Tokens..."));
	EditorStylesheetColors::destroy();
	EditorHtmlLanguage::destroy();
}

Dictionary HtmlUIEditor::get_designer_state() const {
	return designer ? designer->get_state() : Dictionary();
}
