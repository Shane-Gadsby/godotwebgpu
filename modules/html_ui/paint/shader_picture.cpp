/**************************************************************************/
/*  shader_picture.cpp                                                    */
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

#include "shader_picture.h"

#include "servers/rendering/rendering_server.h"

namespace HtmlUI {

// The live pictures by slot and size. A page builds its display list again for each change (a pointer that moves, a script's parameter), and
// the list it replaces is cleared before the new one is built, so nothing else holds a picture between two builds: the registry does, and
// lets go of what a build did not ask for (html_ui_shader_pictures_end()).
struct PictureEntry {
	Ref<HtmlShaderPicture> picture;
	uint64_t owner = 0;
	uint64_t stamp = 0;
};

static HashMap<uint64_t, PictureEntry> &picture_registry() {
	static HashMap<uint64_t, PictureEntry> registry;
	return registry;
}

static uint64_t picture_generation = 0;

static uint64_t picture_creates = 0;

// By place only: a new size resizes the picture's viewport (HtmlShaderPicture::resize()), where a key with the size in it made a viewport,
// canvas, item and material for every pixel size an animated box passed through (task 720, PNT-22).
static uint64_t picture_key(uint64_t p_slot) {
	return (p_slot * 0x9E3779B97F4A7C15ULL) ^ 0x51C7ULL;
}

uint64_t html_ui_shader_picture_creates() {
	return picture_creates;
}

static Vector2i picture_pixels(const Vector2 &p_css_size, float p_scale) {
	return Vector2i(MAX(1, (int)Math::ceil(p_css_size.x * p_scale)), MAX(1, (int)Math::ceil(p_css_size.y * p_scale)));
}

HtmlShaderPicture::HtmlShaderPicture(uint64_t p_slot, const Vector2 &p_css_size, float p_scale, const MaterialSpec &p_spec, bool p_animated, RID p_parent_viewport) {
	slot = p_slot;
	css_size = p_css_size;
	px = picture_pixels(p_css_size, p_scale);
	RenderingServer *rs = RenderingServer::get_singleton();
	viewport = rs->viewport_create();
	canvas = rs->canvas_create();
	rs->viewport_attach_canvas(viewport, canvas);
	rs->viewport_set_size(viewport, px.x, px.y);
	rs->viewport_set_transparent_background(viewport, true);
	rs->viewport_set_clear_mode(viewport, RSE::VIEWPORT_CLEAR_ALWAYS);
	rs->viewport_set_disable_3d(viewport, true);
	rs->viewport_set_active(viewport, true);
	if (p_parent_viewport.is_valid()) {
		rs->viewport_set_parent_viewport(viewport, p_parent_viewport); // rendered before the page that draws from it
	}
	texture = rs->viewport_get_texture(viewport);
	item = rs->canvas_item_create();
	rs->canvas_item_set_parent(item, canvas);
	// The shader draws the CSS size's rectangle; the item scales it to the picture's pixels.
	rs->canvas_item_set_transform(item, Transform2D().scaled(Vector2((float)px.x / MAX(css_size.x, 0.0001f), (float)px.y / MAX(css_size.y, 0.0001f))));
	rs->canvas_item_add_rect(item, Rect2(Vector2(), css_size), Color(1, 1, 1, 1));
	material = rs->material_create();
	rs->canvas_item_set_material(item, material);
	if (p_spec.material.is_valid() && p_spec.material->get_shader().is_valid()) {
		shader_id = p_spec.material->get_shader()->get_instance_id();
		rs->material_set_shader(material, p_spec.material->get_shader()->get_rid());
	}
	update(p_spec, p_animated);
}

void HtmlShaderPicture::_apply(const MaterialSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_spec.material.is_null() || p_spec.material->get_shader().is_null()) {
		return;
	}
	// The uniforms of the material resource, then the ones CSS and script set over them (as a -godot-material layer gets them).
	HashMap<StringName, Variant> values;
	List<PropertyInfo> uniforms;
	p_spec.material->get_shader()->get_shader_uniform_list(&uniforms);
	for (const PropertyInfo &pi : uniforms) {
		const Variant v = p_spec.material->get_shader_parameter(pi.name);
		if (v.get_type() != Variant::NIL) {
			values[pi.name] = v;
		}
	}
	for (const ShaderParam &sp : p_spec.params) {
		values[sp.name] = sp.value;
	}
	for (const StringName &old : material_params) {
		if (!values.has(old)) {
			rs->material_set_param(material, old, Variant());
		}
	}
	material_params.clear();
	for (const KeyValue<StringName, Variant> &kv : values) {
		Variant v = kv.value;
		if (v.get_type() == Variant::OBJECT) {
			Ref<Resource> res = v;
			v = res.is_valid() ? Variant(res->get_rid()) : Variant();
		}
		rs->material_set_param(material, kv.key, v);
		material_params.push_back(kv.key);
	}
}

// The same place at another size: the viewport changes size and the shader's rectangle is drawn over the new one. The picture draws again
// (its hash is forgotten), the texture's RID is the viewport's and stays.
void HtmlShaderPicture::resize(const Vector2 &p_css_size, float p_scale) {
	const Vector2i now = picture_pixels(p_css_size, p_scale);
	if (now == px && p_css_size == css_size) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	px = now;
	css_size = p_css_size;
	rs->viewport_set_size(viewport, px.x, px.y);
	rs->canvas_item_set_transform(item, Transform2D().scaled(Vector2((float)px.x / MAX(css_size.x, 0.0001f), (float)px.y / MAX(css_size.y, 0.0001f))));
	rs->canvas_item_clear(item);
	rs->canvas_item_add_rect(item, Rect2(Vector2(), css_size), Color(1, 1, 1, 1));
	applied_hash = 0;
}

void HtmlShaderPicture::update(const MaterialSpec &p_spec, bool p_animated) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const uint64_t hash = MAX(p_spec.params_hash, (uint64_t)1);
	if (hash == applied_hash && p_animated == animated) {
		return;
	}
	applied_hash = hash;
	animated = p_animated;
	_apply(p_spec);
	// While something draws from it (a hidden page costs no render) when the shader moves by itself, else once per change.
	rs->viewport_set_update_mode(viewport, animated ? RSE::VIEWPORT_UPDATE_WHEN_VISIBLE : RSE::VIEWPORT_UPDATE_ONCE);
}

HtmlShaderPicture::~HtmlShaderPicture() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	rs->free_rid(item);
	rs->free_rid(material);
	rs->free_rid(canvas);
	rs->free_rid(viewport);
}

Ref<Texture2D> html_ui_shader_picture(uint64_t p_owner, uint64_t p_slot, const Vector2 &p_css_size, float p_scale, const MaterialSpec &p_spec, bool p_animated, RID p_parent_viewport) {
	if (p_spec.material.is_null() || p_spec.material->get_shader().is_null() || p_css_size.x <= 0.0f || p_css_size.y <= 0.0f || !RenderingServer::get_singleton()) {
		return Ref<Texture2D>();
	}
	const Vector2i px = picture_pixels(p_css_size, p_scale);
	if (px.x > 8192 || px.y > 8192) {
		return Ref<Texture2D>();
	}
	const uint64_t key = picture_key(p_owner * 0xD6E8FEB86659FD93ULL + p_slot);
	HashMap<uint64_t, PictureEntry> &registry = picture_registry();
	HashMap<uint64_t, PictureEntry>::Iterator it = registry.find(key);
	// Another shader in the same place (the stylesheet changed) is a picture of its own.
	if (it && it->value.picture.is_valid() && it->value.picture->get_shader_id() == (uint64_t)p_spec.material->get_shader()->get_instance_id()) {
		it->value.stamp = picture_generation;
		it->value.picture->resize(p_css_size, p_scale);
		it->value.picture->update(p_spec, p_animated);
		return Ref<Texture2D>(it->value.picture);
	}
	picture_creates++;
	PictureEntry entry;
	entry.picture.instantiate(p_slot, p_css_size, p_scale, p_spec, p_animated, p_parent_viewport);
	entry.owner = p_owner;
	entry.stamp = picture_generation;
	registry[key] = entry;
	return Ref<Texture2D>(entry.picture);
}

void html_ui_shader_pictures_begin() {
	picture_generation++;
}

void html_ui_shader_pictures_end(uint64_t p_owner) {
	HashMap<uint64_t, PictureEntry> &registry = picture_registry();
	LocalVector<uint64_t> gone;
	for (const KeyValue<uint64_t, PictureEntry> &kv : registry) {
		if (kv.value.owner == p_owner && kv.value.stamp != picture_generation) {
			gone.push_back(kv.key);
		}
	}
	for (uint64_t key : gone) {
		registry.erase(key);
	}
}

void html_ui_shader_pictures_release(uint64_t p_owner) {
	html_ui_shader_pictures_begin();
	html_ui_shader_pictures_end(p_owner);
}

void html_ui_shader_pictures_clear() {
	picture_registry().clear();
}

} // namespace HtmlUI
