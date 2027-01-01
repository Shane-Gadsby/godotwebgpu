/**************************************************************************/
/*  paragraph_cache.h                                                     */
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

#include "core/string/ustring.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"
#include "scene/resources/font.h"

// A cache of shaped paragraphs (TextServer shaped text with its break opportunities), keyed by a 64-bit hash of what went into them: the
// runs' text, fonts, sizes and features. Shaping and line breaking are most of what a layout costs, and the same paragraph
// is laid out again whenever something around it changes, once more for each measurement pass of a flex or grid
// container, and by every view that shows the same page. Perf package.
//
// Ownership: a paragraph is shared, with a count of its holders. paragraph_cache_acquire() takes a hold on it, and
// paragraph_cache_release() gives that hold back instead of freeing it: at zero it stays in the cache for the next layout. Nobody
// changes a paragraph while they hold it (a line or fragment is a paragraph_substr() copy, and the one write the layout makes,
// the break opportunities, is made once, by whoever shaped it fresh), which is what lets any number of views hold the same one.
//
// Fonts: a shaped paragraph names its fonts by RID, so the cache keeps the fonts it was shaped with alive for as long as it keeps the
// paragraph, and the key names a font by what it is (paragraph_font_key()), not by which instance it is: two views of one page
// that each loaded the same @font-face file share their paragraphs. An entry whose fonts have changed or lost their RIDs since
// is dropped when it is next asked for, never handed out.

namespace HtmlUI {

// What a font draws and measures, as a 64-bit key: the font file's bytes (hashed once per font, again after the font emits `changed`),
// the face and variation settings the TextServer holds for each face of its chain, and its fallbacks. Fonts with the same key
// shape text the same way. A font with no data to hash (a bitmap font) is keyed by its instance, so it is never shared.
uint64_t paragraph_font_key(const Ref<Font> &p_font);

// Takes a hold on the paragraph with this signature, shared with whoever else holds it; an invalid RID when there is none (or
// its fonts changed since it was shaped).
RID paragraph_cache_acquire(uint64_t p_signature);
// A paragraph just shaped for p_signature out of p_fonts, which the cache now tracks and keeps (the caller holds it).
// p_twin_key: where a text that differs from it in digits alone looks for it (paragraph_cache_twin()); 0 for a paragraph that has none.
void paragraph_cache_register(RID p_paragraph, uint64_t p_signature, const Vector<Ref<Font>> &p_fonts, uint64_t p_twin_key = 0);
// The holder is done with the paragraph: it stays in the cache for the next layout, or is freed when it is not one of ours.
// One more hold on a paragraph the caller already holds (give it back with paragraph_cache_release()). False when the cache does not
// track it (it is switched off): take a copy instead.
bool paragraph_cache_hold(RID p_paragraph);

// A copy of a paragraph the caller holds, for a text that differs from its own in digits alone (a score, a timer, a counter), when the
// font draws them all alike: as wide, with the same breaks, and nothing is shaped. Held once; never handed out to anyone else. An empty
// RID when there is no such copy.
RID paragraph_cache_with_digits(RID p_paragraph, const String &p_text);
// Other digits written into a shaped text made by paragraph_cache_with_digits(), in the object itself: no copy of it is made. True when it
// was done, which it is when the object is a digit copy that nobody holds but its box (two holds: the box's paragraph and its fragment) and
// the TextServer can show p_text by other glyphs for the digits (the conditions of the copy); false changes nothing.
bool paragraph_cache_set_digits(RID p_digit_copy, const String &p_text);
// The characters [p_start, p_start + p_length) of a paragraph the caller holds, as a shaped text of their own (what TextServer::shaped_text_substr()
// gives), kept with the paragraph: the same range asked for again, by this layout or any other row or view that holds the paragraph, is the
// same object, and no TextServer call is made. Held once more (give it back with paragraph_cache_release()), and not to be changed: the
// cache has it (paragraph_cache_is_shared()). A line that is to be stretched or spaced is cut with the TextServer directly.
RID paragraph_cache_line(RID p_paragraph, int p_start, int p_length);
// A paragraph for p_text made of one the cache has under p_twin_key, which has the same text but for digits (and the same fonts and settings),
// when the font draws the digits alike: held once, and registered under p_signature (as if it had been shaped, so the next layout of the same text
// finds it and a width change keeps its lines) and as the newest of its twins. An empty RID when there is none, or the text server cannot show
// the text by other glyphs: shape it.
RID paragraph_cache_twin(uint64_t p_twin_key, const String &p_text, uint64_t p_signature);
bool paragraph_cache_is_shared(RID p_paragraph); // the cache has it: not to be changed
void paragraph_cache_release(RID p_paragraph);
// Frees every paragraph nobody holds.
void paragraph_cache_clear();

struct ParagraphCacheStats {
	int64_t hits = 0; // acquires that found a paragraph
	int64_t misses = 0; // acquires that did not (the caller shapes)
	int64_t shared_hits = 0; // hits on a paragraph somebody else was holding at the time
	int64_t digit_copies = 0; // paragraphs made by paragraph_cache_with_digits(), without shaping
	int64_t digits_in_place = 0; // digit changes made in the copy a box already had (paragraph_cache_set_digits())
	int32_t entries = 0;
	int32_t held = 0; // paragraphs with at least one holder
	int64_t font_keys_computed = 0; // paragraph_font_key() calls that had to hash the font again (the rest answered from what it knew)
};
ParagraphCacheStats paragraph_cache_stats();
// Off: nothing is shared or kept, every paragraph is shaped afresh (for measuring what the cache gains; on by default).
void paragraph_cache_set_enabled(bool p_enabled);
void paragraph_cache_reset_stats();

} // namespace HtmlUI
