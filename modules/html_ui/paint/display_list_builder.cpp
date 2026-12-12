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

#include "../dom/html_limits.h"
#include "../view/form_controls.h"
#include "clip_geometry.h"
#include "filter_effects.h"

#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/templates/local_vector.h"
#include "scene/resources/atlas_texture.h"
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

static HashMap<String, Ref<Texture2D>> &region_cache();
static HashMap<String, Ref<StyleBox>> &stylebox_cache();
static HashMap<String, Ref<ShaderMaterial>> &material_cache();

void html_ui_clear_image_cache() {
	image_cache().clear();
	stylebox_cache().clear();
	material_cache().clear();
	region_cache().clear();
}

// The urls html_ui_register_image() made up (input glyphs): not files, so no gate applies to them.
static HashSet<String> &registered_image_urls() {
	static HashSet<String> urls;
	return urls;
}

void html_ui_register_image(const String &p_url, const Ref<Texture2D> &p_texture) {
	if (p_texture.is_null()) {
		image_cache().erase(p_url);
		registered_image_urls().erase(p_url);
	} else {
		image_cache()[p_url] = p_texture;
		registered_image_urls().insert(p_url);
	}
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

Ref<Texture2D> html_ui_load_image(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	const String path = resolve_url(p_url, p_base_path);
	if (path.is_empty()) {
		return Ref<Texture2D>();
	}
	if (p_gate && !registered_image_urls().has(path)) {
		// The gate runs before the cache: another view may have loaded the file, which does not make it this view's to read.
		if (!p_gate->allows_path(path)) {
			p_gate->warn_once("path:" + path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots).", path));
			return Ref<Texture2D>();
		}
		if (!p_gate->count_image(path)) {
			return Ref<Texture2D>();
		}
	}
	HashMap<String, Ref<Texture2D>> &cache = image_cache();
	HashMap<String, Ref<Texture2D>>::Iterator it = cache.find(path);
	if (it) {
		if (p_gate && it->value.is_valid() && !p_gate->image_size_ok(path, it->value->get_width(), it->value->get_height())) {
			return Ref<Texture2D>();
		}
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
	if (p_gate && tex.is_valid() && !p_gate->image_size_ok(path, tex->get_width(), tex->get_height())) {
		return Ref<Texture2D>();
	}
	return tex;
}

// -godot-stylebox and -godot-material name any Resource of the class, shader code included: a sandboxed page may not, and
// otherwise the path must be inside an allowed root.
static bool gate_allows_resource(const ResourceGate *p_gate, const String &p_path) {
	if (p_path.is_empty()) {
		return true;
	}
	if (!p_gate->allows_godot_resources()) {
		p_gate->warn_once("godot_res", "HtmlView: -godot-stylebox and -godot-material are off for a sandboxed page.");
		return false;
	}
	if (!p_gate->allows_path(p_path)) {
		p_gate->warn_once("path:" + p_path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots).", p_path));
		return false;
	}
	return true;
}

// StyleBox and ShaderMaterial resources named by -godot-stylebox / -godot-material, cached like images (a failed load is null).
template <typename T>
static Ref<T> load_resource_cached(HashMap<String, Ref<T>> &r_cache, const String &p_path, const char *p_type) {
	typename HashMap<String, Ref<T>>::Iterator it = r_cache.find(p_path);
	if (it) {
		return it->value;
	}
	Ref<T> res;
	if (!p_path.is_empty() && ResourceLoader::exists(p_path)) {
		res = ResourceLoader::load(p_path, p_type);
	}
	r_cache[p_path] = res;
	return res;
}

static HashMap<String, Ref<StyleBox>> &stylebox_cache() {
	static HashMap<String, Ref<StyleBox>> cache;
	return cache;
}

static HashMap<String, Ref<ShaderMaterial>> &material_cache() {
	static HashMap<String, Ref<ShaderMaterial>> cache;
	return cache;
}

Ref<StyleBox> html_ui_load_stylebox(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	if (p_gate && !gate_allows_resource(p_gate, resolve_url(p_url, p_base_path))) {
		return Ref<StyleBox>();
	}
	return load_resource_cached(stylebox_cache(), resolve_url(p_url, p_base_path), "StyleBox");
}

Ref<ShaderMaterial> html_ui_load_material(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	if (p_gate && !gate_allows_resource(p_gate, resolve_url(p_url, p_base_path))) {
		return Ref<ShaderMaterial>();
	}
	return load_resource_cached(material_cache(), resolve_url(p_url, p_base_path), "ShaderMaterial");
}

// A texture holding just p_region (in the pixels of p_texture's own size), for drawing a scaled piece of an image without the
// neighbouring pixels leaking in: a sampler reads a bilinear footprint, and at the edge of a sub-rectangle of a bigger texture that
// footprint holds pixels of the next piece. A texture of its own clamps to its edge instead, which is what Chrome does (Skia's strict
// source rectangle). Made once per piece and kept (the display list holds a reference as long as it draws it).
static HashMap<String, Ref<Texture2D>> &region_cache() {
	static HashMap<String, Ref<Texture2D>> cache;
	return cache;
}

Ref<Texture2D> html_ui_region_texture(const Ref<Texture2D> &p_texture, const Rect2 &p_region) {
	if (p_texture.is_null()) {
		return Ref<Texture2D>();
	}
	const Rect2i r(Vector2i(Math::round(p_region.position.x), Math::round(p_region.position.y)), Vector2i(Math::round(p_region.size.x), Math::round(p_region.size.y)));
	if (r.size.x <= 0 || r.size.y <= 0) {
		return Ref<Texture2D>();
	}
	const String key = vformat("%d:%d,%d,%d,%d", (int64_t)p_texture->get_instance_id(), r.position.x, r.position.y, r.size.x, r.size.y);
	HashMap<String, Ref<Texture2D>>::Iterator it = region_cache().find(key);
	if (it) {
		return it->value;
	}
	Ref<Texture2D> out;
	Ref<Image> img = p_texture->get_image();
	if (img.is_valid() && !img->is_empty()) {
		if (img->is_compressed()) {
			img = img->duplicate();
			img->decompress();
		}
		const Rect2i bounds(Vector2i(), img->get_size());
		const Rect2i clipped = r.intersection(bounds);
		if (clipped.size.x > 0 && clipped.size.y > 0) {
			out = ImageTexture::create_from_image(img->get_region(clipped));
		}
	}
	region_cache()[key] = out;
	return out;
}

ResolvedImage html_ui_resolve_image(const Ref<Texture2D> &p_texture) {
	ResolvedImage r;
	if (p_texture.is_null()) {
		return r;
	}
	r.texture = p_texture;
	r.size = Vector2(p_texture->get_width(), p_texture->get_height());
	r.region = Rect2(Vector2(), r.size);
	// An AtlasTexture draws its region of the atlas; the margin is the empty border around it in the texture's own size. An
	// atlas of an atlas composes the regions.
	const Texture2D *cur = p_texture.ptr();
	bool first = true;
	for (int guard = 0; guard < 8; guard++) {
		const AtlasTexture *atlas = Object::cast_to<AtlasTexture>(cur);
		if (!atlas || atlas->get_atlas().is_null()) {
			break;
		}
		Rect2 reg = atlas->get_region();
		if (reg.size.x <= 0.0f || reg.size.y <= 0.0f) {
			reg = Rect2(Vector2(), atlas->get_atlas()->get_size());
		}
		if (first) {
			r.region = reg;
			r.offset = atlas->get_margin().position;
			first = false;
		} else {
			r.region.position += reg.position;
		}
		cur = atlas->get_atlas().ptr();
	}
	r.rid = cur->get_rid();
	return r;
}

// ---- Geometry helpers ----

static RoundedRect make_border_shape(const Box &p_box, const ComputedStyle &p_style) {
	return html_ui_make_border_shape(p_box, p_style);
}

// The shape inset by edge sizes (top, right, bottom, left): the padding edge for the border widths, then the content edge.
static RoundedRect inset_shape(const RoundedRect &p_shape, const EdgeSizes &p_edges) {
	return html_ui_inset_shape(p_shape, p_edges);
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

Transform2D html_ui_build_transform(const ComputedStyle &p_style, const Rect2 &p_rect) {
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
	// What push_layer() changes, to give back at the matching pop.
	struct LayerState {
		Transform2D transform;
		int group_depth = 0;
		int real_depth = 0;
		float inherited_alpha = 1.0f;
	};
	LocalVector<LayerState> layer_stack;
	LocalVector<uint8_t> isolate_needed; // per box (only when something blends): a stacking context with a blending descendant
	// What the painting is inside of, which decides what the engine can do there:
	// - group_depth: layers with opacity, a material or a filter and rounded clips. A plain opacity layer is only a modulate that its
	//   items inherit, but Chrome treats it as the root of a backdrop too, so a backdrop filter inside any of them is left out.
	// - real_depth: the canvas groups among them (material and filter layers). The engine's groups do not nest, so a rounded clip inside
	//   one becomes a plain rectangle, and a viewport layer cannot composite there.
	// - inherited_alpha: the product of the plain opacity layers' opacity: a canvas group draws its picture through what it inherits,
	//   so it gives that back (PaintOp::ancestor_alpha) or the opacity would apply twice.
	int group_depth = 0;
	int real_depth = 0;
	float inherited_alpha = 1.0f;
	int reflect_depth = 0; // inside a -webkit-box-reflect's copy: what is in it is not reflected again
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
		if (st->opacity < 1.0f || !st->transform.is_empty() || !st->godot_material.is_empty()) {
			return true;
		}
		// filter, backdrop-filter, mix-blend-mode and isolation: isolate each make a stacking context (Filter Effects 1, Compositing 1).
		if (!st->filter.is_empty() || !st->backdrop_filter.is_empty() || st->mix_blend_mode != BLEND_NORMAL || st->isolation_isolate) {
			return true;
		}
		// clip-path and mask-image: a stacking context each (CSS Masking 1).
		if (st->clip_path.kind != ClipPath::NONE || st->has_mask() || !st->box_reflect.none) {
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
		if (p_type == PAINT_POP_LAYER && !layer_stack.is_empty()) {
			const LayerState &saved = layer_stack[layer_stack.size() - 1];
			layer_transform = saved.transform;
			group_depth = saved.group_depth;
			real_depth = saved.real_depth;
			inherited_alpha = saved.inherited_alpha;
			layer_stack.remove_at(layer_stack.size() - 1);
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
		if (real_depth > 0) {
			// A rounded clip is a canvas group, and a group inside a group draws wrongly: inside one, a rectangle.
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2();
			}
		}
		emit(op);
		visible_stack.push_back(visible);
		if (visible.valid) {
			visible.rect = visible.rect.intersection(p_shape.rect);
		}
	}

	// clip-path: the shape clips the element and everything in it. A rounded shape or a polygon is a canvas group like a rounded
	// overflow clip; a rectangle is a scissor unless the layers around it rotate or skew. Returns whether it is a group.
	bool push_path_clip(const ResolvedClip &p_clip, BoxId p_box) {
		PaintOp op;
		op.type = PAINT_PUSH_CLIP;
		op.box = p_box;
		bool group = false;
		if (p_clip.kind == ResolvedClip::ROUNDED) {
			op.shape = p_clip.shape;
			if (real_depth > 0) {
				for (int i = 0; i < 4; i++) {
					op.shape.radii[i] = Vector2(); // a group inside a group draws wrongly: a rectangle
				}
			} else if (!op.shape.is_rounded() && (layer_transform.columns[0] != Vector2(1, 0) || layer_transform.columns[1] != Vector2(0, 1))) {
				op.force_mask = true;
			}
			group = real_depth == 0 && (op.shape.is_rounded() || op.force_mask);
		} else {
			op.shape.rect = p_clip.bounds;
			if (real_depth == 0) {
				PolygonSpec poly;
				for (const Vector2 &v : p_clip.points) {
					poly.points.push_back(v);
				}
				poly.evenodd = p_clip.evenodd;
				poly.bounds = p_clip.bounds;
				op.polygon_index = out.polygons.size();
				out.polygons.push_back(poly);
				group = true;
			}
		}
		emit(op);
		visible_stack.push_back(visible);
		if (visible.valid) {
			visible.rect = visible.rect.intersection(op.shape.rect);
		}
		if (group) {
			group_depth++;
			real_depth++;
		}
		return group;
	}

	void push_layer(BoxId p_box, float p_opacity, const Transform2D &p_transform, int p_material = -1, const Rect2 &p_material_rect = Rect2(), int p_filter = -1, int p_viewport = -1, int p_mask = -1) {
		PaintOp op;
		op.type = PAINT_PUSH_LAYER;
		op.box = p_box;
		op.opacity = p_opacity;
		op.transform = p_transform;
		op.resource_index = p_material;
		op.filter_index = p_filter;
		op.viewport_index = p_viewport;
		op.mask_index = p_mask;
		op.ancestor_alpha = inherited_alpha;
		op.shape.rect = p_material_rect;
		emit(op);
		LayerState saved;
		saved.transform = layer_transform;
		saved.group_depth = group_depth;
		saved.real_depth = real_depth;
		saved.inherited_alpha = inherited_alpha;
		layer_stack.push_back(saved);
		layer_transform = layer_transform * p_transform;
		if (p_viewport >= 0) {
			// A viewport layer has a render target of its own: what is inside it sees none of the page's groups, or its modulate.
			group_depth = 0;
			real_depth = 0;
			inherited_alpha = 1.0f;
		} else if (p_material >= 0 || p_filter >= 0 || p_mask >= 0) {
			group_depth++;
			real_depth++;
			inherited_alpha = 1.0f;
		} else if (p_opacity < 1.0f) {
			group_depth++;
			inherited_alpha *= p_opacity;
		}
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

	// One draw of an image: p_src (px of the image CSS sees) scaled onto p_dest, clipped to p_clip when there is one. An AtlasTexture
	// draws only its region, so the part of p_src outside it is dropped.
	void emit_image(const ResolvedImage &p_img, const Rect2 &p_dest, const Rect2 &p_src, bool p_nearest, const Rect2 *p_clip = nullptr, BoxId p_box = INVALID_BOX) {
		if (!p_img.is_valid() || p_dest.size.x <= 0.0f || p_dest.size.y <= 0.0f || p_src.size.x <= 0.0f || p_src.size.y <= 0.0f) {
			return;
		}
		Rect2 dest = p_dest, src = p_src;
		if (p_clip) {
			const Rect2 c = p_dest.intersection(*p_clip);
			if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
				return;
			}
			const Vector2 k = p_src.size / p_dest.size;
			src = Rect2(p_src.position + (c.position - p_dest.position) * k, c.size * k);
			dest = c;
		}
		const Rect2 painted(p_img.offset, p_img.region.size);
		const Rect2 vis = src.intersection(painted);
		if (vis.size.x <= 0.0f || vis.size.y <= 0.0f) {
			return;
		}
		const Vector2 k = dest.size / src.size;
		PaintOp op;
		op.type = PAINT_IMAGE;
		op.box = p_box;
		op.shape.rect = Rect2(dest.position + (vis.position - src.position) * k, vis.size * k);
		op.texture = p_img.rid;
		op.src_rect = Rect2(p_img.region.position + (vis.position - painted.position), vis.size);
		op.color = Color(1, 1, 1, 1);
		op.nearest = p_nearest;
		emit(op);
	}

	void emit_background_layer(const BackgroundLayer &p_layer, const RoundedRect &p_border, const RoundedRect &p_padding, const RoundedRect &p_content, bool p_nearest = false) {
		const RoundedRect &clip = p_layer.clip == 1 ? p_padding : (p_layer.clip == 2 ? p_content : p_border);
		const RoundedRect &origin_shape = p_layer.origin == 0 ? p_border : (p_layer.origin == 2 ? p_content : p_padding);
		const Rect2 origin = origin_shape.rect;
		if (origin.size.x <= 0.0f || origin.size.y <= 0.0f || clip.rect.size.x <= 0.0f || clip.rect.size.y <= 0.0f) {
			return;
		}

		Vector2 image_size; // natural size, for url images
		ResolvedImage img;
		if (p_layer.image_kind == BackgroundLayer::IMAGE_URL) {
			img = html_ui_resolve_image(html_ui_load_image(p_layer.url, ctx.base_path, ctx.gate));
			if (!img.is_valid()) {
				return;
			}
			image_size = img.size;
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
				emit_image(img, Rect2(x, y, tile.x, tile.y), Rect2(Vector2(), image_size), p_nearest, &area);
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

	// ---- border-image (CSS Backgrounds 3 section 6) ----

	// Where the tiles of one axis of a region go: (start, size) pairs along a run of p_len px, for tiles of natural size p_tile.
	static void axis_tiles(float p_len, float p_tile, uint8_t p_rule, LocalVector<Vector2> &r_out) {
		r_out.clear();
		if (p_len <= 0.0f) {
			return;
		}
		if (p_rule == 0 || p_tile <= 0.0f) { // stretch
			r_out.push_back(Vector2(0.0f, p_len));
		} else if (p_rule == 1) { // repeat: the pattern is centred, the tiles at both ends are cut
			float start = (p_len - p_tile) * 0.5f;
			while (start > 0.0f) {
				start -= p_tile;
			}
			for (float x = start; x < p_len && r_out.size() < 1024; x += p_tile) {
				r_out.push_back(Vector2(x, p_tile));
			}
		} else if (p_rule == 2) { // round: a whole number of tiles, rescaled to fit
			const int n = MAX(1, (int)Math::round(p_len / p_tile));
			const float size = p_len / (float)n;
			for (int i = 0; i < n && i < 1024; i++) {
				r_out.push_back(Vector2(i * size, size));
			}
		} else { // space: a whole number of tiles, the rest shared between them
			const int n = (int)Math::floor(p_len / p_tile + 0.0001f);
			if (n <= 0) {
				return;
			}
			const float gap = n > 1 ? (p_len - n * p_tile) / (float)(n - 1) : 0.0f;
			for (int i = 0; i < n && i < 1024; i++) {
				r_out.push_back(Vector2(n > 1 ? i * (p_tile + gap) : (p_len - p_tile) * 0.5f, p_tile));
			}
		}
	}

	// A piece of the border image source: the part p_src of it (px of the image CSS sees) stretched over p_dest, inside p_clip.
	void emit_border_image_piece(const BackgroundLayer &p_source, const ResolvedImage &p_img, const Vector2 &p_image_size, const Rect2 &p_dest, const Rect2 &p_src, const Rect2 &p_clip, bool p_nearest) {
		if (p_source.image_kind == BackgroundLayer::IMAGE_URL) {
			// A piece drawn at its own size on whole pixels samples exactly what is there. A scaled one gets a texture of its own, so
			// its edge pixels do not blend with the next piece of the image.
			const Vector2 k = p_dest.size / p_src.size;
			const bool unit = Math::abs(k.x - 1.0f) < 0.0001f && Math::abs(k.y - 1.0f) < 0.0001f;
			if (!unit && !p_nearest && p_img.texture.is_valid() && p_img.region.size == p_img.size) {
				Ref<Texture2D> piece = html_ui_region_texture(p_img.texture, p_src);
				if (piece.is_valid()) {
					ResolvedImage whole = html_ui_resolve_image(piece);
					if (whole.is_valid()) {
						// Holding a reference: the display list's lifetime is the cache's, which is cleared with the images.
						emit_image(whole, p_dest, Rect2(Vector2(), whole.size), false, &p_clip);
						return;
					}
				}
			}
			emit_image(p_img, p_dest, p_src, p_nearest, &p_clip);
			return;
		}
		// A gradient has no pixels: lay its box so that the part p_src lands on p_dest, and clip to the piece.
		const Rect2 clip = p_dest.intersection(p_clip);
		if (clip.size.x <= 0.0f || clip.size.y <= 0.0f) {
			return;
		}
		const Vector2 k = p_dest.size / p_src.size;
		PaintOp op;
		op.type = PAINT_GRADIENT;
		op.shape.rect = clip;
		op.src_rect = Rect2(p_dest.position - p_src.position * k, p_image_size * k);
		op.gradient_index = out.gradients.size();
		out.gradients.push_back(p_source.gradient);
		emit(op);
	}

	// Loads the border image source. False when the element has none, or it does not load (the border-style then draws instead).
	bool prepare_border_image(const ComputedStyle &p_style, ResolvedImage &r_img) {
		const BackgroundLayer &src = p_style.border_image_source;
		if (src.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			return true;
		}
		if (src.image_kind != BackgroundLayer::IMAGE_URL) {
			return false;
		}
		r_img = html_ui_resolve_image(html_ui_load_image(src.url, ctx.base_path, ctx.gate));
		return r_img.is_valid();
	}

	void emit_border_image(const Box &p_box, const ComputedStyle &p_style, const ResolvedImage &p_img) {
		const BackgroundLayer &source = p_style.border_image_source;
		const float bw[4] = { p_box.border.top, p_box.border.right, p_box.border.bottom, p_box.border.left };
		// The border image area: the border box grown by border-image-outset (which never moves the layout).
		float outset[4];
		for (int i = 0; i < 4; i++) {
			const BorderImageEdge &e = p_style.border_image_outset.side[i];
			outset[i] = e.kind == BorderImageEdge::NUMBER ? e.number * bw[i] : e.length.px;
		}
		Rect2 area = p_box.border_rect;
		area.position -= Vector2(outset[3], outset[0]);
		area.size += Vector2(outset[1] + outset[3], outset[0] + outset[2]);
		if (area.size.x <= 0.0f || area.size.y <= 0.0f) {
			return;
		}
		// The image CSS sees: its own size, or for a gradient the border image area.
		const Vector2 isz = source.image_kind == BackgroundLayer::IMAGE_URL ? p_img.size : area.size;
		// Slices: numbers are px of the image, percentages of its width (left, right) or height (top, bottom); never past the edge.
		float slice[4];
		for (int i = 0; i < 4; i++) {
			const float basis = (i & 1) ? isz.x : isz.y;
			const Length &l = p_style.border_image_slice.value[i];
			slice[i] = CLAMP(l.percent != 0.0f ? l.percent * basis / 100.0f : l.px, 0.0f, basis);
		}
		// Widths: a number multiplies the border width, auto is the slice, a percentage is of the area.
		float w[4];
		for (int i = 0; i < 4; i++) {
			const BorderImageEdge &e = p_style.border_image_width.side[i];
			switch (e.kind) {
				case BorderImageEdge::NUMBER:
					w[i] = e.number * bw[i];
					break;
				case BorderImageEdge::AUTO:
					w[i] = slice[i];
					break;
				default:
					w[i] = e.length.resolve((i & 1) ? area.size.x : area.size.y);
					break;
			}
			w[i] = MAX(w[i], 0.0f);
		}
		// Widths that do not fit the area shrink together.
		float f = 1.0f;
		if (w[1] + w[3] > area.size.x) {
			f = MIN(f, area.size.x / (w[1] + w[3]));
		}
		if (w[0] + w[2] > area.size.y) {
			f = MIN(f, area.size.y / (w[0] + w[2]));
		}
		for (int i = 0; i < 4 && f < 1.0f; i++) {
			w[i] *= f;
		}
		const bool nearest = p_style.image_rendering >= 3;
		const float xs[4] = { area.position.x, area.position.x + w[3], area.position.x + area.size.x - w[1], area.position.x + area.size.x };
		const float ys[4] = { area.position.y, area.position.y + w[0], area.position.y + area.size.y - w[2], area.position.y + area.size.y };
		const float sxs[4] = { 0.0f, slice[3], isz.x - slice[1], isz.x };
		const float sys[4] = { 0.0f, slice[0], isz.y - slice[2], isz.y };
		// The scale of the edge tiles: an edge of the image is scaled so that it is as thick as its border. The middle follows
		// the top (or bottom) edge horizontally and the left (or right) vertically.
		auto scale_of = [&](int a, int b) { return slice[a] > 0.0f && w[a] > 0.0f ? w[a] / slice[a] : (slice[b] > 0.0f && w[b] > 0.0f ? w[b] / slice[b] : 1.0f); };
		const float mid_scale_x = scale_of(0, 2);
		const float mid_scale_y = scale_of(3, 1);
		const uint8_t rule_x = p_style.border_image_repeat_x, rule_y = p_style.border_image_repeat_y;
		LocalVector<Vector2> tiles_x, tiles_y;
		for (int row = 0; row < 3; row++) {
			for (int col = 0; col < 3; col++) {
				if (row == 1 && col == 1 && !p_style.border_image_slice.fill) {
					continue;
				}
				const Rect2 dest(xs[col], ys[row], xs[col + 1] - xs[col], ys[row + 1] - ys[row]);
				const Rect2 src(sxs[col], sys[row], sxs[col + 1] - sxs[col], sys[row + 1] - sys[row]);
				if (dest.size.x <= 0.0f || dest.size.y <= 0.0f || src.size.x <= 0.0f || src.size.y <= 0.0f) {
					continue;
				}
				// Tile sizes along each axis: stretched where the region is a corner or the rule says so.
				const bool tile_x = col == 1, tile_y = row == 1;
				float tw = dest.size.x, th = dest.size.y;
				if (tile_x) {
					tw = src.size.x * (row == 1 ? mid_scale_x : dest.size.y / src.size.y);
				}
				if (tile_y) {
					th = src.size.y * (col == 1 ? mid_scale_y : dest.size.x / src.size.x);
				}
				axis_tiles(dest.size.x, tw, tile_x ? rule_x : 0, tiles_x);
				axis_tiles(dest.size.y, th, tile_y ? rule_y : 0, tiles_y);
				int count = 0;
				for (const Vector2 &ty : tiles_y) {
					for (const Vector2 &tx : tiles_x) {
						if (++count > 2048) {
							break;
						}
						emit_border_image_piece(source, p_img, isz, Rect2(dest.position + Vector2(tx.x, ty.x), Vector2(tx.y, ty.y)), src, dest, nearest);
					}
				}
			}
		}
	}

	// ---- Shadows ----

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
			// A border image that loads replaces the border drawn from the border-style.
			ResolvedImage bi_img;
			const bool use_bi = prepare_border_image(*st, bi_img);
			PaintOp border_op = make_box_op(b, *st, border, false, true);
			bool has_border = false;
			for (int i = 0; i < 4; i++) {
				has_border = has_border || border_op.border_widths[i] > 0.0f;
			}
			has_border = has_border && !use_bi;
			Ref<StyleBox> stylebox;
			if (!st->godot_stylebox.is_empty()) {
				stylebox = html_ui_load_stylebox(st->godot_stylebox, ctx.base_path, ctx.gate);
			}

			if (!has_layers && !has_inset && stylebox.is_null() && (has_bg_color || has_border)) {
				// The common case in one op: background and borders of the same SDF.
				PaintOp op = make_box_op(b, *st, border, has_bg_color, !use_bi);
				emit(op);
			} else {
				if (has_bg_color) {
					emit(make_box_op(b, *st, border, true, false));
				}
				if (has_layers) {
					for (int i = st->background_layers.size() - 1; i >= 0; i--) {
						emit_background_layer(st->background_layers[i], border, padding, content, st->image_rendering >= 3);
					}
				}
				if (stylebox.is_valid()) {
					PaintOp op;
					op.type = PAINT_STYLEBOX;
					op.box = p_id;
					op.shape.rect = border.rect;
					op.resource_index = out.styleboxes.size();
					out.styleboxes.push_back(stylebox);
					emit(op);
				}
				if (has_inset) {
					emit_shadows(*st, padding, true);
				}
				if (has_border) {
					emit(border_op);
				}
			}
			if (use_bi) {
				emit_border_image(b, *st, bi_img);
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
			const ResolvedImage img = html_ui_resolve_image(html_ui_load_image(*src, ctx.base_path, ctx.gate));
			if (!img.is_valid()) {
				return;
			}
			const Vector2 ts = img.size;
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
			emit_image(img, Rect2(dp, ds), Rect2(Vector2(), ts), p_style.image_rendering >= 3, nullptr, p_id);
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
			if (b.text_fragments[i].clamped) {
				continue; // past -webkit-line-clamp
			}
			const ComputedStyle *fs = b.text_fragments[i].style ? b.text_fragments[i].style : st; // a first line's own style
			PaintOp op;
			op.type = PAINT_TEXT;
			op.box = p_id;
			op.text_fragment = i;
			op.color = fs->fill_color();
			if (fs->text_stroke_width > 0.0f && fs->stroke_color().a > 0.0f) {
				op.stroke_width = fs->text_stroke_width;
				op.stroke_color = fs->stroke_color();
				op.stroke_first = fs->paints_stroke_first();
			}
			TextRenderingFacts facts;
			facts.element_mode = fs->text_rendering;
			facts.font_size = fs->font_size;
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

	// A right-to-left scroll container has its vertical bar on the left (what Chrome does).
	void emit_scrollbar_thumbs(const Rect2 &p_client, const Vector2 &p_scroll_size, const Vector2 &p_offset, bool p_vertical, bool p_horizontal, bool p_rtl = false) {
		const Color thumb(0.0f, 0.0f, 0.0f, 0.38f);
		if (p_vertical && p_scroll_size.y > p_client.size.y + 0.5f && p_client.size.y > 0.0f) {
			const float len = MAX(24.0f, p_client.size.y * p_client.size.y / p_scroll_size.y);
			const float range = p_scroll_size.y - p_client.size.y;
			const float t = range > 0.0f ? CLAMP(p_offset.y / range, 0.0f, 1.0f) : 0.0f;
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape.rect = Rect2(p_rtl ? p_client.position.x + 2.0f : p_client.position.x + p_client.size.x - 8.0f, p_client.position.y + 2.0f + (p_client.size.y - 4.0f - len) * t, 6.0f, len);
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

	// A box drawn from a style alone, where no box of the layout tree is: a scrollbar part. Shadows, background colour and layers, border.
	void emit_part(const Rect2 &p_rect, const ComputedStyle &p_style, BoxId p_owner) {
		if (p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f || p_style.display == DISPLAY_NONE || p_style.visibility != VISIBILITY_VISIBLE) {
			return;
		}
		Box tmp;
		tmp.border_rect = p_rect;
		tmp.style = &p_style;
		for (int i = 0; i < 4; i++) {
			const float w = p_style.border_width[i];
			(&tmp.border.top)[i] = w > 0.0f && p_style.border_style[i] != BORDER_NONE ? (w < 1.0f ? 1.0f : Math::floor(w)) : 0.0f;
		}
		const RoundedRect border = make_border_shape(tmp, p_style);
		const RoundedRect padding = inset_shape(border, tmp.border);
		emit_shadows(p_style, border, false);
		const bool has_bg = p_style.background_color.a > 0.0f;
		PaintOp border_op = make_box_op(tmp, p_style, border, false, true);
		bool has_border = false;
		for (int i = 0; i < 4; i++) {
			has_border = has_border || border_op.border_widths[i] > 0.0f;
		}
		if (p_style.background_layers.is_empty()) {
			if (has_bg || has_border) {
				PaintOp op = make_box_op(tmp, p_style, border, has_bg, true);
				op.box = p_owner;
				emit(op);
			}
		} else {
			if (has_bg) {
				PaintOp op = make_box_op(tmp, p_style, border, true, false);
				op.box = p_owner;
				emit(op);
			}
			for (int i = (int)p_style.background_layers.size() - 1; i >= 0; i--) {
				emit_background_layer(p_style.background_layers[i], border, padding, padding, p_style.image_rendering >= 3);
			}
			if (has_border) {
				border_op.box = p_owner;
				emit(border_op);
			}
		}
	}

	void emit_flat(const Rect2 &p_rect, const Color &p_color, float p_radius = 0.0f) {
		if (p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f || p_color.a <= 0.0f) {
			return;
		}
		PaintOp op;
		op.type = PAINT_BOX;
		op.shape.rect = p_rect;
		const float r = MIN(p_radius, MIN(p_rect.size.x, p_rect.size.y) * 0.5f);
		for (int i = 0; i < 4; i++) {
			op.shape.radii[i] = Vector2(r, r);
		}
		op.color = p_color;
		emit(op);
	}

	// A scrollbar part: its own style when the page gave it one, else a plain box in the default colour.
	void emit_scrollbar_part(const Rect2 &p_rect, const ComputedStyle *p_style, const Color &p_color, float p_radius, BoxId p_owner) {
		if (p_style) {
			emit_part(p_rect, *p_style, p_owner);
		} else {
			emit_flat(p_rect, p_color, p_radius);
		}
	}

	// The scrollbars of p_box (0 is the document), over its content. False when the view draws none for it.
	bool emit_scrollbars(BoxId p_box) {
		if (!ctx.scrollbars) {
			return false;
		}
		ScrollbarVisual vis;
		if (!ctx.scrollbars->describe(p_box, vis)) {
			return true; // the view has the say, and draws none (scrollbar-width: none, overflow that does not scroll)
		}
		for (int i = 0; i < 2; i++) {
			const ScrollbarBarVisual &bar = vis.bars[i];
			if (!bar.present) {
				continue;
			}
			if (!bar.overlay) {
				emit_scrollbar_part(bar.bar, bar.bar_style, Color(0, 0, 0, 0), 0.0f, p_box);
				emit_scrollbar_part(bar.track, bar.track_style, bar.track_color, 0.0f, p_box);
				emit_scrollbar_part(bar.button_start, bar.button_start_style, bar.track_color, 0.0f, p_box);
				emit_scrollbar_part(bar.button_end, bar.button_end_style, bar.track_color, 0.0f, p_box);
			} else if (bar.track_color.a > 0.0f) {
				emit_flat(bar.track, bar.track_color);
			}
			emit_scrollbar_part(bar.thumb, bar.thumb_style, bar.thumb_color, bar.thumb_radius, p_box);
		}
		if (vis.corner.size.x > 0.0f && vis.corner.size.y > 0.0f) {
			emit_scrollbar_part(vis.corner, vis.corner_style, vis.corner_color, 0.0f, p_box);
		}
		return true;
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
				if (!is_stacking_context(c)) {
					// A positioned box with z-index auto paints as a unit but is no stacking context (CSS 2 Appendix E
					// 8.4.1.8): the positioned descendants it holds belong to this owner's lists, so keep looking inside it.
					const bool is_clip = clips(c);
					if (is_clip) {
						p_clip_stack.push_back(c);
					}
					_collect_rec(c, p_owner, p_owner_is_sc, p_clip_stack, r_lists);
					if (is_clip) {
						p_clip_stack.remove_at(p_clip_stack.size() - 1);
					}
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

	// -godot-material: the ShaderMaterial the element's layer composites with, and the uniforms to give it (CSS, then script).
	// Returns the index into DisplayList::materials, or -1 when the element has none that loads.
	int add_material(const Box &p_box, const ComputedStyle &p_style) {
		// A lone url() in `filter` is the same thing (fork extension: filter: url(res://shaders/glow.tres)).
		String url = p_style.godot_material;
		if (url.is_empty() && p_style.filter.size() == 1 && p_style.filter[0].kind == FilterFunction::URL) {
			url = p_style.filter[0].url;
		}
		if (url.is_empty()) {
			return -1;
		}
		MaterialSpec spec;
		spec.material = html_ui_load_material(url, ctx.base_path, ctx.gate);
		if (spec.material.is_null() || spec.material->get_shader().is_null()) {
			return -1;
		}
		auto convert = [&](const StringName &p_name, const Variant &p_value) {
			Variant v = p_value;
			if (p_value.get_type() == Variant::STRING) { // the url of a texture for a sampler uniform
				Ref<Texture2D> tex = html_ui_load_image((String)p_value, ctx.base_path, ctx.gate);
				if (tex.is_null()) {
					return;
				}
				v = tex;
			}
			for (int i = 0; i < spec.params.size(); i++) {
				if (spec.params[i].name == p_name) {
					spec.params.write[i].value = v;
					return;
				}
			}
			ShaderParam sp;
			sp.name = p_name;
			sp.value = v;
			spec.params.push_back(sp);
		};
		for (const ShaderParam &sp : p_style.godot_shader_params) {
			convert(sp.name, sp.value);
		}
		if (ctx.script_shader_params && p_box.node != INVALID_NODE) {
			if (const HashMap<StringName, Variant> *over = ctx.script_shader_params->getptr(p_box.node)) {
				for (const KeyValue<StringName, Variant> &kv : *over) {
					convert(kv.key, kv.value);
				}
			}
		}
		uint64_t h = 0xCBF29CE484222325ULL;
		for (const ShaderParam &sp : spec.params) {
			h = (h ^ (uint64_t)sp.name.hash()) * 0x100000001B3ULL;
			h = (h ^ (uint64_t)sp.value.hash()) * 0x100000001B3ULL;
		}
		spec.params_hash = h;
		out.materials.push_back(spec);
		return out.materials.size() - 1;
	}

	// The area an element's picture can cover: its own and its descendants' border boxes, with their box shadows and outlines. A
	// box that clips contributes its own box only (what is inside cannot reach out of it).
	Rect2 ink_rect(BoxId p_id) const {
		Rect2 total = box(p_id).border_rect;
		LocalVector<BoxId> todo;
		todo.push_back(p_id);
		while (!todo.is_empty()) {
			const BoxId id = todo[todo.size() - 1];
			todo.remove_at(todo.size() - 1);
			const Box &bx = box(id);
			const ComputedStyle *st = bx.style;
			if (st && bx.type != BOX_TEXT) {
				Rect2 r = bx.border_rect;
				for (const Shadow &sh : st->box_shadow) {
					if (!sh.inset) {
						Rect2 sr = bx.border_rect.grow(MAX(sh.spread, 0.0f) + sh.blur);
						sr.position += Vector2(sh.offset_x, sh.offset_y);
						r = r.merge(sr);
					}
				}
				if (st->outline_style != BORDER_NONE && st->outline_width > 0.0f) {
					r = r.merge(bx.border_rect.grow(st->outline_width + MAX(st->outline_offset, 0.0f)));
				}
				total = total.merge(r);
				if (id != p_id && clips(id)) {
					continue;
				}
			}
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				todo.push_back(c);
			}
		}
		return total;
	}

	// `filter`: the FilterSpec of the element's layer, or -1 when the list changes nothing. The layer's own draw covers the element's
	// ink area plus whatever the blur and shadows reach, on whole pixels.
	int add_filter(BoxId p_id, const ComputedStyle &p_style, const RoundedRect *p_clip = nullptr) {
		FilterSpec spec;
		float margin[4];
		if (!html_ui_compile_filters(p_style.filter, spec, margin)) {
			return -1;
		}
		const Rect2 ink = ink_rect(p_id);
		const Vector2 from(Math::floor(ink.position.x - margin[0]) - 1.0f, Math::floor(ink.position.y - margin[1]) - 1.0f);
		const Vector2 to(Math::ceil(ink.position.x + ink.size.x + margin[2]) + 1.0f, Math::ceil(ink.position.y + ink.size.y + margin[3]) + 1.0f);
		spec.rect = Rect2(from, to - from);
		if (p_clip && p_clip->is_rounded()) {
			// The element's own rounded overflow clip: the engine's groups do not nest, so the clip inside this layer is a rectangle
			// and the filter shader rounds it (see clip_cov() there).
			spec.clip_rect[0] = p_clip->rect.position.x - from.x;
			spec.clip_rect[1] = p_clip->rect.position.y - from.y;
			spec.clip_rect[2] = p_clip->rect.size.x;
			spec.clip_rect[3] = p_clip->rect.size.y;
			for (int i = 0; i < 4; i++) {
				spec.clip_radii[i] = p_clip->radii[i].x;
			}
		}
		spec.hash = html_ui_hash_filter_spec(spec);
		out.filters.push_back(spec);
		return out.filters.size() - 1;
	}

	// mask-image and the other mask-* lists: the MaskSpec of the element's layer, or -1 when nothing masks it. The layers are placed
	// as background layers are (CSS Masking 1 section 6.1 uses the same tiling model), against the geometry boxes mask-origin and
	// mask-clip name; the layer's own draw covers what the layers can let through, inside the element's ink area.
	int add_mask(BoxId p_id, const ComputedStyle &p_style, const ResolvedClip *p_clip = nullptr) {
		const Box &bx = box(p_id);
		MaskSpec spec;
		Rect2 reach;
		bool have_reach = false;
		const int count = MIN((int)p_style.mask_image.size(), MaskSpec::MAX_LAYERS);
		const Rect2 ink = ink_rect(p_id);
		auto at = [](const auto &p_list, int p_index, const auto &p_default) { return p_list.is_empty() ? p_default : p_list[p_index % p_list.size()]; };
		for (int i = 0; i < count; i++) {
			const BackgroundLayer &src = p_style.mask_image[i];
			MaskLayerSpec ml;
			const MaskPosition position = at(p_style.mask_position, i, MaskPosition());
			const MaskSize size = at(p_style.mask_size, i, MaskSize());
			const MaskRepeat repeat = at(p_style.mask_repeat, i, MaskRepeat());
			const uint8_t origin_kind = at(p_style.mask_origin, i, (uint8_t)0);
			const uint8_t clip_kind = at(p_style.mask_clip, i, (uint8_t)0);
			ml.composite = at(p_style.mask_composite, i, (uint8_t)0);
			ml.luminance = at(p_style.mask_mode, i, (uint8_t)0) == 2;
			const RoundedRect origin_shape = html_ui_geometry_box_shape(bx, p_style, MIN((int)origin_kind, 3));
			if (clip_kind == 4) {
				ml.clip.rect = ink;
			} else {
				ml.clip = html_ui_geometry_box_shape(bx, p_style, clip_kind);
			}
			if (src.image_kind == BackgroundLayer::IMAGE_NONE) {
				ml.kind = MaskLayerSpec::NONE;
				spec.layers.push_back(ml);
				continue;
			}
			const Rect2 origin = origin_shape.rect;
			Vector2 image_size;
			ResolvedImage img;
			if (src.image_kind == BackgroundLayer::IMAGE_URL) {
				img = html_ui_resolve_image(html_ui_load_image(src.url, ctx.base_path, ctx.gate));
				if (!img.is_valid()) {
					ml.kind = MaskLayerSpec::NONE; // an image that is missing or not allowed masks nothing in, as `none`
					spec.layers.push_back(ml);
					continue;
				}
				image_size = img.size;
			}
			if (origin.size.x <= 0.0f || origin.size.y <= 0.0f) {
				ml.kind = MaskLayerSpec::NONE;
				spec.layers.push_back(ml);
				continue;
			}
			Vector2 tile;
			const bool has_ratio = src.image_kind == BackgroundLayer::IMAGE_URL;
			if (size.keyword != 0 && has_ratio) {
				const float sx = origin.size.x / image_size.x, sy = origin.size.y / image_size.y;
				tile = image_size * (size.keyword == 1 ? MAX(sx, sy) : MIN(sx, sy));
			} else if (size.keyword != 0) {
				tile = origin.size;
			} else {
				const bool aw = size.v[0].kind == Length::AUTO, ah = size.v[1].kind == Length::AUTO;
				if (!aw) {
					tile.x = size.v[0].resolve(origin.size.x);
				}
				if (!ah) {
					tile.y = size.v[1].resolve(origin.size.y);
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
				ml.kind = MaskLayerSpec::NONE;
				spec.layers.push_back(ml);
				continue;
			}
			if (repeat.x == 3) {
				tile.x = origin.size.x / MAX(1.0f, Math::round(origin.size.x / tile.x));
			}
			if (repeat.y == 3) {
				tile.y = origin.size.y / MAX(1.0f, Math::round(origin.size.y / tile.y));
			}
			const Vector2 pos = origin.position + Vector2(resolve_pos(position.v[0], origin.size.x - tile.x), resolve_pos(position.v[1], origin.size.y - tile.y));
			ml.tile = Rect2(pos, tile);
			ml.repeat_flags = (repeat.x != 1 ? 1 : 0) | (repeat.y != 1 ? 2 : 0);
			if (src.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
				ml.kind = MaskLayerSpec::GRADIENT;
				ml.gradient_index = out.gradients.size();
				out.gradients.push_back(src.gradient);
			} else {
				ml.kind = MaskLayerSpec::IMAGE;
				ml.texture = img.rid;
				ml.image_size = img.size;
				ml.image_offset = img.offset;
				ml.region = img.region;
			}
			spec.layers.push_back(ml);
			reach = have_reach ? reach.merge(ml.clip.rect) : ml.clip.rect;
			have_reach = true;
		}
		// A layer that is not `none` but has nothing to show (an image that does not load, a size of 0) is transparent black: it masks
		// everything out. Only `none` throughout is no mask.
		bool any_source = false;
		for (int i = 0; i < count; i++) {
			any_source = any_source || p_style.mask_image[i].image_kind != BackgroundLayer::IMAGE_NONE;
		}
		if (!any_source) {
			return -1;
		}
		if (p_clip && (p_clip->kind == ResolvedClip::ROUNDED || p_clip->kind == ResolvedClip::POLYGON)) {
			// The element's clip-path, as the top layer that intersects the mask (a canvas group cannot sit inside this one).
			MaskLayerSpec cl;
			cl.composite = 2;
			if (p_clip->kind == ResolvedClip::ROUNDED) {
				cl.kind = MaskLayerSpec::ROUNDED;
				cl.clip = p_clip->shape;
			} else {
				cl.kind = MaskLayerSpec::POLYGON;
				PolygonSpec poly;
				for (const Vector2 &v : p_clip->points) {
					poly.points.push_back(v);
				}
				poly.evenodd = p_clip->evenodd;
				poly.bounds = p_clip->bounds;
				cl.polygon_index = out.polygons.size();
				out.polygons.push_back(poly);
			}
			cl.clip.rect = have_reach ? p_clip->bounds.intersection(reach) : p_clip->bounds;
			reach = cl.clip.rect;
			have_reach = true;
			if (p_clip->kind == ResolvedClip::ROUNDED) {
				cl.clip = p_clip->shape;
			}
			spec.layers.insert(0, cl);
		}
		Rect2 area = have_reach ? reach.intersection(ink.grow(2.0f)) : Rect2();
		if (area.size.x <= 0.0f || area.size.y <= 0.0f) {
			area = Rect2(ink.position - Vector2(4, 4), Vector2(1, 1)); // nothing is let through: a rectangle that covers nothing of the element
		}
		const Vector2 from(Math::floor(area.position.x), Math::floor(area.position.y));
		const Vector2 to(Math::ceil(area.position.x + area.size.x), Math::ceil(area.position.y + area.size.y));
		spec.rect = Rect2(from, to - from);
		uint64_t h = 0xCBF29CE484222325ULL;
		auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ULL; };
		auto mixf = [&](float v) {
			uint32_t bits;
			memcpy(&bits, &v, 4);
			mix(bits);
		};
		mixf(spec.rect.position.x);
		mixf(spec.rect.position.y);
		mixf(spec.rect.size.x);
		mixf(spec.rect.size.y);
		for (const MaskLayerSpec &l : spec.layers) {
			mix(l.kind);
			mix(l.composite);
			mix(l.luminance ? 1 : 0);
			mix(l.texture.get_id());
			mix(l.repeat_flags);
			for (const float f : { l.tile.position.x, l.tile.position.y, l.tile.size.x, l.tile.size.y, l.clip.rect.position.x, l.clip.rect.position.y, l.clip.rect.size.x, l.clip.rect.size.y, l.image_size.x, l.image_size.y, l.image_offset.x, l.image_offset.y, l.region.position.x, l.region.position.y, l.region.size.x, l.region.size.y }) {
				mixf(f);
			}
			for (int i = 0; i < 4; i++) {
				mixf(l.clip.radii[i].x);
				mixf(l.clip.radii[i].y);
			}
			if (l.polygon_index >= 0) {
				const PolygonSpec &poly = out.polygons[l.polygon_index];
				mix(poly.evenodd ? 1 : 0);
				for (const Vector2 &v : poly.points) {
					mixf(v.x);
					mixf(v.y);
				}
			}
			if (l.gradient_index >= 0) {
				const Gradient &g = out.gradients[l.gradient_index];
				mix(g.kind);
				mix(g.repeating ? 1 : 0);
				mixf(g.angle_deg);
				mix(g.to_corner);
				mix(g.radial_circle ? 1 : 0);
				mix(g.radial_extent);
				for (int i = 0; i < 2; i++) {
					mixf(g.center[i].px);
					mixf(g.center[i].percent);
					mixf(g.radial_size[i].px);
					mixf(g.radial_size[i].percent);
				}
				for (const ColorStop &cs : g.stops) {
					mixf(cs.color.r);
					mixf(cs.color.g);
					mixf(cs.color.b);
					mixf(cs.color.a);
					mixf(cs.position.px);
					mixf(cs.position.percent);
					mix(cs.is_hint ? 1 : 0);
				}
			}
		}
		spec.hash = h;
		out.masks.push_back(spec);
		return out.masks.size() - 1;
	}

	// -webkit-box-reflect: the MaskSpec of a reflection's fade (the box-reflect's mask image over the border box), or -1.
	int add_reflect_mask(const Box &p_box, const BackgroundLayer &p_image) {
		MaskLayerSpec ml;
		ml.clip.rect = p_box.border_rect;
		ml.tile = p_box.border_rect;
		if (ml.tile.size.x <= 0.0f || ml.tile.size.y <= 0.0f) {
			return -1;
		}
		if (p_image.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			ml.kind = MaskLayerSpec::GRADIENT;
			ml.gradient_index = out.gradients.size();
			out.gradients.push_back(p_image.gradient);
		} else if (p_image.image_kind == BackgroundLayer::IMAGE_URL) {
			const ResolvedImage img = html_ui_resolve_image(html_ui_load_image(p_image.url, ctx.base_path, ctx.gate));
			if (!img.is_valid()) {
				return -1;
			}
			ml.kind = MaskLayerSpec::IMAGE;
			ml.texture = img.rid;
			ml.image_size = img.size;
			ml.image_offset = img.offset;
			ml.region = img.region;
		} else {
			return -1;
		}
		MaskSpec spec;
		spec.layers.push_back(ml);
		const Rect2 r = p_box.border_rect;
		spec.rect = Rect2(Vector2(Math::floor(r.position.x), Math::floor(r.position.y)), Vector2(Math::ceil(r.size.x) + 1.0f, Math::ceil(r.size.y) + 1.0f));
		uint64_t h = 0xBEF1EC7ULL;
		auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ULL; };
		auto mixf = [&](float v) {
			uint32_t bits;
			memcpy(&bits, &v, 4);
			mix(bits);
		};
		mix(ml.kind);
		mix(ml.texture.get_id());
		for (const float f : { r.position.x, r.position.y, r.size.x, r.size.y, ml.image_size.x, ml.image_size.y }) {
			mixf(f);
		}
		if (ml.gradient_index >= 0) {
			const Gradient &g = out.gradients[ml.gradient_index];
			mix(g.kind);
			mixf(g.angle_deg);
			mix(g.to_corner);
			for (const ColorStop &cs : g.stops) {
				mixf(cs.color.r);
				mixf(cs.color.g);
				mixf(cs.color.b);
				mixf(cs.color.a);
				mixf(cs.position.px);
				mixf(cs.position.percent);
			}
		}
		spec.hash = h;
		out.masks.push_back(spec);
		return out.masks.size() - 1;
	}

	// -webkit-box-reflect: the element painted a second time, mirrored beside itself (below, above, left or right, p_offset px away) and
	// faded by the reflection's mask. The mask is laid over the element as it is, then both are mirrored.
	void paint_reflection(BoxId p_id, const Box &p_box, const ComputedStyle &p_style) {
		const BoxReflect &reflect = p_style.box_reflect;
		const Rect2 r = p_box.border_rect;
		const float d = reflect.offset.resolve(reflect.direction == BoxReflect::LEFT || reflect.direction == BoxReflect::RIGHT ? r.size.x : r.size.y);
		Transform2D flip;
		switch (reflect.direction) {
			case BoxReflect::BELOW:
				flip = Transform2D(Vector2(1, 0), Vector2(0, -1), Vector2(0, 2.0f * (r.position.y + r.size.y) + d));
				break;
			case BoxReflect::ABOVE:
				flip = Transform2D(Vector2(1, 0), Vector2(0, -1), Vector2(0, 2.0f * r.position.y - d));
				break;
			case BoxReflect::LEFT:
				flip = Transform2D(Vector2(-1, 0), Vector2(0, 1), Vector2(2.0f * r.position.x - d, 0));
				break;
			default:
				flip = Transform2D(Vector2(-1, 0), Vector2(0, 1), Vector2(2.0f * (r.position.x + r.size.x) + d, 0));
				break;
		}
		int mask_index = -1;
		if (reflect.mask.image_kind != BackgroundLayer::IMAGE_NONE) {
			if (real_depth > 0) {
				return; // a faded reflection needs a canvas group, which cannot sit inside another: none rather than an unfaded one
			}
			mask_index = add_reflect_mask(p_box, reflect.mask);
			if (mask_index < 0) {
				return;
			}
		}
		reflect_depth++;
		push_layer(p_id, 1.0f, flip);
		if (mask_index >= 0) {
			push_layer(p_id, 1.0f, Transform2D(), -1, Rect2(), -1, -1, mask_index);
		}
		paint_atomic(p_id);
		if (mask_index >= 0) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		emit_simple(PAINT_POP_LAYER, p_id);
		reflect_depth--;
	}

	// mix-blend-mode, isolation: isolate and a stacking context with something that blends below it: the element is drawn into a viewport
	// of its own and composited by the blend shader. Returns the ViewportSpec's index, or -1 for an element with nothing to draw.
	int add_viewport_layer(BoxId p_id, const ComputedStyle &p_style, uint8_t p_blend, int p_filter) {
		Rect2 r = ink_rect(p_id);
		if (p_filter >= 0) {
			r = r.merge(out.filters[p_filter].rect);
		}
		const Vector2 from(Math::floor(r.position.x), Math::floor(r.position.y));
		const Vector2 to(Math::ceil(r.position.x + r.size.x), Math::ceil(r.position.y + r.size.y));
		if (to.x - from.x < 1.0f || to.y - from.y < 1.0f) {
			return -1;
		}
		ViewportSpec vs;
		vs.rect = Rect2(from, Vector2(MIN(to.x - from.x, 8192.0f), MIN(to.y - from.y, 8192.0f)));
		vs.transform = p_style.transform.is_empty() ? Transform2D() : html_ui_build_transform(p_style, box(p_id).border_rect);
		vs.opacity = CLAMP(p_style.opacity, 0.0f, 1.0f) * inherited_alpha; // the shader ignores what the page's items inherit
		vs.blend = p_blend;
		vs.hash = html_ui_hash_viewport_spec(vs);
		out.viewports.push_back(vs);
		return out.viewports.size() - 1;
	}

	// `backdrop-filter`: the PAINT_BACKDROP_FILTER op's FilterSpec, covering the border box (with its radii), or -1.
	int add_backdrop_filter(const Box &p_box, const ComputedStyle &p_style, const RoundedRect &p_shape) {
		FilterSpec spec;
		float margin[4];
		if (!html_ui_compile_filters(p_style.backdrop_filter, spec, margin)) {
			return -1;
		}
		spec.shadow_count = 0; // a drop shadow of the backdrop would be cast outside the panel, which is not drawn
		spec.backdrop = true;
		spec.rect = p_shape.rect;
		for (int i = 0; i < 4; i++) {
			spec.radii[i] = p_shape.radii[i].x;
		}
		spec.strength = CLAMP(p_style.opacity, 0.0f, 1.0f);
		spec.hash = html_ui_hash_filter_spec(spec);
		out.filters.push_back(spec);
		return out.filters.size() - 1;
	}

	// Paints p_id as a unit (CSS 2 Appendix E "as if it created a new stacking context").
	void paint_atomic(BoxId p_id) {
		if (UpdateBudget::exceeded()) {
			return; // Over time (dom/html_limits.h): the view drops this list and keeps the last frame.
		}
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		const bool sc = is_stacking_context(p_id);
		const bool clip = clips(p_id);
		if (st && st->content_visibility == CONTENT_VISIBILITY_AUTO && visible.valid && !visible.rect.grow(VISIBLE_MARGIN).intersects(b.border_rect)) {
			return; // content-visibility: auto, and nowhere near the part that can be seen: nothing of it is painted.
		}
		if (st && !st->box_reflect.none && reflect_depth == 0 && p_id != root_box && b.type != BOX_TEXT && !b.anonymous) {
			paint_reflection(p_id, b, *st);
		}
		const int material = st ? add_material(b, *st) : -1;
		// A -godot-material takes the layer's one material: it wins over a filter on the same element.
		RoundedRect own_clip;
		if (clip && st && !st->filter.is_empty()) {
			own_clip = inset_shape(make_border_shape(b, *st), b.border);
		}
		const int filter_index = (st && material < 0 && !st->filter.is_empty()) ? add_filter(p_id, *st, &own_clip) : -1;
		// mask-image: a canvas group like a filter or a material, so one of those on the element, or a group around it, wins over the mask.
		ResolvedClip path_clip;
		bool has_path_clip = false;
		if (st && b.type != BOX_TEXT && !b.anonymous && st->clip_path.kind != ClipPath::NONE) {
			has_path_clip = html_ui_resolve_clip_path(b, *st, path_clip);
		}
		const int mask_index = (st && material < 0 && filter_index < 0 && real_depth == 0 && b.type != BOX_TEXT && !b.anonymous && st->has_mask() && p_id != root_box) ? add_mask(p_id, *st, has_path_clip ? &path_clip : nullptr) : -1;
		// mix-blend-mode and isolation: a viewport layer takes the element's opacity and transform (they apply to its picture as it is
		// composited); a filter or material stays inside it.
		int viewport_index = -1;
		if (st && p_id != root_box && b.type != BOX_TEXT && !b.anonymous && real_depth == 0) {
			const bool isolate = st->isolation_isolate || (!isolate_needed.is_empty() && isolate_needed[p_id]);
			if (st->mix_blend_mode != BLEND_NORMAL || isolate) {
				viewport_index = add_viewport_layer(p_id, *st, st->mix_blend_mode, filter_index);
			}
		}
		const bool viewport_layer = viewport_index >= 0;
		const float inner_opacity = viewport_layer ? 1.0f : (st ? st->opacity : 1.0f);
		const bool inner_transform = st && !st->transform.is_empty() && !viewport_layer;
		const bool layer = st && (inner_opacity < 1.0f || inner_transform || material >= 0 || filter_index >= 0 || mask_index >= 0);
		const bool layer_is_group = st && (inner_opacity < 1.0f || material >= 0 || filter_index >= 0 || mask_index >= 0);
		const bool own_outlines = sc;
		Vector<PaintOp> saved_outlines;
		if (own_outlines) {
			saved_outlines = outline_ops;
			outline_ops.clear();
		}
		// backdrop-filter: the backdrop is what has been painted so far, so the pass comes before the element's own painting, and
		// outside its group when it has one (a group has no back buffer to read).
		int backdrop_index = -1;
		RoundedRect border_shape;
		if (st && !st->backdrop_filter.is_empty() && group_depth == 0 && b.type != BOX_TEXT && !b.anonymous) {
			border_shape = make_border_shape(b, *st);
			backdrop_index = add_backdrop_filter(b, *st, border_shape);
		}
		const Transform2D layer_xform = (st && !st->transform.is_empty()) ? html_ui_build_transform(*st, b.border_rect) : Transform2D();
		auto emit_backdrop = [&]() {
			PaintOp op;
			op.type = PAINT_BACKDROP_FILTER;
			op.box = p_id;
			op.shape = border_shape;
			op.filter_index = backdrop_index;
			emit(op);
		};
		if (backdrop_index >= 0 && (layer_is_group || viewport_layer)) {
			push_layer(p_id, 1.0f, layer_xform);
			emit_backdrop();
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		if (viewport_layer) {
			// the layer's own transform and rect are the ViewportSpec's, applied where its picture is drawn
			push_layer(p_id, 1.0f, Transform2D(), -1, out.viewports[viewport_index].rect, -1, viewport_index);
		}
		if (layer) {
			push_layer(p_id, inner_opacity, inner_transform ? layer_xform : Transform2D(), material, b.border_rect.grow(MAX(st->godot_material_margin, 0.0f)), filter_index, -1, mask_index);
		}
		if (backdrop_index >= 0 && !layer_is_group && !viewport_layer) {
			emit_backdrop();
		}
		bool path_clip_group = false;
		if (has_path_clip && mask_index >= 0) {
			has_path_clip = false; // folded into the mask layer
		} else if (has_path_clip) {
			path_clip_group = push_path_clip(path_clip, p_id);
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
		bool rounded_clip = false;
		if (clip && st) {
			padding = inset_shape(make_border_shape(b, *st), b.border);
			push_clip(padding, p_id);
			rounded_clip = padding.is_rounded() && real_depth == 0;
			if (rounded_clip) {
				group_depth++; // a rounded clip is a canvas group too, and groups do not nest: what is inside is one level deeper
				real_depth++;
			}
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
			if (v || h || b.scrollbar.left != 0.0f || b.scrollbar.right != 0.0f || b.scrollbar.bottom != 0.0f) {
				if (!emit_scrollbars(p_id)) {
					emit_scrollbar_thumbs(padding.rect, b.scroll_size, b.scroll_offset, v, h, st->direction == DIRECTION_RTL);
				}
			}
			emit_simple(PAINT_POP_CLIP, p_id);
			if (rounded_clip) {
				group_depth--;
				real_depth--;
			}
		}

		if (own_outlines) {
			for (const PaintOp &op : outline_ops) {
				emit(op);
			}
			outline_ops = saved_outlines;
		}
		if (has_path_clip) {
			emit_simple(PAINT_POP_CLIP, p_id);
			if (path_clip_group) {
				group_depth--;
				real_depth--;
			}
		}
		if (layer) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		if (viewport_layer) {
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
			emit_background_layer(layer, shape, origin, origin, st->image_rendering >= 3);
		}
	}

	// Something blends (mix-blend-mode on a box that is not the root): each stacking context directly above a blending box must be
	// isolated, or the box would blend with the page behind the context instead of with the context's own content.
	void find_isolated_contexts() {
		isolate_needed.clear();
		for (uint32_t i = 0; i < tree.boxes.size(); i++) {
			const Box &b = tree.boxes[i];
			if (!b.style || (BoxId)i == root_box || b.type == BOX_TEXT || b.anonymous || b.style->mix_blend_mode == BLEND_NORMAL) {
				continue;
			}
			if (isolate_needed.is_empty()) {
				isolate_needed.resize(tree.boxes.size());
				for (uint32_t k = 0; k < isolate_needed.size(); k++) {
					isolate_needed[k] = 0;
				}
			}
			for (BoxId a = b.parent; a != INVALID_BOX; a = box(a).parent) {
				if (a != root_box && is_stacking_context(a)) {
					isolate_needed[a] = 1;
					break;
				}
				if (a == root_box) {
					break;
				}
			}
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
		find_isolated_contexts();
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
		if (root_style && root_style->overflow_y != OVERFLOW_HIDDEN && root_style->overflow_y != OVERFLOW_CLIP && !emit_scrollbars(0)) {
			emit_scrollbar_thumbs(Rect2(Vector2(), viewport), tree.document_scroll_size, icb.scroll_offset, true, root_style->overflow_x != OVERFLOW_HIDDEN && root_style->overflow_x != OVERFLOW_CLIP, root_style->direction == DIRECTION_RTL);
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
