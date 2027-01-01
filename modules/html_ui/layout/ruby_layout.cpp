/**************************************************************************/
/*  ruby_layout.cpp                                                       */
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
#include "paragraph_cache.h"

// Ruby (CSS Ruby 1, task 186): a ruby column is an atomic inline holding a base and its annotation. The base is an anonymous block,
// the annotation the <rt>'s own block; each is laid out as a line at its natural width, then the column takes the wider of the two
// (the annotation does not overhang its neighbours here) and puts both in it by ruby-align. The annotation sits on the side the
// writing mode calls over (the top of a horizontal line, the right of a vertical one; the left under it), a little way above the base's
// glyphs as Chrome puts it; the column's baseline is the base's, so the line aligns it like any inline-block, and the line box grows
// by what the annotation needs. Everything is in the logical frame of the box (layout_frame.h).

namespace HtmlUI {

namespace {

void collect_text_boxes(FlowCtx &p_ctx, BoxId p_box, LocalVector<BoxId> &r_out) {
	LocalVector<BoxId> stack;
	stack.push_back(p_box);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = p_ctx.b(id);
		if (bx.type == BOX_TEXT && !bx.text_fragments.is_empty()) {
			r_out.push_back(id);
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			stack.push_back(c);
		}
	}
}

// The content area of the first line of a block: where its baseline is, and how far the area reaches above and below it, in the
// block's frame (central baseline in vertical text, as the inline layout has it).
struct LineInfo {
	float baseline = 0.0f; // from the block's top
	float asc = 0.0f;
	float desc = 0.0f;
	float height = 0.0f; // the block's height
	float font_size = 16.0f;
};

// Blink's "em height" of a line of text (ruby_utils.cc ComputeEmHeight): how far the em boxes of the faces its glyphs were shaped with reach
// above and below the baseline (the central baseline in upright vertical text). Each face's em box is split by its OS/2 typographic ascender
// and descender, rounded up to whole pixels, and never above the primary font's own ascent and descent. A ruby annotation sits against it, not
// against the line box. Sizes in the frame's terms: `up` is the side the glyphs' tops point to.

float lu_round(float p_v) {
	return Math::round(p_v * 64.0f) / 64.0f; // LayoutUnit::FromFloatRound
}

} // namespace

// The em extent of text shaped with `p_faces` in style `p_style` (see EmExtent).
EmExtent ruby_run_em(FlowCtx &p_ctx, const ComputedStyle &p_style, const HashSet<RID> &p_faces, bool p_central, bool p_flipped) {
	const FontMetricsPx fm = p_ctx.font_metrics(p_style);
	const float size = p_style.font_size;
	float asc = 0.0f, desc = 0.0f;
	if (p_central) {
		const float h = lu_round(size);
		const float a = h - lu_round(h * 0.5f);
		const float primary = (fm.ascent + fm.descent) / 2.0f;
		asc = MIN(Math::ceil(a), primary);
		desc = MIN(Math::ceil(h - a), primary);
	} else {
		float run_asc = 0.0f, run_desc = 0.0f;
		bool known = false;
		const Ref<Font> run_font = FontResolver::resolve(p_style);
		for (const RID &face : p_faces) {
			float fraction = 0.0f;
			if (font_em_split(run_font, face, fraction)) {
				const float a = lu_round(fraction * size);
				run_asc = MAX(run_asc, a);
				run_desc = MAX(run_desc, lu_round(size) - a);
				known = true;
			}
		}
		if (!known) {
			run_asc = fm.ascent;
			run_desc = fm.descent;
		}
		asc = MIN(Math::ceil(run_asc), fm.ascent);
		desc = MIN(Math::ceil(run_desc), fm.descent);
	}
	EmExtent out;
	out.up = p_flipped ? desc : asc;
	out.down = p_flipped ? asc : desc;
	return out;
}

// The em extent of the first line of a block (the text of the whole block: a column's base and annotation are one line).
static EmExtent ruby_em_extent(FlowCtx &p_ctx, BoxId p_block, bool p_central, bool p_flipped) {
	LocalVector<BoxId> texts;
	collect_text_boxes(p_ctx, p_block, texts);
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	float asc = 0.0f, desc = 0.0f;
	bool any = false;
	for (BoxId t : texts) {
		const Box &tb = p_ctx.b(t);
		for (const TextFragment &frag : tb.text_fragments) {
			const ComputedStyle &style = frag.style() ? *frag.style() : *tb.style;
			HashSet<RID> faces;
			if (frag.shaped.is_valid() && ts.is_valid()) {
				const Glyph *glyphs = ts->shaped_text_get_glyphs(frag.shaped);
				const int glyph_count = ts->shaped_text_get_glyph_count(frag.shaped);
				for (int gi = 0; glyphs && gi < glyph_count; gi++) {
					if (glyphs[gi].font_rid.is_valid() && glyphs[gi].count > 0) {
						faces.insert(glyphs[gi].font_rid);
					}
				}
			}
			const EmExtent run = ruby_run_em(p_ctx, style, faces, p_central, false);
			asc = MAX(asc, run.up);
			desc = MAX(desc, run.down);
			any = true;
		}
	}
	EmExtent out;
	if (!any) {
		return out;
	}
	out.up = p_flipped ? desc : asc;
	out.down = p_flipped ? asc : desc;
	return out;
}

BlockMargins FlowCtx::layout_ruby_column(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	{
		Box &bx = b(p_box);
		bx.lazy_origin = false;
		bx.border_rect = Rect2();
		bx.first_baseline = NAN;
		bx.last_baseline = NAN;
		bx.block_fragments.clear();
		bx.column_rules.clear();
	}
	resolve_edges(p_box, p_cb_width);
	BoxId base = INVALID_BOX, ann = INVALID_BOX;
	for (BoxId c = b(p_box).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
		if (b(c).ruby == 3) {
			ann = c;
		} else if (b(c).ruby == 2) {
			base = c;
		}
	}
	// 1. Each at its natural width, on one line.
	auto lay = [&](BoxId p_blk) -> float {
		if (p_blk == INVALID_BOX) {
			return 0.0f;
		}
		const float w = snap_lu(eng.max_content_width(p_blk));
		AvailableSpace sp;
		sp.width = w;
		sp.forced_width = w;
		b(p_blk).border_rect = Rect2();
		b(p_blk).forced_width = -1.0f;
		eng.layout_box(p_blk, sp, w, -1.0f);
		return w;
	};
	const float wb = lay(base);
	const float wa = lay(ann);
	const float column_w = MAX(wb, wa);
	b(p_box).rare_mut().ruby_base_w = wb;
	b(p_box).rare_mut().ruby_ann_w = wa;
	b(p_box).rare_mut().ruby_ann_size = ann != INVALID_BOX ? st(ann).font_size : 0.0f;
	const uint8_t ruby_align = ann != INVALID_BOX ? st(ann).ruby_align : st(p_box).ruby_align;
	auto info = [&](BoxId p_blk) -> LineInfo {
		LineInfo li;
		const Box &blk = b(p_blk);
		const ComputedStyle &s = *blk.style;
		const FontMetricsPx fm = font_metrics(s);
		li.font_size = s.font_size;
		li.height = blk.border_rect.size.y;
		li.baseline = !blk.lines.is_empty() ? blk.lines[0].baseline - blk.border_rect.position.y : fm.ascent;
		const bool central = frame_vertical(blk.frame) && (s.writing_mode == WRITING_MODE_VERTICAL_RL || s.writing_mode == WRITING_MODE_VERTICAL_LR) && s.text_orientation != TEXT_ORIENTATION_SIDEWAYS;
		if (central) {
			li.asc = li.desc = (fm.ascent + fm.descent) / 2.0f;
		} else if (blk.frame == FRAME_LR) {
			li.asc = fm.descent;
			li.desc = fm.ascent;
		} else {
			li.asc = fm.ascent;
			li.desc = fm.descent;
		}
		return li;
	};
	// 2. The line in the column, by ruby-align.
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	auto align_line = [&](BoxId p_blk, float p_natural) {
		Box &blk = b(p_blk);
		blk.border_rect.size.x = column_w;
		for (int i = 0; i < blk.lines.size(); i++) {
			blk.lines.write[i].rect.size.x = column_w;
		}
		const float slack = column_w - p_natural;
		if (slack <= 0.01f) {
			return;
		}
		LocalVector<BoxId> texts;
		collect_text_boxes(*this, p_blk, texts);
		int fragments = 0;
		for (BoxId t : texts) {
			fragments += b(t).text_fragments.size();
		}
		if (fragments == 1 && ts.is_valid() && b(texts[0]).text_fragments[0].shaped.is_valid()) {
			Box &tb = b(texts[0]);
			TextFragment &f = tb.text_fragments.write[0];
			int glyphs = 0;
			const Glyph *gl = ts->shaped_text_get_glyphs(f.shaped);
			const int gc = ts->shaped_text_get_glyph_count(f.shaped);
			for (int i = 0; i < gc; i++) {
				if (!(gl[i].flags & TextServer::GRAPHEME_IS_VIRTUAL) && gl[i].count > 0) {
					glyphs++;
				}
			}
			const float before = (float)ts->shaped_text_get_size(f.shaped).x;
			float inset = 0.0f;
			bool spread = false;
			if ((ruby_align == RUBY_ALIGN_SPACE_AROUND || ruby_align == RUBY_ALIGN_SPACE_BETWEEN) && glyphs >= 2) {
				const float target = ruby_align == RUBY_ALIGN_SPACE_AROUND ? p_natural + slack * (float)(glyphs - 1) / (float)glyphs : column_w;
				if (paragraph_cache_is_shared(f.shaped)) { // the line is the paragraph itself, which nobody may change
					const Vector2i range = ts->shaped_text_get_range(f.shaped);
					const RID own = ts->shaped_text_substr(f.shaped, range.x, range.y - range.x);
					paragraph_cache_release(f.shaped);
					f.shaped = own;
				}
				ts->shaped_text_fit_to_width(f.shaped, target, TextServer::JUSTIFICATION_WORD_BOUND);
				const float after = (float)ts->shaped_text_get_size(f.shaped).x;
				if (after > before + 0.01f) {
					spread = true;
					inset = ruby_align == RUBY_ALIGN_SPACE_AROUND ? (column_w - after) / 2.0f : 0.0f;
				}
			}
			if (!spread) {
				inset = ruby_align == RUBY_ALIGN_START || ruby_align == RUBY_ALIGN_SPACE_BETWEEN ? 0.0f : slack / 2.0f;
			}
			f.rect.size.x = column_w;
			f.set_inset(inset);
			tb.border_rect = f.rect;
			return;
		}
		const float dx = ruby_align == RUBY_ALIGN_START || ruby_align == RUBY_ALIGN_SPACE_BETWEEN ? 0.0f : slack / 2.0f;
		if (dx != 0.0f) {
			for (BoxId c = blk.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
				shift_subtree(c, Vector2(dx, 0.0f), false);
			}
		}
	};
	if (base != INVALID_BOX) {
		align_line(base, wb);
	}
	if (ann != INVALID_BOX) {
		align_line(ann, wa);
	}
	// 3. Over or under the base, along the block axis of the frame.
	float column_h = 0.0f, base_baseline = 0.0f;
	b(p_box).rare_mut().ruby_top = 0.0f;
	b(p_box).rare_mut().ruby_bottom = 0.0f;
	b(p_box).rare_mut().ruby_two = false;
	const LineInfo bi = base != INVALID_BOX ? info(base) : LineInfo();
	if (ann == INVALID_BOX) {
		column_h = bi.height;
		base_baseline = bi.baseline;
	} else if (base == INVALID_BOX) {
		const LineInfo ai = info(ann);
		column_h = ai.height;
		base_baseline = ai.baseline;
	} else {
		const LineInfo ai = info(ann);
		const RubyPosition pos = st(ann).ruby_position;
		// over is the top of the logical frame, except in vertical-lr, where lines stack from the left but the over side is the right
		const bool before = (pos != RUBY_POSITION_UNDER) != (b(p_box).frame == FRAME_LR);
		// Chrome puts the annotation's baseline against the em boxes of the two lines (ruby_utils.cc): the base's em box reaches `up` above its
		// baseline, the annotation's em box `down` below its own, and nothing is left between them (the annotation over the base).
		const bool central = frame_vertical(b(p_box).frame) && st(base).text_orientation != TEXT_ORIENTATION_SIDEWAYS && (st(base).writing_mode == WRITING_MODE_VERTICAL_RL || st(base).writing_mode == WRITING_MODE_VERTICAL_LR);
		const bool flipped = b(p_box).frame == FRAME_LR && !central; // the glyphs' tops point down the frame
		const EmExtent be = ruby_em_extent(*this, base, central, flipped);
		const EmExtent ae = ruby_em_extent(*this, ann, central, flipped);
		// The line grows by the annotation's em box, not by its line box (the box may hang over the line's edge by what the em box leaves).
		Box &cb = b(p_box);
		cb.rare_mut().ruby_before = before;
		cb.rare_mut().ruby_two = true;
		cb.rare_mut().ruby_em_base = before ? be.up : be.down;
		cb.rare_mut().ruby_em_ann = before ? ae.down : ae.up;
		cb.rare_mut().ruby_ann_reach = before ? ae.up : ae.down;
		cb.rare_mut().ruby_base_up = be.up;
		cb.rare_mut().ruby_base_down = be.down;
		cb.rare_mut().ruby_base_bl = bi.baseline;
		cb.rare_mut().ruby_base_h = bi.height;
		cb.rare_mut().ruby_ann_bl = ai.baseline;
		cb.rare_mut().ruby_cur_base_y = 0.0f;
		cb.rare_mut().ruby_cur_ann_y = 0.0f;
		float te = 0.0f, be2 = 0.0f;
		layout_ruby_level(p_box, -1.0f, te, be2);
		column_h = b(p_box).border_rect.size.y;
		base_baseline = b(p_box).first_baseline;
	}
	Box &col = b(p_box);
	col.border_rect = Rect2(0.0f, 0.0f, column_w + col.border.left + col.border.right + col.padding.left + col.padding.right, column_h);
	col.first_baseline = base_baseline;
	col.last_baseline = base_baseline;
	BlockMargins out;
	out.top.add(col.margin.top);
	out.bottom.add(col.margin.bottom);
	eng.block_hit = false;
	return out;
}

// A ruby column's base and annotation at the distance p_gap between their baselines; layout_ruby_column() puts them at the column's own
// (p_gap < 0), the line at the level of its tallest column (Blink). The extra the column grows by is relative to its own level.
void FlowCtx::layout_ruby_level(BoxId p_box, float p_gap, float &r_top_extra, float &r_bottom_extra) {
	Box &col = b(p_box);
	BoxId base = INVALID_BOX, ann = INVALID_BOX;
	for (BoxId c = col.first_child; c != INVALID_BOX; c = b(c).next_sibling) {
		if (b(c).ruby == 3) {
			ann = c;
		} else if (b(c).ruby == 2) {
			base = c;
		}
	}
	r_top_extra = r_bottom_extra = 0.0f;
	if (base == INVALID_BOX || ann == INVALID_BOX) {
		return;
	}
	const float own_gap = col.rare().ruby_em_base + col.rare().ruby_em_ann;
	const bool own = p_gap < 0.0f;
	const float gap = own ? own_gap : MAX(own_gap, p_gap);
	float top = 0.0f, bottom = 0.0f, base_y, ann_y, column_h;
	auto place = [&](float p_g, float &r_base_y, float &r_ann_y, float &r_h, float &r_top, float &r_bottom) {
		if (col.rare().ruby_before) {
			const float ann_baseline = col.rare().ruby_base_bl - p_g;
			const float column_top = MIN(0.0f, ann_baseline - col.rare().ruby_ann_reach);
			const float column_bottom = MAX(col.rare().ruby_base_h, ann_baseline + col.rare().ruby_em_ann);
			r_base_y = -column_top;
			r_ann_y = ann_baseline - col.rare().ruby_ann_bl - column_top;
			r_h = column_bottom - column_top;
			r_top = -column_top;
			r_bottom = MAX(0.0f, column_bottom - col.rare().ruby_base_h);
		} else {
			const float ann_baseline = col.rare().ruby_base_bl + p_g;
			const float column_bottom = MAX(col.rare().ruby_base_h, ann_baseline + col.rare().ruby_ann_reach);
			r_base_y = 0.0f;
			r_ann_y = ann_baseline - col.rare().ruby_ann_bl;
			r_h = column_bottom;
			r_top = 0.0f;
			r_bottom = MAX(0.0f, column_bottom - col.rare().ruby_base_h);
		}
	};
	float ob, oa, oh, ot, obt;
	place(own_gap, ob, oa, oh, ot, obt);
	place(gap, base_y, ann_y, column_h, top, bottom);
	if (own) {
		col.rare_mut().ruby_top = ot;
		col.rare_mut().ruby_bottom = obt;
	}
	r_top_extra = top - ot;
	r_bottom_extra = bottom - obt;
	eng.move_box(base, Vector2(0.0f, base_y - col.rare().ruby_cur_base_y));
	eng.move_box(ann, Vector2(0.0f, ann_y - col.rare().ruby_cur_ann_y));
	col.rare_mut().ruby_cur_base_y = base_y;
	col.rare_mut().ruby_cur_ann_y = ann_y;
	col.rare_mut().ruby_ann_ext = gap + col.rare().ruby_ann_reach;
	col.border_rect.size.y = column_h;
	col.first_baseline = col.last_baseline = base_y + col.rare().ruby_base_bl;
}

} // namespace HtmlUI
