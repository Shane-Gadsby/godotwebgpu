/**************************************************************************/
/*  html_ui_debugger.cpp                                                  */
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

#include "html_ui_debugger.h"

#include "cdp/html_ui_cdp.h"
#include "html_ui_computed_pane.h"
#include "html_ui_styles_pane.h"
#include "style_files.h"
#include "style_model.h"
#include "style_patch.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "editor/editor_interface.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/check_button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"

// ---- The profiler graph ----

HtmlUIProfilerGraph::HtmlUIProfilerGraph() {
	set_clip_contents(true);
}

Size2 HtmlUIProfilerGraph::get_minimum_size() const {
	return Size2(240, 130) * EDSCALE;
}

void HtmlUIProfilerGraph::set_series(const Vector<Series> &p_series, bool p_stacked, const String &p_unit) {
	series = p_series;
	stacked = p_stacked;
	unit = p_unit;
	clear_samples();
}

void HtmlUIProfilerGraph::add_sample(const Vector<float> &p_values) {
	Vector<float> v = p_values;
	v.resize(series.size());
	samples.push_back(v);
	while (samples.size() > capacity) {
		samples.remove_at(0);
	}
	queue_redraw();
}

void HtmlUIProfilerGraph::clear_samples() {
	samples.clear();
	queue_redraw();
}

float HtmlUIProfilerGraph::get_peak() const {
	float peak = 0.0f;
	for (const Vector<float> &s : samples) {
		float total = 0.0f, high = 0.0f;
		for (float f : s) {
			total += f;
			high = MAX(high, f);
		}
		peak = MAX(peak, stacked ? total : high);
	}
	return peak;
}

void HtmlUIProfilerGraph::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const Size2 size = get_size();
	draw_rect(Rect2(Point2(), size), Color(0.1, 0.11, 0.14, 1.0));
	Ref<Font> font = get_theme_font(SNAME("main"), EditorStringName(EditorFonts));
	const int fs = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
	const float legend_height = (float)(fs + 6);
	const Rect2 plot(Point2(34 * EDSCALE, legend_height), Size2(size.x - 38 * EDSCALE, size.y - legend_height - 4));
	float peak = fixed_max > 0.0f ? fixed_max : MAX(get_peak() * 1.15f, 1.0f);
	if (unit == "ms") {
		peak = MAX(peak, 1.0f);
	}
	const Color grid = Color(1, 1, 1, 0.12);
	for (int i = 0; i <= 3; i++) {
		const float y = plot.position.y + plot.size.y * (1.0f - i / 3.0f);
		draw_line(Point2(plot.position.x, y), Point2(plot.get_end().x, y), grid);
		if (font.is_valid()) {
			const String label = String::num(peak * i / 3.0f, peak < 10 ? 1 : 0);
			draw_string(font, Point2(2, y + fs / 2 - 1), label, HORIZONTAL_ALIGNMENT_LEFT, -1, fs - 2, Color(1, 1, 1, 0.6));
		}
	}
	// The legend, with the largest value on the graph.
	float lx = plot.position.x;
	for (int s = 0; s < series.size(); s++) {
		draw_rect(Rect2(Point2(lx, 4), Size2(fs - 2, fs - 2)), series[s].color);
		String text = series[s].name;
		if (!samples.is_empty()) {
			float high = 0.0f;
			for (const Vector<float> &sample : samples) {
				high = MAX(high, sample[s]);
			}
			text += " max " + String::num(high, high < 10 ? 2 : 0);
		}
		if (font.is_valid()) {
			draw_string(font, Point2(lx + fs, fs + 1), text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs - 2, Color(1, 1, 1, 0.85));
			lx += fs + font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs - 2).x + 10;
		}
	}
	if (samples.is_empty()) {
		return;
	}
	const float step = plot.size.x / (float)capacity;
	const float x0 = plot.get_end().x - step * samples.size();
	if (stacked) {
		for (int i = 0; i < samples.size(); i++) {
			float base = 0.0f;
			for (int s = 0; s < series.size(); s++) {
				const float v = samples[i][s];
				if (v <= 0.0f) {
					continue;
				}
				const float h = plot.size.y * MIN(v / peak, 1.0f);
				const float top = plot.get_end().y - plot.size.y * MIN((base + v) / peak, 1.0f);
				draw_rect(Rect2(Point2(x0 + step * i, top), Size2(MAX(step, 1.0f), h)), series[s].color);
				base += v;
			}
		}
	} else {
		for (int s = 0; s < series.size(); s++) {
			Vector<Vector2> points;
			for (int i = 0; i < samples.size(); i++) {
				points.push_back(Point2(x0 + step * i, plot.get_end().y - plot.size.y * MIN(samples[i][s] / peak, 1.0f)));
			}
			if (points.size() >= 2) {
				draw_polyline(points, series[s].color, 1.5f * EDSCALE);
			}
		}
	}
}

// ---- The tab ----

namespace {

struct Counter {
	const char *key;
	const char *label;
};
const Counter COUNTERS[] = {
	{ "elements", "Elements" },
	{ "boxes", "Boxes" },
	{ "canvas_items", "Canvas items" },
	{ "display_ops", "Display list ops" },
	{ "restyled_elements", "Restyled elements (last update)" },
	{ "relaid_boxes", "Laid out boxes (last update)" },
	{ "incremental_layouts", "Incremental layouts" },
	{ "full_layouts", "Full layouts" },
	{ "frame_draw_calls", "Draw calls (whole frame)" },
	{ "overdraw_average_layers", "Overdraw, average layers" },
	{ "overdraw_max_layers", "Overdraw, most layers" },
};
const int COUNTER_COUNT = 11;

const char *STAGES[] = { "sheets", "style", "layout", "display_list", "paint" };
const char *STAGE_LABELS[] = { "sheets", "style", "layout", "display list", "paint" };
const Color STAGE_COLORS[] = { Color(0.55, 0.45, 0.8), Color(0.35, 0.7, 0.45), Color(0.3, 0.55, 0.9), Color(0.9, 0.7, 0.25), Color(0.9, 0.4, 0.35) };

String _num(const Variant &p_value) {
	if (p_value.get_type() == Variant::FLOAT) {
		return String::num((double)p_value, 2);
	}
	return String::num_int64((int64_t)p_value);
}

} // namespace

HtmlUIDebuggerTab::HtmlUIDebuggerTab() {
	set_name(TTRC("HTML UI"));
	_build_ui();
}

void HtmlUIDebuggerTab::_build_ui() {
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	Label *view_label = memnew(Label);
	view_label->set_text(TTR("View"));
	bar->add_child(view_label);
	view_option = memnew(OptionButton);
	view_option->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	view_option->set_tooltip_text(TTR("The HtmlView of the running game to inspect."));
	view_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIDebuggerTab::_view_selected));
	bar->add_child(view_option);
	refresh_button = memnew(Button);
	refresh_button->set_text(TTR("Refresh"));
	refresh_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDebuggerTab::_request_views));
	bar->add_child(refresh_button);
	pick_button = memnew(Button);
	pick_button->set_toggle_mode(true);
	pick_button->set_text(TTR("Pick element"));
	pick_button->set_tooltip_text(TTR("Click an element in the running game to select it here. Esc or a right click cancels."));
	pick_button->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIDebuggerTab::_pick_toggled));
	bar->add_child(pick_button);
	record_button = memnew(Button);
	record_button->set_toggle_mode(true);
	record_button->set_text(TTR("Record"));
	record_button->set_tooltip_text(TTR("Records what you do to the selected view in the running game (clicks, typing, keys, pad actions, screens) and, when you stop, writes it as an HtmlUITester script to res://tests/recordings/ and opens it."));
	record_button->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIDebuggerTab::_record_toggled));
	bar->add_child(record_button);
	Label *draw_label = memnew(Label);
	draw_label->set_text(TTR("Draw"));
	bar->add_child(draw_label);
	draw_option = memnew(OptionButton);
	draw_option->add_item(TTR("Normal"), 0);
	draw_option->add_item(TTR("Overdraw"), 1);
	draw_option->add_item(TTR("Paint flashing"), 2);
	draw_option->set_tooltip_text(TTR("Overdraw tints every painted area by how many layers cover it (blue 1, green 2, yellow 3, orange 4, red 5 or more). Paint flashing flashes what an update drew again."));
	draw_option->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIDebuggerTab::_draw_selected));
	bar->add_child(draw_option);
	status_label = memnew(Label);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	bar->add_child(status_label);

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(split);

	dom_tree = memnew(Tree);
	dom_tree->set_hide_root(true);
	dom_tree->set_custom_minimum_size(Size2(260, 0) * EDSCALE);
	dom_tree->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUIDebuggerTab::_tree_item_selected));
	dom_tree->connect(SceneStringName(gui_input), callable_mp(this, &HtmlUIDebuggerTab::_dom_tree_gui_input));
	dom_tree->connect(SceneStringName(mouse_exited), callable_mp(this, &HtmlUIDebuggerTab::_dom_tree_exited));
	split->add_child(dom_tree);

	panes = memnew(TabContainer);
	panes->set_h_size_flags(SIZE_EXPAND_FILL);
	panes->connect("tab_changed", callable_mp(this, &HtmlUIDebuggerTab::_pane_changed));
	split->add_child(panes);

	// Styles.
	VBoxContainer *styles_box = memnew(VBoxContainer);
	styles_box->set_name(TTR("Styles"));
	panes->add_child(styles_box);
	styles_pane = memnew(HtmlUIStylesPane);
	styles_pane->set_v_size_flags(SIZE_EXPAND_FILL);
	styles_pane->connect("style_op", callable_mp(this, &HtmlUIDebuggerTab::_style_op));
	styles_pane->connect("source_requested", callable_mp(this, &HtmlUIDebuggerTab::_source_requested));
	styles_pane->connect("forced_state_changed", callable_mp(this, &HtmlUIDebuggerTab::_forced_state_changed));
	styles_box->add_child(styles_pane);

	// Computed.
	VBoxContainer *computed_box = memnew(VBoxContainer);
	computed_box->set_name(TTR("Computed"));
	panes->add_child(computed_box);
	computed_pane = memnew(HtmlUIComputedPane);
	computed_pane->set_v_size_flags(SIZE_EXPAND_FILL);
	computed_pane->connect("rule_requested", callable_mp(this, &HtmlUIDebuggerTab::_computed_rule_requested));
	computed_box->add_child(computed_pane);

	// Box model.
	VBoxContainer *box_box = memnew(VBoxContainer);
	box_box->set_name(TTR("Box model"));
	panes->add_child(box_box);
	box_model = memnew(HtmlUIBoxModel);
	box_model->set_v_size_flags(SIZE_EXPAND_FILL);
	box_box->add_child(box_model);
	box_model->connect("layer_hovered", callable_mp(this, &HtmlUIDebuggerTab::_box_layer_hovered));
	box_details = memnew(Label);
	box_details->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	box_box->add_child(box_details);

	// Element: classes, attributes, text.
	VBoxContainer *element_box = memnew(VBoxContainer);
	element_box->set_name(TTR("Element"));
	panes->add_child(element_box);
	element_source = memnew(Label);
	element_source->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	element_box->add_child(element_source);
	element_text = memnew(LineEdit);
	element_text->set_placeholder(TTR("Text content"));
	element_text->connect("text_submitted", callable_mp(this, &HtmlUIDebuggerTab::_text_submitted));
	element_box->add_child(element_text);
	Label *classes_label = memnew(Label);
	classes_label->set_text(TTR("Classes (untick to take one off the element)"));
	element_box->add_child(classes_label);
	classes_tree = memnew(Tree);
	classes_tree->set_hide_root(true);
	classes_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	classes_tree->connect("item_edited", callable_mp(this, &HtmlUIDebuggerTab::_classes_item_edited));
	element_box->add_child(classes_tree);
	HBoxContainer *class_row = memnew(HBoxContainer);
	element_box->add_child(class_row);
	new_class = memnew(LineEdit);
	new_class->set_placeholder(TTR("class"));
	new_class->set_h_size_flags(SIZE_EXPAND_FILL);
	new_class->connect("text_submitted", callable_mp(this, &HtmlUIDebuggerTab::_class_add).unbind(1));
	class_row->add_child(new_class);
	Button *add_class = memnew(Button);
	add_class->set_text(TTR("Add class"));
	add_class->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDebuggerTab::_class_add));
	class_row->add_child(add_class);
	Label *attributes_label = memnew(Label);
	attributes_label->set_text(TTR("Attributes"));
	element_box->add_child(attributes_label);
	attributes_tree = memnew(Tree);
	attributes_tree->set_columns(3);
	attributes_tree->set_hide_root(true);
	attributes_tree->set_column_expand(2, false);
	attributes_tree->set_column_expand_ratio(0, 2);
	attributes_tree->set_column_expand_ratio(1, 3);
	attributes_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	attributes_tree->connect("item_edited", callable_mp(this, &HtmlUIDebuggerTab::_attributes_item_edited));
	attributes_tree->connect("button_clicked", callable_mp(this, &HtmlUIDebuggerTab::_attribute_removed));
	element_box->add_child(attributes_tree);
	HBoxContainer *attr_row = memnew(HBoxContainer);
	element_box->add_child(attr_row);
	new_attribute_name = memnew(LineEdit);
	new_attribute_name->set_placeholder(TTR("attribute"));
	new_attribute_name->set_h_size_flags(SIZE_EXPAND_FILL);
	attr_row->add_child(new_attribute_name);
	new_attribute_value = memnew(LineEdit);
	new_attribute_value->set_placeholder(TTR("value"));
	new_attribute_value->set_h_size_flags(SIZE_EXPAND_FILL);
	new_attribute_value->connect("text_submitted", callable_mp(this, &HtmlUIDebuggerTab::_attribute_add).unbind(1));
	attr_row->add_child(new_attribute_value);
	Button *add_attr = memnew(Button);
	add_attr->set_text(TTR("Add"));
	add_attr->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDebuggerTab::_attribute_add));
	attr_row->add_child(add_attr);

	// Profiler.
	VBoxContainer *profiler_box = memnew(VBoxContainer);
	profiler_box->set_name(TTR("Profiler"));
	panes->add_child(profiler_box);
	profile_toggle = memnew(CheckButton);
	profile_toggle->set_text(TTR("Record"));
	profile_toggle->set_tooltip_text(TTR("Streams the per frame numbers of the selected view while on. It is on while this pane is shown."));
	profile_toggle->connect(SceneStringName(toggled), callable_mp(this, &HtmlUIDebuggerTab::_profile_toggled));
	profiler_box->add_child(profile_toggle);
	Label *time_label = memnew(Label);
	time_label->set_text(TTR("Update time per frame (ms): sheets, style, layout, display list, paint"));
	profiler_box->add_child(time_label);
	time_graph = memnew(HtmlUIProfilerGraph);
	Vector<HtmlUIProfilerGraph::Series> time_series;
	for (int i = 0; i < 5; i++) {
		time_series.push_back({ STAGE_LABELS[i], STAGE_COLORS[i] });
	}
	time_graph->set_series(time_series, true, "ms");
	profiler_box->add_child(time_graph);
	Label *count_label = memnew(Label);
	count_label->set_text(TTR("Elements restyled and boxes laid out per update"));
	profiler_box->add_child(count_label);
	count_graph = memnew(HtmlUIProfilerGraph);
	Vector<HtmlUIProfilerGraph::Series> count_series;
	count_series.push_back({ "restyled", Color(0.35, 0.8, 0.5) });
	count_series.push_back({ "laid out", Color(0.35, 0.6, 1.0) });
	count_graph->set_series(count_series, false, "");
	profiler_box->add_child(count_graph);
	counters_tree = memnew(Tree);
	counters_tree->set_columns(2);
	counters_tree->set_hide_root(true);
	counters_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	counters_tree->set_custom_minimum_size(Size2(0, 120) * EDSCALE);
	profiler_box->add_child(counters_tree);
	TreeItem *counters_root = counters_tree->create_item();
	for (int i = 0; i < COUNTER_COUNT; i++) {
		TreeItem *item = counters_tree->create_item(counters_root);
		item->set_text(0, String(COUNTERS[i].label));
		item->set_text(1, "-");
		item->set_metadata(0, String(COUNTERS[i].key));
	}

	// Warnings.
	VBoxContainer *warnings_box = memnew(VBoxContainer);
	warnings_box->set_name(TTR("Warnings"));
	panes->add_child(warnings_box);
	HBoxContainer *warnings_bar = memnew(HBoxContainer);
	warnings_box->add_child(warnings_bar);
	Button *warnings_refresh = memnew(Button);
	warnings_refresh->set_text(TTR("Check the page"));
	warnings_refresh->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIDebuggerTab::_request_warnings));
	warnings_bar->add_child(warnings_refresh);
	warnings_label = memnew(Label);
	warnings_bar->add_child(warnings_label);
	warnings_tree = memnew(Tree);
	warnings_tree->set_columns(3);
	warnings_tree->set_hide_root(true);
	warnings_tree->set_column_titles_visible(true);
	warnings_tree->set_column_title(0, TTR("Where"));
	warnings_tree->set_column_title(1, TTR("Kind"));
	warnings_tree->set_column_title(2, TTR("What"));
	warnings_tree->set_column_expand_ratio(0, 3);
	warnings_tree->set_column_expand_ratio(1, 2);
	warnings_tree->set_column_expand_ratio(2, 6);
	warnings_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	warnings_box->add_child(warnings_tree);

	refresh_timer = memnew(Timer);
	refresh_timer->set_wait_time(0.75);
	refresh_timer->connect("timeout", callable_mp(this, &HtmlUIDebuggerTab::_auto_refresh));
	add_child(refresh_timer);
}

// ---- Talking to the game ----

void HtmlUIDebuggerTab::set_session(const Ref<EditorDebuggerSession> &p_session) {
	session = p_session;
}

bool HtmlUIDebuggerTab::_ready_to_send() const {
	return session.is_valid() && session->is_active();
}

void HtmlUIDebuggerTab::_send(const String &p_message, const Array &p_args) {
	if (_ready_to_send()) {
		session->send_message("html_ui:" + p_message, p_args);
	}
}

void HtmlUIDebuggerTab::started() {
	_set_status(TTR("Connected to the game."));
	_request_views();
}

void HtmlUIDebuggerTab::stopped() {
	view_option->clear();
	dom_tree->clear();
	dom_items.clear();
	styles_pane->set_sections(Array());
	computed_pane->clear();
	warnings_tree->clear();
	view_id = 0;
	selected_node = -1;
	forced_node = -1;
	styles_pane->clear_forced_state();
	element.clear();
	profiling = false;
	refresh_timer->stop();
	updating_ui = true;
	profile_toggle->set_pressed(false);
	pick_button->set_pressed(false);
	record_button->set_pressed(false);
	updating_ui = false;
	time_graph->clear_samples();
	count_graph->clear_samples();
	_set_status(TTR("The game is not running."));
}

void HtmlUIDebuggerTab::_set_status(const String &p_text, bool p_error) {
	status_label->set_text(p_text);
	status_label->add_theme_color_override(SceneStringName(font_color), p_error ? Color(1, 0.45, 0.4) : Color(0.7, 0.7, 0.7));
}

void HtmlUIDebuggerTab::_request_views() {
	_send("list_views");
}

void HtmlUIDebuggerTab::_request_tree() {
	if (view_id == 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	_send("get_tree", a);
}

void HtmlUIDebuggerTab::_request_element() {
	if (view_id == 0 || selected_node < 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	a.push_back(selected_node);
	_send("get_element", a);
}

void HtmlUIDebuggerTab::_request_warnings() {
	if (view_id == 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	_send("get_warnings", a);
}

void HtmlUIDebuggerTab::handle_message(const String &p_message, const Array &p_data) {
	if (p_message == "views" && p_data.size() > 0) {
		_views(p_data[0]);
	} else if (p_message == "tree") {
		_tree(p_data);
	} else if (p_message == "element") {
		_element(p_data);
	} else if (p_message == "hover") {
		_picked(p_data, false);
	} else if (p_message == "picked") {
		_picked(p_data, true);
	} else if (p_message == "pick_cancelled") {
		updating_ui = true;
		pick_button->set_pressed(false);
		updating_ui = false;
		pick_active = false;
		_set_status(TTR("Picking cancelled."));
	} else if (p_message == "recording") {
		const bool on = p_data.size() > 0 && bool(p_data[0]);
		updating_ui = true;
		record_button->set_pressed(on);
		updating_ui = false;
		if (on) {
			_set_status(TTR("Recording. Play the game, then press Record again to stop."));
		} else if (p_data.size() > 1) {
			_set_status(TTR("The game could not start a recording: it has no such view."), true);
		}
	} else if (p_message == "recorded") {
		_recorded(p_data);
	} else if (p_message == "stats" && p_data.size() > 0) {
		_stats(p_data[0]);
	} else if (p_message == "edit_result") {
		_edit_result(p_data);
	} else if (p_message == "warnings") {
		_warnings(p_data);
	}
}

// ---- Views and the tree ----

void HtmlUIDebuggerTab::_views(const Array &p_views) {
	updating_ui = true;
	view_option->clear();
	int select = -1;
	for (int i = 0; i < p_views.size(); i++) {
		Dictionary v = p_views[i];
		String label = String(v.get("name", String()));
		const String doc = v.get("document", String());
		if (!doc.is_empty()) {
			label += "  " + doc.get_file();
		}
		label += vformat("  (%d)", (int)v.get("elements", 0));
		view_option->add_item(label);
		view_option->set_item_metadata(i, v["id"]);
		if (int64_t(v["id"]) == view_id) {
			select = i;
		}
	}
	if (select < 0 && p_views.size() > 0) {
		select = 0;
	}
	bool changed = false;
	if (select >= 0) {
		view_option->select(select);
		const int64_t id = view_option->get_item_metadata(select);
		changed = id != view_id;
		view_id = id;
	} else {
		view_id = 0;
		dom_tree->clear();
		dom_items.clear();
	}
	updating_ui = false;
	if (p_views.is_empty()) {
		_set_status(TTR("The game has no HtmlView in its scene tree."));
	} else {
		_set_status(vformat(TTR("%d HtmlView(s) in the running game."), p_views.size()));
	}
	if (!p_views.is_empty() && (changed || dom_items.is_empty())) {
		selected_node = -1;
		_request_tree();
		_request_warnings();
	}
}

void HtmlUIDebuggerTab::_view_selected(int p_index) {
	if (updating_ui || p_index < 0) {
		return;
	}
	view_id = view_option->get_item_metadata(p_index);
	selected_node = -1;
	element.clear();
	time_graph->clear_samples();
	count_graph->clear_samples();
	_request_tree();
	_request_warnings();
	_draw_selected(draw_option->get_selected());
}

void HtmlUIDebuggerTab::_tree(const Array &p_args) {
	if (p_args.size() < 2 || int64_t(p_args[0]) != view_id) {
		return;
	}
	const Array entries = p_args[1];
	updating_ui = true;
	dom_tree->clear();
	dom_items.clear();
	TreeItem *root = dom_tree->create_item();
	Vector<TreeItem *> stack;
	for (int i = 0; i < entries.size(); i++) {
		const Array e = entries[i];
		if (e.size() < 9) {
			continue;
		}
		const int depth = e[2];
		TreeItem *parent = depth == 0 || stack.is_empty() ? root : stack[MIN(depth, stack.size()) - 1];
		TreeItem *item = dom_tree->create_item(parent);
		String label = String(e[3]);
		if (!String(e[4]).is_empty()) {
			label += "#" + String(e[4]);
		}
		for (const String &c : String(e[5]).split(" ", false)) {
			label += "." + c;
		}
		const String text = e[6];
		if (!text.is_empty() && int(e[7]) == 0) {
			label += "  \"" + text + "\"";
		}
		item->set_text(0, label);
		item->set_metadata(0, e[0]);
		if (!bool(e[8])) {
			item->set_custom_color(0, Color(0.6, 0.6, 0.6)); // display: none
		}
		if (depth >= 3) {
			item->set_collapsed(true);
		}
		dom_items[int64_t(e[0])] = item;
		stack.resize(MAX(depth, 0) + 1);
		stack.write[depth] = item;
	}
	int64_t want = pending_select >= 0 ? pending_select : selected_node;
	pending_select = -1;
	if (want >= 0 && dom_items.has(want)) {
		TreeItem *item = dom_items[want];
		for (TreeItem *p = item->get_parent(); p; p = p->get_parent()) {
			p->set_collapsed(false);
		}
		item->select(0);
		dom_tree->scroll_to_item(item);
		selected_node = want;
	} else if (want >= 0) {
		selected_node = -1;
	}
	updating_ui = false;
	if (selected_node >= 0) {
		_request_element();
	}
}

void HtmlUIDebuggerTab::_tree_item_selected() {
	if (updating_ui) {
		return;
	}
	TreeItem *item = dom_tree->get_selected();
	if (!item) {
		return;
	}
	selected_node = item->get_metadata(0);
	show_source_next = true;
	removed_classes.clear();
	Array a;
	a.push_back(view_id);
	a.push_back(selected_node);
	_send("select", a);
	_request_element();
}

void HtmlUIDebuggerTab::_picked(const Array &p_args, bool p_final) {
	if (p_args.size() < 2) {
		return;
	}
	const int64_t picked_view = p_args[0];
	const int64_t node = p_args[1];
	if (!p_final) {
		_set_status(node >= 0 ? vformat(TTR("Pointing at element %d. Click to select it."), (int)node) : TTR("Click an element in the game."));
		if (dom_items.has(node) && picked_view == view_id) {
			updating_ui = true;
			dom_items[node]->select(0);
			dom_tree->scroll_to_item(dom_items[node]);
			updating_ui = false;
		}
		return;
	}
	pick_active = false;
	updating_ui = true;
	pick_button->set_pressed(false);
	updating_ui = false;
	if (picked_view != view_id) {
		for (int i = 0; i < view_option->get_item_count(); i++) {
			if (int64_t(view_option->get_item_metadata(i)) == picked_view) {
				updating_ui = true;
				view_option->select(i);
				updating_ui = false;
				view_id = picked_view;
				pending_select = node;
				_request_tree();
				return;
			}
		}
		return;
	}
	if (dom_items.has(node)) {
		TreeItem *item = dom_items[node];
		for (TreeItem *p = item->get_parent(); p; p = p->get_parent()) {
			p->set_collapsed(false);
		}
		item->select(0);
		dom_tree->scroll_to_item(item);
		// The pointer already had this item selected while hovering, and selecting it again raises nothing.
		selected_node = -1;
		_tree_item_selected();
	} else {
		// A new element since the tree was fetched.
		pending_select = node;
		_request_tree();
	}
	_set_status(TTR("Picked."));
}

void HtmlUIDebuggerTab::_pick_toggled(bool p_on) {
	if (updating_ui) {
		return;
	}
	pick_active = p_on;
	Array a;
	a.push_back(p_on);
	_send("pick_mode", a);
	_set_status(p_on ? TTR("Click an element in the game. Esc or a right click cancels.") : TTR("Picking cancelled."));
}

void HtmlUIDebuggerTab::_record_toggled(bool p_on) {
	if (updating_ui) {
		return;
	}
	Array a;
	if (p_on) {
		a.push_back(view_id);
	}
	_send(p_on ? "record_start" : "record_stop", a);
}

String HtmlUIDebuggerTab::recording_path(const String &p_view_name) {
	String name = p_view_name.validate_filename().replace(" ", "_");
	if (name.is_empty()) {
		name = "view";
	}
	const String stamp = Time::get_singleton()->get_datetime_string_from_system().replace("-", "").replace(":", "").replace("T", "_");
	return "res://tests/recordings/" + name + "_" + stamp + ".gd";
}

// The game stopped recording: [script, step count, view name, warnings].
void HtmlUIDebuggerTab::_recorded(const Array &p_args) {
	updating_ui = true;
	record_button->set_pressed(false);
	updating_ui = false;
	if (p_args.size() < 3) {
		return;
	}
	const String script = p_args[0];
	const int steps = p_args[1];
	if (steps == 0) {
		_set_status(TTR("Nothing was recorded: no clicks, keys or actions reached the view."));
		return;
	}
	const String path = recording_path(p_args[2]);
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(path.get_base_dir()));
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		_set_status(vformat(TTR("Cannot write %s."), path), true);
		return;
	}
	f->store_string(script);
	f.unref();
	String warning;
	if (p_args.size() > 3 && Array(p_args[3]).size() > 0) {
		warning = vformat(TTR(" %d line(s) pick an element by its place in the page: give it an id or a data-test attribute."), Array(p_args[3]).size());
	}
	_set_status(vformat(TTR("Recorded %d step(s) to %s."), steps, path) + warning);
	if (EditorInterface::get_singleton()) {
		EditorFileSystem *fs = EditorInterface::get_singleton()->get_resource_filesystem();
		if (fs) {
			fs->update_file(path);
		}
		Ref<Script> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		if (loaded.is_valid()) {
			EditorInterface::get_singleton()->edit_script(loaded);
		}
	}
}

void HtmlUIDebuggerTab::_draw_selected(int p_index) {
	if (view_id == 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	a.push_back(p_index);
	_send("debug_draw", a);
}

// ---- The selected element ----

void HtmlUIDebuggerTab::_element(const Array &p_args) {
	if (p_args.size() < 2 || int64_t(p_args[0]) != view_id) {
		return;
	}
	Dictionary d = p_args[1];
	if (int64_t(d.get("node", -1)) != selected_node) {
		return;
	}
	element = d;
	_show_element();
}

void HtmlUIDebuggerTab::_send_forced_state(int64_t p_node, bool p_hover, bool p_active, bool p_focus) {
	last_forced.clear();
	last_forced["node"] = p_node;
	last_forced["hover"] = p_hover;
	last_forced["active"] = p_active;
	last_forced["focus"] = p_focus;
	Array a;
	a.push_back(view_id);
	a.push_back(p_node);
	a.push_back(p_hover);
	a.push_back(p_active);
	a.push_back(p_focus);
	_send("force_state", a);
}

void HtmlUIDebuggerTab::_box_layer_hovered(int p_layer) {
	last_layer = p_layer;
	if (view_id == 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	a.push_back(p_layer);
	_send("highlight_layer", a);
}

void HtmlUIDebuggerTab::_forced_state_changed(bool p_hover, bool p_active, bool p_focus) {
	if (selected_node < 0) {
		styles_pane->clear_forced_state();
		return;
	}
	forced_node = (p_hover || p_active || p_focus) ? selected_node : -1;
	_send_forced_state(selected_node, p_hover, p_active, p_focus);
	_request_element(); // The rules that match change with the state.
}

void HtmlUIDebuggerTab::test_set_forced_state(bool p_hover, bool p_active, bool p_focus) {
	styles_pane->test_set_forced_state(p_hover, p_active, p_focus);
}

void HtmlUIDebuggerTab::_show_element() {
	if (forced_node != -1 && forced_node != selected_node) {
		// What was held was on the element that is no longer selected.
		_send_forced_state(-1, false, false, false);
		forced_node = -1;
		styles_pane->clear_forced_state();
	}
	updating_ui = true;
	_show_styles();
	_show_computed();
	_show_box();
	_show_classes();
	_show_attributes();
	Dictionary source = element.get("source", Dictionary());
	element_source->set_text(vformat(TTR("<%s> at %s:%d"), String(element.get("tag", String())), String(source.get("file", String())), (int)source.get("line", 0)));
	if (!element_text->has_focus()) {
		element_text->set_text(element.get("text", String()));
	}
	element_text->set_editable(bool(element.get("has_text_only", false)));
	updating_ui = false;
	if (show_source_next) {
		show_source_next = false;
		_show_selection_source(); // The element's start tag in its file, in the file view of the Styles pane.
	}
}

void HtmlUIDebuggerTab::_show_styles() {
	HtmlUIStyleFiles::TextSource text;
	style_sections = HtmlUI::StyleModel::build_sections(element.get("matched", Array()), element.get("inherited", Array()), _style_context(), text);
	styles_pane->set_sections(style_sections);
	Vector<String> classes;
	const Array class_list = element.get("classes", Array());
	for (int i = 0; i < class_list.size(); i++) {
		classes.push_back(class_list[i]);
	}
	styles_pane->set_new_rule_selector(HtmlUI::StylePatch::selector_for_element(element.get("tag", String()), element.get("id", String()), classes));
}

// What the Styles pane's edits need to know about the selected element and the page.
Dictionary HtmlUIDebuggerTab::_style_context() const {
	Dictionary c;
	const Dictionary source = element.get("source", Dictionary());
	const String html_file = source.get("file", String());
	c["html_file"] = html_file;
	const Dictionary attributes = element.get("attributes", Dictionary());
	c["inline_value"] = attributes.get("style", String());
	if (!html_file.is_empty()) {
		HtmlUIStyleFiles::TextSource text;
		c["element_offset"] = HtmlUI::StylePatch::offset_of_line_column(text.get_text(html_file), source.get("line", 0), source.get("column", 0));
	}
	c["new_rule_sheet"] = HtmlUI::StyleModel::pick_new_rule_sheet(element.get("matched", Array()), element.get("sheets", Array()), html_file);
	return c;
}

void HtmlUIDebuggerTab::_bind_methods() {
	ClassDB::bind_method(D_METHOD("apply_style_text", "file", "text", "live"), &HtmlUIDebuggerTab::apply_style_text);
}

void HtmlUIDebuggerTab::_style_op(const Dictionary &p_edit) {
	if (selected_node < 0) {
		return;
	}
	const Dictionary context = _style_context();
	HtmlUI::StyleSource src;
	HtmlUI::StyleTarget target;
	HtmlUI::StyleOp op;
	String error;
	if (!HtmlUI::StyleModel::make_request(p_edit, context, src, target, op, error)) {
		_set_status(error, true);
		styles_pane->set_status(error, true);
		_show_styles();
		return;
	}
	HtmlUIStyleFiles::TextSource text;
	const HtmlUI::StylePatchResult r = HtmlUI::StylePatch::compute(src, target, op, text);
	if (!r.error.is_empty()) {
		_set_status(r.error, true);
		styles_pane->set_status(r.error, true);
		_show_styles(); // The fields show what the page has.
		return;
	}
	if (!r.changed) {
		_show_styles();
		return;
	}
	// What the running page takes over: the same text the file gets. The file is the source of truth: when the game's copy had drifted
	// from it (edited in the running game, or the file changed after the game loaded it) the game is brought to the file's text with
	// this edit, and the notice says so. Undo puts back what each had, the game's copy included.
	Dictionary live_new, live_old;
	String drifted; // The file or attribute whose game copy was not the file's text.
	if (src.kind == HtmlUI::StyleSource::SOURCE_ATTRIBUTE) {
		live_new["kind"] = "attribute";
		live_new["name"] = "style";
		live_old["kind"] = "attribute";
		live_old["name"] = "style";
		// An ancestor's style attribute (edited from an "Inherited from" section): the edit is for that element, not the selected one.
		const int64_t owner = Dictionary(p_edit.get("rule", Dictionary())).get("owner_node", -1);
		if (owner >= 0) {
			live_new["node"] = owner;
			live_old["node"] = owner;
		}
		if (r.attribute_removed) {
			live_new["remove"] = true;
		} else {
			live_new["value"] = r.attribute_value;
		}
		if (r.had_attribute) {
			live_old["value"] = r.old_attribute_value;
		} else {
			live_old["remove"] = true;
		}
		const Variant game_value = _game_style_attribute(owner);
		if (game_value.get_type() != Variant::NIL && String(game_value) != r.old_attribute_value) {
			drifted = vformat(TTR("the style attribute of <%s>"), String(owner >= 0 ? _ancestor_tag(owner) : String(element.get("tag", String()))));
			if (String(game_value).is_empty()) {
				live_old["remove"] = true;
				live_old.erase("value");
			} else {
				live_old["value"] = String(game_value);
				live_old.erase("remove");
			}
		}
	} else {
		const Dictionary rule = p_edit.get("rule", Dictionary());
		const Dictionary sheet = context.get("new_rule_sheet", Dictionary());
		const int sheet_index = String(p_edit.get("kind", String())) == "new_rule" ? int(sheet.get("sheet_index", -1)) : int(rule.get("sheet_index", -1));
		live_new["kind"] = "sheet_text";
		live_new["sheet_index"] = sheet_index;
		live_new["text"] = r.sheet_text;
		live_old["kind"] = "sheet_text";
		live_old["sheet_index"] = sheet_index;
		live_old["text"] = r.old_sheet_text;
		const Variant game_text = _game_sheet_text(sheet_index);
		if (game_text.get_type() != Variant::NIL && String(game_text) != r.old_sheet_text) {
			drifted = r.file.get_file();
			live_old["text"] = String(game_text);
		}
	}
	last_style_file = r.file;
	last_live_undo = live_old;
	HtmlUI::StylePatch::changed_lines(r, last_style_from, last_style_to);
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	if (!ur) {
		apply_style_text(r.file, r.new_text, live_new);
	} else {
		ur->create_action(vformat(TTR("Set style %s"), String(p_edit.get("kind", String())).replace("_", " ")), UndoRedo::MERGE_DISABLE, this, false, false);
		ur->add_do_method(this, "apply_style_text", r.file, r.new_text, live_new);
		ur->add_undo_method(this, "apply_style_text", r.file, r.old_text, live_old);
		ur->commit_action();
	}
	String saved = vformat(TTR("Saved to %s:%d and applied in the game."), r.file.get_file(), last_style_from);
	if (!drifted.is_empty()) {
		saved += " " + vformat(TTR("The game's copy of %s was not the file's (edited in the running game, or the file changed after the game loaded it): the game now has the file's text with this edit. Undo puts both back as they were."), drifted);
	}
	styles_pane->set_status(saved);
	_set_status(saved);
}

// The text the game has of a sheet (the sheets list the page sent), or null when it did not say.
Variant HtmlUIDebuggerTab::_game_sheet_text(int p_sheet_index) const {
	const Array sheets = element.get("sheets", Array());
	for (int i = 0; i < sheets.size(); i++) {
		const Dictionary s = sheets[i];
		if (int(s.get("sheet_index", -1)) == p_sheet_index && s.has("text")) {
			return s["text"];
		}
	}
	return Variant();
}

// The style attribute of the selected element, or of the ancestor with this node id (-1: the selected one), as the game has it; null when not known.
Variant HtmlUIDebuggerTab::_game_style_attribute(int64_t p_owner) const {
	if (p_owner < 0) {
		const Dictionary attributes = element.get("attributes", Dictionary());
		return String(attributes.get("style", String()));
	}
	const Array inherited = element.get("inherited", Array());
	for (int i = 0; i < inherited.size(); i++) {
		const Dictionary s = inherited[i];
		if (int64_t(s.get("node", -1)) == p_owner) {
			return String(s.get("inline_value", String()));
		}
	}
	return Variant();
}

String HtmlUIDebuggerTab::_ancestor_tag(int64_t p_owner) const {
	const Array inherited = element.get("inherited", Array());
	for (int i = 0; i < inherited.size(); i++) {
		const Dictionary s = inherited[i];
		if (int64_t(s.get("node", -1)) == p_owner) {
			return s.get("tag", String());
		}
	}
	return String();
}

void HtmlUIDebuggerTab::test_set_element(const Dictionary &p_element) {
	view_id = p_element.get("view", 0);
	selected_node = p_element.get("node", -1);
	element = p_element;
	_show_element();
}

void HtmlUIDebuggerTab::apply_style_text(const String &p_file, const String &p_text, const Dictionary &p_live) {
	bool buffer_only = false;
	String error;
	if (!HtmlUIStyleFiles::write_text(p_file, p_text, buffer_only, error)) {
		_set_status(error, true);
		styles_pane->set_status(error, true);
		return;
	}
	styles_pane->show_source(p_file, p_text, p_file == last_style_file ? last_style_from : 0, p_file == last_style_file ? last_style_to : 0);
	if (buffer_only) {
		styles_pane->set_status(vformat(TTR("%s has unsaved changes in the script editor: they were patched there."), p_file.get_file()));
	}
	last_live_edit = p_live;
	if (_ready_to_send() && view_id != 0 && selected_node >= 0) {
		_send_edit(p_live);
	}
}

void HtmlUIDebuggerTab::_source_requested(const String &p_file, int p_line) {
	HtmlUIStyleFiles::TextSource text;
	styles_pane->show_source_at(p_file, text.get_text(p_file), p_line);
}

void HtmlUIDebuggerTab::_show_selection_source() {
	const Dictionary source = element.get("source", Dictionary());
	const String file = source.get("file", String());
	if (file.is_empty()) {
		return;
	}
	HtmlUIStyleFiles::TextSource text;
	styles_pane->show_source_at(file, text.get_text(file), source.get("line", 0));
}

void HtmlUIDebuggerTab::_dom_tree_exited() {
	if (view_id == 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	a.push_back(int64_t(-1));
	_send("hover", a);
}

void HtmlUIDebuggerTab::_dom_tree_gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_null() || view_id == 0) {
		return;
	}
	TreeItem *item = dom_tree->get_item_at_position(mm->get_position());
	Array a;
	a.push_back(view_id);
	a.push_back(item ? int64_t(item->get_metadata(0)) : int64_t(-1));
	_send("hover", a); // The game outlines the element the tree is pointing at.
}

void HtmlUIDebuggerTab::_show_computed() {
	computed_pane->set_data(element.get("computed", Dictionary()), element.get("computed_default", Array()), style_sections);
}

// A declaration under a computed property was chosen: the Styles pane shows its rule.
void HtmlUIDebuggerTab::_computed_rule_requested(const String &p_rule_key, const String &p_file, int p_line) {
	panes->set_current_tab(0);
	styles_pane->reveal_rule(p_rule_key);
	_source_requested(p_file, p_line);
}

void HtmlUIDebuggerTab::_show_box() {
	const Dictionary box = element.get("box", Dictionary());
	if (box.is_empty()) {
		box_model->clear();
		box_details->set_text(TTR("This element has no box (display: none)."));
		return;
	}
	HtmlUIOverlay::Box b;
	b.border_box = box["border_box"];
	const Array margin = box["margin"], border = box["border"], padding = box["padding"];
	for (int i = 0; i < 4; i++) {
		b.margin[i] = margin[i];
		b.border[i] = border[i];
		b.padding[i] = padding[i];
	}
	box_model->set_box(b);
	const Rect2 content = box["content_box"];
	box_details->set_text(vformat(TTR("Position %d, %d    Size %d x %d    Content %d x %d"), (int)Math::round(b.border_box.position.x), (int)Math::round(b.border_box.position.y), (int)Math::round(b.border_box.size.x), (int)Math::round(b.border_box.size.y), (int)Math::round(content.size.x), (int)Math::round(content.size.y)));
}

void HtmlUIDebuggerTab::_show_classes() {
	classes_tree->clear();
	TreeItem *root = classes_tree->create_item();
	const Array classes = element.get("classes", Array());
	Vector<String> all;
	for (int i = 0; i < classes.size(); i++) {
		all.push_back(classes[i]);
	}
	for (const String &r : removed_classes) {
		if (!all.has(r)) {
			all.push_back(r);
		}
	}
	for (const String &c : all) {
		TreeItem *item = classes_tree->create_item(root);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		item->set_text(0, c);
		item->set_editable(0, true);
		item->set_checked(0, !removed_classes.has(c));
	}
}

void HtmlUIDebuggerTab::_show_attributes() {
	attributes_tree->clear();
	TreeItem *root = attributes_tree->create_item();
	const Dictionary attributes = element.get("attributes", Dictionary());
	Array keys = attributes.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (key == "class") {
			continue; // The classes have their own list.
		}
		TreeItem *item = attributes_tree->create_item(root);
		item->set_text(0, key);
		item->set_text(1, attributes[key]);
		item->set_editable(1, true);
		item->add_button(2, attributes_tree->get_theme_icon(SNAME("Remove"), EditorStringName(EditorIcons)), 0, false, TTR("Remove the attribute"));
	}
}

// ---- Edits ----

void HtmlUIDebuggerTab::_send_edit(const Dictionary &p_edit) {
	if (view_id == 0 || selected_node < 0) {
		return;
	}
	Array a;
	a.push_back(view_id);
	a.push_back(p_edit.has("node") ? int64_t(p_edit["node"]) : selected_node); // An edit of an ancestor names it.

	a.push_back(p_edit);
	_send("edit", a);
}

void HtmlUIDebuggerTab::_classes_item_edited() {
	if (updating_ui) {
		return;
	}
	TreeItem *item = classes_tree->get_edited();
	if (!item) {
		return;
	}
	const String name = item->get_text(0);
	const bool on = item->is_checked(0);
	if (on) {
		removed_classes.erase(name);
	} else if (!removed_classes.has(name)) {
		removed_classes.push_back(name);
	}
	Dictionary edit;
	edit["kind"] = "class";
	edit["name"] = name;
	edit["on"] = on;
	_send_edit(edit);
}

void HtmlUIDebuggerTab::_class_add() {
	const String name = new_class->get_text().strip_edges();
	if (name.is_empty()) {
		return;
	}
	removed_classes.erase(name);
	Dictionary edit;
	edit["kind"] = "class";
	edit["name"] = name;
	edit["on"] = true;
	_send_edit(edit);
	new_class->clear();
}

void HtmlUIDebuggerTab::_attributes_item_edited() {
	if (updating_ui) {
		return;
	}
	TreeItem *item = attributes_tree->get_edited();
	if (!item) {
		return;
	}
	Dictionary edit;
	edit["kind"] = "attribute";
	edit["name"] = item->get_text(0);
	edit["value"] = item->get_text(1);
	_send_edit(edit);
}

void HtmlUIDebuggerTab::_attribute_add() {
	const String name = new_attribute_name->get_text().strip_edges();
	if (name.is_empty()) {
		return;
	}
	Dictionary edit;
	edit["kind"] = "attribute";
	edit["name"] = name;
	edit["value"] = new_attribute_value->get_text();
	_send_edit(edit);
	new_attribute_name->clear();
	new_attribute_value->clear();
}

void HtmlUIDebuggerTab::_attribute_removed(Object *p_item, int p_column, int p_id, int p_mouse_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item) {
		return;
	}
	Dictionary edit;
	edit["kind"] = "attribute";
	edit["name"] = item->get_text(0);
	edit["remove"] = true;
	_send_edit(edit);
}

void HtmlUIDebuggerTab::_text_submitted(const String &p_text) {
	Dictionary edit;
	edit["kind"] = "text";
	edit["value"] = p_text;
	_send_edit(edit);
}

void HtmlUIDebuggerTab::_edit_result(const Array &p_args) {
	if (p_args.size() < 4) {
		return;
	}
	if (bool(p_args[2])) {
		_set_status(TTR("Applied in the running game."));
		_request_tree(); // Ids, classes and text show in the tree labels.
	} else {
		_set_status(String(p_args[3]), true);
		_request_element(); // The panes show what the page really has.
	}
}

// ---- Profiler ----

void HtmlUIDebuggerTab::_profile_toggled(bool p_on) {
	if (updating_ui) {
		return;
	}
	profiling = p_on;
	Array a;
	a.push_back(p_on);
	_send("profile", a);
	if (p_on) {
		refresh_timer->start();
	} else {
		refresh_timer->stop();
	}
}

void HtmlUIDebuggerTab::_pane_changed(int p_tab) {
	// The numbers only flow while the profiler is on screen.
	Control *pane = panes->get_tab_control(p_tab);
	const bool want = pane && pane->get_name() == String(TTR("Profiler"));
	if (want != profile_toggle->is_pressed()) {
		profile_toggle->set_pressed(want); // Emits toggled.
	}
}

void HtmlUIDebuggerTab::_auto_refresh() {
	// The page changed under the tree (the game edits its DOM): fetch it again.
	if (profiling && last_stats.has("dom_version") && int64_t(last_stats["dom_version"]) != tree_version) {
		tree_version = last_stats["dom_version"];
		_request_tree();
	}
}

void HtmlUIDebuggerTab::_stats(const Array &p_all) {
	Dictionary mine;
	for (int i = 0; i < p_all.size(); i++) {
		const Dictionary d = p_all[i];
		if (int64_t(d.get("view", 0)) == view_id) {
			mine = d;
		}
	}
	if (mine.is_empty()) {
		return;
	}
	const bool fresh = int64_t(mine.get("update_serial", 0)) != last_serial;
	last_serial = mine.get("update_serial", 0);
	last_stats = mine;
	if (tree_version < 0) {
		tree_version = mine.get("dom_version", 0);
	}
	Vector<float> time;
	for (int i = 0; i < 5; i++) {
		time.push_back(fresh ? float(int64_t(mine.get(STAGES[i], 0))) / 1000.0f : 0.0f);
	}
	time_graph->add_sample(time);
	Vector<float> counts;
	counts.push_back(fresh ? float(int64_t(mine.get("restyled_elements", 0))) : 0.0f);
	counts.push_back(fresh ? float(int(mine.get("relaid_boxes", 0))) : 0.0f);
	count_graph->add_sample(counts);

	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (now - last_counters_msec < 150) {
		return;
	}
	last_counters_msec = now;
	TreeItem *root = counters_tree->get_root();
	for (TreeItem *item = root ? root->get_first_child() : nullptr; item; item = item->get_next()) {
		const String key = item->get_metadata(0);
		item->set_text(1, mine.has(key) ? _num(mine[key]) : String("-"));
	}
}

// ---- Warnings ----

void HtmlUIDebuggerTab::_warnings(const Array &p_args) {
	if (p_args.size() < 2 || int64_t(p_args[0]) != view_id) {
		return;
	}
	const Array list = p_args[1];
	warnings_tree->clear();
	TreeItem *root = warnings_tree->create_item();
	for (int i = 0; i < list.size(); i++) {
		const Dictionary w = list[i];
		TreeItem *item = warnings_tree->create_item(root);
		item->set_text(0, vformat("%s:%d", String(w.get("file", String())).get_file(), (int)w.get("line", 0)));
		item->set_tooltip_text(0, vformat("%s:%d:%d", String(w.get("file", String())), (int)w.get("line", 0), (int)w.get("column", 0)));
		item->set_text(1, String(w.get("kind", String())).replace("_", " "));
		item->set_text(2, w.get("message", String()));
		item->set_custom_color(1, Color(1.0, 0.8, 0.4));
	}
	warnings_label->set_text(list.is_empty() ? TTR("No unsupported CSS found.") : vformat(TTR("%d ignored declarations, rules or at-rules."), list.size()));
}

// ---- The plugin ----

bool HtmlUIEditorDebugger::has_capture(const String &p_capture) const {
	return p_capture == "html_ui";
}

bool HtmlUIEditorDebugger::capture(const String &p_message, const Array &p_data, int p_session) {
	HtmlUIDebuggerTab *tab = tabs.has(p_session) ? Object::cast_to<HtmlUIDebuggerTab>(ObjectDB::get_instance(tabs[p_session])) : nullptr;
	if (!tab || !p_message.begins_with("html_ui:")) {
		return false;
	}
	if (HtmlUICdp *cdp = HtmlUICdp::get_singleton()) {
		const String message = p_message.substr(8);
		cdp->set_game_debugger(get_instance_id());
		if (cdp->game_message(p_session, message, p_data)) {
			return true;
		}
		if (message == "views" && p_data.size() > 0) {
			cdp->game_views_changed(p_session, p_data[0]);
		}
	}
	tab->handle_message(p_message.substr(8), p_data);
	return true;
}

void HtmlUIEditorDebugger::send(int p_session, const String &p_message, const Array &p_args) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	if (session.is_valid() && session->is_active()) {
		session->send_message("html_ui:" + p_message, p_args);
	}
}

void HtmlUIEditorDebugger::_stopped(int p_session) {
	if (HtmlUICdp *cdp = HtmlUICdp::get_singleton()) {
		cdp->game_stopped(p_session);
	}
}

void HtmlUIEditorDebugger::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	HtmlUIDebuggerTab *tab = memnew(HtmlUIDebuggerTab);
	tab->set_session(session);
	session->connect("started", callable_mp(tab, &HtmlUIDebuggerTab::started));
	session->connect("stopped", callable_mp(tab, &HtmlUIDebuggerTab::stopped));
	session->connect("stopped", callable_mp(this, &HtmlUIEditorDebugger::_stopped).bind(p_session));
	session->add_session_tab(tab);
	tabs[p_session] = tab->get_instance_id();
}

HtmlUIDebuggerEditorPlugin::HtmlUIDebuggerEditorPlugin() {
	debugger.instantiate();
}

void HtmlUIDebuggerEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_debugger_plugin(debugger);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_debugger_plugin(debugger);
		} break;
	}
}
