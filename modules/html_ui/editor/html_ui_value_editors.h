/**************************************************************************/
/*  html_ui_value_editors.h                                               */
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

#pragma once

#include "value_editors.h"

#include "scene/gui/control.h"
#include "scene/gui/popup.h"

class Button;
class CheckBox;
class ColorPickerButton;
class LineEdit;
class OptionButton;
class SpinBox;
class VBoxContainer;
class Label;

// A circular dial for an angle: the hand points the way the angle does (0 up, clockwise), drag it or press the arrow keys. `dragged`
// says the number while the pointer moves, `released` once when it lets go.
class HtmlUIAngleDial : public Control {
	GDCLASS(HtmlUIAngleDial, Control);

	float degrees = 0;
	bool dragging = false;
	bool snap_by_default = false;

	void _set_from_point(const Point2 &p_point, bool p_snap);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual Size2 get_minimum_size() const override;
	void set_degrees(float p_degrees);
	float get_degrees() const { return degrees; }
	// Where a click at an angle lands, for the tests (the control's own coordinates).
	Point2 get_point_for(float p_degrees) const;
	HtmlUIAngleDial();
};

// The cubic-bezier of an easing as a curve with a handle on each control point; steps() is drawn as stairs. A drag emits `released`
// once with the new points; `dragged` while it moves.
class HtmlUIEasingCurve : public Control {
	GDCLASS(HtmlUIEasingCurve, Control);

	HtmlUI::ValueEditors::Easing easing;
	int dragging = -1;

	Point2 _to_point(float p_x, float p_y) const;
	Point2 _from_point(const Point2 &p_point) const;
	Rect2 _plot() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual Size2 get_minimum_size() const override;
	void set_easing(const HtmlUI::ValueEditors::Easing &p_easing);
	const HtmlUI::ValueEditors::Easing &get_easing() const { return easing; }
	// The centre of handle 0 or 1 (the control's coordinates), for the tests.
	Point2 get_handle_point(int p_handle) const;
	// The curve value a point of the control stands for.
	Vector2 get_curve_position(const Point2 &p_point) const { return _from_point(p_point); }
	HtmlUIEasingCurve();
};

// The gradient as a bar with a marker per colour stop: click a marker to select it, drag it along, double-click the bar to add a stop.
class HtmlUIGradientBar : public Control {
	GDCLASS(HtmlUIGradientBar, Control);

	HtmlUI::ValueEditors::Gradient gradient;
	Vector<Color> colors; // One per stop (a hint has none: the colour is not used).
	int selected = 0;
	int dragging = -1;
	bool moved = false;

	Rect2 _bar() const;
	float _percent_at(float p_x) const;
	int _stop_at(const Point2 &p_point) const;
	Color _color_at(float p_percent) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual Size2 get_minimum_size() const override;
	void set_gradient(const HtmlUI::ValueEditors::Gradient &p_gradient, const Vector<Color> &p_colors);
	void set_selected(int p_index);
	int get_selected() const { return selected; }
	// Where a stop's marker is in the control, for the tests.
	Point2 get_marker_point(int p_index) const;
	Point2 get_bar_point(float p_percent) const;
	HtmlUIGradientBar();
};

// The popup the Styles pane's value buttons open: one editor for the part of a value they stand for (an angle, a shadow, an easing,
// a gradient). It edits the text it was given and says `value_changed(text)` with the new text of that part; the pane puts it back
// in the declaration. Drags and text fields say it when they finish, so a drag is one edit in the file, not a hundred.
class HtmlUIValueEditorPopup : public PopupPanel {
	GDCLASS(HtmlUIValueEditorPopup, PopupPanel);

	HtmlUI::ValueEditors::Kind kind = HtmlUI::ValueEditors::KIND_ANGLE;
	String property;
	String file; // For colour variables.
	VBoxContainer *body = nullptr;
	bool building = false; // Setting fields from the model must not write it back.

	// Angle.
	HtmlUI::ValueEditors::Angle angle;
	HtmlUIAngleDial *dial = nullptr;
	LineEdit *angle_edit = nullptr;
	OptionButton *angle_unit = nullptr;

	// Shadow.
	HtmlUI::ValueEditors::Shadow shadow;
	bool shadow_with_spread = true;
	SpinBox *shadow_fields[4] = {};
	CheckBox *shadow_inset = nullptr;
	ColorPickerButton *shadow_color = nullptr;

	// Easing.
	HtmlUI::ValueEditors::Easing easing;
	HtmlUIEasingCurve *curve = nullptr;
	OptionButton *easing_kind = nullptr;
	SpinBox *steps_count = nullptr;
	OptionButton *steps_jump = nullptr;
	Label *easing_text = nullptr;

	// Gradient.
	HtmlUI::ValueEditors::Gradient gradient;
	HtmlUIGradientBar *bar = nullptr;
	ColorPickerButton *stop_color = nullptr;
	SpinBox *stop_position = nullptr;
	LineEdit *prelude_edit = nullptr;
	HtmlUIAngleDial *gradient_dial = nullptr;
	Button *remove_stop = nullptr;

	void _clear_body();
	void _emit(const String &p_text);
	Color _color_of(const String &p_text) const;
	String _text_of(const Color &p_color, const String &p_old) const;

	void _build_angle();
	void _angle_dragged(float p_degrees);
	void _angle_released(float p_degrees);
	void _angle_text_submitted(const String &p_text);
	void _angle_unit_selected(int p_index);
	void _write_angle();

	void _build_shadow();
	void _shadow_field_changed(double p_value, int p_index);
	void _shadow_inset_toggled(bool p_on);
	void _shadow_color_changed(const Color &p_color);
	void _write_shadow();

	void _build_easing();
	void _sync_easing_fields();
	void _curve_dragged();
	void _curve_released();
	void _easing_kind_selected(int p_index);
	void _steps_changed(double p_value);
	void _steps_jump_selected(int p_index);
	void _write_easing();

	void _build_gradient();
	void _sync_gradient_fields();
	void _bar_selected(int p_index);
	void _bar_moved(int p_index, float p_percent);
	void _bar_added(float p_percent);
	void _stop_color_changed(const Color &p_color);
	void _stop_position_changed(double p_value);
	void _remove_pressed();
	void _prelude_submitted(const String &p_text);
	void _gradient_dial_released(float p_degrees);
	void _write_gradient();
	Vector<Color> _stop_colors() const;

protected:
	static void _bind_methods();

public:
	// Shows the editor for p_text, the part of a p_property declaration (a shadow, an angle...). False when p_text does not read.
	bool edit(HtmlUI::ValueEditors::Kind p_kind, const String &p_property, const String &p_text, const String &p_file = String());
	HtmlUI::ValueEditors::Kind get_kind() const { return kind; }

	// What the tests drive: each runs the code of the control it stands for.
	void test_set_angle(float p_degrees);
	void test_set_angle_unit(const String &p_unit);
	void test_set_shadow(int p_field, double p_value); // 0 x, 1 y, 2 blur, 3 spread.
	void test_set_shadow_inset(bool p_inset);
	void test_set_shadow_color(const Color &p_color);
	void test_set_easing_point(int p_index, const Vector2 &p_value); // p_index 0 or 1: the handle.
	void test_choose_easing(const String &p_keyword); // A keyword, "steps" or "custom".
	void test_set_steps(int p_count);
	void test_move_stop(int p_index, float p_percent);
	void test_select_stop(int p_index);
	void test_add_stop(float p_percent);
	void test_remove_stop(int p_index);
	void test_set_stop_color(int p_index, const Color &p_color);
	void test_set_prelude(const String &p_prelude);
	int get_stop_count() const { return gradient.stops.size(); }
	// The widgets, for the windowed test to look at and click.
	HtmlUIAngleDial *get_dial() const { return dial ? dial : gradient_dial; }
	HtmlUIEasingCurve *get_curve() const { return curve; }
	HtmlUIGradientBar *get_bar() const { return bar; }

	HtmlUIValueEditorPopup();
};
