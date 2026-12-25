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

// An address on the web (`http:`, `https:` or protocol-relative `//`): HtmlView fetches none, it loads files of the project only.
bool is_web_address(const String &p_url);
// The web addresses that an element's attribute loads a file from (<img>, <source>, <video>, <audio>, <input type="image">; `src`,
// `srcset`, `poster`): none for a link a player follows, a data: URI or a file of the project. p_input_type is the `type` of an <input>.
void get_web_resource_urls(const String &p_tag, const String &p_attribute, const String &p_value, const String &p_input_type, Vector<String> &r_urls);

// p_env: the viewport (vw, media queries) and device pixel ratio the choice is made for; null reads as 1280x720 at ratio 1.
ImageSource select_image_source(const Dom &p_dom, NodeId p_img, const MediaEnvironment *p_env);

// `canPlayType()` of a <video> for the formats the engine plays (Ogg Theora with Vorbis, .ogv), answered as Chrome 159 answers for
// its own: 0 is "" (cannot), 1 "maybe" (the container, no codecs named), 2 "probably" (every codec named is one the engine plays).
// Parameters other than `codecs` are ignored, `codecs` is any case and takes a double-quoted or a bare list, a single-quoted one is invalid.
int video_can_play_type(const String &p_type);

// A <video> without a `src` takes its file from its <source> children (HTML "resource selection algorithm"): in order, those with an
// src, whose `media` query holds for p_env and whose `type` the engine can play (video_can_play_type() is not ""). The caller tries
// them in turn and takes the first one that loads. `srcset` on a <source> of a video is not used, as in Chrome.
void select_video_sources(const Dom &p_dom, NodeId p_video, const MediaEnvironment *p_env, Vector<String> &r_urls);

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
