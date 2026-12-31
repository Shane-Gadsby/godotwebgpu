/**************************************************************************/
/*  display_list_builder.cpp                                              */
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

#include "display_list_builder.h"

#include "../dom/html_limits.h"
#include "../layout/image_source.h"
#include "../layout/layout_frame.h"
#include "../layout/media_provider.h"
#include "../layout/native_check.h"
#include "../layout/text_range_rects.h"
#include "../layout/transform_context.h"
#include "../view/form_controls.h"
#include "canvas_painter.h"
#include "clip_geometry.h"
#include "css_shader.h"
#include "element_draw.h"
#include "filter_effects.h"
#include "image_atlas.h"
#include "image_decode.h"
#include "projection_layer.h"
#include "shader_picture.h"
#include "svg_raster.h"
#include "text_fx_frame.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_importer.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/texture.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

// The style a find match of an element's text takes from ::search-text (and ::search-text:current for the current one, which falls back to it).
static const ComputedStyle *find_pseudo_style(const StyleResult *p_styles, NodeId p_node, bool p_current, bool p_background) {
	if (!p_styles || p_node == INVALID_NODE) {
		return nullptr;
	}
	if (p_current) {
		const ComputedStyle *current = p_styles->get_pseudo(p_node, PSEUDO_ELEMENT_SEARCH_TEXT_CURRENT);
		if (current && (p_background ? current->background_color.a > 0.0f : true)) {
			return current;
		}
	}
	return p_styles->get_pseudo(p_node, PSEUDO_ELEMENT_SEARCH_TEXT);
}

Color find_match_background(const StyleResult *p_styles, NodeId p_node, bool p_current) {
	const ComputedStyle *s = find_pseudo_style(p_styles, p_node, p_current, true);
	if (s && s->background_color.a > 0.0f) {
		return s->background_color;
	}
	return p_current ? FIND_CURRENT_COLOR : FIND_MATCH_COLOR;
}

bool find_match_color(const Dom &p_dom, const StyleResult *p_styles, NodeId p_node, bool p_current, Color &r_color) {
	const ComputedStyle *s = find_pseudo_style(p_styles, p_node, p_current, false);
	const ComputedStyle *plain = p_styles && p_node != INVALID_NODE ? p_styles->get_pseudo(p_node, PSEUDO_ELEMENT_SEARCH_TEXT) : nullptr;
	if (!s) {
		return false;
	}
	// The pseudo-element inherits the element's colour, so a colour counts only when it is not the element's own.
	const ComputedStyle *own = p_styles->get(p_dom, p_node);
	if (own && s->color == own->color && (!plain || plain == s || plain->color == own->color)) {
		return false;
	}
	r_color = s->color;
	return true;
}

bool RoundedRect::is_rounded() const {
	for (int i = 0; i < 4; i++) {
		if (radii[i].x > 0.0f && radii[i].y > 0.0f) {
			return true;
		}
	}
	return false;
}

// ---- Images ----

static HashMap<String, Ref<Texture2D>> &image_cache() {
	static HashMap<String, Ref<Texture2D>> cache;
	return cache;
}

// Images refused on their header's size, by path or data URL: the declared size, so a raised limit can let them through later
// without the file being read again and again.
static HashMap<String, Vector2i> &oversized_images() {
	static HashMap<String, Vector2i> sizes;
	return sizes;
}

namespace {
struct ImageMeta {
	uint64_t used = 0; // the use clock at the last look-up
	uint64_t signature = 0; // what the file was when it was loaded (modified times and length), 0 when there was none
	uint64_t checked = 0; // OS ticks (msec) of the last look at the file
	bool file = false; // a file, watched for changes (a data: URL is not)
};
} // namespace

static HashMap<String, ImageMeta> &image_meta() {
	static HashMap<String, ImageMeta> meta;
	return meta;
}

static uint64_t image_use_clock = 0;
static int64_t image_budget_override = -1; // bytes; below zero: the project setting
static uint64_t image_recheck_msec = 1000;
static uint64_t image_sweep_at = 0;

// Paths whose file changed since they were loaded: the resource loader may still hold the old picture for them.
static HashSet<String> &fresh_images() {
	static HashSet<String> paths;
	return paths;
}

static HashMap<String, Ref<Texture2D>> &region_cache();
static HashMap<String, Ref<Texture2D>> &atlas_cache();
static HashMap<uint64_t, Ref<ImageTexture>> &mask_border_cache();
static HashMap<String, Ref<StyleBox>> &stylebox_cache();
static HashMap<String, Ref<ShaderMaterial>> &material_cache();

void html_ui_clear_image_cache() {
	svg_clear_files();
	svg_cache_clear();
	ImageDecode::clear();
	image_cache().clear();
	atlas_cache().clear();
	ImageAtlas::clear();
	oversized_images().clear();
	image_meta().clear();
	fresh_images().clear();
	image_budget_override = -1;
	image_recheck_msec = 1000;
	image_sweep_at = 0;
	stylebox_cache().clear();
	material_cache().clear();
	region_cache().clear();
	mask_border_cache().clear();
}

// The urls html_ui_register_image() made up (input glyphs): not files, so no gate applies to them.
static HashSet<String> &registered_image_urls() {
	static HashSet<String> urls;
	return urls;
}

void html_ui_register_image(const String &p_url, const Ref<Texture2D> &p_texture) {
	if (p_texture.is_null()) {
		image_cache().erase(p_url);
		image_meta().erase(p_url);
		registered_image_urls().erase(p_url);
	} else {
		image_cache()[p_url] = p_texture;
		registered_image_urls().insert(p_url);
	}
}

// ---- Cache bookkeeping ----
// The image cache keeps a picture for the life of the process unless it is told otherwise (task 617): a file that changes on disk
// (a save thumbnail in user://, an avatar, mod art, an edit in the editor) is loaded again, a picture that was missing is tried again
// when the file turns up, a picture that no view draws any more is dropped once the cache is over its byte budget (least recently
// used first), and the script can name one to be loaded again (HtmlView.reload_image()). A picture a view draws is never dropped: its
// display list holds a reference to the texture (cur_textures()), so the cache is the only holder of the ones that can go.
static uint64_t image_file_signature(const String &p_path) {
	uint64_t sig = FileAccess::get_modified_time(p_path);
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_valid()) {
		sig = sig * 1000003ULL + f->get_length();
	}
	if (p_path.begins_with("res://")) {
		// An imported picture: what the game loads is the imported file, which the importer rewrites.
		const String imported = ResourceFormatImporter::get_singleton()->get_internal_resource_path(p_path);
		if (!imported.is_empty() && imported != p_path) {
			sig = sig * 1000003ULL + FileAccess::get_modified_time(imported);
			Ref<FileAccess> g = FileAccess::open(imported, FileAccess::READ);
			if (g.is_valid()) {
				sig = sig * 1000003ULL + g->get_length();
			}
		}
	}
	return sig;
}

// A file is about to be read: what it is now is what the cached picture will show.
static void image_begin_load(const String &p_path) {
	ImageMeta &m = image_meta()[p_path];
	m.used = ++image_use_clock;
	m.file = true;
	m.signature = image_file_signature(p_path);
	m.checked = OS::get_singleton()->get_ticks_msec();
}

static void image_touch(const String &p_key) {
	ImageMeta &m = image_meta()[p_key];
	m.used = ++image_use_clock;
}

static void image_drop(const String &p_key) {
	image_cache().erase(p_key);
	atlas_cache().erase(p_key);
	oversized_images().erase(p_key);
	image_meta().erase(p_key);
}

// Whether the file of a cached picture is not the one that was read, looking at most once in image_recheck_msec.
static bool image_changed_on_disk(const String &p_path) {
	ImageMeta *m = image_meta().getptr(p_path);
	if (!m || !m->file || image_recheck_msec == UINT64_MAX) {
		return false;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (m->checked != 0 && now - m->checked < image_recheck_msec) {
		return false;
	}
	m->checked = now;
	return image_file_signature(p_path) != m->signature;
}

void html_ui_forget_image(const String &p_key) {
	if (p_key.is_empty() || registered_image_urls().has(p_key)) {
		return; // (a glyph registered by the view is not a file)
	}
	const ImageMeta *known = image_meta().getptr(p_key);
	const bool file = known && known->file;
	image_drop(p_key);
	if (file) {
		fresh_images().insert(p_key);
	}
	ImageDecode::note_invalidated(p_key);
}

static bool take_fresh_image(const String &p_path) {
	return fresh_images().erase(p_path);
}

static uint64_t image_cache_budget() {
	if (image_budget_override >= 0) {
		return (uint64_t)image_budget_override;
	}
	const int64_t mb = ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/images/cache_megabytes") ? (int64_t)GLOBAL_GET("html_ui/images/cache_megabytes") : 64;
	return (uint64_t)MAX((int64_t)0, mb) * 1024ULL * 1024ULL;
}

static uint64_t image_texture_bytes(const Ref<Texture2D> &p_texture) {
	return p_texture.is_valid() ? (uint64_t)MAX(0, p_texture->get_width()) * (uint64_t)MAX(0, p_texture->get_height()) * 4ULL : 0;
}

namespace {
struct EvictCandidate {
	String key;
	uint64_t used = 0;
	uint64_t bytes = 0;
	bool operator<(const EvictCandidate &p_other) const { return used < p_other.used; }
};
} // namespace

// Drops pictures nothing draws, least recently used first, until the cache is within its byte budget. A picture something holds (a
// view's display list) stays whatever the budget: the cache is not the one keeping it alive.
static void enforce_image_budget() {
	const uint64_t budget = image_cache_budget();
	uint64_t total = 0;
	LocalVector<EvictCandidate> candidates;
	for (const KeyValue<String, Ref<Texture2D>> &kv : image_cache()) {
		if (kv.value.is_null()) {
			continue;
		}
		const uint64_t bytes = image_texture_bytes(kv.value);
		total += bytes;
		if (kv.value->get_reference_count() == 1 && !registered_image_urls().has(kv.key)) {
			EvictCandidate c;
			c.key = kv.key;
			c.bytes = bytes;
			const ImageMeta *m = image_meta().getptr(kv.key);
			c.used = m ? m->used : 0;
			candidates.push_back(c);
		}
	}
	if (total <= budget) {
		return;
	}
	candidates.sort();
	for (const EvictCandidate &c : candidates) {
		if (total <= budget) {
			break;
		}
		image_cache().erase(c.key);
		image_meta().erase(c.key);
		total -= c.bytes;
	}
}

void html_ui_images_refresh(uint64_t p_now_usec) {
	if (image_recheck_msec == UINT64_MAX) {
		return;
	}
	const uint64_t now = p_now_usec ? p_now_usec / 1000 : OS::get_singleton()->get_ticks_msec();
	if (now - image_sweep_at < image_recheck_msec / 4) {
		return;
	}
	image_sweep_at = now;
	// The files that are due a look, a few at a time: a game with hundreds of pictures does not stat them all in one frame.
	static constexpr int MAX_LOOKS = 32;
	LocalVector<String> due;
	for (const KeyValue<String, ImageMeta> &kv : image_meta()) {
		if (kv.value.file && (kv.value.checked == 0 || now - kv.value.checked >= image_recheck_msec) && !ImageDecode::is_pending(kv.key)) {
			due.push_back(kv.key);
			if ((int)due.size() >= MAX_LOOKS) {
				break;
			}
		}
	}
	for (const String &key : due) {
		if (image_changed_on_disk(key)) {
			html_ui_forget_image(key);
		}
	}
}

void html_ui_set_image_cache_budget(int64_t p_bytes) {
	image_budget_override = p_bytes;
}

void html_ui_set_image_recheck_msec(int64_t p_msec) {
	image_recheck_msec = p_msec < 0 ? UINT64_MAX : (uint64_t)p_msec;
}

void html_ui_image_cache_stats(int &r_pictures, uint64_t &r_bytes) {
	r_pictures = 0;
	r_bytes = 0;
	for (const KeyValue<String, Ref<Texture2D>> &kv : image_cache()) {
		if (kv.value.is_valid()) {
			r_pictures++;
			r_bytes += image_texture_bytes(kv.value);
		}
	}
}

bool html_ui_image_is_cached(const String &p_key) {
	return image_cache().has(p_key) || atlas_cache().has(p_key);
}

static String resolve_url(const String &p_url, const String &p_base_path) {
	String url = p_url.strip_edges();
	if (url.is_empty() || url.begins_with("data:") || is_web_address(url)) {
		return String();
	}
	if (url.contains("://") || url.begins_with("/")) {
		return url;
	}
	if (p_base_path.is_empty()) {
		return url;
	}
	return p_base_path.get_base_dir().path_join(url).simplify_path();
}

// The pictures that were placed in an atlas page (paint/image_atlas.h), by key: an AtlasTexture of the region.
static HashMap<String, Ref<Texture2D>> &atlas_cache() {
	static HashMap<String, Ref<Texture2D>> cache;
	return cache;
}

static void store_decoded_image(const String &p_key, const Ref<Texture2D> &p_resource, const Ref<Image> &p_image) {
	Ref<Texture2D> tex = p_resource;
	Ref<Image> image = p_image;
	if (tex.is_valid() && image.is_null() && ImageAtlas::enabled() && tex->get_width() <= ImageAtlas::MAX_SIDE && tex->get_height() <= ImageAtlas::MAX_SIDE) {
		// An imported picture (the usual one in a game) that is small enough: its pixels, if the importer kept them uncompressed.
		Ref<Image> pixels = tex->get_image();
		if (pixels.is_valid() && !pixels->is_empty() && !pixels->is_compressed()) {
			image = pixels;
		}
	}
	if (image.is_valid()) {
		Ref<Texture2D> placed = ImageAtlas::add(image);
		if (placed.is_valid()) {
			atlas_cache()[p_key] = placed;
			image_touch(p_key);
			return;
		}
		if (tex.is_null()) {
			tex = ImageTexture::create_from_image(image);
		}
	}
	image_cache()[p_key] = tex; // (a failed decode is cached as null: the file is not read again, until the file changes)
	image_touch(p_key);
	enforce_image_budget();
}

// The cached picture for a key: a texture of its own, or (for a caller that can draw a region of a page) the region of the atlas it
// was placed in; a caller that cannot is given a texture of its own, made from the page and kept.
static bool cached_image(const String &p_key, bool p_atlas_ok, Ref<Texture2D> &r_texture) {
	HashMap<String, Ref<Texture2D>> &cache = image_cache();
	HashMap<String, Ref<Texture2D>>::Iterator it = cache.find(p_key);
	if (it) {
		r_texture = it->value;
		image_touch(p_key);
		return true;
	}
	HashMap<String, Ref<Texture2D>>::Iterator at = atlas_cache().find(p_key);
	if (!at) {
		return false;
	}
	image_touch(p_key);
	if (p_atlas_ok) {
		r_texture = at->value;
		return true;
	}
	r_texture = ImageAtlas::make_whole(at->value);
	cache[p_key] = r_texture;
	enforce_image_budget();
	return true;
}

// Whether a decode job for p_key is on its way. Asynchronous: the caller answers "pending". Synchronous: it is waited for and
// taken into the cache now, and the caller looks again.
static bool image_job_pending(const String &p_key, bool &r_pending) {
	if (!ImageDecode::is_pending(p_key)) {
		return false;
	}
	if (ImageDecodeScope::is_async()) {
		ImageDecodeScope::note_pending(p_key);
		r_pending = true;
		return true;
	}
	ImageDecode::wait_for(p_key);
	return false;
}

static Ref<Texture2D> load_image_impl(const String &p_url, const String &p_base_path, const ResourceGate *p_gate, bool &r_pending, bool p_atlas_ok);

Ref<Texture2D> html_ui_load_image(const String &p_url, const String &p_base_path, const ResourceGate *p_gate, ImageState *r_state, bool p_atlas_ok) {
	bool pending = false;
	ImageDecode::set_store(store_decoded_image);
	Ref<Texture2D> tex = load_image_impl(p_url, p_base_path, p_gate, pending, p_atlas_ok);
	if (r_state) {
		*r_state = tex.is_valid() ? IMAGE_READY : (pending ? IMAGE_PENDING : IMAGE_FAILED);
	}
	return tex;
}

static Ref<Texture2D> load_image_impl(const String &p_url, const String &p_base_path, const ResourceGate *p_gate, bool &r_pending, bool p_atlas_ok) {
	if (p_url.strip_edges().to_lower().begins_with("data:image/")) {
		// An image written into the URL: decoded once, cached under the URL, no path to check.
		const String key = p_url.strip_edges();
		HashMap<String, Ref<Texture2D>> &cache = image_cache();
		Ref<Texture2D> cached;
		if (cached_image(key, p_atlas_ok, cached)) {
			if (p_gate && cached.is_valid() && !p_gate->image_size_ok(String("data:image"), cached->get_width(), cached->get_height())) {
				return Ref<Texture2D>();
			}
			return cached;
		}
		if (p_gate) {
			if (Vector2i *known = oversized_images().getptr(key)) { // refused on its header before, not decoded again
				if (!p_gate->image_size_ok(String("data:image"), known->x, known->y)) {
					return Ref<Texture2D>();
				}
				oversized_images().erase(key); // the limit was raised since
			}
		}
		if (image_job_pending(key, r_pending)) {
			return Ref<Texture2D>();
		}
		if (cached_image(key, p_atlas_ok, cached)) {
			return load_image_impl(p_url, p_base_path, p_gate, r_pending, p_atlas_ok); // a job that was waited for: its result is cached now
		}
		String mime;
		Vector<uint8_t> bytes;
		Ref<Texture2D> tex;
		if (html_ui_decode_data_url(key, mime, bytes)) {
			// The header's size is checked before anything is decoded: a few hundred bytes can declare gigapixels.
			if (p_gate) {
				Vector2i declared;
				if (!p_gate->image_data_header_ok(String("data:image"), bytes.ptr(), bytes.size(), &declared)) {
					oversized_images()[key] = declared;
					return Ref<Texture2D>();
				}
			}
			if (ImageDecodeScope::is_async()) {
				ImageDecode::start_data(key, mime, bytes); // decoded off the main thread: the picture is pending until it arrives
				ImageDecodeScope::note_pending(key);
				r_pending = true;
				return Ref<Texture2D>();
			}
			Ref<Image> img;
			img.instantiate();
			Error err = ERR_FILE_UNRECOGNIZED;
			if (mime == "image/png") {
				err = img->load_png_from_buffer(bytes);
			} else if (mime == "image/jpeg" || mime == "image/jpg") {
				err = img->load_jpg_from_buffer(bytes);
			} else if (mime == "image/webp") {
				err = img->load_webp_from_buffer(bytes);
			} else if (mime == "image/bmp") {
				err = img->load_bmp_from_buffer(bytes);
			}
			if (err == OK && !img->is_empty()) {
				tex = ImageTexture::create_from_image(img);
			}
		}
		cache[key] = tex;
		image_touch(key);
		enforce_image_budget();
		if (p_gate && tex.is_valid() && !p_gate->image_size_ok(String("data:image"), tex->get_width(), tex->get_height())) {
			return Ref<Texture2D>();
		}
		return tex;
	}
	const String path = resolve_url(p_url, p_base_path);
	if (path.is_empty()) {
		return Ref<Texture2D>();
	}
	if (p_gate && !registered_image_urls().has(path)) {
		// The gate runs before the cache: another view may have loaded the file, which does not make it this view's to read.
		if (!p_gate->allows_path(path)) {
			p_gate->warn_once("path:" + path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", path));
			return Ref<Texture2D>();
		}
		if (!p_gate->allows_file_kind(ResourceGate::FILE_IMAGE, path)) {
			return Ref<Texture2D>(); // a sandboxed page decodes plain image files only, never a Godot resource
		}
		if (!p_gate->count_image(path)) {
			return Ref<Texture2D>();
		}
	}
	if (!registered_image_urls().has(path) && !ImageDecode::is_pending(path) && image_changed_on_disk(path)) {
		html_ui_forget_image(path); // the file is not the one that was read: it is read again below
	}
	if (p_gate) {
		if (Vector2i *known = oversized_images().getptr(path)) {
			if (!p_gate->image_size_ok(path, known->x, known->y)) {
				return Ref<Texture2D>();
			}
			oversized_images().erase(path); // the limit was raised since
		}
	}
	HashMap<String, Ref<Texture2D>> &cache = image_cache();
	Ref<Texture2D> cached;
	if (cached_image(path, p_atlas_ok, cached)) {
		if (p_gate && cached.is_valid() && !p_gate->image_size_ok(path, cached->get_width(), cached->get_height())) {
			return Ref<Texture2D>();
		}
		return cached;
	}
	if (image_job_pending(path, r_pending)) {
		return Ref<Texture2D>();
	}
	if (cached_image(path, p_atlas_ok, cached)) {
		return load_image_impl(p_url, p_base_path, p_gate, r_pending, p_atlas_ok); // a job that was waited for: its result is cached now
	}
	if (p_gate && !registered_image_urls().has(path)) {
		// Before the decoder sees it: the size the file's header declares. (An imported texture has no source file to read in
		// an export, and is the game's own: it is checked once loaded.)
		Vector2i declared;
		if (!p_gate->image_file_header_ok(path, &declared)) {
			oversized_images()[path] = declared;
			image_begin_load(path); // (looked at again: a file replaced by a smaller picture is let through)
			return Ref<Texture2D>();
		}
	}
	if (ImageDecodeScope::is_async() && !registered_image_urls().has(path)) {
		if (!ResourceLoader::exists(path) && !FileAccess::exists(path)) {
			image_begin_load(path); // (looked at again: the file may turn up)
			cache[path] = Ref<Texture2D>(); // nothing to wait for: it is broken at once
			return Ref<Texture2D>();
		}
		image_begin_load(path);
		ImageDecode::start_file(path, path, p_gate && p_gate->is_sandboxed(), take_fresh_image(path));
		ImageDecodeScope::note_pending(path);
		r_pending = true;
		return Ref<Texture2D>();
	}
	Ref<Texture2D> tex;
	image_begin_load(path);
	const bool plain = p_gate && p_gate->is_sandboxed() && !registered_image_urls().has(path);
	const bool fresh = take_fresh_image(path);
	if (!plain && ResourceLoader::exists(path)) {
		tex = ResourceLoader::load(path, "Texture2D", fresh ? ResourceLoader::CACHE_MODE_IGNORE : ResourceLoader::CACHE_MODE_REUSE);
	}
	if (tex.is_null()) {
		// Unimported image files next to the document (or no resource loader for the path): read the bytes directly.
		// (A sandboxed page gets only this: ImageLoader reads the file by its extension and never runs anything in it.)
		Ref<Image> img = plain ? ImageDecode::load_plain(path) : Image::load_from_file(path);
		if (img.is_valid() && !img->is_empty()) {
			tex = ImageTexture::create_from_image(img);
		}
	}
	cache[path] = tex; // A failed load is cached as null so a missing file does not hit the disk every repaint (it is looked at again when the file changes).
	enforce_image_budget();
	if (p_gate && tex.is_valid() && !p_gate->image_size_ok(path, tex->get_width(), tex->get_height())) {
		return Ref<Texture2D>();
	}
	return tex;
}

// -godot-stylebox and -godot-material name any Resource of the class, shader code included: a sandboxed page may not, and
// otherwise the path must be inside an allowed root.
static bool gate_allows_resource(const ResourceGate *p_gate, const String &p_path) {
	if (p_path.is_empty()) {
		return true;
	}
	if (!p_gate->allows_godot_resources()) {
		p_gate->warn_once("godot_res", "HtmlView: -godot-stylebox and -godot-material are off for a sandboxed page.");
		return false;
	}
	if (!p_gate->allows_path(p_path)) {
		p_gate->warn_once("path:" + p_path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", p_path));
		return false;
	}
	return true;
}

// StyleBox and ShaderMaterial resources named by -godot-stylebox / -godot-material, cached like images (a failed load is null).
template <typename T>
static Ref<T> load_resource_cached(HashMap<String, Ref<T>> &r_cache, const String &p_path, const char *p_type) {
	typename HashMap<String, Ref<T>>::Iterator it = r_cache.find(p_path);
	if (it) {
		return it->value;
	}
	Ref<T> res;
	if (!p_path.is_empty() && ResourceLoader::exists(p_path)) {
		res = ResourceLoader::load(p_path, p_type);
	}
	r_cache[p_path] = res;
	return res;
}

static HashMap<String, Ref<StyleBox>> &stylebox_cache() {
	static HashMap<String, Ref<StyleBox>> cache;
	return cache;
}

static HashMap<String, Ref<ShaderMaterial>> &material_cache() {
	static HashMap<String, Ref<ShaderMaterial>> cache;
	return cache;
}

static uint64_t stylebox_serial = 0;

uint64_t html_ui_stylebox_serial() {
	return stylebox_serial;
}

void html_ui_stylebox_touched() {
	stylebox_serial++;
}

Ref<StyleBox> html_ui_load_stylebox(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	if (p_gate && !gate_allows_resource(p_gate, resolve_url(p_url, p_base_path))) {
		return Ref<StyleBox>();
	}
	return load_resource_cached(stylebox_cache(), resolve_url(p_url, p_base_path), "StyleBox");
}

Ref<ShaderMaterial> html_ui_load_material(const String &p_url, const String &p_base_path, const ResourceGate *p_gate) {
	if (p_gate && !gate_allows_resource(p_gate, resolve_url(p_url, p_base_path))) {
		return Ref<ShaderMaterial>();
	}
	return load_resource_cached(material_cache(), resolve_url(p_url, p_base_path), "ShaderMaterial");
}

// A texture holding just p_region (in the pixels of p_texture's own size), for drawing a scaled piece of an image without the
// neighbouring pixels leaking in: a sampler reads a bilinear footprint, and at the edge of a sub-rectangle of a bigger texture that
// footprint holds pixels of the next piece. A texture of its own clamps to its edge instead, which is what Chrome does (Skia's strict
// source rectangle). Made once per piece and kept (the display list holds a reference as long as it draws it).
static HashMap<String, Ref<Texture2D>> &region_cache() {
	static HashMap<String, Ref<Texture2D>> cache;
	return cache;
}

// The pictures mask box images are drawn into (see box_image_mask_layer()), by what they were made of.
static HashMap<uint64_t, Ref<ImageTexture>> &mask_border_cache() {
	static HashMap<uint64_t, Ref<ImageTexture>> cache;
	return cache;
}

Ref<Texture2D> html_ui_region_texture(const Ref<Texture2D> &p_texture, const Rect2 &p_region) {
	if (p_texture.is_null()) {
		return Ref<Texture2D>();
	}
	const Rect2i r(Vector2i(Math::round(p_region.position.x), Math::round(p_region.position.y)), Vector2i(Math::round(p_region.size.x), Math::round(p_region.size.y)));
	if (r.size.x <= 0 || r.size.y <= 0) {
		return Ref<Texture2D>();
	}
	const String key = vformat("%d:%d,%d,%d,%d", (int64_t)p_texture->get_instance_id(), r.position.x, r.position.y, r.size.x, r.size.y);
	HashMap<String, Ref<Texture2D>>::Iterator it = region_cache().find(key);
	if (it) {
		return it->value;
	}
	Ref<Texture2D> out;
	Ref<Image> img = p_texture->get_image();
	if (img.is_valid() && !img->is_empty()) {
		if (img->is_compressed()) {
			img = img->duplicate();
			img->decompress();
		}
		const Rect2i bounds(Vector2i(), img->get_size());
		const Rect2i clipped = r.intersection(bounds);
		if (clipped.size.x > 0 && clipped.size.y > 0) {
			out = ImageTexture::create_from_image(img->get_region(clipped));
		}
	}
	HashMap<String, Ref<Texture2D>> &regions = region_cache();
	if (regions.size() >= 256) {
		// The pieces nothing draws any more (a picture that was loaded again is another texture, with pieces of its own).
		LocalVector<String> unused;
		for (const KeyValue<String, Ref<Texture2D>> &kv : regions) {
			if (kv.value.is_null() || kv.value->get_reference_count() == 1) {
				unused.push_back(kv.key);
			}
		}
		for (const String &k : unused) {
			regions.erase(k);
		}
	}
	regions[key] = out;
	return out;
}

ResolvedImage html_ui_resolve_image(const Ref<Texture2D> &p_texture) {
	ResolvedImage r;
	if (p_texture.is_null()) {
		return r;
	}
	r.texture = p_texture;
	r.size = Vector2(p_texture->get_width(), p_texture->get_height());
	r.region = Rect2(Vector2(), r.size);
	// An AtlasTexture draws its region of the atlas; the margin is the empty border around it in the texture's own size. An
	// atlas of an atlas composes the regions.
	const Texture2D *cur = p_texture.ptr();
	bool first = true;
	for (int guard = 0; guard < 8; guard++) {
		const AtlasTexture *atlas = Object::cast_to<AtlasTexture>(cur);
		if (!atlas || atlas->get_atlas().is_null()) {
			break;
		}
		Rect2 reg = atlas->get_region();
		if (reg.size.x <= 0.0f || reg.size.y <= 0.0f) {
			reg = Rect2(Vector2(), atlas->get_atlas()->get_size());
		}
		if (first) {
			r.region = reg;
			r.offset = atlas->get_margin().position;
			r.clip_region = atlas->has_filter_clip();
			first = false;
		} else {
			r.region.position += reg.position;
		}
		cur = atlas->get_atlas().ptr();
	}
	r.rid = cur->get_rid();
	return r;
}

// ---- Geometry helpers ----

static RoundedRect make_border_shape(const Box &p_box, const ComputedStyle &p_style) {
	// The painter draws the box on whole pixels (snap_box_rect in canvas_painter.cpp), and Blink resolves the radii against that box.
	const Rect2 &r = p_box.border_rect;
	const float x = layout_unit_floor(r.position.x), y = layout_unit_floor(r.position.y);
	const Vector2 snapped(Math::round(x + layout_unit_floor(r.size.x)) - Math::round(x), Math::round(y + layout_unit_floor(r.size.y)) - Math::round(y));
	if (snapped.x <= 0.0f || snapped.y <= 0.0f) {
		return html_ui_make_border_shape(p_box, p_style);
	}
	return html_ui_make_border_shape(r, snapped, p_style);
}

// The shape inset by edge sizes (top, right, bottom, left): the padding edge for the border widths, then the content edge.
static RoundedRect inset_shape(const RoundedRect &p_shape, const EdgeSizes &p_edges) {
	return html_ui_inset_shape(p_shape, p_edges);
}

static RoundedRect grow_shape(const RoundedRect &p_shape, float p_amount) {
	RoundedRect r;
	r.rect = p_shape.rect.grow(p_amount);
	for (int i = 0; i < 4; i++) {
		const Vector2 v = p_shape.radii[i];
		r.radii[i] = (v.x > 0.0f && v.y > 0.0f) ? Vector2(MAX(v.x + p_amount, 0.0f), MAX(v.y + p_amount, 0.0f)) : Vector2();
	}
	return r;
}

// The 2D part of the element's matrix (translate, rotate, scale and transform around the transform origin): what a flat layer and the
// view transitions' snapshots use. The full matrix with its depth is css_element_matrix().
Transform2D html_ui_build_transform(const ComputedStyle &p_style, const Rect2 &p_rect) {
	return css_element_matrix(p_style, p_rect).to_transform_2d();
}

// ---- The builder ----

// The box around a glyph's outline in its own coordinates, by (font, size, glyph): the same glyph is asked for on every build of every chunk
// that holds the text, and the text server hands its contours back as a Dictionary of arrays each time (task 720, DL-26). A font RID is
// never given out twice, so an entry cannot be taken for another font's.
struct GlyphOutlineBox {
	Rect2 box;
	bool has_box = false;
};

static HashMap<uint64_t, GlyphOutlineBox> &glyph_outline_cache() {
	static HashMap<uint64_t, GlyphOutlineBox> cache;
	return cache;
}

static uint64_t glyph_contour_fetches = 0;
static bool glyph_outline_cache_on = true;

uint64_t html_ui_glyph_contour_fetches() {
	return glyph_contour_fetches;
}

void html_ui_set_glyph_outline_cache_for_test(bool p_enabled) {
	glyph_outline_cache_on = p_enabled;
	glyph_outline_cache().clear();
}

static bool glyph_outline_box(const RID &p_font, int p_size, int32_t p_index, Rect2 &r_box) {
	const uint64_t key = ((uint64_t)p_font.get_id() * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)(uint32_t)p_size << 40) ^ (uint64_t)(uint32_t)p_index;
	if (glyph_outline_cache_on) {
		if (const GlyphOutlineBox *found = glyph_outline_cache().getptr(key)) {
			r_box = found->box;
			return found->has_box;
		}
	}
	glyph_contour_fetches++;
	GlyphOutlineBox made;
	const Dictionary contours = TS->font_get_glyph_contours(p_font, p_size, p_index);
	if (contours.has("points")) {
		const PackedVector3Array points = contours["points"];
		for (int k = 0; k < points.size(); k++) {
			const Vector2 pt = Vector2(points[k].x, points[k].y);
			if (made.has_box) {
				made.box.expand_to(pt);
			} else {
				made.box = Rect2(pt, Vector2());
				made.has_box = true;
			}
		}
	}
	if (glyph_outline_cache_on) {
		if (glyph_outline_cache().size() >= 16384) {
			glyph_outline_cache().clear();
		}
		glyph_outline_cache().insert(key, made);
	}
	r_box = made.box;
	return made.has_box;
}

// A translucent text stroke blends once where one glyph's own outline overlaps itself (it is one path) but twice where two glyphs' strokes
// overlap (Chrome strokes each glyph on its own). The glyphs of a shaped text, in runs that go in one canvas group each: a glyph starts a
// new run when the ink of its stroke (the glyph's outline box grown by half the stroke, and a little more for the miter tips) meets that
// of a glyph already in the run. Boxes only over-split, which draws the same. r_starts holds the first glyph of each run (0 first).
static void text_stroke_glyph_runs(const RID &p_shaped, float p_stroke_width, float p_letter_spacing, float p_word_spacing, Vector<int> &r_starts) {
	r_starts.clear();
	r_starts.push_back(0);
	const int count = TS->shaped_text_get_glyph_count(p_shaped);
	const Glyph *glyphs = TS->shaped_text_get_glyphs(p_shaped);
	if (count < 2 || !glyphs) {
		return;
	}
	const int trim_pos = TS->shaped_text_get_trim_pos(p_shaped);
	const bool rtl = TS->shaped_text_get_direction(p_shaped) == TextServer::DIRECTION_RTL;
	const float reach = p_stroke_width * 0.5f * 2.0f + 1.0f;
	Vector<Rect2> run_boxes;
	float pen = 0.0f;
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		const bool drawn = trim_pos < 0 || (rtl ? i >= trim_pos : i < trim_pos);
		Rect2 box;
		bool has_box = false;
		if (drawn && g.font_rid.is_valid()) {
			has_box = glyph_outline_box(g.font_rid, g.font_size, g.index, box);
			if (has_box) {
				box.position += Vector2(pen + g.x_off, g.y_off);
				box = box.grow(reach);
			}
		}
		if (has_box) {
			bool meets = false;
			for (const Rect2 &other : run_boxes) {
				meets = meets || other.intersects(box);
			}
			if (meets) {
				r_starts.push_back(i);
				run_boxes.clear();
			}
			run_boxes.push_back(box);
		}
		// (the painter gives the shaped text its letter- and word-spacing, rounded to whole pixels, just before it draws it)
		pen += (g.advance + Math::round(p_letter_spacing) + ((g.flags & TextServer::GRAPHEME_IS_SPACE) ? Math::round(p_word_spacing) : 0.0f)) * g.repeat;
	}
}

// How many follow-up rounds an incremental pass runs (tests make it fewer, to reach the fall-back to a full record).
static int follow_up_round_limit = 3;

void html_ui_set_follow_up_rounds_for_test(int p_rounds) {
	follow_up_round_limit = p_rounds;
}

// A chunk with fewer ops than this is painted again whole for a change to one box of it (task 713): the ops it keeps ranges for are not worth the notes.
static uint32_t patch_min_ops = 24;
// The most boxes (with what is below them) one patch sets again before the chunk is painted again whole.
static const uint32_t PATCH_MAX_BOXES = 96;

void html_ui_set_patch_min_ops_for_test(int p_ops) {
	patch_min_ops = p_ops;
}

class Builder {
	const LayoutTree &tree;
	const DisplayListContext &ctx;
	DisplayList &out;
	const Dom *dom;

	BoxId propagated_bg_box = INVALID_BOX; // The box whose background went to the canvas.
	BoxId root_box = INVALID_BOX;

	struct Collected {
		BoxId box = INVALID_BOX;
		int z = 0;
		int seq = 0;
	};
	struct Lists {
		LocalVector<Collected> neg, zero, pos;
		int seq = 0;
	};
	struct ByZ {
		bool operator()(const Collected &a, const Collected &b) const { return a.z != b.z ? a.z < b.z : a.seq < b.seq; }
	};
	LocalVector<BoxId> fixed_list;
	// The transform of the layers the painting is inside of (a layer's transform is relative to its parent layer).
	Transform2D layer_transform;
	// What push_layer() changes, to give back at the matching pop.
	struct LayerState {
		Transform2D transform;
		int group_depth = 0;
		int real_depth = 0;
		float inherited_alpha = 1.0f;
		int proj_depth = 0;
	};
	LocalVector<LayerState> layer_stack;
	LocalVector<uint8_t> isolate_needed; // per box (only when something blends): a stacking context with a blending descendant
	// What the painting is inside of, which decides what the engine can do there:
	// - group_depth: layers with opacity, a material or a filter and rounded clips. A plain opacity layer is only a modulate that its
	//   items inherit, but Chrome treats it as the root of a backdrop too, so a backdrop filter inside any of them is left out.
	// - real_depth: the canvas groups among them (material and filter layers). The engine's groups do not nest, so a rounded clip inside
	//   one becomes a plain rectangle, and a viewport layer cannot composite there.
	// - inherited_alpha: the product of the plain opacity layers' opacity: a canvas group draws its picture through what it inherits,
	//   so it gives that back (PaintOp::ancestor_alpha) or the opacity would apply twice.
	int group_depth = 0;
	int real_depth = 0;
	float inherited_alpha = 1.0f;
	// Reads the opacity the plain layers around pass down, and says the chunk being built holds it (a kept chunk is not built again for another one).
	float read_alpha() {
		if (cur_chunk) {
			cur_chunk->reads_alpha = true;
		}
		return inherited_alpha;
	}
	// Inside a projected layer (a 3D transform): where the plane is on the page, for mapping the pointer back onto it. `outer` is the
	// layer transform outside the projected layer, `base` the one inside it before anything else is pushed (the picture's resolution
	// scale is in it, which is not geometry). A projected layer inside another (a plane in a plane) adds a level: the pointer is mapped
	// back through each in turn.
	struct ProjectionLevel {
		Transform2D outer;
		Transform2D base;
		Matrix4 matrix;
	};
	LocalVector<ProjectionLevel> proj_stack;
	int reflect_depth = 0; // inside a -webkit-box-reflect's copy: what is in it is not reflected again
	// The part of the page that can be seen at this point of the painting, in the coordinates of the boxes' border rects: the
	// viewport, cut by every clip and moved by every scroll layer around the box being painted. It stays valid only while the
	// layers are plain translations. Painting an off-screen box with content-visibility: auto is skipped against it.
	struct Visible {
		Rect2 rect;
		bool valid = false;
	};
	Visible visible;
	LocalVector<Visible> visible_stack;
	static constexpr float VISIBLE_MARGIN = 256.0f; // Shadows, outlines and sub-pixel slack of a box that is just off screen.
	// Culling of plain boxes on a big page (DisplayListContext::cull_min_boxes): for each box the rectangle everything in it paints inside
	// (its own border box, text and inline pieces, and those of every box below it), and whether the box is plain enough to trust that
	// (no transform, filter, mask, blend, shader, replaced content, form control or anything else whose paint leaves the rectangle or
	// is more than painting: slots, pictures, text effects). A plain box whose rectangle is outside the visible part is not painted.
	bool cull_on = false;
	bool cull_cache_was_valid = false;
	// The typewriter, text effects, find and a touch selection (task 622). fx_sig holds a signature of what this build shows in each text box:
	// the next build paints again the boxes whose signature is not the same, and nothing else for these. fx_nonplain are the text boxes a text
	// effect moves the glyphs of: culling does not trust their rectangles.
	HashMap<BoxId, uint64_t> fx_sig;
	HashSet<BoxId> fx_nonplain;
	uint64_t fx_plain_hash = 0;
	LocalVector<Rect2> own_cull_extent; // used when the context has no cache
	LocalVector<uint8_t> own_cull_plain;
	LocalVector<Rect2> &cull_extent;
	LocalVector<uint8_t> &cull_plain;
	LocalVector<uint8_t> own_sc_memo;
	LocalVector<uint8_t> &sc_memo; // is_stacking_context() of each box, once asked
	static constexpr float CULL_MAX_INK = 128.0f; // shadows and outlines that reach further than this are not trusted to stay in the margin

	bool check_culled(BoxId p_id) {
		if (!(cull_on && visible.valid && p_id != root_box && cull_plain[p_id])) {
			return false;
		}
		const bool is_desc = cur_chunk && cur_chunk->box != p_id;
		if (is_desc) {
			cur_chunk->can_cull_desc = true;
		}
		if (!visible.rect.grow(VISIBLE_MARGIN).intersects(cull_extent[p_id])) {
			if (is_desc) {
				cur_chunk->had_culled_desc = true;
			}
			return true;
		}
		if (is_desc) {
			if (cur_chunk->has_cull_bounds) {
				cur_chunk->cull_bounds = cur_chunk->cull_bounds.merge(cull_extent[p_id]);
			} else {
				cur_chunk->cull_bounds = cull_extent[p_id];
				cur_chunk->has_cull_bounds = true;
			}
		}
		return false;
	}

	bool culled(BoxId p_id) {
		return check_culled(p_id);
	}

	bool cull_own_plain(BoxId p_id, const Box &p_box) const {
		if (!fx_nonplain.is_empty() && fx_nonplain.has(p_id)) {
			return false; // a text effect moves its glyphs, by as much as the effect says
		}
		const ComputedStyle *st = p_box.style;
		if (p_box.position_hidden || p_box.top_layer || p_box.type == BOX_REPLACED || p_box.type == BOX_LINE_BREAK || !p_box.block_fragments.is_empty()) {
			return false;
		}
		if (p_box.node != INVALID_NODE && dom) {
			const Node &n = dom->get(p_box.node);
			if (n.internal || n.special_paint) {
				return false;
			}
		}
		if (!st) {
			return true;
		}
		if (st->has_transform_family() || st->transform3d().perspective > 0.0f || !st->effects().filter.is_empty() || !st->effects().backdrop_filter.is_empty() || st->has_mask() || st->clip().clip_path.kind != ClipPath::NONE || st->mix_blend_mode != BLEND_NORMAL || st->isolation_isolate || !st->game().godot_material.is_empty() || !st->mask().box_reflect.none || st->used_content_visibility() != CONTENT_VISIBILITY_VISIBLE || st->position == POSITION_FIXED || st->position == POSITION_STICKY || st->is_multicol() || st->text_stroke_width > 0.0f || st->effects().border_image_source.image_kind != BackgroundLayer::IMAGE_NONE) {
			return false;
		}
		if (st->outline_width + MAX(0.0f, st->outline_offset) > CULL_MAX_INK || st->inherited_ui().godot_outline.width > CULL_MAX_INK) {
			return false;
		}
		for (const Shadow &sh : st->box_shadow) {
			if (MAX(Math::abs(sh.offset_x), Math::abs(sh.offset_y)) + sh.blur * 2.0f + MAX(0.0f, sh.spread) > CULL_MAX_INK) {
				return false;
			}
		}
		for (const Shadow &sh : st->inherited_text().text_shadow) {
			if (MAX(Math::abs(sh.offset_x), Math::abs(sh.offset_y)) + sh.blur * 2.0f > CULL_MAX_INK) {
				return false;
			}
		}
		return true;
	}

	void prepare_cull() {
		cull_on = false;
		if (ctx.cull_cache) {
			ctx.cull_cache->valid = false;
			ctx.cull_cache->reused = false;
		}
		if (ctx.cull_min_boxes == 0 || tree.boxes.size() < ctx.cull_min_boxes || !dom) {
			return;
		}
		// A page that is no more than the margin taller or wider than the window and has nothing in it that scrolls has no box far from the
		// visible part wherever the document is scrolled to: culling would only cost its own walk (a grid of 500 slots that changes a few counts
		// a frame spent a tenth of its update on it).
		const float view_w = tree.viewport_width > 0.0f ? tree.viewport_width : ctx.viewport_size.x;
		const float view_h = tree.viewport_height > 0.0f ? tree.viewport_height : ctx.viewport_size.y;
		if (tree.scroll_containers.is_empty() && tree.document_scroll_size.x <= view_w + VISIBLE_MARGIN && tree.document_scroll_size.y <= view_h + VISIBLE_MARGIN) {
			return;
		}
		const uint32_t count = tree.boxes.size();
		if (ctx.cull_cache && cull_cache_was_valid && cull_extent.size() == count && cull_plain.size() == count) {
			cull_on = true;
			ctx.cull_cache->valid = true;
			ctx.cull_cache->reused = true;
			return;
		}
		cull_extent.resize(count);
		cull_plain.resize(count);
		for (uint32_t i = 0; i < count; i++) {
			cull_plain[i] = 0;
			cull_extent[i] = Rect2();
		}
		struct Frame {
			BoxId id;
			bool visited;
		};
		LocalVector<Frame> stack;
		stack.push_back({ 0, false });
		while (!stack.is_empty()) {
			Frame f = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const Box &b = box(f.id);
			const bool skip_children = b.contents_skipped || (b.style && b.style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN);
			if (!f.visited) {
				stack.push_back({ f.id, true });
				if (!skip_children) {
					for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
						stack.push_back({ c, false });
					}
				}
				continue;
			}
			bool plain = (f.id == 0 || skip_children) ? false : cull_own_plain(f.id, b);
			Rect2 ext = b.border_rect;
			bool has_ext = b.border_rect.size.x > 0.0f || b.border_rect.size.y > 0.0f;
			auto merge = [&](const Rect2 &p_r) {
				if (has_ext) {
					ext = ext.merge(p_r);
				} else {
					ext = p_r;
					has_ext = true;
				}
			};
			if (!skip_children) {
				for (const TextFragment &tf : b.text_fragments) {
					merge(tf.rect);
				}
				for (const InlineFragment &fr : b.inline_fragments) {
					merge(fr.border_rect);
				}
				for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
					if (!cull_plain[c]) {
						plain = false;
					} else if (cull_extent[c].size.x > 0.0f || cull_extent[c].size.y > 0.0f) {
						merge(cull_extent[c]);
					}
				}
			}
			cull_plain[f.id] = plain ? 1 : 0;
			cull_extent[f.id] = ext;
		}
		cull_on = true;
		if (ctx.cull_cache) {
			ctx.cull_cache->valid = true;
		}
	}
	// Outlines found while painting a context, drawn after it (CSS 2 Appendix E step 10).
	Vector<PaintOp> outline_ops;

	const Box &box(BoxId p_id) const { return tree.boxes[p_id]; }
	const ComputedStyle *style(BoxId p_id) const { return tree.boxes[p_id].style; }
	BoxId box_of(NodeId p_nid) const {
		NodeBoxMap::ConstIterator it = tree.node_to_box.find(p_nid);
		return it ? it->value : INVALID_BOX;
	}

	// A text run shares its parent's ComputedStyle, so the parent's position, opacity, transform and overflow must never
	// make the run itself positioned, a stacking context or a clip: it would then be painted as its own (empty) atomic and
	// the text would vanish (a button with an animated opacity or transform showed no label).
	bool is_positioned(BoxId p_id) const {
		const ComputedStyle *st = style(p_id);
		return st && box(p_id).type != BOX_TEXT && st->position != POSITION_STATIC;
	}
	bool parent_is_flex_or_grid(BoxId p_id) const {
		const BoxId p = box(p_id).parent;
		return p != INVALID_BOX && (box(p).type == BOX_FLEX || box(p).type == BOX_GRID);
	}
	bool is_stacking_context(BoxId p_id) const {
		uint8_t &memo = sc_memo[p_id];
		if (memo == 0) {
			memo = compute_is_stacking_context(p_id) ? 2 : 1;
		}
		return memo == 2;
	}
	bool compute_is_stacking_context(BoxId p_id) const {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || b.anonymous || b.type == BOX_TEXT) {
			return false;
		}
		if (p_id == root_box || b.top_layer) {
			return true;
		}
		if (st->position == POSITION_FIXED || st->position == POSITION_STICKY) {
			return true;
		}
		if (st->position != POSITION_STATIC && !st->z_index_auto) {
			return true;
		}
		if (st->opacity < 1.0f || st->has_transform_family() || !st->game().godot_material.is_empty() || st->will_change_stacking()) {
			return true; // will-change naming opacity, transform, filter, ...: a stacking context before it changes
		}
		if (st->used_contain() & (CONTAIN_LAYOUT | CONTAIN_PAINT)) {
			return true; // layout and paint containment (content-visibility: auto and hidden apply both)
		}
		if (st->transform3d().backface_hidden) {
			// backface-visibility: hidden gives a child of a preserve-3d element a plane of its own (Chrome paints it as a layer).
			const BoxId lp = transform_logical_parent(tree, p_id);
			if (lp != INVALID_BOX && box(lp).style && box(lp).style->used_preserve_3d()) {
				return true;
			}
		}
		// filter, backdrop-filter, mix-blend-mode and isolation: isolate each make a stacking context (Filter Effects 1, Compositing 1).
		if (!st->effects().filter.is_empty() || !st->effects().backdrop_filter.is_empty() || st->mix_blend_mode != BLEND_NORMAL || st->isolation_isolate) {
			return true;
		}
		// clip-path and mask-image: a stacking context each (CSS Masking 1).
		if (st->clip().clip_path.kind != ClipPath::NONE || st->has_mask() || !st->mask().box_reflect.none) {
			return true;
		}
		if (!st->z_index_auto && parent_is_flex_or_grid(p_id)) {
			return true;
		}
		return false;
	}
	bool clips(BoxId p_id) const {
		const ComputedStyle *st = style(p_id);
		if (st && p_id == root_box) {
			// The root's overflow belongs to the viewport (the canvas): it clips nothing of the page, abspos boxes below its box included.
			return st->used_content_visibility() != CONTENT_VISIBILITY_VISIBLE;
		}
		return st && !box(p_id).anonymous && box(p_id).type != BOX_TEXT && st->clips_contents(); // overflow, paint containment (content-visibility: auto and hidden apply it)
	}
	// What a script draws in the element of this box (HtmlElement.on_draw(), task 641): null when there is none, the element is gone (the node
	// was freed and its slot reused) or the box is not the element's own (a pseudo-element's).
	Ref<StyleBox> element_draw_of(const Box &p_box) const {
		if (!ctx.element_draws || !dom || p_box.node == INVALID_NODE || p_box.pseudo != PSEUDO_ELEMENT_NONE) {
			return Ref<StyleBox>();
		}
		const Ref<HtmlElementDraw> *found = ctx.element_draws->getptr(p_box.node);
		if (found && found->is_valid() && dom->is_alive(p_box.node, (*found)->node_generation)) {
			return *found;
		}
		return Ref<StyleBox>();
	}
	// An element that clips its content (overflow, content-visibility) clips its drawing too, as a Control with clip_contents does: the drawing is
	// emitted inside its clip, before the children, and not in the box's own paint.
	void emit_element_draw_in_clip(BoxId p_id, const Box &p_box, const ComputedStyle &p_style, const RoundedRect &p_border) {
		const Ref<StyleBox> draw = element_draw_of(p_box);
		if (draw.is_null()) {
			return;
		}
		PaintOp op;
		op.type = PAINT_STYLEBOX;
		op.box = p_id;
		op.shape.rect = p_border.rect;
		op.resource_index = cur_styleboxes().size();
		cur_styleboxes().push_back(draw);
		emit(op);
	}
	bool is_atomic(BoxId p_id) const {
		const Box &b = box(p_id);
		if (b.type == BOX_FLEX || b.type == BOX_GRID || b.type == BOX_REPLACED) {
			return true;
		}
		if (b.type == BOX_BLOCK_CONTAINER && b.inline_level && !b.anonymous) {
			return true;
		}
		return clips(p_id) || parent_is_flex_or_grid(p_id);
	}
	int z_of(BoxId p_id) const {
		const ComputedStyle *st = style(p_id);
		return (st && !st->z_index_auto) ? st->z_index : 0;
	}
	// Whether p_box's containing block chain passes through p_clip: up through the parents, but an absolutely positioned box
	// continues from its containing block (it left its parent's clip). A box whose chain skips p_clip is not clipped by it, which
	// a box inside an absolutely positioned box that escapes the clip shares (CSS Overflow 3: overflow clips the content whose
	// containing block is the element or a descendant of it). An unknown containing block counts as inside.
	bool containing_chain_reaches(BoxId p_box, BoxId p_clip) const {
		for (BoxId x = p_box; x != INVALID_BOX;) {
			if (x == p_clip) {
				return true;
			}
			const ComputedStyle *st = style(x);
			if (st && st->position == POSITION_ABSOLUTE) {
				const BoxId cb = box(x).containing_block;
				if (cb == INVALID_BOX) {
					return true;
				}
				x = cb;
			} else {
				x = box(x).parent;
			}
		}
		return false;
	}
	// May a clip-only context claim p_box? Absolutely positioned boxes escape a clip unless their containing block chain is inside.
	bool clip_claims(BoxId p_clip, BoxId p_box) const {
		const ComputedStyle *st = style(p_box);
		if (st && st->position == POSITION_ABSOLUTE) {
			const BoxId cb = box(p_box).containing_block;
			return cb == INVALID_BOX || containing_chain_reaches(cb, p_clip);
		}
		return true;
	}

	// ---- Emission primitives ----

	DisplayChunk *cur_chunk = nullptr;
	uint32_t cur_op_cursor = 0;
	bool incremental_mode = false;
	bool incremental_abort = false;
	bool force_subtree_rebuild = false;
	bool root_collected_fixed = false;
	HashSet<BoxId> escaped_ancestors;
	HashSet<BoxId> fixed_ancestors;
	HashSet<BoxId> dirty_subtree;
	HashSet<BoxId> dirty_self;
	HashSet<BoxId> follow_up_dirty_self;
	LocalVector<BoxId> created_chunks; // by this build
	uint32_t stats_chunks_rebuilt = 0;
	uint32_t stats_chunks_patched = 0;
	uint32_t stats_chunks_kept = 0;
	uint32_t stats_env_reused = 0;
	uint64_t build_clock = 0; // this build's number (DisplayChunk::env_serial)
	HashSet<BoxId> dirty_ancestors; // the chunks that have a chunk to be built again somewhere below them
	uint32_t stats_ops_rebuilt = 0;
	uint32_t stats_box_patches = 0;
	uint32_t stats_scroll_patches = 0;
	uint32_t stats_ops_patched = 0;
	uint32_t stats_copied_ops = 0;

	Vector<PolygonSpec> &cur_polygons() { return cur_chunk->ensure_tables().polygons; }
	Vector<MaskSpec> &cur_masks() { return cur_chunk->ensure_tables().masks; }
	Vector<Gradient> &cur_gradients() { return cur_chunk->ensure_tables().gradients; }
	Vector<Ref<StyleBox>> &cur_styleboxes() {
		cur_chunk->has_styleboxes = true;
		return cur_chunk->ensure_tables().styleboxes;
	}
	Vector<MaterialSpec> &cur_materials() { return cur_chunk->ensure_tables().materials; }
	Vector<Ref<Texture2D>> &cur_textures() { return cur_chunk->ensure_tables().textures; }
	// The display list holds the texture a drawn picture reads (its ops name only the RID): the image cache may drop what no list holds.
	void keep_texture(const Ref<Texture2D> &p_texture) {
		if (p_texture.is_null()) {
			return;
		}
		Vector<Ref<Texture2D>> &kept = cur_textures();
		if (kept.is_empty() || kept[kept.size() - 1] != p_texture) {
			kept.push_back(p_texture);
		}
	}
	Vector<FilterSpec> &cur_filters() { return cur_chunk->ensure_tables().filters; }
	Vector<ViewportSpec> &cur_viewports() { return cur_chunk->ensure_tables().viewports; }
	Vector<GlyphFx> &cur_glyph_fx() { return cur_chunk->ensure_tables().glyph_fx; }
	Vector<Ref<Shader>> &cur_shaders() {
		cur_chunk->has_shaders = true;
		return cur_chunk->ensure_tables().shaders;
	}

	void flush_cur_ops() {
		if (cur_chunk && cur_chunk->ops.size() > cur_op_cursor) {
			ChunkItem item;
			item.kind = ChunkItem::OPS;
			item.begin = cur_op_cursor;
			item.end = cur_chunk->ops.size();
			cur_chunk->items.push_back(item);
			cur_op_cursor = cur_chunk->ops.size();
		}
	}

	void emit(const PaintOp &p_op) { cur_chunk->ops.push_back(p_op); }

	void emit_simple(PaintOpType p_type, BoxId p_box = INVALID_BOX) {
		if (p_type == PAINT_POP_LAYER && !layer_stack.is_empty()) {
			const LayerState &saved = layer_stack[layer_stack.size() - 1];
			layer_transform = saved.transform;
			group_depth = saved.group_depth;
			real_depth = saved.real_depth;
			proj_stack.resize(saved.proj_depth);
			inherited_alpha = saved.inherited_alpha;
			layer_stack.remove_at(layer_stack.size() - 1);
		}
		if ((p_type == PAINT_POP_LAYER || p_type == PAINT_POP_CLIP) && !visible_stack.is_empty()) {
			visible = visible_stack[visible_stack.size() - 1];
			visible_stack.remove_at(visible_stack.size() - 1);
		}
		PaintOp op;
		op.type = p_type;
		op.box = p_box;
		emit(op);
	}

	void push_clip(const RoundedRect &p_shape, BoxId p_box) {
		PaintOp op;
		op.type = PAINT_PUSH_CLIP;
		op.box = p_box;
		op.shape = p_shape;
		if (real_depth > 0) {
			// A rounded clip is a canvas group, and a group inside a group draws wrongly: inside one, a rectangle.
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2();
			}
		}
		emit(op);
		if (cur_chunk) {
			cur_chunk->vis_inner = true;
		}
		visible_stack.push_back(visible);
		if (visible.valid) {
			visible.rect = visible.rect.intersection(p_shape.rect);
		}
	}

	// clip-path: the shape clips the element and everything in it. A rounded shape or a polygon is a canvas group like a rounded
	// overflow clip; a rectangle is a scissor unless the layers around it rotate or skew. Returns whether it is a group.
	bool push_path_clip(const ResolvedClip &p_clip, BoxId p_box) {
		PaintOp op;
		op.type = PAINT_PUSH_CLIP;
		op.box = p_box;
		bool group = false;
		if (p_clip.kind == ResolvedClip::ROUNDED) {
			op.shape = p_clip.shape;
			if (real_depth > 0) {
				for (int i = 0; i < 4; i++) {
					op.shape.radii[i] = Vector2(); // a group inside a group draws wrongly: a rectangle
				}
			} else if (!op.shape.is_rounded() && (layer_transform.columns[0] != Vector2(1, 0) || layer_transform.columns[1] != Vector2(0, 1))) {
				op.force_mask = true;
			}
			group = real_depth == 0 && (op.shape.is_rounded() || op.force_mask);
		} else {
			op.shape.rect = p_clip.bounds;
			if (real_depth == 0) {
				PolygonSpec poly;
				for (const Vector2 &v : p_clip.points) {
					poly.points.push_back(v);
				}
				poly.evenodd = p_clip.evenodd;
				poly.bounds = p_clip.bounds;
				op.xw().polygon_index = cur_polygons().size();
				cur_polygons().push_back(poly);
				group = true;
			}
		}
		emit(op);
		if (cur_chunk) {
			cur_chunk->vis_inner = true;
		}
		visible_stack.push_back(visible);
		if (visible.valid) {
			visible.rect = visible.rect.intersection(op.shape.rect);
		}
		if (group) {
			group_depth++;
			real_depth++;
		}
		return group;
	}

	void push_layer(BoxId p_box, float p_opacity, const Transform2D &p_transform, int p_material = -1, const Rect2 &p_material_rect = Rect2(), int p_filter = -1, int p_viewport = -1, int p_mask = -1, bool p_group = false) {
		PaintOp op;
		op.type = PAINT_PUSH_LAYER;
		op.box = p_box;
		op.xw().opacity = p_opacity;
		op.xw().transform = p_transform;
		op.resource_index = p_material;
		op.xw().filter_index = p_filter;
		op.xw().viewport_index = p_viewport;
		op.xw().mask_index = p_mask;
		op.group_opacity = p_group && p_viewport < 0 && p_material < 0 && p_filter < 0 && p_mask < 0 && p_opacity < 1.0f;
		op.xw().ancestor_alpha = read_alpha();
		op.shape.rect = p_material_rect;
		emit(op);
		if (cur_chunk) {
			cur_chunk->vis_inner = true;
		}
		LayerState saved;
		saved.transform = layer_transform;
		saved.group_depth = group_depth;
		saved.real_depth = real_depth;
		saved.proj_depth = proj_stack.size();
		saved.inherited_alpha = inherited_alpha;
		layer_stack.push_back(saved);
		layer_transform = layer_transform * p_transform;
		if (p_viewport >= 0) {
			// A viewport layer has a render target of its own: what is inside it sees none of the page's groups, or its modulate.
			group_depth = 0;
			real_depth = 0;
			inherited_alpha = 1.0f;
		} else if (p_material >= 0 || p_filter >= 0 || p_mask >= 0) {
			group_depth++;
			real_depth++;
			inherited_alpha = 1.0f;
		} else if (op.group_opacity) {
			group_depth++;
			real_depth++;
			inherited_alpha = 1.0f;
		} else if (p_opacity < 1.0f) {
			group_depth++;
			inherited_alpha *= p_opacity;
		}
		visible_stack.push_back(visible);
		if (visible.valid) {
			if (p_transform.columns[0] == Vector2(1, 0) && p_transform.columns[1] == Vector2(0, 1) && p_viewport < 0 && p_material < 0 && p_filter < 0 && p_mask < 0) {
				visible.rect.position -= p_transform.columns[2];
			} else {
				visible.valid = false; // (a layer drawn into a picture of its own may not show what the page's coordinates say)
			}
		}
	}

	// Whether a font-size transition or animation is running on the element of this box or one above it.
	bool font_size_is_animating(BoxId p_id) const {
		if (!ctx.font_size_animating || ctx.font_size_animating->is_empty()) {
			return false;
		}
		for (BoxId b = p_id; b != INVALID_BOX; b = box(b).parent) {
			if (box(b).node != INVALID_NODE && ctx.font_size_animating->has(box(b).node)) {
				return true;
			}
		}
		return false;
	}

	static bool side_has_border(const ComputedStyle &p_style, int p_side) {
		return p_style.border_style[p_side] != BORDER_NONE && p_style.border_style[p_side] != BORDER_HIDDEN && p_style.border_width[p_side] > 0.0f;
	}

	PaintOp make_box_op(const Box &p_box, const ComputedStyle &p_style, const RoundedRect &p_shape, bool p_background, bool p_borders) {
		PaintOp op;
		op.type = PAINT_BOX;
		op.shape = p_shape;
		// Color() is opaque black: a border-only box (a list row with a border-bottom) must start fully transparent.
		op.color = p_background ? p_style.background_color : Color(0, 0, 0, 0);
		// A border-collapse table and its cells draw their borders as collapsed lines, after every cell's background
		// (emit_collapsed_borders).
		if (p_borders && !p_box.has_border_override) {
			const float widths[4] = { p_box.border.top, p_box.border.right, p_box.border.bottom, p_box.border.left };
			for (int i = 0; i < 4; i++) {
				if (side_has_border(p_style, i) || (widths[i] > 0.0f && p_style.border_style[i] != BORDER_NONE && p_style.border_style[i] != BORDER_HIDDEN)) {
					op.border_widths[i] = widths[i];
					op.border_colors[i] = p_style.border_color[i];
					op.border_styles[i] = p_style.border_style[i];
				}
			}
		}
		return op;
	}

	// ---- Backgrounds ----

	static float resolve_pos(const Length &p_len, float p_free_space) {
		// background-position: a percentage aligns the same point of the image and the area.
		return p_len.px + p_free_space * p_len.percent / 100.0f;
	}

	// One draw of an image: p_src (px of the image CSS sees) scaled onto p_dest, clipped to p_clip when there is one. An AtlasTexture
	// draws only its region, so the part of p_src outside it is dropped.
	void emit_image(const ResolvedImage &p_img, const Rect2 &p_dest, const Rect2 &p_src, bool p_nearest, const Rect2 *p_clip = nullptr, BoxId p_box = INVALID_BOX) {
		if (!p_img.is_valid() || p_dest.size.x <= 0.0f || p_dest.size.y <= 0.0f || p_src.size.x <= 0.0f || p_src.size.y <= 0.0f) {
			return;
		}
		Rect2 dest = p_dest, src = p_src;
		if (p_clip) {
			const Rect2 c = p_dest.intersection(*p_clip);
			if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
				return;
			}
			const Vector2 k = p_src.size / p_dest.size;
			src = Rect2(p_src.position + (c.position - p_dest.position) * k, c.size * k);
			dest = c;
		}
		const Rect2 painted(p_img.offset, p_img.region.size);
		const Rect2 vis = src.intersection(painted);
		if (vis.size.x <= 0.0f || vis.size.y <= 0.0f) {
			return;
		}
		keep_texture(p_img.texture);
		const Vector2 k = dest.size / src.size;
		PaintOp op;
		op.type = PAINT_IMAGE;
		op.box = p_box;
		op.shape.rect = Rect2(dest.position + (vis.position - src.position) * k, vis.size * k);
		op.texture = p_img.rid;
		op.src_rect = Rect2(p_img.region.position + (vis.position - painted.position), vis.size);
		op.color = Color(1, 1, 1, 1);
		if (img_silhouette_on) {
			op.color = img_silhouette_color;
			op.silhouette = true;
		}
		op.nearest = p_nearest;
		// Only a piece that reaches the region's edge can show what is beside it in the atlas.
		op.clip_uv = p_img.clip_region && !painted.grow(-0.5f).encloses(vis);
		emit(op);
	}

	NodeId bg_node = INVALID_NODE; // the element whose own painting is being emitted (script shader parameters of its backgrounds)
	// Counts what was drawn that changes without the display list changing (a shader reading TIME or the pointer, a Lottie, a canvas, a
	// video): a projected plane whose painting leaves it as it was is static (ViewportSpec::is_static).
	int dynamic_marks = 0;
	void note_shader(const CssShader *p_shader) {
		if (p_shader->uses_time) {
			cur_chunk->uses_time = true;
		}
		if (p_shader->uses_time || p_shader->wants_pointer) {
			dynamic_marks++;
		}
		if (p_shader->shader.is_valid()) {
			Vector<Ref<Shader>> &sh = cur_shaders();
			if (!sh.has(p_shader->shader)) {
				sh.push_back(p_shader->shader);
			}
		}
	}

	// html_pointer and html_hover for a shader drawing over p_area (in the space of the ops being emitted, under p_inner): the pointer in UV
	// of the area, mapped back through the transforms of the layers around it.
	// Inside a projected layer the pointer is mapped onto the plane first (p_projection: the matrix of the element being drawn, whose own
	// layer is not pushed yet; otherwise the enclosing projected layer's).
	void pointer_for(CssShaderImplicit &r_implicit, const CssShader &p_shader, const Rect2 &p_area, const Transform2D &p_inner = Transform2D(), const Matrix4 *p_projection = nullptr) {
		if (!p_shader.wants_pointer) {
			return;
		}
		cur_chunk->uses_pointer = true;
		dynamic_marks++;
		if (!ctx.pointer_valid || p_area.size.x <= 0.0f || p_area.size.y <= 0.0f) {
			return;
		}
		// Back through the projected layers around the area (outermost first): each one's plane is where the pointer is in the layer's
		// own coordinates, which the next one's outer transform is relative to.
		Vector2 point = ctx.pointer;
		Transform2D parent_base;
		for (const ProjectionLevel &level : proj_stack) {
			const Transform2D rel = parent_base.affine_inverse() * level.outer;
			if (Math::abs(rel.determinant()) < 1e-9f || !level.matrix.unproject_to_plane(rel.affine_inverse().xform(point), point)) {
				return; // the plane is edge on, or the pointer is on the horizon
			}
			parent_base = level.base;
		}
		Transform2D inner = parent_base.affine_inverse() * layer_transform * p_inner;
		if (p_projection) {
			// The element's own projection, whose layer is not pushed yet: its plane is inside what is pushed so far.
			const Transform2D rel = parent_base.affine_inverse() * layer_transform;
			if (Math::abs(rel.determinant()) < 1e-9f || !p_projection->unproject_to_plane(rel.affine_inverse().xform(point), point)) {
				return;
			}
			inner = p_inner;
		}
		if (Math::abs(inner.determinant()) < 1e-9f) {
			return;
		}
		const Vector2 local = inner.affine_inverse().xform(point);
		r_implicit.pointer = (local - p_area.position) / p_area.size;
		r_implicit.hover = r_implicit.pointer.x >= 0.0f && r_implicit.pointer.x <= 1.0f && r_implicit.pointer.y >= 0.0f && r_implicit.pointer.y <= 1.0f;
	}

	// The MaterialSpec of a shader() layer drawn over a rectangle of p_tile px (UV 0..1 across it), with the pointer read against p_area
	// (page space). The CSS arguments, then the element's script parameters over them.
	MaterialSpec make_shader_spec(const CssShader &p_shader, const BackgroundLayer &p_layer, const ComputedStyle &p_style, const Vector2 &p_tile, const Rect2 &p_area) {
		MaterialSpec spec;
		spec.material = p_shader.material;
		CssShaderImplicit implicit;
		implicit.size = p_tile;
		implicit.box = Rect2(Vector2(), p_tile);
		implicit.scale = ctx.raster_scale;
		pointer_for(implicit, p_shader, p_area);
		// HtmlElement.set_shader_parameter reaches the element's shader() backgrounds too, over what shader() gave.
		Vector<ShaderParam> over = p_layer.shader_args;
		if (ctx.script_shader_params && bg_node != INVALID_NODE) {
			const ScriptShaderParams *script = ctx.script_shader_params->getptr(bg_node);
			if (script && dom && dom->is_alive(bg_node, script->node_generation)) {
				for (const KeyValue<StringName, Variant> &kv : script->values) {
					ShaderParam sp;
					sp.name = kv.key;
					sp.value = kv.value;
					bool replaced = false;
					for (int i = 0; i < over.size(); i++) {
						if (over[i].name == sp.name) {
							over.write[i] = sp;
							replaced = true;
						}
					}
					if (!replaced) {
						over.push_back(sp);
					}
				}
			}
		}
		html_ui_css_shader_params(p_shader, p_style, over, implicit, ctx.base_path, ctx.gate, spec.params);
		spec.params_hash = html_ui_css_shader_hash(spec.params);
		return spec;
	}

	// A shader() layer as a picture (a texture) of p_size CSS px for a place that samples pixels: a mask layer, a border image. p_area is
	// where the picture lands on the page (what the pointer is read against). Null when the shader does not load. The pictures of a build
	// are numbered in the order they are asked for, which is what the next build of the same page finds them by (so a pointer that moves
	// updates them instead of making new ones).
	int picture_ordinal = 0;
	Ref<Texture2D> shader_picture(const BackgroundLayer &p_layer, const ComputedStyle *p_style, const Vector2 &p_size, const Rect2 &p_area) {
		if (!p_style || p_size.x <= 0.0f || p_size.y <= 0.0f) {
			return Ref<Texture2D>();
		}
		const CssShader *css_shader = html_ui_load_css_shader(p_layer.url, ctx.base_path, ctx.gate);
		if (!css_shader) {
			return Ref<Texture2D>();
		}
		note_shader(css_shader);
		const MaterialSpec spec = make_shader_spec(*css_shader, p_layer, *p_style, p_size, p_area);
		// The picture is rasterised at the device scale and the scale of the layers it is drawn under.
		const float scale = MAX(0.01f, ctx.raster_scale) * layer_raster_factor();
		if (incremental_mode) {
			abort_incremental(PAINT_REBUILD_SHADER_PICTURE_NEEDED);
			return Ref<Texture2D>();
		}
		cur_chunk->has_shader_pictures = true;
		const uint64_t slot = (uint64_t)(++picture_ordinal);
		Ref<Texture2D> picture = html_ui_shader_picture(ctx.picture_slot, slot, p_size, scale, spec, css_shader->uses_time, ctx.parent_viewport);
		if (picture.is_valid()) {
			cur_textures().push_back(picture); // the display list keeps it alive
		}
		return picture;
	}

	// A shader() background: the shader draws each tile (UV 0..1 across it), clipped to the layer's area. One MaterialSpec serves every tile.
	void emit_shader_image(const BackgroundLayer &p_layer, const ComputedStyle *p_style, const RoundedRect &p_clip, const Vector2 &p_pos, const Vector2 &p_tile, bool p_rep_x, bool p_rep_y) {
		if (!p_style) {
			return;
		}
		const CssShader *css_shader = html_ui_load_css_shader(p_layer.url, ctx.base_path, ctx.gate);
		if (!css_shader) {
			return; // refused, missing or not a shader that compiles (said once): nothing is drawn
		}
		// One spec serves every tile, unless the shader reads the pointer: then each tile has its own, with the pointer in that tile's UV.
		auto make_spec = [&](const Rect2 &p_area) { return make_shader_spec(*css_shader, p_layer, *p_style, p_tile, p_area); };
		note_shader(css_shader);
		const Rect2 area = p_clip.rect;
		float x0 = p_pos.x, y0 = p_pos.y;
		if (p_rep_x) {
			x0 = p_pos.x - Math::ceil((p_pos.x - area.position.x) / p_tile.x) * p_tile.x;
		}
		if (p_rep_y) {
			y0 = p_pos.y - Math::ceil((p_pos.y - area.position.y) / p_tile.y) * p_tile.y;
		}
		cur_chunk->has_shader_image_vis = true;
		Vector<Rect2> tiles;
		for (float y = y0; y < area.position.y + area.size.y; y += p_tile.y) {
			for (float x = x0; x < area.position.x + area.size.x; x += p_tile.x) {
				if (tiles.size() >= 2048) {
					break; // a 1px tile over a big area: stop rather than emit a million ops
				}
				const Rect2 tile(x, y, p_tile.x, p_tile.y);
				if (!visible.valid || visible.rect.intersects(tile)) {
					tiles.push_back(tile);
				}
				if (!p_rep_x) {
					break;
				}
			}
			if (!p_rep_y || tiles.size() >= 2048) {
				break;
			}
		}
		if (tiles.is_empty()) {
			return;
		}
		// The shader draws whole tiles: whatever sticks out of the area (and a rounded corner) is clipped, as a group.
		bool clipped = p_clip.is_rounded();
		for (const Rect2 &t : tiles) {
			clipped = clipped || !area.encloses(t);
		}
		const bool per_tile = css_shader->wants_pointer && tiles.size() > 1 && tiles.size() <= 256;
		if (!per_tile) {
			cur_materials().push_back(make_spec(Rect2(p_pos, p_tile)));
		}
		const int shared_index = cur_materials().size() - 1;
		if (clipped) {
			push_clip(p_clip, INVALID_BOX);
		}
		for (const Rect2 &t : tiles) {
			PaintOp op;
			op.type = PAINT_SHADER_IMAGE;
			op.shape.rect = t;
			if (per_tile) {
				cur_materials().push_back(make_spec(t));
				op.resource_index = cur_materials().size() - 1;
			} else {
				op.resource_index = shared_index;
			}
			emit(op);
		}
		if (clipped) {
			emit_simple(PAINT_POP_CLIP);
		}
	}

	// p_underlay: a colour this layer carries under itself (the background colour of a rounded box under its bottom layer). Blink paints the
	// colour and the bottom layer inside one anti-aliased clip, so the edge's coverage is applied to both together once; two separate draws
	// would each apply it, and the colour would show through the layer's partly covered edge pixels. Only a gradient and a url() image
	// take it (set underlay_used when they have); a layer that draws nothing leaves it to the caller.
	bool underlay_used = false;
	void emit_background_layer(const BackgroundLayer &p_layer, const RoundedRect &p_border, const RoundedRect &p_padding, const RoundedRect &p_content, bool p_nearest = false, const ComputedStyle *p_style = nullptr, const Color *p_underlay = nullptr) {
		const RoundedRect &clip = p_layer.clip == 1 ? p_padding : (p_layer.clip == 2 ? p_content : p_border);
		const RoundedRect &origin_shape = p_layer.origin == 0 ? p_border : (p_layer.origin == 2 ? p_content : p_padding);
		// The positioning area is snapped to whole pixels, as Blink snaps the box a background is placed in: a box that starts between two
		// pixels (the pieces of an inline box cut over lines do) gets its image on pixels, not blurred over two.
		Rect2 origin = origin_shape.rect;
		{
			const float left = Math::round(origin.position.x), top = Math::round(origin.position.y);
			const float right = Math::round(origin.position.x + origin.size.x), bottom = Math::round(origin.position.y + origin.size.y);
			if (right > left && bottom > top) {
				origin = Rect2(left, top, right - left, bottom - top);
			}
		}
		if (origin.size.x <= 0.0f || origin.size.y <= 0.0f || clip.rect.size.x <= 0.0f || clip.rect.size.y <= 0.0f) {
			return;
		}

		Vector2 image_size; // natural size, for url images
		ResolvedImage img;
		const SvgFile *svg = nullptr; // an .svg: no pixels until the tile's size is known
		if (p_layer.image_kind == BackgroundLayer::IMAGE_URL) {
			if (svg_is_svg_path(p_layer.url)) {
				svg = svg_load_file(p_layer.url, ctx.base_path, ctx.gate);
				if (!svg) {
					return;
				}
				image_size = svg_natural_size(svg->info, origin.size);
			} else {
				img = html_ui_resolve_image(html_ui_load_image(p_layer.url, ctx.base_path, ctx.gate));
				if (!img.is_valid()) {
					return;
				}
				// image-set() picks a file made for a denser screen: its pixels cover fewer CSS px.
				image_size = img.size / MAX(0.01f, p_layer.image_resolution);
			}
		}
		if (image_size.x <= 0.0f || image_size.y <= 0.0f) {
			if (p_layer.image_kind == BackgroundLayer::IMAGE_URL) {
				return;
			}
		}

		// The size of one tile (CSS Backgrounds 3 section 3.9).
		Vector2 tile;
		const bool has_ratio = p_layer.image_kind == BackgroundLayer::IMAGE_URL;
		if (p_layer.size_keyword != 0 && has_ratio) {
			const float sx = origin.size.x / image_size.x, sy = origin.size.y / image_size.y;
			const float s = p_layer.size_keyword == 1 ? MAX(sx, sy) : MIN(sx, sy);
			tile = image_size * s;
		} else if (p_layer.size_keyword != 0) {
			tile = origin.size; // Gradients have no ratio: cover and contain both fill the origin box.
		} else {
			const bool aw = p_layer.size[0].kind == Length::AUTO, ah = p_layer.size[1].kind == Length::AUTO;
			if (!aw) {
				tile.x = p_layer.size[0].resolve(origin.size.x);
			}
			if (!ah) {
				tile.y = p_layer.size[1].resolve(origin.size.y);
			}
			if (aw && ah) {
				tile = has_ratio ? image_size : origin.size;
			} else if (aw) {
				tile.x = has_ratio ? tile.y * image_size.x / image_size.y : origin.size.x;
			} else if (ah) {
				tile.y = has_ratio ? tile.x * image_size.y / image_size.x : origin.size.y;
			}
		}
		if (tile.x <= 0.0f || tile.y <= 0.0f) {
			return;
		}
		const bool rep_x = p_layer.repeat_x != 1, rep_y = p_layer.repeat_y != 1;
		// `round` rescales the tile so a whole number fits; `space` is drawn as `repeat`.
		if (p_layer.repeat_x == 3) {
			tile.x = origin.size.x / MAX(1.0f, Math::round(origin.size.x / tile.x));
		}
		if (p_layer.repeat_y == 3) {
			tile.y = origin.size.y / MAX(1.0f, Math::round(origin.size.y / tile.y));
		}
		Vector2 pos = origin.position + Vector2(resolve_pos(p_layer.position[0], origin.size.x - tile.x), resolve_pos(p_layer.position[1], origin.size.y - tile.y));
		if (p_layer.image_kind == BackgroundLayer::IMAGE_URL) {
			pos = Vector2(Math::round(pos.x), Math::round(pos.y)); // a picture is placed on whole pixels (Blink snaps the tile's phase)
		}

		if (p_layer.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			PaintOp op;
			op.type = PAINT_GRADIENT;
			op.shape = clip;
			op.src_rect = Rect2(pos, tile);
			op.repeat_flags = (rep_x ? 1 : 0) | (rep_y ? 2 : 0);
			op.gradient_index = cur_gradients().size();
			cur_gradients().push_back(p_layer.gradient);
			if (p_underlay) {
				op.color = *p_underlay;
				underlay_used = true;
			}
			emit(op);
			return;
		}

		if (p_layer.image_kind == BackgroundLayer::IMAGE_SHADER) {
			emit_shader_image(p_layer, p_style, clip, pos, tile, rep_x, rep_y);
			return;
		}

		if (svg) {
			Ref<Texture2D> tex = raster_svg(svg->source, tile, Vector2(-1, -1), svg->hash);
			if (tex.is_null()) {
				return;
			}
			img = html_ui_resolve_image(tex);
		}
		const Vector2 src_size = img.size; // the texture's pixels, whatever the CSS size they stand for

		// Images: one op per visible tile, each clipped to the area rectangle (a rounded area gets one clip around all).
		const bool rounded = clip.is_rounded();
		if (rounded) {
			push_clip(clip, INVALID_BOX);
		}
		const Rect2 area = clip.rect;
		if (rounded && p_underlay) {
			PaintOp under;
			under.type = PAINT_BOX;
			under.shape.rect = area;
			under.color = *p_underlay;
			emit(under);
			underlay_used = true;
		}
		float x0 = pos.x, y0 = pos.y;
		if (rep_x) {
			x0 = pos.x - Math::ceil((pos.x - area.position.x) / tile.x) * tile.x;
		}
		if (rep_y) {
			y0 = pos.y - Math::ceil((pos.y - area.position.y) / tile.y) * tile.y;
		}
		int count = 0;
		for (float y = y0; y < area.position.y + area.size.y; y += tile.y) {
			for (float x = x0; x < area.position.x + area.size.x; x += tile.x) {
				if (++count > 2048) {
					break; // A 1px tile over a big area: stop rather than emit a million ops.
				}
				emit_image(img, Rect2(x, y, tile.x, tile.y), Rect2(Vector2(), src_size), p_nearest, &area);
				if (!rep_x) {
					break;
				}
			}
			if (!rep_y) {
				break;
			}
		}
		if (rounded) {
			emit_simple(PAINT_POP_CLIP);
		}
	}

	// ---- border-image (CSS Backgrounds 3 section 6) ----

	// Where the tiles of one axis of a region go: (start, size) pairs along a run of p_len px, for tiles of natural size p_tile.
	static void axis_tiles(float p_len, float p_tile, uint8_t p_rule, LocalVector<Vector2> &r_out) {
		r_out.clear();
		if (p_len <= 0.0f) {
			return;
		}
		if (p_rule == 0 || p_tile <= 0.0f) { // stretch
			r_out.push_back(Vector2(0.0f, p_len));
		} else if (p_rule == 1) { // repeat: the pattern is centred, the tiles at both ends are cut
			float start = (p_len - p_tile) * 0.5f;
			while (start > 0.0f) {
				start -= p_tile;
			}
			for (float x = start; x < p_len && r_out.size() < 1024; x += p_tile) {
				r_out.push_back(Vector2(x, p_tile));
			}
		} else if (p_rule == 2) { // round: a whole number of tiles, rescaled to fit
			const int n = MAX(1, (int)Math::round(p_len / p_tile));
			const float size = p_len / (float)n;
			for (int i = 0; i < n && i < 1024; i++) {
				r_out.push_back(Vector2(i * size, size));
			}
		} else { // space: a whole number of tiles, the rest shared between them
			const int n = (int)Math::floor(p_len / p_tile + 0.0001f);
			if (n <= 0) {
				return;
			}
			const float gap = n > 1 ? (p_len - n * p_tile) / (float)(n - 1) : 0.0f;
			for (int i = 0; i < n && i < 1024; i++) {
				r_out.push_back(Vector2(n > 1 ? i * (p_tile + gap) : (p_len - p_tile) * 0.5f, p_tile));
			}
		}
	}

	// A piece of the border image source: the part p_src of it (px of the image CSS sees) stretched over p_dest, inside p_clip.
	void emit_border_image_piece(const BackgroundLayer &p_source, const ResolvedImage &p_img, const Vector2 &p_image_size, const Rect2 &p_dest, const Rect2 &p_src, const Rect2 &p_clip, bool p_nearest) {
		if (p_source.image_kind == BackgroundLayer::IMAGE_URL || p_source.image_kind == BackgroundLayer::IMAGE_SHADER) {
			// A piece drawn at its own size on whole pixels samples exactly what is there. A scaled one gets a texture of its own, so
			// its edge pixels do not blend with the next piece of the image.
			const Vector2 k = p_dest.size / p_src.size;
			const bool unit = Math::abs(k.x - 1.0f) < 0.0001f && Math::abs(k.y - 1.0f) < 0.0001f;
			if (!unit && !p_nearest && p_img.texture.is_valid() && p_img.region.size == p_img.size) {
				Ref<Texture2D> piece = html_ui_region_texture(p_img.texture, p_src);
				if (piece.is_valid()) {
					ResolvedImage whole = html_ui_resolve_image(piece);
					if (whole.is_valid()) {
						// Holding a reference: the display list's lifetime is the cache's, which is cleared with the images.
						emit_image(whole, p_dest, Rect2(Vector2(), whole.size), false, &p_clip);
						return;
					}
				}
			}
			// A scaled piece of a picture that cannot be cut out (a shader's, which only the GPU has): its source rectangle is taken in half a
			// texel on every side, so the filter's footprint at the piece's edge stays inside the piece and does not blend in the next
			// one (Chrome clamps to the source rectangle; this is the same to within a quarter texel inside it).
			Rect2 src = p_src;
			if (!unit && !p_nearest) {
				const Vector2 inset(MIN(0.5f, src.size.x * 0.25f), MIN(0.5f, src.size.y * 0.25f));
				src = Rect2(src.position + inset, src.size - inset * 2.0f);
			}
			emit_image(p_img, p_dest, src, p_nearest, &p_clip);
			return;
		}
		// A gradient has no pixels: lay its box so that the part p_src lands on p_dest, and clip to the piece.
		const Rect2 clip = p_dest.intersection(p_clip);
		if (clip.size.x <= 0.0f || clip.size.y <= 0.0f) {
			return;
		}
		const Vector2 k = p_dest.size / p_src.size;
		PaintOp op;
		op.type = PAINT_GRADIENT;
		op.shape.rect = clip;
		op.src_rect = Rect2(p_dest.position - p_src.position * k, p_image_size * k);
		op.gradient_index = cur_gradients().size();
		cur_gradients().push_back(p_source.gradient);
		emit(op);
	}

	// Loads the border image source. False when the element has none, or it does not load (the border-style then draws instead).
	bool prepare_border_image(const ComputedStyle &p_style, ResolvedImage &r_img) {
		const BackgroundLayer &src = p_style.effects().border_image_source;
		if (src.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			return true;
		}
		if (src.image_kind == BackgroundLayer::IMAGE_SHADER) {
			// Drawn into a picture in emit_border_image(), where the border image area (the size it has) is known.
			return html_ui_load_css_shader(src.url, ctx.base_path, ctx.gate) != nullptr;
		}
		if (src.image_kind != BackgroundLayer::IMAGE_URL) {
			return false;
		}
		bi_svg = nullptr;
		if (svg_is_svg_path(src.url)) {
			// Rasterised in emit_border_image(), where the border image area (the size an SVG with no size of its own takes) is known.
			bi_svg = svg_load_file(src.url, ctx.base_path, ctx.gate);
			return bi_svg != nullptr;
		}
		r_img = html_ui_resolve_image(html_ui_load_image(src.url, ctx.base_path, ctx.gate));
		if (r_img.is_valid()) {
			r_img.css_size = r_img.size / MAX(0.01f, src.image_resolution); // image-set(): a denser file covers fewer CSS px
		}
		return r_img.is_valid();
	}
	const SvgFile *bi_svg = nullptr; // the SVG prepare_border_image() found, for the emit_border_image() that follows

	void emit_border_image(const Box &p_box, const ComputedStyle &p_style, const ResolvedImage &p_loaded) {
		const BackgroundLayer &source = p_style.effects().border_image_source;
		ResolvedImage p_img = p_loaded;
		const float bw[4] = { p_box.border.top, p_box.border.right, p_box.border.bottom, p_box.border.left };
		// The border image area: the border box grown by border-image-outset (which never moves the layout).
		float outset[4] = {};
		border_image_outsets(p_style, p_box.border, outset);
		Rect2 area = p_box.border_rect;
		area.position -= Vector2(outset[3], outset[0]);
		area.size += Vector2(outset[1] + outset[3], outset[0] + outset[2]);
		if (area.size.x <= 0.0f || area.size.y <= 0.0f) {
			return;
		}
		if (source.image_kind == BackgroundLayer::IMAGE_URL && svg_is_svg_path(source.url)) {
			if (!bi_svg) {
				return;
			}
			const Vector2 natural = svg_natural_size(bi_svg->info, area.size);
			p_img = html_ui_resolve_image(raster_svg(bi_svg->source, natural, Vector2(-1, -1), bi_svg->hash));
			if (!p_img.is_valid()) {
				return;
			}
			p_img.css_size = natural;
		}
		if (source.image_kind == BackgroundLayer::IMAGE_SHADER) {
			// A shader has no size of its own: like a gradient it is as big as the border image area, drawn into a picture of that size.
			p_img = html_ui_resolve_image(shader_picture(source, &p_style, area.size, area));
			if (!p_img.is_valid()) {
				return;
			}
			p_img.css_size = area.size;
		}
		// The image CSS sees: its own size in CSS px (a denser image-set() file or an SVG raster covers fewer of them than it has
		// pixels), or for a gradient the border image area. Slices, widths and tiles are worked out in it; only the source
		// rectangles go back to pixels.
		const bool has_pixels = source.image_kind == BackgroundLayer::IMAGE_URL || source.image_kind == BackgroundLayer::IMAGE_SHADER;
		const Vector2 isz = has_pixels ? (p_img.css_size.x > 0.0f ? p_img.css_size : p_img.size) : area.size;
		const Vector2 px_per_css = has_pixels ? p_img.size / isz : Vector2(1, 1);
		LocalVector<BorderImagePiece> pieces;
		border_image_pieces(p_style.effects().border_image_slice, p_style.effects().border_image_width, p_style.effects().border_image_repeat_x, p_style.effects().border_image_repeat_y, bw, area, isz, pieces);
		const bool nearest = p_style.image_rendering >= 3;
		for (const BorderImagePiece &piece : pieces) {
			emit_border_image_piece(source, p_img, isz, piece.dest, Rect2(piece.src.position * px_per_css, piece.src.size * px_per_css), piece.clip, nearest);
		}
	}

	// One tile of a border image: where it goes (page px), the part of the image it shows (CSS px of the image) and the region it is
	// cut to (tiles at the ends of an edge are partial).
	struct BorderImagePiece {
		Rect2 dest;
		Rect2 src;
		Rect2 clip;
	};

	// The nine regions of a border image area and the tiles in each (CSS Backgrounds 3 section 6.1): p_isz is the image's size in CSS px,
	// p_bw the border widths (a number in the widths multiplies them).
	void border_image_pieces(const BorderImageSlice &p_slice, const BorderImageEdges &p_widths, uint8_t p_rule_x, uint8_t p_rule_y, const float p_bw[4], const Rect2 &p_area, const Vector2 &p_isz, LocalVector<BorderImagePiece> &r_out) {
		const Rect2 area = p_area;
		const Vector2 isz = p_isz;
		const float *bw = p_bw;
		// Slices: numbers are px of the image, percentages of its width (left, right) or height (top, bottom); never past the edge.
		float slice[4] = {};
		for (int i = 0; i < 4; i++) {
			const float basis = (i & 1) ? isz.x : isz.y;
			const Length &l = p_slice.value[i];
			slice[i] = CLAMP(l.percent != 0.0f ? l.percent * basis / 100.0f : l.px, 0.0f, basis);
		}
		// Widths: a number multiplies the border width, auto is the slice, a percentage is of the area.
		float w[4] = {};
		for (int i = 0; i < 4; i++) {
			const BorderImageEdge &e = p_widths.side[i];
			switch (e.kind) {
				case BorderImageEdge::NUMBER:
					w[i] = e.number * bw[i];
					break;
				case BorderImageEdge::AUTO:
					w[i] = slice[i];
					break;
				default:
					w[i] = e.length.resolve((i & 1) ? area.size.x : area.size.y);
					break;
			}
			w[i] = MAX(w[i], 0.0f);
		}
		// Widths that do not fit the area shrink together.
		float f = 1.0f;
		if (w[1] + w[3] > area.size.x) {
			f = MIN(f, area.size.x / (w[1] + w[3]));
		}
		if (w[0] + w[2] > area.size.y) {
			f = MIN(f, area.size.y / (w[0] + w[2]));
		}
		for (int i = 0; i < 4 && f < 1.0f; i++) {
			w[i] *= f;
		}
		const float xs[4] = { (float)area.position.x, (float)(area.position.x + w[3]), (float)(area.position.x + area.size.x - w[1]), (float)(area.position.x + area.size.x) };
		const float ys[4] = { (float)area.position.y, (float)(area.position.y + w[0]), (float)(area.position.y + area.size.y - w[2]), (float)(area.position.y + area.size.y) };
		const float sxs[4] = { 0.0f, (float)slice[3], (float)(isz.x - slice[1]), (float)isz.x };
		const float sys[4] = { 0.0f, (float)slice[0], (float)(isz.y - slice[2]), (float)isz.y };
		// The scale of the edge tiles: an edge of the image is scaled so that it is as thick as its border. The middle follows
		// the top (or bottom) edge horizontally and the left (or right) vertically.
		auto scale_of = [&](int a, int b) { return slice[a] > 0.0f && w[a] > 0.0f ? w[a] / slice[a] : (slice[b] > 0.0f && w[b] > 0.0f ? w[b] / slice[b] : 1.0f); };
		const float mid_scale_x = scale_of(0, 2);
		const float mid_scale_y = scale_of(3, 1);
		const uint8_t rule_x = p_rule_x, rule_y = p_rule_y;
		LocalVector<Vector2> tiles_x, tiles_y;
		for (int row = 0; row < 3; row++) {
			for (int col = 0; col < 3; col++) {
				if (row == 1 && col == 1 && !p_slice.fill) {
					continue;
				}
				const Rect2 dest(xs[col], ys[row], xs[col + 1] - xs[col], ys[row + 1] - ys[row]);
				const Rect2 src(sxs[col], sys[row], sxs[col + 1] - sxs[col], sys[row + 1] - sys[row]);
				if (dest.size.x <= 0.0f || dest.size.y <= 0.0f || src.size.x <= 0.0f || src.size.y <= 0.0f) {
					continue;
				}
				// Tile sizes along each axis: stretched where the region is a corner or the rule says so.
				const bool tile_x = col == 1, tile_y = row == 1;
				float tw = dest.size.x, th = dest.size.y;
				if (tile_x) {
					tw = src.size.x * (row == 1 ? mid_scale_x : dest.size.y / src.size.y);
				}
				if (tile_y) {
					th = src.size.y * (col == 1 ? mid_scale_y : dest.size.x / src.size.x);
				}
				axis_tiles(dest.size.x, tw, tile_x ? rule_x : 0, tiles_x);
				axis_tiles(dest.size.y, th, tile_y ? rule_y : 0, tiles_y);
				int count = 0;
				for (const Vector2 &ty : tiles_y) {
					for (const Vector2 &tx : tiles_x) {
						if (++count > 2048) {
							break;
						}
						BorderImagePiece piece;
						piece.dest = Rect2(dest.position + Vector2(tx.x, ty.x), Vector2(tx.y, ty.y));
						piece.src = src;
						piece.clip = dest;
						r_out.push_back(piece);
					}
				}
			}
		}
	}

	// ---- Shadows ----

	void emit_shadows(const ComputedStyle &p_style, const RoundedRect &p_shape, bool p_inset) {
		// The first shadow is on top, so paint the list backwards.
		for (int i = p_style.box_shadow.size() - 1; i >= 0; i--) {
			const Shadow &sh = p_style.box_shadow[i];
			if (sh.inset != p_inset || sh.color.a <= 0.0f) {
				continue;
			}
			PaintOp op;
			op.type = PAINT_SHADOW;
			op.shape = p_shape;
			op.xw().shadow = sh;
			emit(op);
		}
	}

	// ---- Collapsed borders (border-collapse: collapse) ----

	// A border-collapse table's lines, one rectangle to each segment of a grid line as Blink paints them (TablePainter::PaintCollapsedBorders,
	// resolved by resolve_collapsed_borders()): the rectangle is snapped to whole pixels and drawn as a border of that one side, so a
	// dashed line is fitted to the segment. A cell's own border radius never reaches these lines.
	void emit_collapsed_borders(BoxId p_table) {
		const ComputedStyle *st = box(p_table).style;
		if (!st || (st->display != DISPLAY_TABLE && st->display != DISPLAY_INLINE_TABLE) || !st->border_collapse || st->visibility != VISIBILITY_VISIBLE) {
			return;
		}
		const CollapsedGrid *cg = tree.collapsed_grids.getptr(p_table);
		if (!cg || cg->col_lines.is_empty() || cg->row_lines.is_empty()) {
			return;
		}
		// Blink adds LayoutUnits (1/64 px): the table's place, the grid line's offset in it and a joint's shift each lose what is below that.
		const Vector2 origin(layout_unit_floor(box(p_table).border_rect.position.x), layout_unit_floor(box(p_table).border_rect.position.y));
		for (const CollapsedEdge &e : cg->edges) {
			const ComputedStyle *es = box(e.box).style;
			if (!es || e.line >= (e.horizontal ? (int)cg->row_lines.size() : (int)cg->col_lines.size()) || e.seg + 1 >= (e.horizontal ? (int)cg->col_lines.size() : (int)cg->row_lines.size())) {
				continue;
			}
			float x0, y0, x1, y1;
			if (e.horizontal) {
				const float y = origin.y + layout_unit_floor(cg->row_lines[e.line]);
				y0 = y - e.width / 2.0f;
				y1 = y + e.width / 2.0f;
				x0 = origin.x + layout_unit_floor(cg->col_lines[e.seg]) + e.start_shift;
				x1 = origin.x + layout_unit_floor(cg->col_lines[e.seg + 1]) + e.end_shift;
			} else {
				const float x = origin.x + layout_unit_floor(cg->col_lines[e.line]);
				x0 = x - e.width / 2.0f;
				x1 = x + e.width / 2.0f;
				y0 = origin.y + layout_unit_floor(cg->row_lines[e.seg]) + e.start_shift;
				y1 = origin.y + layout_unit_floor(cg->row_lines[e.seg + 1]) + e.end_shift;
			}
			// Blink's ToPixelSnappedRect: each edge to the nearest pixel, the size the difference.
			x0 = Math::round(x0);
			y0 = Math::round(y0);
			x1 = Math::round(x1);
			y1 = Math::round(y1);
			if (x1 <= x0 || y1 <= y0) {
				continue;
			}
			const int side = e.horizontal ? 0 : 3;
			PaintOp op;
			op.type = PAINT_BOX;
			op.color = Color(0, 0, 0, 0);
			op.shape.rect = Rect2(x0, y0, x1 - x0, y1 - y0);
			op.border_widths[side] = e.horizontal ? y1 - y0 : x1 - x0;
			op.border_colors[side] = es->border_color[e.side];
			op.border_styles[side] = es->border_style[e.side];
			emit(op);
		}
	}

	// ---- One box's own painting: shadows, background, borders, replaced content, outline (deferred) ----

	Box native_square_box; // the square a native check box or radio is drawn in (emit_own)
	void emit_own(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || b.anonymous) {
			return;
		}
		struct NodeScope {
			NodeId &ref;
			NodeId saved = INVALID_NODE;
			NodeScope(NodeId &p_ref, NodeId p_node) :
					ref(p_ref), saved(p_ref) {
				ref = p_node;
			}
			~NodeScope() { ref = saved; }
		} node_scope(bg_node, b.node);
		// A block cut over columns paints each piece with its own edges (box-decoration-break: slice): the block-start edge on the
		// first, the block-end edge on the last.
		auto paint_piece = [&](const Box &fb_laid_out, bool piece_first, bool piece_last, bool whole) {
			// A native check box or radio is drawn as a square of its shorter side, centred in its box (native_check.h).
			const Box *frame_box = &fb_laid_out;
			if (dom && b.pseudo == PSEUDO_ELEMENT_NONE && fb_laid_out.border_rect.size.x != fb_laid_out.border_rect.size.y && is_native_check_box(*dom, b.node, *st)) {
				const Vector2 sz = fb_laid_out.border_rect.size;
				const float side = MIN(sz.x, sz.y);
				native_square_box = fb_laid_out;
				native_square_box.border_rect = Rect2(fb_laid_out.border_rect.position + (sz - Vector2(side, side)) / 2.0f, Vector2(side, side));
				frame_box = &native_square_box;
			}
			const Box &fb = *frame_box;
			RoundedRect border = make_border_shape(fb, *st);
			// box-decoration-break: clone: every piece is a box of its own, with all its edges and its corners rounded.
			const bool clone_edges = st->effects().box_decoration_break == 1;
			if (!piece_first && !clone_edges) {
				border.radii[0] = border.radii[1] = Vector2();
			}
			if (!piece_last && !clone_edges) {
				border.radii[2] = border.radii[3] = Vector2();
			}
			// A fieldset's rendered legend (HTML Rendering 15.5.12): the border starts at the middle of the legend and is broken where it is.
			bool legend_gap = false;
			Rect2 legend_rect;
			if (dom && b.node != INVALID_NODE && dom->is_alive(b.node) && dom->get(b.node).tag == SNAME("fieldset") && piece_first) {
				for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
					const Box &cb = box(c);
					if (cb.node != INVALID_NODE && !cb.anonymous && dom->get(cb.node).type == NODE_ELEMENT && dom->get(cb.node).tag == SNAME("legend")) {
						legend_rect = cb.border_rect;
						const float dy = (legend_rect.size.y - fb.border.top) * 0.5f;
						if (dy > 0.0f && cb.style && cb.style->position != POSITION_ABSOLUTE && cb.style->position != POSITION_FIXED && cb.style->float_side == 0) {
							border.rect.position.y += dy;
							border.rect.size.y -= dy;
							legend_gap = fb.border.top > 0.0f;
						}
						break;
					}
				}
			}
			const RoundedRect padding = inset_shape(border, fb.border);
			const RoundedRect content = inset_shape(padding, fb.padding);

			emit_shadows(*st, border, false);

			const bool skip_bg = p_id == propagated_bg_box;
			const bool has_bg_color = !skip_bg && st->background_color.a > 0.0f;
			const bool has_layers = !skip_bg && !st->background_layers.is_empty();
			bool has_inset = false;
			for (const Shadow &sh : st->box_shadow) {
				has_inset = has_inset || (sh.inset && sh.color.a > 0.0f);
			}
			// A border image that loads replaces the border drawn from the border-style.
			ResolvedImage bi_img;
			// (A table with collapsed borders and its cells draw the collapsed border: Chrome ignores a border image there.)
			const bool use_bi = !b.has_border_override && prepare_border_image(*st, bi_img);
			PaintOp border_op = make_box_op(fb, *st, border, false, true);
			bool has_border = false;
			for (int i = 0; i < 4; i++) {
				has_border = has_border || border_op.border_widths[i] > 0.0f;
			}
			has_border = has_border && !use_bi;
			Ref<StyleBox> stylebox;
			if (!st->game().godot_stylebox.is_empty()) {
				stylebox = html_ui_load_stylebox(st->game().godot_stylebox, ctx.base_path, ctx.gate);
			}
			// HtmlElement.on_draw() (task 641): the script's drawing goes where a -godot-stylebox does, after it. A box whose element is gone
			// (the node was freed and its slot reused) is not drawn.
			Ref<StyleBox> element_draw = clips(p_id) ? Ref<StyleBox>() : element_draw_of(b); // (a clipping box draws it inside its clip)

			if (!legend_gap && !has_layers && !has_inset && stylebox.is_null() && element_draw.is_null() && (has_bg_color || has_border)) {
				// The common case in one op: background and borders of the same SDF.
				PaintOp op = make_box_op(fb, *st, border, has_bg_color, !use_bi);
				emit(op);
			} else {
				// background-blend-mode: the layers blend with what is under them in the element's background only (Compositing 1), so
				// the background is an isolated picture of its own and each layer that blends is a viewport layer inside it. Only where
				// the engine can hold a picture (not inside a canvas group).
				bool blend_bg = false;
				if (has_layers && real_depth == 0) {
					for (const BackgroundLayer &l : st->background_layers) {
						blend_bg = blend_bg || l.blend_mode != BLEND_NORMAL;
					}
				}
				const int bg_viewport = blend_bg ? add_rect_viewport(border.rect, BLEND_NORMAL) : -1;
				// A rounded background: Chrome blends the layers as plain rectangles and clips the blended result once. Clipping each
				// layer (and the colour) to the rounded shape first gives every edge pixel a partial coverage that is blended, so the rim
				// holds a mix of the unblended colours and the blend. So the layers inside the picture are rectangles and the picture
				// itself is drawn through the rounded clip. Only when every layer clips to the border box (the shape the colour has).
				bool clip_blended = bg_viewport >= 0 && border.is_rounded();
				if (clip_blended) {
					for (const BackgroundLayer &l : st->background_layers) {
						clip_blended = clip_blended && l.clip == 0;
					}
				}
				RoundedRect inner_border = border, inner_padding = padding, inner_content = content;
				if (clip_blended) {
					for (int i = 0; i < 4; i++) {
						inner_border.radii[i] = Vector2();
						inner_padding.radii[i] = Vector2();
						inner_content.radii[i] = Vector2();
					}
					push_clip(border, p_id);
					group_depth++; // a rounded clip is a canvas group, as the overflow clip's
					real_depth++;
				}
				if (bg_viewport >= 0) {
					push_layer(p_id, 1.0f, Transform2D(), -1, cur_viewports()[bg_viewport].rect, -1, bg_viewport);
				}
				// The colour goes under the bottom layer, inside that layer's own coverage, when both clip to the rounded border box.
				const Color fold_colour = st->background_color;
				bool fold_underlay = has_bg_color && has_layers && bg_viewport < 0 && border.is_rounded();
				if (fold_underlay) {
					const BackgroundLayer &bottom = st->background_layers[st->background_layers.size() - 1];
					fold_underlay = bottom.clip == 0 && bottom.blend_mode == BLEND_NORMAL && (bottom.image_kind == BackgroundLayer::IMAGE_GRADIENT || bottom.image_kind == BackgroundLayer::IMAGE_URL);
				}
				if (has_bg_color && !fold_underlay) {
					emit(make_box_op(fb, *st, inner_border, true, false));
				}
				if (has_layers) {
					for (int i = st->background_layers.size() - 1; i >= 0; i--) {
						const int blend_viewport = bg_viewport >= 0 && st->background_layers[i].blend_mode != BLEND_NORMAL ? add_rect_viewport(border.rect, st->background_layers[i].blend_mode) : -1;
						if (blend_viewport >= 0) {
							push_layer(p_id, 1.0f, Transform2D(), -1, cur_viewports()[blend_viewport].rect, -1, blend_viewport);
						}
						const bool fold = fold_underlay && i == st->background_layers.size() - 1;
						underlay_used = false;
						emit_background_layer(st->background_layers[i], inner_border, inner_padding, inner_content, st->image_rendering >= 3, st, fold ? &fold_colour : nullptr);
						if (fold && !underlay_used) {
							emit(make_box_op(fb, *st, inner_border, true, false)); // the layer drew nothing: only the colour is left
						}
						if (blend_viewport >= 0) {
							emit_simple(PAINT_POP_LAYER, p_id);
						}
					}
				}
				if (bg_viewport >= 0) {
					emit_simple(PAINT_POP_LAYER, p_id);
				}
				if (clip_blended) {
					emit_simple(PAINT_POP_CLIP, p_id);
					group_depth--;
					real_depth--;
				}
				if (stylebox.is_valid()) {
					PaintOp op;
					op.type = PAINT_STYLEBOX;
					op.box = p_id;
					op.shape.rect = border.rect;
					op.resource_index = cur_styleboxes().size();
					cur_styleboxes().push_back(stylebox);
					emit(op);
				}
				if (element_draw.is_valid()) {
					PaintOp op;
					op.type = PAINT_STYLEBOX;
					op.box = p_id;
					op.shape.rect = border.rect;
					op.resource_index = cur_styleboxes().size();
					cur_styleboxes().push_back(element_draw);
					emit(op);
				}
				if (has_inset) {
					emit_shadows(*st, padding, true);
				}
				if (has_border && legend_gap) {
					// Three pieces of the one border: left of the legend, right of it, and under the top edge where the legend is.
					const Rect2 r = border.rect.grow(1.0f);
					const float band = border.rect.position.y + fb.border.top;
					const Rect2 pieces[3] = {
						Rect2(r.position, Vector2(legend_rect.position.x - r.position.x, r.size.y)),
						Rect2(Vector2(legend_rect.position.x + legend_rect.size.x, r.position.y), Vector2(r.position.x + r.size.x - legend_rect.position.x - legend_rect.size.x, r.size.y)),
						Rect2(Vector2(legend_rect.position.x, band), Vector2(legend_rect.size.x, r.position.y + r.size.y - band)),
					};
					for (const Rect2 &piece : pieces) {
						if (piece.size.x <= 0.0f || piece.size.y <= 0.0f) {
							continue;
						}
						RoundedRect clip;
						clip.rect = piece;
						push_clip(clip, p_id);
						emit(border_op);
						emit_simple(PAINT_POP_CLIP, p_id);
					}
				} else if (has_border) {
					emit(border_op);
				}
			}
			if (use_bi) {
				emit_border_image(fb, *st, bi_img);
			}
			if (st->edge_color.a > 0.0f) {
				// The native look's 1px edge (-godot-edge-color): a ring on the outermost pixel of the border box, over the background.
				PaintOp edge = make_box_op(fb, *st, border, false, false);
				for (int i = 0; i < 4; i++) {
					edge.border_widths[i] = 1.0f;
					edge.border_colors[i] = st->edge_color;
					edge.border_styles[i] = BORDER_SOLID;
				}
				emit(edge);
			}

			if (whole) {
				emit_replaced_content(p_id, *st, content);
			}
		};
		if (st->visibility == VISIBILITY_VISIBLE) {
			if (b.block_fragments.size() >= 2) {
				for (int piece = 0; piece < (int)b.block_fragments.size(); piece++) {
					const InlineFragment &frag = b.block_fragments[piece];
					Box fragment_box;
					fragment_box.border_rect = frag.border_rect;
					fragment_box.border = b.border;
					fragment_box.padding = b.padding;
					if (!frag.first && st->effects().box_decoration_break != 1) {
						fragment_box.border.top = 0.0f;
						fragment_box.padding.top = 0.0f;
					}
					if (!frag.last && st->effects().box_decoration_break != 1) {
						fragment_box.border.bottom = 0.0f;
						fragment_box.padding.bottom = 0.0f;
					}
					paint_piece(fragment_box, frag.first, frag.last, false);
				}
			} else {
				paint_piece(b, true, true, true);
			}
		}
		if (!b.column_rules.is_empty() && st->visibility == VISIBILITY_VISIBLE) {
			for (const Rect2 &rule : b.column_rules) {
				PaintOp op;
				op.type = PAINT_BOX;
				op.color = Color(0, 0, 0, 0);
				op.shape.rect = rule;
				op.border_widths[3] = rule.size.x;
				op.border_colors[3] = st->column_rule_color;
				op.border_styles[3] = st->column_rule_style;
				emit(op);
			}
		}

		// Outline / focus ring: deferred to the end of the stacking context.
		emit_outline(p_id, b, *st, outline_ops.size());
	}

	// Chrome 159's ring is two strokes of this width with their middles 1px apart: a contrast one outside, then the outline's colour
	// over it, so 2px of colour and 1px of white (near black in a dark scheme) show.
	static constexpr float FOCUS_RING_WIDTH = 2.0f;
	static constexpr float FOCUS_RING_RADIUS = 3.0f; // the ring's own corners (Chrome's stroke width), and the least an author's radius gives it
	static constexpr float THEME_PART_RADIUS = 2.0f; // Chrome's theme: check box, push button, text field

	// What Chrome's theme draws an unstyled control as, as far as an outline's shape goes. Its own corners are not in Chrome's computed
	// style (a radio button's and a list box's are), so an outline there is square though the UA sheet rounds what is drawn.
	enum ThemePart {
		THEME_NONE, // no control, or one `appearance` or an author border took out of the theme
		THEME_ROUNDED, // text fields, textarea, buttons, colour well, check box
		THEME_RADIO,
		THEME_SQUARE, // select, range, file input
		THEME_SWITCH, // our extension (Chrome has no switch): a pill, followed like a radio button's circle
		THEME_LIST_BOX, // keeps its computed radius
	};

	ThemePart theme_part(NodeId p_node, const ComputedStyle &p_style) const {
		if (!dom || p_node == INVALID_NODE || p_style.appearance != 0 || !dom->is_alive(p_node)) {
			return THEME_NONE;
		}
		const Node &n = dom->get(p_node);
		if (n.type != NODE_ELEMENT || n.internal) {
			return THEME_NONE;
		}
		if (n.tag == SNAME("button") || n.tag == SNAME("textarea")) {
			return THEME_ROUNDED;
		}
		if (n.tag == SNAME("select")) {
			const String *size = dom->get_attribute(p_node, SNAME("size"));
			return dom->has_attribute(p_node, SNAME("multiple")) || (size && size->to_int() > 1) ? THEME_LIST_BOX : THEME_SQUARE;
		}
		if (n.tag != SNAME("input")) {
			return THEME_NONE;
		}
		const String *attribute = dom->get_attribute(p_node, SNAME("type"));
		const String type = attribute ? attribute->strip_edges().to_lower() : String();
		if (type == "radio") {
			return THEME_RADIO;
		}
		if (type == "range" || type == "file" || type == "image") {
			return THEME_SQUARE;
		}
		if (type == "checkbox" && dom->has_attribute(p_node, SNAME("switch"))) {
			return THEME_SWITCH;
		}
		return THEME_ROUNDED;
	}

	// The outline of a box, with the geometry of p_geometry (the box itself, or one line's fragment of an inline box). The default focus ring is
	// the user agent sheet's `:focus-visible` outline, so `outline: none` (or 0) on a page removes it, as in a browser: nothing is painted here for
	// a box with no outline.
	// p_under_at is where in outline_ops the ring's contrast stroke goes: under the colour of every line of an inline box.
	void emit_outline(BoxId p_id, const Box &p_geometry, const ComputedStyle &p_style, int p_under_at) {
		const ComputedStyle *st = &p_style;
		if (st->outline_style != BORDER_NONE && st->outline_width > 0.0f) {
			RoundedRect border = make_border_shape(p_geometry, *st);
			const ThemePart part = theme_part(p_geometry.node, *st);
			if (!st->outline_author_radius && part != THEME_NONE && part != THEME_RADIO && part != THEME_SWITCH && part != THEME_LIST_BOX) {
				for (int i = 0; i < 4; i++) {
					border.radii[i] = Vector2(); // the theme's corners: not the style's, so Chrome's outline does not follow them
				}
			}
			float width = st->outline_width;
			float offset = st->outline_offset;
			if (st->outline_auto) {
				// Chrome's focus ring: its own width whatever outline-width says, outline-offset kept, the outer edge at offset + 1 less
				// up to 1px of the box's thinnest border. The native check box's border is its drawn edge, which Chrome does not count.
				float inside = MIN(1.0f, MIN(MIN(p_geometry.border.top, p_geometry.border.bottom), MIN(p_geometry.border.left, p_geometry.border.right)));
				if (dom && is_native_check_box(*dom, p_geometry.node, *st)) {
					inside = 0.0f;
				}
				width = FOCUS_RING_WIDTH;
				offset += 1.0f - inside - FOCUS_RING_WIDTH;
			}
			PaintOp op;
			op.type = PAINT_OUTLINE;
			op.box = p_id;
			op.shape = grow_shape(border, offset + width);
			for (int i = 0; i < 4; i++) {
				op.border_widths[i] = width;
				op.border_colors[i] = st->outline_color;
				op.border_styles[i] = st->outline_style == BORDER_HIDDEN ? BORDER_SOLID : st->outline_style;
			}
			if (st->outline_auto) {
				shape_focus_ring(op.shape, border, *st, part);
				PaintOp under = op;
				under.shape.rect = op.shape.rect.grow(1.0f);
				for (int i = 0; i < 4; i++) {
					under.border_colors[i] = st->scheme_dark ? Color::from_rgba8(16, 16, 16) : Color(1, 1, 1);
				}
				outline_ops.insert(p_under_at, under);
			}
			outline_ops.push_back(op);
		}
	}

	// The corners of the ring's two strokes, as Chrome picks them (OutlinePainter's GetFocusRingCornerRadii): an author's radius grown
	// by outline-offset, a native control's theme radius, or else 3px. Chrome strokes the middle of the band with that radius, so the
	// outer edge is 1px more. r_shape is the outer edge of the colour stroke.
	void shape_focus_ring(RoundedRect &r_shape, const RoundedRect &p_border, const ComputedStyle &p_style, ThemePart p_part) const {
		const bool rounded_by_page = p_border.is_rounded() && (p_style.appearance == 2 || p_style.outline_author_radius || p_part == THEME_SWITCH);
		const RoundedRect grown = rounded_by_page ? grow_shape(p_border, p_style.outline_offset) : RoundedRect();
		float uniform = FOCUS_RING_RADIUS;
		if (!rounded_by_page && !p_style.outline_author_border) {
			if (p_part == THEME_ROUNDED) {
				uniform = THEME_PART_RADIUS;
			} else if (p_part == THEME_RADIO) {
				uniform = MAX(p_border.rect.size.x, p_border.rect.size.y) * 0.5f;
			}
		}
		const Vector2 half = r_shape.rect.size * 0.5f;
		for (int i = 0; i < 4; i++) {
			const Vector2 middle = rounded_by_page ? grown.radii[i].max(Vector2(uniform, uniform)) : Vector2(uniform, uniform);
			r_shape.radii[i] = (middle + Vector2(1, 1)).min(half);
		}
	}

	// ---- SVG ----

	// How much bigger or smaller than the page an SVG is drawn under the transforms of the layers it is in (a 2D scale on an ancestor
	// makes it larger on the screen than its box): rasterising at the box's size would blur it, so it is rasterised at the size it
	// is drawn at. Rounded up to half octaves, so an animated scale does not rasterise it again on every frame.
	float layer_raster_factor() const {
		return raster_factor_of(layer_transform);
	}
	static float raster_factor_of(const Transform2D &p_transform) {
		const float s = MAX(p_transform.columns[0].length(), p_transform.columns[1].length());
		if (s <= 0.0f || (s > 0.99f && s < 1.01f)) {
			return 1.0f;
		}
		return Math::pow(2.0f, Math::ceil(Math::log(CLAMP(s, 0.125f, 64.0f)) / Math::log(2.0f) * 2.0f - 0.001f) / 2.0f);
	}

	// p_source rasterised for a box of p_css_size CSS px at the view's device scale; null when it does not rasterise.
	Ref<Texture2D> raster_svg(const String &p_source, const Vector2 &p_css_size, const Vector2 &p_view_box_size, uint64_t p_source_hash = 0) {
		const float scale = MAX(0.01f, ctx.raster_scale) * layer_raster_factor();
		const Vector2i px((int)Math::ceil(p_css_size.x * scale), (int)Math::ceil(p_css_size.y * scale));
		const Limits *limits = ctx.gate ? ctx.gate->get_limits() : nullptr;
		const int max_dim = limits ? limits->max_image_dimension : 8192;
		const int64_t budget = limits ? limits->max_svg_cache_bytes : 32 * 1024 * 1024;
		Ref<Texture2D> tex = svg_raster_texture(p_source, px, p_view_box_size, max_dim, budget, p_source_hash);
		if (tex.is_valid()) {
			cur_textures().push_back(tex);
		}
		return tex;
	}

	// The size an SVG image has when it is drawn into p_box: its own width and height, else the one it has with the ratio, else
	// as big as fits the box in its ratio (CSS Images 3 section 5.3), else the box.
	static Vector2 svg_natural_size(const SvgInfo &p_info, const Vector2 &p_box) {
		if (p_info.width > 0.0f && p_info.height > 0.0f) {
			return Vector2(p_info.width, p_info.height);
		}
		if (p_info.width > 0.0f && p_info.ratio > 0.0f) {
			return Vector2(p_info.width, p_info.width / p_info.ratio);
		}
		if (p_info.height > 0.0f && p_info.ratio > 0.0f) {
			return Vector2(p_info.height * p_info.ratio, p_info.height);
		}
		if (p_info.ratio > 0.0f) {
			const float w = MIN(p_box.x, p_box.y * p_info.ratio);
			return Vector2(w, w / p_info.ratio);
		}
		return p_box;
	}

	void emit_svg_image(BoxId p_id, const ComputedStyle &p_style, const RoundedRect &p_content, const SvgFile &p_file) {
		const Rect2 c = p_content.rect;
		const Vector2 natural = svg_natural_size(p_file.info, c.size);
		Vector2 ds, dp;
		fit_object(p_style, c, natural, ds, dp);
		Ref<Texture2D> tex = raster_svg(p_file.source, ds, Vector2(-1, -1), p_file.hash);
		if (tex.is_null()) {
			return;
		}
		const bool overflows = ds.x > c.size.x + 0.01f || ds.y > c.size.y + 0.01f;
		if (overflows || p_content.is_rounded()) {
			push_clip(p_content, p_id);
		}
		emit_image(html_ui_resolve_image(tex), Rect2(dp, ds), Rect2(Vector2(), Vector2(tex->get_width(), tex->get_height())), p_style.image_rendering >= 3, nullptr, p_id);
		if (overflows || p_content.is_rounded()) {
			emit_simple(PAINT_POP_CLIP);
		}
	}

	// A Lottie animation drawn at the size its box gives it (p_content's fit of the file's size, times the device scale), the way
	// emit_svg_image() draws an SVG; the media host draws the frames into that texture afterwards without a repaint.
	void emit_lottie_image(BoxId p_id, const ComputedStyle &p_style, const RoundedRect &p_content) {
		const Rect2 c = p_content.rect;
		Vector2 natural;
		if (c.size.x <= 0.0f || c.size.y <= 0.0f || !ctx.media->get_media_size(box(p_id).node, natural)) {
			return;
		}
		Vector2 ds, dp;
		fit_object(p_style, c, natural, ds, dp);
		const float scale = MAX(0.01f, ctx.raster_scale);
		const Limits *limits = ctx.gate ? ctx.gate->get_limits() : nullptr;
		const int max_dim = limits && limits->max_image_dimension > 0 ? limits->max_image_dimension : 8192;
		Vector2 px(Math::ceil(ds.x * scale), Math::ceil(ds.y * scale));
		// A frame of more than 8 million px (a full 4K screen) is drawn smaller and stretched: the CPU draws it again for every frame.
		const float area = px.x * px.y;
		if (area > 8.0e6f) {
			px *= Math::sqrt(8.0e6f / area);
		}
		const Vector2i size(CLAMP((int)Math::ceil(px.x), 1, max_dim), CLAMP((int)Math::ceil(px.y), 1, max_dim));
		Ref<Texture2D> tex = ctx.media->get_lottie_texture(box(p_id).node, size, Rect2(dp, ds));
		if (tex.is_null()) {
			return;
		}
		dynamic_marks++;
		cur_textures().push_back(tex);
		const bool overflows = ds.x > c.size.x + 0.01f || ds.y > c.size.y + 0.01f;
		if (overflows || p_content.is_rounded()) {
			push_clip(p_content, p_id);
		}
		emit_image(html_ui_resolve_image(tex), Rect2(dp, ds), Rect2(Vector2(), Vector2(tex->get_width(), tex->get_height())), p_style.image_rendering >= 3, nullptr, p_id);
		if (overflows || p_content.is_rounded()) {
			emit_simple(PAINT_POP_CLIP);
		}
	}

	// object-fit and object-position: where an object of natural size p_natural lands in the content box p_c.
	static void fit_object(const ComputedStyle &p_style, const Rect2 &p_c, const Vector2 &p_natural, Vector2 &r_size, Vector2 &r_pos) {
		float scale_x = 1.0f, scale_y = 1.0f;
		const Vector2 ts = p_natural;
		switch (p_style.transform3d().object_fit) {
			case 0: // fill
				scale_x = p_c.size.x / ts.x;
				scale_y = p_c.size.y / ts.y;
				break;
			case 1: // contain
				scale_x = scale_y = MIN(p_c.size.x / ts.x, p_c.size.y / ts.y);
				break;
			case 2: // cover
				scale_x = scale_y = MAX(p_c.size.x / ts.x, p_c.size.y / ts.y);
				break;
			case 3: // none
				break;
			default: // scale-down
				scale_x = scale_y = MIN(1.0f, MIN(p_c.size.x / ts.x, p_c.size.y / ts.y));
				break;
		}
		r_size = Vector2(ts.x * scale_x, ts.y * scale_y);
		r_pos = p_c.position + Vector2(resolve_pos(p_style.transform3d().object_position[0], p_c.size.x - r_size.x), resolve_pos(p_style.transform3d().object_position[1], p_c.size.y - r_size.y));
	}

	// Draws the texture of p_img, taken to be p_natural big (an <img>'s own pixels, a canvas's width and height), in the content box
	// by object-fit and object-position.
	void emit_fitted_image(BoxId p_id, const ComputedStyle &p_style, const RoundedRect &p_content, const ResolvedImage &p_img, const Vector2 &p_natural) {
		const Rect2 c = p_content.rect;
		if (p_natural.x <= 0.0f || p_natural.y <= 0.0f) {
			return;
		}
		Vector2 ds, dp;
		fit_object(p_style, c, p_natural, ds, dp);
		const bool overflows = ds.x > c.size.x + 0.01f || ds.y > c.size.y + 0.01f;
		// A replaced element's picture is put on whole pixels, as Blink does with its snapped destination rectangle.
		const Rect2 dest = snap_box_rect(Rect2(dp, ds));
		const bool clipped = overflows || p_content.is_rounded();
		if (p_id == img_shadow_box) {
			// The drop-shadows of the element (plan_img_shadows()), bottom one first, each a silhouette of the picture moved by its offset
			// (and clipped by the clip moved with it), then the picture itself.
			for (const ImgShadowLayer &layer : img_shadows) {
				RoundedRect moved = p_content;
				moved.rect.position += layer.shift;
				if (clipped) {
					push_clip(moved, p_id);
				}
				img_silhouette_on = true;
				img_silhouette_color = layer.color;
				emit_image(p_img, Rect2(dest.position + layer.shift, dest.size), Rect2(Vector2(), p_img.size), p_style.image_rendering >= 3, nullptr, p_id);
				img_silhouette_on = false;
				if (clipped) {
					emit_simple(PAINT_POP_CLIP);
				}
			}
		}
		// -godot-outline (task 661): the picture again in the outline's colour, moved to points on a ring round its place, under the picture.
		// No group and no shader: the copies batch with the picture's own draw, whatever the scale, the blur, the opacity or the colours
		// the drop-shadow chain's special case (plan_img_shadows()) needs to hold.
		const GodotOutline &outline = p_style.inherited_ui().godot_outline;
		const Color outline_color = outline.resolved(p_style.color);
		if (!outline.is_none() && outline_color.a > 0.0f) {
			const float w = outline.width;
			// Rings: the outer one at the outline's width, and for a wide outline an inner one at half of it, so that a thin line does not
			// leave a hollow of nothing between the copies. The taps are a multiple of four, so the four axis points are exact.
			const int outer = CLAMP(((int)Math::ceil(w * 6.0f) + 3) / 4 * 4, 8, 24);
			for (int ring = 0; ring < (w > 2.0f ? 2 : 1); ring++) {
				const int taps = ring == 0 ? outer : outer / 2;
				const float radius = ring == 0 ? w : w * 0.5f;
				for (int i = 0; i < taps; i++) {
					const float angle = (float)i / (float)taps * (float)Math::TAU;
					const Vector2 shift(Math::cos(angle) * radius, Math::sin(angle) * radius);
					RoundedRect moved = p_content;
					moved.rect.position += shift;
					if (clipped) {
						push_clip(moved, p_id);
					}
					img_silhouette_on = true;
					img_silhouette_color = outline_color;
					emit_image(p_img, Rect2(dest.position + shift, dest.size), Rect2(Vector2(), p_img.size), p_style.image_rendering >= 3, nullptr, p_id);
					img_silhouette_on = false;
					if (clipped) {
						emit_simple(PAINT_POP_CLIP);
					}
				}
			}
		}
		if (clipped) {
			push_clip(p_content, p_id);
		}
		if (p_id == img_shadow_box && img_shadow_black) {
			img_silhouette_on = true;
			img_silhouette_color = Color(0, 0, 0, 1);
		}
		emit_image(p_img, dest, Rect2(Vector2(), p_img.size), p_style.image_rendering >= 3, nullptr, p_id);
		img_silhouette_on = false;
		if (clipped) {
			emit_simple(PAINT_POP_CLIP);
		}
	}

	// ---- A filtered <img> without a canvas group (task 548) ----
	// A `filter` that is a chain of drop-shadows with no blur (Tuckr's one-pixel outline round an icon, four of them) is a canvas group
	// drawn through the filter shader, 16 taps of the group's picture per pixel. The same picture is the image drawn again in the shadow's
	// colour, moved, under the image itself: no group, and the draws are one batch with the image's own. Drop-shadow() is Chrome's chain:
	// a shadow is cast by everything before it, so with C(k) the picture with the first k shadows, shadow k is C(k-1) moved by its
	// offset, in its colour, and C(k) is C(k-1) over it. A shadow's alpha is its colour's alpha times that of C(k-1), which the draws
	// reproduce only when the colour is opaque (a union of layers is not scaled by an alpha); a shadow after the first with a
	// translucent colour keeps the group. The result is the group's, up to the places the picture is sampled at: both take the picture
	// at the offset (the group's picture is read bilinearly at fractional device pixels, an image draw is resampled there), and so they
	// agree on whole device pixels and differ in the edge pixels at fractions.
	struct ImgShadowLayer {
		Vector2 shift;
		Color color; // the shadow's rgb, and the alpha of this layer
	};
	Vector<ImgShadowLayer> img_shadows; // the layers of the box img_shadow_box, the bottom one first
	BoxId img_shadow_box = INVALID_BOX;
	bool img_silhouette_on = false; // emit_image() makes a silhouette of img_silhouette_color
	Color img_silhouette_color;
	bool img_shadow_black = false; // the picture of img_shadow_box is itself a black silhouette: its filter starts with brightness(0) (task 567)
	// The same for a text box (task 560): while walk_inline() runs for it once per layer, emit_text() draws the text shifted, in the colour.
	bool text_shadow_on = false;
	Vector2 text_shadow_shift;
	Color text_shadow_color;

	// GODOT_HTML_UI_IMG_SHADOW (read by the editor and debug templates only; an <img> and, since task 560, text): `0` keeps every filter a group (what the pixel tests compare against), `img` leaves text boxes their group (the <img> shortcut only, as before task 560), `force` takes the shortcut on elements
	// that must keep their group too (a blur, a fade, a translucent later shadow), which is how a test proves it can fail.
	static int img_shadow_mode() {
		static int mode = -1;
		if (mode < 0) {
			mode = 1;
#ifdef DEBUG_ENABLED // A test switch: a release template never reads the environment (task 743).
			const String v = OS::get_singleton()->get_environment("GODOT_HTML_UI_IMG_SHADOW");
			mode = v == "0" ? 0 : (v == "force" ? 2 : (v == "img" ? 3 : 1));
#endif
		}
		return mode;
	}

	// A block container that holds nothing but text a plain fill draws: every child a text run of a visible, opaque colour, no
	// text-shadow, decoration, emphasis, stroke, ellipsis, clamped line, first-line style or per-glyph effect (what the shifted copies of
	// the text would have to repeat), no overflow clip, and no find or selection highlight or text effect in it (task 560).
	bool plain_text_content(BoxId p_id, const Box &p_box, const ComputedStyle &p_style) {
		if (clips(p_id) || p_style.is_multicol() || p_box.first_child == INVALID_BOX) {
			return false;
		}
		bool any = false;
		for (BoxId c = p_box.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			const Box &cb = box(c);
			const ComputedStyle *cs = cb.style;
			if ((ctx.text_fx && ctx.text_fx->boxes.has(c)) || (ctx.find && ctx.find->boxes.has(c)) || (ctx.selection && ctx.selection->boxes.has(c))) {
				return false; // (only the text a highlight or an effect is in, not every text on the page)
			}
			if (cb.type != BOX_TEXT || !cs || cb.marker_shape != 0 || cb.pseudo != PSEUDO_ELEMENT_NONE) {
				return false;
			}
			if (cs->visibility != VISIBILITY_VISIBLE || (cs->fill_color().a < 1.0f && img_shadow_mode() != 2) || !cs->inherited_text().text_shadow.is_empty() || cs->text_decoration_line != 0 || cs->decorations_above.is_valid() || cs->text_stroke_width > 0.0f || !cs->inherited_ui().godot_outline.is_none() || cs->inherited_text().text_emphasis_shape != 0 || !cs->inherited_text().text_emphasis_string.is_empty() || FontResolver::is_first_family_blocked(*cs)) {
				return false;
			}
			for (const TextFragment &f : cb.text_fragments) {
				if (f.flow != FRAME_H || f.ellipsis || f.clamped || f.style() || !f.shaped.is_valid()) {
					return false;
				}
				any = true;
			}
		}
		return any;
	}

	// Whether p_id's filter can be drawn as shifted silhouettes; fills r_layers (bottom first) when it can. The element must be a plain
	// <img> with a raster image that loaded, and nothing else may filter, group or paint it: no blur, fade, mask, clip, blend, border,
	// background, box-shadow or outline.
	// Also text (task 560): a block container whose only content is plain text, filtered the same way, draws its text again in each
	// layer (r_text is set then, and the layers go to walk_inline() rather than to the picture).
	bool plan_img_shadows(BoxId p_id, const Box &p_box, const ComputedStyle &p_style, Vector<ImgShadowLayer> &r_layers, const Transform2D &p_xf, bool *r_text = nullptr, bool *r_black = nullptr) {
		const int mode = img_shadow_mode();
		if (r_text) {
			*r_text = false;
		}
		if (r_black) {
			*r_black = false;
		}
		// Only where the picture is moved by a translation: under a scale or a rotation the group's picture is read back at fractions of a
		// device pixel in the layer's own space, and the shortcut resamples the texture across the shifts, measurably further from Chrome.
		const Transform2D t = layer_transform * p_xf;
		if (mode == 0 || p_style.effects().filter.is_empty() || !Math::is_equal_approx(t.columns[0].x, (real_t)1.0, (real_t)0.0001) || Math::abs(t.columns[0].y) > 0.0001f || Math::abs(t.columns[1].x) > 0.0001f || !Math::is_equal_approx(t.columns[1].y, (real_t)1.0, (real_t)0.0001)) {
			return false;
		}
		const bool text_box = p_box.type == BOX_BLOCK_CONTAINER;
		// A leading brightness(0), exactly, turns the picture into a black silhouette of itself before the shadows are taken from it (an <img>
		// only, task 567); any other colour function, or one later in the chain, keeps the group.
		const bool black = !text_box && p_style.effects().filter[0].kind == FilterFunction::BRIGHTNESS && p_style.effects().filter[0].amount == 0.0f;
		const int first = black ? 1 : 0;
		if (p_style.effects().filter.size() - first > FilterSpec::MAX_SHADOWS) {
			return false;
		}
		for (int k = first; k < p_style.effects().filter.size(); k++) {
			const FilterFunction &f = p_style.effects().filter[k];
			if (f.kind != FilterFunction::DROP_SHADOW || (f.amount > 0.0f && mode != 2)) {
				return false;
			}
		}
		if (text_box && mode == 3) {
			return false;
		}
		if ((p_box.type != BOX_REPLACED && !text_box) || p_box.anonymous || p_box.pseudo != PSEUDO_ELEMENT_NONE || p_box.content_image || p_box.block_fragments.size() >= 2 || p_box.contents_skipped || p_id == root_box) {
			return false;
		}
		if (!dom || p_box.node == INVALID_NODE || !dom->is_alive(p_box.node) || (!text_box && dom->get(p_box.node).tag != SNAME("img"))) {
			return false;
		}
		const ComputedStyle &st = p_style;
		if ((st.opacity < 1.0f && mode != 2) || st.has_mask() || st.clip().clip_path.kind != ClipPath::NONE || !st.game().godot_material.is_empty() || st.mix_blend_mode != BLEND_NORMAL || st.isolation_isolate || (!isolate_needed.is_empty() && isolate_needed[p_id]) || !st.effects().backdrop_filter.is_empty() || !st.mask().box_reflect.none) {
			return false;
		}
		if (st.used_content_visibility() != CONTENT_VISIBILITY_VISIBLE || !st.box_shadow.is_empty() || st.background_color.a > 0.0f || !st.background_layers.is_empty() || st.edge_color.a > 0.0f || !st.generated_image_url.is_empty() || st.misc().generated_gradient.image_kind != BackgroundLayer::IMAGE_NONE) {
			return false;
		}
		if (p_box.border.top > 0.0f || p_box.border.right > 0.0f || p_box.border.bottom > 0.0f || p_box.border.left > 0.0f || st.effects().border_image_source.image_kind != BackgroundLayer::IMAGE_NONE || (st.outline_style != BORDER_NONE && st.outline_width > 0.0f)) {
			return false;
		}
		if (make_border_shape(p_box, st).is_rounded()) { // (an <img>'s own overflow clips nothing but what it contains)
			return false;
		}
		if (text_box) {
			if (!plain_text_content(p_id, p_box, st)) {
				return false;
			}
			if (r_text) {
				*r_text = true;
			}
		} else {
			// The picture: a raster image that loaded (an SVG, a Lottie or a failed load takes other paths).
			const String src = select_image_source(*dom, p_box.node, ctx.media_env).url;
			if (src.is_empty() || svg_is_svg_path(src) || media_is_lottie_path(src)) {
				return false;
			}
			ImageState image_state = IMAGE_FAILED;
			if (!html_ui_resolve_image(html_ui_load_image(src, ctx.base_path, ctx.gate, &image_state, true)).is_valid()) {
				return false;
			}
		}
		// The layers: C(0) is the picture, shadow k is C(k-1) moved by offset k.
		struct Layer {
			Vector2 shift;
			float weight;
		};
		Vector<Layer> picture; // C(k-1)
		picture.push_back({ Vector2(), 1.0f });
		Vector<Vector<Layer>> shadows;
		for (int k = first; k < p_style.effects().filter.size(); k++) {
			const FilterFunction &f = p_style.effects().filter[k];
			if (k > first && f.color.a < 1.0f && mode != 2) {
				return false;
			}
			Vector<Layer> shadow;
			for (const Layer &l : picture) {
				shadow.push_back({ l.shift + Vector2(f.offset_x, f.offset_y), l.weight * f.color.a });
			}
			for (const Layer &l : shadow) {
				picture.push_back(l);
			}
			shadows.push_back(shadow);
		}
		r_layers.clear();
		for (int k = shadows.size() - 1; k >= 0; k--) {
			const Color &c = p_style.effects().filter[first + k].color;
			for (const Layer &l : shadows[k]) {
				if (l.weight > 0.0f) {
					r_layers.push_back({ l.shift, Color(c.r, c.g, c.b, l.weight) });
				}
			}
		}
		if (r_black) {
			*r_black = black;
		}
		return true;
	}

	// The broken image icon (a small picture with a crack across it), 16 by 16 from p_at.
	void emit_broken_image_icon(const Vector2 &p_at) {
		auto rect = [&](float p_x, float p_y, float p_w, float p_h, const Color &p_color, float p_radius) {
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape.rect = Rect2(p_at + Vector2(p_x, p_y), Vector2(p_w, p_h));
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2(p_radius, p_radius);
			}
			op.color = p_color;
			emit(op);
		};
		rect(1, 1, 14, 14, Color(0.54f, 0.56f, 0.60f), 2); // the frame
		rect(2, 2, 12, 12, Color(1, 1, 1), 1); // the paper
		rect(3, 3, 10, 6, Color(0.66f, 0.78f, 0.98f), 0); // sky
		rect(3, 9, 10, 4, Color(0.48f, 0.78f, 0.54f), 0); // ground
		rect(10, 4, 2, 2, Color(0.98f, 0.78f, 0.31f), 1); // sun
		for (int i = 0; i < 5; i++) {
			rect(4 + i * 2, 11 - i * 2, 2, 2, Color(0.85f, 0.19f, 0.15f), 0); // the crack
		}
	}

	// A gradient that is the image of a `content` value or a list marker: it fills the box's content rectangle.
	void emit_content_gradient(const BackgroundLayer &p_layer, const RoundedRect &p_content, const ComputedStyle *p_style = nullptr) {
		if (p_content.rect.size.x <= 0.0f || p_content.rect.size.y <= 0.0f) {
			return;
		}
		BackgroundLayer layer = p_layer;
		layer.origin = 2;
		layer.clip = 2;
		layer.size_keyword = 0;
		layer.size[0] = Length::make(Length::AUTO);
		layer.size[1] = Length::make(Length::AUTO);
		layer.repeat_x = 1;
		layer.repeat_y = 1;
		emit_background_layer(layer, p_content, p_content, p_content, false, p_style); // (a shader() needs the style its uniforms come from)
	}

	// An image of a `content` value or a list marker: drawn over the box's content rectangle, which has its natural size.
	void emit_generated_image(BoxId p_id, const ComputedStyle &p_style, const RoundedRect &p_content, const String &p_url, float p_resolution) {
		const Rect2 c = p_content.rect;
		if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
			return;
		}
		if (svg_is_svg_path(p_url)) {
			if (const SvgFile *file = svg_load_file(p_url, ctx.base_path, ctx.gate)) {
				emit_svg_image(p_id, p_style, p_content, *file);
			}
			return;
		}
		const ResolvedImage img = html_ui_resolve_image(html_ui_load_image(p_url, ctx.base_path, ctx.gate));
		if (img.is_valid()) {
			emit_fitted_image(p_id, p_style, p_content, img, img.size / MAX(0.01f, p_resolution));
		}
	}

	void emit_replaced_content(BoxId p_id, const ComputedStyle &p_style, const RoundedRect &p_content) {
		const Box &b = box(p_id);
		if (b.type == BOX_REPLACED && b.style && (b.style->misc().generated_gradient.image_kind == BackgroundLayer::IMAGE_GRADIENT || b.style->misc().generated_gradient.image_kind == BackgroundLayer::IMAGE_SHADER)) {
			emit_content_gradient(b.style->misc().generated_gradient, p_content, b.style);
			return;
		}
		if (b.content_image && b.style) {
			if (const ContentItem *item = b.style->single_content_image()) {
				if (item->is_gradient()) {
					// (A pseudo-element's gradient is the content of a box that is not replaced: its radius does not round it.)
					if (b.type != BOX_REPLACED && (b.style->width.kind == Length::AUTO || b.style->height.kind == Length::AUTO)) {
						return; // the image has no size of its own: it needs both a width and a height to show
					}
					RoundedRect plain;
					plain.rect = p_content.rect;
					emit_content_gradient(item->gradient, b.type == BOX_REPLACED ? p_content : plain);
				} else if (b.type == BOX_REPLACED) {
					emit_generated_image(p_id, p_style, p_content, item->text, item->resolution);
				}
			}
			return;
		}
		if (b.type == BOX_REPLACED && b.style && !b.style->generated_image_url.is_empty()) {
			emit_generated_image(p_id, p_style, p_content, b.style->generated_image_url, b.style->generated_image_resolution);
			return;
		}
		if (b.type == BOX_REPLACED && b.pseudo == PSEUDO_ELEMENT_BEFORE) {
			emit_broken_image_icon(p_content.rect.position); // the icon of a broken image that has alt text
			return;
		}
		if (b.type != BOX_REPLACED || !dom || b.node == INVALID_NODE || !dom->is_alive(b.node)) {
			return;
		}
		const Node &node = dom->get(b.node);
		if (ctx.forms) { // forms: native form controls paint themselves
			Vector<PaintOp> form_ops;
			if (ctx.forms->paint_control(*dom, tree, p_id, form_ops, ctx.find)) {
				for (const PaintOp &fop : form_ops) {
					emit(fop);
				}
				return;
			}
		}
		const Rect2 c = p_content.rect;
		static const StringName img_tag = StringName("img"), slot_tag = StringName("godot-slot"), input_tag = StringName("input"), svg_tag = StringName("svg"), canvas_tag = StringName("canvas"), video_tag = StringName("video"), lottie_tag = StringName("lottie"), iframe_tag = StringName("iframe");
		if (node.tag == slot_tag || node.tag == iframe_tag) {
			emit_simple(PAINT_SLOT, p_id); // an <iframe> is a nested HtmlView the view places like a slot's Control
		} else if (node.tag == img_tag || (node.tag == input_tag && dom->get_attribute(b.node, SNAME("type")) && dom->get_attribute(b.node, SNAME("type"))->strip_edges().to_lower() == "image")) {
			const String chosen_src = select_image_source(*dom, b.node, ctx.media_env).url;
			const String *src = !chosen_src.is_empty() || dom->has_attribute(b.node, SNAME("src")) ? &chosen_src : nullptr;
			if (!src || c.size.x <= 0.0f || c.size.y <= 0.0f) {
				return;
			}
			if (svg_is_svg_path(*src)) {
				if (const SvgFile *file = svg_load_file(*src, ctx.base_path, ctx.gate)) {
					emit_svg_image(p_id, p_style, p_content, *file);
				}
				return;
			}
			if (media_is_lottie_path(*src)) {
				if (ctx.media && ctx.media->is_lottie(b.node)) {
					emit_lottie_image(p_id, p_style, p_content);
				}
				return;
			}
			ImageState image_state = IMAGE_FAILED;
			const ResolvedImage img = html_ui_resolve_image(html_ui_load_image(*src, ctx.base_path, ctx.gate, &image_state, true));
			if (img.is_valid()) {
				emit_fitted_image(p_id, p_style, p_content, img, img.size);
			} else if (image_state != IMAGE_PENDING && !dom->has_attribute(b.node, SNAME("alt")) && !src->is_empty()) {
				emit_broken_image_icon(c.position); // no alt text to show: the icon alone
			}
		} else if (node.tag == lottie_tag) {
			if (ctx.media && c.size.x > 0.0f && c.size.y > 0.0f) {
				emit_lottie_image(p_id, p_style, p_content);
			}
		} else if (node.tag == svg_tag) {
			if (!ctx.styles || c.size.x <= 0.0f || c.size.y <= 0.0f) {
				return;
			}
			// The inline <svg> as text with the CSS it was given, rasterised at its box's device size.
			// Written out once: the text and its hash are kept until the svg or something under it changes (sync_svg_texts()).
			String text_made;
			const String *text = &text_made;
			uint64_t text_hash = 0;
			PaintCache::SvgText *kept = pc ? pc->svg_texts.getptr(b.node) : nullptr;
			if (kept && kept->generation == node.generation && kept->content_version == dom->get_content_version()) {
				text = &kept->text;
				text_hash = kept->hash;
			} else {
				bool self_contained = false;
				text_made = svg_serialize_inline(*dom, b.node, *ctx.styles, &self_contained);
				if (pc && self_contained) {
					if (pc->svg_texts.size() >= 4096) {
						pc->svg_texts.clear();
					}
					PaintCache::SvgText &entry = pc->svg_texts[b.node];
					entry.text = text_made;
					entry.hash = svg_source_hash(text_made);
					entry.generation = node.generation;
					entry.content_version = dom->get_content_version();
					text = &entry.text;
					text_hash = entry.hash;
				}
			}
			Ref<Texture2D> tex = raster_svg(*text, c.size, c.size, text_hash);
			if (tex.is_valid()) {
				emit_image(html_ui_resolve_image(tex), snap_box_rect(c), Rect2(Vector2(), Vector2(tex->get_width(), tex->get_height())), p_style.image_rendering >= 3, nullptr, p_id);
			}
		} else if (node.tag == canvas_tag || node.tag == video_tag) {
			if (!ctx.media || c.size.x <= 0.0f || c.size.y <= 0.0f) {
				return;
			}
			ResolvedImage img;
			if (node.tag == video_tag && ctx.media->media_shows_poster(b.node)) {
				const String *poster = dom->get_attribute(b.node, SNAME("poster"));
				if (poster && svg_is_svg_path(*poster)) {
					if (const SvgFile *file = svg_load_file(*poster, ctx.base_path, ctx.gate)) {
						emit_svg_image(p_id, p_style, p_content, *file);
					}
					return;
				}
				if (poster) {
					img = html_ui_resolve_image(html_ui_load_image(*poster, ctx.base_path, ctx.gate));
				}
				if (img.is_valid()) {
					emit_fitted_image(p_id, p_style, p_content, img, img.size);
				}
				return;
			}
			img = html_ui_resolve_image(ctx.media->get_media_texture(b.node));
			if (!img.is_valid()) {
				return;
			}
			dynamic_marks++; // a canvas or a video frame is drawn into that texture without a repaint
			// A canvas is as big as its width and height say; the texture is stretched to that, then object-fit applies.
			Vector2 natural = b.intrinsic_size.x > 0.0f && b.intrinsic_size.y > 0.0f ? b.intrinsic_size : img.size;
			if (ctx.media->media_fills_box(b.node)) {
				natural = p_content.rect.size; // its SubViewport has the box's shape already
			}
			emit_fitted_image(p_id, p_style, p_content, img, natural);
		} else if (node.tag == input_tag) {
			const String *type = dom->get_attribute(b.node, SNAME("type"));
			if (!type || (*type != "checkbox" && *type != "radio")) {
				return;
			}
			const bool radio = *type == "radio";
			const Rect2 box_rect = c.size.x > 0 && c.size.y > 0 ? c : b.border_rect;
			const bool framed = b.border.top > 0.0f || p_style.background_color.a > 0.0f;
			if (!framed) {
				PaintOp frame;
				frame.type = PAINT_BOX;
				frame.shape.rect = box_rect;
				const float r = radio ? MIN(box_rect.size.x, box_rect.size.y) * 0.5f : 2.0f;
				for (int i = 0; i < 4; i++) {
					frame.shape.radii[i] = Vector2(r, r);
					frame.border_widths[i] = 1.0f;
					frame.border_colors[i] = Color(0.46f, 0.46f, 0.46f, 1.0f);
					frame.border_styles[i] = BORDER_SOLID;
				}
				frame.color = Color(1, 1, 1, 1);
				emit(frame);
			}
			if (dom->get(b.node).state & STATE_CHECKED) {
				PaintOp mark;
				mark.type = PAINT_BOX;
				mark.shape.rect = box_rect.grow(radio ? -3.5f : -2.5f);
				const float r = radio ? MIN(mark.shape.rect.size.x, mark.shape.rect.size.y) * 0.5f : 1.0f;
				for (int i = 0; i < 4; i++) {
					mark.shape.radii[i] = Vector2(r, r);
				}
				mark.color = Color(0.0f, 0.46f, 1.0f, 1.0f);
				emit(mark);
			}
		}
	}

	// A list marker of disc, circle or square, as Blink's ListMarkerPainter draws it: a square of (ascent * 2 / 3 + 1) / 2 px, whole pixels, at
	// (1, 3 * (ascent - ascent * 2 / 3) / 2) from the start of its fragment's em box (turned a quarter in vertical text, where the second
	// number counts from the right edge, the top of the glyphs), filled (disc,
	// square) or stroked 1 px around the same rectangle (circle), in the text colour. Its ascent is the font's rounded one.
	void emit_marker_shape(BoxId p_id, const Box &p_box, const TextFragment &p_fragment, const ComputedStyle &p_style) {
		const int asc = p_box.rare().marker_ascent;
		const int size = (asc * 2 / 3 + 1) / 2;
		const int across = 3 * (asc - asc * 2 / 3) / 2; // along the ascent
		const bool vertical = p_fragment.baseline_x;
		const bool rtl = p_style.direction == DIRECTION_RTL && !vertical;
		float x, y;
		if (vertical) {
			x = p_fragment.rect.get_end().x - across - size; // (the glyphs' top is on the right of a vertical line, so the ascent runs from there)
			y = p_fragment.rect.position.y + p_box.rare().marker_start_shift + 1;
		} else {
			x = (rtl ? p_fragment.rect.position.x + p_fragment.rect.size.x - (size + 2) - p_box.rare().marker_start_shift : p_fragment.rect.position.x + p_box.rare().marker_start_shift) + 1;
			y = p_fragment.baseline - asc + across;
		}
		PaintOp op;
		op.type = PAINT_BOX;
		op.box = p_id;
		Rect2 r(Math::floor(x + 0.5f), Math::floor(y + 0.5f), size, size);
		const Color color = p_style.fill_color();
		if (p_box.marker_shape == 3) {
			op.shape.rect = r;
			op.color = color;
		} else if (p_box.marker_shape == 1) {
			op.shape.rect = r;
			op.color = color;
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2(size * 0.5f, size * 0.5f);
			}
		} else {
			op.shape.rect = r.grow(1.0f); // (the stroke's centre line is on the square's edge, so the outer edge is half a width past it, and the border box is that again)
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2((size + 2) * 0.5f, (size + 2) * 0.5f);
				op.border_widths[i] = 1.0f;
				op.border_colors[i] = color;
				op.border_styles[i] = BORDER_SOLID;
			}
		}
		emit(op);
	}

	void emit_text(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || st->visibility != VISIBILITY_VISIBLE || FontResolver::is_first_family_blocked(*st)) { // (font-display: the block period draws nothing)
			return;
		}
		if (b.marker_shape != 0) {
			for (int i = 0; i < b.text_fragments.size(); i++) {
				emit_marker_shape(p_id, b, b.text_fragments[i], b.text_fragments[i].style() ? *b.text_fragments[i].style() : *st);
			}
			return;
		}
		// Selected text (by touch): the ranges get their background first, behind the glyphs, the text colour unchanged.
		if (ctx.selection) {
			if (const Vector<FindRange> *ranges = ctx.selection->boxes.getptr(p_id)) {
				Color color = SELECTION_COLOR;
				if (ctx.styles && dom && b.node != INVALID_NODE && dom->is_alive(b.node)) {
					if (const ComputedStyle *sel = ctx.styles->get_pseudo(dom->get(b.node).parent, PSEUDO_ELEMENT_SELECTION)) {
						if (sel->background_color.a > 0.0f) {
							color = sel->background_color;
						}
					}
				}
				for (const FindRange &fr : *ranges) {
					Vector<Rect2> rects;
					html_ui_text_range_rects(b, fr.start, fr.end, rects);
					for (const Rect2 &r : rects) {
						PaintOp bg;
						bg.type = PAINT_BOX;
						bg.box = p_id;
						bg.shape.rect = r;
						bg.color = color;
						emit(bg);
					}
				}
			}
		}
		// Find in page: the ranges of this text a match covers get their background first, behind every fragment's glyphs (the text colour
		// stays: Chrome draws the match in black on yellow, orange for the current one).
		if (ctx.find) {
			if (const Vector<FindRange> *ranges = ctx.find->boxes.getptr(p_id)) {
				for (const FindRange &fr : *ranges) {
					Vector<Rect2> rects;
					html_ui_text_range_rects(b, fr.start, fr.end, rects);
					const NodeId element = dom && b.node != INVALID_NODE && dom->is_alive(b.node) ? dom->get(b.node).parent : INVALID_NODE;
					for (const Rect2 &r : rects) {
						PaintOp bg;
						bg.type = PAINT_BOX;
						bg.box = p_id;
						bg.shape.rect = r;
						bg.color = find_match_background(ctx.styles, element, fr.current);
						emit(bg);
					}
				}
			}
		}
		for (int i = 0; i < b.text_fragments.size(); i++) {
			if (b.text_fragments[i].clamped) {
				continue; // past -webkit-line-clamp
			}
			const ComputedStyle *fs = b.text_fragments[i].style() ? b.text_fragments[i].style() : st; // a first line's own style
			PaintOp op;
			op.type = PAINT_TEXT;
			op.box = p_id;
			op.text_fragment = i;
			op.color = fs->fill_color();
			if (fs->text_stroke_width > 0.0f && fs->stroke_color().a > 0.0f) {
				op.xw().stroke_width = fs->text_stroke_width;
				op.xw().stroke_color = fs->stroke_color();
				op.stroke_first = fs->paints_stroke_first();
			} else if (!fs->inherited_ui().godot_outline.is_none() && fs->inherited_ui().godot_outline.resolved(fs->color).a > 0.0f) {
				// -godot-outline: the text stroke, as wide as twice the ring (a stroke is centred on the glyph's edge), under the fill.
				op.xw().stroke_width = fs->inherited_ui().godot_outline.width * 2.0f;
				op.xw().stroke_color = fs->inherited_ui().godot_outline.resolved(fs->color);
				op.stroke_first = true;
			}
			TextRenderingFacts facts;
			facts.element_mode = fs->text_rendering;
			facts.font_size = fs->font_size;
			facts.layer_transform = layer_transform;
			facts.font_size_animating = font_size_is_animating(p_id);
			if (ctx.text_fx) {
				if (const TextFxBox *info = ctx.text_fx->boxes.getptr(p_id)) {
					Vector<GlyphFx> states;
					if (text_fx_glyph_states(*ctx.text_fx, b, *info, b.text_fragments[i], states)) {
						op.xw().fx_begin = cur_glyph_fx().size();
						op.xw().fx_count = states.size();
						cur_glyph_fx().append_array(states);
						for (const GlyphFx &fx : states) {
							facts.glyph_transforms = facts.glyph_transforms || fx.has_linear_transform();
						}
					}
				}
			}
			op.text_msdf = text_uses_msdf(ctx.text_rendering, facts);
			if (text_shadow_on) {
				op.color = text_shadow_color; // a drop-shadow's copy of the glyphs (plan_img_shadows(), task 560)
				op.text_part = 3;
				op.xw().text_shift = text_shadow_shift;
				emit(op);
				continue;
			}
			if (op.x().stroke_width > 0.0f && op.x().stroke_color.a < 0.999f && real_depth == 0 && b.text_fragments[i].flow == FRAME_H) {
				// A translucent stroke is drawn opaque into a canvas group that fades it once: the stroke is one shape in Chrome (the
				// wedges of its miter joins and the places its outline overlaps itself must not blend twice). The engine's groups do not
				// nest, so inside one the stroke is drawn as it is.
				PaintOp stroke = op;
				stroke.text_part = 1;
				stroke.xw().stroke_color.a = 1.0f;
				op.text_part = 2;
				// One group for the glyphs whose strokes do not touch, a group of its own for each that overlaps the one before: strokes of
				// different glyphs blend over each other, as Chrome's do. (Per-glyph effects move glyphs: those keep the one group.)
				Vector<int> starts;
				if (op.x().fx_count == 0) {
					text_stroke_glyph_runs(b.text_fragments[i].shaped, op.x().stroke_width, fs->letter_spacing, fs->inherited_text().word_spacing, starts);
				} else {
					starts.push_back(0);
				}
				auto emit_stroke = [&]() {
					for (int s = 0; s < starts.size(); s++) {
						stroke.xw().glyph_from = starts[s];
						stroke.xw().glyph_to = s + 1 < starts.size() ? starts[s + 1] : -1;
						push_layer(p_id, op.x().stroke_color.a, Transform2D(), -1, Rect2(), -1, -1, -1, true);
						emit(stroke);
						emit_simple(PAINT_POP_LAYER, p_id);
					}
				};
				if (op.stroke_first) {
					emit_stroke();
					emit(op);
				} else {
					emit(op);
					emit_stroke();
				}
				continue;
			}
			emit(op);
		}
		// ::search-text { color }: the matched part of the text again, in that colour, clipped to the match.
		if (ctx.find && ctx.styles && dom && b.node != INVALID_NODE && dom->is_alive(b.node)) {
			if (const Vector<FindRange> *ranges = ctx.find->boxes.getptr(p_id)) {
				const NodeId element = dom->get(b.node).parent;
				for (const FindRange &fr : *ranges) {
					Color match_color;
					if (!find_match_color(*dom, ctx.styles, element, fr.current, match_color)) {
						continue;
					}
					Vector<Rect2> rects;
					html_ui_text_range_rects(b, fr.start, fr.end, rects);
					for (const Rect2 &r : rects) {
						PaintOp clip;
						clip.type = PAINT_PUSH_CLIP;
						clip.box = p_id;
						clip.shape.rect = r;
						emit(clip);
						for (int i = 0; i < b.text_fragments.size(); i++) {
							if (b.text_fragments[i].clamped) {
								continue;
							}
							PaintOp op;
							op.type = PAINT_TEXT;
							op.box = p_id;
							op.text_fragment = i;
							op.color = match_color;
							emit(op);
						}
						PaintOp pop;
						pop.type = PAINT_POP_CLIP;
						emit(pop);
					}
				}
			}
		}
	}

	// border-image-outset resolved against the border widths (top, right, bottom, left): how far the image reaches past the border box.
	static void border_image_outsets(const ComputedStyle &p_style, const EdgeSizes &p_border, float r_outset[4]) {
		edge_outsets(p_style.effects().border_image_outset, p_border, r_outset);
	}
	static void edge_outsets(const BorderImageEdges &p_outset, const EdgeSizes &p_border, float r_outset[4]) {
		const float bw[4] = { p_border.top, p_border.right, p_border.bottom, p_border.left };
		for (int i = 0; i < 4; i++) {
			const BorderImageEdge &e = p_outset.side[i];
			r_outset[i] = e.kind == BorderImageEdge::NUMBER ? e.number * bw[i] : e.length.px;
		}
	}

	// The backgrounds and borders of a <span> split over lines: each fragment gets its own, the inline-start edge only on
	// the first and the inline-end edge only on the last (box-decoration-break: slice), or every edge on each (clone). A border image
	// is drawn the way Blink does it: for slice, once over the box as if its fragments lay end to end on one line (each fragment clips
	// out its part of it); for clone, over each fragment.
	void emit_inline_decor(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!st || st->visibility != VISIBILITY_VISIBLE) {
			return;
		}
		// An outline (the focus ring of a link, most often) goes round each line the box is on.
		const int under_at = outline_ops.size();
		for (const InlineFragment &frag : b.inline_fragments) {
			Box tmp;
			tmp.border_rect = frag.border_rect;
			tmp.border = b.border;
			tmp.padding = b.padding;
			emit_outline(p_id, tmp, *st, under_at);
		}
		const bool has_bg = st->background_color.a > 0.0f;
		const bool has_layers = !st->background_layers.is_empty();
		bool has_outer = false, has_inset = false;
		float shadow_extent = 0.0f; // how far an outer shadow reaches past the border box
		for (const Shadow &sh : st->box_shadow) {
			if (sh.color.a <= 0.0f) {
				continue;
			}
			if (sh.inset) {
				has_inset = true;
			} else {
				has_outer = true;
				shadow_extent = MAX(shadow_extent, MAX(Math::abs(sh.offset_x), Math::abs(sh.offset_y)) + MAX(sh.spread, 0.0f) + sh.blur * 2.0f + 2.0f);
			}
		}
		ResolvedImage bi_img;
		const bool use_bi = prepare_border_image(*st, bi_img);
		bool has_border = false;
		for (int i = 0; i < 4; i++) {
			has_border = has_border || side_has_border(*st, i);
		}
		if (!has_bg && !has_border && !use_bi && !has_layers && !has_outer && !has_inset) {
			return;
		}
		const bool clone = st->effects().box_decoration_break == 1;
		const bool rtl = st->direction == DIRECTION_RTL;
		// Blink snaps each piece of the box to whole pixels before it paints it: the pieces' backgrounds then start and end on pixels.
		LocalVector<InlineFragment> fragments;
		for (const InlineFragment &f : b.inline_fragments) {
			InlineFragment snapped = f;
			const Rect2 r = f.border_rect;
			const float left = Math::round(r.position.x), top = Math::round(r.position.y);
			const float right = Math::round(r.position.x + r.size.x), bottom = Math::round(r.position.y + r.size.y);
			if (right > left && bottom > top) {
				snapped.border_rect = Rect2(left, top, right - left, bottom - top);
			}
			fragments.push_back(snapped);
		}
		float total_width = 0.0f; // the box laid out on one line is made from the pieces as the layout has them, not as they are snapped
		for (const InlineFragment &raw : b.inline_fragments) {
			total_width += raw.border_rect.size.x;
		}
		const bool sliced = fragments.size() > 1 && !clone;
		float offset_on_line = 0.0f;
		for (uint32_t fi = 0; fi < fragments.size(); fi++) {
			const InlineFragment &frag = fragments[fi];
			const Rect2 raw_rect = b.inline_fragments[fi].border_rect;
			Box tmp;
			tmp.border_rect = frag.border_rect;
			tmp.border = b.border;
			tmp.padding = b.padding;
			// The first piece has the inline-start edge (the left one, or the right one of a right-to-left box), the last the inline-end edge.
			const bool has_left = rtl ? frag.last : frag.first;
			const bool has_right = rtl ? frag.first : frag.last;
			if (!has_left && !clone) {
				tmp.border.left = 0.0f;
				tmp.padding.left = 0.0f;
			}
			if (!has_right && !clone) {
				tmp.border.right = 0.0f;
				tmp.padding.right = 0.0f;
			}
			RoundedRect shape = make_border_shape(tmp, *st);
			if (!has_left && !clone) {
				shape.radii[0] = shape.radii[3] = Vector2();
			}
			if (!has_right && !clone) {
				shape.radii[1] = shape.radii[2] = Vector2();
			}
			const RoundedRect padding_shape = inset_shape(shape, tmp.border);
			// The box laid out on one line, this fragment's part of it: what a sliced box's layers and shadows are drawn from.
			Box strip;
			strip.border = b.border;
			strip.padding = b.padding;
			const float strip_at = rtl ? total_width - offset_on_line - raw_rect.size.x : offset_on_line;
			strip.border_rect = Rect2(raw_rect.position.x - strip_at, raw_rect.position.y, total_width, raw_rect.size.y);
			RoundedRect strip_border, strip_padding, strip_content;
			if (sliced) {
				strip_border = make_border_shape(strip, *st);
				strip_padding = inset_shape(strip_border, strip.border);
				strip_content = inset_shape(strip_padding, strip.padding);
			}
			// Outer shadows, before the background. A sliced box's shadow is the one of the whole box, cut where the fragment is: it goes
			// past the sides the fragment has, not past the ones it was cut at.
			if (has_outer) {
				if (sliced) {
					Rect2 clip = frag.border_rect;
					clip.position.y -= shadow_extent;
					clip.size.y += 2.0f * shadow_extent;
					if (rtl ? frag.last : frag.first) {
						clip.position.x -= shadow_extent;
						clip.size.x += shadow_extent;
					}
					if (rtl ? frag.first : frag.last) {
						clip.size.x += shadow_extent;
					}
					RoundedRect clip_shape;
					clip_shape.rect = clip;
					push_clip(clip_shape, p_id);
					emit_shadows(*st, strip_border, false);
					emit_simple(PAINT_POP_CLIP, p_id);
				} else {
					emit_shadows(*st, shape, false);
				}
			}
			if (!has_layers && !has_inset) {
				if (has_bg || (has_border && !use_bi)) {
					emit(make_box_op(tmp, *st, shape, has_bg, !use_bi));
				}
			} else {
				if (has_bg) {
					emit(make_box_op(tmp, *st, shape, true, false));
				}
				// The part of the one-line box that is this fragment's: its own rectangle (the strip's rounding cuts the outer corners).
				RoundedRect fragment_clip;
				fragment_clip.rect = frag.border_rect;
				if (has_layers) {
					if (sliced) {
						push_clip(fragment_clip, p_id);
					}
					for (int i = st->background_layers.size() - 1; i >= 0; i--) {
						if (sliced) {
							emit_background_layer(st->background_layers[i], strip_border, strip_padding, strip_content, st->image_rendering >= 3, st);
						} else {
							emit_background_layer(st->background_layers[i], shape, padding_shape, inset_shape(padding_shape, tmp.padding), st->image_rendering >= 3, st);
						}
					}
					if (sliced) {
						emit_simple(PAINT_POP_CLIP, p_id);
					}
				}
				if (has_inset) {
					if (sliced) {
						push_clip(fragment_clip, p_id);
						emit_shadows(*st, strip_padding, true);
						emit_simple(PAINT_POP_CLIP, p_id);
					} else {
						emit_shadows(*st, padding_shape, true);
					}
				}
				if (has_border && !use_bi) {
					emit(make_box_op(tmp, *st, shape, false, true));
				}
			}
			if (use_bi) {
				if (fragments.size() > 1 && !clone) {
					// The strip: the box laid out on one line, this fragment's part of it clipped out (grown by the image's outset on the
					// sides this fragment has).
					float outset[4] = {};
					border_image_outsets(*st, b.border, outset);
					Rect2 clip = frag.border_rect;
					clip.position.y -= outset[0];
					clip.size.y += outset[0] + outset[2];
					if (has_left) {
						clip.position.x -= outset[3];
						clip.size.x += outset[3];
					}
					if (has_right) {
						clip.size.x += outset[1];
					}
					RoundedRect clip_shape;
					clip_shape.rect = clip;
					push_clip(clip_shape, p_id);
					emit_border_image(strip, *st, bi_img);
					emit_simple(PAINT_POP_CLIP, p_id);
				} else {
					Box whole = tmp;
					whole.border = b.border;
					emit_border_image(whole, *st, bi_img);
				}
			}
			offset_on_line += raw_rect.size.x;
		}
	}

	// ---- Scrollbars (overlay style: thin thumbs, no track) ----

	// A right-to-left scroll container has its vertical bar on the left (what Chrome does).
	void emit_scrollbar_thumbs(const Rect2 &p_client, const Vector2 &p_scroll_size, const Vector2 &p_offset, bool p_vertical, bool p_horizontal, bool p_rtl = false) {
		const Color thumb(0.0f, 0.0f, 0.0f, 0.38f);
		if (p_vertical && p_scroll_size.y > p_client.size.y + 0.5f && p_client.size.y > 0.0f) {
			const float len = MAX(24.0f, p_client.size.y * p_client.size.y / p_scroll_size.y);
			const float range = p_scroll_size.y - p_client.size.y;
			const float t = range > 0.0f ? CLAMP(p_offset.y / range, 0.0f, 1.0f) : 0.0f;
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape.rect = Rect2(p_rtl ? p_client.position.x + 2.0f : p_client.position.x + p_client.size.x - 8.0f, p_client.position.y + 2.0f + (p_client.size.y - 4.0f - len) * t, 6.0f, len);
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2(3, 3);
			}
			op.color = thumb;
			emit(op);
		}
		if (p_horizontal && p_scroll_size.x > p_client.size.x + 0.5f && p_client.size.x > 0.0f) {
			const float len = MAX(24.0f, p_client.size.x * p_client.size.x / p_scroll_size.x);
			const float range = p_scroll_size.x - p_client.size.x;
			const float t = range > 0.0f ? CLAMP(p_offset.x / range, 0.0f, 1.0f) : 0.0f;
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape.rect = Rect2(p_client.position.x + 2.0f + (p_client.size.x - 4.0f - len) * t, p_client.position.y + p_client.size.y - 8.0f, len, 6.0f);
			for (int i = 0; i < 4; i++) {
				op.shape.radii[i] = Vector2(3, 3);
			}
			op.color = thumb;
			emit(op);
		}
	}

	// A box drawn from a style alone, where no box of the layout tree is: a scrollbar part. Shadows, background colour and layers, border.
	void emit_part(const Rect2 &p_rect, const ComputedStyle &p_style, BoxId p_owner) {
		if (p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f || p_style.display == DISPLAY_NONE || p_style.visibility != VISIBILITY_VISIBLE) {
			return;
		}
		Box tmp;
		tmp.border_rect = p_rect;
		tmp.style = &p_style;
		for (int i = 0; i < 4; i++) {
			const float w = p_style.border_width[i];
			(&tmp.border.top)[i] = w > 0.0f && p_style.border_style[i] != BORDER_NONE ? (w < 1.0f ? 1.0f : Math::floor(w)) : 0.0f;
		}
		const RoundedRect border = make_border_shape(tmp, p_style);
		const RoundedRect padding = inset_shape(border, tmp.border);
		emit_shadows(p_style, border, false);
		const bool has_bg = p_style.background_color.a > 0.0f;
		PaintOp border_op = make_box_op(tmp, p_style, border, false, true);
		bool has_border = false;
		for (int i = 0; i < 4; i++) {
			has_border = has_border || border_op.border_widths[i] > 0.0f;
		}
		if (p_style.background_layers.is_empty()) {
			if (has_bg || has_border) {
				PaintOp op = make_box_op(tmp, p_style, border, has_bg, true);
				op.box = p_owner;
				emit(op);
			}
		} else {
			if (has_bg) {
				PaintOp op = make_box_op(tmp, p_style, border, true, false);
				op.box = p_owner;
				emit(op);
			}
			for (int i = (int)p_style.background_layers.size() - 1; i >= 0; i--) {
				emit_background_layer(p_style.background_layers[i], border, padding, padding, p_style.image_rendering >= 3, &p_style);
			}
			if (has_border) {
				border_op.box = p_owner;
				emit(border_op);
			}
		}
	}

	void emit_flat(const Rect2 &p_rect, const Color &p_color, float p_radius = 0.0f) {
		if (p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f || p_color.a <= 0.0f) {
			return;
		}
		PaintOp op;
		op.type = PAINT_BOX;
		op.shape.rect = p_rect;
		const float r = MIN(p_radius, MIN(p_rect.size.x, p_rect.size.y) * 0.5f);
		for (int i = 0; i < 4; i++) {
			op.shape.radii[i] = Vector2(r, r);
		}
		op.color = p_color;
		emit(op);
	}

	// A scrollbar part: its own style when the page gave it one, else a plain box in the default colour.
	void emit_scrollbar_part(const Rect2 &p_rect, const ComputedStyle *p_style, const Color &p_color, float p_radius, BoxId p_owner) {
		if (p_style) {
			emit_part(p_rect, *p_style, p_owner);
		} else {
			emit_flat(p_rect, p_color, p_radius);
		}
	}

	// A scrollbar button's triangle as rows (columns, for a horizontal bar) of whole pixels, as Chrome draws it: the tip row is 1 or 2 px wide
	// and each row after it grows by 2; a pressed arrow loses its base row.
	void emit_scrollbar_arrow(const ScrollbarArrow &p_arrow) {
		if (p_arrow.rect.size.x <= 0.0f || p_arrow.rect.size.y <= 0.0f || p_arrow.color.a <= 0.0f) {
			return;
		}
		const bool vertical = p_arrow.direction < 2;
		const bool tip_first = p_arrow.direction == 0 || p_arrow.direction == 2; // up and left: the base is the last row
		const int rows = (int)(vertical ? p_arrow.rect.size.y : p_arrow.rect.size.x);
		const float across = vertical ? p_arrow.rect.size.x : p_arrow.rect.size.y;
		for (int i = 0; i < rows; i++) {
			const int from_tip = tip_first ? i : rows - 1 - i;
			if (p_arrow.size_count > 0 && i >= p_arrow.size_count) {
				break;
			}
			if (p_arrow.size_count == 0 && p_arrow.pressed && from_tip == rows - 1) {
				continue;
			}
			const float w = p_arrow.size_count > 0 ? (float)p_arrow.sizes[i] : (float)(p_arrow.tip + 2 * from_tip);
			const float off = (across - w) * 0.5f;
			if (vertical) {
				emit_flat(Rect2(p_arrow.rect.position.x + off, p_arrow.rect.position.y + i, w, 1.0f), p_arrow.color);
			} else {
				emit_flat(Rect2(p_arrow.rect.position.x + i, p_arrow.rect.position.y + off, 1.0f, w), p_arrow.color);
			}
		}
	}

	// The scrollbars of p_box (0 is the document), over its content. False when the view draws none for it.
	bool emit_scrollbars(BoxId p_box) {
		if (!ctx.scrollbars) {
			return false;
		}
		ScrollbarVisual vis;
		if (!ctx.scrollbars->describe(p_box, vis)) {
			return true; // the view has the say, and draws none (scrollbar-width: none, overflow that does not scroll)
		}
		for (int i = 0; i < 2; i++) {
			const ScrollbarBarVisual &bar = vis.bars[i];
			if (!bar.present) {
				continue;
			}
			if (!bar.overlay) {
				emit_scrollbar_part(bar.bar, bar.bar_style, Color(0, 0, 0, 0), 0.0f, p_box);
				emit_scrollbar_part(bar.track, bar.track_style, bar.track_color, 0.0f, p_box);
				emit_scrollbar_part(bar.button_start, bar.button_start_style, bar.track_color, 0.0f, p_box);
				emit_scrollbar_part(bar.button_end, bar.button_end_style, bar.track_color, 0.0f, p_box);
			} else if (bar.track_color.a > 0.0f) {
				emit_flat(bar.track, bar.track_color);
			}
			emit_scrollbar_part(bar.thumb, bar.thumb_style, bar.thumb_color, bar.thumb_radius, p_box);
			if (!bar.overlay) {
				emit_scrollbar_arrow(bar.arrows[0]);
				emit_scrollbar_arrow(bar.arrows[1]);
			}
		}
		if (vis.corner.size.x > 0.0f && vis.corner.size.y > 0.0f) {
			emit_scrollbar_part(vis.corner, vis.corner_style, vis.corner_color, 0.0f, p_box);
		}
		return true;
	}

	// ---- Painting order ----

	// Task 712 (DL-17): a clip's region is looked into by every owner above it, and again by the clip when it is painted: a box nested in d clips was
	// visited d + 1 times. Inside a clip an owner above takes nothing that is not fixed or absolutely positioned (every other positioned box or
	// stacking context is claimed by the clip, clip_claims()), so a region in which the walk that went through it saw no such box is not walked
	// again for another owner of this build. `clip_region_memo` is what each walk learned of the region of a clip (0 not known, 1 none, 2 one may be).
	// A page whose styles have no absolute or fixed box does not look into a clip for one at all.
	LocalVector<uint8_t> clip_region_memo;
	uint32_t collect_visited = 0; // boxes the walks looked at (for the tests)
	uint8_t clip_region_known(BoxId p_clip) {
		if (ctx.styles && !ctx.styles->may_have_abspos) {
			return 1;
		}
		return p_clip < clip_region_memo.size() ? clip_region_memo[p_clip] : 0;
	}
	void clip_region_learned(BoxId p_clip, bool p_escapes) {
		if (clip_region_memo.size() != tree.boxes.size()) {
			clip_region_memo.resize(tree.boxes.size());
			for (uint32_t i = 0; i < clip_region_memo.size(); i++) {
				clip_region_memo[i] = 0;
			}
		}
		clip_region_memo[p_clip] = p_escapes ? 2 : 1;
	}

	// Finds the positioned boxes and stacking contexts p_owner is responsible for painting (the ones no nearer owner
	// claims), without descending into them: they collect their own descendants when painted.
	void collect(BoxId p_owner, bool p_owner_is_sc, Lists &r_lists) {
		LocalVector<BoxId> clip_stack;
		_collect_rec(p_owner, p_owner, p_owner_is_sc, clip_stack, r_lists);
		PaintCache::collect_visits += collect_visited;
		collect_visited = 0;
	}

	// True when a fixed or an absolutely positioned box was seen at or below p_parent (what a clip's region is remembered by).
	bool _collect_rec(BoxId p_parent, BoxId p_owner, bool p_owner_is_sc, LocalVector<BoxId> &p_clip_stack, Lists &r_lists) {
		bool escapes = false;
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			collect_visited++;
			if (box(c).top_layer) {
				continue; // painted last, from LayoutTree::top_layer, whatever it is inside
			}
			// (Not culled here: the lists of a box are collected before its clip and scroll layer are pushed, when `visible` is not what
			// they are painted in. paint_atomic() culls them.)
			if (is_positioned(c) || is_stacking_context(c)) {
				const ComputedStyle *st = style(c);
				if (st && (st->position == POSITION_FIXED || st->position == POSITION_ABSOLUTE)) {
					escapes = true;
				}
				if (st && st->position == POSITION_FIXED) {
					if (p_owner == root_box) {
						fixed_list.push_back(c);
						for (BoxId a = box(c).parent; a != INVALID_BOX && a != p_owner; a = box(a).parent) {
							if (fixed_ancestors.has(a)) {
								break;
							}
							fixed_ancestors.insert(a);
							if (a < out.chunks.size() && out.chunks[a]) {
								out.chunks[a]->had_fixed_descendant = true;
							}
						}
					}
					continue;
				}
				bool claimed_inner = false;
				for (int i = (int)p_clip_stack.size() - 1; i >= 0 && !claimed_inner; i--) {
					claimed_inner = clip_claims(p_clip_stack[i], c);
				}
				if (!claimed_inner && (p_owner_is_sc || clip_claims(p_owner, c))) {
					Collected col;
					col.box = c;
					col.z = z_of(c);
					col.seq = r_lists.seq++;
					(col.z < 0 ? r_lists.neg : (col.z == 0 ? r_lists.zero : r_lists.pos)).push_back(col);
					for (BoxId a = box(c).parent; a != INVALID_BOX && a != p_owner; a = box(a).parent) {
						if (escaped_ancestors.has(a)) {
							break;
						}
						escaped_ancestors.insert(a);
						if (a < out.chunks.size() && out.chunks[a]) {
							out.chunks[a]->had_escaped_children = true;
						}
					}
				}
				if (!is_stacking_context(c)) {
					// A positioned box with z-index auto paints as a unit but is no stacking context (CSS 2 Appendix E
					// 8.4.1.8): the positioned descendants it holds belong to this owner's lists, so keep looking inside it.
					escapes = _collect_into(c, p_owner, p_owner_is_sc, p_clip_stack, r_lists) || escapes;
				}
				continue;
			}
			escapes = _collect_into(c, p_owner, p_owner_is_sc, p_clip_stack, r_lists) || escapes;
		}
		return escapes;
	}

	// The walk below the box c of a walk: through the clip stack when c clips, and not at all into a clip whose region an earlier walk of this build
	// found to hold nothing an owner above could take.
	_FORCE_INLINE_ bool _collect_into(BoxId c, BoxId p_owner, bool p_owner_is_sc, LocalVector<BoxId> &p_clip_stack, Lists &r_lists) {
		const bool is_clip = clips(c);
		if (!is_clip) {
			return _collect_rec(c, p_owner, p_owner_is_sc, p_clip_stack, r_lists);
		}
		if (!PaintCache::test_old_collect && clip_region_known(c) == 1) {
			return false;
		}
		p_clip_stack.push_back(c);
		const bool inner = _collect_rec(c, p_owner, p_owner_is_sc, p_clip_stack, r_lists);
		p_clip_stack.remove_at(p_clip_stack.size() - 1);
		if (!PaintCache::test_old_collect) {
			clip_region_learned(c, inner);
		}
		return inner;
	}

	bool skipped_in_flow(BoxId p_id) const {
		return is_positioned(p_id) || is_stacking_context(p_id);
	}

	// Task 713: the ops a box emits into the chunk being built are noted (BoxOpsRange), so that a paint change to the box can emit them again alone.
	// What is painted twice into a chunk (the passes of a text shadow, a reflection, inside a projection) is not described by them.
	void note_range(BoxId p_box, BoxOpsRange::Kind p_kind, uint32_t p_begin, bool p_outline) {
		if (!cur_chunk) {
			return;
		}
		if (text_shadow_on || reflect_depth > 0 || !proj_stack.is_empty()) {
			ensure_patch(cur_chunk).ranges_bad = true;
			return;
		}
		ChunkPatchData &pd = ensure_patch(cur_chunk);
		BoxOpsRange r;
		r.box = p_box;
		r.kind = p_kind;
		r.outline = p_outline;
		r.begin = p_begin;
		r.end = cur_chunk->ops.size();
		pd.ranges.push_back(r);
	}

	// A chunk keeps the data for setting its ops in place only when it has enough of them (finish_patch_data()), but every chunk is given one
	// while it is built: a chunk that does not keep it hands it back here, with the room its ranges grew to, for the next chunk (task 714: a
	// chunk of two ops was two heap blocks and two frees of this).
	struct PatchPool {
		LocalVector<ChunkPatchData *> spare;
		~PatchPool() {
			for (ChunkPatchData *pd : spare) {
				memdelete(pd);
			}
		}
	};
	static PatchPool &patch_pool() {
		static thread_local PatchPool pool;
		return pool;
	}

	static void recycle_patch_data(ChunkPatchData *p_pd) {
		PatchPool &pool = patch_pool();
		if (pool.spare.size() >= 8 || p_pd->ranges.get_capacity() > 256) {
			memdelete(p_pd);
			return;
		}
		p_pd->ranges.clear();
		p_pd->first_range.clear();
		p_pd->index_built = false;
		p_pd->ranges_bad = false;
		p_pd->ranges_ok = false;
		p_pd->has_inner = false;
		p_pd->inner = ChunkInner();
		p_pd->scroll_op = -1;
		p_pd->bars_begin = 0;
		p_pd->bars_end = 0;
		pool.spare.push_back(p_pd);
	}

	static ChunkPatchData &ensure_patch(DisplayChunk *p_chunk) {
		if (!p_chunk->patch) {
			PatchPool &pool = patch_pool();
			if (pool.spare.is_empty()) {
				p_chunk->patch = memnew(ChunkPatchData);
			} else {
				p_chunk->patch = pool.spare[pool.spare.size() - 1];
				pool.spare.resize(pool.spare.size() - 1);
			}
		}
		return *p_chunk->patch;
	}

	void walk_blocks(BoxId p_parent) {
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			if (skipped_in_flow(c) || is_atomic(c) || culled(c)) {
				continue;
			}
			const Box &cb = box(c);
			if (cb.type == BOX_BLOCK_CONTAINER && !cb.inline_level) {
				const uint32_t begin = cur_chunk->ops.size();
				const int outlines = outline_ops.size();
				emit_own(c);
				note_range(c, BoxOpsRange::OWN, begin, outline_ops.size() != outlines);
			}
			walk_blocks(c);
			if (cb.has_border_override && cb.style && cb.style->border_collapse) {
				emit_collapsed_borders(c);
			}
		}
	}

	// The background of a block's ::first-line: one rectangle behind the line's content, painted before the inline content like the
	// background of an inline box around that line would be.
	void emit_first_line_decor(BoxId p_id) {
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!b.first_line_style || b.inline_fragments.is_empty() || !st || st->visibility != VISIBILITY_VISIBLE) {
			return;
		}
		const ComputedStyle &fl = *b.first_line_style;
		RoundedRect shape;
		shape.rect = b.inline_fragments[0].border_rect;
		if (fl.background_color.a > 0.0f) {
			Box tmp;
			tmp.border_rect = shape.rect;
			emit(make_box_op(tmp, fl, shape, true, false));
		}
		for (int i = fl.background_layers.size() - 1; i >= 0; i--) {
			emit_background_layer(fl.background_layers[i], shape, shape, shape, st->image_rendering >= 3, &fl);
		}
	}

	void walk_inline(BoxId p_parent) {
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			if (skipped_in_flow(c) || culled(c)) {
				continue;
			}
			if (is_atomic(c)) {
				paint_atomic(c);
				continue;
			}
			const Box &cb = box(c);
			const uint32_t begin = cur_chunk->ops.size();
			const int outlines = outline_ops.size();
			switch (cb.type) {
				case BOX_TEXT:
					emit_text(c);
					note_range(c, BoxOpsRange::TEXT, begin, outline_ops.size() != outlines);
					break;
				case BOX_INLINE:
					emit_inline_decor(c);
					note_range(c, BoxOpsRange::DECOR, begin, outline_ops.size() != outlines);
					walk_inline(c);
					break;
				case BOX_BLOCK_CONTAINER:
				case BOX_FLEX:
				case BOX_GRID:
					emit_first_line_decor(c);
					note_range(c, BoxOpsRange::FIRST_LINE, begin, outline_ops.size() != outlines);
					walk_inline(c);
					break;
				default:
					break;
			}
		}
	}

	void paint_list(const LocalVector<Collected> &p_list) {
		for (const Collected &c : p_list) {
			paint_atomic(c.box);
		}
	}

	// -godot-material: the shader the element's layer composites with, and the uniforms to give it: the --shader-* custom properties,
	// then -godot-shader-params (or the arguments of shader()), then the script's. `-godot-material` names a ShaderMaterial or a
	// .gdshader; a lone `url()` or `shader()` in `filter` is the same thing (fork extension: filter: url(res://shaders/glow.gdshader)).
	// Returns the index into DisplayList::materials, or -1 when the element has none that loads.
	int add_material(const Box &p_box, const ComputedStyle &p_style, const Transform2D &p_inner = Transform2D(), bool p_pointer = true, const FilterFunction *p_function = nullptr, const Matrix4 *p_projection = nullptr) {
		String url = p_style.game().godot_material;
		const Vector<ShaderParam> *function_args = nullptr;
		if (p_function) {
			url = p_function->url; // one step of a filter list that mixes shaders and CSS functions
			function_args = &p_function->shader_args;
		}
		if (url.is_empty() && p_style.effects().filter.size() == 1 && (p_style.effects().filter[0].kind == FilterFunction::URL || p_style.effects().filter[0].kind == FilterFunction::SHADER)) {
			url = p_style.effects().filter[0].url;
			function_args = &p_style.effects().filter[0].shader_args;
		}
		if (url.is_empty()) {
			for (const FilterFunction &f : p_style.effects().filter) {
				if ((f.kind == FilterFunction::URL || f.kind == FilterFunction::SHADER) && ctx.gate) {
					// A shader takes the element's one layer: the other functions of the list cannot run beside it.
					ctx.gate->warn_once("filter_shader_list", "HtmlView: a shader in `filter` must be the only function of the list; the filter is ignored.");
				}
			}
			return -1;
		}
		const CssShader *css_shader = html_ui_load_css_shader(url, ctx.base_path, ctx.gate);
		if (!css_shader) {
			return -1; // refused, missing or not a shader that compiles (said once): the element is drawn without it
		}
		MaterialSpec spec;
		spec.material = css_shader->material;
		Vector<ShaderParam> over = p_style.game().godot_shader_params;
		if (function_args) {
			for (const ShaderParam &sp : *function_args) {
				bool replaced = false;
				for (int i = 0; i < over.size(); i++) {
					if (over[i].name == sp.name) {
						over.write[i] = sp;
						replaced = true;
					}
				}
				if (!replaced) {
					over.push_back(sp);
				}
			}
		}
		if (ctx.script_shader_params && p_box.node != INVALID_NODE) {
			const ScriptShaderParams *script = ctx.script_shader_params->getptr(p_box.node);
			if (script && dom && dom->is_alive(p_box.node, script->node_generation)) {
				for (const KeyValue<StringName, Variant> &kv : script->values) {
					ShaderParam sp;
					sp.name = kv.key;
					sp.value = kv.value;
					bool replaced = false;
					for (int i = 0; i < over.size(); i++) {
						if (over[i].name == sp.name) {
							over.write[i] = sp;
							replaced = true;
						}
					}
					if (!replaced) {
						over.push_back(sp);
					}
				}
			}
		}
		const float margin = MAX(p_style.game().godot_material_margin, 0.0f);
		CssShaderImplicit implicit;
		implicit.size = p_box.border_rect.size + Vector2(margin, margin) * 2.0f;
		implicit.box = Rect2(Vector2(margin, margin), p_box.border_rect.size);
		implicit.scale = ctx.raster_scale;
		if (p_pointer) {
			pointer_for(implicit, *css_shader, p_box.border_rect.grow(margin), p_inner, p_projection);
		}
		html_ui_css_shader_params(*css_shader, p_style, over, implicit, ctx.base_path, ctx.gate, spec.params);
		spec.params_hash = html_ui_css_shader_hash(spec.params);
		note_shader(css_shader);
		cur_materials().push_back(spec);
		return cur_materials().size() - 1;
	}

	// Whether a box below p_id has a backdrop-filter (what is not a text or an anonymous box; a very large subtree counts as having none,
	// which leaves such a backdrop out as it was).
	bool subtree_has_backdrop(BoxId p_id) const {
		if (ctx.styles && !ctx.styles->may_have_backdrop && !(pc && pc->test_old_moved_patch)) {
			return false; // no style of the page has one: nothing to walk for (task 724, DL-11)
		}
		// The answer kept with the chunk of the box, while nothing below the box has changed (task 712, DL-11).
		SubtreeScan *kept = scan_kept(p_id);
		const bool hit = kept && (kept->have & SubtreeScan::HAVE_BACKDROP);
		if (hit && !PaintCache::test_check_scans) {
			PaintCache::scan_hits++;
			return kept->backdrop;
		}
		const bool found = backdrop_walk(p_id);
		if (hit) {
			PaintCache::scan_hits++;
			if (found != kept->backdrop) {
				PaintCache::scan_mismatches++;
			}
			return kept->backdrop;
		}
		if (kept) {
			kept->backdrop = found;
			kept->have |= SubtreeScan::HAVE_BACKDROP;
		}
		return found;
	}

	bool backdrop_walk(BoxId p_id) const {
		if (pc) {
			pc->backdrop_walks++;
		}
		if (pc) {
			PaintCache::subtree_scans++; // (a view with no paint cache keeps nothing and is not what is counted)
		}
		LocalVector<BoxId> todo;
		todo.push_back(p_id);
		int budget = 4000;
		while (!todo.is_empty() && budget-- > 0) {
			const BoxId id = todo[todo.size() - 1];
			todo.remove_at(todo.size() - 1);
			if (pc) {
				PaintCache::scan_box_visits++;
			}
			const Box &bx = box(id);
			if (id != p_id && bx.style && !bx.anonymous && bx.type != BOX_TEXT && !bx.style->effects().backdrop_filter.is_empty()) {
				return true;
			}
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				todo.push_back(c);
			}
		}
		return false;
	}

	// The scans kept for the box p_id (task 712, DL-11), when it has a chunk and they can be kept; null otherwise. What is kept
	// is true of the boxes below p_id while nothing there changes, and of p_id's own style as far as it reaches them with no mark of their own: the
	// text below inherits its `visibility`, and the perspective it gives its children changes what they are drawn at (a box with one is not kept).
	SubtreeScan *scan_kept(BoxId p_id) const {
		// (The chunk of the box as the list holds it, not the one being written: a box set again in place is painted into a scratch chunk.)
		if (!pc || PaintCache::test_no_scan_cache || p_id >= out.chunks.size() || !out.chunks[p_id] || out.chunks[p_id]->box != p_id) {
			return nullptr;
		}
		const Box &b = box(p_id);
		if (!b.style || b.anonymous || b.type == BOX_TEXT || b.style->transform3d().perspective > 0.0f) {
			return nullptr;
		}
		SubtreeScan *&kept = out.chunks[p_id]->scan;
		if (kept && (kept->node != b.node || kept->own_visibility != (uint8_t)b.style->visibility)) {
			memdelete(kept);
			kept = nullptr;
		}
		if (!kept) {
			kept = memnew(SubtreeScan);
			out.has_scans = true;
			kept->node = b.node;
			kept->own_visibility = (uint8_t)b.style->visibility;
			// A pseudo-element of the box paints from the box's own style: a change of that is a change below it.
			LocalVector<BoxId> todo;
			todo.push_back(p_id);
			while (!todo.is_empty() && kept->own_dirty_ok) {
				const BoxId id = todo[todo.size() - 1];
				todo.remove_at(todo.size() - 1);
				for (BoxId c = box(id).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
					if (box(c).pseudo != PSEUDO_ELEMENT_NONE) {
						kept->own_dirty_ok = false;
						break;
					}
					if (box(c).anonymous) {
						todo.push_back(c);
					}
				}
			}
		}
		return kept;
	}

	// The incremental pass tells the scans where something changed: the boxes above p_box (and p_box itself when p_inclusive) lose what they kept of
	// the subtree below them.
	void drop_scans_above(BoxId p_box, bool p_inclusive) {
		if (!out.has_scans || p_box == INVALID_BOX || p_box >= tree.boxes.size() || PaintCache::test_no_scan_drop) {
			return; // (a page no scan was ever made for, which is most of them, walks nowhere)
		}
		HtmlUI::FixedWork::scan_drop_walks++;
		for (BoxId a = p_inclusive ? p_box : box(p_box).parent; a != INVALID_BOX; a = box(a).parent) {
			if (a < out.chunks.size() && out.chunks[a] && out.chunks[a]->scan) {
				memdelete(out.chunks[a]->scan);
				out.chunks[a]->scan = nullptr;
			}
		}
	}
	void drop_scan_of(BoxId p_box) {
		if (!PaintCache::test_no_scan_drop && p_box < out.chunks.size() && out.chunks[p_box] && out.chunks[p_box]->scan) {
			memdelete(out.chunks[p_box]->scan);
			out.chunks[p_box]->scan = nullptr;
		}
	}

	// The area an element's picture can cover: its own and its descendants' border boxes, with their box shadows and outlines. A
	// box that clips contributes its own box only (what is inside cannot reach out of it).
	Rect2 ink_rect(BoxId p_id) const {
		const Box &own = box(p_id);
		Rect2 total = own.border_rect;
		if (own.style && own.type != BOX_TEXT) {
			total = total.merge(ink_of_box(own, *own.style, false, Matrix4()));
		}
		// What is below it: kept with the chunk of the box while nothing there changes (task 712, DL-11). A box below it that has a transform
		// (or a perspective, or is a plane of a 3D context) is not kept: what it reaches depends on boxes the walk does not look at.
		Rect2 below;
		bool any = false;
		SubtreeScan *kept = scan_kept(p_id);
		const bool hit = kept && (kept->have & SubtreeScan::HAVE_INK);
		if (hit) {
			PaintCache::scan_hits++;
			any = kept->ink_any;
			below = kept->ink;
			if (!PaintCache::test_check_scans) {
				return any ? total.merge(below) : total;
			}
		}
		Rect2 walked;
		bool walked_any = false;
		const bool cacheable = ink_walk(p_id, walked, walked_any);
		if (hit) {
			if (walked_any != any || (any && walked != below)) {
				PaintCache::scan_mismatches++;
			}
		} else {
			any = walked_any;
			below = walked;
			if (kept && cacheable) {
				kept->ink = walked;
				kept->ink_any = walked_any;
				kept->have |= SubtreeScan::HAVE_INK;
			}
		}
		return any ? total.merge(below) : total;
	}

	// The ink of one box: its border box with its box shadows and outline, moved by what lies between it and the element (p_moved, p_acc).
	Rect2 ink_of_box(const Box &p_box, const ComputedStyle &p_style, bool p_moved, const Matrix4 &p_acc) const {
		Rect2 r = p_box.border_rect;
		for (const Shadow &sh : p_style.box_shadow) {
			if (!sh.inset) {
				Rect2 sr = p_box.border_rect.grow(MAX(sh.spread, 0.0f) + sh.blur);
				sr.position += Vector2(sh.offset_x, sh.offset_y);
				r = r.merge(sr);
			}
		}
		if (p_style.outline_style != BORDER_NONE && p_style.outline_width > 0.0f) {
			const float reach = p_style.outline_auto ? FOCUS_RING_WIDTH : p_style.outline_width;
			r = r.merge(p_box.border_rect.grow(reach + MAX(p_style.outline_offset, 0.0f)));
		}
		if (p_moved) {
			// Something above it is transformed: what it covers in the element's coordinates is the bounds of the moved rect.
			if (p_acc.is_affine_2d()) {
				r = p_acc.to_transform_2d().xform(r);
			} else {
				const ProjectedQuad q = html_ui_project_quad(p_acc, r);
				if (!q.visible) {
					r = Rect2(r.position, Vector2());
				} else {
					r = Rect2(q.points[0], Vector2());
					for (const Vector2 &v : q.points) {
						r.expand_to(v);
					}
				}
			}
		}
		return r;
	}

	// The ink of the boxes below p_id (not p_id itself): r_rect is their union, r_any whether there is one. False when it depends on more than the
	// boxes below (a transform, a perspective, a plane of a 3D context in the way), so it must not be kept.
	bool ink_walk(BoxId p_id, Rect2 &r_rect, bool &r_any) const {
		struct Item {
			BoxId id;
			Matrix4 acc; // what moves this box's coordinates into the element's own, when something between them has a transform
			bool moved;
		};
		if (pc) {
			PaintCache::subtree_scans++; // (a view with no paint cache keeps nothing and is not what is counted)
		}
		bool cacheable = true;
		r_any = false;
		LocalVector<Item> todo;
		for (BoxId c = box(p_id).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			todo.push_back({ c, Matrix4(), false });
		}
		while (!todo.is_empty()) {
			const Item item = todo[todo.size() - 1];
			todo.remove_at(todo.size() - 1);
			if (pc) {
				PaintCache::scan_box_visits++;
			}
			const BoxId id = item.id;
			const Box &bx = box(id);
			const ComputedStyle *st = bx.style;
			Matrix4 acc = item.acc;
			bool moved = item.moved;
			if (st && bx.type != BOX_TEXT && !bx.anonymous) {
				if (transform_is_participant(tree, id)) {
					cacheable = false;
					continue; // a plane of the same 3D rendering context has a picture of its own
				}
				if (st->has_transform() || st->has_transform_family() || st->transform3d().perspective > 0.0f || st->transform3d().backface_hidden || parent_has_perspective(id)) {
					cacheable = false;
				}
				if (st->has_transform() || parent_has_perspective(id)) {
					bool any = false;
					const Matrix4 m = transform_box_matrix(tree, id, &any);
					if (any) {
						acc = acc * m;
						moved = true;
					}
				}
			}
			if (st && bx.type != BOX_TEXT) {
				const Rect2 r = ink_of_box(bx, *st, moved, acc);
				r_rect = r_any ? r_rect.merge(r) : r;
				r_any = true;
				if (clips(id)) {
					continue;
				}
			}
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				todo.push_back({ c, acc, moved });
			}
		}
		return cacheable;
	}

	// What an element with opacity < 1 needs to fade as Chrome does (the element's picture is made once, then faded): `overlap` says two
	// things inside it paint over each other, so fading them one by one shows the one through the other; `nesting` says something inside
	// needs a canvas group or an offscreen picture of its own (a rounded clip, a filter, a mask, a shader, a blend, another group
	// opacity), which a canvas group cannot hold. A subtree too big to look at counts as both. The scan is conservative: it
	// compares the bounding rectangles of what the boxes paint (a border is four strips), never the pixels.
	struct OpacityScan {
		bool overlap = false;
		bool nesting = false;
	};
	// One walk of scan_opacity(): the rectangles found so far and what they say. `below` is the rectangles of the boxes below the one asked about,
	// when this walk is of the box alone and they were worked out (or kept) before.
	struct OpacityState {
		LocalVector<ScanUnit> units;
		const LocalVector<ScanUnit> *below = nullptr;
		OpacityScan res;
		uint32_t visited = 0;
		bool cacheable = true; // what was found depends on the boxes looked at alone
		bool overlaps_any(const LocalVector<ScanUnit> &p_list, const Rect2 &p_rect, BoxId p_owner) {
			for (const ScanUnit &u : p_list) {
				if (u.owner != p_owner) {
					const Rect2 i = u.rect.intersection(p_rect);
					if (i.size.x > 0.25f && i.size.y > 0.25f) {
						res.overlap = true;
						return true;
					}
				}
			}
			return false;
		}
		void add_unit(const Rect2 &p_rect, BoxId p_owner) {
			if (p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f || res.overlap) {
				return;
			}
			if ((below && overlaps_any(*below, p_rect, p_owner)) || overlaps_any(units, p_rect, p_owner)) {
				return;
			}
			if (units.size() + (below ? below->size() : 0) >= 64) {
				res.overlap = true;
				return;
			}
			units.push_back({ p_rect, p_owner });
		}
	};

	// What one box adds to a scan_opacity() of p_id; true when the boxes below it are to be looked at too.
	bool opacity_visit(BoxId id, BoxId p_id, int p_depth, bool p_own_clip_nests, OpacityState &s) {
		const Box &bx = box(id);
		const ComputedStyle *st = bx.style;
		if (bx.type == BOX_TEXT) {
			if (st && st->visibility == VISIBILITY_VISIBLE) {
				for (const TextFragment &f : bx.text_fragments) {
					if (!f.clamped) {
						s.add_unit(f.rect, id);
					}
				}
			}
			return false;
		}
		if (st && !bx.anonymous) {
			if (id != p_id) {
				if (!st->effects().filter.is_empty()) {
					s.cacheable = false; // plan_img_shadows() reads the layers around the box, which are no part of what is kept
				}
				if (st->has_transform_family() || parent_has_perspective(id)) {
					s.res.overlap = true; // the boxes' rectangles are not where they are drawn
				}
				if (!st->effects().backdrop_filter.is_empty()) {
					// a backdrop-filter reads what is painted behind it inside the nearest group (Chrome: the backdrop root), so it needs
					// a picture of its own to read, and fading things that overlap is what that group is for
					s.res.nesting = true;
					s.res.overlap = true;
				}
				Vector<ImgShadowLayer> shadow_layers;
				if (!st->effects().filter.is_empty() && plan_img_shadows(id, bx, *st, shadow_layers, Transform2D())) {
					s.res.overlap = true; // an <img> drawn as its shadows and itself: they overlap, so a fade over it is one group's (task 548)
				} else if (!st->effects().filter.is_empty() || st->has_mask() || st->clip().clip_path.kind != ClipPath::NONE || !st->game().godot_material.is_empty() || st->mix_blend_mode != BLEND_NORMAL || st->isolation_isolate || st->used_preserve_3d()) {
					s.res.nesting = true;
				} else if (st->opacity < 1.0f && p_depth < 4 && scan_opacity(id, p_depth + 1).overlap) {
					s.res.nesting = true;
				}
			}
			if ((st->clip().clip_path.kind != ClipPath::NONE && (id != p_id || p_own_clip_nests)) || ((id != p_id || p_own_clip_nests) && clips(id) && make_border_shape(bx, *st).is_rounded())) {
				s.res.nesting = true; // (a filter's own rounded clip is the shader's, so it does not count for a filter)
			}
			if (st->visibility == VISIBILITY_VISIBLE) {
				bool image = false;
				for (const BackgroundLayer &l : st->background_layers) {
					image = image || l.image_kind != BackgroundLayer::IMAGE_NONE;
				}
				const bool fill = st->background_color.a > 0.0f || image;
				const Rect2 r = bx.border_rect;
				if (bx.type == BOX_INLINE && !bx.inline_fragments.is_empty()) {
					if (fill) {
						for (const InlineFragment &f : bx.inline_fragments) {
							s.add_unit(f.border_rect, id);
						}
					}
				} else if (bx.type == BOX_REPLACED || fill) {
					s.add_unit(r, id);
				} else {
					// a border alone: its four strips, so the box's content is not counted as under it
					const float *w = st->border_width;
					if (w[0] > 0.0f && st->border_color[0].a > 0.0f) {
						s.add_unit(Rect2(r.position, Vector2(r.size.x, w[0])), id);
					}
					if (w[2] > 0.0f && st->border_color[2].a > 0.0f) {
						s.add_unit(Rect2(r.position + Vector2(0, r.size.y - w[2]), Vector2(r.size.x, w[2])), id);
					}
					if (w[3] > 0.0f && st->border_color[3].a > 0.0f) {
						s.add_unit(Rect2(r.position, Vector2(w[3], r.size.y)), id);
					}
					if (w[1] > 0.0f && st->border_color[1].a > 0.0f) {
						s.add_unit(Rect2(r.position + Vector2(r.size.x - w[1], 0), Vector2(w[1], r.size.y)), id);
					}
				}
				for (const Shadow &sh : st->box_shadow) {
					if (!sh.inset && (sh.color.a > 0.0f)) {
						Rect2 sr = r.grow(MAX(sh.spread, 0.0f) + sh.blur);
						sr.position += Vector2(sh.offset_x, sh.offset_y);
						s.add_unit(sr, id);
					}
				}
			}
		}
		if (id != p_id && bx.type == BOX_REPLACED) {
			return false;
		}
		return true;
	}

	// The boxes below p_id (not p_id itself), looked at in the order the whole scan did: up to 400 boxes with p_id, past that it says both.
	void opacity_below(BoxId p_id, int p_depth, OpacityState &s) {
		if (pc) {
			PaintCache::subtree_scans++; // (a view with no paint cache keeps nothing and is not what is counted)
		}
		LocalVector<BoxId> todo;
		for (BoxId c = box(p_id).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			todo.push_back(c);
		}
		while (!todo.is_empty() && !(s.res.overlap && s.res.nesting)) {
			const BoxId id = todo[todo.size() - 1];
			todo.remove_at(todo.size() - 1);
			if (++s.visited > 399) {
				s.res.overlap = s.res.nesting = true;
				break;
			}
			if (pc) {
				PaintCache::scan_box_visits++;
			}
			if (opacity_visit(id, p_id, p_depth, true, s)) {
				const Box &bx = box(id);
				for (BoxId c = bx.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
					todo.push_back(c);
				}
			}
		}
	}

	OpacityScan scan_opacity(BoxId p_id, int p_depth = 0, bool p_own_clip_nests = true) {
		// What the boxes below p_id say does not change with p_id's own style (or with the depth it is asked at, which only a nested question has), so
		// it is kept with the chunk of p_id while nothing below changes (task 712, DL-11); the box's own part is worked out each time.
		SubtreeScan *kept = p_depth == 0 ? scan_kept(p_id) : nullptr;
		const bool hit = kept && (kept->have & SubtreeScan::HAVE_OPACITY);
		OpacityState walked;
		OpacityScan below_res;
		const LocalVector<ScanUnit> *below_units = nullptr;
		if (hit) {
			PaintCache::scan_hits++;
			below_res.overlap = kept->op_overlap;
			below_res.nesting = kept->op_nesting;
			below_units = &kept->units;
		}
		if (!hit || PaintCache::test_check_scans) {
			opacity_below(p_id, p_depth, walked);
			if (hit) {
				bool same = walked.res.overlap == kept->op_overlap && walked.res.nesting == kept->op_nesting;
				if (same && !walked.res.overlap) {
					same = walked.units.size() == kept->units.size();
					for (uint32_t i = 0; same && i < walked.units.size(); i++) {
						same = walked.units[i].rect == kept->units[i].rect && walked.units[i].owner == kept->units[i].owner;
					}
				}
				if (!same) {
					PaintCache::scan_mismatches++;
				}
			} else {
				below_res = walked.res;
				below_units = &walked.units;
				if (kept && walked.cacheable) {
					kept->op_overlap = walked.res.overlap;
					kept->op_nesting = walked.res.nesting;
					// Not `cond ? LocalVector() : walked.units`: Emscripten's clang finds no common type (the copy constructor is explicit).
					if (walked.res.overlap) {
						kept->units.clear();
					} else {
						kept->units = walked.units;
					}
					kept->have |= SubtreeScan::HAVE_OPACITY;
				}
			}
		}
		OpacityState own;
		own.res = below_res;
		own.below = below_units;
		if (!(own.res.overlap && own.res.nesting)) {
			opacity_visit(p_id, p_id, p_depth, p_own_clip_nests, own);
		}
		return own.res;
	}

	// Whether a filter list is a chain of steps: it has a shader (url(), shader()) and a CSS function together, or two drop-shadows
	// with a blur (one filter step is exact with one blurred shadow: a second blurred shadow is cast by the picture with the
	// first one in it, which only a picture of that can give, so it is a step of its own).
	static bool filter_is_mixed(const ComputedStyle &p_style) {
		bool shader = false;
		bool css = false;
		int blurred_shadows = 0;
		for (const FilterFunction &f : p_style.effects().filter) {
			if (f.kind == FilterFunction::URL || f.kind == FilterFunction::SHADER) {
				shader = true;
			} else {
				css = true;
				blurred_shadows += (f.kind == FilterFunction::DROP_SHADOW && f.amount > 0.0f) ? 1 : 0;
			}
		}
		return (shader && css) || blurred_shadows >= 2;
	}

	// The steps of a filter list that mixes shaders and CSS functions: a run of CSS functions is one filter step, a shader one material
	// step. Each step covers what its input does, grown by the blur or shadows of the step (a shader covers the element's box and the
	// material's margin, as it does alone). Empty when no step loads.
	Vector<ViewportStage> build_filter_chain(BoxId p_id, const Box &p_box, const ComputedStyle &p_style, const Transform2D &p_xf) {
		Vector<ViewportStage> stages;
		Rect2 rect = ink_rect(p_id);
		const int n = p_style.effects().filter.size();
		int i = 0;
		while (i < n) {
			const FilterFunction &f = p_style.effects().filter[i];
			ViewportStage stage;
			if (f.kind == FilterFunction::URL || f.kind == FilterFunction::SHADER) {
				const int m = add_material(p_box, p_style, p_xf, true, &f);
				i++;
				if (m < 0) {
					continue; // does not load: left out (said once)
				}
				stage.material = m;
				stage.hash = cur_materials()[m].params_hash;
				stage.rect = p_box.border_rect.grow(MAX(p_style.game().godot_material_margin, 0.0f));
			} else {
				Vector<FilterFunction> run;
				bool blurred_shadow = false; // a step holds at most one drop-shadow with a blur
				while (i < n && p_style.effects().filter[i].kind != FilterFunction::URL && p_style.effects().filter[i].kind != FilterFunction::SHADER) {
					const FilterFunction &g = p_style.effects().filter[i];
					if (g.kind == FilterFunction::DROP_SHADOW && g.amount > 0.0f) {
						if (blurred_shadow) {
							break;
						}
						blurred_shadow = true;
					}
					run.push_back(g);
					i++;
				}
				FilterSpec spec;
				float margin[4] = {};
				if (!html_ui_compile_filters(run, spec, margin)) {
					continue;
				}
				const Vector2 from(Math::floor(rect.position.x - margin[0]) - 1.0f, Math::floor(rect.position.y - margin[1]) - 1.0f);
				const Vector2 to(Math::ceil(rect.position.x + rect.size.x + margin[2]) + 1.0f, Math::ceil(rect.position.y + rect.size.y + margin[3]) + 1.0f);
				spec.rect = Rect2(from, to - from);
				spec.hash = html_ui_hash_filter_spec(spec);
				cur_filters().push_back(spec);
				stage.filter = cur_filters().size() - 1;
				stage.hash = spec.hash;
				stage.rect = spec.rect;
			}
			rect = stage.rect;
			stages.push_back(stage);
		}
		return stages;
	}

	// `filter`: the FilterSpec of the element's layer, or -1 when the list changes nothing. The layer's own draw covers the element's
	// ink area plus whatever the blur and shadows reach, on whole pixels.
	int add_filter(BoxId p_id, const ComputedStyle &p_style, const RoundedRect *p_clip = nullptr) {
		FilterSpec spec;
		float margin[4] = {};
		if (!html_ui_compile_filters(p_style.effects().filter, spec, margin)) {
			return -1;
		}
		const Rect2 ink = ink_rect(p_id);
		const Vector2 from(Math::floor(ink.position.x - margin[0]) - 1.0f, Math::floor(ink.position.y - margin[1]) - 1.0f);
		const Vector2 to(Math::ceil(ink.position.x + ink.size.x + margin[2]) + 1.0f, Math::ceil(ink.position.y + ink.size.y + margin[3]) + 1.0f);
		spec.rect = Rect2(from, to - from);
		if (p_clip && p_clip->is_rounded()) {
			// The element's own rounded overflow clip: the engine's groups do not nest, so the clip inside this layer is a rectangle
			// and the filter shader rounds it (see clip_cov() there).
			spec.clip_rect[0] = p_clip->rect.position.x - from.x;
			spec.clip_rect[1] = p_clip->rect.position.y - from.y;
			spec.clip_rect[2] = p_clip->rect.size.x;
			spec.clip_rect[3] = p_clip->rect.size.y;
			for (int i = 0; i < 4; i++) {
				spec.clip_radii[i] = p_clip->radii[i].x;
			}
		}
		spec.hash = html_ui_hash_filter_spec(spec);
		cur_filters().push_back(spec);
		return cur_filters().size() - 1;
	}

	// mask-image and the other mask-* lists: the MaskSpec of the element's layer, or -1 when nothing masks it. The layers are placed
	// as background layers are (CSS Masking 1 section 6.1 uses the same tiling model), against the geometry boxes mask-origin and
	// mask-clip name; the layer's own draw covers what the layers can let through, inside the element's ink area.
	// The raster of an SVG <clipPath> or <mask> of the document (url(#id)) over p_box: its alpha is the clip or the mask. Invalid when the
	// document has no such element (or the page has no styles to write it out with).
	// An element of another SVG file (`file.svg#id`): the file read through the gate like any SVG image, its content under a root of our own.
	ResolvedImage svg_external_reference_image(const String &p_ref, bool p_mask, const Rect2 &p_box) {
		const int hash = p_ref.rfind("#");
		if (hash <= 0 || hash == p_ref.length() - 1 || p_box.size.x <= 0.0f || p_box.size.y <= 0.0f) {
			return ResolvedImage();
		}
		const SvgFile *file = svg_load_file(p_ref.substr(0, hash), ctx.base_path, ctx.gate);
		if (!file) {
			return ResolvedImage();
		}
		const String text = svg_external_reference(file->source, p_ref.substr(hash + 1), p_mask, p_box.size);
		if (text.is_empty()) {
			return ResolvedImage();
		}
		return html_ui_resolve_image(raster_svg(text, p_box.size, Vector2(0, 0)));
	}

	ResolvedImage svg_reference_image(const String &p_ref, bool p_mask, const Rect2 &p_box) {
		if (!p_ref.begins_with("#")) {
			return svg_external_reference_image(p_ref, p_mask, p_box);
		}
		if (!ctx.styles || !dom || !p_ref.begins_with("#") || p_box.size.x <= 0.0f || p_box.size.y <= 0.0f) {
			return ResolvedImage();
		}
		const String text = svg_serialize_reference(*dom, *ctx.styles, p_ref.substr(1), p_mask, p_box.size);
		if (text.is_empty()) {
			return ResolvedImage();
		}
		return html_ui_resolve_image(raster_svg(text, p_box.size, Vector2(0, 0)));
	}

	// A mask box image (mask-border, -webkit-mask-box-image, the mask of -webkit-box-reflect) as a mask layer over the border image area:
	// a gradient that is not sliced is the layer itself; an image (or a sliced gradient, rasterised first) is cut into its nine regions and
	// drawn into a picture of the area (cached), which is the layer's image. False when the source is not usable (an image that does not load).
	bool box_image_mask_layer(const BackgroundLayer &p_source, const BorderImageGeometry &p_geometry, const Box &p_box, MaskLayerSpec &r_layer) {
		float outset[4] = {};
		edge_outsets(p_geometry.outset, p_box.border, outset);
		Rect2 area = p_box.border_rect;
		area.position -= Vector2(outset[3], outset[0]);
		area.size += Vector2(outset[1] + outset[3], outset[0] + outset[2]);
		if (area.size.x <= 0.0f || area.size.y <= 0.0f) {
			return false;
		}
		r_layer.clip.rect = area;
		r_layer.tile = area;
		const bool whole = p_geometry.slice.fill && p_geometry.slice.value[0].px == 0.0f && p_geometry.slice.value[0].percent == 0.0f && p_geometry.slice.value[1].px == 0.0f && p_geometry.slice.value[1].percent == 0.0f && p_geometry.slice.value[2].px == 0.0f && p_geometry.slice.value[2].percent == 0.0f && p_geometry.slice.value[3].px == 0.0f && p_geometry.slice.value[3].percent == 0.0f;
		ResolvedImage img;
		Vector2 isz;
		if (p_source.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			if (whole) {
				r_layer.kind = MaskLayerSpec::GRADIENT;
				r_layer.gradient_index = cur_gradients().size();
				cur_gradients().push_back(p_source.gradient);
				return true;
			}
			// A sliced gradient: the gradient is the picture of the whole border image area, rasterised on the CPU at the page's pixel
			// density (cached by what it was made of) and cut up like an image.
			const float gscale = MAX(0.01f, ctx.raster_scale) * layer_raster_factor();
			const Vector2i gpx(CLAMP((int)Math::ceil(area.size.x * gscale), 1, 4096), CLAMP((int)Math::ceil(area.size.y * gscale), 1, 4096));
			uint64_t gkey = 0x64AD1E57ULL;
			auto gmix = [&](uint64_t v) { gkey = (gkey ^ v) * 0x100000001B3ULL; };
			auto gmixf = [&](float v) {
				uint32_t bits = 0;
				memcpy(&bits, &v, 4);
				gmix(bits);
			};
			const Gradient &gr = p_source.gradient;
			gmix((uint64_t)gr.kind | ((uint64_t)gr.repeating << 8) | ((uint64_t)gr.to_corner << 16) | ((uint64_t)gr.radial_circle << 24) | ((uint64_t)gr.radial_extent << 32));
			gmixf(gr.angle_deg);
			for (int i = 0; i < 2; i++) {
				gmix((uint64_t)gr.radial_size[i].kind);
				gmixf(gr.radial_size[i].px);
				gmixf(gr.radial_size[i].percent);
				gmixf(gr.center[i].px);
				gmixf(gr.center[i].percent);
			}
			for (const ColorStop &cs : gr.stops) {
				gmixf(cs.color.r);
				gmixf(cs.color.g);
				gmixf(cs.color.b);
				gmixf(cs.color.a);
				gmix((uint64_t)cs.position.kind | ((uint64_t)cs.is_hint << 8));
				gmixf(cs.position.px);
				gmixf(cs.position.percent);
			}
			gmix(gpx.x);
			gmix(gpx.y);
			gmixf(area.size.x);
			gmixf(area.size.y);
			HashMap<uint64_t, Ref<ImageTexture>> &gcache = mask_border_cache();
			Ref<ImageTexture> *ghit = gcache.getptr(gkey);
			Ref<ImageTexture> gtex = ghit ? *ghit : Ref<ImageTexture>();
			if (gtex.is_null()) {
				Ref<Image> gimg = html_ui_rasterise_gradient(gr, area.size, gpx);
				if (gimg.is_null()) {
					return false;
				}
				gtex = ImageTexture::create_from_image(gimg);
				if (gcache.size() >= 24) {
					gcache.clear();
				}
				gcache.insert(gkey, gtex);
			}
			cur_textures().push_back(gtex);
			img = html_ui_resolve_image(gtex);
			isz = area.size;
			img.css_size = area.size;
		} else if (p_source.image_kind != BackgroundLayer::IMAGE_URL) {
			return false;
		} else if (svg_is_svg_path(p_source.url)) {
			const SvgFile *file = svg_load_file(p_source.url, ctx.base_path, ctx.gate);
			if (!file) {
				return false;
			}
			isz = svg_natural_size(file->info, area.size);
			img = html_ui_resolve_image(raster_svg(file->source, isz, Vector2(-1, -1)));
		} else {
			img = html_ui_resolve_image(html_ui_load_image(p_source.url, ctx.base_path, ctx.gate));
			isz = img.css_size.x > 0.0f ? img.css_size : img.size / MAX(0.01f, p_source.image_resolution);
		}
		if (!img.is_valid() || isz.x <= 0.0f || isz.y <= 0.0f) {
			return false;
		}
		if (whole) {
			// The image stretched over the box: the plain layer.
			keep_texture(img.texture);
			r_layer.kind = MaskLayerSpec::IMAGE;
			r_layer.texture = img.rid;
			r_layer.image_size = img.size;
			r_layer.image_offset = img.offset;
			r_layer.region = img.region;
			return true;
		}
		const float bw[4] = { p_box.border.top, p_box.border.right, p_box.border.bottom, p_box.border.left };
		LocalVector<BorderImagePiece> pieces;
		border_image_pieces(p_geometry.slice, p_geometry.width, p_geometry.repeat_x, p_geometry.repeat_y, bw, area, isz, pieces);
		const float scale = MAX(0.01f, ctx.raster_scale) * layer_raster_factor();
		const Vector2i px(CLAMP((int)Math::ceil(area.size.x * scale), 1, 4096), CLAMP((int)Math::ceil(area.size.y * scale), 1, 4096));
		uint64_t key = 0xB0DE12ULL;
		auto mix = [&](uint64_t v) { key = (key ^ v) * 0x100000001B3ULL; };
		auto mixf = [&](float v) {
			uint32_t bits = 0;
			memcpy(&bits, &v, 4);
			mix(bits);
		};
		mix(img.rid.get_id());
		mix(px.x);
		mix(px.y);
		for (const float f : { area.size.x, area.size.y, isz.x, isz.y }) {
			mixf(f);
		}
		for (const BorderImagePiece &piece : pieces) {
			for (const float f : { piece.dest.position.x - area.position.x, piece.dest.position.y - area.position.y, piece.dest.size.x, piece.dest.size.y, piece.src.position.x, piece.src.position.y, piece.src.size.x, piece.src.size.y, piece.clip.position.x - area.position.x, piece.clip.position.y - area.position.y, piece.clip.size.x, piece.clip.size.y }) {
				mixf(f);
			}
		}
		HashMap<uint64_t, Ref<ImageTexture>> &cache = mask_border_cache();
		Ref<ImageTexture> *hit = cache.getptr(key);
		Ref<ImageTexture> tex = hit ? *hit : Ref<ImageTexture>();
		if (tex.is_null()) {
			Ref<Image> source = img.texture.is_valid() ? img.texture->get_image() : Ref<Image>();
			if (source.is_null() || source->is_empty()) {
				return false;
			}
			source = source->duplicate();
			if (source->is_compressed()) {
				source->decompress();
			}
			source->convert(Image::FORMAT_RGBA8);
			Ref<Image> dst = Image::create_empty(px.x, px.y, false, Image::FORMAT_RGBA8);
			const Vector2 per_css = Vector2(source->get_width(), source->get_height()) / isz;
			for (const BorderImagePiece &piece : pieces) {
				const Rect2 visible_part = piece.dest.intersection(piece.clip);
				if (visible_part.size.x <= 0.0f || visible_part.size.y <= 0.0f || piece.dest.size.x <= 0.0f || piece.dest.size.y <= 0.0f) {
					continue;
				}
				// The part of the piece's source that the visible part of the tile shows.
				const Vector2 f0 = (visible_part.position - piece.dest.position) / piece.dest.size;
				const Vector2 f1 = (visible_part.position + visible_part.size - piece.dest.position) / piece.dest.size;
				const Vector2 s0 = (piece.src.position + f0 * piece.src.size) * per_css;
				const Vector2 s1 = (piece.src.position + f1 * piece.src.size) * per_css;
				Rect2i from(Vector2i((int)Math::floor(s0.x + 0.001f), (int)Math::floor(s0.y + 0.001f)), Vector2i(0, 0));
				from.size = Vector2i(MAX(1, (int)Math::ceil(s1.x - 0.001f) - from.position.x), MAX(1, (int)Math::ceil(s1.y - 0.001f) - from.position.y));
				from = from.intersection(Rect2i(0, 0, source->get_width(), source->get_height()));
				const Vector2i d0((int)Math::round((visible_part.position.x - area.position.x) * scale), (int)Math::round((visible_part.position.y - area.position.y) * scale));
				const Vector2i d1((int)Math::round((visible_part.position.x + visible_part.size.x - area.position.x) * scale), (int)Math::round((visible_part.position.y + visible_part.size.y - area.position.y) * scale));
				const Vector2i dsize(MAX(1, d1.x - d0.x), MAX(1, d1.y - d0.y));
				if (from.size.x <= 0 || from.size.y <= 0) {
					continue;
				}
				Ref<Image> part = source->get_region(from);
				if (part.is_null() || part->is_empty()) {
					continue;
				}
				part->resize(dsize.x, dsize.y, Image::INTERPOLATE_BILINEAR);
				dst->blit_rect(part, Rect2i(Vector2i(), dsize), d0);
			}
			tex = ImageTexture::create_from_image(dst);
			if (tex.is_null()) {
				return false;
			}
			if (cache.size() >= 24) {
				cache.clear();
			}
			cache.insert(key, tex);
		}
		cur_textures().push_back(tex);
		r_layer.kind = MaskLayerSpec::IMAGE;
		r_layer.texture = tex->get_rid();
		r_layer.image_size = Vector2(px);
		r_layer.region = Rect2(Vector2(), Vector2(px));
		return true;
	}

	// The mask shader reads at most MaskSpec::MAX_TEXTURES pictures (its samplers). A mask with more image layers has their pictures packed
	// into one (a shelf of the layers' regions, each with its edge pixels repeated one pixel out so the filter does not blend in a
	// neighbour), and every image layer reads its place in that. p_reserve slots are left for layers added after this (mask-border, a
	// clip-path reference). Not packed when the pictures do not fit 4096 x 4096 or one cannot be read back.
	void pack_mask_images(MaskSpec &r_spec, const HashMap<uint64_t, Ref<Texture2D>> &p_sources, int p_reserve) {
		// A shader() picture has no pixels to read back until the GPU has drawn it, so it cannot be packed: it keeps a sampler of its own,
		// and the readable images are packed into the one that is left.
		auto packable = [&](const MaskLayerSpec &p_layer) {
			const Ref<Texture2D> *source = p_sources.getptr(p_layer.texture.get_id());
			return source && source->is_valid() && !Object::cast_to<HtmlShaderPicture>(source->ptr());
		};
		HashSet<uint64_t> distinct, loose;
		for (const MaskLayerSpec &l : r_spec.layers) {
			if (l.kind == MaskLayerSpec::IMAGE) {
				distinct.insert(l.texture.get_id());
				if (!packable(l)) {
					loose.insert(l.texture.get_id());
				}
			}
		}
		const int budget = MaskSpec::MAX_TEXTURES - p_reserve;
		if ((int)distinct.size() <= budget) {
			return;
		}
		const int to_pack = (int)distinct.size() - (int)loose.size();
		if ((int)loose.size() + MIN(to_pack, 1) > budget) {
			WARN_PRINT_ONCE("html_ui: a mask has more shader() pictures than the mask shader has samplers for (they cannot be packed into one picture: the GPU draws them); the layers past the limit are not drawn.");
			return;
		}
		auto give_up = [&]() {
			WARN_PRINT_ONCE("html_ui: the pictures of a mask with more image layers than the mask shader has samplers could not be packed into one (too big for 4096 x 4096, or one cannot be read back); the layers past the fourth are not drawn.");
		};
		struct Slot {
			uint64_t rid = 0;
			Rect2 region;
			Vector2i at;
			Ref<Image> image;
		};
		LocalVector<Slot> slots;
		LocalVector<int> slot_of; // per layer
		uint64_t key = 0xA71A5ULL;
		auto mix = [&](uint64_t v) { key = (key ^ v) * 0x100000001B3ULL; };
		auto mixf = [&](float v) {
			uint32_t bits = 0;
			memcpy(&bits, &v, 4);
			mix(bits);
		};
		const int MAXPX = 4096;
		int x = 0, y = 0, row_h = 0, used_w = 0;
		for (const MaskLayerSpec &l : r_spec.layers) {
			int found = -1;
			if (l.kind == MaskLayerSpec::IMAGE && packable(l)) {
				for (uint32_t i = 0; i < slots.size() && found < 0; i++) {
					found = (slots[i].rid == l.texture.get_id() && slots[i].region == l.region) ? (int)i : -1;
				}
				if (found < 0) {
					const Vector2i size(MAX(1, (int)Math::ceil(l.region.size.x)), MAX(1, (int)Math::ceil(l.region.size.y)));
					if (size.x + 2 > MAXPX) {
						return give_up();
					}
					if (x + size.x + 2 > MAXPX) {
						x = 0;
						y += row_h;
						row_h = 0;
					}
					Slot slot;
					slot.rid = l.texture.get_id();
					slot.region = l.region;
					slot.at = Vector2i(x + 1, y + 1);
					x += size.x + 2;
					row_h = MAX(row_h, size.y + 2);
					used_w = MAX(used_w, x);
					if (y + row_h > MAXPX) {
						return give_up();
					}
					found = slots.size();
					slots.push_back(slot);
					mix(slot.rid);
					mixf(l.region.position.x);
					mixf(l.region.position.y);
					mixf(l.region.size.x);
					mixf(l.region.size.y);
				}
			}
			slot_of.push_back(found);
		}
		const Vector2i atlas_size(MAX(1, used_w), MAX(1, y + row_h));
		HashMap<uint64_t, Ref<ImageTexture>> &cache = mask_border_cache();
		Ref<ImageTexture> *hit = cache.getptr(key);
		Ref<ImageTexture> tex = hit ? *hit : Ref<ImageTexture>();
		if (tex.is_null()) {
			Ref<Image> atlas = Image::create_empty(atlas_size.x, atlas_size.y, false, Image::FORMAT_RGBA8);
			for (Slot &slot : slots) {
				const Ref<Texture2D> *source = p_sources.getptr(slot.rid);
				Ref<Image> image = source && source->is_valid() ? (*source)->get_image() : Ref<Image>();
				if (image.is_null() || image->is_empty()) {
					return give_up();
				}
				image = image->duplicate();
				if (image->is_compressed()) {
					image->decompress();
				}
				image->convert(Image::FORMAT_RGBA8);
				Rect2i from(Vector2i(Math::round(slot.region.position.x), Math::round(slot.region.position.y)), Vector2i(MAX(1, (int)Math::ceil(slot.region.size.x)), MAX(1, (int)Math::ceil(slot.region.size.y))));
				if (image->get_size() == from.size) {
					from.position = Vector2i(); // an AtlasTexture reads back as its region alone
				}
				from = from.intersection(Rect2i(Vector2i(), image->get_size()));
				if (from.size.x <= 0 || from.size.y <= 0) {
					return give_up();
				}
				atlas->blit_rect(image, from, slot.at);
				// the edge pixels one pixel out
				atlas->blit_rect(image, Rect2i(from.position.x, from.position.y, from.size.x, 1), slot.at + Vector2i(0, -1));
				atlas->blit_rect(image, Rect2i(from.position.x, from.position.y + from.size.y - 1, from.size.x, 1), slot.at + Vector2i(0, from.size.y));
				atlas->blit_rect(image, Rect2i(from.position.x, from.position.y, 1, from.size.y), slot.at + Vector2i(-1, 0));
				atlas->blit_rect(image, Rect2i(from.position.x + from.size.x - 1, from.position.y, 1, from.size.y), slot.at + Vector2i(from.size.x, 0));
				slot.region.size = Vector2(from.size);
			}
			tex = ImageTexture::create_from_image(atlas);
			if (cache.size() >= 24) {
				cache.clear();
			}
			cache.insert(key, tex);
		}
		cur_textures().push_back(tex);
		for (uint32_t k = 0; k < r_spec.layers.size(); k++) {
			if (slot_of[k] >= 0) {
				MaskLayerSpec &l = r_spec.layers.write[k];
				l.texture = tex->get_rid();
				l.region = Rect2(Vector2(slots[slot_of[k]].at), l.region.size);
			}
		}
	}

	int add_mask(BoxId p_id, const ComputedStyle &p_style, const ResolvedClip *p_clip = nullptr, const String *p_clip_ref = nullptr) {
		const Box &bx = box(p_id);
		MaskSpec spec;
		Rect2 reach;
		bool have_reach = false;
		const int count = MIN((int)p_style.mask().mask_image.size(), MaskSpec::MAX_LAYERS);
		const Rect2 ink = ink_rect(p_id);
		HashMap<uint64_t, Ref<Texture2D>> mask_sources; // the textures of the image layers, by RID, for pack_mask_images()
		bool ignore_mask_image = false; // an external reference to a mask its file does not have
		auto at = [](const auto &p_list, int p_index, const auto &p_default) { return p_list.is_empty() ? p_default : p_list[p_index % p_list.size()]; };
		for (int i = 0; i < count; i++) {
			const BackgroundLayer &src = p_style.mask().mask_image[i];
			MaskLayerSpec ml;
			const MaskPosition position = at(p_style.mask().mask_position, i, MaskPosition());
			const MaskSize size = at(p_style.mask().mask_size, i, MaskSize());
			const MaskRepeat repeat = at(p_style.mask().mask_repeat, i, MaskRepeat());
			const uint8_t origin_kind = at(p_style.mask().mask_origin, i, (uint8_t)0);
			const uint8_t clip_kind = at(p_style.mask().mask_clip, i, (uint8_t)0);
			ml.composite = at(p_style.mask().mask_composite, i, (uint8_t)0);
			ml.luminance = at(p_style.mask().mask_mode, i, (uint8_t)0) == 2;
			const RoundedRect origin_shape = html_ui_geometry_box_shape(bx, p_style, MIN((int)origin_kind, 3));
			if (clip_kind == 4) {
				ml.clip.rect = ink;
			} else {
				ml.clip = html_ui_geometry_box_shape(bx, p_style, clip_kind);
			}
			if (src.image_kind == BackgroundLayer::IMAGE_NONE) {
				ml.kind = MaskLayerSpec::NONE;
				spec.layers.push_back(ml);
				continue;
			}
			if (src.image_kind == BackgroundLayer::IMAGE_URL && (src.url.begins_with("#") || (src.url.contains("#") && svg_is_svg_path(src.url.get_slice("#", 0))))) {
				// mask-image: url(#id) of an SVG <mask>, or of one in another file (file.svg#id): its raster over the origin box is the mask
				// (mask-type is already in it).
				const ResolvedImage ref = svg_reference_image(src.url, true, origin_shape.rect);
				if (!ref.is_valid() && !src.url.begins_with("#") && svg_load_file(src.url.substr(0, src.url.rfind("#")), ctx.base_path, ctx.gate)) {
					// A file that reads but has no such mask: Chrome leaves the whole mask-image out (a file that does not read masks
					// everything out, as an image that does not load).
					ignore_mask_image = true;
				}
				if (!ref.is_valid()) {
					ml.kind = MaskLayerSpec::NONE; // no such mask: transparent black, as an image that does not load
					spec.layers.push_back(ml);
					continue;
				}
				ml.kind = MaskLayerSpec::IMAGE;
				ml.texture = ref.rid;
				keep_texture(ref.texture);
				mask_sources[ref.rid.get_id()] = ref.texture;
				ml.image_size = ref.size;
				ml.image_offset = ref.offset;
				ml.region = ref.region;
				ml.tile = origin_shape.rect;
				spec.layers.push_back(ml);
				reach = have_reach ? reach.merge(ml.clip.rect) : ml.clip.rect;
				have_reach = true;
				continue;
			}
			const Rect2 origin = origin_shape.rect;
			Vector2 image_size;
			ResolvedImage img;
			if (src.image_kind == BackgroundLayer::IMAGE_URL) {
				img = html_ui_resolve_image(html_ui_load_image(src.url, ctx.base_path, ctx.gate));
				if (!img.is_valid()) {
					ml.kind = MaskLayerSpec::NONE; // an image that is missing or not allowed masks nothing in, as `none`
					spec.layers.push_back(ml);
					continue;
				}
				image_size = img.size;
			}
			if (origin.size.x <= 0.0f || origin.size.y <= 0.0f) {
				ml.kind = MaskLayerSpec::NONE;
				spec.layers.push_back(ml);
				continue;
			}
			Vector2 tile;
			const bool has_ratio = src.image_kind == BackgroundLayer::IMAGE_URL;
			if (size.keyword != 0 && has_ratio) {
				const float sx = origin.size.x / image_size.x, sy = origin.size.y / image_size.y;
				tile = image_size * (size.keyword == 1 ? MAX(sx, sy) : MIN(sx, sy));
			} else if (size.keyword != 0) {
				tile = origin.size;
			} else {
				const bool aw = size.v[0].kind == Length::AUTO, ah = size.v[1].kind == Length::AUTO;
				if (!aw) {
					tile.x = size.v[0].resolve(origin.size.x);
				}
				if (!ah) {
					tile.y = size.v[1].resolve(origin.size.y);
				}
				if (aw && ah) {
					tile = has_ratio ? image_size : origin.size;
				} else if (aw) {
					tile.x = has_ratio ? tile.y * image_size.x / image_size.y : origin.size.x;
				} else if (ah) {
					tile.y = has_ratio ? tile.x * image_size.y / image_size.x : origin.size.y;
				}
			}
			if (tile.x <= 0.0f || tile.y <= 0.0f) {
				ml.kind = MaskLayerSpec::NONE;
				spec.layers.push_back(ml);
				continue;
			}
			if (repeat.x == 3) {
				tile.x = origin.size.x / MAX(1.0f, Math::round(origin.size.x / tile.x));
			}
			if (repeat.y == 3) {
				tile.y = origin.size.y / MAX(1.0f, Math::round(origin.size.y / tile.y));
			}
			const Vector2 pos = origin.position + Vector2(resolve_pos(position.v[0], origin.size.x - tile.x), resolve_pos(position.v[1], origin.size.y - tile.y));
			ml.tile = Rect2(pos, tile);
			ml.repeat_flags = (repeat.x != 1 ? 1 : 0) | (repeat.y != 1 ? 2 : 0);
			// space: a whole number of tiles from the start of the origin box, the rest shared as gaps; with fewer than two it is no-repeat.
			for (int axis = 0; axis < 2; axis++) {
				if ((axis == 0 ? repeat.x : repeat.y) != 2) {
					continue;
				}
				const int n = (int)Math::floor(origin.size[axis] / tile[axis] + 0.0001f);
				if (n < 2) {
					ml.repeat_flags &= ~(1 << axis);
				} else {
					ml.period[axis] = tile[axis] + (origin.size[axis] - n * tile[axis]) / (float)(n - 1);
					ml.tile.position[axis] = origin.position[axis];
				}
			}
			if (src.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
				ml.kind = MaskLayerSpec::GRADIENT;
				ml.gradient_index = cur_gradients().size();
				cur_gradients().push_back(src.gradient);
			} else {
				if (src.image_kind == BackgroundLayer::IMAGE_SHADER) {
					// A shader() layer is drawn into a picture the size of its tile, which the mask samples like an image.
					img = html_ui_resolve_image(shader_picture(src, &p_style, tile, ml.tile));
					if (!img.is_valid()) {
						ml.kind = MaskLayerSpec::NONE;
						spec.layers.push_back(ml);
						continue;
					}
				}
				ml.kind = MaskLayerSpec::IMAGE;
				ml.texture = img.rid;
				keep_texture(img.texture);
				mask_sources[img.rid.get_id()] = img.texture;
				ml.image_size = img.size;
				ml.image_offset = img.offset;
				ml.region = img.region;
			}
			spec.layers.push_back(ml);
			reach = have_reach ? reach.merge(ml.clip.rect) : ml.clip.rect;
			have_reach = true;
		}
		if (ignore_mask_image && !p_clip && !p_clip_ref && p_style.mask().mask_border_source.image_kind == BackgroundLayer::IMAGE_NONE) {
			return -1;
		}
		pack_mask_images(spec, mask_sources, (p_style.mask().mask_border_source.image_kind != BackgroundLayer::IMAGE_NONE ? 1 : 0) + (p_clip_ref ? 1 : 0));
		// A layer that is not `none` but has nothing to show (an image that does not load, a size of 0) is transparent black: it masks
		// everything out. Only `none` throughout is no mask.
		bool any_source = false;
		for (int i = 0; i < count; i++) {
			any_source = any_source || p_style.mask().mask_image[i].image_kind != BackgroundLayer::IMAGE_NONE;
		}
		// mask-border: a layer over the border image area, added to the others (the top of the stack, composite add).
		if (p_style.mask().mask_border_source.image_kind != BackgroundLayer::IMAGE_NONE) {
			MaskLayerSpec bl;
			bl.composite = 0;
			bl.luminance = p_style.mask().mask_border_mode == 1;
			if (box_image_mask_layer(p_style.mask().mask_border_source, p_style.mask().mask_border, bx, bl)) {
				spec.layers.insert(0, bl);
				reach = have_reach ? reach.merge(bl.clip.rect) : bl.clip.rect;
				have_reach = true;
				any_source = true;
			}
		}
		ResolvedImage clip_ref;
		if (p_clip_ref) {
			clip_ref = svg_reference_image(*p_clip_ref, false, bx.border_rect);
			any_source = any_source || clip_ref.is_valid();
		}
		if (!any_source) {
			return -1;
		}
		if (clip_ref.is_valid()) {
			// clip-path: url(#id) of an SVG <clipPath>: its raster over the border box, a layer that intersects the ones below.
			MaskLayerSpec cl;
			cl.kind = MaskLayerSpec::IMAGE;
			cl.composite = 2;
			keep_texture(clip_ref.texture);
			cl.texture = clip_ref.rid;
			cl.image_size = clip_ref.size;
			cl.image_offset = clip_ref.offset;
			cl.region = clip_ref.region;
			cl.tile = bx.border_rect;
			cl.clip.rect = bx.border_rect;
			reach = have_reach ? reach.intersection(cl.clip.rect) : cl.clip.rect;
			have_reach = true;
			spec.layers.insert(0, cl);
		}
		if (p_clip && (p_clip->kind == ResolvedClip::ROUNDED || p_clip->kind == ResolvedClip::POLYGON)) {
			// The element's clip-path, as the top layer that intersects the mask (a canvas group cannot sit inside this one).
			MaskLayerSpec cl;
			cl.composite = 2;
			if (p_clip->kind == ResolvedClip::ROUNDED) {
				cl.kind = MaskLayerSpec::ROUNDED;
				cl.clip = p_clip->shape;
			} else {
				cl.kind = MaskLayerSpec::POLYGON;
				PolygonSpec poly;
				for (const Vector2 &v : p_clip->points) {
					poly.points.push_back(v);
				}
				poly.evenodd = p_clip->evenodd;
				poly.bounds = p_clip->bounds;
				cl.polygon_index = cur_polygons().size();
				cur_polygons().push_back(poly);
			}
			cl.clip.rect = have_reach ? p_clip->bounds.intersection(reach) : p_clip->bounds;
			reach = cl.clip.rect;
			have_reach = true;
			if (p_clip->kind == ResolvedClip::ROUNDED) {
				cl.clip = p_clip->shape;
			}
			spec.layers.insert(0, cl);
		}
		Rect2 area = have_reach ? reach.intersection(ink.grow(2.0f)) : Rect2();
		if (area.size.x <= 0.0f || area.size.y <= 0.0f) {
			area = Rect2(ink.position - Vector2(4, 4), Vector2(1, 1)); // nothing is let through: a rectangle that covers nothing of the element
		}
		const Vector2 from(Math::floor(area.position.x), Math::floor(area.position.y));
		const Vector2 to(Math::ceil(area.position.x + area.size.x), Math::ceil(area.position.y + area.size.y));
		spec.rect = Rect2(from, to - from);
		uint64_t h = 0xCBF29CE484222325ULL;
		auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ULL; };
		auto mixf = [&](float v) {
			uint32_t bits = 0;
			memcpy(&bits, &v, 4);
			mix(bits);
		};
		mixf(spec.rect.position.x);
		mixf(spec.rect.position.y);
		mixf(spec.rect.size.x);
		mixf(spec.rect.size.y);
		for (const MaskLayerSpec &l : spec.layers) {
			mix(l.kind);
			mix(l.composite);
			mix(l.luminance ? 1 : 0);
			mix(l.texture.get_id());
			mix(l.repeat_flags);
			mixf(l.period.x);
			mixf(l.period.y);
			for (const float f : { l.tile.position.x, l.tile.position.y, l.tile.size.x, l.tile.size.y, l.clip.rect.position.x, l.clip.rect.position.y, l.clip.rect.size.x, l.clip.rect.size.y, l.image_size.x, l.image_size.y, l.image_offset.x, l.image_offset.y, l.region.position.x, l.region.position.y, l.region.size.x, l.region.size.y }) {
				mixf(f);
			}
			for (int i = 0; i < 4; i++) {
				mixf(l.clip.radii[i].x);
				mixf(l.clip.radii[i].y);
			}
			if (l.polygon_index >= 0) {
				const PolygonSpec &poly = cur_polygons()[l.polygon_index];
				mix(poly.evenodd ? 1 : 0);
				for (const Vector2 &v : poly.points) {
					mixf(v.x);
					mixf(v.y);
				}
			}
			if (l.gradient_index >= 0) {
				const Gradient &g = cur_gradients()[l.gradient_index];
				mix(g.kind);
				mix(g.repeating ? 1 : 0);
				mixf(g.angle_deg);
				mix(g.to_corner);
				mix(g.radial_circle ? 1 : 0);
				mix(g.radial_extent);
				for (int i = 0; i < 2; i++) {
					mixf(g.center[i].px);
					mixf(g.center[i].percent);
					mixf(g.radial_size[i].px);
					mixf(g.radial_size[i].percent);
				}
				for (const ColorStop &cs : g.stops) {
					mixf(cs.color.r);
					mixf(cs.color.g);
					mixf(cs.color.b);
					mixf(cs.color.a);
					mixf(cs.position.px);
					mixf(cs.position.percent);
					mix(cs.is_hint ? 1 : 0);
				}
			}
		}
		spec.hash = h;
		cur_masks().push_back(spec);
		return cur_masks().size() - 1;
	}

	// -webkit-box-reflect: the MaskSpec of a reflection's fade (the box-reflect's mask image over the border box), or -1.
	int add_reflect_mask(const Box &p_box, const BackgroundLayer &p_image, const BorderImageGeometry &p_geometry) {
		MaskLayerSpec ml;
		if (!box_image_mask_layer(p_image, p_geometry, p_box, ml)) {
			return -1;
		}
		MaskSpec spec;
		spec.layers.push_back(ml);
		const Rect2 r = ml.tile;
		spec.rect = Rect2(Vector2(Math::floor(r.position.x), Math::floor(r.position.y)), Vector2(Math::ceil(r.size.x) + 1.0f, Math::ceil(r.size.y) + 1.0f));
		uint64_t h = 0xBEF1EC7ULL;
		auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3ULL; };
		auto mixf = [&](float v) {
			uint32_t bits = 0;
			memcpy(&bits, &v, 4);
			mix(bits);
		};
		mix(ml.kind);
		mix(ml.texture.get_id());
		for (const float f : { r.position.x, r.position.y, r.size.x, r.size.y, ml.image_size.x, ml.image_size.y }) {
			mixf(f);
		}
		if (ml.gradient_index >= 0) {
			const Gradient &g = cur_gradients()[ml.gradient_index];
			mix(g.kind);
			mixf(g.angle_deg);
			mix(g.to_corner);
			for (const ColorStop &cs : g.stops) {
				mixf(cs.color.r);
				mixf(cs.color.g);
				mixf(cs.color.b);
				mixf(cs.color.a);
				mixf(cs.position.px);
				mixf(cs.position.percent);
			}
		}
		spec.hash = h;
		cur_masks().push_back(spec);
		return cur_masks().size() - 1;
	}

	// -webkit-box-reflect: the element painted a second time, mirrored beside itself (below, above, left or right, p_offset px away) and
	// faded by the reflection's mask. The mask is laid over the element as it is, then both are mirrored.
	void paint_reflection(BoxId p_id, const Box &p_box, const ComputedStyle &p_style) {
		const BoxReflect &reflect = p_style.mask().box_reflect;
		const Rect2 r = p_box.border_rect;
		const float d = reflect.offset.resolve(reflect.direction == BoxReflect::LEFT || reflect.direction == BoxReflect::RIGHT ? r.size.x : r.size.y);
		Transform2D flip;
		switch (reflect.direction) {
			case BoxReflect::BELOW:
				flip = Transform2D(Vector2(1, 0), Vector2(0, -1), Vector2(0, 2.0f * (r.position.y + r.size.y) + d));
				break;
			case BoxReflect::ABOVE:
				flip = Transform2D(Vector2(1, 0), Vector2(0, -1), Vector2(0, 2.0f * r.position.y - d));
				break;
			case BoxReflect::LEFT:
				flip = Transform2D(Vector2(-1, 0), Vector2(0, 1), Vector2(2.0f * r.position.x - d, 0));
				break;
			default:
				flip = Transform2D(Vector2(-1, 0), Vector2(0, 1), Vector2(2.0f * (r.position.x + r.size.x) + d, 0));
				break;
		}
		int mask_index = -1;
		if (reflect.mask.image_kind != BackgroundLayer::IMAGE_NONE) {
			mask_index = add_reflect_mask(p_box, reflect.mask, reflect.mask_geometry);
			if (mask_index < 0) {
				return;
			}
		}
		reflect_depth++;
		// A faded reflection is a canvas group, which cannot sit inside another: inside one it is drawn into a viewport of its own.
		int viewport = -1;
		if (mask_index >= 0 && real_depth > 0) {
			viewport = add_rect_viewport(flip.xform(ink_rect(p_id)).grow(2.0f), BLEND_NORMAL);
			if (viewport >= 0) {
				push_layer(p_id, 1.0f, Transform2D(), -1, cur_viewports()[viewport].rect, -1, viewport);
			} else {
				reflect_depth--;
				return;
			}
		}
		push_layer(p_id, 1.0f, flip);
		if (mask_index >= 0) {
			push_layer(p_id, 1.0f, Transform2D(), -1, Rect2(), -1, -1, mask_index);
		}
		paint_atomic(p_id);
		if (mask_index >= 0) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		emit_simple(PAINT_POP_LAYER, p_id);
		if (viewport >= 0) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		reflect_depth--;
	}

	// mix-blend-mode, isolation: isolate and a stacking context with something that blends below it: the element is drawn into a viewport
	// of its own and composited by the blend shader. Returns the ViewportSpec's index, or -1 for an element with nothing to draw.
	// A viewport layer over a rectangle of the page (an element's background), blended as p_blend, at the opacity the plain layers
	// around it pass down. -1 when the rectangle is empty.
	int add_rect_viewport(const Rect2 &p_rect, uint8_t p_blend) {
		const Vector2 from(Math::floor(p_rect.position.x), Math::floor(p_rect.position.y));
		const Vector2 to(Math::ceil(p_rect.position.x + p_rect.size.x), Math::ceil(p_rect.position.y + p_rect.size.y));
		if (to.x - from.x < 1.0f || to.y - from.y < 1.0f) {
			return -1;
		}
		ViewportSpec vs;
		vs.rect = Rect2(from, Vector2(MIN(to.x - from.x, 8192.0f), MIN(to.y - from.y, 8192.0f)));
		vs.opacity = read_alpha();
		vs.inherited = read_alpha();
		vs.blend = p_blend;
		vs.hash = html_ui_hash_viewport_spec(vs);
		cur_viewports().push_back(vs);
		return cur_viewports().size() - 1;
	}

	// Grows a viewport layer's rectangle to cover p_rect too (whole pixels).
	void merge_viewport_rect(int p_viewport, const Rect2 &p_rect) {
		ViewportSpec &vs = cur_viewports().write[p_viewport];
		const Rect2 r = vs.rect.merge(p_rect);
		const Vector2 from(Math::floor(r.position.x), Math::floor(r.position.y));
		const Vector2 to(Math::ceil(r.position.x + r.size.x), Math::ceil(r.position.y + r.size.y));
		vs.rect = Rect2(from, Vector2(MIN(to.x - from.x, 8192.0f), MIN(to.y - from.y, 8192.0f)));
		vs.hash = html_ui_hash_viewport_spec(vs);
	}

	int add_viewport_layer(BoxId p_id, const ComputedStyle &p_style, uint8_t p_blend, int p_filter, const Transform2D &p_transform, const Matrix4 *p_projection = nullptr, const TransformPlane *p_piece = nullptr) {
		Rect2 r = ink_rect(p_id);
		if (p_filter >= 0) {
			r = r.merge(cur_filters()[p_filter].rect);
		}
		const Vector2 from(Math::floor(r.position.x), Math::floor(r.position.y));
		const Vector2 to(Math::ceil(r.position.x + r.size.x), Math::ceil(r.position.y + r.size.y));
		if (to.x - from.x < 1.0f || to.y - from.y < 1.0f) {
			return -1;
		}
		ViewportSpec vs;
		vs.rect = Rect2(from, Vector2(MIN(to.x - from.x, 8192.0f), MIN(to.y - from.y, 8192.0f)));
		vs.transform = p_transform;
		vs.opacity = CLAMP(p_style.opacity, 0.0f, 1.0f) * read_alpha(); // the shader ignores what the page's items inherit
		vs.inherited = read_alpha();
		vs.blend = p_blend;
		if (p_projection) {
			// A projected layer is drawn like any item: what its ancestors' opacity does comes through the item, so only its own is here.
			vs.projected = true;
			vs.opacity = CLAMP(p_style.opacity, 0.0f, 1.0f);
			// mix-blend-mode: the plane's picture is blended with what is behind it as it is put on the screen (the projection shader reads
			// a copy of the target), which a canvas group has not got.
			vs.blend = real_depth == 0 && p_blend != BLEND_NORMAL && p_id != root_box ? p_blend : 0;
			vs.transform = Transform2D();
			p_projection->to_floats(vs.matrix);
			// A plane cut into several pieces draws its content once, into a picture of the whole plane (the pieces differ only in their
			// polygon): the first piece to be painted has the content, the others draw its picture (paint_shared_piece()).
			const bool shares = share_box == p_id && p_filter < 0 && reflect_depth == 0 && p_piece && p_piece->is_piece();
			if (p_piece && p_piece->is_piece()) {
				cut_plane_piece(vs, *p_piece, !shares);
				if (vs.piece.is_empty()) {
					return -1;
				}
			}
			if (shares) {
				vs.share_id = (uint64_t)p_id + 1;
				share_owner_index = cur_viewports().size();
			}
			vs.resolution = projection_resolution(*p_projection, vs.rect);
		}
		vs.hash = html_ui_hash_viewport_spec(vs);
		cur_viewports().push_back(vs);
		return cur_viewports().size() - 1;
	}

	// The box whose first piece is being painted, and where its picture's spec ended up (-1: it could not share).
	BoxId share_box = INVALID_BOX;
	int share_owner_index = -1;

	// A further piece of a plane whose first piece has the content: a layer of the same picture, cut to this piece's polygon.
	void paint_shared_piece(const TransformPlane &p_piece, int p_owner) {
		ViewportSpec vs = cur_viewports()[p_owner];
		vs.share_user = true;
		vs.piece.clear();
		cut_plane_piece(vs, p_piece, false);
		if (vs.piece.is_empty()) {
			return;
		}
		vs.hash = html_ui_hash_viewport_spec(vs);
		cur_viewports().push_back(vs);
		push_layer(p_piece.box, 1.0f, Transform2D(), -1, vs.rect, -1, cur_viewports().size() - 1);
		emit_simple(PAINT_POP_LAYER, p_piece.box);
	}

	// A plane another crosses (task 236): the rect of the picture is cut to the piece's polygon, and the picture only as large as that.
	static void cut_plane_piece(ViewportSpec &r_spec, const TransformPlane &p_piece, bool p_shrink = true) {
		struct V {
			Vector2 p;
			float edge;
		};
		LocalVector<V> poly;
		const Rect2 &r = r_spec.rect;
		poly.push_back({ r.position, 1.0f });
		poly.push_back({ r.position + Vector2(r.size.x, 0), 1.0f });
		poly.push_back({ r.position + r.size, 1.0f });
		poly.push_back({ r.position + Vector2(0, r.size.y), 1.0f });
		for (int c = 0; c < p_piece.cuts.size() && poly.size() >= 3; c++) {
			const PlaneCut &cut = p_piece.cuts[c];
			LocalVector<V> next;
			const uint32_t n = poly.size();
			for (uint32_t i = 0; i < n; i++) {
				const V &p = poly[i];
				const V &q = poly[(i + 1) % n];
				const double fp = cut.a * p.p.x + cut.b * p.p.y + cut.c;
				const double fq = cut.a * q.p.x + cut.b * q.p.y + cut.c;
				if (fp >= 0.0) {
					next.push_back(p);
				}
				if ((fp >= 0.0) != (fq >= 0.0)) {
					const double t = fp / (fp - fq);
					const Vector2 x((real_t)(p.p.x + (q.p.x - p.p.x) * t), (real_t)(p.p.y + (q.p.y - p.p.y) * t));
					next.push_back({ x, fp >= 0.0 ? 0.0f : p.edge });
				}
			}
			poly = next;
		}
		if (poly.size() < 3) {
			return;
		}
		Rect2 box(poly[0].p, Vector2());
		for (const V &v : poly) {
			box.expand_to(v.p);
		}
		// A pixel more than the polygon, so the fade at the picture's edge never lands on a cut; whole pixels, inside the whole plane's rect.
		const Rect2 clipped = box.grow(1.0f).intersection(r);
		const Vector2 from(Math::floor(clipped.position.x), Math::floor(clipped.position.y));
		const Vector2 to(Math::ceil(clipped.position.x + clipped.size.x), Math::ceil(clipped.position.y + clipped.size.y));
		if (to.x - from.x < 1.0f || to.y - from.y < 1.0f || clipped.size.x <= 0.0f || clipped.size.y <= 0.0f) {
			return;
		}
		if (p_shrink) {
			r_spec.rect = Rect2(from, to - from);
		}
		r_spec.piece.clear();
		for (const V &v : poly) {
			r_spec.piece.push_back(Vector3(v.p.x, v.p.y, v.edge));
		}
	}

	// How much finer than the page a projected picture is drawn: the projection can enlarge it (a card turned towards the viewer under
	// a strong perspective), and a picture stretched past its pixels is blurred. Rounded up to quarters (a viewport resized every
	// frame of an animation would be a texture allocated every frame) and held to 2. Never under 1: a plane seen smaller is drawn from
	// the page's own raster, which the shader samples with one bilinear tap as Chrome does, so a card turned away keeps its text sharp
	// (a raster at the projected scale was measured against Chrome and is further from it, task 236).
	static float projection_resolution(const Matrix4 &p_matrix, const Rect2 &p_rect) {
		const Vector2 c = p_rect.get_center();
		Vector2 o, ex, ey;
		if (!p_matrix.project_plane_point(c, o) || !p_matrix.project_plane_point(c + Vector2(1, 0), ex) || !p_matrix.project_plane_point(c + Vector2(0, 1), ey)) {
			return 1.0f;
		}
		const float scale = MAX((ex - o).length(), (ey - o).length());
		return CLAMP(Math::ceil(scale * 4.0f) / 4.0f, 1.0f, 2.0f);
	}

	// `backdrop-filter`: the PAINT_BACKDROP_FILTER op's FilterSpec, covering the border box (with its radii), or -1.
	int add_backdrop_filter(const Box &p_box, const ComputedStyle &p_style, const RoundedRect &p_shape) {
		FilterSpec spec;
		float margin[4] = {};
		if (!html_ui_compile_filters(p_style.effects().backdrop_filter, spec, margin)) {
			return -1;
		}
		spec.shadow_count = 0; // a drop shadow of the backdrop would be cast outside the panel, which is not drawn
		spec.backdrop = true;
		spec.rect = p_shape.rect;
		for (int i = 0; i < 4; i++) {
			spec.radii[i] = p_shape.radii[i].x;
		}
		spec.strength = CLAMP(p_style.opacity, 0.0f, 1.0f);
		spec.hash = html_ui_hash_filter_spec(spec);
		cur_filters().push_back(spec);
		return cur_filters().size() - 1;
	}

	// Whether the logical parent gives its children a perspective (the element's matrix then is not the identity whatever it has itself).
	bool parent_has_perspective(BoxId p_id) const {
		const BoxId lp = transform_logical_parent(tree, p_id);
		return lp != INVALID_BOX && box(lp).style && box(lp).style->transform3d().perspective > 0.0f;
	}

	// The members of a 3D rendering context (CSS Transforms 2) painted back to front, each as a plane of its own with the matrix of
	// everything above it. A plane that is still flat (an affine matrix on the plane z = 0) is a plain 2D layer; the others are
	// projected layers.
	void paint_context(BoxId p_root) {
		LocalVector<TransformPlane> planes;
		transform_collect_planes(tree, p_root, planes, true);
		HashMap<BoxId, int> count;
		for (const TransformPlane &pl : planes) {
			if (pl.in_front) {
				count[pl.box]++;
			}
		}
		HashMap<BoxId, int> owner; // the ViewportSpec of the first piece of a box that was cut, or -1 when the box cannot share
		for (const TransformPlane &pl : planes) {
			if (!pl.in_front) {
				continue;
			}
			if (count[pl.box] < 2 || !pl.is_piece()) {
				paint_atomic(pl.box, &pl.matrix, &pl);
				continue;
			}
			HashMap<BoxId, int>::Iterator it = owner.find(pl.box);
			if (it && it->value >= 0) {
				paint_shared_piece(pl, it->value);
				continue;
			}
			// The first piece (or one painted after it could not share): painted whole; the first is asked to keep its picture.
			share_box = it ? INVALID_BOX : pl.box;
			share_owner_index = -1;
			paint_atomic(pl.box, &pl.matrix, &pl);
			if (!it) {
				owner[pl.box] = share_owner_index;
			}
			share_box = INVALID_BOX;
		}
	}

	// ---- Retained chunked display list (task 397) ----
	PaintCache *pc = nullptr;
	uint64_t cache_epoch = 0;

	static _FORCE_INLINE_ uint64_t sig_mix(uint64_t p_h, uint64_t p_v) {
		return (p_h ^ p_v) * 0x9E3779B97F4A7C15ULL;
	}
	static _FORCE_INLINE_ uint64_t sig_float(float p_f) {
		uint32_t u = 0;
		memcpy(&u, &p_f, sizeof(u));
		return u;
	}

	static bool outline_op_equal(const PaintOp &p_a, const PaintOp &p_b) {
		if (p_a.type != p_b.type || p_a.box != p_b.box || p_a.shape.rect != p_b.shape.rect || p_a.color != p_b.color || p_a.x().opacity != p_b.x().opacity) {
			return false;
		}
		for (int i = 0; i < 4; i++) {
			if (p_a.shape.radii[i] != p_b.shape.radii[i] || p_a.border_widths[i] != p_b.border_widths[i] || p_a.border_colors[i] != p_b.border_colors[i] || p_a.border_styles[i] != p_b.border_styles[i]) {
				return false;
			}
		}
		return true;
	}

	static bool outline_lists_equal(const Vector<PaintOp> &p_a, const Vector<PaintOp> &p_b) {
		if (p_a.size() != p_b.size()) {
			return false;
		}
		for (int i = 0; i < p_a.size(); i++) {
			if (!outline_op_equal(p_a[i], p_b[i])) {
				return false;
			}
		}
		return true;
	}

	bool has_at_least_children(BoxId p_parent, int p_min) const {
		int n = 0;
		for (BoxId c = box(p_parent).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			if (++n >= p_min) {
				return true;
			}
		}
		return false;
	}

	bool wants_chunk(BoxId p_id, const Matrix4 *p_plane, const TransformPlane *p_piece) const {
		if (p_plane || p_piece || reflect_depth > 0 || !proj_stack.is_empty()) {
			return false;
		}
		if (p_id == root_box) {
			return true;
		}
		const Box &b = box(p_id);
		if (b.anonymous || b.type == BOX_TEXT || !b.style) {
			return false;
		}
		if (transform_is_participant(tree, p_id)) {
			return false;
		}
		if (transform_is_context_root(tree, p_id)) {
			return true;
		}
		if (is_stacking_context(p_id) || is_positioned(p_id) || clips(p_id)) {
			return true;
		}
		if (b.type == BOX_FLEX || b.type == BOX_GRID) {
			return true;
		}
		const BoxId p = b.parent;
		if (p != INVALID_BOX && has_at_least_children(p, 4)) {
			return true;
		}
		return false;
	}

	ChunkEnv capture_env(BoxId p_id) const {
		ChunkEnv env;
		env.layer_transform = layer_transform;
		env.visible_rect = visible.rect;
		env.visible_valid = visible.valid;
		env.inherited_alpha = inherited_alpha;
		env.group_depth = group_depth;
		env.real_depth = real_depth;
		const BoxId parent = box(p_id).parent;
		env.parent_box_type = parent != INVALID_BOX ? (uint8_t)box(parent).type : 0;
		env.propagated_bg = (propagated_bg_box == p_id);
		env.isolated = !isolate_needed.is_empty() && p_id < isolate_needed.size() && isolate_needed[p_id] != 0;
		return env;
	}

	bool can_reuse_chunk_exact(const DisplayChunk *p_c, const ChunkEnv &p_env) const {
		if (p_c->env.exact_equal(p_env)) {
			return true;
		}
		// Leaf chunks without pointer shaders or visible-dependent content stay valid across a pure scroll translation.
		if (p_c->child_chunk_count == 0 && !p_c->uses_pointer && !p_c->has_shader_image_vis && !p_c->has_cv_auto_desc && !p_c->had_culled_desc && p_c->env.same_non_scroll(p_env)) {
			if (!p_c->can_cull_desc) {
				return true;
			}
			if (p_env.visible_valid && p_c->has_cull_bounds) {
				// A clipping chunk intersects visible.rect with its padding box, so it must stay inside the ungrown visible rect
				// for its inner visible.rect to remain non-empty and keep all plain descendants unculled.
				const Rect2 guard = p_c->was_clips ? p_env.visible_rect : p_env.visible_rect.grow(VISIBLE_MARGIN);
				if (guard.encloses(p_c->cull_bounds)) {
					return true;
				}
			}
		}
		return false;
	}

	// The layers around two chunks are the same kind of layer when everything the builder asks of their matrix has the same answer: the text
	// that is bitmap at its own size is the same only under the same matrix (text_uses_msdf() reads the scale to a thousandth), and anything else
	// is a scale, a rotation or a skew, which draws its text from MSDF glyphs, forces masks and shadows to groups, and rasterises pictures at
	// raster_factor_of() times their size.
	static bool linear_class_same(const Transform2D &p_a, const Transform2D &p_b) {
		if (p_a.columns[0] == p_b.columns[0] && p_a.columns[1] == p_b.columns[1]) {
			return true;
		}
		if (text_transform_is_translation(p_a) || text_transform_is_translation(p_b)) {
			return false;
		}
		return raster_factor_of(p_a) == raster_factor_of(p_b);
	}

	// Whether the chunk, built for the environment it holds (the layers above it), is what a build for p_env would make (task 712). Its own ops
	// and what is below it read the translation of the layers around it only through the visible rectangle (culling, content-visibility: auto, the
	// tiles of a shader image) and the pointer, the matrix only through its class (linear_class_same()), and the opacity they pass down only
	// where a group layer or a viewport holds it (DisplayChunk::reads_alpha): the chunk keeps them across a change of the others.
	bool can_reuse_chunk(const DisplayChunk *p_c, const ChunkEnv &p_env) const {
		return can_reuse_chunk_from(p_c, p_c->env, p_env);
	}

	// The same, for a chunk that was built for p_from and is asked about p_env (p_from is not always the one it holds: moved_chunk_patchable()
	// asks about what is inside an element whose own layer moves).
	bool can_reuse_chunk_from(const DisplayChunk *p_c, const ChunkEnv &p_from, const ChunkEnv &p_env) const {
		const ChunkEnv &o = p_from;
		if (o.exact_equal(p_env)) {
			return true;
		}
		if (pc && pc->test_exact_env_only) {
			return can_reuse_chunk_exact(p_c, p_env);
		}
		if (o.group_depth != p_env.group_depth || o.real_depth != p_env.real_depth || o.parent_box_type != p_env.parent_box_type || o.visible_valid != p_env.visible_valid || o.propagated_bg != p_env.propagated_bg || o.isolated != p_env.isolated) {
			return false;
		}
		const bool below = p_c->child_chunk_count > 0;
		if (below && (dirty_ancestors.has(p_c->box) || p_c->was_3d_context || p_c->was_3d_participant || p_c->was_fixed || p_c->was_top_layer || p_c->had_escaped_children || p_c->had_fixed_descendant)) {
			return false; // a chunk below it is to be built again, and from an environment that is known only if this one is visited
		}
		if (o.layer_transform.columns[0] != p_env.layer_transform.columns[0] || o.layer_transform.columns[1] != p_env.layer_transform.columns[1]) {
			if (p_c->sub_reads_linear_exact || p_c->sub_vis_unsafe || !linear_class_same(o.layer_transform, p_env.layer_transform)) {
				return false;
			}
		}
		if (o.inherited_alpha != p_env.inherited_alpha && p_c->sub_reads_alpha) {
			return false;
		}
		if (o.layer_transform.columns[2] == p_env.layer_transform.columns[2] && (!p_env.visible_valid || o.visible_rect == p_env.visible_rect)) {
			return true;
		}
		// Moved: the part of the page that can be seen is not the same, or it is somewhere else in the layers' own space.
		if (p_c->sub_vis_unsafe) {
			return false;
		}
		if (!below) {
			if (!p_c->can_cull_desc) {
				return true;
			}
			if (p_env.visible_valid && p_c->has_cull_bounds) {
				// A clipping chunk intersects visible.rect with its padding box, so it must stay inside the ungrown visible rect
				// for its inner visible.rect to remain non-empty and keep all plain descendants unculled.
				const Rect2 guard = p_c->was_clips ? p_env.visible_rect : p_env.visible_rect.grow(VISIBLE_MARGIN);
				return guard.encloses(p_c->cull_bounds);
			}
			return false;
		}
		if (!p_c->sub_can_cull) {
			return true;
		}
		// What is culled below is judged against rectangles that are the same as this chunk's own only where no clip or layer lies between (a
		// chunk below it that was entered with another visible rectangle, a clip or layer of its own): anywhere else it is built again.
		if (p_c->sub_vis_altered || !p_env.visible_valid || !p_c->sub_has_cull_bounds) {
			return false;
		}
		return p_env.visible_rect.grow(VISIBLE_MARGIN).encloses(p_c->sub_cull_bounds);
	}

	// A chunk whose ancestor was kept for another environment since its own was set: what `env` holds is the one it was built for, not the one it
	// is in now. It can still be kept (see can_reuse_chunk()) but not built again alone.
	bool chunk_env_stale(const DisplayChunk *p_c) const {
		for (BoxId a = p_c->parent_chunk; a != INVALID_BOX;) {
			if (a >= out.chunks.size() || !out.chunks[a]) {
				break;
			}
			const DisplayChunk *pa = out.chunks[a];
			if (pa->env_moved_serial > p_c->env_serial) {
				return true;
			}
			if (a == 0) {
				break;
			}
			a = pa->parent_chunk;
		}
		return false;
	}

	// The chunks that are to be built again (dirty_self, dirty_subtree) and have no known environment are visited from the nearest chunk above
	// them that has one: it and the chunks between are built again too, which sets theirs. Then works out which chunks have one below them.
	void promote_stale_dirty() {
		LocalVector<BoxId> queue;
		for (BoxId c : dirty_subtree) {
			queue.push_back(c);
		}
		for (BoxId c : dirty_self) {
			queue.push_back(c);
		}
		for (uint32_t qi = 0; qi < queue.size(); qi++) {
			const BoxId c = queue[qi];
			if (c == 0 || c >= out.chunks.size() || !out.chunks[c] || !out.chunks[c]->mounted) {
				continue;
			}
			const DisplayChunk *ch = out.chunks[c];
			if (!chunk_env_stale(ch)) {
				continue;
			}
			for (BoxId a = ch->parent_chunk; a != INVALID_BOX;) {
				if (a >= out.chunks.size() || !out.chunks[a]) {
					break;
				}
				if (!dirty_self.has(a) && !dirty_subtree.has(a)) {
					dirty_self.insert(a);
					queue.push_back(a);
				}
				if (out.chunks[a]->env_moved_serial > ch->env_serial || a == 0) {
					break;
				}
				a = out.chunks[a]->parent_chunk;
			}
		}
		dirty_ancestors.clear();
		auto climb = [&](BoxId p_c) {
			if (p_c >= out.chunks.size() || !out.chunks[p_c]) {
				return;
			}
			for (BoxId a = out.chunks[p_c]->parent_chunk; a != INVALID_BOX;) {
				if (dirty_ancestors.has(a)) {
					break;
				}
				dirty_ancestors.insert(a);
				if (a >= out.chunks.size() || !out.chunks[a] || a == 0) {
					break;
				}
				a = out.chunks[a]->parent_chunk;
			}
		};
		for (BoxId c : dirty_subtree) {
			climb(c);
		}
		for (BoxId c : dirty_self) {
			climb(c);
		}
	}

	// What a chunk and everything below it read of the layers around it: its own, joined to what the chunks below it passed up.
	static void finish_sub_flags(DisplayChunk *p_c) {
		p_c->sub_reads_alpha = p_c->sub_reads_alpha || p_c->reads_alpha;
		p_c->sub_reads_linear_exact = p_c->sub_reads_linear_exact || p_c->reads_linear_exact || p_c->uses_pointer;
		p_c->sub_vis_unsafe = p_c->sub_vis_unsafe || p_c->uses_pointer || p_c->has_shader_image_vis || p_c->has_cv_auto_desc || p_c->had_culled_desc;
		p_c->sub_vis_altered = p_c->sub_vis_altered || p_c->vis_inner || p_c->vis_link_altered;
		if (p_c->can_cull_desc) {
			p_c->sub_can_cull = true;
		}
		if (p_c->has_cull_bounds) {
			p_c->sub_cull_bounds = p_c->sub_has_cull_bounds ? p_c->sub_cull_bounds.merge(p_c->cull_bounds) : p_c->cull_bounds;
			p_c->sub_has_cull_bounds = true;
		}
	}

	// What a chunk gives the view to watch (its styleboxes and shaders), as a number the chunks of a list add up (task 720, DL-25): a chunk
	// rebuilt with the same resources adds and takes away the same number, so the list's sum stays and the view does not look again.
	static uint64_t watch_fingerprint(const DisplayChunk *p_c) {
		uint64_t sum = 0;
		if (!p_c->tables || !(p_c->has_shaders || p_c->has_styleboxes)) {
			return sum;
		}
		auto mix = [](const void *p_ptr, uint64_t p_salt) {
			uint64_t x = (uint64_t)(uintptr_t)p_ptr * 0x9E3779B97F4A7C15ULL + p_salt;
			x ^= x >> 31;
			x *= 0xBF58476D1CE4E5B9ULL;
			x ^= x >> 29;
			return x;
		};
		for (const Ref<StyleBox> &sb : p_c->tables->styleboxes) {
			sum += mix(sb.ptr(), 1);
		}
		for (const Ref<Shader> &sh : p_c->tables->shaders) {
			sum += mix(sh.ptr(), 2);
		}
		return sum;
	}

	void account_chunk_add(const DisplayChunk *p_c) {
		out.chunks_total++;
		if (p_c->uses_time) {
			out.chunks_using_time++;
		}
		if (p_c->uses_pointer) {
			out.chunks_using_pointer++;
		}
		if (p_c->has_shaders) {
			out.chunks_with_shaders++;
		}
		if (p_c->has_styleboxes) {
			out.chunks_with_styleboxes++;
		}
		out.watch_serial += watch_fingerprint(p_c);
		if (p_c->has_shader_pictures) {
			out.has_shader_pictures = true;
		}
	}

	void account_chunk_remove(const DisplayChunk *p_c) {
		if (out.chunks_total > 0) {
			out.chunks_total--;
		}
		if (p_c->uses_time && out.chunks_using_time > 0) {
			out.chunks_using_time--;
		}
		if (p_c->uses_pointer && out.chunks_using_pointer > 0) {
			out.chunks_using_pointer--;
		}
		if (p_c->has_shaders && out.chunks_with_shaders > 0) {
			out.chunks_with_shaders--;
		}
		if (p_c->has_styleboxes && out.chunks_with_styleboxes > 0) {
			out.chunks_with_styleboxes--;
		}
		out.watch_serial -= watch_fingerprint(p_c);
	}

	void unmount_chunk_subtree(BoxId p_root) {
		LocalVector<BoxId> stack;
		stack.push_back(p_root);
		while (!stack.is_empty()) {
			const BoxId id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			if (id >= out.chunks.size() || !out.chunks[id]) {
				continue;
			}
			DisplayChunk *ch = out.chunks[id];
			for (const ChunkItem &it : ch->items) {
				if (it.kind == ChunkItem::CHILD) {
					const BoxId cid = it.begin;
					if (cid < out.chunks.size() && out.chunks[cid] && out.chunks[cid]->parent_chunk == id) {
						stack.push_back(cid);
					}
				}
			}
			account_chunk_remove(ch);
			memdelete(ch);
			out.chunks[id] = nullptr;
		}
	}

	// The child chunks of a chunk that was made again, against the ones it had: unmounts what went, and says what kind of change it was. One
	// childless chunk in the place of another (a tooltip that shows at the next item) is a swap, which the painter draws in place; anything else
	// is a change of structure.
	void note_child_chunks(const DisplayChunk *p_chunk, BoxId p_id, const LocalVector<BoxId> &p_before) {
		if (p_before.is_empty()) {
			out.structure_changed = out.structure_changed || p_chunk->child_chunk_count > 0;
			return;
		}
		BoxId gone = INVALID_BOX;
		BoxId came = INVALID_BOX;
		int differing = p_chunk->child_chunk_count == p_before.size() ? 0 : 2;
		uint32_t ci = 0;
		if (differing == 0) {
			for (const ChunkItem &it : p_chunk->items) {
				if (it.kind != ChunkItem::CHILD) {
					continue;
				}
				if (it.begin != p_before[ci]) {
					gone = p_before[ci];
					came = it.begin;
					if (++differing > 1) {
						break;
					}
				}
				ci++;
			}
		}
		const bool swap = differing == 1 && is_childless_chunk(gone) && !out.chunks[gone]->mounted && out.chunks[gone]->parent_chunk == p_id && is_childless_chunk(came) && created_chunks.has(came);
		if (swap) {
			out.swapped_chunks.push_back({ gone, came });
		} else if (differing > 0) {
			out.structure_changed = true;
		}
		for (BoxId cid : p_before) {
			if (cid < out.chunks.size() && out.chunks[cid] && !out.chunks[cid]->mounted && out.chunks[cid]->parent_chunk == p_id) {
				unmount_chunk_subtree(cid);
				out.structure_changed = out.structure_changed || !swap;
			}
		}
	}

	bool is_childless_chunk(BoxId p_id) const {
		return p_id < out.chunks.size() && out.chunks[p_id] && out.chunks[p_id]->child_chunk_count == 0;
	}

	// A chunk that is new and took no other's place changed the structure, whoever made it.
	void check_created_chunks() {
		for (uint32_t i = 0; i < created_chunks.size() && !out.structure_changed; i++) {
			bool swapped = false;
			for (const DisplayList::SwappedChunk &s : out.swapped_chunks) {
				swapped = swapped || s.came == created_chunks[i];
			}
			out.structure_changed = !swapped;
		}
		created_chunks.clear();
	}

	static void propagate_child_flags_to_parent(const DisplayChunk *p_child, DisplayChunk *p_parent) {
		if (p_child->had_backdrop_desc) {
			p_parent->had_backdrop_desc = true;
		}
		p_parent->sub_reads_alpha = p_parent->sub_reads_alpha || p_child->sub_reads_alpha;
		p_parent->sub_reads_linear_exact = p_parent->sub_reads_linear_exact || p_child->sub_reads_linear_exact;
		p_parent->sub_vis_unsafe = p_parent->sub_vis_unsafe || p_child->sub_vis_unsafe;
		p_parent->sub_vis_altered = p_parent->sub_vis_altered || p_child->sub_vis_altered;
		p_parent->sub_can_cull = p_parent->sub_can_cull || p_child->sub_can_cull;
		if (p_child->sub_has_cull_bounds) {
			p_parent->sub_cull_bounds = p_parent->sub_has_cull_bounds ? p_parent->sub_cull_bounds.merge(p_child->sub_cull_bounds) : p_child->sub_cull_bounds;
			p_parent->sub_has_cull_bounds = true;
		}
	}

	DisplayChunk *build_chunk_for_box(BoxId p_id, BoxId p_parent_chunk, const ChunkEnv &p_env) {
		if (p_id >= out.chunks.size()) {
			const uint32_t old_sz = out.chunks.size();
			out.chunks.resize(tree.boxes.size());
			for (uint32_t i = old_sz; i < out.chunks.size(); i++) {
				out.chunks[i] = nullptr;
			}
		}
		DisplayChunk *ch = out.chunks[p_id];
		LocalVector<BoxId> prev_children;
		if (ch) {
			for (const ChunkItem &it : ch->items) {
				if (it.kind == ChunkItem::CHILD) {
					prev_children.push_back(it.begin);
					if (it.begin < out.chunks.size() && out.chunks[it.begin] && out.chunks[it.begin]->parent_chunk == p_id) {
						out.chunks[it.begin]->mounted = false;
					}
				}
			}
			account_chunk_remove(ch);
			ch->reset_content();
		} else {
			ch = memnew(DisplayChunk);
			ch->ops.reserve(2); // (a box and its text: one block, not one for each growth)
			out.chunks[p_id] = ch;
			created_chunks.push_back(p_id);
		}
		ch->box = p_id;
		ch->parent_chunk = p_parent_chunk;
		ch->env = p_env;
		ch->env_serial = build_clock;
		ch->env_moved_serial = 0;
		ch->mounted = true;

		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		ch->was_sc = is_stacking_context(p_id);
		ch->was_positioned = is_positioned(p_id);
		ch->was_clips = clips(p_id);
		ch->was_z = z_of(p_id);
		ch->was_fixed = st && st->position == POSITION_FIXED && p_id != root_box && !b.anonymous && b.type != BOX_TEXT;
		ch->was_top_layer = b.top_layer;
		ch->was_3d_context = st && transform_is_context_root(tree, p_id);
		ch->was_3d_participant = st && transform_is_participant(tree, p_id);
		ch->own_outlines = ch->was_sc || (st && b.type != BOX_TEXT && !b.anonymous && st->position != POSITION_STATIC);
		ch->had_escaped_children = escaped_ancestors.has(p_id);
		ch->had_fixed_descendant = fixed_ancestors.has(p_id);

		if (b.node != INVALID_NODE && box_of(b.node) != p_id) {
			LocalVector<BoxId> &vec = out.extra_node_chunks[b.node];
			if (!vec.has(p_id)) {
				vec.push_back(p_id);
			}
		}

		DisplayChunk *saved_chunk = cur_chunk;
		const uint32_t saved_cursor = cur_op_cursor;
		Vector<PaintOp> saved_outlines;
		if (!ch->own_outlines) {
			saved_outlines = outline_ops;
			outline_ops.clear();
		}
		cur_chunk = ch;
		cur_op_cursor = 0;

		paint_atomic_body(p_id, nullptr, nullptr);
		flush_cur_ops();
		finish_patch_data(ch);

		ch->subtree_ops += ch->ops.size();
		if (!ch->own_outlines) {
			ch->escaped_outlines = outline_ops;
			outline_ops = saved_outlines;
		}
		cur_chunk = saved_chunk;
		cur_op_cursor = saved_cursor;

		note_child_chunks(ch, p_id, prev_children);
		finish_sub_flags(ch);

		const uint64_t ver = out.next_chunk_version++;
		ch->version = ver;
		ch->subtree_version = ver;
		account_chunk_add(ch);
		out.changed_chunks.push_back(p_id);
		stats_chunks_rebuilt++;
		stats_ops_rebuilt += ch->ops.size();
		return ch;
	}

	// Paints p_id as a unit, mounting or reusing its DisplayChunk when p_id is a chunk boundary.
	void paint_atomic(BoxId p_id, const Matrix4 *p_plane = nullptr, const TransformPlane *p_piece = nullptr) {
		if (UpdateBudget::exceeded() || incremental_abort) {
			return;
		}
		if (!p_plane && !p_piece) {
			const Box &b = box(p_id);
			if (b.position_hidden) {
				return;
			}
			if (check_culled(p_id)) {
				return;
			}
			const ComputedStyle *st = b.style;
			if (st && st->used_content_visibility() == CONTENT_VISIBILITY_AUTO) {
				if (cur_chunk && cur_chunk->box != p_id) {
					cur_chunk->has_cv_auto_desc = true;
				}
				if (visible.valid && !visible.rect.grow(VISIBLE_MARGIN).intersects(b.border_rect)) {
					if (cur_chunk && cur_chunk->box != p_id) {
						cur_chunk->had_culled_desc = true;
					}
					return;
				}
			}
			if (st && transform_is_participant(tree, p_id)) {
				return;
			}
		}
		if (!wants_chunk(p_id, p_plane, p_piece)) {
			paint_atomic_body(p_id, p_plane, p_piece);
			return;
		}
		DisplayChunk *parent = cur_chunk;
		flush_cur_ops();
		ChunkItem child_item;
		child_item.kind = ChunkItem::CHILD;
		child_item.begin = p_id;
		child_item.end = 0;
		parent->items.push_back(child_item);
		parent->child_chunk_count++;

		const ChunkEnv env = capture_env(p_id);
		if (env.visible_valid != parent->env.visible_valid || (env.visible_valid && env.visible_rect != parent->env.visible_rect)) {
			parent->vis_link_altered = true; // a clip or a layer of the parent's lies between its visible rectangle and this chunk's
		}
		DisplayChunk *existing = p_id < out.chunks.size() ? out.chunks[p_id] : nullptr;
		const bool dirty_here = force_subtree_rebuild || dirty_subtree.has(p_id) || dirty_self.has(p_id);
		bool pseudo_dirty = false;
		if (existing && !dirty_here && incremental_mode && dom && !(pc && pc->test_ignore_dirty)) {
			const Box &b = box(p_id);
			if (b.pseudo != PSEUDO_ELEMENT_NONE && b.node != INVALID_NODE && dom->is_alive(b.node)) {
				const Node &n = dom->get(b.node);
				if ((n.dirty & DIRTY_PAINT) && n.dirty_paint_self) {
					pseudo_dirty = true;
				}
			}
		}
		if (incremental_mode && existing && !dirty_here && !pseudo_dirty && existing->parent_chunk == parent->box && can_reuse_chunk(existing, env)) {
			existing->mounted = true;
			if (!existing->env.exact_equal(env)) {
				stats_env_reused++;
				if (existing->child_chunk_count > 0) {
					existing->env_moved_serial = build_clock; // what is below it is not visited: its `env` is now older than this one
				}
			}
			existing->env = env;
			existing->env_serial = build_clock;
			parent->subtree_ops += existing->subtree_ops;
			if (!existing->escaped_outlines.is_empty()) {
				outline_ops.append_array(existing->escaped_outlines);
			}
			propagate_child_flags_to_parent(existing, parent);
			stats_chunks_kept++;
			stats_copied_ops += existing->subtree_ops;
			return;
		}

		const bool saved_force = force_subtree_rebuild;
		if (dirty_subtree.has(p_id)) {
			force_subtree_rebuild = true;
		}
		dirty_subtree.erase(p_id);
		dirty_self.erase(p_id);
		DisplayChunk *ch = build_chunk_for_box(p_id, parent->box, env);
		force_subtree_rebuild = saved_force;
		if (ch) {
			parent->subtree_ops += ch->subtree_ops;
			if (!ch->escaped_outlines.is_empty()) {
				outline_ops.append_array(ch->escaped_outlines);
			}
			propagate_child_flags_to_parent(ch, parent);
		}
	}

	// The scrollbars of a scroll container, over its content (the view's, or plain thumbs when it draws none).
	void emit_scroll_furniture(BoxId p_id, const Box &p_box, const ComputedStyle &p_style, const Rect2 &p_padding_rect) {
		const bool v = p_style.overflow_y == OVERFLOW_SCROLL || p_style.overflow_y == OVERFLOW_AUTO;
		const bool h = p_style.overflow_x == OVERFLOW_SCROLL || p_style.overflow_x == OVERFLOW_AUTO;
		if (v || h || p_box.scrollbar.left != 0.0f || p_box.scrollbar.right != 0.0f || p_box.scrollbar.bottom != 0.0f) {
			if (!emit_scrollbars(p_id)) {
				emit_scrollbar_thumbs(p_padding_rect, p_box.scroll_size, p_box.scroll_offset, v, h, p_style.direction == DIRECTION_RTL);
			}
		}
	}

	// Where the content of the chunk being built begins (before its scroll layer, when it has one): what setting the ops of a box of it again
	// starts from (task 713).
	void capture_inner(BoxId p_id) {
		if (!cur_chunk || cur_chunk->box != p_id) {
			return;
		}
		ChunkPatchData &pd = ensure_patch(cur_chunk);
		if (pd.has_inner) {
			return; // (the scroll layer's capture, which comes first, is the one)
		}
		pd.has_inner = true;
		pd.inner.layer_transform = layer_transform;
		pd.inner.visible_rect = visible.rect;
		pd.inner.visible_valid = visible.valid;
		pd.inner.inherited_alpha = inherited_alpha;
		pd.inner.group_depth = group_depth;
		pd.inner.real_depth = real_depth;
	}

	// Paints p_id as a unit (CSS 2 Appendix E "as if it created a new stacking context"). p_plane: the box is a plane of a 3D rendering
	// context and this is its whole matrix (paint_context()); without it, such a box is skipped here (its context draws it) and the
	// root of a context draws the whole context.
	void paint_atomic_body(BoxId p_id, const Matrix4 *p_plane, const TransformPlane *p_piece) {
		if (UpdateBudget::exceeded() || incremental_abort) {
			return; // Over time (dom/html_limits.h): the view drops this list and keeps the last frame.
		}
		const Box &b = box(p_id);
		if (b.position_hidden) {
			return; // position-visibility hid it
		}
		if (!p_plane && culled(p_id)) {
			return; // a plain box nowhere near the part that can be seen (prepare_cull())
		}
		const ComputedStyle *st = b.style;
		if (st && !p_plane) {
			if (transform_is_participant(tree, p_id)) {
				return;
			}
			if (transform_is_context_root(tree, p_id)) {
				if (cur_chunk) {
					cur_chunk->sensitive_to_desc_geometry = true;
				}
				paint_context(p_id);
				return;
			}
		}
		// The element's matrix: the perspective its parent gives it and its own transform. A matrix that leaves the plane flat is
		// an ordinary 2D layer transform (the cheap path every page without 3D takes); anything else is drawn as a projected layer.
		Matrix4 xf;
		bool has_xf = false;
		if (p_plane) {
			xf = *p_plane;
			has_xf = true;
		} else if (st && b.type != BOX_TEXT && !b.anonymous && (st->has_transform() || parent_has_perspective(p_id))) {
			xf = transform_box_matrix(tree, p_id, &has_xf);
		}
		bool projected = false;
		Transform2D xf2d;
		bool has_xf2d = false;
		if (has_xf) {
			if (st->transform3d().backface_hidden && transform_plane_is_backface(xf)) {
				return; // backface-visibility: hidden, turned away
			}
			if (xf.is_affine_2d()) {
				xf2d = xf.to_transform_2d();
				has_xf2d = xf2d != Transform2D();
			} else {
				projected = true;
			}
		}
		const bool sc = is_stacking_context(p_id);
		const bool clip = clips(p_id);
		if (st && st->used_content_visibility() == CONTENT_VISIBILITY_AUTO) {
			if (cur_chunk && cur_chunk->box != p_id) {
				cur_chunk->has_cv_auto_desc = true;
			}
			if (visible.valid && !visible.rect.grow(VISIBLE_MARGIN).intersects(b.border_rect)) {
				if (cur_chunk && cur_chunk->box != p_id) {
					cur_chunk->had_culled_desc = true;
				}
				return; // content-visibility: auto, and nowhere near the part that can be seen: nothing of it is painted.
			}
		}
		if (st && !st->mask().box_reflect.none && reflect_depth == 0 && p_id != root_box && b.type != BOX_TEXT && !b.anonymous) {
			if (cur_chunk) {
				cur_chunk->sensitive_to_desc_geometry = true;
			}
			paint_reflection(p_id, b, *st);
		}
		// mask-image, clip-path, filter and -godot-material are each a canvas group, and the engine's groups do not nest. Inside one
		// (a rounded clip, a filter, a mask), an element that needs a group draws into a viewport of its own, whose picture the outer
		// group holds as any other item (`wrap`). A mask beside a filter or a shader, or around content that needs groups of its own,
		// is a group that holds a viewport (`outer_mask`, `outer_material`), and the rest of the element is drawn inside that.
		ResolvedClip path_clip;
		bool has_path_clip = false;
		if (st && b.type != BOX_TEXT && !b.anonymous && st->clip().clip_path.kind != ClipPath::NONE) {
			has_path_clip = html_ui_resolve_clip_path(b, *st, path_clip);
		}
		// clip-path: url(#id): the clip of an SVG <clipPath> is a mask layer (a raster of it), which an element that also has a mask folds in.
		const bool clip_ref = st && b.type != BOX_TEXT && !b.anonymous && st->clip().clip_path.kind == ClipPath::URL && st->clip().clip_path.url.begins_with("#");
		const bool wants_mask = st && (st->has_mask() || clip_ref);
		const bool plain_box = st && !projected && p_id != root_box && b.type != BOX_TEXT && !b.anonymous;
		const bool path_group = has_path_clip && (path_clip.kind == ResolvedClip::POLYGON || path_clip.shape.is_rounded());
		const bool no_blend = plain_box && st->mix_blend_mode == BLEND_NORMAL && !st->isolation_isolate && (isolate_needed.is_empty() || !isolate_needed[p_id]);
		// A chain of blur-free drop-shadows on an <img> is drawn as shifted silhouettes of the picture, with no canvas group (task 548).
		Vector<ImgShadowLayer> shadow_plan;
		bool shadow_text = false;
		bool shadow_black = false;
		const bool img_shadow = plain_box && !wants_mask && !has_path_clip && !st->effects().filter.is_empty() && plan_img_shadows(p_id, b, *st, shadow_plan, has_xf2d ? xf2d : Transform2D(), &shadow_text, &shadow_black);
		const bool wrap = no_blend && real_depth > 0 && (wants_mask || path_group || (!st->effects().filter.is_empty() && !img_shadow) || !st->game().godot_material.is_empty());
		const bool eff0 = real_depth == 0 || wrap;
		// A filter list that mixes shaders and CSS functions is a chain of steps, each drawn into a viewport for the next.
		Vector<ViewportStage> chain_stages;
		if (plain_box && eff0 && st->game().godot_material.is_empty() && st->mix_blend_mode == BLEND_NORMAL && !st->isolation_isolate && (isolate_needed.is_empty() || !isolate_needed[p_id]) && filter_is_mixed(*st)) {
			chain_stages = build_filter_chain(p_id, b, *st, has_xf2d ? xf2d : Transform2D());
		}
		const bool chain = !chain_stages.is_empty();
		int material = (st && !chain) ? add_material(b, *st, has_xf2d ? xf2d : Transform2D(), true, nullptr, projected ? &xf : nullptr) : -1;
		RoundedRect own_clip;
		if (clip && st && !st->effects().filter.is_empty()) {
			own_clip = inset_shape(make_border_shape(b, *st), b.border);
		}
		// A -godot-material takes the layer's one material: it wins over a filter on the same element.
		const int filter_index = (st && !chain && material < 0 && !st->effects().filter.is_empty() && !img_shadow) ? add_filter(p_id, *st, &own_clip) : -1;
		int mask_index = (st && eff0 && b.type != BOX_TEXT && !b.anonymous && wants_mask && p_id != root_box) ? add_mask(p_id, *st, has_path_clip ? &path_clip : nullptr, clip_ref ? &st->clip().clip_path.url : nullptr) : -1;
		const bool mask_folds_clip = has_path_clip && mask_index >= 0;
		int outer_mask = -1;
		int outer_material = -1;
		if (mask_index >= 0 && (filter_index >= 0 || material >= 0 || chain || scan_opacity(p_id, 0, true).nesting)) {
			outer_mask = mask_index;
			mask_index = -1;
		} else if (material >= 0 && eff0 && plain_box && scan_opacity(p_id, 0, true).nesting) {
			outer_material = material;
			material = -1;
		}
		bool taken = false; // the element's opacity and 2D transform went to an outer layer
		int early_layers = 0;
		if (wrap) {
			const int vi = add_viewport_layer(p_id, *st, BLEND_NORMAL, filter_index, has_xf2d ? xf2d : Transform2D());
			if (vi >= 0) {
				if (material >= 0 || outer_material >= 0) {
					merge_viewport_rect(vi, b.border_rect.grow(MAX(st->game().godot_material_margin, 0.0f)));
				}
				push_layer(p_id, 1.0f, Transform2D(), -1, cur_viewports()[vi].rect, -1, vi);
				early_layers++;
				taken = true;
				has_xf2d = false;
			}
		}
		if (outer_mask >= 0 || outer_material >= 0) {
			const Rect2 material_rect = b.border_rect.grow(MAX(st->game().godot_material_margin, 0.0f));
			push_layer(p_id, taken ? 1.0f : st->opacity, (has_xf2d && !taken) ? xf2d : Transform2D(), outer_material, material_rect, -1, -1, outer_mask);
			early_layers++;
			taken = true;
			has_xf2d = false;
			const int vi = add_viewport_layer(p_id, *st, BLEND_NORMAL, filter_index, Transform2D());
			if (vi >= 0) {
				ViewportSpec &vs = cur_viewports().write[vi];
				vs.opacity = read_alpha(); // the group above faded it
				if (outer_material >= 0) {
					merge_viewport_rect(vi, material_rect);
				}
				vs.hash = html_ui_hash_viewport_spec(vs);
				push_layer(p_id, 1.0f, Transform2D(), -1, vs.rect, -1, vi);
				early_layers++;
			}
		}
		const float own_opacity = taken ? 1.0f : (st ? st->opacity : 1.0f);
		auto fix_opacity = [&](int p_vi) {
			if (taken && p_vi >= 0) {
				ViewportSpec &vs = cur_viewports().write[p_vi];
				vs.opacity = read_alpha();
				vs.hash = html_ui_hash_viewport_spec(vs);
			}
		};
		// A projected layer, and mix-blend-mode and isolation: a viewport layer takes the element's opacity and transform (they apply
		// to its picture as it is composited); a filter or material stays inside it.
		const uint32_t ops_before = cur_chunk->ops.size();
		const int viewports_before = cur_chunk->tables ? cur_chunk->tables->viewports.size() : 0;
		const int dynamic_before = dynamic_marks;
		int viewport_index = -1;
		bool opacity_group = false;
		bool filter_in_viewport = false;
		if (projected) {
			viewport_index = add_viewport_layer(p_id, *st, st->mix_blend_mode, filter_index, Transform2D(), &xf, p_piece);
			if (viewport_index < 0) {
				return;
			}
		} else if (st && p_id != root_box && b.type != BOX_TEXT && !b.anonymous && real_depth == 0) {
			const bool isolate = st->isolation_isolate || (!isolate_needed.is_empty() && isolate_needed[p_id]);
			if (st->mix_blend_mode != BLEND_NORMAL || isolate) {
				viewport_index = add_viewport_layer(p_id, *st, st->mix_blend_mode, filter_index, has_xf2d ? xf2d : Transform2D());
				fix_opacity(viewport_index);
			} else if (chain) {
				viewport_index = add_viewport_layer(p_id, *st, BLEND_NORMAL, -1, has_xf2d ? xf2d : Transform2D());
				if (viewport_index >= 0) {
					ViewportSpec &vs = cur_viewports().write[viewport_index];
					vs.stages = chain_stages;
					vs.inherited = read_alpha();
					vs.hash = html_ui_hash_viewport_spec(vs);
					fix_opacity(viewport_index);
				}
			} else if (filter_index >= 0 && material < 0) {
				// A filter around things that need canvas groups of their own (rounded clips, filters, masks, shaders, backdrop
				// filters): the element is drawn into a viewport, and the filter's group takes its picture.
				const OpacityScan scan = scan_opacity(p_id, 0, false);
				if (scan.nesting || has_path_clip) {
					viewport_index = add_viewport_layer(p_id, *st, BLEND_NORMAL, -1, has_xf2d ? xf2d : Transform2D());
					if (viewport_index >= 0) {
						FilterSpec &fs = cur_filters().write[filter_index];
						fs.clip_rect[2] = 0.0f; // the clip inside the viewport is a real one
						fs.hash = html_ui_hash_filter_spec(fs);
						ViewportSpec &vs = cur_viewports().write[viewport_index];
						vs.filter = filter_index;
						vs.filter_hash = fs.hash;
						vs.inherited = read_alpha();
						vs.hash = html_ui_hash_viewport_spec(vs);
						fix_opacity(viewport_index);
						filter_in_viewport = true;
					}
				}
			} else if (own_opacity < 1.0f && material < 0 && filter_index < 0 && mask_index < 0) {
				// Group opacity: when things inside overlap, the element is drawn once and faded as one picture. A canvas group does
				// it; an element with a rounded clip, a filter or the like inside, which a group cannot hold, takes an offscreen
				// picture of its own instead.
				const OpacityScan scan = scan_opacity(p_id);
				if (scan.overlap) {
					if (scan.nesting || has_path_clip) {
						viewport_index = add_viewport_layer(p_id, *st, BLEND_NORMAL, -1, has_xf2d ? xf2d : Transform2D());
					} else {
						opacity_group = true;
					}
				}
			}
		}
		const bool viewport_layer = viewport_index >= 0;
		const float inner_opacity = viewport_layer ? 1.0f : own_opacity;
		const bool inner_transform = has_xf2d && !viewport_layer;
		const int inner_filter = filter_in_viewport ? -1 : filter_index;
		const bool layer = st && (inner_opacity < 1.0f || inner_transform || material >= 0 || inner_filter >= 0 || mask_index >= 0);
		const bool layer_is_group = st && (inner_opacity < 1.0f || material >= 0 || filter_index >= 0 || mask_index >= 0);
		if (cur_chunk && (own_opacity < 1.0f || material >= 0 || outer_material >= 0 || filter_index >= 0 || mask_index >= 0 || outer_mask >= 0 || chain || wrap || viewport_layer || projected)) {
			cur_chunk->sensitive_to_desc_geometry = true;
		}
		// Outlines (and focus rings) are painted in Blink's outline phase of the paint layer the box belongs to: after the in-flow content of
		// the layer, before the layers above it (positioned boxes), not at the very end as CSS 2 has it. A stacking context and a positioned
		// box are layers; the outlines of what is not a layer go with the nearest one's.
		const bool own_outlines = sc || (st && b.type != BOX_TEXT && !b.anonymous && st->position != POSITION_STATIC);
		Vector<PaintOp> saved_outlines;
		if (own_outlines) {
			saved_outlines = outline_ops;
			outline_ops.clear();
		}
		// backdrop-filter: the backdrop is what has been painted so far, so the pass comes before the element's own painting, and
		// outside its group when it has one (a group has no back buffer to read).
		int backdrop_index = -1;
		RoundedRect border_shape;
		if (st && !st->effects().backdrop_filter.is_empty() && b.type != BOX_TEXT && !b.anonymous) {
			if (cur_chunk) {
				cur_chunk->had_backdrop_desc = true;
			}
			if (group_depth == 0 && !projected) {
				border_shape = make_border_shape(b, *st);
				backdrop_index = add_backdrop_filter(b, *st, border_shape);
			}
		}
		const Transform2D layer_xform = has_xf2d ? xf2d : Transform2D();
		auto emit_backdrop = [&]() {
			PaintOp op;
			op.type = PAINT_BACKDROP_FILTER;
			op.box = p_id;
			op.shape = border_shape;
			op.xw().filter_index = backdrop_index;
			emit(op);
		};
		if (backdrop_index >= 0 && (layer_is_group || viewport_layer)) {
			push_layer(p_id, 1.0f, layer_xform);
			emit_backdrop();
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		if (viewport_layer) {
			// the layer's own transform and rect are the ViewportSpec's, applied where its picture is drawn
			push_layer(p_id, 1.0f, Transform2D(), -1, cur_viewports()[viewport_index].rect, -1, viewport_index);
			if (projected) {
				// What is inside is seen through the projection: the page's rectangles are no longer where they were, and text is
				// drawn at the picture's resolution.
				visible.valid = false;
				const float res = cur_viewports()[viewport_index].resolution;
				ProjectionLevel level;
				level.outer = layer_transform;
				if (cur_chunk) {
					cur_chunk->reads_linear_exact = true; // the picture's resolution scales the whole matrix, and its raster factor follows
				}
				if (res > 1.0f) {
					layer_transform = layer_transform * Transform2D().scaled(Vector2(res, res));
				}
				level.base = layer_transform;
				level.matrix = xf;
				proj_stack.push_back(level);
			}
		}
		if (layer) {
			push_layer(p_id, inner_opacity, inner_transform ? layer_xform : Transform2D(), material, b.border_rect.grow(MAX(st->game().godot_material_margin, 0.0f)), inner_filter, -1, mask_index, opacity_group);
		}
		if (backdrop_index >= 0 && !layer_is_group && !viewport_layer) {
			emit_backdrop();
		}
		bool path_clip_group = false;
		if (mask_folds_clip) {
			has_path_clip = false; // folded into the mask layer
		} else if (has_path_clip) {
			path_clip_group = push_path_clip(path_clip, p_id);
		}
		if (img_shadow && !shadow_text) {
			img_shadows = shadow_plan;
			img_shadow_box = p_id;
			img_shadow_black = shadow_black;
		}
		emit_own(p_id);
		img_shadow_box = INVALID_BOX;
		img_shadow_black = false;
		img_shadows.clear();
		const int own_outline_end = outline_ops.size(); // the box's own outline is the first of the list

		Lists lists;
		const bool contents_skipped = b.contents_skipped || (st && st->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN); // content-visibility
		if ((sc || clip) && !contents_skipped) {
			if (p_id == root_box) {
				fixed_list.clear();
				root_collected_fixed = true;
			}
			collect(p_id, sc, lists);
			lists.neg.sort_custom<ByZ>();
			lists.pos.sort_custom<ByZ>();
		}

		RoundedRect padding;
		bool scrolled = false;
		bool rounded_clip = false;
		bool clip_viewport = false; // the content of a rounded clip is in a viewport (a backdrop-filter inside)
		if (clip && st) {
			padding = inset_shape(make_border_shape(b, *st), b.border);
			push_clip(padding, p_id);
			rounded_clip = padding.is_rounded() && real_depth == 0;
			if (rounded_clip) {
				if (cur_chunk) {
					cur_chunk->sensitive_to_desc_backdrop = true;
				}
				group_depth++; // a rounded clip is a canvas group too, and groups do not nest: what is inside is one level deeper
				real_depth++;
				if (!contents_skipped && subtree_has_backdrop(p_id)) {
					// A backdrop-filter reads the picture its group is drawn into, and a clip's group is not one it can read. The content
					// is drawn into a viewport of its own (a root of the backdrop, as the layers Chrome makes one of are), and the clip
					// group holds that picture as any other item and cuts it to the rounded padding box.
					ViewportSpec vs;
					const Rect2 r = padding.rect;
					const Vector2 from(Math::floor(r.position.x), Math::floor(r.position.y));
					const Vector2 to(Math::ceil(r.position.x + r.size.x), Math::ceil(r.position.y + r.size.y));
					if (to.x - from.x >= 1.0f && to.y - from.y >= 1.0f) {
						vs.rect = Rect2(from, Vector2(MIN(to.x - from.x, 8192.0f), MIN(to.y - from.y, 8192.0f)));
						vs.opacity = read_alpha();
						vs.inherited = read_alpha();
						vs.hash = html_ui_hash_viewport_spec(vs);
						cur_viewports().push_back(vs);
						push_layer(p_id, 1.0f, Transform2D(), -1, vs.rect, -1, cur_viewports().size() - 1);
						clip_viewport = true;
					}
				}
			}
			capture_inner(p_id); // (task 713)
			emit_element_draw_in_clip(p_id, b, *st, make_border_shape(b, *st));
			if (st->is_scroll_container() && b.scroll_position() != Vector2()) {
				if (cur_chunk && cur_chunk->box == p_id) {
					ensure_patch(cur_chunk).scroll_op = (int)cur_chunk->ops.size();
				}
				push_layer(p_id, 1.0f, Transform2D().translated(-b.scroll_position()));
				scrolled = true;
			}
		}
		capture_inner(p_id);

		if (!contents_skipped) {
			paint_list(lists.neg);
			walk_blocks(p_id);
			if (b.has_border_override && st && st->border_collapse) {
				emit_collapsed_borders(p_id);
			}
			emit_first_line_decor(p_id);
			if (img_shadow && shadow_text) {
				// The drop-shadows of a text box: its text again in each layer's colour, moved, bottom layer first, then the text.
				text_shadow_on = true;
				for (const ImgShadowLayer &shadow_layer : shadow_plan) {
					text_shadow_shift = shadow_layer.shift;
					text_shadow_color = shadow_layer.color;
					walk_inline(p_id);
				}
				text_shadow_on = false;
			}
			walk_inline(p_id);
			if (own_outlines || clip) {
				// What is inside the box is clipped by its clips, as Blink clips it; the box's own outline is not (it is emitted below, outside,
				// or left for the layer it belongs to). A clip that is no layer of its own draws the outlines of what is inside it here (task
				// 1012): deferred to the layer's list they would escape the clip and its scrolling.
				const int from = clip ? own_outline_end : 0;
				for (int i = from; i < outline_ops.size(); i++) {
					emit(outline_ops[i]);
				}
				outline_ops.resize(from);
			}
			paint_list(lists.zero);
			paint_list(lists.pos);
		}

		if (clip && st) {
			if (scrolled) {
				emit_simple(PAINT_POP_LAYER, p_id);
			}
			const uint32_t bars_begin = cur_chunk->ops.size();
			emit_scroll_furniture(p_id, b, *st, padding.rect);
			if (cur_chunk->box == p_id && cur_chunk->patch) {
				cur_chunk->patch->bars_begin = bars_begin;
				cur_chunk->patch->bars_end = cur_chunk->ops.size();
			}
			if (clip_viewport) {
				emit_simple(PAINT_POP_LAYER, p_id);
			}
			emit_simple(PAINT_POP_CLIP, p_id);
			if (rounded_clip) {
				group_depth--;
				real_depth--;
			}
		}

		if (own_outlines) {
			for (const PaintOp &op : outline_ops) {
				emit(op);
			}
			outline_ops = saved_outlines;
		}
		if (has_path_clip) {
			emit_simple(PAINT_POP_CLIP, p_id);
			if (path_clip_group) {
				group_depth--;
				real_depth--;
			}
		}
		// A layer drawn through a viewport whose painting leaves it as it was (nothing inside plays a video or a Lottie, shows a canvas, or runs a
		// shader that reads TIME or the pointer) is static, a projected plane or not (task 720, PNT-7): the painter renders its picture once
		// per change of what is in it, not every frame.
		if (viewport_index >= 0 && dynamic_marks == dynamic_before) {
			ViewportSpec &vs = cur_viewports().write[viewport_index];
			vs.is_static = true;
			vs.hash = html_ui_hash_viewport_spec(vs);
		}
		if (layer) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		if (viewport_layer) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		for (int i = 0; i < early_layers; i++) {
			emit_simple(PAINT_POP_LAYER, p_id);
		}
		if (projected) {
			// A plane that drew nothing (the card of a flip that only holds its faces, a 3D wrapper with no look of its own) costs no
			// picture: its layers come out again.
			bool empty = true;
			for (uint32_t i = ops_before; i < cur_chunk->ops.size() && empty; i++) {
				const PaintOpType t = cur_chunk->ops[i].type;
				empty = t == PAINT_PUSH_LAYER || t == PAINT_POP_LAYER || t == PAINT_PUSH_CLIP || t == PAINT_POP_CLIP;
			}
			if (empty) {
				cur_chunk->ops.resize(ops_before);
				if (cur_chunk->tables) {
					cur_chunk->tables->viewports.resize(viewports_before);
				}
			}
		}
	}

	// The root element's background (or the body's when the root has none) covers the whole canvas (CSS Backgrounds 3
	// section 2.11.2).
	void emit_canvas_background(const Rect2 &p_canvas) {
		BoxId source = root_box;
		const ComputedStyle *st = style(root_box);
		auto has_bg = [](const ComputedStyle *s) { return s && (s->background_color.a > 0.0f || !s->background_layers.is_empty()); };
		if (!has_bg(st) && dom) {
			static const StringName body_tag = StringName("body");
			for (BoxId c = box(root_box).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				const Box &cb = box(c);
				if (cb.node != INVALID_NODE && dom->is_alive(cb.node) && dom->get(cb.node).tag == body_tag && has_bg(cb.style)) {
					source = c;
					st = cb.style;
					break;
				}
			}
		}
		if (!has_bg(st)) {
			return;
		}
		propagated_bg_box = source;
		RoundedRect shape;
		shape.rect = p_canvas;
		if (st->background_color.a > 0.0f) {
			PaintOp op;
			op.type = PAINT_BOX;
			op.shape = shape;
			op.color = st->background_color;
			emit(op);
		}
		// Layers position against the root element's box and paint over the whole canvas.
		RoundedRect origin;
		origin.rect = box(root_box).border_rect;
		for (int i = (int)st->background_layers.size() - 1; i >= 0; i--) {
			BackgroundLayer layer = st->background_layers[i];
			layer.clip = 0; // the canvas
			layer.origin = 1; // the root element
			emit_background_layer(layer, shape, origin, origin, st->image_rendering >= 3, st);
		}
	}

	// Something blends (mix-blend-mode on a box that is not the root): each stacking context directly above a blending box must be
	// isolated, or the box would blend with the page behind the context instead of with the context's own content.
	void find_isolated_contexts() {
		isolate_needed.clear();
		if (ctx.styles && !ctx.styles->may_have_blend) {
			return;
		}
		for (uint32_t i = 0; i < tree.boxes.size(); i++) {
			const Box &b = tree.boxes[i];
			if (!b.style || (BoxId)i == root_box || b.type == BOX_TEXT || b.anonymous || b.style->mix_blend_mode == BLEND_NORMAL) {
				continue;
			}
			if (isolate_needed.is_empty()) {
				isolate_needed.resize(tree.boxes.size());
				for (uint32_t k = 0; k < isolate_needed.size(); k++) {
					isolate_needed[k] = 0;
				}
			}
			for (BoxId a = b.parent; a != INVALID_BOX; a = box(a).parent) {
				if (a != root_box && is_stacking_context(a)) {
					isolate_needed[a] = 1;
					break;
				}
				if (a == root_box) {
					break;
				}
			}
		}
	}

	// The size of the viewport the list was built for: the layout's, which a page in a vertical flow keeps in its own axes.
	// A size in whole pixels fits one word; another one is never the same as the last, so the root is built again for it (a small chunk).
	uint32_t viewport_now() const {
		const Vector2 v(tree.viewport_width > 0.0f ? tree.viewport_width : ctx.viewport_size.x, tree.viewport_height > 0.0f ? tree.viewport_height : ctx.viewport_size.y);
		if (v.x < 0.0f || v.y < 0.0f || v.x > 65534.0f || v.y > 65534.0f || v.x != Math::floor(v.x) || v.y != Math::floor(v.y)) {
			return 0xFFFFFFFF;
		}
		return (uint32_t(v.x) << 16) | uint32_t(v.y);
	}

	bool cull_should_run() const {
		if (ctx.cull_min_boxes == 0 || tree.boxes.size() < ctx.cull_min_boxes || !dom) {
			return false;
		}
		const float view_w = tree.viewport_width > 0.0f ? tree.viewport_width : ctx.viewport_size.x;
		const float view_h = tree.viewport_height > 0.0f ? tree.viewport_height : ctx.viewport_size.y;
		if (tree.scroll_containers.is_empty() && tree.document_scroll_size.x <= view_w + VISIBLE_MARGIN && tree.document_scroll_size.y <= view_h + VISIBLE_MARGIN) {
			return false;
		}
		return true;
	}

	// Recomputes cull_plain and cull_extent for one box from its own properties and direct children.
	bool update_cull_box(BoxId p_id) {
		const Box &b = box(p_id);
		const bool skip_children = b.contents_skipped || (b.style && b.style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN);
		bool plain = (p_id == 0 || skip_children) ? false : cull_own_plain(p_id, b);
		Rect2 ext = b.border_rect;
		bool has_ext = b.border_rect.size.x > 0.0f || b.border_rect.size.y > 0.0f;
		auto merge = [&](const Rect2 &p_r) {
			if (has_ext) {
				// Rect2::merge() by hand: this loop runs once for each child of a box that changed (1,200 times for the grid of a tooltip page), and
				// the compiler's choice of whether to inline the call went the wrong way in this very large unit (+10 us a hover, task 620).
				const float x0 = MIN(p_r.position.x, ext.position.x);
				const float y0 = MIN(p_r.position.y, ext.position.y);
				const float x1 = MAX(p_r.position.x + p_r.size.x, ext.position.x + ext.size.x);
				const float y1 = MAX(p_r.position.y + p_r.size.y, ext.position.y + ext.size.y);
				ext = Rect2(x0, y0, x1 - x0, y1 - y0);
			} else {
				ext = p_r;
				has_ext = true;
			}
		};
		if (!skip_children) {
			for (const TextFragment &tf : b.text_fragments) {
				merge(tf.rect);
			}
			for (const InlineFragment &fr : b.inline_fragments) {
				merge(fr.border_rect);
			}
			for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				if (!cull_plain[c]) {
					plain = false;
				} else if (cull_extent[c].size.x > 0.0f || cull_extent[c].size.y > 0.0f) {
					merge(cull_extent[c]);
				}
			}
		}
		const uint8_t new_plain = plain ? 1 : 0;
		const bool changed = (cull_plain[p_id] != new_plain) || (new_plain != 0 && cull_extent[p_id] != ext);
		cull_plain[p_id] = new_plain;
		cull_extent[p_id] = ext;
		return changed;
	}

	// Recomputes cull_plain and cull_extent bottom-up for a rebuilt subtree p_root (skipping contents_skipped children).
	void update_cull_subtree(BoxId p_root) {
		struct Frame {
			BoxId id;
			bool visited;
		};
		LocalVector<Frame> stack;
		stack.push_back({ p_root, false });
		while (!stack.is_empty()) {
			Frame f = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const Box &b = box(f.id);
			const bool skip_children = b.contents_skipped || (b.style && b.style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN);
			if (!f.visited) {
				stack.push_back({ f.id, true });
				if (!skip_children) {
					for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
						stack.push_back({ c, false });
					}
				}
				continue;
			}
			update_cull_box(f.id);
		}
	}

	void bubble_cull_ancestors(BoxId p_start) {
		for (BoxId a = box(p_start).parent; a != INVALID_BOX; a = box(a).parent) {
			if (!update_cull_box(a)) {
				break;
			}
		}
	}

	BoxId owning_chunk(BoxId p_box) const {
		for (BoxId x = p_box; x != INVALID_BOX; x = box(x).parent) {
			if (x < out.chunks.size() && out.chunks[x] && out.chunks[x]->mounted) {
				return x;
			}
			if (x == 0) {
				return 0;
			}
		}
		return INVALID_BOX;
	}

	BoxId enclosing_sc_or_clip_chunk(BoxId p_box) const {
		for (BoxId x = box(p_box).parent; x != INVALID_BOX; x = box(x).parent) {
			if (x == root_box || is_stacking_context(x) || clips(x)) {
				const BoxId oc = owning_chunk(x);
				if (oc != INVALID_BOX) {
					return oc;
				}
			}
		}
		return owning_chunk(root_box);
	}

	// Checks whether a non-SC subtree contains any positioned/SC/fixed descendant (stopping at child SCs).
	enum DescendantSpecial {
		DESC_NONE,
		DESC_ESCAPED,
		DESC_FIXED,
	};
	DescendantSpecial scan_non_sc_descendants(BoxId p_root) {
		LocalVector<BoxId> stack;
		for (BoxId c = box(p_root).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
			stack.push_back(c);
		}
		int budget = 512;
		DescendantSpecial result = DESC_NONE;
		while (!stack.is_empty()) {
			if (--budget <= 0) {
				return DESC_ESCAPED; // conservative: mark enclosing SC dirty
			}
			const BoxId id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const Box &b = box(id);
			if (b.top_layer) {
				return DESC_FIXED;
			}
			if (is_positioned(id) || is_stacking_context(id)) {
				if (b.style && b.style->position == POSITION_FIXED) {
					return DESC_FIXED;
				}
				result = DESC_ESCAPED;
				if (is_stacking_context(id)) {
					continue;
				}
			}
			for (BoxId c = b.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
				stack.push_back(c);
			}
		}
		return result;
	}

	void build_root_chunk() {
		if (out.chunks.is_empty()) {
			out.chunks.resize(tree.boxes.size());
			for (uint32_t i = 0; i < out.chunks.size(); i++) {
				out.chunks[i] = nullptr;
			}
		}
		DisplayChunk *ch = out.chunks[0];
		LocalVector<BoxId> prev_children;
		if (ch) {
			for (const ChunkItem &it : ch->items) {
				if (it.kind == ChunkItem::CHILD) {
					prev_children.push_back(it.begin);
					if (it.begin < out.chunks.size() && out.chunks[it.begin] && out.chunks[it.begin]->parent_chunk == 0) {
						out.chunks[it.begin]->mounted = false;
					}
				}
			}
			account_chunk_remove(ch);
			ch->reset_content();
		} else {
			ch = memnew(DisplayChunk);
			out.chunks[0] = ch;
			out.structure_changed = true;
		}
		ch->box = 0;
		ch->parent_chunk = INVALID_BOX;
		ch->mounted = true;
		ch->own_outlines = true;

		cur_chunk = ch;
		cur_op_cursor = 0;
		layer_transform = Transform2D();
		layer_stack.clear();
		visible_stack.clear();
		proj_stack.clear();
		outline_ops.clear();
		group_depth = 0;
		real_depth = 0;
		inherited_alpha = 1.0f;
		reflect_depth = 0;
		root_collected_fixed = false;

		const Box &icb = tree.boxes[0];
		const Vector2 viewport(tree.viewport_width > 0.0f ? tree.viewport_width : ctx.viewport_size.x, tree.viewport_height > 0.0f ? tree.viewport_height : ctx.viewport_size.y);
		const Vector2 canvas_size(MAX(viewport.x, tree.document_scroll_size.x), MAX(viewport.y, tree.document_scroll_size.y));

		visible.rect = Rect2(Vector2(), viewport);
		visible.valid = true;
		// A popup in the viewport layer is drawn over what is outside the view, and the view clips nothing then: the page is clipped here
		// (the top layer, painted last, is not, and nor is the box drawn over it).
		const bool layer_clip = tree.layer_active;
		if (layer_clip) {
			RoundedRect view_clip;
			view_clip.rect = Rect2(Vector2(), viewport);
			push_clip(view_clip, INVALID_BOX);
		}
		const bool scrolled = icb.scroll_position() != Vector2();
		if (scrolled) {
			push_layer(0, 1.0f, Transform2D().translated(-icb.scroll_position()));
		}
		const BoxId old_prop = out.prev_propagated_bg_box;
		propagated_bg_box = INVALID_BOX;
		emit_canvas_background(Rect2(Vector2(), canvas_size));
		if (incremental_mode && propagated_bg_box != old_prop) {
			if (old_prop != INVALID_BOX) {
				const BoxId oc = owning_chunk(old_prop);
				if (oc != INVALID_BOX) {
					dirty_self.insert(oc);
				}
			}
			if (propagated_bg_box != INVALID_BOX) {
				const BoxId oc = owning_chunk(propagated_bg_box);
				if (oc != INVALID_BOX) {
					dirty_self.insert(oc);
				}
			}
		}
		out.prev_propagated_bg_box = propagated_bg_box;

		paint_atomic(root_box);
		if (scrolled) {
			emit_simple(PAINT_POP_LAYER, 0);
		}
		// position: fixed boxes do not move with the document.
		const LocalVector<BoxId> &active_fixed = root_collected_fixed ? fixed_list : out.prev_fixed_list;
		if (root_collected_fixed) {
			out.prev_fixed_list = fixed_list;
		}
		for (uint32_t i = 0; i < active_fixed.size(); i++) {
			paint_atomic(active_fixed[i]);
		}
		Rect2 page_visible = visible.rect;
		if (layer_clip) {
			emit_simple(PAINT_POP_CLIP, INVALID_BOX);
			page_visible = visible.rect;
			visible.rect = visible.rect.merge(tree.layer_rect); // what the layer shows is not only what the view does
		}
		// The top layer, back to front, above everything: an element and its ::backdrop box behind it. Each is its own
		// stacking context, outside its ancestors' clips, transforms and opacity.
		for (const LayoutTree::TopLayerEntry &e : tree.top_layer) {
			const BoxId ids[2] = { e.backdrop, e.box };
			for (BoxId id : ids) {
				if (id == INVALID_BOX) {
					continue;
				}
				const ComputedStyle *ts = style(id);
				const bool scrolls = scrolled && ts && ts->position != POSITION_FIXED;
				// What stays in the view is cut off at its edge, as it is when the view clips: only the viewport layer goes past it.
				const bool cut = layer_clip && !(dom && tree.in_viewport_layer(*dom, id));
				if (cut) {
					RoundedRect view_clip;
					view_clip.rect = Rect2(Vector2(), viewport);
					push_clip(view_clip, INVALID_BOX);
				}
				if (scrolls) {
					push_layer(0, 1.0f, Transform2D().translated(-icb.scroll_position()));
				}
				paint_atomic(id);
				if (scrolls) {
					emit_simple(PAINT_POP_LAYER, 0);
				}
				if (cut) {
					emit_simple(PAINT_POP_CLIP, INVALID_BOX);
				}
			}
		}
		visible.rect = page_visible;
		if (layer_clip) {
			RoundedRect view_clip;
			view_clip.rect = Rect2(Vector2(), viewport);
			push_clip(view_clip, INVALID_BOX); // the scrollbars are the page's
		}
		const ComputedStyle *root_style = style(root_box);
		const ComputedStyle *viewport_style = root_style && dom && ctx.styles ? ctx.styles->viewport_style(*dom) : root_style; // the root's, or the body's it came from
		if (root_style && viewport_style->specified_overflow_y() != OVERFLOW_HIDDEN && viewport_style->specified_overflow_y() != OVERFLOW_CLIP && !emit_scrollbars(0)) {
			emit_scrollbar_thumbs(Rect2(Vector2(), viewport), tree.document_scroll_size, icb.scroll_offset, true, viewport_style->specified_overflow_x() != OVERFLOW_HIDDEN && viewport_style->specified_overflow_x() != OVERFLOW_CLIP, root_style->direction == DIRECTION_RTL);
		}
		if (layer_clip) {
			emit_simple(PAINT_POP_CLIP, INVALID_BOX);
		}
		flush_cur_ops();
		ch->subtree_ops += ch->ops.size();
		cur_chunk = nullptr;
		cur_op_cursor = 0;

		note_child_chunks(ch, 0, prev_children);

		const uint64_t ver = out.next_chunk_version++;
		ch->version = ver;
		ch->subtree_version = ver;
		account_chunk_add(ch);
		out.changed_chunks.push_back(0);
		stats_chunks_rebuilt++;
		stats_ops_rebuilt += ch->ops.size();
	}

	uint32_t chunk_depth(BoxId p_id) const {
		uint32_t d = 0;
		for (BoxId a = p_id; a != INVALID_BOX && a != 0;) {
			if (a >= out.chunks.size() || !out.chunks[a]) {
				break;
			}
			a = out.chunks[a]->parent_chunk;
			if (++d > 4096) {
				break;
			}
		}
		return d;
	}

	void bubble_ops_and_version(BoxId p_from, int64_t p_ops_delta, uint64_t p_ver) {
		for (BoxId a = p_from; a != INVALID_BOX;) {
			if (a >= out.chunks.size() || !out.chunks[a]) {
				break;
			}
			DisplayChunk *ac = out.chunks[a];
			ac->subtree_ops = (uint32_t)((int64_t)ac->subtree_ops + p_ops_delta);
			ac->subtree_version = p_ver;
			if (a == 0) {
				break;
			}
			a = ac->parent_chunk;
		}
	}

	void rebuild_chunk_in_place(BoxId p_id) {
		if (p_id == 0) {
			dirty_subtree.erase(0);
			dirty_self.erase(0);
			build_root_chunk();
			return;
		}
		if (p_id >= out.chunks.size() || !out.chunks[p_id] || !out.chunks[p_id]->mounted) {
			dirty_subtree.erase(p_id);
			dirty_self.erase(p_id);
			return;
		}
		DisplayChunk *ch = out.chunks[p_id];
		if (chunk_env_stale(ch)) {
			abort_incremental(PAINT_REBUILD_ENV_UNKNOWN); // its environment is not known (the chunks above it were kept for another): the caller records the whole list
			return;
		}
		const BoxId parent_id = ch->parent_chunk;
		const ChunkEnv env = ch->env;
		const uint32_t old_subtree_ops = ch->subtree_ops;
		const Vector<PaintOp> old_escaped_outlines = ch->escaped_outlines;
		const bool old_had_backdrop = ch->had_backdrop_desc;

		layer_transform = env.layer_transform;
		visible.rect = env.visible_rect;
		visible.valid = env.visible_valid;
		inherited_alpha = env.inherited_alpha;
		group_depth = env.group_depth;
		real_depth = env.real_depth;
		layer_stack.clear();
		visible_stack.clear();
		proj_stack.clear();
		outline_ops.clear();
		reflect_depth = 0;
		root_collected_fixed = false;

		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		const bool skip_now = b.position_hidden ||
				(cull_on && visible.valid && p_id != root_box && cull_plain[p_id] && !visible.rect.grow(VISIBLE_MARGIN).intersects(cull_extent[p_id])) ||
				(st && st->used_content_visibility() == CONTENT_VISIBILITY_AUTO && visible.valid && !visible.rect.grow(VISIBLE_MARGIN).intersects(b.border_rect)) ||
				(st && transform_is_participant(tree, p_id));

		const bool saved_force = force_subtree_rebuild;
		if (dirty_subtree.has(p_id)) {
			force_subtree_rebuild = true;
		}
		dirty_subtree.erase(p_id);
		dirty_self.erase(p_id);

		if (skip_now) {
			LocalVector<BoxId> prev_children;
			for (const ChunkItem &it : ch->items) {
				if (it.kind == ChunkItem::CHILD) {
					prev_children.push_back(it.begin);
				}
			}
			account_chunk_remove(ch);
			ch->reset_content();
			ch->box = p_id;
			ch->parent_chunk = parent_id;
			ch->env = env;
			ch->env_serial = build_clock;
			ch->env_moved_serial = 0;
			ch->mounted = true;
			for (BoxId cid : prev_children) {
				if (cid < out.chunks.size() && out.chunks[cid] && out.chunks[cid]->parent_chunk == p_id) {
					unmount_chunk_subtree(cid);
					out.structure_changed = true;
				}
			}
			const uint64_t ver = out.next_chunk_version++;
			ch->version = ver;
			ch->subtree_version = ver;
			account_chunk_add(ch);
			out.changed_chunks.push_back(p_id);
			stats_chunks_rebuilt++;
		} else {
			build_chunk_for_box(p_id, parent_id, env);
		}
		force_subtree_rebuild = saved_force;

		const int64_t ops_delta = (int64_t)ch->subtree_ops - (int64_t)old_subtree_ops;
		bubble_ops_and_version(parent_id, ops_delta, ch->subtree_version);
		// What the chunk reads now is added to what the chunks above it hold of what is below them (it only grows, until they are built again).
		for (BoxId a = parent_id; a != INVALID_BOX;) {
			if (a >= out.chunks.size() || !out.chunks[a]) {
				break;
			}
			DisplayChunk *ac = out.chunks[a];
			propagate_child_flags_to_parent(ch, ac);
			if (cull_on && p_id < cull_plain.size() && cull_plain[p_id]) {
				ac->sub_can_cull = true;
				ac->sub_cull_bounds = ac->sub_has_cull_bounds ? ac->sub_cull_bounds.merge(cull_extent[p_id]) : cull_extent[p_id];
				ac->sub_has_cull_bounds = true;
			}
			if (a == 0) {
				break;
			}
			a = ac->parent_chunk;
		}

		if (!ch->own_outlines && !outline_lists_equal(old_escaped_outlines, ch->escaped_outlines)) {
			for (BoxId a = parent_id; a != INVALID_BOX;) {
				if (a >= out.chunks.size() || !out.chunks[a]) {
					break;
				}
				follow_up_dirty_self.insert(a);
				if (out.chunks[a]->own_outlines || a == 0) {
					break;
				}
				a = out.chunks[a]->parent_chunk;
			}
		}
		if (ch->had_backdrop_desc != old_had_backdrop) {
			for (BoxId a = parent_id; a != INVALID_BOX;) {
				if (a >= out.chunks.size() || !out.chunks[a]) {
					break;
				}
				if (out.chunks[a]->sensitive_to_desc_backdrop) {
					follow_up_dirty_self.insert(a);
				}
				if (a == 0) {
					break;
				}
				a = out.chunks[a]->parent_chunk;
			}
		}
		if (p_id == root_box && root_collected_fixed) {
			bool same_fixed = (fixed_list.size() == out.prev_fixed_list.size());
			for (uint32_t i = 0; same_fixed && i < fixed_list.size(); i++) {
				if (fixed_list[i] != out.prev_fixed_list[i]) {
					same_fixed = false;
				}
			}
			if (!same_fixed) {
				out.prev_fixed_list = fixed_list;
				follow_up_dirty_self.insert(0);
			}
		}
	}

	bool same_top_layer() const {
		if (out.prev_top_layer.size() != tree.top_layer.size() * 2) {
			return false;
		}
		for (uint32_t i = 0; i < tree.top_layer.size(); i++) {
			if (out.prev_top_layer[i * 2] != tree.top_layer[i].backdrop || out.prev_top_layer[i * 2 + 1] != tree.top_layer[i].box) {
				return false;
			}
		}
		return true;
	}

	void record_top_layer() {
		out.prev_top_layer.clear();
		out.prev_top_layer.reserve(tree.top_layer.size() * 2);
		for (const LayoutTree::TopLayerEntry &e : tree.top_layer) {
			out.prev_top_layer.push_back(e.backdrop);
			out.prev_top_layer.push_back(e.box);
		}
	}

	// An element whose transform alone changed (Node::paint_moved_only) and whose chunk is a leaf box in one plain layer: the new matrix goes into
	// op 0 and nothing else of the chunk is recorded again (task 577). The box is built as it was, so every op but that one is what a new record
	// would give, with these cases left to the record: ops that read the layer's matrix (text, an svg or a gradient raster, a filter, a path clip),
	// the visible rectangle (tiles of a shader image, content-visibility: auto, culling), a 3D context, and a layer that comes or goes.
	// Returns false, with nothing changed, when it does not hold.
	bool moved_chunk_patchable(BoxId p_id, Transform2D &r_xform) const {
		if (p_id == INVALID_BOX || p_id == 0 || p_id == root_box || p_id >= out.chunks.size() || p_id >= tree.boxes.size()) {
			return false;
		}
		const bool old_rule = pc && pc->test_old_moved_patch;
		const DisplayChunk *ch = out.chunks[p_id];
		const Box &b = box(p_id);
		const ComputedStyle *st = b.style;
		if (!ch || !st || !ch->mounted || ch->box != p_id || chunk_env_stale(ch) || b.type == BOX_TEXT || b.anonymous || b.pseudo != PSEUDO_ELEMENT_NONE || b.position_hidden) {
			return false;
		}
		// An element with content in it (task 724, DL-7): its own chunk holds the ops of what is in it, and the chunks below it hold the rest. They
		// stay as they are when nothing in them reads what the move changes, which is asked of the chunk below (what_moves_reads_nothing()).
		const bool has_content = b.first_child != INVALID_BOX || ch->child_chunk_count != 0;
		if (old_rule && has_content) {
			return false;
		}
		if (ch->uses_time || ch->uses_pointer || ch->has_shaders || ch->has_styleboxes || ch->has_shader_pictures || ch->has_shader_image_vis || ch->had_backdrop_desc || ch->sensitive_to_desc_geometry || ch->had_escaped_children || ch->had_fixed_descendant || ch->was_fixed || ch->was_top_layer || ch->was_3d_context || ch->was_3d_participant || !ch->escaped_outlines.is_empty()) {
			return false;
		}
		if (st->used_content_visibility() != CONTENT_VISIBILITY_VISIBLE || st->opacity != 1.0f || !st->effects().backdrop_filter.is_empty() || !st->has_transform()) {
			return false;
		}
		if (ch->ops.size() < 2 || ch->ops[0].type != PAINT_PUSH_LAYER || ch->ops[ch->ops.size() - 1].type != PAINT_POP_LAYER) {
			return false;
		}
		int layers = 0;
		bool silhouettes = false;
		bool only_simple_ops = true; // boxes, pictures and clips: what drew a leaf, which reads the matrix of the layer in no way
		for (uint32_t i = 0; i < ch->ops.size(); i++) {
			const PaintOp &op = ch->ops[i];
			switch (op.type) {
				case PAINT_PUSH_LAYER:
					layers++;
					break;
				case PAINT_IMAGE:
					silhouettes = silhouettes || op.silhouette;
					break;
				case PAINT_POP_LAYER:
				case PAINT_POP_CLIP:
				case PAINT_BOX:
					break;
				case PAINT_PUSH_CLIP:
					if (op.force_mask || op.x().polygon_index >= 0) {
						return false;
					}
					break;
				default:
					if (old_rule) {
						return false;
					}
					only_simple_ops = false; // text, gradients, shadows and the like: they read the class of the matrix (linear_class_same())
					break;
			}
			if (op.x().filter_index >= 0 || op.x().mask_index >= 0 || op.x().viewport_index >= 0) {
				return false;
			}
		}
		const PaintOp &push = ch->ops[0];
		if (layers != 1 || push.x().opacity != 1.0f || push.group_opacity || push.resource_index >= 0) {
			return false;
		}
		if (transform_is_participant(tree, p_id) || transform_is_context_root(tree, p_id) || parent_has_perspective(p_id)) {
			return false;
		}
		bool has_xf = false;
		const Matrix4 xf = transform_box_matrix(tree, p_id, &has_xf);
		if (!has_xf || (st->transform3d().backface_hidden && transform_plane_is_backface(xf)) || !xf.is_affine_2d()) {
			return false;
		}
		const Transform2D xf2d = xf.to_transform_2d();
		if (xf2d == Transform2D()) {
			return false; // the layer goes
		}
		if (!st->effects().filter.is_empty()) {
			// A `filter` that came out as no layer of its own is a chain of drop-shadows of an <img>, drawn as shifted silhouettes of its picture
			// (plan_img_shadows(), task 548). That plan holds only under a pure translation, so the new matrix must be one as well; any other
			// filter in a layer is not in this chunk (an op with a filter, mask, viewport or material is refused above).
			const Transform2D t = ch->env.layer_transform * xf2d;
			if (!silhouettes || !Math::is_equal_approx(t.columns[0].x, (real_t)1.0, (real_t)0.0001) || Math::abs(t.columns[0].y) > 0.0001f || Math::abs(t.columns[1].x) > 0.0001f || !Math::is_equal_approx(t.columns[1].y, (real_t)1.0, (real_t)0.0001)) {
				return false;
			}
		}
		if (only_simple_ops && !has_content) {
			if (raster_factor_of(ch->env.layer_transform * push.x().transform) != raster_factor_of(ch->env.layer_transform * xf2d)) {
				return false; // what is drawn at the scale of its layers is drawn at another
			}
		} else if (!what_moves_reads_nothing(ch, push.x().transform, xf2d)) {
			return false;
		}
		for (BoxId a = ch->parent_chunk; a != INVALID_BOX;) {
			if (a >= out.chunks.size() || !out.chunks[a]) {
				return false;
			}
			if (out.chunks[a]->sensitive_to_desc_geometry) {
				return false;
			}
			if (a == 0) {
				break;
			}
			a = out.chunks[a]->parent_chunk;
		}
		r_xform = xf2d;
		return true;
	}

	// What a chunk holds inside its own layer, when the layer's matrix goes from p_was to p_now: the ops and the chunks below, built for the
	// layers around the chunk and the layer, are what a build for the new matrix would make when can_reuse_chunk_from() says so of the place inside
	// the layer (the class of the matrix, the part of the page that can be seen in it, the culling). The place inside a layer is the chunk's own
	// environment moved by the layer, as push_layer() does it: a translation moves the visible rectangle, anything else ends it.
	bool what_moves_reads_nothing(const DisplayChunk *p_c, const Transform2D &p_was, const Transform2D &p_now) const {
		if (p_c->sub_reads_linear_exact || p_c->sub_vis_unsafe || p_c->uses_pointer) {
			return false;
		}
		const auto inside = [&](const Transform2D &p_layer) {
			ChunkEnv e = p_c->env;
			e.layer_transform = p_c->env.layer_transform * p_layer;
			if (e.visible_valid) {
				if (p_layer.columns[0] == Vector2(1, 0) && p_layer.columns[1] == Vector2(0, 1)) {
					e.visible_rect.position -= p_layer.columns[2];
				} else {
					e.visible_valid = false;
				}
			}
			return e;
		};
		return can_reuse_chunk_from(p_c, inside(p_was), inside(p_now));
	}

	static uint64_t color_sig(const Color &p_c) {
		return (uint64_t)p_c.to_rgba32();
	}

	void note_fx_sig(BoxId p_box, uint64_t p_value) {
		HashMap<BoxId, uint64_t>::Iterator it = fx_sig.find(p_box);
		if (it) {
			it->value = sig_mix(it->value, p_value);
		} else {
			fx_sig.insert(p_box, sig_mix(0x51C0DEULL, p_value));
		}
	}

	// A signature of what each text box shows of the typewriter, the text effects, find and the touch selection: everything the painting of
	// the box reads from them, and nothing that moves without changing what is drawn (the time of an effect that has settled, a typewriter
	// that has finished).
	void compute_fx_state() {
		fx_sig.clear();
		fx_nonplain.clear();
		fx_plain_hash = 0;
		static uint64_t script_nonce = 0;
		if (ctx.text_fx) {
			const TextFxFrame &frame = *ctx.text_fx;
			LocalVector<uint64_t> root_sig;
			LocalVector<uint8_t> root_moves;
			root_sig.resize(frame.roots.size());
			root_moves.resize(frame.roots.size());
			for (int i = 0; i < frame.roots.size(); i++) {
				const TextFxRoot &r = frame.roots[i];
				uint64_t h = sig_mix(0x7F0ULL, (uint64_t)r.typewriter);
				h = sig_mix(h, (uint64_t)r.revealed);
				h = sig_mix(h, (uint64_t)r.char_count);
				h = sig_mix(h, (uint64_t)r.word_count);
				for (const Vector2i &run : r.runs) {
					h = sig_mix(h, (uint64_t)(uint32_t)run.x | ((uint64_t)(uint32_t)run.y << 32));
				}
				root_moves[i] = 0;
				if (r.program.is_valid()) {
					root_moves[i] = 1;
					h = sig_mix(h, (uint64_t)r.program->source.hash());
					if (r.program->has_script) {
						h = sig_mix(h, ++script_nonce); // a script effect may read anything: it is run again whenever the list is built
					} else if (r.program->uses_elapsed) {
						h = sig_mix(h, r.settled ? 1ULL : (2ULL + (sig_float(r.elapsed) << 2)));
					}
				}
				root_sig[i] = h;
			}
			for (const KeyValue<BoxId, TextFxBox> &kv : frame.boxes) {
				uint64_t h = sig_mix(0x7B0ULL, (uint64_t)frame.reduced_motion);
				bool moves = false;
				for (const TextFxBoxLink &link : kv.value.links) {
					if (link.root < 0 || (uint32_t)link.root >= root_sig.size()) {
						continue;
					}
					h = sig_mix(h, root_sig[link.root]);
					h = sig_mix(h, (uint64_t)(uint32_t)link.base_char | ((uint64_t)(uint32_t)link.base_word << 32));
					moves = moves || root_moves[link.root];
				}
				note_fx_sig(kv.key, h);
				if (moves) {
					fx_nonplain.insert(kv.key);
					fx_plain_hash += sig_mix(0xC011ULL, (uint64_t)kv.key);
				}
			}
		}
		// Highlights: where they are, and the colours the page gives them (what the painting of the box reads besides).
		auto note_ranges = [&](const FindHighlights &p_hl, bool p_find) {
			for (const KeyValue<BoxId, Vector<FindRange>> &kv : p_hl.boxes) {
				uint64_t h = p_find ? 0xF1D0ULL : 0x5E1EULL;
				const NodeId element = (dom && kv.key < tree.boxes.size() && box(kv.key).node != INVALID_NODE && dom->is_alive(box(kv.key).node)) ? dom->get(box(kv.key).node).parent : INVALID_NODE;
				for (const FindRange &fr : kv.value) {
					h = sig_mix(h, (uint64_t)(uint32_t)fr.start | ((uint64_t)(uint32_t)fr.end << 32));
					h = sig_mix(h, (uint64_t)fr.current);
					if (p_find) {
						h = sig_mix(h, color_sig(find_match_background(ctx.styles, element, fr.current)));
						Color match_color;
						if (dom && element != INVALID_NODE && find_match_color(*dom, ctx.styles, element, fr.current, match_color)) {
							h = sig_mix(h, color_sig(match_color) | (1ULL << 40));
						}
					} else if (ctx.styles && dom && element != INVALID_NODE) {
						const ComputedStyle *sel = ctx.styles->get_pseudo(element, PSEUDO_ELEMENT_SELECTION);
						h = sig_mix(h, sel ? color_sig(sel->background_color) : 0ULL);
					}
				}
				note_fx_sig(kv.key, h);
			}
		};
		if (ctx.find) {
			note_ranges(*ctx.find, true);
		}
		if (ctx.selection) {
			note_ranges(*ctx.selection, false);
		}
		if (ctx.cull_cache && ctx.cull_cache->fx_hash != fx_plain_hash) {
			ctx.cull_cache->fx_hash = fx_plain_hash;
			cull_cache_was_valid = false; // which boxes are plain changed: the answer kept is not the one to take
		}
	}

	// The text kept for each inline <svg> is good while nothing in it or under it changed. A change to the DOM's content moves the content
	// version (checked where the text is used); a style that differs, whether it came from a rule, a state, an inherited value or an
	// animation, leaves the node on the dirty list (Dom::mark_dirty() lists every node it sets a bit on): so every node on the list, and what
	// it is inside, forgets its text. (The text of an svg that pulled in something from elsewhere in the document is never kept.)
	void sync_svg_texts() {
		if (!pc || !dom || pc->svg_texts.is_empty()) {
			return;
		}
		if (pc->test_ignore_dirty) {
			pc->svg_texts.clear();
			return;
		}
		for (const NodeId nid : dom->get_dirty_nodes()) {
			if (!dom->is_alive(nid) || dom->get(nid).dirty == 0) {
				continue;
			}
			for (NodeId n = nid; n != INVALID_NODE && dom->is_alive(n); n = dom->get(n).parent) {
				pc->svg_texts.erase(n);
			}
		}
	}

	// ---- Task 713: the ops of a few boxes of a chunk, or its scroll offset, set in place ----
	//
	// A chunk of a plain block list holds every row, and a scroller holds its rows and its scroll layer. A paint change to one row, or a scroll
	// step, painted the whole chunk again. The chunk now keeps, for each box its own walk painted, the ops the box emitted (BoxOpsRange), where its
	// content began (ChunkInner) and where its scroll layer and scrollbars are. A change to a box emits that box (and what is below it that the chunk
	// paints) again into a scratch chunk, with the builder in the state it was in there, and when that makes as many ops, no table entry, no
	// outline and no flag the chunk lacks, the new ops go over the old ones. Anything else paints the chunk again as before.

	struct PendingPatch {
		BoxId chunk = INVALID_BOX;
		LocalVector<uint32_t> range_idx; // the ranges of the boxes, in the order of `ops`
		LocalVector<PaintOp> ops; // their new ops, range after range
		bool scroll = false;
		Transform2D scroll_xf;
		LocalVector<PaintOp> bar_ops; // the scrollbars, again
	};
	LocalVector<PendingPatch> pending_patches;
	HashMap<BoxId, LocalVector<BoxId>> patch_boxes; // chunk -> the boxes of it that changed
	LocalVector<BoxId> patch_scrolls; // scroll containers whose scroll offset or scrollbars changed

	static void finish_patch_data(DisplayChunk *p_ch) {
		ChunkPatchData *pd = p_ch->patch;
		if (!pd) {
			return;
		}
		pd->ranges_ok = !pd->ranges_bad && pd->has_inner && !pd->ranges.is_empty() && (p_ch->ops.size() >= patch_min_ops || p_ch->keeps_ranges);
		if (!pd->ranges_ok && pd->scroll_op < 0) {
			recycle_patch_data(pd);
			p_ch->patch = nullptr;
			return;
		}
		if (!pd->ranges_ok) {
			pd->ranges.reset();
		}
	}

	// The first range of each box, and a refusal when a box was painted twice (a range then no longer says where its ops are).
	static bool build_range_index(ChunkPatchData &p_pd) {
		if (p_pd.index_built) {
			return !p_pd.ranges_bad;
		}
		p_pd.index_built = true;
		p_pd.first_range.clear();
		for (uint32_t i = 0; i < p_pd.ranges.size(); i++) {
			BoxOpsRange &r = p_pd.ranges[i];
			r.next_of_box = 0xFFFFFFFFu;
			HashMap<BoxId, uint32_t>::Iterator it = p_pd.first_range.find(r.box);
			if (!it) {
				p_pd.first_range.insert(r.box, i);
				continue;
			}
			uint32_t last = it->value;
			while (true) {
				if (p_pd.ranges[last].kind == r.kind) {
					p_pd.ranges_bad = true; // twice
					return false;
				}
				if (p_pd.ranges[last].next_of_box == 0xFFFFFFFFu) {
					break;
				}
				last = p_pd.ranges[last].next_of_box;
			}
			p_pd.ranges[last].next_of_box = i;
		}
		return true;
	}

	// A flag the scratch chunk set that the chunk does not have: what the box makes now is something the chunk was not built with.
	static bool flags_within(const DisplayChunk &p_scratch, const DisplayChunk &p_ch) {
		return !p_scratch.tables &&
				(!p_scratch.sensitive_to_desc_geometry || p_ch.sensitive_to_desc_geometry) &&
				(!p_scratch.sensitive_to_desc_backdrop || p_ch.sensitive_to_desc_backdrop) &&
				(!p_scratch.had_backdrop_desc || p_ch.had_backdrop_desc) &&
				(!p_scratch.has_shader_image_vis || p_ch.has_shader_image_vis) &&
				(!p_scratch.has_cv_auto_desc || p_ch.has_cv_auto_desc) &&
				(!p_scratch.had_culled_desc || p_ch.had_culled_desc) &&
				(!p_scratch.can_cull_desc || p_ch.can_cull_desc) &&
				(!p_scratch.has_cull_bounds || p_ch.has_cull_bounds) &&
				(!p_scratch.uses_time || p_ch.uses_time) &&
				(!p_scratch.uses_pointer || p_ch.uses_pointer) &&
				(!p_scratch.has_shaders || p_ch.has_shaders) &&
				(!p_scratch.has_styleboxes || p_ch.has_styleboxes) &&
				(!p_scratch.has_shader_pictures || p_ch.has_shader_pictures) &&
				(!p_scratch.reads_alpha || p_ch.reads_alpha) &&
				(!p_scratch.reads_linear_exact || p_ch.reads_linear_exact) &&
				(!p_scratch.vis_inner || p_ch.vis_inner) &&
				(!p_scratch.vis_link_altered || p_ch.vis_link_altered) &&
				(!p_scratch.had_escaped_children || p_ch.had_escaped_children) &&
				(!p_scratch.had_fixed_descendant || p_ch.had_fixed_descendant);
	}

	bool ancestors_sensitive(const DisplayChunk *p_ch) const {
		for (BoxId a = p_ch->parent_chunk; a != INVALID_BOX;) {
			if (a >= out.chunks.size() || !out.chunks[a]) {
				return true;
			}
			if (out.chunks[a]->sensitive_to_desc_geometry || out.chunks[a]->sensitive_to_desc_backdrop) {
				return true;
			}
			if (a == 0) {
				break;
			}
			a = out.chunks[a]->parent_chunk;
		}
		return false;
	}

	// A chunk that can have a box of it, or its scroll offset, set in place: one whose environment is known and whose ops do not read what a
	// change of a box or of the scroll could change besides its own ops.
	bool patch_chunk_usable(const DisplayChunk *p_ch, BoxId p_id) const {
		return p_ch && p_ch->mounted && p_ch->box == p_id && p_id != 0 && p_ch->patch && !chunk_env_stale(p_ch) &&
				!p_ch->was_3d_context && !p_ch->was_3d_participant && !p_ch->was_fixed && !p_ch->was_top_layer && !p_ch->had_escaped_children && !p_ch->had_fixed_descendant &&
				!p_ch->can_cull_desc && !p_ch->has_cull_bounds && !p_ch->has_cv_auto_desc && !p_ch->had_culled_desc && !p_ch->has_shader_image_vis &&
				!p_ch->sensitive_to_desc_geometry && !p_ch->sensitive_to_desc_backdrop && !p_ch->had_backdrop_desc && !p_ch->has_shader_pictures && !ancestors_sensitive(p_ch);
	}

	// Whether a change to p_box, which lies in chunk p_chunk, may be set in place (the rest is checked when the patch is worked out).
	bool box_patch_wanted(BoxId p_box, BoxId p_chunk) const {
		if (!pc || pc->test_no_patch || p_chunk == INVALID_BOX || p_chunk == 0 || p_chunk == p_box || p_box == root_box || p_box >= tree.boxes.size()) {
			return false;
		}
		const DisplayChunk *ch = out.chunks[p_chunk];
		if (!ch || !ch->patch || !ch->patch->ranges_ok) {
			return false;
		}
		const Box &b = box(p_box);
		if (!b.style || b.parent == root_box || b.pseudo != PSEUDO_ELEMENT_NONE || b.node == INVALID_NODE || out.extra_node_chunks.getptr(b.node)) {
			return false;
		}
		return true;
	}

	void note_box_changed(BoxId p_box, BoxId p_chunk) {
		if (box_patch_wanted(p_box, p_chunk)) {
			LocalVector<BoxId> &v = patch_boxes[p_chunk];
			if (!v.has(p_box)) {
				v.push_back(p_box);
			}
		} else {
			dirty_self.insert(p_chunk);
		}
	}

	void note_scroll_changed(BoxId p_box, BoxId p_chunk) {
		if (pc && !pc->test_no_patch && !pc->test_exact_env_only && p_chunk == p_box && p_box != 0 && p_box != root_box && out.chunks[p_chunk] && out.chunks[p_chunk]->patch && out.chunks[p_chunk]->patch->scroll_op >= 0) {
			if (!patch_scrolls.has(p_box)) {
				patch_scrolls.push_back(p_box);
			}
		} else {
			dirty_self.insert(p_chunk);
		}
	}

	void emit_range_kind(BoxId p_box, BoxOpsRange::Kind p_kind) {
		switch (p_kind) {
			case BoxOpsRange::OWN:
				emit_own(p_box);
				break;
			case BoxOpsRange::TEXT:
				emit_text(p_box);
				break;
			case BoxOpsRange::DECOR:
				emit_inline_decor(p_box);
				break;
			case BoxOpsRange::FIRST_LINE:
				emit_first_line_decor(p_box);
				break;
		}
	}

	// The builder as it was where the content of chunk p_ch began, with its scroll layer in (the one it has now).
	void enter_chunk_inner(const DisplayChunk *p_ch, bool p_with_scroll) {
		const ChunkInner &in = p_ch->patch->inner;
		layer_transform = in.layer_transform;
		visible.rect = in.visible_rect;
		visible.valid = in.visible_valid;
		inherited_alpha = in.inherited_alpha;
		group_depth = in.group_depth;
		real_depth = in.real_depth;
		layer_stack.clear();
		visible_stack.clear();
		proj_stack.clear();
		reflect_depth = 0;
		text_shadow_on = false;
		propagated_bg_box = out.prev_propagated_bg_box;
		if (p_with_scroll) {
			const Vector2 sp = box(p_ch->box).scroll_position();
			layer_transform = layer_transform * Transform2D().translated(-sp);
			if (visible.valid) {
				visible.rect.position += sp;
			}
		}
	}

	// Works out what setting the ops of p_boxes of chunk p_chunk in place would put there. False when it cannot be done: the chunk is painted
	// again whole.
	bool eval_box_patch(BoxId p_chunk, const LocalVector<BoxId> &p_boxes, PendingPatch &r_patch) {
		DisplayChunk *ch = out.chunks[p_chunk];
		if (!patch_chunk_usable(ch, p_chunk) || !ch->patch->ranges_ok || !ch->patch->has_inner) {
			return false;
		}
		ChunkPatchData &pd = *ch->patch;
		if (!build_range_index(pd)) {
			return false;
		}
		const Box &cb = box(p_chunk);
		const bool scrolled = clips(p_chunk) && cb.style && cb.style->is_scroll_container() && cb.scroll_position() != Vector2();
		if (scrolled != (pd.scroll_op >= 0)) {
			return false; // the scroll layer comes or goes
		}
		HashSet<BoxId> seen;
		LocalVector<BoxId> stack;
		LocalVector<uint32_t> idx;
		for (BoxId b : p_boxes) {
			if (b >= tree.boxes.size() || skipped_in_flow(b) || is_atomic(b)) {
				return false;
			}
			for (BoxId a = box(b).parent; a != p_chunk; a = box(a).parent) {
				if (a == INVALID_BOX || skipped_in_flow(a) || is_atomic(a)) {
					return false; // painted by a unit of its own (not walked by this chunk)
				}
			}
			stack.push_back(b);
			while (!stack.is_empty()) {
				const BoxId x = stack[stack.size() - 1];
				stack.resize(stack.size() - 1);
				if (seen.has(x)) {
					continue;
				}
				seen.insert(x);
				if (seen.size() > PATCH_MAX_BOXES) {
					return false;
				}
				if (x != b && x < out.chunks.size() && out.chunks[x] && out.chunks[x]->mounted) {
					continue; // a chunk of its own: kept as it is, or painted again by its own change
				}
				const Box &xb = box(x);
				if (x != b && (skipped_in_flow(x) || is_atomic(x))) {
					return false;
				}
				if (xb.top_layer || xb.position_hidden || xb.contents_skipped || xb.has_border_override || (xb.style && xb.style->border_collapse)) {
					return false;
				}
				HashMap<BoxId, uint32_t>::Iterator it = pd.first_range.find(x);
				if (!it && xb.type != BOX_LINE_BREAK) {
					return false; // a box the chunk's walk did not see
				}
				for (uint32_t r = it ? it->value : 0xFFFFFFFFu; r != 0xFFFFFFFFu; r = pd.ranges[r].next_of_box) {
					if (pd.ranges[r].outline) {
						return false;
					}
					idx.push_back(r);
				}
				for (BoxId c = xb.first_child; c != INVALID_BOX; c = box(c).next_sibling) {
					stack.push_back(c);
				}
			}
		}
		if (idx.is_empty()) {
			r_patch.chunk = p_chunk;
			return true; // nothing the chunk paints of these boxes
		}
		DisplayChunk scratch;
		DisplayChunk *saved_chunk = cur_chunk;
		const uint32_t saved_cursor = cur_op_cursor;
		Vector<PaintOp> saved_outlines = outline_ops;
		outline_ops.clear();
		cur_chunk = &scratch;
		enter_chunk_inner(ch, scrolled);
		bool ok = true;
		for (uint32_t r : idx) {
			const BoxOpsRange &range = pd.ranges[r];
			const uint32_t before = scratch.ops.size();
			emit_range_kind(range.box, range.kind);
			if (scratch.ops.size() - before != range.end - range.begin || !outline_ops.is_empty() || incremental_abort) {
				ok = false;
				break;
			}
		}
		ok = ok && flags_within(scratch, *ch);
		cur_chunk = saved_chunk;
		cur_op_cursor = saved_cursor;
		outline_ops = saved_outlines;
		if (!ok) {
			return false;
		}
		r_patch.chunk = p_chunk;
		r_patch.range_idx = idx;
		r_patch.ops = scratch.ops;
		return true;
	}

	// The scroll layer and the scrollbars of the scroll container p_chunk, as they are now. False: the chunk is painted again whole.
	bool eval_scroll_patch(BoxId p_chunk, PendingPatch &r_patch) {
		DisplayChunk *ch = out.chunks[p_chunk];
		if (!patch_chunk_usable(ch, p_chunk) || !ch->patch->has_inner) {
			return false;
		}
		ChunkPatchData &pd = *ch->patch;
		const Box &b = box(p_chunk);
		const ComputedStyle *st = b.style;
		if (pd.scroll_op < 0 || (uint32_t)pd.scroll_op >= ch->ops.size() || ch->ops[pd.scroll_op].type != PAINT_PUSH_LAYER || pd.bars_end > ch->ops.size() || pd.bars_begin > pd.bars_end) {
			return false;
		}
		if (p_chunk == root_box || !st || !clips(p_chunk) || !st->is_scroll_container() || b.scroll_position() == Vector2()) {
			return false; // the layer comes or goes (the document's own scroll is the wrapper chunk's)
		}
		if (ch->sub_vis_unsafe || ch->sub_can_cull) {
			return false; // something below reads the visible part of the page, which the scroll moves
		}
		// The chunks below it are kept as a scroll that moves them by a translation keeps them (can_reuse_chunk()): the ones that hold chunks of their own and
		// are not plain are not.
		LocalVector<BoxId> stack;
		stack.push_back(p_chunk);
		uint32_t visited = 0;
		while (!stack.is_empty()) {
			const BoxId id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const DisplayChunk *dc = out.chunks[id];
			for (const ChunkItem &it : dc->items) {
				if (it.kind != ChunkItem::CHILD) {
					continue;
				}
				const BoxId cid = it.begin;
				if (cid >= out.chunks.size() || !out.chunks[cid] || !out.chunks[cid]->mounted || out.chunks[cid]->parent_chunk != id) {
					continue;
				}
				const DisplayChunk *cc = out.chunks[cid];
				if (++visited > 4096 || (cc->child_chunk_count > 0 && (cc->was_3d_context || cc->was_3d_participant || cc->was_fixed || cc->was_top_layer || cc->had_escaped_children || cc->had_fixed_descendant))) {
					return false;
				}
				if (cc->child_chunk_count > 0) {
					stack.push_back(cid);
				}
			}
		}
		DisplayChunk scratch;
		DisplayChunk *saved_chunk = cur_chunk;
		const uint32_t saved_cursor = cur_op_cursor;
		Vector<PaintOp> saved_outlines = outline_ops;
		outline_ops.clear();
		cur_chunk = &scratch;
		enter_chunk_inner(ch, false);
		const RoundedRect padding = inset_shape(make_border_shape(b, *st), b.border);
		emit_scroll_furniture(p_chunk, b, *st, padding.rect);
		bool ok = scratch.ops.size() == pd.bars_end - pd.bars_begin && outline_ops.is_empty() && !incremental_abort && flags_within(scratch, *ch);
		cur_chunk = saved_chunk;
		cur_op_cursor = saved_cursor;
		outline_ops = saved_outlines;
		if (!ok) {
			return false;
		}
		r_patch.chunk = p_chunk;
		r_patch.scroll = true;
		r_patch.scroll_xf = Transform2D().translated(-b.scroll_position());
		r_patch.bar_ops = scratch.ops;
		return true;
	}

	// Works out the patches the marks of this build asked for: a chunk whose patch cannot be made is painted again whole.
	void evaluate_patches() {
		pending_patches.clear();
		LocalVector<BoxId> chunks;
		for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : patch_boxes) {
			chunks.push_back(kv.key);
		}
		for (BoxId sb : patch_scrolls) {
			if (!patch_boxes.has(sb)) {
				chunks.push_back(sb);
			}
		}
		for (BoxId c : chunks) {
			if (dirty_self.has(c) || dirty_subtree.has(c)) {
				continue;
			}
			PendingPatch pp;
			pp.chunk = c;
			bool ok = true;
			if (const LocalVector<BoxId> *bs = patch_boxes.getptr(c)) {
				ok = eval_box_patch(c, *bs, pp);
			}
			if (ok && patch_scrolls.has(c)) {
				PendingPatch sp;
				ok = eval_scroll_patch(c, sp);
				if (ok) {
					pp.scroll = true;
					pp.scroll_xf = sp.scroll_xf;
					pp.bar_ops = sp.bar_ops;
				}
			}
			if (ok) {
				pending_patches.push_back(pp);
			} else {
				dirty_self.insert(c);
			}
		}
		patch_boxes.clear();
		patch_scrolls.clear();
	}

	// Puts the patches in the chunks that are not painted again whole.
	void commit_patches() {
		for (const PendingPatch &pp : pending_patches) {
			if (dirty_self.has(pp.chunk) || dirty_subtree.has(pp.chunk)) {
				continue; // painted again, which gives the same ops
			}
			DisplayChunk *ch = out.chunks[pp.chunk];
			if (!ch || !ch->mounted || !ch->patch) {
				continue;
			}
			ChunkPatchData &pd = *ch->patch;
			uint32_t at = 0;
			uint32_t emitted = 0;
			for (uint32_t r : pp.range_idx) {
				const BoxOpsRange &range = pd.ranges[r];
				for (uint32_t i = range.begin; i < range.end; i++) {
					ch->ops[i] = pp.ops[at++];
					emitted++;
				}
			}
			if (pp.scroll) {
				ch->ops[pd.scroll_op].xw().transform = pp.scroll_xf;
				ch->ops[pd.scroll_op].paint_hash = 0;
				for (uint32_t i = 0; i < pp.bar_ops.size(); i++) {
					ch->ops[pd.bars_begin + i] = pp.bar_ops[i];
				}
				emitted += 1 + pp.bar_ops.size();
				stats_scroll_patches++;
			}
			if (pp.range_idx.size() > 0) {
				stats_box_patches++;
			}
			if (emitted == 0 && !pp.scroll) {
				continue;
			}
			const uint64_t ver = out.next_chunk_version++;
			ch->version = ver;
			ch->subtree_version = ver;
			out.changed_chunks.push_back(pp.chunk);
			bubble_ops_and_version(ch->parent_chunk, 0, ver);
			stats_ops_patched += emitted;
		}
		pending_patches.clear();
	}

	// ---- The incremental build (task 397), as the steps its comments number. Each step that can give up returns why (PaintRebuildReason,
	// paint_rebuild.h); try_incremental_build() counts the answer, so every way out of the incremental build is one named reason. ----

	void abort_incremental(PaintRebuildReason p_why) {
		incremental_abort = true;
		abort_reason = p_why;
	}

	// Whether the last list can be patched at all, before anything is looked at: PAINT_REBUILD_NONE, or the reason it cannot.
	PaintRebuildReason incremental_blocker() const {
		if (!out.chunks_valid || out.chunks.is_empty() || !out.chunks[0]) {
			return PAINT_REBUILD_NO_LIST;
		}
		if (!pc || !pc->enabled || !dom || tree.boxes.size() < 2) {
			return PAINT_REBUILD_CACHE_OFF;
		}
		if (tree.damage.full) {
			return PAINT_REBUILD_FULL_DAMAGE;
		}
		if (pc->epoch != cache_epoch) {
			return PAINT_REBUILD_EPOCH_CHANGED;
		}
		if (ctx.font_size_animating && !ctx.font_size_animating->is_empty()) {
			return PAINT_REBUILD_FONT_SIZE_ANIMATING;
		}
		if (out.has_shader_pictures) {
			return PAINT_REBUILD_SHADER_PICTURES;
		}
		if (root_box != out.prev_root_box) {
			return PAINT_REBUILD_ROOT_CHANGED;
		}
		if (!same_top_layer()) {
			return PAINT_REBUILD_TOP_LAYER_CHANGED;
		}
		if (tree.layer_active != out.prev_layer_active) {
			return PAINT_REBUILD_LAYER_ACTIVE_CHANGED;
		}
		if (cull_should_run() != out.prev_cull_on) {
			return PAINT_REBUILD_CULL_CHANGED;
		}
		return PAINT_REBUILD_NONE;
	}

	// What the steps below share (they were locals of one function).
	PaintRebuildReason abort_reason = PAINT_REBUILD_NONE; // why incremental_abort was set
	bool pointer_moved = false; // the pointer moved under a shader that reads it (step 4d, task 711)
	bool want_cull = false; // culling is to be on for this build
	NodeId cur_focus_node = INVALID_NODE;
	LocalVector<BoxId> touched_boxes;
	HashSet<BoxId> touched_set;
	LocalVector<BoxId> moved_candidates; // the elements whose transform alone changed: decided once everything that marks a chunk has
	struct MovedPatch {
		BoxId box;
		Transform2D xform;
	};
	LocalVector<MovedPatch> moved_patches;
	struct WorkItem {
		BoxId id;
		uint32_t depth;
		bool operator<(const WorkItem &p_o) const { return depth < p_o.depth; }
	};

	// Sync chunks[] and sc_memo[] sizes if incremental layout added boxes.
	void sync_chunk_tables() {
		if (out.chunks.size() < tree.boxes.size()) {
			const uint32_t old_sz = out.chunks.size();
			out.chunks.resize(tree.boxes.size());
			for (uint32_t i = old_sz; i < out.chunks.size(); i++) {
				out.chunks[i] = nullptr;
			}
		} else if (out.chunks.size() > tree.boxes.size()) {
			for (uint32_t i = tree.boxes.size(); i < out.chunks.size(); i++) {
				if (out.chunks[i]) {
					account_chunk_remove(out.chunks[i]);
					memdelete(out.chunks[i]);
				}
			}
			out.chunks.resize(tree.boxes.size());
		}
		if (sc_memo.size() < tree.boxes.size()) {
			const uint32_t old_sz = sc_memo.size();
			sc_memo.resize(tree.boxes.size());
			for (uint32_t i = old_sz; i < sc_memo.size(); i++) {
				sc_memo[i] = 0;
			}
		} else if (sc_memo.size() > tree.boxes.size()) {
			sc_memo.resize(tree.boxes.size());
		}
	}

	// Nothing is dirty yet.
	void begin_incremental_pass() {
		dirty_subtree.clear();
		dirty_self.clear();
		follow_up_dirty_self.clear();
		escaped_ancestors.clear();
		fixed_ancestors.clear();
		patch_boxes.clear();
		patch_scrolls.clear();
		pending_patches.clear();
		touched_boxes.clear();
		touched_set.clear();
		moved_candidates.clear();
		moved_patches.clear();
	}

	void note_touched(BoxId p_b) {
		if (p_b != INVALID_BOX && p_b < tree.boxes.size() && !touched_set.has(p_b)) {
			touched_set.insert(p_b);
			touched_boxes.push_back(p_b);
			sc_memo[p_b] = 0;
		}
	}

	// Step 1: what the layout changed (and what a resize changes).
	PaintRebuildReason mark_layout_damage() {
		// The canvas is as big as the viewport, and so is the part that can be seen: the root's own ops (the canvas background) and what the
		// chunks below read of the visible rectangle (can_reuse_chunk()) are the builds that a resize changes.
		if (pc->prev_viewport_key != viewport_now() || pc->prev_viewport_key == 0xFFFFFFFF) {
			dirty_self.insert(0);
		}
		// 1. LayoutTree::damage (skipped when test_ignore_sig is set, so geometry test checks can fail).
		if (!pc->test_ignore_sig) {
			if (tree.damage.document_scroll_changed) {
				dirty_self.insert(0);
			}
			for (BoxId b : tree.damage.subtree_boxes) {
				if (b >= tree.boxes.size()) {
					continue;
				}
				if (b == 0) {
					return PAINT_REBUILD_ROOT_DAMAGED;
				}
				// Reset sc_memo for boxes in this rebuilt subtree (bounded; huge subtrees fall back cleanly).
				{
					LocalVector<BoxId> st;
					st.push_back(b);
					int limit = 2048;
					while (!st.is_empty()) {
						if (--limit <= 0) {
							return PAINT_REBUILD_DAMAGE_TOO_LARGE;
						}
						const BoxId id = st[st.size() - 1];
						st.resize(st.size() - 1);
						sc_memo[id] = 0;
						drop_scan_of(id); // (what was kept of the subtree of a box that is laid out again, task 712)
						for (BoxId c = box(id).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
							st.push_back(c);
						}
					}
				}
				drop_scans_above(b, true);
				note_touched(b);
				if (b < out.chunks.size() && out.chunks[b] && out.chunks[b]->mounted) {
					dirty_subtree.insert(b);
				} else {
					const BoxId oc = owning_chunk(b);
					if (oc != INVALID_BOX) {
						if (out.chunks[oc]->child_chunk_count == 0) {
							dirty_subtree.insert(oc);
						} else {
							dirty_self.insert(oc);
							LocalVector<BoxId> st;
							for (BoxId c = box(b).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
								st.push_back(c);
							}
							while (!st.is_empty()) {
								const BoxId id = st[st.size() - 1];
								st.resize(st.size() - 1);
								if (id < out.chunks.size() && out.chunks[id] && out.chunks[id]->mounted) {
									dirty_subtree.insert(id);
									continue;
								}
								for (BoxId c = box(id).first_child; c != INVALID_BOX; c = box(c).next_sibling) {
									st.push_back(c);
								}
							}
						}
					}
				}
			}
			for (BoxId b : tree.damage.self_boxes) {
				if (b >= tree.boxes.size()) {
					continue;
				}
				if (b == 0) {
					dirty_self.insert(0);
					continue;
				}
				note_touched(b);
				drop_scans_above(b, true);
				const BoxId oc = owning_chunk(b);
				if (oc != INVALID_BOX) {
					dirty_self.insert(oc); // (a box that layout changed: what is under it may not be what the chunk's ranges describe)
				}
			}
		}

		return PAINT_REBUILD_NONE;
	}

	void mark_paint_box(BoxId p_b, bool p_patchable = false) {
		if (p_b == INVALID_BOX || p_b >= tree.boxes.size()) {
			return;
		}
		note_touched(p_b);
		if (p_b == root_box || box(p_b).parent == root_box) {
			dirty_self.insert(0);
		}
		const BoxId oc = owning_chunk(p_b);
		if (oc != INVALID_BOX) {
			if (p_patchable) {
				note_box_changed(p_b, oc);
			} else {
				dirty_self.insert(oc);
			}
		}
		if (box(p_b).style && box(p_b).style->border_collapse) {
			BoxId a = box(p_b).parent;
			for (int step = 0; step < 4 && a != INVALID_BOX; step++, a = box(a).parent) {
				if (box(a).has_border_override) {
					const BoxId toc = owning_chunk(a);
					if (toc != INVALID_BOX) {
						dirty_self.insert(toc);
					}
					break;
				}
			}
		}
	}

	// Step 2: the DOM's paint-self dirty nodes (skipped when test_ignore_dirty is set, so dirty-bit test checks can fail).
	void mark_dom_dirty() {
		// A node whose transform alone changed (Dom::mark_paint_moved()) may need no record of its chunk at all (moved_chunk_patchable()).
		const bool allow_moved_patch = (!want_cull || !pc->test_old_moved_patch) && !pc->test_ignore_dirty;
		if (!pc->test_ignore_dirty) {
			static const StringName svg_tag = StringName("svg");
			static const StringName select_tag = StringName("select");
			static const StringName textarea_tag = StringName("textarea");
			for (NodeId nid : dom->get_dirty_nodes()) {
				if (!dom->is_alive(nid)) {
					continue;
				}
				const Node &n = dom->get(nid);
				if (!((n.dirty & DIRTY_PAINT) && n.dirty_paint_self)) {
					continue;
				}
				const BoxId primary = box_of(nid);
				// What the scans of the boxes above it kept (task 712, DL-11). The box's own paint is no part of what it kept of the boxes below it
				// (its own opacity or transform changing every frame leaves that true), unless a pseudo-element of it is below it, which paints from it.
				if (primary != INVALID_BOX) {
					drop_scans_above(primary, false);
					if (primary < out.chunks.size() && out.chunks[primary] && out.chunks[primary]->scan && !out.chunks[primary]->scan->own_dirty_ok) {
						drop_scan_of(primary);
					}
				} else {
					for (NodeId p = n.parent; p != INVALID_NODE && dom->is_alive(p); p = dom->get(p).parent) {
						const BoxId pb = box_of(p);
						if (pb != INVALID_BOX) {
							drop_scans_above(pb, true);
							break;
						}
					}
				}
				if (const LocalVector<BoxId> *extra_boxes = out.extra_node_chunks.getptr(nid)) {
					for (BoxId eb : *extra_boxes) {
						drop_scans_above(eb, true);
					}
				}
				if (allow_moved_patch && n.paint_moved_only && primary != INVALID_BOX && primary != root_box && box(primary).parent != root_box && (box(primary).first_child == INVALID_BOX || !pc->test_old_moved_patch) && !out.extra_node_chunks.getptr(nid)) {
					moved_candidates.push_back(primary); // decided below, once everything that marks a chunk has
					continue;
				}
				if (primary != INVALID_BOX) {
					mark_paint_box(primary, true);
					for (BoxId c = box(primary).first_child; c != INVALID_BOX && box(c).node == nid; c = box(c).next_sibling) {
						mark_paint_box(c, true);
					}
				} else {
					for (NodeId p = n.parent; p != INVALID_NODE && dom->is_alive(p); p = dom->get(p).parent) {
						const BoxId pb = box_of(p);
						if (pb != INVALID_BOX) {
							const StringName &ptag = dom->get(p).tag;
							if (box(pb).type == BOX_REPLACED || ptag == svg_tag || ptag == select_tag || ptag == textarea_tag) {
								mark_paint_box(pb);
							}
							break;
						}
					}
				}
				if (const LocalVector<BoxId> *extras = out.extra_node_chunks.getptr(nid)) {
					for (BoxId eb : *extras) {
						mark_paint_box(eb);
					}
				}
			}
		}
	}

	// Step 3: targeted scroll / scrollbar invalidation.
	void mark_scrolled() {
		if (ctx.scrolled_boxes) {
			for (BoxId sb : *ctx.scrolled_boxes) {
				if (sb >= tree.boxes.size()) {
					continue;
				}
				if (sb == 0) {
					dirty_self.insert(0);
				} else {
					const BoxId oc = owning_chunk(sb);
					if (oc != INVALID_BOX) {
						note_scroll_changed(sb, oc);
					}
				}
			}
		}
	}

	// Step 4: focus change (only old and new focused chunks).
	void mark_focus_changed() {
		cur_focus_node = ctx.focus_key ? (NodeId)((ctx.focus_key & 0xFFFFFFFFULL) - 1) : INVALID_NODE;
		if (ctx.focus_key != pc->prev_focus_key) {
			const NodeId focus_nodes[2] = { pc->prev_focus_node, cur_focus_node };
			for (NodeId fn : focus_nodes) {
				if (fn != INVALID_NODE && dom->is_alive(fn)) {
					const BoxId fb = box_of(fn);
					if (fb != INVALID_BOX) {
						mark_paint_box(fb);
					}
					if (const LocalVector<BoxId> *extras = out.extra_node_chunks.getptr(fn)) {
						for (BoxId eb : *extras) {
							mark_paint_box(eb);
						}
					}
				}
			}
		}
	}

	// Step 4b: text boxes whose typewriter, text effects, find or selection changed since the last build (task 622): painted again, alone.
	void mark_text_fx_changed() {
		pc->fx_boxes_changed = 0;
		if (!fx_sig.is_empty() || !pc->prev_fx_sig.is_empty()) {
			for (const KeyValue<BoxId, uint64_t> &kv : fx_sig) {
				HashMap<BoxId, uint64_t>::ConstIterator it = pc->prev_fx_sig.find(kv.key);
				if (!it || it->value != kv.value) {
					mark_paint_box(kv.key);
					pc->fx_boxes_changed++;
				}
			}
			for (const KeyValue<BoxId, uint64_t> &kv : pc->prev_fx_sig) {
				if (!fx_sig.has(kv.key)) {
					mark_paint_box(kv.key);
					pc->fx_boxes_changed++;
				}
			}
		}
	}

	// Step 4d: a pointer that moved since the last build: the chunks with a shader that reads it (html_pointer, html_hover) are painted again, alone.
	void mark_pointer_chunks() {
		pc->pointer_chunks_changed = 0;
		if (pointer_moved) {
			uint32_t left = out.chunks_using_pointer;
			for (BoxId i = 0; i < out.chunks.size() && left > 0; i++) {
				const DisplayChunk *ch = out.chunks[i];
				if (ch && ch->mounted && ch->uses_pointer) {
					mark_paint_box(i);
					pc->pointer_chunks_changed++;
					left--;
				}
			}
		}
	}

	// Step 4c, then what the effects of 4b read is kept for the next build.
	void mark_isolation_changed() {
		// 4c. A blend isolates the stacking contexts above it: the boxes whose isolation changed are painted again (task 622). What is
		// isolated is worked out from the boxes' styles, after what marked boxes above has reset what is known of their stacking contexts.
		pc->isolation_changed = 0;
		find_isolated_contexts();
		{
			LocalVector<BoxId> now_isolated;
			for (uint32_t i = 0; i < isolate_needed.size(); i++) {
				if (isolate_needed[i]) {
					now_isolated.push_back(i);
				}
			}
			uint32_t a = 0, b = 0;
			const LocalVector<BoxId> &before = pc->prev_isolated;
			while (a < before.size() || b < now_isolated.size()) {
				if (b >= now_isolated.size() || (a < before.size() && before[a] < now_isolated[b])) {
					mark_paint_box(before[a++]);
					pc->isolation_changed++;
				} else if (a >= before.size() || now_isolated[b] < before[a]) {
					mark_paint_box(now_isolated[b++]);
					pc->isolation_changed++;
				} else {
					a++;
					b++;
				}
			}
			pc->prev_isolated = now_isolated;
		}
		pc->prev_fx_sig = fx_sig;
	}

	// A node whose transform alone changed (Dom::mark_paint_moved()) may need no record of its chunk at all (moved_chunk_patchable()): its layer
	// is set in place by commit_in_place_patches(). The others are marked.
	void settle_moved_candidates() {
		for (BoxId cb : moved_candidates) {
			Transform2D xf;
			if (!dirty_self.has(cb) && !dirty_subtree.has(cb) && moved_chunk_patchable(cb, xf)) {
				moved_patches.push_back({ cb, xf });
			} else {
				mark_paint_box(cb);
			}
		}
	}

	// Step 5: incremental culling cache update (when culling is active).
	void update_cull_for_incremental() {
		cull_on = false;
		if (want_cull) {
			if (ctx.cull_cache && cull_cache_was_valid && cull_extent.size() == tree.boxes.size() && cull_plain.size() == tree.boxes.size()) {
				cull_on = true;
				ctx.cull_cache->valid = true;
				ctx.cull_cache->reused = true;
			} else if (ctx.cull_cache && !cull_extent.is_empty() && touched_boxes.size() <= 256) {
				const uint32_t old_cull_sz = cull_extent.size();
				if (old_cull_sz < tree.boxes.size()) {
					cull_extent.resize(tree.boxes.size());
					cull_plain.resize(tree.boxes.size());
					for (uint32_t i = old_cull_sz; i < tree.boxes.size(); i++) {
						cull_extent[i] = Rect2();
						cull_plain[i] = 0;
					}
				} else if (old_cull_sz > tree.boxes.size()) {
					cull_extent.resize(tree.boxes.size());
					cull_plain.resize(tree.boxes.size());
				}
				if (!pc->test_ignore_sig) {
					for (BoxId b : tree.damage.subtree_boxes) {
						if (b < tree.boxes.size()) {
							update_cull_subtree(b);
							bubble_cull_ancestors(b);
						}
					}
				}
				for (BoxId b : touched_boxes) {
					update_cull_box(b);
					bubble_cull_ancestors(b);
				}
				cull_on = true;
				ctx.cull_cache->valid = true;
				ctx.cull_cache->reused = false;
			} else {
				prepare_cull();
			}
		} else if (ctx.cull_cache) {
			ctx.cull_cache->valid = false;
			ctx.cull_cache->reused = false;
		}
		if (ctx.cull_cache) {
			ctx.cull_cache->stacking_valid = true;
		}
	}

	// Step 5b: the boxes of a chunk that changed, and the scroll containers that scrolled, are set in place where that can be done (task 713).
	PaintRebuildReason evaluate_patch_stage() {
		{
			const bool saved_mode = incremental_mode;
			incremental_mode = true; // (a shader picture is not worked out here: it ends the incremental build, as in a chunk painted again)
			evaluate_patches();
			incremental_mode = saved_mode;
			if (incremental_abort) {
				incremental_abort = false;
				return abort_reason;
			}
		}
		return PAINT_REBUILD_NONE;
	}

	// Step 6: structural classification of the boxes that changed (3D context, fixed, stacking context).
	PaintRebuildReason classify_touched_boxes() {
		for (BoxId b : touched_boxes) {
			const Box &bx = box(b);
			const ComputedStyle *st = bx.style;
			const bool now_sc = is_stacking_context(b);
			const bool now_pos = is_positioned(b);
			const bool now_clips = clips(b);
			const int now_z = z_of(b);
			const bool now_fixed = st && st->position == POSITION_FIXED && b != root_box && !bx.anonymous && bx.type != BOX_TEXT;
			const bool now_tl = bx.top_layer;
			const bool now_3d_ctx = st && transform_is_context_root(tree, b);
			const bool now_3d_part = st && transform_is_participant(tree, b);

			DisplayChunk *ch = (b < out.chunks.size() && out.chunks[b] && out.chunks[b]->mounted) ? out.chunks[b] : nullptr;
			if (now_3d_ctx || now_3d_part || (ch && (ch->was_3d_context || ch->was_3d_participant))) {
				if (ch && (now_3d_ctx != ch->was_3d_context || now_3d_part != ch->was_3d_participant)) {
					return PAINT_REBUILD_3D_CONTEXT_CHANGED;
				}
				BoxId cr = b;
				while (cr != INVALID_BOX && transform_is_participant(tree, cr)) {
					cr = transform_logical_parent(tree, cr);
				}
				if (cr != INVALID_BOX && cr < out.chunks.size() && out.chunks[cr] && out.chunks[cr]->mounted) {
					dirty_subtree.insert(cr);
				} else {
					return PAINT_REBUILD_3D_CONTEXT_DETACHED;
				}
			}
			if (ch) {
				if (now_fixed != ch->was_fixed || now_tl != ch->was_top_layer) {
					return PAINT_REBUILD_FIXED_CHANGED;
				}
				if (now_sc != ch->was_sc || now_pos != ch->was_positioned || now_clips != ch->was_clips || now_z != ch->was_z) {
					if (ch->parent_chunk != INVALID_BOX) {
						dirty_self.insert(ch->parent_chunk);
					}
					if (bx.parent != INVALID_BOX) {
						const BoxId loc = owning_chunk(bx.parent);
						if (loc != INVALID_BOX) {
							dirty_self.insert(loc);
						}
					}
					const BoxId esc = enclosing_sc_or_clip_chunk(b);
					if (esc != INVALID_BOX) {
						dirty_self.insert(esc);
					}
					dirty_self.insert(b);
				}
			} else {
				if (now_fixed || now_tl) {
					return PAINT_REBUILD_FIXED_APPEARED;
				}
				if (now_sc || now_pos || now_clips) {
					if (bx.parent != INVALID_BOX) {
						const BoxId loc = owning_chunk(bx.parent);
						if (loc != INVALID_BOX) {
							dirty_self.insert(loc);
						}
					}
					const BoxId esc = enclosing_sc_or_clip_chunk(b);
					if (esc != INVALID_BOX) {
						dirty_self.insert(esc);
					}
				}
			}
		}
		return PAINT_REBUILD_NONE;
	}

	// Non-SC dirty_subtree chunks that had or gained escaped/fixed descendants must refresh their enclosing SC/clip.
	PaintRebuildReason refresh_escaped_chunks() {
		{
			LocalVector<BoxId> sub_list;
			for (BoxId c : dirty_subtree) {
				sub_list.push_back(c);
			}
			for (uint32_t si = 0; si < sub_list.size(); si++) { // (grows as it goes)
				const BoxId c = sub_list[si];
				if (c >= out.chunks.size() || !out.chunks[c]) {
					continue;
				}
				const DisplayChunk *ch = out.chunks[c];
				if (ch->had_fixed_descendant) {
					return PAINT_REBUILD_FIXED_DESCENDANT;
				}
				if (!ch->was_sc) {
					const DescendantSpecial sp = scan_non_sc_descendants(c);
					if (sp == DESC_FIXED) {
						return PAINT_REBUILD_FIXED_DESCENDANT;
					}
					if (ch->had_escaped_children || sp == DESC_ESCAPED) {
						const BoxId esc = enclosing_sc_or_clip_chunk(c);
						if (esc != INVALID_BOX) {
							dirty_self.insert(esc);
						}
						// What is inside this box and painted by a chunk above it moved with it, and is not reached from its chunk.
						LocalVector<BoxId> st;
						st.push_back(c);
						while (!st.is_empty()) {
							const BoxId id = st[st.size() - 1];
							st.resize(st.size() - 1);
							if (id != c && id < out.chunks.size() && out.chunks[id] && out.chunks[id]->mounted) {
								BoxId a = out.chunks[id]->parent_chunk;
								while (a != INVALID_BOX && a != c) {
									a = box(a).parent;
								}
								if (a != c) {
									if (!dirty_subtree.has(id)) {
										dirty_subtree.insert(id);
										sub_list.push_back(id);
									}
									continue;
								}
							}
							for (BoxId k = box(id).first_child; k != INVALID_BOX; k = box(k).next_sibling) {
								st.push_back(k);
							}
						}
					}
				}
			}
		}
		return PAINT_REBUILD_NONE;
	}

	// Propagate ancestor sensitivity (opacity<1, filter, mask, material, blend, reflect, rounded clip with backdrop).
	void propagate_ancestor_sensitivity() {
		{
			LocalVector<BoxId> all_dirty;
			for (BoxId c : dirty_subtree) {
				all_dirty.push_back(c);
			}
			for (BoxId c : dirty_self) {
				if (!dirty_subtree.has(c)) {
					all_dirty.push_back(c);
				}
			}
			for (BoxId c : all_dirty) {
				if (c >= out.chunks.size() || !out.chunks[c]) {
					continue;
				}
				const DisplayChunk *ch = out.chunks[c];
				const bool has_bd = ch->had_backdrop_desc || (c < tree.boxes.size() && box(c).style && !box(c).style->effects().backdrop_filter.is_empty());
				for (BoxId a = ch->parent_chunk; a != INVALID_BOX;) {
					if (a >= out.chunks.size() || !out.chunks[a]) {
						break;
					}
					if (out.chunks[a]->sensitive_to_desc_geometry) {
						dirty_self.insert(a);
					}
					if (has_bd && out.chunks[a]->sensitive_to_desc_backdrop) {
						dirty_self.insert(a);
					}
					if (a == 0) {
						break;
					}
					a = out.chunks[a]->parent_chunk;
				}
			}
		}
	}

	// 6a and 6b: what a chunk to be built again is built from.
	void settle_chunk_environments() {
		// 6a. A scroller that is set in place does not visit the chunks below it, so their environment is not known any more: said before 6b looks.
		for (const PendingPatch &pp : pending_patches) {
			if (pp.scroll && !dirty_self.has(pp.chunk) && !dirty_subtree.has(pp.chunk) && out.chunks[pp.chunk]->child_chunk_count > 0) {
				out.chunks[pp.chunk]->env_moved_serial = build_clock;
			}
		}

		// 6b. A chunk to be built again whose environment is not known is built from the nearest chunk above it that has one (task 712).
		promote_stale_dirty();
	}

	// Step 7: prune redundant entries covered by a dirty_subtree ancestor, sorted by chunk depth.
	void collect_sorted(LocalVector<WorkItem> &r_items) {
		r_items.clear();
		auto has_dirty_subtree_ancestor = [&](BoxId p_c) {
			if (p_c == 0 || p_c >= out.chunks.size() || !out.chunks[p_c]) {
				return false;
			}
			for (BoxId a = out.chunks[p_c]->parent_chunk; a != INVALID_BOX;) {
				if (dirty_subtree.has(a)) {
					return true;
				}
				if (a == 0 || a >= out.chunks.size() || !out.chunks[a]) {
					break;
				}
				a = out.chunks[a]->parent_chunk;
			}
			return false;
		};
		for (BoxId c : dirty_subtree) {
			dirty_self.erase(c);
			if (!has_dirty_subtree_ancestor(c)) {
				r_items.push_back({ c, chunk_depth(c) });
			}
		}
		for (BoxId c : dirty_self) {
			if (!has_dirty_subtree_ancestor(c)) {
				r_items.push_back({ c, chunk_depth(c) });
			}
		}
		r_items.sort();
	}

	// The chunks that are set in place go in, and the moved layers (task 577): nothing of them is recorded.
	void commit_in_place_patches() {
		incremental_mode = true;
		incremental_abort = false;
		out.structure_changed = false;
		out.changed_chunks.clear();
		out.swapped_chunks.clear();
		created_chunks.clear();
		propagated_bg_box = out.prev_propagated_bg_box;
		stats_chunks_rebuilt = 0;
		stats_chunks_patched = 0;
		stats_chunks_kept = 0;
		stats_env_reused = 0;
		stats_ops_rebuilt = 0;
		stats_copied_ops = 0;

		stats_box_patches = 0;
		stats_scroll_patches = 0;
		stats_ops_patched = 0;
		commit_patches();

		for (const MovedPatch &mp : moved_patches) {
			DisplayChunk *ch = out.chunks[mp.box];
			if (dirty_self.has(mp.box) || dirty_subtree.has(mp.box) || ch->ops[0].x().transform == mp.xform) {
				continue; // a record below does it, or it did not move
			}
			if (ch->child_chunk_count > 0 && dirty_ancestors.has(mp.box)) {
				dirty_self.insert(mp.box); // a chunk below it is to be built again, and from what is inside the layer as it is now: record it
				continue;
			}
			ch->ops[0].xw().transform = mp.xform;
			if (ch->child_chunk_count > 0) {
				ch->env_moved_serial = build_clock; // the chunks below it are not visited: what they hold of their `env` is older than the layer now
			}
			const uint64_t ver = out.next_chunk_version++;
			ch->version = ver;
			ch->subtree_version = ver;
			out.changed_chunks.push_back(mp.box);
			bubble_ops_and_version(ch->parent_chunk, 0, ver);
			stats_chunks_patched++;
		}
	}

	// 7. The rebuild of what is dirty, top-down, then the rounds of what that dirtied above it.
	PaintRebuildReason rebuild_dirty_chunks() {
		LocalVector<WorkItem> work;
		collect_sorted(work);
		for (const WorkItem &w : work) {
			if (UpdateBudget::exceeded() || incremental_abort) {
				break;
			}
			if (!dirty_subtree.has(w.id) && !dirty_self.has(w.id)) {
				continue; // already rebuilt when an ancestor chunk ran
			}
			rebuild_chunk_in_place(w.id);
		}
		// Follow-up pass (e.g. escaped outlines changed, backdrop-filter entered rounded clip, or fixed list changed).
		for (int round = 0; round < follow_up_round_limit && !follow_up_dirty_self.is_empty() && !UpdateBudget::exceeded() && !incremental_abort; round++) {
			dirty_subtree.clear();
			dirty_self.clear();
			for (BoxId c : follow_up_dirty_self) {
				dirty_self.insert(c);
			}
			follow_up_dirty_self.clear();
			promote_stale_dirty();
			collect_sorted(work);
			for (const WorkItem &w : work) {
				if (UpdateBudget::exceeded() || incremental_abort) {
					break;
				}
				if (!dirty_self.has(w.id)) {
					continue;
				}
				rebuild_chunk_in_place(w.id);
			}
		}
		// Chunks still waiting for a follow-up after the last round (a change that kept moving what it reached up the tree) were never
		// rebuilt: the patched list would be stale. The caller records the whole list again instead of reporting a pass that is not done.
		if (!follow_up_dirty_self.is_empty() && !UpdateBudget::exceeded()) {
			abort_incremental(PAINT_REBUILD_FOLLOW_UP_UNSETTLED);
		}
		incremental_mode = false;
		return incremental_abort ? abort_reason : PAINT_REBUILD_NONE;
	}

	// The list is patched: what the next build reads of this one.
	void finish_incremental_build() {
		out.total_ops = (out.chunks.size() > 0 && out.chunks[0]) ? out.chunks[0]->subtree_ops : 0;
		out.uses_time = out.chunks_using_time > 0;
		out.uses_pointer = out.chunks_using_pointer > 0;
		out.flat_dirty = true;
		if (!ctx.retain_chunks) {
			out.ensure_flat();
		}

		pc->prev_viewport_key = viewport_now();
		pc->prev_focus_key = ctx.focus_key;
		pc->prev_focus_node = cur_focus_node;
		pc->prev_pointer_valid = ctx.pointer_valid;
		pc->prev_pointer = ctx.pointer;
		pc->chunks_total = out.chunks_total;
		pc->chunks_rebuilt = stats_chunks_rebuilt;
		pc->chunks_patched = stats_chunks_patched;
		pc->box_patches = stats_box_patches;
		pc->scroll_patches = stats_scroll_patches;
		pc->ops_patched = stats_ops_patched;
		pc->env_reused = stats_env_reused;
		pc->chunks_kept = out.chunks_total > stats_chunks_rebuilt ? out.chunks_total - stats_chunks_rebuilt : 0;
		pc->ops_rebuilt = stats_ops_rebuilt + stats_ops_patched;
		pc->recorded = out.chunks_total;
		pc->reused = pc->chunks_kept;
		pc->copied_ops = out.total_ops > pc->ops_rebuilt ? out.total_ops - pc->ops_rebuilt : 0;
		pc->full_rebuild = false;
	}

	bool above_reads_geometry(BoxId p_chunk) const {
		for (BoxId a = out.chunks[p_chunk]->parent_chunk; a != INVALID_BOX; a = a == 0 ? INVALID_BOX : out.chunks[a]->parent_chunk) {
			if (a >= out.chunks.size() || !out.chunks[a] || out.chunks[a]->sensitive_to_desc_geometry || out.chunks[a]->sensitive_to_desc_backdrop) {
				return true;
			}
		}
		return false;
	}

	struct OpEdit {
		BoxId chunk = INVALID_BOX;
		int at = -1; // the op that is another now, -1: only the texts read again
		PaintOp op;
	};
	LocalVector<OpEdit> op_edits;

	// Task 1008: what a text or a width set in place (box p_id, in chunk p_chunk) changes of the chunk's ops, without painting any of them again.
	// The op of a text says which box it is of and not what it says, so it is the same op, for the painter to read again; the op of a plain
	// bar has another shape. Only in a chunk of plain boxes and texts: false for any other, which is painted again.
	bool edit_ops_in_place(BoxId p_id, BoxId p_chunk) {
		DisplayChunk *ch = out.chunks[p_chunk];
		if (pc->test_no_patch || tree.has_columns || ctx.selection || ctx.find || ctx.text_fx || chunk_env_stale(ch) || ch->tables || ch->has_shaders || ch->has_styleboxes || ch->uses_time || ch->uses_pointer || ch->has_shader_pictures || ch->sensitive_to_desc_geometry || ch->was_3d_participant || ch->has_cv_auto_desc || ch->had_culled_desc || ch->has_cull_bounds || !ch->escaped_outlines.is_empty() || ch->ops.size() > 24) {
			return false;
		}
		for (const PaintOp &op : ch->ops) {
			if (op.type == PAINT_TEXT ? (op.x().stroke_width > 0.0f || op.x().fx_count != 0 || op.text_part != 0) : (op.type != PAINT_BOX && op.type != PAINT_PUSH_CLIP && op.type != PAINT_POP_CLIP)) {
				return false;
			}
		}
		const Box &b = box(p_id);
		if (!b.style || b.type != BOX_BLOCK_CONTAINER || b.node == INVALID_NODE || b.pseudo != PSEUDO_ELEMENT_NONE || !dom->is_alive(b.node) || b.style->used_content_visibility() == CONTENT_VISIBILITY_AUTO) {
			return false;
		}
		OpEdit edit;
		edit.chunk = p_chunk;
		if (dom->get(b.node).layout_one_value == LAYOUT_ONE_WIDTH) {
			const ComputedStyle &st = *b.style;
			const StringName &tag = dom->get(b.node).tag;
			if (p_id == p_chunk || p_id == root_box || p_id == propagated_bg_box || p_id == out.prev_propagated_bg_box || clips(p_id) || b.has_border_override || !st.background_layers.is_empty() || !st.box_shadow.is_empty() || !st.game().godot_stylebox.is_empty() || st.effects().border_image_source.image_kind != BackgroundLayer::IMAGE_NONE || tag == SNAME("fieldset") || tag == SNAME("input") || element_draw_of(b).is_valid()) {
				return false;
			}
			if (!ch->patch || !ch->patch->ranges_ok || !build_range_index(*ch->patch)) {
				return false;
			}
			HashMap<BoxId, uint32_t>::Iterator it = ch->patch->first_range.find(p_id);
			if (!it) {
				return false;
			}
			// Its own op, one, and nothing else that has any (a block with a ::first-line has a range for that too).
			const BoxOpsRange *own = nullptr;
			for (uint32_t at = it->value; at != 0xFFFFFFFFu; at = ch->patch->ranges[at].next_of_box) {
				const BoxOpsRange &br = ch->patch->ranges[at];
				if (br.kind == BoxOpsRange::OWN) {
					own = &br;
				} else if (br.end != br.begin) {
					return false;
				}
			}
			if (!own || own->outline || own->end != own->begin + 1 || own->end > ch->ops.size() || ch->ops[own->begin].type != PAINT_BOX) {
				return false;
			}
			const BoxOpsRange &r = *own;
			const PaintOp &was = ch->ops[r.begin];
			edit.at = r.begin;
			edit.op = make_box_op(b, st, make_border_shape(b, st), st.background_color.a > 0.0f, true);
			edit.op.box = was.box;
			if (edit.op.color != was.color) {
				return false;
			}
			for (int i = 0; i < 4; i++) {
				if (edit.op.border_widths[i] != was.border_widths[i] || edit.op.border_colors[i] != was.border_colors[i] || edit.op.border_styles[i] != was.border_styles[i]) {
					return false;
				}
			}
		}
		op_edits.push_back(edit);
		return true;
	}

	void commit_op_edits() {
		for (const OpEdit &e : op_edits) {
			if (dirty_subtree.has(e.chunk) || dirty_self.has(e.chunk)) {
				continue; // painted again, which gives the same ops
			}
			DisplayChunk *ch = out.chunks[e.chunk];
			if (e.at >= 0) {
				ch->ops[e.at] = e.op;
			}
			for (PaintOp &op : ch->ops) {
				if (op.type == PAINT_TEXT) {
					op.paint_hash = 0; // the painter's key of it is made from the text
				}
			}
			const uint64_t ver = out.next_chunk_version++;
			ch->version = ver;
			ch->subtree_version = ver;
			if (!out.changed_chunks.has(e.chunk)) {
				out.changed_chunks.push_back(e.chunk);
			}
			bubble_ops_and_version(ch->parent_chunk, 0, ver);
			stats_ops_patched++;
			stats_chunks_patched++;
		}
		op_edits.clear();
	}

	// Task 1008: whether all that changed is a few boxes the layout patched in place (a text of the same measure, a width nothing else reads:
	// LayoutDamage::only_patched_in_place()), each in a chunk with no other below it. No box changed in kind, so the steps that look for what
	// else a change reaches have nothing to find: the chunks are marked here, and built again. False: nothing is marked.
	bool mark_patched_boxes() {
		if (want_cull || pointer_moved || ctx.focus_key != pc->prev_focus_key || pc->prev_viewport_key != viewport_now() || ctx.scrolled_boxes || pc->test_ignore_sig || pc->test_ignore_dirty || !tree.damage.only_patched_in_place() || tree.damage.subtree_boxes.size() > 4 || !fx_sig.is_empty() || !pc->prev_fx_sig.is_empty() || !isolate_needed.is_empty()) {
			return false;
		}
		// What else asks to be painted: only a text in the boxes that were patched, or an element whose width was, may.
		for (const NodeId nid : dom->get_dirty_nodes()) {
			const Node &n = dom->get(nid);
			if (n.type == NODE_FREE || !(n.dirty & DIRTY_PAINT) || !n.dirty_paint_self) {
				continue;
			}
			if (n.type == NODE_ELEMENT && n.layout_one_value == LAYOUT_ONE_NONE) {
				return false; // (its opacity, a transform, a colour: it may be stacked or clipped in another way now)
			}
			BoxId a = out.extra_node_chunks.has(nid) ? INVALID_BOX : box_of(nid);
			while (a != INVALID_BOX && !tree.damage.subtree_boxes.has(a)) {
				a = box(a).parent;
			}
			if (a == INVALID_BOX) {
				return false;
			}
		}
		op_edits.clear();
		for (BoxId b : tree.damage.subtree_boxes) {
			const BoxId oc = b < out.chunks.size() && out.chunks[b] && out.chunks[b]->mounted ? b : owning_chunk(b);
			if (b == 0 || oc == INVALID_BOX || oc == 0 || out.chunks[oc]->child_chunk_count != 0 || out.chunks[oc]->had_fixed_descendant || out.chunks[oc]->had_escaped_children || out.chunks[oc]->was_3d_context || out.chunks[oc]->was_3d_participant || chunk_env_stale(out.chunks[oc]) || above_reads_geometry(oc)) {
				dirty_subtree.clear();
				op_edits.clear();
				return false;
			}
			drop_scans_above(b, true);
			if (!edit_ops_in_place(b, oc)) {
				out.chunks[oc]->keeps_ranges = true;
				dirty_subtree.insert(oc);
			}
		}
		pc->patched_builds++;
		return true;
	}

	// The incremental build: PAINT_REBUILD_NONE when the last list is patched, or why it was not.
	PaintRebuildReason incremental_build() {
		PaintRebuildReason why = incremental_blocker();
		if (why != PAINT_REBUILD_NONE) {
			return why;
		}
		// A pointer that moved changes what the shaders that read it are given: the chunks they are in are painted again (step 4d), the rest of
		// the page is kept (task 711).
		pointer_moved = out.uses_pointer && (ctx.pointer_valid != pc->prev_pointer_valid || ctx.pointer != pc->prev_pointer);
		want_cull = cull_should_run();
		abort_reason = PAINT_REBUILD_NONE;
		sync_chunk_tables();
		begin_incremental_pass();
		// The canvas is as big as the viewport, and so is the part that can be seen: the root's own ops (the canvas background) and what the
		// chunks below read of the visible rectangle (can_reuse_chunk()) are the builds that a resize changes.
		if (mark_patched_boxes()) {
			commit_in_place_patches();
			commit_op_edits();
			why = rebuild_dirty_chunks();
			if (why == PAINT_REBUILD_NONE) {
				check_created_chunks();
				finish_incremental_build();
			}
			return why;
		}
		why = mark_layout_damage();
		if (why != PAINT_REBUILD_NONE) {
			return why;
		}
		mark_dom_dirty();
		mark_scrolled();
		mark_focus_changed();
		mark_text_fx_changed();
		mark_pointer_chunks();
		mark_isolation_changed();
		settle_moved_candidates();
		update_cull_for_incremental();
		why = evaluate_patch_stage();
		if (why != PAINT_REBUILD_NONE) {
			return why;
		}
		why = classify_touched_boxes();
		if (why != PAINT_REBUILD_NONE) {
			return why;
		}
		why = refresh_escaped_chunks();
		if (why != PAINT_REBUILD_NONE) {
			return why;
		}
		propagate_ancestor_sensitivity();
		settle_chunk_environments();
		commit_in_place_patches();
		why = rebuild_dirty_chunks();
		if (why != PAINT_REBUILD_NONE) {
			return why;
		}
		check_created_chunks();
		if (UpdateBudget::exceeded()) {
			out.clear();
			pc->invalidate();
			return PAINT_REBUILD_NONE;
		}
		finish_incremental_build();
		return PAINT_REBUILD_NONE;
	}

	// Patches the last list when it can, and counts the answer (PaintCache::rebuild_counts). False: the caller builds the whole list.
	bool try_incremental_build() {
		const PaintRebuildReason why = incremental_build();
		if (ctx.paint_cache) {
			ctx.paint_cache->count_rebuild(why);
		}
		return why == PAINT_REBUILD_NONE;
	}

	void build_full_chunks() {
		html_ui_shader_pictures_begin();
		out.clear();
		if (tree.boxes.size() < 2) {
			if (pc) {
				pc->invalidate();
				pc = nullptr;
			}
			html_ui_shader_pictures_end(ctx.picture_slot);
			return;
		}
		root_box = tree.root();
		if (!(ctx.cull_cache && ctx.cull_cache->stacking_valid && sc_memo.size() == tree.boxes.size())) {
			sc_memo.resize(tree.boxes.size());
			for (uint32_t i = 0; i < sc_memo.size(); i++) {
				sc_memo[i] = 0;
			}
		}
		if (ctx.cull_cache) {
			ctx.cull_cache->stacking_valid = true;
		}
		find_isolated_contexts();
		if (pc) {
			pc->prev_isolated.clear();
			for (uint32_t i = 0; i < isolate_needed.size(); i++) {
				if (isolate_needed[i]) {
					pc->prev_isolated.push_back(i);
				}
			}
			pc->prev_fx_sig = fx_sig;
		}
		prepare_cull();

		incremental_mode = false;
		incremental_abort = false;
		force_subtree_rebuild = false;
		dirty_subtree.clear();
		dirty_self.clear();
		follow_up_dirty_self.clear();
		escaped_ancestors.clear();
		fixed_ancestors.clear();
		fixed_list.clear();
		stats_chunks_rebuilt = 0;
		stats_chunks_kept = 0;
		stats_ops_rebuilt = 0;
		stats_copied_ops = 0;

		out.chunks.resize(tree.boxes.size());
		for (uint32_t i = 0; i < out.chunks.size(); i++) {
			out.chunks[i] = nullptr;
		}
		out.structure_changed = true;
		out.changed_chunks.clear();
		out.swapped_chunks.clear();
		created_chunks.clear();
		out.prev_root_box = root_box;
		out.prev_cull_on = cull_on;
		out.prev_had_blend = (ctx.styles && ctx.styles->may_have_blend) || !isolate_needed.is_empty();
		record_top_layer();
		out.prev_layer_active = tree.layer_active;

		build_root_chunk();
		html_ui_shader_pictures_end(ctx.picture_slot);

		if (UpdateBudget::exceeded()) {
			out.clear();
			if (pc) {
				pc->invalidate();
			}
			return;
		}
		out.chunks_valid = true;
		out.total_ops = (out.chunks.size() > 0 && out.chunks[0]) ? out.chunks[0]->subtree_ops : 0;
		out.uses_time = out.chunks_using_time > 0;
		out.uses_pointer = out.chunks_using_pointer > 0;
		out.flat_dirty = true;
		if (!ctx.retain_chunks) {
			out.ensure_flat();
		}
		if (pc) {
			pc->epoch = cache_epoch;
			pc->prev_viewport_key = viewport_now();
			pc->prev_focus_key = ctx.focus_key;
			pc->prev_focus_node = ctx.focus_key ? (NodeId)((ctx.focus_key & 0xFFFFFFFFULL) - 1) : INVALID_NODE;
			pc->prev_pointer_valid = ctx.pointer_valid;
			pc->prev_pointer = ctx.pointer;
			pc->chunks_total = out.chunks_total;
			pc->chunks_rebuilt = stats_chunks_rebuilt;
			pc->chunks_patched = 0;
			pc->box_patches = 0;
			pc->scroll_patches = 0;
			pc->ops_patched = 0;
			pc->chunks_kept = 0;
			pc->ops_rebuilt = out.total_ops;
			pc->recorded = out.chunks_total;
			pc->reused = 0;
			pc->copied_ops = 0;
			pc->full_rebuild = true;
		}
	}

public:
	Builder(const LayoutTree &p_tree, const DisplayListContext &p_ctx, DisplayList &r_out) :
			tree(p_tree), ctx(p_ctx), out(r_out), dom(p_ctx.dom), cull_cache_was_valid(p_ctx.cull_cache && p_ctx.cull_cache->valid), cull_extent(p_ctx.cull_cache ? p_ctx.cull_cache->extent : own_cull_extent), cull_plain(p_ctx.cull_cache ? p_ctx.cull_cache->plain : own_cull_plain), sc_memo(p_ctx.cull_cache ? p_ctx.cull_cache->stacking : own_sc_memo) {}

	void build() {
		pc = nullptr;
		if (ctx.paint_cache && ctx.paint_cache->enabled && dom) {
			pc = ctx.paint_cache;
			uint64_t e = sig_mix(0xC0FFEE11ULL, (uint64_t)ctx.text_rendering.mode | ((uint64_t)(uint32_t)ctx.text_rendering.msdf_min_size << 8));
			// (Not the viewport's size, which only the root's own ops and the visible rectangle read: a resize keeps the chunks that do not read
			// the rectangle, task 687. The root is built again, see try_incremental_build().)
			e = sig_mix(e, sig_float(ctx.raster_scale) | (pc->test_viewport_epoch ? sig_float(ctx.viewport_size.x) << 32 : 0));
			e = sig_mix(e, (pc->test_viewport_epoch ? sig_float(ctx.viewport_size.y) : 0) | ((uint64_t)tree.full_layouts << 32));
			e = sig_mix(e, ctx.base_path.hash());
			e = sig_mix(e, (ctx.forms ? 1ULL : 0ULL) | ((uint64_t)ctx.cull_min_boxes << 8));
			e = sig_mix(e, html_ui_stylebox_serial());
			cache_epoch = e ? e : 1;
		}
		if (tree.boxes.size() < 2) {
			out.clear();
			if (pc) {
				pc->invalidate();
				pc = nullptr;
			}
			return;
		}
		root_box = tree.root();
		build_clock = out.build_serial + 1;
		dirty_ancestors.clear();
		compute_fx_state();
		sync_svg_texts();
		if (try_incremental_build()) {
			out.build_serial++;
			return;
		}
		build_full_chunks();
		out.build_serial++;
	}
};

DisplayList &DisplayList::operator=(const DisplayList &p_other) {
	if (this == &p_other) {
		return *this;
	}
	clear_chunks();
	ops = p_other.ops;
	polygons = p_other.polygons;
	masks = p_other.masks;
	gradients = p_other.gradients;
	styleboxes = p_other.styleboxes;
	materials = p_other.materials;
	textures = p_other.textures;
	filters = p_other.filters;
	viewports = p_other.viewports;
	glyph_fx = p_other.glyph_fx;
	shaders = p_other.shaders;
	uses_time = p_other.uses_time;
	uses_pointer = p_other.uses_pointer;

	chunks_valid = p_other.chunks_valid;
	structure_changed = p_other.structure_changed;
	has_scans = p_other.has_scans;
	changed_chunks = p_other.changed_chunks;
	swapped_chunks = p_other.swapped_chunks;
	next_chunk_version = p_other.next_chunk_version;
	build_serial = p_other.build_serial;
	total_ops = p_other.total_ops;
	chunks_total = p_other.chunks_total;
	chunks_using_time = p_other.chunks_using_time;
	chunks_using_pointer = p_other.chunks_using_pointer;
	chunks_with_shaders = p_other.chunks_with_shaders;
	chunks_with_styleboxes = p_other.chunks_with_styleboxes;
	watch_serial = p_other.watch_serial;
	has_shader_pictures = p_other.has_shader_pictures;
	prev_had_blend = p_other.prev_had_blend;
	prev_cull_on = p_other.prev_cull_on;
	prev_root_box = p_other.prev_root_box;
	prev_propagated_bg_box = p_other.prev_propagated_bg_box;
	prev_fixed_list = p_other.prev_fixed_list;
	prev_top_layer = p_other.prev_top_layer;
	prev_layer_active = p_other.prev_layer_active;
	extra_node_chunks = p_other.extra_node_chunks;
	flat_dirty = p_other.flat_dirty;
	chunks.resize(p_other.chunks.size());
	for (uint32_t i = 0; i < p_other.chunks.size(); i++) {
		chunks[i] = p_other.chunks[i] ? memnew(DisplayChunk(*p_other.chunks[i])) : nullptr;
	}
	return *this;
}

DisplayList::DisplayList(DisplayList &&p_other) noexcept {
	*this = std::move(p_other);
}

DisplayList &DisplayList::operator=(DisplayList &&p_other) noexcept {
	if (this == &p_other) {
		return *this;
	}
	clear_chunks();
	ops = std::move(p_other.ops);
	polygons = std::move(p_other.polygons);
	masks = std::move(p_other.masks);
	gradients = std::move(p_other.gradients);
	styleboxes = std::move(p_other.styleboxes);
	materials = std::move(p_other.materials);
	textures = std::move(p_other.textures);
	filters = std::move(p_other.filters);
	viewports = std::move(p_other.viewports);
	glyph_fx = std::move(p_other.glyph_fx);
	shaders = std::move(p_other.shaders);
	uses_time = p_other.uses_time;
	uses_pointer = p_other.uses_pointer;

	chunks = std::move(p_other.chunks);
	p_other.chunks.clear();
	chunks_valid = p_other.chunks_valid;
	structure_changed = p_other.structure_changed;
	has_scans = p_other.has_scans;
	changed_chunks = std::move(p_other.changed_chunks);
	swapped_chunks = std::move(p_other.swapped_chunks);
	next_chunk_version = p_other.next_chunk_version;
	build_serial = p_other.build_serial;
	total_ops = p_other.total_ops;
	chunks_total = p_other.chunks_total;
	chunks_using_time = p_other.chunks_using_time;
	chunks_using_pointer = p_other.chunks_using_pointer;
	chunks_with_shaders = p_other.chunks_with_shaders;
	chunks_with_styleboxes = p_other.chunks_with_styleboxes;
	watch_serial = p_other.watch_serial;
	has_shader_pictures = p_other.has_shader_pictures;
	prev_had_blend = p_other.prev_had_blend;
	prev_cull_on = p_other.prev_cull_on;
	prev_root_box = p_other.prev_root_box;
	prev_propagated_bg_box = p_other.prev_propagated_bg_box;
	prev_fixed_list = std::move(p_other.prev_fixed_list);
	prev_top_layer = std::move(p_other.prev_top_layer);
	prev_layer_active = p_other.prev_layer_active;
	extra_node_chunks = std::move(p_other.extra_node_chunks);
	flat_dirty = p_other.flat_dirty;

	p_other.chunks_valid = false;
	p_other.flat_dirty = false;
	p_other.total_ops = 0;
	p_other.chunks_total = 0;
	p_other.chunks_using_time = 0;
	p_other.chunks_using_pointer = 0;
	p_other.chunks_with_shaders = 0;
	p_other.chunks_with_styleboxes = 0;
	p_other.watch_serial = 0;
	return *this;
}

void DisplayList::ensure_flat() const {
	if (!flat_dirty || !chunks_valid) {
		return;
	}
	const_cast<DisplayList *>(this)->_materialize_flat();
}

void DisplayList::_materialize_flat() {
	clear_flat();
	if (chunks.is_empty() || !chunks[0]) {
		flat_dirty = false;
		return;
	}
	if (total_ops > 0) {
		ops.reserve(total_ops);
	}
	struct Frame {
		const DisplayChunk *chunk;
		uint32_t item_idx;
		int poly_off;
		int mask_off;
		int grad_off;
		int stylebox_off;
		int mat_off;
		int filter_off;
		int vp_off;
		int fx_off;
	};
	auto push_chunk = [&](const DisplayChunk *p_c, LocalVector<Frame> &p_stack) {
		Frame f;
		f.chunk = p_c;
		f.item_idx = 0;
		f.poly_off = polygons.size();
		f.mask_off = masks.size();
		f.grad_off = gradients.size();
		f.stylebox_off = styleboxes.size();
		f.mat_off = materials.size();
		f.filter_off = filters.size();
		f.vp_off = viewports.size();
		f.fx_off = glyph_fx.size();
		if (p_c->tables) {
			const ChunkTables &t = *p_c->tables;
			if (!t.polygons.is_empty()) {
				polygons.append_array(t.polygons);
			}
			if (!t.gradients.is_empty()) {
				gradients.append_array(t.gradients);
			}
			if (!t.styleboxes.is_empty()) {
				styleboxes.append_array(t.styleboxes);
			}
			if (!t.materials.is_empty()) {
				materials.append_array(t.materials);
			}
			if (!t.textures.is_empty()) {
				textures.append_array(t.textures);
			}
			if (!t.filters.is_empty()) {
				filters.append_array(t.filters);
			}
			if (!t.glyph_fx.is_empty()) {
				glyph_fx.append_array(t.glyph_fx);
			}
			for (const Ref<Shader> &sh : t.shaders) {
				if (sh.is_valid() && !shaders.has(sh)) {
					shaders.push_back(sh);
				}
			}
			for (int i = 0; i < t.masks.size(); i++) {
				MaskSpec ms = t.masks[i];
				if (f.grad_off != 0 || f.poly_off != 0) {
					for (int k = 0; k < ms.layers.size(); k++) {
						MaskLayerSpec &ml = ms.layers.write[k];
						if (ml.gradient_index >= 0) {
							ml.gradient_index += f.grad_off;
						}
						if (ml.polygon_index >= 0) {
							ml.polygon_index += f.poly_off;
						}
					}
				}
				masks.push_back(ms);
			}
			for (int i = 0; i < t.viewports.size(); i++) {
				ViewportSpec vs = t.viewports[i];
				if (vs.filter >= 0) {
					vs.filter += f.filter_off;
				}
				if (!vs.stages.is_empty() && (f.filter_off != 0 || f.mat_off != 0)) {
					for (int k = 0; k < vs.stages.size(); k++) {
						ViewportStage &st = vs.stages.write[k];
						if (st.filter >= 0) {
							st.filter += f.filter_off;
						}
						if (st.material >= 0) {
							st.material += f.mat_off;
						}
					}
				}
				viewports.push_back(vs);
			}
		}
		p_stack.push_back(f);
	};
	LocalVector<Frame> stack;
	push_chunk(chunks[0], stack);
	while (!stack.is_empty()) {
		Frame &f = stack[stack.size() - 1];
		if (f.item_idx >= f.chunk->items.size()) {
			stack.resize(stack.size() - 1);
			continue;
		}
		const ChunkItem item = f.chunk->items[f.item_idx++];
		if (item.kind == ChunkItem::OPS) {
			const uint32_t count = item.end - item.begin;
			const uint32_t dst_start = ops.size();
			ops.resize(dst_start + count);
			PaintOp *dst = ops.ptrw() + dst_start;
			const PaintOp *src = f.chunk->ops.ptr() + item.begin;
			const bool has_tables = f.chunk->tables != nullptr;
			for (uint32_t i = 0; i < count; i++) {
				dst[i] = src[i];
				if (has_tables) {
					PaintOp &op = dst[i];
					if (op.gradient_index >= 0) {
						op.gradient_index += f.grad_off;
					}
					if (op.resource_index >= 0) {
						if (op.type == PAINT_STYLEBOX) {
							op.resource_index += f.stylebox_off;
						} else if (op.type == PAINT_PUSH_LAYER || op.type == PAINT_SHADER_IMAGE) {
							op.resource_index += f.mat_off;
						}
					}
					if (op.x().filter_index >= 0) {
						op.xw().filter_index += f.filter_off;
					}
					if (op.x().viewport_index >= 0) {
						op.xw().viewport_index += f.vp_off;
					}
					if (op.x().polygon_index >= 0) {
						op.xw().polygon_index += f.poly_off;
					}
					if (op.x().mask_index >= 0) {
						op.xw().mask_index += f.mask_off;
					}
					if (op.x().fx_begin >= 0) {
						op.xw().fx_begin += f.fx_off;
					}
				}
			}
		} else {
			const BoxId child_id = item.begin;
			if (child_id < chunks.size() && chunks[child_id]) {
				push_chunk(chunks[child_id], stack);
			}
		}
	}
	flat_dirty = false;
}

static uint64_t collect_walk_count = 0;

uint64_t html_ui_collect_walks() {
	return collect_walk_count;
}

void DisplayList::collect_shaders(Vector<Ref<Shader>> &r_out) const {
	r_out.clear();
	if (!chunks_valid) {
		r_out = shaders;
		return;
	}
	if (chunks_with_shaders == 0 || chunks.is_empty() || !chunks[0]) {
		return;
	}
	collect_walk_count++;
	LocalVector<const DisplayChunk *> stack;
	stack.push_back(chunks[0]);
	while (!stack.is_empty()) {
		const DisplayChunk *c = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (c->has_shaders && c->tables) {
			for (const Ref<Shader> &sh : c->tables->shaders) {
				if (sh.is_valid() && !r_out.has(sh)) {
					r_out.push_back(sh);
				}
			}
		}
		for (const ChunkItem &it : c->items) {
			if (it.kind == ChunkItem::CHILD && it.begin < chunks.size() && chunks[it.begin]) {
				stack.push_back(chunks[it.begin]);
			}
		}
	}
}

void DisplayList::collect_styleboxes(Vector<Ref<StyleBox>> &r_out) const {
	r_out.clear();
	if (!chunks_valid) {
		r_out = styleboxes;
		return;
	}
	if (chunks_with_styleboxes == 0 || chunks.is_empty() || !chunks[0]) {
		return;
	}
	collect_walk_count++;
	LocalVector<const DisplayChunk *> stack;
	stack.push_back(chunks[0]);
	while (!stack.is_empty()) {
		const DisplayChunk *c = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (c->has_styleboxes && c->tables) {
			for (const Ref<StyleBox> &sb : c->tables->styleboxes) {
				if (sb.is_valid() && !r_out.has(sb)) {
					r_out.push_back(sb);
				}
			}
		}
		for (const ChunkItem &it : c->items) {
			if (it.kind == ChunkItem::CHILD && it.begin < chunks.size() && chunks[it.begin]) {
				stack.push_back(chunks[it.begin]);
			}
		}
	}
}

void build_display_list(const LayoutTree &p_tree, const DisplayListContext &p_context, DisplayList &r_list) {
	Builder builder(p_tree, p_context, r_list);
	builder.build();
}

void build_display_list(const LayoutTree &p_tree, DisplayList &r_list) {
	DisplayListContext ctx;
	build_display_list(p_tree, ctx, r_list);
}

} // namespace HtmlUI
