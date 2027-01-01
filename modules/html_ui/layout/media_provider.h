/**************************************************************************/
/*  media_provider.h                                                      */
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

#include "core/object/ref_counted.h"
#include "scene/resources/texture.h"

// What layout and paint ask the view about <canvas>, <video> and <lottie>: the texture they show, its size and whether a video still shows
// its poster. The view's MediaHost (view/html_media.h) answers; without one they are empty boxes of their default size.

namespace HtmlUI {

// Whether a src names a Lottie animation: a .json file (a query string is ignored). An <img> with one is played, not decoded.
inline bool media_is_lottie_path(const String &p_src) {
	String s = p_src.strip_edges();
	const int cut = s.find_char('?');
	if (cut >= 0) {
		s = s.left(cut);
	}
	s = s.to_lower();
	return s.ends_with(".json") || s.ends_with(".lottie");
}

class MediaProvider {
public:
	virtual ~MediaProvider() {}
	// The live texture of a <canvas> (the Texture2D or SubViewport it was given, or its own image) or a <video> (the frame).
	virtual Ref<Texture2D> get_media_texture(NodeId p_node) const = 0;
	// The texture's natural size in px; false when there is none yet. A canvas with no width and height attribute takes it as its
	// intrinsic size, a video always does.
	virtual bool get_media_size(NodeId p_node, Vector2 &r_size) const = 0;
	// A <canvas> whose SubViewport is kept at the box's size: its picture fills the content box, whatever its natural size is.
	virtual bool media_fills_box(NodeId p_node) const { return false; }
	// A <video> that has not started (or has no frame yet) shows its poster.
	virtual bool media_shows_poster(NodeId p_node) const = 0;
	// A <lottie>, or an <img> naming a .json file, that the view has loaded: the texture of its current frame drawn p_px_size px
	// big (made on the first ask and again when the size changes). Its natural size is get_media_size().
	virtual bool is_lottie(NodeId p_node) const { return false; }
	// p_draw_rect: where the page draws it (its coordinates), which a pointer test maps back from.
	virtual Ref<Texture2D> get_lottie_texture(NodeId p_node, const Vector2i &p_px_size, const Rect2 &p_draw_rect = Rect2()) const { return Ref<Texture2D>(); }
};

} // namespace HtmlUI
