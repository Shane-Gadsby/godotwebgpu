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

#include "projection_layer.h"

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
			if (p_op.x().shadow.color.a <= 0.0f) {
				return Rect2();
			}
			if (p_op.x().shadow.inset) {
				return p_op.shape.rect;
			}
			const float grow = MAX(0.0f, p_op.x().shadow.spread) + p_op.x().shadow.blur;
			Rect2 r = p_op.shape.rect.grow(grow);
			r.position += Vector2(p_op.x().shadow.offset_x, p_op.x().shadow.offset_y);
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

Rect2 paint_layer_map_rect(const DisplayList &p_list, const PaintOp &p_layer, const Rect2 &p_rect) {
	if (p_layer.x().viewport_index >= 0 && p_layer.x().viewport_index < p_list.viewports.size()) {
		const ViewportSpec &vs = p_list.viewports[p_layer.x().viewport_index];
		if (vs.projected) {
			const ProjectedQuad quad = html_ui_project_quad(Matrix4::from_floats(vs.matrix), p_rect);
			if (!quad.visible || quad.points.is_empty()) {
				return Rect2();
			}
			Rect2 r(quad.points[0], Size2());
			for (int i = 1; i < quad.points.size(); i++) {
				r.expand_to(quad.points[i]);
			}
			return r;
		}
		return vs.transform.xform(p_layer.x().transform.xform(p_rect));
	}
	return p_layer.x().transform.xform(p_rect);
}

namespace {

// What one PUSH_CLIP or PUSH_LAYER of the display list does to a rect inside it.
struct DebugStackEntry {
	const PaintOp *layer = nullptr; // null: a clip
	Rect2 clip;
};

struct CompareByOp {
	const Vector<int> *ops;
	bool operator()(int p_a, int p_b) const { return (*ops)[p_a] < (*ops)[p_b]; }
};

Rect2 map_through_stack(const DisplayList &p_list, const Vector<DebugStackEntry> &p_stack, Rect2 r) {
	for (int i = p_stack.size() - 1; i >= 0 && r.size.x > 0.0f && r.size.y > 0.0f; i--) {
		if (p_stack[i].layer) {
			r = paint_layer_map_rect(p_list, *p_stack[i].layer, r);
		} else {
			r = r.intersection(p_stack[i].clip);
		}
	}
	return r;
}

} // namespace

void paint_map_to_view(const DisplayList &p_list, const Vector<int> &p_ops, const Vector<Rect2> &p_rects, const Rect2 &p_view, Vector<Rect2> &r_mapped) {
	p_list.ensure_flat();
	const int count = MIN(p_ops.size(), p_rects.size());
	Vector<int> order;
	order.resize(count);
	for (int i = 0; i < count; i++) {
		order.write[i] = i;
	}
	order.sort_custom<CompareByOp>(CompareByOp{ &p_ops });
	Vector<DebugStackEntry> stack;
	int next = 0;
	for (int i = 0; i < p_list.ops.size() && next < count; i++) {
		const PaintOp &op = p_list.ops[i];
		while (next < count && p_ops[order[next]] <= i) {
			if (p_ops[order[next]] == i) {
				Rect2 r = p_rects[order[next]];
				if (op.type == PAINT_PUSH_LAYER) {
					r = paint_layer_map_rect(p_list, op, r);
				}
				r = map_through_stack(p_list, stack, r).intersection(p_view);
				if (r.size.x > 0.0f && r.size.y > 0.0f) {
					r_mapped.push_back(r);
				}
			}
			next++;
		}
		switch (op.type) {
			case PAINT_PUSH_CLIP: {
				DebugStackEntry e;
				e.clip = op.shape.rect;
				stack.push_back(e);
			} break;
			case PAINT_PUSH_LAYER: {
				DebugStackEntry e;
				e.layer = &op;
				stack.push_back(e);
			} break;
			case PAINT_POP_CLIP:
			case PAINT_POP_LAYER:
				if (!stack.is_empty()) {
					stack.resize(stack.size() - 1);
				}
				break;
			default:
				break;
		}
	}
}

void compute_overdraw(const LayoutTree &p_tree, const DisplayList &p_list, const Size2 &p_size, int p_cell, OverdrawResult &r_result) {
	p_list.ensure_flat();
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

	Vector<DebugStackEntry> stack;
	const Rect2 view(Point2(), p_size);
	for (const PaintOp &op : p_list.ops) {
		switch (op.type) {
			case PAINT_PUSH_CLIP: {
				DebugStackEntry e;
				e.clip = op.shape.rect;
				stack.push_back(e);
				continue;
			}
			case PAINT_PUSH_LAYER: {
				DebugStackEntry e;
				e.layer = &op;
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
		r = map_through_stack(p_list, stack, r).intersection(view);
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
