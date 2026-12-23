/**************************************************************************/
/*  image_atlas.cpp                                                       */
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

#include "image_atlas.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "scene/resources/image_texture.h"

namespace HtmlUI {
namespace ImageAtlas {

namespace {

struct Page {
	Ref<Image> image;
	Ref<ImageTexture> texture;
	int cursor_x = 0;
	int shelf_y = 0;
	int shelf_h = 0;
	bool dirty = false;

	// A p_w x p_h slot (padding included) on the current shelf, else on a new one.
	bool allocate(int p_w, int p_h, Vector2i &r_at) {
		if (cursor_x + p_w <= PAGE_SIDE && shelf_y + MAX(shelf_h, p_h) <= PAGE_SIDE) {
			r_at = Vector2i(cursor_x, shelf_y);
			cursor_x += p_w;
			shelf_h = MAX(shelf_h, p_h);
			return true;
		}
		const int next_y = shelf_y + shelf_h;
		if (p_w <= PAGE_SIDE && next_y + p_h <= PAGE_SIDE) {
			shelf_y = next_y;
			shelf_h = p_h;
			cursor_x = p_w;
			r_at = Vector2i(0, shelf_y);
			return true;
		}
		return false;
	}
};

struct State {
	LocalVector<Page *> pages;
	int uploads = 0;
};

State &state() {
	static State s;
	return s;
}

} // namespace

bool enabled() {
	static int env = -2; // (an int, not a Ref: nothing here is kept in a static)
	if (env == -2) {
		env = -1;
#ifdef DEBUG_ENABLED // An A/B switch for tests: a release template never reads the environment (task 743).
		const String v = OS::get_singleton()->get_environment("GODOT_HTML_UI_ATLAS");
		env = v.is_empty() ? -1 : (v == "0" ? 0 : 1);
#endif
	}
	if (env >= 0) {
		return env == 1;
	}
	return ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/images/atlas") && (bool)GLOBAL_GET("html_ui/images/atlas");
}

Ref<Texture2D> add(const Ref<Image> &p_image) {
	if (!enabled() || p_image.is_null() || p_image->is_empty()) {
		return Ref<Texture2D>();
	}
	const int w = p_image->get_width(), h = p_image->get_height();
	if (w > MAX_SIDE || h > MAX_SIDE) {
		return Ref<Texture2D>();
	}
	Ref<Image> src = p_image;
	if (src->is_compressed() || src->get_format() != Image::FORMAT_RGBA8 || src->has_mipmaps()) {
		src = src->duplicate();
		src->clear_mipmaps();
		if (src->is_compressed()) {
			src->decompress();
		}
		src->convert(Image::FORMAT_RGBA8);
	}
	if (src->is_empty() || src->get_format() != Image::FORMAT_RGBA8) {
		return Ref<Texture2D>();
	}
	State &s = state();
	Page *page = nullptr;
	Vector2i at;
	for (Page *p : s.pages) {
		if (p->allocate(w + 2, h + 2, at)) {
			page = p;
			break;
		}
	}
	if (!page) {
		page = memnew(Page);
		page->image = Image::create_empty(PAGE_SIDE, PAGE_SIDE, false, Image::FORMAT_RGBA8);
		page->texture = ImageTexture::create_from_image(page->image);
		s.pages.push_back(page);
		print_verbose(vformat("HtmlView: image atlas page %d.", (int)s.pages.size()));
		if (!page->allocate(w + 2, h + 2, at)) {
			return Ref<Texture2D>();
		}
	}
	// The picture, and its edge pixels repeated one pixel around it.
	Image &dst = *page->image.ptr();
	dst.blit_rect(src, Rect2i(0, 0, w, h), at + Vector2i(1, 1));
	dst.blit_rect(src, Rect2i(0, 0, w, 1), at + Vector2i(1, 0)); // top
	dst.blit_rect(src, Rect2i(0, h - 1, w, 1), at + Vector2i(1, h + 1)); // bottom
	dst.blit_rect(src, Rect2i(0, 0, 1, h), at + Vector2i(0, 1)); // left
	dst.blit_rect(src, Rect2i(w - 1, 0, 1, h), at + Vector2i(w + 1, 1)); // right
	dst.blit_rect(src, Rect2i(0, 0, 1, 1), at); // corners
	dst.blit_rect(src, Rect2i(w - 1, 0, 1, 1), at + Vector2i(w + 1, 0));
	dst.blit_rect(src, Rect2i(0, h - 1, 1, 1), at + Vector2i(0, h + 1));
	dst.blit_rect(src, Rect2i(w - 1, h - 1, 1, 1), at + Vector2i(w + 1, h + 1));
	page->dirty = true;
	Ref<AtlasTexture> atlas;
	atlas.instantiate();
	atlas->set_atlas(page->texture);
	atlas->set_region(Rect2(at.x + 1, at.y + 1, w, h));
	return atlas;
}

void flush() {
	State &s = state();
	for (Page *p : s.pages) {
		if (p->dirty) {
			p->texture->update(p->image);
			p->dirty = false;
			s.uploads++;
		}
	}
}

Ref<Texture2D> make_whole(const Ref<Texture2D> &p_atlas_texture) {
	const AtlasTexture *at = Object::cast_to<AtlasTexture>(p_atlas_texture.ptr());
	if (!at) {
		return p_atlas_texture;
	}
	for (Page *p : state().pages) {
		if (p->texture == at->get_atlas()) {
			const Rect2 r = at->get_region();
			return ImageTexture::create_from_image(p->image->get_region(Rect2i(r.position, r.size)));
		}
	}
	return Ref<Texture2D>();
}

void clear() {
	State &s = state();
	for (Page *p : s.pages) {
		memdelete(p);
	}
	s.pages.clear();
	s.uploads = 0;
}

int page_count() {
	return (int)state().pages.size();
}

int upload_count() {
	return state().uploads;
}

Ref<Image> page_image(int p_index) {
	State &s = state();
	ERR_FAIL_INDEX_V(p_index, (int)s.pages.size(), Ref<Image>());
	return s.pages[p_index]->image;
}

} // namespace ImageAtlas
} // namespace HtmlUI
