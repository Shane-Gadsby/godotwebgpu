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

// A cache of shaped paragraphs (TextServer shaped text with its break opportunities), keyed by a 64-bit hash of what went into them: the
// runs' text, fonts, sizes and features. Shaping and line breaking are most of what a layout costs, and the same paragraph
// is laid out again whenever something around it changes, once more for each measurement pass of a flex or grid
// container. Perf package.
//
// Ownership: a paragraph is either available (in the cache) or lent to one user, who gives it back with
// paragraph_cache_release() instead of freeing it. Nobody changes a paragraph while they hold it.

namespace HtmlUI {

// Takes a paragraph with this signature out of the cache; an invalid RID when there is none.
RID paragraph_cache_acquire(uint64_t p_signature);
// A paragraph just shaped for p_signature, which the cache now tracks (the caller still holds it).
void paragraph_cache_register(RID p_paragraph, uint64_t p_signature);
// The holder is done with the paragraph: it goes back into the cache, or is freed when it is not one of ours.
void paragraph_cache_release(RID p_paragraph);
// Frees every available paragraph.
void paragraph_cache_clear();

} // namespace HtmlUI
