/**************************************************************************/
/*  style_box_css.h                                                       */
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

#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/texture.h"

// The StyleBox a Theme sheet makes when a box needs more than a StyleBoxFlat can show (task 353): an inset box-shadow, more than one
// box-shadow, and a gradient or an image on a box that has a border, rounded corners or a shadow. It is made of what Godot can
// already draw on any canvas item: a StyleBoxFlat for the colour (and one for the border, over everything else), and meshes of
// vertex colours and texture coordinates for the rest, so it draws into whatever Control asks, with no material of its own (a
// canvas item has one material, and the Control owns it, which is why the HTML painter's box shader cannot be used here).
//
// Paint order is CSS's, bottom first: the outer shadows (last one first), the background colour, the background layers (last one
// first), the inner shadows, the border. A shadow's blur is a rim of rings whose alpha follows a Gaussian's edge (sigma half the
// blur radius, as CSS says), so it matches the HTML painter's SDF shadow to within the ring steps; an outer shadow is cut out of the
// border box when the box is not opaque, as CSS does, and an inner one is clipped to the padding box.
class StyleBoxCss : public StyleBox {
	GDCLASS(StyleBoxCss, StyleBox);

public:
	struct ShadowSpec {
		Color color;
		Vector2 offset;
		float blur = 0.0f;
		float spread = 0.0f;
		bool inset = false;
	};

private:
	Ref<StyleBoxFlat> base; // the colour, border, radii and extras of the box, with no shadow
	Ref<StyleBoxFlat> fill; // base without its border: draws the colour
	Ref<StyleBoxFlat> outline; // base without its centre: draws the border
	Vector<ShadowSpec> shadows; // in CSS order: the first is on top
	Vector<Ref<Texture2D>> layers; // in CSS order: the first is on top. Each is stretched over the padding box.

	void _rebuild();

protected:
	static void _bind_methods();
	virtual float get_style_margin(Side p_side) const override;

public:
	// The box's own colour, border and corners: a StyleBoxFlat with no shadow set. Its content margins become this box's.
	void set_base(const Ref<StyleBoxFlat> &p_base);
	Ref<StyleBoxFlat> get_base() const { return base; }
	void set_shadows(const Vector<ShadowSpec> &p_shadows);
	const Vector<ShadowSpec> &get_shadows() const { return shadows; }
	void set_layers(const Vector<Ref<Texture2D>> &p_layers);
	const Vector<Ref<Texture2D>> &get_layers() const { return layers; }

	int get_shadow_count() const { return shadows.size(); }
	int get_layer_count() const { return layers.size(); }
	bool is_shadow_inset(int p_index) const;
	Color get_shadow_color(int p_index) const;

	virtual void draw(RID p_canvas_item, const Rect2 &p_rect) const override;
	virtual Rect2 get_draw_rect(const Rect2 &p_rect) const override;

	// The geometry, for tests: what draw() would add for p_rect, as the vertices and colours of its triangles in the order they are
	// drawn (the part of the pass named by p_part: 0 shadows below the box, 1 background layers, 2 shadows above them).
	struct Triangles {
		Vector<Vector2> points;
		Vector<Color> colors;
		Vector<Vector2> uvs;
		Vector<int> indices;
		int texture_layer = -1; // for a layer's mesh: which of get_layers()
	};
	void build_meshes(const Rect2 &p_rect, int p_part, Vector<Triangles> &r_meshes) const;
};
