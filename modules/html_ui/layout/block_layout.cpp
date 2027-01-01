/**************************************************************************/
/*  block_layout.cpp                                                      */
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

#include "layout_internal.h"
#include "layout_work_stats.h"
#include "native_check.h"

#include "servers/text/text_server.h"

// Block formatting context: CSS 2 sections 10.3.3 (block width), 10.6.3 (block height), 8.3.1 (margin collapsing),
// and replaced elements (10.3.2 / 10.6.2) plus aspect-ratio (CSS Sizing 4).
//
// Floats (CSS 2 section 9.5) live in a FloatContext per block formatting context, in the frame of its root box; a block
// is laid out in its own frame and moved afterwards, so a child's frame offset is guessed beforehand and the subtree laid
// out again when the guess missed (only where floats are involved: Box::contains_float, FloatContext::floats).

namespace HtmlUI {

namespace {

bool min_height_is_zero(const ComputedStyle &p_s) {
	if (p_s.min_height.kind != Length::FIXED) {
		return true; // auto
	}
	return p_s.min_height.px == 0.0f && !p_s.min_height.has_percent();
}

} // namespace

float FlowCtx::child_x_for(BoxId p_child, float p_content_left, float p_content_width) {
	Box &cb = b(p_child);
	const ComputedStyle &s = *cb.style;
	bool ml_auto = s.margin[3].kind == Length::AUTO;
	bool mr_auto = s.margin[1].kind == Length::AUTO;
	bool rtl = cb.parent != INVALID_BOX && b(cb.parent).style && b(cb.parent).style->direction == DIRECTION_RTL;
	float ml = ml_auto ? 0.0f : cb.margin.left;
	float mr = mr_auto ? 0.0f : cb.margin.right;
	float free_space = p_content_width - cb.border_rect.size.x - ml - mr;
	if (!ml_auto && !mr_auto && free_space > 0.0f && cb.parent != INVALID_BOX && b(cb.parent).style) {
		// The legacy -webkit-center, -webkit-right and -webkit-left of the parent act on a block child with no auto margin
		// (a table or a fixed-width block inside `<div align=center>` or `<center>`), as Chrome does.
		switch (b(cb.parent).style->text_align) {
			case TEXT_ALIGN_WEBKIT_CENTER:
				ml_auto = mr_auto = true;
				break;
			case TEXT_ALIGN_WEBKIT_RIGHT:
				ml_auto = true;
				break;
			default:
				break;
		}
	}
	if (ml_auto && mr_auto) {
		if (free_space >= 0.0f) {
			ml = floor_lu(free_space / 2.0f);
			mr = free_space - ml;
		} else if (rtl) {
			ml = free_space;
		} else {
			mr = free_space;
		}
	} else if (ml_auto) {
		ml = MAX(0.0f, free_space);
	} else if (mr_auto) {
		mr = MAX(0.0f, free_space);
	} else if (rtl) {
		// Over-constrained: in right-to-left text the left margin is the one that absorbs the difference.
		ml = free_space + ml;
	}
	cb.margin.left = ml;
	cb.margin.right = mr;
	return p_content_left + ml;
}

// A <fieldset>'s rendered legend (HTML 15.3.15): its first in-flow child when that is a <legend> block. It sits in the top
// border instead of in the flow.
static BoxId rendered_legend(FlowCtx &p_ctx, BoxId p_fieldset) {
	const Box &fs = p_ctx.b(p_fieldset);
	if (fs.node == INVALID_NODE || fs.pseudo != PSEUDO_ELEMENT_NONE || !p_ctx.dom.is_alive(fs.node) || fs.type != BOX_BLOCK_CONTAINER || p_ctx.dom.get(fs.node).tag != SNAME("fieldset")) {
		return INVALID_BOX;
	}
	for (BoxId c = fs.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		const Box &cb = p_ctx.b(c);
		if (p_ctx.is_outside_marker(c)) {
			continue;
		}
		if (cb.node != INVALID_NODE && cb.pseudo == PSEUDO_ELEMENT_NONE && p_ctx.dom.is_alive(cb.node) && p_ctx.dom.get(cb.node).tag == SNAME("legend") && cb.type == BOX_BLOCK_CONTAINER && !p_ctx.is_out_of_flow(c)) {
			return c;
		}
		return INVALID_BOX;
	}
	return INVALID_BOX;
}

float FlowCtx::layout_block_children(BoxId p_box, float p_content_left, float p_content_top, float p_content_width, float p_cb_height, bool p_top_adjoin, bool p_bottom_adjoin, BlockMargins &r_margins, bool &r_empty) {
	float y = p_content_top;
	MarginStrut pending;
	MarginStrut top_strut;
	bool at_start = true;
	bool any_placed = false;
	float first_bl = NAN;
	float last_bl = NAN;
	BoxId marker = INVALID_BOX;
	const BoxId legend = rendered_legend(*this, p_box);

	for (BoxId c = b(p_box).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
		if (is_outside_marker(c)) {
			marker = c;
			continue;
		}
		if (c == legend) {
			continue;
		}
		if (is_out_of_flow(c)) {
			// Static position: where the box would have been in the flow (its margin edge, in this box's frame).
			float sy = y + ((at_start && p_top_adjoin) ? 0.0f : pending.value());
			b(c).border_rect = Rect2(p_content_left, sy, 0, 0);
			continue;
		}
		FloatContext *fc = eng.float_ctx;
		const Vector2 flo = eng.float_origin;
		if (fc && is_float(c)) {
			// A float is out of the flow: it goes where the next line (or block) would start, beside the earlier floats.
			float sy = y + ((at_start && p_top_adjoin) ? 0.0f : pending.value());
			place_float(c, p_content_left, p_content_left + p_content_width, sy, p_content_width, p_cb_height);
			continue;
		}
		AvailableSpace sp;
		sp.width = p_content_width;
		sp.height = p_cb_height;
		BlockMargins m;
		const bool avoids_floats = fc && b(c).establishes_bfc && !b(c).inline_level && b(c).type != BOX_REPLACED && b(c).style->float_side == 0;
		float x_guess = p_content_left;
		float y_guess = y;
		size_t float_mark = 0;
		float float_last_top = 0.0f;
		// Where floats go depends on where the frame is: look ahead only if some exist or this subtree has one.
		const bool track = fc && (!fc->floats.is_empty() || b(c).contains_float);
		if (track) {
			resolve_edges(c, p_content_width);
			MarginStrut gs;
			gs.add(b(c).margin.top);
			BoxId cur = c;
			for (int depth = 0; depth < 64; depth++) {
				const Box &cb = b(cur);
				if (cb.type != BOX_BLOCK_CONTAINER || cb.establishes_bfc || cb.has_inline_children || cb.border.top != 0.0f || cb.padding.top != 0.0f) {
					break;
				}
				BoxId first = INVALID_BOX;
				for (BoxId k = cb.first_child; k != INVALID_BOX; k = b(k).next_sibling) {
					if (!is_out_of_flow(k) && !is_float(k)) {
						first = k;
						break;
					}
				}
				if (first == INVALID_BOX || b(first).inline_level || (b(first).style->clear != 0 && !fc->floats.is_empty())) {
					break; // (a cleared box's margin does not collapse into its parent's)
				}
				resolve_edges(first, p_content_width);
				gs.add(b(first).margin.top);
				cur = first;
			}
			if (at_start && p_top_adjoin) {
				y_guess = y;
			} else {
				MarginStrut ps = pending;
				ps.merge(gs);
				y_guess = y + ps.value();
			}
			x_guess = p_content_left + (b(c).style->margin[3].kind == Length::AUTO ? 0.0f : b(c).margin.left);
			if (b(c).style->clear != 0) {
				float cbm = fc->clear_bottom(b(c).style->clear);
				if (cbm > -1e29f) {
					y_guess = MAX(y_guess, cbm - flo.y);
				}
			}
			float_mark = fc->floats.size();
			float_last_top = fc->last_top;
			if (!avoids_floats) {
				eng.float_origin = flo + Vector2(x_guess, y_guess);
			}
		}
		if (b(c).type == BOX_BLOCK_CONTAINER) {
			m = layout_block(c, sp, p_content_width, p_cb_height);
			if (establishes_positioned_cb(c) && !eng.block_hit) {
				layout_positioned(c);
			}
		} else {
			b(c).border_rect.position = Vector2();
			eng.layout_box(c, sp, p_content_width, p_cb_height, true);
			resolve_edges(c, p_content_width);
			m.top.add(b(c).margin.top);
			m.bottom.add(b(c).margin.bottom);
		}
		eng.float_origin = flo;
		float x = child_x_for(c, p_content_left, p_content_width);
		// Clearance (CSS 2 section 9.5.2) is decided before the box may collapse through: when it is needed the box is
		// placed below the floats and its margins no longer collapse through it (8.3.1), even when it is empty.
		bool clearance_needed = false;
		float clear_pos = 0.0f;
		MarginStrut clear_strut;
		if (m.through && fc && b(c).style->clear != 0) {
			const float cbm = fc->clear_bottom(b(c).style->clear);
			if (cbm > -1e29f) {
				MarginStrut hs = (at_start && p_top_adjoin) ? top_strut : pending;
				hs.merge(m.top);
				clearance_needed = cbm > flo.y + y + hs.value() + 0.001f;
				clear_pos = cbm - flo.y;
				clear_strut = pending;
				clear_strut.merge(m.top);
			}
		}
		if (clearance_needed) {
			// The border edge goes down to the floats; the margin edge above it stays where the box's own top margin puts
			// it (Blink, and what Chrome shows), so the margins still collapse together there and can only push what
			// follows further down: `y` is that margin edge, the box's own and the pending margins wait in the strut.
			eng.move_box(c, Vector2(x, clear_pos));
			y = clear_pos - clear_strut.value();
			pending = clear_strut;
			pending.merge(m.bottom);
			at_start = false;
			any_placed = true;
			continue;
		}
		if (m.through && !clearance_needed) {
			// The empty box sits where its top margin (collapsed with what is pending) puts it; its bottom margin then
			// joins the strut for what follows (Blink places it before merging the bottom).
			float pos_y = 0.0f;
			if (at_start && p_top_adjoin) {
				top_strut.merge(m.top);
				pos_y = y;
				top_strut.merge(m.bottom);
			} else {
				pending.merge(m.top);
				pos_y = y + pending.value();
				pending.merge(m.bottom);
			}
			eng.move_box(c, Vector2(x, pos_y));
			continue;
		}
		float pos_y = 0.0f;
		bool cleared = false;
		if (fc && b(c).style->clear != 0) {
			// Clearance (CSS 2 section 9.5.2): when the box would otherwise start above the floats it clears, its border
			// edge goes down to their bottom edge and its top margin does not collapse with anything.
			const float cbm = fc->clear_bottom(b(c).style->clear);
			if (cbm > -1e29f) {
				MarginStrut hs = (at_start && p_top_adjoin) ? top_strut : pending;
				hs.merge(m.top);
				const float hyp = flo.y + y + hs.value();
				if (cbm > hyp + 0.001f) {
					cleared = true;
					pos_y = cbm - flo.y;
				}
			}
		}
		if (cleared) {
			// pos_y is set.
		} else if (at_start && p_top_adjoin) {
			top_strut.merge(m.top);
			pos_y = y;
		} else {
			MarginStrut ps = pending;
			ps.merge(m.top);
			pos_y = y + ps.value();
		}
		if (fc) {
			if (avoids_floats && !fc->floats.is_empty()) {
				// A box that establishes a block formatting context does not overlap the floats beside it (section 9.5):
				// it narrows to the space between them, or moves down until it fits.
				const bool width_auto = b(c).style->width.kind == Length::AUTO;
				// Auto margins were resolved against the whole containing block; beside floats they share the band that is left.
				const bool ml_auto = b(c).style->margin[3].kind == Length::AUTO, mr_auto = b(c).style->margin[1].kind == Length::AUTO;
				const float ml = ml_auto ? 0.0f : b(c).margin.left, mr = mr_auto ? 0.0f : b(c).margin.right;
				for (int guard = 0; guard < 64; guard++) {
					float l = flo.x + p_content_left, r = flo.x + p_content_left + p_content_width;
					const float cl = l, cr = r;
					fc->bounds(flo.y + pos_y, flo.y + pos_y + b(c).border_rect.size.y, l, r);
					if (l == cl && r == cr) {
						break;
					}
					const float room = r - l - ml - mr;
					const bool fits = width_auto ? eng.min_content_width(c) <= room : b(c).border_rect.size.x <= room;
					if (!fits) {
						float nb = fc->next_bottom(flo.y + pos_y, flo.y + pos_y + b(c).border_rect.size.y);
						if (nb == INFINITY) {
							break;
						}
						pos_y = nb - flo.y;
						continue;
					}
					if (width_auto) {
						AvailableSpace nsp;
						nsp.width = room + ml + mr;
						nsp.height = p_cb_height;
						b(c).border_rect.position = Vector2();
						eng.layout_box(c, nsp, room + ml + mr, p_cb_height);
						resolve_edges(c, p_content_width);
						if (establishes_positioned_cb(c)) {
							layout_positioned(c);
						}
					}
					x = (ml_auto || mr_auto) ? child_x_for(c, l - flo.x, r - l) : l - flo.x + b(c).margin.left;
					break;
				}
			}
			if (track && !avoids_floats && (x != x_guess || pos_y != y_guess) && !fc->floats.is_empty()) {
				// The frame the subtree was laid out in (and so where its floats went) was a guess that missed: redo it.
				fc->floats.resize(float_mark);
				fc->last_top = float_last_top;
				eng.float_origin = flo + Vector2(x, pos_y);
				if (b(c).type == BOX_BLOCK_CONTAINER) {
					m = layout_block(c, sp, p_content_width, p_cb_height);
					if (establishes_positioned_cb(c) && !eng.block_hit) {
						layout_positioned(c);
					}
				} else {
					b(c).border_rect.position = Vector2();
					eng.layout_box(c, sp, p_content_width, p_cb_height, true);
				}
				eng.float_origin = flo;
			}
		}
		eng.move_box(c, Vector2(x, pos_y));
		y = pos_y + b(c).border_rect.size.y;
		pending = MarginStrut();
		pending.merge(m.bottom);
		at_start = false;
		any_placed = true;
		if (Math::is_nan(first_bl) && !Math::is_nan(b(c).first_baseline)) {
			first_bl = b(c).first_baseline;
		}
		if (!Math::is_nan(b(c).last_baseline)) {
			last_bl = b(c).last_baseline;
		}
	}

	r_margins.top = top_strut;
	float content_h = 0.0f;
	if (p_bottom_adjoin) {
		r_margins.bottom = pending;
		content_h = y - p_content_top;
	} else {
		content_h = MAX(0.0f, y - p_content_top + pending.value());
	}
	r_empty = !any_placed;
	Box &bx = b(p_box);
	bx.first_baseline = first_bl;
	bx.last_baseline = last_bl;
	if (marker != INVALID_BOX) {
		// The marker is placed by the caller once the box's own position is final (needs border_rect).
	}
	return content_h;
}

void FlowCtx::place_outside_marker(BoxId p_marker, BoxId p_item) {
	AvailableSpace sp;
	sp.width_kind = AvailableSpace::MAX_CONTENT;
	sp.width = 100000.0f;
	b(p_marker).border_rect.position = Vector2();
	eng.layout_box(p_marker, sp, 100000.0f, -1.0f);
	Box &mk = b(p_marker);
	Box &item = b(p_item);
	float w = mk.border_rect.size.x;
	float content_left = item.border_rect.position.x + item.border.left + item.padding.left;
	float content_top = item.border_rect.position.y + item.border.top + item.padding.top;
	bool rtl = item.style->direction == DIRECTION_RTL;
	float x = 0.0f;
	if (rtl) {
		float content_right = item.border_rect.position.x + item.border_rect.size.x - item.border.right - item.padding.right;
		x = content_right;
	} else {
		x = content_left - w;
	}
	float marker_baseline = Math::is_nan(mk.first_baseline) ? 0.0f : mk.first_baseline - mk.border_rect.position.y;
	float target_baseline = Math::is_nan(item.first_baseline) ? content_top + marker_baseline : item.first_baseline;
	eng.move_box(p_marker, Vector2(x, target_baseline - marker_baseline));
}

Vector2 FlowCtx::layout_float(BoxId p_float, float p_cb_width, float p_cb_height) {
	b(p_float).border_rect = Rect2();
	AvailableSpace sp;
	sp.width = p_cb_width;
	sp.height = p_cb_height;
	eng.layout_box(p_float, sp, p_cb_width, p_cb_height);
	if (b(p_float).type != BOX_BLOCK_CONTAINER) {
		resolve_edges(p_float, p_cb_width);
	}
	const Box &fb = b(p_float);
	return Vector2(fb.border_rect.size.x + fb.margin.left + fb.margin.right, fb.border_rect.size.y + fb.margin.top + fb.margin.bottom);
}

void FlowCtx::place_laid_out_float(BoxId p_float, const Vector2 &p_outer, float p_cb_left, float p_cb_right, float p_y_min) {
	FloatContext *fc = eng.float_ctx;
	const Vector2 o = eng.float_origin;
	Box &fb = b(p_float);
	const bool left = fb.style->float_side == 1;
	float y_min = p_y_min + o.y;
	if (fb.style->clear != 0) {
		const float cbm = fc->clear_bottom(fb.style->clear);
		if (cbm > -1e29f) {
			y_min = MAX(y_min, cbm);
		}
	}
	const Vector2 pos = fc->place(left, p_outer, p_cb_left + o.x, p_cb_right + o.x, y_min);
	fc->add(left, Rect2(pos, p_outer));
	eng.move_box(p_float, pos - o + Vector2(fb.margin.left, fb.margin.top) - fb.border_rect.position);
}

BlockMargins FlowCtx::layout_block(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	if (tree.has_flows && b(p_box).frame != b(p_box).view_frame) {
		// A block of another flow: an independent formatting context in its own frame, whose margins do not collapse with anything.
		eng.layout_cross(p_box, p_space, p_cb_width, p_cb_height, true);
		BlockMargins m;
		m.top.add(b(p_box).margin.top);
		m.bottom.add(b(p_box).margin.bottom);
		eng.block_hit = false;
		return m;
	}
	if (b(p_box).ruby == 1) {
		if (eng.cache_enabled) {
			tree.damage.mark_subtree(p_box);
		}
		return layout_ruby_column(p_box, p_space, p_cb_width, p_cb_height);
	}
	{
		const CacheResult cached = cache_lookup(p_box, p_space, p_cb_width, p_cb_height);
		if (cached != CACHE_MISS) {
			// An unchanged subtree (incremental layout): its geometry stays, the caller moves it from where it is.
			BlockMargins kept;
			cache_apply(p_box, cached, &kept);
			eng.block_hit = true;
			if (b(p_box).style && b(p_box).style->display == DISPLAY_TABLE_CELL) {
				layout_work().table_cells_kept++;
			}
			return kept;
		}
	}
	tree.blocks_laid_out++;
	if (b(p_box).style && b(p_box).style->display == DISPLAY_TABLE_CELL) {
		layout_work().table_cells_laid_out++;
		if (b(p_box).has_rare()) { // (what the table moved in the content last time is not in the content laid out now)
			b(p_box).rare_mut().cell_dy = 0.0f;
		}
	}
	{
		Box &bx = b(p_box);
		bx.lazy_origin = false;
		bx.border_rect = Rect2();
		bx.first_baseline = NAN;
		bx.last_baseline = NAN;
		bx.block_fragments.clear();
		bx.column_rules.clear();
	}
	const bool was_skipped = b(p_box).contents_skipped;
	const bool had_inline = b(p_box).has_inline_children;
	ContentSkipScope skip(*this, p_box); // content-visibility: no children while the contents are skipped
	if (eng.cache_enabled) {
		const Box &dbx = b(p_box);
		if (dbx.contents_skipped != was_skipped || (!dbx.contents_skipped && (had_inline || is_table_box(p_box) || (dbx.style && dbx.style->is_multicol())))) {
			tree.damage.mark_subtree(p_box);
		} else {
			tree.damage.mark_self(p_box);
		}
	}
	const ComputedStyle &s = st(p_box);
	if (s.contains_layout()) {
		// What an incremental layout needs to lay the box out again on its own (it stops at a box nothing inside can reach out of): the
		// parent's block flow does not go through layout_box(), which is where the others keep their inputs.
		Box &lb = b(p_box);
		lb.last_space = p_space;
		lb.last_cb_width = p_cb_width;
		lb.last_cb_height = p_cb_height;
		lb.last_forced_width = lb.forced_width;
		lb.last_forced_height = lb.forced_height;
		lb.has_last_input = true;
	}
	resolve_edges(p_box, p_cb_width);
	Box &bx = b(p_box);

	const float bp_w = bx.border.left + bx.border.right + bx.padding.left + bx.padding.right;
	float bp_h = bx.border.top + bx.border.bottom + bx.padding.top + bx.padding.bottom;
	// A specified content-box width or height includes the room scrollbars take (clientWidth is less than width), so the scrollbars
	// are not part of what is added to it to get the border box.
	const float bar_w = bx.scrollbar.left + bx.scrollbar.right;
	const float bar_h = bx.scrollbar.top + bx.scrollbar.bottom;
	const float mar_w = bx.margin.left + bx.margin.right;
	const bool border_box_sizing = s.box_sizing == BOX_SIZING_BORDER_BOX;

	// Whether the floats of the formatting context this box is in (not one of its own) were beside it: its layout holds that.
	const bool outer_floats = !bx.establishes_bfc && eng.float_ctx && !eng.float_ctx->floats.is_empty();

	// A box that establishes a block formatting context has the floats of its own: the ones inside it, which it also
	// contains (CSS 2 section 10.6.7).
	struct FloatScope {
		LayoutEngine &eng;
		FloatContext ctx;
		FloatContext *saved_ctx;
		Vector2 saved_origin;
		bool own;
		FloatScope(LayoutEngine &p_eng, bool p_own) :
				eng(p_eng), saved_ctx(p_eng.float_ctx), saved_origin(p_eng.float_origin), own(p_own) {
			if (own) {
				eng.float_ctx = &ctx;
				eng.float_origin = Vector2();
			}
		}
		~FloatScope() {
			if (own) {
				eng.float_ctx = saved_ctx;
				eng.float_origin = saved_origin;
			}
		}
	} float_scope(eng, bx.establishes_bfc);

	// ---- Width (CSS 2 section 10.3.3; shrink-to-fit per 10.3.5 for atomic inline-level boxes and floats).
	const float forced_w = p_space.forced_width >= 0.0f ? p_space.forced_width : bx.forced_width;
	const float forced_h = p_space.forced_height >= 0.0f ? p_space.forced_height : bx.forced_height;
	float border_w = 0.0f;
	if (forced_w >= 0.0f) {
		border_w = forced_w;
	} else {
		const Length &w = s.width;
		bool definite = w.kind == Length::FIXED && !(w.has_percent() && p_cb_width < 0.0f);
		if (definite) {
			// Blink turns the resolved length into a LayoutUnit by truncating (97.3% of 400 is 389.1875, not 389.2): where the box ends
			// then rounds to a device pixel the way Blink's does.
			float v = floor_lu(w.resolve(p_cb_width));
			border_w = border_box_sizing ? MAX(v, bp_w) : MAX(v, bar_w) + bp_w - bar_w;
		} else if (w.kind == Length::MIN_CONTENT) {
			border_w = intrinsic_border_width(p_box, INTRINSIC_MIN);
		} else if (w.kind == Length::MAX_CONTENT) {
			border_w = intrinsic_border_width(p_box, INTRINSIC_MAX);
		} else if (w.kind == Length::FIT_CONTENT) {
			float avail = MAX(0.0f, p_space.width - mar_w);
			const float max_content = intrinsic_border_width(p_box, INTRINSIC_MAX); // (one after the other: a measurement can lay the box out)
			const float min_content = intrinsic_border_width(p_box, INTRINSIC_MIN);
			border_w = MIN(max_content, MAX(min_content, avail));
		} else {
			if (p_space.width_kind == AvailableSpace::MIN_CONTENT) {
				border_w = intrinsic_border_width(p_box, INTRINSIC_MIN);
			} else if (p_space.width_kind == AvailableSpace::MAX_CONTENT || p_space.width < 0.0f) {
				border_w = intrinsic_border_width(p_box, INTRINSIC_MAX);
			} else if (bx.inline_level || s.float_side != 0 || is_table_box(p_box) || bx.orthogonal) {
				float avail = MAX(0.0f, p_space.width - mar_w);
				const float max_content = intrinsic_border_width(p_box, INTRINSIC_MAX); // (one after the other: a measurement can lay the box out)
				const float min_content = intrinsic_border_width(p_box, INTRINSIC_MIN);
				border_w = MIN(max_content, MAX(min_content, avail));
			} else {
				border_w = MAX(p_space.width - mar_w, bp_w); // Fill the containing block.
			}
			// aspect-ratio: an auto width follows a definite height, block-level boxes included (Chrome does not stretch them).
			float ratio = used_aspect_ratio(p_box);
			if (ratio > 0.0f && s.height.kind == Length::FIXED && !(s.height.has_percent() && p_cb_height < 0.0f)) {
				float hv = s.height.resolve(p_cb_height);
				float ch = border_box_sizing ? MAX(0.0f, hv - bp_h) : hv;
				border_w = ch * ratio + bp_w - bar_w;
			}
		}
		if (w.kind != Length::FIXED && w.calc.is_valid()) {
			// calc-size() on a keyword: the sum over the size that keyword gave.
			border_w = floor_lu(LayoutEngine::apply_calc_size(w, border_w, bp_w, border_box_sizing, p_cb_width));
		}
		border_w = eng.clamp_width(p_box, border_w, p_cb_width);
		if (is_table_box(p_box)) {
			border_w = MAX(border_w, intrinsic_border_width(p_box, INTRINSIC_MIN)); // a table is never narrower than its columns
		}
	}
	border_w = snap_lu(border_w);
	bx.border_rect.size.x = border_w;
	const float content_w = MAX(0.0f, border_w - bp_w);

	// ---- A fieldset's rendered legend: shrink-to-fit, in the top border; the content starts below it.
	{
		BoxId lg = rendered_legend(*this, p_box);
		if (lg != INVALID_BOX) {
			resolve_edges(lg, content_w);
			float lw = b(lg).margin.left + b(lg).margin.right;
			float fit = MIN(eng.max_content_width(lg), MAX(eng.min_content_width(lg), MAX(0.0f, content_w - lw)));
			AvailableSpace sp;
			sp.width = content_w;
			sp.forced_width = snap_lu(fit);
			b(lg).border_rect = Rect2();
			eng.layout_box(lg, sp, content_w, -1.0f);
			Box &lb = b(lg);
			float lh = lb.border_rect.size.y + lb.margin.top + lb.margin.bottom;
			eng.move_box(lg, Vector2(bx.border.left + bx.padding.left + lb.margin.left, lb.margin.top));
			float extra = MAX(0.0f, lh - bx.border.top);
			bx.padding.top += extra;
			bp_h += extra;
		}
	}

	// ---- Specified height.
	float spec_h = -1.0f; // border box, -1 = auto
	if (forced_h >= 0.0f) {
		spec_h = forced_h;
	} else if (s.height.kind == Length::FIXED && !(s.height.has_percent() && p_cb_height < 0.0f)) {
		float v = s.height.resolve(p_cb_height);
		// In quirks mode the height of a table cell is its border box's, whatever box-sizing says (Blink).
		const bool cell_height_quirk = s.display == DISPLAY_TABLE_CELL && dom.is_quirks_mode();
		spec_h = border_box_sizing || cell_height_quirk ? MAX(v, bp_h) : MAX(v, bar_h) + bp_h - bar_h;
		spec_h = eng.clamp_height(p_box, spec_h, p_cb_height);
	}
	// A table's height is a minimum: the rows grow to it (CSS 2 section 17.5.3).
	const bool table_box = is_table_box(p_box);
	const float table_min_h = table_box ? spec_h : -1.0f;
	if (table_box) {
		spec_h = -1.0f;
	}
	const bool height_auto = spec_h < 0.0f;
	// In quirks mode the root element and the body fill the viewport: each is at least as tall as what is left of it under its
	// margins, and the body's under the root's too. That height is also what percentage heights below them resolve against.
	float quirk_fill = -1.0f;
	if (height_auto && dom.is_quirks_mode() && bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && s.position == POSITION_STATIC && s.float_side == 0 && dom.is_alive(bx.node)) {
		if (bx.parent == 0 && bx.node == dom.get_document_element()) {
			quirk_fill = tree.viewport_height - bx.margin.top - bx.margin.bottom;
		} else if (bx.parent != INVALID_BOX && dom.get(bx.node).tag == SNAME("body") && b(bx.parent).node == dom.get_document_element()) {
			const Box &root = b(bx.parent);
			quirk_fill = tree.viewport_height - root.margin.top - root.margin.bottom - root.border.top - root.border.bottom - root.padding.top - root.padding.bottom - bx.margin.top - bx.margin.bottom;
		}
	}
	float child_cb_h = height_auto ? -1.0f : MAX(0.0f, spec_h - bp_h);
	if (height_auto && dom.is_quirks_mode() && !table_box) {
		// The percentage height calculation quirk: a percentage height under an auto-height block resolves against the nearest
		// ancestor that has a height, skipping every auto-height block on the way that is not a table cell or out of flow
		// (Blink's SkipContainingBlockForPercentHeightCalculation); the filled root and body are such ancestors.
		if (quirk_fill >= 0.0f) {
			child_cb_h = MAX(0.0f, quirk_fill - bp_h);
		} else if (s.height.kind == Length::AUTO && s.display != DISPLAY_TABLE_CELL && s.position != POSITION_ABSOLUTE && s.position != POSITION_FIXED && p_cb_height >= 0.0f) {
			child_cb_h = p_cb_height;
		}
	}

	const float content_left = bx.border.left + bx.padding.left;
	const float content_top = bx.border.top + bx.padding.top;
	const bool top_adjoin = !bx.establishes_bfc && bx.border.top == 0.0f && bx.padding.top == 0.0f;
	const bool bottom_adjoin = !bx.establishes_bfc && height_auto && bx.border.bottom == 0.0f && bx.padding.bottom == 0.0f && min_height_is_zero(s);

	BlockMargins inner;
	bool empty = true;
	float content_h = 0.0f;
	if (table_box) {
		content_h = layout_table(p_box, table_min_h >= 0.0f ? MAX(0.0f, table_min_h - bp_h) : -1.0f);
		empty = false;
	} else if (s.is_multicol() && bx.type == BOX_BLOCK_CONTAINER && (bx.has_inline_children || bx.first_child != INVALID_BOX)) {
		// Multi-column layout (multicol_layout.cpp). An auto height is limited by max-height, which the columns fill before they overflow.
		float max_content_h = -1.0f;
		if (height_auto && s.max_height.kind == Length::FIXED && !(s.max_height.has_percent() && p_cb_height < 0.0f)) {
			const float mv = s.max_height.resolve(p_cb_height);
			max_content_h = MAX(0.0f, border_box_sizing ? mv - bp_h : mv);
		}
		content_h = layout_multicol(p_box, content_left, content_top, content_w, child_cb_h, max_content_h, empty);
	} else if (bx.has_inline_children) {
		eng.layout_inline_content(p_box, content_w, child_cb_h);
		Box &b2 = b(p_box);
		if (!b2.lines.is_empty()) {
			content_h = b2.lines[b2.lines.size() - 1].rect.position.y + b2.lines[b2.lines.size() - 1].rect.size.y - content_top;
			b2.first_baseline = b2.lines[0].baseline;
			b2.last_baseline = b2.lines[b2.lines.size() - 1].baseline;
			empty = false;
		}
	} else if (bx.first_child == INVALID_BOX && bx.intrinsic_size.y >= 0.0f) {
		content_h = bx.intrinsic_size.y; // a leaf with a content size of its own
		if (!Math::is_nan(bx.intrinsic_baseline)) {
			bx.first_baseline = bx.intrinsic_baseline;
			bx.last_baseline = bx.intrinsic_baseline;
		}
		empty = content_h == 0.0f;
	} else if (bx.first_child != INVALID_BOX) {
		// A native check box or radio paints its mark in a square of its shorter side, centred in the box (native_check.h).
		float kid_w = content_w;
		float kid_h = child_cb_h;
		Vector2 square_shift;
		if (!height_auto && child_cb_h >= 0.0f && content_w != child_cb_h && bx.pseudo == PSEUDO_ELEMENT_NONE && is_native_check_box(dom, bx.node, s)) {
			kid_w = kid_h = MIN(content_w, child_cb_h);
			square_shift = Vector2(snap_lu((content_w - kid_w) / 2.0f), snap_lu((child_cb_h - kid_h) / 2.0f));
		}
		content_h = layout_block_children(p_box, content_left, content_top, kid_w, kid_h, top_adjoin, bottom_adjoin, inner, empty);
		if (square_shift != Vector2()) {
			for (BoxId c = b(p_box).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
				shift_subtree(c, square_shift, false);
			}
		}
	}

	if (float_scope.own && !float_scope.ctx.floats.is_empty()) {
		// The floats of a box that establishes a formatting context stay inside it.
		const float fb = float_scope.ctx.max_bottom() - content_top;
		if (fb > content_h) {
			content_h = fb;
			empty = false;
		}
	}

	// Size containment: the content does not make the box taller, contain-intrinsic-size does (min-height and max-height still apply).
	if (height_auto && (size_axes(p_box) & CONTAINER_AXIS_BLOCK)) {
		content_h = contain_intrinsic(p_box, false);
	}

	// ---- Used height.
	bx.content_height = content_h;
	float border_h = 0.0f;
	if (!height_auto) {
		border_h = spec_h;
		// A table cell's height is a minimum: the cell grows to what its content needs (the row gives it its height afterwards).
		if (forced_h < 0.0f && s.display == DISPLAY_TABLE_CELL) {
			border_h = MAX(border_h, content_h + bp_h);
		}
	} else {
		border_h = content_h + bp_h;
		float ratio = used_aspect_ratio(p_box);
		if (ratio > 0.0f) {
			float rh = border_box_sizing ? border_w / ratio : content_w / ratio + bp_h;
			// min-height: auto (the content) still applies to a box whose overflow is visible.
			border_h = s.is_scroll_container() ? rh : MAX(rh, border_h);
		}
		if (s.height.kind != Length::FIXED && s.height.calc.is_valid()) {
			// calc-size() on a keyword: the sum over the height the content gave (an auto height is the content's).
			border_h = floor_lu(LayoutEngine::apply_calc_size(s.height, border_h, bp_h, border_box_sizing, p_cb_height));
		}
		border_h = eng.clamp_height(p_box, border_h, p_cb_height, content_h + bp_h);
		// In quirks mode the root element and the body fill the viewport (Blink's "quirky and fills viewport").
		border_h = MAX(border_h, quirk_fill);
	}
	bx.border_rect.size.y = snap_lu(border_h);

	// ---- A <button>'s content is centred vertically in its content box (Chrome's anonymous button inner block). An auto height
	// that min-height raised leaves room too, so this does not ask for a specified height.
	if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && dom.is_alive(bx.node) && dom.get(bx.node).type == NODE_ELEMENT && dom.get(bx.node).tag == SNAME("button")) {
		float free_h = bx.border_rect.size.y - bp_h - content_h;
		if (free_h > 0.0f && !empty) {
			Vector2 d(0.0f, snap_lu(free_h / 2.0f));
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
				shift_subtree(c, d, false);
			}
			Box &b3 = b(p_box);
			for (int i = 0; i < b3.lines.size(); i++) {
				b3.lines.write[i].rect.position += d;
				b3.lines.write[i].baseline += d.y;
			}
			if (!Math::is_nan(b3.first_baseline)) {
				b3.first_baseline += d.y;
			}
			if (!Math::is_nan(b3.last_baseline)) {
				b3.last_baseline += d.y;
			}
		}
	}

	// ---- List item marker.
	for (BoxId c = bx.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
		if (is_outside_marker(c)) {
			place_outside_marker(c, p_box);
			break;
		}
	}

	// ---- Margins reported to the parent.
	BlockMargins out;
	out.top.add(bx.margin.top);
	if (top_adjoin) {
		out.top.merge(inner.top);
	}
	out.bottom.add(bx.margin.bottom);
	if (bottom_adjoin) {
		out.bottom.merge(inner.bottom);
	}
	out.through = top_adjoin && bottom_adjoin && empty && content_h == 0.0f && height_auto && bx.border_rect.size.y == 0.0f;
	if (out.through) {
		// Margins of an empty box are adjoining (CSS 2 section 8.3.1): the child margins were merged into inner.top.
		out.top.merge(inner.top);
	}
	if (s.contains_layout()) {
		// Layout containment: the baseline of the box is synthesised from its edge, whatever its contents have (the same for what looks at it
		// from outside: an inline-block's line, a flex or grid item's baseline alignment, an incremental layout that stops at the box).
		bx.first_baseline = NAN;
		bx.last_baseline = NAN;
	}
	cache_store(p_box, p_space, p_cb_width, p_cb_height, &out, outer_floats);
	eng.block_hit = false;
	return out;
}

void LayoutEngine::layout_block_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	FlowCtx ctx(*this);
	ctx.layout_block(p_box, p_space, p_cb_width, p_cb_height);
}

// ---------------------------------------------------------------------------------------------------------------------
// Replaced boxes

// field-sizing: content on a <textarea>: how many lines its text takes in a content box p_width wide (the lines of the text, and the ones a
// long line is broken into the way the control breaks them when it draws them).
static int field_sizing_line_count(const FontMetricsPx &p_fm, const String &p_text, float p_width) {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (!ts || p_fm.font.is_null()) {
		return 1;
	}
	RID shaped = ts->create_shaped_text();
	ts->shaped_text_add_string(shaped, p_text, p_fm.font->get_rids(), p_fm.size, p_fm.font->get_opentype_features(), String());
	const PackedInt32Array breaks = ts->shaped_text_get_line_breaks(shaped, MAX(1.0f, p_width), 0, TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND | TextServer::BREAK_ADAPTIVE);
	ts->free_rid(shaped);
	int lines = breaks.size() / 2;
	if (lines == 0 || (!p_text.is_empty() && p_text[p_text.length() - 1] == '\n')) {
		lines++;
	}
	return lines;
}

void FlowCtx::layout_replaced_impl(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	{
		Box &bx = b(p_box);
		bx.border_rect = Rect2();
		bx.first_baseline = NAN;
		bx.last_baseline = NAN;
	}
	const ComputedStyle &s = st(p_box);
	resolve_edges(p_box, p_cb_width);
	Box &bx = b(p_box);
	const float bp_w = bx.border.left + bx.border.right + bx.padding.left + bx.padding.right;
	const float bp_h = bx.border.top + bx.border.bottom + bx.padding.top + bx.padding.bottom;
	const bool bs = s.box_sizing == BOX_SIZING_BORDER_BOX;

	float sw = -1.0f; // specified content width
	float sh = -1.0f;
	const float forced_w = p_space.forced_width >= 0.0f ? p_space.forced_width : bx.forced_width;
	const float forced_h = p_space.forced_height >= 0.0f ? p_space.forced_height : bx.forced_height;
	if (forced_w >= 0.0f) {
		sw = MAX(0.0f, forced_w - bp_w);
	} else if (s.width.kind == Length::FIXED && !(s.width.has_percent() && p_cb_width < 0.0f)) {
		float v = s.width.resolve(p_cb_width);
		sw = bs ? MAX(0.0f, v - bp_w) : v;
	}
	if (forced_h >= 0.0f) {
		sh = MAX(0.0f, forced_h - bp_h);
	} else if (s.height.kind == Length::FIXED && !(s.height.has_percent() && p_cb_height < 0.0f)) {
		float v = s.height.resolve(p_cb_height);
		sh = bs ? MAX(0.0f, v - bp_h) : v;
	}

	float iw = bx.intrinsic_size.x;
	float ih = bx.intrinsic_size.y;
	if (s.field_sizing_content && sh < 0.0f && bx.node != INVALID_NODE && dom.is_alive(bx.node) && dom.get(bx.node).tag == SNAME("textarea")) {
		// A textarea as big as its text, in a width it was given or that max-width cuts short: the lines wrap, and it is as tall as they are.
		const String *wrap = dom.get_attribute(bx.node, SNAME("wrap"));
		const bool nowrap = (wrap && wrap->to_lower() == "off") || s.text_wrap_mode == TEXT_NOWRAP;
		const float natural_w = bx.intrinsic_size.x;
		const float given_w = sw >= 0.0f ? sw : natural_w;
		const float fit_w = MAX(0.0f, eng.clamp_width(p_box, given_w + bp_w, p_cb_width) - bp_w);
		if (!nowrap && natural_w >= 0.0f && (sw >= 0.0f || fit_w < natural_w)) {
			String shown = dom.get_text_content(bx.node);
			if (shown.is_empty()) {
				const String *placeholder = dom.get_attribute(bx.node, SNAME("placeholder"));
				shown = placeholder ? *placeholder : String();
			}
			FontMetricsPx fm = font_metrics(s);
			const float row_h = s.line_height.kind == LineHeight::NORMAL ? fm.ascent + fm.descent + fm.line_gap : s.computed_line_height();
			ih = field_sizing_line_count(fm, shown.replace("\r\n", "\n"), fit_w) * row_h;
		}
	}
	float ratio = used_aspect_ratio(p_box);
	if (iw < 0.0f && ih >= 0.0f && ratio > 0.0f) {
		iw = ih * ratio;
	}
	if (ih < 0.0f && iw >= 0.0f && ratio > 0.0f) {
		ih = iw / ratio;
	}
	float w, h;
	if (sw >= 0.0f && sh >= 0.0f) {
		w = sw;
		h = sh;
	} else if (sw >= 0.0f) {
		w = sw;
		h = ratio > 0.0f ? w / ratio : (ih >= 0.0f ? ih : 150.0f);
	} else if (sh >= 0.0f) {
		h = sh;
		w = ratio > 0.0f ? h * ratio : (iw >= 0.0f ? iw : 300.0f);
	} else if (iw >= 0.0f && ih >= 0.0f) {
		w = iw;
		h = ih;
	} else if (iw >= 0.0f) {
		w = iw;
		h = ratio > 0.0f ? w / ratio : 150.0f;
	} else if (ratio > 0.0f) {
		// A ratio but no intrinsic size (an <svg viewBox> without width/height): fill the available width.
		float avail = p_space.width - bx.margin.left - bx.margin.right - bp_w;
		w = avail > 0.0f ? avail : 300.0f;
		h = w / ratio;
	} else {
		w = 300.0f;
		h = 150.0f;
	}
	float bw = w + bp_w;
	float bh = h + bp_h;
	float cw = eng.clamp_width(p_box, bw, p_cb_width);
	float ch = eng.clamp_height(p_box, bh, p_cb_height);
	if (ratio > 0.0f) {
		// CSS 2 section 10.4: keep the ratio when only one dimension was constrained and the other is automatic.
		if (cw != bw && ch == bh && sh < 0.0f) {
			ch = eng.clamp_height(p_box, (cw - bp_w) / ratio + bp_h, p_cb_height);
		} else if (ch != bh && cw == bw && sw < 0.0f) {
			cw = eng.clamp_width(p_box, (ch - bp_h) * ratio + bp_w, p_cb_width);
		}
	}
	bx.border_rect = Rect2(0, 0, snap_lu(cw), snap_lu(ch));

	if (!Math::is_nan(bx.intrinsic_baseline)) {
		bx.first_baseline = bx.intrinsic_baseline;
		bx.last_baseline = bx.intrinsic_baseline;
	}
	// Text fields have a baseline: the text's, centred in the content box (Chrome); other replaced boxes sit on their
	// bottom margin edge (NAN).
	if (bx.node != INVALID_NODE && dom.is_alive(bx.node)) {
		const StringName &tag = dom.get(bx.node).tag;
		bool field = tag == SNAME("select");
		if (tag == SNAME("input")) {
			const String *type = dom.get_attribute(bx.node, SNAME("type"));
			String t = type ? type->to_lower() : String();
			field = !(t == "checkbox" || t == "radio" || t == "range" || t == "color" || t == "image");
		}
		if (tag == SNAME("input") && !field) {
			// Checkbox and radio: the baseline is the bottom border edge (LayoutTheme::BaselinePosition).
			const String *type = dom.get_attribute(bx.node, SNAME("type"));
			String t = type ? type->to_lower() : String();
			if (t == "checkbox" || t == "radio") {
				bx.first_baseline = bx.border_rect.size.y;
				bx.last_baseline = bx.first_baseline;
			}
		}
		if (field) {
			FontMetricsPx fm = font_metrics(s);
			float content_h = bx.border_rect.size.y - bp_h;
			float top = bx.border.top + bx.padding.top;
			bx.first_baseline = top + (content_h - (fm.ascent + fm.descent)) / 2.0f + (tag == SNAME("select") ? fm.ascent_exact : fm.ascent); // a select uses the unrounded ascent; may be negative: the text overflows, still centred
			bx.last_baseline = bx.first_baseline;
		}
	}
}

void LayoutEngine::layout_replaced(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	FlowCtx ctx(*this);
	ctx.layout_replaced_impl(p_box, p_space, p_cb_width, p_cb_height);
}

} // namespace HtmlUI
