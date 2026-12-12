/**************************************************************************/
/*  paint_debug.cpp                                                       */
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

#include "paint_debug.h"

namespace HtmlUI {

Rect2 paint_op_bounds(const LayoutTree &p_tree, const PaintOp &p_op) {
	switch (p_op.type) {
		case PAINT_BOX: {
			bool border = false;
			for (int i = 0; i < 4; i++) {
				border = border || (p_op.border_widths[i] > 0.0f && p_op.border_colors[i].a > 0.0f && p_op.border_styles[i] != BORDER_NONE && p_op.border_styles[i] != BORDER_HIDDEN);
			}
			if (p_op.color.a <= 0.0f && !border) {
				return Rect2();
			}
			return p_op.shape.rect;
		}
		case PAINT_SHADOW: {
			if (p_op.shadow.color.a <= 0.0f) {
				return Rect2();
			}
			if (p_op.shadow.inset) {
				return p_op.shape.rect;
			}
			const float grow = MAX(0.0f, p_op.shadow.spread) + p_op.shadow.blur;
			Rect2 r = p_op.shape.rect.grow(grow);
			r.position += Vector2(p_op.shadow.offset_x, p_op.shadow.offset_y);
			return r;
		}
		case PAINT_GRADIENT:
		case PAINT_IMAGE:
		case PAINT_STYLEBOX:
		case PAINT_SHADER_IMAGE:
			return p_op.shape.rect;
		case PAINT_TEXT: {
			if (p_op.box == INVALID_BOX || (uint32_t)p_op.box >= p_tree.boxes.size()) {
				return Rect2();
			}
			const Box &bx = p_tree.boxes[p_op.box];
			if (p_op.text_fragment < 0 || p_op.text_fragment >= bx.text_fragments.size()) {
				return Rect2();
			}
			return bx.text_fragments[p_op.text_fragment].rect;
		}
		default:
			return Rect2();
	}
}

void compute_overdraw(const LayoutTree &p_tree, const DisplayList &p_list, const Size2 &p_size, int p_cell, OverdrawResult &r_result) {
	r_result = OverdrawResult();
	p_cell = MAX(1, p_cell);
	const int cols = MAX(1, (int)Math::ceil(p_size.x / p_cell));
	const int rows = MAX(1, (int)Math::ceil(p_size.y / p_cell));
	if (p_size.x <= 0 || p_size.y <= 0) {
		return;
	}
	// A 2D difference array: +1 at the top left of a rect's cells, -1 past its right and bottom edges; prefix sums give the counts.
	Vector<int> diff;
	diff.resize((cols + 1) * (rows + 1));
	diff.fill(0);

	struct Entry {
		bool layer = false;
		Transform2D transform;
		Rect2 clip;
	};
	Vector<Entry> stack;
	const Rect2 view(Point2(), p_size);
	for (const PaintOp &op : p_list.ops) {
		switch (op.type) {
			case PAINT_PUSH_CLIP: {
				Entry e;
				e.clip = op.shape.rect;
				stack.push_back(e);
				continue;
			}
			case PAINT_PUSH_LAYER: {
				Entry e;
				e.layer = true;
				e.transform = op.transform;
				stack.push_back(e);
				continue;
			}
			case PAINT_POP_CLIP:
			case PAINT_POP_LAYER:
				if (!stack.is_empty()) {
					stack.resize(stack.size() - 1);
				}
				continue;
			default:
				break;
		}
		Rect2 r = paint_op_bounds(p_tree, op);
		if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
			continue;
		}
		for (int i = stack.size() - 1; i >= 0 && r.size.x > 0.0f && r.size.y > 0.0f; i--) {
			if (stack[i].layer) {
				r = stack[i].transform.xform(r);
			} else {
				r = r.intersection(stack[i].clip);
			}
		}
		r = r.intersection(view);
		if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
			continue;
		}
		const int x0 = CLAMP((int)Math::floor(r.position.x / p_cell), 0, cols);
		const int y0 = CLAMP((int)Math::floor(r.position.y / p_cell), 0, rows);
		const int x1 = CLAMP((int)Math::ceil(r.get_end().x / p_cell), 0, cols);
		const int y1 = CLAMP((int)Math::ceil(r.get_end().y / p_cell), 0, rows);
		if (x1 <= x0 || y1 <= y0) {
			continue;
		}
		int *d = diff.ptrw();
		d[y0 * (cols + 1) + x0]++;
		d[y0 * (cols + 1) + x1]--;
		d[y1 * (cols + 1) + x0]--;
		d[y1 * (cols + 1) + x1]++;
	}

	Vector<int> counts;
	counts.resize(cols * rows);
	{
		const int *d = diff.ptr();
		int *c = counts.ptrw();
		for (int y = 0; y < rows; y++) {
			int run = 0;
			for (int x = 0; x < cols; x++) {
				run += d[y * (cols + 1) + x];
				const int above = y > 0 ? c[(y - 1) * cols + x] : 0;
				// counts = prefix sum over both axes; `run` is the row prefix of the differences.
				c[y * cols + x] = above + run;
			}
		}
	}
	const int64_t cell_area = (int64_t)p_cell * p_cell;
	const int *c = counts.ptr();
	for (int y = 0; y < rows; y++) {
		int x = 0;
		while (x < cols) {
			const int layers = c[y * cols + x];
			if (layers <= 0) {
				x++;
				continue;
			}
			int end = x + 1;
			while (end < cols && c[y * cols + end] == layers) {
				end++;
			}
			OverdrawRect o;
			o.layers = layers;
			o.rect = Rect2(Point2(x * p_cell, y * p_cell), Size2((end - x) * p_cell, p_cell)).intersection(view);
			r_result.rects.push_back(o);
			const int64_t area = (int64_t)(end - x) * cell_area;
			r_result.covered_area += area;
			r_result.layer_area += area * layers;
			if (layers >= 2) {
				r_result.overdrawn_area += area;
			}
			r_result.max_layers = MAX(r_result.max_layers, layers);
			x = end;
		}
	}
}

Color overdraw_color(int p_layers) {
	switch (p_layers) {
		case 0:
			return Color(0, 0, 0, 0);
		case 1:
			return Color(0.2, 0.4, 1.0, 0.35);
		case 2:
			return Color(0.2, 0.85, 0.3, 0.45);
		case 3:
			return Color(1.0, 0.95, 0.2, 0.5);
		case 4:
			return Color(1.0, 0.55, 0.1, 0.55);
		default:
			return Color(1.0, 0.1, 0.1, 0.6);
	}
}

} // namespace HtmlUI
