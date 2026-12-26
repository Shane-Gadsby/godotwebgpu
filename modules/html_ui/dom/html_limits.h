/**************************************************************************/
/*  html_limits.h                                                         */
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

#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"

// Limits for content the game did not write (user pages, mods, downloaded UIs), and the gate every resource the page names
// goes through. One Limits per HtmlView; its defaults come from the `html_ui/limits/*` and `html_ui/security/*` project
// settings (Limits::from_project_settings()). A limit that is hit never crashes or hangs: the content over the limit is left
// out and one warning says which limit it was. See modules/html_ui/DESIGN.md "Limits and sandbox".

namespace HtmlUI {

struct Limits {
	// Document.
	int32_t max_dom_nodes = 200000; // Live nodes (elements, text, comments) in the view's DOM.
	int32_t max_dom_depth = 256; // Levels of element nesting.
	// Style sheets (each one: <style>, <link>, @import, HtmlView.stylesheets, add_stylesheet_string()).
	int32_t max_stylesheet_bytes = 4 * 1024 * 1024; // The source text of one sheet; a bigger one is not parsed.
	int32_t max_style_rules = 50000; // Rules in one sheet, nested ones and at-rule bodies included; the rest are dropped.
	int32_t max_selector_complexity = 256; // Simple selectors in one selector, counting those inside :is(), :not() and the like.
	int32_t max_import_depth = 8; // @import inside @import inside ...
	// Resources.
	int32_t max_image_dimension = 8192; // Longest side, in pixels, of an image the page may use.
	int32_t max_image_pixels = 33554432; // Width times height of an image the page may use (32 Mpx: 128 MB as RGBA8, 8192 x 4096); 0 is unlimited.
	int32_t max_images = 1024; // Different images one page may use.
	int32_t max_svg_cache_bytes = 32 * 1024 * 1024; // Pixels of rasterised SVG kept for reuse (all views share one cache); the oldest go first.
	int32_t max_iframe_depth = 3; // <iframe> inside <iframe> inside ...; a deeper one stays empty.
	int32_t max_animations = 2048; // Transitions and keyframe animations running at once; a new one past it jumps to its end.
	// Time.
	int32_t update_budget_ms = 1000; // One style + layout + paint update; 0 is unlimited.
	// Where url(), <img src>, <link>, @import and @font-face may read from.
	bool sandbox = false;
	Vector<String> allowed_roots; // "res://" or "res://mods/frogs/" or "user://mods/"; paths outside every root are refused.
	// What a sandboxed page may load, by file extension (lower case, no dot): the plain file types a page reads as bytes and
	// decodes itself, never as Godot resources. The game widens or narrows it (HtmlView.sandbox_file_types). Never uid://.
	Vector<String> sandbox_file_types = default_sandbox_file_types();
	// The extra calls a sandboxed page may make (HtmlView.sandbox_allowed_calls): "GameState" (any method of that autoload or
	// engine singleton) or "GameState.add_coins" (that method only). Empty by default.
	Vector<String> sandbox_allowed_calls;

	static Vector<String> default_sandbox_file_types();
	// A list of extensions as the game wrote it ("PNG", ".png", "*.png") in the form kept above: lower case, no dot, no empties.
	static Vector<String> normalise_file_types(const Vector<String> &p_types);

	static Limits from_project_settings();
};

// Checks the paths and the sizes of what one view loads. Owned by the view; the layout and paint stages get a pointer.
class ResourceGate {
	const Limits *limits = nullptr;
	mutable HashSet<String> images_seen;
	mutable HashSet<String> warned;
	void (*reporter)(void *, const String &) = nullptr;
	void *reporter_user = nullptr;
	String page; // the page's file: every message names it (task 646)

public:
	// The kinds of file a page names. A sandboxed page may load only plain files of the types in Limits::sandbox_file_types, read
	// as bytes and decoded by us, never through ResourceLoader (a .tres or .tscn named as an image can carry a script that runs on
	// load, and a .import or .remap file can send the loader to any resource). The kind is for the message: the list is one.
	enum FileKind : uint8_t {
		FILE_IMAGE,
		FILE_FONT,
		FILE_SOUND,
		FILE_VIDEO,
		FILE_STYLE,
		FILE_DOCUMENT,
	};

	void set_limits(const Limits *p_limits) { limits = p_limits; }
	// Where a block is told to besides the log: the view's console (HtmlView sets it), called once per kind and file.
	void set_reporter(void (*p_reporter)(void *, const String &), void *p_user) {
		reporter = p_reporter;
		reporter_user = p_user;
	}
	void set_page(const String &p_page) { page = p_page; }
	bool is_sandboxed() const { return limits && limits->sandbox; }
	const Limits *get_limits() const { return limits; }
	void reset() {
		images_seen.clear();
		warned.clear();
	}

	// Whether a resolved path may be read: inside an allowed root (res:// by default), no ".." left over; with `sandbox`, a
	// relative path with no base is refused too.
	// A sandboxed page also gets no path that goes through a symbolic link (or a Windows junction) whose real target is outside every
	// allowed root (task 781): the link is followed with DirAccess::is_link and read_link, never the file system's own idea of "inside".
	bool allows_path(const String &p_path) const;
	// allows_path(), and also a path the file system names (what a file dialog answers with, "/home/me/mods/frogs/a.png"), checked
	// against the roots as file system folders. For the paths a sandboxed page is handed rather than loads (FormControls::set_files).
	bool allows_picked_path(const String &p_path) const;
	// Warns once per (kind, what), so a page that names the same bad file a thousand times costs one line.
	// A message starts "HtmlView: "; the page's file is put after it, and the view's console gets the warning too.
	void warn_once(const String &p_key, const String &p_message) const;
	// What a sandbox refuses: once per key, to the reporter (the view's console) when there is one, else as a warning.
	void blocked_once(const String &p_key, const String &p_message) const;
	// Whether the file may be loaded as a p_kind of file. Always true unless sandboxed; a sandboxed page gets only the file types
	// in Limits::sandbox_file_types (never a uid://), and a refused file is told once. The path itself is checked by allows_path().
	bool allows_file_kind(FileKind p_kind, const String &p_path) const;
	// Whether p_path has one of the p_types extensions, as written (no resolving of uid:// or remaps: what the sandbox does not follow).
	static bool file_type_listed(const Vector<String> &p_types, const String &p_path);
	// Called with each image the page asks for: false when it is a new one and the page already uses max_images.
	bool count_image(const String &p_path) const;
	// p_check_pixels is false for a vector image, whose declared size is not what is allocated (it is rasterised at the box it fills).
	bool image_size_ok(const String &p_path, int p_width, int p_height, bool p_check_pixels = true) const;
	// The same check on what an image's own header declares, before anything is decoded (dom/html_image_header.h): a decompression
	// bomb is refused without its pixels ever being allocated. True too when the format's header cannot be read: the decoded image is
	// checked afterwards. r_size gets the declared size when it was read (else 0, 0).
	bool image_data_header_ok(const String &p_name, const uint8_t *p_data, int64_t p_length, Vector2i *r_size = nullptr) const;
	bool image_file_header_ok(const String &p_path, Vector2i *r_size = nullptr) const;
	// -godot-stylebox and -godot-material load any Resource of that class, shader code included: refused in sandbox mode.
	bool allows_godot_resources() const { return !limits || !limits->sandbox; }
	// The normalised allowed roots: "res://", "res://mods/x/" (a folder always ends in "/").
	static String normalise_root(const String &p_root);
	static bool path_in_root(const String &p_path, const String &p_root);
	// The real file system path of an absolute one: every symbolic link (and junction) on the way followed, "." and ".." folded.
	// Empty when it is not absolute, a link has no target or the links loop. Nothing needs to exist at the end of it.
	static String real_path(const String &p_path);

private:
	// p_path is already inside p_root by its name. For a sandboxed page: false when a folder or the file below p_root is a link
	// whose real target is outside every allowed root. A path with no link on it costs one lstat a part below the root.
	bool links_stay_inside(const String &p_path, const String &p_root) const;
	bool allows_impl(const String &p_path, bool p_file_system) const;
};

// A deadline for one view update. begin() starts it, exceeded() is cheap enough to call in a loop (it reads the clock every 256th
// call) and stays true once the time is up; end() stops it. Stages that see exceeded() stop what they are doing and return.
class UpdateBudget {
	static inline bool active = false;
	static inline bool tripped = false;
	static inline uint32_t counter = 0;
	static inline uint64_t deadline = 0;
	static inline int64_t test_calls_limit = -1;
	static inline int64_t test_calls = 0;
	static bool _poll();

public:
	static void begin(int32_t p_budget_ms);
	static void end();
	static _FORCE_INLINE_ bool exceeded() {
		if (!active) {
			return false;
		}
		if (tripped) {
			return true;
		}
		if (test_calls_limit >= 0) {
			tripped = ++test_calls > test_calls_limit;
			return tripped;
		}
		return (++counter & 255) == 0 ? _poll() : false;
	}
	static bool was_tripped() { return tripped; }
	// Tests: the budget is spent by the p_calls-th call of exceeded() in an update (-1: back to the clock), so a test does not
	// depend on how fast the machine is.
	static void set_test_call_limit(int64_t p_calls) { test_calls_limit = p_calls; }
};

} // namespace HtmlUI
