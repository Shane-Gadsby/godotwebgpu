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

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

class Texture2D;

namespace HtmlUI {

enum ImageState : uint8_t;
struct PaintCache;

// One scrollbar of a scroll container as the painter draws it: where its parts are and what they look like. The view works it out
// (view/html_view_scroll.cpp) because it knows the scrollbar style, the styles of the ::-webkit-scrollbar parts and which part the
// pointer is on. A part with no style of its own is drawn as a plain filled box in the colour given.
// The triangle in a button of Chrome's own scrollbar: drawn as rows of whole pixels, as Chrome's is.
struct ScrollbarArrow {
	Rect2 rect; // its bounding box (9 x 5, 6 x 3 on a thin bar; turned for a horizontal bar; smaller on a short bar); zero size draws none
	int tip = 1; // the width of the row at the tip: each row after it is 2 wider
	int sizes[3] = { 0, 0, 0 }; // a bar too short for that: the width of each row, in the order of the bar (size_count of them)
	int size_count = 0;
	int direction = 0; // 0 up, 1 down, 2 left, 3 right
	bool pressed = false; // a pressed arrow loses its base row
	bool thin = false;
	Color color;
};

struct ScrollbarBarVisual {
	bool present = false;
	ScrollbarArrow arrows[2]; // the start button's and the end button's
	bool vertical = true;
	bool overlay = false; // floats over the content: only the thumb is drawn
	Rect2 bar; // the whole bar, buttons included
	Rect2 track; // between the buttons
	Rect2 thumb; // empty (zero size) when the content fits
	Rect2 button_start, button_end; // zero size when the bar has no buttons
	const ComputedStyle *bar_style = nullptr; // ::-webkit-scrollbar, ::-webkit-scrollbar-track, -thumb and -button in their state
	const ComputedStyle *track_style = nullptr;
	const ComputedStyle *thumb_style = nullptr;
	const ComputedStyle *button_start_style = nullptr;
	const ComputedStyle *button_end_style = nullptr;
	Color track_color = Color(0, 0, 0, 0);
	Color thumb_color = Color(0, 0, 0, 0.38f);
	float thumb_radius = 0.0f;
};

struct ScrollbarVisual {
	ScrollbarBarVisual bars[2]; // vertical, horizontal
	Rect2 corner; // where both bars meet; zero size when they do not
	const ComputedStyle *corner_style = nullptr;
	Color corner_color = Color(0, 0, 0, 0);
};

class ScrollbarSource {
public:
	virtual ~ScrollbarSource() {}
	// Fills what to draw for the scroll container p_box (0: the document). False when it draws no scrollbar.
	virtual bool describe(BoxId p_box, ScrollbarVisual &r_visual) = 0;
};

// The find in page matches to paint (view/html_view_find.cpp): by text box, the ranges of its processed text that a match covers, and which
// of them is the current one. Chrome's colours: yellow behind every match, orange behind the current one, the text black.
struct FindRange {
	int32_t start = 0;
	int32_t end = 0;
	bool current = false;
};
struct FindHighlights {
	HashMap<BoxId, Vector<FindRange>> boxes;
};
// What ::search-text and ::search-text:current give a match (find in page): the background (Chrome's yellow and orange when the sheet has none)
// and, where it sets one, the text colour. `node` is the element a match's text belongs to.
Color find_match_background(const struct StyleResult *p_styles, NodeId p_node, bool p_current);
bool find_match_color(const class Dom &p_dom, const struct StyleResult *p_styles, NodeId p_node, bool p_current, Color &r_color);
static const Color FIND_MATCH_COLOR = Color(1.0f, 1.0f, 0.0f, 1.0f);
static const Color FIND_CURRENT_COLOR = Color(1.0f, 150.0f / 255.0f, 50.0f / 255.0f, 1.0f);

// What culling works out per box (the rectangle everything in it paints inside, and whether it is plain enough to trust that), kept by the
// view between builds. It depends on the boxes and their styles alone, so a build that comes only from a scroll can reuse it: a 20,000
// element list spent two thirds of every wheel notch's display list on working it out again (task 203).
struct CullCache {
	LocalVector<Rect2> extent;
	LocalVector<uint8_t> plain;
	LocalVector<uint8_t> stacking; // per box: 0 not asked yet, 1 no stacking context, 2 a stacking context (asked 20,000 times a build on a long list)
	bool valid = false; // extent and plain hold the last build's answer for this tree
	bool stacking_valid = false;
	bool reused = false; // the last build took what the cache held instead of working it out (for the tests)
	// The tree or a style changed: nothing kept is true any more. The view calls this where it changes them, so a layout whose display list
	// was never built (an update that ran out of budget) cannot leave a stale answer for the next one.
	void invalidate() {
		valid = false;
		stacking_valid = false;
	}
};

// Everything build_display_list() needs besides the layout tree: the DOM (image sources, focus state, slots) and the base
// path relative `src`/`url()` values resolve against. Both optional: without a DOM, only boxes and text are painted.
struct DisplayListContext {
	const Dom *dom = nullptr;
	String base_path;
	Vector2 viewport_size;
	const class FormControls *forms = nullptr; // forms: paints native form controls (view/form_controls.cpp)
	TextRenderingSettings text_rendering; // which text draws from MSDF glyphs (paint/text_rendering.h)
	const HashMap<NodeId, HashMap<StringName, Variant>> *script_shader_params = nullptr; // HtmlElement.set_shader_parameter values, over the CSS ones
	ScrollbarSource *scrollbars = nullptr; // how scrollbars look; without it every scroll container gets the plain overlay thumbs
	const HashSet<NodeId> *font_size_animating = nullptr; // elements whose font-size is being animated (StyleEngine::get_font_size_animating())
	const class ResourceGate *gate = nullptr; // which paths and image sizes the page may use (dom/html_limits.h); null: anything
	const struct StyleResult *styles = nullptr; // computed styles: an inline <svg> is written out with its fill, stroke and colour
	const class MediaProvider *media = nullptr; // the textures of <canvas> and <video>
	bool pointer_valid = false; // the pointer is over the view: html_pointer and html_hover of shaders (css_shader.h)
	Vector2 pointer; // where, in the view's coordinates
	float raster_scale = 1.0f; // device pixels per CSS px: SVG is rasterised at this scale
	const struct TextFxFrame *text_fx = nullptr; // the texts with a typewriter or text effects (paint/text_fx_frame.h); null: none
	const FindHighlights *find = nullptr; // find in page matches (HtmlView::find_text()); null: none
	RID parent_viewport; // the viewport the page is drawn into: the pictures of shader() layers (masks, border images) render before it
	uint64_t picture_slot = 0; // what tells this page's pictures from another's (the view)
	const struct MediaEnvironment *media_env = nullptr; // what an <img>'s srcset and sizes are chosen for (layout/image_source.h)
	// A page of at least this many boxes does not paint the plain boxes that are nowhere near the part that can be seen (a long list in
	// a scroll container: only the rows around the scrollport are painted, as the list scrolls the display list follows). 0: never.
	uint32_t cull_min_boxes = 1500;
	PaintCache *paint_cache = nullptr; // the last build's list and what it was made of (see PaintCache); null: every build works out everything
	uint64_t focus_key = 0; // the node that shows a focus ring and its focus state: a change takes every kept subtree back
	CullCache *cull_cache = nullptr; // where what a build works out per box is kept for the next one (while nothing invalidates it); null: worked out each time
};

// What the display list keeps of the last build so that the next one can take the paint of an unchanged small subtree as it was (task 203).
// A box that paints as a unit (paint_atomic()) and holds only a few plain boxes, with nothing flagged dirty in the DOM at or under it and
// the same geometry and context as when it was last painted, gets its ops copied from the last list instead of worked out again: an
// inventory of 500 slots that changes five counts a frame builds seven slots. Only ops that point at nothing outside themselves are kept
// (no images, gradients, layers with materials, outlines), so nothing in a list's tables has to be carried along.
struct PaintCache {
	struct Entry {
		uint64_t sig = 0; // the geometry and identity of the subtree's boxes (Builder::subtree_sig())
		uint64_t ctx = 0; // the layers, clips and visible part the box was painted in
		uint32_t begin = 0; // the ops [begin, end) of `ops`
		uint32_t end = 0;
		bool valid = false;
	};
	LocalVector<Entry> entries; // by BoxId, as the last build left them
	Vector<PaintOp> ops; // the last build's list (it shares the list's buffer, so it costs a reference, not a copy)
	uint64_t epoch = 0; // what the build as a whole depended on (text mode, scale, focus, the tree's full layouts)
	uint32_t reused = 0; // statistics of the last build: subtrees taken from the last list / recorded for the next / ops copied
	uint32_t recorded = 0;
	uint32_t copied_ops = 0;
	bool enabled = true; // the tests turn it off to compare
	bool test_ignore_sig = false; // tests only: a build that does not compare the geometry of the boxes
	bool test_ignore_dirty = false; // tests only: a build that does not look at the dirty bits of the DOM, to show that the checks of the tests can fail
	void invalidate() {
		entries.clear();
		ops.clear();
		epoch = 0;
	}
};

// The full builder; the two-argument build_display_list() of display_list.h is this with an empty context.
void build_display_list(const LayoutTree &p_tree, const DisplayListContext &p_context, DisplayList &r_list);

// The transform of an element's `transform` property about its transform-origin, in the coordinates its border box p_rect is in.
Transform2D html_ui_build_transform(const ComputedStyle &p_style, const Rect2 &p_rect);

// Loads (and caches, for the life of the process) the Texture2D a url() / src names. Relative urls resolve against
// p_base_path's folder. Returns a null Ref when it does not load, or while it is still being decoded (an ImageDecodeScope that is
// asynchronous, paint/image_decode.h): p_state says which of the two.
// p_atlas_ok: the caller draws the picture through html_ui_resolve_image() and may be handed a region of a shared atlas page
// (paint/image_atlas.h); every other caller gets a texture of the picture alone.
Ref<Texture2D> html_ui_load_image(const String &p_url, const String &p_base_path, const class ResourceGate *p_gate = nullptr, enum ImageState *p_state = nullptr, bool p_atlas_ok = false);
void html_ui_clear_image_cache();
// Makes an `src` / url() of the form `scheme://name` (one that contains "://") resolve to p_texture, for images that are not
// files (input glyphs). A null texture forgets the url.
void html_ui_register_image(const String &p_url, const Ref<Texture2D> &p_texture);

// The same for -godot-stylebox (a StyleBox resource) and -godot-material (a ShaderMaterial resource); null when it does not load.
Ref<StyleBox> html_ui_load_stylebox(const String &p_url, const String &p_base_path, const class ResourceGate *p_gate = nullptr);
// The StyleBoxes the display list names are shared, loaded once: a view watches them (their `changed`) and calls this when one changes, so
// that no canvas item drawn from it is reused. The painter keys what it draws from a StyleBox on this counter.
uint64_t html_ui_stylebox_serial();
void html_ui_stylebox_touched();
Ref<ShaderMaterial> html_ui_load_material(const String &p_url, const String &p_base_path, const class ResourceGate *p_gate = nullptr);

// What a texture draws from: a CSS image can be any Texture2D resource. For an AtlasTexture that is its atlas and the region of
// it; every other texture is whole. `size` is the size CSS sees (the texture's own width and height, margin included).
struct ResolvedImage {
	RID rid;
	Vector2 size;
	Rect2 region; // the pixels' rectangle in the texture rid names
	Vector2 offset; // where `region` sits inside the `size` rectangle (an AtlasTexture's margin)
	Vector2 css_size; // the CSS px the image covers when that is not `size` (image-set() picked a denser file, an SVG raster); zero: `size`
	Ref<Texture2D> texture; // the texture the image was loaded as
	bool is_valid() const { return rid.is_valid() && size.x > 0.0f && size.y > 0.0f; }
};
ResolvedImage html_ui_resolve_image(const Ref<Texture2D> &p_texture);
// A cached texture holding only p_region of p_texture, for drawing a scaled piece without the pixels beside it leaking in.
Ref<Texture2D> html_ui_region_texture(const Ref<Texture2D> &p_texture, const Rect2 &p_region);

} // namespace HtmlUI
