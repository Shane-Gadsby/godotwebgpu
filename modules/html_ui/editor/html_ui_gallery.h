/**************************************************************************/
/*  html_ui_gallery.h                                                     */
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

#ifdef TOOLS_ENABLED

#include "core/io/image.h"
#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"
#include "scene/main/node.h"

class HtmlElement;
class HtmlUITester;
class HtmlView;
class SubViewport;

// A Storybook for the HTML UI (task 656): every page of a folder (the kit's screens, a component with its sample page, any .html) shown
// alone in each state (rest, hover, focus, pressed, disabled, pad focus), look (a style sheet of the folder's styles/, a theme variant the
// page has rules for), colour scheme and text scale. A *cell* is one such combination, a Dictionary with an id that is also its golden
// picture's path: the editor's gallery dock draws the cells, and a test renders the same cells and compares each with its golden
// (compare_cell()), so what the dock shows is what the test holds. The pages are drawn as they are (the page's own `html-sample-model`
// block feeds its bindings, as in the editor's preview); a script that fills a screen is not run.
class HtmlUIGallery : public Node {
	GDCLASS(HtmlUIGallery, Node);

public:
	enum {
		MAX_PAGES = 600,
	};

	struct Entry {
		String id; // the path under the root without .html: "screens/pause_menu"; a component's sample page: "components/ui-meter"
		String kind; // "screen", "component" or "page"
		String title;
		String path; // the page that is drawn
		String tag; // a component's tag
		String component_html;
		String component_script;
		String styles_dir; // the nearest styles/ folder up to the root
		PackedStringArray styles; // the sheets in it, by name
		PackedStringArray variants; // the theme variants the page has rules for
		String target; // what the non-rest states act on, as a selector-like description; empty when the page has nothing to act on
		bool scheme_aware = false; // the page has rules for a colour scheme (dark and light look different)
	};

private:
	String root;
	Vector<Entry> entries;
	PackedStringArray problems;

	Vector2i cell_size = Vector2i(1280, 720);
	real_t image_scale = 0.5;
	String output_dir;
	Ref<HtmlUITester> comparer;

	// The render queue: one cell at a time, in a SubViewport of its own that is drawn for a few frames, then read back.
	Vector<Dictionary> queue;
	Dictionary current;
	SubViewport *viewport = nullptr;
	HtmlView *current_view = nullptr;
	Ref<HtmlUITester> current_tester;
	int wait_frames = 0;
	bool device_saved = false;
	String saved_device;
	String saved_family;
	bool saved_lock = false;
	int finished_count = 0;

	int _find_entry(const String &p_id) const;
	void _scan_folder(const String &p_dir, int &r_count);
	void _add_page(const String &p_path, const String &p_dir);
	void _probe(Entry &r_entry);
	Ref<HtmlElement> _find_target(HtmlView *p_view) const;
	static String _describe_element(const Ref<HtmlElement> &p_element);
	Dictionary _make_cell(const Entry &p_entry, const String &p_state, const String &p_style, const String &p_variant, const String &p_scheme, double p_scale) const;
	void _enter_device(const String &p_state);
	void _restore_device();
	void _begin_next();
	void _finish_current(const Ref<Image> &p_image, const String &p_error);
	void _clear_current();
	void _ensure_viewport();
	Dictionary _entry_to_dictionary(const Entry &p_entry) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static PackedStringArray get_state_names();
	static String file_safe(const String &p_text);

	// ---- The pages ----
	// Reads the folder (recursively, not into dot folders, addons or tests) and returns the number of pages found. A component is a page
	// `components/<tag>.sample.html` next to its template `<tag>.html` and script `<tag>.gd`; a template with no sample page is a problem.
	int scan(const String &p_root);
	String get_root() const { return root; }
	TypedArray<Dictionary> get_entries() const;
	Dictionary get_entry(const String &p_id) const;
	PackedStringArray get_problems() const { return problems; }

	// ---- The cells ----
	// options (all optional): entries (ids; all when empty), states (names; all when empty), styles ([""] is the page's own look; "*" is
	// every style of the folder), variants (the same: "*" is every theme variant the page has rules for), schemes ("", "light", "dark"),
	// scales (text scales, 1.0 by default). A state other than rest is left out for a page with nothing to act on.
	TypedArray<Dictionary> make_cells(const Dictionary &p_options = Dictionary()) const;
	// The set the golden tier holds: every page at rest in every style, in each of its theme variants, in dark when it has rules for a colour
	// scheme and at 1.5 times the text; and every other state, in the page's own look.
	TypedArray<Dictionary> make_standard_cells(const PackedStringArray &p_entries = PackedStringArray()) const;
	String get_golden_path(const Dictionary &p_cell, const String &p_golden_dir) const;

	// Builds the cell on p_view (a view made by the caller, so a test can look at it without a window): loads the page, applies the look,
	// scheme and scale, and puts the state on the element the page offers. Returns {found, target, state, device} or an empty dictionary
	// for a cell of a page this gallery does not know.
	Dictionary apply_cell(HtmlView *p_view, const Dictionary &p_cell);
	// The same on a view of its own that is not drawn (nothing needs a window): what apply_cell() returns, and the forced state, the
	// attributes and the page's problems, for the headless tier.
	Dictionary inspect_cell(const Dictionary &p_cell);
	// apply_cell() sets the input device for the state (a gamepad for pad focus) so the page's prompts show it; this puts back what it found.
	void restore_input_device();

	// ---- Pictures ----
	void set_cell_size(const Vector2i &p_size) { cell_size = Vector2i(MAX(p_size.x, 16), MAX(p_size.y, 16)); }
	Vector2i get_cell_size() const { return cell_size; }
	// The picture of a cell is the page at cell_size, scaled by this (0.5 holds a 1280x720 page in 640x360: small enough for a repository).
	void set_image_scale(real_t p_scale) { image_scale = CLAMP(p_scale, 0.05, 4.0); }
	real_t get_image_scale() const { return image_scale; }
	void set_output_dir(const String &p_dir) { output_dir = p_dir; }
	String get_output_dir() const;

	void queue_cell(const Dictionary &p_cell);
	void queue_cells(const TypedArray<Dictionary> &p_cells);
	void clear_queue();
	int get_queue_size() const { return queue.size() + (current.is_empty() ? 0 : 1); }
	bool is_rendering() const { return !current.is_empty(); }

	// Compares a rendered cell with its golden (<golden_dir>/<cell id>.png) the way HtmlUITester.compare_golden() does: p_tolerance is
	// the share of pixels that may differ. p_update writes the golden instead. A failure writes the actual picture and the diff into
	// output_dir/<cell id>. The failures are in get_last_failure().
	bool compare_cell(const Dictionary &p_cell, const Ref<Image> &p_image, const String &p_golden_dir, double p_tolerance = 0.004, bool p_update = false);
	String get_last_failure() const;

	HtmlUIGallery();
	~HtmlUIGallery();
};

#endif // TOOLS_ENABLED
