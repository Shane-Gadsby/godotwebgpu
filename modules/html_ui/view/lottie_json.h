/**************************************************************************/
/*  lottie_json.h                                                         */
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
#include "core/templates/vector.h"
#include "core/variant/variant.h"

// Lottie JSON edited before ThorVG reads it (ThorVG has no hook between parsing and drawing, so the text itself changes).

namespace HtmlUI {

class LottieJson {
public:
	// Godot's JSON writes every number as a float ("2.0"), which ThorVG's reader does not take for the integer a layer type or a flag is:
	// the text of p_value with the integers put back.
	static Vector<uint8_t> stringify(const Variant &p_value);

	// Files made before 4.1.9 (the "v" at the top; lottie-web checks for it too) store the colours of fills and strokes as 0 to 255,
	// alpha included, where newer ones use 0 to 1. lottie-web divides them by 255 when it loads the file, ThorVG does not: such a file
	// came out with white where it is black. Files made before 4.4.18 say that a path is closed on the shape or the mask rather than in
	// the path, which ThorVG reads: a closed ellipse lost its last curve to a chord (lottie-web puts the flag in as well). True with the
	// corrected text in r_out for a file that needed either; false (r_out untouched) for any other.
	static bool normalise_legacy_colours(const uint8_t *p_data, size_t p_size, Vector<uint8_t> &r_out);
};

} // namespace HtmlUI
