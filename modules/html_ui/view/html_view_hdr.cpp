/**************************************************************************/
/*  html_view_hdr.cpp                                                     */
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
#include "core/object/class_db.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

// HDR UI brightness. On an HDR display the engine draws a HDR 2D viewport as linear half float where 1.0 is the window's
// reference white (what an SDR page's white is), and the display server knows that reference in nits. A page asks for its own
// white in nits (`paper_white`, or the project setting) and this scales the painter's root item by paper white over the
// reference. Anything that is not an HDR window answers exactly 1, so an SDR display, an SDR viewport and a view in a
// SubViewport that is not HDR (the in-world panel, whose brightness is the 3D material's, view/html_view_3d.cpp) draw as they
// always did, bit for bit.

namespace {
const double HDR_POLL_SECONDS = 0.25;
const float HDR_MAX_MULTIPLIER = 32.0f;
} //namespace

float HtmlView::compute_hdr_multiplier(float p_paper_white_nits, float p_reference_nits, bool p_hdr_output) {
	if (!p_hdr_output || !(p_reference_nits > 0.0f)) {
		return 1.0f;
	}
	float white = p_paper_white_nits;
	if (!(white > 0.0f) && ProjectSettings::get_singleton()) {
		white = GLOBAL_GET("html_ui/hdr/paper_white_nits");
	}
	if (!(white > 0.0f)) {
		return 1.0f;
	}
	return CLAMP(white / p_reference_nits, 0.0f, HDR_MAX_MULTIPLIER);
}

void HtmlView::_hdr_apply(float p_multiplier) {
	if (hdr_multiplier == p_multiplier) {
		return;
	}
	hdr_multiplier = p_multiplier;
	painter.set_brightness(p_multiplier);
	_hdr_scale_slots();
}

void HtmlView::_hdr_scale_slots() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	const bool scale = hdr_multiplier != 1.0f;
	HashSet<ObjectID> now;
	if (scale) {
		for (const ObjectID &id : slot_controls) {
			Control *c = ObjectDB::get_instance<Control>(id);
			if (!c) {
				continue;
			}
			now.insert(id);
			// A pure RGB scale: the alpha is the Control's own.
			const Color m = c->get_modulate();
			rs->canvas_item_set_modulate(c->get_canvas_item(), Color(m.r * hdr_multiplier, m.g * hdr_multiplier, m.b * hdr_multiplier, m.a));
		}
	}
	// A Control that left its slot, or the multiplier going back to 1: back to the modulate the script set.
	for (const ObjectID &id : hdr_scaled_slots) {
		if (!now.has(id)) {
			Control *c = ObjectDB::get_instance<Control>(id);
			if (c) {
				rs->canvas_item_set_modulate(c->get_canvas_item(), c->get_modulate());
			}
		}
	}
	hdr_scaled_slots = now;
}

void HtmlView::_hdr_frame(double p_delta) {
	hdr_poll_time += p_delta;
	if (hdr_poll_time < HDR_POLL_SECONDS) {
		return;
	}
	hdr_poll_time = 0.0;
	if (hdr_multiplier != 1.0f) {
		_hdr_scale_slots(); // picks up a modulate the script changed since
	}
	bool hdr_output = false;
	float reference = 0.0f;
	if (hdr_test.active) {
		hdr_output = hdr_test.enabled;
		reference = hdr_test.reference_nits;
	} else if (is_inside_tree()) {
		Viewport *vp = get_viewport();
		Window *own_window = get_window();
		DisplayServer *ds = DisplayServer::get_singleton();
		if (vp && vp->is_using_hdr_2d() && own_window && ds && ds->window_is_hdr_output_enabled(own_window->get_window_id())) {
			hdr_output = true;
			reference = ds->window_get_hdr_output_current_reference_luminance(own_window->get_window_id());
		}
	}
	_hdr_apply(compute_hdr_multiplier(paper_white, reference, hdr_output));
}

void HtmlView::set_paper_white(float p_nits) {
	p_nits = MAX(0.0f, p_nits);
	if (paper_white == p_nits) {
		return;
	}
	paper_white = p_nits;
	hdr_poll_time = 1e9;
	_hdr_frame(0.0);
}

void HtmlView::set_hdr_test_environment(bool p_active, bool p_enabled, float p_reference_nits) {
	hdr_test.active = p_active;
	_rouse();
	hdr_test.enabled = p_enabled;
	hdr_test.reference_nits = p_reference_nits;
	hdr_poll_time = 1e9;
	_hdr_frame(0.0);
}

void HtmlView::_bind_hdr_methods() {
	ClassDB::bind_method(D_METHOD("set_paper_white", "nits"), &HtmlView::set_paper_white);
	ClassDB::bind_method(D_METHOD("get_paper_white"), &HtmlView::get_paper_white);
	ClassDB::bind_method(D_METHOD("get_hdr_multiplier"), &HtmlView::get_hdr_multiplier);
	ClassDB::bind_static_method("HtmlView", D_METHOD("_compute_hdr_multiplier", "paper_white_nits", "reference_nits", "hdr_output"), &HtmlView::compute_hdr_multiplier);
	ADD_GROUP("HDR", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "paper_white", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:nits"), "set_paper_white", "get_paper_white");
	ADD_SIGNAL(MethodInfo("painted"));
}
