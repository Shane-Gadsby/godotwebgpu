/**************************************************************************/
/*  html_view_env.cpp                                                     */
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

// HtmlView: the variables env() reads (CSS Environment Variables 1): safe area, title bar area, on-screen keyboard.

#include "../style/css_values.h"
#include "html_system_env.h"
#include "html_view.h"

#include "core/os/os.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

using namespace HtmlUI;

static String px_text(float p_value) {
	return css_format_number(Math::round(p_value * 100.0f) / 100.0f) + "px";
}

void HtmlView::set_env_variable(const String &p_name, const String &p_value) {
	const StringName key = StringName(p_name.strip_edges().to_lower());
	if (p_value.strip_edges().is_empty()) {
		if (rare.is_made()) {
			rare->env_overrides.erase(key);
		}
	} else {
		rare.make().env_overrides[key] = p_value.strip_edges();
	}
	env_overrides_serial++;
	queue_update();
}

String HtmlView::get_env_variable(const String &p_name) const {
	const String *v = rare.is_made() ? rare->env_overrides.getptr(StringName(p_name.strip_edges().to_lower())) : nullptr;
	return v ? *v : String();
}

void HtmlView::_fill_env_vars(MediaEnvironment &r_env, Window *p_window, const Transform2D &p_to_screen) const {
	// Where the view is on the screen, in device pixels, and how many device pixels a CSS px is.
	// The size the page is styled for (_layout_size()): the one it is given while set_size() asks for its minimum size, not the old one.
	const Size2 view_size = _layout_size();
	float scale = 1.0f;
	Rect2 on_screen(Vector2(), view_size);
	DisplayServer *ds = DisplayServer::get_singleton();
	Window *win = p_window;
	bool embedded = false;
	if (ds && win) {
		const Vector2 on_screen_scale = p_to_screen.get_scale();
		scale = MAX(0.01f, on_screen_scale.x);
		on_screen = Rect2(p_to_screen.get_origin(), view_size * on_screen_scale);
		embedded = win->is_embedded();
		if (!embedded) {
			on_screen.position += Vector2(win->get_position());
		}
	}
	const int keyboard = ds && ds->has_feature(DisplayServerEnums::FEATURE_VIRTUAL_KEYBOARD) ? ds->virtual_keyboard_get_height() : 0;
	// What the variables are made of did not change, and the display's own answers (the screen, its safe area, the title bar) did not
	// either (SystemEnvironment keeps them for every view): the map of the last update is the same one.
	EnvVarsCache &cache = env_vars_cache;
	if (cache.valid && cache.system_serial == SystemEnvironment::get_serial() && cache.overrides_serial == env_overrides_serial && cache.on_screen == on_screen && cache.size == view_size && cache.scale == scale && cache.embedded == embedded && cache.keyboard == keyboard) {
		r_env.env_vars_serial = cache.serial; // _update() fills in the map when it keeps this environment: most frames only compare it
		return;
	}
	const SystemEnvironment::WindowEnv &sys = SystemEnvironment::get_window(win);
	Vector2 insets[2]; // (left, top) and (right, bottom), in CSS px
	if (ds && win) {
		const Rect2 &safe = sys.safe_area;
		const Rect2 &full = sys.screen_rect;
		if (safe.size.x > 0.0f && safe.size.y > 0.0f && full.size.x > 0.0f && !embedded) {
			insets[0].x = MAX(0.0f, safe.position.x - on_screen.position.x) / scale;
			insets[0].y = MAX(0.0f, safe.position.y - on_screen.position.y) / scale;
			insets[1].x = MAX(0.0f, (on_screen.position.x + on_screen.size.x) - (safe.position.x + safe.size.x)) / scale;
			insets[1].y = MAX(0.0f, (on_screen.position.y + on_screen.size.y) - (safe.position.y + safe.size.y)) / scale;
		}
	}
	HashMap<StringName, String> &v = r_env.env_vars;
	v[SNAME("safe-area-inset-left")] = px_text(insets[0].x);
	v[SNAME("safe-area-inset-top")] = px_text(insets[0].y);
	v[SNAME("safe-area-inset-right")] = px_text(insets[1].x);
	v[SNAME("safe-area-inset-bottom")] = px_text(insets[1].y);
	{
		const Vector3i title = ds ? sys.title_margins : Vector3i();
		if (title.z > 0) { // (left margin, right margin, height) of the window's title bar area
			const float w = view_size.x;
			v[SNAME("titlebar-area-x")] = px_text(title.x / scale);
			v[SNAME("titlebar-area-y")] = "0px";
			v[SNAME("titlebar-area-width")] = px_text(MAX(0.0f, w - (title.x + title.y) / scale));
			v[SNAME("titlebar-area-height")] = px_text(title.z / scale);
		}
		const float kb = keyboard > 0 ? keyboard / scale : 0.0f;
		v[SNAME("keyboard-inset-height")] = px_text(kb);
		v[SNAME("keyboard-inset-bottom")] = px_text(kb);
		v[SNAME("keyboard-inset-top")] = px_text(MAX(0.0f, view_size.y - kb));
		v[SNAME("keyboard-inset-left")] = "0px";
		v[SNAME("keyboard-inset-right")] = "0px";
		v[SNAME("keyboard-inset-width")] = px_text(view_size.x);
	}
	if (rare.is_made()) {
		for (const KeyValue<StringName, String> &kv : rare->env_overrides) {
			v[kv.key] = kv.value;
		}
	}
	cache.valid = true;
	cache.system_serial = SystemEnvironment::get_serial();
	cache.overrides_serial = env_overrides_serial;
	cache.on_screen = on_screen;
	cache.size = view_size;
	cache.scale = scale;
	cache.embedded = embedded;
	cache.keyboard = keyboard;
	cache.vars = v;
	cache.serial++;
	r_env.env_vars_serial = cache.serial;
}

// Device pixels per CSS px: what SVG is rasterised at. The larger of the display's scale and what the canvas transform (content
// scale, window stretch) adds, so a 2x screen and a 2x content scale do not multiply.
float HtmlView::_raster_scale(const Transform2D *p_to_screen) const {
	float scale = MAX(1.0f, system_scale); // what the last update read of the display's answers (SystemEnvironment)
	if (p_to_screen) {
		scale = MAX(scale, p_to_screen->get_scale().x);
	} else if (is_inside_tree()) {
		scale = MAX(scale, (get_viewport()->get_final_transform() * get_global_transform_with_canvas()).get_scale().x); // the window's stretch included
	}
	if (raster_scale_override > 0.0f) {
		scale = raster_scale_override;
	}
	return CLAMP(scale, 0.25f, 8.0f);
}

void HtmlView::set_raster_scale(float p_scale) {
	raster_scale_override = MAX(0.0f, p_scale);
	paint_forced = true;
	queue_update();
}
