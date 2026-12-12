/**************************************************************************/
/*  display_list_builder.h                                                */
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

#include "display_list.h"
#include "text_rendering.h"

#include "core/templates/hash_set.h"

class Texture2D;

namespace HtmlUI {

// Everything build_display_list() needs besides the layout tree: the DOM (image sources, focus state, slots) and the base
// path relative `src`/`url()` values resolve against. Both optional: without a DOM, only boxes and text are painted.
struct DisplayListContext {
	const Dom *dom = nullptr;
	String base_path;
	Vector2 viewport_size;
	const class FormControls *forms = nullptr; // forms: paints native form controls (view/form_controls.cpp)
	TextRenderingSettings text_rendering; // which text draws from MSDF glyphs (paint/text_rendering.h)
	const HashMap<NodeId, HashMap<StringName, Variant>> *script_shader_params = nullptr; // HtmlElement.set_shader_parameter values, over the CSS ones
	const HashSet<NodeId> *font_size_animating = nullptr; // elements whose font-size is being animated (StyleEngine::get_font_size_animating())
	const class ResourceGate *gate = nullptr; // which paths and image sizes the page may use (dom/html_limits.h); null: anything
	const struct StyleResult *styles = nullptr; // computed styles: an inline <svg> is written out with its fill, stroke and colour
	const class MediaProvider *media = nullptr; // the textures of <canvas> and <video>
	float raster_scale = 1.0f; // device pixels per CSS px: SVG is rasterised at this scale
};

// The full builder; the two-argument build_display_list() of display_list.h is this with an empty context.
void build_display_list(const LayoutTree &p_tree, const DisplayListContext &p_context, DisplayList &r_list);

// The transform of an element's `transform` property about its transform-origin, in the coordinates its border box p_rect is in.
Transform2D html_ui_build_transform(const ComputedStyle &p_style, const Rect2 &p_rect);

// Loads (and caches, for the life of the process) the Texture2D a url() / src names. Relative urls resolve against
// p_base_path's folder. Returns a null Ref when it does not load.
Ref<Texture2D> html_ui_load_image(const String &p_url, const String &p_base_path, const class ResourceGate *p_gate = nullptr);
void html_ui_clear_image_cache();
// Makes an `src` / url() of the form `scheme://name` (one that contains "://") resolve to p_texture, for images that are not
// files (input glyphs). A null texture forgets the url.
void html_ui_register_image(const String &p_url, const Ref<Texture2D> &p_texture);

// The same for -godot-stylebox (a StyleBox resource) and -godot-material (a ShaderMaterial resource); null when it does not load.
Ref<StyleBox> html_ui_load_stylebox(const String &p_url, const String &p_base_path, const class ResourceGate *p_gate = nullptr);
Ref<ShaderMaterial> html_ui_load_material(const String &p_url, const String &p_base_path, const class ResourceGate *p_gate = nullptr);

// What a texture draws from: a CSS image can be any Texture2D resource. For an AtlasTexture that is its atlas and the region of
// it; every other texture is whole. `size` is the size CSS sees (the texture's own width and height, margin included).
struct ResolvedImage {
	RID rid;
	Vector2 size;
	Rect2 region; // the pixels' rectangle in the texture rid names
	Vector2 offset; // where `region` sits inside the `size` rectangle (an AtlasTexture's margin)
	Ref<Texture2D> texture; // the texture the image was loaded as
	bool is_valid() const { return rid.is_valid() && size.x > 0.0f && size.y > 0.0f; }
};
ResolvedImage html_ui_resolve_image(const Ref<Texture2D> &p_texture);
// A cached texture holding only p_region of p_texture, for drawing a scaled piece without the pixels beside it leaking in.
Ref<Texture2D> html_ui_region_texture(const Ref<Texture2D> &p_texture, const Rect2 &p_region);

} // namespace HtmlUI
