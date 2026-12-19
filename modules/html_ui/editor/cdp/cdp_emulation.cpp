/**************************************************************************/
/*  cdp_emulation.cpp                                                     */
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

#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_session.h"

#include "core/math/math_funcs.h"

namespace HtmlUI {

// The Emulation domain: what DevTools' device toolbar and Rendering tab ask the page to pretend. It changes the preview only, as the
// preview's own settings (its size, and the preferences of its HtmlView); a client's emulation is kept by the page (CdpPage::set_emulation)
// and put back when the client clears it, leaves, or the page changes. Everything the preview cannot do is refused with an error and
// changes nothing, never accepted and ignored: a device pixel ratio is the one partial case (it is read by `resolution` media queries,
// image-set() and SVG, and the preview is not drawn bigger), and so is `mobile`, which has no meaning here and is accepted as false only.
//
// Not built: Page.startScreencast (a picture of the page). A frontend attached to a remote target has no responsive device toolbar: its
// toolbar button only toggles that picture's pane, which stays blank, and Ctrl+Shift+M does nothing. The Layout pane and the Rendering tab
// work without it; device sizes come from any client that sends setDeviceMetricsOverride.

// The preview's own size range (its toolbar's boxes).
static const int MIN_SIZE = 64;
static const int MAX_SIZE = 8192;

static bool _finite_number(const Dictionary &p_params, const char *p_key, double &r_value, CdpResponse &r_response) {
	double v = 0;
	if (!cdp_get_number(p_params, p_key, v) || !Math::is_finite(v)) {
		r_response.fail_params(String(p_key) + " must be a finite number");
		return false;
	}
	r_value = v;
	return true;
}

static void _set_device_metrics_override(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	double width, height, ratio;
	if (!_finite_number(p_params, "width", width, r_response) || !_finite_number(p_params, "height", height, r_response) || !_finite_number(p_params, "deviceScaleFactor", ratio, r_response)) {
		return;
	}
	const Variant *mobile = p_params.getptr("mobile");
	if (!mobile || mobile->get_type() != Variant::BOOL) {
		r_response.fail_params("mobile must be a boolean");
		return;
	}
	if (width != Math::floor(width) || height != Math::floor(height)) {
		r_response.fail_params("width and height must be whole numbers");
		return;
	}
	if (width < MIN_SIZE || width > MAX_SIZE || height < MIN_SIZE || height > MAX_SIZE) {
		r_response.fail_params(vformat("width and height must be from %d to %d: that is the size range of the preview", MIN_SIZE, MAX_SIZE));
		return;
	}
	if (ratio < 0 || ratio > 8 || (ratio > 0 && ratio < 0.25)) {
		r_response.fail_params("deviceScaleFactor must be 0 (the display's) or from 0.25 to 8");
		return;
	}
	if (bool(*mobile)) {
		r_response.fail(CDP_ERROR_SERVER, "mobile emulation is not supported: the preview has no mobile viewport or touch input");
		return;
	}
	const Variant *scale = p_params.getptr("scale");
	if (scale && (scale->get_type() != Variant::INT && scale->get_type() != Variant::FLOAT)) {
		r_response.fail_params("scale must be a number");
		return;
	}
	if (scale && !Math::is_equal_approx((double)*scale, 1.0)) {
		r_response.fail(CDP_ERROR_SERVER, "scale is not supported: the preview's zoom is its own");
		return;
	}
	CdpPage *page = p_session.get_page();
	CdpEmulation emulation = page->get_emulation(p_session.get_connection_id());
	emulation.metrics = true;
	emulation.width = (int)width;
	emulation.height = (int)height;
	emulation.pixel_ratio = (float)ratio;
	page->set_emulation(p_session.get_connection_id(), emulation);
}

static void _clear_device_metrics_override(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	CdpEmulation emulation = page->get_emulation(p_session.get_connection_id());
	emulation.metrics = false;
	emulation.width = 0;
	emulation.height = 0;
	emulation.pixel_ratio = 0;
	page->set_emulation(p_session.get_connection_id(), emulation);
}

// One media feature: the text the protocol uses, and what HtmlView calls it. A feature a client names with an empty value is not emulated.
struct MediaValue {
	const char *text;
	int value;
};
struct MediaFeature {
	const char *name;
	int CdpEmulation::*member;
	Vector<MediaValue> values;
};

static const MediaFeature *_media_features() {
	static const MediaFeature features[] = {
		{ "prefers-color-scheme", &CdpEmulation::color_scheme, { { "light", HtmlView::COLOR_SCHEME_LIGHT }, { "dark", HtmlView::COLOR_SCHEME_DARK } } },
		{ "prefers-reduced-motion", &CdpEmulation::reduced_motion, { { "no-preference", HtmlView::MOTION_NO_PREFERENCE }, { "reduce", HtmlView::MOTION_REDUCE } } },
		{ "prefers-contrast", &CdpEmulation::contrast, { { "no-preference", HtmlView::CONTRAST_NO_PREFERENCE }, { "more", HtmlView::CONTRAST_MORE }, { "less", HtmlView::CONTRAST_LESS } } },
		{ "forced-colors", &CdpEmulation::forced_colors, { { "none", HtmlView::FORCED_COLORS_NONE }, { "active", HtmlView::FORCED_COLORS_ACTIVE } } },
		{ nullptr, nullptr, {} },
	};
	return features;
}

// The features DevTools' Rendering tab sends with an empty value, which no preview setting stands behind: emulating one is refused.
static bool _is_unsupported_feature(const String &p_name) {
	return p_name == "prefers-reduced-data" || p_name == "prefers-reduced-transparency" || p_name == "color-gamut" || p_name == "prefers-reduced-motion-data";
}

static void _set_emulated_media(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *media = p_params.getptr("media");
	if (media) {
		if (media->get_type() != Variant::STRING) {
			r_response.fail_params("media must be a string");
			return;
		}
		const String text = *media;
		if (text != "" && text != "screen") {
			r_response.fail(CDP_ERROR_SERVER, vformat("media \"%s\" is not supported: the preview has no print layout", text.left(32)));
			return;
		}
	}
	const Variant *list = p_params.getptr("features");
	if (list && list->get_type() != Variant::ARRAY) {
		r_response.fail_params("features must be an array");
		return;
	}
	CdpEmulation emulation = p_session.get_page()->get_emulation(p_session.get_connection_id());
	// The list replaces what the client asked for before.
	emulation.color_scheme = -1;
	emulation.reduced_motion = -1;
	emulation.contrast = -1;
	emulation.forced_colors = -1;
	const Array features = list ? Array(*list) : Array();
	if (features.size() > 64) {
		r_response.fail_params("too many features");
		return;
	}
	for (int i = 0; i < features.size(); i++) {
		if (features[i].get_type() != Variant::DICTIONARY) {
			r_response.fail_params("features must be {name, value} objects");
			return;
		}
		const Dictionary f = features[i];
		const Variant *name = f.getptr("name");
		const Variant *value = f.getptr("value");
		if (!name || name->get_type() != Variant::STRING || !value || value->get_type() != Variant::STRING) {
			r_response.fail_params("a feature needs a string name and a string value");
			return;
		}
		const String feature = String(*name).to_lower();
		const String text = String(*value).to_lower();
		bool found = false;
		for (const MediaFeature *m = _media_features(); m->name; m++) {
			if (feature != m->name) {
				continue;
			}
			found = true;
			if (text.is_empty()) {
				emulation.*(m->member) = -1;
				break;
			}
			bool valid = false;
			for (const MediaValue &v : m->values) {
				if (text == v.text) {
					emulation.*(m->member) = v.value;
					valid = true;
				}
			}
			if (!valid) {
				r_response.fail(CDP_ERROR_SERVER, vformat("%s: \"%s\" is not a value the preview can emulate", m->name, text.left(32)));
				return;
			}
		}
		if (!found) {
			if (text.is_empty() && _is_unsupported_feature(feature)) {
				continue; // Not emulated, which is what the preview does for it.
			}
			r_response.fail(CDP_ERROR_SERVER, vformat("%s: the preview cannot emulate this media feature", feature.left(40)));
			return;
		}
	}
	p_session.get_page()->set_emulation(p_session.get_connection_id(), emulation);
}

static void _set_emulated_vision_deficiency(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *type = p_params.getptr("type");
	if (!type || type->get_type() != Variant::STRING) {
		r_response.fail_params("type must be a string");
		return;
	}
	const String text = *type;
	int mode = -1;
	if (text == "none") {
		mode = -1;
	} else if (text == "protanopia") {
		mode = HtmlView::COLOR_VISION_PROTANOPIA;
	} else if (text == "deuteranopia") {
		mode = HtmlView::COLOR_VISION_DEUTERANOPIA;
	} else if (text == "tritanopia") {
		mode = HtmlView::COLOR_VISION_TRITANOPIA;
	} else if (text == "blurredVision" || text == "reducedContrast" || text == "achromatopsia") {
		r_response.fail(CDP_ERROR_SERVER, vformat("%s is not supported: the preview simulates protanopia, deuteranopia and tritanopia", text));
		return;
	} else {
		r_response.fail_params("type is not a vision deficiency");
		return;
	}
	CdpPage *page = p_session.get_page();
	CdpEmulation emulation = page->get_emulation(p_session.get_connection_id());
	emulation.color_vision = mode;
	page->set_emulation(p_session.get_connection_id(), emulation);
}

// Switches the preview has no notion of: turning them off is nothing to do, turning them on is refused.
template <const char *MESSAGE>
static void _only_off(CdpSession &, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *enabled = p_params.getptr("enabled");
	if (!enabled || enabled->get_type() != Variant::BOOL) {
		r_response.fail_params("enabled must be a boolean");
		return;
	}
	if (bool(*enabled)) {
		r_response.fail(CDP_ERROR_SERVER, MESSAGE);
	}
}

static const char TOUCH_MESSAGE[] = "touch emulation is not supported: the preview takes the editor's mouse";
static const char FOCUS_MESSAGE[] = "focus emulation is not supported: the preview has no page focus of its own";

static void _auto_dark_mode_override(CdpSession &, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *enabled = p_params.getptr("enabled");
	if (enabled && enabled->get_type() == Variant::BOOL && bool(*enabled)) {
		r_response.fail(CDP_ERROR_SERVER, "auto dark mode is not supported: emulate prefers-color-scheme instead");
	} else if (enabled && enabled->get_type() != Variant::BOOL) {
		r_response.fail_params("enabled must be a boolean");
	}
}

static void _can_emulate(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.result["result"] = true;
}

void cdp_register_emulation(CdpMethodTable &r_methods) {
	r_methods["Emulation.canEmulate"] = _can_emulate;
	r_methods["Emulation.setDeviceMetricsOverride"] = _set_device_metrics_override;
	r_methods["Emulation.clearDeviceMetricsOverride"] = _clear_device_metrics_override;
	r_methods["Emulation.setEmulatedMedia"] = _set_emulated_media;
	r_methods["Emulation.setEmulatedVisionDeficiency"] = _set_emulated_vision_deficiency;
	r_methods["Emulation.setTouchEmulationEnabled"] = _only_off<TOUCH_MESSAGE>;
	r_methods["Emulation.setEmitTouchEventsForMouse"] = _only_off<TOUCH_MESSAGE>;
	r_methods["Emulation.setFocusEmulationEnabled"] = _only_off<FOCUS_MESSAGE>;
	r_methods["Emulation.setAutoDarkModeOverride"] = _auto_dark_mode_override;
}

} // namespace HtmlUI
