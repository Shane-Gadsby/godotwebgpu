/**************************************************************************/
/*  html_ui_tools.cpp                                                     */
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

#include "html_ui_tools.h"

#include "../view/html_element.h"
#include "../view/html_view.h"
#include "html_preview_map.h"
#include "html_ui_editor_plugin.h"
#include "style_files.h"

#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_log.h"
#include "editor/editor_node.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/check_button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// The visual edit overlay

static const Color HANDLE_COLOR = Color(0.2, 0.55, 1.0, 1.0);
static const Color DRAG_COLOR = Color(1.0, 0.6, 0.15, 1.0);
static const Color GUIDE_COLOR = Color(1.0, 0.25, 0.75, 0.95);

void HtmlUIVisualOverlay::_bind_methods() {
	ADD_SIGNAL(MethodInfo("element_clicked", PropertyInfo(Variant::VECTOR2, "position")));
	ADD_SIGNAL(MethodInfo("drag_updated", PropertyInfo(Variant::PACKED_STRING_ARRAY, "names"), PropertyInfo(Variant::PACKED_STRING_ARRAY, "values")));
	ADD_SIGNAL(MethodInfo("drag_committed", PropertyInfo(Variant::PACKED_STRING_ARRAY, "names"), PropertyInfo(Variant::PACKED_STRING_ARRAY, "values"), PropertyInfo(Variant::STRING, "description")));
	ADD_SIGNAL(MethodInfo("drag_cancelled"));
	ADD_SIGNAL(MethodInfo("drag_refused", PropertyInfo(Variant::STRING, "reason")));
}

float HtmlUIVisualOverlay::_zoom() const {
	const float z = get_global_transform().get_scale().x;
	return z > 0.001f ? z : 1.0f;
}

Rect2 HtmlUIVisualOverlay::_handle_rect(VisualHandle p_handle) const {
	const Rect2 r = active_handle != VH_NONE && dragged ? last.rect : target.border_rect;
	const float s = 8.0f / _zoom();
	Point2 c;
	switch (p_handle) {
		case VH_N:
			c = Point2(r.position.x + r.size.x / 2, r.position.y);
			break;
		case VH_NE:
			c = Point2(r.get_end().x, r.position.y);
			break;
		case VH_E:
			c = Point2(r.get_end().x, r.position.y + r.size.y / 2);
			break;
		case VH_SE:
			c = r.get_end();
			break;
		case VH_S:
			c = Point2(r.position.x + r.size.x / 2, r.get_end().y);
			break;
		case VH_SW:
			c = Point2(r.position.x, r.get_end().y);
			break;
		case VH_W:
			c = Point2(r.position.x, r.position.y + r.size.y / 2);
			break;
		case VH_NW:
			c = r.position;
			break;
		default:
			return r;
	}
	return Rect2(c - Vector2(s, s) / 2, Vector2(s, s));
}

VisualHandle HtmlUIVisualOverlay::_handle_at(const Point2 &p_point) const {
	if (!has_target) {
		return VH_NONE;
	}
	static const VisualHandle order[8] = { VH_SE, VH_NE, VH_SW, VH_NW, VH_E, VH_S, VH_N, VH_W };
	const bool flow = target.position != "absolute" && target.position != "fixed" && target.position != "relative";
	for (VisualHandle h : order) {
		if (flow && h != VH_SE && h != VH_E && h != VH_S) {
			continue; // The flow decides where an element starts: only its far edges resize it.
		}
		if (_handle_rect(h).grow(3.0f / _zoom()).has_point(p_point)) {
			return h;
		}
	}
	return target.border_rect.has_point(p_point) ? VH_MOVE : VH_NONE;
}

void HtmlUIVisualOverlay::set_editing(bool p_editing) {
	editing = p_editing;
	set_mouse_filter(p_editing ? MOUSE_FILTER_STOP : MOUSE_FILTER_IGNORE);
	active_handle = VH_NONE;
	queue_redraw();
}

void HtmlUIVisualOverlay::set_target(const VisualTarget &p_target, const VisualSnap &p_snap) {
	target = p_target;
	snap = p_snap;
	has_target = true;
	queue_redraw();
}

void HtmlUIVisualOverlay::clear_target() {
	has_target = false;
	active_handle = VH_NONE;
	queue_redraw();
}

void HtmlUIVisualOverlay::_update_drag(const Point2 &p_point, bool p_shift, bool p_alt) {
	Vector2 delta = p_point - press;
	if (p_shift && active_handle == VH_MOVE) {
		if (Math::abs(delta.x) > Math::abs(delta.y)) {
			delta.y = 0;
		} else {
			delta.x = 0;
		}
	}
	if (!dragged && delta.length() < 3.0f / _zoom()) {
		return;
	}
	dragged = true;
	last = VisualEdit::drag(target, active_handle, delta, snap_enabled && !p_alt ? &snap : nullptr, 6.0f / _zoom());
	if (last.ok) {
		PackedStringArray names, values;
		for (const StyleProperty &p : last.properties) {
			names.push_back(p.name);
			values.push_back(p.value);
		}
		emit_signal(SNAME("drag_updated"), names, values);
	}
	queue_redraw();
}

void HtmlUIVisualOverlay::_end_drag(bool p_commit) {
	const bool was_dragged = dragged;
	const bool ok = last.ok && !last.properties.is_empty();
	const VisualEditResult result = last;
	active_handle = VH_NONE;
	dragged = false;
	last = VisualEditResult();
	if (was_dragged && p_commit && ok) {
		PackedStringArray names, values;
		for (const StyleProperty &p : result.properties) {
			names.push_back(p.name);
			values.push_back(p.value);
		}
		emit_signal(SNAME("drag_committed"), names, values, result.describe());
	} else if (was_dragged) {
		if (p_commit && !result.ok && !result.error.is_empty()) {
			emit_signal(SNAME("drag_refused"), result.error);
		}
		emit_signal(SNAME("drag_cancelled"));
	}
	queue_redraw();
}

void HtmlUIVisualOverlay::gui_input(const Ref<InputEvent> &p_event) {
	if (!editing) {
		return;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			const VisualHandle h = _handle_at(mb->get_position());
			if (h == VH_NONE) {
				emit_signal(SNAME("element_clicked"), mb->get_position());
			} else {
				active_handle = h;
				press = mb->get_position();
				dragged = false;
				last = VisualEditResult();
			}
		} else if (active_handle != VH_NONE) {
			_end_drag(true);
		}
		accept_event();
		return;
	}
	if (mb.is_valid() && mb->get_button_index() == MouseButton::RIGHT && mb->is_pressed() && active_handle != VH_NONE) {
		_end_drag(false);
		accept_event();
		return;
	}
	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::ESCAPE && active_handle != VH_NONE) {
		_end_drag(false);
		accept_event();
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		if (active_handle != VH_NONE) {
			_update_drag(mm->get_position(), mm->is_shift_pressed(), mm->is_alt_pressed());
		} else {
			const VisualHandle h = _handle_at(mm->get_position());
			if (h != hover_handle) {
				hover_handle = h;
				queue_redraw();
			}
		}
		accept_event();
	}
}

Control::CursorShape HtmlUIVisualOverlay::get_cursor_shape(const Point2 &p_pos) const {
	if (!editing) {
		return CURSOR_ARROW;
	}
	switch (active_handle != VH_NONE ? active_handle : hover_handle) {
		case VH_MOVE:
			return CURSOR_MOVE;
		case VH_N:
		case VH_S:
			return CURSOR_VSIZE;
		case VH_E:
		case VH_W:
			return CURSOR_HSIZE;
		case VH_NE:
		case VH_SW:
			return CURSOR_BDIAGSIZE;
		case VH_NW:
		case VH_SE:
			return CURSOR_FDIAGSIZE;
		default:
			return CURSOR_ARROW;
	}
}

void HtmlUIVisualOverlay::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW || !editing || !has_target) {
		return;
	}
	const float px = 1.0f / _zoom();
	const bool dragging = active_handle != VH_NONE && dragged;
	if (dragging) {
		for (float x : last.guides_x) {
			draw_line(Point2(x, 0), Point2(x, get_size().y), GUIDE_COLOR, px);
		}
		for (float y : last.guides_y) {
			draw_line(Point2(0, y), Point2(get_size().x, y), GUIDE_COLOR, px);
		}
		draw_rect(last.rect, Color(DRAG_COLOR, 0.15));
		draw_rect(last.rect, DRAG_COLOR, false, 2.0f * px);
		Ref<Font> font = get_theme_default_font();
		if (font.is_valid() && last.ok) {
			const String text = last.describe();
			const int fs = int(Math::round(12.0f / _zoom()));
			const Size2 ts = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
			const Point2 at = Point2(last.rect.position.x, last.rect.get_end().y + ts.y + 6 * px);
			draw_rect(Rect2(at - Vector2(4, ts.y) * px, ts + Vector2(8, 6) * px), Color(0.1, 0.12, 0.18, 0.92));
			draw_string(font, at, text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color(1, 1, 1));
		}
	} else {
		draw_rect(target.border_rect, HANDLE_COLOR, false, 1.5f * px);
	}
	static const VisualHandle all[8] = { VH_N, VH_NE, VH_E, VH_SE, VH_S, VH_SW, VH_W, VH_NW };
	const bool flow = target.position != "absolute" && target.position != "fixed" && target.position != "relative";
	for (VisualHandle h : all) {
		if (flow && h != VH_SE && h != VH_E && h != VH_S) {
			continue;
		}
		const Rect2 hr = _handle_rect(h);
		draw_rect(hr, Color(1, 1, 1));
		draw_rect(hr, dragging ? DRAG_COLOR : HANDLE_COLOR, false, px);
	}
}

void HtmlUIVisualOverlay::test_press(const Point2 &p_point) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_point);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(true);
	gui_input(mb);
}

void HtmlUIVisualOverlay::test_motion(const Point2 &p_point, bool p_alt) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_point);
	mm->set_alt_pressed(p_alt);
	gui_input(mm);
}

void HtmlUIVisualOverlay::test_release(const Point2 &p_point) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_point);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(false);
	gui_input(mb);
}

// ---------------------------------------------------------------------------------------------------------------------
// The keyframe timeline

void HtmlUIKeyframeTimeline::_bind_methods() {
	ADD_SIGNAL(MethodInfo("block_selected", PropertyInfo(Variant::INT, "block"), PropertyInfo(Variant::INT, "offset_index")));
	ADD_SIGNAL(MethodInfo("offset_moved", PropertyInfo(Variant::INT, "block"), PropertyInfo(Variant::INT, "offset_index"), PropertyInfo(Variant::FLOAT, "fraction")));
	ADD_SIGNAL(MethodInfo("scrubbed", PropertyInfo(Variant::FLOAT, "fraction")));
	ADD_SIGNAL(MethodInfo("add_requested", PropertyInfo(Variant::FLOAT, "fraction")));
}

Size2 HtmlUIKeyframeTimeline::get_minimum_size() const {
	return Size2(240, 64) * EDSCALE;
}

Rect2 HtmlUIKeyframeTimeline::_track() const {
	const float pad = 18.0f * EDSCALE;
	return Rect2(Point2(pad, 26.0f * EDSCALE), Size2(MAX(get_size().x - pad * 2, 10.0f), 22.0f * EDSCALE));
}

float HtmlUIKeyframeTimeline::_fraction_at(float p_x, bool p_fine) const {
	const Rect2 t = _track();
	float f = CLAMP((p_x - t.position.x) / t.size.x, 0.0f, 1.0f);
	return p_fine ? Math::round(f * 1000.0f) / 1000.0f : Math::round(f * 100.0f) / 100.0f;
}

int HtmlUIKeyframeTimeline::_marker_at(const Point2 &p_point) const {
	const Rect2 t = _track();
	int best = -1;
	float best_d = 10.0f * EDSCALE;
	for (int i = 0; i < markers.size(); i++) {
		const float x = t.position.x + t.size.x * markers[i].fraction;
		const float d = Math::abs(p_point.x - x);
		if (d < best_d && Math::abs(p_point.y - (t.position.y + t.size.y / 2)) < 16.0f * EDSCALE) {
			best_d = d;
			best = i;
		}
	}
	return best;
}

void HtmlUIKeyframeTimeline::set_blocks(const Vector<Vector<float>> &p_offsets, int p_selected) {
	markers.clear();
	for (int b = 0; b < p_offsets.size(); b++) {
		for (int o = 0; o < p_offsets[b].size(); o++) {
			Marker m;
			m.block = b;
			m.offset_index = o;
			m.fraction = p_offsets[b][o];
			markers.push_back(m);
		}
	}
	selected_block = p_selected;
	queue_redraw();
}

void HtmlUIKeyframeTimeline::set_playhead(float p_fraction) {
	playhead = CLAMP(p_fraction, 0.0f, 1.0f);
	queue_redraw();
}

void HtmlUIKeyframeTimeline::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			const int m = _marker_at(mb->get_position());
			if (m >= 0) {
				dragging = m;
				drag_fraction = markers[m].fraction;
				emit_signal(SNAME("block_selected"), markers[m].block, markers[m].offset_index);
			} else if (mb->is_double_click()) {
				emit_signal(SNAME("add_requested"), _fraction_at(mb->get_position().x, mb->is_shift_pressed()));
			} else {
				scrubbing = true;
				set_playhead(_fraction_at(mb->get_position().x, true));
				emit_signal(SNAME("scrubbed"), playhead);
			}
		} else {
			if (dragging >= 0) {
				const Marker m = markers[dragging];
				dragging = -1;
				if (Math::abs(drag_fraction - m.fraction) > 0.0001f) {
					emit_signal(SNAME("offset_moved"), m.block, m.offset_index, drag_fraction);
				}
			}
			scrubbing = false;
		}
		accept_event();
		queue_redraw();
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		if (dragging >= 0) {
			drag_fraction = _fraction_at(mm->get_position().x, mm->is_shift_pressed());
			queue_redraw();
		} else if (scrubbing) {
			set_playhead(_fraction_at(mm->get_position().x, true));
			emit_signal(SNAME("scrubbed"), playhead);
		}
		accept_event();
	}
}

void HtmlUIKeyframeTimeline::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Rect2 t = _track();
	draw_rect(Rect2(Point2(), get_size()), Color(0.1, 0.11, 0.14));
	draw_rect(t, Color(0.18, 0.2, 0.26));
	Ref<Font> font = get_theme_default_font();
	const int fs = MAX(10, get_theme_default_font_size() - 2);
	for (int i = 0; i <= 10; i++) {
		const float x = t.position.x + t.size.x * i / 10.0f;
		draw_line(Point2(x, t.position.y), Point2(x, t.get_end().y), Color(1, 1, 1, i % 5 == 0 ? 0.3 : 0.12));
		if (font.is_valid() && i % 5 == 0) {
			const String label = itos(i * 10) + "%";
			draw_string(font, Point2(x - font->get_string_size(label, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x / 2, t.position.y - 6 * EDSCALE), label, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color(1, 1, 1, 0.6));
		}
	}
	const float cy = t.position.y + t.size.y / 2;
	const float r = 7.0f * EDSCALE;
	for (int i = 0; i < markers.size(); i++) {
		const float f = i == dragging ? drag_fraction : markers[i].fraction;
		const float x = t.position.x + t.size.x * f;
		Vector<Vector2> diamond;
		diamond.push_back(Point2(x, cy - r));
		diamond.push_back(Point2(x + r, cy));
		diamond.push_back(Point2(x, cy + r));
		diamond.push_back(Point2(x - r, cy));
		const bool selected = markers[i].block == selected_block;
		draw_colored_polygon(diamond, selected ? Color(1.0, 0.7, 0.2) : Color(0.55, 0.65, 0.9));
		diamond.push_back(diamond[0]);
		draw_polyline(diamond, Color(0, 0, 0, 0.6), 1.0f);
	}
	const float px = t.position.x + t.size.x * playhead;
	draw_line(Point2(px, t.position.y - 4 * EDSCALE), Point2(px, t.get_end().y + 4 * EDSCALE), Color(1.0, 0.3, 0.3), 2.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// Tools

HtmlUIEditorTools::HtmlUIEditorTools(HtmlUIEditor *p_editor) :
		editor(p_editor) {
}

HtmlUIEditorTools::~HtmlUIEditorTools() {
}

void HtmlUIEditorTools::build_toolbar(Container *p_bar) {
	edit_toggle = memnew(Button);
	edit_toggle->set_name("MoveResizeTool");
	edit_toggle->set_toggle_mode(true);
	edit_toggle->set_theme_type_variation("FlatButton");
	edit_toggle->set_accessibility_name(TTRC("Move and Resize"));
	edit_toggle->set_tooltip_text(TTR("Move and Resize: drag the selected element in the preview to move it, drag a handle to resize it. The result is written as CSS. Hold Alt to turn snapping off for one drag, Shift to keep a move on one axis."));
	edit_toggle->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIEditorTools::_edit_toggled));
	p_bar->add_child(edit_toggle);
	write_target = memnew(OptionButton);
	write_target->add_item(TTR("Write to style attribute"), 0);
	write_target->add_item(TTR("Write to the matched rule"), 1);
	write_target->set_tooltip_text(TTR("Where a move or resize goes: the element's own style attribute, or the rule that already styles it."));
	p_bar->add_child(write_target);
	snap_check = memnew(Button);
	snap_check->set_name("SnapTool");
	snap_check->set_toggle_mode(true);
	snap_check->set_theme_type_variation("FlatButton");
	snap_check->set_accessibility_name(TTRC("Snap"));
	snap_check->set_pressed(true);
	snap_check->set_tooltip_text(TTR("Snap: snap to the edges and centres of the siblings and the parent."));
	snap_check->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIEditorTools::_snap_toggled));
	p_bar->add_child(snap_check);
}

void HtmlUIEditorTools::build_overlay(Control *p_stage) {
	visual = memnew(HtmlUIVisualOverlay);
	visual->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	visual->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	p_stage->add_child(visual);
	visual->connect("element_clicked", callable_mp(this, &HtmlUIEditorTools::_visual_click));
	visual->connect("drag_updated", callable_mp(this, &HtmlUIEditorTools::_visual_update));
	visual->connect("drag_committed", callable_mp(this, &HtmlUIEditorTools::_visual_commit));
	visual->connect("drag_cancelled", callable_mp(this, &HtmlUIEditorTools::_visual_cancel));
	visual->connect("drag_refused", callable_mp(editor, &HtmlUIEditor::_show_status).bind(true));
}

void HtmlUIEditorTools::build_tabs(TabContainer *p_tabs) {
	p_tabs->set_clip_tabs(true); // The tabs scroll when they do not fit: the preview keeps its room.
	VBoxContainer *box = memnew(VBoxContainer);
	box->set_name(TTR("Warnings"));
	p_tabs->add_child(box);
	warnings_summary = memnew(Label);
	warnings_summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	box->add_child(warnings_summary);
	warnings_tree = memnew(Tree);
	warnings_tree->set_columns(2);
	warnings_tree->set_hide_root(true);
	warnings_tree->set_column_titles_visible(true);
	warnings_tree->set_column_title(0, TTR("Where"));
	warnings_tree->set_column_title(1, TTR("What"));
	warnings_tree->set_column_expand_ratio(0, 2);
	warnings_tree->set_column_expand_ratio(1, 5);
	warnings_tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	warnings_tree->connect("item_activated", callable_mp(this, &HtmlUIEditorTools::_warning_activated));
	box->add_child(warnings_tree);

	keyframes = memnew(HtmlUIKeyframesPanel(this));
	keyframes->set_name(TTR("Animations"));
	p_tabs->add_child(keyframes);
}

void HtmlUIEditorTools::set_write_to_rule(bool p_rule) {
	write_target->select(p_rule ? 1 : 0);
}

void HtmlUIEditorTools::set_visual_editing(bool p_on) {
	edit_toggle->set_pressed(p_on);
}

void HtmlUIEditorTools::set_snap(bool p_on) {
	snap_check->set_pressed(p_on);
}

Control *HtmlUIEditorTools::get_edit_toggle() const {
	return edit_toggle;
}

Control *HtmlUIEditorTools::get_snap_check() const {
	return snap_check;
}

bool HtmlUIEditorTools::is_visual_editing() const {
	return edit_toggle && edit_toggle->is_pressed();
}

bool HtmlUIEditorTools::is_snap() const {
	return snap_check && snap_check->is_pressed();
}

bool HtmlUIEditorTools::is_write_to_rule() const {
	return write_target && write_target->get_selected() == 1;
}

bool HtmlUIEditorTools::select_element_by_id(const String &p_id) {
	for (int n = 1; n < editor->tree.nodes.size(); n++) {
		const HtmlUI::HtmlSourceNode &node = editor->tree.get(n);
		const HtmlUI::HtmlSourceNode::Attr *id = node.find_attribute("id");
		if (node.type == HtmlUI::HtmlSourceNode::ELEMENT && id && id->value == p_id) {
			editor->_select_node(n);
			return true;
		}
	}
	return false;
}

void HtmlUIEditorTools::_edit_toggled(bool p_on) {
	visual->set_editing(p_on);
	if (!p_on) {
		_clear_live();
	}
	selection_changed();
}

void HtmlUIEditorTools::_snap_toggled(bool p_on) {
	visual->set_snap_enabled(p_on);
}

void HtmlUIEditorTools::_visual_click(const Point2 &p_point) {
	HtmlView *hv = Object::cast_to<HtmlView>(editor->view);
	if (!hv) {
		return;
	}
	Ref<HtmlElement> el = hv->get_element_at_point(p_point);
	if (el.is_valid()) {
		editor->_select_node(editor->_node_for_element(el));
	}
}

void HtmlUIEditorTools::_clear_live() {
	HtmlView *hv = Object::cast_to<HtmlView>(editor->view);
	Ref<HtmlElement> el = hv && editor->selected_node >= 0 ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selected_node)) : Ref<HtmlElement>();
	if (el.is_valid()) {
		for (const String &n : live_properties) {
			el->set_style(n, String());
		}
	}
	live_properties.clear();
}

void HtmlUIEditorTools::_visual_update(const PackedStringArray &p_names, const PackedStringArray &p_values) {
	HtmlView *hv = Object::cast_to<HtmlView>(editor->view);
	Ref<HtmlElement> el = hv && editor->selected_node >= 0 ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selected_node)) : Ref<HtmlElement>();
	if (el.is_null()) {
		return;
	}
	editor->overlay->clear_selection(); // The element is being moved: the box of where it was no longer applies.
	editor->overlay->clear_hover();
	// A property written by an earlier update of this drag and not by this one goes back.
	for (int i = live_properties.size() - 1; i >= 0; i--) {
		if (!p_names.has(live_properties[i])) {
			el->set_style(live_properties[i], String());
			live_properties.remove_at(i);
		}
	}
	for (int i = 0; i < p_names.size(); i++) {
		el->set_style(p_names[i], p_values[i]);
		if (!live_properties.has(p_names[i])) {
			live_properties.push_back(p_names[i]);
		}
	}
	hv->update_now();
}

void HtmlUIEditorTools::_visual_cancel() {
	_clear_live();
	selection_changed();
}

void HtmlUIEditorTools::_visual_commit(const PackedStringArray &p_names, const PackedStringArray &p_values, const String &p_description) {
	_clear_live();
	Vector<StyleProperty> props;
	for (int i = 0; i < p_names.size(); i++) {
		props.push_back({ p_names[i], p_values[i] });
	}
	write_properties(props, vformat(TTR("Move or resize: %s"), p_description), write_target->get_selected() == 1);
}

bool HtmlUIEditorTools::is_snap_enabled() const {
	return snap_check && snap_check->is_pressed();
}

bool HtmlUIEditorTools::is_writing_to_rule() const {
	return write_target && write_target->get_selected() == 1;
}

bool HtmlUIEditorTools::write_properties(const Vector<StyleProperty> &p_properties, const String &p_action, bool p_to_rule) {
	if (editor->selected_node < 0 || !editor->tree.is_valid_node(editor->selected_node)) {
		return false;
	}
	String err;
	if (p_to_rule) {
		HtmlView *hv = Object::cast_to<HtmlView>(editor->view);
		Ref<HtmlElement> el = hv ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selected_node)) : Ref<HtmlElement>();
		Array matched = el.is_valid() ? hv->get_matched_declarations(el) : Array();
		// The rule that sets most of the properties already; with none, the first rule that is not the user agent's.
		Dictionary best;
		int best_score = -1;
		for (int i = 0; i < matched.size(); i++) {
			Dictionary e = matched[i];
			const String kind = e.get("kind", String());
			if (kind != "style" && kind != "link") {
				continue;
			}
			int score = 0;
			for (int j = 0; j < matched.size(); j++) {
				Dictionary f = matched[j];
				if (String(f.get("kind", String())) == kind && String(f.get("selector", String())) == String(e.get("selector", String())) && int(f.get("rule_index", -1)) == int(e.get("rule_index", -2)) && String(f.get("sheet_path", String())) == String(e.get("sheet_path", String()))) {
					for (const StyleProperty &p : p_properties) {
						if (String(f.get("property", String())) == p.name && !bool(f.get("overridden", false)) && !bool(f.get("invalid", false))) {
							score++;
						}
					}
				}
			}
			if (score > best_score) {
				best_score = score;
				best = e;
			}
		}
		if (!best.is_empty()) {
			const String kind = best["kind"];
			const String selector = best.get("selector", String());
			const int rule = best.get("rule_index", -1);
			if (kind == "style") {
				const int style_el = editor->_find_style_element(best.get("style_index", 0));
				if (style_el >= 0 && !editor->tree.get(style_el).children.is_empty()) {
					const HtmlUI::HtmlSourceNode &text = editor->tree.get(editor->tree.get(style_el).children[0]);
					const String css = editor->source.substr(text.span.begin, text.span.end - text.span.begin);
					String new_css;
					if (!StyleWriter::rule_text(css, selector, rule, p_properties, new_css, &err)) {
						editor->_show_status(err, true);
						return false;
					}
					editor->_commit_source(p_action, editor->source.substr(0, text.span.begin) + new_css + editor->source.substr(text.span.end));
					editor->_show_status(vformat(TTR("%s, written to %s"), p_action, selector));
					return true;
				}
			} else {
				const String sheet = best.get("sheet_path", String());
				if (!sheet.is_empty()) {
					const String css = HtmlUIStyleFiles::TextSource().get_text(sheet); // A built-in sheet has no file.
					String new_css;
					if (!StyleWriter::rule_text(css, selector, rule, p_properties, new_css, &err)) {
						editor->_show_status(err, true);
						return false;
					}
					editor->_commit_file_text(p_action, sheet, css, new_css);
					editor->_show_status(vformat(TTR("%s, written to %s in %s"), p_action, selector, sheet.get_file()));
					return true;
				}
			}
		}
		editor->_show_status(TTR("No stylesheet rule styles this element, so the change went to its style attribute."));
	}
	Vector<SourceEdit> edits = StyleWriter::inline_edits(editor->source, editor->tree, editor->selected_node, p_properties, &err);
	editor->_apply_html_edits(p_action, edits, err);
	return err.is_empty();
}

void HtmlUIEditorTools::selection_changed() {
	if (!visual) {
		return;
	}
	HtmlView *hv = Object::cast_to<HtmlView>(editor->view);
	if (!visual->is_editing() || !hv || editor->selected_node < 0) {
		visual->clear_target();
		return;
	}
	Ref<HtmlElement> el = hv->query_selector(vformat("[data-hu-n=\"%d\"]", editor->selected_node));
	VisualTarget target;
	if (el.is_null() || !VisualEdit::read_target(hv, el, target)) {
		visual->clear_target();
		return;
	}
	visual->set_target(target, VisualEdit::read_snap(hv, el));
}

// ---- Warnings ----

void HtmlUIEditorTools::document_reloaded() {
	_refresh_warnings();
	if (keyframes) {
		Vector<HtmlUIKeyframesPanel::CssSource> sources;
		for (int n = 1; n < editor->tree.nodes.size(); n++) {
			const HtmlUI::HtmlSourceNode &node = editor->tree.get(n);
			if (node.type != HtmlUI::HtmlSourceNode::ELEMENT) {
				continue;
			}
			if (node.tag == "style" && !node.children.is_empty()) {
				const HtmlUI::HtmlSourceNode &text = editor->tree.get(node.children[0]);
				HtmlUIKeyframesPanel::CssSource s;
				s.file = editor->path;
				s.style_node = n;
				s.text_begin = text.span.begin;
				s.text = editor->source.substr(text.span.begin, text.span.end - text.span.begin);
				sources.push_back(s);
			} else if (node.tag == "link") {
				const HtmlUI::HtmlSourceNode::Attr *rel = node.find_attribute("rel");
				const HtmlUI::HtmlSourceNode::Attr *href = node.find_attribute("href");
				if (!rel || !href || !rel->value.to_lower().contains("stylesheet") || href->value.begins_with("http") || href->value.begins_with("data:")) {
					continue;
				}
				String file = href->value;
				if (!file.contains("://") && !file.begins_with("/")) {
					file = editor->path.get_base_dir().path_join(file).simplify_path();
				}
				if (!FileAccess::exists(file)) {
					continue;
				}
				HtmlUIKeyframesPanel::CssSource s;
				s.file = file;
				s.text = FileAccess::get_file_as_string(file);
				sources.push_back(s);
			}
		}
		keyframes->set_sources(sources);
	}
}

void HtmlUIEditorTools::_refresh_warnings() {
	warnings.clear();
	warnings_tree->clear();
	TreeItem *root = warnings_tree->create_item();
	HtmlView *hv = Object::cast_to<HtmlView>(editor->view);
	if (hv && !editor->path.is_empty()) {
		warnings = hv->get_css_warnings();
	}
	String signature;
	for (int i = 0; i < warnings.size(); i++) {
		const Dictionary w = warnings[i];
		TreeItem *item = warnings_tree->create_item(root);
		const String file = w.get("file", String());
		item->set_text(0, vformat("%s:%d", file.get_file(), (int)w.get("line", 0)));
		item->set_tooltip_text(0, vformat("%s:%d:%d", file, (int)w.get("line", 0), (int)w.get("column", 0)));
		item->set_text(1, w.get("message", String()));
		item->set_tooltip_text(1, String(w.get("message", String())) + "\n" + String(w.get("selector", String())));
		item->set_custom_color(0, Color(1.0, 0.8, 0.4));
		item->set_metadata(0, w);
		signature += vformat("%s:%d:%d:%s\n", file, (int)w.get("line", 0), (int)w.get("column", 0), String(w.get("message", String())));
	}
	warnings_summary->set_text(warnings.is_empty() ? TTR("Everything in the stylesheets and style attributes is supported.") : vformat(TTR("%d declarations, selectors or at-rules are ignored by the engine (double click to see one in the source)."), warnings.size()));
	// The Output panel gets them once per change, not on every reload of the preview.
	if (signature != printed_signature) {
		printed_signature = signature;
		if (EditorNode::get_singleton() && EditorNode::get_log()) {
			for (int i = 0; i < warnings.size(); i++) {
				const Dictionary w = warnings[i];
				EditorNode::get_log()->add_message(vformat("%s:%d:%d: %s", String(w.get("file", String())), (int)w.get("line", 0), (int)w.get("column", 0), String(w.get("message", String()))), EditorLog::MSG_TYPE_WARNING);
			}
		}
	}
}

void HtmlUIEditorTools::_warning_activated() {
	TreeItem *item = warnings_tree->get_selected();
	if (!item) {
		return;
	}
	const Dictionary w = item->get_metadata(0);
	const String file = w.get("file", String());
	const int line = w.get("line", 1);
	if (file == editor->path) {
		editor->show_source(true);
		editor->code_edit->set_caret_line(CLAMP(line - 1, 0, editor->code_edit->get_line_count() - 1));
		editor->code_edit->set_caret_column(MAX(0, (int)w.get("column", 1) - 1));
		editor->code_edit->center_viewport_to_caret();
		editor->code_edit->grab_focus();
	} else {
		editor->_show_status(vformat("%s:%d", file, line));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The Animations panel

void HtmlUIKeyframesPanel::_bind_methods() {
}

HtmlUIKeyframesPanel::HtmlUIKeyframesPanel(HtmlUIEditorTools *p_tools) :
		tools(p_tools) {
	info = memnew(Label);
	info->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	info->set_text(TTR("The @keyframes of this page's stylesheets. Drag a diamond to move a keyframe, double click the track to add one, click or drag along it to scrub the animation on the selected element."));
	add_child(info);
	list = memnew(ItemList);
	list->set_custom_minimum_size(Size2(0, 70) * EDSCALE);
	list->connect("item_selected", callable_mp(this, &HtmlUIKeyframesPanel::_list_selected));
	add_child(list);
	timeline = memnew(HtmlUIKeyframeTimeline);
	timeline->connect("block_selected", callable_mp(this, &HtmlUIKeyframesPanel::_block_selected));
	timeline->connect("offset_moved", callable_mp(this, &HtmlUIKeyframesPanel::_offset_moved));
	timeline->connect("scrubbed", callable_mp(this, &HtmlUIKeyframesPanel::_scrubbed));
	timeline->connect("add_requested", callable_mp(this, &HtmlUIKeyframesPanel::_add_requested));
	add_child(timeline);

	HBoxContainer *row = memnew(HBoxContainer);
	add_child(row);
	add_button = memnew(Button);
	add_button->set_text(TTR("Add keyframe"));
	add_button->set_tooltip_text(TTR("Adds a keyframe at the playhead."));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIKeyframesPanel::_add_pressed));
	row->add_child(add_button);
	remove_button = memnew(Button);
	remove_button->set_text(TTR("Remove keyframe"));
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIKeyframesPanel::_remove_pressed));
	row->add_child(remove_button);
	Label *dl = memnew(Label);
	dl->set_text(TTR("Duration (s)"));
	row->add_child(dl);
	duration = memnew(SpinBox);
	duration->set_min(0.1);
	duration->set_max(60);
	duration->set_step(0.1);
	duration->set_value(1.0);
	row->add_child(duration);
	play = memnew(CheckButton);
	play->set_text(TTR("Play"));
	play->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIKeyframesPanel::_play_toggled));
	row->add_child(play);
	HBoxContainer *scrub_row = memnew(HBoxContainer);
	add_child(scrub_row);
	Label *scrub_label = memnew(Label);
	scrub_label->set_text(TTR("Scrub"));
	scrub_row->add_child(scrub_label);
	scrub = memnew(HSlider);
	scrub->set_min(0);
	scrub->set_max(1);
	scrub->set_step(0.001);
	scrub->set_h_size_flags(SIZE_EXPAND_FILL);
	scrub->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIKeyframesPanel::_scrub_changed));
	scrub_row->add_child(scrub);

	values = memnew(Tree);
	values->set_columns(2);
	values->set_hide_root(true);
	values->set_v_size_flags(SIZE_EXPAND_FILL);
	values->connect("item_edited", callable_mp(this, &HtmlUIKeyframesPanel::_value_edited));
	add_child(values);
	HBoxContainer *new_row = memnew(HBoxContainer);
	add_child(new_row);
	new_property_name = memnew(LineEdit);
	new_property_name->set_placeholder(TTR("property"));
	new_property_name->set_h_size_flags(SIZE_EXPAND_FILL);
	new_row->add_child(new_property_name);
	new_property_value = memnew(LineEdit);
	new_property_value->set_placeholder(TTR("value"));
	new_property_value->set_h_size_flags(SIZE_EXPAND_FILL);
	new_property_value->connect("text_submitted", callable_mp(this, &HtmlUIKeyframesPanel::_property_added).unbind(1));
	new_row->add_child(new_property_value);
	Button *add_value = memnew(Button);
	add_value->set_text(TTR("Add to keyframe"));
	add_value->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIKeyframesPanel::_property_added));
	new_row->add_child(add_value);

	play_timer = memnew(Timer);
	play_timer->set_wait_time(1.0 / 30.0);
	play_timer->connect("timeout", callable_mp(this, &HtmlUIKeyframesPanel::_play_tick));
	add_child(play_timer);
}

void HtmlUIKeyframesPanel::set_sources(const Vector<CssSource> &p_sources) {
	sources = p_sources;
	entries.clear();
	for (int i = 0; i < sources.size(); i++) {
		Vector<KeyframesRule> rules;
		KeyframesSource::scan(sources[i].text, rules);
		for (const KeyframesRule &r : rules) {
			Entry e;
			e.source = i;
			e.rule = r;
			entries.push_back(e);
		}
	}
	updating = true;
	list->clear();
	int select = -1;
	for (int i = 0; i < entries.size(); i++) {
		list->add_item(vformat("%s  (%s:%d)", entries[i].rule.name, sources[entries[i].source].file.get_file(), entries[i].rule.line));
		if (entries[i].rule.name == current_name) {
			select = i;
		}
	}
	if (select < 0 && !entries.is_empty()) {
		select = 0;
		selected_block = -1;
	}
	current = select;
	if (select >= 0) {
		list->select(select);
		current_name = entries[select].rule.name;
	}
	updating = false;
	_show_blocks();
	_show_values();
	if (previewing && current >= 0) {
		_preview(timeline->get_playhead()); // The reload dropped the preview's inline style.
	}
}

void HtmlUIKeyframesPanel::_list_selected(int p_index) {
	if (updating || p_index < 0 || p_index >= entries.size()) {
		return;
	}
	stop_preview();
	current = p_index;
	current_name = entries[p_index].rule.name;
	selected_block = -1;
	_show_blocks();
	_show_values();
}

void HtmlUIKeyframesPanel::_show_blocks() {
	Vector<Vector<float>> offsets;
	if (current >= 0 && current < entries.size()) {
		for (const KeyframeBlock &b : entries[current].rule.blocks) {
			offsets.push_back(b.offsets);
		}
	}
	timeline->set_blocks(offsets, selected_block);
	remove_button->set_disabled(current < 0);
	add_button->set_disabled(current < 0);
}

void HtmlUIKeyframesPanel::_show_values() {
	updating = true;
	values->clear();
	TreeItem *root = values->create_item();
	if (current >= 0 && current < entries.size() && selected_block >= 0 && selected_block < entries[current].rule.blocks.size()) {
		for (const StyleProperty &p : entries[current].rule.blocks[selected_block].declarations) {
			TreeItem *item = values->create_item(root);
			item->set_text(0, p.name);
			item->set_text(1, p.value);
			item->set_editable(1, true);
		}
	}
	updating = false;
}

void HtmlUIKeyframesPanel::_block_selected(int p_block, int p_offset_index) {
	selected_block = p_block;
	_show_blocks();
	_show_values();
}

bool HtmlUIKeyframesPanel::_commit(const Vector<SourceEdit> &p_edits, const String &p_error, const String &p_action) {
	if (!p_error.is_empty()) {
		tools->editor->_show_status(p_error, true);
		return false;
	}
	if (p_edits.is_empty() || current < 0) {
		return false;
	}
	const CssSource &src = sources[entries[current].source];
	const String new_css = SourceText::apply_edits(src.text, p_edits);
	if (new_css == src.text) {
		return false;
	}
	if (src.style_node >= 0) {
		const int end = src.text_begin + src.text.length();
		tools->editor->_commit_source(p_action, tools->editor->source.substr(0, src.text_begin) + new_css + tools->editor->source.substr(end));
	} else {
		tools->editor->_commit_file_text(p_action, src.file, src.text, new_css);
	}
	return true;
}

void HtmlUIKeyframesPanel::_offset_moved(int p_block, int p_offset_index, float p_fraction) {
	if (current < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = KeyframesSource::set_offset(sources[entries[current].source].text, entries[current].rule, p_block, p_offset_index, p_fraction, &err);
	_commit(edits, err, vformat(TTR("Move keyframe to %s"), KeyframesSource::format_percent(p_fraction)));
}

void HtmlUIKeyframesPanel::_add_requested(float p_fraction) {
	if (current < 0) {
		return;
	}
	// The new keyframe starts from what the animation has at that point: a copy of the keyframe before it, else the first.
	const KeyframesRule &rule = entries[current].rule;
	int base = 0;
	float base_offset = -1.0f;
	for (int i = 0; i < rule.blocks.size(); i++) {
		for (float o : rule.blocks[i].offsets) {
			if (o <= p_fraction && o > base_offset) {
				base_offset = o;
				base = i;
			}
		}
	}
	Vector<StyleProperty> decls = rule.blocks[base].declarations;
	String err;
	Vector<SourceEdit> edits = KeyframesSource::add_block(sources[entries[current].source].text, rule, p_fraction, decls, &err);
	_commit(edits, err, vformat(TTR("Add keyframe at %s"), KeyframesSource::format_percent(p_fraction)));
}

void HtmlUIKeyframesPanel::_add_pressed() {
	_add_requested(timeline->get_playhead());
}

void HtmlUIKeyframesPanel::_remove_pressed() {
	if (current < 0 || selected_block < 0) {
		tools->editor->_show_status(TTR("Select a keyframe on the track first."), true);
		return;
	}
	String err;
	Vector<SourceEdit> edits = KeyframesSource::remove_block(sources[entries[current].source].text, entries[current].rule, selected_block, &err);
	selected_block = -1;
	_commit(edits, err, TTR("Remove keyframe"));
}

void HtmlUIKeyframesPanel::_value_edited() {
	if (updating || current < 0 || selected_block < 0) {
		return;
	}
	TreeItem *item = values->get_edited();
	if (!item) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = KeyframesSource::set_declaration(sources[entries[current].source].text, entries[current].rule, selected_block, item->get_text(0), item->get_text(1), &err);
	_commit(edits, err, vformat(TTR("Set %s in a keyframe"), item->get_text(0)));
}

void HtmlUIKeyframesPanel::test_set_value(int p_block, const String &p_name, const String &p_value) {
	selected_block = p_block;
	String err;
	Vector<SourceEdit> edits = KeyframesSource::set_declaration(sources[entries[current].source].text, entries[current].rule, p_block, p_name, p_value, &err);
	_commit(edits, err, vformat(TTR("Set %s in a keyframe"), p_name));
}

void HtmlUIKeyframesPanel::_property_added() {
	const String name = new_property_name->get_text().strip_edges();
	const String value = new_property_value->get_text().strip_edges();
	if (name.is_empty() || value.is_empty() || current < 0 || selected_block < 0) {
		return;
	}
	String err;
	Vector<SourceEdit> edits = KeyframesSource::set_declaration(sources[entries[current].source].text, entries[current].rule, selected_block, name, value, &err);
	if (_commit(edits, err, vformat(TTR("Set %s in a keyframe"), name))) {
		new_property_name->clear();
		new_property_value->clear();
	}
}

// ---- Preview ----

void HtmlUIKeyframesPanel::_scrubbed(float p_fraction) {
	scrub->set_value_no_signal(p_fraction);
	_preview(p_fraction);
}

void HtmlUIKeyframesPanel::_scrub_changed(double p_value) {
	timeline->set_playhead(p_value);
	_preview(p_value);
}

void HtmlUIKeyframesPanel::_preview(float p_fraction) {
	if (current < 0) {
		return;
	}
	previewing = true;
	HtmlView *hv = Object::cast_to<HtmlView>(tools->editor->view);
	Ref<HtmlElement> el = hv && tools->editor->selected_node >= 0 ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", tools->editor->selected_node)) : Ref<HtmlElement>();
	if (el.is_null()) {
		info->set_text(TTR("Select an element in the preview to see the animation on it."));
		return;
	}
	const double d = duration->get_value();
	// Paused, with a negative delay: the animation stands at that point of its run.
	el->set_style("animation", vformat("%s %ss linear %ss 1 normal both paused", entries[current].rule.name, String::num(d, 3), String::num(-p_fraction * d, 3)));
	hv->update_now();
}

void HtmlUIKeyframesPanel::stop_preview() {
	play->set_pressed_no_signal(false);
	play_timer->stop();
	if (!previewing) {
		return;
	}
	previewing = false;
	HtmlView *hv = Object::cast_to<HtmlView>(tools->editor->view);
	Ref<HtmlElement> el = hv && tools->editor->selected_node >= 0 ? hv->query_selector(vformat("[data-hu-n=\"%d\"]", tools->editor->selected_node)) : Ref<HtmlElement>();
	if (el.is_valid()) {
		el->set_style("animation", String());
	}
}

void HtmlUIKeyframesPanel::_play_toggled(bool p_on) {
	if (p_on) {
		play_timer->start();
	} else {
		play_timer->stop();
	}
}

void HtmlUIKeyframesPanel::_play_tick() {
	float f = timeline->get_playhead() + (1.0f / 30.0f) / MAX(0.05f, (float)duration->get_value());
	if (f > 1.0f) {
		f -= 1.0f;
	}
	timeline->set_playhead(f);
	scrub->set_value_no_signal(f);
	_preview(f);
}
