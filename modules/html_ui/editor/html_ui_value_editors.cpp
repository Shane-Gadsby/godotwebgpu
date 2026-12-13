/**************************************************************************/
/*  html_ui_value_editors.cpp                                             */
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

#include "html_ui_value_editors.h"

#include "layout_model.h"
#include "stylesheet_colors.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/spin_box.h"

using namespace HtmlUI;

namespace {

Color accent(const Control *p_control) {
	return p_control->get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
}

Color ink(const Control *p_control) {
	return p_control->get_theme_color(SceneStringName(font_color), SNAME("Label"));
}

float wrap_degrees(float p_degrees) {
	float d = Math::fmod(p_degrees, 360.0f);
	return d < 0 ? d + 360.0f : d;
}

ColorPickerButton *make_color_button() {
	ColorPickerButton *b = memnew(ColorPickerButton);
	b->set_edit_alpha(true);
	b->set_custom_minimum_size(Size2(40, 22) * EDSCALE);
	// A drag inside the picker is one edit, said when it ends.
	b->get_picker()->set_deferred_mode(true);
	if (EditorNode::get_singleton() && EditorSettings::get_singleton()) {
		EditorNode::get_singleton()->setup_color_picker(b->get_picker());
	}
	return b;
}

} // namespace

// ---- Angle dial ----

void HtmlUIAngleDial::_bind_methods() {
	ADD_SIGNAL(MethodInfo("dragged", PropertyInfo(Variant::FLOAT, "degrees")));
	ADD_SIGNAL(MethodInfo("released", PropertyInfo(Variant::FLOAT, "degrees")));
}

Size2 HtmlUIAngleDial::get_minimum_size() const {
	return Size2(84, 84) * EDSCALE;
}

void HtmlUIAngleDial::set_degrees(float p_degrees) {
	degrees = p_degrees;
	queue_redraw();
}

Point2 HtmlUIAngleDial::get_point_for(float p_degrees) const {
	const Point2 c = get_size() / 2;
	const float r = MIN(get_size().x, get_size().y) / 2 - 6 * EDSCALE;
	const float a = Math::deg_to_rad(p_degrees);
	return c + Vector2(Math::sin(a), -Math::cos(a)) * r * 0.8f;
}

void HtmlUIAngleDial::_set_from_point(const Point2 &p_point, bool p_snap) {
	const Vector2 d = p_point - get_size() / 2;
	if (d.length() < 2) {
		return;
	}
	float a = wrap_degrees(Math::rad_to_deg(Math::atan2(d.x, -d.y)));
	if (p_snap) {
		a = Math::round(a / 15.0f) * 15.0f;
	} else {
		a = Math::round(a);
	}
	degrees = wrap_degrees(a);
	queue_redraw();
	emit_signal(SNAME("dragged"), degrees);
}

void HtmlUIAngleDial::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			dragging = true;
			_set_from_point(mb->get_position(), mb->is_shift_pressed());
		} else if (dragging) {
			dragging = false;
			emit_signal(SNAME("released"), degrees);
		}
		accept_event();
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && dragging) {
		_set_from_point(mm->get_position(), mm->is_shift_pressed());
		accept_event();
	}
}

void HtmlUIAngleDial::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Point2 c = get_size() / 2;
	const float r = MIN(get_size().x, get_size().y) / 2 - 6 * EDSCALE;
	const Color line = ink(this);
	draw_circle(c, r, Color(line.r, line.g, line.b, 0.08));
	draw_arc(c, r, 0, Math::TAU, 48, Color(line.r, line.g, line.b, 0.6), EDSCALE);
	for (int i = 0; i < 12; i++) {
		const float a = Math::deg_to_rad(i * 30.0f);
		const Vector2 dir = Vector2(Math::sin(a), -Math::cos(a));
		draw_line(c + dir * r * (i % 3 == 0 ? 0.82f : 0.9f), c + dir * r, Color(line.r, line.g, line.b, 0.5), EDSCALE);
	}
	const Point2 tip = get_point_for(degrees);
	draw_line(c, tip, accent(this), 2 * EDSCALE);
	draw_circle(tip, 4 * EDSCALE, accent(this));
	draw_circle(c, 2 * EDSCALE, accent(this));
}

HtmlUIAngleDial::HtmlUIAngleDial() {
	set_focus_mode(FOCUS_CLICK);
	set_tooltip_text(TTR("Drag to turn. Hold Shift to snap to 15 degrees."));
}

// ---- Easing curve ----

void HtmlUIEasingCurve::_bind_methods() {
	ADD_SIGNAL(MethodInfo("dragged"));
	ADD_SIGNAL(MethodInfo("released"));
}

Size2 HtmlUIEasingCurve::get_minimum_size() const {
	return Size2(190, 190) * EDSCALE;
}

Rect2 HtmlUIEasingCurve::_plot() const {
	const float m = 24 * EDSCALE;
	return Rect2(Point2(m, m), get_size() - Size2(m, m) * 2);
}

Point2 HtmlUIEasingCurve::_to_point(float p_x, float p_y) const {
	const Rect2 plot = _plot();
	// y runs from -0.5 (bottom) to 1.5 (top): the curve may overshoot, and the handles with it.
	return Point2(plot.position.x + p_x * plot.size.x, plot.position.y + (1.5f - p_y) / 2.0f * plot.size.y);
}

Point2 HtmlUIEasingCurve::_from_point(const Point2 &p_point) const {
	const Rect2 plot = _plot();
	return Point2((p_point.x - plot.position.x) / plot.size.x, 1.5f - (p_point.y - plot.position.y) / plot.size.y * 2.0f);
}

Point2 HtmlUIEasingCurve::get_handle_point(int p_handle) const {
	return _to_point(easing.p[p_handle * 2], easing.p[p_handle * 2 + 1]);
}

void HtmlUIEasingCurve::set_easing(const ValueEditors::Easing &p_easing) {
	easing = p_easing;
	queue_redraw();
}

void HtmlUIEasingCurve::gui_input(const Ref<InputEvent> &p_event) {
	if (easing.type != ValueEditors::Easing::BEZIER) {
		return;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			dragging = -1;
			float best = 12 * EDSCALE;
			for (int h = 0; h < 2; h++) {
				const float d = get_handle_point(h).distance_to(mb->get_position());
				if (d < best) {
					best = d;
					dragging = h;
				}
			}
		} else if (dragging >= 0) {
			dragging = -1;
			emit_signal(SNAME("released"));
		}
		accept_event();
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && dragging >= 0) {
		const Point2 v = _from_point(mm->get_position());
		easing.p[dragging * 2] = CLAMP(Math::round(v.x * 100) / 100, 0.0f, 1.0f);
		easing.p[dragging * 2 + 1] = CLAMP(Math::round(v.y * 100) / 100, -0.5f, 1.5f);
		queue_redraw();
		emit_signal(SNAME("dragged"));
		accept_event();
	}
}

void HtmlUIEasingCurve::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Color line = ink(this);
	const Color faint = Color(line.r, line.g, line.b, 0.25);
	const Point2 origin = _to_point(0, 0), top_right = _to_point(1, 1);
	draw_rect(Rect2(Point2(origin.x, top_right.y), Size2(top_right.x - origin.x, origin.y - top_right.y)), faint, false, EDSCALE);
	draw_line(origin, top_right, Color(line.r, line.g, line.b, 0.12), EDSCALE);
	Vector<Point2> points;
	const int samples = 120;
	for (int i = 0; i <= samples; i++) {
		const float t = float(i) / samples;
		points.push_back(_to_point(t, ValueEditors::easing_value(easing, t)));
	}
	draw_polyline(points, line, 2 * EDSCALE, true);
	if (easing.type == ValueEditors::Easing::BEZIER) {
		for (int h = 0; h < 2; h++) {
			const Point2 anchor = h == 0 ? origin : top_right;
			const Point2 handle = get_handle_point(h);
			draw_line(anchor, handle, accent(this), 1.5f * EDSCALE);
			draw_circle(handle, 5 * EDSCALE, accent(this));
			draw_circle(handle, 2.5f * EDSCALE, get_theme_color(SNAME("base_color"), EditorStringName(Editor)));
		}
	}
}

HtmlUIEasingCurve::HtmlUIEasingCurve() {
	set_focus_mode(FOCUS_CLICK);
	set_tooltip_text(TTR("Drag the two handles to shape the curve."));
}

// ---- Gradient bar ----

void HtmlUIGradientBar::_bind_methods() {
	ADD_SIGNAL(MethodInfo("stop_selected", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("stop_moved", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::FLOAT, "percent")));
	ADD_SIGNAL(MethodInfo("stop_added", PropertyInfo(Variant::FLOAT, "percent")));
}

Size2 HtmlUIGradientBar::get_minimum_size() const {
	return Size2(260, 50) * EDSCALE;
}

Rect2 HtmlUIGradientBar::_bar() const {
	const float m = 12 * EDSCALE;
	return Rect2(Point2(m, 4 * EDSCALE), Size2(MAX(get_size().x - 2 * m, 10.0f), 24 * EDSCALE));
}

float HtmlUIGradientBar::_percent_at(float p_x) const {
	const Rect2 bar = _bar();
	return CLAMP((p_x - bar.position.x) / bar.size.x * 100.0f, 0.0f, 100.0f);
}

Point2 HtmlUIGradientBar::get_bar_point(float p_percent) const {
	const Rect2 bar = _bar();
	return Point2(bar.position.x + p_percent / 100.0f * bar.size.x, bar.position.y + bar.size.y / 2);
}

Point2 HtmlUIGradientBar::get_marker_point(int p_index) const {
	const Vector<float> positions = ValueEditors::resolved_positions(gradient);
	ERR_FAIL_INDEX_V(p_index, positions.size(), Point2());
	const Point2 p = get_bar_point(positions[p_index]);
	return Point2(p.x, _bar().get_end().y + 8 * EDSCALE);
}

int HtmlUIGradientBar::_stop_at(const Point2 &p_point) const {
	int best = -1;
	float best_distance = 9 * EDSCALE;
	for (int i = 0; i < gradient.stops.size(); i++) {
		const float d = get_marker_point(i).distance_to(p_point);
		if (d < best_distance) {
			best_distance = d;
			best = i;
		}
	}
	return best;
}

Color HtmlUIGradientBar::_color_at(float p_percent) const {
	const Vector<float> positions = ValueEditors::resolved_positions(gradient);
	int before = -1, after = -1;
	for (int i = 0; i < gradient.stops.size(); i++) {
		if (gradient.stops[i].hint) {
			continue;
		}
		if (positions[i] <= p_percent) {
			before = i;
		}
		if (positions[i] >= p_percent && after < 0) {
			after = i;
		}
	}
	if (before < 0 && after < 0) {
		return Color(0, 0, 0, 0);
	}
	if (before < 0) {
		return colors[after];
	}
	if (after < 0 || before == after) {
		return colors[before];
	}
	const float span = positions[after] - positions[before];
	return colors[before].lerp(colors[after], span > 0 ? (p_percent - positions[before]) / span : 0.0f);
}

void HtmlUIGradientBar::set_gradient(const ValueEditors::Gradient &p_gradient, const Vector<Color> &p_colors) {
	gradient = p_gradient;
	colors = p_colors;
	selected = CLAMP(selected, 0, MAX(0, gradient.stops.size() - 1));
	queue_redraw();
}

void HtmlUIGradientBar::set_selected(int p_index) {
	selected = p_index;
	queue_redraw();
}

void HtmlUIGradientBar::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			const int stop = _stop_at(mb->get_position());
			if (stop >= 0) {
				selected = stop;
				dragging = stop;
				moved = false;
				queue_redraw();
				emit_signal(SNAME("stop_selected"), stop);
			} else if (mb->is_double_click() && _bar().grow(2 * EDSCALE).has_point(mb->get_position())) {
				emit_signal(SNAME("stop_added"), _percent_at(mb->get_position().x));
			}
		} else if (dragging >= 0) {
			const int stop = dragging;
			dragging = -1;
			if (moved) {
				emit_signal(SNAME("stop_moved"), stop, gradient.stops[stop].position);
			}
		}
		accept_event();
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && dragging >= 0 && dragging < gradient.stops.size()) {
		ValueEditors::GradientStop &s = gradient.stops.write[dragging];
		s.has_position = true;
		s.position = Math::round(_percent_at(mm->get_position().x) * 10) / 10;
		moved = true;
		queue_redraw();
		accept_event();
	}
}

void HtmlUIGradientBar::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Rect2 bar = _bar();
	// A chequerboard under the colours, for the stops that are not opaque.
	const float cell = 6 * EDSCALE;
	for (float y = 0; y < bar.size.y; y += cell) {
		for (float x = 0; x < bar.size.x; x += cell) {
			const bool odd = (int(x / cell) + int(y / cell)) % 2 == 1;
			draw_rect(Rect2(bar.position + Point2(x, y), Size2(MIN(cell, bar.size.x - x), MIN(cell, bar.size.y - y))), odd ? Color(0.75, 0.75, 0.75) : Color(1, 1, 1));
		}
	}
	const int columns = MAX(2, int(bar.size.x / 2));
	for (int i = 0; i < columns; i++) {
		const float t = float(i) / (columns - 1);
		draw_rect(Rect2(bar.position.x + t * (bar.size.x - 2), bar.position.y, 2, bar.size.y), _color_at(t * 100.0f));
	}
	draw_rect(bar, Color(0, 0, 0, 0.5), false, EDSCALE);
	const Vector<float> positions = ValueEditors::resolved_positions(gradient);
	for (int i = 0; i < gradient.stops.size(); i++) {
		const Point2 tip = Point2(get_bar_point(positions[i]).x, bar.get_end().y + 1);
		const float s = 7 * EDSCALE;
		const Color fill = gradient.stops[i].hint ? Color(0.7, 0.7, 0.7) : colors[i];
		Vector<Point2> arrow;
		arrow.push_back(tip);
		arrow.push_back(tip + Vector2(-s * 0.7f, s));
		arrow.push_back(tip + Vector2(s * 0.7f, s));
		draw_colored_polygon(arrow, Color(fill.r, fill.g, fill.b, 1));
		Vector<Point2> outline = arrow;
		outline.push_back(tip);
		draw_polyline(outline, i == selected ? accent(this) : Color(0, 0, 0, 0.7), i == selected ? 2 * EDSCALE : EDSCALE);
	}
}

HtmlUIGradientBar::HtmlUIGradientBar() {
	set_focus_mode(FOCUS_CLICK);
	set_tooltip_text(TTR("Click a marker to select it and drag it along. Double-click the bar to add a stop."));
}

// ---- The popup ----

void HtmlUIValueEditorPopup::_bind_methods() {
	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::STRING, "text")));
}

void HtmlUIValueEditorPopup::_clear_body() {
	if (body) {
		remove_child(body);
		body->queue_free();
	}
	body = memnew(VBoxContainer);
	add_child(body);
	dial = nullptr;
	angle_edit = nullptr;
	angle_unit = nullptr;
	for (SpinBox *&f : shadow_fields) {
		f = nullptr;
	}
	shadow_inset = nullptr;
	shadow_color = nullptr;
	curve = nullptr;
	easing_kind = nullptr;
	steps_count = nullptr;
	steps_jump = nullptr;
	easing_text = nullptr;
	bar = nullptr;
	stop_color = nullptr;
	stop_position = nullptr;
	prelude_edit = nullptr;
	gradient_dial = nullptr;
	remove_stop = nullptr;
}

void HtmlUIValueEditorPopup::_emit(const String &p_text) {
	if (!building) {
		emit_signal(SNAME("value_changed"), p_text);
	}
}

Color HtmlUIValueEditorPopup::_color_of(const String &p_text) const {
	Color c;
	if (EditorStylesheetColors::value_to_color(p_text, file, c)) {
		return c;
	}
	return Color(0.5, 0.5, 0.5);
}

String HtmlUIValueEditorPopup::_text_of(const Color &p_color, const String &p_old) const {
	if (p_old.is_empty()) {
		return EditorStylesheetColors::color_to_text(p_color);
	}
	return EditorStylesheetColors::write_color_in_value(p_old, 0, p_old.length(), p_color, String());
}

bool HtmlUIValueEditorPopup::edit(ValueEditors::Kind p_kind, const String &p_property, const String &p_text, const String &p_file) {
	kind = p_kind;
	property = p_property.to_lower();
	file = p_file;
	building = true;
	bool ok = false;
	_clear_body();
	switch (kind) {
		case ValueEditors::KIND_ANGLE:
			ok = ValueEditors::parse_angle(p_text, angle);
			if (ok) {
				_build_angle();
			}
			break;
		case ValueEditors::KIND_SHADOW:
			ok = ValueEditors::parse_shadow(p_text, shadow);
			if (ok) {
				shadow_with_spread = property == "box-shadow";
				_build_shadow();
			}
			break;
		case ValueEditors::KIND_EASING:
			ok = ValueEditors::parse_easing(p_text, easing);
			if (ok) {
				_build_easing();
			}
			break;
		case ValueEditors::KIND_GRADIENT:
			ok = ValueEditors::parse_gradient(p_text, gradient);
			if (ok) {
				_build_gradient();
			}
			break;
	}
	building = false;
	reset_size();
	return ok;
}

// ---- Angle ----

void HtmlUIValueEditorPopup::_build_angle() {
	HBoxContainer *row = memnew(HBoxContainer);
	body->add_child(row);
	dial = memnew(HtmlUIAngleDial);
	dial->connect("dragged", callable_mp(this, &HtmlUIValueEditorPopup::_angle_dragged));
	dial->connect("released", callable_mp(this, &HtmlUIValueEditorPopup::_angle_released));
	row->add_child(dial);
	VBoxContainer *fields = memnew(VBoxContainer);
	fields->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	row->add_child(fields);
	angle_edit = memnew(LineEdit);
	angle_edit->set_custom_minimum_size(Size2(80, 0) * EDSCALE);
	angle_edit->set_select_all_on_focus(true);
	angle_edit->connect("text_submitted", callable_mp(this, &HtmlUIValueEditorPopup::_angle_text_submitted));
	angle_edit->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUIValueEditorPopup::_angle_text_submitted).bind(String()));
	fields->add_child(angle_edit);
	angle_unit = memnew(OptionButton);
	for (const char *u : { "deg", "rad", "grad", "turn" }) {
		angle_unit->add_item(u);
	}
	angle_unit->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIValueEditorPopup::_angle_unit_selected));
	fields->add_child(angle_unit);
	for (int i = 0; i < angle_unit->get_item_count(); i++) {
		if (angle_unit->get_item_text(i) == angle.unit) {
			angle_unit->select(i);
		}
	}
	angle_edit->set_text(LayoutModel::format_number(angle.value));
	dial->set_degrees(ValueEditors::angle_to_degrees(angle));
}

void HtmlUIValueEditorPopup::_write_angle() {
	_emit(ValueEditors::format_angle(angle));
}

void HtmlUIValueEditorPopup::_angle_dragged(float p_degrees) {
	angle = ValueEditors::angle_from_degrees(p_degrees, angle.unit);
	if (angle_edit) {
		angle_edit->set_text(ValueEditors::format_angle(angle).trim_suffix(angle.unit));
	}
}

void HtmlUIValueEditorPopup::_angle_released(float p_degrees) {
	_angle_dragged(p_degrees);
	_write_angle();
}

void HtmlUIValueEditorPopup::_angle_text_submitted(const String &p_text) {
	if (!angle_edit || building) {
		return;
	}
	const String typed = angle_edit->get_text().strip_edges();
	if (!typed.is_valid_float()) {
		angle_edit->set_text(ValueEditors::format_angle(angle).trim_suffix(angle.unit));
		return;
	}
	if (typed.to_float() == angle.value) {
		return;
	}
	angle.value = typed.to_float();
	dial->set_degrees(ValueEditors::angle_to_degrees(angle));
	_write_angle();
}

void HtmlUIValueEditorPopup::_angle_unit_selected(int p_index) {
	if (building) {
		return;
	}
	const float degrees = ValueEditors::angle_to_degrees(angle);
	angle = ValueEditors::angle_from_degrees(degrees, angle_unit->get_item_text(p_index));
	angle_edit->set_text(ValueEditors::format_angle(angle).trim_suffix(angle.unit));
	_write_angle();
}

void HtmlUIValueEditorPopup::test_set_angle(float p_degrees) {
	dial->set_degrees(p_degrees);
	_angle_released(p_degrees);
}

void HtmlUIValueEditorPopup::test_set_angle_unit(const String &p_unit) {
	for (int i = 0; i < angle_unit->get_item_count(); i++) {
		if (angle_unit->get_item_text(i) == p_unit) {
			angle_unit->select(i);
			_angle_unit_selected(i);
		}
	}
}

// ---- Shadow ----

void HtmlUIValueEditorPopup::_build_shadow() {
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	body->add_child(grid);
	const String names[4] = { TTR("X offset"), TTR("Y offset"), TTR("Blur"), TTR("Spread") };
	ValueEditors::Length *lengths[4] = { &shadow.x, &shadow.y, &shadow.blur, &shadow.spread };
	for (int i = 0; i < 4; i++) {
		if (i == 3 && !shadow_with_spread) {
			break;
		}
		Label *label = memnew(Label);
		label->set_text(names[i]);
		grid->add_child(label);
		SpinBox *spin = memnew(SpinBox);
		spin->set_min(-9999);
		spin->set_max(9999);
		const bool pixels = lengths[i]->unit == "px" || lengths[i]->unit.is_empty();
		spin->set_step(pixels ? 1 : 0.1);
		spin->set_allow_greater(true);
		spin->set_allow_lesser(true);
		spin->set_suffix(lengths[i]->unit.is_empty() ? "px" : lengths[i]->unit);
		spin->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
		spin->set_value_no_signal(lengths[i]->value);
		spin->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIValueEditorPopup::_shadow_field_changed).bind(i));
		grid->add_child(spin);
		shadow_fields[i] = spin;
	}
	Label *color_label = memnew(Label);
	color_label->set_text(TTR("Colour"));
	grid->add_child(color_label);
	shadow_color = make_color_button();
	shadow_color->set_pick_color(shadow.has_color ? _color_of(shadow.color) : Color(0, 0, 0, 1));
	shadow_color->connect("color_changed", callable_mp(this, &HtmlUIValueEditorPopup::_shadow_color_changed));
	grid->add_child(shadow_color);
	if (shadow_with_spread) {
		shadow_inset = memnew(CheckBox);
		shadow_inset->set_text(TTR("Inset"));
		shadow_inset->set_pressed_no_signal(shadow.inset);
		shadow_inset->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIValueEditorPopup::_shadow_inset_toggled));
		body->add_child(shadow_inset);
	}
}

void HtmlUIValueEditorPopup::_write_shadow() {
	_emit(ValueEditors::format_shadow(shadow, shadow_with_spread));
}

void HtmlUIValueEditorPopup::_shadow_field_changed(double p_value, int p_index) {
	if (building) {
		return;
	}
	ValueEditors::Length *lengths[4] = { &shadow.x, &shadow.y, &shadow.blur, &shadow.spread };
	lengths[p_index]->value = p_value;
	if (lengths[p_index]->unit.is_empty() && p_value != 0) {
		lengths[p_index]->unit = "px"; // A bare 0 stops being one.
	}
	_write_shadow();
}

void HtmlUIValueEditorPopup::_shadow_inset_toggled(bool p_on) {
	shadow.inset = p_on;
	_write_shadow();
}

void HtmlUIValueEditorPopup::_shadow_color_changed(const Color &p_color) {
	shadow.color = _text_of(p_color, shadow.color);
	shadow.has_color = true;
	_write_shadow();
}

void HtmlUIValueEditorPopup::test_set_shadow(int p_field, double p_value) {
	ERR_FAIL_INDEX(p_field, 4);
	ERR_FAIL_NULL(shadow_fields[p_field]);
	shadow_fields[p_field]->set_value_no_signal(p_value); // A SpinBox out of the tree says nothing: the handler is what the signal calls.
	_shadow_field_changed(shadow_fields[p_field]->get_value(), p_field);
}

void HtmlUIValueEditorPopup::test_set_shadow_inset(bool p_inset) {
	ERR_FAIL_NULL(shadow_inset);
	shadow_inset->set_pressed(p_inset);
}

void HtmlUIValueEditorPopup::test_set_shadow_color(const Color &p_color) {
	ERR_FAIL_NULL(shadow_color);
	_shadow_color_changed(p_color);
}

// ---- Easing ----

void HtmlUIValueEditorPopup::_build_easing() {
	curve = memnew(HtmlUIEasingCurve);
	curve->connect("dragged", callable_mp(this, &HtmlUIValueEditorPopup::_curve_dragged));
	curve->connect("released", callable_mp(this, &HtmlUIValueEditorPopup::_curve_released));
	body->add_child(curve);
	easing_kind = memnew(OptionButton);
	for (const String &k : ValueEditors::easing_keywords()) {
		easing_kind->add_item(k);
	}
	easing_kind->add_item("cubic-bezier()");
	easing_kind->add_item("steps()");
	easing_kind->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIValueEditorPopup::_easing_kind_selected));
	body->add_child(easing_kind);
	HBoxContainer *steps_row = memnew(HBoxContainer);
	steps_row->set_name("StepsRow");
	body->add_child(steps_row);
	steps_count = memnew(SpinBox);
	steps_count->set_min(1);
	steps_count->set_max(200);
	steps_count->set_step(1);
	steps_count->set_suffix(TTR("steps"));
	steps_count->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIValueEditorPopup::_steps_changed));
	steps_row->add_child(steps_count);
	steps_jump = memnew(OptionButton);
	for (const char *j : { "jump-start", "jump-end", "jump-none", "jump-both" }) {
		steps_jump->add_item(j);
	}
	steps_jump->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIValueEditorPopup::_steps_jump_selected));
	steps_row->add_child(steps_jump);
	easing_text = memnew(Label);
	easing_text->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	body->add_child(easing_text);
	_sync_easing_fields();
}

void HtmlUIValueEditorPopup::_sync_easing_fields() {
	const bool was_building = building;
	building = true;
	curve->set_easing(easing);
	const int keywords = ValueEditors::easing_keywords().size();
	int index = keywords; // cubic-bezier()
	if (easing.type == ValueEditors::Easing::STEPS) {
		index = keywords + 1;
	} else {
		const String keyword = ValueEditors::easing_keyword(easing.p);
		for (int i = 0; i < keywords; i++) {
			if (easing_kind->get_item_text(i) == keyword) {
				index = i;
			}
		}
	}
	easing_kind->select(index);
	Control *steps_row = Object::cast_to<Control>(body->find_child("StepsRow", false, false));
	if (steps_row) {
		steps_row->set_visible(easing.type == ValueEditors::Easing::STEPS);
	}
	steps_count->set_value_no_signal(easing.steps);
	String jump = easing.jump;
	if (jump == "start" || jump == "end") {
		jump = "jump-" + jump;
	}
	for (int i = 0; i < steps_jump->get_item_count(); i++) {
		if (steps_jump->get_item_text(i) == jump) {
			steps_jump->select(i);
		}
	}
	easing_text->set_text(ValueEditors::format_easing(easing));
	building = was_building;
	reset_size();
}

void HtmlUIValueEditorPopup::_write_easing() {
	easing_text->set_text(ValueEditors::format_easing(easing));
	_emit(ValueEditors::format_easing(easing));
}

void HtmlUIValueEditorPopup::_curve_dragged() {
	easing = curve->get_easing();
	easing_text->set_text(ValueEditors::format_easing(easing));
}

void HtmlUIValueEditorPopup::_curve_released() {
	easing = curve->get_easing();
	_sync_easing_fields();
	_write_easing();
}

void HtmlUIValueEditorPopup::_easing_kind_selected(int p_index) {
	if (building) {
		return;
	}
	const int keywords = ValueEditors::easing_keywords().size();
	if (p_index < keywords) {
		ValueEditors::parse_easing(easing_kind->get_item_text(p_index), easing);
	} else if (p_index == keywords) {
		easing.type = ValueEditors::Easing::BEZIER; // Custom: the points stay where they are.
	} else {
		easing.type = ValueEditors::Easing::STEPS;
		easing.steps = MAX(easing.steps, 1) == 1 ? 4 : easing.steps;
		easing.jump = "jump-end";
	}
	_sync_easing_fields();
	_write_easing();
}

void HtmlUIValueEditorPopup::_steps_changed(double p_value) {
	if (building) {
		return;
	}
	easing.steps = int(p_value);
	_sync_easing_fields();
	_write_easing();
}

void HtmlUIValueEditorPopup::_steps_jump_selected(int p_index) {
	if (building) {
		return;
	}
	easing.jump = steps_jump->get_item_text(p_index);
	if (easing.jump == "jump-none" && easing.steps < 2) {
		easing.steps = 2;
	}
	_sync_easing_fields();
	_write_easing();
}

void HtmlUIValueEditorPopup::test_set_easing_point(int p_index, const Vector2 &p_value) {
	ERR_FAIL_NULL(curve);
	ERR_FAIL_INDEX(p_index, 2);
	ValueEditors::Easing e = curve->get_easing();
	e.type = ValueEditors::Easing::BEZIER;
	e.p[p_index * 2] = p_value.x;
	e.p[p_index * 2 + 1] = p_value.y;
	curve->set_easing(e);
	_curve_released();
}

void HtmlUIValueEditorPopup::test_choose_easing(const String &p_keyword) {
	ERR_FAIL_NULL(easing_kind);
	const int keywords = ValueEditors::easing_keywords().size();
	int index = p_keyword == "steps" ? keywords + 1 : keywords;
	for (int i = 0; i < keywords; i++) {
		if (easing_kind->get_item_text(i) == p_keyword) {
			index = i;
		}
	}
	easing_kind->select(index);
	_easing_kind_selected(index);
}

void HtmlUIValueEditorPopup::test_set_steps(int p_count) {
	ERR_FAIL_NULL(steps_count);
	steps_count->set_value_no_signal(p_count);
	_steps_changed(steps_count->get_value());
}

// ---- Gradient ----

Vector<Color> HtmlUIValueEditorPopup::_stop_colors() const {
	Vector<Color> out;
	for (const ValueEditors::GradientStop &s : gradient.stops) {
		out.push_back(s.hint ? Color(0.5, 0.5, 0.5) : _color_of(s.color));
	}
	return out;
}

void HtmlUIValueEditorPopup::_build_gradient() {
	bar = memnew(HtmlUIGradientBar);
	bar->connect("stop_selected", callable_mp(this, &HtmlUIValueEditorPopup::_bar_selected));
	bar->connect("stop_moved", callable_mp(this, &HtmlUIValueEditorPopup::_bar_moved));
	bar->connect("stop_added", callable_mp(this, &HtmlUIValueEditorPopup::_bar_added));
	body->add_child(bar);
	HBoxContainer *stop_row = memnew(HBoxContainer);
	body->add_child(stop_row);
	stop_color = make_color_button();
	stop_color->connect("color_changed", callable_mp(this, &HtmlUIValueEditorPopup::_stop_color_changed));
	stop_row->add_child(stop_color);
	stop_position = memnew(SpinBox);
	stop_position->set_min(-1000);
	stop_position->set_max(1000);
	stop_position->set_step(0.1);
	stop_position->set_suffix("%");
	stop_position->set_allow_greater(true);
	stop_position->set_allow_lesser(true);
	stop_position->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUIValueEditorPopup::_stop_position_changed));
	stop_row->add_child(stop_position);
	remove_stop = memnew(Button);
	remove_stop->set_text(TTR("Remove stop"));
	remove_stop->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIValueEditorPopup::_remove_pressed));
	stop_row->add_child(remove_stop);
	HBoxContainer *shape_row = memnew(HBoxContainer);
	shape_row->set_name("ShapeRow");
	body->add_child(shape_row);
	gradient_dial = memnew(HtmlUIAngleDial);
	gradient_dial->set_custom_minimum_size(Size2(64, 64) * EDSCALE);
	gradient_dial->connect("released", callable_mp(this, &HtmlUIValueEditorPopup::_gradient_dial_released));
	shape_row->add_child(gradient_dial);
	VBoxContainer *shape_fields = memnew(VBoxContainer);
	shape_fields->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	shape_fields->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	shape_row->add_child(shape_fields);
	Label *shape_label = memnew(Label);
	shape_label->set_text(gradient.shape() == "linear" ? TTR("Direction") : (gradient.shape() == "radial" ? TTR("Shape and position") : TTR("Start angle and centre")));
	shape_fields->add_child(shape_label);
	prelude_edit = memnew(LineEdit);
	prelude_edit->set_custom_minimum_size(Size2(150, 0) * EDSCALE);
	prelude_edit->set_placeholder(gradient.shape() == "linear" ? "to bottom" : "");
	prelude_edit->connect("text_submitted", callable_mp(this, &HtmlUIValueEditorPopup::_prelude_submitted));
	shape_fields->add_child(prelude_edit);
	_sync_gradient_fields();
}

void HtmlUIValueEditorPopup::_sync_gradient_fields() {
	const bool was_building = building;
	building = true;
	const Vector<Color> colors = _stop_colors();
	bar->set_gradient(gradient, colors);
	const int selected = CLAMP(bar->get_selected(), 0, gradient.stops.size() - 1);
	bar->set_selected(selected);
	const ValueEditors::GradientStop &stop = gradient.stops[selected];
	stop_color->set_disabled(stop.hint);
	if (!stop.hint) {
		stop_color->set_pick_color(colors[selected]);
	}
	const Vector<float> positions = ValueEditors::resolved_positions(gradient);
	stop_position->set_value_no_signal(positions[selected]);
	int colour_stops = 0;
	for (const ValueEditors::GradientStop &s : gradient.stops) {
		colour_stops += s.hint ? 0 : 1;
	}
	remove_stop->set_disabled(stop.hint ? false : colour_stops <= 2);
	prelude_edit->set_text(gradient.prelude);
	float degrees = 0;
	const bool dial_applies = ValueEditors::gradient_angle(gradient, degrees) || ValueEditors::conic_from(gradient, degrees);
	gradient_dial->set_visible(dial_applies);
	if (dial_applies) {
		gradient_dial->set_degrees(degrees);
	}
	building = was_building;
	reset_size();
}

void HtmlUIValueEditorPopup::_write_gradient() {
	_emit(ValueEditors::format_gradient(gradient));
}

void HtmlUIValueEditorPopup::_bar_selected(int p_index) {
	_sync_gradient_fields();
}

void HtmlUIValueEditorPopup::_bar_moved(int p_index, float p_percent) {
	ERR_FAIL_INDEX(p_index, gradient.stops.size());
	// A stop stays between its neighbours: the text keeps its order.
	const Vector<float> positions = ValueEditors::resolved_positions(gradient);
	float lo = -1000, hi = 1000;
	for (int i = p_index - 1; i >= 0; i--) {
		if (gradient.stops[i].has_position || i == 0) {
			lo = positions[i];
			break;
		}
	}
	for (int i = p_index + 1; i < gradient.stops.size(); i++) {
		if (gradient.stops[i].has_position || i == gradient.stops.size() - 1) {
			hi = positions[i];
			break;
		}
	}
	gradient.stops.write[p_index].has_position = true;
	gradient.stops.write[p_index].position = CLAMP(p_percent, MIN(lo, hi), MAX(lo, hi));
	_sync_gradient_fields();
	_write_gradient();
}

void HtmlUIValueEditorPopup::_bar_added(float p_percent) {
	const Vector<float> positions = ValueEditors::resolved_positions(gradient);
	int at = gradient.stops.size() - 1;
	for (int i = 0; i < gradient.stops.size(); i++) {
		if (!gradient.stops[i].hint && positions[i] > p_percent) {
			at = i;
			break;
		}
	}
	at = MAX(at, 1);
	ValueEditors::GradientStop stop;
	stop.has_position = true;
	stop.position = Math::round(p_percent * 10) / 10;
	// The colour the bar already has there, so adding a stop changes nothing until it is edited.
	const Vector<Color> colors = _stop_colors();
	float before = 0, after = 100;
	Color color_before = colors[0], color_after = colors[colors.size() - 1];
	for (int i = 0; i < gradient.stops.size(); i++) {
		if (gradient.stops[i].hint) {
			continue;
		}
		if (positions[i] <= p_percent) {
			before = positions[i];
			color_before = colors[i];
		}
		if (positions[i] >= p_percent) {
			after = positions[i];
			color_after = colors[i];
			break;
		}
	}
	const float t = after > before ? (p_percent - before) / (after - before) : 0.0f;
	stop.color = EditorStylesheetColors::color_to_text(color_before.lerp(color_after, t));
	gradient.stops.insert(at, stop);
	bar->set_selected(at);
	_sync_gradient_fields();
	_write_gradient();
}

void HtmlUIValueEditorPopup::_stop_color_changed(const Color &p_color) {
	if (building) {
		return;
	}
	const int index = bar->get_selected();
	ERR_FAIL_INDEX(index, gradient.stops.size());
	if (gradient.stops[index].hint) {
		return;
	}
	gradient.stops.write[index].color = _text_of(p_color, gradient.stops[index].color);
	_sync_gradient_fields();
	_write_gradient();
}

void HtmlUIValueEditorPopup::_stop_position_changed(double p_value) {
	if (building) {
		return;
	}
	_bar_moved(bar->get_selected(), p_value);
}

void HtmlUIValueEditorPopup::_remove_pressed() {
	const int index = bar->get_selected();
	ERR_FAIL_INDEX(index, gradient.stops.size());
	int colour_stops = 0;
	for (const ValueEditors::GradientStop &s : gradient.stops) {
		colour_stops += s.hint ? 0 : 1;
	}
	if (!gradient.stops[index].hint && colour_stops <= 2) {
		return;
	}
	gradient.stops.remove_at(index);
	bar->set_selected(MAX(0, index - 1));
	_sync_gradient_fields();
	_write_gradient();
}

void HtmlUIValueEditorPopup::_prelude_submitted(const String &p_text) {
	if (building) {
		return;
	}
	// What was typed must still be a gradient: try it, and put the old one back when it is not.
	ValueEditors::Gradient trial = gradient;
	trial.prelude = p_text.strip_edges();
	ValueEditors::Gradient reread;
	if (!ValueEditors::parse_gradient(ValueEditors::format_gradient(trial), reread)) {
		prelude_edit->set_text(gradient.prelude);
		return;
	}
	gradient.prelude = trial.prelude;
	_sync_gradient_fields();
	_write_gradient();
}

void HtmlUIValueEditorPopup::_gradient_dial_released(float p_degrees) {
	if (building) {
		return;
	}
	const String turned = LayoutModel::format_number(Math::round(p_degrees)) + "deg";
	if (gradient.shape() == "conic") {
		const Vector<String> words = gradient.prelude.strip_edges().split(" ", false);
		if (!words.is_empty() && words[0] == "from" && words.size() >= 2) {
			String rest;
			for (int i = 2; i < words.size(); i++) {
				rest += " " + words[i];
			}
			gradient.prelude = "from " + turned + rest;
		} else {
			gradient.prelude = "from " + turned + (gradient.prelude.is_empty() ? String() : " " + gradient.prelude);
		}
	} else {
		gradient.prelude = turned;
	}
	_sync_gradient_fields();
	_write_gradient();
}

void HtmlUIValueEditorPopup::test_move_stop(int p_index, float p_percent) {
	ERR_FAIL_NULL(bar);
	bar->set_selected(p_index);
	_bar_moved(p_index, p_percent);
}

void HtmlUIValueEditorPopup::test_select_stop(int p_index) {
	ERR_FAIL_NULL(bar);
	bar->set_selected(p_index);
	_sync_gradient_fields();
}

void HtmlUIValueEditorPopup::test_add_stop(float p_percent) {
	ERR_FAIL_NULL(bar);
	_bar_added(p_percent);
}

void HtmlUIValueEditorPopup::test_remove_stop(int p_index) {
	ERR_FAIL_NULL(bar);
	bar->set_selected(p_index);
	_remove_pressed();
}

void HtmlUIValueEditorPopup::test_set_stop_color(int p_index, const Color &p_color) {
	ERR_FAIL_NULL(bar);
	bar->set_selected(p_index);
	_stop_color_changed(p_color);
}

void HtmlUIValueEditorPopup::test_set_prelude(const String &p_prelude) {
	ERR_FAIL_NULL(prelude_edit);
	prelude_edit->set_text(p_prelude);
	_prelude_submitted(p_prelude);
}

HtmlUIValueEditorPopup::HtmlUIValueEditorPopup() {
}
