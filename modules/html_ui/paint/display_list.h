/**************************************************************************/
/*  display_list.h                                                        */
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

#include "../dom/html_fixed_work.h"
#include "../layout/layout_tree.h"

#include "scene/resources/material.h"
#include "scene/resources/style_box.h"

// The retained display list: built from the LayoutTree in paint order (CSS 2 Appendix E stacking), replayed into the
// HtmlView's canvas items. Owned by the view work package (paint/*.cpp).
// Contract file: changing a declaration here needs the lead's agreement (modules/html_ui/DESIGN.md).

namespace HtmlUI {

// What a float becomes as a Blink LayoutUnit (1/64 px, truncated), for the places that have to round a position to a pixel as Blink
// does: a value that is a multiple of 1/64 in exact arithmetic but a hair under in float (7.296875 held as 7.2968749) must not drop a
// step, hence the epsilon.
static _FORCE_INLINE_ float layout_unit_floor(float p_value) {
	return Math::floor(p_value * 64.0f + 0.001f) / 64.0f;
}

// A box on whole device pixels, as Blink does it (PixelSnappedIntRect): each edge rounded, the size the difference of the rounded edges.
// Position and size go through layout_unit_floor() first, since Blink adds LayoutUnits. A box that snaps to nothing has no size.
static _FORCE_INLINE_ Rect2 snap_box_rect(const Rect2 &p_rect) {
	const float x = layout_unit_floor(p_rect.position.x);
	const float y = layout_unit_floor(p_rect.position.y);
	const float x0 = Math::round(x);
	const float y0 = Math::round(y);
	const float x1 = Math::round(x + layout_unit_floor(p_rect.size.x));
	const float y1 = Math::round(y + layout_unit_floor(p_rect.size.y));
	return Rect2(x0, y0, x1 - x0, y1 - y0);
}

struct RoundedRect {
	Rect2 rect;
	Vector2 radii[4]; // top-left, top-right, bottom-right, bottom-left (x = horizontal, y = vertical)
	bool is_rounded() const;
};

enum PaintOpType : uint8_t {
	PAINT_BOX, // background colour + borders (any style) + radii: the SDF box shader
	PAINT_SHADOW, // outset/inset box-shadow: the SDF shadow shader
	PAINT_GRADIENT, // a gradient layer clipped to a rounded rect: the gradient shader
	PAINT_IMAGE, // a texture (background-image url, <img>), with repeat/size handled by the builder
	PAINT_TEXT, // one TextFragment (shaped RID) with colour, decorations, shadows
	PAINT_PUSH_CLIP, // rounded clip (overflow, border-radius on overflow: hidden)
	PAINT_POP_CLIP,
	PAINT_PUSH_LAYER, // opacity < 1 / transform: a new canvas item (group) with the transform and modulate
	PAINT_POP_LAYER,
	PAINT_SLOT, // an embedded Godot Control (<godot-slot>): the view positions it, nothing is drawn here
	PAINT_OUTLINE,
	PAINT_FOCUS_RING,
	PAINT_STYLEBOX, // a StyleBox (-godot-stylebox) drawn into shape.rect: DisplayList::styleboxes[resource_index]
	PAINT_SHADER_IMAGE, // a shader() image (task 291): shape.rect is one tile, drawn by the canvas_item shader of DisplayList::materials[resource_index] (UV 0..1 across it)
	PAINT_BACKDROP_FILTER, // backdrop-filter: what is behind shape (a rounded rect) is replaced by its filtered self: DisplayList::filters[filter_index]
};

// The fields of a display item that only some kinds use (task 714): a layer's, a stroked or moved text's, a box-shadow's. A plain box, text or
// image op does not carry them (they were 130 of the item's 360 bytes): PaintOp::x() reads them (the defaults when the op has none) and
// PaintOp::xw() makes them for the write.
struct PaintOpExt {
	Shadow shadow; // PAINT_SHADOW
	float opacity = 1.0f; // PAINT_PUSH_LAYER
	Transform2D transform; // PAINT_PUSH_LAYER
	int filter_index = -1; // PAINT_PUSH_LAYER: into DisplayList::filters, a `filter` on the layer's element (or -1). PAINT_BACKDROP_FILTER: its backdrop-filter.
	float ancestor_alpha = 1.0f; // PAINT_PUSH_LAYER: the opacity of the plain opacity layers around it, which a canvas group of its own must not apply twice
	int viewport_index = -1; // PAINT_PUSH_LAYER: into DisplayList::viewports: the layer is drawn into a viewport of its own (see ViewportSpec).
	int polygon_index = -1; // PAINT_PUSH_CLIP: into DisplayList::polygons: the clip is that polygon (shape.rect is its bounds), not a rounded rectangle.
	int mask_index = -1; // PAINT_PUSH_LAYER: into DisplayList::masks: the layer is a canvas group that a mask shader composites (see MaskSpec).
	float stroke_width = 0.0f; // PAINT_TEXT: -webkit-text-stroke-width (centred on the glyph outlines), 0 for none
	Color stroke_color; // PAINT_TEXT
	Vector2 text_shift; // PAINT_TEXT with text_part 3: where the glyphs are moved to
	int glyph_from = 0; // PAINT_TEXT with text_part 1: only the glyphs from this index of the shaped text (the stroke group of one glyph, or of a run of glyphs whose strokes do not touch)
	int glyph_to = -1; // PAINT_TEXT with text_part 1: up to (not including) this glyph; -1 to the end, the ellipsis too
	int fx_begin = -1; // PAINT_TEXT: the fragment's glyphs have each a GlyphFx, fx_count of them from here in DisplayList::glyph_fx (a typewriter or -godot-text-effect, paint/text_fx_frame.h)
	int fx_count = 0;
};

inline const PaintOpExt PAINT_OP_EXT_DEFAULT{};

// Owns a PaintOpExt, or none. A copy of it is a copy of what it holds.
class PaintOpExtRef {
	PaintOpExt *ptr = nullptr;

public:
	PaintOpExtRef() {}
	PaintOpExtRef(const PaintOpExtRef &p_other) {
		if (p_other.ptr) {
			ptr = memnew(PaintOpExt(*p_other.ptr));
		}
	}
	PaintOpExtRef(PaintOpExtRef &&p_other) noexcept :
			ptr(p_other.ptr) {
		p_other.ptr = nullptr;
	}
	PaintOpExtRef &operator=(const PaintOpExtRef &p_other) {
		if (this != &p_other) {
			if (p_other.ptr) {
				if (ptr) {
					*ptr = *p_other.ptr;
				} else {
					ptr = memnew(PaintOpExt(*p_other.ptr));
				}
			} else if (ptr) {
				memdelete(ptr);
				ptr = nullptr;
			}
		}
		return *this;
	}
	PaintOpExtRef &operator=(PaintOpExtRef &&p_other) noexcept {
		if (this != &p_other) {
			if (ptr) {
				memdelete(ptr);
			}
			ptr = p_other.ptr;
			p_other.ptr = nullptr;
		}
		return *this;
	}
	~PaintOpExtRef() {
		if (ptr) {
			memdelete(ptr);
		}
	}
	bool is_set() const { return ptr != nullptr; }
	const PaintOpExt &get() const { return ptr ? *ptr : PAINT_OP_EXT_DEFAULT; }
	PaintOpExt &edit() {
		if (!ptr) {
			ptr = memnew(PaintOpExt);
		}
		return *ptr;
	}
};

struct PaintOp {
	PaintOpType type = PAINT_BOX;
	BoxId box = INVALID_BOX;
	RoundedRect shape;
	Color color = Color(0, 0, 0, 0); // background / text colour / shadow colour (transparent by default: outlines and focus rings fill nothing)
	float border_widths[4] = {};
	Color border_colors[4];
	BorderStyle border_styles[4] = {};
	int gradient_index = -1; // into DisplayList::gradients
	RID texture; // PAINT_IMAGE
	Rect2 src_rect; // PAINT_IMAGE: the texture region in px. PAINT_GRADIENT: the gradient box (one tile), view space.
	uint8_t repeat_flags = 0; // PAINT_GRADIENT: bit 0 repeats the tile in x, bit 1 in y. Added by the view package.
	int resource_index = -1; // PAINT_STYLEBOX: into DisplayList::styleboxes. PAINT_PUSH_LAYER: into DisplayList::materials, or -1 for a plain layer.
	bool clip_uv = false; // PAINT_IMAGE: no sample is taken outside src_rect (an AtlasTexture's filter_clip)
	bool nearest = false; // PAINT_IMAGE: sample with nearest filtering (image-rendering: pixelated | crisp-edges)
	bool silhouette = false; // PAINT_IMAGE: draw the picture's alpha in `color` (rgb and alpha), the picture's own colours left out: one drop-shadow of an <img> (task 548)
	int text_fragment = -1; // PAINT_TEXT: index into the box's text_fragments
	bool stroke_first = false; // PAINT_TEXT: paint-order puts the stroke under the fill
	uint8_t text_part = 0; // PAINT_TEXT: 0 everything; 1 only the stroke (in a canvas group that fades it once, its colour opaque, so that the wedges of its miter joins and the overlaps of its outline do not blend twice); 2 everything but the stroke; 3 only the glyphs, in `color`, moved by text_shift: one drop-shadow of a filtered text box (task 560)
	bool text_msdf = false; // PAINT_TEXT: draw the glyphs from the MSDF twin of their fonts (paint/text_rendering.h)
	bool force_mask = false; // PAINT_PUSH_CLIP: clip with the mask shader even when the shape is a plain rectangle (a scissor cannot follow a rotation).
	mutable uint64_t paint_hash = 0; // what the painter's key of the op was (CanvasPainter::_hash_op()), kept with it so that an op the display list takes from the last build is not hashed again; 0: not worked out
	mutable uint32_t paint_hot = 0; // the painter's replay number at which this op's content last differed from what its box drew before (CanvasPainter::_track_ops()); carried with the op, like paint_hash. 0: not seen to change
	bool group_opacity = false; // PAINT_PUSH_LAYER, opacity < 1 only: the layer is a canvas group drawn once through `opacity` (overlapping items composite before they fade), not a modulate its items inherit.
	PaintOpExtRef ext; // the fields few kinds use (PaintOpExt)

	const PaintOpExt &x() const { return ext.get(); }
	PaintOpExt &xw() { return ext.edit(); }
};

// A -godot-material on an element: its layer (PAINT_PUSH_LAYER with resource_index) is drawn into a canvas group and the shader
// of `material` composites it (the group's picture is the shader's screen_texture). `params` are the CSS values and then the
// script's (HtmlElement.set_shader_parameter) over the uniforms the material resource itself carries.
struct MaterialSpec {
	Ref<ShaderMaterial> material;
	Vector<ShaderParam> params;
	uint64_t params_hash = 0; // what the painter compares to see that the uniforms changed
};

// A `filter` or `backdrop-filter` compiled for the filter shader (paint/filter_effects.cpp). A filter layer is a canvas group whose own
// draw covers `rect` with that shader, which reads the group's picture as screen_texture; a backdrop filter draws `rect` over
// the render target with the same shader reading a copy of it. The shader runs, per output pixel: the colour stages `pre` on every
// sample, a Gaussian blur of `sigma` px (a mip level of the picture and a small kernel, so the cost does not grow with the radius),
// up to four drop shadows, then the colour stages `post`: the stages after the first blur or shadow and the shadows run in the order
// of the list (`ops`), each shadow being cast by everything before it (Chrome's drop-shadow() chain), so a second shadow has a shadow
// of the first. A shadow that is cast by a shadow is the element's picture offset by both and blurred by both, which is how the shader
// takes it (one blur of the picture per set of shadows it passes through, 2^n in all; the blurs are taken as adding in quadrature).
struct FilterSpec {
	static constexpr int MAX_STAGES = 8;
	static constexpr int MAX_SHADOWS = 4;
	static constexpr int MAX_OPS = MAX_STAGES + MAX_SHADOWS;
	static constexpr int OP_STAGE = 16; // an `ops` entry below this is a shadow's index, from here a post stage's (OP_STAGE + index into `stages`)
	int pre_count = 0;
	int post_count = 0;
	float stages[MAX_STAGES * 5 * 4] = {}; // per stage 5 vec4: the rows of a 4x4 colour matrix, then the offset (straight alpha, clamped after each stage)
	float sigma = 0.0f; // px
	int shadow_count = 0;
	float shadow_params[MAX_SHADOWS][4] = {}; // x, y: offset px; z: the shadow's own blur standard deviation px (the element's blur, and the others', come on top)
	Color shadow_color[MAX_SHADOWS];
	int op_count = 0;
	int ops[MAX_OPS] = {}; // what runs after the first picture is taken, in order: a shadow's index, or OP_STAGE + a post stage's index
	Rect2 rect; // what the layer's own draw covers (layer space)
	float radii[4] = {}; // backdrop: the corner radii of the border box, px (top-left, top-right, bottom-right, bottom-left)
	float clip_rect[4] = {}; // filter: the element's own rounded overflow clip (x, y, width, height from `rect`'s corner; width 0: none) and its radii
	float clip_radii[4] = {};
	float strength = 1.0f; // backdrop: how much of the filtered picture replaces the backdrop (the element's own opacity)
	bool backdrop = false;
	bool mipmaps = false; // the picture needs mip levels (a blur of more than a few px)
	uint64_t hash = 0; // everything above
};

// An isolated layer drawn into an offscreen viewport and composited onto what is behind it by the blend shader: mix-blend-mode
// (the blend modes of Compositing 1, against the backdrop of the stacking context), isolation: isolate, and the stacking context of
// something that blends. The content is drawn as it is in the page (layer space, through the canvas items of the layer's node); the
// viewport covers `rect`, and the picture is drawn over `rect` under `transform` with `opacity`. The engine's canvas groups can
// neither nest nor read the render target behind them, which a blend needs, so this is the one layer that does not use one.
//
// A `projected` one is the layer of an element that a 3D transform or a perspective takes out of the plane (CSS Transforms 2): the same
// offscreen picture, drawn as the quad of `matrix` (column-major 4x4, layout coordinates to the coordinates of the layer's parent)
// with the perspective division per pixel, with nothing blended and no copy of the target. `resolution` is how much finer than the
// page the picture is rendered (the projection can enlarge it), `blend` and `transform` are not used.
// One step of a filter list that mixes shaders (url(), shader()) with the CSS functions: a shader and a filter layer each need a canvas
// group, which cannot hold another, so each step but the last draws into a viewport of its own and the next step takes its picture.
struct ViewportStage {
	int filter = -1; // into DisplayList::filters (a run of CSS functions), or
	int material = -1; // into DisplayList::materials (a shader)
	Rect2 rect; // what the step's picture covers, in page coordinates
	uint64_t hash = 0; // the filter's or the material's, to tell the painter that the uniforms changed
};

struct ViewportSpec {
	Rect2 rect;
	Transform2D transform;
	float opacity = 1.0f;
	uint8_t blend = 0; // BlendMode (style/computed_style.h)
	bool projected = false;
	float matrix[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	float resolution = 1.0f;
	// A plane of a 3D rendering context that another plane crosses is cut along the line, and this is one piece of it (task 236): a convex
	// polygon of the plane's own coordinates, z of a vertex 1 when the edge to the next is the plane's own and 0 when it is a cut. The picture
	// is the whole plane's (a piece's rect is only as large as the piece needs); the quad drawn is the polygon.
	Vector<Vector3> piece;
	// The pieces of one plane share one picture (task 366): the first piece has the content and `share_id` (the plane's box, plus one); the
	// others have the same `share_id` and `share_user`, no content of their own, and draw the first one's picture through their polygons.
	uint64_t share_id = 0;
	bool share_user = false;
	// A projected plane whose picture changes only when the display list does (nothing inside plays a video or a Lottie, shows a canvas, or
	// runs a shader that reads TIME or the pointer): the painter renders its viewport once per change (UPDATE_ONCE), not every frame.
	bool is_static = false;
	// A filter of the element whose picture the viewport is (DisplayList::filters, or -1): what is inside the element needs canvas groups
	// of its own (rounded clips, filters, masks), which cannot be inside the filter's canvas group, so the element is drawn here and a filter
	// group of its own takes the viewport's picture as its only content. `inherited` is the opacity of the plain layers around it,
	// which the group takes back from its picture and applies once. `filter_hash` is the filter's hash (a change redraws the group).
	int filter = -1;
	Vector<ViewportStage> stages; // instead of `filter`: the steps of a mixed list, in order; the last is drawn in the page
	float inherited = 1.0f;
	uint64_t filter_hash = 0;
	uint64_t hash = 0; // everything above
};

// A clip-path polygon (or a flattened path()): rings of vertices, each ending on its first vertex and followed by a break
// (x >= 1e30), at most 120 entries in all. Drawn analytically by the mask shader, with edges anti-aliased.
struct PolygonSpec {
	Vector<Vector2> points;
	bool evenodd = false;
	Rect2 bounds;
};

// `mask-image` and friends: the layers of an element's mask, which its layer (a canvas group) is composited through (paint/canvas_painter.cpp,
// the mask shader). Each layer is a gradient or an image placed as a background layer is (a tile in view space, repeating or not,
// inside the layer's mask-clip area) and contributes an alpha or luminance; the layers combine with mask-composite, the last one
// being the bottom. At most MAX_LAYERS count.
struct MaskLayerSpec {
	enum Kind : uint8_t {
		NONE, // `none`: transparent black, which masks everything out of its own layer
		GRADIENT,
		IMAGE,
		ROUNDED, // a clip-path folded into the mask: `clip` is the shape, and the layer intersects the ones below
		POLYGON, // the same for a polygon: DisplayList::polygons[polygon_index]
	};
	Kind kind = NONE;
	int gradient_index = -1; // GRADIENT: into DisplayList::gradients
	int polygon_index = -1; // POLYGON: into DisplayList::polygons
	RID texture; // IMAGE: the texture, and how the image CSS sees maps onto it
	Vector2 image_size;
	Vector2 image_offset;
	Rect2 region;
	Rect2 tile; // one tile, view space
	uint8_t repeat_flags = 0; // bit 0 repeats the tile in x, bit 1 in y
	Vector2 period; // IMAGE: the distance between repeated tiles when it is not the tile's size (mask-repeat: space); 0 where it is
	RoundedRect clip; // the area the layer paints in (mask-clip)
	uint8_t composite = 0; // 0 add, 1 subtract, 2 intersect, 3 exclude
	bool luminance = false; // the mask value is the luminance of the colour times its alpha, not its alpha
};
struct MaskSpec {
	static const int MAX_LAYERS = 8; // of mask-image; a clip-path folded in is a ninth layer (image layers are limited by MAX_TEXTURES)
	static const int MAX_TEXTURES = 4;
	Vector<MaskLayerSpec> layers;
	Rect2 rect; // what the layer's own draw covers: where the mask can let anything through
	uint64_t hash = 0; // everything above
};

// Side tables local to one DisplayChunk. Heap-allocated only when a chunk actually emits a table entry (null on plain box/text chunks).
struct ChunkTables {
	Vector<PolygonSpec> polygons;
	Vector<MaskSpec> masks;
	Vector<Gradient> gradients;
	Vector<Ref<StyleBox>> styleboxes;
	Vector<MaterialSpec> materials;
	Vector<Ref<Texture2D>> textures;
	Vector<FilterSpec> filters;
	Vector<ViewportSpec> viewports;
	Vector<GlyphFx> glyph_fx;
	Vector<Ref<Shader>> shaders;
};

// One entry in a DisplayChunk's ordered stream: either a slice of the chunk's own PaintOps or a child DisplayChunk.
struct ChunkItem {
	enum Kind : uint8_t {
		OPS,
		CHILD,
	};
	Kind kind = OPS;
	uint32_t begin = 0; // OPS: first index in DisplayChunk::ops; CHILD: child chunk's BoxId
	uint32_t end = 0; // OPS: exclusive end index in DisplayChunk::ops; CHILD: unused
};

// Inherited builder state at the entry of a DisplayChunk, kept so the chunk can be rebuilt in place without walking its ancestors.
struct ChunkEnv {
	Transform2D layer_transform;
	Rect2 visible_rect;
	float inherited_alpha = 1.0f;
	int group_depth = 0;
	int real_depth = 0;
	uint8_t parent_box_type = 0;
	bool visible_valid = false;
	bool propagated_bg = false;
	bool isolated = false;

	bool exact_equal(const ChunkEnv &p_o) const {
		return layer_transform == p_o.layer_transform &&
				inherited_alpha == p_o.inherited_alpha &&
				group_depth == p_o.group_depth &&
				real_depth == p_o.real_depth &&
				parent_box_type == p_o.parent_box_type &&
				visible_valid == p_o.visible_valid &&
				(!visible_valid || visible_rect == p_o.visible_rect) &&
				propagated_bg == p_o.propagated_bg &&
				isolated == p_o.isolated;
	}
	bool same_non_scroll(const ChunkEnv &p_o) const {
		return layer_transform.columns[0] == p_o.layer_transform.columns[0] &&
				layer_transform.columns[1] == p_o.layer_transform.columns[1] &&
				inherited_alpha == p_o.inherited_alpha &&
				group_depth == p_o.group_depth &&
				real_depth == p_o.real_depth &&
				parent_box_type == p_o.parent_box_type &&
				visible_valid == p_o.visible_valid &&
				propagated_bg == p_o.propagated_bg &&
				isolated == p_o.isolated;
	}
};

// The ops one box emitted into a chunk, in one phase of the painting order (task 713). A chunk keeps them so that a paint change to a box of it can
// emit the ops of that box again and set them in place, without emitting the other boxes of the chunk again.
struct BoxOpsRange {
	enum Kind : uint8_t {
		OWN, // walk_blocks(): the box's own background, borders, shadows and replaced content
		TEXT, // walk_inline(): the glyphs of a text box
		DECOR, // walk_inline(): the backgrounds and borders of an inline box, line by line
		FIRST_LINE, // walk_inline(): the background of a block's ::first-line
	};
	BoxId box = INVALID_BOX;
	Kind kind = OWN;
	bool outline = false; // the call put an outline in the list that the end of the layer emits: not for setting in place
	uint32_t begin = 0; // first index in DisplayChunk::ops
	uint32_t end = 0; // exclusive
	uint32_t next_of_box = 0xFFFFFFFFu; // the next range of the same box (the index is built when the first patch needs it)
};

// What the builder knew where a chunk's content begins, to set the ops of a box of it again as it would have made them (task 713).
struct ChunkInner {
	Transform2D layer_transform;
	Rect2 visible_rect;
	bool visible_valid = false;
	float inherited_alpha = 1.0f;
	int group_depth = 0;
	int real_depth = 0;
};

// What a chunk keeps for setting things in it in place: the ops of a box, or the scroll layer and scrollbars of its own box (task 713).
struct ChunkPatchData {
	LocalVector<BoxOpsRange> ranges;
	HashMap<BoxId, uint32_t> first_range; // box -> its first range (built when needed; empty until then)
	bool index_built = false;
	bool ranges_bad = false; // the same box was painted twice into the chunk, or by a path ranges do not describe
	bool ranges_ok = false; // the chunk has ranges that a patch can use
	bool has_inner = false;
	ChunkInner inner; // before the scroll layer (and where the content begins when there is none)
	int scroll_op = -1; // the index of the scroll layer's PUSH_LAYER in DisplayChunk::ops, or -1
	uint32_t bars_begin = 0; // the scrollbars the chunk's box emitted: [bars_begin, bars_end) of DisplayChunk::ops
	uint32_t bars_end = 0;
};

// A vector of trivially copyable items that keeps its first N in the object (task 714): a chunk's items are most often one run of ops, which
// then needs no heap block of its own.
template <class T, uint32_t N>
class InlineVec {
	T inline_data[N];
	T *heap = nullptr;
	uint32_t count = 0;
	uint32_t capacity = N;

	T *data() { return heap ? heap : inline_data; }
	const T *data() const { return heap ? heap : inline_data; }

public:
	InlineVec() {}
	InlineVec(const InlineVec &p_other) { *this = p_other; }
	InlineVec &operator=(const InlineVec &p_other) {
		if (this != &p_other) {
			count = 0;
			reserve(p_other.count);
			for (uint32_t i = 0; i < p_other.count; i++) {
				data()[i] = p_other.data()[i];
			}
			count = p_other.count;
		}
		return *this;
	}
	~InlineVec() {
		if (heap) {
			memfree(heap);
		}
	}
	uint32_t size() const { return count; }
	bool is_empty() const { return count == 0; }
	T *ptr() { return data(); }
	const T *ptr() const { return data(); }
	T *ptrw() { return data(); }
	T &operator[](uint32_t p_index) {
		DEV_ASSERT(p_index < count);
		return data()[p_index];
	}
	const T &operator[](uint32_t p_index) const {
		DEV_ASSERT(p_index < count);
		return data()[p_index];
	}
	T *begin() { return data(); }
	T *end() { return data() + count; }
	const T *begin() const { return data(); }
	const T *end() const { return data() + count; }
	T &back() { return data()[count - 1]; }
	const T &back() const { return data()[count - 1]; }
	void clear() { count = 0; }
	void reserve(uint32_t p_size) {
		if (p_size <= capacity) {
			return;
		}
		uint32_t wanted = MAX(p_size, capacity + capacity / 2 + 1);
		T *grown = (T *)memalloc(wanted * sizeof(T));
		for (uint32_t i = 0; i < count; i++) {
			grown[i] = data()[i];
		}
		if (heap) {
			memfree(heap);
		}
		heap = grown;
		capacity = wanted;
	}
	void push_back(const T &p_item) {
		const T copy = p_item;
		if (count == capacity) {
			reserve(count + 1);
		}
		data()[count++] = copy;
	}
	void resize(uint32_t p_size) {
		reserve(p_size);
		for (uint32_t i = count; i < p_size; i++) {
			data()[i] = T();
		}
		count = p_size;
	}
	void remove_at(uint32_t p_index) {
		ERR_FAIL_UNSIGNED_INDEX(p_index, count);
		for (uint32_t i = p_index + 1; i < count; i++) {
			data()[i - 1] = data()[i];
		}
		count--;
	}
	void insert(uint32_t p_index, const T &p_item) {
		ERR_FAIL_UNSIGNED_INDEX(p_index, count + 1);
		const T copy = p_item;
		if (count == capacity) {
			reserve(count + 1);
		}
		for (uint32_t i = count; i > p_index; i--) {
			data()[i] = data()[i - 1];
		}
		data()[p_index] = copy;
		count++;
	}
};

// What the builder worked out of the boxes below a chunk's box (not the box itself), kept with the chunk (task 712, DL-11): the three scans of an
// element's subtree (does it need a group to fade, how far does its picture reach, does a backdrop-filter sit in it) ran again on every rebuild
// of the element, every frame of its own opacity animation among them. The answers depend on the boxes below it alone, so they hold until one
// of those changes (the incremental pass drops them where it learns of a change: Builder::drop_scans_above()). The element's own style is read
// at the time of the question and not kept, except what reaches the boxes below it without a mark of their own (`visibility`, the perspective).
struct ScanUnit {
	Rect2 rect;
	BoxId owner = INVALID_BOX;
};
struct SubtreeScan {
	enum : uint8_t {
		HAVE_OPACITY = 1,
		HAVE_INK = 2,
		HAVE_BACKDROP = 4,
	};
	uint8_t have = 0;
	uint8_t own_visibility = 0; // the chunk's box had this `visibility` when the answers were worked out (text below it inherits it)
	bool own_dirty_ok = true; // a change of the box's own paint leaves the answers true (no pseudo-element box of its own sits below it)
	bool op_overlap = false; // the rectangles of what is painted below it (not its own) overlap, or are too many to look at
	bool op_nesting = false; // something below it needs a canvas group or an offscreen picture of its own
	bool ink_any = false;
	bool backdrop = false;
	NodeId node = INVALID_NODE; // the box this was made for (a box id can come back for another box)
	uint32_t op_visited = 0; // boxes the opacity scan looked at
	Rect2 ink; // the union of the ink of the boxes below it, in the box's coordinates
	LocalVector<ScanUnit> units; // the rectangles of the opacity scan (what the box itself paints is tested against them)
};

// One retained paint unit in DisplayList::chunks (indexed by BoxId; chunk 0 is the document root wrapper).
struct DisplayChunk {
	BoxId box = INVALID_BOX;
	BoxId parent_chunk = INVALID_BOX; // the chunk whose items[] holds CHILD(box), or INVALID_BOX for chunk 0 / unmounted
	uint64_t version = 0; // bumped whenever this chunk's own ops or items are rebuilt
	uint64_t subtree_version = 0; // bumped whenever this chunk or any descendant chunk changes
	uint32_t subtree_ops = 0; // total PaintOps in this chunk plus its mounted child chunks
	uint32_t child_chunk_count = 0; // number of CHILD entries in items[]

	LocalVector<PaintOp> ops;
	InlineVec<ChunkItem, 1> items;
	ChunkTables *tables = nullptr;
	Vector<PaintOp> escaped_outlines; // outlines emitted when !own_outlines, flushed by the enclosing own_outlines chunk

	ChunkPatchData *patch = nullptr; // see ChunkPatchData; null for most chunks
	SubtreeScan *scan = nullptr; // see SubtreeScan; made when the builder first asks the chunk's box a question about its subtree, kept across a rebuild of the chunk
	bool keeps_ranges = false; // a text or a width in it was set in place once: it keeps its box ranges however few its ops, for the next time (Builder::edit_ops_in_place())
	ChunkEnv env;
	Rect2 cull_bounds; // union of cull_extent for plain strict descendants inside this chunk (when culling is active)
	bool has_cull_bounds = false;

	// Classification captured at build time, to spot transitions that affect the parent or enclosing stacking/clip context.
	int was_z = 0;
	bool mounted = false;
	bool was_sc = false;
	bool was_positioned = false;
	bool was_clips = false;
	bool was_fixed = false;
	bool was_top_layer = false;
	bool was_3d_context = false;
	bool was_3d_participant = false;
	bool own_outlines = false;
	bool had_escaped_children = false; // positioned/SC descendant escaped this non-SC chunk to an ancestor context
	bool had_fixed_descendant = false;
	bool sensitive_to_desc_geometry = false; // opacity<1, filter, mask, material, blend, isolation, reflect, projected, 3d
	bool sensitive_to_desc_backdrop = false; // rounded overflow clip (depends on subtree_has_backdrop)
	bool had_backdrop_desc = false; // self or descendant has backdrop-filter
	bool has_shader_image_vis = false; // emit_shader_image tested visible.rect inside this chunk
	bool has_cv_auto_desc = false; // strict descendant had content-visibility: auto
	bool had_culled_desc = false; // strict descendant was culled or cv-auto skipped
	bool can_cull_desc = false; // culling active and a strict descendant was cull_plain
	bool uses_time = false;
	bool uses_pointer = false;
	bool has_shaders = false;
	bool has_styleboxes = false;
	bool has_shader_pictures = false;

	// What this chunk, and every chunk below it, read of the environment it was built in (task 712). The builder keeps a chunk that has chunks
	// below it across a change of that environment (a scroll, a panel that slides or scales, a fade) when nothing below read what changed.
	uint64_t env_serial = 0; // the build that made `env` or last checked it against this chunk's place
	uint64_t env_moved_serial = 0; // the build that kept this chunk for another environment without visiting the chunks below it: their `env` is older
	bool reads_alpha = false; // own ops hold the opacity the layers around pass down (a push-layer's ancestor_alpha, a viewport's)
	bool reads_linear_exact = false; // own: something reads the whole matrix of the layers around, not only its class (a projected layer)
	bool vis_inner = false; // own: a clip or a layer that changes what is visible below it, so the cull bounds are not in the frame of `env`
	bool vis_link_altered = false; // a chunk below it was entered with another visible rectangle than this one was
	bool sub_reads_alpha = false;
	bool sub_reads_linear_exact = false;
	bool sub_vis_unsafe = false; // a shader that reads the pointer, a shader image tested for visibility, content-visibility: auto, or a culled box
	bool sub_vis_altered = false; // vis_inner or vis_link_altered here or below
	bool sub_can_cull = false;
	bool sub_has_cull_bounds = false;
	Rect2 sub_cull_bounds; // the union of cull_bounds here and below

	DisplayChunk() = default;
	~DisplayChunk() {
		if (tables) {
			memdelete(tables);
			tables = nullptr;
		}
		if (patch) {
			memdelete(patch);
			patch = nullptr;
		}
		if (scan) {
			memdelete(scan);
			scan = nullptr;
		}
	}
	DisplayChunk(const DisplayChunk &p_other) {
		*this = p_other;
	}
	DisplayChunk &operator=(const DisplayChunk &p_other) {
		if (this == &p_other) {
			return *this;
		}
		if (tables) {
			memdelete(tables);
			tables = nullptr;
		}
		if (patch) {
			memdelete(patch);
			patch = nullptr;
		}
		box = p_other.box;
		parent_chunk = p_other.parent_chunk;
		version = p_other.version;
		subtree_version = p_other.subtree_version;
		subtree_ops = p_other.subtree_ops;
		child_chunk_count = p_other.child_chunk_count;
		ops = p_other.ops;
		items = p_other.items;
		if (p_other.tables) {
			tables = memnew(ChunkTables(*p_other.tables));
		}
		escaped_outlines = p_other.escaped_outlines;
		if (p_other.patch) {
			patch = memnew(ChunkPatchData(*p_other.patch));
		}
		if (scan) {
			memdelete(scan);
			scan = nullptr;
		}
		if (p_other.scan) {
			scan = memnew(SubtreeScan(*p_other.scan));
		}
		env = p_other.env;
		cull_bounds = p_other.cull_bounds;
		has_cull_bounds = p_other.has_cull_bounds;
		was_z = p_other.was_z;
		mounted = p_other.mounted;
		was_sc = p_other.was_sc;
		was_positioned = p_other.was_positioned;
		was_clips = p_other.was_clips;
		was_fixed = p_other.was_fixed;
		was_top_layer = p_other.was_top_layer;
		was_3d_context = p_other.was_3d_context;
		was_3d_participant = p_other.was_3d_participant;
		own_outlines = p_other.own_outlines;
		had_escaped_children = p_other.had_escaped_children;
		had_fixed_descendant = p_other.had_fixed_descendant;
		sensitive_to_desc_geometry = p_other.sensitive_to_desc_geometry;
		sensitive_to_desc_backdrop = p_other.sensitive_to_desc_backdrop;
		had_backdrop_desc = p_other.had_backdrop_desc;
		has_shader_image_vis = p_other.has_shader_image_vis;
		has_cv_auto_desc = p_other.has_cv_auto_desc;
		had_culled_desc = p_other.had_culled_desc;
		can_cull_desc = p_other.can_cull_desc;
		uses_time = p_other.uses_time;
		uses_pointer = p_other.uses_pointer;
		has_shaders = p_other.has_shaders;
		has_styleboxes = p_other.has_styleboxes;
		has_shader_pictures = p_other.has_shader_pictures;
		env_serial = p_other.env_serial;
		env_moved_serial = p_other.env_moved_serial;
		reads_alpha = p_other.reads_alpha;
		reads_linear_exact = p_other.reads_linear_exact;
		vis_inner = p_other.vis_inner;
		vis_link_altered = p_other.vis_link_altered;
		sub_reads_alpha = p_other.sub_reads_alpha;
		sub_reads_linear_exact = p_other.sub_reads_linear_exact;
		sub_vis_unsafe = p_other.sub_vis_unsafe;
		sub_vis_altered = p_other.sub_vis_altered;
		sub_can_cull = p_other.sub_can_cull;
		sub_has_cull_bounds = p_other.sub_has_cull_bounds;
		sub_cull_bounds = p_other.sub_cull_bounds;
		return *this;
	}
	void reset_content() {
		ops.clear();
		items.clear();
		if (tables) {
			memdelete(tables);
			tables = nullptr;
		}
		escaped_outlines.clear();
		if (patch) {
			memdelete(patch);
			patch = nullptr;
		}
		child_chunk_count = 0;
		subtree_ops = 0;
		cull_bounds = Rect2();
		has_cull_bounds = false;
		had_escaped_children = false;
		had_fixed_descendant = false;
		sensitive_to_desc_geometry = false;
		sensitive_to_desc_backdrop = false;
		had_backdrop_desc = false;
		has_shader_image_vis = false;
		has_cv_auto_desc = false;
		had_culled_desc = false;
		can_cull_desc = false;
		uses_time = false;
		uses_pointer = false;
		has_shaders = false;
		has_styleboxes = false;
		has_shader_pictures = false;
		reads_alpha = false;
		reads_linear_exact = false;
		vis_inner = false;
		vis_link_altered = false;
		sub_reads_alpha = false;
		sub_reads_linear_exact = false;
		sub_vis_unsafe = false;
		sub_vis_altered = false;
		sub_can_cull = false;
		sub_has_cull_bounds = false;
		sub_cull_bounds = Rect2();
	}
	ChunkTables &ensure_tables() {
		if (!tables) {
			tables = memnew(ChunkTables);
		}
		return *tables;
	}
};

struct DisplayList {
	Vector<PaintOp> ops;
	Vector<PolygonSpec> polygons;
	Vector<MaskSpec> masks;
	Vector<Gradient> gradients;
	Vector<Ref<StyleBox>> styleboxes;
	Vector<MaterialSpec> materials;
	Vector<Ref<Texture2D>> textures; // rasters the list's image ops draw (SVG): kept alive as long as the list is
	Vector<FilterSpec> filters;
	Vector<ViewportSpec> viewports;
	Vector<GlyphFx> glyph_fx; // what text effects and a typewriter made of each glyph, for the ops that name a range of it
	Vector<Ref<Shader>> shaders; // the shaders the materials draw with: a view watches them (their `changed`, a reload of the file repaints)
	bool uses_time = false; // a shader reads TIME: a world panel redraws every frame for it
	bool uses_pointer = false; // a shader on the page reads the pointer (html_pointer, html_hover): the view builds the list again when it moves

	// Retained chunk tree (task 397): indexed by BoxId (0 is the document root wrapper; null for non-chunk boxes).
	LocalVector<DisplayChunk *> chunks;
	bool chunks_valid = false;
	bool structure_changed = false; // chunk hierarchy or order changed on the last build
	bool has_scans = false; // some chunk may hold a SubtreeScan; until one does, a change has none to drop on the way up (task 998)
	LocalVector<BoxId> changed_chunks; // chunks rebuilt on the last build
	// Childless chunks that took the place of another in the same parent on the last build, one after the other: not a change of structure.
	struct SwappedChunk {
		BoxId gone = INVALID_BOX;
		BoxId came = INVALID_BOX;
	};
	LocalVector<SwappedChunk> swapped_chunks;
	uint64_t next_chunk_version = 1;
	uint64_t build_serial = 0; // incremented on every build_display_list() so CanvasPainter can skip unchanged lists in O(1)
	uint32_t total_ops = 0;
	uint32_t chunks_total = 0;
	uint32_t chunks_using_time = 0;
	uint32_t chunks_using_pointer = 0;
	uint32_t chunks_with_shaders = 0;
	uint32_t chunks_with_styleboxes = 0;
	// The sum of what the chunks that hold styleboxes or shaders give the view to watch (task 720, DL-25): the view looks for the ones to
	// watch only when this is not what it saw last, not after every build.
	uint64_t watch_serial = 0;
	bool has_shader_pictures = false;
	bool prev_had_blend = false;
	bool prev_cull_on = false;
	BoxId prev_root_box = INVALID_BOX;
	BoxId prev_propagated_bg_box = INVALID_BOX;
	LocalVector<BoxId> prev_fixed_list;
	LocalVector<BoxId> prev_top_layer;
	bool prev_layer_active = false; // the page was clipped to the view by a clip of its own (LayoutTree::layer_active), not by the view
	HashMap<NodeId, LocalVector<BoxId>> extra_node_chunks; // pseudo/secondary chunks keyed by DOM NodeId
	mutable bool flat_dirty = false;

	DisplayList() = default;
	~DisplayList() { clear_chunks(); }
	DisplayList(const DisplayList &p_other) { *this = p_other; }
	DisplayList &operator=(const DisplayList &p_other);
	DisplayList(DisplayList &&p_other) noexcept;
	DisplayList &operator=(DisplayList &&p_other) noexcept;

	void ensure_flat() const;
	void _materialize_flat();
	void collect_shaders(Vector<Ref<Shader>> &r_out) const;
	void collect_styleboxes(Vector<Ref<StyleBox>> &r_out) const;
	uint32_t get_op_count() const { return chunks_valid ? total_ops : (uint32_t)ops.size(); }

	void clear_flat() {
		shaders.clear();
		ops.clear();
		gradients.clear();
		styleboxes.clear();
		materials.clear();
		textures.clear();
		filters.clear();
		viewports.clear();
		polygons.clear();
		masks.clear();
		glyph_fx.clear();
	}
	void clear_chunks() {
		for (uint32_t i = 0; i < chunks.size(); i++) {
			if (chunks[i]) {
				memdelete(chunks[i]);
			}
		}
		chunks.clear();
		chunks_valid = false;
		structure_changed = false;
		has_scans = false;
		changed_chunks.clear();
		swapped_chunks.clear();
		total_ops = 0;
		chunks_total = 0;
		chunks_using_time = 0;
		chunks_using_pointer = 0;
		chunks_with_shaders = 0;
		chunks_with_styleboxes = 0;
		watch_serial = 0;
		has_shader_pictures = false;
		prev_had_blend = false;
		prev_cull_on = false;
		prev_root_box = INVALID_BOX;
		prev_propagated_bg_box = INVALID_BOX;
		prev_fixed_list.clear();
		prev_top_layer.clear();
		prev_layer_active = false;
		extra_node_chunks.clear();
		flat_dirty = false;
	}
	void clear() {
		uses_pointer = false;
		uses_time = false;
		clear_flat();
		clear_chunks();
		build_serial++;
	}
};

void build_display_list(const LayoutTree &p_tree, DisplayList &r_list); // paint/display_list_builder.cpp

} // namespace HtmlUI
