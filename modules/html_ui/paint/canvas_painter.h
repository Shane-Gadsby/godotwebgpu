/**************************************************************************/
/*  canvas_painter.h                                                      */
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

#include "core/templates/local_vector.h"

namespace HtmlUI {

// Replays a DisplayList into RenderingServer canvas items under one parent item (the HtmlView's own).
//
// Why the shader is "one for everything" (read this before adding another): WebGPU pipeline creation stalls the page, and a
// Godot canvas item can carry only one material. So every box, border, shadow and gradient goes through ONE canvas_item
// shader (shared by all views; one material per painter) and the per-draw parameters travel in a data texture, not in
// material parameters or per-draw materials: each op writes a row of floats (as RGBA8 texels holding the IEEE bits, so the
// texture is filterable on every backend, WebGPU included) and the quad's UV, which the engine derives from the
// *source rectangle in pixels of the draw texture*, carries the row address. Plain draws through the same material (glyphs
// from TextServer, images, decoration rectangles) have UV below 2.0 and fall straight through the shader. A stacking
// context therefore needs one canvas item per run of ops, not one per material switch.
class CanvasPainter {
public:
	struct Level {
		RID item; // The item children attach to.
		RID run; // Item currently receiving draw commands (a child of `item`, or `item` itself for a clip mask).
		bool draws_on_item = false; // clip masks draw their own shape on `item`.
	};

private:
	RID ops_texture;
	RID material;
	RID clip_material; // the CLIP_MASK variant, created with the first rounded clip
	int tex_pages = 0;
	int tex_rows = 0; // rows per page
	Vector<uint8_t> ops_bytes; // RGBA8 image data of the whole data texture.
	int next_row = 0; // rows handed out in this replay (page-major: page = row / tex_rows)

	LocalVector<RID> items;
	LocalVector<Level> stack;
	RID parent_item;
	const LayoutTree *tree = nullptr;
	const DisplayList *list = nullptr;

	RID _new_item(RID p_parent);
	RID _run();
	float *_alloc_rows(int p_count, int &r_row);
	void _ensure_capacity(int p_rows);
	void _upload();
	void _draw_quad(RID p_item, const Rect2 &p_rect, int p_row);

	void _draw_box(const PaintOp &p_op);
	void _draw_shadow(const PaintOp &p_op);
	void _draw_gradient(const PaintOp &p_op);
	void _draw_image(const PaintOp &p_op);
	void _draw_text(const PaintOp &p_op);
	void _push_clip(const PaintOp &p_op);
	void _push_layer(const PaintOp &p_op);
	void _pop();

public:
	// Rebuilds all items from the list. p_parent is the canvas item to attach to (Control::get_canvas_item()).
	void replay(const LayoutTree &p_tree, const DisplayList &p_list, RID p_parent);
	void clear();
	// Number of canvas items created by the last replay (the cost of a repaint), for tests and tuning.
	int get_item_count() const { return items.size(); }
	bool is_available() const;

	~CanvasPainter() { clear(); free_resources(); }

	static void free_shared_shader();

private:
	void free_resources();
};

} // namespace HtmlUI
