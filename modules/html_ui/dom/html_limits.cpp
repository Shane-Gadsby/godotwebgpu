/**************************************************************************/
/*  html_limits.cpp                                                       */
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

#include "html_limits.h"

#include "html_image_header.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"

namespace HtmlUI {

Limits Limits::from_project_settings() {
	Limits l;
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps) {
		l.allowed_roots.push_back("res://");
		l.allowed_roots.push_back("user://");
		return l;
	}
	auto geti = [&](const char *p_name, int32_t &r_value) {
		if (ps->has_setting(p_name)) {
			r_value = (int32_t)ps->get_setting(p_name);
		}
	};
	geti("html_ui/limits/max_dom_nodes", l.max_dom_nodes);
	geti("html_ui/limits/max_dom_depth", l.max_dom_depth);
	geti("html_ui/limits/max_stylesheet_bytes", l.max_stylesheet_bytes);
	geti("html_ui/limits/max_style_rules", l.max_style_rules);
	geti("html_ui/limits/max_selector_complexity", l.max_selector_complexity);
	geti("html_ui/limits/max_import_depth", l.max_import_depth);
	geti("html_ui/limits/max_image_dimension", l.max_image_dimension);
	geti("html_ui/limits/max_image_pixels", l.max_image_pixels);
	geti("html_ui/limits/max_images", l.max_images);
	geti("html_ui/limits/max_animations", l.max_animations);
	geti("html_ui/limits/max_svg_cache_bytes", l.max_svg_cache_bytes);
	geti("html_ui/limits/max_iframe_depth", l.max_iframe_depth);
	geti("html_ui/limits/update_budget_ms", l.update_budget_ms);
	if (ps->has_setting("html_ui/security/sandbox")) {
		l.sandbox = ps->get_setting("html_ui/security/sandbox");
	}
	if (ps->has_setting("html_ui/security/allowed_roots")) {
		const PackedStringArray roots = ps->get_setting("html_ui/security/allowed_roots");
		for (const String &r : roots) {
			l.allowed_roots.push_back(r);
		}
	} else {
		// Games show save thumbnails and downloaded content from user://; a mod page is sandboxed with its own roots.
		l.allowed_roots.push_back("res://");
		l.allowed_roots.push_back("user://");
	}
	return l;
}

// ---- ResourceGate ----

String ResourceGate::normalise_root(const String &p_root) {
	String r = p_root.strip_edges().replace("\\", "/");
	if (r.is_empty()) {
		return r;
	}
	if (!r.contains("://")) {
		r = r.simplify_path();
	} else {
		const int at = r.find("://") + 3;
		r = r.substr(0, at) + r.substr(at).simplify_path();
	}
	if (!r.ends_with("/")) {
		r += "/";
	}
	return r;
}

bool ResourceGate::path_in_root(const String &p_path, const String &p_root) {
	const String root = normalise_root(p_root);
	if (root.is_empty()) {
		return false;
	}
	// A folder root also names itself without the slash: "res://" holds "res://" + anything.
	return p_path.begins_with(root) || p_path + "/" == root;
}

static bool _has_parent_segment(const String &p_path) {
	const int scheme = p_path.find("://");
	const Vector<String> parts = (scheme >= 0 ? p_path.substr(scheme + 3) : p_path).split("/");
	for (const String &s : parts) {
		if (s == "..") {
			return true;
		}
	}
	return false;
}

bool ResourceGate::allows_path(const String &p_path) const {
	if (p_path.is_empty()) {
		return false;
	}
	String p = p_path.replace("\\", "/");
	const int scheme = p.find("://");
	if (scheme >= 0) {
		p = p.substr(0, scheme + 3) + p.substr(scheme + 3).simplify_path();
	} else {
		p = p.simplify_path();
	}
	if (_has_parent_segment(p)) {
		return false; // Climbs out of wherever it started.
	}
	const bool absolute = scheme >= 0 || p.begins_with("/") || (p.length() > 1 && p[1] == ':');
	if (!absolute) {
		return !(limits && limits->sandbox); // A relative path with no base: the process's own folder.
	}
	if (!limits || limits->allowed_roots.is_empty()) {
		return !(limits && limits->sandbox) && p.begins_with("res://");
	}
	for (const String &root : limits->allowed_roots) {
		if (path_in_root(p, root)) {
			return true;
		}
	}
	return false;
}

void ResourceGate::warn_once(const String &p_key, const String &p_message) const {
	if (warned.has(p_key)) {
		return;
	}
	warned.insert(p_key);
	WARN_PRINT(p_message);
}

void ResourceGate::blocked_once(const String &p_key, const String &p_message) const {
	if (warned.has(p_key)) {
		return;
	}
	warned.insert(p_key);
	if (reporter) {
		reporter(reporter_user, p_message);
		print_verbose(p_message);
	} else {
		WARN_PRINT(p_message);
	}
}

String ResourceGate::plain_file_types(FileKind p_kind) {
	switch (p_kind) {
		case FILE_IMAGE:
			return "png, jpg, jpeg, webp, bmp, svg";
		case FILE_FONT:
			return "ttf, otf, woff, woff2";
		case FILE_SOUND:
			return "wav, ogg, mp3";
		case FILE_VIDEO:
			return "ogv";
		case FILE_STYLE:
			return "css";
		case FILE_DOCUMENT:
			return "html, htm";
	}
	return String();
}

bool ResourceGate::plain_file_ok(FileKind p_kind, const String &p_path) {
	// The extension is of the name as it was written: no resolving of uid:// or remaps, which are what the sandbox does not follow.
	if (p_path.begins_with("uid://")) {
		return false;
	}
	const String ext = p_path.get_extension().to_lower();
	for (const String &allowed : plain_file_types(p_kind).split(", ")) {
		if (ext == allowed) {
			return true;
		}
	}
	return false;
}

bool ResourceGate::allows_file_kind(FileKind p_kind, const String &p_path) const {
	if (!is_sandboxed() || plain_file_ok(p_kind, p_path)) {
		return true;
	}
	blocked_once("kind:" + p_path, vformat("HtmlView: '%s' is not loaded: a sandboxed page may only load plain %s files (sandbox is on), because other files are loaded as Godot resources, which can run scripts.", p_path, plain_file_types(p_kind)));
	return false;
}

bool ResourceGate::count_image(const String &p_path) const {
	if (!limits || images_seen.has(p_path)) {
		return true;
	}
	if (limits->max_images > 0 && (int64_t)images_seen.size() >= limits->max_images) {
		warn_once("max_images", vformat("HtmlView: the page uses more than %d different images (html_ui/limits/max_images); '%s' and the images after it are not loaded.", limits->max_images, p_path));
		return false;
	}
	images_seen.insert(p_path);
	return true;
}

bool ResourceGate::image_size_ok(const String &p_path, int p_width, int p_height, bool p_check_pixels) const {
	if (!limits) {
		return true;
	}
	if (limits->max_image_dimension > 0 && (p_width > limits->max_image_dimension || p_height > limits->max_image_dimension)) {
		warn_once("image_dim:" + p_path, vformat("HtmlView: image '%s' is %dx%d, over max_image_dimension (%d); it is not drawn.", p_path, p_width, p_height, limits->max_image_dimension));
		return false;
	}
	if (p_check_pixels && limits->max_image_pixels > 0 && (int64_t)p_width * (int64_t)p_height > (int64_t)limits->max_image_pixels) {
		warn_once("image_px:" + p_path, vformat("HtmlView: image '%s' is %dx%d, %.1f million pixels, over max_image_pixels (%d); it is not drawn.", p_path, p_width, p_height, (double)p_width * (double)p_height / 1.0e6, limits->max_image_pixels));
		return false;
	}
	return true;
}

bool ResourceGate::image_data_header_ok(const String &p_name, const uint8_t *p_data, int64_t p_length, Vector2i *r_size) const {
	Vector2i size;
	if (!html_ui_image_header_size(p_data, p_length, size, p_name)) {
		if (r_size) {
			*r_size = Vector2i();
		}
		return true;
	}
	if (r_size) {
		*r_size = size;
	}
	return image_size_ok(p_name, size.x, size.y);
}

bool ResourceGate::image_file_header_ok(const String &p_path, Vector2i *r_size) const {
	Vector2i size;
	if (!html_ui_image_file_header_size(p_path, size)) {
		if (r_size) {
			*r_size = Vector2i();
		}
		return true;
	}
	if (r_size) {
		*r_size = size;
	}
	return image_size_ok(p_path, size.x, size.y);
}

// ---- UpdateBudget ----

static uint64_t _budget_us = 0;

void UpdateBudget::begin(int32_t p_budget_ms) {
	tripped = false;
	counter = 0;
	test_calls = 0;
	if (test_calls_limit >= 0) {
		active = true;
		return;
	}
	if (p_budget_ms <= 0) {
		active = false;
		return;
	}
	active = true;
	_budget_us = (uint64_t)p_budget_ms * 1000;
	deadline = OS::get_singleton()->get_ticks_usec() + _budget_us;
}

void UpdateBudget::end() {
	active = false;
}

bool UpdateBudget::_poll() {
	if (OS::get_singleton()->get_ticks_usec() >= deadline) {
		tripped = true;
	}
	return tripped;
}

} // namespace HtmlUI
