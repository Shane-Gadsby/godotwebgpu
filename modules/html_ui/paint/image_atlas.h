/**************************************************************************/
/*  image_atlas.h                                                         */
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

#include "core/io/image.h"
#include "core/object/ref_counted.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/texture.h"

// Runtime atlasing of small pictures (task 393). A picture that arrives from the decoder (paint/image_decode.h) and is at most
// MAX_SIDE px on each side is not given a texture of its own: it is copied, with a pixel of its own edge repeated around it (so a
// bilinear read at its border sees its own colour, as a texture of its own would clamp), into a shared page, and the cache holds an
// AtlasTexture of its region. The pages are uploaded once per tick() of the decoder, not once per picture. Only what asks for it
// (an <img>) gets the AtlasTexture; shader pictures, masks and border images are handed a texture of their own, made from the page.
// Off unless the project setting html_ui/images/atlas is on (GODOT_HTML_UI_ATLAS=0 or 1 overrides it, for A/B runs, in the editor and debug templates only).
namespace HtmlUI {
namespace ImageAtlas {

constexpr int MAX_SIDE = 64;
constexpr int PAGE_SIDE = 512;

bool enabled();
// The AtlasTexture of a copy of p_image in a page, or null when the picture is too big or the atlas is off.
Ref<Texture2D> add(const Ref<Image> &p_image);
// Uploads the pages that took pictures since the last call, one upload each.
void flush();
// A texture of its own holding what p_atlas_texture (from add()) shows.
Ref<Texture2D> make_whole(const Ref<Texture2D> &p_atlas_texture);
void clear();

int page_count();
int upload_count();
// The CPU copy of a page (tests).
Ref<Image> page_image(int p_index);

} // namespace ImageAtlas
} // namespace HtmlUI
