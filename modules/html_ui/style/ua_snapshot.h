/**************************************************************************/
/*  ua_snapshot.h                                                         */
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

#include "style_engine_impl.h"

// The user-agent style sheet, parsed and indexed ahead of time (board task 556). Parsing the 85 KB sheet and registering its ~400
// rules cost 16 to 21 ms in the first update of the first HtmlView on the web (5 ms natively), once per process. This is the result of
// that work, as bytes: the parsed sheet, and the index (StyleEngine::Impl::UaIndex) the engine makes of it, for the standard mode and
// for quirks mode. A view reads it back without a tokenizer, a selector parser, a shorthand expansion or a registration running.
//
// The bytes are style/ua_snapshot.bin, made by the engine itself from the sheets' text (tests/ua_snapshot/regenerate.sh) and embedded by
// style/css_properties_gen.py. They begin with a hash of what they were made from (the style sheets and properties.json): when the
// text changes without them, the engine finds the hash is not its own and parses the sheet as it always did, so a stale file costs
// time and never a wrong style. The [UaSnapshot] unit tests fail on a stale file, and compare what it holds with a fresh parse.

namespace HtmlUI {

struct UaSnapshot {
	typedef StyleEngine::Impl::UaIndex Index;

	static constexpr int STAMP_SIZE = 32;

	// Writes the standard sheet and index, and the quirks sheet and index (the index of quirks mode is the standard sheet's rules
	// then the quirks sheet's, registered in quirks mode). p_stamp is STAMP_SIZE bytes.
	static void write(const CssStyleSheetData &p_sheet, const CssStyleSheetData &p_quirks_sheet, const Index &p_index, const Index &p_quirks_index, const uint8_t *p_stamp, Vector<uint8_t> &r_out);

	// Reads the standard sheet and index into r_sheet and a new index (the caller owns it; the index points into r_sheet). False,
	// with nothing kept, when the bytes are not made from p_stamp or are not what the engine writes.
	static bool read_standard(const uint8_t *p_data, size_t p_size, const uint8_t *p_stamp, const String &p_source, CssStyleSheetData &r_sheet, Index *&r_index);
	// ... and the quirks sheet and index, which point into both sheets, and whose first rules are the standard index's.
	static bool read_quirks(const uint8_t *p_data, size_t p_size, const uint8_t *p_stamp, const String &p_source, const CssStyleSheetData &p_sheet, const Index &p_standard_index, CssStyleSheetData &r_quirks_sheet, Index *&r_quirks_index);
};

} // namespace HtmlUI
