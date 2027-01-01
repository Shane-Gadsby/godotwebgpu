/**************************************************************************/
/*  glyph_cache.h                                                         */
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

#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/safe_refcount.h"

class FontFile;

namespace HtmlUI {

// Task 799. MSDF glyphs (the big or scaled text of a page) are made by msdfgen, and on the web the first ones of a page add about 60 ms to the first
// frames of the kit's main menu (measured in Chrome). The glyphs are kept between runs: a file for each MSDF face (and each variation of it) holds the
// atlas pages and the glyph table exactly as the text server has them, and the next run puts them back before the first draw, so
// no glyph is made again and none differs from a freshly made one (the tests compare the pages and the table byte for byte). A glyph the
// file does not have is made as ever, and the file is written again with it a second after the last new glyph. The file is named by a hash
// of everything the glyph depends on (the font's bytes, its face, variation, embolden, transform, hinting, the MSDF size and range, the
// engine build), so another font, setting or build never reads it, and files of other builds are removed when a new one is written.
//
// Writing is spread over frames (tasks 806 and 822): one frame takes a face's glyphs out of the text server (which hands the atlas
// pages over without copying them), the next ones pack them a chunk at a time into a file under a temporary name, and the last
// of those gives the file its name, so a half-written file is never read.
//
// On the web the file is split (task 927): `user://` is IndexedDB there, and the browser copies each changed file into it in
// one task of its own (about 1.5 ms a MB). A cache over PART_BYTES is written as part files, one per browser sync, and the
// file of the cache's name, written last, lists them. A reader takes a set only when every part it lists is there whole.
// Both layouts are read everywhere, so a single file from an editor run (the `res://` case) works in an export.
//
// The setting `html_ui/text/glyph_cache_folder` names the folder; empty turns the cache off. `user://` on the web is the browser's
// IndexedDB. A folder in `res://` that an editor run fills and an export includes ships the glyphs with the game (nothing can be written
// there at run time, so a glyph that is not in it is made as ever).
class GlyphCache {
public:
	struct Stats {
		int64_t caches_restored = 0; // font caches filled from a file
		int64_t glyphs_restored = 0; // glyphs those files held
		int64_t bytes_read = 0; // file bytes read for them (compressed)
		int64_t files_written = 0;
		int64_t bytes_written = 0;
		int64_t files_rejected = 0; // a file that was there but could not be used (a wrong key, a damaged file)
		int64_t restore_usec = 0; // time to read, hash, unpack and put them back
		int64_t save_usec = 0;
		int64_t steps = 0; // calls of step(), each of them at most one frame's share of a write
		int64_t raw_bytes_packed = 0; // the atlas pages and glyph tables packed so far, before compression
	};

	// The most one zstd frame of a file holds, unpacked: what one step packs when it has no time to spare. An atlas page is
	// many times this.
	static constexpr int64_t CHUNK_BYTES = 64 * 1024;
	// Task 927. On the web, a part file is closed once it holds this much (so it holds at most one packed chunk more).
	static constexpr int64_t PART_BYTES = 512 * 1024;

	// Every cache of the MSDF font p_font (a FontFile; others have no data to key a file on) that has not been looked at yet: its glyphs are put back from
	// the folder's file when there is one. Cheap when nothing is new (a count compare), so it is called whenever an MSDF chain is resolved.
	static void attach(const Ref<FontFile> &p_font);
	// The painter drew MSDF glyphs: arms a timer that writes the files whose glyph count grew.
	static void note_drawn();
	// Writes the files whose glyph count grew since they were read or written, now.
	static void flush();
	// Writes the same files over the frames that follow (what the timer does).
	static void write_in_pieces();
	// One frame's share of writing: a face's glyphs taken out, or about p_budget_usec of packing (at least one chunk) and, after
	// the last chunk, the file. False when nothing was left to write.
	static bool step(uint64_t p_budget_usec);
	// Forgets everything attached (the fonts are being released) after writing what is new.
	static void release_all();

	static Stats get_stats();
	static void reset_stats();
	// The folder to use now (the project setting, unless a test set another); empty when the cache is off.
	static String get_dir();
	static bool is_enabled();
	static void set_dir_override(const String &p_dir, bool p_use);
	static void set_max_dir_bytes_override(int64_t p_bytes); // (tests; negative: the 64 MB of the setting's description)
	// (tests; negative: PART_BYTES on the web and one file elsewhere, 0: one file)
	static void set_part_bytes_override(int64_t p_bytes);
	// (tests; negative: ask the OS whether its copy of `user://` into the browser's storage is under way)
	static void set_sync_pending_override(int p_pending);

private:
	static void next_step();
	static void stop_stepping();
};

} // namespace HtmlUI
