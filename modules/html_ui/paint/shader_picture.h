/**************************************************************************/
/*  shader_picture.h                                                      */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/texture.h"

namespace HtmlUI {

// A shader() drawn into a viewport of its own, which a picture-only part of the page (mask-image, border-image-source) samples like any
// image: those draw their pixels from a texture, and a canvas_item shader has none until it is drawn. The picture is a Texture2D over the
// viewport's texture, so everything that takes an image takes it. It renders once per change of what it draws (an uniform, a new size), or
// every frame while its shader reads TIME, and only while something draws from it.
class HtmlShaderPicture : public Texture2D {
	GDCLASS(HtmlShaderPicture, Texture2D);

	RID viewport;
	RID canvas;
	RID item;
	RID material;
	RID texture;
	Vector2i px;
	Vector2 css_size;
	uint64_t slot = 0;
	uint64_t shader_id = 0;
	uint64_t applied_hash = 0;
	bool animated = false;
	LocalVector<StringName> material_params;

	void _apply(const MaterialSpec &p_spec);

protected:
	static void _bind_methods() {}

public:
	int get_width() const override { return px.x; }
	int get_height() const override { return px.y; }
	RID get_rid() const override { return texture; }
	bool has_alpha() const override { return true; }
	uint64_t get_shader_id() const { return shader_id; }

	// What the picture draws now (a spec the display list built): the uniforms are set, and it renders again when they changed.
	void update(const MaterialSpec &p_spec, bool p_animated);
	// The same place at another size (see html_ui_shader_picture()).
	void resize(const Vector2 &p_css_size, float p_scale);

	HtmlShaderPicture(uint64_t p_slot, const Vector2 &p_css_size, float p_scale, const MaterialSpec &p_spec, bool p_animated, RID p_parent_viewport);
	~HtmlShaderPicture();
};

// The picture of `p_spec` over p_css_size CSS px at p_scale device pixels per px (null when its shader is not there). One picture serves
// each p_slot (the caller's identity for the place the picture is for: the element and the role) of p_owner (the page) and size, so the next
// build of a page finds the same picture and updates it, instead of making a viewport every time the pointer moves. A build brackets its
// requests with html_ui_shader_pictures_begin() and html_ui_shader_pictures_end(owner), which lets go of the pictures it did not ask for.
Ref<Texture2D> html_ui_shader_picture(uint64_t p_owner, uint64_t p_slot, const Vector2 &p_css_size, float p_scale, const MaterialSpec &p_spec, bool p_animated, RID p_parent_viewport);
void html_ui_shader_pictures_begin();
// How many pictures (viewports) were made in this process: a box whose size animates makes one, not one for each size it passes through.
uint64_t html_ui_shader_picture_creates();
void html_ui_shader_pictures_end(uint64_t p_owner);
// A page that is going away lets go of all of its pictures; the module lets go of every one at exit.
void html_ui_shader_pictures_release(uint64_t p_owner);
void html_ui_shader_pictures_clear();

} // namespace HtmlUI
