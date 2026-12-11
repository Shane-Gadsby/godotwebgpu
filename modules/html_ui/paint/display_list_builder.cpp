/**************************************************************************/
/*  display_list_builder.cpp                                              */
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

#include "display_list_builder.h"

#include "../view/form_controls.h"

#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/templates/local_vector.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/texture.h"

namespace HtmlUI {

bool RoundedRect::is_rounded() const {
	for (int i = 0; i < 4; i++) {
		if (radii[i].x > 0.0f && radii[i].y > 0.0f) {
			return true;
		}
	}
	return false;
}

// ---- Images ----

static HashMap<String, Ref<Texture2D>> &image_cache() {
	static HashMap<String, Ref<Texture2D>> cache;
	return cache;
}

void html_ui_clear_image_cache() {
	image_cache().clear();
}

static String resolve_url(const String &p_url, const String &p_base_path) {
	String url = p_url.strip_edges();
	if (url.is_empty() || url.begins_with("data:") || url.begins_with("http:") || url.begins_with("https:")) {
		return String();
	}
	if (url.contains("://") || url.begins_with("/")) {
		return url;
	}
	if (p_base_path.is_empty()) {
		return url;
	}
	return p_base_path.get_base_dir().path_join(url).simplify_path();
}

Ref<Texture2D> html_ui_load_image(const String &p_url, const String &p_base_path) {
	const String path = resolve_url(p_url, p_base_path);
	if (path.is_empty()) {
		return Ref<Texture2D>();
	}
	HashMap<String, Ref<Texture2D>> &cache = image_cache();
	HashMap<String, Ref<Texture2D>>::Iterator it = cache.find(path);
	if (it) {
		return it->value;
	}
	Ref<Texture2D> tex;
	if (ResourceLoader::exists(path)) {
		tex = ResourceLoader::load(path, "Texture2D");
	}
	if (tex.is_null()) {
		// Unimported image files next to the document (or no resource loader for the path): read the bytes directly.
		Ref<Image> img = Image::load_from_file(path);
		if (img.is_valid() && !img->is_empty()) {
			tex = ImageTexture::create_from_image(img);
		}
	}
	cache[path] = tex; // A failed load is cached as null so a missing file does not hit the disk every repaint.
	return tex;
}

// ---- Geometry helpers ----

static RoundedRect make_border_shape(const Box &p_box, const ComputedStyle &p_style) {
	RoundedRect shape;
	shape.rect = p_box.border_rect;
	const float w = shape.rect.size.x, h = shape.rect.size.y;
	for (int i = 0; i < 4; i++) {
		shape.radii[i] = Vector2(MAX(p_style.border_radius[i].horizontal.resolve(w), 0.0f), MAX(p_style.border_radius[i].vertical.resolve(h), 0.0f));
	}
	// CSS Backgrounds 3 section 5.5: when adjacent radii overflow a side, all radii scale down together.
	float f = 1.0f;
	const float top = shape.radii[0].x + shape.radii[1].x;
	const float bottom = shape.radii[3].x + shape.radii[2].x;
	const float left = shape.radii[0].y + shape.radii[3].y;
	const float right = shape.radii[1].y + shape.radii[2].y;
	if (top > w && top > 0.0f) {
		f = MIN(f, w / top);
	}
	if (bottom > w && bottom > 0.0f) {
		f = MIN(f, w / bottom);
	}
	if (left > h && left > 0.0f) {
		f = MIN(f, h / left);
	}
	if (right > h && right > 0.0f) {
		f = MIN(f, h / right);
	}
	if (f < 1.0f) {
		for (int i = 0; i < 4; i++) {
			shape.radii[i] *= f;
		}
	}
	return shape;
}

// The shape inset by edge sizes (top, right, bottom, left): the padding edge for the border widths, then the content edge.
static RoundedRect inset_shape(const RoundedRect &p_shape, const EdgeSizes &p_edges) {
	RoundedRect r;
	r.rect = Rect2(p_shape.rect.position + Vector2(p_edges.left, p_edges.top), p_shape.rect.size - Vector2(p_edges.left + p_edges.right, p_edges.top + p_edges.bottom));
	if (r.rect.size.x < 0.0f) {
		r.rect.size.x = 0.0f;
	}
	if (r.rect.size.y < 0.0f) {
		r.rect.size.y = 0.0f;
	}
	r.radii[0] = Vector2(MAX(p_shape.radii[0].x - p_edges.left, 0.0f), MAX(p_shape.radii[0].y - p_edges.top, 0.0f));
	r.radii[1] = Vector2(MAX(p_shape.radii[1].x - p_edges.right, 0.0f), MAX(p_shape.radii[1].y - p_edges.top, 0.0f));
	r.radii[2] = Vector2(MAX(p_shape.radii[2].x - p_edges.right, 0.0f), MAX(p_shape.radii[2].y - p_edges.bottom, 0.0f));
	r.radii[3] = Vector2(MAX(p_shape.radii[3].x - p_edges.left, 0.0f), MAX(p_shape.radii[3].y - p_edges.bottom, 0.0f));
	return r;
}

static RoundedRect grow_shape(const RoundedRect &p_shape, float p_amount) {
	RoundedRect r;
	r.rect = p_shape.rect.grow(p_amount);
	for (int i = 0; i < 4; i++) {
		const Vector2 v = p_shape.radii[i];
		r.radii[i] = (v.x > 0.0f && v.y > 0.0f) ? Vector2(MAX(v.x + p_amount, 0.0f), MAX(v.y + p_amount, 0.0f)) : Vector2();
	}
	return r;
}

static Transform2D build_transform(const ComputedStyle &p_style, const Rect2 &p_rect) {
	Transform2D m;
	for (const TransformFunction &fn : p_style.transform) {
		Transform2D t;
		switch (fn.kind) {
			case TransformFunction::TRANSLATE:
				t.columns[2] = Vector2(fn.args[0].resolve(p_rect.size.x), fn.args[1].resolve(p_rect.size.y));
				break;
			case TransformFunction::SCALE:
				t.scale(Vector2(fn.args[0].px, fn.args[1].px));
				break;
			case TransformFunction::ROTATE:
				t.set_rotation(Math::deg_to_rad(fn.args[0].px));
				break;
			case TransformFunction::SKEW:
				t.columns[1].x = Math::tan(Math::deg_to_rad(fn.args[0].px));
				t.columns[0].y = Math::tan(Math::deg_to_rad(fn.args[1].px));
				break;
			case TransformFunction::MATRIX:
				t = Transform2D(Vector2(fn.matrix[0], fn.matrix[1]), Vector2(fn.matrix[2], fn.matrix[3]), Vector2(fn.matrix[4], fn.matrix[5]));
				break;
		}
		m = m * t;
	}
	const Vector2 origin = p_rect.position + Vector2(p_style.transform_origin[0].resolve(p_rect.size.x), p_style.transform_origin[1].resolve(p_rect.size.y));
	Transform2D to_origin;
	to_origin.columns[2] = origin;
	Transform2D from_origin;
	from_origin.columns[2] = -origin;
	return to_origin * m * from_origin;
}

// ---- The builder ----

class Builder {
	const LayoutTree &tree;
	const DisplayListContext &ctx;
	DisplayList &out;
	const Dom *dom;

	BoxId propagated_bg_box = INVALID_BOX; // The box whose background went to the canvas.
	BoxId root_box = INVALID_BOX;

	struct Collected {
		BoxId box = INVALID_BOX;
		int z = 0;
		int seq = 0;
	};
	struct Lists {
		LocalVector<Collected> neg, zero, pos;
		int seq = 0;
	};
	struct ByZ {
		bool operator()(const Collected &a, const Collected &b) const { return a.z != b.z ? a.z < b.z : a.seq < b.seq; }
	};
	LocalVector<BoxId> fixed_list;
	// The transform of the layers the painting is inside of (a layer's transform is relative to its parent layer).
	Transform2D layer_transform;
	LocalVector<Transform2D> layer_transforms;
	// The part of the page that can be seen at this point of the painting, in the coordinates of the boxes' border rects: the
	// viewport, cut by every clip and moved by every scroll layer around the box being painted. It stays valid only while the
	// layers are plain translations. Painting an off-screen box with content-visibility: auto is skipped against it.
	struct Visible {
		Rect2 rect;
		bool valid = false;
	};
	Visible visible;
	LocalVector<Visible> visible_stack;
	static constexpr float VISIBLE_MARGIN = 256.0f; // Shadows, outlines and sub-pixel slack of a box that is just off screen.
	// Outlines found while painting a context, drawn after it (CSS 2 Appendix E step 10).
	Vector<PaintOp> outline_ops;

	const Box &box(BoxId p_id) const { return tree.boxes[p_id]; }
	const ComputedStyle *style(BoxId p_id) const { return tree.boxes[p_id].style; }

	// A text run shares its parent's ComputedStyle, so the parent's position, opacity, transform and overflow must never
	// make the run itself positioned, a stacking context or a clip: it would then be painted as its own (empty) atomic and
	// the text would vanish (a button with an animated opacity or transform showed no label).
	bool is_positioned(BoxId p_id) const {
		const ComputedStyle *st = style(p_id);
		return st && box(p_id).type != BOX_TEXT && st->position != POSITION_STATIC;
	}
	bool parent_is_flex_or_grid(BoxId p_id) const {
		const BoxId p = box(p_id).parent;
		return p != INVALID_BOX && (box(p).type == BOX_FLEX || box(p).type == BOX_GRID);
	}
	bool is_stacking_context(BoxId p_id) const {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || b.anonymous || b.type == BOX_TEXT) {
			return false;
		}
		if (p_id == root_box) {
			return true;
		}
		if (st->position == POSITION_FIXED || st->position == POSITION_STICKY) {
			return true;
		}
		if (st->position != POSITION_STATIC && !st->z_index_auto) {
			return true;
		}
		if (st->opacity < 1.0f || !st->transform.is_empty()) {
			return true;
		}
		if (!st->z_index_auto && parent_is_flex_or_grid(p_id)) {
			return true;
		}
		return false;
	}
	bool clips(BoxId p_id) const {
		const ComputedStyle *st = style(p_id);
		return st && !box(p_id).anonymous && box(p_id).type != BOX_TEXT && (st->overflow_x != OVERFLOW_VISIBLE || st->overflow_y != OVERFLOW_VISIBLE || st->content_visibility != CONTENT_VISIBILITY_VISIBLE);
	}
	bool is_atomic(BoxId p_id) const {
		const Box &b = box(p_id);
		if (b.type == BOX_FLEX || b.type == BOX_GRID || b.type == BOX_REPLACED) {
			return true;
		}
		if (b.type == BOX_BLOCK_CONTAINER && b.inline_level && !b.anonymous) {
			return true;
		}
		return clips(p_id) || parent_is_flex_or_grid(p_id);
	}
	int z_of(BoxId p_id) const {
		const ComputedStyle *st = style(p_id);
		return (st && !st->z_index_auto) ? st->z_index : 0;
	}
	bool is_descendant_or_self(BoxId p_box, BoxId p_ancestor) const {
		while (p_box != INVALID_BOX) {
			if (p_box == p_ancestor) {
				return true;
			}
			p_box = box(p_box).parent;
		}
		return false;
	}
	// May a clip-only context claim p_box? Absolutely positioned boxes escape a clip unless their containing block is inside.
	bool clip_claims(BoxId p_clip, BoxId p_box) const {
		const ComputedStyle *st = style(p_box);
		if (st && st->position == POSITION_ABSOLUTE) {
			const BoxId cb = box(p_box).containing_block;
			return cb == INVALID_BOX || is_descendant_or_self(cb, p_clip);
		}
		return true;
	}

	// ---- Emission primitives ----

	void emit(const PaintOp &p_op) { out.ops.push_back(p_op); }

	void emit_simple(PaintOpType p_type, BoxId p_box = INVALID_BOX) {
		if (p_type == PAINT_POP_LAYER && !layer_transforms.is_empty()) {
			layer_transform = layer_transforms[layer_transforms.size() - 1];
			layer_transforms.remove_at(layer_transforms.size() - 1);
		}
		if ((p_type == PAINT_POP_LAYER || p_type == PAINT_POP_CLIP) && !visible_stack.is_empty()) {
			visible = visible_stack[visible_stack.size() - 1];
			visible_stack.remove_at(visible_stack.size() - 1);
		}
		PaintOp op;
		op.type = p_type;
		op.box = p_box;
		emit(op);
	}

	void push_clip(const RoundedRect &p_shape, BoxId p_box) {
		PaintOp op;
		op.type = PAINT_PUSH_CLIP;
		op.box = p_box;
		op.shape = p_shape;
		emit(op);
		visible_stack.push_back(visible);
		if (visible.valid) {
			visible.rect = visible.rect.intersection(p_shape.rect);
		}
	}

	void push_layer(BoxId p_box, float p_opacity, const Transform2D &p_transform) {
		PaintOp op;
		op.type = PAINT_PUSH_LAYER;
		op.box = p_box;
		op.opacity = p_opacity;
		op.transform = p_transform;
		emit(op);
		layer_transforms.push_back(layer_transform);
		layer_transform = layer_transform * p_transform;
		visible_stack.push_back(visible);
		if (visible.valid) {
			if (p_transform.columns[0] == Vector2(1, 0) && p_transform.columns[1] == Vector2(0, 1)) {
				visible.rect.position -= p_transform.columns[2];
			} else {
				visible.valid = false;
			}
		}
	}

	// Whether a font-size transition or animation is running on the element of this box or one above it.
	bool font_size_is_animating(BoxId p_id) const {
		if (!ctx.font_size_animating || ctx.font_size_animating->is_empty()) {
			return false;
		}
		for (BoxId b = p_id; b != INVALID_BOX; b = box(b).parent) {
			if (box(b).node != INVALID_NODE && ctx.font_size_animating->has(box(b).node)) {
				return true;
			}
		}
		return false;
	}

	static bool side_has_border(const ComputedStyle &p_style, int p_side) {
		return p_style.border_style[p_side] != BORDER_NONE && p_style.border_style[p_side] != BORDER_HIDDEN && p_style.border_width[p_side] > 0.0f;
	}

	PaintOp make_box_op(const Box &p_box, const ComputedStyle &p_style, const RoundedRect &p_shape, bool p_background, bool p_borders) {
		PaintOp op;
		op.type = PAINT_BOX;
		op.shape = p_shape;
		// Color() is opaque black: a border-only box (a list row with a border-bottom) must start fully transparent.
		op.color = p_background ? p_style.background_color : Color(0, 0, 0, 0);
		if (p_borders) {
			const float widths[4] = { p_box.border.top, p_box.border.right, p_box.border.bottom, p_box.border.left };
			for (int i = 0; i < 4; i++) {
				if (side_has_border(p_style, i) || (widths[i] > 0.0f && p_style.border_style[i] != BORDER_NONE && p_style.border_style[i] != BORDER_HIDDEN)) {
					op.border_widths[i] = widths[i];
					op.border_colors[i] = p_style.border_color[i];
					op.border_styles[i] = p_style.border_style[i];
				}
			}
		}
		return op;
	}

	// ---- Backgrounds ----

	static float resolve_pos(const Length &p_len, float p_free_space) {
		// background-position: a percentage aligns the same point of the image and the area.
		return p_len.px + p_free_space * p_len.percent / 100.0f;
	}

	void emit_background_layer(const BackgroundLayer &p_layer, const RoundedRect &p_border, const RoundedRect &p_padding, const RoundedRect &p_content, const Rect2 &p_area_hint = Rect2()) {
		const RoundedRect &clip = p_layer.clip == 1 ? p_padding : (p_layer.clip == 2 ? p_content : p_border);
		const RoundedRect &origin_shape = p_layer.origin == 0 ? p_border : (p_layer.origin == 2 ? p_content : p_padding);
		const Rect2 origin = origin_shape.rect;
		if (origin.size.x <= 0.0f || origin.size.y <= 0.0f || clip.rect.size.x <= 0.0f || clip.rect.size.y <= 0.0f) {
			return;
		}

		Vector2 image_size; // natural size, for url images
		Ref<Texture2D> tex;
		if (p_layer.image_kind == BackgroundLayer::IMAGE_URL) {
			tex = html_ui_load_image(p_layer.url, ctx.base_path);
			if (tex.is_null()) {
				return;
			}
			image_size = Vector2(tex->get_width(), tex->get_height());
			if (image_size.x <= 0.0f || image_size.y <= 0.0f) {
				return;
			}
		}

		// The size of one tile (CSS Backgrounds 3 section 3.9).
		Vector2 tile;
		const bool has_ratio = p_layer.image_kind == BackgroundLayer::IMAGE_URL;
		if (p_layer.size_keyword != 0 && has_ratio) {
			const float sx = origin.size.x / image_size.x, sy = origin.size.y / image_size.y;
			const float s = p_layer.size_keyword == 1 ? MAX(sx, sy) : MIN(sx, sy);
			tile = image_size * s;
		} else if (p_layer.size_keyword != 0) {
			tile = origin.size; // Gradients have no ratio: cover and contain both fill the origin box.
		} else {
			const bool aw = p_layer.size[0].kind == Length::AUTO, ah = p_layer.size[1].kind == Length::AUTO;
			if (!aw) {
				tile.x = p_layer.size[0].resolve(origin.size.x);
			}
			if (!ah) {
				tile.y = p_layer.size[1].resolve(origin.size.y);
			}
			if (aw && ah) {
				tile = has_ratio ? image_size : origin.size;
			} else if (aw) {
				tile.x = has_ratio ? tile.y * image_size.x / image_size.y : origin.size.x;
			} else if (ah) {
				tile.y = has_ratio ? tile.x * image_size.y / image_size.x : origin.size.y;
			}
		}
		if (tile.x <= 0.0f || tile.y <= 0.0f) {
			return;
		}
		const bool rep_x = p_layer.repeat_x != 1, rep_y = p_layer.repeat_y != 1;
		// `round` rescales the tile so a whole number fits; `space` is drawn as `repeat`.
		if (p_layer.repeat_x == 3) {
			tile.x = origin.size.x / MAX(1.0f, Math::round(origin.size.x / tile.x));
		}
		if (p_layer.repeat_y == 3) {
			tile.y = origin.size.y / MAX(1.0f, Math::round(origin.size.y / tile.y));
		}
		const Vector2 pos = origin.position + Vector2(resolve_pos(p_layer.position[0], origin.size.x - tile.x), resolve_pos(p_layer.position[1], origin.size.y - tile.y));

		if (p_layer.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			PaintOp op;
			op.type = PAINT_GRADIENT;
			op.shape = clip;
			op.src_rect = Rect2(pos, tile);
			op.repeat_flags = (rep_x ? 1 : 0) | (rep_y ? 2 : 0);
			op.gradient_index = out.gradients.size();
			out.gradients.push_back(p_layer.gradient);
			emit(op);
			return;
		}

		// Images: one op per visible tile, each clipped to the area rectangle (a rounded area gets one clip around all).
		const bool rounded = clip.is_rounded();
		if (rounded) {
			push_clip(clip, INVALID_BOX);
		}
		const Rect2 area = clip.rect;
		float x0 = pos.x, y0 = pos.y;
		if (rep_x) {
			x0 = pos.x - Math::ceil((pos.x - area.position.x) / tile.x) * tile.x;
		}
		if (rep_y) {
			y0 = pos.y - Math::ceil((pos.y - area.position.y) / tile.y) * tile.y;
		}
		int count = 0;
		for (float y = y0; y < area.position.y + area.size.y; y += tile.y) {
			for (float x = x0; x < area.position.x + area.size.x; x += tile.x) {
				if (++count > 2048) {
					break; // A 1px tile over a big area: stop rather than emit a million ops.
				}
				const Rect2 dest(x, y, tile.x, tile.y);
				const Rect2 vis = dest.intersection(area);
				if (vis.size.x > 0.0f && vis.size.y > 0.0f) {
					PaintOp op;
					op.type = PAINT_IMAGE;
					op.shape.rect = vis;
					op.texture = tex->get_rid();
					op.color = Color(1, 1, 1, 1);
					op.src_rect = Rect2((vis.position - dest.position) / tile * image_size, vis.size / tile * image_size);
					emit(op);
				}
				if (!rep_x) {
					break;
				}
			}
			if (!rep_y) {
				break;
			}
		}
		if (rounded) {
			emit_simple(PAINT_POP_CLIP);
		}
	}

	void emit_shadows(const ComputedStyle &p_style, const RoundedRect &p_shape, bool p_inset) {
		// The first shadow is on top, so paint the list backwards.
		for (int i = p_style.box_shadow.size() - 1; i >= 0; i--) {
			const Shadow &sh = p_style.box_shadow[i];
			if (sh.inset != p_inset || sh.color.a <= 0.0f) {
				continue;
			}
			PaintOp op;
			op.type = PAINT_SHADOW;
			op.shape = p_shape;
			op.shadow = sh;
			emit(op);
		}
	}

	// ---- One box's own painting: shadows, background, borders, replaced content, outline (deferred) ----

	void emit_own(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || b.anonymous) {
			return;
		}
		if (st->visibility == VISIBILITY_VISIBLE) {
			const RoundedRect border = make_border_shape(b, *st);
			const RoundedRect padding = inset_shape(border, b.border);
			const RoundedRect content = inset_shape(padding, b.padding);

			emit_shadows(*st, border, false);

			const bool skip_bg = p_id == propagated_bg_box;
			const bool has_bg_color = !skip_bg && st->background_color.a > 0.0f;
			const bool has_layers = !skip_bg && !st->background_layers.is_empty();
			bool has_inset = false;
			for (const Shadow &sh : st->box_shadow) {
				has_inset = has_inset || (sh.inset && sh.color.a > 0.0f);
			}
			PaintOp border_op = make_box_op(b, *st, border, false, true);
			bool has_border = false;
			for (int i = 0; i < 4; i++) {
				has_border = has_border || border_op.border_widths[i] > 0.0f;
			}

			if (!has_layers && !has_inset && (has_bg_color || has_border)) {
				// The common case in one op: background and borders of the same SDF.
				PaintOp op = make_box_op(b, *st, border, has_bg_color, true);
				emit(op);
			} else {
				if (has_bg_color) {
					emit(make_box_op(b, *st, border, true, false));
				}
				if (has_layers) {
					for (int i = st->background_layers.size() - 1; i >= 0; i--) {
						emit_background_layer(st->background_layers[i], border, padding, content);
					}
				}
				if (has_inset) {
					emit_shadows(*st, padding, true);
				}
				if (has_border) {
					emit(border_op);
				}
			}

			emit_replaced_content(p_id, *st, content);
		}

		// Outline / focus ring: deferred to the end of the stacking context.
		if (st->outline_style != BORDER_NONE && st->outline_width > 0.0f) {
			const RoundedRect border = make_border_shape(b, *st);
			PaintOp op;
			op.type = PAINT_OUTLINE;
			op.box = p_id;
			op.shape = grow_shape(border, st->outline_offset + st->outline_width);
			for (int i = 0; i < 4; i++) {
				op.border_widths[i] = st->outline_width;
				op.border_colors[i] = st->outline_color;
				op.border_styles[i] = st->outline_style == BORDER_HIDDEN ? BORDER_SOLID : st->outline_style;
			}
			outline_ops.push_back(op);
		} else if (dom && b.node != INVALID_NODE && dom->is_alive(b.node) && (dom->get(b.node).state & STATE_FOCUS_VISIBLE) && !b.anonymous && b.pseudo == PSEUDO_ELEMENT_NONE) {
			// The default focus ring: a white line inside a blue one, readable on any background.
			const RoundedRect border = make_border_shape(b, *st);
			const struct {
				float grow, width;
				Color color;
			} rings[2] = { { 1.0f, 1.0f, Color(1, 1, 1, 1) }, { 3.0f, 2.0f, Color(0.07f, 0.46f, 0.98f, 1.0f) } };
			for (const auto &ring : rings) {
				PaintOp op;
				op.type = PAINT_FOCUS_RING;
				op.box = p_id;
				op.shape = grow_shape(border, ring.grow);
				for (int i = 0; i < 4; i++) {
					op.border_widths[i] = ring.width;
					op.border_colors[i] = ring.color;
					op.border_styles[i] = BORDER_SOLID;
				}
				outline_ops.push_back(op);
			}
		}
	}

	void emit_replaced_content(BoxId p_id, const ComputedStyle &p_style, const RoundedRect &p_content) {
		const Box &b = box(p_id);
		if (b.type != BOX_REPLACED || !dom || b.node == INVALID_NODE || !dom->is_alive(b.node)) {
			return;
		}
		const Node &node = dom->get(b.node);
		if (ctx.forms) { // forms: native form controls paint themselves
			Vector<PaintOp> form_ops;
			if (ctx.forms->paint_control(*dom, tree, p_id, form_ops)) {
				for (const PaintOp &fop : form_ops) {
					emit(fop);
				}
				return;
			}
		}
		const Rect2 c = p_content.rect;
		static const StringName img_tag = StringName("img"), slot_tag = StringName("godot-slot"), input_tag = StringName("input");
		if (node.tag == slot_tag) {
			emit_simple(PAINT_SLOT, p_id);
		} else if (node.tag == img_tag) {
			const String *src = dom->get_attribute(b.node, StringName("src"));
			if (!src || c.size.x <= 0.0f || c.size.y <= 0.0f) {
				return;
			}
			Ref<Texture2D> tex = html_ui_load_image(*src, ctx.base_path);
			if (tex.is_null()) {
				return;
			}
			const Vector2 ts(tex->get_width(), tex->get_height());
			if (ts.x <= 0.0f || ts.y <= 0.0f) {
				return;
			}
			float scale_x = 1.0f, scale_y = 1.0f;
			switch (p_style.object_fit) {
				case 0: // fill
					scale_x = c.size.x / ts.x;
					scale_y = c.size.y / ts.y;
					break;
				case 1: // contain
					scale_x = scale_y = MIN(c.size.x / ts.x, c.size.y / ts.y);
					break;
				case 2: // cover
					scale_x = scale_y = MAX(c.size.x / ts.x, c.size.y / ts.y);
					break;
				case 3: // none
					break;
				default: // scale-down
					scale_x = scale_y = MIN(1.0f, MIN(c.size.x / ts.x, c.size.y / ts.y));
					break;
			}
			const Vector2 ds(ts.x * scale_x, ts.y * scale_y);
			const Vector2 dp = c.position + Vector2(resolve_pos(p_style.object_position[0], c.size.x - ds.x), resolve_pos(p_style.object_position[1], c.size.y - ds.y));
			const bool overflows = ds.x > c.size.x + 0.01f || ds.y > c.size.y + 0.01f;
			if (overflows || p_content.is_rounded()) {
				push_clip(p_content, p_id);
			}
			PaintOp op;
			op.type = PAINT_IMAGE;
			op.box = p_id;
			op.shape.rect = Rect2(dp, ds);
			op.texture = tex->get_rid();
			op.src_rect = Rect2(Vector2(), ts);
			op.color = Color(1, 1, 1, 1);
			emit(op);
			if (overflows || p_content.is_rounded()) {
				emit_simple(PAINT_POP_CLIP);
			}
		} else if (node.tag == input_tag) {
			const String *type = dom->get_attribute(b.node, StringName("type"));
			if (!type || (*type != "checkbox" && *type != "radio")) {
				return;
			}
			const bool radio = *type == "radio";
			const Rect2 box_rect = c.size.x > 0 && c.size.y > 0 ? c : b.border_rect;
			const bool framed = b.border.top > 0.0f || p_style.background_color.a > 0.0f;
			if (!framed) {
				PaintOp frame;
				frame.type = PAINT_BOX;
				frame.shape.rect = box_rect;
				const float r = radio ? MIN(box_rect.size.x, box_rect.size.y) * 0.5f : 2.0f;
				for (int i = 0; i < 4; i++) {
					frame.shape.radii[i] = Vector2(r, r);
					frame.border_widths[i] = 1.0f;
					frame.border_colors[i] = Color(0.46f, 0.46f, 0.46f, 1.0f);
					frame.border_styles[i] = BORDER_SOLID;
				}
				frame.color = Color(1, 1, 1, 1);
				emit(frame);
			}
			if (dom->get(b.node).state & STATE_CHECKED) {
				PaintOp mark;
				mark.type = PAINT_BOX;
				mark.shape.rect = box_rect.grow(radio ? -3.5f : -2.5f);
				const float r = radio ? MIN(mark.shape.rect.size.x, mark.shape.rect.size.y) * 0.5f : 1.0f;
				for (int i = 0; i < 4; i++) {
					mark.shape.radii[i] = Vector2(r, r);
				}
				mark.color = Color(0.0f, 0.46f, 1.0f, 1.0f);
				emit(mark);
			}
		}
	}

	void emit_text(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || st->visibility != VISIBILITY_VISIBLE) {
			return;
		}
		for (int i = 0; i < b.text_fragments.size(); i++) {
			PaintOp op;
			op.type = PAINT_TEXT;
			op.box = p_id;
			op.text_fragment = i;
			op.color = st->color;
			TextRenderingFacts facts;
			facts.element_mode = st->text_rendering;
			facts.font_size = st->font_size;
			facts.layer_transform = layer_transform;
			facts.font_size_animating = font_size_is_animating(p_id);
			op.text_msdf = text_uses_msdf(ctx.text_rendering, facts);
			emit(op);
		}
	}

	// The backgrounds and borders of a <span> split over lines: each fragment gets its own, the inline-start edge only on
	// the first and the inline-end edge only on the last (box-decoration-break: slice).
	void emit_inline_decor(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || st->visibility != VISIBILITY_VISIBLE) {
			return;
		}
		const bool has_bg = st->background_color.a > 0.0f;
		bool has_border = false;
		for (int i = 0; i < 4; i++) {
			has_border = has_border || side_has_border(*st, i);
		}
		if (!has_bg && !has_border) {
			return;
		}
		for (const InlineFragment &frag : b.inline_fragments) {
			Box tmp;
			tmp.border_rect = frag.border_rect;
			tmp.border = b.border;
			if (!frag.first) {
				tmp.border.left = 0.0f;
			}
			if (!frag.last) {
				tmp.border.right = 0.0f;
			}
			RoundedRect shape = make_border_shape(tmp, *st);
			if (!frag.first) {
				shape.radii[0] = shape.radii[3] = Vector2();
			}
			if (!frag.last) {
				shape.radii[1] = shape.radii[2] = Vector2();
			}
			emit(make_box_op(tmp, *st, shape, has_bg, true));
		}
	}

	// ---- Scrollbars (overlay style: thin thumbs, no track) ----

	void emit_scrollbar_thumbs(const Rect2 &p_client, const Vector2 &p_scroll_size, const Vector2 &p_offset, bool p_vertical, bool p_horizontal) {
		const Color thumb(0.0f, 0.0f, 0.0f, 0.38f);
		if (p_vertical && p_scroll_size.y > p_client.size.y + 0.5f && p_client.size.y > 0.0f) {
			const float len = MAX(24.0f, p_client.size.y * p_client.size.y / p_scroll_size.y);
			const float range = p_scroll_size.y - p_client.size.y;
			const float t = range > 0.0f ? CLAMP(p_offset.y / range, 0.0f, 1.0f) : 0.0f;
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape.rect = Rect2(p_client.position.x + p_client.size.x - 8.0f, p_client.position.y + 2.0f + (p_client.size.y - 4.0f - len) * t, 6.0f, len);
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2(3, 3);
			}
			op.color = thumb;
			emit(op);
		}
		if (p_horizontal && p_scroll_size.x > p_client.size.x + 0.5f && p_client.size.x > 0.0f) {
			const float len = MAX(24.0f, p_client.size.x * p_client.size.x / p_scroll_size.x);
			const float range = p_scroll_size.x - p_client.size.x;
			const float t = range > 0.0f ? CLAMP(p_offset.x / range, 0.0f, 1.0f) : 0.0f;
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape.rect = Rect2(p_client.position.x + 2.0f + (p_client.size.x - 4.0f - len) * t, p_client.position.y + p_client.size.y - 8.0f, len, 6.0f);
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2(3, 3);
			}
			op.color = thumb;
			emit(op);
		}
	}

	// ---- Painting order ----

	// Finds the positioned boxes and stacking contexts p_owner is responsible for painting (the ones no nearer owner
	// claims), without descending into them: they collect their own descendants when painted.
	void collect(BoxId p_owner, bool p_owner_is_sc, Lists &r_lists) {
		LocalVector<BoxId> clip_stack;
		_collect_rec(p_owner, p_owner, p_owner_is_sc, clip_stack, r_lists);
	}

	void _collect_rec(BoxId p_parent, BoxId p_owner, bool p_owner_is_sc, LocalVector<BoxId> &p_clip_stack, Lists &r_lists) {
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			if (is_positioned(c) || is_stacking_context(c)) {
				const ComputedStyle *st = style(c);
				if (st && st->position == POSITION_FIXED) {
					if (p_owner == root_box) {
						fixed_list.push_back(c);
					}
					continue;
				}
				bool claimed_inner = false;
				for (int i = (int)p_clip_stack.size() - 1; i >= 0 && !claimed_inner; i--) {
					claimed_inner = clip_claims(p_clip_stack[i], c);
				}
				if (!claimed_inner && (p_owner_is_sc || clip_claims(p_owner, c))) {
					Collected col;
					col.box = c;
					col.z = z_of(c);
					col.seq = r_lists.seq++;
					(col.z < 0 ? r_lists.neg : (col.z == 0 ? r_lists.zero : r_lists.pos)).push_back(col);
				}
				continue;
			}
			const bool is_clip = clips(c);
			if (is_clip) {
				p_clip_stack.push_back(c);
			}
			_collect_rec(c, p_owner, p_owner_is_sc, p_clip_stack, r_lists);
			if (is_clip) {
				p_clip_stack.remove_at(p_clip_stack.size() - 1);
			}
		}
	}

	bool skipped_in_flow(BoxId p_id) const {
		return is_positioned(p_id) || is_stacking_context(p_id);
	}

	void walk_blocks(BoxId p_parent) {
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			if (skipped_in_flow(c) || is_atomic(c)) {
				continue;
			}
			const Box &cb = box(c);
			if (cb.type == BOX_BLOCK_CONTAINER && !cb.inline_level) {
				emit_own(c);
			}
			walk_blocks(c);
		}
	}

	void walk_inline(BoxId p_parent) {
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			if (skipped_in_flow(c)) {
				continue;
			}
			if (is_atomic(c)) {
				paint_atomic(c);
				continue;
			}
			const Box &cb = box(c);
			switch (cb.type) {
				case BOX_TEXT:
					emit_text(c);
					break;
				case BOX_INLINE:
					emit_inline_decor(c);
					walk_inline(c);
					break;
				case BOX_BLOCK_CONTAINER:
				case BOX_FLEX:
				case BOX_GRID:
					walk_inline(c);
					break;
				default:
					break;
			}
		}
	}

	void paint_list(const LocalVector<Collected> &p_list) {
		for (const Collected &c : p_list) {
			paint_atomic(c.box);
		}
	}

	// Paints p_id as a unit (CSS 2 Appendix E "as if it created a new stacking context").
	void paint_atomic(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		const bool sc = is_stacking_context(p_id);
		const bool clip = clips(p_id);
		if (st && st->content_visibility == CONTENT_VISIBILITY_AUTO && visible.valid && !visible.rect.grow(VISIBLE_MARGIN).intersects(b.border_rect)) {
			return; // content-visibility: auto, and nowhere near the part that can be seen: nothing of it is painted.
		}
		const bool layer = st && (st->opacity < 1.0f || !st->transform.is_empty());
		const bool own_outlines = sc;
		Vector<PaintOp> saved_outlines;
		if (own_outlines) {
			saved_outlines = outline_ops;
			outline_ops.clear();
		}
		if (layer) {
			push_layer(p_id, st->opacity, st->transform.is_empty() ? Transform2D() : build_transform(*st, b.border_rect));
		}
		emit_own(p_id);

		Lists lists;
		if (sc || clip) {
			collect(p_id, sc, lists);
			lists.neg.sort_custom<ByZ>();
			lists.pos.sort_custom<ByZ>();
		}

		RoundedRect padding;
		bool scrolled = false;
		if (clip && st) {
			padding = inset_shape(make_border_shape(b, *st), b.border);
			push_clip(padding, p_id);
			if (st->is_scroll_container() && (b.scroll_offset.x != 0.0f || b.scroll_offset.y != 0.0f)) {
				push_layer(p_id, 1.0f, Transform2D().translated(-b.scroll_offset));
				scrolled = true;
			}
		}

		if (!(st && st->content_visibility == CONTENT_VISIBILITY_HIDDEN)) {
			paint_list(lists.neg);
			walk_blocks(p_id);
			walk_inline(p_id);
			paint_list(lists.zero);
			paint_list(lists.pos);
		}

		if (clip && st) {
			if (scrolled) {
				emit_simple(PAINT_POP_LAYER, p_id);
			}
			const bool v = st->overflow_y == OVERFLOW_SCROLL || st->overflow_y == OVERFLOW_AUTO;
			const bool h = st->overflow_x == OVERFLOW_SCROLL || st->overflow_x == OVERFLOW_AUTO;
			if (v || h) {
				emit_scrollbar_thumbs(padding.rect, b.scroll_size, b.scroll_offset, v, h);
			}
			emit_simple(PAINT_POP_CLIP, p_id);
		}

		if (own_outlines) {
			for (const PaintOp &op : outline_ops) {
				emit(op);
			}
			outline_ops = saved_outlines;
		}
		if (layer) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
	}

	// The root element's background (or the body's when the root has none) covers the whole canvas (CSS Backgrounds 3
	// section 2.11.2).
	void emit_canvas_background(const Rect2 &p_canvas) {
		BoxId source = root_box;
		const ComputedStyle *st = style(root_box);
		auto has_bg = [](const ComputedStyle *s) { return s && (s->background_color.a > 0.0f || !s->background_layers.is_empty()); };
		if (!has_bg(st) && dom) {
			static const StringName body_tag = StringName("body");
			for (BoxId c = box(root_box).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				const Box &cb = box(c);
				if (cb.node != INVALID_NODE && dom->is_alive(cb.node) && dom->get(cb.node).tag == body_tag && has_bg(cb.style)) {
					source = c;
					st = cb.style;
					break;
				}
			}
		}
		if (!has_bg(st)) {
			return;
		}
		propagated_bg_box = source;
		RoundedRect shape;
		shape.rect = p_canvas;
		if (st->background_color.a > 0.0f) {
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape = shape;
			op.color = st->background_color;
			emit(op);
		}
		// Layers position against the root element's box and paint over the whole canvas.
		RoundedRect origin;
		origin.rect = box(root_box).border_rect;
		for (int i = (int)st->background_layers.size() - 1; i >= 0; i--) {
			BackgroundLayer layer = st->background_layers[i];
			layer.clip = 0; // the canvas
			layer.origin = 1; // the root element
			emit_background_layer(layer, shape, origin, origin);
		}
	}

public:
	Builder(const LayoutTree &p_tree, const DisplayListContext &p_ctx, DisplayList &r_out) :
			tree(p_tree), ctx(p_ctx), out(r_out), dom(p_ctx.dom) {}

	void build() {
		out.clear();
		if (tree.boxes.size() < 2) {
			return;
		}
		root_box = tree.root();
		const Box &icb = tree.boxes[0];
		const Vector2 viewport(tree.viewport_width > 0.0f ? tree.viewport_width : ctx.viewport_size.x, tree.viewport_height > 0.0f ? tree.viewport_height : ctx.viewport_size.y);
		const Vector2 canvas_size(MAX(viewport.x, tree.document_scroll_size.x), MAX(viewport.y, tree.document_scroll_size.y));

		visible.rect = Rect2(Vector2(), viewport);
		visible.valid = true;
		const bool scrolled = icb.scroll_offset.x != 0.0f || icb.scroll_offset.y != 0.0f;
		if (scrolled) {
			push_layer(0, 1.0f, Transform2D().translated(-icb.scroll_offset));
		}
		emit_canvas_background(Rect2(Vector2(), canvas_size));
		paint_atomic(root_box);
		if (scrolled) {
			emit_simple(PAINT_POP_LAYER, 0);
		}
		// position: fixed boxes do not move with the document.
		for (uint32_t i = 0; i < fixed_list.size(); i++) {
			paint_atomic(fixed_list[i]);
		}
		const ComputedStyle *root_style = style(root_box);
		if (root_style && root_style->overflow_y != OVERFLOW_HIDDEN && root_style->overflow_y != OVERFLOW_CLIP) {
			emit_scrollbar_thumbs(Rect2(Vector2(), viewport), tree.document_scroll_size, icb.scroll_offset, true, root_style->overflow_x != OVERFLOW_HIDDEN && root_style->overflow_x != OVERFLOW_CLIP);
		}
	}
};

void build_display_list(const LayoutTree &p_tree, const DisplayListContext &p_context, DisplayList &r_list) {
	Builder builder(p_tree, p_context, r_list);
	builder.build();
}

void build_display_list(const LayoutTree &p_tree, DisplayList &r_list) {
	DisplayListContext ctx;
	build_display_list(p_tree, ctx, r_list);
}

} // namespace HtmlUI
