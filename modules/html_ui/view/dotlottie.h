/**************************************************************************/
/*  dotlottie.h                                                         */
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

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// A dotLottie file (.lottie, the zip the LottieFiles tools export: a manifest.json naming the animations, each animation's JSON and
// the images it uses) turned into the plain Lottie JSON ThorVG reads: the first animation of the manifest (an animation listed under
// "animations" in version 1, or "a/" in version 2), with the images it names as embedded data URIs. Version 1 puts files under
// animations/ and images/, version 2 under a/ and i/. Themes, state machines and the per-animation autoplay, loop and speed of the
// manifest are not read: the element's own attributes steer the clock. Needs the zip module (is_supported()).

namespace HtmlUI {

class DotLottie {
public:
	static bool is_supported();
	// True for the first bytes of a zip file (a dotLottie is one; a Lottie JSON starts with "{" after any white space).
	static bool is_zip(const uint8_t *p_data, size_t p_size);
	// Reads the animation out of the file at p_path. ERR_PARSE_ERROR: not a dotLottie; ERR_UNAVAILABLE: built without the zip module.
	static Error read(const String &p_path, Vector<uint8_t> &r_json);
};

} // namespace HtmlUI
