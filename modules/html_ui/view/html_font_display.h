/**************************************************************************/
/*  html_font_display.h                                                   */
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

#include "../css/css_types.h"
#include "../layout/layout_tree.h"

#include "core/templates/local_vector.h"
#include "scene/resources/font.h"

class HtmlView;

namespace HtmlUI {

// The @font-face rules of one HtmlView: loading them off the main thread, and font-display (CSS Fonts 4 section 4.4) while they
// arrive (task 233, 298).
//
// A face a page names is loaded asynchronously: through ResourceLoader's threaded loads when the file is a resource (an exported
// project holds the imported .fontdata, and a project folder the source file through its import), else on a WorkerThreadPool task
// that reads and parses the file. Neither blocks the frame; the view polls them each frame (tick()) and a face that has arrived is
// registered with FontResolver, which makes the view measure and draw the text that uses its family again, and only that text. A
// build with no threads (a web export without thread support) has nothing to run the load on: there it happens in add(), as the
// engine's own threaded loads do there. A face that was loaded once is kept by path, so a sheet that changes later gets it back at once.
//
// While a face is on its way the periods run as Chrome runs them. The font is the page's own for a family when it is loaded; before
// that, text set in it is either invisible (the block period: laid out with the fallback font and not drawn) or in the fallback font:
//
//   auto, block   block period 3 s, then fallback; the font swaps in whenever it arrives
//   swap          no block period; swaps in whenever it arrives
//   fallback      block period 100 ms; swaps in only if it arrives within 3 s
//   optional      block period 100 ms; never swaps in (a font that is not there by then is for the next page)
//
// The periods count from the first time the face was wanted: here the start of the document. HtmlView.font_load_delay (or the project
// setting `html_ui/debug/font_load_delay`, in milliseconds: a slow disk, a throttled export) holds every face back until that long,
// which makes the periods visible on a machine whose files arrive at once. HtmlView::update_now() is the synchronous update: it waits
// for the faces on their way (a script that asks for the page now wants it as it will look).
class FontDisplay {
public:
	enum Display : uint8_t {
		AUTO,
		BLOCK,
		SWAP,
		FALLBACK,
		OPTIONAL_DISPLAY,
	};
	static constexpr double BLOCK_LONG = 3.0; // seconds
	static constexpr double BLOCK_SHORT = 0.1;
	static constexpr double SWAP_LIMIT = 3.0;

	static Display parse(const CssTokenList &p_value);
	// Whether the face is wanted for a font that arrives after p_seconds, and how long its text is invisible before that.
	static double block_period(Display p_display);
	static bool swaps_in(Display p_display, double p_seconds);

private:
	// A read and parse on a WorkerThreadPool task, for a file the resource loader does not know.
	struct Job {
		String path;
		Ref<Font> font;
		Error error = OK;
	};
	struct Pending {
		String family;
		String path;
		int weight = 400;
		FontStyle style = FONT_STYLE_NORMAL;
		Ref<Font> font;
		Vector<Vector2i> ranges;
		Display display = AUTO;
		String sheet; // the rule's file and line, for the console
		int line = 0;
		double delay = 0.0; // the debug delay: the font is not used before it
		double arrival = -1.0; // when the font is there to use (-1: still loading)
		bool blocked = false; // the family is counted as blocked
		bool as_resource = false; // loaded by ResourceLoader's threaded request (else `job`)
		bool plain = false; // a sandboxed page's: the file is read as a font file, never by ResourceLoader or taken from its cache
		bool from_file = false; // read from the file by a job of this view (and then offered to the other views: see shared_font())
		Job *job = nullptr;
		int64_t task = -1;
		bool done = false; // registered, or given up
	};
	LocalVector<Pending> pending;

public:
	// The faces that could not be loaded since the last time this was emptied: the view tells its console.
	struct Failure {
		String text;
		String sheet;
		int line = 0;
	};
	LocalVector<Failure> failures;

private:
	HashMap<String, Ref<Font>> loaded; // by path: kept across sheet changes
	double elapsed = 0.0;
	double load_delay = -1.0; // seconds; // -1: the project setting

	void _start(Pending &p);
	// Whether the load of p has finished (its font is set, or it failed and font is null).
	bool _poll(Pending &p, bool p_wait);
	void _release(Pending &p);

public:
	void set_load_delay(double p_seconds) { load_delay = p_seconds; }
	double get_load_delay() const;
	// Whether a view's first layout waits for its faces (they are local files: the wait is a read). Where loads run on the main thread
	// anyway (a build with no worker threads: a web export without thread support loads each face inside add()) the wait costs nothing
	// and the page is laid out once, in its own font; elsewhere the first frame goes on in the fallback, and the text that wants a face is
	// laid out again when it arrives (task 298). set_first_layout_waits() forces the first answer, for a test that has threads.
	static bool first_layout_waits();
	static void set_first_layout_waits(bool p_forced);
	// A new set of faces: what was waiting is forgotten, and the families it blocked are free.
	void begin();
	// One face of the page: registered at once when its file was loaded before, else loaded off the main thread.
	void add(const String &p_family, int p_weight, FontStyle p_style, const String &p_path, const Vector<Vector2i> &p_ranges, Display p_display, const String &p_sheet = String(), int p_line = 0, bool p_plain = false);
	// Moves the clock and takes what has loaded. r_families gets the (lower case) families whose text must be measured or drawn again:
	// a face arrived, or a block period ended. True when there are any.
	bool tick(double p_delta, Vector<String> *r_families = nullptr);
	// Waits for every face on its way (their arrival still follows the clock and the debug delay: call tick() after).
	void wait_all();
	bool is_waiting() const { return !pending.is_empty(); }
	uint32_t get_held_count() const { return pending.size(); } // the faces still kept (tests: a face that is done is not)
	bool is_loading() const;
	// Whether a face of this set is yet to be registered (tick() registers it into the list in force: the view puts its own back first).
	bool has_unfinished() const;
	// Faces kept from before (the sheet changed): what the view has loaded in all.
	int get_loaded_count() const { return loaded.size(); }
	~FontDisplay() { begin(); }
};

} // namespace HtmlUI
