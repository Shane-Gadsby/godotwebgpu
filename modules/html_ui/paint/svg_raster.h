/**************************************************************************/
/*  svg_raster.h                                                          */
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

#include "core/math/rect2.h"
#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "scene/resources/texture.h"

// SVG for html_ui: the intrinsic size of an SVG document, rasterising it at a box's device size (Godot's ThorVG loader), the
// bounded cache of those rasters, and writing an inline <svg> element back out as SVG text with the CSS the page gave it.
// Nothing here draws: paint/display_list_builder.cpp asks for a texture and draws it like any other image.

namespace HtmlUI {

class ResourceGate;
struct StyleResult;

// What the root <svg> element says about its own size.
struct SvgInfo {
	bool valid = false; // a root <svg> start tag was found
	float width = -1.0f; // the width attribute in px; -1 when absent or relative (100%)
	float height = -1.0f;
	bool has_view_box = false;
	Rect2 view_box;
	// The intrinsic ratio (CSS Images 3 5.3): width / height when both are absolute, else the view box's, else 0.
	float ratio = 0.0f;
};

// Reads the root start tag of an SVG document's source.
SvgInfo svg_read_info(const String &p_source);

// The source with its root's width and height set to p_width x p_height px, so a raster at scale 1 is that size. The view box and
// preserveAspectRatio stay, and decide where the drawing sits in that box. When the root has no view box, p_view_box_size
// becomes one (0 0 w h), so the drawing scales with the raster: an SVG image uses the document's own width and height, an
// inline <svg> the size of its CSS box. (0, 0) adds none; (-1, -1) means the root's own width and height.
String svg_with_root_size(const String &p_source, int p_width, int p_height, const Vector2 &p_view_box_size);

// The hash the raster cache looks a source up by (counted in SvgCacheStats::source_hashes).
uint64_t svg_source_hash(const String &p_source);

// The texture of p_source rasterised at p_pixels (clamped to p_max_dimension). Cached by (source, size); null when the source
// does not parse or the build has no SVG support. p_budget_bytes caps what the cache keeps. p_source_hash is svg_source_hash(p_source) when
// the caller has it already (an inline <svg> keeps the hash of its text, a file the hash of its source): 0 works it out.
Ref<Texture2D> svg_raster_texture(const String &p_source, const Vector2i &p_pixels, const Vector2 &p_view_box_size, int p_max_dimension, int64_t p_budget_bytes, uint64_t p_source_hash = 0);
void svg_cache_clear();
struct SvgCacheStats {
	int entries = 0;
	int64_t bytes = 0;
	int64_t rasterisations = 0; // since startup: how many times ThorVG ran
	int64_t serialisations = 0; // since startup: svg_serialize_inline() calls (task 719)
	int64_t source_hashes = 0; // since startup: SVG sources hashed to look a raster up (task 719)
};
SvgCacheStats svg_cache_stats();

// An .svg file named by <img src> or url(): the source text, read through the gate (path check, image count, size), cached.
// Null when it is not an SVG path, is refused or does not read. Cleared by html_ui_clear_image_cache().
struct SvgFile {
	String path;
	String source;
	uint64_t hash = 0; // source.hash64(), for the raster cache
	SvgInfo info;
};
const SvgFile *svg_load_file(const String &p_url, const String &p_base_path, const ResourceGate *p_gate);
bool svg_is_svg_path(const String &p_url); // a path ending in .svg, or a data:image/svg+xml URL
// A data: URL (RFC 2397) taken apart: its media type (lower case, empty when it names none) and its bytes (base64 or percent-encoded).
// False when it is not one or is bigger than 8 MiB.
bool html_ui_decode_data_url(const String &p_url, String &r_mime, Vector<uint8_t> &r_bytes);
void svg_clear_files();

// The SVG text of the inline <svg> element p_node: its subtree, every shape with the fill, stroke, stroke-width and colour the
// cascade computed for it (so `currentColor`, CSS rules, :hover and inherited values all apply), without <style> and scripts.
// A drawing that uses an SVG <clipPath> or <mask> of the document (clip-path: url(#id), mask-image: url(#id)): a p_size rectangle filled
// white, clipped or masked by the element with that id, which is written into the <svg> from where it lives (with what it refers to).
// Rasterised, its alpha is the clip or the mask. Empty when no element of that kind has the id.
String svg_serialize_reference(const Dom &p_dom, const StyleResult &p_styles, const String &p_id, bool p_mask, const Vector2 &p_size);

// The same for an element of another SVG file (`mask-image: url(file.svg#id)`): the file's content goes into the <defs> of a root of our
// own (user space is the p_size box in px, as for the document's own references) and the rectangle is masked by the element. Empty
// when the file has no <mask> (or, for p_mask false, <clipPath>) with that id.
String svg_external_reference(const String &p_source, const String &p_id, bool p_mask, const Vector2 &p_size);

// r_self_contained (when given) says whether the text came from the element's own subtree alone: nothing was pulled in from elsewhere in the
// document by a reference (use, url(#id)), so it changes only when something in or under the element does, and a caller may keep it.
String svg_serialize_inline(const Dom &p_dom, NodeId p_node, const StyleResult &p_styles, bool *r_self_contained = nullptr);

} // namespace HtmlUI
