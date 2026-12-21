/**************************************************************************/
/*  sprite_2d.h                                                           */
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

#include "core/variant/typed_array.h"
#include "scene/2d/node_2d.h"
#include "scene/resources/texture.h"

class LightOccluder2D;

class Sprite2D : public Node2D {
	GDCLASS(Sprite2D, Node2D);

	Ref<Texture2D> texture;

#ifdef DEBUG_ENABLED
	bool dragging_to_resize_rect = false;
#endif // DEBUG_ENABLED

	bool centered = true;
	Point2 offset;

	bool hflip = false;
	bool vflip = false;
	bool pointer_pixel_perfect = false;
	bool region_enabled = false;
	Rect2 region_rect;
	bool region_filter_clip_enabled = false;

	int frame = 0;

	int vframes = 1;
	int hframes = 1;

	void _get_rects(Rect2 &r_src_rect, Rect2 &r_dst_rect, bool &r_filter_clip_enabled) const;
	Point2 _get_rect_offset(const Size2i &p_size) const;

	void _texture_changed();
	void _emit_region_rect_enabled();

protected:
	void _notification(int p_what);

	static void _bind_methods();
	virtual bool _pointer_has_point_default(const Point2 &p_point) const override;
	virtual LayoutContent _get_layout_content(Rect2 &r_rect) const override;
	virtual bool _get_layout_outline(Vector<Point2> &r_points, bool &r_waiting) const override;

	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_pointer_pixel_perfect(bool p_enabled);
	bool is_pointer_pixel_perfect() const;
#ifdef DEBUG_ENABLED
	virtual Dictionary _edit_get_state() const override;
	virtual void _edit_set_state(const Dictionary &p_state) override;

	virtual void _edit_set_pivot(const Point2 &p_pivot) override;
	virtual Point2 _edit_get_pivot() const override;
	virtual bool _edit_use_pivot() const override;

	virtual void _edit_set_rect(const Rect2 &p_rect) override;

	virtual bool _edit_is_selected_on_click(const Point2 &p_point, double p_tolerance) const override;

	virtual Rect2 _edit_get_rect() const override;
	virtual bool _edit_use_rect() const override;
#endif // DEBUG_ENABLED

#ifdef TOOLS_ENABLED
	void _editor_set_dragging_to_resize_rect(bool p_dragging_to_resize_rect);
	bool _editor_is_dragging_to_resiz_rect() const;
#endif

	bool is_pixel_opaque(const Point2 &p_point) const;
	bool is_editor_region_rect_draggable() const;

	void set_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture() const;

	void set_centered(bool p_center);
	bool is_centered() const;

	void set_offset(const Point2 &p_offset);
	Point2 get_offset() const;

	void set_flip_h(bool p_flip);
	bool is_flipped_h() const;

	void set_flip_v(bool p_flip);
	bool is_flipped_v() const;

	void set_region_enabled(bool p_enabled);
	bool is_region_enabled() const;

	void set_region_filter_clip_enabled(bool p_enabled);
	bool is_region_filter_clip_enabled() const;

	void set_region_rect(const Rect2 &p_region_rect);
	Rect2 get_region_rect() const;

	void set_frame(int p_frame);
	int get_frame() const;

	void set_frame_coords(const Vector2i &p_coord);
	Vector2i get_frame_coords() const;

	void set_vframes(int p_amount);
	int get_vframes() const;

	void set_hframes(int p_amount);
	int get_hframes() const;

	Rect2 get_rect() const;
	virtual Rect2 get_anchorable_rect() const override;

	// The outlines of the opaque parts of p_image inside p_rect (pixels, relative to the rect), as the editor's
	// "Create LightOccluder2D Sibling" and create_light_occluder_from_alpha() trace them.
	static Vector<Vector<Vector2>> trace_alpha_outlines(const Ref<Image> &p_image, const Rect2i &p_rect, int p_grow, int p_shrink, float p_epsilon);
	TypedArray<LightOccluder2D> create_light_occluder_from_alpha(float p_epsilon = 2.0, int p_grow = 2, int p_shrink = 0) const;

	Sprite2D();
};
