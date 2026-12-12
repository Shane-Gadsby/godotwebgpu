/**************************************************************************/
/*  image_source.h                                                        */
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

#include "../dom/html_dom.h"

#include "core/string/ustring.h"

// Which file an <img> shows (HTML "update the image data", select an image source): `<picture>` sources (media, type), `srcset`
// with width (`w`) and density (`x`) descriptors, `sizes`, and the plain `src`. The same choice is made by layout (the intrinsic
// size is the file's pixels over the density) and by paint (the file that is drawn), so both call this.

namespace HtmlUI {

struct MediaEnvironment;

struct ImageSource {
	String url; // as written; empty when the element names nothing
	float density = 1.0f; // device pixels per CSS px the chosen candidate was made for (1 for src); the natural size is the file's pixels / density
};

// p_env: the viewport (vw, media queries) and device pixel ratio the choice is made for; null reads as 1280x720 at ratio 1.
ImageSource select_image_source(const Dom &p_dom, NodeId p_img, const MediaEnvironment *p_env);

// The parts, exposed for the unit tests: a srcset attribute as candidates (url, density; widths are in p_width, else 0), and the
// `sizes` attribute as the length it gives for a viewport (100vw when absent or when none of its media conditions hold).
struct SrcsetCandidate {
	String url;
	float density = 1.0f; // for an `x` descriptor, or 1 for none
	float width = 0.0f; // for a `w` descriptor
};
void parse_srcset(const String &p_srcset, Vector<SrcsetCandidate> &r_out);
float evaluate_sizes(const String &p_sizes, const MediaEnvironment &p_env);

} // namespace HtmlUI
