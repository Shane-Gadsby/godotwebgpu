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
#include "paint_rebuild.h"
#include "text_rendering.h"

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

class Texture2D;
class HtmlElementDraw;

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
// The background of selected page text where a page's ::selection sets none.
static const Color SELECTION_COLOR = Color(0.2f, 0.4f, 0.82f, 0.38f);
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
	uint64_t fx_hash = 0; // which boxes' text a text effect moves (those are not plain for culling): what the arrays above were worked out with
	// The tree or a style changed: nothing kept is true any more. The view calls this where it changes them, so a layout whose display list
	// was never built (an update that ran out of budget) cannot leave a stale answer for the next one.
	void invalidate() {
		valid = false;
		stacking_valid = false;
	}
};

// What HtmlElement.set_shader_parameter() set on one element. A node's slot is given to another element once its own is destroyed, so the
// generation says whose these are (as HtmlElementDraw does for on_draw()).
struct ScriptShaderParams {
	uint32_t node_generation = 0;
	HashMap<StringName, Variant> values;
};

// Everything build_display_list() needs besides the layout tree: the DOM (image sources, focus state, slots) and the base
// path relative `src`/`url()` values resolve against. Both optional: without a DOM, only boxes and text are painted.
struct DisplayListContext {
	const Dom *dom = nullptr;
	String base_path;
	Vector2 viewport_size;
	const class FormControls *forms = nullptr; // forms: paints native form controls (view/form_controls.cpp)
	TextRenderingSettings text_rendering; // which text draws from MSDF glyphs (paint/text_rendering.h)
	const HashMap<NodeId, ScriptShaderParams> *script_shader_params = nullptr; // HtmlElement.set_shader_parameter values, over the CSS ones
	ScrollbarSource *scrollbars = nullptr; // how scrollbars look; without it every scroll container gets the plain overlay thumbs
	const HashSet<NodeId> *font_size_animating = nullptr; // elements whose font-size is being animated (StyleEngine::get_font_size_animating())
	const class ResourceGate *gate = nullptr; // which paths and image sizes the page may use (dom/html_limits.h); null: anything
	const struct StyleResult *styles = nullptr; // computed styles: an inline <svg> is written out with its fill, stroke and colour
	const class MediaProvider *media = nullptr; // the textures of <canvas> and <video>
	const HashMap<NodeId, Ref<HtmlElementDraw>> *element_draws = nullptr; // HtmlElement.on_draw(): what a script draws in an element (paint/element_draw.h)
	bool pointer_valid = false; // the pointer is over the view: html_pointer and html_hover of shaders (css_shader.h)
	Vector2 pointer; // where, in the view's coordinates
	float raster_scale = 1.0f; // device pixels per CSS px: SVG is rasterised at this scale
	const struct TextFxFrame *text_fx = nullptr; // the texts with a typewriter or text effects (paint/text_fx_frame.h); null: none
	const FindHighlights *find = nullptr; // find in page matches (HtmlView::find_text()); null: none
	const FindHighlights *selection = nullptr; // the page text selected by touch (view/html_view_touch_selection.cpp); null: none
	RID parent_viewport; // the viewport the page is drawn into: the pictures of shader() layers (masks, border images) render before it
	uint64_t picture_slot = 0; // what tells this page's pictures from another's (the view)
	const struct MediaEnvironment *media_env = nullptr; // what an <img>'s srcset and sizes are chosen for (layout/image_source.h)
	// A page of at least this many boxes does not paint the plain boxes that are nowhere near the part that can be seen (a long list in
	// a scroll container: only the rows around the scrollport are painted, as the list scrolls the display list follows). 0: never.
	uint32_t cull_min_boxes = 1500;
	PaintCache *paint_cache = nullptr; // the last build's list and what it was made of (see PaintCache); null: every build works out everything
	uint64_t focus_key = 0; // the node that shows a focus ring and its focus state: a change invalidates the old and new focused chunks
	CullCache *cull_cache = nullptr; // where what a build works out per box is kept for the next one (while nothing invalidates it); null: worked out each time
	bool retain_chunks = false; // keep the display list in DisplayList::chunks and flatten lazily via DisplayList::ensure_flat()
	const LocalVector<BoxId> *scrolled_boxes = nullptr; // scroll containers whose scroll offset or scrollbar state changed since the last build
};

// Retained display-list cache state and statistics across builds (task 397).
// The display list itself keeps the chunk tree in DisplayList::chunks; PaintCache holds the build epoch, focus/pointer
// state, test switches and per-build statistics.
struct PaintCache {
	uint64_t epoch = 0; // what the build as a whole depended on (text mode, scale, viewport, full layouts, stylebox serial)
	uint32_t prev_viewport_key = 0xFFFFFFFF; // the viewport's size the last build was made for (a resize builds the root again, task 687): see viewport_key()
	NodeId prev_focus_node = INVALID_NODE; // (before the 8 byte members, so that no word is lost to padding)
	uint64_t prev_focus_key = 0;
	Vector2 prev_pointer;
	uint32_t reused = 0; // chunks kept unchanged from the last build
	uint32_t recorded = 0; // chunks built (full rebuild) or total mounted chunks
	uint32_t copied_ops = 0; // ops inside kept chunks
	uint32_t chunks_total = 0; // total mounted chunks after the last build
	uint32_t chunks_rebuilt = 0; // chunks rebuilt on the last build
	uint32_t patched_builds = 0; // builds of texts and widths the layout set in place that went straight to their chunks, since the view was made (task 1008)
	uint32_t chunks_patched = 0; // chunks whose layer transform alone was set in place on the last build (an element that only moved)
	uint32_t chunks_kept = 0; // chunks kept without rebuilding on the last build
	uint32_t ops_rebuilt = 0; // PaintOps emitted by rebuilt chunks on the last build
	bool full_rebuild = true; // whether the last build took the full chunk-tree path
	// The flags together, so that they take one word (a view carries this struct whether it uses it or not).
	bool prev_pointer_valid = false;
	bool enabled = true; // the tests turn it off to compare against a fresh build
	bool test_ignore_sig = false; // tests only: skip LayoutTree::damage invalidation to show tests can fail
	bool test_ignore_dirty = false; // tests only: skip DOM dirty_paint_self invalidation to show tests can fail
	bool test_exact_env_only = false; // tests only: keep a chunk only for the exact environment it was built in, as before task 712
	bool test_viewport_epoch = false; // tests only: a resize builds the whole list again, as before task 687
	bool test_no_patch = false; // tests only: paint a chunk again whole for a change to some of its boxes or to its scroll offset, as before task 713
	uint8_t last_rebuild = PAINT_REBUILD_NONE; // why the last build started over (PaintRebuildReason); NONE: it patched the last list
	// Builds since the view was made, by PaintRebuildReason: [NONE] patched the last list, the others started over for that reason (task 620).
	// Sized by the first build, so a view that never builds holds nothing.
	Vector<uint32_t> rebuild_counts;
	void count_rebuild(PaintRebuildReason p_reason) {
		last_rebuild = p_reason;
		if (rebuild_counts.is_empty()) {
			rebuild_counts.resize(PAINT_REBUILD_COUNT);
			rebuild_counts.fill(0);
		}
		rebuild_counts.write[p_reason]++;
	}
	// What the last build showed of the typewriter, the text effects, find and a touch selection in each text box (a signature of it), and the
	// boxes it isolated for a blending descendant: the next build paints again the boxes whose answer is not the same (task 622).
	HashMap<BoxId, uint64_t> prev_fx_sig;
	LocalVector<BoxId> prev_isolated;
	uint32_t fx_boxes_changed = 0; // boxes of the last incremental build whose text effects, find or selection had changed
	uint32_t isolation_changed = 0; // boxes of the last incremental build whose isolation for a blend had changed
	uint32_t pointer_chunks_changed = 0; // chunks of the last incremental build painted again because the pointer moved under a shader that reads it (task 711)
	// The text of each inline <svg> the builds wrote out, with its hash, by element (task 719): good until the DOM's content changes or a
	// style on the element or under it does (the builder drops what is on the DOM's dirty list), and never for one that pulled in something
	// from elsewhere in the document.
	struct SvgText {
		String text;
		uint64_t hash = 0;
		uint64_t content_version = 0; // Dom::get_content_version() when it was written: any change to the DOM's content drops it
		uint32_t generation = 0;
	};
	HashMap<NodeId, SvgText> svg_texts;
	uint32_t env_reused = 0; // chunks of the last incremental build kept for an environment other than the one they were built in (task 712)
	static inline uint32_t backdrop_walks = 0; // subtree_has_backdrop() walks of boxes since the cache was made (a page with no backdrop-filter makes none)
	static inline bool test_old_moved_patch = false; // tests only: patch the layer of a moved element only when it is a leaf box on a page that does not cull, as before task 724 (DL-7)
	// Task 712 (DL-11): the scans of the boxes below an element (opacity, ink bounds, backdrop) are kept with its chunk. `subtree_scans` counts the walks made
	// and `scan_hits` the questions answered from what was kept; the switches below are for the tests (the old way asks again every time; the check
	// works the answer out again on each hit and counts the ones that differ, which must stay 0). `box_visits` counts the boxes those walks looked at,
	// `collect_visits` those of the walks that find the positioned boxes of a stacking context or a clip (DL-17).
	static inline uint32_t subtree_scans = 0;
	static inline uint32_t scan_hits = 0;
	static inline uint32_t scan_box_visits = 0;
	static inline uint32_t scan_mismatches = 0;
	static inline uint32_t collect_visits = 0;
	static inline bool test_no_scan_cache = false;
	static inline bool test_check_scans = false;
	static inline bool test_no_scan_drop = false; // tests only: what is kept is never dropped, to show that the tests see a stale answer
	static inline bool test_old_collect = false; // tests only: every clip's region is walked by the owners above it, as before task 712 (DL-17)
	uint32_t box_patches = 0; // chunks of the last incremental build whose ops of a few boxes were set in place (task 713)
	uint32_t scroll_patches = 0; // chunks of the last incremental build whose scroll layer and scrollbars were set in place (task 713)
	uint32_t ops_patched = 0; // PaintOps emitted again by those patches
	void invalidate() {
		svg_texts.clear();
		epoch = 0;
		prev_focus_key = 0;
		prev_focus_node = INVALID_NODE;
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
// Tests: how many follow-up rounds an incremental paint pass runs before it gives up and records the whole list (3 by default).
void html_ui_set_follow_up_rounds_for_test(int p_rounds);
// Tests: how many ops a chunk has to hold for a change to one box of it to be set in place rather than the chunk painted again (24 by default; task 713).
void html_ui_set_patch_min_ops_for_test(int p_ops);
// Task 720 (DL-26): how many glyph outlines a translucent text stroke has fetched from the text server (a glyph asked for again is a lookup),
// and, for tests, that lookup turned off.
uint64_t html_ui_glyph_contour_fetches();
// Task 720 (DL-25): how many times the whole chunk tree was walked to collect styleboxes or shaders.
uint64_t html_ui_collect_walks();
void html_ui_set_glyph_outline_cache_for_test(bool p_enabled);
// The image cache (task 617). A picture is loaded again when its file changed on disk (looked at once a second, the file's modified
// times and length), and one that was missing when the file turns up. A picture no view draws any more is dropped, least recently used
// first, once the cached pictures are over html_ui/images/cache_megabytes. html_ui_forget_image() drops one by its cache key
// (ImageDecode::key_for()): every view that uses it lays out and paints it again, loading the file afresh.
void html_ui_forget_image(const String &p_key);
// Looks at a few of the files the cache holds (a throttled sweep, from the frame of each view): the changed ones are forgotten.
void html_ui_images_refresh(uint64_t p_now_usec = 0); // p_now_usec: the clock, when the caller has just read it
// Tests: the byte budget (below zero: the project setting), how often a file is looked at (msec; below zero: never), and what is cached.
void html_ui_set_image_cache_budget(int64_t p_bytes);
void html_ui_set_image_recheck_msec(int64_t p_msec);
void html_ui_image_cache_stats(int &r_pictures, uint64_t &r_bytes);
bool html_ui_image_is_cached(const String &p_key);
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
	bool clip_region = false; // an AtlasTexture's filter_clip: what is beside the region in the atlas never shows at its edges
	bool is_valid() const { return rid.is_valid() && size.x > 0.0f && size.y > 0.0f; }
};
ResolvedImage html_ui_resolve_image(const Ref<Texture2D> &p_texture);
// A cached texture holding only p_region of p_texture, for drawing a scaled piece without the pixels beside it leaking in.
Ref<Texture2D> html_ui_region_texture(const Ref<Texture2D> &p_texture, const Rect2 &p_region);

} // namespace HtmlUI
