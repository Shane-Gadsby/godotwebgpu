/**************************************************************************/
/*  font_stats.h                                                          */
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

#include "core/templates/safe_refcount.h"

namespace HtmlUI {

// What the font code of html_ui did, counted (task 708). The counts say how much work the font cache saved: tests assert them, and
// a number that grows with the views or the styles of a page and not with its fonts is the thing to look for. Atomic: the @font-face
// loader reads files on a worker thread.
struct FontWorkStats {
	int64_t file_hashes = 0; // font files hashed by the paragraph cache's font key
	int64_t bytes_hashed = 0; // and their bytes
	int64_t chain_lookups = 0; // FontResolver::resolve() and its kin asked for a chain, whatever answered
	int64_t family_name_hashes = 0; // family names hashed to look a chain up (the cost of a lookup that the style did not remember)
	int64_t chains_built = 0; // chains made (the family matching, the wrapper objects)
	int64_t brotli_inflates = 0; // whole WOFF2 streams inflated to read a few small tables
	int64_t brotli_bytes = 0; // and the bytes they made
	int64_t table_reads = 0; // times a font file's head, hhea and OS/2 tables were read from its bytes
	int64_t font_files_read = 0; // font files read from storage into a new FontFile by a view's @font-face loader
	int64_t font_file_bytes_read = 0; // and their bytes
	int64_t zero_measures = 0; // times the advance of "0" was measured for a `ch` length
};

struct FontWorkCounters {
	SafeNumeric<int64_t> file_hashes, bytes_hashed, chain_lookups, family_name_hashes, chains_built, brotli_inflates, brotli_bytes, table_reads, font_files_read, font_file_bytes_read, zero_measures;
};

inline FontWorkCounters &font_work_counters() {
	static FontWorkCounters c;
	return c;
}

inline FontWorkStats font_work_stats() {
	const FontWorkCounters &c = font_work_counters();
	FontWorkStats s;
	s.file_hashes = c.file_hashes.get();
	s.bytes_hashed = c.bytes_hashed.get();
	s.chain_lookups = c.chain_lookups.get();
	s.family_name_hashes = c.family_name_hashes.get();
	s.chains_built = c.chains_built.get();
	s.brotli_inflates = c.brotli_inflates.get();
	s.brotli_bytes = c.brotli_bytes.get();
	s.table_reads = c.table_reads.get();
	s.font_files_read = c.font_files_read.get();
	s.font_file_bytes_read = c.font_file_bytes_read.get();
	s.zero_measures = c.zero_measures.get();
	return s;
}

} // namespace HtmlUI
