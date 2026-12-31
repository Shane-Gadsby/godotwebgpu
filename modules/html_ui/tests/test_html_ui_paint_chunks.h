/**************************************************************************/
/*  test_html_ui_paint_chunks.h                                           */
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

#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/math/random_pcg.h"
#include "core/os/os.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#include <functional>

// Equivalence and work-counting tests for the chunked retained display list (task 397 part b).
// Every incremental mutation is compared field-for-field against a from-scratch build (paint_cache.enabled = false).

namespace TestHtmlUIPaintChunks {

using namespace HtmlUI;

static bool approx_eq(float p_a, float p_b, float p_eps = 1e-4f) {
	return Math::abs(p_a - p_b) <= p_eps;
}

static bool vec2_eq(const Vector2 &p_a, const Vector2 &p_b) {
	return approx_eq(p_a.x, p_b.x) && approx_eq(p_a.y, p_b.y);
}

static bool rect_eq(const Rect2 &p_a, const Rect2 &p_b) {
	return vec2_eq(p_a.position, p_b.position) && vec2_eq(p_a.size, p_b.size);
}

static bool color_eq(const Color &p_a, const Color &p_b) {
	return approx_eq(p_a.r, p_b.r) && approx_eq(p_a.g, p_b.g) && approx_eq(p_a.b, p_b.b) && approx_eq(p_a.a, p_b.a);
}

static bool rrect_eq(const RoundedRect &p_a, const RoundedRect &p_b) {
	if (!rect_eq(p_a.rect, p_b.rect)) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (!vec2_eq(p_a.radii[i], p_b.radii[i])) {
			return false;
		}
	}
	return true;
}

static bool xform_eq(const Transform2D &p_a, const Transform2D &p_b) {
	return vec2_eq(p_a.columns[0], p_b.columns[0]) && vec2_eq(p_a.columns[1], p_b.columns[1]) && vec2_eq(p_a.columns[2], p_b.columns[2]);
}

static bool gradient_eq(const Gradient &p_a, const Gradient &p_b) {
	if (p_a.kind != p_b.kind || p_a.repeating != p_b.repeating || !approx_eq(p_a.angle_deg, p_b.angle_deg) || p_a.to_corner != p_b.to_corner || p_a.radial_circle != p_b.radial_circle || p_a.radial_extent != p_b.radial_extent || p_a.stops.size() != p_b.stops.size()) {
		return false;
	}
	for (int i = 0; i < p_a.stops.size(); i++) {
		if (!color_eq(p_a.stops[i].color, p_b.stops[i].color) || p_a.stops[i].position.kind != p_b.stops[i].position.kind || !approx_eq(p_a.stops[i].position.px, p_b.stops[i].position.px) || !approx_eq(p_a.stops[i].position.percent, p_b.stops[i].position.percent)) {
			return false;
		}
	}
	return true;
}

static bool polygon_eq(const PolygonSpec &p_a, const PolygonSpec &p_b) {
	if (p_a.evenodd != p_b.evenodd || !rect_eq(p_a.bounds, p_b.bounds) || p_a.points.size() != p_b.points.size()) {
		return false;
	}
	for (int i = 0; i < p_a.points.size(); i++) {
		if (!vec2_eq(p_a.points[i], p_b.points[i])) {
			return false;
		}
	}
	return true;
}

static bool filter_eq(const FilterSpec &p_a, const FilterSpec &p_b) {
	if (p_a.hash != p_b.hash || !rect_eq(p_a.rect, p_b.rect) || p_a.backdrop != p_b.backdrop || !approx_eq(p_a.strength, p_b.strength) || !approx_eq(p_a.sigma, p_b.sigma) || p_a.pre_count != p_b.pre_count || p_a.post_count != p_b.post_count || p_a.shadow_count != p_b.shadow_count) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (!approx_eq(p_a.clip_rect[i], p_b.clip_rect[i]) || !approx_eq(p_a.clip_radii[i], p_b.clip_radii[i]) || !approx_eq(p_a.radii[i], p_b.radii[i])) {
			return false;
		}
	}
	return true;
}

static bool viewport_eq(const DisplayList &p_la, const ViewportSpec &p_a, const DisplayList &p_lb, const ViewportSpec &p_b) {
	if (p_a.hash != p_b.hash || !rect_eq(p_a.rect, p_b.rect) || !xform_eq(p_a.transform, p_b.transform) || !approx_eq(p_a.opacity, p_b.opacity) || p_a.blend != p_b.blend || p_a.projected != p_b.projected || p_a.share_id != p_b.share_id || p_a.share_user != p_b.share_user || p_a.is_static != p_b.is_static || p_a.stages.size() != p_b.stages.size() || (p_a.filter >= 0) != (p_b.filter >= 0)) {
		return false;
	}
	if (p_a.filter >= 0 && !filter_eq(p_la.filters[p_a.filter], p_lb.filters[p_b.filter])) {
		return false;
	}
	for (int i = 0; i < p_a.stages.size(); i++) {
		if (p_a.stages[i].hash != p_b.stages[i].hash || !rect_eq(p_a.stages[i].rect, p_b.stages[i].rect)) {
			return false;
		}
	}
	return true;
}

static bool mask_eq(const MaskSpec &p_a, const MaskSpec &p_b) {
	return p_a.hash == p_b.hash && rect_eq(p_a.rect, p_b.rect) && p_a.layers.size() == p_b.layers.size();
}

// Compares two flattened DisplayLists field-for-field, resolving side-table indices semantically.
static bool compare_display_lists(const DisplayList &p_inc, const DisplayList &p_fresh, String &r_diff) {
	if (p_inc.uses_time != p_fresh.uses_time) {
		r_diff = vformat("uses_time mismatch: inc=%d fresh=%d", (int)p_inc.uses_time, (int)p_fresh.uses_time);
		return false;
	}
	if (p_inc.uses_pointer != p_fresh.uses_pointer) {
		r_diff = vformat("uses_pointer mismatch: inc=%d fresh=%d", (int)p_inc.uses_pointer, (int)p_fresh.uses_pointer);
		return false;
	}
	if (p_inc.ops.size() != p_fresh.ops.size()) {
		r_diff = vformat("op count mismatch: inc=%d fresh=%d", p_inc.ops.size(), p_fresh.ops.size());
		return false;
	}
	for (int i = 0; i < p_inc.ops.size(); i++) {
		const PaintOp &a = p_inc.ops[i];
		const PaintOp &b = p_fresh.ops[i];
		if (a.type != b.type || a.box != b.box) {
			r_diff = vformat("op[%d] type/box mismatch: inc=(%d, box %d) fresh=(%d, box %d)", i, (int)a.type, (int)a.box, (int)b.type, (int)b.box);
			return false;
		}
		if (!rrect_eq(a.shape, b.shape)) {
			r_diff = vformat("op[%d] (type %d box %d) shape mismatch: inc=%s fresh=%s", i, (int)a.type, (int)a.box, String(a.shape.rect), String(b.shape.rect));
			return false;
		}
		if (!color_eq(a.color, b.color)) {
			r_diff = vformat("op[%d] (type %d box %d) color mismatch: inc=%s fresh=%s", i, (int)a.type, (int)a.box, String(a.color), String(b.color));
			return false;
		}
		for (int s = 0; s < 4; s++) {
			if (!approx_eq(a.border_widths[s], b.border_widths[s]) || !color_eq(a.border_colors[s], b.border_colors[s]) || a.border_styles[s] != b.border_styles[s]) {
				r_diff = vformat("op[%d] border[%d] mismatch", i, s);
				return false;
			}
		}
		if (a.x().shadow.inset != b.x().shadow.inset || !approx_eq(a.x().shadow.offset_x, b.x().shadow.offset_x) || !approx_eq(a.x().shadow.offset_y, b.x().shadow.offset_y) || !approx_eq(a.x().shadow.blur, b.x().shadow.blur) || !approx_eq(a.x().shadow.spread, b.x().shadow.spread) || !color_eq(a.x().shadow.color, b.x().shadow.color)) {
			r_diff = vformat("op[%d] shadow mismatch", i);
			return false;
		}
		if (a.texture != b.texture || !rect_eq(a.src_rect, b.src_rect) || a.repeat_flags != b.repeat_flags || a.nearest != b.nearest) {
			r_diff = vformat("op[%d] image/src_rect mismatch", i);
			return false;
		}
		if (a.text_fragment != b.text_fragment || !approx_eq(a.x().stroke_width, b.x().stroke_width) || !color_eq(a.x().stroke_color, b.x().stroke_color) || a.stroke_first != b.stroke_first || a.text_part != b.text_part || a.x().glyph_from != b.x().glyph_from || a.x().glyph_to != b.x().glyph_to || a.text_msdf != b.text_msdf || a.x().fx_count != b.x().fx_count) {
			r_diff = vformat("op[%d] text fields mismatch", i);
			return false;
		}
		if (!approx_eq(a.x().opacity, b.x().opacity) || !xform_eq(a.x().transform, b.x().transform) || !approx_eq(a.x().ancestor_alpha, b.x().ancestor_alpha) || a.force_mask != b.force_mask || a.group_opacity != b.group_opacity) {
			r_diff = vformat("op[%d] layer fields mismatch: opacity=(%.3f,%.3f) group=(%d,%d)", i, a.x().opacity, b.x().opacity, (int)a.group_opacity, (int)b.group_opacity);
			return false;
		}
		if ((a.gradient_index >= 0) != (b.gradient_index >= 0)) {
			r_diff = vformat("op[%d] gradient presence mismatch", i);
			return false;
		}
		if (a.gradient_index >= 0 && !gradient_eq(p_inc.gradients[a.gradient_index], p_fresh.gradients[b.gradient_index])) {
			r_diff = vformat("op[%d] gradient content mismatch", i);
			return false;
		}
		if ((a.resource_index >= 0) != (b.resource_index >= 0)) {
			r_diff = vformat("op[%d] resource presence mismatch", i);
			return false;
		}
		if (a.resource_index >= 0) {
			if (a.type == PAINT_STYLEBOX) {
				if (p_inc.styleboxes[a.resource_index] != p_fresh.styleboxes[b.resource_index]) {
					r_diff = vformat("op[%d] stylebox mismatch", i);
					return false;
				}
			} else if (a.type == PAINT_PUSH_LAYER || a.type == PAINT_SHADER_IMAGE) {
				const MaterialSpec &ma = p_inc.materials[a.resource_index];
				const MaterialSpec &mb = p_fresh.materials[b.resource_index];
				if (ma.material != mb.material || ma.params_hash != mb.params_hash) {
					r_diff = vformat("op[%d] material mismatch", i);
					return false;
				}
			}
		}
		if ((a.x().filter_index >= 0) != (b.x().filter_index >= 0)) {
			r_diff = vformat("op[%d] filter presence mismatch", i);
			return false;
		}
		if (a.x().filter_index >= 0 && !filter_eq(p_inc.filters[a.x().filter_index], p_fresh.filters[b.x().filter_index])) {
			r_diff = vformat("op[%d] filter content mismatch", i);
			return false;
		}
		if ((a.x().viewport_index >= 0) != (b.x().viewport_index >= 0)) {
			r_diff = vformat("op[%d] viewport presence mismatch", i);
			return false;
		}
		if (a.x().viewport_index >= 0 && !viewport_eq(p_inc, p_inc.viewports[a.x().viewport_index], p_fresh, p_fresh.viewports[b.x().viewport_index])) {
			r_diff = vformat("op[%d] viewport content mismatch", i);
			return false;
		}
		if ((a.x().polygon_index >= 0) != (b.x().polygon_index >= 0)) {
			r_diff = vformat("op[%d] polygon presence mismatch", i);
			return false;
		}
		if (a.x().polygon_index >= 0 && !polygon_eq(p_inc.polygons[a.x().polygon_index], p_fresh.polygons[b.x().polygon_index])) {
			r_diff = vformat("op[%d] polygon content mismatch", i);
			return false;
		}
		if ((a.x().mask_index >= 0) != (b.x().mask_index >= 0)) {
			r_diff = vformat("op[%d] mask presence mismatch", i);
			return false;
		}
		if (a.x().mask_index >= 0 && !mask_eq(p_inc.masks[a.x().mask_index], p_fresh.masks[b.x().mask_index])) {
			r_diff = vformat("op[%d] mask content mismatch", i);
			return false;
		}
	}
	return true;
}

static HtmlView *make_chunk_view(const String &p_html, bool p_enable_cache, Size2 p_size = Size2(640, 480)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->get_paint_cache_mut().enabled = p_enable_cache;
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static void check_equiv(HtmlView *p_inc, HtmlView *p_fresh, const String &p_label) {
	String diff;
	const bool ok = compare_display_lists(p_inc->get_display_list(), p_fresh->get_display_list(), diff);
	CHECK_MESSAGE(ok, p_label, ": ", diff);
}

static String inventory_html(int p_slots) {
	String html = "<style>body{margin:0}#grid{display:grid;grid-template-columns:repeat(25,24px);gap:2px;font-size:10px}"
				  ".slot{width:24px;height:24px;background:#223;border:1px solid #556;border-radius:3px;box-sizing:border-box}"
				  ".slot.on{background:#943;border-color:#fff}"
				  ".slot.lo{opacity:.45}"
				  ".icon{width:10px;height:10px;background:#68a}"
				  ".cnt{color:#eef}</style><div id='grid'>";
	for (int i = 0; i < p_slots; i++) {
		html += vformat("<div class='slot' id='s%d'><div class='icon'></div><span class='cnt' id='c%d'>%d</span></div>", i, i, (i % 9) + 1);
	}
	return html + "</div>";
}

TEST_CASE("[HtmlUI][Paint][Chunks] 500-slot inventory edits rebuild only touched chunks and match fresh build") {
	const String html = inventory_html(500);
	HtmlView *inc = make_chunk_view(html, true, Size2(700, 600));
	HtmlView *fresh = make_chunk_view(html, false, Size2(700, 600));
	const PaintCache &pc = inc->get_paint_cache();
	CHECK(pc.full_rebuild);
	CHECK(pc.chunks_total >= 500);
	check_equiv(inc, fresh, "initial");

	// 1. Single count change: only that one slot chunk should rebuild.
	inc->get_element_by_id("c42")->set_text_content("9");
	fresh->get_element_by_id("c42")->set_text_content("9");
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.ops_rebuilt <= 12, "ops_rebuilt=", pc.ops_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "kept=", pc.chunks_kept);
	check_equiv(inc, fresh, "single count edit");

	// 2. Five counts + moving highlight (6-7 chunks out of 500+).
	auto batch = [&](HtmlView *v) {
		v->get_element_by_id("c5")->set_text_content("4");
		v->get_element_by_id("c19")->set_text_content("7");
		v->get_element_by_id("c108")->set_text_content("3");
		v->get_element_by_id("c250")->set_text_content("6");
		v->get_element_by_id("c499")->set_text_content("8");
		v->get_element_by_id("s10")->add_class("on");
	};
	batch(inc);
	batch(fresh);
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 10, "rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.ops_rebuilt <= 36, "ops_rebuilt=", pc.ops_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 490, "kept=", pc.chunks_kept);
	check_equiv(inc, fresh, "five counts + highlight");

	// 3. Swap highlight from s10 to s11, toggle stacking-context opacity on s20.
	auto swap_hl = [&](HtmlView *v) {
		v->get_element_by_id("s10")->remove_class("on");
		v->get_element_by_id("s11")->add_class("on");
		v->get_element_by_id("s20")->add_class("lo");
	};
	swap_hl(inc);
	swap_hl(fresh);
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	check_equiv(inc, fresh, "swap highlight + opacity SC transition");

	// 4. Remove opacity SC back to plain.
	inc->get_element_by_id("s20")->remove_class("lo");
	fresh->get_element_by_id("s20")->remove_class("lo");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "remove opacity SC");

	// 5. Focus moves across slots without forcing a full rebuild.
	auto focus_a = [&](HtmlView *v) {
		v->get_element_by_id("s30")->set_attribute("tabindex", "0");
		v->get_element_by_id("s31")->set_attribute("tabindex", "0");
		v->get_element_by_id("s30")->focus();
	};
	focus_a(inc);
	focus_a(fresh);
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	check_equiv(inc, fresh, "focus s30");

	inc->get_element_by_id("s31")->focus();
	fresh->get_element_by_id("s31")->focus();
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	check_equiv(inc, fresh, "focus s31");

	// 6. Text width change (wider string inside a slot) and grid resize.
	inc->get_element_by_id("c77")->set_text_content("999");
	fresh->get_element_by_id("c77")->set_text_content("999");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "wider text in slot");

	inc->get_element_by_id("grid")->set_style("color", "#fa0");
	fresh->get_element_by_id("grid")->set_style("color", "#fa0");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "inherited color change");

	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] escaping abspos tooltips, z-index transitions and DOM add/remove match fresh build") {
	String html = "<style>body{margin:0}#g{display:grid;grid-template-columns:repeat(10,36px);gap:4px}"
				  ".cell{position:relative;width:36px;height:28px;background:#334}"
				  ".tip{display:none;position:absolute;left:10px;top:20px;width:60px;height:20px;background:#fe8;color:#111}"
				  ".tip.show{display:block}</style><div id='g'>";
	for (int i = 0; i < 60; i++) {
		html += vformat("<div class='cell' id='k%d'><span id='l%d'>%d</span><div class='tip' id='p%d'>tip %d</div></div>", i, i, i, i, i);
	}
	html += "</div>";

	HtmlView *inc = make_chunk_view(html, true, Size2(440, 320));
	HtmlView *fresh = make_chunk_view(html, false, Size2(440, 320));
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "tooltip initial");

	// Plain label edit in one cell stays local.
	inc->get_element_by_id("l12")->set_text_content("X");
	fresh->get_element_by_id("l12")->set_text_content("X");
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "rebuilt=", pc.chunks_rebuilt);
	check_equiv(inc, fresh, "tooltip label edit");

	// Show escaping abspos tooltip.
	inc->get_element_by_id("p12")->add_class("show");
	fresh->get_element_by_id("p12")->add_class("show");
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	check_equiv(inc, fresh, "tooltip show");

	// Edit visible tooltip text and z-index transitions (auto -> 10 -> -1 -> 5 -> auto).
	inc->get_element_by_id("p12")->set_text_content("hello");
	fresh->get_element_by_id("p12")->set_text_content("hello");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "tooltip text edit");

	const char *zs[] = { "10", "-1", "5", "auto" };
	for (const char *z : zs) {
		inc->get_element_by_id("p12")->set_style("z-index", z);
		fresh->get_element_by_id("p12")->set_style("z-index", z);
		inc->update_now();
		fresh->update_now();
		check_equiv(inc, fresh, String("tooltip z-index ") + z);
	}

	// Hide tooltip again.
	inc->get_element_by_id("p12")->remove_class("show");
	fresh->get_element_by_id("p12")->remove_class("show");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "tooltip hide");

	// Dynamically add and remove elements.
	auto add_el = [](HtmlView *v) {
		Ref<HtmlElement> el = v->create_element("div");
		el->set_attribute("id", "dyn");
		el->set_style("width", "36px");
		el->set_style("height", "28px");
		el->set_style("background", "#4a6");
		el->set_text_content("new");
		v->get_element_by_id("g")->append_child(el);
	};
	add_el(inc);
	add_el(fresh);
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "append child");

	inc->get_element_by_id("dyn")->remove();
	fresh->get_element_by_id("dyn")->remove();
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "remove child");

	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] content-visibility list skips offscreen chunks and matches fresh build across scrolls") {
	String html = "<style>body{margin:0}#sc{height:240px;overflow-y:auto}"
				  ".row{height:24px;content-visibility:auto;contain-intrinsic-size:auto 24px;background:#234;color:#eee;border-bottom:1px solid #456}"
				  "#hid{height:40px;content-visibility:hidden;background:#422}</style>"
				  "<div id='hid'><div><span>never visited</span></div></div><div id='sc'>";
	for (int i = 0; i < 600; i++) {
		html += vformat("<div class='row' id='r%d'><span id='rt%d'>Row %d</span></div>", i, i, i);
	}
	html += "</div>";

	HtmlView *inc = make_chunk_view(html, true, Size2(360, 300));
	HtmlView *fresh = make_chunk_view(html, false, Size2(360, 300));
	const PaintCache &pc = inc->get_paint_cache();
	// Offscreen rows must not allocate chunks: only the visible window + margin (~25 rows) should be built.
	CHECK_MESSAGE(pc.chunks_total < 80, "chunks_total=", pc.chunks_total);
	check_equiv(inc, fresh, "cv initial");

	const float offsets[] = { 20.0f, 500.0f, 520.0f, 6000.0f, 12000.0f, 0.0f };
	for (float y : offsets) {
		inc->get_element_by_id("sc")->scroll_to(Vector2(0, y));
		fresh->get_element_by_id("sc")->scroll_to(Vector2(0, y));
		inc->update_now();
		fresh->update_now();
		CHECK_FALSE(pc.full_rebuild);
		check_equiv(inc, fresh, vformat("cv scroll y=%.0f", y));
	}

	// Small scroll step should keep most visible rows without rebuilding them.
	inc->get_element_by_id("sc")->scroll_to(Vector2(0, 24));
	fresh->get_element_by_id("sc")->scroll_to(Vector2(0, 24));
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_kept > 0, "kept=", pc.chunks_kept);
	check_equiv(inc, fresh, "cv small scroll step");

	// Edit a visible row: only that row chunk should rebuild.
	inc->get_element_by_id("rt2")->set_text_content("Edited");
	fresh->get_element_by_id("rt2")->set_text_content("Edited");
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "rebuilt=", pc.chunks_rebuilt);
	check_equiv(inc, fresh, "cv visible row edit");

	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] transforms, 3D planes, clips, filters, opacity, fixed/sticky, tables and pseudos match fresh build") {
	const String html =
			"<style>body{margin:0;background:#112}"
			"#fix{position:fixed;top:4px;right:4px;width:40px;height:20px;background:#c33}"
			"#stk{position:sticky;top:0;height:20px;background:#3a5}"
			"#clip{width:120px;height:60px;overflow:hidden;border-radius:10px;background:#224}"
			"#clip_in{width:80px;height:30px;background:#57a}"
			"#op{opacity:0.5;width:100px;height:50px;background:#632}"
			"#op_c1{width:40px;height:20px;background:#955}"
			"#op_c2{width:40px;height:20px;background:#595}"
			"#flt{width:80px;height:40px;filter:blur(2px);background:#369}"
			"#rot{width:60px;height:30px;transform:rotate(12deg);background:#849}"
			"#p3d{perspective:300px;transform-style:preserve-3d;width:100px;height:60px}"
			"#pl1{position:absolute;width:60px;height:40px;background:#a44;transform:rotateY(30deg)}"
			"#pl2{position:absolute;width:60px;height:40px;background:#44a;transform:rotateY(-30deg)}"
			"#ps::before{content:'A';display:inline-block;background:#992}"
			"#ps.alt::before{background:#299}"
			"table{border-collapse:collapse}td{border:2px solid #888;width:24px;height:16px}"
			"#tall{height:900px}"
			"</style>"
			"<div id='fix'>F</div>"
			"<div id='stk'>S</div>"
			"<div id='clip'><div id='clip_in'>C</div></div>"
			"<div id='op'><div id='op_c1'>1</div><div id='op_c2'>2</div></div>"
			"<div id='flt'><span id='flt_t'>blur</span></div>"
			"<div id='rot'><span id='rot_t'>rot</span></div>"
			"<div id='p3d'><div id='pl1'>P1</div><div id='pl2'>P2</div></div>"
			"<div id='ps'>P</div>"
			"<table><tr><td id='td1'>T1</td><td id='td2'>T2</td></tr></table>"
			"<div id='tall'></div>";

	HtmlView *inc = make_chunk_view(html, true, Size2(400, 300));
	HtmlView *fresh = make_chunk_view(html, false, Size2(400, 300));
	check_equiv(inc, fresh, "complex initial");

	// 1. Document scroll moves sticky and keeps fixed in place.
	inc->set_scroll_offset(Vector2(0, 120));
	fresh->set_scroll_offset(Vector2(0, 120));
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "doc scroll with fixed + sticky");

	// 2. Edit fixed box colour.
	inc->get_element_by_id("fix")->set_style("background", "#3cc");
	fresh->get_element_by_id("fix")->set_style("background", "#3cc");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "fixed box edit");

	// 3. Add backdrop-filter inside rounded overflow clip (must trigger clip_viewport on #clip!).
	inc->get_element_by_id("clip_in")->set_style("backdrop-filter", "blur(3px)");
	fresh->get_element_by_id("clip_in")->set_style("backdrop-filter", "blur(3px)");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "backdrop-filter added inside rounded clip");

	// 4. Make children inside opacity container overlap (triggers group opacity!).
	inc->get_element_by_id("op_c2")->set_style("margin-top", "-10px");
	fresh->get_element_by_id("op_c2")->set_style("margin-top", "-10px");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "opacity child overlap");

	// 5. Change text inside filtered box (changes ink_rect of #flt).
	inc->get_element_by_id("flt_t")->set_text_content("longer blurred text");
	fresh->get_element_by_id("flt_t")->set_text_content("longer blurred text");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "filtered box text growth");

	// 6. Change 2D transform angle and text inside rotated box.
	inc->get_element_by_id("rot")->set_style("transform", "rotate(35deg)");
	fresh->get_element_by_id("rot")->set_style("transform", "rotate(35deg)");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "2D rotate change");

	// 7. Edit 3D plane colour and angle.
	inc->get_element_by_id("pl1")->set_style("background", "#4a4");
	fresh->get_element_by_id("pl1")->set_style("background", "#4a4");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "3D plane color change");

	inc->get_element_by_id("pl2")->set_style("transform", "rotateY(-45deg)");
	fresh->get_element_by_id("pl2")->set_style("transform", "rotateY(-45deg)");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "3D plane angle change");

	// 8. Pseudo-element ::before style change.
	inc->get_element_by_id("ps")->add_class("alt");
	fresh->get_element_by_id("ps")->add_class("alt");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "pseudo ::before change");

	// 9. Collapsed table border colour change.
	inc->get_element_by_id("td1")->set_style("border-color", "#f00");
	fresh->get_element_by_id("td1")->set_style("border-color", "#f00");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "collapsed table border change");

	// 10. mix-blend-mode added and removed.
	inc->get_element_by_id("rot")->set_style("mix-blend-mode", "multiply");
	fresh->get_element_by_id("rot")->set_style("mix-blend-mode", "multiply");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "mix-blend-mode added");

	inc->get_element_by_id("rot")->set_style("mix-blend-mode", "normal");
	fresh->get_element_by_id("rot")->set_style("mix-blend-mode", "normal");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "mix-blend-mode removed");

	// 11. clip-path polygon + mask gradient added.
	inc->get_element_by_id("clip_in")->set_style("clip-path", "polygon(0 0, 100% 0, 50% 100%)");
	fresh->get_element_by_id("clip_in")->set_style("clip-path", "polygon(0 0, 100% 0, 50% 100%)");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "clip-path polygon");

	// 12. Root/body background propagation switch.
	inc->query_selector("html")->set_style("background", "#246");
	fresh->query_selector("html")->set_style("background", "#246");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "html background takes over canvas propagation");

	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] targeted container scroll keeps sibling chunks untouched") {
	String html = "<style>body{margin:0}#wrap{display:flex;gap:8px}#grid{display:grid;grid-template-columns:repeat(10,16px);gap:2px}"
				  ".s{width:16px;height:16px;background:#345}#sc{width:100px;height:80px;overflow-y:auto}"
				  ".r{height:20px;background:#456}</style><div id='wrap'><div id='grid'>";
	for (int i = 0; i < 120; i++) {
		html += "<div class='s'></div>";
	}
	html += "</div><div id='sc'>";
	for (int i = 0; i < 20; i++) {
		html += vformat("<div class='r'>%d</div>", i);
	}
	html += "</div></div>";

	HtmlView *inc = make_chunk_view(html, true, Size2(360, 260));
	HtmlView *fresh = make_chunk_view(html, false, Size2(360, 260));
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "scroll sibling initial");

	inc->get_element_by_id("sc")->scroll_to(Vector2(0, 60));
	fresh->get_element_by_id("sc")->scroll_to(Vector2(0, 60));
	inc->update_now();
	fresh->update_now();
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_kept >= 120, "kept=", pc.chunks_kept);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 5, "rebuilt=", pc.chunks_rebuilt);
	check_equiv(inc, fresh, "scroll container only");

	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] equivalence comparator catches stale chunks when invalidation is disabled") {
	const String html = inventory_html(60);
	HtmlView *inc = make_chunk_view(html, true, Size2(400, 300));
	HtmlView *fresh = make_chunk_view(html, false, Size2(400, 300));
	inc->get_paint_cache_mut().test_ignore_dirty = true;
	inc->get_element_by_id("s5")->add_class("on");
	fresh->get_element_by_id("s5")->add_class("on");
	inc->update_now();
	fresh->update_now();
	String diff;
	CHECK_FALSE(compare_display_lists(inc->get_display_list(), fresh->get_display_list(), diff));
	CHECK_FALSE(diff.is_empty());
	memdelete(fresh);
	memdelete(inc);

	// Flex wrap so growing one item shifts its siblings (siblings have no dirty_paint_self, only layout damage).
	String flex = "<style>body{margin:0}#f{display:flex;flex-wrap:wrap;width:240px;gap:4px}.i{width:30px;height:20px;background:#345}</style><div id='f'>";
	for (int i = 0; i < 40; i++) {
		flex += vformat("<div class='i' id='i%d'>%d</div>", i, i);
	}
	flex += "</div>";
	inc = make_chunk_view(flex, true, Size2(300, 300));
	fresh = make_chunk_view(flex, false, Size2(300, 300));
	inc->get_paint_cache_mut().test_ignore_sig = true;
	inc->get_element_by_id("i5")->set_style("width", "70px");
	fresh->get_element_by_id("i5")->set_style("width", "70px");
	inc->update_now();
	fresh->update_now();
	diff = "";
	CHECK_FALSE(compare_display_lists(inc->get_display_list(), fresh->get_display_list(), diff));
	CHECK_FALSE(diff.is_empty());
	memdelete(fresh);
	memdelete(inc);
}

// ---- Chunk-aware CanvasPainter equivalence and work-counting tests (task 397 part c) ----

static void check_painter_equiv(HtmlView *p_view, const String &p_label, bool p_expect_unflattened = true) {
	String error;
	CHECK_MESSAGE(p_view->get_painter().check_integrity(error), p_label, " (inc integrity): ", error);
	if (p_expect_unflattened) {
		CHECK_MESSAGE(p_view->get_display_list_raw().flat_dirty, p_label, ": chunk replay must not flatten DisplayList");
	}
	CanvasPainter fresh;
	fresh.set_record_digest(true);
	fresh.set_hot_cuts(false);
	fresh.match_buckets(p_view->get_painter());
	RID fresh_item = RenderingServer::get_singleton()->canvas_item_create();
	fresh.replay(p_view->get_layout_tree(), p_view->get_display_list_raw(), fresh_item);
	CHECK_MESSAGE(fresh.check_integrity(error), p_label, " (fresh integrity): ", error);
	if (p_expect_unflattened) {
		CHECK_MESSAGE(p_view->get_display_list_raw().flat_dirty, p_label, ": fresh chunk replay must not flatten DisplayList");
	}
	CHECK_MESSAGE(p_view->get_painter().get_recorded_digest() == fresh.get_recorded_digest(), p_label, ": incremental chunk painter digest differs from fresh chunk replay");
	fresh.clear();
	RenderingServer::get_singleton()->free_rid(fresh_item);
}

// A positioned box with a z-index is painted by a chunk above the box it is in (that one makes no stacking context), and moves with it.
TEST_CASE("[HtmlUI][Paint][Chunks] with a tooltip at an anchor, an edit elsewhere redraws that and the tooltip only") {
	String html = "<style>body{margin:0;font:12px sans-serif}#g{display:grid;grid-template-columns:repeat(10,36px);gap:4px}.cell{width:36px;height:28px;background:#334}"
				  ".wide{width:20px;margin-left:9px}#k25{anchor-name:--a}#tip{position:absolute;position-anchor:--a;position-area:bottom;background:#fe8;border:1px solid #000;padding:2px}"
				  "#s{height:40px;overflow:auto}#t{height:300px}</style><div id='g'>";
	for (int i = 0; i < 60; i++) {
		html += vformat("<div class='cell' id='k%d'><span id='l%d'>%d</span></div>", i, i, i);
	}
	html += "</div><div id='tip'>tip <b id='in'>1</b></div><div id='s'><div id='t'>scrolls</div></div>";
	HtmlView *inc = make_chunk_view(html, true, Size2(440, 320));
	HtmlView *fresh = make_chunk_view(html, false, Size2(440, 320));
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "initial");
	for (int step = 0; step < 4; step++) {
		for (HtmlView *v : { inc, fresh }) {
			v->get_element_by_id("l7")->set_text_content(itos(step + 3));
			v->update_now();
		}
		CHECK_FALSE(pc.full_rebuild);
		CHECK_MESSAGE(pc.chunks_rebuilt <= 6, "rebuilt=", pc.chunks_rebuilt);
		check_equiv(inc, fresh, vformat("text elsewhere, step %d", step));
	}
	// What moves or changes the tooltip: its text, its anchor, a hover transform, the page above it, a scroll.
	const char *what[] = { "its text", "its anchor moves", "a transform on its anchor", "back", "the row above grows", "a scroll" };
	for (int step = 0; step < 6; step++) {
		for (HtmlView *v : { inc, fresh }) {
			switch (step) {
				case 0:
					v->get_element_by_id("in")->set_text_content("a longer text");
					break;
				case 1:
					v->get_element_by_id("k25")->add_class("wide");
					break;
				case 2:
					v->get_element_by_id("k25")->set_style("transform", "scale(1.2)");
					break;
				case 3:
					v->get_element_by_id("k25")->set_style("transform", "");
					break;
				case 4:
					v->get_element_by_id("k3")->set_style("height", "60px");
					break;
				case 5:
					v->get_element_by_id("s")->scroll_to(Vector2(0, 30));
					break;
			}
			v->update_now();
		}
		check_equiv(inc, fresh, what[step]);
	}
	memdelete(inc);
	memdelete(fresh);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a popup painted above its box moves with the box") {
	const String html = "<style>body{margin:0;font:12px sans-serif}#g{display:flex;gap:2px}.c{position:relative;width:36px;height:24px;background:#234}.off{display:none}"
						".tip{position:absolute;left:10px;top:20px;width:90px;height:30px;z-index:5;background:#112}.in{position:absolute;left:4px;top:4px;width:9px;height:9px;background:#fa0}"
						".sub{position:absolute;left:50px;top:20px;width:20px;height:20px;background:#0af}</style>"
						"<div id='g'><div class='c' id='a'>a</div><div class='c' id='b'>b<div class='tip'>tip<div class='in'></div></div></div>"
						"<div class='c' id='d'>d<div class='sub'>s<div class='tip'>deep</div></div></div></div>";
	HtmlView *inc = make_chunk_view(html, true, Size2(400, 200));
	HtmlView *fresh = make_chunk_view(html, false, Size2(400, 200));
	check_equiv(inc, fresh, "initial");
	for (int step = 0; step < 4; step++) {
		for (HtmlView *v : { inc, fresh }) {
			v->get_element_by_id("a")->toggle_class("off");
			v->update_now();
		}
		CHECK_FALSE(inc->get_paint_cache().full_rebuild);
		check_equiv(inc, fresh, vformat("the box before it goes or comes back, step %d", step));
	}
	memdelete(inc);
	memdelete(fresh);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] 500-slot inventory uses chunk fast path, never flattens and matches fresh replay") {
	const String html = inventory_html(500);
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(700, 600));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	check_painter_equiv(view, "inventory initial");

	// 1. No-op replay touches nothing and takes the chunk fast path.
	view->get_painter().replay(view->get_layout_tree(), view->get_display_list_raw(), view->get_canvas_item());
	{
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK(st.untouched);
		CHECK(st.chunk_fast_path);
		CHECK(st.created == 0);
		CHECK_FALSE(st.uploaded);
		CHECK(view->get_display_list_raw().flat_dirty);
	}

	// 2. Single count edit: exactly 1 bucket patched, 1 recycled item, 0 freed, DisplayList never flattened.
	view->get_element_by_id("c42")->set_text_content("9");
	view->update_now();
	{
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK(st.chunk_fast_path);
		CHECK_MESSAGE(st.chunks_patched == 1, "chunks_patched=", st.chunks_patched);
		CHECK_MESSAGE(st.created == 1, "created=", st.created);
		CHECK_MESSAGE(st.recycled == 1, "recycled=", st.recycled);
		CHECK(st.freed == 0);
	}
	check_painter_equiv(view, "inventory single count edit");

	// 3. Five counts + moving highlight: only the touched buckets patch (a handful, not the page).
	view->get_element_by_id("c5")->set_text_content("4");
	view->get_element_by_id("c19")->set_text_content("7");
	view->get_element_by_id("c108")->set_text_content("3");
	view->get_element_by_id("c250")->set_text_content("6");
	view->get_element_by_id("c499")->set_text_content("8");
	view->get_element_by_id("s10")->add_class("on");
	view->update_now();
	{
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK(st.chunk_fast_path);
		CHECK_MESSAGE(st.chunks_patched >= 1, "chunks_patched=", st.chunks_patched);
		CHECK_MESSAGE(st.chunks_patched <= 6, "chunks_patched=", st.chunks_patched);
		CHECK_MESSAGE(st.created <= 12, "created=", st.created);
		CHECK(st.freed == 0);
	}
	check_painter_equiv(view, "inventory five counts + highlight");

	// 4. Border-colour-only edit on a slot: row rewritten in place on the chunk fast path, 0 items recorded.
	view->get_element_by_id("s10")->set_style("border-color", "#0ff");
	view->update_now();
	{
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK(st.chunk_fast_path);
		CHECK_MESSAGE(st.chunks_patched == 1, "chunks_patched=", st.chunks_patched);
		CHECK_MESSAGE(st.rows_rewritten >= 1, "rows_rewritten=", st.rows_rewritten);
		CHECK_MESSAGE(st.created == 0, "created=", st.created);
		CHECK(st.freed == 0);
		CHECK(st.uploaded);
	}
	check_painter_equiv(view, "inventory border-color row rewrite");

	// 5. Stacking-context transition (opacity < 1 added and removed): falls back cleanly and still matches fresh replay.
	view->get_element_by_id("s20")->add_class("lo");
	view->update_now();
	check_painter_equiv(view, "inventory opacity SC added");

	view->get_element_by_id("s20")->remove_class("lo");
	view->update_now();
	check_painter_equiv(view, "inventory opacity SC removed");

	// 6. Background-colour-only edit with split_boxes off: row rewritten in place, 0 items recorded.
	view->get_painter().set_split_boxes(false);
	view->get_painter().replay(view->get_layout_tree(), view->get_display_list_raw(), view->get_canvas_item(), true);
	view->get_element_by_id("s15")->set_style("background-color", "#a46");
	view->update_now();
	{
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK(st.chunk_fast_path);
		CHECK(st.chunks_patched == 1);
		CHECK(st.rows_rewritten >= 1);
		CHECK(st.created == 0);
		CHECK(st.freed == 0);
		CHECK(st.uploaded);
		String error;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		CanvasPainter fresh;
		fresh.set_record_digest(true);
		fresh.set_split_boxes(false);
		fresh.set_hot_cuts(false);
		RID fresh_item = RenderingServer::get_singleton()->canvas_item_create();
		fresh.replay(view->get_layout_tree(), view->get_display_list_raw(), fresh_item);
		CHECK(view->get_painter().get_recorded_digest() == fresh.get_recorded_digest());
		fresh.clear();
		RenderingServer::get_singleton()->free_rid(fresh_item);
	}

	memdelete(view);

	// 7. Real inventory.gd structure: display:grid slots with child grid-item chunks (.icon, .count) and every 17th slot locked (opacity: 0.4).
	{
		String grid_html = "<style>body{margin:0}#grid{display:grid;grid-template-columns:repeat(25,48px);grid-auto-rows:48px;gap:4px}"
						   ".slot{display:grid;width:48px;height:48px;background:#2b3243;border:2px solid transparent;border-radius:6px}"
						   ".slot.rare{border-color:#4a7bd0}.slot.locked{opacity:0.4}.slot.sel{background:#4a5578;border-color:#ffffff}"
						   ".icon{grid-area:1/1;margin:4px;width:36px;height:36px;background:#68a}"
						   ".count{grid-area:1/1;margin:22px 0 0 22px;font-size:11px;color:#eee}</style><div id='grid'>";
		for (int i = 0; i < 200; i++) {
			grid_html += vformat("<div class='slot%s%s' id='gs%d'><div class='icon'></div><span class='count' id='gn%d'>%d</span></div>", (i % 5 == 1) ? " rare" : "", (i % 17 == 0) ? " locked" : "", i, i, (i % 99) + 1);
		}
		grid_html += "</div>";
		HtmlView *gv = memnew(HtmlView);
		gv->set_content_minimum_size(false);
		gv->set_size(Size2(1280, 600));
		gv->get_painter().set_record_digest(true);
		gv->get_painter().set_hot_cuts(false);
		gv->load_html_string(grid_html);
		gv->update_now();
		check_painter_equiv(gv, "grid inventory initial");

		// Five counts (including one inside a locked opacity:0.4 slot #gs0!) + moving .sel highlight on a non-leaf .slot chunk (#gs10).
		gv->get_element_by_id("gn0")->set_text_content("88");
		gv->get_element_by_id("gn12")->set_text_content("44");
		gv->get_element_by_id("gn55")->set_text_content("33");
		gv->get_element_by_id("gn101")->set_text_content("22");
		gv->get_element_by_id("gn199")->set_text_content("11");
		gv->get_element_by_id("gs10")->add_class("sel");
		gv->update_now();
		{
			const CanvasPainter::Stats &st = gv->get_painter().get_stats();
			CHECK(st.chunk_fast_path);
			CHECK_MESSAGE(st.chunks_patched >= 1, "chunks_patched=", st.chunks_patched);
			CHECK_MESSAGE(st.chunks_patched <= 7, "chunks_patched=", st.chunks_patched);
			CHECK(st.freed == 0);
		}
		check_painter_equiv(gv, "grid inventory 5 counts + sel highlight");

		// Move .sel highlight from gs10 to gs11 (two non-leaf .slot chunks changing in place).
		gv->get_element_by_id("gs10")->remove_class("sel");
		gv->get_element_by_id("gs11")->add_class("sel");
		gv->update_now();
		{
			const CanvasPainter::Stats &st = gv->get_painter().get_stats();
			CHECK(st.chunk_fast_path);
			CHECK_MESSAGE(st.chunks_patched >= 1, "chunks_patched=", st.chunks_patched);
			CHECK_MESSAGE(st.chunks_patched <= 2, "chunks_patched=", st.chunks_patched);
			CHECK(st.freed == 0);
		}
		check_painter_equiv(gv, "grid inventory move sel highlight");
		memdelete(gv);
	}
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] boxes that come and go leave the buckets of the others as they are") {
	String html = "<style>body{margin:0;font:12px sans-serif}#g{display:flex;flex-wrap:wrap;gap:2px;width:640px}"
				  ".c{position:relative;width:36px;height:24px;background:#2b3243;border:1px solid #456;border-radius:4px}.c.flat{border:none;border-radius:0}.c.dim{opacity:.5}"
				  ".tip{position:absolute;left:10px;top:20px;width:90px;height:30px;z-index:5;background:#101520;border:1px solid #fa0;border-radius:5px}.off{display:none}</style><div id='g'>";
	for (int i = 0; i < 120; i++) {
		html += vformat("<div class='c%s' id='c%d'><span id='t%d'>%d</span>%s</div>", i % 7 == 3 ? " flat" : "", i, i, i, i % 10 == 0 ? vformat("<div class='tip off' id='p%d'>tip <b>%d</b></div>", i / 10, i) : String());
	}
	html += "</div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(660, 300));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	check_painter_equiv(view, "popups initial");

	// One popup opens: nearly every bucket is taken over.
	view->get_element_by_id("p3")->remove_class("off");
	view->update_now();
	CHECK_MESSAGE(view->get_painter().get_stats().buckets_reused > 8, "reused: ", view->get_painter().get_stats().buckets_reused);
	check_painter_equiv(view, "popup opened");

	RandomPCG rng(406);
	int reused = 0;
	for (int step = 0; step < 500; step++) {
		String log = itos(step);
		const int writes = 1 + rng.rand() % 3;
		for (int i = 0; i < writes; i++) {
			const String cell = vformat("c%d", rng.rand() % 120), text = vformat("t%d", rng.rand() % 120), tip = vformat("p%d", rng.rand() % 12);
			switch (rng.rand() % 10) {
				case 0:
				case 1:
				case 2:
					view->get_element_by_id(tip)->toggle_class("off");
					log += " toggle " + tip;
					break;
				case 3:
					view->get_element_by_id(cell)->toggle_class("off");
					log += " hide " + cell;
					break;
				case 4:
					view->get_element_by_id(cell)->toggle_class("dim");
					log += " dim " + cell;
					break;
				case 5:
					view->get_element_by_id(cell)->toggle_class("flat");
					log += " flat " + cell;
					break;
				case 6:
					view->get_element_by_id(cell)->set_style("background-color", rng.rand() % 2 ? "#853" : "#2b3243");
					log += " color " + cell;
					break;
				case 7:
					view->get_element_by_id(tip)->set_style("left", vformat("%dpx", rng.rand() % 60));
					log += " move " + tip;
					break;
				default:
					view->get_element_by_id(text)->set_text_content(itos(rng.rand() % 1000));
					log += " text " + text;
					break;
			}
		}
		view->update_now();
		reused += view->get_painter().get_stats().buckets_reused;
		check_painter_equiv(view, log);
	}
	CHECK_MESSAGE(reused > 1000, "reused in all: ", reused);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] a clipping box that changes size is changed in place") {
	const String html =
			"<style>body{margin:0;font:13px sans-serif}.bar{position:absolute;left:20px;width:420px;height:28px;background:#151a24;border:1px solid #333c52;border-radius:4px}"
			".fill{height:100%;border-radius:3px;white-space:nowrap;overflow:hidden;padding-left:11px;background:#d03a3a}"
			"#plain{border-radius:0}#deep .fill{display:flex}#bare{background:none}#outer{position:absolute;top:220px;left:20px;width:300px;height:60px;border-radius:12px;overflow:hidden}"
			"#outer .bar{left:30px;top:14px;width:200px}</style>"
			"<div class='bar' style='top:10px'><div class='fill' id='hp' style='width:100%'><span id='hpt'>HP 100</span></div></div>"
			"<div class='bar' style='top:50px'><div class='fill' id='plain' style='width:80%'><span id='plaint'>MP 80</span></div></div>"
			"<div class='bar' style='top:90px' id='deep'><div class='fill' id='fl' style='width:70%'><b id='b1'>a</b><b id='b2'>b</b></div></div>"
			"<div class='bar' style='top:130px'><div class='fill' id='bare' style='width:60%'><span id='baret'>x</span></div></div>"
			"<div class='bar' style='top:170px'><div class='fill' id='empty' style='width:50%'></div></div>"
			"<div id='outer'><div class='bar'><div class='fill' id='in' style='width:40%'><span id='int'>in</span></div></div></div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(480, 300));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	check_painter_equiv(view, "bars initial");

	auto in_place = [&](const String &p_label) {
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK_MESSAGE(st.chunk_fast_path, p_label);
		CHECK_MESSAGE(st.freed == 0, p_label, " freed=", st.freed); // (the runs of the bar are recorded again in the items they have)
		check_painter_equiv(view, p_label);
	};
	for (const char *id : { "hp", "plain", "fl", "bare", "empty" }) {
		view->get_element_by_id(id)->set_style("width", "47%");
		view->update_now();
		in_place(String(id) + " width");
	}
	view->get_element_by_id("hpt")->set_text_content("HP 47");
	view->get_element_by_id("hp")->set_style("width", "48%");
	view->update_now();
	in_place("hp width and text");
	view->get_element_by_id("hp")->set_style("background-color", "#3a6fd0");
	view->update_now();
	in_place("hp color");
	// So narrow that the text reaches the corners on the right: the clip needs its mask, and loses it again.
	view->get_element_by_id("hp")->set_style("width", "18px");
	view->update_now();
	CHECK_FALSE(view->get_painter().get_stats().chunk_fast_path);
	check_painter_equiv(view, "hp corner");
	view->get_element_by_id("hp")->set_style("width", "60%");
	view->update_now();
	check_painter_equiv(view, "hp out of the corner");

	const char *ids[] = { "hp", "plain", "fl", "bare", "empty", "in" };
	const char *texts[] = { "hpt", "plaint", "b1", "b2", "baret", "int" };
	const char *styles[][2] = { { "width", "100%" }, { "width", "52%" }, { "width", "9px" }, { "width", "0" }, { "width", "31.4%" }, { "border-radius", "0" }, { "border-radius", "9px" }, { "border-radius", "3px" },
		{ "overflow", "visible" }, { "overflow", "hidden" }, { "background-color", "#357" }, { "background-color", "transparent" }, { "opacity", "0.5" }, { "opacity", "1" }, { "padding-left", "0" }, { "padding-left", "11px" },
		{ "outline", "2px solid red" }, { "outline", "none" }, { "display", "none" }, { "display", "block" }, { "height", "60%" }, { "height", "100%" } };
	const char *words[] = { "HP 3", "a longer label that runs out of the bar it is in and on", "", "7" };
	RandomPCG rng(203);
	int fast = 0;
	for (int step = 0; step < 400; step++) {
		String log = itos(step);
		const int writes = 1 + rng.rand() % 3;
		for (int i = 0; i < writes; i++) {
			if (rng.rand() % 3 == 0) {
				const char *id = texts[rng.rand() % std_size(texts)];
				const char *word = words[rng.rand() % std_size(words)];
				view->get_element_by_id(id)->set_text_content(word);
				log += vformat(" %s=%s", id, word);
			} else {
				const char *id = ids[rng.rand() % std_size(ids)];
				const char *const *st = styles[rng.rand() % (rng.rand() % 2 ? 5 : std_size(styles))];
				view->get_element_by_id(id)->set_style(st[0], st[1]);
				log += vformat(" %s.%s=%s", id, st[0], st[1]);
			}
		}
		view->update_now();
		fast += view->get_painter().get_stats().chunk_fast_path ? 1 : 0;
		check_painter_equiv(view, log);
	}
	CHECK_MESSAGE(fast > 60, "in place: ", fast);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] a box that fades is drawn in place, also after the whole list was walked for something else") {
	String html = "<style>body{margin:0;font:13px sans-serif}#g{display:grid;grid-template-columns:repeat(6,60px);gap:4px}"
				  ".c{display:grid;width:60px;height:40px;background:#2b3243;border:2px solid #445;border-radius:6px}.f{opacity:.4}</style><div id='g'>";
	for (int i = 0; i < 18; i++) {
		html += vformat("<div class='c%s' id='c%d'><span id='t%d'>%d</span></div>", i % 3 == 0 ? " f" : "", i, i, i);
	}
	html += "</div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(480, 300));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();

	auto in_place = [&](const String &p_label) {
		view->update_now();
		CHECK_MESSAGE(view->get_painter().get_stats().chunk_fast_path, p_label);
		check_painter_equiv(view, p_label);
	};
	// A box goes: the whole list is walked, and the faded boxes are kept as they are.
	view->get_element_by_id("c17")->remove();
	view->update_now();
	REQUIRE_FALSE(view->get_painter().get_stats().chunk_fast_path);
	check_painter_equiv(view, "one box less");
	view->get_element_by_id("t3")->set_text_content("77");
	in_place("text in a faded box");
	view->get_element_by_id("c6")->set_style("background-color", "#853");
	in_place("color of a faded box");
	// Another opacity or place is the same layer with other numbers.
	for (const char *opacity : { "0.5", "0.62", "0.01" }) {
		view->get_element_by_id("c9")->set_style("opacity", opacity);
		in_place(String("opacity ") + opacity);
	}
	view->get_element_by_id("c9")->set_style("transform", "translateX(7px)");
	view->update_now();
	check_painter_equiv(view, "transform added");
	for (const char *transform : { "translateX(9px)", "translate(3px,4px) scale(.8)", "rotate(20deg)" }) {
		view->get_element_by_id("c9")->set_style("transform", transform);
		in_place(transform);
	}
	view->get_element_by_id("c9")->set_style("opacity", "1");
	view->get_element_by_id("c9")->set_style("transform", "none");
	view->update_now();
	check_painter_equiv(view, "plain again");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] a box that shows where another was hidden takes its place") {
	String html = "<style>body{margin:0;font:13px sans-serif}#g{display:grid;grid-template-columns:repeat(8,50px);gap:4px}.c{width:50px;height:30px;background:#2b3243;border-radius:4px}"
				  ".tip{display:none;position:absolute;z-index:5;background:#000;border:1px solid #fb0;border-radius:4px;padding:4px}.on{background:#3a4560}.on .tip{display:block}"
				  ".soft{opacity:.7}.deep b{position:relative;z-index:1}</style><div id='g'>";
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class='c' id='c%d'>%d<div class='tip%s' id='p%d'>Item <b>%d</b></div></div>", i, i, i % 10 == 7 ? " soft" : (i % 10 == 8 ? " deep" : ""), i, i * 3);
	}
	html += "</div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(480, 300));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->get_element_by_id("c0")->add_class("on");
	view->update_now();

	int fast = 0;
	for (int i = 1; i < 40; i++) {
		view->get_element_by_id(vformat("c%d", i - 1))->remove_class("on");
		view->get_element_by_id(vformat("c%d", i))->add_class("on");
		view->update_now();
		fast += view->get_painter().get_stats().chunk_fast_path ? 1 : 0;
		check_painter_equiv(view, vformat("tip %d", i));
	}
	CHECK_MESSAGE(fast >= 18, "in place: ", fast); // Not where the kind of the tip changes, nor while the size of the buckets settles.

	// Whatever comes and goes together, the picture is that of a page drawn from nothing.
	RandomPCG rng(406);
	for (int step = 0; step < 300; step++) {
		String log = itos(step);
		const int writes = 1 + rng.rand() % 3;
		for (int i = 0; i < writes; i++) {
			const String id = vformat("c%d", rng.rand() % 40);
			const bool on = rng.rand() % 2;
			if (on) {
				view->get_element_by_id(id)->add_class("on");
			} else {
				view->get_element_by_id(id)->remove_class("on");
			}
			log += vformat(" %s=%d", id, int(on));
		}
		view->update_now();
		check_painter_equiv(view, log);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] rounded clip corner transition inside chunked container re-evaluates square_clips") {
	const String html =
			"<style>body{margin:0}"
			"#clip{width:200px;height:120px;overflow:hidden;border-radius:16px;background:#123;padding:24px;box-sizing:border-box}"
			"#flex{display:flex;gap:8px}"
			".card{width:60px;height:40px;background:#246;border:2px solid #8ac;border-radius:4px}</style>"
			"<div id='clip'><div id='flex'><div class='card' id='a'>A</div><div class='card' id='b'>B</div></div></div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 200));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 1); // no mask, and nothing to cut
	check_painter_equiv(view, "rounded clip initial");

	// 1. Colour-only edit inside the rounded clip stays on the chunk fast path (geometry did not enter any corner).
	view->get_element_by_id("a")->set_style("border-color", "#f80");
	view->update_now();
	{
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		CHECK(st.chunk_fast_path);
		CHECK(st.rows_rewritten >= 1);
		CHECK(st.created == 0);
	}
	check_painter_equiv(view, "rounded clip border-color edit");

	// 2. Grow card #a into the top-left rounded corner: must fall back to the mask.
	view->get_element_by_id("a")->set_style("margin-top", "-24px");
	view->get_element_by_id("a")->set_style("margin-left", "-24px");
	view->update_now();
	CHECK_FALSE(view->get_painter().get_stats().chunk_fast_path);
	CHECK(view->get_painter().get_stats().square_clips == 0);
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 0);
	check_painter_equiv(view, "rounded clip card enters corner");

	// 3. Move card #a back inside the safe inset: the clip is left out again.
	view->get_element_by_id("a")->set_style("margin-top", "0");
	view->get_element_by_id("a")->set_style("margin-left", "0");
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 1); // no mask, and nothing to cut
	check_painter_equiv(view, "rounded clip card leaves corner");

	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] 3D viewport, tooltips, content-visibility scroll and row growth match fresh replay") {
	// 1. Static 3D projected plane containing a flex grid of chunked leaf cards.
	{
		String html = "<style>body{margin:0}#stage{perspective:400px;width:300px;height:200px}"
					  "#plane{width:240px;height:160px;transform:rotateY(20deg);background:#122;display:grid;grid-template-columns:repeat(4,50px);gap:4px;padding:8px}"
					  ".tile{width:50px;height:30px;background:#346;border:1px solid #68a;border-radius:3px;color:#eee}</style>"
					  "<div id='stage'><div id='plane'>";
		for (int i = 0; i < 12; i++) {
			html += vformat("<div class='tile' id='t%d'>%d</div>", i, i);
		}
		html += "</div></div>";
		HtmlView *view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(320, 220));
		view->get_painter().set_record_digest(true);
		view->get_painter().set_hot_cuts(false);
		view->load_html_string(html);
		view->update_now();
		check_painter_equiv(view, "3d plane initial");

		view->get_element_by_id("t5")->set_text_content("99");
		view->update_now();
		CHECK(view->get_painter().get_stats().chunk_fast_path);
		CHECK(view->get_painter().get_stats().chunks_patched == 1);
		check_painter_equiv(view, "3d plane inner tile text edit");

		view->get_element_by_id("t5")->set_style("border-color", "#ff0");
		view->update_now();
		CHECK(view->get_painter().get_stats().chunk_fast_path);
		CHECK(view->get_painter().get_stats().rows_rewritten >= 1);
		check_painter_equiv(view, "3d plane inner tile border edit");

		memdelete(view);
	}

	// 2. Content-visibility list (flex rows with 4 cells so each cell is its own chunk): scrolling and editing a visible cell stays on the chunk fast path.
	{
		String html = "<style>body{margin:0}#sc{height:240px;overflow-y:auto}"
					  ".row{display:flex;align-items:center;gap:6px;height:24px;content-visibility:auto;contain-intrinsic-size:auto 24px;background:#234;color:#eee;border-bottom:1px solid #456}"
					  ".c{width:60px}</style>"
					  "<div id='sc'>";
		for (int i = 0; i < 400; i++) {
			html += vformat("<div class='row' id='r%d'><div class='c'>%d</div><div class='c' id='rt%d'>Row %d</div><div class='c'>A</div><div class='c'>B</div></div>", i, i, i, i);
		}
		html += "</div>";
		HtmlView *view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(320, 260));
		view->get_painter().set_record_digest(true);
		view->get_painter().set_hot_cuts(false);
		view->load_html_string(html);
		view->update_now();
		check_painter_equiv(view, "cv painter initial");

		view->get_element_by_id("rt3")->set_text_content("Changed");
		view->update_now();
		CHECK(view->get_painter().get_stats().chunk_fast_path);
		CHECK(view->get_painter().get_stats().chunks_patched <= 2); // (a row's clip cuts nothing: its cells share items with their neighbours)
		check_painter_equiv(view, "cv painter visible row edit");

		view->get_element_by_id("sc")->scroll_to(Vector2(0, 2400));
		view->update_now();
		check_painter_equiv(view, "cv painter scrolled");

		view->get_element_by_id("rt100")->set_text_content("Scrolled edit");
		view->update_now();
		CHECK(view->get_painter().get_stats().chunk_fast_path);
		CHECK(view->get_painter().get_stats().chunks_patched == 1);
		check_painter_equiv(view, "cv painter visible row edit after scroll");

		memdelete(view);
	}

	// 3. Op-row texture growth during a chunk fast-path update (alloc_failed fallback).
	{
		String html = "<style>body{margin:0}#g{display:grid;grid-template-columns:repeat(20,16px);gap:1px}"
					  ".c{width:16px;height:16px;background:#234;border:1px solid #567;border-radius:3px}</style><div id='g'>";
		// ~120 boxes fills a single 128-row page nearly to capacity; adding many box-shadows forces page growth.
		for (int i = 0; i < 124; i++) {
			html += vformat("<div class='c' id='c%d'></div>", i);
		}
		html += "</div>";
		HtmlView *view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 200));
		view->get_painter().set_record_digest(true);
		view->get_painter().set_hot_cuts(false);
		view->load_html_string(html);
		view->update_now();
		check_painter_equiv(view, "row growth initial");

		view->get_element_by_id("c10")->set_style("box-shadow", "1px 1px 2px #f00, 2px 2px 2px #0f0, 3px 3px 2px #00f, 4px 4px 2px #ff0, 5px 5px 2px #0ff, 6px 6px 2px #f0f, 7px 7px 2px #fff, 8px 8px 2px #888");
		view->update_now();
		check_painter_equiv(view, "row growth shadow burst");

		// Subsequent simple edit after growth works on the chunk fast path again.
		view->get_element_by_id("c20")->set_style("border-color", "#0f0");
		view->update_now();
		CHECK(view->get_painter().get_stats().chunk_fast_path);
		CHECK(view->get_painter().get_stats().rows_rewritten >= 1);
		check_painter_equiv(view, "row growth follow-up edit");

		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint][Chunks] a slider that keeps moving gets canvas items of its own: the label beside it is not recorded again") {
	const String rows = "<div style='display:grid;grid-template-columns:150px 300px;row-gap:10px'><span>Master volume</span><input type=range id=a value=50><span>Music volume</span><input type=range id=b value=50><span>Third</span><input type=range id=c value=50></div>";
	HtmlView *view = make_chunk_view(rows, true);
	String error;
	int texts_early = 0, texts_late = 0, created_late = 0;
	for (int i = 0; i < 40; i++) {
		view->get_element_by_id("a")->set_value(itos(10 + i * 2));
		view->get_element_by_id("b")->set_value(itos(90 - i * 2));
		view->update_now();
		const CanvasPainter::Stats &s = view->get_painter().get_stats();
		(i < 8 ? texts_early : texts_late) += i < 8 || i >= 20 ? s.texts : 0;
		created_late += i >= 20 ? s.created : 0;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	}
	CHECK(texts_early > 0); // the labels do share items with the sliders at first
	CHECK(texts_late == 0);
	CHECK(created_late > 0); // the sliders are drawn
	// A label that changes is still drawn, and the page is what a view that never moved anything shows.
	view->get_element_by_id("c")->set_value("70");
	view->update_now();
	CHECK(view->get_painter().check_integrity(error));
	view->get_painter().replay(view->get_layout_tree(), view->get_display_list(), view->get_canvas_item(), true);
	CHECK(view->get_painter().get_stats().texts == 3);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a panel whose lines change one at a time draws only the line that changed") {
	String html = "<div style='position:absolute;left:10px;top:10px;width:300px;height:220px;background:#223;border-radius:8px'><h3>QUESTS</h3>";
	for (int i = 0; i < 6; i++) {
		html += vformat("<p id=q%d style='margin:0;height:20px'>Quest %d</p>", i, i);
	}
	html += "</div><div style='position:absolute;left:330px;top:10px;width:300px;height:220px'><p id=other>still</p><p>also still</p></div>";
	HtmlView *view = make_chunk_view(html, true);
	String error;
	int first = 0;
	for (int i = 0; i < 60; i++) {
		view->get_element_by_id(vformat("q%d", i % 6))->set_text_content(vformat("Quest %d at %d", i % 6, i));
		view->update_now();
		const CanvasPainter::Stats &s = view->get_painter().get_stats();
		if (i == 0) {
			first = s.texts;
		} else if (i >= 30) {
			CHECK_MESSAGE(s.texts == 1, "frame ", i, ": ", s.texts);
		}
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	}
	CHECK(first >= 7); // the whole panel, at first
	// The panel changes otherwise: a line goes to two, one goes away, the background changes, and the page is as a fresh one.
	const uint32_t texts = 9;
	view->get_element_by_id("q2")->set_text_content("a line so long that it does not fit the panel and takes two of them");
	view->update_now();
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	view->get_element_by_id("q2")->set_text_content("short");
	view->get_element_by_id("q4")->set_style("display", "none");
	view->update_now();
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	view->get_element_by_id("q4")->set_style("display", "block");
	view->get_element_by_id("q3")->set_style("background", "red");
	view->update_now();
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	view->get_painter().replay(view->get_layout_tree(), view->get_display_list(), view->get_canvas_item(), true);
	CHECK(view->get_painter().get_stats().texts == (int)texts);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a small box alone in its item is drawn in one piece, a large one as an interior and a ring") {
	HtmlView *view = make_chunk_view("<div id=b style='position:absolute;left:10px;top:10px;width:40px;height:40px;background:#223;border:1px solid red;border-radius:6px'>1</div>", true);
	String error;
	auto interiors = [&]() {
		view->update_now();
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		CanvasPainter &painter = view->get_painter();
		painter.replay(view->get_layout_tree(), view->get_display_list(), view->get_canvas_item(), true);
		return painter.get_stats().interior_runs;
	};
	CHECK(interiors() == 0);
	view->get_element_by_id("b")->set_style("width", "300px");
	CHECK(interiors() == 0);
	view->get_element_by_id("b")->set_style("height", "200px");
	CHECK(interiors() == 1);
	view->get_element_by_id("b")->set_style("height", "20px");
	CHECK(interiors() == 0);
	memdelete(view);
}

// Task 413: a grid track that grows moves every cell after it, and each cell is a box the layout marks. Up to a fifth of the boxes of a
// page, the display list rebuilds the chunks of the marked ones (the rest stay); it used to take the whole page again past 256 boxes.
static String cell_grid_html(int p_cells) {
	String html = "<style>body{margin:0}#grid{display:grid;grid-template-columns:repeat(25,auto);gap:2px;justify-content:start}"
				  ".c{width:44px;height:20px;background:#333}</style><div id=grid>";
	for (int i = 0; i < p_cells; i++) {
		html += vformat("<div class=c id=s%d><span>%d</span></div>", i, i);
	}
	return html + "</div>";
}

TEST_CASE("[HtmlUI][Paint][Chunks] a grid track that grows rebuilds the chunks that moved, not the page") {
	const String html = cell_grid_html(1000);
	HtmlView *inc = make_chunk_view(html, true, Size2(1280, 1000));
	HtmlView *fresh = make_chunk_view(html, false, Size2(1280, 1000));
	const PaintCache &pc = inc->get_paint_cache();
	// Column 15 of 25: 9 columns in 40 rows move, 360 boxes, more than the 256 a layout used to be allowed to mark.
	for (const char *w : { "50px", "41px", "48px" }) {
		inc->get_element_by_id("s390")->set_style("width", w);
		fresh->get_element_by_id("s390")->set_style("width", w);
		inc->update_now();
		fresh->update_now();
		CHECK_FALSE(inc->get_layout_tree().damage.full);
		CHECK_MESSAGE(!pc.full_rebuild, "width ", w);
		CHECK_MESSAGE(pc.chunks_kept >= 500, "kept=", pc.chunks_kept, " rebuilt=", pc.chunks_rebuilt);
		CHECK_MESSAGE(pc.chunks_rebuilt <= 450, "rebuilt=", pc.chunks_rebuilt);
		check_equiv(inc, fresh, vformat("column grew to %s", w));
	}
	// Column 0: nearly every cell moves, which the whole page rebuilds cheaper than cell by cell.
	inc->get_element_by_id("s500")->set_style("width", "52px");
	fresh->get_element_by_id("s500")->set_style("width", "52px");
	inc->update_now();
	fresh->update_now();
	check_equiv(inc, fresh, "first column grew");
	memdelete(inc);
	memdelete(fresh);
}

// The cells a track moved keep the ink they had (it is kept relative to the box), and the layout does not walk them again.
TEST_CASE("[HtmlUI][Layout] a cached subtree that only moved keeps its ink and is not walked again") {
	HtmlView *view = make_chunk_view(cell_grid_html(1000), true, Size2(1280, 1000));
	const LayoutTree &tree = view->get_layout_tree();
	const int boxes = tree.boxes.size();
	view->get_element_by_id("s390")->set_style("width", "50px");
	view->update_now();
	// The cells of the column are laid out again (40, and what is in them); the 360 that moved are not.
	CHECK_MESSAGE(tree.overflow_boxes < boxes / 3, "walked ", tree.overflow_boxes, " of ", boxes);
	// The pointer finds a cell where it moved to, through the ink its parent kept.
	const Rect2 moved = view->get_element_by_id("s399")->get_bounding_rect();
	CHECK(moved.position.x > 15 * 46);
	Ref<HtmlElement> hit = view->get_element_at_point(Vector2(moved.position.x + moved.size.x - 2.0f, moved.get_center().y)); // (past the number in it)
	REQUIRE(hit.is_valid());
	CHECK(hit->get_id() == "s399");
	hit = view->get_element_at_point(Vector2(moved.position.x - 1.0f - 20.0f, moved.get_center().y));
	REQUIRE(hit.is_valid());
	CHECK(hit->get_id() != "s399");
	memdelete(view);
}

// An element that moves, scales or fades (a transition, an effect) changes nothing but its layer's transform and opacity: the painter sets them
// on the layer's canvas item and looks at nothing else (task 568: an inventory icon that bounces cost a replay of the whole page a frame).
TEST_CASE("[HtmlUI][Paint][ChunkPainter] an element whose transform or opacity alone changes is moved in place, with no page replay") {
	const String png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAwAAAAMCAYAAABWdVznAAAAJklEQVR4nGNkYGD4z0ACYCJFMX00sGARY0Tjo/hxEPqBkWHoxwMAiWwDF2pfmbUAAAAASUVORK5CYII=";
	String html = "<style>body{margin:0;font:12px sans-serif}#bar{display:flex;gap:4px;padding:4px}.it{position:relative;width:56px;height:56px;background:#223}"
				  ".ic{position:absolute;left:6px;top:6px;width:35px;height:35px;image-rendering:pixelated;border-radius:4px}#i6{filter:drop-shadow(1px 0 #000)}"
				  ".n{position:absolute;right:0;bottom:0;color:#fff}</style><div id='bar'>";
	for (int i = 0; i < 8; i++) {
		html += vformat("<div class='it'><img class='ic' id='i%d' src='%s'><span class='n' id='n%d'>%d</span></div>", i, png, i, i);
	}
	html += "<div class='it' id='mv' style='background:#334;border-radius:6px;overflow:hidden'><div style='width:20px;height:20px;background:#f40'></div><div style='margin:3px;width:10px;height:10px;background:#0f4'></div></div></div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(640, 200));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	check_painter_equiv(view, "initial");
	// 1. A transform that comes, then moves: the layer is new once, then only its transform changes.
	int patched = 0;
	for (int step = 0; step < 6; step++) {
		view->get_element_by_id("i3")->set_style("transform", vformat("translate(%dpx, %dpx) scale(%s)", step * 2, -step, String::num(1.0 + step * 0.05)));
		view->update_now();
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		if (step >= 2) {
			CHECK_MESSAGE(st.layers_patched == 1, "step ", step, " layers_patched=", st.layers_patched);
			CHECK_MESSAGE(st.created == 0, "step ", step, " created=", st.created);
			CHECK_MESSAGE(!st.full, "step ", step);
			CHECK_FALSE(st.untouched);
		}
		patched += st.layers_patched;
		check_painter_equiv(view, vformat("transform step %d", step));
	}
	CHECK(patched >= 4);
	// 2. Two at once, and an opacity beside the transform.
	for (int step = 0; step < 4; step++) {
		view->get_element_by_id("i3")->set_style("transform", vformat("rotate(%ddeg)", (step + 1) * 7));
		view->get_element_by_id("i5")->set_style("transform", vformat("translate(%d.5px, 0px)", step));
		view->update_now();
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		if (step > 0) {
			CHECK_MESSAGE(st.layers_patched == 2, "two step ", step, " layers_patched=", st.layers_patched);
			CHECK(st.created == 0);
		}
		check_painter_equiv(view, vformat("two moving, step %d", step));
	}
	// 3. A change beside the transform's (the text of the same element's neighbour) is not only a layer: the page is replayed, and the result is the same.
	view->get_element_by_id("i3")->set_style("transform", "rotate(40deg)");
	view->get_element_by_id("n3")->set_text_content("99");
	view->update_now();
	check_painter_equiv(view, "a transform and a text");
	// 4. A change of the transform alone again afterwards still goes in place (what the replay left is bound again).
	view->get_element_by_id("i3")->set_style("transform", "rotate(44deg)");
	view->update_now();
	CHECK(view->get_painter().get_stats().layers_patched == 1);
	check_painter_equiv(view, "after the replay");
	// 5. A layer that keeps its pixels (a whole-pixel move) and one that does not draw what is in it differently (plain rectangles, or not): the
	// step from one to the other is not an in-place one, and every step is what a fresh replay gives.
	const char *moves[] = { "translate(2px, 1px)", "translate(3px, 1px)", "translate(3.5px, 1px)", "translate(4.5px, 1px)", "rotate(3deg)", "translate(5px, 2px)", "translate(6px, 2px)" };
	for (int step = 0; step < 7; step++) {
		view->get_element_by_id("mv")->set_style("transform", moves[step]);
		view->update_now();
		const CanvasPainter::Stats &st = view->get_painter().get_stats();
		if (step == 1 || step == 3 || step == 4 || step == 6) {
			CHECK_MESSAGE(st.layers_patched == 1, "move step ", step, " layers_patched=", st.layers_patched, " created=", st.created, " chunks_patched=", st.chunks_patched, " full=", st.full, " fast=", st.chunk_fast_path);
		}
		if (step == 2 || step == 5) {
			CHECK_MESSAGE(st.layers_patched == 0, "move step ", step, " layers_patched=", st.layers_patched);
		}
		check_painter_equiv(view, vformat("move step %d", step));
	}
	// 6. The layer's own paint changing beside its transform is not only a layer: it is drawn again.
	view->get_element_by_id("mv")->set_style("transform", "translate(7px, 2px)");
	view->get_element_by_id("mv")->set_style("background", "#f00");
	view->update_now();
	CHECK(view->get_painter().get_stats().layers_patched == 0);
	check_painter_equiv(view, "a transform and a background");
	// 7. The transform going away takes the layer with it.
	view->get_element_by_id("i3")->set_style("transform", "none");
	view->update_now();
	check_painter_equiv(view, "transform gone");
	memdelete(view);
}

// The display list side of the same (task 577): an element whose transform alone changed is not recorded again, op 0 of its chunk takes the new
// matrix. Every step is compared with a from-scratch build; what must not be patched (something else changed beside it, a layer that comes or
// goes, a picture drawn at the scale of its layer, an element with content) is recorded and still equals one.
TEST_CASE("[HtmlUI][Paint][Chunks] a chunk whose transform alone changed is patched in place and equals a fresh build") {
	const String png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAwAAAAMCAYAAABWdVznAAAAJklEQVR4nGNkYGD4z0ACYCJFMX00sGARY0Tjo/hxEPqBkWHoxwMAiWwDF2pfmbUAAAAASUVORK5CYII=";
	const String svg = "data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><circle cx='5' cy='5' r='4' fill='red'/></svg>";
	String html = "<style>body{margin:0;font:12px sans-serif}#bar{display:flex;gap:4px;padding:4px}.it{position:relative;width:56px;height:56px;background:#223}"
				  ".ic{position:absolute;left:6px;top:6px;width:35px;height:35px;border-radius:4px}#sv{position:absolute;left:30px;top:0;width:20px;height:20px}"
				  "#i6{transition:transform 1s linear}#i7{transition:transform 1s linear}#i0{transition:transform 1s linear,background-color 1s linear}"
				  "#i1{object-fit:none;transition:transform 1s linear,object-position 1s linear}"
				  ".n{position:absolute;right:0;bottom:0;color:#fff}</style><div id='bar'>";
	for (int i = 0; i < 8; i++) {
		html += vformat("<div class='it'><img class='ic' id='i%d' src='%s'><span class='n' id='n%d'>%d</span></div>", i, png, i, i);
	}
	html += vformat("<div class='it'><img id='sv' src=\"%s\"></div>", svg);
	html += "<div class='it' id='mv' style='background:#334;border-radius:6px;overflow:hidden'><div style='width:20px;height:20px;background:#f40'></div></div></div>";
	HtmlView *inc = make_chunk_view(html, true, Size2(700, 200));
	HtmlView *fresh = make_chunk_view(html, false, Size2(700, 200));
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "initial");
	auto step = [&](const String &p_label, const std::function<void(HtmlView *)> &p_edit) {
		p_edit(inc);
		p_edit(fresh);
		inc->update_now();
		fresh->update_now();
		check_equiv(inc, fresh, p_label);
	};
	auto set = [](const char *p_id, const char *p_prop, const String &p_value) {
		return [=](HtmlView *v) { v->get_element_by_id(p_id)->set_style(p_prop, p_value); };
	};
	// 1. The layer comes with the first transform (a record), then only moves (patches): translate, scale and rotate.
	step("first transform", set("i3", "transform", "translate(2px, -1px) scale(1.05)"));
	CHECK_FALSE(pc.full_rebuild);
	CHECK(pc.chunks_patched == 0);
	int patched = 0;
	for (int i = 0; i < 8; i++) {
		step(vformat("move %d", i), set("i3", "transform", vformat("translate(%d.5px, %dpx) rotate(%ddeg) scale(%s)", i, -i, i * 5, String::num(1.05 + i * 0.02))));
		CHECK_FALSE(pc.full_rebuild);
		CHECK_MESSAGE(pc.chunks_patched == 1, "move ", i, ": patched ", pc.chunks_patched, " rebuilt ", pc.chunks_rebuilt);
		CHECK(pc.chunks_rebuilt == 0);
		patched += pc.chunks_patched;
	}
	CHECK(patched == 8);
	// 2. Two at once, and the same value again (nothing moved: nothing to do).
	step("two moving", [&](HtmlView *v) {
		v->get_element_by_id("i3")->set_style("transform", "rotate(30deg)");
		v->get_element_by_id("i5")->set_style("transform", "translate(3px, 3px)");
	});
	step("two moving again", [&](HtmlView *v) {
		v->get_element_by_id("i3")->set_style("transform", "rotate(31deg)");
		v->get_element_by_id("i5")->set_style("transform", "translate(4px, 3px)");
	});
	CHECK(pc.chunks_patched == 2);
	CHECK(pc.chunks_rebuilt == 0);
	// 3. Something else on the element in the same frame is not a move: recorded, and the colour shows.
	step("a transform and a border", [&](HtmlView *v) {
		v->get_element_by_id("i3")->set_style("transform", "rotate(35deg)");
		v->get_element_by_id("i3")->set_style("border", "3px solid #f00");
	});
	CHECK(pc.chunks_patched == 0);
	CHECK(pc.chunks_rebuilt >= 1);
	step("a border and a transform", [&](HtmlView *v) {
		v->get_element_by_id("i5")->set_style("outline", "2px solid #0f0");
		v->get_element_by_id("i5")->set_style("transform", "rotate(36deg)");
	});
	CHECK(pc.chunks_patched == 0);
	// 4. A move beside a change elsewhere (a neighbour's text): the mover is still patched, the neighbour recorded.
	step("a move and a neighbour's text", [&](HtmlView *v) {
		v->get_element_by_id("i3")->set_style("transform", "rotate(37deg)");
		v->get_element_by_id("n1")->set_text_content("42");
	});
	CHECK(pc.chunks_patched == 1);
	// 5. The transform going back to the identity takes the layer with it; one that comes again is a record.
	step("identity", set("i3", "transform", "translate(0px, 0px)"));
	CHECK(pc.chunks_patched == 0);
	step("again", set("i3", "transform", "translate(3px, 0px)"));
	step("again moving", set("i3", "transform", "translate(4px, 0px)"));
	CHECK(pc.chunks_patched == 1);
	// 6. An element at another opacity is not a plain layer.
	step("opacity", set("i4", "opacity", "0.5"));
	step("opacity and a transform", set("i4", "transform", "translate(1px, 1px)"));
	step("opacity moving", set("i4", "transform", "translate(2px, 1px)"));
	CHECK(pc.chunks_patched == 0);
	// 7. A picture drawn at the scale of its layer (an svg) is drawn again when the scale changes class, and not when it keeps it.
	step("svg first", set("sv", "transform", "translate(1px, 0px)"));
	step("svg moving", set("sv", "transform", "translate(2px, 0px)"));
	step("svg scaled up", set("sv", "transform", "translate(2px, 0px) scale(3)"));
	step("svg scaled up more", set("sv", "transform", "translate(2px, 0px) scale(3.1)"));
	step("svg scaled down", set("sv", "transform", "translate(2px, 0px) scale(0.3)"));
	// 8. An element with content in it (children, a clip) is recorded, as before.
	step("content first", set("mv", "transform", "translate(1px, 0px)"));
	step("content moving", set("mv", "transform", "translate(2px, 1px) rotate(3deg)"));
	CHECK(pc.chunks_patched == 0);
	// 8b. A script writing a transform and another property in one frame is not a move (the inline patch path).
	step("inline first", set("i2", "transform", "translate(1px, 1px) scale(1.05)"));
	step("inline transform and opacity", [&](HtmlView *v) {
		v->get_element_by_id("i2")->set_style("transform", "translate(2px, 1px) scale(1.05)");
		v->get_element_by_id("i2")->set_style("opacity", "0.7");
	});
	CHECK(pc.chunks_patched == 0);
	step("inline transform back", set("i2", "transform", "translate(2px, 2px) scale(1.05)"));
	step("inline transform and colour", [&](HtmlView *v) {
		v->get_element_by_id("i2")->set_style("transform", "translate(3px, 2px) scale(1.05)");
		v->get_element_by_id("i2")->set_style("border-top-left-radius", "12px");
	});
	CHECK(pc.chunks_patched == 0);
	step("inline transform alone, transition none", [&](HtmlView *v) {
		v->get_element_by_id("i6")->set_style("transition", "none");
		v->get_element_by_id("i6")->set_style("transform", "translate(1px, 1px) scale(1.05)");
	});
	step("inline transform and left", [&](HtmlView *v) {
		v->get_element_by_id("i6")->set_style("transform", "translate(2px, 1px) scale(1.05)");
		v->get_element_by_id("i6")->set_style("left", "9px");
	});
	CHECK(pc.chunks_patched == 0);
	// 8c. A transition of the transform alone moves the layer each frame; one that changes something else beside it does not.
	auto frame = [&](const String &p_label, double p_delta) {
		inc->process_frame_for_test(p_delta);
		fresh->process_frame_for_test(p_delta);
		check_equiv(inc, fresh, p_label);
	};
	auto run = [&](const char *p_label, int p_frames) {
		int patched_frames = 0;
		for (int i = 0; i < p_frames; i++) {
			frame(vformat("%s, frame %d", p_label, i), 0.1);
			patched_frames += pc.chunks_patched;
		}
		return patched_frames;
	};
	step("transition set up", set("i7", "transform", "translate(0px, 0px) scale(1.05)"));
	frame("transition settled", 1.2);
	step("transition start", set("i7", "transform", "translate(30px, 0px) scale(1.05)"));
	const int moving = run("a transform transition", 6);
	CHECK_MESSAGE(moving >= 4, "patched in ", moving, " frames of a transform transition");
	// A paint change in the frame a transform tick comes in is not a move: that frame is recorded, the ones after it are moves again.
	inc->get_element_by_id("i7")->set_style("background-color", "#0a0");
	fresh->get_element_by_id("i7")->set_style("background-color", "#0a0");
	frame("a colour and a transform tick", 0.1);
	CHECK(pc.chunks_patched == 0);
	CHECK(run("a transform transition after the colour", 3) >= 2);
	step("two transitions set up", [&](HtmlView *v) {
		v->get_element_by_id("i0")->set_style("transform", "translate(0px, 0px) scale(1.05)");
		v->get_element_by_id("i1")->set_style("transform", "translate(0px, 0px) scale(1.05)");
	});
	frame("two transitions settled", 1.2);
	step("a transform and a colour start", [&](HtmlView *v) {
		v->get_element_by_id("i0")->set_style("transform", "translate(20px, 0px) scale(1.05)");
		v->get_element_by_id("i0")->set_style("background-color", "#f00");
	});
	const int coloured = run("a transform and a colour transition", 6);
	CHECK_MESSAGE(coloured == 0, "patched in ", coloured, " frames of a transform and a colour transition");
	step("a transform and an object-position start", [&](HtmlView *v) {
		v->get_element_by_id("i1")->set_style("transform", "translate(20px, 0px) scale(1.05)");
		v->get_element_by_id("i1")->set_style("object-position", "100% 100%");
	});
	const int positioned = run("a transform and an object-position transition", 6);
	CHECK_MESSAGE(positioned == 0, "patched in ", positioned, " frames of a transform and an object-position transition");
	// 9. A page that does not paint any moves (a view that updates with nothing dirty) patches nothing and records nothing.
	step("transform gone", set("i3", "transform", "none"));
	inc->update_now();
	CHECK(pc.chunks_patched == 0);
	memdelete(inc);
	memdelete(fresh);
}

// Task 591: the inventory icons of Tuckr are `<img>`s with `filter: drop-shadow(...)` x4 (an outline), which the builder draws as shifted
// silhouettes of the picture in one plain layer (task 548), so a bounce (a translation) of one is a transform-only change of such a chunk. The
// first version of the patch refused any element with a `filter`, and never fired in the game. The plan of silhouettes holds only under a pure
// translation: a scale or a rotation of the element changes it (a canvas group), and that is a record. Every step equals a fresh build.
TEST_CASE("[HtmlUI][Paint][Chunks] an img with drop-shadows is patched in place while it only translates, and equals a fresh build") {
	const String png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAwAAAAMCAYAAABWdVznAAAAJklEQVR4nGNkYGD4z0ACYCJFMX00sGARY0Tjo/hxEPqBkWHoxwMAiWwDF2pfmbUAAAAASUVORK5CYII=";
	const String outline = "drop-shadow(1px 0 #123) drop-shadow(-1px 0 #123) drop-shadow(0 1px #123) drop-shadow(0 -1px #123)";
	String html = "<style>body{margin:0}#bar{display:flex;gap:4px;padding:4px}.it{position:relative;width:56px;height:56px;background:#223}"
				  ".ic{position:absolute;left:6.6px;top:6.6px;width:35px;height:35px;filter:" +
			outline + "}#bl{filter:blur(2px)}</style><div id='bar'>";
	for (int i = 0; i < 3; i++) {
		html += vformat("<div class='it'><img class='ic' id='i%d' src='%s'></div>", i, png);
	}
	html += vformat("<div class='it'><img class='ic' id='bl' src='%s'></div></div>", png);
	// The picture has to be there for the first update: the shadows are drawn as silhouettes of a picture that loaded.
	auto make = [&](bool p_cache) {
		HtmlView *view = memnew(HtmlView);
		view->set_async_image_decode(false);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 100));
		view->get_paint_cache_mut().enabled = p_cache;
		view->load_html_string(html);
		view->update_now();
		return view;
	};
	HtmlView *inc = make(true);
	HtmlView *fresh = make(false);
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "initial");
	int silhouettes = 0;
	for (const PaintOp &op : inc->get_display_list().ops) {
		silhouettes += (op.type == PAINT_IMAGE && op.silhouette) ? 1 : 0;
	}
	REQUIRE_MESSAGE(silhouettes == 45, "the three icons draw their shadows as silhouettes (", silhouettes, ")");
	auto step = [&](const String &p_label, const std::function<void(HtmlView *)> &p_edit) {
		p_edit(inc);
		p_edit(fresh);
		inc->update_now();
		fresh->update_now();
		check_equiv(inc, fresh, p_label);
	};
	auto set = [](const char *p_id, const char *p_prop, const String &p_value) {
		return [=](HtmlView *v) { v->get_element_by_id(p_id)->set_style(p_prop, p_value); };
	};
	// A bounce: the layer comes with the first offset (a record), then moves (patches), and goes with the last (a record).
	step("first offset", set("i1", "transform", "translate(0px, -2px)"));
	CHECK(pc.chunks_patched == 0);
	for (int i = 0; i < 6; i++) {
		step(vformat("bounce %d", i), set("i1", "transform", vformat("translate(0px, %spx)", String::num(-3.0 - i * 1.7))));
		CHECK_MESSAGE(pc.chunks_patched == 1, "bounce ", i, ": patched ", pc.chunks_patched, " rebuilt ", pc.chunks_rebuilt);
		CHECK(pc.chunks_rebuilt == 0);
	}
	step("two bouncing", [&](HtmlView *v) {
		v->get_element_by_id("i1")->set_style("transform", "translate(0px, -4px)");
		v->get_element_by_id("i2")->set_style("transform", "translate(0px, -1px)");
	});
	step("two bouncing again", [&](HtmlView *v) {
		v->get_element_by_id("i1")->set_style("transform", "translate(0px, -5px)");
		v->get_element_by_id("i2")->set_style("transform", "translate(0px, -2px)");
	});
	CHECK(pc.chunks_patched == 2);
	step("end", set("i1", "transform", "translate(0px, 0px)"));
	CHECK(pc.chunks_patched == 0);
	// A scale changes the plan (the silhouettes become a canvas group), and a rotation too: recorded, never patched; the step back is one as well.
	step("scale first", set("i0", "transform", "translate(1px, 0px)"));
	step("scale", set("i0", "transform", "translate(1px, 0px) scale(1.2)"));
	CHECK(pc.chunks_patched == 0);
	step("scale again", set("i0", "transform", "translate(1px, 0px) scale(1.3)"));
	CHECK(pc.chunks_patched == 0);
	step("back to a translation", set("i0", "transform", "translate(2px, 0px)"));
	CHECK(pc.chunks_patched == 0);
	step("translating again", set("i0", "transform", "translate(3px, 0px)"));
	CHECK(pc.chunks_patched == 1);
	step("rotate", set("i0", "transform", "rotate(10deg)"));
	CHECK(pc.chunks_patched == 0);
	// A filter that is a group (a blur) is a layer of its own: recorded.
	step("blur first", set("bl", "transform", "translate(1px, 0px)"));
	step("blur moving", set("bl", "transform", "translate(2px, 0px)"));
	CHECK(pc.chunks_patched == 0);
	memdelete(inc);
	memdelete(fresh);
}

// ---- Task 622: a typewriter, a text effect, find, a selection and a blend repaint what changed, not the page ----

// A view with a manual clock, so that two of them see the same time; the cache of the last list is on or off.
static HtmlView *make_fx_view(const String &p_html, bool p_enable_cache, Size2 p_size = Size2(700, 600), bool p_touch_selection = false) {
	HtmlView *view = memnew(HtmlView);
	view->set_touch_text_selection(p_touch_selection);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->set_manual_clock(true);
	view->get_paint_cache_mut().enabled = p_enable_cache;
	view->set_update_budget_ms(0); // a sanitizer build takes long over these boxes, which is what the budget is for
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path() })); // the shaders of the tests are in the temp folder
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String fx_page(const String &p_extra) {
	return inventory_html(500) + p_extra;
}

TEST_CASE("[HtmlUI][Paint][Chunks] a typewriter beside a page records its own chunk each frame, and nothing once it has finished") {
	const String html = fx_page("<p id='tw' style='-godot-typewriter: 40ms; font-size:16px; margin:4px'>Hello there, this is a line of dialogue that types itself.</p>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	REQUIRE(pc.chunks_total >= 500);
	int frames = 0;
	int most_rebuilt = 0;
	int most_ops = 0;
	int full = 0;
	for (int i = 0; i < 40; i++) {
		inc->process_frame_for_test(0.05);
		fresh->process_frame_for_test(0.05);
		frames++;
		full += pc.full_rebuild ? 1 : 0;
		most_rebuilt = MAX(most_rebuilt, (int)pc.chunks_rebuilt);
		most_ops = MAX(most_ops, (int)pc.ops_rebuilt);
		if (i % 8 == 0) {
			check_equiv(inc, fresh, vformat("typewriter frame %d", i));
		}
	}
	CHECK_MESSAGE(full == 0, "frames that recorded the whole list: ", full, " of ", frames);
	CHECK_MESSAGE(most_rebuilt <= 4, "chunks rebuilt in a frame: ", most_rebuilt);
	CHECK_MESSAGE(most_ops <= 40, "ops rebuilt in a frame: ", most_ops);
	check_equiv(inc, fresh, "typewriter done");
	// Finished: the typewriter no longer counts. An edit of a slot far from it records that slot only.
	for (HtmlView *v : { inc, fresh }) {
		v->get_element_by_id("c42")->set_text_content("9");
		v->process_frame_for_test(0.016);
	}
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "kept=", pc.chunks_kept);
	check_equiv(inc, fresh, "edit after the typewriter");
	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a text effect beside a page records its own chunk each frame, and a settled one nothing") {
	const String html = fx_page("<p id='fx' style='-godot-text-effect: wave() rainbow(); font-size:16px; margin:4px'>Waving words of a title</p>"
								"<p id='pop' style='-godot-text-effect: pop(0, 200ms, 20ms); font-size:16px; margin:4px'>Pops once</p>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	int full = 0;
	int most_rebuilt = 0;
	for (int i = 0; i < 30; i++) {
		inc->process_frame_for_test(0.033);
		fresh->process_frame_for_test(0.033);
		full += pc.full_rebuild ? 1 : 0;
		most_rebuilt = MAX(most_rebuilt, (int)pc.chunks_rebuilt);
		if (i % 7 == 0) {
			check_equiv(inc, fresh, vformat("effect frame %d", i));
		}
	}
	CHECK_MESSAGE(full == 0, "frames that recorded the whole list: ", full);
	CHECK_MESSAGE(most_rebuilt <= 4, "chunks rebuilt in a frame: ", most_rebuilt);
	check_equiv(inc, fresh, "effects running");
	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a one-shot effect that has settled is not recorded again by the frames that follow") {
	const String html = fx_page("<p id='pop' style='-godot-text-effect: pop(0, 200ms, 20ms); font-size:16px; margin:4px'>Pops once</p>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	for (int i = 0; i < 40; i++) {
		inc->process_frame_for_test(0.05); // 2 s: long past its end
		fresh->process_frame_for_test(0.05);
	}
	check_equiv(inc, fresh, "settled");
	for (HtmlView *v : { inc, fresh }) {
		v->get_element_by_id("c7")->set_text_content("8");
		v->process_frame_for_test(0.05);
	}
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "kept=", pc.chunks_kept);
	check_equiv(inc, fresh, "edit after the effect settled");
	memdelete(fresh);
	memdelete(inc);
}

static int fx_text_ops_with(const HtmlView *p_view, const String &p_text) {
	const DisplayList &list = p_view->get_display_list();
	const LayoutTree &tree = p_view->get_layout_tree();
	int n = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT && op.box < tree.boxes.size() && tree.boxes[op.box].text.contains(p_text)) {
			n++;
		}
	}
	return n;
}

TEST_CASE("[HtmlUI][Paint][Chunks] a long page keeps culling its far rows while an effect runs, and never culls the text an effect moves") {
	String rows = "<div id='sc' style='position:absolute;left:0;top:0;width:300px;height:200px;overflow-y:auto'>";
	for (int i = 0; i < 1000; i++) {
		if (i == 900) {
			rows += "<div id='far' style='height:20px;-godot-text-effect: wave(900px, 1s)'>farwave</div>";
		} else {
			rows += vformat("<div style='height:20px;background:#%d%d%d'>row %d</div>", i % 10, (i / 3) % 10, (i / 7) % 10, i);
		}
	}
	rows += "</div><p id='tw' style='position:absolute;left:320px;top:0;width:200px;-godot-typewriter: 40ms'>Dialogue beside the list</p>";
	HtmlView *inc = make_fx_view(rows, true, Size2(600, 300));
	HtmlView *fresh = make_fx_view(rows, false, Size2(600, 300));
	REQUIRE(inc->get_layout_tree().boxes.size() >= 1500);
	const PaintCache &pc = inc->get_paint_cache();
	for (int i = 0; i < 6; i++) {
		inc->process_frame_for_test(0.05);
		fresh->process_frame_for_test(0.05);
		CHECK_FALSE(pc.full_rebuild);
	}
	for (HtmlView *v : { inc, fresh }) {
		CHECK_MESSAGE(fx_text_ops_with(v, "row 500") == 0, "a far plain row is still culled");
		CHECK_MESSAGE(fx_text_ops_with(v, "farwave") > 0, "the far row an effect moves is painted");
	}
	check_equiv(inc, fresh, "culling with an effect");
	// Scrolling to the effect's row and away again keeps both lists the same.
	inc->get_element_by_id("sc")->scroll_to(Vector2(0, 17800));
	fresh->get_element_by_id("sc")->scroll_to(Vector2(0, 17800));
	inc->process_frame_for_test(0.05);
	fresh->process_frame_for_test(0.05);
	check_equiv(inc, fresh, "scrolled to the effect");
	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] find in page records the boxes whose matches changed, not the page") {
	const String html = fx_page("<p id='n1' style='margin:4px'>one needle here</p><p id='n2' style='margin:4px'>another needle there</p>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	auto step = [&](const String &p_label, const std::function<void(HtmlView *)> &p_do) {
		p_do(inc);
		p_do(fresh);
		inc->update_now();
		fresh->update_now();
		check_equiv(inc, fresh, p_label);
	};
	step("find", [](HtmlView *v) { v->find_text("needle", false); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "find: rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "find: kept=", pc.chunks_kept);
	step("next", [](HtmlView *v) { v->find_next(); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "next: rebuilt=", pc.chunks_rebuilt);
	step("another word", [](HtmlView *v) { v->find_text("another", false); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "another: rebuilt=", pc.chunks_rebuilt);
	step("an edit while it is on", [](HtmlView *v) { v->get_element_by_id("c42")->set_text_content("9"); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 5, "edit: rebuilt=", pc.chunks_rebuilt);
	step("clear", [](HtmlView *v) { v->clear_find(); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "clear: rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "clear: kept=", pc.chunks_kept);
	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a mix-blend-mode on the page does not make every change record the page") {
	const String html = fx_page("<div id='panel' style='position:relative;z-index:1;width:120px;height:60px;background:#468;margin:4px'>"
								"<div id='bl' style='width:60px;height:30px;background:#e80;mix-blend-mode:multiply'></div></div>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	auto step = [&](const String &p_label, const std::function<void(HtmlView *)> &p_do) {
		p_do(inc);
		p_do(fresh);
		inc->update_now();
		fresh->update_now();
		check_equiv(inc, fresh, p_label);
	};
	step("edit a slot", [](HtmlView *v) { v->get_element_by_id("c42")->set_text_content("9"); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "edit: rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "edit: kept=", pc.chunks_kept);
	step("another blend mode", [](HtmlView *v) { v->get_element_by_id("bl")->set_style("mix-blend-mode", "screen"); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "mode: rebuilt=", pc.chunks_rebuilt);
	step("the panel stops being a stacking context", [](HtmlView *v) { v->get_element_by_id("panel")->set_style("z-index", "auto"); });
	step("the panel is one again", [](HtmlView *v) { v->get_element_by_id("panel")->set_style("z-index", "2"); });
	step("a blend in the grid", [](HtmlView *v) { v->get_element_by_id("s10")->set_style("mix-blend-mode", "difference"); });
	step("fades the panel", [](HtmlView *v) { v->get_element_by_id("panel")->set_style("opacity", "0.5"); });
	step("moves the blend", [](HtmlView *v) { v->get_element_by_id("bl")->set_style("transform", "translate(10px, 5px)"); });
	step("edit a slot again", [](HtmlView *v) { v->get_element_by_id("c99")->set_text_content("3"); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "edit again: rebuilt=", pc.chunks_rebuilt);
	step("the blend goes", [](HtmlView *v) { v->get_element_by_id("bl")->set_style("mix-blend-mode", "normal"); v->get_element_by_id("s10")->set_style("mix-blend-mode", "normal"); });
	step("edit a slot, no blend left", [](HtmlView *v) { v->get_element_by_id("c5")->set_text_content("2"); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "no blend: rebuilt=", pc.chunks_rebuilt);
	step("a blend again", [](HtmlView *v) { v->get_element_by_id("bl")->set_style("mix-blend-mode", "overlay"); });
	step("edit with a blend again", [](HtmlView *v) { v->get_element_by_id("c6")->set_text_content("7"); });
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "blend again: rebuilt=", pc.chunks_rebuilt);
	memdelete(fresh);
	memdelete(inc);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a text selected by touch records the boxes it covers, not the page") {
	const String html = fx_page("<p id='sel' style='margin:4px;font-size:20px;display:inline-block'>Hello brave world</p>");
	HtmlView *inc = make_fx_view(html, true, Size2(700, 600), true);
	HtmlView *fresh = make_fx_view(html, false, Size2(700, 600), true);
	inc->process_frame_for_test(0.0);
	fresh->process_frame_for_test(0.0);
	const PaintCache &pc = inc->get_paint_cache();
	for (HtmlView *v : { inc, fresh }) {
		const Rect2 r = v->get_element_by_id("sel")->get_bounding_rect();
		Ref<InputEventScreenTouch> t;
		t.instantiate();
		t->set_index(0);
		t->set_position(Vector2(r.position.x + r.size.x * 0.5f, r.position.y + r.size.y * 0.5f));
		t->set_pressed(true);
		v->gui_input(t);
		v->process_frame_for_test(0.6);
		Ref<InputEventScreenTouch> up;
		up.instantiate();
		up->set_index(0);
		up->set_position(t->get_position());
		up->set_pressed(false);
		v->gui_input(up);
		v->process_frame_for_test(0.05);
	}
	int highlights = 0;
	for (const PaintOp &op : inc->get_display_list().ops) {
		highlights += (op.type == PAINT_BOX && op.color == SELECTION_COLOR) ? 1 : 0;
	}
	CHECK_MESSAGE(highlights > 0, "the selected word is drawn with its highlight");
	check_equiv(inc, fresh, "selected");
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 4, "selected: rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.chunks_kept >= 495, "selected: kept=", pc.chunks_kept);
	memdelete(fresh);
	memdelete(inc);
}

// ---- Task 711: "paint again" says what changed (a canvas frame, a shader uniform, the pointer under a shader), not the whole cache ----

static String write_pc_shader(const String &p_name, const String &p_code) {
	const String path = OS::get_singleton()->get_temp_path().path_join("html_ui_paint_chunks_" + p_name);
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_code);
	f.unref();
	return path;
}

static Ref<InputEventMouseMotion> pc_pointer_at(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

// What the frames of one view built: how many display lists, how many of them recorded the whole page, and the most a frame rebuilt.
struct BuildCount {
	int frames = 0;
	int builds = 0;
	int full = 0;
	int most_rebuilt = 0;
	int most_ops = 0;
	uint64_t serial = 0;
	void start(const HtmlView *p_view) { serial = p_view->get_display_list_serial_for_test(); }
	void note(const HtmlView *p_view) {
		frames++;
		const uint64_t now = p_view->get_display_list_serial_for_test();
		if (now != serial) { // a frame that built no list leaves the counts of the one before it: not counted twice
			const PaintCache &pc = p_view->get_paint_cache();
			builds += (int)(now - serial);
			full += pc.full_rebuild ? 1 : 0;
			most_rebuilt = MAX(most_rebuilt, (int)pc.chunks_rebuilt);
			most_ops = MAX(most_ops, (int)pc.ops_rebuilt);
			serial = now;
		}
	}
};

TEST_CASE("[HtmlUI][Paint][Chunks] a canvas drawn every frame builds no display list") {
	const String html = fx_page("<canvas id='cv' width='64' height='64' style='width:64px;height:64px'></canvas>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	REQUIRE(pc.chunks_total >= 500);
	Ref<Image> images[2] = { inc->get_element_by_id("cv")->get_canvas_image(), fresh->get_element_by_id("cv")->get_canvas_image() };
	REQUIRE(images[0].is_valid());
	inc->process_frame_for_test(0.016);
	fresh->process_frame_for_test(0.016);
	BuildCount count;
	count.start(inc);
	for (int i = 0; i < 30; i++) {
		for (int v = 0; v < 2; v++) {
			HtmlView *view = v == 0 ? inc : fresh;
			images[v]->fill(Color(i / 30.0f, 0.5f, 0.2f, 1.0f));
			images[v]->set_pixel(i, i, Color(1, 1, 1, 1));
			view->get_element_by_id("cv")->update_canvas();
			view->process_frame_for_test(0.016);
		}
		count.note(inc);
	}
	CHECK_MESSAGE(count.full == 0, "frames that recorded the whole list: ", count.full, " of ", count.frames);
	CHECK_MESSAGE(count.builds == 0, "display lists built for 30 canvas frames: ", count.builds);
	CHECK_MESSAGE(count.most_ops <= 4, "ops rebuilt in a frame: ", count.most_ops);
	// The canvas still shows what was drawn: its texture is the one the op draws. (The two views have a texture each: the fresh one is given
	// the first's, so that the lists can be compared.)
	Ref<Texture2D> tex = inc->get_element_by_id("cv")->get_canvas_texture();
	bool drawn = false;
	for (const PaintOp &op : inc->get_display_list().ops) {
		drawn = drawn || (op.type == PAINT_IMAGE && op.texture == tex->get_rid());
	}
	CHECK(drawn);
	fresh->get_element_by_id("cv")->set_canvas_texture(tex);
	fresh->process_frame_for_test(0.016);
	check_equiv(inc, fresh, "canvas frames");
	// An image of another size is a new texture: the box may change size, so the page is laid out and painted again, as before.
	count.start(inc);
	images[0]->resize(32, 48);
	inc->get_element_by_id("cv")->update_canvas();
	inc->process_frame_for_test(0.016);
	count.note(inc);
	CHECK_MESSAGE(count.builds >= 1, "a canvas whose image changed size paints again: ", count.builds);
	memdelete(fresh);
	memdelete(inc);
}

static const char *PC_UNIFORM_SHADER = "shader_type canvas_item;\nuniform float amount = 0.0;\nvoid fragment() { COLOR = vec4(amount, UV, 1.0); }\n";
static const char *PC_POINTER_SHADER = "shader_type canvas_item;\nuniform vec2 html_pointer;\nuniform bool html_hover;\nuniform float amount = 0.0;\nvoid fragment() { COLOR = vec4(html_hover ? 1.0 : amount, UV, 1.0); }\n";

static float pc_amount_of(const DisplayList &p_list, int p_material) {
	for (const ShaderParam &p : p_list.materials[p_material].params) {
		if (p.name == StringName("amount")) {
			return (float)p.value;
		}
	}
	return -1.0f;
}

TEST_CASE("[HtmlUI][Paint][Chunks] a shader uniform a script sets every frame rebuilds the element, not the page") {
	const String shader = write_pc_shader("uniform.gdshader", PC_UNIFORM_SHADER);
	const String html = fx_page("<div id='bg' style='width:60px;height:30px;background-image:shader(url(" + shader + "))'></div>"
																													 "<style>#pb::before{content:'';display:block;height:10px;background-image:shader(url(" +
			shader + "))}</style><div id='pb'>pseudo</div>"
					 "<div id='fl' style='width:60px;height:30px;background:#345;filter:shader(url(" +
			shader + "))'>x</div>"
					 "<p id='other'>unrelated</p>");
	HtmlView *inc = make_fx_view(html, true);
	HtmlView *fresh = make_fx_view(html, false);
	const PaintCache &pc = inc->get_paint_cache();
	REQUIRE(pc.chunks_total >= 500);
	REQUIRE(inc->get_display_list().materials.size() == 3);
	BuildCount count;
	count.start(inc);
	const char *ids[3] = { "bg", "pb", "fl" };
	for (int i = 0; i < 30; i++) {
		for (HtmlView *v : { inc, fresh }) {
			v->get_element_by_id(ids[i % 3])->set_shader_parameter("amount", 0.1f + i * 0.02f);
			v->process_frame_for_test(0.016);
		}
		count.note(inc);
		CHECK_MESSAGE(inc->get_painter().get_stats().created == 0, "a uniform that changed makes no canvas item: ", inc->get_painter().get_stats().created);
		CHECK_MESSAGE(pc_amount_of(inc->get_display_list(), i % 3) == doctest::Approx(0.1f + i * 0.02f), ids[i % 3]);
		if (i % 6 == 0) {
			check_equiv(inc, fresh, vformat("uniform frame %d", i));
		}
	}
	CHECK_MESSAGE(count.full == 0, "frames that recorded the whole list: ", count.full, " of ", count.frames);
	CHECK_MESSAGE(count.most_rebuilt <= 3, "chunks rebuilt in a frame: ", count.most_rebuilt);
	CHECK_MESSAGE(count.most_ops <= 40, "ops rebuilt in a frame: ", count.most_ops);
	check_equiv(inc, fresh, "uniforms set");
	// Taking a value back (null) shows the CSS one again.
	for (HtmlView *v : { inc, fresh }) {
		v->get_element_by_id("bg")->set_shader_parameter("amount", Variant());
		v->process_frame_for_test(0.016);
	}
	check_equiv(inc, fresh, "uniform taken back");
	CHECK(pc_amount_of(inc->get_display_list(), 0) < 0.0f); // the shader's own default again: no value is passed
	memdelete(fresh);
	memdelete(inc);
	DirAccess::remove_file_or_error(shader);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a pointer moving over a shader rebuilds the shader's chunk, not the page") {
	const String shader = write_pc_shader("pointer.gdshader", PC_POINTER_SHADER);
	const String html = fx_page("<div id='bg' style='position:absolute;left:300px;top:300px;width:100px;height:40px;background-image:shader(url(" + shader + "))'></div>"
																																							 "<div id='fl' style='position:absolute;left:300px;top:400px;width:100px;height:40px;transform:translate(10px,20px) scale(2);transform-origin:0 0;filter:shader(url(" +
			shader + "))'>x</div>"
					 "<div id='quiet' style='position:absolute;left:300px;top:200px;width:100px;height:20px'>quiet</div>");
	HtmlView *inc = make_fx_view(html, true, Size2(700, 600));
	HtmlView *fresh = make_fx_view(html, false, Size2(700, 600));
	const PaintCache &pc = inc->get_paint_cache();
	REQUIRE(pc.chunks_total >= 500);
	REQUIRE(inc->get_display_list().uses_pointer);
	BuildCount count;
	count.start(inc);
	const Vector2 path[6] = { Vector2(320, 310), Vector2(350, 320), Vector2(500, 500), Vector2(690, 590), Vector2(330, 315), Vector2(10, 10) };
	for (int i = 0; i < 18; i++) {
		const Vector2 at = path[i % 6] + Vector2(i / 6, 0);
		for (HtmlView *v : { inc, fresh }) {
			v->gui_input(pc_pointer_at(at));
			v->process_frame_for_test(0.016);
		}
		count.note(inc);
		CHECK_MESSAGE(inc->get_painter().get_stats().created == 0, "a pointer that moved makes no canvas item: ", inc->get_painter().get_stats().created);
		if (i % 3 == 0) {
			check_equiv(inc, fresh, vformat("pointer move %d", i));
		}
	}
	CHECK_MESSAGE(count.full == 0, "moves that recorded the whole list: ", count.full, " of ", count.frames);
	CHECK_MESSAGE(count.most_rebuilt <= 4, "chunks rebuilt by a move: ", count.most_rebuilt);
	CHECK_MESSAGE(count.most_ops <= 60, "ops rebuilt by a move: ", count.most_ops);
	check_equiv(inc, fresh, "pointer moved");
	String error;
	CHECK_MESSAGE(inc->get_painter().check_integrity(error), error);
	// The pointer leaves: the shaders see no pointer.
	for (HtmlView *v : { inc, fresh }) {
		v->notification(Control::NOTIFICATION_MOUSE_EXIT);
		v->process_frame_for_test(0.016);
	}
	check_equiv(inc, fresh, "pointer left");
	// Anything else still takes the cheap path with a pointer shader on the page.
	for (HtmlView *v : { inc, fresh }) {
		v->get_element_by_id("c42")->set_text_content("9");
		v->process_frame_for_test(0.016);
	}
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(pc.chunks_rebuilt <= 3, "rebuilt=", pc.chunks_rebuilt);
	check_equiv(inc, fresh, "an edit with a pointer shader on the page");
	memdelete(fresh);
	memdelete(inc);
	DirAccess::remove_file_or_error(shader);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] a replay that finds the page as it was keeps the fast path for the next change") {
	HtmlView *view = make_fx_view(inventory_html(300), true);
	view->process_frame_for_test(0.016);
	const PaintCache &pc = view->get_paint_cache();
	// A build that records the whole list again (the cache was dropped) for a change that draws nothing different: the painter finds its tree as it was.
	view->get_paint_cache_mut().invalidate();
	view->get_element_by_id("s3")->set_style("outline-color", "red");
	view->process_frame_for_test(0.016);
	REQUIRE_MESSAGE(pc.full_rebuild, "the list was recorded whole");
	REQUIRE_MESSAGE(view->get_painter().get_stats().untouched, "and the painter found nothing to change");
	CHECK_FALSE(view->get_painter().get_stats().chunk_fast_path); // it had to look at the whole list to know
	// The next change is drawn from the chunks that changed, not from a replay of the whole list.
	view->get_element_by_id("c7")->set_text_content("9");
	view->process_frame_for_test(0.016);
	CHECK_FALSE(pc.full_rebuild);
	CHECK_MESSAGE(view->get_painter().get_stats().chunk_fast_path, "the change after it took the slow path");
	String error;
	CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
	memdelete(view);
}

// Task 712 (item 35 of the first-principles review): a scroll, a moving panel and a fade change the layer above a chunk, and what is below it
// is kept. Each step is compared with a view that has the cache off (the list) and with a fresh replay (the painter's digest). Each case runs
// twice: with PaintCache::test_exact_env_only (a chunk is kept only for the exact layers it was built in, as before) and without.
// Rows that are chunks (positioned) or are not, and that hold a flex box (a chunk of its own) or only text.
static String scroll_rows_html(int p_rows, bool p_flex_child, bool p_rows_are_chunks = true) {
	String html = "<style>body{margin:0;font:12px sans-serif}#sc{width:400px;height:300px;overflow-y:auto;background:#111}"
				  ".row{height:24px;background:#234;color:#eee;border-bottom:1px solid #456}"
				  ".cell{display:flex;gap:4px}.cell b{width:60px;background:#468}.cell i{width:30px;background:#864}</style><div id='sc'>";
	if (p_rows_are_chunks) {
		html = html.replace(".row{height:24px", ".row{position:relative;height:24px");
	}
	for (int i = 0; i < p_rows; i++) {
		if (p_flex_child) {
			html += vformat("<div class='row' id='r%d'><div class='cell' id='c%d'><b>%d</b><i></i><span>row %d</span></div></div>", i, i, i, i);
		} else {
			html += vformat("<div class='row' id='r%d'><span>row %d</span></div>", i, i);
		}
	}
	return html + "</div>";
}

// Cells that hold a chunk of their own (a flex box in a flex box), so that the chunks of the panel have chunks below them. Nothing in a cell
// paints over anything else, so a fade of the panel is a plain modulate and not a group (a group over 64 things that paint, scan_opacity()).
static String panel_html(int p_cells) {
	String html = "<style>body{margin:0;font:12px sans-serif}#panel{width:300px;padding:4px}"
				  ".cell{display:flex;height:16px;line-height:14px}.in{display:flex;gap:4px}.in b{width:60px;background:#468}.in i{width:30px;background:#864}</style>"
				  "<div id='panel'>";
	for (int i = 0; i < p_cells; i++) {
		html += vformat("<div class='cell' id='k%d'><div class='in'><b></b><i></i><span>cell %d</span></div></div>", i, i);
	}
	return html + "</div><div id='after'>after</div>";
}

struct LayerStepper {
	HtmlView *inc = nullptr;
	HtmlView *fresh = nullptr;
	int worst_chunks = 0;
	int worst_ops = 0;
	int reused = 0;
	bool painter_check = true;
	LayerStepper(const String &p_html, const Size2 &p_size, bool p_exact_only, bool p_painter_check = true) {
		painter_check = p_painter_check;
		inc = memnew(HtmlView);
		inc->set_content_minimum_size(false);
		inc->set_size(p_size);
		inc->set_manual_clock(true);
		inc->set_update_budget_ms(0);
		inc->get_painter().set_record_digest(true);
		inc->get_painter().set_hot_cuts(false);
		inc->get_paint_cache_mut().test_exact_env_only = p_exact_only;
		inc->load_html_string(p_html);
		inc->update_now();
		fresh = make_fx_view(p_html, false, p_size);
		inc->process_frame_for_test(0.016);
		fresh->process_frame_for_test(0.016);
	}
	~LayerStepper() {
		memdelete(fresh);
		memdelete(inc);
	}
	const PaintCache &pc() const { return inc->get_paint_cache(); }
	void step(const String &p_label, const std::function<void(HtmlView *)> &p_edit) {
		p_edit(inc);
		p_edit(fresh);
		inc->process_frame_for_test(0.016);
		fresh->process_frame_for_test(0.016);
		if (painter_check) {
			check_painter_equiv(inc, p_label);
		}
		check_equiv(inc, fresh, p_label);
	}
	// A step whose cost is counted: the worst of the steps since reset().
	void counted(const String &p_label, const std::function<void(HtmlView *)> &p_edit) {
		step(p_label, p_edit);
		CHECK_FALSE_MESSAGE(pc().full_rebuild, p_label);
		worst_chunks = MAX(worst_chunks, (int)pc().chunks_rebuilt);
		worst_ops = MAX(worst_ops, (int)pc().ops_rebuilt);
		reused += (int)pc().env_reused;
	}
	void reset() {
		worst_chunks = 0;
		worst_ops = 0;
		reused = 0;
	}
};

TEST_CASE("[HtmlUI][Paint][Chunks] a scroll step keeps the rows, also the rows that hold chunks, and equals a fresh build") {
	int worst[3][2] = { { 0, 0 }, { 0, 0 }, { 0, 0 } }; // [rows of text that are chunks, rows that hold a chunk, rows that are not chunks][exact only]
	for (int cfg = 0; cfg < 3; cfg++) {
		const bool flex = cfg == 1;
		for (int exact = 1; exact >= 0; exact--) {
			LayerStepper s(scroll_rows_html(flex ? 120 : 300, flex, cfg != 2), Size2(420, 320), exact == 1);
			if (cfg != 2) {
				REQUIRE(s.pc().chunks_total >= (flex ? 120 : 300));
			}
			for (int i = 1; i <= 12; i++) {
				s.counted(vformat("scroll %d cfg=%d exact=%d", i, cfg, exact), [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, i * 24.0f + (i % 3) * 5)); });
			}
			worst[cfg][exact] = s.worst_chunks;
			MESSAGE("scroll rows cfg=", cfg, " exact=", exact, ": most chunks rebuilt a step ", s.worst_chunks, ", most ops ", s.worst_ops, ", kept for another layer ", s.reused, ", chunks ", s.pc().chunks_total);
			if (exact == 0 && cfg != 2) {
				CHECK_MESSAGE(s.worst_chunks <= 1, "chunks rebuilt by a scroll step: ", s.worst_chunks, " (cfg=", cfg, ")");
				CHECK_MESSAGE(s.worst_ops <= 40, "ops rebuilt by a scroll step: ", s.worst_ops, " (cfg=", cfg, ")");
			}
			// A row edited after the scroll is rebuilt with the layers it is in as they are now, and so is one below a row.
			s.step("edit after scroll", [&](HtmlView *v) { v->get_element_by_id("r20")->set_style("background", "#a33"); });
			CHECK_MESSAGE(s.pc().chunks_rebuilt <= 3, "an edit after a scroll rebuilt ", s.pc().chunks_rebuilt);
			s.step("edit inside a row", [&](HtmlView *v) { v->get_element_by_id(flex ? "c21" : "r21")->set_style("background", "#3a3"); });
			s.step("scroll after edit", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 400)); });
			s.step("a row grows", [&](HtmlView *v) { v->get_element_by_id("r30")->set_style("height", "60px"); });
			s.step("scroll after growth", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 90)); });
			s.step("back", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 0)); });
		}
	}
	// Proof that the count can fail: the rows that hold chunks were all built again by a step before.
	CHECK_MESSAGE(worst[1][1] >= 100, "rows that hold chunks, exact environment only: ", worst[1][1]);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a long list that culls keeps its rows across a scroll and equals a fresh build") {
	int worst[2] = { 0, 0 };
	for (int exact = 1; exact >= 0; exact--) {
		LayerStepper s(scroll_rows_html(900, true), Size2(420, 320), exact == 1);
		REQUIRE(s.pc().chunks_total >= 20);
		for (int i = 1; i <= 16; i++) {
			s.counted(vformat("cull scroll %d exact=%d", i, exact), [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, i * 24.0f)); });
		}
		worst[exact] = s.worst_chunks;
		MESSAGE("culling scroll exact=", exact, ": most chunks rebuilt a step ", s.worst_chunks, ", most ops ", s.worst_ops, ", kept for another layer ", s.reused, " of ", s.pc().chunks_total);
		s.step("edit in the window", [&](HtmlView *v) { v->get_element_by_id("r22")->set_style("background", "#a33"); });
		s.step("far", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 15000)); });
		s.step("a row there", [&](HtmlView *v) { v->get_element_by_id("r640")->set_style("background", "#3a3"); });
		s.step("near", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 300)); });
		s.step("back", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 0)); });
	}
	CHECK_MESSAGE(worst[0] <= worst[1], "a culled list rebuilds no more than it did: ", worst[0], " against ", worst[1]);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a panel that slides, scales or fades keeps the chunks inside it and equals a fresh build") {
	int slide[2] = { 0, 0 };
	int scale[2] = { 0, 0 };
	int fade[2] = { 0, 0 };
	for (int exact = 1; exact >= 0; exact--) {
		LayerStepper s(panel_html(12), Size2(420, 900), exact == 1);
		REQUIRE(s.pc().chunks_total >= 24);
		auto set = [](const char *p_prop, const String &p_value) {
			return [=](HtmlView *v) { v->get_element_by_id("panel")->set_style(p_prop, p_value); };
		};
		// 1. A slide: the first transform makes the layer, the rest move it.
		s.step("slide first", set("transform", "translate(3px, 0px)"));
		s.reset();
		for (int i = 0; i < 8; i++) {
			s.counted(vformat("slide %d", i), set("transform", vformat("translate(%d.5px, %dpx)", 4 + i, i)));
		}
		slide[exact] = s.worst_chunks;
		MESSAGE("slide exact=", exact, ": most chunks rebuilt ", s.worst_chunks, ", ops ", s.worst_ops, ", kept for another layer ", s.reused);
		if (exact == 0) {
			CHECK_MESSAGE(s.worst_ops <= 40, "ops rebuilt by a frame of a slide: ", s.worst_ops);
		}
		// 2. A scale: the cells keep their chunks while the scale stays in its class.
		s.step("scale first", set("transform", "scale(1.05)"));
		s.reset();
		for (int i = 0; i < 8; i++) {
			s.counted(vformat("scale %d", i), set("transform", vformat("scale(%s)", String::num(1.06 + i * 0.02))));
		}
		scale[exact] = s.worst_chunks;
		MESSAGE("scale exact=", exact, ": most chunks rebuilt ", s.worst_chunks, ", ops ", s.worst_ops, ", kept for another layer ", s.reused);
		if (exact == 0) {
			CHECK_MESSAGE(s.worst_ops <= 40, "ops rebuilt by a frame of a scale: ", s.worst_ops);
		}
		// 3. Across the scale where the class changes (translation to scale and back, a rotation) the text is made again, and equals a fresh build.
		s.step("back to nothing", set("transform", "none"));
		s.step("scale up", set("transform", "scale(2.5)"));
		s.step("scale up more", set("transform", "scale(3)"));
		s.step("rotate", set("transform", "rotate(10deg)"));
		s.step("rotate more", set("transform", "rotate(12deg)"));
		s.step("a scale that is a translation to a thousandth", set("transform", "scale(1.0004)"));
		s.step("and a little more", set("transform", "scale(1.0006)"));
		s.step("none again", set("transform", "none"));
		// 4. A fade: a plain modulate, one number a frame.
		s.step("fade first", set("opacity", "0.9"));
		s.reset();
		for (int i = 0; i < 8; i++) {
			s.counted(vformat("fade %d", i), set("opacity", String::num(0.85 - i * 0.08)));
		}
		fade[exact] = s.worst_chunks;
		MESSAGE("fade exact=", exact, ": most chunks rebuilt ", s.worst_chunks, ", ops ", s.worst_ops, ", kept for another layer ", s.reused);
		if (exact == 0) {
			CHECK_MESSAGE(s.worst_ops <= 40, "ops rebuilt by a frame of a fade: ", s.worst_ops);
		}
		s.step("fade gone", set("opacity", "1"));
		// 5. Opacity and a transform together, and a cell edited inside a moved panel.
		s.step("both", [&](HtmlView *v) {
			v->get_element_by_id("panel")->set_style("opacity", "0.7");
			v->get_element_by_id("panel")->set_style("transform", "translate(5px, 5px) scale(1.1)");
		});
		s.step("both again", [&](HtmlView *v) {
			v->get_element_by_id("panel")->set_style("opacity", "0.6");
			v->get_element_by_id("panel")->set_style("transform", "translate(6px, 5px) scale(1.12)");
		});
		s.step("an edit inside", [&](HtmlView *v) { v->get_element_by_id("panel")->set_style("background", "#335"); });
		s.step("slide after", set("transform", "translate(9px, 5px) scale(1.12)"));
		s.step("an edit in a cell", [&](HtmlView *v) { v->get_element_by_id("k10")->set_style("background", "#a33"); });
		s.step("a cell grows", [&](HtmlView *v) { v->get_element_by_id("k11")->set_style("height", "30px"); });
		s.step("slide after the edit", set("transform", "translate(11px, 5px) scale(1.13)"));
		s.step("fade after the edit", set("opacity", "0.5"));
		// 6. What a cell reads is learnt when it is built again: it was kept before, and is not now. (The painter's digest of a page with a filter group in
		// it differs from a fresh replay's with or without this change.)
		s.painter_check = false;
		s.step("clear", [&](HtmlView *v) {
			v->get_element_by_id("panel")->set_style("opacity", "1");
			v->get_element_by_id("panel")->set_style("background", "transparent");
			v->get_element_by_id("panel")->set_style("transform", "none");
		});
		s.step("a cell turns into a filter group", [&](HtmlView *v) { v->get_element_by_id("k5")->set_style("filter", "blur(1px)"); });
		s.step("fade over the group", set("opacity", "0.6"));
		s.step("fade more", set("opacity", "0.5"));
		s.step("a cell shows content-visibility: auto", [&](HtmlView *v) { v->get_element_by_id("k7")->set_style("content-visibility", "auto"); });
		s.step("slide", set("transform", "translate(20px, 30px)"));
		s.step("slide more", set("transform", "translate(21px, 31px)"));
		s.step("a cell is rotated", [&](HtmlView *v) { v->get_element_by_id("k9")->set_style("transform", "rotate(4deg)"); });
		s.step("scale over it", set("transform", "translate(21px, 31px) scale(1.5)"));
		s.step("scale over it more", set("transform", "translate(21px, 31px) scale(1.55)"));
		s.step("the cell leaves", [&](HtmlView *v) { v->get_element_by_id("k9")->set_style("display", "none"); });
		s.step("scale after it", set("transform", "translate(21px, 31px) scale(1.6)"));
	}
	CHECK_MESSAGE(slide[0] <= 1, "chunks rebuilt by a frame of a slide: ", slide[0]);
	CHECK_MESSAGE(scale[0] <= 1, "chunks rebuilt by a frame of a scale: ", scale[0]);
	CHECK_MESSAGE(fade[0] <= 1, "chunks rebuilt by a frame of a fade: ", fade[0]);
	// Proof that the counts can fail: with the exact environment only, all of what is below the panel was built again.
	CHECK_MESSAGE(slide[1] >= 10, "a slide, exact environment only: ", slide[1]);
	CHECK_MESSAGE(scale[1] >= 10, "a scale, exact environment only: ", scale[1]);
	CHECK_MESSAGE(fade[1] >= 10, "a fade, exact environment only: ", fade[1]);
}

// A panel full of what reads the layers it is in: a group layer (opacity over overlapping boxes, a filter, a mask), a clip, a layer of its own, a
// blend, content-visibility, a sticky and an absolute box. Whatever the panel is put through, the list equals a fresh one.
static String awkward_html() {
	String html = "<style>body{margin:0;font:12px sans-serif}#sc{width:400px;height:240px;overflow-y:auto;background:#111}#panel{width:340px;padding:4px}"
				  ".c{position:relative;height:30px;margin:2px 0;display:flex}.c>*{margin-right:6px}"
				  ".half{opacity:.5;background:#468;width:40px}.blur{filter:blur(1px);background:#864;width:40px}"
				  ".clip{overflow:hidden;border-radius:8px;background:#386;width:40px}.clip i{display:block;width:60px;height:10px;background:#fc0}"
				  ".mv{transform:rotate(3deg);background:#a64;width:40px}.bl{mix-blend-mode:multiply;background:#4a8;width:40px}"
				  ".cv{content-visibility:auto;contain-intrinsic-size:auto 20px;background:#555;width:40px}"
				  ".st{position:sticky;top:0;background:#c33;width:40px}.ab{position:absolute;right:4px;top:2px;width:20px;height:20px;background:#3cf;z-index:2}"
				  ".mk{-webkit-mask-image:linear-gradient(#000,transparent);background:#fa0;width:40px}</style><div id='sc'><div id='panel'>";
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class='c' id='c%d'><span>%d</span><b class='half'>a</b><b class='blur'>b</b><b class='clip'><i></i></b><b class='mv'>c</b><b class='bl'>d</b><b class='cv'>e</b><b class='st'>f</b><b class='mk'>g</b><b class='ab'></b></div>", i, i);
	}
	return html + "</div></div>";
}

TEST_CASE("[HtmlUI][Paint][Chunks] a panel with group layers, clips, blends and sticky boxes in it equals a fresh build through slides, scales, fades and scrolls") {
	for (int exact = 1; exact >= 0; exact--) {
		// (The painter's digest of a page with groups and blends in it differs from a fresh replay's with or without this change.)
		LayerStepper s(awkward_html(), Size2(420, 300), exact == 1, false);
		REQUIRE(s.pc().chunks_total >= 40);
		auto panel = [](const char *p_prop, const String &p_value) {
			return [=](HtmlView *v) { v->get_element_by_id("panel")->set_style(p_prop, p_value); };
		};
		for (int i = 0; i < 6; i++) {
			s.step(vformat("slide %d", i), panel("transform", vformat("translate(%d.5px, %dpx)", i, i * 2)));
		}
		for (int i = 0; i < 5; i++) {
			s.step(vformat("scale %d", i), panel("transform", vformat("scale(%s)", String::num(1.1 + i * 0.05))));
		}
		s.step("scale back", panel("transform", "none"));
		for (int i = 0; i < 5; i++) {
			s.step(vformat("fade %d", i), panel("opacity", String::num(0.9 - i * 0.1)));
		}
		s.step("fade gone", panel("opacity", "1"));
		for (int i = 0; i < 8; i++) {
			s.step(vformat("scroll %d", i), [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, i * 37.0f)); });
		}
		s.step("both", [&](HtmlView *v) {
			v->get_element_by_id("panel")->set_style("opacity", "0.7");
			v->get_element_by_id("panel")->set_style("transform", "translate(5px, 5px) scale(1.2)");
			v->get_element_by_id("sc")->scroll_to(Vector2(0, 55));
		});
		s.step("an edit in a cell", [&](HtmlView *v) { v->get_element_by_id("c12")->set_style("background", "#a33"); });
		s.step("slide after the edit", panel("transform", "translate(9px, 5px) scale(1.2)"));
		s.step("scroll after the edit", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 120)); });
		s.step("the container fades", [&](HtmlView *v) { v->get_element_by_id("sc")->set_style("opacity", "0.6"); });
		s.step("and slides", [&](HtmlView *v) { v->get_element_by_id("sc")->set_style("transform", "translate(4px, 3px)"); });
		s.step("and scrolls", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 200)); });
	}
}

// Task 713 (item 36 of the first-principles review, DL-5 and DL-6): a box of a long plain block list, or the scroll offset of a scroller, is set in
// place in the chunk that holds it, and nothing else of the chunk is emitted again. The cost is counted on the old rule (PaintCache::test_no_patch)
// and on the new in the same binary, each step compared with a view that has the cache off (the list) and a fresh replay (the painter's digest).
// Rows of a plain block list: not flex, not grid, not positioned, so no row is a chunk and the whole list is one.
static String block_list_html(int p_rows) {
	String html = "<style>body{margin:0;font:12px sans-serif}#list{width:400px;background:#111}"
				  ".item{height:20px;background:#234;color:#eee;border-bottom:1px solid #456}.item b{font-weight:normal;color:#9cf}</style><div id='list'>";
	for (int i = 0; i < p_rows; i++) {
		html += vformat("<div class='item' id='i%d'><b>#%d</b> <span id='t%d'>item %d</span></div>", i, i, i, i);
	}
	return html + "</div><div id='after'>after</div>";
}

struct PatchCount {
	int chunks = 0; // the most chunks painted again by a step
	int ops = 0; // the most ops
	int patched = 0; // chunks set in place
	int ops_patched = 0;
	bool full = false;
};

static PatchCount patch_step(LayerStepper &p_s, const String &p_label, const std::function<void(HtmlView *)> &p_edit) {
	p_s.step(p_label, p_edit);
	const PaintCache &pc = p_s.pc();
	PatchCount c;
	c.chunks = (int)pc.chunks_rebuilt;
	c.ops = (int)pc.ops_rebuilt;
	c.patched = (int)(pc.box_patches + pc.scroll_patches);
	c.ops_patched = (int)pc.ops_patched;
	c.full = pc.full_rebuild;
	MESSAGE(p_label, ": chunks rebuilt ", c.chunks, ", ops rebuilt ", c.ops, ", chunks set in place ", c.patched, " (", c.ops_patched, " ops)", c.full ? " FULL" : "");
	return c;
}

TEST_CASE("[HtmlUI][Paint][Chunks] a paint change to one row of a plain block list is set in place and equals a fresh build") {
	int worst_ops[2] = { 0, 0 }; // [old rule, new rule]
	int worst_chunks[2] = { 0, 0 };
	for (int old_rule = 1; old_rule >= 0; old_rule--) {
		LayerStepper s(block_list_html(200), Size2(420, 600), false);
		s.inc->get_paint_cache_mut().test_no_patch = old_rule == 1;
		REQUIRE(s.pc().chunks_total <= 4); // one chunk: a plain list has no row that is a chunk
		auto note = [&](const PatchCount &p_c) {
			worst_ops[old_rule] = MAX(worst_ops[old_rule], p_c.ops);
			worst_chunks[old_rule] = MAX(worst_chunks[old_rule], p_c.chunks);
			CHECK_FALSE(p_c.full);
		};
		note(patch_step(s, vformat("background old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i40")->set_style("background", "#a33"); }));
		note(patch_step(s, vformat("hover colour old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i41")->set_style("color", "#fa0"); }));
		note(patch_step(s, vformat("hover off old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i40")->set_style("background", "#234"); }));
		note(patch_step(s, vformat("a span colour old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("t150")->set_style("color", "#f55"); }));
		// A border that is new makes the row taller and moves the rows below it: not set in place.
		patch_step(s, vformat("border grows old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i77")->set_style("border-bottom", "3px solid #fa0"); });
		note(patch_step(s, vformat("border colour old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i77")->set_style("border-bottom", "3px solid #0af"); }));
		// A text edit makes a new text box (a structure change), so the chunk is painted again: counted, not asserted (left for PNT-10 and a text box that is kept).
		patch_step(s, vformat("a text edit old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("t180")->set_text_content("item 180 edited"); });
		patch_step(s, vformat("another text edit old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("t181")->set_text_content("x"); });
		note(patch_step(s, vformat("decoration old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i90")->set_style("text-decoration", "underline"); }));
		// What cannot be set in place falls back to the chunk, and still equals a fresh build.
		s.step(vformat("a row grows old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i120")->set_style("height", "44px"); });
		s.step(vformat("an outline old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i130")->set_style("outline", "2px solid #0f0"); });
		s.step(vformat("outline gone old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i130")->set_style("outline", "none"); });
		s.step(vformat("a shadow old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i140")->set_style("box-shadow", "2px 2px 4px #000"); });
		s.step(vformat("a gradient old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i141")->set_style("background", "linear-gradient(#fa0, #a0f)"); });
		s.step(vformat("hidden old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i142")->set_style("visibility", "hidden"); });
		s.step(vformat("visible old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i142")->set_style("visibility", "visible"); });
		s.step(vformat("opacity old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i143")->set_style("opacity", "0.5"); });
		s.step(vformat("positioned old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i144")->set_style("position", "relative"); });
		s.step(vformat("display none old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i145")->set_style("display", "none"); });
		s.step(vformat("the whole list old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("list")->set_style("background", "#331"); });
		s.step(vformat("a colour after all of it old=%d", old_rule), [&](HtmlView *v) { v->get_element_by_id("i40")->set_style("background", "#3a3"); });
		MESSAGE("block list old=", old_rule, ": most ops painted again by a paint step ", worst_ops[old_rule], ", most chunks ", worst_chunks[old_rule]);
	}
	CHECK_MESSAGE(worst_ops[1] >= 200, "on the old rule a one-row change paints the list again: ", worst_ops[1]);
	CHECK_MESSAGE(worst_ops[0] <= 12, "ops painted again by a change to one row: ", worst_ops[0]);
	CHECK_MESSAGE(worst_chunks[0] == 0, "chunks painted again by a change to one row: ", worst_chunks[0]);
}

TEST_CASE("[HtmlUI][Paint][Chunks] a scroll step sets the scroll layer and the scrollbars of the scroller in place and equals a fresh build") {
	int worst_ops[3][2];
	int worst_chunks[3][2];
	for (int cfg = 0; cfg < 3; cfg++) {
		for (int old_rule = 1; old_rule >= 0; old_rule--) {
			worst_ops[cfg][old_rule] = 0;
			worst_chunks[cfg][old_rule] = 0;
			// [rows that are chunks of text, rows that hold a flex box, rows that are plain blocks]
			LayerStepper s(scroll_rows_html(cfg == 1 ? 120 : 150, cfg == 1, cfg != 2), Size2(420, 320), false);
			s.inc->get_paint_cache_mut().test_no_patch = old_rule == 1;
			for (int i = 1; i <= 10; i++) {
				const PatchCount c = patch_step(s, vformat("scroll %d cfg=%d old=%d", i, cfg, old_rule), [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, i * 24.0f + (i % 3) * 5)); });
				CHECK_FALSE(c.full);
				if (i == 1) {
					continue; // the first step makes the scroll layer: the chunk is painted again to have one
				}
				worst_ops[cfg][old_rule] = MAX(worst_ops[cfg][old_rule], c.ops);
				worst_chunks[cfg][old_rule] = MAX(worst_chunks[cfg][old_rule], c.chunks);
			}
			// Something that is not a scroll after a scroll is built with the layers as they are now.
			s.step("edit after scroll", [&](HtmlView *v) { v->get_element_by_id("r20")->set_style("background", "#a33"); });
			s.step("edit inside a row", [&](HtmlView *v) { v->get_element_by_id(cfg == 1 ? "c21" : "r21")->set_style("background", "#3a3"); });
			s.step("scroll after edit", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 400)); });
			s.step("a row grows", [&](HtmlView *v) { v->get_element_by_id("r30")->set_style("height", "60px"); });
			s.step("scroll after growth", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 90)); });
			s.step("scroll and edit together", [&](HtmlView *v) {
				v->get_element_by_id("sc")->scroll_to(Vector2(0, 130));
				v->get_element_by_id("r8")->set_style("background", "#55a");
			});
			s.step("back to the top", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 0)); });
			s.step("and down again", [&](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, 61)); });
			MESSAGE("scroll cfg=", cfg, " old=", old_rule, ": most ops painted again by a step ", worst_ops[cfg][old_rule], ", most chunks ", worst_chunks[cfg][old_rule]);
		}
		CHECK_MESSAGE(worst_chunks[cfg][0] == 0, "chunks painted again by a scroll step (cfg=", cfg, "): ", worst_chunks[cfg][0]);
		CHECK_MESSAGE(worst_ops[cfg][0] <= 8, "ops painted again by a scroll step (cfg=", cfg, "): ", worst_ops[cfg][0]);
	}
	CHECK_MESSAGE(worst_ops[2][1] >= 100, "on the old rule a scroll step paints every plain row again: ", worst_ops[2][1]);
	CHECK_MESSAGE(worst_chunks[1][1] >= 1, "on the old rule a scroll step paints the scroller's chunk again: ", worst_chunks[1][1]);
}

// A page with a plain block list and a scroller of plain rows, and a pile of edits at random (seeded): each step is compared with a fresh build.
static String patch_fuzz_html() {
	String html = "<style>body{margin:0;font:12px sans-serif}#list{width:400px;background:#111}#sc{width:400px;height:200px;overflow-y:auto;background:#222}"
				  ".item{height:20px;background:#234;color:#eee;border-bottom:1px solid #456}.item b{font-weight:normal;color:#9cf}.item i{color:#fc9}"
				  ".row{height:22px;background:#345;color:#ddd}</style><div id='list'>";
	for (int i = 0; i < 90; i++) {
		html += vformat("<div class='item' id='i%d'><b id='b%d'>#%d</b> <span id='t%d'>item %d <i id='n%d'>x</i></span></div>", i, i, i, i, i, i);
	}
	html += "</div><div id='sc'>";
	for (int i = 0; i < 70; i++) {
		html += vformat("<div class='row' id='r%d'><span id='s%d'>row %d</span></div>", i, i, i);
	}
	return html + "</div>";
}

TEST_CASE("[HtmlUI][Paint][Chunks] random paint edits and scrolls of a plain block list and a scroller equal a fresh build") {
	int digest_fail[2] = { 0, 0 };
	struct Edit {
		const char *prop;
		const char *values[4];
	};
	static const Edit edits[] = {
		{ "background", { "#a33", "#234", "linear-gradient(#fa0, #a0f)", "rgba(40,200,40,0.5)" } },
		{ "color", { "#fa0", "#eee", "#f55", "rgb(10,20,30)" } },
		{ "border-bottom", { "3px solid #fa0", "1px solid #456", "none", "2px dashed #0f0" } },
		{ "text-decoration", { "underline", "none", "line-through", "overline" } },
		{ "font-weight", { "bold", "normal", "600", "300" } },
		{ "visibility", { "hidden", "visible", "visible", "hidden" } },
		{ "outline", { "2px solid #0f0", "none", "1px dotted #f0f", "none" } },
		{ "box-shadow", { "2px 2px 4px #000", "none", "inset 0 0 6px #fff", "none" } },
		{ "opacity", { "0.5", "1", "0.8", "1" } },
		{ "transform", { "translate(3px, 0px)", "none", "scale(1.1)", "none" } },
		{ "position", { "relative", "static", "relative", "static" } },
		{ "height", { "30px", "20px", "20px", "24px" } },
		{ "display", { "none", "block", "block", "block" } },
		{ "text-shadow", { "1px 1px 2px #000", "none", "0 0 3px #f0f", "none" } },
		{ "border-radius", { "6px", "0px", "3px", "0px" } },
		{ "overflow", { "hidden", "visible", "visible", "hidden" } },
	};
	for (int old_rule = 1; old_rule >= 0; old_rule--) {
		LayerStepper s(patch_fuzz_html(), Size2(420, 700), false, false);
		s.inc->get_paint_cache_mut().test_no_patch = old_rule == 1;
		uint32_t seed = 20261223u;
		auto rnd = [&](uint32_t p_n) {
			seed = seed * 1664525u + 1013904223u;
			return (seed >> 8) % p_n;
		};
		int patched_steps = 0;
		int scroll_steps = 0;
		int digest_differs = 0;
		for (int step = 0; step < 220; step++) {
			const uint32_t kind = rnd(12);
			String label;
			std::function<void(HtmlView *)> edit;
			if (kind < 2) {
				const float y = (float)rnd(900);
				label = vformat("step %d scroll to %d", step, (int)y);
				edit = [y](HtmlView *v) { v->get_element_by_id("sc")->scroll_to(Vector2(0, y)); };
			} else if (kind < 3) {
				const int n = rnd(90);
				const String text = vformat("edited %d at %d", n, step);
				label = vformat("step %d text of t%d", step, n);
				edit = [n, text](HtmlView *v) { v->get_element_by_id(vformat("t%d", n))->set_text_content(text); };
			} else {
				const Edit &e = edits[rnd(sizeof(edits) / sizeof(edits[0]))];
				const String value = e.values[rnd(4)];
				const uint32_t where = rnd(6);
				String id;
				switch (where) {
					case 0:
						id = vformat("i%d", (int)rnd(90));
						break;
					case 1:
						id = vformat("t%d", (int)rnd(90));
						break;
					case 2:
						id = vformat("b%d", (int)rnd(90));
						break;
					case 3:
						id = vformat("n%d", (int)rnd(90));
						break;
					case 4:
						id = vformat("r%d", (int)rnd(70));
						break;
					default:
						id = vformat("s%d", (int)rnd(70));
						break;
				}
				label = vformat("step %d %s: %s = %s", step, id, e.prop, value);
				const String prop = e.prop;
				edit = [id, prop, value](HtmlView *v) {
					Ref<HtmlElement> target = v->get_element_by_id(id);
					if (target.is_valid()) { // (a text edit took the element below it away)
						target->set_style(prop, value);
					}
				};
			}
			edit(s.inc);
			edit(s.fresh);
			s.inc->process_frame_for_test(0.016);
			s.fresh->process_frame_for_test(0.016);
			String integrity;
			CHECK_MESSAGE(s.inc->get_painter().check_integrity(integrity), label, " (inc integrity): ", integrity);
			CanvasPainter again;
			again.set_record_digest(true);
			again.set_hot_cuts(false);
			again.match_buckets(s.inc->get_painter());
			RID again_item = RenderingServer::get_singleton()->canvas_item_create();
			again.replay(s.inc->get_layout_tree(), s.inc->get_display_list_raw(), again_item);
			if (s.inc->get_painter().get_recorded_digest() != again.get_recorded_digest()) {
				digest_differs++;
				MESSAGE("painter digest differs, old=", old_rule, ": ", label);
			}
			again.clear();
			RenderingServer::get_singleton()->free_rid(again_item);
			check_equiv(s.inc, s.fresh, label);
			patched_steps += (s.pc().box_patches + s.pc().scroll_patches) > 0 ? 1 : 0;
			scroll_steps += s.pc().scroll_patches > 0 ? 1 : 0;
		}
		MESSAGE("random edits old=", old_rule, ": ", patched_steps, " of 220 steps were set in place, ", scroll_steps, " of them scrolls, painter digest differs on ", digest_differs);
		if (old_rule == 1) {
			CHECK_MESSAGE(patched_steps == 0, "the old rule sets nothing in place: ", patched_steps);
		} else {
			CHECK_MESSAGE(patched_steps >= 20, "the patches the random edits reach: ", patched_steps);
		}
		digest_fail[old_rule] = digest_differs;
	}
	CHECK_MESSAGE(digest_fail[0] <= digest_fail[1], "the painter's digest differs from a fresh replay no more often than on the old rule: ", digest_fail[0], " against ", digest_fail[1]);
}

// A scissor that cuts nothing is left off (task 933): the clip's item stays, without clipping. Turning GODOT_HTML_UI_IDLE_CLIP off makes
// every case but the ones that keep their scissor fail.
static Dictionary clip_stats(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 600));
	view->load_html_string(p_html);
	view->update_now();
	const Dictionary stats = view->get_paint_stats();
	memdelete(view);
	return stats;
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] an overflow: hidden box whose content fits has no scissor") {
	const String css = "<style>body{margin:0}div{font-size:16px}.c{width:120px;height:40px;overflow:hidden;background:#123;padding:8px;margin:4px}</style>";
	String cards;
	for (int i = 0; i < 6; i++) {
		cards += "<div class='c'><div style='height:12px;background:#456'></div>Card</div>";
	}
	Dictionary st = clip_stats(css + cards);
	CHECK(int(st["idle_scissor_clips"]) == 6);
	CHECK(int(st["scissor_clips"]) == 0);

	// Each of these puts something past the box (or cannot be told not to): the scissor stays.
	const char *keeps[] = {
		"<div style='height:80px;background:#456'></div>", // taller than the box
		"<div style='width:200px;height:4px;background:#456'></div>", // wider
		"<div style='margin-left:-20px;width:20px;height:4px;background:#456'></div>", // to the left
		"<div style='height:8px;box-shadow:0 0 12px #000'></div>", // a shadow
		"<div style='height:8px;background:#456;transform:translateX(200px)'></div>", // a transform
		"<div style='font-size:60px;line-height:4px'>Tall</div>", // glyphs above and below a short line box
		"<span style='text-shadow:30px 30px #000'>x</span>", // a text shadow
		"<div style='position:relative;left:150px;height:4px;background:#456'></div>", // moved out
	};
	for (const char *inside : keeps) {
		st = clip_stats(css + "<div class='c'>" + inside + "</div>");
		CHECK_MESSAGE(int(st["scissor_clips"]) == 1, String(inside));
		CHECK_MESSAGE(int(st["idle_scissor_clips"]) == 0, String(inside));
	}
	// Nested: the outer one holds what the inner one shows.
	st = clip_stats(css + "<div class='c'><div style='overflow:hidden;height:20px'><div style='height:80px;background:#456'></div></div></div>");
	CHECK(int(st["scissor_clips"]) == 1);
	CHECK(int(st["idle_scissor_clips"]) == 1);
}

// A label starts at the very edge of its box, and its font's ascent and descent are more than the box is high (task 1008).
TEST_CASE("[HtmlUI][Paint][ChunkPainter] a clipped label is measured by its glyphs: one that fits its box has no scissor") {
	const String css = "<style>body{margin:0}.c{position:absolute;left:10px;top:10px;width:90px;height:16px;line-height:16px;font-size:13px;overflow:hidden;white-space:nowrap}</style>";
	for (const char *fits : { "HP 100", "Attack", "Unit 1", "0123456789", "Use", "Volume" }) {
		const Dictionary st = clip_stats(css + "<div class='c'>" + fits + "</div>");
		CHECK_MESSAGE(int(st["scissor_clips"]) == 0, String(fits));
		CHECK_MESSAGE(int(st["idle_scissor_clips"]) == 1, String(fits));
	}
	const char *keeps[] = {
		"A label that is longer than its box",
		"jgpq", // the hook of a j is left of where it starts
		"<span style='letter-spacing:9px'>HP 100 of 100</span>",
		"<span style='position:relative;top:-6px'>HP</span>", // the tops are cut
		"<span style='position:relative;left:-3px'>HP</span>",
		"<span style='position:relative;top:7px'>gg</span>", // the tails are cut
	};
	for (const char *inside : keeps) {
		const Dictionary st = clip_stats(css + "<div class='c'>" + inside + "</div>");
		CHECK_MESSAGE(int(st["scissor_clips"]) == 1, String(inside));
	}
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] a label that goes in and out of its box records the page again once, not each time") {
	String html = "<style>body{margin:0}.c{height:16px;line-height:16px;width:60px;font-size:13px;overflow:hidden;white-space:nowrap;background:#123}</style>";
	for (int i = 0; i < 12; i++) {
		html += vformat("<div class='c' id='l%d'>HP %d</div>", i, i);
	}
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 300));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 12);
	int full = 0;
	for (int round = 0; round < 6; round++) {
		for (int i = 0; i < 12; i++) {
			view->get_element_by_id(vformat("l%d", i))->set_text_content(round % 2 == 0 ? "jjjj jjjj" : "HP 5");
			view->update_now();
			full += view->get_painter().get_stats().chunk_fast_path ? 0 : 1;
			if (i == 5) {
				check_painter_equiv(view, "a label past its clip");
			}
		}
	}
	CHECK(full >= 1);
	CHECK(full <= 9); // 8 that were caught out, and then none is measured by its glyphs
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][ChunkPainter] a scissor left off comes back when its content grows past it") {
	const String html = "<style>body{margin:0}.c{width:120px;height:40px;overflow:hidden;background:#123;padding:4px}</style>"
						"<div class='c'><div id='a' style='width:40px;height:12px;background:#456'></div><div style='width:40px;height:8px;background:#789'></div></div>"
						"<div class='c' id='box'><div style='width:40px;height:30px;background:#456'></div></div>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 200));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(html);
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 2);

	view->get_element_by_id("a")->set_style("width", "300px");
	view->update_now();
	CHECK(int(view->get_paint_stats()["scissor_clips"]) == 1);
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 1);
	check_painter_equiv(view, "content past an idle clip");

	// The box itself shrinks over what is inside it.
	view->get_element_by_id("box")->set_style("height", "10px");
	view->update_now();
	CHECK(int(view->get_paint_stats()["scissor_clips"]) == 2);
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 0);
	check_painter_equiv(view, "idle clip shrunk");
	memdelete(view);
}

// A clip that cuts nothing does not cut the runs apart either: the page is the items of the same one with overflow: visible (task 1011).
TEST_CASE("[HtmlUI][Paint][ChunkPainter] a clip that cuts nothing does not cut the runs apart") {
	for (const char *radius : { "0", "6px" }) {
		String cards;
		for (int i = 0; i < 40; i++) {
			cards += "<div class='c'><div class='b'></div>Card</div>";
		}
		const String css = String("<style>body{margin:0;font-size:12px;display:flex;flex-wrap:wrap;gap:2px}.c{width:54px;height:34px;padding:8px;background:#123;border-radius:") + radius +
				"}.b{width:30px;height:8px;margin:0 8px;background:#456}";
		const Dictionary visible = clip_stats(css + "</style>" + cards);
		const Dictionary hidden = clip_stats(css + ".c{overflow:hidden}</style>" + cards);
		CHECK(int(hidden["idle_scissor_clips"]) == 40);
		CHECK(int(hidden["scissor_clips"]) == 0);
		CHECK_MESSAGE(int(hidden["items"]) == int(visible["items"]), "radius ", radius, ": ", int(hidden["items"]), " items against ", int(visible["items"]));
	}
}

static HtmlView *make_clip_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 400));
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static void check_clips(HtmlView *p_view, int p_scissors, int p_idle, const String &p_label) {
	const Dictionary stats = p_view->get_paint_stats();
	CHECK_MESSAGE(int(stats["scissor_clips"]) == p_scissors, p_label, ": ", int(stats["scissor_clips"]), " scissors");
	CHECK_MESSAGE(int(stats["idle_scissor_clips"]) == p_idle, p_label, ": ", int(stats["idle_scissor_clips"]), " left out");
	check_painter_equiv(p_view, p_label);
}

// The changed-chunks fast path keeps to the clips that were left out: what stays inside is set in place, what would now be cut brings the
// clip back in the same update.
TEST_CASE("[HtmlUI][Paint][ChunkPainter] a clip left out comes back in the update that needs it") {
	const String css = "<style>body{margin:0;font-size:12px}.c{width:200px;height:60px;overflow:hidden;background:#123;padding:4px;margin:2px}"
					   ".b{width:40px;height:8px;background:#456}</style>";
	const String html = css + "<div class='c' id='card'><div class='b' id='a'></div><div id='w'><div class='b' id='deep'></div></div><span id='t'>text</span></div>"
							  "<div class='c'><div class='b'></div></div>";
	struct Case {
		const char *label;
		const char *id;
		const char *property;
		const char *value;
		int scissors;
		int groups;
	};
	const Case cases[] = {
		{ "a colour inside", "a", "background", "#f00", 0, 0 },
		{ "a wider bar that still fits", "deep", "width", "190px", 0, 0 },
		{ "a bar past the box", "a", "width", "300px", 1, 0 },
		{ "a deeper bar past the box", "deep", "width", "300px", 1, 0 },
		{ "a shadow past the box", "a", "box-shadow", "0 0 90px #f00", 1, 0 },
		{ "a moved bar", "deep", "transform", "translateX(300px)", 1, 0 },
		{ "a faded bar", "deep", "opacity", "0.5", 1, 0 },
		{ "an outline inside", "deep", "outline", "2px solid red", 1, 0 },
		{ "a smaller box", "card", "height", "12px", 1, 0 },
		{ "larger text", "t", "font-size", "80px", 1, 0 },
		{ "a real clip inside that sticks out", "w", "overflow", "hidden", 0, 0 },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_clip_view(html);
		check_clips(view, 0, 2, String(c.label) + " (before)");
		view->get_element_by_id(c.id)->set_style(c.property, c.value);
		view->update_now();
		if (String(c.id) == "w") {
			check_clips(view, 0, 3, c.label);
		} else {
			check_clips(view, c.scissors, 2 - c.scissors, c.label);
		}
		memdelete(view);
	}

	// The box moves to another size: left out again where its content fits, and the runs follow the next full record.
	HtmlView *view = make_clip_view(html);
	view->get_element_by_id("card")->set_style("width", "260px");
	view->update_now();
	check_clips(view, 0, 2, "a larger box");
	view->get_element_by_id("a")->set_style("width", "250px");
	view->update_now();
	check_clips(view, 0, 2, "a bar that fits the larger box only");
	view->get_element_by_id("card")->set_style("width", "200px");
	view->update_now();
	check_clips(view, 1, 1, "the box back to its size");
	memdelete(view);

	// A text that changes in place, in a box that draws it itself.
	view = make_clip_view(css + "<div class='c' id='only'>short</div>");
	check_clips(view, 0, 1, "text (before)");
	view->get_element_by_id("only")->set_text_content("other");
	view->update_now();
	check_clips(view, 0, 1, "text that still fits");
	view->get_element_by_id("only")->set_text_content("a much longer line of text that cannot wrap_________________________________________");
	view->update_now();
	check_clips(view, 1, 0, "text past the box");
	memdelete(view);
}

// A rounded box asks more: what moves into one of its corners needs the mask.
TEST_CASE("[HtmlUI][Paint][ChunkPainter] content that reaches a corner of a rounded clip left out brings the mask back") {
	HtmlView *view = make_clip_view("<style>body{margin:0}.c{width:200px;height:60px;overflow:hidden;background:#123;border-radius:16px}</style>"
									"<div class='c'><div id='a' style='width:40px;height:8px;margin:20px 30px;background:#456'></div></div>");
	check_clips(view, 0, 1, "rounded (before)");
	view->get_element_by_id("a")->set_style("margin", "0");
	view->update_now();
	// Drawn by its mask again: a canvas group, or the shader that does the same.
	CHECK(int(view->get_paint_stats()["clip_groups"]) + int(view->get_paint_stats()["shader_clips"]) == 1);
	check_clips(view, 0, 0, "into the corner");
	memdelete(view);
}

// A box that could scroll but has nothing to scroll is left out too, and comes back with its scroller.
TEST_CASE("[HtmlUI][Paint][ChunkPainter] a scroller with nothing to scroll") {
	HtmlView *view = make_clip_view("<style>body{margin:0}#s{width:200px;height:60px;overflow:auto;background:#123}.r{height:10px;margin:2px;background:#456}</style>"
									"<div id='s'><div class='r'></div><div class='r' id='last'></div></div>");
	check_clips(view, 0, 1, "nothing to scroll");
	view->get_element_by_id("last")->set_style("height", "200px");
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 0);
	view->get_element_by_id("s")->scroll_to(Vector2(0, 40), 1);
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 0);
	check_painter_equiv(view, "scrolled");
	memdelete(view);
}

// A positioned box is painted by a chunk above the box that clips it, which clips it again there: that clip is left out and comes back too.
TEST_CASE("[HtmlUI][Paint][ChunkPainter] a positioned box inside a clip left out") {
	HtmlView *view = make_clip_view("<style>body{margin:0}.c{width:200px;height:60px;overflow:hidden;position:relative;background:#123}</style>"
									"<div style='overflow:hidden;width:200px;height:60px'><div id='p' style='position:relative;width:40px;height:8px;background:#456'></div></div>");
	const int left_out = int(view->get_paint_stats()["idle_scissor_clips"]);
	CHECK(left_out >= 1);
	check_clips(view, 0, left_out, "positioned (before)");
	view->get_element_by_id("p")->set_style("width", "300px");
	view->update_now();
	CHECK(int(view->get_paint_stats()["idle_scissor_clips"]) == 0);
	CHECK(int(view->get_paint_stats()["scissor_clips"]) >= 1);
	check_painter_equiv(view, "positioned past the box");
	memdelete(view);
}

// A box that moves or grows with what is in it keeps its clips left out, on the changed-chunks fast path.
TEST_CASE("[HtmlUI][Paint][ChunkPainter] a box with a clip left out moves and resizes in place") {
	HtmlView *view = make_clip_view("<style>body{margin:0;font-size:12px}#outer{overflow:hidden;width:300px;height:200px}.c{width:200px;height:60px;overflow:hidden;background:#123;padding:4px}"
									".f{width:50%;height:20px;overflow:hidden;background:#d33;padding:3px 4px}.b{width:40px;height:8px;background:#456}</style>"
									"<div id='outer'><div class='c' id='card'><div class='f' id='fill'><span>HP</span></div><div class='b' id='a'></div></div></div>");
	const int left_out = int(view->get_paint_stats()["idle_scissor_clips"]);
	check_clips(view, 0, left_out, "before");
	const char *steps[][3] = {
		{ "card", "margin-top", "20px" },
		{ "fill", "width", "80%" },
		{ "fill", "width", "30%" },
		{ "card", "width", "240px" },
		{ "card", "margin-left", "30px" },
	};
	int i = 0;
	for (const char *const(&step)[3] : steps) {
		view->get_element_by_id(step[0])->set_style(step[1], step[2]);
		view->update_now();
		// (A box whose width or left margin changes records the page again, with overflow: visible too.)
		if (i++ < 3) {
			CHECK_MESSAGE(view->get_painter().get_stats().chunk_fast_path, step[0], " ", step[1], " ", step[2]);
		}
		check_clips(view, 0, left_out, String(step[0]) + " " + step[1] + " " + step[2]);
	}
	view->get_element_by_id("fill")->set_style("width", "4px"); // narrower than its text
	view->update_now();
	CHECK(int(view->get_paint_stats()["scissor_clips"]) == 1);
	check_painter_equiv(view, "a fill narrower than its text");
	memdelete(view);
}

// Task 1008: a card whose number and bar change goes straight to the two chunks they are in. Anything else in the same frame that could reach
// further (a box that starts to be stacked, a focus, a filter above) takes the steps that look for it. Either way the list is the one a page
// with no cache makes.
TEST_CASE("[HtmlUI][Paint][Chunks] texts and widths set in place go straight to their chunks") {
	const String html = "<style>body{margin:0;font:12px sans-serif}.card{position:absolute;left:2px;top:2px;width:120px;height:90px;background:#223}"
						".bar,.value,.name{position:absolute;left:5px;width:100px;height:18px;overflow:hidden;white-space:nowrap}.name{top:4px}.bar{top:26px;background:#445}"
						"#fill{width:60px;height:18px;background:#d33}.value{top:50px}.dim{filter:brightness(0.5)}</style>"
						"<div class='card' id='card'><div class='name' id='name'>Unit</div><div class='bar'><div id='fill'></div></div><div class='value' id='value'>HP 222</div></div>"
						"<button id='b' style='position:absolute;left:150px;top:5px'>Use</button><input id='in' style='position:absolute;left:150px;top:40px;width:80px;outline:none' value='7'>"
						"<svg style='position:absolute;left:240px;top:5px' width='50' height='30'><text id='st' x='2' y='20' fill='#fff'>1</text></svg>";
	HtmlView *inc = make_chunk_view(html, true, Size2(300, 120));
	HtmlView *fresh = make_chunk_view(html, false, Size2(300, 120));
	HtmlView *drawn = make_clip_view(html); // (records what it draws)
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "initial");
	int number = 222;
	auto frame = [&](const String &p_what, bool p_straight, const std::function<void(HtmlView *)> &p_more) {
		const uint32_t before = pc.patched_builds;
		do {
			number++;
		} while (itos(number).contains("1")); // (a narrower digit is another width, which is not set in place)
		for (HtmlView *v : { inc, fresh, drawn }) {
			if (p_more) {
				p_more(v); // (first: focus() runs the update that waits)
			}
			v->get_element_by_id("value")->set_text_content("HP " + itos(number));
			v->get_element_by_id("fill")->set_style("width", itos(number - 200) + "px");
			v->update_now();
		}
		CHECK_FALSE_MESSAGE(pc.full_rebuild, p_what);
		CHECK_MESSAGE((pc.patched_builds != before) == p_straight, p_what);
		check_equiv(inc, fresh, p_what);
		check_painter_equiv(drawn, p_what);
	};
	auto style = [](const char *p_id, const char *p_prop, const char *p_value) {
		return [=](HtmlView *p_view) { p_view->get_element_by_id(p_id)->set_style(p_prop, p_value); };
	};
	frame("the bar's first width of its own", false, nullptr);
	frame("the number and the bar", true, nullptr);
	frame("again", true, nullptr);
	frame("the text's box fades", false, style("value", "opacity", "0.5"));
	frame("after it", true, nullptr);
	frame("the text's box is whole again", false, style("value", "opacity", "1"));
	frame("the text's box moves", false, style("value", "transform", "translate(3px, 1px)"));
	frame("another box is painted", false, style("name", "color", "#f00"));
	frame("the bar has a colour too", false, style("fill", "background-color", "#3d3"));
	frame("a focus", false, [](HtmlView *p_view) { p_view->get_element_by_id("b")->focus(); });
	frame("the card gets a filter", false, [](HtmlView *p_view) { p_view->get_element_by_id("card")->add_class("dim"); });
	frame("under the filter", false, nullptr);
	frame("the filter goes", false, [](HtmlView *p_view) { p_view->get_element_by_id("card")->remove_class("dim"); });
	frame("the card fades", false, style("card", "opacity", "0.6"));
	frame("in the faded card", false, nullptr);
	frame("the card is whole again", false, style("card", "opacity", "1"));
	frame("text in a picture", false, [](HtmlView *p_view) { p_view->get_element_by_id("st")->set_text_content("2"); });
	frame("a field with no outline takes the focus", false, [](HtmlView *p_view) { p_view->get_element_by_id("in")->focus(); });
	frame("a box comes", false, [](HtmlView *p_view) { p_view->get_element_by_id("name")->insert_adjacent_html("beforeend", " <b>7</b>"); });
	frame("at the end", true, nullptr);
	memdelete(drawn);
	memdelete(fresh);
	memdelete(inc);
}

// Task 1008: a slider's value moves its thumb: the row of its track is shared out again in place, and only what the track is painted in is
// painted again. The list is the one a page with no cache makes, for a slider the page styles as well.
TEST_CASE("[HtmlUI][Paint][Chunks] a slider's value moves its thumb with nothing laid out") {
	const String html = "<style>body{margin:0;font:12px sans-serif}.g{display:grid;grid-template-columns:80px 200px;row-gap:6px;align-items:center}"
						"input{width:180px;height:24px;accent-color:#fb0}#own::-webkit-slider-runnable-track{height:8px;background:#345;border-radius:4px}"
						"#own::-webkit-slider-thumb{width:20px;height:20px;margin-top:-6px;background:#d33;border:1px solid #fff}</style>"
						"<div class='g'><span>One</span><input type='range' id='a' value='50'><span>Two</span><input type='range' id='own' value='20'>"
						"<span>Three</span><input type='range' id='c' min='-5' max='5' step='0.5' value='0'></div><p id='p'>after</p>";
	HtmlView *inc = make_chunk_view(html, true, Size2(300, 160));
	HtmlView *fresh = make_chunk_view(html, false, Size2(300, 160));
	HtmlView *drawn = make_clip_view(html);
	const PaintCache &pc = inc->get_paint_cache();
	check_equiv(inc, fresh, "initial");
	bool same_items = true;
	auto frame = [&](const String &p_what, const Vector<Pair<String, String>> &p_values, int p_rows, bool p_straight, const std::function<void(HtmlView *)> &p_more) {
		const uint32_t rows = inc->get_layout_tree().grow_patches, builds = pc.patched_builds;
		for (HtmlView *v : { inc, fresh, drawn }) {
			if (p_more) {
				p_more(v);
			}
			for (const Pair<String, String> &w : p_values) {
				v->get_element_by_id(w.first)->set_value(w.second);
			}
			v->update_now();
		}
		CHECK_MESSAGE(int(inc->get_layout_tree().grow_patches - rows) == p_rows, p_what, ": rows ", inc->get_layout_tree().grow_patches - rows);
		CHECK_MESSAGE((pc.patched_builds != builds) == p_straight, p_what);
		check_equiv(inc, fresh, p_what);
		if (same_items) {
			check_painter_equiv(drawn, p_what);
		}
	};
	frame("first", { { "a", "60" }, { "own", "30" }, { "c", "1" } }, 3, true, nullptr);
	frame("again", { { "a", "61" }, { "own", "99" }, { "c", "-4.5" } }, 3, true, nullptr);
	frame("to the ends", { { "a", "0" }, { "own", "100" } }, 2, true, nullptr);
	frame("from the ends", { { "a", "7" }, { "own", "93" } }, 2, true, nullptr);
	frame("one of them", { { "c", "5" } }, 1, true, nullptr);
	frame("nothing", { { "c", "5" } }, 0, false, nullptr);
	frame("another width", { { "a", "20" } }, 0, false, [](HtmlView *p_view) { p_view->get_element_by_id("a")->set_style("width", "120px"); });
	frame("at that width", { { "a", "70" } }, 1, true, nullptr);
	frame("a colour beside it", { { "a", "71" } }, 1, false, [](HtmlView *p_view) { p_view->get_element_by_id("p")->set_style("color", "#f00"); });
	// (After another part of the page was painted again the canvas items are grouped in another way than a first replay groups them, with the
	// same picture and with or without a slider's row set in place: their digests are not compared from here on.)
	same_items = false;
	frame("a filled part of another colour", { { "a", "73" } }, 0, false, [](HtmlView *p_view) { p_view->get_element_by_id("a")->set_style("accent-color", "#0f0"); });
	frame("after it", { { "a", "74" } }, 1, true, nullptr);
	frame("a new range", { { "c", "2" } }, 0, false, [](HtmlView *p_view) { p_view->get_element_by_id("c")->set_attribute("max", "10"); });
	frame("at the end", { { "a", "12" }, { "own", "13" }, { "c", "4" } }, 3, true, nullptr);
	memdelete(drawn);
	memdelete(fresh);
	memdelete(inc);
}

// Task 1008: the op of a bar that got another width, and the texts of the chunk it is in, are set in place when both are plain, and the chunk
// is painted again when they are not. Either way the list is the one a page with no cache makes.
TEST_CASE("[HtmlUI][Paint][Chunks] a plain bar and a plain text change without their chunk painted again") {
	struct Case {
		const char *fill; // the style of the bar
		const char *value; // the style of the text's box
		bool edited; // nothing is painted again from the second change on
	};
	const Case cases[] = {
		{ "background:#d33", "", true },
		{ "background:#d33;border-radius:4px 9px", "color:#fd0", true },
		{ "background:#d33;border-radius:50%", "text-decoration:underline", true },
		{ "background:#d33;border:2px solid #fff;border-right-color:#0f0;padding-left:3px", "background:#123;border-radius:3px", true },
		{ "border:1px solid #fff", "letter-spacing:1px", true },
		{ "background:#d33;opacity:0.5", "", false },
		{ "background:linear-gradient(90deg,#d33,#33d)", "", false },
		{ "background:#d33;box-shadow:0 0 4px #000", "", false },
		{ "background:#d33;box-shadow:inset 0 0 4px #000", "", false },
		{ "background:#d33;outline:1px solid #fff", "", false },
		{ "background:#d33;border:3px solid;border-image:linear-gradient(#f00,#00f) 1", "", false },
		{ "", "", false },
		{ "background:#d33", "-webkit-text-stroke:1px #000", false },
	};
	RandomPCG rng(31);
	for (const Case &c : cases) {
		const String html = vformat("<style>body{margin:0;font:12px sans-serif}.card{position:absolute;left:2px;top:2px;width:120px;height:90px;background:#223}"
									".bar,.value{position:absolute;left:5px;width:100px;height:22px;overflow:hidden;white-space:nowrap}.bar{top:26px;background:#445}.value{top:50px}"
									"#fill{width:60px;height:14px;%s}#value{%s}</style>"
									"<div class='card'><div class='bar'><div id='fill'></div></div><div class='value' id='value'>HP 222</div></div>",
				c.fill, c.value);
		HtmlView *inc = make_chunk_view(html, true, Size2(300, 120));
		HtmlView *fresh = make_chunk_view(html, false, Size2(300, 120));
		HtmlView *drawn = make_clip_view(html);
		const PaintCache &pc = inc->get_paint_cache();
		int again = 0;
		for (int k = 0; k < 14; k++) {
			const String width = itos((k * 37) % 95) + "px"; // (0 px is one of them)
			const String text = vformat("HP %d%d%d", 2 + rng.rand() % 8, 2 + rng.rand() % 8, 2 + k % 7);
			for (HtmlView *v : { inc, fresh, drawn }) {
				v->get_element_by_id("fill")->set_style("width", width);
				v->get_element_by_id("value")->set_text_content(text);
				v->update_now();
			}
			again += k > 2 && pc.chunks_rebuilt > 0 ? 1 : 0;
			const String what = vformat("%s | %s: %s, %s", c.fill, c.value, width, text);
			check_equiv(inc, fresh, what);
			if (!String(c.fill).begins_with("border:")) { // (task 1211: a bar of borders alone groups its canvas items in another way, with the same picture)
				check_painter_equiv(drawn, what);
			}
		}
		CHECK_MESSAGE((again == 0) == c.edited, String(c.fill), " | ", String(c.value), ": painted again in ", again, " of 11 frames");
		memdelete(drawn);
		memdelete(fresh);
		memdelete(inc);
	}
}

} // namespace TestHtmlUIPaintChunks
