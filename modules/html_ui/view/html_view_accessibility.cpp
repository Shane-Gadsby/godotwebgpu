/**************************************************************************/
/*  html_view_accessibility.cpp                                           */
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

#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/gui/color_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/material.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

// HtmlView's accessibility: the AccessKit tree through the AccessibilityServer, the preference media queries (reduced
// motion, contrast, forced colours, colour scheme), the page-wide text scale and the colour vision filter. The tree itself
// is built in view/html_accessibility.cpp, the audit in view/html_accessibility_audit.cpp.

using namespace HtmlUI;

namespace {

namespace AS = AccessibilityServerEnums;

// Hands a tree to the AccessibilityServer.
class ServerSink : public A11ySink {
	HtmlView *view;

public:
	explicit ServerSink(HtmlView *p_view) :
			view(p_view) {}

	RID create(const RID &p_parent, const A11yNode &p_node, int p_position) override {
		AccessibilityServer *as = AccessibilityServer::get_singleton();
		ERR_FAIL_NULL_V(as, RID());
		return as->create_sub_element(p_parent, p_node.role, p_position);
	}

	void free(const RID &p_rid) override {
		AccessibilityServer *as = AccessibilityServer::get_singleton();
		if (as && p_rid.is_valid()) {
			as->free_element(p_rid);
		}
	}

	RID speak(const RID &p_parent, const String &p_text, bool p_assertive) override {
		AccessibilityServer *as = AccessibilityServer::get_singleton();
		ERR_FAIL_NULL_V(as, RID());
		const RID r = as->create_sub_element(p_parent, AS::ROLE_STATIC_TEXT);
		if (r.is_valid()) {
			// Static text is its value (a Label's name comes from it), so the value, not the name, is what is heard.
			as->update_set_value(r, p_text);
			as->update_set_live(r, p_assertive ? AS::LIVE_ASSERTIVE : AS::LIVE_POLITE);
		}
		return r;
	}

	RID create_text_line(const RID &p_field, const RID &p_shaped, float p_min_height, bool p_last) override {
		AccessibilityServer *as = AccessibilityServer::get_singleton();
		ERR_FAIL_NULL_V(as, RID());
		return as->create_sub_text_edit_elements(p_field, p_shaped, p_min_height, -1, p_last);
	}

	void push_text(const RID &p_field, const Vector<RID> &p_lines, const Vector<Point2> &p_origins, int p_start_line, int p_start_char, int p_end_line, int p_end_char) override {
		AccessibilityServer *as = AccessibilityServer::get_singleton();
		ERR_FAIL_NULL(as);
		for (int i = 0; i < p_lines.size() && i < p_origins.size(); i++) {
			Transform2D xform;
			xform.set_origin(p_origins[i]);
			as->update_set_transform(p_lines[i], xform);
		}
		if (p_start_line >= 0 && p_end_line >= 0 && p_start_line < p_lines.size() && p_end_line < p_lines.size()) {
			as->update_set_text_selection(p_field, p_lines[p_start_line], p_start_char, p_lines[p_end_line], p_end_char);
		}
	}

	void push(const RID &p_rid, const A11yNode &n, const Accessibility &p_owner) override {
		AccessibilityServer *as = AccessibilityServer::get_singleton();
		ERR_FAIL_NULL(as);
		const bool is_root = n.aria_role == SNAME("document");
		as->update_set_role(p_rid, n.role);
		if (n.role == AS::ROLE_STATIC_TEXT) {
			as->update_set_value(p_rid, n.name); // static text is its value, as a Label control's is
		} else if (!is_root || !n.name.is_empty()) {
			if (!is_root || view->get_accessibility_name().is_empty()) {
				as->update_set_name(p_rid, n.name);
			}
		}
		if (!n.description.is_empty()) {
			as->update_set_description(p_rid, n.description);
		}
		if (!n.value.is_empty()) {
			as->update_set_value(p_rid, n.value);
		}
		if (!n.placeholder.is_empty()) {
			as->update_set_placeholder(p_rid, n.placeholder);
		}
		if (!n.tooltip.is_empty()) {
			as->update_set_tooltip(p_rid, n.tooltip);
		}
		if (!n.shortcut.is_empty()) {
			as->update_set_shortcut(p_rid, n.shortcut);
		}
		if (!n.language.is_empty()) {
			as->update_set_language(p_rid, n.language);
		}
		if (!n.url.is_empty()) {
			as->update_set_url(p_rid, n.url);
		}
		if (!n.role_description.is_empty()) {
			as->update_set_braille_role_description(p_rid, n.role_description);
		}
		if (n.level > 0) {
			as->update_set_list_item_level(p_rid, n.level);
		}
		if (n.checked >= 0) {
			as->update_set_checked(p_rid, n.checked == 1);
			as->update_set_flag(p_rid, AS::FLAG_CHECKED_MIXED, n.checked == 2);
		}
		if (n.expanded >= 0) {
			as->update_set_list_item_expanded(p_rid, n.expanded == 1);
		}
		if (n.selected >= 0) {
			as->update_set_list_item_selected(p_rid, n.selected == 1);
		}
		if (n.popup >= 0) {
			as->update_set_popup_type(p_rid, (AS::AccessibilityPopupType)n.popup);
		}
		if (n.current >= 0) {
			as->update_set_current(p_rid, (AS::AccessibilityCurrent)(n.current + 1));
		}
		if (n.orientation >= 0) {
			as->update_set_list_orientation(p_rid, n.orientation == 1);
		}
		as->update_set_flag(p_rid, AS::FLAG_MULTISELECTABLE, n.multiselectable);
		as->update_set_flag(p_rid, AS::FLAG_REQUIRED, n.required);
		as->update_set_flag(p_rid, AS::FLAG_BUSY, n.busy);
		as->update_set_flag(p_rid, AS::FLAG_MODAL, n.modal);
		as->update_set_flag(p_rid, AS::FLAG_READONLY, n.readonly);
		as->update_set_flag(p_rid, AS::FLAG_DISABLED, n.disabled);
		as->update_set_flag(p_rid, AS::FLAG_INVALID, n.invalid);
		as->update_set_flag(p_rid, AS::FLAG_CLIPS_CHILDREN, n.clips_children);
		as->update_set_live(p_rid, n.live == 2 ? AS::LIVE_ASSERTIVE : (n.live == 1 ? AS::LIVE_POLITE : AS::LIVE_OFF));
		if (n.has_range) {
			if (Math::is_finite(n.range_min) && Math::is_finite(n.range_max)) {
				as->update_set_num_range(p_rid, n.range_min, n.range_max);
			}
			if (n.range_has_value) {
				as->update_set_num_value(p_rid, n.range_value);
			}
			if (n.range_step > 0.0) {
				as->update_set_num_step(p_rid, n.range_step);
			}
		}
		if (n.list_count >= 0) {
			as->update_set_list_item_count(p_rid, n.list_count);
		}
		if (n.list_index >= 0) {
			as->update_set_list_item_index(p_rid, n.list_index);
		}
		if (n.table_rows >= 0) {
			as->update_set_table_row_count(p_rid, n.table_rows);
			as->update_set_table_column_count(p_rid, n.table_columns);
		}
		if (n.row_index >= 0 && n.column_index < 0) {
			as->update_set_table_row_index(p_rid, n.row_index - 1);
		}
		if (n.column_index >= 0) {
			as->update_set_table_cell_position(p_rid, n.row_index - 1, n.column_index - 1);
			as->update_set_table_cell_span(p_rid, n.row_span, n.column_span);
		}
		if (!is_root) {
			as->update_set_bounds(p_rid, n.bounds);
		}
		for (int a = 0; a < 32; a++) {
			if (n.actions & (1u << (uint32_t)a)) {
				as->update_add_action(p_rid, (AS::AccessibilityAction)a, callable_mp(view, &HtmlView::_accessibility_action).bind((int64_t)n.node, (int64_t)n.generation, a));
			}
		}
		for (NodeId id : n.labelled_by) {
			const RID r = p_owner.rid_of(id);
			if (r.is_valid() && r != p_rid) {
				as->update_add_related_labeled_by(p_rid, r);
			}
		}
		for (NodeId id : n.described_by) {
			const RID r = p_owner.rid_of(id);
			if (r.is_valid() && r != p_rid) {
				as->update_add_related_described_by(p_rid, r);
			}
		}
		for (NodeId id : n.controls) {
			const RID r = p_owner.rid_of(id);
			if (r.is_valid() && r != p_rid) {
				as->update_add_related_controls(p_rid, r);
			}
		}
		for (NodeId id : n.flow_to) {
			const RID r = p_owner.rid_of(id);
			if (r.is_valid() && r != p_rid) {
				as->update_add_related_flow_to(p_rid, r);
			}
		}
		if (n.error_message != INVALID_NODE) {
			const RID r = p_owner.rid_of(n.error_message);
			if (r.is_valid()) {
				as->update_set_error_message(p_rid, r);
			}
		}
		if (n.active_descendant != INVALID_NODE) {
			const RID r = p_owner.rid_of(n.active_descendant);
			if (r.is_valid()) {
				as->update_set_active_descendant(p_rid, r);
			}
		}
	}
};

// Machado, Oliveira and Fernandes (2009), severity 1.0, on linear RGB; rows.
const float SIM_PROTAN[9] = { 0.152286f, 1.052583f, -0.204868f, 0.114503f, 0.786281f, 0.099216f, -0.003882f, -0.048116f, 1.051998f };
const float SIM_DEUTAN[9] = { 0.367322f, 0.860646f, -0.227968f, 0.280085f, 0.672501f, 0.047413f, -0.011820f, 0.042940f, 0.968881f };
const float SIM_TRITAN[9] = { 1.255528f, -0.076749f, -0.178779f, -0.078411f, 0.930809f, 0.147602f, 0.004733f, 0.691367f, 0.303900f };
const float SIM_ACHROMA[9] = { 0.2126f, 0.7152f, 0.0722f, 0.2126f, 0.7152f, 0.0722f, 0.2126f, 0.7152f, 0.0722f };

const char *COLOR_VISION_SHADER = R"(
shader_type canvas_item;
uniform mat3 sim = mat3(1.0);
uniform mat3 shift = mat3(0.0);
uniform float correct = 0.0;
uniform sampler2D screen_tex : hint_screen_texture, filter_nearest;
vec3 to_lin(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
vec3 to_srgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c)); }
void fragment() {
	vec4 col = textureLod(screen_tex, SCREEN_UV, 0.0);
	vec3 lin = to_lin(col.rgb);
	vec3 s = sim * lin;
	vec3 o = s;
	if (correct > 0.5) {
		o = lin + shift * (lin - s);
	}
	COLOR = vec4(to_srgb(clamp(o, 0.0, 1.0)), 1.0);
}
)";

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Preferences

void HtmlView::_refresh_accessibility_settings() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps) {
		return;
	}
	auto get_int = [&](const char *p_name) { return ps->has_setting(p_name) ? (int)ps->get_setting(p_name) : 0; };
	project_a11y.color_scheme = get_int("html_ui/accessibility/color_scheme");
	project_a11y.reduced_motion = get_int("html_ui/accessibility/reduced_motion");
	project_a11y.reduced_sound = get_int("html_ui/accessibility/reduced_sound");
	project_a11y.contrast = get_int("html_ui/accessibility/contrast");
	project_a11y.forced_colors = get_int("html_ui/accessibility/forced_colors");
	project_a11y.text_scale = ps->has_setting("html_ui/accessibility/text_scale") ? (float)(double)ps->get_setting("html_ui/accessibility/text_scale") : 1.0f;
	project_a11y.min_font_size = ps->has_setting("html_ui/accessibility/min_font_size") ? (float)(double)ps->get_setting("html_ui/accessibility/min_font_size") : 0.0f;
	project_a11y.color_vision = get_int("html_ui/accessibility/color_vision");
	project_a11y.color_vision_correction = ps->has_setting("html_ui/accessibility/color_vision_correction") && (bool)ps->get_setting("html_ui/accessibility/color_vision_correction");
	queue_update();
	_update_color_vision();
}

void HtmlView::_apply_accessibility_environment(MediaEnvironment &r_env, const String &p_theme_variant) const {
	// Colour scheme: the view's own choice, else the project's, else the operating system's (already in r_env).
	// The theme variant the project is in (ThemeDB.theme_variant) comes between the view's choice and the project setting: `dark`
	// and `light` say the colour scheme, `high-contrast` and `low-contrast` the contrast.
	ThemeDB::ThemeVariantInfo variant;
	if (!p_theme_variant.is_empty()) {
		variant = ThemeDB::parse_theme_variant(p_theme_variant);
	}
	if (!variant.name.is_empty() && variant.color_scheme < 0) {
		variant.color_scheme = 0; // a variant that says no colour scheme is light, as for the Controls
	}
	int scheme = color_scheme != COLOR_SCHEME_AUTO ? color_scheme : COLOR_SCHEME_AUTO;
	if (scheme == COLOR_SCHEME_AUTO && variant.color_scheme >= 0) {
		scheme = variant.color_scheme == 1 ? COLOR_SCHEME_DARK : COLOR_SCHEME_LIGHT;
	}
	if (scheme == COLOR_SCHEME_AUTO) {
		scheme = project_a11y.color_scheme;
	}
	if (scheme == COLOR_SCHEME_LIGHT) {
		r_env.prefers_dark = false;
	} else if (scheme == COLOR_SCHEME_DARK) {
		r_env.prefers_dark = true;
	}
	const int motion = reduced_motion != MOTION_AUTO ? reduced_motion : project_a11y.reduced_motion;
	if (motion == MOTION_NO_PREFERENCE) {
		r_env.prefers_reduced_motion = false;
	} else if (motion == MOTION_REDUCE) {
		r_env.prefers_reduced_motion = true;
	}
	int contrast_pref = contrast;
	if (contrast_pref == CONTRAST_AUTO && variant.contrast >= 0) {
		contrast_pref = variant.contrast == 1 ? CONTRAST_MORE : (variant.contrast == 2 ? CONTRAST_LESS : CONTRAST_NO_PREFERENCE);
	}
	if (contrast_pref == CONTRAST_AUTO) {
		contrast_pref = project_a11y.contrast;
	}
	if (contrast_pref == CONTRAST_AUTO && r_env.prefers_contrast == 1) {
		contrast_pref = CONTRAST_MORE; // (the display's answer, polled once a second by _make_environment())
	}
	r_env.prefers_contrast = contrast_pref == CONTRAST_MORE ? 1 : (contrast_pref == CONTRAST_LESS ? 2 : 0);
	// (r_env.prefers_reduced_transparency holds the display's answer already)
	const int forced = forced_colors != FORCED_COLORS_AUTO ? forced_colors : project_a11y.forced_colors;
	r_env.forced_colors = forced == FORCED_COLORS_ACTIVE;
	if (r_env.forced_colors) {
		r_env.prefers_contrast = 3; // custom: the palette is not the author's
	}
	r_env.prefers_reduced_sound = is_sound_reduced();
	r_env.text_scale = CLAMP(text_scale * project_a11y.text_scale * (ThemeDB::get_singleton() ? ThemeDB::get_singleton()->get_root_font_scale() : 1.0f), 0.25f, 4.0f);
	r_env.min_font_size = MAX(min_font_size, project_a11y.min_font_size);
}

#define A11Y_SETTER(m_name, m_type, m_var) \
	void HtmlView::set_##m_name(m_type p_value) { \
		if (m_var == p_value) { \
			return; \
		} \
		m_var = p_value; \
		queue_update(); \
	}

A11Y_SETTER(color_scheme, ColorScheme, color_scheme)
A11Y_SETTER(reduced_motion, MotionPreference, reduced_motion)
A11Y_SETTER(contrast, ContrastPreference, contrast)
A11Y_SETTER(forced_colors, ForcedColors, forced_colors)

void HtmlView::set_text_scale(float p_scale) {
	p_scale = CLAMP(p_scale, 0.25f, 4.0f);
	if (text_scale != p_scale) {
		text_scale = p_scale;
		queue_update();
	}
}

void HtmlView::set_min_font_size(float p_size) {
	p_size = MAX(0.0f, p_size);
	if (min_font_size != p_size) {
		min_font_size = p_size;
		queue_update();
	}
}

void HtmlView::set_color_vision(ColorVision p_mode) {
	if (color_vision != p_mode) {
		color_vision = p_mode;
		_update_color_vision();
	}
}

void HtmlView::get_color_vision_shader_codes(Vector<Pair<String, String>> &r_codes) {
	r_codes.push_back(Pair<String, String>("html_ui_color_vision", COLOR_VISION_SHADER));
}

void HtmlView::set_color_vision_correction(bool p_correct) {
	if (color_vision_correction != p_correct) {
		color_vision_correction = p_correct;
		_update_color_vision();
	}
}

// The filter is a ColorRect over the whole view (an internal child that ignores the mouse and is drawn after the page and the
// slot controls) whose shader reads what has been drawn under it from the screen texture. Godot copies that region of the
// back buffer once a frame for it, and the shader then runs once per pixel of the view (one fetch and a 3x3 multiply): a
// full-view copy and a full-view pass while it is on. With the filter off the rect is freed and nothing of this is paid.
void HtmlView::_update_color_vision() {
	const int mode = color_vision != COLOR_VISION_NONE ? color_vision : project_a11y.color_vision;
	const bool correct = color_vision != COLOR_VISION_NONE ? color_vision_correction : project_a11y.color_vision_correction;
	if (mode == COLOR_VISION_NONE) {
		if (color_vision_rect) {
			remove_child(color_vision_rect);
			memdelete(color_vision_rect);
			color_vision_rect = nullptr;
			color_vision_material.unref();
		}
		return;
	}
	if (color_vision_material.is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(COLOR_VISION_SHADER);
		color_vision_material.instantiate();
		color_vision_material->set_shader(shader);
	}
	if (!color_vision_rect) {
		color_vision_rect = memnew(ColorRect);
		color_vision_rect->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		color_vision_rect->set_focus_mode(Control::FOCUS_NONE);
		color_vision_rect->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		color_vision_rect->set_color(Color(1, 1, 1, 1));
		color_vision_rect->set_material(color_vision_material);
		add_child(color_vision_rect, false, Node::INTERNAL_MODE_BACK);
	}
	const float *m = SIM_DEUTAN;
	Basis shift;
	switch (mode) {
		case COLOR_VISION_PROTANOPIA:
			m = SIM_PROTAN;
			break;
		case COLOR_VISION_TRITANOPIA:
			m = SIM_TRITAN;
			break;
		case COLOR_VISION_ACHROMATOPSIA:
			m = SIM_ACHROMA;
			break;
		default:
			break;
	}
	if (mode == COLOR_VISION_PROTANOPIA || mode == COLOR_VISION_DEUTERANOPIA) {
		// Move what the eye cannot tell apart (the red-green error) into the blue and green channels.
		shift = Basis(0, 0, 0, 0.7f, 1, 0, 0.7f, 0, 1);
	} else if (mode == COLOR_VISION_TRITANOPIA) {
		shift = Basis(1, 0, 0.7f, 0, 1, 0.7f, 0, 0, 0);
	} else {
		shift = Basis(0, 0, 0, 0, 0, 0, 0, 0, 0);
	}
	color_vision_material->set_shader_parameter("sim", Basis(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]));
	color_vision_material->set_shader_parameter("shift", shift);
	color_vision_material->set_shader_parameter("correct", correct ? 1.0f : 0.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// The tree

void HtmlView::_a11y_frame() {
	if (!is_inside_tree() || !get_tree()->is_accessibility_enabled() || !is_visible_in_tree()) {
		return;
	}
	HtmlUI::Accessibility &a11y = a11y_made();
	{
		ServerSink sink(this);
		a11y.release_speech(sink);
	}
	const bool focus_moved = a11y.focus_changed();
	if (!a11y.is_stale()) {
		if (a11y.has_speech()) {
			queue_accessibility_update();
		}
		return;
	}
	// A busy page (an animation moving every box) is described ten times a second; a focus change at once.
	if (!focus_moved && OS::get_singleton()->get_ticks_msec() - a11y.last_build_time() < 100) {
		return;
	}
	ServerSink sink(this);
	int changes = a11y.sync_structure(sink, get_accessibility_element());
	changes += a11y.sync_text(sink);
	for (const A11yAnnouncement &a : a11y.take_announcements()) {
		emit_signal(SNAME("accessibility_announced"), a.text, a.assertive);
	}
	if (changes > 0 || a11y.has_pending() || a11y.has_speech() || focus_moved) {
		queue_accessibility_update();
	}
}

void HtmlView::_a11y_notification_update() {
	RID ae = get_accessibility_element();
	ERR_FAIL_COND(ae.is_null());
	HtmlUI::Accessibility &a11y = a11y_made();
	ServerSink sink(this);
	const A11yTree &t = a11y.peek_tree();
	if (!t.nodes.is_empty()) {
		sink.push(ae, t.nodes[0], a11y);
	}
	a11y.push_pending(sink);
	a11y.push_speech(sink, ae);
}

void HtmlView::_accessibility_action(const Variant &p_data, int64_t p_node, int64_t p_generation, int p_action) {
	a11y_made().perform_action((NodeId)p_node, (uint32_t)p_generation, p_action, p_data);
	update_now();
}

RID HtmlView::get_focused_accessibility_element() const {
	const RID r = a11y_box.is_made() ? a11y_box->focus_rid() : RID();
	return r.is_valid() ? r : Control::get_focused_accessibility_element();
}

Dictionary HtmlView::get_accessibility_tree() {
	return a11y_made().get_tree(true).to_dictionary();
}

String HtmlView::get_accessibility_tree_text() {
	return a11y_made().get_tree(true).to_text();
}

Array HtmlView::audit_accessibility() {
	return a11y_made().audit();
}

void HtmlView::announce(const String &p_text, bool p_assertive) {
	if (p_text.strip_edges().is_empty()) {
		return;
	}
	emit_signal(SNAME("accessibility_announced"), p_text, p_assertive);
	if (is_inside_tree() && get_tree()->is_accessibility_enabled()) {
		// A live element of the view's own, made for this text and freed once it was heard: the window's single announcement element
		// says nothing when the same text comes twice and, being a Label, was given a name the AT-SPI adapter does not read (task 218).
		a11y_made().queue_speech(p_text, p_assertive);
		queue_accessibility_update();
	}
}

void HtmlView::_bind_accessibility_methods() {
	ClassDB::bind_method(D_METHOD("set_theme_variant", "variant"), &HtmlView::set_theme_variant);
	ClassDB::bind_method(D_METHOD("get_theme_variant"), &HtmlView::get_theme_variant);
	ClassDB::bind_method(D_METHOD("get_theme_variants"), &HtmlView::get_theme_variants);
	ClassDB::bind_method(D_METHOD("set_color_scheme", "scheme"), &HtmlView::set_color_scheme);
	ClassDB::bind_method(D_METHOD("get_color_scheme"), &HtmlView::get_color_scheme);
	ClassDB::bind_method(D_METHOD("set_reduced_motion", "preference"), &HtmlView::set_reduced_motion);
	ClassDB::bind_method(D_METHOD("get_reduced_motion"), &HtmlView::get_reduced_motion);
	ClassDB::bind_method(D_METHOD("set_contrast", "preference"), &HtmlView::set_contrast);
	ClassDB::bind_method(D_METHOD("get_contrast"), &HtmlView::get_contrast);
	ClassDB::bind_method(D_METHOD("set_forced_colors", "mode"), &HtmlView::set_forced_colors);
	ClassDB::bind_method(D_METHOD("get_forced_colors"), &HtmlView::get_forced_colors);
	ClassDB::bind_method(D_METHOD("set_text_scale", "scale"), &HtmlView::set_text_scale);
	ClassDB::bind_method(D_METHOD("get_text_scale"), &HtmlView::get_text_scale);
	ClassDB::bind_method(D_METHOD("set_min_font_size", "size"), &HtmlView::set_min_font_size);
	ClassDB::bind_method(D_METHOD("get_min_font_size"), &HtmlView::get_min_font_size);
	ClassDB::bind_method(D_METHOD("set_color_vision", "mode"), &HtmlView::set_color_vision);
	ClassDB::bind_method(D_METHOD("get_color_vision"), &HtmlView::get_color_vision);
	ClassDB::bind_method(D_METHOD("set_color_vision_correction", "correct"), &HtmlView::set_color_vision_correction);
	ClassDB::bind_method(D_METHOD("is_color_vision_correction"), &HtmlView::get_color_vision_correction);
	ClassDB::bind_method(D_METHOD("audit_accessibility"), &HtmlView::_audit_accessibility_typed);
	ClassDB::bind_method(D_METHOD("get_accessibility_tree"), &HtmlView::get_accessibility_tree);
	ClassDB::bind_method(D_METHOD("get_accessibility_tree_text"), &HtmlView::get_accessibility_tree_text);
	ClassDB::bind_method(D_METHOD("announce", "text", "assertive"), &HtmlView::announce, DEFVAL(false));

	ADD_GROUP("Accessibility", "");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "theme_variant"), "set_theme_variant", "get_theme_variant");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "color_scheme", PROPERTY_HINT_ENUM, "Auto,Light,Dark"), "set_color_scheme", "get_color_scheme");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "reduced_motion", PROPERTY_HINT_ENUM, "Auto,No Preference,Reduce"), "set_reduced_motion", "get_reduced_motion");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "contrast", PROPERTY_HINT_ENUM, "Auto,No Preference,More,Less"), "set_contrast", "get_contrast");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "forced_colors", PROPERTY_HINT_ENUM, "Auto,Off,Active"), "set_forced_colors", "get_forced_colors");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "text_scale", PROPERTY_HINT_RANGE, "0.25,4,0.05"), "set_text_scale", "get_text_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_font_size", PROPERTY_HINT_RANGE, "0,64,0.5,suffix:px"), "set_min_font_size", "get_min_font_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "color_vision", PROPERTY_HINT_ENUM, "None,Protanopia,Deuteranopia,Tritanopia,Achromatopsia"), "set_color_vision", "get_color_vision");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "color_vision_correction"), "set_color_vision_correction", "is_color_vision_correction");

	ADD_SIGNAL(MethodInfo("accessibility_announced", PropertyInfo(Variant::STRING, "text"), PropertyInfo(Variant::BOOL, "assertive")));

	BIND_ENUM_CONSTANT(COLOR_SCHEME_AUTO);
	BIND_ENUM_CONSTANT(COLOR_SCHEME_LIGHT);
	BIND_ENUM_CONSTANT(COLOR_SCHEME_DARK);
	BIND_ENUM_CONSTANT(MOTION_AUTO);
	BIND_ENUM_CONSTANT(MOTION_NO_PREFERENCE);
	BIND_ENUM_CONSTANT(MOTION_REDUCE);
	BIND_ENUM_CONSTANT(CONTRAST_AUTO);
	BIND_ENUM_CONSTANT(CONTRAST_NO_PREFERENCE);
	BIND_ENUM_CONSTANT(CONTRAST_MORE);
	BIND_ENUM_CONSTANT(CONTRAST_LESS);
	BIND_ENUM_CONSTANT(FORCED_COLORS_AUTO);
	BIND_ENUM_CONSTANT(FORCED_COLORS_NONE);
	BIND_ENUM_CONSTANT(FORCED_COLORS_ACTIVE);
	BIND_ENUM_CONSTANT(COLOR_VISION_NONE);
	BIND_ENUM_CONSTANT(COLOR_VISION_PROTANOPIA);
	BIND_ENUM_CONSTANT(COLOR_VISION_DEUTERANOPIA);
	BIND_ENUM_CONSTANT(COLOR_VISION_TRITANOPIA);
	BIND_ENUM_CONSTANT(COLOR_VISION_ACHROMATOPSIA);
}
